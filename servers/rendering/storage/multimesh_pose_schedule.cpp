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

// How the axes of a figure go from one placement to the next.
struct AxisPath {
	Vector3 longest; // Of each axis.
	Vector3 bulge; // How far each one's end strays from the straight line.
	float speed = 0.0f; // Together, over the whole way: the most anything a metre from the origin moves.
};

static AxisPath _axis_path(const Basis &p_from, const Basis &p_to) {
	AxisPath path;
	float speed_squared = 0.0f;
	for (int i = 0; i < 3; i++) {
		const Vector3 a = p_from.get_column(i);
		const Vector3 b = p_to.get_column(i);
		const Vector3 way = b - a;
		const real_t way_squared = way.length_squared();
		if (way_squared == 0.0) {
			path.longest[i] = a.length();
			continue;
		}
		const real_t from_length = a.length();
		const real_t to_length = b.length();
		const real_t longest = MAX(from_length, to_length);
		// Where the straight line passes the origin, the axis turns fastest.
		const real_t nearest = MAX((a + way * CLAMP(-a.dot(way) / way_squared, 0.0, 1.0)).length(), longest * 1e-3);
		path.longest[i] = longest;
		path.bulge[i] = longest - nearest;
		speed_squared += Math::pow(to_length - from_length, real_t(2.0)) + Math::pow(longest * a.cross(b).length() / (nearest * nearest), real_t(2.0));
	}
	path.speed = Math::sqrt(speed_squared);
	return path;
}

bool MultiMeshPoseSchedule::blends(const float *p_previous, const float *p_placement) {
	for (const float *rows : { p_previous, p_placement }) {
		for (int i = 0; i < 3; i++) {
			if (rows[i] == 0.0f && rows[4 + i] == 0.0f && rows[8 + i] == 0.0f) {
				return false;
			}
		}
	}
	return true;
}

void MultiMeshPoseSchedule::blend_placement(const float *p_previous, const float *p_placement, float p_fraction, float *r_rows) {
	if (p_fraction >= 1.0f || !blends(p_previous, p_placement)) {
		memcpy(r_rows, p_placement, 12 * sizeof(float));
		return;
	}
	for (int i = 0; i < 12; i++) {
		r_rows[i] = Math::lerp(p_previous[i], p_placement[i], p_fraction);
	}
	auto axis_length = [](const float *p_rows, int p_axis) {
		return Vector3(p_rows[p_axis], p_rows[4 + p_axis], p_rows[8 + p_axis]).length();
	};
	for (int i = 0; i < 3; i++) {
		const float length = Math::lerp(float(axis_length(p_previous, i)), float(axis_length(p_placement, i)), p_fraction);
		const float straight = axis_length(r_rows, i);
		if (straight < length * 1e-3f) { // Half a turn has no way to go: the nearer end.
			const float *end = p_fraction < 0.5f ? p_previous : p_placement;
			for (int row = 0; row < 12; row += 4) {
				r_rows[row + i] = end[row + i];
			}
			continue;
		}
		for (int row = 0; row < 12; row += 4) {
			r_rows[row + i] *= length / straight;
		}
	}
}

AABB MultiMeshPoseSchedule::blend_bounds(const float *p_previous, const float *p_placement, const AABB &p_bounds) {
	const Transform3D to = _rows_to_transform(p_placement);
	const AABB box = to.xform(p_bounds);
	if (!blends(p_previous, p_placement)) {
		return box;
	}
	const Transform3D from = _rows_to_transform(p_previous);
	const Vector3 farthest = p_bounds.position.abs().max(p_bounds.get_end().abs());
	return box.merge(from.xform(p_bounds)).grow(_axis_path(from.basis, to.basis).bulge.dot(farthest));
}

void MultiMeshPoseSchedule::set_animation(int p_bone_count, const Vector<float> &p_frames, const Vector<float> &p_clips, const AABB &p_bounds) {
	bone_count = p_bone_count;
	frames = p_frames;
	clips = p_clips;
	bounds = p_bounds;
	measure(LocalVector<AABB>());
	const Vector<float> placed = instances;
	const Vector<float> placed_before = previous;
	figures.clear();
	set_instances(placed, placed_before);
}

void MultiMeshPoseSchedule::measure(const LocalVector<AABB> &p_bone_aabbs) {
	const uint32_t clip_count = clips.size() / 4;
	clip_speeds.resize(clip_count);
	for (uint32_t c = 0; c < clip_count; c++) {
		const int first = int(clips[c * 4 + 0]);
		const int count = int(clips[c * 4 + 1]);
		const float fps = clips[c * 4 + 2];
		const bool loops = clips[c * 4 + 3] > 0.5f;
		// The pass follows a Catmull-Rom curve through the frames (multimesh_animation.glsl), at its fastest between them.
		// Over a span its velocity is a quadratic Bezier curve, which stays within its control points' hull: those of
		// its two halves bound it closely.
		float fastest_squared = 0.0f;
		for (int b = 0; b < bone_count; b++) {
			AABB box = bounds;
			if (!p_bone_aabbs.is_empty()) {
				if (uint32_t(b) >= p_bone_aabbs.size() || p_bone_aabbs[b].size.x < 0.0f) {
					continue;
				}
				box = p_bone_aabbs[b];
			}
			for (int e = 0; e < 8; e++) {
				const Vector3 corner = box.get_endpoint(e);
				auto at = [&](int p_frame) {
					return _rows_to_transform(frames.ptr() + ((first + p_frame) * bone_count + b) * 12).xform(corner);
				};
				for (int f = 0; f < (loops ? count : count - 1); f++) {
					const Vector3 p1 = at(f);
					const Vector3 p2 = at((f + 1) % count);
					// Past either end of a clip that holds, the curve goes on straight.
					const Vector3 p0 = loops ? at((f + count - 1) % count) : (f > 0 ? at(f - 1) : p1 * 2.0f - p2);
					const Vector3 p3 = loops ? at((f + 2) % count) : (f + 2 < count ? at(f + 2) : p2 * 2.0f - p1);
					const Vector3 start = (p2 - p0) * 0.5f;
					const Vector3 end = (p3 - p1) * 0.5f;
					const Vector3 middle = (p2 - p1) * 3.0f - start - end;
					for (const Vector3 &velocity : { start, (start + middle) * 0.5f, (start + middle * 2.0f + end) * 0.25f, (middle + end) * 0.5f, end }) {
						fastest_squared = MAX(fastest_squared, float(velocity.length_squared()));
					}
				}
			}
		}
		clip_speeds[c] = Math::sqrt(fastest_squared) * fps;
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

void MultiMeshPoseSchedule::set_instances(const Vector<float> &p_instances, const Vector<float> &p_previous) {
	const uint32_t count = p_instances.size() / 24;
	const bool keep = count == figures.size() && instances.size() == p_instances.size();
	const Vector<float> last = instances;
	const Vector<float> last_previous = previous;
	instances = p_instances;
	previous = p_previous;
	auto comes_from = [](const Vector<float> &p_placements, uint32_t p_figure, const float *p_placement) -> const float * {
		const float *placement = p_placements.is_empty() ? nullptr : p_placements.ptr() + p_figure * 12;
		return placement && blends(placement, p_placement) ? placement : nullptr;
	};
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
	const Vector3 farthest = bounds.position.abs().max(bounds.get_end().abs());
	for (uint32_t i = 0; i < count; i++) {
		const float *now = p_instances.ptr() + i * 24;
		const float *before = keep ? last.ptr() + i * 24 : nullptr;
		const float *from = comes_from(previous, i, now);
		const float *last_from = keep ? comes_from(last_previous, i, before) : nullptr;
		const bool same_way = (from == nullptr) == (last_from == nullptr) && (from == nullptr || memcmp(from, last_from, 12 * sizeof(float)) == 0);
		if (keep && same_way && memcmp(now, before, 24 * sizeof(float)) == 0) {
			continue;
		}
		Figure &figure = figures[i];
		const Transform3D t = _rows_to_transform(now);
		const Transform3D start = from ? _rows_to_transform(from) : t;
		const float scale = _largest_scale(t.basis);
		if (keep) {
			const Transform3D b = _rows_to_transform(before);
			Basis turned;
			for (int row = 0; row < 3; row++) {
				turned.rows[row] = start.basis.rows[row] - b.basis.rows[row];
			}
			// Its Frobenius norm: the most the change stretches anything.
			const float turn = Math::sqrt(turned.rows[0].length_squared() + turned.rows[1].length_squared() + turned.rows[2].length_squared());
			if (!same_way || memcmp(now, before, 12 * sizeof(float)) != 0) {
				// The rest of its last way, then to where the new one starts.
				figure.moved += figure.step * (1.0f - figure.fraction) + float(start.origin.distance_to(b.origin)) + turn * reach;
				figure.fraction = 0.0f;
			}
			// Color, custom data and playback have no size on screen to go by. Nor has one shown or hidden by its scale.
			figure.pending = figure.pending || memcmp(now + 12, before + 12, 12 * sizeof(float)) != 0 || (scale > 0.0f) != (figure.scale > 0.0f);
		}
		figure.center = t.xform(bounds_center);
		figure.radius = bounds_radius * scale;
		figure.scale = scale;
		figure.step = 0.0f;
		if (from) {
			// Around it all the way.
			const AxisPath path = _axis_path(start.basis, t.basis);
			const Vector3 start_center = start.xform(bounds_center);
			figure.scale = MAX(scale, _largest_scale(start.basis));
			figure.radius = bounds_radius * figure.scale + float(start_center.distance_to(figure.center)) * 0.5f + float(path.bulge.dot(farthest));
			figure.center = (start_center + figure.center) * 0.5f;
			figure.step = float(start.origin.distance_to(t.origin)) + path.speed * reach;
		}
		_update_speed(i);
	}
	largest_scale = 0.0f;
	for (const Figure &figure : figures) {
		largest_scale = MAX(largest_scale, figure.scale);
	}
}

void MultiMeshPoseSchedule::set_views(const LocalVector<View> &p_views, float p_threshold) {
	views = p_views;
	for (View &view : views) {
		view.scale = _largest_scale(view.transform.basis);
	}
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
	figure.fraction = fraction;
	figure.pending = false;
	figure.written = true;
	figure.posed_center = figure.center;
}

// The most pixels a point can move on screen for each metre it moves, anywhere in a sphere that goes from one place to
// another and changes size on the way. Off the middle of the view that is more than at it: a point at depth Z and
// distance D from the eye moves up to D / Z^2.
float MultiMeshPoseSchedule::_pixels_between(const View &p_view, const Vector3 &p_from, float p_from_radius, const Vector3 &p_to, float p_to_radius) {
	if (p_view.orthogonal) {
		return p_view.pixels;
	}
	float nearest = INFINITY;
	float widest = 0.0f; // Tangent of the angle off the middle.
	for (int i = 0; i < 2; i++) {
		const Vector3 offset = (i == 0 ? p_from : p_to) - p_view.eye;
		const float radius = i == 0 ? p_from_radius : p_to_radius;
		const float along = offset.dot(p_view.forward);
		const float depth = along - radius;
		if (depth <= CMP_EPSILON) {
			return INFINITY; // Up to the eye.
		}
		const float side = (offset - p_view.forward * along).length() + radius;
		nearest = MIN(nearest, depth);
		widest = MAX(widest, MIN(side / depth, p_view.corner));
	}
	return p_view.pixels * Math::sqrt(1.0f + widest * widest) / nearest;
}

// The same for the figure's shadow, wherever in the view something may catch it: 0 when it can't reach the view.
float MultiMeshPoseSchedule::_shadow_pixels(const View &p_view, const Light &p_light, const Vector3 &p_center, float p_radius) {
	// The shadow is the sphere swept away from the light, wider as it goes.
	Vector3 direction = p_light.vector;
	float widening = p_light.size;
	float from = 0.0f;
	float to = 1e6f;
	float nearest_to_light = 0.0f;
	if (!p_light.directional) {
		direction = p_center - p_light.vector;
		const float distance = direction.length();
		if (distance > p_light.range + p_radius) {
			return 0.0f;
		}
		nearest_to_light = distance - p_radius;
		if (nearest_to_light <= CMP_EPSILON) {
			return INFINITY; // Around the light.
		}
		direction /= distance;
		widening = (p_radius + p_light.size) / nearest_to_light;
		to = p_light.range + p_radius - distance;
	}
	// The part of the way on which it is not wholly behind any plane.
	for (const Plane &plane : p_view.planes) {
		const float room = p_radius - plane.distance_to(p_center);
		const float approach = plane.normal.dot(direction) - widening;
		if (approach > 0.0f) {
			to = MIN(to, room / approach);
		} else if (approach < 0.0f) {
			from = MAX(from, room / approach);
		} else if (room < 0.0f) {
			return 0.0f;
		}
	}
	if (from > to) {
		return 0.0f;
	}
	// A shadow moves farther than what casts it: by how much farther it is from a lamp, and by how flat the light falls
	// on level ground (up to 10 times).
	float fall = Math::abs(float(direction.y));
	if (!p_light.directional) {
		fall -= p_radius / float(p_center.distance_to(p_light.vector)); // A lamp's rays past the figure's edge fall flatter than past its middle.
	}
	float stretch = 1.0f / MAX(fall, 0.1f);
	if (!p_light.directional) {
		stretch *= (nearest_to_light + to) / nearest_to_light;
	}
	return stretch * _pixels_between(p_view, p_center + direction * from, p_radius + widening * from, p_center + direction * to, p_radius + widening * to);
}

// The figure's or its shadow's, whichever is more, or the first over p_enough. 0: the view can show neither.
float MultiMeshPoseSchedule::_pixels_per_metre(const View &p_view, const Vector3 &p_center, float p_radius, float p_enough) {
	bool inside = true;
	for (const Plane &plane : p_view.planes) {
		inside = inside && plane.distance_to(p_center) <= p_radius;
	}
	float pixels = inside ? _pixels_between(p_view, p_center, p_radius, p_center, p_radius) : 0.0f;
	for (const Light &light : p_view.lights) {
		if (pixels > p_enough) {
			break;
		}
		pixels = MAX(pixels, _shadow_pixels(p_view, light, p_center, p_radius));
	}
	return pixels;
}

int MultiMeshPoseSchedule::card_pose(const float *p_playback, double p_time, const Vector<float> &p_clips, const Vector<int> &p_clip_poses) {
	const int last = p_clips.size() / 4 - 1;
	const uint32_t packed_clips = uint32_t(MAX(p_playback[0], 0.0f));
	const int clip_a = MIN(int(packed_clips & 4095), last);
	const int clip_b = MIN(int(packed_clips >> 12), last);
	const float *c = p_clips.ptr() + clip_a * 4;
	const double length = MAX((c[3] > 0.5f ? c[1] : MAX(c[1] - 1.0f, 1.0f)) / MAX(c[2], 1e-6f), 1e-6f);
	const double phase = (p_time * p_playback[2] + p_playback[3]) / length;
	const int clip = p_playback[1] > 0.5f ? clip_b : clip_a;
	const int first = p_clip_poses[clip * 2];
	const int count = p_clip_poses[clip * 2 + 1];
	if (p_clips[clip * 4 + 3] > 0.5f) {
		return first + int(Math::floor((phase - Math::floor(phase)) * count + 0.5)) % count;
	}
	return first + int(Math::floor(CLAMP(phase, 0.0, 1.0) * (count - 1) + 0.5));
}

bool MultiMeshPoseSchedule::select(double p_time, uint64_t p_frame, bool p_halves, uint32_t p_figures, LocalVector<uint32_t> &r_poses) {
	r_poses.clear();
	const uint32_t count = MIN(p_figures, figures.size());
	bool settled = true;
	// Beyond every view's meshes a figure is a card, which has no bones. Its records too have to say so: they are what the
	// culling measures.
	auto is_card = [&](const Figure &p_figure) {
		for (const View &view : views) {
			const float near = view.cards_from + p_figure.radius * view.scale * 2.0f;
			if (float(view.transform.xform(p_figure.center).distance_to(view.eye)) <= near || float(view.transform.xform(p_figure.posed_center).distance_to(view.eye)) <= near) {
				return false;
			}
		}
		return p_figure.written && !views.is_empty();
	};
	for (uint32_t i = 0; i < count; i++) {
		Figure &figure = figures[i];
		// The most any point of it has moved since its last pose, in the MultiMesh's space.
		const float lag = figure.moved + figure.step * Math::abs(fraction - figure.fraction) + figure.scale * figure.speed * float(Math::abs(p_time - figure.time));
		bool pose = false;
		if (figure.pending || !figure.written || lag > 0.0f) {
			if (is_card(figure)) {
				pose = false;
			} else if (threshold <= 0.0f || !figure.written) {
				pose = true;
			} else {
				bool shows = views.is_empty(); // Enough to pose it once its turn comes, out of sight.
				// Up to a quarter less, by its number: figures that move alike don't all come due on one frame.
				const float allowed = threshold * (1.0f - 0.25f * float((i * 2654435769u) >> 24) / 255.0f);
				for (const View &view : views) {
					const Vector3 center = view.transform.xform(figure.center);
					const float radius = figure.radius * view.scale;
					const float moved = lag * view.scale;
					// What it takes to show: anything at all for a change the lag doesn't hold.
					const float enough = figure.pending || moved <= 0.0f ? 0.0f : allowed / moved;
					if ((figure.pending || moved > 0.0f) && _pixels_per_metre(view, center, radius, enough) > enough) {
						pose = true;
						break;
					}
					// Out of sight: as if it stood in the middle of the view as far away.
					const float distance = view.orthogonal ? 1.0f : MAX(float(center.distance_to(view.eye)) - radius, 0.0f);
					if (figure.pending || moved * view.pixels > allowed * distance) {
						shows = true;
						if (view.sees_around) {
							pose = true;
							break;
						}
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
		settled = settled && !figure.copy && !figure.pending && figure.moved == 0.0f && (figure.step == 0.0f || figure.fraction == fraction) && figure.time == p_time;
	}
	for (uint32_t i = count; i < figures.size(); i++) {
		figures[i].written = false; // Neither renderer keeps up the records of figures not drawn.
		figures[i].copy = false;
	}
	return settled;
}
