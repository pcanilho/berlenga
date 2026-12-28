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

#include "cave_network_3d.h"
#include "rock_field_3d.h"
#include "rock_generator.h"
#include "rock_moss.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

void initialize_rocks_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(RockGenerator);
	GDREGISTER_CLASS(RockField3D);
	GDREGISTER_CLASS(CaveNetwork3D);
#ifndef NAVIGATION_3D_DISABLED
	RockField3D::navmesh_parse_init();
#endif
	// The rock shader's ground blend reads the generator's geology map: declared so it compiles before a
	// TerrainGenerator3D publishes it (rect width 0 = none), whichever module registers first.
	// The contact map the terrain material reads (ground_contact), likewise.
	// And the far cover map (RockField3D far tier: the stones' plan cover and colour to 4 km).
	// And where each texel's far tone takes over from the drawn stones (rock_far_reach_map).
	// And the frost-sorted ground (terrain_frost_map: gate, stone share) for the terrain material.
	// And the dunes' finer sand share, which terrain_geology() reads.
	const char *globals[11][2] = { { "terrain_geology_map", "sampler2D" }, { "terrain_geology_rect", "vec4" }, { "terrain_dune_cover_map", "sampler2D" }, { "terrain_dune_cover_rect", "vec4" }, { "rock_contact_map", "sampler2D" }, { "rock_contact_rect", "vec4" }, { "rock_far_cover_map", "sampler2D" }, { "rock_far_cover_rect", "vec4" }, { "rock_far_reach_map", "sampler2D" }, { "terrain_frost_map", "sampler2D" }, { "terrain_frost_rect", "vec4" } };
	for (int i = 0; i < 11; i++) {
		const String setting = String("shader_globals/") + globals[i][0];
		if (ProjectSettings::get_singleton()->has_setting(setting)) {
			continue;
		}
		Dictionary d;
		d["type"] = globals[i][1];
		d["value"] = String(globals[i][1]) == "vec4" ? Variant(Vector4()) : Variant("");
		GLOBAL_DEF(PropertyInfo(Variant::DICTIONARY, setting, PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NO_EDITOR), d);
	}
}

void uninitialize_rocks_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	RockGenerator::finish();
	RockMoss::finish();
}
