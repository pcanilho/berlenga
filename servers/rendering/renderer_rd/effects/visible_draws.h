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

// Draws into textures that only the pixels inside a world box read (the water's caustics map), made when a pixel of
// the camera being drawn does see into the box. After the opaque pass, a compute pass tests each pixel's segment from
// the near plane to the opaque depth against the boxes and writes indirect arguments: no instances for a box the scene
// hides. The test and the draw belong to the frame that reads the texture, so nothing shows a stale one and nothing is
// read back. Same principle as marking a virtual shadow map's pages from the depth buffer (Unreal Engine 5).
// Render thread only. Forward+ calls process(); get_singleton() is null with the other renderers.
class VisibleDraws {
	static VisibleDraws *singleton;

	static constexpr uint32_t MAX_ITEMS = 64;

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

	struct GPUItem {
		float box_min[3]; // about the camera
		uint32_t slot;
		float box_max[3];
		uint32_t serial;
		uint32_t index_count;
		uint32_t instance_count;
		uint32_t pad[2];
	};
	static_assert(sizeof(GPUItem) == 48);

	// One per slot in the state buffer, as in visible_draws.glsl.
	struct GPUSlot {
		uint32_t visible;
		uint32_t drawn_serial;
		uint32_t clear_args[4];
		uint32_t draw_args[5];
		uint32_t pad[5];
	};
	static_assert(sizeof(GPUSlot) == 64);

	struct Item {
		const void *owner = nullptr;
		Callable draw;
		RID scenario;
		AABB box;
		uint32_t serial = 0;
		uint32_t index_count = 0;
		uint32_t instance_count = 0;
	};

	Item items[MAX_ITEMS];
	uint32_t item_count = 0;
	uint32_t last_serial = 0;

	VisibleDrawsShaderRD shader;
	RID shader_version;
	PipelineDeferredRD pipelines[MODE_MAX];
	RID state_buffer;
	RID items_buffer;

public:
	static VisibleDraws *get_singleton() { return singleton; }

	// p_owner's texture is out of date: draw it in the next view that sees into p_box (world space). Replaces the owner's
	// earlier request. p_draw(RID args, uint32_t clear_offset, uint32_t draw_offset) makes two indirect draws: three
	// vertices, not indexed, to clear, then p_index_count indices. Both come out empty when nothing sees the box, so
	// the target is loaded, not cleared. False when every slot is taken: the caller draws by itself.
	bool request(const void *p_owner, const Callable &p_draw, RID p_scenario, const AABB &p_box, uint32_t p_index_count, uint32_t p_instance_count);
	void remove(const void *p_owner);

	// Whether anything waits in p_scenario.
	bool has_requests(RID p_scenario) const;
	// p_projection is the one the depth was drawn with, corrected for depth and jitter. Without p_depth every box in the
	// view counts as seen.
	void process(RID p_scenario, const Transform3D &p_camera, const Projection &p_cull_projection, const Projection &p_projection, RID p_depth, const Rect2i &p_region);

	VisibleDraws();
	~VisibleDraws();
};

} // namespace RendererRD
