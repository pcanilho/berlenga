/**************************************************************************/
/*  water_drop_range.h                                                    */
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

#include "core/math/math_funcs.h"

// How far away a splash's flying drops are drawn, traced and simulated. Rays reach a particle system wherever it stands,
// so one without an end is simulated and its structure rebuilt every frame from kilometres away (docs/ideas/pt-particles.md).
namespace WaterDropRange {

// The distance in metres past which p_amount drops of p_size metres across cover less than one pixel all together, on a
// picture of 2160 lines and 60 degrees.
_FORCE_INLINE_ float end(int p_amount, float p_size) {
	const float pixels_per_radian = 0.5f * 2160.0f / Math::tan(Math::deg_to_rad(30.0f));
	return p_size * Math::sqrt(float(p_amount)) * pixels_per_radian;
}

} // namespace WaterDropRange
