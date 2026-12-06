#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_samplerless_texture_functions : enable

// MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2): each record's box is tested against the
// view's planes; survivors are appended to an index list the vertex stage reads its record through
// (scene_forward_clustered.glsl, INSTANCE_INDEX), and each draw of that MultiMesh in that view becomes an indirect
// draw of as many instances as survived (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015;
// Wihlidal, "Optimizing the Graphics Pipeline with Compute", GDC 2016).

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#if defined(MODE_CULL) || defined(MODE_CLUSTER)

/* SET 1: THE MULTIMESH */

layout(set = 1, binding = 0, std430) restrict readonly buffer Records {
	vec4 data[];
}
records;

// The MultiMesh's instance state (instance_state.glsl): header (per, count, previous time, time), the halves, then
// CULL per record.
layout(set = 1, binding = 1, std430) restrict readonly buffer States {
	vec4 data[];
}
states;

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
	uint flags; // 1: also tested against the depth pyramid (the camera's color passes, after the depth prepass)
	uint cull_flags; // vec4 where the state's CULL flags start, 0xFFFFFFFF: none
	float state_time; // this frame's time, as the state's header holds it once written this frame
	uint lod_bands; // LOD bands (step 3b): band b's list starts at list_offset + b * count, its counter at counter + b
	uint lod_first;
	vec4 lod_eye; // xyz: the main camera, w: the LOD distance multiplier
	vec4 lod_edge[2]; // [0].xyzw, [1].xyz: the effective distance band 1 to 7 starts at, [1].w: the shadow LOD floor
	vec4 range; // step 4: near_begin, near_end (flags 2), far_begin, far_end (flags 4), from lod_eye to the record
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Jobs {
	Job data[];
}
jobs;

layout(set = 0, binding = 1, std430) restrict buffer Lists {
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

// Step 5: cluster culling. One job per culled draw of a mesh with clusters: the drawing instance, the view, and for a
// MultiMesh the instance job whose band 0 list it reads (each surviving record x each cluster).
struct ClusterJob {
	vec4 node[3]; // the drawing instance's transform, rows of a 3x4
	vec4 planes[6];
	vec4 eye; // xyz: the view's position (backface cones), w: margin added to each cluster's radius, world units
	uint plane_count;
	uint instance_job; // 0xFFFFFFFF: a lone mesh (one record, the node)
	uint cluster_count;
	uint record_count; // records dispatched for (the instance job's count; 1 for a lone mesh)
	uint command_offset; // first uint of this job's commands in ClusterCommands
	uint count_slot; // the uint in ClusterCommands holding how many commands survived
	uint flags; // 1: backface cones, 2: against the depth pyramid, 4: re-culled against it for the colour pass
	uint band; // the instance job's LOD band whose list this job reads (its records drawn at this level)
	uint counters; // first uint in ClusterCommands of the per cluster counts of records it survived in
	uint cluster_list; // first entry in the list buffer of the per cluster lists (record_count each), MultiMesh only
	float lod_threshold; // screen share a cluster's error may cover (0: original geometry only)
	float lod_floor; // least distance x multiplier (the shadow LOD floor)
	vec4 lod_eye; // xyz: the main camera, w: LOD distance multiplier
};

layout(set = 0, binding = 5, std430) restrict readonly buffer ClusterJobs {
	ClusterJob data[];
}
cluster_jobs;

// Draw counts, then per job: per cluster counts, and the compacted indexed indirect commands (index count, records,
// first index, 0, first instance: where the cluster's list of records sits, from the instance job's list).
layout(set = 0, binding = 6, std430) restrict buffer ClusterCommands {
	uint data[];
}
cluster_commands;

#if defined(MODE_CLUSTER) || defined(MODE_CLUSTER_FILL)

/* SET 3: THE MESH'S CLUSTERS (MeshStorage, _mesh_build_clusters()) */

struct Cluster {
	vec4 sphere; // centre, radius
	vec4 cone; // axis, cutoff (cos of the half angle)
	vec4 apex;
	uvec4 range; // first index, index count
	// Step 5c, cluster LOD: the bounds of the cluster's own group and of the finer group it was simplified from, and
	// their errors (x: own, FLT_MAX when nothing coarser exists; y: finer, -1 for original geometry).
	vec4 self_sphere;
	vec4 refined_sphere;
	vec4 errors;
};

layout(set = 3, binding = 0, std430) restrict readonly buffer Clusters {
	Cluster data[];
}
clusters;

#endif

#if defined(MODE_CULL) || defined(MODE_CLUSTER)

/* SET 2: THE DEPTH PYRAMID (step 2b) */

layout(set = 2, binding = 0) uniform texture2D depth_pyramid;

layout(set = 2, binding = 1, std140) uniform Occlusion {
	mat4 view_projection; // as the prepass drew (depth corrected, jittered): clip z / w is the depth it wrote
	vec2 pyramid_size; // half the depth buffer's size: level-0 texels per screen (depth_pyramid.glsl's mapping)
	float pyramid_levels;
	float enabled;
}
occlusion;

// True when the box is behind the farthest depth (reverse Z: the smallest value) the pyramid holds over its whole
// screen footprint, so the depth test would reject every fragment it draws.
bool occluded(vec3 p_centre, vec3 p_extent) {
	vec2 lo = vec2(1e30);
	vec2 hi = vec2(-1e30);
	float nearest = 0.0;
	for (int i = 0; i < 8; i++) {
		vec3 corner = p_centre + p_extent * vec3((i & 1) != 0 ? 1.0 : -1.0, (i & 2) != 0 ? 1.0 : -1.0, (i & 4) != 0 ? 1.0 : -1.0);
		vec4 clip = occlusion.view_projection * vec4(corner, 1.0);
		if (clip.w <= 1e-5) {
			return false; // Reaches behind the camera.
		}
		vec3 ndc = clip.xyz / clip.w;
		lo = min(lo, ndc.xy);
		hi = max(hi, ndc.xy);
		nearest = max(nearest, ndc.z);
	}
	if (nearest >= 1.0) {
		return false; // Crosses the near plane.
	}
	// Texels of level 0 the box covers (a texel of margin each way for rounding), within the ones holding depth.
	vec2 last = ceil(occlusion.pyramid_size) - 1.0;
	vec2 t0 = clamp((lo * 0.5 + 0.5) * occlusion.pyramid_size - 1.0, vec2(0.0), last);
	vec2 t1 = clamp((hi * 0.5 + 0.5) * occlusion.pyramid_size + 1.0, vec2(0.0), last);
	float span = max(t1.x - t0.x, t1.y - t0.y);
	// The level where the footprint is at most two texels across, so four reads cover it. Every level halves the
	// one below exactly (power-of-two level 0), so level k's texel is level 0's >> k.
	int level = clamp(int(ceil(log2(max(span, 1.0)))), 0, int(occlusion.pyramid_levels) - 1);
	ivec2 a = ivec2(t0) >> level;
	ivec2 b = ivec2(t1) >> level;
	float farthest = 1.0;
	for (int y = a.y; y <= b.y; y++) {
		for (int x = a.x; x <= b.x; x++) {
			farthest = min(farthest, texelFetch(depth_pyramid, ivec2(x, y), level).r);
		}
	}
	return nearest < farthest;
}

#endif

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

	bool visible = true;
	// The material's instance_state() said it draws nothing this frame (CULL).
	if (j.cull_flags != 0xFFFFFFFFu && states.data[0].w == j.state_time && states.data[j.cull_flags + index / 4u][index % 4u] > 0.5) {
		visible = false;
	}
	for (uint p = 0u; visible && p < j.plane_count; p++) {
		vec4 pl = j.planes[p];
		float r = dot(abs(pl.xyz), extent);
		if (dot(pl.xyz, centre) - pl.w > r) {
			visible = false;
			break;
		}
	}
	// Step 4: the instance's visibility range, per record. Measured to the record's origin, which every form of a
	// plant (near, far, hull cells) shares, so a record fading out of one form fades into the next by the same amount.
	// The fade rides in the list entry's top byte for the fragment's dither (scene_forward_clustered.glsl): bit 7 set
	// fades in, bits 0-6 the share faded, 0 for a record fully in range.
	uint fade = 0u;
	if ((j.flags & 6u) != 0u) {
		float d = distance(m[3].xyz, j.lod_eye.xyz);
		if ((j.flags & 4u) != 0u && d > j.range.z) {
			visible = visible && d < j.range.w;
			float s = smoothstep(0.0, 1.0, (d - j.range.z) / max(j.range.w - j.range.z, 1e-6));
			fade = uint(round(s * 127.0));
		} else if ((j.flags & 2u) != 0u && d < j.range.y) {
			visible = visible && d > j.range.x;
			float s = smoothstep(0.0, 1.0, (d - j.range.x) / max(j.range.y - j.range.x, 1e-6));
			fade = 0x80u | uint(round(s * 127.0));
		}
		if (fade == 0x80u || fade == 127u) {
			visible = false; // Faded in by nothing or out entirely: no pixel keeps it.
		}
	}
	// Flag 1: drawn after the prepass only (the motion list). Flag 8: the opaque list, re-culled after the prepass
	// for the colour pass (params.pad0 == 1 on that run).
	if (visible && ((j.flags & 1u) != 0u || ((j.flags & 8u) != 0u && params.pad0 == 1u)) && occlusion.enabled > 0.5 && occluded(centre, extent)) {
		visible = false;
	}
	if (visible) {
		// The record's LOD, by the test the CPU runs per instance (RenderForwardClustered::_fill_render_list(): the
		// distance to the nearest point of its box, times the multiplier, at least the floor), with the record's own
		// scale on the mesh's error as the instance's scale is. The box carries the margin, so it errs finer.
		uint band = 0u;
		if (j.lod_bands > 1u) {
			vec3 gap = max(max((centre - extent) - j.lod_eye.xyz, j.lod_eye.xyz - (centre + extent)), vec3(0.0));
			float rec_scale = max(max(length(rec[0].xyz), length(rec[1].xyz)), length(rec[2].xyz));
			float eff = max(length(gap) * j.lod_eye.w, j.lod_edge[1].w) / max(rec_scale, 1e-6);
			for (uint b = 1u; b < j.lod_bands; b++) {
				if (eff < j.lod_edge[(b - 1u) >> 2u][(b - 1u) & 3u]) {
					break;
				}
				band = b;
			}
		}
		uint slot = atomicAdd(counters.data[j.counter + band], 1u);
		lists.data[j.list_offset + band * j.count + slot] = index | (fade << 24u);
	}
#elif defined(MODE_CLUSTER)
	ClusterJob cj = cluster_jobs.data[params.job];
	uint gid = gl_GlobalInvocationID.x;
	if (gid >= cj.record_count * cj.cluster_count) {
		return;
	}
	uint slot = gid / cj.cluster_count;
	uint ci = gid - slot * cj.cluster_count;
	mat4 m = transpose(mat4(cj.node[0], cj.node[1], cj.node[2], vec4(0.0, 0.0, 0.0, 1.0)));
	if (cj.instance_job != 0xFFFFFFFFu) {
		Job j = jobs.data[cj.instance_job];
		if (slot >= counters.data[j.counter + cj.band]) {
			return; // Past the records that survived into this band.
		}
		uint index = lists.data[j.list_offset + cj.band * j.count + slot] & 0xFFFFFFu;
		uint ofs = j.base + index * j.stride;
		mat4 rec;
		if (j.format_2d != 0u) {
			rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0)));
		} else {
			rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], records.data[ofs + 2u], vec4(0.0, 0.0, 0.0, 1.0)));
		}
		m = m * rec;
	}
	Cluster c = clusters.data[ci];
	vec3 col_len = vec3(length(m[0].xyz), length(m[1].xyz), length(m[2].xyz));
	float scale = max(max(col_len.x, col_len.y), col_len.z);
	// Cluster LOD (step 5c): drawn when its own group is too coarse for the view and the finer group it came from
	// fine enough (Karis 2021). Both sides of a group boundary read the same group bounds, so the cut has no cracks.
	// The error measure is the one Godot's mesh LOD uses (RendererSceneCull: error over distance x multiplier
	// against the screen threshold), from the main camera in every view, so shadows match what the camera draws.
	if (c.errors.x < 3.0e38 || c.errors.y >= 0.0) {
		bool coarse_enough_refined = false;
		bool self_too_coarse = true;
		if (cj.lod_threshold > 0.0) {
			if (c.errors.x < 3.0e38) {
				float d = distance((m * vec4(c.self_sphere.xyz, 1.0)).xyz, cj.lod_eye.xyz) - c.self_sphere.w * scale;
				self_too_coarse = c.errors.x * scale / max(d * cj.lod_eye.w, max(cj.lod_floor, 1e-6)) > cj.lod_threshold;
			}
			if (c.errors.y >= 0.0) {
				float d = distance((m * vec4(c.refined_sphere.xyz, 1.0)).xyz, cj.lod_eye.xyz) - c.refined_sphere.w * scale;
				coarse_enough_refined = c.errors.y * scale / max(d * cj.lod_eye.w, max(cj.lod_floor, 1e-6)) <= cj.lod_threshold;
			}
		}
		if (!self_too_coarse || (c.errors.y >= 0.0 && !coarse_enough_refined)) {
			return; // Another level of the hierarchy draws this part.
		}
	}
	vec3 centre = (m * vec4(c.sphere.xyz, 1.0)).xyz;
	float radius = c.sphere.w * scale + cj.eye.w;
	bool visible = true;
	for (uint p = 0u; p < cj.plane_count; p++) {
		if (dot(cj.planes[p].xyz, centre) - cj.planes[p].w > radius) {
			visible = false;
			break;
		}
	}
	// Backfacing cluster (meshoptimizer's cone, apex form): only for an unmirrored, near uniform scale, where the
	// cone carries over unchanged, and only when nothing moves the vertices (the job leaves the flag off then).
	if (visible && (cj.flags & 1u) != 0u && cj.eye.w == 0.0 && determinant(mat3(m)) > 0.0 && min(min(col_len.x, col_len.y), col_len.z) > scale * 0.99) {
		vec3 apex = (m * vec4(c.apex.xyz, 1.0)).xyz;
		vec3 axis = normalize(mat3(m) * c.cone.xyz);
		vec3 to_apex = apex - cj.eye.xyz;
		float d = length(to_apex);
		if (d > 1e-5 && dot(to_apex / d, axis) >= c.cone.w) {
			visible = false;
		}
	}
	if (visible && ((cj.flags & 2u) != 0u || ((cj.flags & 4u) != 0u && params.pad0 == 1u)) && occlusion.enabled > 0.5 && occluded(centre, vec3(radius))) {
		visible = false;
	}
	if (visible) {
		// Counted per cluster, and for a MultiMesh the record's list entry (fade bits too) appended to the cluster's
		// list: MODE_CLUSTER_FILL turns each cluster into one instanced draw over the records it survived in.
		uint k = atomicAdd(cluster_commands.data[cj.counters + ci], 1u);
		if (cj.instance_job != 0xFFFFFFFFu) {
			Job j = jobs.data[cj.instance_job];
			lists.data[cj.cluster_list + ci * cj.record_count + k] = lists.data[j.list_offset + cj.band * j.count + slot];
		}
	}
#elif defined(MODE_CLUSTER_FILL)
	ClusterJob cj = cluster_jobs.data[params.job];
	uint ci = gl_GlobalInvocationID.x;
	if (ci >= cj.cluster_count) {
		return;
	}
	uint n = cluster_commands.data[cj.counters + ci];
	if (n == 0u) {
		return;
	}
	Cluster c = clusters.data[ci];
	uint at = cj.command_offset + atomicAdd(cluster_commands.data[cj.count_slot], 1u) * 5u;
	cluster_commands.data[at + 0u] = c.range.y;
	cluster_commands.data[at + 1u] = n;
	cluster_commands.data[at + 2u] = c.range.x;
	cluster_commands.data[at + 3u] = 0u;
	// The vertex stage reads its record at the instance job's list offset + gl_InstanceIndex, so the first instance
	// is how far the cluster's own list sits past it.
	cluster_commands.data[at + 4u] = cj.instance_job != 0xFFFFFFFFu ? cj.cluster_list + ci * cj.record_count - jobs.data[cj.instance_job].list_offset : 0u;
#else
	// job: the first command of this dispatch; command_count: one past its last.
	uint c = params.job + gl_GlobalInvocationID.x;
	if (c >= params.command_count) {
		return;
	}
	commands.data[c * 5u + 1u] = counters.data[command_counters.data[c]];
#endif
}
