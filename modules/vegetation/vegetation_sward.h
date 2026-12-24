/**************************************************************************/
/*  vegetation_sward.h                                                    */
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

#include "core/math/vector3.h"
#include "core/object/object_id.h"
#include "core/templates/local_vector.h"

// What VegetationField3D::sward_grid() found on a square grid of points that only the ground and the species' own rules
// decide: how well the ground suits each species that shades the sward. A grass tile keeps it between its fills (the
// caller owns it); the crowns' shade, root pits and the field's context are asked again each time. It says what it was
// made for, so one made for other points, rules or ground is made anew.
struct VegetationSwardGround {
	ObjectID map;
	uint64_t bake = 0; // TerrainDataMap3D::get_bake_count(); 0: nothing kept yet.
	uint64_t rules = 0; // The species and their rules (PlantSpecies::hash_site_rules()).
	Vector3 origin;
	float step = 0.0f;
	int side = 0;
	LocalVector<int> first; // Per species of the read: where its points start in suits, -1 where it suits none of them.
	LocalVector<float> suits;

	uint32_t size() const { return suits.size() + first.size(); }
};
