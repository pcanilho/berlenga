/**************************************************************************/
/*  test_pipeline_cache_store.cpp                                           */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_pipeline_cache_store)

#include "core/io/dir_access.h"
#include "core/io/file_access.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"
#include "core/templates/safe_refcount.h"
#include "servers/rendering/pipeline_cache_store.h"
#include "tests/test_utils.h"

namespace TestPipelineCacheStore {

// A driver whose cache objects are a header and one block of bytes per pipeline.
class FakeDriver : public PipelineCacheStore::Backend {
public:
	static constexpr uint64_t HEADER = 32;

	Mutex mutex;
	HashMap<uint64_t, Vector<uint8_t>> objects;
	uint64_t next = 1;

	virtual uint64_t part_create(const uint8_t *p_data, uint64_t p_size) override {
		MutexLock lock(mutex);
		Vector<uint8_t> bytes;
		bytes.resize_initialized(MAX(p_size, HEADER));
		if (p_size > 0) {
			memcpy(bytes.ptrw(), p_data, p_size);
		}
		objects.insert(next, bytes);
		return next++;
	}
	virtual uint64_t part_get_size(uint64_t p_part) override {
		MutexLock lock(mutex);
		return objects[p_part].size();
	}
	virtual bool part_get_data(uint64_t p_part, Vector<uint8_t> &r_data) override {
		MutexLock lock(mutex);
		r_data = objects[p_part];
		return true;
	}
	virtual void part_free(uint64_t p_part) override {
		MutexLock lock(mutex);
		CHECK(objects.erase(p_part));
	}

	// Returns whether the pipeline was in the cache.
	bool make_pipeline(uint64_t p_part, uint8_t p_pipeline, uint64_t p_size = 1000) {
		MutexLock lock(mutex);
		Vector<uint8_t> &bytes = objects[p_part];
		if (bytes.slice(HEADER).has(p_pipeline)) {
			return true;
		}
		const int64_t from = bytes.size();
		bytes.resize(from + p_size);
		memset(bytes.ptrw() + from, p_pipeline, p_size);
		return false;
	}
};

struct Launch {
	FakeDriver driver;
	PipelineCacheStore store;

	Launch(const String &p_directory, uint64_t p_max_size, uint8_t p_driver_version = 1) {
		REQUIRE(store.open(&driver, p_directory, Vector<uint8_t>{ 1, 2, 3, p_driver_version }, p_max_size));
	}
	bool use(uint64_t p_shader, uint8_t p_pipeline = 7) {
		const uint64_t part = store.acquire(p_shader);
		const bool hit = driver.make_pipeline(part, p_pipeline);
		store.release(p_shader);
		return hit;
	}
	~Launch() {
		store.save(0, true);
		store.close();
		CHECK(driver.objects.is_empty());
	}
};

static String _empty_directory(const String &p_name) {
	const String directory = TestUtils::get_temp_path("pipeline_cache_store").path_join(p_name);
	Ref<DirAccess> da = DirAccess::open(directory);
	if (da.is_valid()) {
		for (const String &file : da->get_files()) {
			da->remove(file);
		}
	}
	return directory;
}

static constexpr uint64_t PART_SIZE = 28 + 32 + 1000; // A part's file with one pipeline: our header, the driver's, the pipeline.

TEST_CASE("[PipelineCacheStore] The next launch finds what the last one made") {
	const String directory = _empty_directory("next_launch");
	const uint64_t high_key = 0xfedcba9876543210;
	{
		Launch launch(directory, 100000);
		CHECK_FALSE(launch.use(1));
		CHECK(launch.use(1));
		CHECK_FALSE(launch.use(1, 8));
		CHECK_FALSE(launch.use(high_key));
	}
	{
		Launch launch(directory, 100000);
		CHECK(launch.store.get_statistics().parts == 2);
		CHECK(launch.store.get_statistics().bytes == 2 * PART_SIZE + 1000);
		CHECK(launch.use(1));
		CHECK(launch.use(1, 8));
		CHECK(launch.use(high_key));
		CHECK_FALSE(launch.use(2));
		CHECK(launch.store.get_statistics().used == 3);
		CHECK(launch.store.get_statistics().used_from_disk == 2);
	}
}

TEST_CASE("[PipelineCacheStore] A full cache drops the parts unused for the longest") {
	const String directory = _empty_directory("full");
	const uint64_t max_size = 4 * PART_SIZE;
	{
		Launch launch(directory, max_size);
		for (uint64_t shader = 1; shader <= 4; shader++) {
			launch.use(shader);
		}
	}
	{
		Launch launch(directory, max_size);
		CHECK(launch.use(1)); // Now 2 is the oldest, then 3.
	}
	{
		Launch launch(directory, max_size);
		CHECK_FALSE(launch.use(5));
		CHECK_FALSE(launch.use(6));
		launch.store.save(0, false);
		CHECK(launch.store.get_statistics().evicted == 2);
		CHECK(launch.store.get_statistics().bytes == max_size);
	}
	{
		Launch launch(directory, max_size);
		CHECK(launch.use(1));
		CHECK(launch.use(4));
		CHECK(launch.use(5));
		CHECK(launch.use(6));
		CHECK_FALSE(launch.use(2));
		CHECK_FALSE(launch.use(3));
		// Nothing but this launch's parts to drop: they stay, and 2 and 3 are not saved.
		ERR_PRINT_OFF;
		launch.store.save(0, false);
		ERR_PRINT_ON;
		CHECK(launch.store.get_statistics().evicted == 0);
		CHECK(launch.store.get_statistics().bytes == max_size);
	}
	{
		// A lower limit takes effect at the start.
		Launch launch(directory, 2 * PART_SIZE);
		CHECK(launch.store.get_statistics().parts == 2);
		CHECK(launch.use(5));
		CHECK(launch.use(6));
		CHECK_FALSE(launch.use(1));
		ERR_PRINT_OFF;
		launch.store.save(0, false);
		ERR_PRINT_ON;
	}
}

TEST_CASE("[PipelineCacheStore] Another driver version starts afresh") {
	const String directory = _empty_directory("driver");
	{
		Launch launch(directory, 100000);
		launch.use(1);
	}
	{
		Launch launch(directory, 100000, 2);
		CHECK(launch.store.get_statistics().parts == 0);
		CHECK_FALSE(launch.use(1));
	}
	{
		Launch launch(directory, 100000, 2);
		CHECK(launch.use(1));
	}
}

TEST_CASE("[PipelineCacheStore] Damaged and missing files only cost their own part") {
	const String directory = _empty_directory("damaged");
	{
		Launch launch(directory, 100000);
		for (uint64_t shader = 1; shader <= 4; shader++) {
			launch.use(shader);
		}
	}
	const String cut_off = directory.path_join("0000000000000001.part");
	Vector<uint8_t> bytes = FileAccess::get_file_as_bytes(cut_off);
	REQUIRE(bytes.size() == int64_t(PART_SIZE));
	bytes.resize(500);
	FileAccess::open(cut_off, FileAccess::WRITE)->store_buffer(bytes);
	const String changed = directory.path_join("0000000000000002.part");
	bytes = FileAccess::get_file_as_bytes(changed);
	bytes.write[600] ^= 1;
	FileAccess::open(changed, FileAccess::WRITE)->store_buffer(bytes);
	{
		Launch launch(directory, 100000);
		DirAccess::remove_absolute(directory.path_join("0000000000000003.part")); // By another instance, meanwhile.
		CHECK_FALSE(launch.use(1));
		CHECK_FALSE(launch.use(2));
		CHECK_FALSE(launch.use(3));
		CHECK(launch.use(4));
	}
	DirAccess::remove_absolute(directory.path_join("index"));
	{
		Launch launch(directory, 100000);
		for (uint64_t shader = 1; shader <= 4; shader++) {
			CHECK(launch.use(shader));
		}
	}
}

TEST_CASE("[PipelineCacheStore] Two instances on one directory") {
	const String directory = _empty_directory("two_instances");
	{
		Launch launch(directory, 100000);
		launch.use(1);
		launch.use(2);
	}
	{
		Launch first(directory, 100000);
		first.use(3);
		{
			Launch second(directory, 100000);
			CHECK_FALSE(second.use(4));
		}
		// The index written last, by the first instance, doesn't know 4.
	}
	// 4 counts as used lately all the same: 1 and 2 go before it.
	Launch launch(directory, 2 * PART_SIZE);
	CHECK(launch.use(3));
	CHECK(launch.use(4));
}

TEST_CASE("[PipelineCacheStore] Saves wait for enough growth, and objects leave memory once saved") {
	const String directory = _empty_directory("growth");
	Launch launch(directory, 100000);
	launch.use(1);
	launch.store.save(1500, false);
	CHECK(launch.store.get_statistics().parts == 0);
	CHECK(launch.store.get_statistics().in_memory == 1);

	launch.use(2);
	const uint64_t busy = launch.store.acquire(3); // Its pipeline is still being made.
	launch.driver.make_pipeline(busy, 7);
	launch.store.save(1500, false);
	CHECK(launch.store.get_statistics().parts == 2);
	CHECK(launch.store.get_statistics().in_memory == 1);
	launch.store.release(3);

	// A part that comes back from its file, and isn't written again.
	CHECK(launch.use(1));
	launch.store.save(1500, false);
	CHECK(launch.store.get_statistics().parts == 2);
	CHECK(launch.store.get_statistics().in_memory == 1);
	launch.store.save(0, false);
	CHECK(launch.store.get_statistics().parts == 3);
	CHECK(launch.store.get_statistics().in_memory == 0);
}

struct ThreadedUse {
	Launch *launch = nullptr;
	SafeNumeric<uint32_t> missed;

	void run(uint32_t p_index, uint32_t p_unused) {
		for (uint32_t i = 0; i < 200; i++) {
			const uint64_t shader = 1 + (p_index * 7 + i) % 24;
			if (!launch->use(shader, uint8_t(1 + i % 5))) {
				missed.increment();
			}
			if (i % 40 == p_index) {
				launch->store.save(p_index * 500, false);
			}
		}
	}
};

TEST_CASE("[PipelineCacheStore] Used and saved from several threads") {
	const String directory = _empty_directory("threads");
	for (int i = 0; i < 2; i++) {
		Launch launch(directory, 10000000);
		ThreadedUse use;
		use.launch = &launch;
		const WorkerThreadPool::GroupID group = WorkerThreadPool::get_singleton()->add_template_group_task(&use, &ThreadedUse::run, 0u, 8, 8, true);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group);
		CHECK(use.missed.get() == (i == 0 ? 24 * 5 : 0)); // Each pipeline is made once, whatever is saved meanwhile.
	}
	Launch launch(directory, 10000000);
	CHECK(launch.store.get_statistics().parts == 24);
	CHECK(launch.store.get_statistics().bytes == 24 * (PART_SIZE + 4 * 1000));
}

} // namespace TestPipelineCacheStore
