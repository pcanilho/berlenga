/**************************************************************************/
/*  test_haptics.cpp                                                      */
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

TEST_FORCE_LINK(test_haptics)

#include "core/input/haptic_pattern.h"
#include "core/input/haptics.h"

namespace TestHaptics {

static Haptics::AndroidDeviceInfo _pixel_like() {
	Haptics::AndroidDeviceInfo info;
	info.has_vibrator = true;
	info.amplitude_control = true;
	info.sdk = 35;
	for (int p = Haptics::PRIMITIVE_CLICK; p < Haptics::PRIMITIVE_MAX; p++) {
		info.primitive_mask |= 1u << p;
		info.primitive_duration_ms[p] = 10;
	}
	return info;
}

TEST_CASE("[HapticPattern] AHAP round trip") {
	const String ahap = R"({
		"Version": 1.0,
		"Pattern": [
			{ "Event": { "Time": 0.0, "EventType": "HapticTransient",
				"EventParameters": [ { "ParameterID": "HapticIntensity", "ParameterValue": 0.8 },
					{ "ParameterID": "HapticSharpness", "ParameterValue": 0.4 } ] } },
			{ "Event": { "Time": 0.1, "EventType": "HapticContinuous", "EventDuration": 0.5,
				"EventParameters": [ { "ParameterID": "HapticIntensity", "ParameterValue": 0.6 },
					{ "ParameterID": "AttackTime", "ParameterValue": 0.2 },
					{ "ParameterID": "Sustained", "ParameterValue": 0 } ] } },
			{ "Event": { "Time": 0.2, "EventType": "AudioCustom", "EventWaveformPath": "x.caf" } },
			{ "ParameterCurve": { "ParameterID": "HapticIntensityControl", "Time": 0.1,
				"ParameterCurveControlPoints": [ { "Time": 0.0, "ParameterValue": 1.0 },
					{ "Time": 0.5, "ParameterValue": 0.0 } ] } }
		]
	})";
	ERR_PRINT_OFF;
	Ref<HapticPattern> p = HapticPattern::create_from_ahap(ahap);
	ERR_PRINT_ON;
	REQUIRE(p.is_valid());
	CHECK(p->get_event_count() == 2); // The audio event is skipped.
	CHECK(p->get_event_type(0) == HapticPattern::EVENT_TRANSIENT);
	CHECK(p->get_event_intensity(0) == doctest::Approx(0.8));
	CHECK(p->get_event_sharpness(0) == doctest::Approx(0.4));
	CHECK(p->get_event_type(1) == HapticPattern::EVENT_CONTINUOUS);
	CHECK(p->get_event_duration(1) == doctest::Approx(0.5));
	CHECK(p->get_event_attack(1) == doctest::Approx(0.2));
	CHECK_FALSE(p->is_event_sustained(1));
	CHECK(p->get_length() == doctest::Approx(0.6));
	// Curve starts at 0.1 s: 1.0 there, 0.5 halfway, 0.0 at 0.6 s, held flat outside.
	CHECK(p->sample_intensity_scale(0.0) == doctest::Approx(1.0));
	CHECK(p->sample_intensity_scale(0.35) == doctest::Approx(0.5));
	CHECK(p->sample_intensity_scale(1.0) == doctest::Approx(0.0));

	Ref<HapticPattern> q = HapticPattern::create_from_ahap(p->to_ahap());
	REQUIRE(q.is_valid());
	CHECK(q->get_event_count() == 2);
	CHECK(q->get_event_duration(1) == doctest::Approx(0.5));
	CHECK(q->get_intensity_curve() == p->get_intensity_curve());
	CHECK_FALSE(q->is_event_sustained(1));
}

TEST_CASE("[HapticPattern] Dynamic parameters become steps") {
	const String ahap = R"({ "Pattern": [
		{ "Parameter": { "ParameterID": "HapticIntensityControl", "Time": 0.0, "ParameterValue": 1.0 } },
		{ "Parameter": { "ParameterID": "HapticIntensityControl", "Time": 0.2, "ParameterValue": 0.25 } }
	] })";
	Ref<HapticPattern> p = HapticPattern::create_from_ahap(ahap);
	REQUIRE(p.is_valid());
	CHECK(p->sample_intensity_scale(0.19) == doctest::Approx(1.0));
	CHECK(p->sample_intensity_scale(0.2) == doctest::Approx(0.25));
	CHECK(p->sample_intensity_scale(0.5) == doctest::Approx(0.25));
}

TEST_CASE("[HapticPattern] Bad AHAP is rejected") {
	ERR_PRINT_OFF;
	CHECK(HapticPattern::create_from_ahap("{").is_null());
	CHECK(HapticPattern::create_from_ahap("{\"Version\": 1}").is_null());
	ERR_PRINT_ON;
}

TEST_CASE("[HapticPattern] Values are clamped") {
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(-1.0, HapticPattern::EVENT_CONTINUOUS, 99.0, 2.0, -1.0);
	CHECK(p->get_event_time(0) == doctest::Approx(0.0));
	CHECK(p->get_event_duration(0) == doctest::Approx(HapticPattern::MAX_CONTINUOUS_DURATION));
	CHECK(p->get_event_intensity(0) == doctest::Approx(1.0));
	CHECK(p->get_event_sharpness(0) == doctest::Approx(0.0));
}

TEST_CASE("[Haptics] Android: transients become a composition with primitives by feel") {
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.0, HapticPattern::EVENT_TRANSIENT, 0.0, 0.9, 0.9); // Sharp, strong: click.
	p->add_event(0.1, HapticPattern::EVENT_TRANSIENT, 0.0, 0.2, 0.9); // Sharp, light: tick.
	p->add_event(0.3, HapticPattern::EVENT_TRANSIENT, 0.0, 1.0, 0.1); // Soft, strong: thud.
	p->add_event(0.5, HapticPattern::EVENT_TRANSIENT, 0.0, 0.3, 0.1); // Soft, light: low tick.

	const Haptics::AndroidPlan plan = Haptics::translate_for_android(**p, 1.0f, _pixel_like());
	REQUIRE(plan.kind == Haptics::AndroidPlan::KIND_COMPOSITION);
	REQUIRE(plan.primitives.size() == 4);
	CHECK(plan.primitives[0] == Haptics::PRIMITIVE_CLICK);
	CHECK(plan.primitives[1] == Haptics::PRIMITIVE_TICK);
	CHECK(plan.primitives[2] == Haptics::PRIMITIVE_THUD);
	CHECK(plan.primitives[3] == Haptics::PRIMITIVE_LOW_TICK);
	// Delays count from the end of the previous 10 ms primitive.
	CHECK(plan.delays_ms[0] == 0);
	CHECK(plan.delays_ms[1] == 90);
	CHECK(plan.delays_ms[2] == 190);
	CHECK(plan.delays_ms[3] == 190);
	CHECK(plan.scales[0] == doctest::Approx(0.9));
}

TEST_CASE("[Haptics] Android: missing primitives fall back along the chain") {
	Haptics::AndroidDeviceInfo info = _pixel_like();
	info.primitive_mask = 1u << Haptics::PRIMITIVE_CLICK; // Only CLICK.
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.0, HapticPattern::EVENT_TRANSIENT, 0.0, 1.0, 0.1);
	const Haptics::AndroidPlan plan = Haptics::translate_for_android(**p, 1.0f, info);
	REQUIRE(plan.kind == Haptics::AndroidPlan::KIND_COMPOSITION);
	CHECK(plan.primitives[0] == Haptics::PRIMITIVE_CLICK);
}

TEST_CASE("[Haptics] Android: continuous events use an envelope on API 36") {
	Haptics::AndroidDeviceInfo info = _pixel_like();
	info.sdk = 36;
	info.envelopes = true;
	info.envelope_min_point_ms = 10;
	info.envelope_max_point_ms = 1000;
	info.envelope_max_points = 64;
	info.envelope_max_duration_ms = 5000;
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.0, HapticPattern::EVENT_CONTINUOUS, 0.2, 0.5, 0.3);
	p->add_event(0.3, HapticPattern::EVENT_TRANSIENT, 0.0, 1.0, 0.9);

	const Haptics::AndroidPlan plan = Haptics::translate_for_android(**p, 1.0f, info);
	REQUIRE(plan.kind == Haptics::AndroidPlan::KIND_ENVELOPE);
	CHECK(plan.initial_sharpness == doctest::Approx(0.3));
	// Ramp up 10, hold 190, ramp down 10, hold zero 90, transient up 10, down 10.
	REQUIRE(plan.durations_ms.size() == 6);
	CHECK(plan.durations_ms[0] == 10);
	CHECK(plan.intensities[0] == doctest::Approx(0.5));
	CHECK(plan.durations_ms[1] == 190);
	CHECK(plan.intensities[2] == doctest::Approx(0.0));
	CHECK(plan.durations_ms[3] == 90);
	CHECK(plan.intensities[4] == doctest::Approx(1.0));
	CHECK(plan.sharpnesses[4] == doctest::Approx(0.9));
	CHECK(plan.intensities[5] == doctest::Approx(0.0));
	int total = 0;
	for (int i = 0; i < plan.durations_ms.size(); i++) {
		total += plan.durations_ms[i];
	}
	CHECK(total == 320);
}

TEST_CASE("[Haptics] Android: envelopes too detailed for the device fall back to a waveform") {
	Haptics::AndroidDeviceInfo info = _pixel_like();
	info.sdk = 36;
	info.envelopes = true;
	info.envelope_min_point_ms = 10;
	info.envelope_max_points = 2;
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.0, HapticPattern::EVENT_CONTINUOUS, 0.2, 0.5, 0.3);
	const Haptics::AndroidPlan plan = Haptics::translate_for_android(**p, 1.0f, info);
	CHECK(plan.kind == Haptics::AndroidPlan::KIND_WAVEFORM);
}

TEST_CASE("[Haptics] Android: amplitude waveform and curve steps") {
	Haptics::AndroidDeviceInfo info;
	info.has_vibrator = true;
	info.amplitude_control = true;
	info.sdk = 29;
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.0, HapticPattern::EVENT_TRANSIENT, 0.0, 1.0, 0.5);
	p->add_event(0.1, HapticPattern::EVENT_CONTINUOUS, 0.1, 1.0, 0.5);

	Haptics::AndroidPlan plan = Haptics::translate_for_android(**p, 0.5f, info);
	REQUIRE(plan.kind == Haptics::AndroidPlan::KIND_WAVEFORM);
	CHECK_FALSE(plan.on_off);
	REQUIRE(plan.timings_ms.size() == 3);
	CHECK(plan.timings_ms[0] == Haptics::TRANSIENT_PULSE_MS);
	CHECK(plan.amplitudes[0] == 128); // 0.5 master scale.
	CHECK(plan.timings_ms[1] == 100 - Haptics::TRANSIENT_PULSE_MS);
	CHECK(plan.amplitudes[1] == 0);
	CHECK(plan.timings_ms[2] == 100);

	// A falling intensity curve over the continuous event is cut into 20 ms steps.
	PackedVector2Array curve;
	curve.push_back(Vector2(0.1, 1.0));
	curve.push_back(Vector2(0.2, 0.0));
	p->set_intensity_curve(curve);
	plan = Haptics::translate_for_android(**p, 1.0f, info);
	REQUIRE(plan.kind == Haptics::AndroidPlan::KIND_WAVEFORM);
	CHECK(plan.timings_ms.size() == 2 + 5);
	CHECK(plan.amplitudes[2] > plan.amplitudes[6]);
}

TEST_CASE("[Haptics] Android: on/off waveform without amplitude control, nothing without a vibrator") {
	Haptics::AndroidDeviceInfo info;
	info.has_vibrator = true;
	info.sdk = 30;
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.05, HapticPattern::EVENT_TRANSIENT, 0.0, 0.3, 0.5);
	Haptics::AndroidPlan plan = Haptics::translate_for_android(**p, 1.0f, info);
	REQUIRE(plan.kind == Haptics::AndroidPlan::KIND_WAVEFORM);
	CHECK(plan.on_off);
	REQUIRE(plan.timings_ms.size() == 2);
	CHECK(plan.timings_ms[0] == 50);
	CHECK(plan.amplitudes[0] == 0);
	CHECK(plan.timings_ms[1] == Haptics::TRANSIENT_PULSE_ON_OFF_MS);
	CHECK(plan.amplitudes[1] == 255);

	info.has_vibrator = false;
	plan = Haptics::translate_for_android(**p, 1.0f, info);
	CHECK(plan.kind == Haptics::AndroidPlan::KIND_NONE);
	CHECK(Haptics::translate_for_android(**p, 0.0f, _pixel_like()).kind == Haptics::AndroidPlan::KIND_NONE);
}

TEST_CASE("[Haptics] Web: vibrate and pause timings start with vibrate") {
	Ref<HapticPattern> p;
	p.instantiate();
	p->add_event(0.05, HapticPattern::EVENT_TRANSIENT, 0.0, 1.0, 0.5);
	p->add_event(0.1, HapticPattern::EVENT_CONTINUOUS, 0.2, 1.0, 0.5);
	const PackedInt32Array t = Haptics::translate_for_web(**p, 1.0f);
	REQUIRE(t.size() == 5);
	CHECK(t[0] == 0);
	CHECK(t[1] == 50);
	CHECK(t[2] == Haptics::TRANSIENT_PULSE_ON_OFF_MS);
	CHECK(t[3] == 50 - Haptics::TRANSIENT_PULSE_ON_OFF_MS);
	CHECK(t[4] == 200);
}

TEST_CASE("[Haptics] Presets are short interface patterns") {
	for (int i = 0; i < Haptics::PRESET_MAX; i++) {
		Ref<HapticPattern> p = Haptics::make_preset_pattern(Haptics::Preset(i));
		REQUIRE(p.is_valid());
		CHECK(p->get_event_count() >= 1);
		CHECK(p->get_usage() == HapticPattern::USAGE_INTERFACE);
		CHECK(p->get_length() < 0.5);
		CHECK(Haptics::translate_for_android(**p, 1.0f, _pixel_like()).kind == Haptics::AndroidPlan::KIND_COMPOSITION);
	}
}

TEST_CASE("[Haptics] Desktop and headless: no support, silent no-ops") {
	Haptics *h = Haptics::get_singleton();
	REQUIRE(h != nullptr);
	CHECK_FALSE(h->is_supported());
	CHECK(h->get_tier() == Haptics::TIER_NONE);
	CHECK(h->get_capabilities() == 0);
	CHECK_FALSE(h->supports_primitive(Haptics::PRIMITIVE_CLICK));
	Ref<HapticPattern> p = Haptics::make_preset_pattern(Haptics::PRESET_SUCCESS);
	CHECK(h->play_pattern(p) == -1);
	CHECK(h->play_transient() == -1);
	h->play_preset(Haptics::PRESET_HEAVY);
	h->stop(1);
	h->stop_all();
	h->prepare();
}

} // namespace TestHaptics
