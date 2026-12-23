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
// differ from what the structure holds, so only the partitions they touch are rebuilt. Partitions are ground zones
// sized by instance count (PTLASZones, after NVIDIA's RTX Mega Geometry forest demo); instances that change every build
// live in the global partition, so they don't rebuild their zone's partition each frame. Records the GPU writes get
// zones of their own each build (acceleration_structure_tlas_place_gpu_records()).

#include "rendering_device.h"

#include "core/config/project_settings.h"
#include "core/math/math_funcs.h"
#include "core/os/os.h"

// Partitions per TLAS: a capacity fixed at creation. NVIDIA's demo places 60 million plants in zones of 1024 instances.
static constexpr uint32_t PTLAS_MAX_PARTITIONS = 4096;
// The global partition's origin follows the build origin once it is this far away (its movers are rewritten).
static constexpr real_t PTLAS_GLOBAL_REBASE = 1024.0;
// Builds in a row with a record sent that move an instance to the global partition, and builds without one that
// bring it back to its zone (vk_partitioned_tlas's "dynamic objects in the global partition", with hysteresis). A
// full partition's instances wait there as long before they try again.
static constexpr uint8_t PTLAS_GLOBAL_AFTER = 2;
static constexpr uint32_t PTLAS_CELL_AFTER = 60;
// The log of rebuilt BLASes is cut past this; TLASes that were behind start again from empty.
static constexpr uint32_t PTLAS_REBUILT_LOG_MAX = 1 << 16;

// What a build does with a queued instance (PTLASState::action).
enum PTLASAction : uint8_t {
	PTLAS_SKIP, // Nothing to send.
	PTLAS_GPU, // The GPU writes it this build.
	PTLAS_DISABLE, // Gone: a disabled record.
	PTLAS_UPDATE, // A BLAS swap in place.
	PTLAS_GLOBAL, // A write into the global partition (it moves every build).
	PTLAS_HOME, // A write into its zone's partition.
	PTLAS_HOME_QUIET, // Back from the global partition after it went quiet: a write only if its partition takes it.
};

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
	const uint32_t target = uint32_t(CLAMP(int(GLOBAL_GET("rendering/pathtracing/partitioned_tlas_partition_instances")), 64, 65536));
	// Room past the split count: a zone that can't split (a leaf) and records the GPU writes may hold more.
	state->max_per_partition = MIN(MAX(max_instances / 16, target * 2), max_instances);
	const real_t zone_size = MAX(real_t(GLOBAL_GET("rendering/pathtracing/partitioned_tlas_zone_size")), real_t(1.0));
	state->zones.reset(zone_size, target, MIN(target * 2, state->max_per_partition), target / 2);
	state->partition_keys.resize(state->partition_count);
	state->partition_owner.resize(state->partition_count);
	state->partition_gpu.resize(state->partition_count);
	state->partition_origins.resize(state->partition_count);
	state->partition_translations.resize(state->partition_count);
	state->partition_translation_sent.resize(state->partition_count);
	for (uint32_t p = 0; p < state->partition_count; p++) {
		state->partition_owner[p] = PTLASZones::NO_NODE;
		state->partition_gpu[p] = 0;
		state->partition_translation_sent[p] = 0;
	}
	// Taken from the back: partition 0 first.
	for (uint32_t p = state->partition_count; p > 0; p--) {
		state->free_partitions.push_back(p - 1);
	}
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

uint32_t RenderingDevice::PTLASState::take_partition(uint64_t p_owner, bool p_gpu, const Vector3 &p_origin) {
	if (free_partitions.is_empty()) {
		return GLOBAL;
	}
	const uint32_t taken = free_partitions[free_partitions.size() - 1];
	free_partitions.resize(free_partitions.size() - 1);
	partition_owner[taken] = p_owner;
	partition_gpu[taken] = p_gpu ? 1 : 0;
	partition_origins[taken] = p_origin;
	return taken;
}

void RenderingDevice::PTLASState::give_back_partition(uint32_t p_partition) {
	if (partition_owner[p_partition] == PTLASZones::NO_NODE && !partition_gpu[p_partition]) {
		return;
	}
	partition_owner[p_partition] = PTLASZones::NO_NODE;
	partition_gpu[p_partition] = 0;
	free_partitions.push_back(p_partition);
}

void RenderingDevice::PTLASState::give_back_gpu_partitions() {
	for (const KeyValue<uint64_t, uint32_t> &zone : gpu_zones) {
		give_back_partition(zone.value);
	}
	gpu_zones.clear();
}

void RenderingDevice::acceleration_structure_tlas_place_gpu_records(RID p_tlas, const Vector3 &p_origin, Span<Vector3> p_centers, Span<uint32_t> p_counts, uint32_t *r_partitions) {
	ERR_FAIL_COND(p_centers.size() != p_counts.size());
	for (uint32_t i = 0; i < p_centers.size(); i++) {
		r_partitions[i] = PTLASState::GLOBAL;
	}
	AccelerationStructure *tlas = acceleration_structure_owner.get_or_null(p_tlas);
	ERR_FAIL_NULL(tlas);
	if (!tlas->ptlas) {
		return;
	}
	PTLASState &st = *tlas->ptlas;
	const bool translate = driver->get_partitioned_tlas_capabilities().translation_record_size != 0;
	thread_local LocalVector<uint64_t> leaves;
	thread_local LocalVector<uint64_t> zones;
	leaves.resize(p_centers.size());
	for (uint32_t i = 0; i < p_centers.size(); i++) {
		leaves[i] = st.zones.leaf_at(p_centers[i] + p_origin);
	}
	st.zones.place(Span<uint64_t>(leaves.ptr(), leaves.size()), p_counts, zones);

	// Zones keep their partition from the last placement, so a GPU record that stays in its zone keeps its partition.
	thread_local HashMap<uint64_t, uint32_t> placed;
	thread_local HashMap<uint32_t, uint32_t> filled;
	placed.clear();
	filled.clear();
	for (uint32_t i = 0; i < zones.size(); i++) {
		const uint32_t *partition = placed.getptr(zones[i]);
		if (!partition) {
			const uint32_t *last = st.gpu_zones.getptr(zones[i]);
			uint32_t taken;
			if (last) {
				taken = *last;
				st.gpu_zones.erase(zones[i]);
			} else {
				taken = st.take_partition(zones[i], true, Vector3());
			}
			partition = &placed.insert(zones[i], taken)->value;
		}
		if (*partition == PTLASState::GLOBAL) {
			continue;
		}
		uint32_t &fill = filled[*partition];
		if (uint64_t(fill) + p_counts[i] > st.max_per_partition) {
			continue; // Global.
		}
		fill += p_counts[i];
		r_partitions[i] = *partition;
	}
	// The last placement's zones that no group has now.
	st.give_back_gpu_partitions();
	for (const KeyValue<uint64_t, uint32_t> &zone : placed) {
		if (zone.value != PTLASState::GLOBAL) {
			st.gpu_zones.insert(zone.key, zone.value);
			// The GPU writes transforms relative to the build origin.
			st.partition_origins[zone.value] = translate ? p_origin : Vector3();
		}
	}
	st.gpu_placed = true;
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

	// GPU records not placed for this build: their partitions go back (their records are disabled below).
	if (!st.gpu_placed || p_gpu_count == 0) {
		st.give_back_gpu_partitions();
	}
	st.gpu_placed = false;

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
		st.position.resize(max);
		st.leaf.resize(max);
		st.last_op.resize(max);
		st.streak.resize(max);
		st.stamp.resize(max);
		st.forced.resize(max);
		st.action.resize(max);
		st.user_next.resize(max);
		st.user_prev.resize(max);
		for (uint32_t i = 0; i < max; i++) {
			st.partition[i] = PTLASState::GLOBAL;
			st.position[i] = PTLASState::NONE;
			st.leaf[i] = PTLASZones::NO_NODE;
			st.last_op[i] = 0;
			st.streak[i] = 0;
			st.stamp[i] = 0;
			st.forced[i] = 0;
			st.action[i] = PTLAS_SKIP;
			st.user_next[i] = PTLASState::NONE;
			st.user_prev[i] = PTLASState::NONE;
		}
		st.users.clear();
		st.zones.clear();
		// The GPU's partitions (placed for this build) stay; every other one is free.
		st.free_partitions.clear();
		for (uint32_t p = st.partition_count; p > 0; p--) {
			const uint32_t partition = p - 1;
			st.partition_keys[partition].clear();
			st.partition_translation_sent[partition] = 0;
			if (!st.partition_gpu[partition]) {
				st.partition_owner[partition] = PTLASZones::NO_NODE;
				st.free_partitions.push_back(partition);
			}
		}
		st.global_origin = translate ? p_origin : Vector3();
		st.global_translation_sent = false;
		st.global.clear();
		st.key_count = 0;
		st.gpu_first = 0;
		st.gpu_count = 0;
	}

	// --- Candidates ---
	st.queue.clear();
	const auto queue = [&](uint32_t p_key, bool p_forced) -> bool {
		bool added = false;
		if (st.stamp[p_key] != build) {
			st.stamp[p_key] = build;
			st.forced[p_key] = 0;
			st.action[p_key] = PTLAS_SKIP;
			st.queue.push_back(p_key);
			added = true;
		}
		if (p_forced) {
			st.forced[p_key] = 1;
		}
		return added;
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
		// Instances quiet for long enough go back to their zone.
		for (const uint32_t key : st.global) {
			if (build - st.last_op[key] > PTLAS_CELL_AFTER) {
				queue(key, false);
			}
		}
		// Keys the last GPU block held and this one doesn't: disabled below unless the CPU writes them.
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
	const auto key_list = [&](uint32_t p_partition) -> LocalVector<uint32_t> & {
		return p_partition == PTLASState::GLOBAL ? st.global : st.partition_keys[p_partition];
	};
	// Takes p_key out of its partition's key list.
	const auto leave = [&](uint32_t p_key) {
		const uint32_t position = st.position[p_key];
		if (position != PTLASState::NONE) {
			LocalVector<uint32_t> &list = key_list(st.partition[p_key]);
			const uint32_t last = list[list.size() - 1];
			list[position] = last;
			st.position[last] = position;
			list.resize(list.size() - 1);
			st.position[p_key] = PTLASState::NONE;
		}
		st.partition[p_key] = PTLASState::GLOBAL;
	};
	const auto enter = [&](uint32_t p_key, uint32_t p_partition) {
		LocalVector<uint32_t> &list = key_list(p_partition);
		st.partition[p_key] = p_partition;
		st.position[p_key] = list.size();
		list.push_back(p_key);
	};
	// Counts p_key in p_leaf's zone (none for NO_NODE).
	const auto count_in = [&](uint32_t p_key, uint64_t p_leaf) {
		if (st.leaf[p_key] == p_leaf) {
			return;
		}
		if (st.leaf[p_key] != PTLASZones::NO_NODE) {
			st.zones.remove(st.leaf[p_key]);
		}
		if (p_leaf != PTLASZones::NO_NODE) {
			st.zones.add(p_leaf);
		}
		st.leaf[p_key] = p_leaf;
	};
	const auto leaf_of = [&](const AccelerationStructureInstance &p_instance) {
		return st.zones.leaf_at(p_instance.transform.origin + p_origin);
	};
	// The partition of p_key's zone, given one when it has none: GLOBAL when none is left or it's full.
	const auto zone_partition = [&](uint32_t p_key) -> uint32_t {
		const uint64_t leaf = st.leaf[p_key];
		const uint64_t owner = leaf == PTLASZones::NO_NODE ? PTLASZones::NO_NODE : st.zones.owner_of(leaf);
		if (owner == PTLASZones::NO_NODE) {
			return PTLASState::GLOBAL;
		}
		uint32_t partition = st.zones.get_owners()[owner];
		if (partition == PTLASZones::NO_VALUE) {
			// Its records are relative to its zone's corner.
			partition = st.take_partition(owner, false, translate ? st.zones.node_corner(owner) : Vector3());
			if (partition == PTLASState::GLOBAL) {
				return PTLASState::GLOBAL;
			}
			st.zones.set_value(owner, partition);
		}
		if (st.partition[p_key] != partition && st.partition_keys[partition].size() >= st.max_per_partition) {
			return PTLASState::GLOBAL;
		}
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
	RID last_blas;
	RDD::AccelerationStructureID last_blas_driver_id;
	const auto driver_instance = [&](uint32_t p_key, RDD::AccelerationStructureInstance &r_instance) -> Error {
		const AccelerationStructureInstance &rd_instance = p_instances[p_key];
		ERR_FAIL_COND_V_MSG(!rd_instance.hit_sbt_range, ERR_INVALID_PARAMETER, "Instance " + itos(p_key) + " has an invalid hit shader binding table range.");
		if (rd_instance.blas != last_blas) {
			const AccelerationStructure *blas = acceleration_structure_owner.get_or_null(rd_instance.blas);
			ERR_FAIL_NULL_V_MSG(blas, ERR_INVALID_PARAMETER, "Instance " + itos(p_key) + " references a BLAS that is not valid.");
			ERR_FAIL_COND_V(blas->type != RDD::ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, ERR_INVALID_PARAMETER);
			ERR_FAIL_COND_V_MSG(blas->invalidated, ERR_INVALID_PARAMETER, "BLAS either has not been built yet, or has been invalidated by an operation and needs to be rebuilt.");
			last_blas = rd_instance.blas;
			last_blas_driver_id = blas->driver_id;
		}
		r_instance.transform = rd_instance.transform;
		r_instance.id = rd_instance.id;
		r_instance.mask = rd_instance.mask;
		r_instance.hit_sbt_offset = _ptlas_hit_sbt_offset(rd_instance.hit_sbt_range);
		r_instance.flags = rd_instance.flags;
		r_instance.blas = last_blas_driver_id;
		return OK;
	};

	thread_local LocalVector<uint8_t> record;
	record.resize(write_size);

	// --- Decisions, and the zones' counts ---
	for (const uint32_t key : st.queue) {
		const bool live = key < p_instances.size() && p_instances[key].mask != 0 && p_instances[key].blas.is_valid();
		const bool was_live = st.blases[key].is_valid();
		const bool was_gpu = !from_empty && key >= old_gpu_first && key < old_gpu_end;
		if (key >= gpu_first && key < gpu_end) {
			st.action[key] = PTLAS_GPU;
			count_in(key, PTLASZones::NO_NODE);
			continue;
		}
		if (!live) {
			st.action[key] = (was_live || from_empty || was_gpu) ? PTLAS_DISABLE : PTLAS_SKIP;
			count_in(key, PTLASZones::NO_NODE);
			continue;
		}
		RDD::AccelerationStructureInstance rdd_instance;
		Error err = driver_instance(key, rdd_instance);
		ERR_FAIL_COND_V(err != OK, err);
		const AccelerationStructureInstance &rd_instance = p_instances[key];
		const uint32_t current = st.partition[key];
		const bool same_blas = was_live && st.blases[key] == rd_instance.blas;
		RDD::PTLASRecordDifference difference = RDD::PTLAS_RECORD_DIFFERENT;
		if (was_live && !was_gpu) {
			encode_write(record.ptr(), rdd_instance, key, current);
			difference = driver->ptlas_compare_writes(record.ptr(), st.records.ptr() + uint64_t(key) * write_size);
		}
		const bool quiet = build - st.last_op[key] > PTLAS_CELL_AFTER;
		const bool forced = st.forced[key] && same_blas;

		if (difference == RDD::PTLAS_RECORD_SAME && !forced) {
			// Nothing to send, unless it's in the global partition and has been still long enough to go home.
			if (current != PTLASState::GLOBAL || !quiet) {
				st.action[key] = PTLAS_SKIP;
				continue;
			}
			st.action[key] = PTLAS_HOME_QUIET;
			count_in(key, leaf_of(rd_instance));
			continue;
		}

		// A record goes out: count the streak.
		st.streak[key] = st.last_op[key] + 1 == build ? uint8_t(MIN(st.streak[key] + 1, 255)) : uint8_t(1);
		st.last_op[key] = build;

		if (difference == RDD::PTLAS_RECORD_BLAS_ONLY && !forced && (current == PTLASState::GLOBAL || st.streak[key] < PTLAS_GLOBAL_AFTER)) {
			// A BLAS swap on an instance that didn't move: the update keeps its partition.
			st.action[key] = PTLAS_UPDATE;
			continue;
		}
		// Movers (records in consecutive builds) go global, uncounted, and stay there until quiet; others go to their
		// zone. An instance a full partition left in the global partition is counted: it tries its zone again.
		const bool mover = st.streak[key] >= PTLAS_GLOBAL_AFTER || (was_live && current == PTLASState::GLOBAL && !quiet && st.leaf[key] == PTLASZones::NO_NODE);
		if (mover) {
			st.action[key] = PTLAS_GLOBAL;
			count_in(key, PTLASZones::NO_NODE);
		} else {
			st.action[key] = PTLAS_HOME;
			count_in(key, leaf_of(rd_instance));
		}
	}

	// --- Zones: split, merged and new owners; the instances of the partitions they let go are placed again ---
	thread_local LocalVector<uint64_t> removed;
	thread_local LocalVector<uint32_t> removed_partitions;
	thread_local LocalVector<uint64_t> created;
	removed.clear();
	removed_partitions.clear();
	created.clear();
	st.zones.settle(removed, removed_partitions, created);
	uint32_t moved = 0;
	for (const uint32_t partition : removed_partitions) {
		st.give_back_partition(partition);
	}
	for (const uint32_t partition : removed_partitions) {
		for (const uint32_t key : st.partition_keys[partition]) {
			queue(key, false);
			if (st.action[key] == PTLAS_SKIP || st.action[key] == PTLAS_UPDATE) {
				st.action[key] = PTLAS_HOME;
				moved++;
			}
		}
	}

	// --- Records ---
	thread_local LocalVector<uint8_t> writes;
	thread_local LocalVector<uint8_t> updates;
	writes.clear();
	updates.clear();
	uint32_t write_count = 0;
	uint32_t update_count = 0;
	const auto send_write = [&](uint32_t p_key) {
		memcpy(st.records.ptr() + uint64_t(p_key) * write_size, record.ptr(), write_size);
		writes.resize(uint64_t(write_count + 1) * write_size);
		memcpy(writes.ptr() + uint64_t(write_count) * write_size, record.ptr(), write_size);
		write_count++;
	};

	for (const uint32_t key : st.queue) {
		const PTLASAction action = PTLASAction(st.action[key]);
		if (action == PTLAS_SKIP) {
			continue;
		}
		const bool was_live = st.blases[key].is_valid();
		const bool was_gpu = !from_empty && key >= old_gpu_first && key < old_gpu_end;
		if (action == PTLAS_GPU) {
			// The GPU writes it this build: only the CPU's bookkeeping lets go of it.
			unlink_user(key);
			leave(key);
			st.last_op[key] = 0;
			st.streak[key] = 0;
			continue;
		}
		if (action == PTLAS_DISABLE) {
			// A disabled record, kept in the global partition (in no key list).
			unlink_user(key);
			leave(key);
			RDD::AccelerationStructureInstance disabled;
			driver->ptlas_encode_write(record.ptr(), disabled, key, PTLASState::GLOBAL);
			send_write(key);
			st.last_op[key] = 0;
			st.streak[key] = 0;
			continue;
		}

		const AccelerationStructureInstance &rd_instance = p_instances[key];
		RDD::AccelerationStructureInstance rdd_instance;
		Error err = driver_instance(key, rdd_instance);
		ERR_FAIL_COND_V(err != OK, err);
		const uint32_t current = st.partition[key];
		const bool same_blas = was_live && st.blases[key] == rd_instance.blas;

		if (action == PTLAS_UPDATE) {
			unlink_user(key);
			link_user(key, rd_instance.blas);
			encode_write(record.ptr(), rdd_instance, key, current);
			memcpy(st.records.ptr() + uint64_t(key) * write_size, record.ptr(), write_size);
			updates.resize(uint64_t(update_count + 1) * update_size);
			driver->ptlas_encode_update(updates.ptr() + uint64_t(update_count) * update_size, rdd_instance, key);
			update_count++;
			continue;
		}

		const uint32_t target = action == PTLAS_GLOBAL ? PTLASState::GLOBAL : zone_partition(key);
		if (action == PTLAS_HOME_QUIET && target == PTLASState::GLOBAL) {
			// Its zone has no room yet: it waits as long again.
			st.last_op[key] = build;
			continue;
		}
		encode_write(record.ptr(), rdd_instance, key, target);
		if (was_live && !was_gpu && target == current && !st.forced[key] && driver->ptlas_compare_writes(record.ptr(), st.records.ptr() + uint64_t(key) * write_size) == RDD::PTLAS_RECORD_SAME) {
			continue; // A zone change that left it where it was.
		}
		if (!was_live || target != current || st.position[key] == PTLASState::NONE) {
			leave(key);
			enter(key, target);
		}
		if (!same_blas) {
			unlink_user(key);
			link_user(key, rd_instance.blas);
		}
		send_write(key);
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
		for (uint32_t partition = 0; partition < st.partition_count; partition++) {
			if (st.partition_keys[partition].is_empty() && !st.partition_gpu[partition]) {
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

#ifdef DEV_ENABLED
	// Every live instance is in the key list of the partition its record names; every counted one in its zone's
	// partition, or the global partition when that is full or there was none to give.
	static const bool validate = OS::get_singleton()->has_environment("BERLENGA_PTLAS_VALIDATE");
	if (validate) {
		uint32_t listed = st.global.size();
		for (uint32_t p = 0; p < st.partition_count; p++) {
			listed += st.partition_keys[p].size();
			for (uint32_t i = 0; i < st.partition_keys[p].size(); i++) {
				const uint32_t key = st.partition_keys[p][i];
				ERR_FAIL_COND_V_MSG(st.partition[key] != p || st.position[key] != i, ERR_BUG, "PTLAS key list out of step with key " + itos(key) + ".");
				ERR_FAIL_COND_V_MSG(st.leaf[key] == PTLASZones::NO_NODE || st.zones.value_of(st.leaf[key]) != p, ERR_BUG, "PTLAS key " + itos(key) + " is not in its zone's partition.");
				ERR_FAIL_COND_V_MSG(st.partition_gpu[p], ERR_BUG, "PTLAS key " + itos(key) + " is in a partition the GPU writes.");
			}
		}
		uint32_t live = 0;
		for (uint32_t key = 0; key < st.key_count; key++) {
			live += st.blases[key].is_valid();
		}
		ERR_FAIL_COND_V_MSG(listed != live, ERR_BUG, "PTLAS lists " + itos(listed) + " instances, " + itos(live) + " are live.");
	}
#endif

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
	st.last_moved = moved;
	// BERLENGA_PTLAS_STATS=N: one line every N builds of each TLAS.
	static const int stats_every = OS::get_singleton()->get_environment("BERLENGA_PTLAS_STATS").to_int();
	if (stats_every > 0 && build % uint32_t(stats_every) == 0) {
		uint32_t largest = 0;
		for (const LocalVector<uint32_t> &keys : st.partition_keys) {
			largest = MAX(largest, keys.size());
		}
		print_line(vformat("PTLAS %d build %d: keys %d, writes %d (zone moves %d), updates %d, translations %d, zones %d (largest %d), global %d, gpu records %d in %d zones, free partitions %d/%d", int64_t(p_tlas_id.get_id() & 0xFFFFFFFF), build, st.key_count, write_count, moved, update_count, translation_count, st.zones.get_owners().size(), largest, st.global.size(), p_gpu_count, st.gpu_zones.size(), st.free_partitions.size(), st.partition_count));
	}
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
