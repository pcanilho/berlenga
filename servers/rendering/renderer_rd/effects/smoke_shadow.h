/**************************************************************************/
/*  smoke_shadow.h                                                        */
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

#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/smoke_shadow.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/storage/utilities.h"

namespace RendererRD {

// The transmittance (smoke) shadow of the first shadowed directional light (docs/ideas/smoke-shadows-six-way.md):
// every frame it is on, the particle smoke casters are splatted as Gaussians into a light-space map around the
// camera, which the Forward+ and Mobile scene shaders read through LightStorage::SmokeShadow
// (smoke_shadow_inc.glsl). Settings: rendering/lights_and_shadows/smoke_shadows/*.
class SmokeShadow {
public:
	enum Mode {
		MODE_DISABLED,
		MODE_ONE_LAYER, // (t, t z, -, 1 - front): a Beer shadow map, one even layer per texel
		MODE_FOURIER, // Fourier opacity mapping, three terms (Jansen and Bavoil 2010)
	};

private:
	enum ShaderVariant {
		VARIANT_ONE_LAYER,
		VARIANT_FOURIER,
		VARIANT_LAMP, // One layer, stereographic, for an omni or spot light.
		VARIANT_MAX,
	};

	struct PushConstant {
		float to_map_u[4];
		float to_map_v[4];
		float to_map_w[4];
		uint32_t stride;
		uint32_t color_offset;
		uint32_t base_instance;
		uint32_t flags;
		float radius_uv;
		float radius_depth;
		float density;
		float pad;
	};
	static_assert(sizeof(PushConstant) == 80);

	struct LampPushConstant {
		float to_lamp[3][4]; // Caster local to lamp space, rows, in metres.
		uint32_t stride;
		uint32_t color_offset;
		uint32_t base_instance;
		uint32_t flags;
		float radius;
		float density;
		float inv_range;
		float side; // -1 the half ahead of the lamp (-z), 1 the half behind.
		float to_ndc; // Stereographic radius to the tile's -1..1.
		float min_angle; // Particles smaller than this (radians) are widened to it, and thinned.
		float pad[2];
	};
	static_assert(sizeof(LampPushConstant) == 96);

	// What a splat pass draws for one caster.
	struct CasterDraw {
		RID records;
		Transform3D transform;
		real_t radius = 0.0; // Of a splat, in the caster's space scaled to the world.
		uint32_t instances = 1;
		uint32_t stride = 0;
		uint32_t color_offset = 0xFFFFFFFF;
		uint32_t base_instance = 0;
		uint32_t flags = 0;
	};
	static bool _get_caster_draw(const RendererSceneRender::SmokeShadowCaster &p_caster, CasterDraw &r_draw);

	SmokeShadowShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipelines[VARIANT_MAX];

	Mode mode = MODE_DISABLED;
	int size = 0;
	RID textures[2];
	RID framebuffer;

	// The lamps with a map, by view: each view has its own camera, so its own choice.
	struct LampSlot {
		RID light_instance;
		float fade = 0.0f;
	};
	struct LampView {
		ObjectID id;
		uint64_t frame = 0;
		LampSlot slots[LightStorage::MAX_LAMP_SMOKE_SHADOWS];
		LocalVector<RID> waiting; // Lamps in the smoke that had no map last frame: they fade in when they get one.
	};
	LocalVector<LampView> lamp_views;
	RID lamp_texture;
	RID lamp_framebuffer;
	Size2i lamp_texture_size;

	void _free_lamp_target();
	void _free_targets();
	void _ensure_targets(Mode p_mode, int p_size);

public:
	// Splats p_casters for the camera at p_camera into the map of the first shadowed directional light among
	// p_lights (light instances), and hands it to LightStorage for this frame.
	void render(const Transform3D &p_camera, const PagedArray<RID> &p_lights, const RendererSceneRender::SmokeShadowCaster *p_casters, uint32_t p_count);

	// Splats p_casters into the maps of the omni and spot lights among p_lights that ask for one (Light3D's
	// smoke_shadow_enabled) and reach a caster, the p_max_lamps that matter most on screen, and hands them to LightStorage
	// for this frame. p_view tells the views (viewports) apart.
	void render_lamps(ObjectID p_view, const Transform3D &p_camera, const PagedArray<RID> &p_lights, const RendererSceneRender::SmokeShadowCaster *p_casters, uint32_t p_count, int p_max_lamps);

	SmokeShadow();
	~SmokeShadow();
};

} // namespace RendererRD
