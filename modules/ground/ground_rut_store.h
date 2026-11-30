/**************************************************************************/
/*  ground_rut_store.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                      https://berlenga.canilho.net                      */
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

#include "ground_deform_field.h"

#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"

// Ruts kept across the world (mud round 3, docs/ideas/mud.md): the field's tiles written to disk as they leave it
// and read back when it comes over them again, so a print made anywhere is there when the player returns, in this
// session or the next. One zstd file per world tile, in the cache's own layout (TILE x TILE texels of STRIDE uints:
// half dent | half rim, half fresh tint | half water depth, half the water's clay kg/m2 | half the sward regrown over
// it 0..1), named by the field's
// texel so fields of other sizes never read each other's.
class GroundRutStore {
public:
	static constexpr int STRIDE = 3;

private:
	String dir;
	String prefix;
	bool scanned = false;
	HashSet<Vector2i> on_disk;
	HashMap<Vector2i, double> written; // unix time each tile was written this session

	String _path(Vector2i p_tile) const;
	void _scan();

public:
	// p_dir empty: off. Rescans when the folder or the field's texel changed.
	void configure(const String &p_dir, const String &p_kind, float p_texel);
	bool is_on() const { return !dir.is_empty(); }
	bool has(Vector2i p_tile);
	// Writes the field's tile (p_tx, p_tz in field tiles) at world tile p_tile, or removes its file if it is flat.
	void store(const GroundDeformField &p_field, Vector2i p_tile, int p_tx, int p_tz);
	// r_age: seconds since it was written (0 for a file without a time).
	bool load(Vector2i p_tile, LocalVector<uint32_t> &r_data, double *r_age = nullptr);
	// Seconds since this session wrote the tile, or -1.
	double written_ago(Vector2i p_tile) const;
	// Deletes every tile file of this field.
	void clear();
	int count();
	// The field's tile as the cache packs it; false if it is flat.
	static bool pack(const GroundDeformField &p_field, int p_tx, int p_tz, LocalVector<uint32_t> &r_data);
	// Writes a packed tile into the field at its tile (p_tx, p_tz); marks it active.
	static void unpack(GroundDeformField &r_field, int p_tx, int p_tz, const LocalVector<uint32_t> &p_data);
};

// The ground lattice's own state kept with the ruts (mud round 5): a cell's values (desiccation cracks: drying state,
// cycles, the pool that laid its clay) written as the lattice moves off it and read back when it returns, so a dried
// puddle comes back cracked. Blocks of B x B cells, held in memory and written to one zstd file each (named by the
// lattice spacing) on flush; each cell carries the seconds after its block's base time it was written, for ageing.
class GroundCellStore {
public:
	static constexpr int B = 32;
	static constexpr int F = 4; // floats per cell: three values, then seconds after the block's base

private:
	struct Block {
		LocalVector<float> v;
		double base = 0.0;
		bool dirty = false;
	};
	String dir;
	String prefix;
	bool scanned = false;
	HashSet<Vector2i> on_disk;
	HashMap<Vector2i, Block> blocks;

	String _path(Vector2i p_block) const;
	void _scan();
	Block *_block(Vector2i p_block, bool p_create);
	void _write(Vector2i p_block, const Block &p_b);

public:
	void configure(const String &p_dir, const String &p_kind, float p_spacing);
	bool is_on() const { return !dir.is_empty(); }
	// Keeps the cell's values (at most F - 1); all zero they are written only over a kept cell.
	void put(Vector2i p_cell, const float *p_values, int p_count);
	// The cell's kept values; false if none. r_age: seconds since they were written.
	bool get(Vector2i p_cell, float *r_values, int p_count, double *r_age);
	// Writes the changed blocks; p_drop also lets go of them all in memory.
	void flush(bool p_drop);
	// Deletes every block file of this kind, and what is held.
	void clear();
};
