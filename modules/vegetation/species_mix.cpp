/**************************************************************************/
/*  species_mix.cpp                                                       */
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

#include "species_mix.h"

#include "core/object/class_db.h"

#include "plant_species.h"
#include "vegetation_field_3d.h"

int SpeciesMix::add_species(const Ref<PlantSpecies> &p_species, float p_frequency, float p_clump_size, const String &p_source) {
	ERR_FAIL_COND_V(p_species.is_null(), -1);
	Entry e;
	e.species = p_species;
	e.frequency = CLAMP(p_frequency, 0.0f, 1.0f);
	e.clump_size = MAX(p_clump_size, 0.0f);
	e.source = p_source;
	entries.push_back(e);
	emit_changed();
	return entries.size() - 1;
}

void SpeciesMix::clear() {
	entries.clear();
	emit_changed();
}

Ref<PlantSpecies> SpeciesMix::get_species(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), Ref<PlantSpecies>());
	return entries[p_index].species;
}

float SpeciesMix::get_frequency(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), 0.0f);
	return entries[p_index].frequency;
}

float SpeciesMix::get_clump_size(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), 0.0f);
	return entries[p_index].clump_size;
}

String SpeciesMix::get_source(int p_index) const {
	ERR_FAIL_INDEX_V(p_index, entries.size(), String());
	return entries[p_index].source;
}

void SpeciesMix::set_seed(int p_seed) {
	seed = p_seed;
	emit_changed();
}

TypedArray<PlantSpecies> SpeciesMix::apply() {
	TypedArray<PlantSpecies> out;
	for (int i = 0; i < entries.size(); i++) {
		const Entry &e = entries[i];
		// A species found everywhere (frequency 1) or with no clump size keeps its own placement.
		if (e.frequency < 0.999f && e.clump_size > 0.0f) {
			e.species->set_patch_scale(e.clump_size);
			e.species->set_patch_cover(e.frequency);
			e.species->set_patch_seed(seed + 7919 * (i + 1)); // Its own patches, not its neighbours'.
		}
		out.push_back(e.species);
	}
	return out;
}

PackedFloat32Array SpeciesMix::get_placed_frequencies(const Node *p_field) const {
	PackedFloat32Array out;
	out.resize(entries.size());
	out.fill(-1.0f);
	const VegetationField3D *field = Object::cast_to<VegetationField3D>(p_field);
	ERR_FAIL_NULL_V_MSG(field, out, "Needs a VegetationField3D.");
	const Ref<Biome> biome = field->get_biome();
	if (biome.is_null()) {
		return out;
	}
	const TypedArray<PlantSpecies> list = biome->get_species();
	// The placed ground: the cells (at each entry's size) any species of the field has a plant in.
	LocalVector<PackedVector3Array> all;
	for (int s = 0; s < list.size(); s++) {
		all.push_back(field->get_placements(s));
	}
	for (int i = 0; i < entries.size(); i++) {
		// A quarter of the clump size: cells as large as the patches nearly all touch one, whatever the cover.
		const float cell = MAX(entries[i].clump_size * 0.25f, 0.5f);
		int si = -1;
		for (int s = 0; s < list.size(); s++) {
			if (Ref<PlantSpecies>(list[s]) == entries[i].species) {
				si = s;
				break;
			}
		}
		if (si < 0) {
			continue;
		}
		HashSet<Vector2i> ground;
		HashSet<Vector2i> held;
		for (uint32_t s = 0; s < all.size(); s++) {
			for (const Vector3 &p : all[s]) {
				const Vector2i c(int(Math::floor(p.x / cell)), int(Math::floor(p.z / cell)));
				ground.insert(c);
				if (int(s) == si) {
					held.insert(c);
				}
			}
		}
		out.set(i, ground.is_empty() ? 0.0f : float(held.size()) / float(ground.size()));
	}
	return out;
}

float SpeciesMix::constancy_frequency(const String &p_class) {
	const String c = p_class.strip_edges().to_upper();
	if (c == "V") {
		return 0.905f;
	} else if (c == "IV") {
		return 0.705f;
	} else if (c == "III") {
		return 0.505f;
	} else if (c == "II") {
		return 0.305f;
	} else if (c == "I") {
		return 0.105f;
	} else if (c == "+") {
		return 0.03f;
	} else if (c == "R") {
		return 0.01f;
	}
	ERR_FAIL_V_MSG(0.0f, vformat("Unknown constancy class '%s' (V, IV, III, II, I, + or r).", p_class));
}

void SpeciesMix::_bind_methods() {
	ClassDB::bind_method(D_METHOD("add_species", "species", "frequency", "clump_size", "source"), &SpeciesMix::add_species, DEFVAL(String()));
	ClassDB::bind_method(D_METHOD("clear"), &SpeciesMix::clear);
	ClassDB::bind_method(D_METHOD("get_species_count"), &SpeciesMix::get_species_count);
	ClassDB::bind_method(D_METHOD("get_species", "index"), &SpeciesMix::get_species);
	ClassDB::bind_method(D_METHOD("get_frequency", "index"), &SpeciesMix::get_frequency);
	ClassDB::bind_method(D_METHOD("get_clump_size", "index"), &SpeciesMix::get_clump_size);
	ClassDB::bind_method(D_METHOD("get_source", "index"), &SpeciesMix::get_source);
	ClassDB::bind_method(D_METHOD("set_seed", "seed"), &SpeciesMix::set_seed);
	ClassDB::bind_method(D_METHOD("get_seed"), &SpeciesMix::get_seed);
	ClassDB::bind_method(D_METHOD("apply"), &SpeciesMix::apply);
	ClassDB::bind_method(D_METHOD("get_placed_frequencies", "field"), &SpeciesMix::get_placed_frequencies);
	ClassDB::bind_static_method("SpeciesMix", D_METHOD("constancy_frequency", "class"), &SpeciesMix::constancy_frequency);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");
}
