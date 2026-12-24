#[compute]

#version 450

#VERSION_DEFINES

// Heavy meshes on the Mobile renderer (docs/ideas/mobile-cluster-culling.md): the clusters a view needs are gathered into
// one index buffer a frame, a range per surface and view, each drawn by a single indirect draw (Wihlidal, "Optimizing the
// Graphics Pipeline with Compute", GDC 2016). No draw count written by the GPU, no draw per cluster, and at most four
// storage buffers a pass, the least Vulkan allows.
//   MODE_CULL      a job's clusters: which are drawn, and where in the job's range their indices go
//   MODE_ALLOCATE  each job's range, or, where the buffer is full, the mesh drawn whole as it would be without all this
//   MODE_COPY      the indices of the clusters drawn, a workgroup each

#ifdef MODE_CULL
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#elif defined(MODE_ALLOCATE)
layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
#else
layout(local_size_x = 128, local_size_y = 1, local_size_z = 1) in;
#endif

#define COPY_GROUPS_X 256u

struct Visible {
	uint first; // the first of its indices in the mesh's cluster index buffer
	uint count;
	uint offset; // of its indices in the job's range
};

struct JobState {
	uint clusters; // drawn
	uint indices; // of all of them
	uint base; // where the job's range starts
	uint pad;
};

#if defined(MODE_CULL)

// ClusterCompactRD::JobRD.
struct Job {
	mat3x4 node;
	vec4 planes[6];
	vec4 eye; // the view's origin; w: how far vertex() may carry a vertex, in metres
	vec4 lod_eye; // the main camera; w: the distance multiplier
	uint cluster_count;
	uint visible_offset;
	uint plane_count;
	uint flags; // 1: clusters facing away are left out
	float lod_threshold;
	float lod_floor;
	uint pad0;
	uint pad1;
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Jobs {
	Job data[];
}
jobs;

// MeshStorage's cluster table row (CLUSTER_ROW_SIZE), as multimesh_cull.glsl reads it.
struct Cluster {
	vec4 sphere;
	vec4 cone; // axis, cutoff
	vec4 apex;
	uvec4 range; // first index, index count
	vec4 self_sphere;
	vec4 refined_sphere;
	vec4 errors; // x: the cluster's own group's, y: the finer group's it came from, -1 for original geometry
};

layout(set = 1, binding = 0, std430) restrict readonly buffer Clusters {
	Cluster data[];
}
clusters;

#endif

#if defined(MODE_CULL) || defined(MODE_ALLOCATE) || defined(MODE_COPY)

layout(set = 0, binding = 1, std430) restrict buffer State {
	uint used; // indices given out so far this frame
	uint needed; // what all jobs together would take
	uint pad0;
	uint pad1;
	JobState jobs[];
}
state;

#endif

#if defined(MODE_CULL) || defined(MODE_COPY)

layout(set = 0, binding = 2, std430) restrict buffer VisibleClusters {
	Visible data[];
}
visible_clusters;

#endif

#ifdef MODE_ALLOCATE

struct Commands {
	uint draw[5]; // the gathered clusters
	uint whole[5]; // the mesh whole, its index count from the CPU
	uint dispatch[3]; // MODE_COPY's workgroups
};

layout(set = 0, binding = 3, std430) restrict buffer JobCommands {
	Commands data[];
}
commands;

#endif

#ifdef MODE_COPY

layout(set = 0, binding = 4, std430) restrict writeonly buffer Gathered {
	uint data[];
}
gathered;

layout(set = 1, binding = 0, std430) restrict readonly buffer Source {
	uint data[];
}
source;

#endif

layout(push_constant, std430) uniform Params {
	uint job; // MODE_ALLOCATE: the first
	uint job_end;
	uint capacity;
	uint index_16; // MODE_COPY: the source holds 16-bit indices
	uint visible_offset;
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

void main() {
#if defined(MODE_CULL)
	Job j = jobs.data[params.job];
	uint ci = gl_GlobalInvocationID.x;
	if (ci >= j.cluster_count) {
		return;
	}
	Cluster c = clusters.data[ci];
	mat4 m = transpose(mat4(j.node[0], j.node[1], j.node[2], vec4(0.0, 0.0, 0.0, 1.0)));
	vec3 col_len = vec3(length(m[0].xyz), length(m[1].xyz), length(m[2].xyz));
	float scale = max(max(col_len.x, col_len.y), col_len.z);
	// The hierarchy's cut (Karis 2021), as multimesh_cull.glsl makes it: a cluster is drawn when its own group is too
	// coarse for the view and the finer group it came from is fine enough.
	if (c.errors.x < 3.0e38 || c.errors.y >= 0.0) {
		bool self_too_coarse = true;
		bool finer_fine_enough = false;
		if (j.lod_threshold > 0.0) {
			if (c.errors.x < 3.0e38) {
				float d = distance((m * vec4(c.self_sphere.xyz, 1.0)).xyz, j.lod_eye.xyz) - c.self_sphere.w * scale;
				self_too_coarse = c.errors.x * scale / max(d * j.lod_eye.w, max(j.lod_floor, 1e-6)) > j.lod_threshold;
			}
			if (c.errors.y >= 0.0) {
				float d = distance((m * vec4(c.refined_sphere.xyz, 1.0)).xyz, j.lod_eye.xyz) - c.refined_sphere.w * scale;
				finer_fine_enough = c.errors.y * scale / max(d * j.lod_eye.w, max(j.lod_floor, 1e-6)) <= j.lod_threshold;
			}
		}
		if (!self_too_coarse || (c.errors.y >= 0.0 && !finer_fine_enough)) {
			return;
		}
	}
	vec3 centre = (m * vec4(c.sphere.xyz, 1.0)).xyz;
	float radius = c.sphere.w * scale + j.eye.w;
	for (uint p = 0u; p < j.plane_count; p++) {
		if (dot(j.planes[p].xyz, centre) - j.planes[p].w > radius) {
			return;
		}
	}
	// The cone holds under an unmirrored, near uniform scale alone.
	if ((j.flags & 1u) != 0u && determinant(mat3(m)) > 0.0 && min(min(col_len.x, col_len.y), col_len.z) > scale * 0.99) {
		vec3 to_apex = (m * vec4(c.apex.xyz, 1.0)).xyz - j.eye.xyz;
		float d = length(to_apex);
		if (d > 1e-5 && dot(to_apex / d, normalize(mat3(m) * c.cone.xyz)) >= c.cone.w) {
			return;
		}
	}
	uint k = atomicAdd(state.jobs[params.job].clusters, 1u);
	uint at = atomicAdd(state.jobs[params.job].indices, c.range.y);
	visible_clusters.data[j.visible_offset + k] = Visible(c.range.x, c.range.y, at);
#elif defined(MODE_ALLOCATE)
	for (uint i = params.job; i < params.job_end; i++) {
		uint n = state.jobs[i].indices;
		state.needed += n;
		if (n == 0u) {
			continue; // Nothing of it in the view.
		}
		if (n > params.capacity - state.used) {
			commands.data[i].whole[1] = 1u;
			continue;
		}
		state.jobs[i].base = state.used;
		commands.data[i].draw[0] = n;
		commands.data[i].draw[1] = 1u;
		commands.data[i].draw[2] = state.used;
		state.used += n;
		commands.data[i].dispatch[0] = COPY_GROUPS_X;
		commands.data[i].dispatch[1] = (state.jobs[i].clusters + COPY_GROUPS_X - 1u) / COPY_GROUPS_X;
		commands.data[i].dispatch[2] = 1u;
	}
#else
	uint k = gl_WorkGroupID.y * COPY_GROUPS_X + gl_WorkGroupID.x;
	if (k >= state.jobs[params.job].clusters) {
		return;
	}
	Visible v = visible_clusters.data[params.visible_offset + k];
	uint t = gl_LocalInvocationID.x * 3u;
	if (t >= v.count) {
		return;
	}
	uint to = state.jobs[params.job].base + v.offset + t;
	for (uint i = 0u; i < 3u; i++) {
		uint from = v.first + t + i;
		gathered.data[to + i] = params.index_16 != 0u ? (source.data[from >> 1u] >> ((from & 1u) * 16u)) & 0xFFFFu : source.data[from];
	}
#endif
}
