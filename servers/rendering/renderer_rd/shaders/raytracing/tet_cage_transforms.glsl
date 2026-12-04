#[compute]

#version 450

#VERSION_DEFINES

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// The TLAS transform of every tet of an animated tetrahedral cage (render_raytracing.cpp, _write_cage_transforms;
// docs/ideas/tetrahedral-cages.md): T = O * A * G * M^-1, with M^-1 the rest tet's inverse, A the captured tet
// [c1 - c0, c2 - c0, c3 - c0 | c0], G the tet grown about its centre so rays can't slip between neighbours, and O
// capture space to trace space. One workgroup per job: a cage of one drawn instance.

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
	uint patch_first; // First of its transforms in Patch.
};

layout(set = 0, binding = 3, std430) restrict readonly buffer Jobs {
	Job jobs[];
};

layout(set = 0, binding = 4, std430) restrict writeonly buffer Patch {
	vec4 rows[]; // Per tet instance, three rows of T.
}
patch_out;

layout(push_constant, std430) uniform Params {
	uint job_count;
	float growth;
	uint pad0;
	uint pad1;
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
		uint out_row = (job.patch_first + t) * 3u;
		patch_out.rows[out_row] = t_rows[0];
		patch_out.rows[out_row + 1u] = t_rows[1];
		patch_out.rows[out_row + 2u] = t_rows[2];
	}
}
