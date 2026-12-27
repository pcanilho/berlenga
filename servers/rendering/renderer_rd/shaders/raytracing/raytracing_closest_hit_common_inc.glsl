// Common closest_hit utilities shared by all hit groups.
//
// Required includes (before this file):
//   raytracing_inc.glsl, brdf_inc.glsl, raytracing_hit_inc.glsl, raytracing_entry_material_inc.glsl,
//   raytracing_lights_inc.glsl, raytracing_material_eval_inc.glsl
//
// Required bindings (before this file):
//   tlas, payload, scene_data_block, geometries[], motion_indices[], materials[], motion_transforms[], bindless_textures[],
//   SAMPLER_* (12 material samplers), rt_params, rt_depth_image, rt_prefiltered_dfg() (rt_dfg),
//   DLSS-RR images (ifdef DLSS_RR_ENABLED)

#include "raytracing_bounce_end_inc.glsl"

// Whether this shader's surfaces can be hair. Where none can, the mask is a constant 0 and the compiler leaves out the
// fibre scattering (raytracing_hair_inc.glsl) at every light sample, bounce and density. The drivers can't see it by
// themselves: the mask comes to the lighting in a structure, beside values read from memory.
#ifdef RT_SHARED_HIT_LIGHTING
#define RT_HIT_HAIR true // One shader lights every material's hits.
#elif !defined(RT_CUSTOM_HIT_GROUP)
#define RT_HIT_HAIR (!RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_HAIR)) // BaseMaterial3D: while some live material has hair.
#elif defined(HAIR_USED)
#define RT_HIT_HAIR true
#else
#define RT_HIT_HAIR false // A shader that never writes HAIR.
#endif

// ============================================================================
// HIT DATA
// ============================================================================

struct HitData {
	vec3 hit_pos;
	vec3 geometry_normal; // World space, flipped on back faces of cull_front / cull_disabled materials (raster DO_SIDE_CHECK).
	vec3 tangent; // World space.
	vec3 bitangent; // World space.
	vec2 uv; // Raw UV (no material scale/offset applied).
	vec2 uv2; // Raw UV2 (no shader scale/offset applied).
	vec4 color; // Vertex color (white if not present).
	bool is_front_face;
	uint geometry_idx;
};

#include "raytracing_emissive_inc.glsl"

// The hit triangle, read once by compute_hit_data() and used by everything that needs its corners: the texture cone,
// the terminator's lift, the curvature and CUSTOM0-3. Object space; rt_hit_has_normals is false without vertex normals.
uvec3 rt_hit_indices = uvec3(0u);
vec3 rt_hit_p0 = vec3(0.0);
vec3 rt_hit_p1 = vec3(0.0);
vec3 rt_hit_p2 = vec3(0.0);
vec3 rt_hit_n0 = vec3(0.0);
vec3 rt_hit_n1 = vec3(0.0);
vec3 rt_hit_n2 = vec3(0.0);
bool rt_hit_has_normals = false;

// Ray cones (Akenine-Moller et al., "Texture Level of Detail Strategies for Real-Time Ray Tracing",
// Ray Tracing Gems 2019, ch. 20; "Improved Shader and Texture Level of Detail Using Ray Cones", JCGT 2021).
// Ray tracing stages have no screen-space derivatives, so without this every texture reads its base level
// and distant detail aliases into noise under the denoiser. The cone's width, carried in the payload from
// the eye, grows by the pixel's spread angle over each segment (bounces keep the eye's spread, which never
// blurs more than the paper's curvature term). Sets rt_cone_* for material_uv_compute():
// - rt_cone_footprint_log2: log2 of the footprint on the surface in world units (triplanar, scaled UVs).
// - rt_cone_uv_lod: the isotropic level in UV units, 0.5 * log2(uv area / world area) + footprint.
// - rt_cone_uv_dx/dy: the footprint ellipse's axes mapped into UV space, the derivatives raster would see.
void rt_texture_cone(in GeometryData geom, vec3 world_normal, vec2 t0, vec2 t1, vec2 t2) {
	rt_cone_uv_lod = RT_TEXTURE_LOD_BASE;
	rt_cone_footprint_log2 = RT_TEXTURE_LOD_BASE;
	rt_cone_width = 0.0;
	rt_cone_uv_grad = false;
	float width = payload_cone_width(payload, rt_cone_eye_width()) + rt_cone_spread_angle() * gl_HitTEXT;
	if ((payload.packed_bounces_flags & (CAUSTIC_PHOTON_FLAG | PEEL_RAY_FLAG)) == CAUSTIC_PHOTON_FLAG) {
		// Caustic photons start far up the sun's direction: their width is the map's texel, not a pixel's cone.
		width = payload_cone_width(payload, 0.0);
	}
	if (width <= 0.0) {
		return;
	}
	vec3 dir = gl_WorldRayDirectionEXT;
	float cos_n = max(abs(dot(world_normal, dir)), 0.05);
	rt_cone_footprint_log2 = log2(width / cos_n);
	rt_cone_width = width;

	if (geom.uv_byte_offset == OFFSET_NONE || geom.attribute_address == 0ul || geom.vertex_address == 0ul) {
		return;
	}
	mat3 o2w = mat3(gl_ObjectToWorldEXT);
	vec3 dp1 = o2w * (rt_hit_p1 - rt_hit_p0);
	vec3 dp2 = o2w * (rt_hit_p2 - rt_hit_p0);
	vec3 tri_n = cross(dp1, dp2);
	float nn = dot(tri_n, tri_n);
	vec2 e1 = t1 - t0;
	vec2 e2 = t2 - t0;
	float uv_area = abs(e1.x * e2.y - e1.y * e2.x);
	if (nn <= 1e-24 || uv_area <= 1e-14) {
		return;
	}
	rt_cone_uv_lod = 0.5 * log2(uv_area / sqrt(nn)) + rt_cone_footprint_log2 + log2(RT_TEXTURE_CONE_SCALE);

	// Anisotropic footprint (JCGT 2021, sec. 4.3 / 5): the cone meets the triangle's plane in an ellipse,
	// its minor axis the width across the ray and its major axis width / cos along the ray's projection.
	// Mapped into UV space through the triangle's UV gradients, so textureGrad keeps detail across a grazing
	// floor instead of blurring the whole footprint to the major axis.
	vec3 c1 = cross(dp2, tri_n) / nn;
	vec3 c2 = cross(tri_n, dp1) / nn;
	vec3 grad_u = e1.x * c1 + e2.x * c2;
	vec3 grad_v = e1.y * c1 + e2.y * c2;
	vec3 plane_n = tri_n * inversesqrt(nn);
	vec3 minor_dir = cross(dir, plane_n);
	float minor_len = length(minor_dir);
	if (minor_len < 1e-4) {
		minor_dir = normalize(cross(plane_n, abs(plane_n.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0)));
	} else {
		minor_dir /= minor_len;
	}
	vec3 major_dir = cross(plane_n, minor_dir);
	float cos_plane = max(abs(dot(plane_n, dir)), 0.05);
	vec3 major_axis = major_dir * (RT_TEXTURE_CONE_SCALE * width / cos_plane);
	vec3 minor_axis = minor_dir * (RT_TEXTURE_CONE_SCALE * width);
	rt_cone_uv_dx = vec2(dot(grad_u, major_axis), dot(grad_v, major_axis));
	rt_cone_uv_dy = vec2(dot(grad_u, minor_axis), dot(grad_v, minor_axis));
	vec4 grads = vec4(rt_cone_uv_dx, rt_cone_uv_dy);
	rt_cone_uv_grad = !any(isnan(grads)) && !any(isinf(grads));
}

#ifdef RT_TEXTURE_STREAMING
// Texture streaming feedback (docs/ideas/quality-and-budgets.md). Raster fragments write the squared UV
// derivative each streamed material is sampled at into the streamer's feedback buffer; a path tracer also
// samples in reflections, refractions and bounces, often off screen. Each closest hit writes its ray cone's
// footprint the same way (atomicMax of the bit-inverted float, so the sharpest request wins), so the streamer
// keeps every mip a path reads and path tracing never shows less detail than the rays sample.
layout(set = 0, binding = 53, std430) buffer restrict RTStreamingFeedback {
	uint data[];
}
rt_streaming_feedback;
layout(set = 0, binding = 54, std430) restrict readonly buffer RTStreamingIndex {
	uint data[]; // Per material table entry: its index into rt_streaming_feedback, or 0xFFFFFFFF.
}
rt_streaming_index;

// After rt_texture_cone(): the footprint in the material's UV1, as the derivatives raster sees.
void rt_streaming_report(uint p_geometry_idx) {
	if (rt_cone_width <= 0.0) {
		return;
	}
	const uint table_index = geometries[p_geometry_idx].material_index & RT_MATERIAL_INDEX_MASK;
	if (table_index >= uint(rt_streaming_index.data.length())) {
		return;
	}
	const uint feedback_index = rt_streaming_index.data[table_index];
	if (feedback_index >= uint(rt_streaming_feedback.data.length())) {
		return;
	}
	const MaterialData mat = materials[table_index];
	vec2 dx;
	vec2 dy;
	if ((mat.flags & RT_MAT_FLAG_TRIPLANAR) != 0u) {
		// Triplanar UVs are scaled world positions: the footprint across the ray (the sharper axis).
		dx = vec2(RT_TEXTURE_CONE_SCALE * rt_cone_width * mat.uv1_scale.x, 0.0);
		dy = vec2(0.0, RT_TEXTURE_CONE_SCALE * rt_cone_width * mat.uv1_scale.y);
	} else if (rt_cone_uv_grad) {
		dx = rt_cone_uv_dx * mat.uv1_scale.xy;
		dy = rt_cone_uv_dy * mat.uv1_scale.xy;
	} else if (rt_cone_uv_lod > RT_TEXTURE_LOD_BASE) {
		const float s = exp2(rt_cone_uv_lod);
		dx = vec2(s * mat.uv1_scale.x, 0.0);
		dy = vec2(0.0, s * mat.uv1_scale.y);
	} else {
		return;
	}
	// The same level the raster fragments compute: the minor axis, limited by 16x anisotropy.
	const float px_sq = dot(dx, dx);
	const float py_sq = dot(dy, dy);
	const float lod_sq = max(min(px_sq, py_sq), max(px_sq, py_sq) / 256.0);
	if (isnan(lod_sq) || isinf(lod_sq)) {
		return;
	}
	atomicMax(rt_streaming_feedback.data[feedback_index], ~floatBitsToUint(lod_sq));
}
#endif

#ifdef RT_GEOMETRY_HIT_STREAMING
// Hit-based geometry streaming (NVIDIA vk_lod_clusters "Hit-based Streaming", 2026; docs/ideas/geometry-streaming-pool.md
// "Step 5a"). A hit on a streamed cluster LOD hierarchy (FLAG_STREAMED_HIERARCHY) reports its page group and the ray
// cone's width there, in object space: the streamer keeps the groups rays hit, and copies only bounces reach load the
// detail those rays resolve (RTClusters::_flush_hits(), GeometryStreaming::hit_group()). Layout: RTClusters::HitHeader.
layout(set = 0, binding = 61, std430) buffer restrict RTGeometryHits {
	uint data[];
}
rt_geometry_hits;

#ifndef RT_GEOMETRY_HIT_DEPTH
#define RT_GEOMETRY_HIT_DEPTH 2u // Primary hits and two bounces; deeper cones are too wide to ask for detail.
#endif

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RTGeometryHitTable {
	uint v[]; // The clusters' first triangles, ascending, then their page groups.
};

uint rt_geometry_hit_hash(uint p_lo, uint p_hi) {
	return ((p_lo >> 4u) * 0x9E3779B1u) ^ (p_hi * 0x85EBCA77u); // RTClusters' _rt_hit_hash().
}

void rt_geometry_hit_report(in GeometryData geom, uint p_primitive, float p_world_width) {
	const uint header = 16u;
	if (uint(rt_geometry_hits.data.length()) < header) {
		return;
	}
	const uint mask = rt_geometry_hits.data[3];
	if (mask == 0xFFFFFFFFu) {
		return;
	}
	// The hierarchy's entry, by the index buffer the hit reads.
	const uint key_lo = uint(geom.index_address);
	const uint key_hi = uint(geom.index_address >> 32ul);
	const uint hash_offset = rt_geometry_hits.data[7];
	uint slot = rt_geometry_hit_hash(key_lo, key_hi) & mask;
	uint e = 0xFFFFFFFFu;
	for (uint probe = 0u; probe <= mask; probe++) {
		const uint at = hash_offset + slot * 8u;
		const uint lo = rt_geometry_hits.data[at];
		const uint hi = rt_geometry_hits.data[at + 1u];
		if (lo == key_lo && hi == key_hi) {
			e = at;
			break;
		}
		if (lo == 0u && hi == 0u) {
			return;
		}
		slot = (slot + 1u) & mask;
	}
	if (e == 0xFFFFFFFFu) {
		return;
	}
	const uint64_t table_address = uint64_t(rt_geometry_hits.data[e + 2u]) | (uint64_t(rt_geometry_hits.data[e + 3u]) << 32ul);
	const uint count = rt_geometry_hits.data[e + 4u];
	if (table_address == 0ul || count == 0u) {
		return;
	}
	// The cluster holding the triangle: the last one starting at or before it.
	RTGeometryHitTable table = RTGeometryHitTable(table_address);
	uint lo = 0u;
	uint hi = count;
	while (lo < hi) {
		const uint mid = (lo + hi) >> 1u;
		if (table.v[mid] <= p_primitive) {
			lo = mid + 1u;
		} else {
			hi = mid;
		}
	}
	if (lo == 0u) {
		return;
	}
	const uint word = rt_geometry_hits.data[e + 5u] + table.v[count + lo - 1u];
	if (word >= rt_geometry_hits.data[8]) {
		return;
	}
	// The width in the mesh's units (the cut compares it with the groups' errors there), as an inverted log2 so that
	// atomicMax keeps the narrowest cone of the frame.
	const mat4x3 o2w = gl_ObjectToWorldEXT;
	const float scale = max(length(o2w[0]), max(length(o2w[1]), length(o2w[2])));
	const float width = p_world_width / max(scale, 1e-20);
	const uint q = uint(clamp((log2(max(width, 1e-30)) + 32.0) * 512.0, 0.0, 65535.0));
	const uint frame16 = rt_geometry_hits.data[2] & 0xFFFFu;
	const uint packed = (frame16 << 16u) | (65535u - q);
	// One entry per group a frame: the first hit appends it, the others narrow its width.
	const uint stamp_at = rt_geometry_hits.data[5] + word;
	const uint slot_at = rt_geometry_hits.data[6] + word;
	const uint entries = rt_geometry_hits.data[4];
	const uint capacity = rt_geometry_hits.data[1];
	uint entry = 0xFFFFFFFFu;
	if (rt_geometry_hits.data[stamp_at] != frame16 + 1u && atomicExchange(rt_geometry_hits.data[stamp_at], frame16 + 1u) != frame16 + 1u) {
		entry = atomicAdd(rt_geometry_hits.data[0], 1u);
		if (entry >= capacity) {
			return;
		}
		rt_geometry_hits.data[entries + entry * 2u] = word;
		rt_geometry_hits.data[slot_at] = entry;
	} else {
		entry = rt_geometry_hits.data[slot_at];
		if (entry >= capacity || rt_geometry_hits.data[entries + entry * 2u] != word) {
			return; // Its first hit is still writing it.
		}
	}
	atomicMax(rt_geometry_hits.data[entries + entry * 2u + 1u], packed);
}
#endif
// Page feedback for virtual textures (PageFeedbackRD), the buffer the raster colour pass writes: one request per 8 x 8
// pixel cell, up to 3840 x 2160. Only materials that write PAGE_FEEDBACK store to it (raytracing_custom_fragment_inc.glsl);
// declared here so the default hit group, whose layout every pipeline takes, holds the binding. Coherent: a mirror's hit
// reads what the camera's hit of the same path wrote.
#define RT_PAGE_FEEDBACK_CELLS (480u * 270u)
layout(set = 0, binding = 63, std430) coherent buffer restrict RTPageFeedback {
	uvec2 data[RT_PAGE_FEEDBACK_CELLS];
}
rt_page_feedback;

// Fetch vertex attributes and transform to world space.
// Requires hitAttributeEXT HitAttribs and GeometryBuffer/MaterialBuffer bindings.
HitData compute_hit_data() {
	HitData h;
	h.geometry_idx = RT_HIT_GEOMETRY_IDX;
	GeometryData geom = geometries[h.geometry_idx];
	rt_resolve_streamed(geom, uint(RT_HIT_PRIMITIVE_ID));

	uint i0, i1, i2;
	get_triangle_indices(geom, i0, i1, i2);
	rt_hit_indices = uvec3(i0, i1, i2);
	vec3 bary = vec3(1.0 - attribs.x - attribs.y, attribs.x, attribs.y);
	if (geom.vertex_address != 0ul) {
		rt_hit_p0 = fetch_object_position(geom, i0);
		rt_hit_p1 = fetch_object_position(geom, i1);
		rt_hit_p2 = fetch_object_position(geom, i2);
	}
	TBNResult t0, t1, t2;
	rt_hit_has_normals = fetch_tbn_vertices(geom, i0, i1, i2, t0, t1, t2);
	rt_hit_n0 = t0.normal;
	rt_hit_n1 = t1.normal;
	rt_hit_n2 = t2.normal;
	TBNResult attrs = interpolate_tbn(t0, t1, t2, bary);

	vec2 uv0 = vec2(0.0);
	vec2 uv1 = vec2(0.0);
	vec2 uv2 = vec2(0.0);
	if (geom.uv_byte_offset != OFFSET_NONE && geom.attribute_address != 0ul) {
		uv0 = fetch_uv_vertex(geom, geom.uv_byte_offset, geom.uv_scale_packed, i0);
		uv1 = fetch_uv_vertex(geom, geom.uv_byte_offset, geom.uv_scale_packed, i1);
		uv2 = fetch_uv_vertex(geom, geom.uv_byte_offset, geom.uv_scale_packed, i2);
	}
	h.uv = bary.x * uv0 + bary.y * uv1 + bary.z * uv2;
	h.uv2 = vec2(0.0);
	h.color = vec4(1.0);
	// Custom hit groups may read UV2 and the vertex color in their fragment code; the others only an emission on UV2.
#ifdef RT_CUSTOM_HIT_GROUP
	h.uv2 = fetch_uv2(geom, i0, i1, i2, bary);
	h.color = fetch_color(geom, i0, i1, i2, bary);
#else
	if ((rt_entry_material_flags(h.geometry_idx) & RT_MAT_FLAG_EMISSION_UV2) != 0u) {
		h.uv2 = fetch_uv2(geom, i0, i1, i2, bary);
	}
#endif

	mat3 model_rotation = mat3(gl_ObjectToWorldEXT);
	mat3 normal_matrix = mat3(
			normalize(model_rotation[0]),
			normalize(model_rotation[1]),
			normalize(model_rotation[2]));

#ifdef ENABLE_INTERSECTION_SHADERS
	if ((geom.flags & FLAG_PROCEDURAL) != 0u) {
		h.uv = hit_attribs.bary_or_uv;
		h.uv2 = h.uv;
		vec3 obj_normal = normalize(unpackSnorm4x8(hit_attribs.packed_normal).xyz);
		vec3 obj_tangent = normalize(unpackSnorm4x8(hit_attribs.packed_tangent).xyz);
		h.geometry_normal = normalize(normal_matrix * obj_normal);
		h.tangent = normalize(normal_matrix * obj_tangent);
		h.bitangent = cross(h.geometry_normal, h.tangent);

		h.is_front_face = (dot(h.geometry_normal, -gl_WorldRayDirectionEXT) > 0.0);
		if (!h.is_front_face) {
			h.geometry_normal = -h.geometry_normal;
		}
	} else
#endif
	{
		h.geometry_normal = normalize(normal_matrix * attrs.normal);
		h.tangent = normalize(normal_matrix * attrs.tangent);
		h.bitangent = cross(h.geometry_normal, h.tangent) * attrs.bitangent_sign;

		h.is_front_face = rt_triangle_front_facing(geom);
		h.geometry_normal = rt_side_checked_normal(geom, h.geometry_normal, h.is_front_face);
#ifdef RT_LSS
		// A swept sphere: the round fibre's own normal, always met from outside.
		if (rt_lss_hit && dot(rt_lss_offset, rt_lss_offset) > 0.0) {
			h.geometry_normal = normalize(rt_lss_offset);
			h.is_front_face = true;
		}
#endif
	}

	h.hit_pos = gl_WorldRayOriginEXT + gl_WorldRayDirectionEXT * gl_HitTEXT;

#ifdef ENABLE_INTERSECTION_SHADERS
	if ((geom.flags & FLAG_PROCEDURAL) == 0u)
#endif
	{
		rt_texture_cone(geom, h.geometry_normal, uv0, uv1, uv2);
#if defined(RT_OMM_2STATE_INDIRECT) || defined(RT_OMM_2STATE_EMULATE)
		// The cone keeps the eye's spread over bounces, right for a mirror; a diffuse bounce's sample stands for far more.
		rt_omm_shadow_footprint = get_total_bounces(payload.packed_bounces_flags) > 0u && rt_ray_is_diffuse(payload.packed_bounces_flags) ? 1e9 : rt_cone_width;
#endif
#ifdef RT_TEXTURE_STREAMING
		if (RT_HIT_STEP != RT_HIT_STEP_LIGHT && (payload.packed_bounces_flags & SSS_PROBE_FLAG) == 0u) {
			rt_streaming_report(h.geometry_idx);
		}
#endif
#ifdef RT_GEOMETRY_HIT_STREAMING
		if (RT_HIT_STEP != RT_HIT_STEP_LIGHT && (payload.packed_bounces_flags & SSS_PROBE_FLAG) == 0u && (geom.flags & FLAG_STREAMED_HIERARCHY) != 0u && rt_cone_width > 0.0 && get_total_bounces(payload.packed_bounces_flags) <= RT_GEOMETRY_HIT_DEPTH &&
				(payload.packed_bounces_flags & CAUSTIC_PHOTON_FLAG) == 0u) {
			rt_geometry_hit_report(geom, uint(RT_HIT_PRIMITIVE_ID), rt_cone_width);
		}
#endif
	}

	return h;
}

// ============================================================================
// HELPERS
// ============================================================================

// Apply tangent-space normal map to geometry normal.
vec3 apply_normal_map(HitData h, vec3 tangent_space_normal, float normal_map_depth) {
	vec3 mapped = h.tangent * tangent_space_normal.x + h.bitangent * tangent_space_normal.y + h.geometry_normal * tangent_space_normal.z;
	return normalize(mix(h.geometry_normal, mapped, normal_map_depth));
}

// ============================================================================
// DEPTH WRITE (primary ray only)
// ============================================================================

void rt_store_ndc_depth(vec3 hit_pos) {
	imageStore(rt_depth_image, ivec2(RT_LAUNCH_ID.xy), vec4(rt_ndc_depth(hit_pos)));
}

// Write NDC depth for primary ray hits (bounce 0, sample 0 only).
// Peel rays defer to the dominant-layer logic in shade_and_bounce.
void write_primary_hit_depth(vec3 hit_pos) {
	if (rt_hit_bounces(payload.packed_bounces_flags) == 0u && is_sample_zero(payload.packed_bounces_flags) &&
			(payload.packed_bounces_flags & PEEL_RAY_FLAG) == 0u) {
		rt_store_ndc_depth(hit_pos);
	}
}

// ============================================================================
// VELOCITY WRITE (primary ray only, MV-gated)
// ============================================================================

#ifdef ENABLE_INTERSECTION_SHADERS
// Decode the FP16-compressed PREV_POSITION delta from HitAttribs.
vec3 decode_prev_pos_delta() {
	uint dx_low = (hit_attribs.packed_normal >> 24u) & 0xFFu;
	uint dx_high = (hit_attribs.packed_tangent >> 24u) & 0xFFu;
	float delta_x = unpackHalf2x16(dx_low | (dx_high << 8u)).x;
	vec2 delta_yz = unpackHalf2x16(hit_attribs.prev_pos_delta_yz);
	return vec3(delta_x, delta_yz.x, delta_yz.y);
}
#endif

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

// Previous-frame world position of the current closest-hit point: through rt_hit_prev_world_pos() only.
vec3 rt_find_hit_prev_world_pos(vec3 hit_pos) {
	rt_leaf_count(RT_LEAF_COUNT_MOTION_LOOKUPS);
	uint geom_idx = RT_HIT_GEOMETRY_IDX;
	GeometryData geom = geometries[geom_idx];
	// A still, undeformed instance was where it is now: exact, and no world-to-object round trip
	// (lavapipe's gl_WorldToObjectEXT is centimetres off on some instances, breaking motion vectors).
	int mi = motion_indices[geom_idx];
	if (mi == -1 && (geom.flags & FLAG_CAGE_RECORD) != 0u && rt_rest_tiles.z != 0u) {
		// A tet shared by the copies of a plant: the hit's record names its copy's pose.
		uint64_t row = uint64_t(rt_rest_tiles.z) + uint64_t(uint(RT_INSTANCE_ID) - rt_cage_records.z);
		mi -= int(Uint32Buffer((uint64_t(rt_cage_records.y) << 32ul | uint64_t(rt_cage_records.x)) + row * 4ul).v[0]);
	}
	if (mi <= -2) {
		return rt_posed_prev_world_pos(mi, hit_pos);
	}
	if (mi < 0 && (geom.flags & (FLAG_PROCEDURAL | FLAG_DEFORMED)) == 0u) {
		return hit_pos;
	}
	vec3 prev_obj_pos = (mat4(gl_WorldToObjectEXT) * vec4(hit_pos, 1.0)).xyz;

#ifdef ENABLE_INTERSECTION_SHADERS
	if ((geom.flags & FLAG_PROCEDURAL) != 0u) {
		prev_obj_pos += decode_prev_pos_delta();
	}
#endif
#ifdef RT_HIT_ATTRIBS_DECLARED
	prev_obj_pos = rt_prev_triangle_object_pos(geom, RT_HIT_PRIMITIVE_ID, attribs, prev_obj_pos);
#endif

	return rt_prev_world_pos(geom_idx, uint(RT_INSTANCE_ID), prev_obj_pos, mat4(gl_ObjectToWorldEXT));
}

// The motion vector, the lights' reuse, the reflection's motion and the guides all ask where the hit point was. Finding it
// reads the instance's motion and, on a deformed mesh, the triangle's last pose, and drivers inline every call, so the
// lighting finds it in one place, before all of them (shade_and_bounce()), for the hits that will ask
// (rt_hit_asks_prev_world_pos()); this hands it out. With rendering/pathtracing/hit_motion_once off each one finds it.
vec3 rt_hit_prev_pos = vec3(0.0);
vec3 rt_hit_prev_world_pos(vec3 hit_pos) {
#ifdef RT_HIT_MOTION_ONCE
	return rt_hit_prev_pos;
#else
	return rt_find_hit_prev_world_pos(hit_pos);
#endif
}

// The hits whose lighting reads rt_hit_prev_world_pos(): the camera's first sample, its transparent layers and, with
// indirect reuse, its other samples; guide rays; and the bounce that may stand in for the camera's mirror.
bool rt_hit_asks_prev_world_pos(uint p_flags) {
	if (rt_hit_bounces(p_flags) == 0u) {
		return is_sample_zero(p_flags) || (RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u;
	}
#ifdef DLSS_RR_ENABLED
	return (p_flags & (GUIDE_RAY_FLAG | DLSS_RR_REPLACE_PENDING_FLAG)) != 0u;
#else
	return false;
#endif
}

void rt_store_velocity(vec3 hit_pos) {
	imageStore(rt_velocity_image, ivec2(RT_LAUNCH_ID.xy), vec4(rt_motion_vector(hit_pos, rt_hit_prev_world_pos(hit_pos)), 0.0, 0.0));
}

// Write motion vectors for primary ray hits (bounce 0, sample 0 only).
// Peel rays defer to the dominant-layer logic in shade_and_bounce.
void write_primary_hit_velocity(vec3 hit_pos) {
	if (rt_hit_bounces(payload.packed_bounces_flags) != 0u || !is_sample_zero(payload.packed_bounces_flags) ||
			(payload.packed_bounces_flags & PEEL_RAY_FLAG) != 0u) {
		return;
	}
	rt_store_velocity(hit_pos);
}

// Finds where the hit point was, for the hits that ask, and writes the camera's motion vector.
void rt_hit_motion(vec3 hit_pos) {
	if (rt_hit_asks_prev_world_pos(payload.packed_bounces_flags)) {
#ifdef RT_HIT_MOTION_ONCE
		rt_hit_prev_pos = rt_find_hit_prev_world_pos(hit_pos);
#endif
		rt_leaf_count(RT_LEAF_COUNT_MOTION_HITS);
		write_primary_hit_velocity(hit_pos);
	}
}

// ============================================================================
// ENVIRONMENT FOG (per ray segment)
// ============================================================================

#include "raytracing_env_fog_inc.glsl"
#include "raytracing_volumetric_fog_inc.glsl"

// Analytic and, on camera segments, froxel fog at a hit, as premultiplied
// inscatter and transmittance.
vec4 rt_fog_at(vec3 world_pos, vec3 view_vertex, bool camera_segment) {
	bool use_fog = (RT_FLAGS & RT_FLAG_FOG_ENABLED) != 0u;
	vec4 fog = vec4(0.0, 0.0, 0.0, 1.0);
	if (use_fog) {
		fog = fog_process(scene_data_block.data, view_vertex);
		fog = vec4(fog.rgb * fog.a, 1.0 - fog.a);
	}
	if (camera_segment && rt_volumetric_fog_enabled()) {
		fog = rt_combine_fog(fog, use_fog, rt_volumetric_fog_at(world_pos, view_vertex));
	}
	return fog;
}

vec3 rt_world_to_view(vec3 p_world) {
	mat4 view_mat = transpose(mat4(
			scene_data_block.data.view_matrix[0],
			scene_data_block.data.view_matrix[1],
			scene_data_block.data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	return (view_mat * vec4(p_world, 1.0)).xyz;
}

// Apply environment fog for the ray segment that was just traversed.
// Attenuates throughput and adds in-scattered fog color.
void apply_segment_fog(float segment_dist, uint mat_flags, bool camera_segment, inout vec3 radiance, inout vec3 throughput) {
	if ((mat_flags & RT_MAT_FLAG_FOG_DISABLED) != 0u) {
		return;
	}
	if ((RT_FLAGS & RT_FLAG_FOG_ENABLED) == 0u && !(camera_segment && rt_volumetric_fog_enabled())) {
		return;
	}

	vec3 world_hit = gl_WorldRayOriginEXT + gl_WorldRayDirectionEXT * segment_dist;
	vec4 fog = rt_fog_at(world_hit, rt_world_to_view(world_hit), camera_segment);
	radiance += throughput * fog.rgb;
	throughput *= fog.a;
}

// ============================================================================
// BRDF MATERIAL SETUP
// ============================================================================

// BRDF inputs for a surface. 'p_mat_flags' supplies the Godot light model and
// 'p_NdotV' the rasterizer's DFG energy compensation. 'p_clearcoat' (0 = none) and
// 'p_clearcoat_roughness' describe a coat on 'p_coat_normal', the unbumped normal.
MaterialProperties material_properties_coated(vec3 p_albedo, float p_metallic, float p_roughness, float p_specular,
		vec3 p_backlight, uint p_mat_flags, float p_NdotV, float p_clearcoat, float p_clearcoat_roughness, vec3 p_coat_normal) {
	MaterialProperties material;
	material.baseColor = p_albedo;
	material.metalness = p_metallic;
	material.roughness = p_roughness;
	material.dielectricF0 = material_specular_to_f0(p_specular);
	material.emissive = vec3(0.0);
	material.transmissivness = 0.0;
	material.opacity = 1.0;
	material.clearcoat = p_clearcoat;
	material.clearcoatAlpha = clearcoatAlphaFromRoughness(p_clearcoat_roughness);
	material.coatNormal = p_coat_normal;
	material.specularNormal = vec3(0.0);
	vec3 f0 = materialSpecularF0(material);
	float dfg_y = rt_prefiltered_dfg(p_roughness, clamp(p_NdotV, 0.0001, 1.0)).y;
	material.energyCompensation = 1.0 + f0 * (1.0 / dfg_y - 1.0);
	material.backlight = p_backlight;
	material.diffuseMode = (p_mat_flags >> RT_MAT_DIFFUSE_MODE_SHIFT) & RT_MAT_SHADING_MODE_MASK;
	material.specularMode = (p_mat_flags >> RT_MAT_SPECULAR_MODE_SHIFT) & RT_MAT_SHADING_MODE_MASK;
	material.subsurface = 0.0;
	material.hair = 0.0;
	material.hairSigmaA = vec3(0.0);
	material.hairTangent = vec3(1.0, 0.0, 0.0);
	material.hairPlaneNormal = p_coat_normal;
	material.hairParams = vec4(0.3, 0.3, 2.0, 0.0);
	material.hairCards = false;
	material.anisotropy = 0.0;
	material.anisoTangent = vec3(1.0, 0.0, 0.0);
	return material;
}

// The same without a coat.
MaterialProperties material_properties(vec3 p_albedo, float p_metallic, float p_roughness, float p_specular,
		vec3 p_backlight, uint p_mat_flags, float p_NdotV) {
	return material_properties_coated(p_albedo, p_metallic, p_roughness, p_specular, p_backlight, p_mat_flags, p_NdotV,
			0.0, 0.0, vec3(0.0, 0.0, 1.0));
}

MaterialProperties material_properties_from_result(HitData h, MaterialResult m, vec3 N, vec3 V) {
	MaterialProperties material = material_properties_coated(m.albedo, m.metalness, m.roughness, m.specular, m.backlight,
			rt_entry_material_flags(h.geometry_idx), dot(N, V), m.clearcoat, m.clearcoat_roughness,
			dot(m.coat_normal, m.coat_normal) > 0.5 ? m.coat_normal : h.geometry_normal);
	material.specularNormal = m.specular_normal;
	material.emissive = m.emissive;
	material.transmissivness = m.transmission;
	material.subsurface = m.subsurface > 0.0 ? 1.0 : 0.0;
	material.hair = RT_HIT_HAIR ? m.hair : 0.0;
	material.hairSigmaA = m.hair_sigma_a;
	material.hairTangent = m.hair_tangent;
	material.hairPlaneNormal = h.geometry_normal;
	material.hairParams = m.hair_params;
	material.hairCards = m.hair_cards;
	material.anisotropy = m.aniso.w;
	material.anisoTangent = m.aniso.xyz;
	return material;
}

// Shadow-caster groups p_geometry_idx receives shadows from: only SELF_SHADOWING receivers keep the SELF_SHADOWING group.
uint rt_receiver_shadow_mask(uint p_geometry_idx) {
	if ((geometries[p_geometry_idx].flags & FLAG_SELF_SHADOWING) != 0u) {
		return ~rt_tiny_bit() & RT_ANY_CASTER_MASK;
	}
	return ~(rt_self_shadow_bit() | rt_tiny_bit()) & RT_ANY_CASTER_MASK;
}

// ============================================================================
// DEBUG VISUALIZATION
// ============================================================================

#ifdef RT_DEBUG_ENABLED
#define RT_VIS_DIRECTIONAL_SHADOW_BLOCKER 27

// RT_VIS_TEXTURE_MIP (after NVIDIA's view of the same name, nvidia-pt-dlss-dev 964ff0ecba): the albedo texture's
// mip at the hit, as sample_bindless_texture() reads it from the cone of material_uv_sample(). -1: none recorded
// (no albedo texture, no mipmaps, or a custom shader's hit).
float rt_debug_texture_mip = -1.0;

// Max anisotropy the view assumes for anisotropic materials (the viewport's level is not passed to the shaders).
#define RT_DEBUG_TEXTURE_MIP_MAX_ANISO 16.0

// Level the bound samplers read texture p_tex_idx at through p_muv, after the mipmap bias; -1 without mipmaps.
float rt_debug_texture_mip_level(uint p_tex_idx, MaterialUV p_muv, uint p_mat_flags) {
	if (p_tex_idx == 0u) { // The default white texture: no albedo texture.
		return -1.0;
	}
	int levels = textureQueryLevels(sampler2D(bindless_textures[nonuniformEXT(p_tex_idx)], SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT));
	if (levels <= 1) {
		return -1.0;
	}
	vec2 size = vec2(textureSize(sampler2D(bindless_textures[nonuniformEXT(p_tex_idx)], SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), 0));
	float lod;
	if (p_muv.cone_grad && !p_muv.triplanar) {
		// textureGrad: the major axis sets the level, divided by the anisotropy the sampler takes along it.
		float major = max(length(p_muv.cone_dx * size), length(p_muv.cone_dy * size));
		float minor = min(length(p_muv.cone_dx * size), length(p_muv.cone_dy * size));
		float aniso = (p_mat_flags & RT_MAT_FLAG_ANISOTROPIC) != 0u ? min(major / max(minor, 1e-20), RT_DEBUG_TEXTURE_MIP_MAX_ANISO) : 1.0;
		lod = log2(max(major / aniso, 1e-20));
	} else {
		// textureLod: the explicit level of sample_bindless_texture(), the base level without a cone.
		lod = max(p_muv.cone_lod + 0.5 * log2(max(size.x * size.y, 1.0)), 0.0);
	}
	return clamp(lod + get_rt_param(RT_PARAM_TEXTURE_MIPMAP_BIAS), 0.0, float(levels - 1));
}

// Custom shader texture() calls (raytracing_custom_texture_inc.glsl): the first of the highest rank wins, rank 2 for a
// source_color sampler, 1 for any other 2D one. Returns 0 for the comma operator the compiler wraps it in.
int rt_debug_texture_rank = 0;
// p_aniso: the sampler filters anisotropically (filter_*_mipmap_anisotropic), read as rt_debug_texture_mip_level() does.
float rt_debug_record_texture(ivec2 p_size, int p_levels, vec2 p_ddx, vec2 p_ddy, int p_rank, bool p_aniso) {
	if (p_rank > rt_debug_texture_rank && int(get_rt_param(RT_PARAM_VIS_MODE)) == RT_VIS_TEXTURE_MIP) {
		rt_debug_texture_rank = p_rank;
		rt_debug_texture_mip = -1.0;
		if (p_levels > 1) {
			vec2 size = vec2(p_size);
			float major = max(length(p_ddx * size), length(p_ddy * size));
			float minor = min(length(p_ddx * size), length(p_ddy * size));
			float aniso = p_aniso ? min(major / max(minor, 1e-20), RT_DEBUG_TEXTURE_MIP_MAX_ANISO) : 1.0;
			float lod = log2(max(major / aniso, 1e-20)) + get_rt_param(RT_PARAM_TEXTURE_MIPMAP_BIAS);
			rt_debug_texture_mip = clamp(lod, 0.0, float(p_levels - 1));
		}
	}
	return 0.0;
}
#define RT_TEXTURE_MIP_RECORD

// Red (mip 0), orange, yellow, green, cyan, blue, purple, magenta (7+), blended between levels, over the albedo's
// luminance. Gray: no mip recorded.
vec3 debug_texture_mip_color(float p_mip, vec3 p_albedo) {
	const vec3 palette[8] = vec3[](vec3(1.0, 0.0, 0.0), vec3(1.0, 0.5, 0.0), vec3(1.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0),
			vec3(0.0, 1.0, 1.0), vec3(0.0, 0.25, 1.0), vec3(0.5, 0.0, 1.0), vec3(1.0, 0.0, 1.0));
	float shade = mix(0.3, 1.0, clamp(luminance(p_albedo), 0.0, 1.0));
	if (p_mip < 0.0) {
		return vec3(0.5) * shade;
	}
	int level = min(int(p_mip), 7);
	return mix(palette[level], palette[min(level + 1, 7)], p_mip - float(level)) * shade;
}

bool debug_is_camera_visible(uint p_geometry_idx, vec3 p_origin, vec3 p_direction, float p_t) {
	rayQueryEXT rq;
	rayQueryInitializeEXT(rq, tlas, gl_RayFlagsNoOpaqueEXT, RT_VIS_MASK, p_origin, max(p_t - 0.01, 0.0), p_direction, p_t + 0.01);
	while (rayQueryProceedEXT(rq)) {
		if (RT_RQ_GEOMETRY_IDX(rq, false) == p_geometry_idx) {
			rayQueryConfirmIntersectionEXT(rq);
		}
	}
	return rayQueryGetIntersectionTypeEXT(rq, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}

// White: sun visible. Yellow: only transparent casters (scaled by transmittance).
// Red: opaque blocker the camera cannot see (raster ignores it). Blue: opaque blocker the camera sees.
// Darker means a farther blocker. Gray: facing away from the sun. Magenta: no directional light.
vec3 debug_directional_shadow_blocker(vec3 p_geometry_normal, uint p_receiver_shadow_mask) {
	uint light_count = uint(get_rt_param(RT_PARAM_LIGHT_COUNT));
	int sun = -1;
	for (uint i = 0u; i < light_count; i++) {
		if (lights_get_type(i) == RT_LIGHT_TYPE_DIRECTIONAL) {
			sun = int(i);
			break;
		}
	}
	if (sun < 0) {
		return vec3(1.0, 0.0, 1.0);
	}
	vec3 to_sun = -normalize(rt_light_buffer[sun].position);
	if (dot(p_geometry_normal, to_sun) <= 0.0) {
		return vec3(0.1);
	}

	vec3 origin = offset_ray_origin(gl_WorldRayOriginEXT + gl_WorldRayDirectionEXT * gl_HitTEXT, p_geometry_normal, gl_HitTEXT);
	vec3 transmittance = vec3(1.0);
	rayQueryEXT rq;
	rayQueryInitializeEXT(rq, tlas, gl_RayFlagsNoOpaqueEXT, RT_SHADOW_GROUPS_MASK & p_receiver_shadow_mask, origin, 0.001, to_sun, 10000.0);
	while (rayQueryProceedEXT(rq)) {
		uint geometry_idx = RT_RQ_GEOMETRY_IDX(rq, false);
		uint mat_flags = rt_entry_material_flags(geometry_idx);
		if ((mat_flags & (RT_MAT_FLAG_TRANSPARENT | RT_MAT_FLAG_ALPHA_SCISSOR)) == 0u) {
			rayQueryConfirmIntersectionEXT(rq);
			continue;
		}
		bool transparent = (mat_flags & RT_MAT_FLAG_TRANSPARENT) != 0u;
		if (transparent && (mat_flags & (RT_MAT_FLAG_NO_RAY_QUERY_ALPHA | RT_MAT_FLAG_INSTANCE_FADE)) == RT_MAT_FLAG_NO_RAY_QUERY_ALPHA) {
			continue;
		}
		vec4 surface = ray_query_surface(geometry_idx, RT_RQ_PRIMITIVE(rq, false), RT_RQ_BARYCENTRICS(rq, false), 0.0);
		if (transparent) {
			// Expected value of ray_query_shadow_transmittance's stochastic coverage.
			transmittance *= (1.0 - surface.a) * mix(vec3(1.0), surface.rgb, surface.a);
		} else if (surface.a >= 0.5) {
			rayQueryConfirmIntersectionEXT(rq);
		}
	}

	if (rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionNoneEXT) {
		return transmittance == vec3(1.0) ? vec3(1.0) : vec3(1.0, 1.0, 0.0) * luminance(transmittance);
	}
	float t = rayQueryGetIntersectionTEXT(rq, true);
	uint blocker = RT_RQ_GEOMETRY_IDX(rq, true);
	float brightness = clamp(1.0 - log2(1.0 + t) / 8.0, 0.25, 1.0);
	vec3 color = debug_is_camera_visible(blocker, origin, to_sun, t) ? vec3(0.0, 0.3, 1.0) : vec3(1.0, 0.0, 0.0);
	return color * brightness;
}

// Must match RTDynamicGeometryDebug.
#define RT_DYNAMIC_GEOMETRY_CATEGORY_MAX 7u
#define RT_DYNAMIC_GEOMETRY_CATEGORY_MASK 15u
#define RT_DYNAMIC_GEOMETRY_REST_SHIFT 4u
#define RT_DYNAMIC_GEOMETRY_AGE_SHIFT 8u
#define RT_DYNAMIC_GEOMETRY_FADE_FRAMES 60.0

// Indexed by RTDynamicGeometryDebug::Category: static, moved, refit, build, captured refit, captured build,
// built idle, captured built idle.
const vec3 RT_DYNAMIC_GEOMETRY_COLORS[8] = vec3[](vec3(0.0), vec3(0.0, 1.0, 0.0), vec3(1.0, 1.0, 0.0), vec3(1.0, 0.0, 0.0), vec3(0.05, 0.15, 1.0), vec3(1.0, 0.0, 1.0),
		vec3(0.25, 0.015, 0.015), vec3(0.22, 0.015, 0.22));
const float RT_DYNAMIC_GEOMETRY_STRENGTH[8] = float[](0.0, 0.4, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0);

// Category color of the packed category at p_shift, over p_base.
vec3 debug_dynamic_geometry_tint(uint p_state, uint p_shift, vec3 p_base, float p_recency) {
	uint category = min((p_state >> p_shift) & RT_DYNAMIC_GEOMETRY_CATEGORY_MASK, RT_DYNAMIC_GEOMETRY_CATEGORY_MAX);
	return mix(p_base, RT_DYNAMIC_GEOMETRY_COLORS[category], RT_DYNAMIC_GEOMETRY_STRENGTH[category] * p_recency);
}

// Category color over the rest category's color, itself over dim grayscale shading. Work done this frame
// (age 0) is opaque; earlier work starts well below that and fades out over RT_DYNAMIC_GEOMETRY_FADE_FRAMES.
vec3 debug_dynamic_geometry(uint p_state, vec3 p_albedo, float p_NdotV) {
	uint age = p_state >> RT_DYNAMIC_GEOMETRY_AGE_SHIFT;
	vec3 gray = vec3((0.02 + 0.13 * luminance(p_albedo)) * (0.3 + 0.7 * p_NdotV));
	vec3 rest = debug_dynamic_geometry_tint(p_state, RT_DYNAMIC_GEOMETRY_REST_SHIFT, gray, 1.0);
	float recency = age == 0u ? 1.0 : mix(0.6, 0.1, float(age) / RT_DYNAMIC_GEOMETRY_FADE_FRAMES);
	return debug_dynamic_geometry_tint(p_state, 0u, rest, recency);
}

// Opacity range of transparent layers: faint particles stay visible, near-opaque ones still show what's behind.
#define RT_DYNAMIC_GEOMETRY_MIN_OPACITY 0.35
#define RT_DYNAMIC_GEOMETRY_MAX_OPACITY 0.75

// Reports a transparency peel layer of p_color, like shade_and_bounce does: raygen composites it over what's behind.
void debug_dynamic_geometry_peel(inout PathState r_ps, vec3 p_color, float p_alpha) {
	float opacity = clamp(p_alpha, RT_DYNAMIC_GEOMETRY_MIN_OPACITY, RT_DYNAMIC_GEOMETRY_MAX_OPACITY);
	r_ps.hit_t = gl_HitTEXT;
	r_ps.radiance += r_ps.throughput * opacity * p_color;
	r_ps.packed_bounces_flags &= ~PEEL_HAS_CONTINUATION_FLAG;
	path_pack(payload, r_ps);
	payload_set_peel_alpha(payload, opacity);
}

// RT_VIS_MIRROR_GUIDES (after NVIDIA's Mirror Guides view): how Ray Reconstruction's guides treat a primary hit.
#define RT_MIRROR_GUIDE_NONE 0u // Not a reflective metal: its own guides and motion.
#define RT_MIRROR_GUIDE_REFLECTION 1u // Motion follows the (curvature-aware) reflection.
#define RT_MIRROR_GUIDE_REPLACED 2u // Motion follows the reflection and primary surface replacement runs.
uint dlss_rr_debug_mirror_guide(HitData h, MaterialResult m, out float r_power);
uint rt_debug_mirror_guide = RT_MIRROR_GUIDE_NONE;
float rt_debug_mirror_power = 0.0; // 2 * curvature * reflection distance (> 0 convex).

// Gray: none; yellow: reflection motion, toward red on convex and blue on concave mirrors as 2kd grows to 1;
// green: replaced. Over the albedo's luminance.
vec3 debug_mirror_guide_color(uint p_guide, float p_power, vec3 p_albedo) {
	const vec3 palette[3] = vec3[](vec3(0.5), vec3(1.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0));
	vec3 color = palette[min(p_guide, 2u)];
	if (p_guide == RT_MIRROR_GUIDE_REFLECTION) {
		color = mix(color, p_power > 0.0 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.3, 1.0), clamp(abs(p_power), 0.0, 1.0));
	}
	return color * mix(0.3, 1.0, clamp(luminance(p_albedo), 0.0, 1.0));
}

// Debug inputs of a closest hit. p_tangent_space_normal is the unpacked normal map sample.
MaterialDebugInputs debug_material_inputs(HitData p_h, MaterialResult p_m, vec3 p_tangent_space_normal, vec3 p_tangent, vec3 p_bitangent, vec2 p_uv, float p_ao) {
	MaterialDebugInputs inputs;
	inputs.geometry_normal = p_h.geometry_normal;
	inputs.normal = p_m.normal;
	inputs.view_normal = normalize(mat3(scene_data_block.data.inv_view_matrix) * p_m.normal);
	inputs.tangent_space_normal = p_tangent_space_normal;
	inputs.tangent = p_tangent;
	inputs.bitangent = p_bitangent;
	inputs.uv = p_uv;
	inputs.albedo = p_m.albedo;
	inputs.ao = p_ao;
	inputs.roughness = p_m.roughness;
	inputs.metallic = p_m.metalness;
	inputs.specular = p_m.specular;
	inputs.emission = p_m.emissive;
	inputs.NdotV = max(dot(p_m.normal, -gl_WorldRayDirectionEXT), 0.0001);
	inputs.front_facing = p_h.is_front_face;
	inputs.depth = gl_HitTEXT / (scene_data_block.data.z_far - scene_data_block.data.z_near);
	if (int(get_rt_param(RT_PARAM_VIS_MODE)) == RT_VIS_MIRROR_GUIDES) {
		rt_debug_mirror_guide = dlss_rr_debug_mirror_guide(p_h, p_m, rt_debug_mirror_power);
	}
	return inputs;
}

void debug_visualize(int vis_mode, MaterialDebugInputs dbg, float alpha) {
	PathState ps = path_unpack(payload);
	vec3 V = -gl_WorldRayDirectionEXT;

	if (material_debug_is_material_mode(vis_mode)) {
		ps.radiance = material_debug_color(vis_mode, dbg);
	} else if (vis_mode == 1) {
		if (rt_hit_bounces(ps.packed_bounces_flags) == 0u) {
			ps.packed_bounces_flags = inc_total_bounce(ps.packed_bounces_flags);
			ps.hit_t = gl_HitTEXT;
			ps.offset_normal = dbg.geometry_normal;
			ps.next_ray_dir = reflect(gl_WorldRayDirectionEXT, dbg.geometry_normal);
			path_pack(payload, ps);
			return;
		} else {
			ps.radiance = dbg.geometry_normal * 0.5 + 0.5;
		}
	} else if (vis_mode == 13) {
		if (rt_hit_bounces(ps.packed_bounces_flags) == 0u) {
			if (dbg.roughness < MAX_DENOISER_SPECULAR_HIT_THRESHOLD) {
				ps.packed_bounces_flags = inc_total_bounce(ps.packed_bounces_flags);
				ps.radiance = vec3(0.1, 0.1, 0.4);
				ps.hit_t = gl_HitTEXT;
				ps.offset_normal = dbg.normal;
				ps.next_ray_dir = reflect(gl_WorldRayDirectionEXT, dbg.normal);
				path_pack(payload, ps);
				return;
			} else {
				ps.radiance = vec3(0.1, 0.1, 0.4);
			}
		} else {
			float spec_hit_t = gl_HitTEXT;
			float v = clamp(log(spec_hit_t + 1.0) / log(1000.0), 0.0, 1.0);
			vec3 color;
			if (v < 0.33) {
				color = mix(vec3(0.0, 0.0, 0.0), vec3(1.0, 0.0, 0.0), v * 3.0);
			} else if (v < 0.66) {
				color = mix(vec3(1.0, 0.0, 0.0), vec3(1.0, 1.0, 0.0), (v - 0.33) * 3.0);
			} else {
				color = mix(vec3(1.0, 1.0, 0.0), vec3(1.0, 1.0, 1.0), (v - 0.66) * 3.0);
			}
			ps.radiance = color;
		}
	} else if (vis_mode == RT_VIS_MIRROR_GUIDES) {
		ps.radiance = debug_mirror_guide_color(rt_debug_mirror_guide, rt_debug_mirror_power, dbg.albedo);
	} else if (vis_mode == RT_VIS_TEXTURE_MIP) {
		// Metallic mirrors show what they reflect, whose cone carries on as in shading.
		if (dbg.metallic >= 0.5 && dbg.roughness <= SINGULAR_ROUGHNESS_MAX && get_total_bounces(ps.packed_bounces_flags) < RT_GET_MAX_BOUNCES()) {
			ps.packed_bounces_flags = inc_total_bounce(ps.packed_bounces_flags);
			ps.hit_t = gl_HitTEXT;
			ps.offset_normal = dbg.geometry_normal;
			ps.next_ray_dir = reflect(gl_WorldRayDirectionEXT, dbg.normal);
			path_pack(payload, ps);
			return;
		}
		ps.radiance = debug_texture_mip_color(rt_debug_texture_mip, dbg.albedo);
	} else if (vis_mode == RT_VIS_DIRECTIONAL_SHADOW_BLOCKER) {
		ps.radiance = debug_directional_shadow_blocker(dbg.geometry_normal, rt_receiver_shadow_mask(RT_HIT_GEOMETRY_IDX));
	} else if (vis_mode == RT_VIS_DYNAMIC_GEOMETRY) {
		vec3 color = debug_dynamic_geometry(geometries[RT_HIT_GEOMETRY_IDX].debug_state, dbg.albedo, dbg.NdotV);
		if ((ps.packed_bounces_flags & PEEL_RAY_FLAG) != 0u) {
			debug_dynamic_geometry_peel(ps, color, alpha);
			return;
		}
		ps.radiance = color;
	} else if (vis_mode == RT_VIS_VOLUMETRIC_FOG || vis_mode == RT_VIS_VOLUMETRIC_FOG_TRANSMITTANCE) {
		vec3 world_hit = gl_WorldRayOriginEXT + gl_WorldRayDirectionEXT * gl_HitTEXT;
		ps.radiance = rt_volumetric_fog_debug(vis_mode, rt_volumetric_fog_at(world_hit, rt_world_to_view(world_hit)));
	} else if (vis_mode == 22) {
		// BRDF below-hemisphere fallback visualization. Reflects the two-layer
		// recovery applied in shade_and_bounce:
		//   Layer 1 - shading-normal clamp toward geometry (energy preserving
		//             but flattens detail at grazing angles)
		//   Layer 2 - mirror rejected directions across the geometry plane
		//             (biased; reuses the rejected sample's BRDF weight)
		//
		//
		// Color legend (ordered cleanest -> most biased):
		//   green   = no rejection in either pass (no fallback needed)
		//   blue    = clamp alone resolves rejection (energy preserving)
		//   yellow  = clamp + mirror (one lobe still mirrored after clamp)
		//   red     = clamp + mirror (both lobes mirrored - most biased pixel)
		//
		// Production output is never black anymore -- yellow/red just indicate
		// where the cheaper Layer-1 clamp could not catch the bump and the
		// biased Layer-2 mirror had to step in. Raise
		// RT_SHADING_NORMAL_CLAMP_THRESHOLD if yellow/red dominate.
		vec3 final_normal = dbg.normal;
		vec3 geometry_normal = dbg.geometry_normal;
		MaterialProperties dbg_mat = material_properties(dbg.albedo, dbg.metallic, dbg.roughness, dbg.specular,
				vec3(0.0), rt_entry_material_flags(RT_HIT_GEOMETRY_IDX), dbg.NdotV);

		vec3 dbg_dir;
		vec3 dbg_weight;
		// Draw both random pairs up front so each (specular/diffuse) test in
		// the un-clamped and clamped pass uses the exact same numbers.
		vec2 u_spec_rng = rand2(ps.rng_state);
		vec2 u_diff_rng = rand2(ps.rng_state);

		bool u_spec_ok = evalIndirectCombinedBRDF(u_spec_rng, final_normal, geometry_normal, V, dbg_mat, SPECULAR_TYPE, dbg_dir, dbg_weight, vec4(0.0));
		bool u_diff_ok = evalIndirectCombinedBRDF(u_diff_rng, final_normal, geometry_normal, V, dbg_mat, DIFFUSE_TYPE, dbg_dir, dbg_weight, vec4(0.0));

		// Uses the same threshold as shade_and_bounce so the visualization
		// stays in sync with production sampling.
		vec3 N_clamped = clampShadingNormal(final_normal, geometry_normal, V, RT_SHADING_NORMAL_CLAMP_THRESHOLD);
		bool c_spec_ok = evalIndirectCombinedBRDF(u_spec_rng, N_clamped, geometry_normal, V, dbg_mat, SPECULAR_TYPE, dbg_dir, dbg_weight, vec4(0.0));
		bool c_diff_ok = evalIndirectCombinedBRDF(u_diff_rng, N_clamped, geometry_normal, V, dbg_mat, DIFFUSE_TYPE, dbg_dir, dbg_weight, vec4(0.0));

		bool all_uncl_ok = u_spec_ok && u_diff_ok;
		bool all_cl_ok = c_spec_ok && c_diff_ok;
		bool any_cl_ok = c_spec_ok || c_diff_ok;

		if (all_uncl_ok) {
			ps.radiance = vec3(0.0, 1.0, 0.0);
		} else if (all_cl_ok) {
			ps.radiance = vec3(0.0, 0.4, 1.0);
		} else if (any_cl_ok) {
			ps.radiance = vec3(1.0, 1.0, 0.0);
		} else {
			ps.radiance = vec3(1.0, 0.0, 0.0);
		}
	}

	ps.packed_bounces_flags = set_path_terminated(ps.packed_bounces_flags);
	path_pack(payload, ps);
}
#endif // RT_DEBUG_ENABLED

// ============================================================================
// SHADE AND BOUNCE
// ============================================================================

bool surface_is_unshaded(uint geometry_idx) {
#ifdef MODE_UNSHADED
	return true;
#else
	return (rt_entry_material_flags(geometry_idx) & RT_MAT_FLAG_UNSHADED) != 0u;
#endif
}

// Ambient and reflection lighting for max_bounces == 0, which never traces the
// sky. Mirrors the rasterizer (scene_forward_clustered.glsl): ambient source,
// sky contribution, reflection source, specular occlusion and DFG weighting.
vec3 ambient_approx(vec3 N, vec3 V, MaterialResult m, MaterialProperties material) {
	uint flags = scene_data_block.data.flags;
	vec4 ambient_color_energy = scene_data_block.data.ambient_light_color_energy;
	float sky_scale = scene_data_block.data.IBL_exposure_normalization * ambient_color_energy.a;
	float roughness = material.roughness;

	vec3 ambient = vec3(0.0);
	if ((flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT) != 0u) {
		ambient = ambient_color_energy.rgb;
		if ((flags & SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP) != 0u) {
			vec3 sky_ambient = radiance_octmap_sample(rt_sky_oct_uv(N), 1.0) * sky_scale;
			ambient = mix(ambient, sky_ambient, scene_data_block.data.ambient_color_sky_mix);
		}
	}

	vec3 specular = vec3(0.0);
	if ((flags & SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP) != 0u) {
		vec3 ref_vec = mix(reflect(-V, N), N, roughness * roughness);
		float horizon = min(1.0 + dot(ref_vec, N), 1.0);
		specular = radiance_octmap_sample(rt_sky_oct_uv(ref_vec), sqrt(roughness)) * sky_scale * horizon * horizon;

		float specular_occlusion = min(dot(ambient, vec3(0.3, 0.59, 0.11)) * 8.0, 1.0);
		float reflective_f = (1.0 - roughness) * material.metalness;
		specular_occlusion = max(min(reflective_f * specular_occlusion * 10.0, 1.0), specular_occlusion);

		specular *= specular_occlusion;
		if (material.diffuseMode == GODOT_DIFFUSE_TOON) {
			specular *= m.specular * material.metalness * material.baseColor * 2.0;
		} else {
			vec3 f0 = materialSpecularF0(material);
			vec2 env_brdf = rt_prefiltered_dfg(roughness, clamp(dot(N, V), 0.0001, 1.0));
			float f90 = clamp(50.0 * f0.g, material.metalness, 1.0);
			specular *= material.energyCompensation * ((f90 - f0) * env_brdf.x + f0 * env_brdf.y);
		}
	}

	vec3 diffuse = materialDiffuseReflectance(material) * ambient;
	if (material.clearcoat > 0.0 && material.diffuseMode != GODOT_DIFFUSE_TOON) {
		// The coat's sky reflection on the vertex normal, weighted by its Fresnel (raster cc_specular_light).
		float coat_fresnel = clearcoatFresnel(material.clearcoat, dot(material.coatNormal, V));
		diffuse *= 1.0 - coat_fresnel;
		specular *= 1.0 - coat_fresnel;
		if ((flags & SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP) != 0u) {
			vec3 cc_ref_vec = mix(reflect(-V, material.coatNormal), material.coatNormal, material.clearcoatAlpha);
			specular += radiance_octmap_sample(rt_sky_oct_uv(cc_ref_vec), sqrt(material.clearcoatAlpha)) * sky_scale * coat_fresnel;
		}
	}
	return diffuse + specular;
}

// Solid-angle density with which sample_surface_continuation() draws L off the base, mirroring
// its lobe choice: the specular lobe by GGX VNDF reflection, the diffuse one cosine-weighted.
// Probability of a bounce ray passing through the surface (back lighting): the transmitted
// share of the base's reflected and transmitted light.
float backlight_lobe_probability(MaterialProperties material) {
	if (!rt_material_feature(RT_MATERIAL_FEATURE_BACK_LIGHTING)) {
		return 0.0;
	}
	float back_lum = luminance(backlightTransmittance(material));
	if (back_lum <= 0.0) {
		return 0.0;
	}
	float lum = back_lum + luminance(materialSpecularF0(material)) + luminance(materialDiffuseReflectance(material));
	return clamp(back_lum / lum, 0.01, 0.99);
}

// The density of the reflection lobes alone.
float reflection_continuation_pdf(vec3 N, vec3 V, vec3 L, MaterialProperties material) {
	float NdotL = dot(N, L);
	float NdotV = dot(N, V);
	if (NdotL <= 0.0) {
		return 0.0;
	}
	vec3 specular_f0 = materialSpecularF0(material);
	vec3 diffuse_reflectance = materialDiffuseReflectance(material);
	float specular_lum = luminance(specular_f0);
	float diffuse_lum = luminance(diffuse_reflectance);
	float p_spec;
	if (diffuse_lum < 0.0001) {
		p_spec = 1.0;
	} else if (specular_lum < 0.0001) {
		p_spec = 0.0;
	} else {
		p_spec = clamp(specular_lum / (specular_lum + diffuse_lum), 0.01, 0.99);
	}
	float pdf = (1.0 - p_spec) * NdotL / PI;
	if (p_spec > 0.0) {
		float alpha = material.roughness * material.roughness;
		if (alpha <= 0.0) {
			return 1e30; // a mirror: only the reflection ray finds the light
		}
		vec3 H = normalize(V + L);
		vec3 Ns = dot(material.specularNormal, material.specularNormal) > 0.5 ? material.specularNormal : N;
		pdf += p_spec * (material.anisotropy > 0.0 ? anisoGGXReflectionPdf(Ns, material.anisoTangent, V, L, alpha, material.anisotropy)
													  : sampleGGXVNDFReflectionPdf(alpha, alpha * alpha, max(dot(Ns, H), 0.0), max(dot(Ns, V), 0.0), max(dot(L, H), 0.0)));
	}
	return pdf;
}

// The continuation densities below call each lobe's density once, whichever branch needs it: drivers inline every
// call site, and these nest, so two sites per level were eight copies of the reflection density per caller.
float opaque_continuation_pdf(vec3 N, vec3 V, vec3 L, MaterialProperties material) {
	float p_back = backlight_lobe_probability(material);
	float reflection = reflection_continuation_pdf(N, V, L, material);
	if (p_back > 0.0) {
		return (1.0 - p_back) * reflection + p_back * max(-dot(N, L), 0.0) / PI;
	}
	return reflection;
}

// Probability of a bounce ray passing through a transmissive surface: the transmitted share of its
// light at this view, by the Fresnel at the shading normal (pbrt's dielectric picks reflection with
// probability F). Head-on shares (F0) sent water's reflection 2% of the rays at every angle, each
// weighted F / 0.02, up to fifteen times, at grazing views: sky glints speckled over open water.
float transmission_lobe_probability(MaterialProperties material, vec3 N, vec3 V) {
	if (material.transmissivness <= 0.0) {
		return 0.0;
	}
	vec3 f0 = materialSpecularF0(material);
	float fr = luminance(evalFresnel(f0, godotF90(f0, material.metalness), clamp(abs(dot(N, V)), 0.0, 1.0)));
	float trans_lum = luminance(material.baseColor) * material.transmissivness * (1.0 - fr);
	float lum = trans_lum + fr + luminance(materialDiffuseReflectance(material)) + luminance(backlightTransmittance(material));
	return lum > 0.0 ? clamp(trans_lum / lum, 0.01, 0.99) : 0.0;
}

// Light through a drop on a thin pane (rain on glass, raytracing_rain_inc.glsl rain_glass()): in through the drop's curved surface (air to water, n 1.333), out through the
// flat pane (water to glass to air: a thin parallel pane leaves only water to air). p_dir: the ray's direction;
// p_drop: the drop's outward normal; p_flat: the pane's normal on the drop's side. Total internal reflection at the
// pane sends the light back out (the dark rim a drop shows); then the result points to the drop's side.
vec3 rain_drop_refract(vec3 p_dir, vec3 p_drop, vec3 p_flat) {
	vec3 nd = dot(p_dir, p_drop) < 0.0 ? p_drop : -p_drop;
	vec3 t1 = refract(p_dir, nd, 1.0 / 1.333);
	if (dot(t1, t1) <= 0.0) {
		return reflect(p_dir, nd);
	}
	vec3 nf = dot(t1, p_flat) < 0.0 ? p_flat : -p_flat;
	vec3 t2 = refract(t1, nf, 1.333);
	return dot(t2, t2) > 0.0 ? normalize(t2) : normalize(reflect(t1, nf));
}

// The reflection and back light lobes' density. The thin transmission lobe adds none: no light
// sample draws its directions (a ray through it weighs what it finds in full).
float base_continuation_pdf(vec3 N, vec3 V, vec3 L, MaterialProperties material) {
	float p_trans = transmission_lobe_probability(material, N, V);
	return (1.0 - p_trans) * opaque_continuation_pdf(N, V, L, material);
}

// The same with the coat lobe, taken with probability clearcoatLobeProbability().
float surface_continuation_pdf_unhaired(vec3 N, vec3 V, vec3 L, MaterialProperties material) {
	float p_coat = clearcoatLobeProbability(material, V);
	float base = base_continuation_pdf(N, V, L, material);
	if (p_coat <= 0.0) {
		return base;
	}
	return (1.0 - p_coat) * base + p_coat * clearcoatPdf(material, V, L);
}

// And the hair fibres, taken with the probability of the hair mask (sample_surface_continuation()).
float surface_continuation_pdf(vec3 N, vec3 V, vec3 L, MaterialProperties material) {
	float unhaired = 0.0;
	if (material.hair < 1.0) {
		unhaired = surface_continuation_pdf_unhaired(N, V, L, material);
	}
	if (material.hair <= 0.0) {
		return unhaired;
	}
	float pdf = material.hair * hairPdf(material, L, V);
	if (material.hair < 1.0) {
		pdf += (1.0 - material.hair) * unhaired;
	}
	return pdf;
}

// Power heuristic (Veach 1997) for one sample from each of two strategies.
float rt_mis_power(float p_this, float p_other) {
	float a = p_this * p_this;
	float b = p_other * p_other;
	return (a + b) > 0.0 ? a / (a + b) : 1.0;
}

// One next event estimation sample of the emissive surfaces at a shaded point: a triangle by the
// light it sends, a point on it uniformly, weighed against the bounce
// ray by multiple importance sampling (power heuristic). Returns the contribution, shadowed.
vec3 lights_emissive_sample(vec3 p_origin, vec3 N, vec3 V, MaterialProperties material, uint p_shadow_mask, inout uint rng_state) {
	uint b = rt_light_grid[9];
	uint n = b == 0u ? 0u : rt_light_grid[b];
	if (n == 0u || !(rt_emissive_total() > 0.0)) {
		return vec3(0.0);
	}
#ifdef RT_EMISSIVE_POOL
	// One of the points drawn for the whole frame before the trace (emissive_pool.glsl), each as likely as the draw below.
	RTEmissiveSample light;
	if (!rt_emissive_pool_sample(rt_emissive_pool_place(rand(rng_state), RT_EMISSIVE_POOL_RECORDS), p_origin, light)) {
		return vec3(0.0);
	}
	vec3 L = light.direction;
	if (dot(N, L) <= 0.0 && !godotShadesBackfacingLight(material)) {
		return vec3(0.0);
	}
	float dist = light.dist;
	float pdf_l = light.pdf;
	vec3 Le = light.radiance;
#else
	RTEmissivePick pick;
	if (!rt_emissive_pick(rand(rng_state), pick)) {
		return vec3(0.0);
	}
	uint base = pick.base;
	GeometryData geom = pick.geom;
	uint i0 = pick.i0;
	uint i1 = pick.i1;
	uint i2 = pick.i2;
	vec2 r = rand2(rng_state);
	float sr = sqrt(r.x);
	vec3 bary = vec3(1.0 - sr, sr * (1.0 - r.y), sr * r.y);
	vec3 p_light = pick.p0 * bary.x + pick.p1 * bary.y + pick.p2 * bary.z;
	vec3 to_light = p_light - p_origin;
	float dist = length(to_light);
	if (!(dist > 1e-4)) {
		return vec3(0.0);
	}
	vec3 L = to_light / dist;
	if (dot(N, L) <= 0.0 && !godotShadesBackfacingLight(material)) {
		return vec3(0.0);
	}
	// The surface's normal there, as a hit would shade it (mat3(gl_ObjectToWorldEXT), columns normalized).
	vec3 n_light = pick.normal;
	if (geom.normal_byte_offset != OFFSET_NONE) {
		vec3 n_obj = fetch_tbn(geom, i0, i1, i2, bary).normal;
		vec3 n_world = vec3(
				dot(uintBitsToFloat(uvec3(rt_light_grid[base + 0u], rt_light_grid[base + 1u], rt_light_grid[base + 2u])), n_obj),
				dot(uintBitsToFloat(uvec3(rt_light_grid[base + 4u], rt_light_grid[base + 5u], rt_light_grid[base + 6u])), n_obj),
				dot(uintBitsToFloat(uvec3(rt_light_grid[base + 8u], rt_light_grid[base + 9u], rt_light_grid[base + 10u])), n_obj));
		if (dot(n_world, n_world) > 0.0) {
			n_light = normalize(n_world);
		}
	}
	// Bounce rays cull back faces: only the side they can hit emits towards p_origin. The
	// front side is the one the vertex normals face (the back one for cull-front materials).
	if (!rt_emissive_faces(rt_light_grid[base + 13u], n_light, L)) {
		return vec3(0.0);
	}
	float pdf_l = rt_emissive_solid_angle_pdf(pick.pdf_area, pick.normal, to_light);
	if (!(pdf_l > 0.0) || isinf(pdf_l)) {
		return vec3(0.0);
	}

	// The emitted radiance at the point, as a bounce ray hitting it would read it.
	MaterialData mat = rt_entry_material(pick.geometry_idx);
	vec2 uv = fetch_uv(geom, i0, i1, i2, bary);
	vec2 uv2 = vec2(0.0);
	if ((mat.flags & RT_MAT_FLAG_EMISSION_UV2) != 0u) {
		uv2 = fetch_uv_at(geom, geom.uv2_byte_offset, geom.uv2_scale_packed, i0, i1, i2, bary);
	}
	vec3 obj_pos = fetch_object_position(geom, i0) * bary.x + fetch_object_position(geom, i1) * bary.y + fetch_object_position(geom, i2) * bary.z;
	MaterialUV muv = material_uv_compute(material_uv1_channel(mat), uv, obj_pos, n_light, p_light, n_light);
	muv.cone_grad = false;
	muv.cone_lod = RT_TEXTURE_LOD_BASE;
	vec3 Le = material_emission(mat, muv, uv2, p_light, n_light) * scene_data_block.data.emissive_exposure_normalization * rt_material_emission_indirect(mat);
	if (all(lessThanEqual(Le, vec3(0.0)))) {
		return vec3(0.0);
	}
#endif // RT_EMISSIVE_POOL

	vec3 brdf_diffuse, brdf_specular;
	evalCombinedBRDFSeparate(N, L, V, material, brdf_diffuse, brdf_specular);
	vec3 f = brdf_diffuse + brdf_specular; // NdotL included
	if (all(lessThanEqual(f, vec3(0.0)))) {
		return vec3(0.0);
	}
	float w = rt_mis_power(pdf_l, rt_pt_continuation_pdf(N, V, L, material));
#ifdef RT_SHADOW_DEFER_NEE
	rt_shadow_push(rt_shadow_origin(p_origin, L), L, max(dist * 0.999 - 0.002, 0.0), p_shadow_mask, -1.0, f * Le * (w / pdf_l), vec3(1.0));
	return vec3(0.0);
#else
	vec3 vis = lights_trace_shadow_ray(rt_shadow_origin(p_origin, L), L, max(dist * 0.999 - 0.002, 0.0), p_shadow_mask, rng_state);
	return f * Le * vis * (w / pdf_l);
#endif
}

// Whether a bounce ray from p_origin along p_dir would leave the scene (raytracing_sky_nee_inc.glsl): the bounce rays'
// own mask and back-face culling, stopped by everything they would hit (SKY_SHADOW_FLAG), through cut-out holes,
// filtered by the blended surfaces they peel (RT_SKY_VISIBILITY_MASK),
// and through the simulated gas by its transmittance (ratio tracking), whose scattering the bounce ray would draw.
vec3 rt_sky_visibility(vec3 p_origin, vec3 p_dir, inout uint rng_state) {
#ifdef RT_STAGE_SHADE
	return vec3(0.0); // never called in a shade kernel: its ray waits for the resume pass (shade_local_surface())
#else
	rt_leaf_count(RT_LEAF_COUNT_SKY_RAYS);
	PathPayloadKept saved_payload = rt_payload_keep(payload);
	PathState shadow_ps;
	shadow_ps.bsdf_pdf = 0.0;
	shadow_ps.radiance = vec3(0.0);
	shadow_ps.throughput = vec3(1.0);
	shadow_ps.packed_bounces_flags = set_shadow_ray(0u) | SKY_SHADOW_FLAG;
	shadow_ps.rng_state = rng_state;
	shadow_ps.hit_t = 0.0;
	shadow_ps.offset_normal = vec3(0.0, 0.0, 1.0);
	shadow_ps.next_ray_dir = vec3(0.0, 0.0, 1.0);
	path_pack(payload, shadow_ps);
	uint flags = RT_SKY_VISIBILITY_RAY_FLAGS | gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT;
#ifdef USE_SER
	hitObjectEXT hitObject;
	hitObjectTraceRayEXT(hitObject, tlas, flags, RT_SKY_VISIBILITY_MASK, rt_sbt_ray_type(shadow_ps.packed_bounces_flags), RT_SBT_STRIDE, 0, p_origin, 0.001, p_dir, 10000.0, 0);
	vec3 visibility = hitObjectIsHitEXT(hitObject) ? vec3(0.0) : path_unpack(payload).throughput;
	rt_payload_restore(payload, saved_payload);
#else
	traceRayEXT(tlas, flags, RT_SKY_VISIBILITY_MASK, rt_sbt_ray_type(shadow_ps.packed_bounces_flags), RT_SBT_STRIDE, 0, p_origin, 0.001, p_dir, 10000.0, 0);
	// The miss shader copies the shadow ray's throughput to its radiance; a hit leaves it 0.
	vec3 visibility = path_unpack(payload).radiance;
	rt_payload_restore(payload, saved_payload);
#endif
	if (all(lessThanEqual(visibility, vec3(0.0)))) {
		return vec3(0.0);
	}
	return visibility * rt_volume_transmittance(p_origin, p_dir, 10000.0, rng_state);
#endif
}

// rendering/pathtracing/sky_light_sampling_by_need: whether a hit after p_total_bounces bounces leaves the sky to its
// bounce ray, which then counts it in full (rt_sky_pdf_counts_whole(), the miss shader). Only the camera's hits: a
// path's last one has no bounce ray. Not surfaces whose light samples follow another model than their bounce ray does
// (back light, toon, wrap, hair cards, a coat) or whose bounce walks under the skin: leaving the sample out would change their
// brightness.
bool rt_sky_left_to_bounce(uint p_total_bounces, MaterialProperties material) {
	return p_total_bounces == 0u && rt_sky_is_even() && !godotShadesBackfacingLight(material) && material.clearcoat <= 0.0 && material.subsurface <= 0.5;
}

// One next event estimation sample of the sky at a shaded point (raytracing_sky_nee_inc.glsl): a direction drawn
// by the sky's brightness, the surface's whole response to it (as the lights: back light, coat, hair included),
// weighed against the bounce ray by the power heuristic over the same density the miss shader weighs that ray with
// (surface_continuation_pdf()). Returns the light it brings if nothing is in the way, with the origin and direction
// of its one visibility ray (rt_sky_visibility()); 0 when it brings none and needs no ray.
vec3 rt_sky_light_candidate(vec3 p_origin, vec3 N, vec3 V, MaterialProperties material, inout uint rng_state, out vec3 r_origin, out vec3 r_dir) {
	float pdf_l;
	vec3 L = rt_sky_sample(rand2(rng_state), pdf_l);
	r_origin = p_origin;
	r_dir = L;
	if (!(pdf_l > 0.0)) {
		return vec3(0.0);
	}
	if (dot(N, L) <= 0.0 && !godotShadesBackfacingLight(material)) {
		return vec3(0.0);
	}
	vec3 brdf_diffuse, brdf_specular;
	evalCombinedBRDFSeparate(N, L, V, material, brdf_diffuse, brdf_specular);
	vec3 f = brdf_diffuse + brdf_specular; // NdotL included
	if (all(lessThanEqual(f, vec3(0.0)))) {
		return vec3(0.0);
	}
	r_origin = rt_shadow_origin(p_origin, L);
	vec3 Le = rt_sky_bounce_radiance(r_origin, L);
	if (all(lessThanEqual(Le, vec3(0.0)))) {
		return vec3(0.0);
	}
	float w = rt_mis_power(pdf_l, rt_pt_continuation_pdf(N, V, L, material));
	return f * Le * (w / pdf_l);
}

// The multiple importance sampling weight of emission a bounce ray found on p_geometry_idx at
// p_hit, drawn from p_from with density p_bsdf_pdf (0: no light sample was taken, weight 1).
float rt_emissive_hit_weight(uint p_geometry_idx, uint p_prim, vec3 p_from, vec3 p_hit, float p_bsdf_pdf) {
	if (!(p_bsdf_pdf > 0.0)) {
		return 1.0;
	}
	uint e = rt_emissive_entry_of(p_geometry_idx);
	if (e == 0u) {
		return 1.0;
	}
	GeometryData geom = geometries[p_geometry_idx];
	rt_resolve_streamed(geom, p_prim);
	vec3 p0, p1, p2;
	uint i0, i1, i2;
	rt_emissive_triangle(rt_emissive_entry_base(e - 1u), geom, p_prim, p0, p1, p2, i0, i1, i2);
	float pdf_l = rt_emissive_pdf(e - 1u, p0, p1, p2, p_from, p_hit);
	return rt_mis_power(p_bsdf_pdf, pdf_l);
}

// The shadow terminator of smooth-shaded meshes: the interpolated normal faces a light while the flat
// triangle under it already turns away, so its shadow ray starts below the surface the normals describe
// and hits the neighbouring triangles. Under a grazing sun a coarse, ridged mesh (bark) breaks into
// whole triangles of black. Raster hides it with shadow-map bias. Hanika, "Hacking the Shadow
// Terminator", Ray Tracing Gems II (2021), ch. 4: lift the shadow ray's origin onto the curved surface
// the vertex normals imply, by projecting the hit onto each vertex's tangent plane where it lies below
// it and blending those by the barycentrics. Points already above every tangent plane do not move.
// Taken before the material runs, while the triangle is at hand: rt_hit_lift is what to subtract from the hit, and
// rt_hit_flat is rt_shadow_flat for rt_shadow_origin(): the triangle's flat normal on the shaded side times its size, and
// how hollow the surface is over it; 0 where it is not, or where the vertex normals lean over 25 degrees from the triangle
// (bent on purpose, as on foliage cards).
// A dice mesh's triangles are small flat pieces of a base triangle: the bend over each is close to none, but the surface
// is as faceted as its base mesh, so both lifts are the base triangle's, at the hit's place on it.
vec3 rt_hit_lift = vec3(0.0);
vec4 rt_hit_flat = vec4(0.0);
void rt_terminator_lift(HitData h) {
	rt_hit_lift = vec3(0.0);
	rt_hit_flat = vec4(0.0);
#ifdef ENABLE_INTERSECTION_SHADERS
	if ((geometries[h.geometry_idx].flags & FLAG_PROCEDURAL) != 0u) {
		return;
	}
#endif
#ifdef RT_LSS
	if (rt_lss_hit) {
		return;
	}
#endif
	if (!rt_hit_has_normals) {
		return;
	}
	vec3 bary = vec3(1.0 - attribs.x - attribs.y, attribs.x, attribs.y);
	mat4x3 o2w = gl_ObjectToWorldEXT;
	mat3 nm = mat3(normalize(o2w[0]), normalize(o2w[1]), normalize(o2w[2]));
	vec3 o0 = rt_hit_p0, o1 = rt_hit_p1, o2 = rt_hit_p2;
	vec3 m0 = rt_hit_n0, m1 = rt_hit_n1, m2 = rt_hit_n2;
	GeometryData geom = geometries[h.geometry_idx];
	const bool diced = (geom.flags & FLAG_DICED) != 0u;
	if (diced) {
		// Dice meshes are never compressed or streamed.
		uint i0 = Uint32Buffer(packUint2x32(uvec2(geom.prev_vertex_address_lo, geom.prev_vertex_address_hi))).v[uint(RT_HIT_PRIMITIVE_ID)] * 3u;
		o0 = fetch_object_position(geom, i0);
		o1 = fetch_object_position(geom, i0 + 1u);
		o2 = fetch_object_position(geom, i0 + 2u);
		m0 = fetch_tbn_uncompressed_vertex(geom, i0).normal;
		m1 = fetch_tbn_uncompressed_vertex(geom, i0 + 1u).normal;
		m2 = fetch_tbn_uncompressed_vertex(geom, i0 + 2u).normal;
	}
	vec3 p0 = o2w * vec4(o0, 1.0);
	vec3 p1 = o2w * vec4(o1, 1.0);
	vec3 p2 = o2w * vec4(o2, 1.0);
	vec3 n0 = normalize(nm * m0);
	vec3 n1 = normalize(nm * m1);
	vec3 n2 = normalize(nm * m2);
	vec3 p = h.hit_pos;
	if (diced) {
		vec3 base_cross = cross(p1 - p0, p2 - p0);
		float base_cross2 = dot(base_cross, base_cross);
		if (!(base_cross2 > 0.0)) {
			return;
		}
		bary.y = clamp(dot(cross(p - p0, p2 - p0), base_cross) / base_cross2, 0.0, 1.0);
		bary.z = clamp(dot(cross(p1 - p0, p - p0), base_cross) / base_cross2, 0.0, 1.0 - bary.y);
		bary.x = 1.0 - bary.y - bary.z;
	}
	// Back faces of side-checked materials shade with the flipped normal: lift towards that side.
	float side = dot(bary.x * n0 + bary.y * n1 + bary.z * n2, h.geometry_normal) < 0.0 ? -1.0 : 1.0;
	n0 *= side;
	n1 *= side;
	n2 *= side;
	// The hit's height over each corner's tangent plane.
	vec3 rise = vec3(dot(p - p0, n0), dot(p - p1, n1), dot(p - p2, n2));
	// Keep it local: a lift past a fraction of the triangle's size means a broken normal, not curvature.
	float size = max(max(distance(p0, p1), distance(p1, p2)), distance(p2, p0));
	vec3 e01 = normalize(p1 - p0), e12 = normalize(p2 - p1), e20 = normalize(p0 - p2);
	float hollow = max(max(max(dot(e01, n0), -dot(e20, n0)), max(dot(e12, n1), -dot(e01, n1))), max(dot(e20, n2), -dot(e12, n2)));
	if (diced) {
		// The corners stand displaced by the relief, each by its own height, which their normals leave out: read
		// against them, flat ground would count as bent and its relief's own shadows would be lifted away. The bend
		// between two corners' normals along their edge does not have that tilt; along an arc each end rises over the
		// other's tangent plane by half of it.
		vec3 bend = 0.5 * vec3(dot(p1 - p0, n0 - n1), dot(p2 - p1, n1 - n2), dot(p0 - p2, n2 - n0));
		rise = vec3(bary.y * bend.x + bary.z * bend.z, bary.z * bend.y + bary.x * bend.x, bary.x * bend.z + bary.y * bend.y);
		hollow = 0.5 * max(max(dot(e01, n0 - n1), dot(e12, n1 - n2)), dot(e20, n2 - n0));
	}
	rise = min(vec3(0.0), rise);
	vec3 lift = bary.x * rise.x * n0 + bary.y * rise.y * n1 + bary.z * rise.z * n2;
	// Under half a degree the mesh is flat here (normals stored in 16 bits).
	if (hollow > 0.01) {
		vec3 flat_normal = cross(e01, e12);
		float area = length(flat_normal);
		float facing = dot(flat_normal, h.geometry_normal);
		if (area > 0.0 && abs(facing) > 0.9 * area) {
			rt_hit_flat = vec4(flat_normal * ((facing < 0.0 ? -size : size) / area), hollow);
		}
	}
	float len = length(lift);
	if (len > 0.25 * size) {
		lift *= 0.25 * size / len;
	}
	rt_hit_lift = lift;
}

// p_is_indirect: the path made a diffuse bounce, scaling lights by indirect_energy and emission by emission_indirect.
// p_bsdf_pdf: PathState::bsdf_pdf of the ray that hit (0: the emission counts in full).
#ifdef RT_STAGE_SHADE
// rendering/pathtracing/path_core 2: what a shade kernel leaves for the resume pass (raygen), which traces the rays a
// compute shader cannot (the shade kernel's main() stores these). The sky's visibility ray waits too: the hit's light is
// kept with it blocked (the payload, rt_sh_radiance) and through (rt_sh_radiance_open), each formed as the hit forms it.
bool rt_sh_tail = false; // the hit reached its end: the shadow queue (rt_shadow_req) waits
bool rt_sh_peel = false;
vec3 rt_sh_radiance = vec3(0.0);
vec3 rt_sh_light_scale = vec3(0.0);
uint rt_sh_rng = 0u;
bool rt_sh_sky_pending = false;
vec3 rt_sh_sky_origin = vec3(0.0);
vec3 rt_sh_sky_dir = vec3(0.0, 0.0, 1.0);
uint rt_sh_sky_rng = 0u;
vec3 rt_sh_lit_open = vec3(0.0);
vec3 rt_sh_radiance_open = vec3(0.0);
#endif

#ifdef RT_SKY_RESOLVE_AT_END
// rendering/pathtracing/sky_ray_at_end: the sky sample's visibility ray waits for the end of the hit, with the queued
// shadow rays. rt_sky_req_light is the light it brings if nothing is in the way; 0 when there is no ray to trace.
vec3 rt_sky_req_light = vec3(0.0);
vec3 rt_sky_req_origin = vec3(0.0);
vec3 rt_sky_req_dir = vec3(0.0, 0.0, 1.0);
#endif

vec3 shade_local_surface(HitData h, MaterialResult m, vec3 N, vec3 V, bool p_is_indirect, uint p_total_bounces, float p_bsdf_pdf, inout uint rng_state) {
	float emission_weight = p_is_indirect ? m.emission_indirect : 1.0;
	if (surface_is_unshaded(h.geometry_idx)) {
		return (m.albedo + m.emissive) * emission_weight;
	}
	if (p_bsdf_pdf > 0.0 && any(notEqual(m.emissive, vec3(0.0)))) {
		// The emissive surfaces' light sample at the last vertex found this light too.
		emission_weight *= rt_emissive_hit_weight(h.geometry_idx, RT_HIT_PRIMITIVE_ID, gl_WorldRayOriginEXT, h.hit_pos, p_bsdf_pdf);
	}
	vec3 lit = m.emissive * emission_weight;
	MaterialProperties material = material_properties_from_result(h, m, N, V);
	uint light_count = uint(get_rt_param(RT_PARAM_LIGHT_COUNT));
	vec3 hit_pos_offset = offset_ray_origin(h.hit_pos - rt_hit_lift, h.geometry_normal, gl_HitTEXT);
	rt_set_shadow_origins(hit_pos_offset, offset_ray_origin(h.hit_pos, -h.geometry_normal, gl_HitTEXT), h.geometry_normal);
	rt_shadow_flat = rt_hit_flat;
	uint layers = geometries[h.geometry_idx].layers;
	uint shadow_mask = rt_receiver_shadow_mask(h.geometry_idx);
#ifdef RT_SHADOW_DEFER_NEE
	uint light_req = 0xFFFFFFFFu; // the lights' queued shadow ray (the hit's first, 0), if they queued one (rt_shadow_select_sky())
#endif
	if (RT_GET_MAX_BOUNCES() == 0u) {
		// Direct only: one ray per light group, plus the rasterizer's ambient.
		lit += lights_evaluate_direct_lighting_per_group(hit_pos_offset, N, V, material,
				rng_state, p_is_indirect, light_count, layers, shadow_mask);
		lit += ambient_approx(N, V, m, material);
	} else if (rt_pt_defers_lights(h.hit_pos, hit_pos_offset, material, layers, shadow_mask)) {
		// ReSTIR PT (raytracing_restir_pt_inc.glsl): the positional light's sample also goes to the reservoirs.
		lit += rt_pt_x1_lights(hit_pos_offset, N, V, material, rng_state, light_count, layers, shadow_mask);
	} else {
#ifdef RT_SHADOW_DEFER_NEE
		light_req = rt_shadow_req_count;
#endif
		lit += lights_evaluate_direct_lighting(hit_pos_offset, N, V, material,
				rng_state, p_is_indirect, light_count, layers, shadow_mask);
#ifdef RT_SHADOW_DEFER_NEE
		light_req = rt_shadow_req_count > light_req ? light_req : 0xFFFFFFFFu;
#endif
	}
	if (rt_emissive_count() > 0u) {
		lit += lights_emissive_sample(hit_pos_offset, N, V, material, shadow_mask, rng_state);
	}
#ifdef RT_LEAF_COUNT
	if (RT_GET_MAX_BOUNCES() > 0u && rt_sky_nee_active() && rt_sky_left_to_bounce(p_total_bounces, material)) {
		rt_leaf_count(RT_LEAF_COUNT_SKY_NEED_OUT);
	}
#endif
	// Under bounces only: every vertex that bounces sampled the sky here, or left it to its bounce
	// (rt_sky_left_to_bounce()), which the miss shader's weight relies on.
	if (RT_GET_MAX_BOUNCES() > 0u && rt_sky_nee_active() && !rt_sky_left_to_bounce(p_total_bounces, material)) {
		vec3 sky_origin;
		vec3 sky_dir;
		vec3 sky_light = rt_sky_light_candidate(hit_pos_offset, N, V, material, rng_state, sky_origin, sky_dir);
		if (any(greaterThan(sky_light, vec3(0.0)))) {
#ifdef RT_SHADOW_DEFER_NEE
			// rendering/pathtracing/bounce_light_selection: past a diffuse bounce, one ray for the lights' and the
			// sky's samples together (rt_shadow_select_sky()). The camera's hit and points seen in mirrors keep both.
			if (p_is_indirect && rt_material_feature(RT_MATERIAL_FEATURE_BOUNCE_LIGHT_SELECTION)) {
				if (light_req == 0u) {
					sky_light *= rt_shadow_select_sky(sky_light, sky_origin, sky_dir, rng_state);
#ifndef RT_STAGE_SHADE
				} else if (rt_shadow_req_count == 0u) {
					rt_shadow_queue_sky(sky_light, sky_origin, sky_dir); // no light to choose from: the same place still
					sky_light = vec3(0.0);
#endif
				}
			}
#endif
			if (any(greaterThan(sky_light, vec3(0.0)))) {
#ifdef RT_STAGE_SHADE
				// rendering/pathtracing/path_core 2: the ray goes in the resume pass. rt_sky_visibility() only scales
				// the sky's sample, so the pass mixes between this sum and the one with all of it.
				rt_sh_sky_pending = true;
				rt_sh_sky_origin = sky_origin;
				rt_sh_sky_dir = sky_dir;
				rt_sh_sky_rng = rng_state;
				rt_sh_lit_open = lit + sky_light * vec3(1.0);
				lit += sky_light * vec3(0.0);
#elif defined(RT_SKY_RESOLVE_AT_END)
				rt_sky_req_light = sky_light;
				rt_sky_req_origin = sky_origin;
				rt_sky_req_dir = sky_dir;
#else
				if (p_total_bounces == 0u) {
					rt_leaf_count(RT_LEAF_COUNT_SKY_RAYS_CAMERA);
				}
				lit += sky_light * rt_sky_visibility(sky_origin, sky_dir, rng_state);
#endif
			}
		}
	}
#if defined(RT_SHADOW_DEFER_NEE) && !defined(RT_SHADOW_RESOLVE_AT_END)
	lit += rt_shadow_resolve(rng_state);
	rt_pt_x1_light_resolved();
#endif
	return lit;
}

// A bounce ray off the coat, taken with probability p_coat. Counts as a specular bounce.
// Only for sample_surface_lobe(), whose caller takes the density (surface_continuation_pdf()).
bool sample_coat_continuation(HitData h, MaterialProperties material, vec3 N, vec3 V, float p_coat, inout PathState ps) {
	vec3 next_dir;
	vec3 weight;
	if (!sampleClearcoat(rand2(ps.rng_state), h.geometry_normal, V, material, next_dir, weight)) {
		vec3 recovered_dir;
		if (luminance(weight) == 0.0 || !recoverBelowHemisphereSample(next_dir, h.geometry_normal, recovered_dir)) {
			return false;
		}
		next_dir = recovered_dir;
	}
	ps.throughput *= weight / p_coat;
	ps.packed_bounces_flags = inc_total_bounce(ps.packed_bounces_flags) & ~LAST_BOUNCE_DIFFUSE_FLAG;
	if (sqrt(material.clearcoatAlpha) > SINGULAR_ROUGHNESS_MAX) {
		ps.packed_bounces_flags |= NON_SINGULAR_PATH_FLAG;
	}
	ps.offset_normal = h.geometry_normal;
	ps.next_ray_dir = next_dir;
	return true; // sample_surface_continuation() takes the density for next_dir.
}

// Subsurface scattering (docs/ideas/subsurface-scattering.md, Cycles' Random Walk): the diffuse lobe
// enters the surface along a cosine direction about -N and raygen walks the medium below it
// (SSS_ENTER_FLAG, rt_sss_walk()). The walk adds the albedo, so the weight is the diffuse lobe's
// without it. The medium's colour is the albedo; its radius the strength times
// rendering/pathtracing/subsurface_scattering_scale, per channel as measured skin in Skin Mode
// (Jensen et al. 2001, skin1: diffuse mean free paths 3.67, 1.37 and 0.68 mm).
bool sample_subsurface_entry(HitData h, MaterialResult m, MaterialProperties material, vec3 N, inout PathState ps) {
	float4 q = getRotationToZAxis(-N);
	vec3 dir = normalize(rotatePoint(invertRotation(q), sampleHemisphere(rand2(ps.rng_state))));
	if (dot(h.geometry_normal, dir) >= 0.0) {
		return false;
	}
	vec3 profile = m.subsurface_skin ? vec3(1.0, 0.373, 0.185) : vec3(1.0);
	vec3 radius = max(m.subsurface * get_rt_param(RT_PARAM_SSS_SCALE) * profile, vec3(1.0 / 4096.0));
	ps.throughput *= (1.0 - material.metalness) * (1.0 - material.transmissivness);
	ps.packed_bounces_flags = inc_diffuse_bounce(ps.packed_bounces_flags) | LAST_BOUNCE_DIFFUSE_FLAG | NON_SINGULAR_PATH_FLAG | SSS_ENTER_FLAG;
	ps.offset_normal = -h.geometry_normal;
	ps.next_ray_dir = dir;
	ps.bsdf_pdf = uintBitsToFloat(rt_medium_code(1.0 / radius));
	imageStore(rt_medium_image, ivec2(RT_LAUNCH_ID.xy), uvec4(packUnorm4x8(vec4(clamp(material.baseColor, vec3(0.0), vec3(1.0)), 0.0))));
	return true;
}

// A subsurface probe ray's hit (SSS_PROBE_FLAG): distance, facing, interpolated normal and TLAS entry,
// without evaluating the material.
void rt_sss_probe_hit(HitData h) {
	bool front = h.is_front_face;
	vec3 n = h.geometry_normal;
	// The mesh's own normal: the back faces' flip taken back out.
#ifdef ENABLE_INTERSECTION_SHADERS
	if ((geometries[h.geometry_idx].flags & FLAG_PROCEDURAL) != 0u) {
		n = front ? n : -n;
	} else
#endif
	{
		n = rt_side_checked_normal(geometries[h.geometry_idx], n, front);
	}
	payload.hit_t = gl_HitTEXT;
	payload.oct_offset_nrm = packUnorm2x16(vec3_to_oct(n));
	payload.oct_next_dir = h.geometry_idx;
	payload.packed_bounces_flags = SSS_PROBE_FLAG | (front ? 0u : SSS_PROBE_BACK_FACE_FLAG);
}

// The next ray's lobe and direction. r_continuation_pdf: sample_surface_continuation() still owes ps.bsdf_pdf, the
// surface_continuation_pdf() of ps.next_ray_dir under r_material.
bool sample_surface_lobe(HitData h, MaterialResult m, vec3 N, vec3 V, inout PathState ps, out MaterialProperties r_material, out bool r_continuation_pdf) {
	r_continuation_pdf = false;
	if (surface_is_unshaded(h.geometry_idx)) {
		return false;
	}
	uint total_bounces = rt_hit_bounces(ps.packed_bounces_flags);
	uint diffuse_bounces = get_diffuse_bounces(ps.packed_bounces_flags);
	if (total_bounces >= RT_GET_MAX_BOUNCES() || diffuse_bounces >= MAX_DIFFUSE_BOUNCES) {
		return false;
	}

	MaterialProperties material = material_properties_from_result(h, m, N, V);
	r_material = material;

	// Hair fibres, with the share of the surface the hair mask gives them. Either choice weighs
	// its own lobes in full: the mask's probability cancels the mask's share.
	if (material.hair > 0.0 && (material.hair >= 1.0 || rand(ps.rng_state) < material.hair)) {
		vec3 hair_dir;
		vec3 hair_weight;
		if (!sampleHair(vec4(rand2(ps.rng_state), rand2(ps.rng_state)), V, material, hair_dir, hair_weight)) {
			return false;
		}
		ps.throughput *= hair_weight;
		ps.packed_bounces_flags = (inc_total_bounce(ps.packed_bounces_flags) & ~LAST_BOUNCE_DIFFUSE_FLAG) | NON_SINGULAR_PATH_FLAG;
		ps.offset_normal = dot(hair_dir, h.geometry_normal) >= 0.0 ? h.geometry_normal : -h.geometry_normal;
		ps.next_ray_dir = hair_dir;
		r_continuation_pdf = true;
		return true;
	}

	vec3 specular_f0 = materialSpecularF0(material);
	vec3 diffuse_reflectance = materialDiffuseReflectance(material);
	float specular_lum = luminance(specular_f0);
	float diffuse_lum = luminance(diffuse_reflectance);

	// The coat first, with its share of the reflected light (clearcoatLobeProbability()). The base
	// lobes keep the rest, and their weight carries the coat's attenuation (1 - Fc), as raster's ambient.
	float p_coat = clearcoatLobeProbability(material, V);
	if (p_coat > 0.0) {
		if (rand(ps.rng_state) < p_coat) {
			r_continuation_pdf = true;
			return sample_coat_continuation(h, material, N, V, p_coat, ps);
		}
		float coat_fresnel = clearcoatFresnel(material.clearcoat, dot(material.coatNormal, V));
		ps.throughput *= (1.0 - coat_fresnel) / (1.0 - p_coat);
	}

	// Thin transmission: straight through the surface, with its share of the light.
	float p_trans = transmission_lobe_probability(material, N, V);
	if (p_trans > 0.0) {
		if (rand(ps.rng_state) < p_trans) {
			vec3 trans_dir;
			vec3 trans_weight;
			bool volume = !RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_MEDIA) && m.ior >= 1.0 && rt_material_feature(RT_MATERIAL_FEATURE_REFRACTION) && (ps.packed_bounces_flags & PEEL_RAY_FLAG) == 0u;
			bool refracted = true;
			if (volume) {
				// Into the medium through a front face, out of it through a back face (raygen tracks it).
				float ior = m.ior;
				float eta = h.is_front_face ? 1.0 / ior : ior;
				if (!sampleDielectricRefraction(rand2(ps.rng_state), N, h.geometry_normal, V, material, eta,
							trans_dir, trans_weight, refracted)) {
					return false;
				}
				// Radiance crossing into a denser medium is n squared higher there (the n-squared law of radiance;
				// Veach 1997, 5.2; PBRT's radiance-mode BTDF scale 1 / eta'^2): a camera path entering the water
				// takes (n_i / n_t)^2 = 1 / 1.78, one leaving it 1.78. Light found at a vertex in the water by next
				// event estimation (the sun or a lamp through the surface, as irradiance) is not, so without it a
				// bed or the water's own light seen from the air came out 1.78 times too bright (docs/ideas/water.md
				// "River water is not pure water"). Photons carry power, not radiance: they cross unscaled.
				if (refracted && (ps.packed_bounces_flags & CAUSTIC_PHOTON_FLAG) == 0u) {
					trans_weight *= eta * eta;
				}
			} else if (!sampleThinTransmission(rand2(ps.rng_state), N, h.geometry_normal, V, material, trans_dir, trans_weight)) {
				return false;
			}
			if (!volume && m.clearcoat > 0.0 && dot(m.coat_normal, m.coat_normal) > 0.5) {
				// A raindrop (or glaze) on a thin pane bends the light twice (rain_drop_refract()); through total
				// internal reflection it goes back out on the viewer's side.
				trans_dir = rain_drop_refract(-V, m.coat_normal, h.geometry_normal);
				refracted = dot(trans_dir, h.geometry_normal) < 0.0;
			}
			ps.throughput *= trans_weight / p_trans;
			// Transmission after the path's first bounce is free (Cycles keeps transmission bounces apart the
			// same way, at any roughness): out through a pane's back face, or in and out of ice, the light keeps
			// its bounces for what lies beyond. Raygen caps the extra segments (RT_PARAM_TRANSMISSION_BOUNCES).
			// The first crossing counts, so "no bounces yet" still means the camera's own hit.
			bool free_crossing = rt_hit_bounces(ps.packed_bounces_flags) > 0u && get_rt_param(RT_PARAM_TRANSMISSION_BOUNCES) > 0.0 &&
					(ps.packed_bounces_flags & RT_IR_DIFFUSE_FLAG) == 0u;
			ps.packed_bounces_flags = (free_crossing ? ps.packed_bounces_flags : inc_total_bounce(ps.packed_bounces_flags)) & ~LAST_BOUNCE_DIFFUSE_FLAG;
			if (material.roughness > SINGULAR_ROUGHNESS_MAX) {
				ps.packed_bounces_flags |= NON_SINGULAR_PATH_FLAG;
			}
			ps.offset_normal = refracted ? -h.geometry_normal : h.geometry_normal;
			ps.next_ray_dir = trans_dir;
			ps.bsdf_pdf = 0.0;
			if (volume && refracted) {
				// The ray crossed the surface: raygen takes the medium it is in now from bsdf_pdf.
				ps.packed_bounces_flags |= MEDIUM_CHANGE_FLAG;
				ps.bsdf_pdf = uintBitsToFloat(h.is_front_face ? m.medium : 0u);
				if (h.is_front_face && (m.medium & RT_MEDIUM_CODE_SCATTER) != 0u) {
					imageStore(rt_medium_image, ivec2(RT_LAUNCH_ID.xy), uvec4(m.medium_scatter));
				}
			}
			return true;
		}
		ps.throughput /= 1.0 - p_trans;
	}

	// Back lighting: a diffuse bounce through the surface, with its share of the base's light.
	float p_back = backlight_lobe_probability(material);
	if (p_back > 0.0) {
		if (rand(ps.rng_state) < p_back) {
			vec3 back_dir;
			vec3 back_weight;
			if (!sampleBacklight(rand2(ps.rng_state), N, h.geometry_normal, material, back_dir, back_weight)) {
				return false;
			}
			ps.throughput *= back_weight / p_back;
			ps.packed_bounces_flags = inc_diffuse_bounce(ps.packed_bounces_flags) | LAST_BOUNCE_DIFFUSE_FLAG | NON_SINGULAR_PATH_FLAG;
			ps.offset_normal = -h.geometry_normal;
			ps.next_ray_dir = back_dir;
			r_continuation_pdf = true;
			return true;
		}
		ps.throughput /= 1.0 - p_back;
	}

	vec3 throughput_before_lobe = ps.throughput;
	int brdf_type;
	if (diffuse_lum < 0.0001) {
		brdf_type = SPECULAR_TYPE;
	} else if (specular_lum < 0.0001) {
		brdf_type = DIFFUSE_TYPE;
	} else {
		float brdf_probability = clamp(specular_lum / (specular_lum + diffuse_lum), 0.01, 0.99);
		if (rand(ps.rng_state) < brdf_probability) {
			brdf_type = SPECULAR_TYPE;
			ps.throughput /= brdf_probability;
		} else {
			brdf_type = DIFFUSE_TYPE;
			ps.throughput /= (1.0 - brdf_probability);
		}
	}

	if (!RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_HAIR) && brdf_type == DIFFUSE_TYPE && material.subsurface > 0.5) {
		return sample_subsurface_entry(h, m, material, N, ps);
	}
	// ReSTIR PT may shade this bounce from the reservoirs instead (raytracing_restir_pt_inc.glsl).
	rt_pt_lobe_taken(get_total_bounces(ps.packed_bounces_flags), material, p_trans, p_back, throughput_before_lobe);

	vec3 next_dir;
	vec3 brdf_weight;
	if (!evalIndirectCombinedBRDF(rand2(ps.rng_state), N, h.geometry_normal, V, material, brdf_type, next_dir, brdf_weight, vec4(0.0))) {
		vec3 recovered_dir;
		if (luminance(brdf_weight) == 0.0 ||
				!recoverBelowHemisphereSample(next_dir, h.geometry_normal, recovered_dir)) {
			return false;
		}
		next_dir = recovered_dir;
	}

	ps.throughput *= brdf_weight;
	ps.packed_bounces_flags = (brdf_type == DIFFUSE_TYPE)
			? inc_diffuse_bounce(ps.packed_bounces_flags) | LAST_BOUNCE_DIFFUSE_FLAG
			: inc_total_bounce(ps.packed_bounces_flags) & ~LAST_BOUNCE_DIFFUSE_FLAG;
	if (brdf_type == DIFFUSE_TYPE || material.roughness > SINGULAR_ROUGHNESS_MAX) {
		ps.packed_bounces_flags |= NON_SINGULAR_PATH_FLAG;
	}
	ps.offset_normal = h.geometry_normal;
	ps.next_ray_dir = next_dir;
	r_continuation_pdf = true;
	return true;
}

// One call site for each of the two heavy steps (the lobe, the density): every call of a function is a copy of it in
// the compiled hit shader, as drivers inline the whole call tree (docs/ideas/optimisation.md, "One call site").
bool sample_surface_continuation(HitData h, MaterialResult m, vec3 N, vec3 V, inout PathState ps) {
	MaterialProperties material;
	bool continuation_pdf;
	uint total_bounces = rt_hit_bounces(ps.packed_bounces_flags); // Before this bounce.
	rt_pt_lobe_begin(ps);
	bool continued;
	// ReSTIR PG (raytracing_restir_pt_inc.glsl): a guided camera hit may follow its cell's mixture instead.
	if (rt_pt_guide_draw(h.geometry_normal, ps)) {
		material = material_properties_from_result(h, m, N, V);
		continued = true;
		continuation_pdf = true;
	} else {
		continued = sample_surface_lobe(h, m, N, V, ps, material, continuation_pdf);
	}
	if (continued && continuation_pdf) {
		// The density for weighing emission or sky this ray finds against the emissive or sky light sample
		// shade_local_surface() took here (rt_emissive_hit_weight(), the miss shader).
		bool sky_left = rt_sky_left_to_bounce(total_bounces, material);
		bool nee_weighs = rt_emissive_count() > 0u || (rt_sky_nee_active() && !sky_left);
		float pdf = (nee_weighs || rt_pt_lobe_armed) ? rt_pt_continuation_pdf(N, V, ps.next_ray_dir, material) : 0.0;
		rt_pt_guide_weight(N, h.geometry_normal, V, material, pdf, ps);
		ps.bsdf_pdf = nee_weighs ? rt_sky_mark_pdf(pdf, sky_left) : 0.0;
		rt_pt_x1_pdf(pdf);
	}
	return continued;
}

// Curved mirror motion (after NVIDIA-RTX/godot nvidia-pt-dlss-dev 964ff0ecba). A reflector's curvature moves and
// scales the virtual image a mirror shows: by the thin mirror equation (paraxial optics), a mirror of curvature k
// (1 / radius, > 0 convex) images a point at distance d at virtual depth d / (1 + 2kd), magnified by the same
// ratio. Treating every mirror as a plane (k = 0) makes Ray Reconstruction move a car body's or a chrome trim's
// reflection at the wrong speed (smears, ghosts). Off: rt_param RT_PARAM_DLSS_RR_CURVED_MIRRORS = 0.
// Vertex normal differences up to this are flat: export noise and TBN quantization (octahedral normals).
#define RT_CURVATURE_NORMAL_DELTA_MIN 0.002
// Concave reflectors focus where 1 + 2kd reaches 0; the clamp bounds the image depth to 4x past that.
#define DLSS_RR_CURVED_MIRROR_MIN_DEPTH_DENOM 0.25
// Max |k| * reflection distance for primary surface replacement, which maps hits through the mirror plane: ~10%
// virtual image depth error.
#define DLSS_RR_FLAT_MIRROR_MAX_CURVATURE_DISTANCE 0.05
// Reflection distance cap for the flatness test, so the sky (10000) doesn't reject near-flat mirrors.
#define DLSS_RR_FLAT_MIRROR_MAX_DISTANCE 100.0

bool dlss_rr_curved_mirrors() {
	return get_rt_param(RT_PARAM_DLSS_RR_CURVED_MIRRORS) > 0.5;
}

// The hit triangle's curvature as seen: x the signed mean curvature (1 / world radius, > 0 convex), which scales the
// virtual image, y the largest principal curvature's magnitude, which decides flatness. The face's second
// fundamental form is fitted to the vertex normals' change along its three edges by least squares (Rusinkiewicz,
// "Estimating Curvatures and Their Derivatives on Triangle Meshes", 3DPVT 2004), so a long thin triangle (a
// cylinder's strip) keeps the curvature across it instead of averaging in the zero along it, as a per-edge mean
// (NVIDIA's 964ff0ecba) does. vec2(0) for flat or normal-less meshes and procedural hits. Closest hits only.
vec2 rt_triangle_curvature(HitData h) {
	if (!rt_hit_has_normals
#ifdef ENABLE_INTERSECTION_SHADERS
			|| (geometries[h.geometry_idx].flags & FLAG_PROCEDURAL) != 0u
#endif
	) {
		return vec2(0.0);
	}
	mat3 o2w = mat3(RT_OBJECT_TO_WORLD);
	mat3 normal_matrix = mat3(normalize(o2w[0]), normalize(o2w[1]), normalize(o2w[2]));
	vec3 e[3];
	e[0] = o2w * (rt_hit_p1 - rt_hit_p0);
	e[1] = o2w * (rt_hit_p2 - rt_hit_p0);
	e[2] = e[1] - e[0];
	vec3 dn[3];
	dn[0] = normal_matrix * (rt_hit_n1 - rt_hit_n0);
	dn[1] = normal_matrix * (rt_hit_n2 - rt_hit_n0);
	dn[2] = dn[1] - dn[0];
	const float min_sq = RT_CURVATURE_NORMAL_DELTA_MIN * RT_CURVATURE_NORMAL_DELTA_MIN;
	if (max(dot(dn[0], dn[0]), max(dot(dn[1], dn[1]), dot(dn[2], dn[2]))) <= min_sq) {
		return vec2(0.0);
	}
	// Face frame (u, v) and the form II = [[a, b], [b, c]] with II * (e.u, e.v) = (dn.u, dn.v) for each edge.
	vec3 w = cross(e[0], e[1]);
	if (dot(w, w) < 1e-24) {
		return vec2(0.0);
	}
	vec3 u = normalize(e[0]);
	vec3 v = normalize(cross(normalize(w), u));
	mat3 ata = mat3(0.0);
	vec3 atb = vec3(0.0);
	for (int i = 0; i < 3; i++) {
		float eu = dot(e[i], u), ev = dot(e[i], v);
		float nu = dot(dn[i], u), nv = dot(dn[i], v);
		// Rows (eu, ev, 0) -> nu and (0, eu, ev) -> nv over the unknowns (a, b, c).
		ata[0][0] += eu * eu;
		ata[1][1] += ev * ev + eu * eu;
		ata[2][2] += ev * ev;
		ata[0][1] += eu * ev;
		ata[1][2] += eu * ev;
		atb += vec3(eu * nu, ev * nu + eu * nv, ev * nv);
	}
	ata[1][0] = ata[0][1];
	ata[2][1] = ata[1][2];
	if (abs(determinant(ata)) < 1e-30) {
		return vec2(0.0);
	}
	vec3 abc = inverse(ata) * atb;
	float mean = 0.5 * (abc.x + abc.z);
	float spread = sqrt(0.25 * (abc.x - abc.z) * (abc.x - abc.z) + abc.y * abc.y);
	// A side-checked back face is seen from inside: convex flips to concave.
	vec3 mesh_n = normal_matrix * normalize(rt_hit_n0 + rt_hit_n1 + rt_hit_n2);
	float side = dot(mesh_n, h.geometry_normal) < 0.0 ? -1.0 : 1.0;
	return vec2(side * mean, abs(mean) + spread);
}

// What the shading needs of the hit triangle's shape, taken once before the material runs.
vec2 rt_hit_curvature = vec2(0.0); // rt_triangle_curvature() where a feature reads it.
void rt_triangle_shape(HitData h) {
	rt_terminator_lift(h);
	bool curvature = rt_material_feature(RT_MATERIAL_FEATURE_SPECULAR_FILTERING) && rt_cone_width > 0.0;
#if defined(DLSS_RR_ENABLED) || defined(RT_DEBUG_ENABLED)
	curvature = curvature || dlss_rr_curved_mirrors();
#endif
	rt_hit_curvature = curvature ? rt_triangle_curvature(h) : vec2(0.0);
}

#if defined(DLSS_RR_ENABLED) || defined(RT_DEBUG_ENABLED)
// The curvature the specular motion takes: rt_hit_curvature where curved mirrors are on and the reflection is sharp
// enough to have its own motion (dlss_rr_specular_motion_vector() uses the surface's past the threshold).
vec2 dlss_rr_mirror_curvature(HitData h, float p_roughness) {
	return dlss_rr_curved_mirrors() && p_roughness < MAX_DENOISER_SPECULAR_HIT_THRESHOLD ? rt_hit_curvature : vec2(0.0);
}

// Primary surface replacement maps hits through the mirror plane: only where the mirror is flat over the reflection.
bool dlss_rr_reflection_is_planar(vec2 p_curvature, float p_spec_t) {
	return p_curvature.y * min(p_spec_t, DLSS_RR_FLAT_MIRROR_MAX_DISTANCE) <= DLSS_RR_FLAT_MIRROR_MAX_CURVATURE_DISTANCE;
}

// Specular motion vector guide (rt_velocity_image convention). Treats the reflector as a thin mirror of
// p_curvature (rt_hit_curvature, 0 = plane): the virtual image sits on the view ray at the mirror equation's
// depth, moved by the reflector's motion plus the reflected point's motion mirrored through the tangent plane and
// scaled by the magnification. r_spec_t: the reflection distance (10000 for the sky), 0 when the surface motion is
// used.
// Rough surfaces use the surface motion. Deterministic: RR guides must never carry sampling noise.
// p_plane_normal must be the unbumped geometry normal: normal-map detail scatters the virtual
// image per pixel and DLSS-RR warps highlights along that noise.
vec2 dlss_rr_specular_motion_vector(vec3 p_hit_pos, vec3 p_prev_hit_pos, vec3 p_plane_normal, float p_curvature, vec3 V, float p_roughness, uint p_mask, out float r_spec_t) {
	r_spec_t = 0.0;
	if (p_roughness >= MAX_DENOISER_SPECULAR_HIT_THRESHOLD) {
		return rt_motion_vector(p_hit_pos, p_prev_hit_pos);
	}
	vec3 N = dot(p_plane_normal, V) < 0.0 ? -p_plane_normal : p_plane_normal;
	vec3 spec_dir = reflect(-V, N);
	vec3 spec_origin = offset_ray_origin(p_hit_pos, spec_dir, gl_HitTEXT);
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

// Primary hits at least this metallic take the reflection's motion as their own.
#define DLSS_RR_SPECULAR_ONLY_METALNESS 0.9
// Material-only test: an albedo/Fresnel based share flips per texel and with view angle, tearing
// replaced and own guides apart on textured dielectrics.
bool dlss_rr_is_replaceable_mirror(HitData h, MaterialResult m) {
	return m.roughness <= DLSS_RR_REPLACEMENT_ROUGHNESS_MAX && m.metalness >= DLSS_RR_SPECULAR_ONLY_METALNESS &&
			!surface_is_unshaded(h.geometry_idx);
}

#ifdef RT_DEBUG_ENABLED
// The primary hit decisions of shade_and_bounce()'s Ray Reconstruction guides, shown whichever denoiser runs.
uint dlss_rr_debug_mirror_guide(HitData h, MaterialResult m, out float r_power) {
	r_power = 0.0;
	float roughness = m.roughness;
	if (m.metalness < DLSS_RR_SPECULAR_ONLY_METALNESS || roughness >= MAX_DENOISER_SPECULAR_HIT_THRESHOLD) {
		return RT_MIRROR_GUIDE_NONE;
	}
	vec2 curvature = dlss_rr_mirror_curvature(h, roughness);
	float spec_t;
	dlss_rr_specular_motion_vector(h.hit_pos, h.hit_pos, h.geometry_normal, curvature.x, -RT_WORLD_RAY_DIRECTION, roughness, RT_VIS_MASK, spec_t);
	r_power = 2.0 * curvature.x * min(spec_t, DLSS_RR_FLAT_MIRROR_MAX_DISTANCE);
	return dlss_rr_is_replaceable_mirror(h, m) && dlss_rr_reflection_is_planar(curvature, spec_t) ? RT_MIRROR_GUIDE_REPLACED : RT_MIRROR_GUIDE_REFLECTION;
}
#endif // RT_DEBUG_ENABLED
#endif // DLSS_RR_ENABLED || RT_DEBUG_ENABLED

#ifdef DLSS_RR_ENABLED

// The environment's specular albedo. A coat adds its Fresnel and attenuates the base by the rest
// (raster ambient), its base F0 taken under the coat.
vec3 dlss_rr_compute_specular_albedo(MaterialResult m, float NdotV) {
	if (m.clearcoat <= 0.0) {
		return DLSSRR_computeSpecularAlbedo(m.albedo, m.metalness, material_specular_to_f0(m.specular), m.roughness, NdotV);
	}
	vec3 f0 = baseColorToSpecularF0(m.albedo, m.metalness, material_specular_to_f0(m.specular));
	f0 = mix(f0, f0ClearCoatToSurface(f0), m.clearcoat);
	float coat_fresnel = clearcoatFresnel(m.clearcoat, NdotV);
	return material_specular_albedo(f0, m.roughness, NdotV) * (1.0 - coat_fresnel) + vec3(coat_fresnel);
}

// The roughness guide: a coat's sharp reflection over a rough base pulls it toward the coat's.
float dlss_rr_roughness(MaterialResult m) {
	return mix(m.roughness, min(m.roughness, sqrt(clearcoatAlphaFromRoughness(m.clearcoat_roughness))), m.clearcoat);
}

// The diffuse albedo guide. An emissive surface's light is its own, not reflected, so its
// albedo alone tells Ray Reconstruction nothing of the pattern it glows in (lettering on a
// sign, a lit screen): the denoiser takes the emission for noisy lighting and spreads it.
// As the miss shader bakes the sky's colour into this guide to keep its detail, the
// emission, mapped into [0, 1) by Reinhard, is taken where it is brighter than the albedo.
vec3 dlss_rr_diffuse_guide(MaterialResult m) {
	vec3 emissive_guide = max(m.emissive, vec3(0.0)) / (vec3(1.0) + max(m.emissive, vec3(0.0)));
	return max(DLSSRR_computeDiffuseAlbedo(m.albedo, m.metalness), emissive_guide);
}

void dlss_rr_store_albedo_guides(MaterialResult m, float NdotV) {
	dlss_rr_write_albedo_guides(dlss_rr_diffuse_guide(m), dlss_rr_compute_specular_albedo(m, NdotV));
}


// Guide ray hit, returned to raygen in the payload. Every hit: hit_t, diffuse albedo (packed_rt[2])
// and specular albedo (rng_state) as unorm8. A replaceable mirror adds its exact reflection
// (next_ray_dir); any other surface its world motion (packed_rt[0], packed_rt[1].x). Raygen blends
// albedos and maps motion through the chain.
void dlss_rr_guide_hit(HitData h, MaterialResult m, vec3 N, vec3 V, float NdotV, uint p_flags) {
	bool mirror = (p_flags & GUIDE_LAST_FLAG) == 0u && dlss_rr_is_replaceable_mirror(h, m);
	PathState gs;
	gs.bsdf_pdf = 0.0;
	gs.radiance = vec3(0.0);
	gs.throughput = vec3(0.0);
	gs.packed_bounces_flags = p_flags | GUIDE_RESULT_FLAG | (mirror ? GUIDE_MIRROR_FLAG : 0u);
	gs.rng_state = 0u;
	gs.hit_t = gl_HitTEXT;
	gs.offset_normal = h.geometry_normal;
	gs.next_ray_dir = mirror ? reflect(-V, N) : N;
	path_pack(payload, gs);
	vec3 motion = mirror ? vec3(0.0) : rt_hit_prev_world_pos(h.hit_pos) - h.hit_pos;
	payload.packed_rt[0] = packHalf2x16(motion.xy);
	payload.packed_rt[1] = packHalf2x16(vec2(motion.z, 0.0));
	payload.packed_rt[2] = packUnorm4x8(vec4(dlss_rr_diffuse_guide(m), 0.0));
	payload.rng_state = packUnorm4x8(vec4(dlss_rr_compute_specular_albedo(m, NdotV), 0.0));
}

// Composites a peel layer's RR guides over the ones stored for this pixel. p_cover is
// how much of what is behind the layer it hides. A premultiplied layer adds its albedos
// scaled by PREMUL_ALPHA_FACTOR alone and takes over normal and roughness by its share of the
// specular albedo, so its guides stay continuous at any alpha.
void dlss_rr_composite_peel_guides(HitData h, MaterialResult m, vec3 N, vec3 V, float NdotV, float p_cover, bool p_premultiplied) {
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	float source_weight = p_premultiplied ? rt_premul_factor : p_cover;
	float behind = 1.0 - p_cover;

	vec3 diffuse = imageLoad(dlss_rr_diffuse_albedo, pixel).rgb * behind +
			dlss_rr_diffuse_guide(m) * source_weight;
	vec3 layer_specular = source_weight * dlss_rr_compute_specular_albedo(m, NdotV);
	vec3 specular = imageLoad(dlss_rr_specular_albedo, pixel).rgb * behind + layer_specular;
	dlss_rr_write_albedo_guides(diffuse, specular);

	float share = p_premultiplied ? luminance(layer_specular) / max(luminance(specular), 1e-4) : p_cover;
	vec4 prev_nr = imageLoad(dlss_rr_normal_roughness, pixel);
	// Sky stores a zero normal, so the blend can be zero when share is 0.
	vec3 blended_n = mix(prev_nr.xyz, N, share);
	blended_n = dot(blended_n, blended_n) > 0.0 ? normalize(blended_n) : blended_n;
	imageStore(dlss_rr_normal_roughness, pixel, vec4(blended_n, mix(prev_nr.w, dlss_rr_roughness(m), share)));

	// Blended motion vectors would point at neither surface, so the larger share owns them.
	if (share >= 0.5) {
		float spec_t;
		float rr_roughness = dlss_rr_roughness(m);
		vec2 specular_mv = dlss_rr_specular_motion_vector(h.hit_pos, rt_hit_prev_world_pos(h.hit_pos), h.geometry_normal, dlss_rr_mirror_curvature(h, rr_roughness).x, V, rr_roughness, RT_VIS_MASK | RT_TMASK_TRANSPARENT, spec_t);
		dlss_rr_write_specular_motion_vector(specular_mv);
	}
}
#endif // DLSS_RR_ENABLED

// Production shading: emissive + NEE direct lighting + BRDF importance sampling + next bounce.
// The radiance cache before the material (raytracing_radiance_cache_inc.glsl). A first-bounce hit that passes every
// test of the cache read but roughness looks its cell up once, here, before the hit group runs the material. If the
// cell has light and no shiny surface was met in it lately, the path ends here and the material never runs
// (rendering/pathtracing/radiance_cache_before_material); otherwise shade_and_bounce() reads the same lookup after
// the material (rt_rc_pre), so the hit shader holds one cache read whichever way it goes. Training pixels look up
// too (to mark shiny cells) but never end. Indirect reuse's first bounce needs the material and runs it, and so does a replayed x2.
bool rt_rc_pre_tried = false; // the read's tests other than roughness passed; rt_rc_pre* hold the lookup
vec4 rt_rc_pre = vec4(0.0); // the cell's mean, w = 0 with too few samples
uint rt_rc_pre_base = 0xffffffffu; // the cell's entry, ~0u when it has none
bool rt_rc_pre_shiny = false;

bool rt_rc_end_before_material_lookup(HitData h, uint flags) {
	if (!rt_rc_enabled()) {
		return false;
	}
	if ((RT_FLAGS & RT_FLAG_FOG_ENABLED) != 0u && (rt_entry_material_flags(h.geometry_idx) & RT_MAT_FLAG_FOG_DISABLED) != 0u) {
		return false; // under fog, a fog-disabled surface neither reads nor trains (as in shade_and_bounce())
	}
	// A cell holds its surface's emission as training paths weigh it, beside the light sample they drew. A ray that comes
	// with no such sample must find it in full: shade the glowing surface itself.
	if (!(payload.bsdf_pdf > 0.0) && rt_emissive_entry_of(h.geometry_idx) != 0u) {
		return false;
	}
	uint bounces = rt_hit_bounces(flags);
	bool every = rt_rc_every_bounce();
	// Every bounce: the path's footprint here, the ray cone or, after a diffuse scatter, the segment (as
	// rt_path_footprint(); the material has not set the cone yet), must cover half a cell, as SHaRC's voxel test.
	// Short segments look in smaller cells (rt_rc_cell_size_for()).
	float reach = every ? max(gl_HitTEXT, payload_cone_width(payload, rt_cone_eye_width()) + rt_cone_spread_angle() * gl_HitTEXT) : gl_HitTEXT;
	float cell = rt_rc_cell_size_for(h.hit_pos, reach);
	if (bounces == 0u || (!every && bounces != 1u) || reach < 0.5 * cell || rt_caustics_covers(h.hit_pos)) {
		return false;
	}
	rt_rc_pre_tried = true;
	rt_rc_pre = rt_rc_lookup(h.hit_pos, h.geometry_normal, cell, rt_rc_pre_base, rt_rc_pre_shiny);
	// A training path traces in full, but with every bounce it ends in the cache (rt_rc_training_ends()).
	bool trains = rt_rc_is_training_pixel(RT_LAUNCH_ID.xy) && !(every && rt_rc_training_ends(flags));
	if (rt_rc_pre.w <= 0.0 || rt_rc_pre_shiny || (flags & RT_IR_DIFFUSE_FLAG) != 0u || trains ||
			get_rt_param(RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL) < 0.5) {
		return false;
	}
	return true;
}

// ORCA (rendering/pathtracing/radiance_cache_per_frame): in the reconstruction pass, the first bounce hit after a
// diffuse-lobe scatter reads this frame's cache (rt_orca_lookup(), keyed on the ray's direction and dithered over
// the cell) and ends there; a miss, or a path off a glossy lobe, goes on (reading the history cache as without ORCA).
// Under environment fog the map holds the surfaces' fog-free light (raygen strips the segment's fog from each record,
// as the history cache's records), and the caller lays this ray's own segment fog over it; a fog-disabled surface,
// whose light would be fogged twice, shades in full.
bool rt_orca_end_before_material(HitData h, uint p_flags) {
	if (rt_orca_phase() != 2u || get_total_bounces(p_flags) != 1u || !rt_ray_is_diffuse(p_flags) || rt_caustics_covers(h.hit_pos) ||
			((RT_FLAGS & RT_FLAG_FOG_ENABLED) != 0u && (rt_entry_material_flags(h.geometry_idx) & RT_MAT_FLAG_FOG_DISABLED) != 0u)) {
		return false;
	}
	uvec2 px = RT_LAUNCH_ID.xy;
	uint seed = rt_rc_hash(px.x * 0x9e3779b9u ^ rt_rc_hash(px.y ^ (rt_rc_frame() * 0x85ebca6bu)));
	vec3 dither = vec3(float(seed & 1023u), float((seed >> 10u) & 1023u), float((seed >> 20u) & 1023u)) / 1024.0 - 0.5;
	rt_rc_pre = rt_orca_lookup(h.hit_pos, gl_WorldRayDirectionEXT, dither);
	return rt_rc_pre.w > 0.0;
}

bool rt_rc_end_before_material(HitData h) {
	uint flags = payload.packed_bounces_flags;
	if ((flags & (PEEL_RAY_FLAG | CAUSTIC_PHOTON_FLAG | GUIDE_RAY_FLAG | SSS_PROBE_FLAG)) != 0u || is_singular_path(flags) || rt_pt_replaying()) {
		return false; // a replayed vertex (ReSTIR PT's hybrid shift) is shaded in full, never read from the cache
	}
	// ORCA's map first (reconstruction pass, first bounce); where it misses, the history cache as without it.
	if (!rt_orca_end_before_material(h, flags) && !rt_rc_end_before_material_lookup(h, flags)) {
		return false;
	}
	vec3 radiance, throughput;
	rt_rc_end_unpack(radiance, throughput);
	if ((RT_FLAGS & RT_FLAG_FOG_ENABLED) != 0u) {
		apply_segment_fog(gl_HitTEXT, rt_entry_material_flags(h.geometry_idx), false, radiance, throughput);
	}
	rt_rc_end_pack(radiance, throughput, rt_rc_pre.rgb, gl_HitTEXT, flags);
	return true;
}

// Also handles DLSS-RR G-buffer output on primary ray.
// Geometric specular antialiasing on the path's footprint (rendering/pathtracing/specular_filtering): the normals a
// sample's footprint covers on a curved surface widen the specular lobe it should see, by Tokuyoshi and Kaplanyan's
// filter ("Improved Geometric Specular Antialiasing", I3D 2019; "Stable Geometric Specular Antialiasing with
// Projected-Space NDF Filtering", JCGT 2021): alpha^2 += min(2 sigma^2 (|dn/du|^2 + |dn/dv|^2), kappa), sigma^2 =
// 1 / (2 pi) a pixel's filter variance, kappa 0.18. Raster has no ray cones but takes the same filter from screen
// derivatives (screen_space_roughness_limiter). Here a footprint is the ray cone's width (rt_texture_cone()), and
// the normal's change across it is the triangle's largest principal curvature (rt_hit_curvature) times that width,
// stretched by 1 / cos along the slant. A mirror sphere far smaller than its footprint (an air bubble, a dew drop)
// otherwise only reflects the sun where a sample meets the one normal that faces it: a spike no sample count finds,
// so the sun's share of its average was missing (a filtered lobe keeps that energy, spread over the sphere as the
// pixel would). Near and large curved surfaces cover few normals a pixel and keep their sharpness.
#define RT_SPECULAR_FILTER_SIGMA2 0.15915494
#define RT_SPECULAR_FILTER_KAPPA 0.18
// Rougher lobes take the kernel in barely visible amounts (alpha^2 >= 0.0625): no curvature fetch for them.
#define RT_SPECULAR_FILTER_ROUGHNESS_MAX 0.5
float rt_specular_filtered_roughness(HitData h, float p_roughness) {
	if (!rt_material_feature(RT_MATERIAL_FEATURE_SPECULAR_FILTERING) || rt_cone_width <= 0.0 || p_roughness >= RT_SPECULAR_FILTER_ROUGHNESS_MAX) {
		return p_roughness;
	}
	float k = rt_hit_curvature.y;
	if (k <= 0.0) {
		return p_roughness;
	}
	float cos_v = max(abs(dot(h.geometry_normal, gl_WorldRayDirectionEXT)), 0.05);
	float dv = k * rt_cone_width;
	float du = dv / cos_v;
	float kernel = min(2.0 * RT_SPECULAR_FILTER_SIGMA2 * (du * du + dv * dv), RT_SPECULAR_FILTER_KAPPA);
	float a2 = p_roughness * p_roughness;
	a2 = min(a2 * a2 + kernel, 1.0);
	return sqrt(sqrt(a2));
}

#ifdef RT_HIT_WORK
// BERLENGA_PT_HIT_WORK (environment, read at startup), timing only: the closest hit cut short, so that the difference
// between two launches is the cost of the part between them, registers included, as everything after is compiled out.
// 1: the hit's distance, 2: and its geometry, 3: and its material; each ends the path, so only camera rays are traced.
// 4: a full path over plain grey surfaces, the material's code and lobes gone.
void rt_hit_work_end(vec3 p_shown) {
	PathState ps = path_unpack(payload);
	ps.hit_t = gl_HitTEXT;
	ps.radiance += ps.throughput * max(p_shown, vec3(0.0));
	ps.packed_bounces_flags = set_path_terminated(ps.packed_bounces_flags);
	path_pack(payload, ps);
}
#endif

#ifdef RT_SHARED_HIT_LIGHTING
#include "raytracing_hit_surface_inc.glsl"
#endif

// A caustic photon (raytracing_caustics_inc.glsl) that met a surface which bounds no medium: its distance is all that is
// asked for, so a material that never transmits reports before any of it runs.
bool rt_photon_met_solid(HitData h) {
	if ((payload.packed_bounces_flags & (CAUSTIC_PHOTON_FLAG | PEEL_RAY_FLAG)) != CAUSTIC_PHOTON_FLAG) {
		return false;
	}
	rt_leaf_count(RT_LEAF_COUNT_SUN_PHOTON_HITS_EARLY);
	PathState ps = path_unpack(payload);
	ps.hit_t = gl_HitTEXT;
	ps.packed_bounces_flags &= ~MEDIUM_CHANGE_FLAG;
	ps.bsdf_pdf = 0.0;
	ps.offset_normal = h.geometry_normal;
	path_pack(payload, ps);
	return true;
}

bool rt_surface_own_normal = false; // The material gave the hit a geometry normal of its own (a rested grass copy).

void shade_and_bounce(HitData h, MaterialResult m) {
#ifdef RT_SHARED_HIT_LIGHTING
	if (RT_HIT_STEP == RT_HIT_STEP_MATERIAL) {
		if (rt_surface_store(h, rt_surface_own_normal, m)) {
			rt_count_primary_coverage(h.geometry_idx, RT_HIT_PRIMITIVE_ID); // once a hit: not where the whole shader follows
		} else {
			payload.hit_t = -FULL_HIT_SCALE * gl_HitTEXT;
		}
		return;
	}
	if (RT_HIT_STEP == RT_HIT_STEP_WHOLE) {
		rt_leaf_count(RT_LEAF_COUNT_WHOLE_LIGHT);
	}
#endif
#if defined(RT_HIT_WORK) && RT_HIT_WORK == 3
	rt_hit_work_end((m.albedo + m.emissive + m.backlight) * (0.6 + 0.4 * m.normal.y) + vec3(m.roughness + m.metalness + m.specular) * 0.01);
	return;
#elif defined(RT_HIT_WORK) && RT_HIT_WORK == 4
	m = default_material_result(h.geometry_normal);
	m.albedo = vec3(0.4);
#endif
	rt_hit_motion(h.hit_pos);
	// Any-hit already rejected alpha-scissored texels.
	m.alpha = rt_entry_alpha(rt_entry_material(h.geometry_idx), m.alpha, 0.0);
#ifdef RT_DEBUG_ENABLED
	if (rt_peel_scene_depth_lost) {
		m.albedo = vec3(0.0);
		m.emissive = vec3(50.0, 0.0, 25.0); // Hot pink, bright enough to survive exposure and tonemapping.
		m.alpha = 1.0;
	}
#endif
	PathState ps = path_unpack(payload);
	rt_thin_shadow_choice_share = rt_thin_shadow_vertex_share(ps.throughput, ps.packed_bounces_flags);
	rt_thin_shadow_choice = rt_thin_shadow_vertex_filters(ps.rng_state, rt_thin_shadow_choice_share) ? 2u : 1u;
	float ir_t_in = ps.hit_t; // a ReSTIR PT replay's distance to x3 (rt_pt_x2_eval())
	// Every surface bounds this ray segment, even if it cannot continue the path.
	ps.hit_t = gl_HitTEXT;
	if (!RT_HIT_HAIR) {
		m.hair = 0.0;
	}
	if (m.hair > 0.0 && !m.hair_strand) {
		// Where on a fibre the path meets it: shells and cards have no fibres, so every path vertex
		// draws its own offset, which averages over the fibre's width (the far-field view).
		m.hair_params.w = rand(ps.rng_state) * 2.0 - 1.0;
	}

	// Subsurface scattering's light comes through the walk after a bounce, so where the path ends
	// here (bounce limits, unshaded) or the ray is a transparency peel, the surface is plain diffuse.
	bool path_ends = rt_hit_bounces(ps.packed_bounces_flags) >= RT_GET_MAX_BOUNCES() ||
			get_diffuse_bounces(ps.packed_bounces_flags) >= MAX_DIFFUSE_BOUNCES;
	if ((ps.packed_bounces_flags & PEEL_RAY_FLAG) != 0u || surface_is_unshaded(h.geometry_idx) || path_ends) {
		m.subsurface = 0.0;
	}
	// Before every use of the lobe (light samples, continuation, ReSTIR PT replays, denoiser guides): one roughness.
	if (m.hair == 0.0) {
		m.roughness = rt_specular_filtered_roughness(h, m.roughness);
	}

	vec3 V = -gl_WorldRayDirectionEXT;

	// Clamp shading normal toward geometry at grazing view angles to keep BRDF above the geometry hemisphere.
	vec3 N = clampShadingNormal(m.normal, h.geometry_normal, V, RT_SHADING_NORMAL_CLAMP_THRESHOLD);
	float NdotV = max(dot(N, V), 0.0001);

	// ReSTIR PT random replay (raytracing_restir_pt_inc.glsl): the camera hit samples its BSDF with the numbers raygen
	// handed over and reports the density. No light, cache, caustics or guides. Later hits shade below (ir_replay).
	bool ir_replay = rt_pt_replaying();
	uint ir_flags_in = ps.packed_bounces_flags;
	if (ir_replay && get_total_bounces(ps.packed_bounces_flags) == 0u) {
		ps.bsdf_pdf = 0.0;
		ps.offset_normal = h.geometry_normal;
		if (sample_surface_continuation(h, m, N, V, ps)) {
			ps.bsdf_pdf = surface_continuation_pdf(N, V, ps.next_ray_dir, material_properties_from_result(h, m, N, V));
			// Whether the next hit weighs emission it finds by this density, as in the trace (sample_surface_continuation()).
			ps.radiance = vec3((rt_emissive_count() > 0u || rt_sky_nee_active()) ? 1.0 : 0.0, 0.0, 0.0);
		} else {
			ps.packed_bounces_flags = set_path_terminated(ps.packed_bounces_flags);
		}
		path_pack(payload, ps);
		return;
	}
	if ((ps.packed_bounces_flags & (CAUSTIC_PHOTON_FLAG | PEEL_RAY_FLAG)) == CAUSTIC_PHOTON_FLAG) {
		// A caustic photon (raytracing_caustics_inc.glsl): report the surface, shade nothing.
		rt_leaf_count(RT_LEAF_COUNT_SUN_PHOTON_HITS_WHOLE);
		ps.packed_bounces_flags &= ~MEDIUM_CHANGE_FLAG;
		ps.bsdf_pdf = 0.0;
		ps.offset_normal = h.geometry_normal;
		if (m.transmission > 0.0 && m.ior >= 1.0 && rt_material_feature(RT_MATERIAL_FEATURE_REFRACTION)) {
			ps.packed_bounces_flags |= MEDIUM_CHANGE_FLAG;
			ps.offset_normal = -h.geometry_normal;
			ps.next_ray_dir = gl_WorldRayDirectionEXT;
			if (h.is_front_face) {
				vec3 t = refract(gl_WorldRayDirectionEXT, N, 1.0 / m.ior);
				if (dot(t, t) > 0.0) {
					ps.next_ray_dir = normalize(t);
					ps.bsdf_pdf = 1.0;
				}
			} else {
				// A back face: the ray came from inside this medium. Its code, with the sign bit set
				// (a negative finite float, so photons still read it as "not entering"), for the
				// camera's medium probe (rt_camera_medium()).
				ps.bsdf_pdf = uintBitsToFloat(m.medium | 0x80000000u);
				if ((m.medium & RT_MEDIUM_CODE_SCATTER) != 0u) {
					imageStore(rt_medium_image, ivec2(RT_LAUNCH_ID.xy), uvec4(m.medium_scatter));
				}
			}
		}
		path_pack(payload, ps);
		return;
	}

#ifdef DLSS_RR_ENABLED
	if ((ps.packed_bounces_flags & GUIDE_RAY_FLAG) != 0u) {
		dlss_rr_guide_hit(h, m, N, V, NdotV, ps.packed_bounces_flags);
		return;
	}
#endif

	// A transparency peel layer and an opaque hit run the same two heavy steps, surface light and the next ray, so
	// each is called once below for both: drivers inline every call, and a second call site would be a second copy
	// of the whole lighting code in the compiled hit shader (docs/ideas/optimisation.md, "One call site").
	bool peel = !RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_BLENDED_LAYERS) && (ps.packed_bounces_flags & PEEL_RAY_FLAG) != 0u;
	bool shade = true;
	bool shade_indirect = false;
	// Peel layer: shade like an opaque hit, apply its blend operation, no bounce.
	// Raygen pre-scales throughput by the running transmittance and owns
	// path continuation; this only reports (t, alpha) and its own light.
	uint mat_flags = rt_entry_material_flags(h.geometry_idx);
	uint bclass = 0u;
	bool depth_barrier = false;
	float material_alpha = 0.0;
	float peel_alpha = 0.0;
	float continuation_alpha = 0.0;
	// Environment fog for this ray segment, before the surface's own light: one call for the layer and the opaque hit.
	vec3 segment_fog = vec3(0.0);
	vec3 fogged_throughput = ps.throughput;
	apply_segment_fog(gl_HitTEXT, mat_flags, rt_hit_bounces(ps.packed_bounces_flags) == 0u, segment_fog, fogged_throughput);
	// Opaque hit.
	uint total_bounces = 0u;
	uint diffuse_bounces = 0u;
	bool rc_training = false;
	bool ir_x2 = false;
	if (peel) {
		bclass = (mat_flags & RT_MAT_BLEND_CLASS_MASK) >> RT_MAT_BLEND_CLASS_SHIFT;
		depth_barrier = (mat_flags & RT_MAT_FLAG_DEPTH_DRAW_ALWAYS) != 0u;
		material_alpha = clamp(m.alpha, 0.0, 1.0);
		if (bclass == RT_BLEND_CLASS_MUL) {
			// Mul contributes no light; its color folds into the scalar T.
			peel_alpha = clamp(1.0 - luminance(m.albedo), 0.0, 1.0);
			shade = false;
		} else {
			// Add/Sub scale their source by alpha but do not attenuate the
			// destination. Premultiplied alpha already includes alpha in RGB.
			peel_alpha = (bclass == RT_BLEND_CLASS_ADD || bclass == RT_BLEND_CLASS_SUB) ? 0.0 : material_alpha;
			ps.throughput = fogged_throughput;
			path_pack(payload, ps);
			shade_indirect = get_diffuse_bounces(ps.packed_bounces_flags) > 0u;
		}
	} else {
		total_bounces = rt_hit_bounces(ps.packed_bounces_flags);
		diffuse_bounces = get_diffuse_bounces(ps.packed_bounces_flags);

		// Indirect light reuse: the first bounce of a pixel whose first hit took the diffuse lobe
		// reports this surface's normal (for the reconnection's cosine) and whether it is rough
		// enough to be seen the same from nearby surfaces (enhanced: its roughness, for the footprint test).
		// Step 3b-2: the second bounce's hit (x3) of a sample that may take a hybrid shift reports whether it is rough.
		bool ir_x3 = (RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u && total_bounces == 2u;
		ir_x2 = total_bounces == 1u && (ps.packed_bounces_flags & RT_IR_DIFFUSE_FLAG) != 0u;
		if ((total_bounces == 1u || ir_x3) && (ps.packed_bounces_flags & RT_IR_DIFFUSE_FLAG) != 0u) {
			ps.offset_normal = h.geometry_normal;
			bool enhanced = rt_ir_enhanced();
			if (((!enhanced || ir_x3) && m.roughness < RT_IR_MIN_ROUGHNESS) || m.transmission > 0.0 || m.hair > 0.0) {
				ps.packed_bounces_flags &= ~RT_IR_DIFFUSE_FLAG;
			} else if (enhanced && !ir_x3) {
				// Raygen decides with the footprint test (rt_ir_reconnectable()).
				rt_ir.data[rt_ir_phys(rt_ir_record_base(ivec2(RT_LAUNCH_ID.xy)) + 6u)] = floatBitsToUint(m.roughness);
			}
		}

		ps.radiance += segment_fog;
		ps.throughput = fogged_throughput;

		// Radiance cache: a rough surface a bounce reaches reads all it sends back, its own light
		// included, from the cell around it, and the path ends. Training pixels shade and trace
		// on, and raygen records what this surface sent back (raytracing_radiance_cache_inc.glsl).
		// Points under water caustics shade on, since a cell would average the lines away.
		// With every bounce on, any bounce's rough hit takes part: read, or recorded by a training path, which past
		// its drawn depth ends in the cache too (rt_rc_train_depth()). Not a replayed vertex (ReSTIR PT), and under fog
		// not a fog-disabled surface, whose light would be stored as if fogged (raytracing_radiance_cache_inc.glsl).
		bool rc_every = rt_rc_enabled() && rt_rc_every_bounce();
		bool rc_eligible = !ir_replay && (rc_every ? total_bounces >= 1u : total_bounces == 1u) && m.roughness >= RT_RC_MIN_ROUGHNESS && rt_rc_enabled() &&
				((RT_FLAGS & RT_FLAG_FOG_ENABLED) == 0u || (rt_entry_material_flags(h.geometry_idx) & RT_MAT_FLAG_FOG_DISABLED) == 0u);
		rc_training = rc_eligible && rt_rc_is_training_pixel(RT_LAUNCH_ID.xy);
		bool rc_training_ends = rc_training && rc_every && rt_rc_training_ends(ps.packed_bounces_flags);
		// ORCA's sparse pass: the first bounce's rough surface puts the light its path brings back into this frame's
		// cache (raygen, rt_orca_insert()). Surfaces too shiny for a direction bin are left out, so a lookup there
		// falls to a coarser cell or misses and traces in full.
		// Under fog the record keeps the surface's light without the segment's fog (raygen), as the history cache's.
		bool orca_fog_ok = (RT_FLAGS & RT_FLAG_FOG_ENABLED) == 0u || (rt_entry_material_flags(h.geometry_idx) & RT_MAT_FLAG_FOG_DISABLED) == 0u;
		rc_training = rc_training || (rt_orca_phase() == 1u && total_bounces == 1u && m.roughness >= RT_RC_MIN_ROUGHNESS && orca_fog_ok);
		// A surface too shiny to cache keeps its cell from being read before the material for a while
		// (rt_rc_end_before_material(), which looked the cell up). Only a cell that has an entry can be marked: a shiny
		// surface in a cell no path has made yet goes unmarked until its first shiny hit after the entry exists, but
		// until then the cell has fewer than RT_RC_MIN_SAMPLES and is never read early either, so the gap is small.
		if (rt_rc_pre_tried && m.roughness < RT_RC_MIN_ROUGHNESS && rt_rc_pre_base != 0xffffffffu &&
				get_rt_param(RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL) > 0.5) {
			atomicMax(rt_rc.data[rt_rc_pre_base + 11u], rt_rc_frame() + 1u); // read from the next resolve on
		}
		if (rc_eligible && (!rc_training || rc_training_ends) && rt_rc_pre_tried && rt_rc_pre.w > 0.0) {
			ps.radiance += ps.throughput * rt_rc_pre.rgb;
			ps.packed_bounces_flags = set_path_terminated(ps.packed_bounces_flags);
			path_pack(payload, ps);
			return;
		}

		path_pack(payload, ps);
		// A camera ray's first hit reuses lights other pixels and frames found (raytracing_lights_inc.glsl).
		// Only a pixel's first sample: its later ones would mostly resample the same stored light, so
		// they keep their own independent choice.
		light_reuse_here = total_bounces == 0u && is_sample_zero(ps.packed_bounces_flags);
		// ReSTIR PT: the reservoirs stand for one surface a pixel, so without Ray Reconstruction (whose camera keeps
		// the samples on the pixel centre) only the first sample takes part; the others spread over the pixel.
		rt_pt_x1_here = total_bounces == 0u && (is_sample_zero(ps.packed_bounces_flags) || (RT_FLAGS & RT_FLAG_DLSS_RR_ENABLED) != 0u);
		if (light_reuse_here) {
			light_reuse_first_sample = true;
			light_reuse_prev_pos = rt_hit_prev_world_pos(h.hit_pos);
			light_reuse_motion = rt_motion_vector(h.hit_pos, light_reuse_prev_pos);
			light_reuse_eye = gl_WorldRayOriginEXT;
		}
		shade_indirect = diffuse_bounces > 0u;
	}

	vec3 lit = vec3(0.0);
	// ReSTIR PG: whether this camera hit's bounce is guided, before its light samples weigh against the bounce.
	if (rt_pt_x1_here && rt_ir_guiding()) {
		rt_pt_guide_prepare(h.hit_pos, N, material_properties_from_result(h, m, N, V));
	}
	if (shade) {
		lit = shade_local_surface(h, m, N, V, shade_indirect, rt_hit_bounces(ps.packed_bounces_flags), ps.bsdf_pdf, ps.rng_state);
	}
#ifdef RT_SHADOW_RESOLVE_AT_END
	// What this surface's light is multiplied by on its way into ps.radiance: the light the queued shadow rays let
	// through takes the same factor at the end of the hit.
	vec3 shadow_light_scale = vec3(0.0);
#endif

	bool sample_continuation = true;
	if (peel) {
		if (shade) {
			float source_alpha = (bclass == RT_BLEND_CLASS_PREMULT) ? rt_premul_factor : material_alpha;
			vec3 contribution = ps.throughput * source_alpha * lit;
#ifdef RT_STAGE_SHADE
			if (rt_sh_sky_pending) {
				vec3 contribution_open = ps.throughput * source_alpha * rt_sh_lit_open;
				rt_sh_radiance_open = bclass == RT_BLEND_CLASS_SUB ? ps.radiance - contribution_open : ps.radiance + contribution_open;
			}
#endif
			if (bclass == RT_BLEND_CLASS_SUB) {
				ps.radiance -= contribution;
			} else {
				ps.radiance += contribution;
			}
#ifdef RT_SHADOW_RESOLVE_AT_END
			shadow_light_scale = (bclass == RT_BLEND_CLASS_SUB ? -source_alpha : source_alpha) * ps.throughput;
#endif
			// Add/Sub don't attenuate the destination (peel_alpha above), but they
			// still need a chance at their own indirect bounce so they can pick up
			// GI/sky ambient like every other blend class does. Premult adds its
			// direct light scaled by its factor alone, so its bounce takes the same.
			continuation_alpha = (bclass == RT_BLEND_CLASS_PREMULT) ? rt_premul_factor : material_alpha;
			if (bclass != RT_BLEND_CLASS_ADD && bclass != RT_BLEND_CLASS_SUB) {
				ps.radiance += segment_fog * material_alpha;
#ifdef RT_STAGE_SHADE
				rt_sh_radiance_open += segment_fog * material_alpha;
#endif
			}

			// Dominant surface: the first peel layer on the primary segment
			// with alpha >= the dominant layer alpha owns depth/velocity and
			// blends into RR guides. depth_draw_always owns depth regardless of its alpha.
			// Premult reflects by its factor (1 unless set) at any alpha, so it always
			// composites into the RR guides.
			float dominant_alpha = get_rt_param(RT_PARAM_TRANSPARENCY_DOMINANT_LAYER_ALPHA);
			bool primary_first_layer = rt_hit_bounces(ps.packed_bounces_flags) == 0u && is_sample_zero(ps.packed_bounces_flags) &&
					(ps.packed_bounces_flags & PEEL_FIRST_LAYER_FLAG) != 0u;
			bool dominant = depth_barrier || (dominant_alpha > 0.0 && peel_alpha >= dominant_alpha);
			if (primary_first_layer && dominant) {
				rt_store_ndc_depth(h.hit_pos);
				rt_store_velocity(h.hit_pos);
			}
#ifdef DLSS_RR_ENABLED
			bool premultiplied = bclass == RT_BLEND_CLASS_PREMULT;
			if (primary_first_layer && (dominant || premultiplied)) {
				dlss_rr_composite_peel_guides(h, m, N, V, NdotV, depth_barrier ? material_alpha : peel_alpha, premultiplied);
			}
#endif
		}
		if (depth_barrier) {
			ps.packed_bounces_flags |= PEEL_DEPTH_BARRIER_HIT_FLAG;
		}
		ps.packed_bounces_flags &= ~PEEL_HAS_CONTINUATION_FLAG;
		// Continue with probability continuation_alpha rather than scaling throughput by
		// it, so faint layers rarely spawn a full indirect path.
		sample_continuation = rand(ps.rng_state) < continuation_alpha;
	} else {
#ifdef RT_STAGE_SHADE
		if (rt_sh_sky_pending) {
			rt_sh_radiance_open = ps.radiance + ps.throughput * rt_sh_lit_open;
		}
#endif
		ps.radiance += ps.throughput * lit;
#ifdef RT_SHADOW_RESOLVE_AT_END
		shadow_light_scale = ps.throughput;
#endif
		light_reuse_here = false;

		// =================================================================
		// DLSS Ray Reconstruction output (primary ray, sample 0 only)
		// =================================================================
#ifdef DLSS_RR_ENABLED
		if (total_bounces == 0u && is_sample_zero(ps.packed_bounces_flags)) {
			ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
			dlss_rr_store_albedo_guides(m, NdotV);
			float rr_roughness = dlss_rr_roughness(m);
			imageStore(dlss_rr_normal_roughness, pixel, vec4(N, rr_roughness));
			vec2 curvature = dlss_rr_mirror_curvature(h, rr_roughness);
			float spec_t;
			vec2 specular_mv = dlss_rr_specular_motion_vector(h.hit_pos, rt_hit_prev_world_pos(h.hit_pos), h.geometry_normal, curvature.x, V, rr_roughness, RT_VIS_MASK, spec_t);
			dlss_rr_write_specular_motion_vector(specular_mv);
			// Metals show nothing of their own, so primary motion follows the reflection (which is the
			// surface motion again past the spec MV roughness limit).
			if (m.metalness >= DLSS_RR_SPECULAR_ONLY_METALNESS) {
				imageStore(rt_velocity_image, pixel, vec4(specular_mv, 0.0, 0.0));
			}
			// The path's next hit (or raygen's fallback walk) replaces these guides with the surface seen through the mirror,
			// mapped through its plane: a curved mirror keeps its own guides and the curvature-aware motion instead.
			if (dlss_rr_is_replaceable_mirror(h, m) && dlss_rr_reflection_is_planar(curvature, spec_t)) {
				ps.packed_bounces_flags |= DLSS_RR_REPLACE_PENDING_FLAG;
			}
		} else if (total_bounces == 1u && (ps.packed_bounces_flags & DLSS_RR_REPLACE_PENDING_FLAG) != 0u &&
				is_sample_zero(ps.packed_bounces_flags) && is_singular_path(ps.packed_bounces_flags) &&
				!dlss_rr_is_replaceable_mirror(h, m)) {
			// Singular bounce off the replaceable primary mirror: this hit's image across the mirror plane
			// stands in for the mirror. Exact even though the bounce direction was sampled. A second
			// mirror leaves the flag set for raygen's walk.
			vec4 mirror_normal_roughness = imageLoad(dlss_rr_normal_roughness, ivec2(RT_LAUNCH_ID.xy));
			mat3 mirror_xform = dlss_rr_householder(mirror_normal_roughness.xyz);
			vec3 mirror_pos = gl_WorldRayOriginEXT;
			dlss_rr_write_replaced_guides(mirror_pos + mirror_xform * (h.hit_pos - mirror_pos),
					mirror_xform * (rt_hit_prev_world_pos(h.hit_pos) - h.hit_pos), vec3(1.0),
					dlss_rr_diffuse_guide(m), dlss_rr_compute_specular_albedo(m, NdotV));
			ps.packed_bounces_flags &= ~DLSS_RR_REPLACE_PENDING_FLAG;
		}
#endif

		rt_pt_lobe_armed = false;
	}

	bool continued = sample_continuation && !ir_replay && sample_surface_continuation(h, m, N, V, ps);

#ifdef RT_SHADOW_RESOLVE_AT_END
	// rendering/pathtracing/shadow_resolve_at_end: the queued shadow rays go last, once the surface, its material and
	// the next ray's sampling are done with, so only the path state stays live across the shadow callable
	// (NVIDIA, "Path Tracing Optimization in Indiana Jones: SER and Live State Reductions", 2025).
	if (peel) {
		if (continued) {
			ps.packed_bounces_flags |= PEEL_HAS_CONTINUATION_FLAG;
		}
	} else {
#else
	if (peel) {
		if (continued) {
			ps.packed_bounces_flags |= PEEL_HAS_CONTINUATION_FLAG;
		}
		path_pack(payload, ps);
		payload_set_peel_alpha(payload, peel_alpha);
		return;
	}
#endif

	if (!continued) {
		ps.packed_bounces_flags = set_path_terminated(ps.packed_bounces_flags);
		ps.offset_normal = h.geometry_normal;
	}
	if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u && (ir_x2 || ir_replay)) {
		// ReSTIR PT, step 3b-2: x2's BSDF towards x3 for a hybrid shift (raytracing_restir_pt_inc.glsl).
		rt_pt_x2_eval(h.hit_pos, h.geometry_normal, gl_HitTEXT, material_properties_from_result(h, m, N, V), surface_is_unshaded(h.geometry_idx),
				N, V, ir_flags_in, ir_t_in, ir_x2, continued, ps);
	}
	// Indirect light reuse: a camera ray's first hit records the surface (every sample hits the
	// same one); raygen shades the diffuse lobe from the reservoirs for the samples that took it
	// (raytracing_indirect_reuse_inc.glsl). Sample 0 always writes the record, a sample taking the
	// diffuse lobe writes it with the lobe's weight.
	if (total_bounces == 0u) {
		ps.packed_bounces_flags &= ~(RT_IR_SURFACE_FLAG | RT_IR_DIFFUSE_FLAG);
		bool diffuse = continued && rt_pt_lobe_armed && (ps.packed_bounces_flags & SSS_ENTER_FLAG) == 0u;
		if ((diffuse || is_sample_zero(ps.packed_bounces_flags)) && rt_ir_enabled()) {
			MaterialProperties ir_material = material_properties_from_result(h, m, N, V);
			rt_pt_lobe_armed = diffuse;
			rt_pt_x1_record(h.hit_pos, rt_hit_prev_world_pos(h.hit_pos), N, h.geometry_normal, ir_material);
			ps.packed_bounces_flags |= RT_IR_SURFACE_FLAG | (diffuse ? RT_IR_DIFFUSE_FLAG : 0u);
		}
	}
	if (rc_training) {
		ps.packed_bounces_flags |= RT_RC_ELIGIBLE_FLAG;
	}
#ifdef RT_SHADOW_RESOLVE_AT_END
	}
	// The path state goes into the payload before the shadow queue is traced, so only the radiance and the random
	// state stay live across its shadow callables (the live state rule: Indiana Jones, NVIDIA's path tracing best
	// practices); the queue's light is added to the radiance the payload holds after. Same values, same rounding.
	path_pack(payload, ps);
	if (peel) {
		payload_set_peel_alpha(payload, peel_alpha); // the peel ray's payload keeps its alpha where the random state was
	}
#ifdef RT_STAGE_SHADE
	// rendering/pathtracing/path_core 2: the rest (the sky's ray, then the queue) is the resume pass's (raygen,
	// rt_wf_resume_hit_end()), from these.
	rt_sh_tail = true;
	rt_sh_peel = peel;
	rt_sh_radiance = ps.radiance;
	rt_sh_rng = ps.rng_state;
	rt_sh_light_scale = shadow_light_scale;
#else
	vec3 resolved_radiance = ps.radiance;
	uint resolve_rng = ps.rng_state;
	resolved_radiance += shadow_light_scale * rt_shadow_resolve(resolve_rng);
	rt_pt_x1_light_resolved();
#ifdef RT_SKY_RESOLVE_AT_END
	// After the queue: whether the sun reached the point decides if the sky's ray is worth tracing.
	if (any(greaterThan(rt_sky_req_light, vec3(0.0)))) {
		vec3 sky_light = shadow_light_scale * rt_sky_req_light;
		float trace_chance = 1.0;
		if (total_bounces == 0u && !peel && rt_material_feature(RT_MATERIAL_FEATURE_SKY_RAY_BY_SHARE)) {
			// Without the lamp's sample ReSTIR PT holds, which raygen takes back out of this radiance (rt_ir_take_light()).
			trace_chance = rt_shadow_ray_chance(sky_light, resolved_radiance - shadow_light_scale * rt_pt_cap_added);
		}
		if (trace_chance >= 1.0 || rand(resolve_rng) < trace_chance) {
			if (total_bounces == 0u) {
				rt_leaf_count(RT_LEAF_COUNT_SKY_RAYS_CAMERA);
			}
			vec3 visibility = rt_sky_visibility(rt_sky_req_origin, rt_sky_req_dir, resolve_rng);
			sky_light *= trace_chance >= 1.0 ? visibility : vec3(1.0) - (vec3(1.0) - visibility) / trace_chance;
		} else {
			rt_leaf_count(RT_LEAF_COUNT_SKY_SHARE_OUT);
		}
		resolved_radiance += sky_light;
	}
#endif
	payload_set_radiance(payload, resolved_radiance);
	if (!peel) {
		payload.rng_state = resolve_rng;
	}
#endif
#else
	path_pack(payload, ps);
#endif
}
