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

	SmokeShadowShaderRD shader;
	RID shader_version;
	PipelineCacheRD pipelines[VARIANT_MAX];

	Mode mode = MODE_DISABLED;
	int size = 0;
	RID textures[2];
	RID framebuffer;

	void _free_targets();
	void _ensure_targets(Mode p_mode, int p_size);

public:
	// Splats p_casters for the camera at p_camera into the map of the first shadowed directional light among
	// p_lights (light instances), and hands it to LightStorage for this frame.
	void render(const Transform3D &p_camera, const PagedArray<RID> &p_lights, const RendererSceneRender::SmokeShadowCaster *p_casters, uint32_t p_count);

	SmokeShadow();
	~SmokeShadow();
};

} // namespace RendererRD
