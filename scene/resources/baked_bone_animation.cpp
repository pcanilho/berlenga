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

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#ifndef _3D_DISABLED
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/3d/skin.h"
#endif // _3D_DISABLED

#ifndef _3D_DISABLED
// The global transform, also for nodes outside the tree (a scene being imported): then relative to the topmost Node3D.
static Transform3D _global_transform(const Node3D *p_node) {
	if (p_node->is_inside_tree()) {
		return p_node->get_global_transform();
	}
	Transform3D t = p_node->get_transform();
	const Node3D *parent = p_node->get_parent_node_3d();
	return parent ? _global_transform(parent) * t : t;
}

// A skeleton outside the tree doesn't refresh its global poses when a bone moves.
static Transform3D _bone_global_pose(const Skeleton3D *p_skeleton, int p_bone) {
	if (p_skeleton->is_inside_tree()) {
		return p_skeleton->get_bone_global_pose(p_bone);
	}
	const int parent = p_skeleton->get_bone_parent(p_bone);
	return parent >= 0 ? _bone_global_pose(p_skeleton, parent) * p_skeleton->get_bone_pose(p_bone) : p_skeleton->get_bone_pose(p_bone);
}

// The transform M that carries the mesh posed in place to where the root's track puts it, in the mesh's space. With C the
// root's parent in that space, R the track's transform and P the one the root kept: C * R = M * C * P.
static void _append_root_frame(PackedFloat32Array &r_out, const Ref<Animation> &p_anim, int p_position_track, int p_rotation_track, double p_time, const MeshInstance3D *p_mesh_instance, const Node3D *p_root, int p_bone) {
	const Skeleton3D *skeleton = p_bone >= 0 ? Object::cast_to<Skeleton3D>(p_root) : nullptr;
	Transform3D parent;
	Transform3D kept;
	if (skeleton) {
		const int parent_bone = skeleton->get_bone_parent(p_bone);
		parent = _global_transform(skeleton);
		if (parent_bone >= 0) {
			parent = parent * _bone_global_pose(skeleton, parent_bone);
		}
		kept = skeleton->get_bone_pose(p_bone);
	} else {
		parent = _global_transform(p_root) * p_root->get_transform().affine_inverse();
		kept = p_root->get_transform();
	}
	Vector3 position = kept.origin;
	if (p_position_track >= 0 && p_anim->try_position_track_interpolate(p_position_track, p_time, &position) == OK && skeleton) {
		position *= skeleton->get_motion_scale();
	}
	Quaternion rotation = kept.basis.get_rotation_quaternion();
	if (p_rotation_track >= 0) {
		p_anim->try_rotation_track_interpolate(p_rotation_track, p_time, &rotation);
	}
	const Transform3D to_mesh = _global_transform(p_mesh_instance).affine_inverse() * parent;
	const Transform3D m = to_mesh * Transform3D(Basis(rotation, kept.basis.get_scale()), position) * kept.affine_inverse() * to_mesh.affine_inverse();
	const Quaternion q = m.basis.get_rotation_quaternion();
	const float values[7] = { (float)m.origin.x, (float)m.origin.y, (float)m.origin.z, (float)q.x, (float)q.y, (float)q.z, (float)q.w };
	for (float x : values) {
		r_out.push_back(x);
	}
}

// For every clip, the player is seeked to each frame and the skeleton's pose read back as skin matrices in the mesh's
// space: (mesh instance)^-1 * skeleton * bone global pose * bind pose, the matrix Godot's own skinning applies. Looping
// clips take round(length * fps) frames over [0, length) (the pass wraps from the last to the first); held clips one
// more, so the last frame is the clip's end.
Error BakedBoneAnimation::bake(MeshInstance3D *p_mesh_instance, AnimationPlayer *p_player, const PackedStringArray &p_clips, float p_fps) {
	ERR_FAIL_NULL_V(p_mesh_instance, ERR_INVALID_PARAMETER);
	ERR_FAIL_NULL_V(p_player, ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(p_clips.is_empty(), ERR_INVALID_PARAMETER);
	ERR_FAIL_COND_V(!(p_fps > 0.0f), ERR_INVALID_PARAMETER);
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

	// Root motion: the player leaves the bone or node of its root motion track where it is, so the poses play in place.
	// Its track is baked on the side, as the transform that carries the in-place mesh along the clip.
	const NodePath root_path = p_player->get_root_motion_track();
	Node3D *root_node = nullptr;
	int root_bone = -1;
	if (!root_path.is_empty()) {
		Node *player_root = p_player->get_node_or_null(p_player->get_root_node());
		ERR_FAIL_NULL_V_MSG(player_root, ERR_UNCONFIGURED, "The AnimationPlayer's root node is missing.");
		Ref<Resource> resource;
		Vector<StringName> leftover_path;
		root_node = Object::cast_to<Node3D>(player_root->get_node_and_resource(root_path, resource, leftover_path));
		ERR_FAIL_NULL_V_MSG(root_node, ERR_INVALID_DATA, vformat("The root motion track \"%s\" names no Node3D.", root_path));
		if (root_path.get_subname_count() > 0) {
			ERR_FAIL_COND_V_MSG(root_node != skeleton, ERR_INVALID_DATA, "The root motion track is on another skeleton than the mesh's.");
			root_bone = skeleton->find_bone(root_path.get_subname(0));
			ERR_FAIL_COND_V_MSG(root_bone < 0, ERR_INVALID_DATA, vformat("The root motion track \"%s\" names no bone of the skeleton.", root_path));
		}
	}

	for (const String &clip_name : p_clips) {
		ERR_FAIL_COND_V_MSG(!p_player->has_animation(clip_name), ERR_INVALID_PARAMETER, vformat("The AnimationPlayer has no animation \"%s\".", clip_name));
	}
	// The scene's pose, which every clip starts from: one that has no track for a bone leaves it there, and must not find
	// it where the clip before left it.
	struct BonePose {
		Vector3 position;
		Quaternion rotation;
		Vector3 scale;
	};
	LocalVector<BonePose> bone_poses;
	for (int i = 0; i < skeleton->get_bone_count(); i++) {
		bone_poses.push_back({ skeleton->get_bone_pose_position(i), skeleton->get_bone_pose_rotation(i), skeleton->get_bone_pose_scale(i) });
	}
	AHashMap<Node3D *, Transform3D> node_poses;
	if (Node *player_root = p_player->get_node_or_null(p_player->get_root_node())) {
		for (const String &clip_name : p_clips) {
			Ref<Animation> anim = p_player->get_animation(clip_name);
			for (int t = 0; t < anim->get_track_count(); t++) {
				Node3D *node = Object::cast_to<Node3D>(player_root->get_node_or_null(NodePath(anim->track_get_path(t).get_names(), anim->track_get_path(t).is_absolute())));
				if (node) {
					node_poses.insert(node, node->get_transform());
				}
			}
		}
	}
	const auto restore_pose = [&]() {
		for (int i = 0; i < (int)bone_poses.size(); i++) {
			skeleton->set_bone_pose_position(i, bone_poses[i].position);
			skeleton->set_bone_pose_rotation(i, bone_poses[i].rotation);
			skeleton->set_bone_pose_scale(i, bone_poses[i].scale);
		}
		for (const KeyValue<Node3D *, Transform3D> &E : node_poses) {
			E.key->set_transform(E.value);
		}
	};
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
	PackedFloat32Array new_root_motion;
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
		restore_pose();
		p_player->play(clip_name, 0.0);
		const int root_position_track = root_node ? anim->find_track(root_path, Animation::TYPE_POSITION_3D) : -1;
		const int root_rotation_track = root_node ? anim->find_track(root_path, Animation::TYPE_ROTATION_3D) : -1;
		// With root motion, one step more: the end of the clip, which a looping clip's frames leave out.
		for (int f = 0; f < count + (root_node ? 1 : 0); f++) {
			const double time = step * (pingpong && f > spans ? spans * 2 - f : MIN(f, spans));
			// Poses only: no method calls or audio. A looping clip seeked to its very end would wrap to its start.
			p_player->seek(f == count && loop && !pingpong ? length * (1.0 - 1e-6) : time, true, true);
			skeleton->force_update_all_bone_transforms();
			if (root_node) {
				_append_root_frame(new_root_motion, anim, root_position_track, root_rotation_track, time, p_mesh_instance, root_node, root_bone);
			}
			if (f == count) {
				break;
			}
			// Per frame: a clip can move the skeleton's node too.
			const Transform3D to_mesh = _global_transform(p_mesh_instance).affine_inverse() * _global_transform(skeleton);
			for (int i = 0; i < binds; i++) {
				const Transform3D m = to_mesh * _bone_global_pose(skeleton, bind_bone[i]) * bind_pose[i];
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
		// Between two frames the pass follows a Catmull-Rom curve, which can swing past both: box its midpoints too.
		for (int f = 0; f < (loop ? count : count - 1); f++) {
			const int around[4] = { loop ? (f + count - 1) % count : MAX(f - 1, 0), f, (f + 1) % count, loop ? (f + 2) % count : MIN(f + 2, count - 1) };
			for (int i = 0; i < binds; i++) {
				if (!bind_used[i]) {
					continue;
				}
				float mid[12] = {};
				for (int k = 0; k < 4; k++) {
					const int from = ((frame_count + around[k]) * binds + i) * 12;
					for (int j = 0; j < 12; j++) {
						mid[j] += new_frames[from + j] * (k == 1 || k == 2 ? 0.5625f : -0.0625f);
					}
				}
				const Transform3D m(Basis(mid[0], mid[1], mid[2], mid[4], mid[5], mid[6], mid[8], mid[9], mid[10]), Vector3(mid[3], mid[7], mid[11]));
				new_bounds.merge_with(m.xform(bind_box[i]));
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
	restore_pose();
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
	root_motion = new_root_motion;
	bounds = have_bounds ? new_bounds : mesh->get_aabb();
	impostor.unref(); // It shows the last bake.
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

void BakedBoneAnimation::set_root_motion(const PackedFloat32Array &p_root_motion) {
	root_motion = p_root_motion;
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

Transform3D BakedBoneAnimation::_root_frame(int p_clip, int p_frame) const {
	const int count = MAX(int(clips[p_clip * 4 + 1]), 1);
	// Each clip before this one stored one frame more than it has.
	const int64_t o = (int64_t(clips[p_clip * 4]) + p_clip + CLAMP(p_frame, 0, count)) * 7;
	ERR_FAIL_COND_V_MSG(o < 0 || o + 7 > root_motion.size(), Transform3D(), "The root motion doesn't hold every frame of the clips.");
	const float *r = root_motion.ptr() + o;
	return Transform3D(Basis(Quaternion(r[3], r[4], r[5], r[6]).normalized()), Vector3(r[0], r[1], r[2]));
}

// Between the two frames the GPU pass blends.
Transform3D BakedBoneAnimation::_root_at_phase(int p_clip, double p_phase) const {
	const int count = MAX(int(clips[p_clip * 4 + 1]), 1);
	const int spans = clips[p_clip * 4 + 3] > 0.5f ? count : count - 1;
	const double pos = CLAMP(p_phase, 0.0, 1.0) * spans;
	const int f = int(pos);
	return _root_frame(p_clip, f).interpolate_with(_root_frame(p_clip, MIN(f + 1, spans)), pos - f);
}

Transform3D BakedBoneAnimation::get_root_motion_phase_delta(int p_clip, double p_from, double p_to) const {
	ERR_FAIL_INDEX_V(p_clip, get_clip_count(), Transform3D());
	ERR_FAIL_COND_V(!Math::is_finite(p_from) || !Math::is_finite(p_to), Transform3D());
	if (root_motion.is_empty()) {
		return Transform3D();
	}
	if (!is_clip_looping(p_clip)) {
		return (_root_at_phase(p_clip, p_from).affine_inverse() * _root_at_phase(p_clip, p_to)).orthonormalized();
	}
	// The cycles crossed, each the clip's start to its end; a power by squaring, so a long jump costs no more.
	const double from_cycle = Math::floor(p_from);
	const double to_cycle = Math::floor(p_to);
	Transform3D cycle = _root_frame(p_clip, clips[p_clip * 4 + 1]) * _root_frame(p_clip, 0).affine_inverse();
	if (to_cycle < from_cycle) {
		cycle = cycle.affine_inverse();
	}
	Transform3D cycles;
	for (uint64_t n = uint64_t(Math::abs(to_cycle - from_cycle)); n > 0; n >>= 1) {
		if (n & 1) {
			cycles = (cycles * cycle).orthonormalized();
		}
		cycle = (cycle * cycle).orthonormalized();
	}
	return (_root_at_phase(p_clip, p_from - from_cycle).affine_inverse() * cycles * _root_at_phase(p_clip, p_to - to_cycle)).orthonormalized();
}

Transform3D BakedBoneAnimation::get_root_motion_delta(int p_clip, double p_from, double p_to) const {
	ERR_FAIL_INDEX_V(p_clip, get_clip_count(), Transform3D());
	const double length = get_clip_length(p_clip);
	return get_root_motion_phase_delta(p_clip, p_from / length, p_to / length);
}

void BakedBoneAnimation::set_impostor(const Ref<Resource> &p_impostor) {
	if (impostor == p_impostor) {
		return;
	}
	// The crowds that play this show its impostor: they hear of it when that is baked again.
	if (impostor.is_valid()) {
		impostor->disconnect_changed(callable_mp((Resource *)this, &Resource::emit_changed));
	}
	impostor = p_impostor;
	if (impostor.is_valid()) {
		impostor->connect_changed(callable_mp((Resource *)this, &Resource::emit_changed));
	}
	emit_changed();
}

void BakedBoneAnimation::_bind_methods() {
#ifndef _3D_DISABLED
	ClassDB::bind_method(D_METHOD("bake", "mesh_instance", "player", "clips", "fps"), &BakedBoneAnimation::bake, DEFVAL(60.0));
#endif // _3D_DISABLED
	ClassDB::bind_method(D_METHOD("set_bone_count", "count"), &BakedBoneAnimation::set_bone_count);
	ClassDB::bind_method(D_METHOD("get_bone_count"), &BakedBoneAnimation::get_bone_count);
	ClassDB::bind_method(D_METHOD("set_frames", "frames"), &BakedBoneAnimation::set_frames);
	ClassDB::bind_method(D_METHOD("get_frames"), &BakedBoneAnimation::get_frames);
	ClassDB::bind_method(D_METHOD("set_clip_names", "names"), &BakedBoneAnimation::set_clip_names);
	ClassDB::bind_method(D_METHOD("get_clip_names"), &BakedBoneAnimation::get_clip_names);
	ClassDB::bind_method(D_METHOD("set_clips", "clips"), &BakedBoneAnimation::set_clips);
	ClassDB::bind_method(D_METHOD("get_clips"), &BakedBoneAnimation::get_clips);
	ClassDB::bind_method(D_METHOD("set_root_motion", "root_motion"), &BakedBoneAnimation::set_root_motion);
	ClassDB::bind_method(D_METHOD("get_root_motion"), &BakedBoneAnimation::get_root_motion);
	ClassDB::bind_method(D_METHOD("set_bounds", "bounds"), &BakedBoneAnimation::set_bounds);
	ClassDB::bind_method(D_METHOD("get_bounds"), &BakedBoneAnimation::get_bounds);
	ClassDB::bind_method(D_METHOD("set_impostor", "impostor"), &BakedBoneAnimation::set_impostor);
	ClassDB::bind_method(D_METHOD("get_impostor"), &BakedBoneAnimation::get_impostor);
	ClassDB::bind_method(D_METHOD("get_frame_count"), &BakedBoneAnimation::get_frame_count);
	ClassDB::bind_method(D_METHOD("get_clip_count"), &BakedBoneAnimation::get_clip_count);
	ClassDB::bind_method(D_METHOD("find_clip", "name"), &BakedBoneAnimation::find_clip);
	ClassDB::bind_method(D_METHOD("get_clip_length", "clip"), &BakedBoneAnimation::get_clip_length);
	ClassDB::bind_method(D_METHOD("is_clip_looping", "clip"), &BakedBoneAnimation::is_clip_looping);
	ClassDB::bind_method(D_METHOD("get_clip_time", "clip", "time"), &BakedBoneAnimation::get_clip_time);
	ClassDB::bind_method(D_METHOD("has_root_motion"), &BakedBoneAnimation::has_root_motion);
	ClassDB::bind_method(D_METHOD("get_root_motion_delta", "clip", "from", "to"), &BakedBoneAnimation::get_root_motion_delta);

	ADD_PROPERTY(PropertyInfo(Variant::INT, "bone_count", PROPERTY_HINT_RANGE, "0,255,1"), "set_bone_count", "get_bone_count");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_STRING_ARRAY, "clip_names"), "set_clip_names", "get_clip_names");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "clips"), "set_clips", "get_clips");
	ADD_PROPERTY(PropertyInfo(Variant::AABB, "bounds", PROPERTY_HINT_NONE, "suffix:m"), "set_bounds", "get_bounds");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "frames", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_frames", "get_frames");
	ADD_PROPERTY(PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "root_motion", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE), "set_root_motion", "get_root_motion");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "impostor", PROPERTY_HINT_RESOURCE_TYPE, "AnimatedImpostor"), "set_impostor", "get_impostor");
}
