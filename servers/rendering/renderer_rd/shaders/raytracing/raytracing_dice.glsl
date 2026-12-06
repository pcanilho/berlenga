#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference2 : require
#extension GL_ARB_gpu_shader_int64 : require

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// Tessellated displacement dicing (docs/ideas/tessellated-displacement.md, "Step 3 revised").
// Splits every triangle of a surface by a pattern of the triangle tessellation table (Karis, "How to tessellate",
// 2026; NVIDIA vk_tessellated_clusters' table) and writes the generated points' vertex() inputs into the surface's dice
// mesh. The capture then runs the material's own vertex() on them, so DISPLACEMENT moves every generated point.
//
// An edge's segment count depends on that edge alone (its length projected at its nearer end's distance over the
// dice rate), and points on an edge are placed at exact fractions of it from its lexicographically smaller end, so
// triangles sharing an edge generate the same points there: no cracks.
//
// Layout of the dice mesh: vertices [0, 3 * base) and triangles [0, base) are each base triangle's own corners and
// itself, used when it isn't split or when the budget is spent; split triangles take their points and triangles past
// those. The index buffer is cleared first, so triangles nobody wrote are degenerate.
//
// MODE_COUNT: triangles the split triangles need at the dice rate. MODE_SCALE: one thread, the rate's scale that
// brings that within the budget. MODE_EMIT: one base triangle a thread. MODE_ARGS: one thread, the capture draw's
// indirect arguments.

#include "raytracing_inc.glsl"

#include "raytracing_hit_inc.glsl"

#define MAX_SEGMENTS 11u
#define COORD_ONE 32768u

// The source surface's geometry row, then the dice mesh's (same layout, uncompressed), as the trace fills them.
layout(set = 0, binding = 0, std430) restrict readonly buffer Rows {
	GeometryData src;
	GeometryData dst;
}
rows;

// RTTessTable: four words per config (first triangle, first vertex, triangle count, vertex count), then the packed
// vertices (u low 16 bits, v high, COORD_ONE = 1), then the packed triangles (three 8-bit pattern vertex indices).
layout(set = 0, binding = 1, std430) restrict readonly buffer Table {
	uint words[];
}
table;

layout(set = 0, binding = 2, std430) restrict buffer Counters {
	uint needed; // MODE_COUNT: triangles split triangles need.
	uint scale_bits; // MODE_SCALE: float, the dice rate's scale.
	uint vertex_alloc; // Points taken past the base region.
	uint triangle_alloc; // Triangles taken past the base region.
	uint draw_args[4]; // Non-indexed indirect draw: vertex count, instance count, first vertex, first instance.
}
counters;

layout(set = 0, binding = 3, std430) restrict readonly buffer Job {
	vec4 model[3]; // Mesh to world, rows.
	vec4 camera_px; // Camera position (world), pixels a unit at unit distance.
	float dice_rate; // Pixels a segment.
	uint base_triangles;
	uint extra_vertices; // Capacity past the base region.
	uint extra_triangles;
	uint table_vertex_base;
	uint table_triangle_base;
	uint vertex_capacity;
	uint orthogonal; // Pixels a unit don't fall with distance.
}
job;

// The dice mesh's buffers, bound (not addressed) so the render graph orders the capture draw and the index copy after
// these writes.
layout(set = 0, binding = 4, std430) restrict buffer DstVertices {
	uint v[];
}
dst_vertices;

layout(set = 0, binding = 5, std430) restrict buffer DstAttributes {
	uint v[];
}
dst_attributes;

layout(set = 0, binding = 6, std430) restrict buffer DstIndices {
	uint v[];
}
dst_indices;

struct Point {
	vec3 position;
	vec3 normal;
	vec3 tangent;
	float binormal_sign;
	vec2 uv;
	vec2 uv2;
	vec4 color;
	vec4 custom[4];
};

vec3 world_of(vec3 p) {
	return vec3(dot(job.model[0], vec4(p, 1.0)), dot(job.model[1], vec4(p, 1.0)), dot(job.model[2], vec4(p, 1.0)));
}

vec3 read_position(in GeometryData g, uint p_index) {
	FloatBuffer vb = FloatBuffer(g.vertex_address);
	uint w = p_index * (g.position_stride >> 2u);
	return vec3(vb.v[w], vb.v[w + 1u], vb.v[w + 2u]);
}

// Byte offset of CUSTOM<p_index> inside the attribute stride, or OFFSET_NONE.
uint custom_offset(in GeometryData g, uint p_index, out uint r_fmt) {
	uint bits = g.custom_layout;
	r_fmt = (bits >> (8u + 4u * p_index)) & 0xFu;
	if ((r_fmt & 8u) == 0u) {
		return OFFSET_NONE;
	}
	uint offset = bits & 0xFFu;
	for (uint k = 0u; k < p_index; k++) {
		uint f = (bits >> (8u + 4u * k)) & 0xFu;
		if ((f & 8u) != 0u) {
			offset += custom_attrib_size(f & 7u);
		}
	}
	r_fmt &= 7u;
	return offset;
}

Point read_point(uint p_index) {
	Point p;
	p.position = read_position(rows.src, p_index);
	if (rows.src.normal_byte_offset != OFFSET_NONE) {
		TBNResult tbn = fetch_tbn_uncompressed_vertex(rows.src, p_index);
		p.normal = tbn.normal;
		p.tangent = tbn.tangent;
		p.binormal_sign = tbn.bitangent_sign;
	} else {
		p.normal = vec3(0.0, 1.0, 0.0);
		p.tangent = vec3(1.0, 0.0, 0.0);
		p.binormal_sign = 1.0;
	}
	p.uv = rows.src.uv_byte_offset != OFFSET_NONE ? fetch_uv_vertex(rows.src, rows.src.uv_byte_offset, rows.src.uv_scale_packed, p_index) : vec2(0.0);
	p.uv2 = rows.src.uv2_byte_offset != OFFSET_NONE ? fetch_uv_vertex(rows.src, rows.src.uv2_byte_offset, rows.src.uv2_scale_packed, p_index) : vec2(0.0);
	if (rows.src.color_byte_offset != OFFSET_NONE) {
		Uint32Buffer attr = Uint32Buffer(rows.src.attribute_address);
		p.color = unpackUnorm4x8(attr.v[p_index * (rows.src.attribute_stride >> 2u) + (rows.src.color_byte_offset >> 2u)]);
	} else {
		p.color = vec4(1.0);
	}
	for (uint k = 0u; k < 4u; k++) {
		uint fmt;
		uint offset = custom_offset(rows.src, k, fmt);
		p.custom[k] = offset != OFFSET_NONE ? fetch_custom_vertex(rows.src, offset >> 2u, fmt, p_index) : vec4(0.0);
	}
	return p;
}

// Blends two or three points; normals and tangents are renormalised, the binormal sign follows the larger weight.
Point blend(in Point a, in Point b, in Point c, vec3 w) {
	Point p;
	p.position = a.position * w.x + b.position * w.y + c.position * w.z;
	vec3 n = a.normal * w.x + b.normal * w.y + c.normal * w.z;
	vec3 t = a.tangent * w.x + b.tangent * w.y + c.tangent * w.z;
	p.normal = dot(n, n) > 0.0 ? normalize(n) : a.normal;
	p.tangent = dot(t, t) > 0.0 ? normalize(t) : a.tangent;
	float s = a.binormal_sign * w.x + b.binormal_sign * w.y + c.binormal_sign * w.z;
	p.binormal_sign = s < 0.0 ? -1.0 : 1.0;
	p.uv = a.uv * w.x + b.uv * w.y + c.uv * w.z;
	p.uv2 = a.uv2 * w.x + b.uv2 * w.y + c.uv2 * w.z;
	p.color = a.color * w.x + b.color * w.y + c.color * w.z;
	for (uint k = 0u; k < 4u; k++) {
		p.custom[k] = a.custom[k] * w.x + b.custom[k] * w.y + c.custom[k] * w.z;
	}
	return p;
}

uint pack_unorm16x2(vec2 p_value) {
	uvec2 q = uvec2(clamp(round(p_value * 65535.0), vec2(0.0), vec2(65535.0)));
	return q.x | (q.y << 16u);
}

// As Vector3::octahedron_encode() and octahedron_tangent_encode(), which the mesh format stores.
uint encode_normal(vec3 n) {
	return pack_unorm16x2(vec3_to_oct(n));
}

uint encode_tangent(vec3 t, float p_sign) {
	vec2 o = vec3_to_oct(t);
	o.y = max(o.y, 1.0 / 32767.0) * 0.5 + 0.5;
	o.y = p_sign >= 0.0 ? o.y : 1.0 - o.y;
	return pack_unorm16x2(o);
}

void write_custom(uint w, uint fmt, vec4 v) {
	switch (fmt) {
		case 0u:
			dst_attributes.v[w] = packUnorm4x8(v);
			break;
		case 1u:
			dst_attributes.v[w] = packSnorm4x8(v);
			break;
		case 2u:
			dst_attributes.v[w] = packHalf2x16(v.xy);
			break;
		case 3u:
			dst_attributes.v[w] = packHalf2x16(v.xy);
			dst_attributes.v[w + 1u] = packHalf2x16(v.zw);
			break;
		case 4u:
			dst_attributes.v[w] = floatBitsToUint(v.x);
			break;
		case 5u:
			dst_attributes.v[w] = floatBitsToUint(v.x);
			dst_attributes.v[w + 1u] = floatBitsToUint(v.y);
			break;
		case 6u:
			dst_attributes.v[w] = floatBitsToUint(v.x);
			dst_attributes.v[w + 1u] = floatBitsToUint(v.y);
			dst_attributes.v[w + 2u] = floatBitsToUint(v.z);
			break;
		default:
			dst_attributes.v[w] = floatBitsToUint(v.x);
			dst_attributes.v[w + 1u] = floatBitsToUint(v.y);
			dst_attributes.v[w + 2u] = floatBitsToUint(v.z);
			dst_attributes.v[w + 3u] = floatBitsToUint(v.w);
			break;
	}
}

void write_point(uint p_index, in Point p) {
	uint w = p_index * 3u;
	dst_vertices.v[w] = floatBitsToUint(p.position.x);
	dst_vertices.v[w + 1u] = floatBitsToUint(p.position.y);
	dst_vertices.v[w + 2u] = floatBitsToUint(p.position.z);
	if (rows.dst.normal_byte_offset != OFFSET_NONE) {
		uint nw = (rows.dst.normal_byte_offset >> 2u) + p_index * (rows.dst.normal_stride >> 2u);
		dst_vertices.v[nw] = encode_normal(p.normal);
		if (rows.dst.normal_stride >= 8u) {
			dst_vertices.v[nw + 1u] = encode_tangent(p.tangent, p.binormal_sign);
		}
	}
	if (rows.dst.attribute_address == 0ul) {
		return;
	}
	uint base = p_index * (rows.dst.attribute_stride >> 2u);
	if (rows.dst.color_byte_offset != OFFSET_NONE) {
		dst_attributes.v[base + (rows.dst.color_byte_offset >> 2u)] = packUnorm4x8(p.color);
	}
	if (rows.dst.uv_byte_offset != OFFSET_NONE) {
		uint uw = base + (rows.dst.uv_byte_offset >> 2u);
		dst_attributes.v[uw] = floatBitsToUint(p.uv.x);
		dst_attributes.v[uw + 1u] = floatBitsToUint(p.uv.y);
	}
	if (rows.dst.uv2_byte_offset != OFFSET_NONE) {
		uint uw = base + (rows.dst.uv2_byte_offset >> 2u);
		dst_attributes.v[uw] = floatBitsToUint(p.uv2.x);
		dst_attributes.v[uw + 1u] = floatBitsToUint(p.uv2.y);
	}
	for (uint k = 0u; k < 4u; k++) {
		uint fmt;
		uint offset = custom_offset(rows.dst, k, fmt);
		if (offset != OFFSET_NONE) {
			write_custom(base + (offset >> 2u), fmt, p.custom[k]);
		}
	}
}

void write_triangle(uint p_triangle, uvec3 p_indices) {
	if (rows.dst.index_format == 0u) {
		// 16-bit indices share words with the neighbouring triangles' indices: or them into the cleared buffer.
		for (uint k = 0u; k < 3u; k++) {
			uint slot = p_triangle * 3u + k;
			atomicOr(dst_indices.v[slot >> 1u], (p_indices[k] & 0xFFFFu) << ((slot & 1u) * 16u));
		}
	} else {
		dst_indices.v[p_triangle * 3u] = p_indices.x;
		dst_indices.v[p_triangle * 3u + 1u] = p_indices.y;
		dst_indices.v[p_triangle * 3u + 2u] = p_indices.z;
	}
}

// Segments of the edge from a to b (world): its length in pixels at its nearer end's distance over the rate.
// Symmetric in a and b, so both triangles sharing the edge agree.
uint edge_segments(vec3 a, vec3 b, float p_rate) {
	float d = job.orthogonal != 0u ? 1.0 : max(min(distance(a, job.camera_px.xyz), distance(b, job.camera_px.xyz)), 1e-4);
	float pixels = distance(a, b) * job.camera_px.w / d;
	return uint(clamp(ceil(pixels / p_rate), 1.0, float(MAX_SEGMENTS)));
}

// The stored config for factors of any order, as RTTessTable::lookup(): pattern corner k sits on base corner
// r_corners[k]; r_sorted are the pattern's edge factors; r_mirrored flips the winding.
uint lookup_config(uvec3 f, out uvec3 r_corners, out uvec3 r_sorted, out bool r_mirrored) {
	uint rotation = 0u;
	if (f.y >= f.x && f.y >= f.z) {
		rotation = 1u;
	} else if (f.z >= f.x && f.z >= f.y) {
		rotation = 2u;
	}
	uvec3 r = uvec3(f[rotation], f[(rotation + 1u) % 3u], f[(rotation + 2u) % 3u]);
	r_corners = uvec3(rotation, (rotation + 1u) % 3u, (rotation + 2u) % 3u);
	r_mirrored = false;
	if (r.z > r.y) {
		r = r.xzy;
		r_corners = r_corners.yxz;
		r_mirrored = true;
	}
	r_sorted = r;
	uint before_a = (r.x - 1u) * r.x * (r.x + 1u) / 6u;
	uint before_b = (r.y - 1u) * r.y / 2u;
	return before_a + before_b + (r.z - 1u);
}

bool less_position(vec3 a, vec3 b) {
	return a.x != b.x ? a.x < b.x : (a.y != b.y ? a.y < b.y : a.z < b.z);
}

void main() {
#ifdef MODE_SCALE
	if (gl_GlobalInvocationID.x == 0u) {
		float needed = float(counters.needed);
		float budget = float(max(job.extra_triangles, 1u));
		// Triangles fall with the square of the rate; a little margin absorbs the rounding up of segment counts.
		float scale = needed > budget ? sqrt(needed / budget) * 1.05 : 1.0;
		counters.scale_bits = floatBitsToUint(scale);
	}
	return;
#endif
#ifdef MODE_ARGS
	if (gl_GlobalInvocationID.x == 0u) {
		counters.draw_args[0] = min(job.base_triangles * 3u + counters.vertex_alloc, job.vertex_capacity);
		counters.draw_args[1] = 1u;
		counters.draw_args[2] = 0u;
		counters.draw_args[3] = 0u;
	}
	return;
#endif
#if defined(MODE_COUNT) || defined(MODE_EMIT)
	uint t = gl_GlobalInvocationID.x;
	if (t >= job.base_triangles) {
		return;
	}
	uvec3 idx;
	get_triangle_indices_ex(rows.src, t, idx.x, idx.y, idx.z);
	vec3 local[3] = vec3[3](read_position(rows.src, idx.x), read_position(rows.src, idx.y), read_position(rows.src, idx.z));
	vec3 world[3] = vec3[3](world_of(local[0]), world_of(local[1]), world_of(local[2]));
#ifdef MODE_COUNT
	float rate = job.dice_rate;
#else
	float rate = job.dice_rate * uintBitsToFloat(counters.scale_bits);
#endif
	uvec3 f = uvec3(edge_segments(world[0], world[1], rate), edge_segments(world[1], world[2], rate), edge_segments(world[2], world[0], rate));
	bool split = f.x > 1u || f.y > 1u || f.z > 1u;
	uvec3 corners;
	uvec3 sorted;
	bool mirrored;
	uint config = lookup_config(f, corners, sorted, mirrored);
	uint first_triangle = table.words[config * 4u];
	uint first_vertex = table.words[config * 4u + 1u];
	uint triangle_count = table.words[config * 4u + 2u];
	uint vertex_count = table.words[config * 4u + 3u];
#ifdef MODE_COUNT
	if (split) {
		atomicAdd(counters.needed, triangle_count);
	}
#else
	Point p[3] = Point[3](read_point(idx.x), read_point(idx.y), read_point(idx.z));
	// The base region always holds the triangle's corners, so every vertex the draw reads is a real point.
	for (uint k = 0u; k < 3u; k++) {
		write_point(t * 3u + k, p[k]);
	}
	uint vertex_base = 0u;
	uint triangle_base = 0u;
	if (split) {
		vertex_base = atomicAdd(counters.vertex_alloc, vertex_count);
		triangle_base = atomicAdd(counters.triangle_alloc, triangle_count);
		split = vertex_base + vertex_count <= job.extra_vertices && triangle_base + triangle_count <= job.extra_triangles;
	}
	if (!split) {
		write_triangle(t, uvec3(t * 3u, t * 3u + 1u, t * 3u + 2u));
		return;
	}
	vertex_base += job.base_triangles * 3u;
	triangle_base += job.base_triangles;

	for (uint i = 0u; i < vertex_count; i++) {
		uint packed = table.words[job.table_vertex_base + first_vertex + i];
		uint u = packed & 0xFFFFu;
		uint v = packed >> 16u;
		// Pattern edge k runs from pattern corner k to k + 1: (0,0) -> (1,0) -> (0,1) -> (0,0).
		uint edge = 3u;
		uint along = 0u; // Fixed-point fraction from pattern corner k.
		if (v == 0u) {
			edge = 0u;
			along = u;
		} else if (u + v == COORD_ONE) {
			edge = 1u;
			along = v;
		} else if (u == 0u) {
			edge = 2u;
			along = COORD_ONE - v;
		}
		Point point;
		if (edge < 3u) {
			uint segments = sorted[edge];
			uint j = uint(round(float(along) * float(segments) / float(COORD_ONE)));
			uint a = corners[edge];
			uint b = corners[(edge + 1u) % 3u];
			if (j == 0u) {
				point = p[a];
			} else if (j == segments) {
				point = p[b];
			} else {
				// From the lexicographically smaller end, so the neighbour across the edge computes the same point.
				bool a_first = less_position(world[a], world[b]) || (world[a] == world[b] && idx[a] < idx[b]);
				uint lo = a_first ? a : b;
				uint hi = a_first ? b : a;
				float s = float(a_first ? j : segments - j) / float(segments);
				point = blend(p[lo], p[hi], p[lo], vec3(1.0 - s, s, 0.0));
			}
		} else {
			vec3 wp = vec3(float(COORD_ONE - u - v), float(u), float(v)) / float(COORD_ONE);
			vec3 w;
			w[corners.x] = wp.x;
			w[corners.y] = wp.y;
			w[corners.z] = wp.z;
			point = blend(p[0], p[1], p[2], w);
		}
		write_point(vertex_base + i, point);
	}
	for (uint i = 0u; i < triangle_count; i++) {
		uint packed = table.words[job.table_triangle_base + first_triangle + i];
		uvec3 tri = uvec3(packed & 0xFFu, (packed >> 8u) & 0xFFu, (packed >> 16u) & 0xFFu) + vertex_base;
		write_triangle(triangle_base + i, mirrored ? tri.xzy : tri);
	}
#endif
#endif
}
