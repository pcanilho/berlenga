/**************************************************************************/
/*  shot_list.cpp                                                         */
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

#include "shot_list.h"

#include "core/config/engine.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "scene/main/scene_tree.h"
#include "core/os/os.h"
#include "scene/3d/camera_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"
#include "scene/resources/animation_library.h"
#include "scene/resources/environment.h"
#include "scene/resources/3d/world_3d.h"
#include "servers/rendering/rendering_server.h"

void ShotList::set_player(const NodePath &p_path) {
	player_path = p_path;
	update_configuration_warnings();
}

void ShotList::set_camera(const NodePath &p_path) {
	camera_path = p_path;
	update_configuration_warnings();
}

void ShotList::set_fps(int p_fps) {
	fps = CLAMP(p_fps, 1, 240);
}

void ShotList::set_resolution(const Vector2i &p_resolution) {
	resolution = p_resolution.max(Vector2i(16, 16));
}

void ShotList::set_warmup_frames(int p_frames) {
	warmup_frames = MAX(p_frames, 0);
}

void ShotList::set_spp(int p_spp) {
	spp = MAX(p_spp, 1);
}

AnimationPlayer *ShotList::get_player_node() const {
	return is_inside_tree() ? Object::cast_to<AnimationPlayer>(get_node_or_null(player_path)) : nullptr;
}

Camera3D *ShotList::get_camera_node() const {
	return is_inside_tree() ? Object::cast_to<Camera3D>(get_node_or_null(camera_path)) : nullptr;
}

Ref<Animation> ShotList::_shot(const String &p_name) const {
	AnimationPlayer *ap = get_player_node();
	if (!ap || !ap->has_animation_library(LIBRARY)) {
		return Ref<Animation>();
	}
	const Ref<AnimationLibrary> lib = ap->get_animation_library(LIBRARY);
	return lib->has_animation(p_name) ? lib->get_animation(p_name) : Ref<Animation>();
}

PackedStringArray ShotList::get_shot_names() const {
	PackedStringArray out;
	AnimationPlayer *ap = get_player_node();
	if (ap && ap->has_animation_library(LIBRARY)) {
		LocalVector<StringName> names;
		ap->get_animation_library(LIBRARY)->get_animation_list(&names);
		for (const StringName &n : names) {
			out.push_back(n);
		}
	}
	return out;
}

bool ShotList::has_shot(const String &p_name) const {
	return _shot(p_name).is_valid();
}

// The camera's property as the player's tracks name it (paths from the player's root node).
String ShotList::_track_path(const String &p_property) const {
	AnimationPlayer *ap = get_player_node();
	Camera3D *cam = get_camera_node();
	ERR_FAIL_COND_V(!ap || !cam, String());
	Node *root = ap->get_node_or_null(ap->get_root_node());
	ERR_FAIL_NULL_V(root, String());
	return String(root->get_path_to(cam)) + ":" + p_property;
}

bool ShotList::add_shot(const String &p_name, const Transform3D &p_transform, float p_fov) {
	AnimationPlayer *ap = get_player_node();
	ERR_FAIL_COND_V_MSG(!ap || !get_camera_node(), false, "ShotList needs its player and camera.");
	ERR_FAIL_COND_V(p_name.is_empty() || !AnimationLibrary::is_valid_animation_name(p_name), false);
	if (!ap->has_animation_library(LIBRARY)) {
		Ref<AnimationLibrary> lib;
		lib.instantiate();
		ap->add_animation_library(LIBRARY, lib);
	}
	const Ref<AnimationLibrary> lib = ap->get_animation_library(LIBRARY);
	if (lib->has_animation(p_name)) {
		return false;
	}
	Ref<Animation> a;
	a.instantiate();
	a->set_length(0.0);
	const int t = a->add_track(Animation::TYPE_VALUE);
	a->track_set_path(t, NodePath(_track_path("transform")));
	a->value_track_set_update_mode(t, Animation::UPDATE_CONTINUOUS);
	a->track_insert_key(t, 0.0, p_transform);
	const int f = a->add_track(Animation::TYPE_VALUE);
	a->track_set_path(f, NodePath(_track_path("fov")));
	a->value_track_set_update_mode(f, Animation::UPDATE_CONTINUOUS);
	a->track_insert_key(f, 0.0, p_fov);
	lib->add_animation(p_name, a);
	return true;
}

void ShotList::add_key(const String &p_name, const Transform3D &p_transform, float p_fov, float p_after) {
	const Ref<Animation> a = _shot(p_name);
	ERR_FAIL_COND_MSG(a.is_null() || a->get_track_count() < 2, vformat("No shot %s.", p_name));
	const double t = a->get_length() + MAX(p_after, 0.05f);
	a->track_insert_key(0, t, p_transform);
	a->track_insert_key(1, t, p_fov);
	a->set_length(t);
}

void ShotList::remove_shot(const String &p_name) {
	AnimationPlayer *ap = get_player_node();
	if (ap && ap->has_animation_library(LIBRARY)) {
		ap->get_animation_library(LIBRARY)->remove_animation(p_name);
	}
}

void ShotList::remove_last_key(const String &p_name) {
	const Ref<Animation> a = _shot(p_name);
	if (a.is_null() || a->get_track_count() < 2 || a->track_get_key_count(0) < 2) {
		return;
	}
	for (int t = 0; t < 2; t++) {
		a->track_remove_key(t, a->track_get_key_count(t) - 1);
	}
	a->set_length(a->track_get_key_time(0, a->track_get_key_count(0) - 1));
}

float ShotList::get_shot_length(const String &p_name) const {
	const Ref<Animation> a = _shot(p_name);
	return a.is_valid() ? float(a->get_length()) : 0.0f;
}

int ShotList::get_frame_count(const String &p_name) const {
	const float len = get_shot_length(p_name);
	return len <= 0.0f ? 1 : int(Math::round(len * fps)) + 1;
}

Transform3D ShotList::get_shot_start(const String &p_name) const {
	const Ref<Animation> a = _shot(p_name);
	if (a.is_null() || a->get_track_count() < 1 || a->track_get_key_count(0) < 1) {
		return Transform3D();
	}
	return a->track_get_key_value(0, 0);
}

void ShotList::seek(const String &p_name, float p_time) {
	AnimationPlayer *ap = get_player_node();
	ERR_FAIL_COND(!ap || !has_shot(p_name));
	ap->play(String(LIBRARY) + "/" + p_name);
	ap->seek(p_time, true);
	ap->pause();
}

void ShotList::_start(const String &p_shot, bool p_path_traced) {
	Camera3D *cam = get_camera_node();
	ERR_FAIL_COND_MSG(!cam || !has_shot(p_shot), vformat("ShotList: no shot %s (shots: %s).", p_shot, String(", ").join(get_shot_names())));
	running = p_shot;
	cam->make_current();
	seek(p_shot, 0.0f);
	// The environment the camera sees: its own, else the world's.
	Ref<Environment> env = cam->get_environment();
	if (env.is_null() && cam->get_world_3d().is_valid()) {
		env = cam->get_world_3d()->get_environment();
		if (env.is_null()) {
			env = cam->get_world_3d()->get_fallback_environment();
		}
	}
	if (env.is_valid()) {
		env->set_pathtracing_enabled(p_path_traced);
		if (p_path_traced) {
			env->set_pathtracing_samples_per_pixel(spp);
		}
	}
	phase = p_path_traced ? PHASE_PATH_TRACER : PHASE_WARMUP;
	waited = 0;
	print_line(vformat("ShotList: %s, %s, %d frame(s) kept after %d warm-up.", p_shot, p_path_traced ? "path traced" : "raster", get_frame_count(p_shot), warmup_frames));
	set_process_internal(true);
}

void ShotList::_step() {
	switch (phase) {
		case PHASE_NONE:
			return;
		case PHASE_PATH_TRACER: {
			// Acceleration structures and shaders first, as the benches wait (at most 400 frames).
			if (RS::get_singleton()->is_pathtracing_ready() || ++waited > 400) {
				phase = PHASE_WARMUP;
				waited = 0;
			}
		} break;
		case PHASE_WARMUP: {
			if (++waited >= warmup_frames) {
				phase = PHASE_PLAY;
				waited = 0;
				AnimationPlayer *ap = get_player_node();
				if (get_shot_length(running) > 0.0f && ap) {
					ap->play(String(LIBRARY) + "/" + running);
				}
			}
		} break;
		case PHASE_PLAY: {
			// A still is its warm-up's last frame plus this one; a clip ends when the player has passed its length.
			if (++waited >= get_frame_count(running)) {
				phase = PHASE_NONE;
				set_process_internal(false);
				get_tree()->quit();
			}
		} break;
	}
}

void ShotList::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_READY: {
			if (Engine::get_singleton()->is_editor_hint()) {
				return;
			}
			String shot;
			bool pt = false;
			for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
				if (a.begins_with("--shot=")) {
					shot = a.get_slicec('=', 1);
				} else if (a == "--pt") {
					pt = true;
				}
			}
			if (!shot.is_empty()) {
				callable_mp(this, &ShotList::_start).call_deferred(shot, pt);
			}
		} break;
		case NOTIFICATION_INTERNAL_PROCESS: {
			_step();
		} break;
	}
}

PackedStringArray ShotList::get_configuration_warnings() const {
	PackedStringArray w = Node::get_configuration_warnings();
	if (is_inside_tree() && !get_player_node()) {
		w.push_back(RTR("Set player to an AnimationPlayer: its \"shots\" library holds the shots."));
	}
	if (is_inside_tree() && !get_camera_node()) {
		w.push_back(RTR("Set camera to the Camera3D the shots move."));
	}
	return w;
}

void ShotList::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_player", "path"), &ShotList::set_player);
	ClassDB::bind_method(D_METHOD("get_player"), &ShotList::get_player);
	ClassDB::bind_method(D_METHOD("set_camera", "path"), &ShotList::set_camera);
	ClassDB::bind_method(D_METHOD("get_camera"), &ShotList::get_camera);
	ClassDB::bind_method(D_METHOD("set_fps", "fps"), &ShotList::set_fps);
	ClassDB::bind_method(D_METHOD("get_fps"), &ShotList::get_fps);
	ClassDB::bind_method(D_METHOD("set_resolution", "resolution"), &ShotList::set_resolution);
	ClassDB::bind_method(D_METHOD("get_resolution"), &ShotList::get_resolution);
	ClassDB::bind_method(D_METHOD("set_warmup_frames", "frames"), &ShotList::set_warmup_frames);
	ClassDB::bind_method(D_METHOD("get_warmup_frames"), &ShotList::get_warmup_frames);
	ClassDB::bind_method(D_METHOD("set_spp", "spp"), &ShotList::set_spp);
	ClassDB::bind_method(D_METHOD("get_spp"), &ShotList::get_spp);
	ClassDB::bind_method(D_METHOD("get_shot_names"), &ShotList::get_shot_names);
	ClassDB::bind_method(D_METHOD("has_shot", "name"), &ShotList::has_shot);
	ClassDB::bind_method(D_METHOD("add_shot", "name", "transform", "fov"), &ShotList::add_shot);
	ClassDB::bind_method(D_METHOD("add_key", "name", "transform", "fov", "after"), &ShotList::add_key, DEFVAL(2.0f));
	ClassDB::bind_method(D_METHOD("remove_shot", "name"), &ShotList::remove_shot);
	ClassDB::bind_method(D_METHOD("remove_last_key", "name"), &ShotList::remove_last_key);
	ClassDB::bind_method(D_METHOD("get_shot_length", "name"), &ShotList::get_shot_length);
	ClassDB::bind_method(D_METHOD("get_frame_count", "name"), &ShotList::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_shot_start", "name"), &ShotList::get_shot_start);
	ClassDB::bind_method(D_METHOD("seek", "name", "time"), &ShotList::seek);
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "player", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "AnimationPlayer"), "set_player", "get_player");
	ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "camera", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Camera3D"), "set_camera", "get_camera");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "fps", PROPERTY_HINT_RANGE, "1,240,1,suffix:FPS"), "set_fps", "get_fps");
	ADD_PROPERTY(PropertyInfo(Variant::VECTOR2I, "resolution", PROPERTY_HINT_NONE, "suffix:px"), "set_resolution", "get_resolution");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "warmup_frames", PROPERTY_HINT_RANGE, "0,1000,1"), "set_warmup_frames", "get_warmup_frames");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "spp", PROPERTY_HINT_RANGE, "1,4096,1"), "set_spp", "get_spp");
}
