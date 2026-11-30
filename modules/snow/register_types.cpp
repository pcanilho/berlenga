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

#include "snow_climate.h"
#include "snow_clumps_3d.h"
#include "snow_cornice_3d.h"
#include "snow_avalanche_3d.h"
#include "snow_bodies_3d.h"
#include "snow_powder_cloud_3d.h"
#include "snow_rime_3d.h"
#include "snow_lake_ice_3d.h"
#include "snow_cover_3d.h"
#include "snow_fall_3d.h"
#include "snow_icicles_3d.h"
#include "snow_surface_3d.h"

#include "core/object/class_db.h"

void initialize_snow_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	// The snow_map and snow_map_rect shader globals are declared with BaseMaterial3D's (material.cpp).
	GDREGISTER_CLASS(SnowClimate);
	GDREGISTER_CLASS(SnowCover3D);
	GDREGISTER_CLASS(SnowCornice3D);
	GDREGISTER_CLASS(SnowLakeIce3D);
	GDREGISTER_CLASS(SnowBodies3D);
	GDREGISTER_CLASS(SnowAvalanche3D);
	GDREGISTER_CLASS(SnowPowderCloud3D);
	GDREGISTER_CLASS(SnowSurface3D);
	GDREGISTER_CLASS(SnowFall3D);
	GDREGISTER_CLASS(SnowIcicles3D);
	GDREGISTER_CLASS(SnowRime3D);
	GDREGISTER_CLASS(SnowClumps3D);
}

void uninitialize_snow_module(ModuleInitializationLevel p_level) {
}
