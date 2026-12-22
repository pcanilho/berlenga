/**************************************************************************/
/*  plant_survey.h                                                        */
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

#include "core/io/resource.h"
#include "core/math/rect2.h"
#include "core/variant/typed_array.h"

// Known plants (docs/ideas/survey-terrain.md, item 2): one record a plant, as a tree inventory or a lidar
// individual-tree detection gives them (lidR locate_trees: one point a tree, its height; segment_trees: its crown).
// A VegetationField3D with this survey places each record as a plant of its species, the generated variant nearest
// its height and form scaled to its height, and keeps its own pattern clear of them.
class PlantSurvey : public Resource {
	GDCLASS(PlantSurvey, Resource);

	PackedVector4Array records; // x, z (world m), height (m), crown radius (m, 0 unknown)
	PackedInt32Array kinds; // per record: its kind code
	PackedInt32Array kind_species; // kind -> the field's species index (-1 none); empty: the kind is the species index
	// lidR's individual tree detection finds trees from hmin = 2 m by default (locate_trees / lmf): what a complete
	// survey can be trusted to hold.
	float min_height = 2.0f;
	// Every tree over min_height in the area is listed (a lidar survey): no generated tree (crowned species) is placed
	// in the area, the understory still is. Off for a partial list (a few landmark trees).
	bool complete = true;
	Rect2 area; // where the survey is complete; empty: the records' bounds grown by complete_margin
	float complete_margin = 5.0f; // m round the records' bounds (about a crown's radius)

protected:
	static void _bind_methods();

public:
	void add_plant(const Vector3 &p_position, float p_height, float p_crown_radius = 0.0f, int p_kind = 0);
	void clear();
	int get_count() const { return records.size(); }
	Vector3 get_position(int p_index) const;
	float get_height(int p_index) const;
	float get_crown_radius(int p_index) const;
	int get_kind(int p_index) const;
	// The field species a record is (kind_species), -1 none.
	int get_species_of(int p_index) const;

	void set_records(const PackedVector4Array &p_records);
	PackedVector4Array get_records() const { return records; }
	void set_kinds(const PackedInt32Array &p_kinds);
	PackedInt32Array get_kinds() const { return kinds; }
	void set_kind_species(const PackedInt32Array &p_map);
	PackedInt32Array get_kind_species() const { return kind_species; }
	void set_min_height(float p_height);
	float get_min_height() const { return min_height; }
	void set_complete(bool p_complete);
	bool is_complete() const { return complete; }
	void set_area(const Rect2 &p_area);
	Rect2 get_area() const { return area; }
	void set_complete_margin(float p_margin);
	float get_complete_margin() const { return complete_margin; }
	// The records' bounds (world xz).
	Rect2 get_bounds() const;
	// Where the survey is complete: area, or the bounds grown by complete_margin.
	Rect2 get_complete_area() const;
};
