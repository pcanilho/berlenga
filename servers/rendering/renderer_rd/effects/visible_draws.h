/**************************************************************************/
/*  visible_draws.h                                                       */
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

#include "core/math/projection.h"
#include "core/templates/local_vector.h"
#include "servers/rendering/renderer_rd/pipeline_deferred_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/visible_draws.glsl.gen.h"

namespace RendererRD {

// GPU work for textures that only the pixels inside a world box read (the water's caustics map, the waves of a sea that
// rests), done when a pixel of the camera being drawn does see into the box. After the opaque pass, a compute pass tests each pixel's segment from
// the near plane to the opaque depth against the boxes and writes indirect arguments: none for a box the scene hides.
// The test and the work belong to the frame that reads the texture, so nothing shows a stale one. Whoever asks can also
// be told, some frames later, that its box was seen: to choose what to do next, never for the frame drawn. Same principle as marking a virtual shadow map's pages from the depth buffer (Unreal Engine 5).
// Render thread only. Forward+ calls process(); get_singleton() is null with the other renderers.
class VisibleDraws {
	static VisibleDraws *singleton;

	static constexpr uint32_t MAX_ITEMS = 64;
	static constexpr uint32_t MAX_SURFACES = 192; // of one view, their slots after the items'
	static constexpr uint32_t MAX_SLOTS = MAX_ITEMS + MAX_SURFACES; // as in visible_draws.glsl

	enum ShaderMode {
		MODE_TEST,
		MODE_ARGS,
		MODE_MAX,
	};

	enum Flags {
		FLAG_ASSUME_VISIBLE = 1, // no depth to test against
	};

	struct PushConstant {
		float inv_projection[16]; // clip to world, about the camera
		int32_t origin[2];
		int32_t size[2];
		uint32_t item_count;
		uint32_t flags;
		uint32_t pad[2];
	};
	static_assert(sizeof(PushConstant) == 96);

	static constexpr uint32_t ARGS_SPLIT = 4; // the first indirect call's arguments, then the second's
	static constexpr uint32_t ARGS_MAX = 9;

	struct GPUItem {
		float box_min[3]; // about the camera
		uint32_t slot;
		float box_max[3];
		uint32_t serial;
		uint32_t args[ARGS_MAX];
		uint32_t pad[3];
	};
	static_assert(sizeof(GPUItem) == 80);

	// One per slot in the state buffer, as in visible_draws.glsl.
	struct GPUSlot {
		uint32_t visible;
		uint32_t drawn_serial;
		uint32_t seen_serial;
		uint32_t args[ARGS_MAX];
		uint32_t pad[4];
	};
	static_assert(sizeof(GPUSlot) == 64);

	enum Kind {
		KIND_DISPATCH, // before the draws of the same view, which may read what it writes
		KIND_DRAW,
		KIND_WATCH, // nothing to do, only to be told
	};

	struct Item {
		const void *owner = nullptr;
		Kind kind = KIND_DRAW;
		Callable work;
		Callable seen;
		RID scenario;
		AABB box;
		uint32_t serial = 0;
		uint32_t first_serial = 0; // of this owner's requests
		uint32_t reported_serial = 0; // the newest one it was told about
		uint32_t args[ARGS_MAX] = {};
	};

	// A surface's own draw in the view that is processed next.
	struct Surface {
		AABB box;
		uint32_t count = 0; // indices, or vertices when not indexed
		bool indexed = false;
	};

	Item items[MAX_ITEMS];
	LocalVector<Surface> surfaces;
	uint64_t surfaces_frame = 0;
	uint32_t item_count = 0;
	uint32_t last_serial = 0;

	VisibleDrawsShaderRD shader;
	RID shader_version;
	PipelineDeferredRD pipelines[MODE_MAX];
	RID state_buffer;
	RID items_buffer;

	Item *_request(const void *p_owner, Kind p_kind, RID p_scenario, const AABB &p_box, const Callable &p_work, const Callable &p_seen);
	void _create_buffers();
	void _run(GPUItem *p_items, uint32_t p_count, PushConstant &r_push, RID p_depth);
	static void _state_read(const PackedByteArray &p_state);
	static void _surfaces_read(const PackedByteArray &p_state, uint32_t p_count, uint64_t p_asked, const PackedStringArray &p_boxes);

public:
	static VisibleDraws *get_singleton() { return singleton; }

	// p_owner's texture is out of date: draw it in the next view that sees into p_box (world space). Replaces the owner's
	// earlier request. p_draw(RID args, uint32_t clear_offset, uint32_t draw_offset) makes two indirect draws: three
	// vertices, not indexed, to clear, then p_index_count indices. Both come out empty when nothing sees the box, so
	// the target is loaded, not cleared. False when every slot is taken: the caller draws by itself.
	bool request(const void *p_owner, const Callable &p_draw, RID p_scenario, const AABB &p_box, uint32_t p_index_count, uint32_t p_instance_count);
	// The same for compute: p_dispatch(RID args, uint32_t first_offset, uint32_t second_offset) makes indirect dispatches
	// of p_first and p_second groups, each as often as it likes. Traced views count as seeing every box: their rays go
	// anywhere (process_traced()). p_seen(), optional, is called a few frames after a view saw the box.
	bool request_dispatch(const void *p_owner, const Callable &p_dispatch, RID p_scenario, const AABB &p_box, const Vector3i &p_first, const Vector3i &p_second, const Callable &p_seen = Callable());
	// Only tells: asked for every frame it matters in.
	bool watch(const void *p_owner, RID p_scenario, const AABB &p_box, const Callable &p_seen);
	void remove(const void *p_owner);
	// A surface the view processed next draws once, with p_count indices (or vertices): the offset of its indirect draw's
	// arguments in get_args_buffer(), which come out empty when no pixel sees into p_box. For that view's passes after
	// process() only. 0 when every slot is taken: the caller draws by itself.
	uint32_t add_surface(const AABB &p_box, uint32_t p_count, bool p_indexed);
	RID get_args_buffer();

	// Whether anything waits in p_scenario.
	bool has_requests(RID p_scenario) const;
	// Before a view's acceleration structure takes the scene in: the dispatches, and the watchers are told.
	void process_traced(RID p_scenario);
	// p_projection is the one the depth was drawn with, corrected for depth and jitter. Without p_depth every box in the
	// view counts as seen.
	void process(RID p_scenario, const Transform3D &p_camera, const Projection &p_cull_projection, const Projection &p_projection, RID p_depth, const Rect2i &p_region);

	VisibleDraws();
	~VisibleDraws();
};

} // namespace RendererRD
