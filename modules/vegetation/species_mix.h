/**************************************************************************/
/*  species_mix.h                                                         */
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
#include "core/variant/typed_array.h"

class PlantSpecies;
class VegetationField3D;

// A plant community as measured in the field: each species with how often it is found and the size of its clumps
// (docs/ideas/plant-generator.md, "Species mix"). A vegetation survey's constancy (the share of surveyed stands a
// species turns up in) becomes the share of patches, each about clump_size across, that the species grows in, each
// species on its own patches: the ground changes from patch to patch with the measured frequencies, rather than every
// species everywhere at once.
class SpeciesMix : public Resource {
	GDCLASS(SpeciesMix, Resource);

	struct Entry {
		Ref<PlantSpecies> species;
		float frequency = 1.0f; // 0..1: the share of patches it grows in.
		float clump_size = 4.0f; // m across.
		String source; // Where the numbers come from.
		// Optional: the species' cover (%) in each quadrat of one stand, from a survey's quadrat table. With it the
		// species grows everywhere thinly and densely in clumps, as measured, instead of on frequency's patches.
		PackedFloat32Array covers;
	};
	Vector<Entry> entries;
	int seed = 0;

protected:
	static void _bind_methods();
	// Stored per entry as species_<i>/plant, frequency, clump_size and source, so a mix saves and shows in the
	// inspector.
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	void set_species_count(int p_count);
	void set_species(int p_index, const Ref<PlantSpecies> &p_species);
	void set_frequency(int p_index, float p_frequency);
	void set_clump_size(int p_index, float p_clump_size);
	void set_source(int p_index, const String &p_source);
	void set_covers(int p_index, const PackedFloat32Array &p_covers);
	PackedFloat32Array get_covers(int p_index) const;
	int add_species(const Ref<PlantSpecies> &p_species, float p_frequency, float p_clump_size, const String &p_source);
	void clear();
	int get_species_count() const { return entries.size(); }
	Ref<PlantSpecies> get_species(int p_index) const;
	float get_frequency(int p_index) const;
	float get_clump_size(int p_index) const;
	String get_source(int p_index) const;
	void set_seed(int p_seed);
	int get_seed() const { return seed; }

	// Sets each species' patches (scale, cover, seed) from its entry and returns the species, for a Biome.
	TypedArray<PlantSpecies> apply();

	// How often each species was placed, to set against its frequency: the share of the cells (a quarter of
	// clump_size across) over the ground the field has placed plants on that hold at least one of it. -1 where the
	// field does not grow it.
	PackedFloat32Array get_placed_frequencies(const Node *p_field) const;

	// A phytosociological constancy class as the middle of its range (Braun-Blanquet 1964, Pflanzensoziologie):
	// V 81-100% of stands, IV 61-80, III 41-60, II 21-40, I 1-20, + and r rarer still.
	static float constancy_frequency(const String &p_class);
	// A species' clumping inside one stand from its cover in each quadrat (percent, 0 where absent): the quadrats
	// above its mean cover are its clumps. Returns (the clumps' share of the quadrats, the cover between the clumps
	// as a share of the cover in them). Quadrat surveys find most species thin nearly everywhere and dense in a few
	// quadrats (e.g. Tsutsumi et al. 2022, PLOS ONE 17:e0275808, S2 Table).
	static Vector2 cover_clumping(const PackedFloat32Array &p_covers);
};
