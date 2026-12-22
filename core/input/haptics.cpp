/**************************************************************************/
/*  haptics.cpp                                                           */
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

#include "haptics.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"
#include "core/os/os.h"

// Settings and switches.

void Haptics::_load_settings() {
	if (settings_loaded || !ProjectSettings::get_singleton()) {
		return;
	}
	settings_loaded = true;
	enabled = GLOBAL_GET("input_devices/haptics/enabled");
	intensity = CLAMP(float(GLOBAL_GET("input_devices/haptics/intensity")), 0.0f, 1.0f);
	min_interval_ms = MAX(0, int(GLOBAL_GET("input_devices/haptics/min_interval_ms")));
	low_power_scale = CLAMP(float(GLOBAL_GET("input_devices/haptics/low_power_scale")), 0.0f, 1.0f);
	debug_log = GLOBAL_GET("input_devices/haptics/debug_log");
}

void Haptics::set_enabled(bool p_enabled) {
	_load_settings();
	enabled = p_enabled;
	if (!enabled) {
		stop_all();
	}
}

bool Haptics::is_enabled() const {
	const_cast<Haptics *>(this)->_load_settings();
	return enabled;
}

void Haptics::set_intensity(float p_intensity) {
	_load_settings();
	intensity = CLAMP(p_intensity, 0.0f, 1.0f);
}

float Haptics::get_intensity() const {
	const_cast<Haptics *>(this)->_load_settings();
	return intensity;
}

bool Haptics::is_low_power_mode() const {
	// Asking the platform crosses JNI or Objective-C; once a second is enough for a battery switch.
	Haptics *self = const_cast<Haptics *>(this);
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (self->low_power_checked_usec == 0 || now - self->low_power_checked_usec > 1000000) {
		self->low_power_cached = OS::get_singleton()->haptics_is_low_power_mode();
		self->low_power_checked_usec = now;
	}
	return low_power_cached;
}

float Haptics::_effective_scale() {
	_load_settings();
	if (!enabled) {
		return 0.0f;
	}
	float scale = intensity;
	if (low_power_scale < 1.0f && is_low_power_mode()) {
		scale *= low_power_scale;
	}
	return scale;
}

bool Haptics::_pass_gate(const char *p_what) {
	_load_settings();
	if (!enabled || intensity <= 0.0f) {
		if (debug_log) {
			print_line(vformat("Haptics: %s skipped (disabled).", p_what));
		}
		return false;
	}
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (min_interval_ms > 0 && has_played && now - last_play_usec < uint64_t(min_interval_ms) * 1000) {
		if (debug_log) {
			print_line(vformat("Haptics: %s dropped by the rate limit (%d ms).", p_what, min_interval_ms));
		}
		return false;
	}
	last_play_usec = now;
	has_played = true;
	return true;
}

// Capabilities.

int Haptics::get_capabilities() const {
	return int(OS::get_singleton()->get_haptics_capabilities());
}

bool Haptics::has_capability(Capability p_capability) const {
	return (get_capabilities() & p_capability) != 0;
}

bool Haptics::is_supported() const {
	return has_capability(CAPABILITY_VIBRATE);
}

bool Haptics::supports_amplitude() const {
	return has_capability(CAPABILITY_AMPLITUDE);
}

bool Haptics::supports_sharpness() const {
	return has_capability(CAPABILITY_SHARPNESS);
}

bool Haptics::supports_patterns() const {
	return has_capability(CAPABILITY_PATTERNS);
}

bool Haptics::supports_primitive(Primitive p_primitive) const {
	ERR_FAIL_INDEX_V((int)p_primitive, PRIMITIVE_MAX, false);
	return OS::get_singleton()->haptics_is_primitive_supported(p_primitive);
}

Haptics::Tier Haptics::get_tier() const {
	const int caps = get_capabilities();
	if (!(caps & CAPABILITY_VIBRATE)) {
		return TIER_NONE;
	}
	if (!(caps & CAPABILITY_AMPLITUDE)) {
		return TIER_BUZZ;
	}
	return (caps & CAPABILITY_TRANSIENTS) ? TIER_FULL : TIER_AMPLITUDE;
}

// Playback.

void Haptics::prepare() {
	_load_settings();
	if (enabled) {
		OS::get_singleton()->haptics_prepare();
	}
}

void Haptics::play_preset(Preset p_preset) {
	ERR_FAIL_INDEX((int)p_preset, PRESET_MAX);
	if (!_pass_gate("preset")) {
		return;
	}
	const float scale = _effective_scale();
	if (debug_log) {
		print_line(vformat("Haptics: preset %d, scale %.2f.", p_preset, scale));
	}
	if (scale > 0.0f) {
		OS::get_singleton()->haptics_play_preset(p_preset, scale);
	}
}

int Haptics::play_transient(float p_intensity, float p_sharpness) {
	Ref<HapticPattern> pattern;
	pattern.instantiate();
	pattern->add_event(0.0, HapticPattern::EVENT_TRANSIENT, 0.0, p_intensity, p_sharpness);
	return play_pattern(pattern);
}

int Haptics::play_continuous(double p_duration, float p_intensity, float p_sharpness) {
	Ref<HapticPattern> pattern;
	pattern.instantiate();
	pattern->add_event(0.0, HapticPattern::EVENT_CONTINUOUS, p_duration, p_intensity, p_sharpness);
	return play_pattern(pattern);
}

int Haptics::play_pattern(const Ref<HapticPattern> &p_pattern) {
	ERR_FAIL_COND_V(p_pattern.is_null(), -1);
	if (p_pattern->get_event_count() == 0 || !_pass_gate("pattern")) {
		return -1;
	}
	const float scale = _effective_scale();
	if (scale <= 0.0f) {
		return -1;
	}
	const int id = next_id++;
	if (next_id <= 0) {
		next_id = 1;
	}
	if (debug_log) {
		print_line(vformat("Haptics: pattern %d, %d event(s), %.3f s, scale %.2f.", id, p_pattern->get_event_count(), p_pattern->get_length(), scale));
	}
	return OS::get_singleton()->haptics_play_pattern(id, *p_pattern.ptr(), scale) ? id : -1;
}

void Haptics::set_pattern_parameters(int p_id, float p_intensity_scale, float p_sharpness_offset) {
	if (p_id > 0) {
		OS::get_singleton()->haptics_set_parameters(p_id, CLAMP(p_intensity_scale, 0.0f, 1.0f), CLAMP(p_sharpness_offset, -1.0f, 1.0f));
	}
}

void Haptics::stop(int p_id) {
	if (p_id > 0) {
		OS::get_singleton()->haptics_stop(p_id);
	}
}

void Haptics::stop_all() {
	OS::get_singleton()->haptics_stop_all();
}

void Haptics::vibrate_handheld(int p_duration_ms, float p_amplitude) {
	if (!_pass_gate("vibrate_handheld")) {
		return;
	}
	const float scale = _effective_scale();
	if (scale <= 0.0f) {
		return;
	}
	float amplitude = p_amplitude;
	if (scale < 1.0f) {
		// -1 means the platform default strength; scale from full.
		amplitude = (p_amplitude < 0.0f ? 1.0f : p_amplitude) * scale;
	}
	OS::get_singleton()->vibrate_handheld(p_duration_ms, amplitude);
}

// Presets as transients, for platforms without native presets. iOS uses its feedback generators instead.

Ref<HapticPattern> Haptics::make_preset_pattern(Preset p_preset) {
	Ref<HapticPattern> p;
	p.instantiate();
	p->set_usage(HapticPattern::USAGE_INTERFACE);
	const HapticPattern::EventType T = HapticPattern::EVENT_TRANSIENT;
	switch (p_preset) {
		case PRESET_SELECTION:
			p->add_event(0.0, T, 0.0, 0.3, 0.9);
			break;
		case PRESET_LIGHT:
			p->add_event(0.0, T, 0.0, 0.45, 0.7);
			break;
		case PRESET_MEDIUM:
			p->add_event(0.0, T, 0.0, 0.7, 0.6);
			break;
		case PRESET_HEAVY:
			p->add_event(0.0, T, 0.0, 1.0, 0.3);
			break;
		case PRESET_SOFT:
			p->add_event(0.0, T, 0.0, 0.5, 0.1);
			break;
		case PRESET_RIGID:
			p->add_event(0.0, T, 0.0, 0.9, 1.0);
			break;
		case PRESET_SUCCESS:
			p->add_event(0.0, T, 0.0, 0.6, 0.7);
			p->add_event(0.1, T, 0.0, 1.0, 0.7);
			break;
		case PRESET_WARNING:
			p->add_event(0.0, T, 0.0, 1.0, 0.5);
			p->add_event(0.15, T, 0.0, 0.6, 0.5);
			break;
		case PRESET_ERROR:
			p->add_event(0.0, T, 0.0, 0.8, 0.8);
			p->add_event(0.1, T, 0.0, 0.8, 0.8);
			p->add_event(0.2, T, 0.0, 1.0, 0.5);
			break;
		default:
			ERR_FAIL_V(Ref<HapticPattern>());
	}
	return p;
}

Ref<HapticPattern> Haptics::get_preset_pattern(Preset p_preset) {
	ERR_FAIL_INDEX_V((int)p_preset, PRESET_MAX, Ref<HapticPattern>());
	if (preset_patterns[p_preset].is_null()) {
		preset_patterns[p_preset] = make_preset_pattern(p_preset);
	}
	return preset_patterns[p_preset];
}

// Translation for Android and the web.

namespace {

struct Span {
	int start_ms = 0;
	int end_ms = 0;
	float intensity = 0.0f; // Scaled, before the curve.
	float sharpness = 0.5f;
};

struct Segment {
	int start_ms = 0;
	int end_ms = 0;
	float intensity = 0.0f;
	float sharpness = 0.5f;
};

int _ms(double p_seconds) {
	return int(Math::round(p_seconds * 1000.0));
}

// Piecewise-constant signal: the strongest active span at each moment, scaled by the intensity curve. Ramps of the
// curve are cut into p_step_ms steps (sampled at their middle).
LocalVector<Segment> _build_segments(const HapticPattern &p_pattern, float p_scale, int p_transient_ms, int p_step_ms) {
	LocalVector<Span> spans;
	for (const HapticPattern::Event &e : p_pattern.get_sorted_events()) {
		Span s;
		s.start_ms = _ms(e.time);
		const int len = e.type == HapticPattern::EVENT_TRANSIENT ? p_transient_ms : _ms(e.duration);
		if (len <= 0) {
			continue;
		}
		s.end_ms = s.start_ms + len;
		s.intensity = CLAMP(e.intensity * p_scale, 0.0f, 1.0f);
		s.sharpness = e.sharpness;
		spans.push_back(s);
	}

	LocalVector<int> cuts;
	for (const Span &s : spans) {
		cuts.push_back(s.start_ms);
		cuts.push_back(s.end_ms);
	}
	const PackedVector2Array icurve = p_pattern.get_intensity_curve();
	for (int i = 0; i < icurve.size(); i++) {
		cuts.push_back(_ms(icurve[i].x));
	}
	cuts.sort();

	LocalVector<Segment> out;
	for (uint32_t c = 0; c + 1 < cuts.size(); c++) {
		const int a = cuts[c];
		const int b = cuts[c + 1];
		if (b <= a) {
			continue;
		}
		const bool curve_moves = icurve.size() > 1 && !Math::is_equal_approx(p_pattern.sample_intensity_scale(a / 1000.0), p_pattern.sample_intensity_scale((b - 0.001) / 1000.0));
		const int step = curve_moves ? MAX(1, p_step_ms) : (b - a);
		for (int t = a; t < b; t += step) {
			const int u = MIN(b, t + step);
			const double mid = (t + u) * 0.5;
			float best = 0.0f;
			float sharp = 0.5f;
			for (const Span &s : spans) {
				if (s.start_ms <= mid && mid < s.end_ms && s.intensity > best) {
					best = s.intensity;
					sharp = s.sharpness;
				}
			}
			const double sec = mid / 1000.0;
			Segment seg;
			seg.start_ms = t;
			seg.end_ms = u;
			seg.intensity = CLAMP(best * p_pattern.sample_intensity_scale(sec), 0.0f, 1.0f);
			seg.sharpness = CLAMP(sharp + p_pattern.sample_sharpness_offset(sec), 0.0f, 1.0f);
			if (!out.is_empty() && out[out.size() - 1].end_ms == seg.start_ms && Math::is_equal_approx(out[out.size() - 1].intensity, seg.intensity) && Math::is_equal_approx(out[out.size() - 1].sharpness, seg.sharpness)) {
				out[out.size() - 1].end_ms = seg.end_ms;
			} else {
				out.push_back(seg);
			}
		}
	}
	return out;
}

// Wanted primitive for a transient, then fallbacks in order. Sharp taps are clicks, soft strong ones thuds,
// light ones ticks (Android "Haptics design principles": primitives by feel).
int _pick_primitive(float p_intensity, float p_sharpness, uint32_t p_mask) {
	static const int click[] = { Haptics::PRIMITIVE_CLICK, 0 };
	static const int tick[] = { Haptics::PRIMITIVE_TICK, Haptics::PRIMITIVE_CLICK, 0 };
	static const int thud[] = { Haptics::PRIMITIVE_THUD, Haptics::PRIMITIVE_CLICK, 0 };
	static const int low_tick[] = { Haptics::PRIMITIVE_LOW_TICK, Haptics::PRIMITIVE_TICK, Haptics::PRIMITIVE_CLICK, 0 };
	const int *chain;
	if (p_sharpness >= 0.5f) {
		chain = p_intensity >= 0.35f ? click : tick;
	} else {
		chain = p_intensity >= 0.6f ? thud : low_tick;
	}
	for (; *chain; chain++) {
		if (p_mask & (1u << *chain)) {
			return *chain;
		}
	}
	return 0;
}

bool _translate_composition(const HapticPattern &p_pattern, float p_scale, const Haptics::AndroidDeviceInfo &p_info, Haptics::AndroidPlan &r_plan) {
	// Primitive support checks are reliable from API 31 (on API 30 every primitive reports as supported).
	if (p_info.sdk < 31 || p_info.primitive_mask == 0) {
		return false;
	}
	const LocalVector<HapticPattern::Event> events = p_pattern.get_sorted_events();
	for (const HapticPattern::Event &e : events) {
		if (e.type != HapticPattern::EVENT_TRANSIENT) {
			return false;
		}
	}
	int prev_start = 0;
	int prev_len = 0;
	bool first = true;
	for (const HapticPattern::Event &e : events) {
		const float i = CLAMP(e.intensity * p_scale * p_pattern.sample_intensity_scale(e.time), 0.0f, 1.0f);
		const float s = CLAMP(e.sharpness + p_pattern.sample_sharpness_offset(e.time), 0.0f, 1.0f);
		const int prim = _pick_primitive(i, s, p_info.primitive_mask);
		if (prim == 0) {
			r_plan = Haptics::AndroidPlan();
			return false;
		}
		const int start = _ms(e.time);
		// Composition delays count from the end of the previous primitive.
		const int delay = first ? start : MAX(0, start - prev_start - prev_len);
		r_plan.primitives.push_back(prim);
		r_plan.scales.push_back(i);
		r_plan.delays_ms.push_back(delay);
		prev_start = first ? start : MAX(start, prev_start + prev_len);
		prev_len = p_info.primitive_duration_ms[prim];
		first = false;
	}
	r_plan.kind = Haptics::AndroidPlan::KIND_COMPOSITION;
	return true;
}

bool _translate_envelope(const HapticPattern &p_pattern, float p_scale, const Haptics::AndroidDeviceInfo &p_info, Haptics::AndroidPlan &r_plan) {
	if (p_info.sdk < 36 || !p_info.envelopes) {
		return false;
	}
	const int min_ms = MAX(1, p_info.envelope_min_point_ms);
	const int max_ms = p_info.envelope_max_point_ms > 0 ? p_info.envelope_max_point_ms : INT32_MAX;
	// A transient is a ramp up and a ramp down at the shortest control-point time.
	const LocalVector<Segment> segs = _build_segments(p_pattern, p_scale, min_ms, MAX(min_ms, Haptics::WAVEFORM_STEP_MS));
	if (segs.is_empty()) {
		return false;
	}

	Haptics::AndroidPlan plan;
	plan.kind = Haptics::AndroidPlan::KIND_ENVELOPE;
	plan.initial_sharpness = segs[0].sharpness;
	float level = 0.0f;
	int cursor = 0;
	const auto add_point = [&](float p_intensity, float p_sharpness, int p_ms) {
		while (p_ms > 0) {
			const int d = MIN(p_ms, max_ms);
			plan.intensities.push_back(p_intensity);
			plan.sharpnesses.push_back(p_sharpness);
			plan.durations_ms.push_back(MAX(d, min_ms));
			p_ms -= d;
		}
	};
	for (const Segment &s : segs) {
		if (s.start_ms > cursor) {
			// Silence: ramp down (if needed), then hold zero.
			int gap = s.start_ms - cursor;
			if (level > 0.0f) {
				add_point(0.0f, s.sharpness, MIN(gap, min_ms));
				gap -= MIN(gap, min_ms);
				level = 0.0f;
			}
			if (gap > 0) {
				add_point(0.0f, s.sharpness, gap);
			}
		}
		const int len = s.end_ms - s.start_ms;
		const int ramp = MIN(len, min_ms);
		add_point(s.intensity, s.sharpness, ramp);
		if (len > ramp) {
			add_point(s.intensity, s.sharpness, len - ramp);
		}
		level = s.intensity;
		cursor = s.end_ms;
	}
	if (level > 0.0f) {
		add_point(0.0f, segs[segs.size() - 1].sharpness, min_ms);
	}

	int total = 0;
	for (int i = 0; i < plan.durations_ms.size(); i++) {
		total += plan.durations_ms[i];
	}
	if ((p_info.envelope_max_points > 0 && plan.intensities.size() > p_info.envelope_max_points) || (p_info.envelope_max_duration_ms > 0 && total > p_info.envelope_max_duration_ms)) {
		return false; // Too detailed for this vibrator: the waveform takes it.
	}
	r_plan = plan;
	return true;
}

Haptics::AndroidPlan _translate_waveform(const HapticPattern &p_pattern, float p_scale, bool p_on_off) {
	Haptics::AndroidPlan plan;
	const LocalVector<Segment> segs = _build_segments(p_pattern, p_scale, p_on_off ? Haptics::TRANSIENT_PULSE_ON_OFF_MS : Haptics::TRANSIENT_PULSE_MS, Haptics::WAVEFORM_STEP_MS);
	int cursor = 0;
	const auto push = [&](int p_ms, int p_amp) {
		const int n = plan.timings_ms.size();
		if (n > 0 && plan.amplitudes[n - 1] == p_amp) {
			plan.timings_ms.set(n - 1, plan.timings_ms[n - 1] + p_ms);
		} else {
			plan.timings_ms.push_back(p_ms);
			plan.amplitudes.push_back(p_amp);
		}
	};
	for (const Segment &s : segs) {
		if (s.start_ms > cursor) {
			push(s.start_ms - cursor, 0);
		}
		int amp = int(Math::round(s.intensity * 255.0f));
		if (p_on_off) {
			amp = amp > 0 ? 255 : 0;
		} else if (s.intensity > 0.0f) {
			amp = CLAMP(amp, 1, 255);
		}
		push(s.end_ms - s.start_ms, amp);
		cursor = s.end_ms;
	}
	// Trailing silence plays nothing.
	while (plan.amplitudes.size() && plan.amplitudes[plan.amplitudes.size() - 1] == 0) {
		plan.amplitudes.resize(plan.amplitudes.size() - 1);
		plan.timings_ms.resize(plan.timings_ms.size() - 1);
	}
	if (!plan.timings_ms.is_empty()) {
		plan.kind = Haptics::AndroidPlan::KIND_WAVEFORM;
		plan.on_off = p_on_off;
	}
	return plan;
}

} // namespace

Haptics::AndroidPlan Haptics::translate_for_android(const HapticPattern &p_pattern, float p_scale, const AndroidDeviceInfo &p_info) {
	AndroidPlan plan;
	if (!p_info.has_vibrator || p_scale <= 0.0f || p_pattern.get_event_count() == 0) {
		return plan;
	}
	if (_translate_composition(p_pattern, p_scale, p_info, plan)) {
		return plan;
	}
	if (_translate_envelope(p_pattern, p_scale, p_info, plan)) {
		return plan;
	}
	// Amplitude waveforms need API 26 (VibrationEffect); the platform code plays on/off timings below that.
	return _translate_waveform(p_pattern, p_scale, !p_info.amplitude_control || p_info.sdk < 26);
}

PackedInt32Array Haptics::translate_for_web(const HapticPattern &p_pattern, float p_scale) {
	PackedInt32Array out;
	if (p_scale <= 0.0f) {
		return out;
	}
	const AndroidPlan plan = _translate_waveform(p_pattern, p_scale, true);
	// navigator.vibrate() alternates vibrate and pause, starting with vibrate.
	for (int i = 0; i < plan.timings_ms.size(); i++) {
		const bool on = plan.amplitudes[i] > 0;
		const bool expect_on = (out.size() % 2) == 0;
		if (on != expect_on) {
			out.push_back(0);
		}
		out.push_back(int(plan.timings_ms[i]));
	}
	return out;
}

void Haptics::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_enabled", "enabled"), &Haptics::set_enabled);
	ClassDB::bind_method(D_METHOD("is_enabled"), &Haptics::is_enabled);
	ClassDB::bind_method(D_METHOD("set_intensity", "intensity"), &Haptics::set_intensity);
	ClassDB::bind_method(D_METHOD("get_intensity"), &Haptics::get_intensity);

	ClassDB::bind_method(D_METHOD("get_capabilities"), &Haptics::get_capabilities);
	ClassDB::bind_method(D_METHOD("has_capability", "capability"), &Haptics::has_capability);
	ClassDB::bind_method(D_METHOD("is_supported"), &Haptics::is_supported);
	ClassDB::bind_method(D_METHOD("supports_amplitude"), &Haptics::supports_amplitude);
	ClassDB::bind_method(D_METHOD("supports_sharpness"), &Haptics::supports_sharpness);
	ClassDB::bind_method(D_METHOD("supports_patterns"), &Haptics::supports_patterns);
	ClassDB::bind_method(D_METHOD("supports_primitive", "primitive"), &Haptics::supports_primitive);
	ClassDB::bind_method(D_METHOD("get_tier"), &Haptics::get_tier);
	ClassDB::bind_method(D_METHOD("is_low_power_mode"), &Haptics::is_low_power_mode);

	ClassDB::bind_method(D_METHOD("prepare"), &Haptics::prepare);
	ClassDB::bind_method(D_METHOD("play_preset", "preset"), &Haptics::play_preset);
	ClassDB::bind_method(D_METHOD("play_transient", "intensity", "sharpness"), &Haptics::play_transient, DEFVAL(1.0), DEFVAL(0.5));
	ClassDB::bind_method(D_METHOD("play_continuous", "duration", "intensity", "sharpness"), &Haptics::play_continuous, DEFVAL(1.0), DEFVAL(0.5));
	ClassDB::bind_method(D_METHOD("play_pattern", "pattern"), &Haptics::play_pattern);
	ClassDB::bind_method(D_METHOD("set_pattern_parameters", "id", "intensity_scale", "sharpness_offset"), &Haptics::set_pattern_parameters);
	ClassDB::bind_method(D_METHOD("stop", "id"), &Haptics::stop);
	ClassDB::bind_method(D_METHOD("stop_all"), &Haptics::stop_all);

	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "intensity", PROPERTY_HINT_RANGE, "0,1,0.01"), "set_intensity", "get_intensity");

	BIND_ENUM_CONSTANT(CAPABILITY_VIBRATE);
	BIND_ENUM_CONSTANT(CAPABILITY_AMPLITUDE);
	BIND_ENUM_CONSTANT(CAPABILITY_TRANSIENTS);
	BIND_ENUM_CONSTANT(CAPABILITY_SHARPNESS);
	BIND_ENUM_CONSTANT(CAPABILITY_ENVELOPES);
	BIND_ENUM_CONSTANT(CAPABILITY_PRESETS);
	BIND_ENUM_CONSTANT(CAPABILITY_LIVE_PARAMETERS);
	BIND_ENUM_CONSTANT(CAPABILITY_PATTERNS);

	BIND_ENUM_CONSTANT(TIER_NONE);
	BIND_ENUM_CONSTANT(TIER_BUZZ);
	BIND_ENUM_CONSTANT(TIER_AMPLITUDE);
	BIND_ENUM_CONSTANT(TIER_FULL);

	BIND_ENUM_CONSTANT(PRESET_SELECTION);
	BIND_ENUM_CONSTANT(PRESET_LIGHT);
	BIND_ENUM_CONSTANT(PRESET_MEDIUM);
	BIND_ENUM_CONSTANT(PRESET_HEAVY);
	BIND_ENUM_CONSTANT(PRESET_SOFT);
	BIND_ENUM_CONSTANT(PRESET_RIGID);
	BIND_ENUM_CONSTANT(PRESET_SUCCESS);
	BIND_ENUM_CONSTANT(PRESET_WARNING);
	BIND_ENUM_CONSTANT(PRESET_ERROR);
	BIND_ENUM_CONSTANT(PRESET_MAX);

	BIND_ENUM_CONSTANT(PRIMITIVE_CLICK);
	BIND_ENUM_CONSTANT(PRIMITIVE_THUD);
	BIND_ENUM_CONSTANT(PRIMITIVE_SPIN);
	BIND_ENUM_CONSTANT(PRIMITIVE_QUICK_RISE);
	BIND_ENUM_CONSTANT(PRIMITIVE_SLOW_RISE);
	BIND_ENUM_CONSTANT(PRIMITIVE_QUICK_FALL);
	BIND_ENUM_CONSTANT(PRIMITIVE_TICK);
	BIND_ENUM_CONSTANT(PRIMITIVE_LOW_TICK);
	BIND_ENUM_CONSTANT(PRIMITIVE_MAX);
}

Haptics::Haptics() {
	singleton = this;
}

Haptics::~Haptics() {
	singleton = nullptr;
}
