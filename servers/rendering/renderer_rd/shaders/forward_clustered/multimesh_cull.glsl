#[compute]

#version 450

#VERSION_DEFINES

// MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2): each record's box is tested against the
// view's planes; survivors are appended to an index list the vertex stage reads its record through
// (scene_forward_clustered.glsl, INSTANCE_INDEX), and each draw of that MultiMesh in that view becomes an indirect
// draw of as many instances as survived (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015;
// Wihlidal, "Optimizing the Graphics Pipeline with Compute", GDC 2016).

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#ifdef MODE_CULL

/* SET 1: THE MULTIMESH */

layout(set = 1, binding = 0, std430) restrict readonly buffer Records {
	vec4 data[];
}
records;

#endif

/* SET 0: THIS FRAME'S JOBS */

struct Job {
	vec4 node[3]; // The drawing instance's transform, rows of a 3x4.
	vec4 aabb_position; // The mesh's box; w: margin added to each side, in world units.
	vec4 aabb_size;
	vec4 planes[6]; // xyz: outward normal, w: d (outside where dot(n, p) > d).
	uint count;
	uint stride; // vec4s per record
	uint base; // vec4 where the drawn half of the records starts
	uint format_2d;
	uint plane_count;
	uint list_offset; // first uint of this job's index list
	uint counter;
	uint pad;
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Jobs {
	Job data[];
}
jobs;

layout(set = 0, binding = 1, std430) restrict writeonly buffer Lists {
	uint data[];
}
lists;

layout(set = 0, binding = 2, std430) restrict buffer Counters {
	uint data[];
}
counters;

// Indirect draw commands, 5 uints each (index count, instance count, first index, vertex offset, first instance; a
// non-indexed draw reads the first four as vertex count, instance count, first vertex, first instance).
layout(set = 0, binding = 3, std430) restrict buffer Commands {
	uint data[];
}
commands;

// The counter each command takes its instance count from.
layout(set = 0, binding = 4, std430) restrict readonly buffer CommandCounters {
	uint data[];
}
command_counters;

layout(push_constant, std430) uniform Params {
	uint job;
	uint command_count;
	uint pad0;
	uint pad1;
}
params;

void main() {
#ifdef MODE_CULL
	Job j = jobs.data[params.job];
	uint index = gl_GlobalInvocationID.x;
	if (index >= j.count) {
		return;
	}
	uint ofs = j.base + index * j.stride;
	mat4 rec;
	if (j.format_2d != 0u) {
		rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0)));
	} else {
		rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], records.data[ofs + 2u], vec4(0.0, 0.0, 0.0, 1.0)));
	}
	mat4 node = transpose(mat4(j.node[0], j.node[1], j.node[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 m = node * rec;

	// The box in world space (Arvo 1990): centre moved, half extents through |M|.
	vec3 half_size = j.aabb_size.xyz * 0.5;
	vec3 centre = (m * vec4(j.aabb_position.xyz + half_size, 1.0)).xyz;
	mat3 am = mat3(abs(m[0].xyz), abs(m[1].xyz), abs(m[2].xyz));
	vec3 extent = am * half_size + vec3(j.aabb_position.w);

	// A record whose transform is zero (a hidden instance) or not finite is not drawn by the vertex stage either way.
	bool visible = true;
	for (uint p = 0u; p < j.plane_count; p++) {
		vec4 pl = j.planes[p];
		float r = dot(abs(pl.xyz), extent);
		if (dot(pl.xyz, centre) - pl.w > r) {
			visible = false;
			break;
		}
	}
	if (visible) {
		uint slot = atomicAdd(counters.data[j.counter], 1u);
		lists.data[j.list_offset + slot] = index;
	}
#else
	// job: the first command of this dispatch; command_count: one past its last.
	uint c = params.job + gl_GlobalInvocationID.x;
	if (c >= params.command_count) {
		return;
	}
	commands.data[c * 5u + 1u] = counters.data[command_counters.data[c]];
#endif
}
