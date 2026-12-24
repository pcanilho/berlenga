/**************************************************************************/
/*  world_cache.h                                                         */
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

// World cache: the results of the terrain's expensive deterministic stages (dune tiles, erosion tiles, rock obstacle
// cells, plant sets, cloud noise), kept on disk under a hash of everything a piece reads, so a later launch loads the
// same bytes instead of computing them again (docs/ideas/optimisation.md, "world cache"; docs/ideas/scene-cache.md).
// Pieces are per stage and per zone (a tile or cell), so an edit recomputes only the zones whose inputs changed. The
// key also holds the code's fingerprint (a SHA-256 of the sources that can shape a piece and the build options, made
// by modules/terrain_deform/SCsub), so a rebuild that changed a generator never reads results of other code, and a
// rebuild that changed only the renderer or the editor keeps them. BERLENGA_WORLD_CACHE_KEY=exe keys on the running
// executable's size and modification time instead (every rebuild starts clean).
//
// Pieces are files in 256 folders by the first two hex digits of their name.
// Settings: world/cache/enabled (default on), world/cache/path (default: the OS cache folder's berlenga/world) and
// world/cache/max_mb (4096; the environment's BERLENGA_WORLD_CACHE_MB wins; 0 = no cap): over the cap a store deletes
// the least recently used pieces of the whole cache (a load touches its piece), down to 80% of it.
// Thread-safe: stages call it from worker threads.

#include "core/string/ustring.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"
#include "core/variant/dictionary.h"

#include <cstdint>

class WorldCacheKey {
	void *ctx = nullptr;

public:
	enum CodeKey {
		CODE_KEY_BUILD, // the build's code fingerprint (or the executable's stamp) is part of the key
		// The stage keys its own code: it adds a version of the one encoder that shapes its piece (a third-party
		// compressor whose output does not change when the generators do), as Unreal's derived data cache keys a
		// texture on its compressor's version. Pieces then survive rebuilds.
		CODE_KEY_STAGE_VERSION,
	};
	explicit WorldCacheKey(const char *p_stage, CodeKey p_code = CODE_KEY_BUILD);
	~WorldCacheKey();
	WorldCacheKey(const WorldCacheKey &) = delete;
	WorldCacheKey &operator=(const WorldCacheKey &) = delete;

	void bytes(const void *p_data, size_t p_size);
	template <typename T>
	void value(const T &p_value) { bytes(&p_value, sizeof(T)); }
	template <typename T>
	void array(const T *p_data, size_t p_count) {
		value(uint64_t(p_count));
		bytes(p_data, sizeof(T) * p_count);
	}
	// Every stored property of p_object, its resources' too (marshalled as a scene file stores them). False when they
	// cannot be marshalled: the caller then computes and does not cache.
	bool object(const class Object *p_object);
	// The stage's file name for everything added so far. Call once.
	String finish();

	const char *stage = "";
};

class WorldCache {
public:
	static bool is_enabled();
	// The bytes stored under p_name for p_stage, when they are there and exactly p_size long.
	static bool load(const char *p_stage, const String &p_name, uint8_t *r_data, size_t p_size);
	// The same for a piece of any length.
	static bool load_any(const char *p_stage, const String &p_name, Vector<uint8_t> &r_data);
	// Whether the piece was written: not with the cache off, for a piece no load would take, or on a full disk.
	static bool store(const char *p_stage, const String &p_name, const uint8_t *p_data, size_t p_size);
	// The same between a piece and a file at p_path, in steps of a megabyte: for pieces that a resource file holds, which
	// are as large as the plants of a scene. An empty piece counts as missing.
	static bool load_to_file(const char *p_stage, const String &p_name, const String &p_path);
	static void store_file(const char *p_stage, const String &p_name, const String &p_path);
	// Counters for the log: pieces loaded and stored since the start.
	static uint64_t get_loaded();
	static uint64_t get_stored();
	// Pieces deleted to keep the cache within its cap since the start, and the cap (bytes, 0 = none).
	static uint64_t get_evicted();
	static uint64_t get_budget();
	// Per stage: pieces loaded, missed and stored, MB stored, seconds loading and seconds computing (from a miss to its
	// store), since the start.
	static Dictionary get_stage_report();
	// The first 8 bytes of the code fingerprint in hex, or "exe" when keyed on the executable.
	static String get_code_key();
};
