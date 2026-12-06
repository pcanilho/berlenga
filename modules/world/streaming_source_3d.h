/**************************************************************************/
/*  streaming_source_3d.h                                                 */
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

#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"

// One viewer as plain data, in the reading system's space (docs/ideas/world-links.md, "Streaming sources").
struct StreamingView {
	Vector3 from; // the viewer
	Vector3 to; // where it will be in lead_time (from + velocity x lead); from when still
	real_t reach = 0.0; // m: the source's radius, or the system's own range times range_scale
	uint8_t priority = 128; // 0 highest, 255 lowest (Unreal's EStreamingSourcePriority values)
	real_t scale = 1.0; // reach = a system's own range x scale; 0 when the source gives its own radius (reach as is)
	ObjectID source; // the StreamingSource3D; null for the system's own default viewer

	real_t distance_to(const Vector3 &p_point) const;
	real_t distance_xz(const Vector2 &p_point) const;
	real_t distance_xz(const Rect2 &p_rect) const;
};

// The viewers one system streams round, read once per update on the main thread and safe to copy to workers. A
// system keeps what lies within reach of any view (the union) and loads the nearest, highest priority first.
struct StreamingViews {
	LocalVector<StreamingView> views;

	// The enabled StreamingSource3D nodes that drive p_system, plus the system's own default viewer p_default (its
	// follow target, else the view camera; none when null) at p_own_range. p_to_local brings them into the
	// system's space (the inverse of its global transform), scale ignored.
	void read(uint32_t p_system, real_t p_own_range, const Node3D *p_default, const Transform3D &p_to_local = Transform3D());
	bool is_empty() const { return views.is_empty(); }

	// How far past the nearest view's reach a point or ground rect lies: <= 0 inside some view. r_view: that view.
	real_t margin(const Vector3 &p_point, int *r_view = nullptr) const;
	real_t margin_xz(const Vector2 &p_point, int *r_view = nullptr) const;
	real_t margin_xz(const Rect2 &p_rect, int *r_view = nullptr) const;
	// The plain distance to the nearest view, for LOD: the finest any viewer needs.
	real_t distance(const Vector3 &p_point) const;
	real_t distance_xz(const Rect2 &p_rect) const;
	// The load order of a ground rect, lower first: the best priority among the views that reach it, then the
	// share of that view's reach (Unreal sorts by priority, then distance). INF when no view reaches it.
	real_t order_xz(const Rect2 &p_rect) const;
};

// A streaming source (after Unreal World Partition's streaming sources): a point that the streaming systems load
// round, besides the view camera. The terrain's chunks and collision, the plants', grass and rock tiles and the
// PhysX statics are kept resident within reach of any source, so a second camera, a preloaded fast-travel
// destination or a vehicle out of view finds its ground there. radius 0 takes each system's own range times
// range_scale; priority orders the loading (0 first). With lead_time, the reach stretches ahead along the source's
// velocity, so fast travel loads before it arrives.
class StreamingSource3D : public Node3D {
	GDCLASS(StreamingSource3D, Node3D);

public:
	enum System {
		SYSTEM_TERRAIN = 1, // chunk heights and LOD
		SYSTEM_TERRAIN_COLLISION = 2,
		SYSTEM_VEGETATION = 4,
		SYSTEM_GRASS = 8,
		SYSTEM_ROCKS = 16,
		SYSTEM_PHYSX = 32, // the order PhysX adds streamed statics in
		SYSTEM_CELLS = 64, // WorldPartition3D: placed actors loaded by cell
		SYSTEM_ALL = 127,
	};

private:
	bool enabled = true;
	real_t radius = 0.0;
	real_t range_scale = 1.0;
	int priority = 128;
	uint32_t systems = SYSTEM_ALL;
	real_t lead_time = 0.0;
	Vector3 last_position;
	uint64_t last_frame = 0;
	Vector3 velocity;

	static LocalVector<StreamingSource3D *> registry;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	static void read_all(uint32_t p_system, real_t p_own_range, const Transform3D &p_to_local, LocalVector<StreamingView> &r_views);
	static int get_source_count() { return registry.size(); }
	// Scripts and benches: the views one system would read, as dictionaries (from, to, reach, priority).
	static Array get_views(uint32_t p_system, real_t p_own_range, Node3D *p_default);

	void set_enabled(bool p_enabled) { enabled = p_enabled; }
	bool is_enabled() const { return enabled; }
	void set_radius(real_t p_radius) { radius = MAX(p_radius, real_t(0.0)); }
	real_t get_radius() const { return radius; }
	void set_range_scale(real_t p_scale) { range_scale = MAX(p_scale, real_t(0.0)); }
	real_t get_range_scale() const { return range_scale; }
	void set_priority(int p_priority) { priority = CLAMP(p_priority, 0, 255); }
	int get_priority() const { return priority; }
	void set_systems(uint32_t p_systems) { systems = p_systems; }
	uint32_t get_systems() const { return systems; }
	void set_lead_time(real_t p_seconds) { lead_time = MAX(p_seconds, real_t(0.0)); }
	real_t get_lead_time() const { return lead_time; }
	Vector3 get_streaming_velocity() const { return velocity; }

	StreamingSource3D();
};

VARIANT_BITFIELD_CAST(StreamingSource3D::System);
