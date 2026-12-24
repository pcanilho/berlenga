/**************************************************************************/
/*  test_render_raytracing_build_budget.cpp                               */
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

TEST_FORCE_LINK(test_render_raytracing_build_budget)

#ifdef RD_ENABLED

#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_build_budget.h"

namespace TestRenderRaytracingBuildBudget {

constexpr uint64_t MB = 1024 * 1024;

// 100 bytes a triangle, once measured.
static bool build(RTBuildMemoryBudget &r_budget, float p_distance, uint64_t p_triangles) {
	if (!r_budget.admit(p_distance, p_triangles)) {
		return false;
	}
	r_budget.add_created(p_triangles * 100, p_triangles);
	return true;
}

TEST_CASE("[RTBuildMemoryBudget] No limit admits everything") {
	RTBuildMemoryBudget budget;
	budget.begin_frame(1, 0);
	for (int i = 0; i < 100; i++) {
		CHECK(build(budget, float(i), 1000000));
	}
	CHECK(budget.get_waiting() == 0);
	CHECK(budget.get_waiting_bytes() == 0);
}

TEST_CASE("[RTBuildMemoryBudget] A frame stays near its limit, and what waits is built nearest first") {
	// 100 pieces of 10 MB, the farthest first in scene order, 50 MB a frame.
	constexpr uint32_t PIECES = 100;
	constexpr uint64_t TRIANGLES = 10 * MB / 100;
	RTBuildMemoryBudget budget;
	uint32_t built_at[PIECES] = {};
	uint32_t left = PIECES;
	uint32_t frame = 0;
	while (left > 0 && frame < 100) {
		frame++;
		budget.begin_frame(frame, 50 * MB);
		for (uint32_t i = PIECES; i-- > 0;) {
			if (built_at[i] == 0 && build(budget, 2.0f + 4.0f * i, TRIANGLES)) {
				built_at[i] = frame;
				left--;
			}
		}
		CHECK(budget.get_created() <= 60 * MB);
		CHECK(budget.get_waiting() == left);
	}
	CHECK(left == 0);
	CHECK(frame <= 30);
	// The first frame knows no distances yet. From the second on, nothing is built before something half as far.
	for (uint32_t near = 0; near < PIECES; near++) {
		for (uint32_t far = near * 2 + 4; far < PIECES; far++) {
			if (built_at[far] > 1) {
				CHECK_MESSAGE(built_at[near] <= built_at[far], vformat("Piece %d was built after piece %d.", near, far));
			}
		}
	}
}

TEST_CASE("[RTBuildMemoryBudget] What was expected is built nearest first in the same frame") {
	constexpr uint64_t TRIANGLES = 10 * MB / 100;
	RTBuildMemoryBudget budget;
	budget.begin_frame(1, 50 * MB);
	for (uint32_t i = 100; i-- > 0;) {
		budget.expect(2.0f + 4.0f * i, TRIANGLES);
	}
	budget.expected();
	CHECK(budget.get_waiting() == 0);
	uint32_t built = 0;
	for (uint32_t i = 100; i-- > 0;) {
		if (build(budget, 2.0f + 4.0f * i, TRIANGLES)) {
			CHECK(i < 8);
			built++;
		}
	}
	CHECK(built >= 3);
	CHECK(budget.get_waiting() == 100 - built);
}

TEST_CASE("[RTBuildMemoryBudget] A piece larger than the limit is built") {
	RTBuildMemoryBudget budget;
	bool built = false;
	for (uint32_t frame = 1; frame <= 3 && !built; frame++) {
		budget.begin_frame(frame, MB);
		built = build(budget, 10.0f, 1000000);
	}
	CHECK(built);
}

TEST_CASE("[RTBuildMemoryBudget] Views of a frame share the limit") {
	RTBuildMemoryBudget budget;
	budget.begin_frame(1, 10 * MB);
	CHECK(build(budget, 1.0f, 11 * MB / 100));
	budget.begin_frame(1, 10 * MB);
	CHECK_FALSE(build(budget, 1.0f, 1));
	budget.begin_frame(2, 10 * MB);
	CHECK(build(budget, 1.0f, 1));
}

TEST_CASE("[RTBuildMemoryBudget] Waiting pieces that went away don't hold the others back for good") {
	RTBuildMemoryBudget budget;
	budget.begin_frame(1, 10 * MB);
	CHECK(build(budget, 1.0f, 11 * MB / 100));
	CHECK_FALSE(build(budget, 1.0f, MB)); // Near, and gone next frame.
	budget.begin_frame(2, 10 * MB);
	CHECK_FALSE(build(budget, 1000.0f, 1000));
	budget.begin_frame(3, 10 * MB);
	CHECK(build(budget, 1000.0f, 1000));
}

TEST_CASE("[RTBuildMemoryBudget] No memory left stops the frame, not the next") {
	RTBuildMemoryBudget budget;
	budget.begin_frame(1, 0);
	CHECK(budget.admit(1.0f, 100));
	budget.set_exhausted();
	CHECK_FALSE(budget.admit(1.0f, 100));
	CHECK(budget.get_waiting() == 2);
	budget.begin_frame(2, 0);
	CHECK(budget.last_frame_exhausted());
	CHECK(budget.last_frame_waited());
	CHECK_FALSE(budget.admit(1.0f, 100)); // The one that failed is passed over,
	CHECK(budget.admit(1.0f, 100)); // the next has its turn.
	budget.begin_frame(3, 0);
	CHECK(budget.admit(1.0f, 100));
}

TEST_CASE("[RTBuildMemoryBudget] Pieces that fail each frame don't keep the others from their turn") {
	RTBuildMemoryBudget budget;
	bool built[6] = {};
	for (uint32_t frame = 1; frame <= 8; frame++) {
		budget.begin_frame(frame, 0);
		for (uint32_t i = 0; i < 6; i++) {
			if (built[i] || !budget.admit(1.0f, 100)) {
				continue;
			}
			if (i == 0 || i == 2) { // Never fit.
				budget.set_exhausted();
			} else {
				built[i] = true;
			}
		}
	}
	CHECK_FALSE(built[0]);
	CHECK(built[1]);
	CHECK_FALSE(built[2]);
	CHECK(built[3]);
	CHECK(built[4]);
	CHECK(built[5]);
}

TEST_CASE("[RTBuildMemoryBudget] One is built a frame beside moving geometry that takes the whole limit") {
	RTBuildMemoryBudget budget;
	uint32_t built = 0;
	for (uint32_t frame = 1; frame <= 4; frame++) {
		budget.begin_frame(frame, MB);
		budget.add_created(2 * MB);
		for (uint32_t i = built; i < 4; i++) {
			built += build(budget, 10.0f, 1000) ? 1 : 0;
		}
		CHECK(built == frame);
	}
}

TEST_CASE("[RTBuildMemoryBudget] Built only refuses without counting") {
	RTBuildMemoryBudget budget;
	budget.begin_frame(1, 0);
	budget.set_built_only(true);
	CHECK_FALSE(budget.admit(1.0f, 100));
	CHECK(budget.get_waiting() == 0);
	budget.set_built_only(false);
	CHECK(budget.admit(1.0f, 100));
}

} // namespace TestRenderRaytracingBuildBudget

#endif // RD_ENABLED
