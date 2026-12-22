/**************************************************************************/
/*  haptics.h                                                             */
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

#include "core/input/haptic_pattern.h"
#include "core/object/object.h"

// Cross-platform phone haptics: presets, transient and continuous events, patterns, capability queries, and the
// user's switches (enable, master intensity, rate limit, low power). Platforms implement the OS::haptics_* hooks;
// the defaults are no-ops, so desktop, editor and headless report no support. See
// docs/ideas/mobile-haptics-audio-session.md.
class Haptics : public Object {
	GDCLASS(Haptics, Object);

	static inline Haptics *singleton = nullptr;

public:
	enum Capability {
		CAPABILITY_VIBRATE = 1 << 0, // Any vibration at all.
		CAPABILITY_AMPLITUDE = 1 << 1, // Intensity is honoured (not just on/off).
		CAPABILITY_TRANSIENTS = 1 << 2, // Crisp taps (Core Haptics, Android primitives).
		CAPABILITY_SHARPNESS = 1 << 3, // Sharpness is honoured (Core Haptics, Android envelopes).
		CAPABILITY_ENVELOPES = 1 << 4, // Continuous intensity changes over time.
		CAPABILITY_PRESETS = 1 << 5, // Platform-tuned presets (feedback generators, predefined effects).
		CAPABILITY_LIVE_PARAMETERS = 1 << 6, // set_pattern_parameters() changes a playing pattern.
		CAPABILITY_PATTERNS = 1 << 7, // play_pattern() plays something.
	};

	enum Tier {
		TIER_NONE,
		TIER_BUZZ, // On/off only.
		TIER_AMPLITUDE, // Strength, no crisp transients.
		TIER_FULL, // Crisp transients with strength.
	};

	enum Preset {
		PRESET_SELECTION,
		PRESET_LIGHT,
		PRESET_MEDIUM,
		PRESET_HEAVY,
		PRESET_SOFT,
		PRESET_RIGID,
		PRESET_SUCCESS,
		PRESET_WARNING,
		PRESET_ERROR,
		PRESET_MAX,
	};

	// Android VibrationEffect.Composition primitive ids.
	enum Primitive {
		PRIMITIVE_CLICK = 1,
		PRIMITIVE_THUD = 2,
		PRIMITIVE_SPIN = 3,
		PRIMITIVE_QUICK_RISE = 4,
		PRIMITIVE_SLOW_RISE = 5,
		PRIMITIVE_QUICK_FALL = 6,
		PRIMITIVE_TICK = 7,
		PRIMITIVE_LOW_TICK = 8,
		PRIMITIVE_MAX = 9,
	};

	// What an Android vibrator can play, read once from Java.
	struct AndroidDeviceInfo {
		bool has_vibrator = false;
		bool amplitude_control = false;
		int sdk = 0;
		uint32_t primitive_mask = 0; // Bit n set when primitive n is supported.
		int primitive_duration_ms[PRIMITIVE_MAX] = {};
		bool envelopes = false;
		int envelope_max_points = 0;
		int envelope_min_point_ms = 0;
		int envelope_max_point_ms = 0;
		int envelope_max_duration_ms = 0;
	};

	// A pattern translated to the richest form an Android vibrator (or the web) plays. Pure data so it can be
	// unit tested without a device; Java turns it into a VibrationEffect.
	struct AndroidPlan {
		enum Kind {
			KIND_NONE,
			KIND_COMPOSITION, // startComposition: primitives, scales, delays_ms (after the previous primitive ends).
			KIND_ENVELOPE, // BasicEnvelopeBuilder: initial_sharpness, then (intensities, sharpnesses, durations_ms).
			KIND_WAVEFORM, // createWaveform(timings_ms, amplitudes 0-255); amplitude 255 only when on/off.
		};
		Kind kind = KIND_NONE;
		bool on_off = false; // Waveform without amplitude control.
		PackedInt32Array primitives;
		PackedFloat32Array scales;
		PackedInt32Array delays_ms;
		float initial_sharpness = 0.5f;
		PackedFloat32Array intensities;
		PackedFloat32Array sharpnesses;
		PackedInt32Array durations_ms;
		PackedInt64Array timings_ms;
		PackedInt32Array amplitudes;
	};

	// Pulse widths for transients when a vibrator has no primitives. Android's haptics guidance: keep pulses short
	// and crisp; ERM motors need longer on-times to spin up when there is no amplitude control.
	static constexpr int TRANSIENT_PULSE_MS = 12;
	static constexpr int TRANSIENT_PULSE_ON_OFF_MS = 20;
	// Waveform step for ramps and curves.
	static constexpr int WAVEFORM_STEP_MS = 20;

private:
	bool settings_loaded = false;
	bool enabled = true;
	float intensity = 1.0f;
	int min_interval_ms = 0;
	float low_power_scale = 0.5f;
	bool debug_log = false;

	int next_id = 1;
	uint64_t last_play_usec = 0;
	bool has_played = false;
	bool low_power_cached = false;
	uint64_t low_power_checked_usec = 0;

	Ref<HapticPattern> preset_patterns[PRESET_MAX];

	void _load_settings();
	float _effective_scale();
	bool _pass_gate(const char *p_what);

protected:
	static void _bind_methods();

public:
	static Haptics *get_singleton() { return singleton; }

	void set_enabled(bool p_enabled);
	bool is_enabled() const;
	void set_intensity(float p_intensity);
	float get_intensity() const;

	int get_capabilities() const;
	bool has_capability(Capability p_capability) const;
	bool is_supported() const;
	bool supports_amplitude() const;
	bool supports_sharpness() const;
	bool supports_patterns() const;
	bool supports_primitive(Primitive p_primitive) const;
	Tier get_tier() const;
	bool is_low_power_mode() const;

	void prepare();
	void play_preset(Preset p_preset);
	int play_transient(float p_intensity = 1.0f, float p_sharpness = 0.5f);
	int play_continuous(double p_duration, float p_intensity = 1.0f, float p_sharpness = 0.5f);
	int play_pattern(const Ref<HapticPattern> &p_pattern);
	void set_pattern_parameters(int p_id, float p_intensity_scale, float p_sharpness_offset);
	void stop(int p_id);
	void stop_all();

	// Input.vibrate_handheld() lands here: the switches apply, the platform call stays the same.
	void vibrate_handheld(int p_duration_ms, float p_amplitude);

	// Preset as a pattern of transients, used where the platform has no native preset (Android composition, web).
	static Ref<HapticPattern> make_preset_pattern(Preset p_preset);
	Ref<HapticPattern> get_preset_pattern(Preset p_preset);

	// Pure translation, unit tested. p_scale is the master scale (enabled, intensity, low power) already combined.
	static AndroidPlan translate_for_android(const HapticPattern &p_pattern, float p_scale, const AndroidDeviceInfo &p_info);
	// navigator.vibrate() timings: vibrate, pause, vibrate...
	static PackedInt32Array translate_for_web(const HapticPattern &p_pattern, float p_scale);

	Haptics();
	~Haptics();
};

VARIANT_ENUM_CAST(Haptics::Capability);
VARIANT_ENUM_CAST(Haptics::Tier);
VARIANT_ENUM_CAST(Haptics::Preset);
VARIANT_ENUM_CAST(Haptics::Primitive);
