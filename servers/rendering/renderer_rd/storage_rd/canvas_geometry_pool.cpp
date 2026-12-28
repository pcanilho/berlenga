/**************************************************************************/
/*  canvas_geometry_pool.cpp                                              */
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

#include "canvas_geometry_pool.h"

#include "core/os/os.h"

void CanvasGeometryPool::initialize(uint32_t p_page_bytes, bool p_indices) {
	finalize();
	page_bytes = p_page_bytes;
	indices = p_indices;
}

void CanvasGeometryPool::finalize() {
	for (Page &page : pages) {
		if (page.buffer.is_valid()) {
			RD::get_singleton()->free_rid(page.buffer);
		}
	}
	pages.clear();
	dirty = false;
}

CanvasGeometryPool::Allocation CanvasGeometryPool::allocate(uint32_t p_bytes) {
	Allocation allocation;
	if (p_bytes == 0 || p_bytes > page_bytes / 2) {
		return allocation;
	}
	const uint32_t size = Math::division_round_up(p_bytes, ALIGNMENT) * ALIGNMENT;
	uint64_t offset = 0;
	uint32_t place = UINT32_MAX;
	for (uint32_t i = 0; i < pages.size(); i++) {
		Page &page = pages[i];
		if (page.buffer.is_null()) {
			place = MIN(place, i);
			continue;
		}
		if (page.used + size > page_bytes) {
			continue;
		}
		page.ranges.release(0, 0);
		if (page.ranges.alloc(size, offset)) {
			page.used += size;
			allocation.page = i;
			allocation.offset = offset;
			allocation.size = size;
			return allocation;
		}
	}
	// No page has room.
	const RID buffer = indices ? RD::get_singleton()->index_buffer_create(page_bytes / sizeof(uint32_t), RD::INDEX_BUFFER_FORMAT_UINT32) : RD::get_singleton()->vertex_buffer_create(page_bytes);
	ERR_FAIL_COND_V(buffer.is_null(), allocation);
	RD::get_singleton()->set_resource_name(buffer, indices ? "Canvas Polygon Indices" : "Canvas Polygon Vertices");
	if (place == UINT32_MAX) {
		place = pages.size();
		pages.push_back(Page());
	}
	Page &page = pages[place];
	page = Page();
	page.buffer = buffer;
	page.memory.resize(page_bytes);
	page.ranges.reset(0, page_bytes);
	page.ranges.alloc(size, offset);
	page.used = size;
	allocation.page = place;
	allocation.offset = offset;
	allocation.size = size;
	return allocation;
}

void CanvasGeometryPool::free(const Allocation &p_allocation) {
	if (!p_allocation.is_valid()) {
		return;
	}
	Page &page = pages[p_allocation.page];
	page.ranges.free(p_allocation.offset, p_allocation.size, 0);
	page.used -= p_allocation.size;
	page.empty_frames = 0;
}

uint8_t *CanvasGeometryPool::write(const Allocation &p_allocation) {
	Page &page = pages[p_allocation.page];
	page.written.push_back({ p_allocation.offset, p_allocation.offset + p_allocation.size });
	if (page.written.size() >= MAX_SPANS) {
		// Shapes are redrawn while nothing is drawn (a minimized window), so no flush() comes. Joined, a page of 256 KB
		// keeps fewer than 256.
		join_spans(page.written);
	}
	dirty = true;
	return page.memory.ptr() + p_allocation.offset;
}

void CanvasGeometryPool::join_spans(LocalVector<Span> &r_spans) {
	if (r_spans.is_empty()) {
		return;
	}
	r_spans.sort();
	uint32_t last = 0;
	for (uint32_t i = 1; i < r_spans.size(); i++) {
		const Span span = r_spans[i];
		if (span.from <= r_spans[last].to + JOIN_BYTES) {
			r_spans[last].to = MAX(r_spans[last].to, span.to);
		} else {
			r_spans[++last] = span;
		}
	}
	r_spans.resize(last + 1);
}

void CanvasGeometryPool::flush() {
	if (!dirty) {
		return;
	}
	dirty = false;
	LocalVector<RD::BufferUpdateRange> ranges;
	for (Page &page : pages) {
		if (page.written.is_empty()) {
			continue;
		}
		join_spans(page.written);
		ranges.clear();
		for (const Span &span : page.written) {
			ranges.push_back({ span.from, span.to - span.from, page.memory.ptr() + span.from });
		}
		RD::get_singleton()->buffer_update_ranges(page.buffer, ranges);
		static const bool dbg_read = OS::get_singleton()->has_environment("DBG_READ");
		if (dbg_read) { // DEBUG
			static HashMap<uint64_t, LocalVector<uint8_t>> ever;
			LocalVector<uint8_t> &e = ever[page.buffer.get_id()];
			if (e.is_empty()) {
				e.resize_initialized(page.memory.size());
			}
			for (const Span &span : page.written) {
				memset(e.ptr() + span.from, 1, span.to - span.from);
			}
			Vector<uint8_t> back = RD::get_singleton()->buffer_get_data(page.buffer);
			uint32_t bad = 0, first = 0;
			for (uint32_t i = 0; i < e.size(); i++) {
				if (e[i] && back[i] != page.memory[i]) {
					first = bad++ ? first : i;
				}
			}
			static int n = 0;
			if (bad || n++ % 50 == 0) {
				print_line("DBG page", indices ? "indices" : "vertices", "written", page.written.size(), "bad", bad, "first", first);
			}
		}
		page.written.clear();
	}
}

void CanvasGeometryPool::trim() {
	uint32_t count = get_page_count();
	for (Page &page : pages) {
		if (page.buffer.is_null() || page.used > 0) {
			continue;
		}
		if (++page.empty_frames > EMPTY_PAGE_FRAMES && count > 1) {
			RD::get_singleton()->free_rid(page.buffer);
			page = Page();
			count--;
		}
	}
}

uint32_t CanvasGeometryPool::get_page_count() const {
	uint32_t count = 0;
	for (const Page &page : pages) {
		count += page.buffer.is_valid() ? 1 : 0;
	}
	return count;
}

uint64_t CanvasGeometryPool::get_used_bytes() const {
	uint64_t used = 0;
	for (const Page &page : pages) {
		used += page.used;
	}
	return used;
}
