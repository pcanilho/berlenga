/**************************************************************************/
/*  render_raytracing_build_budget.h                                      */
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

#include "core/math/math_funcs.h"
#include "core/typedefs.h"

#include <cstring>

// How much memory new ray tracing geometry (a BLAS at its size before compaction, and the buffers made for it) may take
// in one frame, nearest first (docs/ideas/pt-build-memory-budget.md). After a camera cut every structure in reach is new
// at once: without a limit they all take their full size in the same frame, before the first is compacted and before
// anything of the old view is freed.
//
// The path tracer walks its instances once, in scene order, so the nearest can't be picked as they come: what had to
// wait is counted by distance, and the next frame admits the distances that fit its limit. The first frame after a cut
// has no such count, so what is in reach is counted ahead of the walk (expect()).
class RTBuildMemoryBudget {
public:
	static constexpr uint32_t DISTANCES = 64; // Quarter octaves from 1 m to 65 km.

private:
	uint64_t frame = UINT64_MAX;
	uint64_t limit = 0; // 0: none.
	uint64_t created = 0;
	uint32_t waiting = 0;
	uint32_t last_distance = DISTANCES - 1; // The farthest distance admitted this frame, which may fit in part:
	uint64_t last_limit = 0; // what the nearer ones leave of the limit for it,
	uint64_t last_created = 0; // and what was made there.
	bool admitted_last = false;
	bool admitted_any = false;
	bool exhausted = false;
	bool was_exhausted = false;
	bool had_waiting = false;
	bool built_only = false;
	uint32_t passed_over = 0; // Asked first and refused, for what failed the frame before for want of memory:
	uint32_t pass_over = 0; // as many as this.
	uint64_t waiting_bytes[DISTANCES] = {};
	// Bytes a triangle takes before compaction, as measured on what was made: by driver and by build flags.
	double measured_bytes = 0.0;
	double measured_triangles = 0.0;

	static uint32_t _distance_index(float p_distance) {
		if (!(p_distance > 1.0f)) {
			return 0;
		}
		return MIN(uint32_t(MIN(Math::log2(p_distance) * 4.0f, float(DISTANCES))), DISTANCES - 1);
	}

	// Admits the distances whose waiting_bytes fit the limit, and starts the counts again.
	void _set_reach() {
		last_distance = DISTANCES - 1;
		last_limit = limit;
		uint64_t total = 0;
		for (uint32_t i = 0; i < DISTANCES; i++) {
			if (total + waiting_bytes[i] >= limit) {
				last_distance = i;
				last_limit = limit - total;
				break;
			}
			total += waiting_bytes[i];
		}
		memset(waiting_bytes, 0, sizeof(waiting_bytes));
	}

	void _count(float p_distance, uint64_t p_triangles, uint64_t p_buffer_bytes) {
		waiting_bytes[_distance_index(p_distance)] += uint64_t(double(p_triangles) * get_bytes_per_triangle()) + p_buffer_bytes;
	}

public:
	// p_limit: bytes, 0 for none. Every view of a frame shares its limit.
	void begin_frame(uint64_t p_frame, uint64_t p_limit) {
		if (p_frame == frame) {
			return;
		}
		frame = p_frame;
		limit = p_limit;
		last_created = 0;
		admitted_last = false;
		_set_reach();
		had_waiting = waiting > 0;
		// The one that failed asks first again, and would keep the others from their turn if it failed each time.
		pass_over = exhausted ? pass_over + (admitted_any ? 1 : 0) : 0;
		passed_over = 0;
		admitted_any = false;
		was_exhausted = exhausted;
		created = 0;
		waiting = 0;
		exhausted = false;
		built_only = false;
	}

	// Before the walk of a frame that nothing waited before: what it may ask for, then expected().
	void expect(float p_distance, uint64_t p_triangles) { _count(p_distance, p_triangles, 0); }
	void expected() { _set_reach(); }

	// Whether geometry of p_triangles may be made now, p_distance from the camera. When not, it is counted as waiting:
	// the caller leaves it out, or traces what it has in its place, and asks again next frame. The last one admitted may
	// pass the limit by its own size, so one larger than the limit is still made. One is always admitted, whatever
	// add_created() counted for what doesn't ask (moving geometry).
	bool admit(float p_distance, uint64_t p_triangles, uint64_t p_buffer_bytes = 0) {
		if (built_only) {
			return false;
		}
		const uint32_t index = _distance_index(p_distance);
		const bool in_reach = index < last_distance || (index == last_distance && last_created < last_limit);
		if (!exhausted && (limit == 0 || (in_reach && (created < limit || !admitted_any)))) {
			if (passed_over >= pass_over) {
				admitted_last = index == last_distance;
				admitted_any = true;
				return true;
			}
			passed_over++;
		}
		waiting++;
		_count(p_distance, p_triangles, p_buffer_bytes);
		return false;
	}

	// What was made: p_triangles 0 for a plain buffer.
	void add_created(uint64_t p_bytes, uint64_t p_triangles = 0) {
		created += p_bytes;
		last_created += admitted_last ? p_bytes : 0;
		if (p_triangles > 0) {
			// Follows a change of content within a few million triangles.
			static constexpr double KEEP_TRIANGLES = 4000000.0;
			if (measured_triangles > KEEP_TRIANGLES) {
				measured_bytes *= 0.5;
				measured_triangles *= 0.5;
			}
			measured_bytes += double(p_bytes);
			measured_triangles += double(p_triangles);
		}
	}

	// The device had no memory left: nothing more is made this frame, whatever the limit. Each further try would fail
	// too, and cost an error.
	void set_exhausted() {
		exhausted = true;
		waiting++;
	}
	// Something the limit doesn't hold back met is_exhausted(), or something already counted this frame asks again.
	void add_waiting() { waiting += built_only ? 0 : 1; }
	bool is_exhausted() const { return exhausted; }

	// While set, admit() refuses without counting: for surfaces whose group already waits.
	void set_built_only(bool p_built_only) { built_only = p_built_only; }

	uint32_t get_waiting() const { return waiting; }
	uint64_t get_waiting_bytes() const {
		uint64_t total = 0;
		for (uint32_t i = 0; i < DISTANCES; i++) {
			total += waiting_bytes[i];
		}
		return total;
	}
	uint64_t get_created() const { return created; }
	uint64_t get_limit() const { return limit; }
	// The distance everything nearer than was admitted at, in metres; infinite when nothing waited the frame before.
	float get_reach() const { return last_distance == DISTANCES - 1 ? float(Math::INF) : Math::pow(2.0f, float(last_distance + 1) * 0.25f); }
	double get_bytes_per_triangle() const { return measured_triangles >= 1000.0 ? measured_bytes / measured_triangles : 120.0; }
	// Of the frame before this one.
	bool last_frame_waited() const { return had_waiting; }
	bool last_frame_exhausted() const { return was_exhausted; }
};
