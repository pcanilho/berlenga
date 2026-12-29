/**************************************************************************/
/*  render_forward_clustered.cpp                                          */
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

#include "render_forward_clustered.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/frame_cpu_stats.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/camera_cutout_reach.h"
#include "servers/rendering/renderer_rd/environment/fog.h"
#include "servers/rendering/renderer_rd/forward_clustered/scene_shader_raytracing.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_default.h"
#include "servers/rendering/storage/cluster_order.h"
#include "servers/rendering/storage/ltc_lut.gen.h"

// BERLENGA_MESH_STATS=N: every N frames, mesh path draws, task workgroups and (copy, meshlet) pairs since the last line
// (device-independent: lane use = pairs / (groups x 32)), and draws the vertex path kept as uncullable.
static SafeNumeric<uint64_t> mesh_stat_draws;
static SafeNumeric<uint64_t> mesh_stat_groups;
static SafeNumeric<uint64_t> mesh_stat_pairs;
static SafeNumeric<uint64_t> mesh_stat_uncullable;
static SafeNumeric<uint64_t> mesh_stat_groups_per_copy; // What one workgroup row per copy (before 8 Dec) launched.
static SafeNumeric<uint64_t> mesh_stat_page_draws; // Draws from streamed pages (step 4).
static SafeNumeric<uint64_t> mesh_stat_released_skips; // Draws skipped: buffers released, no page draw (step 5c).
static uint64_t mesh_stat_take(SafeNumeric<uint64_t> &r_counter) {
	const uint64_t value = r_counter.get();
	r_counter.sub(value);
	return value;
}

#include "modules/modules_enabled.gen.h"

#ifdef MODULE_TEXTURE_STREAMING_ENABLED
#include "modules/texture_streaming/texture_streaming.h"
#endif

// On a CPU Vulkan device (lavapipe: the cloud's headless benches and tests) no ubershaders: each draw waits for its
// specialised pipeline instead. The ubershader exists to hide a GPU driver's compile stall, which there is no GPU to
// hide; on lavapipe each one cost seconds to tens of seconds and the driver kept 1-3 GB of memory per large material
// (four compiled at once, one per worker thread, took a landscape still past the cloud's 15 GB). The picture is the
// same: the specialised pipeline is what the ubershader stands in for.
// PIPELINE_CPU_UBERSHADERS=1 in the environment keeps them on a CPU device, as on a GPU: with PIPELINE_STALL_LOG it
// finds the draws whose pipelines were not precompiled (docs/ideas/pipeline-precompilation.md), on small scenes.
// LOD levels one culled draw sorts its records into (step 3b); records past the last band draw at its LOD.
static constexpr uint64_t MM_CULL_MAX_BUFFER_BYTES = uint64_t(1) << 30; // Per MultiMesh cull buffer (_mm_cull_begin()).

// The depth prepass's triangle IDs (DEPTH_FB_VISIBILITY): their texture, and the pipelines compiled before it exists.
static constexpr RD::DataFormat VISIBILITY_IDS_FORMAT = RD::DATA_FORMAT_R32G32_UINT;
static constexpr uint32_t VISIBILITY_IDS_USAGE = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;

static bool _shader_may_discard(const RendererSceneRenderImplementation::SceneShaderForwardClustered::ShaderData *p_shader) {
	return p_shader->uses_alpha_clip || p_shader->uses_alpha || p_shader->uses_alpha_antialiasing || p_shader->uses_discard;
}

// Whether a reflection probe's faces are small enough to draw without a depth prepass.
static bool _reflection_probe_draws_own_depth(int p_face_size) {
	return p_face_size <= GLOBAL_GET_CACHED(int, "rendering/reflections/reflection_probes/no_depth_prepass_max_size");
}

static bool _ubershaders_skipped() {
	static const bool skip = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU && !OS::get_singleton()->has_environment("PIPELINE_CPU_UBERSHADERS");
	return skip;
}

// PIPELINE_STALL_LOG=1 in the environment: one line for each draw that waited for its pipeline (a pipeline nothing
// precompiled, or one still compiling), with its pass, flags and shader, to find the hitches precompilation misses.
static bool _pipeline_stall_log() {
	static const bool log = OS::get_singleton()->has_environment("PIPELINE_STALL_LOG");
	return log;
}

// Meshlet surfaces go through the mesh shading variant (task-shader culling): the device has task and
// mesh stages big enough for 64-vertex, 124-triangle meshlets and the meshlets were built. Not on a CPU device unless
// asked (lavapipe emulates the stages: its shadow pass took 4x as long), so the cloud benches keep their timings.
static bool _mesh_shadows_supported() {
	static const bool supported = []() {
		if (RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU && !bool(GLOBAL_GET("rendering/mesh_shading/cpu_devices"))) {
			return false;
		}
		RendererRD::MeshStorage *ms = RendererRD::MeshStorage::get_singleton();
		const RDD::MeshShaderCapabilities &caps = RD::get_singleton()->get_mesh_shader_capabilities();
		return ms->meshlets_is_enabled() && caps.supported && caps.task_supported && caps.max_output_vertices >= 64 && caps.max_output_primitives >= 124 && caps.max_task_payload_size >= 132 && caps.max_task_work_group_invocations >= 32 && caps.max_mesh_work_group_invocations >= 32 && RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS);
	}();
	return supported;
}

using namespace RendererSceneRenderImplementation;

static RD::FramebufferFormatID _get_color_framebuffer_format_for_pipeline(RD::DataFormat p_color_format, bool p_can_be_storage, RD::TextureSamples p_samples, bool p_specular, bool p_velocity, uint32_t p_view_count);

#define PRELOAD_PIPELINES_ON_SURFACE_CACHE_CONSTRUCTION 1

#define FADE_ALPHA_PASS_THRESHOLD 0.999

void RenderForwardClustered::RenderBufferDataForwardClustered::ensure_specular() {
	ERR_FAIL_NULL(render_buffers);

	if (!render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR)) {
		bool msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;
		render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR, get_specular_format(), get_specular_usage_bits(msaa, false, render_buffers->get_can_be_storage()));
		if (msaa) {
			render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR_MSAA, get_specular_format(), get_specular_usage_bits(false, msaa, render_buffers->get_can_be_storage()), render_buffers->get_texture_samples());
		}
	}
}

void RenderForwardClustered::RenderBufferDataForwardClustered::ensure_normal_roughness_texture() {
	ERR_FAIL_NULL(render_buffers);

	if (!render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS)) {
		bool msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;
		render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS, get_normal_roughness_format(), get_normal_roughness_usage_bits(msaa, false, render_buffers->get_can_be_storage()));
		if (msaa) {
			render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS_MSAA, get_normal_roughness_format(), get_normal_roughness_usage_bits(false, msaa, render_buffers->get_can_be_storage()), render_buffers->get_texture_samples());
		}
	}
}

void RenderForwardClustered::RenderBufferDataForwardClustered::ensure_voxelgi() {
	ERR_FAIL_NULL(render_buffers);

	if (!render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI)) {
		bool msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;
		render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI, get_voxelgi_format(), get_voxelgi_usage_bits(msaa, false, render_buffers->get_can_be_storage()));
		if (msaa) {
			render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI_MSAA, get_voxelgi_format(), get_voxelgi_usage_bits(false, msaa, render_buffers->get_can_be_storage()), render_buffers->get_texture_samples());
		}
	}
}

void RenderForwardClustered::RenderBufferDataForwardClustered::ensure_oit() {
	ERR_FAIL_NULL(render_buffers);

	if (!render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_ACCUM)) {
		// WBOIT targets are only used without MSAA (MSAA keeps the premul fallback).
		const uint32_t usage = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
		render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_ACCUM, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage);
		// Revealage as a product of (1 - alpha) fits R8; as summed optical depth it needs a float.
		const RD::DataFormat reveal_format = SceneShaderForwardClustered::oit_extinction_revealage() ? RD::DATA_FORMAT_R16_SFLOAT : RD::DATA_FORMAT_R8_UNORM;
		render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_REVEAL, reveal_format, usage);
	}
}

RID RenderForwardClustered::RenderBufferDataForwardClustered::get_oit_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());
	ensure_oit();

	RID accum = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_ACCUM);
	RID reveal = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_REVEAL);
	RID depth = render_buffers->get_depth_texture();

	return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, accum, reveal, depth);
}

void RenderForwardClustered::_composite_oit(Ref<RenderBufferDataForwardClustered> p_rb_data) {
	RID accum = p_rb_data->get_oit_accum();
	RID reveal = p_rb_data->get_oit_reveal();
	RID dest_fb = p_rb_data->get_color_only_fb();

	RID default_sampler = RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);

	RD::Uniform u_accum(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ default_sampler, accum }));
	RD::Uniform u_reveal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ default_sampler, reveal }));

	RID shader = oit_resolve.shader.version_get_shader(oit_resolve.shader_version, 0);
	ERR_FAIL_COND(shader.is_null());
	RID uniform_set = UniformSetCacheRD::get_singleton()->get_cache(shader, 0, u_accum, u_reveal);

	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(dest_fb, RD::DRAW_DEFAULT_ALL);
	RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, oit_resolve.pipeline.get_render_pipeline(RD::INVALID_FORMAT_ID, RD::get_singleton()->framebuffer_get_format(dest_fb)));
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, uniform_set, 0);
	RD::get_singleton()->draw_list_draw(draw_list, false, 1, 3);
	RD::get_singleton()->draw_list_end();
}

void RenderForwardClustered::_mesh_hiz_reserve(uint32_t p_entries, uint32_t p_draws) {
	if (p_entries > mesh_hiz.list_capacity || mesh_hiz.recheck_list.is_null()) {
		if (mesh_hiz.recheck_list.is_valid()) {
			RD::get_singleton()->free_rid(mesh_hiz.recheck_list);
		}
		mesh_hiz.list_capacity = MAX(p_entries + p_entries / 2, 1u);
		mesh_hiz.recheck_list = RD::get_singleton()->storage_buffer_create(mesh_hiz.list_capacity * 8);
		RD::get_singleton()->set_resource_name(mesh_hiz.recheck_list, "Mesh HiZ Recheck List");
	}
	if (p_draws > mesh_hiz.slot_capacity || mesh_hiz.recheck_args.is_null()) {
		if (mesh_hiz.recheck_args.is_valid()) {
			RD::get_singleton()->free_rid(mesh_hiz.recheck_args);
		}
		mesh_hiz.slot_capacity = MAX(p_draws + p_draws / 2, 1u);
		mesh_hiz.recheck_args = RD::get_singleton()->storage_buffer_create((mesh_hiz.slot_capacity + 1) * 16, {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		RD::get_singleton()->set_resource_name(mesh_hiz.recheck_args, "Mesh HiZ Recheck Args");
	}
}

void RenderForwardClustered::RenderBufferDataForwardClustered::ensure_fsr2(RendererRD::FSR2Effect *effect) {
	if (fsr2_context == nullptr) {
		fsr2_context = effect->create_context(render_buffers->get_internal_size(), render_buffers->get_target_size());
	}
}

void RenderForwardClustered::RenderBufferDataForwardClustered::ensure_dlss(RendererRD::DLSSEffect *effect) {
	if (dlss_context == nullptr) {
		dlss_context = effect->create_context(render_buffers->get_internal_size(), render_buffers->get_target_size());
	}
}

#ifdef METAL_MFXTEMPORAL_ENABLED
bool RenderForwardClustered::RenderBufferDataForwardClustered::ensure_mfx_temporal(RendererRD::MFXTemporalEffect *p_effect) {
	if (mfx_temporal_context == nullptr) {
		RendererRD::MFXTemporalEffect::CreateParams params;
		params.input_size = render_buffers->get_internal_size();
		params.output_size = render_buffers->get_target_size();
		params.input_format = render_buffers->get_base_data_format();
		params.depth_format = render_buffers->get_depth_format(false, false, render_buffers->get_can_be_storage());
		params.motion_format = render_buffers->get_velocity_format();
		params.reactive_format = render_buffers->get_base_data_format(); // Reactive is derived from input.
		params.output_format = render_buffers->get_base_data_format();
		params.motion_vector_scale = render_buffers->get_internal_size();
		mfx_temporal_context = p_effect->create_context(params);
		return true;
	}
	return false;
}
#endif

void RenderForwardClustered::RenderBufferDataForwardClustered::free_data() {
	// JIC, should already have been cleared
	if (render_buffers) {
		render_buffers->clear_context(RB_SCOPE_FORWARD_CLUSTERED);
		render_buffers->clear_context(RB_SCOPE_SSDS);
		render_buffers->clear_context(RB_SCOPE_SSIL);
		render_buffers->clear_context(RB_SCOPE_SSAO);
		render_buffers->clear_context(RB_SCOPE_SSR);

		// Path-tracing subclass frees its per-viewport RT/DLSS-RR state (no-op otherwise).
		if (RenderForwardClustered *rfc = RenderForwardClustered::get_singleton()) {
			rfc->_free_rt_viewport_state(render_buffers);
		}
	}

	if (cluster_builder) {
		memdelete(cluster_builder);
		cluster_builder = nullptr;
	}

	if (fsr2_context) {
		memdelete(fsr2_context);
		fsr2_context = nullptr;
	}

#ifdef METAL_MFXTEMPORAL_ENABLED
	if (mfx_temporal_context) {
		memdelete(mfx_temporal_context);
		mfx_temporal_context = nullptr;
	}
#endif

	if (dlss_context) {
		memdelete(dlss_context);
		dlss_context = nullptr;
	}

	if (!render_sdfgi_uniform_set.is_null() && RD::get_singleton()->uniform_set_is_valid(render_sdfgi_uniform_set)) {
		RD::get_singleton()->free_rid(render_sdfgi_uniform_set);
	}
}

void RenderForwardClustered::RenderBufferDataForwardClustered::configure(RenderSceneBuffersRD *p_render_buffers) {
	if (render_buffers) {
		// JIC
		free_data();
	}

	render_buffers = p_render_buffers;
	ERR_FAIL_NULL(render_buffers);

	if (cluster_builder == nullptr) {
		cluster_builder = memnew(ClusterBuilderRD);
	}
	cluster_builder->set_shared(RenderForwardClustered::get_singleton()->get_cluster_builder_shared());

	RID sampler = RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	// Layer 0 of a multiview frame: the clusters are built for the combined view, the debug view draws over one layer.
	cluster_builder->setup(p_render_buffers->get_internal_size(), p_render_buffers->get_max_cluster_elements(), p_render_buffers->get_depth_texture(0), sampler, p_render_buffers->get_internal_texture(0));
}

RID RenderForwardClustered::RenderBufferDataForwardClustered::get_color_only_fb() {
	ERR_FAIL_NULL_V(render_buffers, RID());

	bool use_msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;

	RID color = use_msaa ? render_buffers->get_texture(RB_SCOPE_BUFFERS, RB_TEX_COLOR_MSAA) : render_buffers->get_internal_texture();
	RID depth = use_msaa ? render_buffers->get_texture(RB_SCOPE_BUFFERS, RB_TEX_DEPTH_MSAA) : render_buffers->get_depth_texture();

	if (render_buffers->has_texture(RB_SCOPE_VRS, RB_TEXTURE)) {
		RID vrs_texture = render_buffers->get_texture(RB_SCOPE_VRS, RB_TEXTURE);
		return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), color, depth, vrs_texture);
	} else {
		return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), color, depth);
	}
}

RID RenderForwardClustered::RenderBufferDataForwardClustered::get_color_pass_fb(uint32_t p_color_pass_flags) {
	ERR_FAIL_NULL_V(render_buffers, RID());
	bool use_msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;

	int v_count = (p_color_pass_flags & COLOR_PASS_FLAG_MULTIVIEW) ? render_buffers->get_view_count() : 1;
	RID color = use_msaa ? render_buffers->get_texture(RB_SCOPE_BUFFERS, RB_TEX_COLOR_MSAA) : render_buffers->get_internal_texture();

	RID specular;
	if (p_color_pass_flags & COLOR_PASS_FLAG_SEPARATE_SPECULAR) {
		ensure_specular();
		specular = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, use_msaa ? RB_TEX_SPECULAR_MSAA : RB_TEX_SPECULAR);
	}

	RID velocity_buffer;
	if (p_color_pass_flags & COLOR_PASS_FLAG_MOTION_VECTORS) {
		render_buffers->ensure_velocity();
		velocity_buffer = render_buffers->get_velocity_buffer(use_msaa);
	}

	RID depth = use_msaa ? render_buffers->get_texture(RB_SCOPE_BUFFERS, RB_TEX_DEPTH_MSAA) : render_buffers->get_depth_texture();

	if (render_buffers->has_texture(RB_SCOPE_VRS, RB_TEXTURE)) {
		RID vrs_texture = render_buffers->get_texture(RB_SCOPE_VRS, RB_TEXTURE);
		return FramebufferCacheRD::get_singleton()->get_cache_multiview(v_count, color, specular, velocity_buffer, depth, vrs_texture);
	} else {
		return FramebufferCacheRD::get_singleton()->get_cache_multiview(v_count, color, specular, velocity_buffer, depth);
	}
}

RID RenderForwardClustered::RenderBufferDataForwardClustered::get_depth_fb(DepthFrameBufferType p_type) {
	ERR_FAIL_NULL_V(render_buffers, RID());
	bool use_msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;

	RID depth = use_msaa ? render_buffers->get_texture(RB_SCOPE_BUFFERS, RB_TEX_DEPTH_MSAA) : render_buffers->get_depth_texture();

	switch (p_type) {
		case DEPTH_FB: {
			return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth);
		} break;
		case DEPTH_FB_ROUGHNESS: {
			ensure_normal_roughness_texture();

			RID normal_roughness_buffer = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, use_msaa ? RB_TEX_NORMAL_ROUGHNESS_MSAA : RB_TEX_NORMAL_ROUGHNESS);

			return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, normal_roughness_buffer);
		} break;
		case DEPTH_FB_ROUGHNESS_VOXELGI: {
			ensure_normal_roughness_texture();
			ensure_voxelgi();

			RID normal_roughness_buffer = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, use_msaa ? RB_TEX_NORMAL_ROUGHNESS_MSAA : RB_TEX_NORMAL_ROUGHNESS);
			RID voxelgi_buffer = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, use_msaa ? RB_TEX_VOXEL_GI_MSAA : RB_TEX_VOXEL_GI);

			return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, normal_roughness_buffer, voxelgi_buffer);
		} break;
		case DEPTH_FB_VISIBILITY:
		case DEPTH_FB_ROUGHNESS_VISIBILITY: {
			static const StringName name = SNAME("visibility_ids");
			if (!render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, name)) {
				render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, name, VISIBILITY_IDS_FORMAT, VISIBILITY_IDS_USAGE);
			}
			if (p_type == DEPTH_FB_VISIBILITY) {
				return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, name));
			}
			ensure_normal_roughness_texture();
			RID normal_roughness_buffer = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS);
			return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, normal_roughness_buffer, render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, name));
		} break;
		case DEPTH_FB_MOTION:
		case DEPTH_FB_ROUGHNESS_MOTION:
		case DEPTH_FB_VISIBILITY_MOTION:
		case DEPTH_FB_ROUGHNESS_VISIBILITY_MOTION: {
			// Step 3h, no MSAA: the plain prepass framebuffer's attachments, then the velocity buffer.
			ERR_FAIL_COND_V(use_msaa, RID());
			RID velocity = render_buffers->get_texture(RB_SCOPE_BUFFERS, RB_TEX_VELOCITY);
			if (p_type == DEPTH_FB_MOTION) {
				return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, velocity);
			}
			if (p_type == DEPTH_FB_VISIBILITY_MOTION) {
				get_depth_fb(DEPTH_FB_VISIBILITY); // creates the IDs' texture
				return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids")), velocity);
			}
			ensure_normal_roughness_texture();
			RID normal_roughness_buffer = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS);
			if (p_type == DEPTH_FB_ROUGHNESS_MOTION) {
				return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, normal_roughness_buffer, velocity);
			}
			get_depth_fb(DEPTH_FB_ROUGHNESS_VISIBILITY); // creates the IDs' texture
			return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), depth, normal_roughness_buffer, render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids")), velocity);
		} break;
		default: {
			ERR_FAIL_V(RID());
		} break;
	}
}

RID RenderForwardClustered::RenderBufferDataForwardClustered::get_specular_only_fb() {
	bool use_msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;

	RID specular = render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, use_msaa ? RB_TEX_SPECULAR_MSAA : RB_TEX_SPECULAR);

	return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), specular);
}

RID RenderForwardClustered::RenderBufferDataForwardClustered::get_velocity_only_fb() {
	bool use_msaa = render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED;

	RID velocity = render_buffers->get_texture(RB_SCOPE_BUFFERS, use_msaa ? RB_TEX_VELOCITY_MSAA : RB_TEX_VELOCITY);

	return FramebufferCacheRD::get_singleton()->get_cache_multiview(render_buffers->get_view_count(), velocity);
}

RD::DataFormat RenderForwardClustered::RenderBufferDataForwardClustered::get_specular_format() {
	return RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
}

uint32_t RenderForwardClustered::RenderBufferDataForwardClustered::get_specular_usage_bits(bool p_resolve, bool p_msaa, bool p_storage) {
	return RenderSceneBuffersRD::get_color_usage_bits(p_resolve, p_msaa, p_storage);
}

RD::DataFormat RenderForwardClustered::RenderBufferDataForwardClustered::get_normal_roughness_format() {
	return RD::DATA_FORMAT_R8G8B8A8_UNORM;
}

uint32_t RenderForwardClustered::RenderBufferDataForwardClustered::get_normal_roughness_usage_bits(bool p_resolve, bool p_msaa, bool p_storage) {
	return RenderSceneBuffersRD::get_color_usage_bits(p_resolve, p_msaa, p_storage);
}

RD::DataFormat RenderForwardClustered::RenderBufferDataForwardClustered::get_voxelgi_format() {
	return RD::DATA_FORMAT_R8G8_UINT;
}

uint32_t RenderForwardClustered::RenderBufferDataForwardClustered::get_voxelgi_usage_bits(bool p_resolve, bool p_msaa, bool p_storage) {
	return RenderSceneBuffersRD::get_color_usage_bits(p_resolve, p_msaa, p_storage);
}

void RenderForwardClustered::setup_render_buffer_data(Ref<RenderSceneBuffersRD> p_render_buffers) {
	Ref<RenderBufferDataForwardClustered> data;
	data.instantiate();
	p_render_buffers->set_custom_data(RB_SCOPE_FORWARD_CLUSTERED, data);

	Ref<RendererRD::GI::RenderBuffersGI> rbgi;
	rbgi.instantiate();
	p_render_buffers->set_custom_data(RB_SCOPE_GI, rbgi);
}

bool RenderForwardClustered::free(RID p_rid) {
	if (RendererSceneRenderRD::free(p_rid)) {
		return true;
	}
	return false;
}

void RenderForwardClustered::update() {
	RendererSceneRenderRD::update();
	_update_global_pipeline_data_requirements_from_project();
	_update_global_pipeline_data_requirements_from_light_storage();
}

/// RENDERING ///

template <RenderForwardClustered::PassMode p_pass_mode, uint32_t p_color_pass_flags>
void RenderForwardClustered::_render_list_template(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::ParticlesStorage *particles_storage = RendererRD::ParticlesStorage::get_singleton();
	RD::DrawListID draw_list = p_draw_list;
	RD::FramebufferFormatID framebuffer_format = p_framebuffer_Format;

	//global scope bindings
	const bool depth_only = p_pass_mode != PASS_MODE_COLOR && p_pass_mode != PASS_MODE_SDF;
	constexpr bool NORMALS_PASS = p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI;
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, depth_only && render_base_uniform_set_depth.is_valid() ? render_base_uniform_set_depth : render_base_uniform_set, SCENE_UNIFORM_SET);
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, p_params->render_pass_uniform_set, RENDER_PASS_UNIFORM_SET);
	RD::get_singleton()->draw_list_bind_uniform_set(draw_list, scene_shader.default_vec4_xform_uniform_set, TRANSFORMS_UNIFORM_SET);

	RID prev_material_uniform_set;

	RID prev_vertex_array_rd;
	RID prev_index_array_rd;
	RID prev_xforms_uniform_set;
	const bool multi_draw = RD::get_singleton()->has_feature(RD::SUPPORTS_MULTI_DRAW_INDIRECT);
	uint32_t level_draws = 0; // PERF_CULL_LEVEL_DRAWS
	uint32_t level_draws_joined = 0;

	SceneShaderForwardClustered::ShaderData *shader = nullptr;
	SceneShaderForwardClustered::ShaderData *prev_shader = nullptr;
	SceneShaderForwardClustered::ShaderData::PipelineKey pipeline_key;
	uint32_t pipeline_hash = 0;
	uint32_t prev_pipeline_hash = 0;

	bool shadow_pass = (p_pass_mode == PASS_MODE_SHADOW) || (p_pass_mode == PASS_MODE_SHADOW_DP);

	SceneState::PushConstant push_constant;

	if constexpr (p_pass_mode == PASS_MODE_DEPTH_MATERIAL) {
		push_constant.uv_offset = Math::make_half_float(p_params->uv_offset.y) << 16;
		push_constant.uv_offset |= Math::make_half_float(p_params->uv_offset.x);
	} else {
		push_constant.uv_offset = 0;
	}

	const uint64_t frame_number = RSG::rasterizer->get_frame_number();
	const bool state_specialization = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/instance_state_specialization");
	const bool state_stats = _mm_cull_stats_enabled();
	const bool motion_one_call = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/motion_previous_vertex") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/motion_specialization");

	bool should_request_redraw = false;
	int64_t prepass_draws = 0;
	int64_t prepass_draws_material = 0;

	for (uint32_t i = p_from_element; i < p_to_element; i++) {
		const GeometryInstanceSurfaceDataCache *surf = p_params->elements[i];
		const RenderElementInfo &element_info = p_params->element_info[i];

		if (p_params->particles_filter >= 0 && bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_PARTICLES) != bool(p_params->particles_filter)) {
			continue;
		}
		if (p_params->multiply_filter >= 0 && (surf->shader && surf->shader->blend_mode == SceneShaderForwardClustered::ShaderData::BLEND_MODE_MUL) != bool(p_params->multiply_filter)) {
			continue;
		}
		if (p_params->screen_readers_only && !surf->is_refraction_layer()) {
			continue;
		}
		if (p_params->depth_first_only && !surf->depth_first) {
			continue;
		}
		if (p_params->prepass_motion_filter >= 0 && surf->prepass_motion != bool(p_params->prepass_motion_filter)) {
			continue;
		}
		if (p_params->color_motion_filter >= 0 && surf->color_motion != bool(p_params->color_motion_filter)) {
			continue;
		}

		if (p_pass_mode == PASS_MODE_COLOR && surf->color_pass_inclusion_mask && (p_color_pass_flags & surf->color_pass_inclusion_mask) == 0) {
			// Some surfaces can be repeated in multiple render lists. We exclude them from being rendered on the color pass based on the
			// features supported by the pass compared to the exclusion mask.
			continue;
		}

		if (surf->owner->instance_count == 0) {
			continue;
		}

		// The colour pass draws the surface with its colour material, or with the one that picks its pixels, or its own.
		bool color_own = false;
		if constexpr (p_pass_mode == PASS_MODE_COLOR) {
			if (surf->is_color_split() && surf->is_raster_diced()) {
				// Three draws of its millions of small triangles would cost more than the full shader saves on their pixels.
				if (p_params->color_split != SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE) {
					continue;
				}
				color_own = true;
			} else if (surf->is_color_split()) {
				if (p_params->split_colors && p_params->color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE) {
					continue; // in the rounds after this one
				}
				color_own = !p_params->split_colors || p_params->color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_REST;
			} else if (p_params->color_split != SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE) {
				continue;
			}
		}
		const bool color_pick = p_pass_mode == PASS_MODE_COLOR && p_params->color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICK;

		if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI) {
			// Phase 2 of the camera's two-phase prepass (step 5e) draws only what phase 1 left to it: the opaque list's
			// GPU-culled MultiMeshes (flag 8) and cluster draws (flag 4), and the mesh shading draws phase 1 listed
			// meshlets for. Both test against the same pyramid of phase 1's depth.
			if (mm_cull.prepass_phase == 2 || mesh_hiz.phase == 2) {
				bool phase_two = mesh_hiz.phase == 2 && i < mesh_hiz.element_slot.size() && mesh_hiz.element_slot[i] != UINT32_MAX;
				if (mm_cull.prepass_phase == 2 && element_info.cull_command != 0) {
					const uint32_t job = mm_cull.command_counters[element_info.cull_command - 1] / MM_CULL_MAX_BANDS;
					// A paged MultiMesh's cull job has no phase of its own: its clusters are what phase 1 listed.
					phase_two = phase_two || ((mm_cull.jobs[job].flags & 8) && mm_cull.jobs[job].reject_offset != 0xFFFFFFFF);
				}
				if (mm_cull.prepass_phase == 2 && element_info.cluster_job != 0) {
					const MultiMeshCull::ClusterJob &cj = mm_cull.cluster_jobs[element_info.cluster_job - 1];
					phase_two = phase_two || ((cj.flags & 4) && cj.drawn_bits != 0xFFFFFFFF);
				}
				if (!phase_two) {
					continue;
				}
			}
		}

		push_constant.base_index = i + p_params->element_offset;
		push_constant.assembly = surf->owner->assembly;
		push_constant.assembly_band_base = 0;
		if (surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK) {
			// The level was picked on the shadow pass's own surface (_fill_render_list()), the camera's elsewhere.
			void *lod_surface = shadow_pass ? (surf->surface_shadow_only ? surf->surface_shadow_only : (surf->surface_shadow ? surf->surface_shadow : surf->surface)) : surf->surface;
			push_constant.assembly_band_parts = assembly_thin_parts(surf->owner->assembly, element_info.lod_index, mesh_storage->mesh_surface_get_whole_lod_count(lod_surface));
		} else {
			push_constant.assembly_band_parts = 0;
		}

		RID material_uniform_set;
		void *mesh_surface;

		// Some materials share the shadow material, but not in the camera's own depth prepass (camera_depth_uses_own_shader).
		if ((shadow_pass || (p_pass_mode == PASS_MODE_DEPTH && !surf->shader->camera_depth_uses_own_shader(surf->owner->in_camera_cutout))) && !peel_front_pass) { //regular depth pass can use these too
			material_uniform_set = surf->material_uniform_set_shadow;
			shader = surf->shader_shadow;
			mesh_surface = !shadow_pass ? surf->surface_depth : (surf->surface_shadow_only ? surf->surface_shadow_only : surf->surface_shadow);
			if constexpr (p_pass_mode == PASS_MODE_DEPTH) {
				if (p_params->base_specialization.visibility_ids && (element_info.resolve_bits || visibility_resolve.meshes)) {
					mesh_surface = surf->surface; // The resolve reads the IDs' triangles from the surface's own indices.
				}
			}

		} else {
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
					SceneShaderForwardClustered::MaterialData *color_material = color_own ? surf->material : (color_pick ? surf->pick_material : surf->get_color_material());
					material_uniform_set = color_own ? surf->material_uniform_set : (color_pick ? surf->pick_material->uniform_set : surf->get_color_uniform_set());
					shader = color_own ? surf->shader : (color_pick ? surf->pick_material->shader_data : surf->get_color_shader());
					color_material->set_as_used();
				} else if (NORMALS_PASS && surf->is_color_whole()) {
					// The normals and roughness that the colour pass will shade with, at that material's cost.
					material_uniform_set = surf->color_material->uniform_set;
					shader = surf->color_material->shader_data;
					surf->color_material->set_as_used();
				} else {
					material_uniform_set = surf->material_uniform_set;
					shader = surf->shader;
					surf->material->set_as_used();
				}
#ifdef DEBUG_ENABLED
			}
#endif
			mesh_surface = surf->surface;
		}

		if (!mesh_surface) {
			continue;
		}
		// Tessellated displacement: the surface's dice mesh, in every pass, with the triangle count the dicing wrote.
		const bool raster_diced = surf->is_raster_diced();
		if (raster_diced) {
			mesh_surface = surf->raster_dice_surface;
		}

		//request a redraw if one of the shaders uses TIME, or an animated MultiMesh plays
		if (shader->uses_time || ((surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH && mesh_storage->multimesh_is_animation_playing(surf->owner->data->base))) {
			should_request_redraw = true;
		}

		if (p_params->compute_raster_drawn && p_params->compute_raster_drawn[i]) {
			i += element_info.repeat - 1;
			continue; // _compute_raster_emit() lays it over what the list drew.
		}

		// Mirroring flips the screen winding: either reverse the cull mode or the front face, see preserve_front_facing_when_mirrored.
		const bool mirror = surf->owner->mirror != p_params->reverse_cull;
		const bool flip_front_face = mirror && preserve_front_facing_when_mirrored;
		pipeline_key.front_face = flip_front_face ? RD::POLYGON_FRONT_FACE_COUNTER_CLOCKWISE : RD::POLYGON_FRONT_FACE_CLOCKWISE;

		SceneShaderForwardClustered::ShaderData::CullVariant cull_variant = SceneShaderForwardClustered::ShaderData::CULL_VARIANT_MAX;
		if constexpr (p_pass_mode == PASS_MODE_DEPTH_MATERIAL || p_pass_mode == PASS_MODE_SDF) {
			cull_variant = SceneShaderForwardClustered::ShaderData::CULL_VARIANT_DOUBLE_SIDED;
		} else {
			if constexpr (p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP) {
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS) {
					cull_variant = SceneShaderForwardClustered::ShaderData::CULL_VARIANT_DOUBLE_SIDED;
				}
			}

			if (cull_variant == SceneShaderForwardClustered::ShaderData::CULL_VARIANT_MAX) {
				cull_variant = (mirror && !flip_front_face) ? SceneShaderForwardClustered::ShaderData::CULL_VARIANT_REVERSED : SceneShaderForwardClustered::ShaderData::CULL_VARIANT_NORMAL;
			}
		}

		pipeline_key.primitive_type = surf->primitive;

		RID xforms_uniform_set = surf->owner->transforms_uniform_set;

		SceneShaderForwardClustered::ShaderSpecialization pipeline_specialization = p_params->base_specialization;
		pipeline_specialization.multimesh = bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH);
		pipeline_specialization.multimesh_format_2d = bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D);
		pipeline_specialization.multimesh_has_color = bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR);
		pipeline_specialization.multimesh_has_custom_data = bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
		if constexpr (p_pass_mode != PASS_MODE_SDF && p_pass_mode != PASS_MODE_DEPTH_MATERIAL) {
			// _update_instance_states() wrote every record's state, for this frame and the last, or none of them (a job it
			// gathered can still be skipped: only a recorded dispatch counts as written). Known per draw here, so the vertex
			// shader need not carry the code that works the same values out per vertex.
			if (pipeline_specialization.multimesh && shader->instance_state.valid && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH) {
				const bool written = mesh_storage->multimesh_has_instance_state(surf->owner->data->base, frame_number);
				pipeline_specialization.instance_state_valid = written && state_specialization;
				if (unlikely(state_stats)) {
					instance_state_draws[shadow_pass][written].increment();
				}
			}
		}
		pipeline_specialization.material_feedback = p_params->use_material_feedback && (p_pass_mode == PASS_MODE_COLOR && !color_own ? surf->get_color_material() : surf->material)->material_feedback_rid.is_valid();
		// Out of the camera cut-out's reach (_fill_render_list): its discard compiles out, early depth tests stay. Shadow
		// passes never cut (every camera_cutout_discard() call is guarded by !IN_SHADOW_PASS), so they always take the
		// cut-free variant: one shadow pipeline per material instead of two (in_camera_cutout is only refreshed for the
		// camera's list, so a shadow caster out of view kept its default and split the shadow pass in two). On a CPU
		// device (no ubershaders) each such pipeline cost a large material 7-75 s and ~80 MB at its first draw.
		if constexpr (p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP) {
			pipeline_specialization.camera_cutout_off = shader->has_camera_cutout;
		} else {
			pipeline_specialization.camera_cutout_off = shader->has_camera_cutout && !surf->owner->in_camera_cutout;
		}
		// Effects none of whose regions reaches the draw compile out (shader_set_region_gate()).
		if constexpr (p_pass_mode == PASS_MODE_COLOR) {
			// The pixels left over from a split are few, and their shader the longest to compile: one pipeline for them all.
			const bool gated = !color_pick && p_params->color_split != SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_REST;
			pipeline_specialization.region_off = gated ? (color_own ? surf->region_off : surf->color_region_off) : 0;
		} else if constexpr (p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI) {
			pipeline_specialization.region_off = surf->is_color_whole() ? surf->color_region_off : surf->region_off;
		}
		// Shadows of a fading draw stay whole (its stand-in or original casts the same shape).
		if constexpr (p_pass_mode != PASS_MODE_SHADOW && p_pass_mode != PASS_MODE_SHADOW_DP && p_pass_mode != PASS_MODE_SDF && p_pass_mode != PASS_MODE_DEPTH_MATERIAL) {
			pipeline_specialization.dither_fade = surf->owner->dither_fade;
		}
		if constexpr (NORMALS_PASS) {
			pipeline_specialization.color_after_prepass = p_params->after_depth && scene_state.color_after_prepass; // cut by the depth pass
		}
		if constexpr (p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS) {
			// The software rasterizer's normal-roughness resolve compiles as this pass (_software_raster_run()).
			if (p_params->prepass_specialization_out) {
				p_params->prepass_specialization_out[i] = pipeline_specialization;
			}
		}

		// The visibility resolve shades it: its draws say what its IDs must name (scene_forward_clustered_vertex_inc.glsl).
		uint32_t resolve_bits = 0;
		if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS) {
			resolve_bits = p_params->base_specialization.visibility_ids ? element_info.resolve_bits : 0;
			push_constant.uv_offset = resolve_bits ? _visibility_resolve_push(resolve_bits, 0) : 0;
			if (resolve_bits && !(surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK)) {
				push_constant.assembly_band_parts = surf->owner->instance_count;
			}
		}

		if (p_pass_mode == PASS_MODE_COLOR && !color_pick) {
			pipeline_specialization.use_light_soft_shadows = element_info.uses_softshadow;
			pipeline_specialization.use_light_projector = element_info.uses_projector;
			pipeline_specialization.use_directional_soft_shadows = p_params->use_directional_soft_shadow;
		}

		pipeline_key.color_pass_flags = 0;

		switch (p_pass_mode) {
			case PASS_MODE_COLOR: {
				if (element_info.uses_lightmap) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_LIGHTMAP;
				} else {
					pipeline_specialization.use_forward_gi = element_info.uses_forward_gi;
				}

				if constexpr ((p_color_pass_flags & COLOR_PASS_FLAG_SEPARATE_SPECULAR) != 0) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR;
				}

				if constexpr ((p_color_pass_flags & COLOR_PASS_FLAG_MOTION_VECTORS) != 0) {
					// In the alpha pass only alpha_motion_vectors surfaces write motion vectors.
					if ((p_color_pass_flags & COLOR_PASS_FLAG_TRANSPARENT) == 0 || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_ALPHA_MOTION_VECTORS)) {
						pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
					}
				}

				if constexpr ((p_color_pass_flags & COLOR_PASS_FLAG_TRANSPARENT) != 0) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_TRANSPARENT;
				}

				if constexpr ((p_color_pass_flags & COLOR_PASS_FLAG_OIT) != 0) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_OIT;
				}

				if constexpr ((p_color_pass_flags & COLOR_PASS_FLAG_MULTIVIEW) != 0) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MULTIVIEW;
				}

				if constexpr ((p_color_pass_flags & COLOR_PASS_FLAG_TRANSPARENCY_LAYER) != 0) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_TRANSPARENCY_LAYER;
				}

				if constexpr ((p_color_pass_flags & (COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_OIT)) == 0) {
					// Every opaque surface is in the depth prepass (FLAG_PASS_DEPTH) with the same cut-outs.
					pipeline_specialization.color_after_prepass = scene_state.color_after_prepass && !(p_params->own_depth && !surf->depth_first);
				}

				pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_COLOR_PASS;
				if (color_pick) {
					pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW : SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
					pipeline_key.color_pass_flags = 0;
				}
				pipeline_key.color_split = p_params->color_split;
			} break;
			case PASS_MODE_SHADOW:
			case PASS_MODE_DEPTH: {
				pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW : SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
				if (p_pass_mode == PASS_MODE_DEPTH && p_params->base_specialization.visibility_ids && p_params->view_count == 1) {
					pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS;
				}
				if (p_pass_mode == PASS_MODE_DEPTH && p_params->prepass_motion_filter == 1) {
					// Step 3h: the moving surfaces' prepass draw writes their motion vectors (single view only).
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
				}
			} break;
			case PASS_MODE_SHADOW_DP: {
				ERR_FAIL_COND_MSG(p_params->view_count > 1, "Multiview not supported for shadow DP pass");
				pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_DP;
			} break;
			case PASS_MODE_DEPTH_NORMAL_ROUGHNESS: {
				pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW : SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS;
				if (p_params->base_specialization.visibility_ids && p_params->view_count == 1) {
					// Triangle IDs: the version with the second output, for the framebuffer with their attachment.
					pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS;
				}
				if (p_params->prepass_motion_filter == 1) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS; // step 3h
				}
			} break;
			case PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI: {
				pipeline_key.version = p_params->view_count > 1 ? SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW : SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI;
			} break;
			case PASS_MODE_DEPTH_MATERIAL: {
				ERR_FAIL_COND_MSG(p_params->view_count > 1, "Multiview not supported for material pass");
				pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_MATERIAL;
			} break;
			case PASS_MODE_SDF: {
				// Note, SDF is prepared in world space, this shouldn't be a multiview buffer even when stereoscopic rendering is used.
				ERR_FAIL_COND_MSG(p_params->view_count > 1, "Multiview not supported for SDF pass");
				pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_SDF;
			} break;
		}
		if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI) {
			prepass_draws++;
			prepass_draws_material += p_pass_mode != PASS_MODE_DEPTH;
		}

		if constexpr (p_pass_mode == PASS_MODE_COLOR && (p_color_pass_flags & (COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_OIT | COLOR_PASS_FLAG_MULTIVIEW)) == 0) {
			// Visibility resolve (docs/ideas/visibility-buffer.md, phase 2): resolved after the list, with this element's
			// specialization, from the prepass's triangle IDs (_visibility_resolve_draw()).
			if (p_params->visibility_resolve_keys && p_params->visibility_resolve_keys[i] != 0) {
				if (element_info.resolve_bits && (pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS)) {
					pipeline_specialization.motion_one_call = _visibility_resolve_one_call(surf, shader);
				}
				visibility_resolve.element_specialization[i] = pipeline_specialization;
				continue;
			}
			if (element_info.resolve_request) {
				const bool motion_vectors = pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
				SceneShaderForwardClustered::ShaderSpecialization specialization = pipeline_specialization;
				if (motion_vectors) {
					specialization.motion_one_call = _visibility_resolve_one_call(surf, shader);
				}
				shader->visibility_resolve_request(_visibility_resolve_ready_key(_visibility_resolve_bits(surf, element_info, true)), framebuffer_format, pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR, motion_vectors, specialization);
			}
		}

		pipeline_key.framebuffer_format_id = framebuffer_format;
		pipeline_key.wireframe = p_params->force_wireframe;
		pipeline_key.ubershader = 0;
		pipeline_key.own_depth = p_params->own_depth && !surf->depth_first;
		pipeline_key.after_depth = NORMALS_PASS && p_params->after_depth;
		pipeline_key.clamp_depth = p_params->base_specialization.shadow_near_cut;

		bool emulate_point_size = shader->uses_point_size && scene_shader.emulate_point_size;

		const RD::PolygonCullMode cull_mode = shader->get_cull_mode_from_cull_variant(cull_variant);

		if constexpr (p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP || p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI || p_pass_mode == PASS_MODE_COLOR) {
			// Mesh shading: meshlets culled in the task stage (docs/ideas/raster-mesh-shader-clusters.md). Static
			// triangle surfaces only; anything else, or a pipeline still compiling, takes the vertex path below. A
			// material that moves its vertices can't have its meshlets culled (mesh_cull_safe), and a mesh path that
			// culls nothing only redoes the fixed-function vertex pipeline (NVIDIA, "Advanced API Performance: Mesh
			// Shaders": not recommended), so it stays on the vertex path; on the 4090 bamboo shot it cost +11%.
			// Shadow passes and the camera's opaque passes switch apart; the depth prepass and the colour pass may
			// mix paths per surface, as both write an invariant position.
			uint64_t meshlet_address = 0;
			uint32_t meshlet_first = 0;
			uint32_t meshlet_count = 0;
			const uint32_t mesh_instances = surf->owner->instance_count > 1 ? surf->owner->instance_count : element_info.repeat;
			const RDD::MeshShaderCapabilities &mesh_caps = RD::get_singleton()->get_mesh_shader_capabilities();
			// Never a visibility-resolved element: the colour pass skipped those above (their prepass writes triangle IDs
			// through the vertex path, as the meshlets have no visibility ID variant), so none is shaded twice.
			// A mesh part under MultiMesh records (draw_call.assembly) stays on the vertex path: the mesh stage does not decode
			// records x part records.
			const bool mesh_pass_on = shadow_pass ? GLOBAL_GET_CACHED(bool, "rendering/mesh_shading/shadow_passes") : GLOBAL_GET_CACHED(bool, "rendering/mesh_shading/opaque_passes");
			// A streamed surface with a page job draws from its resident pages (geometry-streaming-pool.md, step 4),
			// whatever the meshlet path's switches: its record holds the clusters the view's traversal picked. A
			// material that moves vertices still draws them (wind on paged leaves), only unculled.
			// Multiview passes draw pages where the mesh stages may run in them (multiviewMeshShader); dual paraboloid
			// shadow halves have their own page version.
			// Every kind of prepass has one too: the colour pass tests depth EQUAL, and the pages' surface is not the vertex
			// path's level of detail.
			const bool page_draw = element_info.page_job != 0 && !(surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK) && page_raster && page_raster->is_job_ready(element_info.page_job) && (p_params->view_count == 1 || mesh_caps.multiview_supported) &&
					SceneShaderForwardClustered::ShaderData::get_mesh_shader_version(pipeline_key.version, pipeline_key.color_pass_flags, true) != 0 && !emulate_point_size && !shader->uses_point_size;
			// The passes that have to agree on it: the camera's prepass, and the colour pass that tests its depth.
			constexpr bool page_prepass = p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI;
			const bool page_color = p_pass_mode == PASS_MODE_COLOR && (p_color_pass_flags & (COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_OIT)) == 0 && scene_shader.depth_prepass_enabled && !pipeline_key.own_depth;
			if (page_prepass && !p_params->after_depth && element_info.page_job != 0 && mesh_hiz.phase != 2 && mm_cull.prepass_phase != 2) {
				surf->page_prepass = false; // Until it is drawn from them below.
			}
			if (page_draw) {
				meshlet_address = page_raster->get_job_record_address(element_info.page_job);
				meshlet_first = 0;
				meshlet_count = 1;
			} else if (surf->owner->mesh_instance.is_null() && !mesh_storage->mesh_surface_buffers_resident(mesh_surface)) {
				// Its buffers were released (step 5c) and the page draw can't run (its pipeline still compiling, say):
				// nothing to draw it from in this list, so it asks for them for the next frame. No buffer is made in a
				// draw list.
				mesh_storage->mesh_surface_request_buffers(mesh_surface);
				mesh_stat_released_skips.increment();
				i += element_info.repeat - 1;
				continue;
			}
			if (page_draw || (_mesh_shadows_supported() && mesh_pass_on && !pipeline_specialization.shadow_views && element_info.cull_command == 0 && element_info.cluster_job == 0 && p_params->view_count == 1 && SceneShaderForwardClustered::ShaderData::get_mesh_shader_version(pipeline_key.version, pipeline_key.color_pass_flags) != 0 && !emulate_point_size && !shader->uses_point_size && surf->primitive == RSE::PRIMITIVE_TRIANGLES && surf->owner->mesh_instance.is_null() && !(surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK) && !(surf->owner->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) && !(surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) && mesh_storage->mesh_surface_get_meshlets(mesh_surface, element_info.lod_index, meshlet_address, meshlet_first, meshlet_count) && meshlet_count > 0 && shader->mesh_cull_safe && (uint64_t(meshlet_count) * mesh_instances + 31) / 32 <= MIN(uint64_t(mesh_caps.max_task_work_group_total_count), uint64_t(mesh_caps.max_task_work_group_count[0]) * mesh_caps.max_task_work_group_count[1]))) {
				const SceneShaderForwardClustered::ShaderGroup mesh_group = SceneShaderForwardClustered::ShaderData::get_mesh_shader_group(SceneShaderForwardClustered::ShaderData::get_mesh_shader_version(pipeline_key.version, pipeline_key.color_pass_flags, page_draw));
				if (!scene_shader.shader.is_group_enabled(mesh_group)) {
					scene_shader.shader.enable_group(mesh_group);
				}
				if (shader->version.is_valid() && scene_shader.shader.version_is_group_compiled(shader->version, mesh_group)) {
					SceneShaderForwardClustered::ShaderData::PipelineKey mesh_key = pipeline_key;
					mesh_key.mesh_shading = page_draw ? 2 : 1;
					mesh_key.vertex_format_id = RD::INVALID_ID;
					mesh_key.framebuffer_format_id = framebuffer_format;
					mesh_key.wireframe = p_params->force_wireframe;
					mesh_key.ubershader = 0;
					mesh_key.shader_specialization = pipeline_specialization;
					mesh_key.cull_mode = cull_mode;
					const uint32_t mesh_hash = mesh_key.hash();
					RID mesh_pipeline = shader->pipeline_hash_map.get_pipeline(mesh_key, mesh_hash, _ubershaders_skipped(), RSE::PIPELINE_SOURCE_SPECIALIZATION);
					if (page_draw && p_params->after_depth) {
						// Over the depth pass's own depth: from the pages if that drew them, whatever the pipeline takes.
						if (!surf->page_prepass) {
							mesh_pipeline = RID();
						} else if (mesh_pipeline.is_null()) {
							mesh_pipeline = shader->pipeline_hash_map.get_pipeline(mesh_key, mesh_hash, true, RSE::PIPELINE_SOURCE_SPECIALIZATION);
						}
					} else if (page_draw && (page_prepass || page_color)) {
						_pages_pass_agrees(surf, shader, mesh_key, mesh_hash, page_color, mesh_pipeline);
					}
					if (mesh_pipeline.is_valid()) {
						RD::get_singleton()->draw_list_bind_render_pipeline(draw_list, mesh_pipeline);
						prev_shader = nullptr; // The vertex path rebinds its pipeline.
						if (xforms_uniform_set.is_valid() && prev_xforms_uniform_set != xforms_uniform_set) {
							RD::get_singleton()->draw_list_bind_uniform_set(draw_list, xforms_uniform_set, TRANSFORMS_UNIFORM_SET);
							prev_xforms_uniform_set = xforms_uniform_set;
						}
						if (material_uniform_set != prev_material_uniform_set) {
							if (material_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(material_uniform_set)) {
								RD::get_singleton()->draw_list_bind_uniform_set(draw_list, material_uniform_set, MATERIAL_UNIFORM_SET);
							}
							prev_material_uniform_set = material_uniform_set;
						}
						SceneState::MeshPushConstant mesh_push = {};
						mesh_push.base_index = push_constant.base_index;
						mesh_push.uv_offset = push_constant.uv_offset;
						mesh_push.assembly = push_constant.assembly;
						mesh_push.assembly_band_base = push_constant.assembly_band_base;
						mesh_push.assembly_band_parts = push_constant.assembly_band_parts;
						if (surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) {
							mesh_storage->_multimesh_get_motion_vectors_offsets(surf->owner->data->base, mesh_push.multimesh_motion_vectors_current_offset, mesh_push.multimesh_motion_vectors_previous_offset);
						}
						mesh_push.meshlet_address[0] = uint32_t(meshlet_address);
						mesh_push.meshlet_address[1] = uint32_t(meshlet_address >> 32);
						mesh_push.meshlet_first = meshlet_first;
						mesh_push.meshlet_count = meshlet_count;
						mesh_push.mesh_instance_count = page_draw ? 1 : mesh_instances;
						// Culling needs the vertices where the vertex code leaves them. A page draw of a material that
						// moves vertices culls by spheres grown by the reach its mesh declares for every pose (custom
						// AABB past the rest box, as _mm_cluster_element() grows cluster spheres; Unreal's Max World
						// Position Offset Displacement), without normal cones, as the normals move too; with no declared
						// box it draws every listed cluster.
						float cull_margin = shader->mesh_cull_safe ? 0.0f : -1.0f;
						if (page_draw && !shader->mesh_cull_safe && shader->mesh_bound_cull_safe) {
							const RID base = surf->owner->data->base;
							const bool multimesh = surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH;
							// An override's own motion is only known if the instance declares it (as _mm_cluster_job()).
							if (_part_poses_declared(surf->owner)) {
								cull_margin = _mesh_declared_reach(multimesh ? mesh_storage->multimesh_get_mesh(base) : base);
							} else if (!multimesh && surf->owner->motion_bound >= 0.0f && mesh_storage->mesh_get_motion_bounds(base)) {
								cull_margin = MAX(_mesh_declared_reach(base), surf->owner->motion_bound);
							}
							// The node declares more room than its mesh does: how much of it is a copy's own is not known here.
							if (mesh_storage->instance_get_declared_reach(base, multimesh, surf->owner->data->aabb, surf->owner->transform) > 0.0f) {
								cull_margin = -1.0f;
							}
						}
						if (!page_draw || cull_margin >= 0.0f) {
							mesh_push.mesh_flags |= 1; // MESH_FLAG_CULL
							mesh_push.mesh_cull_margin = MAX(cull_margin, 0.0f);
							// Normal cones skip meshlets that face only the culled way (shadow passes cull front faces).
							// A counter-clockwise front face swaps which side the culled face is.
							if (shader->mesh_cull_safe && cull_mode == RD::POLYGON_CULL_BACK) {
								mesh_push.mesh_flags |= flip_front_face ? 4 : 2; // MESH_FLAG_CULL_FRONT : MESH_FLAG_CULL_BACK
							} else if (shader->mesh_cull_safe && cull_mode == RD::POLYGON_CULL_FRONT) {
								mesh_push.mesh_flags |= flip_front_face ? 2 : 4;
							}
							const bool hiz_safe = shader->mesh_cull_safe ? shader->mesh_hiz_safe : shader->mesh_bound_hiz_safe;
							if constexpr (p_pass_mode == PASS_MODE_COLOR || NORMALS_PASS) {
								if ((p_pass_mode == PASS_MODE_COLOR || p_params->after_depth) && mesh_hiz.texture.is_valid() && hiz_safe) {
									mesh_push.mesh_flags |= 8; // MESH_FLAG_HIZ
									if (page_draw && mesh_hiz.count_pages) {
										mesh_push.mesh_flags |= 64; // MESH_FLAG_COUNT
										mesh_push.mesh_recheck_slot = mesh_hiz.slot_capacity;
									}
								}
							}
							if constexpr (p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI) {
								if (mesh_hiz.phase == 1 && hiz_safe && i < mesh_hiz.element_slot.size()) {
									const uint32_t entries = page_draw ? page_raster->get_job_capacity(element_info.page_job) : meshlet_count * mesh_instances;
									mesh_hiz.list_wanted += entries;
									mesh_hiz.slots_wanted++;
									if (mesh_hiz.slots_used < mesh_hiz.slot_capacity && mesh_hiz.list_used + entries <= mesh_hiz.list_capacity) {
										mesh_push.mesh_flags |= 16; // MESH_FLAG_HIZ_PREV
										mesh_push.mesh_recheck_offset = mesh_hiz.list_used;
										mesh_push.mesh_recheck_slot = mesh_hiz.slots_used;
										mesh_hiz.element_slot[i] = mesh_hiz.slots_used;
										mesh_hiz.element_offset[i] = mesh_hiz.list_used;
										mesh_hiz.list_used += entries;
										mesh_hiz.slots_used++;
									}
								} else if (mesh_hiz.phase == 2) {
									mesh_push.mesh_flags |= 8 | 32; // MESH_FLAG_HIZ | MESH_FLAG_RECHECK
									mesh_push.mesh_recheck_offset = mesh_hiz.element_offset[i];
									mesh_push.mesh_recheck_slot = mesh_hiz.element_slot[i];
								}
							}
						}
						RD::get_singleton()->draw_list_set_push_constant(draw_list, &mesh_push, sizeof(SceneState::MeshPushConstant));
						if (mesh_push.mesh_flags & 32) {
							RD::get_singleton()->draw_list_draw_mesh_tasks_indirect(draw_list, mesh_hiz.recheck_args, mesh_push.mesh_recheck_slot * 16, 1, 16);
						} else if (page_draw) {
							// The traversal wrote the task workgroup count (32 entries each) into the record.
							RD::get_singleton()->draw_list_draw_mesh_tasks_indirect(draw_list, page_raster->get_draw_buffer(), page_raster->get_job_args_offset(element_info.page_job), 1, 16);
							mesh_stat_page_draws.increment();
						} else {
							// Task lanes walk the draw's (copy, meshlet) pairs, 32 a workgroup; rows past the x limit go to y.
							const uint64_t groups = (uint64_t(meshlet_count) * mesh_instances + 31) / 32;
							const uint32_t groups_x = uint32_t(MIN(groups, uint64_t(mesh_caps.max_task_work_group_count[0])));
							const uint32_t groups_y = uint32_t((groups + groups_x - 1) / groups_x);
							RD::get_singleton()->draw_list_draw_mesh_tasks(draw_list, groups_x, groups_y, 1);
							mesh_stat_groups.add(groups);
							mesh_stat_pairs.add(uint64_t(meshlet_count) * mesh_instances);
							mesh_stat_groups_per_copy.add(uint64_t((meshlet_count + 31) / 32) * mesh_instances);
						}
						mesh_stat_draws.increment();
						i += element_info.repeat - 1;
						continue;
					}
				}
			} else if (!shader->mesh_cull_safe && _mesh_shadows_supported() && mesh_pass_on) {
				mesh_stat_uncullable.increment();
			}
			if (page_draw && surf->owner->mesh_instance.is_null() && !mesh_storage->mesh_surface_buffers_resident(mesh_surface)) {
				mesh_storage->mesh_surface_request_buffers(mesh_surface); // As above: off the pages, with its buffers released.
				mesh_stat_released_skips.increment();
				i += element_info.repeat - 1;
				continue;
			}
			// An element phase 1 listed that the mesh path could not draw in phase 2 (its pipeline gone between the
			// phases) falls through to a whole vertex draw: the meshlets phase 1 rejected must still draw this frame,
			// and redrawing what phase 1 drew writes the same depth (both paths write an invariant position).
		}

		RID vertex_array_rd;
		RID index_array_rd;
		if constexpr (p_pass_mode == PASS_MODE_COLOR || p_pass_mode == PASS_MODE_DEPTH || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS) {
			// The motion pass of a MultiMesh that did not change since last frame (no skinning or blend shape, the same
			// instance transform, one set of records for both frames): the shader's own per-vertex test always passes, so
			// neither it nor the second vertex() call behind it is compiled in.
			const GeometryInstanceForwardClustered *inst = surf->owner;
			if (motion_one_call && (pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS) && shader->uses_previous_vertex && pipeline_specialization.multimesh && !(inst->base_flags & INSTANCE_DATA_FLAG_PARTICLES) && inst->data->base_type == RSE::INSTANCE_MULTIMESH && inst->mesh_instance.is_null()) {
				uint32_t current_offset = 0;
				uint32_t previous_offset = 0;
				mesh_storage->_multimesh_get_motion_vectors_offsets(inst->data->base, current_offset, previous_offset);
				pipeline_specialization.motion_one_call = current_offset == previous_offset && (!inst->store_transform_cache || inst->transform == inst->prev_transform);
				if (unlikely(state_stats)) {
					motion_one_call_draws[pipeline_specialization.motion_one_call].increment();
				}
			}
		}

		RID pipeline_rd;
		const uint32_t ubershader_iterations = _ubershaders_skipped() ? 1 : 2; // no ubershader variants on a CPU device
		bool pipeline_valid = false;
		while (pipeline_key.ubershader < ubershader_iterations) {
			// Skeleton and blend shape.
			RD::VertexFormatID vertex_format = -1;
			bool pipeline_motion_vectors = pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
			uint64_t input_mask = shader->get_vertex_input_mask(pipeline_key.version, pipeline_key.color_pass_flags, pipeline_key.ubershader);
			if (surf->owner->mesh_instance.is_valid()) {
				mesh_storage->mesh_instance_surface_get_vertex_arrays_and_format(surf->owner->mesh_instance, surf->surface_index, input_mask, pipeline_motion_vectors, emulate_point_size, vertex_array_rd, vertex_format);
			} else {
				mesh_storage->mesh_surface_get_vertex_arrays_and_format(mesh_surface, input_mask, pipeline_motion_vectors, emulate_point_size, vertex_array_rd, vertex_format);
			}

			pipeline_key.vertex_format_id = vertex_format;

			if (pipeline_key.ubershader) {
				pipeline_key.shader_specialization = {};
				// The ubershader culls by discard, too late for a pass that writes its own depth with early tests.
				pipeline_key.cull_mode = pipeline_key.own_depth ? cull_mode : RD::POLYGON_CULL_DISABLED;
			} else {
				pipeline_key.shader_specialization = pipeline_specialization;
				pipeline_key.cull_mode = cull_mode;
			}

			pipeline_hash = pipeline_key.hash();

			if (shader != prev_shader || pipeline_hash != prev_pipeline_hash) {
				RSE::PipelineSource pipeline_source = pipeline_key.ubershader ? RSE::PIPELINE_SOURCE_DRAW : RSE::PIPELINE_SOURCE_SPECIALIZATION;
				const uint64_t stall_t0 = _pipeline_stall_log() ? OS::get_singleton()->get_ticks_usec() : 0;
				uint64_t stall_asked_usec = 0;
				uint64_t stall_begun_usec = 0;
				if (_pipeline_stall_log()) {
					shader->pipeline_hash_map.get_compilation_times(pipeline_hash, stall_asked_usec, stall_begun_usec);
				}
				const bool stall_submitted = _pipeline_stall_log() && shader->pipeline_hash_map.was_compilation_submitted(pipeline_hash);
				pipeline_rd = shader->pipeline_hash_map.get_pipeline(pipeline_key, pipeline_hash, pipeline_key.ubershader || _ubershaders_skipped(), pipeline_source);
				if (_pipeline_stall_log() && pipeline_key.ubershader) {
					const uint64_t stall_usec = OS::get_singleton()->get_ticks_usec() - stall_t0;
					if (stall_usec > 100) {
						// "precompiled 0": nothing had started this pipeline before the draw (a precompilation miss); 1: it was
						// submitted earlier and was still compiling (or queued) when the draw needed it.
						// For a colour pass, the framebuffer format surface precompilation used for these flags: a different id here
						// means the draw targets buffers precompilation did not assume (sample count, storage, view count).
						RD::FramebufferFormatID precompile_fb = 0;
						int fb_samples = 0;
						if (pipeline_key.version == SceneShaderForwardClustered::PIPELINE_VERSION_COLOR_PASS) {
							const uint32_t f = pipeline_key.color_pass_flags;
							precompile_fb = _get_color_framebuffer_format_for_pipeline(_render_buffers_get_preferred_color_format(), _render_buffers_can_be_storage(), RD::TextureSamples(global_pipeline_data_required.texture_samples), f & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR, f & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS, (f & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MULTIVIEW) ? 2 : 1);
							fb_samples = int(RD::get_singleton()->framebuffer_format_get_texture_samples(pipeline_key.framebuffer_format_id, 0));
						}
						const String asked = !stall_submitted ? String("not asked for before") : vformat("asked for %.2f s before, %s", (stall_t0 - stall_asked_usec) / 1000000.0, stall_begun_usec == 0 ? String("still queued") : vformat("begun %.2f s before", (stall_t0 - stall_begun_usec) / 1000000.0));
						print_line(vformat("PIPELINE_STALL %.1f ms (%s) version %d color_pass_flags %d framebuffer_format %d (precompile %d, samples %d) pass_mode %d screen_readers_only %d peel_front %d front_face %d primitive %d vertex_format %d color_split %d own_depth %d precompiled %d shader '%s' (%d chars) '%s'", stall_usec / 1000.0, asked, int(pipeline_key.version), int(pipeline_key.color_pass_flags), int64_t(pipeline_key.framebuffer_format_id), int64_t(precompile_fb), fb_samples, int(p_pass_mode), int(p_params->screen_readers_only), int(peel_front_pass), int(pipeline_key.front_face), int(pipeline_key.primitive_type), int64_t(pipeline_key.vertex_format_id), int(pipeline_key.color_split), int(pipeline_key.own_depth), int(stall_submitted), shader->path.is_empty() ? String("<generated>") : shader->path, shader->code.length(), shader->code.substr(0, 120).replace("\n", " ").replace("\t", " ")));
					}
				}

				if (pipeline_rd.is_valid()) {
					pipeline_valid = true;
					prev_shader = shader;
					prev_pipeline_hash = pipeline_hash;
					break;
				} else {
					pipeline_key.ubershader++;
				}
			} else {
				// The same pipeline is bound already.
				pipeline_valid = true;
				break;
			}
		}

		if (pipeline_valid) {
			if (!emulate_point_size) {
				index_array_rd = element_info.joined_levels ? mesh_storage->mesh_surface_get_joined_index_array(mesh_surface) : mesh_storage->mesh_surface_get_index_array(mesh_surface, raster_diced ? 0 : element_info.lod_index);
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

			uint32_t instance_count = surf->owner->instance_count > 1 ? surf->owner->instance_count : element_info.repeat;
			if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) {
				instance_count /= surf->owner->trail_steps;
			}
			if (surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK) {
				// A mesh part under the records: each record draws the part records its level of detail keeps
				// (draw_call.assembly_band_parts).
				// Instance indices are 32-bit: records past what fits are not drawn (the GPU cull refuses such a job, as
				// _mm_cull_element() does).
				const uint32_t per = MAX(push_constant.assembly_band_parts, 1u);
				const uint32_t records = MIN(surf->owner->instance_count, UINT32_MAX / per);
				if (records < surf->owner->instance_count) {
					ERR_PRINT_ONCE(vformat("Mesh parts: %d records x %d part records pass 2^32 instances; drawing %d records.", surf->owner->instance_count, per, records));
				}
				instance_count = records * per;
			}

			bool indirect = bool(surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT);

			if (emulate_point_size) {
				if (indirect) {
					WARN_PRINT("Indirect draws are not supported when emulating point size.");
				}
				RD::get_singleton()->draw_list_draw(draw_list, false, mesh_storage->mesh_surface_get_vertex_count(mesh_surface), instance_count * 6);
			} else if (raster_diced && index_array_rd.is_valid()) {
				RD::get_singleton()->draw_list_draw_indirect(draw_list, true, surf->raster_dice_args, surf->raster_dice_args_offset, 1, 0);
			} else if (indirect) {
				RD::get_singleton()->draw_list_draw_indirect(draw_list, index_array_rd.is_valid(), mesh_storage->_multimesh_get_command_buffer_rd_rid(surf->owner->data->base), surf->surface_index * sizeof(uint32_t) * mesh_storage->INDIRECT_MULTIMESH_COMMAND_STRIDE, 1, 0);
			} else if (surf->has_raster_dice_copies() && index_array_rd.is_valid()) {
				// The undiced copies by ranges, then each diced copy from its dice mesh as that one instance.
				const RasterDiceCopies &dc = *surf->raster_dice_copies;
				const bool shadow_surface = mesh_surface != surf->surface && dc.shadow_levels > 0;
				const uint32_t level = MIN(element_info.lod_index, (shadow_surface ? dc.shadow_levels : dc.lod_levels) - 1);
				const uint32_t block = (shadow_surface ? dc.lod_levels : 0) + level;
				if (dc.range_count > 0) {
					RD::get_singleton()->draw_list_draw_indirect(draw_list, true, dc.range_args, block * dc.range_count * 20, dc.range_count, 20);
				}
				const uint64_t input_mask = shader->get_vertex_input_mask(pipeline_key.version, pipeline_key.color_pass_flags, pipeline_key.ubershader);
				const bool motion_vectors = pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
				// These draws are of dice meshes, the ranges' are not, under one instance: DISPLACEMENT_SPACING goes by this.
				push_constant.assembly_band_base = ASSEMBLY_BAND_BASE_DICED;
				RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, push_constant_size);
				for (const RasterDiceCopies::Copy &copy : dc.copies) {
					RID copy_vertex_array;
					RD::VertexFormatID copy_format = 0;
					mesh_storage->mesh_surface_get_vertex_arrays_and_format(copy.dice_surface, input_mask, motion_vectors, false, copy_vertex_array, copy_format);
					if (copy_format != pipeline_key.vertex_format_id) {
						continue; // Never for an uncompressed source: its dice mesh has its layout.
					}
					RD::get_singleton()->draw_list_bind_vertex_array(draw_list, copy_vertex_array);
					RD::get_singleton()->draw_list_bind_index_array(draw_list, mesh_storage->mesh_surface_get_index_array(copy.dice_surface, 0));
					RD::get_singleton()->draw_list_draw_indirect(draw_list, true, copy.args, copy.args_offset, 1, 0);
					prev_vertex_array_rd = copy_vertex_array;
					prev_index_array_rd = mesh_storage->mesh_surface_get_index_array(copy.dice_surface, 0);
				}
			} else if ((element_info.cull_command != 0 || element_info.cluster_job != 0) && index_array_rd.is_valid()) {
				// Culled per view on the GPU (MultiMeshCull): one draw per LOD band (step 3b), each by as many instances as
				// survived, or (step 5) by the clusters that survived of those instances, an indexed draw per cluster.
				const uint32_t bands = element_info.cull_command != 0 ? element_info.cull_bands : 1;
				// The bands not drawn by clusters go in one call where nothing but their commands differs: a mesh part's and
				// the visibility resolve's have push constants of their own.
				const bool joined_call = multi_draw && element_info.joined_levels && !resolve_bits && !(surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK);
				if (element_info.cull_command != 0 && bands > element_info.cluster_bands + 1) {
					level_draws += bands - element_info.cluster_bands;
					level_draws_joined += joined_call ? bands - element_info.cluster_bands : 0;
				}
				for (uint32_t b = 0; b < bands; b++) {
					if (b < element_info.cluster_bands) {
						const uint32_t k = element_info.cluster_job - 1 + b;
						const MultiMeshCull::ClusterJob &cj = mm_cull.cluster_jobs[k];
						index_array_rd = mm_cull.cluster_job_index_array[k];
						RD::get_singleton()->draw_list_bind_index_array(draw_list, index_array_rd);
						prev_index_array_rd = index_array_rd;
						if (resolve_bits) {
							push_constant.uv_offset = _visibility_resolve_push(resolve_bits, b);
							push_constant.assembly_band_base = cj.cluster_list - mm_cull.jobs[cj.instance_job].list_offset;
							push_constant.assembly_band_parts = cj.record_count;
							RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, push_constant_size);
						}
						RD::get_singleton()->draw_list_draw_indexed_indirect_count(draw_list, mm_cull.cluster_command_buffer, cj.command_offset * sizeof(uint32_t), cj.count_slot * sizeof(uint32_t), cj.cluster_count * mm_cull.cluster_job_group[k], 5 * sizeof(uint32_t), mm_cull.cluster_count_buffer);
						continue;
					}
					if (element_info.joined_levels) {
						index_array_rd = mesh_storage->mesh_surface_get_joined_index_array(mesh_surface);
						if (prev_index_array_rd != index_array_rd) {
							RD::get_singleton()->draw_list_bind_index_array(draw_list, index_array_rd); // After draws by clusters.
							prev_index_array_rd = index_array_rd;
						}
					} else if (b > 0 || element_info.cluster_bands > 0) {
						index_array_rd = mesh_storage->mesh_surface_get_index_array(mesh_surface, _mm_band_lod(element_info.lod_index, element_info.cull_band_levels, b));
						RD::get_singleton()->draw_list_bind_index_array(draw_list, index_array_rd);
						prev_index_array_rd = index_array_rd;
					}
					if (element_info.cull_command != 0 && (surf->owner->assembly & ASSEMBLY_PART_COUNT_MASK)) {
						// A mesh part: the band's records start at band x the job's count, each drawing the part records
						// the band's level keeps (the job's levels, which its fill counted by: multimesh_cull.glsl).
						const MultiMeshCull::Job &job = mm_cull.jobs[mm_cull.command_counters[element_info.cull_command - 1] / MM_CULL_MAX_BANDS];
						push_constant.assembly_band_base = _mm_job_band_start(job, b);
						push_constant.assembly_band_parts = assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], b), job.assembly[3] & 0xFF);
						push_constant.uv_offset = resolve_bits ? _visibility_resolve_push(resolve_bits, b) : push_constant.uv_offset;
						RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, push_constant_size);
					} else if (resolve_bits) {
						push_constant.uv_offset = _visibility_resolve_push(resolve_bits, b);
						push_constant.assembly_band_base = _mm_job_band_start(mm_cull.jobs[mm_cull.command_counters[element_info.cull_command - 1] / MM_CULL_MAX_BANDS], b);
						RD::get_singleton()->draw_list_set_push_constant(draw_list, &push_constant, push_constant_size);
					}
					// Phase 2 of the two-phase prepass draws the records appended after phase 1's (the commands' copies).
					const uint32_t command = element_info.cull_command - 1 + b + (mm_cull.prepass_phase == 2 ? mm_cull.command_capacity : 0);
					RD::get_singleton()->draw_list_draw_indirect(draw_list, true, mm_cull.command_buffer, command * 5 * sizeof(uint32_t), joined_call ? bands - b : 1, 5 * sizeof(uint32_t));
					if (joined_call) {
						break;
					}
				}
			} else if (p_params->visible_args_offsets && p_params->visible_args_offsets[i] != 0) {
				RD::get_singleton()->draw_list_draw_indirect(draw_list, index_array_rd.is_valid(), p_params->visible_args, p_params->visible_args_offsets[i], 1, 0);
			} else {
				RD::get_singleton()->draw_list_draw(draw_list, index_array_rd.is_valid(), instance_count);
			}
		}

		i += element_info.repeat - 1; //skip equal elements
	}

	if (p_params->perf_counted) {
		perf_feature_add(PERF_PREPASS_DRAWS, prepass_draws);
		perf_feature_add(PERF_PREPASS_DRAWS_MATERIAL, prepass_draws_material);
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

void RenderForwardClustered::_render_list(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element) {
	//use template for faster performance (pass mode comparisons are inlined)

	switch (p_params->pass_mode) {
#define VALID_FLAG_COMBINATION(f) \
	case f: { \
		_render_list_template<PASS_MODE_COLOR, f>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element); \
	} break;

		case PASS_MODE_COLOR: {
			switch (p_params->color_pass_flags) {
				VALID_FLAG_COMBINATION(0);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_TRANSPARENT);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_MULTIVIEW);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_MOTION_VECTORS);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_SEPARATE_SPECULAR);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_SEPARATE_SPECULAR | COLOR_PASS_FLAG_MULTIVIEW);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_SEPARATE_SPECULAR | COLOR_PASS_FLAG_MOTION_VECTORS);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_MULTIVIEW);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_MULTIVIEW | COLOR_PASS_FLAG_MOTION_VECTORS);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_MOTION_VECTORS);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_SEPARATE_SPECULAR | COLOR_PASS_FLAG_MULTIVIEW | COLOR_PASS_FLAG_MOTION_VECTORS);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_MULTIVIEW | COLOR_PASS_FLAG_MOTION_VECTORS);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_OIT);
				VALID_FLAG_COMBINATION(COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_TRANSPARENCY_LAYER);
				default: {
					ERR_FAIL_MSG("Invalid color pass flag combination " + itos(p_params->color_pass_flags));
				}
			}

		} break;
		case PASS_MODE_SHADOW: {
			_render_list_template<PASS_MODE_SHADOW>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_SHADOW_DP: {
			_render_list_template<PASS_MODE_SHADOW_DP>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_DEPTH: {
			_render_list_template<PASS_MODE_DEPTH>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_DEPTH_NORMAL_ROUGHNESS: {
			_render_list_template<PASS_MODE_DEPTH_NORMAL_ROUGHNESS>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI: {
			_render_list_template<PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_DEPTH_MATERIAL: {
			_render_list_template<PASS_MODE_DEPTH_MATERIAL>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		case PASS_MODE_SDF: {
			_render_list_template<PASS_MODE_SDF>(p_draw_list, p_framebuffer_Format, p_params, p_from_element, p_to_element);
		} break;
		default: {
			// Unknown pass mode.
		} break;
	}
}

void RenderForwardClustered::_render_list_with_draw_list(RenderListParameters *p_params, RID p_framebuffer, BitField<RD::DrawFlags> p_draw_flags, const Vector<Color> &p_clear_color_values, float p_clear_depth_value, uint32_t p_clear_stencil_value, const Rect2 &p_region) {
	RD::FramebufferFormatID fb_format = RD::get_singleton()->framebuffer_get_format(p_framebuffer);
	p_params->framebuffer_format = fb_format;

	RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(p_framebuffer, p_draw_flags, p_clear_color_values, p_clear_depth_value, p_clear_stencil_value, p_region);
	_render_list(draw_list, fb_format, p_params, 0, p_params->element_count);
	if (p_params->split_colors) {
		// Each round one material's draws: the pick first, so the pixels each of the others gets are known to the early
		// stencil test (pixels put into bins by material before any is shaded, as Nanite's shading bins, GDC 2024).
		for (const SceneShaderForwardClustered::ShaderData::ColorSplit split : { SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICK, SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICKED, SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_REST }) {
			p_params->color_split = split;
			_render_list(draw_list, fb_format, p_params, 0, p_params->element_count);
		}
		p_params->color_split = SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE;
	}
	if (p_params->visibility_resolve_keys) {
		_visibility_resolve_draw(draw_list, fb_format, p_params);
	}
	if (p_params->compute_raster_pass >= 0) {
		_compute_raster_emit(draw_list, fb_format, compute_raster.shadows, p_params->compute_raster_pass, false);
	}
	RD::get_singleton()->draw_list_end();
}

// Two-layer refraction by depth peeling (Everitt, "Interactive Order-Independent Transparency", NVIDIA 2001; for
// liquids, Imai et al., "Real-Time Screen-Space Liquid Rendering with Complex Refractions", CAVW 27, 2016). The
// transparent pass refracts one screen copy holding opaque geometry only, so a stream of water in front of a pool
// showed what lies under the pool, and a glass behind another vanished. Before it:
// 1. the screen-reading transparent surfaces (Transmission, refraction) draw depth-only: their front depth. Water behind
//    the terrain is discarded before its material runs, by the opaque depth's copy; a texel holds a surface only where it
//    is nearer than the opaque depth (peel_visible(), same shader);
// 2. they draw again in colour into the scene, first the front layer (fragments at that depth), then the second
//    layer over it (fragments behind it), refracting the opaque copy as usual;
// 2b. before the colour, they draw depth-only again with the same test, keeping the second layer's depth;
// 3. a second screen copy is taken, with the second layer in it. The transparent pass's screen texture lookups
//    pick per sample between it and the opaque copy (peel_screen_ok(), scene_forward_clustered.glsl): the peeled
//    one only where its layer lies clearly behind the surface looking, so none refracts its own image.
// The front layer is the very surface the transparent pass draws over it all in the end, with the same inputs unless one
// of its lookups reads the peeled copy. So its shading is kept (peel_front_shade) and that pass reuses it where no lookup
// did (PEEL_REUSES_SHADING, scene_forward_clustered.glsl): water is shaded once and composited, as Unreal's single layer
// water is, and only the pixels that do see a second sheet are shaded again. BERLENGA_PEEL_SHADE_TWICE=1 shades all of
// them again, to time and compare in one build.
// Software drivers always do: Mesa's (lavapipe) runs a loop's body once more after the last pixel of its group has left, and
// reads through an address that no pixel set where some of the group had left the shader early (peel_shades_twice()).
// Back faces stay culled, so for a closed water mesh the second layer is the next body of water. Every other
// transparent material would discard in these passes (SCREEN_TEXTURE_USED, scene_forward_clustered.glsl), so they
// are not drawn in them at all (RenderListParameters::screen_readers_only).
// 32 bit float, as the opaque depth it starts from: both are compared exactly.
static constexpr RD::DataFormat PEEL_DEPTH_FORMAT = RD::DATA_FORMAT_D32_SFLOAT;

static bool peel_shades_twice() {
	static const String asked = OS::get_singleton()->get_environment("BERLENGA_PEEL_SHADE_TWICE");
	return asked.is_empty() ? RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU : asked.to_int() != 0;
}

// The depth pre-pass's own alpha threshold, given to the transparent colour passes (0 in the opaque one): their surfaces
// read what belongs to the pre-pass's surface (the screen-space sun shadows) only where the pre-pass drew them.
static constexpr float TRANSPARENT_PREPASS_THRESHOLD = 0.99f;

// BERLENGA_PEEL_REUSE_STATS=N prints, every N frames that hold such a surface, its meshes and how many of the front layer's pixels the
// transparent pass takes over: the rest see a second sheet, or lie under two draws, and are shaded twice.
static void _print_peel_reuse(const Vector<uint8_t> &p_data) {
	const uint16_t *half = reinterpret_cast<const uint16_t *>(p_data.ptr());
	uint64_t covered = 0, reused = 0, two_draws = 0;
	for (int64_t i = 0; i + 8 <= p_data.size(); i += 8, half += 4) {
		const float alpha = Math::half_to_float(half[3]);
		if (alpha >= 0.0f) {
			continue;
		}
		covered++;
		// The test of PEEL_REUSES_SHADING, scene_forward_clustered.glsl.
		if (alpha <= -1.9f) {
			two_draws++;
		} else if (Math::half_to_float(half[0]) <= 0.0f && Math::half_to_float(half[1]) <= 0.0f && Math::half_to_float(half[2]) <= 0.0f) {
			reused++;
		}
	}
	print_line(vformat("PEEL_REUSE pixels=%d reused=%d (%.1f%%) two_draws=%d", covered, reused, covered ? 100.0 * reused / covered : 0.0, two_draws));
}

void RenderForwardClustered::_render_peel_depth(RenderListParameters *p_params, RID p_framebuffer, RID p_opaque_depth, const Size2i &p_size, const Rect2i &p_region) {
	// BERLENGA_PEEL_COPY=1 starts from the opaque depth, copied by a full screen draw, to time the difference in one
	// build: that copy took most of a pass that draws a few hundred pixels of water.
	static const bool copy_opaque = OS::get_singleton()->get_environment("BERLENGA_PEEL_COPY").to_int() != 0;
	RD *rd = RD::get_singleton();
	const RD::FramebufferFormatID fb_format = rd->framebuffer_get_format(p_framebuffer);
	p_params->framebuffer_format = fb_format;
	RD::DrawListID draw_list = rd->draw_list_begin(p_framebuffer, RD::DRAW_CLEAR_ALL, Vector<Color>(), 0.0f, 0u, p_region);
	if (copy_opaque) {
		// The copy maps the whole texture onto the viewport: the whole target, scissored to the rendered part.
		if (p_region != Rect2i()) {
			rd->draw_list_set_viewport(draw_list, Rect2(Point2(), p_size));
		}
		copy_effects->copy_depth_into_draw_list(p_opaque_depth, draw_list, fb_format);
		if (p_region != Rect2i()) {
			rd->draw_list_set_viewport(draw_list, p_region);
		}
	}
	_render_list(draw_list, fb_format, p_params, 0, p_params->element_count);
	rd->draw_list_end();
}

bool RenderForwardClustered::_has_refraction_layers() const {
	for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
		if (surf->is_refraction_layer()) {
			return true;
		}
	}
	return false;
}

// Asks for the draws of the alpha list's screen-reading surfaces in the view about to be tested. Whether there are any.
// Unreal leaves out the tiles of its water mesh that occlusion queries of earlier frames found hidden
// (r.Water.WaterMesh.OcclusionCulling); here the frame's own depth decides, so nothing comes in late.
bool RenderForwardClustered::_request_visible_screen_readers() {
	if (!GLOBAL_GET_CACHED(bool, "rendering/transparency/cull_hidden_refraction") || get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_DISABLED) {
		return false;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RenderList &alpha = render_list[RENDER_LIST_ALPHA];
	bool any = false;
	for (uint32_t i = 0; i < alpha.elements.size(); i++) {
		const GeometryInstanceSurfaceDataCache *surf = alpha.elements[i];
		const RenderElementInfo &info = alpha.element_info[i];
		const GeometryInstanceForwardClustered *inst = surf->owner;
		const SceneShaderForwardClustered::ShaderData *shader = surf->shader;
		// One mesh drawn once, inside its bounds (what the view's own culling trusts), and only in front of the scene: not a
		// shader that places itself on the screen, nor one that marks the stencil where it is hidden (mesh_bound_hiz_safe).
		if (!(surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE) || info.repeat != 1 || info.cull_command || info.cluster_job || info.page_job || surf->is_raster_diced() || surf->has_raster_dice_copies() ||
				(inst->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT | INSTANCE_DATA_FLAG_PARTICLES)) || inst->instance_count > 1 || (inst->assembly & ASSEMBLY_PART_COUNT_MASK) || inst->ignore_culling ||
				!shader->mesh_bound_hiz_safe || shader->uses_point_size || shader->wireframe) {
			continue;
		}
		const uint32_t indices = mesh_storage->mesh_surface_get_lod_index_count(surf->surface, info.lod_index);
		const uint32_t count = indices ? indices : mesh_storage->mesh_surface_get_vertex_count(surf->surface);
		const uint32_t offset = visible_draws->add_surface(inst->transformed_aabb, count, indices != 0);
		if (offset == 0) {
			continue;
		}
		if (!any) {
			visible_screen_readers.resize_initialized(alpha.elements.size());
			any = true;
		}
		visible_screen_readers[i] = offset;
	}
	return any;
}

void RenderForwardClustered::_draw_visible_screen_readers(RenderListParameters &r_params) const {
	if (!visible_screen_readers.is_empty()) {
		r_params.visible_args_offsets = visible_screen_readers.ptr();
		r_params.visible_args = visible_draws->get_args_buffer();
	}
}

void RenderForwardClustered::_render_refraction_second_layer(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_rb, const Ref<RenderBufferDataForwardClustered> &p_rb_data, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_color_pass_flags, bool p_reverse_cull, const SceneShaderForwardClustered::ShaderSpecialization &p_base_specialization, bool p_no_fog, const Size2i &p_screen_size, const Color &p_default_bg_color, float p_frag_coord_scale) {
	RD *rd = RD::get_singleton();
	RENDER_TIMESTAMP("Refraction Front Depth");
	rd->draw_command_begin_label("Render Refraction Second Layer");

	const Size2i size = p_rb->get_internal_size();
	// The opaque depth, as the depth texture copy: made already where a material reads it.
	if (!scene_state.used_depth_texture) {
		if (p_rb->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED) {
			static const int texture_multisamples[RSE::VIEWPORT_MSAA_MAX] = { 1, 2, 4, 8 };
			resolve_effects->resolve_depth(p_rb->get_depth_msaa(0), p_rb->get_depth_texture(0), size, texture_multisamples[p_rb->get_msaa_3d()]);
		}
		_render_buffers_ensure_depth_texture(p_render_data);
		_render_buffers_copy_depth_texture(p_render_data);
	}
	const RID opaque_depth = p_rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH);
	static const StringName peel_name = "peel_depth";
	if (!p_rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_name)) {
		p_rb->create_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_name, PEEL_DEPTH_FORMAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, RD::TEXTURE_SAMPLES_1, size);
	}
	const RID peel = p_rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_name);
	const RID peel_fb = FramebufferCacheRD::get_singleton()->get_cache(peel);
	RenderList &alpha = render_list[RENDER_LIST_ALPHA];
	const float lod_multiplier = p_render_data->scene_data->lod_distance_multiplier;
	const float lod_threshold = p_render_data->scene_data->screen_mesh_lod_threshold;

	// 1. Front depth.
	p_render_data->scene_data->peel_flags = RenderSceneDataRD::PEEL_FRONT;
	uint32_t ubo_index = _setup_environment(p_render_data, p_no_fog, p_screen_size, p_screen_size, p_default_bg_color, false, false, false, p_frag_coord_scale);
	peel_depth_bound = RID();
	RID pass_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, p_radiance_texture, p_samplers, ubo_index, true);
	// The surfaces' own materials, not the shared depth material a depth pass uses: only those know they read the
	// screen (SCREEN_TEXTURE_USED).
	peel_front_pass = true;
	{
		RenderListParameters params(alpha.elements.ptr(), alpha.element_info.ptr(), alpha.elements.size(), p_reverse_cull, PASS_MODE_DEPTH, 0, true, p_render_data->directional_light_soft_shadows, pass_set, false, Vector2(), lod_multiplier, lod_threshold, 1, 0, p_base_specialization);
		params.screen_readers_only = true; // the rest discard in these passes (SCREEN_TEXTURE_USED)
		_draw_visible_screen_readers(params);
		_render_peel_depth(&params, peel_fb, opaque_depth, size, p_render_data->render_region);
	}
	peel_front_pass = false;

	RENDER_TIMESTAMP("Refraction Second Depth");
	// 1b. The second layer's depth, for the transparent pass to tell whether the peeled copy where it samples shows
	// something behind it (and not, say, its own image as another surface's second layer).
	static const StringName peel_second_name = "peel_depth_second";
	if (!p_rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_second_name)) {
		p_rb->create_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_second_name, PEEL_DEPTH_FORMAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, RD::TEXTURE_SAMPLES_1, size);
	}
	const RID peel_second = p_rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_second_name);
	// Its own buffer: a depth pass discards below the threshold the colour passes carry (TRANSPARENT_PREPASS_THRESHOLD).
	p_render_data->scene_data->peel_flags = RenderSceneDataRD::PEEL_BEHIND;
	ubo_index = _setup_environment(p_render_data, p_no_fog, p_screen_size, p_screen_size, p_default_bg_color, false, false, false, p_frag_coord_scale);
	peel_depth_bound = peel;
	pass_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, p_radiance_texture, p_samplers, ubo_index, true);
	peel_depth_bound = RID();
	p_render_data->scene_data->peel_flags = 0;
	peel_front_pass = true;
	{
		RenderListParameters params(alpha.elements.ptr(), alpha.element_info.ptr(), alpha.elements.size(), p_reverse_cull, PASS_MODE_DEPTH, 0, true, p_render_data->directional_light_soft_shadows, pass_set, false, Vector2(), lod_multiplier, lod_threshold, 1, 0, p_base_specialization);
		params.screen_readers_only = true; // the rest discard in these passes (SCREEN_TEXTURE_USED)
		_draw_visible_screen_readers(params);
		_render_peel_depth(&params, FramebufferCacheRD::get_singleton()->get_cache(peel_second), opaque_depth, size, p_render_data->render_region);
	}
	peel_front_pass = false;

	// 2. The front layer, then the second layer over it, into the scene colour: the copy then holds, per pixel, the
	// nearest screen-reading layer behind the front one, or the front one where nothing is behind it (the pool beside
	// the stream, which the stream also refracts), or the opaque scene.
	const uint32_t color_flags = (p_color_pass_flags | uint32_t(COLOR_PASS_FLAG_TRANSPARENT)) & ~uint32_t(COLOR_PASS_FLAG_SEPARATE_SPECULAR | COLOR_PASS_FLAG_MOTION_VECTORS);
	const RID color_fb = p_rb_data->get_color_pass_fb(color_flags);
	// The front layer's shading on its own, for the transparent pass to reuse. Only what blend_mix draws over a cleared target
	// can be put over the scene from there, and not a surface drawn twice at one depth (a next pass) or at a depth of its own.
	bool reuse = !peel_shades_twice() && p_rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && p_rb->get_base_data_format() == RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	for (uint32_t i = 0; reuse && i < alpha.elements.size(); i++) {
		const GeometryInstanceSurfaceDataCache *surf = alpha.elements[i];
		if (!surf->is_refraction_layer()) {
			continue;
		}
		reuse = surf->shader->blend_mode == SceneShaderForwardClustered::ShaderData::BLEND_MODE_MIX && !surf->shader->writes_depth;
		for (const GeometryInstanceSurfaceDataCache *other = surf->owner->surface_caches; reuse && other; other = other->next) {
			reuse = other == surf || other->surface_index != surf->surface_index || !(other->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE);
		}
	}
	static const uint32_t print_reuse = MAX(0, OS::get_singleton()->get_environment("BERLENGA_PEEL_REUSE_STATS").to_int());
	static uint32_t reuse_frames = 0;
	const bool print_reuse_now = print_reuse && reuse_frames++ % print_reuse == 0;
	if (print_reuse_now) {
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		for (uint32_t i = 0; i < alpha.elements.size(); i++) {
			const GeometryInstanceSurfaceDataCache *surf = alpha.elements[i];
			if (!surf->is_refraction_layer()) {
				continue;
			}
			const uint32_t indices = mesh_storage->mesh_surface_get_lod_index_count(surf->surface, alpha.element_info[i].lod_index);
			const uint32_t vertices = mesh_storage->mesh_surface_get_vertex_count(surf->surface);
			print_line(vformat("PEEL_REUSE surface vertices=%d triangles=%d instances=%d bounds=%s", vertices, (indices ? indices : vertices) / 3, MAX(1u, uint32_t(surf->owner->instance_count)), String(surf->owner->transformed_aabb)));
		}
		if (!reuse) {
			print_line("PEEL_REUSE off for the whole frame: every pixel is shaded twice.");
		}
	}
	RID front_shade;
	if (reuse) {
		static const StringName front_shade_name = "peel_front_shade";
		if (!p_rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, front_shade_name)) {
			// The scene colour's own format and usage, so the surfaces draw with the pipelines they have.
			RD::TextureFormat front_format = rd->texture_get_format(p_rb->get_internal_texture(0));
			if (print_reuse) {
				front_format.usage_bits |= RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
			}
			p_rb->create_texture_from_format(RB_SCOPE_FORWARD_CLUSTERED, front_shade_name, front_format);
		}
		front_shade = p_rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, front_shade_name);
	}
	const uint32_t layer_flags[2] = { RenderSceneDataRD::PEEL_FRONT_COLOR, RenderSceneDataRD::PEEL_BEHIND };
	for (uint32_t layer : layer_flags) {
		RENDER_TIMESTAMP(layer == RenderSceneDataRD::PEEL_BEHIND ? "Render Refraction Second Layer" : "Refraction Front Layer");
		const bool keep = reuse && layer == RenderSceneDataRD::PEEL_FRONT_COLOR;
		// PEEL_ACTIVE with it: the front layer finds which of its lookups would read the peeled copy.
		p_render_data->scene_data->peel_flags = layer | (keep ? RenderSceneDataRD::PEEL_ACTIVE : 0);
		p_render_data->scene_data->opaque_prepass_threshold = TRANSPARENT_PREPASS_THRESHOLD;
		ubo_index = _setup_environment(p_render_data, p_no_fog, p_screen_size, p_screen_size, p_default_bg_color, false, false, false, p_frag_coord_scale);
		p_render_data->scene_data->opaque_prepass_threshold = 0.0f;
		peel_depth_bound = peel;
		peel_depth_second_bound = peel_second;
		pass_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, p_radiance_texture, p_samplers, ubo_index, true);
		peel_depth_bound = RID();
		peel_depth_second_bound = RID();
		p_render_data->scene_data->peel_flags = 0;
		RenderListParameters params(alpha.elements.ptr(), alpha.element_info.ptr(), alpha.elements.size(), p_reverse_cull, PASS_MODE_COLOR, color_flags, false, p_render_data->directional_light_soft_shadows, pass_set, false, Vector2(), lod_multiplier, lod_threshold, 1, 0, p_base_specialization);
		params.screen_readers_only = true; // the rest discard in these passes (SCREEN_TEXTURE_USED)
		_draw_visible_screen_readers(params);
		if (!keep) {
			_render_list_with_draw_list(&params, color_fb, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0u, p_render_data->render_region);
			continue;
		}
		const RID vrs = p_rb->has_texture(RB_SCOPE_VRS, RB_TEXTURE) ? p_rb->get_texture(RB_SCOPE_VRS, RB_TEXTURE) : RID();
		FramebufferCacheRD *framebuffers = FramebufferCacheRD::get_singleton();
		const RID front_fb = vrs.is_valid() ? framebuffers->get_cache_multiview(1, front_shade, RID(), RID(), p_rb->get_depth_texture(), vrs) : framebuffers->get_cache_multiview(1, front_shade, RID(), RID(), p_rb->get_depth_texture());
		_render_list_with_draw_list(&params, front_fb, RD::DRAW_CLEAR_COLOR_ALL, Vector<Color>({ Color(0.0f, 0.0f, 0.0f, 0.0f) }), 0.0f, 0u, p_render_data->render_region);
		copy_effects->blend_layer_over(front_shade, framebuffers->get_cache(p_rb->get_internal_texture(0)), p_render_data->render_region);
		if (print_reuse_now) {
			rd->texture_get_data_async(front_shade, 0, callable_mp_static(&_print_peel_reuse));
		}
	}
	RENDER_TIMESTAMP("Refraction Screen Copy");
	// 3. A second screen copy, with the second layer in it, beside the opaque one: a surface that is itself a second
	// layer somewhere must not refract its own image (peel_screen_ok(), scene_forward_clustered.glsl).
	if (p_rb->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED) {
		rd->texture_resolve_multisample(p_rb->get_color_msaa(0), p_rb->get_internal_texture(0));
	}
	static const StringName peel_screen_name = "peel_screen";
	const RID back = p_rb->get_back_buffer_texture();
	const StringName back_name = p_rb->has_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_COLOR) ? RB_TEX_BACK_COLOR : RB_TEX_BLUR_0;
	const RD::TextureFormat back_format = rd->texture_get_format(back);
	if (!p_rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_screen_name)) {
		p_rb->create_texture_from_format(RB_SCOPE_FORWARD_CLUSTERED, peel_screen_name, back_format);
	}
	const bool can_use_storage = _render_buffers_can_be_storage();
	const int mipmaps = int(back_format.mipmaps);
	// Dynamic resolution: only the rendered part (the region at the origin) is copied and mipped, as the screen copy
	// (_render_buffers_copy_screen_texture()); lookups reach it at the part's share of the UVs.
	const bool part = can_use_storage && p_render_data->render_region != Rect2i() && _region_is_rendered_part(p_render_data, p_rb);
	const Size2i copy_size = part ? p_render_data->render_region.size.min(size) : size;
	RID dest = p_rb->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, peel_screen_name, 0, 0);
	if (can_use_storage) {
		copy_effects->copy_to_rect(p_rb->get_internal_texture(0), dest, Rect2i(0, 0, copy_size.x, copy_size.y));
	} else {
		copy_effects->copy_to_fb_rect(p_rb->get_internal_texture(0), FramebufferCacheRD::get_singleton()->get_cache(dest), Rect2i(0, 0, size.x, size.y));
	}
	for (int i = 1; i < mipmaps; i++) {
		const RID source = dest;
		dest = p_rb->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, peel_screen_name, 0, i);
		Size2i msize = p_rb->get_texture_slice_size(RB_SCOPE_FORWARD_CLUSTERED, peel_screen_name, i);
		if (part) {
			msize = Size2i(MAX(1, copy_size.x >> i), MAX(1, copy_size.y >> i)).min(msize);
		}
		if (can_use_storage) {
			copy_effects->make_mipmap(source, dest, msize);
		} else {
			copy_effects->make_mipmap_raster(source, dest, msize);
		}
	}
	// The scene colour back to the opaque scene, so the transparent pass draws these surfaces once, not over
	// themselves (with MSAA the layers stay; refracting surfaces cover them).
	if (p_rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED) {
		const RID opaque = p_rb->get_texture_slice(RB_SCOPE_BUFFERS, back_name, 0, 0);
		if (can_use_storage) {
			copy_effects->copy_to_rect(opaque, p_rb->get_internal_texture(0), Rect2i(0, 0, copy_size.x, copy_size.y));
		} else {
			copy_effects->copy_to_fb_rect(opaque, FramebufferCacheRD::get_singleton()->get_cache(p_rb->get_internal_texture(0)), Rect2i(0, 0, size.x, size.y));
		}
	}
	peel_depth_bound = peel;
	peel_depth_second_bound = peel_second;
	peel_front_shade_bound = front_shade;
	peel_screen_bound = p_rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, peel_screen_name);
	rd->draw_command_end_label();
}

uint32_t RenderForwardClustered::_setup_environment(const RenderDataRD *p_render_data, bool p_no_fog, const Size2i &p_screen_size, const Size2 &p_viewport_size, const Color &p_default_bg_color, bool p_opaque_render_buffers, bool p_apply_alpha_multiplier, bool p_pancake_shadows, float p_frag_coord_scale) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	Ref<RenderSceneBuffersRD> rd = p_render_data->render_buffers;
	RID env = is_environment(p_render_data->environment) ? p_render_data->environment : RID();
	RID reflection_probe_instance = p_render_data->reflection_probe.is_valid() ? light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe) : RID();

	// May do this earlier in RenderSceneRenderRD::render_scene
	uint32_t uniform_buffer_index = scene_state.used_uniform_buffer_count;
	++scene_state.used_uniform_buffer_count;

	if (uniform_buffer_index >= scene_state.uniform_buffers.size()) {
		uint32_t from = scene_state.uniform_buffers.size();
		scene_state.uniform_buffers.resize(uniform_buffer_index + 1);
		for (uint32_t i = from; i < scene_state.uniform_buffers.size(); i++) {
			scene_state.uniform_buffers[i] = p_render_data->scene_data->create_uniform_buffer();
		}
	}

	p_render_data->scene_data->update_ubo(scene_state.uniform_buffers[uniform_buffer_index], get_debug_draw_mode(), env, reflection_probe_instance, p_render_data->camera_attributes, p_pancake_shadows, p_screen_size, p_viewport_size, p_default_bg_color, p_opaque_render_buffers, p_apply_alpha_multiplier);

	// now do implementation UBO

	scene_state.ubo.cluster_shift = Math::get_shift_from_power_of_2(p_render_data->cluster_size);
	scene_state.ubo.frag_coord_scale = p_frag_coord_scale;
	scene_state.ubo.max_cluster_element_count_div_32 = p_render_data->cluster_max_elements / 32;
	{
		uint32_t cluster_screen_width = Math::division_round_up((uint32_t)p_screen_size.width, p_render_data->cluster_size);
		uint32_t cluster_screen_height = Math::division_round_up((uint32_t)p_screen_size.height, p_render_data->cluster_size);
		scene_state.ubo.cluster_type_size = cluster_screen_width * cluster_screen_height * (scene_state.ubo.max_cluster_element_count_div_32 + 32);
		scene_state.ubo.cluster_width = cluster_screen_width;
	}

	scene_state.ubo.gi_upscale_for_msaa = false;
	scene_state.ubo.volumetric_fog_enabled = false;

	scene_state.ubo.pt_light_cache_enabled = pt_light_cache.enabled;
	scene_state.ubo.pt_light_cache_near = pt_light_cache.z_near;
	scene_state.ubo.pt_light_cache_inv_log = 1.0f / Math::log(MAX(pt_light_cache.z_far / pt_light_cache.z_near, 1.0001f));
	scene_state.ubo.pt_particle_anisotropy = pt_light_cache.particle_anisotropy;

	if (rd.is_valid()) {
		if (rd->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED) {
			scene_state.ubo.gi_upscale_for_msaa = true;
		}

		Ref<RendererRD::Fog::VolumetricFog> fog = RendererRD::Fog::get_active(rd.ptr(), p_render_data->environment);
		if (fog.is_valid()) {
			scene_state.ubo.volumetric_fog_enabled = true;
			float fog_end = fog->length;
			if (fog_end > 0.0) {
				scene_state.ubo.volumetric_fog_inv_length = 1.0 / fog_end;
			} else {
				scene_state.ubo.volumetric_fog_inv_length = 1.0;
			}

			float fog_detail_spread = fog->spread; //reverse lookup
			if (fog_detail_spread > 0.0) {
				scene_state.ubo.volumetric_fog_detail_spread = 1.0 / fog_detail_spread;
			} else {
				scene_state.ubo.volumetric_fog_detail_spread = 1.0;
			}
		}
	}

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
		scene_state.ubo.ss_effects_flags = 0;
	} else if (p_render_data->reflection_probe.is_null() && is_environment(p_render_data->environment)) {
		scene_state.ubo.ssao_ao_affect = environment_get_ssao_ao_channel_affect(p_render_data->environment);
		scene_state.ubo.ssao_light_affect = environment_get_ssao_direct_light_affect(p_render_data->environment);
		uint32_t ss_flags = 0;
		if (p_opaque_render_buffers) {
			ss_flags |= environment_get_ssao_enabled(p_render_data->environment) ? (1 << 0) : 0;
			ss_flags |= environment_get_ssil_enabled(p_render_data->environment) ? (1 << 1) : 0;
			ss_flags |= environment_get_ssr_enabled(p_render_data->environment) ? (1 << 2) : 0;

			if (rd.is_valid()) {
				Ref<RenderBufferDataForwardClustered> rb_data;
				if (rd->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
					rb_data = rd->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
					ss_flags |= (rb_data.is_valid() && !rb_data->ss_effects_data.ssr.half_size) ? (1 << 3) : 0;
				}
			}
		}
		ss_flags |= p_opaque_render_buffers && _rt_gi_wanted(p_render_data) ? (1 << 4) : 0;
		scene_state.ubo.ss_effects_flags = ss_flags;
	} else {
		scene_state.ubo.ss_effects_flags = 0;
	}

	if (uniform_buffer_index >= scene_state.implementation_uniform_buffers.size()) {
		uint32_t from = scene_state.implementation_uniform_buffers.size();
		scene_state.implementation_uniform_buffers.resize(uniform_buffer_index + 1);
		for (uint32_t i = from; i < scene_state.implementation_uniform_buffers.size(); i++) {
			scene_state.implementation_uniform_buffers[i] = RD::get_singleton()->uniform_buffer_create(sizeof(SceneState::UBO));
		}
	}

	RD::get_singleton()->buffer_update(scene_state.implementation_uniform_buffers[uniform_buffer_index], 0, sizeof(SceneState::UBO), &scene_state.ubo);

	return uniform_buffer_index;
}

void RenderForwardClustered::SceneState::grow_instance_buffer(RenderListType p_render_list, uint32_t p_req_element_count, bool p_append) {
	// BERLENGA_INSTANCE_APPEND_REMAP=1 (tests): every append maps a new buffer, as a list that outgrows its buffer
	// mid-frame does (the elements already filled must come back unchanged; Precheck's shadow append smoke).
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

// Room for p_count more records from p_offset on, mapped. False: a new buffer was mapped and the records before p_offset
// are not in it.
bool RenderForwardClustered::_map_instance_data(RenderListType p_render_list, uint32_t p_offset, uint32_t p_count) {
	// If p_offset == 0, grow_instance_buffer resets and increment the buffer.
	// If this behavior ever changes, _render_shadow_begin may need to change.
	scene_state.grow_instance_buffer(p_render_list, p_offset + p_count, p_offset != 0u);
	const bool mirrored = p_render_list == RENDER_LIST_SECONDARY;
	if (mirrored) {
		scene_state.secondary_mirror.resize(p_offset + p_count);
	}
	if (!scene_state.curr_gpu_ptr[p_render_list] && p_offset + p_count > 0u) {
		// A new buffer was mapped (a larger one, or the next in the ring): the elements before this fill come back from
		// the mirror as they were filled, for the view they were filled for. An append of none maps too: the draws before it
		// read this buffer.
		scene_state.curr_gpu_ptr[p_render_list] = reinterpret_cast<SceneState::InstanceData *>(scene_state.instance_buffer[p_render_list].map_raw_for_upload(0u));
		if (p_offset > 0u) {
			if (!mirrored) {
				return false;
			}
			memcpy(scene_state.curr_gpu_ptr[p_render_list], scene_state.secondary_mirror.ptr(), p_offset * sizeof(SceneState::InstanceData));
		}
	}
	return true;
}

// A surface's record in the instance buffer, as every view draws it (what a view adds, its cull lists, is
// _fill_instance_data()'s).
void RenderForwardClustered::_make_instance_data(const GeometryInstanceSurfaceDataCache *p_surface, SceneState::InstanceData &r_data) const {
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	if (likely(inst->store_transform_cache)) {
		RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->transform, r_data.transform);
		RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->prev_transform, r_data.prev_transform);

#ifdef REAL_T_IS_DOUBLE
		// Split the origin into two components, the float approximation and the missing precision.
		// In the shader we will combine these back together to restore the lost precision.
		RendererRD::MaterialStorage::split_double(inst->transform.origin.x, &r_data.transform[3], &r_data.model_precision[0]);
		RendererRD::MaterialStorage::split_double(inst->transform.origin.y, &r_data.transform[7], &r_data.model_precision[1]);
		RendererRD::MaterialStorage::split_double(inst->transform.origin.z, &r_data.transform[11], &r_data.model_precision[2]);
		RendererRD::MaterialStorage::split_double(inst->prev_transform.origin.x, &r_data.prev_transform[3], &r_data.prev_model_precision[0]);
		RendererRD::MaterialStorage::split_double(inst->prev_transform.origin.y, &r_data.prev_transform[7], &r_data.prev_model_precision[1]);
		RendererRD::MaterialStorage::split_double(inst->prev_transform.origin.z, &r_data.prev_transform[11], &r_data.prev_model_precision[2]);
#endif
	} else {
		RendererRD::MaterialStorage::store_transform_transposed_3x4(Transform3D(), r_data.transform);
		RendererRD::MaterialStorage::store_transform_transposed_3x4(Transform3D(), r_data.prev_transform);
#ifdef REAL_T_IS_DOUBLE
		memset(r_data.model_precision, 0, sizeof(r_data.model_precision));
		memset(r_data.prev_model_precision, 0, sizeof(r_data.prev_model_precision));
#endif
	}

	r_data.flags = inst->flags_cache | fill_instance_flags_or;
	r_data.gi_offset = inst->gi_offset_cache;
	r_data.layer_mask = inst->layer_mask;
	r_data.instance_uniforms_ofs = uint32_t(inst->shader_uniforms_offset);
	r_data.set_lightmap_uv_scale(inst->lightmap_uv_scale);

	AABB surface_aabb = AABB(Vector3(0.0, 0.0, 0.0), Vector3(1.0, 1.0, 1.0));
	const bool raster_diced = p_surface->is_raster_diced();
	uint64_t format = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_format(p_surface->surface);
	Vector4 uv_scale = Vector4(0.0, 0.0, 0.0, 0.0);

	// A dice mesh is uncompressed whatever its source.
	if ((format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) && !raster_diced) {
		surface_aabb = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_aabb(p_surface->surface);
		uv_scale = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_uv_scale(p_surface->surface);
	}

	uint32_t material_feedback_index = UINT32_MAX;
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	if (p_surface->material->material_feedback_rid.is_valid() && TextureStreaming::get_singleton()) {
		material_feedback_index = TextureStreaming::get_singleton()->feedback_buffer_material_index(p_surface->material->material_feedback_rid);
	}
#endif

	r_data.set_compressed_aabb(surface_aabb);
	r_data.material_feedback_index = material_feedback_index;
	if (raster_diced) {
		r_data.flags |= INSTANCE_DATA_FLAG_DICED;
	}
	r_data.set_uv_scale(uv_scale);
}

void RenderForwardClustered::_fill_instance_data(RenderListType p_render_list, int *p_render_info, uint32_t p_offset, int32_t p_max_elements, bool p_update_buffer) {
	RenderList *rl = &render_list[p_render_list];
	uint32_t element_total = p_max_elements >= 0 ? uint32_t(p_max_elements) : rl->elements.size();

	rl->element_info.resize(p_offset + element_total);

	if (!_map_instance_data(p_render_list, p_offset, element_total)) {
		element_total += p_offset; // No mirror (a list only filled whole): fill it from the start again.
		p_offset = 0u;
	}
	SceneState::InstanceData *mirror = p_render_list == RENDER_LIST_SECONDARY ? scene_state.secondary_mirror.ptr() : nullptr;

	if (p_render_info) {
		p_render_info[RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += element_total;
	}

	mm_cull.list_blended = p_render_list == RENDER_LIST_ALPHA;
	uint32_t repeats = 0;
	GeometryInstanceSurfaceDataCache *prev_surface = nullptr;
	for (uint32_t i = 0; i < element_total; i++) {
		GeometryInstanceSurfaceDataCache *surface = rl->elements[i + p_offset];
		GeometryInstanceForwardClustered *inst = surface->owner;

		SceneState::InstanceData instance_data;
		_make_instance_data(surface, instance_data);
		const bool raster_diced = surface->is_raster_diced();

		// MultiMesh culling (docs/ideas/gpu-driven-plants.md, step 2): the pad holds 1 + the job's index list offset, which
		// the vertex stage reads its record through; 0 draws every record.
		uint32_t cull_list_offset = 0;
		uint32_t cull_bands = 1;
		uint32_t cull_job = 0xFFFFFFFF;
		mm_cull.element_multi_view = false;
		uint32_t cull_band_levels = 0;
		// As its commands were written: mesh_surface_use_buffers() below can give the surface its joined index array since.
		bool joined_levels = false;
		// Step 4 of geometry streaming: a streamed surface draws from its pages (its own cluster LOD); a MultiMesh's copies
		// walk the records its cull job keeps.
		// Mesh parts under MultiMesh records (PR 537) stay on the vertex path: the page traversal does not decode records x
		// part records.
		// Dice meshes and the ranges of copies round them are drawn whole, by record: no cull list, pages or clusters.
		const bool diced = raster_diced || surface->has_raster_dice_copies();
		const bool paged = !diced && !inst->is_mesh_part() && _pages_wanted(surface);
		uint32_t cull_command = diced ? 0 : _mm_cull_element(surface, surface->sort.lod_index, cull_list_offset, cull_bands, cull_job, cull_band_levels, joined_levels, paged);
		bool multi_view = cull_command && mm_cull.element_multi_view;
		mm_cull.element_multi_view = false;
		// Step 5: a big mesh at full detail draws by the clusters that survive (a MultiMesh's from its band 0 list).
		uint32_t cluster_bands = 0;
		const uint32_t page_job = !paged ? 0 : (cull_command ? (multi_view ? 0 : _pages_element(surface, cull_command, cull_bands)) : ((inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) ? 0 : _pages_element(surface)));
		if (paged && !page_job && cull_command) {
			// Off the page path in this view (its surface still warming up, its record spilled, or a multi-view job):
			// the paged job (one band, no occlusion) only fed the traversal, and the vertex path draws from a cull job
			// made for it, as for a surface that was never paged.
			cull_bands = 1;
			cull_band_levels = 0;
			cull_job = 0xFFFFFFFF;
			cull_command = _mm_cull_element(surface, surface->sort.lod_index, cull_list_offset, cull_bands, cull_job, cull_band_levels, joined_levels, false);
			multi_view = cull_command && mm_cull.element_multi_view;
			mm_cull.element_multi_view = false;
		}
		if (multi_view) {
			instance_data.flags |= INSTANCE_DATA_FLAG_SHADOW_VIEW_FROM_CULL; // Each record's cascade from its list entry.
		}
		if (!page_job) {
			// Mesh buffer residency (geometry-streaming-pool.md "Step 5c"): a surface off the page path draws from its
			// buffers, made again here (before any draw list) if they were released.
			RendererRD::MeshStorage::get_singleton()->mesh_surface_use_buffers(surface->surface);
		}
		const uint32_t cluster_job = !diced && !page_job && (cull_command || !(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH)) ? _mm_cluster_element(surface, surface->sort.lod_index, cull_command ? cull_job : 0xFFFFFFFF, cull_command ? cull_bands : 1, cull_command ? cull_band_levels : 0, cluster_bands) : 0;
		const uint32_t cull_list = cull_command ? cull_list_offset + 1 : 0;
		// The camera's opaque list: a lone mesh's cluster draws for the visibility resolve and the software rasterizer.
		if (cluster_job != 0 && cluster_bands == 1 && software_raster.view && p_render_list == RENDER_LIST_OPAQUE) {
			_software_raster_element(surface, cluster_job, i + p_offset, instance_data.flags);
		}
		_mm_visible_note(surface, cull_command, cull_job, cluster_job);
		memcpy(&instance_data.compressed_aabb_position[3], &cull_list, sizeof(uint32_t));

		scene_state.curr_gpu_ptr[p_render_list][i + p_offset] = instance_data;
		if (mirror) {
			mirror[i + p_offset] = instance_data;
		}
		if (fill_instance_capture && i + p_offset >= fill_instance_capture_from) {
			(*fill_instance_capture)[i + p_offset - fill_instance_capture_from] = instance_data;
		}

		const bool cant_repeat = instance_data.flags & INSTANCE_DATA_FLAG_MULTIMESH || inst->mesh_instance.is_valid() || cluster_job != 0 || page_job != 0 || raster_diced;

		if (prev_surface != nullptr && !cant_repeat && prev_surface->sort.sort_key1 == surface->sort.sort_key1 && prev_surface->sort.sort_key2 == surface->sort.sort_key2 && prev_surface->material == surface->material && prev_surface->region_off == surface->region_off && prev_surface->color_region_off == surface->color_region_off && prev_surface->is_color_split() == surface->is_color_split() && inst->mirror == prev_surface->owner->mirror && repeats < RenderElementInfo::MAX_REPEATS) {
			//this element is the same as the previous one, count repeats to draw it using instancing
			repeats++;
		} else {
			if (repeats > 0) {
				for (uint32_t j = 1; j <= repeats; j++) {
					rl->element_info[p_offset + i - j].repeat = j;
				}
			}
			repeats = 1;
			if (p_render_info) {
				p_render_info[RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME]++;
			}
		}

		RenderElementInfo &element_info = rl->element_info[p_offset + i];

		element_info.value = uint32_t(surface->sort.sort_key1 & 0xFFF);
		element_info.cull_command = cull_command;
		element_info.cluster_job = cluster_job;
		element_info.page_job = page_job;
		if (page_job != 0 && p_render_list == RENDER_LIST_OPAQUE) {
			scene_state.paged_surfaces++;
		}
		element_info.cull_bands = cull_command ? cull_bands : 1;
		element_info.cluster_bands = cluster_bands;
		element_info.cull_band_levels = cull_command ? cull_band_levels : 0;
		element_info.resolve_bits = 0;
		element_info.resolve_request = 0;
		element_info.joined_levels = cull_command && joined_levels;
		if (visibility_resolve.list_records && (inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH)) {
			const uint64_t fill_from = _visibility_stats_enabled() ? OS::get_singleton()->get_ticks_usec() : 0;
			element_info.resolve_bits = _visibility_resolve_records(surface, element_info, i + p_offset);
			visibility_resolve.fill_usec += fill_from ? OS::get_singleton()->get_ticks_usec() - fill_from : 0;
			if (cull_command) {
				mm_cull.job_resolved.resize_initialized(mm_cull.jobs.size());
				mm_cull.job_resolved[cull_job] |= element_info.resolve_bits ? 1 : 2;
			}
			for (uint32_t b = 0; b < cluster_bands && element_info.resolve_bits; b++) {
				mm_cull.cluster_jobs[cluster_job - 1 + b].flags |= 128;
			}
		}

		if (cant_repeat) {
			prev_surface = nullptr;
		} else {
			prev_surface = surface;
		}
	}

	if (repeats > 0) {
		for (uint32_t j = 1; j <= repeats; j++) {
			rl->element_info[p_offset + element_total - j].repeat = j;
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

// The scale mesh_surface_get_lod_start() takes a level's drop distance by (RenderingServer::
// mesh_surface_set_lod_drop_distances()), 0 when the setting is off. The shader's own shrinking knows no LOD bias, so a
// bias under 1 must not bring the distance nearer. A level picked for a whole MultiMesh also counts its largest record
// (lod_record_scale); the culling jobs count each record's own scale.
float RenderForwardClustered::_lod_drop_scale(const GeometryInstanceForwardClustered *p_instance) {
	return GLOBAL_GET_CACHED(bool, "rendering/mesh_lod/lod_change/shader_dropped_triangles") ? p_instance->lod_model_scale * MAX(p_instance->lod_bias, 1.0f) : 0.0f;
}

void RenderForwardClustered::_fill_render_list(RenderListType p_render_list, const RenderDataRD *p_render_data, PassMode p_pass_mode, bool p_using_sdfgi, bool p_using_opaque_gi, bool p_using_motion_pass, bool p_append, bool p_alpha_only, bool p_screen_overlays_only) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();

	if (p_render_list == RENDER_LIST_OPAQUE) {
		scene_state.used_sss = false;
		scene_state.used_screen_texture = false;
		scene_state.used_normal_texture = false;
		scene_state.used_depth_texture = false;
		scene_state.used_lightmap = false;
		scene_state.used_opaque_stencil = false;
		scene_state.used_depth_first = false;
		scene_state.used_stencil = false;
		scene_state.used_thin_casters = false;
		scene_state.color_splits = 0;
		scene_state.color_offers = 0;
		scene_state.color_wholes = 0;
	}
	uint32_t lightmap_captures_used = 0;
	const bool using_rtgi = p_using_opaque_gi && _rt_gi_wanted(p_render_data);

	Plane near_plane = Plane(-p_render_data->scene_data->cam_transform.basis.get_column(Vector3::AXIS_Z), p_render_data->scene_data->cam_transform.origin);
	near_plane.d += p_render_data->scene_data->cam_projection.get_z_near();
	float z_max = p_render_data->scene_data->cam_projection.get_z_far() - p_render_data->scene_data->cam_projection.get_z_near();

	RenderList *rl = &render_list[p_render_list];
	_update_dirty_geometry_instances();

	if (!p_append) {
		rl->clear();
		if (p_render_list == RENDER_LIST_OPAQUE) {
			// Opaque fills motion, alpha and OIT lists.
			render_list[RENDER_LIST_MOTION].clear();
			render_list[RENDER_LIST_ALPHA].clear();
			render_list[RENDER_LIST_OIT].clear();
		}
	}

	// The camera cut-out's reach (CameraCutoutReach): a draw out of it takes the shared depth material in the prepass.
	// Bench A/B in one build (BERLENGA_CUTOUT_REACH, read once): 1 (default) tests each draw's reach; 0 keeps every
	// cut-out draw on its discard (as before the reach test); 2 compiles the discard out of every draw (no cut at
	// all: the cost floor without the cut-out, for measuring only).
	static const int cutout_reach_mode = OS::get_singleton()->has_environment("BERLENGA_CUTOUT_REACH") ? OS::get_singleton()->get_environment("BERLENGA_CUTOUT_REACH").to_int() : 1;
	CameraCutoutReach cutout;
	if (p_render_list == RENDER_LIST_OPAQUE && !p_append && p_render_data->scene_data->view_count == 1) {
		cutout.setup(p_render_data->scene_data);
	}
	// Only the camera's own opaque list sets the reach: the shadow lists are filled after it and before its depth
	// prepass (_pre_opaque_render), and must leave it as it is. Several views keep every cut-out on its own shader.
	const bool cutout_fill = p_render_list == RENDER_LIST_OPAQUE && !p_append;
	const bool cutout_test = cutout_fill && p_render_data->scene_data->view_count == 1;
	uint32_t cutout_out_of_reach = 0;
	uint32_t cutouts = 0;
	uint32_t cutouts_tested = 0;
	uint32_t gated = 0;
	uint32_t gated_off = 0;
	const bool region_gates = GLOBAL_GET_CACHED(bool, "rendering/shading/region_gates");
	const bool dithered_fade = GLOBAL_GET_CACHED(bool, "rendering/visibility_range/dithered_fade");

	//fill list

	for (int i = 0; i < (int)p_render_data->instances->size(); i++) {
		GeometryInstanceForwardClustered *inst = static_cast<GeometryInstanceForwardClustered *>((*p_render_data->instances)[i]);
		if (inst->ray_only) {
			continue; // A plant's far planes (mesh_set_parts_ray_planes()): raster draws its parts or its impostor.
		}

		if (!cutout_fill) {
			// (another list: the camera's reach stays)
		} else if (!cutout_test || cutout_reach_mode == 0) {
			inst->in_camera_cutout = true;
		} else {
			inst->in_camera_cutout = cutout_reach_mode != 2 && cutout.reaches(inst->transformed_aabb);
			cutout_out_of_reach += inst->in_camera_cutout ? 0 : 1;
		}

		if (p_screen_overlays_only) {
			// Path-traced transparency: everything but the screen overlays is in the TLAS (render_forward_clustered_pt.cpp).
			bool has_overlay = false;
			for (const GeometryInstanceSurfaceDataCache *s = inst->surface_caches; s; s = s->next) {
				if (s->shader && s->shader->is_screen_overlay()) {
					has_overlay = true;
					break;
				}
			}
			if (!has_overlay) {
				continue;
			}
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
		bool uses_gi = false;
		bool uses_motion = false;
		float fade_alpha = 1.0;
		if (p_pass_mode == PASS_MODE_COLOR) {
			inst->dither_fade = false;
		}

		// A MultiMesh whose records fade per record on the GPU (step 4) stays opaque: the cull pass dithers each record.
		if ((inst->fade_near || inst->fade_far) && !inst->fade_records_only && !_mm_cull_record_ranges(inst)) {
			float fade_dist = inst->transformed_aabb.get_center().distance_to(p_render_data->scene_data->cam_transform.origin);
			// Use `smoothstep()` to make opacity changes more gradual and less noticeable to the player.
			if (inst->fade_far && fade_dist > inst->fade_far_begin) {
				fade_alpha = Math::smoothstep(0.0f, 1.0f, 1.0f - (fade_dist - inst->fade_far_begin) / (inst->fade_far_end - inst->fade_far_begin));
			} else if (inst->fade_near && fade_dist < inst->fade_near_end) {
				fade_alpha = Math::smoothstep(0.0f, 1.0f, (fade_dist - inst->fade_near_begin) / (inst->fade_near_end - inst->fade_near_begin));
			}
		}

		fade_alpha *= inst->force_alpha * inst->parent_fade_alpha;

		flags = (flags & ~INSTANCE_DATA_FLAGS_FADE_MASK) | (uint32_t(fade_alpha * 255.0) << INSTANCE_DATA_FLAGS_FADE_SHIFT);

		if (p_render_list == RENDER_LIST_OPAQUE) {
			// Detect if object moved since last frame.
			if (p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || p_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI || p_pass_mode == PASS_MODE_COLOR) {
				bool transform_changed = inst->transform_status == GeometryInstanceForwardClustered::TransformStatus::MOVED;
				bool has_mesh_instance = inst->mesh_instance.is_valid();
				bool uses_particles = inst->base_flags & INSTANCE_DATA_FLAG_PARTICLES;
				bool is_multimesh_with_motion = !uses_particles && (inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) && mesh_storage->_multimesh_uses_motion_vectors_offsets(inst->data->base);
				bool is_dynamic = transform_changed || has_mesh_instance || uses_particles || is_multimesh_with_motion;
				if (p_pass_mode == PASS_MODE_COLOR && p_using_motion_pass) {
					uses_motion = is_dynamic;
				} else if (is_dynamic) {
					flags |= INSTANCE_DATA_FLAGS_DYNAMIC;
				}
			}

			// Age-out is handled in the pre-pass (_age_out_motion_vectors) which
			// covers both raster-only and RT-only instances before this loop runs.

			// Alpha-only (RT path): skip instances with no transparent/fading
			// surfaces; opaque geometry is in the TLAS. Uses rt_pass_flags so
			// `#if defined(RT)` overrides are honored.
			if (p_alpha_only && fade_alpha >= FADE_ALPHA_PASS_THRESHOLD) {
				bool has_alpha_surface = false;
				const GeometryInstanceSurfaceDataCache *s = inst->surface_caches;
				while (s) {
					if (s->rt_pass_flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA) {
						has_alpha_surface = true;
						break;
					}
					s = s->next;
				}
				if (!has_alpha_surface) {
					continue;
				}
			}

			// Setup GI.
			if (inst->lightmap_instance.is_valid()) {
				// find index of the lightmap_instance of the instance being rendered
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

			} else {
				if (p_using_opaque_gi) {
					flags |= INSTANCE_DATA_FLAG_USE_GI_BUFFERS;
				}

				if (inst->voxel_gi_instances[0].is_valid()) {
					uint32_t probe0_index = 0xFFFF;
					uint32_t probe1_index = 0xFFFF;

					for (uint32_t j = 0; j < scene_state.voxelgis_used; j++) {
						if (scene_state.voxelgi_ids[j] == inst->voxel_gi_instances[0]) {
							probe0_index = j;
						} else if (scene_state.voxelgi_ids[j] == inst->voxel_gi_instances[1]) {
							probe1_index = j;
						}
					}

					if (probe0_index == 0xFFFF && probe1_index != 0xFFFF) {
						//0 must always exist if a probe exists
						SWAP(probe0_index, probe1_index);
					}

					inst->gi_offset_cache = probe0_index | (probe1_index << 16);
					flags |= INSTANCE_DATA_FLAG_USE_VOXEL_GI;
					uses_gi = true;
				} else {
					if (p_using_sdfgi && inst->can_sdfgi) {
						flags |= INSTANCE_DATA_FLAG_USE_SDFGI;
						uses_gi = true;
					}
					inst->gi_offset_cache = 0xFFFFFFFF;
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

		// Motion-vector age-out is handled in the pre-pass (_age_out_motion_vectors),
		// which covers both raster-only and RT-only instances before this loop runs.

		while (surf) {
			if (surf->color_material && !surf->color_ready && p_render_list == RENDER_LIST_OPAQUE) {
				// What its draws can't do without: the ubershaders, and of the surface's own shader those of the pixels left over
				// from a split. Any other pipeline still compiling (a specialised one, another pass's) must not hold it up: a large
				// ground shader's kept the split off for the first minutes of a launch.
				using PipelineKey = SceneShaderForwardClustered::ShaderData::PipelineKey;
				const auto general = [](const PipelineKey &p_key) { return p_key.ubershader != 0; };
				const auto rest = [](const PipelineKey &p_key) { return p_key.ubershader != 0 && p_key.color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_REST; };
				SceneShaderForwardClustered::ShaderData *color_shader = surf->color_material->shader_data;
				surf->color_ready = !color_shader->pipeline_hash_map.has_compilations_pending(general) && (!surf->pick_material || (!surf->pick_material->shader_data->pipeline_hash_map.has_compilations_pending(general) && !surf->shader->pipeline_hash_map.has_compilations_pending(rest)));
				color_shader->log_color_ready(surf->color_ready, surf->pick_material != nullptr);
			}
			if (p_render_list == RENDER_LIST_OPAQUE) {
				surf->region_off = region_gates && surf->shader ? surf->shader->region_off(inst->transformed_aabb) : 0;
				surf->color_region_off = surf->get_color_shader() == surf->shader ? surf->region_off : (region_gates ? surf->get_color_shader()->region_off(inst->transformed_aabb) : 0);
				const bool cutout = surf->shader && (surf->shader->uses_alpha_clip || (surf->shader->uses_discard && !surf->shader->discard_only_camera_cutout));
				cutouts += cutout;
				cutouts_tested += cutout && surf->shader->uses_alpha_antialiasing;
				gated += surf->shader && surf->get_color_shader()->region_gates != 0;
				gated_off += surf->color_region_off != 0;
			}
			surf->sort.uses_forward_gi = 0;
			surf->sort.uses_lightmap = 0;

			// LOD. A shadow pass draws its own surface (_render_list_template()): the shadow-only levels of a shadow mesh in the
			// surface's own format (surface_shadow_only, plants' shadow texel levels), else the shadow mesh (surface_shadow),
			// with that surface's own LODs: a shadow-only LOD chain (GrassField3D's blades, docs/ideas/gpu-driven-plants.md,
			// step 5h) then falls with the cascade's texel. Shadow passes also take a surface's shadow-only levels (negative
			// edge lengths, rendering/mesh_lod/lod_change/shadow_only_meshes).
			static const bool shadow_levels = GLOBAL_GET("rendering/mesh_lod/lod_change/shadow_only_meshes");
			const bool shadow_lods = p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP;
			void *lod_surface = shadow_lods ? (surf->surface_shadow_only ? surf->surface_shadow_only : surf->surface_shadow) : surf->surface;
			if (p_render_data->scene_data->screen_mesh_lod_threshold > 0.0 && mesh_storage->mesh_surface_has_lod(lod_surface)) {
				uint32_t indices = 0;
				const RenderSceneDataRD *lod_scene = p_render_data->scene_data;
				float lod_floor = lod_scene->shadow_lod_floor;
				if (lod_scene->shadow_lod_multiplier > 0.0f) {
					// A lamp's shadow: or by the lamp's own texel, at the box's nearest point to it.
					const Vector3 gap = (inst->transformed_aabb.position - lod_scene->shadow_lod_eye).max(lod_scene->shadow_lod_eye - inst->transformed_aabb.get_end()).maxf(0.0);
					lod_floor = MAX(lod_floor, float(gap.length()) * lod_scene->shadow_lod_multiplier);
				}
				surf->sort.lod_index = mesh_storage->mesh_surface_get_lod(lod_surface, inst->lod_instance_scale(), MAX(lod_distance * lod_scene->lod_distance_multiplier, lod_floor), lod_scene->screen_mesh_lod_threshold, indices, shadow_levels && shadow_lods, lod_scene->cam_orthogonal ? 0.0f : _lod_drop_scale(inst) * inst->lod_record_scale, lod_scene->lod_distance_multiplier, lod_floor);
				if (p_render_data->render_info && !p_alpha_only) {
					indices = _indices_to_primitives(surf->primitive, indices);
					if (p_render_list == RENDER_LIST_OPAQUE) { //opaque
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += indices;
					} else if (p_render_list == RENDER_LIST_SECONDARY) { //shadow
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += indices;
					}
				}
			} else {
				surf->sort.lod_index = 0;
				if (p_render_data->render_info && !p_alpha_only) {
					// This does not include primitives rendered via indirect draw calls.
					uint32_t to_draw = mesh_storage->mesh_surface_get_vertices_drawn_count(surf->surface);
					to_draw = _indices_to_primitives(surf->primitive, to_draw);
					to_draw *= inst->instance_count;
					if (p_render_list == RENDER_LIST_OPAQUE) { //opaque
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += to_draw;
					} else if (p_render_list == RENDER_LIST_SECONDARY) { //shadow
						p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] += to_draw;
					}
				}
			}

			if (surf->sort.lod_index > 0 && !p_alpha_only && mesh_storage->mesh_surface_lod_draws_nothing(lod_surface, surf->sort.lod_index)) {
				if (p_pass_mode == PASS_MODE_COLOR) {
					surf->in_opaque_list = false;
					surf->prepass_motion = false;
					surf->color_motion = false;
				}
				mm_cull.empty_draws++;
				surf = surf->next;
				continue;
			}

			// ADD Element
			if (p_pass_mode == PASS_MODE_COLOR) {
#ifdef DEBUG_ENABLED
				bool force_alpha = unlikely(get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW);
#else
				bool force_alpha = false;
#endif

				if (fade_alpha < FADE_ALPHA_PASS_THRESHOLD) {
					// A visibility-range fade of an opaque surface is dithered in the opaque passes where the project asks for
					// it (sc_dither_fade); GeometryInstance3D.transparency and blended surfaces go through the alpha pass.
					if (dithered_fade && !p_alpha_only && inst->force_alpha >= FADE_ALPHA_PASS_THRESHOLD && !(surf->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
						inst->dither_fade = true;
					} else {
						force_alpha = true;
					}
				}

				// Alpha-only (RT) routes via rt_pass_flags so RT-overridden
				// surfaces stay out of the raster overlay; raster path uses flags.
				const uint32_t pass_flags = p_alpha_only ? surf->rt_pass_flags : surf->flags;

				surf->in_opaque_list = !p_alpha_only && !force_alpha && (pass_flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE));
				if (surf->in_opaque_list) {
					rl->add_element(surf);
					surf->depth_first = (pass_flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA) || inst->dither_fade || (inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) || _shader_may_discard(surf->shader);
					scene_state.used_depth_first = scene_state.used_depth_first || surf->depth_first;
				}

				if (!p_alpha_only) {
					surf->prepass_motion = false;
					surf->color_motion = false;
				}
				if (force_alpha || (pass_flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
					if (!force_alpha && !p_alpha_only && scene_state.oit_pass_available && (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_OIT)) {
						// Weighted-blended OIT: unsorted MRT sub-pass instead of the sorted alpha pass.
						surf->color_pass_inclusion_mask = COLOR_PASS_FLAG_OIT;
						render_list[RENDER_LIST_OIT].add_element(surf);
					} else {
						surf->color_pass_inclusion_mask = COLOR_PASS_FLAG_TRANSPARENT;
						render_list[RENDER_LIST_ALPHA].add_element(surf);
					}
					// The ray-traced GI buffers hold the light on what the depth prepass drew. A transparent surface that isn't in it
					// would take the light of the one behind: it keeps the raster ambient light and reflections instead.
					if (uses_gi || (using_rtgi && !surf->in_opaque_list)) {
						surf->sort.uses_forward_gi = 1;
					}
				} else if (p_using_motion_pass && (uses_motion || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_MOTION_VECTOR))) {
					if (scene_state.prepass_motion && !p_alpha_only) {
						// Step 3h: its prepass draw writes the motion vectors; its colour in the opaque pass.
						surf->color_pass_inclusion_mask = 0;
						surf->color_motion = scene_state.color_motion && (inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) && !(inst->base_flags & INSTANCE_DATA_FLAG_PARTICLES) && surf->shader && surf->shader->uses_vertex && !surf->shader->stencil_enabled && !surf->is_color_split(); // A stencil writer keeps its place in the sorted list.
						surf->prepass_motion = !surf->color_motion;
						scene_state.motion_surfaces[surf->color_motion ? 1 : 0]++;
					} else {
						surf->color_pass_inclusion_mask = COLOR_PASS_FLAG_MOTION_VECTORS;
						render_list[RENDER_LIST_MOTION].add_element(surf);
					}
				} else {
					surf->color_pass_inclusion_mask = 0;
				}

				if (uses_lightmap) {
					surf->sort.uses_lightmap = 1;
					scene_state.used_lightmap = true;
				}

				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SUBSURFACE_SCATTERING) {
					scene_state.used_sss = true;
				}
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE) {
					scene_state.used_screen_texture = true;
				}
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_NORMAL_TEXTURE) {
					scene_state.used_normal_texture = true;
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
				scene_state.color_splits += surf->is_color_split() && !surf->is_raster_diced() ? 1 : 0;
				scene_state.color_offers += surf->color_material ? 1 : 0;
				scene_state.color_wholes += surf->is_color_whole() ? 1 : 0;
				if ((surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL) && !force_alpha && (surf->flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE))) {
					scene_state.used_opaque_stencil = true;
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

			// A shadow keeps the nearest depth in any order, and the layer would only keep one mesh's copies from joining.
			// Its place holds what must keep them apart: a surface whose shadow is double-sided draws without culling.
			const bool shadow_pass = p_pass_mode == PASS_MODE_SHADOW || p_pass_mode == PASS_MODE_SHADOW_DP;
			surf->sort.depth_layer = shadow_pass ? uint32_t(bool(surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS)) : depth_layer;

			surf = surf->next;
		}
	}

	if (p_render_list == RENDER_LIST_OPAQUE && lightmap_captures_used) {
		RD::get_singleton()->buffer_update(scene_state.lightmap_capture_buffer, 0, sizeof(LightmapCaptureData) * lightmap_captures_used, scene_state.lightmap_captures);
	}

	if (cutout_fill) {
		scene_state.cutout_surfaces = cutouts;
		scene_state.cutout_surfaces_tested = cutouts_tested;
		if (perf_render_counted()) {
			perf_feature_set(PERF_GATED_SURFACES, gated);
			perf_feature_set(PERF_GATED_SURFACES_OFF, gated_off);
		}
	}

	// Once a run (and every 600 frames with --verbose): how many draws the camera cut-out reaches, for benches.
	if (cutout.on) {
		static uint64_t cutout_reports = 0;
		if (cutout_reports == 0 || (OS::get_singleton()->is_stdout_verbose() && cutout_reports % 600 == 0)) {
			print_line(vformat("Camera cut-out (BERLENGA_CUTOUT_REACH=%d): %d of %d instances out of reach, their cut-out discard compiled out (CAMERA_CUTOUT_REACH false).", cutout_reach_mode, cutout_reach_mode == 2 ? (int)p_render_data->instances->size() : (int)cutout_out_of_reach, (int)p_render_data->instances->size()));
		}
		cutout_reports++;
	}
}

void RenderForwardClustered::_setup_voxelgis(const PagedArray<RID> &p_voxelgis) {
	scene_state.voxelgis_used = MIN(p_voxelgis.size(), uint32_t(MAX_VOXEL_GI_INSTANCESS));
	for (uint32_t i = 0; i < scene_state.voxelgis_used; i++) {
		scene_state.voxelgi_ids[i] = p_voxelgis[i];
	}
}

void RenderForwardClustered::_setup_lightmaps(const RenderDataRD *p_render_data, const PagedArray<RID> &p_lightmaps, const Transform3D &p_cam_transform) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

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

/* SDFGI */

void RenderForwardClustered::_update_sdfgi(RenderDataRD *p_render_data) {
	if (p_render_data->sdfgi_update_data == nullptr) {
		return;
	}

	Ref<RenderSceneBuffersRD> rb;
	if (p_render_data && p_render_data->render_buffers.is_valid()) {
		rb = p_render_data->render_buffers;
	}

	if (rb.is_valid() && rb->has_custom_data(RB_SCOPE_SDFGI)) {
		RENDER_TIMESTAMP("Render SDFGI");
		Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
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
}

/* Debug */

void RenderForwardClustered::_debug_draw_cluster(Ref<RenderSceneBuffersRD> p_render_buffers) {
	if (p_render_buffers.is_valid() && current_cluster_builder != nullptr) {
		RSE::ViewportDebugDraw dd = get_debug_draw_mode();

		if (dd == RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_OMNI_LIGHTS || dd == RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_SPOT_LIGHTS || dd == RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_AREA_LIGHTS || dd == RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_DECALS || dd == RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_REFLECTION_PROBES) {
			ClusterBuilderRD::ElementType elem_type = ClusterBuilderRD::ELEMENT_TYPE_MAX;
			switch (dd) {
				case RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_OMNI_LIGHTS:
					elem_type = ClusterBuilderRD::ELEMENT_TYPE_OMNI_LIGHT;
					break;
				case RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_SPOT_LIGHTS:
					elem_type = ClusterBuilderRD::ELEMENT_TYPE_SPOT_LIGHT;
					break;
				case RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_AREA_LIGHTS:
					elem_type = ClusterBuilderRD::ELEMENT_TYPE_AREA_LIGHT;
					break;
				case RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_DECALS:
					elem_type = ClusterBuilderRD::ELEMENT_TYPE_DECAL;
					break;
				case RSE::VIEWPORT_DEBUG_DRAW_CLUSTER_REFLECTION_PROBES:
					elem_type = ClusterBuilderRD::ELEMENT_TYPE_REFLECTION_PROBE;
					break;
				default: {
				}
			}
			current_cluster_builder->debug(elem_type);
		}
	}
}

////////////////////////////////////////////////////////////////////////////////
// FOG SHADER

void RenderForwardClustered::_update_volumetric_fog(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const Projection &p_cam_projection, const Transform3D &p_cam_transform, const Transform3D &p_prev_cam_inv_transform, RID p_shadow_atlas, int p_directional_light_count, bool p_use_directional_shadows, int p_positional_light_count, int p_voxel_gi_count, const PagedArray<RID> &p_fog_volumes, const RendererRD::Fog::VolumetricFogRayQueryShadows *p_ray_query_shadows) {
	ERR_FAIL_COND(p_render_buffers.is_null());

	Ref<RenderBufferDataForwardClustered> rb_data = p_render_buffers->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	ERR_FAIL_COND(!p_render_buffers->has_custom_data(RB_SCOPE_GI));
	Ref<RendererRD::GI::RenderBuffersGI> rbgi = p_render_buffers->get_custom_data(RB_SCOPE_GI);

	Ref<RendererRD::GI::SDFGI> sdfgi;
	if (p_render_buffers->has_custom_data(RB_SCOPE_SDFGI)) {
		sdfgi = p_render_buffers->get_custom_data(RB_SCOPE_SDFGI);
	}

	Size2i size = p_render_buffers->get_internal_size();
	float ratio = float(size.x) / float((size.x + size.y) / 2);
	uint32_t target_width = uint32_t(float(get_volumetric_fog_size()) * ratio);
	uint32_t target_height = uint32_t(float(get_volumetric_fog_size()) / ratio);

	if (p_render_buffers->has_custom_data(RB_SCOPE_FOG)) {
		Ref<RendererRD::Fog::VolumetricFog> fog = p_render_buffers->get_custom_data(RB_SCOPE_FOG);
		//validate
		if (p_environment.is_null() || !environment_get_volumetric_fog_enabled(p_environment) || fog->width != target_width || fog->height != target_height || fog->depth != get_volumetric_fog_depth()) {
			p_render_buffers->set_custom_data(RB_SCOPE_FOG, Ref<RenderBufferCustomDataRD>());
		}
	}

	if (p_environment.is_null() || !environment_get_volumetric_fog_enabled(p_environment)) {
		//no reason to enable or update, bye
		return;
	}

	if (p_environment.is_valid() && environment_get_volumetric_fog_enabled(p_environment) && !p_render_buffers->has_custom_data(RB_SCOPE_FOG)) {
		//required volumetric fog but not existing, create
		Ref<RendererRD::Fog::VolumetricFog> fog;

		fog.instantiate();
		fog->init(Vector3i(target_width, target_height, get_volumetric_fog_depth()), sky.sky_shader.default_shader_rd);

		p_render_buffers->set_custom_data(RB_SCOPE_FOG, fog);
	}

	if (p_render_buffers->has_custom_data(RB_SCOPE_FOG)) {
		Ref<RendererRD::Fog::VolumetricFog> fog = p_render_buffers->get_custom_data(RB_SCOPE_FOG);

		RendererRD::Fog::VolumetricFogSettings settings;
		settings.rb_size = size;
		settings.render_size = p_render_buffers->get_render_size();
		// Where the per-pixel pass runs, in _render_scene() and under path tracing.
		settings.pixel_volumes = p_render_buffers->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && p_render_buffers->get_view_count() == 1 && p_render_buffers->get_base_data_format() == RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		settings.time = time;
		settings.is_using_radiance_octmap_array = is_using_radiance_octmap_array();
		settings.max_cluster_elements = RendererRD::LightStorage::get_singleton()->get_max_cluster_elements();
		settings.volumetric_fog_filter_active = get_volumetric_fog_filter_active();

		settings.shadow_sampler = shadow_sampler;
		settings.shadow_atlas_depth = RendererRD::LightStorage::get_singleton()->owns_shadow_atlas(p_shadow_atlas) ? RendererRD::LightStorage::get_singleton()->shadow_atlas_get_texture(p_shadow_atlas) : RID();
		settings.voxel_gi_buffer = rbgi->get_voxel_gi_buffer();
		settings.omni_light_buffer = RendererRD::LightStorage::get_singleton()->get_omni_light_buffer();
		settings.spot_light_buffer = RendererRD::LightStorage::get_singleton()->get_spot_light_buffer();
		settings.area_light_buffer = RendererRD::LightStorage::get_singleton()->get_area_light_buffer();
		settings.area_light_atlas = RendererRD::TextureStorage::get_singleton()->area_light_atlas_get_texture();
		settings.directional_shadow_depth = RendererRD::LightStorage::get_singleton()->directional_shadow_get_texture();
		settings.directional_light_buffer = RendererRD::LightStorage::get_singleton()->get_directional_light_buffer();

		settings.vfog = fog;
		settings.cluster_builder = rb_data->cluster_builder;
		settings.rbgi = rbgi;
		settings.sdfgi = sdfgi;
		settings.env = p_environment;
		settings.sky = &sky;
		settings.gi = &gi;
		settings.ray_query_shadows = p_ray_query_shadows;

		RendererRD::Fog::get_singleton()->volumetric_fog_update(settings, p_cam_projection, p_cam_transform, p_prev_cam_inv_transform, p_shadow_atlas, p_directional_light_count, p_use_directional_shadows, p_positional_light_count, p_voxel_gi_count, p_fog_volumes);
	}
}

/* Lighting */

void RenderForwardClustered::setup_added_reflection_probe(const Transform3D &p_transform, const Vector3 &p_half_size) {
	if (current_cluster_builder != nullptr) {
		current_cluster_builder->add_box(ClusterBuilderRD::BOX_TYPE_REFLECTION_PROBE, p_transform, p_half_size);
	}
}

void RenderForwardClustered::setup_added_light(const RSE::LightType p_type, const Transform3D &p_transform, float p_radius, float p_spot_aperture, const Vector2 &p_area_size) {
	if (current_cluster_builder != nullptr) {
		ClusterBuilderRD::LightType type;
		if (p_type == RSE::LIGHT_SPOT) {
			type = ClusterBuilderRD::LIGHT_TYPE_SPOT;
		} else if (p_type == RSE::LIGHT_OMNI) {
			type = ClusterBuilderRD::LIGHT_TYPE_OMNI;
		} else {
			type = ClusterBuilderRD::LIGHT_TYPE_AREA;
		}

		current_cluster_builder->add_light(type, p_transform, p_radius, p_spot_aperture, p_area_size);
	}
}

void RenderForwardClustered::setup_added_decal(const Transform3D &p_transform, const Vector3 &p_half_size) {
	if (current_cluster_builder != nullptr) {
		current_cluster_builder->add_box(ClusterBuilderRD::BOX_TYPE_DECAL, p_transform, p_half_size);
	}
}

/* Render scene */

void RenderForwardClustered::_process_ssao(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_render_buffers.is_null());
	ERR_FAIL_COND(p_environment.is_null());

	Ref<RenderBufferDataForwardClustered> rb_data = p_render_buffers->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	RENDER_TIMESTAMP("Process SSAO");

	RendererRD::SSEffects::SSAOSettings settings;
	settings.radius = environment_get_ssao_radius(p_environment);
	settings.intensity = environment_get_ssao_intensity(p_environment);
	settings.power = environment_get_ssao_power(p_environment);
	settings.detail = environment_get_ssao_detail(p_environment);
	settings.horizon = environment_get_ssao_horizon(p_environment);
	settings.sharpness = environment_get_ssao_sharpness(p_environment);
	settings.full_screen_size = p_render_buffers->get_internal_size();
	settings.render_size = p_render_buffers->get_render_size();

	ss_effects->ssao_allocate_buffers(p_render_buffers, rb_data->ss_effects_data.ssao, settings);

	for (uint32_t v = 0; v < p_render_buffers->get_view_count(); v++) {
		ss_effects->generate_ssao(p_render_buffers, rb_data->ss_effects_data.ssao, v, p_normal_buffers[v], p_projections[v], settings);
	}
}

void RenderForwardClustered::_process_ssil(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections, const Transform3D &p_transform) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_render_buffers.is_null());
	ERR_FAIL_COND(p_environment.is_null());

	Ref<RenderBufferDataForwardClustered> rb_data = p_render_buffers->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	RENDER_TIMESTAMP("Process SSIL");

	RendererRD::SSEffects::SSILSettings settings;
	settings.radius = environment_get_ssil_radius(p_environment);
	settings.intensity = environment_get_ssil_intensity(p_environment);
	settings.sharpness = environment_get_ssil_sharpness(p_environment);
	settings.normal_rejection = environment_get_ssil_normal_rejection(p_environment);
	settings.full_screen_size = p_render_buffers->get_internal_size();
	settings.render_size = p_render_buffers->get_render_size();
	settings.prev_render_size = p_render_buffers->get_prev_render_size();

	ss_effects->ssil_allocate_buffers(p_render_buffers, rb_data->ss_effects_data.ssil, settings);

	Transform3D transform = p_transform;
	transform.set_origin(Vector3(0.0, 0.0, 0.0));

	for (uint32_t v = 0; v < p_render_buffers->get_view_count(); v++) {
		Projection correction;
		correction.set_depth_correction(true);
		Projection projection = correction * p_projections[v];
		Projection last_frame_projection = rb_data->ss_effects_data.ssil_last_frame_projections[v] * Projection(rb_data->ss_effects_data.ssil_last_frame_transform.affine_inverse()) * Projection(transform) * projection.inverse();

		ss_effects->screen_space_indirect_lighting(p_render_buffers, rb_data->ss_effects_data.ssil, v, p_normal_buffers[v], p_projections[v], last_frame_projection, settings);

		rb_data->ss_effects_data.ssil_last_frame_projections[v] = projection;
	}
	rb_data->ss_effects_data.ssil_last_frame_transform = transform;
}

void RenderForwardClustered::_process_ssr(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_slices, const Projection *p_projections, const Vector3 *p_eye_offsets, const Transform3D &p_transform) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_render_buffers.is_null());

	Ref<RenderBufferDataForwardClustered> rb_data = p_render_buffers->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	RENDER_TIMESTAMP("Process SSR");

	ss_effects->ssr_allocate_buffers(p_render_buffers, rb_data->ss_effects_data.ssr, p_render_buffers->get_base_data_format());

	Projection reprojections[RendererSceneRender::MAX_RENDER_VIEWS];

	for (uint32_t v = 0; v < p_render_buffers->get_view_count(); v++) {
		Projection correction;
		correction.set_depth_correction(true);

		Projection projection = correction * p_projections[v];
		reprojections[v] = rb_data->ss_effects_data.ssr_last_frame_projections[v] * Projection(rb_data->ss_effects_data.ssr_last_frame_transform.affine_inverse()) * Projection(p_transform) * projection.inverse();

		rb_data->ss_effects_data.ssr_last_frame_projections[v] = projection;
	}
	rb_data->ss_effects_data.ssr_last_frame_transform = p_transform;

	ss_effects->screen_space_reflection(p_render_buffers, rb_data->ss_effects_data.ssr, p_normal_slices, environment_get_ssr_max_steps(p_environment), environment_get_ssr_fade_in(p_environment), environment_get_ssr_fade_out(p_environment), environment_get_ssr_depth_tolerance(p_environment), p_projections, reprojections, p_eye_offsets, *copy_effects);
}

void RenderForwardClustered::_copy_framebuffer_to_ss_effects(Ref<RenderSceneBuffersRD> p_render_buffers, bool p_use_ssil, bool p_use_ssr) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_render_buffers.is_null());

	ss_effects->copy_internal_texture_to_last_frame(p_render_buffers, *copy_effects);
}

uint32_t RenderForwardClustered::_count_directional_lights(const RenderDataRD *p_render_data) {
	// TODO: Cache this? Seems wasteful to recalculate every frame, it changes rarely.
	if (!p_render_data || !p_render_data->lights) {
		return 0;
	}
	RendererRD::LightStorage *ls = RendererRD::LightStorage::get_singleton();
	uint32_t count = 0;
	for (uint32_t li = 0; li < (uint32_t)p_render_data->lights->size(); li++) {
		RID base = ls->light_instance_get_base_light((*p_render_data->lights)[li]);
		if (ls->light_get_type(base) == RSE::LIGHT_DIRECTIONAL) {
			count++;
		}
	}
	return count;
}

// The fog update and the screen-space effects on async compute queues of their own (docs/ideas/async-lighting.md):
// rendering/rendering_device/async_compute_lighting, RD_LIGHTING_ASYNC=0/1 overrides it.
static bool _lighting_on_async_compute(RD::AsyncComputeScope p_scope) {
	static const String env = OS::get_singleton()->get_environment("RD_LIGHTING_ASYNC");
	const bool enabled = env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/rendering_device/async_compute_lighting") : env.to_int() != 0;
	return enabled && RD::get_singleton()->has_async_compute_for_images(p_scope);
}

bool RenderForwardClustered::_screen_space_shadows_enabled() {
	static const bool enabled = []() {
		const String env = OS::get_singleton()->get_environment("BERLENGA_SCREEN_SPACE_SHADOWS");
		if (!env.is_empty()) {
			return env != "0";
		}
		return bool(GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/screen_space_shadows"));
	}();
	return enabled;
}

void RenderForwardClustered::_pre_opaque_render(RenderDataRD *p_render_data, bool p_use_ssao, bool p_use_ssil, bool p_use_ssr, bool p_use_gi, const RID *p_normal_roughness_slices, RID p_voxel_gi_buffer) {
	// Render shadows while GI is rendering, due to how barriers are handled, this should happen at the same time
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	Ref<RenderBufferDataForwardClustered> rb_data;
	if (rb.is_valid() && rb->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
		// Our forward clustered custom data buffer will only be available when we're rendering our normal view.
		// This will not be available when rendering reflection probes.
		rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	}

	RENDER_TIMESTAMP("Setup Shadows");

	if (rb.is_valid() && p_use_gi && rb->has_custom_data(RB_SCOPE_SDFGI)) {
		Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
		sdfgi->store_probes();
	}

	Size2i viewport_size = Size2i(1, 1);
	if (rb.is_valid()) {
		viewport_size = rb->get_internal_size();
	}

	p_render_data->cube_shadows.clear();
	p_render_data->shadows.clear();
	p_render_data->directional_shadows.clear();

	float lod_distance_multiplier = p_render_data->scene_data->cam_projection.get_lod_multiplier();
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

		if (p_render_data->cube_shadows.size()) {
			RENDER_TIMESTAMP("Render OmniLight Shadows");
		}
		if (p_render_data->cube_shadows.size() && _shadow_single_pass_lamps()) {
			_render_cube_shadows_merged(p_render_data, lod_distance_multiplier, viewport_size);
		} else if (p_render_data->cube_shadows.size()) {
			// Cube shadows are rendered in their own way.
			for (const int &index : p_render_data->cube_shadows) {
				_render_shadow_pass(p_render_data->render_shadows[index].light, p_render_data->shadow_atlas, p_render_data->render_shadows[index].pass, p_render_data->render_shadows[index].instances, lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, true, true, true, p_render_data->render_info, viewport_size, p_render_data->scene_data->cam_transform, &p_render_data->render_shadows[index]);
			}
		}

		if (p_render_data->directional_shadows.size()) {
			//open the pass for directional shadows
			// No clear of the whole atlas: each cascade drawn clears its own square, and a far
			// cascade kept from last frame (far_cascades_every_other_frame) stays.
			light_storage->update_directional_shadow_atlas();
		}
	}

	// Render GI

	bool render_shadows = p_render_data->directional_shadows.size() || p_render_data->shadows.size();
	bool render_gi = rb.is_valid() && p_use_gi;

	if (render_shadows && render_gi) {
		RENDER_TIMESTAMP("Render GI + Render Directional/SpotLight Shadows (Parallel)");
	} else if (render_shadows) {
		RENDER_TIMESTAMP("Render Directional/SpotLight Shadows");
	} else if (render_gi) {
		RENDER_TIMESTAMP("Render GI");
	}

	//prepare shadow rendering
	if (render_shadows) {
		// Step 5f: the masked cascades' receiver masks, from this frame's prepass depth, before their casters cull.
		_mm_receiver_masks_build(p_render_data);
		_render_shadow_begin();

		//render directional shadows
		for (uint32_t i = 0; i < p_render_data->directional_shadows.size(); i++) {
			_render_shadow_pass(p_render_data->render_shadows[p_render_data->directional_shadows[i]].light, p_render_data->shadow_atlas, p_render_data->render_shadows[p_render_data->directional_shadows[i]].pass, p_render_data->render_shadows[p_render_data->directional_shadows[i]].instances, lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, false, i == p_render_data->directional_shadows.size() - 1, true, p_render_data->render_info, viewport_size, p_render_data->scene_data->cam_transform, &p_render_data->render_shadows[p_render_data->directional_shadows[i]]);
		}
		//render positional shadows
		for (uint32_t i = 0; i < p_render_data->shadows.size(); i++) {
			_render_shadow_pass(p_render_data->render_shadows[p_render_data->shadows[i]].light, p_render_data->shadow_atlas, p_render_data->render_shadows[p_render_data->shadows[i]].pass, p_render_data->render_shadows[p_render_data->shadows[i]].instances, lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, i == 0, i == p_render_data->shadows.size() - 1, true, p_render_data->render_info, viewport_size, p_render_data->scene_data->cam_transform, &p_render_data->render_shadows[p_render_data->shadows[i]]);
		}

		_render_shadow_process();
	}

	if (render_gi) {
		if (render_shadows) {
			RENDER_TIMESTAMP("Render GI"); // after the shadow views' cull, which has its own timestamp
		}
		gi.process_gi(rb, p_normal_roughness_slices, p_voxel_gi_buffer, p_render_data->environment, p_render_data->scene_data->view_count, p_render_data->scene_data->view_projection, p_render_data->scene_data->view_eye_offset, p_render_data->scene_data->cam_transform, *p_render_data->voxel_gi_instances);
	}

	if (render_shadows) {
		_render_shadow_end();
	}

	// The screen-space effects read the depth pre-pass and are read by the opaque pass: async, they run beside the
	// shadow maps (the pairing the Vulkan and NVIDIA async compute guides name).
	const bool screen_async = rb_data.is_valid() && ss_effects && (p_use_ssao || p_use_ssil || p_use_ssr) && _lighting_on_async_compute(RD::ASYNC_COMPUTE_SCOPE_SCREEN);
	if (screen_async) {
		RD::get_singleton()->set_async_compute_scope(true, RD::ASYNC_COMPUTE_SCOPE_SCREEN);
	}
	if (rb_data.is_valid() && ss_effects) {
		// Note, in multiview we're allocating buffers for each eye/view we're rendering.
		// This should allow most of the processing to happen in parallel even if we're doing
		// drawcalls per eye/view. It will all sync up at the barrier.

		if (p_use_ssil || p_use_ssr) {
			ss_effects->allocate_last_frame_buffer(rb, p_use_ssil, p_use_ssr);
		}

		if (p_use_ssao || p_use_ssil) {
			RENDER_TIMESTAMP("Prepare Depth for SSAO/SSIL");
			// Convert our depth buffer data to linear data in
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				ss_effects->downsample_depth(rb, v, p_render_data->scene_data->view_projection[v]);
			}

			if (p_use_ssao) {
				RID depth_normals[RendererSceneRender::MAX_RENDER_VIEWS];
				const bool from_depth = p_normal_roughness_slices[0].is_null();
				if (from_depth) {
					RENDER_TIMESTAMP("Normals From Depth");
				}
				for (uint32_t v = 0; v < rb->get_view_count() && from_depth; v++) {
					// With the projection the depth was drawn with; the occlusion's passes linearise their own.
					depth_normals[v] = ss_effects->normal_from_depth(rb, v, p_render_data->scene_data->get_view_projection(v));
				}
				_process_ssao(rb, p_render_data->environment, from_depth ? depth_normals : p_normal_roughness_slices, p_render_data->scene_data->view_projection);
			}

			if (p_use_ssil) {
				_process_ssil(rb, p_render_data->environment, p_normal_roughness_slices, p_render_data->scene_data->view_projection, p_render_data->scene_data->cam_transform);
			}
		}

		if (p_use_ssr) {
			_process_ssr(rb, p_render_data->environment, p_normal_roughness_slices, p_render_data->scene_data->view_projection, p_render_data->scene_data->view_eye_offset, p_render_data->scene_data->cam_transform);
		}
	}
	if (screen_async) {
		RD::get_singleton()->set_async_compute_scope(false, RD::ASYNC_COMPUTE_SCOPE_SCREEN);
	}

	RENDER_TIMESTAMP("Pre Opaque Render");

	uint32_t directional_light_count = 0;
	uint32_t positional_light_count = 0;
	_setup_lights_cluster_decals(p_render_data, directional_light_count, positional_light_count);

	// Screen-space sun shadows (Bend Studio, docs/ideas/grass-shadow-lod.md): from the depth pre-pass towards the
	// first directional light, when it casts shadows; the opaque pass multiplies them into its shadow.
	if (rb_data.is_valid() && directional_light_count > 0 && _screen_space_shadows_enabled() && rb->get_view_count() == 1 && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED) {
		Vector3 to_light;
		float shadow_opacity = 0.0;
		if (RendererRD::LightStorage::get_singleton()->get_directional_light_to_light(0, to_light, shadow_opacity) && shadow_opacity > 0.001) {
			static const StringName sss_name = "screen_space_shadows";
			const Size2i size = rb->get_internal_size();
			if (!rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, sss_name)) {
				rb->create_texture(RB_SCOPE_FORWARD_CLUSTERED, sss_name, RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1, size);
			}
			if (screen_space_shadows == nullptr) {
				screen_space_shadows = memnew(RendererRD::ScreenSpaceShadows);
			}
			RENDER_TIMESTAMP("Screen Space Shadows");
			RD::get_singleton()->draw_command_begin_label("Screen Space Shadows");
			static const float thickness = GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/screen_space_shadows_thickness");
			// Over the part the frame drew (dynamic resolution's render size; the whole buffer without it): texel reads
			// past it count as the far border, as past the buffer's edge.
			const Size2i drawn = p_render_data->render_region != Rect2i() && _region_is_rendered_part(p_render_data, rb) ? p_render_data->render_region.size : size;
			screen_space_shadows->process(rb->get_depth_texture(), rb_data->thin_casters_taken ? rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("thin_casters")) : RID(), rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, sss_name), drawn, p_render_data->scene_data->get_cam_projection(), to_light, thickness, 4.0);
			RD::get_singleton()->draw_command_end_label();
			rb_data->screen_space_shadows_frame = RSG::rasterizer->get_frame_number();
		}
	}

	if (rb_data.is_valid()) {
		RENDER_TIMESTAMP("Update Volumetric Fog");
		bool directional_shadows = RendererRD::LightStorage::get_singleton()->has_directional_shadows(directional_light_count);
		// The fog reads the shadow maps and the light clusters and is read by the opaque pass: async, the depth pre-pass
		// moves beside it (rendering/rendering_device/async_compute_fill).
		const bool fog_async = _lighting_on_async_compute(RD::ASYNC_COMPUTE_SCOPE_FOG);
		if (fog_async) {
			RD::get_singleton()->set_async_compute_scope(true, RD::ASYNC_COMPUTE_SCOPE_FOG);
		}
		_update_volumetric_fog(rb, p_render_data->environment, p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, p_render_data->scene_data->prev_cam_transform.affine_inverse(), p_render_data->shadow_atlas, directional_light_count, directional_shadows, positional_light_count, p_render_data->voxel_gi_count, *p_render_data->fog_volumes);
		if (fog_async) {
			RD::get_singleton()->set_async_compute_scope(false, RD::ASYNC_COMPUTE_SCOPE_FOG);
		}
	}
}

void RenderForwardClustered::_setup_lights_cluster_decals(RenderDataRD *p_render_data, uint32_t &r_directional_light_count, uint32_t &r_positional_light_count, bool p_raster_decals) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	if (current_cluster_builder) {
		// Note: when rendering stereoscopic (multiview) we are using our combined frustum projection to create
		// our cluster data. We use reprojection in the shader to adjust for our left/right eye.
		// This only works as we don't filter our cluster by depth buffer.
		// If we ever make this optimization we should make it optional and only use it in mono.
		// What we win by filtering out a few lights, we loose by having to do the work double for stereo.
		current_cluster_builder->begin(p_render_data->scene_data->cam_transform, p_render_data->scene_data->cam_projection, !p_render_data->reflection_probe.is_valid());
	}

	bool using_shadows = true;

	if (p_render_data->reflection_probe.is_valid()) {
		if (!RSG::light_storage->reflection_probe_renders_shadows(light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe))) {
			using_shadows = false;
		}
	} else {
		//do not render reflections when rendering a reflection probe
		RD::get_singleton()->draw_command_begin_label("Update Reflection Probe Buffer");
		light_storage->update_reflection_probe_buffer(p_render_data, *p_render_data->reflection_probes, p_render_data->scene_data->cam_transform.affine_inverse(), p_render_data->environment);
		RD::get_singleton()->draw_command_end_label();
	}

	r_directional_light_count = 0;
	r_positional_light_count = 0;
	RD::get_singleton()->draw_command_begin_label("Update Light Buffers");
	light_storage->update_light_buffers(p_render_data, *p_render_data->lights, p_render_data->scene_data->cam_transform, p_render_data->shadow_atlas, using_shadows, r_directional_light_count, r_positional_light_count, p_render_data->directional_light_soft_shadows);
	RD::get_singleton()->draw_command_end_label();
	RD::get_singleton()->draw_command_begin_label("Update Decal Buffer");
	static const PagedArray<RID> no_decals;
	texture_storage->update_decal_buffer(p_raster_decals ? *p_render_data->decals : no_decals, p_render_data->scene_data->cam_transform);
	RD::get_singleton()->draw_command_end_label();

	p_render_data->directional_light_count = r_directional_light_count;

	if (current_cluster_builder) {
		current_cluster_builder->bake_cluster();
	}
}

void RenderForwardClustered::_process_sss(Ref<RenderSceneBuffersRD> p_render_buffers, const Projection &p_camera) {
	ERR_FAIL_COND(p_render_buffers.is_null());

	Size2i internal_size = p_render_buffers->get_internal_size();
	bool can_use_effects = internal_size.x >= 8 && internal_size.y >= 8;

	if (!can_use_effects) {
		//just copy
		return;
	}

	p_render_buffers->allocate_blur_textures();

	for (uint32_t v = 0; v < p_render_buffers->get_view_count(); v++) {
		RID internal_texture = p_render_buffers->get_internal_texture(v);
		RID depth_texture = p_render_buffers->get_depth_texture(v);
		ss_effects->sub_surface_scattering(p_render_buffers, internal_texture, depth_texture, p_camera, internal_size, p_render_buffers->get_render_size());
	}
}

void RenderForwardClustered::_free_rt_viewport_state(RenderSceneBuffersRD *p_render_buffers) {
	// No raytracing state in the base raster renderer.
	// RenderForwardClusteredPT overrides this to release its DLSS RR / RT viewport state.
}

RenderForwardClustered::Scale3DMode RenderForwardClustered::_resolve_scale_3d_mode(Ref<RenderSceneBuffersRD> p_render_buffers) const {
	return _resolve_scale_3d_mode(p_render_buffers->get_scaling_3d_mode());
}

RenderForwardClustered::Scale3DMode RenderForwardClustered::_resolve_scale_3d_mode(RSE::ViewportScaling3DMode p_mode) const {
	switch (p_mode) {
		case RSE::VIEWPORT_SCALING_3D_MODE_FSR2:
			return SCALE_3D_FSR2;
		case RSE::VIEWPORT_SCALING_3D_MODE_DLSS:
			return SCALE_3D_DLSS;
		case RSE::VIEWPORT_SCALING_3D_MODE_METALFX_TEMPORAL:
#ifdef METAL_MFXTEMPORAL_ENABLED
			return SCALE_3D_MFX;
#else
			return SCALE_3D_NONE;
#endif
		default:
			return SCALE_3D_NONE;
	}
}

void RenderForwardClustered::_render_3d_upscaling(const RenderDataRD *p_render_data, Scale3DMode p_scale_type, bool p_using_taa, double p_time_step, const DLSSRRGuideBuffers &p_dlss_rr) {
	// The frame's tail: the next frame's async work may start beside it (async-frame-overlap.md).
	RD::get_singleton()->mark_frame_tail();
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());
	Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	if (p_scale_type == SCALE_3D_FSR2) {
		rb_data->ensure_fsr2(fsr2_effect);

		RID exposure;
		if (RSG::camera_attributes->camera_attributes_uses_auto_exposure(p_render_data->camera_attributes)) {
			exposure = luminance->get_current_luminance_buffer(rb);
		}

		RD::get_singleton()->draw_command_begin_label("FSR2");
		RENDER_TIMESTAMP("FSR2");

		for (uint32_t v = 0; v < rb->get_view_count(); v++) {
			real_t fov = p_render_data->scene_data->cam_projection.get_fov();
			real_t aspect = p_render_data->scene_data->cam_projection.get_aspect();
			real_t fovy = p_render_data->scene_data->cam_projection.get_fovy(fov, 1.0 / aspect);
			Vector2 jitter = p_render_data->scene_data->taa_jitter * Vector2(rb->get_internal_size()) * 0.5f;
			RendererRD::FSR2Effect::Parameters params;
			params.context = rb_data->get_fsr2_context();
			params.internal_size = rb->get_internal_size();
			params.sharpness = CLAMP(1.0f - (rb->get_fsr_sharpness() / 2.0f), 0.0f, 1.0f);
			params.color = rb->get_internal_texture(v);
			params.depth = rb->get_depth_texture(v);
			params.velocity = rb->get_velocity_buffer(false, v);
			params.reactive = rb->get_internal_texture_reactive(v);
			params.exposure = exposure;
			params.output = rb->get_upscaled_texture(v);
			params.z_near = p_render_data->scene_data->z_near;
			params.z_far = p_render_data->scene_data->z_far;
			params.fovy = fovy;
			params.jitter = jitter;
			params.delta_time = float(p_time_step);
			params.reset_accumulation = false; // FIXME: The engine does not provide a way to reset the accumulation.

			Projection correction;
			correction.set_depth_correction(true, true, false);

			const Projection &prev_proj = p_render_data->scene_data->prev_cam_projection;
			const Projection &cur_proj = p_render_data->scene_data->cam_projection;
			const Transform3D &prev_transform = p_render_data->scene_data->prev_cam_transform;
			const Transform3D &cur_transform = p_render_data->scene_data->cam_transform;
			params.reprojection = (correction * prev_proj) * prev_transform.affine_inverse() * cur_transform * (correction * cur_proj).inverse();

			rb->set_upscaler_ready(true);
			fsr2_effect->upscale(params);
		}

		RD::get_singleton()->draw_command_end_label();
	} else if (p_scale_type == SCALE_3D_DLSS) {
		RENDER_TIMESTAMP("DLSS");
		rb_data->ensure_dlss(dlss_effect);

		RID exposure;
		if (RSG::camera_attributes->camera_attributes_uses_auto_exposure(p_render_data->camera_attributes)) {
			exposure = luminance->get_current_luminance_buffer(rb);
		}

		for (uint32_t v = 0; v < rb->get_view_count(); v++) {
			real_t fov = p_render_data->scene_data->cam_projection.get_fov();
			real_t aspect = p_render_data->scene_data->cam_projection.get_aspect();
			real_t fovy = p_render_data->scene_data->cam_projection.get_fovy(fov, aspect);
			// In pixels of the part rendered this frame (dynamic resolution; the whole internal size otherwise).
			Vector2 jitter = p_render_data->scene_data->taa_jitter * Vector2(rb->get_render_size()) * 0.5f;
			RendererRD::DLSSContext::Parameters params;
			params.context = rb_data->get_dlss_context();
			params.internal_size = rb->get_internal_size();
			params.render_size = rb->get_render_size();
			params.sharpness = CLAMP((rb->get_fsr_sharpness() / 2.0f), 0.0f, 1.0f);
			params.color = rb->get_internal_texture(v);
			params.depth = rb->get_depth_texture(v);
			params.velocity = rb->get_velocity_buffer(false, v);
			params.reactive = rb->get_internal_texture_reactive(v);
			params.exposure = exposure;
			params.output = rb->get_upscaled_texture(v);
			params.dlss_g = rb->get_frame_generation();
			params.preset = '?'; // FIXME: Unique preset per viewport? Does anyone need this?
			params.z_near = p_render_data->scene_data->z_near;
			params.z_far = p_render_data->scene_data->z_far;
			params.fovy = fovy;
			params.jitter = jitter;
			params.delta_time = float(p_time_step);
			params.reset_accumulation = false; // FIXME: The engine does not provide a way to reset the accumulation.

			// DLSS Ray Reconstruction guide buffers are supplied by the raytraced path.
			if (p_dlss_rr.active) {
				params.dlss_rr = true;
				params.dlss_rr_alpha_upscaling = false;
				params.dlss_rr_diffuse_albedo = p_dlss_rr.diffuse_albedo;
				params.dlss_rr_specular_albedo = p_dlss_rr.specular_albedo;
				params.dlss_rr_normal_roughness = p_dlss_rr.normal_roughness;
				params.dlss_rr_specular_motion_vectors = p_dlss_rr.specular_motion_vectors;
			}

			Projection correction;
			correction.set_depth_correction(true, true, false);

			const Projection &prev_proj = p_render_data->scene_data->prev_cam_projection;
			const Projection &cur_proj = p_render_data->scene_data->cam_projection;
			const Transform3D &prev_transform = p_render_data->scene_data->prev_cam_transform;
			const Transform3D &cur_transform = p_render_data->scene_data->cam_transform;
			params.reprojection = (correction * prev_proj) * prev_transform.affine_inverse() * cur_transform * (correction * cur_proj).inverse();
			params.cam_projection = cur_proj;
			params.cam_transform = cur_transform;

			rb->set_upscaler_ready(dlss_effect->is_ready(rb_data->get_dlss_context(), params.dlss_rr));
			dlss_effect->upscale(params);
		}
	} else if (p_scale_type == SCALE_3D_MFX) {
#ifdef METAL_MFXTEMPORAL_ENABLED
		bool reset = rb_data->ensure_mfx_temporal(mfx_temporal_effect);

		RID exposure;
		if (RSG::camera_attributes->camera_attributes_uses_auto_exposure(p_render_data->camera_attributes)) {
			exposure = luminance->get_current_luminance_buffer(rb);
		}

		RD::get_singleton()->draw_command_begin_label("MetalFX Temporal");
		RENDER_TIMESTAMP("MetalFX Temporal");
		// In pixels of the input, within ±0.5, as MTLFXTemporalScaler and FSR 2 above take it.
		const Vector2 jitter = p_render_data->scene_data->taa_jitter * Vector2(rb->get_internal_size()) * 0.5f;

		for (uint32_t v = 0; v < rb->get_view_count(); v++) {
			RendererRD::MFXTemporalEffect::Params params;
			params.src = rb->get_internal_texture(v);
			params.depth = rb->get_depth_texture(v);
			params.motion = rb->get_velocity_buffer(false, v);
			params.exposure = exposure;
			params.dst = rb->get_upscaled_texture(v);
			params.jitter_offset = jitter;
			params.reset = reset;

			rb->set_upscaler_ready(true);
			mfx_temporal_effect->process(rb_data->get_mfx_temporal_context(), params);
		}

		RD::get_singleton()->draw_command_end_label();
#endif
	} else if (p_using_taa) {
		RD::get_singleton()->draw_command_begin_label("TAA");
		RENDER_TIMESTAMP("TAA");
		taa->process(rb, rb->get_base_data_format(), p_render_data->scene_data->z_near, p_render_data->scene_data->z_far);
		RD::get_singleton()->draw_command_end_label();
	}
}

/* Instance state (docs/ideas/gpu-driven-plants.md) */

void RenderForwardClustered::_update_instance_states(RenderDataRD *p_render_data) {
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	if (unlikely(_mm_cull_stats_enabled()) && frame % 10 == 0) {
		// Draws of shaders with an instance_state(), by whether their MultiMesh had one written. Without, every vertex works
		// the values out itself, at several times the cost.
		print_line(vformat("MOTION_ONE_CALL_DRAWS since the last line: one_call=%d tested_per_vertex=%d", motion_one_call_draws[1].get(), motion_one_call_draws[0].get()));
		motion_one_call_draws[0].set(0);
		motion_one_call_draws[1].set(0);
		print_line(vformat("INSTANCE_STATE_DRAWS since the last line: camera written=%d not=%d, shadows written=%d not=%d", instance_state_draws[0][1].get(), instance_state_draws[0][0].get(), instance_state_draws[1][1].get(), instance_state_draws[1][0].get()));
		for (int i = 0; i < 2; i++) {
			instance_state_draws[i][0].set(0);
			instance_state_draws[i][1].set(0);
		}
	}
	scene_shader.instance_state_pass.update<GeometryInstanceForwardClustered>(p_render_data, frame);
}

/* MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2) */

// A MultiMesh of fewer records gets a job only for the triangles it can save (_mm_cull_worth_job()).
static constexpr uint32_t MM_CULL_MIN_INSTANCES = 64;

// A job and its indirect draws cost about the same whatever they draw, so what decides is the work they can save: many
// records, or few but heavy ones (a grove cell's culms and their instanced twigs: tens of thousands of triangles a
// record, all of them drawn at the cell's nearest level of detail without a job).
bool RenderForwardClustered::_mm_cull_worth_job(const GeometryInstanceForwardClustered *p_instance, uint32_t p_index_count) {
	if (p_instance->instance_count >= MM_CULL_MIN_INSTANCES) {
		return true;
	}
	const uint32_t parts = MAX(p_instance->assembly & ASSEMBLY_PART_COUNT_MASK, 1u);
	const uint64_t triangles = uint64_t(p_index_count / 3) * p_instance->instance_count * parts;
	return triangles >= uint64_t(MAX(GLOBAL_GET_CACHED(int, "rendering/gpu_driven/multimesh_culling_min_triangles"), 1));
}

// Visibility resolve, phase 2 (docs/ideas/visibility-buffer.md): rendering/forward_clustered/visibility_resolve.
bool RenderForwardClustered::_visibility_resolve_wanted(const RenderDataRD *p_render_data, bool p_reflection_probe, bool p_voxelgi, Ref<RenderSceneBuffersRD> p_render_buffers) {
	visibility_resolve.meshes = GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/visibility_resolve");
	visibility_resolve.multimeshes = GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/visibility_resolve_multimesh");
	if (!visibility_resolve.meshes && !visibility_resolve.multimeshes) {
		return false;
	}
	if (p_reflection_probe || p_voxelgi || p_render_buffers.is_null() || p_render_data->scene_data->view_count != 1 || p_render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED || !_region_is_rendered_part(p_render_data, p_render_buffers)) {
		return false;
	}
	return scene_shader.visibility_resolve_initialize();
}

static uint32_t _visibility_resolve_format(RD::DataFormat p_format) {
	switch (p_format) {
		case RD::DATA_FORMAT_R32G32B32_SFLOAT:
			return 0;
		case RD::DATA_FORMAT_R32G32_SFLOAT:
			return 1;
		case RD::DATA_FORMAT_R32G32B32A32_SFLOAT:
			return 2;
		case RD::DATA_FORMAT_R16G16B16A16_UNORM:
			return 3;
		case RD::DATA_FORMAT_R16G16_UNORM:
			return 4;
		case RD::DATA_FORMAT_R8G8B8A8_UNORM:
			return 5;
		case RD::DATA_FORMAT_R8G8B8A8_SNORM:
			return 6;
		case RD::DATA_FORMAT_R16G16_SFLOAT:
			return 7;
		case RD::DATA_FORMAT_R16G16B16A16_SFLOAT:
			return 8;
		case RD::DATA_FORMAT_R32_SFLOAT:
			return 9;
		default:
			return 0xFFFF; // not a format of Godot's vertex layouts: drawn forward
	}
}

// Which opaque elements the resolve takes (keys), their batches (one draw over their tiles each) and the element table the
// resolve reads (visibility_resolve_inc.glsl). A plain static opaque mesh surface whose material compiles for it:
// no MultiMesh (_visibility_resolve_records() takes those), particles, skinning or blend shapes (their vertices are not the surface's buffers), no alpha test or
// discard, stencil, point size, lightmap, dither fade, mirroring, GPU-culled draws, or cluster draws other than a lone
// mesh's whose draws carry their first triangle (cluster job flag 8).
bool RenderForwardClustered::_visibility_resolve_element_ok(const GeometryInstanceSurfaceDataCache *p_surface, bool p_uses_lightmap) {
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	SceneShaderForwardClustered::ShaderData *shader = p_surface->get_color_shader();
	if (!shader || !p_surface->surface || !(p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH) || p_surface->is_color_split()) {
		return false;
	}
	if ((inst->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_PARTICLES)) || inst->mesh_instance.is_valid() || inst->mirror || inst->dither_fade) {
		return false;
	}
	if (inst->assembly != 0) {
		return false; // a mesh part: its vertex stage places it by its part records (the resolve's draw call has none)
	}
	if (p_uses_lightmap) {
		return false;
	}
	if (shader->uses_alpha_clip || shader->uses_alpha || (shader->uses_discard && !shader->discard_only_camera_cutout) || (shader->has_camera_cutout && inst->in_camera_cutout) || shader->uses_point_size || shader->stencil_enabled || shader->uses_particle_trails) {
		return false;
	}
	if (RendererRD::MeshStorage::get_singleton()->mesh_surface_get_primitive(p_surface->surface) != RSE::PRIMITIVE_TRIANGLES || !shader->visibility_resolve_compile()) {
		return false;
	}
	// The material's set made against the resolve version: its stage visibility differs from the forward version's.
	const RID material_set = p_surface->get_color_material() ? p_surface->get_color_material()->get_visibility_resolve_uniform_set() : RID();
	if (material_set.is_null() && p_surface->get_color_uniform_set().is_valid()) {
		return false;
	}
	return true;
}

bool RenderForwardClustered::_visibility_resolve_element_fill(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, bool p_cluster_ids, uint32_t *r_entry) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RD *rd = RD::get_singleton();
	memset(r_entry, 0, VISIBILITY_RESOLVE_ELEMENT_UINTS * sizeof(uint32_t));
	bool index_16 = mesh_storage->mesh_surface_get_vertex_count(p_surface->surface) <= 65536;
	// A lone mesh drawn by clusters for the resolve: its IDs index the cluster level's buffer (the hierarchy's, or the
	// LOD's triangles in cluster order).
	RID index_buffer = p_cluster_ids ? mesh_storage->mesh_surface_get_cluster_index_buffer(p_surface->surface, p_lod_index, index_16) : mesh_storage->mesh_surface_get_index_buffer(p_surface->surface, p_lod_index);
	if (p_cluster_ids && index_buffer.is_null()) {
		return false;
	}
	RendererRD::MeshStorage::VertexFetch fetch[RSE::ARRAY_CUSTOM3 + 1];
	mesh_storage->mesh_surface_get_vertex_fetch(p_surface->surface, fetch);
	if (fetch[RSE::ARRAY_VERTEX].buffer.is_null()) {
		return false;
	}
	for (int l = 0; l <= RSE::ARRAY_CUSTOM3; l++) {
		uint32_t *a = r_entry + 8 + l * 4;
		if (fetch[l].buffer.is_null()) {
			continue; // address 0: the default
		}
		const uint32_t format = _visibility_resolve_format(fetch[l].format);
		const uint64_t address = rd->buffer_get_device_address(fetch[l].buffer);
		if (format == 0xFFFF || address == 0 || fetch[l].stride > 0xFFFF || (fetch[l].offset & 3) || (fetch[l].stride & 3)) {
			memset(r_entry, 0, VISIBILITY_RESOLVE_ELEMENT_UINTS * sizeof(uint32_t));
			return false;
		}
		a[0] = uint32_t(address);
		a[1] = uint32_t(address >> 32);
		a[2] = fetch[l].offset;
		a[3] = fetch[l].stride | (format << 16);
	}
	uint64_t index_address = 0;
	if (index_buffer.is_valid()) {
		index_address = rd->buffer_get_device_address(index_buffer);
		if (index_address == 0) {
			memset(r_entry, 0, VISIBILITY_RESOLVE_ELEMENT_UINTS * sizeof(uint32_t));
			return false;
		}
	}
	r_entry[1] = index_buffer.is_valid() ? (index_16 ? 1u : 2u) : 0u;
	r_entry[2] = uint32_t(index_address);
	r_entry[3] = uint32_t(index_address >> 32);
	r_entry[4] = 0; // uv_offset: 0 in colour passes
	return true;
}

// The debug views that shade nothing differently show the buffers the resolve wrote.
bool RenderForwardClustered::_visibility_resolve_debug_draw_ok() const {
	const RSE::ViewportDebugDraw mode = get_debug_draw_mode();
	return mode == RSE::VIEWPORT_DEBUG_DRAW_DISABLED || mode == RSE::VIEWPORT_DEBUG_DRAW_NORMAL_BUFFER || mode == RSE::VIEWPORT_DEBUG_DRAW_MOTION_VECTORS;
}

void RenderForwardClustered::_visibility_resolve_count() {
	if (!perf_render_counted()) {
		return;
	}
	const VisibilityResolve &vr = visibility_resolve;
	perf_feature_set(PERF_RESOLVED_MULTIMESHES, vr.resolved_multimeshes);
	perf_feature_set(PERF_RESOLVE_OFFERED, vr.offered_multimeshes);
	for (uint32_t i = 0; i < VisibilityResolve::LEFT_MAX; i++) {
		perf_feature_set(RenderingPerfFeature(PERF_RESOLVE_LEFT_SURFACE + i), vr.left_out[i]);
	}
}

// Before the camera's opaque list is filled: whether its MultiMeshes are offered to the resolve.
void RenderForwardClustered::_visibility_resolve_begin(bool p_wanted) {
	VisibilityResolve &vr = visibility_resolve;
	vr.multimeshes = vr.multimeshes && p_wanted && scene_shader.depth_prepass_enabled && _visibility_resolve_debug_draw_ok();
	vr.list_records = vr.multimeshes;
	vr.prepared = false;
	vr.fill_usec = 0;
	vr.resolved_multimeshes = 0;
	vr.offered_multimeshes = 0;
	memset(vr.left_out, 0, sizeof(vr.left_out));
	_visibility_resolve_count();
	if (vr.multimeshes) {
		vr.table.resize(MAX(render_list[RENDER_LIST_OPAQUE].elements.size(), 1u) * VISIBILITY_RESOLVE_ELEMENT_UINTS);
		memset(vr.table.ptr(), 0, vr.table.size() * sizeof(uint32_t));
		vr.record_words.clear();
	}
}

// A MultiMesh of the camera's opaque list whose cull and cluster jobs are made: when the resolve can shade it, how many
// bits of its IDs name the triangle (8 at least: the ID's first word carries that byte), and its table entry; else 0. The
// other 38 - bits name the record, its part or cluster, and the LOD band. As _visibility_resolve_element_ok(), but alpha
// tested and discarding materials too: the prepass has cut them.
uint32_t RenderForwardClustered::_visibility_resolve_records(const GeometryInstanceSurfaceDataCache *p_surface, RenderElementInfo &r_info, uint32_t p_element) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RD *rd = RD::get_singleton();
	VisibilityResolve &vr = visibility_resolve;
	const auto left_out = [&vr](VisibilityResolve::LeftOut p_why) -> uint32_t {
		vr.left_out[p_why]++;
		return 0;
	};
	vr.offered_multimeshes++;
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	SceneShaderForwardClustered::ShaderData *shader = p_surface->get_color_shader();
	if (!shader || !p_surface->surface || !(p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH) || p_surface->is_color_split() || p_surface->is_raster_diced() || p_surface->has_raster_dice_copies() || p_surface->color_pass_inclusion_mask) {
		return left_out(VisibilityResolve::LEFT_SURFACE);
	}
	if ((inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || inst->mesh_instance.is_valid() || inst->mirror || inst->dither_fade || inst->instance_count == 0 || r_info.page_job != 0 || r_info.uses_lightmap || (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS)) {
		return left_out(VisibilityResolve::LEFT_INSTANCE);
	}
	if ((shader->uses_alpha && !shader->uses_alpha_clip) || shader->uses_depth_prepass_alpha || shader->uses_alpha_antialiasing || shader->uses_point_size || shader->stencil_enabled || shader->uses_particle_trails || shader->depth_test != SceneShaderForwardClustered::ShaderData::DEPTH_TEST_ENABLED) {
		return left_out(VisibilityResolve::LEFT_MATERIAL);
	}
	if (mesh_storage->mesh_surface_get_primitive(p_surface->surface) != RSE::PRIMITIVE_TRIANGLES) {
		return left_out(VisibilityResolve::LEFT_SURFACE);
	}
	if (!shader->visibility_resolve_compile(false)) {
		// Without a version it will never be ready: it writes DEPTH or lights per vertex.
		return left_out(shader->visibility_resolve.version.is_valid() ? VisibilityResolve::LEFT_WAITING : VisibilityResolve::LEFT_MATERIAL);
	}
	const RID material_set = p_surface->get_color_material() ? p_surface->get_color_material()->get_visibility_resolve_uniform_set() : RID();
	if (material_set.is_null() && p_surface->get_color_uniform_set().is_valid()) {
		return left_out(VisibilityResolve::LEFT_WAITING);
	}
	RID records_buffer;
	RID states_buffer;
	RID parts_buffer;
	RID parts_states;
	const uint32_t parts = inst->assembly & ASSEMBLY_PART_COUNT_MASK;
	if (!mesh_storage->multimesh_get_draw_buffers(inst->data->base, records_buffer, states_buffer) || (parts && !mesh_storage->multimesh_get_draw_buffers(inst->assembly_part, parts_buffer, parts_states))) {
		return left_out(VisibilityResolve::LEFT_BUFFERS);
	}
	const uint64_t records_address = rd->buffer_get_device_address(records_buffer);
	const uint64_t states_address = rd->buffer_get_device_address(states_buffer);
	// A mesh that is no part reads none, but addresses are not bounds checked and a compiler may load ahead of the test.
	const uint64_t parts_address = parts ? rd->buffer_get_device_address(parts_buffer) : records_address;
	if (records_address == 0 || states_address == 0 || parts_address == 0) {
		return left_out(VisibilityResolve::LEFT_BUFFERS);
	}

	uint32_t header[VISIBILITY_RESOLVE_MULTIMESH_UINTS] = {};
	uint32_t bands[MM_CULL_MAX_BANDS][VISIBILITY_RESOLVE_BAND_UINTS] = {};
	const MultiMeshCull::Job *job = r_info.cull_command ? &mm_cull.jobs[mm_cull.command_counters[r_info.cull_command - 1] / MM_CULL_MAX_BANDS] : nullptr;
	const uint32_t band_count = r_info.cull_command ? r_info.cull_bands : 1;
	const uint32_t records = inst->instance_count;
	uint64_t names = 0; // What a band's draws name besides the triangle.
	uint32_t triangles = 1;
	for (uint32_t b = 0; b < band_count; b++) {
		uint32_t *band = bands[b];
		const uint32_t lod = _mm_band_lod(r_info.lod_index, r_info.cull_band_levels, b);
		bool index_16 = mesh_storage->mesh_surface_get_vertex_count(p_surface->surface) <= 65536;
		RID index_buffer;
		uint64_t clusters_address = 0;
		if (b < r_info.cluster_bands) {
			const MultiMeshCull::ClusterJob &cj = mm_cull.cluster_jobs[r_info.cluster_job - 1 + b];
			index_buffer = mesh_storage->mesh_surface_get_cluster_index_buffer(p_surface->surface, lod, index_16);
			clusters_address = rd->buffer_get_device_address(mm_cull.cluster_job_table[r_info.cluster_job - 1 + b]);
			if (index_buffer.is_null() || clusters_address == 0) {
				return left_out(VisibilityResolve::LEFT_BUFFERS);
			}
			band[3] = cj.record_count;
			names = MAX(names, uint64_t(cj.record_count) * cj.cluster_count);
			triangles = MAX(triangles, 256u); // A cluster's at most (_mesh_build_clusters()).
		} else {
			index_buffer = mesh_storage->mesh_surface_get_index_buffer(p_surface->surface, lod);
			const uint32_t indices = index_buffer.is_valid() ? mesh_storage->mesh_surface_get_index_count(p_surface->surface, lod) : mesh_storage->mesh_surface_get_vertex_count(p_surface->surface);
			if (parts) {
				band[3] = job ? assembly_thin_parts(job->assembly[0], _mm_band_lod(job->assembly[1], job->assembly[2], b), job->assembly[3] & 0xFF) : assembly_thin_parts(inst->assembly, r_info.lod_index, mesh_storage->mesh_surface_get_whole_lod_count(p_surface->surface));
			}
			names = MAX(names, uint64_t(records) * MAX(band[3], 1u));
			triangles = MAX(triangles, indices / 3);
		}
		const uint64_t index_address = index_buffer.is_valid() ? rd->buffer_get_device_address(index_buffer) : 0;
		if (index_buffer.is_valid() && index_address == 0) {
			return left_out(VisibilityResolve::LEFT_BUFFERS);
		}
		band[0] = uint32_t(index_address);
		band[1] = uint32_t(index_address >> 32);
		band[2] = index_buffer.is_valid() ? (index_16 ? 1 : 2) : 0;
		band[4] = uint32_t(clusters_address);
		band[5] = uint32_t(clusters_address >> 32);
	}
	const uint32_t triangle_bits = MAX(8u, Math::nearest_shift(triangles - 1));
	if (triangle_bits > 31 || ((names * 8) << (triangle_bits - 8)) > (uint64_t(1) << 30)) {
		return left_out(VisibilityResolve::LEFT_BUFFERS);
	}
	if (!shader->visibility_resolve.ready.has(_visibility_resolve_ready_key(_visibility_resolve_bits(p_surface, r_info, true)))) {
		r_info.resolve_request = 1;
		return left_out(VisibilityResolve::LEFT_WAITING);
	}
	if (!_visibility_resolve_element_fill(p_surface, r_info.lod_index, false, vr.table.ptr() + p_element * VISIBILITY_RESOLVE_ELEMENT_UINTS)) {
		return left_out(VisibilityResolve::LEFT_BUFFERS);
	}
	mesh_storage->_multimesh_get_motion_vectors_offsets(inst->data->base, header[0], header[1]);
	header[2] = inst->assembly;
	header[3] = triangle_bits;
	const uint64_t addresses[3] = { records_address, states_address, parts_address };
	for (uint32_t a = 0; a < 3; a++) {
		header[4 + a * 2] = uint32_t(addresses[a]);
		header[5 + a * 2] = uint32_t(addresses[a] >> 32);
	}
	const uint32_t at = vr.record_words.size();
	vr.record_words.resize(at + VISIBILITY_RESOLVE_MULTIMESH_UINTS + band_count * VISIBILITY_RESOLVE_BAND_UINTS);
	memcpy(vr.record_words.ptr() + at, header, sizeof(header));
	memcpy(vr.record_words.ptr() + at + VISIBILITY_RESOLVE_MULTIMESH_UINTS, bands, band_count * sizeof(bands[0]));
	vr.table[p_element * VISIBILITY_RESOLVE_ELEMENT_UINTS + 6] = at; // Its address once the buffer is made (_visibility_resolve_prepare()).
	return triangle_bits;
}

// Everything a resolve pipeline's specialization takes from the element (_render_list_template()).
uint64_t RenderForwardClustered::_visibility_resolve_bits(const GeometryInstanceSurfaceDataCache *p_surface, const RenderElementInfo &p_info, bool p_multimesh) const {
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	const SceneShaderForwardClustered::ShaderData *shader = p_surface->get_color_shader();
	uint64_t bits = 0;
	if (p_multimesh) {
		const bool state = shader->instance_state.valid && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/instance_state_specialization") && RendererRD::MeshStorage::get_singleton()->multimesh_has_instance_state(inst->data->base, RSG::rasterizer->get_frame_number());
		bits = (inst->base_flags >> 12) & 0xF; // INSTANCE_DATA_FLAG_MULTIMESH and its formats.
		bits |= uint64_t(p_surface->color_motion) << 4;
		bits |= uint64_t(state) << 5;
		bits |= uint64_t(_visibility_resolve_one_call(p_surface, shader)) << 6;
		bits <<= 40;
	}
	const bool camera_cutout_off = shader->has_camera_cutout && !inst->in_camera_cutout;
	const bool material_feedback = p_surface->get_color_material() && p_surface->get_color_material()->material_feedback_rid.is_valid();
	return bits | uint64_t(p_info.uses_softshadow) | (uint64_t(p_info.uses_projector) << 1) | (uint64_t(p_info.uses_forward_gi) << 2) | (uint64_t(camera_cutout_off) << 3) | (uint64_t(p_surface->color_region_off) << 4) | (uint64_t(material_feedback) << 12);
}

// Everything a resolve pipeline takes from the view's colour pass, which its elements share: its targets and base
// specialization.
uint32_t RenderForwardClustered::_visibility_resolve_pass_key(RD::FramebufferFormatID p_framebuffer_format, uint32_t p_color_pass_flags, const SceneShaderForwardClustered::ShaderSpecialization &p_base_specialization, bool p_directional_soft_shadows) const {
	uint32_t h = hash_murmur3_one_64(p_framebuffer_format);
	h = hash_murmur3_one_32(p_color_pass_flags, h);
	h = hash_murmur3_one_32(p_base_specialization.packed_0, h);
	h = hash_murmur3_one_32(p_base_specialization.packed_1, h);
	h = hash_murmur3_one_32(uint32_t(p_directional_soft_shadows) | (uint32_t(scene_state.color_after_prepass) << 1), h);
	return MAX(hash_fmix32(h), 1u); // 0: no colour pass yet
}

// The colour pass turned out another than the view's last, whose pipelines the prepass's records went by (subsurface
// scattering came into view, a first area light, another output format): this frame draws them forward, and asks for the
// pipelines. Before the cull's second run, which leaves out what the resolve shades. What the compute rasterizer drew
// stays with the resolve, since a hardware draw does not meet its depth to the last bit: its pipelines are made here and
// now. _compute_raster_camera_begin() leaves that to a first area light alone.
void RenderForwardClustered::_visibility_resolve_records_forward() {
	VisibilityResolve &vr = visibility_resolve;
	RenderList &opaque = render_list[RENDER_LIST_OPAQUE];
	const LocalVector<uint8_t> &compute_drawn = compute_raster.camera.drawn;
	bool any = false;
	if (vr.prepared) {
		for (VisibilityResolve::Batch &batch : vr.batches) {
			batch.elements = batch.multimesh ? 0 : batch.elements;
		}
		vr.resolved_elements -= vr.resolved_multimeshes;
		vr.resolved_multimeshes = 0;
	}
	for (uint32_t i = 0; i < opaque.element_info.size(); i++) {
		RenderElementInfo &info = opaque.element_info[i];
		if (!info.resolve_bits) {
			continue;
		}
		if (i < compute_drawn.size() && compute_drawn[i]) {
			if (vr.prepared && vr.keys[i] != 0) {
				VisibilityResolve::Batch &batch = vr.batches[vr.keys[i] - 1];
				batch.first_element = batch.elements == 0 ? i : batch.first_element;
				batch.elements++;
				vr.resolved_elements++;
				vr.resolved_multimeshes++;
			}
			continue;
		}
		any = true;
		vr.left_out[VisibilityResolve::LEFT_WAITING]++;
		info.resolve_bits = 0;
		info.resolve_request = 1;
		for (uint32_t b = 0; b < info.cluster_bands; b++) {
			mm_cull.cluster_jobs[info.cluster_job - 1 + b].flags &= ~128u;
		}
		if (vr.prepared) {
			vr.keys[i] = 0;
		}
	}
	if (vr.prepared) {
		_visibility_resolve_count();
	}
	if (!any) {
		return;
	}
	mm_cull.job_resolved.clear();
	mm_cull.marks_written = false; // The resolve's pixels mark no record (multimesh_cull.glsl).
}

// As _render_list_template() finds it for a hardware draw (ShaderSpecialization::motion_one_call).
bool RenderForwardClustered::_visibility_resolve_one_call(const GeometryInstanceSurfaceDataCache *p_surface, const SceneShaderForwardClustered::ShaderData *p_shader) const {
	if (!p_shader->uses_previous_vertex || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/motion_previous_vertex") || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/motion_specialization")) {
		return false;
	}
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	uint32_t current_offset = 0;
	uint32_t previous_offset = 0;
	RendererRD::MeshStorage::get_singleton()->_multimesh_get_motion_vectors_offsets(inst->data->base, current_offset, previous_offset);
	return current_offset == previous_offset && (!inst->store_transform_cache || inst->transform == inst->prev_transform);
}

void RenderForwardClustered::_visibility_resolve_prepare(const RenderDataRD *p_render_data) {
	VisibilityResolve &vr = visibility_resolve;
	RD *rd = RD::get_singleton();
	const RenderList &opaque = render_list[RENDER_LIST_OPAQUE];
	const uint32_t count = opaque.elements.size();
	vr.keys.resize(count);
	vr.element_specialization.resize(count);
	vr.batches.clear();
	if (!vr.multimeshes) { // else begun by _visibility_resolve_begin()
		vr.table.resize(MAX(count, 1u) * VISIBILITY_RESOLVE_ELEMENT_UINTS);
		memset(vr.table.ptr(), 0, vr.table.size() * sizeof(uint32_t));
		vr.record_words.clear();
	}
	vr.resolved_elements = 0;
	vr.resolved_multimeshes = 0;
	vr.prepared = true;
	const uint32_t element_words = MAX(count, 1u) * VISIBILITY_RESOLVE_ELEMENT_UINTS;

	// Compared whole: a hash alone could shade one element with another's specialization.
	HashMap<VisibilityResolve::BatchKey, uint32_t, VisibilityResolve::BatchKey> batch_of;
	for (uint32_t i = 0; i < count; i++) {
		vr.keys[i] = 0;
		const GeometryInstanceSurfaceDataCache *surf = opaque.elements[i];
		const RenderElementInfo &info = opaque.element_info[i];
		const GeometryInstanceForwardClustered *inst = surf->owner;
		SceneShaderForwardClustered::ShaderData *shader = surf->get_color_shader();
		// GPU-culled draws are drawn forward; cluster draws too, unless a lone mesh's carry their first triangle
		// (cluster job flag 8, _software_raster_element()).
		const bool cluster_ids = info.cluster_job != 0 && info.cluster_bands == 1 && (mm_cull.cluster_jobs[info.cluster_job - 1].flags & 8);
		uint32_t *e = vr.table.ptr() + i * VISIBILITY_RESOLVE_ELEMENT_UINTS;
		// A MultiMesh was taken before the prepass, which drew it for the resolve: its entry is filled.
		const bool multimesh = info.resolve_bits != 0;
		if (!multimesh) {
			if (!vr.meshes || info.cull_command != 0 || info.page_job != 0 || (info.cluster_job != 0 && !cluster_ids)) {
				continue;
			}
			if (!_visibility_resolve_element_ok(surf, info.uses_lightmap)) {
				continue;
			}
			if (!_visibility_resolve_element_fill(surf, info.lod_index, cluster_ids, e)) {
				continue;
			}
		}
		const RID material_set = surf->get_color_material() ? surf->get_color_material()->get_visibility_resolve_uniform_set() : RID();

		const VisibilityResolve::BatchKey key = { shader, surf->get_color_uniform_set(), _visibility_resolve_bits(surf, info, multimesh) };
		uint32_t batch;
		if (const uint32_t *b = batch_of.getptr(key)) {
			batch = *b;
		} else {
			batch = vr.batches.size();
			VisibilityResolve::Batch nb;
			nb.shader = shader;
			nb.material_uniform_set = material_set;
			nb.first_element = i;
			nb.multimesh = multimesh;
			nb.color_motion = multimesh && surf->color_motion;
			vr.batches.push_back(nb);
			batch_of.insert(key, batch);
		}
		vr.keys[i] = batch + 1;
		e[0] = batch + 1;
		vr.resolved_elements++;
		vr.resolved_multimeshes += multimesh;
	}

	// Instanced repeats (_fill_render_list) are one draw: resolved all together or not at all.
	for (uint32_t i = 0; i < count;) {
		const uint32_t repeat = MAX(opaque.element_info[i].repeat, 1u);
		bool same = true;
		for (uint32_t j = i + 1; j < MIN(i + repeat, count); j++) {
			same = same && vr.keys[j] == vr.keys[i];
		}
		if (!same) {
			for (uint32_t j = i; j < MIN(i + repeat, count); j++) {
				if (vr.keys[j] != 0) {
					vr.keys[j] = 0;
					vr.table[j * VISIBILITY_RESOLVE_ELEMENT_UINTS] = 0;
					vr.resolved_elements--;
				}
			}
		}
		i += repeat;
	}

	for (VisibilityResolve::Batch &batch : vr.batches) {
		batch.elements = 0;
	}
	for (uint32_t i = count; i-- > 0;) {
		if (vr.keys[i] != 0) {
			VisibilityResolve::Batch &batch = vr.batches[vr.keys[i] - 1];
			batch.first_element = i;
			batch.elements++;
			// The pixels whose normal and roughness the prepass left out: the software rasterizer's still meshes, and the
			// MultiMeshes the compute rasterizer drew.
			const bool raster_normals = compute_raster.camera_normals && opaque.element_info[i].resolve_bits != 0 && i < compute_raster.camera.drawn.size() && compute_raster.camera.drawn[i];
			batch.normals = batch.normals || (batch.multimesh ? raster_normals : software_raster.active && software_raster.jobs > 0);
			vr.table[i * VISIBILITY_RESOLVE_ELEMENT_UINTS + 5] = raster_normals ? 1 : 0;
		}
	}
	Size2i target_size = Size2i(1, 1);
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_valid()) {
		target_size = rb->get_internal_size();
	}
	// Dynamic resolution: the view covers the render size's part (the region at the origin).
	if (rb.is_valid() && p_render_data->render_region != Rect2i() && _region_is_rendered_part(p_render_data, rb)) {
		target_size = p_render_data->render_region.size;
	}

	const uint32_t element_bytes = element_words * sizeof(uint32_t);
	const uint32_t bytes = element_bytes + vr.record_words.size() * sizeof(uint32_t);
	if (vr.table_capacity < bytes) {
		if (vr.table_buffer.is_valid()) {
			rd->free_rid(vr.table_buffer);
		}
		vr.table_capacity = Math::next_power_of_2(bytes);
		BitField<RD::BufferCreationBits> addressed = 0;
		addressed.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		vr.table_buffer = rd->storage_buffer_create(vr.table_capacity, {}, 0, addressed);
		rd->set_resource_name(vr.table_buffer, "Visibility resolve table");
	}
	if (!vr.record_words.is_empty()) {
		// After the elements, each reached by its element.
		const uint64_t records_address = rd->buffer_get_device_address(vr.table_buffer) + element_bytes;
		for (uint32_t i = 0; i < count; i++) {
			if (opaque.element_info[i].resolve_bits) {
				uint32_t *e = vr.table.ptr() + i * VISIBILITY_RESOLVE_ELEMENT_UINTS;
				const uint64_t address = records_address + uint64_t(e[6]) * sizeof(uint32_t);
				e[6] = uint32_t(address);
				e[7] = uint32_t(address >> 32);
			}
		}
		rd->buffer_update(vr.table_buffer, element_bytes, vr.record_words.size() * sizeof(uint32_t), vr.record_words.ptr());
	}
	rd->buffer_update(vr.table_buffer, 0, element_bytes, vr.table.ptr());

	// Each batch's tiles: at worst as many as its elements cover, and a tile holds at most a material a pixel.
	const uint32_t tile_words = MAX(uint32_t(((target_size.width + 7) / 8) * ((target_size.height + 7) / 8)) * MIN(MAX(vr.batches.size(), 1u), 64u), 1u);
	if (vr.tile_capacity < tile_words) {
		if (vr.tile_buffer.is_valid()) {
			rd->free_rid(vr.tile_buffer);
		}
		vr.tile_capacity = tile_words;
		vr.tile_buffer = rd->storage_buffer_create(tile_words * sizeof(uint32_t));
	}
	vr.tiles_size = target_size;
	_visibility_resolve_count();
}

// Before the resolves: which screen tiles each batch covers (visibility_resolve_tiles.glsl).
void RenderForwardClustered::_visibility_resolve_tiles(const Ref<RenderSceneBuffersRD> &p_render_buffers) {
	VisibilityResolve &vr = visibility_resolve;
	RD *rd = RD::get_singleton();
	if (vr.tiles_version.is_null()) {
		Vector<String> modes;
		modes.push_back("\n#define MODE_COUNT\n");
		modes.push_back("\n#define MODE_ARGS\n");
		modes.push_back("\n#define MODE_SCATTER\n");
		vr.tiles_shader.initialize(modes);
		vr.tiles_version = vr.tiles_shader.version_create();
		for (int i = 0; i < 3; i++) {
			vr.tiles_pipelines[i] = rd->compute_pipeline_create(vr.tiles_shader.version_get_shader(vr.tiles_version, i));
		}
	}
	const uint32_t batches = vr.batches.size();
	if (vr.tile_batch_capacity < batches) {
		for (RID *buffer : { &vr.tile_draw_buffer, &vr.tile_cursor_buffer }) {
			if (buffer->is_valid()) {
				rd->free_rid(*buffer);
			}
		}
		vr.tile_batch_capacity = Math::next_power_of_2(MAX(batches, 64u));
		vr.tile_draw_buffer = rd->storage_buffer_create(vr.tile_batch_capacity * 4 * sizeof(uint32_t), {}, RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		vr.tile_cursor_buffer = rd->storage_buffer_create(vr.tile_batch_capacity * sizeof(uint32_t));
	}
	RENDER_TIMESTAMP("Visibility Resolve Tiles");
	rd->draw_command_begin_label("Visibility Resolve Tiles");
	rd->buffer_clear(vr.tile_draw_buffer, 0, batches * 4 * sizeof(uint32_t));
	RD::Uniform u_ids(RD::UNIFORM_TYPE_IMAGE, 0, p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids")));
	RD::Uniform u_elements(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, vr.table_buffer);
	RD::Uniform u_draws(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, vr.tile_draw_buffer);
	RD::Uniform u_cursors(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, vr.tile_cursor_buffer);
	RD::Uniform u_tiles(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, vr.tile_buffer);
	const int32_t push[4] = { vr.tiles_size.x, vr.tiles_size.y, int32_t(batches), int32_t(VISIBILITY_RESOLVE_ELEMENT_UINTS) };
	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	RD::ComputeListID list = rd->compute_list_begin();
	for (int i = 0; i < 3; i++) {
		if (i > 0) {
			rd->compute_list_add_barrier(list);
		}
		const RID shader = vr.tiles_shader.version_get_shader(vr.tiles_version, i);
		rd->compute_list_bind_compute_pipeline(list, vr.tiles_pipelines[i]);
		// Each mode binds what it uses.
		if (i == 0) {
			rd->compute_list_bind_uniform_set(list, cache->get_cache(shader, 0, u_ids, u_elements, u_draws), 0);
		} else if (i == 1) {
			rd->compute_list_bind_uniform_set(list, cache->get_cache(shader, 0, u_draws, u_cursors), 0);
		} else {
			rd->compute_list_bind_uniform_set(list, cache->get_cache(shader, 0, u_ids, u_elements, u_cursors, u_tiles), 0);
		}
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		if (i == 1) {
			rd->compute_list_dispatch(list, 1, 1, 1);
		} else {
			rd->compute_list_dispatch_threads(list, vr.tiles_size.x, vr.tiles_size.y, 1);
		}
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
}

// After the colour pass's own draws, in its draw list: one draw per batch over its tiles (visibility_resolve_inc.glsl),
// push constant base_index = the batch's key, which its elements carry in the table, uv_offset = the viewport's size.
void RenderForwardClustered::_visibility_resolve_draw(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, const RenderListParameters *p_params) {
	RD *rd = RD::get_singleton();
	const VisibilityResolve &vr = visibility_resolve;
	// Debug (startup): BERLENGA_VIS_RESOLVE_SKIP=1 leaves the resolved pixels unshaded, showing what the resolve covers.
	static const bool skip = OS::get_singleton()->get_environment("BERLENGA_VIS_RESOLVE_SKIP") == "1";
	if (skip) {
		return;
	}
	const bool separate_specular = p_params->color_pass_flags & COLOR_PASS_FLAG_SEPARATE_SPECULAR;
	const bool motion_vectors = p_params->color_pass_flags & COLOR_PASS_FLAG_MOTION_VECTORS;
	rd->draw_list_bind_uniform_set(p_draw_list, render_base_uniform_set, SCENE_UNIFORM_SET);
	rd->draw_list_bind_uniform_set(p_draw_list, p_params->visibility_resolve_uniform_set, RENDER_PASS_UNIFORM_SET);
	for (uint32_t b = 0; b < vr.batches.size(); b++) {
		const VisibilityResolve::Batch &batch = vr.batches[b];
		if (batch.elements == 0 || (p_params->color_motion_filter >= 0 && batch.color_motion != bool(p_params->color_motion_filter))) {
			continue;
		}
		RID pipeline = batch.shader->get_visibility_resolve_pipeline(p_framebuffer_format, separate_specular, motion_vectors, vr.element_specialization[batch.first_element]);
		ERR_CONTINUE_MSG(pipeline.is_null(), "Visibility resolve: no pipeline for a material whose resolve compiled; its surfaces are missing this frame.");
		rd->draw_list_bind_render_pipeline(p_draw_list, pipeline);
		if (batch.material_uniform_set.is_valid()) {
			rd->draw_list_bind_uniform_set(p_draw_list, batch.material_uniform_set, MATERIAL_UNIFORM_SET);
		}
		SceneState::PushConstant push_constant = {};
		push_constant.base_index = b + 1;
		push_constant.uv_offset = uint32_t(vr.tiles_size.x) | (uint32_t(vr.tiles_size.y) << 16);
		rd->draw_list_set_push_constant(p_draw_list, &push_constant, sizeof(SceneState::PushConstant) - sizeof(SceneState::PushConstantUbershader));
		rd->draw_list_draw_indirect(p_draw_list, false, vr.tile_draw_buffer, b * 4 * sizeof(uint32_t), 1, 0);
	}
}

// The normal-roughness resolve (docs/ideas/software-raster.md): after the compute rasterizers' emit passes, before
// anything reads the normals (SSAO, SSR, SSIL, GI), each batch's material fills the normal and roughness of the pixels
// they won, as the prepass's fragment stage would have; over its tiles, as _visibility_resolve_draw(), with the prepass's
// specialization.
void RenderForwardClustered::_visibility_resolve_draw_normal_roughness(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, RID p_uniform_set) {
	RD *rd = RD::get_singleton();
	const VisibilityResolve &vr = visibility_resolve;
	rd->draw_list_bind_uniform_set(p_draw_list, render_base_uniform_set, SCENE_UNIFORM_SET);
	rd->draw_list_bind_uniform_set(p_draw_list, p_uniform_set, RENDER_PASS_UNIFORM_SET);
	for (uint32_t b = 0; b < vr.batches.size(); b++) {
		const VisibilityResolve::Batch &batch = vr.batches[b];
		if (batch.elements == 0 || !batch.normals) {
			continue;
		}
		uint32_t element = batch.first_element;
		while (batch.multimesh && (vr.keys[element] != b + 1 || !compute_raster.camera.drawn[element])) {
			element++; // Only what compute drew has a prepass specialization here.
		}
		RID pipeline = batch.shader->get_visibility_resolve_normal_roughness_pipeline(p_framebuffer_format, vr.prepass_specialization[element]);
		ERR_CONTINUE_MSG(pipeline.is_null(), "Visibility resolve: no normal-roughness pipeline for a material whose resolve compiled; its small triangles lack normals this frame.");
		rd->draw_list_bind_render_pipeline(p_draw_list, pipeline);
		if (batch.material_uniform_set.is_valid()) {
			rd->draw_list_bind_uniform_set(p_draw_list, batch.material_uniform_set, MATERIAL_UNIFORM_SET);
		}
		SceneState::PushConstant push_constant = {};
		push_constant.base_index = b + 1;
		push_constant.uv_offset = uint32_t(vr.tiles_size.x) | (uint32_t(vr.tiles_size.y) << 16);
		rd->draw_list_set_push_constant(p_draw_list, &push_constant, sizeof(SceneState::PushConstant) - sizeof(SceneState::PushConstantUbershader));
		rd->draw_list_draw_indirect(p_draw_list, false, vr.tile_draw_buffer, b * 4 * sizeof(uint32_t), 1, 0);
	}
}

// The element table and the tiles it makes serve the colour pass too.
void RenderForwardClustered::_visibility_resolve_normal_roughness(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_normal_roughness, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index) {
	RD *rd = RD::get_singleton();
	_visibility_resolve_prepare(p_render_data);
	if (visibility_resolve.resolved_elements == 0) {
		return;
	}
	_visibility_resolve_tiles(p_render_buffers);
	RENDER_TIMESTAMP("Visibility Resolve Normals");
	rd->draw_command_begin_label("Visibility Resolve Normals");
	const RID resolve_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, p_render_data, RID(), p_samplers, p_uniform_buffer_index, false, true, true);
	const RID framebuffer = FramebufferCacheRD::get_singleton()->get_cache(p_normal_roughness);
	RD::DrawListID draw_list = rd->draw_list_begin(framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0u, Rect2i(Point2i(), visibility_resolve.tiles_size));
	_visibility_resolve_draw_normal_roughness(draw_list, rd->framebuffer_get_format(framebuffer), resolve_set);
	rd->draw_list_end();
	rd->draw_command_end_label();
}

bool RenderForwardClustered::_software_raster_initialize() {
	SoftwareRaster &sw = software_raster;
	if (sw.initialized) {
		return sw.supported;
	}
	sw.initialized = true;
	RD *rd = RD::get_singleton();
	if (!rd->has_feature(RD::SUPPORTS_BUFFER_INT64_ATOMICS) || !rd->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
		print_line("Software raster: needs 64-bit buffer atomics and buffer device addresses; small triangles are drawn in hardware.");
		return false;
	}
	String defines;
#ifdef REAL_T_IS_DOUBLE
	defines += "\n#define USE_DOUBLE_PRECISION\n";
#endif
	Vector<String> modes;
	modes.push_back("\n#define MODE_SEED\n");
	modes.push_back("\n#define MODE_RASTER\n");
	Vector<uint64_t> dynamic_buffers;
	dynamic_buffers.push_back(ShaderRD::DynamicBuffer::encode(0, 3)); // the opaque list's instance data (persistent)
	sw.shader.initialize(modes, defines, Vector<RD::PipelineImmutableSampler>(), dynamic_buffers);
	sw.shader_version = sw.shader.version_create();
	sw.pipeline_seed = rd->compute_pipeline_create(sw.shader.version_get_shader(sw.shader_version, 0));
	sw.pipeline_raster = rd->compute_pipeline_create(sw.shader.version_get_shader(sw.shader_version, 1));
	Vector<String> emit_modes;
	emit_modes.push_back("");
	sw.emit_shader.initialize(emit_modes);
	sw.emit_version = sw.emit_shader.version_create();
	sw.supported = sw.pipeline_seed.is_valid() && sw.pipeline_raster.is_valid() && sw.emit_shader.version_get_shader(sw.emit_version, 0).is_valid();
	if (!sw.supported) {
		ERR_PRINT("Software raster: its shaders failed; small triangles are drawn in hardware.");
	}
	return sw.supported;
}

// Before the camera's opaque list is filled (its cluster jobs made, _fill_instance_data()): whether this render's lone
// meshes drawn by clusters carry their first triangle for the visibility resolve, and whether small clusters go to the
// software rasterizer. Both need the resolve to run this frame, from the prepass's IDs.
void RenderForwardClustered::_software_raster_begin(const RenderDataRD *p_render_data, bool p_resolve_wanted, bool p_reverse_cull) {
	SoftwareRaster &sw = software_raster;
	sw.view = false;
	sw.active = false;
	sw.jobs = 0;
	sw.clusters = 0;
	sw.reuse_jobs = 0;
	visibility_resolve.prepared = false;
	if (!p_resolve_wanted || p_reverse_cull || !scene_shader.depth_prepass_enabled || get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_DISABLED || !mm_cull.view_valid) {
		return;
	}
	const Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (rb.is_null() || (p_render_data->render_region != Rect2i() && p_render_data->render_region != Rect2i(Point2i(), rb->get_internal_size()))) {
		return;
	}
	sw.view = true; // cluster draws carry their first triangle (cluster job flag 8)
	static const String env = OS::get_singleton()->get_environment("BERLENGA_SW_RASTER");
	const bool wanted = env == "1" || (env != "0" && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/software_raster"));
	if (!wanted || p_render_data->scene_data->cam_orthogonal || !_software_raster_initialize()) {
		return;
	}
	// Pixels per world unit at view depth 1: half the viewport height times the projection's y scale.
	// With dynamic resolution the frame draws at the render size (docs/ideas/dynamic-resolution.md).
	sw.pixel_scale = 0.5f * float(rb->get_render_size().height) * Math::abs(float(p_render_data->scene_data->cam_projection.columns[1][1]));
	// BERLENGA_SW_RASTER_ALL=1 (tests): every cluster that fits the rasterizer's box, whatever its triangles' size.
	static const bool all = OS::get_singleton()->get_environment("BERLENGA_SW_RASTER_ALL") == "1";
	sw.max_edge = all ? 1e9f : float(GLOBAL_GET_CACHED(float, "rendering/gpu_driven/software_raster_max_edge_px"));
	{
		static const String bound_env = OS::get_singleton()->get_environment("BERLENGA_SW_RASTER_EDGE_BOUND");
		sw.edge_bound = bound_env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/software_raster_edge_bound") : bound_env == "1";
	}
	sw.active = sw.pixel_scale > 0.0f;
}

// A camera opaque element that _mm_cluster_element() gave cluster job p_cluster_job (1 based, one band): when the
// visibility resolve can take it, its draws carry their first triangle (job flag 8, instance flag), and when its
// vertices and indices are what the software rasterizer reads, its small clusters go there (flag 16).
bool RenderForwardClustered::_software_raster_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_cluster_job, uint32_t p_element, uint32_t &r_instance_flags) {
	SoftwareRaster &sw = software_raster;
	MultiMeshCull &c = mm_cull;
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	SceneShaderForwardClustered::ShaderData *shader = p_surface->shader;
	if ((inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) || p_surface->prepass_motion || p_surface->color_motion || !shader) {
		return false;
	}
	// Still surfaces whose vertex() leaves the position alone: the rasterizer transforms the mesh's own positions.
	if (!shader->mesh_cull_safe || shader->writes_depth || shader->uses_world_coordinates || shader->depth_draw == SceneShaderForwardClustered::ShaderData::DEPTH_DRAW_DISABLED || shader->depth_test != SceneShaderForwardClustered::ShaderData::DEPTH_TEST_ENABLED) {
		return false;
	}
	if (!_visibility_resolve_element_ok(p_surface, p_surface->sort.uses_lightmap)) {
		return false;
	}
	uint32_t entry[VISIBILITY_RESOLVE_ELEMENT_UINTS];
	if (!_visibility_resolve_element_fill(p_surface, p_surface->sort.lod_index, true, entry)) {
		return false;
	}
	MultiMeshCull::ClusterJob &job = c.cluster_jobs[p_cluster_job - 1];
	job.flags |= 8;
	r_instance_flags |= INSTANCE_DATA_FLAG_CLUSTER_TRIANGLE_BASE;

	const uint32_t position_format = entry[8 + 3] >> 16;
	if (!sw.active || shader->thin_shadow_caster || entry[1] == 0 || (position_format != 0 && position_format != 3)) {
		return true; // VISIBILITY_RESOLVE_FORMAT_R32G32B32_SFLOAT or _R16G16B16A16_UNORM (compressed) only; a thin caster marks its pixels in hardware
	}
	RSE::CullMode cull_mode = shader->cull_mode;
	job.flags |= 16;
	if (sw.edge_bound) {
		job.flags |= 32;
	}
	job.sw_pixel_scale = sw.pixel_scale;
	job.sw_max_edge = sw.max_edge;
	if (c.sw_job_data.size() < c.cluster_jobs.size() * SOFTWARE_RASTER_JOB_UINTS) {
		c.sw_job_data.resize(c.cluster_jobs.size() * SOFTWARE_RASTER_JOB_UINTS);
	}
	uint32_t *w = c.sw_job_data.ptr() + (p_cluster_job - 1) * SOFTWARE_RASTER_JOB_UINTS;
	memset(w, 0, SOFTWARE_RASTER_JOB_UINTS * sizeof(uint32_t));
	w[0] = entry[8 + 0]; // position address
	w[1] = entry[8 + 1];
	w[2] = entry[8 + 2]; // offset
	w[3] = entry[8 + 3]; // stride | format << 16
	w[4] = entry[2]; // index address
	w[5] = entry[3];
	w[6] = entry[1]; // 1: 16 bit, 2: 32 bit
	w[7] = p_element; // instance data index
	w[8] = cull_mode == RSE::CULL_MODE_BACK ? 1 : (cull_mode == RSE::CULL_MODE_FRONT ? 2 : 0);
	// Vertex reuse: the level's per-cluster vertex lists (MeshStorage _mesh_cluster_local_data()), built while
	// rendering/gpu_driven/software_raster_vertex_reuse was on; none, and each triangle transforms its corners.
	uint32_t local_triangles = 0;
	const RID local_buffer = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_cluster_local_buffer(p_surface->surface, p_surface->sort.lod_index, local_triangles);
	if (local_buffer.is_valid()) {
		const uint64_t local_address = RD::get_singleton()->buffer_get_device_address(local_buffer);
		w[9] = uint32_t(local_address);
		w[10] = uint32_t(local_address >> 32);
		w[11] = local_triangles;
		sw.reuse_jobs++;
	}
	sw.jobs++;
	sw.clusters += job.cluster_count;
	c.sw_list_needed = uint32_t(MIN(uint64_t(c.sw_list_needed) + job.cluster_count, uint64_t(UINT32_MAX)));
	return true;
}

// After the camera's prepass (both phases): the software rasterizer's clusters into the 64-bit visibility buffer, seeded
// from the prepass's depth, and the pixels they won into the depth and triangle IDs (emit). Their normals and roughness
// come from _visibility_resolve_normal_roughness().
void RenderForwardClustered::_software_raster_run(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth_texture) {
	SoftwareRaster &sw = software_raster;
	MultiMeshCull &c = mm_cull;
	if (!sw.active || sw.jobs == 0) {
		return;
	}
	RD *rd = RD::get_singleton();
	// The buffer holds the internal size; the passes cover what the frame draws: the render size's part at the origin
	// with dynamic resolution (docs/ideas/dynamic-resolution.md), else the whole size (rows of that width).
	const Size2i internal_size = p_render_buffers->get_internal_size();
	const Size2i size = p_render_data->render_region != Rect2i() ? p_render_data->render_region.size.min(internal_size) : internal_size;
	const Rect2i drawn = Rect2i(Point2i(), size);
	if (sw.vis_size != internal_size || sw.vis_buffer.is_null()) {
		if (sw.vis_buffer.is_valid()) {
			rd->free_rid(sw.vis_buffer);
		}
		sw.vis_size = internal_size;
		sw.vis_buffer = rd->storage_buffer_create(uint32_t(internal_size.width) * uint32_t(internal_size.height) * sizeof(uint64_t));
		rd->set_resource_name(sw.vis_buffer, "Software raster visibility");
	}
	const uint32_t job_uints = c.cluster_jobs.size() * SOFTWARE_RASTER_JOB_UINTS;
	if (c.sw_job_data.size() < job_uints) {
		c.sw_job_data.resize(job_uints);
	}
	rd->buffer_update(c.sw_job_buffer, 0, job_uints * sizeof(uint32_t), c.sw_job_data.ptr());

	const RID ids = p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids"));
	const RID seed_shader = sw.shader.version_get_shader(sw.shader_version, 0);
	const RID raster_shader = sw.shader.version_get_shader(sw.shader_version, 1);
	int32_t push[4] = { size.width, size.height, 0, 0 };

	RENDER_TIMESTAMP("Software Raster");
	rd->draw_command_begin_label("Software Raster");
	RD::ComputeListID list = rd->compute_list_begin();
	{
		RD::Uniform u_vis(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, sw.vis_buffer);
		RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>{ RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED), p_depth_texture });
		rd->compute_list_bind_compute_pipeline(list, sw.pipeline_seed);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache(seed_shader, 0, u_vis, u_depth), 0);
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_threads(list, size.width, size.height, 1);
	}
	rd->compute_list_add_barrier(list);
	{
		RD::Uniform u_vis(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, sw.vis_buffer);
		RD::Uniform u_list(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, c.sw_list_buffer);
		RD::Uniform u_jobs(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, c.sw_job_buffer);
		RD::Uniform u_instances(RD::UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC, 3, scene_state.instance_buffer[RENDER_LIST_OPAQUE]._get(0u));
		RD::Uniform u_scene(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 4, p_render_data->scene_data->get_uniform_buffer());
		rd->compute_list_bind_compute_pipeline(list, sw.pipeline_raster);
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache(raster_shader, 0, u_vis, u_list, u_jobs, u_instances, u_scene), 0);
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_indirect(list, c.sw_list_buffer, 0);
	}
	rd->compute_list_end();

	// Emit: the won pixels' depth and IDs.
	{
		const RID fb = FramebufferCacheRD::get_singleton()->get_cache(ids, p_depth_texture);
		const RD::FramebufferFormatID fb_format = rd->framebuffer_get_format(fb);
		RID *pipeline = sw.emit_pipelines.getptr(fb_format);
		if (!pipeline) {
			RD::PipelineRasterizationState raster_state;
			raster_state.full_rate_shading = true; // Berlenga: adaptive VRS. One visibility id per pixel.
			raster_state.cull_mode = RD::POLYGON_CULL_DISABLED;
			RD::PipelineDepthStencilState depth_state;
			depth_state.enable_depth_test = true;
			depth_state.enable_depth_write = true;
			depth_state.depth_compare_operator = RD::COMPARE_OP_ALWAYS; // the rasterizer kept only what beat the prepass
			RendererRD::ScreenSpaceShadows::mark_thin_caster(fb_format, false, depth_state);
			sw.emit_pipelines[fb_format] = rd->render_pipeline_create(sw.emit_shader.version_get_shader(sw.emit_version, 0), fb_format, RD::INVALID_ID, RD::RENDER_PRIMITIVE_TRIANGLES, raster_state, RD::PipelineMultisampleState(), depth_state, RD::PipelineColorBlendState::create_disabled(1), 0);
			pipeline = sw.emit_pipelines.getptr(fb_format);
		}
		const RID emit_shader = sw.emit_shader.version_get_shader(sw.emit_version, 0);
		RD::Uniform u_vis(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, sw.vis_buffer);
		RD::Uniform u_list(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, c.sw_list_buffer);
		RD::Uniform u_jobs(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, c.sw_job_buffer);
		RD::DrawListID draw_list = rd->draw_list_begin(fb, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0u, drawn);
		rd->draw_list_bind_render_pipeline(draw_list, *pipeline);
		rd->draw_list_bind_uniform_set(draw_list, UniformSetCacheRD::get_singleton()->get_cache(emit_shader, 0, u_vis, u_list, u_jobs), 0);
		rd->draw_list_set_push_constant(draw_list, push, sizeof(push));
		rd->draw_list_draw(draw_list, false, 1, 3);
		rd->draw_list_end();
	}

	rd->draw_command_end_label();
	sw.stats_pending = _visibility_stats_enabled();
}

// BERLENGA_VIS_STATS=1: what the last render's software rasterizer took (reads the list's header back: benches only).
void RenderForwardClustered::_software_raster_stats_print() {
	SoftwareRaster &sw = software_raster;
	if (!sw.stats_pending) {
		return;
	}
	sw.stats_pending = false;
	const Vector<uint8_t> header = RD::get_singleton()->buffer_get_data(mm_cull.sw_list_buffer, 0, 4 * sizeof(uint32_t));
	const uint32_t *h = reinterpret_cast<const uint32_t *>(header.ptr());
	print_line(vformat("SW_RASTER jobs=%d reuse_jobs=%d clusters=%d listed=%d capacity=%d", sw.jobs, sw.reuse_jobs, sw.clusters, h[0], h[3]));
}

bool RenderForwardClustered::_visibility_stats_enabled() {
	static const bool enabled = OS::get_singleton()->get_environment("BERLENGA_VIS_STATS") == "1";
	return enabled;
}

void RenderForwardClustered::_visibility_stats_dispatch(Ref<RenderSceneBuffersRD> p_render_buffers, const Size2i &p_drawn_size) {
	VisibilityStats &v = visibility_stats;
	RD *rd = RD::get_singleton();
	if (v.shader_version.is_null()) {
		Vector<String> modes;
		modes.push_back("\n");
		v.shader.initialize(modes);
		v.shader_version = v.shader.version_create();
		v.pipeline = rd->compute_pipeline_create(v.shader.version_get_shader(v.shader_version, 0));
		v.buffer = rd->storage_buffer_create(VisibilityStats::STATS_UINTS * sizeof(uint32_t));
		rd->set_resource_name(v.buffer, "Visibility stats");
	}
	if (v.pending) {
		return; // one measurement at a time (another viewport this frame)
	}
	// Each opaque element's class, by its instance data index (the prepass wrote 1 + that index): what a resolve could
	// take over. 0 static (no discard, not moving), 1 static with alpha clip or discard, 2 moving (wind, skinning,
	// moved: the motion pass's surfaces, which the resolve would have to re-run vertex() for per corner).
	const RenderList &opaque = render_list[RENDER_LIST_OPAQUE];
	const uint32_t element_count = MAX(opaque.elements.size(), 1u);
	v.class_data.resize(element_count);
	v.class_data[0] = 0;
	for (uint32_t i = 0; i < opaque.elements.size(); i++) {
		const GeometryInstanceSurfaceDataCache *surf = opaque.elements[i];
		uint32_t cls = 0;
		// Moving as _fill_render_list decides it for the motion pass (which runs only under upscaling, so test it here).
		const GeometryInstanceForwardClustered *inst = surf->owner;
		const bool multimesh_moves = !(inst->base_flags & INSTANCE_DATA_FLAG_PARTICLES) && (inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) && RendererRD::MeshStorage::get_singleton()->_multimesh_uses_motion_vectors_offsets(inst->data->base);
		const bool moving = inst->transform_status == GeometryInstanceForwardClustered::TransformStatus::MOVED || inst->mesh_instance.is_valid() || (inst->base_flags & INSTANCE_DATA_FLAG_PARTICLES) || multimesh_moves;
		if (moving || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_MOTION_VECTOR)) {
			cls = 2;
		} else if (surf->shader && (surf->shader->uses_alpha_clip || (surf->shader->uses_discard && !surf->shader->discard_only_camera_cutout))) {
			cls = 1;
		}
		v.class_data[i] = cls;
	}
	if (v.classes_capacity < element_count) {
		if (v.classes.is_valid()) {
			rd->free_rid(v.classes);
		}
		v.classes_capacity = Math::next_power_of_2(element_count);
		v.classes = rd->storage_buffer_create(v.classes_capacity * sizeof(uint32_t));
		rd->set_resource_name(v.classes, "Visibility classes");
	}
	rd->buffer_update(v.classes, 0, element_count * sizeof(uint32_t), v.class_data.ptr());
	const RID ids = p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids"));
	v.size = p_drawn_size; // the render size's part with dynamic resolution (docs/ideas/dynamic-resolution.md)
	rd->buffer_clear(v.buffer, 0, VisibilityStats::STATS_UINTS * sizeof(uint32_t));
	LocalVector<RD::Uniform> uniforms;
	RD::Uniform u_ids;
	u_ids.uniform_type = RD::UNIFORM_TYPE_IMAGE;
	u_ids.binding = 0;
	u_ids.append_id(ids);
	uniforms.push_back(u_ids);
	RD::Uniform u_buffer;
	u_buffer.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	u_buffer.binding = 1;
	u_buffer.append_id(v.buffer);
	uniforms.push_back(u_buffer);
	RD::Uniform u_classes;
	u_classes.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
	u_classes.binding = 2;
	u_classes.append_id(v.classes);
	uniforms.push_back(u_classes);
	const RID shader = v.shader.version_get_shader(v.shader_version, 0);
	RENDER_TIMESTAMP("Visibility Stats");
	rd->draw_command_begin_label("Visibility Stats");
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, v.pipeline);
	rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shader, 0, uniforms), 0);
	int32_t push[4] = { v.size.x, v.size.y, int32_t(opaque.elements.size()), 0 };
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch_threads(list, (v.size.x + 1) / 2, (v.size.y + 1) / 2, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();
	v.pending = true;
}

// Step 5j, the visible-record filter (docs/ideas/gpu-driven-plants.md). A job may be filtered when every element
// drawing from it in the camera's colour or motion pass also drew, whole and from the job it is keyed by, in the
// prepass: the opaque list's jobs (drawn by the prepass) by themselves, a motion job by the opaque job of each of its
// surfaces. Alpha and OIT draws, cluster draws and surfaces outside the prepass rule a job out.
void RenderForwardClustered::_mm_visible_note(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_cull_command, uint32_t p_job, uint32_t p_cluster_job) {
	MultiMeshCull &c = mm_cull;
	if (!c.visible_filter_view || p_cull_command == 0 || p_job >= c.job_visible_ok.size()) {
		return;
	}
	uint32_t source = 0xFFFFFFFF;
	if (c.view_recull && !c.view_occlusion) {
		if (p_cluster_job == 0 && (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH)) {
			c.prepass_job_of_surface.insert(p_surface, p_job);
			source = p_job;
		}
	} else if (c.view_occlusion && p_cluster_job == 0) {
		const uint32_t *found = c.prepass_job_of_surface.getptr(p_surface);
		if (found) {
			source = *found;
		}
	}
	if (source == 0xFFFFFFFF) {
		c.job_visible_ok[p_job] = 0;
		return;
	}
	uint32_t &s = c.job_visible_source[p_job];
	if (s == 0xFFFFFFFF) {
		s = source;
	} else if (s != source) {
		c.job_visible_ok[p_job] = 0;
	}
}

void RenderForwardClustered::_mm_visible_marks(Ref<RenderSceneBuffersRD> p_render_buffers) {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	if (c.mark_buffer.is_null() || c.list_used == 0) {
		return;
	}
	const RID ids = p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids"));
	const Size2i size = p_render_buffers->get_internal_size();
	rd->buffer_clear(c.mark_buffer, 0, MIN(c.list_used / 32 + 1, c.mark_capacity) * sizeof(uint32_t));
	LocalVector<RD::Uniform> uniforms;
	RD::Uniform u_ids;
	u_ids.uniform_type = RD::UNIFORM_TYPE_IMAGE;
	u_ids.binding = 0;
	u_ids.append_id(ids);
	uniforms.push_back(u_ids);
	const RID shader = c.shader.version_get_shader(c.shader_version, 4);
	RENDER_TIMESTAMP("Visible Record Marks");
	rd->draw_command_begin_label("Visible Record Marks");
	RD::ComputeListID list = rd->compute_list_begin();
	rd->compute_list_bind_compute_pipeline(list, c.pipeline_mark);
	rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
	rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shader, 2, uniforms), 2);
	uint32_t push[8] = { uint32_t(size.x), uint32_t(size.y), 0, 0, 0, 0, 0, 0 };
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch_threads(list, size.x, size.y, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();
	c.marks_written = true;
}

void RenderForwardClustered::_visibility_stats_print() {
	VisibilityStats &v = visibility_stats;
	if (!v.pending) {
		return;
	}
	v.pending = false;
	const Vector<uint8_t> data = RD::get_singleton()->buffer_get_data(v.buffer, 0, VisibilityStats::STATS_UINTS * sizeof(uint32_t));
	const uint32_t *s = reinterpret_cast<const uint32_t *>(data.ptr());
	// Forward shades 4 lanes per (triangle, quad); a visibility resolve one per covered pixel.
	const double forward_lanes = 4.0 * s[2];
	const double resolve_lanes = s[0];
	print_line(vformat("VIS_STATS size=%dx%d pixels=%d quads=%d tri_quads=%d single_px=%d quads_by_tris=%d,%d,%d,%d forward_lanes=%d resolve_lanes=%d quad_efficiency=%.3f lane_ratio=%.2f",
			v.size.x, v.size.y, s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], int64_t(forward_lanes), int64_t(resolve_lanes),
			forward_lanes > 0.0 ? resolve_lanes / forward_lanes : 0.0, resolve_lanes > 0.0 ? forward_lanes / resolve_lanes : 0.0));
	// By class (static, static with discard, moving): each class's share of the pixels and its own lane ratio, i.e. what
	// a resolve serving only that class would save (docs/ideas/visibility-buffer.md, phase 2 sizing).
	static const char *names[3] = { "static", "discard", "moving" };
	String line = "VIS_CLASSES";
	for (int c = 0; c < 3; c++) {
		const double px = s[8 + c];
		const double lanes = 4.0 * s[11 + c];
		line += vformat(" %s_pixels=%d %s_share=%.3f %s_lane_ratio=%.2f", names[c], int64_t(px), names[c], resolve_lanes > 0.0 ? px / resolve_lanes : 0.0, names[c], px > 0.0 ? lanes / px : 0.0);
	}
	print_line(line);
}

bool RenderForwardClustered::_mm_cull_stats_enabled() {
	static const bool stats = OS::get_singleton()->get_environment("BERLENGA_MM_CULL_STATS") == "1";
	return stats;
}

bool RenderForwardClustered::supports_multimesh_record_ranges(uint32_t p_view_count) const {
	return p_view_count == 1 && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling");
}

// The last render's culling for RenderingServer.get_perf_feature_counters().
void RenderForwardClustered::_mm_cull_perf_features() {
	const MultiMeshCull &c = mm_cull;
	multimesh_cull_jobs_perf_features(c.jobs.ptr(), c.jobs_dispatched, c.counter_buffer, MM_CULL_MAX_BANDS, c.uncut_draws, c.empty_draws);
	perf_feature_set(PERF_CLUSTER_JOBS, c.cluster_jobs_dispatched);
	uint32_t guessed = 0;
	for (uint32_t i = 0; i < c.cluster_jobs_dispatched; i++) {
		guessed += c.cluster_jobs[i].flags & 256 ? 1 : 0;
	}
	perf_feature_set(PERF_CLUSTER_JOBS_GUESSED, guessed);
	perf_feature_set(PERF_CLUSTER_JOBS_TESTED, c.cluster_jobs_tested);
	perf_feature_set(PERF_CLUSTER_JOBS_BATCHED, c.cluster_jobs_batched);
	perf_feature_set(PERF_CLUSTER_PAIRS, c.cluster_pairs);
	perf_feature_set(PERF_PREPASS_TWO_PHASE, c.two_phase_ran);
	perf_feature_set(PERF_VISIBLE_RECORD_FILTER, c.visible_filter_jobs);
	perf_feature_set(PERF_SHADOW_SHARED_JOBS, c.shared_jobs);
	perf_feature_set(PERF_CULL_JOBS_RUN, c.stat_cull_jobs);
	perf_feature_set(PERF_CULL_DISPATCHES, c.stat_cull_dispatches);
	if (c.part_jobs.is_empty()) { // Nothing to read back: not the last frame's counts.
		perf_feature_set(PERF_PARTS_TESTED, 0);
		perf_feature_set(PERF_PARTS_DRAWN, 0);
		perf_feature_set(PERF_PARTS_UNCUT, 0);
	}
	if (!c.perf_reculled) {
		perf_feature_set(PERF_CULL_RECORDS_PREPASS, 0);
		perf_feature_set(PERF_CULL_RECORDS_OCCLUDED, 0);
		perf_feature_set(PERF_CULL_RECORDS_UNMARKED, 0);
	}
	if (c.cluster_pairs == 0) {
		perf_feature_set(PERF_CLUSTER_PAIRS_TESTED, 0);
	} else if (perf_feature_take_readback(PERF_READBACK_CLUSTERS)) { // Not with the instance jobs': lone meshes have none.
		RD::get_singleton()->buffer_get_data_async(c.cluster_batch_buffer, callable_mp_static(&RenderForwardClustered::_mm_cull_cluster_batch_read), 0, MultiMeshCull::CLUSTER_BATCH_HEADER_BYTES);
	}
}

void RenderForwardClustered::_mm_cull_cluster_batch_read(const Vector<uint8_t> &p_data) {
	if (p_data.size() >= int64_t(MultiMeshCull::CLUSTER_BATCH_HEADER_BYTES)) {
		perf_feature_set(PERF_CLUSTER_PAIRS_TESTED, int64_t(reinterpret_cast<const uint32_t *>(p_data.ptr())[4]) * 64); // multimesh_cull.glsl's ClusterBatch.frame_groups
	}
}

// The two-phase prepass's records (what phase 1 listed), then the colour pass's count of page clusters.
void RenderForwardClustered::_mesh_hiz_counts_read(const Vector<uint8_t> &p_data) {
	const int64_t slots = p_data.size() / 16 - 1;
	if (slots < 0) {
		return;
	}
	const uint32_t *records = reinterpret_cast<const uint32_t *>(p_data.ptr());
	int64_t held_back = 0;
	for (int64_t i = 0; i < slots; i++) {
		held_back += records[i * 4 + 3];
	}
	perf_feature_set(PERF_PAGE_CLUSTERS_HELD_BACK, held_back);
	perf_feature_set(PERF_PAGE_CLUSTERS_TESTED, records[slots * 4 + 0]);
	perf_feature_set(PERF_PAGE_CLUSTERS_HIDDEN, records[slots * 4 + 1]);
	perf_feature_set(PERF_PAGE_KTRIS_DRAWN, records[slots * 4 + 2] / 1000);
	perf_feature_set(PERF_PAGE_CLUSTERS_SMALL, records[slots * 4 + 3]);
}

void RenderForwardClustered::_mm_cull_prepass_read(const Vector<uint8_t> &p_data) {
	const uint32_t *counts = reinterpret_cast<const uint32_t *>(p_data.ptr());
	int64_t drawn = 0;
	for (int64_t i = 0; i < p_data.size() / int64_t(sizeof(uint32_t)); i++) {
		drawn += counts[i];
	}
	perf_feature_set(PERF_CULL_RECORDS_PREPASS, drawn);
}

void RenderForwardClustered::_mm_cull_tally_read(const Vector<uint8_t> &p_data) {
	if (p_data.size() < int64_t(2 * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *tally = reinterpret_cast<const uint32_t *>(p_data.ptr());
	perf_feature_set(PERF_CULL_RECORDS_OCCLUDED, tally[0]);
	perf_feature_set(PERF_CULL_RECORDS_UNMARKED, tally[1]);
}

void RenderForwardClustered::_mm_cull_parts_read(const Vector<uint8_t> &p_data) {
	if (p_data.size() < int64_t(MultiMeshCull::PART_HEADER_UINTS * sizeof(uint32_t))) {
		return;
	}
	const uint32_t *header = reinterpret_cast<const uint32_t *>(p_data.ptr());
	perf_feature_set(PERF_PARTS_TESTED, header[9]); // multimesh_cull.glsl's PartRanges
	perf_feature_set(PERF_PARTS_DRAWN, header[10]);
	perf_feature_set(PERF_PARTS_UNCUT, header[11]);
}

// p_scene: a scene's render follows. A height field's (_render_particle_collider_heightfield()) comes before the scenes of
// its frame, takes no page jobs and is left out of the counts of what the scenes draw.
void RenderForwardClustered::_mm_cull_begin(const RenderDataRD *p_render_data, bool p_scene) {
	page_raster = p_scene && RendererRD::MeshStorage::geometry_pages_drawable() ? RendererRD::MeshStorage::get_singleton()->get_geometry_page_raster() : nullptr;
	if (page_raster) {
		page_raster->begin_frame(RendererRD::MeshStorage::get_singleton()->get_geometry_streaming());
	}
	_visibility_stats_print(); // the last render's measurement (a read back: benches only)
	_software_raster_stats_print();
	MultiMeshCull &c = mm_cull;
	c.frame_time = p_render_data && p_render_data->scene_data ? float(p_render_data->scene_data->time) : 0.0f;
	// As RendererSceneCull::_render_scene() decides visibility_record_ranges.
	c.record_ranges = p_render_data && p_render_data->scene_data && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_visibility_range") && supports_multimesh_record_ranges(p_render_data->scene_data->view_count) && p_render_data->reflection_probe.is_null() && !pathtracing_is_used(p_render_data->environment, p_render_data->viewport);
	c.view_valid = false;
	if (c.perf_counted) {
		_mm_cull_perf_features();
	}
	// A render without culls leaves the request to the next one.
	if (_compute_raster_tally_read_back(false)) {
		compute_raster.tally_asked = false;
	}
	_compute_raster_tally_read_back(true);
	c.perf_counted = p_scene && perf_render_counted();
	compute_raster.tally_asked = perf_feature_take_readback(PERF_READBACK_COMPUTE_RASTER) || compute_raster.tally_asked || _mm_cull_stats_enabled();
	compute_raster.tally_wanted = compute_raster.tally_asked && c.perf_counted;
	c.perf_reculled = false;
	c.shared_jobs = 0;
	// BERLENGA_MM_CULL_STATS=1: what the last render's jobs kept (reads the counters back, so it stalls: benches only).
	const bool stats = _mm_cull_stats_enabled();
	if (stats && c.jobs_dispatched > 0) {
		const Vector<uint8_t> counts = RD::get_singleton()->buffer_get_data(c.counter_buffer, 0, c.jobs_dispatched * MM_CULL_MAX_BANDS * sizeof(uint32_t));
		const uint32_t *kept = reinterpret_cast<const uint32_t *>(counts.ptr());
		uint64_t total = 0;
		uint64_t drawn = 0;
		uint64_t per_band[MM_CULL_MAX_BANDS] = {};
		for (uint32_t i = 0; i < c.jobs_dispatched; i++) {
			total += c.jobs[i].count;
			for (uint32_t b = 0; b < MM_CULL_MAX_BANDS; b++) {
				drawn += kept[c.jobs[i].counter + b];
				per_band[b] += kept[c.jobs[i].counter + b]; // by band: the instance's own LOD, then each coarser one
			}
		}
		String bands_text;
		for (uint32_t b = 0; b < MM_CULL_MAX_BANDS; b++) {
			bands_text += (b ? "," : "") + itos(per_band[b]);
		}
		print_line(vformat("MM_CULL jobs=%d commands=%d instances=%d drawn=%d (%.1f%%) lod_bands=%s", c.jobs_dispatched, c.commands_dispatched, total, drawn, total ? 100.0 * double(drawn) / double(total) : 0.0, bands_text));
		// Room in the record lists: what each kind of job reserves, and the buffer's size.
		uint64_t multi_view_entries = 0;
		for (uint32_t i = 0; i < c.jobs_dispatched; i++) {
			multi_view_entries += c.jobs[i].views ? _mm_job_band_start(c.jobs[i], MM_CULL_MAX_BANDS) : 0;
		}
		uint64_t cluster_entries = 0;
		for (const MultiMeshCull::ClusterJob &cj : c.cluster_jobs) {
			cluster_entries += cj.instance_job != 0xFFFFFFFF ? uint64_t(cj.record_count) * cj.cluster_count : 0;
		}
		print_line(vformat("MM_CULL_LISTS entries=%d multi_view=%d clusters=%d capacity=%d", c.list_used, multi_view_entries, cluster_entries, c.list_capacity));
		// Per view: instances and triangles the GPU kept, and the share whose material discards (alpha-tested
		// fragments: no early depth, the fragment shader runs for every covered sample).
		const uint32_t stat_n = MIN(c.stat_command_view.size(), c.command_counters.size());
		struct ViewStat {
			uint64_t instances = 0;
			uint64_t tris = 0;
			uint64_t alpha_tris = 0;
			uint64_t heavy_tris = 0; // Of levels heavy enough for clusters, drawn whole.
		};
		HashMap<uint32_t, ViewStat> per_view;
		LocalVector<uint32_t> order;
		for (uint32_t i = 0; i < stat_n; i++) {
			if (c.stat_clustered_jobs.has(c.command_counters[i] / MM_CULL_MAX_BANDS)) {
				continue; // drawn by its clusters, counted below
			}
			const uint32_t k = kept[c.command_counters[i]];
			const uint32_t v = c.stat_command_view[i];
			if (!per_view.has(v)) {
				per_view[v] = ViewStat();
				order.push_back(v);
			}
			const uint64_t tris = uint64_t(k) * c.stat_command_tris[i];
			ViewStat &acc = per_view[v];
			acc.instances += k;
			acc.tris += tris;
			acc.alpha_tris += c.stat_command_alpha[i] ? tris : 0;
			acc.heavy_tris += c.stat_command_tris[i] >= ClusterOrder::MIN_TRIANGLES ? tris : 0;
		}
		// The camera's opaque jobs count twice: the prepass's draws, then the colour pass's after its re-cull, which
		// leaves out what no prepass pixel kept. The counters above hold the second; this is the first.
		if (c.stat_prepass_jobs > 0) {
			const Vector<uint8_t> prepass_counts = RD::get_singleton()->buffer_get_data(c.stat_prepass_counters, 0, c.stat_prepass_jobs * MM_CULL_MAX_BANDS * sizeof(uint32_t));
			const uint32_t *drew = reinterpret_cast<const uint32_t *>(prepass_counts.ptr());
			uint64_t instances = 0, tris = 0, shown = 0;
			LocalVector<Pair<uint64_t, uint32_t>> most;
			for (uint32_t i = 0; i < stat_n; i++) {
				const uint32_t counter = c.command_counters[i];
				if (counter / MM_CULL_MAX_BANDS >= c.stat_prepass_jobs || !(c.jobs[counter / MM_CULL_MAX_BANDS].flags & 8) || c.stat_clustered_jobs.has(counter / MM_CULL_MAX_BANDS)) {
					continue;
				}
				const uint64_t t = uint64_t(drew[counter]) * c.stat_command_tris[i];
				instances += drew[counter];
				tris += t;
				shown += uint64_t(kept[counter]) * c.stat_command_tris[i];
				most.push_back(Pair<uint64_t, uint32_t>(t, i));
			}
			if (c.part_jobs_uploaded > 0 && c.stat_part_ranges.is_valid()) {
				// The parts tested one by one: what their commands drew instead of every part of their records.
				const Vector<uint8_t> pre_bytes = RD::get_singleton()->buffer_get_data(c.stat_part_ranges);
				const Vector<uint8_t> col_bytes = RD::get_singleton()->buffer_get_data(c.part_range_buffer);
				const uint32_t *pre = reinterpret_cast<const uint32_t *>(pre_bytes.ptr());
				const uint32_t *col = reinterpret_cast<const uint32_t *>(col_bytes.ptr());
				uint64_t whole = 0, part = 0, whole_colour = 0, part_colour = 0;
				for (uint32_t i = 0; i < stat_n; i++) {
					const uint32_t counter = c.command_counters[i];
					const MultiMeshCull::Job &job = c.jobs[counter / MM_CULL_MAX_BANDS];
					if (!(job.assembly[3] >> 8) || !(job.flags & 8)) {
						continue;
					}
					const uint32_t band = counter % MM_CULL_MAX_BANDS;
					const uint32_t per = MAX(assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], band), job.assembly[3] & 0xFF), 1u);
					auto drew_parts = [&](const uint32_t *p_ranges, uint32_t p_at, uint32_t p_records) -> uint64_t {
						const uint32_t *r = p_ranges + MultiMeshCull::PART_HEADER_UINTS + p_at * MultiMeshCull::PART_RANGE_UINTS;
						return r[0] == 0xFFFFFFFF ? uint64_t(p_records) * per : r[4];
					};
					const uint64_t each = c.stat_command_tris[i] / per;
					whole += uint64_t(drew[counter]) * c.stat_command_tris[i];
					part += (drew_parts(pre, i, drew[counter]) + (job.reject_offset != 0xFFFFFFFF ? drew_parts(pre, c.command_capacity + i, drew[counter]) : 0)) * each;
					whole_colour += uint64_t(kept[counter]) * c.stat_command_tris[i];
					part_colour += drew_parts(col, i, kept[counter]) * each;
				}
				tris -= whole - MIN(part, whole);
				shown -= whole_colour - MIN(part_colour, whole_colour);
				print_line(vformat("MM_CULL_PARTS jobs=%d tested=%d drawn=%d uncut=%d groups=%d of %d ktris=%d whole_ktris=%d colour tested=%d drawn=%d uncut=%d", c.part_jobs_uploaded, pre[9], pre[10], pre[11], pre[3], c.part_group_capacity, part / 1000, whole / 1000, col[9], col[10], col[11]));
			}
			print_line(vformat("MM_CULL_PREPASS camera instances=%d ktris=%d colour_ktris=%d", instances, tris / 1000, shown / 1000));
			most.sort_custom<PairSort<uint64_t, uint32_t>>();
			for (uint32_t h = 0; h < MIN(most.size(), 12u); h++) {
				const uint32_t i = most[most.size() - 1 - h].second;
				const uint32_t counter = c.command_counters[i];
				const MultiMeshCull::Job &job = c.jobs[counter / MM_CULL_MAX_BANDS];
				print_line(vformat("MM_CULL_PREPASS_HEAVY ktris=%d tris_per=%d drawn=%d colour=%d of %d band=%d lod_first=%d margin=%.2f", most[most.size() - 1 - h].first / 1000, c.stat_command_tris[i], drew[counter], kept[counter], job.count, counter % MM_CULL_MAX_BANDS, job.lod_first, job.aabb_position[3]));
			}
		}
		if (c.part_jobs_uploaded > 0) {
			// The shadow views' parts: their ranges stand as they were drawn (MODE_PART_SETUP leaves them after the prepass).
			const Vector<uint8_t> bytes = RD::get_singleton()->buffer_get_data(c.part_range_buffer);
			const uint32_t *ranges = reinterpret_cast<const uint32_t *>(bytes.ptr());
			uint64_t whole = 0, part = 0, uncut = 0;
			for (uint32_t i = 0; i < stat_n; i++) {
				const uint32_t counter = c.command_counters[i];
				const MultiMeshCull::Job &job = c.jobs[counter / MM_CULL_MAX_BANDS];
				if (!(job.assembly[3] >> 8) || !(job.flags & 32)) {
					continue;
				}
				const uint32_t per = MAX(assembly_thin_parts(job.assembly[0], _mm_band_lod(job.assembly[1], job.assembly[2], counter % MM_CULL_MAX_BANDS), job.assembly[3] & 0xFF), 1u);
				const uint32_t *r = ranges + MultiMeshCull::PART_HEADER_UINTS + i * MultiMeshCull::PART_RANGE_UINTS;
				const uint64_t all = uint64_t(kept[counter]) * c.stat_command_tris[i];
				const uint64_t shown = r[0] == 0xFFFFFFFF ? all : uint64_t(r[4]) * (c.stat_command_tris[i] / per);
				uncut += r[0] == 0xFFFFFFFF ? all : 0;
				whole += all;
				part += shown;
				per_view[c.stat_command_view[i]].tris -= all - MIN(shown, all);
			}
			print_line(vformat("MM_CULL_PARTS_SHADOW ktris=%d whole_ktris=%d uncut_ktris=%d", part / 1000, whole / 1000, uncut / 1000));
		}
		c.stat_prepass_jobs = 0;
		// The heaviest draws: triangles per instance, kept instances, band, the job's first LOD and instance count.
		LocalVector<Pair<uint64_t, uint32_t>> heavy;
		for (uint32_t i = 0; i < stat_n; i++) {
			if (c.stat_clustered_jobs.has(c.command_counters[i] / MM_CULL_MAX_BANDS)) {
				continue;
			}
			heavy.push_back(Pair<uint64_t, uint32_t>(uint64_t(kept[c.command_counters[i]]) * c.stat_command_tris[i], i));
		}
		heavy.sort_custom<PairSort<uint64_t, uint32_t>>();
		for (uint32_t h = 0; h < MIN(heavy.size(), 12u); h++) {
			const uint32_t i = heavy[heavy.size() - 1 - h].second;
			const uint32_t counter = c.command_counters[i];
			const MultiMeshCull::Job &job = c.jobs[counter / MM_CULL_MAX_BANDS];
			const uint32_t v = c.stat_command_view[i];
			print_line(vformat("MM_CULL_HEAVY %s ktris=%d tris_per=%d kept=%d of %d band=%d lod_first=%d", (v / 2 < c.stat_views.size() ? c.stat_views[v / 2] : String("?")) + ((v & 1) ? "/motion" : ""), heavy[heavy.size() - 1 - h].first / 1000, c.stat_command_tris[i], kept[counter], job.count, counter % MM_CULL_MAX_BANDS, job.lod_first));
		}
		for (uint32_t v : order) {
			const ViewStat &acc = per_view[v];
			const String name = (v / 2 < c.stat_views.size() ? c.stat_views[v / 2] : String("?")) + ((v & 1) ? "/motion" : "");
			print_line(vformat("MM_CULL_VIEW %s instances=%d ktris=%d alpha_ktris=%d heavy_ktris=%d", name, acc.instances, acc.tris / 1000, acc.alpha_tris / 1000, acc.heavy_tris / 1000));
		}
		// What the view's MultiMesh draws without a job hold (too light for one, _mm_cull_worth_job()): every record,
		// each at the level of detail of the MultiMesh's nearest point.
		for (const KeyValue<uint32_t, Pair<uint64_t, uint64_t>> &kv : c.stat_uncut) {
			print_line(vformat("MM_UNCUT_VIEW %s draws=%d ktris=%d", kv.key < c.stat_views.size() ? c.stat_views[kv.key] : String("?"), kv.value.first, kv.value.second / 1000));
		}
	}
	if (stats && c.cluster_jobs_dispatched > 0) {
		const Vector<uint8_t> data = RD::get_singleton()->buffer_get_data(c.cluster_count_buffer, 0, (c.cluster_job_capacity + c.cluster_counts_used) * sizeof(uint32_t));
		const uint32_t *u = reinterpret_cast<const uint32_t *>(data.ptr());
		const Vector<uint8_t> command_data = c.cluster_commands_used ? RD::get_singleton()->buffer_get_data(c.cluster_command_buffer, 0, c.cluster_commands_used * sizeof(uint32_t)) : Vector<uint8_t>();
		const uint32_t *cmd = reinterpret_cast<const uint32_t *>(command_data.ptr());
		uint64_t possible = 0;
		uint64_t kept = 0;
		uint64_t draws = 0;
		for (uint32_t i = 0; i < c.cluster_jobs_dispatched; i++) {
			const MultiMeshCull::ClusterJob &cj = c.cluster_jobs[i];
			possible += uint64_t(cj.record_count) * cj.cluster_count;
			draws += c.cluster_job_group[i] != 0 ? u[cj.count_slot] : 0;
			for (uint32_t k = 0; k < cj.cluster_count; k++) {
				kept += u[cj.counters + k];
			}
		}
		print_line(vformat("MM_CLUSTERS jobs=%d clusters=%d kept=%d (%.1f%%) draws=%d", c.cluster_jobs_dispatched, possible, kept, possible ? 100.0 * double(kept) / double(possible) : 0.0, draws));
		// Per view: the triangles the cluster draws hold (each command: index count x surviving records).
		HashMap<uint32_t, uint64_t> view_tris;
		LocalVector<uint32_t> order;
		LocalVector<Pair<uint64_t, uint32_t>> heavy;
		for (uint32_t i = 0; i < c.cluster_jobs_dispatched && i < c.stat_cluster_view.size(); i++) {
			const MultiMeshCull::ClusterJob &cj = c.cluster_jobs[i];
			uint64_t tris = 0;
			for (uint32_t d = 0; d < u[cj.count_slot] && d < cj.cluster_count * c.cluster_job_group[i]; d++) { // A joined draw's at its first job's view.
				const uint32_t at = cj.command_offset + d * 5;
				tris += uint64_t(cmd[at] / 3) * cmd[at + 1];
			}
			const uint32_t v = c.stat_cluster_view[i];
			if (!view_tris.has(v)) {
				view_tris[v] = 0;
				order.push_back(v);
			}
			view_tris[v] += tris;
			heavy.push_back(Pair<uint64_t, uint32_t>(tris, i));
		}
		heavy.sort_custom<PairSort<uint64_t, uint32_t>>();
		for (uint32_t h = 0; h < MIN(heavy.size(), 12u); h++) {
			const Pair<uint64_t, uint32_t> &most = heavy[heavy.size() - 1 - h];
			const MultiMeshCull::ClusterJob &cj = c.cluster_jobs[most.second];
			const uint32_t v = c.stat_cluster_view[most.second];
			print_line(vformat("MM_CLUSTERS_HEAVY %s ktris=%d mesh_clusters=%d records=%d band=%d", (v / 2 < c.stat_views.size() ? c.stat_views[v / 2] : String("?")) + ((v & 1) ? "/motion" : ""), most.first / 1000, cj.cluster_count, cj.record_count, cj.band));
		}
		for (uint32_t v : order) {
			print_line(vformat("MM_CLUSTERS_VIEW %s ktris=%d", (v / 2 < c.stat_views.size() ? c.stat_views[v / 2] : String("?")) + ((v & 1) ? "/motion" : ""), view_tris[v] / 1000));
		}
	}
	if (_mm_cull_stats_enabled() && c.stat_cull_jobs > 0) {
		print_line(vformat("MM_CULL_DISPATCH jobs=%d dispatches=%d batch_entries=%d cluster_dispatches=%d", c.stat_cull_jobs, c.stat_cull_dispatches, c.batch_used, c.stat_cluster_dispatches));
	}
	c.stat_cull_jobs = 0;
	c.stat_cull_dispatches = 0;
	c.batch_used = 0;
	c.cluster_batch_used = 0;
	c.stat_cluster_dispatches = 0;
	c.cluster_jobs_tested = 0;
	c.cluster_jobs_batched = 0;
	c.cluster_pairs = 0;
	c.jobs.clear();
	c.job_views.clear();
	c.job_views_uploaded = 0;
	c.job_multimesh.clear();
	c.job_of.clear();
	c.job_resolved.clear();
	c.job_visible_ok.clear();
	c.job_visible_source.clear();
	c.prepass_job_of_surface.clear();
	c.visible_filter_view = false;
	c.visible_filter_jobs = false;
	c.marks_written = false;
	c.normals_reculled = false;
	c.perf_tally = false;
	c.cluster_jobs.clear();
	c.cluster_job_multimesh.clear();
	c.cluster_job_table.clear();
	c.cluster_job_index_array.clear();
	c.cluster_job_group.clear();
	c.cluster_commands_used = 0;
	c.cluster_counts_used = 0;
	c.cluster_jobs_dispatched = 0;
	c.recull_job_begin = c.recull_job_end = 0;
	c.recull_cluster_begin = c.recull_cluster_end = 0;
	c.commands.clear();
	c.command_counters.clear();
	c.stat_command_view.clear();
	c.stat_command_tris.clear();
	c.stat_uncut.clear();
	c.uncut_draws = 0;
	c.empty_draws = 0;
	c.stat_command_alpha.clear();
	c.stat_views.clear();
	c.stat_shadow_views = 0;
	c.stat_cluster_view.clear();
	c.stat_clustered_jobs.clear();
	c.list_used = 0;
	c.list_zeroed_used = 0;
	c.list_zeroed_cleared = 0;
	c.job_spill = c.list_spill = c.command_spill = c.job_view_spill = c.cluster_job_spill = c.cluster_command_spill = c.cluster_count_spill = 0;
	c.jobs_dispatched = 0;
	c.commands_dispatched = 0;
	c.view_occlusion = false;
	c.occlusion_pending = false;
	c.two_phase = false;
	c.two_phase_ran = false;
	c.prepass_phase = 0;
	c.part_jobs.clear();
	c.part_buffers.clear();
	c.part_jobs_uploaded = 0;
	if (!GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling")) {
		return;
	}
	// Grow to what the last frame wanted (and a first size): a job that does not fit is drawn uncut this frame.
	RD *rd = RD::get_singleton();
	bool remade = false;
	// Every buffer stays under MM_CULL_MAX_BUFFER_BYTES: RD sizes buffers in 32 bits (a larger size wrapped, and the
	// cull wrote past the smaller buffer it got: device lost on 1,500 trees of 5 M triangles kept instanced), and
	// Vulkan only promises maxStorageBufferRange for a binding (2^27 by the spec; 2^30 on Intel Arc, 2^32 - 1 on NVIDIA
	// and AMD). What does not fit is drawn uncut, as a job past the capacity always was (_mm_cull_element()).
	// BERLENGA_MM_CULL_MAX_BUFFER_MB=N: a lower cap, to test the overflow on a small scene.
	static const uint64_t max_bytes = OS::get_singleton()->has_environment("BERLENGA_MM_CULL_MAX_BUFFER_MB") ? MIN(uint64_t(MAX(OS::get_singleton()->get_environment("BERLENGA_MM_CULL_MAX_BUFFER_MB").to_float(), 0.001) * 1048576.0), MM_CULL_MAX_BUFFER_BYTES) : MM_CULL_MAX_BUFFER_BYTES;
	auto grow = [&](uint32_t p_needed, uint32_t p_min, uint32_t &r_capacity, uint64_t p_element_bytes, const char *p_what) -> bool {
		const uint64_t max_elements = MAX(max_bytes / p_element_bytes, uint64_t(p_min));
		const uint64_t want = MIN(MAX(uint64_t(p_needed) + p_needed / 4, uint64_t(p_min)), max_elements);
		if (uint64_t(p_needed) > max_elements) {
			WARN_PRINT_ONCE(vformat("MultiMesh cull: the %s want %d KB, capped at %d KB; what does not fit is drawn uncut.", p_what, int64_t(uint64_t(p_needed) * p_element_bytes >> 10), int64_t(max_elements * p_element_bytes >> 10)));
		}
		if (r_capacity >= want && r_capacity >= p_min) {
			return false;
		}
		r_capacity = uint32_t(want); // What a full buffer refused is in the need, so one step is enough: no doubling.
		return true;
	};
	if (grow(c.job_needed, 256, c.job_capacity, MAX(sizeof(MultiMeshCull::Job), MM_CULL_MAX_BANDS * sizeof(uint32_t)), "jobs")) {
		if (c.job_buffer.is_valid()) {
			rd->free_rid(c.job_buffer);
			rd->free_rid(c.counter_buffer);
		}
		c.job_buffer = rd->storage_buffer_create(c.job_capacity * sizeof(MultiMeshCull::Job));
		rd->set_resource_name(c.job_buffer, "MM cull jobs");
		// Then the two tallies of the colour pass's re-cull (multimesh_cull.glsl, phase_two_commands).
		c.counter_buffer = rd->storage_buffer_create((c.job_capacity * MM_CULL_MAX_BANDS + 2) * sizeof(uint32_t));
		rd->set_resource_name(c.counter_buffer, "MM cull counters");
		if (c.counter_snapshot_buffer.is_valid()) {
			rd->free_rid(c.counter_snapshot_buffer);
		}
		c.counter_snapshot_buffer = rd->storage_buffer_create(c.job_capacity * MM_CULL_MAX_BANDS * sizeof(uint32_t));
		rd->set_resource_name(c.counter_snapshot_buffer, "MM cull counter snapshot");
		remade = true;
	}
	// The lists are the largest of these buffers, and a scene's first frames or another view may need several times what
	// follows: given back when the most needed over LIST_PEAK_RENDERS stays under half.
	constexpr uint32_t LIST_PEAK_RENDERS = 600;
	c.list_peak = MAX(c.list_peak, c.list_needed);
	if (++c.list_peak_renders >= LIST_PEAK_RENDERS) {
		if (uint64_t(c.list_peak) * 5 / 4 < c.list_capacity / 2 && c.list_capacity > (1 << 18)) {
			c.list_needed = MAX(c.list_needed, c.list_peak);
			c.list_capacity = 0;
		}
		c.list_peak = 0;
		c.list_peak_renders = 0;
	}
	const bool lists_grew = grow(c.list_needed, 1 << 18, c.list_capacity, sizeof(uint32_t), "record lists");
	// The parts' lists sit after the records', so the vertex stage reads both from one binding. A range that does not fit
	// draws all its parts, so what a view keeps has to fit: a meadow's sun shadow maps
	// keep 2.4 M parts a frame (PERF_PARTS_UNCUT counts those that found no room).
	const uint32_t max_part_groups = MIN(max_bytes / (MultiMeshCull::PART_GROUP_UINTS * sizeof(uint32_t)), uint64_t(MultiMeshCull::PART_GROUPS_MAX));
	const uint32_t part_groups = MIN(c.part_groups_needed, uint64_t(max_part_groups));
	const bool parts_grew = part_groups > c.part_group_capacity;
	if (parts_grew) {
		c.part_group_capacity = MIN(MAX(part_groups + part_groups / 4, c.part_group_capacity * 2), max_part_groups);
	}
	if (lists_grew || parts_grew) {
		if (c.list_buffer.is_valid()) {
			rd->free_rid(c.list_buffer);
		}
		c.list_buffer = rd->storage_buffer_create((c.list_capacity + c.part_group_capacity * MultiMeshCull::PART_GROUP_UINTS) * sizeof(uint32_t));
		rd->set_resource_name(c.list_buffer, "MM cull record lists");
		remade = true;
	}
	if (lists_grew) {
		if (c.mark_buffer.is_valid()) {
			rd->free_rid(c.mark_buffer);
		}
		// Step 5j: a bit per list entry (a prepass job's list offset + record).
		c.mark_capacity = c.list_capacity / 32 + 1;
		c.mark_buffer = rd->storage_buffer_create(c.mark_capacity * sizeof(uint32_t));
		rd->set_resource_name(c.mark_buffer, "MM cull visible marks");
		remade = true;
	}
	if (grow(c.job_view_needed, 64, c.job_view_capacity, sizeof(MultiMeshCull::JobView), "job views")) {
		if (c.job_view_buffer.is_valid()) {
			rd->free_rid(c.job_view_buffer);
		}
		c.job_view_buffer = rd->storage_buffer_create(c.job_view_capacity * sizeof(MultiMeshCull::JobView));
		rd->set_resource_name(c.job_view_buffer, "MM cull job views");
		remade = true;
	}
	if (grow(c.command_needed, 1024, c.command_capacity, 2 * 5 * sizeof(uint32_t), "draw commands")) {
		if (c.command_buffer.is_valid()) {
			rd->free_rid(c.command_buffer);
			rd->free_rid(c.command_counter_buffer);
		}
		// Twice: the second half holds phase 2's copies of the commands (two-phase prepass, step 5e).
		c.command_buffer = rd->storage_buffer_create(c.command_capacity * 2 * 5 * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(c.command_buffer, "MM cull commands");
		c.command_counter_buffer = rd->storage_buffer_create(c.command_capacity * sizeof(uint32_t));
		rd->set_resource_name(c.command_counter_buffer, "MM cull command counters");
		remade = true;
	}
	const bool cluster_jobs_grew = grow(c.cluster_job_needed, 64, c.cluster_job_capacity, sizeof(MultiMeshCull::ClusterJob), "cluster jobs");
	const bool cluster_commands_grew = grow(c.cluster_command_needed, 5 << 16, c.cluster_command_capacity, sizeof(uint32_t), "cluster commands");
	// The counts buffer adds the count slots (a uint per cluster job) to this: small next to it.
	const bool cluster_counts_grew = grow(c.cluster_count_needed, 1 << 16, c.cluster_count_capacity, sizeof(uint32_t), "cluster counts");
	if (cluster_jobs_grew || cluster_commands_grew || cluster_counts_grew) {
		if (c.cluster_job_buffer.is_valid()) {
			rd->free_rid(c.cluster_job_buffer);
			rd->free_rid(c.cluster_command_buffer);
			rd->free_rid(c.cluster_count_buffer);
		}
		c.cluster_job_buffer = rd->storage_buffer_create(c.cluster_job_capacity * sizeof(MultiMeshCull::ClusterJob));
		BitField<RD::BufferCreationBits> addressed = 0; // The compute rasterizer reaches the commands by their address.
		if (RendererRD::MeshStorage::get_singleton()->compute_raster_is_enabled()) {
			addressed.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
		}
		rd->set_resource_name(c.cluster_job_buffer, "MM cull cluster jobs");
		c.cluster_command_buffer = rd->storage_buffer_create(c.cluster_command_capacity * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT, addressed);
		rd->set_resource_name(c.cluster_command_buffer, "MM cull cluster commands");
		c.cluster_count_buffer = rd->storage_buffer_create((c.cluster_job_capacity + c.cluster_count_capacity) * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(c.cluster_count_buffer, "MM cull cluster counts");
		if (c.sw_job_buffer.is_valid()) {
			rd->free_rid(c.sw_job_buffer);
		}
		c.sw_job_buffer = rd->storage_buffer_create(c.cluster_job_capacity * SOFTWARE_RASTER_JOB_UINTS * sizeof(uint32_t));
		rd->set_resource_name(c.sw_job_buffer, "Software raster jobs");
		remade = true;
	}
	// The software rasterizer's cluster list (docs/ideas/software-raster.md): 16 bytes of header, 16 per cluster.
	if (grow(MIN(c.sw_list_needed, SOFTWARE_RASTER_MAX_CLUSTERS), 4096, c.sw_list_capacity, 4 * sizeof(uint32_t), "software raster clusters")) {
		if (c.sw_list_buffer.is_valid()) {
			rd->free_rid(c.sw_list_buffer);
		}
		c.sw_list_buffer = rd->storage_buffer_create((c.sw_list_capacity + 1) * 4 * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(c.sw_list_buffer, "Software raster clusters");
		remade = true;
	}
	if (grow(c.batch_needed, 256, c.batch_capacity, sizeof(MultiMeshCull::BatchEntry), "batch entries")) {
		if (c.batch_buffer.is_valid()) {
			rd->free_rid(c.batch_buffer);
		}
		c.batch_buffer = rd->storage_buffer_create(c.batch_capacity * sizeof(MultiMeshCull::BatchEntry));
		rd->set_resource_name(c.batch_buffer, "MM cull batches");
		remade = true;
	}
	if (grow(c.cluster_batch_needed, 256, c.cluster_batch_capacity, sizeof(MultiMeshCull::ClusterBatchEntry), "cluster batch entries")) {
		if (c.cluster_batch_buffer.is_valid()) {
			rd->free_rid(c.cluster_batch_buffer);
		}
		c.cluster_batch_buffer = rd->storage_buffer_create(MultiMeshCull::CLUSTER_BATCH_HEADER_BYTES + c.cluster_batch_capacity * sizeof(MultiMeshCull::ClusterBatchEntry), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(c.cluster_batch_buffer, "MM cull cluster batches");
		remade = true;
	}
	if (grow(c.part_job_needed, 64, c.part_job_capacity, sizeof(MultiMeshCull::PartJob), "part jobs")) {
		if (c.part_job_buffer.is_valid()) {
			rd->free_rid(c.part_job_buffer);
		}
		c.part_job_buffer = rd->storage_buffer_create(c.part_job_capacity * sizeof(MultiMeshCull::PartJob));
		rd->set_resource_name(c.part_job_buffer, "MM cull part jobs");
		remade = true;
	}
	// A range per command only once a part job was wanted; its header alone before.
	const uint32_t part_range_commands = c.part_group_capacity > 0 ? c.command_capacity : 1;
	if (c.part_range_buffer.is_null() || c.part_range_commands < part_range_commands) {
		if (c.part_range_buffer.is_valid()) {
			rd->free_rid(c.part_range_buffer);
		}
		c.part_range_commands = part_range_commands;
		c.part_range_buffer = rd->storage_buffer_create((MultiMeshCull::PART_HEADER_UINTS + 2 * part_range_commands * MultiMeshCull::PART_RANGE_UINTS) * sizeof(uint32_t), Vector<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
		rd->set_resource_name(c.part_range_buffer, "MM cull part ranges");
		remade = true;
	}
	if (remade || c.frame_set.is_null() || !rd->uniform_set_is_valid(c.frame_set)) {
		Vector<RD::Uniform> uniforms;
		const RID buffers[18] = { c.job_buffer, c.list_buffer, c.counter_buffer, c.command_buffer, c.command_counter_buffer, c.cluster_job_buffer, c.cluster_command_buffer, c.counter_snapshot_buffer, c.receiver_mask_buffer, c.receiver_grid_buffer, c.mark_buffer, c.cluster_batch_buffer, c.job_view_buffer, c.batch_buffer, c.cluster_count_buffer, c.sw_list_buffer, c.part_job_buffer, c.part_range_buffer };
		for (int i = 0; i < 18; i++) {
			RD::Uniform u;
			u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
			u.binding = i;
			u.append_id(buffers[i]);
			uniforms.push_back(u);
		}
		c.frame_set = rd->uniform_set_create(uniforms, c.shader.version_get_shader(c.shader_version, 0), 0);
	}
	c.job_needed = 0;
	c.job_view_needed = 0;
	c.batch_needed = 0;
	c.cluster_batch_needed = 0;
	c.list_needed = 0;
	c.command_needed = 0;
	c.cluster_job_needed = 0;
	c.cluster_command_needed = 0;
	c.cluster_count_needed = 0;
	c.sw_list_needed = 0;
	c.part_job_needed = 0;
	c.part_groups_needed = 0;
	// An empty list: the indirect dispatch (0, 1, 1) and the capacity.
	const uint32_t sw_header[4] = { 0, 1, 1, MIN(c.sw_list_capacity, SOFTWARE_RASTER_MAX_CLUSTERS) };
	rd->buffer_update(c.sw_list_buffer, 0, sizeof(sw_header), sw_header);
}

void RenderForwardClustered::_pages_set_view(const Projection &p_projection, const Transform3D &p_transform, float p_view_height, float p_z_near, const Vector3 &p_main_eye) {
	// RTClusterLodView's measure: a group's error may span raster_pixel_error pixels of the view's height (0: full
	// detail wherever resident). Orthogonal views (directional shadows) compare world-space errors to a texel's size.
	const float pixel_error = GLOBAL_GET_CACHED(float, "rendering/streaming/raster_pixel_error");
	const float y_scale = Math::abs(p_projection.columns[1][1]);
	const float per_pixel = (pixel_error > 0.0f && p_view_height > 0.0f && y_scale > 0.0f) ? 2.0f / (p_view_height * y_scale) : 0.0f;
	page_raster->set_view(p_transform.origin, p_projection.is_orthogonal(), pixel_error, per_pixel, p_z_near, p_main_eye);
}

bool RenderForwardClustered::_pages_wanted(GeometryInstanceSurfaceDataCache *p_surface) {
	if (!page_raster || !page_raster->has_view()) {
		return false;
	}
	// BERLENGA_MESH_BUFFER_FLIP=A,B: frames [A, B) draw off the page path, so released mesh buffers come back (step 5c
	// restore check: the still after them must match one that never released).
	static const Vector<String> flip = OS::get_singleton()->get_environment("BERLENGA_MESH_BUFFER_FLIP").split(",", false);
	if (flip.size() == 2) {
		const uint64_t frame = RSG::rasterizer->get_frame_number();
		if (frame >= uint64_t(flip[0].to_int()) && frame < uint64_t(flip[1].to_int())) {
			return false;
		}
	}
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	// Static triangle surfaces, of one instance or of a MultiMesh's copies (skinned and particle surfaces, indirect
	// MultiMeshes and point sizes keep the vertex path).
	if (p_surface->primitive != RSE::PRIMITIVE_TRIANGLES || inst->mesh_instance.is_valid() || inst->is_mesh_part() || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) ||
			(p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) || (p_surface->shader && p_surface->shader->uses_point_size)) {
		return false;
	}
	if (p_surface->shader && p_surface->shader->uses_vertex && !RendererRD::MeshStorage::get_singleton()->mesh_surface_cluster_lod_holds(p_surface->surface)) {
		// Its shape is the shader's: no coarser group can stand in for it, even while its pages load, so it draws from its
		// buffers.
		return false;
	}
	return page_raster->prepare_table(p_surface->surface);
}

float RenderForwardClustered::_mesh_declared_reach(RID p_mesh) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (p_mesh.is_null() || mesh_storage->mesh_get_custom_aabb(p_mesh) == AABB()) {
		return -1.0f;
	}
	if (const RendererRD::MeshStorage::MotionBounds *declared = mesh_storage->mesh_get_motion_bounds(p_mesh)) {
		return declared->displacement; // Its box holds the poses, not the way a vertex goes: a stem laid down stays near its foot.
	}
	const AABB rest = mesh_storage->mesh_get_rest_aabb(p_mesh);
	const AABB bound = mesh_storage->mesh_get_custom_aabb(p_mesh);
	const Vector3 below = rest.position - bound.position;
	const Vector3 above = bound.get_end() - rest.get_end();
	return MAX(0.0f, float(MAX(MAX(MAX(below.x, below.y), below.z), MAX(MAX(above.x, above.y), above.z))));
}

// How far (metres) the instance declares that its materials move vertices: its vertex_motion_bound, or the room its node
// leaves past its base's box where a material moves any. The GPU culls grow their boxes and clusters by it.
float RenderForwardClustered::_instance_motion_margin(const GeometryInstanceForwardClustered *p_instance) {
	float margin = MAX(0.0f, p_instance->motion_bound);
	for (const GeometryInstanceSurfaceDataCache *s = p_instance->surface_caches; s; s = s->next) {
		if (s->shader && !s->shader->mesh_cull_safe) {
			return MAX(margin, RendererRD::MeshStorage::get_singleton()->instance_get_declared_reach(p_instance->data->base, p_instance->base_flags & INSTANCE_DATA_FLAG_MULTIMESH, p_instance->data->aabb, p_instance->transform));
		}
	}
	return margin;
}

// The prepass and the colour pass, which tests its depth EQUAL, draw a paged surface from the same geometry, also while
// one of their page pipelines still compiles: the prepass takes the pages once its own is ready and every colour draw had
// its own the last time, and the colour pass follows what the prepass drew. A colour draw that needs another pipeline from
// one frame to the next (a light with soft shadows comes near) keeps the last one until it is compiled, and waits for it
// only where that one does not fit. Clears r_pipeline where the vertex path draws.
void RenderForwardClustered::_pages_pass_agrees(const GeometryInstanceSurfaceDataCache *p_surface, SceneShaderForwardClustered::ShaderData *p_shader, const SceneShaderForwardClustered::ShaderData::PipelineKey &p_key, uint32_t p_hash, bool p_color, RID &r_pipeline) {
	if (!p_color) {
		if (mesh_hiz.phase != 2 && mm_cull.prepass_phase != 2) { // Phase 2 draws the rest of what phase 1 began.
			// A copy with no colour draw on record waits for one, unless its mesh's buffers were released: the vertex path has
			// nothing to draw it from, so it takes the pages at once and its colour draw waits for the pipeline.
			const bool agrees = p_surface->page_color_asked != 0 ? p_surface->page_color_ready == p_surface->page_color_asked : !RendererRD::MeshStorage::get_singleton()->mesh_surface_buffers_resident(p_surface->surface);
			p_surface->page_prepass = r_pipeline.is_valid() && agrees;
			p_surface->page_color_asked = 0; // The colour draws of this frame ask anew: a surface's splits come and go.
			p_surface->page_color_ready = 0;
		}
		if (!p_surface->page_prepass) {
			r_pipeline = RID();
		}
		return;
	}
	const uint8_t split = uint8_t(1u << p_key.color_split);
	uint32_t target = hash_murmur3_one_64(uint64_t(p_key.framebuffer_format_id));
	target = hash_murmur3_one_32(p_key.color_pass_flags, target);
	target = hash_murmur3_one_32(uint32_t(p_key.color_split) | (uint32_t(p_key.cull_mode) << 8) | (uint32_t(p_key.front_face) << 16), target);
	p_surface->page_color_asked |= split;
	if (r_pipeline.is_valid()) {
		p_surface->page_color_ready |= split;
		p_surface->page_color_pipeline = r_pipeline;
		p_surface->page_color_target = target;
	} else {
		p_surface->page_color_ready &= uint8_t(~split);
	}
	if (!p_surface->page_prepass) {
		r_pipeline = RID();
	} else if (r_pipeline.is_null()) {
		if (p_surface->page_color_target == target && RD::get_singleton()->render_pipeline_is_valid(p_surface->page_color_pipeline)) {
			r_pipeline = p_surface->page_color_pipeline;
		} else {
			r_pipeline = p_shader->pipeline_hash_map.get_pipeline(p_key, p_hash, true, RSE::PIPELINE_SOURCE_SPECIALIZATION);
		}
	}
}

uint32_t RenderForwardClustered::_pages_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_cull_command, uint32_t p_cull_bands) {
	const GeometryInstanceForwardClustered *inst = p_surface->owner;
	if (!(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH)) {
		return page_raster->add_job(p_surface->surface, inst->transform, inst->lod_bias);
	}
	// A MultiMesh's copies: the records its cull job keeps in this view (docs/ideas/cluster-blas-main.md, "Paged
	// MultiMesh copies"), as _mm_cull_visible_list() gives them; 3D records of one view only.
	RenderElementInfo info = {};
	info.cull_command = p_cull_command;
	info.cull_bands = p_cull_bands;
	MultiMeshVisibleList list;
	if (!_mm_cull_visible_list(info, list) || mm_cull.jobs[list.job].format_2d) {
		return 0;
	}
	const MultiMeshCull::Job &cj = mm_cull.jobs[list.job];
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::GeometryPageRaster::MultiMeshSource source;
	RID states;
	uint32_t states_vec4s = 0;
	if (!mesh_storage->multimesh_get_cull_buffers(inst->data->base, source.records, states, source.records_vec4s, states_vec4s)) {
		return 0;
	}
	source.list_offset = list.list_offset;
	source.counter = list.counter_index;
	source.count = list.count;
	source.bands = list.bands;
	source.base = cj.base;
	source.stride = cj.stride;
	page_raster->set_multimesh_buffers(list.list_buffer, list.counter_buffer);
	return page_raster->add_job(p_surface->surface, inst->transform, inst->lod_bias, &source);
}

void RenderForwardClustered::_pages_dispatch() {
	if (page_raster) {
		page_raster->clear_view();
		page_raster->dispatch(RendererRD::MeshStorage::get_singleton()->get_geometry_streaming());
	}
}

void RenderForwardClustered::_mm_cull_set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, const RenderSceneDataRD *p_scene_data) {
	MultiMeshCull &c = mm_cull;
	c.view_valid = false;
	if (c.job_buffer.is_null() || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling")) {
		return;
	}
	const Vector<Plane> planes = p_projection.get_projection_planes(p_transform);
	ERR_FAIL_COND(planes.size() != 6);
	c.view_plane_count = 0;
	for (int i = 0; i < 6; i++) {
		// A shadow keeps what lies between the light and its near plane: those casters still shade the view.
		if (p_shadow && i == Projection::PLANE_NEAR) {
			continue;
		}
		c.view_planes[c.view_plane_count++] = planes[i];
	}
	// The LOD test _fill_render_list() runs per instance (distance from the main camera to the box, times the
	// multiplier, at least the shadow floor), run per record. Off when LODs are off or the view is orthographic, where
	// every record takes the instance's LOD.
	c.view_eye = p_scene_data ? p_scene_data->main_cam_transform.origin : p_transform.origin;
	c.view_lod = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_lod") && p_scene_data && !p_scene_data->cam_orthogonal && p_scene_data->screen_mesh_lod_threshold > 0.0f;
	if (c.view_lod) {
		c.view_lod_multiplier = p_scene_data->lod_distance_multiplier;
		c.view_lod_threshold = p_scene_data->screen_mesh_lod_threshold;
		c.view_lod_floor = p_scene_data->shadow_lod_floor;
	}
	const bool dag_lod = p_scene_data && !p_scene_data->cam_orthogonal && p_scene_data->screen_mesh_lod_threshold > 0.0f;
	// Scaled from the viewport's mesh LOD threshold: at 0.25 the hierarchy beat the discrete LODs at the full
	// threshold on every crop measured (docs/ideas/gpu-driven-plants.md, step 5c) for a fraction of their triangles.
	c.view_dag_threshold = dag_lod ? p_scene_data->screen_mesh_lod_threshold * float(GLOBAL_GET_CACHED(float, "rendering/gpu_driven/cluster_lod_threshold_scale")) : 0.0f;
	c.view_dag_multiplier = dag_lod ? p_scene_data->lod_distance_multiplier : 1.0f;
	c.view_dag_floor = dag_lod ? p_scene_data->shadow_lod_floor * p_scene_data->shadow_cluster_lod_scale : 0.0f;
	c.view_lod_light = p_scene_data ? p_scene_data->shadow_lod_eye : Vector3();
	c.view_lod_light_multiplier = p_scene_data ? p_scene_data->shadow_lod_multiplier : 0.0f;
	c.view_dag_light_multiplier = p_scene_data ? p_scene_data->shadow_lod_multiplier * p_scene_data->shadow_cluster_lod_scale : 0.0f;
	c.view_shadow = p_shadow;
	// Shadow thinning (Job.shadow_thin.z): the cascade's texel, as SHADOW_TEXEL gives the blade material.
	c.view_shadow_texel = (p_shadow && p_scene_data) ? p_scene_data->shadow_texel : 0.0f;
	// A cached shadow layer (multiplier 0): the LOD bands and the cluster LOD above already fall to the cascade's
	// texel floor alone (distance x 0), as the CPU's shadow_texel_lod. The visibility ranges, which have no such
	// floor, go by a held eye the casters' page signatures count (RendererSceneCull::_shadow_record_signature()), so
	// of a plant's near, far and hull forms the layer draws the one in range. A lamp's kept layer does the same
	// (_lamp_record_signature()); its moving casters, drawn again each frame, go by the camera.
	const bool orthogonal = p_projection.is_orthogonal();
	c.view_camera_free = p_shadow && p_scene_data && (orthogonal ? p_scene_data->shadow_layer_kept : !c.lamp_moving_casters);
	if (c.view_camera_free) {
		c.view_eye = c.shadow_record_eye; // A cascade's LODs go by the floor alone, wherever it is.
	}
	c.view_origin = p_transform.origin;
	c.view_id++;
	c.view_valid = true;
	if (_mm_cull_stats_enabled()) {
		c.stat_views.push_back(p_shadow ? vformat("shadow%d", c.stat_shadow_views++) : String("camera"));
	}
}

// The LOD a culled MultiMesh draw's band b draws: band 0 the instance's own, then the levels its job chose
// (_mm_cull_element()).
uint32_t RenderForwardClustered::_mm_band_lod(uint32_t p_lod_index, uint32_t p_levels, uint32_t p_band) {
	return multimesh_band_lod(p_lod_index, p_levels, p_band);
}

bool RenderForwardClustered::_mm_cull_visible_list(const RenderElementInfo &p_info, MultiMeshVisibleList &r_list) const {
	const MultiMeshCull &c = mm_cull;
	if (p_info.cull_command == 0 || p_info.cull_command > c.command_counters.size()) {
		return false;
	}
	const uint32_t job = c.command_counters[p_info.cull_command - 1] / MM_CULL_MAX_BANDS;
	ERR_FAIL_UNSIGNED_INDEX_V(job, c.jobs.size(), false);
	const MultiMeshCull::Job &j = c.jobs[job];
	if (j.views != 0) {
		return false;
	}
	r_list.list_buffer = c.list_buffer;
	r_list.counter_buffer = c.counter_buffer;
	r_list.counter_snapshot_buffer = c.counter_snapshot_buffer;
	r_list.list_offset = j.list_offset;
	r_list.count = j.count;
	r_list.bands = MAX(p_info.cull_bands, 1u);
	r_list.counter_index = j.counter;
	r_list.job = job;
	return true;
}

bool RenderForwardClustered::_mm_cull_record_ranges(const GeometryInstanceForwardClustered *p_instance) const {
	return mm_cull.record_ranges && (p_instance->fade_near || p_instance->fade_far) && (p_instance->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) && !(p_instance->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) && p_instance->mesh_instance.is_null() && p_instance->instance_count >= MM_CULL_MIN_INSTANCES;
}

// The surface whose levels a culled draw's commands count: a shadow view has its own.
void *RenderForwardClustered::_mm_cull_drawn_surface(const GeometryInstanceSurfaceDataCache *p_surface) const {
	if (!mm_cull.view_shadow) {
		return p_surface->surface;
	}
	return p_surface->surface_shadow_only ? p_surface->surface_shadow_only : (p_surface->surface_shadow ? p_surface->surface_shadow : p_surface->surface);
}

// Whether the surface's commands name their levels in its joined index array. The camera's depth pass draws them from
// surface_depth, which has the same levels at the same places.
bool RenderForwardClustered::_mm_cull_joins_levels(const GeometryInstanceSurfaceDataCache *p_surface) const {
	const RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	return mesh_storage->mesh_surface_has_joined_levels(_mm_cull_drawn_surface(p_surface)) && (mm_cull.view_shadow || mesh_storage->mesh_surface_has_joined_levels(p_surface->surface_depth)) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_joined_draws");
}

uint32_t RenderForwardClustered::_mm_cull_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, uint32_t &r_list_offset, uint32_t &r_bands, uint32_t &r_job, uint32_t &r_band_levels, bool &r_joined_levels, bool p_paged) {
	MultiMeshCull &c = mm_cull;
	if (!c.view_valid) {
		return 0;
	}
	GeometryInstanceForwardClustered *inst = p_surface->owner;
	const bool ranges = _mm_cull_record_ranges(inst);
	// A paged MultiMesh needs a job whatever its size: the page traversal walks the job's list.
	if (!(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || inst->mesh_instance.is_valid()) {
		return 0;
	}
	if (p_surface->shader && p_surface->shader->uses_point_size) {
		return 0;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	// Single-pass cascades: the multi-view job made for this surface (_mm_cull_multi_view_job()), from its first LOD.
	const uint32_t *forced = c.forced_job.is_empty() ? nullptr : c.forced_job.getptr(p_surface);
	if (forced) {
		p_lod_index = c.jobs[*forced].lod_first;
	}
	// A shadow view draws the shadow mesh, with its own LODs (_fill_render_list()).
	// A shadow view draws its shadow-only levels (surface_shadow_only) or the shadow mesh, with their own LODs
	// (_fill_render_list(), _render_list_template()).
	void *lod_surface = _mm_cull_drawn_surface(p_surface);
	const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(lod_surface, p_lod_index);
	if (index_count == 0) {
		return 0; // Not indexed.
	}
	if (!p_paged && !forced && !_mm_cull_worth_job(inst, index_count)) {
		c.uncut_draws++;
		if (_mm_cull_stats_enabled() && !c.stat_views.is_empty()) {
			const uint32_t part_records = (inst->assembly & ASSEMBLY_PART_COUNT_MASK) ? assembly_thin_parts(inst->assembly, p_lod_index, mesh_storage->mesh_surface_get_whole_lod_count(lod_surface)) : 1;
			Pair<uint64_t, uint64_t> &uncut = c.stat_uncut[c.stat_views.size() - 1];
			uncut.first++;
			uncut.second += uint64_t(index_count / 3) * inst->instance_count * part_records;
		}
		return 0;
	}

	// Per-record LOD (step 3b): _fill_render_list() gave the instance the LOD of its box's nearest point; the records
	// span the LODs up to that of its farthest point. Each record goes to the band of its own distance.
	uint32_t bands = 1;
	uint32_t band_levels = 0; // The levels of the bands after the first (MultiMeshBandLevels).
	float band_edge[MM_CULL_MAX_BANDS - 1] = {};
	float light_multiplier = 0.0f; // Job.lod_light.w
	// A mesh with a cluster LOD hierarchy (step 5c) keeps every record in band 0: its cluster job picks the detail.
	const bool dag = c.cluster_supported && _mm_clusters_allowed(p_surface) && !inst->is_mesh_part() && mesh_storage->mesh_surface_has_cluster_dag(p_surface->surface) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_culling") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_lod");
	if (!forced && !p_paged && c.view_lod && !dag && mesh_storage->mesh_surface_has_lod(lod_surface)) {
		const AABB &box = inst->transformed_aabb;
		Vector3 far_point;
		for (int a = 0; a < 3; a++) {
			const real_t lo = box.position[a];
			const real_t hi = box.position[a] + box.size[a];
			far_point[a] = Math::abs(c.view_eye[a] - lo) > Math::abs(c.view_eye[a] - hi) ? lo : hi;
		}
		const float scale = inst->lod_model_scale * inst->lod_bias;
		float drop_scale = _lod_drop_scale(inst);
		const float record_scale = inst->lod_far_record_scale();
		if (c.view_lod_light_multiplier > 0.0f) {
			// A lamp's shadow: the bands also go by the lamp's texel. A level's drop distance is one from the camera, which
			// a distance from the lamp must not reach: such a mesh keeps the camera's bands, or its errors alone when the
			// camera picks no LOD.
			if (drop_scale <= 0.0f || !mesh_storage->mesh_surface_has_lod_drops(lod_surface)) {
				light_multiplier = c.view_lod_light_multiplier;
			} else if (c.view_lod_multiplier <= 0.0f) {
				light_multiplier = c.view_lod_light_multiplier;
				drop_scale = 0.0f;
			}
		}
		// mesh_surface_get_lod()'s pick at the farthest point. A level with a negative edge length is shadow-only
		// (rendering/mesh_lod/lod_change/shadow_only_meshes: finer than every camera level, so first in the list):
		// shadow views take it at its absolute error, camera views skip it, as _fill_render_list() does.
		float far_distance = MAX(float(c.view_eye.distance_to(far_point)) * c.view_lod_multiplier, c.view_lod_floor);
		if (light_multiplier > 0.0f) {
			for (int a = 0; a < 3; a++) {
				const real_t lo = box.position[a];
				const real_t hi = box.position[a] + box.size[a];
				far_point[a] = Math::abs(c.view_lod_light[a] - lo) > Math::abs(c.view_lod_light[a] - hi) ? lo : hi;
			}
			far_distance = MAX(far_distance, float(c.view_lod_light.distance_to(far_point)) * light_multiplier);
		}
		const uint32_t lod_count = mesh_storage->mesh_surface_get_lod_count(lod_surface);
		uint32_t far_lod = 0;
		for (uint32_t l = 1; l <= lod_count; l++) {
			const float edge = mesh_storage->mesh_surface_get_lod_edge_length(lod_surface, l);
			if (edge < 0.0f && !c.view_shadow) {
				continue;
			}
			if (mesh_storage->mesh_surface_get_lod_start(lod_surface, l, scale * record_scale, c.view_lod_threshold, drop_scale * record_scale, c.view_lod_multiplier, c.view_lod_floor) > far_distance) {
				break;
			}
			far_lod = l;
		}
		uint32_t band_skip = 0;
		// A camera view at full detail (LOD 0) steps from band 0 past the shadow-only levels to the first camera one.
		if (!c.view_shadow && p_lod_index == 0) {
			while (band_skip < lod_count && mesh_storage->mesh_surface_get_lod_edge_length(lod_surface, band_skip + 1) < 0.0f) {
				band_skip++;
			}
		}
		far_lod = MIN(far_lod, MultiMeshBandLevels::MAX_LEVEL);
		if (far_lod > p_lod_index + band_skip) {
			MultiMeshBandLevels levels;
			levels.first = p_lod_index;
			levels.last = far_lod;
			levels.triangles[p_lod_index] = mesh_storage->mesh_surface_get_drawn_index_count(lod_surface, p_lod_index, inst->assembly);
			for (uint32_t l = p_lod_index + band_skip + 1; l <= levels.last; l++) {
				levels.usable[l] = true;
				levels.triangles[l] = mesh_storage->mesh_surface_get_drawn_index_count(lod_surface, l, inst->assembly);
			}
			// LOD l is taken when |edge_length| x scale / distance <= threshold.
			// Or where the shader draws none of what the level drops, if that is nearer.
			auto level_start = [&](uint32_t p_level) {
				return mesh_storage->mesh_surface_get_lod_start(lod_surface, p_level, scale, c.view_lod_threshold, drop_scale, c.view_lod_multiplier, c.view_lod_floor);
			};
			levels.add_view(p_lod_index, levels.last, far_distance, level_start);
			band_levels = levels.pick(MM_CULL_MAX_BANDS);
			bands = multimesh_band_count(band_levels);
			for (uint32_t b = 1; b < bands; b++) {
				band_edge[b - 1] = level_start(_mm_band_lod(p_lod_index, band_levels, b));
			}
		}
	}

	const bool occlusion = c.view_occlusion && !p_paged;
	// A surface drawn in the blended pass composites its records in their own order: its job keeps record order
	// (multimesh_cull.glsl, MM_JOB_ORDERED), as the records draw with culling off. Its own job, so an opaque surface of
	// the same instance keeps the cheaper unordered append (keyed apart by a constant over all 64 bits: the fields below
	// already cover every bit).
	// Any surface of the alpha list counts, not only a blended material's: GeometryInstance3D.transparency and a
	// visibility-range fade of the whole MultiMesh draw an opaque one there.
	const bool ordered = c.list_blended || (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA);
	// Surfaces sorted per LOD keep their own job: their bands start at their own distances. A paged surface's job is
	// its own too (no occlusion, one band).
	const uint64_t key = (uint64_t(uintptr_t(inst)) << 16) ^ uint64_t(c.view_id & 0x7FFF) ^ (occlusion ? 0x8000 : 0) ^ (bands > 1 ? (uint64_t(p_surface->surface_index + 1) << 56) : 0) ^ (p_paged ? (uint64_t(p_surface->surface_index + 1) << 40) ^ (uint64_t(1) << 63) : 0) ^ (ordered ? uint64_t(0x9E3779B97F4A7C15) : 0);
	uint32_t job_index;
	const uint32_t *found = forced ? forced : c.job_of.getptr(key);
	if (found) {
		job_index = *found;
	} else {
		RendererRD::MeshStorage::MultiMeshCullLayout layout;
		if (!mesh_storage->multimesh_get_cull_layout(inst->data->base, layout) || layout.count == 0) {
			return 0;
		}
		const uint32_t count = MIN(layout.count, inst->instance_count);
		if (ranges && count >= (1u << 24)) {
			return 0; // The fade rides in the list entry's top byte.
		}
		// A mesh part under the records: each kept record draws every part record, so instance indices run to
		// bands x count x parts (multimesh_cull.glsl's fill, the scene shaders' draw_call.assembly).
		const uint32_t parts = inst->assembly & ASSEMBLY_PART_COUNT_MASK;
		if (parts && uint64_t(count) * MM_CULL_MAX_BANDS * MM_CULL_MAX_JOB_VIEWS * parts >= (uint64_t(1) << 32)) {
			return 0;
		}
		// Two-phase prepass (step 5e): room for the records phase 1 hides, a count then the records.
		// (Not an ordered job's: phase 2 appends past phase 1's records, out of record order. The blended pass draws after
		// the colour pass's re-cull, which an ordered job runs whole.)
		const bool rejects = c.two_phase && c.view_recull && !occlusion && !p_paged && !ordered;
		const uint64_t zeroed = rejects ? uint64_t(count) + 1 : 0;
		const uint64_t entries = uint64_t(count) * bands + zeroed;
		c.job_needed = uint32_t(MIN(MAX(uint64_t(c.job_needed), c.jobs.size() + c.job_spill + 1), uint64_t(UINT32_MAX)));
		c.list_needed = uint32_t(MIN(MAX(uint64_t(c.list_needed), uint64_t(c.list_used) + c.list_zeroed_used + c.list_spill + entries), uint64_t(UINT32_MAX)));
		if (c.jobs.size() + 1 > c.job_capacity || uint64_t(c.list_used) + c.list_zeroed_used + entries > c.list_capacity) {
			c.job_spill++;
			c.list_spill += entries;
			return 0;
		}
		MultiMeshCull::Job job = {};
		RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->transform, job.node);
		const float room = mesh_storage->instance_get_declared_reach(inst->data->base, true, inst->data->aabb, inst->transform);
		if (parts) {
			multimesh_cull_job_part_boxes(job, layout.mesh, inst->assembly_part, inst->assembly, _mm_band_lod(p_lod_index, band_levels, bands - 1), mesh_storage->mesh_surface_get_whole_lod_count(lod_surface), _part_poses_declared(inst), _instance_motion_margin(inst), room, layout.motion_margin, c.view_camera_free);
		} else {
			multimesh_cull_job_boxes(job, layout.mesh, nullptr, _instance_motion_margin(inst), room, layout.motion_margin, c.view_camera_free);
		}
		for (uint32_t i = 0; i < c.view_plane_count; i++) {
			job.planes[i][0] = c.view_planes[i].normal.x;
			job.planes[i][1] = c.view_planes[i].normal.y;
			job.planes[i][2] = c.view_planes[i].normal.z;
			job.planes[i][3] = c.view_planes[i].d;
		}
		job.plane_count = c.view_plane_count;
		job.count = count;
		job.stride = layout.stride;
		job.base = layout.base;
		job.format_2d = layout.format_2d ? 1 : 0;
		job.list_offset = c.list_used;
		job.counter = c.jobs.size() * MM_CULL_MAX_BANDS;
		job.flags = (occlusion ? 1 : 0) | (ranges && inst->fade_near ? 2 : 0) | (ranges && inst->fade_far ? 4 : 0) | (c.view_recull && !occlusion && !p_paged ? 8 : 0) | (ordered ? 16 : 0) | (c.view_shadow ? 32 : 0);
		job.range[0] = inst->fade_near_begin;
		job.range[1] = inst->fade_near_end;
		job.range[2] = inst->fade_far_begin;
		job.range[3] = inst->fade_far_end;
		// instance_state()'s CULL flags may follow the camera (the grass outer band): not in a cached shadow layer.
		job.cull_flags = c.view_camera_free ? 0xFFFFFFFF : layout.cull_flags;
		job.state_time = c.frame_time;
		job.lod_bands = bands;
		job.lod_first = p_lod_index;
		job.lod_eye[0] = c.view_eye.x;
		job.lod_eye[1] = c.view_eye.y;
		job.lod_eye[2] = c.view_eye.z;
		job.lod_eye[3] = c.view_lod_multiplier;
		job.lod_light[0] = c.view_lod_light.x;
		job.lod_light[1] = c.view_lod_light.y;
		job.lod_light[2] = c.view_lod_light.z;
		job.lod_light[3] = light_multiplier;
		for (uint32_t b = 0; b < MM_CULL_MAX_BANDS - 1; b++) {
			job.lod_edge[b] = band_edge[b];
		}
		job.lod_edge[MM_CULL_MAX_BANDS - 1] = c.view_lod_floor;
		job.reject_offset = rejects ? c.list_capacity - c.list_zeroed_used - uint32_t(zeroed) : 0xFFFFFFFF;
		job.receiver_mask = c.view_shadow ? c.view_receiver_mask : 0xFFFFFFFF;
		job.visible_base = 0xFFFFFFFF; // step 5j, decided in _mm_cull_dispatch()
		job.assembly[0] = parts ? inst->assembly : 0;
		job.assembly[1] = p_lod_index;
		job.assembly[2] = band_levels;
		job.assembly[3] = parts ? mesh_storage->mesh_surface_get_whole_lod_count(lod_surface) : 0;
		const bool shadow_parts = c.view_shadow && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/part_culling_shadows");
		if (parts && !p_paged && !ordered && (occlusion || c.view_recull || shadow_parts)) {
			job.assembly[3] |= _mm_cull_part_job(inst, job, layout.motion_margin, room) << 8;
		}
		static const Vector<double> thin_test = OS::get_singleton()->get_environment("BERLENGA_SHADOW_THIN_TEST").split_floats(","); // BERLENGA_SHADOW_THIN_TEST=width,keep_min,texel: every shadow job thinned (tests the cull without a texel)
		if (c.view_shadow && thin_test.size() == 3) {
			job.shadow_thin[0] = thin_test[0];
			job.shadow_thin[1] = thin_test[1];
			job.shadow_thin[2] = thin_test[2];
		}
		if (c.view_shadow && layout.shadow_thin_width > 0.0f && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_thinning")) {
			job.shadow_thin[0] = layout.shadow_thin_width;
			job.shadow_thin[1] = layout.shadow_thin_keep_min;
			job.shadow_thin[2] = c.view_shadow_texel;
		}
		c.occlusion_pending = c.occlusion_pending || occlusion;
		c.list_used += uint32_t(entries - zeroed);
		c.list_zeroed_used += uint32_t(zeroed);
		job_index = c.jobs.size();
		c.empty_draws += multimesh_cull_job_skip_empty_levels(job, lod_surface, p_lod_index);
		c.jobs.push_back(job);
		c.job_multimesh.push_back(inst->data->base);
		c.job_of.insert(key, job_index);
		c.job_visible_ok.push_back(c.visible_filter_view && !c.view_shadow && !dag && !ordered ? 1 : 0); // blended: not in the prepass
		c.job_visible_source.push_back(0xFFFFFFFF);
	}

	const MultiMeshCull::Job &job = c.jobs[job_index];
	bands = multimesh_cull_job_drawn_bands(job);
	c.element_multi_view = job.views != 0;
	const uint32_t command = c.commands.size() / 5;
	// A forced (multi-view) job's commands were held back when it was forced: its element is the only one that draws it.
	const uint32_t held = forced ? c.forced_commands - MIN(c.forced_commands, bands) : c.forced_commands;
	c.command_needed = uint32_t(MIN(MAX(uint64_t(c.command_needed), uint64_t(command) + c.command_spill + held + bands), uint64_t(UINT32_MAX)));
	if (uint64_t(command) + held + bands > c.command_capacity) {
		c.command_spill += bands;
		return 0;
	}
	c.forced_commands = held;
	if (job.assembly[3] >> 8) {
		c.part_groups_needed += (uint64_t(job.count) * (job.assembly[0] & ASSEMBLY_PART_COUNT_MASK) + 63) / 64 + bands;
	}
	r_joined_levels = _mm_cull_joins_levels(p_surface);
	for (uint32_t b = 0; b < bands; b++) {
		const uint32_t level = _mm_band_lod(p_lod_index, job.assembly[2], b);
		c.commands.push_back(b == 0 ? index_count : mesh_storage->mesh_surface_get_index_count(lod_surface, level));
		c.commands.push_back(0); // instance count, from the band's counter
		c.commands.push_back(r_joined_levels ? mesh_storage->mesh_surface_get_joined_first_index(lod_surface, level) : 0);
		c.commands.push_back(0);
		c.commands.push_back(_mm_job_band_start(job, b) * MAX(job.assembly[0] & ASSEMBLY_PART_COUNT_MASK, 1u)); // first instance: the band's list follows the one before
		c.command_counters.push_back(job.counter + b);
		if (_mm_cull_stats_enabled() && !c.stat_views.is_empty()) {
			c.stat_command_view.push_back((c.stat_views.size() - 1) * 2 + (occlusion ? 1 : 0));
			const uint32_t part_records = (job.assembly[0] & ASSEMBLY_PART_COUNT_MASK) ? assembly_thin_parts(job.assembly[0], _mm_band_lod(p_lod_index, job.assembly[2], b), job.assembly[3] & 0xFF) : 1; // drawn per kept record
			c.stat_command_tris.push_back(c.commands[c.commands.size() - 5] / 3 * part_records);
			c.stat_command_alpha.push_back(p_surface->shader && (p_surface->shader->uses_alpha_clip || (p_surface->shader->uses_discard && !p_surface->shader->discard_only_camera_cutout)) ? 1 : 0);
		}
	}
	r_list_offset = job.list_offset;
	r_bands = bands;
	r_job = job_index;
	r_band_levels = job.assembly[2];
	return command + 1;
}

void RenderForwardClustered::_mm_cull_view_snapshot(MultiMeshViewCull &r_view) const {
	const MultiMeshCull &c = mm_cull;
	for (uint32_t i = 0; i < c.view_plane_count; i++) {
		r_view.planes[i] = c.view_planes[i];
	}
	r_view.plane_count = c.view_valid ? c.view_plane_count : 0;
	r_view.eye = c.view_eye;
	r_view.lod = c.view_lod;
	r_view.lod_multiplier = c.view_lod ? c.view_lod_multiplier : 0.0f;
	r_view.lod_threshold = c.view_lod ? c.view_lod_threshold : 0.0f;
	r_view.lod_floor = c.view_lod ? c.view_lod_floor : 0.0f;
	r_view.camera_free = c.view_camera_free;
	r_view.receiver_mask = c.view_receiver_mask;
	r_view.shadow_texel = c.view_shadow_texel;
}

// Single-pass cascades (docs/ideas/shadow-caching.md): one cull job for a MultiMesh surface in several cascades of a
// merged pass. Views 0 to the last cascade in p_mask, a cascade not in it rejecting every record, so a record's view
// is its cascade. Each view keeps the LODs its own job would: from its instance LOD to that of the box's farthest
// point (the band clamp in the JobView's pads), with its own band edges and floor.
uint32_t RenderForwardClustered::_mm_cull_multi_view_job(GeometryInstanceSurfaceDataCache *p_surface, const MultiMeshViewCull *p_views, const uint32_t *p_lods, uint32_t p_mask) {
	MultiMeshCull &c = mm_cull;
	const uint32_t none = 0xFFFFFFFF;
	GeometryInstanceForwardClustered *inst = p_surface->owner;
	if (!(inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || inst->mesh_instance.is_valid()) {
		return none;
	}
	if (p_surface->shader && p_surface->shader->uses_point_size) {
		return none;
	}
	if (inst->assembly & ASSEMBLY_PART_COUNT_MASK) {
		return none; // A mesh part's draws decode one view's records x part records: one job per cascade (_mm_cull_element()).
	}
	// The views up to the highest in the mask, and the first one in it (portable: no compiler bit builtins).
	uint32_t view_count = 0;
	uint32_t first_view = 32;
	for (uint32_t v = 0; v < 32; v++) {
		if (p_mask & (1u << v)) {
			view_count = v + 1;
			first_view = MIN(first_view, v);
		}
	}
	if (view_count < 2 || view_count > 4) {
		return none;
	}
	const MultiMeshViewCull &v0 = p_views[first_view];
	for (uint32_t v = 0; v < view_count; v++) {
		if (!(p_mask & (1u << v))) {
			continue;
		}
		// What the job holds once for every view: the camera-free choice and the LOD distance multiplier.
		if (p_views[v].camera_free != v0.camera_free || p_views[v].lod != v0.lod || p_views[v].lod_multiplier != v0.lod_multiplier || p_views[v].eye != v0.eye) {
			return none;
		}
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	// Every view is a shadow view: as _mm_cull_element(), the shadow-only levels first, then the shadow mesh.
	void *lod_surface = p_surface->surface_shadow_only ? p_surface->surface_shadow_only : (p_surface->surface_shadow ? p_surface->surface_shadow : p_surface->surface);
	const bool dag = c.cluster_supported && !inst->is_mesh_part() && mesh_storage->mesh_surface_has_cluster_dag(p_surface->surface) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_culling") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_lod");
	if (dag) {
		return none; // Its cluster job picks the detail, per view.
	}
	const bool ranges = _mm_cull_record_ranges(inst);
	const float scale = inst->lod_model_scale * inst->lod_bias;
	const float record_scale = inst->lod_far_record_scale();
	const bool has_lod = v0.lod && mesh_storage->mesh_surface_has_lod(lod_surface);

	// Each view's LOD range, as _mm_cull_element() takes it for that view alone.
	uint32_t first_lod = 0xFFFFFFFF;
	uint32_t last_lod[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	float far_distance[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	for (uint32_t v = 0; v < view_count; v++) {
		if (!(p_mask & (1u << v))) {
			continue;
		}
		first_lod = MIN(first_lod, p_lods[v]);
		last_lod[v] = p_lods[v];
		if (has_lod) {
			const AABB &box = inst->transformed_aabb;
			Vector3 far_point;
			for (int a = 0; a < 3; a++) {
				const real_t lo = box.position[a];
				const real_t hi = box.position[a] + box.size[a];
				far_point[a] = Math::abs(p_views[v].eye[a] - lo) > Math::abs(p_views[v].eye[a] - hi) ? lo : hi;
			}
			uint32_t far_indices = 0;
			const uint32_t far_lod = mesh_storage->mesh_surface_get_lod(lod_surface, scale * record_scale, MAX(float(p_views[v].eye.distance_to(far_point)) * p_views[v].lod_multiplier, p_views[v].lod_floor), p_views[v].lod_threshold, far_indices, false, _lod_drop_scale(inst) * record_scale, p_views[v].lod_multiplier, p_views[v].lod_floor);
			if (far_lod > p_lods[v]) {
				last_lod[v] = MIN(far_lod, MultiMeshBandLevels::MAX_LEVEL);
			}
			far_distance[v] = MAX(float(p_views[v].eye.distance_to(far_point)) * p_views[v].lod_multiplier, p_views[v].lod_floor);
		}
	}
	// The levels the views draw between them, as _mm_cull_element() chooses one view's.
	MultiMeshBandLevels levels;
	levels.first = first_lod;
	for (uint32_t v = 0; v < view_count; v++) {
		if (p_mask & (1u << v)) {
			levels.last = MAX(levels.last, last_lod[v]);
		}
	}
	if (levels.last > MultiMeshBandLevels::MAX_LEVEL) {
		return none;
	}
	auto level_start = [&](uint32_t p_view, uint32_t p_level) {
		return mesh_storage->mesh_surface_get_lod_start(lod_surface, p_level, scale, p_views[p_view].lod_threshold, _lod_drop_scale(inst), p_views[p_view].lod_multiplier, p_views[p_view].lod_floor);
	};
	for (uint32_t l = first_lod; l <= levels.last; l++) {
		levels.usable[l] = true;
		levels.triangles[l] = mesh_storage->mesh_surface_get_drawn_index_count(lod_surface, l, inst->assembly);
	}
	for (uint32_t v = 0; v < view_count; v++) {
		if (p_mask & (1u << v)) {
			levels.add_view(p_lods[v], last_lod[v], far_distance[v], [&](uint32_t p_level) { return level_start(v, p_level); });
		}
	}
	const uint32_t band_levels = levels.pick(MM_CULL_MAX_BANDS);
	const uint32_t bands = multimesh_band_count(band_levels);
	// The last band whose level is no coarser than p_level.
	auto band_of = [&](uint32_t p_level) {
		uint32_t band = 0;
		while (band + 1 < bands && _mm_band_lod(first_lod, band_levels, band + 1) <= p_level) {
			band++;
		}
		return band;
	};
	const uint32_t first_index_count = mesh_storage->mesh_surface_get_index_count(lod_surface, first_lod);
	if (first_index_count == 0 || !_mm_cull_worth_job(inst, first_index_count)) {
		return none;
	}

	RendererRD::MeshStorage::MultiMeshCullLayout layout;
	if (!mesh_storage->multimesh_get_cull_layout(inst->data->base, layout) || layout.count == 0) {
		return none;
	}
	const uint32_t count = MIN(layout.count, inst->instance_count);
	if (count >= (1u << 22)) {
		return none; // The view rides in the list entry's bits 22-23.
	}
	// A band has room for the records times the views that reach it (_mm_job_band_start()).
	uint32_t band_views = 0; // 4 bits a band
	uint32_t view_bands = 0;
	for (uint32_t v = 0; v < view_count; v++) {
		if (p_mask & (1u << v)) {
			for (uint32_t b = band_of(p_lods[v]); b <= band_of(last_lod[v]); b++) {
				band_views += 1u << (b * 4);
				view_bands++;
			}
		}
	}
	// Summed in 64 bits: records x bands x views passes 2^32 on large fields (the plants owner's device loss was this wrap).
	const uint64_t entries = uint64_t(count) * view_bands;
	c.job_needed = uint32_t(MIN(MAX(uint64_t(c.job_needed), c.jobs.size() + c.job_spill + 1), uint64_t(UINT32_MAX)));
	c.list_needed = uint32_t(MIN(MAX(uint64_t(c.list_needed), uint64_t(c.list_used) + c.list_zeroed_used + c.list_spill + entries), uint64_t(UINT32_MAX)));
	if (c.jobs.size() + 1 > c.job_capacity || uint64_t(c.list_used) + c.list_zeroed_used + entries > uint64_t(c.list_capacity)) {
		c.job_spill++;
		c.list_spill += entries;
		return none;
	}
	MultiMeshCull::JobView job_views[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	for (uint32_t v = 0; v < view_count; v++) {
		MultiMeshCull::JobView &jv = job_views[v];
		jv.receiver_mask = 0xFFFFFFFF;
		if (!(p_mask & (1u << v))) {
			// Not in this cascade: one plane every box lies outside of (0 . centre - (-1) > 0).
			jv.planes[0][3] = -1.0f;
			jv.plane_count = 1;
			continue;
		}
		const MultiMeshViewCull &view = p_views[v];
		for (uint32_t i = 0; i < view.plane_count; i++) {
			jv.planes[i][0] = view.planes[i].normal.x;
			jv.planes[i][1] = view.planes[i].normal.y;
			jv.planes[i][2] = view.planes[i].normal.z;
			jv.planes[i][3] = view.planes[i].d;
		}
		jv.plane_count = view.plane_count;
		if (has_lod) {
			for (uint32_t b = 1; b < bands; b++) {
				// Shadow-only levels (negative edge lengths) are taken in order by every shadow view: their absolute error.
				jv.lod_edge[b - 1] = level_start(v, _mm_band_lod(first_lod, band_levels, b));
			}
		}
		jv.lod_edge[MM_CULL_MAX_BANDS - 1] = view.lod_floor;
		jv.receiver_mask = view.receiver_mask;
		jv.pad0 = band_of(p_lods[v]); // the view's bands, first and last
		jv.pad1 = band_of(last_lod[v]);
		jv.texel[0] = view.shadow_texel; // shadow thinning per cascade (0: none in this view)
	}
	const uint32_t views = _mm_cull_job_views_add(job_views, view_count);
	if (views == 0) {
		return none;
	}

	MultiMeshCull::Job job = {};
	RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->transform, job.node);
	const float room = mesh_storage->instance_get_declared_reach(inst->data->base, true, inst->data->aabb, inst->transform);
	multimesh_cull_job_boxes(job, layout.mesh, nullptr, _instance_motion_margin(inst), room, layout.motion_margin, v0.camera_free);
	job.plane_count = 0; // the views' own
	job.count = count;
	job.stride = layout.stride;
	job.base = layout.base;
	job.format_2d = layout.format_2d ? 1 : 0;
	job.list_offset = c.list_used;
	job.counter = c.jobs.size() * MM_CULL_MAX_BANDS;
	job.flags = (ranges && inst->fade_near ? 2 : 0) | (ranges && inst->fade_far ? 4 : 0);
	job.range[0] = inst->fade_near_begin;
	job.range[1] = inst->fade_near_end;
	job.range[2] = inst->fade_far_begin;
	job.range[3] = inst->fade_far_end;
	job.cull_flags = v0.camera_free ? 0xFFFFFFFF : layout.cull_flags;
	job.state_time = c.frame_time;
	job.lod_bands = bands;
	job.lod_first = first_lod;
	job.assembly[2] = band_levels;
	job.lod_eye[0] = v0.eye.x;
	job.lod_eye[1] = v0.eye.y;
	job.lod_eye[2] = v0.eye.z;
	job.lod_eye[3] = v0.lod_multiplier;
	job.reject_offset = 0xFFFFFFFF;
	job.receiver_mask = 0xFFFFFFFF;
	job.visible_base = 0xFFFFFFFF;
	job.views = views;
	job.assembly[1] = band_views;
	if (layout.shadow_thin_width > 0.0f && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_thinning")) {
		job.shadow_thin[0] = layout.shadow_thin_width; // z per view, from the JobView's texel
		job.shadow_thin[1] = layout.shadow_thin_keep_min;
	}
	c.list_used += uint32_t(entries);
	c.empty_draws += multimesh_cull_job_skip_empty_levels(job, lod_surface, first_lod);
	const uint32_t job_index = c.jobs.size();
	c.jobs.push_back(job);
	c.job_multimesh.push_back(inst->data->base);
	c.job_visible_ok.push_back(0);
	c.job_visible_source.push_back(0xFFFFFFFF);
	return job_index;
}

// Whether a surface may draw by clusters in the list being filled. The surviving clusters append in any order, so blended
// triangles would change order between frames. A surface of the alpha list whose depth the prepass drew needs the same
// answer in both lists: clusters in one and whole levels in the other are different triangles, and the colour pass then
// fails the depth test in pinholes. Alpha to coverage (leaf cards, needles) shades only the nearest fragment the prepass
// kept, whatever the order, so it takes clusters in both; a soft depth_prepass_alpha edge blends, so it takes none.
bool RenderForwardClustered::_mm_clusters_allowed(const GeometryInstanceSurfaceDataCache *p_surface) const {
	if (mm_cull.view_shadow) {
		return true;
	}
	if (!(p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
		return !mm_cull.list_blended; // Fading or GeometryInstance3D.transparency: only in the alpha list, blended.
	}
	const bool nearest_only = p_surface->shader && p_surface->shader->uses_alpha_antialiasing && !p_surface->shader->uses_depth_prepass_alpha;
	return nearest_only && (!mm_cull.list_blended || p_surface->in_opaque_list);
}

// What every cluster job of a surface in the view set holds: the node, the view, the margin and the flags. False: it
// draws whole. Its place in the buffers is still to be given (_mm_cluster_element(), _mm_cluster_join()).
bool RenderForwardClustered::_mm_cluster_job(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_instance_job, MultiMeshCull::ClusterJob &r_job) const {
	const MultiMeshCull &c = mm_cull;
	if (!c.view_valid || !c.cluster_supported || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_culling")) {
		return false;
	}
	if (!_mm_clusters_allowed(p_surface)) {
		return false;
	}
	GeometryInstanceForwardClustered *inst = p_surface->owner;
	if (inst->mesh_instance.is_valid() || (inst->base_flags & (INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT)) || (p_surface->shader && p_surface->shader->uses_point_size)) {
		return false;
	}
	const bool multimesh = inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH;
	if (multimesh && p_instance_job == 0xFFFFFFFF) {
		return false;
	}
	if (inst->is_mesh_part()) {
		return false; // A mesh's part draws by its discrete levels (_mm_cull_element()).
	}
	if ((p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS) && inst->trail_steps > 1) {
		return false; // Instance bones skin the vertices past their clusters' rest bounds and cones: the records draw whole.
	}
	if (multimesh && c.jobs[p_instance_job].views != 0) {
		return false; // A multi-view job's lists interleave its views: its records draw whole (single-pass cascades).
	}
	// Shadow passes, and the camera's depth prepass where the material has no vertex() of its own, draw the mesh's
	// shadow mesh (surface_shadow: a Godot import's merged, position-only copy) with its own vertex buffer. The clusters
	// index the full mesh's vertices, so they only hold for those passes when both meshes share their vertices.
	if ((c.view_shadow || c.view_recull) && (c.view_shadow ? p_surface->surface_shadow : p_surface->surface_depth) != p_surface->surface && (p_surface->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SHARED_SHADOW_MATERIAL)) {
		return false;
	}
	// Shadow-only levels (main's plants: leaves and stems merged to the shadow texel) have their own vertices too.
	if (c.view_shadow && p_surface->surface_shadow_only && p_surface->surface_shadow_only != p_surface->surface) {
		return false;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const bool dag = mesh_storage->mesh_surface_has_cluster_dag(p_surface->surface);
	if (dag && !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_lod")) {
		return false; // Drawn by its discrete LODs, whole.
	}

	// What every band's job shares: the node, the view, the margin and the flags.
	MultiMeshCull::ClusterJob &job = r_job;
	job = {};
	RendererRD::MaterialStorage::store_transform_transposed_3x4(inst->transform, job.node);
	for (uint32_t i = 0; i < c.view_plane_count; i++) {
		job.planes[i][0] = c.view_planes[i].normal.x;
		job.planes[i][1] = c.view_planes[i].normal.y;
		job.planes[i][2] = c.view_planes[i].normal.z;
		job.planes[i][3] = c.view_planes[i].d;
	}
	job.plane_count = c.view_plane_count;
	job.eye[0] = c.view_origin.x;
	job.eye[1] = c.view_origin.y;
	job.eye[2] = c.view_origin.z;
	// A vertex() that moves the vertices (wind, relief) can carry triangles out of their cluster's bounds: the same
	// margin the instance cull grows its boxes by, and no backface cones (the normals move too).
	const bool moves = p_surface->shader && p_surface->shader->uses_vertex;
	RID moved_mesh = inst->data->base;
	if (multimesh) {
		RendererRD::MeshStorage::MultiMeshCullLayout layout;
		moved_mesh = mesh_storage->multimesh_get_cull_layout(inst->data->base, layout) ? layout.mesh : RID();
	}
	bool guessed = false;
	const RendererRD::MeshStorage::MotionBounds *declared = moved_mesh.is_valid() ? mesh_storage->mesh_get_motion_bounds(moved_mesh) : nullptr;
	// An override replaces the shaders the mesh declares for, unless the instance declares its motion too (Landscape3D's ground: its one material is an
	// override, and a third of a block 256 m wide as the margin kept every cluster behind a ridge).
	if (moves && declared && (_part_poses_declared(inst) || (!multimesh && inst->motion_bound >= 0.0f))) {
		// Its own shaders draw it, so what moves it is known (job.displacement below): only the room its node asks for, and how far a whole copy
		// may sit above or below its place, as the records' boxes (multimesh_cull_job_boxes()).
		job.eye[3] = mesh_storage->instance_get_declared_reach(inst->data->base, multimesh, inst->data->aabb, inst->transform) + MAX(declared->lift.x, declared->lift.y);
		job.eye[3] = MAX(job.eye[3], multimesh ? 0.0f : MAX(0.0f, inst->motion_bound));
	} else if (moves) {
		job.eye[3] = moved_mesh.is_valid() ? 0.33f * float(mesh_storage->mesh_get_aabb(moved_mesh, RID()).get_longest_axis_size()) : 0.0f;
		job.eye[3] = MAX(job.eye[3], _instance_motion_margin(inst));
		guessed = true;
	}
	// A custom AABB is the box its owner declares for every pose the shader gives the mesh (plants:
	// PlantGenerator::get_displacement_bound()): no vertex moves farther than it reaches past the rest box, so each
	// cluster's sphere grows by that, in the mesh's units (Unreal's Max World Position Offset Displacement grows Nanite's
	// cluster bounds the same way). Without it a cluster whose leaves a press laid outside its rest sphere was culled
	// while they still showed.
	// Under a material that moves nothing (an override without vertex()) the clusters stay in their own spheres.
	job.displacement = moves || inst->mesh_instance.is_valid() ? MAX(0.0f, _mesh_declared_reach(moved_mesh)) : 0.0f;
	job.instance_job = multimesh ? p_instance_job : 0xFFFFFFFF;
	job.record_count = multimesh ? c.jobs[p_instance_job].count : 1;
	// A bias over 1 asks for finer detail; 0 draws the original triangles, where the shader makes the shape.
	job.lod_threshold = !moves || mesh_storage->mesh_surface_cluster_lod_holds(p_surface->surface) ? c.view_dag_threshold / MAX(inst->lod_bias, 1e-4f) : 0.0f;
	job.lod_floor = c.view_dag_floor;
	job.lod_eye[0] = c.view_eye.x;
	job.lod_eye[1] = c.view_eye.y;
	job.lod_eye[2] = c.view_eye.z;
	job.lod_eye[3] = c.view_dag_multiplier;
	job.lod_light[0] = c.view_lod_light.x;
	job.lod_light[1] = c.view_lod_light.y;
	job.lod_light[2] = c.view_lod_light.z;
	job.lod_light[3] = c.view_dag_light_multiplier;
	// Backface cones only for the camera (a shadow's caster faces the light, not the camera) and back-face culled
	// materials; the job then also checks each record's transform (unmirrored, near uniform scale).
	const bool back = p_surface->shader && p_surface->shader->cull_mode == RSE::CULL_MODE_BACK;
	job.flags = (!moves && back && !c.view_shadow && !inst->mirror ? 1 : 0) | (c.view_occlusion ? 2 : 0) | (c.view_recull && !c.view_occlusion ? 4 : 0) | (guessed ? 256 : 0);
	return true;
}

// Step 5 (docs/ideas/gpu-driven-plants.md): a mesh with clusters (MeshStorage::_mesh_build_clusters()) drawn at full
// detail is drawn by the clusters that survive the view (frustum, backface cone, depth pyramid), each record x cluster
// tested in compute and drawn by an indexed indirect draw whose count the GPU writes (Haar and Aaltonen 2015, the
// cluster pass; Wihlidal 2016). A MultiMesh's records come from its instance job's band 0 list.
uint32_t RenderForwardClustered::_mm_cluster_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, uint32_t p_instance_job, uint32_t p_bands, uint32_t p_band_levels, uint32_t &r_cluster_bands) {
	MultiMeshCull &c = mm_cull;
	r_cluster_bands = 0;
	MultiMeshCull::ClusterJob job;
	if (!_mm_cluster_job(p_surface, p_instance_job, job)) {
		return 0;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	GeometryInstanceForwardClustered *inst = p_surface->owner;
	const bool multimesh = job.instance_job != 0xFFFFFFFF;
	const uint32_t record_count = job.record_count;
	const uint32_t bands = multimesh && !mesh_storage->mesh_surface_has_cluster_dag(p_surface->surface) ? p_bands : 1; // The hierarchy covers every LOD in one job.

	// One job per band from the first, while the band's LOD has clusters (coarser LODs fall under the size first).
	const uint32_t first_job = c.cluster_jobs.size();
	for (uint32_t b = 0; b < bands; b++) {
		RID index_array;
		RID table;
		const uint32_t cluster_count = mesh_storage->mesh_surface_get_clusters(p_surface->surface, _mm_band_lod(p_lod_index, p_band_levels, b), index_array, table);
		if (cluster_count == 0) {
			break;
		}
		// Per cluster: a count and a command, and for a MultiMesh a list as long as the records.
		const uint64_t list_entries = multimesh ? uint64_t(record_count) * cluster_count : 0;
		if (list_entries > (1u << 22)) {
			break; // Too many record x cluster pairs for one job: drawn whole, as before.
		}
		// Two-phase prepass (step 5e): a bit per record slot x cluster that phase 1 drew.
		const bool bits = c.two_phase && c.view_recull && !c.view_occlusion;
		const uint32_t bit_uints = bits ? uint32_t((uint64_t(record_count) * cluster_count + 31) / 32) : 0;
		job.drawn_bits = bits ? c.list_capacity - c.list_zeroed_used - bit_uints : 0xFFFFFFFF;
		const uint32_t job_index = c.cluster_jobs.size();
		const uint32_t command_uints = cluster_count * 5;
		c.cluster_job_needed = uint32_t(MIN(MAX(uint64_t(c.cluster_job_needed), job_index + c.cluster_job_spill + 1), uint64_t(UINT32_MAX)));
		c.cluster_command_needed = uint32_t(MIN(MAX(uint64_t(c.cluster_command_needed), c.cluster_commands_used + c.cluster_command_spill + command_uints), uint64_t(UINT32_MAX)));
		c.cluster_count_needed = uint32_t(MIN(MAX(uint64_t(c.cluster_count_needed), c.cluster_counts_used + c.cluster_count_spill + cluster_count), uint64_t(UINT32_MAX)));
		c.list_needed = uint32_t(MIN(MAX(uint64_t(c.list_needed), uint64_t(c.list_used) + c.list_zeroed_used + c.list_spill + list_entries + bit_uints), uint64_t(UINT32_MAX)));
		if (job_index + 1 > c.cluster_job_capacity || c.cluster_commands_used + command_uints > c.cluster_command_capacity || c.cluster_counts_used + cluster_count > c.cluster_count_capacity || uint64_t(c.list_used) + c.list_zeroed_used + list_entries + bit_uints > c.list_capacity) {
			c.cluster_count_spill += cluster_count;
			c.cluster_job_spill++;
			c.cluster_command_spill += command_uints;
			c.list_spill += list_entries + bit_uints;
			break; // Grown for the next frame.
		}
		job.cluster_count = cluster_count;
		job.count_slot = job_index;
		job.counters = c.cluster_job_capacity + c.cluster_counts_used;
		job.command_offset = c.cluster_commands_used;
		job.cluster_list = c.list_used;
		job.band = b;
		c.cluster_commands_used += command_uints;
		c.cluster_counts_used += cluster_count;
		c.list_used += uint32_t(list_entries);
		c.list_zeroed_used += bit_uints;
		c.cluster_jobs.push_back(job);
		if (_mm_cull_stats_enabled() && !c.stat_views.is_empty()) {
			c.stat_cluster_view.push_back((c.stat_views.size() - 1) * 2 + (c.view_occlusion ? 1 : 0));
			if (multimesh) {
				c.stat_clustered_jobs.insert(p_instance_job);
			}
		}
		c.cluster_job_multimesh.push_back(multimesh ? inst->data->base : RID());
		c.cluster_job_table.push_back(table);
		c.cluster_job_index_array.push_back(index_array);
		c.cluster_job_group.push_back(1);
		r_cluster_bands++;
	}
	if (r_cluster_bands == 0) {
		return 0;
	}
	c.occlusion_pending = c.occlusion_pending || c.view_occlusion;
	return first_job + 1;
}

// Single-pass lamps (docs/ideas/shadow-caching.md): p_count copies of one mesh, each in its own view, culled by one
// dispatch over copies x clusters into one indirect draw, as Nanite culls an instance for all its shadow views at once
// (Karis 2021). Copy i's draws carry i as their first instance, by which the vertex stage finds its record. Returns 1 +
// the first job, 0 when the buffers have no room this frame (drawn whole).
uint32_t RenderForwardClustered::_mm_cluster_join(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, const MultiMeshCull::ClusterJob *const *p_jobs, uint32_t p_count, uint32_t p_stat_view) {
	MultiMeshCull &c = mm_cull;
	RID index_array;
	RID table;
	const uint32_t cluster_count = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_clusters(p_surface->surface, p_lod_index, index_array, table);
	if (cluster_count == 0) {
		return 0;
	}
	const uint32_t first_job = c.cluster_jobs.size();
	const uint64_t counts = uint64_t(cluster_count) * p_count;
	const uint64_t command_uints = counts * 5;
	c.cluster_job_needed = uint32_t(MIN(MAX(uint64_t(c.cluster_job_needed), uint64_t(first_job) + c.cluster_job_spill + p_count), uint64_t(UINT32_MAX)));
	c.cluster_command_needed = uint32_t(MIN(MAX(uint64_t(c.cluster_command_needed), c.cluster_commands_used + c.cluster_command_spill + command_uints), uint64_t(UINT32_MAX)));
	c.cluster_count_needed = uint32_t(MIN(MAX(uint64_t(c.cluster_count_needed), c.cluster_counts_used + c.cluster_count_spill + counts), uint64_t(UINT32_MAX)));
	if (first_job + p_count > c.cluster_job_capacity || c.cluster_commands_used + command_uints > c.cluster_command_capacity || c.cluster_counts_used + counts > c.cluster_count_capacity) {
		c.cluster_count_spill += counts;
		c.cluster_job_spill += p_count;
		c.cluster_command_spill += command_uints;
		return 0; // Grown for the next frame.
	}
	for (uint32_t i = 0; i < p_count; i++) {
		MultiMeshCull::ClusterJob job = *p_jobs[i];
		job.flags |= 64;
		job.cluster_count = cluster_count;
		job.count_slot = first_job;
		job.command_offset = c.cluster_commands_used;
		job.counters = c.cluster_job_capacity + c.cluster_counts_used + i * cluster_count;
		job.cluster_list = i;
		job.drawn_bits = 0xFFFFFFFF;
		c.cluster_jobs.push_back(job);
		c.cluster_job_multimesh.push_back(RID());
		c.cluster_job_table.push_back(table);
		c.cluster_job_index_array.push_back(index_array);
		c.cluster_job_group.push_back(i == 0 ? p_count : 0);
		if (_mm_cull_stats_enabled() && !c.stat_views.is_empty()) {
			c.stat_cluster_view.push_back(p_stat_view * 2);
		}
	}
	c.cluster_commands_used += uint32_t(command_uints);
	c.cluster_counts_used += uint32_t(counts);
	return first_job + 1;
}

void RenderForwardClustered::_mm_cull_dispatch(bool p_shadows) {
	MultiMeshCull &c = mm_cull;
	const uint32_t job_count = c.jobs.size();
	const uint32_t command_count = c.commands.size() / 5;
	const uint32_t cluster_job_count = c.cluster_jobs.size();
	if (job_count == c.jobs_dispatched && command_count == c.commands_dispatched && cluster_job_count == c.cluster_jobs_dispatched) {
		return;
	}
	RD *rd = RD::get_singleton();
	const uint32_t j0 = c.jobs_dispatched;
	const uint32_t c0 = c.commands_dispatched;
	// Step 5j: the camera's opaque jobs filter by their own marks, its motion jobs by the marks of the opaque job their
	// surfaces were drawn from in the prepass, when every element on both sides allows it (_mm_visible_note()).
	for (uint32_t i = j0; i < job_count; i++) {
		MultiMeshCull::Job &job = c.jobs[i];
		job.visible_base = 0xFFFFFFFF;
		if (!c.job_visible_ok[i]) {
			continue;
		}
		const uint32_t src = c.job_visible_source[i];
		if (src >= j0 && src < job_count && c.job_visible_ok[src] && (c.jobs[src].flags & 8) && c.jobs[src].count == job.count && c.job_multimesh[src] == c.job_multimesh[i] && ((job.flags & 1) || src == i)) {
			job.visible_base = c.jobs[src].list_offset;
			c.visible_filter_jobs = true;
		}
	}
	if (c.job_views.size() > c.job_views_uploaded) {
		const uint32_t v0 = c.job_views_uploaded;
		rd->buffer_update(c.job_view_buffer, v0 * sizeof(MultiMeshCull::JobView), (c.job_views.size() - v0) * sizeof(MultiMeshCull::JobView), c.job_views.ptr() + v0);
		c.job_views_uploaded = c.job_views.size();
	}
	if (job_count > j0) {
		rd->buffer_update(c.job_buffer, j0 * sizeof(MultiMeshCull::Job), (job_count - j0) * sizeof(MultiMeshCull::Job), c.jobs.ptr() + j0);
		c.zeros.resize((job_count - j0) * MM_CULL_MAX_BANDS);
		memset(c.zeros.ptr(), 0, c.zeros.size() * sizeof(uint32_t));
		rd->buffer_update(c.counter_buffer, j0 * MM_CULL_MAX_BANDS * sizeof(uint32_t), c.zeros.size() * sizeof(uint32_t), c.zeros.ptr());
	}
	if (command_count > c0) {
		rd->buffer_update(c.command_buffer, c0 * 5 * sizeof(uint32_t), (command_count - c0) * 5 * sizeof(uint32_t), c.commands.ptr() + c0 * 5);
		rd->buffer_update(c.command_counter_buffer, c0 * sizeof(uint32_t), (command_count - c0) * sizeof(uint32_t), c.command_counters.ptr() + c0);
	}
	const uint32_t k0 = c.cluster_jobs_dispatched;
	if (cluster_job_count > k0) {
		rd->buffer_update(c.cluster_job_buffer, k0 * sizeof(MultiMeshCull::ClusterJob), (cluster_job_count - k0) * sizeof(MultiMeshCull::ClusterJob), c.cluster_jobs.ptr() + k0);
		c.zeros.resize(cluster_job_count - k0);
		memset(c.zeros.ptr(), 0, c.zeros.size() * sizeof(uint32_t));
		rd->buffer_update(c.cluster_count_buffer, k0 * sizeof(uint32_t), c.zeros.size() * sizeof(uint32_t), c.zeros.ptr()); // Their count slots.
		// Their per cluster counts, laid out one job after another (a command past a job's count is never read).
		const uint32_t from = c.cluster_jobs[k0].counters;
		const uint32_t to = c.cluster_job_capacity + c.cluster_counts_used;
		rd->buffer_clear(c.cluster_count_buffer, from * sizeof(uint32_t), (to - from) * sizeof(uint32_t));
	}

	// Two-phase prepass (step 5e): the reject counts and drawn bits start at 0. Those since the last dispatch, in one clear.
	if (c.list_zeroed_used > c.list_zeroed_cleared) {
		rd->buffer_clear(c.list_buffer, (c.list_capacity - c.list_zeroed_used) * sizeof(uint32_t), (c.list_zeroed_used - c.list_zeroed_cleared) * sizeof(uint32_t));
		c.list_zeroed_cleared = c.list_zeroed_used;
	}
	// The camera's opaque jobs (flags 8 and 4) cull against last frame's pyramid in a two-phase prepass, phase 1.
	const uint32_t run = c.two_phase ? 3u : 0u; // RUN_PHASE_1 : RUN_FIRST (multimesh_cull.glsl)
	const RID first_set = c.two_phase ? _mm_cull_occlusion_set(c.prev_pyramid, c.prev_occlusion_buffer) : _mm_cull_occlusion_set(RID());
	if (c.two_phase) {
		for (uint32_t i = j0; i < job_count && !c.two_phase_ran; i++) {
			c.two_phase_ran = c.jobs[i].reject_offset != 0xFFFFFFFF;
		}
		for (uint32_t i = c.cluster_jobs_dispatched; i < cluster_job_count && !c.two_phase_ran; i++) {
			c.two_phase_ran = c.cluster_jobs[i].drawn_bits != 0xFFFFFFFF;
		}
	}

	// A timestamp ends at the next one: the shadow views' cull has its own label, and the shadow draws theirs
	// (_render_shadow_end()), so neither bills the other in --gpu-profile.
	if (p_shadows) {
		RENDER_TIMESTAMP("MultiMesh Cull (Shadows)");
		rd->draw_command_begin_label("MultiMesh Cull (Shadows)");
	} else {
		RENDER_TIMESTAMP("MultiMesh Cull");
		rd->draw_command_begin_label("MultiMesh Cull");
	}
	MultiMeshCull::CullRun cull_run;
	if (job_count > j0) {
		c.run_jobs.clear();
		for (uint32_t i = j0; i < job_count; i++) {
			if (!(c.jobs[i].flags & 1)) {
				c.run_jobs.push_back(i); // Flag 1: after the depth prepass (_mm_cull_dispatch_occlusion()).
			}
		}
		_mm_cull_run_prepare(c.run_jobs, cull_run);
	}
	MultiMeshCull::ClusterRun cluster_run;
	if (cluster_job_count > k0) {
		_mm_cluster_prepare(k0, false, run, cluster_run);
	}
	const bool parts = c.part_jobs.size() > c.part_jobs_uploaded;
	if (parts) {
		rd->buffer_update(c.part_job_buffer, c.part_jobs_uploaded * sizeof(MultiMeshCull::PartJob), (c.part_jobs.size() - c.part_jobs_uploaded) * sizeof(MultiMeshCull::PartJob), c.part_jobs.ptr() + c.part_jobs_uploaded);
		c.part_jobs_uploaded = c.part_jobs.size();
		_mm_parts_reset(p_shadows); // The prepass has drawn from its lists before any shadow view's take their place.
	}
	RD::ComputeListID list = rd->compute_list_begin();
	if (job_count > j0) {
		_mm_cull_run_dispatch(list, cull_run, run, 0, first_set);
		rd->compute_list_add_barrier(list);
	}
	if (cluster_job_count > k0) {
		_mm_cluster_dispatch(list, cluster_run, first_set, run);
	}
	if (parts) {
		_mm_parts_dispatch(list, c0, command_count, run, false, first_set);
	}
	if (command_count > c0) {
		rd->compute_list_bind_compute_pipeline(list, c.pipeline_fill);
		rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
		uint32_t push[8] = { c0, command_count, 0, 0, 0, 0, 0, 0 };
		rd->compute_list_set_push_constant(list, push, sizeof(push));
		rd->compute_list_dispatch_threads(list, command_count - c0, 1, 1);
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
	c.jobs_dispatched = job_count;
	c.commands_dispatched = command_count;
	c.cluster_jobs_dispatched = cluster_job_count;
}

// A part mesh's declared motion is its own materials': with another drawn over them it says nothing.
bool RenderForwardClustered::_part_poses_declared(const GeometryInstanceForwardClustered *p_instance) {
	return p_instance->data->material_override.is_null() && p_instance->data->material_overlay.is_null();
}

uint32_t RenderForwardClustered::_mm_cull_part_job(const GeometryInstanceForwardClustered *p_instance, const MultiMeshCull::Job &p_job, float p_motion_margin, float p_room) {
	MultiMeshCull &c = mm_cull;
	if (c.pipeline_part_cull.is_null() || p_job.format_2d || !_part_poses_declared(p_instance) || !GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/part_culling")) {
		return 0;
	}
	if (!multimesh_cull_parts_testable(p_job, p_instance->data->base, p_instance->assembly_part, MM_CULL_MAX_BANDS)) {
		return 0;
	}
	c.part_job_needed++;
	if (c.part_jobs.size() >= c.part_job_capacity || c.part_group_capacity == 0) {
		// Nothing to test with yet: whole records this frame. Its commands ask for nothing then, so this does.
		c.part_groups_needed += (uint64_t(p_job.count) * (p_job.assembly[0] & ASSEMBLY_PART_COUNT_MASK) + 63) / 64 + p_job.lod_bands;
		return 0;
	}
	MultiMeshCull::PartJob pj;
	if (!multimesh_cull_part_job(pj, p_instance->data->base, p_instance->assembly_part, p_motion_margin, p_room, c.part_buffers)) {
		return 0;
	}
	c.part_jobs.push_back(pj);
	return c.part_jobs.size();
}

void RenderForwardClustered::_mm_parts_reset(bool p_keep_totals) {
	const MultiMeshCull &c = mm_cull;
	const uint32_t table_base = c.list_capacity;
	const uint32_t header[MultiMeshCull::PART_HEADER_UINTS] = { 0, 1, 1, 0, 0, 0, c.part_group_capacity, table_base, table_base + c.part_group_capacity, 0, 0, 0 };
	RD::get_singleton()->buffer_update(c.part_range_buffer, 0, p_keep_totals ? 9 * sizeof(uint32_t) : sizeof(header), header);
}

void RenderForwardClustered::_mm_parts_dispatch(RD::ComputeListID p_list, uint32_t p_from, uint32_t p_to, uint32_t p_run, bool p_camera_only, RID p_occlusion_set) {
	const MultiMeshCull &c = mm_cull;
	if (c.part_jobs.is_empty() || p_to <= p_from) {
		return;
	}
	RD *rd = RD::get_singleton();
	const uint32_t push[8] = { p_from, p_to, p_run, c.command_capacity, p_camera_only, 0, 0, 0 };
	rd->compute_list_add_barrier(p_list); // The kept records' counts.
	rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_part_setup);
	rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
	rd->compute_list_set_push_constant(p_list, push, sizeof(push));
	rd->compute_list_dispatch_threads(p_list, p_to - p_from, 1, 1);
	rd->compute_list_add_barrier(p_list);
	rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_part_args);
	rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
	rd->compute_list_set_push_constant(p_list, push, sizeof(push));
	rd->compute_list_dispatch(p_list, 1, 1, 1);
	rd->compute_list_add_barrier(p_list);
	rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_part_cull);
	rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
	rd->compute_list_bind_uniform_set(p_list, p_occlusion_set, 2);
	for (const RID &b : c.part_buffers) {
		rd->compute_list_add_buffer_usage(p_list, b, false); // Reached by address (_mm_cull_run_dispatch()).
	}
	rd->compute_list_set_push_constant(p_list, push, sizeof(push));
	rd->compute_list_dispatch_indirect(p_list, c.part_range_buffer, 0);
	rd->compute_list_add_barrier(p_list);
}

void RenderForwardClustered::_mm_cull_run_prepare(const LocalVector<uint32_t> &p_jobs, MultiMeshCull::CullRun &r_run) {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	r_run = MultiMeshCull::CullRun();
	for (uint32_t i : p_jobs) {
		if (c.jobs[i].flags & 16) {
			r_run.ordered.push_back(i); // MODE_ORDER after the cull (_mm_cull_run_dispatch())
		}
	}
	c.batch_needed += p_jobs.size();
	// Batched (Vulkanised 2026, "GPU driven rendering"; as the batched Instance State): ~400 dispatches of a few
	// hundred records each left the GPU idle between them. Off: one dispatch per job (the A/B baseline).
	const bool batched = c.pipeline_cull_batched.is_valid() && c.batch_buffer.is_valid() && c.batch_used + p_jobs.size() <= c.batch_capacity && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_cull_batched");
	if (!batched) {
		r_run.singles = p_jobs;
		return;
	}
	c.batch_entries.clear();
	c.declared_buffers.clear();
	uint32_t group = 0;
	for (uint32_t i : p_jobs) {
		RID records;
		RID states;
		uint32_t records_size = 0;
		uint32_t states_size = 0;
		if (!mesh_storage->multimesh_get_cull_buffers(c.job_multimesh[i], records, states, records_size, states_size)) {
			continue; // Its counter stays 0: the draw draws nothing, as the MultiMesh has no records.
		}
		const uint64_t records_address = rd->buffer_get_device_address(records);
		if (states.is_null()) {
			states = c.dummy_buffer; // states_size 0: never read past the guard, but a real address if a load is hoisted
			states_size = 0;
		}
		const uint64_t states_address = rd->buffer_get_device_address(states);
		if (records_address == 0 || states_address == 0) {
			r_run.singles.push_back(i);
			continue;
		}
		MultiMeshCull::BatchEntry e = {};
		e.job = i;
		e.first_group = group;
		e.records_address[0] = uint32_t(records_address);
		e.records_address[1] = uint32_t(records_address >> 32);
		e.states_address[0] = uint32_t(states_address);
		e.states_address[1] = uint32_t(states_address >> 32);
		e.records_size = records_size;
		e.states_size = states_size;
		{
			// What the descriptor path's robust access would hide: a job past its buffers (the shader skips it).
			const MultiMeshCull::Job &jb = c.jobs[i];
			const uint64_t rec_end = uint64_t(jb.base) + uint64_t(jb.count) * jb.stride;
			const uint64_t st_end = jb.cull_flags == 0xFFFFFFFF ? 0 : uint64_t(jb.cull_flags) + (jb.count + 3) / 4;
			if (rec_end > records_size || st_end > states_size) {
				ERR_PRINT_ONCE(vformat("MultiMesh cull job past its buffers: records %d of %d, states %d of %d.", rec_end, records_size, st_end, states_size));
			}
		}
		c.batch_entries.push_back(e);
		group += MAX((c.jobs[i].count + 63) / 64, 1u);
		for (const RID &b : { records, states }) {
			if (b.is_valid() && !c.declared_buffers.has(b)) {
				c.declared_buffers.insert(b, true);
				r_run.buffers.push_back(b);
			}
		}
	}
	if (c.batch_entries.is_empty()) {
		return;
	}
	r_run.first_entry = c.batch_used;
	r_run.entry_count = c.batch_entries.size();
	r_run.groups = group;
	rd->buffer_update(c.batch_buffer, c.batch_used * sizeof(MultiMeshCull::BatchEntry), c.batch_entries.size() * sizeof(MultiMeshCull::BatchEntry), c.batch_entries.ptr());
	c.batch_used += c.batch_entries.size();
}

void RenderForwardClustered::_mm_cull_run_dispatch(RD::ComputeListID p_list, const MultiMeshCull::CullRun &p_run, uint32_t p_run_mode, uint32_t p_visible_filter, RID p_occlusion_set, uint32_t p_tally) {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (!p_run.singles.is_empty()) {
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cull);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		rd->compute_list_bind_uniform_set(p_list, p_occlusion_set, 2);
		const RID shader = c.shader.version_get_shader(c.shader_version, 0);
		for (uint32_t i : p_run.singles) {
			RID set = mesh_storage->multimesh_get_cull_compute_set(c.job_multimesh[i], shader, 1);
			if (set.is_null()) {
				continue; // Its counter stays 0: the draw draws nothing, as the MultiMesh has no records.
			}
			rd->compute_list_bind_uniform_set(p_list, set, 1);
			uint32_t push[8] = { i, 0, p_run_mode, p_tally, p_visible_filter, 0, 0, 0 };
			rd->compute_list_set_push_constant(p_list, push, sizeof(push));
			rd->compute_list_dispatch_threads(p_list, c.jobs[i].count, 1, 1);
			c.stat_cull_dispatches++;
		}
		c.stat_cull_jobs += p_run.singles.size();
	}
	if (p_run.entry_count > 0) {
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cull_batched);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		rd->compute_list_bind_uniform_set(p_list, p_occlusion_set, 2);
		// Reached by address: declared so the frame graph orders the records' and states' writes before.
		for (const RID &b : p_run.buffers) {
			rd->compute_list_add_buffer_usage(p_list, b, false);
		}
		static constexpr uint32_t MAX_GROUPS = 65535; // The guaranteed maxComputeWorkGroupCount.
		for (uint32_t base = 0; base < p_run.groups; base += MAX_GROUPS) {
			uint32_t push[8] = { p_run.first_entry, p_run.entry_count, p_run_mode, p_tally, p_visible_filter, base, 0, 0 };
			rd->compute_list_set_push_constant(p_list, push, sizeof(push));
			rd->compute_list_dispatch(p_list, MIN(MAX_GROUPS, p_run.groups - base), 1, 1);
			c.stat_cull_dispatches++;
		}
		c.stat_cull_jobs += p_run.entry_count;
	}
	if (!p_run.ordered.is_empty()) {
		// Blended MultiMeshes' lists in record order: one workgroup per job closes the holes its cull left.
		rd->compute_list_add_barrier(p_list);
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_order);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		for (uint32_t i : p_run.ordered) {
			uint32_t push[8] = { i, 0, p_run_mode, 0, 0, 0, 0, 0 };
			rd->compute_list_set_push_constant(p_list, push, sizeof(push));
			rd->compute_list_dispatch(p_list, 1, 1, 1);
		}
	}
}

void RenderForwardClustered::_mm_cluster_prepare(uint32_t p_from, bool p_occlusion, uint32_t p_run, MultiMeshCull::ClusterRun &r_run, bool p_opaque_only) {
	MultiMeshCull &c = mm_cull;
	r_run = MultiMeshCull::ClusterRun();
	// Which jobs this run takes: the first cull takes all but those after the prepass (flag 2); after the prepass the
	// motion jobs (2) and, re-culled, the opaque ones (4); phase 2 of the two-phase prepass the opaque ones alone, and so
	// do the normals drawn after the depth (p_opaque_only).
	auto wanted = [&](uint32_t p_flags) -> bool {
		if (p_run == 2) {
			return p_flags & 4;
		}
		return p_occlusion ? ((!p_opaque_only && (p_flags & 2)) || (p_run == 1 && (p_flags & 4) && !(p_flags & 128))) : !(p_flags & 2);
	};
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const bool batched = c.pipeline_cluster_batched.is_valid() && c.cluster_batch_buffer.is_valid() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/cluster_culling_batched");
	c.cluster_batch_entries.clear();
	c.declared_buffers.clear();
	uint32_t fill_groups = 0;
	uint64_t pairs = 0;
	for (uint32_t i = p_from; i < c.cluster_jobs.size(); i++) {
		const uint32_t group = c.cluster_job_group[i];
		if (group == 0 || !wanted(c.cluster_jobs[i].flags)) { // 0: with its group's first.
			continue;
		}
		RID records = c.dummy_buffer;
		uint32_t records_size = 0;
		if (c.cluster_job_multimesh[i].is_valid()) {
			RID states;
			uint32_t states_size = 0;
			if (!mesh_storage->multimesh_get_cull_buffers(c.cluster_job_multimesh[i], records, states, records_size, states_size)) {
				continue; // No records: its counts stay 0.
			}
		}
		const RID table = c.cluster_job_table[i];
		c.cluster_batch_needed += group;
		c.cluster_jobs_tested += group;
		uint64_t records_address = 0;
		uint64_t clusters_address = 0;
		if (batched && c.cluster_batch_used + c.cluster_batch_entries.size() + group <= c.cluster_batch_capacity) {
			records_address = rd->buffer_get_device_address(records);
			clusters_address = rd->buffer_get_device_address(table);
		}
		if (records_address == 0 || clusters_address == 0) {
			r_run.singles.push_back(i);
			continue;
		}
		MultiMeshCull::ClusterBatchEntry e = {};
		e.records_address[0] = uint32_t(records_address);
		e.records_address[1] = uint32_t(records_address >> 32);
		e.clusters_address[0] = uint32_t(clusters_address);
		e.clusters_address[1] = uint32_t(clusters_address >> 32);
		e.records_size = records_size;
		for (uint32_t k = 0; k < group; k++) {
			e.job = i + k;
			e.first_fill_group = fill_groups;
			fill_groups += (c.cluster_jobs[i + k].cluster_count + 63) / 64;
			pairs += uint64_t(c.cluster_jobs[i + k].record_count) * c.cluster_jobs[i + k].cluster_count;
			c.cluster_batch_entries.push_back(e);
		}
		for (const RID &b : { records, table }) {
			if (!c.declared_buffers.has(b)) {
				c.declared_buffers.insert(b, true);
				r_run.buffers.push_back(b);
			}
		}
	}
	if (c.cluster_batch_entries.is_empty()) {
		return;
	}
	r_run.first_entry = c.cluster_batch_used;
	r_run.entry_count = c.cluster_batch_entries.size();
	r_run.fill_groups = fill_groups;
	c.cluster_pairs += pairs;
	c.cluster_jobs_batched += c.cluster_batch_entries.size();
	rd->buffer_update(c.cluster_batch_buffer, MultiMeshCull::CLUSTER_BATCH_HEADER_BYTES + c.cluster_batch_used * sizeof(MultiMeshCull::ClusterBatchEntry), c.cluster_batch_entries.size() * sizeof(MultiMeshCull::ClusterBatchEntry), c.cluster_batch_entries.ptr());
	c.cluster_batch_used += c.cluster_batch_entries.size();
}

void RenderForwardClustered::_mm_cluster_dispatch(RD::ComputeListID p_list, const MultiMeshCull::ClusterRun &p_jobs, RID p_occlusion_set, uint32_t p_run) {
	MultiMeshCull &c = mm_cull;
	if (p_jobs.singles.is_empty() && p_jobs.entry_count == 0) {
		return;
	}
	RD *rd = RD::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID shader = c.shader.version_get_shader(c.shader_version, 2);
	const RID fill_shader = c.shader.version_get_shader(c.shader_version, 3);
	const uint32_t batch_push[8] = { p_jobs.first_entry, p_jobs.entry_count, p_run, 0, 0, 0, 0, 0 };
	// Each record x cluster against the view: survivors counted and listed per cluster.
	if (p_jobs.entry_count > 0) {
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cluster_setup);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		rd->compute_list_set_push_constant(p_list, batch_push, sizeof(batch_push));
		rd->compute_list_dispatch(p_list, 1, 1, 1);
		rd->compute_list_add_barrier(p_list);
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cluster_batched);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		rd->compute_list_bind_uniform_set(p_list, p_occlusion_set, 2);
		for (const RID &b : p_jobs.buffers) {
			rd->compute_list_add_buffer_usage(p_list, b, false); // Reached by address (_mm_cull_run_dispatch()).
		}
		rd->compute_list_set_push_constant(p_list, batch_push, sizeof(batch_push));
		rd->compute_list_dispatch_indirect(p_list, c.cluster_batch_buffer, 0);
		c.stat_cluster_dispatches++;
	}
	if (!p_jobs.singles.is_empty()) {
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cluster);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		rd->compute_list_bind_uniform_set(p_list, p_occlusion_set, 2);
	}
	for (uint32_t i : p_jobs.singles) {
		const MultiMeshCull::ClusterJob &cj = c.cluster_jobs[i];
		const uint32_t group = c.cluster_job_group[i];
		RID set1 = c.dummy_set;
		if (c.cluster_job_multimesh[i].is_valid()) {
			set1 = mesh_storage->multimesh_get_cull_compute_set(c.cluster_job_multimesh[i], c.shader.version_get_shader(c.shader_version, 0), 1);
			if (set1.is_null()) {
				continue; // No records: its counts stay 0.
			}
		}
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, c.cluster_job_table[i]);
		rd->compute_list_bind_uniform_set(p_list, set1, 1);
		rd->compute_list_bind_uniform_set(p_list, UniformSetCacheRD::get_singleton()->get_cache(shader, 3, u), 3);
		uint32_t push[8] = { i, group, p_run, 0, 0, 0, group > 1 ? cj.cluster_count : 0, 0 };
		rd->compute_list_set_push_constant(p_list, push, sizeof(push));
		rd->compute_list_dispatch_threads(p_list, group * cj.record_count * cj.cluster_count, 1, 1);
		c.stat_cluster_dispatches++;
	}
	rd->compute_list_add_barrier(p_list);
	// Each cluster that survived anywhere becomes one instanced draw over its list (Wihlidal 2016's compaction).
	if (p_jobs.entry_count > 0) {
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cluster_fill_batched);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
		static constexpr uint32_t MAX_GROUPS = 65535; // The guaranteed maxComputeWorkGroupCount.
		for (uint32_t base = 0; base < p_jobs.fill_groups; base += MAX_GROUPS) {
			uint32_t push[8] = { p_jobs.first_entry, p_jobs.entry_count, p_run, 0, 0, base, 0, 0 };
			rd->compute_list_set_push_constant(p_list, push, sizeof(push));
			rd->compute_list_dispatch(p_list, MIN(MAX_GROUPS, p_jobs.fill_groups - base), 1, 1);
		}
	}
	if (!p_jobs.singles.is_empty()) {
		rd->compute_list_bind_compute_pipeline(p_list, c.pipeline_cluster_fill);
		rd->compute_list_bind_uniform_set(p_list, c.frame_set, 0);
	}
	for (uint32_t i : p_jobs.singles) {
		const MultiMeshCull::ClusterJob &cj = c.cluster_jobs[i];
		const uint32_t group = c.cluster_job_group[i];
		RD::Uniform u(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, c.cluster_job_table[i]);
		rd->compute_list_bind_uniform_set(p_list, UniformSetCacheRD::get_singleton()->get_cache(fill_shader, 3, u), 3);
		uint32_t push[8] = { i, group, 0, 0, 0, 0, group > 1 ? cj.cluster_count : 0, 0 };
		rd->compute_list_set_push_constant(p_list, push, sizeof(push));
		rd->compute_list_dispatch_threads(p_list, group * cj.cluster_count, 1, 1);
	}
}

// How many of the depth pyramid's texels a box may cover on the level its occlusion test reads (multimesh_cull.glsl).
static float _mm_cull_footprint_texels() {
	return CLAMP(GLOBAL_GET_CACHED(int, "rendering/gpu_driven/occlusion_footprint_texels"), 2, 16);
}

RID RenderForwardClustered::_mm_cull_occlusion_set(RID p_pyramid, RID p_uniform_buffer) {
	MultiMeshCull &c = mm_cull;
	RID texture = p_pyramid;
	if (texture.is_null()) {
		texture = RendererRD::TextureStorage::get_singleton()->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
	}
	LocalVector<RD::Uniform> uniforms;
	RD::Uniform t;
	t.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
	t.binding = 0;
	t.append_id(texture);
	uniforms.push_back(t);
	RD::Uniform b;
	b.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
	b.binding = 1;
	b.append_id(p_uniform_buffer.is_valid() ? p_uniform_buffer : c.occlusion_buffer);
	uniforms.push_back(b);
	return UniformSetCacheRD::get_singleton()->get_cache_vec(c.shader.version_get_shader(c.shader_version, 0), 2, uniforms);
}

void RenderForwardClustered::request_depth_pyramid() {
	mm_cull.depth_pyramid_requested = RSG::rasterizer->get_frame_number();
}

RenderForwardClustered::DepthPyramid RenderForwardClustered::get_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers) const {
	const DepthPyramid *dp = p_render_buffers.is_valid() ? mm_cull.depth_pyramids.getptr(p_render_buffers->get_instance_id()) : nullptr;
	if (!dp || !p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("mm_depth_pyramid")) || p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("mm_depth_pyramid")) != dp->texture) {
		return DepthPyramid(); // never built, or the render buffers were remade since
	}
	return *dp;
}

RID RenderForwardClustered::_depth_pyramid_update(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, bool p_have_depth, bool p_force) {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const ObjectID owner = p_render_buffers.is_valid() ? p_render_buffers->get_instance_id() : ObjectID();
	const DepthPyramid *built = c.depth_pyramids.getptr(owner);
	if (built && built->frame == frame && !p_force) {
		// Already built this frame; another viewport may have used the UBO since.
		float occlusion_data[20] = {};
		RendererRD::MaterialStorage::store_camera(built->view_projection, occlusion_data);
		occlusion_data[16] = built->screen_texels.x;
		occlusion_data[17] = built->screen_texels.y;
		occlusion_data[18] = built->levels;
		occlusion_data[19] = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/occlusion_culling") ? _mm_cull_footprint_texels() : 0.0;
		rd->buffer_update(c.occlusion_buffer, 0, sizeof(occlusion_data), occlusion_data);
		return built->texture;
	}
	// The pyramid of the prepass's depth (internal resolution), farthest depth per texel.
	RID pyramid;
	float occlusion_data[20] = {};
	// A partial render region leaves the depth outside it stale: a pyramid of it could hide what straddles the edge.
	// Dynamic resolution's region (the render size's part at the origin) is the whole frame: the pyramid covers it.
	const bool full_region = p_render_buffers.is_valid() && _region_is_rendered_part(p_render_data, p_render_buffers);
	// Built for the GPU-driven culling, or for the mesh shading path's occlusion alone (its UBO then says disabled).
	const bool mm_occlusion = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/occlusion_culling");
	if (p_have_depth && full_region && p_render_data->scene_data->view_count == 1 && (mm_occlusion || mesh_hiz.want_pyramid)) {
		const Size2i internal_size = p_render_buffers->get_internal_size();
		// The depth the frame drew: the render size's part with dynamic resolution (texels past it hold 0, nothing
		// occludes there, depth_pyramid.glsl), else the whole buffer.
		const Size2i depth_size = p_render_data->render_region != Rect2i() ? p_render_data->render_region.size : internal_size;
		// Power-of-two level 0 so the render buffers' halving (rounded down) halves every level exactly
		// (depth_pyramid.glsl). In a non-square pyramid the short axis stops at 1 and repeats. Sized from the internal
		// size so a render size change keeps the texture.
		const Size2i size0 = Size2i(Math::next_power_of_2(uint32_t(MAX((internal_size.x + 1) / 2, 1))), Math::next_power_of_2(uint32_t(MAX((internal_size.y + 1) / 2, 1))));
		const uint32_t levels = Image::get_image_required_mipmaps(size0.x, size0.y, Image::FORMAT_RF) + 1;
		static const StringName name = SNAME("mm_depth_pyramid");
		if (p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, name) && p_render_buffers->get_texture_slice_size(RB_SCOPE_FORWARD_CLUSTERED, name, 0) != size0) {
			p_render_buffers->clear_context(RB_SCOPE_FORWARD_CLUSTERED); // Not expected: render buffers are remade on resize.
		}
		if (!p_render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, name)) {
			p_render_buffers->create_texture(RB_SCOPE_FORWARD_CLUSTERED, name, RD::DATA_FORMAT_R32_SFLOAT, RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT, RD::TEXTURE_SAMPLES_1, size0, 1, levels);
		}
		pyramid = p_render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, name);
		const RID depth = p_render_buffers->get_depth_texture();

		RENDER_TIMESTAMP("Depth Pyramid");
		rd->draw_command_begin_label("Depth Pyramid");
		RD::ComputeListID list = rd->compute_list_begin();
		Size2i source_size = depth_size;
		for (uint32_t level = 0; level < levels; level++) {
			const Size2i dest_size = p_render_buffers->get_texture_slice_size(RB_SCOPE_FORWARD_CLUSTERED, name, level);
			LocalVector<RD::Uniform> uniforms;
			RD::Uniform src;
			src.binding = 0;
			if (level == 0) {
				src.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
				src.append_id(depth);
			} else {
				src.uniform_type = RD::UNIFORM_TYPE_IMAGE;
				src.append_id(p_render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, name, 0, level - 1));
			}
			uniforms.push_back(src);
			RD::Uniform dst;
			dst.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			dst.binding = 1;
			dst.append_id(p_render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, name, 0, level));
			uniforms.push_back(dst);
			const RID shader = c.pyramid_shader.version_get_shader(c.pyramid_shader_version, level == 0 ? 0 : 1);
			rd->compute_list_bind_compute_pipeline(list, level == 0 ? c.pipeline_pyramid_from_depth : c.pipeline_pyramid_from_level);
			rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shader, 0, uniforms), 0);
			int32_t push[4] = { source_size.x, source_size.y, dest_size.x, dest_size.y };
			rd->compute_list_set_push_constant(list, push, sizeof(push));
			rd->compute_list_dispatch_threads(list, dest_size.x, dest_size.y, 1);
			rd->compute_list_add_barrier(list);
			source_size = dest_size;
		}
		rd->compute_list_end();
		rd->draw_command_end_label();

		// The prepass's own view projection (RenderSceneDataRD::update_ubo()), so clip z / w is the depth it wrote.
		const RenderSceneDataRD *sd = p_render_data->scene_data;
		Projection correction;
		correction.set_depth_correction(sd->flip_y);
		correction.add_jitter_offset(sd->taa_jitter);
		const Projection view_projection = correction * sd->cam_projection * Projection(sd->cam_transform.affine_inverse());
		RendererRD::MaterialStorage::store_camera(view_projection, occlusion_data);
		occlusion_data[16] = depth_size.x * 0.5;
		occlusion_data[17] = depth_size.y * 0.5;
		occlusion_data[18] = levels;
		occlusion_data[19] = mm_occlusion ? _mm_cull_footprint_texels() : 0.0;
	}
	rd->buffer_update(c.occlusion_buffer, 0, sizeof(occlusion_data), occlusion_data);
	if (pyramid.is_valid()) {
		DepthPyramid &dp = c.depth_pyramids[owner];
		dp.texture = pyramid;
		dp.size = p_render_buffers->get_texture_slice_size(RB_SCOPE_FORWARD_CLUSTERED, SNAME("mm_depth_pyramid"), 0);
		dp.screen_texels = Vector2(occlusion_data[16], occlusion_data[17]);
		dp.internal_size = p_render_buffers->get_internal_size();
		dp.levels = occlusion_data[18];
		const RenderSceneDataRD *sd = p_render_data->scene_data;
		Projection correction;
		correction.set_depth_correction(sd->flip_y);
		correction.add_jitter_offset(sd->taa_jitter);
		dp.view_projection = correction * sd->cam_projection * Projection(sd->cam_transform.affine_inverse());
		dp.frame = frame;
		dp.uniform_buffer = c.occlusion_buffer;
		// Forget render buffers that stopped drawing (freed viewports).
		LocalVector<ObjectID> stale;
		for (const KeyValue<ObjectID, DepthPyramid> &E : c.depth_pyramids) {
			if (E.value.frame + 600 < frame) {
				stale.push_back(E.key);
			}
		}
		for (const ObjectID &id : stale) {
			c.depth_pyramids.erase(id);
		}
	}
	return pyramid;
}

void RenderForwardClustered::_mm_cull_dispatch_occlusion(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, bool p_have_depth, bool p_before_normals) {
	MultiMeshCull &c = mm_cull;
	const bool recull_jobs = c.recull_job_end > c.recull_job_begin || c.recull_cluster_end > c.recull_cluster_begin;
	// The normals drawn after the depth take the opaque list alone; the colour pass culls again, by the marks they leave.
	if (p_before_normals && !recull_jobs) {
		return;
	}
	const bool requested = c.depth_pyramid_requested == RSG::rasterizer->get_frame_number() || mesh_hiz.want_pyramid; // For its own test and the next prepass.
	if (!c.occlusion_pending && !recull_jobs && !requested) {
		return;
	}
	const RID pyramid = _depth_pyramid_update(p_render_data, p_render_buffers, p_have_depth);
	if (!c.occlusion_pending && !recull_jobs) {
		return;
	}
	RD *rd = RD::get_singleton();

	// The opaque list's jobs again, against the pyramid, for the colour pass: only with a pyramid (else the prepass's
	// results stand). Their counts start over; the prepass has drawn from them already.
	// After a two-phase prepass the re-cull must run: phase 2 left the opaque cluster jobs' commands on its own pairs.
	const bool recull = recull_jobs && pyramid.is_valid() && (GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/color_pass_occlusion") || c.two_phase_ran);
	ERR_FAIL_COND_MSG(c.two_phase_ran && recull_jobs && !recull, "Two-phase prepass without the colour pass's re-cull.");
	if (p_before_normals && !recull) {
		return; // The prepass's lists stand.
	}
	// What the prepass drew is read before the first of the two starts its counts over, what the marks took off after the
	// second has.
	const bool prepass_counts = !c.normals_reculled;
	if (p_before_normals) {
		c.normals_reculled = true;
	} else {
		c.occlusion_pending = false;
	}
	uint32_t tally = 0; // Only for the PERF_FEATURES line.
	if (recull) {
		if (prepass_counts) {
			_compute_raster_tally_read_back(true);
			c.perf_reculled = c.jobs_dispatched > 0;
			c.perf_tally = c.perf_counted && c.jobs_dispatched > 0 && perf_feature_take_readback(PERF_READBACK_PREPASS);
			if (c.perf_tally) {
				rd->buffer_get_data_async(c.counter_buffer, callable_mp_static(&RenderForwardClustered::_mm_cull_prepass_read), 0, c.jobs_dispatched * MM_CULL_MAX_BANDS * sizeof(uint32_t));
			}
		}
		if (c.perf_tally && !p_before_normals) {
			tally = c.job_capacity * MM_CULL_MAX_BANDS + 1;
			rd->buffer_clear(c.counter_buffer, (tally - 1) * sizeof(uint32_t), 2 * sizeof(uint32_t));
		}
		if (prepass_counts && _mm_cull_stats_enabled() && c.jobs_dispatched > 0) {
			// BERLENGA_MM_CULL_STATS=1: what the prepass drew (both phases), before the counts start over.
			const uint32_t bytes = c.jobs_dispatched * MM_CULL_MAX_BANDS * sizeof(uint32_t);
			if (c.stat_prepass_counters.is_valid() && c.stat_prepass_bytes < bytes) {
				rd->free_rid(c.stat_prepass_counters);
				c.stat_prepass_counters = RID();
			}
			if (c.stat_prepass_counters.is_null()) {
				c.stat_prepass_bytes = c.job_capacity * MM_CULL_MAX_BANDS * sizeof(uint32_t);
				c.stat_prepass_counters = rd->storage_buffer_create(c.stat_prepass_bytes);
			}
			rd->buffer_copy(c.counter_buffer, c.stat_prepass_counters, 0, 0, bytes);
			c.stat_prepass_jobs = c.jobs_dispatched;
		}
		if (c.recull_job_end > c.recull_job_begin) {
			rd->buffer_clear(c.counter_buffer, c.recull_job_begin * MM_CULL_MAX_BANDS * sizeof(uint32_t), (c.recull_job_end - c.recull_job_begin) * MM_CULL_MAX_BANDS * sizeof(uint32_t));
		}
		if (c.recull_cluster_end > c.recull_cluster_begin) {
			rd->buffer_clear(c.cluster_count_buffer, c.recull_cluster_begin * sizeof(uint32_t), (c.recull_cluster_end - c.recull_cluster_begin) * sizeof(uint32_t));
			const MultiMeshCull::ClusterJob &last = c.cluster_jobs[c.recull_cluster_end - 1];
			const uint32_t from = c.cluster_jobs[c.recull_cluster_begin].counters;
			const uint32_t to = last.counters + last.cluster_count;
			rd->buffer_clear(c.cluster_count_buffer, from * sizeof(uint32_t), (to - from) * sizeof(uint32_t));
		}
	}

	MultiMeshCull::CullRun cull_run;
	{
		LocalVector<uint32_t> run_jobs;
		for (uint32_t i = 0; i < c.jobs_dispatched; i++) {
			// Not again where the visibility resolve shades all it drew.
			if ((!p_before_normals && (c.jobs[i].flags & 1)) || (recull && (c.jobs[i].flags & 8) && !(i < c.job_resolved.size() && c.job_resolved[i] == 1))) {
				run_jobs.push_back(i);
			}
		}
		_mm_cull_run_prepare(run_jobs, cull_run);
	}
	MultiMeshCull::ClusterRun cluster_run;
	_mm_cluster_prepare(0, true, recull ? 1 : 0, cluster_run, p_before_normals);
	if (!c.part_jobs.is_empty()) {
		if (prepass_counts && _mm_cull_stats_enabled()) {
			const uint32_t bytes = (MultiMeshCull::PART_HEADER_UINTS + 2 * c.part_range_commands * MultiMeshCull::PART_RANGE_UINTS) * sizeof(uint32_t);
			if (c.stat_part_ranges.is_valid() && c.stat_part_bytes != bytes) {
				rd->free_rid(c.stat_part_ranges);
				c.stat_part_ranges = RID();
			}
			if (c.stat_part_ranges.is_null()) {
				c.stat_part_bytes = bytes;
				c.stat_part_ranges = rd->storage_buffer_create(bytes);
			}
			rd->buffer_copy(c.part_range_buffer, c.stat_part_ranges, 0, 0, bytes);
		}
		if (prepass_counts && c.perf_counted && perf_feature_take_readback(PERF_READBACK_PARTS)) {
			rd->buffer_get_data_async(c.part_range_buffer, callable_mp_static(&RenderForwardClustered::_mm_cull_parts_read), 0, MultiMeshCull::PART_HEADER_UINTS * sizeof(uint32_t));
		}
		_mm_parts_reset(); // The prepass has drawn from its lists.
	}
	RENDER_TIMESTAMP("MultiMesh Occlusion Cull");
	rd->draw_command_begin_label("MultiMesh Occlusion Cull");
	RD::ComputeListID list = rd->compute_list_begin();
	_mm_cull_run_dispatch(list, cull_run, recull ? 1u : 0u, c.marks_written ? 1u : 0u, _mm_cull_occlusion_set(pyramid), tally);
	rd->compute_list_add_barrier(list);
	_mm_cluster_dispatch(list, cluster_run, _mm_cull_occlusion_set(pyramid), recull ? 1u : 0u);
	_mm_parts_dispatch(list, 0, c.commands_dispatched, recull ? 1u : 0u, true, _mm_cull_occlusion_set(pyramid));
	// Every command again: those of the occlusion jobs now have their counts.
	rd->compute_list_bind_compute_pipeline(list, c.pipeline_fill);
	rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
	uint32_t push[8] = { 0, c.commands_dispatched, 0, 0, 0, 0, 0, 0 };
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch_threads(list, MAX(c.commands_dispatched, 1u), 1, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();
	if (tally != 0) {
		rd->buffer_get_data_async(c.counter_buffer, callable_mp_static(&RenderForwardClustered::_mm_cull_tally_read), (tally - 1) * sizeof(uint32_t), 2 * sizeof(uint32_t));
	}
}

void RenderForwardClustered::_mm_cull_dispatch_phase_two(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers) {
	MultiMeshCull &c = mm_cull;
	RD *rd = RD::get_singleton();
	// This frame's pyramid from phase 1's depth (without one, the UBO says disabled and phase 2 draws every rejected
	// record and pair: the depth stays exact either way).
	const RID pyramid = _depth_pyramid_update(p_render_data, p_render_buffers, true, true);

	// Phase 2 appends after phase 1's records: keep phase 1's counts, for its commands' first instance.
	if (c.jobs_dispatched > 0) {
		rd->buffer_copy(c.counter_buffer, c.counter_snapshot_buffer, 0, 0, c.jobs_dispatched * MM_CULL_MAX_BANDS * sizeof(uint32_t));
	}
	// The opaque cluster jobs' counts and commands start over (phase 1 has drawn from them).
	if (c.recull_cluster_end > c.recull_cluster_begin) {
		rd->buffer_clear(c.cluster_count_buffer, c.recull_cluster_begin * sizeof(uint32_t), (c.recull_cluster_end - c.recull_cluster_begin) * sizeof(uint32_t));
		const MultiMeshCull::ClusterJob &last = c.cluster_jobs[c.recull_cluster_end - 1];
		const uint32_t from = c.cluster_jobs[c.recull_cluster_begin].counters;
		const uint32_t to = last.counters + last.cluster_count;
		rd->buffer_clear(c.cluster_count_buffer, from * sizeof(uint32_t), (to - from) * sizeof(uint32_t));
	}

	MultiMeshCull::CullRun cull_run;
	{
		LocalVector<uint32_t> run_jobs;
		for (uint32_t i = c.recull_job_begin; i < c.recull_job_end && i < c.jobs_dispatched; i++) {
			if ((c.jobs[i].flags & 8) && c.jobs[i].reject_offset != 0xFFFFFFFF) {
				run_jobs.push_back(i);
			}
		}
		_mm_cull_run_prepare(run_jobs, cull_run);
	}
	MultiMeshCull::ClusterRun cluster_run;
	_mm_cluster_prepare(0, true, 2, cluster_run);
	RENDER_TIMESTAMP("MultiMesh Cull (Prepass Phase 2)");
	rd->draw_command_begin_label("MultiMesh Cull (Prepass Phase 2)");
	const RID set2 = _mm_cull_occlusion_set(pyramid);
	RD::ComputeListID list = rd->compute_list_begin();
	_mm_cull_run_dispatch(list, cull_run, 2, 0, set2); // RUN_PHASE_2: the records phase 1 listed
	rd->compute_list_add_barrier(list);
	_mm_cluster_dispatch(list, cluster_run, set2, 2);
	_mm_parts_dispatch(list, 0, c.commands_dispatched, 2, true, set2);
	rd->compute_list_add_barrier(list);
	// Phase 2's copies of the commands: the records appended after phase 1's.
	rd->compute_list_bind_compute_pipeline(list, c.pipeline_fill);
	rd->compute_list_bind_uniform_set(list, c.frame_set, 0);
	uint32_t push[8] = { 0, c.commands_dispatched, 2, c.command_capacity, 0, 0, 0, 0 };
	rd->compute_list_set_push_constant(list, push, sizeof(push));
	rd->compute_list_dispatch_threads(list, MAX(c.commands_dispatched, 1u), 1, 1);
	rd->compute_list_end();
	rd->draw_command_end_label();
}

bool RenderForwardClustered::shadow_receiver_masks_used(const Ref<RenderSceneBuffers> &p_render_buffers) const {
	const Ref<RenderSceneBuffersRD> rb = p_render_buffers;
	return rb.is_valid() && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_receiver_mask");
}

void RenderForwardClustered::_mm_receiver_masks_build(const RenderDataRD *p_render_data) {
	MultiMeshCull &c = mm_cull;
	c.receiver_mask_owner.clear();
	c.view_receiver_mask = 0xFFFFFFFF;
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	if (!shadow_receiver_masks_used(rb) || p_render_data->reflection_probe.is_valid() || p_render_data->scene_data->view_count != 1) {
		return;
	}
	// The prepass's depth must be whole and this frame's: as for the pyramid (built from it this frame).
	const DepthPyramid pyramid = get_depth_pyramid(rb);
	if (pyramid.texture.is_null() || pyramid.frame != RSG::rasterizer->get_frame_number()) {
		return;
	}
	// Volumetric fog reads the cascades in the air in front of the depth: the froxels the screen reads mark the masks
	// too (MODE_FOG). Only for a perspective camera; otherwise no masks with fog.
	const RenderSceneDataRD *sd = p_render_data->scene_data;
	const bool fog = is_environment(p_render_data->environment) && environment_get_volumetric_fog_enabled(p_render_data->environment);
	if (fog && sd->cam_projection.is_orthogonal()) {
		return;
	}
	Vector3i fog_size;
	if (fog) {
		// As _update_volumetric_fog() sizes the fog's volume.
		const Size2i rb_size = rb->get_internal_size();
		const float ratio = float(rb_size.x) / float((rb_size.x + rb_size.y) / 2);
		fog_size = Vector3i(int32_t(float(get_volumetric_fog_size()) * ratio), int32_t(float(get_volumetric_fog_size()) / ratio), get_volumetric_fog_depth());
		if (fog_size.x <= 0 || fog_size.y <= 0 || fog_size.z <= 0) {
			return;
		}
	}
	// Transmittance (SSS_TRANSMITTANCE_DEPTH) reads the distance to the nearest caster at the surface's shadow texel,
	// even one behind the surface (scene_forward_lights_inc.glsl's SSS() takes its abs()): with such a material in
	// view, the surfaces seen receive that far behind them (transmittance_reach, where the profile has faded out).
	float transmittance_reach = 0.0f;
	for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_OPAQUE].elements) {
		if (surf->shader && surf->shader->uses_transmittance) {
			transmittance_reach = GLOBAL_GET_CACHED(float, "rendering/lights_and_shadows/directional_shadow/cull_hidden_casters_transmittance_reach");
			break;
		}
	}
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	float masks[MultiMeshCull::RECEIVER_MASK_MAX][20] = {};
	for (int i = 0; i < p_render_data->render_shadow_count && c.receiver_mask_owner.size() < MultiMeshCull::RECEIVER_MASK_MAX; i++) {
		const RenderShadowData &rsd = p_render_data->render_shadows[i];
		if (!rsd.receiver_masked || light_storage->light_get_type(light_storage->light_instance_get_base_light(rsd.light)) != RSE::LIGHT_DIRECTIONAL) {
			continue;
		}
		const Projection projection = light_storage->light_instance_get_shadow_camera(rsd.light, rsd.pass);
		const Transform3D to_light = light_storage->light_instance_get_shadow_transform(rsd.light, rsd.pass).affine_inverse();
		float *m = masks[c.receiver_mask_owner.size()];
		for (int r = 0; r < 3; r++) {
			m[r * 4 + 0] = to_light.basis.rows[r].x;
			m[r * 4 + 1] = to_light.basis.rows[r].y;
			m[r * 4 + 2] = to_light.basis.rows[r].z;
			m[r * 4 + 3] = to_light.origin[r];
		}
		const float half_x = 1.0 / projection.columns[0][0];
		const float half_y = 1.0 / projection.columns[1][1];
		// As RendererSceneCull::_cull_hidden_shadow_casters(): the soft shadows' search and a 64th of the window
		// either way (the filter, the normal offset and the caster's rounding to texels).
		m[12] = half_x;
		m[13] = half_y;
		m[14] = rsd.soft_expand + rsd.receiver_grow + half_x * 2.0 / 64.0;
		m[15] = rsd.soft_expand + rsd.receiver_grow + half_y * 2.0 / 64.0;
		m[16] = rsd.receiver_near;
		m[17] = rsd.receiver_far;
		m[18] = transmittance_reach;
		m[19] = rsd.receiver_move;
		c.receiver_mask_owner.push_back(&rsd);
	}
	if (c.receiver_mask_owner.is_empty()) {
		return;
	}
	// Transparent receivers write no depth: their boxes mark the grids too (more than fit: no masks this frame), cut to
	// the part of the view each cascade serves (shadow_receiver_mask.glsl). Surfaces that take no light or no shadows
	// (unshaded, shadows_disabled: weather and mist overlays) receive nothing.
	LocalVector<float> boxes;
	HashSet<const GeometryInstanceForwardClustered *> seen;
	for (const RenderListType list : { RENDER_LIST_ALPHA, RENDER_LIST_OIT }) {
		for (const GeometryInstanceSurfaceDataCache *surf : render_list[list].elements) {
			if (surf->shader && (surf->shader->unshaded || surf->shader->shadows_disabled)) {
				continue;
			}
			if (seen.has(surf->owner)) {
				continue;
			}
			seen.insert(surf->owner);
			const AABB &box = surf->owner->transformed_aabb;
			const Vector3 centre = box.get_center();
			const Vector3 extent = box.size * 0.5;
			boxes.push_back(centre.x);
			boxes.push_back(centre.y);
			boxes.push_back(centre.z);
			boxes.push_back(0.0);
			boxes.push_back(extent.x);
			boxes.push_back(extent.y);
			boxes.push_back(extent.z);
			boxes.push_back(0.0);
		}
	}
	// With fog, what the camera sees in front of the depth up to the fog's length is marked already (MODE_FOG), the
	// transparent surfaces' visible parts with it: their boxes count only for cascades reaching past it.
	if (fog) {
		float farthest = 0.0f;
		for (uint32_t i = 0; i < c.receiver_mask_owner.size(); i++) {
			farthest = MAX(farthest, static_cast<const RenderShadowData *>(c.receiver_mask_owner[i])->receiver_far);
		}
		if (farthest <= environment_get_volumetric_fog_length(p_render_data->environment)) {
			boxes.clear();
		}
	}
	const uint32_t box_count = boxes.size() / 8;
	if (box_count > MultiMeshCull::RECEIVER_BOX_MAX) {
		c.receiver_mask_owner.clear();
		return;
	}
	RD *rd = RD::get_singleton();
	const uint32_t count = c.receiver_mask_owner.size();
	rd->buffer_update(c.receiver_mask_buffer, 0, count * 80, masks);
	rd->buffer_clear(c.receiver_grid_buffer, 0, count * MultiMeshCull::RECEIVER_GRID * MultiMeshCull::RECEIVER_GRID * sizeof(uint32_t));
	if (box_count > 0) {
		rd->buffer_update(c.receiver_box_buffer, 0, boxes.size() * sizeof(float), boxes.ptr());
	}
	const Size2i size = rb->get_internal_size();
	const uint32_t column_count = fog ? uint32_t(fog_size.x * fog_size.y) : 1;
	if (column_count > c.receiver_column_capacity) {
		rd->free_rid(c.receiver_column_buffer);
		c.receiver_column_capacity = column_count;
		c.receiver_column_buffer = rd->storage_buffer_create(column_count * sizeof(uint32_t));
		rd->set_resource_name(c.receiver_column_buffer, "MM cull receiver columns");
	}
	if (fog) {
		rd->buffer_clear(c.receiver_column_buffer, 0, column_count * sizeof(uint32_t));
	}
	float camera[48] = {};
	RendererRD::MaterialStorage::store_camera(pyramid.view_projection.inverse(), camera);
	const Vector3 forward = -sd->cam_transform.basis.get_column(2).normalized();
	camera[16] = sd->cam_transform.origin.x;
	camera[17] = sd->cam_transform.origin.y;
	camera[18] = sd->cam_transform.origin.z;
	camera[20] = forward.x;
	camera[21] = forward.y;
	camera[22] = forward.z;
	const int32_t ints[4] = { size.x, size.y, int32_t(count), int32_t(box_count) };
	memcpy(camera + 24, ints, sizeof(ints));
	{
		// The camera's axes, and the frustum's slopes (with an off-centre projection's shift) for cutting boxes to it.
		const Vector3 right = sd->cam_transform.basis.get_column(0).normalized();
		const Vector3 up = sd->cam_transform.basis.get_column(1).normalized();
		const Projection &p = sd->cam_projection;
		camera[28] = right.x;
		camera[29] = right.y;
		camera[30] = right.z;
		camera[31] = p.is_orthogonal() ? -1.0f : float((1.0 + Math::abs(p.columns[2][0])) / p.columns[0][0]);
		camera[32] = up.x;
		camera[33] = up.y;
		camera[34] = up.z;
		camera[35] = p.is_orthogonal() ? -1.0f : float((1.0 + Math::abs(p.columns[2][1])) / p.columns[1][1]);
	}
	if (fog) {
		// The fog's frustum, as RendererRD::Fog::volumetric_fog_update() makes it.
		const Projection &projection = sd->cam_projection;
		const float fog_length = environment_get_volumetric_fog_length(p_render_data->environment);
		const Vector2 near_size = projection.get_viewport_half_extents();
		const Vector2 far_size = projection.get_far_plane_half_extents();
		const float z_near = projection.get_z_near();
		const float z_far = projection.get_z_far();
		const Vector2 fog_far_size = near_size.lerp(far_size, (fog_length - z_near) / (z_far - z_near));
		const Vector2 fog_near_size = near_size.maxf(0.001);
		camera[36] = fog_near_size.x;
		camera[37] = fog_near_size.y;
		camera[38] = fog_far_size.x;
		camera[39] = fog_far_size.y;
		camera[40] = fog_length;
		camera[41] = environment_get_volumetric_fog_detail_spread(p_render_data->environment);
		// Columns either way the screen reads: the bicubic or jittered sampling (2), the fog's blur across (3 more).
		camera[42] = 2.0f + (get_volumetric_fog_filter_active() ? 3.0f : 0.0f);
		camera[43] = 2.0f; // slices past the depth: the linear filter and the jitter in depth
		const int32_t fog_ints[4] = { fog_size.x, fog_size.y, fog_size.z, 1 };
		memcpy(camera + 44, fog_ints, sizeof(fog_ints));
	}
	rd->buffer_update(c.receiver_camera_buffer, 0, sizeof(camera), camera);

	RENDER_TIMESTAMP("Shadow Receiver Masks");
	rd->draw_command_begin_label("Shadow Receiver Masks");
	RD::ComputeListID list = rd->compute_list_begin();
	for (int mode = 0; mode < 3; mode++) {
		if ((mode == 1 && box_count == 0) || (mode == 2 && !fog)) {
			continue;
		}
		LocalVector<RD::Uniform> uniforms;
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, c.receiver_mask_buffer));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, c.receiver_grid_buffer));
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 2, c.receiver_camera_buffer));
		if (mode == 0) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 3, rb->get_depth_texture()));
		} else if (mode == 1) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, c.receiver_box_buffer));
		}
		uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 4, c.receiver_column_buffer));
		const RID shader = c.receiver_shader.version_get_shader(c.receiver_shader_version, mode);
		rd->compute_list_bind_compute_pipeline(list, mode == 0 ? c.pipeline_receiver_depth : (mode == 1 ? c.pipeline_receiver_boxes : c.pipeline_receiver_fog));
		rd->compute_list_bind_uniform_set(list, UniformSetCacheRD::get_singleton()->get_cache_vec(shader, 0, uniforms), 0);
		if (mode == 0) {
			rd->compute_list_dispatch_threads(list, size.x, size.y, 1);
		} else if (mode == 1) {
			rd->compute_list_dispatch_threads(list, MultiMeshCull::RECEIVER_GRID, MultiMeshCull::RECEIVER_GRID, box_count * count);
		} else {
			rd->compute_list_add_barrier(list); // the columns, from the depth pass
			rd->compute_list_dispatch_threads(list, fog_size.x, fog_size.y, fog_size.z);
		}
	}
	rd->compute_list_end();
	rd->draw_command_end_label();
}

RID RenderForwardClustered::_mm_cull_list_buffer() const {
	return mm_cull.list_buffer.is_valid() ? mm_cull.list_buffer : RendererRD::MeshStorage::get_singleton()->get_instance_state_dummy_buffer();
}

uint32_t RenderForwardClustered::_mm_cull_job_views_add(const MultiMeshCull::JobView *p_views, uint32_t p_count) {
	// The views of one multi-view job, consecutive; the job's views field = the returned value. 0 when they do not fit
	// this frame's buffer (grown for the next frame): the caller then makes a job per view.
	MultiMeshCull &c = mm_cull;
	ERR_FAIL_COND_V(p_count < 2 || p_count > MM_CULL_MAX_JOB_VIEWS, 0);
	const uint32_t first = c.job_views.size();
	c.job_view_needed = uint32_t(MIN(MAX(uint64_t(c.job_view_needed), first + c.job_view_spill + p_count), uint64_t(UINT32_MAX)));
	if (first + p_count > c.job_view_capacity || c.job_view_buffer.is_null()) {
		c.job_view_spill += p_count;
		return 0;
	}
	for (uint32_t i = 0; i < p_count; i++) {
		c.job_views.push_back(p_views[i]);
	}
	return first | (p_count << 24);
}

// Dynamic resolution (docs/ideas/dynamic-resolution.md): a frame that uses a feature that reads or writes the whole
// internal size (screen and depth textures read by transparent shaders, compositor effects, MSAA, several views, and
// the caller's own, p_reason) is given the whole size at once, and the controller holds it there while the feature is
// in use. Call every frame after the render lists are filled, before the render size is read.
// True when the passes' region covers all the frame draws: no region, the whole buffers, or dynamic resolution's region
// (the render size's part at the origin, docs/ideas/dynamic-resolution.md), whose outside the frame never shows.
bool RenderForwardClustered::_region_is_rendered_part(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers) {
	const Rect2i region = p_render_data->render_region;
	return region == Rect2i() || region == Rect2i(Point2i(), p_render_buffers->get_internal_size()) || region == Rect2i(Point2i(), p_render_buffers->get_render_size());
}

void RenderForwardClustered::_dynamic_render_size_hold(Ref<RenderSceneBuffersRD> p_render_buffers, const RenderDataRD *p_render_data, const char *p_reason, bool p_screen_reads_scaled) {
	// The transparent pass is what reads the screen and depth textures.
	bool alpha_reads_screen = false;
	bool alpha_reads_depth = false;
	for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
		alpha_reads_screen = alpha_reads_screen || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE);
		alpha_reads_depth = alpha_reads_depth || (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_DEPTH_TEXTURE);
	}
	const char *reason = nullptr;
	if (p_render_buffers->get_view_count() != 1) {
		reason = "several views";
	} else if (p_render_buffers->get_msaa_3d() != RSE::VIEWPORT_MSAA_DISABLED) {
		reason = "MSAA";
	} else if (alpha_reads_screen && !p_screen_reads_scaled) {
		reason = "a transparent shader reads the screen texture";
	} else if (alpha_reads_depth && !p_screen_reads_scaled) {
		reason = "a transparent shader reads the depth texture";
	} else if (p_render_buffers->get_depth_reconstruct_requested()) {
		reason = "depth reconstruction";
	} else if (RSG::camera_attributes->camera_attributes_uses_dof(p_render_data->camera_attributes) && !p_render_buffers->has_upscaled_texture()) {
		// Past a temporal upscaler the blur runs on the upscaled colour, reading the depth's rendered part
		// (BokehBuffers::depth_uv_scale); without one it would blur the internal colour's stale outside.
		reason = "depth of field without an upscaler";
	}
	if (!reason && _compositor_effects_hold_render_size(p_render_data)) {
		reason = "a compositor effect without supports_dynamic_resolution";
	}
	if (!reason) {
		reason = p_reason;
	}
	static const char *last_reason = nullptr;
	// Said once per reason whenever dynamic resolution is on, not only after a scale change: a feature that holds the
	// frame from its first frame otherwise left no line at all (22 Dec valley A/B: no DYNRES line, scale never moved).
	const bool dynres_on = GLOBAL_GET_CACHED(bool, "rendering/scaling_3d/dynamic_resolution") || p_render_buffers->get_render_size() != p_render_buffers->get_internal_size();
	if (reason && reason != last_reason && dynres_on) {
		print_line(vformat("DYNRES held at the internal size: %s (docs/ideas/dynamic-resolution.md).", reason));
	}
	last_reason = reason;
	p_render_buffers->set_dynamic_render_size_blocked(reason != nullptr);
}

// Textures the transparent surfaces read, drawn when this view sees them: called before the transparent pass, raster or
// after the trace. Several views, a probe or no depth to test: what is in the view counts as seen.
void RenderForwardClustered::_process_visible_draws(const RenderDataRD *p_render_data, bool p_test_depth, const Rect2i &p_region) {
	const Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	const RenderSceneDataRD *sd = p_render_data->scene_data;
	const RID depth = p_test_depth && rb->get_view_count() == 1 ? rb->get_depth_texture() : RID();
	visible_draws->process(render_scenario, sd->cam_transform, sd->cam_projection, sd->get_cam_projection(), depth, p_region != Rect2i() ? p_region : Rect2i(Point2i(), rb->get_internal_size()));
}

void RenderForwardClustered::_render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) {
	{
		static const int64_t mesh_stats = OS::get_singleton()->get_environment("BERLENGA_MESH_STATS").to_int(); // Frames between lines.
		static uint64_t mesh_stats_frame = 0;
		if (mesh_stats > 0 && RSG::rasterizer->get_frame_number() >= mesh_stats_frame + uint64_t(mesh_stats)) {
			mesh_stats_frame = RSG::rasterizer->get_frame_number();
			const uint64_t groups = mesh_stat_take(mesh_stat_groups);
			const uint64_t pairs = mesh_stat_take(mesh_stat_pairs);
			const uint64_t groups_per_copy = mesh_stat_take(mesh_stat_groups_per_copy);
			print_line(vformat("MESH_STATS draws=%d task_groups=%d meshlet_pairs=%d lane_use=%.3f per_copy_groups=%d per_copy_lane_use=%.3f vertex_path_uncullable=%d", mesh_stat_take(mesh_stat_draws), groups, pairs, groups ? double(pairs) / double(groups * 32) : 0.0, groups_per_copy, groups_per_copy ? double(pairs) / double(groups_per_copy * 32) : 0.0, mesh_stat_take(mesh_stat_uncullable)));
			if (page_raster) {
				const RendererRD::GeometryPageRaster::Stats &ps = page_raster->get_last_stats();
				print_line(vformat("PAGE_RASTER_STATS page_draws=%d jobs=%d rows=%d spilled=%d requests=%d touches=%d multimesh_jobs=%d copies=%d overflows=%d cut_mismatches=%d released_skips=%d", mesh_stat_take(mesh_stat_page_draws), ps.jobs, ps.rows, ps.spilled, ps.requests, ps.touches, ps.multimesh_jobs, ps.copies, ps.overflows, ps.cut_mismatches, mesh_stat_take(mesh_stat_released_skips)));
			}
		}
	}
	scene_state.used_uniform_buffer_count = 0;
	// Page feedback: last frame's requests go back to the CPU, this frame writes a cleared buffer (once a frame).
	page_feedback.begin_scene(RD::get_singleton()->get_frames_drawn());

	_update_instance_states(p_render_data);
	_mm_cull_begin(p_render_data);

	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	ERR_FAIL_NULL(p_render_data);

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());
	Ref<RenderBufferDataForwardClustered> rb_data;
	if (rb->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
		// Our forward clustered custom data buffer will only be available when we're rendering our normal view.
		// This will not be available when rendering reflection probes.
		rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	}
	bool is_reflection_probe = p_render_data->reflection_probe.is_valid();

	static const int texture_multisamples[RSE::VIEWPORT_MSAA_MAX] = { 1, 2, 4, 8 };

	//first of all, make a new render pass
	//fill up ubo

	RENDER_TIMESTAMP("Prepare 3D Scene");

	// get info about our rendering effects
	bool ce_needs_motion_vectors = _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_MOTION_VECTORS);
	bool ce_needs_normal_roughness = _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_ROUGHNESS);
	bool ce_needs_separate_specular = _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_SEPARATE_SPECULAR);

	// sdfgi first
	_update_sdfgi(p_render_data);

	// assign render indices to voxel_gi_instances
	for (uint32_t i = 0; i < (uint32_t)p_render_data->voxel_gi_instances->size(); i++) {
		RID voxel_gi_instance = (*p_render_data->voxel_gi_instances)[i];
		gi.voxel_gi_instance_set_render_index(voxel_gi_instance, i);
	}

	// obtain cluster builder
	if (light_storage->owns_reflection_probe_instance(p_render_data->reflection_probe)) {
		current_cluster_builder = light_storage->reflection_probe_instance_get_cluster_builder(p_render_data->reflection_probe, &cluster_builder_shared);

		if (p_render_data->camera_attributes.is_valid()) {
			light_storage->reflection_probe_set_baked_exposure(light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe), RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes));
		}
	} else if (rb_data.is_valid()) {
		current_cluster_builder = rb_data->cluster_builder;

		p_render_data->voxel_gi_count = 0;

		if (rb->has_custom_data(RB_SCOPE_SDFGI)) {
			Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
			if (sdfgi.is_valid()) {
				sdfgi->update_cascades();
				sdfgi->pre_process_gi(p_render_data->scene_data->cam_transform, p_render_data);
				sdfgi->update_light();
			}
		}

		gi.setup_voxel_gi_instances(p_render_data, p_render_data->render_buffers, p_render_data->scene_data->cam_transform, *p_render_data->voxel_gi_instances, p_render_data->voxel_gi_count);
	} else {
		ERR_PRINT("No render buffer nor reflection atlas, bug"); // Should never happen!
		current_cluster_builder = nullptr;
		return; // No point in continuing, we'll just crash.
	}

	ERR_FAIL_NULL(current_cluster_builder);

	p_render_data->cluster_buffer = current_cluster_builder->get_cluster_buffer();
	p_render_data->cluster_size = current_cluster_builder->get_cluster_size();
	p_render_data->cluster_max_elements = current_cluster_builder->get_max_cluster_elements();

	_update_vrs(rb);
	const Size2i vrs_render_size = rb.is_valid() ? rb->get_render_size() : Size2i(); // _dynamic_render_size_hold() may change it below.

	RENDER_TIMESTAMP("Setup 3D Scene");

	bool using_debug_mvs = get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_MOTION_VECTORS;
	bool using_taa = rb->get_use_taa();

	Scale3DMode scale_type = _resolve_scale_3d_mode(rb);

	bool using_upscaling = scale_type != SCALE_3D_NONE;

	// check if we need motion vectors
	bool motion_vectors_required;
	if (using_debug_mvs) {
		motion_vectors_required = true;
	} else if (ce_needs_motion_vectors) {
		motion_vectors_required = true;
	} else if (!is_reflection_probe && using_taa) {
		motion_vectors_required = true;
	} else if (!is_reflection_probe && using_upscaling) {
		motion_vectors_required = true;
	} else {
		motion_vectors_required = false;
	}

	//p_render_data->scene_data->subsurface_scatter_width = subsurface_scatter_size;
	p_render_data->scene_data->calculate_motion_vectors = motion_vectors_required;
	// Stochastic texture filtering needs something to average its choices over frames: TAA or a temporal upscaler
	// (FSR2, MetalFX temporal, DLSS, DLAA). Never in reflection probes, which keep one frame.
	p_render_data->scene_data->stochastic_filtering = !is_reflection_probe && GLOBAL_GET_CACHED(bool, "rendering/textures/stochastic_filtering") && (rb->get_use_taa() || RSE::scaling_3d_mode_type(rb->get_scaling_3d_mode()) == RSE::VIEWPORT_SCALING_3D_TYPE_TEMPORAL);
	if (!is_reflection_probe) {
		perf_feature_set(PERF_STOCHASTIC_FILTERING, p_render_data->scene_data->stochastic_filtering);
	}
	p_render_data->scene_data->directional_light_count = 0;
	p_render_data->scene_data->opaque_prepass_threshold = 0.99f;

	Size2i screen_size;
	RID color_framebuffer;
	RID color_only_framebuffer;
	RID depth_framebuffer;
	RendererRD::MaterialStorage::Samplers samplers;

	PassMode depth_pass_mode = PASS_MODE_DEPTH;
	uint32_t color_pass_flags = 0;
	Vector<Color> depth_pass_clear;
	bool using_separate_specular = false;
	bool using_ssr = false;
	bool using_sdfgi = false;
	bool using_voxelgi = false;
	// The ray-traced GI tier (docs/ideas/raster-selective-rt-tier.md): fills the same GI buffers.
	bool using_rtgi = false;
	bool reverse_cull = p_render_data->scene_data->cam_transform.basis.determinant() < 0;
	bool using_ssil = !is_reflection_probe && p_render_data->environment.is_valid() && environment_get_ssil_enabled(p_render_data->environment);
	bool using_motion_pass = rb_data.is_valid() && using_upscaling;

	if (is_reflection_probe) {
		uint32_t resolution = light_storage->reflection_probe_instance_get_resolution(p_render_data->reflection_probe);
		screen_size.x = resolution;
		screen_size.y = resolution;

		color_framebuffer = light_storage->reflection_probe_instance_get_framebuffer(p_render_data->reflection_probe, p_render_data->reflection_probe_pass);
		color_only_framebuffer = color_framebuffer;
		depth_framebuffer = light_storage->reflection_probe_instance_get_depth_framebuffer(p_render_data->reflection_probe, p_render_data->reflection_probe_pass);

		if (light_storage->reflection_probe_is_interior(light_storage->reflection_probe_instance_get_probe(p_render_data->reflection_probe))) {
			p_render_data->environment = RID(); //no environment on interiors
		}

		reverse_cull = true; // for some reason our views are inverted
		samplers = RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default();

		// Indicate pipelines for reflection probes are required.
		global_pipeline_data_required.use_reflection_probes = true;
	} else {
		screen_size = rb->get_internal_size();

		if (p_render_data->scene_data->calculate_motion_vectors) {
			color_pass_flags |= COLOR_PASS_FLAG_MOTION_VECTORS;
			scene_shader.enable_advanced_shader_group();

			// Indicate pipelines for motion vectors are required.
			global_pipeline_data_required.use_motion_vectors = true;
		}

		if (p_render_data->voxel_gi_instances->size() > 0) {
			using_voxelgi = true;
		}

		if (p_render_data->environment.is_valid()) {
			if (environment_get_sdfgi_enabled(p_render_data->environment) && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_UNSHADED) {
				using_sdfgi = true;
			}
			if (rb_data.is_valid() && get_debug_draw_mode() != RSE::VIEWPORT_DEBUG_DRAW_UNSHADED && _rt_gi_wanted(p_render_data)) {
				using_rtgi = true;
			}
			if (environment_get_ssr_enabled(p_render_data->environment)) {
				if (!p_render_data->transparent_bg) {
					using_ssr = true;
				} else {
					WARN_PRINT_ONCE("Screen-space reflections are not supported in viewports with a transparent background. Disabling SSR in transparent viewport.");
				}
			}
		}

		if (p_render_data->scene_data->view_count > 1) {
			color_pass_flags |= COLOR_PASS_FLAG_MULTIVIEW;
			// Try enabling here in case is_xr_enabled() returns false.
			scene_shader.shader.enable_group(SceneShaderForwardClustered::SHADER_GROUP_MULTIVIEW);

			// Indicate pipelines for multiview are required.
			global_pipeline_data_required.use_multiview = true;
		}

		color_framebuffer = rb_data->get_color_pass_fb(color_pass_flags);
		color_only_framebuffer = rb_data->get_color_only_fb();
		samplers = rb->get_samplers();
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
		if (TextureStreaming::get_singleton()) {
			TextureStreaming::get_singleton()->feedback_report_mipmap_bias(samplers.mipmap_bias);
		} // Feedback reads the mip the sampler reads.
#endif
	}

	p_render_data->scene_data->emissive_exposure_normalization = -1.0;

	RD::get_singleton()->draw_command_begin_label("Render Setup");

	_setup_lightmaps(p_render_data, *p_render_data->lightmaps, p_render_data->scene_data->cam_transform);
	_setup_voxelgis(*p_render_data->voxel_gi_instances);
	uint32_t depth_prepass_uniform_buffer_index = _setup_environment(p_render_data, is_reflection_probe, screen_size, screen_size, p_default_bg_color, false);

	// May have changed due to the above (light buffer enlarged, as an example).
	_update_render_base_uniform_set();

	scene_state.oit_pass_available = rb_data.is_valid() && rb.is_valid() &&
			rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED &&
			p_render_data->scene_data->view_count == 1;

	// Step 3h (docs/ideas/gpu-driven-plants.md; UE's r.VelocityOutputPass 0, HDRP and Bevy likewise): the prepass writes
	// the moving surfaces' motion vectors in a second phase after the still ones, so they shade in the opaque colour pass
	// and there is no motion pass. Single view, no MSAA, no VoxelGI prepass, not MetalFX (its own velocity store).
	scene_state.prepass_motion = using_motion_pass && !is_reflection_probe && scene_shader.depth_prepass_enabled && rb.is_valid() &&
			rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && p_render_data->scene_data->view_count == 1 && !using_voxelgi &&
			scale_type != SCALE_3D_MFX && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/prepass_motion_vectors");
	// Step 3i (UE's r.VelocityOutputPass 1, velocity in the base pass): only worth it with the visible-record filter, by
	// which the colour pass runs vertex() twice for the records that show alone, and the prepass once for all. Not when
	// something before the colour pass reads them (the GI's denoiser, a compositor effect).
	scene_state.color_motion = scene_state.prepass_motion && !using_rtgi && !ce_needs_motion_vectors && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/visible_record_filter") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/color_pass_motion_vectors");
	if (scene_state.prepass_motion) {
		scene_shader.enable_prepass_motion_shader_group();
		global_pipeline_data_required.use_prepass_motion = true;
	}
	scene_state.motion_surfaces[0] = scene_state.motion_surfaces[1] = 0;
	_fill_render_list(RENDER_LIST_OPAQUE, p_render_data, PASS_MODE_COLOR, using_sdfgi, using_sdfgi || using_voxelgi || using_rtgi, using_motion_pass);
	if (perf_render_counted()) {
		perf_feature_set(PERF_MOTION_IN_PREPASS, scene_state.motion_surfaces[0]);
		perf_feature_set(PERF_MOTION_IN_COLOR, scene_state.motion_surfaces[1]);
		if (perf_feature_take_readback(PERF_READBACK_MOTION)) {
			int64_t copies = 0;
			int64_t one_call = 0;
			for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_OPAQUE].elements) {
				if (surf->shader && surf->shader->uses_vertex && (surf->color_motion || surf->prepass_motion) && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH) {
					const int64_t count = RendererRD::MeshStorage::get_singleton()->multimesh_get_instances_to_draw(surf->owner->data->base);
					copies += count;
					one_call += _visibility_resolve_one_call(surf, surf->shader) ? count : 0;
				}
			}
			perf_feature_set(PERF_MOTION_COPIES, copies);
			perf_feature_set(PERF_MOTION_COPIES_ONE_CALL, one_call);
		}
	}
	render_list[RENDER_LIST_OPAQUE].sort_by_key();
	render_list[RENDER_LIST_MOTION].sort_by_key();
	render_list[RENDER_LIST_ALPHA].sort_by_reverse_depth_and_priority();
	// The OIT list is deliberately unsorted (order-independent).

	if (render_list[RENDER_LIST_OIT].elements.size() > 0) {
		scene_shader.enable_oit_shader_group();
	}

	int *render_info = p_render_data->render_info ? p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE] : (int *)nullptr;
	if (p_render_data->scene_data->view_count == 1) {
		_mm_cull_set_view(p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, false, p_render_data->scene_data);
		if (page_raster && p_render_data->render_buffers.is_valid()) {
			_pages_set_view(p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, float(p_render_data->render_buffers->get_internal_size().y), p_render_data->scene_data->z_near, p_render_data->scene_data->main_cam_transform.origin);
		}
	} else if (page_raster && p_render_data->render_buffers.is_valid() && RD::get_singleton()->get_mesh_shader_capabilities().multiview_supported) {
		// Multiview: one cut for every eye, from the centre camera, against the eye whose projection magnifies most
		// (the eyes sit centimetres from it; the combined projection is wider than either eye's and would cut coarser).
		uint32_t finest = 0;
		for (uint32_t v = 1; v < p_render_data->scene_data->view_count; v++) {
			if (Math::abs(p_render_data->scene_data->view_projection[v].columns[1][1]) > Math::abs(p_render_data->scene_data->view_projection[finest].columns[1][1])) {
				finest = v;
			}
		}
		_pages_set_view(p_render_data->scene_data->view_projection[finest], p_render_data->scene_data->cam_transform, float(p_render_data->render_buffers->get_internal_size().y), p_render_data->scene_data->z_near, p_render_data->scene_data->main_cam_transform.origin);
	}
	// The opaque list is drawn twice: the prepass (everything in the frustum) and the colour pass, which then only
	// needs what the prepass's depth does not hide (re-culled in _mm_cull_dispatch_occlusion()).
	// Two-phase prepass occlusion (step 5e): when the camera's prepass will run, last frame's pyramid of these render
	// buffers exists at this size and the colour pass re-culls, the opaque jobs cull against that pyramid first.
	{
		MultiMeshCull &c = mm_cull;
		c.two_phase = false;
		const bool prepass = (scene_state.used_opaque_stencil || scene_shader.depth_prepass_enabled) && rb_data.is_valid() && !is_reflection_probe;
		const bool full_region = _region_is_rendered_part(p_render_data, rb);
		if (prepass && full_region && p_render_data->scene_data->view_count == 1 && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && c.job_buffer.is_valid() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/occlusion_culling") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/color_pass_occlusion") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/prepass_occlusion")) {
			const DepthPyramid prev = get_depth_pyramid(rb);
			if (prev.texture.is_valid() && prev.frame != RSG::rasterizer->get_frame_number() && prev.internal_size == rb->get_internal_size()) {
				float data[20] = {};
				RendererRD::MaterialStorage::store_camera(prev.view_projection, data);
				data[16] = prev.screen_texels.x;
				data[17] = prev.screen_texels.y;
				data[18] = prev.levels;
				data[19] = _mm_cull_footprint_texels();
				RD::get_singleton()->buffer_update(c.prev_occlusion_buffer, 0, sizeof(data), data);
				c.prev_pyramid = prev.texture;
				c.two_phase = true;
			}
		}
	}
	// Step 5j, the visible-record filter: the colour and motion passes draw only the culled records a prepass pixel
	// kept, from the prepass's triangle IDs (a normal-roughness prepass the frame already has, one view, no MSAA).
	mm_cull.visible_filter_view = p_render_data->scene_data->view_count == 1 && !is_reflection_probe && rb_data.is_valid() && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && (scene_state.used_opaque_stencil || scene_shader.depth_prepass_enabled) && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/visible_record_filter");
	mm_cull.view_recull = true;
	mm_cull.recull_job_begin = mm_cull.jobs.size();
	mm_cull.recull_cluster_begin = mm_cull.cluster_jobs.size();
	// Software rasterizer (docs/ideas/software-raster.md): decided before the opaque list's cluster jobs are made.
	const bool resolve_wanted = !is_reflection_probe && rb_data.is_valid() && _visibility_resolve_wanted(p_render_data, is_reflection_probe, using_voxelgi, rb);
	_software_raster_begin(p_render_data, resolve_wanted && visibility_resolve.meshes, reverse_cull);
	visibility_resolve.pass_key = rb_data.is_valid() ? rb_data->visibility_resolve_pass_key : 0; // the last frame's
	_visibility_resolve_begin(resolve_wanted && !reverse_cull);
	scene_state.paged_surfaces = 0;
	_fill_instance_data(RENDER_LIST_OPAQUE, render_info);
	software_raster.view = false;
	visibility_resolve.list_records = false;
	mm_cull.view_recull = false;
	mm_cull.recull_job_end = mm_cull.jobs.size();
	mm_cull.recull_cluster_end = mm_cull.cluster_jobs.size();
	// The motion pass draws after the depth prepass: its MultiMeshes also cull against the prepass's depth.
	mm_cull.view_occlusion = true;
	_fill_instance_data(RENDER_LIST_MOTION, render_info);
	mm_cull.view_occlusion = false;
	_fill_instance_data(RENDER_LIST_ALPHA, render_info);
	_fill_instance_data(RENDER_LIST_OIT, render_info);
	_mm_cull_clear_view();
	_mm_cull_dispatch();
	_pages_dispatch();
	mm_cull.visible_filter_view = false;
	mm_cull.two_phase = false;

	RD::get_singleton()->draw_command_end_label();

	// BERLENGA_VIS_STATS=1: the camera's normal-roughness prepass also writes triangle IDs (visibility buffer phase 1).
	// Step 5j: also when the visible-record filter has jobs, on a normal-roughness prepass the frame already needs.
	const bool visible_filter = mm_cull.visible_filter_jobs;
	// Phase 2: the visibility resolve reads them in the colour pass (rendering/forward_clustered/visibility_resolve).
	visibility_resolve.active = false;
	bool prepass_normals_read = false;
	// Normals and roughness are the whole material's work. Written with the depth they ran for every layer of a meadow;
	// drawn after it, they run for the pixels that show, as the colour pass does.
	bool normals_after_depth = false;
	bool ssao_depth_normals = false; // Nothing but ambient occlusion reads them: rebuilt from the depth, no material runs.
	PassMode depth_draw_mode = PASS_MODE_DEPTH; // What the prepass itself draws; depth_pass_mode is what the view reads after it.
	bool depth_draw_ids = false; // And whether it writes the triangle IDs (visibility_ids: the view reads them).
	bool visibility_ids = !is_reflection_probe && rb_data.is_valid() && (_visibility_stats_enabled() || visible_filter || resolve_wanted) && p_render_data->scene_data->view_count == 1 && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && !using_voxelgi;
	if (!is_reflection_probe) {
		if (using_voxelgi) {
			depth_pass_mode = PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI;
		} else if (p_render_data->environment.is_valid()) {
			// Ambient occlusion alone rebuilds the normals it needs from the depth (_process_ssao()).
			const bool ssao = environment_get_ssao_enabled(p_render_data->environment);
			ssao_depth_normals = ssao && GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/ssao_normals_from_depth");
			if (using_ssr ||
					using_sdfgi ||
					using_rtgi ||
					(ssao && !ssao_depth_normals) ||
					using_ssil ||
					ce_needs_normal_roughness ||
					get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_NORMAL_BUFFER ||
					scene_state.used_normal_texture) {
				depth_pass_mode = PASS_MODE_DEPTH_NORMAL_ROUGHNESS;
			}
		} else if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_NORMAL_BUFFER || scene_state.used_normal_texture) {
			depth_pass_mode = PASS_MODE_DEPTH_NORMAL_ROUGHNESS;
		}

		prepass_normals_read = depth_pass_mode != PASS_MODE_DEPTH;
		ssao_depth_normals = ssao_depth_normals && !prepass_normals_read; // Where something else has them drawn, those.
		normals_after_depth = prepass_normals_read && rb_data.is_valid() && scene_shader.depth_prepass_enabled && !resolve_wanted && !_visibility_stats_enabled() && GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/normals_after_depth");
		// A view that reads no normals keeps its depth-only prepass, with the IDs beside the depth: writing normals would
		// run each surface's whole material for every pixel it draws, hidden ones too. The visible-record filter alone asks
		// for the IDs there only where ambient occlusion would have had the normals drawn, and the IDs with them.
		visibility_ids = visibility_ids && (depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || (depth_pass_mode == PASS_MODE_DEPTH && (_visibility_stats_enabled() || resolve_wanted || (ssao_depth_normals && visible_filter))));
		visibility_resolve.active = resolve_wanted && visibility_ids;
		if (visibility_ids) {
			if (prepass_normals_read) {
				scene_shader.enable_visibility_ids_shader_group();
			} else {
				scene_shader.enable_depth_visibility_ids_shader_group(scene_state.prepass_motion);
			}
		}
		depth_draw_mode = normals_after_depth ? PASS_MODE_DEPTH : depth_pass_mode;
		depth_draw_ids = visibility_ids && !normals_after_depth; // Else the normals' own pass writes them.
		if (normals_after_depth) {
			rb_data->ensure_normal_roughness_texture(); // The prepass's own framebuffer no longer makes it.
		}
		if (perf_render_counted()) {
			perf_feature_set(PERF_PREPASS_WRITES, (visibility_ids ? 1 : 0) + (prepass_normals_read ? 2 : 0));
			perf_feature_set(PERF_NORMALS_AFTER_DEPTH, normals_after_depth ? 1 : 0);
			perf_feature_set(PERF_SSAO_NORMALS_FROM_DEPTH, ssao_depth_normals ? 1 : 0);
		}

		switch (depth_draw_mode) {
			case PASS_MODE_DEPTH: {
				depth_framebuffer = rb_data->get_depth_fb(depth_draw_ids ? RenderBufferDataForwardClustered::DEPTH_FB_VISIBILITY : RenderBufferDataForwardClustered::DEPTH_FB);
				if (depth_draw_ids) {
					depth_pass_clear.push_back(Color(0, 0, 0, 0)); // ID 0: no geometry
				}
			} break;
			case PASS_MODE_DEPTH_NORMAL_ROUGHNESS: {
				depth_framebuffer = rb_data->get_depth_fb(visibility_ids ? RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS_VISIBILITY : RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS);
				depth_pass_clear.push_back(Color(0, 0, 0, 0));
				if (visibility_ids) {
					depth_pass_clear.push_back(Color(0, 0, 0, 0)); // ID 0: no geometry
				}
			} break;
			case PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI: {
				depth_framebuffer = rb_data->get_depth_fb(RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS_VOXELGI);
				depth_pass_clear.push_back(Color(0, 0, 0, 0));
				depth_pass_clear.push_back(Color(0, 0, 0, 0));
			} break;
			default: {
			};
		}
	}

	bool using_sss = rb_data.is_valid() && !is_reflection_probe && scene_state.used_sss && ss_effects->sss_get_quality() != RSE::SUB_SURFACE_SCATTERING_QUALITY_DISABLED;

	if (using_sss && p_render_data->transparent_bg) {
		WARN_PRINT_ONCE("Sub-surface scattering is not supported in viewports with a transparent background. Disabling SSS in transparent viewport.");
		using_sss = false;
	}

	if ((using_sss || ce_needs_separate_specular) && !using_separate_specular) {
		using_separate_specular = true;
		color_pass_flags |= COLOR_PASS_FLAG_SEPARATE_SPECULAR;
		color_framebuffer = rb_data->get_color_pass_fb(color_pass_flags);
	}

	// Ensure this is allocated so we don't get a stutter the first time an object with SSS appears on screen.
	if (global_surface_data.sss_used && !is_reflection_probe) {
		rb_data->ensure_specular();
	}

	if (global_surface_data.normal_texture_used && !is_reflection_probe) {
		rb_data->ensure_normal_roughness_texture();
	}

	if (using_sss || using_separate_specular || scene_state.used_lightmap || using_voxelgi || global_surface_data.sss_used) {
		scene_shader.enable_advanced_shader_group(p_render_data->scene_data->view_count > 1);
	}

	// Update the global pipeline requirements with all the features found to be in use in this scene.
	if (depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || global_surface_data.normal_texture_used) {
		global_pipeline_data_required.use_normal_and_roughness = true;
	}

	if (visibility_ids && prepass_normals_read) {
		global_pipeline_data_required.use_visibility_ids = true;
	} else if (visibility_ids) {
		global_pipeline_data_required.use_depth_visibility_ids = true;
	}

	if (scene_state.used_lightmap || scene_state.lightmaps_used > 0) {
		global_pipeline_data_required.use_lightmaps = true;
	}

	if (using_voxelgi) {
		global_pipeline_data_required.use_voxelgi = true;
	}

	if (using_separate_specular || global_surface_data.sss_used) {
		global_pipeline_data_required.use_separate_specular = true;
	}

	// Update the compiled pipelines if any of the requirements have changed.
	_update_dirty_geometry_pipelines();

	RID radiance_texture;
	bool draw_sky = false;
	bool draw_sky_fog_only = false;
	// We invert luminance_multiplier for sky so that we can combine it with exposure value.
	float sky_luminance_multiplier = 1.0 / rb->get_luminance_multiplier();
	float sky_brightness_multiplier = 1.0;

	Color clear_color;
	bool load_color = false;

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_OVERDRAW) {
		clear_color = Color(0, 0, 0, 1); //in overdraw mode, BG should always be black
	} else if (is_environment(p_render_data->environment)) {
		RSE::EnvironmentBG bg_mode = environment_get_background(p_render_data->environment);
		float bg_energy_multiplier = environment_get_bg_energy_multiplier(p_render_data->environment);
		bg_energy_multiplier *= environment_get_bg_intensity(p_render_data->environment);
		RSE::EnvironmentReflectionSource reflection_source = environment_get_reflection_source(p_render_data->environment);

		if (p_render_data->camera_attributes.is_valid()) {
			bg_energy_multiplier *= RSG::camera_attributes->camera_attributes_get_exposure_normalization_factor(p_render_data->camera_attributes);
		}

		switch (bg_mode) {
			case RSE::ENV_BG_CLEAR_COLOR:
			case RSE::ENV_BG_COLOR: {
				clear_color = bg_mode == RSE::ENV_BG_CLEAR_COLOR ? p_default_bg_color : environment_get_bg_color(p_render_data->environment);

				if (!p_render_data->transparent_bg && (RendererRD::Fog::get_active(rb.ptr(), p_render_data->environment).is_valid() || environment_get_fog_enabled(p_render_data->environment))) {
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
				if (!is_reflection_probe) {
					RID texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(rb->get_render_target());
					bool convert_to_linear = !RendererRD::TextureStorage::get_singleton()->render_target_is_using_hdr(rb->get_render_target());
					copy_effects->copy_to_fb_rect(texture, color_only_framebuffer, Rect2i(), false, false, false, false, RID(), false, false, convert_to_linear);
				}
				load_color = true;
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
		if (draw_sky || draw_sky_fog_only || (reflection_source == RSE::ENV_REFLECTION_SOURCE_BG && bg_mode == RSE::ENV_BG_SKY) || reflection_source == RSE::ENV_REFLECTION_SOURCE_SKY || environment_get_ambient_source(p_render_data->environment) == RSE::ENV_AMBIENT_SOURCE_SKY) {
			RENDER_TIMESTAMP("Setup Sky");
			RD::get_singleton()->draw_command_begin_label("Setup Sky");

			// Setup our sky render information for this frame/viewport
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
				// update sky half/quarter res buffers (if required). In a group of their own where the device has a queue
				// for it: their only reader is the sky draw after the opaque pass, while the octmap band, in the sky's
				// group, is read by the opaque pass, so together they all waited for its start (pt-sky-after-trace.md).
				const bool sky_screen_lane = RendererRD::SkyRD::screen_scope_available();
				sky.set_res_buffers_async_scope(sky_screen_lane ? RD::ASYNC_COMPUTE_SCOPE_SKY_SCREEN : RD::ASYNC_COMPUTE_SCOPE_SKY);
				sky.update_res_buffers(rb, p_render_data->environment, time, sky_luminance_multiplier, sky_brightness_multiplier);
				sky.set_res_buffers_async_scope(RD::ASYNC_COMPUTE_SCOPE_SKY);
			}

			RD::get_singleton()->draw_command_end_label();
		}

		if (bg_mode != RSE::ENV_BG_CLEAR_COLOR && bg_mode != RSE::ENV_BG_COLOR) {
			clear_color = clear_color.srgb_to_linear();
		}
	} else {
		clear_color = p_default_bg_color.srgb_to_linear();
	}

	// After this point clear_color has linear encoding.

	RSE::ViewportMSAA msaa = rb->get_msaa_3d();
	bool use_msaa = msaa != RSE::VIEWPORT_MSAA_DISABLED;

	bool ce_pre_opaque_resolved_color = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_COLOR, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE);
	bool ce_post_opaque_resolved_color = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_COLOR, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE);
	bool ce_pre_transparent_resolved_color = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_COLOR, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT);

	bool ce_pre_opaque_resolved_depth = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE);
	bool ce_post_opaque_resolved_depth = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE);
	bool ce_pre_transparent_resolved_depth = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT);

	bool debug_voxelgis = get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_VOXEL_GI_ALBEDO || get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_VOXEL_GI_LIGHTING || get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_VOXEL_GI_EMISSION;
	bool debug_sdfgi_probes = get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_SDFGI_PROBES;
	bool force_depth_pre_pass = scene_state.used_opaque_stencil;
	// A small reflection probe face draws each object once: there a pixel hidden later costs less than recording every
	// object twice. What may discard or lays down depth for its transparent colour still goes first (depth_first).
	const bool probe_own_depth = is_reflection_probe && _reflection_probe_draws_own_depth(screen_size.x);
	bool depth_pre_pass = (force_depth_pre_pass || (scene_shader.depth_prepass_enabled && (!probe_own_depth || scene_state.used_depth_first))) && depth_framebuffer.is_valid();

	SceneShaderForwardClustered::ShaderSpecialization base_specialization = scene_shader.default_specialization;
	base_specialization.use_depth_fog = p_render_data->environment.is_valid() && environment_get_fog_mode(p_render_data->environment) == RSE::EnvironmentFogMode::ENV_FOG_MODE_DEPTH;
	base_specialization.material_debug_mode = p_render_data->environment.is_valid() ? SceneShaderForwardClustered::material_debug_mode_from_environment(environment_get_pathtracing_debug_mode(p_render_data->environment)) : 0u;

	bool using_ssao = depth_pre_pass && !is_reflection_probe && p_render_data->environment.is_valid() && environment_get_ssao_enabled(p_render_data->environment);

	// Dynamic resolution (docs/ideas/dynamic-resolution.md, phase 2): the passes draw the render size's part of the
	// internal-size buffers (the render region), fragment coordinates scaled to the internal size's clusters and screen
	// UVs, and the screen-space buffers read at the part's share (buffer_uv_scale). Features that still need the whole
	// size hold it there. The prepass UBO is set up again with the scales.
	float frag_coord_scale = 1.0;
	if (rb.is_valid() && rb_data.is_valid() && !is_reflection_probe && rb->supports_dynamic_render_size()) {
		const char *raster_reason = nullptr;
		if ((using_sdfgi || using_voxelgi) && gi.half_resolution) {
			// The half-size GI buffers' part ends half a full-size texel from where the colour pass's clamp stops.
			raster_reason = "half-resolution SDFGI or VoxelGI";
		} else if (scale_type != SCALE_3D_NONE && scale_type != SCALE_3D_DLSS) {
			raster_reason = "an upscaler other than DLSS";
		} else if (using_taa && scale_type != SCALE_3D_DLSS) {
			raster_reason = "TAA";
		} else if (p_render_data->render_region != Rect2i()) {
			raster_reason = "a render region";
		}
		// The raster passes read the screen, depth and normal-roughness textures at the rendered part's UVs
		// (multiview_uv(), scene_forward_clustered.glsl; _render_buffers_copy_screen_texture()).
		_dynamic_render_size_hold(rb, p_render_data, raster_reason, true);
		if (rb->get_render_size() != vrs_render_size) {
			_update_vrs(rb); // Held at the internal size after the shading rates were laid out for the smaller part.
		}
		const Size2i render_size = rb->get_render_size();
		const Size2i prev_render_size = rb->get_prev_render_size();
		const Vector2 prev_scale = (prev_render_size.x > 0 && prev_render_size.y > 0 && prev_render_size != screen_size) ? Vector2(prev_render_size) / Vector2(screen_size) : Vector2(1, 1);
		if (render_size != screen_size || prev_scale != Vector2(1, 1)) {
			if (render_size != screen_size) {
				p_render_data->render_region = Rect2i(Point2i(), render_size);
				p_render_data->scene_data->buffer_uv_scale = Vector2(render_size) / Vector2(screen_size);
				frag_coord_scale = float(screen_size.x) / float(render_size.x);
			}
			p_render_data->scene_data->prev_buffer_uv_scale = prev_scale;
			depth_prepass_uniform_buffer_index = _setup_environment(p_render_data, is_reflection_probe, screen_size, screen_size, p_default_bg_color, false, false, false, frag_coord_scale);
			_update_render_base_uniform_set();
		}
	}

	// Colour after the prepass: opaque pipelines test depth EQUAL there (scene_shader.depth_prepass_enabled), so a pixel
	// the prepass cut out fails the test without the alpha test or crossfade dither running again (UE 5.8 "masked
	// materials only in early Z"; docs/ideas/gpu-driven-plants.md, step 5l).
	scene_state.color_after_prepass = depth_pre_pass && scene_shader.depth_prepass_enabled && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/color_pass_skip_cutout");
	if (perf_render_counted()) {
		perf_feature_set(PERF_CUTOUT_SURFACES, scene_state.cutout_surfaces);
		perf_feature_set(PERF_CUTOUT_SURFACES_SKIPPED, scene_state.color_after_prepass ? scene_state.cutout_surfaces - scene_state.cutout_surfaces_tested : 0);
	}

	const uint32_t opaque_color_pass_flags = using_motion_pass ? (color_pass_flags & ~uint32_t(COLOR_PASS_FLAG_MOTION_VECTORS)) : color_pass_flags;
	const RID opaque_framebuffer = using_motion_pass ? rb_data->get_color_pass_fb(opaque_color_pass_flags) : color_framebuffer;
	// Visibility resolve (docs/ideas/visibility-buffer.md, phase 2): a colour pass of one view.
	const bool resolve_opaque = visibility_resolve.active && depth_pre_pass && (opaque_color_pass_flags & ~uint32_t(COLOR_PASS_FLAG_SEPARATE_SPECULAR | COLOR_PASS_FLAG_MOTION_VECTORS)) == 0 && _visibility_resolve_debug_draw_ok();

	// Mesh shading occlusion (docs/ideas/raster-mesh-shader-clusters.md, step 5): the camera's prepass in two phases,
	// then the colour pass against the final pyramid. Streamed pages draw with the mesh stages whatever the meshlet
	// path's own switches say, and their copies skip the GPU-driven culling's occlusion, so this is all they have.
	const bool mesh_path = _mesh_shadows_supported() && GLOBAL_GET_CACHED(bool, "rendering/mesh_shading/opaque_passes");
	const bool mesh_occlusion = depth_pre_pass && !use_msaa && rb.is_valid() && rb_data.is_valid() && p_render_data->scene_data->view_count == 1 && !is_reflection_probe && (mesh_path || scene_state.paged_surfaces > 0) && GLOBAL_GET_CACHED(bool, "rendering/mesh_shading/occlusion_culling") && _region_is_rendered_part(p_render_data, rb);

	if (rb_data.is_valid()) {
		rb_data->thin_casters_taken = false;
	}
	if (depth_pre_pass) { //depth pre pass
		bool needs_pre_resolve = _needs_post_prepass_render(p_render_data, using_sdfgi || using_voxelgi);
		if (needs_pre_resolve) {
			RENDER_TIMESTAMP("GI + Render Depth Pre-Pass (Parallel)");
		} else {
			RENDER_TIMESTAMP("Render Depth Pre-Pass");
		}
		if (needs_pre_resolve) {
			//pre clear the depth framebuffer, as AMD (and maybe others?) use compute for it, and barrier other compute shaders.
			RD::get_singleton()->draw_list_begin(depth_framebuffer, RD::DRAW_CLEAR_ALL, depth_pass_clear, 0.0f);
			RD::get_singleton()->draw_list_end();
			//start compute processes here, so they run at the same time as depth pre-pass
			_post_prepass_render(p_render_data, using_sdfgi || using_voxelgi);
		}

		RD::get_singleton()->draw_command_begin_label("Render Depth Pre-Pass");

		mesh_hiz.texture = RID();
		mesh_hiz.phase = 0;
		mesh_hiz.want_pyramid = mesh_occlusion;
		if (mesh_occlusion) {
			// Phase 1 tests against last frame's depth pyramid (the camera's one, _depth_pyramid_update(), shared with
			// the GPU-driven MultiMesh culling), seen from last frame's camera (the scene data holds it only when motion
			// vectors are computed, and it is the pyramid's camera only when the pyramid is last frame's); without both
			// the prepass draws in one phase.
			const DepthPyramid last = get_depth_pyramid(rb);
			const bool last_frame = last.texture.is_valid() && last.frame + 1 == RSG::rasterizer->get_frame_number() && last.internal_size == rb->get_internal_size();
			mesh_hiz.prev_texture = p_render_data->scene_data->calculate_motion_vectors && last_frame ? last.texture : RID();
			if (mesh_hiz.prev_texture.is_valid()) {
				_mesh_hiz_reserve(mesh_hiz.list_wanted, mesh_hiz.slots_wanted);
				RD::get_singleton()->buffer_clear(mesh_hiz.recheck_args, 0, mesh_hiz.slot_capacity * 16);
				const uint32_t element_count = render_list[RENDER_LIST_OPAQUE].elements.size();
				mesh_hiz.element_slot.resize(element_count);
				mesh_hiz.element_offset.resize(element_count);
				for (uint32_t e = 0; e < element_count; e++) {
					mesh_hiz.element_slot[e] = UINT32_MAX;
				}
				mesh_hiz.list_used = 0;
				mesh_hiz.slots_used = 0;
				mesh_hiz.list_wanted = 0;
				mesh_hiz.slots_wanted = 0;
				mesh_hiz.phase = 1;
			}
		}

		RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, nullptr, RID(), samplers, depth_prepass_uniform_buffer_index);

		bool finish_depth = using_ssao || using_ssil || using_sdfgi || using_voxelgi || using_rtgi || ce_pre_opaque_resolved_depth || ce_post_opaque_resolved_depth;
		SceneShaderForwardClustered::ShaderSpecialization prepass_specialization = base_specialization;
		prepass_specialization.visibility_ids = depth_draw_ids;
		RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, depth_draw_mode, 0, rb_data.is_null(), p_render_data->directional_light_soft_shadows, rp_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, prepass_specialization, !is_reflection_probe);
		render_list_params.depth_first_only = probe_own_depth && !force_depth_pre_pass;
		if (!is_reflection_probe && perf_render_counted()) {
			const bool writes_normals = depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI;
			perf_feature_set(PERF_NORMALS_SURFACES_OFFERED, writes_normals ? scene_state.color_offers : 0);
			perf_feature_set(PERF_NORMALS_SURFACES_COLOR, writes_normals ? scene_state.color_wholes : 0);
		}
		// Software rasterizer: its pixels' normal-roughness resolve compiles as this pass did each element.
		const bool software_raster_run = software_raster.active && software_raster.jobs > 0 && visibility_resolve.active;
		// What the compute rasterizer draws of the MultiMeshes leaves the list in both its phases.
		// A colour pass other than the last frame's draws the MultiMeshes forward, at the hardware's own depth: then the
		// hardware draws them here (_visibility_resolve_records_forward()). Whether an area light is in view is known only
		// after the prepass: as last frame.
		bool compute_raster_pass = resolve_opaque;
		if (compute_raster_pass) {
			SceneShaderForwardClustered::ShaderSpecialization color_specialization = base_specialization;
			color_specialization.cluster_has_area_light = rb_data->visibility_resolve_area_light;
			compute_raster_pass = visibility_resolve.pass_key == _visibility_resolve_pass_key(RD::get_singleton()->framebuffer_get_format(opaque_framebuffer), opaque_color_pass_flags, color_specialization, p_render_data->directional_light_soft_shadows);
		}
		_compute_raster_camera_begin(p_render_data, compute_raster_pass, p_render_data->render_region != Rect2i() ? p_render_data->render_region.size : screen_size, rp_uniform_set, prepass_specialization, prepass_normals_read && rb_data.is_valid() ? rb_data->get_normal_roughness(0) : RID());
		const bool compute_raster_run = !compute_raster.camera.passes.is_empty();
		if (compute_raster_run) {
			render_list_params.compute_raster_drawn = compute_raster.camera.drawn.ptr();
		}
		if (software_raster_run && prepass_normals_read) {
			visibility_resolve.prepass_specialization.resize(render_list[RENDER_LIST_OPAQUE].elements.size());
			render_list_params.prepass_specialization_out = visibility_resolve.prepass_specialization.ptr();
		}
		auto run_software_raster = [&]() {
			if (!software_raster_run) {
				return;
			}
			_software_raster_run(p_render_data, rb, rb->get_depth_texture());
		};
		// Step 3h: still surfaces first, then the moving ones writing their motion vectors (clearing the velocity buffer).
		const bool prepass_motion = scene_state.prepass_motion;
		RID motion_framebuffer;
		Vector<Color> motion_clear = depth_pass_clear;
		BitField<RD::DrawFlags> motion_flags = RD::DRAW_DEFAULT_ALL;
		RenderListParameters motion_params = render_list_params;
		if (prepass_motion) {
			render_list_params.prepass_motion_filter = 0;
			motion_params.prepass_motion_filter = 1;
			RenderBufferDataForwardClustered::DepthFrameBufferType motion_type = RenderBufferDataForwardClustered::DEPTH_FB_MOTION;
			if (depth_draw_ids && depth_draw_mode == PASS_MODE_DEPTH) {
				motion_type = RenderBufferDataForwardClustered::DEPTH_FB_VISIBILITY_MOTION;
			} else if (depth_draw_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS) {
				motion_type = visibility_ids ? RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS_VISIBILITY_MOTION : RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS_MOTION;
			}
			motion_framebuffer = rb_data->get_depth_fb(motion_type);
			motion_clear.push_back(Color(-1, -1, 0, 0)); // No motion of its own: the camera's (as the velocity clear below)
			motion_flags = RD::DrawFlags(RD::DRAW_CLEAR_COLOR_0 << (motion_clear.size() - 1));
		}
		if (perf_render_counted()) {
			perf_feature_set(PERF_PREPASS_DRAWS, 0);
			perf_feature_set(PERF_PREPASS_DRAWS_MATERIAL, 0);
			render_list_params.perf_counted = true;
			motion_params.perf_counted = true;
		}
		_render_list_with_draw_list(&render_list_params, depth_framebuffer, RD::DrawFlags(needs_pre_resolve ? RD::DRAW_DEFAULT_ALL : RD::DRAW_CLEAR_ALL), depth_pass_clear, 0.0f, 0u, p_render_data->render_region);
		if (prepass_motion) {
			RD::get_singleton()->draw_command_begin_label("Render Depth Pre-Pass (Motion Vectors)");
			_render_list_with_draw_list(&motion_params, motion_framebuffer, motion_flags, motion_clear, 0.0f, 0u, p_render_data->render_region);
			RD::get_singleton()->draw_command_end_label();
		}
		render_list_params.perf_counted = false; // Phase 2 draws the same surfaces again.
		motion_params.perf_counted = false;
		if (compute_raster_run) {
			_compute_raster_camera(p_render_data, rb, 0);
		}

		// One phase 2 for the whole prepass: the GPU-driven MultiMesh and cluster culling (step 5e) and the mesh
		// shading path both left to it what phase 1 hid behind last frame's pyramid. One pyramid of phase 1's depth,
		// one pass drawing what shows against it, so the prepass depth is exact; the final pyramid then serves the
		// colour pass's re-cull and next frame's phase 1.
		const bool mesh_phase_two = mesh_hiz.phase == 1 && mesh_hiz.slots_used > 0;
		if (mm_cull.two_phase_ran || mesh_phase_two) {
			if (mm_cull.two_phase_ran) {
				_mm_cull_dispatch_phase_two(p_render_data, rb); // Builds the pyramid of phase 1's depth.
			} else {
				_depth_pyramid_update(p_render_data, rb, true, true);
			}
			static const bool skip_phase_two = OS::get_singleton()->get_environment("BERLENGA_PREPASS_SKIP_PHASE2") == "1"; // tests only: shows what phase 1 hid
			if (!skip_phase_two) {
				mm_cull.prepass_phase = mm_cull.two_phase_ran ? 2 : 0;
				mesh_hiz.phase = mesh_phase_two ? 2 : 0;
				RD::get_singleton()->draw_command_begin_label("Render Depth Pre-Pass (Phase 2)");
				_render_list_with_draw_list(&render_list_params, depth_framebuffer, RD::DRAW_DEFAULT_ALL, depth_pass_clear, 0.0f, 0u, p_render_data->render_region);
				if (prepass_motion) {
					_render_list_with_draw_list(&motion_params, motion_framebuffer, RD::DRAW_DEFAULT_ALL, motion_clear, 0.0f, 0u, p_render_data->render_region);
				}
				RD::get_singleton()->draw_command_end_label();
				if (compute_raster_run && mm_cull.prepass_phase == 2) {
					_compute_raster_camera(p_render_data, rb, 1);
				}
				mm_cull.prepass_phase = 0;
			}
			run_software_raster(); // before the pyramid: its occluders count for the colour pass and next frame
			_depth_pyramid_update(p_render_data, rb, true, true);
		} else {
			run_software_raster();
		}
		if (prepass_normals_read && (software_raster_run || compute_raster_run)) {
			_visibility_resolve_normal_roughness(p_render_data, rb, rb_data->get_normal_roughness(0), samplers, depth_prepass_uniform_buffer_index);
		}

		mesh_hiz.phase = 0;

		if (normals_after_depth) {
			// Every opaque surface again over that depth, tested for equality, culled against this frame's whole depth as the
			// colour pass is. The triangle IDs come out of this pass, for the records that show: the colour pass culls again.
			_mm_cull_dispatch_occlusion(p_render_data, rb, !use_msaa, true);
			mesh_hiz.texture = RID();
			if (mesh_occlusion) {
				const DepthPyramid pyramid = get_depth_pyramid(rb);
				if (pyramid.texture.is_valid() && pyramid.frame == RSG::rasterizer->get_frame_number()) {
					mesh_hiz.texture = pyramid.texture;
				}
			}
			RENDER_TIMESTAMP("Render Normals After Depth");
			RD::get_singleton()->draw_command_begin_label("Render Normals After Depth");
			RenderListParameters normals_params = render_list_params;
			normals_params.pass_mode = depth_pass_mode;
			normals_params.after_depth = true;
			normals_params.base_specialization.visibility_ids = visibility_ids;
			normals_params.prepass_motion_filter = -1; // Still and moving surfaces: the depth pass wrote the motion vectors.
			normals_params.perf_counted = perf_render_counted();
			RenderBufferDataForwardClustered::DepthFrameBufferType normals_type = RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS;
			Vector<Color> normals_clear;
			normals_clear.push_back(Color(0, 0, 0, 0));
			if (depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI) {
				normals_clear.push_back(Color(0, 0, 0, 0));
				normals_type = RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS_VOXELGI;
			} else if (visibility_ids) {
				normals_clear.push_back(Color(0, 0, 0, 0)); // ID 0: no geometry
				normals_type = RenderBufferDataForwardClustered::DEPTH_FB_ROUGHNESS_VISIBILITY;
			}
			const RID normals_framebuffer = rb_data->get_depth_fb(normals_type);
			_render_list_with_draw_list(&normals_params, normals_framebuffer, RD::DRAW_CLEAR_COLOR_ALL, normals_clear, 0.0f, 0u, p_render_data->render_region);
			RD::get_singleton()->draw_command_end_label();
		}

		if (scene_state.used_thin_casters && !use_msaa && rb.is_valid() && !is_reflection_probe && p_render_data->scene_data->view_count == 1) {
			const bool contact = rb_data.is_valid() && _screen_space_shadows_enabled();
			if (contact || scene_state.used_stencil) {
				RENDER_TIMESTAMP("Thin Shadow Casters");
				RID mask;
				if (contact) {
					if (!rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("thin_casters"))) {
						rb->create_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("thin_casters"), RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1, rb->get_internal_size());
					}
					mask = rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("thin_casters"));
					rb_data->thin_casters_taken = true;
				}
				if (screen_space_shadows == nullptr) {
					screen_space_shadows = memnew(RendererRD::ScreenSpaceShadows);
				}
				screen_space_shadows->take_thin_casters(rb->get_depth_texture(), mask, p_render_data->render_region);
			}
		}

		RD::get_singleton()->draw_command_end_label();

		if (visibility_ids && _visibility_stats_enabled()) {
			_visibility_stats_dispatch(rb, p_render_data->render_region != Rect2i() ? p_render_data->render_region.size.min(rb->get_internal_size()) : rb->get_internal_size());
		}
		if (visibility_ids && visible_filter) {
			_mm_visible_marks(rb);
		}

		if (use_msaa) {
			RENDER_TIMESTAMP("Resolve Depth Pre-Pass (MSAA)");
			RD::get_singleton()->draw_command_begin_label("Resolve Depth Pre-Pass (MSAA)");
			if (depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS || depth_pass_mode == PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI) {
				for (uint32_t v = 0; v < rb->get_view_count(); v++) {
					resolve_effects->resolve_gi(rb->get_depth_msaa(v), rb_data->get_normal_roughness_msaa(v), using_voxelgi ? rb_data->get_voxelgi_msaa(v) : RID(), rb->get_depth_texture(v), rb_data->get_normal_roughness(v), using_voxelgi ? rb_data->get_voxelgi(v) : RID(), rb->get_internal_size(), texture_multisamples[msaa]);
				}
			} else if (finish_depth) {
				for (uint32_t v = 0; v < rb->get_view_count(); v++) {
					resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
				}
			}
			RD::get_singleton()->draw_command_end_label();
		}
	}

	{
		if (ce_pre_opaque_resolved_color) {
			// We haven't rendered color data yet so...
			WARN_PRINT_ONCE("Pre opaque rendering effects can't access resolved color buffers.");
		}

		if (ce_pre_opaque_resolved_depth && !depth_pre_pass) {
			// We haven't rendered depth data yet so...
			WARN_PRINT_ONCE("Pre opaque rendering effects can't access resolved depth buffers.");
		}

		RENDER_TIMESTAMP("Process Pre Opaque Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE, p_render_data);
	}

	RID normal_roughness_views[RendererSceneRender::MAX_RENDER_VIEWS];
	if (rb_data.is_valid() && rb_data->has_normal_roughness() && !ssao_depth_normals) { // Else an earlier frame's.
		for (uint32_t v = 0; v < rb->get_view_count(); v++) {
			normal_roughness_views[v] = rb_data->get_normal_roughness(v);
		}
	}
	_pre_opaque_render(p_render_data, using_ssao, using_ssil, using_ssr, (using_sdfgi || using_voxelgi) && !using_rtgi, normal_roughness_views, rb_data.is_valid() && rb_data->has_voxelgi() ? rb_data->get_voxelgi() : RID());

	if (using_rtgi) {
		// Ray-traced GI tier: the gather, its denoise and the resolve into RB_TEX_AMBIENT, in place of SDFGI/VoxelGI.
		RENDER_TIMESTAMP("Ray-Traced GI");
		if (!_render_rt_gi(p_render_data, samplers, depth_prepass_uniform_buffer_index, p_default_bg_color)) {
			perf_feature_add(PERF_RT_GI_FALLBACKS, 1);
		}
	}

	if (current_cluster_builder) {
		base_specialization.cluster_has_area_light = current_cluster_builder->get_cluster_count_by_type(ClusterBuilderRD::ELEMENT_TYPE_AREA_LIGHT) != 0;
	}

	if (vrs && depth_pre_pass && !is_reflection_probe && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED && rb->get_view_count() == 1 && rb->get_vrs_mode() == RSE::VIEWPORT_VRS_ADAPTIVE) {
		// Berlenga: adaptive VRS, last frame's analysis reprojected with this frame's prepass depth and the camera
		// motion (Yang et al. 2019, section 4; the motion vector debug view's reprojection), before the colour pass.
		Projection correction;
		correction.set_depth_correction(true, true, false);
		const RenderSceneDataRD *sd = p_render_data->scene_data;
		Projection reprojection = (correction * sd->prev_cam_projection) * sd->prev_cam_transform.affine_inverse() * sd->cam_transform * (correction * sd->cam_projection).inverse();
		vrs->adaptive_rate(rb, rb->get_depth_texture(), reprojection);
	}

	if (visibility_resolve.multimeshes) {
		const uint32_t pass_key = _visibility_resolve_pass_key(RD::get_singleton()->framebuffer_get_format(opaque_framebuffer), opaque_color_pass_flags, base_specialization, p_render_data->directional_light_soft_shadows);
		if (!resolve_opaque || pass_key != visibility_resolve.pass_key) {
			_visibility_resolve_records_forward();
		}
		visibility_resolve.pass_key = pass_key;
		rb_data->visibility_resolve_pass_key = pass_key;
		rb_data->visibility_resolve_area_light = base_specialization.cluster_has_area_light;
	}

	// The motion pass's MultiMeshes against the prepass's depth (docs/ideas/gpu-driven-plants.md, step 2b). Always
	// called: without a usable depth the jobs cull by the view alone, and their draws still get their instances.
	_mm_cull_dispatch_occlusion(p_render_data, rb, depth_pre_pass && !use_msaa && !is_reflection_probe);

	// Mesh shading occlusion: the colour pass's task stage skips meshlets behind the prepass depth, which the
	// colour pass's depth test would reject anyway (docs/ideas/raster-mesh-shader-clusters.md, step 5). The pyramid
	// is the one _mm_cull_dispatch_occlusion() just built (or phase 2 left) from this frame's whole prepass depth.
	mesh_hiz.texture = RID();
	if (mesh_occlusion) {
		const DepthPyramid pyramid = get_depth_pyramid(rb);
		if (pyramid.texture.is_valid() && pyramid.frame == RSG::rasterizer->get_frame_number()) {
			mesh_hiz.texture = pyramid.texture;
		}
	}
	mesh_hiz.want_pyramid = false;
	mesh_hiz.count_pages = false;
	if (!is_reflection_probe && perf_render_counted()) {
		perf_feature_set(PERF_PAGED_SURFACES, scene_state.paged_surfaces);
		if (scene_state.paged_surfaces == 0 || mesh_hiz.texture.is_null()) { // Nothing to read back: not the last frame's counts.
			perf_feature_set(PERF_PAGE_CLUSTERS_HELD_BACK, 0);
			perf_feature_set(PERF_PAGE_CLUSTERS_TESTED, 0);
			perf_feature_set(PERF_PAGE_CLUSTERS_HIDDEN, 0);
			perf_feature_set(PERF_PAGE_CLUSTERS_SMALL, 0);
			perf_feature_set(PERF_PAGE_KTRIS_DRAWN, 0);
		} else if (perf_feature_take_readback(PERF_READBACK_PAGE_CLUSTERS)) {
			mesh_hiz.count_pages = true;
			// Without last frame's pyramid the prepass ran in one phase and left an older frame's records.
			const uint32_t from = mesh_hiz.prev_texture.is_valid() ? mesh_hiz.slot_capacity * 16 : 0;
			RD::get_singleton()->buffer_clear(mesh_hiz.recheck_args, from, (mesh_hiz.slot_capacity + 1) * 16 - from);
		}
	}

	RENDER_TIMESTAMP("Render Opaque Pass");

	RD::get_singleton()->draw_command_begin_label("Render Opaque Pass");

	p_render_data->scene_data->directional_light_count = p_render_data->directional_light_count;
	p_render_data->scene_data->opaque_prepass_threshold = 0.0f;

	// Shadow pass can change the base uniform set samplers.
	_update_render_base_uniform_set();

	uint32_t opaque_pass_uniform_buffer_index = _setup_environment(p_render_data, is_reflection_probe, screen_size, screen_size, p_default_bg_color, true, using_motion_pass, false, frag_coord_scale);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, p_render_data, radiance_texture, samplers, opaque_pass_uniform_buffer_index, true);

	{
		bool render_motion_pass = !render_list[RENDER_LIST_MOTION].elements.is_empty();

		{
			Vector<Color> c;
			if (!load_color) {
				if (using_separate_specular || rb_data.is_valid()) {
					// Effects that rely on separate specular, like subsurface scattering, must clear the alpha to zero.
					clear_color.a = 0;
				}
				c.push_back(clear_color);

				if (rb_data.is_valid()) {
					c.push_back(Color(0, 0, 0, 0)); // Separate specular.
					c.push_back(Color(0, 0, 0, 0)); // Motion vector. Pushed to the clear color vector even if the framebuffer isn't bound.
				}
			}

			RenderListParameters render_list_params(render_list[RENDER_LIST_OPAQUE].elements.ptr(), render_list[RENDER_LIST_OPAQUE].element_info.ptr(), render_list[RENDER_LIST_OPAQUE].elements.size(), reverse_cull, PASS_MODE_COLOR, opaque_color_pass_flags, rb_data.is_null(), p_render_data->directional_light_soft_shadows, rp_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, base_specialization, !is_reflection_probe);
			render_list_params.own_depth = probe_own_depth;
			if (resolve_opaque) {
				const uint64_t prepare_from = OS::get_singleton()->get_ticks_usec();
				const bool resolve_prepared = visibility_resolve.prepared;
				if (!resolve_prepared) {
					_visibility_resolve_prepare(p_render_data); // else the normal-roughness resolve's, this render
				}
				if (_visibility_stats_enabled()) {
					print_line(vformat("VIS_RESOLVE elements=%d/%d multimeshes=%d/%d left_surface=%d left_instance=%d left_material=%d left_waiting=%d left_buffers=%d batches=%d fill_us=%d prepare_us=%d", visibility_resolve.resolved_elements, render_list[RENDER_LIST_OPAQUE].elements.size(), visibility_resolve.resolved_multimeshes, visibility_resolve.offered_multimeshes, visibility_resolve.left_out[0], visibility_resolve.left_out[1], visibility_resolve.left_out[2], visibility_resolve.left_out[3], visibility_resolve.left_out[4], visibility_resolve.batches.size(), visibility_resolve.fill_usec, OS::get_singleton()->get_ticks_usec() - prepare_from));
				}
				if (visibility_resolve.resolved_elements > 0) {
					if (!resolve_prepared) {
						_visibility_resolve_tiles(rb);
					}
					render_list_params.visibility_resolve_keys = visibility_resolve.keys.ptr();
					render_list_params.visibility_resolve_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OPAQUE, p_render_data, radiance_texture, samplers, opaque_pass_uniform_buffer_index, true, true);
				}
			}
			// Pixels shared between two materials need the depth they are picked at, and the stencil's highest bit to
			// themselves; else each surface's own material draws all of it.
			render_list_params.split_colors = scene_state.color_splits > 0 && depth_pre_pass && scene_shader.depth_prepass_enabled && !scene_state.used_stencil && !render_list_params.force_wireframe && get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLED;
			if (scene_state.color_motion) {
				render_list_params.color_motion_filter = 0;
			}
			_render_list_with_draw_list(&render_list_params, opaque_framebuffer, RD::DrawFlags(load_color ? RD::DRAW_DEFAULT_ALL : RD::DRAW_CLEAR_COLOR_ALL) | (depth_pre_pass ? RD::DRAW_DEFAULT_ALL : RD::DRAW_CLEAR_DEPTH), c, 0.0f, 0u, p_render_data->render_region);
			if (scene_state.color_motion) {
				// Step 3i: the plants that show, with their motion vectors, over the velocity the prepass cleared.
				RD::get_singleton()->draw_command_begin_label("Render Opaque Pass (Motion Vectors)");
				RenderListParameters motion_params = render_list_params;
				motion_params.color_motion_filter = 1;
				motion_params.color_pass_flags = color_pass_flags;
				_render_list_with_draw_list(&motion_params, color_framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0u, p_render_data->render_region);
				RD::get_singleton()->draw_command_end_label();
			}
		}

		RD::get_singleton()->draw_command_end_label();

		if (using_motion_pass && !scene_state.prepass_motion) { // Step 3h: the prepass cleared and wrote it.
			if (scale_type == SCALE_3D_MFX) {
				motion_vectors_store->process(rb,
						p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform,
						p_render_data->scene_data->prev_cam_projection, p_render_data->scene_data->prev_cam_transform);
			} else {
				Vector<Color> motion_vector_clear_colors;
				motion_vector_clear_colors.push_back(Color(-1, -1, 0, 0));
				RD::get_singleton()->draw_list_begin(rb_data->get_velocity_only_fb(), RD::DRAW_CLEAR_ALL, motion_vector_clear_colors);
				RD::get_singleton()->draw_list_end();
			}
		}

		if (render_motion_pass) {
			RD::get_singleton()->draw_command_begin_label("Render Motion Pass");

			RENDER_TIMESTAMP("Render Motion Pass");

			rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_MOTION, p_render_data, radiance_texture, samplers, opaque_pass_uniform_buffer_index, true);

			RenderListParameters render_list_params(render_list[RENDER_LIST_MOTION].elements.ptr(), render_list[RENDER_LIST_MOTION].element_info.ptr(), render_list[RENDER_LIST_MOTION].elements.size(), reverse_cull, PASS_MODE_COLOR, color_pass_flags, rb_data.is_null(), p_render_data->directional_light_soft_shadows, rp_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, base_specialization, !is_reflection_probe);
			// Diagnostic split of the pass's cost (rendering/forward_clustered/debug/motion_pass_diagnostic, read every
			// frame; breaks the image): 1 draws every draw call with the same pipelines into a 1 x 1 pixel region, so the
			// vertex stage and primitive setup run in full and almost no fragment does (the pass minus this is the
			// fragment cost); 2 skips the pass. A GPU timestamp cannot split one draw's stages.
			const int motion_diagnostic = GLOBAL_GET_CACHED(int, "rendering/forward_clustered/debug/motion_pass_diagnostic");
			if (motion_diagnostic == 1) {
				_render_list_with_draw_list(&render_list_params, color_framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0u, Rect2(0, 0, 1, 1));
			} else if (motion_diagnostic != 2) {
				_render_list_with_draw_list(&render_list_params, color_framebuffer);
			}
			RENDER_TIMESTAMP("Render Motion Pass End");

			RD::get_singleton()->draw_command_end_label();
		}
	}
	scene_state.color_after_prepass = false;
	mesh_hiz.texture = RID(); // Only the opaque and motion passes test against it.
	if (mesh_hiz.count_pages) {
		mesh_hiz.count_pages = false;
		RD::get_singleton()->buffer_get_data_async(mesh_hiz.recheck_args, callable_mp_static(&RenderForwardClustered::_mesh_hiz_counts_read), 0, (mesh_hiz.slot_capacity + 1) * 16);
	}

	{
		if (ce_post_opaque_resolved_color) {
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				RD::get_singleton()->texture_resolve_multisample(rb->get_color_msaa(v), rb->get_internal_texture(v));
			}
		}

		if (ce_post_opaque_resolved_depth) {
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
			}
		}

		RENDER_TIMESTAMP("Process Post Opaque Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE, p_render_data);
	}

	if (debug_voxelgis) {
		Projection dc;
		dc.set_depth_correction(true);
		Projection cm = (dc * p_render_data->scene_data->cam_projection) * Projection(p_render_data->scene_data->cam_transform.affine_inverse());
		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(color_only_framebuffer);
		RD::get_singleton()->draw_command_begin_label("Debug VoxelGIs");
		for (int i = 0; i < (int)p_render_data->voxel_gi_instances->size(); i++) {
			gi.debug_voxel_gi((*p_render_data->voxel_gi_instances)[i], draw_list, color_only_framebuffer, cm, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_VOXEL_GI_LIGHTING, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_VOXEL_GI_EMISSION, 1.0);
		}
		RD::get_singleton()->draw_command_end_label();
		RD::get_singleton()->draw_list_end();
	}

	if (debug_sdfgi_probes) {
		Projection dc;
		dc.set_depth_correction(true);
		Projection cms[RendererSceneRender::MAX_RENDER_VIEWS];
		for (uint32_t v = 0; v < p_render_data->scene_data->view_count; v++) {
			cms[v] = (dc * p_render_data->scene_data->view_projection[v]) * Projection(p_render_data->scene_data->cam_transform.affine_inverse());
		}
		_debug_sdfgi_probes(rb, color_only_framebuffer, p_render_data->scene_data->view_count, cms);
	}

	if (draw_sky || draw_sky_fog_only) {
		RENDER_TIMESTAMP("Render Sky");

		RD::get_singleton()->draw_command_begin_label("Draw Sky");
		RD::DrawListID draw_list = RD::get_singleton()->draw_list_begin(color_only_framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 1.0f, 0u, p_render_data->render_region);

		sky.draw_sky(draw_list, rb, p_render_data->environment, color_only_framebuffer, time, sky_luminance_multiplier, sky_brightness_multiplier);

		RD::get_singleton()->draw_list_end();
		RD::get_singleton()->draw_command_end_label();
	}

	if (use_msaa) {
		RENDER_TIMESTAMP("Resolve MSAA");

		if (scene_state.used_screen_texture || using_separate_specular || ce_pre_transparent_resolved_color) {
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				RD::get_singleton()->texture_resolve_multisample(rb->get_color_msaa(v), rb->get_internal_texture(v));
			}
			if (using_separate_specular) {
				for (uint32_t v = 0; v < rb->get_view_count(); v++) {
					RD::get_singleton()->texture_resolve_multisample(rb_data->get_specular_msaa(v), rb_data->get_specular(v));
				}
			}
		}

		if (scene_state.used_depth_texture || scene_state.used_normal_texture || using_separate_specular || ce_needs_normal_roughness || ce_pre_transparent_resolved_depth) {
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
			}
		}
	}

	if (draw_sky && !is_reflection_probe && rb.is_valid() && (!use_msaa || scene_state.used_depth_texture || scene_state.used_normal_texture || using_separate_specular || ce_needs_normal_roughness || ce_pre_transparent_resolved_depth)) {
		// Where no sky shows, for the next frame's sky passes (with MSAA, when the depth was resolved above).
		sky.update_hidden_mask(rb, rb->get_depth_texture());
	}

	{
		RENDER_TIMESTAMP("Process Post Sky Compositor Effects");
		// Don't need to check for depth or color resolve here, we've already triggered it.
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_SKY, p_render_data);
	}

	if (using_separate_specular) {
		if (using_sss) {
			RENDER_TIMESTAMP("Sub-Surface Scattering");
			RD::get_singleton()->draw_command_begin_label("Process Sub-Surface Scattering");
			_process_sss(rb, p_render_data->scene_data->cam_projection);
			RD::get_singleton()->draw_command_end_label();
		}

		{
			//just mix specular back
			RENDER_TIMESTAMP("Merge Specular");
			copy_effects->merge_specular(color_only_framebuffer, rb_data->get_specular(), !use_msaa ? RID() : rb->get_internal_texture(), RID(), p_render_data->scene_data->view_count, p_render_data->render_region);
		}
	}

	if (using_separate_specular && is_environment(p_render_data->environment) && (environment_get_background(p_render_data->environment) == RSE::ENV_BG_CANVAS)) {
		// Canvas background mode does not clear the color buffer, but copies over it. If screen-space specular effects are enabled and the background is blank,
		// this results in ghosting due to the separate specular buffer copy. Need to explicitly clear the specular buffer once we're done with it to fix it.
		RENDER_TIMESTAMP("Clear Separate Specular (Canvas Background Mode)");
		Vector<Color> blank_clear_color;
		blank_clear_color.push_back(Color(0.0, 0.0, 0.0));
		RD::get_singleton()->draw_list_begin(rb_data->get_specular_only_fb(), RD::DRAW_CLEAR_ALL, blank_clear_color);
		RD::get_singleton()->draw_list_end();
	}

	if (!use_msaa && !is_reflection_probe && rb.is_valid() && rb->has_internal_texture() && rb->get_view_count() == 1 && rb->get_base_data_format() == RD::DATA_FORMAT_R16G16B16A16_SFLOAT) {
		// Fog volumes marched per pixel near the camera (FogVolume.pixel_distance), over the opaque scene and the sky,
		// before the screen copy so refraction sees them.
		Ref<RendererRD::Fog::VolumetricFog> pixel_fog = RendererRD::Fog::get_active(rb.ptr(), p_render_data->environment);
		if (pixel_fog.is_valid() && !pixel_fog->pixel_volumes.is_empty()) {
			RendererRD::Fog::get_singleton()->volumetric_fog_pixel_pass(pixel_fog, rb->get_internal_texture(), rb->get_depth_texture(), p_render_data->render_region != Rect2i() ? p_render_data->render_region.size : rb->get_internal_size());
		}
	}

	if (rb_data.is_valid() && using_upscaling) {
		// Make sure the upscaled texture is initialized, but not necessarily filled, before running screen copies
		// so it properly detect if a dedicated copy texture should be used.
		rb->ensure_upscaled();
	}

	if (scene_state.used_screen_texture || global_surface_data.screen_texture_used) {
		RENDER_TIMESTAMP("Copy Screen Texture");

		_render_buffers_ensure_screen_texture(p_render_data);

		if (scene_state.used_screen_texture) {
			// Copy screen texture to backbuffer so we can read from it
			_render_buffers_copy_screen_texture(p_render_data);
		}
	}

	if (scene_state.used_depth_texture || global_surface_data.depth_texture_used) {
		RENDER_TIMESTAMP("Copy Depth Texture");

		_render_buffers_ensure_depth_texture(p_render_data);

		if (scene_state.used_depth_texture) {
			// Copy depth texture to backbuffer so we can read from it
			_render_buffers_copy_depth_texture(p_render_data);
		}
	}

	// A multisampled depth that nothing resolved can't be tested.
	{
		const bool depth_resolved = !use_msaa || scene_state.used_depth_texture || scene_state.used_normal_texture || using_separate_specular || ce_needs_normal_roughness || ce_pre_transparent_resolved_depth;
		const bool test_depth = depth_resolved && !is_reflection_probe && rb_data.is_valid();
		visible_screen_readers.clear();
		const bool surfaces = test_depth && scene_state.used_screen_texture && rb->get_view_count() == 1 && _request_visible_screen_readers();
		if (surfaces || visible_draws->has_requests(render_scenario)) {
			_process_visible_draws(p_render_data, test_depth, p_render_data->render_region);
		}
	}

	{
		if (using_separate_specular) {
			// Our specular will be combined back in (and effects, subsurface scattering and/or ssr applied),
			// so if we've requested this, we need another copy.
			// Fairly unlikely scenario though.

			if (ce_pre_transparent_resolved_color) {
				for (uint32_t v = 0; v < rb->get_view_count(); v++) {
					RD::get_singleton()->texture_resolve_multisample(rb->get_color_msaa(v), rb->get_internal_texture(v));
				}
			}

			if (ce_pre_transparent_resolved_depth) {
				for (uint32_t v = 0; v < rb->get_view_count(); v++) {
					resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
				}
			}
		}

		RENDER_TIMESTAMP("Process Pre Transparent Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT, p_render_data);
	}

	if (scene_state.used_screen_texture && GLOBAL_GET_CACHED(bool, "rendering/transparency/refraction_second_layer") && rb_data.is_valid() && rb->has_internal_texture() && rb->get_view_count() == 1 && _has_refraction_layers()) {
		_render_refraction_second_layer(p_render_data, rb, rb_data, radiance_texture, samplers, color_pass_flags, reverse_cull, base_specialization, is_reflection_probe, screen_size, p_default_bg_color, frag_coord_scale);
	}

	RENDER_TIMESTAMP("Render 3D Transparent Pass");

	RD::get_singleton()->draw_command_begin_label("Render 3D Transparent Pass");

	p_render_data->scene_data->opaque_prepass_threshold = TRANSPARENT_PREPASS_THRESHOLD;
	p_render_data->scene_data->peel_flags = peel_screen_bound.is_valid() ? RenderSceneDataRD::PEEL_ACTIVE : 0;
	uint32_t transparent_pass_uniform_buffer_index = _setup_environment(p_render_data, is_reflection_probe, screen_size, screen_size, p_default_bg_color, false, false, false, frag_coord_scale);
	p_render_data->scene_data->peel_flags = 0;
	p_render_data->scene_data->opaque_prepass_threshold = 0.0f;

	rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, transparent_pass_uniform_buffer_index, true);
	peel_depth_bound = RID();
	peel_depth_second_bound = RID();
	peel_screen_bound = RID();
	peel_front_shade_bound = RID();

	{
		uint32_t transparent_color_pass_flags = (color_pass_flags | uint32_t(COLOR_PASS_FLAG_TRANSPARENT)) & ~uint32_t(COLOR_PASS_FLAG_SEPARATE_SPECULAR);
		// Motion vectors should not be overwritten by transparent objects, except those that ask
		// to (render_mode alpha_motion_vectors, such as strand hair): then the pass keeps the
		// motion vector target and only they write to it, blended by their alpha.
		bool alpha_motion_vectors = false;
		if (transparent_color_pass_flags & COLOR_PASS_FLAG_MOTION_VECTORS) {
			for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
				if (surf->flags & GeometryInstanceSurfaceDataCache::FLAG_ALPHA_MOTION_VECTORS) {
					alpha_motion_vectors = true;
					break;
				}
			}
		}
		if (!alpha_motion_vectors) {
			transparent_color_pass_flags &= ~uint32_t(COLOR_PASS_FLAG_MOTION_VECTORS);
		}

		RID alpha_framebuffer = rb_data.is_valid() ? rb_data->get_color_pass_fb(transparent_color_pass_flags) : color_only_framebuffer;
		RenderListParameters render_list_params(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].element_info.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, PASS_MODE_COLOR, transparent_color_pass_flags, rb_data.is_null(), p_render_data->directional_light_soft_shadows, rp_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, base_specialization, !is_reflection_probe);
		_draw_visible_screen_readers(render_list_params);
		_render_list_with_draw_list(&render_list_params, alpha_framebuffer, RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0u, p_render_data->render_region);
	}

	RD::get_singleton()->draw_command_end_label();

	if (scene_state.oit_pass_available && rb_data.is_valid() && render_list[RENDER_LIST_OIT].elements.size() > 0) {
		RENDER_TIMESTAMP("Render OIT Pass");
		RD::get_singleton()->draw_command_begin_label("Render OIT Pass");

		RID oit_rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_OIT, p_render_data, radiance_texture, samplers, transparent_pass_uniform_buffer_index, true);
		uint32_t oit_color_pass_flags = COLOR_PASS_FLAG_TRANSPARENT | COLOR_PASS_FLAG_OIT;
		RID oit_framebuffer = rb_data->get_oit_fb();
		RenderListParameters oit_list_params(render_list[RENDER_LIST_OIT].elements.ptr(), render_list[RENDER_LIST_OIT].element_info.ptr(), render_list[RENDER_LIST_OIT].elements.size(), reverse_cull, PASS_MODE_COLOR, oit_color_pass_flags, false, p_render_data->directional_light_soft_shadows, oit_rp_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, 1, 0, base_specialization);

		// accum clears to 0, revealage to 1.
		Vector<Color> oit_clear;
		oit_clear.push_back(Color(0, 0, 0, 0));
		// Nothing in front yet: revealage 1, or optical depth 0.
		oit_clear.push_back(SceneShaderForwardClustered::oit_extinction_revealage() ? Color(0, 0, 0, 0) : Color(1, 1, 1, 1));
		_render_list_with_draw_list(&oit_list_params, oit_framebuffer, RD::DrawFlags(RD::DRAW_CLEAR_COLOR_0 | RD::DRAW_CLEAR_COLOR_1), oit_clear, 0.0f, 0u, p_render_data->render_region);

		_composite_oit(rb_data);

		RD::get_singleton()->draw_command_end_label();
	}

	RENDER_TIMESTAMP("Resolve");

	RD::get_singleton()->draw_command_begin_label("Resolve");

	if (rb_data.is_valid() && use_msaa) {
		bool resolve_velocity_buffer = (using_taa || using_upscaling || ce_needs_motion_vectors) && rb->has_velocity_buffer(true);
		for (uint32_t v = 0; v < rb->get_view_count(); v++) {
			RD::get_singleton()->texture_resolve_multisample(rb->get_color_msaa(v), rb->get_internal_texture(v));
			resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);

			if (resolve_velocity_buffer) {
				RD::get_singleton()->texture_resolve_multisample(rb->get_velocity_buffer(true, v), rb->get_velocity_buffer(false, v));
			}
		}
	}

	RD::get_singleton()->draw_command_end_label();

	RD::get_singleton()->draw_command_begin_label("Copy Framebuffer for SSIL/SSR");
	if (using_ssil || using_ssr) {
		RENDER_TIMESTAMP("Copy Final Framebuffer (SSIL/SSR)");
		_copy_framebuffer_to_ss_effects(rb, using_ssil, using_ssr);
	}
	RD::get_singleton()->draw_command_end_label();

	{
		RENDER_TIMESTAMP("Process Post Transparent Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_TRANSPARENT, p_render_data);
	}

	if (rb_data.is_valid() && (using_upscaling || using_taa)) {
		_render_3d_upscaling(p_render_data, scale_type, using_taa, time_step, DLSSRRGuideBuffers());
	}

	if (rb_data.is_valid()) {
		_debug_draw_cluster(rb);

		RENDER_TIMESTAMP("Tonemap");

		_render_buffers_post_process_and_tonemap(p_render_data);
	}

	if (rb_data.is_valid()) {
		_render_buffers_debug_draw(p_render_data);

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_SDFGI && rb->has_custom_data(RB_SCOPE_SDFGI)) {
			Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
			Vector<RID> view_rids;

			// SDFGI renders at internal resolution, need to check if our debug correctly supports outputting upscaled.
			Size2i size = rb->get_internal_size();
			RID source_texture = rb->get_internal_texture();
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				view_rids.push_back(rb->get_internal_texture(v));
			}

			sdfgi->debug_draw(p_render_data->scene_data->view_count, p_render_data->scene_data->view_projection, p_render_data->scene_data->cam_transform, size.x, size.y, rb->get_render_target(), source_texture, view_rids);
		}
	}
}

void RenderForwardClustered::_render_buffers_debug_draw(const RenderDataRD *p_render_data) {
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());

	Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	RendererSceneRenderRD::_render_buffers_debug_draw(p_render_data);

	RID render_target = rb->get_render_target();

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_SSAO && rb->has_texture(RB_SCOPE_SSAO, RB_FINAL)) {
		RID final = rb->get_texture_slice(RB_SCOPE_SSAO, RB_FINAL, 0, 0);
		Size2i rtsize = texture_storage->render_target_get_size(render_target);
		copy_effects->copy_to_fb_rect(final, texture_storage->render_target_get_rd_framebuffer(render_target), Rect2(Vector2(), rtsize), false, true);
	}

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_SSIL && rb->has_texture(RB_SCOPE_SSIL, RB_FINAL)) {
		RID final = rb->get_texture_slice(RB_SCOPE_SSIL, RB_FINAL, 0, 0);
		Size2i rtsize = texture_storage->render_target_get_size(render_target);
		copy_effects->copy_to_fb_rect(final, texture_storage->render_target_get_rd_framebuffer(render_target), Rect2(Vector2(), rtsize), false, false);
	}

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_GI_BUFFER && rb->has_texture(RB_SCOPE_GI, RB_TEX_AMBIENT)) {
		Size2i rtsize = texture_storage->render_target_get_size(render_target);
		RID ambient_texture = rb->get_texture(RB_SCOPE_GI, RB_TEX_AMBIENT);
		RID reflection_texture = rb->get_texture(RB_SCOPE_GI, RB_TEX_REFLECTION);
		copy_effects->copy_to_fb_rect(ambient_texture, texture_storage->render_target_get_rd_framebuffer(render_target), Rect2(Vector2(), rtsize), false, false, false, true, reflection_texture, rb->get_view_count() > 1);
	}
}

void RenderForwardClustered::_render_shadow_set_copy(RID p_from, RID p_to, const Vector3 &p_to_pos, const Vector3 &p_size, uint32_t p_layer, int p_from_layer) {
	SceneState::ShadowPass &pass = scene_state.shadow_passes[scene_state.shadow_passes.size() - 1];
	pass.copy_from = p_from;
	pass.copy_to = p_to;
	pass.copy_to_pos = p_to_pos;
	pass.copy_size = p_size;
	pass.copy_layer = p_layer;
	pass.copy_from_layer = p_from_layer < 0 ? p_layer : uint32_t(p_from_layer);
}

void RenderForwardClustered::_render_shadow_add_copy(RID p_from, uint32_t p_from_layer, const Vector3 &p_from_pos, RID p_to, uint32_t p_to_layer, const Vector3 &p_to_pos, const Vector3 &p_size) {
	SceneState::ShadowPass pass;
	pass.element_from = 0;
	pass.element_count = 0;
	pass.pass_mode = PASS_MODE_SHADOW;
	pass.lod_distance_multiplier = 0.0;
	pass.screen_mesh_lod_threshold = 0.0;
	pass.clear_depth = false;
	pass.flip_cull = false;
	pass.uniform_buffer_index = 0;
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

// A pass that only clears a rectangle, before what is copied and drawn into it.
void RenderForwardClustered::_render_shadow_add_clear(RID p_framebuffer, const Rect2i &p_rect) {
	SceneState::ShadowPass pass;
	pass.element_from = 0;
	pass.element_count = 0;
	pass.pass_mode = PASS_MODE_SHADOW;
	pass.lod_distance_multiplier = 0.0;
	pass.screen_mesh_lod_threshold = 0.0;
	pass.framebuffer = p_framebuffer;
	pass.rect = p_rect;
	pass.clear_depth = true;
	pass.flip_cull = false;
	pass.uniform_buffer_index = 0;
	scene_state.shadow_passes.push_back(pass);
}

bool RenderForwardClustered::_shadow_single_pass_lamps() {
	// (the merged pass is drawn after the copies of every face's kept layer, which only the grouped order gives)
	return GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/positional_shadow/single_pass_lamps") && shadow_copies_grouped();
}

// Single-pass lamps, the omni lights' cubes: their faces side by side in one texture, drawn in one pass, then copied into
// each light's cube and from there into the atlas as when a cube is drawn face by face.
void RenderForwardClustered::_render_cube_shadows_merged(RenderDataRD *p_render_data, float p_lod_distance_multiplier, const Size2i &p_viewport_size) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	struct Lamp {
		uint32_t from;
		int side;
		bool operator<(const Lamp &p_other) const { return side != p_other.side ? side > p_other.side : from < p_other.from; }
	};
	const auto draw_faces = [&](uint32_t p_from) {
		for (uint32_t i = p_from; i < p_from + 6; i++) {
			const RenderShadowData &shadow = p_render_data->render_shadows[p_render_data->cube_shadows[i]];
			_render_shadow_pass(shadow.light, p_render_data->shadow_atlas, shadow.pass, shadow.instances, p_lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, true, true, true, p_render_data->render_info, p_viewport_size, p_render_data->scene_data->cam_transform, &shadow);
		}
	};
	LocalVector<Lamp> lamps;
	for (uint32_t i = 0; i + 6 <= p_render_data->cube_shadows.size(); i += 6) {
		const int side = light_storage->shadow_atlas_get_light_instance_size(p_render_data->shadow_atlas, p_render_data->render_shadows[p_render_data->cube_shadows[i]].light) / 2;
		if (side <= 0 || side * 3 > SHADOW_LAMP_FACES_SIZE) {
			draw_faces(i); // Six of its faces don't fit the texture.
		} else {
			lamps.push_back({ i, side });
		}
	}
	lamps.sort();
	uint32_t at = 0;
	while (at < lamps.size()) {
		// Rows of faces, the largest first; what doesn't fit goes into another round.
		shadow_lamp_faces.rects.clear();
		shadow_lamp_faces.lamps.clear();
		shadow_lamp_faces.next = 0;
		Point2i cursor;
		int row = 0;
		Size2i used;
		uint32_t to = at;
		for (; to < lamps.size() && shadow_lamp_faces.rects.size() + 6 <= SHADOW_VIEWS_MAX; to++) {
			const uint32_t rects_before = shadow_lamp_faces.rects.size();
			const int side = lamps[to].side;
			for (int face = 0; face < 6; face++) {
				if (cursor.x + side > SHADOW_LAMP_FACES_SIZE) {
					cursor = Point2i(0, cursor.y + row);
					row = 0;
				}
				if (cursor.y + side > SHADOW_LAMP_FACES_SIZE) {
					break;
				}
				shadow_lamp_faces.rects.push_back(Rect2i(cursor, Size2i(side, side)));
				cursor.x += side;
				row = MAX(row, side);
			}
			if (shadow_lamp_faces.rects.size() < rects_before + 6) {
				shadow_lamp_faces.rects.resize(rects_before);
				break;
			}
		}
		for (const Rect2i &rect : shadow_lamp_faces.rects) {
			used = used.max(rect.get_end());
		}
		light_storage->get_lamp_faces(used, shadow_lamp_faces.texture, shadow_lamp_faces.framebuffer);

		shadow_lamp_faces.active = true;
		_render_shadow_begin();
		for (uint32_t i = at; i < to; i++) {
			draw_faces(lamps[i].from);
		}
		shadow_lamp_faces.active = false;
		_render_shadow_process();
		_render_shadow_end();

		for (uint32_t i = 0; i < shadow_lamp_faces.lamps.size(); i++) {
			const ShadowLampFaces::Lamp &lamp = shadow_lamp_faces.lamps[i];
			for (int face = 0; face < 6; face++) {
				const Rect2i &rect = shadow_lamp_faces.rects[i * 6 + face];
				RD::get_singleton()->texture_copy(shadow_lamp_faces.texture, lamp.cube, Vector3(rect.position.x, rect.position.y, 0), Vector3(), Vector3(rect.size.x, rect.size.y, 1), 0, 0, 0, face);
			}
			_render_shadow_cube_to_atlas(lamp.light, lamp.cube, lamp.atlas_fb, lamp.atlas_rect, lamp.second_half, lamp.atlas_size, lamp.z_near, lamp.z_far);
		}
		at = to;
	}
}

void RenderForwardClustered::_render_shadow_cube_to_atlas(RID p_light, RID p_cube, RID p_atlas_fb, const Rect2i &p_atlas_rect, const Vector2i &p_second_half, uint32_t p_atlas_size, float p_z_near, float p_z_far) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	//reblit
	Rect2 atlas_rect_norm = p_atlas_rect;
	atlas_rect_norm.position /= float(p_atlas_size);
	atlas_rect_norm.size /= float(p_atlas_size);
	copy_effects->copy_cubemap_to_dp(p_cube, p_atlas_fb, atlas_rect_norm, p_atlas_rect.size, p_z_near, p_z_far, false);
	atlas_rect_norm.position += Vector2(p_second_half) * atlas_rect_norm.size;
	copy_effects->copy_cubemap_to_dp(p_cube, p_atlas_fb, atlas_rect_norm, p_atlas_rect.size, p_z_near, p_z_far, true);

	//restore transform so it can be properly used
	light_storage->light_instance_set_shadow_transform(p_light, Projection(), light_storage->light_instance_get_base_transform(p_light), p_z_far, 0, 0, 0);
}

void RenderForwardClustered::_render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier, float p_screen_mesh_lod_threshold, bool p_open_pass, bool p_close_pass, bool p_clear_region, RenderingServerTypes::RenderInfo *p_render_info, const Size2i &p_viewport_size, const Transform3D &p_main_cam_transform, const RendererSceneRender::RenderShadowData *p_shadow_data) {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	ERR_FAIL_COND(!light_storage->owns_light_instance(p_light));

	RID base = light_storage->light_instance_get_base_light(p_light);

	Rect2i atlas_rect;
	uint32_t atlas_size = 1;
	RID atlas_fb;

	bool reverse_cull_face = light_storage->light_get_reverse_cull_face_mode(base);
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

				if (p_pass == 0 && !shadow_lamp_faces.active) {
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

	const bool cached = p_shadow_data && p_shadow_data->cached;
	const bool directional = light_storage->light_get_type(base) == RSE::LIGHT_DIRECTIONAL;
	// Single-pass lamps: a face of the merged pass over p_framebuffer's faces, its still casters' layer copied in first.
	const auto add_lamp_view = [&](RID p_framebuffer, const Rect2i &p_rect, RID p_layer, int p_layer_face, RID p_texture) {
		if (cached) {
			_render_shadow_add_copy(p_layer, p_layer_face, Vector3(), p_texture, 0, Vector3(p_rect.position.x, p_rect.position.y, 0), Vector3(p_rect.size.x, p_rect.size.y, 1));
			scene_state.shadow_passes[scene_state.shadow_passes.size() - 1].copy_to_atlas = true;
		} else {
			_render_shadow_add_clear(p_framebuffer, p_rect);
		}
		ShadowViewPending view;
		view.thin_caster_push = thin_caster_push;
		view.light = p_light;
		view.framebuffer = p_framebuffer;
		view.rect = p_rect;
		view.instances = cached ? &p_shadow_data->dynamic_instances : &p_instances;
		view.projection = light_projection;
		view.transform = light_transform;
		view.zfar = zfar;
		view.reverse_cull_face = reverse_cull_face;
		view.use_pancake = use_pancake;
		view.flip_y = flip_y;
		view.lod_distance_multiplier = p_lod_distance_multiplier;
		view.screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
		view.render_info = p_render_info;
		view.viewport_size = p_viewport_size;
		view.main_cam_transform = p_main_cam_transform;
		view.moving_casters = cached;
		view.own_target = render_cubemap;
		shadow_lamp_pending.push_back(view);
	};
	// Step 5f: this cascade's receiver mask, for the casters that may be culled to it (those that move when cached).
	uint32_t receiver_mask = 0xFFFFFFFF;
	for (uint32_t i = 0; directional && p_shadow_data && i < mm_cull.receiver_mask_owner.size(); i++) {
		if (mm_cull.receiver_mask_owner[i] == p_shadow_data) {
			receiver_mask = i;
		}
	}
	if (directional && cached) {
		// A cached cascade (docs/ideas/shadow-caching.md): its still casters' layer in one of the light's pooled textures
		// (`cache_layer`), drawn whole when asked or just made; else scrolled within itself (through the light's scratch
		// texture) and only its changed pages drawn. Then the layer is copied into the cascade's rect and what moves drawn over it there.
		// The layer's casters take their mesh LOD from the cascade's texels only (the camera's distance is left
		// out, lod multiplier 0), so pages drawn frames apart match.
		RID directional_texture = light_storage->directional_shadow_get_texture();
		light_storage->light_instance_ensure_cascade_cache(p_light, atlas_rect.size, light_storage->directional_shadow_get_depth_format());
		ShadowViewPending view;
		view.thin_caster_push = thin_caster_push;
		view.light = p_light;
		view.framebuffer = render_fb;
		view.rect = atlas_rect;
		view.projection = light_projection;
		view.transform = light_transform;
		view.zfar = zfar;
		view.reverse_cull_face = reverse_cull_face;
		view.use_pancake = use_pancake;
		view.flip_y = flip_y;
		view.lod_distance_multiplier = p_lod_distance_multiplier;
		view.screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
		view.render_info = p_render_info;
		view.viewport_size = p_viewport_size;
		view.main_cam_transform = p_main_cam_transform;
		if (p_shadow_data->mover_save || p_shadow_data->mover_restore || p_shadow_data->mover_instances.size() > 0) {
			ShadowMoversPending movers;
			movers.view = view;
			movers.view.instances = &p_shadow_data->mover_instances;
			movers.cascade = p_pass;
			movers.save = p_shadow_data->mover_save;
			movers.restore = p_shadow_data->mover_restore;
			shadow_movers_pending.push_back(movers);
		}
		if (p_shadow_data->movers_only) {
			return; // Kept: the atlas holds the rest.
		}
		const int which = p_shadow_data->cache_layer;
		const bool made = light_storage->light_instance_take_cascade_cache_fresh(p_light, which);
		// The clip space of a projection over the layer scaled and moved so `p_rect` (texels) fills it, depth
		// untouched: drawn into that rectangle, its texels fall where the whole layer's would.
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
			_render_shadow_append(layer_fb, p_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, 0.0, p_screen_mesh_lod_threshold, Rect2i(Point2i(), atlas_rect.size), flip_y, true, p_open_pass, false, p_render_info, p_viewport_size, p_main_cam_transform);
		} else {
			if (p_shadow_data->scroll && p_shadow_data->copy_size.x > 0 && p_shadow_data->copy_size.y > 0) {
				const RID from = light_storage->light_instance_get_cascade_cache(p_light, p_shadow_data->copy_layer);
				const RID to = light_storage->light_instance_get_cascade_cache(p_light, which);
				const Vector3 copy_size(p_shadow_data->copy_size.x, p_shadow_data->copy_size.y, 1);
				if (from == to) {
					// Within one texture: what both windows share out to the scratch texture and back, moved (a copy's
					// source and destination may not overlap in one image).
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
				_render_shadow_append(layer_fb, p_shadow_data->redraw_instances[r], to_rect(rect) * light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, 0.0, p_screen_mesh_lod_threshold, rect, flip_y, true, false, false, p_render_info, p_viewport_size, p_main_cam_transform);
			}
		}
		if (p_shadow_data->build_layer >= 0 && p_shadow_data->build_rect.size.x > 0 && p_shadow_data->build_rect.size.y > 0) {
			// A band of the layer being made ahead for the light's new axes, in the same way.
			const Rect2i &rect = p_shadow_data->build_rect;
			// Its first band is what fills it: made now or not, it is no longer fresh.
			light_storage->light_instance_take_cascade_cache_fresh(p_light, p_shadow_data->build_layer);
			_render_shadow_append(light_storage->light_instance_get_cascade_cache_fb(p_light, p_shadow_data->build_layer), p_shadow_data->build_instances, to_rect(rect) * p_shadow_data->build_projection, p_shadow_data->build_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, 0.0, p_screen_mesh_lod_threshold, rect, flip_y, true, false, false, p_render_info, p_viewport_size, p_main_cam_transform);
		}
		static const bool single_pass = GLOBAL_GET("rendering/lights_and_shadows/directional_shadow/single_pass_cascades");
		if (single_pass) {
			// Single-pass cascades: the layer copied in now, what moves drawn with the light's other cascades in one
			// pass when the shadows are processed (_render_shadow_flush_views()).
			_render_shadow_add_copy(light_storage->light_instance_get_cascade_cache(p_light, which), 0, Vector3(), directional_texture, 0, Vector3(atlas_rect.position.x, atlas_rect.position.y, 0), Vector3(atlas_rect.size.x, atlas_rect.size.y, 1));
			scene_state.shadow_passes[scene_state.shadow_passes.size() - 1].copy_to_atlas = true;
			view.instances = &p_shadow_data->dynamic_instances;
			view.receiver_mask = receiver_mask;
			shadow_view_pending.push_back(view);
		} else {
			mm_cull.view_receiver_mask = receiver_mask;
			_render_shadow_append(render_fb, p_shadow_data->dynamic_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, false, false, p_close_pass, p_render_info, p_viewport_size, p_main_cam_transform);
			mm_cull.view_receiver_mask = 0xFFFFFFFF;
			_render_shadow_set_copy(light_storage->light_instance_get_cascade_cache(p_light, which), directional_texture, Vector3(atlas_rect.position.x, atlas_rect.position.y, 0), Vector3(atlas_rect.size.x, atlas_rect.size.y, 1), 0, 0);
		}
	} else if (render_cubemap && shadow_lamp_faces.active) {
		// Single-pass lamps: this face's square of the shared texture gets the still casters' layer (or is cleared), and
		// what moves waits for the pass over every lamp's faces. The caller copies the squares back into the cube.
		const Rect2i rect = shadow_lamp_faces.rects[shadow_lamp_faces.next++];
		const int side = rect.size.x;
		if (cached) {
			// (a cube is made once for its six faces: each is fresh until drawn)
			light_storage->light_instance_ensure_shadow_cache(p_light, Size2i(side, side), light_storage->get_cubemap_depth_format(), true);
			const bool made = light_storage->light_instance_take_shadow_cache_fresh(p_light, p_pass);
			if (made || p_shadow_data->static_redraw) {
				shadow_lamp_layer = true;
				_render_shadow_append(light_storage->light_instance_get_shadow_cache_fb(p_light, p_pass), p_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, true, true, true, p_render_info, p_viewport_size, p_main_cam_transform);
				shadow_lamp_layer = false;
			}
		}
		add_lamp_view(shadow_lamp_faces.framebuffer, rect, light_storage->light_instance_get_shadow_cache(p_light), p_pass, shadow_lamp_faces.texture);
		if (finalize_cubemap) {
			shadow_lamp_faces.lamps.push_back({ p_light, render_texture, atlas_fb, atlas_rect, dual_paraboloid_offset, atlas_size, float(light_projection.get_z_near()), zfar });
		}
		return;
	} else if (render_cubemap && cached) {
		// The still casters into the light's own cube when they changed (or it was just made),
		// then that face copied into the shared cube and what moves drawn over it.
		const int side = RD::get_singleton()->texture_get_format(render_texture).width;
		// (a cube is made once for its six faces: each face is fresh until drawn, or a resized cube kept five faces
		// never drawn)
		light_storage->light_instance_ensure_shadow_cache(p_light, Size2i(side, side), light_storage->get_cubemap_depth_format(), true);
		const bool made = light_storage->light_instance_take_shadow_cache_fresh(p_light, p_pass);
		if (made || p_shadow_data->static_redraw) {
			shadow_lamp_layer = true;
			_render_shadow_append(light_storage->light_instance_get_shadow_cache_fb(p_light, p_pass), p_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, true, true, true, p_render_info, p_viewport_size, p_main_cam_transform);
			shadow_lamp_layer = false;
		}
		mm_cull.lamp_moving_casters = true;
		_render_shadow_append(render_fb, p_shadow_data->dynamic_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, false, false, true, p_render_info, p_viewport_size, p_main_cam_transform);
		mm_cull.lamp_moving_casters = false;
		_render_shadow_set_copy(light_storage->light_instance_get_shadow_cache(p_light), render_texture, Vector3(), Vector3(side, side, 1), p_pass);
	} else if (render_cubemap) {
		//rendering to cubemap
		_render_shadow_append(render_fb, p_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2(), false, true, true, true, p_render_info, p_viewport_size, p_main_cam_transform);
	}
	if (render_cubemap) {
		if (finalize_cubemap) {
			_render_shadow_process();
			_render_shadow_end();
			_render_shadow_cube_to_atlas(p_light, render_texture, atlas_fb, atlas_rect, dual_paraboloid_offset, atlas_size, light_projection.get_z_near(), zfar);
		}

	} else if (directional && cached) {
		// drawn above
	} else if (cached && !using_dual_paraboloid && p_shadow_atlas.is_valid()) {
		// A spot: the still casters into the light's own square when they changed, then the
		// square copied into the atlas and what moves drawn over it there.
		RID atlas_texture = light_storage->shadow_atlas_get_texture(p_shadow_atlas);
		const bool made = light_storage->light_instance_ensure_shadow_cache(p_light, atlas_rect.size, RD::get_singleton()->texture_get_format(atlas_texture).format, false);
		if (made || p_shadow_data->static_redraw) {
			shadow_lamp_layer = true;
			_render_shadow_append(light_storage->light_instance_get_shadow_cache_fb(p_light, 0), p_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, Rect2i(Point2i(), atlas_rect.size), flip_y, true, p_open_pass, false, p_render_info, p_viewport_size, p_main_cam_transform);
			shadow_lamp_layer = false;
		}
		if (_shadow_single_pass_lamps()) {
			add_lamp_view(render_fb, atlas_rect, light_storage->light_instance_get_shadow_cache(p_light), 0, atlas_texture);
			return;
		}
		mm_cull.lamp_moving_casters = true;
		_render_shadow_append(render_fb, p_shadow_data->dynamic_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, false, false, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, false, false, p_close_pass, p_render_info, p_viewport_size, p_main_cam_transform);
		mm_cull.lamp_moving_casters = false;
		_render_shadow_set_copy(light_storage->light_instance_get_shadow_cache(p_light), atlas_texture, Vector3(atlas_rect.position.x, atlas_rect.position.y, 0), Vector3(atlas_rect.size.x, atlas_rect.size.y, 1), 0);
	} else if (!render_cubemap && !directional && !using_dual_paraboloid && _shadow_single_pass_lamps()) {
		add_lamp_view(render_fb, atlas_rect, RID(), 0, RID());
	} else if (!render_cubemap) {
		//render shadow
		// A directional cascade drawn for this frame alone: all its casters may be culled to its receivers.
		mm_cull.view_receiver_mask = directional ? receiver_mask : 0xFFFFFFFF;
		_render_shadow_append(render_fb, p_instances, light_projection, light_transform, zfar, 0, 0, reverse_cull_face, using_dual_paraboloid, using_dual_paraboloid_flip, use_pancake, p_lod_distance_multiplier, p_screen_mesh_lod_threshold, atlas_rect, flip_y, p_clear_region, p_open_pass, p_close_pass, p_render_info, p_viewport_size, p_main_cam_transform);
		mm_cull.view_receiver_mask = 0xFFFFFFFF;
	}
}

void RenderForwardClustered::_render_shadow_begin() {
	scene_state.shadow_passes.clear();
	scene_state.shadow_views_used = 0;
	shadow_view_pending.clear();
	shadow_lamp_pending.clear();
	shadow_movers_pending.clear();
	RD::get_singleton()->draw_command_begin_label("Shadow Setup");
	_update_render_base_uniform_set();

	render_list[RENDER_LIST_SECONDARY].clear();
	secondary_list_frame = RD::get_singleton()->get_frames_drawn();
	// No need to reset scene_state.curr_gpu_ptr or scene_state.instance_buffer[RENDER_LIST_SECONDARY]
	// because _fill_instance_data will do that if it detects p_offset == 0u.
}

// The LOD a shadow view's casters take (_fill_render_list(), _mm_cull_set_view()): the coarser of the camera's and the
// one whose error fits the shadow map's own texel, since detail finer than a texel cannot show in the shadow. The camera's
// LOD test compares an error over (distance x multiplier) with the threshold over the view's width in pixels, so the
// distance that lets an error of the threshold in texels pass is, for
// - a directional cascade (orthographic, one texel size everywhere): its width x view width / cascade texels, a floor;
// - a lamp (perspective, texels growing with the distance from it): that distance x its own LOD multiplier x view width /
//   texels, as Unreal picks a local light's shadow detail (docs/ideas/lamp-shadow-lod.md).
void RenderForwardClustered::_shadow_texel_lod(RenderSceneDataRD &r_scene_data, const Projection &p_projection, const Transform3D &p_transform, bool p_dual_paraboloid, int p_texels, int p_view_width, float p_screen_mesh_lod_threshold) {
	r_scene_data.screen_mesh_lod_threshold = 0.0f;
	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DISABLE_LOD) {
		return;
	}
	r_scene_data.screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
	const bool shadow_texel_lod = GLOBAL_GET_CACHED(bool, "rendering/mesh_lod/lod_change/shadow_texel_lod");
	if (!shadow_texel_lod || p_texels <= 0 || p_view_width <= 0) {
		return;
	}
	if (p_screen_mesh_lod_threshold <= 0.0f) {
		// The camera draws full meshes (Viewport.mesh_lod_threshold 0, or the quality ladder's top): it asks for no detail a
		// texel hides either, so the shadow's own test still holds, without the camera's distance.
		r_scene_data.screen_mesh_lod_threshold = 1.0f / float(p_view_width);
		r_scene_data.lod_distance_multiplier = 0.0f;
	}
	// A whole mesh changes at a discrete level, so its shadow's outline moves by up to the error everywhere: half a texel,
	// which the shadow filter blurs over. A cascade under the camera's own LOD keeps the full threshold it had.
	const bool half_texel = p_screen_mesh_lod_threshold <= 0.0f || p_dual_paraboloid || !p_projection.is_orthogonal();
	const float levels = half_texel ? 0.5f : 1.0f;
	r_scene_data.shadow_cluster_lod_scale = 1.0f / levels;
	if (shadow_lamp_layer) {
		// Kept while the camera moves: its detail must not be the distance the camera had when it was drawn.
		r_scene_data.lod_distance_multiplier = 0.0f;
	}
	const float to_texels = float(p_view_width) / float(p_texels);
	if (p_dual_paraboloid) {
		// (x, y) = v.xy / (1 + |v.z|) over the hemisphere: finest at the rim, where a radian covers half the map's width, as
		// a 90 degree perspective gives it straight ahead (LOD multiplier 2).
		r_scene_data.shadow_lod_eye = p_transform.origin;
		r_scene_data.shadow_lod_multiplier = 2.0f * to_texels * levels;
	} else if (p_projection.is_orthogonal()) {
		r_scene_data.shadow_lod_floor = p_projection.get_lod_multiplier() * to_texels * levels;
	} else {
		r_scene_data.shadow_lod_eye = p_transform.origin;
		r_scene_data.shadow_lod_multiplier = p_projection.get_lod_multiplier() * to_texels * levels;
	}
}

void RenderForwardClustered::_render_shadow_append(RID p_framebuffer, const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform, float p_zfar, float p_bias, float p_normal_bias, bool p_reverse_cull_face, bool p_use_dp, bool p_use_dp_flip, bool p_use_pancake, float p_lod_distance_multiplier, float p_screen_mesh_lod_threshold, const Rect2i &p_rect, bool p_flip_y, bool p_clear_region, bool p_begin, bool p_end, RenderingServerTypes::RenderInfo *p_render_info, const Size2i &p_viewport_size, const Transform3D &p_main_cam_transform) {
	SceneState::ShadowPass shadow_pass;

	RenderSceneDataRD scene_data;
	scene_data.flip_y = !p_flip_y; // Q: Why is this inverted? Do we assume flip in shadow logic?
	scene_data.cam_projection = p_projection;
	scene_data.cam_transform = p_transform;
	scene_data.view_projection[0] = p_projection;
	scene_data.z_far = p_zfar;
	scene_data.z_near = 0.0;
	scene_data.lod_distance_multiplier = p_lod_distance_multiplier;
	scene_data.shadow_layer_kept = p_lod_distance_multiplier == 0.0f;
	scene_data.dual_paraboloid_side = p_use_dp_flip ? -1 : 1;
	scene_data.opaque_prepass_threshold = 0.1f;
	scene_data.time = time;
	scene_data.time_step = time_step;
	scene_data.main_cam_transform = p_main_cam_transform;
	scene_data.shadow_pass = true;
	scene_data.thin_caster_push = thin_caster_push;
	scene_data.dice_spacing_per_metre = raster_dice_spacing_per_metre;
	scene_data.dice_spacing = raster_dice_spacing;
	memcpy(scene_data.dice_fade, raster_dice_fade, sizeof(raster_dice_fade));
	memcpy(scene_data.dice_off_view, raster_dice_off_view, sizeof(raster_dice_off_view));

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.cluster_size = 1;
	render_data.cluster_max_elements = 32;
	render_data.instances = &p_instances;
	render_data.render_info = p_render_info;

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_framebuffer);
	Size2i viewport_size = p_rect.size;
	if (viewport_size == Size2()) {
		viewport_size = screen_size;
	}
	// SHADOW_TEXEL: a page or band draw's projection is the cascade's rescaled into its rectangle, so this is the
	// cascade's own texel in every draw. 0 with the thinning off, so the blades are not widened for it.
	const bool shadow_thinning = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_thinning");
	scene_data.shadow_texel = (shadow_thinning && p_projection.is_orthogonal() && viewport_size.x > 0 && p_projection.columns[0][0] != 0.0f) ? float(2.0 / (double(p_projection.columns[0][0]) * viewport_size.x)) : 0.0f;
	scene_data.set_dither_origin(p_projection, p_transform, Rect2i(p_rect.position, viewport_size));
	uint32_t uniform_buffer_index = _setup_environment(&render_data, true, screen_size, viewport_size, Color(), false, false, p_use_pancake);

	_shadow_texel_lod(scene_data, p_projection, p_transform, p_use_dp, viewport_size.x, p_viewport_size.x, p_screen_mesh_lod_threshold);

	PassMode pass_mode = p_use_dp ? PASS_MODE_SHADOW_DP : PASS_MODE_SHADOW;

	uint32_t render_list_from = render_list[RENDER_LIST_SECONDARY].elements.size();
	{
		FRAME_CPU_SCOPE(SHADOW_LIST);
		_fill_render_list(RENDER_LIST_SECONDARY, &render_data, pass_mode, false, false, false, true);
	}
	if (shadow_append_pages_only) {
		// What a merged lamp pass left to this one.
		_pages_set_view(p_projection, p_transform, float(p_rect.size.y), MAX(p_projection.get_z_near(), 0.001f), scene_data.main_cam_transform.origin);
		LocalVector<GeometryInstanceSurfaceDataCache *> &elements = render_list[RENDER_LIST_SECONDARY].elements;
		uint32_t kept = render_list_from;
		for (uint32_t i = render_list_from; i < elements.size(); i++) {
			if (_pages_wanted(elements[i])) {
				elements[kept++] = elements[i];
			}
		}
		elements.resize(kept);
	}
	uint32_t render_list_size = render_list[RENDER_LIST_SECONDARY].elements.size() - render_list_from;
	{
		FRAME_CPU_SCOPE(SHADOW_SORT);
		render_list[RENDER_LIST_SECONDARY].sort_by_key_range(render_list_from, render_list_size);
	}
	if (!p_use_dp) {
		_mm_cull_set_view(p_projection, p_transform, true, &scene_data);
		if (page_raster) {
			// The cut in the light's own projection: a group's error against the shadow map's texels (Nanite's
			// virtual shadow maps cut per shadow view the same way).
			_pages_set_view(p_projection, p_transform, float(p_rect.size.y), MAX(p_projection.get_z_near(), 0.001f), scene_data.main_cam_transform.origin);
		}
	} else if (page_raster) {
		// A dual paraboloid half: (x, y) = v.xy / (1 + |v.z|) over the hemisphere maps a radian to between a quarter
		// (straight ahead) and half (at the rim) of the half's size, so a perspective of y scale 1 (half the size per
		// unit) is its finest point: the cut never goes coarser than a texel anywhere on the half.
		Projection rim;
		rim.set_perspective(90.0, 1.0, MAX(p_projection.get_z_near(), 0.001f), MAX(p_projection.get_z_far(), 0.01f));
		_pages_set_view(rim, p_transform, float(p_rect.size.y), MAX(p_projection.get_z_near(), 0.001f), scene_data.main_cam_transform.origin);
	}
	{
		FRAME_CPU_SCOPE(SHADOW_INSTANCES);
		_fill_instance_data(RENDER_LIST_SECONDARY, p_render_info ? p_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW] : (int *)nullptr, render_list_from, render_list_size, false);
	}
	_mm_cull_clear_view();
	if (page_raster) {
		page_raster->clear_view();
	}

	{
		//regular forward for now
		bool flip_cull = p_use_dp_flip;
		if (p_flip_y) {
			flip_cull = !flip_cull;
		}

		if (p_reverse_cull_face) {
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
		shadow_pass.near_casters = !p_use_dp && RenderGeometryInstanceBase::shadow_view_has_near_casters(p_instances, p_projection, p_transform);
		if (p_projection.is_orthogonal() && p_rect.size.x > 0) {
			shadow_pass.texel = 2.0f / (Math::abs(float(p_projection.columns[0][0])) * float(p_rect.size.x));
		}

		shadow_pass.uniform_buffer_index = uniform_buffer_index;

		scene_state.shadow_passes.push_back(shadow_pass);
	}
}

void RenderForwardClustered::_render_shadow_process() {
	RenderingDevice *rd = RenderingDevice::get_singleton();
	_render_shadow_flush_views(); // Single-pass cascades: their passes, before the cull jobs and instances are sent.
	_render_shadow_flush_movers();
	FRAME_CPU_SCOPE(SHADOW_SETS);
	_mm_cull_dispatch(true); // Every shadow view's MultiMesh jobs, before any shadow draws.
	_pages_dispatch(); // And their page jobs.
	if (scene_state.instance_buffer[RENDER_LIST_SECONDARY].get_size(0u) > 0u) {
		rd->buffer_flush(scene_state.instance_buffer[RENDER_LIST_SECONDARY]._get(0u));
	}

	//render shadows one after the other, so this can be done un-barriered and the driver can optimize (as well as allow us to run compute at the same time)

	for (uint32_t i = 0; i < scene_state.shadow_passes.size(); i++) {
		//render passes need to be configured after instance buffer is done, since they need the latest version
		SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
		if (shadow_pass.copy_only) {
			continue;
		}
		shadow_views_bind = shadow_pass.shadow_views >= 0 ? scene_state.shadow_views_buffers[shadow_pass.shadow_views] : RID();
		shadow_records_bind = shadow_pass.shadow_records ? scene_state.shadow_records_buffers[shadow_pass.shadow_views].buffer : RID();
		shadow_pass.rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), shadow_pass.uniform_buffer_index, false);
		shadow_views_bind = RID();
		shadow_records_bind = RID();
	}

	RD::get_singleton()->draw_command_end_label();
}
bool RenderForwardClustered::shadow_copies_grouped() {
	static const String env = OS::get_singleton()->get_environment("RD_SHADOW_COPIES_GROUPED");
	return env.is_empty() ? GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/group_shadow_cache_copies") : env.to_int() != 0;
}

// Single-pass cascades (docs/ideas/shadow-caching.md): ShadowViews buffers, one per merged pass this frame.
RID RenderForwardClustered::_shadow_views_buffer(uint32_t p_index) {
	const uint32_t size = SHADOW_VIEWS_HEADER + SHADOW_VIEWS_MAX * RenderSceneDataRD::get_scene_data_size_bytes();
	while (scene_state.shadow_views_buffers.size() <= p_index) {
		RID buffer = RD::get_singleton()->storage_buffer_create(size);
		RD::get_singleton()->set_resource_name(buffer, "Shadow Views");
		scene_state.shadow_views_buffers.push_back(buffer);
	}
	return scene_state.shadow_views_buffers[p_index];
}

// Per ShadowViews buffer of a lamps' pass, its elements' records.
RID RenderForwardClustered::_shadow_records_buffer(uint32_t p_index, uint32_t p_records) {
	while (scene_state.shadow_records_buffers.size() <= p_index) {
		scene_state.shadow_records_buffers.push_back({});
	}
	SceneState::ShadowRecords &records = scene_state.shadow_records_buffers[p_index];
	if (records.capacity < p_records) {
		if (records.buffer.is_valid()) {
			RD::get_singleton()->free_rid(records.buffer);
		}
		records.capacity = Math::next_power_of_2(MAX(p_records, 1024u));
		records.buffer = RD::get_singleton()->storage_buffer_create(records.capacity * sizeof(uint32_t));
		RD::get_singleton()->set_resource_name(records.buffer, "Shadow Records");
	}
	return records.buffer;
}

void RenderForwardClustered::_render_shadow_flush_views() {
	// One pass per light, over the cascades it gathered in order.
	uint32_t from = 0;
	while (from < shadow_view_pending.size()) {
		uint32_t to = from + 1;
		while (to < shadow_view_pending.size() && shadow_view_pending[to].light == shadow_view_pending[from].light && shadow_view_pending[to].framebuffer == shadow_view_pending[from].framebuffer && to - from < RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES) {
			to++;
		}
		_render_shadow_append_views(shadow_view_pending.ptr() + from, to - from);
		from = to;
	}
	shadow_view_pending.clear();

	// And one per framebuffer over the lamp faces it holds, those that cull the same way.
	from = 0;
	while (from < shadow_lamp_pending.size()) {
		uint32_t to = from + 1;
		const bool flip = shadow_lamp_pending[from].reverse_cull_face != shadow_lamp_pending[from].flip_y;
		for (uint32_t i = to; i < shadow_lamp_pending.size() && to - from < SHADOW_VIEWS_MAX; i++) {
			if (shadow_lamp_pending[i].framebuffer == shadow_lamp_pending[from].framebuffer && (shadow_lamp_pending[i].reverse_cull_face != shadow_lamp_pending[i].flip_y) == flip) {
				SWAP(shadow_lamp_pending[i], shadow_lamp_pending[to]);
				to++;
			}
		}
		_render_shadow_append_lamps(shadow_lamp_pending.ptr() + from, to - from);
		from = to;
	}
	shadow_lamp_pending.clear();
}

// The cascades kept for some frames (docs/ideas/shadow-caching.md, "Swaying casters kept"): a copy of each without what goes
// places, made once after it is drawn and put back before the next frame's, then what goes places over it, one pass for all.
void RenderForwardClustered::_render_shadow_flush_movers() {
	if (shadow_movers_pending.is_empty()) {
		return;
	}
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	const uint32_t from = scene_state.shadow_passes.size();
	const RID atlas = light_storage->directional_shadow_get_texture();
	for (const ShadowMoversPending &m : shadow_movers_pending) {
		const Vector3 position(m.view.rect.position.x, m.view.rect.position.y, 0);
		const Vector3 size(m.view.rect.size.x, m.view.rect.size.y, 1);
		const RID kept = light_storage->light_instance_get_cascade_cache_movers(m.view.light, m.cascade);
		if (m.save) {
			_render_shadow_add_copy(atlas, 0, position, kept, 0, Vector3(), size);
		} else if (m.restore) {
			_render_shadow_add_copy(kept, 0, Vector3(), atlas, 0, position, size);
		}
		if (m.view.instances->size() > 0) {
			shadow_view_pending.push_back(m.view);
		}
	}
	shadow_movers_pending.clear();
	_render_shadow_flush_views();
	for (uint32_t i = from; i < scene_state.shadow_passes.size(); i++) {
		scene_state.shadow_passes[i].movers = true;
	}
}

// What _render_shadow_append() sets of a shadow view's scene data, for a view of a merged pass.
void RenderForwardClustered::_shadow_view_scene_data(const ShadowViewPending &p_view, const Projection &p_projection, RenderSceneDataRD &r_data) const {
	r_data.flip_y = !p_view.flip_y;
	r_data.cam_projection = p_projection;
	r_data.cam_transform = p_view.transform;
	r_data.view_projection[0] = p_projection;
	r_data.z_far = p_view.zfar;
	r_data.z_near = 0.0;
	r_data.lod_distance_multiplier = p_view.lod_distance_multiplier;
	r_data.shadow_layer_kept = p_view.lod_distance_multiplier == 0.0f;
	r_data.dual_paraboloid_side = 1;
	r_data.opaque_prepass_threshold = 0.1f;
	r_data.time = time;
	r_data.time_step = time_step;
	r_data.main_cam_transform = p_view.main_cam_transform;
	r_data.shadow_pass = true;
	r_data.thin_caster_push = p_view.thin_caster_push;
	r_data.dice_spacing_per_metre = raster_dice_spacing_per_metre;
	r_data.dice_spacing = raster_dice_spacing;
	memcpy(r_data.dice_fade, raster_dice_fade, sizeof(raster_dice_fade));
	memcpy(r_data.dice_off_view, raster_dice_off_view, sizeof(raster_dice_off_view));
}

// A view's clip space scaled and moved into its rectangle of a merged pass's region, depth untouched.
Projection RenderForwardClustered::_shadow_view_to_rect(double p_sx, double p_sy, double p_cx, double p_cy) {
	Projection to_rect;
	to_rect.columns[0][0] = p_sx;
	to_rect.columns[1][1] = p_sy;
	to_rect.columns[3][0] = p_cx;
	to_rect.columns[3][1] = p_cy;
	return to_rect;
}

// That rectangle in the drawn clip space (after the depth correction's flip), as x min, x max, y min, y max.
void RenderForwardClustered::_shadow_view_clip_rect(double p_sx, double p_sy, double p_cx, double p_cy, bool p_flip_y, float *r_rect) {
	Projection correction;
	correction.set_depth_correction(p_flip_y);
	const Vector4 a = correction.xform(Vector4(p_cx - p_sx, p_cy - p_sy, 0.0, 1.0));
	const Vector4 b = correction.xform(Vector4(p_cx + p_sx, p_cy + p_sy, 0.0, 1.0));
	r_rect[0] = MIN(a.x, b.x);
	r_rect[1] = MAX(a.x, b.x);
	r_rect[2] = MIN(a.y, b.y);
	r_rect[3] = MAX(a.y, b.y);
}

void RenderForwardClustered::_render_shadow_append_views(const ShadowViewPending *p_views, uint32_t p_count) {
	// The pass covers the cascades' rectangles; each cascade's projection is moved and scaled into its own rectangle
	// of that region (as the cached pages' to_rect), and its vertices are clipped to it (the clip rects below).
	Rect2i region = p_views[0].rect;
	for (uint32_t v = 1; v < p_count; v++) {
		region = region.merge(p_views[v].rect);
	}
	const uint32_t scene_size = RenderSceneDataRD::get_scene_data_size_bytes();
	thread_local LocalVector<uint8_t> data;
	data.resize(SHADOW_VIEWS_HEADER + p_count * scene_size);
	memset(data.ptr(), 0, SHADOW_VIEWS_HEADER);
	float *rects = reinterpret_cast<float *>(data.ptr() + SHADOW_VIEWS_RECTS);

	const PassMode pass_mode = PASS_MODE_SHADOW;
	const uint32_t render_list_from = render_list[RENDER_LIST_SECONDARY].elements.size();
	uint32_t uniform_buffer_index = 0;
	bool flip_cull = false;
	struct MergeKey {
		uint64_t key1;
		uint64_t key2;
		uint32_t index;
		bool mergeable;
		bool mirror;
	};
	thread_local LocalVector<MergeKey> keys;
	thread_local LocalVector<SceneState::InstanceData> capture;
	thread_local LocalVector<SceneState::InstanceData> view_capture;
	keys.clear();
	capture.clear();
	thread_local LocalVector<Pair<uint64_t, uint64_t>> fill_keys;
	fill_keys.clear();
	uint32_t view_from[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	uint32_t view_size[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	MultiMeshViewCull view_culls[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
	RenderSceneDataRD scene_datas[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES];
	for (uint32_t v = 0; v < p_count; v++) {
		const ShadowViewPending &view = p_views[v];
		const double sx = double(view.rect.size.x) / region.size.x;
		const double sy = double(view.rect.size.y) / region.size.y;
		const double cx = -1.0 + (2.0 * (view.rect.position.x - region.position.x) + view.rect.size.x) / region.size.x;
		const double cy = -1.0 + (2.0 * (view.rect.position.y - region.position.y) + view.rect.size.y) / region.size.y;
		const Projection to_rect = _shadow_view_to_rect(sx, sy, cx, cy);

		// The cascade's own scene data (as _render_shadow_append()) for the list and its LODs and culling; the
		// drawn one has the projection into its rectangle.
		RenderSceneDataRD &scene_data = scene_datas[v];
		_shadow_view_scene_data(view, view.projection, scene_data);
		// SHADOW_TEXEL, as _render_shadow_append(): the cascade's texel from its projection into its own rectangle.
		const bool shadow_thinning = GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/shadow_thinning"); // as there
		scene_data.shadow_texel = (shadow_thinning && view.projection.is_orthogonal() && view.rect.size.x > 0 && view.projection.columns[0][0] != 0.0f) ? float(2.0 / (double(view.projection.columns[0][0]) * view.rect.size.x)) : 0.0f;
		RenderDataRD render_data;
		render_data.scene_data = &scene_data;
		render_data.cluster_size = 1;
		render_data.cluster_max_elements = 32;
		render_data.instances = view.instances;
		render_data.render_info = view.render_info;

		RenderSceneDataRD drawn_data;
		_shadow_view_scene_data(view, to_rect * view.projection, drawn_data);
		drawn_data.shadow_texel = scene_data.shadow_texel; // Not from the merged projection: its scale is the region's.
		drawn_data.set_dither_origin(view.projection, view.transform, view.rect); // Likewise.
		drawn_data.scene_data_out = data.ptr() + SHADOW_VIEWS_HEADER + v * scene_size;
		RenderDataRD drawn_render_data;
		drawn_render_data.scene_data = &drawn_data;
		drawn_render_data.cluster_size = 1;
		drawn_render_data.cluster_max_elements = 32;
		drawn_render_data.instances = view.instances;
		drawn_render_data.render_info = view.render_info;
		const Size2i screen_size = RD::get_singleton()->framebuffer_get_size(view.framebuffer);
		const uint32_t index = _setup_environment(&drawn_render_data, true, screen_size, view.rect.size, Color(), false, false, view.use_pancake);
		drawn_data.scene_data_out = nullptr;
		if (v == 0) {
			uniform_buffer_index = index;
		}

		_shadow_texel_lod(scene_data, view.projection, view.transform, false, view.rect.size.x, view.viewport_size.x, view.screen_mesh_lod_threshold);

		_shadow_view_clip_rect(sx, sy, cx, cy, scene_data.flip_y, rects + v * 4);

		const uint32_t list_from = render_list[RENDER_LIST_SECONDARY].elements.size();
		{
			FRAME_CPU_SCOPE(SHADOW_LIST);
			_fill_render_list(RENDER_LIST_SECONDARY, &render_data, pass_mode, false, false, false, true);
		}
		const uint32_t list_size = render_list[RENDER_LIST_SECONDARY].elements.size() - list_from;
		{
			FRAME_CPU_SCOPE(SHADOW_SORT);
			render_list[RENDER_LIST_SECONDARY].sort_by_key_range(list_from, list_size);
		}
		view_from[v] = list_from;
		view_size[v] = list_size;
		// The keys as this cascade's list set them (a surface in several cascades holds the last one's).
		for (uint32_t i = 0; i < list_size; i++) {
			const GeometryInstanceSurfaceDataCache *surface = render_list[RENDER_LIST_SECONDARY].elements[list_from + i];
			fill_keys.push_back(Pair<uint64_t, uint64_t>(surface->sort.sort_key1, surface->sort.sort_key2));
		}
		_mm_cull_set_view(view.projection, view.transform, true, &scene_datas[v]);
		mm_cull.view_receiver_mask = view.receiver_mask;
		_mm_cull_view_snapshot(view_culls[v]);
		mm_cull.view_receiver_mask = 0xFFFFFFFF;
		_mm_cull_clear_view();

		flip_cull = view.reverse_cull_face != view.flip_y;
	}

	// Multi-view MultiMesh jobs: a culled MultiMesh in several cascades is one job whose records each cascade tests
	// (planes, receiver mask, LOD band from its JobView), one indirect draw per band for all of them, each record's
	// cascade in its list entry. The job draws with the first cascade's element; the others' are dropped.
	static const bool multi_view_jobs = !OS::get_singleton()->has_environment("BERLENGA_SHADOW_VIEW_JOBS") || OS::get_singleton()->get_environment("BERLENGA_SHADOW_VIEW_JOBS") != "0";
	mm_cull.forced_job.clear();
	mm_cull.forced_commands = 0;
	struct ViewGroup {
		uint32_t mask = 0;
		uint32_t lods[RendererSceneRender::MAX_DIRECTIONAL_LIGHT_CASCADES] = {};
	};
	thread_local HashMap<GeometryInstanceSurfaceDataCache *, ViewGroup> groups;
	groups.clear();
	if (multi_view_jobs && p_count > 1 && mm_cull.job_buffer.is_valid() && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling")) {
		for (uint32_t v = 0; v < p_count; v++) {
			for (uint32_t i = 0; i < view_size[v]; i++) {
				GeometryInstanceSurfaceDataCache *surface = render_list[RENDER_LIST_SECONDARY].elements[view_from[v] + i];
				if (!(surface->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH)) {
					continue;
				}
				ViewGroup &group = groups[surface];
				group.mask |= 1u << v;
				group.lods[v] = uint32_t(fill_keys[view_from[v] + i - render_list_from].first & 0xFF); // lod_index, the low byte
			}
		}
		for (KeyValue<GeometryInstanceSurfaceDataCache *, ViewGroup> &kv : groups) {
			if ((kv.value.mask & (kv.value.mask - 1)) == 0) {
				continue; // In one cascade: its own job.
			}
			const uint32_t job = _mm_cull_multi_view_job(kv.key, view_culls, kv.value.lods, kv.value.mask);
			if (job == 0xFFFFFFFF) {
				continue;
			}
			// The job draws with one element for every cascade it covers (the others' are dropped below), so its draw
			// commands must be there when that element is filled: held back now, or the cascades keep their own elements
			// (an element whose commands ran out draws whole, in its own cascade only).
			const uint32_t bands = multimesh_cull_job_drawn_bands(mm_cull.jobs[job]);
			const uint64_t commands = uint64_t(mm_cull.commands.size() / 5) + mm_cull.forced_commands + bands;
			mm_cull.command_needed = uint32_t(MIN(MAX(uint64_t(mm_cull.command_needed), commands + mm_cull.command_spill), uint64_t(UINT32_MAX)));
			if (commands > mm_cull.command_capacity) {
				continue;
			}
			mm_cull.forced_commands += bands;
			mm_cull.forced_job.insert(kv.key, job);
		}
	}

	// Per cascade: its keys back, the elements a multi-view job draws for it dropped, then its instances.
	uint32_t write = render_list_from;
	for (uint32_t v = 0; v < p_count; v++) {
		const ShadowViewPending &view = p_views[v];
		RenderList &rl = render_list[RENDER_LIST_SECONDARY];
		const uint32_t list_from = write;
		for (uint32_t i = 0; i < view_size[v]; i++) {
			GeometryInstanceSurfaceDataCache *surface = rl.elements[view_from[v] + i];
			const Pair<uint64_t, uint64_t> &key = fill_keys[view_from[v] + i - render_list_from];
			surface->sort.sort_key1 = key.first;
			surface->sort.sort_key2 = key.second;
			const uint32_t *job = mm_cull.forced_job.is_empty() ? nullptr : mm_cull.forced_job.getptr(surface);
			if (job) {
				const ViewGroup &group = groups[surface];
				if ((group.mask & ((1u << v) - 1)) != 0) {
					continue; // An earlier cascade's element draws the job.
				}
				surface->sort.lod_index = mm_cull.jobs[*job].lod_first;
			}
			rl.elements[write++] = surface;
		}
		const uint32_t list_size = write - list_from;
		_mm_cull_set_view(view.projection, view.transform, true, &scene_datas[v]);
		mm_cull.view_receiver_mask = view.receiver_mask;
		fill_instance_flags_or = v << INSTANCE_DATA_FLAGS_SHADOW_VIEW_SHIFT;
		view_capture.resize(list_size);
		fill_instance_capture = &view_capture;
		fill_instance_capture_from = list_from;
		_fill_instance_data(RENDER_LIST_SECONDARY, view.render_info ? view.render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW] : (int *)nullptr, list_from, list_size, false);
		fill_instance_capture = nullptr;
		fill_instance_flags_or = 0;
		// What the merge below needs of each element: its data and its keys (the surface's own are the last view's).
		for (uint32_t i = 0; i < list_size; i++) {
			const GeometryInstanceSurfaceDataCache *surface = rl.elements[list_from + i];
			capture.push_back(view_capture[i]);
			MergeKey key;
			key.key1 = surface->sort.sort_key1;
			key.key2 = surface->sort.sort_key2;
			key.index = list_from + i - render_list_from;
			const RenderElementInfo &info = rl.element_info[list_from + i];
			// What _fill_instance_data() never repeats stays apart here too: a diced surface's draw arguments hold one
			// instance, so sharing its draw left it out of every cascade but the first.
			key.mergeable = !(view_capture[i].flags & INSTANCE_DATA_FLAG_MULTIMESH) && !surface->owner->mesh_instance.is_valid() && info.cull_command == 0 && info.cluster_job == 0 && info.page_job == 0 && surface->owner->instance_count <= 1 && !surface->is_raster_diced() && !surface->has_raster_dice_copies();
			key.mirror = surface->owner->mirror;
			keys.push_back(key);
		}
		mm_cull.view_receiver_mask = 0xFFFFFFFF;
		_mm_cull_clear_view();
	}
	mm_cull.shared_jobs += mm_cull.forced_job.size();
	mm_cull.forced_job.clear();
	mm_cull.forced_commands = 0;
	render_list[RENDER_LIST_SECONDARY].elements.resize(write);
	render_list[RENDER_LIST_SECONDARY].element_info.resize(write);
	// Cross-cascade instancing: the same surface at the same LOD in several cascades is one instanced draw, each instance
	// carrying its cascade (still casters whose draws aren't culled jobs; the MultiMesh and cluster draws keep their own,
	// first, in the order they were filled). Depth is the nearest whatever the order, so the image is unchanged.
	static const bool merge_views = !OS::get_singleton()->has_environment("BERLENGA_SHADOW_VIEW_MERGE") || OS::get_singleton()->get_environment("BERLENGA_SHADOW_VIEW_MERGE") != "0";
	const uint32_t merged_count = keys.size();
	if (merge_views && p_count > 1 && merged_count > 1) {
		RenderList &rl = render_list[RENDER_LIST_SECONDARY];
		struct MergeOrder {
			_FORCE_INLINE_ bool operator()(const MergeKey &a, const MergeKey &b) const {
				if (a.mergeable != b.mergeable) {
					return b.mergeable;
				}
				if (!a.mergeable) {
					return a.index < b.index;
				}
				if (a.key2 != b.key2) {
					return a.key2 < b.key2;
				}
				if (a.key1 != b.key1) {
					return a.key1 < b.key1;
				}
				if (a.mirror != b.mirror) {
					return b.mirror;
				}
				return a.index < b.index;
			}
		};
		uint32_t draws_before = 0;
		for (uint32_t i = 0; i < merged_count; i++) {
			draws_before += (i == 0 || rl.element_info[render_list_from + i - 1].repeat == 1) ? 1 : 0;
		}
		SortArray<MergeKey, MergeOrder> sorter;
		sorter.sort(keys.ptr(), merged_count);
		thread_local LocalVector<GeometryInstanceSurfaceDataCache *> elements;
		thread_local LocalVector<RenderElementInfo> infos;
		elements.resize(merged_count);
		infos.resize(merged_count);
		for (uint32_t i = 0; i < merged_count; i++) {
			elements[i] = rl.elements[render_list_from + keys[i].index];
			infos[i] = rl.element_info[render_list_from + keys[i].index];
		}
		SceneState::InstanceData *gpu = scene_state.curr_gpu_ptr[RENDER_LIST_SECONDARY];
		uint32_t draws_after = 0;
		uint32_t run_from = 0;
		for (uint32_t i = 0; i < merged_count; i++) {
			rl.elements[render_list_from + i] = elements[i];
			rl.element_info[render_list_from + i] = infos[i];
			gpu[render_list_from + i] = capture[keys[i].index];
			scene_state.secondary_mirror[render_list_from + i] = capture[keys[i].index];
			const bool same = i > 0 && keys[i].mergeable && keys[i - 1].mergeable && keys[i].key1 == keys[i - 1].key1 && keys[i].key2 == keys[i - 1].key2 && elements[i]->material == elements[i - 1]->material && elements[i]->region_off == elements[i - 1]->region_off && elements[i]->color_region_off == elements[i - 1]->color_region_off && elements[i]->is_color_split() == elements[i - 1]->is_color_split() && keys[i].mirror == keys[i - 1].mirror && i - run_from < RenderElementInfo::MAX_REPEATS;
			if (!same) {
				for (uint32_t j = run_from; j < i; j++) {
					rl.element_info[render_list_from + j].repeat = i - j;
				}
				run_from = i;
				draws_after++;
			}
		}
		for (uint32_t j = run_from; j < merged_count; j++) {
			rl.element_info[render_list_from + j].repeat = merged_count - j;
		}
		if (p_views[0].render_info) {
			p_views[0].render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME] += int(draws_after) - int(draws_before);
		}
	} else {
		// As filled (the mirror kept each view's elements if a later view's fill mapped a new buffer).
		for (uint32_t i = 0; i < merged_count; i++) {
			scene_state.curr_gpu_ptr[RENDER_LIST_SECONDARY][render_list_from + i] = capture[i];
			scene_state.secondary_mirror[render_list_from + i] = capture[i];
		}
	}
	const uint32_t buffer_index = scene_state.shadow_views_used++;
	RD::get_singleton()->buffer_update(_shadow_views_buffer(buffer_index), 0, data.size(), data.ptr());

	SceneState::ShadowPass shadow_pass;
	shadow_pass.element_from = render_list_from;
	shadow_pass.element_count = render_list[RENDER_LIST_SECONDARY].elements.size() - render_list_from;
	shadow_pass.flip_cull = flip_cull;
	shadow_pass.pass_mode = pass_mode;
	shadow_pass.rp_uniform_set = RID();
	shadow_pass.screen_mesh_lod_threshold = p_views[0].screen_mesh_lod_threshold;
	shadow_pass.lod_distance_multiplier = p_views[0].lod_distance_multiplier;
	shadow_pass.framebuffer = p_views[0].framebuffer;
	shadow_pass.clear_depth = false;
	shadow_pass.rect = region;
	shadow_pass.uniform_buffer_index = uniform_buffer_index;
	shadow_pass.shadow_views = int(buffer_index);
	for (uint32_t v = 0; v < p_count; v++) {
		const float texel = 2.0f / (Math::abs(float(p_views[v].projection.columns[0][0])) * float(MAX(p_views[v].rect.size.x, 1)));
		shadow_pass.texel = v == 0 ? texel : MIN(shadow_pass.texel, texel);
	}
	shadow_pass.after_copies = true; // over the cascades' layers copied into the atlas
	scene_state.shadow_passes.push_back(shadow_pass);
}

// Single-pass lamps (docs/ideas/shadow-caching.md): what moves in every lamp face of one framebuffer, drawn in one pass.
// A mesh several faces see is one instanced draw, each instance a face: its record says which object's data and which
// face it takes, so an object's data is written once however many faces it is in.
void RenderForwardClustered::_render_shadow_append_lamps(const ShadowViewPending *p_views, uint32_t p_count) {
	RenderList &rl = render_list[RENDER_LIST_SECONDARY];
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	Rect2i region = p_views[0].rect;
	for (uint32_t v = 1; v < p_count; v++) {
		region = region.merge(p_views[v].rect);
	}
	const Size2i framebuffer_size = RD::get_singleton()->framebuffer_get_size(p_views[0].framebuffer);
	const uint32_t scene_size = RenderSceneDataRD::get_scene_data_size_bytes();
	thread_local LocalVector<uint8_t> data;
	data.resize(SHADOW_VIEWS_HEADER + p_count * scene_size);
	memset(data.ptr(), 0, SHADOW_VIEWS_HEADER);
	float *rects = reinterpret_cast<float *>(data.ptr() + SHADOW_VIEWS_RECTS);
	float *origins = reinterpret_cast<float *>(data.ptr() + SHADOW_VIEWS_ORIGINS);

	constexpr uint64_t CLUSTERED = UINT64_MAX;
	// A plain surface in one face. Equal keys draw alike (as _fill_instance_data() joins neighbours), whatever the face.
	struct LampElement {
		uint64_t key2;
		uint64_t key1;
		uint64_t skin; // A mesh of its own (skinned, blended): only its own copies join. CLUSTERED: drawn by its clusters.
		uint64_t material; // The key may hold another material's id (a colour material's).
		GeometryInstanceSurfaceDataCache *surface;
		uint32_t record;
		uint32_t cluster_job; // Of cluster_templates, for a clustered one.
		bool mirror;
		uint8_t lod_index; // Of its face, which a cluster hierarchy's key leaves out.
		_FORCE_INLINE_ bool operator<(const LampElement &p_other) const {
			if (key2 != p_other.key2) {
				return key2 < p_other.key2;
			}
			if (key1 != p_other.key1) {
				return key1 < p_other.key1;
			}
			if (skin != p_other.skin) {
				return skin < p_other.skin;
			}
			if (material != p_other.material) {
				return material < p_other.material;
			}
			if (mirror != p_other.mirror) {
				return p_other.mirror;
			}
			return record < p_other.record;
		}
		_FORCE_INLINE_ bool draws_as(const LampElement &p_other) const { return key2 == p_other.key2 && key1 == p_other.key1 && skin == p_other.skin && material == p_other.material && mirror == p_other.mirror; }
	};
	thread_local LocalVector<LampElement> plain;
	thread_local LocalVector<GeometryInstanceSurfaceDataCache *> objects; // Whose data the pass writes, in order.
	thread_local LocalVector<uint32_t> object_flags; // Theirs, in the face they were first listed for.
	thread_local LocalVector<uint32_t> records; // Per element: its object's data, and its face in the top 8 bits.
	thread_local LocalVector<MultiMeshCull::ClusterJob> cluster_templates; // Of the elements drawn by their clusters, without a place yet.
	thread_local LocalVector<const MultiMeshCull::ClusterJob *> cluster_group;
	thread_local LocalVector<uint32_t> own_pages; // Faces with surfaces drawn from streamed pages, in passes of their own.
	plain.clear();
	objects.clear();
	object_flags.clear();
	records.clear();
	cluster_templates.clear();
	own_pages.clear();
	const uint64_t stamp = ++shadow_object_stamp;

	int *const info = p_views[0].render_info ? p_views[0].render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW] : (int *)nullptr;
	const uint32_t list_from = rl.elements.size();
	uint32_t uniform_buffer_index = 0;
	for (uint32_t v = 0; v < p_count; v++) {
		const ShadowViewPending &view = p_views[v];
		// A material that cuts itself by SCREEN_UV or FRAGCOORD sees a cube's face as its own target, wherever it lies
		// among the others, and a spot's square as its part of the atlas.
		const Size2i screen_size = view.own_target ? view.rect.size : framebuffer_size;
		if (view.own_target) {
			origins[v * 4] = view.rect.position.x;
			origins[v * 4 + 1] = view.rect.position.y;
		}
		const double sx = double(view.rect.size.x) / region.size.x;
		const double sy = double(view.rect.size.y) / region.size.y;
		const double cx = -1.0 + (2.0 * (view.rect.position.x - region.position.x) + view.rect.size.x) / region.size.x;
		// From the region's top; a view that isn't flipped for its target (a cube's face) has y the other way up here.
		const double from_top = -1.0 + (2.0 * (view.rect.position.y - region.position.y) + view.rect.size.y) / region.size.y;
		const double cy = view.flip_y ? from_top : -from_top;
		RenderSceneDataRD drawn_data;
		_shadow_view_scene_data(view, _shadow_view_to_rect(sx, sy, cx, cy) * view.projection, drawn_data);
		// A face with its own target already counts its pixels from its corner (SHADOW_VIEWS_ORIGINS).
		drawn_data.set_dither_origin(view.projection, view.transform, view.own_target ? Rect2i(Point2i(), view.rect.size) : view.rect);
		drawn_data.scene_data_out = data.ptr() + SHADOW_VIEWS_HEADER + v * scene_size;
		if (v == 0) {
			RenderDataRD drawn_render_data;
			drawn_render_data.scene_data = &drawn_data;
			drawn_render_data.cluster_size = 1;
			drawn_render_data.cluster_max_elements = 32;
			drawn_render_data.instances = view.instances;
			drawn_render_data.render_info = view.render_info;
			uniform_buffer_index = _setup_environment(&drawn_render_data, true, screen_size, view.rect.size, Color(), false, false, view.use_pancake);
		} else {
			// Only its ShadowViews entry: the pass has one uniform buffer, the first face's.
			drawn_data.update_ubo(RID(), get_debug_draw_mode(), RID(), RID(), RID(), view.use_pancake, screen_size, view.rect.size, Color(), false, false);
		}
		_shadow_view_clip_rect(sx, sy, cx, cy, drawn_data.flip_y, rects + v * 4);

		RenderSceneDataRD scene_data;
		_shadow_view_scene_data(view, view.projection, scene_data);
		_shadow_texel_lod(scene_data, view.projection, view.transform, false, view.rect.size.x, view.viewport_size.x, view.screen_mesh_lod_threshold);
		RenderDataRD render_data;
		render_data.scene_data = &scene_data;
		render_data.cluster_size = 1;
		render_data.cluster_max_elements = 32;
		render_data.instances = view.instances;
		render_data.render_info = view.render_info;

		const uint32_t view_from = rl.elements.size();
		{
			FRAME_CPU_SCOPE(SHADOW_LIST);
			_fill_render_list(RENDER_LIST_SECONDARY, &render_data, PASS_MODE_SHADOW, false, false, false, true);
		}
		FRAME_CPU_SCOPE(SHADOW_INSTANCES);
		mm_cull.lamp_moving_casters = view.moving_casters;
		_mm_cull_set_view(view.projection, view.transform, true, &scene_data);
		if (page_raster) {
			_pages_set_view(view.projection, view.transform, float(view.rect.size.y), MAX(view.projection.get_z_near(), 0.001f), scene_data.main_cam_transform.origin);
		}
		// The plain ones join the merged list. The others (MultiMeshes and their cull jobs, assembly parts, diced surfaces)
		// hold data of this face alone, and stay in the render list.
		uint32_t view_to = view_from;
		bool has_pages = false;
		for (uint32_t i = view_from; i < rl.elements.size(); i++) {
			GeometryInstanceSurfaceDataCache *surface = rl.elements[i];
			const GeometryInstanceForwardClustered *inst = surface->owner;
			if (_pages_wanted(surface)) {
				has_pages = true;
				continue;
			}
			if ((inst->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_PARTICLES)) || (inst->assembly & ASSEMBLY_PART_COUNT_MASK) || inst->instance_count != 1 || surface->is_raster_diced() || surface->has_raster_dice_copies()) {
				rl.elements[view_to++] = surface;
				continue;
			}
			if (surface->shadow_object_stamp != stamp || object_flags[surface->shadow_object] != inst->flags_cache) {
				surface->shadow_object_stamp = stamp;
				surface->shadow_object = objects.size();
				objects.push_back(surface);
				object_flags.push_back(inst->flags_cache);
				mesh_storage->mesh_surface_use_buffers(surface->surface);
			}
			// A mesh with clusters is culled by them in each face; its copies in other faces still share its draw.
			uint64_t skin = inst->mesh_instance.get_id();
			uint64_t key1 = surface->sort.sort_key1;
			const uint32_t cluster_job = cluster_templates.size();
			RID index_array;
			RID table;
			if (inst->mesh_instance.is_null() && mesh_storage->mesh_surface_get_clusters(surface->surface, surface->sort.lod_index, index_array, table) > 0) {
				cluster_templates.resize(cluster_job + 1);
				if (_mm_cluster_job(surface, 0xFFFFFFFF, cluster_templates[cluster_job])) {
					skin = CLUSTERED;
					if (mesh_storage->mesh_surface_has_cluster_dag(surface->surface)) {
						key1 &= ~uint64_t(0xFF); // sort.lod_index: the hierarchy picks its detail per view and cluster.
					}
				} else {
					cluster_templates.resize(cluster_job);
				}
			}
			plain.push_back({ surface->sort.sort_key2, key1, skin, uint64_t(uintptr_t(surface->material)), surface, (v << 24) | surface->shadow_object, cluster_job, inst->mirror, uint8_t(surface->sort.lod_index) });
		}
		rl.elements.resize(view_to);
		if (page_raster) {
			page_raster->clear_view();
		}
		if (has_pages) {
			own_pages.push_back(v);
		}
		if (view_to > view_from) {
			rl.sort_by_key_range(view_from, view_to - view_from);
			_fill_instance_data(RENDER_LIST_SECONDARY, info, view_from, view_to - view_from, false);
			for (uint32_t i = view_from; i < view_to; i++) {
				records.push_back((v << 24) | i);
			}
		}
		_mm_cull_clear_view();
		mm_cull.lamp_moving_casters = false;
	}

	{
		FRAME_CPU_SCOPE(SHADOW_SORT);
		SortArray<LampElement> sorter;
		sorter.sort(plain.ptr(), plain.size());
	}
	const uint32_t plain_from = rl.elements.size();
	uint32_t draws = 0;
	if (plain.size() > 0) {
		FRAME_CPU_SCOPE(SHADOW_INSTANCES);
		rl.elements.resize(plain_from + plain.size());
		rl.element_info.resize(plain_from + plain.size());
		_map_instance_data(RENDER_LIST_SECONDARY, plain_from, plain.size());
		// Never more objects than elements, so their data fits in the elements' own slots.
		for (uint32_t i = 0; i < objects.size(); i++) {
			SceneState::InstanceData &instance_data = scene_state.secondary_mirror[plain_from + i];
			_make_instance_data(objects[i], instance_data);
			instance_data.flags = (instance_data.flags & ~INSTANCE_DATA_FLAGS_FADE_MASK) | (object_flags[i] & INSTANCE_DATA_FLAGS_FADE_MASK);
			instance_data.compressed_aabb_position[3] = 0.0f; // No cull list.
		}
		memcpy(scene_state.curr_gpu_ptr[RENDER_LIST_SECONDARY] + plain_from, scene_state.secondary_mirror.ptr() + plain_from, objects.size() * sizeof(SceneState::InstanceData));
		const uint32_t records_from = records.size();
		records.resize(records_from + plain.size());
		uint32_t run_to = plain.size();
		for (uint32_t i = plain.size(); i-- > 0;) {
			const LampElement &element = plain[i];
			if (i + 1 < plain.size() && (!element.draws_as(plain[i + 1]) || run_to - i > RenderElementInfo::MAX_REPEATS)) {
				run_to = i + 1;
				draws++;
			}
			rl.elements[plain_from + i] = element.surface;
			RenderElementInfo &element_info = rl.element_info[plain_from + i];
			element_info = {};
			element_info.value = uint32_t(element.key1 & 0xFFF);
			element_info.cull_bands = 1;
			element_info.repeat = run_to - i;
			records[records_from + i] = element.record + plain_from;
		}
		draws++;
		// Joined copies drawn by their clusters: one cull and one indirect draw for all of them, as many as a dispatch holds.
		for (uint32_t i = 0; i < plain.size() && !cluster_templates.is_empty();) {
			const uint32_t joined = rl.element_info[plain_from + i].repeat;
			if (plain[i].skin != CLUSTERED) {
				i += joined;
				continue;
			}
			GeometryInstanceSurfaceDataCache *surface = plain[i].surface;
			const uint32_t lod_index = rl.element_info[plain_from + i].lod_index;
			RID index_array;
			RID table;
			const uint32_t clusters = MAX(1u, mesh_storage->mesh_surface_get_clusters(surface->surface, lod_index, index_array, table));
			const uint32_t count = MIN(joined, MAX(1u, 65535u * 64u / clusters)); // The workgroups every Vulkan device takes, 64 wide.
			cluster_group.clear();
			uint32_t whole_lod = 0xFF; // Drawn whole when the buffers have no room: the finest any face asks for.
			for (uint32_t j = i; j < i + count; j++) {
				whole_lod = MIN(whole_lod, uint32_t(plain[j].lod_index));
				cluster_group.push_back(&cluster_templates[plain[j].cluster_job]);
			}
			const uint32_t cluster_job = _mm_cluster_join(surface, lod_index, cluster_group.ptr(), count, mm_cull.stat_views.is_empty() ? 0 : mm_cull.stat_views.size() - p_count + (plain[i].record >> 24));
			for (uint32_t j = i; j < i + count; j++) {
				RenderElementInfo &element_info = rl.element_info[plain_from + j];
				element_info.repeat = i + count - j;
				element_info.cluster_job = cluster_job;
				element_info.cluster_bands = cluster_job != 0 ? 1 : 0;
				element_info.lod_index = cluster_job != 0 ? lod_index : whole_lod;
			}
			draws += count < joined ? 1 : 0;
			i += count;
		}
	}
	if (info) {
		info[RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] += plain.size();
		info[RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME] += draws;
	}

	const uint32_t element_count = rl.elements.size() - list_from;
	if (element_count > 0) {
		uint32_t *const header = reinterpret_cast<uint32_t *>(data.ptr());
		header[0] = 1; // Its instances take their data and their view from the records,
		header[1] = list_from; // the first of which is this element's.
		const uint32_t buffer_index = scene_state.shadow_views_used++;
		RD::get_singleton()->buffer_update(_shadow_views_buffer(buffer_index), 0, data.size(), data.ptr());
		RD::get_singleton()->buffer_update(_shadow_records_buffer(buffer_index, records.size()), 0, records.size() * sizeof(uint32_t), records.ptr());

		SceneState::ShadowPass shadow_pass;
		shadow_pass.element_from = list_from;
		shadow_pass.element_count = element_count;
		shadow_pass.flip_cull = p_views[0].reverse_cull_face != p_views[0].flip_y;
		shadow_pass.pass_mode = PASS_MODE_SHADOW;
		shadow_pass.rp_uniform_set = RID();
		shadow_pass.screen_mesh_lod_threshold = p_views[0].screen_mesh_lod_threshold;
		shadow_pass.lod_distance_multiplier = p_views[0].lod_distance_multiplier;
		shadow_pass.framebuffer = p_views[0].framebuffer;
		shadow_pass.clear_depth = false;
		shadow_pass.rect = region;
		shadow_pass.uniform_buffer_index = uniform_buffer_index;
		shadow_pass.shadow_views = int(buffer_index);
		shadow_pass.shadow_records = true;
		for (uint32_t v = 0; v < p_count && !shadow_pass.near_casters; v++) {
			shadow_pass.near_casters = RenderGeometryInstanceBase::shadow_view_has_near_casters(*p_views[v].instances, p_views[v].projection, p_views[v].transform);
		}
		shadow_pass.after_copies = true; // Over the faces' kept layers copied in.
		scene_state.shadow_passes.push_back(shadow_pass);
	}

	// The page draws have no version that takes its view per instance: a pass a face, as before.
	for (uint32_t v : own_pages) {
		const ShadowViewPending &view = p_views[v];
		mm_cull.lamp_moving_casters = view.moving_casters;
		shadow_append_pages_only = true;
		thin_caster_push = 0.0f; // A lamp's.
		_render_shadow_append(view.framebuffer, *view.instances, view.projection, view.transform, view.zfar, 0, 0, view.reverse_cull_face, false, false, view.use_pancake, view.lod_distance_multiplier, view.screen_mesh_lod_threshold, view.rect, view.flip_y, false, false, false, view.render_info, view.viewport_size, view.main_cam_transform);
		shadow_append_pages_only = false;
		mm_cull.lamp_moving_casters = false;
		scene_state.shadow_passes[scene_state.shadow_passes.size() - 1].after_copies = true;
	}
}

void RenderForwardClustered::_render_shadow_end() {
	_compute_raster_shadows();
	// Its own --gpu-profile timestamp: the shadow draws, until the next one.
	RENDER_TIMESTAMP("Render Shadows");
	RD::get_singleton()->draw_command_begin_label("Shadow Render");

	// Grouped (group_shadow_cache_copies): the passes that take no copy first (cached layers redrawn with their still
	// casters, uncached cascades), then every copy of a cached layer into its atlas rect, then the passes drawn over
	// those copies. Each copy fills its own rect, which only its own pass draws over, and reads a layer that only the
	// first group writes. Interleaved, the atlas turned from depth attachment to copy destination and back once per
	// cascade, a wait for idle each time (4090 meadow capture: 76-94% of each copy's time); grouped, twice a frame.
	const bool group_copies = shadow_copies_grouped();
	FRAME_CPU_SCOPE(SHADOW_RECORD);
	const auto draw_pass = [&](SceneState::ShadowPass &shadow_pass) {
		if (unlikely(FrameCpuStats::enabled())) {
			FrameCpuStats::count(FrameCpuStats::SHADOW_PASSES);
			FrameCpuStats::count(FrameCpuStats::SHADOW_ELEMENTS, shadow_pass.element_count);
			const RenderElementInfo *info = render_list[RENDER_LIST_SECONDARY].element_info.ptr() + shadow_pass.element_from;
			for (uint32_t i = 0; i < shadow_pass.element_count; i += info[i].repeat) {
				FrameCpuStats::count(FrameCpuStats::SHADOW_DRAWS);
			}
		}
		RenderListParameters render_list_parameters(render_list[RENDER_LIST_SECONDARY].elements.ptr() + shadow_pass.element_from, render_list[RENDER_LIST_SECONDARY].element_info.ptr() + shadow_pass.element_from, shadow_pass.element_count, shadow_pass.flip_cull, shadow_pass.pass_mode, 0, true, false, shadow_pass.rp_uniform_set, false, Vector2(), shadow_pass.lod_distance_multiplier, shadow_pass.screen_mesh_lod_threshold, 1, shadow_pass.element_from);
		render_list_parameters.base_specialization.shadow_views = shadow_pass.shadow_views >= 0;
		render_list_parameters.base_specialization.shadow_near_cut = shadow_pass.near_casters;
		const uint32_t pass_index = uint32_t(&shadow_pass - scene_state.shadow_passes.ptr());
		if (pass_index < compute_raster.pass_of.size() && compute_raster.pass_of[pass_index] >= 0) {
			render_list_parameters.compute_raster_pass = compute_raster.pass_of[pass_index];
			render_list_parameters.compute_raster_drawn = compute_raster.shadows.drawn.ptr() + shadow_pass.element_from;
		}
		_render_list_with_draw_list(&render_list_parameters, shadow_pass.framebuffer, shadow_pass.clear_depth ? RD::DRAW_CLEAR_DEPTH : RD::DRAW_DEFAULT_ALL, Vector<Color>(), 0.0f, 0, shadow_pass.rect);
	};
	const auto copy_pass = [&](SceneState::ShadowPass &shadow_pass) {
		RD::get_singleton()->texture_copy(shadow_pass.copy_from, shadow_pass.copy_to, shadow_pass.copy_from_pos, shadow_pass.copy_to_pos, shadow_pass.copy_size, 0, 0, shadow_pass.copy_from_layer, shadow_pass.copy_layer);
	};
	uint32_t movers_from = scene_state.shadow_passes.size();
	while (movers_from > 0 && scene_state.shadow_passes[movers_from - 1].movers) {
		movers_from--;
	}
	if (group_copies) {
		// A copy on its own (copy_only: a cached cascade's layer scrolled through the scratch texture) stays in the first
		// group, in order, since the page redraws after it draw over what it copied.
		// Single-pass cascades: their layers' copies into the atlas (copy_to_atlas) go with the other atlas copies,
		// and their merged pass (after_copies) with the passes drawn over them.
		for (uint32_t i = 0; i < movers_from; i++) {
			SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
			if (shadow_pass.copy_only && !shadow_pass.copy_to_atlas) {
				copy_pass(shadow_pass);
			} else if (!shadow_pass.copy_from.is_valid() && !shadow_pass.after_copies) {
				draw_pass(shadow_pass);
			}
		}
		for (uint32_t i = 0; i < movers_from; i++) {
			SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
			if (shadow_pass.copy_from.is_valid() && (!shadow_pass.copy_only || shadow_pass.copy_to_atlas)) {
				copy_pass(shadow_pass);
			}
		}
		for (uint32_t i = 0; i < movers_from; i++) {
			SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
			if ((shadow_pass.copy_from.is_valid() && !shadow_pass.copy_only && shadow_pass.element_count > 0) || shadow_pass.after_copies) {
				draw_pass(shadow_pass);
			}
		}
	} else {
		for (uint32_t i = 0; i < movers_from; i++) {
			SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
			if (shadow_pass.copy_from.is_valid()) {
				copy_pass(shadow_pass);
				if (shadow_pass.copy_only || shadow_pass.element_count == 0) {
					continue;
				}
			}
			draw_pass(shadow_pass);
		}
	}

	for (uint32_t i = movers_from; i < scene_state.shadow_passes.size(); i++) {
		SceneState::ShadowPass &shadow_pass = scene_state.shadow_passes[i];
		if (shadow_pass.copy_only) {
			copy_pass(shadow_pass);
		} else {
			draw_pass(shadow_pass);
		}
	}

	RD::get_singleton()->draw_command_end_label();
}

// A pass that draws by itself (a material bake, a collider's height map, a voxelisation) adds its elements to the ones the
// frame has already sent, and draws from there. A streamed world bakes dozens of small regions in one frame, and each
// would otherwise take a whole instance buffer, of the size the largest shadow pass needs, that nothing gives back.
uint32_t RenderForwardClustered::_fill_secondary_list(const RenderDataRD &p_render_data, PassMode p_pass_mode) {
	RenderList &rl = render_list[RENDER_LIST_SECONDARY];
	const uint64_t frame = RD::get_singleton()->get_frames_drawn();
	if (secondary_list_frame != frame) {
		rl.clear();
		secondary_list_frame = frame;
	}
	const uint32_t from = rl.elements.size();
	_fill_render_list(RENDER_LIST_SECONDARY, &p_render_data, p_pass_mode, false, false, false, true);
	const uint32_t count = rl.elements.size() - from;
	rl.sort_by_key_range(from, count);
	_fill_instance_data(RENDER_LIST_SECONDARY, nullptr, from, count);
	return from;
}

RenderForwardClustered::RenderListParameters RenderForwardClustered::_secondary_list_parameters(uint32_t p_from, bool p_reverse_cull, PassMode p_pass_mode, RID p_render_pass_uniform_set, bool p_force_wireframe) {
	RenderList &rl = render_list[RENDER_LIST_SECONDARY];
	return RenderListParameters(rl.elements.ptr() + p_from, rl.element_info.ptr() + p_from, rl.elements.size() - p_from, p_reverse_cull, p_pass_mode, 0, true, false, p_render_pass_uniform_set, p_force_wireframe, Vector2(), 0.0f, 0.0f, 1, p_from);
}

bool RenderForwardClustered::_render_particle_collider_heightfield(RID p_fb, const Transform3D &p_cam_transform, const Projection &p_cam_projection, const PagedArray<RenderGeometryInstance *> &p_instances, bool p_clear) {
	RENDER_TIMESTAMP("Setup GPUParticlesCollisionHeightField3D");

	RD::get_singleton()->draw_command_begin_label("Render Collider Heightfield");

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
	// What shows by its distance (visibility ranges, the vertex shaders' fades) goes by the middle of the field, where the
	// camera it follows is, not by the eye above it: of a plant's near and far forms the one that is seen there.
	scene_data.main_cam_transform = p_cam_transform;
	scene_data.main_cam_transform.origin -= p_cam_transform.basis.get_column(Vector3::AXIS_Z).normalized() * (p_cam_projection.get_z_far() * 0.5f);
	scene_data.shadow_pass = true; // Not a shadow pass, but should be treated like one.

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.cluster_size = 1;
	render_data.cluster_max_elements = 32;
	render_data.instances = &p_instances;
	RenderingServerTypes::RenderInfo info;
	render_data.render_info = &info;

	_update_render_base_uniform_set();

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_fb);
	uint32_t uniform_buffer_index = _setup_environment(&render_data, true, screen_size, screen_size, Color(), false, false, false);

	PassMode pass_mode = PASS_MODE_SHADOW;

	// As a sun shadow's kept layer (_render_shadow_append()): meshes at the level whose error fits the field's own texel,
	// and a MultiMesh's copies culled one by one. Without a view of its own every copy of every tile the field touches was
	// drawn, whole (docs/ideas/rain.md, "The shelter while it rains").
	_shadow_texel_lod(scene_data, p_cam_projection, p_cam_transform, false, screen_size.x, screen_size.x, 0.0f);
	_mm_cull_begin(&render_data, false);
	_mm_cull_set_view(p_cam_projection, p_cam_transform, true, &scene_data);
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);
	_mm_cull_clear_view();
	_mm_cull_dispatch(true);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), uniform_buffer_index);

	RENDER_TIMESTAMP("Render Collider Heightfield");

	const uint64_t skipped = mesh_stat_released_skips.get();
	{
		//regular forward for now
		RenderListParameters render_list_params = _secondary_list_parameters(list_from, false, pass_mode, rp_uniform_set);
		_render_list_with_draw_list(&render_list_params, p_fb, p_clear ? RD::DRAW_CLEAR_ALL : RD::DRAW_DEFAULT_ALL);
	}
	perf_feature_add(PERF_HEIGHT_FIELD_DRAWS, 1);
	perf_feature_add(PERF_HEIGHT_FIELD_WHOLE, p_clear);
	perf_feature_add(PERF_HEIGHT_FIELD_KTRIS, info.info[RSE::VIEWPORT_RENDER_INFO_TYPE_SHADOW][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] / 1000);
	RD::get_singleton()->draw_command_end_label();
	return mesh_stat_released_skips.get() == skipped;
}

// The bake pass (scenario_bake_material) draws with its own framebuffer format, which no other pass uses, so its
// ubershader pipelines compiled on the first bake: on a cold driver cache the 4090's valley waited 78 s for them on
// the main thread (14 Dec 2026). Given the framebuffer ahead, every surface whose material writes BAKE_OUTPUT queues
// them with its other pipelines (_mesh_compile_pipelines_for_surface), as Godot's pipeline precompilation does for
// the passes it knows (Godot 4.4 ubershaders; Unreal's PSO precaching).
void RenderForwardClustered::material_bake_prepare(RID p_framebuffer) {
	const RD::FramebufferFormatID format = RD::get_singleton()->framebuffer_get_format(p_framebuffer);
	if (format == material_bake_framebuffer_format) {
		return;
	}
	material_bake_framebuffer_format = format;
	// The pass's shader versions live in the advanced group, which the first bake would enable anyway.
	scene_shader.enable_advanced_shader_group();
	global_pipeline_data_required.use_material_bake = true;
	// Another format (a new target): regenerate every surface's set, already queued pipelines are skipped.
	global_pipeline_data_compiled.key = ~global_pipeline_data_required.key;
}

// The bake pass's draws wait for their pipelines (the ubershader's, as every pass), so a caller asks first and bakes
// only once they are compiled: until then the virtual texture's pixels keep their per-pixel fallback and the frame
// never stalls on a compile (Unreal's PSO precaching skips a primitive's draw until its PSO is ready). The keys are
// the ones _render_list_template() builds for PASS_MODE_DEPTH_MATERIAL; a CPU device draws its specialised pipelines
// as it always has (_ubershaders_skipped).
bool RenderForwardClustered::material_bake_is_ready(const PagedArray<RenderGeometryInstance *> &p_instances) {
	if (_ubershaders_skipped() || material_bake_framebuffer_format == RD::INVALID_ID) {
		return true;
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	bool ready = true;
	for (uint32_t i = 0; i < p_instances.size(); i++) {
		GeometryInstanceForwardClustered *inst = static_cast<GeometryInstanceForwardClustered *>(p_instances[i]);
		for (GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf != nullptr; surf = surf->next) {
			SceneShaderForwardClustered::ShaderData *shader = surf->shader;
			if (shader == nullptr || surf->surface == nullptr) {
				continue;
			}
			SceneShaderForwardClustered::ShaderData::PipelineKey key;
			key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_MATERIAL;
			key.framebuffer_format_id = material_bake_framebuffer_format;
			key.primitive_type = surf->primitive;
			key.cull_mode = RD::POLYGON_CULL_DISABLED;
			key.front_face = (inst->mirror && preserve_front_facing_when_mirrored) ? RD::POLYGON_FRONT_FACE_COUNTER_CLOCKWISE : RD::POLYGON_FRONT_FACE_CLOCKWISE;
			key.wireframe = false;
			key.ubershader = 1;
			key.shader_specialization = {};
			const uint64_t input_mask = shader->get_vertex_input_mask(key.version, key.color_pass_flags, true);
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

void RenderForwardClustered::_render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region, float p_exposure_normalization) {
	// A ground page's bake is timed by whoever bakes the pages, all of them together ("Terrain VT Bake"): a first frame
	// bakes over a thousand.
	if (!material_bake_pass) {
		RENDER_TIMESTAMP_SHARED("Render 3D Material");
	}

	RD::get_singleton()->draw_command_begin_label("Render 3D Material");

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
	render_data.cluster_size = 1;
	render_data.cluster_max_elements = 32;
	render_data.instances = &p_instances;

	scene_shader.enable_advanced_shader_group();

	_update_render_base_uniform_set();

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_framebuffer);
	Size2i viewport_size = p_region.size;
	if (viewport_size == Size2()) {
		viewport_size = screen_size;
	}
	uint32_t uniform_buffer_index = _setup_environment(&render_data, true, screen_size, viewport_size, Color());

	PassMode pass_mode = PASS_MODE_DEPTH_MATERIAL;
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), uniform_buffer_index);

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

void RenderForwardClustered::_render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) {
	RENDER_TIMESTAMP("Setup Rendering UV2");

	RD::get_singleton()->draw_command_begin_label("Render UV2");

	RenderSceneDataRD scene_data;
	scene_data.dual_paraboloid_side = 0;
	scene_data.material_uv2_mode = true;
	scene_data.opaque_prepass_threshold = 0.0;
	scene_data.emissive_exposure_normalization = -1.0;

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.cluster_size = 1;
	render_data.cluster_max_elements = 32;
	render_data.instances = &p_instances;

	scene_shader.enable_advanced_shader_group();

	_update_render_base_uniform_set();

	Size2i screen_size = RD::get_singleton()->framebuffer_get_size(p_framebuffer);
	Size2i viewport_size = p_region.size;
	if (viewport_size == Size2()) {
		viewport_size = screen_size;
	}
	uint32_t uniform_buffer_index = _setup_environment(&render_data, true, screen_size, viewport_size, Color());

	PassMode pass_mode = PASS_MODE_DEPTH_MATERIAL;
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, nullptr, RID(), RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), uniform_buffer_index);

	RENDER_TIMESTAMP("Render 3D Material");

	{
		RenderListParameters render_list_params = _secondary_list_parameters(list_from, true, pass_mode, rp_uniform_set, true);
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
		render_list_params.force_wireframe = false;
		_render_list(draw_list, RD::get_singleton()->framebuffer_get_format(p_framebuffer), &render_list_params, 0, render_list_params.element_count); //second regular triangles

		RD::get_singleton()->draw_list_end();
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::_render_sdfgi(Ref<RenderSceneBuffersRD> p_render_buffers, const Vector3i &p_from, const Vector3i &p_size, const AABB &p_bounds, const PagedArray<RenderGeometryInstance *> &p_instances, const RID &p_albedo_texture, const RID &p_emission_texture, const RID &p_emission_aniso_texture, const RID &p_geom_facing_texture, float p_exposure_normalization) {
	RENDER_TIMESTAMP("Render SDFGI");

	RD::get_singleton()->draw_command_begin_label("Render SDFGI Voxel");

	RenderSceneDataRD scene_data;

	RenderDataRD render_data;
	render_data.scene_data = &scene_data;
	render_data.cluster_size = 1;
	render_data.cluster_max_elements = 32;
	render_data.instances = &p_instances;

	_update_render_base_uniform_set();

	// Indicate pipelines for SDFGI are required.
	global_pipeline_data_required.use_sdfgi = true;

	PassMode pass_mode = PASS_MODE_SDF;
	const uint32_t list_from = _fill_secondary_list(render_data, pass_mode);

	Vector3 half_size = p_bounds.size * 0.5;
	Vector3 center = p_bounds.position + half_size;

	//print_line("re-render " + p_from + " - " + p_size + " bounds " + p_bounds);
	for (int i = 0; i < 3; i++) {
		scene_state.ubo.sdf_offset[i] = p_from[i];
		scene_state.ubo.sdf_size[i] = p_size[i];
	}

	for (int i = 0; i < 3; i++) {
		Vector3 axis;
		axis[i] = 1.0;
		Vector3 up, right;
		int right_axis = (i + 1) % 3;
		int up_axis = (i + 2) % 3;
		up[up_axis] = 1.0;
		right[right_axis] = 1.0;

		Size2i fb_size;
		fb_size.x = p_size[right_axis];
		fb_size.y = p_size[up_axis];

		scene_data.cam_transform.origin = center + axis * half_size;
		scene_data.cam_transform.basis.set_column(0, right);
		scene_data.cam_transform.basis.set_column(1, up);
		scene_data.cam_transform.basis.set_column(2, axis);

		//print_line("pass: " + itos(i) + " xform " + scene_data.cam_transform);

		float h_size = half_size[right_axis];
		float v_size = half_size[up_axis];
		float d_size = half_size[i] * 2.0;
		scene_data.cam_projection.set_orthogonal(-h_size, h_size, -v_size, v_size, 0, d_size);
		//print_line("pass: " + itos(i) + " cam hsize: " + rtos(h_size) + " vsize: " + rtos(v_size) + " dsize " + rtos(d_size));

		Transform3D to_bounds;
		to_bounds.origin = p_bounds.position;
		to_bounds.basis.scale(p_bounds.size);

		RendererRD::MaterialStorage::store_transform(to_bounds.affine_inverse() * scene_data.cam_transform, scene_state.ubo.sdf_to_bounds);

		scene_data.emissive_exposure_normalization = p_exposure_normalization;
		uint32_t uniform_buffer_index = _setup_environment(&render_data, true, fb_size, fb_size, Color());

		RID rp_uniform_set = _setup_sdfgi_render_pass_uniform_set(p_albedo_texture, p_emission_texture, p_emission_aniso_texture, p_geom_facing_texture, RendererRD::MaterialStorage::get_singleton()->samplers_rd_get_default(), uniform_buffer_index);

		HashMap<Size2i, RID>::Iterator E = sdfgi_framebuffer_size_cache.find(fb_size);
		if (!E) {
			RID fb = RD::get_singleton()->framebuffer_create_empty(fb_size);
			E = sdfgi_framebuffer_size_cache.insert(fb_size, fb);
		}

		RenderListParameters render_list_params = _secondary_list_parameters(list_from, true, pass_mode, rp_uniform_set);
		_render_list_with_draw_list(&render_list_params, E->value);
	}

	RD::get_singleton()->draw_command_end_label();
}

void RenderForwardClustered::base_uniforms_changed() {
	if (!render_base_uniform_set.is_null() && RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set)) {
		RD::get_singleton()->free_rid(render_base_uniform_set);
	}
	render_base_uniform_set = RID();
	if (!render_base_uniform_set_depth.is_null() && RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set_depth)) {
		RD::get_singleton()->free_rid(render_base_uniform_set_depth);
	}
	render_base_uniform_set_depth = RID();
}

void RenderForwardClustered::_update_render_base_uniform_set() {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	const RID sky_texture = _update_cloud_sky();

	if (render_base_uniform_set.is_null() || !RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set) || render_base_uniform_set_depth.is_null() || !RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set_depth) || (lightmap_texture_array_version != light_storage->lightmap_array_get_version()) || volume_shadow_texture_bound != light_storage->directional_volume_shadow_get_texture() || smoke_shadow_bound[0] != light_storage->directional_smoke_shadow_get_texture(0) || smoke_shadow_bound[1] != light_storage->directional_smoke_shadow_get_texture(1) || lamp_smoke_shadows_bound != light_storage->lamp_smoke_shadows_get_texture() || gas_glow_texture_bound != light_storage->gas_glow_get_texture() || cloud_sky_texture_bound != sky_texture) {
		if (render_base_uniform_set.is_valid() && RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set)) {
			RD::get_singleton()->free_rid(render_base_uniform_set);
		}
		if (render_base_uniform_set_depth.is_valid() && RD::get_singleton()->uniform_set_is_valid(render_base_uniform_set_depth)) {
			RD::get_singleton()->free_rid(render_base_uniform_set_depth);
		}

		lightmap_texture_array_version = light_storage->lightmap_array_get_version();

		Vector<RD::Uniform> uniforms;

		{
			RD::Uniform u;
			u.binding = 2;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
			u.append_id(scene_shader.shadow_sampler);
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
			u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
			u.binding = 14;
			u.append_id(sdfgi_get_ubo());
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 15;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CanvasItemTextureFilter::CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS, RSE::CanvasItemTextureRepeat::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 16;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.append_id(best_fit_normal.texture);
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 17;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.append_id(dfg_lut.texture);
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
			u.binding = 18;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
			u.append_id(RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(ltc.lut1_texture));
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 19;
			u.uniform_type = RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE;
			u.append_id(RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED));
			u.append_id(RendererRD::TextureStorage::get_singleton()->texture_get_rd_texture(ltc.lut2_texture));
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 20;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			RID area_light_atlas = RendererRD::TextureStorage::get_singleton()->area_light_atlas_get_texture();
			u.append_id(area_light_atlas);
			uniforms.push_back(u);
		}
		{
			RD::Uniform u;
			u.binding = 21;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			u.append_id(volumetric_fog_noise_get_texture());
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 22;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			volume_shadow_texture_bound = light_storage->directional_volume_shadow_get_texture();
			u.append_id(volume_shadow_texture_bound);
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 23;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			gas_glow_texture_bound = light_storage->gas_glow_get_texture();
			u.append_id(gas_glow_texture_bound);
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 24;
			u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
			u.append_id(light_storage->gas_glow_get_buffer());
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 25;
			u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
			cloud_sky_texture_bound = sky_texture;
			u.append_id(cloud_sky_texture_bound);
			uniforms.push_back(u);
		}

		{
			RD::Uniform u;
			u.binding = 26;
			u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
			u.append_id(cloud_sky_buffer);
			uniforms.push_back(u);
		}
		// The particle smoke's transmittance map (smoke_shadow_inc.glsl).
		for (int k = 0; k < 2; k++) {
			smoke_shadow_bound[k] = light_storage->directional_smoke_shadow_get_texture(k);
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 27 + k, smoke_shadow_bound[k]));
		}
		lamp_smoke_shadows_bound = light_storage->lamp_smoke_shadows_get_texture();
		if (smoke_shadow_max_lamps > 0) {
			uniforms.push_back(RD::Uniform(RD::UNIFORM_TYPE_TEXTURE, 29, lamp_smoke_shadows_bound));
		}

		render_base_uniform_set = RD::get_singleton()->uniform_set_create(uniforms, scene_shader.default_shader_rd, SCENE_UNIFORM_SET);

		// The depth-only passes' set: placeholders for the buffers no depth variant reads (omni, spot and area lights,
		// reflection probes, decals) and the directional lights' depth pass copy (sun_visibility(), sun_direction() and
		// the like may run in a depth pass's fragment code).
		for (uint32_t i = 0; i < uniforms.size(); i++) {
			RD::Uniform &u = uniforms.write[i];
			if (u.binding == 3 || u.binding == 4 || u.binding == 5 || u.binding == 6 || u.binding == 12) {
				u.clear_ids();
				u.append_id(scene_shader.default_vec4_xform_buffer);
			} else if (u.binding == 7) {
				u.clear_ids();
				u.append_id(light_storage->get_depth_pass_directional_light_buffer());
			}
		}
		render_base_uniform_set_depth = RD::get_singleton()->uniform_set_create(uniforms, scene_shader.default_shader_rd, SCENE_UNIFORM_SET);
	}
}

RID RenderForwardClustered::_setup_render_pass_uniform_set(RenderListType p_render_list, const RenderDataRD *p_render_data, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, bool p_use_directional_shadow_atlas, bool p_visibility_resolve, bool p_writes_normal_roughness) {
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();

	bool is_multiview = false;

	Ref<RenderSceneBuffersRD> rb; // handy for not having to fully type out p_render_data->render_buffers all the time...
	Ref<RenderBufferDataForwardClustered> rb_data;
	if (p_render_data && p_render_data->render_buffers.is_valid()) {
		rb = p_render_data->render_buffers;
		is_multiview = rb->get_view_count() > 1;
		if (rb->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
			// Our forward clustered custom data buffer will only be available when we're rendering our normal view.
			// This will not be available when rendering reflection probes.
			rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
		}
	}

	//default render buffer and scene state uniform set

	thread_local LocalVector<RD::Uniform> uniforms;
	uniforms.clear();

	{
		RD::Uniform u;
		u.binding = 0;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		u.append_id(scene_state.uniform_buffers[p_uniform_buffer_index]);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 1;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		u.append_id(scene_state.implementation_uniform_buffers[p_uniform_buffer_index]);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 2;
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
		u.binding = 3;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(radiance_texture);
		uniforms.push_back(u);
	}
	{
		RID ref_texture = (p_render_data && p_render_data->reflection_atlas.is_valid()) ? light_storage->reflection_atlas_get_texture(p_render_data->reflection_atlas) : RID();
		RD::Uniform u;
		u.binding = 4;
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
		u.binding = 5;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture;
		if (p_render_data && p_render_data->shadow_atlas.is_valid()) {
			texture = RendererRD::LightStorage::get_singleton()->shadow_atlas_get_texture(p_render_data->shadow_atlas);
		}
		if (!texture.is_valid()) {
			texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
		}
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 6;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		if (p_use_directional_shadow_atlas && RendererRD::LightStorage::get_singleton()->directional_shadow_get_texture().is_valid()) {
			u.append_id(RendererRD::LightStorage::get_singleton()->directional_shadow_get_texture());
		} else {
			u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH));
		}
		uniforms.push_back(u);
	}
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
		RD::Uniform u(RD::UNIFORM_TYPE_TEXTURE, 7, textures);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 8;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID default_tex = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
		for (int i = 0; i < MAX_VOXEL_GI_INSTANCESS; i++) {
			if (p_render_data && i < (int)p_render_data->voxel_gi_instances->size()) {
				RID tex = gi.voxel_gi_instance_get_texture((*p_render_data->voxel_gi_instances)[i]);
				if (!tex.is_valid()) {
					tex = default_tex;
				}
				u.append_id(tex);
			} else {
				u.append_id(default_tex);
			}
		}

		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 9;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		RID cb = (p_render_data && p_render_data->cluster_buffer.is_valid()) ? p_render_data->cluster_buffer : scene_shader.default_vec4_xform_buffer;
		u.append_id(cb);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 10;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(decals_get_sampler(p_samplers));
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 11;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(light_projectors_get_sampler(p_samplers));
		uniforms.push_back(u);
	}

	p_samplers.append_uniforms(uniforms, 12);

	{
		RD::Uniform u;
		u.binding = 24;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture;
		if (rb.is_valid() && rb->has_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH)) {
			texture = rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_BACK_DEPTH);
		} else {
			texture = texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_DEPTH : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
		}
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 25;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID bbt = rb_data.is_valid() ? rb->get_back_buffer_texture() : RID();
		RID texture = bbt.is_valid() ? bbt : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 26;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		// The software rasterizer's normal-roughness resolve writes the target: it can't also be read.
		RID texture = rb_data.is_valid() && rb_data->has_normal_roughness() && !p_writes_normal_roughness ? rb_data->get_normal_roughness() : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_NORMAL : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_NORMAL);
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 27;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID aot = rb.is_valid() && rb->has_texture(RB_SCOPE_SSAO, RB_FINAL) ? rb->get_texture(RB_SCOPE_SSAO, RB_FINAL) : RID();
		RID texture = aot.is_valid() ? aot : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		// Screen-space sun shadows, white (none) unless written this frame.
		static const StringName sss_name = "screen_space_shadows";
		RD::Uniform u;
		u.binding = 50; // 47 terrain VT page feedback, 48-49 single-pass cascades
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		const bool sss = rb_data.is_valid() && rb_data->screen_space_shadows_frame == RSG::rasterizer->get_frame_number() && rb->has_texture(RB_SCOPE_FORWARD_CLUSTERED, sss_name);
		u.append_id(sss ? rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, sss_name) : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE));
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 28;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture = rb_data.is_valid() && rb->has_texture(RB_SCOPE_GI, RB_TEX_AMBIENT) ? rb->get_texture(RB_SCOPE_GI, RB_TEX_AMBIENT) : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 29;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture = rb_data.is_valid() && rb->has_texture(RB_SCOPE_GI, RB_TEX_REFLECTION) ? rb->get_texture(RB_SCOPE_GI, RB_TEX_REFLECTION) : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 30;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID t;
		if (rb.is_valid() && rb->has_custom_data(RB_SCOPE_SDFGI)) {
			Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
			t = sdfgi->lightprobe_texture;
		}
		if (t.is_null()) {
			t = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_WHITE);
		}
		u.append_id(t);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 31;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID t;
		if (rb.is_valid() && rb->has_custom_data(RB_SCOPE_SDFGI)) {
			Ref<RendererRD::GI::SDFGI> sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
			t = sdfgi->occlusion_texture;
		}
		if (t.is_null()) {
			t = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
		}
		u.append_id(t);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 32;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		RID voxel_gi;
		if (rb.is_valid() && rb->has_custom_data(RB_SCOPE_GI)) {
			Ref<RendererRD::GI::RenderBuffersGI> rbgi = rb->get_custom_data(RB_SCOPE_GI);
			voxel_gi = rbgi->get_voxel_gi_buffer();
		}
		u.append_id(voxel_gi.is_valid() ? voxel_gi : render_buffers_get_default_voxel_gi_buffer());
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 33;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID vfog;
		Ref<RendererRD::Fog::VolumetricFog> fog = rb_data.is_valid() ? RendererRD::Fog::get_active(rb.ptr(), p_render_data->environment) : Ref<RendererRD::Fog::VolumetricFog>();
		if (fog.is_valid()) {
			vfog = fog->fog_map;
			if (vfog.is_null()) {
				vfog = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
			}
		} else {
			vfog = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
		}
		u.append_id(vfog);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 34;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID ssil = rb.is_valid() && rb->has_texture(RB_SCOPE_SSIL, RB_FINAL) ? rb->get_texture(RB_SCOPE_SSIL, RB_FINAL) : RID();
		RID texture = ssil.is_valid() ? ssil : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 35;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;

		RID ssr;
		if (rb_data.is_valid()) {
			if (rb_data->ss_effects_data.ssr.half_size) {
				if (rb->has_texture(RB_SCOPE_SSR, RB_FINAL)) {
					ssr = rb->get_texture(RB_SCOPE_SSR, RB_FINAL);
				}
			} else {
				if (rb->has_texture(RB_SCOPE_SSR, RB_SSR)) {
					ssr = rb->get_texture(RB_SCOPE_SSR, RB_SSR);
				}
			}
		}

		RID texture = ssr.is_valid() ? ssr : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 36;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;

		RID ssr_mip_level = (rb_data.is_valid() && !rb_data->ss_effects_data.ssr.half_size && rb->has_texture(RB_SCOPE_SSR, RB_MIP_LEVEL)) ? rb->get_texture(RB_SCOPE_SSR, RB_MIP_LEVEL) : RID();
		RID texture = ssr_mip_level.is_valid() ? ssr_mip_level : texture_storage->texture_rd_get_default(is_multiview ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 39;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(peel_depth_bound.is_valid() ? peel_depth_bound : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(u);
	}
	{
		// The screen copy with the second layer; otherwise the plain one, so a lookup that picks it reads the same.
		RD::Uniform u;
		u.binding = 40;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID bbt = rb_data.is_valid() ? rb->get_back_buffer_texture() : RID();
		RID texture = peel_screen_bound.is_valid() ? peel_screen_bound : (bbt.is_valid() ? bbt : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		if (is_multiview) {
			// Multiview shaders read color_buffer for it (no peeling there), but the binding stays a texture2D: the
			// back buffer is an array then.
			texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		}
		u.append_id(texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 41;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(peel_depth_second_bound.is_valid() ? peel_depth_second_bound : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 56;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(peel_front_shade_bound.is_valid() ? peel_front_shade_bound : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_TRANSPARENT));
		uniforms.push_back(u);
	}
	{
		// Mesh shading occlusion pyramid (the camera depth pyramid, depth_pyramid.glsl); black (never occluding) outside the prepass and the opaque colour pass.
		RD::Uniform u;
		u.binding = 51; // 43-46 GPU-driven plants, 47 terrain VT, 48-49 single-pass cascades, 50 grass shadow LOD
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID hiz = mesh_hiz.texture.is_valid() ? mesh_hiz.texture : (mesh_hiz.phase != 0 ? mesh_hiz.prev_texture : RID());
		u.append_id(hiz.is_valid() ? hiz : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK));
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 52;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		// Only the camera's depth prepass writes these two: every other list gets a stand-in, or its passes wait for each other.
		u.append_id(p_render_list == RENDER_LIST_SECONDARY ? page_feedback.get_unused_uniform_rid() : mesh_hiz.recheck_list);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 53;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(p_render_list == RENDER_LIST_SECONDARY ? page_feedback.get_unused_uniform_rid() : mesh_hiz.recheck_args);
		uniforms.push_back(u);
	}
#ifdef MODULE_TEXTURE_STREAMING_ENABLED
	{
		// Texture streaming: the mip each material sampled (TextureStreaming).
		RD::Uniform u;
		u.binding = 42;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		RID feedback_buffer = TextureStreaming::get_singleton() ? TextureStreaming::get_singleton()->feedback_buffer_get_uniform_rid() : RID();
		if (p_render_data == nullptr) {
			// Depth-only passes (the pre-pass, shadows, material and UV2 bakes) never write the feedback: bind a buffer of
			// their own, so the frame graph does not order them after each other and the colour passes through it. The
			// depth pre-pass has its own, so it can run beside async work that forks after the shadows (async-lighting.md).
			feedback_buffer = p_render_list == RENDER_LIST_OPAQUE ? scene_shader.depth_prepass_material_feedback_buffer : scene_shader.default_material_feedback_buffer;
		}
		if (feedback_buffer.is_null()) {
			feedback_buffer = scene_shader.default_material_feedback_buffer;
		}
		u.append_id(feedback_buffer);
		uniforms.push_back(u);
	}
#endif // MODULE_TEXTURE_STREAMING_ENABLED
	{
		// MultiMesh culling's index lists (docs/ideas/gpu-driven-plants.md, step 2).
		RD::Uniform u;
		u.binding = 43;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(_mm_cull_list_buffer());
		uniforms.push_back(u);
	}
	{
		// Single-pass lamps: the list of records their faces draw (ShadowRecordList), and the merged pass's
		// ShadowViews (docs/ideas/shadow-caching.md).
		RD::Uniform u;
		u.binding = 48;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(shadow_records_bind.is_valid() ? shadow_records_bind : RendererRD::MeshStorage::get_singleton()->get_instance_state_dummy_buffer());
		uniforms.push_back(u);
		RD::Uniform v;
		v.binding = 49;
		v.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		v.append_id(shadow_views_bind.is_valid() ? shadow_views_bind : _shadow_views_buffer(0));
		uniforms.push_back(v);
	}
	{
		// Page feedback: the page each pixel's material wants (PAGE_FEEDBACK, PageFeedbackRD).
		RD::Uniform u;
		u.binding = 47; // 43 is PR 441's cull lists, 44-46 Mega Geometry
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		// Depth-only passes (no render data: shadows, material and UV2 bakes) never write it: their own buffer, as for
		// binding 42, so the frame graph does not order them after the colour pass through it.
		u.append_id(p_render_data == nullptr ? page_feedback.get_unused_uniform_rid() : page_feedback.get_uniform_rid());
		uniforms.push_back(u);
	}
	for (int i = 0; i < 2; i++) {
		// The path tracer's light cache for transparents (#72).
		RD::Uniform u;
		u.binding = 37 + i;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID tex = pt_light_cache.enabled ? (i == 0 ? pt_light_cache.irradiance : pt_light_cache.direction) : RID();
		u.append_id(tex.is_valid() ? tex : texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_BLACK));
		uniforms.push_back(u);
	}

	if (p_visibility_resolve && rb.is_valid()) {
		// The visibility resolve's own (docs/ideas/visibility-buffer.md, phase 2): the prepass's triangle IDs and the
		// element table, in a set made for the resolve shader's layout.
		RD::Uniform ids;
		ids.binding = 54;
		ids.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		ids.append_id(rb->get_texture(RB_SCOPE_FORWARD_CLUSTERED, SNAME("visibility_ids")));
		uniforms.push_back(ids);
		RD::Uniform table;
		table.binding = 55;
		table.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		table.append_id(visibility_resolve.table_buffer);
		uniforms.push_back(table);
		RD::Uniform tiles;
		tiles.binding = 57;
		tiles.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		tiles.append_id(visibility_resolve.tile_buffer);
		uniforms.push_back(tiles);
		return UniformSetCacheRD::get_singleton()->get_cache_vec(scene_shader.visibility_resolve_default_shader_rd, RENDER_PASS_UNIFORM_SET, uniforms);
	}

	// Validated against a multiview variant in a multiview pass: its depth, colour and screen-space buffers are arrays.
	return UniformSetCacheRD::get_singleton()->get_cache_vec(scene_shader.get_default_shader_rd(is_multiview), RENDER_PASS_UNIFORM_SET, uniforms);
}

RID RenderForwardClustered::_setup_sdfgi_render_pass_uniform_set(RID p_albedo_texture, RID p_emission_texture, RID p_emission_aniso_texture, RID p_geom_facing_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index) {
	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
	thread_local LocalVector<RD::Uniform> uniforms;
	uniforms.clear();

	{
		RD::Uniform u;
		u.binding = 0;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		u.append_id(scene_state.uniform_buffers[p_uniform_buffer_index]);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 1;
		u.uniform_type = RD::UNIFORM_TYPE_UNIFORM_BUFFER;
		u.append_id(scene_state.implementation_uniform_buffers[p_uniform_buffer_index]);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 2;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER_DYNAMIC;
		if (scene_state.instance_buffer[RENDER_LIST_SECONDARY].get_size(0u) == 0u) {
			// Any buffer will do since it's not used, so just create one.
			// We can't use scene_shader.default_vec4_xform_buffer because it's not dynamic.
			scene_state.instance_buffer[RENDER_LIST_SECONDARY].set_storage_size(0u, INSTANCE_DATA_BUFFER_MIN_SIZE * sizeof(SceneState::InstanceData));
			scene_state.instance_buffer[RENDER_LIST_SECONDARY].prepare_for_upload();
		}
		RID instance_buffer = scene_state.instance_buffer[RENDER_LIST_SECONDARY]._get(0u);
		u.append_id(instance_buffer);
		uniforms.push_back(u);
	}
	{
		// No radiance texture.
		RID radiance_texture = texture_storage->texture_rd_get_default(is_using_radiance_octmap_array() ? RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK : RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_BLACK);
		RD::Uniform u;
		u.binding = 3;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(radiance_texture);
		uniforms.push_back(u);
	}

	{
		// No reflection atlas.
		RID ref_texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_BLACK);
		RD::Uniform u;
		u.binding = 4;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(ref_texture);
		uniforms.push_back(u);
	}

	{
		// No shadow atlas.
		RD::Uniform u;
		u.binding = 5;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		// No directional shadow atlas.
		RD::Uniform u;
		u.binding = 6;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		RID texture = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_DEPTH);
		u.append_id(texture);
		uniforms.push_back(u);
	}

	{
		// No Lightmaps
		RD::Uniform u;
		u.binding = 7;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;

		RID default_tex = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_2D_ARRAY_WHITE);
		for (uint32_t i = 0; i < scene_state.max_lightmaps * 2; i++) {
			u.append_id(default_tex);
		}

		uniforms.push_back(u);
	}

	{
		// No VoxelGIs
		RD::Uniform u;
		u.binding = 8;
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;

		RID default_tex = texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_3D_WHITE);
		for (int i = 0; i < MAX_VOXEL_GI_INSTANCESS; i++) {
			u.append_id(default_tex);
		}

		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 9;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		RID cb = scene_shader.default_vec4_xform_buffer;
		u.append_id(cb);
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 10;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(decals_get_sampler(p_samplers));
		uniforms.push_back(u);
	}

	{
		RD::Uniform u;
		u.binding = 11;
		u.uniform_type = RD::UNIFORM_TYPE_SAMPLER;
		u.append_id(light_projectors_get_sampler(p_samplers));
		uniforms.push_back(u);
	}

	p_samplers.append_uniforms(uniforms, 12);

	// actual sdfgi stuff

	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.binding = 24;
		u.append_id(p_albedo_texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.binding = 25;
		u.append_id(p_emission_texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.binding = 26;
		u.append_id(p_emission_aniso_texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
		u.binding = 27;
		u.append_id(p_geom_facing_texture);
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 50; // 47 terrain VT page feedback, 48-49 single-pass cascades
		u.uniform_type = RD::UNIFORM_TYPE_TEXTURE;
		u.append_id(texture_storage->texture_rd_get_default(RendererRD::TextureStorage::DEFAULT_RD_TEXTURE_WHITE));
		uniforms.push_back(u);
	}
	{
		RD::Uniform u;
		u.binding = 42;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		RID instance_buffer = scene_shader.default_material_feedback_buffer;
		u.append_id(instance_buffer);
		uniforms.push_back(u);
	}
	{
		// MultiMesh culling's index lists (docs/ideas/gpu-driven-plants.md, step 2).
		RD::Uniform u;
		u.binding = 43;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(_mm_cull_list_buffer());
		uniforms.push_back(u);
	}
	{
		// Single-pass lamps: the list of records their faces draw (ShadowRecordList), and the merged pass's
		// ShadowViews (docs/ideas/shadow-caching.md).
		RD::Uniform u;
		u.binding = 48;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(shadow_records_bind.is_valid() ? shadow_records_bind : RendererRD::MeshStorage::get_singleton()->get_instance_state_dummy_buffer());
		uniforms.push_back(u);
		RD::Uniform v;
		v.binding = 49;
		v.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		v.append_id(shadow_views_bind.is_valid() ? shadow_views_bind : _shadow_views_buffer(0));
		uniforms.push_back(v);
	}
	{
		// Page feedback: the SDF pass is depth-only and never writes it, but its shader declares the binding.
		RD::Uniform u;
		u.binding = 47;
		u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
		u.append_id(page_feedback.get_unused_uniform_rid());
		uniforms.push_back(u);
	}

	if (scene_shader.default_shader_sdfgi_rd.is_null()) {
		// The variant for SDF from the default material should only be retrieved when SDFGI is required.
		ERR_FAIL_NULL_V(scene_shader.default_material_shader_ptr, RID());
		scene_shader.enable_advanced_shader_group();
		scene_shader.default_shader_sdfgi_rd = scene_shader.default_material_shader_ptr->get_shader_variant(SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_SDF, 0, true);
		ERR_FAIL_COND_V(scene_shader.default_shader_sdfgi_rd.is_null(), RID());
	}

	return UniformSetCacheRD::get_singleton()->get_cache_vec(scene_shader.default_shader_sdfgi_rd, RENDER_PASS_UNIFORM_SET, uniforms);
}

RID RenderForwardClustered::_render_buffers_get_normal_texture(Ref<RenderSceneBuffersRD> p_render_buffers) {
	Ref<RenderBufferDataForwardClustered> rb_data = p_render_buffers->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);

	return rb_data->get_normal_roughness();
}

RID RenderForwardClustered::_render_buffers_get_velocity_texture(Ref<RenderSceneBuffersRD> p_render_buffers) {
	return p_render_buffers->get_velocity_buffer(false);
}

void RenderForwardClustered::environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_quality < RSE::EnvironmentSSAOQuality::ENV_SSAO_QUALITY_VERY_LOW || p_quality > RSE::EnvironmentSSAOQuality::ENV_SSAO_QUALITY_ULTRA);
	ss_effects->ssao_set_quality(p_quality, p_half_size, p_adaptive_target, p_blur_passes, p_fadeout_from, p_fadeout_to);
}

void RenderForwardClustered::environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_quality < RSE::EnvironmentSSILQuality::ENV_SSIL_QUALITY_VERY_LOW || p_quality > RSE::EnvironmentSSILQuality::ENV_SSIL_QUALITY_ULTRA);
	ss_effects->ssil_set_quality(p_quality, p_half_size, p_adaptive_target, p_blur_passes, p_fadeout_from, p_fadeout_to);
}

void RenderForwardClustered::environment_set_ssr_half_size(bool p_half_size) {
	ERR_FAIL_NULL(ss_effects);
	ss_effects->ssr_set_half_size(p_half_size);
}

void RenderForwardClustered::environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) {
	WARN_PRINT_ONCE("environment_set_ssr_roughness_quality has been deprecated and no longer does anything.");
}

void RenderForwardClustered::sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) {
	ERR_FAIL_NULL(ss_effects);
	ERR_FAIL_COND(p_quality < RSE::SubSurfaceScatteringQuality::SUB_SURFACE_SCATTERING_QUALITY_DISABLED || p_quality > RSE::SubSurfaceScatteringQuality::SUB_SURFACE_SCATTERING_QUALITY_HIGH);
	ss_effects->sss_set_quality(p_quality);
}

void RenderForwardClustered::sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) {
	ERR_FAIL_NULL(ss_effects);
	ss_effects->sss_set_scale(p_scale, p_depth_scale);
}

RenderForwardClustered *RenderForwardClustered::singleton = nullptr;

void RenderForwardClustered::sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) {
	Ref<RenderSceneBuffersRD> rb = p_render_buffers;
	ERR_FAIL_COND(rb.is_null());
	Ref<RendererRD::GI::SDFGI> sdfgi;
	if (rb->has_custom_data(RB_SCOPE_SDFGI)) {
		sdfgi = rb->get_custom_data(RB_SCOPE_SDFGI);
	}

	// SDFGI is incompatible with raytracing -- disable entirely when RT is active.
	bool rt_active = p_environment.is_valid() && environment_get_pathtracing_enabled(p_environment);
	bool needs_sdfgi = !rt_active && p_environment.is_valid() && environment_get_sdfgi_enabled(p_environment);
	bool needs_reset = sdfgi.is_valid() ? sdfgi->version != gi.sdfgi_current_version : false;

	if (!needs_sdfgi || needs_reset) {
		if (sdfgi.is_valid()) {
			// delete it
			sdfgi.unref();
			rb->set_custom_data(RB_SCOPE_SDFGI, sdfgi);
		}

		if (!needs_sdfgi) {
			return;
		}
	}

	// Ensure advanced shaders are available if SDFGI is used.
	// Call here as this is the first entry point for SDFGI.
	scene_shader.enable_advanced_shader_group();

	static const uint32_t history_frames_to_converge[RSE::ENV_SDFGI_CONVERGE_MAX] = { 5, 10, 15, 20, 25, 30 };
	uint32_t requested_history_size = history_frames_to_converge[gi.sdfgi_frames_to_converge];

	if (sdfgi.is_valid() && (sdfgi->num_cascades != environment_get_sdfgi_cascades(p_environment) || sdfgi->min_cell_size != environment_get_sdfgi_min_cell_size(p_environment) || requested_history_size != sdfgi->history_size || sdfgi->uses_occlusion != environment_get_sdfgi_use_occlusion(p_environment) || sdfgi->y_scale_mode != environment_get_sdfgi_y_scale(p_environment))) {
		//configuration changed, erase
		sdfgi.unref();
		rb->set_custom_data(RB_SCOPE_SDFGI, sdfgi);
	}

	if (sdfgi.is_null()) {
		// re-create
		sdfgi = gi.create_sdfgi(p_environment, p_world_position, requested_history_size);
		rb->set_custom_data(RB_SCOPE_SDFGI, sdfgi);
	} else {
		//check for updates
		sdfgi->update(p_environment, p_world_position);
	}
}

void RenderForwardClustered::GeometryInstanceForwardClustered::update_multimesh_uniform_set() {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID shader = RenderForwardClustered::get_singleton()->scene_shader.default_shader_rd;
	transforms_uniform_set = (assembly & ASSEMBLY_PART_COUNT_MASK) ? mesh_storage->multimesh_get_3d_assembly_uniform_set(data->base, assembly_part, shader, TRANSFORMS_UNIFORM_SET) : mesh_storage->multimesh_get_3d_uniform_set(data->base, shader, TRANSFORMS_UNIFORM_SET);
}

void RenderForwardClustered::GeometryInstanceForwardClustered::_mark_dirty() {
	bump_rt_generation();
	if (dirty_list_element.in_list()) {
		return;
	}

	//clear surface caches
	GeometryInstanceSurfaceDataCache *surf = surface_caches;

	while (surf) {
		GeometryInstanceSurfaceDataCache *next = surf->next;
		RenderForwardClustered::get_singleton()->geometry_instance_surface_alloc.free(surf);
		surf = next;
	}

	surface_caches = nullptr;
	rt_surface_count = 0;

	RenderForwardClustered::get_singleton()->geometry_instance_dirty_list.add(&dirty_list_element);
}

void RenderForwardClustered::_update_global_pipeline_data_requirements_from_project() {
	const int msaa_3d_mode = GLOBAL_GET_CACHED(int, "rendering/anti_aliasing/quality/msaa_3d");
	const bool directional_shadow_16_bits = GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/directional_shadow/16_bits");
	const bool positional_shadow_16_bits = GLOBAL_GET_CACHED(bool, "rendering/lights_and_shadows/positional_shadow/atlas_16_bits");
	global_pipeline_data_required.use_16_bit_shadows = directional_shadow_16_bits || positional_shadow_16_bits;
	global_pipeline_data_required.use_32_bit_shadows = !directional_shadow_16_bits || !positional_shadow_16_bits;
	global_pipeline_data_required.texture_samples = RenderSceneBuffersRD::msaa_to_samples(RSE::ViewportMSAA(msaa_3d_mode));
	global_pipeline_data_required.use_extra_passes = GLOBAL_GET_CACHED(bool, "rendering/shader_compiler/precompile_extra_passes");
	global_pipeline_data_required.use_refraction_second_layer = GLOBAL_GET_CACHED(bool, "rendering/transparency/refraction_second_layer");
}

void RenderForwardClustered::_update_global_pipeline_data_requirements_from_light_storage() {
	RendererRD::LightStorage *light_storage = RendererRD::LightStorage::get_singleton();
	// A particle collider's height field is drawn as a cubemap's side, into the same format.
	global_pipeline_data_required.use_shadow_cubemaps = light_storage->get_shadow_cubemaps_used() || RendererRD::ParticlesStorage::get_singleton()->get_heightfield_collisions_used();
	global_pipeline_data_required.use_shadow_dual_paraboloid = light_storage->get_shadow_dual_paraboloid_used();
}

void RenderForwardClustered::_geometry_instance_add_surface_with_material(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, SceneShaderForwardClustered::MaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	uint32_t flags = 0;

	if (p_material->shader_data->uses_sss) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_SUBSURFACE_SCATTERING;
		global_surface_data.sss_used = true;
	}

	if (p_material->shader_data->uses_screen_texture) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE;
		global_surface_data.screen_texture_used = true;
	}

	if (p_material->shader_data->uses_depth_texture) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_DEPTH_TEXTURE;
		global_surface_data.depth_texture_used = true;
	}

	if (p_material->shader_data->uses_normal_texture) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_NORMAL_TEXTURE;
		global_surface_data.normal_texture_used = true;
	}

	if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH && uint32_t(mesh_storage->multimesh_get_instances_to_draw(ginstance->data->base)) >= MM_CULL_MIN_INSTANCES && !p_material->shader_data->uses_alpha) {
		global_surface_data.multimesh_worth_culling = true;
	}

	if (ginstance->data->cast_double_sided_shadows) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_DOUBLE_SIDED_SHADOWS;
	}

	if (p_material->shader_data->stencil_enabled) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL;
	}

	if (p_material->shader_data->blend_mode == SceneShaderForwardClustered::ShaderData::BLEND_MODE_OIT) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_OIT;
		if (global_pipeline_data_required.use_extra_passes) {
			// At load rather than on the first frame that draws it: the group compiles in the background and the
			// surface's OIT pipelines are precompiled with its others (_mesh_compile_pipelines_for_surface).
			scene_shader.enable_oit_shader_group();
		}
	}

	if (p_material->shader_data->uses_alpha_motion_vectors) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_ALPHA_MOTION_VECTORS;
	}

	// Raster-side pass classification.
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

	// RT-side pass classification; mirrors `flags` unless the shader has
	// `#if defined(RT)` divergence.
	uint32_t rt_pass_flags = 0;
	if (p_material->shader_data->rt_uses_alpha_pass()) {
		rt_pass_flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA;
		if (p_material->shader_data->rt_uses_depth_in_alpha_pass()) {
			rt_pass_flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH;
			rt_pass_flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW;
		}
	} else {
		rt_pass_flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE;
		rt_pass_flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH;
		rt_pass_flags |= GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW;
	}

	if (p_material->shader_data->uses_particle_trails) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_PARTICLE_TRAILS;
	}

	if (p_material->shader_data->is_animated() || p_material->shader_data->uses_vertex_previous_frame) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_MOTION_VECTOR;
	}

	if (p_material->shader_data->stencil_enabled) {
		if (p_material->shader_data->stencil_flags & SceneShaderForwardClustered::ShaderData::STENCIL_FLAG_READ) {
			// Stencil materials which read from the stencil buffer must be in the alpha pass.
			// This is critical to preserve compatibility once we'll have the compositor.
			if (!(flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA)) {
				String shader_path = p_material->shader_data->path.is_empty() ? "" : "(" + p_material->shader_data->path + ")";
				ERR_PRINT_ED(vformat("Attempting to use a shader %s that reads stencil but is not in the alpha queue. Ensure the material uses alpha blending or has depth_draw disabled or depth_test disabled.", shader_path));
			}
		}
	}

	SceneShaderForwardClustered::MaterialData *material_shadow = nullptr;
	void *surface_shadow = nullptr;
	if (p_material->shader_data->uses_shared_shadow_material()) {
		flags |= GeometryInstanceSurfaceDataCache::FLAG_USES_SHARED_SHADOW_MATERIAL;
		material_shadow = static_cast<SceneShaderForwardClustered::MaterialData *>(RendererRD::MaterialStorage::get_singleton()->material_get_data(scene_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));

		RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);
		if (shadow_mesh.is_valid()) {
			surface_shadow = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
		}
	} else {
		material_shadow = p_material;
		// A material with its own vertex() keeps the full mesh, unless the shadow mesh only differs in its indices (same
		// vertices and format, own LODs): GrassField3D's shadow-only blade LODs (docs/ideas/gpu-driven-plants.md, 5h).
		RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);
		if (shadow_mesh.is_valid() && mesh_storage->mesh_get_surface_count(shadow_mesh) > p_surface) {
			void *candidate = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
			void *full = mesh_storage->mesh_get_surface(p_mesh, p_surface);
			if (candidate && full && mesh_storage->mesh_surface_get_format(candidate) == mesh_storage->mesh_surface_get_format(full) && mesh_storage->mesh_surface_get_vertex_count(candidate) == mesh_storage->mesh_surface_get_vertex_count(full) && mesh_storage->mesh_surface_get_index_count(candidate, 0) == mesh_storage->mesh_surface_get_index_count(full, 0)) {
				surface_shadow = candidate;
			}
		}
	}
	// A shadow mesh in the surface's own vertex format (not the importer's position-only one) holds shadow-only levels
	// for its own material: shadow passes draw it instead (RenderForwardClustered::_fill_render_list picks its LOD).
	void *surface_shadow_only = nullptr;
	static const bool shadow_only_meshes = GLOBAL_GET("rendering/mesh_lod/lod_change/shadow_only_meshes");
	if (shadow_only_meshes && material_shadow == p_material) {
		RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);
		if (shadow_mesh.is_valid() && p_surface < mesh_storage->mesh_get_surface_count(shadow_mesh)) {
			void *s = mesh_storage->mesh_get_surface(shadow_mesh, p_surface);
			void *own = mesh_storage->mesh_get_surface(p_mesh, p_surface);
			if (s && own && mesh_storage->mesh_surface_get_format(s) == mesh_storage->mesh_surface_get_format(own) && mesh_storage->mesh_surface_get_primitive(s) == mesh_storage->mesh_surface_get_primitive(own)) {
				surface_shadow_only = s;
			}
		}
	}

	GeometryInstanceSurfaceDataCache *sdcache = geometry_instance_surface_alloc.alloc();

	sdcache->flags = flags;
	sdcache->rt_pass_flags = rt_pass_flags;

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
	sdcache->surface_depth = mesh_storage->mesh_surface_same_levels(sdcache->surface, sdcache->surface_shadow) ? sdcache->surface_shadow : sdcache->surface;
	sdcache->surface_shadow_only = surface_shadow_only;

	sdcache->owner = ginstance;

	sdcache->next = ginstance->surface_caches;
	ginstance->surface_caches = sdcache;
	ginstance->rt_surface_count++;

	//sortkey

	sdcache->sort.sort_key1 = 0;
	sdcache->sort.sort_key2 = 0;

	sdcache->sort.surface_index = p_surface;
	sdcache->sort.material_id_hi = (p_material_id & 0xFF000000) >> 24;
	sdcache->sort.material_id_lo = (p_material_id & 0x00FFFFFF);
	sdcache->sort.shader_id = p_shader_id;
	sdcache->sort.geometry_id = p_mesh.get_local_index(); //only meshes can repeat anyway
	sdcache->sort.uses_forward_gi = ginstance->can_sdfgi;
	sdcache->sort.priority = p_material->priority;
	sdcache->sort.uses_projector = ginstance->using_projectors;
	sdcache->sort.uses_softshadow = ginstance->using_softshadows;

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

void RenderForwardClustered::_geometry_instance_add_surface_with_material_chain(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, SceneShaderForwardClustered::MaterialData *p_material, RID p_mat_src, RID p_mesh, bool p_rt_base_pass) {
	SceneShaderForwardClustered::MaterialData *material = p_material;
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();

	_geometry_instance_add_surface_with_material(ginstance, p_surface, material, p_mat_src.get_local_index(), material_storage->material_get_shader_id(p_mat_src), p_mesh);
	// A screen-space overlay (its shader writes POSITION, unless only for raster) is no world geometry: the path tracer
	// leaves it out of the TLAS and draws it over the traced frame (render_forward_clustered_pt.cpp).
	ginstance->surface_caches->rt_base_pass = p_rt_base_pass && !(material->shader_data && material->shader_data->is_screen_overlay());
	ginstance->surface_caches->rt_material = p_mat_src;
	if (ginstance->surface_caches->rt_base_pass) {
		SceneShaderRaytracing::note_surface_material(p_mat_src);
	}

	// The colour pass's own material: an opaque one in place of an opaque one.
	if (p_rt_base_pass && ginstance->data->color_material.is_valid()) {
		const RID color_src = ginstance->data->color_material;
		GeometryInstanceSurfaceDataCache *sdcache = ginstance->surface_caches;
		SceneShaderForwardClustered::MaterialData *color = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(color_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(color_src, &ginstance->data->dependency_tracker);
		}
		if (color && color->shader_data->is_valid() && !(sdcache->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA) && !color->shader_data->uses_alpha_pass()) {
			sdcache->color_material = color;
			if (ginstance->data->pick_material.is_valid()) {
				const RID pick_src = ginstance->data->pick_material;
				SceneShaderForwardClustered::MaterialData *pick = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(pick_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
				if (ginstance->data->dirty_dependencies) {
					material_storage->material_update_dependency(pick_src, &ginstance->data->dependency_tracker);
				}
				if (pick && pick->shader_data->is_valid()) {
					sdcache->pick_material = pick;
				} else {
					sdcache->color_material = nullptr; // not known which pixels it may draw
				}
			}
			// Sorted and grouped (instanced repeats) by what it draws with.
			const uint32_t color_id = color_src.get_local_index();
			sdcache->sort.material_id_hi = (color_id & 0xFF000000) >> 24;
			sdcache->sort.material_id_lo = (color_id & 0x00FFFFFF);
			sdcache->sort.shader_id = material_storage->material_get_shader_id(color_src);
		}
	}

	while (material->next_pass.is_valid()) {
		RID next_pass = material->next_pass;
		material = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(next_pass, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (!material || !material->shader_data->is_valid()) {
			break;
		}
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(next_pass, &ginstance->data->dependency_tracker);
		}
		_geometry_instance_add_surface_with_material(ginstance, p_surface, material, next_pass.get_local_index(), material_storage->material_get_shader_id(next_pass), p_mesh);
	}
}

void RenderForwardClustered::_geometry_instance_add_surface(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, RID p_material, RID p_mesh) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RID m_src;

	m_src = ginstance->data->material_override.is_valid() ? ginstance->data->material_override : p_material;

	SceneShaderForwardClustered::MaterialData *material = nullptr;

	if (m_src.is_valid()) {
		material = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(m_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (!material || !material->shader_data->is_valid()) {
			material = nullptr;
		}
	}

	if (material) {
		if (ginstance->data->dirty_dependencies) {
			material_storage->material_update_dependency(m_src, &ginstance->data->dependency_tracker);
		}
	} else {
		material = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(scene_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		m_src = scene_shader.default_material;
	}

	ERR_FAIL_NULL(material);

	const GeometryInstanceSurfaceDataCache *added_before = ginstance->surface_caches;
	_geometry_instance_add_surface_with_material_chain(ginstance, p_surface, material, m_src, p_mesh, true);

	if (ginstance->data->material_overlay.is_valid()) {
		m_src = ginstance->data->material_overlay;

		material = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(m_src, RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (material && material->shader_data->is_valid()) {
			if (ginstance->data->dirty_dependencies) {
				material_storage->material_update_dependency(m_src, &ginstance->data->dependency_tracker);
			}

			_geometry_instance_add_surface_with_material_chain(ginstance, p_surface, material, m_src, p_mesh, false);
		}
	}

	if (ginstance->surface_caches != added_before && ginstance->surface_caches->next != added_before) {
		for (GeometryInstanceSurfaceDataCache *surf = ginstance->surface_caches; surf != added_before; surf = surf->next) {
			surf->one_of_passes = true;
		}
	}
}

void RenderForwardClustered::_geometry_instance_update(RenderGeometryInstance *p_geometry_instance) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RendererRD::ParticlesStorage *particles_storage = RendererRD::ParticlesStorage::get_singleton();
	GeometryInstanceForwardClustered *ginstance = static_cast<GeometryInstanceForwardClustered *>(p_geometry_instance);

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
			// A mesh part under the records (set_assembly_part()) draws the part MultiMesh's mesh, each record drawing
			// all its part records; a part that can't be drawn so (multimesh_get_assembly_word()) draws nothing.
			const bool part = ginstance->assembly_part.is_valid();
			ginstance->assembly = part ? mesh_storage->multimesh_get_assembly_word(ginstance->assembly_part) : (ginstance->assembly_single_owner ? ASSEMBLY_SINGLE_OWNER : 0);
			if (ginstance->assembly & ASSEMBLY_PART_COUNT_MASK) {
				// The owner mesh's thinning of its parts per level of detail (mesh_set_parts_thinning()).
				ginstance->assembly |= mesh_storage->mesh_get_parts_thin_step(mesh_storage->multimesh_get_mesh(ginstance->data->base)) << ASSEMBLY_THIN_SHIFT;
			}
			RID mesh = part ? ((ginstance->assembly & ASSEMBLY_PART_COUNT_MASK) ? mesh_storage->multimesh_get_mesh(ginstance->assembly_part) : RID()) : mesh_storage->multimesh_get_mesh(ginstance->data->base);
			if (mesh.is_valid() && part) {
				const RID *materials = nullptr;
				uint32_t surface_count;
				// The part's own materials; the records' instance state is the owner's (its materials run it).
				materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				ginstance->instance_state_material = RID();
				ginstance->instance_state_refused = false;
				if (materials) {
					for (uint32_t j = 0; j < surface_count; j++) {
						_geometry_instance_add_surface(ginstance, j, materials[j], mesh);
					}
				}
				ginstance->instance_count = mesh_storage->multimesh_get_instances_to_draw(ginstance->data->base);
			} else if (mesh.is_valid()) {
				const RID *materials = nullptr;
				uint32_t surface_count;

				materials = mesh_storage->mesh_get_surface_count_and_materials(mesh, surface_count);
				ginstance->instance_state_material = RID();
				ginstance->instance_state_refused = false;
				RendererRD::InstanceStateRD::Choice state;
				if (materials) {
					for (uint32_t j = 0; j < surface_count; j++) {
						_geometry_instance_add_surface(ginstance, j, materials[j], mesh);
						// Instance state (docs/ideas/gpu-driven-plants.md): the first material with an instance_state() runs
						// it for the whole MultiMesh; the buffer holds the most vec4s any of them reads.
						scene_shader.instance_state_pass.choose(state, ginstance->data->material_override.is_valid() ? ginstance->data->material_override : materials[j]);
					}
				}
				scene_shader.instance_state_pass.choose_from_parts(state, mesh); // The mesh's parts read their owner record's state.
				ginstance->instance_state_material = state.material;
				ginstance->instance_state_refused = state.refused;
				mesh_storage->multimesh_set_instance_state(ginstance->data->base, state.per, state.cull, true);

				ginstance->instance_count = mesh_storage->multimesh_get_instances_to_draw(ginstance->data->base);
			}
			// Instance bones: a particle_trails material skins each instance against its consecutive records.
			ginstance->trail_steps = mesh_storage->multimesh_bones_per_instance(ginstance->data->base);
			if (ginstance->data->dirty_dependencies) {
				// The path tracer's persistent slots follow the records through DEPENDENCY_CHANGED_MULTIMESH_DATA.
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

	ginstance->base_flags = 0;

	bool store_transform = true;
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
	ginstance->can_sdfgi = false;

	if (!RendererRD::LightStorage::get_singleton()->lightmap_instance_is_valid(ginstance->lightmap_instance)) {
		if (ginstance->voxel_gi_instances[0].is_null() && (ginstance->data->use_baked_light || ginstance->data->use_dynamic_gi)) {
			ginstance->can_sdfgi = true;
		}
	}

	if (ginstance->data->dirty_dependencies) {
		ginstance->data->dependency_tracker.update_end();
		ginstance->data->dirty_dependencies = false;
	}

	ginstance->_renew_rt_surfaces_version();
	ginstance->dirty_list_element.remove_from_list();
}

static RD::FramebufferFormatID _get_color_framebuffer_format_for_pipeline(RD::DataFormat p_color_format, bool p_can_be_storage, RD::TextureSamples p_samples, bool p_specular, bool p_velocity, uint32_t p_view_count) {
	const bool multisampling = p_samples > RD::TEXTURE_SAMPLES_1;
	RD::AttachmentFormat attachment;
	attachment.samples = p_samples;

	RD::AttachmentFormat unused_attachment;
	unused_attachment.usage_flags = RD::AttachmentFormat::UNUSED_ATTACHMENT;

	thread_local Vector<RD::AttachmentFormat> attachments;
	attachments.clear();

	// Color attachment.
	attachment.format = p_color_format;
	attachment.usage_flags = RenderSceneBuffersRD::get_color_usage_bits(false, multisampling, p_can_be_storage);
	attachments.push_back(attachment);

	if (p_specular) {
		attachment.format = RenderForwardClustered::RenderBufferDataForwardClustered::get_specular_format();
		attachment.usage_flags = RenderForwardClustered::RenderBufferDataForwardClustered::get_specular_usage_bits(false, multisampling, p_can_be_storage);
		attachments.push_back(attachment);
	} else {
		attachments.push_back(unused_attachment);
	}

	if (p_velocity) {
		attachment.format = RenderSceneBuffersRD::get_velocity_format();
		attachment.usage_flags = RenderSceneBuffersRD::get_velocity_usage_bits(false, multisampling, p_can_be_storage);
		attachments.push_back(attachment);
	} else {
		attachments.push_back(unused_attachment);
	}

	// Depth attachment.
	attachment.format = RenderSceneBuffersRD::get_depth_format(false, multisampling, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(false, multisampling, p_can_be_storage);
	attachments.push_back(attachment);

	thread_local Vector<RD::FramebufferPass> passes;
	passes.resize(1);
	passes.ptrw()[0].color_attachments.resize(attachments.size() - 1);

	int *color_attachments = passes.ptrw()[0].color_attachments.ptrw();
	for (int64_t i = 0; i < attachments.size() - 1; i++) {
		color_attachments[i] = (attachments[i].usage_flags == RD::AttachmentFormat::UNUSED_ATTACHMENT) ? RD::ATTACHMENT_UNUSED : i;
	}

	passes.ptrw()[0].depth_attachment = attachments.size() - 1;

	return RD::get_singleton()->framebuffer_format_create_multipass(attachments, passes, p_view_count);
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

static RD::FramebufferFormatID _get_depth_framebuffer_format_for_pipeline(bool p_can_be_storage, RD::TextureSamples p_samples, bool p_normal_roughness, bool p_voxelgi, bool p_visibility_ids = false, bool p_motion_vectors = false) {
	const bool multisampling = p_samples > RD::TEXTURE_SAMPLES_1;
	RD::AttachmentFormat attachment;
	attachment.samples = p_samples;

	thread_local LocalVector<RD::AttachmentFormat> attachments;
	attachments.clear();

	attachment.format = RenderSceneBuffersRD::get_depth_format(false, multisampling, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(false, multisampling, p_can_be_storage);
	attachments.push_back(attachment);

	if (p_normal_roughness) {
		attachment.format = RenderForwardClustered::RenderBufferDataForwardClustered::get_normal_roughness_format();
		attachment.usage_flags = RenderForwardClustered::RenderBufferDataForwardClustered::get_normal_roughness_usage_bits(false, multisampling, p_can_be_storage);
		attachments.push_back(attachment);
	}

	if (p_voxelgi) {
		attachment.format = RenderForwardClustered::RenderBufferDataForwardClustered::get_voxelgi_format();
		attachment.usage_flags = RenderForwardClustered::RenderBufferDataForwardClustered::get_voxelgi_usage_bits(false, multisampling, p_can_be_storage);
		attachments.push_back(attachment);
	}

	if (p_visibility_ids) {
		attachment.format = VISIBILITY_IDS_FORMAT;
		attachment.usage_flags = VISIBILITY_IDS_USAGE;
		attachments.push_back(attachment);
	}

	if (p_motion_vectors) {
		// DEPTH_FB_MOTION and its kin: the velocity buffer comes last.
		attachment.format = RenderSceneBuffersRD::get_velocity_format();
		attachment.usage_flags = RenderSceneBuffersRD::get_velocity_usage_bits(false, multisampling, p_can_be_storage);
		attachments.push_back(attachment);
	}

	thread_local Vector<RD::FramebufferPass> passes;
	passes.resize(1);
	passes.ptrw()[0].color_attachments.resize(attachments.size() - 1);

	int *color_attachments = passes.ptrw()[0].color_attachments.ptrw();
	for (int64_t i = 1; i < attachments.size(); i++) {
		color_attachments[i - 1] = (attachments[i].usage_flags == RD::AttachmentFormat::UNUSED_ATTACHMENT) ? RD::ATTACHMENT_UNUSED : i;
	}

	passes.ptrw()[0].depth_attachment = 0;

	return RD::get_singleton()->framebuffer_format_create_multipass(Vector<RD::AttachmentFormat>(attachments), passes);
}

// The weighted blended OIT pass's framebuffer (RenderBufferDataForwardClustered::get_oit_fb): accumulation,
// revealage and the scene depth, single-sampled.
static RD::FramebufferFormatID _get_oit_framebuffer_format_for_pipeline(bool p_can_be_storage) {
	thread_local Vector<RD::AttachmentFormat> attachments;
	attachments.clear();

	RD::AttachmentFormat attachment;
	attachment.usage_flags = RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT;
	attachment.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	attachments.push_back(attachment);
	attachment.format = RD::DATA_FORMAT_R8_UNORM;
	attachments.push_back(attachment);

	attachment.format = RenderSceneBuffersRD::get_depth_format(false, false, p_can_be_storage);
	attachment.usage_flags = RenderSceneBuffersRD::get_depth_usage_bits(false, false, p_can_be_storage);
	attachments.push_back(attachment);

	return RD::get_singleton()->framebuffer_format_create(attachments);
}

// The refraction second layer's depth-only peel passes (_render_refraction_second_layer).
static RD::FramebufferFormatID _get_peel_depth_framebuffer_format_for_pipeline() {
	thread_local Vector<RD::AttachmentFormat> attachments;
	attachments.clear();

	RD::AttachmentFormat attachment;
	attachment.format = PEEL_DEPTH_FORMAT;
	attachment.usage_flags = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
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

static RD::FramebufferFormatID _get_reflection_probe_depth_framebuffer_format_for_pipeline() {
	thread_local LocalVector<RD::AttachmentFormat> attachments;
	attachments.clear();

	RD::AttachmentFormat attachment;
	attachment.format = RendererRD::LightStorage::get_reflection_probe_depth_format();
	attachment.usage_flags = RendererRD::LightStorage::get_reflection_probe_depth_usage_bits();
	attachments.push_back(attachment);

	return RD::get_singleton()->framebuffer_format_create(Vector<RD::AttachmentFormat>(attachments));
}

void RenderForwardClustered::_mesh_compile_pipeline_for_surface(SceneShaderForwardClustered::ShaderData *p_shader, void *p_mesh_surface, bool p_ubershader, bool p_instanced_surface, RSE::PipelineSource p_source, SceneShaderForwardClustered::ShaderData::PipelineKey &r_pipeline_key, Vector<ShaderPipelinePair> *r_pipeline_pairs) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	if (r_pipeline_key.color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICK) {
		r_pipeline_key.color_pass_flags = 0; // a depth-only version, whatever the pass's outputs
	}
	uint64_t input_mask = p_shader->get_vertex_input_mask(r_pipeline_key.version, r_pipeline_key.color_pass_flags, p_ubershader);
	bool pipeline_motion_vectors = r_pipeline_key.color_pass_flags & SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
	bool emulate_point_size = p_shader->uses_point_size && scene_shader.emulate_point_size;
	r_pipeline_key.vertex_format_id = mesh_storage->mesh_surface_get_vertex_format(p_mesh_surface, input_mask, p_instanced_surface, pipeline_motion_vectors, emulate_point_size);
	r_pipeline_key.ubershader = p_ubershader;

	p_shader->pipeline_hash_map.compile_pipeline(r_pipeline_key, r_pipeline_key.hash(), p_source, p_ubershader);

	if (r_pipeline_pairs != nullptr) {
		r_pipeline_pairs->push_back({ p_shader, r_pipeline_key });
	}
}

void RenderForwardClustered::_mesh_compile_pipelines_for_surface(const SurfacePipelineData &p_surface, const GlobalPipelineData &p_global, RSE::PipelineSource p_source, Vector<ShaderPipelinePair> *r_pipeline_pairs) {
	if (_ubershaders_skipped()) {
		return; // nothing to compile ahead: draws compile their specialised pipelines (_ubershaders_skipped)
	}
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	bool octmap_use_storage = !copy_effects->get_raster_effects().has_flag(RendererRD::CopyEffects::RASTER_EFFECT_OCTMAP);

	// Retrieve from the scene shader which groups are currently enabled.
	const bool multiview_enabled = p_global.use_multiview && scene_shader.is_multiview_shader_group_enabled();
	const RD::DataFormat buffers_color_format = _render_buffers_get_preferred_color_format();
	const bool buffers_can_be_storage = _render_buffers_can_be_storage();

	// Set the attributes common to all pipelines.
	SceneShaderForwardClustered::ShaderData::PipelineKey pipeline_key;
	pipeline_key.cull_mode = RD::POLYGON_CULL_DISABLED;
	pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface);
	pipeline_key.wireframe = false;
	pipeline_key.color_split = p_surface.color_split;

	// Grab the shader and surface used for most passes.
	const uint32_t multiview_iterations = multiview_enabled ? 2 : 1;
	const uint32_t lightmap_iterations = p_global.use_lightmaps && p_surface.can_use_lightmap ? 2 : 1;
	const uint32_t alpha_iterations = p_surface.uses_transparent ? 2 : 1;
	for (uint32_t multiview = 0; multiview < multiview_iterations; multiview++) {
		for (uint32_t lightmap = 0; lightmap < lightmap_iterations; lightmap++) {
			for (uint32_t alpha = p_surface.uses_opaque ? 0 : 1; alpha < alpha_iterations; alpha++) {
				// Generate all the possible variants used during the color pass.
				pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_COLOR_PASS;
				pipeline_key.color_pass_flags = 0;

				if (lightmap) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_LIGHTMAP;
				}

				if (alpha) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_TRANSPARENT;
				}

				if (p_surface.color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICK) {
					pipeline_key.version = multiview ? SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW : SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
				}

				if (multiview) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MULTIVIEW;
				} else if (p_global.use_reflection_probes && p_surface.color_split == SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE) {
					// Reflection probe can't be rendered in multiview.
					pipeline_key.framebuffer_format_id = _get_reflection_probe_color_framebuffer_format_for_pipeline(octmap_use_storage);
					_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
					if (!alpha && !p_surface.instanced && !_shader_may_discard(p_surface.shader) && _reflection_probe_draws_own_depth(GLOBAL_GET_CACHED(int, "rendering/reflections/reflection_atlas/reflection_size"))) {
						// What a small face draws without a prepass, culled as an unmirrored instance (the faces are drawn with
						// the cull reversed). The one above is for its frames of fading.
						SceneShaderForwardClustered::ShaderData::PipelineKey own_depth_key = pipeline_key;
						own_depth_key.own_depth = 1;
						own_depth_key.front_face = preserve_front_facing_when_mirrored ? RD::POLYGON_FRONT_FACE_COUNTER_CLOCKWISE : RD::POLYGON_FRONT_FACE_CLOCKWISE;
						own_depth_key.cull_mode = p_surface.shader->get_cull_mode_from_cull_variant(preserve_front_facing_when_mirrored ? SceneShaderForwardClustered::ShaderData::CULL_VARIANT_NORMAL : SceneShaderForwardClustered::ShaderData::CULL_VARIANT_REVERSED);
						_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, own_depth_key, r_pipeline_pairs);
					}
				}

				// View count is assumed to be 2 as the configuration is dependent on the viewport. It's likely a safe assumption for stereo rendering.
				uint32_t view_count = multiview ? 2 : 1;
				pipeline_key.framebuffer_format_id = _get_color_framebuffer_format_for_pipeline(buffers_color_format, buffers_can_be_storage, RD::TextureSamples(p_global.texture_samples), false, false, view_count);
				_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

				// Generate all the possible variants used during the advanced color passes.
				const uint32_t separate_specular_iterations = p_global.use_separate_specular ? 2 : 1;
				const uint32_t motion_vectors_iterations = p_global.use_motion_vectors ? 2 : 1;
				uint32_t base_color_pass_flags = pipeline_key.color_pass_flags;
				for (uint32_t separate_specular = 0; separate_specular < separate_specular_iterations; separate_specular++) {
					for (uint32_t motion_vectors = 0; motion_vectors < motion_vectors_iterations; motion_vectors++) {
						if (!separate_specular && !motion_vectors) {
							// This case was already generated.
							continue;
						}

						pipeline_key.color_pass_flags = base_color_pass_flags;

						if (separate_specular) {
							pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR;
						}

						if (motion_vectors) {
							pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
						}

						pipeline_key.framebuffer_format_id = _get_color_framebuffer_format_for_pipeline(buffers_color_format, buffers_can_be_storage, RD::TextureSamples(p_global.texture_samples), separate_specular, motion_vectors, view_count);
						_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
					}
				}
			}
		}
	}

	if (p_global.use_extra_passes && !multiview_enabled) {
		// The passes the fork draws besides Godot's, which would otherwise compile their ubershader pipeline on the
		// first frame a surface reaches them: a hitch of up to a second each on a cold driver cache.
		const bool single_sample = RD::TextureSamples(p_global.texture_samples) == RD::TEXTURE_SAMPLES_1;
		if (p_surface.uses_oit && single_sample && scene_shader.is_oit_shader_group_enabled()) {
			// Weighted blended OIT (the OIT pass only runs without MSAA and with one view).
			pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_COLOR_PASS;
			pipeline_key.framebuffer_format_id = _get_oit_framebuffer_format_for_pipeline(buffers_can_be_storage);
			for (uint32_t lightmap = 0; lightmap < lightmap_iterations; lightmap++) {
				pipeline_key.color_pass_flags = SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_TRANSPARENT | SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_OIT;
				if (lightmap) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_LIGHTMAP;
				}
				_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
			}
		}
		if (p_surface.uses_screen_texture && p_global.use_refraction_second_layer) {
			// The refraction second layer draws screen-reading surfaces depth-only with their own material.
			pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
			pipeline_key.color_pass_flags = 0;
			pipeline_key.framebuffer_format_id = _get_peel_depth_framebuffer_format_for_pipeline();
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}
		if (p_surface.uses_transparent && p_global.use_transparency_layer && single_sample) {
			// Path tracing with DLSS Ray Reconstruction draws the transparent pass into its own layer, with the
			// colour framebuffer's format.
			pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_COLOR_PASS;
			pipeline_key.framebuffer_format_id = _get_color_framebuffer_format_for_pipeline(buffers_color_format, buffers_can_be_storage, RD::TEXTURE_SAMPLES_1, false, false, 1);
			for (uint32_t lightmap = 0; lightmap < lightmap_iterations; lightmap++) {
				pipeline_key.color_pass_flags = SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_TRANSPARENT | SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_TRANSPARENCY_LAYER;
				if (lightmap) {
					pipeline_key.color_pass_flags |= SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_LIGHTMAP;
				}
				_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
			}
		}
	}

	if (p_global.use_material_bake && !p_surface.color_only && p_surface.shader->uses_bake_output && material_bake_framebuffer_format != RD::INVALID_ID && !multiview_enabled) {
		// scenario_bake_material's bake pass (material_bake_prepare()): drawn with the surface's own shader and mesh.
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_MATERIAL;
		pipeline_key.color_pass_flags = 0;
		pipeline_key.framebuffer_format_id = material_bake_framebuffer_format;
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	if (!p_surface.uses_depth && !p_surface.color_normals) {
		return;
	}

	// Generate the depth pipelines if the material supports depth or it must be part of the shadow pass.
	pipeline_key.color_pass_flags = 0;

	// The prepass of moving surfaces, which also writes their motion vectors (scene_state.prepass_motion): one view, no MSAA.
	const bool prepass_motion = p_global.use_prepass_motion && p_global.texture_samples == RD::TEXTURE_SAMPLES_1 && !multiview_enabled;
	auto compile_prepass_motion = [&](SceneShaderForwardClustered::ShaderData *p_shader, void *p_mesh_surface, bool p_normal_roughness, bool p_visibility_ids) {
		SceneShaderForwardClustered::ShaderData::PipelineKey motion_key = pipeline_key;
		motion_key.color_pass_flags = SceneShaderForwardClustered::PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS;
		motion_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TEXTURE_SAMPLES_1, p_normal_roughness, false, p_visibility_ids, true);
		_mesh_compile_pipeline_for_surface(p_shader, p_mesh_surface, true, p_surface.instanced, p_source, motion_key, r_pipeline_pairs);
	};

	// The normals drawn over a finished depth prepass (normals_after_depth), the setting's own case below.
	const bool after_depth = scene_shader.depth_prepass_enabled && GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/normals_after_depth");

	if (p_global.use_normal_and_roughness) {
		// A lot of different effects rely on normal and roughness being written to during the depth pass.
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS;
		pipeline_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(p_global.texture_samples), true, false);
		pipeline_key.after_depth = after_depth;
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		pipeline_key.after_depth = 0;
		if (prepass_motion && !after_depth) {
			compile_prepass_motion(p_surface.shader, p_surface.mesh_surface, true, false);
		}
	}

	if (p_global.use_visibility_ids && p_global.texture_samples == RD::TEXTURE_SAMPLES_1 && !multiview_enabled) {
		// The same with triangle IDs, for the visibility resolve.
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS;
		pipeline_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TEXTURE_SAMPLES_1, true, false, true);
		pipeline_key.after_depth = after_depth;
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		pipeline_key.after_depth = 0;
		if (prepass_motion && !after_depth) {
			compile_prepass_motion(p_surface.shader, p_surface.mesh_surface, true, true);
		}
	}

	if (p_global.use_voxelgi) {
		// Depth pass with VoxelGI support.
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI;
		pipeline_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(p_global.texture_samples), true, true);
		pipeline_key.after_depth = after_depth;
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		pipeline_key.after_depth = 0;
	}

	if (!p_surface.uses_depth) {
		return;
	}

	if (p_global.use_sdfgi) {
		// Depth pass with SDFGI support.
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_SDF;
		pipeline_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(p_global.texture_samples), false, false);
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

		// Depth pass with SDFGI support for an empty framebuffer.
		pipeline_key.framebuffer_format_id = RD::get_singleton()->framebuffer_format_create_empty();
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	// The dedicated depth passes use a different version of the surface and the shader.
	pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface_depth);
	pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
	pipeline_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TextureSamples(p_global.texture_samples), false, false);
	_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_depth, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	if (prepass_motion) {
		compile_prepass_motion(p_surface.shader_shadow, p_surface.mesh_surface_depth, false, false);
	}
	// The same with triangle IDs beside the depth (ambient occlusion alone reads this view's normals, from the depth).
	auto compile_depth_ids = [&](SceneShaderForwardClustered::ShaderData *p_shader, void *p_mesh_surface) {
		if (!p_global.use_depth_visibility_ids || p_global.texture_samples != RD::TEXTURE_SAMPLES_1 || multiview_enabled) {
			return;
		}
		const SceneShaderForwardClustered::ShaderData::PipelineKey depth_key = pipeline_key;
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS;
		pipeline_key.framebuffer_format_id = _get_depth_framebuffer_format_for_pipeline(buffers_can_be_storage, RD::TEXTURE_SAMPLES_1, false, false, true);
		_mesh_compile_pipeline_for_surface(p_shader, p_mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		if (prepass_motion) {
			compile_prepass_motion(p_shader, p_mesh_surface, false, true);
		}
		pipeline_key = depth_key;
	};
	compile_depth_ids(p_surface.shader_shadow, p_surface.mesh_surface_depth);
	const bool own_camera_depth = p_surface.shader_shadow != p_surface.shader && p_surface.shader->camera_depth_uses_own_shader(true);
	if (own_camera_depth) {
		pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface);
		_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		if (prepass_motion) {
			compile_prepass_motion(p_surface.shader, p_surface.mesh_surface, false, false);
		}
		compile_depth_ids(p_surface.shader, p_surface.mesh_surface);
	}
	pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface_shadow);

	if (p_global.use_shadow_dual_paraboloid) {
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_DP;
		_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	if (p_global.use_shadow_cubemaps) {
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
		pipeline_key.framebuffer_format_id = _get_shadow_cubemap_framebuffer_format_for_pipeline();
		_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
	}

	// Atlas shadowmaps (omni lights) can be in both 16-bit and 32-bit versions.
	const uint32_t use_16_bits_start = p_global.use_32_bit_shadows ? 0 : 1;
	const uint32_t use_16_bits_iterations = p_global.use_16_bit_shadows ? 2 : 1;
	for (uint32_t use_16_bits = use_16_bits_start; use_16_bits < use_16_bits_iterations; use_16_bits++) {
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
		pipeline_key.framebuffer_format_id = _get_shadow_atlas_framebuffer_format_for_pipeline(use_16_bits);
		_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);

		if (p_global.use_shadow_dual_paraboloid) {
			pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS_DP;
			_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_shadow, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}
	}

	if (p_global.use_reflection_probes) {
		// Depth pass for reflection probes. Normally this will be redundant as the format is the exact same as the shadow cubemap.
		pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_DEPTH_PASS;
		pipeline_key.framebuffer_format_id = _get_reflection_probe_depth_framebuffer_format_for_pipeline();
		pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface_depth);
		_mesh_compile_pipeline_for_surface(p_surface.shader_shadow, p_surface.mesh_surface_depth, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		if (own_camera_depth) {
			pipeline_key.primitive_type = mesh_storage->mesh_surface_get_primitive(p_surface.mesh_surface);
			_mesh_compile_pipeline_for_surface(p_surface.shader, p_surface.mesh_surface, true, p_surface.instanced, p_source, pipeline_key, r_pipeline_pairs);
		}
	}
}

RenderForwardClustered::SurfacePipelineData RenderForwardClustered::_surface_pipeline_data(const GeometryInstanceSurfaceDataCache *p_surface_cache) const {
	bool uses_alpha_pass = (p_surface_cache->flags & GeometryInstanceSurfaceDataCache::FLAG_PASS_ALPHA) != 0;
	float multiplied_fade_alpha = p_surface_cache->owner->force_alpha * p_surface_cache->owner->parent_fade_alpha;
	bool uses_fade = (multiplied_fade_alpha < FADE_ALPHA_PASS_THRESHOLD) || p_surface_cache->owner->fade_near || p_surface_cache->owner->fade_far;
	SurfacePipelineData surface;
	surface.mesh_surface = p_surface_cache->surface;
	surface.mesh_surface_shadow = p_surface_cache->surface_shadow;
	surface.mesh_surface_depth = p_surface_cache->surface_depth;
	surface.shader = p_surface_cache->shader;
	surface.shader_shadow = p_surface_cache->shader_shadow;
	surface.instanced = p_surface_cache->owner->mesh_instance.is_valid();
	surface.uses_opaque = !uses_alpha_pass;
	surface.uses_transparent = uses_alpha_pass || uses_fade;
	surface.uses_depth = (p_surface_cache->flags & (GeometryInstanceSurfaceDataCache::FLAG_PASS_DEPTH | GeometryInstanceSurfaceDataCache::FLAG_PASS_OPAQUE | GeometryInstanceSurfaceDataCache::FLAG_PASS_SHADOW)) != 0;
	surface.can_use_lightmap = p_surface_cache->owner->lightmap_instance.is_valid() || p_surface_cache->owner->lightmap_sh;
	surface.uses_oit = (p_surface_cache->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_OIT) != 0;
	surface.uses_screen_texture = (p_surface_cache->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_SCREEN_TEXTURE) != 0;
	return surface;
}

void RenderForwardClustered::_mesh_generate_all_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global) {
	SurfacePipelineData surface = _surface_pipeline_data(p_surface_cache);
	_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
	_mesh_generate_extra_pipelines_for_surface_cache(p_surface_cache);
	if (p_surface_cache->color_material) {
		surface.shader = p_surface_cache->color_material->shader_data;
		surface.color_only = true;
		surface.uses_depth = false;
		surface.uses_oit = false;
		surface.uses_screen_texture = false;
		surface.color_normals = p_surface_cache->pick_material == nullptr;
		_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
		if (p_surface_cache->pick_material) {
			surface.color_split = SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICKED;
			_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
			surface.shader = p_surface_cache->pick_material->shader_data;
			surface.color_split = SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_PICK;
			_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
			surface.shader = p_surface_cache->shader;
			surface.color_split = SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_REST;
			_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
		}
	}
}

void RenderForwardClustered::_mesh_generate_replacement_pipelines(const GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global, SceneShaderForwardClustered::ShaderData *p_from, SceneShaderForwardClustered::ShaderData *p_to) {
	SurfacePipelineData surface = _surface_pipeline_data(p_surface_cache);
	if (surface.shader == p_from) {
		surface.shader = p_to;
	}
	if (surface.shader_shadow == p_from) {
		surface.shader_shadow = p_to;
	}
	_mesh_compile_pipelines_for_surface(surface, p_global, RSE::PIPELINE_SOURCE_SURFACE);
}

// A shader may take a drawn one's place once everything drawn with the old one has its pipelines for the new one:
// those its surfaces are precompiled with, and those the old one was drawn with (the specialised ones, or the first
// frames after the switch would draw with the slower ubershader). Until then the old one stays on screen, as Unreal
// keeps a primitive's old proxy while the pipelines of its new material precache.
bool RenderForwardClustered::_shader_replacement_ready(RID p_shader, RID p_replaced_shader) {
	using ShaderData = SceneShaderForwardClustered::ShaderData;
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
		if (key.vertex_format_id != RD::INVALID_ID && from->get_vertex_input_mask(key.version, key.color_pass_flags, key.ubershader) != to->get_vertex_input_mask(key.version, key.color_pass_flags, key.ubershader)) {
			continue;
		}
		to->pipeline_hash_map.compile_pipeline(key, key.hash(), RSE::PIPELINE_SOURCE_SURFACE, false);
	}
	for (SelfList<GeometryInstanceSurfaceDataCache> *element = geometry_surface_compilation_all_list.first(); element; element = element->next()) {
		const GeometryInstanceSurfaceDataCache *surface_cache = element->self();
		if (surface_cache->shader == from || surface_cache->shader_shadow == from) {
			_mesh_generate_replacement_pipelines(surface_cache, global_pipeline_data_required, from, to);
		}
	}
	return !to->pipeline_hash_map.is_compiling();
}

// The same for a mesh that is not on screen yet: a shader first drawn when something comes into play has nothing
// older to stand in for it, so its owner holds the thing back until this says yes.
bool RenderForwardClustered::_shader_ready_for_mesh(RID p_shader, RID p_mesh, bool p_traced) {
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
	SceneShaderForwardClustered::ShaderData *shader = type == RendererRD::MaterialStorage::SHADER_TYPE_3D ? static_cast<SceneShaderForwardClustered::ShaderData *>(data) : nullptr;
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

void RenderForwardClustered::_update_dirty_geometry_surfaces() {
	while (geometry_instance_dirty_list.first()) {
		_geometry_instance_update(geometry_instance_dirty_list.first()->self());
	}
}

void RenderForwardClustered::geometry_instances_prepare(bool p_undrawn_only) {
	if (!p_undrawn_only || !dirty_geometry_instances_updated || !undrawn_views.is_empty()) {
		_update_dirty_geometry_surfaces(); // First: some of what a view needs follows from the materials there are.
		for (const UndrawnView &view : undrawn_views) {
			_require_pipelines_of_undrawn_view(view);
		}
		_update_dirty_geometry_pipelines();
	}
	if (p_undrawn_only) {
		dirty_geometry_instances_updated = false;
	}
}

// What _render_scene() finds that the view's frames need, by the same conditions, as far as they follow from settings and
// from the materials there are. Lightmaps, VoxelGI, ray traced GI and compositor effects are still found at
// the first drawn frame.
void RenderForwardClustered::_require_pipelines_of_undrawn_view(const UndrawnView &p_view) {
	const Scale3DMode scale_type = _resolve_scale_3d_mode(p_view.scaling_3d_mode);
	const bool one_sample = p_view.msaa_3d == RSE::VIEWPORT_MSAA_DISABLED;

	if (p_view.use_taa || scale_type != SCALE_3D_NONE) {
		scene_shader.enable_advanced_shader_group();
		global_pipeline_data_required.use_motion_vectors = true;
	}
	if (pathtracing_is_used(p_view.environment, p_view.viewport)) {
		return; // Its raster effects are not drawn.
	}
	if (scale_type != SCALE_3D_NONE && scale_type != SCALE_3D_MFX && scene_shader.depth_prepass_enabled && one_sample && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/prepass_motion_vectors")) {
		scene_shader.enable_prepass_motion_shader_group();
		global_pipeline_data_required.use_prepass_motion = true;
	}
	if (global_surface_data.sss_used) {
		scene_shader.enable_advanced_shader_group();
		global_pipeline_data_required.use_separate_specular = true;
	}

	bool normals_read = global_surface_data.normal_texture_used;
	if (p_view.environment.is_valid()) {
		normals_read = normals_read || (environment_get_ssr_enabled(p_view.environment) && !p_view.transparent_bg) || environment_get_ssao_enabled(p_view.environment) || environment_get_ssil_enabled(p_view.environment) || environment_get_sdfgi_enabled(p_view.environment);
	}
	if (normals_read) {
		global_pipeline_data_required.use_normal_and_roughness = true;
		// The triangle IDs beside the normals: for the visibility resolve, or the filter of a culled MultiMesh's records.
		const bool resolve = GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/visibility_resolve") || GLOBAL_GET_CACHED(bool, "rendering/forward_clustered/visibility_resolve_multimesh");
		const bool filter = global_surface_data.multimesh_worth_culling && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/visible_record_filter") && GLOBAL_GET_CACHED(bool, "rendering/gpu_driven/multimesh_culling");
		if (one_sample && (resolve || filter)) {
			scene_shader.enable_visibility_ids_shader_group();
			global_pipeline_data_required.use_visibility_ids = true;
		}
	}
}

void RenderForwardClustered::_update_dirty_geometry_instances() {
	dirty_geometry_instances_updated = true;
	_update_dirty_geometry_surfaces();
	_update_dirty_geometry_pipelines();
}

void RenderForwardClustered::_update_dirty_geometry_pipelines() {
	if (global_pipeline_data_required.key != global_pipeline_data_compiled.key) {
		// Go through the entire list of surfaces and compile pipelines for everything again.
		SelfList<GeometryInstanceSurfaceDataCache> *list = geometry_surface_compilation_all_list.first();
		while (list != nullptr) {
			GeometryInstanceSurfaceDataCache *surface_cache = list->self();
			_mesh_generate_all_pipelines_for_surface_cache(surface_cache, global_pipeline_data_required);

			if (surface_cache->compilation_dirty_element.in_list()) {
				// Remove any elements from the dirty list as they don't need to be processed again.
				geometry_surface_compilation_dirty_list.remove(&surface_cache->compilation_dirty_element);
			}

			list = list->next();
		}

		global_pipeline_data_compiled.key = global_pipeline_data_required.key;
	} else {
		// Compile pipelines only for the dirty list.
		if (!geometry_surface_compilation_dirty_list.first()) {
			return;
		}

		while (geometry_surface_compilation_dirty_list.first() != nullptr) {
			GeometryInstanceSurfaceDataCache *surface_cache = geometry_surface_compilation_dirty_list.first()->self();
			_mesh_generate_all_pipelines_for_surface_cache(surface_cache, global_pipeline_data_compiled);
			surface_cache->compilation_dirty_element.remove_from_list();
		}
	}
}

void RenderForwardClustered::_geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker) {
	switch (p_notification) {
		case Dependency::DEPENDENCY_CHANGED_MATERIAL:
		case Dependency::DEPENDENCY_CHANGED_MESH:
		case Dependency::DEPENDENCY_CHANGED_PARTICLES:
		case Dependency::DEPENDENCY_CHANGED_PARTICLES_INSTANCES:
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH:
		case Dependency::DEPENDENCY_CHANGED_SKELETON_DATA: {
			static_cast<RenderGeometryInstance *>(p_tracker->userdata)->_mark_dirty();
			static_cast<GeometryInstanceForwardClustered *>(p_tracker->userdata)->data->dirty_dependencies = true;
		} break;
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH_DATA: {
			// The path tracer reads the records from the CPU copy each frame they change.
			static_cast<GeometryInstanceForwardClustered *>(p_tracker->userdata)->bump_rt_generation();
		} break;
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH_STATE: {
			GeometryInstanceForwardClustered *ginstance = static_cast<GeometryInstanceForwardClustered *>(p_tracker->userdata);
			if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
				ginstance->update_multimesh_uniform_set();
			}
		} break;
		case Dependency::DEPENDENCY_CHANGED_MULTIMESH_VISIBLE_INSTANCES: {
			GeometryInstanceForwardClustered *ginstance = static_cast<GeometryInstanceForwardClustered *>(p_tracker->userdata);
			ginstance->bump_rt_generation();
			if (ginstance->data->base_type == RSE::INSTANCE_MULTIMESH) {
				ginstance->instance_count = RendererRD::MeshStorage::get_singleton()->multimesh_get_instances_to_draw(ginstance->data->base);
			}
		} break;
		default: {
			//rest of notifications of no interest
		} break;
	}
}
void RenderForwardClustered::_geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker) {
	static_cast<RenderGeometryInstance *>(p_tracker->userdata)->_mark_dirty();
	static_cast<GeometryInstanceForwardClustered *>(p_tracker->userdata)->data->dirty_dependencies = true;
}

RenderGeometryInstance *RenderForwardClustered::geometry_instance_create(RID p_base) {
	RSE::InstanceType type = RSG::utilities->get_base_type(p_base);
	ERR_FAIL_COND_V(!((1 << type) & RSE::INSTANCE_GEOMETRY_MASK), nullptr);

	GeometryInstanceForwardClustered *ginstance = geometry_instance_alloc.alloc();
	ginstance->data = memnew(GeometryInstanceForwardClustered::Data);

	ginstance->data->base = p_base;
	ginstance->data->base_type = type;
	ginstance->data->dependency_tracker.userdata = ginstance;
	ginstance->data->dependency_tracker.changed_callback = _geometry_instance_dependency_changed;
	ginstance->data->dependency_tracker.deleted_callback = _geometry_instance_dependency_deleted;

	if (geometry_instance_rt_index_free_list.is_empty()) {
		ginstance->rt_index = geometry_instance_rt_index_count++;
	} else {
		ginstance->rt_index = geometry_instance_rt_index_free_list[geometry_instance_rt_index_free_list.size() - 1];
		geometry_instance_rt_index_free_list.resize(geometry_instance_rt_index_free_list.size() - 1);
	}
	ginstance->_renew_rt_surfaces_version();

	ginstance->_mark_dirty();

	return ginstance;
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) {
	uint64_t frame = RSG::rasterizer->get_frame_number();
	if (!transform_set) {
		// A new instance (a new base, or a mesh LOD swapped in by instance_set_base) has no previous frame to move
		// from: it starts where it is, as after a teleport. Marking it moved drew it in the motion pass with motion
		// vectors from the identity transform.
		transform_set = true;
		prev_transform = p_transform;
		prev_transform_change_frame = frame;
		transform_status = TransformStatus::TELEPORTED;
		RenderForwardClustered::get_singleton()->_motion_age_add(this);
	} else if (p_transform == transform) {
		// The scene cull sets the transform again whenever it updates the instance for any reason (its bounds after a
		// mesh or MultiMesh change, a dependency): only a changed transform is a move (render_raytracing's _moved()
		// already treats it so). A terrain re-cached after each material change drew in the motion pass.
	} else if (frame != prev_transform_change_frame) {
		prev_transform = transform;
		prev_transform_change_frame = frame;
		transform_status = TransformStatus::MOVED;
		RenderForwardClustered::get_singleton()->_motion_age_add(this);
	} else if (unlikely(transform_status == TransformStatus::TELEPORTED)) {
		prev_transform = transform;
	}

	RenderGeometryInstanceBase::set_transform(p_transform, p_aabb, p_transformed_aabb);
}

void RenderForwardClustered::GeometryInstanceForwardClustered::reset_motion_vectors() {
	prev_transform = transform;
	transform_status = TransformStatus::TELEPORTED;
	RenderForwardClustered::get_singleton()->_motion_age_add(this);
}

void RenderForwardClustered::_motion_age_add(GeometryInstanceForwardClustered *p_instance) {
	if (p_instance->motion_age_index != UINT32_MAX) {
		return;
	}
	MutexLock lock(motion_age_mutex);
	if (p_instance->motion_age_index == UINT32_MAX) {
		p_instance->motion_age_index = motion_age_list.size();
		motion_age_list.push_back(p_instance);
	}
}

void RenderForwardClustered::_motion_age_remove(GeometryInstanceForwardClustered *p_instance) {
	const uint32_t index = p_instance->motion_age_index;
	if (index == UINT32_MAX) {
		return;
	}
	MutexLock lock(motion_age_mutex);
	GeometryInstanceForwardClustered *last = motion_age_list[motion_age_list.size() - 1];
	motion_age_list[index] = last;
	last->motion_age_index = index;
	motion_age_list.resize(motion_age_list.size() - 1);
	p_instance->motion_age_index = UINT32_MAX;
}

void RenderForwardClustered::age_out_moved_instances(uint64_t p_frame) {
	// Backwards, so an instance that settles can take the last one's place.
	for (int64_t i = int64_t(motion_age_list.size()) - 1; i >= 0; i--) {
		GeometryInstanceForwardClustered *instance = motion_age_list[i];
		instance->age_out_motion(p_frame);
		if (instance->transform_status == GeometryInstanceForwardClustered::TransformStatus::NONE) {
			_motion_age_remove(instance);
		}
	}
}

void RenderForwardClustered::GeometryInstanceForwardClustered::age_out_motion(uint64_t p_frame) {
	if (last_aged_frame == p_frame) {
		return; // Already processed this frame (e.g. appears in both raster and RT lists).
	}
	last_aged_frame = p_frame;
	if (transform_status != TransformStatus::NONE && p_frame > prev_transform_change_frame + 1 && prev_transform_change_frame) {
		prev_transform = transform;
		transform_status = TransformStatus::NONE;
	}
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) {
	lightmap_instance = p_lightmap_instance;
	lightmap_uv_scale = p_lightmap_uv_scale;
	lightmap_slice_index = p_lightmap_slice_index;

	_mark_dirty();
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_lightmap_capture(const Color *p_sh9) {
	if (p_sh9) {
		if (lightmap_sh == nullptr) {
			lightmap_sh = RenderForwardClustered::get_singleton()->geometry_instance_lightmap_sh.alloc();
		}

		memcpy(lightmap_sh->sh, p_sh9, sizeof(Color) * 9);
	} else {
		if (lightmap_sh != nullptr) {
			RenderForwardClustered::get_singleton()->geometry_instance_lightmap_sh.free(lightmap_sh);
			lightmap_sh = nullptr;
		}
	}
	_mark_dirty();
}

void RenderForwardClustered::GeometryInstanceForwardClustered::_renew_rt_surfaces_version() {
	rt_surfaces_version = ++RenderForwardClustered::get_singleton()->geometry_instance_rt_surfaces_version;
	bump_rt_generation();
}

RTProceduralState *RenderForwardClustered::GeometryInstanceForwardClustered::_ensure_procedural_state() {
	if (!rt_procedural) {
		rt_procedural = memnew(RTProceduralState);
		SceneShaderRaytracing::procedural_instance_count.increment();
		_renew_rt_surfaces_version();
	}
	return rt_procedural;
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_rt_procedural(bool p_procedural, const AABB &p_aabb) {
	if (p_procedural) {
		RTProceduralState *s = _ensure_procedural_state();
		if (s->culling_aabb != p_aabb) {
			s->dirty = true;
			_renew_rt_surfaces_version();
		}
		s->culling_aabb = p_aabb;
	} else if (rt_procedural) {
		_free_procedural_state();
	}
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_rt_procedural_bounds(const Vector<float> &p_aabb_data, bool p_expose_bounds) {
	RTProceduralState *s = _ensure_procedural_state();
	if (s->aabb_data != p_aabb_data || s->expose_bounds != p_expose_bounds) {
		s->dirty = true;
		_renew_rt_surfaces_version();
	}
	s->aabb_data = p_aabb_data;
	s->expose_bounds = p_expose_bounds;
}

void RenderForwardClustered::GeometryInstanceForwardClustered::_free_procedural_state() {
	if (!rt_procedural) {
		return;
	}
	if (rt_procedural->blas.is_valid()) {
		RD::get_singleton()->free_rid(rt_procedural->blas);
	}
	if (rt_procedural->gpu_buffer.is_valid()) {
		RD::get_singleton()->free_rid(rt_procedural->gpu_buffer);
	}
	memdelete(rt_procedural);
	rt_procedural = nullptr;
	SceneShaderRaytracing::procedural_instance_count.decrement();
	_renew_rt_surfaces_version();
}

void RenderForwardClustered::geometry_instance_free(RenderGeometryInstance *p_geometry_instance) {
	GeometryInstanceForwardClustered *ginstance = static_cast<GeometryInstanceForwardClustered *>(p_geometry_instance);
	ERR_FAIL_NULL(ginstance);
	if (ginstance->lightmap_sh != nullptr) {
		geometry_instance_lightmap_sh.free(ginstance->lightmap_sh);
	}
	ginstance->_free_procedural_state();
	GeometryInstanceSurfaceDataCache *surf = ginstance->surface_caches;
	while (surf) {
		GeometryInstanceSurfaceDataCache *next = surf->next;
		geometry_instance_surface_alloc.free(surf);
		surf = next;
	}
	memdelete(ginstance->data);
	_motion_age_remove(ginstance);
	geometry_instance_rt_index_free_list.push_back(ginstance->rt_index);
	geometry_instance_alloc.free(ginstance);
}

uint32_t RenderForwardClustered::geometry_instance_get_pair_mask() {
	return (1 << RSE::INSTANCE_VOXEL_GI);
}

// A surface of a mesh, drawn as it is with this (valid) shader.
void RenderForwardClustered::_mesh_generate_surface_pipelines(RID p_mesh, uint32_t p_surface, SceneShaderForwardClustered::ShaderData *p_shader, Vector<ShaderPipelinePair> *r_pipeline_pairs) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	RID shadow_mesh = mesh_storage->mesh_get_shadow_mesh(p_mesh);
	void *mesh_surface = mesh_storage->mesh_get_surface(p_mesh, p_surface);
	void *mesh_surface_shadow = mesh_surface;
	SceneShaderForwardClustered::ShaderData *shader_shadow = p_shader;
	if (p_shader->uses_shared_shadow_material()) {
		SceneShaderForwardClustered::MaterialData *material_shadow = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(scene_shader.default_material, RendererRD::MaterialStorage::SHADER_TYPE_3D));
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
	surface.mesh_surface_depth = mesh_storage->mesh_surface_same_levels(mesh_surface, mesh_surface_shadow) ? mesh_surface_shadow : mesh_surface;
	surface.shader = p_shader;
	surface.shader_shadow = shader_shadow;
	surface.instanced = mesh_storage->mesh_needs_instance(p_mesh, true);
	surface.uses_opaque = !p_shader->uses_alpha_pass();
	surface.uses_transparent = p_shader->uses_alpha_pass();
	surface.uses_depth = surface.uses_opaque || (surface.uses_transparent && p_shader->uses_depth_in_alpha_pass());
	surface.can_use_lightmap = mesh_storage->mesh_surface_get_format(mesh_surface) & RSE::ARRAY_FORMAT_TEX_UV2;
	surface.uses_oit = p_shader->blend_mode == SceneShaderForwardClustered::ShaderData::BLEND_MODE_OIT;
	surface.uses_screen_texture = p_shader->uses_screen_texture;
	if (surface.uses_oit && global_pipeline_data_required.use_extra_passes) {
		scene_shader.enable_oit_shader_group();
	}
	_mesh_compile_pipelines_for_surface(surface, global_pipeline_data_required, RSE::PIPELINE_SOURCE_MESH, r_pipeline_pairs);
}

void RenderForwardClustered::mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) {
	RendererRD::MaterialStorage *material_storage = RendererRD::MaterialStorage::get_singleton();
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	uint32_t surface_count = 0;
	const RID *materials = mesh_storage->mesh_get_surface_count_and_materials(p_mesh, surface_count);
	Vector<ShaderPipelinePair> pipeline_pairs;
	for (uint32_t i = 0; i < surface_count; i++) {
		if (materials[i].is_null()) {
			continue;
		}

		SceneShaderForwardClustered::MaterialData *material = static_cast<SceneShaderForwardClustered::MaterialData *>(material_storage->material_get_data(materials[i], RendererRD::MaterialStorage::SHADER_TYPE_3D));
		if (material == nullptr || !material->shader_data->is_valid()) {
			continue;
		}
		_mesh_generate_surface_pipelines(p_mesh, i, material->shader_data, &pipeline_pairs);
	}

	// Wait for all the pipelines that were compiled. This will force the loader to wait on all ubershader pipelines to be ready.
	if (!p_background_compilation && !pipeline_pairs.is_empty()) {
		for (ShaderPipelinePair pair : pipeline_pairs) {
			pair.first->pipeline_hash_map.wait_for_pipeline(pair.second.hash());
		}
	}
}

uint32_t RenderForwardClustered::get_pipeline_compilations(RSE::PipelineSource p_source) {
	return scene_shader.get_pipeline_compilations(p_source);
}

void RenderForwardClustered::enable_features(BitField<FeatureBits> p_feature_bits) {
	if (p_feature_bits.has_flag(FEATURE_MULTIVIEW_BIT)) {
		scene_shader.enable_multiview_shader_group();
	}

	if (p_feature_bits.has_flag(FEATURE_ADVANCED_BIT)) {
		scene_shader.enable_advanced_shader_group(p_feature_bits.has_flag(FEATURE_MULTIVIEW_BIT));
		// What _render_scene() enables by these settings, for the shader baker: with temporal upscaling or motion vectors,
		// then with ambient occlusion or normals where plants are culled on the GPU.
		if (scene_shader.depth_prepass_enabled && bool(GLOBAL_GET("rendering/gpu_driven/prepass_motion_vectors"))) {
			scene_shader.enable_prepass_motion_shader_group();
		}
		const bool resolve = bool(GLOBAL_GET("rendering/forward_clustered/visibility_resolve")) || bool(GLOBAL_GET("rendering/forward_clustered/visibility_resolve_multimesh"));
		if (resolve || (bool(GLOBAL_GET("rendering/gpu_driven/visible_record_filter")) && bool(GLOBAL_GET("rendering/gpu_driven/multimesh_culling")))) {
			scene_shader.enable_visibility_ids_shader_group();
			scene_shader.enable_depth_visibility_ids_shader_group(true);
		}
	}

	if (p_feature_bits.has_flag(FEATURE_VRS_BIT)) {
		gi.enable_vrs_shader_group();
	}

	if (p_feature_bits.has_flag(FEATURE_FOG_ATOMICS_BIT)) {
		RendererRD::Fog::get_singleton()->enable_atomics_shader_group();
	}
}

String RenderForwardClustered::get_name() const {
	return "forward_clustered";
}

void RenderForwardClustered::GeometryInstanceForwardClustered::pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) {
	if (p_voxel_gi_instance_count > 0) {
		voxel_gi_instances[0] = p_voxel_gi_instances[0];
	} else {
		voxel_gi_instances[0] = RID();
	}

	if (p_voxel_gi_instance_count > 1) {
		voxel_gi_instances[1] = p_voxel_gi_instances[1];
	} else {
		voxel_gi_instances[1] = RID();
	}
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) {
	using_projectors = p_projector;
	using_softshadows = p_softshadow;
	_mark_dirty();
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_assembly_part(RID p_part_multimesh) {
	if (assembly_part == p_part_multimesh) {
		return;
	}
	assembly_part = p_part_multimesh;
	data->dirty_dependencies = true;
	_mark_dirty();
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_assembly_single_owner(bool p_enable) {
	if (assembly_single_owner == p_enable) {
		return;
	}
	assembly_single_owner = p_enable;
	_mark_dirty();
}

void RenderForwardClustered::GeometryInstanceForwardClustered::set_assembly_owner_mesh(RID p_mesh) {
	if (assembly_owner_mesh == p_mesh) {
		return;
	}
	assembly_owner_mesh = p_mesh;
	_mark_dirty();
}

void RenderForwardClustered::_update_shader_quality_settings() {
	SceneShaderForwardClustered::ShaderSpecialization specialization = {};
	specialization.decal_use_mipmaps = decals_get_filter() == RSE::DECAL_FILTER_NEAREST_MIPMAPS ||
			decals_get_filter() == RSE::DECAL_FILTER_LINEAR_MIPMAPS ||
			decals_get_filter() == RSE::DECAL_FILTER_NEAREST_MIPMAPS_ANISOTROPIC ||
			decals_get_filter() == RSE::DECAL_FILTER_LINEAR_MIPMAPS_ANISOTROPIC;
	;
	specialization.projector_use_mipmaps = light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_NEAREST_MIPMAPS ||
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS ||
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_NEAREST_MIPMAPS_ANISOTROPIC ||
			light_projectors_get_filter() == RSE::LIGHT_PROJECTOR_FILTER_LINEAR_MIPMAPS_ANISOTROPIC;

	specialization.soft_shadow_samples = soft_shadow_samples_get();
	specialization.penumbra_shadow_samples = penumbra_shadow_samples_get();
	specialization.directional_soft_shadow_samples = directional_soft_shadow_samples_get();
	specialization.directional_penumbra_shadow_samples = directional_penumbra_shadow_samples_get();
	specialization.use_lightmap_bicubic_filter = lightmap_filter_bicubic_get();
	specialization.fog_use_legacy_blending = fog_use_legacy_blending_get();
	specialization.volumetric_fog_sampling = volumetric_fog_sampling_get();
	scene_shader.set_default_specialization(specialization);

	base_uniforms_changed(); //also need this
}

void RenderForwardClustered::motion_vectors_requested() {
	if (early_variant_groups) {
		scene_shader.enable_advanced_shader_group();
	}
}

RenderForwardClustered::RenderForwardClustered() {
	singleton = this;
	RendererRD::MeshStorage::get_singleton()->set_cluster_builds_enabled(true); // Collected by process_cluster_builds() each frame.
	preserve_front_facing_when_mirrored = GLOBAL_GET("rendering/shading/overrides/preserve_front_facing_when_mirrored");
	early_variant_groups = GLOBAL_GET("rendering/shader_compiler/early_variant_groups");

	/* SCENE SHADER */

	{
		String defines;
		defines += get_setting_defines();
		defines += "\n#define SDFGI_OCT_SIZE " + itos(gi.sdfgi_get_lightprobe_octahedron_size()) + "\n";
		defines += "\n#define MAX_DIRECTIONAL_LIGHT_DATA_STRUCTS " + itos(MAX_DIRECTIONAL_LIGHTS) + "\n";

		// Opaque colour passes write no depth: a material that writes feedback may force early fragment tests.
		defines += ShaderRD::setting_define("rendering/driver/depth_prepass/enable", [](const Variant &p_value) {
			return bool(p_value) ? String("#define OPAQUE_DEPTH_PREPASS") : String();
		});
		if (OS::get_singleton()->has_environment("BERLENGA_LATE_DEPTH_TESTS")) {
			// Diagnosis: leaves the materials that write feedback to the driver's late depth tests, to measure their cost.
			defines += "\n#define FEEDBACK_LATE_DEPTH_TESTS\n";
		}
		if (peel_shades_twice()) {
			defines += "\n#define PEEL_SHADES_TWICE\n";
		}

		{
			//lightmaps
			scene_state.max_lightmaps = MAX_LIGHTMAPS;
			defines += "\n#define MAX_LIGHTMAP_TEXTURES " + itos(scene_state.max_lightmaps) + "\n";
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
			defines += "\n#define RT_CAPTURE_UNIFORM_SET " + itos(RT_CAPTURE_UNIFORM_SET) + "\n";
		}
#ifdef REAL_T_IS_DOUBLE
		{
			defines += "\n#define USE_DOUBLE_PRECISION \n";
		}
#endif

		scene_shader.init(defines);
	}

	/* shadow sampler */
	{
		RD::SamplerState sampler;
		sampler.mag_filter = RD::SAMPLER_FILTER_NEAREST;
		sampler.min_filter = RD::SAMPLER_FILTER_NEAREST;
		sampler.enable_compare = true;
		sampler.compare_op = RD::COMPARE_OP_GREATER;
		shadow_sampler = RD::get_singleton()->sampler_create(sampler);
	}

	/* MultiMesh culling (docs/ideas/gpu-driven-plants.md, step 2) */
	{
		Vector<String> modes;
		modes.push_back("\n#define MODE_CULL\n");
		modes.push_back("\n#define MODE_FILL\n");
		modes.push_back("\n#define MODE_CLUSTER\n");
		modes.push_back("\n#define MODE_CLUSTER_FILL\n");
		modes.push_back("\n#define MODE_MARK\n");
		modes.push_back("\n#define MODE_CULL\n#define MM_CULL_BATCHED\n"); // One dispatch per run, MultiMeshes by address.
		modes.push_back("\n#define MODE_ORDER\n"); // Blended MultiMeshes' lists back in record order.
		modes.push_back("\n#define MODE_PART_SETUP\n");
		modes.push_back("\n#define MODE_PART_ARGS\n");
		modes.push_back("\n#define MODE_PART_CULL\n"); // The owners' and the parts' records by address.
		modes.push_back("\n#define MODE_CLUSTER_SETUP\n");
		modes.push_back("\n#define MODE_CLUSTER\n#define MM_CLUSTER_BATCHED\n"); // One dispatch per run, over the copies the cull kept.
		modes.push_back("\n#define MODE_CLUSTER_FILL\n#define MM_CLUSTER_BATCHED\n");
		mm_cull.shader.initialize(modes);
		const bool batched_cull = RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS);
		if (!batched_cull) {
			for (int variant : { 5, 9, 10, 11, 12 }) {
				mm_cull.shader.set_variant_enabled(variant, false);
				mm_cull.shader.set_variant_baked_if_disabled(variant);
			}
		}
		mm_cull.shader_version = mm_cull.shader.version_create();
		if (batched_cull) {
			mm_cull.pipeline_cull_batched = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 5));
			mm_cull.pipeline_part_setup = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 7));
			mm_cull.pipeline_part_args = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 8));
			mm_cull.pipeline_part_cull = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 9));
			mm_cull.pipeline_cluster_setup = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 10));
			mm_cull.pipeline_cluster_batched = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 11));
			mm_cull.pipeline_cluster_fill_batched = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 12));
		}
		mm_cull.pipeline_cull = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 0));
		mm_cull.pipeline_fill = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 1));
		mm_cull.pipeline_cluster = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 2));
		mm_cull.pipeline_cluster_fill = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 3));
		mm_cull.pipeline_mark = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 4));
		mm_cull.pipeline_order = RD::get_singleton()->compute_pipeline_create(mm_cull.shader.version_get_shader(mm_cull.shader_version, 6));
		mm_cull.cluster_supported = RD::get_singleton()->has_feature(RD::SUPPORTS_DRAW_INDIRECT_COUNT);
		// A lone mesh's cluster job has no records: set 1 gets a stand-in.
		{
			// Also the batched cull's states for a MultiMesh without any: never a null address, which a compiler that
			// speculates the load past its guard (llvmpipe does) would read.
			BitField<RD::BufferCreationBits> dummy_flags = 0;
			if (RD::get_singleton()->has_feature(RD::SUPPORTS_BUFFER_DEVICE_ADDRESS)) {
				dummy_flags.set_flag(RD::BUFFER_CREATION_DEVICE_ADDRESS_BIT);
			}
			Vector<uint8_t> zero;
			zero.resize_initialized(64);
			mm_cull.dummy_buffer = RD::get_singleton()->storage_buffer_create(64, zero, 0, dummy_flags);
		}
		{
			Vector<RD::Uniform> uniforms;
			for (int i = 0; i < 2; i++) {
				RD::Uniform u;
				u.uniform_type = RD::UNIFORM_TYPE_STORAGE_BUFFER;
				u.binding = i;
				u.append_id(mm_cull.dummy_buffer);
				uniforms.push_back(u);
			}
			mm_cull.dummy_set = RD::get_singleton()->uniform_set_create(uniforms, mm_cull.shader.version_get_shader(mm_cull.shader_version, 2), 1);
		}

		Vector<String> pyramid_modes;
		pyramid_modes.push_back("\n#define MODE_FROM_DEPTH\n");
		pyramid_modes.push_back("\n");
		mm_cull.pyramid_shader.initialize(pyramid_modes);
		mm_cull.pyramid_shader_version = mm_cull.pyramid_shader.version_create();
		mm_cull.pipeline_pyramid_from_depth = RD::get_singleton()->compute_pipeline_create(mm_cull.pyramid_shader.version_get_shader(mm_cull.pyramid_shader_version, 0));
		mm_cull.pipeline_pyramid_from_level = RD::get_singleton()->compute_pipeline_create(mm_cull.pyramid_shader.version_get_shader(mm_cull.pyramid_shader_version, 1));
		mm_cull.occlusion_buffer = RD::get_singleton()->uniform_buffer_create(sizeof(float) * 20);
		mm_cull.prev_occlusion_buffer = RD::get_singleton()->uniform_buffer_create(sizeof(float) * 20);

		Vector<String> receiver_modes;
		receiver_modes.push_back("\n#define MODE_DEPTH\n");
		receiver_modes.push_back("\n#define MODE_BOXES\n");
		receiver_modes.push_back("\n#define MODE_FOG\n");
		mm_cull.receiver_shader.initialize(receiver_modes);
		mm_cull.receiver_shader_version = mm_cull.receiver_shader.version_create();
		mm_cull.pipeline_receiver_depth = RD::get_singleton()->compute_pipeline_create(mm_cull.receiver_shader.version_get_shader(mm_cull.receiver_shader_version, 0));
		mm_cull.pipeline_receiver_boxes = RD::get_singleton()->compute_pipeline_create(mm_cull.receiver_shader.version_get_shader(mm_cull.receiver_shader_version, 1));
		mm_cull.pipeline_receiver_fog = RD::get_singleton()->compute_pipeline_create(mm_cull.receiver_shader.version_get_shader(mm_cull.receiver_shader_version, 2));
		mm_cull.receiver_column_capacity = 64 * 64;
		mm_cull.receiver_column_buffer = RD::get_singleton()->storage_buffer_create(mm_cull.receiver_column_capacity * sizeof(uint32_t));
		RD::get_singleton()->set_resource_name(mm_cull.receiver_column_buffer, "MM cull receiver columns");
		mm_cull.receiver_mask_buffer = RD::get_singleton()->storage_buffer_create(MultiMeshCull::RECEIVER_MASK_MAX * 80);
		RD::get_singleton()->set_resource_name(mm_cull.receiver_mask_buffer, "MM cull receiver masks");
		mm_cull.receiver_grid_buffer = RD::get_singleton()->storage_buffer_create(MultiMeshCull::RECEIVER_MASK_MAX * MultiMeshCull::RECEIVER_GRID * MultiMeshCull::RECEIVER_GRID * sizeof(uint32_t));
		RD::get_singleton()->set_resource_name(mm_cull.receiver_grid_buffer, "MM cull receiver grids");
		mm_cull.receiver_camera_buffer = RD::get_singleton()->uniform_buffer_create(sizeof(float) * 48);
		mm_cull.receiver_box_buffer = RD::get_singleton()->storage_buffer_create(MultiMeshCull::RECEIVER_BOX_MAX * 2 * 4 * sizeof(float));
		RD::get_singleton()->set_resource_name(mm_cull.receiver_box_buffer, "MM cull receiver boxes");
	}

	/* Mesh shading occlusion lists (the pyramid is the GPU-driven culling's) */
	{
		_mesh_hiz_reserve(1, 1);
	}

	/* OIT resolve */
	{
		Vector<String> modes;
		modes.push_back(SceneShaderForwardClustered::oit_extinction_revealage() ? "\n#define OIT_EXTINCTION\n" : "\n");
		oit_resolve.shader.initialize(modes);
		oit_resolve.shader_version = oit_resolve.shader.version_create();

		// Composite is a premultiplied blend onto the color buffer.
		RD::PipelineColorBlendState::Attachment ba;
		ba.enable_blend = true;
		ba.color_blend_op = RD::BLEND_OP_ADD;
		ba.alpha_blend_op = RD::BLEND_OP_ADD;
		ba.src_color_blend_factor = RD::BLEND_FACTOR_ONE;
		ba.dst_color_blend_factor = RD::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		ba.src_alpha_blend_factor = RD::BLEND_FACTOR_ZERO;
		ba.dst_alpha_blend_factor = RD::BLEND_FACTOR_ONE;
		RD::PipelineColorBlendState blend_state;
		blend_state.attachments.push_back(ba);

		oit_resolve.pipeline.setup(oit_resolve.shader.version_get_shader(oit_resolve.shader_version, 0), RD::RENDER_PRIMITIVE_TRIANGLES, RD::PipelineRasterizationState(), RD::PipelineMultisampleState(), RD::PipelineDepthStencilState(), blend_state, 0);
	}

	{
		Vector<String> modes;
		modes.push_back("\n");
		best_fit_normal.shader.initialize(modes);
		best_fit_normal.shader_version = best_fit_normal.shader.version_create();
		best_fit_normal.pipeline = RD::get_singleton()->compute_pipeline_create(best_fit_normal.shader.version_get_shader(best_fit_normal.shader_version, 0));

		RD::TextureFormat tformat;
		tformat.format = RD::DATA_FORMAT_R8_UNORM;
		tformat.width = 1024;
		tformat.height = 1024;
		tformat.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
		tformat.texture_type = RD::TEXTURE_TYPE_2D;
		best_fit_normal.texture = RD::get_singleton()->texture_create(tformat, RD::TextureView());

		RID shader = best_fit_normal.shader.version_get_shader(best_fit_normal.shader_version, 0);
		ERR_FAIL_COND(shader.is_null());

		Vector<RD::Uniform> uniforms;

		{
			RD::Uniform u;
			u.binding = 0;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(best_fit_normal.texture);
			uniforms.push_back(u);
		}
		RID uniform_set = RD::get_singleton()->uniform_set_create(uniforms, shader, 0);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, best_fit_normal.pipeline);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set, 0);
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, tformat.width, tformat.height, 1);
		RD::get_singleton()->compute_list_end();
	}

	/* DFG LUT */
	{
		Vector<String> modes;
		modes.push_back("\n");
		dfg_lut.shader.initialize(modes);
		dfg_lut.shader_version = dfg_lut.shader.version_create();
		dfg_lut.pipeline = RD::get_singleton()->compute_pipeline_create(dfg_lut.shader.version_get_shader(dfg_lut.shader_version, 0));

		RD::TextureFormat tformat;
		tformat.format = RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
		tformat.width = 128;
		tformat.height = 128;
		tformat.usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT;
		tformat.texture_type = RD::TEXTURE_TYPE_2D;
		dfg_lut.texture = RD::get_singleton()->texture_create(tformat, RD::TextureView());

		RID shader = dfg_lut.shader.version_get_shader(dfg_lut.shader_version, 0);
		ERR_FAIL_COND(shader.is_null());

		Vector<RD::Uniform> uniforms;

		{
			RD::Uniform u;
			u.binding = 0;
			u.uniform_type = RD::UNIFORM_TYPE_IMAGE;
			u.append_id(dfg_lut.texture);
			uniforms.push_back(u);
		}
		RID uniform_set = RD::get_singleton()->uniform_set_create(uniforms, shader, 0);

		RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
		RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, dfg_lut.pipeline);
		RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set, 0);
		RD::get_singleton()->compute_list_dispatch_threads(compute_list, tformat.width, tformat.height, 1);
		RD::get_singleton()->compute_list_end();
	}

	_update_shader_quality_settings();
	_update_global_pipeline_data_requirements_from_project();

	taa = memnew(RendererRD::TAA);
	fsr2_effect = memnew(RendererRD::FSR2Effect);
	dlss_effect = memnew(RendererRD::DLSSEffect);
	ss_effects = memnew(RendererRD::SSEffects);
	visible_draws = memnew(RendererRD::VisibleDraws);
	motion_vectors_store = memnew(RendererRD::MotionVectorsStore);
#ifdef METAL_MFXTEMPORAL_ENABLED
	mfx_temporal_effect = memnew(RendererRD::MFXTemporalEffect);
#endif

	// Raytracing will be initialized lazily when rt_set_enabled(true) is called
}

RenderForwardClustered::~RenderForwardClustered() {
	for (const SceneState::ShadowRecords &records : scene_state.shadow_records_buffers) {
		if (records.buffer.is_valid()) {
			RD::get_singleton()->free_rid(records.buffer);
		}
	}
	for (const RID &b : scene_state.shadow_views_buffers) {
		RD::get_singleton()->free_rid(b);
	}
	{
		const RID buffers[16] = { mm_cull.cluster_batch_buffer, mm_cull.job_buffer, mm_cull.list_buffer, mm_cull.counter_buffer, mm_cull.command_buffer, mm_cull.command_counter_buffer, mm_cull.cluster_job_buffer, mm_cull.cluster_command_buffer, mm_cull.cluster_count_buffer, mm_cull.dummy_buffer, mm_cull.mark_buffer, mm_cull.job_view_buffer, mm_cull.batch_buffer, mm_cull.part_job_buffer, mm_cull.part_range_buffer, mm_cull.stat_part_ranges };
		for (const RID &b : buffers) {
			if (b.is_valid()) {
				RD::get_singleton()->free_rid(b); // The frame set goes with them.
			}
		}
		mm_cull.shader.version_free(mm_cull.shader_version); // The pipelines go with it.
		mm_cull.pyramid_shader.version_free(mm_cull.pyramid_shader_version);
		for (const RID &b : { visibility_resolve.table_buffer, visibility_resolve.tile_buffer, visibility_resolve.tile_draw_buffer, visibility_resolve.tile_cursor_buffer }) {
			if (b.is_valid()) {
				RD::get_singleton()->free_rid(b);
			}
		}
		if (visibility_resolve.tiles_version.is_valid()) {
			visibility_resolve.tiles_shader.version_free(visibility_resolve.tiles_version); // The pipelines go with it.
		}
		if (visibility_stats.shader_version.is_valid()) {
			RD::get_singleton()->free_rid(visibility_stats.buffer);
			if (visibility_stats.classes.is_valid()) {
				RD::get_singleton()->free_rid(visibility_stats.classes);
			}
			visibility_stats.shader.version_free(visibility_stats.shader_version);
		}
		if (mm_cull.sw_list_buffer.is_valid()) {
			RD::get_singleton()->free_rid(mm_cull.sw_list_buffer);
		}
		if (mm_cull.sw_job_buffer.is_valid()) {
			RD::get_singleton()->free_rid(mm_cull.sw_job_buffer);
		}
		_compute_raster_free();
		if (software_raster.vis_buffer.is_valid()) {
			RD::get_singleton()->free_rid(software_raster.vis_buffer);
		}
		if (software_raster.shader_version.is_valid()) {
			software_raster.shader.version_free(software_raster.shader_version); // frees its pipelines
		}
		if (software_raster.emit_version.is_valid()) {
			software_raster.emit_shader.version_free(software_raster.emit_version);
		}
		RD::get_singleton()->free_rid(mm_cull.occlusion_buffer);
		RD::get_singleton()->free_rid(mm_cull.prev_occlusion_buffer);
		mm_cull.receiver_shader.version_free(mm_cull.receiver_shader_version);
		RD::get_singleton()->free_rid(mm_cull.receiver_mask_buffer);
		RD::get_singleton()->free_rid(mm_cull.receiver_grid_buffer);
		RD::get_singleton()->free_rid(mm_cull.receiver_camera_buffer);
		RD::get_singleton()->free_rid(mm_cull.receiver_box_buffer);
		RD::get_singleton()->free_rid(mm_cull.receiver_column_buffer);
		if (mm_cull.stat_prepass_counters.is_valid()) {
			RD::get_singleton()->free_rid(mm_cull.stat_prepass_counters);
		}
		if (mm_cull.counter_snapshot_buffer.is_valid()) {
			RD::get_singleton()->free_rid(mm_cull.counter_snapshot_buffer);
		}
	}

	if (visible_draws != nullptr) {
		memdelete(visible_draws);
		visible_draws = nullptr;
	}

	if (ss_effects != nullptr) {
		memdelete(ss_effects);
		ss_effects = nullptr;
	}

	if (screen_space_shadows != nullptr) {
		memdelete(screen_space_shadows);
		screen_space_shadows = nullptr;
	}

	if (taa != nullptr) {
		memdelete(taa);
		taa = nullptr;
	}

	if (fsr2_effect) {
		memdelete(fsr2_effect);
		fsr2_effect = nullptr;
	}

	if (motion_vectors_store) {
		memdelete(motion_vectors_store);
		motion_vectors_store = nullptr;
	}

#ifdef METAL_MFXTEMPORAL_ENABLED
	if (mfx_temporal_effect) {
		memdelete(mfx_temporal_effect);
		mfx_temporal_effect = nullptr;
	}

#endif

	if (dlss_effect) {
		memdelete(dlss_effect);
		dlss_effect = nullptr;
	}

	RD::get_singleton()->free_rid(shadow_sampler);
	RSG::light_storage->directional_shadow_atlas_set_size(0);

	RD::get_singleton()->free_rid(best_fit_normal.pipeline);
	RD::get_singleton()->free_rid(best_fit_normal.texture);
	best_fit_normal.shader.version_free(best_fit_normal.shader_version);
	oit_resolve.shader.version_free(oit_resolve.shader_version);
	RD::get_singleton()->free_rid(mesh_hiz.recheck_list);
	RD::get_singleton()->free_rid(mesh_hiz.recheck_args);

	RD::get_singleton()->free_rid(dfg_lut.pipeline);
	RD::get_singleton()->free_rid(dfg_lut.texture);
	dfg_lut.shader.version_free(dfg_lut.shader_version);

	if (ltc.lut1_texture.is_valid()) {
		RS::get_singleton()->free_rid(ltc.lut1_texture);
	}
	if (ltc.lut2_texture.is_valid()) {
		RS::get_singleton()->free_rid(ltc.lut2_texture);
	}

	{
		for (const RID &rid : scene_state.uniform_buffers) {
			RD::get_singleton()->free_rid(rid);
		}
		for (const RID &rid : scene_state.implementation_uniform_buffers) {
			RD::get_singleton()->free_rid(rid);
		}
		RD::get_singleton()->free_rid(scene_state.lightmap_buffer);
		RD::get_singleton()->free_rid(scene_state.lightmap_capture_buffer);
		for (uint32_t i = 0; i < RENDER_LIST_MAX; i++) {
			scene_state.instance_buffer[i].uninit();
		}
		memdelete_arr(scene_state.lightmap_captures);
	}

	while (sdfgi_framebuffer_size_cache.begin()) {
		RD::get_singleton()->free_rid(sdfgi_framebuffer_size_cache.begin()->value);
		sdfgi_framebuffer_size_cache.remove(sdfgi_framebuffer_size_cache.begin());
	}
}

bool RenderForwardClustered::GeometryInstanceSurfaceDataCache::is_raster_diced() const {
	return raster_dice_surface != nullptr && raster_dice_frame == RSG::rasterizer->get_frame_number();
}

bool RenderForwardClustered::GeometryInstanceSurfaceDataCache::has_raster_dice_copies() const {
	return raster_dice_copies != nullptr && raster_dice_copies_frame == RSG::rasterizer->get_frame_number();
}
