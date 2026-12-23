/**************************************************************************/
/*  vegetation_setup.cpp                                                  */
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

#include "vegetation_setup.h"

#include "core/object/class_db.h"
#include "scene/main/node.h"

#include "plant_generator.h"
#include "plant_species.h"
#include "vegetation_field_3d.h"

#include "modules/terrain_deform/world_progress.h"

void VegetationSetup::set_species(const TypedArray<PlantSpecies> &p_species) {
	species = p_species;
	emit_changed();
}

void VegetationSetup::set_mix(const Ref<SpeciesMix> &p_mix) {
	mix = p_mix;
	emit_changed();
}

void VegetationSetup::set_settings(const Dictionary &p_settings) {
	settings = p_settings;
	emit_changed();
}

void VegetationSetup::set_source(const String &p_source) {
	source = p_source;
	emit_changed();
}

// The field's scene: its owner (an edited or instanced scene), else its topmost ancestor under the tree's root.
Node *VegetationSetup::_scene_root(Node *p_field) {
	if (p_field->get_owner()) {
		return p_field->get_owner();
	}
	Node *n = p_field;
	while (n->get_parent() && n->get_parent()->get_parent()) {
		n = n->get_parent();
	}
	return n;
}

Object *VegetationSetup::_find_class(Node *p_root, const StringName &p_class) {
	if (p_root->is_class(p_class)) {
		return p_root;
	}
	for (int i = 0; i < p_root->get_child_count(); i++) {
		if (Object *o = _find_class(p_root->get_child(i), p_class)) {
			return o;
		}
	}
	return nullptr;
}

Dictionary VegetationSetup::apply(Node *p_field) const {
	Dictionary previous;
	VegetationField3D *field = Object::cast_to<VegetationField3D>(p_field);
	ERR_FAIL_NULL_V_MSG(field, previous, "VegetationSetup.apply needs a VegetationField3D.");
	previous["biome"] = field->get_biome();
	Ref<Biome> b;
	b.instantiate();
	b->set_species(species);
	if (mix.is_valid()) {
		b->set_mix(mix);
	}
	Node *root = _scene_root(field);
	Dictionary old_settings;
	PackedStringArray missing;
	for (const KeyValue<Variant, Variant> &kv : settings) {
		const String key = kv.key;
		const int colon = key.find_char(':');
		ERR_CONTINUE_MSG(colon < 0, vformat("Setting '%s' is not 'Class:property'.", key));
		Object *o = _find_class(root, StringName(key.substr(0, colon)));
		if (!o) {
			missing.push_back(key.substr(0, colon));
			continue;
		}
		const StringName prop = key.substr(colon + 1);
		bool valid = false;
		const Variant was = o->get(prop, &valid);
		ERR_CONTINUE_MSG(!valid, vformat("'%s' has no property '%s'.", key.substr(0, colon), prop));
		old_settings[key] = was;
		o->set(prop, kv.value);
	}
	previous["settings"] = old_settings;
	previous["missing"] = missing;
	field->set_biome(b);
	return previous;
}

void VegetationSetup::restore(Node *p_field, const Dictionary &p_previous) {
	VegetationField3D *field = Object::cast_to<VegetationField3D>(p_field);
	ERR_FAIL_NULL_MSG(field, "VegetationSetup.restore needs a VegetationField3D.");
	Node *root = _scene_root(field);
	const Dictionary old_settings = p_previous.get("settings", Dictionary());
	for (const KeyValue<Variant, Variant> &kv : old_settings) {
		const String key = kv.key;
		const int colon = key.find_char(':');
		if (Object *o = colon < 0 ? nullptr : _find_class(root, StringName(key.substr(0, colon)))) {
			o->set(StringName(key.substr(colon + 1)), kv.value);
		}
	}
	field->set_biome(p_previous.get("biome", Variant()));
}

static Ref<PlantSpecies> _setup_species(PlantGenerator::Preset p_preset, int p_variants, bool p_textures, const Dictionary &p_season, float p_spacing, float p_footprint, float p_density, const Vector2 &p_scale, float p_visibility) {
	// Reference counted, as generate_variants() keys the world cache on it through a Variant (WorldCacheKey::object()):
	// on the stack its last reference freed stack memory.
	Ref<PlantGenerator> gen;
	gen.instantiate();
	gen->set_preset(p_preset);
	gen->set_textures(p_textures);
	gen->apply_preset_colors();
	gen->set_season(p_season);
	const TypedArray<ArrayMesh> v = gen->generate_variants(p_variants);
	TypedArray<Mesh> meshes;
	for (int i = 0; i < v.size(); i++) {
		Ref<ArrayMesh> m = v[i];
		m->set_meta("preset", int(p_preset));
		meshes.push_back(m);
	}
	Ref<PlantSpecies> sp;
	sp.instantiate();
	sp->set_meshes(meshes);
	sp->set_spacing(p_spacing);
	sp->set_footprint(p_footprint);
	sp->set_density(p_density);
	sp->set_scale_range(p_scale);
	sp->set_visibility_range(p_visibility);
	sp->set_meta("plant_preset", int(p_preset));
	return sp;
}

Ref<VegetationSetup> VegetationSetup::make_bamboo_meadow(int p_variants, bool p_textures, const Dictionary &p_season) {
	using P = PlantGenerator;
	Ref<VegetationSetup> s;
	s.instantiate();
	// Every mesh is built here, on the main thread (about 20 s in the editor): a stage per species, so the bar moves.
	WorldProgress progress("vegetation_setup", "Bamboo meadow", 13);
	progress.step("Bamboo groves");
	// The groves on about 45% of the ground, with their lit edges' shrub mantle.
	TypedArray<Resource> bam = PlantGenerator::make_bamboo(MAX(p_variants, 1) + 1, p_textures, p_season);
	ERR_FAIL_COND_V(bam.is_empty(), s);
	Ref<PlantSpecies> grove = bam[0];
	grove->set_patch_cover(0.45f);
	progress.step("Grove edge shrubs");
	const TypedArray<Resource> edge = PlantGenerator::make_bamboo_edge(grove, p_variants, p_textures, p_season);
	TypedArray<PlantSpecies> list;
	for (int i = 0; i < bam.size(); i++) {
		list.push_back(bam[i]);
	}
	for (int i = 0; i < edge.size(); i++) {
		list.push_back(edge[i]);
	}
	s->set_species(list);
	// The sward's plants by the survey's constancy classes, each on its own 4 m patches (the survey does not size its
	// stands). Tall plants cut to the levee meadows' 0.5 m canopy: they are mown several times a year (Ema et al. 2021,
	// cited by Ishida et al. 2022, p. 96). Spacings from measured stand densities where found (silver grass 40 tillers
	// a square metre, PMC9885154; mugwort 30-55 ramets, Barney et al. 2005), else drawn.
	struct Entry {
		P::Preset preset;
		float spacing, footprint, density;
		Vector2 scale;
		float visibility;
		const char *cls;
		const char *name;
	};
	const Entry entries[] = {
		{ P::PRESET_SILVER_GRASS, 1.0f, 0.3f, 0.9f, Vector2(0.33f, 0.4f), 60.0f, "V", "Miscanthus sinensis" },
		{ P::PRESET_MUGWORT, 0.3f, 0.1f, 0.9f, Vector2(0.37f, 0.45f), 25.0f, "V", "Artemisia indica" },
		{ P::PRESET_HORSETAIL, 0.15f, 0.0f, 0.9f, Vector2(1, 1), 7.0f, "IV", "Equisetum arvense" },
		{ P::PRESET_LOOSESTRIFE, 0.25f, 0.05f, 0.8f, Vector2(1, 1), 12.0f, "IV", "Lysimachia japonica" },
		{ P::PRESET_CINQUEFOIL, 0.3f, 0.05f, 0.8f, Vector2(1, 1), 12.0f, "III", "Potentilla freyniana" },
		{ P::PRESET_PASPALUM, 0.3f, 0.05f, 0.8f, Vector2(0.5f, 0.7f), 25.0f, "III", "Paspalum thunbergii" },
		{ P::PRESET_YELLOW_SORREL, 0.3f, 0.05f, 0.8f, Vector2(1, 1), 10.0f, "III", "Oxalis corniculata" },
		{ P::PRESET_GOLDENROD, 0.4f, 0.05f, 0.8f, Vector2(0.45f, 0.6f), 25.0f, "III", "Solidago virgaurea" },
		{ P::PRESET_BUSH_CLOVER, 0.6f, 0.05f, 0.8f, Vector2(1, 1), 12.0f, "III", "Lespedeza pilosa" },
		{ P::PRESET_VIOLET, 0.3f, 0.05f, 0.7f, Vector2(1, 1), 10.0f, "III", "Viola grypoceras" },
		{ P::PRESET_PLANTAIN, 0.3f, 0.05f, 0.7f, Vector2(1, 1), 15.0f, "r", "Plantago asiatica" },
	};
	Ref<SpeciesMix> m;
	m.instantiate();
	m->set_seed(3100);
	for (const Entry &e : entries) {
		progress.step(e.name);
		const Ref<PlantSpecies> sp = _setup_species(e.preset, p_variants, p_textures, p_season, e.spacing, e.footprint, e.density, e.scale, e.visibility);
		m->add_species(sp, SpeciesMix::constancy_frequency(e.cls), 4.0f, vformat("Ishida, Ema and Kuroda 2022, Vegetation Science 39:93, Table 2, A1 (%s, %s)", e.name, e.cls));
	}
	s->set_mix(m);
	// The shared systems: cogon grass's 1.5 cm basal blades (USDA FEIS) in the blade field, and the groves' leaves torn
	// off in the gusts.
	Dictionary set;
	set["GrassField3D:blade_width"] = 0.015f;
	set["LeafFall3D:wind_shed"] = 80.0f;
	s->set_settings(set);
	s->set_source("Ishida, Ema and Kuroda 2022 (Vegetation Science 39:93); docs/ideas/plant-generator.md");
	return s;
}

void VegetationSetup::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_species", "species"), &VegetationSetup::set_species);
	ClassDB::bind_method(D_METHOD("get_species"), &VegetationSetup::get_species);
	ClassDB::bind_method(D_METHOD("set_mix", "mix"), &VegetationSetup::set_mix);
	ClassDB::bind_method(D_METHOD("get_mix"), &VegetationSetup::get_mix);
	ClassDB::bind_method(D_METHOD("set_settings", "settings"), &VegetationSetup::set_settings);
	ClassDB::bind_method(D_METHOD("get_settings"), &VegetationSetup::get_settings);
	ClassDB::bind_method(D_METHOD("set_source", "source"), &VegetationSetup::set_source);
	ClassDB::bind_method(D_METHOD("get_source"), &VegetationSetup::get_source);
	ClassDB::bind_method(D_METHOD("apply", "field"), &VegetationSetup::apply);
	ClassDB::bind_static_method("VegetationSetup", D_METHOD("restore", "field", "previous"), &VegetationSetup::restore);
	ClassDB::bind_static_method("VegetationSetup", D_METHOD("make_bamboo_meadow", "variants", "textures", "season"), &VegetationSetup::make_bamboo_meadow, DEFVAL(3), DEFVAL(true), DEFVAL(Dictionary()));
	ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "species", PROPERTY_HINT_ARRAY_TYPE, MAKE_RESOURCE_TYPE_HINT("PlantSpecies")), "set_species", "get_species");
	ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "mix", PROPERTY_HINT_RESOURCE_TYPE, "SpeciesMix"), "set_mix", "get_mix");
	ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "settings"), "set_settings", "get_settings");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "source"), "set_source", "get_source");
}
