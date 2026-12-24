/**************************************************************************/
/*  camera_cutout_reach.h                                                 */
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

#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_data_rd.h"

// The camera cut-out (BaseMaterial3D camera_cutout, global camera_cutout): the span it can open, as the shader's
// camera_cutout_weight() draws it, a half-line from the target toward the camera. A draw whose bounds stay clear of it
// compiles the discard out (CAMERA_CUTOUT_REACH false) and keeps its early depth test.
class CameraCutoutReach {
	Vector3 target;
	Vector3 axis;
	float radius = 0.0;
	float floor = 0.0;

public:
	bool on = false; // a cut-out is open somewhere

	void setup(const RenderSceneDataRD *p_scene_data) {
		static const StringName cutout_name = "camera_cutout";
		static const StringName cutout_floor_name = "camera_cutout_floor";
		on = false;
		RendererRD::MaterialStorage *ms = RendererRD::MaterialStorage::get_singleton();
		const Variant cv = ms->global_shader_parameter_get_internal(cutout_name);
		if (cv.get_type() != Variant::VECTOR4) {
			return;
		}
		const Vector4 c = cv;
		if (!(c.w > 0.0)) {
			return;
		}
		target = Vector3(c.x, c.y, c.z);
		radius = c.w;
		const Transform3D &ct = p_scene_data->cam_transform;
		axis = p_scene_data->cam_orthogonal ? -ct.basis.get_column(Vector3::AXIS_Z) : target - ct.origin;
		if (axis.length_squared() > 1e-8) {
			axis.normalize();
			on = true;
			const Variant fv = ms->global_shader_parameter_get_internal(cutout_floor_name);
			floor = fv.get_type() == Variant::FLOAT ? float(fv) : 0.0f;
		}
	}

	// The box's bounding sphere (with 0.5 m for vertex motion) against the cut: within the radius of the axis, on the
	// camera's side of the target's 0.5 m, above the floor.
	bool reaches(const AABB &p_aabb) const {
		if (!on) {
			return false;
		}
		const Vector3 q = p_aabb.get_center() - target;
		const float s = p_aabb.size.length() * 0.5f + 0.5f;
		const float rel = q.dot(axis);
		const float d = (q - axis * rel).length();
		return d < radius + s && rel - s < -0.5f && p_aabb.get_end().y + 0.5f > floor;
	}
};
