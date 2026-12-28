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
// partition (acceleration_structure_tlas_place_gpu_records()) and the BLAS address. One workgroup per job: a cage of
// one drawn instance, at the level the CPU picked (docs/ideas/cage-lod.md) from the
// errors this pass writes: per coarser level, how far its motion strays from L0's at L0's corners.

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
	uint level_first; // First of its cage's levels in Levels.
	uint level_count;
	uint record_first; // First of its records in Records.
	uint entry_base; // Custom index of its cage's first tet (of L0).
	uint mask_word; // Mask in the top 8 bits.
	uint sbt_flags_word;
	uint mm_record;
	uint record_count; // Its level's tet count.
	uint fine_corners; // L0's corners come first.
	uint level; // Picked on the CPU from earlier frames' errors.
	uint ptlas_partition; // Partitioned records: its partition (acceleration_structure_tlas_place_gpu_records()).
	uint mm_source; // Its MultiMesh's slot in the record sources, for entries shared across MultiMeshes.
	uint cpu_only;
	uint pose; // Its plant's pose (plant_poses.glsl) plus one, 0 without: its tets' motion.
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
	uint mm_records[]; // Per record, its job's MultiMesh record; from params.sources_word on, per record its job's mm_source; from params.pose_word on, its pose.
}
record_table;

// Cage levels (docs/ideas/cage-lod.md): L0, coarser grids, the rigid level last.
layout(set = 0, binding = 7, std430) restrict readonly buffer Levels {
	uvec4 levels[]; // First tet in Tets, tet count, first tet within the cage (entry offset), first interpolation.
};

layout(set = 0, binding = 8, std430) restrict readonly buffer Interpolations {
	uvec4 interp[]; // Per level from 1 on and L0 corner, two: four corners (x UINT_MAX: none), four weights' bits.
};

layout(set = 0, binding = 9, std430) restrict writeonly buffer Errors {
	vec4 errors[]; // Per job: each coarser level's error (-1: none), then the distance of its nearest corner.
};

// The jobs kept between frames (render_raytracing.cpp, _persistent_send_kept_cages()): what a run of them shares this
// frame. A kept job's corner_word and pose are its drawn instance, its record_first counts from its group's, and mm_source
// is its group.
struct Group {
	uint corner_word;
	uint corner_stride; // Floats a copy.
	uint level_first;
	uint record_first;
	uint mm_source;
	uint pose; // Its first plant's pose plus one, 0 without.
	uint live; // 0: its jobs write nothing this frame.
	uint pad;
};

layout(set = 0, binding = 10, std430) restrict readonly buffer Groups {
	Group groups[];
};

layout(push_constant, std430) uniform Params {
	uint job_count;
	float growth;
	int lod_mode; // -2: errors are measured for the CPU's next pick.
	float lod_tolerance; // Allowed error per metre of distance.
	vec3 camera; // Trace space.
	uint row_offset; // Persistent instance rows before this frame's: added to every custom index.
	uint key_base; // Partitioned records: instance index of record 0.
	uint record_words; // 16, or 26 for partitioned write records.
	uint sources_word; // Where the per-record sources start in RecordTable.
	uint pose_word; // Where the per-record poses start in RecordTable.
	uint kept; // 1: the jobs are kept ones, each with its group.
	uint first_error; // Of these jobs, in Errors.
	uint avoid_inactive; // The driver mishandles inactive instances (RD::DriverWorkarounds::avoid_inactive_primitives).
	uint pad1;
}
params;

shared uint s_error[4]; // Float bits (positive), per level from 1 on.
shared uint s_distance; // Float bits: the nearest corner's distance to the camera.

vec3 corner(uint p_word, uint p_index) {
	uint w = p_word + p_index * 3u;
	return vec3(arena.v[w], arena.v[w + 1u], arena.v[w + 2u]);
}

mat4 rows_to_mat4(vec4 p_r0, vec4 p_r1, vec4 p_r2) {
	return transpose(mat4(p_r0, p_r1, p_r2, vec4(0.0, 0.0, 0.0, 1.0)));
}

void main() {
	// Every invocation reaches every barrier: no return before them.
	uint j = gl_WorkGroupID.x + gl_WorkGroupID.y * gl_NumWorkGroups.x;
	bool valid = j < params.job_count;
	Job job = jobs[min(j, params.job_count - 1u)];
	bool in_range = valid;
	uint row_offset = params.row_offset;
	if (params.kept != 0u) {
		row_offset = 0u; // Their entries are persistent rows.
		Group group = groups[job.mm_source == 0xFFFFFFFFu ? 0u : job.mm_source];
		valid = valid && job.mm_source != 0xFFFFFFFFu && group.live != 0u;
		job.corner_word = group.corner_word + job.corner_word * group.corner_stride;
		job.level_first = group.level_first;
		job.record_first += group.record_first;
		job.mm_source = group.mm_source;
		job.pose = group.pose == 0u ? 0u : group.pose + job.pose;
	}
	mat4 o = rows_to_mat4(job.o[0], job.o[1], job.o[2]);
	uint lid = gl_LocalInvocationID.x;

	// Each coarser level's error: how far its motion strays from L0's at L0's corners, in trace space.
	bool measure = valid && params.lod_mode == -2;
	uint coarse = min(max(job.level_count, 1u) - 1u, 3u);
	if (lid < 4u) {
		s_error[lid] = 0u;
	}
	if (lid == 0u) {
		s_distance = floatBitsToUint(1e30);
	}
	barrier();
	if (measure) {
		for (uint c = lid; c < job.fine_corners; c += 64u) {
			vec3 p = corner(job.corner_word, c);
			atomicMin(s_distance, floatBitsToUint(distance((o * vec4(p, 1.0)).xyz, params.camera)));
			for (uint k = 0u; k < coarse; k++) {
				uint at = levels[job.level_first + 1u + k].w + c;
				uvec4 idx = interp[at * 2u];
				if (idx.x != 0xFFFFFFFFu) {
					vec4 w = uintBitsToFloat(interp[at * 2u + 1u]);
					vec3 q = w.x * corner(job.corner_word, idx.x) + w.y * corner(job.corner_word, idx.y) + w.z * corner(job.corner_word, idx.z) + w.w * corner(job.corner_word, idx.w);
					atomicMax(s_error[k], floatBitsToUint(length(mat3(o) * (p - q))));
				}
			}
		}
	}
	barrier();
	if (measure && lid == 0u) {
		vec4 e = vec4(-1.0, -1.0, -1.0, uintBitsToFloat(s_distance));
		for (uint k = 0u; k < coarse; k++) {
			e[k] = uintBitsToFloat(s_error[k]);
		}
		errors[params.first_error + j] = e;
	}
	if (in_range && !valid && lid == 0u) {
		errors[params.first_error + j] = vec4(-1.0); // Not measured.
	}
	if (!valid) {
		return;
	}
	uvec4 lv = levels[job.level_first + min(job.level, job.level_count - 1u)];

	// Growth in the tet's unit frame, about its centroid (1/4, 1/4, 1/4): affine maps keep centroids.
	float s = 1.0 + params.growth;
	mat4 g = mat4(vec4(s, 0.0, 0.0, 0.0), vec4(0.0, s, 0.0, 0.0), vec4(0.0, 0.0, s, 0.0), vec4(vec3(0.25 * (1.0 - s)), 1.0));
	for (uint t = lid; t < job.record_count; t += 64u) {
		uint tet = lv.x + t;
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
		uint entry = (job.entry_base + lv.z + t + row_offset) & 0x00FFFFFFu;
		// A copy the capture collapsed to a point (dead_position) has tets without extent: inactive, left out of the build.
		uvec2 address = params.avoid_inactive == 0u && mat3(a) == mat3(0.0) ? uvec2(0u) : blas.addresses[tet];
		if (params.record_words == 26u) {
			for (uint b = 12u; b < 18u; b++) {
				records.words[w + b] = 0u; // explicitAABB: unused (no explicit-box flag).
			}
			records.words[w + 18u] = entry;
			records.words[w + 19u] = job.mask_word >> 24u;
			records.words[w + 20u] = job.sbt_flags_word & 0x00FFFFFFu;
			records.words[w + 21u] = (job.sbt_flags_word >> 24u) & 0xFu;
			records.words[w + 22u] = params.key_base + record;
			records.words[w + 23u] = job.ptlas_partition;
			records.words[w + 24u] = address.x;
			records.words[w + 25u] = address.y;
		} else {
			records.words[w + 12u] = (job.mask_word & 0xFF000000u) | entry;
			records.words[w + 13u] = job.sbt_flags_word;
			records.words[w + 14u] = address.x;
			records.words[w + 15u] = address.y;
		}
		record_table.mm_records[record] = job.mm_record;
		record_table.mm_records[params.sources_word + record] = job.mm_source;
		record_table.mm_records[params.pose_word + record] = job.pose;
	}
}
