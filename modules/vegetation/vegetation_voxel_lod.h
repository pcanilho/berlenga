/**************************************************************************/
/*  vegetation_voxel_lod.h                                                */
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

#include "scene/resources/mesh.h"

// A far level of detail for dense foliage as voxel bricks turned into a shell mesh
// (docs/ideas/vegetation.md, "Far hedges as voxel bricks"): the source's triangles are sampled into
// voxels of p_voxel metres (coverage, mean albedo, mean normal and its spread), and the exposed
// faces of the covered voxels become quads carrying that albedo and a normal drawn from the voxel's
// distribution. Real geometry, so shadows and the path tracer see the same shape.
namespace VegetationVoxelLod {
Ref<ArrayMesh> make_shell(const Ref<Mesh> &p_mesh, float p_voxel, uint32_t p_seed = 1);
// Several levels of one source (p_voxels[i] with p_seeds[i]; a voxel of 0 gives a null level): its surfaces are read
// once for all of them.
TypedArray<ArrayMesh> make_shells(const Ref<Mesh> &p_mesh, const Vector<float> &p_voxels, const Vector<uint32_t> &p_seeds);
}
