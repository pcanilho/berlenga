/**************************************************************************/
/*  test_multimesh_pose_schedule.cpp                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_multimesh_pose_schedule)

#include "servers/rendering/storage/multimesh_pose_schedule.h"

namespace TestMultiMeshPoseSchedule {

// One bone that goes back and forth along X, 0.1 m a frame at 10 frames a second: 1 m/s, 1.5 at most. A 2 m tall figure.
struct Crowd {
	MultiMeshPoseSchedule schedule;
	Vector<float> instances;
	uint64_t frame = 0;
	LocalVector<uint32_t> poses;

	static void add_transform(Vector<float> &r_floats, const Vector3 &p_origin) {
		const float rows[12] = { 1, 0, 0, float(p_origin.x), 0, 1, 0, float(p_origin.y), 0, 0, 1, float(p_origin.z) };
		for (float f : rows) {
			r_floats.push_back(f);
		}
	}

	void add(const Vector3 &p_origin, float p_rate = 1.0f) {
		add_transform(instances, p_origin);
		for (int i = 0; i < 9; i++) {
			instances.push_back(0.0f); // Color, custom data, clip.
		}
		instances.push_back(0.0f); // Blend.
		instances.push_back(p_rate);
		instances.push_back(0.0f); // Offset.
	}

	void start() {
		Vector<float> frames;
		add_transform(frames, Vector3());
		add_transform(frames, Vector3(0.1, 0, 0));
		schedule.set_animation(1, frames, { 0, 2, 10, 1 }, AABB(Vector3(-0.5, 0, -0.5), Vector3(1, 2, 1)));
		schedule.set_instances(instances);
	}

	// From the origin along -Z, 90 degrees tall and wide, 1000 pixels: 500 pixels to a metre at a metre.
	static MultiMeshPoseSchedule::View view() {
		MultiMeshPoseSchedule::View v;
		v.pixels = 500.0f;
		Projection projection;
		projection.set_perspective(90, 1, 0.1, 1000);
		for (const Plane &plane : projection.get_projection_planes(Transform3D())) {
			v.planes.push_back(plane);
		}
		v.corner = Math::sqrt(2.0f);
		return v;
	}

	static MultiMeshPoseSchedule::Light sun(const Vector3 &p_direction) {
		MultiMeshPoseSchedule::Light light;
		light.directional = true;
		light.vector = p_direction.normalized();
		return light;
	}

	static MultiMeshPoseSchedule::Light lamp(const Vector3 &p_position, float p_range) {
		MultiMeshPoseSchedule::Light light;
		light.vector = p_position;
		light.range = p_range;
		return light;
	}

	// How many of the frames after the first pose figure p_figure.
	int count(uint32_t p_figure, int p_frames, float p_step = 1.0f / 60.0f) {
		int posed = 0;
		schedule.select(0.0, ++frame, false, UINT32_MAX, poses);
		for (int f = 1; f <= p_frames; f++) {
			schedule.select(f * p_step, ++frame, false, UINT32_MAX, poses);
			posed += poses.has(p_figure) ? 1 : 0;
		}
		return posed;
	}
};

TEST_CASE("[MultiMeshPoseSchedule] A clip's speed is that of its fastest skinned point") {
	Crowd crowd;
	crowd.add(Vector3());
	crowd.start();
	// The curve through two frames in turn is at its fastest halfway: 1.5 times the straight step.
	CHECK(crowd.schedule.get_clip_speed(0) == doctest::Approx(1.5f));
	LocalVector<AABB> boxes;
	boxes.push_back(AABB(Vector3(), Vector3(-1, -1, -1))); // Skins nothing.
	crowd.schedule.measure(boxes);
	CHECK(crowd.schedule.get_clip_speed(0) == 0.0f);
}

TEST_CASE("[MultiMeshPoseSchedule] Figures are posed as often as their motion shows") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, -5)); // 1 m/s at 5 m: over a pixel a frame.
	crowd.add(Vector3(0, -1, -100)); // Up to 7.5 pixels a second.
	crowd.add(Vector3(0, -1, -100), 0.0f); // Stands still.
	crowd.start();
	crowd.schedule.set_views({ Crowd::view() }, 1.0f);
	CHECK(crowd.count(0, 60) == 60);
	const int far = crowd.count(1, 60);
	CHECK(far >= 6);
	CHECK(far <= 12);
	CHECK(crowd.count(2, 60) == 0);

	crowd.schedule.set_views({ Crowd::view() }, 0.0f);
	CHECK_MESSAGE(crowd.count(1, 60) == 60, "A threshold of 0 poses every figure that moves.");
}

TEST_CASE("[MultiMeshPoseSchedule] Out of sight: every fourth frame, at once when seen") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, 5));
	crowd.start();
	crowd.schedule.set_views({ Crowd::view() }, 1.0f);
	CHECK(crowd.count(0, 60) == 15);

	while (crowd.frame % MultiMeshPoseSchedule::HIDDEN_INTERVAL != 0) {
		crowd.schedule.select(2.0, ++crowd.frame, false, UINT32_MAX, crowd.poses);
	}
	MultiMeshPoseSchedule::View turned = Crowd::view();
	turned.forward = Vector3(0, 0, 1);
	turned.planes.clear();
	crowd.schedule.set_views({ turned }, 1.0f);
	crowd.schedule.select(3.0, ++crowd.frame, false, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.size() == 1);
}

TEST_CASE("[MultiMeshPoseSchedule] Out of sight with a shadow in view is posed as if seen") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, 5));
	crowd.start();
	MultiMeshPoseSchedule::View view = Crowd::view();
	SUBCASE("The sun shines into the view") {
		view.lights.push_back(Crowd::sun(Vector3(0, -0.2, -1)));
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 60);
	}
	SUBCASE("The sun shines away from it") {
		view.lights.push_back(Crowd::sun(Vector3(0, -0.2, 1)));
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 15);
	}
	SUBCASE("A lamp behind it") {
		view.lights.push_back(Crowd::lamp(Vector3(0, 2, 12), 30.0f));
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 60);
	}
	SUBCASE("A lamp out of its reach") {
		view.lights.push_back(Crowd::lamp(Vector3(0, 2, 12), 3.0f));
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 15);
	}
	SUBCASE("A lamp in the view shines it away") {
		view.lights.push_back(Crowd::lamp(Vector3(0, 0, -5), 30.0f));
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 15);
	}
}

// Every move of a point of a figure on screen, against the bound: brute force.
TEST_CASE("[MultiMeshPoseSchedule] The lag stays under the threshold anywhere in the view, its shadow's too") {
	const float pixels = 500.0f;
	auto project = [&](const Vector3 &p_point) {
		return Vector2(p_point.x, p_point.y) * (pixels / -float(p_point.z));
	};
	const Vector3 sun_direction = Vector3(0.1, -0.15, 1).normalized(); // Low, from ahead: shadows come to the camera.
	enum Lit {
		UNLIT,
		SUN,
		LAMP, // Behind the figure and a little over its head: the head's rays fall much flatter than its middle's.
	};
	const float lamp_range = 16.0f;
	for (const Lit lit : { UNLIT, SUN, LAMP }) {
		for (const Vector3 &origin : { Vector3(0, -1, -40), Vector3(36, -1, -40), Vector3(-36, 30, -40), Vector3(8, -2, -90) }) {
			Crowd crowd;
			crowd.add(origin, 0.0f);
			crowd.start();
			MultiMeshPoseSchedule::View view = Crowd::view();
			const Vector3 lamp = origin + Vector3(0.5, 2.6, -2.5);
			if (lit == SUN) {
				view.lights.push_back(Crowd::sun(sun_direction));
			} else if (lit == LAMP) {
				view.lights.push_back(Crowd::lamp(lamp, lamp_range));
			}
			// Level ground: a little under the eye, or the figure's own.
			const float ground = lit == SUN ? -2.2f : float(origin.y);
			auto shadow_of = [&](const Vector3 &p_point) {
				const Vector3 direction = lit == SUN ? sun_direction : p_point - lamp;
				return p_point + direction * ((ground - p_point.y) / direction.y);
			};
			crowd.schedule.set_views({ view }, 1.0f);
			crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
			const Vector<float> posed = crowd.instances;
			for (const Vector3 &way : { Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(1, 0.2, 1).normalized(), Vector3(-1, 0, 1).normalized() }) {
				crowd.instances = posed;
				crowd.schedule.set_instances(posed);
				crowd.schedule.invalidate();
				crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
				for (int step = 1; step <= 400; step++) {
					const Vector3 moved = way * (step * 0.001f);
					for (int axis = 0; axis < 3; axis++) {
						crowd.instances.write[axis * 4 + 3] = posed[axis * 4 + 3] + moved[axis];
					}
					crowd.schedule.set_instances(crowd.instances);
					crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
					if (!crowd.poses.is_empty()) {
						break;
					}
					for (int e = 0; e < 8; e++) {
						Vector3 point = origin + AABB(Vector3(-0.5, 0, -0.5), Vector3(1, 2, 1)).get_endpoint(e);
						Vector3 now = point + moved;
						const Vector2 at = project(point);
						if (MAX(Math::abs(at.x), Math::abs(at.y)) <= 500.0f) {
							CHECK(at.distance_to(project(now)) <= 1.0f);
						}
						if (lit == UNLIT) {
							continue;
						}
						point = shadow_of(point);
						now = shadow_of(now);
						if (lit == LAMP && MAX(point.distance_to(lamp), now.distance_to(lamp)) > lamp_range) {
							continue;
						}
						const bool in_front = point.z < -0.1f && now.z < -0.1f;
						const Vector2 shadow = in_front ? project(point) : Vector2(1e6, 0);
						if (MAX(Math::abs(shadow.x), Math::abs(shadow.y)) <= 500.0f) {
							CHECK(shadow.distance_to(project(now)) <= 1.0f);
						}
					}
				}
			}
		}
	}
}

TEST_CASE("[MultiMeshPoseSchedule] A figure drawn as a card has no bones to pose") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, -10));
	crowd.add(Vector3(0, -1, -40));
	crowd.start();
	MultiMeshPoseSchedule::View view = Crowd::view();
	view.cards_from = 20.0f;
	crowd.schedule.set_views({ view }, 0.0f);
	crowd.schedule.select(0.0, ++crowd.frame, false, UINT32_MAX, crowd.poses);
	CHECK_MESSAGE(crowd.poses.has(1), "Its records have to say where it is.");
	CHECK(crowd.count(0, 20) == 20);
	CHECK(crowd.count(1, 20) == 0);

	// Seen nearer, or by a second view that shows it as a mesh.
	MultiMeshPoseSchedule::View near = Crowd::view();
	near.eye = Vector3(0, 0, -30);
	near.cards_from = 20.0f;
	crowd.schedule.set_views({ view, near }, 0.0f);
	CHECK(crowd.count(1, 20) == 20);

	// One that jumps out of the meshes' reach leaves its old place first.
	crowd.instances.write[11] = -200.0f;
	crowd.schedule.set_instances(crowd.instances);
	crowd.schedule.set_views({ view }, 0.0f);
	crowd.schedule.select(1.0, ++crowd.frame, false, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.has(0));
	CHECK(crowd.count(0, 20) == 0);
}

TEST_CASE("[MultiMeshPoseSchedule] The pose of a card") {
	// Two clips: a loop of 10 frames at 10 frames a second with poses 0 to 3, a held one of 11 frames with 4 to 6.
	const Vector<float> clips = { 0, 10, 10, 1, 10, 11, 10, 0 };
	const Vector<int> clip_poses = { 0, 4, 4, 3 };
	auto pose = [&](float p_clip, float p_blend, float p_rate, float p_offset, double p_time) {
		const float playback[4] = { p_clip, p_blend, p_rate, p_offset };
		return MultiMeshPoseSchedule::card_pose(playback, p_time, clips, clip_poses);
	};
	CHECK(pose(0, 0, 1, 0, 0.0) == 0);
	CHECK(pose(0, 0, 1, 0, 0.26) == 1);
	CHECK_MESSAGE(pose(0, 0, 1, 0, 0.9) == 0, "Nearest to the start of the next round.");
	CHECK(pose(0, 0, 1, 0, 7.5) == 2);
	CHECK(pose(0, 0, 2, 0.25f, 0.125) == 2);
	CHECK_MESSAGE(pose(0, 0, 1, 0, -0.25) == 3, "Backward.");
	CHECK(pose(1, 0, 1, 0, 0.0) == 4);
	CHECK(pose(1, 0, 1, 0, 0.5) == 5);
	CHECK_MESSAGE(pose(1, 0, 1, 0, 30.0) == 6, "Holds its last.");
	CHECK_MESSAGE(pose(0 + 4096 * 1, 0.4f, 1, 0, 0.5) == 2, "The clip that weighs most.");
	CHECK_MESSAGE(pose(0 + 4096 * 1, 0.6f, 1, 0, 0.5) == 5, "At the phase of the first.");
}

TEST_CASE("[MultiMeshPoseSchedule] A figure moved or changed is posed when that shows") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, -100), 0.0f);
	crowd.start();
	crowd.schedule.set_views({ Crowd::view() }, 1.0f);
	crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.size() == 1);

	crowd.instances.write[3] += 0.05f; // A quarter of a pixel.
	crowd.schedule.set_instances(crowd.instances);
	CHECK_FALSE(crowd.schedule.select(0.0, 2, false, UINT32_MAX, crowd.poses));
	CHECK(crowd.poses.is_empty());
	crowd.instances.write[3] += 0.3f; // It adds up.
	crowd.schedule.set_instances(crowd.instances);
	CHECK(crowd.schedule.select(0.0, 3, false, UINT32_MAX, crowd.poses));
	CHECK(crowd.poses.size() == 1);

	crowd.instances.write[12] = 0.5f; // Color.
	crowd.schedule.set_instances(crowd.instances);
	crowd.schedule.select(0.0, 5, false, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.size() == 1);
}

static Vector<float> make_rows(const Transform3D &p_transform) {
	Vector<float> rows;
	for (int row = 0; row < 3; row++) {
		for (int column = 0; column < 3; column++) {
			rows.push_back(p_transform.basis.rows[row][column]);
		}
		rows.push_back(p_transform.origin[row]);
	}
	return rows;
}

static Transform3D blend(const Transform3D &p_from, const Transform3D &p_to, float p_fraction) {
	float rows[12];
	MultiMeshPoseSchedule::blend_placement(make_rows(p_from).ptr(), make_rows(p_to).ptr(), p_fraction, rows);
	Transform3D t;
	for (int row = 0; row < 3; row++) {
		t.basis.rows[row] = Vector3(rows[row * 4], rows[row * 4 + 1], rows[row * 4 + 2]);
		t.origin[row] = rows[row * 4 + 3];
	}
	return t;
}

TEST_CASE("[MultiMeshPoseSchedule] Between two placements a figure turns, grows and goes") {
	const Transform3D from(Basis(), Vector3(1, 0, 0));
	const Transform3D to(Basis(Vector3(0, 1, 0), Math::PI / 2.0).scaled(Vector3(2, 2, 2)), Vector3(3, 0, 4));
	CHECK(blend(from, to, 0.0f).is_equal_approx(from));
	CHECK(blend(from, to, 1.0f).is_equal_approx(to));
	CHECK(blend(from, to, 0.5f).origin.is_equal_approx(Vector3(2, 0, 2)));
	const Transform3D turned(Basis(Vector3(0, 1, 0), Math::PI / 2.0), Vector3());
	CHECK_MESSAGE(blend(Transform3D(), turned, 0.5f).basis.is_equal_approx(Basis(Vector3(0, 1, 0), Math::PI / 4.0)), "It keeps its size.");
	CHECK(blend(from, to, 0.25f).basis.get_column(1).is_equal_approx(Vector3(0, 1.25, 0)));

	const Transform3D about(Basis(Vector3(0, 1, 0), Math::PI), Vector3(2, 0, 0));
	CHECK_MESSAGE(Math::abs(blend(Transform3D(), about, 0.5f).basis.determinant()) == doctest::Approx(1.0), "Half a turn doesn't flatten it.");

	const Transform3D hidden(Basis::from_scale(Vector3()), Vector3(9, 9, 9));
	CHECK_MESSAGE(blend(hidden, to, 0.1f).is_equal_approx(to), "Shown: it doesn't come from where it was hidden.");
	CHECK_MESSAGE(blend(from, hidden, 0.1f).is_equal_approx(hidden), "Hidden at once.");
}

TEST_CASE("[MultiMeshPoseSchedule] The box of a step holds the figure all the way") {
	const AABB bounds(Vector3(-0.5, 0, -0.3), Vector3(1.4, 2, 1));
	const Transform3D from(Basis(Vector3(0, 1, 0), 0.2f), Vector3(1, 0, 0));
	for (const Transform3D &to : {
				 Transform3D(Basis(Vector3(0, 1, 0), 1.9f), Vector3(1, 0, 0)),
				 Transform3D(Basis(Vector3(1, 1, 0).normalized(), -2.4f).scaled(Vector3(1.5, 1.5, 1.5)), Vector3(3, 1, -2)),
				 Transform3D(Basis(Vector3(0, 1, 0), 0.2f + Math::PI), Vector3(1, 0, 2)),
				 Transform3D(Basis::from_scale(Vector3()), Vector3(4, 0, 0)) }) {
		const AABB box = MultiMeshPoseSchedule::blend_bounds(make_rows(from).ptr(), make_rows(to).ptr(), bounds).grow(1e-4);
		for (int i = 0; i <= 100; i++) {
			const Transform3D drawn = blend(from, to, i * 0.01f);
			for (int e = 0; e < 8; e++) {
				CHECK(box.has_point(drawn.xform(bounds.get_endpoint(e))));
			}
		}
	}
}

TEST_CASE("[MultiMeshPoseSchedule] Between two steps a figure is posed as often as its way shows") {
	const AABB bounds(Vector3(-0.5, 0, -0.5), Vector3(1, 2, 1));
	Crowd crowd;
	crowd.add(Vector3(0, -1, -60), 0.0f);
	crowd.start();
	crowd.schedule.set_views({ Crowd::view() }, 1.0f);
	crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);

	// 1 m and a quarter turn a step, 40 frames each: 8 pixels to a metre there.
	Transform3D now(Basis(), Vector3(0, -1, -60));
	Transform3D posed = now;
	Transform3D drawn;
	int poses = 0;
	float worst = 0.0f;
	for (int step = 0; step < 6; step++) {
		const Transform3D last = now;
		now = Transform3D(now.basis.rotated(Vector3(0, 1, 0), Math::PI / 2.0), now.origin + Vector3(1, 0, 0));
		const Vector<float> rows = make_rows(now);
		memcpy(crowd.instances.ptrw(), rows.ptr(), 12 * sizeof(float));
		crowd.schedule.set_instances(crowd.instances, make_rows(last));
		for (int f = 0; f < 40; f++) {
			crowd.schedule.set_fraction(f / 40.0f);
			crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
			drawn = blend(last, now, f / 40.0f);
			if (!crowd.poses.is_empty()) {
				posed = drawn;
				poses++;
			}
			for (int e = 0; e < 8; e++) {
				const Vector3 a = posed.xform(bounds.get_endpoint(e));
				const Vector3 b = drawn.xform(bounds.get_endpoint(e));
				worst = MAX(worst, float((Vector2(a.x, a.y) / a.z).distance_to(Vector2(b.x, b.y) / b.z)) * 500.0f);
			}
		}
	}
	CHECK(worst <= 1.0f);
	CHECK(poses > 6 * 8);
	CHECK(poses < 6 * 40);

	// It stands: nothing to pose once its last way is done.
	crowd.schedule.set_instances(crowd.instances, make_rows(now));
	crowd.schedule.set_fraction(1.0f);
	crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
	crowd.schedule.set_fraction(0.3f);
	crowd.schedule.select(0.0, 1, false, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.is_empty());
}

TEST_CASE("[MultiMeshPoseSchedule] With two halves a pose not renewed is copied once") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, -100));
	crowd.start();
	crowd.schedule.set_views({ Crowd::view() }, 1.0f);
	crowd.schedule.select(0.0, 1, true, UINT32_MAX, crowd.poses);
	REQUIRE(crowd.poses.size() == 1);
	CHECK(crowd.poses[0] == 0);
	crowd.schedule.select(0.01, 2, true, UINT32_MAX, crowd.poses);
	REQUIRE(crowd.poses.size() == 1);
	CHECK(crowd.poses[0] == MultiMeshPoseSchedule::COPY_FLAG);
	crowd.schedule.select(0.02, 3, true, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.is_empty());

	// Not drawn for a while: posed when it is again, moved or not.
	crowd.schedule.select(0.02, 4, true, 0, crowd.poses);
	CHECK(crowd.poses.is_empty());
	crowd.schedule.select(0.02, 5, true, UINT32_MAX, crowd.poses);
	REQUIRE(crowd.poses.size() == 1);
	CHECK(crowd.poses[0] == 0);

	crowd.schedule.invalidate();
	crowd.schedule.select(0.02, 6, true, UINT32_MAX, crowd.poses);
	REQUIRE(crowd.poses.size() == 1);
	CHECK(crowd.poses[0] == 0);
}

} // namespace TestMultiMeshPoseSchedule
