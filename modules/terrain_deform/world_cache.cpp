/**************************************************************************/
/*  world_cache.cpp                                                       */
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

#include "world_cache.h"

#include "world_cache_code.gen.h"

#include "core/config/project_settings.h"
#include "core/crypto/crypto_core.h"
#include "core/io/compression.h"
#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/io/marshalls.h"
#include "core/object/object.h"
#include "core/object/ref_counted.h"
#include "core/os/mutex.h"
#include "core/os/os.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/safe_refcount.h"

// Large pieces of a key are digested with XXH64 first (below); inlined here, so the module does not depend on how
// zstd was linked.
#define XXH_INLINE_ALL
#include "thirdparty/zstd/common/xxhash.h"

#ifdef WINDOWS_ENABLED
#include <sys/utime.h>
#else
#include <utime.h>
#endif

namespace {

Mutex cache_mutex;
bool resolved = false;
bool enabled = false;
String root;
// What the key holds for the code: the build's source fingerprint (WORLD_CACHE_CODE_HASH, modules/terrain_deform/SCsub),
// or the executable's size and modification time when BERLENGA_WORLD_CACHE_KEY=exe (every rebuild starts clean, as
// before 8 Dec 2026) or the fingerprint is missing.
uint8_t code_key[32] = {};
bool code_from_exe = false;

// Per stage, for the report (get_stage_report): pieces loaded and missed, time spent loading, time between a miss and
// its store (the stage computing that piece), bytes stored.
struct StageStats {
	uint64_t loaded = 0;
	uint64_t missed = 0;
	uint64_t stored = 0;
	uint64_t stored_bytes = 0;
	uint64_t load_usec = 0;
	uint64_t compute_usec = 0;
};
Mutex stats_mutex;
HashMap<String, StageStats> stage_stats;
HashMap<String, uint64_t> miss_start; // stage/name -> ticks of the miss
SafeNumeric<uint64_t> loaded_count;
SafeNumeric<uint64_t> stored_count;
SafeNumeric<uint64_t> evicted_count;
SafeNumeric<uint64_t> evicted_bytes;
uint64_t budget = 0; // bytes, 0 = no cap
const int64_t DEFAULT_BUDGET_MB = 4096;
// The largest piece a load takes (decompressed in one buffer). A grown woodland stand is about 2.5 GB of meshes (the
// deer wood's beech stand: 90M vertices, 200M indices), past the 2 GB this was.
const uint64_t MAX_RAW = uint64_t(8) << 30;
const uint32_t FILE_MAGIC = 0x31435742; // "BWC1"
const uint64_t HEADER_SIZE = 20; // magic, raw size (u64), packed size, reserved

void resolve() {
	MutexLock lock(cache_mutex);
	if (resolved) {
		return;
	}
	resolved = true;
	ProjectSettings *ps = ProjectSettings::get_singleton();
	enabled = ps && bool(ps->get_setting("world/cache/enabled", true));
	if (!enabled) {
		return;
	}
	String path = ps->get_setting("world/cache/path", String());
	if (path.is_empty()) {
		path = OS::get_singleton()->get_cache_path().path_join("berlenga").path_join("world");
	} else if (path.begins_with("res://") || path.begins_with("user://")) {
		path = ps->globalize_path(path);
	}
	const String code = WORLD_CACHE_CODE_HASH;
	code_from_exe = OS::get_singleton()->get_environment("BERLENGA_WORLD_CACHE_KEY") == "exe" || code.length() != 64;
	if (code_from_exe) {
		const String exe = OS::get_singleton()->get_executable_path();
		const uint64_t stamp[2] = { FileAccess::get_modified_time(exe), uint64_t(MAX(FileAccess::get_size(exe), int64_t(0))) };
		if (stamp[0] == 0) {
			enabled = false; // no stamp for the engine: compute everything
			return;
		}
		memcpy(code_key, stamp, sizeof(stamp));
	} else {
		const Vector<uint8_t> h = code.hex_decode();
		memcpy(code_key, h.ptr(), MIN(int64_t(h.size()), int64_t(sizeof(code_key))));
	}
	if (DirAccess::make_dir_recursive_absolute(path) != OK) {
		enabled = false; // nowhere to write: compute everything
		return;
	}
	root = path;
	// The size cap: BERLENGA_WORLD_CACHE_MB, else world/cache/max_mb (4096; 0 = none).
	int64_t mb = int64_t(ps->get_setting("world/cache/max_mb", DEFAULT_BUDGET_MB));
	const String env = OS::get_singleton()->get_environment("BERLENGA_WORLD_CACHE_MB");
	if (!env.is_empty() && env.is_valid_int()) {
		mb = env.to_int();
	}
	budget = uint64_t(MAX(mb, int64_t(0))) * 1024 * 1024;
}

// Pieces in 256 folders by the first two hex digits of their name, so a stage with hundreds of thousands of pieces
// (the ground's height pages) keeps each folder small.
String piece_path(const char *p_stage, const String &p_name) {
	return root.path_join(p_name.substr(0, 2)).path_join(String(p_stage) + "_" + p_name + ".bin");
}

SafeFlag shard_made[256];

bool make_shard(const String &p_name) {
	const int s = p_name.substr(0, 2).hex_to_int();
	if (s < 0 || s > 255) {
		return false;
	}
	if (!shard_made[s].is_set()) {
		if (DirAccess::make_dir_recursive_absolute(root.path_join(p_name.substr(0, 2))) != OK) {
			return false;
		}
		shard_made[s].set();
	}
	return true;
}

// The size cap, over the whole cache. ccache holds each of its folders to its share of max_size ("Cache size
// management" in its manual), which suits pieces of about one size; here pieces run from a few kB (rock cells) to tens
// of MB (a plant species set), and a folder held to 1/256 of 4 GB (16 MB) lost every other piece in it to one plant
// set, and that set to the next small store, so warm launches regrew what they had just stored (issue 431). Now the
// folders' sizes are counted once (on the first store) and kept up to date, and a store that takes the sum over the
// cap deletes the oldest pieces of the whole cache (by write time, least recently written first) down to 80% of it.
// A load touches its piece's time (touch_piece), so the order is least recently used, as ccache's LRU cleanup: pieces of
// older code (no longer keyed) and of scenes not run lately go first, pieces every launch reads stay.
Mutex budget_mutex;
bool budget_counted = false;
uint64_t total_bytes = 0;
uint64_t last_log_usec = 0;

struct PieceFile {
	uint64_t time = 0;
	uint64_t size = 0;
	String path;
	bool operator<(const PieceFile &p_other) const { return time < p_other.time; }
};

// Sizes from the file system's entry (no open); write times only when p_times (eviction).
void list_shard(int p_shard, LocalVector<PieceFile> &r_files, bool p_times) {
	const String dir = root.path_join(String::num_int64(p_shard, 16).lpad(2, "0"));
	Ref<DirAccess> da = DirAccess::open(dir);
	if (da.is_null()) {
		return;
	}
	da->list_dir_begin();
	for (String f = da->get_next(); !f.is_empty(); f = da->get_next()) {
		if (da->current_is_dir() || !f.ends_with(".bin")) {
			continue;
		}
		PieceFile pf;
		pf.path = dir.path_join(f);
		pf.time = p_times ? FileAccess::get_modified_time(pf.path) : 0;
		pf.size = uint64_t(MAX(FileAccess::get_size(pf.path), int64_t(0)));
		r_files.push_back(pf);
	}
	da->list_dir_end();
}

void list_all(LocalVector<PieceFile> &r_files, bool p_times) {
	for (int s = 0; s < 256; s++) {
		list_shard(s, r_files, p_times);
	}
}

// After a piece of p_size bytes went in at p_path: keep the whole cache within its cap.
void keep_budget(const String &p_path, uint64_t p_size) {
	if (budget == 0) {
		return;
	}
	MutexLock lock(budget_mutex);
	if (!budget_counted) {
		// Counted once, with the piece just stored in it.
		LocalVector<PieceFile> files;
		list_all(files, false);
		total_bytes = 0;
		for (const PieceFile &pf : files) {
			total_bytes += pf.size;
		}
		budget_counted = true;
	} else {
		total_bytes += p_size;
	}
	if (total_bytes <= budget) {
		return;
	}
	LocalVector<PieceFile> files;
	list_all(files, true);
	files.sort();
	uint64_t total = 0;
	for (const PieceFile &pf : files) {
		total += pf.size;
	}
	uint64_t n = 0, freed = 0;
	for (const PieceFile &pf : files) {
		if (total <= budget * 8 / 10) {
			break;
		}
		if (pf.path == p_path) {
			continue; // never the piece just stored
		}
		if (DirAccess::remove_absolute(pf.path) == OK) {
			total -= pf.size;
			freed += pf.size;
			n++;
		}
	}
	total_bytes = total;
	evicted_count.add(n);
	evicted_bytes.add(freed);
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (n > 0 && (last_log_usec == 0 || now - last_log_usec > 30000000)) {
		last_log_usec = now;
		print_line(vformat("WorldCache: over its %d MB cap, %d pieces (%.1f MB) evicted oldest first so far (BERLENGA_WORLD_CACHE_MB or world/cache/max_mb).", int64_t(budget / (1024 * 1024)), int64_t(evicted_count.get()), double(evicted_bytes.get()) / (1024.0 * 1024.0)));
	}
}

} // namespace

WorldCacheKey::WorldCacheKey(const char *p_stage, CodeKey p_code) {
	resolve();
	stage = p_stage;
	CryptoCore::SHA256Context *c = memnew(CryptoCore::SHA256Context);
	c->start();
	ctx = c;
	const char tag[] = "berlenga world cache 3"; // 2: large pieces by XXH64 digest; 3: code fingerprint, not the exe
	bytes(tag, sizeof(tag));
	bytes(p_stage, strlen(p_stage) + 1);
	if (p_code == CODE_KEY_BUILD) {
		bytes(code_key, sizeof(code_key));
	}
}

WorldCacheKey::~WorldCacheKey() {
	memdelete(static_cast<CryptoCore::SHA256Context *>(ctx));
}

void WorldCacheKey::bytes(const void *p_data, size_t p_size) {
	if (p_size == 0) {
		return;
	}
	CryptoCore::SHA256Context *c = static_cast<CryptoCore::SHA256Context *>(ctx);
	// A large piece (a terrain grid: a key over a generator's whole result hashes some hundred MB, several times a
	// launch, issue 431) goes in as its length and two XXH64 digests under different seeds (128 bits), about 20x
	// faster than SHA-256 in software; the key stays SHA-256 over those and the small pieces. Cache keys need no
	// resistance to crafted inputs, only to accidental collisions (as build caches key by fast digests: ccache's
	// BLAKE3, Bazel's remote cache by digest of content); 128 bits keeps those negligible.
	static constexpr size_t LARGE = 64 * 1024;
	if (p_size >= LARGE) {
		const uint64_t d[] = { uint64_t(p_size), uint64_t(XXH64(p_data, p_size, 0x9E3779B97F4A7C15ull)), uint64_t(XXH64(p_data, p_size, 0xC2B2AE3D27D4EB4Full)) };
		c->update(reinterpret_cast<const uint8_t *>(d), sizeof(d));
		return;
	}
	c->update(static_cast<const uint8_t *>(p_data), p_size);
}

bool WorldCacheKey::object(const Object *p_object) {
	if (!p_object) {
		value(uint8_t(0));
		return true;
	}
	// A RefCounted nothing holds (on the stack, or not yet in a Ref) would be freed when this Variant lets go of it.
	const RefCounted *rc = Object::cast_to<RefCounted>(p_object);
	ERR_FAIL_COND_V_MSG(rc && rc->get_reference_count() == 0, false, "WorldCacheKey: a RefCounted object must be held by a Ref to be keyed.");
	const Variant v(const_cast<Object *>(p_object));
	int len = 0;
	if (encode_variant(v, nullptr, len, true) != OK || len <= 0) {
		return false;
	}
	Vector<uint8_t> buf;
	buf.resize(len);
	if (encode_variant(v, buf.ptrw(), len, true) != OK) {
		return false;
	}
	array(buf.ptr(), buf.size());
	return true;
}

String WorldCacheKey::finish() {
	unsigned char hash[32];
	static_cast<CryptoCore::SHA256Context *>(ctx)->finish(hash);
	return String::hex_encode_buffer(hash, 16);
}

bool WorldCache::is_enabled() {
	resolve();
	return enabled;
}

namespace {

// The piece's header and packed bytes; false when it is missing, foreign or short.
bool read_piece(const char *p_stage, const String &p_name, uint64_t &r_raw, Vector<uint8_t> &r_packed) {
	Ref<FileAccess> f = FileAccess::open(piece_path(p_stage, p_name), FileAccess::READ);
	if (f.is_null() || f->get_length() < HEADER_SIZE || f->get_32() != FILE_MAGIC) {
		return false;
	}
	r_raw = f->get_64();
	const uint32_t packed = f->get_32();
	if (packed != f->get_length() - HEADER_SIZE || (packed == 0) != (r_raw == 0)) {
		return false;
	}
	f->get_32(); // reserved
	r_packed.resize(packed);
	return f->get_buffer(r_packed.ptrw(), packed) == packed;
}

// A piece read now: its modification time set to now, so eviction (oldest first) keeps what launches use.
void touch_piece(const char *p_stage, const String &p_name) {
	const String path = piece_path(p_stage, p_name);
#ifdef WINDOWS_ENABLED
	_wutime(reinterpret_cast<const wchar_t *>(path.utf16().get_data()), nullptr);
#else
	utime(path.utf8().get_data(), nullptr);
#endif
}

void note_load(const char *p_stage, const String &p_name, uint64_t p_start, bool p_hit) {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	MutexLock lock(stats_mutex);
	StageStats &st = stage_stats[String(p_stage)];
	st.load_usec += now - p_start;
	if (p_hit) {
		st.loaded++;
	} else {
		st.missed++;
		miss_start[String(p_stage) + "/" + p_name] = now;
	}
}

void note_store(const char *p_stage, const String &p_name, uint64_t p_bytes) {
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	MutexLock lock(stats_mutex);
	StageStats &st = stage_stats[String(p_stage)];
	st.stored++;
	st.stored_bytes += p_bytes;
	const String k = String(p_stage) + "/" + p_name;
	HashMap<String, uint64_t>::Iterator it = miss_start.find(k);
	if (it) {
		st.compute_usec += now - it->value;
		miss_start.remove(it);
	}
}

} // namespace

bool WorldCache::load(const char *p_stage, const String &p_name, uint8_t *r_data, size_t p_size) {
	if (!is_enabled()) {
		return false;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	uint64_t raw = 0;
	Vector<uint8_t> src;
	if (!read_piece(p_stage, p_name, raw, src) || raw != p_size) {
		note_load(p_stage, p_name, t0, false);
		return false;
	}
	if (p_size > 0 && Compression::decompress(r_data, int64_t(p_size), src.ptr(), src.size(), Compression::MODE_ZSTD) != int64_t(p_size)) {
		note_load(p_stage, p_name, t0, false);
		return false;
	}
	loaded_count.increment();
	touch_piece(p_stage, p_name);
	note_load(p_stage, p_name, t0, true);
	return true;
}

bool WorldCache::load_any(const char *p_stage, const String &p_name, Vector<uint8_t> &r_data) {
	if (!is_enabled()) {
		return false;
	}
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	uint64_t raw = 0;
	Vector<uint8_t> src;
	if (!read_piece(p_stage, p_name, raw, src) || raw > MAX_RAW) {
		note_load(p_stage, p_name, t0, false);
		return false;
	}
	r_data.resize(int64_t(raw));
	if (raw > 0 && Compression::decompress(r_data.ptrw(), int64_t(raw), src.ptr(), src.size(), Compression::MODE_ZSTD) != int64_t(raw)) {
		note_load(p_stage, p_name, t0, false);
		return false;
	}
	loaded_count.increment();
	touch_piece(p_stage, p_name);
	note_load(p_stage, p_name, t0, true);
	return true;
}

bool WorldCache::store(const char *p_stage, const String &p_name, const uint8_t *p_data, size_t p_size) {
	if (!is_enabled()) {
		return false;
	}
	if (uint64_t(p_size) > MAX_RAW) {
		return false; // A piece no load would take.
	}
	Vector<uint8_t> dst;
	dst.resize(Compression::get_max_compressed_buffer_size(int64_t(p_size), Compression::MODE_ZSTD));
	const int64_t packed = p_size > 0 ? Compression::compress(dst.ptrw(), p_data, int64_t(p_size), Compression::MODE_ZSTD) : 0;
	if (packed < 0 || packed > int64_t(UINT32_MAX)) {
		return false; // The header holds the packed size in 32 bits.
	}
	if (!make_shard(p_name)) {
		return false;
	}
	// Written beside its name and moved over it, so a reader never sees half a piece.
	const String path = piece_path(p_stage, p_name);
	const String tmp = path + "." + itos(OS::get_singleton()->get_process_id()) + "." + itos(int64_t(Thread::get_caller_id() & 0x7fffffff)) + ".tmp";
	bool written = false;
	{
		Ref<FileAccess> f = FileAccess::open(tmp, FileAccess::WRITE);
		if (f.is_null()) {
			return false;
		}
		f->store_32(FILE_MAGIC);
		f->store_64(p_size);
		f->store_32(uint32_t(packed));
		f->store_32(0);
		written = f->store_buffer(dst.ptr(), packed);
		f->flush();
		written = written && f->get_error() == OK; // (A full disk shows here.)
	}
	if (!written || DirAccess::rename_absolute(tmp, path) != OK) {
		DirAccess::remove_absolute(tmp);
		return false;
	}
	stored_count.increment();
	note_store(p_stage, p_name, HEADER_SIZE + uint64_t(packed));
	keep_budget(path, HEADER_SIZE + uint64_t(packed));
	return true;
}

uint64_t WorldCache::get_loaded() {
	return loaded_count.get();
}

uint64_t WorldCache::get_stored() {
	return stored_count.get();
}

uint64_t WorldCache::get_evicted() {
	return evicted_count.get();
}

uint64_t WorldCache::get_budget() {
	resolve();
	return budget;
}

Dictionary WorldCache::get_stage_report() {
	resolve();
	Dictionary d;
	MutexLock lock(stats_mutex);
	for (const KeyValue<String, StageStats> &kv : stage_stats) {
		Dictionary st;
		st["loaded"] = int64_t(kv.value.loaded);
		st["missed"] = int64_t(kv.value.missed);
		st["stored"] = int64_t(kv.value.stored);
		st["stored_mb"] = double(kv.value.stored_bytes) / (1024.0 * 1024.0);
		st["load_s"] = double(kv.value.load_usec) * 1e-6;
		st["compute_s"] = double(kv.value.compute_usec) * 1e-6;
		d[kv.key] = st;
	}
	return d;
}

String WorldCache::get_code_key() {
	resolve();
	return code_from_exe ? String("exe") : String::hex_encode_buffer(code_key, 8);
}
