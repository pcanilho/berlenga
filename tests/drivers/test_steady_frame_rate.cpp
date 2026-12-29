/**************************************************************************/
/*  test_steady_frame_rate.cpp                                            */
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

TEST_FORCE_LINK(test_steady_frame_rate)

#include "drivers/apple_embedded/steady_frame_rate.h"

namespace TestSteadyFrameRate {

// A phone's screen: a frame is shown at the first step of 1/240 s after its work is done, but not before the one ahead of it
// has been up for the shortest time allowed.
struct Phone {
	SteadyFrameRate rate;
	double now = 100.0;
	double shown = 100.0;
	double gpu_free = 100.0;
	int changes = 0;
	int drawn = 0;
	double spike = 0.0; // Every eighth frame takes this much longer on the GPU, which the frame before it can't know.
	double hurry = 1.0; // How much longer the GPU's work measures at 60 and above.
	double kept_busy = 0.0; // The share of the time the system keeps the GPU busy, by lowering its clock. 0: always the full clock.
	double clock = 1.0;
	double clock_set = 100.0;
	double busy = 0.0; // Since then.

	Phone(float p_fastest = 120.0f, int p_max_fps = 0) {
		rate.set_rates(SteadyFrameRate::get_even_rates(p_fastest, true, p_max_fps));
	}

	void run(double p_seconds, double p_cpu, double p_gpu, double p_step = 1.0 / 240.0, double p_fastest = 1.0 / 120.0) {
		const double end = now + p_seconds;
		while (now < end) {
			rate.frame_begin(now);
			const double gpu_time = p_gpu * (rate.get_rate() >= 60.0f ? hurry : 1.0) / clock;
			const double gpu_start = MAX(now + p_cpu, gpu_free);
			gpu_free = gpu_start + gpu_time + (++drawn % 8 == 0 ? spike : 0.0);
			busy += gpu_free - gpu_start;
			if (kept_busy > 0.0 && now - clock_set > 0.1) {
				clock = CLAMP(clock * MIN(busy / (now - clock_set), 1.2) / kept_busy, 0.35, 1.0);
				clock_set = now;
				busy = 0.0;
			}
			const double ready = MAX(gpu_free, shown + MAX(p_fastest, rate.get_minimum_duration()) - 0.0001);
			shown = Math::ceil(ready / p_step - 0.001) * p_step;
			rate.add_gpu_time(gpu_start, gpu_free);
			rate.add_presented(shown);
			// One frame ahead of the screen: the next begins while this one is drawn.
			const double next = MAX(now + p_cpu, shown - p_gpu - p_cpu);
			rate.add_wait(next - now - p_cpu);
			now = next;
			changes += rate.frame_end(now) ? 1 : 0;
		}
	}
};

TEST_CASE("[SteadyFrameRate] The rates a screen shows evenly") {
	LocalVector<float> iphone = SteadyFrameRate::get_even_rates(120.0f, true, 0);
	REQUIRE(iphone.size() == 6);
	CHECK(iphone[0] == 120.0f);
	CHECK(iphone[1] == 80.0f);
	CHECK(iphone[2] == 60.0f);
	CHECK(iphone[3] == 48.0f);
	CHECK(iphone[4] == 40.0f);
	CHECK(iphone[5] == 30.0f);

	LocalVector<float> ipad = SteadyFrameRate::get_even_rates(120.0f, false, 0);
	REQUIRE(ipad.size() == 4);
	CHECK(ipad[1] == 60.0f);
	CHECK(ipad[2] == 40.0f);

	LocalVector<float> older = SteadyFrameRate::get_even_rates(60.0f, true, 0);
	REQUIRE(older.size() == 2);
	CHECK(older[1] == 30.0f);

	LocalVector<float> capped = SteadyFrameRate::get_even_rates(120.0f, true, 50);
	REQUIRE(capped.size() == 4);
	CHECK(capped[0] == 50.0f);
	CHECK(capped[1] == 48.0f);

	CHECK(SteadyFrameRate::get_even_rates(120.0f, true, 20).size() == 1);
}

TEST_CASE("[SteadyFrameRate] A light project stays at the fastest rate") {
	Phone phone;
	phone.run(30.0, 0.003, 0.005);
	CHECK(phone.rate.get_rate() == 120.0f);
	CHECK(phone.changes == 0);
	CHECK(phone.rate.get_minimum_duration() == 0.0);
}

TEST_CASE("[SteadyFrameRate] A heavy project settles on one it can hold, and stays") {
	Phone phone;
	phone.run(4.0, 0.004, 0.014);
	CHECK(phone.rate.get_rate() == 60.0f);
	const int shown_before = phone.drawn;
	phone.run(300.0, 0.004, 0.014);
	CHECK(phone.rate.get_rate() == 60.0f);
	// 80 is tried now and then, for less than a second: a dozen times in five minutes.
	CHECK(phone.changes <= 27);
	CHECK(phone.drawn - shown_before < 300 * 61);
}

TEST_CASE("[SteadyFrameRate] A GPU slowed down because it has time left doesn't hold the rate down") {
	for (double kept_busy : { 0.7, 0.8, 0.9 }) {
		Phone phone;
		phone.kept_busy = kept_busy;
		phone.run(10.0, 0.004, 0.006);
		CHECK(phone.rate.get_rate() == 120.0f);
		phone.run(8.0, 0.0055, 0.0115); // A heavy part of the level.
		CHECK(phone.rate.get_rate() <= 80.0f);
		phone.run(6.0, 0.004, 0.006);
		CHECK(phone.rate.get_rate() == 120.0f);
		const int changes = phone.changes;
		phone.run(60.0, 0.004, 0.006);
		CHECK(phone.changes == changes);
	}
}

TEST_CASE("[SteadyFrameRate] No faster rate is tried that the processor can't hold") {
	Phone phone;
	phone.run(5.0, 0.010, 0.010);
	CHECK(phone.rate.get_rate() == 80.0f);
	phone.run(120.0, 0.010, 0.010);
	CHECK(phone.changes == 1);
}

TEST_CASE("[SteadyFrameRate] Back up when the work gets lighter") {
	Phone phone;
	phone.run(4.0, 0.004, 0.014);
	CHECK(phone.rate.get_rate() == 60.0f);
	phone.run(6.0, 0.003, 0.005);
	CHECK(phone.rate.get_rate() == 120.0f);
}

TEST_CASE("[SteadyFrameRate] A screen held at 60 by the system is not asked for more every few seconds") {
	Phone phone;
	phone.run(120.0, 0.002, 0.003, 1.0 / 60.0, 1.0 / 60.0);
	CHECK(phone.rate.get_rate() <= 80.0f);
	CHECK(phone.changes <= 18);
}

// On average its work fits 60 frames a second, but one frame in eight doesn't: 60 is tried, and fails, again and again.
TEST_CASE("[SteadyFrameRate] A rate that keeps failing is tried less and less often") {
	Phone phone;
	phone.spike = 0.019;
	phone.run(300.0, 0.002, 0.010);
	CHECK(phone.rate.get_rate() < 60.0f);
	CHECK(phone.changes >= 9);
	CHECK(phone.changes <= 30);
}

TEST_CASE("[SteadyFrameRate] A failed try that measures more work doesn't make the scene look lighter after it") {
	for (double hurry : { 1.25, 1.5, 1.75, 2.0 }) {
		Phone phone;
		phone.spike = 0.019;
		phone.hurry = hurry;
		phone.run(300.0, 0.002, 0.010);
		CHECK(phone.rate.get_rate() < 60.0f);
		CHECK(phone.changes <= 30);
	}
}

TEST_CASE("[SteadyFrameRate] A cut to a much lighter scene doesn't wait for the next try") {
	for (int i = 0; i < 60; i++) { // Wherever in the wait the cut falls.
		Phone phone;
		phone.spike = 0.019;
		phone.run(120.0 + i, 0.002, 0.010);
		phone.spike = 0.0;
		phone.run(5.0, 0.002, 0.005);
		CHECK(phone.rate.get_rate() >= 80.0f);
	}
}

TEST_CASE("[SteadyFrameRate] Pauses and single late frames change nothing") {
	Phone phone;
	for (int i = 0; i < 10; i++) {
		phone.run(1.5, 0.003, 0.005);
		phone.now += 3.0;
		phone.shown = phone.now;
		phone.run(1.5, 0.003, 0.005);
		phone.run(0.02, 0.003, 0.02);
	}
	CHECK(phone.rate.get_rate() == 120.0f);
}

TEST_CASE("[SteadyFrameRate] Never above the project's maximum") {
	Phone phone(120.0f, 60);
	phone.run(10.0, 0.002, 0.003, 1.0 / 240.0, 1.0 / 60.0);
	CHECK(phone.rate.get_rate() == 60.0f);
	CHECK(phone.rate.get_minimum_duration() == 0.0);
}

} // namespace TestSteadyFrameRate
