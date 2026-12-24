/**************************************************************************/
/*  render_raytracing_visibility.h                                        */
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

#pragma once

#include "core/math/aabb.h"
#include "core/math/transform_3d.h"
#include "servers/rendering/rendering_server_enums.h"

struct RTSchedulerFrameContext {
	uint64_t frame = 0;
	uint32_t viewport_id = 0;
	Transform3D camera;
	Transform3D prev_camera;
	// Pixels a metre covers one metre from the camera (at any distance when orthogonal); 0: unknown.
	float pixels_per_metre = 0.0f;
	bool orthogonal = false;
	float delta = 1.0f / 60.0f; // Seconds.
};

struct RTSchedulerItem {
	uint32_t slot = 0;
	uint8_t gen = 1; // Bumped when the slot gets a new owner, never 0.
	bool needs_build = false;
	bool in_frustum = false;
	RSE::RTBlasUpdate blas_update = RSE::RT_BLAS_UPDATE_AUTO;
	AABB aabb;
	uint32_t triangle_count = 0;
	// Updated every frame outside the budgets: its BLAS is rebuilt every frame anyway (a cluster BLAS, RTClusters) or
	// its geometry is made anew each frame (a dice mesh).
	bool every_frame = false;
	// Nonzero: items of one group are updated or held together, under their summed triangles (the surfaces of one
	// assembly, whose parts must not lag the owner records they follow). The id only has to be unique per frame.
	uint32_t group = 0;
	// A particle system: unless its BLAS update mode is REFIT it is rebuilt every frame, outside the budgets, as cluster
	// BLASes are (rt_particles_rebuild_every_frame()). Its particles are born, die and travel anywhere each frame, so a
	// refit tree, which keeps the topology and dead slots of its last build, traces them badly or not at all (NVIDIA's
	// RTX best practices: rebuild particle BLASes rather than refit, with dead particles left out; issue #642).
	bool particles = false;
	// How far its points have moved in all, in metres (RenderingServer::instance_geometry_set_rt_travel()); negative:
	// unknown. Set by geometry a simulation places, whose mesh without a capture is no stand-in: what it needs built is
	// built whatever the budgets hold.
	double travel = -1.0;
};

// Whether a particle item is rebuilt every frame: then its dead particles can be inactive primitives (NaN), which a
// build leaves out of the tree, as the Vulkan spec keeps them inactive only through updates, never needed here.
constexpr bool rt_particles_rebuild_every_frame(bool p_particles, RSE::RTBlasUpdate p_blas_update) {
	return p_particles && p_blas_update != RSE::RT_BLAS_UPDATE_REFIT;
}

// Where a particle system's dead particles go in this frame's build: NaN, inactive primitives left out of the tree, when
// it is rebuilt every frame. Otherwise p_collapsed, a point no ray hits (degenerate triangles, which refits and drivers
// that mishandle inactive primitives take: RD::DriverWorkarounds::avoid_inactive_primitives).
inline Vector3 rt_particles_dead_position(bool p_rebuilt_every_frame, bool p_avoid_inactive, const Vector3 &p_collapsed) {
	return p_rebuilt_every_frame && !p_avoid_inactive ? Vector3(NAN, NAN, NAN) : p_collapsed;
}

constexpr RSE::RTBlasUpdate rt_resolve_blas_update(RSE::RTBlasUpdate p_instance, RSE::RTBlasUpdate p_shader) {
	return p_instance != RSE::RT_BLAS_UPDATE_AUTO ? p_instance : p_shader;
}

// What a view's trace costs a sample depends on: the scene in its TLAS and where the camera looks from.
struct RTTraceContent {
	uint64_t primitives = 0;
	uint32_t instances = 0;
	Transform3D camera;
	bool valid = false;
};

// Whether a view's traced content changed so much since its last trace that a cost measured before says nothing about
// the next one: a scene swapped for another (instances or primitives by a quarter, either way: the new scene can be
// smaller and dearer), or a camera cut (a jump no moving camera makes in one frame, or a turn past 45 degrees).
inline bool rt_trace_content_changed(const RTTraceContent &p_last, const RTTraceContent &p_now) {
	if (!p_last.valid) {
		return true;
	}
	const auto differs = [](uint64_t p_a, uint64_t p_b, uint64_t p_slack) {
		const uint64_t low = MIN(p_a, p_b);
		return MAX(p_a, p_b) > low + low / 4 + p_slack;
	};
	constexpr real_t CUT_DISTANCE = 5.0; // Metres in one frame: 300 m/s at 60 fps.
	constexpr real_t CUT_COS = 0.7071;
	return differs(p_last.primitives, p_now.primitives, 1024) || differs(p_last.instances, p_now.instances, 64) ||
			p_last.camera.origin.distance_squared_to(p_now.camera.origin) > CUT_DISTANCE * CUT_DISTANCE ||
			p_last.camera.basis.get_column(2).normalized().dot(p_now.camera.basis.get_column(2).normalized()) < CUT_COS;
}

// Items are keyed by (slot, gen); estimators keep no per-item registration.
class RTVisibilityEstimator {
public:
	virtual ~RTVisibilityEstimator() = default;

	virtual void begin_frame(const RTSchedulerFrameContext &p_frame) = 0;
	// Returns 0..1, higher is updated first.
	virtual float get_visibility(const RTSchedulerItem &p_item) const = 0;
	virtual bool should_hold(const RTSchedulerItem &p_item) const { return false; }
	virtual bool wants_feedback() const { return false; }
	virtual void record_gpu_work(uint32_t p_viewport_id) {}
	virtual void viewport_freed(uint32_t p_viewport_id) {}
};

class RTCpuVisibilityEstimator : public RTVisibilityEstimator {
	Vector3 camera_position;
	float offscreen_weight = 0.25f;

public:
	void set_offscreen_weight(float p_weight) { offscreen_weight = p_weight; }
	float get_offscreen_weight() const { return offscreen_weight; }

	virtual void begin_frame(const RTSchedulerFrameContext &p_frame) override { camera_position = p_frame.camera.origin; }

	// Squared apparent size (r / max(d, r))^2, weighted down outside the frustum.
	virtual float get_visibility(const RTSchedulerItem &p_item) const override {
		const real_t radius = p_item.aabb.size.length() * 0.5f;
		if (radius <= 0) {
			return 0.0f;
		}
		const real_t distance = MAX(camera_position.distance_to(p_item.aabb.get_center()), radius);
		const real_t ratio = radius / distance;
		return float(ratio * ratio) * (p_item.in_frustum ? 1.0f : offscreen_weight);
	}
};
