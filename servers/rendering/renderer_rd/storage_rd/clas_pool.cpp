/**************************************************************************/
/*  clas_pool.cpp                                                         */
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

#include "clas_pool.h"

#include "core/config/project_settings.h"
#include "core/math/random_pcg.h"
#include "core/object/callable_mp.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"

#include <cstring>
#include <iterator>

namespace {
enum Mode {
	MODE_UNLOAD,
	MODE_GAPS,
	MODE_BIN_SETUP,
	MODE_BIN_INSERT,
	MODE_LOAD,
	MODE_STATUS,
};

// State buffer, as clas_pool.glsl lays it out (uint32 each).
enum StateField {
	STATE_GAP_COUNT,
	STATE_GAPS_DROPPED,
	STATE_NOT_FOUND,
	STATE_TOO_BIG,
	STATE_MOVE_COUNT,
	STATE_USED_UNITS,
	STATE_WORST_CASE_GAPS,
	STATE_SERIAL,
	STATE_FIELDS,
};
constexpr uint32_t STATE_CLEARED_BYTES = STATE_USED_UNITS * 4; // Cleared before each update.

// Status read-backs arrive after the pool may be gone: they find it by id.
Mutex live_mutex;
HashMap<uint64_t, ClasPool *> live_pools;
uint64_t next_pool_id = 1;
} //namespace

static uint64_t _pool_id(const ClasPool *p_pool, bool p_add, bool p_remove) {
	MutexLock lock(live_mutex);
	for (const KeyValue<uint64_t, ClasPool *> &kv : live_pools) {
		if (kv.value == p_pool) {
			if (p_remove) {
				const uint64_t id = kv.key;
				live_pools.erase(id);
				return id;
			}
			return kv.key;
		}
	}
	if (p_add) {
		live_pools[next_pool_id] = const_cast<ClasPool *>(p_pool);
		return next_pool_id++;
	}
	return 0;
}

static void _on_status(const Vector<uint8_t> &p_data, uint64_t p_pool_id) {
	ClasPool *pool = nullptr;
	{
		MutexLock lock(live_mutex);
		ClasPool **found = live_pools.getptr(p_pool_id);
		pool = found ? *found : nullptr;
	}
	if (pool != nullptr && p_data.size() >= int(STATE_FIELDS * 4)) {
		pool->_status_received_public(p_data);
	}
}

uint64_t ClasPool::pool_size_from_settings(uint64_t p_video_memory_budget) {
	const uint64_t mb = 1024 * 1024;
	const int64_t setting = GLOBAL_GET("rendering/streaming/clas_pool_mb");
	return setting > 0 ? uint64_t(MIN(setting, int64_t(2048))) * mb : CLAMP(p_video_memory_budget / 48, 256 * mb, 2048 * mb);
}

bool ClasPool::initialize(RenderingDevice *p_rd, const Settings &p_settings) {
	finalize();
	ERR_FAIL_NULL_V(p_rd, false);
	ERR_FAIL_COND_V_MSG(!p_rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS), false, "The CLAS pool needs buffer device addresses.");
	Settings with_size = p_settings;
	if (with_size.pool_bytes == 0) {
		with_size.pool_bytes = pool_size_from_settings(p_rd->get_video_memory_budget());
	}
	ERR_FAIL_COND_V(with_size.pool_bytes < uint64_t(UNIT_BYTES) * 32 * SECTOR_WORDS, false);
	ERR_FAIL_COND_V(p_settings.clas_alignment == 0 || (p_settings.clas_alignment & (p_settings.clas_alignment - 1)) != 0, false);
	ERR_FAIL_COND_V(p_settings.group_slots == 0 || p_settings.cluster_slots == 0, false);
	ERR_FAIL_COND_V_MSG(p_settings.clas_alignment > UNIT_BYTES, false, "CLAS alignments past the pool's 128-byte unit are not handled.");
	settings = with_size;
	settings.max_loads = MAX(settings.max_loads, 1u);
	settings.max_unloads = MAX(settings.max_unloads, 1u);
	settings.max_built = MAX(settings.max_built, 1u);

	const uint64_t sector_bytes = uint64_t(UNIT_BYTES) * 32 * SECTOR_WORDS;
	sector_count = uint32_t(MIN(settings.pool_bytes / sector_bytes, uint64_t(1) << 20));
	unit_count = sector_count * SECTOR_WORDS * 32;
	max_units = MAX((settings.max_group_bytes + UNIT_BYTES - 1) / UNIT_BYTES, MIN_UNITS);
	ERR_FAIL_COND_V_MSG(max_units > SECTOR_WORDS * 32, false, "A group's CLAS must fit in one pool sector.");
	// Every gap but a sector's last is at least MIN_UNITS long.
	max_gaps = unit_count / MIN_UNITS + sector_count;

	rd = p_rd;
	const bool clusters = rd->get_cluster_acceleration_structure_capabilities().supported;
	BitField<RD::BufferCreationBits> address_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT;
	BitField<RD::BufferCreationBits> build_input_bits = RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT;
	if (clusters) {
		build_input_bits.set_flag(RD::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
	}

	if (settings.external_pool_address != 0) {
		pool_address = settings.external_pool_address;
	} else if (clusters) {
		pool_buffer = rd->storage_buffer_create(uint32_t(MIN(uint64_t(unit_count) * UNIT_BYTES, uint64_t(0xFFFFFFFFu) & ~uint64_t(UNIT_BYTES - 1))), {}, 0, RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT | RD::BUFFER_CREATION_CLUSTER_STORAGE_BIT);
		ERR_FAIL_COND_V(pool_buffer.is_null(), false);
		rd->set_resource_name(pool_buffer, "CLAS pool"); // RD memory categories: clas_pool.
		pool_address = rd->buffer_get_device_address(pool_buffer);
	}

	auto make = [&](uint64_t p_bytes, const char *p_name, BitField<RD::BufferCreationBits> p_bits = 0) {
		const RID buffer = rd->storage_buffer_create(uint32_t(MAX(p_bytes, uint64_t(16))), {}, 0, p_bits);
		rd->set_resource_name(buffer, p_name);
		rd->buffer_clear(buffer, 0, uint32_t(MAX(p_bytes, uint64_t(16))));
		return buffer;
	};
	used_bits = make(uint64_t(unit_count) / 8, "CLAS pool bits");
	sector_bits = make(((sector_count + 31) / 32) * 4, "CLAS pool sector bits");
	gaps = make(uint64_t(max_gaps) * 8, "CLAS pool gaps");
	bins = make(uint64_t(max_units - MIN_UNITS + 1) * 16, "CLAS pool gap sizes");
	binned_gaps = make(uint64_t(max_gaps) * 4, "CLAS pool binned gaps");
	state = make(STATE_FIELDS * 4, "CLAS pool state", address_bits);
	group_allocations = make(uint64_t(settings.group_slots) * 8, "CLAS pool group allocations");
	loads_buffer = make(uint64_t(settings.max_loads) * 16, "CLAS pool loads");
	unloads_buffer = make(uint64_t(settings.max_unloads) * 4, "CLAS pool unloads");
	move_sources = make(uint64_t(settings.max_built) * 8, "CLAS pool move sources", build_input_bits);
	move_destinations = make(uint64_t(settings.max_built) * 8, "CLAS pool move destinations", build_input_bits);
	clas_addresses = make(uint64_t(settings.cluster_slots) * 8, "CLAS pool addresses", address_bits);

	Vector<String> modes;
	modes.push_back("");
	shader.initialize(modes);
	shader_version = shader.version_create();
	shader_rid = shader.version_get_shader(shader_version, 0);
	pipeline = rd->compute_pipeline_create(shader_rid);

	if (clusters && settings.external_pool_address == 0) {
		RD::ClusterOperationLimits limits;
		limits.operation = RD::CLUSTER_OPERATION_MOVE_OBJECTS;
		limits.max_count = settings.max_built;
		limits.max_moved_bytes = uint64_t(settings.max_loads) * MAX(settings.max_group_bytes, MIN_UNITS * UNIT_BYTES);
		uint64_t size = 0;
		rd->cluster_get_build_sizes(limits, size, move_scratch_size);
		move_scratch = make(MAX(move_scratch_size, uint64_t(16)), "CLAS pool move scratch", RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
	}

	serial = 0;
	status = Status();
	in_flight.clear();
	_pool_id(this, true, false);
	return true;
}

void ClasPool::finalize() {
	if (rd == nullptr) {
		return;
	}
	_pool_id(this, false, true);
	for (RID *rid : { &uniform_set, &move_scratch, &clas_addresses, &move_destinations, &move_sources, &unloads_buffer, &loads_buffer, &group_allocations, &state, &binned_gaps, &bins, &gaps, &sector_bits, &used_bits, &pool_buffer }) {
		if (rid->is_valid() && (rid != &uniform_set || rd->uniform_set_is_valid(*rid))) {
			rd->free_rid(*rid);
		}
		*rid = RID();
	}
	if (shader_version.is_valid()) {
		shader.version_free(shader_version); // Frees the pipeline with the shader.
	}
	shader_version = RID();
	shader_rid = RID();
	pipeline = RID();
	uniform_set_built_sizes = RID();
	uniform_set_built_addresses = RID();
	rd = nullptr;
}

void ClasPool::_dispatch(RD::ComputeListID p_list, uint32_t p_mode, uint32_t p_count) {
	PushConstant push = {};
	push.mode = p_mode;
	push.count = p_count;
	push.sector_words = SECTOR_WORDS;
	push.sector_count = sector_count;
	push.min_units = MIN_UNITS;
	push.max_units = max_units;
	push.max_gaps = max_gaps;
	push.clas_alignment = MAX(settings.clas_alignment, 1u);
	push.pool_address[0] = uint32_t(pool_address);
	push.pool_address[1] = uint32_t(pool_address >> 32);
	push.serial = serial;
	rd->compute_list_set_push_constant(p_list, &push, sizeof(push));
	rd->compute_list_dispatch_threads(p_list, MAX(p_count, 1u), 1, 1);
	rd->compute_list_add_barrier(p_list);
}

void ClasPool::update(const LocalVector<uint32_t> &p_unloads, const LocalVector<Load> &p_loads, RID p_built_sizes, RID p_built_addresses, bool p_wait_status) {
	ERR_FAIL_NULL(rd);
	ERR_FAIL_COND(p_unloads.size() > settings.max_unloads);
	ERR_FAIL_COND(p_loads.size() > settings.max_loads);
	if (p_unloads.is_empty() && p_loads.is_empty()) {
		return;
	}
	if (!p_loads.is_empty()) {
		ERR_FAIL_COND(p_built_sizes.is_null() || p_built_addresses.is_null());
		uint32_t built = 0;
		for (const Load &load : p_loads) {
			ERR_FAIL_COND(load.group_slot >= settings.group_slots);
			ERR_FAIL_COND(uint64_t(load.first_cluster_slot) + load.cluster_count > settings.cluster_slots);
			built = MAX(built, load.first_built + load.cluster_count);
		}
		ERR_FAIL_COND_MSG(built > settings.max_built, "More CLAS built than the pool's moves are sized for.");
	}
	serial++;

	if (!p_unloads.is_empty()) {
		rd->buffer_update(unloads_buffer, 0, p_unloads.size() * 4, p_unloads.ptr());
	}
	if (!p_loads.is_empty()) {
		static_assert(sizeof(Load) == 16);
		rd->buffer_update(loads_buffer, 0, p_loads.size() * sizeof(Load), p_loads.ptr());
	}
	rd->buffer_clear(state, 0, STATE_CLEARED_BYTES);
	rd->buffer_clear(bins, 0, (max_units - MIN_UNITS + 1) * 16);

	// Without loads the built buffers aren't read: the set keeps whatever it last had (or two of its own).
	const RID sizes = p_built_sizes.is_valid() ? p_built_sizes : (uniform_set_built_sizes.is_valid() ? uniform_set_built_sizes : unloads_buffer);
	const RID addresses = p_built_addresses.is_valid() ? p_built_addresses : (uniform_set_built_addresses.is_valid() ? uniform_set_built_addresses : move_sources);
	if (uniform_set.is_null() || !rd->uniform_set_is_valid(uniform_set) || sizes != uniform_set_built_sizes || addresses != uniform_set_built_addresses) {
		if (uniform_set.is_valid() && rd->uniform_set_is_valid(uniform_set)) {
			rd->free_rid(uniform_set);
		}
		LocalVector<RD::Uniform> uniforms;
		const RID buffers[] = { used_bits, sector_bits, gaps, bins, binned_gaps, state, group_allocations, loads_buffer, unloads_buffer, sizes, addresses, move_sources, move_destinations, clas_addresses };
		for (uint32_t i = 0; i < std::size(buffers); i++) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = i;
			u.append_id(buffers[i]);
			uniforms.push_back(u);
		}
		uniform_set = rd->uniform_set_create(uniforms, shader_rid, 0);
		uniform_set_built_sizes = sizes;
		uniform_set_built_addresses = addresses;
	}

	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, pipeline);
	rd->compute_list_bind_uniform_set(list, uniform_set, 0);
	if (!p_unloads.is_empty()) {
		_dispatch(list, MODE_UNLOAD, p_unloads.size());
	}
	_dispatch(list, MODE_GAPS, sector_count);
	_dispatch(list, MODE_BIN_SETUP, 1);
	_dispatch(list, MODE_BIN_INSERT, max_gaps); // Threads past the gaps found return at once.
	if (!p_loads.is_empty()) {
		_dispatch(list, MODE_LOAD, p_loads.size());
	}
	_dispatch(list, MODE_STATUS, 1);
	rd->compute_list_end();

	if (!p_loads.is_empty() && move_scratch.is_valid()) {
		RD::ClusterBuildInfo move;
		move.limits.operation = RD::CLUSTER_OPERATION_MOVE_OBJECTS;
		move.limits.max_count = settings.max_built;
		move.limits.max_moved_bytes = uint64_t(settings.max_loads) * MAX(settings.max_group_bytes, MIN_UNITS * UNIT_BYTES);
		move.count = settings.max_built;
		move.records = move_sources;
		move.dst_addresses = move_destinations;
		move.scratch = move_scratch;
		move.count_buffer = state;
		move.count_offset = STATE_MOVE_COUNT * 4;
		rd->cluster_build(move);
	}

	if (!p_loads.is_empty()) {
		InFlight sent;
		sent.serial = serial;
		sent.loads = p_loads.size();
		in_flight.push_back(sent);
	}
	if (p_wait_status) {
		const Vector<uint8_t> data = rd->buffer_get_data(state);
		_status_received_public(data);
	} else if (!status_pending) {
		status_pending = true;
		rd->buffer_get_data_async(state, callable_mp_static(&_on_status).bind(_pool_id(this, false, false)));
	}
}

void ClasPool::_status_received_public(const Vector<uint8_t> &p_data) {
	status_pending = false;
	ERR_FAIL_COND(p_data.size() < int(STATE_FIELDS * 4));
	uint32_t values[STATE_FIELDS];
	memcpy(values, p_data.ptr(), sizeof(values));
	if (values[STATE_SERIAL] <= status.serial) {
		return; // Older than what we have.
	}
	status.serial = values[STATE_SERIAL];
	status.worst_case_gaps = values[STATE_WORST_CASE_GAPS];
	status.used_units = values[STATE_USED_UNITS];
	status.not_found = values[STATE_NOT_FOUND];
	status.too_big = values[STATE_TOO_BIG];
	status.gaps_dropped = values[STATE_GAPS_DROPPED];
	uint32_t kept = 0;
	for (uint32_t i = 0; i < in_flight.size(); i++) {
		if (in_flight[i].serial > status.serial) {
			in_flight[kept++] = in_flight[i];
		}
	}
	in_flight.resize(kept);
}

uint32_t ClasPool::guaranteed_loads() const {
	if (rd == nullptr) {
		return 0;
	}
	// Before any status: the empty pool's max-size gaps (each sector cut on its own).
	int64_t gaps = status.serial == 0 ? int64_t(sector_count) * int64_t((SECTOR_WORDS * 32) / max_units) : int64_t(status.worst_case_gaps);
	for (const InFlight &sent : in_flight) {
		gaps -= sent.loads;
	}
	return uint32_t(MAX(gaps, int64_t(0)));
}

void ClasPool::self_test(RenderingDevice *p_rd) {
	ERR_FAIL_NULL(p_rd);
	// A fake pool address with a carry in the low word, so the shader's 64-bit address math is checked too.
	const uint64_t base = 0x1FFF00000ull;
	Settings settings;
	settings.pool_bytes = 64ull << 20; // 16 sectors.
	settings.max_group_bytes = 16 * 4096; // 512 units.
	settings.group_slots = 4096;
	settings.cluster_slots = 4096 * 16;
	settings.max_loads = 256;
	settings.max_unloads = 4096;
	settings.max_built = 256 * 16;
	settings.clas_alignment = 128;
	settings.external_pool_address = base;
	ClasPool pool;
	ERR_FAIL_COND(!pool.initialize(p_rd, settings));

	const RID built_sizes = p_rd->storage_buffer_create(settings.max_built * 4);
	const RID built_addresses = p_rd->storage_buffer_create(settings.max_built * 8);

	struct Group {
		bool live = false;
		uint32_t bytes = 0; // Aligned sum of its CLAS.
		uint32_t first_cluster_slot = 0;
		LocalVector<uint32_t> sizes;
	};
	LocalVector<Group> groups;
	groups.resize(settings.group_slots);
	LocalVector<uint32_t> free_slots;
	for (uint32_t i = settings.group_slots; i > 0; i--) {
		free_slots.push_back(i - 1);
	}

	RandomPCG rng(522);
	uint32_t errors = 0;
	uint64_t total_loads = 0;
	uint64_t total_unloads = 0;
	uint32_t peak_used = 0;
	uint32_t starved_rounds = 0;
	const uint32_t rounds = 80;
	for (uint32_t round = 0; round < rounds; round++) {
		// Fill for the first half (the pool runs out of worst-case gaps), then churn: free a third, load what fits.
		LocalVector<uint32_t> unloads;
		if (round >= rounds / 2 || round % 10 == 9) {
			for (uint32_t slot = 0; slot < groups.size(); slot++) {
				if (groups[slot].live && rng.rand() % 3 == 0 && unloads.size() < settings.max_unloads) {
					unloads.push_back(slot);
					groups[slot].live = false;
					free_slots.push_back(slot);
				}
			}
		}
		const uint32_t budget = pool.guaranteed_loads();
		const uint32_t want = 64 + rng.rand() % 192;
		const uint32_t count = MIN(MIN(want, budget), settings.max_loads);
		starved_rounds += count < want ? 1 : 0;
		LocalVector<Load> loads;
		LocalVector<uint32_t> sizes;
		LocalVector<uint64_t> addresses;
		for (uint32_t i = 0; i < count && !free_slots.is_empty(); i++) {
			const uint32_t slot = free_slots[free_slots.size() - 1];
			free_slots.resize(free_slots.size() - 1);
			Group &g = groups[slot];
			g.live = true;
			g.sizes.clear();
			g.bytes = 0;
			g.first_cluster_slot = slot * 16;
			// Mostly similar sizes (the allocator's good case) with some outliers, up to the largest group.
			const uint32_t clusters = 1 + rng.rand() % 16;
			for (uint32_t c = 0; c < clusters; c++) {
				const uint32_t size = 128 * (1 + rng.rand() % 32) - (rng.rand() % 2) * 40; // Not always a multiple.
				g.sizes.push_back(size);
				g.bytes += (size + 127) & ~127u;
				addresses.push_back(0x7000000000ull + uint64_t(sizes.size()) * 4096);
				sizes.push_back(size);
			}
			Load load;
			load.group_slot = slot;
			load.first_built = sizes.size() - clusters;
			load.cluster_count = clusters;
			load.first_cluster_slot = g.first_cluster_slot;
			loads.push_back(load);
		}
		if (!sizes.is_empty()) {
			p_rd->buffer_update(built_sizes, 0, sizes.size() * 4, sizes.ptr());
			p_rd->buffer_update(built_addresses, 0, addresses.size() * 8, addresses.ptr());
		}
		pool.update(unloads, loads, built_sizes, built_addresses, true);
		total_loads += loads.size();
		total_unloads += unloads.size();

		const Status &status = pool.get_status();
		if (!loads.is_empty() || !unloads.is_empty()) {
			if (status.not_found != 0 || status.too_big != 0 || status.gaps_dropped != 0) {
				ERR_PRINT(vformat("CLAS pool self-test round %d: not_found %d too_big %d gaps_dropped %d", round, status.not_found, status.too_big, status.gaps_dropped));
				errors++;
			}
		}

		// Check the device state against the live groups.
		const Vector<uint8_t> alloc_bytes = p_rd->buffer_get_data(pool.group_allocations);
		const Vector<uint8_t> bit_bytes = p_rd->buffer_get_data(pool.used_bits);
		const Vector<uint8_t> address_bytes = p_rd->buffer_get_data(pool.clas_addresses);
		const uint32_t *alloc = reinterpret_cast<const uint32_t *>(alloc_bytes.ptr());
		const uint32_t *bits = reinterpret_cast<const uint32_t *>(bit_bytes.ptr());
		const uint64_t *clas = reinterpret_cast<const uint64_t *>(address_bytes.ptr());
		LocalVector<uint32_t> expected_bits;
		expected_bits.resize_initialized(pool.unit_count / 32);
		uint32_t used = 0;
		for (uint32_t slot = 0; slot < groups.size(); slot++) {
			const uint32_t pos = alloc[slot * 2];
			const uint32_t units = alloc[slot * 2 + 1];
			const Group &g = groups[slot];
			if (!g.live) {
				if (units != 0) {
					errors++;
				}
				continue;
			}
			const uint32_t need = MAX((g.bytes + UNIT_BYTES - 1) / UNIT_BYTES, MIN_UNITS);
			if (units < need || pos + units > pool.unit_count || (pos >> 15) != ((pos + units - 1) >> 15)) {
				errors++;
				continue;
			}
			for (uint32_t u = pos; u < pos + units; u++) {
				if (expected_bits[u >> 5] & (1u << (u & 31))) {
					errors++; // Overlap.
					break;
				}
				expected_bits[u >> 5] |= 1u << (u & 31);
			}
			used += units;
			uint64_t address = base + uint64_t(pos) * UNIT_BYTES;
			for (uint32_t c = 0; c < g.sizes.size(); c++) {
				if (clas[g.first_cluster_slot + c] != address) {
					errors++;
					break;
				}
				address += (g.sizes[c] + 127) & ~127u;
			}
		}
		for (uint32_t w = 0; w < expected_bits.size(); w++) {
			if (expected_bits[w] != bits[w]) {
				errors++;
				break;
			}
		}
		if (status.used_units != used) {
			errors++;
		}
		peak_used = MAX(peak_used, used);
	}
	print_line(vformat("CLAS_POOL_SELFTEST rounds=%d loads=%d unloads=%d peak_used=%.1f%% starved_rounds=%d worst_case_gaps=%d errors=%d", rounds, int64_t(total_loads), int64_t(total_unloads),
			100.0 * double(peak_used) / double(pool.unit_count), starved_rounds, pool.get_status().worst_case_gaps, errors));
	p_rd->free_rid(built_sizes);
	p_rd->free_rid(built_addresses);
}
