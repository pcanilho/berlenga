/**************************************************************************/
/*  image_compress_bc7f.h                                                 */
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

// BC7 quick enough for run time: bc7f, the analytical encoder of Basis Universal 2.5 (Geldreich, January 2026), 10 to 60
// times faster than cvtt at about its quality (docs/ideas/texture-memory.md, decision 8). L8 to RGBA8 images, with or
// without mipmaps, edges of any size. Rows of blocks on the worker threads; callable from any thread. The importer keeps
// cvtt, through Image::compress().
Error image_compress_bc7f(Image *p_image);
