#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

// Triangle cluster build records of streamed groups, written on the GPU straight from their resident pages
// (docs/ideas/geometry-streaming-pool.md "Step 5d"), as vk_lod_clusters' stream_update_scene.comp.glsl writes the
// build infos of the groups it loads. One workgroup per loaded group, one thread per cluster of it.
//
// The record format is the driver's: a prototype (cluster_encode_triangles() with cluster ID, counts and addresses
// 0) and where each varying field sits (RD::ClusterTriangleRecordLayout). Per cluster:
//   cluster ID     = the template cluster's first triangle, row 1 + source cluster of the surface's hit table, so a
//                    hit's gl_PrimitiveID + gl_ClusterIDNV indexes the hierarchy's triangles as instantiated CLAS do.
//   counts         = the PageCluster's triangle and vertex counts.
//   index address  = page + PageCluster.index_offset (8-bit indices local to the cluster).
//   vertex address = page + stream 0 offset + first vertex * 12 (float3 positions); for a quantized page
//                    (docs/ideas/geometry-page-quantization.md) the cluster's positions are decoded here into the
//                    positions buffer, as GeometryPageBuilder::read_quantized_positions() does on the host, and the
//                    record points there (CLAS builds take float3).
//   micromap       = the surface's micromap over its hierarchy's triangles, if any, and its indices from the cluster's
//                    first triangle (docs/ideas/cluster-opacity-micromaps.md), as its templates carry them.

layout(local_size_x = 32, local_size_y = 1, local_size_z = 1) in;

// Per job (group), four uvec4: (page address lo, hi, cluster count, first record), (table address lo, hi, byte offset
// of the group's first PageCluster in the page, byte offset of the page's position stream), (positions buffer address
// lo, hi, the job's first vertex there, 1 when the page is quantized), (opacity micromap address lo, hi, its index
// buffer's address lo, hi; 0 for none).
layout(set = 0, binding = 0, std430) restrict readonly buffer Jobs {
	uvec4 data[];
}
jobs;

layout(set = 0, binding = 1, std430) restrict writeonly buffer Records {
	uint data[];
}
records;

// Words 0..15: the prototype record (at most 64 bytes).
layout(set = 0, binding = 2, std430) restrict readonly buffer Prototype {
	uint data[];
}
prototype;

// Decoded float3 positions of quantized pages (bits of floats), read by the builds through the records' addresses.
layout(set = 0, binding = 3, std430) restrict writeonly buffer Positions {
	uint data[];
}
positions;

layout(push_constant, std430) uniform Params {
	uint job_count;
	uint record_words;
	uint cluster_id_word;
	uint counts_word;
	uint triangle_count_shift;
	uint vertex_count_shift;
	uint index_address_word;
	uint vertex_address_word;
	uint records_first_word; // Where record 0 starts in the records buffer.
	uint omm_address_word; // 0: the record format has no micromap fields.
	uint omm_index_address_word;
	uint pad0;
}
params;

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer PageWords {
	uint v[];
};

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer TableRows {
	uvec4 rows[];
};

uvec2 add_address(uvec2 p_address, uint p_bytes) {
	uint carry;
	uint lo = uaddCarry(p_address.x, p_bytes, carry);
	return uvec2(lo, p_address.y + carry);
}

// GeometryPageBuilder's quantized block: int32 min[3], widths (x | y << 5 | z << 10), offsets packed LSB first.
uint block_bits(PageWords p_block, uint p_at, uint p_bits) {
	const uint word = 4u + (p_at >> 5u);
	const uint shift = p_at & 31u;
	uint value = p_block.v[word] >> shift;
	if (shift != 0u) {
		value |= p_block.v[word + 1u] << (32u - shift);
	}
	return p_bits == 0u ? 0u : value & ((1u << p_bits) - 1u);
}

uint cluster_vertex_count(uvec2 p_page, uint p_cluster_offset) {
	return ((PageWords(add_address(p_page, p_cluster_offset)).v[2] >> 16u) & 0xFFu) + 1u;
}

void main() {
	uint job = gl_WorkGroupID.x;
	if (job >= params.job_count) {
		return;
	}
	uvec4 a = jobs.data[job * 4u];
	uvec4 b = jobs.data[job * 4u + 1u];
	uvec4 q = jobs.data[job * 4u + 2u];
	uvec4 m = jobs.data[job * 4u + 3u];
	const bool has_omm = params.omm_address_word != 0u && (m.x | m.y) != 0u;
	const bool quantized = q.w == 1u;
	uvec2 page = a.xy;
	uint cluster_count = a.z;
	uint first_record = a.w;
	uint first_cluster_offset = b.z;
	uint positions_offset = b.w;

	for (uint c = gl_LocalInvocationID.x; c < cluster_count; c += gl_WorkGroupSize.x) {
		// PageCluster (GeometryPageBuilder, 32 bytes): source cluster, index offset, first vertex u16 | vertex count
		// - 1 u8 | triangle count - 1 u8, ...
		uint cluster_offset = first_cluster_offset + c * 32u;
		PageWords pc = PageWords(add_address(page, cluster_offset));
		uint source_cluster = pc.v[0];
		uint index_offset = pc.v[1];
		uint packed = pc.v[2];
		uint first_vertex = packed & 0xFFFFu;
		uint vertex_count = ((packed >> 16u) & 0xFFu) + 1u;
		uint triangle_count = (packed >> 24u) + 1u;
		uint first_triangle = TableRows(b.xy).rows[1u + source_cluster].x;

		uint at = params.records_first_word + (first_record + c) * params.record_words;
		for (uint w = 0u; w < params.record_words; w++) {
			records.data[at + w] = prototype.data[w];
		}
		records.data[at + params.cluster_id_word] = first_triangle;
		records.data[at + params.counts_word] = prototype.data[params.counts_word] | (triangle_count << params.triangle_count_shift) | (vertex_count << params.vertex_count_shift);
		uvec2 index_address = add_address(page, index_offset);
		records.data[at + params.index_address_word] = index_address.x;
		records.data[at + params.index_address_word + 1u] = index_address.y;
		uvec2 vertex_address;
		if (quantized) {
			// This cluster's vertices follow those of the job's clusters before it (groups are small: a sum, no scan).
			uint base = q.z;
			for (uint k = 0u; k < c; k++) {
				base += cluster_vertex_count(page, first_cluster_offset + k * 32u);
			}
			PageWords header = PageWords(page);
			const uint cluster_in_page = (cluster_offset - header.v[7]) / 32u; // PageHeader.clusters_offset.
			const float step = ldexp(1.0, -int(header.v[19])); // PageHeader.position_precision.
			PageWords block = PageWords(add_address(page, PageWords(add_address(page, positions_offset)).v[cluster_in_page]));
			const uint widths = block.v[3];
			const uint bx = widths & 31u;
			const uint by = (widths >> 5u) & 31u;
			const uint bz = (widths >> 10u) & 31u;
			const ivec3 lo = ivec3(int(block.v[0]), int(block.v[1]), int(block.v[2]));
			for (uint v = 0u; v < vertex_count; v++) {
				const uint at = v * (bx + by + bz);
				const ivec3 offset = ivec3(int(block_bits(block, at, bx)), int(block_bits(block, at + bx, by)), int(block_bits(block, at + bx + by, bz)));
				const vec3 position = vec3(lo + offset) * step;
				const uint w = (base + v) * 3u;
				positions.data[w + 0u] = floatBitsToUint(position.x);
				positions.data[w + 1u] = floatBitsToUint(position.y);
				positions.data[w + 2u] = floatBitsToUint(position.z);
			}
			vertex_address = add_address(q.xy, base * 12u);
		} else {
			vertex_address = add_address(page, positions_offset + first_vertex * 12u);
		}
		records.data[at + params.vertex_address_word] = vertex_address.x;
		records.data[at + params.vertex_address_word + 1u] = vertex_address.y;
		if (has_omm) {
			const uvec2 omm_index_address = add_address(m.zw, first_triangle * 4u);
			records.data[at + params.omm_address_word] = m.x;
			records.data[at + params.omm_address_word + 1u] = m.y;
			records.data[at + params.omm_index_address_word] = omm_index_address.x;
			records.data[at + params.omm_index_address_word + 1u] = omm_index_address.y;
		}
	}
}
