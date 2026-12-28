/**************************************************************************/
/*  baked_bone_animation.h                                                */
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

class AnimationPlayer;
class MeshInstance3D;

// Clips of a skinned mesh baked to skin matrices per frame (a bone animation texture), for MultiMesh crowds
// (MultiMesh.baked_animation, docs/ideas/mobile-animated-crowds.md). Shared by every mesh LOD of the same skin.
class BakedBoneAnimation : public Resource {
	GDCLASS(BakedBoneAnimation, Resource);

	int bone_count = 0;
	PackedFloat32Array frames; // 12 floats (three rows of the 3x4 skin matrix) per bone per frame.
	PackedStringArray clip_names;
	PackedFloat32Array clips; // Per clip: first frame, frame count, frames per second, loop (1), ping-pong cycle (2) or hold (0).
	PackedFloat32Array root_motion; // Empty, or per clip its frames plus the end of the clip, 7 floats each: position, rotation.
	AABB bounds; // Every baked pose of the mesh, in the mesh's space.

	Ref<Resource> impostor; // An AnimatedImpostor, for the crowds of the mesh it was made of.

	// The root's transform at a frame of a clip (up to the frame count: the clip's end) and at a normalised phase.
	Transform3D _root_frame(int p_clip, int p_frame) const;
	Transform3D _root_at_phase(int p_clip, double p_phase) const;

protected:
	static void _bind_methods();

public:
#ifndef _3D_DISABLED
	Error bake(MeshInstance3D *p_mesh_instance, AnimationPlayer *p_player, const PackedStringArray &p_clips, float p_fps = 60.0);
#endif // _3D_DISABLED

	void set_bone_count(int p_count);
	int get_bone_count() const { return bone_count; }
	void set_frames(const PackedFloat32Array &p_frames);
	PackedFloat32Array get_frames() const { return frames; }
	void set_clip_names(const PackedStringArray &p_names);
	PackedStringArray get_clip_names() const { return clip_names; }
	void set_clips(const PackedFloat32Array &p_clips);
	PackedFloat32Array get_clips() const { return clips; }
	void set_root_motion(const PackedFloat32Array &p_root_motion);
	PackedFloat32Array get_root_motion() const { return root_motion; }
	void set_bounds(const AABB &p_bounds);
	AABB get_bounds() const { return bounds; }
	void set_impostor(const Ref<Resource> &p_impostor);
	Ref<Resource> get_impostor() const { return impostor; }

	int get_frame_count() const;
	int get_clip_count() const { return clips.size() / 4; }
	int find_clip(const StringName &p_name) const;
	float get_clip_length(int p_clip) const;
	bool is_clip_looping(int p_clip) const;
	// Seconds into a clip at a playback time, as the GPU pass reads it (for handing an instance to a live skeleton).
	float get_clip_time(int p_clip, float p_time) const;
	bool has_root_motion() const { return !root_motion.is_empty(); }
	// How the root moves between two playback times (seconds), whole cycles included, relative to where it is at the
	// first: an instance goes to transform * delta.
	Transform3D get_root_motion_delta(int p_clip, double p_from, double p_to) const;
	// The same in phase (cycles), for blends that play two clips on one phase.
	Transform3D get_root_motion_phase_delta(int p_clip, double p_from, double p_to) const;
};
