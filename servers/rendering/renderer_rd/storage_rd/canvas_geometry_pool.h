/**************************************************************************/
/*  canvas_geometry_pool.h                                                */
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

#include "servers/rendering/rendering_device.h"
#include "servers/rendering/storage/deferred_range_allocator.h"

// The vertices or the indices of 2D polygons (circles, lines, triangle arrays) in shared buffers, as Unity's UI
// renderer keeps its elements in pages and Skia Graphite its draws in a buffer manager (docs/ideas/canvas-geometry-pool.md):
// an item redrawn every frame then makes and frees no buffer. What is written is kept in memory and sent once, before
// the frame's first canvas is drawn, one command per page that copies the ranges written and not the page's still ones. Freed ranges are reused at once: the copy is ordered after the
// last frame's draws on the GPU's own timeline.
class CanvasGeometryPool {
public:
	static constexpr uint32_t ALIGNMENT = 16;
	// Frames an empty page is kept for, so an item hidden for a moment does not make it again.
	static constexpr uint32_t EMPTY_PAGE_FRAMES = 120;
	// Ranges written this close together go in one copy: that many bytes cost less than another copy.
	static constexpr uint32_t JOIN_BYTES = 1024;
	static constexpr uint32_t MAX_SPANS = 1024; // A page's list of written ranges is joined at this length.

	struct Allocation {
		uint32_t page = UINT32_MAX;
		uint32_t offset = 0; // Bytes.
		uint32_t size = 0; // Bytes, rounded up to ALIGNMENT.

		bool is_valid() const { return page != UINT32_MAX; }
	};

	struct Span {
		uint32_t from = 0;
		uint32_t to = 0;

		bool operator<(const Span &p_other) const { return from < p_other.from; }
	};
	// Sorts them and joins those that overlap or lie within JOIN_BYTES.
	static void join_spans(LocalVector<Span> &r_spans);

private:
	struct Page {
		RID buffer;
		LocalVector<uint8_t> memory;
		DeferredRangeAllocator ranges;
		LocalVector<Span> written; // Since the last flush().
		uint32_t used = 0;
		uint32_t empty_frames = 0;
	};

	LocalVector<Page> pages; // One without a buffer is a free place in the list.
	uint32_t page_bytes = 0;
	bool indices = false;
	bool dirty = false;

public:
	void initialize(uint32_t p_page_bytes, bool p_indices);
	void finalize();

	// Not valid for more than half a page: such a polygon has a buffer of its own.
	Allocation allocate(uint32_t p_bytes);
	void free(const Allocation &p_allocation);
	// Where to write an allocation's bytes; valid until the next allocate().
	uint8_t *write(const Allocation &p_allocation);
	RID get_buffer(const Allocation &p_allocation) const { return pages[p_allocation.page].buffer; }

	// Sends what was written; outside of draw and compute lists.
	void flush();
	// Once a frame: frees the pages empty for EMPTY_PAGE_FRAMES, but one.
	void trim();

	uint32_t get_page_count() const;
	uint64_t get_used_bytes() const;
};
