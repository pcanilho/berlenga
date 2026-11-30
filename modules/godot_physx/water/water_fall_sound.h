/**************************************************************************/
/*  water_fall_sound.h                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                      https://berlenga.canilho.net                      */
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

#include "scene/resources/audio_stream_wav.h"

// The roar of a waterfall's plunge, synthesised from the bubbles it entrains (docs/ideas/water.md,
// "Waterfall stage 3b: sound"). Each bubble rings at Minnaert's frequency, f r = 3.26 m/s, damped and
// rising as it reaches the surface (van den Doel 2005, "Physically based models for liquid sounds"), with
// radii by Deane and Stokes' (2002) breaking-wave plume spectrum. A seamless loop.
namespace WaterFallSound {
// p_impact_speed: m/s where the jet meets the pool; p_flow: m^3/s; p_seconds: the loop's length.
Ref<AudioStreamWAV> make(float p_impact_speed, float p_flow, uint32_t p_seed, float p_seconds = 6.0f, int p_mix_rate = 44100);
// The sound power (W) of a plunge: a fixed share (3e-7) of the falling water's kinetic power, rho Q v^2 / 2,
// which puts a 6 m fall of 1 m^3/s near 75 dB at 10 m (Galbrun and Ali's water-feature measurements).
float sound_power(float p_impact_speed, float p_flow);
} // namespace WaterFallSound
