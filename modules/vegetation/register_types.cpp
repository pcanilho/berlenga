/**************************************************************************/
/*  register_types.cpp                                                    */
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

#include "register_types.h"

#include "grass_field_3d.h"
#include "plant_generator.h"
#include "plant_species.h"
#include "species_mix.h"
#include "vegetation_setup.h"
#include "tree_bark_detail.h"
#include "tree_generator.h"
#include "tree_wind_3d.h"
#include "placed_plant_3d.h"
#include "plant_survey.h"
#include "vegetation_field_3d.h"
#include "vegetation_mist_3d.h"
#include "vegetation_motion_bound.h"
#include "vegetation_pollen_3d.h"
#include "leaf_fall_3d.h"
#include "pollen_cloud_3d.h"
#include "sod_lip_fall_3d.h"
#include "seed_down_3d.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

#include "modules/world/world_contracts.h"

void initialize_vegetation_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(PlantSpecies);
	GDREGISTER_CLASS(Biome);
	GDREGISTER_CLASS(SpeciesMix);
	GDREGISTER_CLASS(VegetationSetup);
	GDREGISTER_CLASS(VegetationField3D);
	GDREGISTER_CLASS(PlacedPlant3D);
	GDREGISTER_CLASS(PlantSurvey);
	GDREGISTER_CLASS(VegetationMist3D);
	GDREGISTER_CLASS(VegetationPollen3D);
	GDREGISTER_CLASS(LeafFall3D);
	GDREGISTER_CLASS(SeedDown3D);
	GDREGISTER_CLASS(PollenCloud3D);
	GDREGISTER_CLASS(SodLipFall3D);
	GDREGISTER_CLASS(GrassField3D);
	GDREGISTER_CLASS(TreeGenerator);
	WorldContracts::add_fire_shading_listener(&TreeGenerator::fire_shading_published);
	GDREGISTER_CLASS(BarkDetail3D);
	GDREGISTER_CLASS(TreeWind3D);
	GDREGISTER_CLASS(PlantGenerator);
	// Declared so terrain shaders using GrassField3D.get_ground_shader_code() compile without a field.
	const struct {
		const char *name;
		const char *type;
	} globals[] = {
		{ "grass_ground_map", "sampler2D" },
		{ "grass_ground_litter", "sampler2D" },
		{ "grass_ground_rect", "vec4" },
		{ "grass_ground_color", "vec4" },
		{ "grass_ground_fade", "vec4" },
		{ "grass_ground_far", "vec4" },
		{ "grass_ground_far_lobe1", "vec4" },
		{ "grass_ground_far_lobe2", "vec4" },
		{ "grass_ground_far_scale", "vec4" },
		{ "grass_ground_under", "vec4" },
		{ "grass_ground_under_far", "vec4" },
		{ "grass_ground_sun", "vec4" },
		{ "grass_ground_view", "vec4" },
		{ "grass_ground_dry", "vec4" },
		{ "grass_ground_params", "vec4" },
		{ "grass_canopy", "vec4" },
		{ "crop_ground_map", "sampler2D" },
		{ "crop_ground_plots", "sampler2D" },
		{ "crop_ground_rect", "vec4" },
		{ "crop_ground_fade", "vec4" },
		{ "crop_ground_sun", "vec4" },
		{ "crop_ground_lobe1", "vec4" },
		{ "crop_ground_lobe2", "vec4" },
		{ "crop_ground_view", "vec4" },
		{ "grass_graze_map", "sampler2D" }, // GrassField3D deer lawns: R grazed down, G torn by rooting.
		{ "grass_graze_rect", "vec4" },
		{ "grass_mow_map", "sampler2D" }, // GrassField3D hay meadows: R the meadow (index + 1).
		{ "grass_mow_state", "sampler2D" }, // A texel a meadow: r days since mown, g the rows' angle.
		{ "grass_mow_rect", "vec4" },
		{ "grass_trample_map", "sampler2D" },
		{ "grass_trample_rect", "vec4" },
		{ "grass_trample_live", "vec4" }, // The part of it that holds any press, x, z and size; size 0: none.
		// PhysXFireSpread3D's plant state (vegetation_fire.h); set only while a fire burns.
		{ "fire_state_map", "sampler2D" },
		{ "fire_char_map", "sampler2D" },
		{ "fire_age_map", "sampler2D" }, // R: years since the ground there burnt / 2 (0 never), over fire_char_rect
		{ "fire_char_rect", "vec4" },
		{ "fire_wind_map", "sampler2D" },
		{ "fire_wind_rect", "vec4" },
		{ "grass_wind", "vec4" },
		{ "forest_floor_map", "sampler2D" },
		{ "forest_floor_rect", "vec4" },
		{ "forest_scan_leaves", "sampler2D" },
		{ "forest_scan_needles", "sampler2D" },
		{ "forest_scan_moss", "sampler2D" },
		{ "forest_scan_tile", "vec4" },
		{ "vegetation_far_map", "sampler2D" },
		{ "vegetation_far_rect", "vec4" },
		{ "vegetation_far_range", "float" },
		{ "vegetation_far_shade", "float" },
		{ "vegetation_near_radius", "float" },
	};
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/vegetation/undergrowth_density", PROPERTY_HINT_RANGE, "0.05,1,0.01"), 1.0); // VegetationField3D::_follow_quality_density().
	GLOBAL_DEF(PropertyInfo(Variant::FLOAT, "rendering/vegetation/grass_density", PROPERTY_HINT_RANGE, "0.05,1,0.01"), 1.0); // GrassField3D::_follow_quality_density().
	GLOBAL_DEF("rendering/vegetation/grass_cast_shadows", true); // Per frame (GrassField3D::_follow_blade_shadows()).
	for (const auto &g : globals) {
		Dictionary d;
		d["type"] = g.type;
		// A scale is 1 until a field sets it.
		const bool unit = String(g.name) == "grass_ground_far_scale" || String(g.name) == "vegetation_far_shade" || String(g.name) == "crop_ground_view";
		d["value"] = String(g.type) == "vec4" ? Variant(unit ? Vector4(1, 1, 1, 1) : Vector4()) : (String(g.type) == "float" ? Variant(unit ? 1.0f : 0.0f) : Variant(""));
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, String("shader_globals/") + g.name, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), d);
	}
}

void uninitialize_vegetation_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	TreeGenerator::free_climber_leaves();
	PlantGenerator::free_shaders();
	GrassField3D::free_gpu_fill();
	VegetationField3D::free_floor_scans();
	VegetationMotionBound::free_bend_map();
}
