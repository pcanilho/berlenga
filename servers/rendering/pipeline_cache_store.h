/**************************************************************************/
/*  pipeline_cache_store.h                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "core/os/mutex.h"
#include "core/string/ustring.h"
#include "core/templates/hash_map.h"
#include "core/templates/vector.h"

// The driver's pipeline cache on disk, in parts: one driver cache object, and one file, per shader (the caller's key).
// A single driver cache can't tell which of its pipelines are still used, so it only ever grows. With parts, each use is
// known, and the parts unused for the longest go once the directory is full (the LRU cache with a bound that
// VK_KHR_pipeline_binary was made for, and that Mesa's disk cache keeps; docs/ideas/pipeline-precompilation.md, "Cache
// parts"). Keys hash the shader's contents, so every engine build shares the directory, and a part is only in memory
// around the pipelines made from it.
//
// acquire(), release() and save() may be called from any thread.
class PipelineCacheStore {
public:
	// The driver's side: one cache object per part. 0 is no object.
	class Backend {
	public:
		virtual uint64_t part_create(const uint8_t *p_data, uint64_t p_size) = 0; // From a part's saved bytes, or empty.
		virtual uint64_t part_get_size(uint64_t p_part) = 0; // Of its bytes now. May wait for a pipeline that is being made with it.
		virtual bool part_get_data(uint64_t p_part, Vector<uint8_t> &r_data) = 0;
		virtual void part_free(uint64_t p_part) = 0;
		virtual ~Backend() {}
	};

	struct Statistics {
		uint32_t parts = 0; // On disk.
		uint64_t bytes = 0; // On disk.
		uint32_t used = 0; // Since open().
		uint32_t used_from_disk = 0;
		uint32_t evicted = 0;
		uint32_t in_memory = 0;
	};

private:
	struct Part {
		uint64_t last_used = 0; // `clock` at the last use, across launches.
		uint64_t disk_size = 0; // Of the file. 0: none.
		uint64_t object = 0;
		uint64_t object_size = 0; // The object's bytes when it was made from the file, or last saved.
		uint32_t users = 0; // The object may only go at 0.
		Mutex load_mutex; // One thread reads the file, the others that want the part wait for it.
	};

	static constexpr uint32_t PART_MAGIC = 0x50435042; // "BPCP"
	static constexpr uint32_t INDEX_MAGIC = 0x49435042; // "BPCI"
	static constexpr uint32_t FORMAT_VERSION = 1;
	static constexpr uint64_t INDEX_INTERVAL_USEC = 10000000;

	Backend *backend = nullptr;
	String directory;
	uint64_t device_hash = 0;
	uint64_t max_size = 0;
	uint64_t empty_size = 0; // What the driver reports for an object without pipelines.

	Mutex mutex; // Guards all below, and each part's fields. Never held across a file or a driver call that may wait.
	HashMap<uint64_t, Part *> parts;
	uint64_t clock = 0;
	uint64_t clock_at_open = 0;
	uint64_t total_size = 0;
	bool index_dirty = false;
	Statistics statistics;

	Mutex save_mutex; // One save() at a time.
	uint64_t index_saved_usec = 0;
	bool warned_full = false;

	String _part_path(uint64_t p_key) const;
	bool _read_part(uint64_t p_key, Vector<uint8_t> &r_data) const;
	uint64_t _write_part(uint64_t p_key, const Vector<uint8_t> &p_data) const; // Returns the file's size, 0 if it failed.
	void _read_index();
	void _write_index();
	bool _make_room(uint64_t p_limit, uint64_t p_except);

public:
	// False if the directory can't be made. Files written for another p_device (its identity and driver version) are deleted.
	bool open(Backend *p_backend, const String &p_directory, const Vector<uint8_t> &p_device, uint64_t p_max_size);
	// The part's object, to make a pipeline with, until release(). 0: go without.
	uint64_t acquire(uint64_t p_key);
	void release(uint64_t p_key);
	// Writes the parts that grew once they grew by p_min_growth bytes together, and lets go of the objects not in use.
	// p_closing: whatever they grew by, and also those with a pipeline in the making.
	void save(uint64_t p_min_growth, bool p_closing);
	// Without saving. No part may be in use.
	void close();
	bool is_open() const { return backend != nullptr; }
	Statistics get_statistics();

	~PipelineCacheStore() { close(); }
};
