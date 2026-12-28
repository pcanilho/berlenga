/**************************************************************************/
/*  frame_cpu_stats.h                                                     */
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

#include "core/object/object_id.h"
#include "core/string/ustring.h"
#include "core/typedefs.h"

#include <atomic>
#include <cstdint>

// Frame CPU split (BERLENGA_FRAME_CPU_STATS=N): every N drawn frames, one FRAME_CPU line with the mean and worst
// CPU time of each part of a main loop iteration, and FRAME_CPU_SETUP / FRAME_CPU_DIRTY lines that split the
// rendering server's frame setup (RenderingServer.get_frame_setup_time_cpu()) into its steps, with what made
// instances and resources dirty. Off (the default) costs one branch per scope.
//
// BERLENGA_FRAME_CPU_LONG_MS=N (with it or alone): one FRAME_CPU_LONG line for every frame whose main loop work takes
// N ms or more, with that frame's own parts, counts and costliest nodes and passes.
//
// Why: REALTIME_CPU's process_ms is the longest iteration of each second including RenderingServer::draw and the
// frame pacing fence wait (Safe thread model), so it says neither where the CPU goes nor whether the frame waits on
// the GPU. This line does: "wait" parts are fence waits, every other part is CPU work on its thread.
class FrameCpuStats {
public:
	enum Part {
		// Main loop iteration (main thread).
		MAIN_PHYSICS, // all physics steps of the iteration (scripts, nodes, physics servers)
		MAIN_PROCESS, // process step: scripts and nodes, message queue, navigation
		MAIN_PROCESS_SERVER, // of which: time inside outermost server calls (needs BERLENGA_SLOW_TICK_MS too)
		MAIN_RS_SYNC, // RenderingServer::sync
		MAIN_RS_DRAW, // RenderingServer::draw (in the Safe model, the whole render frame below)
		MAIN_OTHER, // audio, script frame hooks, GDExtension frame
		// RenderingServer::_draw (render thread; the main thread in the Safe model).
		DRAW_BEGIN_FRAME, // rasterizer->begin_frame (meshlets, cluster builds, residency)
		DRAW_SETUP, // = RenderingServer.get_frame_setup_time_cpu()
		DRAW_PARTICLES, // particles_storage->update_particles
		DRAW_PROBES,
		DRAW_VIEWPORTS, // every viewport's culling, lists and command recording (PT TLAS fill included)
		DRAW_CANVAS_RENDER,
		DRAW_END_FRAME, // RD swap_buffers: end, submit, present, then the next frame's begin
		DRAW_END_FRAME_WAIT, // of which: the frame pacing fence wait (GPU still on an older frame)
		DRAW_NOTIFIERS, // visibility notifiers
		DRAW_POST_STEPS, // frame drawn callbacks, profile readback
		RENDER_QUEUE, // the render thread's queued server calls, _draw left out (Separate thread model)
		// Frame setup (RendererSceneCull::update and canvas update).
		SETUP_INDEXERS, // BVH incremental optimisation
		SETUP_SCENE_RENDER, // dirty skies, fog settings
		SETUP_DIRTY_INSTANCES, // _update_dirty_instance for every queued instance
		SETUP_PAIRING, // then pairing them with the lights, probes and decals they meet
		SETUP_RES_GLOBALS, // global shader uniforms
		SETUP_RES_MATERIALS, // queued material updates
		SETUP_RES_MULTIMESHES, // dirty MultiMesh uploads and AABB rebuilds
		SETUP_RES_SKELETONS,
		SETUP_RES_ATLASES, // decal and area light atlases
		SETUP_PARTS_REFRESH, // MultiMesh mesh parts refresh
		SETUP_PARTICLE_COLLIDERS,
		SETUP_CANVAS,
		// Shadow maps on the render thread, after the scene cull listed their casters (part of DRAW_VIEWPORTS).
		SHADOW_LIST, // each view's surfaces listed, with their levels of detail
		SHADOW_SORT,
		SHADOW_INSTANCES, // instance data written, equal neighbours joined into instanced draws
		SHADOW_SETS, // cull jobs sent, instance buffers flushed, a uniform set per pass
		SHADOW_RECORD, // draws recorded into the RenderingDevice's lists
		PART_MAX,
	};

	enum Count {
		DIRTY_INSTANCES, // instances processed by update_dirty_instances
		DIRTY_PAIR_CHANGES, // pairs won and lost
		DIRTY_AABB, // of which with an AABB update
		DIRTY_DEPENDENCIES, // of which with a dependency (materials, mesh) update
		DIRTY_SET_TRANSFORM, // instance_set_transform calls that changed the transform
		DIRTY_SET_TRANSFORM_SAME, // instance_set_transform calls with the same transform (no-op)
		DIRTY_DEPENDENCY_NOTIFY, // dependency changed notifications that queued an instance
		MATERIALS_UPDATED,
		MATERIAL_SETS_MADE, // of which made their uniform set again (every instance drawn with it re-caches)
		MATERIAL_PARAM_SET, // material_set_param calls that changed the value
		MATERIAL_PARAM_SAME, // material_set_param calls with the value it had
		MULTIMESHES_UPLOADED,
		MULTIMESH_UPLOAD_KB,
		MULTIMESH_AABB_REBUILDS,
		MULTIMESH_AABB_INSTANCES, // instances read by those rebuilds
		SKELETONS_UPDATED,
		SHADOW_PASSES, // render passes of shadow maps
		SHADOW_ELEMENTS, // surfaces listed in them, one per view each is in
		SHADOW_DRAWS, // draws they were joined into
		COUNT_MAX,
	};

	// Dirty instance cost by base type (RSE::InstanceType values up to this many).
	static constexpr int BASE_TYPES = 16;
	static constexpr int TOP_OBJECTS = 8;

	static inline int interval = 0; // frames per report, 0 = none
	static inline uint64_t long_usec = 0; // a frame at least this long gets a FRAME_CPU_LONG line of its own, 0 = none
	static inline bool active = false; // either of them
	static inline bool initialized = false;

	static void init_from_environment();
	static _FORCE_INLINE_ bool enabled() { return active; }

	static void add(Part p_part, uint64_t p_usec);
	// The render thread ran its queue for p_usec, _draw() included: RENDER_QUEUE gets what was not in draw_usec.
	static void queue_run(uint64_t p_usec);
	static inline std::atomic<uint64_t> draw_usec{ 0 }; // _draw() since the last queue_run()
	static void count(Count p_count, uint64_t p_n = 1);
	// One processed dirty instance: its base type, CPU time and owner (the node that made it, 0 if none).
	static void dirty_instance(int p_base_type, uint64_t p_usec, ObjectID p_owner);
	// One node's step in the frame (its internal and own notification): the FRAME_CPU_NODES line names the costliest.
	static void node_step(ObjectID p_node, bool p_physics, uint64_t p_usec);
	// One material update: its shader (path, or the head of its code) and CPU time.
	static void material_update(const String &p_shader, uint64_t p_usec);
	// One material_set_param call that queued an update: the parameter, and whether its value is the one it had.
	static void material_param(const String &p_param, bool p_same);
	// p_materials materials queued at once: a global texture that changed, or an erased uniform set.
	static void material_requeue(const String &p_cause, uint32_t p_materials);
	// The render thread starts p_name (every RENDER_TIMESTAMP, and the RenderingDevice's end of frame): the CPU time until
	// the next call is its own. No GPU timestamp is taken, so passes stay on the queues they run on. Empty: none runs.
	static void pass(const String &p_name);
	// Name of a base type for the report (set by the rendering server; servers live above core).
	static inline const char *(*base_type_name)(int p_type) = nullptr;
	// Name of an owner for the report, called on the main thread only.
	static inline String (*owner_name)(ObjectID p_id) = nullptr;

	// End of a main loop iteration (main thread): closes the frame, prints every interval frames.
	static void end_frame();

private:
	struct Acc {
		std::atomic<uint64_t> frame_usec{ 0 }; // this frame
		uint64_t sum = 0; // closed frames in this report
		uint64_t max = 0;
	};
	static Acc parts[PART_MAX];
	static std::atomic<uint64_t> frame_counts[COUNT_MAX];
	static uint64_t count_sums[COUNT_MAX];
	static std::atomic<uint64_t> type_usec[BASE_TYPES];
	static std::atomic<uint64_t> type_count[BASE_TYPES];
	static int frames;

	static void report_long_frame(const uint64_t *p_usec, const uint64_t *p_counts);
};

class FrameCpuScope {
	FrameCpuStats::Part part;
	uint64_t begin = 0;

public:
	explicit FrameCpuScope(FrameCpuStats::Part p_part);
	~FrameCpuScope();
};

#define FRAME_CPU_SCOPE(m_part) FrameCpuScope _frame_cpu_scope_##m_part(FrameCpuStats::m_part)
