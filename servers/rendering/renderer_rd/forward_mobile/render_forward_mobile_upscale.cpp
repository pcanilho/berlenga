/**************************************************************************/
/*  render_forward_mobile_upscale.cpp                                     */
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

#include "render_forward_mobile.h"

#include "core/config/project_settings.h"
#include "servers/rendering/renderer_rd/effects/copy_effects.h"
#include "servers/rendering/renderer_rd/effects/luminance.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_globals.h"

// Temporal upscaling on the Mobile renderer (docs/ideas/mobile-temporal-upscaling.md): Snapdragon GSR 2 as two draws over
// the screen, or Apple's MTLFXTemporalScaler. Both need to know how each pixel moved. The camera's part follows from the
// depth; only what moves by itself is drawn again, tested against the finished depth: the order of Unity's URP (a camera
// motion pass, then the movers over it), which leaves the opaque pass and its tile memory as they are.

using namespace RendererSceneRenderImplementation;

#define RB_TEX_UPSCALER_HISTORY SNAME("upscaler_history")
#define RB_TEX_UPSCALER_MOTION SNAME("upscaler_motion")
#define RB_TEX_UPSCALER_LAST_MOTION SNAME("upscaler_last_motion")

static const uint32_t UPSCALER_STILL_FRAMES = 5; // The camera at rest for more than these: finer detail may settle.

bool RenderForwardMobile::_headset_motion_vectors(Ref<RenderSceneBuffersRD> p_render_buffers) {
	if (p_render_buffers.is_null() || p_render_buffers->get_render_target().is_null()) {
		return false;
	}
	return RendererRD::TextureStorage::get_singleton()->render_target_get_override_velocity(p_render_buffers->get_render_target()).is_valid();
}

bool RenderForwardMobile::_scaling_upscales_temporally(RSE::ViewportScaling3DMode p_mode, uint32_t p_view_count) {
	if (p_view_count != 1) {
		return false;
	}
#ifdef METAL_MFXTEMPORAL_ENABLED
	if (p_mode == RSE::VIEWPORT_SCALING_3D_MODE_METALFX_TEMPORAL) {
		return true;
	}
#endif
	return p_mode == RSE::VIEWPORT_SCALING_3D_MODE_GSR2;
}

bool RenderForwardMobile::_upscales_temporally(Ref<RenderSceneBuffersRD> p_render_buffers) {
	return p_render_buffers.is_valid() && _scaling_upscales_temporally(p_render_buffers->get_scaling_3d_mode(), p_render_buffers->get_view_count());
}

RID RenderForwardMobile::RenderBufferDataForwardMobile::get_object_motion_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());
	render_buffers->ensure_velocity();

	Vector<RD::FramebufferPass> passes;
	RD::FramebufferPass pass;
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;
	passes.push_back(pass);
	return FramebufferCacheRD::get_singleton()->get_cache_multipass({ render_buffers->get_velocity_buffer(false), render_buffers->get_depth_texture() }, passes, 1);
}

#ifdef METAL_MFXTEMPORAL_ENABLED
bool RenderForwardMobile::RenderBufferDataForwardMobile::ensure_mfx_temporal(RendererRD::MFXTemporalEffect *p_effect, bool p_dynamic_content) {
	if (upscaling.mfx_context != nullptr && upscaling.mfx_dynamic_content == p_dynamic_content) {
		return false;
	}
	if (upscaling.mfx_context != nullptr) {
		memdelete(upscaling.mfx_context);
	}
	RendererRD::MFXTemporalEffect::CreateParams params;
	params.input_size = render_buffers->get_internal_size();
	params.output_size = render_buffers->get_target_size();
	params.input_format = render_buffers->get_base_data_format();
	params.depth_format = RenderSceneBuffersRD::get_depth_format(false, false, render_buffers->get_can_be_storage());
	params.motion_format = RenderSceneBuffersRD::get_velocity_format();
	params.reactive_format = render_buffers->get_base_data_format();
	params.output_format = render_buffers->get_base_data_format();
	params.motion_vector_scale = render_buffers->get_internal_size();
	params.dynamic_content = p_dynamic_content;
	params.content_max_scale = float(RD::get_singleton()->limit_get(RD::LIMIT_METALFX_TEMPORAL_SCALER_MAX_SCALE)) / 1000000.0f;
	upscaling.mfx_context = p_effect->create_context(params);
	upscaling.mfx_dynamic_content = p_dynamic_content;
	return true;
}
#endif

uint32_t RenderForwardMobile::_mark_moving(RenderListType p_render_list) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RenderList &list = render_list[p_render_list];
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	uint32_t moving = 0;

	for (uint32_t i = 0; i < list.elements.size(); i++) {
		const GeometryInstanceSurfaceDataCache *surf = list.elements[i];
		const GeometryInstanceForwardMobile *inst = surf->owner;

		// The previous transform is left as it was once nothing set it for a frame.
		bool moves = inst->store_transform_cache && inst->prev_transform_dirty && inst->prev_transform_change_frame == frame;
		moves = moves || (inst->base_flags & INSTANCE_DATA_FLAG_PARTICLES) || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS);
		moves = moves || surf->shader->is_animated() || surf->shader->uses_vertex_previous_frame;
		moves = moves || (inst->mesh_instance.is_valid() && mesh_storage->mesh_instance_surface_moved(inst->mesh_instance, surf->surface_index));
		if (!moves && inst->data->base_type == RSE::INSTANCE_MULTIMESH) {
			moves = mesh_storage->_multimesh_uses_motion_vectors_offsets(inst->data->base);
		}
		list.element_info[i].moves = moves;
		moving += moves;
	}
	return moving;
}

void RenderForwardMobile::_ensure_gsr2() {
	if (gsr2 == nullptr) {
		gsr2 = memnew(RendererRD::GSR2);
	}
}

void RenderForwardMobile::_upscale_temporally(const RenderDataRD *p_render_data, const RendererRD::MaterialStorage::Samplers &p_samplers, bool p_reverse_cull, const SceneShaderForwardMobile::ShaderSpecialization &p_base_specialization) {
	RD *rd = RD::get_singleton();
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	Ref<RenderBufferDataForwardMobile> rb_data = rb->get_custom_data(RB_SCOPE_MOBILE);
	ERR_FAIL_COND(rb_data.is_null());
	RenderBufferDataForwardMobile::Upscaling &state = rb_data->upscaling;
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;

	_ensure_gsr2();

	// What moves by itself.
	RID object_motion;
	RenderList &opaque = render_list[RENDER_LIST_OPAQUE];
	const uint32_t moving = _mark_moving(RENDER_LIST_OPAQUE);
	perf_feature_set(PERF_OBJECT_MOTION_DRAWS, moving);
	perf_feature_set(PERF_OBJECT_MOTION_LISTED, opaque.elements.size());
	if (moving > 0) {
		RENDER_TIMESTAMP("Motion Vectors");
		rd->draw_command_begin_label("Motion Vectors");
		// What drew since the opaque pass can have replaced a texture of the base set, such as Flow's volume shadow.
		_update_render_base_uniform_set();
		RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, nullptr, RID(), p_samplers);
		RenderListParameters render_list_params(opaque.elements.ptr(), opaque.element_info.ptr(), opaque.elements.size(), p_reverse_cull, PASS_MODE_MOTION_VECTORS, rp_uniform_set, p_base_specialization);
		render_list_params.only_moving = true;
		_render_list_with_draw_list(&render_list_params, rb_data->get_object_motion_fb(), RD::DRAW_CLEAR_COLOR_0, { Color(-1.0, -1.0, 0.0, 0.0) }, 0.0f, 0, p_render_data->render_region);
		rd->draw_command_end_label();
		object_motion = rb->get_velocity_buffer(false);
	}

	RendererRD::GSR2::Cameras cameras;
	cameras.projection = scene_data->cam_projection;
	cameras.transform = scene_data->cam_transform;
	cameras.prev_projection = scene_data->prev_cam_projection;
	cameras.prev_transform = scene_data->prev_cam_transform;

	const uint64_t frame = RSG::rasterizer->get_frame_number();
	bool reset = state.last_frame == UINT64_MAX || frame != state.last_frame + 1;
	state.last_frame = frame;
	state.still_frames = cameras.same() && !reset ? state.still_frames + 1 : 0;

	const Size2i render_size = p_render_data->render_region == Rect2i() ? rb->get_internal_size() : p_render_data->render_region.size;
	// In pixels of the part drawn, within ±0.5.
	const Vector2 jitter = scene_data->taa_jitter * Vector2(render_size) * 0.5f;

#ifdef METAL_MFXTEMPORAL_ENABLED
	if (rb->get_scaling_3d_mode() == RSE::VIEWPORT_SCALING_3D_MODE_METALFX_TEMPORAL) {
		if (mfx_temporal_effect == nullptr) {
			mfx_temporal_effect = memnew(RendererRD::MFXTemporalEffect);
		}
		const bool dynamic_content = GLOBAL_GET_CACHED(bool, "rendering/scaling_3d/dynamic_resolution");
		reset = rb_data->ensure_mfx_temporal(mfx_temporal_effect, dynamic_content) || reset;

		RENDER_TIMESTAMP("Camera Motion");
		RID motion = rb->create_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_MOTION, RenderSceneBuffersRD::get_velocity_format(), RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT);
		gsr2->motion(rb, cameras, object_motion, motion);

		RENDER_TIMESTAMP("MetalFX Temporal");
		rd->draw_command_begin_label("MetalFX Temporal");
		RendererRD::MFXTemporalEffect::Params params;
		params.src = rb->get_internal_texture();
		params.depth = rb->get_depth_texture();
		params.motion = motion;
		if (RSG::camera_attributes->camera_attributes_uses_auto_exposure(p_render_data->camera_attributes)) {
			params.exposure = luminance->get_current_luminance_buffer(rb);
		}
		params.dst = rb->get_upscaled_texture();
		params.jitter_offset = jitter;
		if (dynamic_content) {
			params.content_size = render_size;
		}
		params.reset = reset;
		mfx_temporal_effect->process(rb_data->upscaling.mfx_context, params);
		rd->draw_command_end_label();
		rendering_perf_features[PERF_TEMPORAL_UPSCALES].fetch_add(1, std::memory_order_relaxed);
		return;
	}
#endif

	RENDER_TIMESTAMP("GSR 2 Convert");
	rd->draw_command_begin_label("Snapdragon GSR 2");
	RID motion_edge = rb->create_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_MOTION, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT);
	// Kept for a frame once something moves by itself: what it uncovers shows in the difference.
	RID last_motion_edge;
	const Vector2 last_part = reset ? Vector2() : state.last_part;
	state.last_part = moving > 0 ? Vector2(render_size) / Vector2(rb->get_internal_size()) : Vector2();
	if (moving > 0 || last_part != Vector2()) {
		rb->create_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_LAST_MOTION, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT);
		rb->swap_textures(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_MOTION, RB_SCOPE_MOBILE, RB_TEX_UPSCALER_LAST_MOTION);
		motion_edge = rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_MOTION);
		if (last_part != Vector2()) {
			last_motion_edge = rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_LAST_MOTION);
		}
	}
	gsr2->convert(rb, cameras, object_motion, motion_edge);

	RENDER_TIMESTAMP("GSR 2 Upscale");
	const RD::TextureFormat output_format = rd->texture_get_format(rb->get_upscaled_texture());
	if (!rb->has_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_HISTORY)) {
		rb->create_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_HISTORY, output_format.format, output_format.usage_bits, RD::TEXTURE_SAMPLES_1, rb->get_target_size());
		reset = true;
	}
	// The last output becomes the history, unless it was copied there before a pass drew over it.
	if (!state.history_copied) {
		rb->swap_textures(RB_SCOPE_BUFFERS, RB_TEX_COLOR_UPSCALED, RB_SCOPE_MOBILE, RB_TEX_UPSCALER_HISTORY);
	}

	RendererRD::GSR2::Params params;
	params.color = rb->get_internal_texture();
	params.motion_edge = motion_edge;
	params.history = rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_UPSCALER_HISTORY);
	params.last_motion_edge = last_motion_edge;
	params.last_part = last_part;
	params.output = rb->get_upscaled_texture();
	params.jitter = jitter;
	params.still = state.still_frames > UPSCALER_STILL_FRAMES;
	params.reset = reset;
	params.alpha = p_render_data->transparent_bg;
	gsr2->upscale(rb, params);

	// Depth of field draws over the upscaled picture: the next frame's history is the sharp one.
	state.history_copied = RSG::camera_attributes->camera_attributes_uses_dof(p_render_data->camera_attributes);
	if (state.history_copied) {
		copy_effects->copy_to_fb_rect(params.output, FramebufferCacheRD::get_singleton()->get_cache(params.history), Rect2i(Point2i(), rb->get_target_size()));
	}
	rd->draw_command_end_label();
	rendering_perf_features[PERF_TEMPORAL_UPSCALES].fetch_add(1, std::memory_order_relaxed);
}
