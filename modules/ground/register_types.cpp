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

#include "ground_streamers_3d.h"
#include "ground_clods_3d.h"
#include "ground_debris_flow_3d.h"
#include "ground_decal_scatter_3d.h"
#include "ground_dust_3d.h"
#include "ground_leg_mud_3d.h"
#include "ground_ripples_gpu.h"
#include "ground_surface_3d.h"
#include "road_relief_3d.h"
#include "street_water_3d.h"

#include "core/config/project_settings.h"
#include "core/object/class_db.h"

void initialize_ground_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	// The ground_deform_* shader globals are declared with BaseMaterial3D's (material.cpp).
	GDREGISTER_CLASS(GroundSurface3D);
	GDREGISTER_CLASS(GroundStreamers3D);
	GDREGISTER_CLASS(GroundDust3D);
	GDREGISTER_CLASS(GroundLegMud3D);
	GDREGISTER_CLASS(GroundClods3D);
	GDREGISTER_CLASS(GroundDebrisFlow3D);
	GDREGISTER_CLASS(RoadRelief3D);
	GDREGISTER_CLASS(GroundDecalSet);
	GDREGISTER_CLASS(GroundDecalScatter3D);
	GDREGISTER_CLASS(StreetWater3D);
	GDREGISTER_CLASS(GroundRipplesGPU);
	// GroundSurface3D's patch: its fine triangles only on the square metres a print, water, ripples or ledges are on; off,
	// everywhere in its middle. Read every frame.
	GLOBAL_DEF("ground/patch/fine_triangles_where_marked", true);
	// Two triangles for each block of 4 x 4 quads of the patch where the ground lies even and bare. Read every frame.
	GLOBAL_DEF("ground/patch/large_triangles_where_even", true);
	// Where the wind ripples' steps run (GroundSurface3D): on the main thread (exact), on a worker over a copy (the
	// same steps a tick or more later, beside rendering; the default), or as a compute pass (GroundRipplesGPU; the same
	// rules, sums in another order). Read when a GroundSurface3D enters the tree.
	GLOBAL_DEF(PropertyInfo(Variant::INT, "ground/ripples/step_mode", PROPERTY_HINT_ENUM, "Main Thread,Worker,GPU Compute"), 1);
}

void uninitialize_ground_module(ModuleInitializationLevel p_level) {
}
