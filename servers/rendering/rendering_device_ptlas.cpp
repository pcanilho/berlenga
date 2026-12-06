/**************************************************************************/
/*  rendering_device_ptlas.cpp                                            */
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

// Partitioned TLASes (VK_NV_partitioned_acceleration_structure), docs/ideas/partitioned-tlas.md. Every TLAS is one
// in that mode. The caller's instance at key k is the structure's instance k; each build sends only the records that
// differ from what the structure holds, so only the partitions they touch are rebuilt. Partitions are ground cells, or
// the caller's groups (streaming cells: AccelerationStructureInstance::partition_group), so a cell that loads or unloads
// rebuilds only its own partition; instances that change every build live in the global partition, so they don't
// rebuild their cell each frame.

#include "rendering_device.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"

// Partitions per TLAS and instances per partition: capacities fixed at creation.
static constexpr uint32_t PTLAS_MAX_PARTITIONS = 1024;
static constexpr uint32_t PTLAS_MIN_PER_PARTITION = 1024;
// The global partition's origin follows the build origin once it is this far away (its movers are rewritten).
static constexpr real_t PTLAS_GLOBAL_REBASE = 1024.0;
// Builds in a row with a record sent that move an instance to the global partition, and builds without one that
// bring it back to its cell (vk_partitioned_tlas's "dynamic objects in the global partition", with hysteresis).
static constexpr uint8_t PTLAS_GLOBAL_AFTER = 2;
static constexpr uint32_t PTLAS_CELL_AFTER = 60;
// The log of rebuilt BLASes is cut past this; TLASes that were behind start again from empty.
static constexpr uint32_t PTLAS_REBUILT_LOG_MAX = 1 << 16;

static uint32_t _ptlas_hit_sbt_offset(RenderingDevice::HitShaderBindingTableRange p_range) {
	return uint32_t(uint64_t(p_range) & 0xFFFFFFFF);
}

bool RenderingDevice::_ptlas_enabled() const {
	return driver->get_partitioned_tlas_capabilities().enabled;
}

void RenderingDevice::_ptlas_note_rebuilt(RID p_blas) {
	if (!_ptlas_enabled()) {
		return;
	}
	if (ptlas_rebuilt.size() >= PTLAS_REBUILT_LOG_MAX) {
		ptlas_rebuilt_base += ptlas_rebuilt.size();
		ptlas_rebuilt.clear();
	}
	ptlas_rebuilt.push_back(p_blas);
}

void RenderingDevice::_ptlas_state_create(AccelerationStructure *p_tlas) {
	const RDD::PartitionedTLASCapabilities &caps = driver->get_partitioned_tlas_capabilities();
	PTLASState *state = memnew(PTLASState);
	const uint32_t max_instances = MAX(p_tlas->max_instance_count, 1u);
	state->partition_count = MAX(MIN(MIN(caps.max_partition_count, PTLAS_MAX_PARTITIONS), max_instances), 1u);
	state->max_per_partition = MIN(MAX(max_instances / 16, PTLAS_MIN_PER_PARTITION), max_instances);
	state->cell_size = MAX(real_t(GLOBAL_GET("rendering/pathtracing/partitioned_tlas_cell_size")), real_t(1.0));
	p_tlas->ptlas = state;
}

void RenderingDevice::_ptlas_free(AccelerationStructure *p_acceleration_structure, RID p_id) {
	if (p_acceleration_structure->ptlas) {
		memdelete(p_acceleration_structure->ptlas);
		p_acceleration_structure->ptlas = nullptr;
	}
	if (p_acceleration_structure->cluster_view) {
		ptlas_cluster_views.erase(p_id);
	}
}

Error RenderingDevice::_ptlas_write(AccelerationStructure *p_tlas, RID p_tlas_id, Span<AccelerationStructureInstance> p_instances, Span<uint32_t> p_changed, bool p_all, const Vector3 &p_origin, LocalVector<RDG::ResourceTracker *> *r_blas_trackers, RDG::RecordedAccelerationStructureBuild &r_build, bool &r_skip, RID p_gpu_records, uint32_t p_gpu_count) {
	PTLASState &st = *p_tlas->ptlas;
	const RDD::PartitionedTLASCapabilities &caps = driver->get_partitioned_tlas_capabilities();
	const bool translate = caps.translation_record_size != 0;
	const uint32_t max = p_tlas->max_instance_count;
	ERR_FAIL_COND_V_MSG(uint64_t(p_instances.size()) + p_gpu_count > max, ERR_INVALID_PARAMETER, "Exceeded the maximum amount of instances allowed in the TLAS.");
	Buffer *gpu_records = nullptr;
	if (p_gpu_count > 0) {
		gpu_records = _get_buffer_from_owner(p_gpu_records);
		ERR_FAIL_NULL_V_MSG(gpu_records, ERR_INVALID_PARAMETER, "TLAS records buffer written on the GPU is not valid.");
		ERR_FAIL_COND_V_MSG(uint64_t(p_gpu_count) * caps.write_record_size > gpu_records->size, ERR_INVALID_PARAMETER, "TLAS records buffer written on the GPU is smaller than its records.");
	}
	// This build's GPU block follows the CPU's keys; the last one's keys that no record covers now get disabled.
	const uint32_t gpu_first = p_instances.size();
	const uint32_t gpu_end = gpu_first + p_gpu_count;
	const uint32_t old_gpu_first = st.gpu_first;
	const uint32_t old_gpu_end = st.gpu_first + st.gpu_count;
	const uint32_t write_size = caps.write_record_size;
	const uint32_t update_size = caps.update_record_size;
	r_skip = false;

	// From empty: the first build, after a failed one, when BLAS storage moved (every address changes) and when this
	// TLAS fell behind the log of rebuilt BLASes.
	const bool from_empty = !st.built || st.relocation_serial != acceleration_structure_compaction.relocation_serial || st.rebuilt_cursor < ptlas_rebuilt_base;
	st.built = false; // Until this build is recorded.
	const uint32_t build = ++st.builds;

	if (from_empty) {
		st.records.resize(uint64_t(max) * write_size);
		memset(st.records.ptr(), 0, st.records.size());
		st.blases.clear();
		st.blases.resize(max);
		st.partition.resize(max);
		st.last_op.resize(max);
		st.streak.resize(max);
		st.stamp.resize(max);
		st.forced.resize(max);
		st.user_next.resize(max);
		st.user_prev.resize(max);
		st.global_position.resize(max);
		st.group.resize(max);
		for (uint32_t i = 0; i < max; i++) {
			st.group[i] = -1;
			st.partition[i] = PTLASState::GLOBAL;
			st.last_op[i] = 0;
			st.streak[i] = 0;
			st.stamp[i] = 0;
			st.forced[i] = 0;
			st.user_next[i] = PTLASState::NONE;
			st.user_prev[i] = PTLASState::NONE;
			st.global_position[i] = PTLASState::NONE;
		}
		st.users.clear();
		st.cells.clear();
		st.groups.clear();
		st.partition_cells.resize(st.partition_count);
		st.partition_groups.resize(st.partition_count);
		st.partition_origins.resize(st.partition_count);
		st.partition_translations.resize(st.partition_count);
		st.partition_translation_sent.resize(st.partition_count);
		for (uint32_t i = 0; i < st.partition_count; i++) {
			st.partition_translation_sent[i] = 0;
		}
		st.global_origin = translate ? p_origin : Vector3();
		st.global_translation_sent = false;
		st.partition_sizes.resize(st.partition_count);
		for (uint32_t i = 0; i < st.partition_count; i++) {
			st.partition_sizes[i] = 0;
		}
		st.free_partitions.clear();
		st.partitions_used = 0;
		st.global.clear();
		st.key_count = 0;
		st.gpu_first = 0;
		st.gpu_count = 0;
	}

	// --- Candidates ---
	st.queue.clear();
	const auto queue = [&](uint32_t p_key, bool p_forced) {
		if (st.stamp[p_key] != build) {
			st.stamp[p_key] = build;
			st.forced[p_key] = 0;
			st.queue.push_back(p_key);
		}
		if (p_forced) {
			st.forced[p_key] = 1;
		}
	};
	const auto queue_users = [&](RID p_blas) {
		const uint32_t *first = st.users.getptr(p_blas);
		for (uint32_t key = first ? *first : PTLASState::NONE; key != PTLASState::NONE; key = st.user_next[key]) {
			queue(key, true);
		}
	};

	if (from_empty || p_all) {
		const uint32_t end = from_empty ? max : MAX(st.key_count, uint32_t(p_instances.size()));
		for (uint32_t key = 0; key < end; key++) {
			queue(key, from_empty);
		}
	} else {
		for (const uint32_t key : p_changed) {
			ERR_FAIL_COND_V(key >= p_instances.size(), ERR_INVALID_PARAMETER);
			queue(key, false);
		}
		// Keys past the end are gone.
		for (uint32_t key = p_instances.size(); key < st.key_count; key++) {
			if (st.blases[key].is_valid()) {
				queue(key, false);
			}
		}
	}
	if (!from_empty) {
		// BLASes rebuilt in place since the last build: same record, new bounds. Cluster BLASes are every frame.
		for (uint64_t i = st.rebuilt_cursor - ptlas_rebuilt_base; i < ptlas_rebuilt.size(); i++) {
			queue_users(ptlas_rebuilt[i]);
		}
		for (const RID &view : ptlas_cluster_views) {
			queue_users(view);
		}
		// Instances quiet for long enough go back to their cell.
		for (const uint32_t key : st.global) {
			if (build - st.last_op[key] > PTLAS_CELL_AFTER) {
				queue(key, false);
			}
		}
	}
	// Keys the last GPU block held and this one doesn't: disabled below unless the CPU writes them.
	if (!from_empty) {
		for (uint32_t key = old_gpu_first; key < old_gpu_end && key < max; key++) {
			if (key < gpu_first || key >= gpu_end) {
				queue(key, false);
			}
		}
	}
	// The global partition re-bases when the build origin has gone far from it: its records are written again. With
	// records written on the GPU it follows the origin, so theirs (relative to it) need no translation of their own.
	const real_t rebase_distance = p_gpu_count > 0 ? real_t(0) : real_t(PTLAS_GLOBAL_REBASE);
	if (translate && !from_empty && (p_origin - st.global_origin).length() > rebase_distance) {
		st.global_origin = p_origin;
		for (const uint32_t key : st.global) {
			queue(key, true);
		}
	}
	st.rebuilt_cursor = ptlas_rebuilt_base + ptlas_rebuilt.size();
	st.key_count = p_instances.size();

	// --- Bookkeeping helpers ---
	const auto unlink_user = [&](uint32_t p_key) {
		const RID blas = st.blases[p_key];
		if (!blas.is_valid()) {
			return;
		}
		const uint32_t prev = st.user_prev[p_key];
		const uint32_t next = st.user_next[p_key];
		if (prev != PTLASState::NONE) {
			st.user_next[prev] = next;
		} else if (next != PTLASState::NONE) {
			st.users[blas] = next;
		} else {
			st.users.erase(blas);
		}
		if (next != PTLASState::NONE) {
			st.user_prev[next] = prev;
		}
		st.user_prev[p_key] = PTLASState::NONE;
		st.user_next[p_key] = PTLASState::NONE;
		st.blases[p_key] = RID();
	};
	const auto link_user = [&](uint32_t p_key, RID p_blas) {
		uint32_t *first = st.users.getptr(p_blas);
		st.user_prev[p_key] = PTLASState::NONE;
		if (first) {
			st.user_next[p_key] = *first;
			st.user_prev[*first] = p_key;
			*first = p_key;
		} else {
			st.user_next[p_key] = PTLASState::NONE;
			st.users.insert(p_blas, p_key);
		}
		st.blases[p_key] = p_blas;
	};
	// Takes p_key out of its partition (or the global list).
	const auto leave = [&](uint32_t p_key) {
		const uint32_t partition = st.partition[p_key];
		if (partition != PTLASState::GLOBAL) {
			if (--st.partition_sizes[partition] == 0) {
				if (st.partition_groups[partition] >= 0) {
					st.groups.erase(st.partition_groups[partition]);
				} else {
					st.cells.erase(st.partition_cells[partition]);
				}
				st.free_partitions.push_back(partition);
			}
		} else if (st.global_position[p_key] != PTLASState::NONE) {
			const uint32_t position = st.global_position[p_key];
			const uint32_t last = st.global[st.global.size() - 1];
			st.global[position] = last;
			st.global_position[last] = position;
			st.global.resize(st.global.size() - 1);
			st.global_position[p_key] = PTLASState::NONE;
		}
		st.partition[p_key] = PTLASState::GLOBAL;
	};
	const auto enter = [&](uint32_t p_key, uint32_t p_partition) {
		st.partition[p_key] = p_partition;
		if (p_partition != PTLASState::GLOBAL) {
			st.partition_sizes[p_partition]++;
		} else {
			st.global_position[p_key] = st.global.size();
			st.global.push_back(p_key);
		}
	};
	// The partition of the instance's group, or of the ground cell holding its origin, given one when it has none;
	// GLOBAL when none is left or it's full.
	const auto cell_partition = [&](const AccelerationStructureInstance &p_instance, uint32_t p_current) -> uint32_t {
		const Vector3 origin = p_instance.transform.origin + p_origin;
		const int32_t group = p_instance.partition_group;
		const int64_t cx = int64_t(Math::floor(origin.x / st.cell_size));
		const int64_t cz = int64_t(Math::floor(origin.z / st.cell_size));
		const uint64_t cell = (uint64_t(uint32_t(int32_t(cx))) << 32) | uint64_t(uint32_t(int32_t(cz)));
		const uint32_t *found = group >= 0 ? st.groups.getptr(group) : st.cells.getptr(cell);
		if (found) {
			return (*found == p_current || st.partition_sizes[*found] < st.max_per_partition) ? *found : PTLASState::GLOBAL;
		}
		uint32_t partition;
		if (!st.free_partitions.is_empty()) {
			partition = st.free_partitions[st.free_partitions.size() - 1];
			st.free_partitions.resize(st.free_partitions.size() - 1);
		} else if (st.partitions_used < st.partition_count) {
			partition = st.partitions_used++;
		} else {
			return PTLASState::GLOBAL;
		}
		if (group >= 0) {
			st.groups.insert(group, partition);
		} else {
			st.cells.insert(cell, partition);
		}
		st.partition_cells[partition] = cell;
		st.partition_groups[partition] = group;
		// Its records are relative to its cell's corner (a group's: the corner under its first instance).
		st.partition_origins[partition] = translate ? Vector3(real_t(cx) * st.cell_size, 0, real_t(cz) * st.cell_size) : Vector3();
		st.partition_translation_sent[partition] = 0;
		return partition;
	};

	// A write record of p_instance (its transform relative to p_origin) in p_partition: relative to the partition's
	// origin when partitions translate.
	const auto encode_write = [&](uint8_t *r_dst, RDD::AccelerationStructureInstance p_instance, uint32_t p_key, uint32_t p_partition) {
		if (translate) {
			const Vector3 &partition_origin = p_partition == PTLASState::GLOBAL ? st.global_origin : st.partition_origins[p_partition];
			p_instance.transform.origin = (p_instance.transform.origin + p_origin) - partition_origin;
		}
		driver->ptlas_encode_write(r_dst, p_instance, p_key, p_partition);
	};

	// --- Records ---
	thread_local LocalVector<uint8_t> writes;
	thread_local LocalVector<uint8_t> updates;
	thread_local LocalVector<uint8_t> record;
	writes.clear();
	updates.clear();
	record.resize(write_size);
	uint32_t write_count = 0;
	uint32_t update_count = 0;

	RID last_blas;
	RDD::AccelerationStructureID last_blas_driver_id;
	for (const uint32_t key : st.queue) {
		const bool live = key < p_instances.size() && p_instances[key].mask != 0 && p_instances[key].blas.is_valid();
		uint8_t *stored = st.records.ptr() + uint64_t(key) * write_size;
		const bool was_live = st.blases[key].is_valid();
		const bool was_gpu = !from_empty && key >= old_gpu_first && key < old_gpu_end;

		if (key >= gpu_first && key < gpu_end) {
			// The GPU writes it this build: only the CPU's bookkeeping lets go of it.
			if (was_live) {
				unlink_user(key);
				leave(key);
			}
			st.group[key] = -1;
			st.last_op[key] = 0;
			st.streak[key] = 0;
			continue;
		}
		if (!live) {
			if (was_live || from_empty || was_gpu) {
				// A disabled record, kept in the global partition.
				unlink_user(key);
				leave(key);
				st.group[key] = -1;
				RDD::AccelerationStructureInstance disabled;
				driver->ptlas_encode_write(record.ptr(), disabled, key, PTLASState::GLOBAL);
				memcpy(stored, record.ptr(), write_size);
				writes.resize(uint64_t(write_count + 1) * write_size);
				memcpy(writes.ptr() + uint64_t(write_count) * write_size, record.ptr(), write_size);
				write_count++;
				st.last_op[key] = 0;
				st.streak[key] = 0;
			}
			continue;
		}

		const AccelerationStructureInstance &rd_instance = p_instances[key];
		ERR_FAIL_COND_V_MSG(!rd_instance.hit_sbt_range, ERR_INVALID_PARAMETER, "Instance " + itos(key) + " has an invalid hit shader binding table range.");
		if (rd_instance.blas != last_blas) {
			const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(rd_instance.blas);
			ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "Instance " + itos(key) + " references a BLAS that is not valid.");
			ERR_FAIL_COND_V(blas->type != RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, ERR_INVALID_PARAMETER);
			ERR_FAIL_COND_V_MSG(blas->invalidated, ERR_INVALID_PARAMETER, "BLAS either has not been built yet, or has been invalidated by an operation and needs to be rebuilt.");
			last_blas = rd_instance.blas;
			last_blas_driver_id = blas->driver_id;
		}
		RDD::AccelerationStructureInstance rdd_instance;
		rdd_instance.transform = rd_instance.transform;
		rdd_instance.id = rd_instance.id;
		rdd_instance.mask = rd_instance.mask;
		rdd_instance.hit_sbt_offset = _ptlas_hit_sbt_offset(rd_instance.hit_sbt_range);
		rdd_instance.flags = rd_instance.flags;
		rdd_instance.blas = last_blas_driver_id;

		const uint32_t current = st.partition[key];
		const bool same_blas = was_live && st.blases[key] == rd_instance.blas;
		RDD::PTLASRecordDifference difference = RDD::PTLAS_RECORD_DIFFERENT;
		if (was_live && !was_gpu) {
			encode_write(record.ptr(), rdd_instance, key, current);
			difference = driver->ptlas_compare_writes(record.ptr(), stored);
		}
		const bool quiet = build - st.last_op[key] > PTLAS_CELL_AFTER;
		const bool forced = st.forced[key] && same_blas;
		if (was_live && st.group[key] != rd_instance.partition_group) {
			// Into or out of a streaming cell: the same record in another partition.
			difference = RDD::PTLAS_RECORD_DIFFERENT;
		}
		st.group[key] = rd_instance.partition_group;

		if (difference == RDD::PTLAS_RECORD_SAME && !forced) {
			// Nothing to send, unless it's in the global partition and has been still long enough to go home.
			if (current != PTLASState::GLOBAL || !quiet) {
				continue;
			}
			const uint32_t home = cell_partition(rd_instance, current);
			if (home == PTLASState::GLOBAL) {
				continue;
			}
			leave(key);
			enter(key, home);
			encode_write(record.ptr(), rdd_instance, key, home);
			memcpy(stored, record.ptr(), write_size);
			writes.resize(uint64_t(write_count + 1) * write_size);
			memcpy(writes.ptr() + uint64_t(write_count) * write_size, record.ptr(), write_size);
			write_count++;
			// Not a change of its own: its streak and last record stay.
			continue;
		}

		// A record goes out: count the streak.
		st.streak[key] = st.last_op[key] + 1 == build ? uint8_t(MIN(st.streak[key] + 1, 255)) : uint8_t(1);
		st.last_op[key] = build;

		if (difference == RDD::PTLAS_RECORD_BLAS_ONLY && !forced && (current == PTLASState::GLOBAL || st.streak[key] < PTLAS_GLOBAL_AFTER)) {
			// A BLAS swap on an instance that didn't move: the update keeps its partition.
			unlink_user(key);
			link_user(key, rd_instance.blas);
			memcpy(stored, record.ptr(), write_size);
			updates.resize(uint64_t(update_count + 1) * update_size);
			driver->ptlas_encode_update(updates.ptr() + uint64_t(update_count) * update_size, rdd_instance, key);
			update_count++;
			continue;
		}

		// Movers (records in consecutive builds) go global and stay there until quiet; others go to their cell.
		uint32_t target;
		if (st.streak[key] >= PTLAS_GLOBAL_AFTER || (was_live && current == PTLASState::GLOBAL && !quiet)) {
			target = PTLASState::GLOBAL;
		} else {
			target = cell_partition(rd_instance, was_live ? current : PTLASState::NONE);
		}
		if (!was_live || target != current) {
			leave(key);
			enter(key, target);
		}
		if (!same_blas) {
			unlink_user(key);
			link_user(key, rd_instance.blas);
		}
		encode_write(record.ptr(), rdd_instance, key, target);
		memcpy(stored, record.ptr(), write_size);
		writes.resize(uint64_t(write_count + 1) * write_size);
		memcpy(writes.ptr() + uint64_t(write_count) * write_size, record.ptr(), write_size);
		write_count++;
	}

	// Partition translations that differ from the ones sent: every partition when the build origin moved.
	thread_local LocalVector<uint8_t> translations;
	translations.clear();
	uint32_t translation_count = 0;
	if (translate) {
		const uint32_t translation_size = caps.translation_record_size;
		const auto translation = [&](uint32_t p_partition, const Vector3 &p_value) {
			translations.resize(uint64_t(translation_count + 1) * translation_size);
			driver->ptlas_encode_translation(translations.ptr() + uint64_t(translation_count) * translation_size, p_partition, p_value);
			translation_count++;
		};
		for (uint32_t partition = 0; partition < st.partitions_used; partition++) {
			if (st.partition_sizes[partition] == 0) {
				continue;
			}
			const Vector3 value = st.partition_origins[partition] - p_origin;
			if (!st.partition_translation_sent[partition] || st.partition_translations[partition] != value) {
				st.partition_translations[partition] = value;
				st.partition_translation_sent[partition] = 1;
				translation(partition, value);
			}
		}
		const Vector3 global_value = st.global_origin - p_origin;
		if (!st.global_translation_sent || st.global_translation != global_value) {
			st.global_translation = global_value;
			st.global_translation_sent = true;
			translation(PTLASState::GLOBAL, global_value);
		}
	}

	// Graph links for tracked builds (tlas_build()), over every live instance as a regular TLAS does.
	if (r_blas_trackers != nullptr) {
		_tlas_remove_blas_dependencies(p_tlas, p_tlas_id);
		for (const AccelerationStructureInstance &instance : p_instances) {
			if (instance.mask == 0 || !instance.blas.is_valid() || p_tlas->acceleration_structure_dependencies.has(instance.blas)) {
				continue;
			}
			AccelerationStructure *blas = acceleration_structure_owner.get_or_null(instance.blas);
			p_tlas->acceleration_structure_dependencies.insert(instance.blas);
			blas->acceleration_structure_dependencies.insert(p_tlas_id);
			if (blas->draw_tracker != nullptr) {
				r_blas_trackers->push_back(blas->draw_tracker);
			}
		}
	}
#ifdef DEV_ENABLED
	p_tlas->batch_blases.clear();
#endif

	st.last_writes = write_count;
	st.last_updates = update_count;
	p_tlas->invalidated = false;
	st.relocation_serial = acceleration_structure_compaction.relocation_serial;
	st.gpu_first = gpu_first;
	st.gpu_count = p_gpu_count;
	if (write_count == 0 && update_count == 0 && translation_count == 0 && p_gpu_count == 0) {
		st.built = true;
		r_skip = true;
		return OK;
	}

	// --- Staging: write records, update records, header ---
	const uint32_t alignment = MAX(caps.record_alignment, 1u);
	const auto align = [alignment](uint64_t p_offset) { return (p_offset + alignment - 1) / alignment * alignment; };
	// The GPU's write records follow the CPU's in the same block.
	const uint64_t cpu_writes_bytes = uint64_t(write_count) * write_size;
	const uint64_t writes_bytes = cpu_writes_bytes + uint64_t(p_gpu_count) * write_size;
	const uint64_t updates_bytes = uint64_t(update_count) * update_size;
	const uint64_t translations_bytes = uint64_t(translation_count) * caps.translation_record_size;
	const uint64_t updates_at = align(writes_bytes);
	const uint64_t translations_at = align(updates_at + updates_bytes);
	const uint64_t header_at = align(translations_at + translations_bytes);
	const uint64_t total = header_at + caps.header_size + alignment;
	ERR_FAIL_COND_V(total > UINT32_MAX, ERR_OUT_OF_MEMORY);

	uint32_t buffer_index = 0;
	uint32_t offset = 0;
	Error err = _tlas_instance_staging(p_tlas, uint32_t(total), buffer_index, offset);
	ERR_FAIL_COND_V(err != OK, err);
	const AccelerationStructure::InstanceBuffer &staging = p_tlas->instance_buffers[buffer_index];
	const uint64_t base = align(offset);
	// Bulk copies: staging is write-combined memory.
	memcpy(staging.data_ptr + base, writes.ptr(), cpu_writes_bytes);
	if (updates_bytes > 0) {
		memcpy(staging.data_ptr + base + updates_at, updates.ptr(), updates_bytes);
	}
	if (translations_bytes > 0) {
		memcpy(staging.data_ptr + base + translations_at, translations.ptr(), translations_bytes);
	}
	thread_local LocalVector<uint8_t> header;
	header.resize(caps.header_size);
	driver->ptlas_encode_header(header.ptr(), staging.driver_id, base, write_count + p_gpu_count, base + updates_at, update_count, base + translations_at, translation_count);
	memcpy(staging.data_ptr + base + header_at, header.ptr(), caps.header_size);

	if (p_gpu_count > 0) {
		// After the commands that wrote them (any recorded before the batch), as TLASBuild::appended_records are.
		thread_local LocalVector<RDG::RecordedBufferCopy> copies;
		copies.clear();
		RDG::RecordedBufferCopy copy;
		copy.source = gpu_records->driver_id;
		copy.region.src_offset = 0;
		copy.region.dst_offset = base + cpu_writes_bytes;
		copy.region.size = uint64_t(p_gpu_count) * write_size;
		copies.push_back(copy);
		draw_graph.add_full_barrier();
		acceleration_structure_batch.copies_recorded = true;
		draw_graph.add_buffer_update_untracked(staging.driver_id, copies);
	}

	r_build.instance_buffer = staging.driver_id;
	r_build.instance_offset = uint32_t(base + header_at);
	r_build.instance_count = from_empty ? RDD::PTLAS_BUILD_FROM_EMPTY : 0;
	st.built = true;
	return OK;
}
