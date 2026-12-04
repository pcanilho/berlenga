/**************************************************************************/
/*  vegetation_setup.h                                                    */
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

#include "species_mix.h"

class PlantSpecies;

// A ready-made vegetation setup (docs/ideas/editor-tools.md, I): the species a field grows, their measured mix, and
// the settings it expects from the shared systems (the leaves' shedding, the blades' width). apply() gives a
// VegetationField3D its biome and sets those systems through their own nodes, never copies of them; it returns the
// values it replaced, so restore() (an editor's undo) puts them back.
class VegetationSetup : public Resource {
	GDCLASS(VegetationSetup, Resource);

	TypedArray<PlantSpecies> species; // Placed before the mix's (groves, then their edges).
	Ref<SpeciesMix> mix;
	Dictionary settings; // "Class:property" -> value, set on the first node of that class in the field's scene.
	String source; // Where the setup's numbers come from.

	static Node *_scene_root(Node *p_field);
	static Object *_find_class(Node *p_root, const StringName &p_class);

protected:
	static void _bind_methods();

public:
	void set_species(const TypedArray<PlantSpecies> &p_species);
	TypedArray<PlantSpecies> get_species() const { return species; }
	void set_mix(const Ref<SpeciesMix> &p_mix);
	Ref<SpeciesMix> get_mix() const { return mix; }
	void set_settings(const Dictionary &p_settings);
	Dictionary get_settings() const { return settings; }
	void set_source(const String &p_source);
	String get_source() const { return source; }

	// Gives p_field (a VegetationField3D) a new Biome of the species and the mix, and sets each setting on its node.
	// Returns what it replaced: "biome" and each setting it found, for restore(). Settings whose node is missing are
	// listed under "missing" (the editor offers to add them).
	Dictionary apply(Node *p_field) const;
	static void restore(Node *p_field, const Dictionary &p_previous);

	// The bamboo meadow: moso groves (PlantGenerator.make_bamboo) with their shrub mantle (make_bamboo_edge) in a
	// cogon-grass levee sward mixed by its survey (Ishida, Ema and Kuroda 2022, type A1), mown to its 0.5 m canopy.
	static Ref<VegetationSetup> make_bamboo_meadow(int p_variants = 3, bool p_textures = true, const Dictionary &p_season = Dictionary());
};
