/**************************************************************************/
/*  pipeline_cache_store.cpp                                                */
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

#include "pipeline_cache_store.h"

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/os/os.h"
#include "core/templates/hash_set.h"
#include "core/templates/hashfuncs.h"
#include "core/templates/local_vector.h"

static constexpr const char *PART_EXTENSION = ".part";
static constexpr const char *INDEX_FILE = "index";
static constexpr uint64_t PART_HEADER_SIZE = 4 + 4 + 8 + 8 + 4;

String PipelineCacheStore::_part_path(uint64_t p_key) const {
	return directory.path_join(String::num_uint64(p_key, 16).lpad(16, "0") + PART_EXTENSION);
}

// Written beside the target and moved over it, so that a launch that is killed meanwhile, or another instance reading the
// same directory, never leaves or sees half a file.
static bool _replace_file(const String &p_path, const Vector<uint8_t> &p_header, const Vector<uint8_t> &p_data) {
	const String temporary = p_path + "." + itos(OS::get_singleton()->get_process_id()) + ".tmp";
	{
		Ref<FileAccess> f = FileAccess::open(temporary, FileAccess::WRITE);
		if (f.is_null()) {
			return false;
		}
		const bool stored = f->store_buffer(p_header) && (p_data.is_empty() || f->store_buffer(p_data));
		f->flush();
		if (!stored || f->get_error() != OK) {
			f.unref();
			DirAccess::remove_absolute(temporary);
			return false;
		}
	}
	if (DirAccess::rename_absolute(temporary, p_path) != OK) {
		DirAccess::remove_absolute(temporary);
		return false;
	}
	return true;
}

static void _put(Vector<uint8_t> &r_bytes, uint64_t p_value, int p_size) {
	for (int i = 0; i < p_size; i++) {
		r_bytes.push_back(uint8_t(p_value >> (8 * i)));
	}
}

bool PipelineCacheStore::_read_part(uint64_t p_key, Vector<uint8_t> &r_data) const {
	Ref<FileAccess> f = FileAccess::open(_part_path(p_key), FileAccess::READ);
	if (f.is_null() || f->get_length() <= PART_HEADER_SIZE) {
		return false;
	}
	if (f->get_32() != PART_MAGIC || f->get_32() != FORMAT_VERSION || f->get_64() != device_hash) {
		return false;
	}
	const uint64_t size = f->get_64();
	const uint32_t hash = f->get_32();
	if (size != f->get_length() - PART_HEADER_SIZE || size > INT32_MAX) {
		return false;
	}
	r_data = f->get_buffer(size);
	return uint64_t(r_data.size()) == size && hash_murmur3_buffer(r_data.ptr(), r_data.size()) == hash;
}

uint64_t PipelineCacheStore::_write_part(uint64_t p_key, const Vector<uint8_t> &p_data) const {
	Vector<uint8_t> header;
	_put(header, PART_MAGIC, 4);
	_put(header, FORMAT_VERSION, 4);
	_put(header, device_hash, 8);
	_put(header, p_data.size(), 8);
	_put(header, hash_murmur3_buffer(p_data.ptr(), p_data.size()), 4);
	return _replace_file(_part_path(p_key), header, p_data) ? PART_HEADER_SIZE + p_data.size() : 0;
}

void PipelineCacheStore::_read_index() {
	Ref<FileAccess> f = FileAccess::open(directory.path_join(INDEX_FILE), FileAccess::READ);
	if (f.is_null()) {
		return; // Parts that were there anyway stay at 0, the first to go.
	}
	if (f->get_32() != INDEX_MAGIC || f->get_32() != FORMAT_VERSION || f->get_64() != device_hash) {
		// Another driver's: its parts are of no use to this one.
		for (KeyValue<uint64_t, Part *> &E : parts) {
			DirAccess::remove_absolute(_part_path(E.key));
			memdelete(E.value);
		}
		parts.clear();
		return;
	}
	HashSet<uint64_t> known;
	const uint64_t count = f->get_64();
	for (uint64_t i = 0; i < count && !f->eof_reached(); i++) {
		const uint64_t key = f->get_64();
		const uint64_t last_used = f->get_64();
		Part **part = parts.getptr(key);
		if (part) {
			(*part)->last_used = last_used;
			known.insert(key);
			clock = MAX(clock, last_used);
		}
	}
	// A part the index doesn't know was written after it, by another instance or a launch that was killed: as good as new.
	for (KeyValue<uint64_t, Part *> &E : parts) {
		if (!known.has(E.key)) {
			E.value->last_used = clock;
		}
	}
}

void PipelineCacheStore::_write_index() {
	Vector<uint8_t> bytes;
	{
		MutexLock lock(mutex);
		_put(bytes, INDEX_MAGIC, 4);
		_put(bytes, FORMAT_VERSION, 4);
		_put(bytes, device_hash, 8);
		uint64_t count = 0;
		for (const KeyValue<uint64_t, Part *> &E : parts) {
			count += E.value->disk_size > 0;
		}
		_put(bytes, count, 8);
		for (const KeyValue<uint64_t, Part *> &E : parts) {
			if (E.value->disk_size > 0) {
				_put(bytes, E.key, 8);
				_put(bytes, E.value->last_used, 8);
			}
		}
		index_dirty = false;
	}
	index_saved_usec = OS::get_singleton()->get_ticks_usec();
	if (!_replace_file(directory.path_join(INDEX_FILE), bytes, Vector<uint8_t>())) {
		WARN_PRINT_ONCE(vformat("Can't write the pipeline cache's index in %s.", directory));
		MutexLock lock(mutex);
		index_dirty = true;
	}
}

// Deletes the parts unused for the longest until the directory holds at most p_limit bytes. Parts used since open() stay:
// false if they alone are over the limit.
bool PipelineCacheStore::_make_room(uint64_t p_limit, uint64_t p_except) {
	struct Candidate {
		uint64_t last_used = 0;
		uint64_t key = 0;
		bool operator<(const Candidate &p_other) const { return last_used < p_other.last_used; }
	};
	LocalVector<Candidate> candidates;
	LocalVector<uint64_t> removed;
	bool enough = true;
	{
		MutexLock lock(mutex);
		if (total_size <= p_limit) {
			return true;
		}
		for (const KeyValue<uint64_t, Part *> &E : parts) {
			if (E.value->disk_size > 0 && E.value->users == 0 && E.value->last_used <= clock_at_open && E.key != p_except) {
				candidates.push_back({ E.value->last_used, E.key });
			}
		}
		candidates.sort();
		for (const Candidate &candidate : candidates) {
			if (total_size <= p_limit) {
				break;
			}
			Part *part = parts[candidate.key];
			total_size -= part->disk_size;
			part->disk_size = 0;
			statistics.evicted++;
			index_dirty = true;
			removed.push_back(candidate.key);
			if (part->object == 0) {
				memdelete(part);
				parts.erase(candidate.key);
			}
		}
		enough = total_size <= p_limit;
	}
	for (const uint64_t key : removed) {
		DirAccess::remove_absolute(_part_path(key));
	}
	return enough;
}

bool PipelineCacheStore::open(Backend *p_backend, const String &p_directory, const Vector<uint8_t> &p_device, uint64_t p_max_size) {
	ERR_FAIL_COND_V(backend != nullptr, false);
	ERR_FAIL_NULL_V(p_backend, false);
	if (DirAccess::make_dir_recursive_absolute(p_directory) != OK) {
		return false;
	}
	Ref<DirAccess> da = DirAccess::open(p_directory);
	if (da.is_null()) {
		return false;
	}
	directory = p_directory;
	max_size = p_max_size;
	device_hash = hash_murmur3_buffer(p_device.ptr(), p_device.size()) | (uint64_t(hash_murmur3_buffer(p_device.ptr(), p_device.size(), 0x9e3779b9)) << 32);
	statistics = Statistics();
	clock = 0;
	total_size = 0;
	index_dirty = false;
	warned_full = false;

	for (const String &file : da->get_files()) {
		const String name = file.get_basename();
		if (file.ends_with(PART_EXTENSION) && name.length() == 16 && name.is_valid_hex_number(false)) {
			Part *part = memnew(Part);
			part->disk_size = MAX(FileAccess::get_size(p_directory.path_join(file)), 1);
			parts.insert(uint64_t(name.substr(0, 8).hex_to_int()) << 32 | uint64_t(name.substr(8, 8).hex_to_int()), part);
		} else if (file.ends_with(".tmp") && OS::get_singleton()->get_unix_time() - FileAccess::get_modified_time(p_directory.path_join(file)) > 3600) {
			da->remove(file); // Left by a launch that was killed.
		}
	}
	_read_index();
	for (const KeyValue<uint64_t, Part *> &E : parts) {
		total_size += E.value->disk_size;
	}
	clock_at_open = clock;
	backend = p_backend;

	const uint64_t object = backend->part_create(nullptr, 0);
	if (object == 0) {
		close();
		return false;
	}
	empty_size = backend->part_get_size(object);
	backend->part_free(object);

	_make_room(max_size, 0);
	return true;
}

uint64_t PipelineCacheStore::acquire(uint64_t p_key) {
	if (!backend) {
		return 0;
	}
	Part *part = nullptr;
	bool on_disk = false;
	{
		MutexLock lock(mutex);
		Part **found = parts.getptr(p_key);
		if (found) {
			part = *found;
		} else {
			part = memnew(Part);
			parts.insert(p_key, part);
		}
		if (part->last_used <= clock_at_open) {
			statistics.used++;
			statistics.used_from_disk += part->disk_size > 0;
		}
		part->last_used = ++clock;
		index_dirty = true;
		part->users++;
		if (part->object != 0) {
			return part->object;
		}
	}

	MutexLock load_lock(part->load_mutex);
	{
		MutexLock lock(mutex);
		if (part->object != 0) {
			return part->object;
		}
		on_disk = part->disk_size > 0;
	}
	Vector<uint8_t> data;
	if (on_disk && !_read_part(p_key, data)) {
		data.clear(); // Cut off or another driver's. It is written anew once a pipeline is in it.
	}
	uint64_t object = backend->part_create(data.ptr(), data.size());
	if (object == 0 && !data.is_empty()) {
		object = backend->part_create(nullptr, 0);
	}
	const uint64_t object_size = object != 0 ? backend->part_get_size(object) : 0;

	MutexLock lock(mutex);
	part->object = object;
	part->object_size = object_size;
	statistics.in_memory += object != 0;
	return object;
}

void PipelineCacheStore::release(uint64_t p_key) {
	if (!backend) {
		return;
	}
	MutexLock lock(mutex);
	Part **part = parts.getptr(p_key);
	ERR_FAIL_NULL(part);
	ERR_FAIL_COND((*part)->users == 0);
	(*part)->users--;
}

void PipelineCacheStore::save(uint64_t p_min_growth, bool p_closing) {
	if (!backend) {
		return;
	}
	MutexLock save_lock(save_mutex);

	struct Loaded {
		uint64_t key = 0;
		Part *part = nullptr;
		uint64_t object = 0;
		uint64_t last_used = 0;
		uint64_t saved_size = 0;
		uint64_t size = 0;
	};
	LocalVector<Loaded> loaded;
	{
		MutexLock lock(mutex);
		for (KeyValue<uint64_t, Part *> &E : parts) {
			// A part whose pipeline is still being made would keep us waiting. Its turn comes at the next save.
			if (E.value->object != 0 && (E.value->users == 0 || p_closing)) {
				E.value->users++; // Held by this save.
				loaded.push_back({ E.key, E.value, E.value->object, E.value->last_used, E.value->object_size, 0 });
			}
		}
	}

	uint64_t growth = 0;
	for (Loaded &l : loaded) {
		l.size = backend->part_get_size(l.object);
		if (l.size != l.saved_size && l.size > empty_size) {
			growth += l.size > l.saved_size ? l.size - l.saved_size : l.size;
		}
	}
	const bool write = growth > 0 && (p_closing || growth >= p_min_growth);

	bool written = false;
	for (const Loaded &l : loaded) {
		bool keep = false;
		if (l.size != l.saved_size && l.size > empty_size) {
			keep = !write; // Until there is enough to write.
			Vector<uint8_t> data;
			if (write && backend->part_get_data(l.object, data) && !data.is_empty()) {
				uint64_t old_size = 0;
				{
					MutexLock lock(mutex);
					old_size = l.part->disk_size;
				}
				const uint64_t new_size = PART_HEADER_SIZE + data.size();
				const uint64_t limit = max_size + old_size;
				if (limit >= new_size && _make_room(limit - new_size, l.key)) {
					const uint64_t file_size = _write_part(l.key, data);
					MutexLock lock(mutex);
					if (file_size > 0) {
						total_size = total_size - l.part->disk_size + file_size;
						l.part->disk_size = file_size;
						l.part->object_size = data.size();
						written = true;
					}
				} else if (!warned_full) {
					warned_full = true;
					WARN_PRINT(vformat("This launch alone uses more pipelines than rendering/rendering_device/pipeline_cache/max_size_mb (%d) holds; the next launch compiles the rest again.", max_size / (1024 * 1024)));
				}
			}
		}

		uint64_t object_to_free = 0;
		{
			MutexLock lock(mutex);
			l.part->users--;
			// Used meanwhile: a pipeline made since its bytes were read would be lost.
			if (l.part->users == 0 && !keep && l.part->last_used == l.last_used) {
				object_to_free = l.part->object;
				l.part->object = 0;
				statistics.in_memory--;
			}
		}
		if (object_to_free != 0) {
			backend->part_free(object_to_free);
		}
	}

	bool index_changed = false;
	{
		MutexLock lock(mutex);
		index_changed = index_dirty;
	}
	if (index_changed && (written || p_closing || OS::get_singleton()->get_ticks_usec() - index_saved_usec > INDEX_INTERVAL_USEC)) {
		_write_index();
	}
}

void PipelineCacheStore::close() {
	if (!backend) {
		return;
	}
	for (KeyValue<uint64_t, Part *> &E : parts) {
		if (E.value->object != 0) {
			backend->part_free(E.value->object);
		}
		memdelete(E.value);
	}
	parts.clear();
	backend = nullptr;
}

PipelineCacheStore::Statistics PipelineCacheStore::get_statistics() {
	MutexLock lock(mutex);
	Statistics result = statistics;
	for (const KeyValue<uint64_t, Part *> &E : parts) {
		result.parts += E.value->disk_size > 0;
	}
	result.bytes = total_size;
	return result;
}
