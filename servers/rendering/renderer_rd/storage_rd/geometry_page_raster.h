/**************************************************************************/
/*  geometry_page_raster.h                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/

#pragma once

#include "core/math/transform_3d.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shaders/geometry_page_traversal.glsl.gen.h"
#include "servers/rendering/rendering_device.h"

class GeometryStreaming;

namespace RendererRD {

// Raster side of geometry streaming (docs/ideas/geometry-streaming-pool.md, step 4): the camera and shadow views draw
// a streamed surface from its resident pages, Nanite style, instead of its full vertex and index buffers. Per view and
// streamed instance a job runs the resident cut on the GPU (geometry_page_traversal.glsl) and writes the clusters to
// draw into the job's record in the draw buffer, which the mesh shading path's page variant draws by one indirect
// mesh task launch (its task stage culls each listed cluster by frustum, normal cone and depth pyramid, two-phase as
// the meshlet path; its mesh stage reads the page). The traversal's wanted-but-missing groups and the page groups it
// drew come back a frame or two later (asynchronous read-back) as the residency's requests and touches, so the raster
// keeps the pages it draws in the pool, beside the path tracer's cut.
//
// Usage per frame, as RenderForwardClustered's MultiMesh cull (gpu-driven-plants.md): begin_frame() after the
// streaming pump; per view set_view(), then add_job() while the render list fills; dispatch() before the view's
// draws (once for the camera, once for every shadow view together).
class GeometryPageRaster {
public:
	// GPU job (geometry_page_traversal.glsl Job, std430).
	struct Job {
		float transform[12] = {};
		float camera_threshold[4] = {};
		uint32_t table = 0;
		uint32_t row_count = 0;
		uint32_t words_offset = 0;
		uint32_t record = 0;
		uint32_t surface = 0;
		uint32_t flags = 0;
		float z_near = 0.0f;
		float scale = 0.0f;
		uint32_t header_lo = 0;
		uint32_t header_hi = 0;
		uint32_t capacity = 0;
		// MultiMesh copies (docs/ideas/cluster-blas-main.md, "Paged MultiMesh copies"): the view's cull job list, its
		// band counters and the record layout; 0xFFFFFFFF: one instance.
		uint32_t mm_list = 0xFFFFFFFFu;
		float bound[4] = {}; // The surface's bound sphere (table end), model space.
		uint32_t mm_counter = 0;
		uint32_t mm_count = 0;
		uint32_t mm_bands = 0;
		uint32_t mm_base = 0;
		uint32_t mm_stride = 0;
		uint32_t records_lo = 0;
		uint32_t records_hi = 0;
		uint32_t records_size = 0;
		// Rows of the surface's root groups (the table's first rows): the coarsest complete cut, always resident. A
		// MultiMesh copy whose own cut does not fit the record draws these instead, so no copy ever goes missing.
		uint32_t root_rows = 0;
		// Leaf-card rows (from card_first on, MeshStorage::ClusterCards) draw while a card of theirs is still drawn at
		// all: the plant shader shrinks cards by their distance from the main camera, in every view (shadows too).
		float main_eye[3] = {};
		uint32_t card_first = 0;
		uint32_t pad[3] = {};
	};
	static_assert(sizeof(Job) == 192);

	// A MultiMesh's copies in the current view: where the MultiMesh cull (RenderForwardClustered::mm_cull) put its
	// visible records, and the records themselves.
	struct MultiMeshSource {
		uint32_t list_offset = 0; // In words of the cull's list buffer.
		uint32_t counter = 0; // Its first band counter.
		uint32_t count = 0; // Entries per band.
		uint32_t bands = 1;
		uint32_t base = 0; // vec4 of the first record.
		uint32_t stride = 0; // vec4s per record.
		RID records;
		uint32_t records_vec4s = 0;
	};

	static constexpr uint32_t RECORD_HEADER_WORDS = 8; // Task arguments (x, y, z, entry count), header address, pad.
	static constexpr uint32_t ENTRY_WORDS = 4; // Page address, cluster in the page, pad.
	static constexpr uint32_t REQUEST_CAPACITY = 8192;
	// Entries one MultiMesh job may list: its task launch is one workgroup per 32 (Vulkan's guaranteed 65535 in x).
	static constexpr uint32_t MULTIMESH_MAX_ENTRIES = 65535u * 32u;

	struct Stats {
		uint32_t jobs = 0;
		uint32_t rows = 0;
		uint32_t spilled = 0; // Jobs that did not fit this frame (drawn by the vertex path).
		uint32_t multimesh_jobs = 0;
		uint32_t copies = 0; // Visible-list slots the MultiMesh jobs may walk.
		uint32_t overflows = 0; // MultiMesh jobs past their entries (read back this frame).
		uint32_t cut_mismatches = 0; // MultiMesh copies whose block filled to other than its reserved size (read back); always 0.
		uint32_t requests = 0; // Read back this frame.
		uint32_t touches = 0;
		uint32_t tables = 0;
		uint64_t table_bytes = 0;
	};

private:
	struct Table {
		uint32_t offset = 0xFFFFFFFFu; // In words of the table buffer; 0xFFFFFFFF: the surface can't be cut (cached).
		uint32_t row_count = 0;
		uint32_t root_rows = 0; // Leading rows whose own group is a root (error past 1e30, terminal).
		uint32_t card_first = 0; // The first leaf-card row (row_count: none).
		LocalVector<uint32_t> words; // Host copy, for repacking.
		// Entries a copy of a MultiMesh job of it needed at most (read back: the job's need over its copies), 0: none
		// seen. Jobs are sized by it times their list slots, so a change in how many copies are visible does not
		// overflow them again.
		float multimesh_per_copy = 0.0f;
		// Warm-up: a surface's jobs run (and request its pages) from its first job on, but add_job() hands them out
		// only once a few frames have passed with no request read back for it, so its first frames are never coarse
		// stand-ins for groups still loading: the vertex path draws it until then, as for a spilled job. Latched.
		uint32_t first_job_frame = 0;
		uint32_t last_request_frame = 0;
		bool warm = false;
	};

	RenderingDevice *rd = nullptr;
	GeometryPageTraversalShaderRD shader;
	RID shader_version;
	RID shader_rid;
	RID pipeline;

	HashMap<uint32_t, Table> tables; // By GeometryStreaming surface id.
	RID table_buffer;
	uint64_t table_address = 0;
	uint32_t table_capacity = 0; // Words.
	uint32_t table_end = 0;
	uint32_t table_holes = 0;
	bool table_layout_dirty = false;

	RID job_buffer;
	uint32_t job_capacity = 0;
	uint32_t job_needed = 0;
	RID draw_buffer;
	uint64_t draw_address = 0;
	uint32_t draw_capacity = 0; // Words.
	uint32_t draw_needed = 0;
	uint32_t draw_used = 0;
	RID request_buffer;
	RID stamp_buffer;
	uint32_t stamp_capacity = 0; // Residency words covered.
	RID bound_words_buffer;
	RID bound_pool_buffer;
	// MultiMesh jobs: the cull's lists and counters (bindings 7 and 8), the segment list (binding 9).
	RID cull_lists_buffer;
	RID cull_counters_buffer;
	RID bound_cull_lists_buffer;
	RID bound_cull_counters_buffer;
	RID dummy_buffer;
	RID segment_buffer;
	uint32_t segment_capacity = 0; // Segments.
	uint32_t segment_needed = 0; // The most one dispatch needed this frame (the buffer grows to it next frame).
	uint32_t segment_pending = 0; // Of the undispatched MultiMesh jobs.
	RID bound_segment_buffer;
	uint32_t max_slots = 0; // List slots of the undispatched MultiMesh jobs, the largest.
	LocalVector<RID> record_buffers; // Of the undispatched MultiMesh jobs: read by address, declared to the graph.
	RID uniform_set;

	LocalVector<Job> jobs;
	LocalVector<uint8_t> job_ready; // Dispatched: its record is written before any draw that reads it.
	static constexpr uint32_t WARM_FRAMES = 4; // Frames without a request: more than the readback's latency.
	uint32_t first_undispatched = 0;
	uint32_t frame = 0;
	bool requests_reset = false; // The first dispatch of the frame has emptied the request list.
	bool requests_written = false; // Some dispatch wrote it since the last read-back was asked.
	uint32_t max_rows = 0; // Of the undispatched jobs.

	struct View {
		float camera[3] = {};
		float pixel_error = 0.0f;
		float per_pixel = 0.0f;
		float z_near = 0.0f;
		float main_eye[3] = {};
		bool orthogonal = false;
		bool valid = false;
	} view;

	static void _on_requests_read(const PackedByteArray &p_data);
	static GeometryPageRaster *singleton;
	LocalVector<PackedByteArray> readbacks;

	Stats stats;
	Stats last_stats;

	void _layout_tables();
	Table *_get_table(void *p_mesh_surface, uint32_t &r_surface);
	bool _ensure_buffers(GeometryStreaming *p_streaming);

public:
	bool initialize(RenderingDevice *p_rd);
	void finalize();
	bool is_initialized() const { return pipeline.is_valid(); }

	// After GeometryStreaming::process() and begin_frame(): hands last frames' read-backs to the residency, grows the
	// buffers that were short last frame, starts the frame's jobs.
	void begin_frame(GeometryStreaming *p_streaming);
	// The view the next jobs cut for: its camera position (world), the pixel error a group may span (0: full detail) and
	// the error one pixel spans per unit of distance (as RTClusterLodView; orthogonal views compare errors in world
	// units). The threshold is p_per_pixel * (p_pixel_error * quality scale), in that order, so a pool's scaling and a
	// pixel error set to the same product cut alike to the bit (the streaming gate compares exactly that).
	// p_main_eye: the main camera's position, which leaf cards shrink by in every view.
	void set_view(const Vector3 &p_camera, bool p_orthogonal, float p_pixel_error, float p_per_pixel, float p_z_near, const Vector3 &p_main_eye);
	void clear_view() { view.valid = false; }
	bool has_view() const { return view.valid; }
	// A job for the mesh surface's instance in the current view: 1 + its index, 0 when it has no pages to draw by (or no
	// room this frame). p_lod_bias: the instance's, dividing the error allowed.
	uint32_t add_job(void *p_mesh_surface, const Transform3D &p_transform, float p_lod_bias, const MultiMeshSource *p_multimesh = nullptr);
	// Whether the surface has a table the traversal can cut in this view (asks for one the first time: it is placed at
	// the next frame's begin).
	bool prepare_table(void *p_mesh_surface);
	// The MultiMesh cull's list and counter buffers for this frame's MultiMesh jobs (before dispatch()).
	void set_multimesh_buffers(RID p_lists, RID p_counters);
	// The job's record (device address, and the byte offset of its task arguments in the draw buffer), and how many
	// entries it can hold (phase 1 occlusion lists that many).
	uint64_t get_job_record_address(uint32_t p_job) const { return draw_address + uint64_t(jobs[p_job - 1].record) * 4; }
	uint32_t get_job_args_offset(uint32_t p_job) const { return jobs[p_job - 1].record * 4; }
	uint32_t get_job_capacity(uint32_t p_job) const { return jobs[p_job - 1].capacity; }
	RID get_draw_buffer() const { return draw_buffer; }
	// False when the job's traversal never ran (no dispatch since, or buffers missing): draw by the vertex path.
	bool is_job_ready(uint32_t p_job) const { return p_job > 0 && p_job <= job_ready.size() && job_ready[p_job - 1]; }
	// Runs the jobs added since the last dispatch.
	void dispatch(GeometryStreaming *p_streaming);
	void remove_surface(uint32_t p_streaming_surface);
	const Stats &get_last_stats() const { return last_stats; }

	~GeometryPageRaster() { finalize(); }
};

} // namespace RendererRD
