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

#include "terrain_material_3d.h"
#include "terrain_marking.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

void initialize_terrain_material_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(TerrainMaterialLayer);
	GDREGISTER_CLASS(TerrainMaterial3D);
	GDREGISTER_CLASS(TerrainMarking);
	// The generator's geology globals, declared so the material compiles before a TerrainGenerator3D publishes them
	// (rect width 0 = no geology: the material falls back to slope and height rules).
	const struct {
		const char *name;
		const char *type;
	} globals[] = {
		{ "terrain_geology_map", "sampler2D" },
		{ "terrain_geology_rect", "vec4" },
		// The dunes' sand share on their own finer grid (terrain_geology() takes the larger).
		{ "terrain_dune_cover_map", "sampler2D" },
		{ "terrain_dune_cover_rect", "vec4" },
		{ "terrain_detail_keep_map", "sampler2D" },
		// The droplet erosion's flow and deposits (TerrainGenerator3D.tile_erosion_enabled): rills and gullies.
		{ "terrain_tile_flow_map", "sampler2D" },
		{ "terrain_tile_flow_rect", "vec4" },
		// Loose sand depth on the dune fields (the sand's dune-scale tone).
		{ "terrain_sand_interdune_map", "sampler2D" },
		{ "terrain_sand_interdune_rect", "vec4" },
		{ "terrain_sand_wind", "vec4" },
		// The generator's fall spray, and the plant cover colour the far ground blends to (vegetation publishes it).
		{ "terrain_spray_potential", "sampler2D" },
		{ "terrain_spray_rect", "vec4" },
		{ "terrain_cover_map", "sampler2D" },
		{ "terrain_cover_rect", "vec4" },
		// The tree canopy per cell over the whole map (VegetationField3D.canopy_map_enabled): R closure, G top height over
		// the ground / 64 m, B conifer share, A leaves on; the colour map rgb sRGB crowns from above, a closure.
		{ "terrain_canopy_map", "sampler2D" },
		{ "terrain_canopy_color", "sampler2D" },
		{ "terrain_canopy_rect", "vec4" },
		// Where the vegetation's trees end, m from the camera (VegetationField3D.get_tree_reach); 0: none published.
		{ "vegetation_tree_reach", "float" },
		// Where stones sit (RockField3D.ground_contact publishes it).
		{ "rock_contact_map", "sampler2D" },
		{ "rock_far_cover_map", "sampler2D" },
		{ "rock_far_cover_rect", "vec4" },
		{ "rock_far_reach_map", "sampler2D" },
		{ "rock_contact_rect", "vec4" },
		// The frost-sorted ground (RockField3D frost_sorting publishes it): r gate, g stone share.
		{ "terrain_frost_map", "sampler2D" },
		{ "terrain_frost_rect", "vec4" },
		// The last glaciers' flow and wear, for ice-worn rock in the detail normal (TerrainGenerator3D.ice_worn_detail).
		{ "terrain_ice_flow", "sampler2D" },
		{ "terrain_ice_flow_rect", "vec4" },
		// The ground's seen sky (TerrainGenerator3D.sky_occlusion).
		{ "terrain_sky_map", "sampler2DArray" },
		{ "terrain_sky_rect", "vec4" },
		{ "terrain_sky_full", "vec4" },
		{ "terrain_sky_full2", "vec4" },
		{ "terrain_sky_full3", "float" },
		{ "terrain_sky_below", "float" },
		{ "terrain_ground_albedo", "sampler2D" },
		{ "terrain_sky_near_map", "sampler2DArray" },
		{ "terrain_sky_near_rect", "vec4" },
		{ "terrain_sky_near_grid", "vec4" },
		// The far sun shadows' horizon map (TerrainGenerator3D.update_sun_horizon).
		{ "terrain_sun_horizon_map", "sampler2D" },
		{ "terrain_sun_horizon_frame", "vec4" },
		{ "terrain_sun_horizon_size", "vec4" },
		{ "terrain_sun_near_map", "sampler2D" },
		{ "terrain_sun_near_frame", "vec4" },
		{ "terrain_sun_near_size", "vec4" },
		// The stand's worn trails and fresh rooting (Landscape3D publishes it).
		{ "terrain_stand_map", "sampler2D" },
		{ "terrain_stand_rect", "vec4" },
		// Landscape3D's cliff relief for the ground patch drawn over it (metres, landscape origin).
		{ "terrain_cliff_relief", "vec4" },
		// The drawn ground's relief over the heightfield for GPU placers (WorldGround.relief_at): R height m, G share.
		{ "terrain_relief_map", "sampler2D" },
		{ "terrain_relief_rect", "vec4" },
		// Landscape3D's cliff relief share round the camera (R), for no soil on shelves between walls.
		{ "terrain_cliff_map", "sampler2D" },
		{ "terrain_cliff_rect", "vec4" },
		// The height of the cliff's foot under each of its texels (R, m; the ground's own height off the walls), for
		// what grows or stains near the foot (desert varnish's iron band).
		{ "terrain_cliff_foot_map", "sampler2D" },
		// The landscape's grid-node normals under that patch (GroundSurface3D publishes them): ENO xz, central xz.
		{ "ground_deform_land_n", "sampler2D" },
		{ "ground_deform_land_rect", "vec4" },
		// What the reliefs' scales are held to under it (GroundSurface3D; R the cliffs', G the banks', m), over
		// ground_deform_height_rect.
		{ "ground_deform_relief_scale", "sampler2D" },
		// Landscape3D's bank relief for the same patch (x metres).
		{ "terrain_bank_relief", "vec4" },
		// The climate for bare soil: TerrainDataMap3D's climate map (G precipitation m a year), else the weather's
		// season climate (x precipitation mm a year, w 1 when set).
		{ "terrain_climate_map", "sampler2D" },
		{ "terrain_climate_rect", "vec4" },
		{ "weather_climate", "vec4" },
		// The ground's virtual texture (Landscape3D's TerrainVirtualTexture publishes it): eight page atlases, the
		// clipmap's indirection and its levels' windows, the side pages' hash table; params w 0 = none (the blend per
		// pixel).
		{ "terrain_vt_atlas0", "sampler2D" },
		{ "terrain_vt_atlas1", "sampler2D" },
		{ "terrain_vt_atlas2", "sampler2D" },
		{ "terrain_vt_atlas3", "sampler2D" },
		{ "terrain_vt_atlas4", "sampler2D" },
		{ "terrain_vt_atlas5", "sampler2D" },
		{ "terrain_vt_atlas6", "sampler2D" },
		{ "terrain_vt_atlas7", "sampler2D" }, // the layer blend's relief (TerrainVirtualTexture::RELIEF_ATLAS)
		{ "terrain_vt_side_hash", "sampler2D" },
		{ "terrain_vt_indirection", "sampler2D" },
		{ "terrain_vt_levels", "sampler2D" },
		{ "terrain_vt_params", "vec4" },
		{ "terrain_vt_params2", "vec4" },
		{ "terrain_vt_sun", "vec4" },
	};
	for (const auto &g : globals) {
		if (ProjectSettings::get_singleton()->has_setting(String("shader_globals/") + g.name)) {
			continue;
		}
		Dictionary d;
		d["type"] = g.type;
		d["value"] = String(g.type) == "vec4" ? Variant(Vector4()) : (String(g.type) == "float" ? Variant(0.0) : Variant(""));
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, String("shader_globals/") + g.name, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), d);
	}
}

void uninitialize_terrain_material_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		TerrainMaterial3D::free_shared();
	}
}
