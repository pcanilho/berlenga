// The camera's compute rasterizer (scene_compute_raster.glsl, MODE_RASTER_VISIBILITY): from a pixel's low 32 bits, the
// workgroup's number in the pass + 1 (25 bits) and the triangle in it (7), to the visibility IDs the hardware prepass
// writes for the same triangle (scene_forward_clustered_vertex_inc.glsl, visibility_key). The number is looked up in the
// sums the dispatches were made from (software_raster.glsl): batch, block, draw, and for a draw by clusters its command.

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

struct RasterBatch {
	uint first_block;
	uint draws;
	uint groups;
	uint groups_before;
};

layout(set = 0, binding = 2, std430) restrict readonly buffer RasterBatches {
	RasterBatch data[];
}
raster_batches;

layout(set = 0, binding = 3, std430) restrict readonly buffer RasterBlocks {
	uint data[];
}
raster_blocks;

struct RasterDrawCount {
	uint instances;
	uint first_instance;
	uint groups_before;
};

layout(set = 0, binding = 4, std430) restrict readonly buffer RasterCounts {
	RasterDrawCount data[];
}
raster_counts;

// DrawCall with USE_COMPUTE_RASTER (scene_forward_clustered_inc.glsl).
struct RasterCall {
	uint element;
	uint resolve; // uv_offset: bits 0-4 the triangle's bits in the ID, 5-7 the LOD band
	uint motion_vectors_current_offset;
	uint motion_vectors_previous_offset;
	uint assembly;
	uint band_base;
	uint band_parts;
	uint flags;
	uvec2 meshlet_address;
	uint meshlet_first;
	uint meshlet_count;
	uvec2 transforms_address;
	uvec2 states_address;
	uvec2 parts_address;
	uint pack;
	uint cull_list;
	uint clusters;
	uint cluster_sums;
	uint cluster_table;
	uint pad;
};

layout(set = 0, binding = 5, std430) restrict readonly buffer RasterCalls {
	RasterCall data[];
}
raster_calls;

layout(set = 0, binding = 6, std430) restrict readonly buffer RasterClusterSums {
	uint data[];
}
raster_cluster_sums;

layout(set = 0, binding = 7, std430) restrict readonly buffer ClusterCommands {
	uint data[];
}
cluster_commands;

layout(set = 0, binding = 8, std430) restrict readonly buffer CullLists {
	uint data[];
}
cull_lists;

// A surface's meshlet buffer (mesh_storage_meshlets.cpp).
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer RasterMesh {
	uint w[];
};

#define RASTER_MESH_HEADER_WORDS 16u
#define RASTER_MESH_RECORD_WORDS 8u
#define RASTER_MESH_PLACES 15u

bool raster_thin_caster = false; // Whether raster_visibility_id()'s draw is of render_mode thin_shadow_caster.
#define RASTER_FLAG_THIN_CASTER 8u

uvec2 raster_visibility_id(uint p_name, uint p_batches) {
	uint group = (p_name >> 7u) - 1u;
	uint triangle = p_name & 127u;

	// Each search keeps the last entry whose sum is not past the group.
	uint low = 0u;
	uint high = p_batches;
	while (high - low > 1u) {
		const uint middle = (low + high) >> 1u;
		if (raster_batches.data[middle].groups_before <= group) {
			low = middle;
		} else {
			high = middle;
		}
	}
	const RasterBatch batch = raster_batches.data[low];
	group -= batch.groups_before;
	low = 0u;
	high = (batch.draws + 63u) / 64u;
	while (high - low > 1u) {
		const uint middle = (low + high) >> 1u;
		if (raster_blocks.data[batch.first_block + middle] <= group) {
			low = middle;
		} else {
			high = middle;
		}
	}
	const uint block_draws = (batch.first_block + low) * 64u;
	group -= raster_blocks.data[batch.first_block + low];
	high = min(batch.draws - low * 64u, 64u);
	low = 0u;
	while (high - low > 1u) {
		const uint middle = (low + high) >> 1u;
		if (raster_counts.data[block_draws + middle].groups_before <= group) {
			low = middle;
		} else {
			high = middle;
		}
	}
	const RasterCall call = raster_calls.data[block_draws + low];
	raster_thin_caster = (call.flags & RASTER_FLAG_THIN_CASTER) != 0u;
	const RasterDrawCount count = raster_counts.data[block_draws + low];
	group -= count.groups_before;

	// The copy and its meshlet, as scene_compute_raster.glsl's main().
	RasterMesh m = RasterMesh(call.meshlet_address);
	uint raw_instance;
	uint meshlet;
	if (call.clusters != 0u) {
		low = 0u;
		high = count.instances;
		while (high - low > 1u) {
			const uint middle = (low + high) >> 1u;
			if (raster_cluster_sums.data[call.cluster_sums + middle] <= group) {
				low = middle;
			} else {
				high = middle;
			}
		}
		group -= raster_cluster_sums.data[call.cluster_sums + low];
		raw_instance = cluster_commands.data[(call.clusters - 1u + low) * 5u + 4u];
		const uint cluster = m.w[call.clusters != 0u ? call.cluster_table + (raw_instance - call.band_base) / max(call.band_parts, 1u) : 0u];
		raw_instance += group / (cluster & 0xFFu);
		meshlet = (cluster >> 8u) + group % (cluster & 0xFFu);
	} else if (call.pack > 1u) {
		meshlet = call.meshlet_first;
		const uint triangles = m.w[RASTER_MESH_HEADER_WORDS + meshlet * RASTER_MESH_RECORD_WORDS + 7u] >> 8u & 0xFFu;
		raw_instance = count.first_instance + group * call.pack + triangle / triangles;
		triangle %= triangles;
	} else {
		raw_instance = count.first_instance + group / call.meshlet_count;
		meshlet = call.meshlet_first + group % call.meshlet_count;
	}

	const uint triangle_at = m.w[RASTER_MESH_HEADER_WORDS + meshlet * RASTER_MESH_RECORD_WORDS + 6u] + triangle;
	const uint primitive = call.clusters != 0u ? m.w[triangle_at] >> 24u : m.w[triangle_at + m.w[RASTER_MESH_PLACES]];

	// The record and its part or cluster, as the vertex stage finds and names them.
	const uint parts = call.assembly & 0xFFFFFFu;
	const uint kept = max(call.band_parts, 1u);
	if (parts != 0u && (raw_instance & 0x80000000u) != 0u) {
		raw_instance = cull_lists.data[raw_instance & 0x7FFFFFFFu];
	}
	const uint rel = raw_instance - call.band_base * parts;
	const uint slot = parts != 0u ? call.band_base + rel / kept : raw_instance;
	uint named = cull_lists.data[call.cull_list - 1u + slot] & 0xFFFFFFu;
	if (parts != 0u) {
		named = named * kept + rel % kept;
	} else {
		named += ((slot - call.band_base) / kept) * kept;
	}
	const uint key = 0xC0000000u | (((named << 3u) | ((call.resolve >> 5u) & 7u)) << ((call.resolve & 31u) - 8u));
	return uvec2((call.element + 1u) | ((primitive & 0xFFu) << 24u), key | (primitive >> 8u));
}
