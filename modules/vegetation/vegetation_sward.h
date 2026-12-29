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

#include "plant_species.h"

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

class TerrainDataMap3D;
class VegetationField3D;

// What many VegetationField3D::sward_at() calls in a row share: the species that shade the sward or lay litter (read
// again after the biome changes, so never kept past a frame) and, where site_read, the ground's fields at the point.
struct VegetationSwardRead {
	LocalVector<const PlantSpecies *> species;
	PlantSpecies::Site site;
	bool site_read = false;
};

// One grid of points for VegetationField3D::sward_grid_run().
struct VegetationSwardGrid {
	const VegetationField3D *field = nullptr; // Null: no undergrowth.
	const VegetationField3D *canopy = nullptr; // Its canopy_field, unless it is the field itself.
	const TerrainDataMap3D *map = nullptr; // Null: no shade anywhere.
	VegetationSwardRead read;
	LocalVector<Ref<PlantSpecies>> held; // The read's species.
	uint64_t rules = 0;
	Vector3 origin;
	float step = 0.0f;
	int side = 0;
	VegetationSwardGround ground; // Keeps what does not change between two grids of the same points.
	bool known = false; // Out: it was used, not made.
};
