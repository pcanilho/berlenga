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

#include "world_beaver_dam_3d.h"
#include "foot_placement_modifier_3d.h"
#include "world_burn_scar_3d.h"
#include "world_contracts.h"
#include "world_exclusion_3d.h"
#include "shot_list.h"
#include "streaming_source_3d.h"

#ifdef TOOLS_ENABLED
#include "editor/plugins/editor_plugin.h"
#include "editor/world_mask_paint_plugin.h"
#include "editor/world_mix_plugin.h"
#include "editor/world_setup_plugin.h"
#include "editor/shot_list_plugin.h"
#include "editor/world_map_plugin.h"
#include "editor/world_sun_plugin.h"
#endif

#include "core/config/engine.h"
#include "core/object/class_db.h"

static WorldContracts *world_contracts = nullptr;

void initialize_world_module(ModuleInitializationLevel p_level) {
	if (p_level == MODULE_INITIALIZATION_LEVEL_SCENE) {
		GDREGISTER_CLASS(WorldBurnScar3D); // a producer node: scene level
		GDREGISTER_CLASS(WorldBeaverDam3D);
		GDREGISTER_CLASS(WorldExclusion3D);
		GDREGISTER_CLASS(WorldFill3D);
		GDREGISTER_CLASS(StreamingSource3D);
		GDREGISTER_CLASS(FootPlacementModifier3D);
		GDREGISTER_CLASS(ShotList);
		return;
	}
#ifdef TOOLS_ENABLED
	if (p_level == MODULE_INITIALIZATION_LEVEL_EDITOR) {
		EditorPlugins::add_by_type<WorldMaskPaintPlugin>();
		EditorPlugins::add_by_type<WorldSunPlugin>();
		EditorPlugins::add_by_type<WorldMixPlugin>();
		EditorPlugins::add_by_type<WorldSetupPlugin>();
		EditorPlugins::add_by_type<ShotListPlugin>();
		EditorPlugins::add_by_type<WorldMapPlugin>();
		return;
	}
#endif
	// Core level, so the modules that produce and consume contracts (registered at scene level) find it.
	if (p_level != MODULE_INITIALIZATION_LEVEL_CORE) {
		return;
	}
	GDREGISTER_CLASS(WorldWeather);
	GDREGISTER_CLASS(WorldWater);
	GDREGISTER_CLASS(WorldGround);
	GDREGISTER_CLASS(WorldFire);
	GDREGISTER_CLASS(WorldCaves);
	GDREGISTER_CLASS(WorldSnow);
	GDREGISTER_CLASS(WorldStand);
	GDREGISTER_CLASS(WorldContracts);
	world_contracts = memnew(WorldContracts);
	Engine::get_singleton()->add_singleton(Engine::Singleton("WorldContracts", WorldContracts::get_singleton()));
}

void uninitialize_world_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_CORE) {
		return;
	}
	if (world_contracts) {
		Engine::get_singleton()->remove_singleton("WorldContracts");
		memdelete(world_contracts);
		world_contracts = nullptr;
	}
}
