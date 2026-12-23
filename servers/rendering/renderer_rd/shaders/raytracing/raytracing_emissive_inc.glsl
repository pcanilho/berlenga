// Emissive surfaces as lights: what the closest hit and the pool drawn before the trace (emissive_pool.glsl) share.
//
// Requires: raytracing_hit_inc.glsl, rt_light_grid[] (raytracing_lights_inc.glsl).

// The pool's points and the uints of each: [0..2] its place in the trace's space, [3] its density over the lights'
// surface (0: emits nothing), [4] its colour (10 bits a channel) over the largest channel in [5], and in the top bits
// the surface's facing, [6] the triangle's normal and [7] the shading normal (octahedral).
#define RT_EMISSIVE_POOL_RECORDS 65536u
#define RT_EMISSIVE_POOL_UINTS 8u

// A vertex's object-space position (as gl_ObjectToWorldEXT takes it): compressed surfaces
// store unorm16 fractions of their AABB (the BLAS geometry transform decodes them), others floats.
vec3 fetch_object_position(in GeometryData geom, uint idx) {
	if ((geom.position_stride & RT_POSITIONS_QUANTIZED) != 0u) {
		return rt_quantized_position(geom.vertex_address, geom.position_stride, idx); // A quantized page (rt_resolve_streamed).
	}
	Uint32Buffer vb = Uint32Buffer(geom.vertex_address);
	uint stride_words = max(geom.position_stride >> 2, 1u);
	// Compressed positions are unorm16 x4 (stride 8); a streamed page's hit reads its float3 stream (stride 12, rt_resolve_streamed).
	if ((geom.flags & FLAG_COMPRESSED) != 0u && geom.position_stride == 8u) {
		uint w0 = vb.v[idx * stride_words];
		uint w1 = vb.v[idx * stride_words + 1u];
		vec3 f = vec3(float(w0 & 0xFFFFu), float(w0 >> 16), float(w1 & 0xFFFFu)) / 65535.0;
		return f * vec3(geom.aabb_size_x, geom.aabb_size_y, geom.aabb_size_z) + vec3(geom.aabb_pos_x, geom.aabb_pos_y, geom.aabb_pos_z);
	}
	return vec3(uintBitsToFloat(vb.v[idx * stride_words]), uintBitsToFloat(vb.v[idx * stride_words + 1u]), uintBitsToFloat(vb.v[idx * stride_words + 2u]));
}

// ============================================================================
// EMISSIVE SURFACES AS LIGHTS (RenderRaytracing::append_emissive_lights)
// ============================================================================
// The emissive section of the light grid buffer: [9] its start E (0: none); at E the entry
// count N and the geometry map size G, then N entries of 16 uints, then G uints (entry + 1).
// [10] is the start of the frame's pool of points on them (emissive_pool.glsl), with RT_EMISSIVE_POOL.
#define RT_EMISSIVE_ENTRY_UINTS 16u
#define RT_EMISSIVE_HEADER 4u

uint rt_emissive_count() {
	uint b = rt_light_grid[9];
	return b == 0u ? 0u : rt_light_grid[b];
}

// The entry sampling geometry p_geometry_idx, plus 1; 0 when it is not sampled as a light.
uint rt_emissive_entry_of(uint p_geometry_idx) {
	uint b = rt_light_grid[9];
	if (b == 0u) {
		return 0u;
	}
	uint n = rt_light_grid[b];
	if (p_geometry_idx >= rt_light_grid[b + 1u]) {
		return 0u;
	}
	return rt_light_grid[b + RT_EMISSIVE_HEADER + n * RT_EMISSIVE_ENTRY_UINTS + p_geometry_idx];
}

uint rt_emissive_entry_base(uint p_entry) {
	return rt_light_grid[9] + RT_EMISSIVE_HEADER + p_entry * RT_EMISSIVE_ENTRY_UINTS;
}

vec3 rt_emissive_to_world(uint p_base, vec3 p_obj) {
	vec4 p = vec4(p_obj, 1.0);
	return vec3(
			dot(uintBitsToFloat(uvec4(rt_light_grid[p_base + 0u], rt_light_grid[p_base + 1u], rt_light_grid[p_base + 2u], rt_light_grid[p_base + 3u])), p),
			dot(uintBitsToFloat(uvec4(rt_light_grid[p_base + 4u], rt_light_grid[p_base + 5u], rt_light_grid[p_base + 6u], rt_light_grid[p_base + 7u])), p),
			dot(uintBitsToFloat(uvec4(rt_light_grid[p_base + 8u], rt_light_grid[p_base + 9u], rt_light_grid[p_base + 10u], rt_light_grid[p_base + 11u])), p));
}

// A cached LOD level's triangle table (RTClusters::StaticLevel::light_table): a 16-byte header {cluster count,
// triangle count}, then per level cluster {first triangle, the level's triangles before it}.
layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer RTEmissiveLevelTriangles {
	uvec2 rows[];
};

// The p_n-th triangle of the geometry's light sampling set, as an index buffer triangle: a cached LOD level samples its
// own triangles (the ones its BLAS holds, so a light sample lands on the surface rays hit), others the first
// primitive_count triangles.
uint rt_emissive_level_triangle(GeometryData p_geom, uint p_n) {
	if (p_geom.emissive_triangles_address == 0ul) {
		return p_n;
	}
	RTEmissiveLevelTriangles table = RTEmissiveLevelTriangles(p_geom.emissive_triangles_address);
	uint count = table.rows[0].x;
	if (count == 0u) {
		return 0u;
	}
	uint lo = 0u;
	uint hi = count;
	while (lo + 1u < hi) {
		uint mid = (lo + hi) >> 1u;
		if (table.rows[2u + mid].y <= p_n) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	uvec2 row = table.rows[2u + lo];
	return row.x + (p_n - min(row.y, p_n));
}

// A triangle's world-space corners.
void rt_emissive_triangle(uint p_base, GeometryData p_geom, uint p_prim, out vec3 r_p0, out vec3 r_p1, out vec3 r_p2, out uint r_i0, out uint r_i1, out uint r_i2) {
	get_triangle_indices_ex(p_geom, p_prim, r_i0, r_i1, r_i2);
	r_p0 = rt_emissive_to_world(p_base, fetch_object_position(p_geom, r_i0));
	r_p1 = rt_emissive_to_world(p_base, fetch_object_position(p_geom, r_i1));
	r_p2 = rt_emissive_to_world(p_base, fetch_object_position(p_geom, r_i2));
}

// A density over the light's surface as one over solid angle, p_d the way from the shaded point to it.
float rt_emissive_solid_angle_pdf(float p_pdf_area, vec3 p_normal, vec3 p_d) {
	float d2 = dot(p_d, p_d);
	float cos_l = abs(dot(p_normal, p_d)) * inversesqrt(max(d2, 1e-12));
	return cos_l > 1e-6 ? p_pdf_area * d2 / cos_l : 0.0;
}

// Whether a surface with this facing (RTEmissiveCandidate::facing) and shading normal emits against p_L.
bool rt_emissive_faces(uint p_facing, vec3 p_normal, vec3 p_L) {
	return (p_facing & 1u) != 0u || (dot(p_normal, -p_L) > 0.0) != ((p_facing & 2u) != 0u);
}

// Solid-angle density with which lights_emissive_sample() picks the point p_light on triangle
// (p0, p1, p2) of entry p_entry (index, not + 1), seen from p_from.
float rt_emissive_pdf(uint p_entry, uint p_triangles, vec3 p0, vec3 p1, vec3 p2, vec3 p_from, vec3 p_light) {
	vec3 c = cross(p1 - p0, p2 - p0);
	float twice_area = length(c);
	if (!(twice_area > 0.0)) {
		return 0.0;
	}
	float prob = uintBitsToFloat(rt_light_grid[rt_emissive_entry_base(p_entry) + 15u]);
	return rt_emissive_solid_angle_pdf(prob / (float(p_triangles) * 0.5 * twice_area), c / twice_area, p_light - p_from);
}
