/**************************************************************************/
/*  rock_moss.h                                                           */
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

#include "core/math/transform_3d.h"
#include "core/templates/local_vector.h"
#include "core/variant/variant.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"

// Moss mats and cushions as real geometry on near stones (docs/ideas/rocks.md, "Moss cushions as real geometry"):
// a shell lifted off the stone's close-up shape where the rock shader puts its moss, thinning to nothing at a ragged
// margin sunk into the rock.
namespace RockMoss {

// One stone shape's surface, read once on the main thread (the mesh's arrays live in the RenderingServer).
struct Source {
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uv;
	PackedVector2Array uv2;
	PackedColorArray color;
	PackedInt32Array indices;
};

// The rock shader's moss terms for one stone (its instance data and the field's moss settings).
struct Params {
	Transform3D xform; // the stone's instance transform (uniform scale)
	Color custom; // its INSTANCE_CUSTOM: ground y, film, scale, packed random and slope
	float moss_cover = 0.4f;
	Vector3 pole_direction = Vector3(0, 0, -1);
	float aspect_strength = 1.0f;
	float contact_height = 0.08f;
};

struct Job {
	Source source; // a copy: the job owns it while it runs
	Params params;
	Array arrays; // the shell, in the stone's own space; empty if no moss
	Array shoot_arrays; // its shoots (blade tufts), a second surface; empty if none
	int shoots = 0; // blades
	int triangles = 0;
};

void build(void *p_job);
Ref<Material> get_material();
Ref<Material> get_shoot_material();
void finish();

} // namespace RockMoss
