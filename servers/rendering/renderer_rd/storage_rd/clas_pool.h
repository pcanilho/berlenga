/**************************************************************************/
/*  clas_pool.h                                                           */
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

#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/shaders/clas_pool.glsl.gen.h"
#include "servers/rendering/rendering_device.h"

// The persistent CLAS pool of geometry streaming (docs/ideas/geometry-streaming-pool.md, step 5), as nvpro
// vk_lod_clusters allocates cluster acceleration structures (docs/clas_allocation.md): a fixed buffer ("CLAS pool")
// in 128-byte units, one allocation per streamed group, never moved while the group stays (so BLASes built from its
// CLAS stay valid: cached DAG levels, nvpro blas_caching.md). The fork has no sparse binding, so the pool can't grow;
// it is sized once (rendering/streaming/clas_pool_mb, Unreal 5.9 r.RayTracing.Nanite.CLASBufferSize: 512 MB default).
//
// Each update, on the GPU (clas_pool.glsl): free the unloaded groups' bits, list the free gaps by size, place each
// loaded group's CLAS (built into scratch with implicit destinations, their real sizes from the build) in a gap of
// that size, and move them there with one cluster move build. ClasPoolAllocator (servers/rendering/storage) is the
// host reference of the same rules.
//
// The host keeps to guaranteed_loads(): the max-size gaps the last finished update reported, minus the loads sent
// since. Every group it loads within that finds a place, so nothing is ever built that can't stay.
class ClasPool {
public:
	static constexpr uint32_t UNIT_BYTES = 128;
	static constexpr uint32_t MIN_UNITS = 32;
	static constexpr uint32_t SECTOR_WORDS = 1024; // 32 K units (4 MB) a sector.

	struct Load {
		uint32_t group_slot = 0;
		uint32_t first_built = 0; // Index of its first CLAS in this update's built sizes and addresses.
		uint32_t cluster_count = 0;
		uint32_t first_cluster_slot = 0; // Where its clusters' pool addresses go in get_clas_address_buffer().
	};

	struct Settings {
		uint64_t pool_bytes = 0;
		uint32_t max_group_bytes = 0; // Largest group's CLAS, all clusters (sets the size classes).
		uint32_t group_slots = 0;
		uint32_t cluster_slots = 0;
		uint32_t max_loads = 0; // Per update.
		uint32_t max_unloads = 0;
		uint32_t max_built = 0; // CLAS built per update (all loads' clusters).
		uint32_t clas_alignment = 128;
		// Address of the pool's first byte, for a pool the caller owns (tests). 0: the pool creates its buffer.
		uint64_t external_pool_address = 0;
	};

	struct Status {
		uint32_t serial = 0; // Update the numbers belong to (0: none finished yet).
		uint32_t worst_case_gaps = 0;
		uint32_t used_units = 0;
		uint32_t not_found = 0; // In that update: should be 0.
		uint32_t too_big = 0;
		uint32_t gaps_dropped = 0;
	};

private:
	RenderingDevice *rd = nullptr;
	Settings settings;
	uint32_t unit_count = 0;
	uint32_t sector_count = 0;
	uint32_t max_units = 0;
	uint32_t max_gaps = 0;
	uint64_t pool_address = 0;

	ClasPoolShaderRD shader;
	RID shader_version;
	RID shader_rid;
	RID pipeline;

	RID pool_buffer;
	RID used_bits;
	RID sector_bits;
	RID gaps;
	RID bins;
	RID binned_gaps;
	RID state;
	RID group_allocations;
	RID loads_buffer;
	RID unloads_buffer;
	RID move_sources;
	RID move_destinations;
	RID clas_addresses;
	RID uniform_set;
	RID uniform_set_built_sizes; // The built sizes/addresses the set was made with.
	RID uniform_set_built_addresses;
	RID move_scratch;
	uint64_t move_scratch_size = 0;

	uint32_t serial = 0;
	struct InFlight {
		uint32_t serial = 0;
		uint32_t loads = 0;
	};
	LocalVector<InFlight> in_flight; // Loads sent after the last status.
	Status status;
	bool status_pending = false;

	struct PushConstant {
		uint32_t mode;
		uint32_t count;
		uint32_t sector_words;
		uint32_t sector_count;
		uint32_t min_units;
		uint32_t max_units;
		uint32_t max_gaps;
		uint32_t clas_alignment;
		uint32_t pool_address[2];
		uint32_t serial;
		uint32_t pad;
	};

	void _dispatch(RD::ComputeListID p_list, uint32_t p_mode, uint32_t p_count);

public:
	// rendering/streaming/clas_pool_mb, or (0) the video memory budget / 48 clamped to 256 MB - 2 GB.
	static uint64_t pool_size_from_settings(uint64_t p_video_memory_budget);
	// p_settings.pool_bytes 0: from the settings.
	bool initialize(RenderingDevice *p_rd, const Settings &p_settings);
	void finalize();
	bool is_initialized() const { return rd != nullptr; }

	// One update: free p_unloads (group slots), then place p_loads, whose CLAS this frame's build wrote into scratch
	// (p_built_sizes: uint32 bytes each, p_built_addresses: uint64 each, both storage buffers, p_built_count entries).
	// Records the passes and, where the device has cluster acceleration structures, the move build. Loads past
	// guaranteed_loads() are the caller's error. p_wait_status: read the status back now (stalls; tests only).
	void update(const LocalVector<uint32_t> &p_unloads, const LocalVector<Load> &p_loads, RID p_built_sizes, RID p_built_addresses, bool p_wait_status = false);

	uint32_t guaranteed_loads() const;
	void _status_received_public(const Vector<uint8_t> &p_data); // The state buffer's bytes, read back.
	const Status &get_status() const { return status; }
	uint32_t get_unit_count() const { return unit_count; }
	uint32_t get_max_units() const { return max_units; }
	RID get_pool_buffer() const { return pool_buffer; }
	uint64_t get_pool_address() const { return pool_address; }
	RID get_clas_address_buffer() const { return clas_addresses; } // uint64 per cluster slot.
	RID get_group_allocation_buffer() const { return group_allocations; } // uvec2 (unit, units) per group slot.
	RID get_used_bits_buffer() const { return used_bits; }

	// BERLENGA_CLAS_POOL_SELFTEST=1: random loads and unloads on the device allocator, checked against the rules
	// (no overlap, bits = live allocations, every load within the budget placed). Runs on lavapipe.
	static void self_test(RenderingDevice *p_rd);

	~ClasPool() { finalize(); }
};
