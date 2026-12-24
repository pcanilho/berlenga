/**************************************************************************/
/*  test_shadow_turns.cpp                                                 */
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

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shadow_turns)

#include "core/math/random_pcg.h"
#include "servers/rendering/storage/shadow_turns.h"

namespace TestShadowTurns {

// A scene: what each of two frames in a row costs without cascades, what each cascade does, and the GPU's results two frames late.
struct Scene {
	ShadowTurns turns;
	float even = 14.0f;
	float odd = 17.2f; // The clouds' rays.
	float cascades[3] = { 1.4f, 1.6f, 1.0f };
	float drift = 0.0f; // Milliseconds a frame.
	bool all = false; // Every cascade every frame, as while the camera turns.
	uint64_t frame = 0;
	RandomPCG random = RandomPCG(11);
	float late[2] = {};

	Scene() {
		setup(4);
	}

	void setup(int p_far) {
		const int intervals[3] = { 2, p_far, p_far };
		const int first[3] = { 0, 1, p_far == 4 ? 3 : 1 };
		turns.set_cascades(3, intervals, first);
	}

	// The longest of the last four frames' costs, without noise.
	float run(int p_frames) {
		float last[4] = {};
		for (int i = 0; i < p_frames; i++, frame++) {
			uint32_t drawn = 0;
			float msec = (frame & 1 ? odd : even) + drift * i;
			for (int c = 0; c < 3; c++) {
				if (all || turns.is_due(c, frame)) {
					drawn |= 1 << c;
					msec += cascades[c];
				}
			}
			last[frame & 3] = msec;
			turns.frame_drawn(frame, drawn);
			if (frame >= 2) {
				turns.frame_timed(frame - 2, late[frame & 1]);
			}
			const float hitch = random.randf() < 0.02f ? 30.0f : 0.0f;
			late[frame & 1] = msec + random.randfn(0.0f, 0.4f) + hitch;
		}
		return MAX(MAX(last[0], last[1]), MAX(last[2], last[3]));
	}
};

TEST_CASE("[ShadowTurns] The cascades go to the frames with room, by their measured cost") {
	Scene scene;
	CHECK(scene.run(4) == doctest::Approx(18.8f)); // The clouds and a far cascade in one frame.
	const float most = scene.run(400);
	REQUIRE(scene.turns.is_measured());
	CHECK_FALSE(scene.turns.is_trying());
	CHECK(most < 17.3f);
	for (int c = 0; c < 3; c++) {
		CHECK(scene.turns.get_cascade_msec(c) == doctest::Approx(scene.cascades[c]).epsilon(0.25));
		CHECK((scene.turns.get_turn(c) & 1) == 0);
	}
	CHECK(scene.turns.get_turn(1) != scene.turns.get_turn(2));
}

TEST_CASE("[ShadowTurns] Costs that change are measured again") {
	Scene scene;
	scene.run(400);
	// The clouds are gone, and the cascades dearer: no frame has more room than another.
	scene.odd = 14.0f;
	scene.cascades[0] = 5.0f;
	scene.cascades[1] = 4.0f;
	scene.cascades[2] = 3.0f;
	scene.run(1500);
	CHECK(scene.run(8) == doctest::Approx(19.0f));
}

TEST_CASE("[ShadowTurns] Level frames are left alone") {
	Scene scene;
	scene.odd = 14.1f;
	scene.cascades[1] = scene.cascades[2] = 1.4f;
	for (int i = 0; i < 2000; i++) {
		scene.run(1);
		REQUIRE_FALSE(scene.turns.is_trying());
	}
	CHECK_FALSE(scene.turns.is_measured());
}

TEST_CASE("[ShadowTurns] A camera that moves") {
	Scene scene;
	scene.drift = 0.02f; // 1.2 ms a second.
	scene.run(200);
	for (int c = 0; c < 3; c++) {
		CHECK((scene.turns.get_turn(c) & 1) == 0);
	}

	// Nothing can be told while every cascade is drawn in every frame, and nothing changes.
	Scene turning;
	turning.all = true;
	turning.run(3000);
	CHECK_FALSE(turning.turns.is_measured());
	CHECK(turning.turns.get_turn(0) == 0);
	CHECK(turning.turns.get_turn(1) == 1);
	turning.all = false;
	turning.run(ShadowTurns::REST_MAX + 200);
	CHECK(turning.run(8) < 17.3f);
}

TEST_CASE("[ShadowTurns] Another interval keeps the costs") {
	Scene scene;
	scene.run(400);
	scene.setup(2);
	REQUIRE(scene.turns.is_measured());
	CHECK(scene.run(8) < 18.1f); // All three in the even frames: 14 + 4.
	CHECK_FALSE(scene.turns.is_trying());
}

} // namespace TestShadowTurns
