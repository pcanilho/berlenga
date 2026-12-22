/**************************************************************************/
/*  haptic_pattern.cpp                                                    */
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

#include "haptic_pattern.h"

#include "core/io/file_access.h"
#include "core/io/json.h"
#include "core/object/class_db.h"

#define ERR_FAIL_EVENT_INDEX(m_index) ERR_FAIL_INDEX(m_index, (int)events.size())
#define ERR_FAIL_EVENT_INDEX_V(m_index, m_ret) ERR_FAIL_INDEX_V(m_index, (int)events.size(), m_ret)

void HapticPattern::set_event_count(int p_count) {
	ERR_FAIL_COND(p_count < 0);
	if ((int)events.size() == p_count) {
		return;
	}
	events.resize(p_count);
	notify_property_list_changed();
	emit_changed();
}

int HapticPattern::get_event_count() const {
	return events.size();
}

int HapticPattern::add_event(double p_time, EventType p_type, double p_duration, float p_intensity, float p_sharpness) {
	Event e;
	e.time = MAX(0.0, p_time);
	e.type = p_type;
	e.duration = CLAMP(p_duration, 0.0, MAX_CONTINUOUS_DURATION);
	e.intensity = CLAMP(p_intensity, 0.0f, 1.0f);
	e.sharpness = CLAMP(p_sharpness, 0.0f, 1.0f);
	events.push_back(e);
	notify_property_list_changed();
	emit_changed();
	return events.size() - 1;
}

void HapticPattern::remove_event(int p_index) {
	ERR_FAIL_EVENT_INDEX(p_index);
	events.remove_at(p_index);
	notify_property_list_changed();
	emit_changed();
}

void HapticPattern::clear_events() {
	events.clear();
	notify_property_list_changed();
	emit_changed();
}

#define EVENT_ACCESSORS(m_name, m_type, m_field, m_getter, m_clamp) \
	void HapticPattern::set_event_##m_name(int p_index, m_type p_value) { \
		ERR_FAIL_EVENT_INDEX(p_index); \
		events[p_index].m_field = m_clamp; \
		emit_changed(); \
	} \
	m_type HapticPattern::m_getter(int p_index) const { \
		ERR_FAIL_EVENT_INDEX_V(p_index, m_type()); \
		return events[p_index].m_field; \
	}

EVENT_ACCESSORS(time, double, time, get_event_time, MAX(0.0, p_value))
EVENT_ACCESSORS(duration, double, duration, get_event_duration, CLAMP(p_value, 0.0, MAX_CONTINUOUS_DURATION))
EVENT_ACCESSORS(intensity, float, intensity, get_event_intensity, CLAMP(p_value, 0.0f, 1.0f))
EVENT_ACCESSORS(sharpness, float, sharpness, get_event_sharpness, CLAMP(p_value, 0.0f, 1.0f))
EVENT_ACCESSORS(attack, float, attack, get_event_attack, CLAMP(p_value, 0.0f, 1.0f))
EVENT_ACCESSORS(decay, float, decay, get_event_decay, CLAMP(p_value, 0.0f, 1.0f))
EVENT_ACCESSORS(release, float, release, get_event_release, CLAMP(p_value, 0.0f, 1.0f))
EVENT_ACCESSORS(sustained, bool, sustained, is_event_sustained, p_value)

#undef EVENT_ACCESSORS

void HapticPattern::set_event_type(int p_index, EventType p_type) {
	ERR_FAIL_EVENT_INDEX(p_index);
	ERR_FAIL_INDEX((int)p_type, 2);
	events[p_index].type = p_type;
	notify_property_list_changed();
	emit_changed();
}

HapticPattern::EventType HapticPattern::get_event_type(int p_index) const {
	ERR_FAIL_EVENT_INDEX_V(p_index, EVENT_TRANSIENT);
	return events[p_index].type;
}

const HapticPattern::Event &HapticPattern::get_event(int p_index) const {
	static const Event empty;
	ERR_FAIL_EVENT_INDEX_V(p_index, empty);
	return events[p_index];
}

LocalVector<HapticPattern::Event> HapticPattern::get_sorted_events() const {
	struct ByTime {
		_FORCE_INLINE_ bool operator()(const Event &a, const Event &b) const { return a.time < b.time; }
	};
	LocalVector<Event> sorted;
	sorted.reserve(events.size());
	for (const Event &e : events) {
		sorted.push_back(e);
	}
	if (sorted.size() > 1) {
		// Insertion sort: stable, and patterns are short.
		for (uint32_t i = 1; i < sorted.size(); i++) {
			Event e = sorted[i];
			uint32_t j = i;
			while (j > 0 && ByTime()(e, sorted[j - 1])) {
				sorted[j] = sorted[j - 1];
				j--;
			}
			sorted[j] = e;
		}
	}
	return sorted;
}

static PackedVector2Array _sorted_curve(const PackedVector2Array &p_curve, float p_min, float p_max) {
	PackedVector2Array out = p_curve;
	Vector2 *w = out.ptrw();
	for (int i = 0; i < out.size(); i++) {
		w[i].x = MAX(0.0f, w[i].x);
		w[i].y = CLAMP(w[i].y, p_min, p_max);
	}
	// Stable insertion sort by time: equal times keep their order, which is how a step is written.
	for (int i = 1; i < out.size(); i++) {
		Vector2 p = w[i];
		int j = i;
		while (j > 0 && p.x < w[j - 1].x) {
			w[j] = w[j - 1];
			j--;
		}
		w[j] = p;
	}
	return out;
}

void HapticPattern::set_intensity_curve(const PackedVector2Array &p_curve) {
	intensity_curve = _sorted_curve(p_curve, 0.0f, 1.0f);
	emit_changed();
}

PackedVector2Array HapticPattern::get_intensity_curve() const {
	return intensity_curve;
}

void HapticPattern::set_sharpness_curve(const PackedVector2Array &p_curve) {
	sharpness_curve = _sorted_curve(p_curve, -1.0f, 1.0f);
	emit_changed();
}

PackedVector2Array HapticPattern::get_sharpness_curve() const {
	return sharpness_curve;
}

float HapticPattern::_sample_curve(const PackedVector2Array &p_curve, double p_time, float p_default) {
	const int n = p_curve.size();
	if (n == 0) {
		return p_default;
	}
	const Vector2 *r = p_curve.ptr();
	// Curve times are floats: compare in float so a point placed at p_time counts as reached.
	const float t = float(p_time);
	if (t < r[0].x) {
		return r[0].y;
	}
	// The last point at or before p_time; at a step (equal times) the later point wins.
	int i = n - 1;
	while (i > 0 && r[i].x > t) {
		i--;
	}
	if (i == n - 1) {
		return r[i].y;
	}
	const Vector2 a = r[i];
	const Vector2 b = r[i + 1];
	if (b.x <= a.x) {
		return b.y;
	}
	return Math::lerp(a.y, b.y, (t - a.x) / (b.x - a.x));
}

float HapticPattern::sample_intensity_scale(double p_time) const {
	return _sample_curve(intensity_curve, p_time, 1.0f);
}

float HapticPattern::sample_sharpness_offset(double p_time) const {
	return _sample_curve(sharpness_curve, p_time, 0.0f);
}

void HapticPattern::set_usage(Usage p_usage) {
	ERR_FAIL_INDEX((int)p_usage, 2);
	usage = p_usage;
	emit_changed();
}

HapticPattern::Usage HapticPattern::get_usage() const {
	return usage;
}

double HapticPattern::get_length() const {
	double end = 0.0;
	for (const Event &e : events) {
		end = MAX(end, e.time + (e.type == EVENT_CONTINUOUS ? e.duration : 0.0));
	}
	if (intensity_curve.size()) {
		end = MAX(end, (double)intensity_curve[intensity_curve.size() - 1].x);
	}
	if (sharpness_curve.size()) {
		end = MAX(end, (double)sharpness_curve[sharpness_curve.size() - 1].x);
	}
	return end;
}

// AHAP (Apple, "Representing haptic patterns in AHAP files").

static void _ahap_add_curve_points(PackedVector2Array &r_curve, double p_start, const Array &p_points) {
	for (int i = 0; i < p_points.size(); i++) {
		const Dictionary pt = p_points[i];
		r_curve.push_back(Vector2(p_start + double(pt.get("Time", 0.0)), float(pt.get("ParameterValue", 0.0))));
	}
}

Error HapticPattern::parse_ahap(const String &p_json) {
	Ref<JSON> json;
	json.instantiate();
	const Error err = json->parse(p_json);
	ERR_FAIL_COND_V_MSG(err != OK, err, vformat("AHAP: JSON error on line %d: %s", json->get_error_line(), json->get_error_message()));
	const Dictionary root = json->get_data();
	ERR_FAIL_COND_V_MSG(!root.has("Pattern") || root["Pattern"].get_type() != Variant::ARRAY, ERR_PARSE_ERROR, "AHAP: no Pattern array.");

	LocalVector<Event> parsed;
	PackedVector2Array icurve;
	PackedVector2Array scurve;
	int skipped_audio = 0;

	const Array pattern = root["Pattern"];
	for (int i = 0; i < pattern.size(); i++) {
		const Dictionary entry = pattern[i];
		if (entry.has("Event")) {
			const Dictionary ev = entry["Event"];
			const String type = ev.get("EventType", "");
			Event e;
			if (type == "HapticTransient") {
				e.type = EVENT_TRANSIENT;
			} else if (type == "HapticContinuous") {
				e.type = EVENT_CONTINUOUS;
			} else {
				skipped_audio++;
				continue;
			}
			e.time = MAX(0.0, double(ev.get("Time", 0.0)));
			// Apple's sample files use EventDuration; the format page names it Duration.
			e.duration = CLAMP(double(ev.get("EventDuration", ev.get("Duration", 0.0))), 0.0, MAX_CONTINUOUS_DURATION);
			const Array params = ev.get("EventParameters", Array());
			for (int j = 0; j < params.size(); j++) {
				const Dictionary p = params[j];
				const String id = p.get("ParameterID", "");
				const float v = float(p.get("ParameterValue", p.get("Value", 0.0)));
				if (id == "HapticIntensity") {
					e.intensity = CLAMP(v, 0.0f, 1.0f);
				} else if (id == "HapticSharpness") {
					e.sharpness = CLAMP(v, 0.0f, 1.0f);
				} else if (id == "AttackTime") {
					e.attack = CLAMP(v, 0.0f, 1.0f);
				} else if (id == "DecayTime") {
					e.decay = CLAMP(v, 0.0f, 1.0f);
				} else if (id == "ReleaseTime") {
					e.release = CLAMP(v, 0.0f, 1.0f);
				} else if (id == "Sustained") {
					e.sustained = v >= 0.5f;
				}
			}
			parsed.push_back(e);
		} else if (entry.has("Parameter")) {
			// A dynamic parameter holds its value from its time on: a step in the curve.
			const Dictionary p = entry["Parameter"];
			const String id = p.get("ParameterID", "");
			const double t = MAX(0.0, double(p.get("Time", 0.0)));
			const float v = float(p.get("ParameterValue", 0.0));
			PackedVector2Array *curve = id == "HapticIntensityControl" ? &icurve : (id == "HapticSharpnessControl" ? &scurve : nullptr);
			if (curve) {
				if (curve->size()) {
					curve->push_back(Vector2(t, (*curve)[curve->size() - 1].y));
				}
				curve->push_back(Vector2(t, v));
			}
		} else if (entry.has("ParameterCurve")) {
			const Dictionary c = entry["ParameterCurve"];
			const String id = c.get("ParameterID", "");
			const double t = MAX(0.0, double(c.get("Time", 0.0)));
			const Array points = c.get("ParameterCurveControlPoints", Array());
			if (id == "HapticIntensityControl") {
				_ahap_add_curve_points(icurve, t, points);
			} else if (id == "HapticSharpnessControl") {
				_ahap_add_curve_points(scurve, t, points);
			}
		}
	}

	if (skipped_audio > 0) {
		WARN_PRINT(vformat("AHAP: skipped %d audio event(s); HapticPattern holds haptics only.", skipped_audio));
	}

	events = parsed;
	intensity_curve = _sorted_curve(icurve, 0.0f, 1.0f);
	sharpness_curve = _sorted_curve(scurve, -1.0f, 1.0f);
	notify_property_list_changed();
	emit_changed();
	return OK;
}

static Array _ahap_curve_entry(const char *p_id, const PackedVector2Array &p_curve) {
	Array out;
	if (p_curve.is_empty()) {
		return out;
	}
	Array points;
	for (int i = 0; i < p_curve.size(); i++) {
		Dictionary pt;
		pt["Time"] = p_curve[i].x;
		pt["ParameterValue"] = p_curve[i].y;
		points.push_back(pt);
	}
	Dictionary c;
	c["ParameterID"] = p_id;
	c["Time"] = 0.0;
	c["ParameterCurveControlPoints"] = points;
	Dictionary entry;
	entry["ParameterCurve"] = c;
	out.push_back(entry);
	return out;
}

String HapticPattern::to_ahap() const {
	Array pattern;
	for (const Event &e : events) {
		Array params;
		const auto add = [&params](const char *p_id, float p_value) {
			Dictionary p;
			p["ParameterID"] = p_id;
			p["ParameterValue"] = p_value;
			params.push_back(p);
		};
		add("HapticIntensity", e.intensity);
		add("HapticSharpness", e.sharpness);
		if (e.attack > 0.0f) {
			add("AttackTime", e.attack);
		}
		if (e.decay > 0.0f) {
			add("DecayTime", e.decay);
		}
		if (e.release > 0.0f) {
			add("ReleaseTime", e.release);
		}
		if (!e.sustained) {
			add("Sustained", 0.0f);
		}
		Dictionary ev;
		ev["Time"] = e.time;
		ev["EventType"] = e.type == EVENT_TRANSIENT ? "HapticTransient" : "HapticContinuous";
		if (e.type == EVENT_CONTINUOUS) {
			ev["EventDuration"] = e.duration;
		}
		ev["EventParameters"] = params;
		Dictionary entry;
		entry["Event"] = ev;
		pattern.push_back(entry);
	}
	pattern.append_array(_ahap_curve_entry("HapticIntensityControl", intensity_curve));
	pattern.append_array(_ahap_curve_entry("HapticSharpnessControl", sharpness_curve));

	Dictionary root;
	root["Version"] = 1.0;
	root["Pattern"] = pattern;
	return JSON::stringify(root, "\t", false);
}

Ref<HapticPattern> HapticPattern::create_from_ahap(const String &p_json) {
	Ref<HapticPattern> pattern;
	pattern.instantiate();
	if (pattern->parse_ahap(p_json) != OK) {
		return Ref<HapticPattern>();
	}
	return pattern;
}

// Inspector: events as an array property ("events/<i>/<field>").

bool HapticPattern::_set(const StringName &p_name, const Variant &p_value) {
	const String prop_name = p_name;
	if (!prop_name.begins_with("events/")) {
		return false;
	}
	const int index = prop_name.get_slicec('/', 1).to_int();
	const String field = prop_name.get_slicec('/', 2);
	if (index < 0) {
		return false;
	}
	if (index >= (int)events.size()) {
		// Loading a saved resource sets events in order; grow quietly.
		events.resize(index + 1);
	}
	if (field == "time") {
		set_event_time(index, p_value);
	} else if (field == "type") {
		set_event_type(index, EventType(int(p_value)));
	} else if (field == "duration") {
		set_event_duration(index, p_value);
	} else if (field == "intensity") {
		set_event_intensity(index, p_value);
	} else if (field == "sharpness") {
		set_event_sharpness(index, p_value);
	} else if (field == "attack") {
		set_event_attack(index, p_value);
	} else if (field == "decay") {
		set_event_decay(index, p_value);
	} else if (field == "release") {
		set_event_release(index, p_value);
	} else if (field == "sustained") {
		set_event_sustained(index, p_value);
	} else {
		return false;
	}
	return true;
}

bool HapticPattern::_get(const StringName &p_name, Variant &r_ret) const {
	const String prop_name = p_name;
	if (!prop_name.begins_with("events/")) {
		return false;
	}
	const int index = prop_name.get_slicec('/', 1).to_int();
	const String field = prop_name.get_slicec('/', 2);
	if (index < 0 || index >= (int)events.size()) {
		return false;
	}
	const Event &e = events[index];
	if (field == "time") {
		r_ret = e.time;
	} else if (field == "type") {
		r_ret = e.type;
	} else if (field == "duration") {
		r_ret = e.duration;
	} else if (field == "intensity") {
		r_ret = e.intensity;
	} else if (field == "sharpness") {
		r_ret = e.sharpness;
	} else if (field == "attack") {
		r_ret = e.attack;
	} else if (field == "decay") {
		r_ret = e.decay;
	} else if (field == "release") {
		r_ret = e.release;
	} else if (field == "sustained") {
		r_ret = e.sustained;
	} else {
		return false;
	}
	return true;
}

void HapticPattern::_get_property_list(List<PropertyInfo> *p_list) const {
	for (uint32_t i = 0; i < events.size(); i++) {
		const String prefix = vformat("events/%d/", i);
		const uint32_t continuous_only = events[i].type == EVENT_CONTINUOUS ? PROPERTY_USAGE_DEFAULT : PROPERTY_USAGE_STORAGE;
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "time", PROPERTY_HINT_RANGE, "0,60,0.001,or_greater,suffix:s"));
		p_list->push_back(PropertyInfo(Variant::INT, prefix + "type", PROPERTY_HINT_ENUM, "Transient,Continuous"));
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "duration", PROPERTY_HINT_RANGE, "0,30,0.001,suffix:s", continuous_only));
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "intensity", PROPERTY_HINT_RANGE, "0,1,0.01"));
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "sharpness", PROPERTY_HINT_RANGE, "0,1,0.01"));
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "attack", PROPERTY_HINT_RANGE, "0,1,0.01"));
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "decay", PROPERTY_HINT_RANGE, "0,1,0.01"));
		p_list->push_back(PropertyInfo(Variant::FLOAT, prefix + "release", PROPERTY_HINT_RANGE, "0,1,0.01"));
		p_list->push_back(PropertyInfo(Variant::BOOL, prefix + "sustained"));
	}
}

void HapticPattern::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_event_count", "count"), &HapticPattern::set_event_count);
	ClassDB::bind_method(D_METHOD("get_event_count"), &HapticPattern::get_event_count);
	ClassDB::bind_method(D_METHOD("add_event", "time", "type", "duration", "intensity", "sharpness"), &HapticPattern::add_event, DEFVAL(0.0), DEFVAL(1.0), DEFVAL(0.5));
	ClassDB::bind_method(D_METHOD("remove_event", "index"), &HapticPattern::remove_event);
	ClassDB::bind_method(D_METHOD("clear_events"), &HapticPattern::clear_events);

	ClassDB::bind_method(D_METHOD("set_event_time", "index", "time"), &HapticPattern::set_event_time);
	ClassDB::bind_method(D_METHOD("get_event_time", "index"), &HapticPattern::get_event_time);
	ClassDB::bind_method(D_METHOD("set_event_type", "index", "type"), &HapticPattern::set_event_type);
	ClassDB::bind_method(D_METHOD("get_event_type", "index"), &HapticPattern::get_event_type);
	ClassDB::bind_method(D_METHOD("set_event_duration", "index", "duration"), &HapticPattern::set_event_duration);
	ClassDB::bind_method(D_METHOD("get_event_duration", "index"), &HapticPattern::get_event_duration);
	ClassDB::bind_method(D_METHOD("set_event_intensity", "index", "intensity"), &HapticPattern::set_event_intensity);
	ClassDB::bind_method(D_METHOD("get_event_intensity", "index"), &HapticPattern::get_event_intensity);
	ClassDB::bind_method(D_METHOD("set_event_sharpness", "index", "sharpness"), &HapticPattern::set_event_sharpness);
	ClassDB::bind_method(D_METHOD("get_event_sharpness", "index"), &HapticPattern::get_event_sharpness);
	ClassDB::bind_method(D_METHOD("set_event_attack", "index", "attack"), &HapticPattern::set_event_attack);
	ClassDB::bind_method(D_METHOD("get_event_attack", "index"), &HapticPattern::get_event_attack);
	ClassDB::bind_method(D_METHOD("set_event_decay", "index", "decay"), &HapticPattern::set_event_decay);
	ClassDB::bind_method(D_METHOD("get_event_decay", "index"), &HapticPattern::get_event_decay);
	ClassDB::bind_method(D_METHOD("set_event_release", "index", "release"), &HapticPattern::set_event_release);
	ClassDB::bind_method(D_METHOD("get_event_release", "index"), &HapticPattern::get_event_release);
	ClassDB::bind_method(D_METHOD("set_event_sustained", "index", "sustained"), &HapticPattern::set_event_sustained);
	ClassDB::bind_method(D_METHOD("is_event_sustained", "index"), &HapticPattern::is_event_sustained);

	ClassDB::bind_method(D_METHOD("set_intensity_curve", "curve"), &HapticPattern::set_intensity_curve);
	ClassDB::bind_method(D_METHOD("get_intensity_curve"), &HapticPattern::get_intensity_curve);
	ClassDB::bind_method(D_METHOD("set_sharpness_curve", "curve"), &HapticPattern::set_sharpness_curve);
	ClassDB::bind_method(D_METHOD("get_sharpness_curve"), &HapticPattern::get_sharpness_curve);
	ClassDB::bind_method(D_METHOD("sample_intensity_scale", "time"), &HapticPattern::sample_intensity_scale);
	ClassDB::bind_method(D_METHOD("sample_sharpness_offset", "time"), &HapticPattern::sample_sharpness_offset);

	ClassDB::bind_method(D_METHOD("set_usage", "usage"), &HapticPattern::set_usage);
	ClassDB::bind_method(D_METHOD("get_usage"), &HapticPattern::get_usage);
	ClassDB::bind_method(D_METHOD("get_length"), &HapticPattern::get_length);

	ClassDB::bind_method(D_METHOD("parse_ahap", "json"), &HapticPattern::parse_ahap);
	ClassDB::bind_method(D_METHOD("to_ahap"), &HapticPattern::to_ahap);
	ClassDB::bind_static_method("HapticPattern", D_METHOD("create_from_ahap", "json"), &HapticPattern::create_from_ahap);

	ADD_ARRAY_COUNT("Events", "event_count", "set_event_count", "get_event_count", "events/");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "intensity_curve"), "set_intensity_curve", "get_intensity_curve");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_VECTOR2_ARRAY, "sharpness_curve"), "set_sharpness_curve", "get_sharpness_curve");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "usage", PROPERTY_HINT_ENUM, "Gameplay,Interface"), "set_usage", "get_usage");

	BIND_ENUM_CONSTANT(EVENT_TRANSIENT);
	BIND_ENUM_CONSTANT(EVENT_CONTINUOUS);
	BIND_ENUM_CONSTANT(USAGE_GAMEPLAY);
	BIND_ENUM_CONSTANT(USAGE_INTERFACE);
}

// .ahap loader.

Ref<Resource> ResourceFormatLoaderAHAP::load(const String &p_path, const String &p_original_path, Error *r_error, bool p_use_sub_threads, float *r_progress, CacheMode p_cache_mode) {
	if (r_error) {
		*r_error = ERR_FILE_CANT_OPEN;
	}
	if (!FileAccess::exists(p_path)) {
		if (r_error) {
			*r_error = ERR_FILE_NOT_FOUND;
		}
		return Ref<Resource>();
	}
	Ref<HapticPattern> pattern;
	pattern.instantiate();
	const Error err = pattern->parse_ahap(FileAccess::get_file_as_string(p_path));
	if (r_error) {
		*r_error = err;
	}
	if (err != OK) {
		ERR_PRINT(vformat("Error parsing AHAP file '%s'.", p_path));
		return Ref<Resource>();
	}
	return pattern;
}

void ResourceFormatLoaderAHAP::get_recognized_extensions(List<String> *p_extensions) const {
	p_extensions->push_back("ahap");
}

bool ResourceFormatLoaderAHAP::handles_type(const String &p_type) const {
	return p_type == "HapticPattern";
}

String ResourceFormatLoaderAHAP::get_resource_type(const String &p_path) const {
	return p_path.has_extension("ahap") ? "HapticPattern" : "";
}
