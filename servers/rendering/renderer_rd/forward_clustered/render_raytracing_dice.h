/**************************************************************************/
/*  render_raytracing_dice.h                                              */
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

#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing.h"
#include "servers/rendering/renderer_rd/shaders/raytracing/raytracing_dice.glsl.gen.h"

namespace RendererSceneRenderImplementation {

// Tessellated displacement (docs/ideas/tessellated-displacement.md): dices the surfaces whose material writes
// DISPLACEMENT into dice meshes every frame. The path tracer captures them (RenderRaytracing) and raster draws them
// (RenderForwardClusteredPT), so it is owned by the renderer, apart from the path tracer.
class RTDisplacementDicer {
public:
	// Tessellated displacement (render_raytracing_dice.cpp, docs/ideas/tessellated-displacement.md): a displacing
	// surface's capture is of its dice mesh, rewritten every frame by the dice compute pass.
	struct DiceKey {
		const void *surf = nullptr; // Surface cache.
		uint32_t record = UINT32_MAX; // Drawn MultiMesh record, UINT32_MAX for a mesh surface.
		bool operator==(const DiceKey &p_other) const { return surf == p_other.surf && record == p_other.record; }
		uint32_t hash() const { return hash_fmix32(hash_murmur3_one_32(record, hash_murmur3_one_64(uint64_t(uintptr_t(surf))))); }
	};
	struct DiceJob {
		uint32_t first_instance = 0; // The capture draw's first instance: the record, for a MultiMesh record.
		void *source_surface = nullptr; // The mesh surface diced.
		uint64_t source_counter = 0; // Its RT invalidation counter when the job was made.
		RID mesh; // The dice mesh: one surface in the source's attribute layout, uncompressed, 32 or 16-bit indices.
		void *surface = nullptr;
		uint32_t base_triangles = 0;
		uint32_t extra_vertices = 0; // Capacity past the base region (a copy of every base triangle).
		uint32_t extra_triangles = 0;
		uint32_t vertex_capacity = 0;
		uint32_t index_bytes = 0;
		RID rows; // Source and dice mesh geometry rows.
		RID params;
		RID counters; // Counters, then the emit pass's indirect dispatch and the capture draw's indirect arguments.
		RID records; // Sub-triangle records of split triangles.
		RID triangle_bases; // Each dice mesh triangle's base triangle (uint32).
		RID uniform_sets[8];
		// Cluster templates (displacement_clusters; 0 entries without): the dice passes' cluster list, and the path
		// tracer's instantiation of it into a cluster BLAS (get_cluster_blas()).
		uint32_t cluster_capacity = 0;
		RID cluster_list;
		RID cluster_records; // Count, bottom-level record, then instantiation records (raytracing_dice.glsl).
		RID clas_addresses;
		RID clas_storage; // Implicit block of the instantiation.
		RID blas_storage;
		RID blas; // View of the cluster BLAS in blas_storage.
		uint64_t blas_address = 0;
		uint64_t cluster_frame = UINT64_MAX; // Frame its records were last written for flush_clusters().
		Transform3D transform; // Mesh to world, as captured this frame.
		float fade_distance = 0.0f; // _dice_fade_distance() this frame.
		float bound = 0.0f; // _dice_bound() this frame.
		uint64_t last_frame = 0;
		uint64_t dice_frame = UINT64_MAX; // Frame it was last diced (dispatch_dicing()).
		bool stats_requested = false; // The pending read-back holds its need.
		uint32_t stats_slot = UINT32_MAX; // Its need's slot in dice_stats.
		uint32_t needed = UINT32_MAX; // Triangles its split triangles last needed at the dice rate; UINT32_MAX unknown.
		uint32_t small_frames = 0; // Frames in a row it needed under a quarter of its capacity.
	};
	HashMap<DiceKey, DiceJob> dice_jobs;
	float dice_view_px = 0.0f; // _dice_pixels_per_unit of the view whose captures are prepared.
	bool dice_view_orthogonal = false;
	Vector3 dice_view_camera;
	float dice_view_off_view[5] = {}; // get_view_off_view().
	float dice_fade_start = 0.0f; // displacement_fade_start_pixels and _end_pixels, read by set_view().
	float dice_fade_end = 0.0f;
	// Records of the merged MultiMesh surface p_surf to dice on their own this view, nearest need first.
	void _dice_select_records(const void *p_surf, const RTInstanceSource &p_source, const Transform3D &p_node, LocalVector<uint32_t> &r_records) const;
	struct DiceShader {
		enum Mode {
			MODE_COUNT,
			MODE_SCALE,
			MODE_SPLIT,
			MODE_SPLIT_ARGS,
			MODE_EMIT,
			MODE_CLUSTER_BASE,
			MODE_ARGS,
			MODE_CLUSTER_RECORDS, // Run by get_cluster_blas(), after the dicing.
			MODE_MAX,
		};
		RaytracingDiceShaderRD shader;
		RID version;
		RID version_shader[MODE_MAX];
		RID pipeline[MODE_MAX];
	} dice_shader;
	RID dice_table; // RTTessTable: configs, packed vertices, packed triangles.
	RID dice_stats; // Per job: triangles needed at the dice rate, read back to size dice meshes.
	LocalVector<uint32_t> dice_free_slots;
	bool dice_stats_pending = false;
	uint64_t dice_stats_frame = 0;
	uint64_t dice_dispatch_frame = UINT64_MAX; // Last frame that diced.
	void _dice_request_stats(uint64_t p_frame);
	uint64_t dice_desired_current = 0; // Capacities wanted by this view's jobs so far.
	uint64_t dice_desired_previous = 0; // The last view's total.
	uint64_t dice_capacity_current = 0; // Triangles (base and extra) this view's dice meshes hold so far (bounded by the budget).
	// Rate controller (NVIDIA vk_forest_ray_tracing, TerrainVk::applyTessellationRateAdaptation): the dice rate is
	// displacement_dice_rate times dice_rate_scale, which holds while the triangles the dicing needs stay within 60-90%
	// of displacement_triangle_budget and settles back to 70-80% at most 1% a frame once they leave it (x1.3 past 95%).
	float dice_rate_scale = 1.0f;
	bool dice_rate_settling = false;
	uint64_t dice_stats_needed = UINT64_MAX; // Total the last read-back held; UINT64_MAX until one comes back.
	float dice_stats_scale = 1.0f; // dice_rate_scale of the frame that read-back counted.
	float dice_request_scale = 1.0f; // dice_rate_scale of the frame whose needs the pending read-back holds.
	bool dice_rate_log = false; // BERLENGA_DICE_RATE_STATS: one line per rate change and per read-back of the needs.
	void _dice_update_rate();
	static void _on_dice_stats_read(const PackedByteArray &p_data);
	uint32_t dice_table_vertex_base = 0;
	uint32_t dice_table_triangle_base = 0;
	bool dice_initialized = false;
	bool dice_available = false;

	// Cluster templates of the table's patterns (docs/ideas/tessellated-displacement.md, "Step 3b").
	bool clusters_wanted = false; // displacement_clusters on a device with Vulkan's cluster records.
	bool templates_failed = false;
	bool cluster_check = false; // BERLENGA_DICE_CLUSTER_CHECK: lists written and checked on any device.
	void _dice_check_clusters(const DiceJob &p_job);
	bool output_hash = false; // BERLENGA_DICE_HASH: each dicing's dice mesh read back and hashed (parity checks).
	void _dice_print_hash(const DiceJob &p_job);
	RID template_storage;
	uint64_t template_address = 0;
	uint32_t template_stride = 0;
	uint32_t template_max_triangles = 0;
	uint32_t template_max_vertices = 0;
	RID cluster_scratch;
	uint64_t cluster_scratch_capacity = 0;
	RID blas_records; // Each pending job's bottom-level record, copied from its cluster_records.
	uint64_t blas_records_capacity = 0;
	RID blas_addresses;
	uint64_t blas_addresses_capacity = 0;
	LocalVector<DiceKey> cluster_pending; // Jobs get_cluster_blas() wrote records for this frame.
	Error _dice_build_templates();
	bool _dice_job_clusters(DiceJob &r_job);
	void _dice_free_clusters(DiceJob &r_job);
	Vector<RD::Uniform> _dice_uniforms(const DiceJob &p_job) const;
	void _dice_initialize();
	void _dice_finalize();
	void _dice_free_job(DiceJob &r_job);
	// The dice mesh surface p_surf's capture draws this frame, made or resized as needed; null when it isn't diced.
	void *_dice_prepare(const void *p_surf, const Transform3D &p_transform, uint32_t p_record = UINT32_MAX);
	bool _dice_takes(const void *p_surf, const Transform3D &p_transform, uint32_t p_record = UINT32_MAX) const;
	static uint32_t _dice_base_triangles(void *p_mesh_surface);
	float _dice_edge_pixels(const AABB &p_world_box, uint32_t p_triangles) const;
	float _dice_view_distance(const AABB &p_world_box) const;
	float _dice_fade_distance(const void *p_surf, const Basis &p_basis) const;
	float _dice_bound(const void *p_surf, const Basis &p_basis) const;
	// Frees the jobs of surfaces not diced for a while. Called for every view, whether or not it dices.
	void _dice_prune();
	static float _dice_pixels_per_unit(const RenderDataRD *p_render_data, bool &r_orthogonal);
	float _dice_rate() const; // displacement_dice_rate times the controller's scale.

	// Dices the dice meshes of p_requests (surf, dice_record and dice_surface read) for p_render_data's view. Call
	// outside any draw list, before the draws that read them.
	void dispatch_dicing(const RenderDataRD *p_render_data, const LocalVector<RTCaptureRequest> &p_requests);
	// Buffer and byte offset of the non-indexed indirect draw arguments of a dice mesh's capture (its points).
	bool get_dice_draw_args(const void *p_surf, uint32_t p_record, RID &r_buffer, uint32_t &r_offset) const;
	// Buffer and byte offset of the indexed indirect draw arguments of a dice mesh's raster draw (its triangles).
	bool get_dice_indexed_args(const void *p_surf, uint32_t p_record, RID &r_buffer, uint32_t &r_offset) const;
	// Each of dice mesh surface p_dice_surface's triangles' base triangle t (uint32), whose corners are the dice mesh's
	// vertices 3t, 3t + 1 and 3t + 2. Written by dispatch_dicing(); invalid for a surface that is not a dice mesh.
	RID get_triangle_bases(const void *p_dice_surface) const;
	// The cluster BLAS to trace for dice mesh surface p_dice_surface this frame, whose points' float3 positions the
	// trace copied to p_positions; built by the next flush_clusters(), which must run before the TLAS build. RID()
	// without cluster templates: trace a plain BLAS. Owned by the dicer, valid until the next call for the surface.
	RID get_cluster_blas(const void *p_dice_surface, RID p_positions);
	// Instantiates the clusters of every job get_cluster_blas() returned a BLAS for this frame and builds their
	// cluster BLASes. Call with no list active.
	Error flush_clusters();
	// The view _dice_select_records measures against.
	// Metres between dice points for the view of the last set_view(): per metre of distance (false), or flat for an
	// orthogonal view (true).
	bool get_view_spacing(float &r_spacing) const;
	// The view's displacement fade as displacement_fade() reads it (scene_data_inc.glsl): scale and bias on the relief's
	// height in pixels, then the metres a pixel spans, per metre of distance and flat. Scale 0: no fade.
	void get_view_fade(float r_fade[4]) const;
	// The dicing outside that view as dice_off_view() reads it (scene_data_inc.glsl): the tangents between the view axis
	// and its left, top, right and bottom sides, then displacement_off_view_scale (0 in an orthogonal view: none).
	void get_view_off_view(float r_off_view[5]) const;
	// What an undiced capture of p_surf depends on through the fade: 0 while the whole box keeps its relief (or the
	// material bounds none), 1 once it has none, else the camera's cell, fine enough that a capture kept across it is
	// off by a quarter of a pixel at most.
	uint64_t get_fade_stamp(const void *p_surf, const Basis &p_basis, const AABB &p_world_box) const;
	void set_view(const RenderDataRD *p_render_data);
	bool is_available() {
		_dice_initialize();
		return dice_available;
	}
	~RTDisplacementDicer() { _dice_finalize(); }
};

} // namespace RendererSceneRenderImplementation
