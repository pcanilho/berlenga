/**************************************************************************/
/*  frame_generation_ui.h                                                 */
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

#include "servers/rendering/renderer_rd/shaders/effects/frame_generation_ui.glsl.gen.h"

namespace RendererRD {

// HUD-less colour and UI colour + alpha for DLSS Frame Generation, taken from the presented render target the way
// NVIDIA's Unreal Engine plugin does it (r.Streamline.TagSceneColorWithoutHUD, r.Streamline.TagUIColorAlpha with
// r.Streamline.ClearSceneColorAlpha): after the 3D frame, before the 2D canvas, the frame is copied as the HUD-less
// colour and its alpha is cleared; the canvas then blends over it as always (mix: alpha ONE, ONE_MINUS_SRC_ALPHA),
// so the alpha that builds up is the UI's coverage. After the canvas the premultiplied UI colour is recovered from
// Streamline's composite rule, final = ui.rgb + (1 - ui.a) * hudless.rgb, and the alpha is put back to what the
// canvas would have left over the opaque frame, so the presented image is the upstream one, bit for bit.
class FrameGenerationUI {
	enum Mode {
		MODE_CAPTURE,
		MODE_EXTRACT,
		MODE_CAPTURE_PQ,
		MODE_EXTRACT_PQ,
		MODE_MAX
	};

	struct PushConstant {
		int32_t size[2];
		float output_max_value;
		float reference_multiplier;
	};

	FrameGenerationUiShaderRD shader;
	RID shader_version;
	RID pipelines[MODE_MAX];

	void _dispatch(Mode p_mode, RID p_frame, RID p_second, RID p_ui, RID p_hudless_pq, const Size2i &p_size, float p_output_max_value, float p_reference_multiplier);

public:
	FrameGenerationUI();
	~FrameGenerationUI();

	// SDR: p_frame is the render target's colour (RGBA8 UNORM, storage); p_hudless and p_ui have its size and format.
	void capture_hudless(RID p_frame, RID p_hudless, const Size2i &p_size);
	void extract_ui(RID p_frame, RID p_hudless, RID p_ui, const Size2i &p_size);

	// HDR10 back buffer: p_frame is the HDR 2D render target (RGBA16F linear), p_scene an RGBA16F copy of the
	// frame before the canvas, p_hudless an RGB10A2 and p_ui an RGBA8 buffer. Both tagged buffers get PQ code
	// values, encoded with the screen's output maximum and reference luminance / 10000 cd/m2 (see blit.glsl).
	void capture_scene_pq(RID p_frame, RID p_scene, const Size2i &p_size);
	void extract_ui_pq(RID p_frame, RID p_scene, RID p_hudless, RID p_ui, const Size2i &p_size, float p_output_max_value, float p_reference_multiplier);
};

} // namespace RendererRD
