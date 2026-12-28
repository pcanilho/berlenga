/**************************************************************************/
/*  settled_reads_test.h                                                  */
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

class RenderingDevice;

// BERLENGA_SETTLED_READS_SELFTEST=1 (cloud/lavapipe check, no scene needed): a buffer that rests is read by device address
// in a draw list, then in a compute list, and written later in the same frame. The list must read what the buffer held
// before (docs/ideas/settled-buffers.md). Prints a SETTLED_READS_SELFTEST line.
void settled_reads_self_test(RenderingDevice *p_rd);
