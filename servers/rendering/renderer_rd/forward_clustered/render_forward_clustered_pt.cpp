/**************************************************************************/
/*  render_forward_clustered_pt.cpp                                       */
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

// ---------------------------------------------------------------------------
// Path tracer synchronization
// ---------------------------------------------------------------------------
//
// Most of the path traced scene is read through raw device addresses: the hit shaders and the RT fog shadows fetch
// vertices, indices, attributes, instance data and material uniforms from the addresses in RT_GeometryData and
// RT_MaterialData, and BLAS builds read their vertex and index buffers the same way. The draw graph only sees
// resources bound through uniform sets, vertex and index bindings and RD calls, so it can't order these accesses.
// Instead of tracking them one by one, every view runs in fixed phases separated by full barriers. A full barrier
// orders every command recorded before it, including those of earlier views and frames, ahead of every command
// recorded after it. No dependency has to be declared anywhere.
//
// The phases of one view, as recorded by _render_scene():
//
//   1. Captures and merges. _record_rt_captures() draws deformed surfaces into the capture arena. build_tlas() then
//      copies them into their cache entries and bakes MultiMesh and particle surfaces into merged buffers. Everything
//      this phase reads and writes is bound or copied through RD, so the graph orders it. Only this phase writes data
//      that is later read through device addresses.
//   -- barrier --  (recorded by RD::acceleration_structure_build_batch())
//   2. Builds. One batch: all dirty BLAS builds, then all BLAS refits, then both TLASes of the view. The batch adds
//      barriers of its own: one before the TLAS builds, which read the BLASes, and one each time the shared scratch
//      buffer is full at its maximum size. The work recorded after the batch overlaps it: the geometry and material
//      tables, decal volumes, scene UBO, sky setup, pre-opaque compositor effects, lights and clusters. None of it may
//      read what the batch builds or write what the batch reads.
//   -- barrier --  (untracked_barrier() before the volumetric fog)
//   3. Readers. The volumetric fog, the trace and the copies of its output. Nothing here may write a buffer that is
//      read through a device address.
//   -- barrier --  (untracked_barrier() after the trace, when the view has an rt_state)
//
// Each barrier protects:
//   - Before the builds: they read, through device addresses, the vertices phase 1 wrote and the mesh data other
//     systems wrote earlier. It also keeps them behind earlier batches, which used the same scratch memory and BLASes.
//   - Before the readers: the fog and the trace read the structures just built. The batch is untracked, so binding
//     the TLAS in a uniform set doesn't order the trace after its build. It also keeps the reads of the batch ahead of
//     the writes of later views and frames.
//   - After the trace: the captures and merges of later views, and other systems in later frames (particles,
//     MultiMesh buffers, mesh surface updates), rewrite buffers the fog and the trace read through device addresses.
//     Their writes are tracked, but the graph doesn't know those buffers were read.
//
// Phase 1 needs no barrier in front of it: earlier batches are behind the barrier before their readers, and earlier
// fog and traces behind the barrier after their trace.
//
// What doesn't need a barrier:
//   - Initial buffer contents. Buffers created with data are uploaded by transfer workers, and
//     RD::buffer_get_device_address() makes the frame wait for that upload. Taking the address is enough.
//   - TLAS instances. The CPU writes them into mapped buffers that aren't reused until their frame is done.
//   - Anything bound through a uniform set (tables, lights, decals, params, textures): the graph orders it as usual.
//
// Acceleration structures don't reference each other: unlike RD::tlas_build(), the batch adds no BLAS to TLAS links.
// Rebuilding or refitting a BLAS leaves every TLAS built from it stale until that TLAS is rebuilt. That's safe because
// every view rebuilds both of its TLASes in its own batch, after its BLAS updates and before its trace, so a BLAS
// updated by a later view only affects TLASes that were already traced. A BLAS may appear only once per batch, since
// the builds of a batch run concurrently. The decal TLAS is the exception: build_decal_volumes() uses the tracked
// RD::blas_build() and RD::tlas_build(), which the graph orders by itself.
//
// Cost: three full barriers per view plus the ones in the batch. Each drains the queue; only the work recorded between
// the batch and the barrier before the readers overlaps the builds.
//
// Checks: in DEV builds, rendering/pathtracing/debug/strict_validation verifies the addresses in the tables and that
// no TLAS is traced after a BLAS it references was freed, rebuilt or refit (render_raytracing_validation.h). Missing
// barriers are not detected. A new pass belongs in the phase matching what it reads and writes; otherwise it needs a
// barrier of its own.

#include "render_forward_clustered_pt.h"

#include "core/config/project_settings.h"
#include "core/object/callable_mp.h"
#include "core/os/os.h"
#include "servers/rendering/renderer_rd/environment/fog.h"
#include "servers/rendering/renderer_rd/forward_clustered/scene_shader_raytracing.h"
#include "servers/rendering/renderer_rd/framebuffer_cache_rd.h"
#include "servers/rendering/renderer_rd/storage_rd/light_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/particles_storage.h"
#include "servers/rendering/renderer_rd/storage_rd/texture_storage.h"
#include "servers/rendering/renderer_rd/uniform_set_cache_rd.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_perf_features.h"
#include "servers/rendering/rendering_server_default.h" // IWYU pragma: keep. RENDER_TIMESTAMP macro uses RSG.

#ifdef __GLIBC__
#include <malloc.h>
#endif

using namespace RendererSceneRenderImplementation;

// The transparent surfaces' own layer under Ray Reconstruction, freed with its
// buffers (`RB_SCOPE_DLSS_RR`).
#define RB_TEX_TRANSPARENCY_LAYER SNAME("transparency_layer")
// The same at the output size, and the traced depth brought up to it to test against.
#define RB_TEX_TRANSPARENCY_LAYER_OUTPUT SNAME("transparency_layer_output")
#define RB_TEX_TRANSPARENCY_DEPTH_OUTPUT SNAME("transparency_depth_output")

void RenderForwardClusteredPT::_render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) {
	ERR_FAIL_NULL(p_render_data);
	// Page feedback (RenderForwardClustered::_render_scene does the same; once a frame either way).
	if (PageFeedbackRD *pf = PageFeedbackRD::get_singleton()) {
		pf->begin_scene(RD::get_singleton()->get_frames_drawn());
	}

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());
	Ref<RenderBufferDataForwardClustered> rb_data;
	if (rb->has_custom_data(RB_SCOPE_FORWARD_CLUSTERED)) {
		// Our forward clustered custom data buffer will only be available when we're rendering our normal view.
		// This will not be available when rendering reflection probes.
		rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	}
	bool is_reflection_probe = p_render_data->reflection_probe.is_valid();

#ifdef __GLIBC__
	// A CPU device compiles its pipelines and keeps its GPU memory on the heap: the driver's shader compiles (path
	// tracing hit groups, raster material pipelines on workers) free gigabytes that glibc keeps in its arenas, and the
	// next compile or acceleration structure build adds to them. Hand the free pages back every few seconds.
	static const bool trim_heap = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
	if (trim_heap) {
		static uint64_t last_trim_usec = 0;
		const uint64_t now_usec = OS::get_singleton()->get_ticks_usec();
		if (now_usec - last_trim_usec > 5000000) {
			last_trim_usec = now_usec;
			malloc_trim(0);
		}
	}
#endif

	// Pipeline precompilation (docs/ideas/pipeline-precompilation.md): a project that traced in an earlier launch on
	// this device sets path tracing up on its first rendered frame, usually a loading screen, and builds the variants
	// it traced most on workers, so its first traced frame is traced rather than drawn raster while they build.
	if (!rt_startup_precompile_checked) {
		rt_startup_precompile_checked = true;
		if (!raytracing && SceneShaderRaytracing::wants_startup_precompile()) {
			_setup_rt();
		}
	}
	if (raytracing && raytracing->get_shader()) {
		raytracing->get_shader()->poll_precompiles();
	}

	bool use_rt = !is_reflection_probe && pathtracing_is_used(p_render_data->environment, p_render_data->viewport) && _setup_rt();
	if (!is_reflection_probe && rb.is_valid() && !rt_gi_history.is_empty() && (use_rt || !_rt_gi_wanted(p_render_data))) {
		_rt_gi_forget(rb->get_render_target());
	}

	// RT pipeline flags (packed with sample count / max bounces). Computed once
	// here and reused at TLAS build and trace dispatch so the uniform set and the
	// pipeline agree on spec-constant values.
	uint32_t rt_flags = SceneShaderRaytracing::RT_FLAG_NONE;
	if (use_rt && rb_data.is_valid() && raytracing && raytracing->get_shader()) {
		RID rt_environment = p_render_data->environment;
		const bool fog_enabled = rt_environment.is_valid() && environment_get_fog_enabled(rt_environment);
		const bool volumetric_fog_enabled = rt_environment.is_valid() && environment_get_volumetric_fog_enabled(rt_environment);
		rt_flags = SceneShaderRaytracing::compute_rt_flags(rt_environment, fog_enabled, volumetric_fog_enabled);
		const bool scale_is_dlss = _resolve_scale_3d_mode(rb) == SCALE_3D_DLSS;
		if ((rt_flags & SceneShaderRaytracing::RT_FLAG_DLSS_RR_ENABLED) && !scale_is_dlss) {
			// Ray Reconstruction runs inside DLSS's upscale, which runs only when the
			// viewport scales with DLSS. Without it the guides would be written for
			// nothing and the frame left raw: trace without them, and say so once.
			WARN_PRINT_ONCE("Path tracing: the Ray Reconstruction denoiser needs the viewport's scaling_3d_mode set to DLSS (Viewport.SCALING_3D_MODE_DLSS, any scale, 1.0 for DLAA). Tracing without a denoiser.");
			rt_flags &= ~uint32_t(SceneShaderRaytracing::RT_FLAG_DLSS_RR_ENABLED);
		}

		// Scene-feature elision: the BaseMaterial3D features no material holds compile out of the hit shaders.
		const uint32_t full_rt_flags = rt_flags;
		rt_flags |= raytracing->scene_elision_flags(p_render_data, rt_flags);
		// While the scene loads, the features its last launch used stay compiled in: one variant built, not one per
		// step of the loading.
		rt_flags = raytracing->get_shader()->predict_loading_variant(rt_flags);

		// A variant's first build runs on a worker thread instead of stalling this frame (seconds on a desktop GPU), and
		// what it has just built holds no material's hit group yet: its surfaces would stay out of the scene until its
		// rebuild lands (seconds to minutes). Meanwhile trace with another variant that draws this frame the same, or
		// the last one while it still fits, otherwise draw this frame raster.
		SceneShaderRaytracing *rt_shader = raytracing->get_shader();
		const uint32_t own_rt_flags = rt_flags;
		const bool own_ready = rt_shader->request_pipeline_bundle(own_rt_flags);
		// With indirect light reuse the passes' variant too (below): one without the other would drop the reuse, or trace nothing.
		const bool own_passes_ready = !(own_rt_flags & SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED) || rt_shader->request_pipeline_bundle(SceneShaderRaytracing::ir_pass_flags(own_rt_flags));
		const uint32_t trace_rt_flags = rt_shader->find_variant_to_trace(own_rt_flags, last_traced_rt_flags, own_ready && own_passes_ready);
		if (trace_rt_flags != UINT32_MAX) {
			rt_flags = trace_rt_flags;
		} else if (!own_ready) {
			use_rt = false;
		}
		if (own_ready) {
			// Keep the variant that leaves nothing out built, so a material that brings a left-out feature back (a
			// snowy area streamed in) is traced with it at once, not drawn raster while it builds. Not on a CPU device:
			// its driver keeps every hit group's compiled code in system memory and links the whole pipeline into one
			// program, so this standby set doubles the memory and its link alone needs gigabytes; a variant takes it
			// minutes to build in any case. The frames traced are the same (this variant only stands by). Only once the
			// traced variant holds every material that has arrived: built beside it while the scene loads, it doubled
			// each rebuild and kept the traced one waiting for the single build lane. One that leaves nothing out and has
			// more fog than this scene does as well.
			static const bool cpu_device = RD::get_singleton()->get_device_type() == RenderingDeviceEnums::DEVICE_TYPE_CPU;
			// Not without async compilation either: there each build holds the frame (the standby alone held one
			// 25 s on the 4090), and a returning feature builds its variant then.
			static const bool async_builds = GLOBAL_GET("rendering/pathtracing/async_shader_compilation");
			if (own_rt_flags != full_rt_flags && !cpu_device && async_builds && rt_shader->is_pipeline_bundle_complete(own_rt_flags)) {
				const uint32_t standby_rt_flags = rt_shader->find_standby_variant(full_rt_flags);
				// With what runs beside it (below), one after the other: a lamp or water that comes back would else take the
				// transparents' light grid away, or the reuse passes, until their variants are built.
				if (rt_shader->request_pipeline_bundle(standby_rt_flags)) {
					if (standby_rt_flags & SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED) {
						rt_shader->request_pipeline_bundle(SceneShaderRaytracing::ir_pass_flags(standby_rt_flags));
					}
					if (SceneShaderRaytracing::light_grid_wanted()) {
						rt_shader->request_pipeline_bundle(SceneShaderRaytracing::light_grid_flags(standby_rt_flags));
					}
					if (SceneShaderRaytracing::caustics_pass_wanted(standby_rt_flags)) {
						rt_shader->request_pipeline_bundle(SceneShaderRaytracing::caustics_flags(standby_rt_flags));
					}
				}
			}
		}
		// Indirect light reuse's passes run in a variant of their own (RT_FLAG_IR_PASSES), so the trace's raygen holds
		// none of their code or registers. Until it is built, trace without reuse when that variant is ready (the
		// passes shade the reused light, so a trace with reuse and no passes would leave it out), otherwise raster.
		if (use_rt && (rt_flags & SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED)) {
			if (!rt_shader->request_pipeline_bundle(SceneShaderRaytracing::ir_pass_flags(rt_flags))) {
				const uint32_t no_reuse = rt_flags & ~uint32_t(SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED | SceneShaderRaytracing::RT_FLAG_IR_ENHANCED); // the plain variant, not one of its own
				if (rt_shader->request_pipeline_bundle(no_reuse)) {
					rt_flags = no_reuse;
				} else {
					use_rt = false;
				}
			}
		}
		// rendering/pathtracing/path_core 1 (one dispatch per bounce): the path core's camera and bounce variants, built
		// beside the trace's; only their raygens compile (RT_FLAG_PATH_CORE is raygen-only). Until both are ready the trace
		// runs in one dispatch.
		if (use_rt && RenderRaytracing::path_core_wanted(rt_flags)) {
			rt_shader->request_pipeline_bundle(SceneShaderRaytracing::path_camera_flags(rt_flags));
			rt_shader->request_pipeline_bundle(SceneShaderRaytracing::path_bounce_flags(rt_flags));
			// rendering/pathtracing/path_core 2: the wavefront's raygen variant too; its shade kernels follow its pipeline.
			if (RenderRaytracing::path_wavefront_wanted(rt_flags) && rt_shader->request_pipeline_bundle(SceneShaderRaytracing::path_wavefront_flags(rt_flags))) {
				rt_shader->request_wavefront_kernels(SceneShaderRaytracing::path_wavefront_flags(rt_flags));
			}
		}
		// The transparents' light grid's variant (one raygen, beside any path core): until it is built, transparents take
		// the raster lights.
		if (use_rt && SceneShaderRaytracing::light_grid_wanted()) {
			rt_shader->request_pipeline_bundle(SceneShaderRaytracing::light_grid_flags(rt_flags));
		}
		// The caustics' photons' variant (one raygen): until it is built, the floor under water is lit evenly.
		if (use_rt && SceneShaderRaytracing::caustics_pass_wanted(rt_flags)) {
			rt_shader->request_pipeline_bundle(SceneShaderRaytracing::caustics_flags(rt_flags));
		}
		// Raster draws every material, a trace only those whose hit shaders are linked.
		// The surfaces that came since the last frame; their raster pipelines wait until the frame has said what it needs.
		_update_dirty_geometry_surfaces();
		if (raytracing->holds_for_materials(p_render_data, use_rt ? rt_flags : own_rt_flags, rb_data->rt_material_hold)) {
			use_rt = false;
			rt_shader->set_traced_variant(rt_flags); // Its build goes first all the same.
		}
		if (use_rt) {
			last_traced_rt_flags = rt_flags;
			rt_shader->set_traced_variant(rt_flags);
		}
	}
	if (perf_render_counted()) {
		// Of the variant traced, which is not this scene's own while that one builds.
		uint32_t left_out = 0;
		for (uint32_t bits = use_rt ? rt_flags & SceneShaderRaytracing::scene_elision_mask(rt_flags) : 0; bits; bits &= bits - 1) {
			left_out++;
		}
		perf_feature_set(PERF_RT_FEATURES_LEFT_OUT, left_out);
	}

	const bool timing_enabled = use_rt &&
			RendererEnvironmentStorage::get_singleton()->environment_get_pathtracing_debug_mode(p_render_data->environment) == SceneShaderRaytracing::RT_DEBUG_TIMING_HEATMAP &&
			RD::get_singleton()->has_feature(RD::SUPPORTS_SHADER_DEVICE_CLOCK);
	if (!timing_enabled && rb->has_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING)) {
		rb->clear_context(RB_SCOPE_RT_TIMING);
	}
	if (!use_rt) {
		_age_out_motion_vectors(p_render_data);

		// Path tracing is off for this view: drop any DLSS Ray Reconstruction state
		if (rb_data.is_valid()) {
			if (raytracing && raytracing->dlss_rr_has_buffers(rb.ptr())) {
				raytracing->dlss_rr_free_buffers(rb.ptr());
			}
			if (raytracing) {
				raytracing->forget_last_trace(p_render_data);
			}
			rb->set_depth_reconstruct_requested(false);
		}
		_prepare_raster_dicing(p_render_data);
		RenderForwardClustered::_render_scene(p_render_data, p_default_bg_color);
		return;
	}

	scene_state.used_uniform_buffer_count = 0;

	static const int texture_multisamples[RSE::VIEWPORT_MSAA_MAX] = { 1, 2, 4, 8 };

	RENDER_TIMESTAMP("Prepare 3D Scene");

	// Compositor effect requirements.
	bool ce_needs_motion_vectors = _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_MOTION_VECTORS);
	bool ce_needs_normal_roughness = _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_NEEDS_ROUGHNESS);

	current_cluster_builder = rb_data->cluster_builder;
	p_render_data->voxel_gi_count = 0;

	ERR_FAIL_NULL(current_cluster_builder);

	p_render_data->cluster_buffer = current_cluster_builder->get_cluster_buffer();
	p_render_data->cluster_size = current_cluster_builder->get_cluster_size();
	p_render_data->cluster_max_elements = current_cluster_builder->get_max_cluster_elements();

	_update_vrs(rb, true); // Berlenga: adaptive VRS keeps path traced frames' raster overlays at full rate.

	RENDER_TIMESTAMP("Setup 3D Scene");

	bool using_debug_mvs = get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_MOTION_VECTORS;
	bool using_taa = rb->get_use_taa();

	Scale3DMode scale_type = _resolve_scale_3d_mode(rb);
	bool using_upscaling = scale_type != SCALE_3D_NONE;

	// Motion vectors are produced by the path tracer (rt_velocity_image)
	bool motion_vectors_required = using_debug_mvs || ce_needs_motion_vectors || using_taa || using_upscaling;

	p_render_data->scene_data->calculate_motion_vectors = motion_vectors_required;
	p_render_data->scene_data->directional_light_count = 0;
	p_render_data->scene_data->opaque_prepass_threshold = 0.99f;

	uint32_t color_pass_flags = 0;
	bool reverse_cull = p_render_data->scene_data->cam_transform.basis.determinant() < 0;

	Size2i screen_size = rb->get_internal_size();
	// Dynamic resolution (RendererViewport::_update_dynamic_resolution(), docs/ideas/dynamic-resolution.md): this frame
	// renders into the top left render_size of buffers kept at the internal size, as Unreal's view rect inside its
	// buffer extent. The trace launches at that size; the passes after it draw into that part (draw list regions) and
	// read it (UV sections); the upscaler takes it as its input subrect. Texture levels stay those of the internal size
	// (the RT scene data keeps it, so the ray cones' pixel and the samplers' bias cancel to the output's level, as
	// DLSS's guide asks with its mip bias log2(render / display)).
	// The render size and what follows from it are read once the frame knows whether it can take one (below).

	if (p_render_data->scene_data->calculate_motion_vectors) {
		color_pass_flags |= COLOR_PASS_FLAG_MOTION_VECTORS;
		scene_shader.enable_advanced_shader_group();
		global_pipeline_data_required.use_motion_vectors = true;
	}

	// Free GPU resources for the screen-space effects the path tracer replaces.
	rb->clear_context(RB_SCOPE_SSIL);
	rb->clear_context(RB_SCOPE_SSAO);
	rb->clear_context(RB_SCOPE_SSR);

	if (p_render_data->scene_data->view_count > 1) {
		color_pass_flags |= COLOR_PASS_FLAG_MULTIVIEW;
		scene_shader.shader.enable_group(SceneShaderForwardClustered::SHADER_GROUP_MULTIVIEW);
		global_pipeline_data_required.use_multiview = true;
	}

	RID color_only_framebuffer = rb_data->get_color_only_fb();
	RendererRD::MaterialStorage::Samplers samplers = rb->get_samplers();

	p_render_data->scene_data->emissive_exposure_normalization = -1.0;

	RD::get_singleton()->draw_command_begin_label("Render Setup");

	_setup_lightmaps(p_render_data, *p_render_data->lightmaps, p_render_data->scene_data->cam_transform);

	p_render_data->scene_data->directional_light_count = _count_directional_lights(p_render_data);

	const uint32_t scene_uniform_buffer_index = _setup_environment(p_render_data, false, screen_size, screen_size, p_default_bg_color, false);

	// May have changed due to the above (light buffer enlarged, as an example).
	_update_render_base_uniform_set();

	_age_out_motion_vectors(p_render_data);

	RENDER_TIMESTAMP("Fill Render Lists");

	// With a nonzero transparency layer budget, blend surfaces are path-traced
	// through the unified TLAS and the raster alpha overlay is skipped.
	// A zero budget restores the legacy raster overlay.
	const bool pt_transparency = rb_data.is_valid() && raytracing && raytracing->get_shader() &&
			GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_transparency_layers") > 0;

	// Screen-space overlays (a shader that writes POSITION: a full-screen quad that marches a medium to the scene's
	// depth, as the weather's distant veils) are no world geometry to trace: they stay out of the TLAS
	// (rt_base_pass) and are drawn over the traced frame against the traced depth, under path-traced transparency too.
	bool pt_overlays = false;
	if (pt_transparency) {
		// Only instances with a screen overlay surface are walked (the rest are traced).
		_fill_render_list(RENDER_LIST_OPAQUE, p_render_data, PASS_MODE_COLOR, false, false, false, false, true, GLOBAL_GET_CACHED(bool, "rendering/pathtracing/pt_only_culling"));
		LocalVector<GeometryInstanceSurfaceDataCache *> &alpha = render_list[RENDER_LIST_ALPHA].elements;
		uint32_t kept = 0;
		for (uint32_t i = 0; i < alpha.size(); i++) {
			if (alpha[i]->shader && alpha[i]->shader->is_screen_overlay()) {
				alpha[kept++] = alpha[i];
			}
		}
		if (kept == 0) {
			render_list[RENDER_LIST_ALPHA].clear();
		} else {
			alpha.resize(kept);
			render_list[RENDER_LIST_ALPHA].element_info.resize(kept);
			render_list[RENDER_LIST_ALPHA].sort_by_reverse_depth_and_priority();
			int *render_info = p_render_data->render_info ? p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE] : (int *)nullptr;
			_fill_instance_data(RENDER_LIST_ALPHA, render_info);
			pt_overlays = true;
		}
	} else {
		// TLAS is built from rt_instances and the path tracer writes velocity itself,
		// so this collapses to populating the ALPHA (transparent) list only.
		_fill_render_list(RENDER_LIST_OPAQUE, p_render_data, PASS_MODE_COLOR, false, false, false, false, true);

		int *render_info = p_render_data->render_info ? p_render_data->render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE] : (int *)nullptr;

		render_list[RENDER_LIST_ALPHA].sort_by_reverse_depth_and_priority();
		_fill_instance_data(RENDER_LIST_ALPHA, render_info);
	}

	// Dynamic resolution's first phase (docs/ideas/dynamic-resolution.md) covers the traced frame and the passes after
	// it; a frame that also uses a raster feature that reads or writes the whole internal size (screen and depth
	// textures read by transparent shaders, compositor effects, MSAA, several views) is given the whole size, at
	// once, and the controller holds it there while the feature is in use. Set every frame, before the render size
	// is read below.
	const Size2i vrs_render_size = rb->get_render_size();
	_dynamic_render_size_hold(rb, p_render_data, nullptr);
	if (rb->get_render_size() != vrs_render_size) {
		_update_vrs(rb, true); // The shading rates were laid out for the smaller part.
	}

	const Size2i render_size = rb->get_render_size();
	const Rect2i render_rect(Point2i(), render_size);
	const Rect2 render_uv(0, 0, float(render_size.x) / float(MAX(screen_size.x, 1)), float(render_size.y) / float(MAX(screen_size.y, 1)));
	// gl_FragCoord in the render size's part to the internal size's pixels, which the clusters are built at.
	const float render_frag_coord_scale = float(screen_size.x) / float(MAX(render_size.x, 1));
	// Screen-space buffers read by screen UV in the scene shader (scene_data_inc.glsl, buffer_uv_scale).
	p_render_data->scene_data->buffer_uv_scale = Vector2(render_uv.size);

	// Captured from build_tlas/update_uniform_set so the trace-dispatch block
	// below can bind without RenderRaytracing keeping hidden "current" state.
	RID rt_uniform_set;
	RTViewportState *rt_state = nullptr;
	bool using_depth_reconstruct = false;
	// Set below and consumed by the sky block further down, which draws the real
	// sky shader into the RT sky texture before the trace dispatch.
	bool pt_sky_screen = false;
	// The screen sky drawn after the trace instead (docs/ideas/pt-sky-after-trace.md): misses leave it out and keep a
	// weight, so the trace no longer waits for the sky's passes, which run beside it on the async queue.
	bool pt_sky_after_trace = false;
	bool pt_sky_detached = false; // Sky passes left beside the trace (set_async_sky_detached).

	const bool rt_available = rb_data.is_valid() && raytracing && raytracing->get_shader();
	// The radiance map's time-sliced band left beside the trace (async-sky.md, "Band beside the trace").
	const bool pt_sky_band_beside = rt_available && RenderRaytracing::sky_band_beside_trace_wanted();
	if (rt_available) {
		RENDER_TIMESTAMP("Build Acceleration Structures");
		RID rt_environment = p_render_data->environment.is_valid() ? p_render_data->environment : RID();

		const bool dlss_rr_enabled = (rt_flags & SceneShaderRaytracing::RT_FLAG_DLSS_RR_ENABLED) != 0;
		if (dlss_rr_enabled) {
			if (scale_type != SCALE_3D_DLSS) {
				WARN_PRINT_ONCE("The DLSS Ray Reconstruction denoiser only runs with the viewport 3D scaling mode set to DLSS; the path traced image is not denoised.");
			}
			raytracing->dlss_rr_ensure_buffers(rb.ptr());
			using_depth_reconstruct = true;
		} else if (raytracing->dlss_rr_has_buffers(rb.ptr())) {
			raytracing->dlss_rr_free_buffers(rb.ptr());
		}

		// The uniform set is built here, ahead of the sky block, so the sky texture
		// has to exist by now even though it is drawn into later this frame. Only
		// worth it when the sky is actually the background: everything else already
		// resolves correctly through the octmap.
		pt_sky_screen = rt_environment.is_valid() &&
				environment_get_pathtracing_sky_shader_enabled(rt_environment) &&
				!p_render_data->transparent_bg &&
				environment_get_background(rt_environment) == RSE::ENV_BG_SKY &&
				environment_get_sky(rt_environment).is_valid();
		if (pt_sky_screen) {
			raytracing->rt_ensure_sky_texture(rb.ptr());
			pt_sky_screen = raytracing->rt_has_sky_texture(rb.ptr());
		}
		// One view (the composite reads view 0) and no debug view (their misses show the sky itself).
		pt_sky_after_trace = pt_sky_screen && RenderRaytracing::sky_after_trace_wanted() && rb->get_view_count() == 1 &&
				environment_get_pathtracing_debug_mode(rt_environment) == 0;
		raytracing->rt_ensure_sky_weight_texture(rb.ptr(), pt_sky_after_trace);
		perf_feature_set(PERF_RT_SKY_AFTER_TRACE, 0); // sky_after_trace_composite()

		_record_rt_captures(p_render_data, rt_flags, samplers, scene_uniform_buffer_index, true);
		rt_state = raytracing->build_tlas(p_render_data, rt_flags, rt_capture_requests);
		if (rt_state) {
			if (rt_flags & SceneShaderRaytracing::RT_FLAG_DECALS_ENABLED) {
				raytracing->build_decal_volumes(rt_state, p_render_data);
			}
			rt_state->sky_screen_enabled = pt_sky_screen;
			rt_state->sky_after_trace = pt_sky_after_trace;
			// Without their variant nothing sends the photons, and the maps are left alone.
			const uint32_t caustics_flags = SceneShaderRaytracing::caustics_flags(rt_flags);
			rt_state->caustics_ready = !SceneShaderRaytracing::caustics_own_pass() ||
					(raytracing->get_shader()->is_pipeline_bundle_ready(caustics_flags) && raytracing->get_shader()->get_raytracing_pipeline(caustics_flags).is_valid());
			raytracing->update_scene_ubo(rt_state, p_render_data, screen_size, p_default_bg_color, rt_flags);
		}
	} else if (rb_data.is_valid() && raytracing && raytracing->dlss_rr_has_buffers(rb.ptr())) {
		// No RT shader available: free DLSS RR buffers so DLSS falls back to SR.
		raytracing->dlss_rr_free_buffers(rb.ptr());
	}

	RD::get_singleton()->draw_command_end_label();

	// Transparent geometry can still use lightmaps; make sure the matching shader
	// group and pipeline requirements are live before we (re)compile pipelines.
	if (scene_state.used_lightmap || scene_state.lightmaps_used > 0) {
		scene_shader.enable_advanced_shader_group(p_render_data->scene_data->view_count > 1);
		global_pipeline_data_required.use_lightmaps = true;
	}

	// Recompile pipelines if any of the requirements changed this frame.
	_update_dirty_geometry_pipelines();

	RID radiance_texture;
	bool draw_sky = false;
	bool draw_sky_fog_only = false;
	// We invert luminance_multiplier for sky so that we can combine it with exposure value.
	float sky_luminance_multiplier = 1.0 / rb->get_luminance_multiplier();
	float sky_brightness_multiplier = 1.0;

	Color clear_color;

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
				RID texture = RendererRD::TextureStorage::get_singleton()->render_target_get_rd_texture(rb->get_render_target());
				bool convert_to_linear = !RendererRD::TextureStorage::get_singleton()->render_target_is_using_hdr(rb->get_render_target());
				copy_effects->copy_to_fb_rect(texture, color_only_framebuffer, Rect2i(), false, false, false, false, RID(), false, false, convert_to_linear);
			} break;
			case RSE::ENV_BG_KEEP: {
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

			// With the screen sky after the trace, its lower resolution passes go on a queue of their own beside it.
			const bool sky_screen_lane = pt_sky_after_trace && RendererRD::SkyRD::screen_scope_available();
			sky.set_res_buffers_async_scope(sky_screen_lane ? RD::ASYNC_COMPUTE_SCOPE_SKY_SCREEN : RD::ASYNC_COMPUTE_SCOPE_SKY);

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

			sky.set_res_buffers_async_scope(RD::ASYNC_COMPUTE_SCOPE_SKY);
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

	bool ce_pre_opaque_wants_resolved = use_msaa &&
			(_compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_COLOR, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE) ||
					_compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE));
	bool ce_post_opaque_resolved_depth = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE);
	bool ce_pre_transparent_resolved_depth = use_msaa && _compositor_effects_has_flag(p_render_data, RSE::COMPOSITOR_EFFECT_FLAG_ACCESS_RESOLVED_DEPTH, RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT);

	SceneShaderForwardClustered::ShaderSpecialization base_specialization = scene_shader.default_specialization;
	base_specialization.use_depth_fog = p_render_data->environment.is_valid() && environment_get_fog_mode(p_render_data->environment) == RSE::EnvironmentFogMode::ENV_FOG_MODE_DEPTH;

	{
		if (ce_pre_opaque_wants_resolved) {
			// The path tracer hasn't produced color/depth yet at this point.
			WARN_PRINT_ONCE("Pre opaque rendering effects can't access resolved color/depth buffers when path tracing.");
		}

		RENDER_TIMESTAMP("Process Pre Opaque Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_OPAQUE, p_render_data);
	}

	// Sky (sun disk), volumetric fog and the remaining raster passes still read
	// the light UBOs and cluster grid, so this runs even with pathtraced transparency.
	{
		p_render_data->shadows_from_ray_queries = rt_state != nullptr;
		// Ray-queried fog shadows stand in for path-traced media; the shadow map fallback needs the raster toggle.
		p_render_data->shadow_renderer = rt_state != nullptr ? RSE::SHADOW_RENDERER_PATH_TRACER : RSE::SHADOW_RENDERER_RASTERIZER;
		uint32_t pt_directional_light_count = 0;
		uint32_t pt_positional_light_count = 0;
		// Pathtraced transparency leaves no raster surface to receive decals.
		_setup_lights_cluster_decals(p_render_data, pt_directional_light_count, pt_positional_light_count, !pt_transparency);

		const bool band_beside = pt_sky_band_beside;
		if ((pt_sky_after_trace || band_beside) && (!RSG::utilities->capturing_timestamps || RD::get_singleton()->is_profiling_async())) {
			// The screen sky's passes run beside the trace: this barrier and the trace's timestamps don't wait for
			// them, its draw after the trace does (pt-sky-after-trace.md). So does the radiance map's time-sliced band,
			// which nothing in the trace reads. Per-pass profiling keeps each pass timed (async-aware profiling times
			// them on their own lane).
			RD::get_singleton()->set_async_sky_detached(pt_sky_after_trace, band_beside);
			pt_sky_detached = true;
		}
		if (rt_available) {
			// The fog and the trace read what the batch built. Recorded this late so the work above can overlap the builds.
			RD::get_singleton()->untracked_barrier();
		}
		RENDER_TIMESTAMP("Update Volumetric Fog");
		_update_pt_volumetric_fog(p_render_data, rt_state, pt_directional_light_count, pt_positional_light_count);
	}

	// Built after the fog update, which the trace samples.
	const uint32_t light_grid_flags = SceneShaderRaytracing::light_grid_flags(rt_flags);
	if (rt_state) {
		rt_state->light_cache_idle_frames = render_list[RENDER_LIST_ALPHA].elements.is_empty() ? MIN(rt_state->light_cache_idle_frames + 1, RTViewportState::LIGHT_CACHE_KEPT_FRAMES) : 0;
		rt_state->light_cache_wanted = SceneShaderRaytracing::light_grid_wanted() && rt_state->light_cache_idle_frames < RTViewportState::LIGHT_CACHE_KEPT_FRAMES &&
				raytracing->get_shader()->is_pipeline_bundle_ready(light_grid_flags) && raytracing->get_shader()->get_raytracing_pipeline(light_grid_flags).is_valid();
		rt_uniform_set = raytracing->update_uniform_set(rt_state, p_render_data, rt_flags);
	}

	// Run the sky shader per pixel into its own target. The trace below reads
	// it for primary-ray misses, so the background matches the raster sky
	// exactly (and stays inside the denoiser's input, unlike a post-trace
	// composite). Indirect rays keep using the octmap.
	if (pt_sky_screen && !pt_sky_after_trace && draw_sky) {
		RID sky_fb = raytracing->rt_get_sky_framebuffer(rb.ptr());
		if (sky_fb.is_valid()) {
			RENDER_TIMESTAMP("Render Sky (Pathtraced Primary Rays)");
			RD::get_singleton()->draw_command_begin_label("Draw Sky (Pathtraced Primary Rays)");
			RD::DrawListID sky_draw_list = RD::get_singleton()->draw_list_begin(sky_fb, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), 1.0f, 0u, render_rect);
			sky.draw_sky(sky_draw_list, rb, p_render_data->environment, sky_fb, time, sky_luminance_multiplier, sky_brightness_multiplier);
			RD::get_singleton()->draw_list_end();
			RD::get_singleton()->draw_command_end_label();
		}
	}

	// Execute raytracing (replaces the opaque + motion vector pass). Without a built TLAS and its uniform set there is nothing valid to trace.
	bool trace = rb_data.is_valid() && raytracing && raytracing->get_shader() && rt_state && rt_uniform_set.is_valid();
#ifdef RT_VALIDATION_ENABLED
	trace = trace && raytracing->rtv_validate_trace(rt_state);
#endif
	if (trace && raytracing->get_shader()->holds_first_trace(rt_flags)) {
		// A CPU device whose materials are still being compiled: the frame shows its clear colour.
		trace = false;
		RD::get_singleton()->draw_list_begin(rb_data->get_color_only_fb(), RD::DRAW_CLEAR_COLOR_0, Vector<Color>({ clear_color }));
		RD::get_singleton()->draw_list_end();
	}
	if (trace) {
		raytracing->get_shader()->mark_traced();
		RD::get_singleton()->draw_command_begin_label("Raytracing");
		RENDER_TIMESTAMP("TLAS Build");

		// Ensure raytracing output textures exist.
		raytracing->rt_ensure_textures(rb.ptr());

		RENDER_TIMESTAMP("Pathtracer");

		// rt_flags was computed at TLAS-build time above and matches what
		// update_uniform_set used, so pipeline + uniform set stay in sync.
		RID rt_pipeline = raytracing->get_shader()->get_raytracing_pipeline(rt_flags);
		if (!rt_pipeline.is_valid()) {
			ERR_PRINT_ONCE_ED("Failed to get raytracing pipeline. Aborting render.");
			RD::get_singleton()->draw_command_end_label();
			return;
		}
		// Bindless set 1 can be unset when no bindless textures are live
		RID bindless_set = raytracing->get_bindless_uniform_set();

		// The trace is split into dispatches short enough that the GPU can be preempted between them, so no single one
		// runs long enough for the system's watchdog to reset the device (Windows TDR after 2 s: VK_ERROR_DEVICE_LOST).
		// Unreal's path tracer splits its dispatches the same way (r.PathTracing.DispatchSize), and Cycles' render
		// scheduler sizes each kernel launch in samples from the time the last ones took. Each dispatch is a band of
		// rows (raytracing_common_inc.glsl, RTLaunchBand); where the frame's samples are too many, runs of each pixel's
		// samples, the runs adding up in the output image's running mean, one raytracing list each so the next run
		// waits for the last. The cap is the samples that fit rendering/pathtracing/max_dispatch_time_ms at the cost
		// measured on the last frames (GPU timestamps), never above rendering/pathtracing/max_samples_per_dispatch.
		// A small dispatch takes one sample's latency times the samples each invocation traces in turn, however few its
		// pixels: so a run holds as few samples as the cap allows and a dispatch as many pixels (one sample of every pixel
		// first, as Cycles' path states and Unreal's passes each hold one sample).
		// Dynamic resolution (RendererViewport::_update_dynamic_resolution()): the frame is traced at its render size, in
		// the top left of buffers kept at the internal size (as Unreal's view rect in its buffer extent); the upscaler
		// reads that part (DLSS's input subrect). The reservoirs that outlive the frame stay on the internal size's grid
		// and reproject into last frame's render size (raytracing_common_inc.glsl, RTLaunchBand.reuse_grid, prev_size).
		const Size2i rt_size = rb->get_render_size();
		const Size2i rt_grid = rb->get_internal_size();
		const Size2i rt_prev = rb->get_prev_render_size();
		const uint32_t reuse_grid = uint32_t(rt_grid.x & 0xffff) | (uint32_t(rt_grid.y & 0xffff) << 16);
		const uint32_t prev_size = uint32_t(rt_prev.x & 0xffff) | (uint32_t(rt_prev.y & 0xffff) << 16);
		static const uint64_t max_samples = MAX((uint64_t)(int64_t)GLOBAL_GET("rendering/pathtracing/max_samples_per_dispatch"), (uint64_t)65536);
		static const double max_dispatch_ns = MAX((double)GLOBAL_GET("rendering/pathtracing/max_dispatch_time_ms"), 1.0) * 1.0e6;
		static const String trace_begin_name = "PT Trace Begin";
		// sample_end of the radiance cache's resolve dispatch (RT_LAUNCH_RC_RESOLVE, raytracing_common_inc.glsl).
		static constexpr uint32_t RT_LAUNCH_RC_RESOLVE = 0xfffffffeu;
		static const String trace_end_name = "PT Trace End "; // followed by the samples traced and the content's first trace (content_change_trace)
		// Cost per sample (ns) measured on an earlier frame; 0 until one is.
		static double ns_per_sample = 0.0;
		// The cost is measured a few frames late, so it cannot see geometry that joins the trace now (a surface leaving
		// its pending state, hair coming into a close-up): a cost per sample past the cap's 20x margin under the
		// watchdog makes dispatches sized at the old cost run past 2 s. A sharp change in what the TLAS holds, either
		// way, or a camera cut (rt_trace_content_changed()) counts as a new, unmeasured cost (the small first cap)
		// until a trace made since has been timed (the timestamp's name says which content it timed, so the first of
		// the new one counts), as Cycles' scheduler restarts small after a scene change.
		// A new pipeline counts the same: a variant swap (flags) or a background rebuild that brings custom hit
		// groups in (water, terrain: several times the standard group's cost a hit) changes the cost a sample at
		// once, and a cap sized on the standard group ran a valley trace past the watchdog the frame the custom
		// variant landed. Cycles' RenderScheduler::reset() drops its measured path trace time on every session
		// reset (scene or shader change) the same way.
		static uint64_t traces = 0;
		static uint64_t content_change_trace = 0;
		static RID content_pipeline;
		static uint32_t content_flags = 0;
		traces++;
		{
			RTTraceContent content;
			content.primitives = raytracing->get_trace_primitives();
			content.instances = raytracing->get_trace_instances();
			content.camera = p_render_data->scene_data->cam_transform;
			content.valid = true;
			const bool pipeline_changed = rt_pipeline != content_pipeline || rt_flags != content_flags;
			if (pipeline_changed || rt_trace_content_changed(rt_state->trace_content, content)) {
				content_change_trace = traces;
				ns_per_sample = 0.0;
			}
			rt_state->trace_content = content;
			content_pipeline = rt_pipeline;
			content_flags = rt_flags;
		}
		{
			RD *rd = RD::get_singleton();
			// The last finished frame's trace (its timestamps come back a few frames late), the latest cost rather
			// than an average: a volume entering the view raises it at once. Not while it may predate a content rise.
			uint64_t begin_ns = 0;
			const uint32_t count = rd->get_captured_timestamps_count();
			for (uint32_t i = 0; i < count; i++) {
				const String name = rd->get_captured_timestamp_name(i);
				if (name == trace_begin_name) {
					begin_ns = rd->get_captured_timestamp_gpu_time(i);
				} else if (begin_ns > 0 && name.begins_with(trace_end_name)) {
					const uint64_t end_ns = rd->get_captured_timestamp_gpu_time(i);
					const int64_t traced = name.get_slicec(' ', 3).to_int();
					const uint64_t content = (uint64_t)name.get_slicec(' ', 4).to_int();
					if (end_ns > begin_ns && traced > 0 && content == content_change_trace) {
						ns_per_sample = double(end_ns - begin_ns) / double(traced);
					}
					begin_ns = 0;
				}
			}
		}
		const uint64_t spp = (uint64_t)MAX(p_render_data->environment.is_valid() ? RendererEnvironmentStorage::get_singleton()->environment_get_pathtracing_samples_per_pixel(p_render_data->environment) : 1, 1);
		const uint64_t width = (uint64_t)MAX(rt_size.width, 1);
		const uint64_t height = (uint64_t)MAX(rt_size.height, 1);
		// Unmeasured: a sample for each invocation the device keeps in flight, which grows with the GPU (196608 on an RTX
		// 4090, under the watchdog up to 10 us a sample there); 16384 where the driver does not say. For the few frames
		// until the cost is known.
		static const uint64_t first_cap = MAX(RD::get_singleton()->limit_get(RD::LIMIT_CONCURRENT_INVOCATIONS), (uint64_t)16384);
		uint64_t cap = ns_per_sample > 0.0 ? uint64_t(MAX(max_dispatch_ns / ns_per_sample, 1.0)) : first_cap;
		cap = CLAMP(cap, (uint64_t)4096, max_samples);
		// Runs of samples need the pixel's work around its samples to be its own (raygen): not with indirect light
		// reuse's reservoir or a co-tenant's depth composite, which traces as bands of whole pixels.
		// ORCA (RenderRaytracing::orca_wanted()): the sparse pixels trace first and fill the map, cleared here once a
		// frame, then the others read it; each pass is its own raytracing list so the second waits for the first.
		const bool orca = RenderRaytracing::orca_wanted(rt_flags) && rt_state->radiance_cache_has_orca && rt_state->radiance_cache_buffer.is_valid();
		const bool split_samples = !orca && (rt_flags & (SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED | SceneShaderRaytracing::RT_FLAG_DEPTH_COMPOSITE_ENABLED)) == 0;
		// Runs of as few samples as the cap allows: the whole frame's pixels each take one before any takes a second.
		const uint64_t run_samples = (split_samples && width * height * spp > cap) ? CLAMP(cap / (width * height), (uint64_t)1, spp) : spp;
		const uint32_t band_rows = (uint32_t)CLAMP(cap / (width * run_samples), (uint64_t)1, height);
		const RID hit_sbt = raytracing->get_shader()->get_hit_sbt(rt_flags);
		// BERLENGA_PT_DISPATCH_LOG=1: how each trace was cut into dispatches and the cost it was sized at, to tell a
		// dispatch that ran past the GPU watchdog from a hang or fault inside a short one.
		static const bool dispatch_log = OS::get_singleton()->get_environment("BERLENGA_PT_DISPATCH_LOG") == "1";
		if (dispatch_log) {
			const uint64_t runs = (spp + run_samples - 1) / run_samples;
			const uint64_t bands = (height + band_rows - 1) / band_rows;
			print_line(vformat("PT_DISPATCH trace %d: %dx%d, %d spp, cap %d samples (max %d, %.1f ms), cost %.2f ns/sample%s, %d runs of %d samples x %d bands of %d rows = %d dispatches of up to %d samples, flags 0x%x, features 0x%x, thin share %.3f, gas %s, primitives %d, pipeline %d, changed at trace %d",
					(int64_t)traces, (int64_t)width, (int64_t)height, (int64_t)spp, (int64_t)cap, (int64_t)max_samples, max_dispatch_ns * 1.0e-6, ns_per_sample, ns_per_sample > 0.0 ? "" : " (unmeasured)",
					(int64_t)runs, (int64_t)run_samples, (int64_t)bands, (int64_t)band_rows, (int64_t)(runs * bands), (int64_t)(width * band_rows * run_samples), (int64_t)rt_flags, (int64_t)rt_state->traced_features, rt_state->traced_thin_share, rt_state->volume_active ? "on" : "off",
					(int64_t)rt_state->trace_content.primitives, (int64_t)rt_pipeline.get_id(), (int64_t)content_change_trace));
		}

		// The radiance cache's resolve (raytracing_radiance_cache_inc.glsl) in its own dispatch before the trace, as
		// SHaRC resolves between its update and query passes: folded inside the trace, a path could read a cell before
		// or after its thread had resolved it, and the image changed with the GPU's thread order. The light visibility
		// memory folds the last trace's outcomes in the same dispatch (lights_vis_fold(), raytracing_lights_inc.glsl),
		// for the same reason. A thread per slot stripe; each part returns at once when its feature is off.
		{
			static constexpr uint32_t RC_RESOLVE_SIDE = 256;
			// Its own entry in the GPU profile (--gpu-profile): the time up to "PT Trace Begin".
			RENDER_TIMESTAMP("PT Cache Resolve");
			RD::RaytracingListID resolve_list = RD::get_singleton()->raytracing_list_begin();
			RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(resolve_list, rt_pipeline);
			RD::get_singleton()->raytracing_list_bind_uniform_set(resolve_list, rt_uniform_set, 0);
			if (bindless_set.is_valid()) {
				RD::get_singleton()->raytracing_list_bind_uniform_set(resolve_list, bindless_set, 1);
			}
			const uint32_t band[10] = { 0u, RC_RESOLVE_SIDE, 0u, RT_LAUNCH_RC_RESOLVE, 0u, 0u, 0u, 0u, reuse_grid, prev_size };
			RD::get_singleton()->raytracing_list_set_push_constant(resolve_list, band, sizeof(band));
			RD::get_singleton()->raytracing_list_trace_rays(resolve_list, 0, hit_sbt, RC_RESOLVE_SIDE, RC_RESOLVE_SIDE, 1);
			RD::get_singleton()->raytracing_list_end();
		}
		// The caustics' photons (rendering/pathtracing/caustics_own_pass, rt_caustics_photon()): a thread a pixel, as when they
		// ran at the head of the trace, but their rays are not mixed with the paths' and the trace's raygen holds none of their
		// code. The trace reads the map the last frame wrote. Then the rays that look for water on dry ground, packed in a
		// launch of their own (rt_caustics_probe()).
		if (rt_state->caustics_active && SceneShaderRaytracing::caustics_own_pass()) {
			RENDER_TIMESTAMP("PT Caustic Photons");
			const uint32_t caustics_flags = SceneShaderRaytracing::caustics_flags(rt_flags);
			RD::RaytracingListID photon_list = RD::get_singleton()->raytracing_list_begin();
			RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(photon_list, raytracing->get_shader()->get_raytracing_pipeline(caustics_flags));
			RD::get_singleton()->raytracing_list_bind_uniform_set(photon_list, rt_uniform_set, 0);
			if (bindless_set.is_valid()) {
				RD::get_singleton()->raytracing_list_bind_uniform_set(photon_list, bindless_set, 1);
			}
			const RID photon_hit_sbt = raytracing->get_shader()->get_hit_sbt(caustics_flags);
			for (uint32_t y = 0; y < (uint32_t)height; y += band_rows) {
				const uint32_t band[10] = { y, (uint32_t)height, 0u, 0u, 0u, 0u, (uint32_t)width & 0xffffu, 0u, reuse_grid, prev_size };
				RD::get_singleton()->raytracing_list_set_push_constant(photon_list, band, sizeof(band));
				RD::get_singleton()->raytracing_list_trace_rays(photon_list, 0, photon_hit_sbt, (uint32_t)width, MIN(band_rows, (uint32_t)height - y), 1);
			}
			if (GLOBAL_GET_CACHED(bool, "rendering/pathtracing/caustics_by_need")) {
				static constexpr uint32_t RT_PASS_CAUSTICS_PROBES = 13u; // raytracing_common_inc.glsl
				// orca_phase 3: the frame's columns come from the push constant, since this launch is narrower.
				const uint32_t band[10] = { 0u, (uint32_t)height, 0u, 0u, RT_PASS_CAUSTICS_PROBES, 3u, (uint32_t)width & 0xffffu, 0u, reuse_grid, prev_size };
				RD::get_singleton()->raytracing_list_set_push_constant(photon_list, band, sizeof(band));
				const uint32_t columns = 2u * Math::division_round_up((uint32_t)width, 8u);
				const uint32_t rows = Math::division_round_up((uint32_t)height, 4u) + Math::division_round_up((uint32_t)height, 8u);
				RD::get_singleton()->raytracing_list_trace_rays(photon_list, 0, photon_hit_sbt, columns, rows, 1);
			}
			RD::get_singleton()->raytracing_list_end();
		}
		// ORCA (RenderRaytracing::orca_wanted()): the map, after the history cells (which the resolve above serves), is
		// cleared before the sparse pass.
		if (orca) {
			RD::get_singleton()->buffer_clear(rt_state->radiance_cache_buffer, RT_RADIANCE_CACHE_UINTS * sizeof(uint32_t), RT_ORCA_UINTS * sizeof(uint32_t));
		}
		// ORCA's per-frame draw of each tile's sparse pixel (rt_orca_tile_slot()).
		static uint32_t orca_seed = 0;
		orca_seed += orca ? 1u : 0u;
		// rendering/pathtracing/path_core 1 (docs/ideas/pt-core-occupancy.md, Form A, RE Engine's one dispatch per bounce):
		// the trace's variant traces every camera segment and parks each path in the path queue, the bounce variant takes
		// the parked paths one segment further per dispatch (max_bounces of them), and the trace's variant finishes them
		// (segments past those, training, output). Each its own raytracing list, so each waits for the last. Same image as
		// one dispatch. One sample a pixel, whole pixels (no runs of samples), no ORCA.
		const uint32_t path_camera_flags = SceneShaderRaytracing::path_camera_flags(rt_flags);
		const uint32_t path_bounce_flags = SceneShaderRaytracing::path_bounce_flags(rt_flags);
		const bool path_core = RenderRaytracing::path_core_wanted(rt_flags) && !orca && spp == 1 && run_samples >= spp &&
				rt_state->path_queue_paths >= uint32_t(width) && // a pool of whole rows of the internal width at least (rt_pq_capacity())
				raytracing->get_shader()->is_pipeline_bundle_ready(path_camera_flags) && raytracing->get_shader()->is_pipeline_bundle_ready(path_bounce_flags) &&
				raytracing->get_shader()->get_raytracing_pipeline(path_camera_flags).is_valid() && raytracing->get_shader()->get_raytracing_pipeline(path_bounce_flags).is_valid();
		// rendering/pathtracing/path_core 2 (docs/ideas/pt-core-occupancy.md, Form B): the bounce passes as a wavefront. Per
		// bounce and band of rows: extend (the wavefront variant traces each parked path's segment; a hit records itself for
		// its hit group's shade kernel and the path waits, a miss goes on as in a bounce pass), the sort by hit group, one
		// compute kernel a hit group shades its hits (its closest hit's code), then resume (the variant redoes the segment
		// up to its trace from the parked state, takes the shaded hit, traces the rays the kernel could not: the sky's
		// visibility ray and the queued shadow rays, and parks the path). Path core 1 runs the camera and finish passes.
		// Same image. Not with simulated gas in the frame (the kernels' sky ray assumes none); until its kernels are built,
		// the bounce passes run as path core 1's.
		const uint32_t path_wf_flags = SceneShaderRaytracing::path_wavefront_flags(rt_flags);
		const bool path_wavefront = path_core && RenderRaytracing::path_wavefront_wanted(rt_flags) && !rt_state->volume_active && rt_state->path_wf_capacity == rt_state->path_queue_paths && rt_state->path_wf_capacity > 0 &&
				!rt_state->scene_uniforms.is_empty() && raytracing->get_shader()->is_pipeline_bundle_ready(path_wf_flags) &&
				raytracing->get_shader()->get_raytracing_pipeline(path_wf_flags).is_valid() && raytracing->get_shader()->request_wavefront_kernels(path_wf_flags);
		// In every frame, timed or not: the trace's own time sizes the dispatches of the next ones.
		RD::get_singleton()->capture_timestamp(trace_begin_name);
		if (path_core) {
			const RID camera_pipeline = raytracing->get_shader()->get_raytracing_pipeline(path_camera_flags);
			const RID camera_hit_sbt = raytracing->get_shader()->get_hit_sbt(path_camera_flags);
			const RID bounce_pipeline = raytracing->get_shader()->get_raytracing_pipeline(path_bounce_flags);
			const RID bounce_hit_sbt = raytracing->get_shader()->get_hit_sbt(path_bounce_flags);
			const uint32_t bounce_passes = (rt_flags >> SceneShaderRaytracing::RT_MAX_BOUNCES_SHIFT) & SceneShaderRaytracing::RT_MAX_BOUNCES_MASK;
			static constexpr uint32_t RT_PASS_PATH_CAMERA = 5u; // raytracing_common_inc.glsl
			static constexpr uint32_t RT_PASS_PATH_BOUNCE = 6u;
			static constexpr uint32_t RT_PASS_PATH_FINISH = 7u;
			static constexpr uint32_t RT_PASS_PATH_EXTEND = 8u;
			static constexpr uint32_t RT_PASS_PATH_RESUME = 9u;
			// The pool (RenderRaytracing::path_pool_paths()): as many whole rows as the queue's planes hold. Each pool runs
			// through every pass, then the next, so the queue holds a pool's paths (raytracing_common_inc.glsl rt_pq_local()).
			// Every pass carries the planes' size in word 7 (rt_pq_capacity()); the wavefront runs its passes on a whole pool.
			const uint32_t pool_paths = rt_state->path_queue_paths;
			const uint32_t pool_rows = CLAMP(pool_paths / (uint32_t)width, 1u, (uint32_t)height);
			if (dispatch_log) {
				print_line(vformat("PT_DISPATCH trace %d: path core, camera + %d bounce + finish passes, camera flags 0x%x, bounce flags 0x%x, pools of %d rows (%d paths)%s", (int64_t)traces, (int64_t)bounce_passes, (int64_t)path_camera_flags, (int64_t)path_bounce_flags,
						(int64_t)pool_rows, (int64_t)pool_paths,
						path_wavefront ? vformat(", wavefront flags 0x%x, %d hit groups", (int64_t)path_wf_flags, (int64_t)raytracing->get_shader()->get_wavefront_kernel_slots(path_wf_flags)) : String()));
			}
			for (uint32_t pool_y = 0; pool_y < (uint32_t)height; pool_y += pool_rows) {
				const uint32_t pool_end = MIN(pool_y + pool_rows, (uint32_t)height);
				// The profiler's timestamps name the first pool's passes, then one for the other pools (its 256 queries a
				// frame would not hold every pool's).
				if (pool_y == pool_rows) {
					RENDER_TIMESTAMP("PT Path Other Pools");
				}
				for (uint32_t i = 0; i <= bounce_passes + 1; i++) {
					const bool bounce = i > 0 && i <= bounce_passes;
					if (bounce && path_wavefront) {
						const RID wf_pipeline = raytracing->get_shader()->get_raytracing_pipeline(path_wf_flags);
						const RID wf_hit_sbt = raytracing->get_shader()->get_hit_sbt(path_wf_flags);
						for (uint32_t step = 0; step < 2; step++) {
							if (pool_y == 0) {
								RENDER_TIMESTAMP(vformat(step == 0 ? "PT Path Extend %d" : "PT Path Resume %d", i));
							}
							const uint32_t band[10] = { pool_y, (uint32_t)height, 0u, 0u, step == 0 ? RT_PASS_PATH_EXTEND : RT_PASS_PATH_RESUME, 0u, (uint32_t)width & 0xffffu, pool_paths, reuse_grid, prev_size };
							RD::RaytracingListID wf_list = RD::get_singleton()->raytracing_list_begin();
							RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(wf_list, wf_pipeline);
							RD::get_singleton()->raytracing_list_bind_uniform_set(wf_list, rt_uniform_set, 0);
							if (bindless_set.is_valid()) {
								RD::get_singleton()->raytracing_list_bind_uniform_set(wf_list, bindless_set, 1);
							}
							RD::get_singleton()->raytracing_list_set_push_constant(wf_list, band, sizeof(band));
							RD::get_singleton()->raytracing_list_trace_rays(wf_list, 0, wf_hit_sbt, (uint32_t)width, pool_end - pool_y, 1);
							RD::get_singleton()->raytracing_list_end();
							if (step == 0) {
								if (pool_y == 0) {
									RENDER_TIMESTAMP(vformat("PT Path Shade %d", i));
								}
								raytracing->path_wavefront_sort_and_shade(rt_state, path_wf_flags, band, sizeof(band), (pool_end - pool_y) * (uint32_t)width);
							}
						}
						continue;
					}
					const uint32_t pass = i == 0 ? RT_PASS_PATH_CAMERA : (bounce ? RT_PASS_PATH_BOUNCE : RT_PASS_PATH_FINISH);
					if (pool_y == 0) {
						RENDER_TIMESTAMP(i == 0 ? String("PT Path Camera") : (bounce ? vformat("PT Path Bounce %d", i) : String("PT Path Finish")));
					}
					RD::RaytracingListID path_list = RD::get_singleton()->raytracing_list_begin();
					RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(path_list, bounce ? bounce_pipeline : camera_pipeline);
					RD::get_singleton()->raytracing_list_bind_uniform_set(path_list, rt_uniform_set, 0);
					if (bindless_set.is_valid()) {
						RD::get_singleton()->raytracing_list_bind_uniform_set(path_list, bindless_set, 1);
					}
					for (uint32_t y = pool_y; y < pool_end; y += band_rows) {
						const uint32_t band[10] = { y, (uint32_t)height, 0u, 0u, pass, 0u, (uint32_t)width & 0xffffu, pool_paths, reuse_grid, prev_size };
						RD::get_singleton()->raytracing_list_set_push_constant(path_list, band, sizeof(band));
						RD::get_singleton()->raytracing_list_trace_rays(path_list, 0, bounce ? bounce_hit_sbt : camera_hit_sbt, (uint32_t)width, MIN(band_rows, pool_end - y), 1);
					}
					RD::get_singleton()->raytracing_list_end();
				}
			}
		}
		for (uint32_t phase = orca ? 1u : 0u; !path_core && phase <= (orca ? 2u : 0u); phase++) {
			// The sparse pass launches one thread a 4x4 tile, in bands of tile rows (raytracing_common_inc.glsl).
			const uint32_t launch_w = phase == 1u ? uint32_t((width + 3) / 4) : uint32_t(width);
			const uint32_t launch_h = phase == 1u ? uint32_t((height + 3) / 4) : uint32_t(height);
			for (uint64_t s0 = 0; s0 < spp; s0 += run_samples) {
				RD::RaytracingListID raytracing_list = RD::get_singleton()->raytracing_list_begin();
				RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(raytracing_list, rt_pipeline);
				RD::get_singleton()->raytracing_list_bind_uniform_set(raytracing_list, rt_uniform_set, 0);
				if (bindless_set.is_valid()) {
					RD::get_singleton()->raytracing_list_bind_uniform_set(raytracing_list, bindless_set, 1);
				}
				// The whole pixel in one run: sample_end 0. Otherwise the last run ends at UINT32_MAX, which raygen clamps
				// to its own sample count.
				const bool whole = run_samples >= spp;
				const uint32_t sample_begin = whole ? 0u : uint32_t(s0);
				const uint32_t sample_end = whole ? 0u : (s0 + run_samples >= spp ? UINT32_MAX : uint32_t(s0 + run_samples));
				for (uint32_t y = 0; y < launch_h; y += band_rows) {
					const uint32_t band[10] = { y, (uint32_t)height, sample_begin, sample_end, 0u, phase, ((uint32_t)width & 0xffffu) | (orca_seed << 16), 0u, reuse_grid, prev_size };
					RD::get_singleton()->raytracing_list_set_push_constant(raytracing_list, band, sizeof(band));
					RD::get_singleton()->raytracing_list_trace_rays(raytracing_list, 0, hit_sbt, launch_w, MIN(band_rows, launch_h - y), 1);
				}
				RD::get_singleton()->raytracing_list_end();
			}
		}
		RD::get_singleton()->capture_timestamp(trace_end_name + itos(int64_t(width * height * spp)) + " " + itos(int64_t(content_change_trace)));

		// A measuring aid: the frame's rays again with next to no shader work (render_raytracing_ray_cost.h).
		if (RTRayCost::wanted() > 0) {
			if (ray_cost == nullptr) {
				ray_cost = memnew(RTRayCost);
			}
			ray_cost->dispatch(rt_state, p_render_data, Size2i((int)width, (int)height), raytracing->rt_get_texture(rb.ptr()));
			RENDER_TIMESTAMP("Pathtracer After Ray Cost");
		}

		// The transparents' light grid (scene_raytracing_raygen.glsl plight_update()): how far each tile sees in the depth
		// the trace just wrote, one sky and bounce ray for each block of cells, then the cells up to there. A list each, so each waits for the last.
		if (rt_state->light_cache_active) {
			// A material without the depth test shows through walls and reads the cells behind them: refresh every cell.
			bool every_cell = false;
			for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
				if (surf->shader->depth_test != SceneShaderForwardClustered::ShaderData::DEPTH_TEST_ENABLED) {
					every_cell = true;
					break;
				}
			}
			const RID grid_pipeline = raytracing->get_shader()->get_raytracing_pipeline(light_grid_flags);
			const RID grid_hit_sbt = raytracing->get_shader()->get_hit_sbt(light_grid_flags);
			static constexpr uint32_t RT_PASS_GRID_REACH = 10u; // raytracing_common_inc.glsl
			static constexpr uint32_t RT_PASS_GRID_BOUNCE = 11u;
			static constexpr uint32_t RT_PASS_GRID_CELLS = 12u;
			const bool bounce = GLOBAL_GET_CACHED(bool, "rendering/pathtracing/transparent_lighting/bounce");
			// A thread a block, in rows of the frame's width.
			const Vector3i grid = rt_state->light_cache_size;
			const uint32_t block = rt_state->light_cache_block;
			const uint32_t blocks = Math::division_round_up((uint32_t)grid.x, block) * Math::division_round_up((uint32_t)grid.y, block) * (grid.z / block);
			for (uint32_t pass = RT_PASS_GRID_REACH; pass <= RT_PASS_GRID_CELLS; pass++) {
				if (pass == RT_PASS_GRID_BOUNCE && !bounce) {
					continue;
				}
				RENDER_TIMESTAMP(pass == RT_PASS_GRID_REACH ? "PT Light Grid Reach" : (pass == RT_PASS_GRID_BOUNCE ? "PT Light Grid Bounce" : "PT Light Grid Cells"));
				const uint32_t rows = pass == RT_PASS_GRID_BOUNCE ? Math::division_round_up(blocks, (uint32_t)width) : (uint32_t)height;
				RD::RaytracingListID grid_list = RD::get_singleton()->raytracing_list_begin();
				RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(grid_list, grid_pipeline);
				RD::get_singleton()->raytracing_list_bind_uniform_set(grid_list, rt_uniform_set, 0);
				if (bindless_set.is_valid()) {
					RD::get_singleton()->raytracing_list_bind_uniform_set(grid_list, bindless_set, 1);
				}
				for (uint32_t y = 0; y < rows; y += band_rows) {
					const uint32_t band[10] = { y, (uint32_t)height, every_cell ? 1u : 0u, 0u, pass, 0u, (uint32_t)width & 0xffffu, 0u, reuse_grid, prev_size };
					RD::get_singleton()->raytracing_list_set_push_constant(grid_list, band, sizeof(band));
					RD::get_singleton()->raytracing_list_trace_rays(grid_list, 0, grid_hit_sbt, (uint32_t)width, MIN(band_rows, rows - y), 1);
				}
				RD::get_singleton()->raytracing_list_end();
			}
		}

		// Indirect light reuse (raytracing_indirect_reuse_inc.glsl): the trace left each pixel's initial reservoir;
		// a temporal pass resamples it with last frame's, a pair pass traces the paired spatial shifts, then a spatial
		// pass resamples with this frame's partners' and shades. Each is one dispatch over the whole frame of the passes'
		// own variant (RT_FLAG_IR_PASSES, made ready above), raygen branching on the pass, in a list of its own so it
		// runs after the last.
		const uint32_t ir_pass_flags = SceneShaderRaytracing::ir_pass_flags(rt_flags);
		const RID ir_pipeline = (rt_flags & SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED) ? raytracing->get_shader()->get_raytracing_pipeline(ir_pass_flags) : RID();
		if (ir_pipeline.is_valid()) {
			const RID ir_hit_sbt = raytracing->get_shader()->get_hit_sbt(ir_pass_flags);
			// One timestamp a pass, so a GPU profile splits the reuse cost.
			static const char *pass_names[3] = { "Pathtracer Reuse Temporal", "Pathtracer Reuse Pair", "Pathtracer Reuse Spatial" };
			for (uint32_t pass = 1; pass <= 3; pass++) {
				RENDER_TIMESTAMP(pass_names[pass - 1]);
				RD::RaytracingListID reuse_list = RD::get_singleton()->raytracing_list_begin();
				RD::get_singleton()->raytracing_list_bind_raytracing_pipeline(reuse_list, ir_pipeline);
				RD::get_singleton()->raytracing_list_bind_uniform_set(reuse_list, rt_uniform_set, 0);
				if (bindless_set.is_valid()) {
					RD::get_singleton()->raytracing_list_bind_uniform_set(reuse_list, bindless_set, 1);
				}
				const uint32_t band[10] = { 0u, (uint32_t)height, 0u, 0u, pass, 0u, 0u, 0u, reuse_grid, prev_size };
				RD::get_singleton()->raytracing_list_set_push_constant(reuse_list, band, sizeof(band));
				RD::get_singleton()->raytracing_list_trace_rays(reuse_list, 0, ir_hit_sbt, (uint32_t)width, (uint32_t)height, 1);
				RD::get_singleton()->raytracing_list_end();
			}
		}

		RD::get_singleton()->draw_command_end_label();

		// The screen sky after the trace: its draw joins the sky's passes, which ran beside the trace, then sky x the
		// trace's weight goes into the traced colour before anything reads it. Undrawn (draw_sky off), the texture
		// holds what it held, as the trace would have read it.
		if (pt_sky_after_trace) {
			RID sky_fb = raytracing->rt_get_sky_framebuffer(rb.ptr());
			if (draw_sky && sky_fb.is_valid() && RenderRaytracing::sky_after_trace_mask_wanted()) {
				// Shade only where camera rays reached the sky: the weight's alpha becomes a depth mask that the sky's
				// own depth test reads, so the hardware rejects covered pixels before the sky shader runs.
				const RID mask_source = raytracing->rt_get_sky_mask_source(rb.ptr());
				const RID mask_fb = raytracing->rt_get_sky_mask_framebuffer(rb.ptr());
				const RID masked_fb = raytracing->rt_get_sky_masked_framebuffer(rb.ptr());
				if (mask_source.is_valid() && mask_fb.is_valid() && masked_fb.is_valid()) {
					RENDER_TIMESTAMP("PT Sky Mask");
					copy_effects->copy_r32f_to_depth_fb(mask_source, mask_fb, render_rect, render_uv);
					sky_fb = masked_fb;
				}
			}
			if (draw_sky && sky_fb.is_valid()) {
				RENDER_TIMESTAMP("Render Sky (Pathtraced Primary Rays, After Trace)");
				RD::get_singleton()->draw_command_begin_label("Draw Sky (Pathtraced Primary Rays, After Trace)");
				RD::DrawListID sky_draw_list = RD::get_singleton()->draw_list_begin(sky_fb, RD::DRAW_IGNORE_COLOR_ALL, Vector<Color>(), 1.0f, 0u, render_rect);
				sky.draw_sky(sky_draw_list, rb, p_render_data->environment, sky_fb, time, sky_luminance_multiplier, sky_brightness_multiplier);
				RD::get_singleton()->draw_list_end();
				RD::get_singleton()->draw_command_end_label();
				// Where no camera ray reached the sky, for the next frame's sky passes.
				sky.update_hidden_mask(rb, raytracing->rt_get_sky_mask_source(rb.ptr()));
			}
			RENDER_TIMESTAMP("PT Sky Composite");
			raytracing->sky_after_trace_composite(rb.ptr());
		}

		// The plants' primary-hit coverage the trace counted, read back for their capture rest (forest demo item 8).
		raytracing->coverage_after_trace(p_render_data);

		// Copy RT depth (R32F storage image) to D32F depth buffer after tracing.
		if (rb_data.is_valid() && raytracing->rt_has_depth_texture(rb.ptr())) {
			RENDER_TIMESTAMP("Copy RT Depth (R32F -> D32F)");
			RD::get_singleton()->draw_command_begin_label("Copy RT Depth");
			copy_effects->copy_r32f_to_depth_fb(raytracing->rt_get_depth_texture(rb.ptr()), rb_data->get_depth_fb(), render_rect, render_uv);
			RD::get_singleton()->draw_command_end_label();
		}

		raytracing->copy_output_texture(p_render_data);

		// Fog volumes marched per pixel near the camera (FogVolume.pixel_distance): the froxels the trace read left
		// them out, so they go over its output, against its depth, before any later pass reads the colour.
		if (!use_msaa && rb->has_internal_texture() && rb->get_view_count() == 1 && rb->get_base_data_format() == RD::DATA_FORMAT_R16G16B16A16_SFLOAT && raytracing->rt_has_depth_texture(rb.ptr())) {
			Ref<RendererRD::Fog::VolumetricFog> pixel_fog = RendererRD::Fog::get_active(rb.ptr(), p_render_data->environment);
			if (pixel_fog.is_valid() && !pixel_fog->pixel_volumes.is_empty()) {
				RendererRD::Fog::get_singleton()->volumetric_fog_pixel_pass(pixel_fog, rb->get_internal_texture(), rb->get_depth_texture(), render_size);
			}
		}
	}

	if (pt_sky_detached) {
		// The band stays detached for the barrier below too: it writes only its own texture.
		RD::get_singleton()->set_async_sky_detached(false, pt_sky_band_beside);
	}
	if (rt_state) {
		// The captures and merges of later views, and other systems in later frames (particles, MultiMeshes, mesh
		// updates), rewrite buffers the fog and the trace read through device addresses.
		RD::get_singleton()->untracked_barrier();
	}

	{
		// RT output is already in internal_texture, so the color MSAA resolve is
		// skipped; only depth is resolved for compositor effects that need it.
		if (ce_post_opaque_resolved_depth) {
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
			}
		}

		RENDER_TIMESTAMP("Process Post Opaque Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_OPAQUE, p_render_data);
	}

	if (use_msaa) {
		RENDER_TIMESTAMP("Resolve MSAA");

		// RT writes internal_texture, so only depth is resolved here.
		if (scene_state.used_depth_texture || scene_state.used_normal_texture || ce_needs_normal_roughness || ce_pre_transparent_resolved_depth) {
			for (uint32_t v = 0; v < rb->get_view_count(); v++) {
				resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
			}
		}
	}

	{
		RENDER_TIMESTAMP("Process Post Sky Compositor Effects");
		// Don't need to check for depth or color resolve here, we've already triggered it.
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_SKY, p_render_data);
	}

	if (using_upscaling) {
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

	// Under Ray Reconstruction the transparent surfaces go into their own layer,
	// laid over its output (`_composite_transparency`). A compositor effect
	// around the transparent pass gets the layer too, made and cleared before
	// it runs, so what it draws there (premultiplied colour and coverage, at the
	// internal size, jittered as the frame) is kept from the denoiser as the
	// particles are: anything it writes into the colour is Ray Reconstruction's
	// input. Effects before the transparent pass lie under the transparents.
	const bool layer_effects = _has_compositor_effect(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT, p_render_data) ||
			_has_compositor_effect(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_TRANSPARENT, p_render_data);
	if (raytracing && scale_type == SCALE_3D_DLSS && !use_msaa && raytracing->dlss_rr_has_buffers(rb.ptr())) {
		// From now on the transparent pass may draw into the transparency layer: its pipelines join every surface's
		// precompiled ones (rendering/shader_compiler/precompile_extra_passes).
		global_pipeline_data_required.use_transparency_layer = true;
	}
	const bool transparency_layer = !pt_transparency && raytracing && raytracing->dlss_rr_has_buffers(rb.ptr()) && scale_type == SCALE_3D_DLSS && !use_msaa &&
			rb->get_view_count() == 1 && (!render_list[RENDER_LIST_ALPHA].elements.is_empty() || layer_effects) && transparency_composite.pipeline.is_valid() &&
			RD::get_singleton()->texture_get_format(rb->get_upscaled_texture()).format == RD::DATA_FORMAT_R16G16B16A16_SFLOAT;
	// At a low internal size a streak thinner than an internal pixel (rain) survives
	// only where it crosses a pixel centre, and the jitter moves those every frame:
	// dots and dashes. Ray Reconstruction can't rebuild it either (handed the layer as its
	// transparency overlay it averages thin fast streaks away), so particles are drawn into
	// a second layer at the output size, unjittered, against the traced depth brought up to
	// that size: the "separate translucency after upscaling" of engines that upscale. Only
	// particles: a large transparent surface (glass, a dissolving wall) cut by an opaque
	// edge would step in blocks of the internal pixel there, so it stays in the internal
	// layer, under the particles.
	bool particles_at_output = transparency_layer && rb->get_target_size() != rb->get_internal_size() &&
			GLOBAL_GET_CACHED(bool, "rendering/pathtracing/transparency_at_output_size");
	if (particles_at_output) {
		particles_at_output = false;
		for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
			if (surf->owner->base_flags & INSTANCE_DATA_FLAG_PARTICLES) {
				particles_at_output = true;
				break;
			}
		}
	}
	// The layer is laid over the traced frame ("over": colour premultiplied by coverage),
	// which can't express a multiply: blend_mul surfaces drawn into it multiply the cleared
	// zero and vanish. They're drawn after the composite instead, onto the output itself,
	// against the traced depth at the output size.
	bool multiply_at_output = false;
	if (transparency_layer) {
		for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
			if (surf->shader && surf->shader->blend_mode == SceneShaderForwardClustered::ShaderData::BLEND_MODE_MUL) {
				multiply_at_output = true;
				break;
			}
		}
	}
	// The traced depth's jitter, over the part of the buffers rendered this frame: what is tested against it at the output
	// size is drawn without.
	const Vector2 transparency_jitter_uv = p_render_data->scene_data->taa_jitter * 0.5f * (render_uv.has_area() ? render_uv.size : Size2(1, 1));
	if (transparency_layer) {
		Vector<Color> layer_clear;
		layer_clear.push_back(Color(0, 0, 0, 0));
		RD::get_singleton()->draw_list_begin(_transparency_layer_fb(rb.ptr()), RD::DRAW_CLEAR_COLOR_0, layer_clear);
		RD::get_singleton()->draw_list_end();
		if (particles_at_output) {
			Size2i target = rb->get_target_size();
			copy_effects->copy_r32f_to_depth_fb(raytracing->rt_get_depth_texture(rb.ptr()), _transparency_layer_fb(rb.ptr(), true, true), Rect2i(0, 0, target.x, target.y), render_uv, true, transparency_jitter_uv);
			RD::get_singleton()->draw_list_begin(_transparency_layer_fb(rb.ptr(), true), RD::DRAW_CLEAR_COLOR_0, layer_clear);
			RD::get_singleton()->draw_list_end();
		}
	}

	{
		RENDER_TIMESTAMP("Process Pre Transparent Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_PRE_TRANSPARENT, p_render_data);
	}

	// The transparents read their light from the trace's light cache (#72): the lights
	// through shadow rays, the sky and a bounce, in place of the raster lights and ambient.
	pt_light_cache = PTLightCache();
	if ((!pt_transparency || pt_overlays) && raytracing && rb.is_valid()) {
		pt_light_cache.enabled = raytracing->rt_get_light_cache(p_render_data, pt_light_cache.irradiance, pt_light_cache.direction, pt_light_cache.z_near, pt_light_cache.z_far);
		pt_light_cache.particle_anisotropy = CLAMP((float)GLOBAL_GET_CACHED(float, "rendering/pathtracing/transparent_lighting/particle_anisotropy"), -0.95f, 0.95f);
	}

	if ((!pt_transparency || pt_overlays) && visible_draws->has_requests(render_scenario)) {
		// What the pass below reads (the water's caustics map), against the traced depth.
		const bool depth_resolved = !use_msaa || scene_state.used_depth_texture || scene_state.used_normal_texture || ce_needs_normal_roughness || ce_pre_transparent_resolved_depth;
		_process_visible_draws(p_render_data, depth_resolved && rb_data.is_valid(), render_size != screen_size ? render_rect : p_render_data->render_region);
	}

	if (!pt_transparency || pt_overlays) {
		RENDER_TIMESTAMP("Render 3D Transparent Pass");

		RD::get_singleton()->draw_command_begin_label("Render 3D Transparent Pass");

		// Drawn into the render size's part (render_rect), fragment coordinates scaled to the internal size's clusters.
		uint32_t transparent_pass_uniform_buffer_index = _setup_environment(p_render_data, false, screen_size, screen_size, p_default_bg_color, false, false, false, render_frag_coord_scale);

		RID rp_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, transparent_pass_uniform_buffer_index, true);

		uint32_t transparent_color_pass_flags = (color_pass_flags | uint32_t(COLOR_PASS_FLAG_TRANSPARENT)) & ~uint32_t(COLOR_PASS_FLAG_SEPARATE_SPECULAR);
		// Motion vectors should not be overwritten by transparent objects.
		transparent_color_pass_flags &= ~uint32_t(COLOR_PASS_FLAG_MOTION_VECTORS);
		{
			RID alpha_framebuffer = rb_data->get_color_pass_fb(transparent_color_pass_flags);
			BitField<RD::DrawFlags> alpha_draw_flags = RD::DRAW_DEFAULT_ALL;
			Vector<Color> alpha_clear;
			uint32_t pass_flags = transparent_color_pass_flags;
			if (transparency_layer) {
				// Cleared above, before the effects that may have drawn into it.
				alpha_framebuffer = _transparency_layer_fb(rb.ptr());
				pass_flags |= uint32_t(COLOR_PASS_FLAG_TRANSPARENCY_LAYER);
			}
			RenderListParameters render_list_params(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].element_info.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, PASS_MODE_COLOR, pass_flags, rb_data.is_null(), p_render_data->directional_light_soft_shadows, rp_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, base_specialization);
			if (particles_at_output) {
				render_list_params.particles_filter = 0;
			}
			if (multiply_at_output) {
				render_list_params.multiply_filter = 0;
			}
			_render_list_with_draw_list(&render_list_params, alpha_framebuffer, alpha_draw_flags, alpha_clear, 0.0f, 0u, render_size != screen_size ? render_rect : p_render_data->render_region);
		}

		if (particles_at_output) {
			// The particles at the output size, unjittered. The clusters stay at the internal
			// size, so fragment coordinates are scaled to it.
			const Vector2 jitter = p_render_data->scene_data->taa_jitter;
			p_render_data->scene_data->taa_jitter = Vector2();
			uint32_t output_uniform_buffer_index = _setup_environment(p_render_data, false, screen_size, screen_size, p_default_bg_color, false, false, false,
					float(rb->get_internal_size().x) / float(rb->get_target_size().x));
			p_render_data->scene_data->taa_jitter = jitter;
			RID output_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, output_uniform_buffer_index, true);
			Vector<Color> alpha_clear;
			RenderListParameters render_list_params(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].element_info.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, PASS_MODE_COLOR, transparent_color_pass_flags | uint32_t(COLOR_PASS_FLAG_TRANSPARENCY_LAYER), rb_data.is_null(), p_render_data->directional_light_soft_shadows, output_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, base_specialization);
			render_list_params.particles_filter = 1;
			if (multiply_at_output) {
				render_list_params.multiply_filter = 0;
			}
			_render_list_with_draw_list(&render_list_params, _transparency_layer_fb(rb.ptr(), true), RD::DRAW_DEFAULT_ALL, alpha_clear, 0.0f, 0u, Rect2i());
		}

		RD::get_singleton()->draw_command_end_label();
	}

	RENDER_TIMESTAMP("Resolve");

	RD::get_singleton()->draw_command_begin_label("Resolve");

	if (use_msaa) {
		// RT writes internal_texture and the path tracer writes velocity itself, so
		// only depth needs resolving.
		for (uint32_t v = 0; v < rb->get_view_count(); v++) {
			resolve_effects->resolve_depth(rb->get_depth_msaa(v), rb->get_depth_texture(v), rb->get_internal_size(), texture_multisamples[msaa]);
		}
	}

	RD::get_singleton()->draw_command_end_label();

	{
		RENDER_TIMESTAMP("Process Post Transparent Compositor Effects");
		_process_compositor_effects(RSE::COMPOSITOR_EFFECT_CALLBACK_TYPE_POST_TRANSPARENT, p_render_data);
	}

	rb->set_depth_reconstruct_requested(using_depth_reconstruct);

	if (using_upscaling || using_taa) {
		DLSSRRGuideBuffers dlss_rr_guides;
		if (raytracing && raytracing->dlss_rr_has_buffers(rb.ptr())) {
			dlss_rr_guides.active = true;
			dlss_rr_guides.diffuse_albedo = raytracing->dlss_rr_get_diffuse_albedo(rb.ptr());
			dlss_rr_guides.specular_albedo = raytracing->dlss_rr_get_specular_albedo(rb.ptr());
			dlss_rr_guides.normal_roughness = raytracing->dlss_rr_get_normal_roughness(rb.ptr());
			dlss_rr_guides.specular_motion_vectors = raytracing->dlss_rr_get_specular_motion_vectors(rb.ptr());
			if (scale_type == SCALE_3D_DLSS) {
				RENDER_TIMESTAMP("PT RR Albedo Guide Fade");
				raytracing->dlss_rr_flatten_albedo_guide(rb.ptr(), p_render_data->scene_data->get_cam_projection());
			}
		}
		_render_3d_upscaling(p_render_data, scale_type, using_taa, time_step, dlss_rr_guides);
		if (transparency_layer) {
			_composite_transparency(p_render_data, particles_at_output);
		}
		if (multiply_at_output) {
			RENDER_TIMESTAMP("Render 3D Multiply Pass");
			RD::get_singleton()->draw_command_begin_label("Render 3D Multiply Pass");
			Size2i target = rb->get_target_size();
			if (!particles_at_output) {
				// The traced depth at the output size (the particles' pass made it already).
				copy_effects->copy_r32f_to_depth_fb(raytracing->rt_get_depth_texture(rb.ptr()), _transparency_layer_fb(rb.ptr(), true, true), Rect2i(0, 0, target.x, target.y), render_uv, true, transparency_jitter_uv);
			}
			RID output_depth = rb->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_DEPTH_OUTPUT);
			RID multiply_fb = FramebufferCacheRD::get_singleton()->get_cache_multiview(1, rb->get_upscaled_texture(), RID(), RID(), output_depth);
			// At the output size and unjittered, as the particles' pass: the clusters stay at
			// the internal size, so fragment coordinates are scaled to it.
			const Vector2 jitter = p_render_data->scene_data->taa_jitter;
			p_render_data->scene_data->taa_jitter = Vector2();
			uint32_t multiply_uniform_buffer_index = _setup_environment(p_render_data, false, screen_size, screen_size, p_default_bg_color, false, false, false,
					float(rb->get_internal_size().x) / float(target.x));
			p_render_data->scene_data->taa_jitter = jitter;
			RID multiply_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_ALPHA, p_render_data, radiance_texture, samplers, multiply_uniform_buffer_index, true);
			uint32_t multiply_pass_flags = ((color_pass_flags | uint32_t(COLOR_PASS_FLAG_TRANSPARENT)) & ~uint32_t(COLOR_PASS_FLAG_SEPARATE_SPECULAR)) & ~uint32_t(COLOR_PASS_FLAG_MOTION_VECTORS);
			Vector<Color> no_clear;
			RenderListParameters render_list_params(render_list[RENDER_LIST_ALPHA].elements.ptr(), render_list[RENDER_LIST_ALPHA].element_info.ptr(), render_list[RENDER_LIST_ALPHA].elements.size(), reverse_cull, PASS_MODE_COLOR, multiply_pass_flags, rb_data.is_null(), p_render_data->directional_light_soft_shadows, multiply_uniform_set, get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_WIREFRAME, Vector2(), p_render_data->scene_data->lod_distance_multiplier, p_render_data->scene_data->screen_mesh_lod_threshold, p_render_data->scene_data->view_count, 0, base_specialization);
			render_list_params.multiply_filter = 1;
			_render_list_with_draw_list(&render_list_params, multiply_fb, RD::DRAW_DEFAULT_ALL, no_clear, 0.0f, 0u, Rect2i());
			RD::get_singleton()->draw_command_end_label();
		}
	}

	pt_light_cache = PTLightCache();

	_debug_draw_cluster(rb);

	RENDER_TIMESTAMP("Tonemap");

	_render_buffers_post_process_and_tonemap(p_render_data);

	if ((rt_flags & SceneShaderRaytracing::RT_FLAG_TIMING_ENABLED) && rb->has_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING)) {
		// Overlay after denoising, exposure and tone mapping, keeping their inputs and history unchanged.
		RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();
		RID render_target = rb->get_render_target();
		copy_effects->copy_timing_heatmap_to_fb(rb->get_texture(RB_SCOPE_RT_TIMING, RB_TEX_RT_TIMING),
				texture_storage->render_target_get_rd_framebuffer(render_target),
				Rect2i(Point2i(), texture_storage->render_target_get_size(render_target)),
				GLOBAL_GET("rendering/pathtracing/debug_heatmap_max_ticks"),
				GLOBAL_GET("rendering/pathtracing/debug_heatmap_opacity"),
				texture_storage->render_target_is_using_hdr(render_target));
	}

	_render_buffers_debug_draw(p_render_data);
}

// Raytracing methods

BitField<RSE::RenderingNotReadyReason> RenderForwardClusteredPT::get_not_ready_reasons() {
	BitField<RSE::RenderingNotReadyReason> reasons = RenderForwardClustered::get_not_ready_reasons();
	if (raytracing) {
		reasons.set_flag(raytracing->get_not_ready_reasons());
	}
	return reasons;
}

// With traced transparency the culled raster list only carries the screen overlays (_render_scene), so the cull can
// leave out the raster-only work (rendering/pathtracing/pt_only_culling, from NVIDIA's dev branch, 2 Nov 2026).
bool RenderForwardClusteredPT::pathtracing_uses_raster_list() const {
	return GLOBAL_GET_CACHED(int, "rendering/pathtracing/max_transparency_layers") <= 0 || !GLOBAL_GET_CACHED(bool, "rendering/pathtracing/pt_only_culling");
}

bool RenderForwardClusteredPT::pathtracing_is_used(RID p_env, RID p_viewport) const {
	return p_env.is_valid() && environment_get_pathtracing_enabled(p_env) &&
			(p_viewport.is_null() || RSG::viewport->viewport_get_use_pathtracing(p_viewport)) &&
			RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE);
}

bool RenderForwardClusteredPT::_setup_rt() {
	if (!RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE)) {
		WARN_PRINT_ONCE("Raytracing not supported on this device.");
		return false;
	}

	if (!raytracing) {
		raytracing = memnew(RenderRaytracing);
		raytracing->initialize(this);
		raytracing->set_dicer(_get_dicer());
		raytracing->shader = SceneShaderRaytracing::get_singleton();
		String rt_defines;
		rt_defines += "\n#define RT 1\n";
		rt_defines += "\n#define MAX_ROUGHNESS_LOD " + itos(get_roughness_layers() - 1) + ".0\n";
		rt_defines += "\n#define RT_PARAM_COUNT " + itos(SceneShaderRaytracing::RT_PARAM_COUNT) + "\n";
		rt_defines += "\n#define RT_SUN_CLEARANCE_SIZE " + itos(RTSunClearance::SIZE) + "\n";
		if (is_using_radiance_octmap_array()) {
			rt_defines += "\n#define USE_RADIANCE_OCTMAP_ARRAY \n";
		}
		raytracing->shader->init(rt_defines);
	}

	if (!fog_shadows) {
		fog_shadows = memnew(RTFogShadows);
		fog_shadows->initialize();
	}

	return true;
}

// The poses (docs/ideas/gpu-driven-plants.md) a traced frame reads: only its captures run vertex(), and what is still drawn
// over a traced view. The rest of the ray list, most of a meadow, rests or is hit in poses the hit shaders work out.
void RenderForwardClusteredPT::_update_captured_instance_states(const RenderDataRD *p_render_data, bool p_traced_view) {
	posed_instances.clear();
	const auto add = [&](const GeometryInstanceSurfaceDataCache *p_surf) {
		const GeometryInstanceForwardClustered *owner = p_surf->owner;
		if (owner->instance_state_material.is_valid() && (posed_instances.is_empty() || posed_instances[posed_instances.size() - 1] != owner)) {
			posed_instances.push_back(owner); // Once per MultiMesh: the gather drops the others.
		}
	};
	for (const RTCaptureRequest &request : rt_capture_requests) {
		add(static_cast<const GeometryInstanceSurfaceDataCache *>(request.surf));
	}
	if (p_traced_view) { // Otherwise the raster passes wrote theirs.
		for (const GeometryInstanceSurfaceDataCache *surf : render_list[RENDER_LIST_ALPHA].elements) {
			add(surf);
		}
	}
	// For tests: every pose in the ray list, as before 24 Dec 2026. The pictures must not change.
	static const bool all = OS::get_singleton()->get_environment("BERLENGA_INSTANCE_STATE_ALL") == "1";
	if (unlikely(all) && p_render_data->rt_instances) {
		for (uint32_t i = 0; i < p_render_data->rt_instances->size(); i++) {
			posed_instances.push_back((*p_render_data->rt_instances)[i]);
		}
	}
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	scene_shader.instance_state_pass.update<GeometryInstanceForwardClustered>(p_render_data, posed_instances, frame);
	int64_t unposed = 0;
	for (const RTCaptureRequest &request : rt_capture_requests) {
		const GeometryInstanceSurfaceDataCache *surf = static_cast<const GeometryInstanceSurfaceDataCache *>(request.surf);
		unposed += surf->shader && surf->shader->instance_state.valid && surf->owner->data->base_type == RSE::INSTANCE_MULTIMESH && !RendererRD::MeshStorage::get_singleton()->multimesh_has_instance_state(surf->owner->data->base, frame);
	}
	perf_feature_set(PERF_RT_CAPTURES_UNPOSED, unposed);
}

void RenderForwardClusteredPT::_record_rt_captures(const RenderDataRD *p_render_data, uint32_t p_rt_flags, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, bool p_traced_view) {
	visible_draws->process_traced(render_scenario); // rays leave the view: whatever waits to be seen is needed, and now
	FrameCpuStats::pass("RT Capture Plan");
	raytracing->prepare_vertex_captures(p_render_data, p_rt_flags, rt_capture_requests);
	_update_rt_capture_preloads();
	_update_captured_instance_states(p_render_data, p_traced_view);
	if (rt_capture_requests.is_empty()) {
		return;
	}

	RENDER_TIMESTAMP("RT Vertex Capture");
	RD::get_singleton()->draw_command_begin_label("RT Vertex Capture");

	// The instance data index of request i is i: it selects the request's draw parameters in the capture shader.
	RenderList &capture_list = render_list[RENDER_LIST_SECONDARY];
	capture_list.clear();
	secondary_list_frame = RD::get_singleton()->get_frames_drawn();
	// _fill_instance_data copies flags_cache, which only the raster list fill refreshes. With path tracing the
	// opaque raster list skips most instances, so the flags a capture's vertex() reads are taken from base_flags:
	// trail records per instance (particle trails, MultiMesh instance bones), particles, non-uniform scale.
	const uint32_t capture_flag_bits = (uint32_t(INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_MASK) << INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_SHIFT) | INSTANCE_DATA_FLAG_PARTICLES | INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE;
	for (const RTCaptureRequest &request : rt_capture_requests) {
		GeometryInstanceSurfaceDataCache *surf = const_cast<GeometryInstanceSurfaceDataCache *>(static_cast<const GeometryInstanceSurfaceDataCache *>(request.surf));
		GeometryInstanceForwardClustered *owner = surf->owner;
		const uint32_t wanted = (owner->base_flags & capture_flag_bits) | (owner->non_uniform_scale ? uint32_t(INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE) : 0u);
		owner->flags_cache = (owner->flags_cache & ~capture_flag_bits) | wanted;
		capture_list.add_element(surf);
	}
	_fill_instance_data(RENDER_LIST_SECONDARY, nullptr, 0, -1, false);
	// A request drawing another mesh surface (a dice mesh, cage corners) decodes that surface's positions and UVs: its
	// own compression bounds and UV scale, not the surface's it stands in for.
	for (uint32_t i = 0; i < rt_capture_requests.size(); i++) {
		void *drawn = rt_capture_requests[i].dice_surface ? rt_capture_requests[i].dice_surface : rt_capture_requests[i].cage_corners;
		if (!drawn) {
			continue;
		}
		RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
		const bool compressed = mesh_storage->mesh_surface_get_format(drawn) & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES;
		SceneState::InstanceData &data = scene_state.curr_gpu_ptr[RENDER_LIST_SECONDARY][i];
		data.set_compressed_aabb(compressed ? mesh_storage->mesh_surface_get_aabb(drawn) : AABB(Vector3(), Vector3(1.0, 1.0, 1.0)));
		data.set_uv_scale(compressed ? mesh_storage->mesh_surface_get_uv_scale(drawn) : Vector4());
	}
	RD::get_singleton()->buffer_flush(scene_state.instance_buffer[RENDER_LIST_SECONDARY]._get(0u));
	RID render_pass_uniform_set = _setup_render_pass_uniform_set(RENDER_LIST_SECONDARY, p_render_data, RID(), p_samplers, p_uniform_buffer_index);

	// Dice meshes first: their capture draws read what the dicing writes.
	if (dicer) {
		dicer->dispatch_dicing(p_render_data, rt_capture_requests);
	}

	if (rt_capture_framebuffer.is_null()) {
		rt_capture_framebuffer = RD::get_singleton()->framebuffer_create_empty(Size2i(1, 1), RD::TEXTURE_SAMPLES_1, RD::get_singleton()->framebuffer_format_create_empty());
		RD::get_singleton()->set_resource_name(rt_capture_framebuffer, "RT Vertex Capture Framebuffer");
	}

	// Each capture writes its own output, so any order will do: by shader, material and mesh, for the fewest changes of
	// state between draws. A meadow captures over a thousand plant tiles a frame from a few dozen meshes.
	rt_capture_order.resize(rt_capture_requests.size());
	for (uint32_t i = 0; i < rt_capture_requests.size(); i++) {
		const RTCaptureRequest &request = rt_capture_requests[i];
		const GeometryInstanceSurfaceDataCache *surf = static_cast<const GeometryInstanceSurfaceDataCache *>(request.surf);
		const void *drawn = request.dice_surface ? request.dice_surface : (request.cage_corners ? request.cage_corners : surf->surface);
		rt_capture_order[i] = { uint64_t(uintptr_t(surf->shader)), surf->material_uniform_set.get_id(), uint64_t(uintptr_t(drawn)), i };
	}
	rt_capture_order.sort();
	// Captures that differ only in their MultiMesh are drawn by one indirect call (docs/ideas/rt-capture-calls.md).
	rt_capture_calls.clear();
	rt_capture_commands.clear();
	rt_capture_batches.clear();
	rt_capture_reads.clear();
	_reserve_rt_capture_calls(rt_capture_order.size());
	RTCaptureRecordState record_state;
	for (const RTCaptureOrder &order : rt_capture_order) {
		rt_capture_requests[order.request].recorded = _add_rt_capture(order.request, record_state);
	}
	perf_feature_set(PERF_RT_CAPTURE_DRAWS, rt_capture_calls.size());
	perf_feature_set(PERF_RT_CAPTURE_CALLS, rt_capture_batches.size());
	RD *rd = RD::get_singleton();
	if (!rt_capture_calls.is_empty()) {
		rd->buffer_update(rt_capture_call_buffer, 0, rt_capture_calls.size() * sizeof(RTCaptureCall), rt_capture_calls.ptr());
		rd->buffer_update(rt_capture_command_buffer, 0, rt_capture_commands.size() * sizeof(RTCaptureCommand), rt_capture_commands.ptr());
	}
	RD::DrawListID draw_list = rd->draw_list_begin(rt_capture_framebuffer);
	rd->draw_list_bind_uniform_set(draw_list, render_base_uniform_set, SCENE_UNIFORM_SET);
	rd->draw_list_bind_uniform_set(draw_list, render_pass_uniform_set, RENDER_PASS_UNIFORM_SET);
	for (const RID &buffer : rt_capture_reads) {
		rd->draw_list_add_buffer_read(draw_list, buffer, RDD::PIPELINE_STAGE_VERTEX_SHADER_BIT);
	}
	RTCaptureBatch bound;
	for (const RTCaptureBatch &batch : rt_capture_batches) {
		rd->draw_list_bind_render_pipeline(draw_list, batch.pipeline);
		rd->draw_list_bind_vertex_array(draw_list, batch.vertex_array);
		// A set bound twice in a row is bound again for the driver at the next draw: only changed ones.
		if (batch.material_set.is_valid() && batch.material_set != bound.material_set) {
			rd->draw_list_bind_uniform_set(draw_list, batch.material_set, MATERIAL_UNIFORM_SET);
			bound.material_set = batch.material_set;
		}
		if (batch.capture_set != bound.capture_set) {
			rd->draw_list_bind_uniform_set(draw_list, batch.capture_set, RT_CAPTURE_UNIFORM_SET);
			bound.capture_set = batch.capture_set;
		}
		const uint32_t push_constant[4] = { batch.first, batch.whole ? 1u : 0u, 0, 0 };
		rd->draw_list_set_push_constant(draw_list, push_constant, sizeof(push_constant));
		if (batch.dice_args.is_valid()) {
			rd->draw_list_draw_indirect(draw_list, false, batch.dice_args, batch.dice_args_offset);
		} else {
			rd->draw_list_draw_indirect(draw_list, false, rt_capture_command_buffer, batch.first * sizeof(RTCaptureCommand), batch.count, sizeof(RTCaptureCommand));
		}
	}
	RD::get_singleton()->draw_list_end();
	RD::get_singleton()->draw_command_end_label();
	raytracing->ease_captures(rt_capture_requests);
	raytracing->copy_rest_records(rt_capture_requests);
	raytracing->measure_capture_bounds(rt_capture_requests);
}

bool RenderForwardClusteredPT::_rt_capture_variant_ready(const SceneShaderForwardClustered::ShaderData *p_shader) {
	return p_shader->version.is_valid() && scene_shader.shader.version_is_group_compiled(p_shader->version, SceneShaderForwardClustered::SHADER_GROUP_RT_CAPTURE);
}

// Blocks until the capture variant is compiled; call only once _rt_capture_variant_ready() returned true.
uint64_t RenderForwardClusteredPT::_rt_capture_input_mask(SceneShaderForwardClustered::ShaderData *p_shader) {
	return p_shader->get_vertex_input_mask(SceneShaderForwardClustered::PIPELINE_VERSION_RT_CAPTURE, 0, false);
}

// Key of the capture pipeline of a surface for p_vertex_format; preloads and draws must agree on it.
// Instanced surfaces need the raster draw's multimesh specialization to read their instance records.
SceneShaderForwardClustered::ShaderData::PipelineKey RenderForwardClusteredPT::_rt_capture_pipeline_key(const GeometryInstanceSurfaceDataCache *p_surface_cache, RD::VertexFormatID p_vertex_format) const {
	const uint32_t base_flags = p_surface_cache->owner->base_flags;
	SceneShaderForwardClustered::ShaderData::PipelineKey pipeline_key;
	pipeline_key.vertex_format_id = p_vertex_format;
	pipeline_key.framebuffer_format_id = RD::get_singleton()->framebuffer_format_create_empty();
	pipeline_key.cull_mode = RD::POLYGON_CULL_DISABLED;
	pipeline_key.primitive_type = RSE::PRIMITIVE_POINTS;
	pipeline_key.version = SceneShaderForwardClustered::PIPELINE_VERSION_RT_CAPTURE;
	pipeline_key.shader_specialization = scene_shader.default_specialization;
	pipeline_key.shader_specialization.multimesh = bool(base_flags & INSTANCE_DATA_FLAG_MULTIMESH);
	pipeline_key.shader_specialization.multimesh_format_2d = bool(base_flags & INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D);
	pipeline_key.shader_specialization.multimesh_has_color = bool(base_flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR);
	pipeline_key.shader_specialization.multimesh_has_custom_data = bool(base_flags & INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
	return pipeline_key;
}

// Queues the capture pipeline of a surface captured under p_mode. False when the capture variant isn't compiled yet.
bool RenderForwardClusteredPT::_preload_rt_capture_pipeline(const GeometryInstanceSurfaceDataCache *p_surface_cache, RTVertexCapture::Mode p_mode) {
	if (!RenderRaytracing::is_capture_surface(p_surface_cache, p_mode)) {
		return true;
	}
	SceneShaderForwardClustered::ShaderData *shader = p_surface_cache->shader;
	if (!_rt_capture_variant_ready(shader)) {
		return false;
	}
	const uint64_t input_mask = _rt_capture_input_mask(shader);
	const RD::VertexFormatID vertex_format = RendererRD::MeshStorage::get_singleton()->mesh_surface_get_vertex_format(
			p_surface_cache->surface, input_mask, p_surface_cache->owner->mesh_instance.is_valid(), false, false);
	const SceneShaderForwardClustered::ShaderData::PipelineKey pipeline_key = _rt_capture_pipeline_key(p_surface_cache, vertex_format);
	shader->pipeline_hash_map.compile_pipeline(pipeline_key, pipeline_key.hash(), RSE::PIPELINE_SOURCE_SURFACE, false);
	return true;
}

// Queues capture pipelines of every surface once per capture mode, retrying while capture variants still compile.
void RenderForwardClusteredPT::_update_rt_capture_preloads() {
	const uint32_t mode_version = raytracing->get_capture_mode_version();
	if (mode_version == rt_capture_preload_version) {
		return;
	}
	const RTVertexCapture::Mode mode = RenderRaytracing::read_capture_mode();
	if (mode == RTVertexCapture::MODE_DISABLED || !RD::get_singleton()->has_feature(RD::SUPPORTS_VERTEX_PIPELINE_STORES)) {
		rt_capture_preload_version = mode_version;
		return;
	}
	scene_shader.shader.enable_group(SceneShaderForwardClustered::SHADER_GROUP_RT_CAPTURE);
	bool complete = true;
	for (SelfList<GeometryInstanceSurfaceDataCache> *element = geometry_surface_compilation_all_list.first(); element; element = element->next()) {
		complete = _preload_rt_capture_pipeline(element->self(), mode) && complete;
	}
	if (complete) {
		rt_capture_preload_version = mode_version;
	}
}

// Starts the build of a shader's hit group when it is missing, and never waits for it.
bool RenderForwardClusteredPT::_shader_hit_group_ready(RID p_shader) const {
	return !raytracing || !RendererRD::MaterialStorage::get_singleton()->shader_uses_custom_rt_hit_group(p_shader) || SceneShaderRaytracing::get_singleton()->prepare_hit_group(p_shader);
}

// Both ask on every call, so the hit group builds while the raster pipelines do.
bool RenderForwardClusteredPT::_shader_replacement_ready(RID p_shader, RID p_replaced_shader) {
	const bool raster_ready = RenderForwardClustered::_shader_replacement_ready(p_shader, p_replaced_shader);
	return _shader_hit_group_ready(p_shader) && raster_ready;
}

bool RenderForwardClusteredPT::_shader_ready_for_mesh(RID p_shader, RID p_mesh, bool p_traced) {
	const bool raster_ready = RenderForwardClustered::_shader_ready_for_mesh(p_shader, p_mesh, p_traced);
	return (!p_traced || _shader_hit_group_ready(p_shader)) && raster_ready;
}

void RenderForwardClusteredPT::_mesh_generate_extra_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache) {
	if (rt_capture_preload_version != 0) {
		_preload_rt_capture_pipeline(p_surface_cache, RenderRaytracing::read_capture_mode());
	}
}

// Adds the capture of request p_element, points of every vertex of every instance, to the call of the captures before it
// where they share all that is bound. False: it can't be drawn this frame.
bool RenderForwardClusteredPT::_add_rt_capture(uint32_t p_element, RTCaptureRecordState &r_state) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RTCaptureRequest &request = rt_capture_requests[p_element];
	const GeometryInstanceSurfaceDataCache *surf = static_cast<const GeometryInstanceSurfaceDataCache *>(request.surf);
	SceneShaderForwardClustered::ShaderData *shader = surf->shader;
	const SceneShaderForwardClustered::PipelineVersion version = SceneShaderForwardClustered::PIPELINE_VERSION_RT_CAPTURE;
	if (r_state.shader != shader) {
		r_state.shader = shader;
		r_state.shader_ready = _rt_capture_variant_ready(shader);
		r_state.multimesh_flags = UINT32_MAX;
		r_state.mesh = nullptr;
		if (r_state.shader_ready) {
			r_state.input_mask = _rt_capture_input_mask(shader);
			r_state.shader_rid = shader->get_shader_variant(version, 0, false);
		}
	}
	if (!r_state.shader_ready) {
		return false;
	}

	const uint64_t input_mask = r_state.input_mask;
	RID vertex_array;
	RD::VertexFormatID vertex_format = 0;
	RID dice_args;
	uint32_t dice_args_offset = 0;
	if (request.dice_surface && (!dicer || !dicer->get_dice_draw_args(request.surf, request.dice_record, dice_args, dice_args_offset))) {
		return false;
	}
	if (!request.dice_surface && !request.cage_corners && surf->owner->mesh_instance.is_valid()) {
		mesh_storage->mesh_instance_surface_get_vertex_arrays_and_format(surf->owner->mesh_instance, surf->surface_index, input_mask, false, false, vertex_array, vertex_format);
	} else {
		// A displacing surface captures its dice mesh: the points the dicing generated this frame. A caged surface captures
		// only its cage's corners: a point mesh carrying the nearest vertices' inputs.
		void *mesh = request.dice_surface ? request.dice_surface : (request.cage_corners ? request.cage_corners : surf->surface);
		if (r_state.mesh != mesh) {
			mesh_storage->mesh_surface_get_vertex_arrays_and_format(mesh, input_mask, false, false, r_state.mesh_array, r_state.mesh_format);
			r_state.mesh = mesh;
		}
		vertex_array = r_state.mesh_array;
		vertex_format = r_state.mesh_format;
	}

	// The instance flags _rt_capture_pipeline_key() reads.
	const uint32_t multimesh_flags = surf->owner->base_flags & (INSTANCE_DATA_FLAG_MULTIMESH | INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D | INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR | INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA);
	if (r_state.multimesh_flags != multimesh_flags || r_state.vertex_format != vertex_format) {
		const SceneShaderForwardClustered::ShaderData::PipelineKey pipeline_key = _rt_capture_pipeline_key(surf, vertex_format);
		r_state.pipeline = shader->pipeline_hash_map.get_pipeline(pipeline_key, pipeline_key.hash(), false, RSE::PIPELINE_SOURCE_SPECIALIZATION);
		r_state.multimesh_flags = multimesh_flags;
		r_state.vertex_format = vertex_format;
	}
	if (r_state.pipeline.is_null()) {
		return false;
	}

	const RID output = request.output.is_valid() ? request.output : raytracing->get_capture_arena();
	if (r_state.capture_shader != r_state.shader_rid || r_state.output != output) {
		r_state.capture_shader = r_state.shader_rid;
		r_state.output = output;
		r_state.capture_set = UniformSetCacheRD::get_singleton()->get_cache(r_state.shader_rid, RT_CAPTURE_UNIFORM_SET,
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 0, raytracing->get_capture_params_buffer()),
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 1, output),
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 2, raytracing->get_capture_records_buffer()),
				RD::Uniform(RD::UNIFORM_TYPE_STORAGE_BUFFER, 3, rt_capture_call_buffer));
	}

	RD *rd = RD::get_singleton();
	const RID states_dummy = mesh_storage->get_instance_state_dummy_buffer();
	const uint64_t states_dummy_address = rd->buffer_get_device_address(states_dummy);
	const auto read_address = [&](RID p_buffer) {
		if (rt_capture_reads.is_empty() || rt_capture_reads[rt_capture_reads.size() - 1] != p_buffer) {
			rt_capture_reads.push_back(p_buffer);
		}
		return rd->buffer_get_device_address(p_buffer);
	};
	RTCaptureCall call;
	call.instance_index = p_element;
	// Mesh parts (RenderingServer.mesh_set_parts) as the raster draw decodes them: a single instance's part reads its
	// owner's frame (ASSEMBLY_MATRIX); a part under MultiMesh records draws records x kept part records (thinned at
	// the capture's level of detail, RTVertexCapture::Layout::assembly_parts), first record slot 0 (no cull list).
	call.assembly = surf->owner->assembly;
	call.assembly_band_parts = request.layout.assembly_parts;
	// Addresses are not bounds checked and a compiler may load ahead of a test: what a capture doesn't read names a buffer
	// that can be read all the same.
	RID records = scene_shader.default_vec4_xform_buffer;
	RID states = states_dummy;
	if (surf->owner->base_flags & INSTANCE_DATA_FLAG_PARTICLES) {
		RendererRD::ParticlesStorage *particles_storage = RendererRD::ParticlesStorage::get_singleton();
		records = particles_storage->particles_get_instance_buffer(surf->owner->data->base);
		particles_storage->particles_get_instance_buffer_motion_vectors_offsets(surf->owner->data->base, call.multimesh_motion_vectors_current_offset, call.multimesh_motion_vectors_previous_offset);
	} else if (surf->owner->base_flags & INSTANCE_DATA_FLAG_MULTIMESH) {
		if (!mesh_storage->multimesh_get_draw_buffers(surf->owner->data->base, records, states)) {
			return false;
		}
		mesh_storage->_multimesh_get_motion_vectors_offsets(surf->owner->data->base, call.multimesh_motion_vectors_current_offset, call.multimesh_motion_vectors_previous_offset);
	}
	if (records.is_null()) {
		return false;
	}
	call.transforms_address = read_address(records);
	if (states == states_dummy) {
		call.states_address = states_dummy_address;
	} else if (r_state.states_read) {
		call.states_address = rd->buffer_get_device_address(states); // Named to the frame graph with the first of the group.
	} else {
		call.states_address = read_address(states);
		r_state.states_read = mesh_storage->are_instance_states_grouped();
	}
	call.parts_address = call.states_address;
	if (call.assembly & ASSEMBLY_PART_COUNT_MASK) {
		RID parts;
		RID part_states;
		if (!mesh_storage->multimesh_get_draw_buffers(surf->owner->assembly_part, parts, part_states)) {
			return false;
		}
		call.parts_address = read_address(parts);
	}
	if (call.transforms_address == 0 || call.states_address == 0 || call.parts_address == 0) {
		ERR_PRINT_ONCE("A capture's instance records have no device address.");
		return false;
	}

	RTCaptureCommand command;
	command.vertex_count = request.rest_records ? 1u : request.layout.vertex_count; // A rest record pass needs vertex 0 of each copy only (rt_capture_store_record()).
	command.instance_count = request.layout.instance_count;
	const RID material_set = surf->material_uniform_set.is_valid() && rd->uniform_set_is_valid(surf->material_uniform_set) ? surf->material_uniform_set : RID();
	RTCaptureBatch *batch = rt_capture_batches.is_empty() ? nullptr : &rt_capture_batches[rt_capture_batches.size() - 1];
	// BERLENGA_CAPTURE_CALLS_APART=1 draws every capture by its own call, for comparison.
	static const bool apart = OS::get_singleton()->get_environment("BERLENGA_CAPTURE_CALLS_APART").to_int() != 0 || !rd->has_feature(RD::SUPPORTS_DRAW_INDIRECT_FIRST_INSTANCE);
	static constexpr uint32_t MAX_COPIES = 1u << RT_CAPTURE_COPY_BITS;
	static constexpr uint32_t MAX_COMMANDS = 1u << (32 - RT_CAPTURE_COPY_BITS);
	const bool whole = command.instance_count > MAX_COPIES;
	if (!batch || apart || whole || batch->whole || dice_args.is_valid() || batch->dice_args.is_valid() || batch->count == MAX_COMMANDS || batch->pipeline != r_state.pipeline || batch->vertex_array != vertex_array || batch->material_set != material_set || batch->capture_set != r_state.capture_set) {
		rt_capture_batches.push_back(RTCaptureBatch());
		batch = &rt_capture_batches[rt_capture_batches.size() - 1];
		batch->pipeline = r_state.pipeline;
		batch->vertex_array = vertex_array;
		batch->material_set = material_set;
		batch->capture_set = r_state.capture_set;
		batch->dice_args = dice_args;
		batch->dice_args_offset = dice_args_offset;
		batch->first = rt_capture_calls.size();
		batch->whole = whole;
	}
	command.first_instance = batch->count << RT_CAPTURE_COPY_BITS;
	batch->count++;
	rt_capture_calls.push_back(call);
	rt_capture_commands.push_back(command);
	return true;
}

// Made before the captures are added: their uniform sets hold the call buffer.
void RenderForwardClusteredPT::_reserve_rt_capture_calls(uint32_t p_count) {
	if (p_count <= rt_capture_call_capacity) {
		return;
	}
	RD *rd = RD::get_singleton();
	for (const RID &buffer : { rt_capture_call_buffer, rt_capture_command_buffer }) {
		if (buffer.is_valid()) {
			rd->free_rid(buffer);
		}
	}
	rt_capture_call_capacity = p_count + p_count / 2;
	rt_capture_call_buffer = rd->storage_buffer_create(rt_capture_call_capacity * sizeof(RTCaptureCall));
	rd->set_resource_name(rt_capture_call_buffer, "RT Capture Calls");
	rt_capture_command_buffer = rd->storage_buffer_create(rt_capture_call_capacity * sizeof(RTCaptureCommand), Span<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	rd->set_resource_name(rt_capture_command_buffer, "RT Capture Commands");
}

void RenderForwardClusteredPT::_update_pt_volumetric_fog(RenderDataRD *p_render_data, RTViewportState *p_rt_state, uint32_t p_directional_light_count, uint32_t p_positional_light_count) {
	// Like raster, keep the froxels when fog is off: a shared viewport without fog renders
	// into the same buffers, and freeing them would reset the temporal history every frame.
	if (p_render_data->environment.is_null() || !environment_get_volumetric_fog_enabled(p_render_data->environment)) {
		return;
	}

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;

	// Shadow maps aren't rendered when path tracing, so there is no raster fallback.
	RendererRD::Fog::VolumetricFogRayQueryShadows ray_query_shadows;
	if (!fog_shadows->prepare(raytracing, p_rt_state, p_render_data, ray_query_shadows)) {
		rb->set_custom_data(RB_SCOPE_FOG, Ref<RenderBufferCustomDataRD>());
		return;
	}

	gi.setup_voxel_gi_instances(p_render_data, rb, p_render_data->scene_data->cam_transform, *p_render_data->voxel_gi_instances, p_render_data->voxel_gi_count);

	_update_volumetric_fog(rb, p_render_data->environment, p_render_data->scene_data->cam_projection, p_render_data->scene_data->cam_transform, p_render_data->scene_data->prev_cam_transform.affine_inverse(), RID(), p_directional_light_count, false, p_positional_light_count, p_render_data->voxel_gi_count, *p_render_data->fog_volumes, &ray_query_shadows);
}

void RenderForwardClusteredPT::_age_out_motion_vectors(const RenderDataRD *p_render_data) {
	if (!p_render_data) {
		return;
	}
	// Only instances that moved have motion to age out; visiting every listed instance each frame costs a cache miss
	// per instance in large scenes.
	age_out_moved_instances(RSG::rasterizer->get_frame_number());
}

void RenderForwardClusteredPT::_free_rt_viewport_state(RenderSceneBuffersRD *p_render_buffers) {
	ERR_FAIL_NULL(p_render_buffers);
	p_render_buffers->clear_context(RB_SCOPE_DLSS_RR);
	if (raytracing) {
		raytracing->free_viewport_state(p_render_buffers);
	}
}

void RenderForwardClusteredPT::_render_buffers_debug_draw(const RenderDataRD *p_render_data) {
	RenderForwardClustered::_render_buffers_debug_draw(p_render_data);

	RendererRD::TextureStorage *texture_storage = RendererRD::TextureStorage::get_singleton();

	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND(rb.is_null());

	Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	ERR_FAIL_COND(rb_data.is_null());

	RID render_target = rb->get_render_target();

	// DLSS Ray Reconstruction debug views
	if (raytracing && raytracing->dlss_rr_has_buffers(rb.ptr())) {
		Size2i rtsize = texture_storage->render_target_get_size(render_target);
		RID fb = texture_storage->render_target_get_rd_framebuffer(render_target);

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DLSS_RR_DIFFUSE_ALBEDO) {
			copy_effects->copy_to_fb_rect(raytracing->dlss_rr_get_diffuse_albedo(rb.ptr()), fb, Rect2(Vector2(), rtsize), false, false);
		}

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DLSS_RR_SPECULAR_ALBEDO) {
			copy_effects->copy_to_fb_rect(raytracing->dlss_rr_get_specular_albedo(rb.ptr()), fb, Rect2(Vector2(), rtsize), false, false);
		}

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DLSS_RR_NORMAL_ROUGHNESS) {
			copy_effects->copy_to_fb_rect(raytracing->dlss_rr_get_normal_roughness(rb.ptr()), fb, Rect2(Vector2(), rtsize), false, false);
		}

		if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_DLSS_RR_SPECULAR_MOTION_VECTORS) {
			const RenderSceneDataRD *scene_data = p_render_data->scene_data;
			debug_effects->draw_motion_vectors(raytracing->dlss_rr_get_specular_motion_vectors(rb.ptr()), rb->get_depth_texture(), fb,
					scene_data->cam_projection, scene_data->cam_transform, scene_data->prev_cam_projection, scene_data->prev_cam_transform, rb->get_internal_size(),
					_render_buffers_get_velocity_texture(rb));
		}
	}

	if (get_debug_draw_mode() == RSE::VIEWPORT_DEBUG_DRAW_RECONSTRUCTED_DEPTH && rb->has_texture(RB_SCOPE_BUFFERS, RB_TEX_RECONSTRUCTED_DEPTH)) {
		Size2i rtsize = texture_storage->render_target_get_size(render_target);
		RID fb = texture_storage->render_target_get_rd_framebuffer(render_target);
		RID depth_tex = rb->get_texture(RB_SCOPE_BUFFERS, RB_TEX_RECONSTRUCTED_DEPTH);
		copy_effects->copy_to_fb_rect(depth_tex, fb, Rect2(Vector2(), rtsize), false, true, false, false, RID(), false, false, false, false, Rect2(), 1.0, true, RendererRD::CopyEffects::COPY_TO_FB_FLAG_MODE_LOG_LUMINANCE);
	}
}

RID RenderForwardClusteredPT::_transparency_layer_fb(RenderSceneBuffersRD *p_render_buffers, bool p_output_size, bool p_depth_only) {
	if (p_output_size) {
		Size2i target = p_render_buffers->get_target_size();
		if (!p_render_buffers->has_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER_OUTPUT)) {
			RD::TextureFormat color = RD::get_singleton()->texture_get_format(p_render_buffers->get_internal_texture());
			p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER_OUTPUT, color.format, color.usage_bits, RD::TEXTURE_SAMPLES_1, target);
			RD::TextureFormat depth = RD::get_singleton()->texture_get_format(p_render_buffers->get_depth_texture());
			p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_DEPTH_OUTPUT, depth.format, depth.usage_bits, RD::TEXTURE_SAMPLES_1, target);
		}
		RID depth = p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_DEPTH_OUTPUT);
		if (p_depth_only) {
			return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, depth);
		}
		return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER_OUTPUT), RID(), RID(), depth);
	}
	if (!p_render_buffers->has_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER)) {
		// As the colour it stands in for, so the transparent pass's pipelines
		// fit its framebuffer.
		RD::TextureFormat color = RD::get_singleton()->texture_get_format(p_render_buffers->get_internal_texture());
		p_render_buffers->create_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER, color.format, color.usage_bits);
	}
	RID layer = p_render_buffers->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER);
	RID depth = p_render_buffers->get_depth_texture();
	if (p_render_buffers->has_texture(RB_SCOPE_VRS, RB_TEXTURE)) {
		return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, layer, RID(), RID(), depth, p_render_buffers->get_texture(RB_SCOPE_VRS, RB_TEXTURE));
	}
	return FramebufferCacheRD::get_singleton()->get_cache_multiview(1, layer, RID(), RID(), depth);
}

/* Ray-traced GI tier (docs/ideas/raster-selective-rt-tier.md) */

bool RenderForwardClusteredPT::raytraced_gi_is_used(RID p_env, RID p_viewport) const {
	return GLOBAL_GET_CACHED(bool, "rendering/raytraced_gi/enabled") && p_env.is_valid() && !pathtracing_is_used(p_env, p_viewport) &&
			(p_viewport.is_null() || RSG::viewport->viewport_get_use_pathtracing(p_viewport)) && // Bakes and in-world screens trace nothing.
			RD::get_singleton()->has_feature(RD::SUPPORTS_RAYTRACING_PIPELINE);
}

// One view without 3D MSAA. Asked before culling, so a viewport that cannot show the gather gathers no scene for its rays.
bool RenderForwardClusteredPT::raytraced_gi_fits(const Ref<RenderSceneBuffers> &p_render_buffers) const {
	const Ref<RenderSceneBuffersRD> rb = p_render_buffers;
	if (rb.is_null()) {
		return false;
	}
	if (rb->get_view_count() == 1 && rb->get_msaa_3d() == RSE::VIEWPORT_MSAA_DISABLED) {
		return true;
	}
	// A viewport may choose MSAA for itself (the boot splash does): only what the whole project draws with is worth a word.
	if (rb->get_view_count() != 1 || GLOBAL_GET_CACHED(int, "rendering/anti_aliasing/quality/msaa_3d") != RSE::VIEWPORT_MSAA_DISABLED) {
		WARN_PRINT_ONCE("Ray-traced GI needs one view without 3D MSAA; the raster ambient light is kept.");
	}
	return false;
}

bool RenderForwardClusteredPT::_rt_gi_wanted(const RenderDataRD *p_render_data) {
	// The culling leaves the rays' scene empty for a viewport that can't show the gather: ask what it asked.
	return p_render_data->rt_instances != nullptr && p_render_data->reflection_probe.is_null() && raytraced_gi_is_used(p_render_data->environment, p_render_data->viewport) && raytraced_gi_fits(p_render_data->render_buffers);
}

// A frame without the gather ends the target's history: the light may change before the next one, and motion vectors reach
// back one frame.
void RenderForwardClusteredPT::_rt_gi_forget(RID p_render_target) {
	if (rt_gi_history.erase(p_render_target) && rt_gi_history.is_empty()) {
		rt_gi_gathers = false;
		for (RenderingPerfFeature counter : { PERF_RT_GI_BLOCKS, PERF_RT_GI_MISSING, PERF_RT_GI_FULL_PERCENT, PERF_RT_GI_REFLECTION_BLOCKS }) {
			perf_feature_set(counter, 0);
		}
	}
}

// The gather's pipeline flags: the path tracer's, less what only a camera path uses (Ray Reconstruction guides,
// reservoir reuse, fog on the camera segments, the co-tenant composite, debug views), one sample, the tier's bounces.
uint32_t RenderForwardClusteredPT::_rt_gi_flags(RID p_environment) const {
	const uint32_t feature_mask = (1u << SceneShaderRaytracing::RT_SAMPLE_MODE_SHIFT) - 1u;
	uint32_t flags = SceneShaderRaytracing::compute_rt_flags(p_environment, false, false) & feature_mask;
	flags &= ~uint32_t(SceneShaderRaytracing::RT_FLAG_DLSS_RR_ENABLED | SceneShaderRaytracing::RT_FLAG_TIMING_ENABLED |
			SceneShaderRaytracing::RT_FLAG_DEBUG_VIS_ENABLED | SceneShaderRaytracing::RT_FLAG_INDIRECT_REUSE_ENABLED | SceneShaderRaytracing::RT_FLAG_IR_ENHANCED |
			SceneShaderRaytracing::RT_FLAG_LIGHT_REUSE_ENABLED | SceneShaderRaytracing::RT_FLAG_DEPTH_COMPOSITE_ENABLED |
			SceneShaderRaytracing::RT_FLAG_FOG_ENABLED | SceneShaderRaytracing::RT_FLAG_VOLUMETRIC_FOG_ENABLED);
	flags |= SceneShaderRaytracing::RT_FLAG_HYBRID_GI;
	const uint32_t bounces = CLAMP((uint32_t)GLOBAL_GET_CACHED(int, "rendering/raytraced_gi/max_bounces"), 1u, SceneShaderRaytracing::RT_MAX_BOUNCES_LIMIT);
	return SceneShaderRaytracing::rt_flags_pack(flags, 1, bounces);
}

// The GI buffers the opaque pass mixes in by alpha (as GI::process_gi makes them, at the internal size). Reflection
// alpha 0 keeps the raster reflections; ambient alpha 0 (p_clear_ambient) keeps the raster ambient for a frame the
// gather could not run.
void RenderForwardClusteredPT::_rt_gi_ensure_gi_buffers(RenderSceneBuffersRD *p_render_buffers, bool p_clear_ambient) {
	if (p_clear_ambient) {
		_rt_gi_forget(p_render_buffers->get_render_target());
	}
	const Size2i full = p_render_buffers->get_internal_size();
	bool created = false;
	// Buffers SDFGI or VoxelGI made (half size, no clear usage) are made again; a marker says these are the tier's.
	static const StringName owned = SNAME("gi_buffers_owned");
	if (p_render_buffers->has_texture(RB_SCOPE_GI, RB_TEX_AMBIENT) &&
			(!p_render_buffers->has_texture(RB_SCOPE_RT_GI, owned) || p_render_buffers->get_texture_slice_size(RB_SCOPE_GI, RB_TEX_AMBIENT, 0) != full)) {
		p_render_buffers->clear_context(RB_SCOPE_GI);
	}
	if (!p_render_buffers->has_texture(RB_SCOPE_GI, RB_TEX_AMBIENT)) {
		const uint32_t usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT;
		p_render_buffers->create_texture(RB_SCOPE_GI, RB_TEX_AMBIENT, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1, full);
		p_render_buffers->create_texture(RB_SCOPE_GI, RB_TEX_REFLECTION, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1, full);
		if (!p_render_buffers->has_texture(RB_SCOPE_RT_GI, owned)) {
			p_render_buffers->create_texture(RB_SCOPE_RT_GI, owned, RD::DATA_FORMAT_R8_UNORM, RD::TEXTURE_USAGE_SAMPLING_BIT, RD::TEXTURE_SAMPLES_1, Size2i(1, 1));
		}
		created = true;
	}
	// Cleared (alpha 0: the raster frame's own ambient and specular) when made and on every frame the tier falls back.
	if (created || p_clear_ambient) {
		RD::get_singleton()->texture_clear(p_render_buffers->get_texture(RB_SCOPE_GI, RB_TEX_AMBIENT), Color(0, 0, 0, 0), 0, 1, 0, 1);
		RD::get_singleton()->texture_clear(p_render_buffers->get_texture(RB_SCOPE_GI, RB_TEX_REFLECTION), Color(0, 0, 0, 0), 0, 1, 0, 1);
	}
}

void RenderForwardClusteredPT::_rt_gi_ensure_images(RenderSceneBuffersRD *p_render_buffers, const Size2i &p_block_size, int32_t p_diffuse_rows) {
	static const StringName names[] = {
		RB_TEX_RT_GI_RAW_RADIANCE, RB_TEX_RT_GI_RAW_DIRECTION,
		RB_TEX_RT_GI_HISTORY_0A, RB_TEX_RT_GI_HISTORY_1A, RB_TEX_RT_GI_HISTORY_0B, RB_TEX_RT_GI_HISTORY_1B,
		RB_TEX_RT_GI_TEMP_0, RB_TEX_RT_GI_TEMP_1
	};
	if (p_render_buffers->has_texture(RB_SCOPE_RT_GI, names[0]) && p_render_buffers->get_texture_slice_size(RB_SCOPE_RT_GI, names[0], 0) != p_block_size) {
		p_render_buffers->clear_context(RB_SCOPE_RT_GI);
	}
	if (p_render_buffers->has_texture(RB_SCOPE_RT_GI, names[0])) {
		return;
	}
	const uint32_t usage_bits = RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_STORAGE_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT;
	for (const StringName &name : names) {
		RID t = p_render_buffers->create_texture(RB_SCOPE_RT_GI, name, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1, p_block_size);
		RD::get_singleton()->texture_clear(t, Color(0, 0, 0, 0), 0, 1, 0, 1);
	}
	// The reflection half gathers from the diffuse half's pixels and shares its surface (normal, distance).
	for (const StringName &name : { RB_TEX_RT_GI_NORMAL_A, RB_TEX_RT_GI_NORMAL_B }) {
		RID t = p_render_buffers->create_texture(RB_SCOPE_RT_GI, name, RD::DATA_FORMAT_R16G16B16A16_SFLOAT, usage_bits, RD::TEXTURE_SAMPLES_1, Size2i(p_block_size.x, p_diffuse_rows));
		RD::get_singleton()->texture_clear(t, Color(0, 0, 0, 0), 0, 1, 0, 1);
	}
}

// How far the gather reaches, for the PERF_FEATURES line: the history length of every block (_rt_gi_denoise_and_resolve()).
void RenderForwardClusteredPT::_rt_gi_history_read(const PackedByteArray &p_data, int64_t p_stride, const Size2i &p_blocks, int32_t p_spec_rows, int32_t p_max_frames) {
	if (!rt_gi_gathers) {
		return;
	}
	const uint16_t *half = reinterpret_cast<const uint16_t *>(p_data.ptr());
	const int64_t rows = p_data.size() / (p_stride * 4 * int64_t(sizeof(uint16_t)));
	int64_t lit = 0;
	int64_t missing = 0;
	int64_t converged = 0;
	int64_t reflections = 0;
	for (int64_t y = 0; y < rows; y++) {
		const bool reflection = y >= p_spec_rows;
		if ((reflection ? y - p_spec_rows : y) >= p_blocks.y) {
			continue;
		}
		for (int64_t x = 0; x < p_blocks.x; x++) {
			const float length = Math::half_to_float(half[(y * p_stride + x) * 4 + 3]);
			if (reflection) {
				reflections += length > 0.0f;
				continue;
			}
			lit += length > 0.0f;
			missing += length < 0.0f;
			converged += length >= float(p_max_frames);
		}
	}
	perf_feature_set(PERF_RT_GI_BLOCKS, lit);
	perf_feature_set(PERF_RT_GI_MISSING, missing);
	perf_feature_set(PERF_RT_GI_FULL_PERCENT, lit > 0 ? 100 * converged / lit : 0);
	perf_feature_set(PERF_RT_GI_REFLECTION_BLOCKS, reflections);
}

static const char *rt_gi_trace_begin_name = "RTGI Trace Begin";
static const String rt_gi_trace_end_name = "RTGI Trace End "; // followed by the rays launched and the content's first gather (rt_gi_content_change)

// Rows of the gather's launch a dispatch may take, for rendering/pathtracing/max_dispatch_time_ms at the cost its last
// measured frame had (timestamps, a few frames late). A dispatch past the system's watchdog (2 s on Windows) resets the
// device, and a gather of one dispatch did in a scene whose rays grew slow over a few frames, each of them measured.
// The path tracer's rule for what the measure can't know yet (_render_scene()): another pipeline (materials' hit groups
// landing), a sharp change in what is traced, or a camera cut is a new, unmeasured cost, with never more rays a dispatch
// than the device keeps in flight, until a gather made since has been timed.
uint32_t RenderForwardClusteredPT::_rt_gi_band_rows(const Size2i &p_extent, const Transform3D &p_camera, RID p_pipeline, uint32_t p_flags) {
	RD *rd = RD::get_singleton();
	static const uint64_t max_rays = MAX((uint64_t)(int64_t)GLOBAL_GET("rendering/pathtracing/max_samples_per_dispatch"), (uint64_t)65536);
	static const uint64_t first_cap = MAX(rd->limit_get(RD::LIMIT_CONCURRENT_INVOCATIONS), (uint64_t)16384);
	const double max_dispatch_ns = MAX((double)GLOBAL_GET_CACHED(float, "rendering/pathtracing/max_dispatch_time_ms"), 1.0) * 1.0e6;
	rt_gi_trace_count++;
	RTTraceContent content;
	content.primitives = raytracing->get_trace_primitives();
	content.instances = raytracing->get_trace_instances();
	content.camera = p_camera;
	content.valid = true;
	if (p_pipeline != rt_gi_content_pipeline || p_flags != rt_gi_content_flags || rt_trace_content_changed(rt_gi_content, content)) {
		rt_gi_content_change = rt_gi_trace_count;
		rt_gi_ns_per_ray = 0.0;
	}
	rt_gi_content = content;
	rt_gi_content_pipeline = p_pipeline;
	rt_gi_content_flags = p_flags;

	uint64_t begin_ns = 0;
	const uint32_t count = rd->get_captured_timestamps_count();
	for (uint32_t i = 0; i < count; i++) {
		const String name = rd->get_captured_timestamp_name(i);
		if (name == rt_gi_trace_begin_name) {
			begin_ns = rd->get_captured_timestamp_gpu_time(i);
		} else if (begin_ns > 0 && name.begins_with(rt_gi_trace_end_name)) {
			const uint64_t end_ns = rd->get_captured_timestamp_gpu_time(i);
			const int64_t rays = name.get_slicec(' ', 3).to_int();
			const uint64_t gathered = (uint64_t)name.get_slicec(' ', 4).to_int();
			if (end_ns > begin_ns && rays > 0 && gathered == rt_gi_content_change) {
				rt_gi_ns_per_ray = double(end_ns - begin_ns) / double(rays);
			}
			begin_ns = 0;
		}
	}
	const uint64_t cap = CLAMP(rt_gi_ns_per_ray > 0.0 ? uint64_t(MAX(max_dispatch_ns / rt_gi_ns_per_ray, 1.0)) : first_cap, (uint64_t)4096, max_rays);
	return (uint32_t)CLAMP(cap / (uint64_t)MAX(p_extent.x, 1), (uint64_t)1, (uint64_t)MAX(p_extent.y, 1));
}

bool RenderForwardClusteredPT::_render_rt_gi(RenderDataRD *p_render_data, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, const Color &p_default_bg_color) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	ERR_FAIL_COND_V(rb.is_null(), false);
	Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	RD *rd = RD::get_singleton();
	const Size2i full = rb->get_internal_size();

	if (!_setup_rt() || rb_data.is_null()) {
		_rt_gi_ensure_gi_buffers(rb.ptr(), true);
		return false;
	}
	if (!rb_data->has_normal_roughness()) {
		_rt_gi_ensure_gi_buffers(rb.ptr(), true); // No depth prepass: nothing drawn, as in a scene's first frame.
		return false;
	}
	// The ray tracing shader still compiling at start-up passes: the raster ambient stays meanwhile, without a warning.
	if (!raytracing->get_shader()) {
		_rt_gi_ensure_gi_buffers(rb.ptr(), true);
		return false;
	}

	// The gather variant, built on a worker like the path tracer's: until it (and its materials' hit groups) is
	// ready the raster ambient stays.
	SceneShaderRaytracing *rt_shader = raytracing->get_shader();
	const uint32_t full_flags = _rt_gi_flags(p_render_data->environment);
	// Gas, water, local lights and blended surfaces stay compiled in: they come and go most, and the last variant would
	// go on without their light until the next one is built.
	const uint32_t kept = SceneShaderRaytracing::RT_FLAG_SCENE_NO_VOLUME | SceneShaderRaytracing::RT_FLAG_SCENE_NO_MEDIA |
			SceneShaderRaytracing::RT_FLAG_SCENE_NO_LOCAL_LIGHTS | SceneShaderRaytracing::RT_FLAG_SCENE_NO_BLENDED_LAYERS |
			SceneShaderRaytracing::RT_FLAG_SCENE_NO_SIMULATED_GAS;
	uint32_t flags = full_flags | (raytracing->scene_elision_flags(p_render_data, full_flags) & ~kept);
	const uint32_t own_flags = flags;
	const bool own_ready = rt_shader->request_pipeline_bundle(flags);
	// While this frame's variant or its materials build, the best other one goes on, as a path traced frame does, the last
	// one even without a scene feature that has just come back (its light is only missing that until the build lands): the
	// shadow rays going inline a moment after the first traced frame used to put the raster ambient back on screen until
	// their variant was built.
	const uint32_t stand_in = rt_shader->find_variant_to_trace(flags, last_rt_gi_flags, own_ready, true);
	if (stand_in == UINT32_MAX) {
		_rt_gi_ensure_gi_buffers(rb.ptr(), true);
		return false;
	}
	flags = stand_in;
	last_rt_gi_flags = flags;
	rt_shader->set_traced_variant(flags);
	// The first frames gather without showing it: rays pass through surfaces whose hit group is missing, and would light
	// the scene with the sky behind them. They must gather all the same, since that is what registers the materials and
	// starts their build. Shown once every material seen so far is in, or after 10 s where new ones never stop coming.
	const uint64_t now_msec = OS::get_singleton()->get_ticks_msec();
	bool shown = rt_gi_warm_up_frames == UINT32_MAX;
	if (!shown) {
		rt_gi_warm_up_start = rt_gi_warm_up_frames == 0 ? now_msec : rt_gi_warm_up_start;
		if (rt_gi_warm_up_frames >= 3 && ((flags == own_flags && rt_shader->is_pipeline_bundle_settled(flags)) || now_msec - rt_gi_warm_up_start > 10000)) {
			rt_gi_warm_up_frames = UINT32_MAX;
			rt_gi_history.clear(); // what the frames before gathered
			shown = true;
		} else {
			rt_gi_warm_up_frames++;
		}
	}

	const int resolution = CLAMP((int)GLOBAL_GET_CACHED(int, "rendering/raytraced_gi/resolution"), 0, 2);
	const uint32_t block = 1u << resolution;
	// Dynamic resolution (docs/ideas/dynamic-resolution.md): the raster drew the render size's part at the origin; the
	// gather, its denoise and the resolve cover that part. The block images keep the buffers' size, their reflection
	// half at the buffers' block rows, so a render size change keeps every block's history where it was.
	const Size2i render = rb->get_render_size().min(full);
	const Size2i capacity((full.x + int(block) - 1) / int(block), (full.y + int(block) - 1) / int(block));
	const Size2i blocks((render.x + int(block) - 1) / int(block), (render.y + int(block) - 1) / int(block));
	// Reflection rays (step 2): a second half of the launch and of the block images, below the diffuse one.
	const bool reflections = GLOBAL_GET_CACHED(bool, "rendering/raytraced_gi/reflections");
	const float trace_cutoff = CLAMP((float)GLOBAL_GET_CACHED(float, "rendering/raytraced_gi/reflection_roughness_cutoff"), 0.0f, 1.0f);
	// The launch: the part's diffuse rows, then (reflections) the reflection half from the buffers' rows; the rows
	// between, only with a smaller render size, return at once.
	const Size2i extent(blocks.x, reflections ? capacity.y + blocks.y : blocks.y);
	_rt_gi_ensure_images(rb.ptr(), Size2i(capacity.x, capacity.y * (reflections ? 2 : 1)), capacity.y);
	_rt_gi_ensure_gi_buffers(rb.ptr(), false);

	RD::get_singleton()->draw_command_begin_label("Ray-Traced GI");
	RENDER_TIMESTAMP_MEASURED("RTGI Begin");
	_record_rt_captures(p_render_data, flags, p_samplers, p_uniform_buffer_index, false);
	RTViewportState *rt_state = raytracing->build_tlas(p_render_data, flags, rt_capture_requests);
	if (!rt_state) {
		RD::get_singleton()->draw_command_end_label();
		_rt_gi_ensure_gi_buffers(rb.ptr(), true);
		return false;
	}
	if (flags & SceneShaderRaytracing::RT_FLAG_DECALS_ENABLED) {
		raytracing->build_decal_volumes(rt_state, p_render_data);
	}
	rt_state->sky_screen_enabled = false;
	rt_state->caustics_ready = false; // The gather sends no photons.
	raytracing->update_scene_ubo(rt_state, p_render_data, render, p_default_bg_color, flags);
	const uint32_t frame = rt_state->frame_counter - 1;
	// The trace reads what the batch built (as the path traced frame waits before its fog and trace).
	rd->untracked_barrier();
	RID uniform_set = raytracing->update_uniform_set(rt_state, p_render_data, flags);
	RID pipeline = rt_shader->get_raytracing_pipeline(flags);
	if (!uniform_set.is_valid() || !pipeline.is_valid()) {
		rd->untracked_barrier(); // as after the gather below: the view has an rt_state
		RD::get_singleton()->draw_command_end_label();
		_rt_gi_ensure_gi_buffers(rb.ptr(), true);
		return false;
	}
	RENDER_TIMESTAMP_MEASURED("RTGI Build");

	{
		RID bindless_set = raytracing->get_bindless_uniform_set();
		// Last frame's folds (the radiance cache's resolve) in a dispatch of their own before the gather, as the path
		// tracer's (PR 455): the gather's frames repeat exactly. A thread per slot stripe; sample_end marks it.
		{
			static constexpr uint32_t FOLD_SIDE = 256;
			RD::RaytracingListID fold_list = rd->raytracing_list_begin();
			rd->raytracing_list_bind_raytracing_pipeline(fold_list, pipeline);
			rd->raytracing_list_bind_uniform_set(fold_list, uniform_set, 0);
			if (bindless_set.is_valid()) {
				rd->raytracing_list_bind_uniform_set(fold_list, bindless_set, 1);
			}
			const uint32_t fold_band[10] = { 0u, FOLD_SIDE, 0u, 0xfffffffeu, 0u, 0u, 0u, 0u, 0u, 0u }; // words 8-9: the launch size (no dynamic resolution)
			rd->raytracing_list_set_push_constant(fold_list, fold_band, sizeof(fold_band));
			rd->raytracing_list_trace_rays(fold_list, 0, rt_shader->get_hit_sbt(flags), FOLD_SIDE, FOLD_SIDE, 1);
			rd->raytracing_list_end();
		}
		RD::RaytracingListID list = rd->raytracing_list_begin();
		rd->raytracing_list_bind_raytracing_pipeline(list, pipeline);
		rd->raytracing_list_bind_uniform_set(list, uniform_set, 0);
		if (bindless_set.is_valid()) {
			rd->raytracing_list_bind_uniform_set(list, bindless_set, 1);
		}
		// The gather variant takes no sample runs: the band's sample_begin carries the reflection trace cutoff.
		uint32_t cutoff_bits = 0u;
		if (reflections) {
			memcpy(&cutoff_bits, &trace_cutoff, sizeof(cutoff_bits));
		}
		// The raygen's RTLaunchBand, 8 words as PR 439 (ReSTIR) laid it out (pass 0 is the trace), then dynamic
		// resolution's reuse grid and last frame's size, 0: the launch size.
		// Variable rate: word 7 (hgi_full_len) the full history length (0 = off), word 6 the ray rate of a block whose history was full
		// (word 5 is ORCA's phase, PR 461: 0, so the gather's hits never take the per-frame cache).
		const float converged_rate = CLAMP((float)GLOBAL_GET_CACHED(float, "rendering/raytraced_gi/converged_ray_rate"), 0.0f, 1.0f);
		const uint32_t max_frames = (uint32_t)CLAMP((int)GLOBAL_GET_CACHED(int, "rendering/raytraced_gi/temporal_max_frames"), 1, 255);
		uint32_t rate_bits = 0u;
		memcpy(&rate_bits, &converged_rate, sizeof(rate_bits));
		// Word 8: the drawn part's size with dynamic resolution (0: the buffers').
		const uint32_t render_word = render != full ? (uint32_t(render.x) | (uint32_t(render.y) << 16u)) : 0u;
		uint32_t band[10] = { 0u, (uint32_t)extent.y, cutoff_bits, 0u, 0u, 0u, rate_bits, converged_rate < 1.0f ? max_frames : 0u, render_word, 0u }; // word 5: ORCA's phase, off
		// Bands of rows, each a dispatch short enough for the system's watchdog, as the path tracer cuts its trace.
		const uint32_t band_rows = _rt_gi_band_rows(extent, p_render_data->scene_data->cam_transform, pipeline, flags);
		static const bool dispatch_log = OS::get_singleton()->get_environment("BERLENGA_PT_DISPATCH_LOG") == "1";
		if (dispatch_log) {
			print_line(vformat("RTGI_DISPATCH frame %d: %dx%d rays, cost %.2f ns/ray, %.1f ms at that cost, %d dispatches of %d rows, flags 0x%x, instances %d, primitives %d",
					frame, extent.x, extent.y, rt_gi_ns_per_ray, rt_gi_ns_per_ray * double(extent.x) * double(extent.y) * 1.0e-6, Math::division_round_up((uint32_t)extent.y, band_rows), band_rows, flags,
					raytracing->get_trace_instances(), int64_t(raytracing->get_trace_primitives())));
		}
		rd->capture_timestamp(rt_gi_trace_begin_name);
		for (uint32_t y = 0; y < (uint32_t)extent.y; y += band_rows) {
			band[0] = y;
			rd->raytracing_list_set_push_constant(list, band, sizeof(band));
			rd->raytracing_list_trace_rays(list, 0, rt_shader->get_hit_sbt(flags), (uint32_t)extent.x, MIN(band_rows, (uint32_t)extent.y - y), 1);
		}
		rd->raytracing_list_end();
		rd->capture_timestamp(rt_gi_trace_end_name + itos(int64_t(extent.x) * extent.y) + " " + itos(int64_t(rt_gi_content_change)));
	}
	RENDER_TIMESTAMP_MEASURED("RTGI Gather");
	// The path tracer's barrier after its trace (phase 3's end, top of this file), which the gather lacked: the
	// captures and merges of later views and the plants' MultiMesh updates and BLAS builds of the next frame rewrite
	// the vertex buffers and BLASes the gather's hits read through device addresses, which the graph cannot see.
	// Without it they may run beside the gather (the 4090 meadow device loss of 9 Dec fits this; lavapipe runs serially).
	rd->untracked_barrier();

	_rt_gi_denoise_and_resolve(p_render_data, full, render, capacity.y, blocks, block, frame, reflections, trace_cutoff);
	if (!shown) {
		RD::get_singleton()->draw_command_end_label();
		_rt_gi_ensure_gi_buffers(rb.ptr(), true);
		return false;
	}
	perf_feature_add(PERF_RT_GI_FRAMES, 1);
	perf_feature_add(PERF_RT_GI_STAND_INS, stand_in != own_flags ? 1 : 0);
	RD::get_singleton()->draw_command_end_label();
	return true;
}

void RenderForwardClusteredPT::_rt_gi_denoise_and_resolve(const RenderDataRD *p_render_data, const Size2i &p_buffers, const Size2i &p_full, int32_t p_spec_rows, const Size2i &p_blocks, uint32_t p_block, uint32_t p_frame, bool p_reflections, float p_trace_cutoff) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	Ref<RenderBufferDataForwardClustered> rb_data = rb->get_custom_data(RB_SCOPE_FORWARD_CLUSTERED);
	RD *rd = RD::get_singleton();

	if (!rt_gi.pipeline.is_valid()) {
		Vector<String> modes;
		modes.push_back("");
		rt_gi.shader.initialize(modes, "");
		rt_gi.version = rt_gi.shader.version_create();
		rt_gi.pipeline = rd->compute_pipeline_create(rt_gi.shader.version_get_shader(rt_gi.version, 0));
		rt_gi.params_buffer = rd->uniform_buffer_create(sizeof(float) * 80);
	}

	// The last frame's camera for this target; a new target, buffer size or block size starts the history over (a new
	// render size does not: the history is read at last frame's).
	// p_full is the drawn part (the render size with dynamic resolution), p_buffers the internal size.
	if (rt_gi_history.size() > 32) {
		rt_gi_history.clear();
	}
	RTGIHistory &h = rt_gi_history[rb->get_render_target()];
	rt_gi_gathers = true;
	const Transform3D cam = p_render_data->scene_data->cam_transform;
	const Projection proj = p_render_data->scene_data->get_cam_projection();
	const bool history_valid = h.valid && h.full_size == p_buffers && h.block == p_block && h.reflections == p_reflections;
	const Size2i prev_full = history_valid ? h.render_size : p_full;
	const Size2i prev_blocks((prev_full.x + int(p_block) - 1) / int(p_block), (prev_full.y + int(p_block) - 1) / int(p_block));

	struct Params {
		float inv_projection[16];
		float cur_to_prev_view[16];
		float prev_projection[16];
		float inv_view[16];
		int32_t full_size[2];
		int32_t block_size[2];
		uint32_t block;
		uint32_t frame;
		uint32_t max_frames;
		uint32_t history_valid;
		uint32_t specular;
		float trace_cutoff;
		float trace_fade;
		int32_t spec_rows;
		int32_t prev_full_size[2];
		int32_t prev_block_size[2];
	} params = {};
	static_assert(sizeof(Params) == sizeof(float) * 80, "Matches the std140 block in rt_gi_denoise.glsl.");
	RendererRD::MaterialStorage::store_camera(proj.inverse(), params.inv_projection);
	// In double precision on the CPU: both cameras may stand kilometres out, their difference does not.
	RendererRD::MaterialStorage::store_transform(history_valid ? h.cam_transform.affine_inverse() * cam : Transform3D(), params.cur_to_prev_view);
	RendererRD::MaterialStorage::store_camera(history_valid ? h.projection : proj, params.prev_projection);
	RendererRD::MaterialStorage::store_transform(Transform3D(cam.basis, Vector3()), params.inv_view);
	params.full_size[0] = p_full.x;
	params.full_size[1] = p_full.y;
	params.block_size[0] = p_blocks.x;
	params.block_size[1] = p_blocks.y;
	params.block = p_block;
	params.frame = p_frame;
	params.max_frames = (uint32_t)CLAMP((int)GLOBAL_GET_CACHED(int, "rendering/raytraced_gi/temporal_max_frames"), 1, 255);
	params.history_valid = history_valid ? 1u : 0u;
	params.specular = (p_reflections ? 1u : 0u) | (GLOBAL_GET_CACHED(bool, "rendering/raytraced_gi/specular_occlusion") ? 2u : 0u);
	params.trace_cutoff = p_reflections ? p_trace_cutoff : 0.0f;
	// Lumen's RoughnessFadeLength default.
	params.trace_fade = 0.1f;
	params.spec_rows = p_spec_rows;
	params.prev_full_size[0] = prev_full.x;
	params.prev_full_size[1] = prev_full.y;
	params.prev_block_size[0] = prev_blocks.x;
	params.prev_block_size[1] = prev_blocks.y;
	rd->buffer_update(rt_gi.params_buffer, 0, sizeof(Params), &params);

	h.cam_transform = cam;
	h.projection = proj;
	h.full_size = p_buffers;
	h.render_size = p_full;
	h.block = p_block;
	h.reflections = p_reflections;
	h.valid = true;
	h.parity = !h.parity;

	RID shader = rt_gi.shader.version_get_shader(rt_gi.version, 0);
	RID nearest = RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_depth(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ nearest, rb->get_depth_texture() }));
	RD::Uniform u_normal(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest, rb_data->get_normal_roughness() }));
	RD::Uniform u_params(RD::UNIFORM_TYPE_UNIFORM_BUFFER, 8, rt_gi.params_buffer);

	auto tex = [&](const StringName &p_name) { return rb->get_texture(RB_SCOPE_RT_GI, p_name); };
	const RID raw0 = tex(RB_TEX_RT_GI_RAW_RADIANCE);
	const RID raw1 = tex(RB_TEX_RT_GI_RAW_DIRECTION);
	// This frame writes one history pair and reads the other.
	const RID cur0 = tex(h.parity ? RB_TEX_RT_GI_HISTORY_0A : RB_TEX_RT_GI_HISTORY_0B);
	const RID cur1 = tex(h.parity ? RB_TEX_RT_GI_HISTORY_1A : RB_TEX_RT_GI_HISTORY_1B);
	const RID prev0 = tex(h.parity ? RB_TEX_RT_GI_HISTORY_0B : RB_TEX_RT_GI_HISTORY_0A);
	const RID prev1 = tex(h.parity ? RB_TEX_RT_GI_HISTORY_1B : RB_TEX_RT_GI_HISTORY_1A);
	RD::Uniform u_prev_surface(RD::UNIFORM_TYPE_IMAGE, 9, tex(h.parity ? RB_TEX_RT_GI_NORMAL_B : RB_TEX_RT_GI_NORMAL_A));
	RD::Uniform u_cur_surface(RD::UNIFORM_TYPE_IMAGE, 10, tex(h.parity ? RB_TEX_RT_GI_NORMAL_A : RB_TEX_RT_GI_NORMAL_B));
	const RID temp0 = tex(RB_TEX_RT_GI_TEMP_0);
	const RID temp1 = tex(RB_TEX_RT_GI_TEMP_1);
	const RID ambient = rb->get_texture(RB_SCOPE_GI, RB_TEX_AMBIENT);

	UniformSetCacheRD *cache = UniformSetCacheRD::get_singleton();
	struct Pass {
		int32_t mode;
		int32_t axis;
		int32_t step;
		int32_t pad;
	};
	auto run = [&](const Pass &p_pass, RID p_s0, RID p_s1, RID p_s2, RID p_s3, RID p_d0, RID p_d1, const Size2i &p_size) {
		RID set = cache->get_cache(shader, 0, u_depth, u_normal,
				RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 2, p_s0), RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 3, p_s1),
				RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 4, p_s2), RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 5, p_s3),
				RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 6, p_d0), RD::Uniform(RD::UNIFORM_TYPE_IMAGE, 7, p_d1), u_params, u_prev_surface, u_cur_surface);
		RD::ComputeListID list = rd->compute_list_begin();
		rd->compute_list_bind_compute_pipeline(list, rt_gi.pipeline);
		rd->compute_list_bind_uniform_set(list, set, 0);
		rd->compute_list_set_push_constant(list, &p_pass, sizeof(Pass));
		rd->compute_list_dispatch_threads(list, p_size.x, p_size.y, 1);
		rd->compute_list_end();
	};

	// Temporal: raw sample + last history -> this frame's history.
	// The block passes cover the reflection half too (the shader keeps each pass to its own half).
	const Size2i extent(p_blocks.x, p_blocks.y * (p_reflections ? 2 : 1));
	run(Pass{ 0, 0, 1, 0 }, raw0, raw1, prev0, prev1, cur0, cur1, extent);
	if (perf_feature_take_readback(PERF_READBACK_RT_GI)) {
		// Not where the copy could fill the download buffer, which the frame would then wait for (only blocks of one pixel at 4K).
		const Size2i images = rb->get_texture_slice_size(RB_SCOPE_RT_GI, RB_TEX_RT_GI_RAW_RADIANCE, 0);
		const int64_t stride = images.x;
		if (stride * images.y * 4 * int64_t(sizeof(uint16_t)) <= int64_t(GLOBAL_GET_CACHED(int, "rendering/rendering_device/staging_buffer/max_size_mb")) * 1024 * 1024 / 2) {
			rd->texture_get_data_async(cur0, 0, callable_mp_static(&RenderForwardClusteredPT::_rt_gi_history_read).bind(stride, p_blocks, p_spec_rows, int32_t(params.max_frames)));
		}
	}
	RENDER_TIMESTAMP_MEASURED("RTGI Temporal");
	// Anti-firefly into the raw images (read already), then spatial: horizontal into temp, vertical back into the raw
	// images. The history stays unclamped and unblurred, so it keeps the samples' whole energy.
	run(Pass{ 3, 0, 1, 0 }, cur0, cur1, cur0, cur1, raw0, raw1, extent);
	const RID final0 = raw0;
	const RID final1 = raw1;
	const int spatial_passes = CLAMP((int)GLOBAL_GET_CACHED(int, "rendering/raytraced_gi/spatial_passes"), 0, 2);
	for (int i = 0; i < spatial_passes; i++) {
		run(Pass{ 1, 0, 1 << i, 0 }, final0, final1, final0, final1, temp0, temp1, extent);
		run(Pass{ 1, 1, 1 << i, 0 }, temp0, temp1, temp0, temp1, raw0, raw1, extent);
	}
	RENDER_TIMESTAMP_MEASURED("RTGI Spatial");
	// Resolve over the drawn part (the internal size without dynamic resolution) into the GI ambient and reflection buffers.
	run(Pass{ 2, 0, 1, 0 }, final0, final1, final0, final1, ambient, rb->get_texture(RB_SCOPE_GI, RB_TEX_REFLECTION), p_full);
	RENDER_TIMESTAMP_MEASURED("RTGI Resolve");
}

void RenderForwardClusteredPT::_composite_transparency(const RenderDataRD *p_render_data, bool p_particles_at_output) {
	Ref<RenderSceneBuffersRD> rb = p_render_data->render_buffers;
	RID layer = rb->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER);
	RID layer_output = p_particles_at_output ? rb->get_texture(RB_SCOPE_DLSS_RR, RB_TEX_TRANSPARENCY_LAYER_OUTPUT) : layer;
	RID color = rb->get_upscaled_texture();
	Size2i size = rb->get_target_size();

	RD::get_singleton()->draw_command_begin_label("Composite Transparency");
	RID shader = transparency_composite.shader.version_get_shader(transparency_composite.version, 0);
	RID sampler = RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_layer(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 0, Vector<RID>({ sampler, layer }));
	RID nearest = RendererRD::MaterialStorage::get_singleton()->sampler_rd_get_default(RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST, RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED);
	RD::Uniform u_layer_output(RD::UNIFORM_TYPE_SAMPLER_WITH_TEXTURE, 1, Vector<RID>({ nearest, layer_output }));
	RD::Uniform u_color(RD::UNIFORM_TYPE_IMAGE, 0, color);
	UniformSetCacheRD *uniform_set_cache = UniformSetCacheRD::get_singleton();

	struct {
		int32_t size[2];
		float jitter_uv[2];
		float layer_uv_scale[2];
		int32_t particles_layer;
		int32_t pad;
	} push = {};
	push.size[0] = size.x;
	push.size[1] = size.y;
	// Dynamic resolution: the layer was drawn in the render size's part of it.
	push.layer_uv_scale[0] = float(rb->get_render_size().x) / float(rb->get_internal_size().x);
	push.layer_uv_scale[1] = float(rb->get_render_size().y) / float(rb->get_internal_size().y);
	// The jitter is added to the projection after its y flip (`RenderSceneDataRD`),
	// so the layer's content sits half of it over in UV.
	push.jitter_uv[0] = p_render_data->scene_data->taa_jitter.x * 0.5f;
	push.jitter_uv[1] = p_render_data->scene_data->taa_jitter.y * 0.5f;
	push.particles_layer = p_particles_at_output ? 1 : 0;

	RD::ComputeListID compute_list = RD::get_singleton()->compute_list_begin();
	RD::get_singleton()->compute_list_bind_compute_pipeline(compute_list, transparency_composite.pipeline);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 0, u_layer, u_layer_output), 0);
	RD::get_singleton()->compute_list_bind_uniform_set(compute_list, uniform_set_cache->get_cache(shader, 1, u_color), 1);
	RD::get_singleton()->compute_list_set_push_constant(compute_list, &push, sizeof(push));
	RD::get_singleton()->compute_list_dispatch_threads(compute_list, size.x, size.y, 1);
	RD::get_singleton()->compute_list_end();
	RD::get_singleton()->draw_command_end_label();
}

RenderForwardClusteredPT::RenderForwardClusteredPT() {
	Vector<String> modes;
	modes.push_back("");
	transparency_composite.shader.initialize(modes, "");
	transparency_composite.version = transparency_composite.shader.version_create();
	transparency_composite.pipeline = RD::get_singleton()->compute_pipeline_create(transparency_composite.shader.version_get_shader(transparency_composite.version, 0));
}

RenderForwardClusteredPT::~RenderForwardClusteredPT() {
	for (const RID &buffer : { rt_capture_call_buffer, rt_capture_command_buffer }) {
		if (buffer.is_valid()) {
			RD::get_singleton()->free_rid(buffer);
		}
	}
	if (rt_capture_framebuffer.is_valid()) {
		RD::get_singleton()->free_rid(rt_capture_framebuffer);
	}
	if (ray_cost) {
		memdelete(ray_cost);
	}
	if (fog_shadows) {
		memdelete(fog_shadows);
	}
	transparency_composite.shader.version_free(transparency_composite.version);
	if (rt_gi.pipeline.is_valid()) {
		rt_gi.shader.version_free(rt_gi.version);
		RD::get_singleton()->free_rid(rt_gi.params_buffer);
	}
	// Shutdown checkpoints (--verbose): a dicing launch on the 4090 hung at exit (7 Dec), lavapipe exits cleanly.
	print_verbose("RenderForwardClusteredPT: freeing the path tracer.");
	if (raytracing) {
		memdelete(raytracing);
	}
	print_verbose(vformat("RenderForwardClusteredPT: freeing %d raster dice copy sets.", raster_dice_copies.size()));
	for (KeyValue<const void *, RasterDiceCopies> &kv : raster_dice_copies) {
		if (kv.value.range_args.is_valid()) {
			RD::get_singleton()->free_rid(kv.value.range_args);
		}
	}
	if (dicer) {
		print_verbose("RenderForwardClusteredPT: freeing the displacement dicer.");
		memdelete(dicer);
	}
	print_verbose("RenderForwardClusteredPT: freed.");
}

RTDisplacementDicer *RenderForwardClusteredPT::_get_dicer() {
	if (!dicer_checked) {
		dicer_checked = true;
		dicer = memnew(RTDisplacementDicer);
		if (!dicer->is_available()) {
			memdelete(dicer);
			dicer = nullptr;
		}
	}
	return dicer;
}

// Raster draws a displacing mesh surface from the same dice mesh the path tracer captures: the material's vertex()
// displaces its points (the DISPLACEMENT output), so raster and path tracing show the same relief. Like Nanite
// tessellation, dicing follows the camera; shadow views draw the camera's dice.
void RenderForwardClusteredPT::_prepare_raster_dicing(const RenderDataRD *p_render_data) {
	static const bool enabled = GLOBAL_GET("rendering/pathtracing/tessellated_displacement");
	if (dicer) {
		dicer->_dice_prune(); // Here too: once nothing displaces in view, nothing dices.
	}
	if (p_render_data && p_render_data->scene_data && p_render_data->reflection_probe.is_valid()) {
		// A probe draws the dice meshes a camera made this frame, at that camera's spacing.
		p_render_data->scene_data->dice_spacing_per_metre = raster_dice_spacing_per_metre;
		p_render_data->scene_data->dice_spacing = raster_dice_spacing;
		memcpy(p_render_data->scene_data->dice_fade, raster_dice_fade, sizeof(raster_dice_fade));
		memcpy(p_render_data->scene_data->dice_off_view, raster_dice_off_view, sizeof(raster_dice_off_view));
		return;
	}
	raster_dice_spacing_per_metre = 0.0f;
	raster_dice_spacing = 0.0f;
	memset(raster_dice_fade, 0, sizeof(raster_dice_fade));
	memset(raster_dice_off_view, 0, sizeof(raster_dice_off_view));
	if (p_render_data && p_render_data->scene_data) {
		p_render_data->scene_data->dice_spacing_per_metre = 0.0f;
		p_render_data->scene_data->dice_spacing = 0.0f;
		memset(p_render_data->scene_data->dice_fade, 0, sizeof(p_render_data->scene_data->dice_fade));
		memset(p_render_data->scene_data->dice_off_view, 0, sizeof(p_render_data->scene_data->dice_off_view));
	}
	if (!enabled || !p_render_data || !p_render_data->instances || !p_render_data->scene_data) {
		return;
	}
	raster_dice_requests.clear();
	RTDisplacementDicer *d = nullptr;
	const uint64_t frame = RSG::rasterizer->get_frame_number();
	const PagedArray<RenderGeometryInstance *> &instances = *p_render_data->instances;
	for (uint32_t i = 0; i < (uint32_t)instances.size(); i++) {
		GeometryInstanceForwardClustered *inst = static_cast<GeometryInstanceForwardClustered *>(instances[i]);
		if (!inst || !inst->data || (inst->data->base_type != RSE::INSTANCE_MESH && inst->data->base_type != RSE::INSTANCE_MULTIMESH)) {
			continue;
		}
		for (GeometryInstanceSurfaceDataCache *surf = inst->surface_caches; surf; surf = surf->next) {
			if (!surf->shader || !surf->shader->rt_capture.displaces) {
				continue;
			}
			if (!d) {
				d = _get_dicer();
				if (!d) {
					return;
				}
				d->set_view(p_render_data);
				// DISPLACEMENT_SPACING on the dice draws (INSTANCE_DATA_FLAG_DICED), as the capture's.
				float spacing = 0.0f;
				const bool orthogonal = d->get_view_spacing(spacing);
				(orthogonal ? p_render_data->scene_data->dice_spacing : p_render_data->scene_data->dice_spacing_per_metre) = spacing;
				raster_dice_spacing_per_metre = p_render_data->scene_data->dice_spacing_per_metre;
				raster_dice_spacing = p_render_data->scene_data->dice_spacing;
				// The fade, in every draw of a displacing surface, diced or not.
				d->get_view_fade(raster_dice_fade);
				memcpy(p_render_data->scene_data->dice_fade, raster_dice_fade, sizeof(raster_dice_fade));
				d->get_view_off_view(raster_dice_off_view);
				memcpy(p_render_data->scene_data->dice_off_view, raster_dice_off_view, sizeof(raster_dice_off_view));
			}
			if (surf->raster_dice_frame == frame || surf->raster_dice_copies_frame == frame) {
				continue; // Diced for an earlier view this frame, whose dice meshes this one draws at its own spacing.
			}
			if (inst->data->base_type == RSE::INSTANCE_MULTIMESH) {
				_prepare_raster_dice_copies(d, inst, surf, frame);
				continue;
			}
			void *dice_surface = d->_dice_prepare(surf, inst->transform);
			if (!dice_surface || !d->get_dice_indexed_args(surf, UINT32_MAX, surf->raster_dice_args, surf->raster_dice_args_offset)) {
				continue;
			}
			surf->raster_dice_surface = dice_surface;
			surf->raster_dice_frame = frame;
			RTCaptureRequest request;
			request.surf = surf;
			request.dice_surface = dice_surface;
			raster_dice_requests.push_back(request);
		}
	}
	if (d && !raster_dice_requests.is_empty()) {
		d->dispatch_dicing(p_render_data, raster_dice_requests);
	}
	// Copies of surfaces no longer drawn.
	LocalVector<const void *> stale;
	for (KeyValue<const void *, RasterDiceCopies> &kv : raster_dice_copies) {
		if (frame - kv.value.frame > 120 && kv.value.frame != UINT64_MAX) {
			stale.push_back(kv.key);
		}
	}
	for (const void *key : stale) {
		RasterDiceCopies &dc = raster_dice_copies[key];
		if (dc.range_args.is_valid()) {
			RD::get_singleton()->free_rid(dc.range_args);
		}
		raster_dice_copies.erase(key);
	}
}

// A MultiMesh surface's copies near enough to dice (the path tracer's selection): each diced as its own instance; the
// rest drawn as ranges of instances around them, one indexed indirect draw each, so nothing is drawn twice.
void RenderForwardClusteredPT::_prepare_raster_dice_copies(RTDisplacementDicer *p_dicer, GeometryInstanceForwardClustered *p_inst, GeometryInstanceSurfaceDataCache *p_surf, uint64_t p_frame) {
	RendererRD::MeshStorage *mesh_storage = RendererRD::MeshStorage::get_singleton();
	const RID multimesh = p_inst->data->base;
	if (p_inst->assembly != 0 || mesh_storage->multimesh_get_transform_format(multimesh) != RSE::MULTIMESH_TRANSFORM_3D || (p_inst->base_flags & INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT) ||
			(mesh_storage->mesh_surface_get_format(p_surf->surface) & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) || !mesh_storage->mesh_surface_get_index_array(p_surf->surface, 0).is_valid()) {
		return;
	}
	RTInstanceSource source;
	source.base = multimesh;
	source.count = mesh_storage->multimesh_get_instances_to_draw(multimesh);
	source.stride = mesh_storage->multimesh_get_stride(multimesh);
	mesh_storage->_multimesh_get_motion_vectors_offsets(multimesh, source.current_offset, source.prev_offset);
	LocalVector<uint32_t> records;
	p_dicer->_dice_select_records(p_surf, source, p_inst->transform, records);
	if (records.is_empty()) {
		return;
	}
	const float *mm_data = mesh_storage->multimesh_get_local_data_ptr(multimesh);
	if (!mm_data) {
		return;
	}
	RasterDiceCopies &dc = raster_dice_copies[p_surf];
	dc.copies.clear();
	LocalVector<uint32_t> diced;
	for (uint32_t record : records) {
		const float *r = mm_data + (source.current_offset + record) * source.stride;
		Transform3D xform;
		for (int row = 0; row < 3; row++) {
			xform.basis.rows[row][0] = r[row * 4 + 0];
			xform.basis.rows[row][1] = r[row * 4 + 1];
			xform.basis.rows[row][2] = r[row * 4 + 2];
			xform.origin[row] = r[row * 4 + 3];
		}
		void *dice_surface = p_dicer->_dice_prepare(p_surf, p_inst->transform * xform, record);
		RasterDiceCopies::Copy copy;
		if (!dice_surface || !p_dicer->get_dice_indexed_args(p_surf, record, copy.args, copy.args_offset)) {
			continue;
		}
		copy.dice_surface = dice_surface;
		dc.copies.push_back(copy);
		diced.push_back(record);
		RTCaptureRequest request;
		request.surf = p_surf;
		request.dice_surface = dice_surface;
		request.dice_record = record;
		raster_dice_requests.push_back(request);
	}
	if (diced.is_empty()) {
		return;
	}
	// Ranges of undiced copies: [0, diced[0]), (diced[0], diced[1]), ... (diced[n - 1], count).
	LocalVector<Vector2i> ranges;
	uint32_t from = 0;
	for (uint32_t record : diced) {
		if (record > from) {
			ranges.push_back(Vector2i(from, record - from));
		}
		from = record + 1;
	}
	if (source.count > from) {
		ranges.push_back(Vector2i(from, source.count - from));
	}
	void *shadow = p_surf->surface_shadow && p_surf->surface_shadow != p_surf->surface ? p_surf->surface_shadow : nullptr;
	dc.lod_levels = mesh_storage->mesh_surface_get_lod_count(p_surf->surface) + 1;
	dc.shadow_levels = shadow ? mesh_storage->mesh_surface_get_lod_count(shadow) + 1 : 0;
	dc.range_count = ranges.size();
	LocalVector<uint32_t> args;
	for (uint32_t block = 0; block < dc.lod_levels + dc.shadow_levels; block++) {
		const bool is_shadow = block >= dc.lod_levels;
		const uint32_t level = is_shadow ? block - dc.lod_levels : block;
		const uint32_t index_count = mesh_storage->mesh_surface_get_index_count(is_shadow ? shadow : p_surf->surface, level);
		for (const Vector2i &range : ranges) {
			args.push_back(index_count);
			args.push_back(uint32_t(range.y));
			args.push_back(0);
			args.push_back(0);
			args.push_back(uint32_t(range.x));
		}
	}
	const uint32_t bytes = MAX(args.size(), 5u) * sizeof(uint32_t);
	RD *rd = RD::get_singleton();
	if (!dc.range_args.is_valid() || dc.range_args_bytes < bytes) {
		if (dc.range_args.is_valid()) {
			rd->free_rid(dc.range_args);
		}
		dc.range_args_bytes = Math::next_power_of_2(bytes);
		dc.range_args = rd->storage_buffer_create(dc.range_args_bytes, Span<uint8_t>(), RD::STORAGE_BUFFER_USAGE_DISPATCH_INDIRECT);
	}
	if (!args.is_empty()) {
		rd->buffer_update(dc.range_args, 0, args.size() * sizeof(uint32_t), args.ptr());
	}
	dc.frame = p_frame;
	p_surf->raster_dice_copies = &dc;
	p_surf->raster_dice_copies_frame = p_frame;
}
