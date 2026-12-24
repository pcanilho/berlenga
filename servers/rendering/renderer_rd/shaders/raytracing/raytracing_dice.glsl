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
// brings that within the budget. MODE_SPLIT: one base triangle a thread: its corners into the base region, then, when
// split, its points and triangles reserved and one record per sub-triangle. MODE_SPLIT_ARGS: one thread, MODE_EMIT's
// indirect dispatch. MODE_EMIT: one sub-triangle record a thread. MODE_CLUSTER_BASE: one base triangle a thread, its
// cluster list entry (below). MODE_ARGS: one thread, the capture draw's indirect arguments. MODE_CLUSTER_RECORDS: one
// cluster list entry a thread, run by the path tracer once the capture's positions are copied.
//
// Cluster lists (job.cluster_capacity > 0; "Step 3b" in the note): every pattern written is one cluster, instantiated
// from a template built once per table config and winding (RTDisplacementDicer::_dice_build_templates). A list entry is
// (template, first vertex, first triangle): MODE_EMIT adds one per sub-triangle record; MODE_CLUSTER_BASE one per run of
// 64 whole base triangles (the combined template over their corners) or, in a run with a split triangle, one per whole
// base triangle. MODE_CLUSTER_RECORDS turns the list into the driver's instantiation records over the trace's copy of
// the positions, with the first triangle as cluster ID offset, so gl_PrimitiveID + gl_ClusterIDNV is the dice mesh's
// triangle and hits read the dice mesh as with a plain BLAS.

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
	uint record_count; // Sub-triangle records taken.
	uint cluster_count; // Cluster list entries taken.
	uint pad1;
	uint pad2;
	uint dispatch_args[4]; // MODE_EMIT's indirect dispatch (x, y, z), then padding.
	uint draw_args[4]; // Non-indexed indirect draw: vertex count, instance count, first vertex, first instance.
	// Indexed indirect draw (raster): index count, instance count, first index, vertex offset, first instance.
	uint indexed_args[5];
	uint pad3;
	uint pad4;
	uint pad5;
	uint cluster_dispatch[4]; // MODE_CLUSTER_RECORDS' indirect dispatch (x, y, z), then padding.
}
counters;

// Per job: the triangles its split triangles needed at the dice rate, read back to size its dice mesh.
layout(set = 0, binding = 8, std430) restrict buffer Stats {
	uint needed[];
}
stats;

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
	uint stats_slot; // In stats; 0xFFFFFFFF for none.
	uint first_instance; // The capture draw's first instance: a MultiMesh record diced on its own.
	uint cluster_capacity; // Cluster list entries; 0 without cluster templates.
	float fade_distance; // From here on the material's relief has faded out: edges are not split. Infinite for none.
	vec4 view_planes[5]; // xyz: outward normals of the view's sides and of its back, through the camera.
	float off_view_scale; // The dice rate's factor well outside the view; 1 for none.
	float bound; // The most the relief stands off the surface (metres), where off_view_scale is over 1.
	float pad0;
	float pad1;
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

#if defined(MODE_SPLIT) || defined(MODE_EMIT)
// Each dice mesh triangle's base triangle: a hit on it finds the base triangle's corners (3t, 3t + 1, 3t + 2) there.
layout(set = 0, binding = 11, std430) restrict writeonly buffer BaseTriangles {
	uint v[];
}
base_triangles;
#endif

// Template indices: the table config's two windings first (2 * config, + 1 mirrored), then these.
#define TEMPLATE_SINGLE (2u * CONFIG_COUNT)
#define TEMPLATE_COMBINED (2u * CONFIG_COUNT + 1u)
#define COMBINED_TRIANGLES 64u

#if defined(MODE_EMIT) || defined(MODE_CLUSTER_BASE) || defined(MODE_CLUSTER_RECORDS)
// Template, first vertex, first triangle, unused.
layout(set = 0, binding = 9, std430) restrict buffer ClusterList {
	uvec4 entries[];
}
cluster_list;

void add_cluster(uint p_template, uint p_first_vertex, uint p_first_triangle) {
	uint slot = atomicAdd(counters.cluster_count, 1u);
	if (slot < job.cluster_capacity) {
		cluster_list.entries[slot] = uvec4(p_template, p_first_vertex, p_first_triangle, 0u);
	}
}
#endif

#ifdef MODE_CLUSTER_RECORDS
// The instantiation's record count (word 0), the bottom-level record (words 4 to 7), then from word
// CLUSTER_RECORD_WORDS0 one VkClusterAccelerationStructureInstantiateClusterInfoNV (8 words) per entry.
layout(set = 0, binding = 10, std430) restrict writeonly buffer ClusterRecords {
	uint words[];
}
cluster_records;

#define CLUSTER_RECORD_WORDS0 64u

layout(push_constant, std430) uniform ClusterParams {
	uvec2 vertex_address; // float3 positions of the dice mesh's points, as the trace copied them.
	uvec2 template_address; // Template 0; template i at + i * template_stride.
	uvec2 clas_addresses; // The uint64 array the instantiation writes each cluster's address to.
	uint template_stride;
	uint pad;
}
cluster_params;

uvec2 add64(uvec2 a, uint b) {
	uint carry;
	uint lo = uaddCarry(a.x, b, carry);
	return uvec2(lo, a.y + carry);
}
#endif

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

// Mesh-space position; compressed sources store unorm16 fractions of their AABB (as fetch_object_position()).
vec3 read_position(in GeometryData g, uint p_index) {
	Uint32Buffer vb = Uint32Buffer(g.vertex_address);
	uint w = p_index * max(g.position_stride >> 2u, 1u);
	if ((g.flags & FLAG_COMPRESSED) != 0u) {
		uint w0 = vb.v[w];
		uint w1 = vb.v[w + 1u];
		vec3 f = vec3(float(w0 & 0xFFFFu), float(w0 >> 16), float(w1 & 0xFFFFu)) / 65535.0;
		return f * vec3(g.aabb_size_x, g.aabb_size_y, g.aabb_size_z) + vec3(g.aabb_pos_x, g.aabb_pos_y, g.aabb_pos_z);
	}
	return vec3(uintBitsToFloat(vb.v[w]), uintBitsToFloat(vb.v[w + 1u]), uintBitsToFloat(vb.v[w + 2u]));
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
		TBNResult tbn = (rows.src.flags & FLAG_COMPRESSED) != 0u ? fetch_tbn_compressed_vertex(rows.src, p_index) : fetch_tbn_uncompressed_vertex(rows.src, p_index);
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

// Blends of two or three points, one attribute at a time; normals and tangents are renormalised, the binormal sign
// follows the larger weight.
float blend_float(float a, float b, float c, vec3 w) {
	return a * w.x + b * w.y + c * w.z;
}

vec2 blend_vec2(vec2 a, vec2 b, vec2 c, vec3 w) {
	return a * w.x + b * w.y + c * w.z;
}

vec3 blend_vec3(vec3 a, vec3 b, vec3 c, vec3 w) {
	return a * w.x + b * w.y + c * w.z;
}

vec4 blend_vec4(vec4 a, vec4 b, vec4 c, vec3 w) {
	return a * w.x + b * w.y + c * w.z;
}

vec3 blend_direction(vec3 a, vec3 b, vec3 c, vec3 w) {
	vec3 d = blend_vec3(a, b, c, w);
	return dot(d, d) > 0.0 ? normalize(d) : a;
}

float blend_sign(float a, float b, float c, vec3 w) {
	return blend_float(a, b, c, w) < 0.0 ? -1.0 : 1.0;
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

bool less_position(vec3 a, vec3 b) {
	return a.x != b.x ? a.x < b.x : (a.y != b.y ? a.y < b.y : a.z < b.z);
}

// Distance from the camera to the edge from a to b, the same to the last bit whichever end comes first.
float edge_distance(vec3 a, vec3 b) {
	vec3 from = less_position(a, b) ? a : b;
	vec3 along = less_position(a, b) ? b - a : a - b;
	float t = clamp(dot(job.camera_px.xyz - from, along) / max(dot(along, along), 1e-12), 0.0, 1.0);
	return distance(from + along * t, job.camera_px.xyz);
}

// How much coarser the edge from a to b is split than the dice rate for lying outside the view: 1 in it and up to about
// 6 degrees past its sides, then up to job.off_view_scale from about 24 degrees on, as NVIDIA's forest demo eases its
// terrain's off-screen tessellation to a fifth (terrain_tessellation.h, TESS_OFFSCREEN_FACTOR). The whole ball round
// the edge, and its relief, must be past the side: a base edge can run from behind the camera into view. No screen
// pixel sees these triangles; shadows and bounced light do, and need no 2 px detail of them. Symmetric in a and b.
float edge_off_view(vec3 a, vec3 b) {
	vec3 to_middle = (a + b) * 0.5 - job.camera_px.xyz;
	float past = -distance(a, b);
	for (uint k = 0u; k < 5u; k++) {
		past = max(past, dot(job.view_planes[k].xyz, to_middle) - 0.5 * distance(a, b) - job.bound);
	}
	return mix(1.0, job.off_view_scale, smoothstep(0.1, 0.4, past / max(length(to_middle), 1e-4)));
}

// Segments of the edge from a to b (world): its length in pixels at its nearer end's distance over the rate, at most
// p_max. 1 once all of it lies past the relief's fade, by its nearest point, so an edge on the side of a surface the
// CPU left undiced (its box past the fade) has no points that surface lacks. Symmetric in a and b, so both triangles
// sharing the edge agree.
uint edge_segments(vec3 a, vec3 b, float p_rate, uint p_max) {
	if (job.orthogonal == 0u && edge_distance(a, b) >= job.fade_distance) {
		return 1u;
	}
	float d = job.orthogonal != 0u ? 1.0 : max(min(distance(a, job.camera_px.xyz), distance(b, job.camera_px.xyz)), 1e-4);
	float segments = ceil(distance(a, b) * job.camera_px.w / d / (p_rate * edge_off_view(a, b)));
	// Non-finite positions (a broken mesh) must not reach the loops sized by this.
	return segments >= 1.0 ? uint(min(segments, float(p_max))) : 1u;
}

// The stored config for factors of any order, as RTTessTable::lookup(): pattern corner k sits on corner r_corners[k];
// r_sorted are the pattern's edge factors; r_mirrored flips the winding.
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

// ---------------------------------------------------------------------------------------------------------------
// Splitting. A base edge e gets F[e] segments (up to MAX_SEGMENTS * MAX_SPLIT), its points at exactly j / F[e] of the
// edge from its lexicographically smaller end. A triangle with an edge past MAX_SEGMENTS is cut into an N x N grid of
// sub-triangles (N = ceil(max F / MAX_SEGMENTS)); grid corners on a base edge snap to that edge's points, so whatever N
// the neighbour across the edge picks, both generate the same points there. A sub-edge along a base edge takes the
// base points between its corners; an inner sub-edge takes its own length's segments, computed alike by the two
// sub-triangles sharing it.

#define MAX_SPLIT 16u

struct Base {
	uint t;
	uvec3 idx;
	vec3 world[3];
	uvec3 F; // Segments of base edge e (corner e to e + 1).
	uint N; // Grid size.
};

Base load_base(uint t, float p_rate) {
	Base b;
	b.t = t;
	get_triangle_indices_ex(rows.src, t, b.idx.x, b.idx.y, b.idx.z);
	for (uint k = 0u; k < 3u; k++) {
		b.world[k] = world_of(read_position(rows.src, b.idx[k]));
	}
	uint max_f = MAX_SEGMENTS * MAX_SPLIT;
	b.F = uvec3(edge_segments(b.world[0], b.world[1], p_rate, max_f), edge_segments(b.world[1], b.world[2], p_rate, max_f),
			edge_segments(b.world[2], b.world[0], p_rate, max_f));
	b.N = clamp((max(b.F.x, max(b.F.y, b.F.z)) + MAX_SEGMENTS - 1u) / MAX_SEGMENTS, 1u, MAX_SPLIT);
	return b;
}

// Base edge e's lexicographically smaller end first.
bool edge_a_first(in Base b, uint e) {
	uint a = e;
	uint c = (e + 1u) % 3u;
	return less_position(b.world[a], b.world[c]) || (b.world[a] == b.world[c] && b.idx[a] < b.idx[c]);
}

// Base edge e's point J (counted from corner e): its fraction from the smaller end, as both triangles compute it.
float edge_fraction(in Base b, uint e, uint J, out uint r_lo, out uint r_hi) {
	bool a_first = edge_a_first(b, e);
	r_lo = a_first ? e : (e + 1u) % 3u;
	r_hi = a_first ? (e + 1u) % 3u : e;
	return float(a_first ? J : b.F[e] - J) / float(b.F[e]);
}

// The base edge grid corner g lies on (3: none) and its point there.
uint grid_edge(in Base b, uvec2 g, out uint r_J) {
	if (g.y == 0u) {
		r_J = g.x * b.F.x / b.N;
		return 0u;
	}
	if (g.x + g.y == b.N) {
		r_J = g.y * b.F.y / b.N;
		return 1u;
	}
	if (g.x == 0u) {
		r_J = (b.N - g.y) * b.F.z / b.N;
		return 2u;
	}
	r_J = 0u;
	return 3u;
}

// Grid corner g as base barycentrics (weights of base corners 0, 1, 2), snapped onto base edges.
vec3 grid_bary(in Base b, uvec2 g) {
	uint J;
	uint e = grid_edge(b, g, J);
	if (e == 3u) {
		return vec3(float(b.N - g.x - g.y), float(g.x), float(g.y)) / float(b.N);
	}
	uint lo;
	uint hi;
	float s = edge_fraction(b, e, J, lo, hi);
	vec3 w = vec3(0.0);
	w[lo] = 1.0 - s;
	w[hi] += s;
	if (J == 0u || J == b.F[e]) {
		// Exactly a base corner.
		w = vec3(0.0);
		w[J == 0u ? e : (e + 1u) % 3u] = 1.0;
	}
	return w;
}

vec3 bary_world(in Base b, vec3 w) {
	return b.world[0] * w.x + b.world[1] * w.y + b.world[2] * w.z;
}

// Sub-triangle k of the grid: its corners, counter-clockwise like the base triangle's. Upward triangles first,
// row by row, then downward ones.
void sub_corners(uint k, uint N, out uvec2 r_g[3]) {
	uint ups = N * (N + 1u) / 2u;
	bool up = k < ups;
	uint i = up ? k : k - ups;
	uint row = 0u;
	uint width = up ? N : N - 1u;
	while (i >= width) {
		i -= width;
		row++;
		width--;
	}
	if (up) {
		r_g[0] = uvec2(i, row);
		r_g[1] = uvec2(i + 1u, row);
		r_g[2] = uvec2(i, row + 1u);
	} else {
		r_g[0] = uvec2(i + 1u, row);
		r_g[1] = uvec2(i + 1u, row + 1u);
		r_g[2] = uvec2(i, row + 1u);
	}
}

struct Sub {
	uvec2 g[3];
	vec3 bary[3]; // Corners as base barycentrics.
	vec3 world[3];
	uvec3 f; // Segments of sub-edge k (corner k to k + 1), at most MAX_SEGMENTS.
	uvec3 base_edge; // The base edge sub-edge k lies along, or 3.
	uvec3 J0; // On a base edge: the base point at corner k.
	uvec3 J1; // On a base edge: the base point at corner k + 1.
};

Sub load_sub(in Base b, uint k, float p_rate) {
	Sub s;
	sub_corners(k, b.N, s.g);
	for (uint c = 0u; c < 3u; c++) {
		s.bary[c] = grid_bary(b, s.g[c]);
		s.world[c] = bary_world(b, s.bary[c]);
	}
	for (uint c = 0u; c < 3u; c++) {
		uvec2 ga = s.g[c];
		uvec2 gb = s.g[(c + 1u) % 3u];
		uint e = 3u;
		if (ga.y == 0u && gb.y == 0u) {
			e = 0u;
		} else if (ga.x + ga.y == b.N && gb.x + gb.y == b.N) {
			e = 1u;
		} else if (ga.x == 0u && gb.x == 0u) {
			e = 2u;
		}
		s.base_edge[c] = e;
		if (e < 3u) {
			// The corner's point on edge e itself (a base corner lies on two edges; grid_edge picks the first).
			uvec2 g2[2] = uvec2[2](ga, gb);
			uint js[2];
			for (uint q = 0u; q < 2u; q++) {
				uvec2 g = g2[q];
				uint along = e == 0u ? g.x : (e == 1u ? g.y : b.N - g.y);
				js[q] = along * b.F[e] / b.N;
			}
			s.J0[c] = js[0];
			s.J1[c] = js[1];
			uint d = js[0] > js[1] ? js[0] - js[1] : js[1] - js[0];
			s.f[c] = max(d, 1u);
		} else {
			s.J0[c] = 0u;
			s.J1[c] = 0u;
			s.f[c] = edge_segments(s.world[c], s.world[(c + 1u) % 3u], p_rate, MAX_SEGMENTS);
		}
	}
	return s;
}

uint pattern_triangles(uvec3 f) {
	uvec3 corners;
	uvec3 sorted;
	bool mirrored;
	uint config = lookup_config(f, corners, sorted, mirrored);
	return table.words[config * 4u + 2u];
}

uint pattern_vertices(uvec3 f) {
	uvec3 corners;
	uvec3 sorted;
	bool mirrored;
	uint config = lookup_config(f, corners, sorted, mirrored);
	return table.words[config * 4u + 3u];
}

#ifdef MODE_CLUSTER_BASE
// Whether MODE_SPLIT wrote base triangle t as itself (its corners 3t, 3t + 1, 3t + 2), not left it (0, 0, 0) for its
// split triangles.
bool written_whole(uint t) {
	uint slot = t * 3u + 1u;
	uint value = rows.dst.index_format == 0u ? (dst_indices.v[slot >> 1u] >> ((slot & 1u) * 16u)) & 0xFFFFu : dst_indices.v[slot];
	return value == slot;
}

shared uint run_split;
#endif

bool is_split(in Base b) {
	return b.F.x > 1u || b.F.y > 1u || b.F.z > 1u;
}

#ifdef MODE_EMIT
layout(set = 0, binding = 7, std430) restrict readonly buffer Records {
	uvec4 records[]; // Base triangle, sub-triangle | N << 16, first point, first triangle (past the base region).
}
records;
#endif
#ifdef MODE_SPLIT
layout(set = 0, binding = 7, std430) restrict writeonly buffer Records {
	uvec4 records[];
}
records;
#endif

#ifdef MODE_EMIT
// Every generated point is a recipe over the base triangle's three points: one of them as it is (exact), or a blend of
// up to three of them picked by index. Recipes are a few scalars; points are built from them one attribute at a time
// with selects. Holding Points in arrays indexed at run time (p[lo], sp[a]) kept them in scratch memory on RDNA3
// (256 VGPRs, 79 KB scratch): only arrays indexed by constants are split into registers (Mesa
// nir_opt_split_array_vars, nir_lower_vars_to_ssa; Collabora "Optimizing memory access in NIR", 2026), and register
// pressure decides occupancy (AMD GPUOpen "Occupancy explained", GPC 2024). Every attribute is computed with the same
// operations, in the same order, as the former whole-Point blend, so generated points are unchanged bit for bit.
struct Recipe {
	uvec3 idx;
	vec3 w;
	bool exact;
};

Recipe recipe_point(uint p_index) {
	Recipe r;
	r.idx = uvec3(p_index);
	r.w = vec3(1.0, 0.0, 0.0);
	r.exact = true;
	return r;
}

Recipe recipe_blend(uvec3 p_idx, vec3 p_w) {
	Recipe r;
	r.idx = p_idx;
	r.w = p_w;
	r.exact = false;
	return r;
}

Recipe pick_recipe(in Recipe r0, in Recipe r1, in Recipe r2, uint i) {
	return i == 0u ? r0 : (i == 1u ? r1 : r2);
}

// A base edge's point J as the neighbour computes it.
Recipe base_edge_recipe(in Base b, uint e, uint J) {
	if (J == 0u) {
		return recipe_point(e);
	}
	if (J == b.F[e]) {
		return recipe_point((e + 1u) % 3u);
	}
	uint lo;
	uint hi;
	float s = edge_fraction(b, e, J, lo, hi);
	return recipe_blend(uvec3(lo, hi, lo), vec3(1.0 - s, s, 0.0));
}

Recipe corner_recipe(in Base b, uvec2 g, vec3 w) {
	uint J;
	uint e = grid_edge(b, g, J);
	if (e < 3u) {
		return base_edge_recipe(b, e, J);
	}
	return recipe_blend(uvec3(0u, 1u, 2u), w);
}

float pick_float(float a, float b, float c, uint i) {
	return i == 0u ? a : (i == 1u ? b : c);
}

vec2 pick_vec2(vec2 a, vec2 b, vec2 c, uint i) {
	return i == 0u ? a : (i == 1u ? b : c);
}

vec3 pick_vec3(vec3 a, vec3 b, vec3 c, uint i) {
	return i == 0u ? a : (i == 1u ? b : c);
}

vec4 pick_vec4(vec4 a, vec4 b, vec4 c, uint i) {
	return i == 0u ? a : (i == 1u ? b : c);
}

// One attribute of a recipe's point, from the three base values of that attribute.
#define RECIPE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, m_r) \
	((m_r).exact ? pick_##m_type(m_a, m_b, m_c, (m_r).idx.x) : m_blend(pick_##m_type(m_a, m_b, m_c, (m_r).idx.x), pick_##m_type(m_a, m_b, m_c, (m_r).idx.y), pick_##m_type(m_a, m_b, m_c, (m_r).idx.z), (m_r).w))

// A point between two recipes' points (from lo, fraction f), as blend(lo, hi, lo, (1 - f, f, 0)) of the two points.
#define EDGE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, m_lo, m_hi, m_w) \
	m_blend(RECIPE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, m_lo), RECIPE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, m_hi), RECIPE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, m_lo), m_w)

// The generated point's attribute: lo's point, or the point at fraction f from lo's point to hi's when on_edge.
#define POINT_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c) \
	(p_on_edge ? EDGE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, p_lo, p_hi, edge_w) : RECIPE_ATTRIBUTE(m_type, m_blend, m_a, m_b, m_c, p_lo))

// Writes a generated point as write_point() would, each attribute built from the base points just before it is
// stored, so no whole generated Point is ever held.
void emit_point(uint p_index, in Point p0, in Point p1, in Point p2, in Recipe p_lo, bool p_on_edge, in Recipe p_hi, float p_f) {
	vec3 edge_w = vec3(1.0 - p_f, p_f, 0.0);
	vec3 position = POINT_ATTRIBUTE(vec3, blend_vec3, p0.position, p1.position, p2.position);
	uint w = p_index * 3u;
	dst_vertices.v[w] = floatBitsToUint(position.x);
	dst_vertices.v[w + 1u] = floatBitsToUint(position.y);
	dst_vertices.v[w + 2u] = floatBitsToUint(position.z);
	if (rows.dst.normal_byte_offset != OFFSET_NONE) {
		uint nw = (rows.dst.normal_byte_offset >> 2u) + p_index * (rows.dst.normal_stride >> 2u);
		dst_vertices.v[nw] = encode_normal(POINT_ATTRIBUTE(vec3, blend_direction, p0.normal, p1.normal, p2.normal));
		if (rows.dst.normal_stride >= 8u) {
			vec3 tangent = POINT_ATTRIBUTE(vec3, blend_direction, p0.tangent, p1.tangent, p2.tangent);
			float binormal_sign = POINT_ATTRIBUTE(float, blend_sign, p0.binormal_sign, p1.binormal_sign, p2.binormal_sign);
			dst_vertices.v[nw + 1u] = encode_tangent(tangent, binormal_sign);
		}
	}
	if (rows.dst.attribute_address == 0ul) {
		return;
	}
	uint base = p_index * (rows.dst.attribute_stride >> 2u);
	if (rows.dst.color_byte_offset != OFFSET_NONE) {
		dst_attributes.v[base + (rows.dst.color_byte_offset >> 2u)] = packUnorm4x8(POINT_ATTRIBUTE(vec4, blend_vec4, p0.color, p1.color, p2.color));
	}
	if (rows.dst.uv_byte_offset != OFFSET_NONE) {
		vec2 uv = POINT_ATTRIBUTE(vec2, blend_vec2, p0.uv, p1.uv, p2.uv);
		uint uw = base + (rows.dst.uv_byte_offset >> 2u);
		dst_attributes.v[uw] = floatBitsToUint(uv.x);
		dst_attributes.v[uw + 1u] = floatBitsToUint(uv.y);
	}
	if (rows.dst.uv2_byte_offset != OFFSET_NONE) {
		vec2 uv2 = POINT_ATTRIBUTE(vec2, blend_vec2, p0.uv2, p1.uv2, p2.uv2);
		uint uw = base + (rows.dst.uv2_byte_offset >> 2u);
		dst_attributes.v[uw] = floatBitsToUint(uv2.x);
		dst_attributes.v[uw + 1u] = floatBitsToUint(uv2.y);
	}
	for (uint k = 0u; k < 4u; k++) {
		uint fmt;
		uint offset = custom_offset(rows.dst, k, fmt);
		if (offset != OFFSET_NONE) {
			write_custom(base + (offset >> 2u), fmt, POINT_ATTRIBUTE(vec4, blend_vec4, p0.custom[k], p1.custom[k], p2.custom[k]));
		}
	}
}
#endif

void main() {
#ifdef MODE_SCALE
	if (gl_GlobalInvocationID.x == 0u) {
		float needed = float(counters.needed);
		float budget = float(max(job.extra_triangles, 1u));
		// Triangles fall with the square of the rate; a little margin absorbs the rounding up of segment counts.
		float scale = needed > budget ? sqrt(needed / budget) * 1.05 : 1.0;
		counters.scale_bits = floatBitsToUint(scale);
		if (job.stats_slot != 0xFFFFFFFFu) {
			stats.needed[job.stats_slot] = counters.needed;
		}
	}
	return;
#endif
#ifdef MODE_SPLIT_ARGS
	if (gl_GlobalInvocationID.x == 0u) {
		counters.dispatch_args[0] = (min(counters.record_count, job.extra_triangles) + 63u) / 64u;
		counters.dispatch_args[1] = 1u;
		counters.dispatch_args[2] = 1u;
	}
	return;
#endif
#ifdef MODE_ARGS
	if (gl_GlobalInvocationID.x == 0u) {
		counters.draw_args[0] = min(job.base_triangles * 3u + counters.vertex_alloc, job.vertex_capacity);
		counters.draw_args[1] = 1u;
		counters.draw_args[2] = 0u;
		counters.draw_args[3] = job.first_instance;
		// Triangles past the written ones in the extra region are never drawn; split base triangles stay (0, 0, 0).
		counters.indexed_args[0] = (job.base_triangles + min(counters.triangle_alloc, job.extra_triangles)) * 3u;
		counters.indexed_args[1] = 1u;
		counters.indexed_args[2] = 0u;
		counters.indexed_args[3] = 0u;
		counters.indexed_args[4] = job.first_instance;
		counters.cluster_dispatch[0] = (min(counters.cluster_count, job.cluster_capacity) + 63u) / 64u;
		counters.cluster_dispatch[1] = 1u;
		counters.cluster_dispatch[2] = 1u;
	}
	return;
#endif
#ifdef MODE_CLUSTER_BASE
	{
		// A workgroup is one run of 64 base triangles: no early return before the barriers.
		uint t = gl_GlobalInvocationID.x;
		bool whole = t < job.base_triangles && written_whole(t);
		if (gl_LocalInvocationIndex == 0u) {
			run_split = 0u;
		}
		barrier();
		if (!whole) {
			atomicOr(run_split, 1u);
		}
		barrier();
		if (run_split == 0u) {
			if (gl_LocalInvocationIndex == 0u) {
				add_cluster(TEMPLATE_COMBINED, t * 3u, t);
			}
		} else if (whole) {
			add_cluster(TEMPLATE_SINGLE, t * 3u, t);
		}
	}
	return;
#endif
#ifdef MODE_CLUSTER_RECORDS
	{
		uint count = min(counters.cluster_count, job.cluster_capacity);
		uint i = gl_GlobalInvocationID.x;
		if (i == 0u) {
			cluster_records.words[0] = count;
			// VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV: count, stride, references.
			cluster_records.words[4] = count;
			cluster_records.words[5] = 8u;
			cluster_records.words[6] = cluster_params.clas_addresses.x;
			cluster_records.words[7] = cluster_params.clas_addresses.y;
		}
		if (i >= count) {
			return;
		}
		uvec4 entry = cluster_list.entries[i];
		uvec2 template_address = add64(cluster_params.template_address, entry.x * cluster_params.template_stride);
		// The positions are 12 bytes apart: a 32-bit byte offset holds any dice mesh (vertex_capacity * 64 fits).
		uvec2 vertex_address = add64(cluster_params.vertex_address, entry.y * 12u);
		uint w = CLUSTER_RECORD_WORDS0 + i * 8u;
		// VkClusterAccelerationStructureInstantiateClusterInfoNV.
		cluster_records.words[w + 0u] = entry.z; // clusterIdOffset.
		cluster_records.words[w + 1u] = 0u; // geometryIndexOffset (24 bits), reserved.
		cluster_records.words[w + 2u] = template_address.x;
		cluster_records.words[w + 3u] = template_address.y;
		cluster_records.words[w + 4u] = vertex_address.x;
		cluster_records.words[w + 5u] = vertex_address.y;
		cluster_records.words[w + 6u] = 12u; // strideInBytes (64 bits).
		cluster_records.words[w + 7u] = 0u;
	}
	return;
#endif
#if defined(MODE_COUNT) || defined(MODE_SPLIT)
	uint t = gl_GlobalInvocationID.x;
	if (t >= job.base_triangles) {
		return;
	}
#ifdef MODE_COUNT
	float rate = job.dice_rate;
#else
	float rate = job.dice_rate * uintBitsToFloat(counters.scale_bits);
#endif
	Base b = load_base(t, rate);
	bool split = is_split(b);
	uint subs = b.N * b.N;
	uint triangles = 0u;
	uint vertices = 0u;
	if (split) {
		for (uint k = 0u; k < subs; k++) {
			Sub s = load_sub(b, k, rate);
			triangles += pattern_triangles(s.f);
			vertices += pattern_vertices(s.f);
		}
	}
#ifdef MODE_COUNT
	if (split) {
		atomicAdd(counters.needed, triangles);
	}
#else
	// The base region always holds the triangle's corners, so every point the draw reads is a real one.
	for (uint k = 0u; k < 3u; k++) {
		write_point(t * 3u + k, read_point(b.idx[k]));
	}
	uint vertex_base = 0u;
	uint triangle_base = 0u;
	uint record_base = 0u;
	bool reserved = split;
	if (split) {
		vertex_base = atomicAdd(counters.vertex_alloc, vertices);
		triangle_base = atomicAdd(counters.triangle_alloc, triangles);
		record_base = atomicAdd(counters.record_count, subs);
		split = vertex_base + vertices <= job.extra_vertices && triangle_base + triangles <= job.extra_triangles && record_base + subs <= job.extra_triangles;
	}
	if (!split) {
		write_triangle(t, uvec3(t * 3u, t * 3u + 1u, t * 3u + 2u));
		base_triangles.v[t] = t;
		// Record slots taken but not filled are marked, so MODE_EMIT skips them.
		for (uint k = record_base; reserved && k < min(record_base + subs, job.extra_triangles); k++) {
			records.records[k] = uvec4(0xFFFFFFFFu);
		}
		return;
	}
	vertex_base += job.base_triangles * 3u;
	triangle_base += job.base_triangles;
	for (uint k = 0u; k < subs; k++) {
		Sub s = load_sub(b, k, rate);
		records.records[record_base + k] = uvec4(t, k | (b.N << 16u), vertex_base, triangle_base);
		vertex_base += pattern_vertices(s.f);
		triangle_base += pattern_triangles(s.f);
	}
#endif
#endif
#ifdef MODE_EMIT
	uint r = gl_GlobalInvocationID.x;
	if (r >= min(counters.record_count, job.extra_triangles)) {
		return;
	}
	uvec4 record = records.records[r];
	if (record.x == 0xFFFFFFFFu) {
		return;
	}
	float rate = job.dice_rate * uintBitsToFloat(counters.scale_bits);
	Base b = load_base(record.x, rate);
	uint k = record.y & 0xFFFFu;
	Sub s = load_sub(b, k, rate);
	Point p0 = read_point(b.idx.x);
	Point p1 = read_point(b.idx.y);
	Point p2 = read_point(b.idx.z);
	Recipe sr0 = corner_recipe(b, s.g[0], s.bary[0]);
	Recipe sr1 = corner_recipe(b, s.g[1], s.bary[1]);
	Recipe sr2 = corner_recipe(b, s.g[2], s.bary[2]);

	uvec3 corners;
	uvec3 sorted;
	bool mirrored;
	uint config = lookup_config(s.f, corners, sorted, mirrored);
	uint first_triangle = table.words[config * 4u];
	uint first_vertex = table.words[config * 4u + 1u];
	uint triangle_count = table.words[config * 4u + 2u];
	uint vertex_count = table.words[config * 4u + 3u];
	uint vertex_base = record.z;
	uint triangle_base = record.w;

	for (uint i = 0u; i < vertex_count; i++) {
		uint packed = table.words[job.table_vertex_base + first_vertex + i];
		uint u = packed & 0xFFFFu;
		uint v = packed >> 16u;
		// Pattern edge q runs from pattern corner q to q + 1: (0,0) -> (1,0) -> (0,1) -> (0,0).
		uint edge = 3u;
		uint along = 0u; // Fixed-point fraction from pattern corner q.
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
		Recipe recipe;
		bool inner = false;
		Recipe inner_hi;
		float inner_f = 0.0;
		if (edge < 3u) {
			uint segments = sorted[edge];
			uint j = uint(round(float(along) * float(segments) / float(COORD_ONE)));
			uint a = corners[edge]; // Sub-triangle corners.
			uint c = corners[(edge + 1u) % 3u];
			if (j == 0u) {
				recipe = pick_recipe(sr0, sr1, sr2, a);
			} else if (j == segments) {
				recipe = pick_recipe(sr0, sr1, sr2, c);
			} else {
				// The sub-edge from sub corner a to c: sub-edge a when c follows a, else sub-edge c reversed.
				bool forward = c == (a + 1u) % 3u;
				uint se = forward ? a : c;
				uint e = s.base_edge[se];
				if (e < 3u) {
					// Along a base edge: base point J between the corners' own.
					uint ja = forward ? s.J0[se] : s.J1[se];
					uint jc = forward ? s.J1[se] : s.J0[se];
					uint J = jc >= ja ? ja + j : ja - j;
					recipe = base_edge_recipe(b, e, J);
				} else {
					// An inner sub-edge: from its lexicographically smaller corner, as the other sub-triangle does.
					bool a_first = less_position(s.world[a], s.world[c]);
					uint lo = a_first ? a : c;
					uint hi = a_first ? c : a;
					float f = float(a_first ? j : segments - j) / float(segments);
					recipe = pick_recipe(sr0, sr1, sr2, lo);
					inner_hi = pick_recipe(sr0, sr1, sr2, hi);
					inner_f = f;
					inner = true;
				}
			}
		} else {
			vec3 wp = vec3(float(COORD_ONE - u - v), float(u), float(v)) / float(COORD_ONE);
			vec3 w;
			w[corners.x] = wp.x;
			w[corners.y] = wp.y;
			w[corners.z] = wp.z;
			vec3 base_w = s.bary[0] * w.x + s.bary[1] * w.y + s.bary[2] * w.z;
			recipe = recipe_blend(uvec3(0u, 1u, 2u), base_w);
		}
		emit_point(vertex_base + i, p0, p1, p2, recipe, inner, inner_hi, inner_f);
	}
	for (uint i = 0u; i < triangle_count; i++) {
		uint packed = table.words[job.table_triangle_base + first_triangle + i];
		uvec3 tri = uvec3(packed & 0xFFu, (packed >> 8u) & 0xFFu, (packed >> 16u) & 0xFFu) + vertex_base;
		write_triangle(triangle_base + i, mirrored ? tri.xzy : tri);
		base_triangles.v[triangle_base + i] = record.x;
	}
	if (job.cluster_capacity > 0u) {
		add_cluster(config * 2u + (mirrored ? 1u : 0u), vertex_base, triangle_base);
	}
#endif
}
