/**************************************************************************/
/*  shot_list.h                                                           */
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

#include "scene/main/node.h"
#include "scene/resources/animation.h"

class AnimationPlayer;
class Camera3D;

// Named camera shots for stills and clips (docs/ideas/editor-tools.md, round 4), as Unreal's Sequencer shots and
// Movie Render Queue or Unity's Timeline and Recorder: each shot is an animation in the player's "shots" library
// keying the camera's transform and field of view (a still is one key). Run the scene with `-- --shot=NAME` (and
// `--pt` for path traced) under Movie Maker (`--write-movie`, `--fixed-fps`): the camera turns current, the path
// tracer gets ready, warmup_frames settle the temporal effects, the shot plays and the game quits. The last frame of a
// still, or the last get_frame_count() frames of a clip, are the shot.
class ShotList : public Node {
	GDCLASS(ShotList, Node);

public:
	static constexpr const char *LIBRARY = "shots";

private:
	NodePath player_path;
	NodePath camera_path;
	int fps = 24;
	Vector2i resolution = Vector2i(1920, 1080);
	int warmup_frames = 24;
	int spp = 16;

	// Running a shot.
	enum Phase {
		PHASE_NONE,
		PHASE_PATH_TRACER,
		PHASE_WARMUP,
		PHASE_PLAY,
	};
	Phase phase = PHASE_NONE;
	String running;
	int waited = 0;

	void _start(const String &p_shot, bool p_path_traced);
	void _step();
	Ref<Animation> _shot(const String &p_name) const;
	String _track_path(const String &p_property) const;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_player(const NodePath &p_path);
	NodePath get_player() const { return player_path; }
	void set_camera(const NodePath &p_path);
	NodePath get_camera() const { return camera_path; }
	void set_fps(int p_fps);
	int get_fps() const { return fps; }
	void set_resolution(const Vector2i &p_resolution);
	Vector2i get_resolution() const { return resolution; }
	void set_warmup_frames(int p_frames);
	int get_warmup_frames() const { return warmup_frames; }
	void set_spp(int p_spp);
	int get_spp() const { return spp; }

	AnimationPlayer *get_player_node() const;
	Camera3D *get_camera_node() const;

	PackedStringArray get_shot_names() const;
	bool has_shot(const String &p_name) const;
	// A new shot: one key of p_transform and p_fov (a still). Returns false if p_name is taken.
	bool add_shot(const String &p_name, const Transform3D &p_transform, float p_fov);
	// The next key of shot p_name, p_after seconds after its last.
	void add_key(const String &p_name, const Transform3D &p_transform, float p_fov, float p_after = 2.0f);
	void remove_shot(const String &p_name);
	// Removes shot p_name's last key (not its first): the undo of add_key.
	void remove_last_key(const String &p_name);
	float get_shot_length(const String &p_name) const;
	// The frames a render of the shot keeps: 1 for a still, the clip's length at fps plus its first frame.
	int get_frame_count(const String &p_name) const;
	Transform3D get_shot_start(const String &p_name) const;
	// Puts the camera at the shot's time p_time (the editor's view of a shot).
	void seek(const String &p_name, float p_time);

	PackedStringArray get_configuration_warnings() const override;
};
