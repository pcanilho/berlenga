#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require

// Raster traversal of streamed geometry (docs/ideas/geometry-streaming-pool.md, step 4; GeometryPageRaster). One job
// per (view, streamed surface instance): every row of the surface's cluster hierarchy is tested by the same resident
// cut as the path tracer's (rt_cluster_cut.h, after Nanite and nvpro vk_lod_clusters): a cluster draws from a
// resident group whose error is past the view's threshold, unless the finer group it was simplified from is wanted and
// resident (all of its page groups: they swap together, so the cut stays crack-free). Wanted groups that are missing
// are requested for the host's residency, and the page groups drawn are touched now and then (LRU ageing). Each job
// writes its record in the draw buffer: mesh task arguments, the fetch header's address and one entry per drawn
// cluster (page address, cluster in the page), which the mesh shading path's page variant draws
// (scene_forward_clustered_mesh_inc.glsl, MESH_PAGES). Per dispatch, in this order (push constant mode):
//   MODE_CLEAR     one thread per job: empty record, header address; the first also empties the request list.
//   MODE_TRAVERSE  one thread per (row, job).
//   MODE_FINISH    one thread per job: task workgroup count from the entries (32 a workgroup).
// MultiMesh copies (docs/ideas/cluster-blas-main.md, "Paged MultiMesh copies") take their records from the
// MultiMesh cull's visible list for the view (multimesh_cull.glsl: frustum, visibility range, thinning already
// applied), between CLEAR and FINISH:
//   MODE_RECORDS   one thread per (list slot, job): the record's prefix of rows (rows are sorted by their own group's
//                  error, largest first, so rows past the prefix are too fine to draw anywhere on the copy) and the
//                  prefix of its leaf-card rows (farthest reach first) as one segment of the segment list; the first
//                  thread of the dispatch also clears its count.
//   MODE_SEGMENTS  one thread: the segment list's indirect workgroup count.
//   MODE_TRAVERSE_MM  one workgroup per segment (indirect), its lanes over the segment's rows: the same cut as
//                  MODE_TRAVERSE with the copy's transform. Entries carry the list slot, which the mesh stage reads
//                  the record through (as the vertex path's culled draws do). A copy's entries are one block of the
//                  record (or its root rows when the block does not fit). MultiMesh records use header word 6 for the
//                  job's copies (MODE_RECORDS) and word 7 for the sum of the copies' settled cuts (the host's sizing).
// The residency words and the pool are read through bindings (not device addresses), so the RenderingDevice graph
// orders the traversal after the frame's page and word uploads, and the draws after the traversal.

#define MODE_CLEAR 0
#define MODE_TRAVERSE 1
#define MODE_FINISH 2
#define MODE_RECORDS 3
#define MODE_SEGMENTS 4
#define MODE_TRAVERSE_MM 5

#define PAGE_BYTES 131072u
#define ROW_WORDS 16u
#define HEADER_WORDS 16u
#define RECORD_ENTRIES 8u // Words before a record's first entry.
#define TOUCH_PERIOD 4u // Frames between two touches of one page group.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

// MODE_TRAVERSE_MM: the copy's cut size now and once its pages are in, whether it got room, where, and entries written
// so far.
shared uint mm_cut;
shared uint mm_settled;
shared uint mm_fits;
shared uint mm_base;
shared uint mm_written;

struct Job {
	vec4 transform[3]; // Rows of the 3 x 4 world-from-model matrix.
	vec4 camera_threshold; // World camera position, error threshold (<= 0: full detail).
	uint table; // The surface's table, in words of the table buffer.
	uint row_count;
	uint words_offset; // The surface's first residency word.
	uint record; // The job's record, in words of the draw buffer.
	uint surface; // GeometryStreaming id, for requests.
	uint flags; // 1: orthogonal view.
	float z_near;
	float scale; // The transform's largest axis scale.
	uint header_lo; // The fetch header's device address.
	uint header_hi;
	uint capacity; // Entries the record holds.
	uint mm_list; // MultiMesh copies: the cull job's list offset (in words of the list buffer); 0xFFFFFFFF: one instance.
	vec4 bound; // The surface's bound sphere (every row's sphere inside it), model space.
	uint mm_counter; // The cull job's first band counter.
	uint mm_count; // List entries per band.
	uint mm_bands;
	uint mm_base; // vec4 of the first record.
	uint mm_stride; // vec4s per record.
	uint records_lo; // The MultiMesh's record buffer address.
	uint records_hi;
	uint records_size; // In vec4s: reads past it are skipped (device addresses have no robust access).
	uint root_rows; // The table's leading rows whose own group is a root: the coarsest complete cut.
	// Leaf-card rows (the table's rows from card_first on; own error: minus the distance, in model units, past which
	// every card of the group has shrunk to nothing) draw while some card of theirs is still drawn: the plant shader
	// shrinks cards by their distance from the main camera, in every view (shadows too).
	float main_eye_x;
	float main_eye_y;
	float main_eye_z;
	uint card_first;
	uint pad0;
	uint pad1;
	uint pad2;
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Tables {
	uint data[];
}
tables;

layout(set = 0, binding = 1, std430) restrict readonly buffer Words {
	uvec2 data[];
}
words;

layout(set = 0, binding = 2, std430) restrict readonly buffer Jobs {
	Job data[];
}
jobs;

layout(set = 0, binding = 3, std430) restrict buffer Draws {
	uint data[];
}
draws;

// [0] count (may run past the capacity), [1-3] unused, then (surface, group, priority bits, kind) entries; kind 0 a
// request, 1 a touch.
layout(set = 0, binding = 4, std430) restrict buffer Requests {
	uint data[];
}
requests;

// Two per residency word: the frame its group was last requested, and last touched.
layout(set = 0, binding = 5, std430) restrict buffer Stamps {
	uint data[];
}
stamps;

layout(set = 0, binding = 6, std430) restrict readonly buffer Pool {
	uint data[];
}
pool;

// The MultiMesh cull's per-view lists and band counters (RenderForwardClustered::mm_cull), for MultiMesh jobs.
layout(set = 0, binding = 7, std430) restrict readonly buffer CullLists {
	uint data[];
}
cull_lists;

layout(set = 0, binding = 8, std430) restrict readonly buffer CullCounters {
	uint data[];
}
cull_counters;

// [0-2] indirect workgroup count of MODE_TRAVERSE_MM, [3] segments appended; then (job, list slot, rows, leaf-card
// rows) segments of 4 words.
layout(set = 0, binding = 9, std430) restrict buffer Segments {
	uint data[];
}
segments;

layout(push_constant, std430) uniform Params {
	uint mode;
	uint first_job;
	uint job_count;
	uint frame; // Never 0.
	uint pool_lo; // The pool buffer's device address.
	uint pool_hi;
	uint reset_requests; // MODE_CLEAR: empty the request list (first dispatch of a frame).
	uint request_capacity;
	uint segment_capacity; // MultiMesh dispatches: segments the list holds.
	uint pad0;
	uint pad1;
	uint pad2;
}
params;

// clang-format off
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer PageWords {
	uint w[];
};
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Records {
	vec4 v[];
};
// clang-format on

bool word_missing(uvec2 p_word) {
	return (p_word.y & 0x80000000u) != 0u;
}

bool all_resident(Job p_job, uint p_first, uint p_count) {
	for (uint i = 0; i < p_count; i++) {
		const uint g = tables.data[p_job.table + p_first + i];
		if (word_missing(words.data[p_job.words_offset + g])) {
			return false;
		}
	}
	return p_count > 0u;
}

// p_t: rows of the world-from-model matrix, p_scale its largest axis scale.
// The cut tests are precise (SPIR-V NoContraction): MODE_TRAVERSE_MM evaluates a row twice, once to size the copy's
// block and once to fill it, and both evaluations must agree to the bit, which a compiler fusing one call site's
// multiply-adds and not the other's would break (GLSL 4.60, 4.7.1 "precise").
float seen_error(Job p_job, vec4 p_t[3], float p_scale, vec4 p_sphere, float p_error) {
	if (!(p_error < 1e30)) {
		return 3.0e38; // A terminal group: never coarser.
	}
	if ((p_job.flags & 1u) != 0u) {
		precise float seen = p_error * p_scale;
		return seen;
	}
	const vec4 c = vec4(p_sphere.xyz, 1.0);
	precise vec3 center = vec3(dot(p_t[0], c), dot(p_t[1], c), dot(p_t[2], c));
	precise float distance = max(length(center - p_job.camera_threshold.xyz) - p_sphere.w * p_scale, p_job.z_near);
	precise float seen = p_error * p_scale / distance;
	return seen;
}

// A MultiMesh copy's world-from-model rows (the node's times the record's) and largest axis scale; false when its
// record lies past the buffer.
bool copy_transform(Job p_job, uint p_record, out vec4 r_t[3], out float r_scale) {
	const uint ofs = p_job.mm_base + p_record * p_job.mm_stride;
	if (ofs + 3u > p_job.records_size) {
		return false;
	}
	Records records = Records(uvec2(p_job.records_lo, p_job.records_hi));
	const mat4 node = transpose(mat4(p_job.transform[0], p_job.transform[1], p_job.transform[2], vec4(0.0, 0.0, 0.0, 1.0)));
	const mat4 rec = transpose(mat4(records.v[ofs + 0u], records.v[ofs + 1u], records.v[ofs + 2u], vec4(0.0, 0.0, 0.0, 1.0)));
	const mat4 m = transpose(node * rec);
	r_t[0] = m[0];
	r_t[1] = m[1];
	r_t[2] = m[2];
	const mat3 basis = mat3(node * rec);
	r_scale = max(max(length(basis[0]), length(basis[1])), length(basis[2]));
	return true;
}

void append(uint p_surface, uint p_group, float p_priority, uint p_kind) {
	const uint entry = atomicAdd(requests.data[0], 1u);
	if (entry < params.request_capacity) {
		const uint base = 4u + entry * 4u;
		requests.data[base + 0] = p_surface;
		requests.data[base + 1] = p_group;
		requests.data[base + 2] = floatBitsToUint(p_priority);
		requests.data[base + 3] = p_kind;
	}
}

// A page's word (pool page: its address with the group's index in the page in the low bits; root page: the base in the
// low 48 bits, the index above) to the page's base address and the group's first cluster in the page.
uvec3 locate(uvec2 p_word, uint p_local_cluster) {
	uvec2 base;
	uint local;
	uint first_cluster;
	if ((p_word.y & 0x40000000u) != 0u) {
		base = uvec2(p_word.x, p_word.y & 0xFFFFu);
		local = (p_word.y >> 16u) & 0x3FFFu;
		PageWords page = PageWords(base);
		const uint groups_offset = page.w[6];
		first_cluster = page.w[(groups_offset >> 2u) + local * 4u + 1u];
	} else {
		base = uvec2(p_word.x & ~(PAGE_BYTES - 1u), p_word.y);
		local = p_word.x & (PAGE_BYTES - 1u);
		// The pool's binding, so the graph sees this read: the page's offset in the pool (< 4 GB).
		const uint page_word = (base.x - params.pool_lo) >> 2u;
		const uint groups_offset = pool.data[page_word + 6u];
		first_cluster = pool.data[page_word + (groups_offset >> 2u) + local * 4u + 1u];
	}
	return uvec3(base, first_cluster + p_local_cluster);
}

// Whether a leaf-card row's group (own sphere p_sphere, own error p_error < 0) still holds a card the shader draws:
// its nearest point is nearer the main camera than the distance its cards are gone at (plant_pose(): a card shrinks
// to its pivot past floor(len) x 0.001 x 935 / 4 x 1.1 / rank, scaled with the copy). r_ratio: how far inside.
bool card_wanted(Job p_job, vec4 p_t[3], float p_scale, vec4 p_sphere, float p_error, out float r_ratio) {
	const vec4 c = vec4(p_sphere.xyz, 1.0);
	precise vec3 center = vec3(dot(p_t[0], c), dot(p_t[1], c), dot(p_t[2], c)); // Precise: see seen_error().
	precise float distance = max(length(center - vec3(p_job.main_eye_x, p_job.main_eye_y, p_job.main_eye_z)) - p_sphere.w * p_scale, 0.0);
	precise float gone = -p_error * max(p_scale, 0.0);
	r_ratio = gone / max(distance, p_job.z_near);
	return distance < gone;
}

// The cut for row p_k of the job's surface, placed by p_t (p_scale): true when the row's cluster draws, that is when its
// own group is resident and coarse enough and the finer group it came from is not both wanted and resident. With
// p_effects the wanted, missing finer groups are requested and the drawn page group is touched now and then.
bool row_draws(Job job, vec4 p_t[3], float p_scale, uint k, bool p_effects) {
	const uint r = job.table + HEADER_WORDS + k * ROW_WORDS;
	const vec4 self_sphere = vec4(uintBitsToFloat(tables.data[r + 0]), uintBitsToFloat(tables.data[r + 1]), uintBitsToFloat(tables.data[r + 2]), uintBitsToFloat(tables.data[r + 3]));
	const float self_error = uintBitsToFloat(tables.data[r + 4]);
	const vec4 refined_sphere = vec4(uintBitsToFloat(tables.data[r + 5]), uintBitsToFloat(tables.data[r + 6]), uintBitsToFloat(tables.data[r + 7]), uintBitsToFloat(tables.data[r + 8]));
	const float refined_error = uintBitsToFloat(tables.data[r + 9]);
	const uint self_first = tables.data[r + 10];
	const uint self_count = tables.data[r + 11];
	const uint refined_first = tables.data[r + 12];
	const uint refined_count = tables.data[r + 13];

	const float threshold = job.camera_threshold.w;
	const bool full_detail = threshold <= 0.0 || p_scale <= 0.0;
	if (self_error < 0.0) {
		// A leaf-card row: no finer group, no coarser stand-in (the stems' hierarchy holds no cards); it draws while
		// its cards do, and its own groups are requested then.
		float ratio;
		if (!card_wanted(job, p_t, p_scale, self_sphere, self_error, ratio)) {
			return false;
		}
		if (!all_resident(job, self_first, self_count)) {
			if (p_effects) {
				for (uint i = 0; i < self_count; i++) {
					const uint g = tables.data[job.table + self_first + i];
					const uint stamp = 2u * (job.words_offset + g);
					if (word_missing(words.data[job.words_offset + g]) && atomicExchange(stamps.data[stamp], params.frame) != params.frame) {
						append(job.surface, g, clamp(ratio, 1.0, 1e6), 0u);
					}
				}
			}
			return false;
		}
	} else if (!all_resident(job, self_first, self_count)) {
		return false; // Not here.
	}
	if (!full_detail && self_error >= 0.0 && !(seen_error(job, p_t, p_scale, self_sphere, self_error) > threshold)) {
		return false; // A coarser stand-in draws.
	}
	if (refined_count > 0u) {
		precise float want = full_detail ? 1e6 : seen_error(job, p_t, p_scale, refined_sphere, refined_error) / threshold;
		if (want > 1.0) {
			if (all_resident(job, refined_first, refined_count)) {
				return false; // The finer group draws instead.
			}
			if (p_effects) {
				for (uint i = 0; i < refined_count; i++) {
					const uint g = tables.data[job.table + refined_first + i];
					const uint stamp = 2u * (job.words_offset + g);
					if (word_missing(words.data[job.words_offset + g]) && atomicExchange(stamps.data[stamp], params.frame) != params.frame) {
						append(job.surface, g, min(want, 1e6), 0u);
					}
				}
			}
		}
	}
	if (p_effects) {
		// Touch the page group drawn, at most every TOUCH_PERIOD frames (the first row of the group to get there).
		const uint page_group = tables.data[r + 14];
		const uint stamp = 2u * (job.words_offset + page_group) + 1u;
		const uint old = stamps.data[stamp];
		if (params.frame - old >= TOUCH_PERIOD && atomicCompSwap(stamps.data[stamp], old, params.frame) == old) {
			append(job.surface, page_group, 1.0, 1u);
		}
	}
	return true;
}

// Whether row p_k's cluster is in the cut the copy will draw once every group it wants is resident: its own group
// coarse enough and no finer group wanted. Residency does not enter, so the room this needs is known while the pages
// still load (the cut drawn meanwhile, of coarser stand-ins, is not larger: a group stands for its finer ones with
// fewer clusters).
bool row_settled(Job job, vec4 p_t[3], float p_scale, uint k) {
	const uint r = job.table + HEADER_WORDS + k * ROW_WORDS;
	const uint refined_count = tables.data[r + 13];
	const float threshold = job.camera_threshold.w;
	const vec4 self_sphere = vec4(uintBitsToFloat(tables.data[r + 0]), uintBitsToFloat(tables.data[r + 1]), uintBitsToFloat(tables.data[r + 2]), uintBitsToFloat(tables.data[r + 3]));
	const float self_error = uintBitsToFloat(tables.data[r + 4]);
	if (self_error < 0.0) {
		float ratio;
		return card_wanted(job, p_t, p_scale, self_sphere, self_error, ratio);
	}
	if (threshold <= 0.0 || p_scale <= 0.0) {
		return refined_count == 0u;
	}
	if (!(seen_error(job, p_t, p_scale, self_sphere, self_error) > threshold)) {
		return false;
	}
	if (refined_count == 0u) {
		return true;
	}
	const vec4 refined_sphere = vec4(uintBitsToFloat(tables.data[r + 5]), uintBitsToFloat(tables.data[r + 6]), uintBitsToFloat(tables.data[r + 7]), uintBitsToFloat(tables.data[r + 8]));
	return !(seen_error(job, p_t, p_scale, refined_sphere, uintBitsToFloat(tables.data[r + 9])) / threshold > 1.0);
}

// Row p_k's cluster as entry p_entry of the job's record (p_slot: the entry's fourth word, a MultiMesh copy's list
// slot).
void write_entry(Job job, uint k, uint p_slot, uint p_entry) {
	const uint r = job.table + HEADER_WORDS + k * ROW_WORDS;
	const uint page_group = tables.data[r + 14];
	const uint local_cluster = tables.data[r + 15];
	const uvec3 located = locate(words.data[job.words_offset + page_group], local_cluster);
	const uint e = job.record + RECORD_ENTRIES + p_entry * 4u;
	draws.data[e + 0] = located.x;
	draws.data[e + 1] = located.y;
	draws.data[e + 2] = located.z;
	draws.data[e + 3] = p_slot;
}

// An entry that draws nothing (page address 0): the draw's task stage skips it.
void write_empty_entry(Job job, uint p_slot, uint p_entry) {
	const uint e = job.record + RECORD_ENTRIES + p_entry * 4u;
	draws.data[e + 0] = 0u;
	draws.data[e + 1] = 0u;
	draws.data[e + 2] = 0u;
	draws.data[e + 3] = p_slot;
}

// One instance: every row is one thread, and the record holds every row (capacity = row count).
void traverse_row(Job job, vec4 p_t[3], float p_scale, uint k, uint p_slot) {
	if (!row_draws(job, p_t, p_scale, k, true)) {
		return;
	}
	const uint entry = atomicAdd(draws.data[job.record + 3], 1u);
	if (entry < job.capacity) {
		write_entry(job, k, p_slot, entry);
	}
}

// Rows of the job's surface that can draw on a copy whose nearest point is p_distance away (largest error first: a
// row draws only while its own group's error, seen from its own sphere, is past the threshold, and no row's sphere is
// nearer than the surface's bound sphere). Leaf-card rows are not among them (card_prefix()).
uint row_prefix(Job p_job, float p_scale, float p_distance) {
	const uint pixel_rows = min(p_job.card_first, p_job.row_count);
	const float threshold = p_job.camera_threshold.w;
	if (threshold <= 0.0 || p_scale <= 0.0) {
		return pixel_rows;
	}
	// Rows draw while error x scale / distance > threshold.
	const float limit = (p_job.flags & 1u) != 0u ? threshold / p_scale : threshold * max(p_distance, p_job.z_near) / p_scale;
	uint lo = 0u;
	uint hi = pixel_rows;
	while (lo < hi) {
		const uint mid = (lo + hi) >> 1u;
		const float error = uintBitsToFloat(tables.data[p_job.table + HEADER_WORDS + mid * ROW_WORDS + 4u]);
		if (!(error < 1e30) || error > limit) {
			lo = mid + 1u;
		} else {
			hi = mid;
		}
	}
	return lo;
}

// Leaf-card rows that can draw on a copy whose nearest point is p_distance from the main camera (farthest reach first:
// a card row draws only while that distance is under its reach, card_wanted()).
uint card_prefix(Job p_job, float p_scale, float p_distance) {
	const uint first = min(p_job.card_first, p_job.row_count);
	uint lo = first;
	uint hi = p_job.row_count;
	while (lo < hi) {
		const uint mid = (lo + hi) >> 1u;
		const float error = uintBitsToFloat(tables.data[p_job.table + HEADER_WORDS + mid * ROW_WORDS + 4u]);
		if (-error * p_scale > p_distance) {
			lo = mid + 1u;
		} else {
			hi = mid;
		}
	}
	return lo - first;
}

void main() {
	if (params.mode == MODE_CLEAR || params.mode == MODE_FINISH) {
		const uint j = gl_GlobalInvocationID.x;
		if (params.mode == MODE_CLEAR && j == 0u && params.reset_requests != 0u) {
			requests.data[0] = 0u;
		}
		if (params.mode == MODE_CLEAR && j == 0u) {
			segments.data[0] = 0u;
			segments.data[1] = 1u;
			segments.data[2] = 1u;
			segments.data[3] = 0u;
		}
		if (j >= params.job_count) {
			return;
		}
		const Job job = jobs.data[params.first_job + j];
		if (params.mode == MODE_CLEAR) {
			draws.data[job.record + 0] = 0u;
			draws.data[job.record + 1] = 1u;
			draws.data[job.record + 2] = 1u;
			draws.data[job.record + 3] = 0u;
			draws.data[job.record + 4] = job.header_lo;
			draws.data[job.record + 5] = job.header_hi;
			draws.data[job.record + 6] = 0u;
			draws.data[job.record + 7] = 0u;
		} else {
			// MultiMesh jobs: every copy's settled cut (word 7), whether it got room or drew its roots.
			const uint wanted = job.mm_list != 0xFFFFFFFFu ? draws.data[job.record + 7] : draws.data[job.record + 3];
			const uint count = min(draws.data[job.record + 3], job.capacity);
			// MultiMesh: the room every copy's own cut needs next to the roots kept for each.
			const uint need = job.mm_list != 0xFFFFFFFFu ? wanted + min(job.root_rows, job.row_count) * draws.data[job.record + 6] : wanted;
			if (need > job.capacity) {
				// A MultiMesh job past its room: the host sizes the surface's next records from this, per copy (kind 2,
				// the copies in the priority word). The copies that did not fit drew their root cut this frame.
				append(job.surface, need, float(max(draws.data[job.record + 6], 1u)), 2u);
			}
			draws.data[job.record + 3] = count;
			draws.data[job.record + 0] = (count + 31u) / 32u;
		}
		return;
	}

	if (params.mode == MODE_RECORDS) {
		const uint j = gl_GlobalInvocationID.y;
		const uint slot = gl_GlobalInvocationID.x;
		if (j >= params.job_count) {
			return;
		}
		const Job job = jobs.data[params.first_job + j];
		if (job.mm_list == 0xFFFFFFFFu || slot >= job.mm_count * job.mm_bands) {
			return;
		}
		const uint band = slot / max(job.mm_count, 1u);
		if (slot - band * job.mm_count >= cull_counters.data[job.mm_counter + band]) {
			return; // Past the records that survived into this band.
		}
		const uint record = cull_lists.data[job.mm_list + slot] & 0xFFFFFFu;
		vec4 t[3];
		float scale;
		if (!copy_transform(job, record, t, scale)) {
			return;
		}
		const vec4 c = vec4(job.bound.xyz, 1.0);
		const vec3 center = vec3(dot(t[0], c), dot(t[1], c), dot(t[2], c));
		const uint rows = row_prefix(job, scale, length(center - job.camera_threshold.xyz) - job.bound.w * scale);
		const uint cards = card_prefix(job, scale, max(length(center - vec3(job.main_eye_x, job.main_eye_y, job.main_eye_z)) - job.bound.w * scale, 0.0));
		if (rows + cards == 0u) {
			return;
		}
		const uint s = atomicAdd(segments.data[3], 1u);
		if (s < params.segment_capacity) {
			atomicAdd(draws.data[job.record + 6], 1u); // The job's copies, each with room kept for its roots.
			segments.data[4u + s * 4u + 0u] = params.first_job + j;
			segments.data[4u + s * 4u + 1u] = slot;
			segments.data[4u + s * 4u + 2u] = rows;
			segments.data[4u + s * 4u + 3u] = cards;
		}
		return;
	}

	if (params.mode == MODE_SEGMENTS) {
		if (gl_GlobalInvocationID.x == 0u) {
			segments.data[0] = min(segments.data[3], params.segment_capacity);
		}
		return;
	}

	if (params.mode == MODE_TRAVERSE_MM) {
		const uint s = gl_WorkGroupID.x;
		if (s >= min(segments.data[3], params.segment_capacity)) {
			return;
		}
		const Job job = jobs.data[segments.data[4u + s * 4u + 0u]];
		const uint slot = segments.data[4u + s * 4u + 1u];
		const uint rows = min(segments.data[4u + s * 4u + 2u], job.row_count);
		// The pixel rows' prefix, then the leaf-card rows' (from card_first): one index range over both.
		const uint card_first = min(job.card_first, job.row_count);
		const uint walk = rows + min(segments.data[4u + s * 4u + 3u], job.row_count - card_first);
		const uint record = cull_lists.data[job.mm_list + slot] & 0xFFFFFFu;
		vec4 t[3];
		float scale;
		if (!copy_transform(job, record, t, scale)) {
			return;
		}
		// A copy's cut takes its room in the record as one block, so a copy draws whole or not at all, and room is
		// kept for every copy's root cut (the job's root rows: always resident, complete, the coarsest). A copy
		// whose cut does not fit the room left above those draws its roots instead and still requests what its cut
		// wants, so it refines once the host has grown the record from the reported need (record word 7). Nanite
		// keeps its root pages resident for the same reason: some cut of everything always draws.
		// The host sizes the next records from the settled cuts (word 7), not from what draws while pages load, so the
		// room is there before the pages are: the roots stand in only on a sudden jump of the view.
		if (gl_LocalInvocationIndex == 0u) {
			mm_cut = 0u;
			mm_settled = 0u;
			mm_written = 0u;
		}
		barrier();
		uint mine = 0u;
		uint settled = 0u;
		for (uint i = gl_LocalInvocationIndex; i < walk; i += 64u) {
			const uint k = i < rows ? i : card_first + (i - rows);
			mine += row_draws(job, t, scale, k, false) ? 1u : 0u;
			settled += row_settled(job, t, scale, k) ? 1u : 0u;
		}
		atomicAdd(mm_cut, mine);
		atomicAdd(mm_settled, settled);
		barrier();
		if (gl_LocalInvocationIndex == 0u) {
			const uint cut = mm_cut;
			atomicAdd(draws.data[job.record + 7], max(cut, mm_settled));
			const uint roots = min(job.root_rows, job.row_count);
			const uint reserved = roots * draws.data[job.record + 6]; // Every copy's roots (MODE_RECORDS counted them).
			const uint limit = job.capacity > reserved ? job.capacity - reserved : 0u;
			mm_fits = 0u;
			mm_base = 0xFFFFFFFFu;
			uint old = draws.data[job.record + 3];
			while (old + cut <= limit) {
				const uint seen = atomicCompSwap(draws.data[job.record + 3], old, old + cut);
				if (seen == old) {
					mm_fits = 1u;
					mm_base = old;
					break;
				}
				old = seen;
			}
			if (mm_fits == 0u && roots > 0u) {
				// Main cuts stop at the limit, and roots take at most the reserved room: this always fits.
				const uint base = atomicAdd(draws.data[job.record + 3], roots);
				mm_base = base + roots <= job.capacity ? base : 0xFFFFFFFFu;
			}
		}
		barrier();
		const bool fits = mm_fits != 0u;
		const uint base = mm_base;
		const uint cut = mm_cut;
		for (uint i = gl_LocalInvocationIndex; i < walk; i += 64u) {
			const uint k = i < rows ? i : card_first + (i - rows);
			if (row_draws(job, t, scale, k, true) && fits) {
				// The block holds cut entries: never one past it (that is the next copy's block, or past the last,
				// the next record's header and its task arguments).
				const uint written = atomicAdd(mm_written, 1u);
				if (written < cut) {
					write_entry(job, k, slot, base + written);
				}
			}
		}
		if (fits) {
			// The two walks agree (precise tests); should they not, the block's unwritten tail is marked empty, so
			// the draw never reads the entries an earlier frame left there, and the copy is reported (kind 3).
			barrier();
			const uint written = mm_written;
			for (uint w = written + gl_LocalInvocationIndex; w < cut; w += 64u) {
				write_empty_entry(job, slot, base + w);
			}
			if (gl_LocalInvocationIndex == 0u && written != cut) {
				append(job.surface, written, float(cut), 3u);
			}
		}
		if (!fits && base != 0xFFFFFFFFu) {
			for (uint k = gl_LocalInvocationIndex; k < min(job.root_rows, job.row_count); k += 64u) {
				write_entry(job, k, slot, base + k);
			}
		}
		return;
	}

	const uint j = gl_GlobalInvocationID.y;
	const uint k = gl_GlobalInvocationID.x;
	if (j >= params.job_count) {
		return;
	}
	const Job job = jobs.data[params.first_job + j];
	if (job.mm_list != 0xFFFFFFFFu || k >= job.row_count) {
		return; // MultiMesh jobs walk their copies' segments (MODE_TRAVERSE_MM).
	}
	vec4 t[3] = vec4[3](job.transform[0], job.transform[1], job.transform[2]);
	traverse_row(job, t, job.scale, k, 0u);
}
