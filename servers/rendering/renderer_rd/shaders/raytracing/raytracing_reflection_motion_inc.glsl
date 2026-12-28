// Previous positions of any hit, and the motion Ray Reconstruction takes a sharp reflection by. The closest hit reads the
// first for its own velocity; the reflection's lookup runs in raygen (dlss_rr_finish_specular_motion()).
//
// Requires raytracing_common_inc.glsl, raytracing_hit_inc.glsl, geometries[], motion_indices[], motion_transforms[], tlas
// and raytracing_shadow_query_inc.glsl.

// Reconstruct previous-frame mat4 from a compact motion transform entry.
mat4 decode_prev_object_to_world(int motion_idx) {
	InstanceMotionData m = motion_transforms[motion_idx];
	return transpose(mat4(
			vec4(m.prev_xform[0], m.prev_xform[1], m.prev_xform[2], m.prev_xform[3]),
			vec4(m.prev_xform[4], m.prev_xform[5], m.prev_xform[6], m.prev_xform[7]),
			vec4(m.prev_xform[8], m.prev_xform[9], m.prev_xform[10], m.prev_xform[11]),
			vec4(0.0, 0.0, 0.0, 1.0)));
}

// Previous-frame object-space position of a triangle point: deformed meshes read
// their previous vertex buffer, everything else is static in object space.
vec3 rt_prev_triangle_object_pos(GeometryData geom, uint p_primitive_id, vec2 p_bary, vec3 p_obj_pos) {
	uint64_t prev_addr = packUint2x32(uvec2(geom.prev_vertex_address_lo, geom.prev_vertex_address_hi));
	if ((geom.flags & (FLAG_DEFORMED | FLAG_DICED)) != FLAG_DEFORMED || prev_addr == 0ul) {
		return p_obj_pos;
	}
	uint i0, i1, i2;
	get_triangle_indices_ex(geom, p_primitive_id, i0, i1, i2);
	vec3 bary = vec3(1.0 - p_bary.x - p_bary.y, p_bary.x, p_bary.y);
	FloatBuffer prev_vb = FloatBuffer(prev_addr);
	uint stride_floats = geom.position_stride >> 2;
	vec3 p0 = vec3(prev_vb.v[i0 * stride_floats + 0u],
			prev_vb.v[i0 * stride_floats + 1u],
			prev_vb.v[i0 * stride_floats + 2u]);
	vec3 p1 = vec3(prev_vb.v[i1 * stride_floats + 0u],
			prev_vb.v[i1 * stride_floats + 1u],
			prev_vb.v[i1 * stride_floats + 2u]);
	vec3 p2 = vec3(prev_vb.v[i2 * stride_floats + 0u],
			prev_vb.v[i2 * stride_floats + 1u],
			prev_vb.v[i2 * stride_floats + 2u]);
	return bary.x * p0 + bary.y * p1 + bary.z * p2;
}

// A plant's pose moves its parts and its cage's tets on the GPU (plant_poses.glsl), so their entries name the pose, as
// -2 - pose: how it moved since last frame is a trace space matrix, counted in pairs from the motion transforms' end (the
// other of the pair: what the plant kept for its hits, raytracing_custom_fragment_inc.glsl).
vec3 rt_posed_prev_world_pos(int p_motion_idx, vec3 p_world_pos) {
	return (decode_prev_object_to_world(motion_transforms.length() + 2 * p_motion_idx + 3) * vec4(p_world_pos, 1.0)).xyz;
}

// Previous model matrix: compact motion entry if the instance moved, current transform otherwise. Copies written on the
// GPU share their entry (multimesh_tlas_records.glsl): it holds the node's, and the next one finds the copies' records.
vec3 rt_prev_world_pos(uint p_geometry_idx, uint p_instance_id, vec3 p_prev_obj_pos, mat4 p_object_to_world) {
	int mi = motion_indices[p_geometry_idx];
	if (mi <= -2) {
		return rt_posed_prev_world_pos(mi, (p_object_to_world * vec4(p_prev_obj_pos, 1.0)).xyz);
	}
	mat4 prev_model = (mi >= 0) ? decode_prev_object_to_world(mi) : p_object_to_world;
	if (mi >= 0 && (geometries[p_geometry_idx].flags & FLAG_CAGE_RECORD) != 0u) {
		uint64_t table = uint64_t(rt_cage_records.y) << 32ul | uint64_t(rt_cage_records.x);
		uint copy = Uint32Buffer(table + uint64_t(p_instance_id - rt_cage_records.z) * 4ul).v[0];
		InstanceMotionData records = motion_transforms[mi + 1];
		// The first record's address in three parts of 24 bits, then the floats a record.
		uint64_t first = uint64_t(uint(records.prev_xform[0])) | uint64_t(uint(records.prev_xform[1])) << 24ul | uint64_t(uint(records.prev_xform[2])) << 48ul;
		FloatBuffer record = FloatBuffer(first + uint64_t(copy) * uint64_t(uint(records.prev_xform[3])) * 4ul);
		prev_model = prev_model * transpose(mat4(vec4(record.v[0], record.v[1], record.v[2], record.v[3]),
										  vec4(record.v[4], record.v[5], record.v[6], record.v[7]),
										  vec4(record.v[8], record.v[9], record.v[10], record.v[11]),
										  vec4(0.0, 0.0, 0.0, 1.0)));
	}
	return (prev_model * vec4(p_prev_obj_pos, 1.0)).xyz;
}

#if defined(DLSS_RR_ENABLED) || defined(RT_DEBUG_ENABLED)
// Concave reflectors focus where 1 + 2kd reaches 0; the clamp bounds the image depth to 4x past that.
#define DLSS_RR_CURVED_MIRROR_MIN_DEPTH_DENOM 0.25
// Max |k| * reflection distance for primary surface replacement, which maps hits through the mirror plane: ~10%
// virtual image depth error.
#define DLSS_RR_FLAT_MIRROR_MAX_CURVATURE_DISTANCE 0.05
// Reflection distance cap for the flatness test, so the sky (10000) doesn't reject near-flat mirrors.
#define DLSS_RR_FLAT_MIRROR_MAX_DISTANCE 100.0

// Primary surface replacement maps hits through the mirror plane: only where the mirror is flat over the reflection.
bool dlss_rr_reflection_is_planar(float p_curvature_max, float p_spec_t) {
	return p_curvature_max * min(p_spec_t, DLSS_RR_FLAT_MIRROR_MAX_DISTANCE) <= DLSS_RR_FLAT_MIRROR_MAX_CURVATURE_DISTANCE;
}

// Specular motion vector guide (rt_velocity_image convention). Treats the reflector as a thin mirror of
// p_curvature (1 / radius, 0 = plane): the virtual image sits on the view ray at the mirror equation's
// depth, moved by the reflector's motion plus the reflected point's motion mirrored through the tangent plane and
// scaled by the magnification. r_spec_t: the reflection distance (10000 for the sky).
// For surfaces below MAX_DENOISER_SPECULAR_HIT_THRESHOLD; rougher ones use the surface motion. Deterministic: RR guides
// must never carry sampling noise.
// p_plane_normal must be the unbumped geometry normal: normal-map detail scatters the virtual
// image per pixel and DLSS-RR warps highlights along that noise.
vec2 dlss_rr_specular_motion_vector(vec3 p_hit_pos, vec3 p_prev_hit_pos, vec3 p_plane_normal, float p_curvature, vec3 V, float p_hit_t, uint p_mask, out float r_spec_t) {
	vec3 N = dot(p_plane_normal, V) < 0.0 ? -p_plane_normal : p_plane_normal;
	vec3 spec_dir = reflect(-V, N);
	// Along the normal, as the offset is made for: along the ray some pixels met their own surface again.
	vec3 spec_origin = offset_ray_origin(p_hit_pos, N, p_hit_t);
	rayQueryEXT spec_rq;
	// A/B: TerminateOnFirstHit stops at whichever hit traversal finds first, not the closest.
	rayQueryInitializeEXT(spec_rq, tlas, RT_INDIRECT_RAY_FLAGS | gl_RayFlagsTerminateOnFirstHitEXT, p_mask, spec_origin, 0.001, spec_dir, 10000.0);
	while (rayQueryProceedEXT(spec_rq)) {
		if (RT_RQ_IS_TRIANGLE(spec_rq) &&
				ray_query_alpha_test(
						RT_RQ_GEOMETRY_IDX(spec_rq, false),
						RT_RQ_PRIMITIVE(spec_rq, false),
						RT_RQ_BARYCENTRICS(spec_rq, false))) {
			rayQueryConfirmIntersectionEXT(spec_rq);
		}
	}
	if (rayQueryGetIntersectionTypeEXT(spec_rq, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
		// Reflected sky is at infinity: only camera rotation moves it, like the primary sky velocity.
		r_spec_t = 10000.0;
		vec3 far_world = p_hit_pos - V * 10000.0;
		return rt_motion_vector(far_world, far_world);
	}

	float spec_t = rayQueryGetIntersectionTEXT(spec_rq, true);
	vec3 reflected_pos = spec_origin + spec_dir * spec_t;
	uint reflected_geom_idx = RT_RQ_GEOMETRY_IDX(spec_rq, true);
	vec3 reflected_obj_pos = rt_prev_triangle_object_pos(geometries[reflected_geom_idx],
			uint(RT_RQ_PRIMITIVE(spec_rq, true)),
			RT_RQ_BARYCENTRICS(spec_rq, true),
			(mat4(rayQueryGetIntersectionWorldToObjectEXT(spec_rq, true)) * vec4(reflected_pos, 1.0)).xyz);
	vec3 reflected_prev_pos = rt_prev_world_pos(reflected_geom_idx, uint(rayQueryGetIntersectionInstanceIdEXT(spec_rq, true)), reflected_obj_pos,
			mat4(rayQueryGetIntersectionObjectToWorldEXT(spec_rq, true)));

	r_spec_t = spec_t;
	// Thin mirror equation: virtual depth d / (1 + 2kd), lateral magnification the same ratio (1 for a plane).
	float magnification = 1.0 / max(1.0 + 2.0 * p_curvature * spec_t, DLSS_RR_CURVED_MIRROR_MIN_DEPTH_DENOM);
	vec3 reflector_motion = p_prev_hit_pos - p_hit_pos;
	vec3 relative_motion = reflected_prev_pos - reflected_pos - reflector_motion;
	vec3 virtual_pos = p_hit_pos - V * (spec_t * magnification);
	vec3 virtual_prev_pos = virtual_pos + reflector_motion + magnification * reflect(relative_motion, N);
	return rt_motion_vector(virtual_pos, virtual_prev_pos);
}
#endif // DLSS_RR_ENABLED || RT_DEBUG_ENABLED
