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

// One bone that goes back and forth along X, 0.1 m a frame at 10 frames a second: 1 m/s. A 2 m tall figure.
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
			v.planes[v.plane_count++] = plane;
		}
		return v;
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
	CHECK(crowd.schedule.get_clip_speed(0) == doctest::Approx(1.0f));
	LocalVector<AABB> boxes;
	boxes.push_back(AABB(Vector3(), Vector3(-1, -1, -1))); // Skins nothing.
	crowd.schedule.measure(boxes);
	CHECK(crowd.schedule.get_clip_speed(0) == 0.0f);
}

TEST_CASE("[MultiMeshPoseSchedule] Figures are posed as often as their motion shows") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, -5)); // 1 m/s at 5 m: over a pixel a frame.
	crowd.add(Vector3(0, -1, -100)); // 5 pixels a second.
	crowd.add(Vector3(0, -1, -100), 0.0f); // Stands still.
	crowd.start();
	crowd.schedule.set_views({ Crowd::view() }, 1.0f);
	CHECK(crowd.count(0, 60) == 60);
	const int far = crowd.count(1, 60);
	CHECK(far >= 4);
	CHECK(far <= 8);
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
	turned.plane_count = 0;
	crowd.schedule.set_views({ turned }, 1.0f);
	crowd.schedule.select(3.0, ++crowd.frame, false, UINT32_MAX, crowd.poses);
	CHECK(crowd.poses.size() == 1);
}

TEST_CASE("[MultiMeshPoseSchedule] Out of sight with a shadow in view is posed as if seen") {
	Crowd crowd;
	crowd.add(Vector3(0, -1, 5));
	crowd.start();
	MultiMeshPoseSchedule::View view = Crowd::view();
	view.light_count = 1;
	view.lights[0].directional = true;
	SUBCASE("The sun shines into the view") {
		view.lights[0].vector = Vector3(0, -1, -1).normalized();
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 60);
	}
	SUBCASE("The sun shines away from it") {
		view.lights[0].vector = Vector3(0, -0.2, 1).normalized();
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 15);
	}
	SUBCASE("A lamp behind it") {
		view.lights[0].directional = false;
		view.lights[0].vector = Vector3(0, 2, 12);
		view.lights[0].range = 30.0f;
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 60);
	}
	SUBCASE("A lamp out of its reach") {
		view.lights[0].directional = false;
		view.lights[0].vector = Vector3(0, 2, 12);
		view.lights[0].range = 3.0f;
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 15);
	}
	SUBCASE("A lamp in the view shines it away") {
		view.lights[0].directional = false;
		view.lights[0].vector = Vector3(0, 0, -5);
		view.lights[0].range = 30.0f;
		crowd.schedule.set_views({ view }, 1.0f);
		CHECK(crowd.count(0, 60) == 15);
	}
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
