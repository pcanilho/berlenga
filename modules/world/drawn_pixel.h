/**************************************************************************/
/*  drawn_pixel.h                                                         */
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

#include "scene/3d/camera_3d.h"
#include "scene/main/viewport.h"
#include "scene/main/window.h"

// The angle (rad) one pixel of the 3D render spans in the middle of the camera's view: not of the window, which an upscaler
// fills from fewer pixels. A particle drawn wider than it is, to be sure of a pixel, needs these. An orthogonal camera's is
// taken at p_distance.
inline float drawn_pixel_angle(const Viewport *p_viewport, const Camera3D *p_camera, float p_distance) {
	const float height = MAX(p_viewport->get_visible_rect().size.y * p_viewport->get_stretch_transform().get_scale().y * p_viewport->get_scaling_3d_scale(), 1.0f);
	if (p_camera->get_projection() == Camera3D::PROJECTION_ORTHOGONAL) {
		return p_camera->get_size() / height / MAX(p_distance, 1.0f);
	}
	return 2.0f / (float(p_camera->get_camera_projection().columns[1][1]) * height);
}
