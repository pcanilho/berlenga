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

#include "core/os/os.h"

const uint8_t *GeometryStreaming::_page_source(void *p_self, uint32_t p_surface, uint32_t p_page, uint32_t &r_size) {
	GeometryStreaming *self = static_cast<GeometryStreaming *>(p_self);
	const Surface *s = self->_surface(p_surface);
	if (s == nullptr) {
		return nullptr;
	}
	ERR_FAIL_UNSIGNED_INDEX_V(p_page, s->pages.pages.size(), nullptr);
	r_size = s->pages.pages[p_page].size();
	return s->pages.pages[p_page].ptr();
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
	pool.finalize();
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

	// The residency hands out its own surface ids: keep both directions.
	s.residency = pool.get_residency().add_surface(s.pages.pages.size(), s.pages.page_parent_offsets.ptr(), s.pages.page_parents.ptr());
	if (residency_owner.size() <= s.residency) {
		residency_owner.resize(s.residency + 1);
	}
	residency_owner[s.residency] = id;

	const uint32_t group_count = s.pages.group_page.size();
	s.group_in_page.resize(group_count);
	s.page_groups.resize(s.pages.pages.size());
	auto read_groups = [&](const Vector<uint8_t> &p_page, bool p_root, uint32_t p_page_index) {
		GeometryPageBuilder::PageHeader header;
		memcpy(&header, p_page.ptr(), sizeof(header));
		for (uint32_t i = 0; i < header.group_count; i++) {
			GeometryPageBuilder::PageGroup group;
			memcpy(&group, p_page.ptr() + header.groups_offset + i * sizeof(group), sizeof(group));
			ERR_CONTINUE(group.group >= group_count);
			s.group_in_page[group.group] = i;
			if (!p_root) {
				s.page_groups[p_page_index].push_back(group.group);
			}
		}
	};
	uint32_t root_size = 0;
	for (uint32_t p = 0; p < s.pages.root_pages.size(); p++) {
		read_groups(s.pages.root_pages[p], true, p);
		s.root_page_offsets.push_back(root_size);
		root_size += (s.pages.root_pages[p].size() + 15) & ~15;
	}
	for (uint32_t p = 0; p < s.pages.pages.size(); p++) {
		read_groups(s.pages.pages[p], false, p);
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
		s.pages.root_pages.clear(); // On the device now; nothing reads them on the host again.
	}

	s.words.resize(group_count);
	for (uint32_t g = 0; g < group_count; g++) {
		s.words[g] = s.pages.group_is_root[g] ? _resident_word(s, g) : WORD_MISSING;
	}
	if (group_count > 0) {
		s.words_buffer = rd->storage_buffer_create(group_count * sizeof(uint64_t), Span<uint8_t>(reinterpret_cast<const uint8_t *>(s.words.ptr()), group_count * sizeof(uint64_t)));
		rd->set_resource_name(s.words_buffer, "Geometry pool residency");
	}
	s.words_dirty = false;
	return id;
}

void GeometryStreaming::remove_surface(uint32_t p_surface) {
	Surface *s = _surface(p_surface);
	ERR_FAIL_NULL(s);
	if (pool.is_initialized() && s->residency != INVALID) {
		pool.get_residency().remove_surface(s->residency);
	}
	if (s->root_buffer.is_valid()) {
		rd->free_rid(s->root_buffer);
	}
	if (s->words_buffer.is_valid()) {
		rd->free_rid(s->words_buffer);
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

GeometryPagePool::Frame GeometryStreaming::process() {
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
		s->words_dirty = true;
	}
	for (const GeometryPageResidency::Load &l : result.plan.loads) {
		Surface *s = streaming_surface(l.surface);
		ERR_CONTINUE(s == nullptr);
		for (uint32_t g : s->page_groups[l.page]) {
			s->words[g] = _resident_word(*s, g);
		}
		s->words_dirty = true;
	}
	for (Surface &s : surfaces) {
		if (s.used && s.words_dirty && s.words_buffer.is_valid()) {
			rd->buffer_update(s.words_buffer, 0, s.words.size() * sizeof(uint64_t), s.words.ptr());
		}
		s.words_dirty = false;
	}
	return result;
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
		location.resident = location.slot_or_root_page != INVALID;
	}
	return location;
}

RID GeometryStreaming::get_root_buffer(uint32_t p_surface) const {
	const Surface *s = _surface(p_surface);
	return s != nullptr ? s->root_buffer : RID();
}

RID GeometryStreaming::get_words_buffer(uint32_t p_surface) const {
	const Surface *s = _surface(p_surface);
	return s != nullptr ? s->words_buffer : RID();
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
	if (!streaming.initialize(p_rd, uint64_t(built.pages.size() * 3 / 2) * GeometryPagePool::PAGE_SIZE)) {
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
	const Vector<uint8_t> words_bytes = p_rd->buffer_get_data(streaming.get_words_buffer(surface));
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
	print_line(vformat("GEOMETRY_STREAMING_SELFTEST %s pages=%d root_pages=%d slots=%d loads=%d frames=%d resident=%d mismatches=%d bad_words=%d second_surface_resident=%s evictions=%d (pressure=%s) device_addresses=%s",
			(mismatches == 0 && bad_words == 0 && b_resident) ? "ok" : "FAIL", expected_pages.size(), streaming.surfaces[surface].root_page_offsets.size(), slots, loads, frame - frame_b,
			resident_pages, mismatches, bad_words, b_resident ? "yes" : "no", evictions, pressure ? "yes" : "no", streaming.pool.get_slot_address(0) != 0 ? "yes" : "no"));
	streaming.finalize();
}
