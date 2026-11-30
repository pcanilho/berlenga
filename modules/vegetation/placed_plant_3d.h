/**************************************************************************/
/*  placed_plant_3d.h                                                     */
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

#include "scene/3d/node_3d.h"

class MeshInstance3D;
class WorldExclusion3D;

// One plant placed by hand (docs/ideas/editor-tools.md, C; Unreal foliage mode's single place): a variant of a
// PlantSpecies at this node's transform. It draws the species' mesh and keeps the procedural plants (and, with
// clear_grass, the grass) out of its footprint, so a regenerated field never covers or removes it.
class PlacedPlant3D : public Node3D {
	GDCLASS(PlacedPlant3D, Node3D);

	Ref<PlantSpecies> species;
	int variant = 0;
	bool clear_grass = false;
	real_t clearance = -1.0; // m; < 0: the species' footprint
	MeshInstance3D *mesh_instance = nullptr;
	WorldExclusion3D *keep_out = nullptr;

	void _update();

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	void set_species(const Ref<PlantSpecies> &p_species);
	Ref<PlantSpecies> get_species() const { return species; }
	void set_variant(int p_variant);
	int get_variant() const { return variant; }
	void set_clear_grass(bool p_enable);
	bool is_clear_grass() const { return clear_grass; }
	void set_clearance(real_t p_metres);
	real_t get_clearance() const { return clearance; }
	real_t get_effective_clearance() const;

	PackedStringArray get_configuration_warnings() const override;
};
