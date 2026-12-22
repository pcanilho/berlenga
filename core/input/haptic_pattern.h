/**************************************************************************/
/*  haptic_pattern.h                                                      */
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

#include "core/io/resource.h"
#include "core/io/resource_loader.h"
#include "core/templates/local_vector.h"

// A haptic pattern in the Core Haptics model: transient and continuous events with intensity and sharpness, plus
// intensity and sharpness control curves over time. Round-trips Apple's AHAP JSON. See
// docs/ideas/mobile-haptics-audio-session.md.
class HapticPattern : public Resource {
	GDCLASS(HapticPattern, Resource);

public:
	enum EventType {
		EVENT_TRANSIENT,
		EVENT_CONTINUOUS,
	};

	enum Usage {
		USAGE_GAMEPLAY, // Android VibrationAttributes.USAGE_MEDIA.
		USAGE_INTERFACE, // Android VibrationAttributes.USAGE_TOUCH.
	};

	struct Event {
		double time = 0.0;
		EventType type = EVENT_TRANSIENT;
		double duration = 0.0; // Continuous only.
		float intensity = 1.0f;
		float sharpness = 0.5f;
		float attack = 0.0f;
		float decay = 0.0f;
		float release = 0.0f;
		bool sustained = true;
	};

	// Core Haptics limits a continuous event to 30 s.
	static constexpr double MAX_CONTINUOUS_DURATION = 30.0;

private:
	LocalVector<Event> events;
	PackedVector2Array intensity_curve; // (time, scale 0..1), AHAP HapticIntensityControl.
	PackedVector2Array sharpness_curve; // (time, offset -1..1), AHAP HapticSharpnessControl.
	Usage usage = USAGE_GAMEPLAY;

	static float _sample_curve(const PackedVector2Array &p_curve, double p_time, float p_default);

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	void set_event_count(int p_count);
	int get_event_count() const;
	int add_event(double p_time, EventType p_type, double p_duration = 0.0, float p_intensity = 1.0f, float p_sharpness = 0.5f);
	void remove_event(int p_index);
	void clear_events();

	void set_event_time(int p_index, double p_time);
	double get_event_time(int p_index) const;
	void set_event_type(int p_index, EventType p_type);
	EventType get_event_type(int p_index) const;
	void set_event_duration(int p_index, double p_duration);
	double get_event_duration(int p_index) const;
	void set_event_intensity(int p_index, float p_intensity);
	float get_event_intensity(int p_index) const;
	void set_event_sharpness(int p_index, float p_sharpness);
	float get_event_sharpness(int p_index) const;
	void set_event_attack(int p_index, float p_attack);
	float get_event_attack(int p_index) const;
	void set_event_decay(int p_index, float p_decay);
	float get_event_decay(int p_index) const;
	void set_event_release(int p_index, float p_release);
	float get_event_release(int p_index) const;
	void set_event_sustained(int p_index, bool p_sustained);
	bool is_event_sustained(int p_index) const;

	const Event &get_event(int p_index) const;
	// Events sorted by start time (stable), for the platform translators.
	LocalVector<Event> get_sorted_events() const;

	void set_intensity_curve(const PackedVector2Array &p_curve);
	PackedVector2Array get_intensity_curve() const;
	void set_sharpness_curve(const PackedVector2Array &p_curve);
	PackedVector2Array get_sharpness_curve() const;

	// Linear interpolation between control points, held flat before the first and after the last point. Two points
	// with the same time make a step.
	float sample_intensity_scale(double p_time) const;
	float sample_sharpness_offset(double p_time) const;

	void set_usage(Usage p_usage);
	Usage get_usage() const;

	// End of the last event or curve point, in seconds.
	double get_length() const;

	Error parse_ahap(const String &p_json);
	String to_ahap() const;
	static Ref<HapticPattern> create_from_ahap(const String &p_json);
};

VARIANT_ENUM_CAST(HapticPattern::EventType);
VARIANT_ENUM_CAST(HapticPattern::Usage);

// Loads Apple Haptic and Audio Pattern (.ahap) files as HapticPattern resources.
class ResourceFormatLoaderAHAP : public ResourceFormatLoader {
	GDSOFTCLASS(ResourceFormatLoaderAHAP, ResourceFormatLoader);

public:
	virtual Ref<Resource> load(const String &p_path, const String &p_original_path = "", Error *r_error = nullptr, bool p_use_sub_threads = false, float *r_progress = nullptr, CacheMode p_cache_mode = CACHE_MODE_REUSE) override;
	virtual void get_recognized_extensions(List<String> *p_extensions) const override;
	virtual bool handles_type(const String &p_type) const override;
	virtual String get_resource_type(const String &p_path) const override;

	// Plain JSON source file: no `*.ahap.uid` file.
	virtual ResourceUID::ID get_resource_uid(const String &p_path) const override { return ResourceUID::INVALID_ID; }
	virtual bool has_custom_uid_support() const override { return true; }
};
