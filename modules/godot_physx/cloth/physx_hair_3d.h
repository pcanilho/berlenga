/**************************************************************************/
/*  physx_hair_3d.h                                                       */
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

#include "hair_cards.h"
#include "hair_strand_solver.h"

#include "scene/3d/node_3d.h"
#include "scene/resources/3d/hair_groom.h"
#include "scene/resources/3d/skin.h"
#include "scene/resources/image_texture.h"

class Camera3D;
class MeshInstance3D;
class Shader;
class ShaderMaterial;
class Skeleton3D;
class Texture2DRD;

// Strand hair that moves: a HairGroom's strands simulated on the GPU (compute, any GPU) and drawn
// like HairMesh, with the path tracer's hair fibre shading. The node is the head: the groom is in
// its space and the roots follow it (put it under a BoneAttachment3D on the head bone). Strands
// fall under gravity, blow in the wind, keep their groomed shape and length, and stay out of the
// collision spheres. In the editor the groom is drawn still.
class PhysXHair3D : public Node3D {
	GDCLASS(PhysXHair3D, Node3D);

	Ref<HairGroom> groom;
	float root_width = 0.0004f;
	float simplify_tolerance = 0.5f; // share of root_width a drawn strand may stray from its points
	float tip_width = 0.0001f;
	float melanin = 0.5f;
	float melanin_redness = 0.0f;
	float grey_ratio = 0.0f; // the share of strands with no melanin
	float sun_bleaching = 0.0f; // how much the sun has lightened the lengths toward the tips
	float roughness = 0.3f;
	float radial_roughness = 0.3f;
	bool hair_shading = true;
	bool lod_enabled = true;
	float lod_start_distance = 2.0f;
	float lod_end_distance = 12.0f;
	float lod_strand_ratio = 0.25f;
	float lod_width_scale = 1.0f; // last set on the material
	static constexpr int LOD_STRANDS_MIN = 1024; // the screen LOD's floor
	float lod_strands_per_pixel = 16.0f;
	float screen_width_scale = 1.0f; // last set on the material
	int lod_strands_drawn = 0;
	// The render mesh for all the slots, then for half of them (a quarter where rays meet it), and so on: the
	// strands drawn fill the first slots, so far hair runs no vertices, and rebuilds no ray tracing structure,
	// for slots that draw nothing.
	struct StrandMesh {
		Ref<ArrayMesh> mesh;
		int slots = 0;
	};
	LocalVector<StrandMesh> strand_meshes;
	uint32_t strand_mesh_level = 0;
	bool strand_mesh_picked = false;
	bool strand_mesh_shrink_waits = false;
	int strand_mesh_strips = 0; // ribbons a strand: 1, or 2 crossed where rays meet them
	PackedVector3Array mesh_points; // what the meshes are made from
	PackedInt32Array mesh_counts;
	int mesh_slot_points = 0;
	int mesh_drawn_points = 0;
	int mesh_slots_min = 0;
	void _make_strand_meshes(int p_strips);
	bool _traced() const;
	void _update_strips();
	void _set_strand_mesh();
	void _pick_strand_mesh(int p_slots, bool p_in_turn = false);
	int deep_shadow_cells = HairStrandSolverGPU::DOM_CELLS; // the deep opacity maps' cells a side
	int strand_total = 0; // the solver's strands
	float strand_mean_length = 0.0f; // m
	Ref<ShaderMaterial> render_material;

	bool simulating = true;
	// Switched off, the hair takes one more step, with every strand, and the frame after that it has stopped.
	enum Hold {
		HOLD_NONE,
		HOLD_LAST_STEP,
		HOLD_STOP,
	};
	Hold hold = HOLD_NONE;
	int substeps = 4;
	float damping = 0.08f;
	float global_stiffness = 0.1f;
	float global_range = 0.3f;
	float local_stiffness = 0.9f;
	int local_iterations = 2;
	int length_iterations = 2;
	float vsp_coeff = 0.8f;
	float vsp_accel_threshold = 50.0f;
	float max_speed = 12.0f;
	float teleport_distance = 3.0f;
	bool use_world_gravity = true;
	Vector3 fixed_gravity = Vector3(0, -9.8f, 0);
	Vector3 wind;
	bool weather_wind = true; // add the WeatherMap3D wind when there is one
	float gust = 0.3f;
	float turbulence = 0.35f;
	float turbulence_size = 0.08f;
	float guide_ratio = 0.1f;
	PackedVector4Array collision_spheres; // this node's space: centre, radius
	NodePath collision_body;
	// Skinning binding (Unreal's groom binding, "Skinning"): the roots follow their triangles on this
	// mesh as it deforms (blend shapes, then skinning); the groom is in the mesh's own space.
	NodePath binding_mesh;
	int binding_surface = 0;
	struct BindingCache {
		ObjectID mesh_instance;
		RID mesh;
		int surface = -1;
		int strands = 0; // the solver's strands it was set for
		bool valid = false;
		LocalVector<Vector3> base; // per slot: the vertex at rest (mesh space)
		LocalVector<int> bones; // per slot, per_vertex each
		LocalVector<float> weights;
		int per_vertex = 0;
		LocalVector<float> shapes; // per blend shape, per slot: x, y, z (relative: offsets; normalized: positions)
		int shape_count = 0;
		bool normalized = false;
		bool every_strand = false; // false: some strands follow the node
		float margin = 0.0f; // how far the groomed points reach past the bound vertices at rest (m)
	} binding_cache;
	void _binding_setup();
	void _binding_positions(PackedVector3Array &r_world);
	AABB rest_bounds; // the groomed points, node space
	AABB hair_bounds; // the hair where it is now, before any swing, node space (rest_bounds without a binding)
	float strand_reach = 0.0f; // how far a point can be from its root (m)
	void _set_bounds(const AABB &p_bounds);
	NodePath collision_cloth; // a PhysXSkinnedCloth3D the hair rests on
	float cloth_thickness = 0.005f;
	float collision_cell_size = 0.01f;
	bool deep_shadows = true;
	NodePath deep_shadow_light;
	ObjectID deep_shadow_light_cache; // the light found (deep_shadow_light, or the first shadowed DirectionalLight3D)
	uint64_t deep_shadow_search_frame = 0;
	int deep_shadow_local_lights = 3; // omni and spot lights with their own map, at most
	LocalVector<ObjectID> deep_shadow_local_cache; // shadowed omni and spot lights found by the search
	uint64_t deep_shadow_local_search_frame = 0;
	int deep_shadow_on = 0; // deep opacity maps last set on the material
	int snow_slot_set = -2; // the snow's map last set on the material (-2: not yet)
	int draw_slot_points = 1;
	bool volume_enabled = true;
	float volume_friction = 0.2f;
	float volume_stiffness = 1.0f;
	bool strand_collision = true;
	float strand_collision_radius = 0.002f;
	float strand_collision_friction = 0.3f;
	// Wet hair (Ward et al. 2004; Gupta and Magnenat-Thalmann 2007): 0 dry, 1 soaked.
	float wetness = 0.0f;
	bool weather_wetting = true; // rain from the WeatherMap3D wets the hair; it dries without
	float water_capacity = 1.0f; // mm of rain that soak the hair
	float drying_time = 3600.0f; // s from soaked to dry
	float wet_clumping = 0.8f; // how far wet strands gather onto their guides (0..1)
	float wet_look = 0.0f; // the wetness last set on the material
	float rain_shelter = 1.0f; // share of the rain that reaches the hair (roofs above it)
	// Snow settled on the hair (stage 2r): the share of its top layer covered (0..1), and the snow
	// (mm of water) that covers it.
	float snow = 0.0f;
	float snow_capacity = 1.0f;
	float snow_look = 0.0f; // the cover last set on the material
	MeshInstance3D *snow_instance = nullptr; // the clumps of snow on the strands
	Ref<ShaderMaterial> snow_material;
	float rain_shelter_timer = 0.0f;
	// Thick strands for distant hair (docs/ideas/hair.md, stage 3): one strip a clump.
	bool cards_enabled = true;
	int card_count = 1024;
	float _screen_size(const Camera3D *p_camera, bool p_by_distance = false) const;
	static float _view_pixels(const Camera3D *p_camera);
	template <typename F>
	void _for_each_view(F p_each) const;
	MeshInstance3D *card_instance = nullptr;
	Ref<ShaderMaterial> card_material;
	Ref<HairCardBake> card_bake;
	Ref<ImageTexture> card_data; // per clump point: its two axes and half widths, its direction, its strand count
	Vector4 card_scalp; // the scalp's sphere for the cards (centre, radius; w 0: none)
	int card_first = 0; // the cards' strands follow the groom's in the solver; 0: no cards
	bool card_mode = false; // thick strands only: the strands hidden and idle
	float thick_width_min = 0.0f; // the clumps' narrowest and widest full width (m), 0: no clumps
	float thick_width_max = 0.0f;
	float thick_px_set = -1.0f; // the pixel size the materials hold (0: no mixing)
	// The collision body's mesh, cached: positions, triangle indices, skinning (4 bones each).
	struct BodyCache {
		ObjectID mesh_instance;
		RID mesh;
		PackedVector3Array verts;
		PackedInt32Array indices;
		PackedInt32Array bones;
		PackedFloat32Array weights;
		int per_vertex = 0;
	} body_cache;
	PackedVector3Array skinned;
	// The bones of the collision body's and the binding mesh's skin as the skin is drawn. A skeleton's modifiers (look at,
	// IK, spring bones) pose it only while it sends skeleton_updated: read at any other time, it shows its pose without them.
	enum PosedSkin {
		POSED_BODY,
		POSED_BINDING,
		POSED_MAX,
	};
	struct PoseCapture {
		ObjectID mesh_instance;
		ObjectID skeleton;
		Ref<Skin> skin;
		LocalVector<Transform3D> bones; // bone pose * bind pose, in the skeleton's space
		bool live = false; // taken from skeleton_updated
		// The skin's binds by name, looked up once: a skeleton of hundreds of bones is captured each frame. Good while the
		// skeleton keeps its bones (their version) and a bind its name.
		mutable ObjectID found_on;
		mutable uint64_t found_version = 0;
		mutable LocalVector<StringName> found_names;
		mutable LocalVector<int> found_bones;
	} pose_captures[POSED_MAX];
	void _watch_pose(int p_which, const NodePath &p_mesh);
	void _unwatch_pose(int p_which);
	void _capture_poses(ObjectID p_skeleton);
	void _skin_transforms(int p_which, const Skeleton3D *p_skeleton, LocalVector<Transform3D> &r_bones) const;
	struct ClothCache {
		ObjectID cloth;
		RID mesh;
		RID texture;
		PackedInt32Array tris; // three particles each
	} cloth_cache;
	void _cloth_settings(HairStrandSolver::Settings &r_settings);

	HairStrandSolver *solver = nullptr;
	MeshInstance3D *render_instance = nullptr;
	Ref<ShaderMaterial> copy_material;
	Ref<Texture2DRD> pos_texture;
	Ref<Texture2DRD> prev_pos_texture; // last frame's positions, for motion vectors
	Ref<Texture2DRD> deep_shadow_texture; // the deep opacity map
	bool built = false;
	bool build_pending = false;

	static Ref<Shader> render_shaders[3]; // Godot standard lighting, hair shading, hair shading with light per strand point
	static Ref<Shader> card_shaders[2];
	static Ref<Shader> snow_shader;
	// The strands' copy drawn only into the shadow maps (cast_hair_shadows).
	bool cast_hair_shadows = true;
	MeshInstance3D *shadow_instance = nullptr;
	Ref<ShaderMaterial> shadow_material;
	LocalVector<StringName> shadow_params;
	static Ref<Shader> shadow_shaders[2];
	void _make_shadow_copy();
	void _sync_shadow_copy();

	void _groom_changed();
	void _queue_build();
	void _build();
	int _card_samples(const PackedInt32Array &p_counts) const; // points a card, 0 without cards
	bool _cards_ready() const;
	void _clear();
	void _make_material();
	void _step(double p_delta);
	double pending_delta = 0.0;
	bool step_pending = false;
	bool first_step = false; // built, not placed yet
	void _queue_step(bool p_last);
	Vector3 _fibre_absorption() const;
	Vector3 _fibre_absorption_pheo() const;
	float _mass_exponent() const;
	Vector2 _fibre_roughness() const;
	void _update_wetness(double p_delta);
	PackedFloat32Array _follow_data(const PackedVector3Array &p_points, const PackedInt32Array &p_counts, int p_guide_pool = 0) const;
	void _set_look(const Ref<ShaderMaterial> &p_material) const;
	void _build_cards(const AABB &p_bounds);
	static Vector4 _fit_scalp(const PackedVector3Array &p_points, const PackedInt32Array &p_counts);
	void _build_snow(const AABB &p_bounds, const PackedVector3Array &p_points, const PackedInt32Array &p_counts, int p_slot_points, int p_drawn_points);
	int _render_points(const PackedVector3Array &p_points, const PackedInt32Array &p_counts, PackedInt32Array &r_points) const;
	Color _mass_color() const;
	void _body_triangles(PackedVector3Array &r_tris);
	class DirectionalLight3D *_deep_shadow_light();
	void _deep_shadow_local_lights(const Vector3 &p_center, float p_radius, uint32_t p_layers, LocalVector<class Light3D *> &r_lights);

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static void free_shared();

	void set_groom(const Ref<HairGroom> &p_groom);
	Ref<HairGroom> get_groom() const;
	void set_root_width(float p_width);
	float get_root_width() const;
	void set_simplify_tolerance(float p_tolerance);
	float get_simplify_tolerance() const;
	void set_tip_width(float p_width);
	float get_tip_width() const;
	void set_melanin(float p_melanin);
	float get_melanin() const;
	void set_grey_ratio(float p_ratio);
	float get_grey_ratio() const;
	void set_sun_bleaching(float p_amount);
	float get_sun_bleaching() const;
	void set_melanin_redness(float p_redness);
	float get_melanin_redness() const;
	void set_roughness(float p_roughness);
	float get_roughness() const;
	void set_radial_roughness(float p_roughness);
	float get_radial_roughness() const;
	void set_hair_shading(bool p_enabled);
	bool is_hair_shading() const;
	void set_lod_enabled(bool p_enabled);
	bool is_lod_enabled() const;
	void set_lod_start_distance(float p_distance);
	float get_lod_start_distance() const;
	void set_lod_end_distance(float p_distance);
	float get_lod_end_distance() const;
	void set_lod_strand_ratio(float p_ratio);
	float get_lod_strand_ratio() const;
	void set_lod_strands_per_pixel(float p_strands);
	float get_lod_strands_per_pixel() const;
	int get_drawn_strand_count() const;
	void set_render_material(const Ref<ShaderMaterial> &p_material);
	Ref<ShaderMaterial> get_render_material() const;

	void set_simulating(bool p_simulating);
	bool is_simulating() const;
	void set_substeps(int p_substeps);
	int get_substeps() const;
	void set_damping(float p_damping);
	float get_damping() const;
	void set_global_stiffness(float p_value);
	float get_global_stiffness() const;
	void set_global_range(float p_value);
	float get_global_range() const;
	void set_local_stiffness(float p_value);
	float get_local_stiffness() const;
	void set_local_iterations(int p_value);
	int get_local_iterations() const;
	void set_length_iterations(int p_value);
	int get_length_iterations() const;
	void set_vsp_coeff(float p_value);
	float get_vsp_coeff() const;
	void set_vsp_accel_threshold(float p_value);
	float get_vsp_accel_threshold() const;
	void set_max_speed(float p_value);
	float get_max_speed() const;
	void set_teleport_distance(float p_value);
	float get_teleport_distance() const;
	void set_use_world_gravity(bool p_use);
	bool is_using_world_gravity() const;
	void set_fixed_gravity(const Vector3 &p_gravity);
	Vector3 get_fixed_gravity() const;
	void set_weather_wind(bool p_enabled);
	bool get_weather_wind() const;
	void set_wind(const Vector3 &p_wind);
	Vector3 get_wind() const;
	void set_gust(float p_gust);
	float get_gust() const;
	void set_guide_ratio(float p_ratio);
	float get_guide_ratio() const;
	void set_turbulence(float p_turbulence);
	float get_turbulence() const;
	void set_turbulence_size(float p_size);
	float get_turbulence_size() const;
	void set_collision_body(const NodePath &p_path);
	NodePath get_collision_body() const;
	void set_binding_mesh(const NodePath &p_path);
	NodePath get_binding_mesh() const;
	void set_binding_surface(int p_surface);
	int get_binding_surface() const;
	void set_collision_cloth(const NodePath &p_path);
	NodePath get_collision_cloth() const;
	void set_cloth_thickness(float p_thickness);
	float get_cloth_thickness() const;
	void set_collision_cell_size(float p_size);
	float get_collision_cell_size() const;
	void set_deep_shadows(bool p_enabled);
	bool is_deep_shadows() const;
	void set_deep_shadow_light(const NodePath &p_path);
	NodePath get_deep_shadow_light() const;
	void set_deep_shadow_local_lights(int p_count);
	int get_deep_shadow_local_lights() const;
	void set_volume_enabled(bool p_enabled);
	bool is_volume_enabled() const;
	void set_volume_friction(float p_friction);
	float get_volume_friction() const;
	void set_volume_stiffness(float p_stiffness);
	void set_strand_collision(bool p_enabled);
	bool is_strand_collision() const;
	void set_strand_collision_radius(float p_radius);
	float get_strand_collision_radius() const;
	void set_strand_collision_friction(float p_friction);
	float get_strand_collision_friction() const;
	float get_volume_stiffness() const;
	void set_wetness(float p_wetness);
	float get_wetness() const;
	void set_weather_wetting(bool p_enabled);
	bool get_weather_wetting() const;
	void set_water_capacity(float p_mm);
	float get_water_capacity() const;
	void set_drying_time(float p_seconds);
	float get_drying_time() const;
	void set_snow(float p_snow);
	float get_snow() const;
	void set_snow_capacity(float p_mm);
	float get_snow_capacity() const;
	void set_wet_clumping(float p_clumping);
	float get_wet_clumping() const;
	void set_cast_hair_shadows(bool p_enabled);
	bool is_casting_hair_shadows() const;
	void set_cards_enabled(bool p_enabled);
	bool is_cards_enabled() const;
	void set_card_count(int p_count);
	int get_card_count() const;
	float get_screen_size() const;
	bool is_drawing_cards() const;
	void set_collision_spheres(const PackedVector4Array &p_spheres);
	PackedVector4Array get_collision_spheres() const;

	void reset_simulation();
	MeshInstance3D *get_render_instance() const;

	~PhysXHair3D();
};
