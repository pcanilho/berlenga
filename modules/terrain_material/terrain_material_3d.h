/**************************************************************************/
/*  terrain_material_3d.h                                                 */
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

#include "scene/resources/material.h"
#include "core/os/rw_lock.h"
#include "scene/resources/image_texture.h"
#include "scene/resources/texture.h"
#include "terrain_marking.h"

#include "modules/world/world_contracts.h"

class TerrainGenerator3D;

// One surface of a TerrainMaterial3D (rock, scree, soil, alluvium, sand): textures, tint and how it tiles.
class TerrainMaterialLayer : public Resource {
	GDCLASS(TerrainMaterialLayer, Resource);

	Ref<Texture2D> albedo_texture;
	Ref<Texture2D> normal_texture;
	Ref<Texture2D> roughness_texture;
	Ref<Texture2D> height_texture;
	Color color = Color(1, 1, 1);
	float roughness = 0.9f;
	float normal_strength = 1.0f;
	float tile_size = 4.0f;
	float porosity = 0.7f;
	float displacement = 0.0f; // metres of relief over the height map's range
	float displacement_midlevel = 0.5f; // the height map's value at the undisplaced surface
	bool detail_only = true;
	mutable Color albedo_mean;
	mutable bool albedo_mean_valid = false;
	mutable float roughness_mean = 1.0f;
	mutable bool roughness_mean_valid = false;

protected:
	static void _bind_methods();

public:
	void set_detail_only(bool p_enable);
	bool is_detail_only() const { return detail_only; }
	// The albedo texture's mean (linear) and the roughness texture's (green), what the shader divides them by in
	// detail_only mode.
	Color get_albedo_mean() const;
	float get_roughness_mean() const;
	void set_albedo_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_albedo_texture() const { return albedo_texture; }
	void set_normal_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_normal_texture() const { return normal_texture; }
	void set_roughness_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_roughness_texture() const { return roughness_texture; }
	void set_height_texture(const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_height_texture() const { return height_texture; }
	void set_color(const Color &p_color);
	Color get_color() const { return color; }
	void set_roughness(float p_roughness);
	float get_roughness() const { return roughness; }
	void set_normal_strength(float p_strength);
	float get_normal_strength() const { return normal_strength; }
	void set_tile_size(float p_size);
	float get_tile_size() const { return tile_size; }
	void set_porosity(float p_porosity);
	float get_porosity() const { return porosity; }
	// The scan's relief in metres over its height map's range and the map's value at the undisplaced surface: the scan
	// author's own values (Poly Haven reference materials' Displacement node: offset = (height - midlevel) * scale).
	void set_displacement(float p_metres);
	float get_displacement() const { return displacement; }
	void set_displacement_midlevel(float p_midlevel);
	float get_displacement_midlevel() const { return displacement_midlevel; }
};

// A ground material that writes its own shader: layers chosen by the TerrainGenerator3D's geology (or by slope and
// height without one), height-blended, biplanar on cliffs, the generator's erosion detail in the normal, the grass
// fields' ground tint, then the weather's wetness and the snowpack's snow (docs/ideas/terrain-material.md).
class TerrainMaterial3D : public ShaderMaterial, public WorldGroundColorProvider {
	GDCLASS(TerrainMaterial3D, ShaderMaterial);

public:
	enum Layer {
		LAYER_ROCK,
		LAYER_SCREE,
		LAYER_SOIL,
		LAYER_ALLUVIUM,
		LAYER_SAND,
		LAYER_MAX,
	};
	// Scans laid over a layer's own where the shader's masks say (docs/ideas/scan-textures.md): the parent layer keeps
	// its colour and roughness (the scan is detail only), only the detail changes.
	enum Overlay {
		OVERLAY_ROCK_VARIANT, // a second rock scan in 25 m patches, so one scan does not repeat over a whole hillside
		OVERLAY_CLIFF, // rock faces past about 45 degrees: a face scan (beds, joints) for the ground scan seen from above
		OVERLAY_CURED, // soil and alluvium cover cured to straw in summer-dry climates
		OVERLAY_BARE_SOIL, // the climate's bare soil patches
		OVERLAY_BARE_ALLUVIUM, // the climate's bare alluvium patches (silt crusts and cracks)
		OVERLAY_BANK, // soil and alluvium faces from about 42 to 53 degrees: a cut soil face (banks, slump scarps)
		OVERLAY_TRAIL, // trails walked bare (WorldStand's trail wear): packed soil
		OVERLAY_BED, // channel beds (the generator's drainage area a hundred times the alluvium's): rounded river gravel
		OVERLAY_BEACH, // sand the generator laid as beach, and the seabed
		OVERLAY_MUD, // ground turned by ruts, digs and prints (GroundSurface3D's exposed soil)
		OVERLAY_BURN, // burn scars (WorldFire's burn age, Landscape3D's stand map): charred ground, fading as the cover regrows
		OVERLAY_BARE_COLD, // the climate's bare patches where the cause is cold: frost-shattered regolith, not a dry crust
		OVERLAY_SNOW, // the snowpack's grain and crust (normal and roughness only), over the snow, not a layer
		OVERLAY_MAX,
	};
	// Man-made ground the surface class map lays (docs/ideas/survey-terrain.md, item 1): full layers of the height blend,
	// four slots named for their defaults; any TerrainMaterialLayer goes in any slot.
	enum Surface {
		SURFACE_ASPHALT,
		SURFACE_PAVING,
		SURFACE_GRAVEL,
		SURFACE_CONCRETE,
		SURFACE_MAX,
	};
	// What a class code of the surface class map is (surface_classes): none (the geology and slope rules), a natural
	// layer, or a surface slot.
	enum SurfaceTarget {
		TARGET_NONE = -1,
		TARGET_ROCK = 0,
		TARGET_SCREE,
		TARGET_SOIL,
		TARGET_ALLUVIUM,
		TARGET_SAND,
		TARGET_ASPHALT,
		TARGET_PAVING,
		TARGET_GRAVEL,
		TARGET_CONCRETE,
		TARGET_MAX,
	};

private:
	Ref<TerrainMaterialLayer> layers[LAYER_MAX];
	Ref<TerrainMaterialLayer> overlays[OVERLAY_MAX];
	Ref<TerrainMaterialLayer> surfaces[SURFACE_MAX];
	// The surface class map (docs/ideas/survey-terrain.md, item 1; Activision's "one material per vertex" index map,
	// Advances 2023): one class code a texel (0..255, the red channel), over surface_class_rect; surface_classes says
	// what each code is (SurfaceTarget, -1 none). The codes are turned into targets once (class_targets, R8: target + 1),
	// which the shader reads; the codes stay for get_surface_class_at().
	Ref<Image> surface_class_map;
	Rect2 surface_class_rect;
	PackedInt32Array surface_classes;
	Ref<Image> class_codes; // surface_class_map as R8 codes
	Ref<Image> class_targets; // R8: target + 1 per texel (0 none)
	Ref<ImageTexture> class_targets_texture;
	// The ground's colour from above (aerial imagery, the dataset's colours; OMPV's colour map): sRGB, alpha how much of it
	// applies. The blend keeps its detail, its mean becomes this colour.
	Ref<Image> surface_tint_map;
	Rect2 surface_tint_rect;
	Ref<ImageTexture> surface_tint_texture;
	Ref<Image> tint_image; // RGBA8 copy for the CPU contract
	float surface_plant_share[SURFACE_MAX] = {}; // the share of each species' density that grows on each surface slot
	// Drawn lines (docs/ideas/survey-terrain.md, item 4): the markings, baked over marking_rect (their bounds when it is
	// empty) at marking_texel metres into a two-distance field, and their paints.
	TypedArray<TerrainMarking> markings;
	Rect2 marking_rect;
	float marking_texel = 0.05f;
	Rect2 marking_baked_rect;
	Ref<Image> marking_image;
	Ref<ImageTexture> marking_texture;
	LocalVector<Color> marking_palette;
	float _marking_at(const Vector2 &p_xz, Color &r_paint) const;
	mutable RWLock class_lock; // the class and tint images, read by placement threads through the contracts
	void _rebuild_class_targets();
	int _used_surfaces() const;
	void _surface_class_code(String &r_code, int p_used) const;
	void _class_weights_at(const Vector2 &p_xz, float r_weights[TARGET_MAX], float &r_rules) const;
	Color _tint_at(const Vector2 &p_xz) const;
	float _get_displacement_max() const; // metres; the shader's displacement_max
	Color _layer_mean(int p_target) const; // linear albedo, a: porosity
	bool geology_enabled = true;
	bool sand_granule_ripples = true; // granule ripples on the interdune lag
	bool sand_dune_tone = true; // the sand's dune-scale colour (redder old sand, dark interdune flats, pale slip faces)
	float sea_level = 0.0f;
	float beach_height = 2.5f;
	float rock_slope = 40.0f;
	float cliff_slope = 50.0f;
	float alluvium_area = 5.5f;
	float blend_depth = 0.2f;
	int detail_octaves = 4;
	String detail_code;
	bool grass_tint_enabled = true;
	int page_draw = 0; // PageDraw
	bool _page_material_allowed() const;
	bool _always_pages() const;
	bool vt_driven = false; // a Landscape3D drives a virtual texture with this material (TM_VT_ANY may drop the blend)
	bool ground_patch = false; // The shader parameter ground_deform_patch: GroundSurface3D's copy (_shader_parameter_set()).
	Ref<Shader> page_shader; // get_page_material()
	bool page_shader_always = false; // built for rendering/terrain/virtual_texture/always_pages
	int page_shader_leave_out = 0; // and for raster_leave_out_test
	Ref<ShaderMaterial> page_material;
	Ref<Shader> pick_shader; // get_page_pick_material()
	Ref<ShaderMaterial> pick_material;
	Ref<ShaderMaterial> flat_material; // get_page_material(true)
	bool rock_detail_enabled = true;
	// The layers' scanned relief as real displacement on dice draws (tessellated displacement), from the virtual
	// texture's pages.
	bool relief_displacement = false; // Until the pages always hold the level its spacing reads.
	float rock_detail_scale = 1.0f;
	float scree_blocks_distance = 0.0f;
	Ref<Texture2D> cover_near, cover_far;
	Rect2 cover_near_rect, cover_far_rect;
	Vector3 cover_reach, cover_band, cover_size;
	PackedColorArray cover_colors;
	bool wetness_enabled = true;
	bool salt_bloom = true; // the spray's salt crust on rock and scree (WeatherMap3D sea spray)
	bool snow_enabled = true;
	float snow_max_slope = 60.0f;
	// Soil and alluvium bare of plants by the climate's dryness (WorldContracts::bare_share_for_precipitation): the
	// layers' colours are a vegetated topsoil; bare, dry soil takes these (Munsell 10YR 5/3 brown loam, 10YR 6/2
	// grey-brown silt).
	bool climate_bare_soil = true;
	Color bare_soil_color = Color(0.49, 0.40, 0.33);
	Color bare_alluvium_color = Color(0.60, 0.55, 0.49);
	Color bare_cold_color = Color(0.47, 0.45, 0.42); // frost-shattered regolith: grey, the bedrock's own clasts in silt
	// The plant cover on soil and alluvium through the dry season where the climate cures it (WorldContracts::
	// cured_share_for_precipitation): senescent grassland, Munsell 2.5Y 5/4.
	Color cured_cover_color = Color(0.52, 0.45, 0.30);
	Color tundra_cover_color = WorldContracts::tundra_cover_color(); // the cover on cold ground: a mat of mosses, lichens and cushion plants (the shared colour)
	bool face_multiplanar = true; // faces textured on planes tilted 50 and 90 degrees in eight aspects (false: biplanar)
	bool far_blend_enabled = true;
	float far_start = 300.0;
	bool far_start_from_vegetation = true;
	bool bounce_lod = true; // path tracer: detail filtered by RAY_PATH_FOOTPRINT after a diffuse bounce
	bool cliff_self_shadow = true;
	float far_fade = 150.0;
	// The far forest band (docs/ideas/steep-ranges.md, "Item 6: far forest band"): past canopy_start, where the
	// trees' own forms end, the canopy map's crowns over the ground by their closure (Serious Sam 4's far forest
	// splatted into the terrain past its impostors).
	bool canopy_far_enabled = true;
	bool canopy_start_from_trees = true; // the band starts where the vegetation's trees end (vegetation_tree_reach)
	float canopy_start = 5000.0; // without a published tree reach
	float canopy_fade = 1000.0;
	float canopy_shade = 0.8;
	// Crowns' Fresnel at normal incidence as SPECULAR (F0 = 0.16 s^2): leaf material n = 1.4 (PROSPECT, Jacquemoud and
	// Baret 1990), F0 = ((n - 1) / (n + 1))^2 = 0.028.
	float canopy_specular = 0.42;
	bool ground_deform_enabled = true;
	bool sky_occlusion_enabled = true;
	float sky_occlusion = 1.0f;
	float far_shadow_start = 150.0f; // m: where the far sun shadows start fading in (0: none)

	Ref<Shader> shader;
	bool dirty = false;
	ObjectID generator_id; // use_generator()'s: the ground colour contract reads its geology
	bool ground_color_registered = false;
	uint32_t ground_color_hash = 0; // of the values contract_ground_albedo_at() reads
	void _ground_color_check(bool p_maps);

	void _new_shader();
	void _queue_update();
	void _update_queued();
	void _layer_changed();
	void _update_params();
	void _keep_own_shader();
	enum GroundShader {
		GROUND_SHADER_FULL,
		GROUND_SHADER_PAGE, // get_page_material()
		GROUND_SHADER_PICK, // get_page_pick_material()
	};
	String _generate_shader_code(GroundShader p_kind = GROUND_SHADER_FULL) const;
	virtual void _shader_parameter_set(const StringName &p_param, const Variant &p_value) override;

protected:
	static void _bind_methods();
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	void update_shader();
	String get_shader_code() const;

	void set_layer(Layer p_layer, const Ref<TerrainMaterialLayer> &p_value);
	Ref<TerrainMaterialLayer> get_layer(Layer p_layer) const;
	void set_overlay(Overlay p_overlay, const Ref<TerrainMaterialLayer> &p_value);
	Ref<TerrainMaterialLayer> get_overlay(Overlay p_overlay) const;
	void set_surface(Surface p_surface, const Ref<TerrainMaterialLayer> &p_value);
	Ref<TerrainMaterialLayer> get_surface(Surface p_surface) const;

	void set_surface_class_map(const Ref<Image> &p_map);
	Ref<Image> get_surface_class_map() const { return surface_class_map; }
	void set_surface_class_rect(const Rect2 &p_rect);
	Rect2 get_surface_class_rect() const { return surface_class_rect; }
	void set_surface_classes(const PackedInt32Array &p_classes);
	PackedInt32Array get_surface_classes() const { return surface_classes; }
	void set_surface_class(int p_code, SurfaceTarget p_target);
	SurfaceTarget get_surface_class(int p_code) const;
	void set_surface_tint_map(const Ref<Image> &p_map);
	Ref<Image> get_surface_tint_map() const { return surface_tint_map; }
	void set_surface_tint_rect(const Rect2 &p_rect);
	Rect2 get_surface_tint_rect() const { return surface_tint_rect; }
	void set_markings(const TypedArray<TerrainMarking> &p_markings);
	TypedArray<TerrainMarking> get_markings() const { return markings; }
	void set_marking_rect(const Rect2 &p_rect);
	Rect2 get_marking_rect() const { return marking_rect; }
	void set_marking_texel(float p_metres);
	float get_marking_texel() const { return marking_texel; }
	void bake_markings();
	Ref<Image> get_marking_field() const { return marking_image; }
	float get_marking_coverage_at(const Vector3 &p_position) const;
	void set_surface_plant_share(Surface p_surface, float p_share);
	float get_surface_plant_share(Surface p_surface) const;
	bool has_surface_classes() const { return class_targets.is_valid(); }
	// The class code at a point (its texel's; -1 outside the map or without one).
	int get_surface_class_at(const Vector3 &p_position) const;
	// The share of a plant density that grows at a point, by the classes there (1 off the map; natural layers 1, surfaces
	// their plant share), weighed over the four texels as the shader weighs them.
	float get_surface_plant_share_at(const Vector3 &p_position) const;
	// Each target's weight at a point (TARGET_MAX floats, then the rules' share), as the shader weighs them.
	PackedFloat32Array get_surface_weights_at(const Vector3 &p_position) const;
	// Fills layers and overlays from a folder of scans described by its scans.cfg (one section per slot: scan, tile,
	// maps, grey, normal); returns how many slots took a scan, and warns when the folder or its manifest is missing.
	// p_slots: only those sections (all when empty); p_maps: which maps to load ("anrh", the manifest's when empty).
	int load_scan_set(const String &p_dir, const PackedStringArray &p_slots = PackedStringArray(), const String &p_maps = String());

	void set_geology_enabled(bool p_enabled);
	bool is_geology_enabled() const { return geology_enabled; }
	void set_sand_dune_tone(bool p_enabled);
	bool is_sand_dune_tone() const { return sand_dune_tone; }
	void set_sand_granule_ripples(bool p_enabled);
	bool is_sand_granule_ripples() const { return sand_granule_ripples; }
	void set_sea_level(float p_height);
	float get_sea_level() const { return sea_level; }
	void set_beach_height(float p_height);
	float get_beach_height() const { return beach_height; }
	void set_rock_slope(float p_degrees);
	float get_rock_slope() const { return rock_slope; }
	void set_cliff_slope(float p_degrees);
	float get_cliff_slope() const { return cliff_slope; }
	void set_alluvium_area(float p_log10);
	float get_alluvium_area() const { return alluvium_area; }
	void set_blend_depth(float p_depth);
	float get_blend_depth() const { return blend_depth; }
	void set_detail_octaves(int p_octaves);
	int get_detail_octaves() const { return detail_octaves; }
	void set_detail_code(const String &p_code);
	String get_detail_code() const { return detail_code; }
	void use_generator(Object *p_generator);
	Object *get_generator() const { return ObjectDB::get_instance(generator_id); }
	void set_grass_tint_enabled(bool p_enabled);
	// Set by Landscape3D while its virtual texture bakes this material: only then can path-traced bounces drop the
	// blend per pixel (with no pages there would be nothing to read).
	void set_vt_driven(bool p_driven);
	static void free_shared(); // the noise's table, at the module's end
	RID get_page_material(bool p_flat = false);
	RID get_page_pick_material();
	bool is_vt_driven() const { return vt_driven; }
	// How the Landscape3D that bakes this material's pages draws its ground this frame, for whoever draws a piece of it with
	// a copy (GroundSurface3D's patch round a character).
	enum PageDraw {
		PAGE_DRAW_OFF, // the full shader alone
		PAGE_DRAW_SPLIT, // the page shader where its pages serve, the full one elsewhere
		PAGE_DRAW_PAGES, // diagnostics: the page shader alone
		PAGE_DRAW_FLAT, // and plain grey
	};
	void set_page_draw(int p_mode) { page_draw = p_mode; }
	int get_page_draw() const { return page_draw; }
	bool is_grass_tint_enabled() const { return grass_tint_enabled; }
	void set_rock_detail_enabled(bool p_enabled);
	bool is_rock_detail_enabled() const { return rock_detail_enabled; }
	void set_relief_displacement(bool p_enabled);
	bool is_relief_displacement() const { return relief_displacement; }
	void set_rock_detail_scale(float p_scale);
	float get_rock_detail_scale() const { return rock_detail_scale; }
	void set_scree_blocks_distance(float p_value);
	float get_scree_blocks_distance() const { return scree_blocks_distance; }
	void set_ground_cover(const Ref<Texture2D> &p_near, const Ref<Texture2D> &p_far, const Rect2 &p_near_rect, const Rect2 &p_far_rect, const Vector3 &p_reach, const Vector3 &p_band, const Vector3 &p_size, const PackedColorArray &p_colors);
	void set_sky_occlusion_enabled(bool p_enabled);
	bool is_sky_occlusion_enabled() const { return sky_occlusion_enabled; }
	void set_sky_occlusion(float p_amount);
	float get_sky_occlusion() const { return sky_occlusion; }
	void set_far_shadow_start(float p_value);
	float get_far_shadow_start() const { return far_shadow_start; }
	void set_far_blend_enabled(bool p_enabled);
	bool is_far_blend_enabled() const { return far_blend_enabled; }
	void set_far_start(float p_value);
	float get_far_start() const { return far_start; }
	void set_far_start_from_vegetation(bool p_value);
	bool is_far_start_from_vegetation() const { return far_start_from_vegetation; }
	void set_bounce_lod(bool p_value);
	bool is_bounce_lod() const { return bounce_lod; }
	void set_cliff_self_shadow(bool p_value);
	bool is_cliff_self_shadow() const { return cliff_self_shadow; }
	void set_far_fade(float p_value);
	float get_far_fade() const { return far_fade; }
	void set_canopy_far_enabled(bool p_value);
	bool is_canopy_far_enabled() const { return canopy_far_enabled; }
	void set_canopy_start_from_trees(bool p_value);
	bool is_canopy_start_from_trees() const { return canopy_start_from_trees; }
	void set_canopy_start(float p_value);
	float get_canopy_start() const { return canopy_start; }
	void set_canopy_fade(float p_value);
	float get_canopy_fade() const { return canopy_fade; }
	void set_canopy_shade(float p_value);
	float get_canopy_shade() const { return canopy_shade; }
	void set_canopy_specular(float p_value);
	float get_canopy_specular() const { return canopy_specular; }
	void set_wetness_enabled(bool p_enabled);
	bool is_wetness_enabled() const { return wetness_enabled; }
	void set_salt_bloom(bool p_enabled);
	bool is_salt_bloom() const { return salt_bloom; }
	void set_snow_enabled(bool p_enabled);
	bool is_snow_enabled() const { return snow_enabled; }
	void set_snow_max_slope(float p_degrees);
	float get_snow_max_slope() const { return snow_max_slope; }
	void set_climate_bare_soil(bool p_enabled);
	bool is_climate_bare_soil() const { return climate_bare_soil; }
	void set_bare_soil_color(const Color &p_color);
	Color get_bare_soil_color() const { return bare_soil_color; }
	void set_bare_alluvium_color(const Color &p_color);
	Color get_bare_alluvium_color() const { return bare_alluvium_color; }
	void set_bare_cold_color(const Color &p_color);
	Color get_bare_cold_color() const { return bare_cold_color; }
	void set_cured_cover_color(const Color &p_color);
	Color get_cured_cover_color() const { return cured_cover_color; }
	void set_tundra_cover_color(const Color &p_color);
	Color get_tundra_cover_color() const { return tundra_cover_color; }
	void set_face_multiplanar(bool p_enabled);
	bool is_face_multiplanar() const { return face_multiplanar; }
	void set_ground_deform_enabled(bool p_enabled);
	bool is_ground_deform_enabled() const { return ground_deform_enabled; }

	// WorldGround.albedo_at's ground colour (docs/ideas/world-contracts.md, Ground): the layers' mean colours weighed
	// as the shader weighs them from the generator's geology and slope, without the texture detail; a: the porosity.
	Color contract_ground_albedo_at(const Vector3 &p_position) const override;
	float contract_ground_plant_share_at(const Vector3 &p_position) const override { return has_surface_classes() ? get_surface_plant_share_at(p_position) : -1.0f; }
	int contract_ground_surface_class_at(const Vector3 &p_position) const override { return get_surface_class_at(p_position); }
	Color get_ground_albedo_at(const Vector3 &p_position) const { return contract_ground_albedo_at(p_position); }

	TerrainMaterial3D();
	~TerrainMaterial3D();
};

VARIANT_ENUM_CAST(TerrainMaterial3D::Layer);
VARIANT_ENUM_CAST(TerrainMaterial3D::Overlay);
VARIANT_ENUM_CAST(TerrainMaterial3D::Surface);
VARIANT_ENUM_CAST(TerrainMaterial3D::SurfaceTarget);
