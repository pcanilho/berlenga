/**************************************************************************/
/*  shelter_place.h                                                       */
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

#include "core/math/vector3.h"

// Where rain and snow put the height field their particles stop on (the scene drawn from above). It follows the camera in
// steps, as a sun's shadow cascade does, larger by a step than what it covers: between two steps the renderer keeps what
// stands still in it (rendering/particles/cache_heightfield_colliders), which it cannot of a field that moves every frame.
// Snapped to the world, not to the way walked, so the field is the same wherever the camera came from.
namespace ShelterPlace {

constexpr real_t STEP = 4.0;

_FORCE_INLINE_ Vector3 snapped(const Vector3 &p_center) {
	return p_center.snapped(Vector3(STEP, STEP, STEP));
}

// Up to half a step off to either side.
_FORCE_INLINE_ Vector3 size_for(const Vector3 &p_covered) {
	return p_covered + Vector3(STEP, STEP, STEP);
}

} // namespace ShelterPlace
