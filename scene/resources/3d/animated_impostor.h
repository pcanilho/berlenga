/**************************************************************************/
/*  animated_impostor.h                                                   */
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
#include "scene/resources/baked_bone_animation.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

class BaseMaterial3D;

// The far form of an animated MultiMesh's figures (docs/ideas/crowd-impostors.md): poses of a BakedBoneAnimation drawn
// ahead of time from views round the figure, kept as albedo, normals, depth and roughness, and drawn as cards cut to each
// view's outline and lit like the mesh. MultiMesh.impostor puts them where its figures are small.
class AnimatedImpostor : public Resource {
	GDCLASS(AnimatedImpostor, Resource);
	RES_BASE_EXTENSION("impostor");

public:
	static constexpr int CELL_FLOATS = 12; // box (left, bottom, right, top), corner cuts, plane (depth, slopes), unused.
	static constexpr int MIP_LEVELS = 3; // Past these the cells mix.
	static constexpr int CELL_PAD = 4; // Texels round a frame, one at the last level.

private:
	int views = 16;
	int tilts = 3;
	float max_tilt = 60.0f; // Degrees.
	int poses = 12;
	int frame_size = 48;

	// What the bake made.
	float card_coverage = 0.0f;
	float _measure_card_coverage(const LocalVector<Ref<Image>> &p_albedo) const;
	PackedInt32Array clip_poses; // Per clip of the animation: its first pose and how many.
	int baked_views = 0;
	int baked_tilts = 0;
	float baked_max_tilt = 0.0f;
	Vector2i cell_size;
	Vector2i grid; // Cells across and down a layer.
	float texels_per_metre = 0.0f;
	float depth_range = 0.0f; // Metres before and behind the card.
	float metallic = 0.0f;
	AABB bounds;
	int64_t mesh_key = 0;
	PackedFloat32Array cells;
	TypedArray<Image> albedo_images;
	TypedArray<Image> normal_images;
	TypedArray<PackedByteArray> albedo_packed; // Basis Universal, for any device; empty where the build can't pack.
	TypedArray<PackedByteArray> normal_packed;

	// Which of its surfaces MultiMesh.set_animated_instance_color() colours.
	enum TintMode {
		TINT_NONE,
		TINT_ALL,
		TINT_PARTS, // Those of tint_images.
	};
	TintMode tint_mode = TINT_NONE;
	bool tint_srgb = false;
	TypedArray<Image> tint_images;
	TypedArray<PackedByteArray> tint_packed;

	mutable Ref<ArrayMesh> card_mesh;
	mutable Ref<ShaderMaterial> card_material; // Its own.
	mutable HashMap<StringName, Variant> card_parameters;
	Ref<ShaderMaterial> material; // The project's.
	Ref<Shader> material_shader; // Its shader, when last looked at: a material doesn't tell when that is edited.
	void _watch_material_shader();
	void _material_changed();
	bool _give_parameters(bool p_give) const; // To the project's material. False: it can't draw the cards.
	void _update_card_material() const;

	struct Surface {
		PackedVector3Array vertices;
		PackedVector3Array normals;
		PackedVector2Array uvs;
		PackedColorArray colors;
		PackedInt32Array indices;
		PackedInt32Array bones;
		PackedFloat32Array weights;
		Ref<Image> texture;
		Ref<Image> roughness_texture;
		int roughness_channel = 1;
		Color albedo = Color(1, 1, 1);
		Vector2 uv_scale = Vector2(1, 1);
		Vector2 uv_offset;
		float roughness = 1.0f;
		float metallic = 0.0f;
		float cut = -1.0f; // Alpha scissor.
		bool colors_srgb = false;
		bool tinted = false;
		bool cull_back = true;
		bool cull_front = false;
	};
	struct Bake;

	static String _read_material(const Ref<Material> &p_material, bool p_look_supplied, Surface &r_surface);
	void _bake_pose(uint32_t p_pose, Bake *p_bake);
	static int64_t _mesh_key(const Ref<Mesh> &p_mesh);
	void _clear();

	void _set_data(const Dictionary &p_data);
	Dictionary _get_data() const;

protected:
	static void _bind_methods();

public:
	~AnimatedImpostor();
	Error bake(const Ref<Mesh> &p_mesh, const Ref<BakedBoneAnimation> &p_animation, const PackedStringArray &p_clips = PackedStringArray(), const TypedArray<BaseMaterial3D> &p_materials = TypedArray<BaseMaterial3D>());
	bool is_baked() const { return !clip_poses.is_empty(); }
	// Whether it shows this mesh: a skeleton's animation may move several.
	bool is_made_for(const Ref<Mesh> &p_mesh) const;

	// Draws the cards in place of the built-in material. Its shader includes "berlenga/crowd_card.gdshaderinc".
	void set_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_material() const { return material; }

	void set_views(int p_views);
	int get_views() const { return views; }
	void set_tilts(int p_tilts);
	int get_tilts() const { return tilts; }
	void set_max_tilt(float p_degrees);
	float get_max_tilt() const { return max_tilt; }
	void set_poses(int p_poses);
	int get_poses() const { return poses; }
	void set_frame_size(int p_texels);
	int get_frame_size() const { return frame_size; }

	PackedInt32Array get_clip_poses() const { return clip_poses; }
	AABB get_bounds() const { return bounds; }
	// The share of a card's area its figure covers, over all frames: what is left of 1 is overdraw.
	float get_card_coverage() const { return is_baked() ? card_coverage : 0.0f; }
	int64_t get_texture_memory() const;
	Ref<Mesh> get_card_mesh() const;
	TypedArray<Image> get_albedo_images() const { return albedo_images; }
	TypedArray<Image> get_normal_images() const { return normal_images; }
	Rect2 get_frame_rect(int p_pose, int p_tilt, int p_view) const; // Texels, in its layer.
	int get_frame_layer(int p_pose, int p_tilt, int p_view) const;
};
