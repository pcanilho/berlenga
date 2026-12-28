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

	// A shadow light, in world space.
	struct Light {
		bool directional = false;
		Vector3 vector; // The way a directional light shines, or where a positional one stands.
		float range = 0.0f; // Positional.
		float size = 0.0f; // What softens its shadows: the tangent of half its angle, or a positional one's radius.
	};

	// One camera on one instance of the MultiMesh, in world space.
	struct View {
		Transform3D transform; // The instance's.
		float scale = 1.0f; // Its largest: set_views() fills it in.
		Vector3 eye;
		Vector3 forward = Vector3(0, 0, -1);
		bool orthogonal = false;
		float pixels = 0.0f; // A metre's height in pixels a metre in front of the eye (anywhere, orthogonal).
		float corner = 0.0f; // Tangent of the angle between the view's middle and its farthest corner.
		LocalVector<Plane> planes; // Of the frustum, facing out.
		float cards_from = 1e30f; // Figures whose place is farther than this from the eye are cards here, with no bones.
		bool sees_around = false; // Path traced: rays leave the frustum, and a figure outside it still shows.
		LocalVector<Light> lights;
	};

private:
	struct Figure {
		// Bounding sphere of every baked pose where the figure stands, in the MultiMesh's space.
		Vector3 center;
		Vector3 posed_center; // As its records have it.
		float radius = 0.0f;
		float scale = 0.0f;
		float speed = 0.0f; // Of its fastest point, metres per second of the animation's clock.
		float moved = 0.0f; // How far its placement has gone since its last pose.
		float step = 0.0f; // How far it goes from its previous placement to its own.
		float fraction = 1.0f; // How far along that it was when posed.
		bool pending = true; // Something else changed: posed when next in sight.
		bool written = false; // Its records hold a pose at all.
		bool copy = false; // Posed last frame into the other motion vector half.
		double time = 0.0; // Of its last pose.
	};

	LocalVector<Figure> figures;
	Vector<float> instances; // As last set, 24 floats each.
	Vector<float> previous; // The placements they come from, 12 floats each. Empty: none.
	float fraction = 1.0f; // How far along the way from those they are drawn.
	Vector<float> frames;
	Vector<float> clips;
	int bone_count = 0;
	AABB bounds;
	LocalVector<float> clip_speeds;
	LocalVector<View> views;
	float largest_scale = 1.0f;
	float threshold = 0.0f; // Pixels. 0: every figure, every frame.

	void _update_speed(uint32_t p_figure);
	static float _pixels_between(const View &p_view, const Vector3 &p_from, float p_from_radius, const Vector3 &p_to, float p_to_radius);
	static float _shadow_pixels(const View &p_view, const Light &p_light, const Vector3 &p_center, float p_radius);
	static float _pixels_per_metre(const View &p_view, const Vector3 &p_center, float p_radius, float p_enough);

public:
	void set_animation(int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds);
	// Measures how fast each clip moves the mesh, from the boxes its bones skin (in the mesh's space; one with a negative
	// size skins nothing). None: from the box of the whole animation, which overrates it.
	void measure(const LocalVector<AABB> &p_bone_aabbs);
	void set_instances(const Vector<float> &p_instances, const Vector<float> &p_previous = Vector<float>());
	void set_fraction(float p_fraction) { fraction = p_fraction; }
	void set_views(const LocalVector<View> &p_views, float p_threshold);
	void invalidate(); // The records were made again: every figure is posed next time, in sight or not.

	// Fills r_poses with the figures to pose at p_time, in order. With p_halves (motion vectors, two halves of records
	// that take turns) also those posed the frame before, with COPY_FLAG: their pose goes to this half as it is.
	// p_figures: how many are drawn; the rest are posed as soon as they are. Returns whether nothing is left to pose while the clock stands still.
	bool select(double p_time, uint64_t p_frame, bool p_halves, uint32_t p_figures, LocalVector<uint32_t> &r_poses);
	// Marks a figure posed at p_time outside select().
	void mark_posed(uint32_t p_figure, double p_time);

	// Where a figure is drawn on its way from its previous placement to its own (rows of 3x4 matrices), as
	// multimesh_animation.glsl has it: its origin goes straight, each axis turns and stretches. One without a size at
	// either end jumps: it was hidden, or is now, or has no previous placement.
	static bool blends(const float *p_previous, const float *p_placement);
	static void blend_placement(const float *p_previous, const float *p_placement, float p_fraction, float *r_rows);
	// A box around p_bounds all the way.
	static AABB blend_bounds(const float *p_previous, const float *p_placement, const AABB &p_bounds);

	// The pose of its impostor's cards a figure shows, from its playback (as set_instances() takes it), the clips and, per
	// clip, the first pose the cards hold and how many. As multimesh_animation.glsl picks it.
	static int card_pose(const float *p_playback, double p_time, const Vector<float> &p_clips, const Vector<int> &p_clip_poses);

	float get_largest_scale() const { return largest_scale; } // Of its figures.
	float get_clip_speed(int p_clip) const { return clip_speeds[p_clip]; }
};
