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
		MODE_MAX
	};

	struct PushConstant {
		int32_t size[2];
		int32_t pad[2];
	};

	FrameGenerationUiShaderRD shader;
	RID shader_version;
	RID pipelines[MODE_MAX];

	void _dispatch(Mode p_mode, RID p_frame, RID p_hudless, RID p_ui, const Size2i &p_size);

public:
	FrameGenerationUI();
	~FrameGenerationUI();

	// p_frame is the render target's colour (RGBA8 UNORM, storage); p_hudless and p_ui have its size and format.
	void capture_hudless(RID p_frame, RID p_hudless, const Size2i &p_size);
	void extract_ui(RID p_frame, RID p_hudless, RID p_ui, const Size2i &p_size);
};

} // namespace RendererRD
