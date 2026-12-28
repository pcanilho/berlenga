/**************************************************************************/
/*  render_forward_clustered_pt.h                                         */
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

#include "servers/rendering/renderer_rd/forward_clustered/render_forward_clustered.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_dice.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_fog_shadows.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_ray_cost.h"
#include "servers/rendering/renderer_rd/shaders/effects/rt_gi_denoise.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/effects/transparency_composite.glsl.gen.h"

namespace RendererSceneRenderImplementation {

// Path-tracing / DLSS variant of the clustered renderer. Inherits all of the
// raster setup and resource management from RenderForwardClustered and overrides
// only the scene render entry points to add the raytraced opaque path, DLSS Ray
// Reconstruction, and the associated debug visualizations.
class RenderForwardClusteredPT : public RenderForwardClustered {
	/* Raytracing */

	RenderRaytracing *raytracing = nullptr;
	RTFogShadows *fog_shadows = nullptr;
	RTRayCost *ray_cost = nullptr; // BERLENGA_PT_RAY_COST
	bool rt_startup_precompile_checked = false;
	// Tessellated displacement for raster and path tracing; null where meshes have no device addresses.
	RTDisplacementDicer *dicer = nullptr;
	bool dicer_checked = false;
	LocalVector<RTCaptureRequest> raster_dice_requests;
	HashMap<const void *, RasterDiceCopies> raster_dice_copies; // By MultiMesh surface cache.
	// Selects, dices and lays out the raster draws of p_surf's nearest copies (a MultiMesh surface).
	void _prepare_raster_dice_copies(RTDisplacementDicer *p_dicer, GeometryInstanceForwardClustered *p_inst, GeometryInstanceSurfaceDataCache *p_surf, uint64_t p_frame);
	RTDisplacementDicer *_get_dicer();
	// Dices this raster view's displacing mesh surfaces and points them at their dice meshes (is_raster_diced).
	void _prepare_raster_dicing(const RenderDataRD *p_render_data);

	RID rt_capture_framebuffer;
	LocalVector<RTCaptureRequest> rt_capture_requests;
	LocalVector<const RenderGeometryInstance *> posed_instances;
	uint32_t rt_capture_preload_version = 0;
	// Pipeline flags of the last path-traced frame; traced with while a new variant builds on a worker.
	uint32_t last_traced_rt_flags = UINT32_MAX;
	uint32_t last_rt_gi_flags = UINT32_MAX; // the ray traced GI tier's
	uint32_t rt_gi_warm_up_frames = 0; // frames gathered and not shown; UINT32_MAX: shown since
	uint64_t rt_gi_warm_up_start = 0;
	double rt_gi_ns_per_ray = 0.0; // The gather's GPU cost a launched ray on its last measured frame; 0: none yet of rt_gi_content.
	uint64_t rt_gi_trace_count = 0;
	uint64_t rt_gi_content_change = 0; // The first gather of what is traced now, as far as its cost goes.
	RTTraceContent rt_gi_content;
	RID rt_gi_content_pipeline;
	uint32_t rt_gi_content_flags = 0;
	uint32_t _rt_gi_band_rows(const Size2i &p_extent, const Transform3D &p_camera, RID p_pipeline, uint32_t p_flags);

	bool _setup_rt();
	void _record_rt_captures(const RenderDataRD *p_render_data, uint32_t p_rt_flags, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, bool p_traced_view);
	void _update_captured_instance_states(const RenderDataRD *p_render_data, bool p_traced_view);
	// What the capture draws of one draw list share: a meadow's thousands of patches come from a few plant shaders, and
	// asking for each one's variant, pipeline and capture set again (locks, hashes) was most of the recording.
	struct RTCaptureRecordState {
		const SceneShaderForwardClustered::ShaderData *shader = nullptr;
		bool shader_ready = false;
		uint64_t input_mask = 0;
		RID shader_rid;
		// The vertex array of mesh, a mesh surface the captures share.
		const void *mesh = nullptr;
		RID mesh_array;
		RD::VertexFormatID mesh_format = 0;
		// The pipeline of shader for this vertex format and these MultiMesh flags.
		RD::VertexFormatID vertex_format = 0;
		uint32_t multimesh_flags = UINT32_MAX;
		RID pipeline;
		// The capture set of shader_rid's layout writing to output.
		RID capture_shader;
		RID output;
		RID capture_set;
		bool states_read = false; // rt_capture_reads names the instance states' group.
	};
	// What a capture's vertices read of their draw. Mirrors RTCaptureCall in rt_capture_inc.glsl.
	struct RTCaptureCall {
		uint32_t instance_index = 0;
		uint32_t multimesh_motion_vectors_current_offset = 0;
		uint32_t multimesh_motion_vectors_previous_offset = 0;
		uint32_t assembly = 0;
		uint32_t assembly_band_parts = 0;
		uint32_t pad = 0;
		uint64_t transforms_address = 0;
		uint64_t states_address = 0;
		uint64_t parts_address = 0;
	};
	static_assert(sizeof(RTCaptureCall) == 48, "Must match RTCaptureCall in rt_capture_inc.glsl.");
	static constexpr uint32_t RT_CAPTURE_COPY_BITS = 18; // As in rt_capture_inc.glsl.
	// VkDrawIndirectCommand
	struct RTCaptureCommand {
		uint32_t vertex_count = 0;
		uint32_t instance_count = 0;
		uint32_t first_vertex = 0;
		uint32_t first_instance = 0;
	};
	// Captures drawn by one indirect call: neighbours in rt_capture_order with everything bound in common.
	struct RTCaptureBatch {
		RID pipeline;
		RID vertex_array;
		RID material_set;
		RID capture_set;
		RID dice_args; // A diced capture's own command, drawn alone.
		uint32_t dice_args_offset = 0;
		bool whole = false; // One capture of more copies than RT_CAPTURE_COPY_BITS count.
		uint32_t first = 0; // In rt_capture_calls and rt_capture_commands.
		uint32_t count = 0;
	};
	LocalVector<RTCaptureCall> rt_capture_calls;
	LocalVector<RTCaptureCommand> rt_capture_commands;
	LocalVector<RTCaptureBatch> rt_capture_batches;
	LocalVector<RID> rt_capture_reads; // The buffers the calls name.
	RID rt_capture_call_buffer;
	RID rt_capture_command_buffer;
	uint32_t rt_capture_call_capacity = 0;
	// The order captures are recorded in.
	struct RTCaptureOrder {
		uint64_t shader = 0;
		uint64_t material = 0;
		uint64_t mesh = 0;
		uint32_t request = 0;

		bool operator<(const RTCaptureOrder &p_other) const {
			if (shader != p_other.shader) {
				return shader < p_other.shader;
			}
			if (material != p_other.material) {
				return material < p_other.material;
			}
			return mesh != p_other.mesh ? mesh < p_other.mesh : request < p_other.request;
		}
	};
	LocalVector<RTCaptureOrder> rt_capture_order;
	bool _add_rt_capture(uint32_t p_element, RTCaptureRecordState &r_state);
	void _reserve_rt_capture_calls(uint32_t p_count);
	bool _rt_capture_variant_ready(const SceneShaderForwardClustered::ShaderData *p_shader);
	uint64_t _rt_capture_input_mask(SceneShaderForwardClustered::ShaderData *p_shader);
	SceneShaderForwardClustered::ShaderData::PipelineKey _rt_capture_pipeline_key(const GeometryInstanceSurfaceDataCache *p_surface_cache, RD::VertexFormatID p_vertex_format) const;
	bool _preload_rt_capture_pipeline(const GeometryInstanceSurfaceDataCache *p_surface_cache, RTVertexCapture::Mode p_mode);
	void _update_rt_capture_preloads();
	void _age_out_motion_vectors(const RenderDataRD *p_render_data);
	void _update_pt_volumetric_fog(RenderDataRD *p_render_data, RTViewportState *p_rt_state, uint32_t p_directional_light_count, uint32_t p_positional_light_count);

	/* Transparency over the denoised frame */

	// Ray Reconstruction takes the raster-lit transparent surfaces drawn into
	// its input for noise its guides do not explain, and averages small ones,
	// particles, away. Under it they are drawn into a layer of their own and
	// laid over its output.
	struct {
		TransparencyCompositeShaderRD shader;
		RID version;
		RID pipeline;
	} transparency_composite;

	/* Ray-traced GI tier (docs/ideas/raster-selective-rt-tier.md) */

	// The gather's denoise and resolve (shaders/effects/rt_gi_denoise.glsl) and its parameters.
	struct {
		RtGiDenoiseShaderRD shader;
		RID version;
		RID pipeline;
		RID params_buffer;
	} rt_gi;
	// Per render target: the last frame's camera, for the temporal reprojection, and which history pair it wrote.
	struct RTGIHistory {
		Transform3D cam_transform;
		Projection projection;
		Size2i full_size; // the buffers' (internal) size
		Size2i render_size; // the part drawn (dynamic resolution), which last frame's history is laid out by
		uint32_t block = 0;
		bool reflections = false;
		bool parity = false;
		bool valid = false;
	};
	HashMap<RID, RTGIHistory> rt_gi_history;
	static inline bool rt_gi_gathers = false; // Some target has a history: a count read back after the last one went is dropped.

	uint32_t _rt_gi_flags(RID p_environment) const;
	void _rt_gi_forget(RID p_render_target);
	void _rt_gi_ensure_gi_buffers(RenderSceneBuffersRD *p_render_buffers, bool p_clear_ambient);
	static void _rt_gi_history_read(const PackedByteArray &p_data, int64_t p_stride, const Size2i &p_blocks, int32_t p_spec_rows, int32_t p_max_frames);
	void _rt_gi_ensure_images(RenderSceneBuffersRD *p_render_buffers, const Size2i &p_block_size, int32_t p_diffuse_rows);
	void _rt_gi_denoise_and_resolve(const RenderDataRD *p_render_data, const Size2i &p_buffers, const Size2i &p_full, int32_t p_spec_rows, const Size2i &p_blocks, uint32_t p_block, uint32_t p_frame, bool p_reflections, float p_trace_cutoff);

	RID _transparency_layer_fb(RenderSceneBuffersRD *p_render_buffers, bool p_output_size = false, bool p_depth_only = false);
	void _composite_transparency(const RenderDataRD *p_render_data, bool p_particles_at_output);

protected:
	virtual void _render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) override;
	virtual void _render_buffers_debug_draw(const RenderDataRD *p_render_data) override;
	virtual void _free_rt_viewport_state(RenderSceneBuffersRD *p_render_buffers) override;
	virtual void _mesh_generate_extra_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache) override;
	virtual bool _shader_replacement_ready(RID p_shader, RID p_replaced_shader) override;
	virtual bool _shader_ready_for_mesh(RID p_shader, RID p_mesh, bool p_traced) override;
	bool _shader_hit_group_ready(RID p_shader) const;
	virtual bool _rt_gi_wanted(const RenderDataRD *p_render_data) override;
	virtual bool _render_rt_gi(RenderDataRD *p_render_data, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, const Color &p_default_bg_color) override;

public:
	virtual bool pathtracing_is_used(RID p_env, RID p_viewport) const override;
	virtual bool pathtracing_uses_raster_list() const override;
	virtual bool raytraced_gi_is_used(RID p_env, RID p_viewport) const override;
	virtual bool raytraced_gi_fits(const Ref<RenderSceneBuffers> &p_render_buffers) const override;
	virtual BitField<RSE::RenderingNotReadyReason> get_not_ready_reasons() override;

	RenderForwardClusteredPT();
	~RenderForwardClusteredPT();
};

} // namespace RendererSceneRenderImplementation
