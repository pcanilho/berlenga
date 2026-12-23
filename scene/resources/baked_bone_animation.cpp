/**************************************************************************/
/*  baked_bone_animation.cpp                                              */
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

#include "baked_bone_animation.h"

#include "core/object/class_db.h"
#ifndef _3D_DISABLED
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/3d/skin.h"
#endif // _3D_DISABLED

#ifndef _3D_DISABLED
// For every clip, the player is seeked to each frame and the skeleton's pose read back as skin matrices in the mesh's
// space: (mesh instance)^-1 * skeleton * bone global pose * bind pose, the matrix Godot's own skinning applies. Looping
// clips take round(length * fps) frames over [0, length) (the pass wraps from the last to the first); held clips one
// more, so the last frame is the clip's end.
Error BakedBoneAnimation::bake(MeshInstance3D *p_mesh_instance, AnimationPlayer *p_player, const PackedStringArray &p_clips, float p_fps) {
	ERR_FAIL_NULL_V(p_mesh_instance, ERR_INVALID_PARAMETER);
	ERR_FAIL_NULL_V(p_player, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_clips.is_empty(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!(p_fps > 0.0f), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V_MSG(!p_mesh_instance->is_inside_tree(), ERR_UNCONFIGURED, "Bake from a MeshInstance3D in the scene tree.");
	Ref<Mesh> mesh = p_mesh_instance->get_mesh();
	ERR_FAIL_COND_V(mesh.is_null(), ERR_UNCONFIGURED);
	Skeleton3D *skeleton = Object::cast_to<Skeleton3D>(p_mesh_instance->get_node_or_null(p_mesh_instance->get_skeleton_path()));
	ERR_FAIL_NULL_V_MSG(skeleton, ERR_UNCONFIGURED, "The MeshInstance3D has no Skeleton3D.");

	// Binds: the mesh's bone indices name binds of its skin (or the skeleton's bones, with no skin).
	Ref<Skin> skin = p_mesh_instance->get_skin();
	LocalVector<int> bind_bone;
	LocalVector<Transform3D> bind_pose;
	if (skin.is_valid()) {
		for (int i = 0; i < skin->get_bind_count(); i++) {
			int bone = skin->get_bind_bone(i);
			if (bone < 0) {
				bone = skeleton->find_bone(skin->get_bind_name(i));
			}
			ERR_FAIL_COND_V_MSG(bone < 0 || bone >= skeleton->get_bone_count(), ERR_INVALID_DATA, vformat("Skin bind %d names no bone of the skeleton.", i));
			bind_bone.push_back(bone);
			bind_pose.push_back(skin->get_bind_pose(i));
		}
	} else {
		for (int i = 0; i < skeleton->get_bone_count(); i++) {
			bind_bone.push_back(i);
			bind_pose.push_back(skeleton->get_bone_global_rest(i).affine_inverse());
		}
	}
	const int binds = bind_bone.size();
	ERR_FAIL_COND_V_MSG(binds < 1 || binds > 255, ERR_INVALID_DATA, "A crowd mesh takes 1 to 255 bones.");

	// Per bind, the box of the vertices it moves (rest space): every skinned vertex lies in the hull of its binds'
	// transformed boxes, so their union over the baked frames bounds every pose.
	LocalVector<AABB> bind_box;
	LocalVector<bool> bind_used;
	bind_box.resize(binds);
	bind_used.resize(binds);
	for (int i = 0; i < binds; i++) {
		bind_used[i] = false;
	}
	for (int s = 0; s < mesh->get_surface_count(); s++) {
		const Array arrays = mesh->surface_get_arrays(s);
		const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
		const PackedInt32Array bones = arrays[Mesh::ARRAY_BONES];
		const PackedFloat32Array weights = arrays[Mesh::ARRAY_WEIGHTS];
		if (verts.is_empty() || bones.is_empty() || bones.size() != weights.size()) {
			continue;
		}
		const int per = bones.size() / verts.size();
		for (int v = 0; v < verts.size(); v++) {
			for (int k = 0; k < per; k++) {
				const int b = bones[v * per + k];
				if (weights[v * per + k] <= 0.0f || b < 0 || b >= binds) {
					continue;
				}
				if (bind_used[b]) {
					bind_box[b].expand_to(verts[v]);
				} else {
					bind_box[b] = AABB(verts[v], Vector3());
					bind_used[b] = true;
				}
			}
		}
	}

	const Transform3D to_mesh = p_mesh_instance->get_global_transform().affine_inverse() * skeleton->get_global_transform();
	for (const String &clip_name : p_clips) {
		ERR_FAIL_COND_V_MSG(!p_player->has_animation(clip_name), ERR_INVALID_PARAMETER, vformat("The AnimationPlayer has no animation \"%s\".", clip_name));
	}
	// An inactive player ignores seeks: it runs for the bake, then goes back to what it was doing.
	const bool was_active = p_player->is_active();
	const bool was_playing = p_player->is_playing();
	const StringName previous = p_player->get_assigned_animation();
	const double previous_position = was_playing ? p_player->get_current_animation_position() : 0.0;
	const float speed_scale = p_player->get_speed_scale();
	const float previous_speed = was_playing && speed_scale != 0.0f ? p_player->get_playing_speed() / speed_scale : 1.0f;
	p_player->set_active(true);
	PackedFloat32Array new_frames;
	PackedFloat32Array new_clips;
	PackedStringArray new_names;
	AABB new_bounds;
	bool have_bounds = false;
	int frame_count = 0;
	for (const String &clip_name : p_clips) {
		Ref<Animation> anim = p_player->get_animation(clip_name);
		const double length = anim->get_length();
		const bool loop = anim->get_loop_mode() != Animation::LOOP_NONE && length > 0.0;
		const int spans = MAX(1, int(Math::round(length * p_fps)));
		// A ping-pong clip's cycle is the clip forward then backward, so the pass wraps it as any loop.
		const bool pingpong = loop && anim->get_loop_mode() == Animation::LOOP_PINGPONG;
		const int count = length > 0.0 ? (loop ? (pingpong ? spans * 2 : spans) : spans + 1) : 1;
		const double step = length > 0.0 ? length / spans : 0.0;
		// No blend from the clip before: seeks advance no time, so a blend would stay in every frame.
		p_player->stop();
		p_player->play(clip_name, 0.0);
		for (int f = 0; f < count; f++) {
			p_player->seek(step * (f > spans ? spans * 2 - f : f), true, true); // Poses only: no method calls or audio.
			skeleton->force_update_all_bone_transforms();
			for (int i = 0; i < binds; i++) {
				const Transform3D m = to_mesh * skeleton->get_bone_global_pose(bind_bone[i]) * bind_pose[i];
				const float row[12] = {
					(float)m.basis.rows[0].x, (float)m.basis.rows[0].y, (float)m.basis.rows[0].z, (float)m.origin.x,
					(float)m.basis.rows[1].x, (float)m.basis.rows[1].y, (float)m.basis.rows[1].z, (float)m.origin.y,
					(float)m.basis.rows[2].x, (float)m.basis.rows[2].y, (float)m.basis.rows[2].z, (float)m.origin.z
				};
				for (float x : row) {
					new_frames.push_back(x);
				}
				if (bind_used[i]) {
					const AABB box = m.xform(bind_box[i]);
					if (have_bounds) {
						new_bounds.merge_with(box);
					} else {
						new_bounds = box;
						have_bounds = true;
					}
				}
			}
		}
		new_clips.push_back(frame_count);
		new_clips.push_back(count);
		new_clips.push_back(step > 0.0 ? float(1.0 / step) : p_fps);
		new_clips.push_back(pingpong ? 2.0f : (loop ? 1.0f : 0.0f));
		new_names.push_back(clip_name);
		frame_count += count;
	}
	p_player->stop();
	if (was_playing) {
		p_player->play(previous, 0.0, previous_speed);
		p_player->seek(previous_position, true, true);
	} else if (previous != StringName()) {
		p_player->set_assigned_animation(previous);
	}
	p_player->set_active(was_active);

	bone_count = binds;
	frames = new_frames;
	clips = new_clips;
	clip_names = new_names;
	bounds = have_bounds ? new_bounds : mesh->get_aabb();
	emit_changed();
	return OK;
}
#endif // _3D_DISABLED

void BakedBoneAnimation::set_bone_count(int p_count) {
	ERR_FAIL_COND(p_count < 0 || p_count > 255);
	bone_count = p_count;
	emit_changed();
}

void BakedBoneAnimation::set_frames(const PackedFloat32Array &p_frames) {
	frames = p_frames;
	emit_changed();
}

void BakedBoneAnimation::set_clip_names(const PackedStringArray &p_names) {
	clip_names = p_names;
}

void BakedBoneAnimation::set_clips(const PackedFloat32Array &p_clips) {
	clips = p_clips;
	emit_changed();
}

void BakedBoneAnimation::set_bounds(const AABB &p_bounds) {
	bounds = p_bounds;
	emit_changed();
}

int BakedBoneAnimation::get_frame_count() const {
	return bone_count > 0 ? frames.size() / (bone_count * 12) : 0;
}

int BakedBoneAnimation::find_clip(const StringName &p_name) const {
	return clip_names.find(p_name);
}

float BakedBoneAnimation::get_clip_length(int p_clip) const {
	ERR_FAIL_INDEX_V(p_clip, get_clip_count(), 0.0f);
	const float count = clips[p_clip * 4 + 1];
	const float spans = is_clip_looping(p_clip) ? count : MAX(count - 1.0f, 1.0f);
	return spans / MAX(clips[p_clip * 4 + 2], 1e-6f);
}

bool BakedBoneAnimation::is_clip_looping(int p_clip) const {
	ERR_FAIL_INDEX_V(p_clip, get_clip_count(), false);
	return clips[p_clip * 4 + 3] > 0.5f;
}

float BakedBoneAnimation::get_clip_time(int p_clip, float p_time) const {
	const float length = get_clip_length(p_clip);
	if (length <= 0.0f) {
		return 0.0f;
	}
	if (is_clip_looping(p_clip)) {
		const float time = Math::fposmod(p_time, length);
		// The second half of a ping-pong cycle is the animation backward.
		return clips[p_clip * 4 + 3] > 1.5f ? MIN(time, length - time) : time;
	}
	return CLAMP(p_time, 0.0f, length);
}

void BakedBoneAnimation::_bind_methods() {
#ifndef _3D_DISABLED
	ClassDB::bind_method(D_METHOD("bake", "mesh_instance", "player", "clips", "fps"), &BakedBoneAnimation::bake, DEFVAL(30.0));
#endif // _3D_DISABLED
	ClassDB::bind_method(D_METHOD("set_bone_count", "count"), &BakedBoneAnimation::set_bone_count);
	ClassDB::bind_method(D_METHOD("get_bone_count"), &BakedBoneAnimation::get_bone_count);
	ClassDB::bind_method(D_METHOD("set_frames", "frames"), &BakedBoneAnimation::set_frames);
	ClassDB::bind_method(D_METHOD("get_frames"), &BakedBoneAnimation::get_frames);
	ClassDB::bind_method(D_METHOD("set_clip_names", "names"), &BakedBoneAnimation::set_clip_names);
	ClassDB::bind_method(D_METHOD("get_clip_names"), &BakedBoneAnimation::get_clip_names);
	ClassDB::bind_method(D_METHOD("set_clips", "clips"), &BakedBoneAnimation::set_clips);
	ClassDB::bind_method(D_METHOD("get_clips"), &BakedBoneAnimation::get_clips);
	ClassDB::bind_method(D_METHOD("set_bounds", "bounds"), &BakedBoneAnimation::set_bounds);
	ClassDB::bind_method(D_METHOD("get_bounds"), &BakedBoneAnimation::get_bounds);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &BakedBoneAnimation::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_clip_count"), &BakedBoneAnimation::get_clip_count);
	ClassDB::bind_method(D_METHOD("find_clip", "name"), &BakedBoneAnimation::find_clip);
	ClassDB::bind_method(D_METHOD("get_clip_length", "clip"), &BakedBoneAnimation::get_clip_length);
	ClassDB::bind_method(D_METHOD("is_clip_looping", "clip"), &BakedBoneAnimation::is_clip_looping);
	ClassDB::bind_method(D_METHOD("get_clip_time", "clip", "time"), &BakedBoneAnimation::get_clip_time);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bone_count", PROPERTY_HINT_RANGE, "0,255,1"), "set_bone_count", "get_bone_count");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "clip_names"), "set_clip_names", "get_clip_names");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "clips"), "set_clips", "get_clips");
	ADD_PROPERTY(PropertyInfo(Variant::AABB, "bounds", PROPERTY_HINT_NONE, "suffix:m"), "set_bounds", "get_bounds");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "frames", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_frames", "get_frames");
}
