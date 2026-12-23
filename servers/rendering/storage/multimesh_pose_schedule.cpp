/**************************************************************************/
/*  multimesh_pose_schedule.cpp                                           */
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

#include "multimesh_pose_schedule.h"

#include <cstring>

static Transform3D _rows_to_transform(const float *p_rows) {
	Transform3D t;
	t.basis.rows[0] = Vector3(p_rows[0], p_rows[1], p_rows[2]);
	t.basis.rows[1] = Vector3(p_rows[4], p_rows[5], p_rows[6]);
	t.basis.rows[2] = Vector3(p_rows[8], p_rows[9], p_rows[10]);
	t.origin = Vector3(p_rows[3], p_rows[7], p_rows[11]);
	return t;
}

// The longest axis: no more than sqrt(3) under the true stretch of a sheared basis, exact for a scaled rotation.
static float _largest_scale(const Basis &p_basis) {
	return Math::sqrt(MAX(MAX(p_basis.get_column(0).length_squared(), p_basis.get_column(1).length_squared()), p_basis.get_column(2).length_squared()));
}

void MultiMeshPoseSchedule::set_animation(int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds) {
	bone_count = p_bone_count;
	frames = p_frames;
	clips = p_clips;
	bounds = p_bounds;
	measure(LocalVector<AABB>());
	const Vector<float> placed = instances;
	figures.clear();
	set_instances(placed);
}

void MultiMeshPoseSchedule::measure(const LocalVector<AABB> &p_bone_aabbs) {
	const uint32_t clip_count = clips.size() / 4;
	clip_speeds.resize(clip_count);
	for (uint32_t c = 0; c < clip_count; c++) {
		const int first = int(clips[c * 4 + 0]);
		const int count = int(clips[c * 4 + 1]);
		const float fps = clips[c * 4 + 2];
		const bool loops = clips[c * 4 + 3] > 0.5f;
		float farthest_squared = 0.0f;
		for (int f = 0; f < (loops ? count : count - 1); f++) {
			for (int b = 0; b < bone_count; b++) {
				AABB box = bounds;
				if (!p_bone_aabbs.is_empty()) {
					if (uint32_t(b) >= p_bone_aabbs.size() || p_bone_aabbs[b].size.x < 0.0f) {
						continue;
					}
					box = p_bone_aabbs[b];
				}
				const Transform3D from = _rows_to_transform(frames.ptr() + ((first + f) * bone_count + b) * 12);
				const Transform3D to = _rows_to_transform(frames.ptr() + ((first + (f + 1) % count) * bone_count + b) * 12);
				for (int e = 0; e < 8; e++) {
					const Vector3 corner = box.get_endpoint(e);
					farthest_squared = MAX(farthest_squared, float(from.xform(corner).distance_squared_to(to.xform(corner))));
				}
			}
		}
		clip_speeds[c] = Math::sqrt(farthest_squared) * fps;
	}
	for (uint32_t i = 0; i < figures.size(); i++) {
		_update_speed(i);
	}
}

void MultiMeshPoseSchedule::_update_speed(uint32_t p_figure) {
	if (clip_speeds.is_empty()) {
		return;
	}
	const float *playback = instances.ptr() + p_figure * 24 + 20;
	const uint32_t packed_clips = uint32_t(MAX(playback[0], 0.0f));
	const uint32_t clip_a = MIN(packed_clips & 4095u, clip_speeds.size() - 1);
	const uint32_t clip_b = MIN(packed_clips >> 12u, clip_speeds.size() - 1);
	const float blend = CLAMP(playback[1], 0.0f, 1.0f);
	float speed = clip_speeds[clip_a];
	if (blend > 0.0f && clip_a != clip_b) {
		// The other clip plays on the first one's phase: in the first one's time.
		auto length = [&](uint32_t p_clip) {
			const float *c = clips.ptr() + p_clip * 4;
			return (c[3] > 0.5f ? c[1] : MAX(c[1] - 1.0f, 1.0f)) / c[2];
		};
		speed = Math::lerp(speed, clip_speeds[clip_b] * length(clip_b) / length(clip_a), blend);
	}
	figures[p_figure].speed = speed * Math::abs(playback[2]);
}

void MultiMeshPoseSchedule::set_instances(const Vector<float> &p_instances) {
	const uint32_t count = p_instances.size() / 24;
	const bool keep = count == figures.size() && instances.size() == p_instances.size();
	const Vector<float> last = instances;
	instances = p_instances;
	if (!keep) {
		figures.clear();
		figures.resize(count);
	}
	// The farthest a baked pose reaches from the figure's own origin: what a turn swings around.
	float reach_squared = 0.0f;
	for (int e = 0; e < 8; e++) {
		reach_squared = MAX(reach_squared, float(bounds.get_endpoint(e).length_squared()));
	}
	const float reach = Math::sqrt(reach_squared);
	const Vector3 bounds_center = bounds.get_center();
	const float bounds_radius = bounds.size.length() * 0.5f;
	for (uint32_t i = 0; i < count; i++) {
		const float *now = p_instances.ptr() + i * 24;
		const float *before = keep ? last.ptr() + i * 24 : nullptr;
		if (keep && memcmp(now, before, 24 * sizeof(float)) == 0) {
			continue;
		}
		Figure &figure = figures[i];
		const Transform3D t = _rows_to_transform(now);
		const float scale = _largest_scale(t.basis);
		if (keep) {
			const Transform3D b = _rows_to_transform(before);
			Basis turned;
			for (int row = 0; row < 3; row++) {
				turned.rows[row] = t.basis.rows[row] - b.basis.rows[row];
			}
			// Its Frobenius norm: the most the change stretches anything.
			const float turn = Math::sqrt(turned.rows[0].length_squared() + turned.rows[1].length_squared() + turned.rows[2].length_squared());
			figure.moved += float(t.origin.distance_to(b.origin)) + turn * reach;
			// Color, custom data and playback have no size on screen to go by. Nor has one shown or hidden by its scale.
			figure.pending = figure.pending || memcmp(now + 12, before + 12, 12 * sizeof(float)) != 0 || (scale > 0.0f) != (figure.scale > 0.0f);
		}
		figure.center = t.xform(bounds_center);
		figure.radius = bounds_radius * scale;
		figure.scale = scale;
		_update_speed(i);
	}
}

void MultiMeshPoseSchedule::set_views(const LocalVector<View> &p_views, float p_threshold) {
	views = p_views;
	threshold = p_threshold;
}

void MultiMeshPoseSchedule::invalidate() {
	for (Figure &figure : figures) {
		figure.written = false;
		figure.copy = false;
	}
}

void MultiMeshPoseSchedule::mark_posed(uint32_t p_figure, double p_time) {
	Figure &figure = figures[p_figure];
	figure.time = p_time;
	figure.moved = 0.0f;
	figure.pending = false;
	figure.written = true;
}

// Whether the view can show the figure or, conservatively, its shadow.
bool MultiMeshPoseSchedule::_in_sight(const View &p_view, const Vector3 &p_center, float p_radius) {
	uint32_t outside = 0; // The planes it is wholly behind.
	float distances[6];
	for (uint32_t i = 0; i < p_view.plane_count; i++) {
		distances[i] = p_view.planes[i].distance_to(p_center);
		if (distances[i] > p_radius) {
			outside |= 1u << i;
		}
	}
	if (outside == 0) {
		return true;
	}
	// Its shadow stays out of the view when a plane it is behind has the light on the near side of it, or level: the
	// shadow then only gets farther from that plane.
	for (uint32_t l = 0; l < p_view.light_count; l++) {
		const Light &light = p_view.lights[l];
		if (!light.directional && light.vector.distance_to(p_center) > light.range + p_radius) {
			continue;
		}
		bool away = false;
		for (uint32_t i = 0; i < p_view.plane_count && !away; i++) {
			if ((outside & (1u << i)) == 0) {
				continue;
			}
			const Plane &plane = p_view.planes[i];
			away = light.directional ? plane.normal.dot(light.vector) >= 0.01f // Past level by more than the sun's own width.
									 : distances[i] - p_radius >= plane.distance_to(light.vector);
		}
		if (!away) {
			return true;
		}
	}
	return false;
}

bool MultiMeshPoseSchedule::select(double p_time, uint64_t p_frame, bool p_halves, uint32_t p_figures, LocalVector<uint32_t> &r_poses) {
	r_poses.clear();
	const uint32_t count = MIN(p_figures, figures.size());
	bool settled = true;
	for (uint32_t i = 0; i < count; i++) {
		Figure &figure = figures[i];
		// The most any point of it has moved since its last pose, in the MultiMesh's space.
		const float lag = figure.moved + figure.scale * figure.speed * float(Math::abs(p_time - figure.time));
		bool pose = false;
		if (figure.pending || !figure.written || lag > 0.0f) {
			if (threshold <= 0.0f || !figure.written) {
				pose = true;
			} else {
				bool shows = views.is_empty(); // Enough to pose it once its turn comes, out of sight.
				// Up to a quarter less, by its number: figures that move alike don't all come due on one frame.
				const float allowed = threshold * (1.0f - 0.25f * float((i * 2654435769u) >> 24) / 255.0f);
				for (const View &view : views) {
					const float scale = _largest_scale(view.transform.basis);
					const Vector3 center = view.transform.xform(figure.center);
					const float radius = figure.radius * scale;
					const float distance = view.orthogonal ? 1.0f : MAX(float(center.distance_to(view.eye)) - radius, 0.0f);
					if (!figure.pending && lag * scale * view.pixels <= allowed * distance) {
						continue;
					}
					shows = true;
					if (_in_sight(view, center, radius)) {
						pose = true;
						break;
					}
				}
				pose = pose || (shows && (p_frame + i) % HIDDEN_INTERVAL == 0);
			}
		}
		if (pose) {
			r_poses.push_back(i);
			figure.copy = p_halves;
			mark_posed(i, p_time);
		} else if (figure.copy) {
			figure.copy = false;
			if (p_halves) {
				r_poses.push_back(i | COPY_FLAG);
			}
		}
		settled = settled && !figure.copy && !figure.pending && figure.moved == 0.0f && figure.time == p_time;
	}
	for (uint32_t i = count; i < figures.size(); i++) {
		figures[i].written = false; // Neither renderer keeps up the records of figures not drawn.
		figures[i].copy = false;
	}
	return settled;
}
