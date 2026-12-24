#[compute]

#version 450

#VERSION_DEFINES

// The Forward+ scene shader's depth-only draws rasterized in compute (docs/ideas/software-raster.md, "Moving plants"):
// a workgroup poses the vertices of one meshlet of one copy with the material's own vertex stage, unchanged, then each
// thread rasterizes one of its triangles into a depth buffer (32-bit atomicMax, reversed Z) that
// compute_raster_emit.glsl lays into the pass. A level of one small meshlet packs several copies into a workgroup.
// Triangles over RASTER_SMALL_SPAN pixels go to a list the emit pass draws with the hardware.
// MODE_RASTER_VISIBILITY, the camera's depth prepass: 64 bits a pixel, the depth above and below it the workgroup's
// number in the pass (25 bits) and the triangle in it (7), as Nanite's visible cluster and triangle (Karis et al.,
// SIGGRAPH 2021). No list of visible clusters is kept: compute_raster_visibility_inc.glsl finds the draw a number came
// from by the sums the dispatches were made from.

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#ifdef MODE_RASTER_VISIBILITY
#extension GL_EXT_shader_atomic_int64 : require
#endif

#define USE_COMPUTE_RASTER

#include "../billboard_inc.glsl"
#include "../half_inc.glsl"
#include "scene_forward_clustered_inc.glsl"
#include "scene_forward_clustered_mesh_words_inc.glsl"

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// The vertex stage (scene_forward_clustered_vertex_inc.glsl) with its inputs and outputs as plain globals.
#define VS_IN_COMPUTE
#define VS_IN(m_location, m_type, m_name) m_type m_name;
#define VS_OUT(m_location, m_type, m_name) m_type m_name;
#define VS_OUT_FLAT(m_location, m_type, m_name) m_type m_name;
#define VS_INVARIANT_POSITION
// As the vertex stage's gl_Position: neither may fuse the transform its own way. In two steps, since glslang gives a
// global declared precise at once the storage of a local.
vec4 vs_position;
precise vs_position;
int vs_vertex_index;
int vs_instance_index;
float vs_point_size;
#define VS_POSITION vs_position
#define VS_VERTEX_INDEX vs_vertex_index
#define VS_INSTANCE_INDEX vs_instance_index
#define VS_POINT_SIZE vs_point_size
#define VS_CLIP_DISTANCE vs_clip_distance
#define VS_BASE_INSTANCE 0
#define VS_DRAW_ID 0
#define VS_BASE_VERTEX 0
#include "scene_forward_clustered_vertex_decls_inc.glsl"
#include "scene_forward_clustered_vertex_fetch_inc.glsl"
#include "scene_forward_clustered_vertex_inc.glsl"

#define RASTER_FLAG_CULL_BACK 1u
#define RASTER_FLAG_CULL_FRONT 2u
#define RASTER_FLAG_FRONT_COUNTER_CLOCKWISE 4u

#define RASTER_PACK_MAX 16u // RenderForwardClustered::COMPUTE_RASTER_PACK_MAX

// clang-format off
#ifdef MODE_RASTER_VISIBILITY
layout(buffer_reference, std430, buffer_reference_align = 8) buffer RasterDepth {
	uint64_t data[];
};
#else
layout(buffer_reference, std430, buffer_reference_align = 4) buffer RasterDepth {
	uint data[];
};
#endif

layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer RasterDraws {
	DrawCall data[];
};

// What the GPU made of the culled draws (software_raster.glsl, MODE_COMPUTE_RASTER_COUNT and _ARGS), per draw: its
// instances (drawn by clusters: its commands), the first of them, and the workgroups of the draws before it in its block
// of 64.
struct RasterDrawCount {
	uint instances;
	uint first_instance;
	uint groups_before;
};

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RasterCounts {
	RasterDrawCount data[];
};

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RasterBlocks {
	uint data[]; // Per block, the workgroups of the batch's blocks before it.
};

// A triangle for the hardware (compute_raster_emit.glsl): its corners in clip space, its view's rectangle and its fade.
struct RasterBig {
	vec4 clip[3];
	uvec4 view; // x: 1 + the view (0: none), y: the record's fade, z: MODE_RASTER_VISIBILITY, the pixel's low 32 bits
};

layout(buffer_reference, std430, buffer_reference_align = 16) buffer RasterBigList {
	uint vertex_count; // The indirect draw.
	uint instance_count;
	uint first_vertex;
	uint first_instance;
	uint capacity;
	uint asked; // Triangles asked for, those past the capacity included.
	uint pad0;
	uint pad1;
	RasterBig triangles[];
};

layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer RasterPass {
	uvec2 depth_address;
	uvec2 big_address;
	ivec2 size; // The pass's rectangle, in pixels.
	ivec2 origin; // Its corner in the framebuffer.
	uvec2 cluster_commands_address;
	uvec2 cluster_sums_address;
	uvec2 batches_address; // software_raster.glsl, Batch.
	uvec2 pad;
};

layout(push_constant, std430) uniform Batch {
	uvec2 pass_address;
	uvec2 draws_address;
	uvec2 counts_address;
	uvec2 blocks_address;
	uint first_block; // Its draws are blocks of their own: from 64 x first_block.
	uint block_count;
	uint draw_count;
	uint index; // Its place in the pass's batches.
}
batch;
// clang-format on

shared uint s_block; // The last block, then the last draw of it, that starts at this workgroup or before it.
shared uint s_draw;
shared uint s_command; // Drawn by clusters: the same among its commands.

shared vec4 s_clip[64];
shared ivec2 s_window[64]; // 8 sub-pixel bits.
shared uint s_view[RASTER_PACK_MAX]; // Per copy, 1 + its view, 0: the pass has none.
shared uint s_fade[RASTER_PACK_MAX];

#define RASTER_WINDOW_MAX 2097152.0 // Pixels: differences of two sub-pixel positions stay in 32 bits.

RasterDepth raster_depth;
ivec2 raster_size;
uint raster_fade;
#ifdef MODE_RASTER_VISIBILITY
uint raster_name;
#endif
vec2 raster_fade_origin;

// The dithered crossfade the fragment stage would discard by (scene_forward_clustered.glsl, the record's fade).
bool raster_fade_discards(ivec2 p_pixel) {
	vec2 frag_coord = vec2(p_pixel) + 0.5 + raster_fade_origin;
	float share = float(raster_fade & 0x7Fu) / 127.0;
	float threshold = fract(52.9829189 * fract(dot(floor(frag_coord), vec2(0.06711056, 0.00583715))));
	return bool(raster_fade & 0x80u) ? threshold >= share : threshold < share;
}

void raster_write(int p_x, int p_y, float p_depth) {
	if (raster_fade != 0u && raster_fade_discards(ivec2(p_x, p_y))) {
		return;
	}
#ifdef MODE_RASTER_VISIBILITY
	const uint64_t value = (uint64_t(floatBitsToUint(p_depth)) << 32) | uint64_t(raster_name);
	const int at = p_y * raster_size.x + p_x;
	// The pixel only ever grows, so an old value read here can at worst let the atomic run for nothing.
	if (raster_depth.data[at] < value) {
		atomicMax(raster_depth.data[at], value);
	}
#else
	atomicMax(raster_depth.data[p_y * raster_size.x + p_x], floatBitsToUint(p_depth));
#endif
}

#define RASTER_SMALL_TRIANGLES
#include "software_raster_inc.glsl"

void main() {
	RasterPass pass = RasterPass(batch.pass_address);
	uint group = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x;
	const uint thread = gl_LocalInvocationIndex;

	// Its draw: 64 threads compare 64 starts at a time, blocks first, so a batch of thousands is two dependent reads deep.
	if (thread == 0u) {
		s_block = 0u;
		s_draw = 0u;
		s_command = 0u;
	}
	barrier();
#ifdef MODE_RASTER_VISIBILITY
	const uint group_name = MeshWords(pass.batches_address).w[batch.index * 4u + 3u] + group + 1u;
#endif
	RasterBlocks blocks = RasterBlocks(batch.blocks_address);
	for (uint b = thread; b < batch.block_count; b += 64u) {
		if (blocks.data[batch.first_block + b] <= group) {
			atomicMax(s_block, b);
		}
	}
	barrier();
	const uint block = s_block;
	group -= blocks.data[batch.first_block + block];
	RasterCounts draw_counts = RasterCounts(batch.counts_address);
	const uint block_draws = (batch.first_block + block) * 64u;
	if (block * 64u + thread < batch.draw_count && draw_counts.data[block_draws + thread].groups_before <= group) {
		atomicMax(s_draw, thread);
	}
	barrier();
	const uint draw = block_draws + s_draw;
	draw_call = RasterDraws(batch.draws_address).data[draw];
	const RasterDrawCount draw_instances = draw_counts.data[draw];
	group -= draw_instances.groups_before;
	transforms = RasterVectors(draw_call.transforms_address);
	instance_states = RasterVectors(draw_call.states_address);
	assembly_parts = RasterVectors(draw_call.parts_address);

	// Drawn by clusters: the command, one per cluster that shows, that holds the group.
	const uint commands = draw_call.raster_clusters != 0u ? draw_instances.instances : 0u;
	RasterBlocks cluster_sums = RasterBlocks(pass.cluster_sums_address);
	for (uint c = thread; c < commands; c += 64u) {
		if (cluster_sums.data[draw_call.raster_cluster_sums + c] <= group) {
			atomicMax(s_command, c);
		}
	}
	barrier();

	MeshWords m = MeshWords(draw_call.meshlet_address);
	const uint pack = draw_call.raster_pack;
	uint first_instance = draw_instances.first_instance;
	// The group's first copy, its copies and their meshlet.
	uint first;
	uint copies;
	uint meshlet;
	const bool by_clusters = draw_call.raster_clusters != 0u; // The indices too: an address has no bounds, and a load may be moved up.
	if (by_clusters) {
		const uint at = by_clusters ? (draw_call.raster_clusters - 1u + s_command) * 5u : 0u;
		MeshWords cluster_commands = MeshWords(pass.cluster_commands_address);
		group -= cluster_sums.data[draw_call.raster_cluster_sums + s_command];
		first_instance = cluster_commands.w[at + 4u];
		const uint cluster = m.w[by_clusters ? draw_call.raster_cluster_table + (first_instance - draw_call.assembly_band_base) / max(draw_call.assembly_band_parts, 1u) : 0u];
		first = group / (cluster & 0xFFu);
		copies = commands > 0u && first < cluster_commands.w[at + 1u] ? 1u : 0u;
		meshlet = (cluster >> 8u) + group % (cluster & 0xFFu);
	} else if (pack > 1u) {
		first = group * pack;
		copies = first < draw_instances.instances ? min(pack, draw_instances.instances - first) : 0u;
		meshlet = draw_call.meshlet_first;
	} else {
		first = group / draw_call.meshlet_count;
		copies = first < draw_instances.instances ? 1u : 0u;
		meshlet = draw_call.meshlet_first + group % draw_call.meshlet_count;
	}
	if (copies == 0u) {
		return; // The last row's rest: the whole workgroup.
	}

	const uint record = MESH_HEADER_WORDS + meshlet * MESH_RECORD_WORDS;
	const uint vertices_at = m.w[record + 5u];
	const uint triangles_at = m.w[record + 6u];
	const uint counts = m.w[record + 7u];
	const uint vertices = counts & 0xFFu;
	const uint triangles = (counts >> 8u) & 0xFFu;

	raster_size = pass.size;
	const vec2 half_size = vec2(pass.size) * 0.5;

	if (thread < vertices * copies) {
		const uint copy = thread / vertices;
		const uint vertex = m.w[vertices_at + thread % vertices];
		mesh_fetch_vertex(mesh_read_fetch(m), vertex);
		vs_vertex_index = int(vertex);
		vs_instance_index = int(first_instance + first + copy);
		vertex_stage_main();
		vec4 clip = vs_position;
		s_clip[thread] = clip;
		// As the viewport transform, snapped to 8 sub-pixel bits rounded to nearest even as the hardware does.
		vec2 window = clip.xy / clip.w * half_size + half_size;
		s_window[thread] = all(lessThan(abs(window), vec2(RASTER_WINDOW_MAX))) ? ivec2(roundEven(window * 256.0)) : ivec2(0x7FFFFFFF);
		if (thread % vertices == 0u) {
			s_view[copy] = sc_shadow_views() ? shadow_view_interp + 1u : 0u;
			s_fade[copy] = vertex_record_fade;
		}
	}
	barrier();

	raster_depth = RasterDepth(pass.depth_address);
	const uint total = triangles * copies;
	for (uint i = thread; i < total; i += gl_WorkGroupSize.x) {
		const uint copy = i / triangles;
		const uint corners = m.w[triangles_at + i % triangles];
		const uvec3 at = uvec3(corners & 0xFFu, (corners >> 8u) & 0xFFu, (corners >> 16u) & 0xFFu) + copy * vertices;
		const uint view = s_view[copy];
		raster_fade = s_fade[copy];
#ifdef MODE_RASTER_VISIBILITY
		raster_name = (group_name << 7u) | i;
#endif
		raster_fade_origin = vec2(pass.origin);
		// The view's rectangle: whole pixels, so keeping to it is what the hardware's clip planes do.
		ivec2 rect_min = ivec2(0);
		ivec2 rect_max = pass.size;
		if (view != 0u) {
			vec4 r = shadow_views.rect[view - 1u];
			rect_min = max(ivec2(round(r.xz * half_size + half_size)), ivec2(0));
			rect_max = min(ivec2(round(r.yw * half_size + half_size)), pass.size);
			raster_fade_origin -= shadow_views.origin[view - 1u].xy;
		}

		ivec2 v[3] = ivec2[](s_window[at.x], s_window[at.y], s_window[at.z]);
		const bool placed = v[0].x != 0x7FFFFFFF && v[1].x != 0x7FFFFFFF && v[2].x != 0x7FFFFFFF && s_clip[at.x].w > 0.0 && s_clip[at.y].w > 0.0 && s_clip[at.z].w > 0.0;
		bool small = placed;
		if (placed) {
			const ivec2 lo = min(min(v[0], v[1]), v[2]);
			const ivec2 hi = max(max(v[0], v[1]), v[2]);
			// No pixel centre in its box, or none of them in the rectangle.
			const ivec2 p0 = max((lo - 128 + 255) >> 8, rect_min);
			const ivec2 p1 = min((hi - 128) >> 8, rect_max - 1);
			if (any(greaterThan(p0, p1))) {
				continue;
			}
			small = all(lessThanEqual(hi - lo, ivec2(RASTER_SMALL_SPAN * 256)));
		}
		if (!small) {
			RasterBigList big = RasterBigList(pass.big_address);
			const uint slot = atomicAdd(big.asked, 1u);
			if (slot < big.capacity) {
				big.triangles[slot].clip[0] = s_clip[at.x];
				big.triangles[slot].clip[1] = s_clip[at.y];
				big.triangles[slot].clip[2] = s_clip[at.z];
				big.triangles[slot].view = uvec4(view, raster_fade | (draw_call.raster_flags << 8u), 0u, 0u);
#ifdef MODE_RASTER_VISIBILITY
				big.triangles[slot].view.z = raster_name;
#endif
				atomicMax(big.vertex_count, (slot + 1u) * 3u);
				continue;
			}
			if (!placed) {
				continue; // Behind the eye and no room left (never in an orthographic view, where w is 1).
			}
		}

		float z[3] = float[](s_clip[at.x].z / s_clip[at.x].w, s_clip[at.y].z / s_clip[at.y].w, s_clip[at.z].z / s_clip[at.z].w);
		int64_t area = edge(i64vec2(v[0]), i64vec2(v[1]), i64vec2(v[2]));
		if (area == 0) {
			continue;
		}
		// Facing as the hardware's: front when the shoelace sum is positive in y-down framebuffer coordinates for a
		// clockwise front face.
		const bool front = (area > 0) != bool(draw_call.raster_flags & RASTER_FLAG_FRONT_COUNTER_CLOCKWISE);
		if (bool(draw_call.raster_flags & (front ? RASTER_FLAG_CULL_FRONT : RASTER_FLAG_CULL_BACK))) {
			continue;
		}
		if (area < 0) {
			ivec2 t = v[1];
			v[1] = v[2];
			v[2] = t;
			float tz = z[1];
			z[1] = z[2];
			z[2] = tz;
			area = -area;
		}
		if (small) {
			const ivec2 origin = min(min(v[0], v[1]), v[2]) >> 8;
			v[0] -= origin << 8;
			v[1] -= origin << 8;
			v[2] -= origin << 8;
			raster_triangle_32(v, z, int(area), origin, rect_min, rect_max);
		} else {
			i64vec2 w[3] = i64vec2[](i64vec2(v[0]), i64vec2(v[1]), i64vec2(v[2]));
			raster_triangle_64(w, z, area, rect_min, rect_max);
		}
	}
}
