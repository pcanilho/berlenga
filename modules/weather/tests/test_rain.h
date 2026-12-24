/**************************************************************************/
/*  test_rain.h                                                           */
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

// The rain's relations (docs/ideas/rain.md) against their published values.

#include "../rain_fall_3d.h"
#include "../weather_contact_wetness.h"
#include "../weather_map_3d.h"
#include "../weather_runoff_3d.h"

#include "tests/test_macros.h"

namespace TestRain {

TEST_CASE("[Weather][Rain] Marshall-Palmer drops carry the rain rate they were drawn for") {
	// R = 6 pi 1e-4 * integral of D^3 v(D) N(D) dD (mm/h, D in mm): the size law and the fall speed must agree
	// within the 20% their fits allow.
	for (float rate : { 1.0f, 10.0f, 50.0f }) {
		const float l = RainFall3D::drop_size_slope(rate);
		double s = 0.0;
		for (float d = 0.0005f; d < 8.0f; d += 0.001f) {
			s += double(d) * d * d * RainFall3D::terminal_velocity(d) * 8000.0 * Math::exp(-double(l) * d) * 0.001;
		}
		const double r = 6.0 * Math::PI * 1e-4 * s;
		CHECK(r > rate * 0.9);
		CHECK(r < rate * 1.3);
	}
}

TEST_CASE("[Weather][Rain] Drop speed, impacts and extinction") {
	CHECK(RainFall3D::terminal_velocity(2.0f) == doctest::Approx(6.49f).epsilon(0.02)); // Gunn and Kinzer 1949: 6.49
	CHECK(RainFall3D::terminal_velocity(5.0f) == doctest::Approx(9.09f).epsilon(0.02)); // 9.09
	const float flux = RainFall3D::impact_flux(10.0f, 0.5f, 8.0f);
	CHECK(flux > 2000.0f);
	CHECK(flux < 4500.0f);
	CHECK(RainFall3D::impact_flux(1.0f, 0.5f, 8.0f) < flux);
	// Atlas 1953: about 1.5 per km at 10 mm/h.
	CHECK(RainFall3D::rain_extinction(10.0f) * 1000.0f == doctest::Approx(1.55f).epsilon(0.05));
	CHECK(RainFall3D::rain_extinction(0.0f) == 0.0f);
	// Splash spray: 5% of the rain in 50 um drops held by their settling speed; thicker and deeper in a wind.
	CHECK(RainFall3D::splash_spray_extinction(10.0f, 0.0f) == doctest::Approx(0.0138f).epsilon(0.05));
	CHECK(RainFall3D::splash_spray_extinction(10.0f, 10.0f) == doctest::Approx(2.0f * RainFall3D::splash_spray_extinction(10.0f, 0.0f)).epsilon(0.01));
	CHECK(RainFall3D::splash_spray_extinction(0.0f, 10.0f) == 0.0f);
	CHECK(RainFall3D::splash_spray_height(0.0f) == doctest::Approx(0.3f));
	CHECK(RainFall3D::splash_spray_height(15.0f) == doctest::Approx(1.05f));
	// Below the fit's floor the drops thin with the rate: a storm's far tail brings next to none.
	CHECK(RainFall3D::drop_number_density(1e-6f, 0.5f) < 1e-3f * RainFall3D::drop_number_density(0.01f, 0.5f));
	CHECK(RainFall3D::drop_number_density(0.005f, 0.5f) == doctest::Approx(0.5f * RainFall3D::drop_number_density(0.01f, 0.5f)).epsilon(0.01));
	// A 2 mm drop at terminal speed splashes a crown on a dry surface (K over 2,100); a 0.5 mm drizzle drop does not.
	CHECK(RainFall3D::splash_parameter(2.0f, RainFall3D::terminal_velocity(2.0f)) > 2100.0f);
	CHECK(RainFall3D::splash_parameter(0.5f, RainFall3D::terminal_velocity(0.5f)) < 2100.0f);
}

TEST_CASE("[Weather][Rain] Rain and snow split by temperature") {
	CHECK(WeatherMap3D::rain_fraction(10.0f, 0.7f) > 0.99f);
	CHECK(WeatherMap3D::rain_fraction(-5.0f, 0.7f) < 0.01f);
	const float a = WeatherMap3D::rain_fraction(1.0f, 0.7f);
	CHECK(a > 0.05f);
	CHECK(a < 0.95f);
	// Drier air keeps snow to warmer temperatures (Jennings et al. 2018).
	CHECK(WeatherMap3D::rain_fraction(1.0f, 0.5f) < a);
}

TEST_CASE("[Weather][Rain] Rutter canopy drainage") {
	CHECK(WeatherMap3D::canopy_drainage(0.0f, 1.0f) == 0.0f);
	// mm/h: Ds = 0.0014 mm/min at capacity, rising by e^3.7 per mm held over it.
	CHECK(WeatherMap3D::canopy_drainage(1.0f, 1.0f) == doctest::Approx(0.0014f * 60.0f).epsilon(0.01));
	CHECK(WeatherMap3D::canopy_drainage(2.0f, 1.0f) == doctest::Approx(0.0014f * 60.0f * Math::exp(3.7f)).epsilon(0.01));
}

TEST_CASE("[Weather][Rain] SCS curve number and flow speeds") {
	// NRCS NEH 630 ch. 10: CN 75, 50 mm of rain gives 9.3 mm of runoff; none below the initial abstraction.
	CHECK(WeatherRunoff3D::scs_runoff(50.0f, 75.0f) == doctest::Approx(9.29f).epsilon(0.02));
	CHECK(WeatherRunoff3D::scs_runoff(10.0f, 75.0f) == 0.0f);
	CHECK(WeatherRunoff3D::scs_runoff(50.0f, 100.0f) == doctest::Approx(50.0f));
	// TR-55 unpaved shallow flow: 16.13 sqrt(s) ft/s.
	CHECK(WeatherRunoff3D::shallow_flow_velocity(0.04f) == doctest::Approx(16.1345f * 0.3048f * 0.2f).epsilon(0.01));
	CHECK(WeatherRunoff3D::channel_velocity(10.0f) > WeatherRunoff3D::channel_velocity(1.0f));
}

TEST_CASE("[Weather][Rain] A shore's grid wets the texels its bilinear cells cover, and no others") {
	// A thin slanted band over a grid that is finer, then coarser than the square's texels, partly outside the square.
	for (const int n : { 200, 37 }) {
		const Rect2 rect(-31.3f, -22.7f, 71.0f, 58.0f);
		LocalVector<float> cells;
		cells.resize(n * n);
		for (int z = 0; z < n; z++) {
			for (int x = 0; x < n; x++) {
				const float off = Math::abs(x - (0.25f * n + 0.4f * z));
				cells[z * n + x] = z % 11 == 5 ? 0.0f : MAX(0.8f - 0.3f * off, 0.0f);
			}
		}
		WeatherContactWetness wet;
		wet.configure(128, 64.0f);
		wet.follow(Vector3());
		wet.add_grid(cells.ptr(), n, n, rect);
		const Rect2 square = wet.rect();
		int wrong = 0;
		int wetted = 0;
		for (int z = 0; z < 128; z++) {
			for (int x = 0; x < 128; x++) {
				const Vector2 p = square.position + Vector2(x + 0.5f, z + 0.5f) * 0.5f;
				const Vector2 g = (p - rect.position) / rect.size * n - Vector2(0.5f, 0.5f);
				float v = 0.0f;
				if (g.x >= -0.5f && g.y >= -0.5f && g.x <= n - 0.5f && g.y <= n - 0.5f) {
					const int ix = int(Math::floor(g.x));
					const int iz = int(Math::floor(g.y));
					auto at = [&](int p_x, int p_z) { return cells[CLAMP(p_z, 0, n - 1) * n + CLAMP(p_x, 0, n - 1)]; };
					v = Math::lerp(Math::lerp(at(ix, iz), at(ix + 1, iz), float(g.x - ix)), Math::lerp(at(ix, iz + 1), at(ix + 1, iz + 1), float(g.x - ix)), float(g.y - iz));
				}
				wrong += Math::abs(wet.sample(Vector3(p.x, 0.0f, p.y)) - v) > 1e-3f;
				wetted += v > 0.0f;
			}
		}
		CHECK(wetted > 100);
		CHECK(wrong == 0);
	}
}

} // namespace TestRain
