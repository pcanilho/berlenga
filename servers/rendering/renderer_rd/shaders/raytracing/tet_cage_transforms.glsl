#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// The TLAS records of the tets of animated tetrahedral cages (render_raytracing.cpp, _write_cage_transforms;
// docs/ideas/tetrahedral-cages.md). Each tet's transform is T = O * A * G * M^-1, with M^-1 the rest tet's inverse, A
// the captured tet [c1 - c0, c2 - c0, c3 - c0 | c0], G the tet grown about its centre so rays can't slip between
// neighbours, and O capture space to trace space. Records are written in the layout Vulkan and D3D12 share (16 words):
// the 3x4 row-major transform, custom index (24 bits) and mask, hit group offset (24 bits) and flags, the BLAS address.
// With partitioned TLASes, as Vulkan's partitioned write records (26 words, VK_NV_partitioned_acceleration_structure):
// the transform, an unused explicit box, id, mask, hit group offset, flags, instance index (params.key_base + record),
// partition (global) and the BLAS address. One workgroup per job: a cage of one drawn instance.

layout(set = 0, binding = 0, std430) restrict readonly buffer Arena {
	float v[]; // Captured corners, float3 per point, packed.
}
arena;

layout(set = 0, binding = 1, std430) restrict readonly buffer Tets {
	uvec4 corners[]; // Per tet of every cage, its corners (indices into its cage's corners).
}
tets;

layout(set = 0, binding = 2, std430) restrict readonly buffer RestInverse {
	vec4 rows[]; // Per tet, three rows of M^-1.
}
rest;

struct Job {
	vec4 o[3]; // Rows of O.
	uint corner_word; // First float of the job's corners in the arena.
	uint tet_first; // First tet of its cage in Tets.
	uint tet_count;
	uint record_first; // First of its records in Records.
	uint entry_base; // Custom index of its first tet.
	uint mask_word; // Mask in the top 8 bits.
	uint sbt_flags_word;
	uint mm_record;
};

layout(set = 0, binding = 3, std430) restrict readonly buffer Jobs {
	Job jobs[];
};

layout(set = 0, binding = 4, std430) restrict writeonly buffer Records {
	uint words[]; // params.record_words per record.
}
records;

layout(set = 0, binding = 5, std430) restrict readonly buffer BlasAddresses {
	uvec2 addresses[]; // Per tet, its BLAS as a record holds it.
}
blas;

layout(set = 0, binding = 6, std430) restrict writeonly buffer RecordTable {
	uint mm_records[]; // Per record, its job's MultiMesh record.
}
record_table;

layout(push_constant, std430) uniform Params {
	uint job_count;
	float growth;
	uint key_base; // Partitioned records: instance index of record 0.
	uint record_words; // 16, or 26 for partitioned write records.
}
params;

vec3 corner(uint p_word, uint p_index) {
	uint w = p_word + p_index * 3u;
	return vec3(arena.v[w], arena.v[w + 1u], arena.v[w + 2u]);
}

mat4 rows_to_mat4(vec4 p_r0, vec4 p_r1, vec4 p_r2) {
	return transpose(mat4(p_r0, p_r1, p_r2, vec4(0.0, 0.0, 0.0, 1.0)));
}

void main() {
	uint j = gl_WorkGroupID.x + gl_WorkGroupID.y * gl_NumWorkGroups.x;
	if (j >= params.job_count) {
		return;
	}
	Job job = jobs[j];
	mat4 o = rows_to_mat4(job.o[0], job.o[1], job.o[2]);
	// Growth in the tet's unit frame, about its centroid (1/4, 1/4, 1/4): affine maps keep centroids.
	float s = 1.0 + params.growth;
	mat4 g = mat4(vec4(s, 0.0, 0.0, 0.0), vec4(0.0, s, 0.0, 0.0), vec4(0.0, 0.0, s, 0.0), vec4(vec3(0.25 * (1.0 - s)), 1.0));
	for (uint t = gl_LocalInvocationID.x; t < job.tet_count; t += 64u) {
		uint tet = job.tet_first + t;
		uvec4 c = tets.corners[tet];
		vec3 p0 = corner(job.corner_word, c.x);
		mat4 a = mat4(vec4(corner(job.corner_word, c.y) - p0, 0.0), vec4(corner(job.corner_word, c.z) - p0, 0.0), vec4(corner(job.corner_word, c.w) - p0, 0.0), vec4(p0, 1.0));
		mat4 m_inv = rows_to_mat4(rest.rows[tet * 3u], rest.rows[tet * 3u + 1u], rest.rows[tet * 3u + 2u]);
		mat4 t_rows = transpose(o * a * g * m_inv);
		uint record = job.record_first + t;
		uint w = record * params.record_words;
		for (uint r = 0u; r < 3u; r++) {
			records.words[w + r * 4u] = floatBitsToUint(t_rows[r].x);
			records.words[w + r * 4u + 1u] = floatBitsToUint(t_rows[r].y);
			records.words[w + r * 4u + 2u] = floatBitsToUint(t_rows[r].z);
			records.words[w + r * 4u + 3u] = floatBitsToUint(t_rows[r].w);
		}
		uvec2 address = blas.addresses[tet];
		if (params.record_words == 26u) {
			for (uint b = 12u; b < 18u; b++) {
				records.words[w + b] = 0u; // explicitAABB: unused (no explicit-box flag).
			}
			records.words[w + 18u] = (job.entry_base + t) & 0x00FFFFFFu;
			records.words[w + 19u] = job.mask_word >> 24u;
			records.words[w + 20u] = job.sbt_flags_word & 0x00FFFFFFu;
			records.words[w + 21u] = (job.sbt_flags_word >> 24u) & 0xFu;
			records.words[w + 22u] = params.key_base + record;
			records.words[w + 23u] = 0xFFFFFFFFu; // VK_PARTITIONED_ACCELERATION_STRUCTURE_PARTITION_INDEX_GLOBAL_NV
			records.words[w + 24u] = address.x;
			records.words[w + 25u] = address.y;
		} else {
			records.words[w + 12u] = (job.mask_word & 0xFF000000u) | ((job.entry_base + t) & 0x00FFFFFFu);
			records.words[w + 13u] = job.sbt_flags_word;
			records.words[w + 14u] = address.x;
			records.words[w + 15u] = address.y;
		}
		record_table.mm_records[record] = job.mm_record;
	}
}
