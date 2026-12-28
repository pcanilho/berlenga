/**************************************************************************/
/*  water_foam_table.h                                                    */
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

#include "scene/resources/texture.h"

// White water's pattern (wf_structure() in water_foam_shared.h) worked out once on the GPU for the Mobile renderer: 1024 x 1024
// texels of 15 mm in the pattern's space, ten amounts of foam in three RGBA layers, with mip levels (17 MB). Shared by every
// water shader and freed with the last of them.
Ref<TextureLayered> water_foam_table();
