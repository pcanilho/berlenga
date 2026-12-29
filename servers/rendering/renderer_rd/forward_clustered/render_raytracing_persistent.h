/**************************************************************************/
/*  render_raytracing_persistent.h                                        */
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
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/storage/growing_range_pool.h"

namespace RendererSceneRenderImplementation {

// Persistent instance slots (rendering/pathtracing/persistent_instances).
//
// Every traced mesh instance whose TLAS entries follow from its own state alone (no deformation or camera billboard; a
// mesh LOD until the camera nears its switch, lod_keep; a vertex capture while it is kept, SLOT_CAPTURED) owns a slot,
// by rt_index, with fixed ranges of TLAS instances and geometry rows. So does a
// MultiMesh whose surfaces all expand to one TLAS entry per record, or to a GPU record job (multimesh_tlas_records.glsl,
// stage C: the slot keeps the job and its rows, and the job is queued again each frame as stored); its records'
// changes renew the instance's rt_generation (DEPENDENCY_CHANGED_MULTIMESH_DATA). The slot records the instance's rt_generation when written.
// Next frame, an instance whose generation is unchanged and whose slot is still live skips planning and writing:
// its entries stay in place and its rows stay on the GPU. A mesh instance that only moved skips them too: its entries
// get the new transform and its rows this frame's motion index (RTTlasBuilder::_persistent_move()). Everything else (merged MultiMeshes, particles,
// procedural and deformed instances, decals) is written each frame after the persistent ranges, as before.
//
// What changes outside the instance invalidates by scope:
// - A changed material rewrites the slots whose rows use it (material_changed, from the material cache).
// - An edited mesh, and a cage or micromap that landed or went, rewrites the slots tracing that mesh (mesh_checks).
// - Pipeline, camera-layer, LOD, shadow-group and origin changes rewrite every slot (reset). A hit group that lands
//   rewrites none; one that stops being ready rewrites them all.
// - Slots not in this frame's instance list are disabled: their TLAS entries get mask 0, and RenderingDevice leaves
//   them out of the build.
struct RTPersistentInstances {
	enum SlotFlags : uint16_t {
		SLOT_STATIC = 1 << 0, // Owns ranges.
		SLOT_ENABLED = 1 << 1, // Its TLAS entries are live.
		SLOT_REWRITE = 1 << 2, // Written with motion: written again next frame, which may have none.
		SLOT_RESTS = 1 << 3, // Holds rested stand-ins (Slot::rest_mask): kept while they stay rested.
		SLOT_VALIDATE = 1 << 4, // BERLENGA_PERSISTENT_VALIDATE: would have been kept this frame; compared when written.
		SLOT_MERGED = 1 << 5, // Holds merged surfaces (Slot::merged): their BLASes are baked every frame while it is kept.
		SLOT_CAPTURED = 1 << 6, // Some of those are captured, or a mesh instance's surfaces are: kept once their captures are planned (slot_captures_hold()).
		SLOT_PARTS = 1 << 7, // A mesh part under MultiMesh records, rested: kept while no record of it is captured (slot_parts_hold()).
		SLOT_PLANES = 1 << 8, // Of those, the far planes or cards of an assembly: written again once its other parts are captured.
		SLOT_PLAIN = 1 << 9, // Its TLAS entries all have the instance's own transform, or a place under it (SLOT_COPIES): one that only moved is moved in place.
		SLOT_MIRROR = 1 << 10, // Of those, written while its transform mirrored: its facing flags hold while that stays.
		SLOT_MOVED = 1 << 11, // Of those, has this frame's motion: moved in place next frame too, which may have none.
		SLOT_COPIES = 1 << 12, // Of those, a MultiMesh: Slot::places has where each entry stands under its node.
		SLOT_APART = 1 << 13, // Of those, has an entry a copy: written again once it stands still, which may take a GPU job instead.
	};

	// What LocalVector clean holds for an instance.
	enum Clean : uint8_t {
		CLEAN_NO, // Written this frame.
		CLEAN_KEPT, // Neither planned nor written.
		CLEAN_VALIDATE, // BERLENGA_PERSISTENT_VALIDATE, until the check's serial pass turns it into CLEAN_NO.
		CLEAN_KEPT_PLANNED, // Kept, its captures planned as any (SLOT_CAPTURED).
		CLEAN_MOVED, // Kept, its entries moved in place (SLOT_PLAIN); not planned.
	};
	static bool is_unplanned(uint8_t p_clean) { return p_clean == CLEAN_KEPT || p_clean == CLEAN_MOVED; }

	struct Range {
		uint32_t begin = 0;
		uint32_t capacity = 0;
		uint32_t count = 0;
	};

	struct Slot {
		Range tlas;
		Range transparent;
		Range rows;
		Range jobs; // GPU record jobs (stage C).
		// The MultiMesh's surfaces (bit per position in its surface list) traced from their rest stand-in, which the
		// slot holds only while each stays rested and uncaptured (RenderRaytracing::slot_rests_hold()).
		uint32_t rest_mask = 0;
		Range cage_jobs; // Tet cage jobs of its animated cages (stage C4).
		Range cage_runs; // In cage_runs: those jobs by surface.
		uint32_t cage_mask = 0; // Of rest_mask, the surfaces whose cage corners are captured (animated cages).
		// Of rest_mask, the surfaces traced from a merged BLAS of their copies, which takes no cage (stage C3): whether
		// their corners are captured doesn't matter.
		uint32_t rest_merged_mask = 0;
		Range merged; // Merged surfaces (stage C3).
		Range blocks; // In block_refs: the shared row blocks its cage jobs read.
		Range parts; // Its entries over shared part merges (PartEntry).
		Range places; // In copy_places, one per TLAS entry (SLOT_COPIES).
		Transform3D node; // The instance's when its entries were written or last moved, and its world box's centre.
		Vector3 center;
		uint64_t capture_stamps = 0; // Of a mesh instance: its captures when written (RenderRaytracing::mesh_captures_rest()).
		uint32_t instances = 0; // Render info.
		uint32_t primitives = 0;
		bool emissive = false;
	};

	// Where an entry of a moving MultiMesh stands: on its node, or a copy at its record's transform under it.
	struct CopyPlace {
		Transform3D record;
		AABB box; // The mesh's own.
		bool on_node = false;
	};
	LocalVector<CopyPlace> copy_places;
	uint32_t copy_places_end = 0;

	// By rt_index. Hot fields apart, so the per-instance check and the sweep touch little memory.
	LocalVector<uint64_t> generations;
	LocalVector<uint64_t> state_generations; // rt_state_generation when written.
	LocalVector<uint32_t> stamps; // build of the last frame the slot was in the instance list.
	LocalVector<uint16_t> flags;
	LocalVector<Slot> slots;
	// Camera position the slot was written from (xyz) and how far it may move before a MultiMesh record of the slot
	// changes mesh LOD level (w; INF when no record's level depends on the camera).
	LocalVector<Vector4> lod_keep;
	Vector3 camera; // This frame's main camera position.

	// By position in this frame's instance list: whether the instance kept its slot (Clean).
	LocalVector<uint8_t> clean;
	bool active = false; // This frame's view uses the slots.
	uint32_t build = 0; // Frames opened.
	uint32_t enabled = 0; // Slots with SLOT_ENABLED.
	uint32_t stamped = 0; // Enabled slots stamped this build.
	uint32_t moved = 0; // Slots moved in place this build.
	// Render info of the enabled slots, and of the slots written this frame (counted as they were written).
	uint64_t enabled_instances = 0;
	uint64_t enabled_primitives = 0;
	uint64_t written_instances = 0;
	uint64_t written_primitives = 0;

	// TLAS instances and geometry rows: [0, *_end) persistent ranges, then this frame's per-frame entries.
	LocalVector<RD::AccelerationStructureInstance> tlas;
	LocalVector<uint32_t> tlas_owner; // rt_index of each persistent entry.
	LocalVector<RenderRaytracing::RTInstanceBounds> tlas_bounds; // Of each persistent entry.
	uint32_t tlas_end = 0;
	LocalVector<RD::AccelerationStructureInstance> transparent;
	LocalVector<uint32_t> transparent_owner;
	uint32_t transparent_end = 0;
	// Persistent entries written since the last TLAS build, which writes only these and the per-frame entries.
	LocalVector<uint32_t> changed_tlas;
	LocalVector<uint32_t> changed_transparent;
	bool changed_all = true;
	LocalVector<RT_GeometryData> rows;
	LocalVector<int32_t> motion; // Parallel to rows.
	LocalVector<uint32_t> material_slots; // Parallel to persistent rows.
	uint32_t rows_end = 0;
	// Rows many instances share, kept between frames: a tet cage's rows, every level's, are the same for every MultiMesh
	// of one plant but for the record address, which each copy's job names instead (CageJob::mm_source). One block per
	// CageEntryKey, counted by the slots whose jobs read it. A block nothing read for ROW_BLOCK_TTL builds goes.
	static constexpr uint32_t ROW_BLOCK_TTL = 8;
	struct RowBlock {
		RenderRaytracing::CageEntryKey key;
		uint32_t begin = 0;
		uint32_t count = 0;
		uint32_t refs = 0;
		uint32_t used = 0; // Last build that read it.
		bool live = false;
		bool stale = false; // Its material changed: its readers are written again this build, onto a new block.
		LocalVector<RID> buffers; // The mesh buffers its rows read, held while it lives.
	};
	LocalVector<RowBlock> row_blocks;
	LocalVector<uint32_t> free_row_blocks; // Dead ones.
	HashMap<RenderRaytracing::CageEntryKey, uint32_t, RenderRaytracing::CageEntryKey> row_block_by_key; // Live, not stale.
	LocalVector<uint32_t> block_refs;
	uint32_t block_refs_end = 0;
	LocalVector<uint32_t> dirty_rows; // Persistent rows written since their last upload.
	LocalVector<uint32_t> dirty_motion; // Of the other rows, those whose motion index alone was.
	// GPU record jobs of the slots (stage C), queued again every frame by RenderRaytracing::_persistent_finish(). Their
	// entries are persistent row indices; job_blas holds each level's BLAS (RenderRaytracing::MM_RECORD_LEVELS a job), so
	// the address words can be encoded again when a BLAS moves (job_relocation_serial) and a freed one drops the slot.
	static constexpr uint32_t JOB_LEVELS = RenderRaytracing::MM_RECORD_LEVELS;
	LocalVector<RenderRaytracing::MMRecordJob> jobs;
	LocalVector<RID> job_buffers;
	LocalVector<RID> job_blas;
	LocalVector<uint32_t> job_owner;
	LocalVector<uint8_t> job_live;
	LocalVector<uint32_t> job_counts; // Their copies, apart from the jobs: read for every one when the list changes.
	uint32_t jobs_end = 0;
	uint64_t job_relocation_serial = 0;
	// They stay on the GPU where they are here: only those written are sent again, and the live ones' places when one comes
	// or goes (RenderRaytracing::_persistent_keep_jobs()); with partitioned TLASes all are queued every frame.
	RID kept_job_buffer;
	uint32_t kept_job_capacity = 0;
	RID kept_place_buffer;
	uint32_t kept_place_capacity = 0;
	uint32_t kept_job_count = 0;
	uint32_t kept_job_groups = 0; // Workgroups of the record pass.
	uint32_t kept_job_records = 0;
	uint64_t kept_job_set = 0; // Which jobs they are.
	LocalVector<RID> kept_job_reads; // The MultiMesh buffers they read, each once in a row.
	LocalVector<uint32_t> changed_jobs; // Written since they were sent.
	bool send_all_jobs = true;
	LocalVector<RenderRaytracing::MMRecordJob> kept_jobs_sent; // BERLENGA_CAGE_JOBS_VALIDATE: the GPU's copies.
	LocalVector<RenderRaytracing::MMRecordPlace> kept_places_sent;
	// Tet cage jobs of the slots' animated cages (stage C4). They stay on the GPU (cage_job_buffer), where only the ones
	// whose level changed or whose slot was written are sent again; what moves every frame (corner words, record offsets)
	// is per run of them (CageRun). With partitioned TLASes RenderRaytracing::_persistent_queue_cage_jobs() queues them
	// again every frame. Their
	// entry_base is a persistent row: a kept cage holds every level's tet rows, so a level switch only changes the job.
	struct CageJobInfo {
		const void *surf = nullptr; // Its surface cache: the cage capture and level key.
		RenderRaytracing::RTCageSurface *cage = nullptr; // Valid while the slot is kept: _persistent_cage_referenced() holds it, and one that goes or lands has its mesh's slots written again.
		uint64_t key = 0; // RenderRaytracing::cage_lod_levels key.
		AABB box; // The copy's world box, for its off-view level scale.
		uint32_t drawn = 0; // Drawn instance.
		float scale = 1.0f; // Tolerance factor (tet_cage_lod_off_view_scale off view).
		uint64_t record_address = 0; // Its MultiMesh's records, when it reads a shared row block (CageJob::persistent_rows).
		uint32_t owner = 0;
		uint32_t run = 0; // Its CageRun.
		uint32_t record_offset = 0; // Its first record, from its run's.
		bool live = false;
		bool fixed_level = false; // Own entries of the picked level only (a moving copy): no level switch.
	};
	LocalVector<RenderRaytracing::CageJob> cage_jobs;
	LocalVector<CageJobInfo> cage_infos;
	uint32_t cage_jobs_end = 0;
	// Neighbouring jobs of one slot and surface: one cage, one capture, one record address.
	struct CageRun {
		const void *surf = nullptr;
		RenderRaytracing::RTCageSurface *cage = nullptr;
		uint64_t record_address = 0;
		AABB box; // Of its copies' boxes.
		uint32_t begin = 0; // In cage_jobs.
		uint32_t count = 0;
		uint32_t owner = 0;
		uint32_t records = 0; // Tet records of its jobs' levels.
		uint32_t capture_place = 0; // In RenderRaytracing::cage_captures and cage_record_sources, last frame.
		uint32_t source_place = UINT32_MAX;
		bool live = false;
		bool changed = false; // In changed_cage_runs.
	};
	LocalVector<CageRun> cage_runs;
	uint32_t cage_runs_end = 0;
	// Runs whose jobs' levels changed or were written: their record offsets are worked out again and their jobs sent.
	LocalVector<uint32_t> changed_cage_runs;
	void cage_run_changed(uint32_t p_run) {
		if (!cage_runs[p_run].changed) {
			cage_runs[p_run].changed = true;
			changed_cage_runs.push_back(p_run);
		}
	}
	// Per job its level key (0: not live) and tolerance factor, as the read-backs of its errors need them a few frames
	// later. Copy on write: a pending read-back holds the ones it was asked with.
	Vector<uint64_t> cage_keys;
	Vector<float> cage_scales;
	// The jobs as the cage pass reads them, and what every run's jobs share this frame (tet_cage_transforms.glsl).
	LocalVector<RenderRaytracing::CageGroup> cage_groups;
	LocalVector<Range> cage_job_ranges; // Of cage_jobs, to send again.
	bool cage_jobs_upload_all = true;
	LocalVector<RenderRaytracing::CageJob> cage_jobs_sent; // BERLENGA_CAGE_JOBS_VALIDATE: the GPU's copy.
	RID cage_job_buffer;
	RID cage_group_buffer;
	uint32_t cage_job_capacity = 0;
	uint32_t cage_group_capacity = 0;
	HashMap<uint64_t, uint32_t> cage_job_by_key; // Live kept cage jobs by level key.
	uint64_t cage_view_hash = 0; // The rest view the kept cage jobs' off-view scales were worked out for.
	uint64_t cage_lod_cursor = 0; // RenderRaytracing::cage_lod_changed entries taken (absolute).
	int32_t cage_lod_mode = -2; // RenderRaytracing::cage_lod_mode and off-view scale the kept levels follow.
	float cage_lod_off_view_scale = 1.0f;
	// Merged surfaces of the slots (stage C3): one TLAS entry each on the merged BLAS, whose bake runs every frame (a
	// capture refits it, a new level or micromap rebuilds it). RTTlasBuilder::_bake_kept_merged() runs it from these and
	// patches the entry and its row when what they read from the bake changed.
	struct MergedInfo {
		const void *surf = nullptr; // Its surface cache.
		RTInstanceSource source;
		void *mesh_surface = nullptr;
		uint32_t surface_key = 0;
		uint32_t surface_counter = 0;
		uint32_t material_flags = 0;
		float instance_alpha = 1.0f;
		bool captured = false;
		bool owns_velocity = false; // The capture keeps its last positions for motion vectors.
		uint64_t split_hash = 0; // RTRecordSplit::hash of the copies its capture holds; 0: every copy.
		bool caged = false; // Its cage's corners were captured when written: the other copies follow them.
		uint32_t tlas = 0; // Its TLAS entry and row. While written: from the instance's first ones.
		uint32_t row = 0;
		RT_GeometryData geometry; // The row before its per-entry words (_push_tlas_entry()).
	};
	LocalVector<MergedInfo> merged;
	uint32_t merged_end = 0;
	// Rested mesh parts under MultiMesh records (RenderingServer.mesh_set_parts): one TLAS entry per owner record and level,
	// over the part's merged BLAS of that level. Every plant of a kind enters the same BLAS, so it is looked up once a frame
	// for all of them (RTTlasBuilder::_bake_kept_parts()), and only a changed one touches the entries.
	struct PartMerge {
		uint64_t key = 0;
		uint32_t refs = 0; // Live entries.
		uint32_t leader = UINT32_MAX; // The entry whose surface the lookup reads: its slot must be kept this frame.
		bool live = false;
		RTInstanceSource source;
		void *mesh_surface = nullptr;
		uint32_t surface_key = 0;
		uint32_t surface_counter = 0;
		uint32_t material_flags = 0;
		float instance_alpha = 1.0f;
		uint32_t lod = 0;
		float record_scale = 1.0f;
		RT_GeometryData geometry; // An entry's row before its per-entry words (_push_tlas_entry()) and records address.
		RID blas;
		RID merged; // Its entry in RenderRaytracing::merged_mm_pool.
	};
	struct PartEntry {
		const void *surf = nullptr; // Its surface cache.
		uint32_t merge = UINT32_MAX; // In part_merges; UINT32_MAX: not live.
		uint32_t tlas = 0;
		uint32_t row = 0;
		uint32_t group = 0; // The plant mesh's instance, 0 for none, and the owner record: the plant (MergedPlant).
		uint32_t record = 0;
		uint32_t plant = UINT32_MAX; // In plants, while that traces the part: the entry's mask is then 0, and
		uint8_t mask = 0; // this is its own.
		uint32_t plants = 0; // As group, also for the far planes and cards, which join no other part.
	};
	// A plant whose kept parts trace as one BLAS (RenderRaytracing::PlantBlas): one TLAS entry after the slots', and a copy
	// of its parts' rows, one after another. The parts keep their entries, out of the build, and their rows, whose changes
	// go to the copy too (mirror_rows()). It is undone as soon as one of them is written again or goes.
	struct MergedPlant {
		LocalVector<uint32_t> parts; // Empty: free.
		uint32_t tlas = 0;
		uint32_t row = 0;
		uint32_t capacity = 0; // Rows.
	};
	LocalVector<MergedPlant> plants;
	LocalVector<uint32_t> free_plants;
	LocalVector<uint32_t> row_mirrors; // By row: its copy in a plant's, UINT32_MAX for none.
	HashSet<uint32_t> plant_groups; // Groups with parts written or plants undone since they were last merged.
	// Of the kept parts' entries (and the plants'), those whose record the GPU writes with their plant's pose
	// (RenderRaytracing::_gather_plant_poses()), and the rows that name a pose. Worked out again once poses_dirty.
	LocalVector<uint32_t> posed_tlas;
	LocalVector<uint32_t> posed_rows;
	bool poses_dirty = true;
	LocalVector<PartMerge> part_merges;
	LocalVector<uint32_t> free_part_merges;
	HashMap<uint64_t, uint32_t> part_merge_by_key;
	LocalVector<PartEntry> parts;
	LocalVector<RTAssemblyRecords> part_records; // Parallel to parts, on the GPU in part_records_buffer.
	uint32_t parts_end = 0;
	LocalVector<uint32_t> dirty_parts; // Written since the last upload.
	RID part_records_buffer;
	uint32_t part_records_capacity = 0;
	uint64_t part_records_address = 0;
	bool upload_all = true;
	// Where a slot, row block or plant finds its ranges, one pool an array: a range given up is used again from the next
	// build on, so a walk's plants that come and go keep the arrays as long as what lives in them.
	enum Pool : uint32_t {
		POOL_TLAS,
		POOL_TRANSPARENT,
		POOL_ROWS,
		POOL_JOBS,
		POOL_CAGE_JOBS,
		POOL_CAGE_RUNS,
		POOL_MERGED,
		POOL_BLOCK_REFS,
		POOL_PARTS,
		POOL_PLACES,
		POOL_MAX,
	};
	GrowingRangePool pools[POOL_MAX];
	uint64_t entries_reused = 0; // This build, of the entries taken: in ranges given up, and past the arrays' ends.
	uint64_t entries_added = 0;
	uint32_t &pool_end(uint32_t p_pool) {
		uint32_t *ends[POOL_MAX] = { &tlas_end, &transparent_end, &rows_end, &jobs_end, &cage_jobs_end, &cage_runs_end, &merged_end, &block_refs_end, &parts_end, &copy_places_end };
		return *ends[p_pool];
	}
	// Once a build, before a slot is written.
	void commit_pools() {
		for (uint32_t i = 0; i < POOL_MAX; i++) {
			pools[i].commit(pool_end(i));
		}
	}
	// Entries of the arrays in no range, and all of them.
	uint32_t get_garbage() const {
		uint32_t count = 0;
		for (const GrowingRangePool &pool : pools) {
			count += pool.get_free();
		}
		return count;
	}
	uint32_t get_entries() const {
		return tlas_end + transparent_end + rows_end + jobs_end + cage_jobs_end + cage_runs_end + merged_end + block_refs_end + parts_end + copy_places_end;
	}
	uint32_t take(Pool p_pool, uint32_t p_count) {
		uint32_t &end = pool_end(p_pool);
		const uint32_t before = end;
		const uint32_t begin = pools[p_pool].take(p_count, end);
		entries_added += end - before;
		entries_reused += p_count - (end - before);
		return begin;
	}
	uint32_t active_transparent = 0; // Persistent transparent entries with a BLAS.

	HashMap<uint32_t, LocalVector<RenderRaytracing::RTEmissiveCandidate>> emissive; // By rt_index; row-relative geometry_idx.
	HashMap<RID, uint32_t> blas_refs; // Live persistent entries per BLAS.
	// By rt_index: the mesh buffers the slot's rows read (geometry-streaming-pool.md "Step 5c"), held while it is enabled.
	HashMap<uint32_t, LocalVector<RID>> buffer_holds;
	LocalVector<RID> lost_blas; // Referenced BLASes freed since the last build.

	// What the slot's own mesh stood at when its entries were last known to follow it (RenderRaytracing::slot_mesh_holds()):
	// the mesh storage's version and the cage and micromap changes, by rt_index; mesh_now is this frame's.
	struct MeshCheck {
		uint32_t version = 0;
		uint64_t change = 0;
	};
	LocalVector<MeshCheck> mesh_checks;
	MeshCheck mesh_now;
	bool mesh_checked(uint32_t p_rt_index) const {
		return mesh_checks[p_rt_index].version == mesh_now.version && mesh_checks[p_rt_index].change == mesh_now.change;
	}
	// The hit groups ready when the slots were last checked against them, and how often one stopped being.
	LocalVector<uint8_t> ready_groups;
	uint32_t ready_version = UINT32_MAX;
	uint32_t ready_flags = 0;
	uint64_t ready_losses = 0;

	// Inputs every slot depends on.
	uint64_t global_key = 0;
	// The key's plain inputs as last seen, and how often each reset every slot since the last RT_TLAS_RESET line
	// (BERLENGA_TLAS_CPU_STATS); then a key change of any kind, new caster masks and a compaction.
	static constexpr uint32_t RESET_KEY_INPUTS = 9;
	static constexpr uint32_t RESET_ANY_KEY = 9;
	static constexpr uint32_t RESET_CASTER_MASKS = 10;
	static constexpr uint32_t RESET_COMPACT = 11;
	static constexpr uint32_t RESET_CAUSES = 12;
	uint64_t reset_inputs[RESET_KEY_INPUTS] = {};
	uint32_t reset_causes[RESET_CAUSES] = {};
	uint64_t uploaded_static_bytes = 0; // Geometry rows sent since the last line: kept rows written again,
	uint64_t uploaded_frame_bytes = 0; // and this frame's own.
	uint64_t uploaded_entries = 0; // TLAS entries sent.
	// The trace origin the entries' transforms are relative to: a new one moves them all (no slot is written again).
	Vector3 origin;
	LocalVector<uint32_t> caster_masks; // Sorted.
	uint64_t material_version = UINT64_MAX;
	LocalVector<uint16_t> material_counters; // By material cache slot, at the last scan.
	LocalVector<uint8_t> material_changed; // By material cache slot, this frame.
	bool any_material_changed = false;

	// Per frame while writing: where the instance's entries started in the per-frame arrays.
	struct Mark {
		uint32_t tlas = 0;
		uint32_t transparent = 0;
		uint32_t rows = 0;
		uint32_t emissive = 0;
		uint32_t buffer_rids = 0;
		uint32_t instances = 0;
		uint32_t primitives = 0;
		uint32_t jobs = 0; // RenderRaytracing::mm_record_jobs.
		uint32_t cage_jobs = 0; // RenderRaytracing::cage_jobs: a slot can't hold those (yet).
		uint32_t assembly_records = 0; // RTViewportState::assembly_records.
	};

	// Gives a merged surface's entry this frame's BLAS and geometry. A row word that the entry sets itself (facing flags,
	// layers, uniforms, material) isn't the bake's, so only the words of the bake that changed are written.
	void patch_merged(MergedInfo &r_info, const RT_GeometryData &p_geometry, RID p_blas) {
		RD::AccelerationStructureInstance &entry = tlas[r_info.tlas];
		if (entry.mask != 0 && entry.blas != p_blas) {
			unref_blas(entry.blas);
			ref_blas(p_blas);
			entry.blas = p_blas;
			changed_tlas.push_back(r_info.tlas);
		}
		if (memcmp(&r_info.geometry, &p_geometry, sizeof(RT_GeometryData)) == 0) {
			return;
		}
		static_assert(sizeof(RT_GeometryData) % sizeof(uint32_t) == 0);
		RT_GeometryData &row = rows[r_info.row];
		const uint32_t entry_flags = row.flags & ~r_info.geometry.flags;
		uint32_t *dst = reinterpret_cast<uint32_t *>(&row);
		const uint32_t *before = reinterpret_cast<const uint32_t *>(&r_info.geometry);
		const uint32_t *now = reinterpret_cast<const uint32_t *>(&p_geometry);
		for (uint32_t w = 0; w < sizeof(RT_GeometryData) / sizeof(uint32_t); w++) {
			if (before[w] != now[w]) {
				dst[w] = now[w];
			}
		}
		row.flags = p_geometry.flags | entry_flags;
		r_info.geometry = p_geometry;
		dirty_rows.push_back(r_info.row);
	}

	// Holds p_rids (repeats held once) for the slot, dropping what it held before.
	void hold_slot_buffers(uint32_t p_rt_index, Span<const RID> p_rids) {
		drop_slot_buffers(p_rt_index);
		if (p_rids.is_empty()) {
			return;
		}
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		LocalVector<RID> &held = buffer_holds.insert(p_rt_index, LocalVector<RID>())->value;
		for (const RID &rid : p_rids) {
			if (held.find(rid) < 0) {
				held.push_back(rid);
				mesh_storage->mesh_buffer_hold(rid);
			}
		}
	}

	void drop_slot_buffers(uint32_t p_rt_index) {
		LocalVector<RID> *held = buffer_holds.getptr(p_rt_index);
		if (!held) {
			return;
		}
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		if (mesh_storage) {
			for (const RID &rid : *held) {
				mesh_storage->mesh_buffer_drop_hold(rid);
			}
		}
		buffer_holds.erase(p_rt_index);
	}

	void drop_all_buffers() {
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		if (mesh_storage) {
			for (const KeyValue<uint32_t, LocalVector<RID>> &kv : buffer_holds) {
				for (const RID &rid : kv.value) {
					mesh_storage->mesh_buffer_drop_hold(rid);
				}
			}
		}
		buffer_holds.clear();
	}

	// The live block for p_key, or UINT32_MAX.
	uint32_t find_row_block(const RenderRaytracing::CageEntryKey &p_key) const {
		const uint32_t *index = row_block_by_key.getptr(p_key);
		return index ? *index : UINT32_MAX;
	}

	// A new block of p_rows at the end of the persistent rows. All of one material, none with motion.
	uint32_t add_row_block(const RenderRaytracing::CageEntryKey &p_key, Span<const RT_GeometryData> p_rows, Span<const RID> p_buffers) {
		uint32_t index = row_blocks.size();
		if (free_row_blocks.is_empty()) {
			row_blocks.push_back(RowBlock());
		} else {
			index = free_row_blocks[free_row_blocks.size() - 1];
			free_row_blocks.resize(free_row_blocks.size() - 1);
			row_blocks[index] = RowBlock();
		}
		RowBlock &block = row_blocks[index];
		block.key = p_key;
		block.live = true;
		block.used = build;
		block.count = p_rows.size();
		block.begin = take(POOL_ROWS, block.count);
		rows.resize(rows_end);
		motion.resize(rows_end);
		material_slots.resize(rows_end);
		for (uint32_t i = 0; i < block.count; i++) {
			const uint32_t row = block.begin + i;
			rows[row] = p_rows[i];
			motion[row] = -1;
			material_slots[row] = p_key.material_slot;
			dirty_rows.push_back(row);
		}
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		for (const RID &rid : p_buffers) {
			if (block.buffers.find(rid) < 0) {
				block.buffers.push_back(rid);
				mesh_storage->mesh_buffer_hold(rid);
			}
		}
		row_block_by_key[p_key] = index;
		return index;
	}

	// No later instance finds the block; the slots that read it keep it alive until they are written again.
	void retire_row_block(uint32_t p_index) {
		RowBlock &block = row_blocks[p_index];
		if (!block.live || block.stale) {
			return;
		}
		block.stale = true;
		row_block_by_key.erase(block.key);
	}

	void free_row_block(uint32_t p_index) {
		retire_row_block(p_index);
		RowBlock &block = row_blocks[p_index];
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		if (mesh_storage) {
			for (const RID &rid : block.buffers) {
				mesh_storage->mesh_buffer_drop_hold(rid);
			}
		}
		pools[POOL_ROWS].give(block.begin, block.count);
		block = RowBlock();
		free_row_blocks.push_back(p_index);
	}

	void sweep_row_blocks() {
		for (uint32_t i = 0; i < row_blocks.size(); i++) {
			const RowBlock &block = row_blocks[i];
			if (block.live && block.refs == 0 && build - block.used > (block.stale ? 0 : ROW_BLOCK_TTL)) {
				free_row_block(i);
			}
		}
	}

	void unref_row_blocks(Range &r_range) {
		for (uint32_t i = r_range.begin; i < r_range.begin + r_range.count; i++) {
			RowBlock &block = row_blocks[block_refs[i]];
			block.refs--;
			block.used = build;
		}
		r_range.count = 0;
	}

	void clear_row_blocks() {
		for (uint32_t i = 0; i < row_blocks.size(); i++) {
			if (row_blocks[i].live) {
				free_row_block(i);
			}
		}
		row_blocks.clear();
		free_row_blocks.clear();
		row_block_by_key.clear();
		block_refs.clear();
		block_refs_end = 0;
	}

	~RTPersistentInstances() {
		drop_all_buffers();
		clear_row_blocks();
		if (part_records_buffer.is_valid()) {
			RD::get_singleton()->free_rid(part_records_buffer);
		}
		for (const RID &buffer : { cage_job_buffer, cage_group_buffer, kept_job_buffer, kept_place_buffer }) {
			if (buffer.is_valid()) {
				RD::get_singleton()->free_rid(buffer);
			}
		}
	}

	// The merge of p_key, added when it isn't there.
	uint32_t part_merge(uint64_t p_key) {
		if (const uint32_t *found = part_merge_by_key.getptr(p_key)) {
			return *found;
		}
		uint32_t index = part_merges.size();
		if (free_part_merges.is_empty()) {
			part_merges.push_back(PartMerge());
		} else {
			index = free_part_merges[free_part_merges.size() - 1];
			free_part_merges.resize(free_part_merges.size() - 1);
			part_merges[index] = PartMerge();
		}
		part_merges[index].key = p_key;
		part_merges[index].live = true;
		part_merge_by_key.insert(p_key, index);
		return index;
	}

	void sweep_part_merges() {
		for (uint32_t i = 0; i < part_merges.size(); i++) {
			if (part_merges[i].live && part_merges[i].refs == 0) {
				part_merge_by_key.erase(part_merges[i].key);
				part_merges[i] = PartMerge();
				free_part_merges.push_back(i);
			}
		}
	}

	void disable_parts(const Range &p_range) {
		poses_dirty = poses_dirty || p_range.count > 0;
		for (uint32_t i = p_range.begin; i < p_range.begin + p_range.count; i++) {
			if (parts[i].merge != UINT32_MAX) {
				plant_groups.insert(parts[i].group);
				part_merges[parts[i].merge].refs--;
				parts[i].merge = UINT32_MAX;
			}
		}
	}

	// Traces the plant's parts by their own entries again.
	void undo_plant(uint32_t p_plant) {
		MergedPlant &plant = plants[p_plant];
		if (plant.parts.is_empty()) {
			return;
		}
		poses_dirty = true;
		for (uint32_t i : plant.parts) {
			PartEntry &part = parts[i];
			tlas[part.tlas].mask = part.mask;
			changed_tlas.push_back(part.tlas);
			row_mirrors[part.row] = UINT32_MAX;
			part.plant = UINT32_MAX;
			plant_groups.insert(part.group);
		}
		plant.parts.clear();
		disable_entry(tlas[plant.tlas], false);
		free_plants.push_back(p_plant);
	}

	void undo_plants_of(const Range &p_parts) {
		for (uint32_t i = p_parts.begin; i < p_parts.begin + p_parts.count; i++) {
			if (parts[i].merge != UINT32_MAX && parts[i].plant != UINT32_MAX) {
				undo_plant(parts[i].plant);
			}
		}
	}

	// A plant of p_parts, its entry and rows placed but not written.
	uint32_t add_plant(const LocalVector<uint32_t> &p_parts) {
		uint32_t index = UINT32_MAX;
		for (uint32_t f = 0; f < free_plants.size(); f++) {
			if (plants[free_plants[f]].capacity >= p_parts.size()) {
				index = free_plants[f];
				free_plants.remove_at_unordered(f);
				break;
			}
		}
		if (index == UINT32_MAX) {
			index = plants.size();
			MergedPlant plant;
			plant.tlas = take(POOL_TLAS, 1);
			plant.capacity = p_parts.size();
			plant.row = take(POOL_ROWS, plant.capacity);
			plants.push_back(plant);
			tlas.resize(tlas_end);
			tlas_owner.resize(tlas_end);
			tlas_bounds.resize(tlas_end);
			tlas[plant.tlas] = RD::AccelerationStructureInstance();
			tlas[plant.tlas].mask = 0;
			rows.resize(rows_end);
			motion.resize(rows_end);
			material_slots.resize(rows_end);
			for (uint32_t i = plant.row; i < plant.row + plant.capacity; i++) {
				rows[i] = RT_GeometryData();
				motion[i] = -1;
				material_slots[i] = UINT32_MAX;
			}
		}
		plants[index].parts = p_parts;
		poses_dirty = true;
		return index;
	}

	// Rows written since the last upload that a plant holds a copy of: the copy follows.
	void mirror_rows() {
		const uint32_t count = dirty_rows.size();
		for (uint32_t i = 0; i < count; i++) {
			const uint32_t row = dirty_rows[i];
			const uint32_t copy = row < row_mirrors.size() ? row_mirrors[row] : UINT32_MAX;
			if (copy != UINT32_MAX) {
				rows[copy] = rows[row];
				motion[copy] = motion[copy] <= -2 ? motion[copy] : motion[row]; // A pose is the plant's own.
				material_slots[copy] = material_slots[row];
				dirty_rows.push_back(copy);
			}
		}
	}

	// Gives a part's entry its merge's new BLAS and geometry, as patch_merged().
	void patch_part(const PartEntry &p_entry, const RT_GeometryData &p_before, const RT_GeometryData &p_now, RID p_blas) {
		if (p_entry.plant != UINT32_MAX) {
			undo_plant(p_entry.plant);
		}
		RD::AccelerationStructureInstance &entry = tlas[p_entry.tlas];
		// Mask 0: its BLAS was lost (written again next frame), or no ray meets it here (traced_blas()) and the transparent
		// TLAS still reads the row.
		if (entry.mask != 0 && entry.blas != p_blas) {
			unref_blas(entry.blas);
			ref_blas(p_blas);
			entry.blas = p_blas;
			changed_tlas.push_back(p_entry.tlas);
			poses_dirty = true;
		}
		RT_GeometryData &row = rows[p_entry.row];
		const uint32_t entry_flags = row.flags & ~p_before.flags;
		uint32_t *dst = reinterpret_cast<uint32_t *>(&row);
		const uint32_t *before = reinterpret_cast<const uint32_t *>(&p_before);
		const uint32_t *now = reinterpret_cast<const uint32_t *>(&p_now);
		for (uint32_t w = 0; w < sizeof(RT_GeometryData) / sizeof(uint32_t); w++) {
			if (before[w] != now[w]) {
				dst[w] = now[w];
			}
		}
		row.flags = p_now.flags | entry_flags;
		dirty_rows.push_back(p_entry.row);
	}

	// The merge's BLAS or geometry changed: every live entry takes them.
	void update_part_merge(uint32_t p_merge, const RT_GeometryData &p_geometry, RID p_blas) {
		PartMerge &merge = part_merges[p_merge];
		if (merge.blas == p_blas && memcmp(&merge.geometry, &p_geometry, sizeof(RT_GeometryData)) == 0) {
			return;
		}
		if (merge.refs > 0) {
			for (uint32_t i = 0; i < parts_end; i++) {
				if (parts[i].merge == p_merge) {
					patch_part(parts[i], merge.geometry, p_geometry, p_blas);
				}
			}
		}
		merge.geometry = p_geometry;
		merge.blas = p_blas;
	}

	// Sends the part records written since the last call. A buffer grown moves, and every live entry's row with it.
	void upload_part_records() {
		RD *rd = RD::get_singleton();
		if (parts_end > part_records_capacity) {
			if (part_records_buffer.is_valid()) {
				rd->free_rid(part_records_buffer);
			}
			part_records_capacity = MAX(parts_end + parts_end / 2, 64u);
			part_records_buffer = rd->storage_buffer_create(part_records_capacity * sizeof(RTAssemblyRecords), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			rd->set_resource_name(part_records_buffer, "RT kept mesh part records");
			part_records_address = rd->buffer_get_device_address(part_records_buffer);
			dirty_parts.clear();
			for (uint32_t i = 0; i < parts_end; i++) {
				if (parts[i].merge != UINT32_MAX) {
					rows[parts[i].row].instance_data_address = part_records_address + uint64_t(i) * sizeof(RTAssemblyRecords);
					dirty_rows.push_back(parts[i].row);
				}
			}
			rd->buffer_update(part_records_buffer, 0, parts_end * sizeof(RTAssemblyRecords), part_records.ptr());
			return;
		}
		if (dirty_parts.is_empty()) {
			return;
		}
		dirty_parts.sort();
		static constexpr uint32_t GAP = 32; // Entries sent along to save an update.
		uint32_t begin = dirty_parts[0];
		uint32_t end = begin + 1;
		for (uint32_t i = 1; i <= dirty_parts.size(); i++) {
			if (i < dirty_parts.size() && dirty_parts[i] <= end + GAP) {
				end = MAX(end, dirty_parts[i] + 1);
				continue;
			}
			rd->buffer_update(part_records_buffer, begin * sizeof(RTAssemblyRecords), (end - begin) * sizeof(RTAssemblyRecords), part_records.ptr() + begin);
			if (i < dirty_parts.size()) {
				begin = dirty_parts[i];
				end = begin + 1;
			}
		}
		dirty_parts.clear();
	}

	void ensure_slot(uint32_t p_rt_index) {
		if (p_rt_index < slots.size()) {
			return;
		}
		const uint32_t size = MAX(p_rt_index + 1, slots.size() + slots.size() / 2);
		const uint32_t old = slots.size();
		generations.resize(size);
		state_generations.resize(size);
		stamps.resize(size);
		flags.resize(size);
		slots.resize(size);
		lod_keep.resize(size);
		mesh_checks.resize(size);
		for (uint32_t i = old; i < size; i++) {
			lod_keep[i] = Vector4(0, 0, 0, Math::INF);
			mesh_checks[i] = MeshCheck();
			generations[i] = 0;
			state_generations[i] = 0;
			stamps[i] = 0;
			flags[i] = 0;
		}
	}

	// Whether the instance at p_rt_index keeps its entries this frame; stamps the slot when it does.
	bool check_clean(uint32_t p_rt_index, uint64_t p_generation) {
		if (!can_keep(p_rt_index, p_generation) || stamps[p_rt_index] == build) {
			return false;
		}
		stamps[p_rt_index] = build;
		stamped++;
		return true;
	}

	// check_clean without the stamp, for the parallel pass: reads only.
	bool can_keep(uint32_t p_rt_index, uint64_t p_generation) const {
		if (p_rt_index >= slots.size() || (flags[p_rt_index] & (SLOT_STATIC | SLOT_ENABLED | SLOT_REWRITE | SLOT_MOVED)) != (SLOT_STATIC | SLOT_ENABLED) ||
				generations[p_rt_index] != p_generation) {
			return false;
		}
		return _camera_and_materials_hold(p_rt_index);
	}

	// Whether an instance that can't keep its entries as they are only has to have them moved: nothing but its transform
	// changed since they were written, or it stopped and they still have last frame's motion. Reads only, as can_keep().
	bool can_move(uint32_t p_rt_index, uint64_t p_state_generation, const Transform3D &p_transform, bool p_moving, bool p_mirror, const Vector3 &p_center) const {
		if (p_rt_index >= slots.size() || (flags[p_rt_index] & (SLOT_STATIC | SLOT_ENABLED | SLOT_REWRITE | SLOT_PLAIN)) != (SLOT_STATIC | SLOT_ENABLED | SLOT_PLAIN) ||
				state_generations[p_rt_index] != p_state_generation || ((flags[p_rt_index] & SLOT_MIRROR) != 0) != p_mirror || (!p_moving && (flags[p_rt_index] & SLOT_APART))) {
			return false;
		}
		const Slot &slot = slots[p_rt_index];
		const Vector4 &lod = lod_keep[p_rt_index];
		if (lod.w != real_t(Math::INF)) {
			// Its cluster LOD level holds while the camera and the box together come no nearer the next one.
			if (slot.tlas.count == 0 || slot.node.basis != p_transform.basis ||
					camera.distance_to(Vector3(lod.x, lod.y, lod.z)) + slot.center.distance_to(p_center) >= lod.w) {
				return false;
			}
		}
		return _camera_and_materials_hold(p_rt_index);
	}

	bool _camera_and_materials_hold(uint32_t p_rt_index) const {
		const Vector4 &lod = lod_keep[p_rt_index];
		if (lod.w != real_t(Math::INF) && camera.distance_squared_to(Vector3(lod.x, lod.y, lod.z)) >= lod.w * lod.w) {
			return false; // A record crosses a LOD switch distance.
		}
		if (any_material_changed) {
			const Range &rows_range = slots[p_rt_index].rows;
			for (uint32_t i = rows_range.begin; i < rows_range.begin + rows_range.count; i++) {
				const uint32_t material = material_slots[i];
				if (material < material_changed.size() && material_changed[material]) {
					return false;
				}
			}
			const Range &blocks_range = slots[p_rt_index].blocks;
			for (uint32_t i = blocks_range.begin; i < blocks_range.begin + blocks_range.count; i++) {
				if (row_blocks[block_refs[i]].stale) {
					return false;
				}
			}
		}
		return true;
	}

	// Why can_keep() refuses (BERLENGA_TLAS_CPU_STATS): 0 kept, 1 no slot (never stored, or freed), 2 not live or
	// rewritten for motion, 3 its instance changed (rt_generation), 4 a record crosses a LOD switch, 5 a material changed.
	uint32_t keep_refusal(uint32_t p_rt_index, uint64_t p_generation) const {
		if (p_rt_index >= slots.size() || !(flags[p_rt_index] & SLOT_STATIC)) {
			return 1;
		}
		if ((flags[p_rt_index] & (SLOT_ENABLED | SLOT_REWRITE | SLOT_MOVED)) != SLOT_ENABLED) {
			return 2;
		}
		if (generations[p_rt_index] != p_generation) {
			return 3;
		}
		const Vector4 &lod = lod_keep[p_rt_index];
		if (lod.w != real_t(Math::INF) && camera.distance_squared_to(Vector3(lod.x, lod.y, lod.z)) >= lod.w * lod.w) {
			return 4;
		}
		return can_keep(p_rt_index, p_generation) ? 0 : 5;
	}

	void ref_blas(RID p_blas) {
		if (p_blas.is_valid()) {
			uint32_t *count = blas_refs.getptr(p_blas);
			if (count) {
				(*count)++;
			} else {
				blas_refs.insert(p_blas, 1);
			}
		}
	}

	void unref_blas(RID p_blas) {
		if (!p_blas.is_valid()) {
			return;
		}
		uint32_t *count = blas_refs.getptr(p_blas);
		ERR_FAIL_NULL(count);
		if (--(*count) == 0) {
			blas_refs.erase(p_blas);
		}
	}

	// The BLAS an entry holds: none with mask 0, which a blended surface that casts no shadow has in the scene's TLAS (its
	// entry in the transparent TLAS holds the BLAS). disable_entry() takes mask 0 as holding no reference.
	static RID traced_blas(RID p_blas, uint32_t p_mask) {
		return p_mask != 0 ? p_blas : RID();
	}

	// Mask 0 and no BLAS: RenderingDevice leaves the entry out of the build.
	void disable_entry(RD::AccelerationStructureInstance &r_entry, bool p_transparent) {
		if (r_entry.mask == 0) {
			return;
		}
		if (p_transparent) {
			active_transparent--;
			changed_transparent.push_back(uint32_t(&r_entry - transparent.ptr()));
		} else {
			changed_tlas.push_back(uint32_t(&r_entry - tlas.ptr()));
			poses_dirty = true; // The GPU may hold its BLAS address, about to go.
		}
		unref_blas(r_entry.blas);
		r_entry.blas = RID();
		r_entry.mask = 0;
	}

	void disable_entries(LocalVector<RD::AccelerationStructureInstance> &r_entries, const Range &p_range, bool p_transparent) {
		for (uint32_t i = p_range.begin; i < p_range.begin + p_range.count; i++) {
			disable_entry(r_entries[i], p_transparent);
		}
	}

	void disable_jobs(const Range &p_range) {
		for (uint32_t i = p_range.begin; i < p_range.begin + p_range.count; i++) {
			if (job_live[i]) {
				job_live[i] = 0;
				for (uint32_t l = 0; l < RenderRaytracing::MM_RECORD_LEVELS; l++) {
					unref_blas(job_blas[i * RenderRaytracing::MM_RECORD_LEVELS + l]);
				}
			}
		}
	}

	void disable_cage_jobs(const Range &p_range) {
		uint64_t *keys = p_range.count > 0 ? cage_keys.ptrw() : nullptr;
		for (uint32_t i = p_range.begin; i < p_range.begin + p_range.count; i++) {
			if (cage_infos[i].live) {
				cage_infos[i].live = false;
				keys[i] = 0;
				const uint32_t *index = cage_job_by_key.getptr(cage_infos[i].key);
				if (index && *index == i) {
					cage_job_by_key.erase(cage_infos[i].key);
				}
			}
		}
	}

	void disable_slot(uint32_t p_rt_index) {
		Slot &slot = slots[p_rt_index];
		undo_plants_of(slot.parts); // Their entries get their masks back first.
		disable_entries(tlas, slot.tlas, false);
		disable_entries(transparent, slot.transparent, true);
		disable_jobs(slot.jobs);
		disable_cage_jobs(slot.cage_jobs);
		for (uint32_t i = slot.cage_runs.begin; i < slot.cage_runs.begin + slot.cage_runs.count; i++) {
			cage_runs[i].live = false;
		}
		unref_row_blocks(slot.blocks);
		disable_parts(slot.parts);
		if (flags[p_rt_index] & SLOT_ENABLED) {
			enabled--;
			enabled_instances -= slot.instances;
			enabled_primitives -= slot.primitives;
		}
		flags[p_rt_index] &= ~uint16_t(SLOT_ENABLED);
		drop_slot_buffers(p_rt_index); // No TLAS entry reads its rows now.
	}

	// The GPU's jobs in a range given up go: the run they name may be another slot's next.
	void forget_sent_cage_jobs(Range p_range) {
		p_range.count = p_range.capacity;
		cage_job_ranges.push_back(p_range);
	}

	// Gives the slot's ranges up, its entries disabled.
	void free_slot(uint32_t p_rt_index) {
		if (p_rt_index >= slots.size() || !(flags[p_rt_index] & SLOT_STATIC)) {
			return;
		}
		disable_slot(p_rt_index);
		Slot &slot = slots[p_rt_index];
		if (slot.cage_jobs.capacity > 0) {
			forget_sent_cage_jobs(slot.cage_jobs);
		}
		Range *ranges[POOL_MAX] = { &slot.tlas, &slot.transparent, &slot.rows, &slot.jobs, &slot.cage_jobs, &slot.cage_runs, &slot.merged, &slot.blocks, &slot.parts, &slot.places };
		for (uint32_t i = 0; i < POOL_MAX; i++) {
			pools[i].give(ranges[i]->begin, ranges[i]->capacity);
		}
		if (slot.emissive) {
			emissive.erase(p_rt_index);
		}
		slot = Slot();
		flags[p_rt_index] = 0;
	}

	// Forgets every slot; the next frame writes every instance again into fresh ranges.
	void reset() {
		clear_row_blocks();
		for (uint32_t i = 0; i < slots.size(); i++) {
			slots[i] = Slot();
			flags[i] = 0;
		}
		tlas.clear();
		tlas_owner.clear();
		tlas_bounds.clear();
		transparent.clear();
		transparent_owner.clear();
		rows.clear();
		motion.clear();
		material_slots.clear();
		jobs.clear();
		job_buffers.clear();
		job_blas.clear();
		job_owner.clear();
		job_live.clear();
		job_counts.clear();
		cage_jobs.clear();
		cage_infos.clear();
		cage_job_by_key.clear();
		cage_runs.clear();
		cage_runs_end = 0;
		changed_cage_runs.clear();
		cage_job_ranges.clear();
		cage_keys.clear();
		cage_scales.clear();
		cage_jobs_upload_all = true;
		changed_jobs.clear();
		send_all_jobs = true;
		merged.clear();
		part_merges.clear();
		free_part_merges.clear();
		part_merge_by_key.clear();
		parts.clear();
		part_records.clear();
		dirty_parts.clear();
		plants.clear();
		free_plants.clear();
		row_mirrors.clear();
		plant_groups.clear();
		posed_tlas.clear();
		posed_rows.clear();
		poses_dirty = true;
		parts_end = 0;
		copy_places.clear();
		copy_places_end = 0;
		tlas_end = transparent_end = rows_end = jobs_end = cage_jobs_end = merged_end = 0;
		dirty_rows.clear();
		dirty_motion.clear();
		upload_all = true;
		changed_tlas.clear();
		changed_transparent.clear();
		changed_all = true;
		for (GrowingRangePool &pool : pools) {
			pool.clear();
		}
		active_transparent = 0;
		enabled = 0;
		enabled_instances = 0;
		enabled_primitives = 0;
		emissive.clear();
		drop_all_buffers();
		blas_refs.clear();
		lost_blas.clear();
	}

	// Gives r_range p_count entries: its own when they fit, else others.
	bool place(Range &r_range, uint32_t p_count, Pool p_pool) {
		if (p_count <= r_range.capacity) {
			r_range.count = p_count;
			return false;
		}
		pools[p_pool].give(r_range.begin, r_range.capacity);
		r_range.begin = take(p_pool, p_count);
		r_range.capacity = p_count;
		r_range.count = p_count;
		return true;
	}
};

} // namespace RendererSceneRenderImplementation
