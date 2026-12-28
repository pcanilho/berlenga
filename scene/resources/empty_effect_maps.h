/**************************************************************************/
/*  empty_effect_maps.h                                                   */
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

#include "core/string/string_name.h"

// Which of the world's effect maps (wetness, frost, rain, spray, snow) hold anything at all (docs/ideas/weather.md,
// "Empty maps"). A map's node keeps it published on a dry summer day too, and every material that reads it, on every
// pixel and at every path traced hit, then fetches zeros and works out snow drifts of no depth. So each map has a bool
// global beside it, "something lies on it", and the shared shader lines ask that first. The picture is the same: a map
// that holds nothing answers what the skipped lines return.
class EmptyEffectMaps {
public:
	// The map read behind p_lies_global (a bool global of BaseMaterial3D's) is published (or gone), and holds something
	// anywhere or not. Main thread, when the map's texture is written: before anything that turned up is drawn.
	static void publish(const StringName &p_lies_global, bool p_published, bool p_lies);
};
