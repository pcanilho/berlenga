/**************************************************************************/
/*  vrs.h                                                                 */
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

#include "core/math/projection.h"
#include "core/object/ref_counted.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/shaders/effects/vrs.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/vrs_adaptive.glsl.gen.h"

class RenderSceneBuffersRD;

namespace RendererRD {

class VRS {
private:
	enum VRSMode {
		VRS_DEFAULT,
		VRS_MULTIVIEW,
		VRS_RG,
		VRS_RG_MULTIVIEW,
		VRS_MAX,
	};

	struct VRSPushConstant {
		float max_texel_factor; // 4x8, 8x4 and 8x8 are only available on some GPUs.
		float texel_factor_scale; // Berlenga: steps of rate between 0.0 and 1.0 in the source.
		float res2;
		float res3;
	};

	struct VRSShader {
		// VRSPushConstant push_constant;
		VrsShaderRD shader;
		RID shader_version;
		PipelineCacheRD pipelines[VRS_MAX];
	} vrs_shader;

	// Berlenga: content-adaptive shading rates (Viewport.VRS_ADAPTIVE, docs/ideas/adaptive-vrs.md).
	enum AdaptiveMode {
		ADAPTIVE_ANALYSE,
		ADAPTIVE_RATE,
		ADAPTIVE_MOVE,
		ADAPTIVE_KEEP,
		ADAPTIVE_MAX,
	};

	struct AdaptiveAnalysePushConstant {
		int32_t render_size[2];
		int32_t tile_size[2];
		float source_scale[2];
		uint32_t flags;
		float environment_luminance;
	};

	struct AdaptiveKeepPushConstant {
		int32_t render_size[2];
		int32_t tile_size[2];
	};

	struct AdaptiveRatePushConstant {
		float reprojection[16];
		int32_t tiles[2];
		int32_t tile_size[2];
		int32_t render_size[2];
		float sensitivity;
		float pad;
		uint32_t flags;
		uint32_t frame;
		int32_t analysed_size[2];
	};

	enum {
		ADAPTIVE_FLAG_VALID = 1,
		ADAPTIVE_FLAG_REPROJECT = 2,
		ADAPTIVE_FLAG_QUARTER = 4,
		ADAPTIVE_FLAG_STATS = 8,
		ADAPTIVE_FLAG_FAR = 16,
		ADAPTIVE_FLAG_MOVED = 32,
		ADAPTIVE_FLAG_ACCUMULATED = 64,
	};

	enum {
		ADAPTIVE_ANALYSE_FLAG_DECODE_SRGB = 1,
		ADAPTIVE_ANALYSE_FLAG_CARRIED = 2,
	};

	struct AdaptiveShader {
		VrsAdaptiveShaderRD shader;
		RID shader_version;
		RID pipelines[ADAPTIVE_MAX];
	} adaptive_shader;

	bool adaptive_available = false;
	static constexpr uint32_t RATE_VALUES = 16; // Of a tile in the rate image.
	static void _rates_counted(const PackedByteArray &p_counts);
	uint64_t rated_frame = 0; // The renderer's frame adaptive_rate() last wrote a view's rates in.
	RID adaptive_stats_buffer; // Tiles per rate texel value, for BERLENGA_VRS_STATS and the performance counters.
	bool adaptive_stats = false;
	RID adaptive_moved_buffer; // ADAPTIVE_MOVE's result, read by the ADAPTIVE_RATE after it
	uint32_t adaptive_moved_tiles = 0;
	uint64_t adaptive_stats_frame = 0;

public:
	VRS();
	~VRS();

	void copy_vrs(RID p_source_rd_texture, RID p_dest_framebuffer, bool p_multiview = false, const Rect2i &p_region = Rect2i(), float p_texel_factor_scale = 2.0);

	Size2i get_vrs_texture_size(const Size2i p_base_size) const;
	// p_region is the part of the rate image to lay the source over (empty: all of it), p_relayout repeats a copy that the
	// update mode would skip. Returns true if the rate image was written.
	bool update_vrs_texture(RID p_vrs_fb, RID p_render_target, const Rect2i &p_region = Rect2i(), bool p_relayout = false);

	// Berlenga: Adaptive mode. Off where the device lacks what the two passes need: a viewport in Adaptive mode then
	// gets no rate attachment.
	void set_adaptive_available(bool p_available) { adaptive_available = p_available; }
	static bool is_adaptive_supported(); // By the device: what set_adaptive_available() is given.
	bool is_adaptive_available() const;
	// End of frame N: per rate tile, the estimated error of half-rate shading from the tonemapped image. p_source_size is
	// the size, at the source's origin, over which it shows the part drawn this frame (get_render_size()).
	void adaptive_analyse(const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_source_texture, const Size2i &p_source_size, bool p_decode_srgb);
	// After frame N's colour pass: keeps five depths a tile, for p_moved below. Reading the depth buffer in the frame that
	// wrote it is also what makes the render graph store it from a tiler's memory.
	void adaptive_keep_depth(const Ref<RenderSceneBuffersRD> &p_render_buffers);
	// Frame N+1, before the colour pass: the shading rate image from frame N's analysis. p_depth (this frame's depth
	// after the prepass) and p_reprojection (this frame's clip space to frame N's) reproject it; without a depth the
	// tiles map one to one, or, with p_assume_far, turn with the camera as if every point were far (at most 2x2 then).
	// p_moved: the camera moved and there is no depth. The tiles are carried forward by the depths adaptive_keep_depth()
	// kept, or shade at full rate if it did not run in frame N.
	void adaptive_rate(const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_depth, const Projection &p_reprojection, bool p_full_rate = false, bool p_assume_far = false, bool p_moved = false);
	// Once a frame, before its views: the counters of a frame that rated none are 0, not those of the last that did.
	void update_rate_counters();
};

} // namespace RendererRD
