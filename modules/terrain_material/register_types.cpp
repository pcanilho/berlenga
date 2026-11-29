/**************************************************************************/
/*  register_types.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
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

#include "register_types.h"

#include "terrain_material_3d.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

void initialize_terrain_material_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(TerrainMaterialLayer);
	GDREGISTER_CLASS(TerrainMaterial3D);
	// The generator's geology globals, declared so the material compiles before a TerrainGenerator3D publishes them
	// (rect width 0 = no geology: the material falls back to slope and height rules).
	const struct {
		const char *name;
		const char *type;
	} globals[] = {
		{ "terrain_geology_map", "sampler2D" },
		{ "terrain_geology_rect", "vec4" },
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
		// Landscape3D's bank relief for the same patch (x metres).
		{ "terrain_bank_relief", "vec4" },
		// The climate for bare soil: TerrainDataMap3D's climate map (G precipitation m a year), else the weather's
		// season climate (x precipitation mm a year, w 1 when set).
		{ "terrain_climate_map", "sampler2D" },
		{ "terrain_climate_rect", "vec4" },
		{ "weather_climate", "vec4" },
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
}
