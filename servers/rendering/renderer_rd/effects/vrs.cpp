/**************************************************************************/
/*  vrs.cpp                                                               */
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

#include "vrs.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/renderer_compositor_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/render_scene_buffers_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_globals.h"

#ifndef XR_DISABLED
#include "servers/xr/xr_interface.h"
#include "servers/xr/xr_server.h"
#endif // XR_DISABLED

using namespace RendererRD;

VRS::VRS() {
	{
		Vector<String> vrs_modes;
		vrs_modes.push_back("\n"); // VRS_DEFAULT
		vrs_modes.push_back("\n#define USE_MULTIVIEW\n"); // VRS_MULTIVIEW
		vrs_modes.push_back("\n#define SPLIT_RG\n"); // VRS_RG
		vrs_modes.push_back("\n#define SPLIT_RG\n#define USE_MULTIVIEW\n"); // VRS_RG_MULTIVIEW

		vrs_shader.shader.initialize(vrs_modes);

		if (!RendererCompositorRD::get_singleton()->is_xr_enabled()) {
			vrs_shader.shader.set_variant_enabled(VRS_MULTIVIEW, false);
		}

		vrs_shader.shader_version = vrs_shader.shader.version_create();

		//use additive

		for (int i = 0; i < VRS_MAX; i++) {
			if (vrs_shader.shader.is_variant_enabled(i)) {
				vrs_shader.pipelines[i].setup(vrs_shader.shader.version_get_shader(vrs_shader.shader_version, i), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), RD::PipelineColorBlendState::create_disabled(), 0);
			} else {
				vrs_shader.pipelines[i].clear();
			}
		}
	}

	if (RD::get_singleton()->vrs_get_method() == RD::VRS_METHOD_FRAGMENT_SHADING_RATE) {
		// Berlenga: content-adaptive rates (docs/ideas/adaptive-vrs.md), only for VK_KHR_fragment_shading_rate's
		// attachment (the density map's coarse grid is not a per-tile rate).
		Vector<String> adaptive_modes;
		adaptive_modes.push_back("\n#define MODE_ANALYSE\n"); // ADAPTIVE_ANALYSE
		adaptive_modes.push_back("\n#define MODE_RATE\n"); // ADAPTIVE_RATE
		adaptive_modes.push_back("\n#define MODE_MOVE\n"); // ADAPTIVE_MOVE
		adaptive_modes.push_back("\n#define MODE_KEEP\n"); // ADAPTIVE_KEEP
		adaptive_shader.shader.initialize(adaptive_modes);
		adaptive_shader.shader_version = adaptive_shader.shader.version_create();
		for (int i = 0; i < ADAPTIVE_MAX; i++) {
			adaptive_shader.pipelines[i] = RD::get_singleton()->compute_pipeline_create(adaptive_shader.shader.version_get_shader(adaptive_shader.shader_version, i));
		}
		adaptive_stats = OS::get_singleton()->get_environment("BERLENGA_VRS_STATS") == "1";
		Vector<uint8_t> zeros;
		zeros.resize(16 * sizeof(uint32_t));
		zeros.fill(0);
		adaptive_stats_buffer = RD::get_singleton()->storage_buffer_create(zeros.size(), zeros);
	}
}

VRS::~VRS() {
	vrs_shader.shader.version_free(vrs_shader.shader_version);
	if (adaptive_shader.shader_version.is_valid()) {
		adaptive_shader.shader.version_free(adaptive_shader.shader_version);
	}
	if (adaptive_stats_buffer.is_valid()) {
		RD::get_singleton()->free_rid(adaptive_stats_buffer);
	}
	if (adaptive_moved_buffer.is_valid()) {
		RD::get_singleton()->free_rid(adaptive_moved_buffer);
	}
}

bool VRS::is_adaptive_supported() {
	return RD::get_singleton()->vrs_get_method() == RD::VRS_METHOD_FRAGMENT_SHADING_RATE && RD::get_singleton()->texture_is_format_supported_for_usage(RenderSceneBuffersRD::get_vrs_format(), RenderSceneBuffersRD::get_vrs_usage_bits());
}

bool VRS::is_adaptive_available() const {
	return adaptive_available && adaptive_shader.shader_version.is_valid();
}

void VRS::adaptive_analyse(const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_source_texture, const Size2i &p_source_size, bool p_decode_srgb) {
	if (!is_adaptive_available() || p_render_buffers.is_null() || p_source_texture.is_null() || p_render_buffers->get_view_count() != 1) {
		return;
	}
	if (!p_render_buffers->has_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_TILES)) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	ERR_FAIL_NULL(material_storage);

	// The rate image covers the internal size; dynamic resolution draws the render size's part of it, at the origin.
	const Size2i render_size = p_render_buffers->get_render_size();
	const Size2i texel = RD::get_singleton()->vrs_get_texel_size();
	const Size2i tiles = get_vrs_texture_size(p_render_buffers->get_internal_size());
	RID tile_stats = p_render_buffers->get_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_TILES);

	AdaptiveAnalysePushConstant push_constant = {};
	push_constant.render_size[0] = render_size.x;
	push_constant.render_size[1] = render_size.y;
	push_constant.tile_size[0] = texel.x;
	push_constant.tile_size[1] = texel.y;
	push_constant.source_scale[0] = float(p_source_size.x) / float(MAX(1, render_size.x));
	push_constant.source_scale[1] = float(p_source_size.y) / float(MAX(1, render_size.y));
	push_constant.flags = p_decode_srgb ? ADAPTIVE_ANALYSE_FLAG_DECODE_SRGB : 0;
	if (p_render_buffers->get_vrs_adaptive_rated_frame() == RD::get_singleton()->get_frames_drawn()) {
		push_constant.flags |= ADAPTIVE_ANALYSE_FLAG_CARRIED;
	}
	push_constant.environment_luminance = GLOBAL_GET_CACHED(float, "rendering/vrs/adaptive_environment_luminance");

	RID default_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_source(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ default_sampler, p_source_texture }));
	RD::Uniform u_tiles(RD::UNIFORM_TYPE_IMAGE, 1, tile_stats);
	RD::Uniform u_carried(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 2, Vector<RID>({ default_sampler, p_render_buffers->get_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_CARRIED) }));

	RID shader = adaptive_shader.shader.version_get_shader(adaptive_shader.shader_version, ADAPTIVE_ANALYSE);
	ERR_FAIL_COND(shader.is_null());

	RD::get_singleton()->draw_command_begin_label("VRS Adaptive Analyse");
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, adaptive_shader.pipelines[ADAPTIVE_ANALYSE]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_source, u_tiles, u_carried), 0);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(AdaptiveAnalysePushConstant));
	RD::get_singleton()->compute_list_dispatch(compute_list, tiles.x, tiles.y, 1);
	RD::get_singleton()->compute_list_end();
	RD::get_singleton()->draw_command_end_label();

	p_render_buffers->set_vrs_adaptive_analysed(RD::get_singleton()->get_frames_drawn(), render_size);
}

void VRS::adaptive_keep_depth(const Ref<RenderSceneBuffersRD> &p_render_buffers) {
	if (!is_adaptive_available() || p_render_buffers.is_null() || !p_render_buffers->has_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_TILES)) {
		return;
	}
	const Size2i render_size = p_render_buffers->get_render_size();
	const Size2i texel = RD::get_singleton()->vrs_get_texel_size();
	const Size2i tiles = get_vrs_texture_size(p_render_buffers->get_internal_size());
	RID depths = p_render_buffers->create_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_DEPTHS, RD::DATA_FORMAT_R32_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT, RD::TEXTURE_SAMPLES_1, Size2i(tiles.x * 5, tiles.y));
	ERR_FAIL_COND(depths.is_null());

	AdaptiveKeepPushConstant push_constant = {};
	push_constant.render_size[0] = render_size.x;
	push_constant.render_size[1] = render_size.y;
	push_constant.tile_size[0] = texel.x;
	push_constant.tile_size[1] = texel.y;

	RID nearest = MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, p_render_buffers->get_depth_texture() }));
	RD::Uniform u_depths(RD::UNIFORM_TYPE_IMAGE, 1, depths);
	RID shader = adaptive_shader.shader.version_get_shader(adaptive_shader.shader_version, ADAPTIVE_KEEP);
	ERR_FAIL_COND(shader.is_null());

	RD::get_singleton()->draw_command_begin_label("VRS Adaptive Keep Depth");
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, adaptive_shader.pipelines[ADAPTIVE_KEEP]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, UniformSetCacheRD::get_singleton()->get_cache(shader, 0, u_depth, u_depths), 0);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(AdaptiveKeepPushConstant));
	RD::get_singleton()->compute_list_dispatch(compute_list, (tiles.x + 7) / 8, (tiles.y + 7) / 8, 1);
	RD::get_singleton()->compute_list_end();
	RD::get_singleton()->draw_command_end_label();

	p_render_buffers->set_vrs_adaptive_kept_frame(RD::get_singleton()->get_frames_drawn());
}

void VRS::adaptive_rate(const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_depth, const Projection &p_reprojection, bool p_full_rate, bool p_assume_far, bool p_moved) {
	if (!is_adaptive_available() || p_render_buffers.is_null()) {
		return;
	}
	if (!p_render_buffers->has_texture(RB_SCOPE_VRS, RB_TEXTURE) || !p_render_buffers->has_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_TILES)) {
		return;
	}
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	ERR_FAIL_NULL(material_storage);

	// The rate image covers the internal size; dynamic resolution draws the render size's part of it, at the origin.
	const Size2i render_size = p_render_buffers->get_render_size();
	const Size2i texel = RD::get_singleton()->vrs_get_texel_size();
	const Size2i tiles = get_vrs_texture_size(p_render_buffers->get_internal_size());
	const uint64_t frame = RD::get_singleton()->get_frames_drawn();

	// Read every frame, so a shot can switch adaptive shading off (sensitivity 0) without a restart.
	const float sensitivity = GLOBAL_GET_CACHED(float, "rendering/vrs/adaptive_sensitivity");

	AdaptiveRatePushConstant push_constant = {};
	MaterialStorage::store_camera(p_reprojection, push_constant.reprojection);
	push_constant.tiles[0] = tiles.x;
	push_constant.tiles[1] = tiles.y;
	push_constant.tile_size[0] = texel.x;
	push_constant.tile_size[1] = texel.y;
	push_constant.render_size[0] = render_size.x;
	push_constant.render_size[1] = render_size.y;
	push_constant.sensitivity = sensitivity;
	push_constant.frame = uint32_t(frame);
	const Size2i analysed_size = p_render_buffers->get_vrs_adaptive_analysed_size();
	push_constant.analysed_size[0] = analysed_size.x;
	push_constant.analysed_size[1] = analysed_size.y;
	uint32_t flags = 0;
	// Frame N's analysis must be the last frame's (a resize, a skipped frame or a first frame shades at full rate).
	const uint64_t analysed = p_render_buffers->get_vrs_adaptive_analysed_frame();
	const bool moved = p_moved && !p_depth.is_valid();
	const bool kept = p_render_buffers->get_vrs_adaptive_kept_frame() == analysed && p_render_buffers->has_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_DEPTHS);
	if (!p_full_rate && (!moved || kept) && analysed != UINT64_MAX && analysed + 1 == frame && p_render_buffers->get_view_count() == 1) {
		flags |= ADAPTIVE_FLAG_VALID;
	}
	if (p_depth.is_valid()) {
		flags |= ADAPTIVE_FLAG_REPROJECT;
	} else if (p_assume_far) {
		flags |= ADAPTIVE_FLAG_REPROJECT | ADAPTIVE_FLAG_FAR;
	}
	const bool carry = moved && (flags & ADAPTIVE_FLAG_VALID) && sensitivity > 0.0f;
	if (carry) {
		flags |= ADAPTIVE_FLAG_MOVED;
	}
	// 2x2 at most under a temporal upscaler (DLSS, FSR 2, XeSS): it rebuilds detail above the render size from jittered
	// samples, and quarter rates flicker there (Intel's VALAR with XeSS keeps to 2x2 for that reason).
	const bool upscaled = p_render_buffers->get_internal_size() != p_render_buffers->get_target_size() && RSE::scaling_3d_mode_type(p_render_buffers->get_scaling_3d_mode()) == RSE::VIEWPORT_SCALING_3D_TYPE_TEMPORAL;
	if (!upscaled && !(flags & ADAPTIVE_FLAG_FAR) && RD::get_singleton()->vrs_get_max_fragment_size().x >= 4 && RD::get_singleton()->vrs_get_max_fragment_size().y >= 4) {
		flags |= ADAPTIVE_FLAG_QUARTER;
	}
	if (p_render_buffers->get_use_taa() || RSE::scaling_3d_mode_type(p_render_buffers->get_scaling_3d_mode()) == RSE::VIEWPORT_SCALING_3D_TYPE_TEMPORAL) {
		flags |= ADAPTIVE_FLAG_ACCUMULATED;
	}
	// The counts of RenderingServer.get_perf_feature_counters(), in a frame that was asked for them.
	const bool count = !adaptive_stats && perf_feature_take_readback(PERF_READBACK_RATES);
	if (adaptive_stats || count) {
		flags |= ADAPTIVE_FLAG_STATS;
	}
	push_constant.flags = flags;

	RID nearest = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RID tile_stats = p_render_buffers->get_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_TILES);
	RID depth = p_depth.is_valid() ? p_depth : tile_stats; // Unread without a depth; any sampled texture fills the slot.
	RD::Uniform u_tiles(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, tile_stats }));
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest, depth }));
	RD::Uniform u_rate(RD::UNIFORM_TYPE_IMAGE, 2, p_render_buffers->get_texture(RB_SCOPE_VRS, RB_TEXTURE));
	RD::Uniform u_stats(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, adaptive_stats_buffer);

	const uint32_t tile_count = uint32_t(MAX(1, tiles.x * tiles.y));
	if (adaptive_moved_buffer.is_null() || adaptive_moved_tiles < tile_count) {
		if (adaptive_moved_buffer.is_valid()) {
			RD::get_singleton()->free_rid(adaptive_moved_buffer);
		}
		adaptive_moved_buffer = RD::get_singleton()->storage_buffer_create(tile_count * 4 * sizeof(uint32_t));
		adaptive_moved_tiles = tile_count;
	}
	RD::Uniform u_moved(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, adaptive_moved_buffer);
	RD::Uniform u_carried(RD::UNIFORM_TYPE_IMAGE, 5, p_render_buffers->get_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_CARRIED));

	RID shader = adaptive_shader.shader.version_get_shader(adaptive_shader.shader_version, ADAPTIVE_RATE);
	ERR_FAIL_COND(shader.is_null());

	if (adaptive_stats && frame >= adaptive_stats_frame + 120) {
		// Debug only (BERLENGA_VRS_STATS=1): a synchronous readback of the counts since the last print.
		adaptive_stats_frame = frame;
		Vector<uint8_t> data = RD::get_singleton()->buffer_get_data(adaptive_stats_buffer);
		if (data.size() >= int(16 * sizeof(uint32_t))) {
			const uint32_t *c = (const uint32_t *)data.ptr();
			uint64_t total = 0;
			for (int i = 0; i < 16; i++) {
				total += c[i];
			}
			if (total > 0) {
				// Texel value (log2 w << 2) | log2 h.
				auto pct = [&](int p_v) { return 100.0 * double(c[p_v]) / double(total); };
				print_line(vformat("VRS_STATS frame %d tiles %d: 1x1 %.1f%% 1x2 %.1f%% 2x1 %.1f%% 2x2 %.1f%% 2x4 %.1f%% 4x2 %.1f%% 4x4 %.1f%% (sensitivity %.3f)", (int64_t)frame, (int64_t)total, pct(0), pct(1), pct(4), pct(5), pct(6), pct(9), pct(10), sensitivity));
			}
			Vector<uint8_t> zeros;
			zeros.resize(16 * sizeof(uint32_t));
			zeros.fill(0);
			RD::get_singleton()->buffer_update(adaptive_stats_buffer, 0, zeros.size(), zeros.ptr());
		}
	}

	if (carry) {
		RID move_shader = adaptive_shader.shader.version_get_shader(adaptive_shader.shader_version, ADAPTIVE_MOVE);
		ERR_FAIL_COND(move_shader.is_null());
		RD::Uniform u_last_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest, p_render_buffers->get_texture(RB_SCOPE_VRS, RB_VRS_ADAPTIVE_DEPTHS) }));
		AdaptiveRatePushConstant move_push_constant = push_constant;
		MaterialStorage::store_camera(p_reprojection.inverse(), move_push_constant.reprojection);
		RD::get_singleton()->draw_command_begin_label("VRS Adaptive Move");
		RD::get_singleton()->buffer_clear(adaptive_moved_buffer, 0, tile_count * 4 * sizeof(uint32_t));
		RD::ComputeListID move_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(move_list, adaptive_shader.pipelines[ADAPTIVE_MOVE]);
		RD::get_singleton()->compute_list_bind_uniform_set(move_list, uniform_set_cache->get_cache(move_shader, 0, u_tiles, u_last_depth, u_moved), 0);
		RD::get_singleton()->compute_list_set_push_constant(move_list, &move_push_constant, sizeof(AdaptiveRatePushConstant));
		RD::get_singleton()->compute_list_dispatch(move_list, (tiles.x + 7) / 8, (tiles.y + 7) / 8, 1);
		RD::get_singleton()->compute_list_end();
		RD::get_singleton()->draw_command_end_label();
	}

	RD::get_singleton()->draw_command_begin_label("VRS Adaptive Rate");
	if (count) {
		RD::get_singleton()->buffer_clear(adaptive_stats_buffer, 0, RATE_VALUES * sizeof(uint32_t));
	}
	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, adaptive_shader.pipelines[ADAPTIVE_RATE]);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_tiles, u_depth, u_rate, u_stats, u_moved, u_carried), 0);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push_constant, sizeof(AdaptiveRatePushConstant));
	RD::get_singleton()->compute_list_dispatch(compute_list, (tiles.x + 7) / 8, (tiles.y + 7) / 8, 1);
	RD::get_singleton()->compute_list_end();
	RD::get_singleton()->draw_command_end_label();

	if (count) {
		RD::get_singleton()->buffer_get_data_async(adaptive_stats_buffer, callable_mp_static(&VRS::_rates_counted), 0, RATE_VALUES * sizeof(uint32_t));
	}

	p_render_buffers->set_vrs_adaptive_rated_frame(frame);
	rated_frame = RSG::rasterizer->get_frame_number();
}

void VRS::update_rate_counters() {
	// A count that was still on its way when the rates stopped arrives some frames later, so this goes on for as long as
	// nothing is rated.
	if (RSG::rasterizer->get_frame_number() > rated_frame + 1) {
		perf_feature_set(PERF_RATE_TILES, 0);
		perf_feature_set(PERF_RATE_TILES_COARSE, 0);
		perf_feature_set(PERF_RATE_SHADED_PERCENT, 0);
	}
}

void VRS::_rates_counted(const PackedByteArray &p_counts) {
	if (p_counts.size() < int64_t(RATE_VALUES * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *counts = (const uint32_t *)p_counts.ptr();
	uint64_t tiles = 0;
	double shaded = 0.0;
	for (uint32_t i = 0; i < RATE_VALUES; i++) { // (log2 width << 2) | log2 height.
		tiles += counts[i];
		shaded += double(counts[i]) / double(1 << ((i >> 2) + (i & 3)));
	}
	perf_feature_set(PERF_RATE_TILES, tiles);
	perf_feature_set(PERF_RATE_TILES_COARSE, tiles - counts[0]);
	perf_feature_set(PERF_RATE_SHADED_PERCENT, tiles > 0 ? int64_t(100.0 * shaded / double(tiles) + 0.5) : 0);
}

void VRS::copy_vrs(RID p_source_rd_texture, RID p_dest_framebuffer, bool p_multiview, const Rect2i &p_region, float p_texel_factor_scale) {
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();
	ERR_FAIL_NULL(uniform_set_cache);
	MaterialStorage *material_storage = MaterialStorage::get_singleton();
	ERR_FAIL_NULL(material_storage);

	// setup our uniforms
	RID default_sampler = material_storage->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);

	RD::Uniform u_source_rd_texture(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ default_sampler, p_source_rd_texture }));

	int mode = 0;
	VRSPushConstant push_constant = {};
	bool uses_rg_format = RD::get_singleton()->vrs_get_format() == RD::DATA_FORMAT_R8G8_UNORM;
	if (uses_rg_format) {
		mode = p_multiview ? VRS_RG_MULTIVIEW : VRS_RG;
	} else {
		mode = p_multiview ? VRS_MULTIVIEW : VRS_DEFAULT;

		// Default to 4x4 as it's not possible to query the max fragment size from RenderingDevice. This can be improved to use the largest size
		// available if this code is moved over to RenderingDevice at some point.
		push_constant.max_texel_factor = 2.0;
		push_constant.texel_factor_scale = p_texel_factor_scale;
	}

	RID shader = vrs_shader.shader.version_get_shader(vrs_shader.shader_version, mode);
	ERR_FAIL_COND(shader.is_null());

	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(p_dest_framebuffer, RD::DRAW_IGNORE_ALL, Vector<Color>(), 1.0f, 0, p_region);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, vrs_shader.pipelines[mode].get_render_pipeline(RD::INVALID_ID, RD::get_singleton()->framebuffer_get_format(p_dest_framebuffer)));
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, uniform_set_cache->get_cache(shader, 0, u_source_rd_texture), 0);
	RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, sizeof(VRSPushConstant));
	RD::get_singleton()->draw_list_draw(draw_list, false, 1u, 3u);
	RD::get_singleton()->draw_list_end();
}

Size2i VRS::get_vrs_texture_size(const Size2i p_base_size) const {
	Size2i vrs_texel_size = RD::get_singleton()->vrs_get_texel_size();
	return Size2i((p_base_size.x + vrs_texel_size.x - 1) / vrs_texel_size.x, (p_base_size.y + vrs_texel_size.y - 1) / vrs_texel_size.y);
}

bool VRS::update_vrs_texture(RID p_vrs_fb, RID p_render_target, const Rect2i &p_region, bool p_relayout) {
	bool written = false;
	TextureStorage *texture_storage = TextureStorage::get_singleton();
	RSE::ViewportVRSMode vrs_mode = texture_storage->render_target_get_vrs_mode(p_render_target);
	RSE::ViewportVRSUpdateMode vrs_update_mode = texture_storage->render_target_get_vrs_update_mode(p_render_target);

	if (vrs_mode == RSE::VIEWPORT_VRS_ADAPTIVE) {
		return false; // Written every frame by adaptive_rate().
	}
	if (vrs_mode != RSE::VIEWPORT_VRS_DISABLED && (vrs_update_mode != RSE::VIEWPORT_VRS_UPDATE_DISABLED || p_relayout)) {
		RD::get_singleton()->draw_command_begin_label("VRS Setup");

		if (vrs_mode == RSE::VIEWPORT_VRS_TEXTURE) {
			RID vrs_texture = texture_storage->render_target_get_vrs_texture(p_render_target);
			if (vrs_texture.is_valid()) {
				RID rd_texture = texture_storage->texture_get_rd_texture(vrs_texture);
				int layers = texture_storage->texture_get_layers(vrs_texture);
				if (rd_texture.is_valid()) {
					// Copy into our density buffer
					// Berlenga: Viewport.vrs_texture's colors are 85 apart, 255 / 3 (1, 2, 4 and 8 pixels). The XR interfaces'
					// density below is a ramp made for two steps.
					copy_vrs(rd_texture, p_vrs_fb, layers > 1, p_region, 3.0);
					written = true;
				}
			}
#ifndef XR_DISABLED
		} else if (vrs_mode == RSE::VIEWPORT_VRS_XR) {
			Ref<XRInterface> interface = XRServer::get_singleton()->get_primary_interface();
			if (interface.is_valid() && interface->get_vrs_texture_format() == XRInterface::XR_VRS_TEXTURE_FORMAT_UNIFIED) {
				RID vrs_texture = interface->get_vrs_texture();
				if (vrs_texture.is_valid()) {
					RID rd_texture = texture_storage->texture_get_rd_texture(vrs_texture);
					int layers = texture_storage->texture_get_layers(vrs_texture);

					if (rd_texture.is_valid()) {
						// Copy into our density buffer
						copy_vrs(rd_texture, p_vrs_fb, layers > 1, p_region);
						written = true;
					}
				}
			}
#endif // XR_DISABLED
		}

		if (vrs_update_mode == RSE::VIEWPORT_VRS_UPDATE_ONCE) {
			texture_storage->render_target_set_vrs_update_mode(p_render_target, RSE::VIEWPORT_VRS_UPDATE_DISABLED);
		}

		RD::get_singleton()->draw_command_end_label();
	}

	return written;
}
