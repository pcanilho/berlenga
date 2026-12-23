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
#define RT_EMISSIVE_HEADER 12u
// Their triangles' weights are summed in groups of this many, three levels of them (emissive_pool.glsl).
#define RT_EMISSIVE_GROUP 256u

uint rt_emissive_count() {
	uint b = rt_light_grid[9];
	return b == 0u ? 0u : rt_light_grid[b];
}

// The weight of all their triangles; 0 while nothing has summed it, and no light is drawn.
float rt_emissive_total() {
	return uintBitsToFloat(rt_light_grid[rt_light_grid[9] + 2u]);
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

// How likely a triangle is picked, for each unit of its area and before the division by rt_emissive_total(): its
// surface's radiance over the squared distance from the camera (no nearer than the triangle's size). Every triangle is
// a light of its own, as in RTXDI and RTXPT: picked with equal chances, a small one of a mesh with uneven triangles took
// as many samples as a large one, and a long mesh was weighed by the distance to its nearest end.
float rt_emissive_triangle_weight(uint p_base, vec3 p0, vec3 p1, vec3 p2, float p_twice_area) {
	uint b = rt_light_grid[9];
	vec3 camera = vec3(uintBitsToFloat(rt_light_grid[b + 6u]), uintBitsToFloat(rt_light_grid[b + 7u]), uintBitsToFloat(rt_light_grid[b + 8u]));
	vec3 d = clamp(camera, min(p0, min(p1, p2)), max(p0, max(p1, p2))) - camera;
	return uintBitsToFloat(rt_light_grid[p_base + 15u]) / max(max(dot(d, d), 0.5 * p_twice_area), 1e-6);
}

// The place of the first sum of the group at p_first that is over r_u, a number below the group's whole weight;
// r_u becomes its part within that place.
uint rt_emissive_find(uint p_first, inout float r_u) {
	// Rounding may have carried it to the end, where places without weight can be.
	r_u = min(r_u, uintBitsToFloat(rt_light_grid[p_first + RT_EMISSIVE_GROUP - 1u]) * 0.9999999);
	uint lo = 0u;
	uint hi = RT_EMISSIVE_GROUP - 1u;
	while (lo < hi) {
		uint mid = (lo + hi) >> 1u;
		if (r_u < uintBitsToFloat(rt_light_grid[p_first + mid])) {
			hi = mid;
		} else {
			lo = mid + 1u;
		}
	}
	if (lo > 0u) {
		r_u = max(r_u - uintBitsToFloat(rt_light_grid[p_first + lo - 1u]), 0.0);
	}
	return lo;
}

// The entry a bin belongs to.
uint rt_emissive_bin_entry(uint p_bin) {
	uint lo = 0u;
	uint hi = rt_emissive_count();
	while (lo + 1u < hi) {
		uint mid = (lo + hi) >> 1u;
		if (rt_light_grid[rt_emissive_entry_base(mid) + 14u] <= p_bin) {
			lo = mid;
		} else {
			hi = mid;
		}
	}
	return lo;
}

// The first sums of a level of them: 0 the bins, 1 their groups, 2 the groups of those.
uint rt_emissive_level(uint p_level) {
	uint b = rt_light_grid[9];
	uint start = rt_light_grid[b + 5u];
	uint groups = (rt_light_grid[b + 4u] + RT_EMISSIVE_GROUP - 1u) / RT_EMISSIVE_GROUP;
	if (p_level > 0u) {
		start += groups * RT_EMISSIVE_GROUP;
	}
	if (p_level > 1u) {
		start += (groups + RT_EMISSIVE_GROUP - 1u) / RT_EMISSIVE_GROUP * RT_EMISSIVE_GROUP;
	}
	return start;
}

// The bin holding p_u of the whole weight (0 to 1), and in r_rest the weight before the point within the bin.
uint rt_emissive_pick_bin(float p_u, out float r_rest) {
	r_rest = p_u * rt_emissive_total();
	uint place = rt_emissive_find(rt_emissive_level(2u), r_rest);
	place = place * RT_EMISSIVE_GROUP + rt_emissive_find(rt_emissive_level(1u) + place * RT_EMISSIVE_GROUP, r_rest);
	return place * RT_EMISSIVE_GROUP + rt_emissive_find(rt_emissive_level(0u) + place * RT_EMISSIVE_GROUP, r_rest);
}

// Whether a surface with this facing (RTEmissiveCandidate::facing) and shading normal emits against p_L.
bool rt_emissive_faces(uint p_facing, vec3 p_normal, vec3 p_L) {
	return (p_facing & 1u) != 0u || (dot(p_normal, -p_L) > 0.0) != ((p_facing & 2u) != 0u);
}

// A triangle drawn from an emissive surface.
struct RTEmissivePick {
	uint base; // Its entry's place.
	uint geometry_idx;
	GeometryData geom; // Resolved to the triangle's page.
	vec3 p0, p1, p2;
	uint i0, i1, i2;
	vec3 normal;
	float pdf_area; // The density of a point on it over the lights' surface.
};

// The p_n-th triangle of the entry at p_base, with its weight: false without area. r_pick.geom is the surface's.
bool rt_emissive_read(uint p_n, inout RTEmissivePick r_pick, out float r_weight) {
	uint prim = rt_emissive_level_triangle(r_pick.geom, p_n);
	// A level built from streamed pages: the triangle's corners and attributes come from its page.
	rt_resolve_streamed(r_pick.geom, prim);
	rt_emissive_triangle(r_pick.base, r_pick.geom, prim, r_pick.p0, r_pick.p1, r_pick.p2, r_pick.i0, r_pick.i1, r_pick.i2);
	vec3 c = cross(r_pick.p1 - r_pick.p0, r_pick.p2 - r_pick.p0);
	float twice_area = length(c);
	r_weight = 0.0;
	if (!(twice_area > 0.0) || isinf(twice_area)) {
		return false;
	}
	r_pick.normal = c / twice_area;
	r_pick.pdf_area = rt_emissive_triangle_weight(r_pick.base, r_pick.p0, r_pick.p1, r_pick.p2, twice_area);
	r_weight = r_pick.pdf_area * 0.5 * twice_area;
	return true;
}

// The triangles of a bin, as places in its entry's set: [x, y).
uvec2 rt_emissive_bin_triangles(uint p_bin, uint p_base, uint p_triangles) {
	uint shift = rt_light_grid[rt_light_grid[9] + 3u];
	uint first = (p_bin - rt_light_grid[p_base + 14u]) << shift;
	return uvec2(first, min(first + (1u << shift), p_triangles));
}

// Picks a triangle by the light it sends, p_u from 0 to 1. False when there is none.
bool rt_emissive_pick(float p_u, out RTEmissivePick r_pick) {
	float total = rt_emissive_total();
	if (!(total > 0.0)) {
		return false;
	}
	float rest;
	uint bin = rt_emissive_pick_bin(p_u, rest);
	r_pick.base = rt_emissive_entry_base(rt_emissive_bin_entry(bin));
	r_pick.geometry_idx = rt_light_grid[r_pick.base + 12u];
	GeometryData geom = geometries[r_pick.geometry_idx];
	uvec2 range = rt_emissive_bin_triangles(bin, r_pick.base, geom.primitive_count);
	bool found = false;
	for (uint n = range.x; n < range.y; n++) {
		RTEmissivePick candidate = r_pick;
		candidate.geom = geom;
		float weight;
		if (!rt_emissive_read(n, candidate, weight)) {
			continue;
		}
		r_pick = candidate; // Kept if rounding carries the number past the last one.
		found = true;
		if (rest < weight) {
			break;
		}
		rest -= weight;
	}
	r_pick.pdf_area /= total;
	return found;
}

// Solid-angle density with which lights_emissive_sample() picks the point p_light on triangle
// (p0, p1, p2) of entry p_entry (index, not + 1), seen from p_from.
float rt_emissive_pdf(uint p_entry, vec3 p0, vec3 p1, vec3 p2, vec3 p_from, vec3 p_light) {
	vec3 c = cross(p1 - p0, p2 - p0);
	float twice_area = length(c);
	float total = rt_emissive_total();
	if (!(twice_area > 0.0) || !(total > 0.0)) {
		return 0.0;
	}
	return rt_emissive_solid_angle_pdf(rt_emissive_triangle_weight(rt_emissive_entry_base(p_entry), p0, p1, p2, twice_area) / total, c / twice_area, p_light - p_from);
}
