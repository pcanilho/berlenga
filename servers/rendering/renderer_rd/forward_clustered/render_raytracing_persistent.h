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

namespace RendererSceneRenderImplementation {

// Persistent instance slots (rendering/pathtracing/persistent_instances).
//
// Every traced mesh instance whose TLAS entries follow from its own state alone (no deformation, capture, camera
// billboard or mesh LOD) owns a slot, by rt_index, with fixed ranges of TLAS instances and geometry rows. So does a
// MultiMesh whose surfaces all expand to one TLAS entry per record, or to a GPU record job (multimesh_tlas_records.glsl,
// stage C: the slot keeps the job and its rows, and the job is queued again each frame as stored); its records'
// changes renew the instance's rt_generation (DEPENDENCY_CHANGED_MULTIMESH_DATA). The slot records the instance's rt_generation when written.
// Next frame, an instance whose generation is unchanged and whose slot is still live skips planning and writing:
// its entries stay in place and its rows stay on the GPU. Everything else (merged MultiMeshes, particles,
// procedural and deformed instances, decals) is written each frame after the persistent ranges, as before.
//
// What changes outside the instance invalidates by scope:
// - A changed material rewrites the slots whose rows use it (material_changed, from the material cache).
// - Mesh, readiness, pipeline, camera-layer, LOD, shadow-group and origin changes rewrite every slot (reset).
// - Slots not in this frame's instance list are disabled: their TLAS entries get mask 0, and RenderingDevice leaves
//   them out of the build.
struct RTPersistentInstances {
	enum SlotFlags : uint8_t {
		SLOT_STATIC = 1 << 0, // Owns ranges.
		SLOT_ENABLED = 1 << 1, // Its TLAS entries are live.
		SLOT_REWRITE = 1 << 2, // Written with motion: written again next frame, which may have none.
		SLOT_RESTS = 1 << 3, // Holds rested stand-ins (Slot::rest_mask): kept while they stay rested.
		SLOT_VALIDATE = 1 << 4, // BERLENGA_PERSISTENT_VALIDATE: would have been kept this frame; compared when written.
		SLOT_MERGED = 1 << 5, // Holds merged surfaces (Slot::merged): their BLASes are baked every frame while it is kept.
		SLOT_CAPTURED = 1 << 6, // Some of those are captured: kept once their captures are planned (slot_captures_hold()).
	};

	// What LocalVector clean holds for an instance.
	enum Clean : uint8_t {
		CLEAN_NO, // Written this frame.
		CLEAN_KEPT, // Neither planned nor written.
		CLEAN_VALIDATE, // BERLENGA_PERSISTENT_VALIDATE, until the check's serial pass turns it into CLEAN_NO.
		CLEAN_KEPT_PLANNED, // Kept, its captures planned as any (SLOT_CAPTURED).
	};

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
		uint32_t cage_mask = 0; // Of rest_mask, the surfaces whose cage corners are captured (animated cages).
		// Of rest_mask, the surfaces traced from a merged BLAS of their copies, which takes no cage (stage C3): whether
		// their corners are captured doesn't matter.
		uint32_t rest_merged_mask = 0;
		Range merged; // Merged surfaces (stage C3).
		Range blocks; // In block_refs: the shared row blocks its cage jobs read.
		uint32_t instances = 0; // Render info.
		uint32_t primitives = 0;
		bool emissive = false;
	};

	// By rt_index. Hot fields apart, so the per-instance check and the sweep touch little memory.
	LocalVector<uint64_t> generations;
	LocalVector<uint32_t> stamps; // build of the last frame the slot was in the instance list.
	LocalVector<uint8_t> flags;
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
	// Render info of the enabled slots, and of the slots written this frame (counted as they were written).
	uint64_t enabled_instances = 0;
	uint64_t enabled_primitives = 0;
	uint64_t written_instances = 0;
	uint64_t written_primitives = 0;

	// TLAS instances and geometry rows: [0, *_end) persistent ranges, then this frame's per-frame entries.
	LocalVector<RD::AccelerationStructureInstance> tlas;
	LocalVector<uint32_t> tlas_owner; // rt_index of each persistent entry.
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
	// GPU record jobs of the slots (stage C), queued again every frame by RenderRaytracing::_persistent_finish(). Their
	// entries are persistent row indices; job_blas holds each level's BLAS (RenderRaytracing::MM_RECORD_LEVELS a job), so
	// the address words can be encoded again when a BLAS moves (job_relocation_serial) and a freed one drops the slot.
	static constexpr uint32_t JOB_LEVELS = RenderRaytracing::MM_RECORD_LEVELS;
	LocalVector<RenderRaytracing::MMRecordJob> jobs;
	LocalVector<RID> job_buffers;
	LocalVector<RID> job_blas;
	LocalVector<uint32_t> job_owner;
	LocalVector<uint8_t> job_live;
	uint32_t jobs_end = 0;
	uint64_t job_relocation_serial = 0;
	// Tet cage jobs of the slots' animated cages (stage C4), queued again every frame by
	// RenderRaytracing::_persistent_queue_jobs() with this frame's corner words, levels and record offsets. Their
	// entry_base is a persistent row: a kept cage holds every level's tet rows, so a level switch only changes the job.
	struct CageJobInfo {
		const void *surf = nullptr; // Its surface cache: the cage capture and level key.
		RenderRaytracing::RTCageSurface *cage = nullptr; // Valid while the cages stay (cage_version is in global_key).
		uint64_t key = 0; // RenderRaytracing::cage_lod_levels key.
		AABB box; // The copy's world box, for its off-view level scale.
		uint32_t drawn = 0; // Drawn instance.
		float scale = 1.0f; // Tolerance factor (tet_cage_lod_off_view_scale off view).
		uint64_t record_address = 0; // Its MultiMesh's records, when it reads a shared row block (CageJob::persistent_rows).
		uint32_t owner = 0;
		bool live = false;
		bool fixed_level = false; // Own entries of the picked level only (a moving copy): no level switch.
	};
	LocalVector<RenderRaytracing::CageJob> cage_jobs;
	LocalVector<CageJobInfo> cage_infos;
	uint32_t cage_jobs_end = 0;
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
		uint32_t tlas = 0; // Its TLAS entry and row. While written: from the instance's first ones.
		uint32_t row = 0;
		RT_GeometryData geometry; // The row before its per-entry words (_push_tlas_entry()).
	};
	LocalVector<MergedInfo> merged;
	uint32_t merged_end = 0;
	bool upload_all = true;
	uint32_t garbage = 0; // TLAS entries and rows in ranges given up.
	uint32_t active_transparent = 0; // Persistent transparent entries with a BLAS.

	HashMap<uint32_t, LocalVector<RenderRaytracing::RTEmissiveCandidate>> emissive; // By rt_index; row-relative geometry_idx.
	HashMap<RID, uint32_t> blas_refs; // Live persistent entries per BLAS.
	// By rt_index: the mesh buffers the slot's rows read (geometry-streaming-pool.md "Step 5c"), held while it is enabled.
	HashMap<uint32_t, LocalVector<RID>> buffer_holds;
	LocalVector<RID> lost_blas; // Referenced BLASes freed since the last build.

	// Inputs every slot depends on.
	uint64_t global_key = 0;
	// The key's plain inputs as last seen, and how often each reset every slot since the last RT_TLAS_RESET line
	// (BERLENGA_TLAS_CPU_STATS); then a key change of any kind, new caster masks and a compaction.
	static constexpr uint32_t RESET_KEY_INPUTS = 11;
	static constexpr uint32_t RESET_ANY_KEY = 11;
	static constexpr uint32_t RESET_CASTER_MASKS = 12;
	static constexpr uint32_t RESET_COMPACT = 13;
	static constexpr uint32_t RESET_CAUSES = 14;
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
	};

	// Gives a merged surface's entry this frame's BLAS and geometry. A row word that the entry sets itself (facing flags,
	// layers, uniforms, material) isn't the bake's, so only the words of the bake that changed are written.
	void patch_merged(MergedInfo &r_info, const RT_GeometryData &p_geometry, RID p_blas) {
		RD::AccelerationStructureInstance &entry = tlas[r_info.tlas];
		if (entry.blas != p_blas) {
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
		block.begin = rows_end;
		block.count = p_rows.size();
		rows_end += block.count;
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
		garbage += block.count;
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
	}

	void ensure_slot(uint32_t p_rt_index) {
		if (p_rt_index < slots.size()) {
			return;
		}
		const uint32_t size = MAX(p_rt_index + 1, slots.size() + slots.size() / 2);
		const uint32_t old = slots.size();
		generations.resize(size);
		stamps.resize(size);
		flags.resize(size);
		slots.resize(size);
		lod_keep.resize(size);
		for (uint32_t i = old; i < size; i++) {
			lod_keep[i] = Vector4(0, 0, 0, Math::INF);
			generations[i] = 0;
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
		if (p_rt_index >= slots.size() || (flags[p_rt_index] & (SLOT_STATIC | SLOT_ENABLED | SLOT_REWRITE)) != (SLOT_STATIC | SLOT_ENABLED) ||
				generations[p_rt_index] != p_generation) {
			return false;
		}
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
		if ((flags[p_rt_index] & (SLOT_ENABLED | SLOT_REWRITE)) != SLOT_ENABLED) {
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

	// Mask 0 and no BLAS: RenderingDevice leaves the entry out of the build. Live entries never have mask 0.
	void disable_entry(RD::AccelerationStructureInstance &r_entry, bool p_transparent) {
		if (r_entry.mask == 0) {
			return;
		}
		if (p_transparent) {
			active_transparent--;
			changed_transparent.push_back(uint32_t(&r_entry - transparent.ptr()));
		} else {
			changed_tlas.push_back(uint32_t(&r_entry - tlas.ptr()));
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
		for (uint32_t i = p_range.begin; i < p_range.begin + p_range.count; i++) {
			if (cage_infos[i].live) {
				cage_infos[i].live = false;
				const uint32_t *index = cage_job_by_key.getptr(cage_infos[i].key);
				if (index && *index == i) {
					cage_job_by_key.erase(cage_infos[i].key);
				}
			}
		}
	}

	void disable_slot(uint32_t p_rt_index) {
		Slot &slot = slots[p_rt_index];
		disable_entries(tlas, slot.tlas, false);
		disable_entries(transparent, slot.transparent, true);
		disable_jobs(slot.jobs);
		disable_cage_jobs(slot.cage_jobs);
		unref_row_blocks(slot.blocks);
		if (flags[p_rt_index] & SLOT_ENABLED) {
			enabled--;
			enabled_instances -= slot.instances;
			enabled_primitives -= slot.primitives;
		}
		flags[p_rt_index] &= ~uint8_t(SLOT_ENABLED);
		drop_slot_buffers(p_rt_index); // No TLAS entry reads its rows now.
	}

	// Gives the slot's ranges up; their entries are disabled and count as garbage until the next reset.
	void free_slot(uint32_t p_rt_index) {
		if (p_rt_index >= slots.size() || !(flags[p_rt_index] & SLOT_STATIC)) {
			return;
		}
		disable_slot(p_rt_index);
		Slot &slot = slots[p_rt_index];
		garbage += slot.tlas.capacity + slot.transparent.capacity + slot.rows.capacity + slot.jobs.capacity + slot.cage_jobs.capacity + slot.merged.capacity + slot.blocks.capacity;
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
		cage_jobs.clear();
		cage_infos.clear();
		cage_job_by_key.clear();
		merged.clear();
		tlas_end = transparent_end = rows_end = jobs_end = cage_jobs_end = merged_end = 0;
		dirty_rows.clear();
		upload_all = true;
		changed_tlas.clear();
		changed_transparent.clear();
		changed_all = true;
		garbage = 0;
		active_transparent = 0;
		enabled = 0;
		enabled_instances = 0;
		enabled_primitives = 0;
		emissive.clear();
		drop_all_buffers();
		blas_refs.clear();
		lost_blas.clear();
	}

	// Allocates p_count entries at the end of a persistent region, or keeps r_range when they fit.
	static bool place(Range &r_range, uint32_t p_count, uint32_t &r_end, uint32_t &r_garbage) {
		if (p_count <= r_range.capacity && r_range.capacity > 0) {
			r_range.count = p_count;
			return false;
		}
		r_garbage += r_range.capacity;
		r_range.begin = r_end;
		r_range.capacity = p_count;
		r_range.count = p_count;
		r_end += p_count;
		return true;
	}
};

} // namespace RendererSceneRenderImplementation
