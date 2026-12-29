#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// The TLAS records of an instanced MultiMesh's copies, written on the GPU from its record buffer (render_raytracing.cpp,
// _write_mm_tlas_records; docs/ideas/gpu-tlas-records.md), as RTXPT 1.9's TLASCull.hlsl writes its instances: one
// thread per copy, its transform the node's times its record's, its level of detail picked as the rasterizer would
// (mesh_surface_get_lod on its bounding sphere, rendering/pathtracing/mesh_lod_per_record), and a copy that
// multimesh_set_rt_offscreen_cull() leaves out written with mask 0. Records follow tet_cage_transforms.glsl's layouts
// (16 words, or Vulkan's 26-word partitioned write records) in the same appended block, after the cages', and so does
// the record table that hit shaders read each copy's MultiMesh record from (RT_GEOM_FLAG_CAGE_RECORD entries).
//
// A job with level_count 0 writes the live copies of a rested grass tile as instances of its rest variants
// (render_mode rt_vertex_rest_variants; docs/ideas/grass-rest-variants.md): one thread per entry of the tile's live list
// (rest_records_compact.glsl), each copy's variant and RT_REST_TRANSFORM from the tile's rest records (the record pass),
// its BLAS and entries from the variant table, and the record table gets the tile's slot and the copy
// (RT_GEOM_FLAG_REST_VARIANT entries read both). Dropped blades have no record at all.

layout(buffer_reference, std430, buffer_reference_align = 4) restrict readonly buffer MultiMeshRecords {
	float v[]; // Row-major 3x4 transform first, stride floats per record.
};

#define MAX_LEVELS 8

// Rest variant jobs: count the live copies, entries[0] the first word of its variant table, entries[1] the variant count,
// entries[2] the tile's slot in the rest tile table, entries[3] the live list's first word; blas[0] the address of its
// rest records (16 words a copy: RT_REST_TRANSFORM's rows, then RT_REST_VARIANT; then the live list).
struct Job {
	vec4 node[3]; // Rows of the node transform, trace space.
	vec4 sphere; // The surface's bounding sphere in mesh space: centre, radius.
	uint pad0;
	uint count;
	uint mm_first; // Float offset of its first record in the MultiMesh buffer.
	uint mm_stride; // Floats per record.
	uint level_count; // 1 without LOD.
	uint mask_word; // Mask in the top 8 bits.
	uint sbt_flags_word[2]; // Not mirrored, mirrored.
	uint entries[2 * MAX_LEVELS]; // Custom index per level, not mirrored then mirrored.
	uvec2 blas[MAX_LEVELS]; // Per level, its BLAS as a record holds it.
	float switches[MAX_LEVELS]; // Level l + 1 from switches[l] * record scale on (mesh space distance per scale).
	float cull_tan; // Offscreen cull: tangent of the angle, 0 when the copies aren't culled.
	uint pad1;
	uvec2 mm_address; // Its MultiMeshRecords.
	uint ptlas_partition; // Partitioned records: its partition (acceleration_structure_tlas_place_gpu_records()).
	uint tiny_mask_word; // Mask of a tiny copy (rendering/pathtracing/tiny_far_cull) in the top 8 bits, 0: none is.
	uint pad[2];
};

layout(set = 0, binding = 1, std430) restrict readonly buffer Jobs {
	Job jobs[];
};

layout(set = 0, binding = 2, std430) restrict writeonly buffer Records {
	uint words[]; // params.record_words per record.
}
records;

layout(set = 0, binding = 3, std430) restrict writeonly buffer RecordTable {
	uint mm_records[]; // Per record, its MultiMesh record.
}
record_table;

// Where each job of the pass is: they stand apart from the jobs, most of which stay on the GPU as they are while the ones
// before them come and go.
struct Place {
	uint first_group; // Its first workgroup in the pass's dispatch, which runs every job.
	uint record_first; // First of its records in Records.
	uint job;
};

layout(set = 0, binding = 6, std430) restrict readonly buffer Places {
	Place places[];
};

struct View {
	vec4 planes[4]; // Cull band side planes, trace space: normal, distance (outward positive).
	vec4 cull_eye; // xyz: cull band camera; w: the band's slack (RT_CULL_BAND_MOVE).
	vec4 lod_camera; // xyz: camera for levels; w: 1 to pick by distance (0: orthogonal, distance 1).
	vec4 tiny_eye; // xyz: tiny_far_cull's camera; w: radius over distance below which a copy is tiny, 0: none is.
};

layout(set = 0, binding = 4, std430) restrict readonly buffer Views {
	View view;
};

// Per rest variant: its entry not mirrored and mirrored (before row_offset), then its BLAS address as a record holds it.
layout(set = 0, binding = 5, std430) restrict readonly buffer RestVariants {
	uint words[];
}
rest_variants;

layout(buffer_reference, std430, buffer_reference_align = 4) restrict readonly buffer RestRecords {
	uint v[];
};

layout(push_constant, std430) uniform Params {
	uint job_count;
	uint key_base; // Partitioned records: instance index of record 0 of the block.
	uint record_words; // 16, or 26 for partitioned write records.
	uint row_offset; // Persistent instance rows before this frame's: added to every custom index.
	uint group_base; // Of this dispatch, when the jobs' workgroups take several.
	uint pose_word; // Where the per-record poses start in RecordTable: these copies have none.
	uint avoid_inactive; // The driver mishandles inactive instances (RD::DriverWorkarounds::avoid_inactive_primitives).
	uint record_base; // Added to every record_first: the kept jobs' places are their own.
}
params;

void main() {
	// The workgroup's job: the last one that starts at or before it (a job without copies has no workgroup).
	uint group = params.group_base + gl_WorkGroupID.x;
	uint lo = 0u;
	uint hi = params.job_count - 1u;
	while (lo < hi) {
		uint mid = (lo + hi + 1u) >> 1u;
		if (places[mid].first_group <= group) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	Place place = places[lo];
	Job job = jobs[place.job];
	uint index = (group - place.first_group) * 64u + gl_LocalInvocationID.x;
	if (index >= job.count) {
		return;
	}
	bool rest_variant = job.level_count == 0u;
	RestRecords rest = RestRecords(job.blas[0]);
	uint copy = rest_variant ? rest.v[job.entries[3] + index] : index;
	MultiMeshRecords mm = MultiMeshRecords(job.mm_address);
	uint d = job.mm_first + copy * job.mm_stride;
	mat4 record = transpose(mat4(vec4(mm.v[d], mm.v[d + 1u], mm.v[d + 2u], mm.v[d + 3u]),
			vec4(mm.v[d + 4u], mm.v[d + 5u], mm.v[d + 6u], mm.v[d + 7u]),
			vec4(mm.v[d + 8u], mm.v[d + 9u], mm.v[d + 10u], mm.v[d + 11u]), vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 node = transpose(mat4(job.node[0], job.node[1], job.node[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 world = node * record;
	uint variant = 0u;
	bool culled = false;
	bool tiny = false;
	uint level = 0u;
	if (rest_variant) {
		// A live copy (rest_records_compact.glsl): a variant of the tile's, an invertible transform.
		uint b = copy * 16u;
		variant = rest.v[b + 12u];
		mat4 shape = transpose(mat4(uintBitsToFloat(uvec4(rest.v[b], rest.v[b + 1u], rest.v[b + 2u], rest.v[b + 3u])),
				uintBitsToFloat(uvec4(rest.v[b + 4u], rest.v[b + 5u], rest.v[b + 6u], rest.v[b + 7u])),
				uintBitsToFloat(uvec4(rest.v[b + 8u], rest.v[b + 9u], rest.v[b + 10u], rest.v[b + 11u])), vec4(0.0, 0.0, 0.0, 1.0)));
		world = world * shape;
	} else {
		vec3 centre = (world * vec4(job.sphere.xyz, 1.0)).xyz;
		float scale = max(length(world[0].xyz), max(length(world[1].xyz), length(world[2].xyz)));
		float radius = job.sphere.w * scale;

		// Off screen and small: out (_add_expanded_mm_surface's test).
		if (job.cull_tan > 0.0) {
			float outside = -1e30;
			for (uint p = 0u; p < 4u; p++) {
				outside = max(outside, dot(view.planes[p].xyz, centre) - view.planes[p].w);
			}
			culled = outside > max(10.0 * radius, radius + view.cull_eye.w) && radius < job.cull_tan * distance(centre, view.cull_eye.xyz);
		}

		// Shadow and bounce rays skip a copy smaller than this (RenderRaytracing::_apply_tiny_far_cull()).
		tiny = job.tiny_mask_word != 0u && radius > 0.0 && radius < view.tiny_eye.w * distance(centre, view.tiny_eye.xyz);

		// mesh_surface_get_lod(): the coarsest level before the first one whose edge looks too long.
		if (job.level_count > 1u) {
			float dist = view.lod_camera.w > 0.0 ? max(0.0, distance(centre, view.lod_camera.xyz) - radius) : 1.0;
			while (level + 1u < job.level_count && dist >= job.switches[level] * scale) {
				level++;
			}
		}
	}

	// An unused copy of a pool: no extent, and often parked far away. An instance without a structure is inactive, so the
	// build leaves it out; with mask 0 alone it still stretched the TLAS's bounds, and its transform has no inverse.
	bool unused = mat3(world) == mat3(0.0);
	if (unused) {
		world[3] = node[3]; // Where it must stay in: a point among the others.
	}

	bool mirrored = determinant(mat3(world)) < 0.0;
	mat4 rows = transpose(world);
	uint r = params.record_base + place.record_first + index;
	uint w = r * params.record_words;
	for (uint i = 0u; i < 3u; i++) {
		records.words[w + i * 4u] = floatBitsToUint(rows[i].x);
		records.words[w + i * 4u + 1u] = floatBitsToUint(rows[i].y);
		records.words[w + i * 4u + 2u] = floatBitsToUint(rows[i].z);
		records.words[w + i * 4u + 3u] = floatBitsToUint(rows[i].w);
	}
	uint entry;
	uvec2 address;
	if (rest_variant) {
		uint t = job.entries[0] + variant * 4u;
		entry = rest_variants.words[t + (mirrored ? 1u : 0u)];
		address = uvec2(rest_variants.words[t + 2u], rest_variants.words[t + 3u]);
	} else {
		entry = job.entries[(mirrored ? MAX_LEVELS : 0u) + level];
		address = job.blas[level];
	}
	entry = (entry + params.row_offset) & 0x00FFFFFFu;
	uint sbt_flags = job.sbt_flags_word[mirrored ? 1 : 0];
	uint mask_word = culled ? 0u : (tiny ? job.tiny_mask_word : job.mask_word);
	if (unused && params.avoid_inactive == 0u) {
		address = uvec2(0u);
		mask_word = 0u;
	}
	if (params.record_words == 26u) {
		for (uint b = 12u; b < 18u; b++) {
			records.words[w + b] = 0u; // explicitAABB: unused (no explicit-box flag).
		}
		records.words[w + 18u] = entry;
		records.words[w + 19u] = mask_word >> 24u;
		records.words[w + 20u] = sbt_flags & 0x00FFFFFFu;
		records.words[w + 21u] = (sbt_flags >> 24u) & 0xFu;
		records.words[w + 22u] = params.key_base + r;
		records.words[w + 23u] = job.ptlas_partition;
		records.words[w + 24u] = address.x;
		records.words[w + 25u] = address.y;
	} else {
		records.words[w + 12u] = (mask_word & 0xFF000000u) | entry;
		records.words[w + 13u] = sbt_flags;
		records.words[w + 14u] = address.x;
		records.words[w + 15u] = address.y;
	}
	// A rested row: its tile's slot (the hit finds the copy from the slot's first record and live list).
	record_table.mm_records[r] = rest_variant ? job.entries[2] : copy;
	record_table.mm_records[params.pose_word + r] = 0u;
}
