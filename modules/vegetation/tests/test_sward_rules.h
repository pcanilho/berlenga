/**************************************************************************/
/*  test_sward_rules.h                                                    */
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

#include "../plant_species.h"

#include "tests/test_macros.h"

namespace TestSwardRules {

// Grass tiles keep how well the ground suits the undergrowth for as long as PlantSpecies::hash_site_rules() stays the
// same: every property that can change get_site_suitability() has to change the hash.
TEST_CASE("[Vegetation][PlantSpecies] The site rules' hash follows every rule the suitability reads") {
	LocalVector<PlantSpecies::Site> sites;
	for (int i = 0; i < 400; i++) {
		const auto r = [&](int p_k, float p_lo, float p_hi) {
			return Math::lerp(p_lo, p_hi, float(hash_murmur3_one_32(uint32_t(i), uint32_t(p_k)) % 10007) / 10006.0f);
		};
		PlantSpecies::Site s;
		s.position = Vector3(r(0, -60, 60), 0, r(1, -60, 60));
		s.slope = r(2, 0, 80);
		s.water_depth = i % 3 ? 0.0f : r(3, -1, 1);
		s.water_distance = r(4, -20, 200);
		s.wetness = r(5, 2, 14);
		s.curvature = r(6, -1, 1);
		s.height = r(7, 0, 900);
		s.geology = i % 2;
		s.soil_depth = r(8, 0, 2);
		s.rock = r(9, 0, 1);
		s.talus = r(10, 0, 1);
		s.spray = r(11, 0, 0.4);
		s.climate = i % 4 != 1;
		s.temperature = r(12, -5, 20);
		s.january = r(13, -12, 5);
		s.july = r(14, 5, 28);
		s.precipitation = r(15, 200, 2500);
		s.aridity = r(16, 0, 3);
		s.sunlight = r(17, 50, 300);
		sites.push_back(s);
	}
	// The kinds of patches read different settings.
	int read = 0;
	for (int kind = 0; kind < 5; kind++) {
		const auto make = [&]() {
			Ref<PlantSpecies> sp;
			sp.instantiate();
			sp->set("patch_scale", kind == 0 ? 0.0f : 7.0f);
			sp->set("drift_scale", kind == 2 ? 20.0f : 0.0f);
			sp->set("patch_ring", kind == 3 ? 2.0f : 0.0f);
			sp->set("coupe_rotation", kind == 4 ? 8 : 0);
			sp->set("coupe_ages", Vector2i(0, 4));
			return sp;
		};
		const Ref<PlantSpecies> base = make();
		List<PropertyInfo> props;
		base->get_property_list(&props);
		for (const PropertyInfo &pi : props) {
			if (!(pi.usage & PROPERTY_USAGE_STORAGE)) {
				continue;
			}
			Array values;
			const Variant was = base->get(pi.name);
			switch (pi.type) {
				case Variant::BOOL:
					values.push_back(!bool(was));
					break;
				case Variant::INT:
					values.push_back(int(was) + 1);
					values.push_back(int(was) + 3);
					break;
				case Variant::FLOAT:
					values.push_back(double(was) * 0.5 + 0.1);
					values.push_back(double(was) + 5.0);
					break;
				case Variant::VECTOR2:
					values.push_back(Vector2(0.2, 0.6));
					values.push_back(Vector2(5, 300));
					break;
				case Variant::VECTOR2I:
					values.push_back(Vector2i(2, 6));
					break;
				case Variant::PACKED_VECTOR3_ARRAY: {
					PackedVector3Array a;
					a.push_back(Vector3(3, -4, 25));
					values.push_back(a);
				} break;
				default:
					break;
			}
			for (int k = 0; k < values.size(); k++) {
				const Ref<PlantSpecies> changed = make();
				changed->set(pi.name, values[k]);
				bool differs = false;
				for (const PlantSpecies::Site &s : sites) {
					differs = differs || changed->get_site_suitability(s) != base->get_site_suitability(s);
				}
				if (differs) {
					read++;
					CHECK_MESSAGE(changed->hash_site_rules() != base->hash_site_rules(), vformat("%s changes the suitability and not the hash (patches of kind %d).", pi.name, kind));
				}
			}
		}
		CHECK(make()->hash_site_rules() == base->hash_site_rules());
	}
	CHECK_MESSAGE(read > 60, "The test's sites tell the rules apart.");
}

} // namespace TestSwardRules
