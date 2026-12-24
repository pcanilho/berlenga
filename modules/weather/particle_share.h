/**************************************************************************/
/*  particle_share.h                                                      */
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

#include "core/typedefs.h"

// Rain and snow number their particles in the order they show (slot i while (i + 0.5) / amount is within the share
// falling), so only the first ones need simulating, drawing and tracing: GPUParticles3D.active_amount.
namespace ParticleShare {

// The active amount that covers p_share of p_amount, from the one in use. In 64 steps, down only by two or more: each
// change makes the renderer set the draw up again and the path tracer size its structure anew. Never 0: one hidden
// particle keeps the shaders and buffers ready for the first drop.
_FORCE_INLINE_ int active_amount(int p_amount, float p_share, int p_current) {
	const int step = MAX(p_amount / 64, 1);
	const int wanted = p_share > 0.0f ? CLAMP(int(p_share * p_amount) / step * step + step, 1, MAX(p_amount, 1)) : 1;
	const bool keep = p_share > 0.0f && p_current > wanted && p_current - wanted < 2 * step && p_current <= p_amount;
	return keep ? p_current : wanted;
}

} // namespace ParticleShare
