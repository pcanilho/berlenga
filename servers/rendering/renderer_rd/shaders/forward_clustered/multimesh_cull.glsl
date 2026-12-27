#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_samplerless_texture_functions : enable

#if defined(MM_CULL_BATCHED) || defined(MODE_PART_CULL) || defined(MM_CLUSTER_BATCHED)
// One dispatch per run over every job (Vulkanised 2026, "GPU driven rendering"): each job starts on a workgroup of its
// own, a workgroup finds its job by a binary search over the jobs' first workgroups, and reaches the MultiMesh's
// records and states by device address instead of a set 1 bound per job.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#endif

// MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2): each record's box is tested against the
// view's planes; survivors are appended to an index list the vertex stage reads its record through
// (scene_forward_clustered.glsl, INSTANCE_INDEX), and each draw of that MultiMesh in that view becomes an indirect
// draw of as many instances as survived (Haar and Aaltonen, "GPU-Driven Rendering Pipelines", SIGGRAPH 2015;
// Wihlidal, "Optimizing the Graphics Pipeline with Compute", GDC 2016).

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#ifdef MM_CULL_BATCHED

/* THE MULTIMESH, BY ADDRESS (set 1 unused) */

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer RecordsRef {
	vec4 data[];
};

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer StatesRef {
	vec4 data[];
};

RecordsRef records;
StatesRef states;
#define STATES_PRESENT (j.cull_flags + index / 4u < states_size)
#define STATE_INDEX(m_index) min(m_index, max(states_size, 1u) - 1u)

#elif defined(MODE_PART_CULL)

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer RecordsRef {
	vec4 data[];
};

shared uint part_visible;
shared uint part_hidden;
shared uint part_visible_base;
shared uint part_hidden_base;

#elif defined(MM_CLUSTER_BATCHED)

/* THE MULTIMESH AND THE MESH'S CLUSTERS, BY ADDRESS (sets 1 and 3 unused) */

layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer RecordsRef {
	vec4 data[];
};

layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer ClustersRef {
	uint data[];
};

RecordsRef records;
ClustersRef clusters;
uint clusters_size; // Loads by address are not bounds-checked, and a compiler may hoist one above its guard: every index clamped.

#elif defined(MODE_CULL) || defined(MODE_CLUSTER)

#define STATES_PRESENT true
#define STATE_INDEX(m_index) (m_index)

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

// Job.flags 16: a MultiMesh drawn in the blended pass, whose records composite in their own order (with culling off a
// MultiMesh draws its records in record order). The cull writes each record's entry at its own slot (holes elsewhere)
// instead of appending it by an atomic, whose order follows thread scheduling, and MODE_ORDER compacts the slots.
#define MM_JOB_ORDERED 16u
#define MM_LIST_HOLE 0xFFFFFFFFu // never an entry: an index under 2^24 with a fade byte, or under count

#ifdef MODE_ORDER
shared uint order_live[64];
#endif

#ifdef MODE_CLUSTER_SETUP
shared uint setup_groups[64];
#endif

/* SET 0: THIS FRAME'S JOBS */

struct Job {
	vec4 node[3]; // The drawing instance's transform, rows of a 3x4.
	vec4 aabb_position; // The mesh's box; w: margin added to each side, in world units.
	vec4 aabb_size; // w: how far above its place a record may sit, in world units.
	vec4 lod_position; // The mesh's box without its motion: a record's level of detail is measured to it.
	vec4 lod_size;
	vec4 near_position; // The box a record nearer to lod_eye than w is culled by (no far growth in it). w 0: none.
	vec4 near_size; // w: how far below it.
	vec4 planes[6]; // xyz: outward normal, w: d (outside where dot(n, p) > d).
	uint count;
	uint stride; // vec4s per record
	uint base; // vec4 where the drawn half of the records starts
	uint format_2d;
	uint plane_count;
	uint list_offset; // first uint of this job's index list
	uint counter;
	uint flags; // 1: also tested against the depth pyramid (the camera's color passes, after the depth prepass); 16: MM_JOB_ORDERED; 32: a shadow view's;
	// bits 8-11: the first of the last bands whose levels draw nothing, 0: none
	uint cull_flags; // vec4 where the state's CULL flags start, 0xFFFFFFFF: none
	float state_time; // this frame's time, as the state's header holds it once written this frame
	uint lod_bands; // LOD bands (step 3b): band b's list starts at list_offset + b * count, its counter at counter + b
	uint lod_first;
	vec4 lod_eye; // xyz: the main camera, w: the LOD distance multiplier
	vec4 lod_edge[2]; // [0].xyzw, [1].xyz: the effective distance band 1 to 7 starts at, [1].w: the shadow LOD floor
	vec4 range; // step 4: near_begin, near_end (flags 2), far_begin, far_end (flags 4), from lod_eye to the record
	// Two-phase prepass occlusion (flag 8 jobs): first uint of the list of records phase 1 hid behind last frame's
	// pyramid, as a count then the records; 0xFFFFFFFF: none kept.
	uint reject_offset;
	uint receiver_mask; // step 5f: a directional cascade's receiver mask the records cull against, 0xFFFFFFFF: none
	// Step 5j, visible-record filter: the list offset of the camera's prepass job whose records the marks are keyed by
	// (offset + record); 0xFFFFFFFF: not filtered.
	uint visible_base;
	// Several views in one job (single-pass shadow cascades, docs/ideas/shadow-caching.md): 0, the job's own view;
	// else bits 0-23 the first JobView, bits 24-27 how many (2-4). Each view tests its own planes, receiver mask and
	// LOD band; the records it keeps go to its band's list (band_start()), the view in the entry's bits 22-23.
	uint views;
	// Coverage-preserving shadow thinning (Cook et al. 2007): x blade width, y least keep fraction, z the view's shadow
	// texel (world metres; 0: none), w 0. Kept when hash(record position) < p = clamp(x / z, y, 1).
	vec4 shadow_thin;
	// x: a mesh part's job (RenderingServer.mesh_set_parts, docs/ideas/plant-assemblies.md), the part records each kept
	// record draws: its commands draw kept x x instances, from first instance x x the band's list start. 0: none.
	// w: the surface's shadow-only levels (bits 0-7), and 1 + its PartJob when each part is tested on its own (bits 8-31).
	// y: a multi-view job's views in each band, 4 bits a band (band_start()).
	uvec4 assembly;
	vec4 lod_light; // a lamp's shadow view: xyz the lamp, w its texel LOD multiplier (docs/ideas/lamp-shadow-lod.md); w 0: none
};

// A view of a multi-view job: its planes, LOD band edges ([1].w its shadow LOD floor) and receiver mask, in place
// of the job's own.
struct JobView {
	vec4 planes[6];
	vec4 lod_edge[2];
	uint plane_count;
	uint receiver_mask;
	uint pad0;
	uint pad1;
	vec4 texel; // x: the view's shadow texel in world metres, for the job's shadow_thin (0: no thinning)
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

// The Mobile renderer runs none of the passes below (MM_CULL_BASIC): without their buffers its passes read at most 8
// storage buffers a stage, where some phones allow 8 or 16 (docs/ideas/mobile-multimesh-culling.md). Its two-phase
// occlusion (docs/ideas/mobile-occlusion-culling.md) keeps its counts in the counters buffer, in parts of
// params.group_base counters each: the records kept, those phase 1 kept, those phase 2 left hidden, and per job, in its
// first counter's place, how long its list of rejected records is; and the mesh parts phase 2 left hidden.
// Its passes that test mesh parts one by one are a set of their own (MM_CULL_MOBILE_PARTS), for the same 8 buffers.
#if !defined(MM_CULL_BASIC) || defined(MM_CULL_MOBILE_PARTS)
#define MM_CULL_PARTS
#endif

#ifdef MM_CULL_BASIC
#define PHASE_ONE_COUNT(m_counter) counters.data[params.group_base + (m_counter)]
#define HIDDEN_COUNT(m_counter) counters.data[params.group_base * 2u + (m_counter)]
#define REJECT_COUNT(m_job) counters.data[params.group_base * 3u + (m_job).counter]
#define REJECT_RECORDS(m_job) ((m_job).reject_offset)
#define HIDDEN_PART_COUNT(m_counter) counters.data[params.group_base * 4u + (m_counter)]
#else
#define PHASE_ONE_COUNT(m_counter) phase_one_counters.data[m_counter]
#define REJECT_COUNT(m_job) lists.data[(m_job).reject_offset]
#define REJECT_RECORDS(m_job) ((m_job).reject_offset + 1u)
#endif

#ifndef MM_CULL_BASIC

// Two-phase prepass occlusion: the counters as phase 1 left them (copied before phase 2 appends after them).
layout(set = 0, binding = 7, std430) restrict readonly buffer PhaseOneCounters {
	uint data[];
}
phase_one_counters;

// Step 5f: receiver masks of the directional cascades (shadow_receiver_mask.glsl).
#define RECEIVER_GRID 128u
struct ReceiverMask {
	vec4 to_light[3];
	vec4 extent; // half_x, half_y, grow_x, grow_y
	vec4 range;
};

layout(set = 0, binding = 8, std430) restrict readonly buffer ReceiverMasks {
	ReceiverMask data[];
}
receiver_masks;

layout(set = 0, binding = 9, std430) restrict readonly buffer ReceiverGrids {
	uint data[];
}
receiver_grids;

// Step 5j, the visible-record filter: a bit per list slot (a prepass job's list offset + record) set when a
// pixel of the camera's prepass kept a triangle of that record (MODE_MARK, from the triangle IDs).
layout(set = 0, binding = 10, std430) restrict buffer VisibleMarks {
	uint data[];
}
visible_marks;


layout(set = 0, binding = 12, std430) restrict readonly buffer JobViews {
	JobView data[];
}
job_views;

// A batched run's jobs (MM_CULL_BATCHED; declared in every variant, so all share one set 0), in the order their
// workgroups follow: the job, its first workgroup in the run, its MultiMesh's records and states by address (states 0:
// none).
struct BatchEntry {
	uint job;
	uint first_group;
	uvec2 records_address;
	uvec2 states_address;
	uint records_size; // vec4s: device addresses have no robust access, so reads past these are skipped
	uint states_size;
};

layout(set = 0, binding = 13, std430) restrict readonly buffer BatchEntries {
	BatchEntry data[];
}
batch_entries;

// A run's cluster jobs in one dispatch (rendering/gpu_driven/cluster_culling_batched). MODE_CLUSTER_SETUP counts each
// job's pairs, the copies its instance job kept times its clusters, gives it workgroups after those of the job before and
// writes the indirect dispatch of MODE_CLUSTER, so no thread starts for a copy that is already out: the candidate lists
// between Nanite's instance and cluster culls (Karis 2021) and Capcom's job ring (REAC 2025), over a table of jobs.
// MODE_CLUSTER_FILL then goes over every job's clusters in one dispatch too.
struct ClusterBatchEntry {
	uint job;
	uint first_group; // in MODE_CLUSTER, from the setup
	uint items; // (copy, cluster) pairs to test, from the setup
	uint first_fill_group; // in MODE_CLUSTER_FILL
	uvec2 records_address; // the MultiMesh's records; a lone mesh's: a stand-in, never read
	uvec2 clusters_address; // the mesh's clusters (ClusterPack::encode_rows())
	uint records_size; // vec4s
	uint pad0;
	uint pad1;
	uint pad2;
};

#define CLUSTER_BATCH_ROW 65535u // the guaranteed maxComputeWorkGroupCount: groups past it go to the dispatch's next row

layout(set = 0, binding = 11, std430) restrict buffer ClusterBatch {
	uint args[3]; // the indirect dispatch of MODE_CLUSTER
	uint groups; // its workgroups in use
	uint frame_groups; // the same, summed over the frame's runs, for the performance counters
	uint pad0;
	uint pad1;
	uint pad2;
	ClusterBatchEntry entries[];
}
cluster_batch;

#endif // MM_CULL_BASIC

#ifdef MM_CULL_PARTS

// Mesh parts tested one by one (docs/ideas/moving-plants-stages.md, stage C; Unreal's Nanite Assemblies cull their parts
// the same way, 5.6 on): after a record cull, each kept record's part records against the view and the depth pyramid.
// MODE_PART_SETUP gives each part command a range of workgroups and a region of the list buffer, MODE_PART_CULL fills the
// region (what shows from its front, what phase 1 hides from its back, for phase 2 to test again), and MODE_FILL draws it
// from first instance PART_LIST_FLAG | region: the vertex stage reads there which record and part an instance is. A
// command whose range did not fit draws every part of its kept records, as with the setting off.
#define PART_LIST_FLAG 0x80000000u
#define PART_UNCUT 0xFFFFFFFFu
#define PART_GROUP_ROW 1024u // workgroups along x (MODE_PART_ARGS)
#define MM_BANDS 8u // MM_CULL_MAX_BANDS

struct PartJob {
	uvec2 records_address; // the owners' records, and the part's, by address
	uvec2 parts_address;
	uint records_size; // vec4s
	uint parts_size;
	uint custom_offset; // the part record's custom data, a vec4 in it (0xFFFFFFFF: none)
	uint state_base; // the owners' instance states, this frame's half
	vec4 box_centre; // the part mesh's box with every pose its shader gives it, w: growth in the owner record's space
	vec4 box_half; // w: growth in the world's
	uvec2 states_address;
	uint states_size;
	uint state_per;
	vec4 lean; // x: the most a part turns about its plant's foot (0: it does not turn), y: its longest leaf card, z: 1: room for its cards at any distance
};

#ifdef MODE_PART_CULL
// A part that leans with its plant (RenderingServer.mesh_set_part_lean()), posed as PlantGenerator's plant_pose() does:
// the turn about the plant's foot (weighted by the part's own custom data), how far its leaf cards reach past their rest
// box by growing with distance and turning about their own bases, and what is done to the whole plant after. False: a
// press, a rut, snow or fire shapes it, which only its vertices work out.
bool part_lean(PartJob pj, vec4 s0, vec4 s1, vec4 s2, float weight, float size, float far, out mat3 r_turn, out float r_grow) {
	r_turn = mat3(1.0);
	r_grow = 0.0;
	if (s1.x != 0.0 || s1.y != 0.0 || s1.w != 0.0 || s2.x != 0.0) {
		return false;
	}
	float ws = length(s0.xz);
	if (ws > 1e-4) {
		vec2 wd = s0.xz / ws;
		vec2 lean = wd * (s0.y + s2.z) + vec2(-wd.y, wd.x) * s2.w;
		float len = length(lean);
		if (len > 1e-6) {
			float a = min(len, pj.lean.x) * clamp(weight, 0.0, 1.0);
			vec3 axis = vec3(lean.y, 0.0, -lean.x) / len;
			float s = sin(a);
			float c = cos(a);
			mat3 cross_axis = mat3(vec3(0.0, axis.z, -axis.y), vec3(-axis.z, 0.0, axis.x), vec3(axis.y, -axis.x, 0.0));
			r_turn = mat3(1.0) * c + cross_axis * s + outerProduct(axis, axis) * (1.0 - c);
		}
	}
	// A card c long is drawn g = 1 / sqrt(clamp(k c, 1/8, 1)) long and turned by up to turn: no corner leaves its rest
	// place by more than c ((1 + turn) g - 1). The most over every card up to the longest.
	float turn = 1.3 * min(0.1 * pow(ws / 6.0, 11.0 / 6.0), 0.25) + 0.1 * smoothstep(1.35, 1.35 * 1.3, ws);
	float k = 935.0 / 4.0 * size / max(far, 0.01);
	float card = pj.lean.y;
	float small = min(card, 0.125 / k);
	r_grow = small * ((1.0 + turn) * 2.8285 - 1.0);
	float peak = min(card, 0.25 * (1.0 + turn) * (1.0 + turn) / k);
	if (peak > small) {
		r_grow = max(r_grow, (1.0 + turn) * sqrt(peak / k) - peak);
	}
	r_grow = max(r_grow, card * turn);
	return true;
}
#endif

layout(set = 0, binding = 16, std430) restrict readonly buffer PartJobs {
	PartJob data[];
}
part_jobs;

struct PartRange {
	uint first_group; // its first workgroup, and first region slot / 64; PART_UNCUT: did not fit
	uint items; // (record, part) pairs to test
	uint fresh; // the first of them are every part of the records from first_record on, the rest what phase 1 hid
	uint first_record;
	uint visible;
	uint hidden;
	uint pad0;
	uint pad1;
};

layout(set = 0, binding = 17, std430) restrict buffer PartRanges {
	uint args[3]; // the indirect dispatch of MODE_PART_CULL
	uint used; // workgroups given out
	uint first; // the pass's first workgroup
	uint given; // and how many it has
	uint capacity;
	uint table_base; // in the list buffer: the range of each workgroup
	uint region_base; // in the list buffer: 64 slots per workgroup
	uint tested; // this frame's totals (RenderingServer.get_perf_feature_counters())
	uint kept;
	uint uncut;
	uint shadow_groups; // workgroups the shadow views asked for (params.parts_shadow_after)
	uint shadow_groups_most; // the most they did in a frame where some parts found no room; stays from frame to frame
	PartRange ranges[]; // per command, then per phase 2 copy
}
part_ranges;

#endif // MM_CULL_PARTS

#ifndef MM_CULL_BASIC

uint receiver_orderable(float p_value) {
	uint b = floatBitsToUint(p_value);
	return (b & 0x80000000u) != 0u ? ~b : (b | 0x80000000u);
}

#define RECEIVER_MASK(m_mask) receiver_masks.data[m_mask]
#define RECEIVER_AT(m_mask, m_cell) receiver_grids.data[(m_mask) * RECEIVER_GRID * RECEIVER_GRID + (m_cell)]
#define RECEIVER_DEPTH(m_depth) receiver_orderable(m_depth)
#define RECEIVER_TYPE uint

#else // MM_CULL_BASIC

// The Mobile renderer's grids come from the culling, in one buffer with their cascades, as plain depths.
#define RECEIVER_GRID 64u
struct ReceiverMask {
	vec4 to_light[3];
	vec4 extent; // half_x, half_y, grow_x, grow_y
	float grid[RECEIVER_GRID * RECEIVER_GRID];
};

layout(set = 0, binding = 8, std430) restrict readonly buffer ReceiverMasks {
	ReceiverMask data[];
}
receiver_masks;

#define RECEIVER_MASK(m_mask) receiver_masks.data[m_mask]
#define RECEIVER_AT(m_mask, m_cell) receiver_masks.data[m_mask].grid[m_cell]
#define RECEIVER_DEPTH(m_depth) (m_depth)
#define RECEIVER_TYPE float

#endif // MM_CULL_BASIC

// True when the box's shadow can fall on a point the camera sees (Bittner et al. 2011): some cell under its footprint,
// grown by the filter and the soft shadows' search, holds a seen point at least as far from the light as the box's
// nearest point.
bool shadow_received(uint p_mask, vec3 p_centre, vec3 p_extent) {
	vec4 to_light[3] = RECEIVER_MASK(p_mask).to_light;
	vec4 window = RECEIVER_MASK(p_mask).extent;
	vec3 lc = p_centre * mat3(to_light[0].xyz, to_light[1].xyz, to_light[2].xyz) + vec3(to_light[0].w, to_light[1].w, to_light[2].w);
	vec3 le = p_extent * mat3(abs(to_light[0].xyz), abs(to_light[1].xyz), abs(to_light[2].xyz));
	vec2 texel = window.xy * 2.0 / float(RECEIVER_GRID);
	ivec2 c0 = clamp(ivec2(floor((lc.xy - le.xy - window.zw + window.xy) / texel)), ivec2(0), ivec2(RECEIVER_GRID - 1u));
	ivec2 c1 = clamp(ivec2(floor((lc.xy + le.xy + window.zw + window.xy) / texel)), ivec2(0), ivec2(RECEIVER_GRID - 1u));
	if ((c1.x - c0.x + 1) * (c1.y - c0.y + 1) > 1024) {
		return true; // A footprint that large: kept (the CPU's box test already passed it).
	}
	RECEIVER_TYPE nearest = RECEIVER_DEPTH(-(lc.z + le.z));
	for (int y = c0.y; y <= c1.y; y++) {
		for (int x = c0.x; x <= c1.x; x++) {
			if (RECEIVER_AT(p_mask, uint(y) * RECEIVER_GRID + uint(x)) >= nearest) {
				return true;
			}
		}
	}
	return false;
}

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
	uint count_slot; // the uint in ClusterCounts holding how many commands survived
	// 1: backface cones, 2: against the depth pyramid, 4: re-culled against it for the colour pass, 8: a lone mesh's
	// draws carry their cluster's first triangle as their first instance (the visibility resolve's triangle IDs), 16:
	// clusters small on screen go to the software rasterizer in the camera's prepass (docs/ideas/software-raster.md), 32:
	// that split tests each cluster's longest edge from the build (Cluster range.z) instead of the mean-edge estimate, 64:
	// a lone mesh of a joined draw (single-pass lamps): its jobs share count_slot and command_offset
	uint flags;
	uint band; // the instance job's LOD band whose list this job reads (its records drawn at this level)
	uint counters; // first uint in ClusterCounts of the per cluster counts of records it survived in
	uint cluster_list; // first entry in the list buffer of the per cluster lists (record_count each), MultiMesh only; flag 64: its place in the draw
	float lod_threshold; // screen share a cluster's error may cover (0: original geometry only)
	float lod_floor; // least distance x multiplier (the shadow LOD floor)
	vec4 lod_eye; // xyz: the main camera, w: LOD distance multiplier
	// Two-phase prepass occlusion (flag 4 jobs): first uint in the list buffer of a bit per record slot x cluster, set
	// when phase 1 drew the pair; 0xFFFFFFFF: none.
	uint drawn_bits;
	float displacement; // how far the shader can move a vertex past the rest pose (the mesh's custom AABB), mesh units
	float sw_pixel_scale; // flag 16: pixels a world unit covers at view depth 1 (half the viewport height x projection)
	float sw_max_edge; // flag 16: the longest estimated triangle edge, in pixels, the software rasterizer takes
	vec4 lod_light; // Job.lod_light
};

#ifndef MM_CULL_BASIC

layout(set = 0, binding = 5, std430) restrict readonly buffer ClusterJobs {
	ClusterJob data[];
}
cluster_jobs;

// The LOD distance of a group's sphere: from the camera times its multiplier, at least the cascade's texel floor, and
// in a lamp's shadow at least that of the lamp's texel at the group. Each grows with its distance alone, so both sides
// of a group boundary still agree and the cut stays closed.
float cluster_lod_distance(ClusterJob p_job, vec3 p_centre, float p_radius) {
	float d = max((distance(p_centre, p_job.lod_eye.xyz) - p_radius) * p_job.lod_eye.w, max(p_job.lod_floor, 1e-6));
	if (p_job.lod_light.w > 0.0) {
		d = max(d, (distance(p_centre, p_job.lod_light.xyz) - p_radius) * p_job.lod_light.w);
	}
	return d;
}

// Per job, the compacted indexed indirect commands (index count, records, first index, 0, first instance: where the
// cluster's list of records sits, from the instance job's list).
layout(set = 0, binding = 6, std430) restrict writeonly buffer ClusterCommands {
	uint data[];
}
cluster_commands;

// Draw counts (a slot per job), then per job its per cluster counts of the records each survived in. Apart from the
// commands so that neither buffer passes the per buffer cap (MM_CULL_MAX_BUFFER_BYTES).
layout(set = 0, binding = 14, std430) restrict buffer ClusterCounts {
	uint data[];
}
cluster_counts;

// The software rasterizer's clusters (docs/ideas/software-raster.md), appended by the camera prepass's cluster culls:
// header the indirect dispatch (x: clusters appended, y, z: 1) and the capacity; per cluster its job, first index and
// index count. Past the capacity a cluster stays with the hardware draw.
layout(set = 0, binding = 15, std430) restrict buffer SoftwareRasterList {
	uint header[4];
	uvec4 entries[];
}
sw_list;

#endif // MM_CULL_BASIC

// Clusters at most this radius on screen go to the software rasterizer: a thread's triangle box stays within 64 x 64.
#define SW_RASTER_MAX_CLUSTER_RADIUS_PX 32.0

#if defined(MODE_CLUSTER) || defined(MODE_CLUSTER_FILL)

#ifdef MM_CLUSTER_BATCHED

#define CLUSTER_UINT(m_index) clusters.data[min(m_index, clusters_size - 1u)]

// The entry whose workgroups hold p_group: the last that starts at or before it (one without any starts where the next
// one does, so it is never the last).
uint cluster_batch_entry(uint p_first, uint p_count, uint p_group, bool p_fill) {
	uint lo = p_first;
	uint hi = p_first + p_count - 1u;
	while (lo < hi) {
		uint mid = (lo + hi + 1u) >> 1u;
		if ((p_fill ? cluster_batch.entries[mid].first_fill_group : cluster_batch.entries[mid].first_group) <= p_group) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	return lo;
}

#else

/* SET 3: THE MESH'S CLUSTERS (MeshStorage, _mesh_build_clusters()) */

// ClusterPack's rows and groups (encode_rows()), the ones cluster_compact.glsl reads on Mobile.
layout(set = 3, binding = 0, std430) restrict readonly buffer Clusters {
	uint data[];
}
clusters;

#define CLUSTER_UINT(m_index) clusters.data[m_index]

#endif // MM_CLUSTER_BATCHED

#define CLUSTER_ROW(m_cluster) (4u + (m_cluster) * 10u)
#define CLUSTER_GROUP(m_group) (CLUSTER_UINT(1u) + (m_group) * 5u)

vec4 cluster_vec4(uint p_at) {
	return uintBitsToFloat(uvec4(CLUSTER_UINT(p_at), CLUSTER_UINT(p_at + 1u), CLUSTER_UINT(p_at + 2u), CLUSTER_UINT(p_at + 3u)));
}

// First index and index count.
uvec2 cluster_range(uint p_row) {
	return uvec2(CLUSTER_UINT(p_row + 5u), ((CLUSTER_UINT(p_row + 6u) & 0xFFFFu) + 1u) * 3u);
}

#endif

#ifdef MODE_MARK

/* SET 2: THE CAMERA PREPASS'S TRIANGLE IDS (scene_forward_clustered.glsl, MODE_VISIBILITY_IDS) */

layout(set = 2, binding = 0, rg32ui) uniform restrict readonly uimage2D visibility_ids;

#endif

#if defined(MODE_CULL) || defined(MODE_CLUSTER) || defined(MODE_PART_CULL)

/* SET 2: THE DEPTH PYRAMID (step 2b) */

layout(set = 2, binding = 0) uniform texture2D depth_pyramid;

layout(set = 2, binding = 1, std140) uniform Occlusion {
	mat4 view_projection; // as the prepass drew (depth corrected, jittered): clip z / w is the depth it wrote
	vec2 pyramid_size; // half the depth buffer's size: level-0 texels per screen (depth_pyramid.glsl's mapping)
	float pyramid_levels;
	float footprint_texels; // the most texels a box covers on the level read, 2 or more; 0: no test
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
	// The finest level where the footprint is at most footprint_texels across. At two, the texels read cover up to four
	// times a square's footprint and more of a tall plant's, and one gap anywhere in them shows the plant; at eight, little
	// more than the footprint itself (Nanite's is under four). Level 0 is a power of two, so every level halves the one
	// below exactly and level k's texel is level 0's >> k.
	float span = max(t1.x - t0.x, t1.y - t0.y);
	int level = clamp(int(ceil(log2(max(span / (occlusion.footprint_texels - 1.0), 1.0)))), 0, int(occlusion.pyramid_levels) - 1);
	ivec2 a = ivec2(t0) >> level;
	ivec2 b = ivec2(t1) >> level;
	for (int y = a.y; y <= b.y; y++) {
		for (int x = a.x; x <= b.x; x++) {
			if (texelFetch(depth_pyramid, ivec2(x, y), level).r <= nearest) {
				return false; // It may show here.
			}
		}
	}
	return true;
}

#endif

// What the run is for: the first cull of a view, the colour pass's re-cull after the prepass, or the two phases of
// the camera's prepass (Haar and Aaltonen 2015; Karis, "Nanite", SIGGRAPH 2021: phase 1 against last frame's
// pyramid, phase 2 re-tests what it hid against the pyramid of phase 1's depth and draws what shows).
#define RUN_FIRST 0u
#define RUN_RECULL 1u
#define RUN_PHASE_2 2u
#define RUN_PHASE_1 3u

layout(push_constant, std430) uniform Params {
	uint job;
	uint command_count;
	uint run;
	uint phase_two_commands; // MODE_FILL in RUN_PHASE_2: where the phase 2 copies of the commands start. MODE_CULL in RUN_RECULL: 1 + where in counters to count what the depth hides, and next to it what has no mark (0: not counted)
	uint visible_filter; // MODE_CULL after the prepass: 1 when this frame's marks are written (step 5j); MODE_PART_SETUP: 1 to leave out shadow views' commands
	uint group_base; // MM_CULL_BATCHED, and MODE_CLUSTER_FILL with MM_CLUSTER_BATCHED: the run's workgroup this dispatch starts at (job: its first entry, command_count: entries); MM_CULL_BASIC: the counters in a part of the counters buffer
	uint group_clusters; // MODE_CLUSTER, MODE_CLUSTER_FILL: command_count lone jobs from job on share a table of this many (0: one job)
	uint parts_shadow_after; // MODE_PART_SETUP, MODE_PART_ARGS of shadow views: the camera's workgroups, of which as many as its first phase took stay free for its second (1: it has none; 0: the camera's pass). One such pass a frame
}
params;

// A record's share in [0, 1) for shadow thinning: from its own position (not its index), so a blade keeps its answer
// when draw blocks move it to another slot or its tile is rebuilt (no shimmer). PCG hash (Jarzynski and Olano 2020).
float thin_rank(vec3 p_origin) {
	uvec3 v = floatBitsToUint(p_origin);
	uint h = v.x * 747796405u + 2891336453u;
	h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
	h = (h >> 22u) ^ h;
	h ^= v.y * 1664525u + 1013904223u;
	h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
	h = (h >> 22u) ^ h;
	h ^= v.z * 22695477u + 1u;
	h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
	h = (h >> 22u) ^ h;
	return float(h >> 8u) * (1.0 / 16777216.0);
}

// RenderForwardClustered::assembly_thin_parts(), bit for bit: the part records kept at a level of detail.
uint assembly_thin_parts(uint word, uint level) {
	uint parts = word & 0xFFFFFFu;
	uint step = word >> 30u;
	if (step == 0u || parts == 0u) {
		return parts;
	}
	uint mul = step == 1u ? 192u : (step == 2u ? 128u : 96u);
	for (uint i = 0u; i < level && parts > 1u; i++) {
		parts = (parts * mul + 255u) >> 8u;
	}
	return parts;
}

// The part records a command's band keeps of each record. Levels count past the surface's shadow-only ones: those thin
// nothing (MeshStorage::parts_thin_level()).
uint assembly_band_parts(uvec4 assembly, uint band) {
	uint lod = assembly.y;
	if (band > 0u) { // The band-th level of assembly.z (multimesh_band_lod()).
		uint levels = assembly.z;
		for (uint b = 1u; b < band; b++) {
			levels &= levels - 1u;
		}
		lod = uint(findLSB(levels));
	}
	uint whole = assembly.w & 0xFFu; // MeshStorage::mesh_surface_get_whole_lod_count()
	return max(assembly_thin_parts(assembly.x, lod > whole ? lod - whole : 0u), 1u);
}

// Where a band's list starts, from the job's list_offset (RenderForwardClustered::_mm_job_band_start()). A record is in
// one band of each view, so a multi-view job's band has room for the records times the views that reach it: 4 bits a band
// in assembly.y. No view reaches the bands others end at, and most cascades span one or two.
uint band_start(Job j, uint p_band) {
	if (j.views == 0u) {
		return p_band * j.count;
	}
	uint views = 0u;
	for (uint b = 0u; b < p_band; b++) {
		views += (j.assembly.y >> (b * 4u)) & 0xFu;
	}
	return views * j.count;
}

void main() {
#ifdef MODE_CULL
#ifdef MM_CULL_BATCHED
	const uint group = params.group_base + gl_WorkGroupID.x;
	uint lo = params.job;
	uint hi = params.job + params.command_count - 1u;
	while (lo < hi) {
		uint mid = (lo + hi + 1u) >> 1u;
		if (batch_entries.data[mid].first_group <= group) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	const BatchEntry entry = batch_entries.data[lo];
	records = RecordsRef(entry.records_address);
	states = StatesRef(entry.states_address);
	Job j = jobs.data[entry.job];
	uint index = (group - entry.first_group) * 64u + gl_LocalInvocationID.x;
	const uint records_size = entry.records_size;
	const uint states_size = entry.states_size;
#else
	Job j = jobs.data[params.job];
	uint index = gl_GlobalInvocationID.x;
#endif
	if (params.run == RUN_PHASE_2) {
		// The records phase 1 hid behind last frame's pyramid, tested again against this frame's.
		if (j.reject_offset == 0xFFFFFFFFu || index >= REJECT_COUNT(j)) {
			return;
		}
		index = lists.data[REJECT_RECORDS(j) + index];
	}
	if (index >= j.count) {
		return;
	}
	uint ofs = j.base + index * j.stride;
#ifdef MM_CULL_BATCHED
	const uint rec_vec4s = j.format_2d != 0u ? 2u : 3u;
	if (ofs + rec_vec4s > records_size) {
		return;
	}
	// Loads by address are not bounds-checked, and a compiler may hoist them above the guards: every index clamped.
	ofs = min(ofs, max(records_size, rec_vec4s) - rec_vec4s);
#endif
	mat4 rec;
	if (j.format_2d != 0u) {
		rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0)));
	} else {
		rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], records.data[ofs + 2u], vec4(0.0, 0.0, 0.0, 1.0)));
	}
	mat4 node = transpose(mat4(j.node[0], j.node[1], j.node[2], vec4(0.0, 0.0, 0.0, 1.0)));
	mat4 m = node * rec;

	// The box in world space (Arvo 1990): centre moved, half extents through |M|.
	const bool is_near = distance(m[3].xyz, j.lod_eye.xyz) < j.near_position.w;
	vec3 half_size = (is_near ? j.near_size.xyz : j.aabb_size.xyz) * 0.5;
	vec3 centre = (m * vec4((is_near ? j.near_position.xyz : j.aabb_position.xyz) + half_size, 1.0)).xyz;
	mat3 am = mat3(abs(m[0].xyz), abs(m[1].xyz), abs(m[2].xyz));
	vec3 extent = am * half_size + vec3(j.aabb_position.w);
	centre.y += (j.aabb_size.w - j.near_size.w) * 0.5; // On ground that heaved or sank.
	extent.y += (j.aabb_size.w + j.near_size.w) * 0.5;

	const uint view_count = j.views == 0u ? 1u : ((j.views >> 24u) & 0xFu);
	for (uint view = 0u; view < view_count; view++) {
		// The view's own bands (pad0 first, pad1 last): the LODs its own job would span from its instance LOD.
		uvec2 view_bands = uvec2(0u, j.lod_bands - 1u);
		float thin_texel = j.shadow_thin.z;
#ifndef MM_CULL_BASIC
		if (j.views != 0u) {
			JobView jv = job_views.data[(j.views & 0xFFFFFFu) + view];
			j.planes = jv.planes;
			j.plane_count = jv.plane_count;
			j.lod_edge = jv.lod_edge;
			j.receiver_mask = jv.receiver_mask;
			view_bands = uvec2(jv.pad0, jv.pad1);
			thin_texel = jv.texel.x;
		}
#endif
		bool visible = true;
		bool hidden = false; // behind this frame's depth too: only counted, by the level it would have drawn
		uint ordered_band = 0xFFFFFFFFu; // an ordered job's band for this record in this view, none when culled
		uint ordered_entry = 0u;
		// The material's instance_state() said it draws nothing this frame (CULL).
		if (j.cull_flags != 0xFFFFFFFFu && STATES_PRESENT && states.data[0].w == j.state_time && states.data[STATE_INDEX(j.cull_flags + index / 4u)][index % 4u] > 0.5) {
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
		// Shadow thinning: a stable share of the blades casts where the texel is wider than a blade; the material widens
		// the kept ones by 1 / p, so the shadow's coverage stays (Cook et al. 2007, stochastic simplification).
		if (visible && j.shadow_thin.x > 0.0 && thin_texel > 0.0) {
			const float keep = clamp(j.shadow_thin.x / thin_texel, j.shadow_thin.y, 1.0);
			if (keep < 1.0 && thin_rank(rec[3].xyz) >= keep) {
				visible = false;
			}
		}
		// Step 5f: in a masked directional cascade, a record whose shadow lands on nothing the camera sees.
		if (visible && j.receiver_mask != 0xFFFFFFFFu && !shadow_received(j.receiver_mask, centre, extent)) {
			visible = false;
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
		// for the colour pass, and in the camera's two-phase prepass culled against last frame's pyramid (phase 1, which
		// lists what it hides) then this frame's (phase 2, which appends what shows after phase 1's records).
		bool opaque_run = (j.flags & 8u) != 0u && params.run != RUN_FIRST && (params.run != RUN_PHASE_1 || j.reject_offset != 0xFFFFFFFFu);
		if (visible && ((j.flags & 1u) != 0u || opaque_run) && occlusion.footprint_texels > 0.5 && occluded(centre, extent)) {
			visible = false;
			if (params.run == RUN_RECULL && params.phase_two_commands != 0u) {
				atomicAdd(counters.data[params.phase_two_commands - 1u], 1u);
			}
			if (params.run == RUN_PHASE_1 && (j.flags & 8u) != 0u && j.reject_offset != 0xFFFFFFFFu) {
				uint r = atomicAdd(REJECT_COUNT(j), 1u);
				lists.data[REJECT_RECORDS(j) + r] = index;
			}
#ifdef MM_CULL_BASIC
			hidden = params.run == RUN_PHASE_2;
#endif
		}
		if (visible || hidden) {
			// The record's LOD, by the test the CPU runs per instance (RenderForwardClustered::_fill_render_list(): the
			// distance to the nearest point of its box, times the multiplier, at least the floor), with the record's own
			// scale on the mesh's error as the instance's scale is. The mesh's own box, not the culling one: that holds
			// the farthest any effect moves a vertex, and every plant within that reach counted as at the camera.
			uint band = 0u;
			if (j.lod_bands > 1u) {
				vec3 lod_half = j.lod_size.xyz * 0.5;
				vec3 lod_centre = (m * vec4(j.lod_position.xyz + lod_half, 1.0)).xyz;
				vec3 gap = max(abs(j.lod_eye.xyz - lod_centre) - am * lod_half, vec3(0.0));
				float rec_scale = max(max(length(rec[0].xyz), length(rec[1].xyz)), length(rec[2].xyz));
				float eff = max(length(gap) * j.lod_eye.w, j.lod_edge[1].w);
				if (j.lod_light.w > 0.0) {
					// A lamp's shadow: or by the lamp's own texel at the record's distance from it.
					vec3 light_gap = max(max((centre - extent) - j.lod_light.xyz, j.lod_light.xyz - (centre + extent)), vec3(0.0));
					eff = max(eff, length(light_gap) * j.lod_light.w);
				}
				eff /= max(rec_scale, 1e-6);
				for (uint b = 1u; b < j.lod_bands; b++) {
					if (eff < j.lod_edge[(b - 1u) >> 2u][(b - 1u) & 3u]) {
						break;
					}
					band = b;
				}
			}
			band = clamp(band, view_bands.x, view_bands.y);
			// Step 5j: after the prepass, a record none of whose triangles a prepass pixel kept draws nothing in the colour
			// or motion pass, whose depth test against the prepass's depth rejects every fragment it would draw (Haar and
			// Aaltonen 2015 and Horizon Forbidden West's foliage prepass: what the prepass shows is all that is shaded).
			const uint empty_band = (j.flags >> 8u) & 0xFu;
			bool kept = empty_band == 0u || band < empty_band;
#ifdef MM_CULL_BASIC
			if (hidden) {
				if (kept) {
					atomicAdd(HIDDEN_COUNT(j.counter + band), 1u);
				}
				kept = false;
			}
#else
			if (params.visible_filter != 0u && j.visible_base != 0xFFFFFFFFu && ((j.flags & 1u) != 0u || params.run == RUN_RECULL)) {
				uint key = j.visible_base + index;
				const bool marked = (visible_marks.data[key >> 5u] & (1u << (key & 31u))) != 0u;
				if (kept && !marked && params.run == RUN_RECULL && params.phase_two_commands != 0u) {
					atomicAdd(counters.data[params.phase_two_commands], 1u);
				}
				kept = kept && marked;
			}
#endif
			if (kept && (j.flags & MM_JOB_ORDERED) != 0u) {
				ordered_band = band;
				ordered_entry = index | (fade << 24u);
			} else if (kept) {
				uint slot = atomicAdd(counters.data[j.counter + band], 1u);
				lists.data[j.list_offset + band_start(j, band) + slot] = index | (j.views != 0u ? view << 22u : 0u) | (fade << 24u);
			}
		}
		if ((j.flags & MM_JOB_ORDERED) != 0u) {
			// Every band's slot of this record, in record order: its entry in its band, a hole in the others. MODE_ORDER
			// closes the holes without moving the order. (An ordered job has one view: shadows are not blended.)
			for (uint b = 0u; b < j.lod_bands; b++) {
				lists.data[j.list_offset + b * j.count + index] = b == ordered_band ? ordered_entry : MM_LIST_HOLE;
			}
		}
	}
#elif defined(MODE_ORDER)
	// One workgroup per ordered job (job: its index): each band's slots, record after record, are
	// compacted in place in that order, a chunk of 64 at a time (stable stream compaction: Billeter, Olsson and Assarsson
	// 2009). Each entry's rank in its chunk is the number of live slots before it; a slot moves only down, into a chunk
	// already read, so the pass needs no second buffer. The band's counter becomes the count kept.
	Job j = jobs.data[params.job];
	const uint slots = j.count;
	const uint lane = gl_LocalInvocationID.x;
	for (uint b = 0u; b < j.lod_bands; b++) {
		const uint base = j.list_offset + b * slots;
		uint kept = 0u; // the same in every lane: the live slots before this chunk
		for (uint c0 = 0u; c0 < slots; c0 += 64u) {
			const uint i = c0 + lane;
			const uint e = i < slots ? lists.data[base + i] : MM_LIST_HOLE;
			order_live[lane] = e != MM_LIST_HOLE ? 1u : 0u;
			memoryBarrierBuffer();
			barrier(); // every lane's load of this chunk lands before any store into it
			uint rank = 0u;
			uint live = 0u;
			for (uint k = 0u; k < 64u; k++) {
				rank += k < lane ? order_live[k] : 0u;
				live += order_live[k];
			}
			if (e != MM_LIST_HOLE) {
				lists.data[base + kept + rank] = e;
			}
			kept += live;
			memoryBarrierBuffer();
			barrier(); // order_live is rewritten by the next chunk
		}
		if (lane == 0u) {
			counters.data[j.counter + b] = kept;
		}
	}
#elif defined(MODE_CLUSTER_SETUP)
	// One workgroup: the running sum of the run's workgroups, 64 entries at a time (job: the first, command_count: how many).
	const uint lane = gl_LocalInvocationID.x;
	uint total = 0u; // the same in every lane
	for (uint c0 = 0u; c0 < params.command_count; c0 += 64u) {
		const uint i = c0 + lane;
		uint items = 0u;
		if (i < params.command_count) {
			const uint job = cluster_batch.entries[params.job + i].job;
			const uint instance_job = cluster_jobs.data[job].instance_job;
			items = cluster_jobs.data[job].cluster_count;
			if (instance_job != 0xFFFFFFFFu) {
				items *= counters.data[jobs.data[instance_job].counter + cluster_jobs.data[job].band];
			}
		}
		const uint groups = (items + 63u) / 64u;
		setup_groups[lane] = groups;
		barrier();
		uint before = 0u;
		uint chunk = 0u;
		for (uint k = 0u; k < 64u; k++) {
			before += k < lane ? setup_groups[k] : 0u;
			chunk += setup_groups[k];
		}
		if (i < params.command_count) {
			cluster_batch.entries[params.job + i].first_group = total + before;
			cluster_batch.entries[params.job + i].items = items;
		}
		total += chunk;
		barrier(); // setup_groups is rewritten by the next chunk
	}
	if (lane == 0u) {
		cluster_batch.args[0] = min(total, CLUSTER_BATCH_ROW);
		cluster_batch.args[1] = (total + CLUSTER_BATCH_ROW - 1u) / CLUSTER_BATCH_ROW;
		cluster_batch.args[2] = min(total, 1u);
		cluster_batch.groups = total;
		cluster_batch.frame_groups = total + (params.job == 0u ? 0u : cluster_batch.frame_groups); // Entry 0 is the first run's.
	}
#elif defined(MODE_CLUSTER)
#ifdef MM_CLUSTER_BATCHED
	const uint group = gl_WorkGroupID.y * CLUSTER_BATCH_ROW + gl_WorkGroupID.x;
	if (group >= cluster_batch.groups) {
		return; // The rest of the last row.
	}
	const ClusterBatchEntry entry = cluster_batch.entries[cluster_batch_entry(params.job, params.command_count, group, false)];
	records = RecordsRef(entry.records_address);
	clusters = ClustersRef(entry.clusters_address);
	clusters_size = clusters.data[3]; // the header's word count
	const uint job = entry.job;
	const uint gid = (group - entry.first_group) * 64u + gl_LocalInvocationID.x;
	if (gid >= entry.items) {
		return;
	}
#else
	uint job = params.job;
	uint gid = gl_GlobalInvocationID.x;
	if (params.group_clusters != 0u) {
		job += gid / params.group_clusters;
		gid %= params.group_clusters;
		if (job >= params.job + params.command_count) {
			return;
		}
	}
#endif
	ClusterJob cj = cluster_jobs.data[job];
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
#ifdef MM_CLUSTER_BATCHED
		const uint rec_vec4s = j.format_2d != 0u ? 2u : 3u;
		ofs = min(ofs, max(entry.records_size, rec_vec4s) - rec_vec4s);
#endif
		mat4 rec;
		if (j.format_2d != 0u) {
			rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], vec4(0.0, 0.0, 1.0, 0.0), vec4(0.0, 0.0, 0.0, 1.0)));
		} else {
			rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], records.data[ofs + 2u], vec4(0.0, 0.0, 0.0, 1.0)));
		}
		m = m * rec;
	}
	uint row = CLUSTER_ROW(ci);
	vec4 sphere = cluster_vec4(row);
	vec3 col_len = vec3(length(m[0].xyz), length(m[1].xyz), length(m[2].xyz));
	float scale = max(max(col_len.x, col_len.y), col_len.z);
	// Cluster LOD (step 5c): drawn when its own group is too coarse for the view and the finer group it came from
	// fine enough (Karis 2021). Both sides of a group boundary read the same group bounds, so the cut has no cracks.
	// The error measure is the one Godot's mesh LOD uses (RendererSceneCull: error over distance x multiplier
	// against the screen threshold), from the main camera in every view, so shadows match what the camera draws, or
	// coarser where a shadow map's own texel hides the difference (cluster_lod_distance()).
	// Step 5c: the bounds and errors of the cluster's own group (FLT_MAX where nothing coarser exists) and of the finer
	// one it was simplified from (none for original triangles).
	uint own_group = CLUSTER_GROUP(CLUSTER_UINT(row + 7u));
	float own_error = uintBitsToFloat(CLUSTER_UINT(own_group + 4u));
	uint finer = CLUSTER_UINT(row + 8u);
	if (own_error < 3.0e38 || finer != 0xFFFFFFFFu) {
		bool finer_fine_enough = false;
		bool self_too_coarse = true;
		if (cj.lod_threshold > 0.0) {
			if (own_error < 3.0e38) {
				vec4 own_sphere = cluster_vec4(own_group);
				self_too_coarse = own_error * scale / cluster_lod_distance(cj, (m * vec4(own_sphere.xyz, 1.0)).xyz, own_sphere.w * scale) > cj.lod_threshold;
			}
			if (finer != 0xFFFFFFFFu) {
				uint finer_group = CLUSTER_GROUP(finer);
				vec4 finer_sphere = cluster_vec4(finer_group);
				finer_fine_enough = uintBitsToFloat(CLUSTER_UINT(finer_group + 4u)) * scale / cluster_lod_distance(cj, (m * vec4(finer_sphere.xyz, 1.0)).xyz, finer_sphere.w * scale) <= cj.lod_threshold;
			}
		}
		if (!self_too_coarse || (finer != 0xFFFFFFFFu && !finer_fine_enough)) {
			return; // Another level of the hierarchy draws this part.
		}
	}
	vec3 centre = (m * vec4(sphere.xyz, 1.0)).xyz;
	float radius = (sphere.w + cj.displacement) * scale + cj.eye.w;
	bool visible = true;
	for (uint p = 0u; p < cj.plane_count; p++) {
		if (dot(cj.planes[p].xyz, centre) - cj.planes[p].w > radius) {
			visible = false;
			break;
		}
	}
	// Backfacing cluster (meshoptimizer's cone, tested from the sphere, without the cone's apex): only for an unmirrored,
	// near uniform scale, where the cone carries over unchanged, and only when nothing moves the vertices (the job leaves
	// the flag off then).
	if (visible && (cj.flags & 1u) != 0u && cj.eye.w == 0.0 && determinant(mat3(m)) > 0.0 && min(min(col_len.x, col_len.y), col_len.z) > scale * 0.99) {
		ivec4 packed_cone = (ivec4(int(CLUSTER_UINT(row + 4u))) << ivec4(24, 16, 8, 0)) >> 24;
		vec4 cone = vec4(packed_cone) / 127.0;
		vec3 to_centre = centre - cj.eye.xyz;
		if (dot(to_centre, mat3(m) * cone.xyz / scale) >= cone.w * length(to_centre) + radius) {
			visible = false;
		}
	}
	bool opaque_run = (cj.flags & 4u) != 0u && params.run != RUN_FIRST && (params.run != RUN_PHASE_1 || cj.drawn_bits != 0xFFFFFFFFu);
	if (visible && ((cj.flags & 2u) != 0u || opaque_run) && occlusion.footprint_texels > 0.5 && occluded(centre, vec3(radius))) {
		visible = false;
	}
	// Two-phase prepass: phase 1 marks the pairs it draws; phase 2 draws the pairs that show now and phase 1 did not
	// (records phase 2 added sit past phase 1's count, their bits clear).
	if ((cj.flags & 4u) != 0u && cj.drawn_bits != 0xFFFFFFFFu) {
		uint bit = slot * cj.cluster_count + ci;
		if (params.run == RUN_PHASE_1 && visible) {
			atomicOr(lists.data[cj.drawn_bits + bit / 32u], 1u << (bit % 32u));
		} else if (params.run == RUN_PHASE_2 && visible && (lists.data[cj.drawn_bits + bit / 32u] & (1u << (bit % 32u))) != 0u) {
			visible = false;
		}
	}
	// Software rasterizer (docs/ideas/software-raster.md; Karis et al., "Nanite", SIGGRAPH 2021 and UE 5.7's
	// per-cluster split): in the camera's prepass a cluster whose triangles are small on screen is rasterized in compute
	// into the 64-bit visibility buffer instead of drawn. Its triangles' mean edge is estimated from the cluster's
	// projected radius (a disc of T triangles: edge ~ r sqrt(2 pi / T)). It must lie wholly in front of the near plane
	// (no clipping in compute) and its box within SW_RASTER_MAX_CLUSTER_RADIUS_PX.
	if (visible && (cj.flags & 16u) != 0u && params.run != RUN_RECULL) {
		float depth = dot(centre - cj.eye.xyz, -cj.planes[0].xyz);
		bool in_front = dot(cj.planes[0].xyz, centre) - cj.planes[0].w < -radius;
		uvec2 range = cluster_range(row);
		float longest_edge = unpackHalf2x16(CLUSTER_UINT(row + 6u)).y; // Mesh units.
		float radius_px = radius * cj.sw_pixel_scale / max(depth, 1e-6);
		float edge_px = radius_px * sqrt(6.2831853 / float(range.y / 3u));
		if ((cj.flags & 32u) != 0u && longest_edge > 0.0) {
			// Nanite's test: the cluster's longest edge, projected at the cluster's nearest depth (conservative).
			edge_px = longest_edge * scale * cj.sw_pixel_scale / max(depth - radius, 1e-6);
		}
		if (in_front && radius_px <= SW_RASTER_MAX_CLUSTER_RADIUS_PX && edge_px <= cj.sw_max_edge) {
			uint at = atomicAdd(sw_list.header[0], 1u);
			if (at < sw_list.header[3]) {
				sw_list.entries[at] = uvec4(job, range, 0u);
				return;
			}
		}
	}
	if (visible) {
		// Counted per cluster, and for a MultiMesh the record's list entry (fade bits too) appended to the cluster's
		// list: MODE_CLUSTER_FILL turns each cluster into one instanced draw over the records it survived in.
		uint k = atomicAdd(cluster_counts.data[cj.counters + ci], 1u);
		if (cj.instance_job != 0xFFFFFFFFu) {
			Job j = jobs.data[cj.instance_job];
			lists.data[cj.cluster_list + ci * cj.record_count + k] = lists.data[j.list_offset + cj.band * j.count + slot];
		}
	}
#elif defined(MODE_CLUSTER_FILL)
#ifdef MM_CLUSTER_BATCHED
	const uint group = params.group_base + gl_WorkGroupID.x;
	const ClusterBatchEntry entry = cluster_batch.entries[cluster_batch_entry(params.job, params.command_count, group, true)];
	clusters = ClustersRef(entry.clusters_address);
	clusters_size = clusters.data[3]; // the header's word count
	const uint job = entry.job;
	const uint ci = (group - entry.first_fill_group) * 64u + gl_LocalInvocationID.x;
#else
	uint job = params.job;
	uint ci = gl_GlobalInvocationID.x;
	if (params.group_clusters != 0u) {
		job += ci / params.group_clusters;
		ci %= params.group_clusters;
		if (job >= params.job + params.command_count) {
			return;
		}
	}
#endif
	ClusterJob cj = cluster_jobs.data[job];
	if (ci >= cj.cluster_count) {
		return;
	}
	uint n = cluster_counts.data[cj.counters + ci];
	if (n == 0u) {
		return;
	}
	uvec2 range = cluster_range(CLUSTER_ROW(ci));
	uint at = cj.command_offset + atomicAdd(cluster_counts.data[cj.count_slot], 1u) * 5u;
	cluster_commands.data[at + 0u] = range.y;
	cluster_commands.data[at + 1u] = n;
	cluster_commands.data[at + 2u] = range.x;
	cluster_commands.data[at + 3u] = 0u;
	// The vertex stage reads its record at the instance job's list offset + gl_InstanceIndex, so the first instance
	// is how far the cluster's own list sits past it.
	// A lone mesh for the visibility resolve (flag 8): the cluster's first triangle (the vertex stage's
	// INSTANCE_FLAGS_CLUSTER_TRIANGLE_BASE). One of a joined draw's lone meshes (flag 64): its place in the draw.
	cluster_commands.data[at + 4u] = cj.instance_job != 0xFFFFFFFFu ? cj.cluster_list + ci * cj.record_count - jobs.data[cj.instance_job].list_offset : ((cj.flags & 64u) != 0u ? cj.cluster_list : ((cj.flags & 8u) != 0u ? range.x / 3u : 0u));
#elif defined(MODE_MARK)
	// Step 5j: one thread per pixel of the prepass's triangle IDs (job, command_count: the size). A GPU-culled record's
	// key rides in y with bit 31 set (scene_forward_clustered.glsl).
	uvec2 px = gl_GlobalInvocationID.xy;
	if (px.x >= params.job || px.y >= params.command_count) {
		return;
	}
	uint y = imageLoad(visibility_ids, ivec2(px)).y;
	if ((y & 0xC0000000u) == 0x80000000u) { // Both bits: the visibility resolve's own, never drawn again.
		uint key = y & 0x7FFFFFFFu;
		uint bit = 1u << (key & 31u);
		if ((visible_marks.data[key >> 5u] & bit) == 0u) {
			atomicOr(visible_marks.data[key >> 5u], bit);
		}
	}
#elif defined(MODE_PART_SETUP) || defined(MODE_PART_ARGS)
	// given holds the pass before until MODE_PART_ARGS writes this one's.
	const uint pass_first = part_ranges.first + part_ranges.given;
	const uint capacity = part_ranges.capacity - min(part_ranges.given, params.parts_shadow_after - min(pass_first, params.parts_shadow_after));
#ifdef MODE_PART_SETUP
	// job: the first command of this dispatch; command_count: one past its last.
	uint c = params.job + gl_GlobalInvocationID.x;
	if (c >= params.command_count) {
		return;
	}
	uint k = command_counters.data[c];
	uvec4 assembly = jobs.data[k / MM_BANDS].assembly;
	if ((assembly.w >> 8u) == 0u) {
		return;
	}
	if (params.visible_filter != 0u && (jobs.data[k / MM_BANDS].flags & 32u) != 0u) {
		return; // Drawn already, and what each drew stays for MODE_FILL.
	}
	PartRange r = PartRange(0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
	uint at = c;
	uint records_kept = counters.data[k];
	uint hidden = 0u;
	if (params.run == RUN_PHASE_2) {
		at = params.phase_two_commands + c;
		r.first_record = PHASE_ONE_COUNT(k);
		records_kept -= r.first_record;
		hidden = part_ranges.ranges[c].first_group != PART_UNCUT ? part_ranges.ranges[c].hidden : 0u;
	}
	r.fresh = records_kept * assembly_band_parts(assembly, k % MM_BANDS);
	r.items = r.fresh + hidden;
	uint groups = (r.items + 63u) / 64u;
	if (groups > 0u) {
		if (params.parts_shadow_after != 0u) {
			atomicAdd(part_ranges.shadow_groups, groups);
		}
		uint first = PART_UNCUT;
		if (groups <= capacity && part_ranges.used < capacity) {
			first = atomicAdd(part_ranges.used, groups);
			for (uint g = first; g < min(first + groups, capacity); g++) {
				lists.data[part_ranges.table_base + g] = first + groups <= capacity ? at : PART_UNCUT;
			}
		}
		r.first_group = first < capacity && first + groups <= capacity ? first : PART_UNCUT;
		atomicAdd(part_ranges.uncut, r.first_group == PART_UNCUT ? r.items : 0u);
	}
	part_ranges.ranges[at] = r;
#else // MODE_PART_ARGS
	// One thread: the workgroups the setup before gave out.
	if (gl_LocalInvocationID.x == 0u) {
		// used is held at the capacity, where the passes of this frame's next phase carry on.
		uint first = pass_first;
		uint used = min(part_ranges.used, capacity);
		part_ranges.first = first;
		part_ranges.used = used;
		part_ranges.given = used - first;
		if (params.parts_shadow_after != 0u && part_ranges.uncut > 0u) {
			part_ranges.shadow_groups_most = max(part_ranges.shadow_groups_most, part_ranges.shadow_groups);
		}
		// In rows: a device may take no more than 65,535 workgroups along one axis.
		part_ranges.args[0] = min(used - first, PART_GROUP_ROW);
		part_ranges.args[1] = (used - first + PART_GROUP_ROW - 1u) / PART_GROUP_ROW;
	}
#endif
#elif defined(MODE_PART_CULL)
	if (gl_LocalInvocationID.x == 0u) {
		part_visible = 0u;
		part_hidden = 0u;
	}
	barrier();
	const uint group = part_ranges.first + gl_WorkGroupID.y * PART_GROUP_ROW + gl_WorkGroupID.x;
	const uint at = group < part_ranges.used ? lists.data[part_ranges.table_base + group] : PART_UNCUT;
	// Every thread goes on to the barriers below; one with nothing to test keeps nothing.
	const bool used = at != PART_UNCUT;
	const PartRange r = part_ranges.ranges[used ? at : 0u];
	const uint item = (group - r.first_group) * 64u + gl_LocalInvocationID.x;
	const bool active_item = used && item < r.items;
	uint raw = 0u;
	bool visible = false;
	bool hide = false;
	if (active_item) {
		const uint c = params.run == RUN_PHASE_2 ? at - params.phase_two_commands : at;
		const uint k = command_counters.data[c];
		const uint band = k % MM_BANDS;
		const uint job = k / MM_BANDS;
		const uvec4 assembly = jobs.data[job].assembly;
		const uint parts = assembly.x & 0xFFFFFFu;
		const uint per = assembly_band_parts(assembly, band);
		const uint band_start = band * jobs.data[job].count;
		// The instance index the draw would have without the list: the band's start x parts, then record x kept + part.
		if (item < r.fresh) {
			raw = band_start * parts + r.first_record * per + item;
		} else {
			const PartRange one = part_ranges.ranges[c];
			raw = lists.data[part_ranges.region_base + (one.first_group + (one.items + 63u) / 64u) * 64u - 1u - (item - r.fresh)];
		}
		const uint rel = raw - band_start * parts;
		const uint index = lists.data[jobs.data[job].list_offset + band_start + rel / per] & 0xFFFFFFu;
		const PartJob pj = part_jobs.data[(assembly.w >> 8u) - 1u];
		const uint stride = jobs.data[job].stride;
		const uint part_stride = (assembly.x >> 24u) & 7u;
		// Loads by address are not bounds-checked: every index clamped (MODE_CULL).
		const uint ofs = min(jobs.data[job].base + index * stride, max(pj.records_size, 3u) - 3u);
		const uint pofs = min((rel % per) * part_stride, max(pj.parts_size, 3u) - 3u);
		RecordsRef records = RecordsRef(pj.records_address);
		RecordsRef part_records = RecordsRef(pj.parts_address);
		const vec4 last = vec4(0.0, 0.0, 0.0, 1.0);
		mat4 rec = transpose(mat4(records.data[ofs + 0u], records.data[ofs + 1u], records.data[ofs + 2u], last));
		mat4 part = transpose(mat4(part_records.data[pofs + 0u], part_records.data[pofs + 1u], part_records.data[pofs + 2u], last));
		mat4 node = transpose(mat4(jobs.data[job].node[0], jobs.data[job].node[1], jobs.data[job].node[2], last));
		mat4 m = node * rec;
		mat4 mp = m * part;
		// A thinned part grows about its own origin (assembly_part_rows()).
		const float grown = sqrt(float(parts) / float(per));
		vec3 rest = (part * vec4(pj.box_centre.xyz * grown, 1.0)).xyz;
		vec3 centre = (m * vec4(rest, 1.0)).xyz;
		bool known = true;
		if (pj.lean.x > 0.0) {
			RecordsRef states = RecordsRef(pj.states_address);
			const uint sofs = min(pj.state_base + index * pj.state_per, max(pj.states_size, 3u) - 3u);
			const vec4 s0 = states.data[sofs + 0u];
			const vec4 s1 = states.data[sofs + 1u];
			const vec4 s2 = states.data[sofs + 2u];
			const float weight = pj.custom_offset != 0xFFFFFFFFu ? part_records.data[min((rel % per) * part_stride + pj.custom_offset, max(pj.parts_size, 1u) - 1u)].x : 1.0;
			const float size = length(m[0].xyz);
			const float part_size = length(part[0].xyz) * grown;
			const float far = pj.lean.z > 0.0 ? 1e6 : length(centre - jobs.data[job].lod_eye.xyz) + length(pj.box_half.xyz) * part_size * size;
			mat3 turn;
			float grow;
			known = part_lean(pj, s0, s1, s2, weight, size, far, turn, grow);
			mat3 posed = turn * mat3(part);
			vec3 half_size = mat3(abs(posed[0]), abs(posed[1]), abs(posed[2])) * (pj.box_half.xyz * grown) + vec3(grow * part_size + 0.003);
			rest = turn * rest;
			// Kept above the ground by the plant's shader.
			const float top = max(rest.y + half_size.y, 0.01);
			const float bottom = rest.y - half_size.y;
			rest.y = 0.5 * (top + bottom);
			half_size.y = 0.5 * (top - bottom);
			centre = (m * vec4(rest * s0.w, 1.0)).xyz - vec3(0.0, s1.z, 0.0);
			m = mat4(m[0] * s0.w, m[1] * s0.w, m[2] * s0.w, m[3]);
			mp = mat4(vec4(m[0].xyz * half_size.x, 0.0), vec4(m[1].xyz * half_size.y, 0.0), vec4(m[2].xyz * half_size.z, 0.0), last);
		}
		const vec3 half_axes = pj.lean.x > 0.0 ? vec3(1.0) : pj.box_half.xyz * grown;
		vec3 extent = mat3(abs(mp[0].xyz), abs(mp[1].xyz), abs(mp[2].xyz)) * half_axes;
		extent += mat3(abs(m[0].xyz), abs(m[1].xyz), abs(m[2].xyz)) * vec3(pj.box_centre.w) + vec3(pj.box_half.w);
		visible = true;
		// Not known: with its record, which was tested with room for any pose.
		const uint plane_count = known ? jobs.data[job].plane_count : 0u;
		for (uint p = 0u; visible && p < plane_count; p++) {
			vec4 pl = jobs.data[job].planes[p];
			visible = dot(pl.xyz, centre) - pl.w <= dot(abs(pl.xyz), extent);
		}
		// A shadow view's part whose shadow lands on nothing the camera sees.
		const uint mask = jobs.data[job].receiver_mask;
		if (visible && known && mask != 0xFFFFFFFFu && !shadow_received(mask, centre, extent)) {
			visible = false;
		}
		// As the records are (MODE_CULL).
		const uint flags = jobs.data[job].flags;
		const bool two_phase = (flags & 8u) != 0u && jobs.data[job].reject_offset != 0xFFFFFFFFu;
		const bool opaque_run = (flags & 8u) != 0u && params.run != RUN_FIRST && (params.run != RUN_PHASE_1 || two_phase);
		if (visible && known && ((flags & 1u) != 0u || opaque_run) && occlusion.footprint_texels > 0.5 && occluded(centre, extent)) {
			visible = false;
			hide = params.run == RUN_PHASE_1 && two_phase;
#ifdef MM_CULL_BASIC
			if (params.run == RUN_PHASE_2) {
				atomicAdd(part_hidden, 1u); // Only counted: nothing tests it again.
			}
#endif
		}
	}
	uint slot = 0u;
	if (visible) {
		slot = atomicAdd(part_visible, 1u);
	} else if (hide) {
		slot = atomicAdd(part_hidden, 1u);
	}
	barrier();
	if (gl_LocalInvocationID.x == 0u && used) {
		part_visible_base = part_visible > 0u ? atomicAdd(part_ranges.ranges[at].visible, part_visible) : 0u;
		part_hidden_base = part_hidden > 0u ? atomicAdd(part_ranges.ranges[at].hidden, part_hidden) : 0u;
		atomicAdd(part_ranges.tested, min(r.items - item, 64u));
		atomicAdd(part_ranges.kept, part_visible);
#ifdef MM_CULL_BASIC
		if (params.run == RUN_PHASE_2) {
			atomicAdd(HIDDEN_PART_COUNT(command_counters.data[at - params.phase_two_commands]), part_hidden);
		}
#endif
	}
	barrier();
	const uint region = part_ranges.region_base + r.first_group * 64u;
	if (visible) {
		lists.data[region + part_visible_base + slot] = raw;
	} else if (hide) {
		lists.data[region + (r.items + 63u) / 64u * 64u - 1u - part_hidden_base - slot] = raw;
	}
#else
	// job: the first command of this dispatch; command_count: one past its last.
	uint c = params.job + gl_GlobalInvocationID.x;
	if (c >= params.command_count) {
		return;
	}
	uint k = command_counters.data[c];
	// A mesh part's command draws each kept record's part records (Job.assembly), as many as its band's level keeps.
	uvec4 assembly = jobs.data[k / 8u].assembly; // a job's counters: job x MM_CULL_MAX_BANDS (8) + band
	uint per = assembly_band_parts(assembly, k % 8u);
#ifdef MM_CULL_BASIC
	if (params.run == RUN_PHASE_1) {
		PHASE_ONE_COUNT(k) = counters.data[k]; // Phase 2 appends after these.
	}
#endif
#ifdef MM_CULL_PARTS
	if ((assembly.w >> 8u) != 0u) {
		// Its parts were tested one by one: draw the list of those that show.
		const bool phase_2 = params.run == RUN_PHASE_2;
		uint at = phase_2 ? params.phase_two_commands + c : c;
		PartRange r = part_ranges.ranges[at];
		uint count = r.visible;
		uint first_instance = PART_LIST_FLAG | (part_ranges.region_base + r.first_group * 64u);
		if (r.first_group == PART_UNCUT) {
			// Did not fit: every part, and in phase 2 every record's again if phase 1 hid parts one by one.
			uint first = phase_2 && part_ranges.ranges[c].first_group == PART_UNCUT ? PHASE_ONE_COUNT(k) : 0u;
			count = (counters.data[k] - first) * per;
			first_instance = (k % 8u) * jobs.data[k / 8u].count * (assembly.x & 0xFFFFFFu) + first * per;
		}
		commands.data[at * 5u + 0u] = commands.data[c * 5u + 0u];
		commands.data[at * 5u + 1u] = count;
		commands.data[at * 5u + 2u] = commands.data[c * 5u + 2u];
		commands.data[at * 5u + 3u] = commands.data[c * 5u + 3u];
		commands.data[at * 5u + 4u] = first_instance;
		return;
	}
#endif
	if (params.run == RUN_PHASE_2) {
		// Phase 2 draws the records appended after phase 1's, by a copy of the command.
		uint first = PHASE_ONE_COUNT(k);
		uint at = (params.phase_two_commands + c) * 5u;
		commands.data[at + 0u] = commands.data[c * 5u + 0u];
		commands.data[at + 1u] = (counters.data[k] - first) * per;
		commands.data[at + 2u] = commands.data[c * 5u + 2u];
		commands.data[at + 3u] = commands.data[c * 5u + 3u];
		commands.data[at + 4u] = commands.data[c * 5u + 4u] + first * per;
		return;
	}
	commands.data[c * 5u + 1u] = counters.data[k] * per;
#endif
}
