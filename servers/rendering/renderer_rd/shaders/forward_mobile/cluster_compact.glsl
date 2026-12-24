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
	uint cluster;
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

#endif

#if defined(MODE_CULL) || defined(MODE_COPY)

// The mesh's clusters: cluster_pack.h has the layout.
layout(set = 1, binding = 0, std430) restrict readonly buffer Pack {
	uint data[];
}
pack;

#define PACK_ROW(m_cluster) (4u + (m_cluster) * 10u)
#define PACK_NO_GROUP 0xFFFFFFFFu
#define PACK_CORNERS(m_counts) (((m_counts) & 0x7Fu) * 3u + 3u)

vec4 pack_vec4(uint p_at) {
	return uintBitsToFloat(uvec4(pack.data[p_at], pack.data[p_at + 1u], pack.data[p_at + 2u], pack.data[p_at + 3u]));
}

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

// The p_index-th value of p_bits bits from word p_at on.
uint pack_bits(uint p_at, uint p_index, uint p_bits) {
	if (p_bits == 0u) {
		return 0u;
	}
	uint bit = p_index * p_bits;
	uint word = p_at + (bit >> 5u);
	uint shift = bit & 31u;
	uint value = pack.data[word] >> shift;
	if (shift + p_bits > 32u) {
		value |= pack.data[word + 1u] << (32u - shift);
	}
	return p_bits == 32u ? value : value & ((1u << p_bits) - 1u);
}

// How many bits are set before the p_index-th from word p_flags on, with the count before each word in 8 bits at p_before.
uint pack_rank(uint p_flags, uint p_before, uint p_index) {
	uint word = p_index >> 5u;
	uint before = (pack.data[p_before + (word >> 2u)] >> ((word & 3u) * 8u)) & 0xFFu;
	uint bits = p_index & 31u;
	return bits == 0u ? before : before + bitCount(pack.data[p_flags + word] & ((1u << bits) - 1u));
}

shared uint cluster_vertices[256];

#endif

layout(push_constant, std430) uniform Params {
	uint job; // MODE_ALLOCATE: the first
	uint job_end;
	uint capacity;
	uint visible_offset;
}
params;

void main() {
#if defined(MODE_CULL)
	Job j = jobs.data[params.job];
	uint ci = gl_GlobalInvocationID.x;
	if (ci >= j.cluster_count) {
		return;
	}
	uint row = PACK_ROW(ci);
	vec4 sphere = pack_vec4(row);
	uint own_group = pack.data[1] + pack.data[row + 7u] * 5u;
	uint finer = pack.data[row + 8u];
	float own_error = uintBitsToFloat(pack.data[own_group + 4u]);
	mat4 m = transpose(mat4(j.node[0], j.node[1], j.node[2], vec4(0.0, 0.0, 0.0, 1.0)));
	vec3 col_len = vec3(length(m[0].xyz), length(m[1].xyz), length(m[2].xyz));
	float scale = max(max(col_len.x, col_len.y), col_len.z);
	// The hierarchy's cut (Karis 2021), as multimesh_cull.glsl makes it: a cluster is drawn when its own group is too
	// coarse for the view and the finer group it came from is fine enough.
	if (own_error < 3.0e38 || finer != PACK_NO_GROUP) {
		bool self_too_coarse = true;
		bool finer_fine_enough = false;
		if (j.lod_threshold > 0.0) {
			if (own_error < 3.0e38) {
				vec4 own_sphere = pack_vec4(own_group);
				float d = distance((m * vec4(own_sphere.xyz, 1.0)).xyz, j.lod_eye.xyz) - own_sphere.w * scale;
				self_too_coarse = own_error * scale / max(d * j.lod_eye.w, max(j.lod_floor, 1e-6)) > j.lod_threshold;
			}
			if (finer != PACK_NO_GROUP) {
				uint finer_group = pack.data[1] + finer * 5u;
				vec4 finer_sphere = pack_vec4(finer_group);
				float d = distance((m * vec4(finer_sphere.xyz, 1.0)).xyz, j.lod_eye.xyz) - finer_sphere.w * scale;
				finer_fine_enough = uintBitsToFloat(pack.data[finer_group + 4u]) * scale / max(d * j.lod_eye.w, max(j.lod_floor, 1e-6)) <= j.lod_threshold;
			}
		}
		if (!self_too_coarse || (finer != PACK_NO_GROUP && !finer_fine_enough)) {
			return;
		}
	}
	vec3 centre = (m * vec4(sphere.xyz, 1.0)).xyz;
	float radius = sphere.w * scale + j.eye.w;
	for (uint p = 0u; p < j.plane_count; p++) {
		if (dot(j.planes[p].xyz, centre) - j.planes[p].w > radius) {
			return;
		}
	}
	// The cone holds under an unmirrored, near uniform scale alone.
	if ((j.flags & 1u) != 0u && determinant(mat3(m)) > 0.0 && min(min(col_len.x, col_len.y), col_len.z) > scale * 0.99) {
		// From the sphere, without the cone's apex (meshoptimizer's test for a perspective view).
		ivec4 packed_cone = (ivec4(int(pack.data[row + 4u])) << ivec4(24, 16, 8, 0)) >> 24;
		vec4 cone = vec4(packed_cone) / 127.0;
		vec3 to_centre = centre - j.eye.xyz;
		if (dot(to_centre, mat3(m) * cone.xyz / scale) >= cone.w * length(to_centre) + radius) {
			return;
		}
	}
	uint k = atomicAdd(state.jobs[params.job].clusters, 1u);
	uint at = atomicAdd(state.jobs[params.job].indices, PACK_CORNERS(pack.data[row + 6u]));
	visible_clusters.data[j.visible_offset + k] = Visible(ci, at);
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
		commands.data[i].dispatch[0] = min(state.jobs[i].clusters, COPY_GROUPS_X);
		commands.data[i].dispatch[1] = (state.jobs[i].clusters + COPY_GROUPS_X - 1u) / COPY_GROUPS_X;
		commands.data[i].dispatch[2] = 1u;
	}
#else
	uint k = gl_WorkGroupID.y * COPY_GROUPS_X + gl_WorkGroupID.x;
	bool drawn = k < state.jobs[params.job].clusters;
	Visible v = visible_clusters.data[params.visible_offset + (drawn ? k : 0u)];
	uint row = PACK_ROW(v.cluster);
	uint counts = pack.data[row + 6u];
	uint corners = drawn ? PACK_CORNERS(counts) : 0u;
	uint vertices = drawn ? bitfieldExtract(counts, 7, 8) + 1u : 0u;
	uint offset_bits = bitfieldExtract(counts, 15, 6);
	uint base_bits = bitfieldExtract(counts, 21, 6);
	uint back_bits = bitfieldExtract(counts, 27, 4);
	uint at = pack.data[row + 5u];
	uint flags_at = at + 4u;
	uint runs_at = flags_at + (corners + 31u) / 32u;
	uint run_words = (vertices + 31u) / 32u;
	uint offsets_at = runs_at + (base_bits != 0u ? run_words + (run_words + 3u) / 4u : 0u);
	uint back_at = offsets_at + (vertices * offset_bits + 31u) / 32u;
	uint bases_at = back_at + ((corners - vertices) * back_bits + 31u) / 32u;

	// The cluster's vertices, two a thread.
	uint lowest = pack.data[at];
	for (uint i = gl_LocalInvocationID.x; i < vertices; i += 128u) {
		uint base = lowest;
		if (base_bits != 0u) {
			uint starts = bitfieldExtract(pack.data[runs_at + (i >> 5u)], int(i & 31u), 1);
			uint run = pack_rank(runs_at, runs_at + run_words, i) + starts - 1u;
			base += pack_bits(bases_at, run, base_bits);
		}
		cluster_vertices[i] = base + pack_bits(offsets_at, i, offset_bits);
	}
	memoryBarrierShared();
	barrier();

	// Its triangles, one a thread. A corner that names a vertex for the first time takes the next one, any other counts back
	// from the last one named (Kuth et al. 2024).
	uint t = gl_LocalInvocationID.x * 3u;
	if (t >= corners) {
		return;
	}
	uint to = state.jobs[params.job].base + v.offset + t;
	for (uint corner = t; corner < t + 3u; corner++) {
		uint named = pack_rank(flags_at, at + 1u, corner);
		bool first = (pack.data[flags_at + (corner >> 5u)] & (1u << (corner & 31u))) != 0u;
		uint vertex = first ? named : named - 1u - pack_bits(back_at, corner - named, back_bits);
		gathered.data[to + corner - t] = cluster_vertices[vertex];
	}
#endif
}
