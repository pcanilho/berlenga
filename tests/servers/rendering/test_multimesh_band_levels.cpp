/**************************************************************************/
/*  test_multimesh_band_levels.cpp                                        */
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

TEST_FORCE_LINK(test_multimesh_band_levels)

#include "servers/rendering/renderer_rd/multimesh_cull_job_rd.h"

namespace TestMultiMeshBandLevels {

// A chain of p_count levels past the full mesh, each half the triangles of the last and starting twice as far, from 1.
static MultiMeshBandLevels halving_chain(uint32_t p_count, float p_far) {
	MultiMeshBandLevels levels;
	levels.first = 0;
	levels.last = p_count;
	for (uint32_t l = 0; l <= p_count; l++) {
		levels.triangles[l] = 1u << (p_count - l);
		levels.usable[l] = true;
	}
	levels.add_view(0, p_count, p_far, [](uint32_t p_level) { return float(1u << (p_level - 1)); });
	return levels;
}

TEST_CASE("[MultiMeshBandLevels] A chain that fits keeps every level, in order") {
	MultiMeshBandLevels levels = halving_chain(7, 1000.0f);
	const uint32_t picked = levels.pick(8);
	CHECK(picked == 0xFE);
	CHECK(multimesh_band_count(picked) == 8);
	for (uint32_t b = 0; b < 8; b++) {
		CHECK(multimesh_band_lod(0, picked, b) == b);
	}
}

TEST_CASE("[MultiMeshBandLevels] A longer chain keeps the level most of the ground needs") {
	MultiMeshBandLevels levels = halving_chain(12, 1.0e5f);
	const uint32_t picked = levels.pick(8);
	CHECK(multimesh_band_count(picked) == 8);
	CHECK((picked & (1u << 12)) != 0); // Nearly all of the ground lies past its start.
	CHECK((picked & 1u) == 0); // Band 0's own level is not among them.
	uint32_t before = 0;
	for (uint32_t b = 1; b < 8; b++) {
		const uint32_t level = multimesh_band_lod(0, picked, b);
		CHECK(level > before);
		before = level;
	}
}

TEST_CASE("[MultiMeshBandLevels] A level no record reaches goes first, and one left out by the view is never picked") {
	MultiMeshBandLevels levels;
	levels.first = 2;
	levels.last = 5;
	const uint32_t triangles[6] = { 0, 0, 100, 90, 50, 10 };
	for (uint32_t l = 2; l <= 5; l++) {
		levels.triangles[l] = triangles[l];
		levels.usable[l] = l != 3; // A shadow-only level in a camera's view.
	}
	levels.add_view(2, 5, 20.0f, [](uint32_t p_level) { return p_level == 5 ? 30.0f : 10.0f; });
	CHECK(levels.pick(2) == (1u << 4));
}

TEST_CASE("[MultiMeshBandLevels] The first level that draws nothing is never left out, a second one goes first") {
	MultiMeshBandLevels levels = halving_chain(12, 100.0f);
	levels.triangles[11] = 0.0; // Hardly any ground, so nothing is saved by it: without the rule it would go.
	levels.triangles[12] = 0.0;
	const uint32_t picked = levels.pick(8);
	CHECK(multimesh_band_count(picked) == 8);
	CHECK((picked & (1u << 11)) != 0);
	CHECK((picked & (1u << 12)) == 0);
}

} // namespace TestMultiMeshBandLevels
