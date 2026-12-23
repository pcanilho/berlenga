/**************************************************************************/
/*  render_raytracing_scheduler.h                                         */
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

#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_visibility.h"

enum RTSchedulerAction : uint8_t {
	RT_SCHEDULER_HOLD,
	RT_SCHEDULER_REFIT,
	RT_SCHEDULER_REBUILD,
};

// Shared by every viewport scheduled in the same frame.
struct RTSchedulerBudgets {
	uint32_t max_operations = 2000;
	uint64_t build_triangles = 500000;
	uint64_t update_triangles = 1500000;
	uint32_t rebuild_interval_frames = 4; // Counted in updates of an item, phase-shifted per slot.
	uint32_t max_stale_frames = 30;
	// Above 0 (with dynamic BLAS compaction): items under RT_BLAS_UPDATE_AUTO are refitted instead of rebuilt every
	// rebuild_interval_frames, until their bounds' surface area exceeds this many times the area at their last
	// rebuild. A rebuild needs full storage again, so periodic rebuilds would undo the compaction. Refitted bounds
	// only grow looser with deformation; the surface area stands for the traversal cost (SAH). The bounds are the
	// item's AABB and, once read back, the bounds measured on the captured points (see apply_measured_area).
	float refit_area_ratio = 0.0f;
	// Rebuild-only items larger than build_triangles, in view: how many pixels they may lag behind before their next
	// rebuild (see _oversized_rebuild_due).
	float max_lag_pixels = 1.0f;
};

// Which update of which item a GPU bounds measurement belongs to (RTDynamicScheduler::get_measure_tag).
struct RTSchedulerMeasureTag {
	uint32_t slot = UINT32_MAX; // UINT32_MAX: not measured.
	uint32_t build_serial = 0;
	uint8_t gen = 0;
	bool rebuilt = false; // Measured on the points the item was rebuilt on.
};

struct RTSchedulerStats {
	uint32_t builds = 0;
	uint32_t refits = 0;
	uint64_t build_triangles = 0;
	uint64_t refit_triangles = 0;
	uint32_t held = 0;
	uint32_t budget_limited = 0; // Subset of held.
	uint32_t invisible = 0; // Subset of held.
	// Subsets of budget_limited. unbuilt: items that need a build (new, or their geometry's layout changed) and were
	// held, so they trace their old geometry or none: the view is not ready (RENDERING_NOT_READY_RT_STALE_GEOMETRY).
	// overdue: items past dynamic_max_stale_frames, or moved past their own bounds, held anyway: the budgets cannot
	// keep every moving item within the staleness bound, which a budget warning reports.
	uint32_t unbuilt = 0;
	uint32_t overdue = 0;
	uint32_t measured_rebuilds = 0; // Subset of builds: rebuilt as their measured bounds grew (their AABB didn't).
	uint32_t oversized_builds = 0; // Subset of builds: rebuild-only items larger than the build budget, at most one a frame besides those that had none; their triangles are not in build_triangles.
	uint32_t every_frame = 0; // Updated outside the budgets (RTSchedulerItem::every_frame); not in builds or refits.

	uint32_t get_updated() const { return builds + refits; }
};

// Picks REBUILD / REFIT / HOLD for every dynamic item under the per-frame budgets, ranked by an RTVisibilityEstimator.
class RTDynamicScheduler {
	RTSchedulerBudgets budgets;
	RTSchedulerStats stats;
	uint64_t frame = 0;

	// Indexed by RTSchedulerItem::slot; slot_gen 0 means no history.
	LocalVector<uint8_t> slot_gen;
	LocalVector<uint64_t> slot_last_update;
	LocalVector<uint16_t> slot_rebuild_countdown;
	LocalVector<Vector3> slot_last_center;
	LocalVector<Vector3> slot_last_size;
	LocalVector<double> slot_last_travel;
	LocalVector<float> slot_build_area; // Bounds' surface area at the last rebuild.
	// Measured bounds (apply_measured_area): bumped on every rebuild, so late measurements of older builds are dropped.
	LocalVector<uint32_t> slot_build_serial;
	LocalVector<float> slot_measured_build_area; // Of the points of the last rebuild; negative until read back.
	LocalVector<float> slot_measured_area; // Of the latest refit's points read back since; negative until then.

	HashMap<uint32_t, uint32_t> viewport_cursor;

	struct Candidate {
		float score = 0.0f;
		uint32_t order = 0;
		uint32_t index = 0; // The item, or the first member of its group.
		uint32_t members = 0;
		uint64_t triangles = 0; // Of all members.
		bool forced = false;
	};
	// Per item: the next member of its group (UINT32_MAX: last or ungrouped), and whether an earlier member leads it.
	LocalVector<uint32_t> group_next;
	LocalVector<uint8_t> group_follower;
	HashMap<uint32_t, uint32_t> group_tail;
	bool admit_all = false; // While a group admitted whole takes its members' actions.
	LocalVector<Candidate> mandatory;
	LocalVector<Candidate> optional;
	void _ensure_slot(uint32_t p_slot);
	bool _has_history(const RTSchedulerItem &p_item) const;
	bool _try_rebuild(const RTSchedulerItem &p_item, bool p_ignore_triangle_budget, bool p_needed = false);
	bool _try_refit(const RTSchedulerItem &p_item);
	bool _is_oversized_rebuild(const RTSchedulerItem &p_item) const;
	bool _is_still(const RTSchedulerItem &p_item) const;
	float _lag_pixels(const RTSchedulerItem &p_item, const RTSchedulerFrameContext &p_frame) const;
	bool _oversized_rebuild_due(const RTSchedulerItem &p_item, const RTSchedulerFrameContext &p_frame) const;
	bool _bounds_grew(const RTSchedulerItem &p_item, bool &r_measured) const;
	RTSchedulerAction _try_update(const RTSchedulerItem &p_item, uint32_t p_interval);
	void _record(const RTSchedulerItem &p_item, uint16_t p_rebuild_countdown, bool p_rebuilt);

public:
	void set_budgets(const RTSchedulerBudgets &p_budgets) { budgets = p_budgets; }
	const RTSchedulerBudgets &get_budgets() const { return budgets; }

	void begin_frame(uint64_t p_frame);
	const RTSchedulerStats &get_stats() const { return stats; }

	// Budgets consumed here are no longer available to later viewports of the same frame.
	void schedule(RTVisibilityEstimator &p_estimator, const RTSchedulerFrameContext &p_frame, const LocalVector<RTSchedulerItem> &p_items, LocalVector<RTSchedulerAction> &r_actions);

	// Returns UINT32_MAX without history for this generation.
	uint32_t get_frames_since_update(uint32_t p_slot, uint8_t p_gen) const;

	// For an item scheduled this frame with p_action: the tag its capture's measured bounds are reported under. Only
	// RT_BLAS_UPDATE_AUTO items refitted by bounds (refit_area_ratio above 0) are measured; others get slot UINT32_MAX.
	RTSchedulerMeasureTag get_measure_tag(const RTSchedulerItem &p_item, RTSchedulerAction p_action) const;
	// Bounds' surface area of the points captured for p_tag's update. Dropped when the slot changed owner or was
	// rebuilt since.
	void apply_measured_area(const RTSchedulerMeasureTag &p_tag, float p_area);
};
