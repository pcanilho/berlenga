/**************************************************************************/
/*  test_ground_can_be_bare.h                                             */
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

#include "../world_contracts.h"

#include "tests/test_macros.h"

namespace TestGroundCanBeBare {

class ClimateOnly : public WorldWeatherProvider {
public:
	WeatherSeason::Climate climate;

	float contract_air_temperature_at(const Vector3 &p_position) const override { return 15.0f; }
	float contract_air_humidity_at(const Vector3 &p_position) const override { return 0.5f; }
	Vector3 contract_wind_at(const Vector3 &p_position, float p_height_above_ground) const override { return Vector3(); }
	float contract_precipitation_at(const Vector3 &p_position) const override { return 0.0f; }
	float contract_rain_share_at(const Vector3 &p_position) const override { return 1.0f; }
	float contract_surface_wetness_at(const Vector3 &p_position) const override { return 0.0f; }
	float contract_puddle_at(const Vector3 &p_position) const override { return 0.0f; }
	float contract_contact_wetness_at(const Vector3 &p_position) const override { return 0.0f; }
	void contract_add_contact_wetness(const Vector3 &p_position, float p_radius, float p_amount) override {}
	float contract_sun_visibility_at(const Vector3 &p_position) const override { return 1.0f; }
	float contract_canopy_closure_at(const Vector3 &p_position) const override { return 0.0f; }
	bool contract_season_climate(WeatherSeason::Climate &r_climate) const override {
		r_climate = climate;
		return true;
	}
};

class RainMap : public WorldClimateProvider {
public:
	float least = -1.0f;
	float contract_precipitation_factor_at(const Vector3 &p_position) const override { return 1.0f; }
	float contract_precipitation_least() const override { return least; }
};

class FrostMap : public WorldFrostSortedProvider {
public:
	bool shown = false;
	Vector2 contract_frost_sorted_at(const Vector3 &p_position) const override { return Vector2(); }
	bool contract_frost_map_shown() const override { return shown; }
};

TEST_CASE("[WorldContracts] Ground can be bare only where the climate or the frost allows it") {
	CHECK_FALSE(WorldContracts::ground_can_be_bare(5000.0f)); // No climate at all.

	ClimateOnly weather;
	RainMap rain;
	FrostMap frost;
	WorldContracts::register_weather(&weather);
	WorldContracts::register_climate(&rain);
	WorldContracts::register_frost_sorted(&frost);

	// 900 mm and 22 C in July: green in the lowland, bare by the cold high up.
	CHECK_FALSE(WorldContracts::ground_can_be_bare(100.0f));
	CHECK(WorldContracts::ground_can_be_bare(2500.0f));
	// Never "no" at a height where the share itself is not 0.
	for (int y = 0; y < 4000; y += 10) {
		if (!WorldContracts::ground_can_be_bare(y)) {
			CHECK(WorldContracts::climate_bare_share_at(Vector3(0, y, 0)) == 0.0f);
		}
	}

	rain.least = 650.0f; // A rain shadow somewhere on the map.
	CHECK(WorldContracts::ground_can_be_bare(100.0f));
	rain.least = 800.0f;
	CHECK_FALSE(WorldContracts::ground_can_be_bare(100.0f));

	frost.shown = true;
	CHECK(WorldContracts::ground_can_be_bare(100.0f));
	frost.shown = false;

	weather.climate.precipitation = 300.0f;
	CHECK(WorldContracts::ground_can_be_bare(100.0f));

	WorldContracts::unregister_frost_sorted(&frost);
	WorldContracts::unregister_climate(&rain);
	WorldContracts::unregister_weather(&weather);
}

} // namespace TestGroundCanBeBare
