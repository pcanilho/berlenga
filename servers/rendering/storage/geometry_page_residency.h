/**************************************************************************/
/*  geometry_page_residency.h                                             */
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

#include "core/templates/local_vector.h"
#include "core/typedefs.h"

// Residency of streamed geometry pages in a fixed pool of slots (docs/ideas/geometry-streaming-pool.md), the host
// side of the pager, free of any device so it runs in unit tests.
//
// A surface with a cluster LOD hierarchy has its groups packed into fixed-size pages. Its coarsest level lives in
// root pages outside the pool and is always resident; every other page may be resident in one slot of the pool or
// not. A page's parents are the non-root pages holding the groups its groups were simplified from, so a page may load
// only after its parents (coarse to fine) and leave only after every page that depends on it (fine to coarse), as
// nvpro vk_lod_clusters loads and unloads groups and as Nanite resolves page dependencies.
//
// Each frame the users of the hierarchy request missing pages with a priority (how far the projected error of what
// they draw instead is past their threshold) and touch the resident pages they use (raster traversal, ray hits).
// plan() picks the loads for the frame, highest priority first with parents ahead of children, within the per-frame
// cap, taking free slots and then the least recently used pages nothing depends on that were not used for
// min_age_frames. The pool never grows: when it is full of pages still in use the rest wait, and quality_scale()
// grows the error threshold the users apply (Unreal 5.9 CLAS.QualityScaling: above 85% use the detail drops 2% a
// frame, below 70% it comes back, never past 1 / 0.3).
class GeometryPageResidency {
public:
	static constexpr uint32_t INVALID = 0xFFFFFFFFu;

	struct Settings {
		uint32_t slot_count = 0;
		uint32_t max_loads_per_frame = 64; // 8 MB a frame at 128 KB pages.
		uint32_t min_age_frames = 16; // nvpro's --streamingagethreshold default.
		float high_water = 0.85f;
		float low_water = 0.70f;
		float scale_step = 1.02f;
		float max_scale = 1.0f / 0.3f;
	};

	struct Load {
		uint32_t surface = INVALID;
		uint32_t page = INVALID;
		uint32_t slot = INVALID;
	};
	struct Eviction {
		uint32_t surface = INVALID;
		uint32_t page = INVALID;
		uint32_t slot = INVALID;
	};
	struct Plan {
		LocalVector<Eviction> evictions; // Applied before the loads; a load may reuse an evicted slot.
		LocalVector<Load> loads; // Parents before children.
		uint32_t waiting = 0; // Requested pages (and their missing parents) left out this frame.
	};

	struct Stats {
		uint32_t resident = 0;
		uint32_t working_set = 0; // Resident pages used within min_age_frames and those above them, plus the pages waiting.
		uint64_t loads = 0; // Totals since creation.
		uint64_t evictions = 0;
	};

private:
	struct Page {
		uint32_t slot = INVALID;
		uint32_t parent_first = 0; // In Surface::parents.
		uint32_t parent_count = 0;
		uint32_t depth = 0; // 0 when every parent is a root page.
		uint32_t resident_children = 0; // Resident pages that list this one as a parent.
		uint64_t last_used = 0;
		uint64_t requested_frame = 0; // 0: never.
		float priority = 0.0f; // This frame's, raised to its requested descendants'.
	};

	struct Surface {
		bool used = false;
		LocalVector<Page> pages;
		LocalVector<uint32_t> parents; // Page indices of the same surface.
	};

	struct PageRef {
		uint32_t surface = INVALID;
		uint32_t page = INVALID;
	};

	Settings settings;
	LocalVector<Surface> surfaces;
	LocalVector<uint32_t> free_surfaces;
	LocalVector<PageRef> slot_page; // Per slot, surface INVALID when free.
	LocalVector<uint32_t> free_slots;
	LocalVector<PageRef> requested; // This frame's requested pages.
	uint64_t frame = 1;
	float scale = 1.0f;
	Stats stats;

	_FORCE_INLINE_ Page *_page(uint32_t p_surface, uint32_t p_page) {
		if (p_surface >= surfaces.size() || !surfaces[p_surface].used || p_page >= surfaces[p_surface].pages.size()) {
			return nullptr;
		}
		return &surfaces[p_surface].pages[p_page];
	}
	_FORCE_INLINE_ const Page *_page(uint32_t p_surface, uint32_t p_page) const {
		return const_cast<GeometryPageResidency *>(this)->_page(p_surface, p_page);
	}
	bool _is_parent_of(const Surface &p_surface, uint32_t p_parent, uint32_t p_page) const;
	void _set_resident(uint32_t p_surface, uint32_t p_page, uint32_t p_slot);
	void _set_evicted(uint32_t p_surface, uint32_t p_page);
	void _touch_parents();

public:
	void configure(const Settings &p_settings);
	const Settings &get_settings() const { return settings; }

	// p_parents: for page i, the pages p_parents[p_parent_offsets[i] .. p_parent_offsets[i + 1]) of the same surface
	// (root pages left out). Parents must come before their children (lower page index), as the hierarchy is packed
	// coarse to fine. Returns the surface id.
	uint32_t add_surface(uint32_t p_page_count, const uint32_t *p_parent_offsets, const uint32_t *p_parents);
	// Frees the surface's slots at once (no eviction entries: its pages are gone, the caller drops their table).
	// r_freed_slots, when given, receives them.
	void remove_surface(uint32_t p_surface, LocalVector<uint32_t> *r_freed_slots = nullptr);

	void begin_frame(uint64_t p_frame);
	// A resident page used this frame (drawn or hit). Ignored when not resident.
	void touch(uint32_t p_surface, uint32_t p_page);
	// A page wanted this frame; ignored when resident (touched instead). Requests of one page merge by maximum.
	void request(uint32_t p_surface, uint32_t p_page, float p_priority);
	Plan plan();

	bool is_resident(uint32_t p_surface, uint32_t p_page) const;
	uint32_t get_slot(uint32_t p_surface, uint32_t p_page) const;
	float quality_scale() const { return scale; }
	const Stats &get_stats() const { return stats; }
	uint32_t get_page_count(uint32_t p_surface) const;
};
