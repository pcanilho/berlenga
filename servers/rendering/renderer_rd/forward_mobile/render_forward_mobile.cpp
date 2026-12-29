/**************************************************************************/
/*  render_forward_mobile.cpp                                             */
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

#include "render_forward_mobile.h"

#include "core/config/project_settings.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/camera_cutout_reach.h"
#include "servers/rendering/renderer_rd/cluster_builder_rd.h"
#include "servers/rendering/renderer_rd/environment/fog.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_default.h"
#include "servers/rendering/storage/ltc_lut.gen.h"

#ifndef XR_DISABLED
#include "servers/xr/xr_interface.h"
#include "servers/xr/xr_server.h"
#endif

#include "modules/modules_enabled.gen.h"
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
#include "modules/texture_streaming/texture_streaming.h"
#endif

#define PRELOAD_PIPELINES_ON_SURFACE_CACHE_CONSTRUCTION 1

using namespace RendererSceneRenderImplementation;

// get_sss_fb()'s targets: 16-bit floats, whatever the main color's format, for the strength's sign and dark skin.
static constexpr RD::DataFormat SSS_DIFFUSE_FORMAT = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
static constexpr uint32_t SSS_DIFFUSE_USAGE = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
static constexpr uint32_t SSS_DIFFUSE_MSAA_USAGE = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;

RendererRD::ForwardID RenderForwardMobile::ForwardIDStorageMobile::allocate_forward_id(RendererRD::ForwardIDType p_type) {
	int32_t index = -1;
	for (uint32_t i = 0; i < forward_id_allocators[p_type].allocations.size(); i++) {
		if (forward_id_allocators[p_type].allocations[i] == false) {
			index = i;
			break;
		}
	}

	if (index == -1) {
		index = forward_id_allocators[p_type].allocations.size();
		forward_id_allocators[p_type].allocations.push_back(true);
		forward_id_allocators[p_type].map.push_back(0xFF);
		forward_id_allocators[p_type].last_pass.push_back(0);
	} else {
		forward_id_allocators[p_type].allocations[index] = true;
	}

	return index;
}
void RenderForwardMobile::ForwardIDStorageMobile::free_forward_id(RendererRD::ForwardIDType p_type, RendererRD::ForwardID p_id) {
	ERR_FAIL_INDEX(p_id, (RendererRD::ForwardID)forward_id_allocators[p_type].allocations.size());
	forward_id_allocators[p_type].allocations[p_id] = false;
}

void RenderForwardMobile::ForwardIDStorageMobile::map_forward_id(RendererRD::ForwardIDType p_type, RendererRD::ForwardID p_id, uint32_t p_index, uint64_t p_last_pass) {
	forward_id_allocators[p_type].map[p_id] = p_index;
	forward_id_allocators[p_type].last_pass[p_id] = p_last_pass;
}

void RenderForwardMobile::fill_push_constant_instance_indices(SceneState::InstanceData *p_instance_data, const GeometryInstanceForwardMobile *p_instance) {
	uint64_t current_frame = RSG::rasterizer->get_frame_number();

	p_instance_data->omni_lights[0] = 0xFFFFFFFF;
	p_instance_data->omni_lights[1] = 0xFFFFFFFF;

	uint32_t idx = 0;
	for (uint32_t i = 0; i < p_instance->omni_light_count; i++) {
		uint32_t ofs = idx < 4 ? 0 : 1;
		uint32_t shift = (idx & 0x3) << 3;
		uint32_t mask = ~(0xFF << shift);

		if (forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_OMNI_LIGHT].last_pass[p_instance->omni_lights[i]] == current_frame) {
			p_instance_data->omni_lights[ofs] &= mask;
			p_instance_data->omni_lights[ofs] |= uint32_t(forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_OMNI_LIGHT].map[p_instance->omni_lights[i]]) << shift;
			idx++;
		}
	}

	p_instance_data->spot_lights[0] = 0xFFFFFFFF;
	p_instance_data->spot_lights[1] = 0xFFFFFFFF;

	idx = 0;
	for (uint32_t i = 0; i < p_instance->spot_light_count; i++) {
		uint32_t ofs = idx < 4 ? 0 : 1;
		uint32_t shift = (idx & 0x3) << 3;
		uint32_t mask = ~(0xFF << shift);
		if (forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_SPOT_LIGHT].last_pass[p_instance->spot_lights[i]] == current_frame) {
			p_instance_data->spot_lights[ofs] &= mask;
			p_instance_data->spot_lights[ofs] |= uint32_t(forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_SPOT_LIGHT].map[p_instance->spot_lights[i]]) << shift;
			idx++;
		}
	}

	p_instance_data->area_lights[0] = 0xFFFFFFFF;
	p_instance_data->area_lights[1] = 0xFFFFFFFF;

	idx = 0;
	for (uint32_t i = 0; i < p_instance->area_light_count; i++) {
		uint32_t ofs = idx < 4 ? 0 : 1;
		uint32_t shift = (idx & 0x3) << 3;
		uint32_t mask = ~(0xFF << shift);
		if (forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_AREA_LIGHT].last_pass[p_instance->area_lights[i]] == current_frame) {
			p_instance_data->area_lights[ofs] &= mask;
			p_instance_data->area_lights[ofs] |= uint32_t(forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_AREA_LIGHT].map[p_instance->area_lights[i]]) << shift;
			idx++;
		}
	}

	p_instance_data->decals[0] = 0xFFFFFFFF;
	p_instance_data->decals[1] = 0xFFFFFFFF;

	idx = 0;
	for (uint32_t i = 0; i < p_instance->decals_count; i++) {
		uint32_t ofs = idx < 4 ? 0 : 1;
		uint32_t shift = (idx & 0x3) << 3;
		uint32_t mask = ~(0xFF << shift);
		if (forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_DECAL].last_pass[p_instance->decals[i]] == current_frame) {
			p_instance_data->decals[ofs] &= mask;
			p_instance_data->decals[ofs] |= uint32_t(forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_DECAL].map[p_instance->decals[i]]) << shift;
			idx++;
		}
	}

	p_instance_data->reflection_probes[0] = 0xFFFFFFFF;
	p_instance_data->reflection_probes[1] = 0xFFFFFFFF;

	ForwardIDByMapSort sorted_reflection_probes[MAX_RDL_CULL];
	for (uint32_t i = 0; i < p_instance->reflection_probe_count; i++) {
		sorted_reflection_probes[i].forward_id = p_instance->reflection_probes[i];
		sorted_reflection_probes[i].map = forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_REFLECTION_PROBE].map[p_instance->reflection_probes[i]];
	}

	SortArray<ForwardIDByMapSort> sort_array;
	sort_array.sort(sorted_reflection_probes, p_instance->reflection_probe_count);

	idx = 0;
	for (uint32_t i = 0; i < p_instance->reflection_probe_count; i++) {
		uint32_t ofs = idx < 4 ? 0 : 1;
		uint32_t shift = (idx & 0x3) << 3;
		uint32_t mask = ~(0xFF << shift);
		if (forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_REFLECTION_PROBE].last_pass[sorted_reflection_probes[i].forward_id] == current_frame) {
			p_instance_data->reflection_probes[ofs] &= mask;
			p_instance_data->reflection_probes[ofs] |= uint32_t(forward_id_storage_mobile->forward_id_allocators[RendererRD::FORWARD_ID_TYPE_REFLECTION_PROBE].map[sorted_reflection_probes[i].forward_id]) << shift;
			idx++;
		}
	}
}

/* Render buffer */

void RenderForwardMobile::RenderBufferDataForwardMobile::free_data() {
	if (fog_cluster_builder) {
		memdelete(fog_cluster_builder);
		fog_cluster_builder = nullptr;
	}
	// this should already be done but JIC..
	if (render_buffers) {
		render_buffers->clear_context(RB_SCOPE_MOBILE);
	}
#ifdef METAL_MFXTEMPORAL_ENABLED
	if (upscaling.mfx_context) {
		memdelete(upscaling.mfx_context);
	}
#endif
	upscaling = Upscaling(); // The history went with them.
	const uint32_t next_read = occlusion.next_read; // Counts on their way back find nothing of theirs.
	occlusion = Occlusion(); // Its pyramid went with them.
	occlusion.next_read = next_read;
}

RenderForwardMobile::RenderBufferDataForwardMobile::~RenderBufferDataForwardMobile() {
	if (fog_cluster_builder) {
		memdelete(fog_cluster_builder);
		fog_cluster_builder = nullptr;
	}
}

void RenderForwardMobile::RenderBufferDataForwardMobile::configure(RenderSceneBuffersRD *p_render_buffers) {
	if (render_buffers) {
		// JIC
		free_data();
	}

	render_buffers = p_render_buffers;
	ERR_FAIL_NULL(render_buffers); // Huh? really?
}

RID RendererSceneRenderImplementation::RenderForwardMobile::RenderBufferDataForwardMobile::get_depth_prepass_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());

	// One sample with MSAA too: the compute passes read one, and the opaque pass then clears its own multisampled depth
	// inside the tile memory. Storing and loading all samples between the two is 32 bytes a pixel at 4x.
	Vector<RID> textures;
	textures.push_back(render_buffers->get_depth_texture());

	Vector<RD::FramebufferPass> passes;
	RD::FramebufferPass pass;
	pass.depth_attachment = 0;
	passes.push_back(pass);

	return FramebufferCacheRD::get_singleton()->get_cache_multipass(textures, passes, render_buffers->get_view_count());
}

RID RendererSceneRenderImplementation::RenderForwardMobile::RenderBufferDataForwardMobile::get_sss_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());

	const uint32_t view_count = render_buffers->get_view_count();
	const bool use_msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;
	const Size2i size = render_buffers->get_internal_size();
	const RID diffuse = render_buffers->create_texture(RB_SCOPE_MOBILE, RB_TEX_SSS_DIFFUSE, SSS_DIFFUSE_FORMAT, SSS_DIFFUSE_USAGE, RD::TEXTURE_SAMPLES_1, size, view_count);

	Vector<RID> textures;
	RD::FramebufferPass pass;
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;
	if (use_msaa) {
		textures.push_back(render_buffers->create_texture(RB_SCOPE_MOBILE, RB_TEX_SSS_DIFFUSE_MSAA, SSS_DIFFUSE_FORMAT, SSS_DIFFUSE_MSAA_USAGE, render_buffers->get_texture_samples(), size, view_count, 1, true, true));
		textures.push_back(render_buffers->get_depth_msaa());
		textures.push_back(diffuse);
		pass.resolve_attachments.push_back(2);
	} else {
		textures.push_back(diffuse);
		textures.push_back(render_buffers->get_depth_texture());
	}

	return FramebufferCacheRD::get_singleton()->get_cache_multipass(textures, Vector<RD::FramebufferPass>({ pass }), view_count);
}

static constexpr uint32_t SHADE_ONCE_USAGE = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT;
static constexpr RD::DataFormat SHADE_ONCE_DEPTH_FORMAT = RD::DATA_FORMAT_D32_SFLOAT;

static RD::DataFormat _shade_once_format(const SceneShaderForwardMobile::ShaderData *p_shader, uint32_t p_target) {
	if (p_target == 0) {
		return p_shader->shade_once_depth_pair ? RD::DATA_FORMAT_R32G32_SFLOAT : RD::DATA_FORMAT_R32_SFLOAT;
	}
	return (p_shader->shade_once_half_mask & (1u << p_target)) ? RD::DATA_FORMAT_R16G16B16A16_SFLOAT : RD::DATA_FORMAT_R32G32B32A32_SFLOAT;
}

RID RendererSceneRenderImplementation::RenderForwardMobile::RenderBufferDataForwardMobile::get_shade_once_fb(const SceneShaderForwardMobile::ShaderData *p_shader, Vector<RID> &r_textures) {
	ERR_FAIL_NULL_V(render_buffers, RID());

	const Size2i size = render_buffers->get_internal_size();
	r_textures.clear();
	for (uint32_t i = 0; i < p_shader->shade_once_targets; i++) {
		const RD::DataFormat format = _shade_once_format(p_shader, i);
		r_textures.push_back(render_buffers->create_texture(RB_SCOPE_MOBILE, "shade_once_" + itos(i) + "_" + itos(format), format, SHADE_ONCE_USAGE, RD::TEXTURE_SAMPLES_1, size, 1));
	}
	RD::FramebufferPass pass;
	for (int i = 0; i < r_textures.size(); i++) {
		pass.color_attachments.push_back(i);
	}
	pass.depth_attachment = r_textures.size();
	Vector<RID> attachments = r_textures;
	attachments.push_back(render_buffers->create_texture(RB_SCOPE_MOBILE, RB_TEX_SHADE_ONCE_DEPTH, SHADE_ONCE_DEPTH_FORMAT, RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, RD::TEXTURE_SAMPLES_1, size, 1, 1, true, true));
	return FramebufferCacheRD::get_singleton()->get_cache_multipass(attachments, Vector<RD::FramebufferPass>({ pass }), 1);
}

RID RendererSceneRenderImplementation::RenderForwardMobile::RenderBufferDataForwardMobile::get_half_size_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());

	using RendererRD::HalfSizeBlend;
	const uint32_t view_count = render_buffers->get_view_count();
	const Size2i size = HalfSizeBlend::half_of(render_buffers->get_internal_size());
	Vector<RID> textures;
	textures.push_back(render_buffers->create_texture(RB_SCOPE_MOBILE, RB_TEX_HALF_SIZE_COLOR, HalfSizeBlend::COLOR_FORMAT, HalfSizeBlend::COLOR_USAGE, RD::TEXTURE_SAMPLES_1, size, view_count));
	textures.push_back(render_buffers->create_texture(RB_SCOPE_MOBILE, RB_TEX_HALF_SIZE_DEPTH, HalfSizeBlend::DEPTH_FORMAT, HalfSizeBlend::DEPTH_USAGE, RD::TEXTURE_SAMPLES_1, size, view_count));
	RD::FramebufferPass pass;
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;
	return FramebufferCacheRD::get_singleton()->get_cache_multipass(textures, Vector<RD::FramebufferPass>({ pass }), view_count);
}

RID RendererSceneRenderImplementation::RenderForwardMobile::RenderBufferDataForwardMobile::get_motion_vectors_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());

	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	ERR_FAIL_NULL_V(texture_storage, RID());

	RID velocity = render_buffers->get_velocity_buffer(false);
	RID velocity_depth = render_buffers->get_velocity_depth_buffer();

	if (velocity.is_valid() && velocity_depth.is_valid()) {
		Vector<RID> textures;
		textures.push_back(velocity);
		textures.push_back(velocity_depth);

		Vector<RD::FramebufferPass> passes;
		RD::FramebufferPass pass;
		pass.color_attachments.push_back(0);
		pass.depth_attachment = 1;
		passes.push_back(pass);

		uint32_t view_count = render_buffers->get_view_count();

		return FramebufferCacheRD::get_singleton()->get_cache_multipass(textures, passes, view_count);
	}

	return RID();
}

// The 2D buffer the tonemap's subpass draws into.
static bool _render_target_drawn_msaa(RID p_render_target, uint32_t p_view_count) {
	return p_view_count <= 1 && RendererRD::TextureStorage::get_singleton()->render_target_get_msaa(p_render_target) != RSE::VIEWPORT_MSAA_DISABLED;
}

static RID _render_target_drawn_texture(RID p_render_target, uint32_t p_view_count) {
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	return _render_target_drawn_msaa(p_render_target, p_view_count) ? texture_storage->render_target_get_rd_texture_msaa(p_render_target) : texture_storage->render_target_get_rd_texture(p_render_target);
}

RID RenderForwardMobile::RenderBufferDataForwardMobile::get_color_fbs(FramebufferConfigType p_config_type, bool p_resolve_depth) {
	ERR_FAIL_NULL_V(render_buffers, RID());

	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	ERR_FAIL_NULL_V(texture_storage, RID());

	// We use our framebuffer cache here instead of building these in RenderBufferDataForwardMobile::configure
	// This approach ensures we only build the framebuffers we actually need for this viewport.
	// In the (near) future this means that if we cycle through a texture chain for our render target, we'll also support
	// this.

	RSE::ViewportMSAA msaa_3d = render_buffers->get_msaa_3d();
	bool use_msaa = msaa_3d != RSE::VIEWPORT_MSAA_DISABLED;

	uint32_t view_count = render_buffers->get_view_count();

	RID vrs_texture;
#ifndef XR_DISABLED
	if (render_buffers->get_vrs_mode() == RSE::VIEWPORT_VRS_XR) {
		Ref<XRInterface> interface = XRServer::get_singleton()->get_primary_interface();
		if (interface.is_valid() && RD::get_singleton()->vrs_get_method() == RD::VRS_METHOD_FRAGMENT_DENSITY_MAP && interface->get_vrs_texture_format() == XRInterface::XR_VRS_TEXTURE_FORMAT_FRAGMENT_DENSITY_MAP) {
			vrs_texture = interface->get_vrs_texture();
		}
	}
#endif // XR_DISABLED
	if (vrs_texture.is_null() && render_buffers->has_texture(RB_SCOPE_VRS, RB_TEXTURE)) {
		vrs_texture = render_buffers->get_texture(RB_SCOPE_VRS, RB_TEXTURE);
	}

	Vector<RID> textures;
	int color_buffer_id = 0;
	int depth_buffer_id = 1;
	const bool subsampled = p_config_type == FB_CONFIG_RENDER_AND_POST_PASS && vrs_texture.is_valid() && texture_storage->render_target_is_subsampled_enabled(render_buffers->get_render_target());
	if (!subsampled && RD::get_singleton()->vrs_needs_subsampled_images()) {
		vrs_texture = RID(); // This pass draws into ordinary images: at the full rate, then.
	}
	if (subsampled) {
		textures.push_back(use_msaa ? render_buffers->get_color_msaa_subsampled() : render_buffers->get_color_subsampled()); // 0 - color buffer.
		textures.push_back(use_msaa ? render_buffers->get_depth_msaa_subsampled() : render_buffers->get_depth_subsampled()); // 1 - depth buffer.
	} else {
		textures.push_back(use_msaa ? render_buffers->get_color_msaa() : render_buffers->get_internal_texture()); // 0 - color buffer.
		textures.push_back(use_msaa ? render_buffers->get_depth_msaa() : render_buffers->get_depth_texture()); // 1 - depth buffer.
	}
	if (vrs_texture.is_valid()) {
		textures.push_back(vrs_texture); // 2 - vrs texture.
	}
	if (use_msaa) {
		color_buffer_id = textures.size();
		textures.push_back(render_buffers->get_internal_texture()); // Color buffer for resolve.
	}
	if (use_msaa && p_resolve_depth) {
		depth_buffer_id = textures.size();
		textures.push_back(render_buffers->get_depth_texture()); // Depth buffer for resolve.
	}

	// Now define our subpasses.
	Vector<RD::FramebufferPass> passes;

	switch (p_config_type) {
		case FB_CONFIG_RENDER_PASS: {
			RD::FramebufferPass pass;
			pass.color_attachments.push_back(0);
			pass.depth_attachment = 1;

			if (use_msaa) {
				// Add color resolve.
				pass.resolve_attachments.push_back(color_buffer_id);

				if (p_resolve_depth) {
					// Add depth resolve.
					pass.depth_resolve_attachment = depth_buffer_id;
				}
			}
			passes.push_back(pass);

			return FramebufferCacheRD::get_singleton()->get_cache_multipass(textures, passes, view_count);
		} break;

		case FB_CONFIG_RENDER_AND_POST_PASS: {
			Size2i target_size = render_buffers->get_target_size();
			Size2i internal_size = render_buffers->get_internal_size();

			// Can't do our blit pass if resolutions don't match, this should already have been checked.
			ERR_FAIL_COND_V(target_size != internal_size, RID());

			RD::FramebufferPass pass;
			pass.color_attachments.push_back(0);
			pass.depth_attachment = 1;

			if (use_msaa) {
				// Add color resolve.
				pass.resolve_attachments.push_back(color_buffer_id);

				if (p_resolve_depth) {
					// Add depth resolve.
					pass.depth_resolve_attachment = depth_buffer_id;
				}
			}

			passes.push_back(pass);

			// Add blit to 2D pass.
			RID render_target = render_buffers->get_render_target();
			ERR_FAIL_COND_V(render_target.is_null(), RID());
			if (_render_target_drawn_msaa(render_target, view_count)) {
				texture_storage->render_target_set_msaa_needs_resolve(render_target, true); // Make sure this gets resolved.
			}
			RID target_buffer = _render_target_drawn_texture(render_target, view_count);
			ERR_FAIL_COND_V(target_buffer.is_null(), RID());

			int target_buffer_id = textures.size();
			textures.push_back(target_buffer); // Target buffer.

			RD::FramebufferPass blit_pass;
			blit_pass.input_attachments.push_back(color_buffer_id); // Read from our (resolved) color buffer.
			blit_pass.color_attachments.push_back(target_buffer_id); // Write into our target buffer.
			// This doesn't need VRS or depth.
			passes.push_back(blit_pass);

			return FramebufferCacheRD::get_singleton()->get_cache_multipass(textures, passes, view_count);
		} break;
		default:
			break;
	};

	return RID();
}

RID RenderForwardMobile::reflection_probe_create_framebuffer(RID p_color, RID p_depth) {
	// Our attachments
	Vector<RID> attachments;
	attachments.push_back(p_color); // 0
	attachments.push_back(p_depth); // 1

	return RD::get_singleton()->framebuffer_create(attachments);
}

void RenderForwardMobile::setup_render_buffer_data(Ref<RenderSceneBuffersRD> p_render_buffers) {
	Ref<RenderBufferDataForwardMobile> data;
	data.instantiate();

	p_render_buffers->set_custom_data(RB_SCOPE_MOBILE, data);
}

// A surface of a mesh, drawn as it is with this (valid) shader.
void RenderForwardMobile::_mesh_generate_surface_pipelines(RID p_mesh, uint32_t p_surface, SceneShaderForwardMobile::ShaderData *p_shader, Vector<ShaderPipelinePair> *r_pipeline_pairs) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);
	void *mesh_surface = mesh_storage->mesh_get_surface(p_mesh, p_surface);
	void *mesh_surface_shadow = mesh_surface;
	SceneShaderForwardMobile::ShaderData *shader_shadow = p_shader;
	if (p_shader->uses_shared_shadow_material()) {
		SceneShaderForwardMobile::MaterialData *material_shadow = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(scene_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (material_shadow != nullptr) {
			shader_shadow = material_shadow->shader_data;
			if (shadow_mesh.is_valid()) {
				mesh_surface_shadow = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
			}
		}
	}

	SurfacePipelineData surface;
	surface.mesh_surface = mesh_surface;
	surface.mesh_surface_shadow = mesh_surface_shadow;
	surface.shader = p_shader;
	surface.shader_shadow = shader_shadow;
	surface.instanced = mesh_storage->mesh_needs_instance(p_mesh, true);
	surface.uses_opaque = !p_shader->uses_alpha_pass();
	surface.uses_transparent = p_shader->uses_alpha_pass();
	surface.uses_depth = surface.uses_opaque || (surface.uses_transparent && p_shader->uses_depth_in_alpha_pass());
	surface.can_use_lightmap = mesh_storage->mesh_surface_get_format(mesh_surface) & RSE::ARRAY_FORMAT_TEX_UV2;
	_mesh_compile_pipelines_for_surface(surface, _pipeline_data_for(RID()), RSE::PIPELINE_SOURCE_MESH, r_pipeline_pairs);
}

void RenderForwardMobile::mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	uint32_t surface_count = 0;
	const RID *materials = mesh_storage->mesh_get_surface_count_and_materials(p_mesh, surface_count);
	Vector<ShaderPipelinePair> pipeline_pairs;
	for (uint32_t i = 0; i < surface_count; i++) {
		if (materials[i].is_null()) {
			continue;
		}

		SceneShaderForwardMobile::MaterialData *material = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(materials[i], RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (material == nullptr || !material->shader_data->is_valid()) {
			continue;
		}
		_mesh_generate_surface_pipelines(p_mesh, i, material->shader_data, &pipeline_pairs);
	}

	// Try to wait for all the pipelines that were compiled. This will force the loader to wait on all ubershader pipelines to be ready.
	if (!p_background_compilation && !pipeline_pairs.is_empty()) {
		for (ShaderPipelinePair pair : pipeline_pairs) {
			pair.first->pipeline_hash_map.wait_for_pipeline(pair.second.hash());
		}
	}
}

uint32_t RenderForwardMobile::get_pipeline_compilations(RSE::PipelineSource p_source) {
	return scene_shader.get_pipeline_compilations(p_source);
}

void RenderForwardMobile::enable_features(BitField<FeatureBits> p_feature_bits) {
	if (p_feature_bits.has_flag(FEATURE_ADVANCED_BIT)) {
		// What a game can turn on while it runs (a quality step, a script), so no scene tells beforehand. Before the
		// precisions, which take these groups along.
		scene_shader.enable_depth_shader_group();
		scene_shader.enable_motion_shader_group();
		_ensure_ss_effects();
		_ensure_screen_space_shadows();
		_ensure_gsr2();
	}

	if (p_feature_bits.has_flag(FEATURE_FP32_BIT)) {
		scene_shader.enable_fp32_shader_group();
	}

	if (p_feature_bits.has_flag(FEATURE_FP16_BIT)) {
		scene_shader.enable_fp16_shader_group();
	}

	if (p_feature_bits.has_flag(FEATURE_MULTIVIEW_BIT)) {
		scene_shader.enable_multiview_shader_group();
	}

	scene_shader.set_baked_precisions(p_feature_bits.has_flag(FEATURE_FP32_BIT), p_feature_bits.has_flag(FEATURE_FP16_BIT));

	if (p_feature_bits.has_flag(FEATURE_VRS_BIT)) {
		gi.enable_vrs_shader_group();
	}

	if (p_feature_bits.has_flag(FEATURE_FOG_ATOMICS_BIT)) {
		RendererRD::Fog::get_singleton()->enable_atomics_shader_group();
	}
}

String RenderForwardMobile::get_name() const {
	return "forward_mobile";
}

bool RenderForwardMobile::free(RID p_rid) {
	if (RendererSceneRenderRD::free(p_rid)) {
		return true;
	}
	return false;
}

void RenderForwardMobile::update() {
	RendererSceneRenderRD::update();
	_update_global_pipeline_data_requirements_from_project();
	_update_global_pipeline_data_requirements_from_light_storage();
}

/* Render functions */

RD::DataFormat RenderForwardMobile::_render_buffers_get_preferred_color_format() {
	return color_format;
}

RD::DataFormat RenderForwardMobile::_render_buffers_get_alpha_color_format() {
	return RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32;
}

RD::DataFormat RenderForwardMobile::_render_buffers_get_map_color_format() {
	return color_format;
}

RD::DataFormat RenderForwardMobile::_choose_color_format() {
	// 32 bits a pixel either way: that keeps the framebuffer compression of phones (Mali compresses 64 bits only from
	// the G710). See docs/ideas/mobile-color-format.md.
	const int setting = GLOBAL_GET("rendering/viewport/mobile_color_format");
	if (setting == 1) {
		return RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32;
	}

	const RD::DataFormat float_format = RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32;
	if (!RD::get_singleton()->texture_is_format_supported_for_usage(float_format, RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_INPUT_ATTACHMENT_BIT)) {
		return RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32;
	}

	if (setting == 0) {
		// Mali before Valhall (up to 2019) can't compress the float format, so there it would cost bandwidth.
		const String device = RD::get_singleton()->get_device_name();
		for (const char *old_mali : { "Mali-T", "Mali-G31", "Mali-G51", "Mali-G52", "Mali-G71", "Mali-G72", "Mali-G76" }) {
			const int at = device.find(old_mali);
			// "Mali-G71", but not "Mali-G710": the newer ones have a digit more. (All of the T series are old.)
			if (at >= 0 && (device[at + strlen(old_mali) - 1] == 'T' || !is_digit(device[at + strlen(old_mali)]))) {
				return RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32;
			}
		}
	}
	return float_format;
}

bool RenderForwardMobile::_render_buffers_can_be_storage() {
	// Doesn't support storage
	return false;
}

RID RenderForwardMobile::_setup_render_pass_uniform_set(RenderListType p_render_list, const RenderDataRD *p_render_data, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, bool p_use_directional_shadow_atlas, uint32_t p_pass_offset, const RID *p_sdfgi_targets) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	bool is_multiview = false;

	Ref<RenderBufferDataForwardMobile> rb_data;
	Ref<RenderSceneBuffersRD> rb;
	if (p_render_data && p_render_data->render_buffers.is_valid()) {
		rb = p_render_data->render_buffers;
		is_multiview = rb->get_view_count() > 1;
		if (rb->has_custom_data(RB_SCOPE_MOBILE)) {
			// Our forward mobile custom data buffer will only be available when we're rendering our normal view.
			// This will not be available when rendering reflection probes.
			rb_data = rb->get_custom_data(RB_SCOPE_MOBILE);
		}
	}

	// default render buffer and scene state uniform set
	// loaded into set 1

	thread_local LocalVector<RD::Uniform> uniforms;
	uniforms.clear();

	{
		RD::Uniform u;
		u.binding = 0;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER_DYNAMIC;
		// Negative on purpose. We've created multiple uniform_buffers by calling prepare_for_upload()
		// many times in a row, now we must reference those.
		// We use 0u - p_pass_offset instead of -p_pass_offset to make MSVC warnings shut up.
		// See the "Tricks" section of MultiUmaBuffer documentation.
		u.append_id(scene_state.uniform_buffers._get(uint32_t(0u - p_pass_offset)));
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 1;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC;
		if (scene_state.instance_buffer[p_render_list].get_size(0u) == 0u) {
			// Any buffer will do since it's not used, so just create one.
			// We can't use scene_shader.default_vec4_xform_buffer because it's not dynamic.
			scene_state.instance_buffer[p_render_list].set_storage_size(0u, INSTANCE_DATA_BUFFER_MIN_SIZE * sizeof(SceneState::InstanceData));
			scene_state.instance_buffer[p_render_list].prepare_for_upload();
		}
		RID instance_buffer = scene_state.instance_buffer[p_render_list]._get(0u);
		u.append_id(instance_buffer);
		uniforms.push_back(u);
	}

	{
		RID radiance_texture;
		if (p_radiance_texture.is_valid()) {
			radiance_texture = p_radiance_texture;
		} else {
			radiance_texture = texture_storage->texture_rd_get_default(is_using_radiance_octmap_array() ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		}
		RD::Uniform u;
		u.binding = 2;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(radiance_texture);
		uniforms.push_back(u);
	}

	{
		RID ref_texture = (p_render_data && p_render_data->reflection_atlas.is_valid()) ? light_storage->reflection_atlas_get_texture(p_render_data->reflection_atlas) : RID();
		RD::Uniform u;
		u.binding = 3;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		if (ref_texture.is_valid()) {
			u.append_id(ref_texture);
		} else {
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK));
		}
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 4;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture;
		if (p_render_data && p_render_data->shadow_atlas.is_valid()) {
			texture = light_storage->shadow_atlas_get_texture(p_render_data->shadow_atlas);
		}
		if (!texture.is_valid()) {
			texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
		}
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 5;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		if (p_use_directional_shadow_atlas && light_storage->directional_shadow_get_texture().is_valid()) {
			u.append_id(light_storage->directional_shadow_get_texture());
		} else {
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH));
		}
		uniforms.push_back(u);
	}

	/* we have limited ability to keep textures like this so we're moving this to a set we change before drawing geometry and just pushing the needed texture in */
	{
		Vector<RID> textures;
		textures.resize(scene_state.max_lightmaps * 2);

		RID default_tex = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_WHITE);
		for (uint32_t i = 0; i < scene_state.max_lightmaps * 2; i++) {
			uint32_t current_lightmap_index = i < scene_state.max_lightmaps ? i : i - scene_state.max_lightmaps;

			if (p_render_data && current_lightmap_index < p_render_data->lightmaps->size()) {
				RID base = light_storage->lightmap_instance_get_lightmap((*p_render_data->lightmaps)[current_lightmap_index]);
				RID texture;

				if (i < scene_state.max_lightmaps) {
					// Lightmap
					texture = light_storage->lightmap_get_texture(base);
				} else {
					// Shadowmask
					texture = light_storage->shadowmask_get_texture(base);
				}

				if (texture.is_valid()) {
					RID rd_texture = texture_storage->texture_get_rd_texture(texture);
					textures.write[i] = rd_texture;
					continue;
				}
			}

			textures.write[i] = default_tex;
		}
		RD::Uniform u(RD::UNIFORM_TYPE_TEXTURE, 6, textures);
		uniforms.push_back(u);
	}

	/*
	{
		RD::Uniform u;
		u.binding = 7;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.ids.resize(MAX_VOXEL_GI_INSTANCESS);
		RID default_tex = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
		for (int i = 0; i < MAX_VOXEL_GI_INSTANCESS; i++) {
			if (i < (int)p_voxel_gi_instances.size()) {
				RID tex = gi.voxel_gi_instance_get_texture(p_voxel_gi_instances[i]);
				if (!tex.is_valid()) {
					tex = default_tex;
				}
				u.ids.write[i] = tex;
			} else {
				u.ids.write[i] = default_tex;
			}
		}

		uniforms.push_back(u);
	}
	*/

	{
		RD::Uniform u;
		u.binding = 9;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture;
		if (rb.is_valid() && rb->has_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH)) {
			texture = rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH);
		} else if (is_multiview) {
			texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_DEPTH);
		} else {
			texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
		}
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 10;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture = rb_data.is_valid() ? rb->get_back_buffer_texture() : RID();
		if (texture.is_null()) {
			if (is_multiview) {
				texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_DEPTH);
			} else {
				texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
			}
		}
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 39;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		const RID none = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		for (uint32_t i = 0; i < ShaderCompiler::SHADE_ONCE_MAX_TARGETS; i++) {
			u.append_id(p_render_list == RENDER_LIST_ALPHA && i < shade_once_textures.size() ? shade_once_textures[i] : none);
		}
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 11;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(decals_get_sampler(p_samplers));
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 12;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		RID sampler;
		switch (light_projectors_get_filter()) {
			case RSE::LIGHT_PROJECTOR_FILTER_NEAREST: {
				sampler = p_samplers.get_sampler(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} break;
			case RSE::LIGHT_PROJECTOR_FILTER_LINEAR: {
				sampler = p_samplers.get_sampler(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} break;
			case RSE::LIGHT_PROJECTOR_FILTER_NEAREST_MIPMAPS: {
				sampler = p_samplers.get_sampler(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} break;
			case RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS: {
				sampler = p_samplers.get_sampler(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} break;
			case RSE::LIGHT_PROJECTOR_FILTER_NEAREST_MIPMAPS_ANISOTROPIC: {
				sampler = p_samplers.get_sampler(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} break;
			case RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS_ANISOTROPIC: {
				sampler = p_samplers.get_sampler(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
			} break;
		}

		u.append_id(sampler);
		uniforms.push_back(u);
	}

	p_samplers.append_uniforms(uniforms, 13);

#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	{
		RD::Uniform u;
		u.binding = 25;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		RID feedback_buffer = TextureStreaming::get_singleton() ? TextureStreaming::get_singleton()->feedback_buffer_get_uniform_rid() : RID();
		if (feedback_buffer.is_null()) {
			feedback_buffer = scene_shader.default_material_feedback_buffer;
		}
		u.append_id(feedback_buffer);
		uniforms.push_back(u);
	}
#endif // MODULE_TEXTURE_STREAMING_ENABLED

	{
		RD::Uniform u;
		u.binding = 26;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID vfog;
		Ref<RendererRD::Fog::VolumetricFog> fog = (rb.is_valid() && p_render_data) ? RendererRD::Fog::get_active(rb.ptr(), p_render_data->environment) : Ref<RendererRD::Fog::VolumetricFog>();
		if (fog.is_valid()) {
			vfog = fog->fog_map;
		}
		if (vfog.is_null()) {
			vfog = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
		}
		u.append_id(vfog);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 27;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(volumetric_fog_noise_get_texture());
		uniforms.push_back(u);
	}

	{
		// Screen-space ambient occlusion (scene_forward_mobile_inc.glsl, binding 33); white when this view has none.
		RID ao = rb.is_valid() && rb->has_texture(RB_SCOPE_SSAO, RB_FINAL) ? rb->get_texture(RB_SCOPE_SSAO, RB_FINAL) : RID();
		if (ao.is_null()) {
			ao = texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_WHITE : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE);
		}
		RD::Uniform u(RD::UNIFORM_TYPE_TEXTURE, 33, ao);
		uniforms.push_back(u);
	}
	{
		// Screen-space sun shadows (scene_forward_mobile_inc.glsl, binding 37); white when this view has none.
		RID contact = rb.is_valid() && !is_multiview && rb->has_texture(RB_SCOPE_MOBILE, RB_TEX_SCREEN_SPACE_SHADOWS) ? rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_SCREEN_SPACE_SHADOWS) : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE);
		RD::Uniform u_contact(RD::UNIFORM_TYPE_TEXTURE, 38, contact);
		uniforms.push_back(u_contact);
	}

	{
		// SDFGI probes (scene_forward_mobile_inc.glsl, bindings 34-35); defaults when this view has no SDFGI.
		Ref<RendererRD::GI::SDFGI> sdfgi;
		if (sdfgi_supported && rb.is_valid() && rb->has_custom_data(RB_SCOPE_SDFGI) && p_render_data && p_render_data->reflection_probe.is_null()) {
			sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
		}
		RD::Uniform u_probes(RD::UNIFORM_TYPE_TEXTURE, 34, sdfgi.is_valid() ? sdfgi->lightprobe_texture : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK));
		uniforms.push_back(u_probes);
		RD::Uniform u_occlusion(RD::UNIFORM_TYPE_TEXTURE, 35, sdfgi.is_valid() ? sdfgi->occlusion_texture : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE));
		uniforms.push_back(u_occlusion);
	}
	{
		// The GPU-culled MultiMeshes' lists (scene_forward_mobile.glsl, binding 36; docs/ideas/mobile-multimesh-culling.md).
		RD::Uniform u_lists(RD::UNIFORM_TYPE_STORAGE_BUFFER, 36, _mm_cull_list_buffer());
		uniforms.push_back(u_lists);
	}
	if (page_feedback) {
		// Only the opaque list asks for pages: the others must not wait for its writes.
		RD::Uniform u_pages(RD::UNIFORM_TYPE_STORAGE_BUFFER, 37, p_render_list == RENDER_LIST_OPAQUE && p_render_data ? page_feedback->get_uniform_rid() : page_feedback->get_unused_uniform_rid());
		uniforms.push_back(u_pages);
	}

	if (p_sdfgi_targets) {
		// The SDF variant's voxel targets (scene_forward_mobile_inc.glsl, MODE_RENDER_SDF).
		for (uint32_t i = 0; i < 4; i++) {
			RD::Uniform u;
			u.binding = 28 + i;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(p_sdfgi_targets[i]);
			uniforms.push_back(u);
		}
		RD::Uniform u;
		u.binding = 32;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		u.append_id(sdfgi_region_ubo);
		uniforms.push_back(u);
		return UniformSetCacheRD::get_singleton()->get_cache_vec(scene_shader.default_shader_sdfgi_rd, RENDER_PASS_UNIFORM_SET, uniforms);
	}

	return UniformSetCacheRD::get_singleton()->get_cache_vec(scene_shader.get_default_shader_rd(is_multiview), RENDER_PASS_UNIFORM_SET, uniforms);
}

void RenderForwardMobile::_setup_lightmaps(const RenderDataRD *p_render_data, const PagedArray<RID> &p_lightmaps, const Transform3D &p_cam_transform) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	// This probably needs to change...
	scene_state.lightmaps_used = 0;
	for (int i = 0; i < (int)p_lightmaps.size(); i++) {
		if (i >= (int)scene_state.max_lightmaps) {
			break;
		}

		RID lightmap = light_storage->lightmap_instance_get_lightmap(p_lightmaps[i]);

		// Transform (for directional lightmaps).
		Basis to_lm = light_storage->lightmap_instance_get_transform(p_lightmaps[i]).basis.inverse() * p_cam_transform.basis;
		to_lm = to_lm.inverse().transposed(); //will transform normals
		RendererRD::MaterialStorage::store_transform_3x3(to_lm, scene_state.lightmaps[i].normal_xform);

		// Light texture size.
		Vector2i lightmap_size = light_storage->lightmap_get_light_texture_size(lightmap);
		scene_state.lightmaps[i].texture_size[0] = lightmap_size[0];
		scene_state.lightmaps[i].texture_size[1] = lightmap_size[1];

		// Exposure.
		scene_state.lightmaps[i].exposure_normalization = 1.0;
		scene_state.lightmaps[i].flags = light_storage->lightmap_get_shadowmask_mode(lightmap);
		if (p_render_data->camera_attributes.is_valid()) {
			float baked_exposure = light_storage->lightmap_get_baked_exposure_normalization(lightmap);
			float enf = RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
			scene_state.lightmaps[i].exposure_normalization = enf / baked_exposure;
		}

		scene_state.lightmap_ids[i] = p_lightmaps[i];
		scene_state.lightmap_has_sh[i] = light_storage->lightmap_uses_spherical_harmonics(lightmap);

		scene_state.lightmaps_used++;
	}
	if (scene_state.lightmaps_used > 0) {
		RD::get_singleton()->buffer_update(scene_state.lightmap_buffer, 0, sizeof(LightmapData) * scene_state.lightmaps_used, scene_state.lightmaps);
	}
}

void RenderForwardMobile::_pre_opaque_render(RenderDataRD *p_render_data) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	RENDER_TIMESTAMP("Setup Shadows");

	p_render_data->cube_shadows.clear();
	p_render_data->shadows.clear();
	p_render_data->directional_shadows.clear();

	float lod_distance_multiplier = p_render_data->scene_data->cam_projection.get_lod_multiplier();
	// Cached shadows (docs/ideas/mobile-shadow-caching.md): a cascade's texel LOD floor needs the camera's width in pixels.
	Size2i viewport_size = Size2i(1, 1);
	if (p_render_data->render_buffers.is_valid()) {
		viewport_size = p_render_data->render_buffers->get_internal_size();
	}
	{
		for (int i = 0; i < p_render_data->render_shadow_count; i++) {
			RID li = p_render_data->render_shadows[i].light;
			RID base = light_storage->light_instance_get_base_light(li);

			if (light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL) {
				p_render_data->directional_shadows.push_back(i);
			} else if (light_storage->light_get_type(base) == RSE::LIGHT_OMNI && light_storage->light_omni_get_shadow_mode(base) == RSE::LIGHT_OMNI_SHADOW_CUBE) {
				p_render_data->cube_shadows.push_back(i);
			} else {
				p_render_data->shadows.push_back(i);
			}
		}

		//cube shadows are rendered in their own way
		for (const int &index : p_render_data->cube_shadows) {
			_render_shadow_pass(p_render_data->render_shadows[index].light, p_render_data->shadow_atlas, p_render_data->render_shadows[index].pass, p_render_data->render_shadows[index].instances, lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, true, true, true, p_render_data->render_info, p_render_data->scene_data->cam_transform, &p_render_data->render_shadows[index], viewport_size);
		}

		if (p_render_data->directional_shadows.size()) {
			// Each cascade clears or fills its own square: clearing the whole atlas would also lose the far cascades kept
			// from the last frame (directional_shadow/far_cascades_every_other_frame).
			light_storage->update_directional_shadow_atlas();
		}
	}

	bool render_shadows = p_render_data->directional_shadows.size() || p_render_data->shadows.size();

	//prepare shadow rendering
	if (render_shadows) {
		RENDER_TIMESTAMP("Render Shadows");

		_render_shadow_begin();
		_mm_receiver_masks_upload(p_render_data);

		//render directional shadows
		for (uint32_t i = 0; i < p_render_data->directional_shadows.size(); i++) {
			_render_shadow_pass(p_render_data->render_shadows[p_render_data->directional_shadows[i]].light, p_render_data->shadow_atlas, p_render_data->render_shadows[p_render_data->directional_shadows[i]].pass, p_render_data->render_shadows[p_render_data->directional_shadows[i]].instances, lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, false, i == p_render_data->directional_shadows.size() - 1, true, p_render_data->render_info, p_render_data->scene_data->cam_transform, &p_render_data->render_shadows[p_render_data->directional_shadows[i]], viewport_size);
		}
		//render positional shadows
		for (uint32_t i = 0; i < p_render_data->shadows.size(); i++) {
			_render_shadow_pass(p_render_data->render_shadows[p_render_data->shadows[i]].light, p_render_data->shadow_atlas, p_render_data->render_shadows[p_render_data->shadows[i]].pass, p_render_data->render_shadows[p_render_data->shadows[i]].instances, lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, i == 0, i == p_render_data->shadows.size() - 1, true, p_render_data->render_info, p_render_data->scene_data->cam_transform, &p_render_data->render_shadows[p_render_data->shadows[i]], viewport_size);
		}

		_render_shadow_process();

		_render_shadow_end();
		mm_cull.receiver_mask_owner.clear();
	}
}

/* Volumetric fog (docs/ideas/mobile-volumetric-fog.md) */

void RenderForwardMobile::setup_added_light(const RSE::LightType p_type, const Transform3D &p_transform, float p_radius, float p_spot_aperture, const Vector2 &p_area_size) {
	// Mobile pairs lights per object; only the fog reads clusters, and only lights.
	if (current_fog_cluster_builder == nullptr) {
		return;
	}
	ClusterBuilderRD::LightType type;
	if (p_type == RSE::LIGHT_SPOT) {
		type = ClusterBuilderRD::LIGHT_TYPE_SPOT;
	} else if (p_type == RSE::LIGHT_OMNI) {
		type = ClusterBuilderRD::LIGHT_TYPE_OMNI;
	} else {
		type = ClusterBuilderRD::LIGHT_TYPE_AREA;
	}
	current_fog_cluster_builder->add_light(type, p_transform, p_radius, p_spot_aperture, p_area_size);
}

void RenderForwardMobile::_sdfgi_prepare(RenderDataRD *p_render_data) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (!sdfgi_supported || rb.is_null() || !rb->has_custom_data(RB_SCOPE_SDFGI) || p_render_data->reflection_probe.is_valid()) {
		return;
	}
	Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);

	if (p_render_data->sdfgi_update_data != nullptr) {
		RENDER_TIMESTAMP("Render SDFGI");
		float exposure_normalization = 1.0;
		if (p_render_data->camera_attributes.is_valid()) {
			exposure_normalization = RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
		}
		for (int i = 0; i < p_render_data->render_sdfgi_region_count; i++) {
			sdfgi->render_region(rb, p_render_data->render_sdfgi_regions[i].region, p_render_data->render_sdfgi_regions[i].instances, exposure_normalization);
		}
		if (p_render_data->sdfgi_update_data->update_static) {
			sdfgi->render_static_lights(p_render_data, rb, p_render_data->sdfgi_update_data->static_cascade_count, p_render_data->sdfgi_update_data->static_cascade_indices, p_render_data->sdfgi_update_data->static_positional_lights);
		}
	}

	// Last frame's integrated probes into the lookup texture, as Forward+ stores them before its shadows.
	sdfgi->store_probes();
	sdfgi->update_cascades();
	sdfgi->pre_process_gi(p_render_data->scene_data->cam_transform, p_render_data);
	sdfgi->update_light();
}

bool RenderForwardMobile::_ssao_wanted(const RenderDataRD *p_render_data) const {
	return p_render_data->render_buffers.is_valid() && p_render_data->reflection_probe.is_null() &&
			p_render_data->render_buffers->has_custom_data(RB_SCOPE_MOBILE) && is_environment(p_render_data->environment) &&
			environment_get_ssao_enabled(p_render_data->environment) && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_UNSHADED;
}

// rendering/lights_and_shadows/mobile/screen_space_shadows: 1 only where the ambient occlusion draws the depth prepass
// they need anyway, 2 also where they are its only reader. BERLENGA_SCREEN_SPACE_SHADOWS=0/1: off, or as 2.
bool RenderForwardMobile::_screen_space_shadows_wanted(const RenderDataRD *p_render_data, bool p_has_prepass) const {
	static const String env = OS::get_singleton()->get_environment("BERLENGA_SCREEN_SPACE_SHADOWS");
	const int mode = env.is_empty() ? (GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/screen_space_shadows") ? GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/mobile/screen_space_shadows") : 0) : (env == "0" ? 0 : 2);
	if (mode == 0 || (mode == 1 && !p_has_prepass) || p_render_data->directional_light_count == 0) {
		return false;
	}
	if (p_render_data->render_buffers.is_null() || p_render_data->reflection_probe.is_valid() || p_render_data->render_buffers->get_view_count() != 1 || !p_render_data->render_buffers->has_custom_data(RB_SCOPE_MOBILE) || get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
		return false;
	}
	Vector3 to_light;
	float shadow_opacity = 0.0;
	return RendererRD::LightStorage::get_singleton()->get_directional_light_to_light(0, to_light, shadow_opacity) && shadow_opacity > 0.001;
}

// The thin casters' pixels the depth prepass marked, off the stencil and, with p_mask, into a texture: that, or null.
RID RenderForwardMobile::_take_thin_casters(RenderDataRD *p_render_data, bool p_mask) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (!scene_state.used_thin_casters || rb->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED || rb->get_view_count() != 1 || (!p_mask && !scene_state.used_stencil)) {
		return RID();
	}
	RID mask;
	if (p_mask) {
		if (!rb->has_texture(RB_SCOPE_MOBILE, RB_TEX_THIN_CASTERS)) {
			rb->create_texture(RB_SCOPE_MOBILE, RB_TEX_THIN_CASTERS, RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1, rb->get_internal_size());
		}
		mask = rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_THIN_CASTERS);
	}
	_ensure_screen_space_shadows();
	RENDER_TIMESTAMP("Thin Shadow Casters");
	screen_space_shadows->take_thin_casters(rb->get_depth_texture(), mask, p_render_data->render_region);
	return mask;
}

bool RenderForwardMobile::_process_screen_space_shadows(RenderDataRD *p_render_data, RID p_thin_casters) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	Vector3 to_light;
	float shadow_opacity = 0.0;
	if (!RendererRD::LightStorage::get_singleton()->get_directional_light_to_light(0, to_light, shadow_opacity)) {
		return false;
	}
	if (!rb->has_texture(RB_SCOPE_MOBILE, RB_TEX_SCREEN_SPACE_SHADOWS)) {
		rb->create_texture(RB_SCOPE_MOBILE, RB_TEX_SCREEN_SPACE_SHADOWS, RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1, rb->get_internal_size());
	}
	_ensure_screen_space_shadows();
	RENDER_TIMESTAMP("Screen Space Shadows");
	RD::get_singleton()->draw_command_begin_label("Screen Space Shadows");
	static const float thickness = GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/screen_space_shadows_thickness");
	screen_space_shadows->process(rb->get_depth_texture(), p_thin_casters, rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_SCREEN_SPACE_SHADOWS), rb->get_render_size(), p_render_data->scene_data->get_cam_projection(), to_light, thickness, 4.0);
	RD::get_singleton()->draw_command_end_label();
	return true;
}

void RenderForwardMobile::environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) {
	ERR_FAIL_COND(p_quality < RSE::EnvironmentSSAOQuality::ENV_SSAO_QUALITY_VERY_LOW || p_quality > RSE::EnvironmentSSAOQuality::ENV_SSAO_QUALITY_ULTRA);
	ssao_quality = { p_quality, p_half_size, p_adaptive_target, p_blur_passes, p_fadeout_from, p_fadeout_to };
	if (ss_effects) {
		ss_effects->ssao_set_quality(p_quality, p_half_size, p_adaptive_target, p_blur_passes, p_fadeout_from, p_fadeout_to);
	}
}

void RenderForwardMobile::_ensure_screen_space_shadows() {
	if (!screen_space_shadows) {
		screen_space_shadows = memnew(RendererRD::ScreenSpaceShadows);
	}
}

void RenderForwardMobile::_ensure_ss_effects() {
	if (!ss_effects) {
		ss_effects = memnew(RendererRD::SSEffects(false));
		ss_effects->ssao_set_quality(ssao_quality.quality, ssao_quality.half_size, ssao_quality.adaptive_target, ssao_quality.blur_passes, ssao_quality.fadeout_from, ssao_quality.fadeout_to);
		ss_effects->sss_set_quality(sss_settings.quality);
		ss_effects->sss_set_scale(sss_settings.scale, sss_settings.depth_scale);
	}
}

void RenderForwardMobile::sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) {
	ERR_FAIL_COND(p_quality < RSE::SUB_SURFACE_SCATTERING_QUALITY_DISABLED || p_quality > RSE::SUB_SURFACE_SCATTERING_QUALITY_HIGH);
	sss_settings.quality = p_quality;
	if (ss_effects) {
		ss_effects->sss_set_quality(p_quality);
	}
}

void RenderForwardMobile::sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) {
	sss_settings.scale = p_scale;
	sss_settings.depth_scale = p_depth_scale;
	if (ss_effects) {
		ss_effects->sss_set_scale(p_scale, p_depth_scale);
	}
}

// Blurs the light under skin (Jimenez et al. 2015, "Separable Subsurface Scattering", as Forward+), which get_sss_fb()
// holds apart from the reflections: the split lighting of Unity HDRP's forward materials.
void RenderForwardMobile::_process_sss(RenderDataRD *p_render_data, const Rect2i &p_rect) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	_ensure_ss_effects();

	RENDER_TIMESTAMP("Process Subsurface Scattering");
	RD::get_singleton()->draw_command_begin_label("Process Subsurface Scattering");
	for (uint32_t v = 0; v < rb->get_view_count(); v++) {
		ss_effects->sub_surface_scattering(rb, rb->get_texture_slice(RB_SCOPE_MOBILE, RB_TEX_SSS_DIFFUSE, v, 0), rb->get_depth_texture(v), p_render_data->scene_data->cam_projection, rb->get_internal_size(), rb->get_render_size(), p_rect);
	}
	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardMobile::_process_ssao(RenderDataRD *p_render_data) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	Ref<RenderBufferDataForwardMobile> rb_data = rb->get_custom_data(RB_SCOPE_MOBILE);
	ERR_FAIL_COND(rb_data.is_null());

	_ensure_ss_effects();

	RENDER_TIMESTAMP("Process SSAO");
	RD::get_singleton()->draw_command_begin_label("Process SSAO");

	RendererRD::SSEffects::SSAOSettings settings;
	settings.radius = environment_get_ssao_radius(p_render_data->environment);
	settings.intensity = environment_get_ssao_intensity(p_render_data->environment);
	settings.power = environment_get_ssao_power(p_render_data->environment);
	settings.detail = environment_get_ssao_detail(p_render_data->environment);
	settings.horizon = environment_get_ssao_horizon(p_render_data->environment);
	settings.sharpness = environment_get_ssao_sharpness(p_render_data->environment);
	settings.full_screen_size = rb->get_internal_size();
	settings.render_size = rb->get_render_size();
	ss_effects->ssao_allocate_buffers(rb, rb_data->ssao, settings);

	for (uint32_t v = 0; v < rb->get_view_count(); v++) {
		// The normals are rebuilt with the projection the depth was drawn with; the SSAO passes linearise their own.
		RID normal = ss_effects->normal_from_depth(rb, v, p_render_data->scene_data->get_view_projection(v));
		ss_effects->downsample_depth(rb, v, p_render_data->scene_data->view_projection[v]);
		ss_effects->generate_ssao(rb, rb_data->ssao, v, normal, p_render_data->scene_data->view_projection[v], settings);
	}

	RD::get_singleton()->draw_command_end_label();
}

bool RenderForwardMobile::_volumetric_fog_wanted(const RenderDataRD *p_render_data) const {
	return volumetric_fog_supported && p_render_data->render_buffers.is_valid() && p_render_data->reflection_probe.is_null() &&
			p_render_data->render_buffers->has_custom_data(RB_SCOPE_MOBILE) && is_environment(p_render_data->environment) &&
			environment_get_volumetric_fog_enabled(p_render_data->environment);
}

Vector3i RenderForwardMobile::_volumetric_fog_size(const Size2i &p_internal_size) const {
	// As Forward+ sizes it (RenderForwardClustered::_update_volumetric_fog()), under Mobile's caps.
	const uint32_t size = MIN(get_volumetric_fog_size(), uint32_t(MAX(int(GLOBAL_GET_CACHED(int, "rendering/environment/volumetric_fog/mobile/volume_size")), 16)));
	const uint32_t depth = MIN(get_volumetric_fog_depth(), uint32_t(MAX(int(GLOBAL_GET_CACHED(int, "rendering/environment/volumetric_fog/mobile/volume_depth")), 16)));
	const float ratio = float(p_internal_size.x) / float((p_internal_size.x + p_internal_size.y) / 2);
	return Vector3i(int32_t(float(size) * ratio), int32_t(float(size) / ratio), int32_t(depth));
}

// Before the light buffers are filled: the fog's volume exists before the sky reads it, and its light clusters
// collect the lights as LightStorage adds them.
void RenderForwardMobile::_volumetric_fog_prepare(RenderDataRD *p_render_data) {
	current_fog_cluster_builder = nullptr;
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null()) {
		return;
	}
	const bool wanted = _volumetric_fog_wanted(p_render_data);
	if (rb->has_custom_data(RB_SCOPE_FOG)) {
		Ref<RendererRD::Fog::VolumetricFog> fog = rb->get_custom_data(RB_SCOPE_FOG);
		const Vector3i size = _volumetric_fog_size(rb->get_internal_size());
		if (!wanted || fog->width != uint32_t(size.x) || fog->height != uint32_t(size.y) || fog->depth != uint32_t(size.z)) {
			rb->set_custom_data(RB_SCOPE_FOG, Ref<RenderBufferCustomDataRD>());
		}
	}
	if (!wanted) {
		return;
	}
	if (!rb->has_custom_data(RB_SCOPE_FOG)) {
		Ref<RendererRD::Fog::VolumetricFog> fog;
		fog.instantiate();
		fog->init(_volumetric_fog_size(rb->get_internal_size()), sky.sky_shader.default_shader_rd);
		rb->set_custom_data(RB_SCOPE_FOG, fog);
	}

	Ref<RenderBufferDataForwardMobile> rb_data = rb->get_custom_data(RB_SCOPE_MOBILE);
	if (rb_data->fog_cluster_builder == nullptr) {
		rb_data->fog_cluster_builder = memnew(ClusterBuilderRD);
		rb_data->fog_cluster_builder->set_shared(fog_cluster_shared);
	}
	ClusterBuilderRD *cluster_builder = rb_data->fog_cluster_builder;
	const Size2i internal_size = rb->get_internal_size();
	const uint32_t max_elements = RendererRD::LightStorage::get_singleton()->get_max_cluster_elements();
	if (cluster_builder->get_screen_size() != internal_size || cluster_builder->get_max_cluster_elements() != max_elements) {
		// No depth or colour buffer: the clusters are only read, never drawn as a debug view.
		cluster_builder->setup(internal_size, max_elements, RID(), RID(), RID());
	}
	// The combined frustum under multiview, as Forward+ builds its clusters.
	cluster_builder->begin(p_render_data->scene_data->cam_transform, p_render_data->scene_data->cam_projection, true);
	current_fog_cluster_builder = cluster_builder;
}

// After the shadow maps, before the opaque pass reads the fog.
void RenderForwardMobile::_volumetric_fog_update(RenderDataRD *p_render_data) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null() || !rb->has_custom_data(RB_SCOPE_FOG) || !_volumetric_fog_wanted(p_render_data)) {
		return;
	}
	Ref<RenderBufferDataForwardMobile> rb_data = rb->get_custom_data(RB_SCOPE_MOBILE);
	ERR_FAIL_NULL(rb_data->fog_cluster_builder);
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	RENDER_TIMESTAMP("Update Volumetric Fog");
	RD::get_singleton()->draw_command_begin_label("Volumetric Fog");

	RendererRD::Fog::VolumetricFogSettings settings;
	settings.rb_size = rb->get_internal_size();
	settings.pixel_volumes = false; // No per-pixel pass here: the froxels draw every volume whole.
	settings.time = time;
	settings.is_using_radiance_octmap_array = is_using_radiance_octmap_array();
	settings.max_cluster_elements = light_storage->get_max_cluster_elements();
	settings.volumetric_fog_filter_active = get_volumetric_fog_filter_active();
	settings.shadow_sampler = scene_shader.shadow_sampler;
	settings.shadow_atlas_depth = light_storage->owns_shadow_atlas(p_render_data->shadow_atlas) ? light_storage->shadow_atlas_get_texture(p_render_data->shadow_atlas) : RID();
	settings.voxel_gi_buffer = RID(); // No RenderBuffersGI on Mobile: the fog binds an empty VoxelGI list.
	settings.omni_light_buffer = light_storage->get_omni_light_buffer();
	settings.spot_light_buffer = light_storage->get_spot_light_buffer();
	settings.area_light_buffer = light_storage->get_area_light_buffer();
	settings.area_light_atlas = RendererRD::TextureStorage::get_singleton()->area_light_atlas_get_texture();
	settings.directional_shadow_depth = light_storage->directional_shadow_get_texture();
	settings.directional_light_buffer = light_storage->get_directional_light_buffer();
	settings.vfog = rb->get_custom_data(RB_SCOPE_FOG);
	settings.cluster_builder = rb_data->fog_cluster_builder;
	settings.env = p_render_data->environment;
	settings.sky = &sky;
	settings.gi = &gi;

	const uint32_t directional_light_count = p_render_data->directional_light_count;
	const bool directional_shadows = light_storage->has_directional_shadows(directional_light_count);
	const uint32_t positional_light_count = fog_positional_light_count;
	RendererRD::Fog::get_singleton()->volumetric_fog_update(settings, p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, p_render_data->scene_data->prev_cam_transform.affine_inverse(), p_render_data->shadow_atlas, directional_light_count, directional_shadows, positional_light_count, 0, *p_render_data->fog_volumes);

	RD::get_singleton()->draw_command_end_label();
}

// Why this frame keeps the whole internal size (docs/ideas/mobile-thermal-scaling.md), or nullptr when the passes may
// draw the render size's part. Each reason reads or writes a buffer at the whole size, or is a pass not given the part.
const char *RenderForwardMobile::_dynamic_render_size_hold_reason(const RenderDataRD *p_render_data, bool p_depth_override) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	const RID env = p_render_data->environment;
	if (rb->get_view_count() != p_render_data->scene_data->view_count) {
		return "views the buffers don't have";
	}
	if (_headset_motion_vectors(rb)) {
		return "motion vectors";
	}
	// A headset takes the depth's part with the colour's (XRInterface::set_drawn_region), but only where the part itself
	// is what it shows, not where an upscaler stretches the colour.
	if (p_depth_override && !(rb->get_view_count() > 1 && rb->get_scaling_3d_mode() == RSE::VIEWPORT_SCALING_3D_MODE_OFF)) {
		return "a depth override";
	}
	if (rb->get_vrs_mode() == RSE::VIEWPORT_VRS_XR) {
		return "the headset's shading rates"; // The runtime's image may be read as it is, laid out over the whole buffer.
	}
	if (get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_DISABLED) {
		return "a debug draw";
	}
	if (p_render_data->render_region != Rect2i()) {
		return "a render region";
	}
	if (is_environment(env)) {
		if (environment_get_background(env) == RSE::ENV_BG_CANVAS) {
			return "a canvas background";
		}
	}
	if (_compositor_effects_hold_render_size(p_render_data)) {
		return "a compositor effect without supports_dynamic_resolution";
	}
	return nullptr;
}

static bool _camera_moved(const RenderSceneDataRD *p_scene_data) {
	// Exactly: is_equal_approx()'s tolerance grows with the coordinates, 5 cm at 5 km from the origin, a walker's frame.
	return p_scene_data->prev_cam_transform.origin != p_scene_data->cam_transform.origin;
}

// Adaptive shading rates keep a frame's depth for the next one (one view: VRS::adaptive_keep_depth()), so with MSAA the
// colour pass resolves it.
static bool _vrs_resolves_depth(const Ref<RenderSceneBuffersRD> &p_render_buffers, RSE::ViewportMSAA p_msaa) {
	return p_render_buffers->get_vrs_mode() == RSE::VIEWPORT_VRS_ADAPTIVE && p_render_buffers->get_view_count() == 1 && p_msaa != RSE::VIEWPORT_MSAA_DISABLED && p_render_buffers->has_texture(RB_SCOPE_VRS, RB_TEXTURE) && RD::get_singleton()->has_feature(RD::SUPPORTS_FRAMEBUFFER_DEPTH_RESOLVE);
}

// The shading rates the colour pass reads: Adaptive's from last frame's analysis, or the texture's again when the drawn
// size changed after _update_vrs().
void RenderForwardMobile::_update_vrs_before_opaque(const RenderDataRD *p_render_data, bool p_depth_prepass, const Size2i &p_written_size) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (!vrs || p_render_data->reflection_probe.is_valid() || !rb->has_texture(RB_SCOPE_VRS, RB_TEXTURE)) {
		return;
	}
	if (rb->get_vrs_mode() != RSE::VIEWPORT_VRS_ADAPTIVE) {
		if (rb->get_render_size() != p_written_size) {
			_update_vrs(rb); // A feature held the frame at the internal size.
		}
		return;
	}
	// Last frame's analysis, moved with the camera (docs/ideas/adaptive-vrs.md, "Phones"). Only a depth prepass (SSAO, contact
	// shadows) gives this frame's depth before the colour pass. Otherwise a camera that only turned sees every point as if it
	// were far, and one that moved carries the tiles forward by the depths kept from last frame (_render_scene(), after the
	// passes).
	Projection correction;
	correction.set_depth_correction(true, true, false);
	const RenderSceneDataRD *sd = p_render_data->scene_data;
	const Projection reprojection = (correction * sd->prev_cam_projection) * sd->prev_cam_transform.affine_inverse() * sd->cam_transform * (correction * sd->cam_projection).inverse();
	vrs->adaptive_rate(rb, p_depth_prepass ? rb->get_depth_texture() : RID(), reprojection, false, !p_depth_prepass, !p_depth_prepass && _camera_moved(sd));
}

void RenderForwardMobile::_render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	ERR_FAIL_NULL(p_render_data);

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());

	Ref<RenderBufferDataForwardMobile> rb_data;
	if (rb->has_custom_data(RB_SCOPE_MOBILE)) {
		// Our forward mobile custom data buffer will only be available when we're rendering our normal view.
		// This will not be available when rendering reflection probes.
		rb_data = rb->get_custom_data(RB_SCOPE_MOBILE);
	}
	bool is_reflection_probe = p_render_data->reflection_probe.is_valid();

	scene_shader.instance_state_pass.update<GeometryInstanceForwardMobile>(p_render_data, RSG::rasterizer->get_frame_number());

	RENDER_TIMESTAMP("Prepare 3D Scene");

	if (page_feedback) {
		page_feedback->begin_scene(RD::get_singleton()->get_frames_drawn());
	}

	if (rb->get_vrs_mode() != RSE::VIEWPORT_VRS_ADAPTIVE) { // Adaptive rates: _update_vrs_before_opaque().
		_update_vrs(rb);
	}
	const Size2i vrs_render_size = rb->get_render_size(); // Dynamic resolution may be held at the internal size below.

	// What this view draws with: its world's surfaces compile their pipelines for it (_pipeline_data_for()).
	WorldPipelineData &world_pipelines = world_pipeline_data[render_scenario];
	uint64_t color_passes = 0;
	const RD::TextureSamples view_samples = rb->get_texture_samples();
	bool draws_as_root = false;

	RENDER_TIMESTAMP("Setup 3D Scene");

	bool has_depth_texture_override = false;
	bool supports_depth_resolve = RenderingDevice::get_singleton()->has_feature(RD::SUPPORTS_FRAMEBUFFER_DEPTH_RESOLVE);

	RID render_target = rb->get_render_target();
	const bool headset_motion_vectors = _headset_motion_vectors(rb);
	const bool upscales_temporally = rb_data.is_valid() && !is_reflection_probe && _upscales_temporally(rb);
	if (render_target.is_valid()) {
		p_render_data->scene_data->calculate_motion_vectors = headset_motion_vectors || upscales_temporally;
		has_depth_texture_override = texture_storage->render_target_get_override_depth(render_target).is_valid();
	} else {
		p_render_data->scene_data->calculate_motion_vectors = false;
	}

	p_render_data->scene_data->directional_light_count = 0;
	p_render_data->scene_data->opaque_prepass_threshold = 0.0;

	// We can only use our full subpass approach if we're:
	// - not reading from SCREEN_TEXTURE/DEPTH_TEXTURE
	// - not blurring the light under skin (using_sss below)
	// - not using glow or other post effects (can't do 4th subpass)
	// - rendering to a half sized render buffer (can't do 4th subpass)
	// We'll need to restrict how far we're going with subpasses based on this.

	Size2i screen_size;
	RID framebuffer;
	bool reverse_cull = p_render_data->scene_data->cam_transform.basis.determinant() < 0;
	bool merge_transparent_pass = true; // If true: we can do our transparent pass in the same pass as our opaque pass.
	bool using_subpass_post_process = true; // If true: we can do our post processing in a subpass
	RendererRD::MaterialStorage::Samplers samplers;
	bool hdr_render_target = false;

	RSE::ViewportMSAA msaa = rb->get_msaa_3d();
	bool use_msaa = msaa != RSE::VIEWPORT_MSAA_DISABLED;
	bool resolve_depth_buffer = (use_msaa && has_depth_texture_override); // We'll check more conditions later.
	bool using_ssao = false; // Decided with the render buffers below.
	bool using_screen_space_shadows = false;
	bool using_sss = false; // The same.
	Rect2i sss_rect; // The pixels it is drawn and blurred in.

	bool ce_has_post_opaque = _has_compositor_effect(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE, p_render_data);
	bool ce_has_pre_transparent = _has_compositor_effect(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT, p_render_data);
	bool ce_has_post_transparent = _has_compositor_effect(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_TRANSPARENT, p_render_data);

	if (ce_has_post_opaque) {
		// As we're doing opaque and sky in subpasses we don't support this *yet*
		WARN_PRINT_ONCE("Post opaque rendering effect callback is not supported in the mobile renderer");
	}

	// Using RenderingEffects limits our ability to do subpasses..
	if (ce_has_pre_transparent) {
		merge_transparent_pass = false;
		using_subpass_post_process = false;
	}
	if (ce_has_post_transparent) {
		using_subpass_post_process = false;
	}

	if (use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_ANY)) {
		// We'll be able to do this when we finish PR #78598
		WARN_PRINT_ONCE("Depth buffer resolve for rendering effect callback is not supported in the mobile renderer");
	}

	// We don't need to check resolve color flag, it will be resolved for transparent passes regardless.

	bool using_shadows = true;

	if (p_render_data->reflection_probe.is_valid()) {
		if (!RSG::light_storage->reflection_probe_renders_shadows(light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe))) {
			using_shadows = false;
		}
	} else {
		//do not render reflections when rendering a reflection probe
		light_storage->update_reflection_probe_buffer(p_render_data, *p_render_data->reflection_probes, p_render_data->scene_data->cam_transform.affine_inverse(), p_render_data->environment);
	}

	// SDFGI (rendering/global_illumination/sdfgi/mobile/enabled), in Forward+'s order: voxelise the dirty regions and
	// bake static lights, then scroll the cascades and light them.
	_sdfgi_prepare(p_render_data);

	// The froxel fog's volume and light clusters: the clusters collect lights as the light buffers are filled.
	_volumetric_fog_prepare(p_render_data);

	// Update light and decal buffer first so we know what lights and decals are safe to pair with.
	uint32_t directional_light_count = 0;
	uint32_t positional_light_count = 0;
	light_storage->update_light_buffers(p_render_data, *p_render_data->lights, p_render_data->scene_data->cam_transform, p_render_data->shadow_atlas, using_shadows, directional_light_count, positional_light_count, p_render_data->directional_light_soft_shadows);
	if (current_fog_cluster_builder) {
		current_fog_cluster_builder->bake_cluster();
		current_fog_cluster_builder = nullptr;
	}
	texture_storage->update_decal_buffer(*p_render_data->decals, p_render_data->scene_data->cam_transform);

	p_render_data->directional_light_count = directional_light_count;
	fog_positional_light_count = positional_light_count;

	// Lightmaps need to be set up before _fill_render_list as it depends on them.
	_setup_lightmaps(p_render_data, *p_render_data->lightmaps, p_render_data->scene_data->cam_transform);

	// MultiMesh culling per record (docs/ideas/mobile-multimesh-culling.md): this render's jobs, the camera's first.
	// Reflection probes draw every record. Under multiview the frustum is the one around both eyes, and the distances
	// go from its origin, as RendererSceneCull culls instances. The ranges as RendererSceneCull::_render_scene()
	// decides visibility_record_ranges.
	_mm_cull_begin();
	if (cluster_compact) {
		cluster_compact->begin();
	}
	mm_cull.frame_time = float(p_render_data->scene_data->time);
	mm_cull.record_ranges = supports_multimesh_record_ranges(p_render_data->scene_data->view_count) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_visibility_range") && !is_reflection_probe;
	if (!is_reflection_probe) {
		_mm_cull_set_view(p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, false, p_render_data->scene_data);
		_clusters_set_view(p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, false, *p_render_data->scene_data);
	}

	// fill our render lists early so we can find out if we use various features
	_fill_render_list(RENDER_LIST_OPAQUE, p_render_data, PASS_MODE_COLOR);
	if (scene_state.used_opaque_stencil) {
		render_list[RENDER_LIST_OPAQUE].sort_by_key_and_stencil();
	} else {
		render_list[RENDER_LIST_OPAQUE].sort_by_key();
	}
	if (scene_state.half_size_count > 0) {
		render_list[RENDER_LIST_ALPHA].sort_by_half_size_reverse_depth_and_priority();
	} else {
		render_list[RENDER_LIST_ALPHA].sort_by_reverse_depth_and_priority();
	}

	// _shade_once_pick() counts them, where the frame has a transparent pass of its own.
	perf_feature_add_render(PERF_SHADE_ONCE_ASKED, 0, RSG::rasterizer->get_frame_number());
	perf_feature_add_render(PERF_SHADE_ONCE_DRAWN, 0, RSG::rasterizer->get_frame_number());

	// Plants hidden behind others (docs/ideas/mobile-occlusion-culling.md): the opaque list in two phases where it pays.
	_occlusion_begin(p_render_data, rb, rb_data);
	_fill_instance_data(RENDER_LIST_OPAQUE);
	_fill_instance_data(RENDER_LIST_ALPHA);
	_mm_cull_clear_view();
	if (cluster_compact) {
		cluster_compact->clear_view();
	}
	_mm_cull_dispatch(false);
	_occlusion_listed(rb_data);
	if (cluster_compact) {
		cluster_compact->dispatch();
	}

	if (p_render_data->render_info) {
		p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME] = p_render_data->instances->size();
		p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] = p_render_data->instances->size();
	}

	if (is_reflection_probe) {
		uint32_t resolution = light_storage->reflection_probe_instance_get_resolution(p_render_data->reflection_probe);
		screen_size.x = resolution;
		screen_size.y = resolution;

		framebuffer = light_storage->reflection_probe_instance_get_framebuffer(p_render_data->reflection_probe, p_render_data->reflection_probe_pass);

		if (light_storage->reflection_probe_is_interior(light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe))) {
			p_render_data->environment = RID(); //no environment on interiors
		}

		reverse_cull = true;
		merge_transparent_pass = true; // we ignore our screen/depth texture here
		using_subpass_post_process = false; // not applicable at all for reflection probes.
		samplers = RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default();

		// Indicate pipelines for reflection probes are required.
		world_pipelines.required.use_reflection_probes = true;
	} else if (rb_data.is_valid()) {
		// setup rendering to render buffer
		screen_size = p_render_data->render_buffers->get_internal_size();

		const bool materials_read_buffers = scene_state.used_screen_texture || scene_state.used_depth_texture;
		if (p_render_data->environment.is_valid() && (environment_get_glow_enabled(p_render_data->environment) || RSG::camera_attributes->camera_attributes_uses_auto_exposure(p_render_data->camera_attributes) || RSG::camera_attributes->camera_attributes_uses_dof(p_render_data->camera_attributes) || environment_get_background(p_render_data->environment) == RSE::ENV_BG_CANVAS)) {
			// can't do blit subpass because we're using post processes
			using_subpass_post_process = false;
		}

		if (rb->get_screen_space_aa() != RSE::VIEWPORT_SCREEN_SPACE_AA_DISABLED) {
			// Can't do blit subpass because we're using screen space AA.
			using_subpass_post_process = false;
		}

		const bool materials_read_buffers_depth = scene_state.used_depth_texture;
		const bool reads_canvas = p_render_data->environment.is_valid() && environment_get_background(p_render_data->environment) == RSE::ENV_BG_CANVAS;
		if (use_msaa && p_render_data->environment.is_valid() && RSG::camera_attributes->camera_attributes_uses_dof(p_render_data->camera_attributes)) {
			// Need to resolve depth texture for DOF when using MSAA.
			scene_state.used_depth_texture = true;
		}

		if (scene_state.used_screen_texture || scene_state.used_depth_texture) {
			// can't use our last two subpasses because we're reading from screen texture or depth texture
			merge_transparent_pass = false;
			using_subpass_post_process = false;
		}

		// Screen-space ambient occlusion: a depth prepass, resolved when MSAA is on, read by compute passes before the
		// opaque pass. The opaque pass then loads that depth, so it can't share the post-process subpass's buffers.
		// The screen-space sun shadows read the same prepass.
		using_ssao = _ssao_wanted(p_render_data) && (!use_msaa || supports_depth_resolve);
		if (use_msaa && !supports_depth_resolve && (_ssao_wanted(p_render_data) || (scene_state.used_sss && sss_settings.quality != RSE::SUB_SURFACE_SCATTERING_QUALITY_DISABLED))) {
			WARN_PRINT_ONCE("This GPU can't resolve multisampled depth in a render pass, so with 3D MSAA the Mobile renderer leaves out screen-space ambient occlusion and subsurface scattering. Turn 3D MSAA off to have them.");
		}
		using_screen_space_shadows = !use_msaa && _screen_space_shadows_wanted(p_render_data, using_ssao); // Not under MSAA, as in Forward+.
		if (using_ssao || using_screen_space_shadows) {
			using_subpass_post_process = false;
			scene_shader.enable_depth_shader_group();
		}

		if (upscales_temporally) {
			// Made before the passes that copy the screen, which ask whether there is an upscaled texture.
			rb->ensure_upscaled();
			rb->set_upscaler_ready(true);
			scene_shader.enable_motion_shader_group();
		}

		// The light under skin, drawn apart and blurred after the opaque pass.
		using_sss = scene_state.used_sss && sss_settings.quality != RSE::SUB_SURFACE_SCATTERING_QUALITY_DISABLED && (!use_msaa || supports_depth_resolve) && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED && screen_size.x >= 8 && screen_size.y >= 8 && scene_state.sss_bounds.intersects(Rect2(0, 0, 1, 1));
		if (using_sss) {
			merge_transparent_pass = false;
			using_subpass_post_process = false;
		}

		// The pipelines this view draws with, by its settings.
		hdr_render_target = RendererRD::TextureStorage::get_singleton()->render_target_is_using_hdr(rb->get_render_target());
		const PipelineTarget pipeline_target = hdr_render_target ? PIPELINE_TARGET_HDR : (p_render_data->transparent_bg ? PIPELINE_TARGET_ALPHA : PIPELINE_TARGET_LDR);
		const RD::TextureSamples target_samples = _render_target_drawn_msaa(render_target, rb->get_view_count()) ? RenderSceneBuffersRD::msaa_to_samples(texture_storage->render_target_get_msaa(render_target)) : RD::TEXTURE_SAMPLES_1;
		const bool uses_dof = p_render_data->environment.is_valid() && RSG::camera_attributes->camera_attributes_uses_dof(p_render_data->camera_attributes);
		const auto resolves_depth = [&](RSE::ViewportMSAA p_msaa, bool p_post_subpass, bool p_sss) {
			if (p_msaa == RSE::VIEWPORT_MSAA_DISABLED) {
				return false;
			}
			return has_depth_texture_override || global_surface_data.depth_texture_used || materials_read_buffers_depth || _vrs_resolves_depth(rb, p_msaa) || (!p_post_subpass && (uses_dof || p_sss));
		};
		const auto needs_with = [&](RSE::ViewportMSAA p_msaa, RSE::ViewportScaling3DMode p_scaling, bool p_post_subpass, bool p_depth_prepass, bool p_sss) {
			const RD::TextureSamples samples = p_msaa == RSE::VIEWPORT_MSAA_DISABLED ? RD::TEXTURE_SAMPLES_1 : RenderSceneBuffersRD::msaa_to_samples(p_msaa);
			PipelineVRS pipeline_vrs = PIPELINE_VRS_NONE;
			if (rb->has_texture(RB_SCOPE_VRS, RB_TEXTURE)) {
				pipeline_vrs = _vrs_resolves_depth(rb, p_msaa) ? PIPELINE_VRS_DEPTH_RESOLVE : PIPELINE_VRS;
			} else if (supports_depth_resolve && resolves_depth(p_msaa, p_post_subpass, p_sss)) {
				pipeline_vrs = PIPELINE_VRS_NONE_DEPTH_RESOLVE;
			}
			GlobalPipelineData needs;
			needs.color_passes[samples] = _pipeline_color_pass(p_post_subpass, target_samples, pipeline_target, pipeline_vrs);
			if (global_surface_data.screen_texture_used || global_surface_data.depth_texture_used) {
				needs.color_passes[samples] |= _pipeline_color_pass(false, target_samples, pipeline_target, pipeline_vrs);
			}
			needs.use_depth_prepass = p_depth_prepass ? 1 << samples : 0;
			needs.use_sss = p_sss ? 1 << samples : 0;
			needs.use_object_motion = _scaling_upscales_temporally(p_scaling, rb->get_view_count());
			needs.use_multiview = p_render_data->scene_data->view_count > 1;
			needs.use_lightmaps = scene_state.used_lightmap;
			return needs;
		};

		// A view that already draws keeps to the pipelines it has until those its new settings need are compiled
		// (docs/ideas/pipeline-precompilation.md, "Settings changed while the game runs").
		const bool scaled = rb->get_scaling_3d_mode() != RSE::VIEWPORT_SCALING_3D_MODE_OFF;
		const bool unscaled_post_subpass = using_subpass_post_process;
		using_subpass_post_process = using_subpass_post_process && !scaled;
		bool using_prepass = using_ssao || using_screen_space_shadows;
		GlobalPipelineData needs = needs_with(msaa, rb->get_scaling_3d_mode(), using_subpass_post_process, using_prepass, using_sss);
		RenderBufferDataForwardMobile::Drawn &drawn = rb_data->drawn;
		RenderSceneBuffersRD::SettingsChange &change = rb->get_settings_change();
		if (drawn.valid && rb->get_keeps_drawing() && !disable_ubershaders && (change.wanted || !drawn.needs.has_all(needs))) {
			bool ready;
			if (change.wanted) {
				const bool post_subpass = unscaled_post_subpass && change.scaling_3d_mode == RSE::VIEWPORT_SCALING_3D_MODE_OFF;
				const bool changes_samples = change.msaa_3d != RSE::VIEWPORT_MSAA_DISABLED;
				const bool can_prepass = !changes_samples || supports_depth_resolve;
				const bool prepass = can_prepass && (_ssao_wanted(p_render_data) || (!changes_samples && using_screen_space_shadows));
				ready = _view_pipelines_ready(needs_with(change.msaa_3d, change.scaling_3d_mode, post_subpass, prepass, using_sss && can_prepass), world_pipelines, rb_data->change_visible_ready_usec);
				change.ready = ready;
			} else {
				ready = _view_pipelines_ready(needs, world_pipelines, rb_data->change_visible_ready_usec);
			}
			if (!drawn.needs.has_all(needs) && (!ready || change.wanted)) {
				// The picture stays as it was: without the new effects, or with the pass an old one needed.
				const bool sss = using_sss && drawn.sss;
				const bool prepass = using_prepass && drawn.depth_prepass;
				const bool post_subpass = drawn.post_subpass && !sss && !prepass && !scaled && !materials_read_buffers && !reads_canvas;
				const GlobalPipelineData held_needs = needs_with(msaa, rb->get_scaling_3d_mode(), post_subpass, prepass, sss);
				if (drawn.needs.has_all(held_needs)) {
					needs = held_needs;
					using_subpass_post_process = post_subpass;
					using_prepass = prepass;
					using_ssao = using_ssao && prepass;
					using_screen_space_shadows = using_screen_space_shadows && prepass;
					using_sss = sss;
					if (post_subpass) {
						merge_transparent_pass = true;
						ce_has_pre_transparent = false;
						ce_has_post_transparent = false;
						scene_state.used_depth_texture = false; // Depth of field's.
					}
					view_settings_held_frame = RSG::rasterizer->get_frame_number();
				}
			}
			if (change.wanted || !ready) {
				view_settings_held_frame = RSG::rasterizer->get_frame_number();
				RenderingServerDefault::redraw_request();
			}
		}
		drawn.valid = true;
		drawn.post_subpass = using_subpass_post_process;
		drawn.depth_prepass = using_prepass;
		drawn.sss = using_sss;
		drawn.needs = needs;
		change.possible = rb->get_keeps_drawing() && !disable_ubershaders;
		resolve_depth_buffer = resolves_depth(msaa, using_subpass_post_process, using_sss);

		if (using_subpass_post_process) {
			// We can do all in one go.
			framebuffer = rb_data->get_color_fbs(RenderBufferDataForwardMobile::FB_CONFIG_RENDER_AND_POST_PASS, resolve_depth_buffer && supports_depth_resolve);
		} else {
			// We separate things out.
			framebuffer = rb_data->get_color_fbs(RenderBufferDataForwardMobile::FB_CONFIG_RENDER_PASS, resolve_depth_buffer && supports_depth_resolve);
		}
		// The depth leaves the tile memory only in frames where a later pass reads it (screen and depth reads, SSAO, depth
		// of field): the render graph stores a discardable attachment then. A compositor effect may keep it for the next
		// frame, which the graph can't see.
		if (rb->has_texture(RB_SCOPE_BUFFERS, RB_TEX_DEPTH)) {
			RD::get_singleton()->texture_set_discardable(rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_DEPTH), !_has_compositor_effect(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_ANY, p_render_data));
		}
		samplers = rb->get_samplers();
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
		if (TextureStreaming::get_singleton()) {
			TextureStreaming::get_singleton()->feedback_report_mipmap_bias(samplers.mipmap_bias);
		} // Feedback reads the mip the sampler reads.
#endif

		color_passes = needs.color_passes[view_samples];
		if (global_surface_data.screen_texture_used || global_surface_data.depth_texture_used) {
			// Just called to create the framebuffer since we know we will need it later.
			rb_data->get_color_fbs(RenderBufferDataForwardMobile::FB_CONFIG_RENDER_PASS, resolve_depth_buffer && supports_depth_resolve);
		}
		world_pipelines.required.add(needs);
		draws_as_root = _draws_as_root(pipeline_target, view_samples, rb->get_target_size());
	} else {
		ERR_FAIL(); //bug?
	}

	// Dynamic resolution (docs/ideas/mobile-thermal-scaling.md): under a spatial upscaler that reads a part of its
	// input, the passes draw the render size's part of the internal-size buffers, with the scene data's screen size set
	// to the render size, so the part is the frame a buffer of that size would give. Features that read or write the
	// whole buffers hold the internal size.
	Size2i render_size = screen_size;
	if (rb_data.is_valid() && !is_reflection_probe) {
		const char *reason = _dynamic_render_size_hold_reason(p_render_data, has_depth_texture_override);
		rb->set_dynamic_render_size_blocked(reason != nullptr);
		// Asked for and held: say why, once per reason, as the setting then does nothing.
		static LocalVector<const char *> told_reasons;
		if (reason && GLOBAL_GET_CACHED(bool, "rendering/scaling_3d/dynamic_resolution") && !told_reasons.has(reason)) {
			told_reasons.push_back(reason);
			print_line(vformat("DYNRES held at the internal size: %s (docs/ideas/mobile-thermal-scaling.md).", reason));
		}
		if (!reason) {
			render_size = rb->get_render_size();
			if (render_size.x <= 0 || render_size.y <= 0) {
				render_size = screen_size;
			}
			if (render_size != screen_size) {
				p_render_data->render_region = Rect2i(Point2i(), render_size);
				// The AO, screen and depth textures are read at the part's share of their UVs.
				p_render_data->scene_data->buffer_uv_scale = Vector2(render_size) / Vector2(screen_size);
			}
		}
	}

	if (using_sss) {
		// Two pixels round it, which the pass clears: the blur stops at them.
		const Rect2i drawn = p_render_data->render_region == Rect2i() ? Rect2i(Point2i(), render_size) : Rect2i(p_render_data->render_region);
		const Point2i from = Point2i((scene_state.sss_bounds.position * Size2(drawn.size)).floor()) - Point2i(2, 2);
		const Point2i to = Point2i((scene_state.sss_bounds.get_end() * Size2(drawn.size)).ceil()) + Point2i(2, 2);
		sss_rect = Rect2i(drawn.position + from, to - from).intersection(drawn);
	}

	if (render_target.is_valid()) {
		// Set subsampled images as not allowed on this render target, if we are using incompatible rendering features.
		texture_storage->render_target_set_subsampled_allowed(render_target, using_subpass_post_process);
	}

	if (p_render_data->scene_data->view_count > 1) {
		world_pipelines.required.use_multiview = true;
	}

	if (scene_state.used_lightmap) {
		world_pipelines.required.use_lightmaps = true;
	}

	if (draws_as_root) {
		// Meshes that load before anything of theirs is drawn compile for what draws to the screen.
		if (!root_pipeline_data_drawn || root_pipeline_samples != view_samples) {
			root_pipeline_data.color_passes[root_pipeline_samples] = 0; // A guess, or its samples from before.
			root_pipeline_data_drawn = true;
			root_pipeline_samples = view_samples;
		}
		root_pipeline_data.color_passes[view_samples] |= color_passes; // Not those of its world's views in other formats.
		root_pipeline_data.flags |= world_pipelines.required.flags;
		root_pipeline_data.use_depth_prepass &= 1 << view_samples;
		root_pipeline_data.use_sss &= 1 << view_samples;
	}

	_update_dirty_geometry_pipelines();

	p_render_data->scene_data->emissive_exposure_normalization = -1.0;

	RD::get_singleton()->draw_command_begin_label("Render Setup");

	_setup_environment(p_render_data, is_reflection_probe, render_size, render_size, p_default_bg_color, false);

	// May have changed due to the above (light buffer enlarged, as an example).
	_update_render_base_uniform_set();

	RD::get_singleton()->draw_command_end_label(); // Render Setup

	// setup environment
	RID radiance_texture;
	bool draw_sky = false;
	bool draw_sky_fog_only = false;
	// We invert luminance_multiplier for sky so that we can combine it with exposure value.
	float inverse_luminance_multiplier = 1.0 / rb->get_luminance_multiplier();
	const float sky_luminance_multiplier = _render_buffers_get_map_color_format() == RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32 ? 0.5f : 1.0f; // The scale of the sky's own maps, whatever the color buffer's is.
	float sky_brightness_multiplier = 1.0;

	Color clear_color = p_default_bg_color;
	bool load_color = false;
	bool copy_canvas = false;
	bool use_ambient_cubemap = false;
	bool use_reflection_cubemap = false;

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW) {
		clear_color = Color(0, 0, 0, 1); //in overdraw mode, BG should always be black
	} else if (is_environment(p_render_data->environment)) {
		RSE::EnvironmentAmbientSource ambient_source = environment_get_ambient_source(p_render_data->environment);
		RSE::EnvironmentBG bg_mode = environment_get_background(p_render_data->environment);
		float bg_energy_multiplier = environment_get_bg_energy_multiplier(p_render_data->environment);
		bg_energy_multiplier *= environment_get_bg_intensity(p_render_data->environment);
		RSE::EnvironmentReflectionSource reflection_source = environment_get_reflection_source(p_render_data->environment);
		use_ambient_cubemap = (ambient_source == RSE::ENV_AMBIENT_SOURCE_BG && bg_mode == RSE::ENV_BG_SKY) || ambient_source == RSE::ENV_AMBIENT_SOURCE_SKY;
		use_reflection_cubemap = (reflection_source == RSE::ENV_REFLECTION_SOURCE_BG && bg_mode == RSE::ENV_BG_SKY) || reflection_source == RSE::ENV_REFLECTION_SOURCE_SKY;

		if (p_render_data->camera_attributes.is_valid()) {
			bg_energy_multiplier *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
		}

		switch (bg_mode) {
			case RSE::ENV_BG_CLEAR_COLOR:
			case RSE::ENV_BG_COLOR: {
				clear_color = bg_mode == RSE::ENV_BG_CLEAR_COLOR ? p_default_bg_color : environment_get_bg_color(p_render_data->environment);

				// As Forward+: the volumetric fog also covers a plain background.
				if (!p_render_data->transparent_bg && ((rb.is_valid() && RendererRD::Fog::get_active(rb.ptr(), p_render_data->environment).is_valid()) || environment_get_fog_enabled(p_render_data->environment))) {
					draw_sky_fog_only = true;
					RendererRD::MaterialStorage::get_singleton()->material_set_param(sky.sky_scene_state.fog_material, "clear_color", Variant(clear_color));
				}

				clear_color = clear_color.srgb_to_linear();
				clear_color.r *= bg_energy_multiplier;
				clear_color.g *= bg_energy_multiplier;
				clear_color.b *= bg_energy_multiplier;
			} break;
			case RSE::ENV_BG_SKY: {
				draw_sky = !p_render_data->transparent_bg;
			} break;
			case RSE::ENV_BG_CANVAS: {
				if (rb_data.is_valid()) {
					copy_canvas = true;
				}
			} break;
			case RSE::ENV_BG_KEEP: {
				load_color = true;
			} break;
			case RSE::ENV_BG_CAMERA_FEED: {
			} break;
			default: {
			}
		}

		// setup sky if used for ambient, reflections, or background
		if (draw_sky || draw_sky_fog_only || (reflection_source == RSE::ENV_REFLECTION_SOURCE_BG && bg_mode == RSE::ENV_BG_SKY) || reflection_source == RSE::ENV_REFLECTION_SOURCE_SKY || ambient_source == RSE::ENV_AMBIENT_SOURCE_SKY) {
			RENDER_TIMESTAMP("Setup Sky");
			RD::get_singleton()->draw_command_begin_label("Setup Sky");

			sky.setup_sky(p_render_data, screen_size);

			sky_brightness_multiplier *= bg_energy_multiplier;

			RID sky_rid = environment_get_sky(p_render_data->environment);
			if (sky_rid.is_valid()) {
				sky.update_radiance_buffers(rb, p_render_data->environment, p_render_data->scene_data->cam_transform.origin, time, sky_luminance_multiplier, sky_brightness_multiplier);
				radiance_texture = sky.sky_get_radiance_texture_rd(sky_rid);
			} else {
				// do not try to draw sky if invalid
				draw_sky = false;
			}

			if (draw_sky || draw_sky_fog_only) {
				// update sky half/quarter res buffers (if required)
				sky.update_res_buffers(rb, p_render_data->environment, time, sky_luminance_multiplier, sky_brightness_multiplier);
			}
			RD::get_singleton()->draw_command_end_label(); // Setup Sky
		}

		if (bg_mode != RSE::ENV_BG_CLEAR_COLOR && bg_mode != RSE::ENV_BG_COLOR) {
			clear_color = clear_color.srgb_to_linear();
		}
	} else {
		clear_color = p_default_bg_color.srgb_to_linear();
	}

	// After this point clear_color has linear encoding.

	// We don't have access to any rendered buffers but we may be able to effect mesh data...
	_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE, p_render_data);

	_pre_opaque_render(p_render_data);

	// After the shadow maps, as Forward+ does after its prepass: the probes integrate this frame's light.
	if (p_render_data->render_buffers.is_valid() && p_render_data->render_buffers->has_custom_data(RB_SCOPE_SDFGI) && p_render_data->reflection_probe.is_null()) {
		_post_prepass_render(p_render_data, true);
	}

	_volumetric_fog_update(p_render_data);

	SceneShaderForwardMobile::ShaderSpecialization base_specialization = scene_shader.default_specialization;

	{
		base_specialization.use_directional_soft_shadows = p_render_data->directional_light_count > 0 ? p_render_data->directional_light_soft_shadows : false;
		base_specialization.directional_lights = SceneShaderForwardMobile::shader_count_for(p_render_data->directional_light_count);
		base_specialization.directional_light_blend_splits = light_storage->get_directional_light_blend_splits(p_render_data->directional_light_count);
		// The clouds' code out of every surface of a scene without them (docs/ideas/mobile-shader-registers.md).
		_update_cloud_sky();
		base_specialization.clouds_off = !_has_cloud_sky() && !light_storage->has_directional_projector(p_render_data->directional_light_count);

		if (!is_environment(p_render_data->environment) || !environment_get_fog_enabled(p_render_data->environment)) {
			base_specialization.disable_fog = true;
			base_specialization.use_fog_aerial_perspective = false;
			base_specialization.use_fog_sun_scatter = false;
			base_specialization.use_fog_height_density = false;
			base_specialization.use_depth_fog = false;
		} else {
			base_specialization.disable_fog = false;
			base_specialization.use_fog_aerial_perspective = environment_get_fog_aerial_perspective(p_render_data->environment) > 0.0;
			base_specialization.use_fog_sun_scatter = environment_get_fog_sun_scatter(p_render_data->environment) > 0.001;
			base_specialization.use_fog_height_density = std::abs(environment_get_fog_height_density(p_render_data->environment)) >= 0.0001;
			base_specialization.use_depth_fog = p_render_data->environment.is_valid() && environment_get_fog_mode(p_render_data->environment) == RSE::EnvironmentFogMode::ENV_FOG_MODE_DEPTH;
		}
		base_specialization.use_volumetric_fog = rb_data.is_valid() && rb->has_custom_data(RB_SCOPE_FOG) && _volumetric_fog_wanted(p_render_data);
		base_specialization.use_sdfgi = sdfgi_supported && rb_data.is_valid() && rb->has_custom_data(RB_SCOPE_SDFGI) && p_render_data->reflection_probe.is_null();
		base_specialization.use_ssao = using_ssao;
		base_specialization.use_screen_space_shadows = using_screen_space_shadows;

		base_specialization.scene_use_ambient_cubemap = use_ambient_cubemap;
		base_specialization.scene_use_reflection_cubemap = use_reflection_cubemap;
		base_specialization.scene_roughness_limiter_enabled = p_render_data->render_buffers.is_valid() && screen_space_roughness_limiter_is_active();
		base_specialization.luminance_multiplier = p_render_data->render_buffers.is_valid() ? p_render_data->render_buffers->get_luminance_multiplier() : 1.0;
		base_specialization.float_color_dither = p_render_data->render_buffers.is_valid() && p_render_data->render_buffers->get_base_data_format() == RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32;
	}
	// The AO and the contact shadows are the opaque surface's behind a transparent one, so transparents don't take them,
	// as in Forward+.
	SceneShaderForwardMobile::ShaderSpecialization transparent_specialization = base_specialization;
	transparent_specialization.use_ssao = false;
	transparent_specialization.use_screen_space_shadows = false;

	{
		RDD::BreadcrumbMarker breadcrumb;
		if (rb_data.is_valid()) {
			RD::get_singleton()->draw_command_begin_label("Render 3D Pass");
			breadcrumb = RDD::BreadcrumbMarker::OPAQUE_PASS;
		} else {
			RD::get_singleton()->draw_command_begin_label("Render Reflection Probe Pass");
			breadcrumb = RDD::BreadcrumbMarker::REFLECTION_PROBES;
		}

		if (rb_data.is_valid() && headset_motion_vectors) {
			RID mv_fb = rb_data->get_motion_vectors_fb();

			if (mv_fb.is_valid()) {
				RENDER_TIMESTAMP("Render Motion Vectors");

				Vector<Color> mv_pass_clear;
				mv_pass_clear.push_back(Color(0, 0, 0, 0));

				RD::get_singleton()->draw_command_begin_label("Render Motion Vectors");

				RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, nullptr, RID(), samplers);
				RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, PASS_MODE_MOTION_VECTORS, rp_uniform_set, base_specialization);
				_render_list_with_draw_list(&render_list_params, mv_fb, RD::DRAW_CLEAR_ALL, mv_pass_clear);

				RD::get_singleton()->draw_command_end_label();
			}
		}

		if (using_ssao || using_screen_space_shadows) {
			// The camera's depth prepass, then the AO and the sun's contact shadows from it, before the opaque pass reads
			// them.
			RENDER_TIMESTAMP("Render Depth Pre-Pass");
			RD::get_singleton()->draw_command_begin_label("Render Depth Pre-Pass");

			_update_render_base_uniform_set();
			_setup_environment(p_render_data, is_reflection_probe, render_size, render_size, p_default_bg_color, true);

			RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, nullptr, RID(), samplers);
			RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, PASS_MODE_DEPTH, rp_uniform_set, base_specialization, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count);
			// Its two phases draw the whole depth, against which the opaque pass then draws both phases' records at once.
			render_list_params.cull_phase = mm_cull.two_phase_ran ? MM_CULL_PHASE_ONE : MM_CULL_PHASE_ALL;
			_render_list_with_draw_list(&render_list_params, rb_data->get_depth_prepass_fb(), RD::DRAW_CLEAR_DEPTH, Vector<Color>(), 0.0f, 0, p_render_data->render_region);
			if (mm_cull.two_phase_ran) {
				_occlusion_phase_two(p_render_data, rb, rb_data);
				render_list_params.cull_phase = MM_CULL_PHASE_TWO;
				_render_list_with_draw_list(&render_list_params, rb_data->get_depth_prepass_fb(), RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0, p_render_data->render_region);
			}

			RD::get_singleton()->draw_command_end_label();

			const RID thin_casters = _take_thin_casters(p_render_data, using_screen_space_shadows);
			if (using_ssao) {
				_process_ssao(p_render_data);
			}
			if (using_screen_space_shadows) {
				_process_screen_space_shadows(p_render_data, thin_casters);
			}
		}

		_update_vrs_before_opaque(p_render_data, using_ssao || using_screen_space_shadows, vrs_render_size);

		// opaque pass
		RD::get_singleton()->draw_command_begin_label("Render Opaque");

		p_render_data->scene_data->directional_light_count = p_render_data->directional_light_count;

		// Shadow pass can change the base uniform set samplers.
		_update_render_base_uniform_set();

		_setup_environment(p_render_data, is_reflection_probe, render_size, render_size, p_default_bg_color, p_render_data->render_buffers.is_valid());

		if (merge_transparent_pass && using_subpass_post_process) {
			RENDER_TIMESTAMP("Render Opaque + Transparent + Tonemap");
		} else if (merge_transparent_pass) {
			RENDER_TIMESTAMP("Render Opaque + Transparent");
		} else {
			RENDER_TIMESTAMP("Render Opaque");
		}

		RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, p_render_data, radiance_texture, samplers, true);

		// Set clear colors.
		Vector<Color> c;
		if (!load_color) {
			Color cc = clear_color * inverse_luminance_multiplier;
			if (rb_data.is_valid()) {
				cc.a = 0; // For transparent viewport backgrounds.
			}

			c.push_back(cc); // Our render buffer.
			if (rb_data.is_valid()) {
				if (use_msaa) {
					c.push_back(clear_color * inverse_luminance_multiplier); // Our resolve buffer.
				}
				if (using_subpass_post_process) {
					c.push_back(Color()); // Our 2D buffer we're copying into.
				}
			}
		}

		// With the depth prepass the opaque pass keeps its depth, unless that has one sample and this pass more.
		BitField<RD::DrawFlags> opaque_clear = (using_ssao || using_screen_space_shadows) && !use_msaa ? BitField<RD::DrawFlags>() : BitField<RD::DrawFlags>(RD::DRAW_CLEAR_DEPTH);
		if (!load_color) {
			opaque_clear.set_flag(RD::DRAW_CLEAR_COLOR_0);
		}
		if (rb_data.is_valid()) {
			// The resolve and the tonemap subpass write their whole targets, so tile based GPUs needn't load them.
			if (use_msaa) {
				opaque_clear.set_flag(RD::DRAW_IGNORE_COLOR_1); // Our resolve buffer.
			}
			if (using_subpass_post_process) {
				opaque_clear.set_flag(use_msaa ? RD::DRAW_IGNORE_COLOR_2 : RD::DRAW_IGNORE_COLOR_1); // Our 2D buffer.
			}
		}
		// Two-phase occlusion without a depth prepass: the pass ends after phase one, its colour and depth leave the tile
		// memory, and a second one loads them back for what is left. Its framebuffer stays the same, so do its pipelines. The
		// first writes nothing in the tonemap's subpass, so the 2D buffer needn't be stored after it.
		const bool two_passes = mm_cull.two_phase_ran && !using_ssao && !using_screen_space_shadows;
		RID unwritten_target;
		if (two_passes && using_subpass_post_process) {
			unwritten_target = _render_target_drawn_texture(rb->get_render_target(), rb->get_view_count());
			if (RD::get_singleton()->texture_is_discardable(unwritten_target)) {
				unwritten_target = RID();
			} else {
				RD::get_singleton()->texture_set_discardable(unwritten_target, true);
			}
		}
		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(framebuffer, opaque_clear, c, 0.0f, 0, p_render_data->render_region, breadcrumb);
		RD::FramebufferFormatID fb_format = RD::get_singleton()->framebuffer_get_format(framebuffer);

		if (copy_canvas) {
			if (p_render_data->scene_data->view_count > 1) {
				WARN_PRINT_ONCE("Canvas background is not supported in multiview!");
			} else {
				RID texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(rb->get_render_target());
				bool convert_to_linear = !hdr_render_target;

				copy_effects->copy_to_drawlist(draw_list, fb_format, texture, convert_to_linear, rb->get_luminance_multiplier());
			}
		}

		if (render_list[RENDER_LIST_OPAQUE].elements.size() > 0) {
			RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, PASS_MODE_COLOR, rp_uniform_set, base_specialization, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, !is_reflection_probe);
			render_list_params.framebuffer_format = fb_format;
			render_list_params.subpass = RD::get_singleton()->draw_list_get_current_pass(); // Should now always be 0.
			render_list_params.sss_split = using_sss;
			render_list_params.cull_phase = two_passes ? MM_CULL_PHASE_ONE : MM_CULL_PHASE_ALL;

			_render_list(draw_list, fb_format, &render_list_params, 0, render_list_params.element_count);
		}

		RD::get_singleton()->draw_command_end_label(); //Render Opaque

		if (draw_sky || draw_sky_fog_only) {
			RD::get_singleton()->draw_command_begin_label("Draw Sky");

			// Note, sky.setup should have been called up above and setup stuff we need.

			sky.draw_sky(draw_list, rb, p_render_data->environment, framebuffer, time, inverse_luminance_multiplier, sky_brightness_multiplier, sky_luminance_multiplier);

			RD::get_singleton()->draw_command_end_label(); // Draw Sky
		}

		if (two_passes) {
			if (using_subpass_post_process) {
				RD::get_singleton()->draw_list_switch_to_next_pass();
			}
			RD::get_singleton()->draw_list_end();
			if (unwritten_target.is_valid()) {
				RD::get_singleton()->texture_set_discardable(unwritten_target, false);
			}

			_occlusion_phase_two(p_render_data, rb, rb_data);

			RD::get_singleton()->draw_command_begin_label("Render Opaque (Phase Two)");
			draw_list = RD::get_singleton()->draw_list_begin(framebuffer, using_subpass_post_process ? RD::DRAW_IGNORE_COLOR_1 : RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0, p_render_data->render_region, breadcrumb);
			RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, PASS_MODE_COLOR, rp_uniform_set, base_specialization, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, !is_reflection_probe);
			render_list_params.framebuffer_format = fb_format;
			render_list_params.sss_split = using_sss;
			render_list_params.cull_phase = MM_CULL_PHASE_TWO;
			_render_list(draw_list, fb_format, &render_list_params, 0, render_list_params.element_count);
			RD::get_singleton()->draw_command_end_label();
		}

		if (merge_transparent_pass) {
			if (render_list[RENDER_LIST_ALPHA].element_info.size() > 0) {
				// transparent pass

				RD::get_singleton()->draw_command_begin_label("Render Transparent");

				rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, true);

				RenderListParameters render_list_params(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].element_info.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, PASS_MODE_COLOR_TRANSPARENT, rp_uniform_set, transparent_specialization, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, !is_reflection_probe);
				render_list_params.framebuffer_format = fb_format;
				render_list_params.subpass = RD::get_singleton()->draw_list_get_current_pass(); // Should now always be 0.

				_render_list(draw_list, fb_format, &render_list_params, 0, render_list_params.element_count);

				RD::get_singleton()->draw_command_end_label(); // Render Transparent Subpass
			}

			// blit to tonemap
			if (rb_data.is_valid() && using_subpass_post_process) {
				_post_process_subpass(p_render_data->render_buffers->get_internal_texture(), framebuffer, p_render_data);
			}

			RD::get_singleton()->draw_command_end_label(); // Render 3D Pass / Render Reflection Probe Pass

			RD::get_singleton()->draw_list_end();

			if (rb_data.is_valid() && using_subpass_post_process) {
				_vrs_adaptive_analyse(rb, false, false); // Tonemapped in the subpass above.
			}

			// note, if MSAA is used we should get an automatic resolve of the color buffer here.

			if (use_msaa && has_depth_texture_override && !supports_depth_resolve) {
				// We don't have a fallback for this, See PR #111322
				WARN_PRINT_ONCE("MSAA Depth buffer resolve is not supported on this platform.");
			}
		} else {
			// We're done with our subpasses so end our container pass
			// note, if MSAA is used we should get an automatic resolve of the color buffer here.

			RD::get_singleton()->draw_list_end();

			RD::get_singleton()->draw_command_end_label(); // Render 3D Pass / Render Reflection Probe Pass

			// The light under skin is added back in the transparent pass, unless something reads the picture before it.
			bool add_sss_light = using_sss;
			if (using_sss) {
				RD::get_singleton()->draw_command_begin_label("Render Subsurface Light");

				RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, PASS_MODE_COLOR, rp_uniform_set, base_specialization, false, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count);
				render_list_params.sss_diffuse = true;
				BitField<RD::DrawFlags> sss_draw_flags = RD::DRAW_CLEAR_COLOR_0;
				if (use_msaa) {
					sss_draw_flags.set_flag(RD::DRAW_IGNORE_COLOR_1); // The resolve's target.
				}
				const RID sss_fb = rb_data->get_sss_fb();
				render_list_params.framebuffer_format = RD::get_singleton()->framebuffer_get_format(sss_fb);
				draw_list = RD::get_singleton()->draw_list_begin(sss_fb, sss_draw_flags, { Color(0, 0, 0, 0) }, 0.0f, 0, sss_rect);
				RD::get_singleton()->draw_list_set_viewport(draw_list, p_render_data->render_region == Rect2i() ? Rect2(Point2(), screen_size) : Rect2(p_render_data->render_region));
				RD::get_singleton()->draw_list_enable_scissor(draw_list, sss_rect);
				_render_list(draw_list, render_list_params.framebuffer_format, &render_list_params, 0, render_list_params.element_count);
				RD::get_singleton()->draw_list_end();

				RD::get_singleton()->draw_command_end_label();

				_process_sss(p_render_data, sss_rect);

				if (ce_has_pre_transparent || scene_state.used_screen_texture) {
					add_sss_light = false;
					// (all of it with MSAA, whose resolve target is not loaded)
					draw_list = RD::get_singleton()->draw_list_begin(framebuffer, use_msaa ? RD::DRAW_IGNORE_COLOR_1 : RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0, use_msaa ? Rect2(p_render_data->render_region) : Rect2(sss_rect));
					copy_effects->add_to_drawlist(draw_list, fb_format, rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_SSS_DIFFUSE), rb->get_view_count(), screen_size, sss_rect, p_render_data->render_region);
					RD::get_singleton()->draw_list_end();
				}
			}

			// rendering effects
			if (ce_has_pre_transparent) {
				_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT, p_render_data);
			}

			if (scene_state.used_screen_texture || global_surface_data.screen_texture_used) {
				_render_buffers_ensure_screen_texture(p_render_data);

				if (scene_state.used_screen_texture) {
					// Copy screen texture to backbuffer so we can read from it
					_render_buffers_copy_screen_texture(p_render_data);
				}
			}

			if (use_msaa && has_depth_texture_override && !supports_depth_resolve) {
				// We don't have a fallback for this, See PR #111322
				WARN_PRINT_ONCE("MSAA Depth buffer resolve is not supported on this platform.");
			}

			if (scene_state.used_depth_texture || global_surface_data.depth_texture_used) {
				_render_buffers_ensure_depth_texture(p_render_data);

				if (scene_state.used_depth_texture) {
					// Copy depth texture to backbuffer so we can read from it.
					_render_buffers_copy_depth_texture(p_render_data, use_msaa && !supports_depth_resolve); // Note, once fallback for has_depth_texture_override works, we also don't need to do our resolve here.
				}
			}

			if (scene_state.half_size_count > 0) {
				_half_size_render(p_render_data, rb_data.ptr(), radiance_texture, samplers, reverse_cull, transparent_specialization, render_size, p_default_bg_color);
			}

			if (render_list[RENDER_LIST_ALPHA].element_info.size() > 0 || add_sss_light) {
				RD::get_singleton()->draw_command_begin_label("Render Transparent Pass");
				RENDER_TIMESTAMP("Render Transparent");

				rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, true);

				// this may be needed if we re-introduced steps that change info, not sure which do so in the previous implementation
				//_setup_environment(p_render_data, is_reflection_probe, screen_size, screen_size, p_default_bg_color, false);

				RenderListParameters render_list_params(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].element_info.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, PASS_MODE_COLOR, rp_uniform_set, transparent_specialization, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, !is_reflection_probe);
				render_list_params.framebuffer_format = fb_format;
				render_list_params.subpass = RD::get_singleton()->draw_list_get_current_pass(); // Should now always be 0.

				if (rb_data.is_valid()) {
					render_list_params.shade_once_element = _shade_once_pick(p_render_data);
					if (render_list_params.shade_once_element >= 0) {
						_shade_once_keep(p_render_data, rb_data.ptr(), render_list_params);
						rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, true);
						render_list_params.render_pass_uniform_set = rp_uniform_set;
						shade_once_textures.clear();
						RENDER_TIMESTAMP("Render Transparent");
					}
				}

				const bool only_sss = render_list_params.element_count == 0 && !use_msaa;
				draw_list = RD::get_singleton()->draw_list_begin(framebuffer, use_msaa ? RD::DRAW_IGNORE_COLOR_1 : RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0, only_sss ? Rect2(sss_rect) : Rect2(p_render_data->render_region), breadcrumb);
				if (add_sss_light) {
					copy_effects->add_to_drawlist(draw_list, fb_format, rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_SSS_DIFFUSE), rb->get_view_count(), screen_size, sss_rect, p_render_data->render_region);
				}
				_render_list(draw_list, fb_format, &render_list_params, 0, render_list_params.element_count - scene_state.half_size_count);
				if (scene_state.half_size_count > 0) {
					_half_size_blend(draw_list, fb_format, p_render_data, render_size, transparent_specialization.float_color_dither);
				}
				RD::get_singleton()->draw_list_end();

				RD::get_singleton()->draw_command_end_label(); // Render Transparent Pass
			}
		}
	}

	// A camera that moved in this frame will likely move in the next, which then needs this depth. A still or turning one
	// leaves it in the tile memory, and its first moving frame shades at full rate.
	if (rb_data.is_valid() && vrs && rb->get_vrs_mode() == RSE::VIEWPORT_VRS_ADAPTIVE && rb->get_view_count() == 1 && !using_ssao && !using_screen_space_shadows && (!use_msaa || supports_depth_resolve) && _camera_moved(p_render_data->scene_data)) {
		vrs->adaptive_keep_depth(rb);
	}

	if (rb_data.is_valid() && !using_subpass_post_process) {
		RD::get_singleton()->draw_command_begin_label("Post Process Pass");

		if (ce_has_post_transparent) {
			_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_TRANSPARENT, p_render_data);
		}

		if (upscales_temporally) {
			_upscale_temporally(p_render_data, samplers, reverse_cull, base_specialization);
		}

		// If we need extra effects we do this in its own pass
		RENDER_TIMESTAMP("Tonemap");

		_render_buffers_post_process_and_tonemap(p_render_data, use_msaa);

		RD::get_singleton()->draw_command_end_label(); // Post process pass
	}

	if (rb_data.is_valid()) {
		_disable_clear_request(p_render_data);
	}

	_render_buffers_debug_draw(p_render_data);
}

int RenderForwardMobile::_shade_once_pick(const RenderDataRD *p_render_data) const {
	const Ref<RenderSceneBuffersRD> &rb = p_render_data->render_buffers;
	// Several samples a pixel differ in their varyings, and two eyes would need two of each texture.
	const bool possible = GLOBAL_GET_CACHED(bool, "rendering/shading/shade_once/enabled") && rb->get_view_count() == 1 && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED;
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderList &list = render_list[RENDER_LIST_ALPHA];
	int picked = -1;
	uint32_t picked_vertices = 0;
	uint32_t asked = 0;
	for (uint32_t i = 0; i < list.elements.size() - scene_state.half_size_count; i++) { // Those at half size come last and are drawn on their own.
		const GeometryInstanceSurfaceDataCache *surf = list.elements[i];
		if (surf->shader->shade_once_targets == 0) {
			continue;
		}
		asked++;
		const RenderElementInfo &info = list.element_info[i];
		if (!possible || surf->owner->data->base_type != RSE::INSTANCE_MESH || surf->owner->instance_count != 1 || info.cull_command != 0 || info.cluster_job != 0 || (surf->primitive != RSE::PRIMITIVE_TRIANGLES && surf->primitive != RSE::PRIMITIVE_TRIANGLE_STRIP)) {
			continue;
		}
		// The textures hold one surface: the finest, whose small triangles shade the most pixels again.
		const uint32_t vertices = mesh_storage->mesh_surface_get_vertex_count(surf->surface);
		if (vertices > picked_vertices) {
			picked_vertices = vertices;
			picked = i;
		}
	}
	perf_feature_add_render(PERF_SHADE_ONCE_ASKED, asked, RSG::rasterizer->get_frame_number());
	perf_feature_add_render(PERF_SHADE_ONCE_DRAWN, picked >= 0 ? 1 : 0, RSG::rasterizer->get_frame_number());
	return picked;
}

void RenderForwardMobile::_shade_once_keep(const RenderDataRD *p_render_data, RenderBufferDataForwardMobile *p_buffers, const RenderListParameters &p_params) {
	RD::get_singleton()->draw_command_begin_label("Keep Varyings");
	RENDER_TIMESTAMP("Keep Varyings");

	const int element = p_params.shade_once_element;
	const RID fb = p_buffers->get_shade_once_fb(p_params.elements[element]->shader, shade_once_textures);
	RenderListParameters params = p_params;
	params.shade_once_write = true;
	params.framebuffer_format = RD::get_singleton()->framebuffer_get_format(fb);
	params.use_material_feedback = false;

	// Of the varyings only the first texture needs clearing: its depth says where the rest hold something.
	const Vector<Color> clear = { Color(0, 0, 0, 0) };
	const BitField<RD::DrawFlags> flags = RD::DRAW_CLEAR_COLOR_0 | RD::DRAW_IGNORE_COLOR_1 | RD::DRAW_IGNORE_COLOR_2 | RD::DRAW_IGNORE_COLOR_3 | RD::DRAW_CLEAR_DEPTH;
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(fb, flags, clear, 0.0f, 0, Rect2(p_render_data->render_region));
	_render_list(draw_list, params.framebuffer_format, &params, element, element + 1);
	RD::get_singleton()->draw_list_end();

	RD::get_singleton()->draw_command_end_label();
}

bool RenderForwardMobile::_half_size_possible(const RenderDataRD *p_render_data) const {
	if (p_render_data->render_buffers.is_null() || p_render_data->reflection_probe.is_valid() || !p_render_data->render_buffers->has_custom_data(RB_SCOPE_MOBILE) || get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_DISABLED) {
		return false;
	}
	// (Made with the first surface that asks: a shader changed since then waits a frame.)
	return half_size_blend && GLOBAL_GET_CACHED(bool, "rendering/shading/half_resolution/enabled");
}

// Pixels of a picture of p_size that p_share (0 to 1) covers, and p_margin more on each side.
static Rect2i _pixels_of(const Rect2 &p_share, const Size2i &p_size, int p_margin) {
	const Point2i from = Point2i((p_share.position * Size2(p_size)).floor()) - Point2i(p_margin, p_margin);
	const Point2i to = Point2i((p_share.get_end() * Size2(p_size)).ceil()) + Point2i(p_margin, p_margin);
	return Rect2i(from, to - from).intersection(Rect2i(Point2i(), p_size));
}

void RenderForwardMobile::_half_size_render(RenderDataRD *p_render_data, RenderBufferDataForwardMobile *p_buffers, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, bool p_reverse_cull, SceneShaderForwardMobile::ShaderSpecialization p_specialization, const Size2i &p_render_size, const Color &p_default_bg_color) {
	const Size2i half_size = RendererRD::HalfSizeBlend::half_of(p_render_size);
	// (More on each side than the blend reads.)
	const Rect2i region = _pixels_of(scene_state.half_size_bounds, half_size, 3);
	if (!region.has_area()) {
		return;
	}
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	RD::get_singleton()->draw_command_begin_label("Render Transparent (Half Resolution)");
	RENDER_TIMESTAMP("Render Transparent (Half Resolution)");

	// The same view on fewer pixels.
	_setup_environment(p_render_data, false, half_size, half_size, p_default_bg_color, true);
	const RID uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, p_radiance_texture, p_samplers, true);

	// Its noise would be twice as coarse: the blend adds its own.
	p_specialization.float_color_dither = false;
	p_specialization.use_material_debanding = false;
	p_specialization.half_size = true;
	RenderList &list = render_list[RENDER_LIST_ALPHA];
	const RID fb = p_buffers->get_half_size_fb();
	const RD::FramebufferFormatID fb_format = RD::get_singleton()->framebuffer_get_format(fb);
	RenderListParameters params(list.elements.ptr(), list.element_info.ptr(), list.elements.size(), p_reverse_cull, PASS_MODE_COLOR, uniform_set, p_specialization, false, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, true);
	params.framebuffer_format = fb_format;

	const Vector<Color> clear = { Color(0, 0, 0, 0) };
	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(fb, RD::DRAW_CLEAR_COLOR_0 | RD::DRAW_CLEAR_DEPTH, clear, 0.0f, 0, region);
	RD::get_singleton()->draw_list_set_viewport(draw_list, Rect2(Point2(), half_size));
	RD::get_singleton()->draw_list_enable_scissor(draw_list, region);
	half_size_blend->draw_depth(draw_list, fb_format, rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH), rb->get_view_count(), p_render_size, rb->get_internal_size());
	_render_list(draw_list, fb_format, &params, params.element_count - scene_state.half_size_count, params.element_count);
	RD::get_singleton()->draw_list_end();

	// The passes after this one draw the whole picture again.
	_setup_environment(p_render_data, false, p_render_size, p_render_size, p_default_bg_color, true);
	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardMobile::_half_size_blend(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_fb_format, RenderDataRD *p_render_data, const Size2i &p_render_size, bool p_float_color_dither) {
	const Rect2i region = _pixels_of(scene_state.half_size_bounds, p_render_size, 2);
	if (!region.has_area()) {
		return;
	}
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	// An orthographic view has no distance to take a share of: take the one at which a 75 degree view would be as tall.
	const RenderSceneDataRD *scene_data = p_render_data->scene_data;
	float orthographic_scale = 0.0f;
	if (scene_data->cam_orthogonal) {
		const float distance = scene_data->cam_projection.get_viewport_half_extents().y * 2.0f / 1.5f;
		orthographic_scale = (scene_data->cam_projection.get_z_far() - scene_data->cam_projection.get_z_near()) / MAX(distance, 1e-5f);
	}
	RD::get_singleton()->draw_list_set_viewport(p_draw_list, Rect2(Point2(), p_render_size));
	RD::get_singleton()->draw_list_enable_scissor(p_draw_list, region);
	half_size_blend->blend(p_draw_list, p_fb_format, rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_HALF_SIZE_COLOR), rb->get_texture(RB_SCOPE_MOBILE, RB_TEX_HALF_SIZE_DEPTH), rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH), rb->get_view_count(), p_render_size, rb->get_internal_size(), orthographic_scale, p_float_color_dither);
}

/* these are being called from RendererSceneRenderRD::_pre_opaque_render */

void RenderForwardMobile::_render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier, float p_screen_mesh_lod_threshold, bool p_open_pass, bool p_close_pass, bool p_clear_region, RenderingServerTypes::RenderInfo *p_render_info, const Transform3D &p_main_cam_transform, const RendererSceneRender::RenderShadowData *p_shadow_data, const Size2i &p_viewport_size) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	ERR_FAIL_COND(!light_storage->owns_light_instance(p_light));

	RID base = light_storage->light_instance_get_base_light(p_light);

	Rect2i atlas_rect;
	uint32_t atlas_size = 1;
	RID atlas_fb;

	bool using_dual_paraboloid = false;
	bool using_dual_paraboloid_flip = false;
	Vector2i dual_paraboloid_offset;
	RID render_fb;
	RID render_texture;
	float zfar;

	thin_caster_push = 0.0f;
	bool use_pancake = false;
	bool render_cubemap = false;
	bool finalize_cubemap = false;

	bool flip_y = false;

	Projection light_projection;
	Transform3D light_transform;

	if (light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL) {
		//set pssm stuff
		uint64_t last_scene_shadow_pass = light_storage->light_instance_get_shadow_pass(p_light);
		if (last_scene_shadow_pass != get_scene_pass()) {
			light_storage->light_instance_set_directional_rect(p_light, light_storage->get_directional_shadow_rect());
			light_storage->directional_shadow_increase_current_light();
			light_storage->light_instance_set_shadow_pass(p_light, get_scene_pass());
		}

		use_pancake = light_storage->light_get_param(base, RSE::LIGHT_PARAM_SHADOW_PANCAKE_SIZE) > 0;
		thin_caster_push = light_storage->light_instance_get_directional_shadow_bias(p_light, p_pass);
		light_projection = light_storage->light_instance_get_shadow_camera(p_light, p_pass);
		light_transform = light_storage->light_instance_get_shadow_transform(p_light, p_pass);

		atlas_rect = light_storage->light_instance_get_directional_rect(p_light);

		if (light_storage->light_directional_get_shadow_mode(base) == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_4_SPLITS) {
			atlas_rect.size.width /= 2;
			atlas_rect.size.height /= 2;

			if (p_pass == 1) {
				atlas_rect.position.x += atlas_rect.size.width;
			} else if (p_pass == 2) {
				atlas_rect.position.y += atlas_rect.size.height;
			} else if (p_pass == 3) {
				atlas_rect.position += atlas_rect.size;
			}
		} else if (light_storage->light_directional_get_shadow_mode(base) == RSE::LIGHT_DIRECTIONAL_SHADOW_PARALLEL_2_SPLITS) {
			atlas_rect.size.height /= 2;

			if (p_pass == 0) {
			} else {
				atlas_rect.position.y += atlas_rect.size.height;
			}
		}

		float directional_shadow_size = light_storage->directional_shadow_get_size();
		Rect2 atlas_rect_norm = atlas_rect;
		atlas_rect_norm.position /= directional_shadow_size;
		atlas_rect_norm.size /= directional_shadow_size;
		light_storage->light_instance_set_directional_shadow_atlas_rect(p_light, p_pass, atlas_rect_norm);

		zfar = RSG::light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE);

		render_fb = light_storage->direction_shadow_get_fb();
		render_texture = RID();
		flip_y = true;

	} else {
		//set from shadow atlas

		ERR_FAIL_COND(!light_storage->owns_shadow_atlas(p_shadow_atlas));
		ERR_FAIL_COND(!light_storage->shadow_atlas_owns_light_instance(p_shadow_atlas, p_light));

		RSG::light_storage->shadow_atlas_update(p_shadow_atlas);

		uint32_t key = light_storage->shadow_atlas_get_light_instance_key(p_shadow_atlas, p_light);

		uint32_t quadrant = (key >> RendererRD::LightStorage::QUADRANT_SHIFT) & 0x3;
		uint32_t shadow = key & RendererRD::LightStorage::SHADOW_INDEX_MASK;
		uint32_t subdivision = light_storage->shadow_atlas_get_quadrant_subdivision(p_shadow_atlas, quadrant);

		ERR_FAIL_INDEX((int)shadow, light_storage->shadow_atlas_get_quadrant_shadow_size(p_shadow_atlas, quadrant));

		uint32_t shadow_atlas_size = light_storage->shadow_atlas_get_size(p_shadow_atlas);
		uint32_t quadrant_size = shadow_atlas_size >> 1;

		atlas_rect.position.x = (quadrant & 1) * quadrant_size;
		atlas_rect.position.y = (quadrant >> 1) * quadrant_size;

		uint32_t shadow_size = (quadrant_size / subdivision);
		atlas_rect.position.x += (shadow % subdivision) * shadow_size;
		atlas_rect.position.y += (shadow / subdivision) * shadow_size;

		atlas_rect.size.width = shadow_size;
		atlas_rect.size.height = shadow_size;

		zfar = light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE);

		if (light_storage->light_get_type(base) == RSE::LIGHT_OMNI) {
			bool wrap = (shadow + 1) % subdivision == 0;
			dual_paraboloid_offset = wrap ? Vector2i(1 - subdivision, 1) : Vector2i(1, 0);

			if (light_storage->light_omni_get_shadow_mode(base) == RSE::LIGHT_OMNI_SHADOW_CUBE) {
				render_texture = light_storage->get_cubemap(shadow_size / 2);
				render_fb = light_storage->get_cubemap_fb(shadow_size / 2, p_pass);

				light_projection = light_storage->light_instance_get_shadow_camera(p_light, p_pass);
				light_transform = light_storage->light_instance_get_shadow_transform(p_light, p_pass);
				render_cubemap = true;
				finalize_cubemap = p_pass == 5;
				atlas_fb = light_storage->shadow_atlas_get_fb(p_shadow_atlas);

				atlas_size = shadow_atlas_size;

				if (p_pass == 0) {
					_render_shadow_begin();
				}

			} else {
				atlas_rect.position.x += 1;
				atlas_rect.position.y += 1;
				atlas_rect.size.x -= 2;
				atlas_rect.size.y -= 2;

				atlas_rect.position += p_pass * atlas_rect.size * dual_paraboloid_offset;

				light_projection = light_storage->light_instance_get_shadow_camera(p_light, 0);
				light_transform = light_storage->light_instance_get_shadow_transform(p_light, 0);

				using_dual_paraboloid = true;
				using_dual_paraboloid_flip = p_pass == 1;
				render_fb = light_storage->shadow_atlas_get_fb(p_shadow_atlas);
				flip_y = true;
			}

		} else if (light_storage->light_get_type(base) == RSE::LIGHT_SPOT) {
			light_projection = light_storage->light_instance_get_shadow_camera(p_light, 0);
			light_transform = light_storage->light_instance_get_shadow_transform(p_light, 0);

			render_fb = light_storage->shadow_atlas_get_fb(p_shadow_atlas);

			flip_y = true;
		} else if (light_storage->light_get_type(base) == RSE::LIGHT_AREA) {
			Vector2 area_size = light_storage->light_area_get_size(base);
			zfar = light_storage->light_get_param(base, RSE::LIGHT_PARAM_RANGE) + area_size.length() / 2.0;

			light_transform = light_storage->light_instance_get_shadow_transform(p_light, 0);
			light_projection = light_storage->light_instance_get_shadow_camera(p_light, 0);

			render_fb = light_storage->shadow_atlas_get_fb(p_shadow_atlas);
			flip_y = true;
			using_dual_paraboloid = true;
		}
	}

	// (the culling marks every spot and cube shadow `cached` whatever the renderer; without the setting every caster is in
	// `instances`, drawn as before)
	const bool cached = p_shadow_data && p_shadow_data->cached && _cached_shadows_enabled();
	const bool directional = light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL;
	// Cached shadows (docs/ideas/mobile-shadow-caching.md), as Forward+ keeps them (its _render_shadow_pass()): the still
	// casters in a cache of the light's own, put back each frame under what moves. Put back by a quad inside the moving
	// casters' own render pass (ShadowPass::restore_in_pass), or by a copy into the atlas first.
	if (directional && cached) {
		// A cached cascade: its still casters' layer in one of the light's pooled textures (`cache_layer`), drawn whole
		// when asked or just made; else scrolled within itself (through the light's scratch texture) and only its changed
		// pages drawn. Its casters take their mesh LOD from the cascade's texels only (lod multiplier 0 and the texel
		// floor), so pages drawn frames apart match.
		RID directional_texture = light_storage->directional_shadow_get_texture();
		light_storage->light_instance_ensure_cascade_cache(p_light, atlas_rect.size, light_storage->directional_shadow_get_depth_format());
		const Vector3 atlas_position(atlas_rect.position.x, atlas_rect.position.y, 0);
		const Vector3 atlas_size_3d(atlas_rect.size.x, atlas_rect.size.y, 1);
		const bool movers_restore = p_shadow_data->mover_restore && !p_shadow_data->mover_save;
		if (p_shadow_data->mover_save) {
			// Kept for some frames: a copy of the cascade without what goes places, taken once it is drawn.
			_render_shadow_add_copy(directional_texture, 0, atlas_position, light_storage->light_instance_get_cascade_cache_movers(p_light, p_pass), 0, Vector3(), atlas_size_3d);
			scene_state.shadow_passes[scene_state.shadow_passes.size() - 1].movers = true;
		}
		if (movers_restore || p_shadow_data->mover_instances.size() > 0) {
			// What goes places, over that copy put back (or over the cascade as just drawn).
			_render_shadow_append(render_fb, p_shadow_data->mover_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, false, false, false, p_render_info, p_main_cam_transform, p_viewport_size);
			if (movers_restore) {
				_render_shadow_set_copy(light_storage->light_instance_get_cascade_cache_movers(p_light, p_pass), directional_texture, atlas_position, atlas_size_3d, 0, 0);
			}
			scene_state.shadow_passes[scene_state.shadow_passes.size() - 1].movers = true;
		}
		if (p_shadow_data->movers_only) {
			return; // Kept: the atlas holds the rest.
		}
		const int which = p_shadow_data->cache_layer;
		const bool made = light_storage->light_instance_take_cascade_cache_fresh(p_light, which);
		// The clip space of a projection over the layer scaled and moved so `p_rect` (texels) fills it, depth untouched.
		const auto to_rect = [&](const Rect2i &p_rect) -> Projection {
			const double sx = double(p_rect.size.x) / atlas_rect.size.x;
			const double sy = double(p_rect.size.y) / atlas_rect.size.y;
			const double cx = -1.0 + (2.0 * p_rect.position.x + p_rect.size.x) / atlas_rect.size.x;
			const double cy = -1.0 + (2.0 * p_rect.position.y + p_rect.size.y) / atlas_rect.size.y;
			Projection m;
			m.columns[0][0] = 1.0 / sx;
			m.columns[1][1] = 1.0 / sy;
			m.columns[3][0] = -cx / sx;
			m.columns[3][1] = -cy / sy;
			return m;
		};
		RID layer_fb = light_storage->light_instance_get_cascade_cache_fb(p_light, which);
		if (made || p_shadow_data->static_redraw) {
			_render_shadow_append(layer_fb, p_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, 0.0, p_screen_mesh_lod_threshold, Rect2i(Point2i(), atlas_rect.size), flip_y, true, p_open_pass, false, p_render_info, p_main_cam_transform, p_viewport_size);
		} else {
			if (p_shadow_data->scroll && p_shadow_data->copy_size.x > 0 && p_shadow_data->copy_size.y > 0) {
				const RID from = light_storage->light_instance_get_cascade_cache(p_light, p_shadow_data->copy_layer);
				const RID to = light_storage->light_instance_get_cascade_cache(p_light, which);
				const Vector3 copy_size(p_shadow_data->copy_size.x, p_shadow_data->copy_size.y, 1);
				if (from == to) {
					// Within one texture: out to the scratch texture and back, moved (a copy's source and destination may
					// not overlap in one image).
					const RID scratch = light_storage->light_instance_get_cascade_cache_scratch(p_light);
					_render_shadow_add_copy(from, 0, Vector3(p_shadow_data->copy_from.x, p_shadow_data->copy_from.y, 0), scratch, 0, Vector3(), copy_size);
					_render_shadow_add_copy(scratch, 0, Vector3(), to, 0, Vector3(p_shadow_data->copy_to.x, p_shadow_data->copy_to.y, 0), copy_size);
				} else {
					_render_shadow_add_copy(from, 0, Vector3(p_shadow_data->copy_from.x, p_shadow_data->copy_from.y, 0), to, 0, Vector3(p_shadow_data->copy_to.x, p_shadow_data->copy_to.y, 0), copy_size);
				}
			}
			// Each rectangle drawn again with the slice of the cascade's projection over it.
			for (int r = 0; r < p_shadow_data->redraw_rect_count; r++) {
				const Rect2i &rect = p_shadow_data->redraw_rects[r];
				_render_shadow_append(layer_fb, p_shadow_data->redraw_instances[r], to_rect(rect) * light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, 0.0, p_screen_mesh_lod_threshold, rect, flip_y, true, false, false, p_render_info, p_main_cam_transform, p_viewport_size);
			}
		}
		if (p_shadow_data->build_layer >= 0 && p_shadow_data->build_rect.size.x > 0 && p_shadow_data->build_rect.size.y > 0) {
			// A band of the layer being made ahead for the light's new axes, in the same way.
			const Rect2i &rect = p_shadow_data->build_rect;
			light_storage->light_instance_take_cascade_cache_fresh(p_light, p_shadow_data->build_layer);
			_render_shadow_append(light_storage->light_instance_get_cascade_cache_fb(p_light, p_shadow_data->build_layer), p_shadow_data->build_instances, to_rect(rect) * p_shadow_data->build_projection, p_shadow_data->build_transform, zfar, 0, 0, false, false, use_pancake, 0.0, p_screen_mesh_lod_threshold, rect, flip_y, true, false, false, p_render_info, p_main_cam_transform, p_viewport_size);
		}
		// What moves, drawn over the layer put back into the cascade's square.
		mm_cull.view_receiver_mask = _mm_receiver_mask_of(p_shadow_data);
		_render_shadow_append(render_fb, p_shadow_data->dynamic_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, false, false, p_close_pass, p_render_info, p_main_cam_transform, p_viewport_size);
		mm_cull.view_receiver_mask = 0xFFFFFFFF;
		_render_shadow_set_copy(light_storage->light_instance_get_cascade_cache(p_light, which), directional_texture, atlas_position, atlas_size_3d, 0, 0);
	} else if (render_cubemap && cached) {
		// The still casters into the light's own cube when they changed (or it was just made), then that face copied into
		// the shared cube and what moves drawn over it (a copy: the cube is redrawn into the atlas after).
		const int side = RD::get_singleton()->texture_get_format(render_texture).width;
		light_storage->light_instance_ensure_shadow_cache(p_light, Size2i(side, side), light_storage->get_cubemap_depth_format(), true);
		const bool made = light_storage->light_instance_take_shadow_cache_fresh(p_light, p_pass);
		if (made || p_shadow_data->static_redraw) {
			_render_shadow_append(light_storage->light_instance_get_shadow_cache_fb(p_light, p_pass), p_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, true, true, true, p_render_info, p_main_cam_transform);
		}
		mm_cull.lamp_moving_casters = true;
		_render_shadow_append(render_fb, p_shadow_data->dynamic_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, false, false, true, p_render_info, p_main_cam_transform);
		mm_cull.lamp_moving_casters = false;
		_render_shadow_set_copy(light_storage->light_instance_get_shadow_cache(p_light), render_texture, Vector3(), Vector3(side, side, 1), p_pass);
		scene_state.shadow_passes[scene_state.shadow_passes.size() - 1].restore_in_pass = false;
	} else if (render_cubemap) {
		//rendering to cubemap
		_render_shadow_append(render_fb, p_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, true, true, true, p_render_info, p_main_cam_transform);
	}
	if (render_cubemap) {
		if (finalize_cubemap) {
			_render_shadow_process();
			_render_shadow_end();

			// reblit
			Rect2 atlas_rect_norm = atlas_rect;
			atlas_rect_norm.position /= float(atlas_size);
			atlas_rect_norm.size /= float(atlas_size);
			copy_effects->copy_cubemap_to_dp(render_texture, atlas_fb, atlas_rect_norm, atlas_rect.size, light_projection.get_z_near(), zfar, false);
			atlas_rect_norm.position += Vector2(dual_paraboloid_offset) * atlas_rect_norm.size;
			copy_effects->copy_cubemap_to_dp(render_texture, atlas_fb, atlas_rect_norm, atlas_rect.size, light_projection.get_z_near(), zfar, true);

			//restore transform so it can be properly used
			light_storage->light_instance_set_shadow_transform(p_light, Projection(), light_storage->light_instance_get_base_transform(p_light), zfar, 0, 0, 0);
		}

	} else if (directional && cached) {
		// drawn above
	} else if (cached && !using_dual_paraboloid && p_shadow_atlas.is_valid()) {
		// A spot: the still casters into the light's own square when they changed, then the square put back into the
		// atlas and what moves drawn over it there.
		RID atlas_texture = light_storage->shadow_atlas_get_texture(p_shadow_atlas);
		const bool made = light_storage->light_instance_ensure_shadow_cache(p_light, atlas_rect.size, RD::get_singleton()->texture_get_format(atlas_texture).format, false);
		if (made || p_shadow_data->static_redraw) {
			_render_shadow_append(light_storage->light_instance_get_shadow_cache_fb(p_light, 0), p_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2i(Point2i(), atlas_rect.size), flip_y, true, p_open_pass, false, p_render_info, p_main_cam_transform);
		}
		mm_cull.lamp_moving_casters = true;
		_render_shadow_append(render_fb, p_shadow_data->dynamic_instances, light_projection, light_transform, zfar, 0, 0, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, false, false, p_close_pass, p_render_info, p_main_cam_transform);
		mm_cull.lamp_moving_casters = false;
		_render_shadow_set_copy(light_storage->light_instance_get_shadow_cache(p_light), atlas_texture, Vector3(atlas_rect.position.x, atlas_rect.position.y, 0), Vector3(atlas_rect.size.x, atlas_rect.size.y, 1), 0);
	} else {
		//render shadow
		mm_cull.view_receiver_mask = directional ? _mm_receiver_mask_of(p_shadow_data) : 0xFFFFFFFF;
		_render_shadow_append(render_fb, p_instances, light_projection, light_transform, zfar, 0, 0, using_dual_paraboloid, using_dual_paraboloid_flip, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, p_clear_region, p_open_pass, p_close_pass, p_render_info, p_main_cam_transform);
		mm_cull.view_receiver_mask = 0xFFFFFFFF;
	}
}

bool RenderForwardMobile::_cached_shadows_enabled() {
	return GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/mobile/cached_shadows") && RD::get_singleton()->has_feature(RD::SUPPORTS_PARTIAL_DEPTH_COPIES);
}

bool RenderForwardMobile::_cached_shadow_restore_in_pass() {
	return GLOBAL_GET_CACHED(int, "rendering/lights_and_shadows/mobile/cached_shadow_restore") == 0;
}

void RenderForwardMobile::_render_shadow_set_copy(RID p_from, RID p_to, const Vector3 &p_to_pos, const Vector3 &p_size, uint32_t p_layer, int p_from_layer) {
	SceneState::ShadowPass &pass = scene_state.shadow_passes[scene_state.shadow_passes.size() - 1];
	pass.copy_from = p_from;
	pass.copy_to = p_to;
	pass.copy_from_pos = Vector3();
	pass.copy_to_pos = p_to_pos;
	pass.copy_size = p_size;
	pass.copy_layer = p_layer;
	pass.copy_from_layer = p_from_layer < 0 ? p_layer : uint32_t(p_from_layer);
	// Put back in the pass when the cache is a whole sampleable texture going into the pass's own square.
	pass.restore_in_pass = _cached_shadow_restore_in_pass() && pass.copy_from_layer == 0 && pass.copy_layer == 0 && pass.rect.size == Size2i(int(p_size.x), int(p_size.y)) && pass.rect.position == Point2i(int(p_to_pos.x), int(p_to_pos.y));
}

void RenderForwardMobile::_render_shadow_add_copy(RID p_from, uint32_t p_from_layer, const Vector3 &p_from_pos, RID p_to, uint32_t p_to_layer, const Vector3 &p_to_pos, const Vector3 &p_size) {
	SceneState::ShadowPass pass;
	pass.element_from = 0;
	pass.element_count = 0;
	pass.flip_cull = false;
	pass.pass_mode = PASS_MODE_SHADOW;
	pass.lod_distance_multiplier = 0.0;
	pass.screen_mesh_lod_threshold = 0.0;
	pass.clear_depth = false;
	pass.copy_only = true;
	pass.copy_from = p_from;
	pass.copy_from_layer = p_from_layer;
	pass.copy_from_pos = p_from_pos;
	pass.copy_to = p_to;
	pass.copy_layer = p_to_layer;
	pass.copy_to_pos = p_to_pos;
	pass.copy_size = p_size;
	scene_state.shadow_passes.push_back(pass);
}

void RenderForwardMobile::_render_shadow_begin() {
	scene_state.shadow_passes.clear();
	scene_state.shadow_uniform_count = 0;
	RD::get_singleton()->draw_command_begin_label("Shadow Setup");
	_update_render_base_uniform_set();

	render_list[RENDER_LIST_SECONDARY].clear();
	secondary_list_frame = RD::get_singleton()->get_frames_drawn();
}

// As RenderForwardClustered::_fill_secondary_list(): a pass that draws by itself (a ground page's bake, a collider's height
// map, a voxelisation) adds its elements to those the frame has already sent and draws from there. Each would otherwise
// take a whole instance buffer, and a ground's first frame bakes hundreds of pages.
uint32_t RenderForwardMobile::_fill_secondary_list(const RenderDataRD &p_render_data, PassMode p_pass_mode) {
	RenderList &rl = render_list[RENDER_LIST_SECONDARY];
	const uint64_t frame = RD::get_singleton()->get_frames_drawn();
	if (secondary_list_frame != frame) {
		rl.clear();
		secondary_list_frame = frame;
	}
	const uint32_t from = rl.elements.size();
	_fill_render_list(RENDER_LIST_SECONDARY, &p_render_data, p_pass_mode, true);
	const uint32_t count = rl.elements.size() - from;
	rl.sort_by_key_range(from, count);
	_fill_instance_data(RENDER_LIST_SECONDARY, from, count);
	return from;
}

RenderForwardMobile::RenderListParameters RenderForwardMobile::_secondary_list_parameters(uint32_t p_from, bool p_reverse_cull, PassMode p_pass_mode, RID p_render_pass_uniform_set) {
	RenderList &rl = render_list[RENDER_LIST_SECONDARY];
	RenderListParameters params(rl.elements.ptr() + p_from, rl.element_info.ptr() + p_from, rl.elements.size() - p_from, p_reverse_cull, p_pass_mode, p_render_pass_uniform_set, scene_shader.default_specialization);
	params.element_offset = p_from;
	return params;
}

void RenderForwardMobile::_render_shadow_append(RID p_framebuffer, const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform, float p_zfar, float p_bias, float p_normal_bias, bool p_use_dp, bool p_use_dp_flip, bool p_use_pancake, float p_lod_distance_multiplier, float p_screen_mesh_lod_threshold, const Rect2i &p_rect, bool p_flip_y, bool p_clear_region, bool p_begin, bool p_end, RenderingServerTypes::RenderInfo *p_render_info, const Transform3D &p_main_cam_transform, const Size2i &p_viewport_size) {
	SceneState::ShadowPass shadow_pass;

	if (p_render_info) {
		// Summed over the frame's shadow passes (each pass used to overwrite the count, so only the last one showed).
		p_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME] += p_instances.size();
		p_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += p_instances.size();
	}

	RenderSceneDataRD scene_data;
	scene_data.flip_y = !p_flip_y; // Q: Why is this inverted? Do we assume flip in shadow logic?
	scene_data.cam_projection = p_projection;
	scene_data.cam_transform = p_transform;
	scene_data.view_projection[0] = p_projection;
	scene_data.z_near = 0.0;
	scene_data.z_far = p_zfar;
	scene_data.lod_distance_multiplier = p_lod_distance_multiplier;
	scene_data.dual_paraboloid_side = p_use_dp_flip ? -1 : 1;
	scene_data.opaque_prepass_threshold = 0.1;
	scene_data.time = time;
	scene_data.time_step = time_step;
	scene_data.main_cam_transform = p_main_cam_transform;
	scene_data.thin_caster_push = thin_caster_push;
	scene_data.shadow_pass = true; // Casters take their shadow-only levels of detail, as in Forward+.

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.instances = &p_instances;
	render_data.render_info = p_render_info;

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_framebuffer);
	Size2i viewport_size = p_rect.size;
	if (viewport_size == Size2()) {
		viewport_size = screen_size;
	}
	// SHADOW_TEXEL, as in Forward+: a redrawn part's projection is the cascade's rescaled into its rectangle, so this is
	// the cascade's own texel in every draw. 0 with the thinning off, so the blades are not widened for it.
	const bool shadow_thinning = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_thinning");
	scene_data.shadow_texel = (shadow_thinning && p_projection.is_orthogonal() && viewport_size.x > 0 && p_projection.columns[0][0] != 0.0f) ? float(2.0 / (double(p_projection.columns[0][0]) * viewport_size.x)) : 0.0f;
	scene_data.set_dither_origin(p_projection, p_transform, Rect2i(p_rect.position, viewport_size));
	_setup_environment(&render_data, true, screen_size, viewport_size, Color(), false, p_use_pancake);
	const uint32_t uniform_index = scene_state.shadow_uniform_count++;

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLE_LOD) {
		scene_data.screen_mesh_lod_threshold = 0.0;
	} else {
		scene_data.screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
	}
	// Cached shadows: a cascade's floor on its casters' LOD distance, as Forward+'s (shadow_texel_lod), so the still
	// layer's casters (drawn with multiplier 0) take their level from the cascade's texel and pages drawn frames apart
	// match.
	static const bool shadow_texel_lod = GLOBAL_GET("rendering/mesh_lod/lod_change/shadow_texel_lod");
	if (shadow_texel_lod && _cached_shadows_enabled() && p_projection.is_orthogonal() && viewport_size.x > 0 && p_viewport_size.x > 0) {
		scene_data.shadow_lod_floor = p_projection.get_lod_multiplier() * float(p_viewport_size.x) / float(viewport_size.x);
	}

	PassMode pass_mode = p_use_dp ? PASS_MODE_SHADOW_DP : PASS_MODE_SHADOW;

	// MultiMesh culling per record in this shadow view (not dual-paraboloid, whose projection is no frustum).
	if (!p_use_dp) {
		_mm_cull_set_view(p_projection, p_transform, true, &scene_data);
		_clusters_set_view(p_projection, p_transform, true, scene_data);
	}
	uint32_t render_list_from = render_list[RENDER_LIST_SECONDARY].elements.size();
	_fill_render_list(RENDER_LIST_SECONDARY, &render_data, pass_mode, true);
	uint32_t render_list_size = render_list[RENDER_LIST_SECONDARY].elements.size() - render_list_from;
	render_list[RENDER_LIST_SECONDARY].sort_by_key_range(render_list_from, render_list_size);
	_fill_instance_data(RENDER_LIST_SECONDARY, render_list_from, render_list_size, false);
	_mm_cull_clear_view();
	if (cluster_compact) {
		cluster_compact->clear_view();
	}

	{
		//regular forward for now
		bool flip_cull = p_use_dp_flip;
		if (p_flip_y) {
			flip_cull = !flip_cull;
		}

		shadow_pass.element_from = render_list_from;
		shadow_pass.element_count = render_list_size;
		shadow_pass.flip_cull = flip_cull;
		shadow_pass.pass_mode = pass_mode;

		shadow_pass.rp_uniform_set = RID(); //will be filled later when instance buffer is complete
		shadow_pass.screen_mesh_lod_threshold = scene_data.screen_mesh_lod_threshold;
		shadow_pass.lod_distance_multiplier = scene_data.lod_distance_multiplier;

		shadow_pass.framebuffer = p_framebuffer;
		shadow_pass.clear_depth = p_begin || p_clear_region;
		shadow_pass.rect = p_rect;
		shadow_pass.uniform_index = uniform_index;
		shadow_pass.near_casters = !p_use_dp && RenderGeometryInstanceBase::shadow_view_has_near_casters(p_instances, p_projection, p_transform);

		scene_state.shadow_passes.push_back(shadow_pass);
	}
}

void RenderForwardMobile::_render_shadow_process() {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	_mm_cull_dispatch(true); // The shadow views' jobs, before their draws (_render_shadow_end()).
	if (cluster_compact) {
		cluster_compact->dispatch();
	}
	if (scene_state.instance_buffer[RENDER_LIST_SECONDARY].get_size(0u) > 0u) {
		rd->buffer_flush(scene_state.instance_buffer[RENDER_LIST_SECONDARY]._get(0u));
	}

	//render shadows one after the other, so this can be done un-barriered and the driver can optimize (as well as allow us to run compute at the same time)

	for (uint32_t i = 0; i < scene_state.shadow_passes.size(); i++) {
		//render passes need to be configured after instance buffer is done, since they need the latest version
		SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
		if (shadow_pass.copy_only) {
			continue; // a cached cascade's scroll: nothing drawn, no scene data of its own
		}
		// (counted back from the last upload; without cached shadows every pass draws, so this is passes - 1 - i)
		shadow_pass.rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), false, scene_state.shadow_uniform_count - 1u - shadow_pass.uniform_index);
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardMobile::_render_shadow_end() {
	RD::get_singleton()->draw_command_begin_label("Shadow Render");

	// Cached shadows (docs/ideas/mobile-shadow-caching.md): the still casters' cache put back first. In the pass: its
	// square opened without loading what was there (a tile-based GPU reads nothing), the cache's depth written over it,
	// and what moves drawn on top in the same render pass. Else copied in, and the square drawn over after.
	// The passes that put a cache back come last: by then every kept layer is drawn, and squares that lie side by side
	// (a sun's cascades) share one render pass, a viewport each, so the GPU neither ends a pass nor waits between them.
	LocalVector<const SceneState::ShadowPass *> &order = scene_state.shadow_pass_order;
	// After those, what goes places over the cascades kept for some frames: the copies to keep first, since they read what
	// those passes drew.
	order.clear();
	const auto stage_of = [](const SceneState::ShadowPass &p_pass) {
		return p_pass.movers ? (p_pass.copy_only ? 2 : (p_pass.restore_in_pass ? 4 : 3)) : (p_pass.restore_in_pass ? 1 : 0);
	};
	for (int stage = 0; stage < 5; stage++) {
		for (const SceneState::ShadowPass &shadow_pass : scene_state.shadow_passes) {
			if (stage_of(shadow_pass) == stage) {
				order.push_back(&shadow_pass);
			}
		}
	}

	RenderingDevice *rd = RD::get_singleton();
	for (uint32_t i = 0; i < order.size();) {
		const SceneState::ShadowPass &first = *order[i];
		if (first.copy_from.is_valid() && !first.restore_in_pass) {
			rd->texture_copy(first.copy_from, first.copy_to, first.copy_from_pos, first.copy_to_pos, first.copy_size, 0, 0, first.copy_from_layer, first.copy_layer);
		}
		if (first.copy_only || (first.copy_from.is_valid() && !first.restore_in_pass && first.element_count == 0)) {
			i++; // a copy alone, or nothing moves: the copy is the whole square
			continue;
		}

		// How many passes share this one's render pass: the longest run into the same framebuffer whose squares fill
		// their common rectangle, so what is around them is neither loaded nor lost. Two suns' cascades are the most that
		// lie so; the end stops the search from growing with the cube of a scene's lamps.
		constexpr uint32_t MAX_JOINED = 8;
		uint32_t count = 1;
		Rect2i region = first.rect;
		if (first.rect.has_area() && (first.restore_in_pass || ((first.clear_depth || first.movers) && first.copy_from.is_null()))) {
			Rect2i whole = first.rect;
			int64_t area = int64_t(first.rect.size.x) * first.rect.size.y;
			for (uint32_t n = i + 1; n < MIN(order.size(), i + MAX_JOINED); n++) {
				const SceneState::ShadowPass &next = *order[n];
				bool apart = next.framebuffer == first.framebuffer && next.restore_in_pass == first.restore_in_pass && next.clear_depth == first.clear_depth && next.movers == first.movers && !next.copy_only && next.copy_from.is_valid() == first.copy_from.is_valid() && next.rect.has_area();
				for (uint32_t k = i; apart && k < n; k++) {
					apart = !order[k]->rect.intersects(next.rect);
				}
				if (!apart) {
					break;
				}
				whole = whole.merge(next.rect);
				area += int64_t(next.rect.size.x) * next.rect.size.y;
				if (area == int64_t(whole.size.x) * whole.size.y) {
					count = n - i + 1;
					region = whole;
				}
			}
		}

		const RD::FramebufferFormatID fb_format = rd->framebuffer_get_format(first.framebuffer);
		const BitField<RD::DrawFlags> flags = first.restore_in_pass ? RD::DRAW_IGNORE_DEPTH : (first.clear_depth ? RD::DRAW_CLEAR_DEPTH : RD::DRAW_DEFAULT_ALL);
		RD::DrawListID draw_list = rd->draw_list_begin(first.framebuffer, flags, Vector<Color>(), 0.0f, 0, region);
		for (uint32_t n = i; n < i + count; n++) {
			const SceneState::ShadowPass &shadow_pass = *order[n];
			if (count > 1) {
				rd->draw_list_set_viewport(draw_list, shadow_pass.rect);
				rd->draw_list_enable_scissor(draw_list, Rect2(Point2(), shadow_pass.rect.size));
			}
			if (shadow_pass.restore_in_pass) {
				copy_effects->copy_depth_into_draw_list(shadow_pass.copy_from, draw_list, fb_format);
			}
			if (shadow_pass.element_count > 0) {
				RenderListParameters render_list_parameters(render_list[RENDER_LIST_SECONDARY].elements.ptr() + shadow_pass.element_from, render_list[RENDER_LIST_SECONDARY].element_info.ptr() + shadow_pass.element_from, shadow_pass.element_count, shadow_pass.flip_cull, shadow_pass.pass_mode, shadow_pass.rp_uniform_set, scene_shader.default_specialization, false, Vector2(), shadow_pass.lod_distance_multiplier, shadow_pass.screen_mesh_lod_threshold, 1, shadow_pass.element_from);
				render_list_parameters.framebuffer_format = fb_format;
				render_list_parameters.base_specialization.shadow_near_cut = shadow_pass.near_casters;
				_render_list(draw_list, fb_format, &render_list_parameters, 0, render_list_parameters.element_count);
			}
		}
		rd->draw_list_end();
		i += count;
	}

	rd->draw_command_end_label();
}

/* */

// The bake pass (scenario_bake_material) draws with its own framebuffer format, which no other pass uses, so its
// ubershader pipelines would compile on the first bake and stall that frame. Given the framebuffer ahead, every
// surface whose material writes BAKE_OUTPUT queues them with its other pipelines (_mesh_compile_pipelines_for_surface),
// as on Forward+ (Godot 4.4 ubershaders; Unreal's PSO precaching).
void RenderForwardMobile::material_bake_prepare(RID p_framebuffer) {
	const RD::FramebufferFormatID format = RD::get_singleton()->framebuffer_get_format(p_framebuffer);
	if (format == material_bake_framebuffer_format) {
		return;
	}
	material_bake_framebuffer_format = format;
	global_pipeline_data_required.use_material_bake = true;
	// Another format (a new target): regenerate every surface's set, already queued pipelines are skipped.
	global_pipeline_data_compiled.flags = ~global_pipeline_data_required.flags;
}

// The bake pass's draws wait for their ubershader pipelines, so a caller asks first and bakes only once they are
// compiled: until then the virtual texture's pixels keep their per-pixel fallback and the frame never stalls on a
// compile. The keys are the ones _render_list_template() builds for PASS_MODE_DEPTH_MATERIAL.
bool RenderForwardMobile::material_bake_is_ready(const PagedArray<RenderGeometryInstance *> &p_instances) {
	if (disable_ubershaders || material_bake_framebuffer_format == RD::INVALID_ID) {
		return true;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	bool ready = true;
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		GeometryInstanceForwardMobile *inst = static_cast<GeometryInstanceForwardMobile *>(p_instances[i]);
		for (GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf != nullptr; surf = surf->next) {
			SceneShaderForwardMobile::ShaderData *shader = surf->shader;
			if (shader == nullptr || surf->surface == nullptr) {
				continue;
			}
			SceneShaderForwardMobile::ShaderData::PipelineKey key;
			key.version = SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL;
			key.framebuffer_format_id = material_bake_framebuffer_format;
			key.primitive_type = surf->primitive;
			key.cull_mode = RD::POLYGON_CULL_DISABLED;
			key.wireframe = false;
			key.render_pass = 0;
			key.ubershader = 1;
			key.shader_specialization = {};
			const uint64_t input_mask = shader->get_vertex_input_mask(key.version, true);
			const bool emulate_point_size = shader->uses_point_size && scene_shader.emulate_point_size;
			key.vertex_format_id = mesh_storage->mesh_surface_get_vertex_format(surf->surface, input_mask, inst->mesh_instance.is_valid(), false, emulate_point_size);
			// Every surface is asked (not only up to the first one compiling) so all of them queue at once.
			if (!shader->pipeline_hash_map.is_pipeline_ready(key, key.hash(), RSE::PIPELINE_SOURCE_DRAW)) {
				ready = false;
			}
		}
	}
	return ready;
}

void RenderForwardMobile::_render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region, float p_exposure_normalization) {
	// A ground page's bake is timed by whoever bakes the pages, all of them together ("Terrain VT Bake"): a first frame
	// bakes over a thousand.
	if (!material_bake_pass) {
		RENDER_TIMESTAMP_SHARED("Render 3D Material");
	}

	RD::get_singleton()->draw_command_begin_label("Render 3D Material");

	_update_render_base_uniform_set();

	RenderSceneDataRD scene_data;
	scene_data.cam_projection = p_cam_projection;
	scene_data.cam_transform = p_cam_transform;
	scene_data.view_projection[0] = p_cam_projection;
	scene_data.dual_paraboloid_side = 0;
	scene_data.material_uv2_mode = false;
	scene_data.opaque_prepass_threshold = 0.0f;
	scene_data.emissive_exposure_normalization = p_exposure_normalization;
	scene_data.time = time;
	scene_data.time_step = time_step;
	scene_data.main_cam_transform = p_cam_transform;

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.instances = &p_instances;

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_framebuffer);
	Size2i viewport_size = p_region.size;
	if (viewport_size == Size2()) {
		viewport_size = screen_size;
	}
	_setup_environment(&render_data, true, screen_size, viewport_size, Color());

	PassMode pass_mode = PASS_MODE_DEPTH_MATERIAL;
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default());

	{
		RenderListParameters render_list_params = _secondary_list_parameters(list_from, true, pass_mode, rp_uniform_set);
		render_list_params.base_specialization.bake_pass = material_bake_pass;
		//regular forward for now
		Vector<Color> clear = {
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0)
		};
		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(p_framebuffer, RD::DRAW_CLEAR_ALL, clear, 0.0f, 0, p_region);
		_render_list(draw_list, RD::get_singleton()->framebuffer_get_format(p_framebuffer), &render_list_params, 0, render_list_params.element_count);
		RD::get_singleton()->draw_list_end();
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardMobile::_render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) {
	RENDER_TIMESTAMP("Setup Rendering UV2");

	RD::get_singleton()->draw_command_begin_label("Render UV2");

	_update_render_base_uniform_set();

	RenderSceneDataRD scene_data;
	scene_data.dual_paraboloid_side = 0;
	scene_data.material_uv2_mode = true;
	scene_data.emissive_exposure_normalization = -1.0;

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.instances = &p_instances;

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_framebuffer);
	Size2i viewport_size = p_region.size;
	if (viewport_size == Size2()) {
		viewport_size = screen_size;
	}
	_setup_environment(&render_data, true, screen_size, viewport_size, Color());

	PassMode pass_mode = PASS_MODE_DEPTH_MATERIAL;
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default());

	RENDER_TIMESTAMP("Render 3D Material");

	{
		RenderListParameters render_list_params = _secondary_list_parameters(list_from, true, pass_mode, rp_uniform_set);
		//regular forward for now
		Vector<Color> clear = {
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0),
			Color(0, 0, 0, 0)
		};

		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(p_framebuffer, RD::DRAW_CLEAR_ALL, clear, 0.0f, 0, p_region);

		const int uv_offset_count = 9;
		static const Vector2 uv_offsets[uv_offset_count] = {
			Vector2(-1, 1),
			Vector2(1, 1),
			Vector2(1, -1),
			Vector2(-1, -1),
			Vector2(-1, 0),
			Vector2(1, 0),
			Vector2(0, -1),
			Vector2(0, 1),
			Vector2(0, 0),

		};

		for (int i = 0; i < uv_offset_count; i++) {
			Vector2 ofs = uv_offsets[i];
			ofs.x /= p_region.size.width;
			ofs.y /= p_region.size.height;
			render_list_params.uv_offset = ofs;
			_render_list(draw_list, RD::get_singleton()->framebuffer_get_format(p_framebuffer), &render_list_params, 0, render_list_params.element_count); //first wireframe, for pseudo conservative
		}
		render_list_params.uv_offset = Vector2();
		_render_list(draw_list, RD::get_singleton()->framebuffer_get_format(p_framebuffer), &render_list_params, 0, render_list_params.element_count); //second regular triangles

		RD::get_singleton()->draw_list_end();
	}

	RD::get_singleton()->draw_command_end_label();
}

// As RenderForwardClustered::_render_sdfgi(): the region is drawn once along each axis with an orthogonal camera into an
// empty framebuffer, and the fragment shader writes albedo, emission and facing into the cascade's voxel images.
void RenderForwardMobile::_render_sdfgi(Ref<RenderSceneBuffersRD> p_render_buffers, const Vector3i &p_from, const Vector3i &p_size, const AABB &p_bounds, const PagedArray<RenderGeometryInstance *> &p_instances, const RID &p_albedo_texture, const RID &p_emission_texture, const RID &p_emission_aniso_texture, const RID &p_geom_facing_texture, float p_exposure_normalization) {
	ERR_FAIL_COND_MSG(!sdfgi_supported, "SDFGI is not enabled for the Mobile renderer (rendering/global_illumination/sdfgi/mobile/enabled).");
	RENDER_TIMESTAMP("Render SDFGI");

	RD::get_singleton()->draw_command_begin_label("Render SDFGI Voxel");

	_update_render_base_uniform_set();

	RenderSceneDataRD scene_data;
	scene_data.time = time;
	scene_data.time_step = time_step;

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.instances = &p_instances;

	PassMode pass_mode = PASS_MODE_SDF;
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	if (sdfgi_region_ubo.is_null()) {
		sdfgi_region_ubo = RD::get_singleton()->uniform_buffer_create(sizeof(SDFGIRegionUBO));
	}

	const RID targets[4] = { p_albedo_texture, p_emission_texture, p_emission_aniso_texture, p_geom_facing_texture };
	const Vector3 half_size = p_bounds.size * 0.5;
	const Vector3 center = p_bounds.position + half_size;

	for (int i = 0; i < 3; i++) {
		Vector3 axis;
		axis[i] = 1.0;
		Vector3 up, right;
		const int right_axis = (i + 1) % 3;
		const int up_axis = (i + 2) % 3;
		up[up_axis] = 1.0;
		right[right_axis] = 1.0;

		const Size2i fb_size(p_size[right_axis], p_size[up_axis]);

		scene_data.cam_transform.origin = center + axis * half_size;
		scene_data.cam_transform.basis.set_column(0, right);
		scene_data.cam_transform.basis.set_column(1, up);
		scene_data.cam_transform.basis.set_column(2, axis);
		scene_data.cam_projection.set_orthogonal(-half_size[right_axis], half_size[right_axis], -half_size[up_axis], half_size[up_axis], 0, half_size[i] * 2.0);
		scene_data.emissive_exposure_normalization = p_exposure_normalization;

		Transform3D to_bounds;
		to_bounds.origin = p_bounds.position;
		to_bounds.basis.scale(p_bounds.size);

		SDFGIRegionUBO region = {};
		RendererRD::MaterialStorage::store_transform(to_bounds.affine_inverse() * scene_data.cam_transform, region.to_bounds);
		for (int j = 0; j < 3; j++) {
			region.offset[j] = p_from[j];
			region.size[j] = p_size[j];
		}
		// Recorded in order with the draws: each axis reads its own values.
		RD::get_singleton()->buffer_update(sdfgi_region_ubo, 0, sizeof(SDFGIRegionUBO), &region);

		_setup_environment(&render_data, true, fb_size, fb_size, Color());
		RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), false, 0u, targets);

		HashMap<Size2i, RID>::Iterator E = sdfgi_framebuffer_size_cache.find(fb_size);
		if (!E) {
			RID fb = RD::get_singleton()->framebuffer_create_empty(fb_size);
			E = sdfgi_framebuffer_size_cache.insert(fb_size, fb);
		}

		RenderListParameters render_list_params = _secondary_list_parameters(list_from, true, pass_mode, rp_uniform_set);
		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(E->value, RD::DRAW_DEFAULT_ALL);
		_render_list(draw_list, RD::get_singleton()->framebuffer_get_format(E->value), &render_list_params, 0, render_list_params.element_count);
		RD::get_singleton()->draw_list_end();
	}

	RD::get_singleton()->draw_command_end_label();
}

// As RenderForwardClustered::sdfgi_update(), with Mobile's cascade size (rendering/global_illumination/sdfgi/mobile/cascade_size).
void RenderForwardMobile::sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) {
	if (!sdfgi_supported) {
		return;
	}
	Ref<RenderSceneBuffersRD> rb = p_render_buffers;
	ERR_FAIL_COND(rb.is_null());
	Ref<RendererRD::GI::SDFGI> sdfgi;
	if (rb->has_custom_data(RB_SCOPE_SDFGI)) {
		sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
	}

	const bool needs_sdfgi = p_environment.is_valid() && environment_get_sdfgi_enabled(p_environment);
	const bool needs_reset = sdfgi.is_valid() ? sdfgi->version != gi.sdfgi_current_version : false;

	if (!needs_sdfgi || needs_reset) {
		if (sdfgi.is_valid()) {
			sdfgi.unref();
			rb->set_custom_data(RB_SCOPE_SDFGI, sdfgi);
		}
		if (!needs_sdfgi) {
			return;
		}
	}

	// The voxelisation variant is only compiled once a scene asks for SDFGI.
	if (scene_shader.default_shader_sdfgi_rd.is_null()) {
		scene_shader.enable_sdf_shader_group();
		ERR_FAIL_NULL(scene_shader.default_material_shader_ptr);
		scene_shader.default_shader_sdfgi_rd = scene_shader.default_material_shader_ptr->get_shader_variant(SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_WITH_SDF, false);
		ERR_FAIL_COND(scene_shader.default_shader_sdfgi_rd.is_null());
	}

	static const uint32_t history_frames_to_converge[RSE::ENV_SDFGI_CONVERGE_MAX] = { 5, 10, 15, 20, 25, 30 };
	const uint32_t requested_history_size = history_frames_to_converge[gi.sdfgi_frames_to_converge];
	const uint32_t cascade_size = GLOBAL_GET_CACHED(int, "rendering/global_illumination/sdfgi/mobile/cascade_size") == 128 ? 128 : 64;

	if (sdfgi.is_valid() && (sdfgi->num_cascades != environment_get_sdfgi_cascades(p_environment) || sdfgi->min_cell_size != environment_get_sdfgi_min_cell_size(p_environment) || requested_history_size != sdfgi->history_size || sdfgi->uses_occlusion != environment_get_sdfgi_use_occlusion(p_environment) || sdfgi->y_scale_mode != environment_get_sdfgi_y_scale(p_environment) || sdfgi->cascade_size != cascade_size)) {
		// Configuration changed: rebuild.
		sdfgi.unref();
		rb->set_custom_data(RB_SCOPE_SDFGI, sdfgi);
	}

	if (sdfgi.is_null()) {
		sdfgi = gi.create_sdfgi(p_environment, p_world_position, requested_history_size, cascade_size);
		rb->set_custom_data(RB_SCOPE_SDFGI, sdfgi);
	} else {
		sdfgi->update(p_environment, p_world_position);
	}
}

bool RenderForwardMobile::_render_particle_collider_heightfield(RID p_fb, const Transform3D &p_cam_transform, const Projection &p_cam_projection, const PagedArray<RenderGeometryInstance *> &p_instances, bool p_clear) {
	RENDER_TIMESTAMP("Setup GPUParticlesCollisionHeightField3D");

	RD::get_singleton()->draw_command_begin_label("Render Collider Heightfield");

	_update_render_base_uniform_set();

	RenderSceneDataRD scene_data;
	scene_data.flip_y = true;
	scene_data.cam_projection = p_cam_projection;
	scene_data.cam_transform = p_cam_transform;
	scene_data.view_projection[0] = p_cam_projection;
	scene_data.z_near = 0.0;
	scene_data.z_far = p_cam_projection.get_z_far();
	scene_data.dual_paraboloid_side = 0;
	scene_data.opaque_prepass_threshold = 0.0;
	scene_data.time = time;
	scene_data.time_step = time_step;
	scene_data.main_cam_transform = p_cam_transform;

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.instances = &p_instances;
	RenderingServerTypes::RenderInfo info;
	render_data.render_info = &info;

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_fb);
	_setup_environment(&render_data, true, screen_size, screen_size, Color(), false, false);

	PassMode pass_mode = PASS_MODE_SHADOW;

	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default());

	RENDER_TIMESTAMP("Render Collider Heightfield");

	{
		//regular forward for now
		RenderListParameters render_list_params = _secondary_list_parameters(list_from, false, pass_mode, rp_uniform_set);
		_render_list_with_draw_list(&render_list_params, p_fb, p_clear ? RD::DRAW_CLEAR_ALL : RD::DRAW_DEFAULT_ALL);
	}
	perf_feature_add(PERF_HEIGHT_FIELD_DRAWS, 1);
	perf_feature_add(PERF_HEIGHT_FIELD_WHOLE, p_clear);
	perf_feature_add(PERF_HEIGHT_FIELD_KTRIS, info.info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] / 1000);
	RD::get_singleton()->draw_command_end_label();
	return true;
}

void RenderForwardMobile::base_uniforms_changed() {
	if (!render_base_uniform_set.is_null() && RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set)) {
		RD::get_singleton()->free_rid(render_base_uniform_set);
	}
	render_base_uniform_set = RID();
}

void RenderForwardMobile::_update_render_base_uniform_set() {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	const RID volume_shadow_texture = light_storage->directional_volume_shadow_get_texture();
	const RID smoke_shadow_a = light_storage->directional_smoke_shadow_get_texture(0);
	const RID smoke_shadow_b = light_storage->directional_smoke_shadow_get_texture(1);
	const RID lamp_smoke_shadows = light_storage->lamp_smoke_shadows_get_texture();
	const RID sky_texture = _update_cloud_sky();
	if (render_base_uniform_set.is_null() || !RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set) || (lightmap_texture_array_version != light_storage->lightmap_array_get_version()) || volume_shadow_texture != volume_shadow_texture_bound || smoke_shadow_a != smoke_shadow_bound[0] || smoke_shadow_b != smoke_shadow_bound[1] || lamp_smoke_shadows != lamp_smoke_shadows_bound || sky_texture != cloud_sky_texture_bound) {
		volume_shadow_texture_bound = volume_shadow_texture;
		smoke_shadow_bound[0] = smoke_shadow_a;
		smoke_shadow_bound[1] = smoke_shadow_b;
		lamp_smoke_shadows_bound = lamp_smoke_shadows;
		cloud_sky_texture_bound = sky_texture;
		if (render_base_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set)) {
			RD::get_singleton()->free_rid(render_base_uniform_set);
		}

		lightmap_texture_array_version = light_storage->lightmap_array_get_version();

		thread_local LocalVector<RD::Uniform> uniforms;
		uniforms.clear();

		{
			RD::Uniform u;
			u.binding = 2;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
			u.append_id(scene_shader.shadow_sampler);
			u.immutable_sampler = true;
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 3;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(RendererRD::LightStorage::get_singleton()->get_omni_light_buffer());
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 4;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(RendererRD::LightStorage::get_singleton()->get_spot_light_buffer());
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 5;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(RendererRD::LightStorage::get_singleton()->get_area_light_buffer());
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 6;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(RendererRD::LightStorage::get_singleton()->get_reflection_probe_buffer());
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 7;
			u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
			u.append_id(RendererRD::LightStorage::get_singleton()->get_directional_light_buffer());
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 8;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(scene_state.lightmap_buffer);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 9;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(scene_state.lightmap_capture_buffer);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 10;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			RID decal_atlas = RendererRD::TextureStorage::get_singleton()->decal_atlas_get_texture();
			u.append_id(decal_atlas);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 11;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			RID decal_atlas = RendererRD::TextureStorage::get_singleton()->decal_atlas_get_texture_srgb();
			u.append_id(decal_atlas);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 12;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.append_id(RendererRD::TextureStorage::get_singleton()->get_decal_buffer());
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = 13;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->global_shader_uniforms_get_storage_buffer());
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 14;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CanvasItemTextureFilter::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CanvasItemTextureRepeat::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
			uniforms.push_back(u);
		}

		{ // Lookup-table for Area Lights - Linearly transformed cosines (LTC)
			if (ltc.lut1_texture.is_null() || ltc.lut2_texture.is_null()) {
				Ref<Image> lut1_image;
				int dimensions = LTC_LUT_DIMENSIONS;
				int lut1_bytes = 4 * dimensions * dimensions;
				size_t lut1_size = lut1_bytes * 4; // float

				Vector<uint8_t> lut1_data;
				lut1_data.resize(lut1_size);

				memcpy(lut1_data.ptrw(), LTC_LUT1, lut1_size);
				lut1_image = Image::create_from_data(dimensions, dimensions, false, Image::FORMAT_RGBAF, lut1_data);

				ltc.lut1_texture = RS::get_singleton()->texture_2d_create(lut1_image);

				int lut2_bytes = 4 * dimensions * dimensions;
				size_t lut2_size = lut2_bytes * 4;

				Ref<Image> lut2_image;
				Vector<uint8_t> lut2_data;
				lut2_data.resize(lut2_size);

				memcpy(lut2_data.ptrw(), LTC_LUT2, lut2_size);
				lut2_image = Image::create_from_data(dimensions, dimensions, false, Image::FORMAT_RGBAF, lut2_data);

				ltc.lut2_texture = RS::get_singleton()->texture_2d_create(lut2_image);
			}
		}

		{
			RD::Uniform u;
			u.binding = 15;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
			u.append_id(RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(ltc.lut1_texture));
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 16;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
			u.append_id(RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(ltc.lut2_texture));
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 17;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			RID decal_atlas = RendererRD::TextureStorage::get_singleton()->area_light_atlas_get_texture();
			u.append_id(decal_atlas);
			uniforms.push_back(u);
		}
		{
			// The SDFGI uniform block, as Forward+ binds it in its base set (gi.sdfgi_ubo exists once GI is initialised).
			RID sdfgi_data = gi.sdfgi_ubo;
			if (sdfgi_data.is_null()) {
				if (sdfgi_empty_ubo.is_null()) {
					sdfgi_empty_ubo = RD::get_singleton()->uniform_buffer_create(sizeof(RendererRD::GI::SDFGIData));
				}
				sdfgi_data = sdfgi_empty_ubo;
			}
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 18, sdfgi_data));
		}
		// The gas's volume shadow and the particle smoke's transmittance map (smoke_shadow_inc.glsl), as Forward+.
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 19, volume_shadow_texture));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 20, smoke_shadow_a));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 21, smoke_shadow_b));
		if (smoke_shadow_max_lamps > 0) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 24, lamp_smoke_shadows));
		}
		// The clouds' sky map and its rect (cloud_sky_inc.glsl), as Forward+.
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 22, cloud_sky_texture_bound));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 23, cloud_sky_buffer));

		render_base_uniform_set = UniformSetCacheRD::get_singleton()->get_cache_vec(scene_shader.default_shader_rd, SCENE_UNIFORM_SET, uniforms);
	}
}

RID RenderForwardMobile::_render_buffers_get_normal_texture(Ref<RenderSceneBuffersRD> p_render_buffers) {
	return RID();
}

RID RenderForwardMobile::_render_buffers_get_velocity_texture(Ref<RenderSceneBuffersRD> p_render_buffers) {
	return RID();
}

void RenderForwardMobile::SceneState::grow_instance_buffer(RenderListType p_render_list, uint32_t p_req_element_count, bool p_append) {
	// BERLENGA_INSTANCE_APPEND_REMAP=1 (tests): every append maps a new buffer, as in Forward+.
	static const bool append_remap = OS::get_singleton()->get_environment("BERLENGA_INSTANCE_APPEND_REMAP") == "1";
	if (p_req_element_count > 0) {
		if (instance_buffer[p_render_list].get_size(0u) < p_req_element_count * sizeof(SceneState::InstanceData) || (append_remap && p_append)) {
			instance_buffer[p_render_list].uninit();
			uint32_t new_size = Math::nearest_power_of_2_templated(MAX(uint64_t(INSTANCE_DATA_BUFFER_MIN_SIZE), p_req_element_count));
			instance_buffer[p_render_list].set_storage_size(0u, new_size * sizeof(SceneState::InstanceData));
			curr_gpu_ptr[p_render_list] = nullptr;
		}

		const bool must_remap = instance_buffer[p_render_list].prepare_for_map(p_append);
		if (must_remap) {
			curr_gpu_ptr[p_render_list] = nullptr;
		}
	}
}

void RenderForwardMobile::_fill_instance_data(RenderListType p_render_list, uint32_t p_offset, int32_t p_max_elements, bool p_update_buffer) {
	RenderList *rl = &render_list[p_render_list];
	uint32_t element_total = p_max_elements >= 0 ? uint32_t(p_max_elements) : rl->elements.size();

	rl->element_info.resize(p_offset + element_total);

	uint64_t frame = RSG::rasterizer->get_frame_number();

	DEV_ASSERT(p_offset == 0u || p_render_list == RENDER_LIST_SECONDARY); // Only this list is filled in parts.
	scene_state.grow_instance_buffer(p_render_list, p_offset + element_total, p_offset != 0u);
	SceneState::InstanceData *mirror = nullptr;
	if (p_render_list == RENDER_LIST_SECONDARY) {
		scene_state.secondary_mirror.resize(p_offset + element_total);
		mirror = scene_state.secondary_mirror.ptr();
	}
	if (!scene_state.curr_gpu_ptr[p_render_list] && p_offset + element_total > 0u) {
		// A new buffer was mapped (a larger one, or the next in the ring): the elements before this fill come back as they
		// were filled, for the view they were filled for. Their instances may be gone since. An append of none maps too: the
		// draws before it read this buffer.
		scene_state.curr_gpu_ptr[p_render_list] = reinterpret_cast<SceneState::InstanceData *>(scene_state.instance_buffer[p_render_list].map_raw_for_upload(0u));
		if (mirror && p_offset > 0u) {
			memcpy(scene_state.curr_gpu_ptr[p_render_list], mirror, p_offset * sizeof(SceneState::InstanceData));
		}
	}
	for (uint32_t i = 0; i < element_total; i++) {
		GeometryInstanceSurfaceDataCache *surface = rl->elements[i + p_offset];
		GeometryInstanceForwardMobile *inst = surface->owner;

		SceneState::InstanceData instance_data;

		if (inst->prev_transform_dirty && frame > inst->prev_transform_change_frame && inst->prev_transform_change_frame) {
			inst->prev_transform = inst->transform;
			inst->prev_transform_dirty = false;
		}

		if (inst->store_transform_cache) {
			RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->transform, instance_data.transform);
			RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->prev_transform, instance_data.prev_transform);

#ifdef REAL_T_IS_DOUBLE
			// Split the origin into two components, the float approximation and the missing precision.
			// In the shader we will combine these back together to restore the lost precision.
			RendererRD::MaterialStorage::split_double(inst->transform.origin.x, &instance_data.transform[3], &instance_data.model_precision[0]);
			RendererRD::MaterialStorage::split_double(inst->transform.origin.y, &instance_data.transform[7], &instance_data.model_precision[1]);
			RendererRD::MaterialStorage::split_double(inst->transform.origin.z, &instance_data.transform[11], &instance_data.model_precision[2]);
			RendererRD::MaterialStorage::split_double(inst->prev_transform.origin.x, &instance_data.prev_transform[3], &instance_data.prev_model_precision[0]);
			RendererRD::MaterialStorage::split_double(inst->prev_transform.origin.y, &instance_data.prev_transform[7], &instance_data.prev_model_precision[1]);
			RendererRD::MaterialStorage::split_double(inst->prev_transform.origin.z, &instance_data.prev_transform[11], &instance_data.prev_model_precision[2]);
#endif
		} else {
			RendererRD::MaterialStorage::store_transform_transposed_3x4(Transform3D(), instance_data.transform);
			RendererRD::MaterialStorage::store_transform_transposed_3x4(Transform3D(), instance_data.prev_transform);
#ifdef REAL_T_IS_DOUBLE
			memset(instance_data.model_precision, 0, sizeof(instance_data.model_precision));
			memset(instance_data.prev_model_precision, 0, sizeof(instance_data.prev_model_precision));
#endif
		}

		instance_data.flags = inst->flags_cache;
		instance_data.gi_offset = inst->gi_offset_cache;
		instance_data.layer_mask = inst->layer_mask;
		instance_data.instance_uniforms_ofs = uint32_t(inst->shader_uniforms_offset);
		instance_data.set_lightmap_uv_scale(inst->lightmap_uv_scale);

		AABB surface_aabb = AABB(Vector3(0.0, 0.0, 0.0), Vector3(1.0, 1.0, 1.0));
		uint64_t format = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_format(surface->surface);
		Vector4 uv_scale = Vector4(0.0, 0.0, 0.0, 0.0);

		if (format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
			surface_aabb = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_aabb(surface->surface);
			uv_scale = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_uv_scale(surface->surface);
		}

		fill_push_constant_instance_indices(&instance_data, inst);

		uint32_t material_feedback_index = UINT32_MAX;
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
		if (surface->material->material_feedback_rid.is_valid() && TextureStreaming::get_singleton()) {
			material_feedback_index = TextureStreaming::get_singleton()->feedback_buffer_material_index(surface->material->material_feedback_rid);
		}
#endif

		instance_data.set_compressed_aabb(surface_aabb);
		instance_data.material_feedback_index = material_feedback_index;
		instance_data.set_uv_scale(uv_scale);

		RenderElementInfo &element_info = rl->element_info[p_offset + i];

		// Sets lod_index and uses_lightmap at once (and no cull command).
		element_info.value = uint32_t(surface->sort.sort_key1 & 0x1FF);
		element_info.cluster_job = _cluster_element(surface, element_info.lod_index);
		element_info.moves = 0;
		element_info.joined_levels = 0;

		// A large MultiMesh culled per record in this view (docs/ideas/mobile-multimesh-culling.md): its draws are
		// indirect, a command per LOD band, the vertex stage reading each record through the job's list.
		uint32_t list_word = 0;
		if (mm_cull.view_valid) {
			uint32_t list_offset = 0;
			uint32_t bands = 0;
			uint32_t band_levels = 0;
			bool joined_levels = false;
			const uint32_t command = _mm_cull_element(surface, element_info.lod_index, list_offset, bands, band_levels, joined_levels);
			if (command != 0) {
				element_info.cull_command = command;
				element_info.cull_bands = bands;
				element_info.joined_levels = joined_levels;
				list_word = list_offset + 1;
			}
		}
		memcpy(&instance_data.compressed_aabb_position[3], &list_word, sizeof(uint32_t));

		scene_state.curr_gpu_ptr[p_render_list][i + p_offset] = instance_data;
		if (mirror) {
			mirror[i + p_offset] = instance_data;
		}
	}

	if (p_update_buffer && element_total > 0u) {
		RenderingDevice::get_singleton()->buffer_flush(scene_state.instance_buffer[p_render_list]._get(0u));
	}
}

_FORCE_INLINE_ static uint32_t _indices_to_primitives(RSE::PrimitiveType p_primitive, uint32_t p_indices) {
	static const uint32_t divisor[RSE::PRIMITIVE_MAX] = { 1, 2, 1, 3, 1 };
	static const uint32_t subtractor[RSE::PRIMITIVE_MAX] = { 0, 0, 1, 0, 2 };
	return (p_indices - subtractor[p_primitive]) / divisor[p_primitive];
}

// The scale mesh_surface_get_lod_start() takes a level's drop distance by, as Forward+'s: 0 when the setting is off. The
// shader's own shrinking knows no LOD bias, so a bias under 1 must not bring the distance nearer.
float RenderForwardMobile::_lod_drop_scale(const GeometryInstanceForwardMobile *p_instance) {
	return GLOBAL_GET_CACHED(bool, "rendering/mesh_lod/lod_change/shader_dropped_triangles") ? p_instance->lod_model_scale * MAX(p_instance->lod_bias, 1.0f) : 0.0f;
}

// Where an instance can be on the screen, 0 to 1, over all views. All of it for one that comes nearer than the near plane, or
// whose shader moves its vertices, as its box need not hold those.
static Rect2 _get_screen_bounds(const RenderSceneDataRD *p_scene_data, const AABB &p_aabb, const SceneShaderForwardMobile::ShaderData *p_shader) {
	const Rect2 whole = Rect2(0, 0, 1, 1);
	if (p_shader->uses_vertex || p_shader->uses_position || p_shader->writes_modelview_or_projection || p_shader->uses_particle_trails || p_shader->uses_billboard_transform || p_shader->uses_point_size) {
		return whole;
	}
	const Transform3D to_view = p_scene_data->cam_transform.affine_inverse();
	Rect2 bounds;
	for (uint32_t v = 0; v < p_scene_data->view_count; v++) {
		const Projection to_clip = p_scene_data->view_projection[v] * Projection(to_view);
		for (int i = 0; i < 8; i++) {
			const Vector3 corner = p_aabb.get_endpoint(i);
			const Vector4 clip = to_clip.xform(Vector4(corner.x, corner.y, corner.z, 1.0));
			if (clip.w <= 0.0 || clip.z < -clip.w) {
				return whole;
			}
			const Point2 at = Point2(clip.x / clip.w * 0.5 + 0.5, 0.5 - clip.y / clip.w * 0.5).clamp(Point2(-1, -1), Point2(2, 2));
			if (v == 0 && i == 0) {
				bounds.position = at;
			} else {
				bounds.expand_to(at);
			}
		}
	}
	return bounds;
}

void RenderForwardMobile::_fill_render_list(RenderListType p_render_list, const RenderDataRD *p_render_data, PassMode p_pass_mode, bool p_append) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	if (p_render_list == RENDER_LIST_OPAQUE) {
		scene_state.used_screen_texture = false;
		scene_state.used_depth_texture = false;
		scene_state.used_sss = false;
		scene_state.used_stencil = false;
		scene_state.used_thin_casters = false;
		scene_state.sss_bounds = Rect2();
		scene_state.half_size_count = 0;
		scene_state.half_size_bounds = Rect2();
		scene_state.used_lightmap = false;
	}
	uint32_t lightmap_captures_used = 0;
	const bool half_size_possible = p_render_list == RENDER_LIST_OPAQUE && p_pass_mode == PASS_MODE_COLOR && _half_size_possible(p_render_data);
	uint32_t half_size_asked = 0;

	// Only the camera's own opaque list sets the cut-out's reach; several views keep every cut-out's discard.
	const bool cutout_fill = p_render_list == RENDER_LIST_OPAQUE && !p_append;
	CameraCutoutReach cutout;
	if (cutout_fill && p_render_data->scene_data->view_count == 1) {
		cutout.setup(p_render_data->scene_data);
	}
	const bool region_gates = GLOBAL_GET_CACHED(bool, "rendering/shading/region_gates");

	Plane near_plane(-p_render_data->scene_data->cam_transform.basis.get_column(Vector3::AXIS_Z), p_render_data->scene_data->cam_transform.origin);
	near_plane.d += p_render_data->scene_data->cam_projection.get_z_near();
	float z_max = p_render_data->scene_data->cam_projection.get_z_far() - p_render_data->scene_data->cam_projection.get_z_near();

	RenderList *rl = &render_list[p_render_list];

	// Parse any updates on our geometry, updates surface caches and such
	_update_dirty_geometry_instances();

	if (!p_append) {
		rl->clear();
		if (p_render_list == RENDER_LIST_OPAQUE) {
			render_list[RENDER_LIST_ALPHA].clear(); //opaque fills alpha too
		}
	}

	const uint64_t feedback_frame = RD::get_singleton()->get_frames_drawn();

	//fill list

	for (int i = 0; i < (int)p_render_data->instances->size(); i++) {
		GeometryInstanceForwardMobile *inst = static_cast<GeometryInstanceForwardMobile *>((*p_render_data->instances)[i]);

		// (two views see past different sides of the cut: any open cut counts there)
		if (cutout_fill) {
			inst->in_camera_cutout = (cutout.on && p_render_data->scene_data->view_count > 1) || cutout.reaches(inst->transformed_aabb);
		}

		Vector3 center = inst->transform.origin;
		if (p_render_data->scene_data->cam_orthogonal) {
			if (inst->use_aabb_center) {
				center = inst->transformed_aabb.get_support(-near_plane.normal);
			}
			inst->depth = near_plane.distance_to(center) - inst->sorting_offset;
		} else {
			if (inst->use_aabb_center) {
				center = inst->transformed_aabb.position + (inst->transformed_aabb.size * 0.5);
			}
			inst->depth = p_render_data->scene_data->cam_transform.origin.distance_to(center) - inst->sorting_offset;
		}
		uint32_t depth_layer = CLAMP(int(inst->depth * 16 / z_max), 0, 15);

		uint32_t flags = inst->base_flags; //fill flags if appropriate

		if (inst->non_uniform_scale) {
			flags |= INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE;
		}

		bool uses_lightmap = false;
		// bool uses_gi = false;

		if (p_render_list == RENDER_LIST_OPAQUE) {
			if (inst->lightmap_instance.is_valid()) {
				int32_t lightmap_cull_index = -1;
				for (uint32_t j = 0; j < scene_state.lightmaps_used; j++) {
					if (scene_state.lightmap_ids[j] == inst->lightmap_instance) {
						lightmap_cull_index = j;
						break;
					}
				}
				if (lightmap_cull_index >= 0) {
					inst->gi_offset_cache = inst->lightmap_slice_index << 16;
					inst->gi_offset_cache |= lightmap_cull_index;
					flags |= INSTANCE_DATA_FLAG_USE_LIGHTMAP;
					if (scene_state.lightmap_has_sh[lightmap_cull_index]) {
						flags |= INSTANCE_DATA_FLAG_USE_SH_LIGHTMAP;
					}
					uses_lightmap = true;
				} else {
					inst->gi_offset_cache = 0xFFFFFFFF;
				}

			} else if (inst->lightmap_sh) {
				if (lightmap_captures_used < scene_state.max_lightmap_captures) {
					const Color *src_capture = inst->lightmap_sh->sh;
					LightmapCaptureData &lcd = scene_state.lightmap_captures[lightmap_captures_used];
					for (int j = 0; j < 9; j++) {
						lcd.sh[j * 4 + 0] = src_capture[j].r;
						lcd.sh[j * 4 + 1] = src_capture[j].g;
						lcd.sh[j * 4 + 2] = src_capture[j].b;
						lcd.sh[j * 4 + 3] = src_capture[j].a;
					}
					flags |= INSTANCE_DATA_FLAG_USE_LIGHTMAP_CAPTURE;
					inst->gi_offset_cache = lightmap_captures_used;
					lightmap_captures_used++;
					uses_lightmap = true;
				}
			}
		}
		inst->flags_cache = flags;

		GeometryInstanceSurfaceDataCache *surf = inst->surface_caches;

		float lod_distance = 0.0;

		if (p_render_data->scene_data->cam_orthogonal) {
			lod_distance = 1.0;
		} else {
			Vector3 aabb_min = inst->transformed_aabb.position;
			Vector3 aabb_max = inst->transformed_aabb.position + inst->transformed_aabb.size;
			Vector3 camera_position = p_render_data->scene_data->main_cam_transform.origin;
			Vector3 surface_distance = Vector3(0.0, 0.0, 0.0).max(aabb_min - camera_position).max(camera_position - aabb_max);

			lod_distance = surface_distance.length();
		}

		while (surf) {
			surf->sort.uses_lightmap = 0;

			if (p_render_list == RENDER_LIST_OPAQUE) {
				if (feedback_frame != surf->feedback_frame && p_render_data->reflection_probe.is_null()) {
					// At once when it comes into view, then in its turn.
					surf->feedback_turn = feedback_frame != surf->feedback_frame + 1 || PageFeedbackRD::is_turn((uint64_t(uintptr_t(inst)) << 8) + surf->surface_index, feedback_frame);
					surf->feedback_frame = feedback_frame;
				}
				if (surf->color_material && !surf->color_ready) {
					// Its ubershaders, which any draw can use: the specialised ones follow in the background.
					surf->color_ready = !surf->color_material->shader_data->pipeline_hash_map.has_compilations_pending([](const SceneShaderForwardMobile::ShaderData::PipelineKey &p_key) { return p_key.ubershader != 0; });
				}
				surf->color_region_off = region_gates && surf->get_color_shader() ? surf->get_color_shader()->region_off(inst->transformed_aabb) : 0;
			}

			// LOD. A shadow pass draws surface_shadow (_render_list_template()), so its level is picked on that surface.

			static const bool shadow_levels = GLOBAL_GET("rendering/mesh_lod/lod_change/shadow_only_meshes");
			const bool shadow_lods = p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP;
			void *lod_surface = shadow_lods ? surf->surface_shadow : surf->surface;
			if (p_render_data->scene_data->screen_mesh_lod_threshold > 0.0 && mesh_storage->mesh_surface_has_lod(lod_surface)) {
				uint32_t indices = 0;
				float lod_threshold = p_render_data->scene_data->screen_mesh_lod_threshold;
				if (!(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) && mesh_storage->mesh_surface_cluster_dag_streams(lod_surface) && _clusters_enabled()) {
					lod_threshold *= float(GLOBAL_GET_CACHED(float, "rendering/gpu_driven/cluster_lod_threshold_scale")); // _clusters_set_view()'s.
				}
				surf->sort.lod_index = mesh_storage->mesh_surface_get_lod(lod_surface, inst->lod_instance_scale(), MAX(lod_distance * p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->shadow_lod_floor), lod_threshold, indices, shadow_levels && shadow_lods, p_render_data->scene_data->cam_orthogonal ? 0.0f : _lod_drop_scale(inst) * inst->lod_record_scale, p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->shadow_lod_floor);
				if (p_render_data->render_info) {
					indices = _indices_to_primitives(surf->primitive, indices);
					if (p_render_list == RENDER_LIST_OPAQUE) { //opaque
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += indices;
					} else if (p_render_list == RENDER_LIST_SECONDARY) { //shadow
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += indices;
					}
				}
			} else {
				surf->sort.lod_index = 0;
				if (p_render_data->render_info) {
					uint32_t to_draw = mesh_storage->mesh_surface_get_vertices_drawn_count(lod_surface);
					to_draw = _indices_to_primitives(surf->primitive, to_draw);
					to_draw *= inst->instance_count;
					if (p_render_list == RENDER_LIST_OPAQUE) { //opaque
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += to_draw;
					} else if (p_render_list == RENDER_LIST_SECONDARY) { //shadow
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += to_draw;
					}
				}
			}

			if (surf->sort.lod_index > 0 && mesh_storage->mesh_surface_lod_draws_nothing(lod_surface, surf->sort.lod_index)) {
				mm_cull.empty_draws++;
				surf = surf->next;
				continue;
			}

			// ADD Element
			if (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_COLOR_TRANSPARENT || p_pass_mode == PASS_MODE_MOTION_VECTORS) {
#ifdef DEBUG_ENABLED
				bool force_alpha = unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW);
#else
				bool force_alpha = false;
#endif
				if (!force_alpha && (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE)) {
					rl->add_element(surf);
				}
				if (force_alpha || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
					render_list[RENDER_LIST_ALPHA].add_element(surf);
					if (surf->shader->half_resolution) {
						half_size_asked++;
						if (half_size_possible) {
							const Rect2 bounds = _get_screen_bounds(p_render_data->scene_data, inst->transformed_aabb, surf->shader);
							scene_state.half_size_bounds = scene_state.half_size_count > 0 ? scene_state.half_size_bounds.merge(bounds) : bounds;
							scene_state.half_size_count++;
							scene_state.used_depth_texture = true; // They are tested against it, and laid over the picture by it.
						}
					}
				}

				if (uses_lightmap) {
					surf->sort.uses_lightmap = 1; // This needs to become our lightmap index but we'll do that in a separate PR.
					scene_state.used_lightmap = true;
				}

				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE) {
					scene_state.used_screen_texture = true;
				}
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DEPTH_TEXTURE) {
					scene_state.used_depth_texture = true;
				}
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL) {
					scene_state.used_stencil = true;
				}
				if (surf->shader->thin_shadow_caster && !force_alpha && (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH)) {
					scene_state.used_thin_casters = true;
				}
				if ((surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL) && !force_alpha && (surf->flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE))) {
					scene_state.used_opaque_stencil = true;
				}
				if (surf->has_split_lighting() && !force_alpha) {
					const Rect2 bounds = _get_screen_bounds(p_render_data->scene_data, inst->transformed_aabb, surf->shader);
					scene_state.sss_bounds = scene_state.used_sss ? scene_state.sss_bounds.merge(bounds) : bounds;
					scene_state.used_sss = true;
				}

			} else if (p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP) {
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW) {
					rl->add_element(surf);
				}
			} else if (p_pass_mode == PASS_MODE_DEPTH_MATERIAL) {
				if (surf->flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE | GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
					rl->add_element(surf);
				}
			} else {
				if (surf->flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE)) {
					rl->add_element(surf);
				}
			}

			surf->sort.depth_layer = depth_layer;

			surf = surf->next;
		}
	}

	if (p_render_list == RENDER_LIST_OPAQUE && p_render_data->render_buffers.is_valid() && p_render_data->reflection_probe.is_null()) {
		perf_feature_add_render(PERF_HALF_RESOLUTION_ASKED, half_size_asked, RSG::rasterizer->get_frame_number());
		perf_feature_add_render(PERF_HALF_RESOLUTION_DRAWN, scene_state.half_size_count, RSG::rasterizer->get_frame_number());
	}

	if (p_render_list == RENDER_LIST_OPAQUE && lightmap_captures_used) {
		RD::get_singleton()->buffer_update(scene_state.lightmap_capture_buffer, 0, sizeof(LightmapCaptureData) * lightmap_captures_used, scene_state.lightmap_captures);
	}
}

void RenderForwardMobile::_setup_environment(const RenderDataRD *p_render_data, bool p_no_fog, const Size2i &p_screen_size, const Size2 &p_viewport_size, const Color &p_default_bg_color, bool p_opaque_render_buffers, bool p_pancake_shadows) {
	RID env = is_environment(p_render_data->environment) ? p_render_data->environment : RID();
	RID reflection_probe_instance = p_render_data->reflection_probe.is_valid() ? RendererRD::LightStorage::get_singleton()->reflection_probe_instance_get_probe(p_render_data->reflection_probe) : RID();

	// May do this earlier in RenderSceneRenderRD::render_scene
	if (scene_state.uniform_buffers.get_size(0u) == 0u) {
		scene_state.uniform_buffers.set_uniform_size(0u, p_render_data->scene_data->get_uniform_buffer_size_bytes());
	}

	// The froxel fog's lookup, as Forward+ fills its implementation data; zero when there is no volume.
	RenderSceneDataRD *scene_data = p_render_data->scene_data;
	scene_data->volumetric_fog_inv_length = 0.0;
	scene_data->volumetric_fog_detail_spread = 0.0;
	scene_data->volumetric_fog_sampling = 0;
	// Screen-space ambient occlusion's reach into direct light and the material AO channel, as Forward+ fills them.
	scene_data->ssao_light_affect = 0.0;
	scene_data->ssao_ao_affect = 0.0;
	if (p_opaque_render_buffers && _ssao_wanted(p_render_data)) {
		scene_data->ssao_light_affect = environment_get_ssao_direct_light_affect(p_render_data->environment);
		scene_data->ssao_ao_affect = environment_get_ssao_ao_channel_affect(p_render_data->environment);
	}
	if (!p_no_fog && p_render_data->render_buffers.is_valid()) {
		Ref<RendererRD::Fog::VolumetricFog> fog = RendererRD::Fog::get_active(p_render_data->render_buffers.ptr(), p_render_data->environment);
		if (fog.is_valid()) {
			scene_data->volumetric_fog_inv_length = fog->length > 0.0 ? 1.0 / fog->length : 1.0;
			scene_data->volumetric_fog_detail_spread = fog->spread > 0.0 ? 1.0 / fog->spread : 1.0; // Reverse lookup.
			// Low byte: the sampling mode. Bit 8: legacy fog blending.
			scene_data->volumetric_fog_sampling = (uint32_t(volumetric_fog_sampling_get()) & 0xFFu) | (fog_use_legacy_blending_get() ? 0x100u : 0u);
		}
	}

	// Start a new setup.
	scene_state.uniform_buffers.prepare_for_upload();
	p_render_data->scene_data->update_ubo(scene_state.uniform_buffers.get_for_upload(0u), get_debug_draw_mode(), env, reflection_probe_instance, p_render_data->camera_attributes, p_pancake_shadows, p_screen_size, p_viewport_size, p_default_bg_color, p_opaque_render_buffers, false);
}

/// RENDERING ///

void RenderForwardMobile::_render_list(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element) {
	//use template for faster performance (pass mode comparisons are inlined)

	switch (p_params->pass_mode) {
		case PASS_MODE_COLOR: {
			_render_list_template<PASS_MODE_COLOR>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_COLOR_TRANSPARENT: {
			_render_list_template<PASS_MODE_COLOR_TRANSPARENT>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_SHADOW: {
			_render_list_template<PASS_MODE_SHADOW>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_SHADOW_DP: {
			_render_list_template<PASS_MODE_SHADOW_DP>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_DEPTH_MATERIAL: {
			_render_list_template<PASS_MODE_DEPTH_MATERIAL>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_SDF: {
			_render_list_template<PASS_MODE_SDF>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_MOTION_VECTORS: {
			_render_list_template<PASS_MODE_MOTION_VECTORS>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_DEPTH: {
			_render_list_template<PASS_MODE_DEPTH>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
	}
}

void RenderForwardMobile::_render_list_with_draw_list(RenderListParameters *p_params, RID p_framebuffer, BitField<RD::DrawFlags> p_draw_flags, const Vector<Color> &p_clear_color_values, float p_clear_depth_value, uint32_t p_clear_stencil_value, const Rect2 &p_region) {
	RD::FramebufferFormatID fb_format = RD::get_singleton()->framebuffer_get_format(p_framebuffer);
	p_params->framebuffer_format = fb_format;

	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(p_framebuffer, p_draw_flags, p_clear_color_values, p_clear_depth_value, p_clear_stencil_value, p_region);
	_render_list(draw_list, fb_format, p_params, 0, p_params->element_count);
	RD::get_singleton()->draw_list_end();
}

template <RenderForwardMobile::PassMode p_pass_mode>
void RenderForwardMobile::_render_list_template(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::ParticlesStorage *particles_storage = RendererRD::ParticlesStorage::get_singleton();

	RD::DrawListID draw_list = p_draw_list;
	RD::FramebufferFormatID framebuffer_format = p_framebuffer_Format;

	//global scope bindings
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, render_base_uniform_set, SCENE_UNIFORM_SET);
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, p_params->render_pass_uniform_set, RENDER_PASS_UNIFORM_SET);
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, scene_shader.default_vec4_xform_uniform_set, TRANSFORMS_UNIFORM_SET);

	RID material_uniform_set;
	RID prev_material_uniform_set;

	RID prev_vertex_array_rd;
	RID prev_index_array_rd;
	RID prev_xforms_uniform_set;
	bool should_request_redraw = false;
	const bool multi_draw = RD::get_singleton()->has_feature(RD::SUPPORTS_MULTI_DRAW_INDIRECT);
	uint32_t level_draws = 0; // PERF_CULL_LEVEL_DRAWS
	uint32_t level_draws_joined = 0;

	void *mesh_surface;
	SceneShaderForwardMobile::ShaderData *shader = nullptr;
	SceneShaderForwardMobile::ShaderData *prev_shader = nullptr;
	SceneShaderForwardMobile::ShaderData::PipelineKey pipeline_key;
	uint32_t pipeline_hash = 0;
	uint32_t prev_pipeline_hash = 0;

	bool shadow_pass = (p_params->pass_mode == PASS_MODE_SHADOW) || (p_params->pass_mode == PASS_MODE_SHADOW_DP);
	const uint64_t frame_number = RSG::rasterizer->get_frame_number();

	for (uint32_t i = p_from_element; i < p_to_element; i++) {
		const GeometryInstanceSurfaceDataCache *surf = p_params->elements[i];
		const RenderElementInfo &element_info = p_params->element_info[i];
		const GeometryInstanceForwardMobile *inst = surf->owner;

		if (inst->instance_count == 0) {
			continue;
		}
		if (p_params->sss_diffuse && !surf->has_split_lighting()) {
			continue;
		}
		if constexpr (p_pass_mode == PASS_MODE_MOTION_VECTORS) {
			if (p_params->only_moving && !element_info.moves) {
				continue;
			}
		}
		const bool two_phases = element_info.cull_command != 0 && mm_cull.jobs[mm_cull.command_counters[element_info.cull_command - 1] / MM_CULL_MAX_BANDS].reject_offset != 0xFFFFFFFF;
		if (p_params->cull_phase == MM_CULL_PHASE_TWO && !two_phases) {
			continue; // Phase one drew it whole.
		}

		SceneShaderForwardMobile::ShaderSpecialization pipeline_specialization = p_params->base_specialization;
		if (p_params->sss_diffuse) {
			pipeline_specialization.sss_diffuse_only = true;
			pipeline_specialization.float_color_dither = false;
			pipeline_specialization.use_material_debanding = false;
		} else {
			pipeline_specialization.sss_specular_only = p_params->sss_split && surf->has_split_lighting();
		}
		pipeline_specialization.multimesh = bool(inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH);
		pipeline_specialization.multimesh_format_2d = bool(inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D);
		pipeline_specialization.multimesh_has_color = bool(inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR);
		pipeline_specialization.multimesh_has_custom_data = bool(inst->flags_cache & INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
		pipeline_specialization.material_feedback = p_params->use_material_feedback && surf->feedback_turn && surf->material->material_feedback_rid.is_valid();

		SceneState::PushConstant push_constant;
		push_constant.base_index = i + p_params->element_offset;

		if constexpr (p_pass_mode == PASS_MODE_DEPTH_MATERIAL) {
			push_constant.uv_offset = Math::make_half_float(p_params->uv_offset.y) << 16;
			push_constant.uv_offset |= Math::make_half_float(p_params->uv_offset.x);
		} else {
			push_constant.uv_offset = 0;
		}

		if (shadow_pass) {
			material_uniform_set = surf->material_uniform_set_shadow;
			shader = surf->shader_shadow;
			mesh_surface = surf->surface_shadow;

		} else {
			// These two come from every light whose range meets the instance, the counts below only from those in view. With
			// none in view the features draw nothing, and asking for them anyway is one more pipeline per material,
			// compiled in the middle of play when a light goes out of view.
			const bool lit = inst->omni_light_count > 0 || inst->spot_light_count > 0 || inst->area_light_count > 0;
			pipeline_specialization.use_light_projector = lit && inst->use_projector;
			pipeline_specialization.use_light_soft_shadows = lit && inst->use_soft_shadow;
			pipeline_specialization.omni_lights = SceneShaderForwardMobile::shader_count_for(inst->omni_light_count);
			pipeline_specialization.spot_lights = SceneShaderForwardMobile::shader_count_for(inst->spot_light_count);
			pipeline_specialization.area_lights = SceneShaderForwardMobile::shader_count_for(inst->area_light_count);
			pipeline_specialization.reflection_probes = SceneShaderForwardMobile::shader_count_for(inst->reflection_probe_count);
			pipeline_specialization.decals = inst->decals_count > 0;
			pipeline_specialization.record_fade = element_info.cull_command != 0 && _mm_cull_record_ranges(inst);

#ifdef DEBUG_ENABLED
			if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_LIGHTING)) {
				material_uniform_set = scene_shader.default_material_uniform_set;
				shader = scene_shader.default_material_shader_ptr;
			} else if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW)) {
				material_uniform_set = scene_shader.overdraw_material_uniform_set;
				shader = scene_shader.overdraw_material_shader_ptr;
			} else if (unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_PSSM_SPLITS)) {
				material_uniform_set = scene_shader.debug_shadow_splits_material_uniform_set;
				shader = scene_shader.debug_shadow_splits_material_shader_ptr;
			} else {
#endif
				if constexpr (p_pass_mode == PASS_MODE_COLOR) {
					material_uniform_set = surf->get_color_uniform_set();
					shader = surf->get_color_shader();
					surf->get_color_material()->set_as_used();
				} else {
					material_uniform_set = surf->material_uniform_set;
					shader = surf->shader;
					surf->material->set_as_used();
				}
#ifdef DEBUG_ENABLED
			}
#endif
			if constexpr (p_pass_mode == PASS_MODE_COLOR) {
				pipeline_specialization.region_off = surf->color_region_off;
				pipeline_specialization.page_feedback = page_feedback && p_params->use_material_feedback && surf->feedback_turn && shader->uses_page_feedback;
			}
			mesh_surface = surf->surface;
		}

		if (!mesh_surface) {
			continue;
		}

		push_constant.assembly = inst->assembly;
		push_constant.assembly_band_base = 0;
		push_constant.assembly_band_parts = inst->get_part_count() ? RendererRD::MeshStorage::assembly_thin_parts(inst->assembly, element_info.lod_index, mesh_storage->mesh_surface_get_whole_lod_count(mesh_surface)) : 0;
		pipeline_specialization.assembly = inst->assembly != 0;

		// Out of the camera cut-out's reach its discard compiles out and the hardware's hidden surface removal stays. Shadow
		// passes never cut.
		pipeline_specialization.camera_cutout_off = shader->has_camera_cutout && (shadow_pass || !inst->in_camera_cutout);

		// The pass wrote every record's state or none of them, so INSTANCE_STATE_VALID is a constant and what vertex()
		// does without a state compiles out.
		if (shader->instance_state.valid && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH) {
			pipeline_specialization.instance_state_per = mesh_storage->multimesh_get_instance_state_per(surf->owner->data->base, frame_number);
		}

		// Its varyings kept by one pipeline whatever light falls on it, then one triangle that shades them.
		const bool shade_once_write = p_params->shade_once_write;
		const bool shade_once_draw = !shade_once_write && int(i) == p_params->shade_once_element;
		if (shade_once_write) {
			const uint32_t cutout_off = pipeline_specialization.camera_cutout_off;
			pipeline_specialization = {};
			pipeline_specialization.camera_cutout_off = cutout_off;
		}
		pipeline_specialization.shade_once = shade_once_draw;

		//request a redraw if one of the shaders uses TIME, or an animated MultiMesh plays
		if (shader->uses_time || ((surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH && mesh_storage->multimesh_is_animation_playing(surf->owner->data->base))) {
			should_request_redraw = true;
		}

		//find cull variant
		SceneShaderForwardMobile::ShaderData::CullVariant cull_variant;

		if (p_params->pass_mode == PASS_MODE_DEPTH_MATERIAL || p_params->pass_mode == PASS_MODE_SDF || ((p_params->pass_mode == PASS_MODE_SHADOW || p_params->pass_mode == PASS_MODE_SHADOW_DP) && surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS)) {
			cull_variant = SceneShaderForwardMobile::ShaderData::CULL_VARIANT_DOUBLE_SIDED;
		} else {
			bool mirror = surf->owner->mirror;
			if (p_params->reverse_cull) {
				mirror = !mirror;
			}
			cull_variant = mirror ? SceneShaderForwardMobile::ShaderData::CULL_VARIANT_REVERSED : SceneShaderForwardMobile::ShaderData::CULL_VARIANT_NORMAL;
		}

		pipeline_key.primitive_type = surf->primitive;
		RID xforms_uniform_set = surf->owner->transforms_uniform_set;

		switch (p_params->pass_mode) {
			case PASS_MODE_COLOR:
			case PASS_MODE_COLOR_TRANSPARENT: {
				if (shade_once_write) {
					pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS;
				} else if (element_info.uses_lightmap && !shader->shade_once) {
					pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS;
				} else {
					pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS;
				}
			} break;
			case PASS_MODE_SHADOW: {
				pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS;
			} break;
			case PASS_MODE_SHADOW_DP: {
				ERR_FAIL_COND_MSG(p_params->view_count > 1, "Multiview not supported for shadow DP pass");
				pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS_DP;
			} break;
			case PASS_MODE_DEPTH_MATERIAL: {
				ERR_FAIL_COND_MSG(p_params->view_count > 1, "Multiview not supported for material pass");
				pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL;
			} break;
			case PASS_MODE_SDF: {
				// Prepared in world space: never a multiview buffer.
				ERR_FAIL_COND_MSG(p_params->view_count > 1, "Multiview not supported for SDF pass");
				pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_WITH_SDF;
			} break;
			case PASS_MODE_MOTION_VECTORS: {
				pipeline_key.version = p_params->only_moving ? SceneShaderForwardMobile::SHADER_VERSION_MOTION_VECTORS : SceneShaderForwardMobile::SHADER_VERSION_MOTION_VECTORS_MULTIVIEW;
			} break;
			case PASS_MODE_DEPTH: {
				pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS;
			} break;
		}

		pipeline_key.framebuffer_format_id = framebuffer_format;
		pipeline_key.wireframe = p_params->force_wireframe;
		pipeline_key.render_pass = p_params->subpass;
		pipeline_key.ubershader = 0;
		pipeline_key.clamp_depth = p_params->base_specialization.shadow_near_cut;

		bool emulate_point_size = shader->uses_point_size && scene_shader.emulate_point_size;

		const RD::PolygonCullMode cull_mode = shade_once_draw ? RD::POLYGON_CULL_DISABLED : shader->get_cull_mode_from_cull_variant(cull_variant);
		RD::VertexFormatID vertex_format = -1;
		RID pipeline_rd;
		RID vertex_array_rd;
		RID index_array_rd;
		uint32_t ubershader_iterations = (disable_ubershaders ? 1 : 2);
		bool pipeline_valid = false;
		while (pipeline_key.ubershader < ubershader_iterations) {
			// Skeleton and blend shape.
			uint64_t input_mask = shader->get_vertex_input_mask(pipeline_key.version, pipeline_key.ubershader);
			if (surf->owner->mesh_instance.is_valid()) {
				mesh_storage->mesh_instance_surface_get_vertex_arrays_and_format(surf->owner->mesh_instance, surf->surface_index, input_mask, p_pass_mode == PASS_MODE_MOTION_VECTORS, emulate_point_size, vertex_array_rd, vertex_format);
			} else {
				mesh_storage->mesh_surface_get_vertex_arrays_and_format(mesh_surface, input_mask, p_pass_mode == PASS_MODE_MOTION_VECTORS, emulate_point_size, vertex_array_rd, vertex_format);
			}

			pipeline_key.vertex_format_id = vertex_format;

			if (pipeline_key.ubershader) {
				pipeline_key.shader_specialization = {};
				pipeline_key.cull_mode = RD::POLYGON_CULL_DISABLED;
			} else {
				pipeline_key.shader_specialization = pipeline_specialization;
				pipeline_key.cull_mode = cull_mode;
			}

			pipeline_hash = pipeline_key.hash();

			if (shader != prev_shader || pipeline_hash != prev_pipeline_hash) {
				RSE::PipelineSource pipeline_source = pipeline_key.ubershader ? RSE::PIPELINE_SOURCE_DRAW : RSE::PIPELINE_SOURCE_SPECIALIZATION;
				pipeline_rd = shader->pipeline_hash_map.get_pipeline(pipeline_key, pipeline_hash, pipeline_key.ubershader == (ubershader_iterations - 1), pipeline_source);

				if (pipeline_rd.is_valid()) {
					pipeline_valid = true;
					prev_shader = shader;
					prev_pipeline_hash = pipeline_hash;
					break;
				} else {
					if (pipeline_key.ubershader == 1) {
						// If ubershader failed to compile, retry specialized shader and wait for it to finish compilation.
						// This prevents pop-in at the cost of shader compilation stutters.
						pipeline_key.ubershader = 0;
						ubershader_iterations = 1;
					} else {
						pipeline_key.ubershader++;
					}
				}
			} else {
				// The same pipeline is bound already.
				pipeline_valid = true;
				break;
			}
		}

		if (pipeline_valid) {
			if (!emulate_point_size) {
				index_array_rd = element_info.joined_levels ? mesh_storage->mesh_surface_get_joined_index_array(mesh_surface) : mesh_storage->mesh_surface_get_index_array(mesh_surface, element_info.lod_index);
			} else {
				index_array_rd = RID();
			}

			if (prev_vertex_array_rd != vertex_array_rd) {
				RD::get_singleton()->draw_list_bind_vertex_array(draw_list, vertex_array_rd);
				prev_vertex_array_rd = vertex_array_rd;
			}

			if (prev_index_array_rd != index_array_rd) {
				if (index_array_rd.is_valid()) {
					RD::get_singleton()->draw_list_bind_index_array(draw_list, index_array_rd);
				}
				prev_index_array_rd = index_array_rd;
			}

			if (!pipeline_rd.is_null()) {
				RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, pipeline_rd);
			}

			if (xforms_uniform_set.is_valid() && prev_xforms_uniform_set != xforms_uniform_set) {
				RD::get_singleton()->draw_list_bind_uniform_set(draw_list, xforms_uniform_set, TRANSFORMS_UNIFORM_SET);
				prev_xforms_uniform_set = xforms_uniform_set;
			}

			if (material_uniform_set != prev_material_uniform_set) {
				// Update uniform set.
				if (material_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(material_uniform_set)) { // Material may not have a uniform set.
					RD::get_singleton()->draw_list_bind_uniform_set(draw_list, material_uniform_set, MATERIAL_UNIFORM_SET);
				}

				prev_material_uniform_set = material_uniform_set;
			}

			if (surf->owner->base_flags & INSTANCE_DATA_FLAG_PARTICLES) {
				particles_storage->particles_get_instance_buffer_motion_vectors_offsets(surf->owner->data->base, push_constant.multimesh_motion_vectors_current_offset, push_constant.multimesh_motion_vectors_previous_offset);
			} else if (surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) {
				mesh_storage->_multimesh_get_motion_vectors_offsets(surf->owner->data->base, push_constant.multimesh_motion_vectors_current_offset, push_constant.multimesh_motion_vectors_previous_offset);
			} else {
				push_constant.multimesh_motion_vectors_current_offset = 0;
				push_constant.multimesh_motion_vectors_previous_offset = 0;
			}

			size_t push_constant_size = 0;
			if (pipeline_key.ubershader) {
				push_constant_size = sizeof(SceneState::PushConstant);
				push_constant.ubershader.specialization = pipeline_specialization;
				push_constant.ubershader.constants = {};
				push_constant.ubershader.constants.cull_mode = cull_mode;
			} else {
				push_constant_size = sizeof(SceneState::PushConstant) - sizeof(SceneState::PushConstantUbershader);
			}

			RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, push_constant_size);

			uint32_t instance_count = surf->owner->instance_count > 1 ? surf->owner->instance_count : 1;
			if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) {
				instance_count /= surf->owner->trail_steps;
			}
			if (inst->get_part_count()) {
				// Each record draws the part records its level of detail keeps. Instance indices are 32-bit.
				const uint32_t per = MAX(push_constant.assembly_band_parts, 1u);
				if (instance_count > UINT32_MAX / per) {
					ERR_PRINT_ONCE(vformat("Mesh parts: %d records x %d part records pass 2^32 instances.", instance_count, per));
					instance_count = UINT32_MAX / per;
				}
				instance_count *= per;
			}

			bool indirect = bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT);

			if (shade_once_draw) {
				RD::get_singleton()->draw_list_draw(draw_list, false, 1, 3);
			} else if (element_info.cull_command != 0) {
				// Culled per record (docs/ideas/mobile-multimesh-culling.md): an indirect draw per LOD band, its instance
				// count from the band's survivors, its first instance where the band's list starts.
				const uint32_t first = element_info.cull_command - 1;
				const MultiMeshCullJobRD &job = mm_cull.jobs[mm_cull.command_counters[first] / MM_CULL_MAX_BANDS];
				const uint32_t band_levels = job.assembly[2];
				// One call for all bands where nothing but their commands differs: a mesh part's have push constants of their own.
				const bool joined_call = multi_draw && element_info.joined_levels && inst->get_part_count() == 0;
				const uint32_t call_draws = joined_call ? element_info.cull_bands : 1;
				if (element_info.cull_bands > 1) {
					level_draws += element_info.cull_bands;
					level_draws_joined += joined_call ? element_info.cull_bands : 0;
				}
				for (uint32_t b = 0; b < element_info.cull_bands; b += call_draws) {
					if (b > 0 && !element_info.joined_levels) {
						index_array_rd = mesh_storage->mesh_surface_get_index_array(mesh_surface, _mm_band_lod(element_info.lod_index, band_levels, b));
						RD::get_singleton()->draw_list_bind_index_array(draw_list, index_array_rd);
						prev_index_array_rd = index_array_rd;
					}
					if (inst->get_part_count()) {
						// The band's records start at band x the job's count, each drawing the parts the band's level keeps, by
						// the job's levels, which its commands were filled by (multimesh_cull.glsl).
						push_constant.assembly_band_base = b * job.count;
						push_constant.assembly_band_parts = RendererRD::MeshStorage::assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], band_levels, b), job.assembly[3] & 0xFF);
						RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, push_constant_size);
					}
					if (p_params->cull_phase != MM_CULL_PHASE_TWO) {
						RD::get_singleton()->draw_list_draw_indirect(draw_list, true, mm_cull.command_buffer, (first + b) * 5 * sizeof(uint32_t), call_draws, 5 * sizeof(uint32_t));
					}
					if (two_phases && p_params->cull_phase != MM_CULL_PHASE_ONE) {
						RD::get_singleton()->draw_list_draw_indirect(draw_list, true, mm_cull.command_buffer, (mm_cull.command_capacity + first + b) * 5 * sizeof(uint32_t), call_draws, 5 * sizeof(uint32_t));
					}
				}
			} else if (element_info.cluster_job != 0) {
				cluster_compact->draw(draw_list, element_info.cluster_job - 1, index_array_rd);
				prev_index_array_rd = index_array_rd;
			} else if (emulate_point_size) {
				if (indirect) {
					WARN_PRINT("Indirect draws are not supported when emulating point size.");
				}
				RD::get_singleton()->draw_list_draw(draw_list, false, mesh_storage->mesh_surface_get_vertex_count(mesh_surface), instance_count * 6);
			} else if (indirect) {
				RD::get_singleton()->draw_list_draw_indirect(draw_list, index_array_rd.is_valid(), mesh_storage->_multimesh_get_command_buffer_rd_rid(surf->owner->data->base), surf->surface_index * sizeof(uint32_t) * mesh_storage->INDIRECT_MULTIMESH_COMMAND_STRIDE, 1, 0);
			} else {
				RD::get_singleton()->draw_list_draw(draw_list, index_array_rd.is_valid(), instance_count);
			}
		}
	}

	if (level_draws > 0) {
		perf_feature_add_render(PERF_CULL_LEVEL_DRAWS, level_draws, RSG::rasterizer->get_frame_number());
		perf_feature_add_render(PERF_CULL_LEVEL_DRAWS_JOINED, level_draws_joined, RSG::rasterizer->get_frame_number());
	}

	// Make the actual redraw request
	if (should_request_redraw) {
		RenderingServerDefault::redraw_request();
	}
}

/* Geometry instance */

RenderGeometryInstance *RenderForwardMobile::geometry_instance_create(RID p_base) {
	RSE::InstanceType type = RSG::utilities->get_base_type(p_base);
	ERR_FAIL_COND_V(!((1 << type) & RSE::INSTANCE_GEOMETRY_MASK), nullptr);

	GeometryInstanceForwardMobile *ginstance = geometry_instance_alloc.alloc();
	ginstance->data = memnew(GeometryInstanceForwardMobile::Data);

	ginstance->data->base = p_base;
	ginstance->data->base_type = type;
	ginstance->data->dependency_tracker.userdata = ginstance;
	ginstance->data->dependency_tracker.changed_callback = _geometry_instance_dependency_changed;
	ginstance->data->dependency_tracker.deleted_callback = _geometry_instance_dependency_deleted;

	ginstance->_mark_dirty();

	return ginstance;
}

void RendererSceneRenderImplementation::RenderForwardMobile::GeometryInstanceForwardMobile::set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) {
	uint64_t frame = RSG::rasterizer->get_frame_number();
	if (!transform_set) {
		// A new instance starts where it is, as in Forward+: it has not moved there from the origin.
		transform_set = true;
		prev_transform = p_transform;
		prev_transform_change_frame = frame;
		prev_transform_dirty = false;
	} else if (p_transform == transform) {
		// Set again for another reason (its bounds, a dependency): no move.
	} else if (frame != prev_transform_change_frame) {
		prev_transform = transform;
		prev_transform_change_frame = frame;
		prev_transform_dirty = true;
	} else if (!prev_transform_dirty) {
		// New or teleported this frame.
		prev_transform = p_transform;
	}

	RenderGeometryInstanceBase::set_transform(p_transform, p_aabb, p_transformed_aabb);
}

void RendererSceneRenderImplementation::RenderForwardMobile::GeometryInstanceForwardMobile::reset_motion_vectors() {
	prev_transform = transform;
	prev_transform_change_frame = RSG::rasterizer->get_frame_number();
	prev_transform_dirty = false;
}

void RenderForwardMobile::GeometryInstanceForwardMobile::set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) {
	lightmap_instance = p_lightmap_instance;
	lightmap_uv_scale = p_lightmap_uv_scale;
	lightmap_slice_index = p_lightmap_slice_index;

	_mark_dirty();
}

void RenderForwardMobile::GeometryInstanceForwardMobile::set_lightmap_capture(const Color *p_sh9) {
	if (p_sh9) {
		if (lightmap_sh == nullptr) {
			lightmap_sh = RenderForwardMobile::get_singleton()->geometry_instance_lightmap_sh.alloc();
		}

		memcpy(lightmap_sh->sh, p_sh9, sizeof(Color) * 9);
	} else {
		if (lightmap_sh != nullptr) {
			RenderForwardMobile::get_singleton()->geometry_instance_lightmap_sh.free(lightmap_sh);
			lightmap_sh = nullptr;
		}
	}
	_mark_dirty();
}

void RenderForwardMobile::geometry_instance_free(RenderGeometryInstance *p_geometry_instance) {
	GeometryInstanceForwardMobile *ginstance = static_cast<GeometryInstanceForwardMobile *>(p_geometry_instance);
	ERR_FAIL_NULL(ginstance);
	if (ginstance->lightmap_sh != nullptr) {
		geometry_instance_lightmap_sh.free(ginstance->lightmap_sh);
	}
	GeometryInstanceSurfaceDataCache *surf = ginstance->surface_caches;
	while (surf) {
		GeometryInstanceSurfaceDataCache *next = surf->next;
		geometry_instance_surface_alloc.free(surf);
		surf = next;
	}
	memdelete(ginstance->data);
	geometry_instance_alloc.free(ginstance);
}

uint32_t RenderForwardMobile::geometry_instance_get_pair_mask() {
	return ((1 << RSE::INSTANCE_LIGHT) + (1 << RSE::INSTANCE_REFLECTION_PROBE) + (1 << RSE::INSTANCE_DECAL));
}

uint32_t RenderForwardMobile::get_max_lights_total() {
	return (uint32_t)get_singleton()->get_max_elements();
}

uint32_t RenderForwardMobile::get_max_lights_per_mesh() {
	return (uint32_t)MAX_RDL_CULL;
}

void RenderForwardMobile::GeometryInstanceForwardMobile::clear_light_instances() {
	omni_light_count = 0;
	spot_light_count = 0;
	area_light_count = 0;
}

void RenderForwardMobile::GeometryInstanceForwardMobile::pair_light_instance(
		const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) {
	if (placement_idx < (uint32_t)MAX_RDL_CULL) {
		RendererRD::ForwardID light_id = RendererRD::LightStorage::get_singleton()->light_instance_get_forward_id(p_light_instance);
		switch (light_type) {
			case RSE::LIGHT_OMNI: {
				omni_lights[placement_idx] = light_id;
				if (placement_idx >= omni_light_count) {
					omni_light_count = placement_idx + 1;
				}
			} break;
			case RSE::LIGHT_SPOT: {
				spot_lights[placement_idx] = light_id;
				if (placement_idx >= spot_light_count) {
					spot_light_count = placement_idx + 1;
				}
			} break;
			case RSE::LIGHT_AREA: {
				area_lights[placement_idx] = light_id;
				if (placement_idx >= area_light_count) {
					area_light_count = placement_idx + 1;
				}
			} break;
			default:
				break;
		}
	}
}

void RenderForwardMobile::GeometryInstanceForwardMobile::pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) {
	reflection_probe_count = p_reflection_probe_instance_count < (uint32_t)MAX_RDL_CULL ? p_reflection_probe_instance_count : (uint32_t)MAX_RDL_CULL;
	for (uint32_t i = 0; i < reflection_probe_count; i++) {
		reflection_probes[i] = RendererRD::LightStorage::get_singleton()->reflection_probe_instance_get_forward_id(p_reflection_probe_instances[i]);
	}
}

void RenderForwardMobile::GeometryInstanceForwardMobile::pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) {
	decals_count = p_decal_instance_count < (uint32_t)MAX_RDL_CULL ? p_decal_instance_count : (uint32_t)MAX_RDL_CULL;
	for (uint32_t i = 0; i < decals_count; i++) {
		decals[i] = RendererRD::TextureStorage::get_singleton()->decal_instance_get_forward_id(p_decal_instances[i]);
	}
}

void RenderForwardMobile::GeometryInstanceForwardMobile::set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) {
	use_projector = p_projector;
	use_soft_shadow = p_softshadow;
}

void RenderForwardMobile::GeometryInstanceForwardMobile::update_multimesh_uniform_set() {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID shader = RenderForwardMobile::get_singleton()->scene_shader.default_shader_rd;
	transforms_uniform_set = get_part_count() ? mesh_storage->multimesh_get_3d_assembly_uniform_set(data->base, assembly_part, shader, TRANSFORMS_UNIFORM_SET) : mesh_storage->multimesh_get_3d_uniform_set(data->base, shader, TRANSFORMS_UNIFORM_SET);
}

void RenderForwardMobile::GeometryInstanceForwardMobile::_mark_dirty() {
	if (dirty_list_element.in_list()) {
		return;
	}

	//clear surface caches
	GeometryInstanceSurfaceDataCache *surf = surface_caches;

	while (surf) {
		GeometryInstanceSurfaceDataCache *next = surf->next;
		RenderForwardMobile::get_singleton()->geometry_instance_surface_alloc.free(surf);
		surf = next;
	}

	surface_caches = nullptr;

	RenderForwardMobile::get_singleton()->geometry_instance_dirty_list.add(&dirty_list_element);
}

void RenderForwardMobile::_update_global_pipeline_data_requirements_from_project() {
	const bool directional_shadow_16_bits = GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/16_bits");
	const bool positional_shadow_16_bits = GLOBAL_GET("rendering/lights_and_shadows/positional_shadow/atlas_16_bits");
	global_pipeline_data_required.use_16_bit_shadows = directional_shadow_16_bits || positional_shadow_16_bits;
	global_pipeline_data_required.use_32_bit_shadows = !directional_shadow_16_bits || !positional_shadow_16_bits;
}

void RenderForwardMobile::_update_global_pipeline_data_requirements_from_light_storage() {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	// A particle collider's height field is drawn as a cubemap's side, into the same format.
	global_pipeline_data_required.use_shadow_cubemaps = light_storage->get_shadow_cubemaps_used() || RendererRD::ParticlesStorage::get_singleton()->get_heightfield_collisions_used();
	global_pipeline_data_required.use_shadow_dual_paraboloid = light_storage->get_shadow_dual_paraboloid_used();
}

void RenderForwardMobile::_geometry_instance_add_surface_with_material(GeometryInstanceForwardMobile *ginstance, uint32_t p_surface, SceneShaderForwardMobile::MaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	uint32_t flags = 0;

	if (p_material->shader_data->uses_sss) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_SUBSURFACE_SCATTERING;
	}

	if (p_material->shader_data->uses_screen_texture) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE;
		global_surface_data.screen_texture_used = true;
	}

	if (p_material->shader_data->uses_depth_texture) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_DEPTH_TEXTURE;
		global_surface_data.depth_texture_used = true;
	}

	if (p_material->shader_data->half_resolution) {
		// Whatever the setting says now: turned on in play, it must not change the format every surface is drawn with.
		global_surface_data.depth_texture_used = true;
		if (!half_size_blend) {
			half_size_blend = memnew(RendererRD::HalfSizeBlend); // Here, while things load, and not in the first frame that shows one.
		}
	}

	if (p_material->shader_data->uses_normal_texture) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_NORMAL_TEXTURE;
	}

	if (ginstance->data->cast_double_sided_shadows) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS;
	}

	if (p_material->shader_data->stencil_enabled) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL;
	}

	if (p_material->shader_data->uses_alpha_pass()) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA;
		if (p_material->shader_data->uses_depth_in_alpha_pass()) {
			flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH;
			flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW;
		}
	} else {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE;
		flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH;
		flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW;
	}

	if (p_material->shader_data->uses_particle_trails) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS;
	}

	if (p_material->shader_data->stencil_enabled) {
		if (p_material->shader_data->stencil_flags & SceneShaderForwardMobile::ShaderData::STENCIL_FLAG_READ) {
			// Stencil materials which read from the stencil buffer must be in the alpha pass.
			// This is critical to preserve compatibility once we'll have the compositor.
			if (!(flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
				String shader_path = p_material->shader_data->path.is_empty() ? "" : "(" + p_material->shader_data->path + ")";
				ERR_PRINT_ED(vformat("Attempting to use a shader %s that reads stencil but is not in the alpha queue. Ensure the material uses alpha blending or has depth_draw disabled or depth_test disabled.", shader_path));
			}
		}
	}

	SceneShaderForwardMobile::MaterialData *material_shadow = nullptr;
	void *surface_shadow = nullptr;
	if (p_material->shader_data->uses_shared_shadow_material()) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_SHARED_SHADOW_MATERIAL;
		material_shadow = static_cast<SceneShaderForwardMobile::MaterialData *>(RendererRD::MaterialStorage::get_singleton()->material_get_data(scene_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));

		RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);

		if (shadow_mesh.is_valid()) {
			surface_shadow = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
		}

	} else {
		material_shadow = p_material;
		// A shadow mesh in the surface's own vertex format (not the importer's position-only one) holds shadow-only levels
		// for its own material (plants' levels to the shadow's texel, GrassField3D's blades), as in Forward+.
		static const bool shadow_only_meshes = GLOBAL_GET("rendering/mesh_lod/lod_change/shadow_only_meshes");
		const RID shadow_mesh = shadow_only_meshes ? mesh_storage->mesh_get_shadow_mesh(p_mesh) : RID();
		if (shadow_mesh.is_valid() && p_surface < uint32_t(mesh_storage->mesh_get_surface_count(shadow_mesh))) {
			void *candidate = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
			void *own = mesh_storage->mesh_get_surface(p_mesh, p_surface);
			if (candidate && own && mesh_storage->mesh_surface_get_format(candidate) == mesh_storage->mesh_surface_get_format(own) && mesh_storage->mesh_surface_get_primitive(candidate) == mesh_storage->mesh_surface_get_primitive(own)) {
				surface_shadow = candidate;
			}
		}
	}

	if (p_material->shader_data->uses_vertex_id) {
		mesh_storage->mesh_surface_keep_whole(p_mesh, p_surface); // Its vertices keep the numbers they were given.
	}

	GeometryInstanceSurfaceDataCache *sdcache = geometry_instance_surface_alloc.alloc();

	sdcache->flags = flags;

	sdcache->shader = p_material->shader_data;
	sdcache->material = p_material;
	sdcache->material_uniform_set = p_material->uniform_set;
	sdcache->surface = mesh_storage->mesh_get_surface(p_mesh, p_surface);
	sdcache->primitive = mesh_storage->mesh_surface_get_primitive(sdcache->surface);
	sdcache->surface_index = p_surface;

	if (ginstance->data->dirty_dependencies) {
		RSG::utilities->base_update_dependency(p_mesh, &ginstance->data->dependency_tracker);
	}

	//shadow
	sdcache->shader_shadow = material_shadow->shader_data;
	sdcache->material_uniform_set_shadow = material_shadow->uniform_set;

	sdcache->surface_shadow = surface_shadow ? surface_shadow : sdcache->surface;

	sdcache->owner = ginstance;

	if (flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE) {
		for (GeometryInstanceSurfaceDataCache *under = ginstance->surface_caches; under; under = under->next) {
			if (under->surface_index == p_surface) {
				under->flags |= GeometryInstanceSurfaceDataCache::FLAG_COVERED_BY_OPAQUE_PASS;
			}
		}
	}

	sdcache->next = ginstance->surface_caches;
	ginstance->surface_caches = sdcache;

	//sortkey

	sdcache->sort.sort_key1 = 0;
	sdcache->sort.sort_key2 = 0;

	sdcache->sort.surface_index = p_surface;
	sdcache->sort.material_id_hi = (p_material_id & 0xFF000000) >> 24;
	sdcache->sort.material_id_lo = (p_material_id & 0x00FFFFFF);
	sdcache->sort.shader_id = p_shader_id;
	sdcache->sort.geometry_id = p_mesh.get_local_index();
	sdcache->sort.priority = p_material->priority;

	uint64_t format = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_format(sdcache->surface);
	if (p_material->shader_data->uses_tangent && !p_material->shader_data->writes_tangent && !(format & RSE::ARRAY_FORMAT_TANGENT)) {
		String shader_path = p_material->shader_data->path.is_empty() ? "" : "(" + p_material->shader_data->path + ")";
		String mesh_path = mesh_storage->mesh_get_path(p_mesh).is_empty() ? "" : "(" + mesh_storage->mesh_get_path(p_mesh) + ")";
		WARN_PRINT_ED(vformat("Attempting to use a shader %s that requires tangents with a mesh %s that doesn't contain tangents. Ensure that meshes are imported with the 'ensure_tangents' option. If creating your own meshes, add an `ARRAY_TANGENT` array (when using ArrayMesh) or call `generate_tangents()` (when using SurfaceTool).", shader_path, mesh_path));
	}

#if PRELOAD_PIPELINES_ON_SURFACE_CACHE_CONSTRUCTION
	if (!sdcache->compilation_dirty_element.in_list()) {
		geometry_surface_compilation_dirty_list.add(&sdcache->compilation_dirty_element);
	}

	if (!sdcache->compilation_all_element.in_list()) {
		geometry_surface_compilation_all_list.add(&sdcache->compilation_all_element);
	}
#endif
}

void RenderForwardMobile::_geometry_instance_add_surface_with_material_chain(GeometryInstanceForwardMobile *ginstance, uint32_t p_surface, SceneShaderForwardMobile::MaterialData *p_material, RID p_mat_src, RID p_mesh, bool p_base_pass) {
	SceneShaderForwardMobile::MaterialData *material = p_material;
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();

	_geometry_instance_add_surface_with_material(ginstance, p_surface, material, p_mat_src.get_local_index(), material_storage->material_get_shader_id(p_mat_src), p_mesh);

	// The colour pass's own material: an opaque one in place of an opaque one, for the whole draw. (Forward+ also splits a
	// draw's pixels between two materials, by a prepass that Mobile does not have: with a pick material it draws its own.)
	if (p_base_pass && ginstance->data->color_material.is_valid() && ginstance->data->pick_material.is_null()) {
		const RID color_src = ginstance->data->color_material;
		GeometryInstanceSurfaceDataCache *sdcache = ginstance->surface_caches;
		SceneShaderForwardMobile::MaterialData *color = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(color_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(color_src, &ginstance->data->dependency_tracker);
		}
		if (color && color->shader_data->is_valid() && !(sdcache->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA) && !color->shader_data->uses_alpha_pass()) {
			sdcache->color_material = color;
			// Sorted by what it draws with.
			const uint32_t color_id = color_src.get_local_index();
			sdcache->sort.material_id_hi = (color_id & 0xFF000000) >> 24;
			sdcache->sort.material_id_lo = (color_id & 0x00FFFFFF);
			sdcache->sort.shader_id = material_storage->material_get_shader_id(color_src);
		}
	}

	while (material->next_pass.is_valid()) {
		RID next_pass = material->next_pass;
		material = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(next_pass, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (!material || !material->shader_data->is_valid()) {
			break;
		}
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(next_pass, &ginstance->data->dependency_tracker);
		}
		_geometry_instance_add_surface_with_material(ginstance, p_surface, material, next_pass.get_local_index(), material_storage->material_get_shader_id(next_pass), p_mesh);
	}
}

void RenderForwardMobile::_geometry_instance_add_surface(GeometryInstanceForwardMobile *ginstance, uint32_t p_surface, RID p_material, RID p_mesh) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RID m_src;

	m_src = ginstance->data->material_override.is_valid() ? ginstance->data->material_override : p_material;

	SceneShaderForwardMobile::MaterialData *material = nullptr;

	if (m_src.is_valid()) {
		material = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(m_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (!material || !material->shader_data->is_valid()) {
			material = nullptr;
		}
	}

	if (material) {
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(m_src, &ginstance->data->dependency_tracker);
		}
	} else {
		material = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(scene_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		m_src = scene_shader.default_material;
	}

	ERR_FAIL_NULL(material);

	_geometry_instance_add_surface_with_material_chain(ginstance, p_surface, material, m_src, p_mesh, true);

	if (ginstance->data->material_overlay.is_valid()) {
		m_src = ginstance->data->material_overlay;

		material = static_cast<SceneShaderForwardMobile::MaterialData *>(material_storage->material_get_data(m_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (material && material->shader_data->is_valid()) {
			if (ginstance->data->dirty_dependencies) {
				material_storage->material_update_dependency(m_src, &ginstance->data->dependency_tracker);
			}

			_geometry_instance_add_surface_with_material_chain(ginstance, p_surface, material, m_src, p_mesh);
		}
	}
}

void RenderForwardMobile::_geometry_instance_update(RenderGeometryInstance *p_geometry_instance) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::ParticlesStorage *particles_storage = RendererRD::ParticlesStorage::get_singleton();
	GeometryInstanceForwardMobile *ginstance = static_cast<GeometryInstanceForwardMobile *>(p_geometry_instance);

	if (ginstance->data->dirty_dependencies) {
		ginstance->data->dependency_tracker.update_begin();
	}

	//add geometry for drawing
	switch (ginstance->data->base_type) {
		case RSE::INSTANCE_MESH: {
			const RID *materials = nullptr;
			uint32_t surface_count;
			RID mesh = ginstance->data->base;

			materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
			if (materials) {
				//if no materials, no surfaces.
				const RID *inst_materials = ginstance->data->surface_materials.ptr();
				uint32_t surf_mat_count = ginstance->data->surface_materials.size();

				for (uint32_t j = 0; j < surface_count; j++) {
					RID material = (j < surf_mat_count && inst_materials[j].is_valid()) ? inst_materials[j] : materials[j];
					_geometry_instance_add_surface(ginstance, j, material, mesh);
				}
			}

			ginstance->instance_count = 1;

		} break;

		case RSE::INSTANCE_MULTIMESH: {
			// A mesh part under the records draws the part MultiMesh's mesh with that mesh's materials; a part that can't be
			// drawn so (multimesh_get_assembly_word()) draws nothing. The records' instance state is the owner's.
			const bool part = ginstance->assembly_part.is_valid();
			ginstance->assembly = part ? mesh_storage->multimesh_get_assembly_word(ginstance->assembly_part) : (ginstance->assembly_single_owner ? RendererRD::MeshStorage::ASSEMBLY_SINGLE_OWNER : 0);
			if (ginstance->get_part_count()) {
				// The owner mesh's thinning of its parts per level of detail (mesh_set_parts_thinning()).
				ginstance->assembly |= mesh_storage->mesh_get_parts_thin_step(mesh_storage->multimesh_get_mesh(ginstance->data->base)) << RendererRD::MeshStorage::ASSEMBLY_THIN_SHIFT;
			}
			const RID mesh = !part || ginstance->get_part_count() ? mesh_storage->multimesh_get_mesh(part ? ginstance->assembly_part : ginstance->data->base) : RID();
			ginstance->instance_state_material = RID();
			ginstance->instance_state_refused = false;
			if (mesh.is_valid() && part) {
				uint32_t surface_count;
				const RID *materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				for (uint32_t j = 0; materials && j < surface_count; j++) {
					_geometry_instance_add_surface(ginstance, j, materials[j], mesh);
				}
				ginstance->instance_count = mesh_storage->multimesh_get_instances_to_draw(ginstance->data->base);
			} else if (mesh.is_valid()) {
				const RID *materials = nullptr;
				uint32_t surface_count;
				RendererRD::InstanceStateRD::Choice state;

				materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				if (materials) {
					for (uint32_t j = 0; j < surface_count; j++) {
						_geometry_instance_add_surface(ginstance, j, materials[j], mesh);
						scene_shader.instance_state_pass.choose(state, ginstance->data->material_override.is_valid() ? ginstance->data->material_override : materials[j]);
					}
				}
				scene_shader.instance_state_pass.choose_from_parts(state, mesh); // The mesh's parts read their owner record's state.
				ginstance->instance_state_material = state.material;
				ginstance->instance_state_refused = state.refused;
				mesh_storage->multimesh_set_instance_state(ginstance->data->base, state.per, state.cull, false);

				ginstance->instance_count = mesh_storage->multimesh_get_instances_to_draw(ginstance->data->base);
			}
			// Instance bones: a particle_trails material skins each instance against its consecutive records.
			ginstance->trail_steps = mesh_storage->multimesh_bones_per_instance(ginstance->data->base);
			if (ginstance->data->dirty_dependencies) {
				// Its uniform set follows the instance state's buffer through DEPENDENCY_CHANGED_MULTIMESH_STATE.
				RSG::utilities->base_update_dependency(ginstance->data->base, &ginstance->data->dependency_tracker);
				if (part) {
					RSG::utilities->base_update_dependency(ginstance->assembly_part, &ginstance->data->dependency_tracker);
				}
			}

		} break;
#if 0
		case RSE::INSTANCE_IMMEDIATE: {
			RasterizerStorageGLES3::Immediate *immediate = storage->immediate_owner.get_or_null(inst->base);
			ERR_CONTINUE(!immediate);

			_add_geometry(immediate, inst, nullptr, -1, p_depth_pass, p_shadow_pass);

		} break;
#endif
		case RSE::INSTANCE_PARTICLES: {
			int draw_passes = particles_storage->particles_get_draw_passes(ginstance->data->base);

			for (int j = 0; j < draw_passes; j++) {
				RID mesh = particles_storage->particles_get_draw_pass_mesh(ginstance->data->base, j);
				if (!mesh.is_valid()) {
					continue;
				}

				const RID *materials = nullptr;
				uint32_t surface_count;

				materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				if (materials) {
					for (uint32_t k = 0; k < surface_count; k++) {
						_geometry_instance_add_surface(ginstance, k, materials[k], mesh);
					}
				}
			}

			ginstance->instance_count = particles_storage->particles_get_amount(ginstance->data->base, ginstance->trail_steps);

		} break;

		default: {
		}
	}

	//Fill push constant

	bool store_transform = true;
	ginstance->base_flags = 0;

	if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH;

		if (mesh_storage->multimesh_get_transform_format(ginstance->data->base) == RSE::MULTIMESH_TRANSFORM_2D) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D;
		}
		if (mesh_storage->multimesh_uses_colors(ginstance->data->base)) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR;
		}
		if (mesh_storage->multimesh_uses_custom_data(ginstance->data->base)) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA;
		}
		if (mesh_storage->multimesh_uses_indirect(ginstance->data->base)) {
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT;
		}
		if (ginstance->trail_steps > 1 || mesh_storage->multimesh_is_animated(ginstance->data->base)) { // Skins from its records with one bone too.
			ginstance->base_flags |= (ginstance->trail_steps << INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_SHIFT);
		}

		ginstance->update_multimesh_uniform_set();

	} else if (ginstance->data->base_type == RSE::INSTANCE_PARTICLES) {
		ginstance->base_flags |= INSTANCE_DATA_FLAG_PARTICLES;
		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH;
		if (false) { // 2D particles
			ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D;
		}

		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR;
		ginstance->base_flags |= INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA;

		//for particles, stride is the trail size
		ginstance->base_flags |= (ginstance->trail_steps << INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_SHIFT);

		if (!particles_storage->particles_is_using_local_coords(ginstance->data->base)) {
			store_transform = false;
		}
		ginstance->transforms_uniform_set = particles_storage->particles_get_instance_buffer_uniform_set(ginstance->data->base, scene_shader.default_shader_rd, TRANSFORMS_UNIFORM_SET);

		if (particles_storage->particles_get_frame_counter(ginstance->data->base) == 0) {
			// Particles haven't been cleared or updated, update once now to ensure they are ready to render.
			particles_storage->update_particles();
		}

		if (ginstance->data->dirty_dependencies) {
			particles_storage->particles_update_dependency(ginstance->data->base, &ginstance->data->dependency_tracker);
		}
	} else if (ginstance->data->base_type == RSE::INSTANCE_MESH) {
		if (mesh_storage->skeleton_is_valid(ginstance->data->skeleton)) {
			ginstance->transforms_uniform_set = mesh_storage->skeleton_get_3d_uniform_set(ginstance->data->skeleton, scene_shader.default_shader_rd, TRANSFORMS_UNIFORM_SET);
			if (ginstance->data->dirty_dependencies) {
				mesh_storage->skeleton_update_dependency(ginstance->data->skeleton, &ginstance->data->dependency_tracker);
			}
		} else {
			ginstance->transforms_uniform_set = RID();
		}
	}

	ginstance->store_transform_cache = store_transform;

	if (ginstance->data->dirty_dependencies) {
		ginstance->data->dependency_tracker.update_end();
		ginstance->data->dirty_dependencies = false;
	}

	ginstance->dirty_list_element.remove_from_list();
}

static RD::FramebufferFormatID _get_color_framebuffer_format_for_pipeline(RD::DataFormat p_color_format, bool p_can_be_storage, RD::TextureSamples p_samples, RD::TextureSamples p_target_samples, bool p_vrs, bool p_resolve_depth, bool p_post_pass, bool p_hdr, uint32_t p_view_count) {
	const bool multisampling = p_samples > RD::TEXTURE_SAMPLES_1;
	RD::AttachmentFormat attachment;

	RD::AttachmentFormat unused_attachment;
	unused_attachment.usage_flags = RD::AttachmentFormat::UNUSED_ATTACHMENT;

	thread_local Vector<RD::AttachmentFormat> attachments;
	attachments.clear();

	// Color attachment.
	attachment.samples = p_samples;
	attachment.format = p_color_format;
	attachment.usage_flags = RenderSceneBuffersRD::get_color_usage_bits(false, multisampling, p_can_be_storage);
	attachments.push_back(attachment);

	// Depth attachment.
	attachment.samples = p_samples;
	attachment.format = RenderSceneBuffersRD::get_depth_format(false, multisampling, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(false, multisampling, p_can_be_storage);
	attachments.push_back(attachment);

	if (p_vrs) {
		// VRS attachment.
		attachment.samples = RD::TEXTURE_SAMPLES_1;
		attachment.format = RenderSceneBuffersRD::get_vrs_format();
		attachment.usage_flags = RenderSceneBuffersRD::get_vrs_usage_bits();
		attachments.push_back(attachment);
	}

	if (multisampling) {
		// Resolve attachment.
		attachment.samples = RD::TEXTURE_SAMPLES_1;
		attachment.format = p_color_format;
		attachment.usage_flags = RenderSceneBuffersRD::get_color_usage_bits(true, false, p_can_be_storage);
		attachments.push_back(attachment);
	}
	const int32_t resolve_attachment = attachments.size() - 1;
	if (multisampling && p_resolve_depth) {
		attachment.samples = RD::TEXTURE_SAMPLES_1;
		attachment.format = RenderSceneBuffersRD::get_depth_format(true, false, p_can_be_storage);
		attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(true, false, p_can_be_storage);
		attachments.push_back(attachment);
	}

	RD::FramebufferPass pass;
	thread_local Vector<RD::FramebufferPass> passes;
	passes.clear();
	pass.color_attachments.clear();
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;

	if (multisampling) {
		pass.resolve_attachments.push_back(resolve_attachment);
		if (p_resolve_depth) {
			pass.depth_resolve_attachment = attachments.size() - 1;
		}
	}

	passes.push_back(pass);

	if (p_post_pass) {
		attachment.format = RendererRD::TextureStorage::render_target_get_color_format(p_hdr, false);

		if (p_view_count > 1 || p_target_samples == RD::TEXTURE_SAMPLES_1) {
			attachment.samples = RD::TEXTURE_SAMPLES_1;
			attachment.usage_flags = RendererRD::TextureStorage::render_target_get_color_usage_bits(false);
		} else {
			attachment.samples = p_target_samples;
			attachment.usage_flags = RendererRD::TextureStorage::render_target_get_color_usage_bits(true);
		}

		attachments.push_back(attachment);

		RD::FramebufferPass blit_pass;
		blit_pass.input_attachments.push_back(multisampling ? resolve_attachment : 0);
		blit_pass.color_attachments.push_back(attachments.size() - 1);
		passes.push_back(blit_pass);
	}

	int32_t vrs_attachment = p_vrs ? 2 : -1;
	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, passes, p_view_count, vrs_attachment);
}

// The format of RenderBufferDataForwardMobile::get_depth_prepass_fb().
static RD::FramebufferFormatID _get_depth_prepass_framebuffer_format_for_pipeline(bool p_can_be_storage, RD::TextureSamples p_samples, uint32_t p_view_count) {
	const bool resolve_target = p_samples > RD::TEXTURE_SAMPLES_1; // With MSAA the one-sample depth is also what the opaque pass may resolve into.

	RD::AttachmentFormat attachment;
	thread_local Vector<RD::AttachmentFormat> attachments;
	attachments.clear();

	attachment.samples = RD::TEXTURE_SAMPLES_1;
	attachment.format = RenderSceneBuffersRD::get_depth_format(resolve_target, false, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(resolve_target, false, p_can_be_storage);
	attachments.push_back(attachment);

	RD::FramebufferPass pass;
	pass.depth_attachment = 0;

	thread_local Vector<RD::FramebufferPass> passes;
	passes.clear();
	passes.push_back(pass);
	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, passes, p_view_count);
}

// The format of RenderBufferDataForwardMobile::get_shade_once_fb().
static RD::FramebufferFormatID _get_shade_once_framebuffer_format_for_pipeline(const SceneShaderForwardMobile::ShaderData *p_shader) {
	Vector<RD::AttachmentFormat> attachments;
	RD::AttachmentFormat attachment;
	RD::FramebufferPass pass;
	attachment.usage_flags = SHADE_ONCE_USAGE;
	for (uint32_t i = 0; i < p_shader->shade_once_targets; i++) {
		attachment.format = _shade_once_format(p_shader, i);
		attachments.push_back(attachment);
		pass.color_attachments.push_back(i);
	}
	attachment.format = SHADE_ONCE_DEPTH_FORMAT;
	attachment.usage_flags = RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	attachments.push_back(attachment);
	pass.depth_attachment = p_shader->shade_once_targets;
	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, Vector<RD::FramebufferPass>({ pass }), 1);
}

// The format of RenderBufferDataForwardMobile::get_object_motion_fb().
static RD::FramebufferFormatID _get_object_motion_framebuffer_format_for_pipeline(bool p_can_be_storage) {
	Vector<RD::AttachmentFormat> attachments;
	RD::AttachmentFormat attachment;
	attachment.samples = RD::TEXTURE_SAMPLES_1;
	attachment.format = RenderSceneBuffersRD::get_velocity_format();
	attachment.usage_flags = RenderSceneBuffersRD::get_velocity_usage_bits(false, false, p_can_be_storage);
	attachments.push_back(attachment);

	attachment.format = RenderSceneBuffersRD::get_depth_format(false, false, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(false, false, p_can_be_storage);
	attachments.push_back(attachment);

	RD::FramebufferPass pass;
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;
	Vector<RD::FramebufferPass> passes;
	passes.push_back(pass);
	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, passes, 1);
}

// The format of RenderBufferDataForwardMobile::get_sss_fb().
static RD::FramebufferFormatID _get_sss_framebuffer_format_for_pipeline(bool p_can_be_storage, RD::TextureSamples p_samples, uint32_t p_view_count) {
	const bool multisampling = p_samples > RD::TEXTURE_SAMPLES_1;
	Vector<RD::AttachmentFormat> attachments;
	RD::AttachmentFormat attachment;
	attachment.samples = p_samples;
	attachment.format = SSS_DIFFUSE_FORMAT;
	attachment.usage_flags = multisampling ? SSS_DIFFUSE_MSAA_USAGE : SSS_DIFFUSE_USAGE;
	attachments.push_back(attachment);

	attachment.format = RenderSceneBuffersRD::get_depth_format(false, multisampling, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(false, multisampling, p_can_be_storage);
	attachments.push_back(attachment);

	RD::FramebufferPass pass;
	pass.color_attachments.push_back(0);
	pass.depth_attachment = 1;
	if (multisampling) {
		attachment.samples = RD::TEXTURE_SAMPLES_1;
		attachment.format = SSS_DIFFUSE_FORMAT;
		attachment.usage_flags = SSS_DIFFUSE_USAGE;
		attachments.push_back(attachment);
		pass.resolve_attachments.push_back(2);
	}
	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, Vector<RD::FramebufferPass>({ pass }), p_view_count);
}

static RD::FramebufferFormatID _get_reflection_probe_color_framebuffer_format_for_pipeline(bool p_storage) {
	RD::AttachmentFormat attachment;
	thread_local Vector<RD::AttachmentFormat> attachments;
	attachments.clear();

	attachment.format = RendererRD::LightStorage::get_reflection_probe_color_format();
	attachment.usage_flags = RendererRD::LightStorage::get_reflection_probe_color_usage_bits(p_storage);
	attachments.push_back(attachment);

	attachment.format = RendererRD::LightStorage::get_reflection_probe_depth_format();
	attachment.usage_flags = RendererRD::LightStorage::get_reflection_probe_depth_usage_bits();
	attachments.push_back(attachment);

	return RD::get_singleton()->framebuffer_format_create(attachments);
}

static RD::FramebufferFormatID _get_shadow_cubemap_framebuffer_format_for_pipeline() {
	thread_local LocalVector<RD::AttachmentFormat> attachments;
	attachments.clear();

	RD::AttachmentFormat attachment;
	attachment.format = RendererRD::LightStorage::get_cubemap_depth_format();
	attachment.usage_flags = RendererRD::LightStorage::get_cubemap_depth_usage_bits();
	attachments.push_back(attachment);

	return RD::get_singleton()->framebuffer_format_create(Vector<RD::AttachmentFormat>(attachments));
}

static RD::FramebufferFormatID _get_shadow_atlas_framebuffer_format_for_pipeline(bool p_use_16_bits) {
	thread_local LocalVector<RD::AttachmentFormat> attachments;
	attachments.clear();

	RD::AttachmentFormat attachment;
	attachment.format = RendererRD::LightStorage::get_shadow_atlas_depth_format(p_use_16_bits);
	attachment.usage_flags = RendererRD::LightStorage::get_shadow_atlas_depth_usage_bits();
	attachments.push_back(attachment);

	return RD::get_singleton()->framebuffer_format_create(Vector<RD::AttachmentFormat>(attachments));
}

// Set while pipelines nobody waits for are queued: with a low priority, so that the frames drawn meanwhile keep their workers.
static thread_local bool pipelines_compile_quietly = false;

void RenderForwardMobile::_mesh_compile_pipeline_for_surface(SceneShaderForwardMobile::ShaderData *p_shader, void *p_mesh_surface, bool p_instanced_surface, RSE::PipelineSource p_source, SceneShaderForwardMobile::ShaderData::PipelineKey &r_pipeline_key, Vector<ShaderPipelinePair> *r_pipeline_pairs) {
	if (disable_ubershaders) {
		return;
	}

	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	uint64_t input_mask = p_shader->get_vertex_input_mask(r_pipeline_key.version, true);
	bool emulate_point_size = p_shader->uses_point_size && scene_shader.emulate_point_size;
	r_pipeline_key.vertex_format_id = mesh_storage->mesh_surface_get_vertex_format(p_mesh_surface, input_mask, p_instanced_surface, r_pipeline_key.version == SceneShaderForwardMobile::SHADER_VERSION_MOTION_VECTORS, emulate_point_size);
	r_pipeline_key.ubershader = true;
	p_shader->pipeline_hash_map.compile_pipeline(r_pipeline_key, r_pipeline_key.hash(), p_source, !pipelines_compile_quietly);

	if (r_pipeline_pairs != nullptr) {
		r_pipeline_pairs->push_back({ p_shader, r_pipeline_key });
	}
}

void RenderForwardMobile::_mesh_compile_pipelines_for_surface(const SurfacePipelineData &p_surface, const GlobalPipelineData &p_global, RSE::PipelineSource p_source, Vector<ShaderPipelinePair> *r_pipeline_pairs) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	bool octmap_use_storage = !copy_effects->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);

	// Set the attributes common to all pipelines.
	SceneShaderForwardMobile::ShaderData::PipelineKey pipeline_key;
	pipeline_key.cull_mode = RD::POLYGON_CULL_DISABLED;
	pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface);
	pipeline_key.wireframe = false;

	const bool multiview_enabled = p_global.use_multiview && scene_shader.is_multiview_shader_group_enabled();
	const bool buffers_can_be_storage = _render_buffers_can_be_storage();

	// render_mode half_resolution: in its own pass, whatever the views draw with. The views' own pipelines come too: the
	// setting can change in play, and reflection probes and debug views use them anyway.
	const bool half_size = p_surface.shader->half_resolution;
	for (uint32_t view_count = 1; half_size && view_count <= (multiview_enabled ? 2u : 1u); view_count++) {
		pipeline_key.framebuffer_format_id = RendererRD::HalfSizeBlend::framebuffer_format(view_count);
		pipeline_key.version = view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS;
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		if (p_global.use_lightmaps && p_surface.can_use_lightmap) {
			pipeline_key.version = view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS;
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}
	}

	// Only the color passes the world's own views draw with (_pipeline_color_pass()).
	for (uint32_t i = 0; i < PIPELINE_SAMPLES_MAX * PIPELINE_COLOR_PASS_MAX; i++) {
		const RD::TextureSamples samples = RD::TextureSamples(i / PIPELINE_COLOR_PASS_MAX);
		const uint32_t color_pass = i % PIPELINE_COLOR_PASS_MAX;
		if ((p_global.color_passes[samples] & (uint64_t(1) << color_pass)) == 0) {
			continue;
		}
		const uint32_t post_pass = color_pass % PIPELINE_POST_PASS_MAX;
		const bool use_post_pass = post_pass != 0;
		const RD::TextureSamples target_samples = use_post_pass ? RD::TextureSamples(post_pass - 1) : RD::TEXTURE_SAMPLES_1;
		const PipelineTarget target = PipelineTarget((color_pass / PIPELINE_POST_PASS_MAX) % PIPELINE_TARGET_MAX);
		const PipelineVRS vrs = PipelineVRS(color_pass / PIPELINE_POST_PASS_MAX / PIPELINE_TARGET_MAX);
		const bool use_vrs = vrs == PIPELINE_VRS || vrs == PIPELINE_VRS_DEPTH_RESOLVE;
		const bool resolve_depth = vrs == PIPELINE_VRS_DEPTH_RESOLVE || vrs == PIPELINE_VRS_NONE_DEPTH_RESOLVE;
		const bool use_hdr = target == PIPELINE_TARGET_HDR;
		const RD::DataFormat buffers_color_format = use_hdr ? RD::DATA_FORMAT_R16G16B16A16_SFLOAT : (target == PIPELINE_TARGET_ALPHA ? _render_buffers_get_alpha_color_format() : _render_buffers_get_preferred_color_format());
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS;
		pipeline_key.framebuffer_format_id = _get_color_framebuffer_format_for_pipeline(buffers_color_format, buffers_can_be_storage, samples, target_samples, use_vrs, resolve_depth, use_post_pass, use_hdr, 1);
		const bool prepare_blend = half_size && !use_post_pass && half_size_blend && p_source == RSE::PIPELINE_SOURCE_SURFACE; // (On the render thread.)
		if (prepare_blend) {
			half_size_blend->prepare_blend(pipeline_key.framebuffer_format_id, 1);
		}
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

		if (p_global.use_lightmaps && p_surface.can_use_lightmap && !p_surface.shader->shade_once) {
			pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS;
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}

		if (p_surface.shader->shade_once_targets > 0 && samples == RD::TEXTURE_SAMPLES_1 && GLOBAL_GET_CACHED(bool, "rendering/shading/shade_once/enabled")) {
			pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS;
			pipeline_key.framebuffer_format_id = _get_shade_once_framebuffer_format_for_pipeline(p_surface.shader);
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}

		if (multiview_enabled) {
			// View count is assumed to be 2 as the configuration is dependent on the viewport. It's likely a safe assumption for stereo rendering.
			const uint32_t view_count = 2;
			pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS_MULTIVIEW;
			pipeline_key.framebuffer_format_id = _get_color_framebuffer_format_for_pipeline(buffers_color_format, buffers_can_be_storage, samples, target_samples, use_vrs, resolve_depth, use_post_pass, use_hdr, view_count);
			if (prepare_blend) {
				half_size_blend->prepare_blend(pipeline_key.framebuffer_format_id, view_count);
			}
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

			if (p_global.use_lightmaps && p_surface.can_use_lightmap && !p_surface.shader->shade_once) {
				pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS_MULTIVIEW;
				_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
			}
		}
	}

	for (uint32_t samples = 0; samples < PIPELINE_SAMPLES_MAX; samples++) {
		if ((p_global.use_sss & (1 << samples)) == 0 || !p_surface.uses_opaque || !p_surface.shader->uses_sss) {
			continue;
		}
		for (uint32_t view_count = 1; view_count <= (multiview_enabled ? 2u : 1u); view_count++) {
			pipeline_key.framebuffer_format_id = _get_sss_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(samples), view_count);
			pipeline_key.version = view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS;
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
			if (p_global.use_lightmaps && p_surface.can_use_lightmap && !p_surface.shader->shade_once) {
				pipeline_key.version = view_count > 1 ? SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS_MULTIVIEW : SceneShaderForwardMobile::SHADER_VERSION_LIGHTMAP_COLOR_PASS;
				_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
			}
		}
	}

	if (p_global.use_reflection_probes) {
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_COLOR_PASS;
		pipeline_key.framebuffer_format_id = _get_reflection_probe_color_framebuffer_format_for_pipeline(octmap_use_storage);
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	if (p_surface.color_only) {
		return;
	}

	if (p_global.use_material_bake && p_surface.shader->uses_bake_output && material_bake_framebuffer_format != RD::INVALID_ID) {
		// scenario_bake_material's bake pass (material_bake_prepare()): drawn with the surface's own shader and mesh.
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL;
		pipeline_key.framebuffer_format_id = material_bake_framebuffer_format;
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	for (uint32_t samples = 0; samples < PIPELINE_SAMPLES_MAX; samples++) {
		if ((p_global.use_depth_prepass & (1 << samples)) == 0 || !p_surface.uses_opaque) {
			continue;
		}
		// Drawn with the surface's own shader and mesh, unlike the shadow passes.
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS;
		pipeline_key.framebuffer_format_id = _get_depth_prepass_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(samples), 1);
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

		if (multiview_enabled) {
			pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_DEPTH_PASS_MULTIVIEW;
			pipeline_key.framebuffer_format_id = _get_depth_prepass_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(samples), 2);
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}
	}

	if (p_global.use_object_motion && p_surface.uses_opaque) {
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_MOTION_VECTORS;
		pipeline_key.framebuffer_format_id = _get_object_motion_framebuffer_format_for_pipeline(buffers_can_be_storage);
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	if (!p_surface.uses_depth) {
		return;
	}

	if (p_global.use_shadow_cubemaps) {
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS;
		pipeline_key.framebuffer_format_id = _get_shadow_cubemap_framebuffer_format_for_pipeline();
		_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	const uint32_t use_16_bits_start = p_global.use_32_bit_shadows ? 0 : 1;
	const uint32_t use_16_bits_iterations = p_global.use_16_bit_shadows ? 2 : 1;
	for (uint32_t use_16_bits = use_16_bits_start; use_16_bits < use_16_bits_iterations; use_16_bits++) {
		pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS;
		pipeline_key.framebuffer_format_id = _get_shadow_atlas_framebuffer_format_for_pipeline(use_16_bits);
		_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

		if (p_global.use_shadow_dual_paraboloid) {
			pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS_DP;
			_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}

		if (multiview_enabled) {
			pipeline_key.version = SceneShaderForwardMobile::SHADER_VERSION_SHADOW_PASS_MULTIVIEW;
			_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}
	}
}

RenderForwardMobile::SurfacePipelineData RenderForwardMobile::_surface_pipeline_data(const GeometryInstanceSurfaceDataCache *p_surface_cache) const {
	bool uses_alpha_pass = (p_surface_cache->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA) != 0;
	SurfacePipelineData surface;
	surface.mesh_surface = p_surface_cache->surface;
	surface.mesh_surface_shadow = p_surface_cache->surface_shadow;
	surface.shader = p_surface_cache->shader;
	surface.shader_shadow = p_surface_cache->shader_shadow;
	surface.instanced = p_surface_cache->owner->mesh_instance.is_valid();
	surface.uses_opaque = !uses_alpha_pass;
	surface.uses_transparent = uses_alpha_pass;
	surface.uses_depth = (p_surface_cache->flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE | GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW)) != 0;
	surface.can_use_lightmap = p_surface_cache->owner->lightmap_instance.is_valid() || p_surface_cache->owner->lightmap_sh;
	return surface;
}

void RenderForwardMobile::_mesh_generate_all_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global) {
	SurfacePipelineData surface = _surface_pipeline_data(p_surface_cache);
	_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
}

void RenderForwardMobile::_mesh_generate_replacement_pipelines(const GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global, SceneShaderForwardMobile::ShaderData *p_from, SceneShaderForwardMobile::ShaderData *p_to) {
	SurfacePipelineData surface = _surface_pipeline_data(p_surface_cache);
	if (surface.shader == p_from) {
		surface.shader = p_to;
	}
	if (surface.shader_shadow == p_from) {
		surface.shader_shadow = p_to;
	}
	_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
	if (p_surface_cache->color_material) {
		surface.shader = p_surface_cache->color_material->shader_data;
		surface.color_only = true;
		surface.uses_depth = false;
		_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
	}
}

// A shader may take a drawn one's place once everything drawn with the old one has its pipelines for the new one:
// those its surfaces are precompiled with, and those the old one was drawn with (the specialised ones, or the first
// frames after the switch would draw with the slower ubershader). Until then the old one stays on screen, as Unreal
// keeps a primitive's old proxy while the pipelines of its new material precache.
bool RenderForwardMobile::_shader_replacement_ready(RID p_shader, RID p_replaced_shader) {
	using ShaderData = SceneShaderForwardMobile::ShaderData;
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::MaterialStorage::ShaderType from_type = RendererRD::MaterialStorage::SHADER_TYPE_MAX;
	RendererRD::MaterialStorage::ShaderData *from_data = material_storage->shader_get_data(p_replaced_shader, &from_type);
	RendererRD::MaterialStorage::ShaderType to_type = RendererRD::MaterialStorage::SHADER_TYPE_MAX;
	RendererRD::MaterialStorage::ShaderData *to_data = material_storage->shader_get_data(p_shader, &to_type);
	if (!to_data) {
		return true;
	}
	// The new one first, whatever became of the old one: "ready" also says that freeing it waits for nothing.
	const Pair<ShaderRD *, RID> compiled = to_data->get_native_shader_and_version();
	if (compiled.first && compiled.second.is_valid() && !compiled.first->version_is_compile_finished(compiled.second)) {
		return false;
	}
	if (to_type != RendererRD::MaterialStorage::SHADER_TYPE_3D) {
		return true; // Skies, fog and particles hold no pipelines per surface.
	}
	ShaderData *to = static_cast<ShaderData *>(to_data);
	if (to->pipeline_hash_map.is_compiling()) {
		return false;
	}
	if (!from_data || from_type != RendererRD::MaterialStorage::SHADER_TYPE_3D) {
		return true; // Nothing to stand in for: freed meanwhile, or the new one isn't wanted any more.
	}
	ShaderData *from = static_cast<ShaderData *>(from_data);
	if (from == to || from->version.is_null() || to->version.is_null()) {
		return true;
	}
	if (!scene_shader.shader.version_is_compile_finished(from->version)) {
		return false;
	}
	if (!from->is_valid() || !to->is_valid()) {
		return true; // It failed to compile and said so: nothing will get better by waiting.
	}
	// The old one's too: freeing it waits for them.
	if (from->pipeline_hash_map.is_compiling()) {
		return false;
	}

	LocalVector<ShaderData::PipelineKey> keys;
	from->pipeline_hash_map.get_submitted_keys(keys);
	for (const ShaderData::PipelineKey &key : keys) {
		// A vertex format follows the inputs the shader reads: with other inputs, the surfaces below work out theirs.
		if (key.vertex_format_id != RD::INVALID_ID && from->get_vertex_input_mask(key.version, key.ubershader) != to->get_vertex_input_mask(key.version, key.ubershader)) {
			continue;
		}
		to->pipeline_hash_map.compile_pipeline(key, key.hash(), RSE::PIPELINE_SOURCE_SURFACE, false);
	}
	for (SelfList<GeometryInstanceSurfaceDataCache> *element = geometry_surface_compilation_all_list.first(); element; element = element->next()) {
		const GeometryInstanceSurfaceDataCache *surface_cache = element->self();
		if (surface_cache->shader == from || surface_cache->shader_shadow == from) {
			_mesh_generate_replacement_pipelines(surface_cache, _pipeline_data_for(surface_cache->owner->scenario), from, to);
		}
	}
	return !to->pipeline_hash_map.is_compiling();
}

// The same for a mesh that is not on screen yet: a shader first drawn when something comes into play has nothing
// older to stand in for it, so its owner holds the thing back until this says yes.
bool RenderForwardMobile::_shader_ready_for_mesh(RID p_shader, RID p_mesh, bool p_traced) {
	RendererRD::MaterialStorage::ShaderType type = RendererRD::MaterialStorage::SHADER_TYPE_MAX;
	RendererRD::MaterialStorage::ShaderData *data = RendererRD::MaterialStorage::get_singleton()->shader_get_data(p_shader, &type);
	if (!data) {
		return true;
	}
	const Pair<ShaderRD *, RID> compiled = data->get_native_shader_and_version();
	if (compiled.first && compiled.second.is_valid() && !compiled.first->version_is_compile_finished(compiled.second)) {
		return false;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	SceneShaderForwardMobile::ShaderData *shader = type == RendererRD::MaterialStorage::SHADER_TYPE_3D ? static_cast<SceneShaderForwardMobile::ShaderData *>(data) : nullptr;
	if (shader && shader->pipeline_hash_map.is_compiling()) {
		return false; // Even if the mesh is gone: freeing the shader waits for them.
	}
	if (!shader || shader->version.is_null() || !shader->is_valid() || !mesh_storage->owns_mesh(p_mesh)) {
		return true;
	}
	const uint32_t surface_count = mesh_storage->mesh_get_surface_count(p_mesh);
	for (uint32_t i = 0; i < surface_count; i++) {
		_mesh_generate_surface_pipelines(p_mesh, i, shader); // Skips those asked for before.
	}
	return !shader->pipeline_hash_map.is_compiling();
}

void RenderForwardMobile::geometry_instances_prepare(bool p_undrawn_only) {
	if (!p_undrawn_only || !dirty_geometry_instances_updated) {
		_update_dirty_geometry_instances();
	}
	if (p_undrawn_only) {
		dirty_geometry_instances_updated = false;
	}
}

void RenderForwardMobile::_update_dirty_geometry_instances() {
	dirty_geometry_instances_updated = true;
	while (geometry_instance_dirty_list.first()) {
		_geometry_instance_update(geometry_instance_dirty_list.first()->self());
	}

	_update_dirty_geometry_pipelines();
}

// Whether meshes that nothing has drawn yet should expect a view like this one. A small view may have the screen's format
// and other samples (a map, a portrait), so a change of samples counts only from the frame's largest view.
// (An off-screen view larger than the screen is taken for it: what loads meanwhile then waits for its first draw.)
bool RenderForwardMobile::_draws_as_root(PipelineTarget p_target, RD::TextureSamples p_samples, const Size2i &p_size) {
	if (p_target != root_pipeline_target) {
		return false;
	}
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (root_pipeline_frame != frame) {
		root_pipeline_frame = frame;
		root_pipeline_pixels_before = root_pipeline_pixels;
		root_pipeline_pixels = 0;
	}
	const int64_t pixels = int64_t(p_size.x) * p_size.y;
	const bool largest = pixels >= root_pipeline_pixels && pixels >= root_pipeline_pixels_before / 2;
	root_pipeline_pixels = MAX(root_pipeline_pixels, pixels);
	return largest || (root_pipeline_data_drawn && p_samples == root_pipeline_samples);
}

RenderForwardMobile::GlobalPipelineData RenderForwardMobile::_pipeline_data_for(RID p_scenario) const {
	GlobalPipelineData data = global_pipeline_data_required;
	const WorldPipelineData *world = p_scenario.is_valid() ? world_pipeline_data.getptr(p_scenario) : nullptr;
	if (world) {
		data.add(world->required);
	}
	// No view has drawn it yet, at most a reflection probe. (A world that holds nothing at all is having its first view
	// drawn right now, which adds its needs before it draws.)
	if (!data.has_color_passes() && (world == nullptr || world->required.use_reflection_probes)) {
		data.add(root_pipeline_data);
	}
	return data;
}

void RenderForwardMobile::scenario_freed(RID p_scenario) {
	world_pipeline_data.erase(p_scenario);
}

void RenderForwardMobile::GeometryInstanceForwardMobile::set_scenario(RID p_scenario) {
	if (scenario == p_scenario) {
		return;
	}
	scenario = p_scenario;
	if (p_scenario.is_null()) {
		return;
	}
#if PRELOAD_PIPELINES_ON_SURFACE_CACHE_CONSTRUCTION
	RenderForwardMobile *renderer = RenderForwardMobile::get_singleton();
	for (GeometryInstanceSurfaceDataCache *surf = surface_caches; surf != nullptr; surf = surf->next) {
		if (!surf->compilation_dirty_element.in_list()) {
			renderer->geometry_surface_compilation_dirty_list.add(&surf->compilation_dirty_element);
		}
	}
#endif
}

void RenderForwardMobile::_update_dirty_geometry_pipelines() {
	const bool every_world = global_pipeline_data_required != global_pipeline_data_compiled;
	WorldPipelineData *world = world_pipeline_data.getptr(render_scenario);
	if (every_world || (world && world->required != world->compiled)) {
		// Go through the surfaces of the world (or of every world) and compile their pipelines again.
		for (SelfList<GeometryInstanceSurfaceDataCache> *list = geometry_surface_compilation_all_list.first(); list != nullptr; list = list->next()) {
			GeometryInstanceSurfaceDataCache *surface_cache = list->self();
			if (!every_world && surface_cache->owner->scenario != render_scenario) {
				continue;
			}
			_mesh_generate_all_pipelines_for_surface_cache(surface_cache, _pipeline_data_for(surface_cache->owner->scenario));

			if (surface_cache->compilation_dirty_element.in_list()) {
				// Remove any elements from the dirty list as they don't need to be processed again.
				geometry_surface_compilation_dirty_list.remove(&surface_cache->compilation_dirty_element);
			}
		}

		global_pipeline_data_compiled = global_pipeline_data_required;
		if (every_world) {
			for (KeyValue<RID, WorldPipelineData> &E : world_pipeline_data) {
				E.value.compiled = E.value.required;
			}
		} else {
			world->compiled = world->required;
		}
	}

	// Compile pipelines for the dirty list.
	while (geometry_surface_compilation_dirty_list.first() != nullptr) {
		GeometryInstanceSurfaceDataCache *surface_cache = geometry_surface_compilation_dirty_list.first()->self();
		_mesh_generate_all_pipelines_for_surface_cache(surface_cache, _pipeline_data_for(surface_cache->owner->scenario));
		surface_cache->compilation_dirty_element.remove_from_list();
	}
}

bool RenderForwardMobile::_view_pipelines_ready(const GlobalPipelineData &p_needs, WorldPipelineData &r_world, uint64_t &r_visible_ready_usec) {
	const bool first = !r_world.required.has_all(p_needs);
	if (first) {
		if (p_needs.use_depth_prepass) {
			scene_shader.enable_depth_shader_group();
		}
		if (p_needs.use_object_motion) {
			scene_shader.enable_motion_shader_group();
		}
		r_visible_ready_usec = 0;
	}

	// What the view draws, first in the queue.
	pipelines_compile_quietly = true;
	bool ready = true;
	thread_local Vector<ShaderPipelinePair> pairs;
	for (int list = RENDER_LIST_OPAQUE; list <= RENDER_LIST_ALPHA && (ready || first); list++) {
		for (const GeometryInstanceSurfaceDataCache *surface_cache : render_list[list].elements) {
			pairs.clear();
			SurfacePipelineData surface = _surface_pipeline_data(surface_cache);
			surface.uses_depth = false; // Its shadows are drawn as before.
			_mesh_compile_pipelines_for_surface(surface, p_needs, RSE::PIPELINE_SOURCE_SURFACE, &pairs);
			if (surface_cache->color_material) {
				surface.shader = surface_cache->color_material->shader_data;
				surface.color_only = true;
				_mesh_compile_pipelines_for_surface(surface, p_needs, RSE::PIPELINE_SOURCE_SURFACE, &pairs);
			}
			for (const ShaderPipelinePair &pair : pairs) {
				ready = ready && pair.first->pipeline_hash_map.is_pipeline_settled(pair.second.hash());
			}
			if (!ready && !first) {
				break;
			}
		}
	}
	// Then the rest of its world, which a turn of the camera may show.
	if (first) {
		r_world.required.add(p_needs);
		_update_dirty_geometry_pipelines();
	}
	pipelines_compile_quietly = false;

	if (!ready) {
		r_visible_ready_usec = 0;
		return false;
	}
	// Waited for as well, but not for long: in a world that streams in, something always compiles.
	constexpr uint64_t REST_USEC = 3000000;
	const uint64_t now = OS::get_singleton()->get_ticks_usec();
	if (r_visible_ready_usec == 0) {
		r_visible_ready_usec = now;
	}
	if (pipeline_hash_map_rd_compilations_in_flight.get() > 0 && now - r_visible_ready_usec < REST_USEC) {
		return false;
	}
	r_visible_ready_usec = 0;
	return true;
}

void RenderForwardMobile::_geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker) {
	switch (p_notification) {
		case Dependency::DEPENDENCY_CHANGED_MATERIAL:
		case Dependency::DEPENDENCY_CHANGED_MESH:
		case Dependency::DEPENDENCY_CHANGED_PARTICLES:
		case Dependency::DEPENDENCY_CHANGED_PARTICLES_INSTANCES:
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH:
		case Dependency::DEPENDENCY_CHANGED_SKELETON_DATA: {
			static_cast<RenderGeometryInstance *>(p_tracker->userdata)->_mark_dirty();
			static_cast<GeometryInstanceForwardMobile *>(p_tracker->userdata)->data->dirty_dependencies = true;
		} break;
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH_STATE: {
			GeometryInstanceForwardMobile *ginstance = static_cast<GeometryInstanceForwardMobile *>(p_tracker->userdata);
			if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
				ginstance->update_multimesh_uniform_set();
			}
		} break;
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH_VISIBLE_INSTANCES: {
			GeometryInstanceForwardMobile *ginstance = static_cast<GeometryInstanceForwardMobile *>(p_tracker->userdata);
			if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
				ginstance->instance_count = RendererRD::MeshStorage::get_singleton()->multimesh_get_instances_to_draw(ginstance->data->base);
			}
		} break;
		default: {
			//rest of notifications of no interest
		} break;
	}
}
void RenderForwardMobile::_geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker) {
	static_cast<RenderGeometryInstance *>(p_tracker->userdata)->_mark_dirty();
	static_cast<GeometryInstanceForwardMobile *>(p_tracker->userdata)->data->dirty_dependencies = true;
}

/* misc */

bool RenderForwardMobile::is_dynamic_gi_supported() const {
	return false;
}

bool RenderForwardMobile::is_sdfgi_supported() const {
	return sdfgi_supported;
}

bool RenderForwardMobile::is_volumetric_supported() const {
	return volumetric_fog_supported;
}

uint32_t RenderForwardMobile::get_max_elements() const {
	return 256;
}

RenderForwardMobile *RenderForwardMobile::singleton = nullptr;

void RenderForwardMobile::GeometryInstanceForwardMobile::set_assembly_part(RID p_part_multimesh) {
	if (assembly_part == p_part_multimesh) {
		return;
	}
	assembly_part = p_part_multimesh;
	data->dirty_dependencies = true;
	_mark_dirty();
}

void RenderForwardMobile::GeometryInstanceForwardMobile::set_assembly_single_owner(bool p_enable) {
	if (assembly_single_owner == p_enable) {
		return;
	}
	assembly_single_owner = p_enable;
	_mark_dirty();
}

void RenderForwardMobile::_update_shader_quality_settings() {
	SceneShaderForwardMobile::ShaderSpecialization specialization = {};
	specialization.soft_shadow_samples = soft_shadow_samples_get();
	specialization.penumbra_shadow_samples = penumbra_shadow_samples_get();
	specialization.directional_soft_shadow_samples = directional_soft_shadow_samples_get();
	specialization.directional_penumbra_shadow_samples = directional_penumbra_shadow_samples_get();
	specialization.decal_use_mipmaps =
			decals_get_filter() == RSE::DECAL_FILTER_NEAREST_MIPMAPS ||
			decals_get_filter() == RSE::DECAL_FILTER_LINEAR_MIPMAPS ||
			decals_get_filter() == RSE::DECAL_FILTER_NEAREST_MIPMAPS_ANISOTROPIC ||
			decals_get_filter() == RSE::DECAL_FILTER_LINEAR_MIPMAPS_ANISOTROPIC;

	specialization.projector_use_mipmaps =
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_NEAREST_MIPMAPS ||
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS ||
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_NEAREST_MIPMAPS_ANISOTROPIC ||
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS_ANISOTROPIC;

	specialization.use_lightmap_bicubic_filter = lightmap_filter_bicubic_get();
	specialization.use_material_debanding = material_use_debanding_get();
	specialization.luminance_multiplier = _render_buffers_get_preferred_color_format() == RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32 ? 2.0f : 1.0f;
	specialization.float_color_dither = _render_buffers_get_preferred_color_format() == RD::DATA_FORMAT_B10G11R11_UFLOAT_PACK32;
	scene_shader.set_default_specialization(specialization);

	base_uniforms_changed(); //also need this
}

RenderForwardMobile::RenderForwardMobile() {
	singleton = this;

	disable_ubershaders = RD::get_singleton()->get_driver_workarounds().disable_ubershaders;
	if (disable_ubershaders) {
		print_verbose("Ubershaders: Disabled");
	} else {
		print_verbose("Ubershaders: Enabled");
	}

	color_format = _choose_color_format();
	sss_settings.quality = RSE::SubSurfaceScatteringQuality(int(GLOBAL_GET("rendering/environment/subsurface_scattering/subsurface_scattering_quality")));
	sss_settings.scale = GLOBAL_GET("rendering/environment/subsurface_scattering/subsurface_scattering_scale");
	sss_settings.depth_scale = GLOBAL_GET("rendering/environment/subsurface_scattering/subsurface_scattering_depth_scale");
	sky.set_texture_format(_render_buffers_get_map_color_format());

	String defines;

	if (_render_buffers_get_map_color_format() == RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32) {
		defines += "\n#define LIGHT_MAPS_10_BIT\n";
	}

	defines += get_setting_defines();
	defines += "\n#define SDFGI_OCT_SIZE " + itos(gi.sdfgi_get_lightprobe_octahedron_size()) + "\n";
	defines += "\n#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS " + itos(MAX_DIRECTIONAL_LIGHTS) + "\n";
	if (!(RD::get_singleton()->limit_get(RD::LIMIT_SUBGROUP_OPERATIONS) & RD::SUBGROUP_ARITHMETIC_BIT) || !(RD::get_singleton()->limit_get(RD::LIMIT_SUBGROUP_IN_SHADERS) & RD::SHADER_STAGE_FRAGMENT_BIT)) {
		defines += ShaderRD::device_define("NO_SUBGROUP_ARITHMETIC"); // Apple A13 and older, and MoltenVK on Intel Macs.
	}

	// The shader's own storage buffers a stage: 11, the instance state's one more, page feedback's another. Phones with
	// Vulkan 1.0 drivers (Adreno 5xx, Mali-T8xx) allow 4: there every vertex() works its values out itself, as with
	// rendering/gpu_driven/instance_state off.
	const uint64_t max_storage_buffers = RD::get_singleton()->limit_get(RD::LIMIT_MAX_STORAGE_BUFFERS_PER_SHADER_STAGE);
	const bool instance_state = max_storage_buffers >= 12;
	if (instance_state) {
		scene_shader.instance_state_pass.initialize(SceneShaderForwardMobile::_instance_state_material);
		defines += "\n#define INSTANCE_STATE_SUPPORTED\n";
	} else {
		print_verbose(vformat("Instance state is off: it needs 12 storage buffers per shader stage, this GPU allows %d.", max_storage_buffers));
	}

	// Mesh parts under MultiMesh records (docs/ideas/plant-assemblies.md): their records are one more in the vertex stage,
	// which page feedback's is not.
	assembly_parts = max_storage_buffers >= 13;
	if (assembly_parts) {
		defines += "\n#define ASSEMBLY_PARTS_SUPPORTED\n";
	} else {
		print_verbose(vformat("Mesh parts under MultiMeshes are not drawn: they need 13 storage buffers per shader stage, this GPU allows %d.", max_storage_buffers));
	}

	// Page feedback needs buffer writes in the fragment stage too.
	if (RD::get_singleton()->has_feature(RD::SUPPORTS_FRAGMENT_PIPELINE_STORES) && max_storage_buffers >= 13) {
		page_feedback = memnew(PageFeedbackRD(PageFeedbackRD::TURNS));
		defines += "\n#define PAGE_FEEDBACK_SUPPORTED\n";
	}

	{
		//lightmaps
		scene_state.max_lightmaps = MAX_LIGHTMAPS;
		defines += "\n#define MAX_LIGHTMAP_TEXTURES " + itos(scene_state.max_lightmaps) + "\n";
		defines += "\n#define SHADE_ONCE_MAX_TARGETS " + itos(ShaderCompiler::SHADE_ONCE_MAX_TARGETS) + "\n";
		defines += "\n#define MAX_LIGHTMAPS " + itos(scene_state.max_lightmaps) + "\n";

		scene_state.lightmap_buffer = RD::get_singleton()->storage_buffer_create(sizeof(LightmapData) * scene_state.max_lightmaps);
		RD::get_singleton()->set_resource_name(scene_state.lightmap_buffer, "Lightmaps");
	}
	{
		//captures
		scene_state.max_lightmap_captures = 2048;
		scene_state.lightmap_captures = memnew_arr(LightmapCaptureData, scene_state.max_lightmap_captures);
		scene_state.lightmap_capture_buffer = RD::get_singleton()->storage_buffer_create(sizeof(LightmapCaptureData) * scene_state.max_lightmap_captures);
		RD::get_singleton()->set_resource_name(scene_state.lightmap_capture_buffer, "Lightmap captures");
	}
	{
		defines += "\n#define MATERIAL_UNIFORM_SET " + itos(MATERIAL_UNIFORM_SET) + "\n";
	}
#ifdef REAL_T_IS_DOUBLE
	{
		defines += "\n#define USE_DOUBLE_PRECISION \n";
	}
#endif

	scene_shader.init(defines);

	volumetric_fog_supported = GLOBAL_GET("rendering/environment/volumetric_fog/mobile/enabled");
	if (volumetric_fog_supported && !RD::get_singleton()->texture_is_format_supported_for_usage(RD::DATA_FORMAT_R16G16B16A16_SFLOAT, RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT)) {
		// The froxel volumes are RGBA16F storage images, sampled by the scene and sky shaders (RendererRD::Fog); the
		// density atomics fall back to storage buffers on their own (docs/ideas/mobile-volumetric-fog.md).
		WARN_PRINT("Volumetric fog on the Mobile renderer needs RGBA16F storage images, which this device lacks: the fog stays off (rendering/environment/volumetric_fog/mobile/enabled).");
		volumetric_fog_supported = false;
	}
	if (volumetric_fog_supported) {
		fog_cluster_shared = memnew(ClusterBuilderSharedDataRD);
	}
	sdfgi_supported = GLOBAL_GET("rendering/global_illumination/sdfgi/mobile/enabled");

	_update_shader_quality_settings();
	_update_global_pipeline_data_requirements_from_project();

	// Only update these from the project setting at init time.
	const bool root_hdr_render_target = GLOBAL_GET("rendering/viewport/hdr_2d");
	root_pipeline_target = root_hdr_render_target ? PIPELINE_TARGET_HDR : PIPELINE_TARGET_LDR;
	root_pipeline_samples = RenderSceneBuffersRD::msaa_to_samples(RSE::ViewportMSAA(int(GLOBAL_GET("rendering/anti_aliasing/quality/msaa_3d"))));
	// Its rate image, as RenderSceneBuffersRD::configure() will give it one (the editor's root draws no 3D of its own).
	const RSE::ViewportVRSMode root_vrs_mode = Engine::get_singleton()->is_editor_hint() ? RSE::VIEWPORT_VRS_DISABLED : RSE::ViewportVRSMode(int(GLOBAL_GET("rendering/vrs/mode")));
	PipelineVRS root_pipeline_vrs = PIPELINE_VRS_NONE;
	if (root_vrs_mode == RSE::VIEWPORT_VRS_ADAPTIVE) {
		if (is_vrs_supported() && RendererRD::VRS::is_adaptive_supported()) {
			const bool resolves_depth = root_pipeline_samples != RD::TEXTURE_SAMPLES_1 && RD::get_singleton()->has_feature(RD::SUPPORTS_FRAMEBUFFER_DEPTH_RESOLVE);
			root_pipeline_vrs = resolves_depth ? PIPELINE_VRS_DEPTH_RESOLVE : PIPELINE_VRS;
		}
	} else if (root_vrs_mode != RSE::VIEWPORT_VRS_DISABLED && is_vrs_supported()) {
		root_pipeline_vrs = PIPELINE_VRS;
	}
	const RD::TextureSamples root_target_samples = RenderSceneBuffersRD::msaa_to_samples(RSE::ViewportMSAA(int(GLOBAL_GET("rendering/anti_aliasing/quality/msaa_2d"))));
	root_pipeline_data.color_passes[root_pipeline_samples] = _pipeline_color_pass(true, root_target_samples, root_pipeline_target, root_pipeline_vrs);

	_mm_cull_init();
	// Heavy meshes in a fixed budget (docs/ideas/mobile-mesh-streaming.md). The editor edits and bakes them whole.
	RendererRD::MeshStorage::get_singleton()->set_mesh_levels_enabled(GLOBAL_GET("rendering/streaming/mesh_levels") && !Engine::get_singleton()->is_editor_hint());
	// Clusters are built as a mesh is made, so for the whole launch or not at all.
	if (GLOBAL_GET("rendering/gpu_driven/cluster_culling_mobile")) {
		cluster_compact = memnew(ClusterCompactRD);
		RendererRD::MeshStorage::get_singleton()->set_cluster_builds_enabled(true, true);
	}
}

RenderForwardMobile::~RenderForwardMobile() {
	RSG::light_storage->directional_shadow_atlas_set_size(0);
	if (gsr2) {
		memdelete(gsr2);
	}
#ifdef METAL_MFXTEMPORAL_ENABLED
	if (mfx_temporal_effect) {
		memdelete(mfx_temporal_effect);
	}
#endif
	_mm_cull_free();
	if (cluster_compact) {
		memdelete(cluster_compact);
	}

	if (page_feedback) {
		memdelete(page_feedback);
		page_feedback = nullptr;
	}

	if (sdfgi_region_ubo.is_valid()) {
		RD::get_singleton()->free_rid(sdfgi_region_ubo);
	}
	if (sdfgi_empty_ubo.is_valid()) {
		RD::get_singleton()->free_rid(sdfgi_empty_ubo);
	}
	for (const KeyValue<Size2i, RID> &E : sdfgi_framebuffer_size_cache) {
		RD::get_singleton()->free_rid(E.value);
	}

	if (fog_cluster_shared) {
		memdelete(fog_cluster_shared);
		fog_cluster_shared = nullptr;
	}

	if (ss_effects) {
		memdelete(ss_effects);
		ss_effects = nullptr;
	}
	if (screen_space_shadows) {
		memdelete(screen_space_shadows);
		screen_space_shadows = nullptr;
	}
	if (half_size_blend) {
		memdelete(half_size_blend);
		half_size_blend = nullptr;
	}

	if (ltc.lut1_texture.is_valid()) {
		RS::get_singleton()->free_rid(ltc.lut1_texture);
	}
	if (ltc.lut2_texture.is_valid()) {
		RS::get_singleton()->free_rid(ltc.lut2_texture);
	}

	{
		scene_state.uniform_buffers.uninit();
		for (uint32_t i = 0; i < RENDER_LIST_MAX; i++) {
			scene_state.instance_buffer[i].uninit();
		}
		RD::get_singleton()->free_rid(scene_state.lightmap_buffer);
		RD::get_singleton()->free_rid(scene_state.lightmap_capture_buffer);
		memdelete_arr(scene_state.lightmap_captures);
	}
}
