/**************************************************************************/
/*  multimesh_pose_schedule.h                                             */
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

#include "core/math/aabb.h"
#include "core/math/plane.h"
#include "core/math/transform_3d.h"
#include "core/templates/local_vector.h"
#include "core/templates/vector.h"

// Which figures of an animated MultiMesh are posed this frame (docs/ideas/mobile-animated-crowds.md, "Posed only when it
// shows"). A figure keeps its last pose while what it has moved since stays under a threshold in pixels in every view it
// is in; one out of sight, whose shadow can't reach the view either, is posed at most every HIDDEN_INTERVAL frames.
// Shared by the RenderingDevice and OpenGL storages; runs on the render thread.
class MultiMeshPoseSchedule {
public:
	static constexpr uint32_t HIDDEN_INTERVAL = 4; // Frames.
	static constexpr uint32_t COPY_FLAG = 0x80000000u;
	static constexpr uint32_t MAX_VIEW_LIGHTS = 8;

	// A shadow light, in world space.
	struct Light {
		bool directional = false;
		Vector3 vector; // The way a directional light shines, or where a positional one stands.
		float range = 0.0f; // Positional.
	};

	// One camera on one instance of the MultiMesh, in world space.
	struct View {
		Transform3D transform; // The instance's.
		Vector3 eye;
		bool orthogonal = false;
		float pixels = 0.0f; // A metre's height in pixels at a metre's distance (at any, orthogonal).
		// A figure outside one of these is out of sight. None: it counts as seen wherever it is.
		uint32_t plane_count = 0;
		Plane planes[6];
		uint32_t light_count = 0;
		Light lights[MAX_VIEW_LIGHTS];
	};

private:
	struct Figure {
		// Bounding sphere of every baked pose where the figure stands, in the MultiMesh's space.
		Vector3 center;
		float radius = 0.0f;
		float scale = 0.0f;
		float speed = 0.0f; // Of its fastest point, metres per second of the animation's clock.
		float moved = 0.0f; // How far its placement has gone since its last pose.
		bool pending = true; // Something else changed: posed when next in sight.
		bool written = false; // Its records hold a pose at all.
		bool copy = false; // Posed last frame into the other motion vector half.
		double time = 0.0; // Of its last pose.
	};

	LocalVector<Figure> figures;
	Vector<float> instances; // As last set, 24 floats each.
	Vector<float> frames;
	Vector<float> clips;
	int bone_count = 0;
	AABB bounds;
	LocalVector<float> clip_speeds;
	LocalVector<View> views;
	float threshold = 0.0f; // Pixels. 0: every figure, every frame.

	void _update_speed(uint32_t p_figure);
	static bool _in_sight(const View &p_view, const Vector3 &p_center, float p_radius);

public:
	void set_animation(int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds);
	// Measures how fast each clip moves the mesh, from the boxes its bones skin (in the mesh's space; one with a negative
	// size skins nothing). None: from the box of the whole animation, which overrates it.
	void measure(const LocalVector<AABB> &p_bone_aabbs);
	void set_instances(const Vector<float> &p_instances);
	void set_views(const LocalVector<View> &p_views, float p_threshold);
	void invalidate(); // The records were made again: every figure is posed next time, in sight or not.

	// Fills r_poses with the figures to pose at p_time, in order. With p_halves (motion vectors, two halves of records
	// that take turns) also those posed the frame before, with COPY_FLAG: their pose goes to this half as it is.
	// p_figures: how many are drawn; the rest are posed as soon as they are. Returns whether nothing is left to pose while the clock stands still.
	bool select(double p_time, uint64_t p_frame, bool p_halves, uint32_t p_figures, LocalVector<uint32_t> &r_poses);
	// Marks a figure posed at p_time outside select().
	void mark_posed(uint32_t p_figure, double p_time);

	float get_clip_speed(int p_clip) const { return clip_speeds[p_clip]; }
};
