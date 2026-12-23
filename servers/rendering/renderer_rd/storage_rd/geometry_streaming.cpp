/**************************************************************************/
/*  geometry_streaming.cpp                                                */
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

#include "geometry_streaming.h"

#include "core/config/project_settings.h"
#include "core/io/dir_access.h"
#include "core/os/os.h"

const uint8_t *GeometryStreaming::_page_source(void *p_self, uint32_t p_surface, uint32_t p_page, uint32_t &r_size) {
	GeometryStreaming *self = static_cast<GeometryStreaming *>(p_self);
	const Surface *s = self->_surface(p_surface);
	if (s == nullptr) {
		return nullptr;
	}
	ERR_FAIL_UNSIGNED_INDEX_V(p_page, s->pages.pages.size(), nullptr);
	if (!s->file_path.is_empty()) {
		r_size = 0;
		return nullptr; // Read from disk: deferred.
	}
	r_size = s->pages.pages[p_page].size();
	return s->pages.pages[p_page].ptr();
}

// Whether the host decodes quantized positions for CLAS builds: it writes the records itself, or checks the GPU's.
static bool _host_reads_positions() {
	static const bool reads = !bool(GLOBAL_GET("rendering/streaming/gpu_page_clas_records")) || OS::get_singleton()->has_environment("BERLENGA_PAGE_CLAS_RECORDS_VERIFY");
	return reads;
}

// A page's header, group table and cluster table: what the host needs of a page once its bytes are on the device. A
// quantized page's position blocks too where the host decodes them (GeometryPageBuilder::read_quantized_positions()).
static Vector<uint8_t> _page_directory(const uint8_t *p_page, uint32_t p_size) {
	using B = GeometryPageBuilder;
	if (p_page == nullptr || p_size < sizeof(B::PageHeader)) {
		return Vector<uint8_t>();
	}
	B::PageHeader header;
	memcpy(&header, p_page, sizeof(header));
	uint64_t end = uint64_t(header.clusters_offset) + uint64_t(header.cluster_count) * sizeof(B::PageCluster);
	if (header.quantized == 1 && _host_reads_positions()) {
		for (uint32_t s = 0; s < MIN(header.stream_count, uint32_t(B::MAX_STREAMS)); s++) {
			if (header.stream_strides[s] == 0) {
				// The stream runs to the next one, or to the indices.
				end = MAX(end, uint64_t(s + 1 < header.stream_count ? header.stream_offsets[s + 1] : header.indices_offset));
				break;
			}
		}
	}
	if (header.magic != B::MAGIC || end > p_size || uint64_t(header.groups_offset) + uint64_t(header.group_count) * sizeof(B::PageGroup) > p_size) {
		return Vector<uint8_t>();
	}
	Vector<uint8_t> directory;
	directory.resize(end);
	memcpy(directory.ptrw(), p_page, end);
	return directory;
}

bool GeometryStreaming::initialize(RenderingDevice *p_rd, uint64_t p_pool_bytes) {
	rd = p_rd;
	return pool.initialize(p_rd, &GeometryStreaming::_page_source, this, p_pool_bytes);
}

void GeometryStreaming::finalize() {
	for (uint32_t i = 0; i < surfaces.size(); i++) {
		if (surfaces[i].used) {
			remove_surface(i);
		}
	}
	if (words_buffer.is_valid()) {
		rd->free_rid(words_buffer);
		words_buffer = RID();
	}
	words_capacity = words_end = words_holes = 0;
	pool.finalize();
	DEV_ASSERT(pending_reads.is_empty());
}

uint64_t GeometryStreaming::_resident_word(const Surface &p_surface, uint32_t p_group) const {
	const uint32_t page = p_surface.pages.group_page[p_group];
	const uint64_t local = p_surface.group_in_page[p_group];
	if (p_surface.pages.group_is_root[p_group]) {
		// Root bases are 16-byte aligned only: the local index sits above bit 40 (a root buffer is far below 1 TB).
		const uint64_t base = p_surface.root_address != 0 ? p_surface.root_address + p_surface.root_page_offsets[page] : p_surface.root_page_offsets[page];
		return WORD_ROOT | (local << 48) | (base & ((uint64_t(1) << 48) - 1));
	}
	const uint32_t slot = pool.get_residency().get_slot(p_surface.residency, page);
	const uint64_t address = pool.get_slot_address(slot);
	return (address != 0 ? address : pool.get_slot_offset(slot)) | local;
}

uint32_t GeometryStreaming::add_surface(GeometryPageBuilder::Output &&p_pages) {
	return _add(std::move(p_pages), String(), LocalVector<GeometryPageFile::PageEntry>());
}

uint32_t GeometryStreaming::add_surface_from_file(const String &p_path) {
	GeometryPageBuilder::Output pages;
	LocalVector<GeometryPageFile::PageEntry> entries;
	if (GeometryPageFile::load_tables(p_path, pages, entries) != OK) {
		return INVALID;
	}
	return _add(std::move(pages), p_path, std::move(entries));
}

uint32_t GeometryStreaming::_add(GeometryPageBuilder::Output &&p_pages, const String &p_file_path, LocalVector<GeometryPageFile::PageEntry> &&p_entries) {
	ERR_FAIL_COND_V(!pool.is_initialized(), INVALID);
	uint32_t id;
	if (!free_surfaces.is_empty()) {
		id = free_surfaces[free_surfaces.size() - 1];
		free_surfaces.resize(free_surfaces.size() - 1);
	} else {
		id = surfaces.size();
		surfaces.push_back(Surface());
	}
	Surface &s = surfaces[id];
	s = Surface();
	s.used = true;
	s.pages = std::move(p_pages);
	s.file_path = p_file_path;
	s.entries = std::move(p_entries);
	s.live.resize_initialized(s.pages.pages.size());

	// The residency hands out its own surface ids: keep both directions.
	s.residency = pool.get_residency().add_surface(s.pages.pages.size(), s.pages.page_parent_offsets.ptr(), s.pages.page_parents.ptr());
	if (residency_owner.size() <= s.residency) {
		residency_owner.resize(s.residency + 1);
	}
	residency_owner[s.residency] = id;

	const uint32_t group_count = s.pages.group_page.size();
	s.group_in_page.resize(group_count);
	s.page_groups.resize(s.pages.pages.size());
	// The builder packs groups into pages in increasing group order, so a group's index in its page is its rank among
	// the groups of that page; no page needs to be in memory to know it (stage B keeps streamed pages on disk).
	LocalVector<uint32_t> root_fill;
	root_fill.resize_initialized(s.pages.root_pages.size());
	LocalVector<uint32_t> page_fill;
	page_fill.resize_initialized(s.pages.pages.size());
	for (uint32_t g = 0; g < group_count; g++) {
		const uint32_t page = s.pages.group_page[g];
		if (s.pages.group_is_root[g]) {
			ERR_FAIL_UNSIGNED_INDEX_V(page, root_fill.size(), INVALID);
			s.group_in_page[g] = root_fill[page]++;
		} else {
			ERR_FAIL_UNSIGNED_INDEX_V(page, page_fill.size(), INVALID);
			s.group_in_page[g] = page_fill[page]++;
			s.page_groups[page].push_back(g);
		}
	}
	uint32_t root_size = 0;
	for (uint32_t p = 0; p < s.pages.root_pages.size(); p++) {
		s.root_page_offsets.push_back(root_size);
		root_size += (s.pages.root_pages[p].size() + 15) & ~15;
	}

	if (root_size > 0) {
		Vector<uint8_t> root_bytes;
		root_bytes.resize(root_size);
		memset(root_bytes.ptrw(), 0, root_size);
		for (uint32_t p = 0; p < s.pages.root_pages.size(); p++) {
			memcpy(root_bytes.ptrw() + s.root_page_offsets[p], s.pages.root_pages[p].ptr(), s.pages.root_pages[p].size());
		}
		BitField<RenderingDevice::BufferCreationBits> bits = 0;
		if (rd->has_feature(RenderingDevice::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
			bits.set_flag(RenderingDevice::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			bits.set_flag(RenderingDevice::BUFFER_CREATION_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT);
		}
		s.root_buffer = rd->storage_buffer_create(root_size, root_bytes.span(), 0, bits);
		rd->set_resource_name(s.root_buffer, "Geometry root"); // RD memory categories: geometry_root.
		s.root_address = bits.has_flag(RenderingDevice::BUFFER_CREATION_DEVICE_ADDRESS_BIT) ? rd->buffer_get_device_address(s.root_buffer) : 0;
		for (uint32_t p = 0; p < s.pages.root_pages.size(); p++) {
			s.root_directories.push_back(_page_directory(s.pages.root_pages[p].ptr(), s.pages.root_pages[p].size()));
		}
		s.pages.root_pages.clear(); // On the device now; only their tables stay on the host.
	}

	s.directories.resize(s.pages.pages.size());
	for (uint32_t p = 0; p < s.pages.pages.size() && s.file_path.is_empty(); p++) {
		s.directories[p] = _page_directory(s.pages.pages[p].ptr(), s.pages.pages[p].size());
	}
	s.words.resize(group_count);
	s.demand.resize(group_count);
	s.demand_frame.resize(group_count);
	for (uint32_t g = 0; g < group_count; g++) {
		s.demand[g] = float(Math::INF);
		s.demand_frame[g] = 0;
	}
	for (uint32_t g = 0; g < group_count; g++) {
		s.words[g] = s.pages.group_is_root[g] ? _resident_word(s, g) : WORD_MISSING;
	}
	s.words_dirty = true;
	if (group_count > 0) {
		if (words_end + group_count <= words_capacity) {
			s.words_offset = words_end;
			words_end += group_count;
		} else {
			words_layout_dirty = true; // process() packs and grows the buffer.
		}
	}
	return id;
}

void GeometryStreaming::remove_surface(uint32_t p_surface) {
	Surface *s = _surface(p_surface);
	ERR_FAIL_NULL(s);
	for (uint32_t i = 0; i < pending_reads.size();) {
		PendingRead *read = pending_reads[i];
		if (read->surface != p_surface) {
			i++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(read->task);
		memdelete(read);
		pending_reads.remove_at_unordered(i);
	}
	if (pool.is_initialized() && s->residency != INVALID) {
		pool.get_residency().remove_surface(s->residency);
	}
	if (s->root_buffer.is_valid()) {
		rd->free_rid(s->root_buffer);
	}
	if (s->words_offset != INVALID) {
		words_holes += s->words.size();
		if (words_holes > words_end / 2) {
			words_layout_dirty = true;
		}
	}
	*s = Surface();
	free_surfaces.push_back(p_surface);
}

void GeometryStreaming::begin_frame(uint64_t p_frame) {
	frame = p_frame;
	pool.get_residency().begin_frame(p_frame);
}

void GeometryStreaming::request_group(uint32_t p_surface, uint32_t p_group, float p_priority) {
	Surface *s = _surface(p_surface);
	ERR_FAIL_NULL(s);
	ERR_FAIL_UNSIGNED_INDEX(p_group, s->words.size());
	uint64_t &word = s->words[p_group];
	if ((word & WORD_MISSING) == 0) {
		touch_group(p_surface, p_group);
		return;
	}
	// One request per group a frame (merged by priority inside the residency).
	pool.get_residency().request(s->residency, s->pages.group_page[p_group], p_priority);
	word = WORD_MISSING | (frame & ~(WORD_MISSING | WORD_ROOT));
}

void GeometryStreaming::touch_group(uint32_t p_surface, uint32_t p_group) {
	Surface *s = _surface(p_surface);
	ERR_FAIL_NULL(s);
	ERR_FAIL_UNSIGNED_INDEX(p_group, s->words.size());
	if (!s->pages.group_is_root[p_group]) {
		pool.get_residency().touch(s->residency, s->pages.group_page[p_group]);
	}
}

void GeometryStreaming::hit_group(uint32_t p_surface, uint32_t p_group, float p_width) {
	Surface *s = _surface(p_surface);
	ERR_FAIL_NULL(s);
	ERR_FAIL_UNSIGNED_INDEX(p_group, s->words.size());
	touch_group(p_surface, p_group);
	if (!(p_width > 0.0f) || !(p_width < float(Math::INF))) {
		return;
	}
	// nvpro's smoothed width: a hit pulls the demand finer at once, it relaxes back slowly, so a frame without the
	// finest hits (DLSS jitter, brief occlusion) does not flip the cut.
	s->demand[p_group] = MIN(get_group_demand(p_surface, p_group), p_width);
	s->demand_frame[p_group] = frame;
}

float GeometryStreaming::get_group_demand(uint32_t p_surface, uint32_t p_group) const {
	const Surface *s = _surface(p_surface);
	if (s == nullptr || p_group >= s->demand.size()) {
		return float(Math::INF);
	}
	const uint64_t age = frame - s->demand_frame[p_group];
	if (s->demand_frame[p_group] == 0 || age > DEMAND_FRAMES || !(s->demand[p_group] < float(Math::INF))) {
		return float(Math::INF);
	}
	return s->demand[p_group] * Math::pow(2.0f, float(age) / float(DEMAND_RELAX_FRAMES));
}

void GeometryStreaming::_read_task(void *p_read) {
	PendingRead *read = static_cast<PendingRead *>(p_read);
	read->error = GeometryPageFile::read_page(read->path, read->entry, read->bytes);
}

void GeometryStreaming::_start_read(PendingRead *p_read) {
	// Low priority, as WorldPartition3D loads its cells: reads never hold up frame work on the pool's threads.
	p_read->task = WorkerThreadPool::get_singleton()->add_native_task(&GeometryStreaming::_read_task, p_read, false, "Geometry page read");
}

void GeometryStreaming::_settle_live(Surface &r_surface) {
	// Uploaded pages turn live once every page they depend on is live; parents come first in page order, so one pass
	// in page order settles chains that landed together.
	if (r_surface.awaiting_live.is_empty()) {
		return;
	}
	r_surface.awaiting_live.sort();
	for (uint32_t i = 0; i < r_surface.awaiting_live.size();) {
		const uint32_t page = r_surface.awaiting_live[i];
		bool parents_live = true;
		for (uint32_t j = r_surface.pages.page_parent_offsets[page]; j < r_surface.pages.page_parent_offsets[page + 1] && parents_live; j++) {
			parents_live = r_surface.live[r_surface.pages.page_parents[j]] != 0;
		}
		if (!parents_live) {
			i++;
			continue;
		}
		r_surface.live[page] = 1;
		for (uint32_t g : r_surface.page_groups[page]) {
			r_surface.words[g] = _resident_word(r_surface, g);
		}
		r_surface.words_dirty = true;
		r_surface.awaiting_live.remove_at(i);
	}
}

GeometryPagePool::Frame GeometryStreaming::process() {
	// Pages being read hold their slots: keep them from looking unused.
	for (const PendingRead *read : pending_reads) {
		const Surface *s = _surface(read->surface);
		if (s != nullptr) {
			pool.get_residency().touch(s->residency, read->page);
		}
	}

	GeometryPagePool::Frame result = pool.process();
	auto streaming_surface = [&](uint32_t p_residency) -> Surface * {
		return p_residency < residency_owner.size() ? _surface(residency_owner[p_residency]) : nullptr;
	};
	for (const GeometryPageResidency::Eviction &e : result.plan.evictions) {
		Surface *s = streaming_surface(e.surface);
		ERR_CONTINUE(s == nullptr);
		for (uint32_t g : s->page_groups[e.page]) {
			s->words[g] = WORD_MISSING;
		}
		s->live[e.page] = 0;
		s->awaiting_live.erase(e.page);
		s->words_dirty = true;
	}
	for (const GeometryPageResidency::Load &l : result.plan.loads) {
		Surface *s = streaming_surface(l.surface);
		ERR_CONTINUE(s == nullptr);
		bool deferred = false;
		for (const GeometryPageResidency::Load &d : result.deferred) {
			deferred = deferred || (d.surface == l.surface && d.page == l.page);
		}
		if (!deferred) {
			s->awaiting_live.push_back(l.page); // Uploaded by the pool already.
		}
	}
	for (const GeometryPageResidency::Load &d : result.deferred) {
		const uint32_t id = d.surface < residency_owner.size() ? residency_owner[d.surface] : INVALID;
		Surface *s = _surface(id);
		ERR_CONTINUE(s == nullptr || d.page >= s->entries.size());
		PendingRead *read = memnew(PendingRead);
		read->surface = id;
		read->page = d.page;
		read->slot = d.slot;
		read->path = s->file_path;
		read->entry = s->entries[d.page];
		pending_reads.push_back(read);
		_start_read(read);
	}

	// Reads that landed: upload into their slots.
	for (uint32_t i = 0; i < pending_reads.size();) {
		PendingRead *read = pending_reads[i];
		if (!WorkerThreadPool::get_singleton()->is_task_completed(read->task)) {
			i++;
			continue;
		}
		WorkerThreadPool::get_singleton()->wait_for_task_completion(read->task);
		Surface *s = _surface(read->surface);
		if (s != nullptr && read->error == OK && !read->bytes.is_empty()) {
			pool.upload(read->slot, read->bytes.ptr(), read->bytes.size());
			result.uploaded_bytes += read->bytes.size();
			if (read->page < s->directories.size() && s->directories[read->page].is_empty()) {
				s->directories[read->page] = _page_directory(read->bytes.ptr(), read->bytes.size());
			}
			s->awaiting_live.push_back(read->page);
		} else if (s != nullptr) {
			ERR_PRINT(vformat("Geometry page %d of '%s' could not be read (%s); retrying.", read->page, read->path, error_names[read->error]));
			read->bytes.clear();
			_start_read(read);
			i++;
			continue;
		}
		memdelete(read);
		pending_reads.remove_at_unordered(i);
	}

	for (Surface &s : surfaces) {
		if (s.used) {
			_settle_live(s);
		}
	}
	if (words_layout_dirty) {
		_layout_words();
	}
	for (Surface &s : surfaces) {
		if (!s.used) {
			continue;
		}
		if (s.words_dirty && s.words_offset != INVALID && !s.words.is_empty()) {
			rd->buffer_update(words_buffer, s.words_offset * sizeof(uint64_t), s.words.size() * sizeof(uint64_t), s.words.ptr());
		}
		s.words_dirty = false;
	}
	return result;
}

void GeometryStreaming::_layout_words() {
	words_layout_dirty = false;
	words_serial++;
	uint32_t needed = 0;
	for (const Surface &s : surfaces) {
		needed += s.used ? s.words.size() : 0;
	}
	// Room to grow by half again before the next relayout.
	const uint32_t capacity = MAX(needed + needed / 2, 1024u);
	LocalVector<uint64_t> all;
	all.resize(capacity);
	memset(all.ptr(), 0xFF, capacity * sizeof(uint64_t)); // WORD_MISSING past the surfaces.
	uint32_t end = 0;
	for (Surface &s : surfaces) {
		if (!s.used || s.words.is_empty()) {
			continue;
		}
		s.words_offset = end;
		memcpy(all.ptr() + end, s.words.ptr(), s.words.size() * sizeof(uint64_t));
		end += s.words.size();
		s.words_dirty = false;
	}
	if (words_buffer.is_valid()) {
		rd->free_rid(words_buffer); // RenderingDevice frees it once frames in flight are done with it.
	}
	words_buffer = rd->storage_buffer_create(capacity * sizeof(uint64_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(all.ptr()), capacity * sizeof(uint64_t)));
	rd->set_resource_name(words_buffer, "Geometry pool residency");
	words_capacity = capacity;
	words_end = end;
	words_holes = 0;
}

uint64_t GeometryStreaming::get_group_word(uint32_t p_surface, uint32_t p_group) const {
	const Surface *s = _surface(p_surface);
	ERR_FAIL_NULL_V(s, WORD_MISSING);
	ERR_FAIL_UNSIGNED_INDEX_V(p_group, s->words.size(), WORD_MISSING);
	return s->words[p_group];
}

GeometryStreaming::GroupLocation GeometryStreaming::get_group_location(uint32_t p_surface, uint32_t p_group) const {
	GroupLocation location;
	const Surface *s = _surface(p_surface);
	ERR_FAIL_NULL_V(s, location);
	ERR_FAIL_UNSIGNED_INDEX_V(p_group, s->words.size(), location);
	location.root = s->pages.group_is_root[p_group];
	location.page_group = s->group_in_page[p_group];
	if (location.root) {
		location.resident = true;
		location.slot_or_root_page = s->pages.group_page[p_group];
	} else {
		location.slot_or_root_page = pool.get_residency().get_slot(s->residency, s->pages.group_page[p_group]);
		location.resident = location.slot_or_root_page != INVALID && s->live[s->pages.group_page[p_group]];
	}
	return location;
}

bool GeometryStreaming::get_group_clusters(uint32_t p_surface, uint32_t p_group, GroupClusters &r_clusters) const {
	using B = GeometryPageBuilder;
	r_clusters = GroupClusters();
	const Surface *s = _surface(p_surface);
	if (s == nullptr || p_group >= s->words.size() || (s->words[p_group] & WORD_MISSING) != 0) {
		return false;
	}
	const GroupLocation location = get_group_location(p_surface, p_group);
	if (!location.resident || location.slot_or_root_page == INVALID) {
		return false;
	}
	const Vector<uint8_t> *directory = nullptr;
	if (location.root) {
		if (s->root_address == 0 || location.slot_or_root_page >= s->root_directories.size()) {
			return false;
		}
		directory = &s->root_directories[location.slot_or_root_page];
		r_clusters.page_address = s->root_address + s->root_page_offsets[location.slot_or_root_page];
	} else {
		const uint32_t page = s->pages.group_page[p_group];
		if (pool.get_address() == 0 || page >= s->directories.size()) {
			return false;
		}
		directory = &s->directories[page];
		r_clusters.page_address = pool.get_address() + pool.get_slot_offset(location.slot_or_root_page);
	}
	if (directory->size() < int64_t(sizeof(B::PageHeader))) {
		return false;
	}
	r_clusters.header = reinterpret_cast<const B::PageHeader *>(directory->ptr());
	if (location.page_group >= r_clusters.header->group_count) {
		return false;
	}
	const B::PageGroup *groups = reinterpret_cast<const B::PageGroup *>(directory->ptr() + r_clusters.header->groups_offset);
	const B::PageGroup &group = groups[location.page_group];
	if (uint64_t(group.first_cluster) + group.cluster_count > r_clusters.header->cluster_count) {
		return false;
	}
	r_clusters.clusters = reinterpret_cast<const B::PageCluster *>(directory->ptr() + r_clusters.header->clusters_offset) + group.first_cluster;
	r_clusters.cluster_count = group.cluster_count;
	return true;
}

RID GeometryStreaming::get_root_buffer(uint32_t p_surface) const {
	const Surface *s = _surface(p_surface);
	return s != nullptr ? s->root_buffer : RID();
}

uint32_t GeometryStreaming::get_words_offset(uint32_t p_surface) const {
	const Surface *s = _surface(p_surface);
	return s != nullptr ? s->words_offset : INVALID;
}

uint64_t GeometryStreaming::get_root_address(uint32_t p_surface) const {
	const Surface *s = _surface(p_surface);
	return s != nullptr ? s->root_address : 0;
}

// BERLENGA_GEOMETRY_STREAMING_SELFTEST=1 (cloud/lavapipe check, no scene needed): streams a synthetic hierarchy through
// a real pool on this device, reads every resident page back and compares it with the builder's bytes, checks the
// residency words, then evicts everything by streaming a second surface through a pool held to a few slots.
void GeometryStreaming::self_test(RenderingDevice *p_rd) {
	const uint32_t quads = 1u << 15;
	const uint32_t clusters_per_group = 8;
	LocalVector<float> positions;
	LocalVector<uint32_t> attributes;
	LocalVector<uint32_t> indices;
	for (uint32_t i = 0; i <= quads; i++) {
		for (uint32_t j = 0; j < 2; j++) {
			positions.push_back(float(i));
			positions.push_back(float(j));
			positions.push_back(0.25f * float(i % 7));
			attributes.push_back(0x5A000000u ^ (i * 2 + j));
		}
	}
	for (uint32_t q = 0; q < quads; q++) {
		const uint32_t a = q * 2, b = q * 2 + 1, c = q * 2 + 2, d = q * 2 + 3;
		const uint32_t tris[6] = { a, c, b, b, c, d };
		for (uint32_t t : tris) {
			indices.push_back(t);
		}
	}
	auto make_input = [&]() {
		GeometryPageBuilder::Input input;
		input.vertex_count = positions.size() / 3;
		input.streams.push_back({ reinterpret_cast<const uint8_t *>(positions.ptr()), 12 });
		input.streams.push_back({ reinterpret_cast<const uint8_t *>(attributes.ptr()), 4 });
		input.indices = indices.ptr();
		for (uint32_t q = 0; q < quads; q++) {
			input.cluster_first_index.push_back(q * 6);
			input.cluster_index_count.push_back(6);
		}
		input.group_parent_offsets.push_back(0);
		for (uint32_t g = 0; g < quads / clusters_per_group; g++) {
			input.group_first_cluster.push_back(g * clusters_per_group);
			input.group_cluster_count.push_back(clusters_per_group);
			if (g > 0) {
				input.group_parents.push_back((g - 1) / 2);
			}
			input.group_parent_offsets.push_back(input.group_parents.size());
		}
		return input;
	};

	const GeometryPageBuilder::Input input = make_input();
	GeometryPageBuilder::Output built;
	if (GeometryPageBuilder::build(input, built) != OK) {
		print_line("GEOMETRY_STREAMING_SELFTEST FAIL: build");
		return;
	}
	// Room for one surface and half of another, so the second one must evict the first.
	GeometryStreaming streaming;
	if (!streaming.initialize(p_rd, uint64_t(built.pages.size() * 3 / 2) * GeometryPagePool::PAGE_BYTES)) {
		print_line("GEOMETRY_STREAMING_SELFTEST FAIL: no pool");
		return;
	}
	LocalVector<Vector<uint8_t>> expected_pages; // Copy: the surface takes the output.
	for (const Vector<uint8_t> &page : built.pages) {
		expected_pages.push_back(page);
	}
	const uint32_t group_count = built.group_page.size();
	const uint32_t surface = streaming.add_surface(std::move(built));

	uint64_t frame = 1;
	uint64_t loads = 0;
	for (; frame < 400; frame++) {
		streaming.begin_frame(frame);
		for (uint32_t g = 0; g < group_count; g++) {
			streaming.request_group(surface, g, 1.0f + float(g % 13));
		}
		const GeometryPagePool::Frame f = streaming.process();
		loads += f.plan.loads.size();
		if (f.plan.loads.is_empty() && f.plan.waiting == 0) {
			break;
		}
	}
	uint32_t mismatches = 0;
	uint32_t resident_pages = 0;
	const Vector<uint8_t> pool_bytes = p_rd->buffer_get_data(streaming.pool.get_buffer());
	for (uint32_t p = 0; p < expected_pages.size(); p++) {
		const uint32_t slot = streaming.pool.get_residency().get_slot(streaming.surfaces[surface].residency, p);
		if (slot == INVALID) {
			mismatches++;
			continue;
		}
		resident_pages++;
		const uint64_t offset = streaming.pool.get_slot_offset(slot);
		if (memcmp(pool_bytes.ptr() + offset, expected_pages[p].ptr(), expected_pages[p].size()) != 0) {
			mismatches++;
		}
	}
	uint32_t bad_words = 0;
	for (uint32_t g = 0; g < group_count; g++) {
		const GroupLocation location = streaming.get_group_location(surface, g);
		const uint64_t word = streaming.get_group_word(surface, g);
		if (!location.resident || (word & WORD_MISSING) || bool(word & WORD_ROOT) != location.root) {
			bad_words++;
		}
	}
	const uint32_t words_offset = streaming.get_words_offset(surface);
	const Vector<uint8_t> words_bytes = words_offset != INVALID ? p_rd->buffer_get_data(streaming.get_words_buffer(), words_offset * sizeof(uint64_t), group_count * sizeof(uint64_t)) : Vector<uint8_t>();
	if (words_bytes.size() != int64_t(group_count * sizeof(uint64_t)) || memcmp(words_bytes.ptr(), streaming.surfaces[surface].words.ptr(), words_bytes.size()) != 0) {
		bad_words++;
	}

	// Eviction under pressure: a second copy requested while the first stays in use can only come in where the first
	// lets go; with the first untouched for min_age frames it is evicted fine to coarse and the second takes its slots.
	GeometryPageBuilder::Output built_b;
	GeometryPageBuilder::build(input, built_b);
	const uint32_t surface_b = streaming.add_surface(std::move(built_b));
	const uint32_t slots = streaming.pool.get_residency().get_settings().slot_count;
	uint64_t evictions = 0;
	const uint64_t frame_b = frame + 1;
	for (frame = frame_b; frame < frame_b + 2000; frame++) {
		streaming.begin_frame(frame);
		for (uint32_t g = 0; g < group_count; g++) {
			streaming.request_group(surface_b, g, 1.0f);
		}
		const GeometryPagePool::Frame f = streaming.process();
		evictions += f.plan.evictions.size();
		if (f.plan.loads.is_empty() && f.plan.waiting == 0) {
			break;
		}
	}
	bool b_resident = true;
	for (uint32_t g = 0; g < group_count; g++) {
		b_resident = b_resident && streaming.is_group_resident(surface_b, g);
	}
	const bool pressure = expected_pages.size() * 2 > slots;
	const uint32_t root_pages = streaming.surfaces[surface].root_page_offsets.size();

	// Stage B: the same hierarchy from a page file, read on worker threads. Every frame, no group may be resident
	// while a page it depends on is not.
	streaming.remove_surface(surface);
	streaming.remove_surface(surface_b);
	GeometryPageBuilder::Output built_c;
	GeometryPageBuilder::build(input, built_c);
	const String file_path = OS::get_singleton()->get_cache_path().path_join("berlenga_geometry_selftest.begp");
	bool file_ok = GeometryPageFile::save(file_path, built_c) == OK;
	const uint32_t surface_c = file_ok ? streaming.add_surface_from_file(file_path) : INVALID;
	file_ok = file_ok && surface_c != INVALID;
	uint32_t order_violations = 0;
	uint32_t file_frames = 0;
	bool file_settled = false;
	for (uint32_t n = 0; file_ok && n < 4000; n++) {
		streaming.begin_frame(++frame);
		for (uint32_t g = 0; g < group_count; g++) {
			streaming.request_group(surface_c, g, 1.0f);
		}
		const GeometryPagePool::Frame f = streaming.process();
		const Surface &sc = streaming.surfaces[surface_c];
		for (uint32_t g = 0; g < group_count; g++) {
			if (sc.pages.group_is_root[g] || (sc.words[g] & WORD_MISSING)) {
				continue;
			}
			const uint32_t page = sc.pages.group_page[g];
			for (uint32_t j = sc.pages.page_parent_offsets[page]; j < sc.pages.page_parent_offsets[page + 1]; j++) {
				order_violations += sc.live[sc.pages.page_parents[j]] ? 0 : 1;
			}
		}
		file_frames++;
		if (f.plan.loads.is_empty() && f.plan.waiting == 0 && streaming.get_pending_reads() == 0) {
			file_settled = true;
			break;
		}
		OS::get_singleton()->delay_usec(500);
	}
	uint32_t file_mismatches = 0;
	if (file_settled) {
		const Vector<uint8_t> pool_after = p_rd->buffer_get_data(streaming.pool.get_buffer());
		for (uint32_t p = 0; p < expected_pages.size(); p++) {
			const uint32_t slot = streaming.pool.get_residency().get_slot(streaming.surfaces[surface_c].residency, p);
			if (slot == INVALID || !streaming.surfaces[surface_c].live[p] ||
					memcmp(pool_after.ptr() + streaming.pool.get_slot_offset(slot), expected_pages[p].ptr(), expected_pages[p].size()) != 0) {
				file_mismatches++;
			}
		}
		for (uint32_t g = 0; g < group_count; g++) {
			file_mismatches += streaming.is_group_resident(surface_c, g) ? 0 : 1;
		}
	}
	if (file_ok) {
		DirAccess::remove_absolute(file_path);
	}
	print_line(vformat("GEOMETRY_STREAMING_SELFTEST stage_b %s frames=%d order_violations=%d mismatches=%d",
			(file_ok && file_settled && order_violations == 0 && file_mismatches == 0) ? "ok" : "FAIL", file_frames, order_violations, file_mismatches));
	print_line(vformat("GEOMETRY_STREAMING_SELFTEST %s pages=%d root_pages=%d slots=%d loads=%d frames=%d resident=%d mismatches=%d bad_words=%d second_surface_resident=%s evictions=%d (pressure=%s) device_addresses=%s",
			(mismatches == 0 && bad_words == 0 && b_resident) ? "ok" : "FAIL", expected_pages.size(), root_pages, slots, loads, frame - frame_b,
			resident_pages, mismatches, bad_words, b_resident ? "yes" : "no", evictions, pressure ? "yes" : "no", streaming.pool.get_slot_address(0) != 0 ? "yes" : "no"));
	streaming.finalize();
}
