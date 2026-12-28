#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// The poses of plants traced at rest or by a tet cage, and what follows them (render_raytracing.cpp, _write_plant_poses();
// docs/ideas/resting-parts-sway.md). A MultiMesh whose cage corners are captured has four more points captured with
// them, run through the plant's own vertex(): their affine is the pose of the whole plant, T = O * A * M^-1, with M^-1 the
// rest frame's inverse, A the captured frame and O capture space to trace space. Three passes:
// - MODE_POSES: every record's pose, beside last frame's, and what its vertex() kept for the hits (RT_KEEP_0 to 2).
// - MODE_RECORDS: the TLAS records of the plants' mesh parts (RenderingServer.mesh_set_parts()), which hold no vertices
//   of their own to capture: the entry's words from the CPU, its plant's pose as the transform.
// - MODE_MOTION: how each plant moved since last frame, a trace space matrix, at the end of the motion transforms:
//   pose p's is entry length - 1 - 2p. Hits on the parts and on the cages' tets take their motion from it. The entry before
//   it holds what the plant kept.

layout(set = 0, binding = 0, std430) restrict readonly buffer Arena {
	float v[]; // Captured points, float3 each, packed.
}
arena;

struct Group {
	vec4 o[3]; // Rows of O.
	vec4 rest_inverse[3]; // Rows of M^-1.
	uint point_word; // First float of record 0's pose points in the arena.
	uint point_stride; // Floats between two records' points.
	uint first_pose;
	uint first; // Its records' first place in the dispatch.
	uint count;
	uint has_history; // Last frame's poses are its own.
	uint keep_word; // First word of record 0's RT_KEEP_0 in the arena, 12 words a record; UINT_MAX: none.
	uint pad;
};

layout(set = 0, binding = 1, std430) restrict readonly buffer Groups {
	Group groups[];
};

struct Entry {
	uint pose;
	uint id;
	uint mask_word; // Mask in the top 8 bits.
	uint sbt_flags_word;
	uvec2 blas;
	uint pad[2];
};

layout(set = 0, binding = 2, std430) restrict readonly buffer Entries {
	Entry entries[];
};

layout(set = 0, binding = 3, std430) restrict buffer Poses {
	vec4 pose_rows[]; // Two frames of three rows a pose, then from params.kept_row on this frame's kept values, as many.
};

layout(set = 0, binding = 4, std430) restrict writeonly buffer Records {
	uint words[]; // params.record_words per record.
}
records;

layout(set = 0, binding = 5, std430) restrict writeonly buffer Motion {
	vec4 motion_rows[]; // InstanceMotionData.
};

#define MODE_POSES 0u
#define MODE_RECORDS 1u
#define MODE_MOTION 2u

layout(push_constant, std430) uniform Params {
	uint mode;
	uint count;
	uint group_count;
	uint now; // Row of this frame's poses, and of last frame's.
	uint before;
	uint record_first; // The first entry's record in the cage block.
	uint record_words; // 16, or 26 for partitioned write records.
	uint key_base; // Partitioned records: instance index of record 0 of the block.
	uint motion_count; // Entries of the motion transforms.
	uint kept_row;
	uint pad[2];
	vec4 origin_moved; // What takes last frame's trace space to this frame's.
}
params;

mat4 rows_to_mat4(vec4 p_r0, vec4 p_r1, vec4 p_r2) {
	return transpose(mat4(p_r0, p_r1, p_r2, vec4(0.0, 0.0, 0.0, 1.0)));
}

vec3 point(uint p_word, uint p_index) {
	uint w = p_word + p_index * 3u;
	return vec3(arena.v[w], arena.v[w + 1u], arena.v[w + 2u]);
}

uint find_group(uint p_index) {
	uint lo = 0u;
	uint hi = params.group_count - 1u;
	while (lo < hi) {
		uint mid = (lo + hi + 1u) >> 1u;
		if (groups[mid].first <= p_index) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	return lo;
}

void write_pose(uint p_index) {
	Group g = groups[find_group(p_index)];
	uint r = p_index - g.first;
	uint w = g.point_word + r * g.point_stride;
	vec3 p0 = point(w, 0u);
	mat4 a = mat4(vec4(point(w, 1u) - p0, 0.0), vec4(point(w, 2u) - p0, 0.0), vec4(point(w, 3u) - p0, 0.0), vec4(p0, 1.0));
	mat4 t = transpose(rows_to_mat4(g.o[0], g.o[1], g.o[2]) * a * rows_to_mat4(g.rest_inverse[0], g.rest_inverse[1], g.rest_inverse[2]));
	uint row = params.now + (g.first_pose + r) * 3u;
	for (uint k = 0u; k < 3u; k++) {
		pose_rows[row + k] = t[k];
	}
	uint kept = params.kept_row + (g.first_pose + r) * 3u;
	uint from = g.keep_word + r * 12u;
	for (uint k = 0u; k < 3u; k++) {
		uint at = from + k * 4u;
		pose_rows[kept + k] = g.keep_word != 0xFFFFFFFFu ? vec4(arena.v[at], arena.v[at + 1u], arena.v[at + 2u], arena.v[at + 3u]) : vec4(0.0);
	}
}

// False for a hidden plant, whose points fall together, and one with a point that is no number.
bool has_basis(mat3 p_basis) {
	float volume = abs(determinant(p_basis));
	return volume > 1e-18 && volume < 1e18;
}

void write_record(uint p_index) {
	Entry entry = entries[p_index];
	uint row = params.now + entry.pose * 3u;
	uint record = params.record_first + p_index;
	uint w = record * params.record_words;
	// A record's matrix must have an inverse: a plant without one is drawn too small to see, where it stood. (Leaving it out
	// with a mask or a BLAS address of 0 crashes lavapipe.)
	bool shown = has_basis(mat3(pose_rows[row].xyz, pose_rows[row + 1u].xyz, pose_rows[row + 2u].xyz));
	for (uint k = 0u; k < 3u; k++) {
		vec4 pose = pose_rows[row + k];
		if (!shown) {
			pose = vec4(vec3(equal(uvec3(0u, 1u, 2u), uvec3(k))) * 1e-5, abs(pose.w) < 1e9 ? pose.w : 0.0);
		}
		uvec4 bits = floatBitsToUint(pose);
		records.words[w + k * 4u] = bits.x;
		records.words[w + k * 4u + 1u] = bits.y;
		records.words[w + k * 4u + 2u] = bits.z;
		records.words[w + k * 4u + 3u] = bits.w;
	}
	uint id = entry.id & 0x00FFFFFFu;
	if (params.record_words == 26u) {
		// Vulkan's partitioned write record, in the global partition (tet_cage_transforms.glsl).
		for (uint b = 12u; b < 18u; b++) {
			records.words[w + b] = 0u;
		}
		records.words[w + 18u] = id;
		records.words[w + 19u] = entry.mask_word >> 24u;
		records.words[w + 20u] = entry.sbt_flags_word & 0x00FFFFFFu;
		records.words[w + 21u] = (entry.sbt_flags_word >> 24u) & 0xFu;
		records.words[w + 22u] = params.key_base + record;
		records.words[w + 23u] = 0xFFFFFFFFu;
		records.words[w + 24u] = entry.blas.x;
		records.words[w + 25u] = entry.blas.y;
	} else {
		records.words[w + 12u] = (entry.mask_word & 0xFF000000u) | id;
		records.words[w + 13u] = entry.sbt_flags_word;
		records.words[w + 14u] = entry.blas.x;
		records.words[w + 15u] = entry.blas.y;
	}
}

void write_motion(uint p_index) {
	Group g = groups[find_group(p_index)];
	uint pose = g.first_pose + p_index - g.first;
	uint now = params.now + pose * 3u;
	uint before = params.before + pose * 3u;
	vec4 n[3] = vec4[3](pose_rows[now], pose_rows[now + 1u], pose_rows[now + 2u]);
	vec4 b[3] = vec4[3](pose_rows[before], pose_rows[before + 1u], pose_rows[before + 2u]);
	for (uint k = 0u; k < 3u; k++) {
		b[k].w += params.origin_moved[k];
	}
	mat3 now_basis = transpose(mat3(n[0].xyz, n[1].xyz, n[2].xyz));
	// A plant that stands still, one without a pose last frame and a hidden one (no basis) moved by nothing, exactly.
	bool still = n[0] == b[0] && n[1] == b[1] && n[2] == b[2];
	mat4 d = mat4(1.0);
	if (g.has_history != 0u && !still && has_basis(now_basis)) {
		mat3 basis = transpose(mat3(b[0].xyz, b[1].xyz, b[2].xyz)) * inverse(now_basis);
		vec3 now_at = vec3(n[0].w, n[1].w, n[2].w);
		vec3 before_at = vec3(b[0].w, b[1].w, b[2].w);
		d = mat4(vec4(basis[0], 0.0), vec4(basis[1], 0.0), vec4(basis[2], 0.0), vec4(before_at - basis * now_at, 1.0));
	}
	mat4 rows = transpose(d);
	uint row = (params.motion_count - 1u - 2u * pose) * 3u;
	for (uint k = 0u; k < 3u; k++) {
		motion_rows[row + k] = rows[k];
		motion_rows[row - 3u + k] = pose_rows[params.kept_row + pose * 3u + k];
	}
}

void main() {
	uint i = (gl_WorkGroupID.x + gl_WorkGroupID.y * gl_NumWorkGroups.x) * 64u + gl_LocalInvocationID.x;
	if (i >= params.count) {
		return;
	}
	if (params.mode == MODE_POSES) {
		write_pose(i);
	} else if (params.mode == MODE_RECORDS) {
		write_record(i);
	} else {
		write_motion(i);
	}
}
