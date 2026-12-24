/**************************************************************************/
/*  ground_deform_gpu.h                                                   */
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

#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "core/templates/rid.h"
#include "core/templates/safe_refcount.h"
#include "core/variant/variant.h"
#include "scene/resources/texture_rd.h"

class RenderingDevice;

class GroundDeformField;

// The render-thread side of the print field on the GPU, for SnowSurface3D (docs/ideas/snow.md, follow-up 13)
// and GroundSurface3D (docs/ideas/sand.md, stage 0). The node builds one frame of work on the main thread (parameters, the stamps of the bodies that
// pressed, tiles moving in and out of the cache) and posts it here with step(); results come back
// asynchronously (the collision heights and a packed copy of the field) and the node takes them with
// take_*().
class GroundDeformGPU : public RefCounted {
	GDSOFTCLASS(GroundDeformGPU, RefCounted);

public:
	enum Flags {
		STEP_RESET = 1 << 0, // clear the field
		STEP_SHIFT = 1 << 1, // store leaving tiles, then move the field by whole tiles
		STEP_STAMPS = 1 << 2,
		STEP_SLUMP = 1 << 3,
		STEP_RELAX = 1 << 4,
		STEP_BLIT = 1 << 5,
		STEP_COLLISION = 1 << 6, // heights for the collision patch, read back
		STEP_READBACK = 1 << 7, // the packed field, read back
		STEP_GROUND = 1 << 8, // new ground heights
		STEP_COVER = 1 << 9, // new cover cells
		STEP_SYNC = 1 << 10, // read back now, blocking (tests)
		STEP_WATER = 1 << 11, // standing water (ground): Dims::water_passes pipe-model substeps
		STEP_RUNOFF = 1 << 12, // runoff channels (ground): the water erodes and carries sand in each water substep
		STEP_MUDWAVE = 1 << 13, // waves in liquid mud (ground): Dims::mud_passes substeps
	};
	static constexpr int PARAMS_BYTES = 912;
	static constexpr int STAMP_BYTES = 112;
	static constexpr int STONE_VEC4S = 1 + 2 * 64; // GroundSurface3D::GPU_STONES

	// Sizes: field texels per side, ground lattice per side, cover cells per side, cache slots, collision
	// vertices per side.
	struct Dims {
		int n = 0;
		int gn = 0;
		int cn = 0;
		int slots = 0;
		int coll_w = 0;
		int stride = 1; // uints per texel in the cache and the read back: 1 (dent, rim), 2 (and fresh)
		int slump_passes = 1; // slumping passes per step (a finer field needs more to move as far in a second)
		int cover_vec4s = 2; // vec4s per cover cell: 2 snow, 4 ground (the third: water inputs; the fourth: mud slides)
		// The ground's cover ends with its hidden stones (GroundSurface3D::_gpu_cells(), round 16.1).
		int cover_bytes() const { return MAX(cn * cn, 1) * 16 * cover_vec4s + (cover_vec4s == 4 ? STONE_VEC4S * 16 : 0); }
		int water_passes = 0; // pipe-model substeps this step (STEP_WATER)
		int morph_passes = 1; // bed substeps a pipe-model substep (STEP_RUNOFF)
		int mud_passes = 0; // liquid mud wave substeps this step (STEP_MUDWAVE)
	};

	static bool is_available();

	GroundDeformGPU();
	~GroundDeformGPU();
	// Frees the GPU objects (on the render thread, waiting for it). Call before dropping the last reference.
	void shutdown();

	// Main thread. Posts the work to the render thread.
	// p_uploads: whole cache tiles written before the tile moves, each an int32 slot and TILE x TILE x stride
	// uints packed as the cache holds them (the near field seeds tiles it has never held from the coarse field).
	void step(const Dims &p_dims, int p_flags, const PackedByteArray &p_params, const PackedByteArray &p_ground, const PackedByteArray &p_cover, const PackedByteArray &p_stamps, const PackedByteArray &p_stores, const PackedByteArray &p_shift, Vector2i p_origin, Vector2 p_collision_center, const PackedByteArray &p_uploads = PackedByteArray());
	// The texture the material samples (RGBA16F: dent, rim, 1, 1 for snow; dent, rim, albedo and roughness
	// factors for the ground), once built; invalid before.
	RID get_texture() const;
	uint64_t get_texture_serial() const { return texture_serial.get(); }
	// The latest collision heights (already divided by the spacing) and the centre they were taken at.
	bool take_collision(PackedFloat32Array &r_heights, Vector2 &r_center);
	// The latest packed field (half floats dent, rim per texel, then fresh and the slumping owed with a stride of
	// 2, then for the ground blocks of (water depth, bed cut) and (clay kg/m3, 0) per texel) and the origin it was taken at.
	bool take_field(PackedByteArray &r_packed, Vector2i &r_origin);
	// The cumulative volume add_water's takes could not find (mm3, wraps at 2^32), as last read back.
	uint32_t get_water_moved_mm3(int p_k) {
		MutexLock lock(mutex);
		return water_moved_mm3[p_k];
	}
	uint32_t get_water_owed_mm3() {
		MutexLock lock(mutex);
		return water_owed_mm3;
	}
	// uints per texel in the packed read back.
	static int packed_uints(int p_stride) { return p_stride == 2 ? 4 : 1; }
	static constexpr int LEDGER_BYTES = 16; // the water ledger, after the packed field
	// uints per texel in the tile cache: the ground's third is its water's clay (kg/m2 | 0; mud round 5).
	static int cache_uints(int p_stride) { return p_stride == 2 ? 3 : 1; }

private:
	RenderingDevice *rd = nullptr;
	RID shader;
	RID pipeline;
	RID buf_params;
	RID buf_state[2];
	int cur = 0;
	RID buf_give;
	RID buf_ground;
	RID buf_cover;
	RID buf_stamps;
	int stamps_capacity = 0;
	RID buf_collision;
	RID buf_cache;
	RID buf_tile_ops;
	int tile_ops_capacity = 0;
	RID buf_packed;
	RID buf_water; // ground: per texel the pipe model's outflows, depth and the clay it carries (3 vec4)
	RID buf_water_tmp; // ground: the shifted depth and clay
	RID buf_ledger; // ground: water add_water could not take, mm3 (cumulative, wraps)
	RID buf_mud; // ground: the liquid mud's pipe outflows (mud round 14)
	// Dry, firm ground binds 16-byte tokens for the three above; they stay real once made, until the field starts over.
	bool water_live = false;
	bool mud_live = false;
	int cache_slots = 0; // tiles buf_cache has room for now: doubles as the cache fills, up to dims.slots
	RID tex_out;
	RID uset[2]; // state = buf_state[i], out = buf_state[1 - i]
	Dims dims;
	bool compiled = false;
	bool failed = false;

	mutable Mutex mutex;
	RID texture_rid; // read by the main thread
	SafeNumeric<uint64_t> texture_serial;
	bool collision_ready = false;
	PackedFloat32Array collision_heights;
	Vector2 collision_center;
	bool field_ready = false;
	// Render thread only: an async read back asked for and not yet landed.
	bool field_in_flight = false;
	bool collision_in_flight = false;
	PackedByteArray field_packed;
	uint32_t water_owed_mm3 = 0; // the ledger as last read back
	uint32_t water_moved_mm3[2] = { 0, 0 }; // the ledger's water added and taken (cumulative, wraps)
	Vector2i field_origin;

	void _rt_compile();
	void _rt_ensure(const Dims &p_dims);
	// Makes the ground's water (or liquid mud) buffers real, all zero, the first time a step needs them.
	bool _rt_hold_water();
	bool _rt_hold_mud();
	// Grows the tile cache to hold at least p_slots, keeping what is in it.
	bool _rt_hold_cache(int p_slots);
	void _rt_free_buffers();
	RID _rt_storage(int p_bytes, const char *p_name);
	void _rt_make_sets();
	void _dispatch(int64_t p_list, int p_mode, int p_count, int p_groups);

	void rt_step(const PackedInt32Array &p_dims, int p_flags, const PackedByteArray &p_params, const PackedByteArray &p_ground, const PackedByteArray &p_cover, const PackedByteArray &p_stamps, const PackedByteArray &p_stores, const PackedByteArray &p_shift, Vector2i p_origin, Vector2 p_collision_center, const PackedByteArray &p_uploads);
	void rt_on_collision(const PackedByteArray &p_data, Vector2 p_center);
	void rt_on_field(const PackedByteArray &p_data, Vector2i p_origin);
	void rt_free();
};

// The main-thread side, shared by SnowSurface3D and GroundSurface3D: the stamps of a frame, the slots of the
// tile cache on the GPU, the tile moves when the field follows the camera, and the read back into the CPU
// copy of the field.
class GroundDeformGPUHost {
public:
	static constexpr int STAMP_FLOATS = 16;
	struct Slot {
		int slot = 0;
		uint64_t used = 0;
	};
	Ref<GroundDeformGPU> gpu;
	Ref<Texture2DRD> texture;
	uint64_t texture_serial = 0;
	PackedByteArray stamps;
	PackedByteArray stores;
	PackedByteArray shift;
	PackedByteArray uploads; // seeded cache tiles (GroundDeformGPU::step's p_uploads)
	HashMap<Vector2i, Slot> cache; // world tile -> cache slot
	LocalVector<int> free_slots;
	int slots = 0;
	uint64_t cache_clock = 0;
	LocalVector<float> tile_stamped; // per field tile: time of the last stamp
	double time = 0.0;
	double slump_until = -1.0;
	uint32_t cells_hash = 0; // the last cell upload's hash: an unchanged refresh neither uploads nor restarts slides
	int n = 0;
	bool reset = true;
	bool changed = true; // since the last read back
	// Whether a print reaches the ground water (GroundSurface3D::_seep_reaches()), and what it was worked out from.
	bool seep_reaches = true;
	uint64_t seep_writes = UINT64_MAX;
	uint32_t seep_cells = 0;
	double moved = -1e9; // the time of the last tile move or reset: what came in is not read back yet

	// Drops the GPU objects and everything that refers to them.
	void release();
	// Forgets the cache (the field starts over).
	void clear_cache();
	// Queues a press (GroundDeformField::press's arguments) as a stamp over p_x0..p_x1, p_z0..p_z1 (field
	// texels); p_d is the stamp's last four floats (crack, flags, seed, extra).
	void add_stamp(GroundDeformField &r_field, const float p_v[12], const float p_d[4], int p_x0, int p_x1, int p_z0, int p_z1, const float *p_floor = nullptr);
	// The stamp's texel bounds for a footprint reaching p_span around p_position; false when outside.
	static bool stamp_bounds(const GroundDeformField &p_field, Vector3 p_position, float p_span, int &r_x0, int &r_x1, int &r_z0, int &r_z1);
	// The field is about to move to p_origin: tiles leaving with prints go to the cache, tiles coming in are
	// read from the old field or the cache, and stamps not yet sent move with the texels.
	void shift_to(const GroundDeformField &p_field, Vector2i p_origin, int p_resolution, int p_max_cached_tiles);
	// Seeds a tile the field has never held (world tile p_tile) with p_data (TILE x TILE x stride uints, as the
	// cache packs them), so the next shift_to reads it in from the cache. Takes a free or least recently used
	// slot. Call before shift_to.
	void seed_tile(Vector2i p_tile, const uint32_t *p_data, int p_stride, int p_max_cached_tiles);
	bool has_cached(Vector2i p_tile) const { return cache.has(p_tile); }
	// Whether field tile p_i (of p_nt a side) was stamped too lately for the read back to tell, or held water past 1 mm (a
	// film follows the ground) at the last one: what GroundDeformField::tile_active leaves out.
	bool tile_marked(int p_i, int p_nt) const {
		const int count = p_nt * p_nt;
		return (int(tile_stamped.size()) == count && time - tile_stamped[p_i] < 1.5) || (int(tile_deepest.size()) == count && tile_deepest[p_i] > 0.001f);
	}
	void forget_cached(Vector2i p_tile) {
		if (Slot *c = cache.getptr(p_tile)) {
			free_slots.push_back(c->slot);
			cache.erase(p_tile);
		}
	}
	// Reads the cached tiles p_tiles (world tiles inside the field, seeded with seed_tile) into the field where it
	// stands, the rest kept as they are: a tile brought back from disk (kept ruts) after the field arrived.
	// Returns false (nothing done) while a move or a reset is waiting.
	bool pull_cached(const GroundDeformField &p_field, const LocalVector<Vector2i> &p_tiles);
	// Takes a new texture RID; true when it changed.
	bool take_texture();
	// Copies the latest read back into the field's CPU arrays (and fresh, with p_stride 2; then r_owed gets the
	// most slumping any texel still owes, seconds, and r_deepest the deepest standing water, metres).
	bool take_field(GroundDeformField &r_field, int p_stride, float *r_owed = nullptr, float *r_deepest = nullptr);

private:
	// The last read back taken, and what its tiles held: the next one unpacks the tiles that differ.
	PackedByteArray taken;
	uint64_t taken_writes = 0; // the field's count of writes then: another since, and every tile is unpacked
	bool taken_fresh = false;
	LocalVector<uint8_t> tile_live;
	LocalVector<float> tile_owed;
	LocalVector<float> tile_deepest;
};
