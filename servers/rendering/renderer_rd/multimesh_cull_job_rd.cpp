/**************************************************************************/
/*  multimesh_cull_job_rd.cpp                                             */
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

#include "multimesh_cull_job_rd.h"

#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"

// A cull job's boxes, in the mesh's units. Culling: every pose, a mesh that declares its motion by its own boxes
// (mesh_set_motion_bounds()), any other by its box grown by a third of its longest side, as wind and other vertex
// motion move a plant past its rest box and a cut that is too tight shows as a plant or shadow popping at the view's
// edge; a material's vertex_motion_bound is the most it moves a vertex, so never less than it. Level of detail: the
// mesh without its motion.
void multimesh_cull_job_boxes(MultiMeshCullJobRD &r_job, RID p_mesh, const AABB *p_parts, float p_motion_bound, float p_room, float p_motion_margin, bool p_camera_free) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RendererRD::MeshStorage::MotionBounds *declared = p_parts ? nullptr : mesh_storage->mesh_get_motion_bounds(p_mesh);
	AABB aabb = p_parts ? *p_parts : mesh_storage->mesh_get_aabb(p_mesh, RID());
	AABB lod_box = p_parts ? aabb : mesh_storage->mesh_get_lod_aabb(p_mesh);
	const float margin = declared ? p_room : MAX(0.33f * float(aabb.get_longest_axis_size()), p_motion_bound);
	aabb.grow_by(p_motion_margin); // A baked pose's reach, in the record's space: scaled with it.
	lod_box.grow_by(p_motion_margin); // Where the pose is, not a worst case.
	const AABB near_box = declared ? declared->near_aabb.grow(p_motion_margin) : AABB();
	for (int i = 0; i < 3; i++) {
		r_job.aabb_position[i] = aabb.position[i];
		r_job.aabb_size[i] = aabb.size[i];
		r_job.lod_position[i] = lod_box.position[i];
		r_job.lod_size[i] = lod_box.size[i];
		r_job.near_position[i] = near_box.position[i];
		r_job.near_size[i] = near_box.size[i];
	}
	r_job.aabb_position[3] = margin;
	r_job.aabb_size[3] = declared ? declared->lift.x : 0.0f;
	r_job.near_size[3] = declared ? declared->lift.y : 0.0f;
	// A view that keeps its records whatever the camera does (a lamp's kept shadow layer) can't go by a distance to it.
	r_job.near_position[3] = declared && !p_camera_free ? declared->near_distance : 0.0f;
}

uint32_t MultiMeshBandLevels::pick(uint32_t p_bands) {
	uint32_t levels = 0;
	uint32_t bands = 1;
	for (uint32_t l = first + 1; l <= last; l++) {
		if (usable[l]) {
			levels |= 1u << l;
			bands++;
		}
	}
	while (bands > p_bands) {
		uint32_t least = 0;
		uint32_t least_before = 0;
		double least_cost = 0.0;
		uint32_t before = first;
		for (uint32_t l = first + 1; l <= last; l++) {
			if (!(levels & (1u << l))) {
				continue;
			}
			const double cost = (double(triangles[before]) - double(triangles[l])) * ground[l];
			if (least == 0 || cost < least_cost) {
				least = l;
				least_before = before;
				least_cost = cost;
			}
			before = l;
		}
		levels &= ~(1u << least);
		ground[least_before] += ground[least];
		bands--;
	}
	return levels;
}
