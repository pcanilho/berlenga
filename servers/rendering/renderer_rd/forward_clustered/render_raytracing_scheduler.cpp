/**************************************************************************/
/*  render_raytracing_scheduler.cpp                                       */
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

#include "render_raytracing_scheduler.h"

#include "core/templates/sort_array.h"

// Keeps items the estimator rates at 0 ageing, so they still get their turn.
static constexpr float RT_SCHEDULER_VISIBILITY_FLOOR = 1e-4f;
// Safety-net items rank above everything the estimator scores.
static constexpr float RT_SCHEDULER_FORCED_SCORE_BONUS = 1e6f;
// New items aren't traced until built. Mandatory scores are 0..1, so 1 ranks them first.
static constexpr float RT_SCHEDULER_NEW_ITEM_SCORE_BONUS = 1.0f;
// Radians a second: a quick turn of the head, 180 degrees a second.
static constexpr float RT_SCHEDULER_TURN_RATE = 3.14f;
// Metres: points that moved less in all since the last update are still (a simulation at rest trembles).
static constexpr double RT_SCHEDULER_STILL_DISTANCE = 0.0001;

struct RTCandidateSort {
	template <typename T>
	_FORCE_INLINE_ bool operator()(const T &p_a, const T &p_b) const {
		if (p_a.score != p_b.score) {
			return p_a.score > p_b.score;
		}
		return p_a.order < p_b.order;
	}
};

struct RTCandidateHeapOrder {
	template <typename T>
	_FORCE_INLINE_ bool operator()(const T &p_a, const T &p_b) const {
		return RTCandidateSort()(p_b, p_a);
	}
};

// Heap-ordered lazily, so stopping early skips ordering the rest. Returns how many were not visited.
template <typename T, typename F>
static uint32_t _rt_visit_in_order(LocalVector<T> &r_candidates, const F &p_visit) {
	SortArray<T, RTCandidateHeapOrder> heap;
	heap.make_heap(0, r_candidates.size(), r_candidates.ptr());
	for (uint32_t end = r_candidates.size(); end > 0; end--) {
		heap.pop_heap(0, end, r_candidates.ptr());
		if (!p_visit(r_candidates[end - 1])) {
			return end;
		}
	}
	return 0;
}

// Returns [interval, 2 * interval). Fibonacci hashing spreads the rebuild phase of dense slots.
static uint16_t _rt_initial_rebuild_countdown(uint32_t p_slot, uint64_t p_frame, uint32_t p_interval) {
	const uint32_t phase = uint32_t((uint64_t(p_slot * 2654435769u) * p_interval) >> 32);
	return uint16_t(p_interval + (p_interval - (p_frame + phase) % p_interval) % p_interval);
}

void RTDynamicScheduler::begin_frame(uint64_t p_frame) {
	frame = p_frame;
	stats = RTSchedulerStats();
}

void RTDynamicScheduler::_ensure_slot(uint32_t p_slot) {
	if (p_slot < slot_gen.size()) {
		return;
	}
	const uint32_t size = MAX(p_slot + 1, slot_gen.size() * 2);
	const uint32_t old_size = slot_gen.size();
	slot_gen.resize(size);
	slot_last_update.resize(size);
	slot_rebuild_countdown.resize(size);
	slot_last_center.resize(size);
	slot_last_size.resize(size);
	slot_last_travel.resize(size);
	slot_build_area.resize(size);
	slot_build_serial.resize(size);
	slot_measured_build_area.resize(size);
	slot_measured_area.resize(size);
	for (uint32_t i = old_size; i < size; i++) {
		slot_gen[i] = 0;
		slot_build_area[i] = 0.0f;
		slot_build_serial[i] = 0;
		slot_measured_build_area[i] = -1.0f;
		slot_measured_area[i] = -1.0f;
	}
}

bool RTDynamicScheduler::_has_history(const RTSchedulerItem &p_item) const {
	return p_item.slot < slot_gen.size() && slot_gen[p_item.slot] == p_item.gen;
}

uint32_t RTDynamicScheduler::get_frames_since_update(uint32_t p_slot, uint8_t p_gen) const {
	if (p_slot >= slot_gen.size() || slot_gen[p_slot] != p_gen) {
		return UINT32_MAX;
	}
	return uint32_t(MIN(frame - slot_last_update[p_slot], uint64_t(UINT32_MAX - 1)));
}

// Surface area of the bounds: the SAH's measure of how often rays enter them.
static float _rt_surface_area(const AABB &p_aabb) {
	const Vector3 s = p_aabb.size.abs();
	return float(2.0 * (s.x * s.y + s.y * s.z + s.z * s.x));
}

// Rebuild-only items the budget can never fit (a groom of a few million triangles).
bool RTDynamicScheduler::_is_oversized_rebuild(const RTSchedulerItem &p_item) const {
	return p_item.blas_update == RSE::RT_BLAS_UPDATE_REBUILD && p_item.triangle_count > budgets.build_triangles;
}

// Whether an item that reports its points' travel has the shape of its last update.
bool RTDynamicScheduler::_is_still(const RTSchedulerItem &p_item) const {
	const double last = slot_last_travel[p_item.slot];
	return p_item.travel >= 0.0 && last >= 0.0 && Math::abs(p_item.travel - last) < RT_SCHEDULER_STILL_DISTANCE;
}

bool RTDynamicScheduler::_try_rebuild(const RTSchedulerItem &p_item, bool p_ignore_triangle_budget, bool p_needed) {
	if (admit_all) {
		stats.builds++;
		stats.build_triangles += p_item.triangle_count;
		return true;
	}
	const bool at_once = p_needed && p_item.travel >= 0.0; // Held, its mesh would be traced unplaced.
	if (!at_once && stats.get_updated() >= budgets.max_operations) {
		return false;
	}
	if (_is_oversized_rebuild(p_item)) {
		// One a frame, next to the budget's own builds: counted in the budget it would hold every other build of the
		// frame, and any smaller build before it would hold it.
		if (!at_once && stats.oversized_builds > 0) {
			return false;
		}
		stats.builds++;
		stats.oversized_builds++;
		return true;
	}
	if (!at_once && !p_ignore_triangle_budget && stats.build_triangles + p_item.triangle_count > budgets.build_triangles) {
		return false;
	}
	stats.builds++;
	stats.build_triangles += p_item.triangle_count;
	return true;
}

bool RTDynamicScheduler::_try_refit(const RTSchedulerItem &p_item) {
	if (admit_all) {
		stats.refits++;
		stats.refit_triangles += p_item.triangle_count;
		return true;
	}
	if (stats.get_updated() >= budgets.max_operations) {
		return false;
	}
	// The first refit of the frame ignores the triangle budget, as the first build does: an item larger than the
	// whole budget (a simulated groom of a few million triangles) would otherwise never be refit and its BLAS would
	// stay where it was first built.
	if (stats.refit_triangles > 0 && stats.refit_triangles + p_item.triangle_count > budgets.update_triangles) {
		return false;
	}
	stats.refits++;
	stats.refit_triangles += p_item.triangle_count;
	return true;
}

// How many pixels an item in view may be behind on screen, at its near side. By how far its points moved since its last
// update where it says so (RTSchedulerItem::travel; the summed steps, so never less than the way back). Otherwise by how
// far its bounds moved, plus how far its outermost points go in a turn its bounds don't show (a head turning in place).
float RTDynamicScheduler::_lag_pixels(const RTSchedulerItem &p_item, const RTSchedulerFrameContext &p_frame) const {
	const Vector3 center = p_item.aabb.get_center();
	const real_t radius = p_item.aabb.size.length() * 0.5f;
	real_t lag;
	if (p_item.travel >= 0.0 && slot_last_travel[p_item.slot] >= 0.0) {
		lag = Math::abs(p_item.travel - slot_last_travel[p_item.slot]);
	} else {
		lag = slot_last_center[p_item.slot].distance_to(center) + slot_last_size[p_item.slot].distance_to(p_item.aabb.size) * 0.5f +
				radius * RT_SCHEDULER_TURN_RATE * p_frame.delta * (frame - slot_last_update[p_item.slot]);
	}
	const real_t distance = p_frame.orthogonal ? real_t(1) : MAX(p_frame.camera.origin.distance_to(center) - radius, real_t(0.01));
	return lag * p_frame.pixels_per_metre / distance;
}

// Whether a rebuild-only item larger than the whole build budget takes its next rebuild now. In view it does as soon as
// it could be a pixel behind on screen. Under that (unless its points say how far they moved), or out of view, it is
// rebuilt as often as the budget would pay for it.
bool RTDynamicScheduler::_oversized_rebuild_due(const RTSchedulerItem &p_item, const RTSchedulerFrameContext &p_frame) const {
	if (!_is_oversized_rebuild(p_item)) {
		return true;
	}
	const bool behind = p_item.in_frustum && _lag_pixels(p_item, p_frame) >= budgets.max_lag_pixels;
	if (behind || (p_item.in_frustum && p_item.travel >= 0.0 && p_frame.pixels_per_metre > 0.0f)) {
		return behind; // Its points say how far they moved: under a pixel, nothing to see.
	}
	const uint64_t since = frame - slot_last_update[p_item.slot];
	const uint64_t paid = p_item.triangle_count / MAX(budgets.build_triangles, uint64_t(1));
	return since >= MIN(paid, uint64_t(budgets.max_stale_frames));
}

// Whether the item's bounds grew past refit_area_ratio times their area at its last rebuild: its AABB, or the bounds
// measured on its captured points. Only the measured bounds see a fixed custom AABB's contents, or a rebuild on points
// that were all in one place (measured area 0, so any real extent counts as growth).
bool RTDynamicScheduler::_bounds_grew(const RTSchedulerItem &p_item, bool &r_measured) const {
	r_measured = false;
	if (_rt_surface_area(p_item.aabb) > budgets.refit_area_ratio * slot_build_area[p_item.slot]) {
		return true;
	}
	const float built = slot_measured_build_area[p_item.slot];
	const float now = slot_measured_area[p_item.slot];
	r_measured = built >= 0.0f && now >= 0.0f && now > budgets.refit_area_ratio * built;
	return r_measured;
}

RTSchedulerMeasureTag RTDynamicScheduler::get_measure_tag(const RTSchedulerItem &p_item, RTSchedulerAction p_action) const {
	RTSchedulerMeasureTag tag;
	if (budgets.refit_area_ratio <= 0.0f || p_action == RT_SCHEDULER_HOLD || p_item.blas_update != RSE::RT_BLAS_UPDATE_AUTO || p_item.particles || !_has_history(p_item)) {
		return tag;
	}
	tag.slot = p_item.slot;
	tag.gen = p_item.gen;
	tag.build_serial = slot_build_serial[p_item.slot];
	tag.rebuilt = p_action == RT_SCHEDULER_REBUILD;
	return tag;
}

void RTDynamicScheduler::apply_measured_area(const RTSchedulerMeasureTag &p_tag, float p_area) {
	if (p_tag.slot >= slot_gen.size() || slot_gen[p_tag.slot] != p_tag.gen || slot_build_serial[p_tag.slot] != p_tag.build_serial) {
		return;
	}
	(p_tag.rebuilt ? slot_measured_build_area : slot_measured_area)[p_tag.slot] = p_area;
}

RTSchedulerAction RTDynamicScheduler::_try_update(const RTSchedulerItem &p_item, uint32_t p_interval) {
	switch (p_item.blas_update) {
		case RSE::RT_BLAS_UPDATE_REBUILD:
			return _try_rebuild(p_item, stats.build_triangles == 0) ? RT_SCHEDULER_REBUILD : RT_SCHEDULER_HOLD;
		case RSE::RT_BLAS_UPDATE_REFIT:
			return _try_refit(p_item) ? RT_SCHEDULER_REFIT : RT_SCHEDULER_HOLD;
		default:
			break;
	}
	if (budgets.refit_area_ratio > 0.0f) {
		// Taken as the frame's first build even past the triangle budget, as REBUILD items are: a groom of a few
		// million triangles is larger than the whole budget and would otherwise keep a bad tree for good.
		bool measured = false;
		if (_bounds_grew(p_item, measured) && _try_rebuild(p_item, stats.build_triangles == 0)) {
			stats.measured_rebuilds += measured ? 1 : 0;
			return RT_SCHEDULER_REBUILD;
		}
	} else if (slot_rebuild_countdown[p_item.slot] <= 1 && _try_rebuild(p_item, false)) {
		return RT_SCHEDULER_REBUILD;
	}
	return _try_refit(p_item) ? RT_SCHEDULER_REFIT : RT_SCHEDULER_HOLD;
}

void RTDynamicScheduler::_record(const RTSchedulerItem &p_item, uint16_t p_rebuild_countdown, bool p_rebuilt) {
	slot_gen[p_item.slot] = p_item.gen;
	if (p_rebuilt) {
		slot_build_area[p_item.slot] = _rt_surface_area(p_item.aabb);
		slot_build_serial[p_item.slot]++;
		slot_measured_build_area[p_item.slot] = -1.0f;
		slot_measured_area[p_item.slot] = -1.0f;
	}
	slot_last_update[p_item.slot] = frame;
	slot_last_center[p_item.slot] = p_item.aabb.get_center();
	slot_last_size[p_item.slot] = p_item.aabb.size;
	slot_last_travel[p_item.slot] = p_item.travel;
	slot_rebuild_countdown[p_item.slot] = p_rebuild_countdown;
}

void RTDynamicScheduler::schedule(RTVisibilityEstimator &p_estimator, const RTSchedulerFrameContext &p_frame, const LocalVector<RTSchedulerItem> &p_items, LocalVector<RTSchedulerAction> &r_actions) {
	r_actions.resize(p_items.size());
	mandatory.clear();
	optional.clear();
	p_estimator.begin_frame(p_frame);

	uint32_t &cursor = viewport_cursor[p_frame.viewport_id];

	// Items of one group (RTSchedulerItem::group) are linked first member to last; the first stands for the group.
	group_next.resize(p_items.size());
	group_tail.clear();
	for (uint32_t i = 0; i < p_items.size(); i++) {
		group_next[i] = UINT32_MAX;
		_ensure_slot(p_items[i].slot);
		if (p_items[i].group == 0) {
			continue;
		}
		uint32_t *tail = group_tail.getptr(p_items[i].group);
		if (tail) {
			group_next[*tail] = i;
			*tail = i;
		} else {
			group_tail.insert(p_items[i].group, i);
		}
	}
	group_follower.resize(p_items.size());
	for (uint32_t i = 0; i < p_items.size(); i++) {
		group_follower[i] = 0;
	}
	for (uint32_t i = 0; i < p_items.size(); i++) {
		if (group_next[i] != UINT32_MAX) {
			group_follower[group_next[i]] = 1;
		}
	}

	for (uint32_t i = 0; i < p_items.size(); i++) {
		r_actions[i] = RT_SCHEDULER_HOLD;
		if (group_follower[i]) {
			continue;
		}

		// Items rebuilt every frame whatever is chosen (cluster BLASes, RTClusters; dice meshes of tessellated
		// displacement, whose geometry is made anew each frame) update each frame outside the budgets. A group with such
		// a member updates whole, as groups do.
		bool every_frame = false;
		for (uint32_t m = i; m != UINT32_MAX; m = group_next[m]) {
			every_frame = every_frame || p_items[m].every_frame || rt_particles_rebuild_every_frame(p_items[m].particles, p_items[m].blas_update);
		}
		if (every_frame) {
			for (uint32_t m = i; m != UINT32_MAX; m = group_next[m]) {
				const RTSchedulerItem &item = p_items[m];
				const bool history = _has_history(item);
				if (history && !item.needs_build && frame == slot_last_update[item.slot]) {
					continue; // Already updated this frame by another viewport (shared entry).
				}
				// Particle systems rebuild (rt_particles_rebuild_every_frame()); cluster BLASes refit their capture.
				r_actions[m] = (item.needs_build || !history || rt_particles_rebuild_every_frame(item.particles, item.blas_update)) ? RT_SCHEDULER_REBUILD : RT_SCHEDULER_REFIT;
				_record(item, uint16_t(MAX(budgets.rebuild_interval_frames, 1u)), r_actions[m] == RT_SCHEDULER_REBUILD);
				stats.every_frame++;
			}
			continue;
		}

		Candidate candidate;
		candidate.index = i;
		candidate.order = p_items[i].slot - cursor;
		float visibility = RT_SCHEDULER_VISIBILITY_FLOOR;
		bool build = false;
		bool new_item = false;
		bool updated_this_frame = false;
		bool hold = true;
		uint64_t since_update = 0;
		for (uint32_t m = i; m != UINT32_MAX; m = group_next[m]) {
			const RTSchedulerItem &item = p_items[m];
			candidate.members++;
			candidate.triangles += item.triangle_count;
			visibility = MAX(visibility, p_estimator.get_visibility(item));
			if (item.needs_build || !_has_history(item)) {
				build = true;
				new_item = new_item || !_has_history(item);
				continue;
			}
			const uint64_t since = frame - slot_last_update[item.slot];
			updated_this_frame = updated_this_frame || since == 0;
			since_update = MAX(since_update, since);
			const real_t radius = item.aabb.size.length() * 0.5f;
			candidate.forced = candidate.forced || since >= budgets.max_stale_frames || slot_last_center[item.slot].distance_to(item.aabb.get_center()) > radius;
			hold = hold && p_estimator.should_hold(item);
		}

		if (build) {
			candidate.score = visibility + (new_item ? RT_SCHEDULER_NEW_ITEM_SCORE_BONUS : 0.0f);
			mandatory.push_back(candidate);
			continue;
		}
		if (updated_this_frame) {
			continue; // Already updated this frame by another viewport (shared entry); a group updates as one.
		}
		if (!candidate.forced && hold) {
			stats.held += candidate.members;
			stats.invisible += candidate.members;
			continue;
		}
		if (candidate.members == 1 && (_is_still(p_items[i]) || !_oversized_rebuild_due(p_items[i], p_frame))) {
			stats.held++;
			continue;
		}
		candidate.score = visibility * float(1 + MIN(since_update, uint64_t(budgets.max_stale_frames)));
		if (candidate.members == 1 && p_items[i].in_frustum && _is_oversized_rebuild(p_items[i])) {
			// These share one build a frame: it goes to the one farthest behind on screen.
			candidate.score += _lag_pixels(p_items[i], p_frame);
		}
		if (candidate.forced) {
			candidate.score += RT_SCHEDULER_FORCED_SCORE_BONUS;
		}
		optional.push_back(candidate);
	}

	const uint32_t updated_before = stats.get_updated();
	const auto budget_left = [this]() { return stats.get_updated() < budgets.max_operations; };
	uint32_t limited = 0;
	const uint32_t interval = MAX(budgets.rebuild_interval_frames, 1u);

	// A group is admitted whole, under the budget its members' triangles take together (or as the frame's first
	// update of its kind, as single items are), and its members then take their own actions without further checks:
	// holding some members would show them a frame or more behind the rest (a plant's parts off its stems).
	const auto admit_group = [&](const Candidate &p_candidate, bool p_build) {
		if (p_build) {
			return stats.build_triangles == 0 || stats.build_triangles + p_candidate.triangles <= budgets.build_triangles;
		}
		return stats.refit_triangles == 0 || stats.refit_triangles + p_candidate.triangles <= budgets.update_triangles;
	};

	// The first build of the frame ignores the triangle budget, so oversized items are never starved.
	const uint32_t mandatory_unvisited = _rt_visit_in_order(mandatory, [&](const Candidate &p_candidate) {
		if (!budget_left() && p_items[p_candidate.index].travel < 0.0) {
			limited += p_candidate.members;
			return true; // Those after it may be needed whatever the budgets hold.
		}
		if (p_candidate.members > 1) {
			if (!admit_group(p_candidate, true)) {
				limited += p_candidate.members;
				return true;
			}
			admit_all = true;
		}
		for (uint32_t m = p_candidate.index; m != UINT32_MAX; m = group_next[m]) {
			const RTSchedulerItem &item = p_items[m];
			if (admit_all && !item.needs_build && _has_history(item)) {
				const RTSchedulerAction action = _try_update(item, interval);
				_record(item, action == RT_SCHEDULER_REBUILD ? uint16_t(interval) : uint16_t(MAX(slot_rebuild_countdown[item.slot], uint16_t(2)) - 1), action == RT_SCHEDULER_REBUILD);
				r_actions[m] = action;
			} else if (_try_rebuild(item, stats.build_triangles == 0, true)) {
				r_actions[m] = RT_SCHEDULER_REBUILD;
				_record(item, _rt_initial_rebuild_countdown(item.slot, frame, interval), true);
			} else {
				limited++;
			}
		}
		admit_all = false;
		return true;
	});

	// Cadence counts updates, not frames, so budget-starved items don't come due together.
	const uint32_t optional_unvisited = _rt_visit_in_order(optional, [&](const Candidate &p_candidate) {
		if (!budget_left()) {
			return false;
		}
		if (p_candidate.members > 1) {
			if (!admit_group(p_candidate, false)) {
				limited += p_candidate.members;
				return true;
			}
			admit_all = true;
		}
		for (uint32_t m = p_candidate.index; m != UINT32_MAX; m = group_next[m]) {
			const RTSchedulerItem &item = p_items[m];
			const RTSchedulerAction action = _try_update(item, interval);
			if (action == RT_SCHEDULER_REBUILD) {
				_record(item, uint16_t(interval), true);
			} else if (action == RT_SCHEDULER_REFIT) {
				_record(item, uint16_t(MAX(slot_rebuild_countdown[item.slot], uint16_t(2)) - 1), false);
			} else {
				limited++;
			}
			r_actions[m] = action;
		}
		admit_all = false;
		return true;
	});
	for (uint32_t i = 0; i < mandatory_unvisited; i++) {
		limited += mandatory[i].members;
	}
	for (uint32_t i = 0; i < optional_unvisited; i++) {
		limited += optional[i].members;
	}
	stats.held += limited;
	stats.budget_limited += limited;
	for (const Candidate &candidate : mandatory) {
		for (uint32_t m = candidate.index; m != UINT32_MAX; m = group_next[m]) {
			stats.unbuilt += r_actions[m] == RT_SCHEDULER_HOLD ? 1 : 0;
		}
	}
	for (const Candidate &candidate : optional) {
		if (!candidate.forced) {
			continue;
		}
		for (uint32_t m = candidate.index; m != UINT32_MAX; m = group_next[m]) {
			stats.overdue += r_actions[m] == RT_SCHEDULER_HOLD ? 1 : 0;
		}
	}

	cursor += stats.get_updated() - updated_before;
}
