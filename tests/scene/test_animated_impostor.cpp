/**************************************************************************/
/*  test_animated_impostor.cpp                                            */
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

TEST_FORCE_LINK(test_animated_impostor)

#ifndef _3D_DISABLED

#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/animation/animation_player.h"
#include "scene/resources/3d/animated_impostor.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/baked_bone_animation.h"
#include "scene/resources/material.h"
#include "scene/resources/multimesh.h"
#include "scene/resources/surface_tool.h"

namespace TestAnimatedImpostor {

// A box of one bone, 2 m tall, 1 m wide and 0.5 m deep, that turns once round itself ("turn") or stands ("still").
struct Post {
	Ref<ArrayMesh> mesh;
	Ref<StandardMaterial3D> material;
	Ref<BakedBoneAnimation> animation;

	Post() {
		Ref<BoxMesh> box;
		box.instantiate();
		box->set_size(Vector3(1, 2, 0.5));
		Array arrays = box->surface_get_arrays(0);
		const int count = PackedVector3Array(arrays[Mesh::ARRAY_VERTEX]).size();
		PackedInt32Array bones;
		PackedFloat32Array weights;
		for (int i = 0; i < count; i++) {
			bones.append_array({ 0, 0, 0, 0 });
			weights.append_array({ 1, 0, 0, 0 });
		}
		arrays[Mesh::ARRAY_BONES] = bones;
		arrays[Mesh::ARRAY_WEIGHTS] = weights;
		mesh.instantiate();
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		material.instantiate();
		material->set_albedo(Color(0.8, 0.4, 0.2));
		mesh->surface_set_material(0, material);

		Node3D *root = memnew(Node3D);
		Skeleton3D *skeleton = memnew(Skeleton3D);
		skeleton->set_name("Skeleton3D");
		skeleton->add_bone("post");
		root->add_child(skeleton);
		MeshInstance3D *mesh_instance = memnew(MeshInstance3D);
		mesh_instance->set_mesh(mesh);
		skeleton->add_child(mesh_instance);
		mesh_instance->set_skeleton_path(NodePath(".."));
		Ref<AnimationLibrary> library;
		library.instantiate();
		for (const char *name : { "turn", "still" }) {
			Ref<Animation> clip;
			clip.instantiate();
			clip->set_length(1.0);
			clip->set_loop_mode(Animation::LOOP_LINEAR);
			const int track = clip->add_track(Animation::TYPE_ROTATION_3D);
			clip->track_set_path(track, NodePath("Skeleton3D:post"));
			for (int k = 0; k <= 8; k++) {
				clip->rotation_track_insert_key(track, k / 8.0, Quaternion(Vector3(0, 1, 0), String(name) == "turn" ? k / 8.0 * Math::TAU : 0.0));
			}
			library->add_animation(name, clip);
		}
		AnimationPlayer *player = memnew(AnimationPlayer);
		root->add_child(player);
		player->add_animation_library("", library);
		animation.instantiate();
		CHECK(animation->bake(mesh_instance, player, { "turn", "still" }, 16.0f) == OK);
		memdelete(root);
	}

	Ref<AnimatedImpostor> bake(const PackedStringArray &p_clips = PackedStringArray()) {
		Ref<AnimatedImpostor> impostor;
		impostor.instantiate();
		impostor->set_views(4);
		impostor->set_tilts(2);
		impostor->set_poses(8);
		impostor->set_frame_size(64);
		CHECK(impostor->bake(mesh, animation, p_clips) == OK);
		return impostor;
	}
};

// Of a frame's texels in a level: how many the cut keeps, and the mean of their first three channels.
static int kept(const Ref<AnimatedImpostor> &p_impostor, const TypedArray<Image> &p_images, int p_pose, int p_tilt, int p_view, int p_level, Vector3 *r_mean = nullptr) {
	const int layer = p_impostor->get_frame_layer(p_pose, p_tilt, p_view);
	Ref<Image> alpha = Ref<Image>(p_impostor->get_albedo_images()[layer])->duplicate();
	Ref<Image> image = Ref<Image>(p_images[layer])->duplicate();
	for (Ref<Image> &i : { std::ref(alpha), std::ref(image) }) {
		if (i->is_compressed()) {
			i->decompress();
		}
		i->convert(Image::FORMAT_RGBA8);
	}
	const Rect2 rect = p_impostor->get_frame_rect(p_pose, p_tilt, p_view);
	int64_t offset = 0, size = 0;
	int w = 0, h = 0;
	alpha->get_mipmap_offset_size_and_dimensions(p_level, offset, size, w, h);
	int count = 0;
	Vector3 sum;
	const float scale = 1.0f / (1 << p_level);
	for (int y = Math::floor(rect.position.y * scale); y < Math::ceil(rect.get_end().y * scale); y++) {
		for (int x = Math::floor(rect.position.x * scale); x < Math::ceil(rect.get_end().x * scale); x++) {
			const int64_t at = offset + (int64_t(y) * w + x) * 4;
			if (alpha->get_data()[at + 3] >= 128) {
				const uint8_t *t = image->ptr() + at;
				sum += Vector3(t[0], t[1], t[2]) / 255.0f;
				count++;
			}
		}
	}
	if (r_mean) {
		*r_mean = sum / MAX(count, 1);
	}
	return count;
}

TEST_CASE("[SceneTree][AnimatedImpostor] Frames are cropped to what each view shows") {
	Post post;
	Ref<AnimatedImpostor> impostor = post.bake();
	CHECK(impostor->is_baked());
	CHECK(impostor->is_made_for(post.mesh));
	CHECK(impostor->get_clip_poses() == PackedInt32Array({ 0, 8, 8, 8 }));
	// The tallest frame is 64 texels with 4 of margin each side; from the side the box is half as wide as from the front.
	const Rect2 front = impostor->get_frame_rect(8, 0, 0);
	const Rect2 side = impostor->get_frame_rect(8, 0, 1);
	CHECK(front.size.x / front.size.y == doctest::Approx(0.5).epsilon(0.08));
	CHECK(side.size.x / side.size.y == doctest::Approx(0.25).epsilon(0.15));
	// A quarter turn into the clip the front is the side.
	CHECK(impostor->get_frame_rect(2, 0, 0).size.is_equal_approx(side.size));
	CHECK_MESSAGE(impostor->get_card_coverage() > 0.8f, "A box fills its cards.");
	CHECK(impostor->get_card_mesh()->surface_get_array_index_len(0) == 18);

	Ref<BoxMesh> other;
	other.instantiate();
	CHECK_FALSE(impostor->is_made_for(other));
}

TEST_CASE("[SceneTree][AnimatedImpostor] What a frame holds, at every level") {
	Post post;
	Ref<AnimatedImpostor> impostor = post.bake();
	const Rect2 rect = impostor->get_frame_rect(8, 0, 0);
	for (int level = 0; level < AnimatedImpostor::MIP_LEVELS; level++) {
		Vector3 albedo;
		const int count = kept(impostor, impostor->get_albedo_images(), 8, 0, 0, level, &albedo);
		CHECK_MESSAGE(count == doctest::Approx(rect.get_area() / (1 << (2 * level))).epsilon(0.2), vformat("Coverage at level %d", level));
		CHECK((albedo - Vector3(0.8, 0.4, 0.2)).length() < 0.03);
		Vector3 surface;
		kept(impostor, impostor->get_normal_images(), 8, 0, 0, level, &surface);
		CHECK_MESSAGE((Vector2(surface.x, surface.y) - Vector2(0.502, 0.502)).length() < 0.02, "The front faces the eye.");
		CHECK_MESSAGE(surface.z > 0.5f, "And stands before the card, in the middle of the body.");
	}
}

TEST_CASE("[SceneTree][AnimatedImpostor] A clip not chosen keeps one pose") {
	Post post;
	CHECK(post.bake({ "still" })->get_clip_poses() == PackedInt32Array({ 0, 1, 1, 8 }));
	ERR_PRINT_OFF;
	Ref<AnimatedImpostor> impostor;
	impostor.instantiate();
	CHECK(impostor->bake(post.mesh, post.animation, { "fly" }) == ERR_INVALID_PARAMETER);
	ERR_PRINT_ON;
}

TEST_CASE("[SceneTree][AnimatedImpostor] Refuses a look it can't keep") {
	Post post;
	Ref<AnimatedImpostor> impostor;
	impostor.instantiate();
	ERR_PRINT_OFF;
	post.material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	CHECK(impostor->bake(post.mesh, post.animation) == ERR_UNAVAILABLE);
	post.material->set_feature(BaseMaterial3D::FEATURE_EMISSION, false);
	post.material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	CHECK(impostor->bake(post.mesh, post.animation) == ERR_UNAVAILABLE);
	Ref<Shader> shader;
	shader.instantiate();
	shader->set_code("shader_type spatial; void fragment() { ALBEDO = vec3(0.5); }");
	Ref<ShaderMaterial> material;
	material.instantiate();
	material->set_shader(shader);
	post.mesh->surface_set_material(0, material);
	CHECK(impostor->bake(post.mesh, post.animation) == ERR_UNAVAILABLE);
	ERR_PRINT_ON;
	CHECK_FALSE(impostor->is_baked());

	SUBCASE("Unless the caller says what the surface looks like") {
		Ref<StandardMaterial3D> plain;
		plain.instantiate();
		plain->set_albedo(Color(0.2, 0.4, 0.6));
		CHECK(impostor->bake(post.mesh, post.animation, PackedStringArray(), { plain }) == OK);
		CHECK(impostor->is_made_for(post.mesh));
	}
}

TEST_CASE("[SceneTree][AnimatedImpostor] Draws its cards with a project's material") {
	auto make = [](const String &p_code) {
		Ref<Shader> shader;
		shader.instantiate();
		shader->set_code(p_code);
		Ref<ShaderMaterial> material;
		material.instantiate();
		material->set_shader(shader);
		return material;
	};
	Post post;
	Ref<AnimatedImpostor> impostor = post.bake();
	const Ref<Material> built_in = impostor->get_card_mesh()->surface_get_material(0);
	const Ref<ShaderMaterial> own = make("shader_type spatial;\n#include \"berlenga/crowd_card.gdshaderinc\"\nvoid vertex() {\n\tCROWD_CARD_VERTEX;\n}\nvoid fragment() {\n\tCROWD_CARD_FRAGMENT;\n\tEMISSION = ALBEDO * CROWD_CARD_WORLD_POSITION;\n}\n");
	List<PropertyInfo> uniforms;
	own->get_shader()->get_shader_uniform_list(&uniforms);
	CHECK_MESSAGE(uniforms.size() == 14, "The built-in include compiles.");
	impostor->set_material(own);
	CHECK(impostor->get_card_mesh()->surface_get_material(0) == own);
	CHECK_MESSAGE(own->get_shader_parameter("impostor_cells").get_type() == Variant::NIL, "Not saved with the material.");

	// Emission and a look per figure are then the project's to draw.
	post.material->set_feature(BaseMaterial3D::FEATURE_EMISSION, true);
	CHECK(impostor->bake(post.mesh, post.animation) == OK);
	CHECK(impostor->get_card_mesh()->surface_get_material(0) == own);
	post.material->set_feature(BaseMaterial3D::FEATURE_EMISSION, false);

	Ref<AnimatedImpostor> other = post.bake();
	ERR_PRINT_OFF;
	other->set_material(own);
	CHECK_MESSAGE(other->get_card_mesh()->surface_get_material(0) != own, "It draws the first one's cards.");
	const Ref<ShaderMaterial> edited = make("shader_type spatial;");
	other->set_material(edited);
	CHECK_MESSAGE(other->get_card_mesh()->surface_get_material(0) != edited, "It doesn't draw cards.");
	edited->get_shader()->set_code(own->get_shader()->get_code());
	CHECK_MESSAGE(other->get_card_mesh()->surface_get_material(0) == edited, "Its shader has been edited to.");
	edited->get_shader()->set_code("shader_type spatial;");
	CHECK_MESSAGE(other->get_card_mesh()->surface_get_material(0) != edited, "And back.");
	ERR_PRINT_ON;

	impostor->set_material(Ref<ShaderMaterial>());
	CHECK(impostor->get_card_mesh()->surface_get_material(0) != own);
	other->set_material(own);
	CHECK_MESSAGE(other->get_card_mesh()->surface_get_material(0) == own, "Free again.");
}

TEST_CASE("[SceneTree][MultiMesh] Takes the impostor of its animation, for the mesh it shows") {
	Post post;
	Ref<AnimatedImpostor> impostor = post.bake();
	post.animation->set_impostor(impostor);
	Ref<AnimatedImpostor> copy;
	copy.instantiate();
	copy->set("_data", impostor->get("_data"));
	CHECK(copy->is_baked());
	CHECK(copy->is_made_for(post.mesh));
	CHECK(copy->get_frame_rect(3, 1, 2) == impostor->get_frame_rect(3, 1, 2));

	Ref<MultiMesh> crowd;
	crowd.instantiate();
	crowd->set_mesh(post.mesh);
	crowd->set_baked_animation(post.animation);
	crowd->set_animated_instance_count(100);
	CHECK(crowd->get_impostor().is_null());
	CHECK_MESSAGE(crowd->get_impostor_distance() < 0.0f, "Nothing drawn yet.");
	CHECK_MESSAGE(crowd->get_impostor_pixels() == -1.0f, "The project's.");
	crowd->set_impostor_pixels(0.0f);
	crowd->set_impostor(copy);
	crowd->set_impostor_pixels(20.0f);
	crowd->set_animated_instance_count(10);
	crowd->set_baked_animation(Ref<BakedBoneAnimation>());
}

} // namespace TestAnimatedImpostor

#endif // _3D_DISABLED
