/**************************************************************************/
/*  rendering_compile_counters.h                                          */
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

// Pipeline and shader compiles the renderer has queued and finished, over the whole run, for progress shown while a
// scene warms up (RenderingServer.get_rendering_info: RENDERING_INFO_PIPELINE_COMPILES_IN_FLIGHT and _FINISHED).
// Raster pipelines count in PipelineHashMapRD, path tracing pipeline variants in SceneShaderRaytracing.

#pragma once

#include "core/templates/safe_refcount.h"

inline SafeNumeric<uint64_t> rendering_compiles_finished;
// Set while the boot splash is up: the Compatibility renderer then compiles material shaders without stalling frames
// (in the background where the driver can, or a few per frame) and skips draws until they are ready.
inline SafeFlag rendering_defer_compiles;
// Path tracing variants being built or queued for a precompile; raster pipelines count in
// pipeline_hash_map_rd_compilations_in_flight.
inline SafeNumeric<uint32_t> rendering_rt_compiles_in_flight;
// Shader replacements being prepared (ShaderReplacement): the picture still shows the shaders they will replace.
inline SafeNumeric<uint32_t> rendering_shader_replacements_pending;
