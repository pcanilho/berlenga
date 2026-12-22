/**************************************************************************/
/*  audio_session.cpp                                                     */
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

#include "audio_session.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "servers/audio/audio_server.h"

bool AudioSession::is_supported() const {
	return OS::get_singleton()->audio_session_is_supported();
}

void AudioSession::set_category(Category p_category, int p_options) {
	ERR_FAIL_INDEX((int)p_category, (int)CATEGORY_MAX);
	category = p_category;
	options = uint32_t(p_options);
	category_set = true;
	OS::get_singleton()->audio_session_set_category(p_category, options);
}

AudioSession::Category AudioSession::get_category() const {
	return category;
}

int AudioSession::get_category_options() const {
	return int(options);
}

bool AudioSession::is_other_audio_playing() const {
	return OS::get_singleton()->audio_session_is_other_audio_playing();
}

bool AudioSession::get_secondary_audio_hint() const {
	return secondary_hint;
}

bool AudioSession::is_interrupted() const {
	return interrupted;
}

AudioSession::Route AudioSession::get_output_route() const {
	const int route = OS::get_singleton()->audio_session_get_output_route();
	return (route >= ROUTE_UNKNOWN && route <= ROUTE_OTHER) ? Route(route) : ROUTE_UNKNOWN;
}

bool AudioSession::is_output_paused() const {
	return output_paused_by_route;
}

void AudioSession::resume_output() {
	if (output_paused_by_route) {
		output_paused_by_route = false;
		OS::get_singleton()->audio_session_set_output_paused(false);
	}
}

void AudioSession::notify_category_applied(Category p_category, int p_options) {
	if (!category_set) {
		category = p_category;
		options = uint32_t(p_options);
	}
}

void AudioSession::notify_interruption_began() {
	callable_mp(this, &AudioSession::_emit_interruption_began).call_deferred();
}

void AudioSession::notify_interruption_ended(bool p_should_resume) {
	callable_mp(this, &AudioSession::_emit_interruption_ended).call_deferred(p_should_resume);
}

void AudioSession::notify_route_changed(RouteChangeReason p_reason) {
	callable_mp(this, &AudioSession::_emit_route_changed).call_deferred(int(p_reason));
}

void AudioSession::notify_secondary_audio_hint(bool p_silence) {
	callable_mp(this, &AudioSession::_emit_secondary_audio_hint).call_deferred(p_silence);
}

void AudioSession::_emit_interruption_began() {
	interrupted = true;
	emit_signal(SNAME("interruption_began"));
}

void AudioSession::_emit_interruption_ended(bool p_should_resume) {
	interrupted = false;
	emit_signal(SNAME("interruption_ended"), p_should_resume);
}

void AudioSession::_emit_route_changed(int p_reason) {
	if (p_reason == ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE && !output_paused_by_route && bool(GLOBAL_GET("audio/general/mobile/pause_on_headphones_unplugged"))) {
		output_paused_by_route = true;
		OS::get_singleton()->audio_session_set_output_paused(true);
	}
	emit_signal(SNAME("route_changed"), p_reason);
}

void AudioSession::_emit_secondary_audio_hint(bool p_silence) {
	if (p_silence == secondary_hint) {
		return;
	}
	secondary_hint = p_silence;

	// Apple's guidance for the Ambient category: mute the game's own music, not its effects, while the user's
	// music plays.
	AudioServer *as = AudioServer::get_singleton();
	if (as) {
		if (p_silence) {
			const String bus_name = GLOBAL_GET("audio/general/mobile/silence_bus_on_other_audio");
			const int bus = bus_name.is_empty() ? -1 : as->get_bus_index(bus_name);
			if (bus >= 0) {
				silenced_bus = bus;
				silenced_bus_was_muted = as->is_bus_mute(bus);
				as->set_bus_mute(bus, true);
			}
		} else if (silenced_bus >= 0) {
			if (silenced_bus < as->get_bus_count()) {
				as->set_bus_mute(silenced_bus, silenced_bus_was_muted);
			}
			silenced_bus = -1;
		}
	}
	emit_signal(SNAME("secondary_audio_hint_changed"), p_silence);
}

void AudioSession::_bind_methods() {
	ClassDB::bind_method(D_METHOD("is_supported"), &AudioSession::is_supported);
	ClassDB::bind_method(D_METHOD("set_category", "category", "options"), &AudioSession::set_category, DEFVAL(0));
	ClassDB::bind_method(D_METHOD("get_category"), &AudioSession::get_category);
	ClassDB::bind_method(D_METHOD("get_category_options"), &AudioSession::get_category_options);
	ClassDB::bind_method(D_METHOD("is_other_audio_playing"), &AudioSession::is_other_audio_playing);
	ClassDB::bind_method(D_METHOD("get_secondary_audio_hint"), &AudioSession::get_secondary_audio_hint);
	ClassDB::bind_method(D_METHOD("is_interrupted"), &AudioSession::is_interrupted);
	ClassDB::bind_method(D_METHOD("get_output_route"), &AudioSession::get_output_route);
	ClassDB::bind_method(D_METHOD("is_output_paused"), &AudioSession::is_output_paused);
	ClassDB::bind_method(D_METHOD("resume_output"), &AudioSession::resume_output);

	ADD_SIGNAL(MethodInfo("interruption_began"));
	ADD_SIGNAL(MethodInfo("interruption_ended", PropertyInfo(Variant::BOOL, "should_resume")));
	ADD_SIGNAL(MethodInfo("route_changed", PropertyInfo(Variant::INT, "reason", PROPERTY_HINT_ENUM, "Unknown,New Device,Old Device Unavailable,Category Change,Override,Other")));
	ADD_SIGNAL(MethodInfo("secondary_audio_hint_changed", PropertyInfo(Variant::BOOL, "silence")));

	BIND_ENUM_CONSTANT(CATEGORY_AMBIENT);
	BIND_ENUM_CONSTANT(CATEGORY_MULTI_ROUTE);
	BIND_ENUM_CONSTANT(CATEGORY_PLAY_AND_RECORD);
	BIND_ENUM_CONSTANT(CATEGORY_PLAYBACK);
	BIND_ENUM_CONSTANT(CATEGORY_RECORD);
	BIND_ENUM_CONSTANT(CATEGORY_SOLO_AMBIENT);
	BIND_ENUM_CONSTANT(CATEGORY_MAX);

	BIND_ENUM_CONSTANT(OPTION_MIX_WITH_OTHERS);
	BIND_ENUM_CONSTANT(OPTION_DUCK_OTHERS);

	BIND_ENUM_CONSTANT(ROUTE_UNKNOWN);
	BIND_ENUM_CONSTANT(ROUTE_SPEAKER);
	BIND_ENUM_CONSTANT(ROUTE_WIRED_HEADPHONES);
	BIND_ENUM_CONSTANT(ROUTE_BLUETOOTH);
	BIND_ENUM_CONSTANT(ROUTE_AIRPLAY_CAST);
	BIND_ENUM_CONSTANT(ROUTE_USB);
	BIND_ENUM_CONSTANT(ROUTE_HDMI);
	BIND_ENUM_CONSTANT(ROUTE_RECEIVER);
	BIND_ENUM_CONSTANT(ROUTE_OTHER);

	BIND_ENUM_CONSTANT(ROUTE_CHANGE_UNKNOWN);
	BIND_ENUM_CONSTANT(ROUTE_CHANGE_NEW_DEVICE);
	BIND_ENUM_CONSTANT(ROUTE_CHANGE_OLD_DEVICE_UNAVAILABLE);
	BIND_ENUM_CONSTANT(ROUTE_CHANGE_CATEGORY_CHANGE);
	BIND_ENUM_CONSTANT(ROUTE_CHANGE_OVERRIDE);
	BIND_ENUM_CONSTANT(ROUTE_CHANGE_OTHER);
}

AudioSession::AudioSession() {
	singleton = this;
}

AudioSession::~AudioSession() {
	singleton = nullptr;
}
