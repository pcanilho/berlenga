/**************************************************************************/
/*  audio_session.h                                                       */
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

#include "core/object/object.h"
#include "core/variant/type_info.h"

// How a mobile game shares the device's audio: category (iOS AVAudioSession, Android audio focus), interruptions,
// output routes, and the "other audio is playing" hint. Platforms implement the OS::audio_session_* hooks and report
// events through the notify_* methods from any thread; signals are emitted on the main thread. No-op on desktop and
// web. See docs/ideas/mobile-haptics-audio-session.md.
class AudioSession : public Object {
	GDCLASS(AudioSession, Object);

	static inline AudioSession *singleton = nullptr;

public:
	// Same values as the audio/general/ios/session_category setting.
	enum Category {
		CATEGORY_AMBIENT = 0,
		CATEGORY_MULTI_ROUTE = 1,
		CATEGORY_PLAY_AND_RECORD = 2,
		CATEGORY_PLAYBACK = 3,
		CATEGORY_RECORD = 4,
		CATEGORY_SOLO_AMBIENT = 5,
		CATEGORY_MAX,
	};

	enum CategoryOptions {
		OPTION_MIX_WITH_OTHERS = 1 << 0,
		OPTION_DUCK_OTHERS = 1 << 1,
	};

	enum Route {
		ROUTE_UNKNOWN,
		ROUTE_SPEAKER,
		ROUTE_WIRED_HEADPHONES,
		ROUTE_BLUETOOTH,
		ROUTE_AIRPLAY_CAST,
		ROUTE_USB,
		ROUTE_HDMI,
		ROUTE_RECEIVER, // Phone earpiece.
		ROUTE_OTHER,
	};

	enum RouteChangeReason {
		ROUTE_CHANGE_UNKNOWN,
		ROUTE_CHANGE_NEW_DEVICE,
		ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE, // Headphones pulled (iOS OldDeviceUnavailable, Android BECOMING_NOISY).
		ROUTE_CHANGE_CATEGORY_CHANGE,
		ROUTE_CHANGE_OVERRIDE,
		ROUTE_CHANGE_OTHER,
	};

private:
	Category category = CATEGORY_AMBIENT;
	uint32_t options = 0;
	bool category_set = false;

	bool interrupted = false;
	bool secondary_hint = false;
	bool output_paused_by_route = false;

	int silenced_bus = -1;
	bool silenced_bus_was_muted = false;

	void _emit_interruption_began();
	void _emit_interruption_ended(bool p_should_resume);
	void _emit_route_changed(int p_reason);
	void _emit_secondary_audio_hint(bool p_silence);

protected:
	static void _bind_methods();

public:
	static AudioSession *get_singleton() { return singleton; }

	bool is_supported() const;

	void set_category(Category p_category, int p_options = 0);
	Category get_category() const;
	int get_category_options() const;

	bool is_other_audio_playing() const;
	bool get_secondary_audio_hint() const;
	bool is_interrupted() const;
	Route get_output_route() const;

	// Output paused by pause_on_headphones_unplugged; resume_output() plays again.
	bool is_output_paused() const;
	void resume_output();

	// From platform code, any thread. notify_category_applied() records what the platform set at startup.
	void notify_category_applied(Category p_category, int p_options);
	void notify_interruption_began();
	void notify_interruption_ended(bool p_should_resume);
	void notify_route_changed(RouteChangeReason p_reason);
	void notify_secondary_audio_hint(bool p_silence);

	AudioSession();
	~AudioSession();
};

VARIANT_ENUM_CAST(AudioSession::Category);
VARIANT_ENUM_CAST(AudioSession::CategoryOptions);
VARIANT_ENUM_CAST(AudioSession::Route);
VARIANT_ENUM_CAST(AudioSession::RouteChangeReason);
