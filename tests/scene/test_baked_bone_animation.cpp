/**************************************************************************/
/*  test_baked_bone_animation.cpp                                         */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_baked_bone_animation)

#ifndef _3D_DISABLED

#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/baked_bone_animation.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/surface_tool.h"

namespace TestBakedBoneAnimation {

// A two-bone rig whose clips move and turn the hips and swing the leg, under a scaled and turned skeleton.
struct Rig {
	Node3D *root = memnew(Node3D);
	Skeleton3D *skeleton = memnew(Skeleton3D);
	MeshInstance3D *mesh_instance = memnew(MeshInstance3D);
	AnimationPlayer *player = memnew(AnimationPlayer);
	PackedStringArray clips = { "walk", "sway", "stop" };

	static Ref<Animation> make_clip(Animation::LoopMode p_loop, double p_length, float p_turn, float p_distance) {
		Ref<Animation> anim;
		anim.instantiate();
		anim->set_length(p_length);
		anim->set_loop_mode(p_loop);
		const int position = anim->add_track(Animation::TYPE_POSITION_3D);
		anim->track_set_path(position, NodePath("Skeleton3D:hips"));
		const int rotation = anim->add_track(Animation::TYPE_ROTATION_3D);
		anim->track_set_path(rotation, NodePath("Skeleton3D:hips"));
		const int leg = anim->add_track(Animation::TYPE_ROTATION_3D);
		anim->track_set_path(leg, NodePath("Skeleton3D:leg"));
		for (int k = 0; k <= 4; k++) {
			const float u = k / 4.0f;
			anim->position_track_insert_key(position, u * p_length, Vector3(0.1f * Math::sin(u * 6.0f), 0.9f, 0.2f + p_distance * u));
			anim->rotation_track_insert_key(rotation, u * p_length, Quaternion(Vector3(0, 1, 0), 0.2f + p_turn * u) * Quaternion(Vector3(1, 0, 0), 0.5f));
			anim->rotation_track_insert_key(leg, u * p_length, Quaternion(Vector3(1, 0, 0), Math::sin(u * (float)Math::TAU)));
		}
		return anim;
	}

	Rig() {
		skeleton->set_name("Skeleton3D");
		skeleton->add_bone("hips");
		skeleton->add_bone("leg");
		skeleton->set_bone_parent(1, 0);
		skeleton->set_bone_rest(0, Transform3D(Basis(Vector3(1, 0, 0), 0.5f), Vector3(0, 0.9f, 0)));
		skeleton->set_bone_rest(1, Transform3D(Basis(), Vector3(0, -0.4f, 0)));
		skeleton->reset_bone_poses();
		skeleton->set_transform(Transform3D(Basis(Vector3(0, 1, 0), 0.7f).scaled(Vector3(0.5f, 0.5f, 0.5f)), Vector3(1, 0, 2)));
		root->add_child(skeleton);

		Ref<SurfaceTool> st;
		st.instantiate();
		st->begin(Mesh::PRIMITIVE_TRIANGLES);
		for (const Vector3 &v : { Vector3(0, 0, 0), Vector3(0, 1, 0), Vector3(1, 0, 0) }) {
			st->set_bones({ 1, 0, 0, 0 });
			st->set_weights({ 1.0f, 0.0f, 0.0f, 0.0f });
			st->add_vertex(v);
		}
		mesh_instance->set_mesh(st->commit());
		mesh_instance->set_position(Vector3(0.2f, 0, 0.1f));
		skeleton->add_child(mesh_instance);
		mesh_instance->set_skeleton_path(NodePath(".."));

		Ref<AnimationLibrary> library;
		library.instantiate();
		library->add_animation("walk", make_clip(Animation::LOOP_LINEAR, 1.0, 0.8f, 1.5f));
		library->add_animation("sway", make_clip(Animation::LOOP_PINGPONG, 1.0, -0.5f, 1.0f));
		library->add_animation("stop", make_clip(Animation::LOOP_NONE, 0.6, 1.0f, 2.0f));
		root->add_child(player);
		player->add_animation_library("", library);
	}

	~Rig() {
		memdelete(root);
	}

	Ref<BakedBoneAnimation> bake(bool p_root_motion) {
		player->set_root_motion_track(p_root_motion ? NodePath("Skeleton3D:hips") : NodePath());
		Ref<BakedBoneAnimation> baked;
		baked.instantiate();
		CHECK(baked->bake(mesh_instance, player, clips, 20.0f) == OK);
		return baked;
	}
};

static Transform3D skin_matrix(const Ref<BakedBoneAnimation> &p_baked, int p_frame, int p_bone) {
	const PackedFloat32Array frames = p_baked->get_frames();
	const float *m = frames.ptr() + (p_frame * p_baked->get_bone_count() + p_bone) * 12;
	return Transform3D(m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[3], m[7], m[11]);
}

static bool is_close(const Transform3D &p_a, const Transform3D &p_b) {
	const float tolerance = 1e-4f;
	for (int i = 0; i < 3; i++) {
		if ((p_a.basis.rows[i] - p_b.basis.rows[i]).length() > tolerance) {
			return false;
		}
	}
	return (p_a.origin - p_b.origin).length() <= tolerance;
}

TEST_CASE("[SceneTree][BakedBoneAnimation] Clip layout") {
	Rig rig;
	Ref<BakedBoneAnimation> baked = rig.bake(false);
	CHECK(baked->get_clip_count() == 3);
	CHECK(baked->get_frame_count() == 20 + 40 + 13); // Loop; ping-pong forward and back; held clip with its end.
	CHECK_FALSE(baked->has_root_motion());
	CHECK(baked->get_root_motion_delta(0, 0.0, 5.0) == Transform3D());
	CHECK(baked->get_clip_length(1) == doctest::Approx(2.0));
	CHECK(baked->get_clip_time(1, 1.3f) == doctest::Approx(0.7));
	CHECK(baked->get_clip_time(2, 9.0f) == doctest::Approx(0.6));
}

TEST_CASE("[SceneTree][BakedBoneAnimation] Root motion carries the in-place poses along the clip") {
	Rig rig;
	Ref<BakedBoneAnimation> in_place = rig.bake(true);
	Ref<BakedBoneAnimation> full = rig.bake(false);
	REQUIRE(in_place->has_root_motion());
	const PackedFloat32Array clips = in_place->get_clips();
	for (int c = 0; c < 3; c++) {
		const int first = clips[c * 4];
		const Transform3D start = skin_matrix(full, first, 1) * skin_matrix(in_place, first, 1).affine_inverse();
		for (int f = 0; f < int(clips[c * 4 + 1]); f++) {
			const Transform3D moved = start * in_place->get_root_motion_delta(c, 0.0, f / clips[c * 4 + 2]);
			CHECK(is_close(moved * skin_matrix(in_place, first + f, 1), skin_matrix(full, first + f, 1)));
		}
	}
}

TEST_CASE("[SceneTree][BakedBoneAnimation] Root motion adds up over steps, loops and backward") {
	Rig rig;
	Ref<BakedBoneAnimation> baked = rig.bake(true);
	for (int c = 0; c < 3; c++) {
		Transform3D steps;
		double t = -0.4;
		for (int k = 0; k < 30; k++) {
			steps = steps * baked->get_root_motion_delta(c, t, t + 0.17);
			t += 0.17;
		}
		CHECK(is_close(steps, baked->get_root_motion_delta(c, -0.4, t)));
		CHECK(is_close(steps.affine_inverse(), baked->get_root_motion_delta(c, t, -0.4)));
	}
	CHECK(is_close(baked->get_root_motion_delta(1, 0.3, 2.3), Transform3D())); // A ping-pong cycle ends where it began.
}

TEST_CASE("[SceneTree][BakedBoneAnimation] A clip keeps nothing of the one before") {
	Rig rig;
	// Imported clips have no track for a bone that stays at rest: here the leg, which "walk" swings.
	Ref<Animation> still = Rig::make_clip(Animation::LOOP_LINEAR, 1.0, 0.0f, 0.0f);
	still->remove_track(2);
	rig.player->get_animation_library("")->add_animation("still", still);
	const Transform3D leg = rig.skeleton->get_bone_pose(1);
	rig.clips = { "still" };
	Ref<BakedBoneAnimation> alone = rig.bake(false);
	rig.clips = { "stop", "still" };
	Ref<BakedBoneAnimation> after = rig.bake(false);
	const int first = after->get_clips()[4];
	for (int f = 0; f < alone->get_frame_count(); f++) {
		CHECK(is_close(skin_matrix(alone, f, 1), skin_matrix(after, first + f, 1)));
	}
	CHECK(is_close(rig.skeleton->get_bone_pose(1), leg)); // Left as it was found.
}

TEST_CASE("[SceneTree][BakedBoneAnimation] Root motion under a moving parent") {
	Rig rig;
	// The clip moves the skeleton's node too, which carries the root bone.
	Ref<Animation> walk = rig.player->get_animation("walk");
	const int node = walk->add_track(Animation::TYPE_POSITION_3D);
	walk->track_set_path(node, NodePath("Skeleton3D"));
	const int turn = walk->add_track(Animation::TYPE_ROTATION_3D);
	walk->track_set_path(turn, NodePath("Skeleton3D"));
	for (int k = 0; k <= 1; k++) {
		walk->position_track_insert_key(node, k, Vector3(1 + k, 0, 2));
		walk->rotation_track_insert_key(turn, k, Quaternion(Vector3(0, 1, 0), 0.7f + k));
	}
	rig.clips = { "walk" };
	Ref<BakedBoneAnimation> looping = rig.bake(true);
	walk->set_loop_mode(Animation::LOOP_NONE); // Its last frame is the clip's end, posed there.
	Ref<BakedBoneAnimation> held = rig.bake(true);
	CHECK(is_close(looping->get_root_motion_delta(0, 0.0, 1.0), held->get_root_motion_delta(0, 0.0, 1.0)));
}

TEST_CASE("[SceneTree][MultiMesh] Root motion of animated instances") {
	Rig rig;
	Ref<BakedBoneAnimation> baked = rig.bake(true);
	Ref<MultiMesh> multimesh;
	multimesh.instantiate();
	multimesh->set_mesh(rig.mesh_instance->get_mesh());
	multimesh->set_baked_animation(baked);
	multimesh->set_animated_instance_count(2);
	const Transform3D placement(Basis(Vector3(0, 1, 0), 1.0f), Vector3(5, 0, 1));
	multimesh->set_animated_instance(0, placement, 0, 0.25f, 1.5f);
	multimesh->set_animated_instance(1, placement, 0, 0.25f, 1.5f, 1, 0.5f);

	// Clip time 0.85 to 1.15 of a 1 s clip; the blended clip plays its 2 s cycle on the same phase.
	const Transform3D walk = baked->get_root_motion_delta(0, 0.85, 1.15);
	const Transform3D sway = baked->get_root_motion_delta(1, 1.7, 2.3);
	CHECK(is_close(multimesh->get_animated_instance_root_motion(1, 0.4, 0.6), walk.interpolate_with(sway, 0.5f)));
	multimesh->apply_root_motion(0.4, 0.6);
	CHECK(is_close(multimesh->get_animated_instance_transform(0), placement * walk));
}

TEST_CASE("[SceneTree][MultiMesh] Animated instances between two steps") {
	Rig rig;
	Ref<MultiMesh> multimesh;
	multimesh.instantiate();
	multimesh->set_mesh(rig.mesh_instance->get_mesh());
	multimesh->set_baked_animation(rig.bake(true));
	multimesh->set_animated_instance_count(3);
	const Transform3D start(Basis(), Vector3(1, 0, 0));
	const Transform3D end(Basis(), Vector3(3, 0, 0));
	const Transform3D halfway(Basis(), Vector3(2, 0, 0));
	for (int i = 0; i < 3; i++) {
		multimesh->set_animated_instance_transform(i, start);
	}
	multimesh->set_animated_instances_fraction(0.5f);
	CHECK_MESSAGE(is_close(multimesh->get_animated_instance_drawn_transform(0), start), "No step yet.");

	multimesh->advance_animated_instances();
	multimesh->set_animated_instance_transform(0, end);
	multimesh->set_animated_instance_transform(1, end);
	multimesh->reset_animated_instance_interpolation(1);
	CHECK(is_close(multimesh->get_animated_instance_drawn_transform(0), halfway));
	CHECK(is_close(multimesh->get_animated_instance_transform(0), end));
	CHECK_MESSAGE(is_close(multimesh->get_animated_instance_drawn_transform(1), end), "It jumped.");
	CHECK_MESSAGE(is_close(multimesh->get_animated_instance_drawn_transform(2), start), "Left alone in a step, it stands.");

	multimesh->set_animated_instance_count(4);
	multimesh->set_animated_instance_transform(3, end);
	CHECK(is_close(multimesh->get_animated_instance_drawn_transform(0), halfway));
	CHECK_MESSAGE(is_close(multimesh->get_animated_instance_drawn_transform(3), end), "A new one comes from nowhere.");

	multimesh->advance_animated_instances();
	CHECK(is_close(multimesh->get_animated_instance_drawn_transform(0), end));
	multimesh->set_animated_instance_transform(0, start);
	multimesh->reset_animated_instances_interpolation();
	CHECK(is_close(multimesh->get_animated_instance_drawn_transform(0), start));
}

} // namespace TestBakedBoneAnimation

#endif // _3D_DISABLED
