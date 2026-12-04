/**************************************************************************/
/*  atmosphere.h                                                          */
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

#include "core/io/image.h"
#include "core/math/vector3.h"

// The atmosphere of Hillaire, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique"
// (EGSR 2020), on Bruneton and Neyret's Earth (2008): Rayleigh and Mie scattering with exponential
// profiles, an ozone layer that absorbs (the blue of twilight), multiple scattering of any order folded
// into a small table (the paper's Psi_ms), and the transmittance table indexed as in Bruneton 2017.
// The tables are baked here on the CPU (they change only with the atmosphere's parameters); the sky
// shader marches the view ray against them for any sun angle, so day, golden hour, twilight with the
// Earth's shadow and night all come from the same air. The same transmittance gives the colour and
// strength of the sun and moon light at the ground (SkyClock).
namespace WeatherAtmosphere {

struct Params {
	double bottom_radius = 6360e3; // m
	double top_radius = 6460e3;
	Vector3 rayleigh_scattering = Vector3(5.802e-6, 13.558e-6, 33.1e-6); // 1/m at sea level
	double rayleigh_scale_height = 8000.0;
	double mie_scattering = 3.996e-6;
	double mie_extinction = 4.440e-6;
	double mie_scale_height = 1200.0;
	double mie_g = 0.8;
	Vector3 ozone_absorption = Vector3(0.650e-6, 1.881e-6, 0.085e-6);
	double ozone_center = 25000.0; // m: a tent from 10 to 40 km
	double ozone_half_width = 15000.0;
	Vector3 ground_albedo = Vector3(0.3, 0.3, 0.3);
	// The weather's aerosol haze (WeatherMap3D aerosol_haze) on top of the clean air's Mie: 0 for the clean
	// atmosphere. Only the multiple scattering and sky irradiance tables take it (the sky shader adds its single
	// scattering and the sun's extinction through it itself, atmo_aerosol).
	double aerosol_scattering = 0.0; // 1/m at the ground
	double aerosol_extinction = 0.0;
	double aerosol_scale_height = 1200.0;
	double aerosol_g = 0.6;
};

constexpr int TRANSMITTANCE_W = 256;
constexpr int TRANSMITTANCE_H = 64;
constexpr int MULTISCATTER_N = 32;
constexpr int SKY_IRRADIANCE_N = 64;

// Transmittance from radius r (m, from the planet's centre) along a ray at cosine mu from the zenith
// to the top of the atmosphere; 0 where the ray meets the ground.
Vector3 transmittance(const Params &p_params, double p_r, double p_mu);
Ref<Image> bake_transmittance(const Params &p_params);
Ref<Image> bake_multiscatter(const Params &p_params);
// The sky's irradiance on level ground (Bruneton and Neyret 2008's irradiance table, at the ground only), per unit sun
// illuminance, by the sun's cosine: single scattering with its phases plus the multiscatter table's every higher order
// (p_multiscatter, from bake_multiscatter), gathered over the hemisphere by the cosine. SKY_IRRADIANCE_N x 1.
Ref<Image> bake_sky_irradiance(const Params &p_params, const Ref<Image> &p_multiscatter);

// The GLSL that reads the tables (uniforms and functions, for a sky shader's global scope).
extern const char *GLSL;

} // namespace WeatherAtmosphere
