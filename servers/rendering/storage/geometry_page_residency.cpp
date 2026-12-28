/**************************************************************************/
/*  geometry_page_residency.cpp                                           */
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

#include "geometry_page_residency.h"

#include "core/error/error_macros.h"
#include "core/templates/sort_array.h"

void GeometryPageResidency::configure(const Settings &p_settings) {
	ERR_FAIL_COND_MSG(stats.resident > 0, "Configure the page residency before any page is resident.");
	settings = p_settings;
	slot_page.clear();
	slot_page.resize(settings.slot_count);
	free_slots.clear();
	free_slots.reserve(settings.slot_count);
	for (uint32_t i = settings.slot_count; i > 0; i--) {
		free_slots.push_back(i - 1); // Popped from the back: slot 0 first.
	}
	scale = 1.0f;
}

uint32_t GeometryPageResidency::add_surface(uint32_t p_page_count, const uint32_t *p_parent_offsets, const uint32_t *p_parents) {
	uint32_t id;
	if (!free_surfaces.is_empty()) {
		id = free_surfaces[free_surfaces.size() - 1];
		free_surfaces.resize(free_surfaces.size() - 1);
	} else {
		id = surfaces.size();
		surfaces.push_back(Surface());
	}
	Surface &s = surfaces[id];
	s.used = true;
	s.pages.clear();
	s.pages.resize(p_page_count);
	s.parents.clear();
	for (uint32_t i = 0; i < p_page_count; i++) {
		Page &page = s.pages[i];
		page.parent_first = s.parents.size();
		uint32_t depth = 0;
		if (p_parent_offsets != nullptr) {
			for (uint32_t j = p_parent_offsets[i]; j < p_parent_offsets[i + 1]; j++) {
				const uint32_t parent = p_parents[j];
				ERR_CONTINUE_MSG(parent >= i, "A page's parents must come before it (the hierarchy is packed coarse to fine).");
				s.parents.push_back(parent);
				depth = MAX(depth, s.pages[parent].depth + 1);
			}
		}
		page.parent_count = s.parents.size() - page.parent_first;
		page.depth = depth;
	}
	return id;
}

void GeometryPageResidency::remove_surface(uint32_t p_surface, LocalVector<uint32_t> *r_freed_slots) {
	ERR_FAIL_COND(p_surface >= surfaces.size() || !surfaces[p_surface].used);
	Surface &s = surfaces[p_surface];
	for (Page &page : s.pages) {
		if (page.slot != INVALID) {
			slot_page[page.slot] = PageRef();
			free_slots.push_back(page.slot);
			if (r_freed_slots != nullptr) {
				r_freed_slots->push_back(page.slot);
			}
			stats.resident--;
		}
	}
	s.used = false;
	s.pages.clear();
	s.parents.clear();
	free_surfaces.push_back(p_surface);
}

void GeometryPageResidency::begin_frame(uint64_t p_frame) {
	ERR_FAIL_COND_MSG(p_frame <= frame && frame != 1, "Frames must increase.");
	frame = MAX(p_frame, uint64_t(1));
	requested.clear();
}

void GeometryPageResidency::touch(uint32_t p_surface, uint32_t p_page) {
	Page *page = _page(p_surface, p_page);
	if (page != nullptr && page->slot != INVALID) {
		page->last_used = frame;
	}
}

void GeometryPageResidency::request(uint32_t p_surface, uint32_t p_page, float p_priority) {
	Page *page = _page(p_surface, p_page);
	if (page == nullptr) {
		return;
	}
	if (page->slot != INVALID) {
		page->last_used = frame;
		return;
	}
	if (page->requested_frame != frame) {
		page->requested_frame = frame;
		page->priority = p_priority;
		requested.push_back({ p_surface, p_page });
	} else {
		page->priority = MAX(page->priority, p_priority);
	}
}

bool GeometryPageResidency::_is_parent_of(const Surface &p_surface, uint32_t p_parent, uint32_t p_page) const {
	const Page &page = p_surface.pages[p_page];
	for (uint32_t j = 0; j < page.parent_count; j++) {
		if (p_surface.parents[page.parent_first + j] == p_parent) {
			return true;
		}
	}
	return false;
}

void GeometryPageResidency::_set_resident(uint32_t p_surface, uint32_t p_page, uint32_t p_slot) {
	Surface &s = surfaces[p_surface];
	Page &page = s.pages[p_page];
	page.slot = p_slot;
	page.last_used = frame;
	slot_page[p_slot] = { p_surface, p_page };
	for (uint32_t j = 0; j < page.parent_count; j++) {
		s.pages[s.parents[page.parent_first + j]].resident_children++;
	}
	stats.resident++;
	stats.loads++;
}

void GeometryPageResidency::_set_evicted(uint32_t p_surface, uint32_t p_page) {
	Surface &s = surfaces[p_surface];
	Page &page = s.pages[p_page];
	slot_page[page.slot] = PageRef();
	page.slot = INVALID;
	for (uint32_t j = 0; j < page.parent_count; j++) {
		Page &parent = s.pages[s.parents[page.parent_first + j]];
		DEV_ASSERT(parent.resident_children > 0);
		parent.resident_children--;
	}
	stats.resident--;
	stats.evictions++;
}

void GeometryPageResidency::_touch_parents() {
	// A page in use holds every page above it: none of them can leave while it is resident, so they are in use too.
	// Without this they aged as if nothing needed them, and the working set came out smaller than the slots it holds.
	LocalVector<PageRef> stack;
	for (const PageRef &ref : slot_page) {
		if (ref.surface != INVALID && surfaces[ref.surface].pages[ref.page].last_used == frame) {
			stack.push_back(ref);
		}
	}
	while (!stack.is_empty()) {
		const PageRef ref = stack[stack.size() - 1];
		stack.resize(stack.size() - 1);
		Surface &s = surfaces[ref.surface];
		const Page &page = s.pages[ref.page];
		for (uint32_t j = 0; j < page.parent_count; j++) {
			const uint32_t parent_index = s.parents[page.parent_first + j];
			Page &parent = s.pages[parent_index];
			if (parent.slot != INVALID && parent.last_used != frame) {
				parent.last_used = frame;
				stack.push_back({ ref.surface, parent_index });
			}
		}
	}
}

GeometryPageResidency::Plan GeometryPageResidency::plan() {
	Plan result;

	// Missing parents join the requests: a page can only load after them. Resident parents are in use (the views draw
	// them in place of the missing detail), so they are touched and can't be evicted for their own children.
	for (uint32_t i = 0; i < requested.size(); i++) {
		const PageRef ref = requested[i];
		Surface &s = surfaces[ref.surface];
		const Page &page = s.pages[ref.page];
		for (uint32_t j = 0; j < page.parent_count; j++) {
			const uint32_t parent_index = s.parents[page.parent_first + j];
			Page &parent = s.pages[parent_index];
			if (parent.slot != INVALID) {
				parent.last_used = frame;
			} else if (parent.requested_frame != frame) {
				parent.requested_frame = frame;
				parent.priority = page.priority;
				requested.push_back({ ref.surface, parent_index });
			}
		}
	}

	_touch_parents();

	// A parent ranks at least as high as its most urgent requested descendant: deepest first, each raises its parents.
	struct ByDepthDesc {
		const GeometryPageResidency *self;
		bool operator()(const PageRef &a, const PageRef &b) const {
			return self->surfaces[a.surface].pages[a.page].depth > self->surfaces[b.surface].pages[b.page].depth;
		}
	};
	SortArray<PageRef, ByDepthDesc> depth_sort;
	depth_sort.compare.self = this;
	depth_sort.sort(requested.ptr(), requested.size());
	for (const PageRef &ref : requested) {
		Surface &s = surfaces[ref.surface];
		const Page &page = s.pages[ref.page];
		for (uint32_t j = 0; j < page.parent_count; j++) {
			Page &parent = s.pages[s.parents[page.parent_first + j]];
			if (parent.slot == INVALID) {
				parent.priority = MAX(parent.priority, page.priority);
			}
		}
	}

	// Highest priority first; on a tie the coarser page, so parents always precede their children.
	struct ByPriority {
		const GeometryPageResidency *self;
		bool operator()(const PageRef &a, const PageRef &b) const {
			const Page &pa = self->surfaces[a.surface].pages[a.page];
			const Page &pb = self->surfaces[b.surface].pages[b.page];
			if (pa.priority != pb.priority) {
				return pa.priority > pb.priority;
			}
			if (pa.depth != pb.depth) {
				return pa.depth < pb.depth;
			}
			return a.surface != b.surface ? a.surface < b.surface : a.page < b.page;
		}
	};
	SortArray<PageRef, ByPriority> priority_sort;
	priority_sort.compare.self = this;
	priority_sort.sort(requested.ptr(), requested.size());

	// Eviction candidates, oldest first: resident, unused for min_age_frames, nothing resident depends on them.
	// A page used or loaded this frame is never a candidate, whatever min_age_frames says: every resident parent
	// of a requested page was touched above, and a parent loaded earlier in this plan carries this frame too, so
	// a load can never evict a parent of itself (or of a page that already loaded this frame) to make room.
	// Residency stays closed under parents through load plus evict.
	auto evictable = [&](const Page &p_page) {
		return p_page.slot != INVALID && p_page.resident_children == 0 && p_page.last_used < frame && p_page.last_used + settings.min_age_frames <= frame;
	};
	struct ByAge {
		const GeometryPageResidency *self;
		bool operator()(const PageRef &a, const PageRef &b) const {
			const uint64_t la = self->surfaces[a.surface].pages[a.page].last_used;
			const uint64_t lb = self->surfaces[b.surface].pages[b.page].last_used;
			return la != lb ? la < lb : (a.surface != b.surface ? a.surface < b.surface : a.page < b.page);
		}
	};
	LocalVector<PageRef> candidates;
	uint32_t next_candidate = 0;
	bool candidates_built = false;
	ByAge by_age;
	by_age.self = this;

	uint32_t budget = settings.max_loads_per_frame;
	for (uint32_t i = 0; i < requested.size(); i++) {
		const PageRef ref = requested[i];
		Surface &s = surfaces[ref.surface];
		Page &page = s.pages[ref.page];
		bool parents_in = true;
		for (uint32_t j = 0; j < page.parent_count && parents_in; j++) {
			parents_in = s.pages[s.parents[page.parent_first + j]].slot != INVALID;
		}
		if (!parents_in || budget == 0) {
			result.waiting++;
			continue;
		}

		uint32_t slot = INVALID;
		if (!free_slots.is_empty()) {
			slot = free_slots[free_slots.size() - 1];
			free_slots.resize(free_slots.size() - 1);
		} else {
			if (!candidates_built) {
				candidates_built = true;
				for (uint32_t surface = 0; surface < surfaces.size(); surface++) {
					if (!surfaces[surface].used) {
						continue;
					}
					for (uint32_t p = 0; p < surfaces[surface].pages.size(); p++) {
						if (evictable(surfaces[surface].pages[p])) {
							candidates.push_back({ surface, p });
						}
					}
				}
				SortArray<PageRef, ByAge> age_sort;
				age_sort.compare.self = this;
				age_sort.sort(candidates.ptr(), candidates.size());
			}
			while (next_candidate < candidates.size()) {
				const PageRef victim = candidates[next_candidate++];
				Surface &vs = surfaces[victim.surface];
				Page &vp = vs.pages[victim.page];
				if (!evictable(vp)) {
					continue; // A child loaded under it this frame, or it was taken already.
				}
				DEV_ASSERT(victim.surface != ref.surface || !_is_parent_of(s, victim.page, ref.page));
				slot = vp.slot;
				result.evictions.push_back({ victim.surface, victim.page, slot });
				_set_evicted(victim.surface, victim.page);
				// Its parents may be free to go now; they join the queue in age order.
				for (uint32_t j = 0; j < vp.parent_count; j++) {
					const uint32_t parent_index = vs.parents[vp.parent_first + j];
					if (evictable(vs.pages[parent_index])) {
						const PageRef parent_ref = { victim.surface, parent_index };
						uint32_t at = next_candidate;
						while (at < candidates.size() && by_age(candidates[at], parent_ref)) {
							at++;
						}
						candidates.insert(at, parent_ref);
					}
				}
				break;
			}
		}
		if (slot == INVALID) {
			result.waiting += requested.size() - i; // Full of pages in use: nothing further fits this frame.
			break;
		}
		_set_resident(ref.surface, ref.page, slot);
		result.loads.push_back({ ref.surface, ref.page, slot });
		budget--;
	}

	uint32_t in_use = 0;
	for (const PageRef &ref : slot_page) {
		if (ref.surface != INVALID && surfaces[ref.surface].pages[ref.page].last_used + settings.min_age_frames > frame) {
			in_use++;
		}
	}
	stats.working_set = in_use + result.waiting;
	if (settings.slot_count > 0) {
		const float use = float(stats.working_set) / float(settings.slot_count);
		if (use > settings.high_water) {
			scale = MIN(scale * settings.scale_step, settings.max_scale);
		} else if (use < settings.low_water) {
			scale = MAX(scale / settings.scale_step, 1.0f);
		}
	}
	return result;
}

bool GeometryPageResidency::is_resident(uint32_t p_surface, uint32_t p_page) const {
	const Page *page = _page(p_surface, p_page);
	return page != nullptr && page->slot != INVALID;
}

uint32_t GeometryPageResidency::get_slot(uint32_t p_surface, uint32_t p_page) const {
	const Page *page = _page(p_surface, p_page);
	return page != nullptr ? page->slot : INVALID;
}

uint32_t GeometryPageResidency::get_page_count(uint32_t p_surface) const {
	return p_surface < surfaces.size() && surfaces[p_surface].used ? surfaces[p_surface].pages.size() : 0;
}
