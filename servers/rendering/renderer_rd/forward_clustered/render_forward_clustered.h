/**************************************************************************/
/*  render_forward_clustered.h                                            */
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

#include "core/templates/paged_allocator.h"
#include "servers/rendering/multi_uma_buffer.h"
#include "servers/rendering/renderer_rd/cluster_builder_rd.h"
#include "servers/rendering/renderer_rd/effects/dlss.h"
#include "servers/rendering/renderer_rd/effects/fsr2.h"
#include "servers/rendering/renderer_rd/effects/motion_vectors_store.h"
#include "servers/rendering/renderer_rd/effects/screen_space_shadows.h"
#include "servers/rendering/renderer_rd/effects/ss_effects.h"
#include "servers/rendering/renderer_rd/effects/taa.h"
#include "servers/rendering/renderer_rd/effects/visible_draws.h"
#include "servers/rendering/renderer_rd/environment/fog.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_material_hold.h"
#include "servers/rendering/renderer_rd/forward_clustered/scene_shader_forward_clustered.h"
#include "servers/rendering/renderer_rd/multimesh_cull_job_rd.h"
#include "servers/rendering/renderer_rd/page_feedback_rd.h"
#include "servers/rendering/renderer_rd/pipeline_cache_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/best_fit_normal.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/compute_raster_emit.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/depth_pyramid.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/integrate_dfg.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/multimesh_cull.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/oit_resolve.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/shadow_receiver_mask.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/software_raster.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/software_raster_emit.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/visibility_resolve_tiles.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/visibility_stats.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/geometry_page_raster.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"

#ifdef METAL_ENABLED
#include "servers/rendering/renderer_rd/effects/metal_fx.h"
#endif

#define RB_SCOPE_FORWARD_CLUSTERED SNAME("forward_clustered")

#define RB_TEX_SPECULAR SNAME("specular")
#define RB_TEX_SPECULAR_MSAA SNAME("specular_msaa")
#define RB_TEX_NORMAL_ROUGHNESS SNAME("normal_roughness")
#define RB_TEX_NORMAL_ROUGHNESS_MSAA SNAME("normal_roughness_msaa")
#define RB_TEX_VOXEL_GI SNAME("voxel_gi")
#define RB_TEX_VOXEL_GI_MSAA SNAME("voxel_gi_msaa")
#define RB_TEX_OIT_ACCUM SNAME("oit_accum")
#define RB_TEX_OIT_REVEAL SNAME("oit_reveal")
namespace RendererSceneRenderImplementation {

class RenderForwardClustered : public RendererSceneRenderRD {
	friend SceneShaderForwardClustered;
	friend SceneShaderRaytracing;
	friend class RenderRaytracing;
	friend class RTDisplacementDicer;
	friend class RTTlasBuilder;

protected:
	// Push constant assembly word (scene shaders' draw_call.assembly, MeshStorage::multimesh_get_assembly_word()).
	static constexpr uint32_t ASSEMBLY_PART_COUNT_MASK = RendererRD::MeshStorage::ASSEMBLY_PART_COUNT_MASK;
	// PushConstant::assembly_band_base of a MultiMesh copy's dice mesh draw (as in scene_forward_clustered_inc.glsl).
	static constexpr uint32_t ASSEMBLY_BAND_BASE_DICED = 0xFFFFFFFF;
	static constexpr uint32_t ASSEMBLY_SINGLE_OWNER = RendererRD::MeshStorage::ASSEMBLY_SINGLE_OWNER;
	static constexpr uint32_t ASSEMBLY_THIN_SHIFT = RendererRD::MeshStorage::ASSEMBLY_THIN_SHIFT;
	// A multi-view job's most views (Job.views, _mm_cull_job_views_add()).
	static constexpr uint32_t MM_CULL_MAX_JOB_VIEWS = 4;

	static _FORCE_INLINE_ uint32_t assembly_thin_parts(uint32_t p_assembly, uint32_t p_lod, uint32_t p_whole_levels) {
		return RendererRD::MeshStorage::assembly_thin_parts(p_assembly, p_lod, p_whole_levels);
	}

	enum {
		SCENE_UNIFORM_SET = 0,
		RENDER_PASS_UNIFORM_SET = 1,
		TRANSFORMS_UNIFORM_SET = 2,
		MATERIAL_UNIFORM_SET = 3,
		RT_CAPTURE_UNIFORM_SET = 4, // Path tracer vertex capture params and output, see rt_capture_inc.glsl.
	};

	enum {
		SDFGI_MAX_CASCADES = 8,
		MAX_VOXEL_GI_INSTANCESS = 8,
		MAX_LIGHTMAPS = 8,
		MAX_VOXEL_GI_INSTANCESS_PER_INSTANCE = 2,
		INSTANCE_DATA_BUFFER_MIN_SIZE = 4096
	};

	enum RenderListType {
		RENDER_LIST_OPAQUE, //used for opaque objects
		RENDER_LIST_MOTION, //used for opaque objects with motion
		RENDER_LIST_ALPHA, //used for transparent objects
		RENDER_LIST_SECONDARY, //used for shadows and other objects
		RENDER_LIST_OIT, //used for weighted-blended OIT transparents (unsorted)
		RENDER_LIST_MAX
	};

	/* Scene Shader */

	SceneShaderForwardClustered scene_shader;
	PageFeedbackRD page_feedback; // PAGE_FEEDBACK requests (virtual textures), set 1 binding 47

public:
	virtual bool supports_cached_shadows() const override { return RD::get_singleton()->has_feature(RD::SUPPORTS_PARTIAL_DEPTH_COPIES); }
	virtual bool supports_kept_cascade_movers() const override { return true; }
	virtual bool supports_multimesh_record_ranges(uint32_t p_view_count = 1) const override;
	virtual bool is_vrs_supported() const override { return RendererSceneRenderRD::is_vrs_supported() && !RD::get_singleton()->vrs_needs_subsampled_images(); } // Draws into ordinary images only.
	virtual bool shadow_receiver_masks_used(const Ref<RenderSceneBuffers> &p_render_buffers) const override;
	virtual void set_shadow_record_eye(const Vector3 &p_eye) override { mm_cull.shadow_record_eye = p_eye; }

	/* Framebuffer */

	class RenderBufferDataForwardClustered : public RenderBufferCustomDataRD {
		GDCLASS(RenderBufferDataForwardClustered, RenderBufferCustomDataRD)

	private:
		RenderSceneBuffersRD *render_buffers = nullptr;
		RendererRD::FSR2Context *fsr2_context = nullptr;
		RendererRD::DLSSContext *dlss_context = nullptr;
#ifdef METAL_MFXTEMPORAL_ENABLED
		RendererRD::MFXTemporalContext *mfx_temporal_context = nullptr;
#endif

	public:
		ClusterBuilderRD *cluster_builder = nullptr;
		uint32_t visibility_resolve_pass_key = 0; // _visibility_resolve_pass_key() of the last frame's colour pass
		bool visibility_resolve_area_light = false; // whether that pass's cluster held an area light

		struct SSEffectsData {
			Projection ssil_last_frame_projections[RendererSceneRender::MAX_RENDER_VIEWS];
			Transform3D ssil_last_frame_transform;

			Projection ssr_last_frame_projections[RendererSceneRender::MAX_RENDER_VIEWS];
			Transform3D ssr_last_frame_transform;

			RendererRD::SSEffects::SSILRenderBuffers ssil;
			RendererRD::SSEffects::SSAORenderBuffers ssao;
			RendererRD::SSEffects::SSRRenderBuffers ssr;
		} ss_effects_data;

		enum DepthFrameBufferType {
			DEPTH_FB,
			DEPTH_FB_ROUGHNESS,
			DEPTH_FB_ROUGHNESS_VOXELGI,
			DEPTH_FB_ROUGHNESS_VISIBILITY, // + triangle IDs (docs/ideas/visibility-buffer.md)
			// The same with the velocity buffer last (step 3h: moving surfaces' prepass draws write motion vectors).
			DEPTH_FB_VISIBILITY, // triangle IDs and no normals
			DEPTH_FB_MOTION,
			DEPTH_FB_ROUGHNESS_MOTION,
			DEPTH_FB_ROUGHNESS_VISIBILITY_MOTION,
			DEPTH_FB_VISIBILITY_MOTION,
		};

		RID render_sdfgi_uniform_set;
		// Screen-space sun shadows written this frame (RenderForwardClustered::_pre_opaque_render): the frame number, else 0.
		uint64_t screen_space_shadows_frame = 0;
		// Path tracing: whether the view is drawn raster until its materials' hit shaders are linked.
		RTMaterialHold rt_material_hold;
		bool thin_casters_taken = false; // This render's mask of them ("thin_casters") is written.

		void ensure_specular();
		bool has_specular() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR); }
		RID get_specular() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR); }
		RID get_specular(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR, p_layer, 0); }
		RID get_specular_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_SPECULAR_MSAA, p_layer, 0); }

		void ensure_normal_roughness_texture();
		bool has_normal_roughness() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS); }
		RID get_normal_roughness() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS); }
		RID get_normal_roughness(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS, p_layer, 0); }
		RID get_normal_roughness_msaa() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS_MSAA); }
		RID get_normal_roughness_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_NORMAL_ROUGHNESS_MSAA, p_layer, 0); }

		void ensure_oit();
		bool has_oit() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_ACCUM); }
		RID get_oit_accum() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_ACCUM); }
		RID get_oit_reveal() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_OIT_REVEAL); }
		RID get_oit_fb();

		void ensure_voxelgi();
		bool has_voxelgi() const { return render_buffers->has_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI); }
		RID get_voxelgi() const { return render_buffers->get_texture(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI); }
		RID get_voxelgi(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI, p_layer, 0); }
		RID get_voxelgi_msaa(uint32_t p_layer) { return render_buffers->get_texture_slice(RB_SCOPE_FORWARD_CLUSTERED, RB_TEX_VOXEL_GI_MSAA, p_layer, 0); }

		void ensure_fsr2(RendererRD::FSR2Effect *effect);
		RendererRD::FSR2Context *get_fsr2_context() const { return fsr2_context; }

		void ensure_dlss(RendererRD::DLSSEffect *effect);
		RendererRD::DLSSContext *get_dlss_context() const { return dlss_context; }

#ifdef METAL_MFXTEMPORAL_ENABLED
		bool ensure_mfx_temporal(RendererRD::MFXTemporalEffect *p_effect);
		RendererRD::MFXTemporalContext *get_mfx_temporal_context() const { return mfx_temporal_context; }
#endif

		RID get_color_only_fb();
		RID get_color_pass_fb(uint32_t p_color_pass_flags);
		RID get_depth_fb(DepthFrameBufferType p_type = DEPTH_FB);
		RID get_specular_only_fb();
		RID get_velocity_only_fb();

		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override;
		virtual void free_data() override;

		static RD::DataFormat get_specular_format();
		static uint32_t get_specular_usage_bits(bool p_resolve, bool p_msaa, bool p_storage);
		static RD::DataFormat get_normal_roughness_format();
		static uint32_t get_normal_roughness_usage_bits(bool p_resolve, bool p_msaa, bool p_storage);
		static RD::DataFormat get_voxelgi_format();
		static uint32_t get_voxelgi_usage_bits(bool p_resolve, bool p_msaa, bool p_storage);
	};

protected:
	virtual void setup_render_buffer_data(Ref<RenderSceneBuffersRD> p_render_buffers) override;

	RID render_base_uniform_set;
	// render_base_uniform_set for depth-only passes: the light, probe and decal buffers this frame's light update
	// rewrites are placeholders there (depth variants never read them), and the directional lights come from
	// LightStorage's depth pass copy. A pass that reads a buffer before its update in the same frame is ordered before
	// that update, and so before everything the update feeds (the volumetric fog): this set frees the depth pre-pass
	// to run beside async work (async-lighting.md).
	RID render_base_uniform_set_depth;

	uint64_t lightmap_texture_array_version = 0xFFFFFFFF;

	RID volume_shadow_texture_bound; // the volume shadow texture render_base_uniform_set holds
	RID lamp_smoke_shadows_bound;
	RID smoke_shadow_bound[2]; // the smoke shadow textures render_base_uniform_set holds
	RID gas_glow_texture_bound; // the gas glow texture render_base_uniform_set holds
	// The clouds' sky visibility (the weather_cloud_sky_map and weather_cloud_sky_rect shader globals, set 0 bindings
	// 25 and 26): the surfaces' sky light dims under thick cloud. White and off without them.
	RID cloud_sky_texture_bound;

	void _update_render_base_uniform_set();
	RID _setup_sdfgi_render_pass_uniform_set(RID p_albedo_texture, RID p_emission_texture, RID p_emission_aniso_texture, RID p_geom_facing_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index);
	RID _setup_render_pass_uniform_set(RenderListType p_render_list, const RenderDataRD *p_render_data, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, bool p_use_directional_shadow_atlas = false, bool p_visibility_resolve = false, bool p_writes_normal_roughness = false);

	struct RenderListParameters;
	struct GeometryInstanceSurfaceDataCache;

	struct BestFitNormal {
		BestFitNormalShaderRD shader;
		RID shader_version;
		RID pipeline;
		RID texture;
	} best_fit_normal;

	struct IntegrateDFG {
		IntegrateDfgShaderRD shader;
		RID shader_version;
		RID pipeline;
		RID texture;
	} dfg_lut;

	struct LTC {
		RID lut1_texture;
		RID lut2_texture;
	} ltc;

	// Fullscreen weighted-blended OIT composite onto the color buffer.
	struct OITResolve {
		OitResolveShaderRD shader;
		RID shader_version;
		PipelineCacheRD pipeline;
	} oit_resolve;

	void _composite_oit(Ref<RenderBufferDataForwardClustered> p_rb_data);

	// Mesh shading occlusion (docs/ideas/raster-mesh-shader-clusters.md, step 5) against the camera's depth pyramid
	// (DepthPyramid, built by _depth_pyramid_update() and shared with the GPU-driven culling): the colour pass's task
	// stage skips meshlets behind it.
	struct MeshHiZ {
		RID texture; // The pyramid of this frame's prepass, set for the opaque colour and motion passes, else null.
		bool want_pyramid = false; // This frame's prepass needs the pyramid even with GPU-driven occlusion off.

		// Two-phase occlusion of the camera's depth prepass (Nanite, Granite): phase 1 tests meshlets against last
		// frame's pyramid and lists those it skips; the pyramid is rebuilt from that depth, and phase 2 re-tests the
		// listed meshlets against it and draws the ones in view (indirect, one record per draw).
		int phase = 0; // 1 or 2 while the camera's prepass records, else 0.
		RID prev_texture; // Last frame's pyramid, bound for phase 1 (the same texture, rebuilt for phase 2).
		RID recheck_list; // uvec2 (instance offset, meshlet) per skipped meshlet.
		RID recheck_args; // 4 words per draw: mesh task group counts x, y, z, then the listed meshlet count. One more record: page clusters tested and hidden (count_pages).
		bool count_pages = false; // This frame's colour pass counts them, for the benches' PERF_FEATURES line.
		uint32_t list_capacity = 0;
		uint32_t slot_capacity = 0;
		uint32_t list_used = 0;
		uint32_t slots_used = 0;
		uint32_t list_wanted = 0; // Grown into at the next prepass when a frame ran out.
		uint32_t slots_wanted = 0;
		LocalVector<uint32_t> element_slot; // Per render list element: its draw's record, or UINT32_MAX.
		LocalVector<uint32_t> element_offset; // Its first list entry.
	} mesh_hiz;

	void _mesh_hiz_reserve(uint32_t p_entries, uint32_t p_draws);

	enum PassMode {
		PASS_MODE_COLOR,
		PASS_MODE_SHADOW,
		PASS_MODE_SHADOW_DP,
		PASS_MODE_DEPTH,
		PASS_MODE_DEPTH_NORMAL_ROUGHNESS,
		PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI,
		PASS_MODE_DEPTH_MATERIAL,
		PASS_MODE_SDF,
		PASS_MODE_MAX
	};

	enum ColorPassFlags {
		COLOR_PASS_FLAG_TRANSPARENT = 1 << 0,
		COLOR_PASS_FLAG_SEPARATE_SPECULAR = 1 << 1,
		COLOR_PASS_FLAG_MULTIVIEW = 1 << 2,
		COLOR_PASS_FLAG_MOTION_VECTORS = 1 << 3,
		COLOR_PASS_FLAG_OIT = 1 << 4,
		// The path tracer's transparency layer (with TRANSPARENT only).
		COLOR_PASS_FLAG_TRANSPARENCY_LAYER = 1 << 5,
	};

	struct RenderElementInfo;

	struct RenderListParameters {
		GeometryInstanceSurfaceDataCache **elements = nullptr;
		RenderElementInfo *element_info = nullptr;
		int element_count = 0;
		bool reverse_cull = false;
		PassMode pass_mode = PASS_MODE_COLOR;
		uint32_t color_pass_flags = 0;
		bool no_gi = false;
		uint32_t view_count = 1;
		RID render_pass_uniform_set;
		bool force_wireframe = false;
		Vector2 uv_offset;
		float lod_distance_multiplier = 0.0;
		float screen_mesh_lod_threshold = 0.0;
		RD::FramebufferFormatID framebuffer_format = 0;
		uint32_t element_offset = 0;
		// -1 draws every element; 0 only those that aren't particles, 1 only particles.
		int8_t particles_filter = -1;
		// -1 draws every element; 0 only those that don't multiply (blend_mul), 1 only those.
		int8_t multiply_filter = -1;
		// -1 draws every element; 0 only those not drawn with motion vectors in the prepass, 1 only those (step 3h).
		int8_t prepass_motion_filter = -1;
		// -1 draws every element; 0 only those that don't write their motion vectors in the colour pass, 1 only those.
		int8_t color_motion_filter = -1;
		// Only surfaces whose material reads the screen (the two-layer refraction's peel passes, where every other
		// surface discards each fragment).
		bool screen_readers_only = false;
		// Per element, where its draw's arguments lie in visible_args: empty when no pixel sees it. 0: drawn directly.
		// (_request_visible_screen_readers(); null: every element is.)
		const uint32_t *visible_args_offsets = nullptr;
		RID visible_args;
		// A small reflection probe face: the depth prepass draws only the surfaces with depth_first, the others test and
		// write depth in the opaque pass.
		bool depth_first_only = false;
		bool own_depth = false;
		// The camera's normals and roughness after its depth: the pass tests that depth for equality and writes none, so a
		// material runs only for the pixels that show (rendering/forward_clustered/normals_after_depth).
		bool after_depth = false;
		bool use_directional_soft_shadow = false;
		SceneShaderForwardClustered::ShaderSpecialization base_specialization = {};
		bool use_material_feedback = false;
		// Visibility resolve (docs/ideas/visibility-buffer.md, phase 2): per element, its resolve key (0: drawn here). Keyed
		// elements are left out of the colour pass and resolved after it, in the same draw list.
		const uint32_t *visibility_resolve_keys = nullptr;
		RID visibility_resolve_uniform_set; // the render pass set with the IDs and the element table
		// The camera's normal-roughness prepass: each element's specialization, for the software rasterizer's
		// normal-roughness resolve (visibility_resolve.prepass_specialization).
		SceneShaderForwardClustered::ShaderSpecialization *prepass_specialization_out = nullptr;
		// The colour pass of the camera's list draws the surfaces that share their pixels between two materials in three
		// rounds of their own after the others (_render_list_with_draw_list()); elsewhere their own material draws them.
		bool split_colors = false;
		SceneShaderForwardClustered::ShaderData::ColorSplit color_split = SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE;

		// Shadow passes, the camera's prepass: the elements the compute rasterizer drew (render_compute_raster.cpp), left out of the list, and
		// its pass, laid over what the list drew. Null and -1: none.
		bool perf_counted = false; // The camera's depth pass of the render PERF_FEATURES stands for.
		const uint8_t *compute_raster_drawn = nullptr;
		int compute_raster_pass = -1;

		RenderListParameters(GeometryInstanceSurfaceDataCache **p_elements, RenderElementInfo *p_element_info, int p_element_count, bool p_reverse_cull, PassMode p_pass_mode, uint32_t p_color_pass_flags, bool p_no_gi, bool p_use_directional_soft_shadows, RID p_render_pass_uniform_set, bool p_force_wireframe = false, const Vector2 &p_uv_offset = Vector2(), float p_lod_distance_multiplier = 0.0, float p_screen_mesh_lod_threshold = 0.0, uint32_t p_view_count = 1, uint32_t p_element_offset = 0, SceneShaderForwardClustered::ShaderSpecialization p_base_specialization = {}, bool p_use_material_feedback = false) {
			elements = p_elements;
			element_info = p_element_info;
			element_count = p_element_count;
			reverse_cull = p_reverse_cull;
			pass_mode = p_pass_mode;
			color_pass_flags = p_color_pass_flags;
			no_gi = p_no_gi;
			view_count = p_view_count;
			render_pass_uniform_set = p_render_pass_uniform_set;
			force_wireframe = p_force_wireframe;
			uv_offset = p_uv_offset;
			lod_distance_multiplier = p_lod_distance_multiplier;
			screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
			element_offset = p_element_offset;
			use_directional_soft_shadow = p_use_directional_soft_shadows;
			base_specialization = p_base_specialization;
			use_material_feedback = p_use_material_feedback;
		}
	};

	struct LightmapData {
		float normal_xform[12];
		float texture_size[2];
		float exposure_normalization;
		uint32_t flags;
	};

	struct LightmapCaptureData {
		float sh[9 * 4];
	};

	// When changing any of these enums, remember to change the corresponding enums in the shader files as well.
	enum {
		// Single-pass cascades: the instance's cascade (bits 0-1); a culled MultiMesh's records' cascades in its list
		// (bit 2, MULTIMESH_INDIRECT's: those are never culled, so they have no list. Not a trail bit: an animated
		// MultiMesh holds its bones' count there).
		INSTANCE_DATA_FLAGS_SHADOW_VIEW_SHIFT = 0,
		INSTANCE_DATA_FLAG_SHADOW_VIEW_FROM_CULL = 1 << 2,
		// A lone mesh's cluster draws carry their first triangle as their first instance (INSTANCE_FLAGS_CLUSTER_TRIANGLE_BASE).
		INSTANCE_DATA_FLAG_CLUSTER_TRIANGLE_BASE = 1 << 17,
		// A raster dice mesh's draw (DISPLACEMENT_SPACING from the scene's dice spacing). Lone meshes only: particles and
		// animated MultiMeshes hold their trail's and bones' count in these bits, so the shader reads it on neither.
		INSTANCE_DATA_FLAG_DICED = 1 << 18, // 17: CLUSTER_TRIANGLE_BASE (PR 564)
		INSTANCE_DATA_FLAG_MULTIMESH_INDIRECT = 1 << 2,
		INSTANCE_DATA_FLAGS_DYNAMIC = 1 << 3,
		INSTANCE_DATA_FLAGS_NON_UNIFORM_SCALE = 1 << 4,
		INSTANCE_DATA_FLAG_USE_GI_BUFFERS = 1 << 5,
		INSTANCE_DATA_FLAG_USE_SDFGI = 1 << 6,
		INSTANCE_DATA_FLAG_USE_LIGHTMAP_CAPTURE = 1 << 7,
		INSTANCE_DATA_FLAG_USE_LIGHTMAP = 1 << 8,
		INSTANCE_DATA_FLAG_USE_SH_LIGHTMAP = 1 << 9,
		INSTANCE_DATA_FLAG_USE_VOXEL_GI = 1 << 10,
		INSTANCE_DATA_FLAG_PARTICLES = 1 << 11,
		INSTANCE_DATA_FLAG_MULTIMESH = 1 << 12,
		INSTANCE_DATA_FLAG_MULTIMESH_FORMAT_2D = 1 << 13,
		INSTANCE_DATA_FLAG_MULTIMESH_HAS_COLOR = 1 << 14,
		INSTANCE_DATA_FLAG_MULTIMESH_HAS_CUSTOM_DATA = 1 << 15,
		INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_SHIFT = 16,
		INSTANCE_DATA_FLAGS_PARTICLE_TRAIL_MASK = 0xFF,
		INSTANCE_DATA_FLAGS_FADE_SHIFT = 24,
		INSTANCE_DATA_FLAGS_FADE_MASK = 0xFFUL << INSTANCE_DATA_FLAGS_FADE_SHIFT
	};

	struct SceneState {
		// Opaque and motion colour passes after a depth prepass with rendering/gpu_driven/color_pass_skip_cutout: the
		// prepass cut their alpha-tested and crossfading pixels already (ShaderSpecialization::color_after_prepass).
		bool color_after_prepass = false;
		// Motion vectors written by the prepass (rendering/gpu_driven/prepass_motion_vectors, step 3h): moving surfaces
		// draw in the opaque colour pass, and there is no motion pass.
		bool prepass_motion = false;
		// Those of MultiMeshes whose vertex() moves them write their motion vectors in the opaque colour pass instead
		// (rendering/gpu_driven/color_pass_motion_vectors, step 3i), once the prepass has told which records show.
		bool color_motion = false;
		uint32_t paged_surfaces = 0; // The camera's opaque list: drawn from streamed pages.
		uint32_t cutout_surfaces = 0; // The camera's opaque list: their shader cuts pixels out.
		uint32_t cutout_surfaces_tested = 0; // Of those, tested in the colour pass whatever the prepass did: soft edges (prepass_cut_done()).
		uint32_t motion_surfaces[2] = {}; // Written by the prepass, by the colour pass.
		// This struct is loaded into Set 1 - Binding 1, populated at start of rendering a frame, must match with shader code
		struct UBO {
			uint32_t cluster_shift;
			uint32_t cluster_width;
			uint32_t cluster_type_size;
			uint32_t max_cluster_element_count_div_32;

			uint32_t ss_effects_flags;
			float ssao_light_affect;
			float ssao_ao_affect;
			// Scales gl_FragCoord to the cluster grid's pixels (the screen size): 1, except for a
			// pass drawn at another size than the frame it shares the clusters with.
			float frag_coord_scale;

			float sdf_to_bounds[16];

			int32_t sdf_offset[3];
			uint32_t pad2;

			int32_t sdf_size[3];
			uint32_t gi_upscale_for_msaa;

			uint32_t volumetric_fog_enabled;
			float volumetric_fog_inv_length;
			float volumetric_fog_detail_spread;
			uint32_t volumetric_fog_pad;

			uint32_t pt_light_cache_enabled;
			float pt_light_cache_near;
			float pt_light_cache_inv_log;
			float pt_particle_anisotropy;
		};

		// Push constant of the mesh shading variant (scene_forward_clustered_inc.glsl, USE_MESH_SHADING).
		struct MeshPushConstant {
			uint32_t base_index;
			uint32_t uv_offset;
			uint32_t multimesh_motion_vectors_current_offset;
			uint32_t multimesh_motion_vectors_previous_offset;
			// As PushConstant's (draw_call.assembly...); then std430 aligns the uvec2 meshlet_address to 8 bytes.
			uint32_t assembly;
			uint32_t assembly_band_base;
			uint32_t assembly_band_parts;
			uint32_t assembly_pad;
			uint32_t meshlet_address[2];
			uint32_t meshlet_first;
			uint32_t meshlet_count;
			uint32_t mesh_flags;
			uint32_t mesh_recheck_offset; // Two-phase prepass: the draw's first list entry and its record.
			uint32_t mesh_recheck_slot;
			uint32_t mesh_instance_count; // Task lanes walk meshlet_count x mesh_instance_count, meshlet fastest.
			float mesh_cull_margin; // Model-space reach of the vertex code past the rest pose: grows every meshlet sphere.
			uint32_t mesh_pad[3];
		};
		// scene_forward_clustered_inc.glsl DrawCall with USE_MESH_SHADING (no UBERSHADER): 7 uints, the uvec2 at 32, 10 words.
		static_assert(sizeof(MeshPushConstant) == 80, "MeshPushConstant must match the mesh shading DrawCall push constant");

		struct PushConstantUbershader {
			SceneShaderForwardClustered::ShaderSpecialization specialization;
			SceneShaderForwardClustered::UbershaderConstants constants;
		};

		struct PushConstant {
			uint32_t base_index; //
			uint32_t uv_offset; //packed
			uint32_t multimesh_motion_vectors_current_offset;
			uint32_t multimesh_motion_vectors_previous_offset;
			uint32_t assembly; // Mesh parts (scene shaders' draw_call.assembly; MeshStorage::multimesh_get_assembly_word()).
			// A mesh part under records: the draw's first record slot (its LOD band's list start, band x the job's count)
			// and the part records each record draws there (assembly_thin_parts()).
			uint32_t assembly_band_base;
			uint32_t assembly_band_parts;
			PushConstantUbershader ubershader;
		};

		struct InstanceData {
			float transform[12];
			float compressed_aabb_position[4];
			float compressed_aabb_size[3];
			uint32_t material_feedback_index;
			float uv_scale[4];
			uint32_t flags;
			uint32_t instance_uniforms_ofs; //base offset in global buffer for instance variables
			uint32_t gi_offset; //GI information when using lightmapping (VCT or lightmap index)
			uint32_t layer_mask;
			float prev_transform[12];
			float lightmap_uv_scale[4];
#ifdef REAL_T_IS_DOUBLE
			float model_precision[4];
			float prev_model_precision[4];
#endif

			// These setters allow us to copy the data over with operation when using floats.
			inline void set_lightmap_uv_scale(const Rect2 &p_rect) {
#ifdef REAL_T_IS_DOUBLE
				lightmap_uv_scale[0] = p_rect.position.x;
				lightmap_uv_scale[1] = p_rect.position.y;
				lightmap_uv_scale[2] = p_rect.size.x;
				lightmap_uv_scale[3] = p_rect.size.y;
#else
				Rect2 *rect = reinterpret_cast<Rect2 *>(lightmap_uv_scale);
				*rect = p_rect;
#endif
			}

			inline void set_compressed_aabb(const AABB &p_aabb) {
#ifdef REAL_T_IS_DOUBLE
				compressed_aabb_position[0] = p_aabb.position.x;
				compressed_aabb_position[1] = p_aabb.position.y;
				compressed_aabb_position[2] = p_aabb.position.z;

				compressed_aabb_size[0] = p_aabb.size.x;
				compressed_aabb_size[1] = p_aabb.size.y;
				compressed_aabb_size[2] = p_aabb.size.z;
#else
				Vector3 *compressed_aabb_position_vec3 = reinterpret_cast<Vector3 *>(compressed_aabb_position);
				Vector3 *compressed_aabb_size_vec3 = reinterpret_cast<Vector3 *>(compressed_aabb_size);
				*compressed_aabb_position_vec3 = p_aabb.position;
				*compressed_aabb_size_vec3 = p_aabb.size;
#endif
			}

			inline void set_uv_scale(const Vector4 &p_uv_scale) {
#ifdef REAL_T_IS_DOUBLE
				uv_scale[0] = p_uv_scale.x;
				uv_scale[1] = p_uv_scale.y;
				uv_scale[2] = p_uv_scale.z;
				uv_scale[3] = p_uv_scale.w;
#else
				Vector4 *uv_scale_vec4 = reinterpret_cast<Vector4 *>(uv_scale);
				*uv_scale_vec4 = p_uv_scale;
#endif
			}
		};

		static_assert(std::is_trivially_destructible_v<InstanceData>);
		static_assert(std::is_trivially_constructible_v<InstanceData>);

		UBO ubo;

		LocalVector<RID> uniform_buffers;
		LocalVector<RID> implementation_uniform_buffers;
		uint32_t used_uniform_buffer_count = 0;

		LightmapData lightmaps[MAX_LIGHTMAPS];
		RID lightmap_ids[MAX_LIGHTMAPS];
		bool lightmap_has_sh[MAX_LIGHTMAPS];
		uint32_t lightmaps_used = 0;
		uint32_t max_lightmaps;
		RID lightmap_buffer;

		MultiUmaBuffer<1u> instance_buffer[RENDER_LIST_MAX] = { MultiUmaBuffer<1u>("RENDER_LIST_OPAQUE"), MultiUmaBuffer<1u>("RENDER_LIST_MOTION"), MultiUmaBuffer<1u>("RENDER_LIST_ALPHA"), MultiUmaBuffer<1u>("RENDER_LIST_SECONDARY"), MultiUmaBuffer<1u>("RENDER_LIST_OIT") };
		InstanceData *curr_gpu_ptr[RENDER_LIST_MAX] = {};
		// What _fill_instance_data() wrote to the secondary list (the only one filled in parts: the shadow passes, appended
		// one after another) since its last fill from 0. When a later append has to map a new
		// buffer (it grew, or the ring moved on), the elements before it are copied back from here rather than filled
		// again: a fill depends on the view it ran for (its MultiMesh cull jobs and their draw commands), so a refill under
		// a later view would cull an earlier view's elements with the wrong one and leave their element infos out of step
		// with instance data the single-pass cascades kept.
		LocalVector<InstanceData> secondary_mirror;

		// True when this render can do the WBOIT MRT pass (no MSAA, single view, has buffers).
		bool oit_pass_available = false;

		LightmapCaptureData *lightmap_captures = nullptr;
		uint32_t max_lightmap_captures;
		RID lightmap_capture_buffer;

		RID voxelgi_ids[MAX_VOXEL_GI_INSTANCESS];
		uint32_t voxelgis_used = 0;

		bool used_screen_texture = false;
		bool used_normal_texture = false;
		bool used_depth_texture = false;
		bool used_sss = false;
		bool used_lightmap = false;
		bool used_opaque_stencil = false;
		bool used_depth_first = false; // The opaque list holds a surface with GeometryInstanceSurfaceDataCache::depth_first.
		bool used_stencil = false; // by any surface in the camera's lists
		bool used_thin_casters = false; // an opaque surface of render_mode thin_shadow_caster
		uint32_t color_splits = 0; // surfaces in the opaque list that share their pixels between two materials
		uint32_t color_offers = 0; // Surfaces with a colour material, ready or not.
		uint32_t color_wholes = 0; // those that instance_geometry_set_color_material()'s draws whole

		struct ShadowPass {
			uint32_t element_from;
			uint32_t element_count;
			PassMode pass_mode;

			RID rp_uniform_set;
			float lod_distance_multiplier;
			float screen_mesh_lod_threshold;

			RID framebuffer;
			Rect2i rect;
			bool clear_depth;
			bool flip_cull;

			uint32_t uniform_buffer_index;

			// A cached shadow's still part, copied into the target before what moves is drawn.
			RID copy_from;
			RID copy_to;
			Vector3 copy_to_pos;
			Vector3 copy_size;
			uint32_t copy_layer = 0;
			uint32_t copy_from_layer = 0;
			Vector3 copy_from_pos;
			// Only the copy: a cached cascade's layer scrolled into the other one before its pages are drawn.
			bool copy_only = false;
			// Single-pass cascades: the ShadowViews buffer (shadow_views_buffers) this pass draws with, -1: none.
			int shadow_views = -1;
			// World units a texel of an orthographic pass (single-pass cascades: the finest), 0: a lamp's.
			float texel = 0.0f;
			bool shadow_records = false; // Single-pass lamps: and the records buffer (shadow_records_buffers) of that index.
			bool near_casters = false; // Some lie before a lamp's near plane: RenderGeometryInstanceBase::shadow_view_has_near_casters().
			// Grouped shadow copies (group_shadow_cache_copies): a lone copy into the atlas goes with the other atlas copies,
			// and a pass drawn over such copies (single-pass cascades) after them.
			bool copy_to_atlas = false;
			bool after_copies = false;
			bool movers = false; // What goes places over a kept cascade, and the copies it needs: after everything else, in order.
		};

		LocalVector<ShadowPass> shadow_passes;
		// Single-pass cascades (docs/ideas/shadow-caching.md): per merged pass this frame, its cascades' clip rects
		// and scene data; a one-cascade stand-in for every other pass.
		LocalVector<RID> shadow_views_buffers;
		uint32_t shadow_views_used = 0;
		struct ShadowRecords {
			RID buffer;
			uint32_t capacity = 0;
		};
		LocalVector<ShadowRecords> shadow_records_buffers;
		RID shadow_views_dummy;

		void grow_instance_buffer(RenderListType p_render_list, uint32_t p_req_element_count, bool p_append);
	} scene_state;

	static RenderForwardClustered *singleton;

	bool early_variant_groups = true;
	bool preserve_front_facing_when_mirrored = false; // rendering/shading/overrides/preserve_front_facing_when_mirrored, read on startup.
	// Set by the path-traced render around its transparent passes (#72): they read the
	// trace's light cache in place of the raster lights and ambient.
	struct PTLightCache {
		bool enabled = false;
		float z_near = 0.5;
		float z_far = 150.0;
		float particle_anisotropy = 0.75;
		RID irradiance;
		RID direction;
	} pt_light_cache;
	// Two-layer refraction: the front screen-reading surfaces' depth, bound at set 1 binding 39 while the
	// second-layer pass draws (RID(): a black default).
	RID peel_depth_bound;
	RID peel_depth_second_bound; // the second layer's depth, set 1 binding 41, for the transparent pass
	RID peel_front_shade_bound; // the front layer as shaded, set 1 binding 56, for the transparent pass to reuse
	RID peel_screen_bound; // the screen copy with the second layer, set 1 binding 40 (RID(): the plain screen copy)
	bool peel_front_pass = false; // the front-depth pass draws with each surface's own material

	// Two-layer refraction (depth peeling): draws the screen-reading surfaces behind the front ones into the scene
	// and into a second screen copy beside the opaque one, so the transparent pass's refraction (water, glass) shows them.
	void _render_peel_depth(RenderListParameters *p_params, RID p_framebuffer, RID p_opaque_depth, const Size2i &p_size, const Rect2i &p_region);
	// The alpha list's surfaces that read the screen (water, refracting glass) are drawn up to five times a view, water with
	// a costly vertex() each time: the ones the opaque scene hides whole are left out (RendererRD::VisibleDraws). One
	// offset per element of the list, empty when nothing was asked.
	LocalVector<uint32_t> visible_screen_readers;
	bool _has_refraction_layers() const;
	bool _request_visible_screen_readers();
	void _draw_visible_screen_readers(RenderListParameters &r_params) const;
	void _render_refraction_second_layer(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_rb, const Ref<RenderBufferDataForwardClustered> &p_rb_data, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_color_pass_flags, bool p_reverse_cull, const SceneShaderForwardClustered::ShaderSpecialization &p_base_specialization, bool p_no_fog, const Size2i &p_screen_size, const Color &p_default_bg_color, float p_frag_coord_scale = 1.0f);
	uint32_t _setup_environment(const RenderDataRD *p_render_data, bool p_no_fog, const Size2i &p_screen_size, const Size2 &p_viewport_size, const Color &p_default_bg_color, bool p_opaque_render_buffers = false, bool p_apply_alpha_multiplier = false, bool p_pancake_shadows = false, float p_frag_coord_scale = 1.0f);
	void _setup_voxelgis(const PagedArray<RID> &p_voxelgis);
	void _setup_lightmaps(const RenderDataRD *p_render_data, const PagedArray<RID> &p_lightmaps, const Transform3D &p_cam_transform);
	static uint32_t _count_directional_lights(const RenderDataRD *p_render_data);

	struct RenderElementInfo {
		enum { MAX_REPEATS = (1 << 20) - 1 };
		union {
			struct {
				uint32_t lod_index : 8;
				uint32_t uses_softshadow : 1;
				uint32_t uses_projector : 1;
				uint32_t uses_forward_gi : 1;
				uint32_t uses_lightmap : 1;
				uint32_t cull_bands : 4; // LOD bands of a culled MultiMesh draw: one indirect draw per LOD, lod_index the first
				uint32_t cluster_bands : 4; // of those (or of a lone mesh's 1), how many from the first draw by clusters
				uint32_t resolve_bits : 5; // a MultiMesh the visibility resolve shades: the bits its IDs give the triangle, 0: drawn
				uint32_t joined_levels : 1; // the culled draw's commands name their levels in the surface's joined index array
				uint32_t resolve_request : 1; // it could, once a worker has made its pipeline: drawn, and its draw asks for that
			};
			uint32_t value;
		};
		uint32_t repeat;
		uint32_t cull_command; // 1 + the culled indirect draw command (MultiMeshCull), 0: drawn directly.
		uint32_t cull_band_levels; // the levels of the bands after the first (_mm_band_lod())
		uint32_t cluster_job; // 1 + the first cluster job (one per band in cluster_bands, in order), 0: none.
		uint32_t page_job; // 1 + the GeometryPageRaster job drawing it from streamed pages, 0: none.
	};

	static_assert(std::is_trivially_destructible_v<RenderElementInfo>);
	static_assert(std::is_trivially_constructible_v<RenderElementInfo>);

	template <PassMode p_pass_mode, uint32_t p_color_pass_flags = 0>
	_FORCE_INLINE_ void _render_list_template(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	void _render_list(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	void _render_list_with_draw_list(RenderListParameters *p_params, RID p_framebuffer, BitField<RD::DrawFlags> p_draw_flags = RD::DRAW_DEFAULT_ALL, const Vector<Color> &p_clear_color_values = Vector<Color>(), float p_clear_depth_value = 0.0, uint32_t p_clear_stencil_value = 0, const Rect2 &p_region = Rect2());

	void _make_instance_data(const GeometryInstanceSurfaceDataCache *p_surface, SceneState::InstanceData &r_data) const;
	bool _map_instance_data(RenderListType p_render_list, uint32_t p_offset, uint32_t p_count);
	void _fill_instance_data(RenderListType p_render_list, int *p_render_info = nullptr, uint32_t p_offset = 0, int32_t p_max_elements = -1, bool p_update_buffer = true);
	void _fill_render_list(RenderListType p_render_list, const RenderDataRD *p_render_data, PassMode p_pass_mode, bool p_using_sdfgi = false, bool p_using_opaque_gi = false, bool p_using_motion_pass = false, bool p_append = false, bool p_alpha_only = false, bool p_screen_overlays_only = false);

	HashMap<Size2i, RID> sdfgi_framebuffer_size_cache;

	struct GeometryInstanceData;
	class GeometryInstanceForwardClustered;

	struct GeometryInstanceLightmapSH {
		Color sh[9];
	};

	// Cached data for drawing surfaces
	// The diced copies of a MultiMesh surface in raster: indexed indirect draws of the undiced ranges of copies (per
	// mesh surface drawn, the surface then its shadow surface, per LOD level), then each diced copy's dice mesh.
	struct RasterDiceCopies {
		uint64_t frame = UINT64_MAX;
		RID range_args;
		uint32_t range_args_bytes = 0;
		uint32_t range_count = 0;
		uint32_t lod_levels = 0; // LOD levels of the surface (its own level 0 included).
		uint32_t shadow_levels = 0; // LOD levels of the shadow surface, when it is another surface; else 0.
		struct Copy {
			void *dice_surface = nullptr;
			RID args;
			uint32_t args_offset = 0;
		};
		LocalVector<Copy> copies;
	};

	struct GeometryInstanceSurfaceDataCache {
		enum {
			FLAG_PASS_DEPTH = 1,
			FLAG_PASS_OPAQUE = 2,
			FLAG_PASS_ALPHA = 4,
			FLAG_PASS_SHADOW = 8,
			FLAG_USES_SHARED_SHADOW_MATERIAL = 128,
			FLAG_USES_SUBSURFACE_SCATTERING = 2048,
			FLAG_USES_SCREEN_TEXTURE = 4096,
			FLAG_USES_DEPTH_TEXTURE = 8192,
			FLAG_USES_NORMAL_TEXTURE = 16384,
			FLAG_USES_DOUBLE_SIDED_SHADOWS = 32768,
			FLAG_USES_PARTICLE_TRAILS = 65536,
			FLAG_USES_MOTION_VECTOR = 131072,
			FLAG_USES_STENCIL = 262144,
			FLAG_USES_OIT = 524288,
			FLAG_ALPHA_MOTION_VECTORS = 1048576, // render_mode alpha_motion_vectors
		};

		union {
			struct {
				uint64_t sort_key1;
				uint64_t sort_key2;
			};
			struct {
				// Needs to be grouped together to be used in RenderElementInfo, as the value is masked directly.
				uint64_t lod_index : 8;
				uint64_t uses_softshadow : 1;
				uint64_t uses_projector : 1;
				uint64_t uses_forward_gi : 1;
				uint64_t uses_lightmap : 1;

				// Sorted based on optimal order for respecting priority and reducing the amount of rebinding of shaders, materials,
				// and geometry. This current order was found to be the most optimal in large projects. If you wish to measure
				// differences, refer to RenderingDeviceGraph and the methods available to print statistics for draw lists.
				uint64_t depth_layer : 4;
				uint64_t surface_index : 8;
				uint64_t geometry_id : 32;
				uint64_t material_id_hi : 8;

				uint64_t material_id_lo : 24;
				uint64_t shader_id : 32;
				uint64_t priority : 8;
			};
		} sort;

		RSE::PrimitiveType primitive = RSE::PRIMITIVE_MAX;
		uint32_t flags = 0;
		uint32_t rt_pass_flags = 0;
		uint32_t surface_index = 0;
		uint32_t color_pass_inclusion_mask = 0;
		bool prepass_motion = false; // Moving: its prepass draw writes its motion vectors (step 3h), no motion pass.
		bool color_motion = false; // Moving: its colour draw writes them, for the records that show only (step 3i).
		// Streamed pages: the prepass and the colour pass draw the same (_pages_pass_agrees()). Whether the last prepass drew
		// the pages, and the colour draws (bit: ColorSplit) that asked for their page pipeline and those that had it.
		mutable bool page_prepass = false;
		mutable uint8_t page_color_asked = 0;
		mutable uint8_t page_color_ready = 0;
		mutable uint32_t page_color_target = 0; // What page_color_pipeline, the last one that was ready, draws into.
		mutable RID page_color_pipeline;
		// Single-pass lamps: its object in the merged pass being filled, while the stamp is that pass's (shadow_object_stamp).
		uint64_t shadow_object_stamp = 0;
		uint32_t shadow_object = 0;
		bool one_of_passes = false; // Its mesh surface is drawn by several materials: a next pass, an overlay.
		bool in_opaque_list = false; // The last colour fill put it in the opaque list, so in the depth prepass too.
		// Needs the depth prepass even where the rest does without: colour in the transparent pass, or a shader that may
		// discard (with early depth tests it would write depth where it drew nothing).
		bool depth_first = false;

		// The camera's list: bit n, no region of gate n of the shader reaches it (ShaderData::region_off()), for the shader
		// of the depth passes and for the colour pass's.
		uint8_t region_off = 0;
		uint8_t color_region_off = 0;

		void *surface = nullptr;
		RID material_uniform_set;
		SceneShaderForwardClustered::ShaderData *shader = nullptr;
		SceneShaderForwardClustered::MaterialData *material = nullptr;

		// instance_geometry_set_color_material(): what the opaque colour pass draws instead, from the first frame none of its
		// pipelines is still compiling.
		SceneShaderForwardClustered::MaterialData *color_material = nullptr;
		bool color_ready = false;
		SceneShaderForwardClustered::MaterialData *pick_material = nullptr; // picks the pixels color_material draws
		bool is_color_split() const { return color_ready && pick_material; }
		SceneShaderForwardClustered::MaterialData *get_color_material() const { return color_ready ? color_material : material; }
		SceneShaderForwardClustered::ShaderData *get_color_shader() const { return color_ready ? color_material->shader_data : shader; }
		RID get_color_uniform_set() const { return color_ready ? color_material->uniform_set : material_uniform_set; }
		// It draws every pixel of the surface: a depth pass that writes normals and roughness takes them from it too. A split
		// is decided per pixel after that pass, which then keeps the surface's own material.
		bool is_color_whole() const { return color_ready && !pick_material; }

		void *surface_shadow = nullptr;
		// What the camera's depth prepass draws with the shadow material: surface_shadow where its levels are this surface's,
		// else the surface. The level is picked on the surface, and the colour pass must find the same triangles' depth.
		void *surface_depth = nullptr;
		RID material_uniform_set_shadow;
		SceneShaderForwardClustered::ShaderData *shader_shadow = nullptr;
		// The mesh's shadow mesh surface when it has this surface's own vertex format: shadow passes (not the camera's
		// depth prepass) draw it with the surface's own material and pick its LOD from its own list. Lets a mesh carry
		// cheaper shadow-only levels, such as foliage merged to the shadow texel (coverage kept).
		void *surface_shadow_only = nullptr;

		// Set on the surface's own material pass. next_pass and overlay passes reuse the surface but are not traced.
		bool rt_base_pass = false;
		// Material the surface was added with (override, surface or mesh material, or the default).
		RID rt_material;

		mutable RID rt_deformed_handle;
		// Index into RenderRaytracing::capture_bindings, valid while rt_capture_view is that view's number.
		mutable uint32_t rt_capture_binding = 0;
		mutable uint64_t rt_capture_view = 0;
		// Tessellated displacement in raster: the dice mesh drawn in place of the surface (indexed indirect draw from
		// raster_dice_args), valid while raster_dice_frame is the frame number. Set by RenderForwardClusteredPT.
		void *raster_dice_surface = nullptr;
		RID raster_dice_args;
		uint32_t raster_dice_args_offset = 0;
		uint64_t raster_dice_frame = UINT64_MAX;
		// Reads the screen as a sheet in the scene: another one behind it may show through (_render_refraction_second_layer()).
		// What ignores the depth (depth_test_disabled: the fog over a camera under water, a full-screen overlay) lies over
		// everything and is none: it shaded each of its pixels once more, into a copy that nothing reads there.
		bool is_refraction_layer() const { return (flags & FLAG_USES_SCREEN_TEXTURE) && shader->depth_test != SceneShaderForwardClustered::ShaderData::DEPTH_TEST_DISABLED; }
		bool is_raster_diced() const;
		// A MultiMesh surface whose nearest copies are diced (RenderForwardClusteredPT::_prepare_raster_dicing): the
		// other copies are drawn by ranges, the diced ones from their dice meshes. Valid while its frame is current.
		RasterDiceCopies *raster_dice_copies = nullptr;
		uint64_t raster_dice_copies_frame = UINT64_MAX; // raster_dice_copies is only read while this is the frame.
		bool has_raster_dice_copies() const;

		GeometryInstanceSurfaceDataCache *next = nullptr;
		GeometryInstanceForwardClustered *owner = nullptr;
		SelfList<GeometryInstanceSurfaceDataCache> compilation_dirty_element;
		SelfList<GeometryInstanceSurfaceDataCache> compilation_all_element;

		GeometryInstanceSurfaceDataCache() :
				compilation_dirty_element(this), compilation_all_element(this) {}
	};

	class GeometryInstanceForwardClustered : public RenderGeometryInstanceBase {
	public:
		enum TransformStatus {
			NONE,
			MOVED,
			TELEPORTED,
		};

		// RT-hot fields, read together per instance every frame.
		// Heap-allocated procedural RT state. Only created when the instance is procedural.
		RTProceduralState *rt_procedural = nullptr;
		// Dense index unique among live geometry instances; recycled after geometry_instance_free.
		uint32_t rt_index = UINT32_MAX;
		// Number of nodes in surface_caches.
		uint32_t rt_surface_count = 0;
		// Frame in which the capture budget found every owner record of this mesh part under MultiMesh records resting by its
		// motion bound alone (RenderRaytracing::_owner_rests_by_motion()): no split by record is made for it.
		uint32_t rt_motion_rest_frame = UINT32_MAX;
		// What its captures ask of their memory budget, found for this rt_generation and key
		// (RenderRaytracing::_update_capture_budget_records()).
		uint64_t rt_budget_generation = 0;
		uint8_t rt_budget_key = UINT8_MAX;
		enum BudgetKind : uint8_t {
			BUDGET_NOTHING, // No surface to capture.
			BUDGET_RESTS, // All may rest, as a whole, by the instance's distance.
			BUDGET_LISTED, // All may rest, copies or records one by one: listed at any distance, while in view.
			BUDGET_ALWAYS, // Some never rest.
		};
		BudgetKind rt_budget_kind = BUDGET_ALWAYS;
		bool rt_budget_cage = false; // And whether a surface of it could rest on an animated cage.
		// Renewed whenever surface_caches or the procedural state change; never repeats across instances or over time.
		uint64_t rt_surfaces_version = 0;
		GeometryInstanceSurfaceDataCache *surface_caches = nullptr;
		TransformStatus transform_status = TransformStatus::MOVED;
		Transform3D prev_transform;
		// Whether the camera cut-out can reach this instance this frame (its bounds meet the cut): only then does the
		// camera's depth prepass draw a cut-out material with its own shader (_fill_render_list).
		bool in_camera_cutout = true;
		// A material of this MultiMesh's surfaces with an instance_state() (docs/ideas/gpu-driven-plants.md); null: none.
		RID instance_state_material;
		bool instance_state_refused = false; // Its parts have states of two shaders: none runs.
		// A mesh part drawn under the base MultiMesh's records (RenderingServer.mesh_set_parts): the part MultiMesh, whose
		// mesh this draws, and the push constant's assembly word (0: not drawn, the part can't be).
		RID assembly_part;
		uint32_t assembly = 0;
		bool assembly_single_owner = false; // set_assembly_single_owner()
		RID assembly_owner_mesh; // set_assembly_owner_mesh()
		// A mesh's part (mesh_set_parts()), under its records or beside a single instance: many copies of a small mesh. It
		// draws by its discrete levels, never by a cluster hierarchy: that one's error bounds hold per copy, and a leaf
		// shoot a few pixels wide may lose all its area inside them (a spruce past about 250 m lost every needle).
		_FORCE_INLINE_ bool is_mesh_part() const { return (assembly & ASSEMBLY_PART_COUNT_MASK) != 0 || assembly_single_owner; }
		bool ray_only = false; // set_ray_only(): the path tracer's only, never in a raster list
		uint32_t assembly_group = 0; // set_assembly_group()
		bool dither_fade = false; // fading this frame and drawn opaque, dithered (_fill_render_list)

		// lightmap
		RID lightmap_instance;
		Rect2 lightmap_uv_scale;
		uint32_t lightmap_slice_index;
		GeometryInstanceLightmapSH *lightmap_sh = nullptr;

		//used during rendering

		uint32_t gi_offset_cache = 0;
		bool store_transform_cache = true;
		RID transforms_uniform_set;
		uint32_t instance_count = 0;
		uint32_t trail_steps = 1;
		bool can_sdfgi = false;
		bool using_projectors = false;
		bool using_softshadows = false;

		//used during setup
		uint64_t prev_transform_change_frame = 0xFFFFFFFF;
		bool transform_set = false; // set_transform() was called (a new instance starts as teleported, not moved)
		uint64_t last_aged_frame = 0;
		uint32_t motion_age_index = UINT32_MAX; // In RenderForwardClustered::motion_age_list while its motion may age out.
		RID voxel_gi_instances[MAX_VOXEL_GI_INSTANCESS_PER_INSTANCE];
		SelfList<GeometryInstanceForwardClustered> dirty_list_element;

		GeometryInstanceForwardClustered() :
				dirty_list_element(this) {}

		virtual void _mark_dirty() override;
		void update_multimesh_uniform_set(); // Its records, their instance state and its part's records (set 2).

		virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) override;
		virtual void reset_motion_vectors() override;
		virtual void set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) override;
		virtual void set_lightmap_capture(const Color *p_sh9) override;

		RTProceduralState *_ensure_procedural_state();
		void _free_procedural_state();
		void _renew_rt_surfaces_version();

		virtual void set_rt_procedural(bool p_procedural, const AABB &p_aabb) override;
		virtual void set_rt_procedural_bounds(const Vector<float> &p_aabb_data, bool p_expose_bounds) override;

		virtual void clear_light_instances() override {}
		virtual void pair_light_instance(const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) override {}
		virtual void pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) override {}
		virtual void pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) override {}
		virtual void pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) override;

		virtual void set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) override;
		virtual void set_assembly_part(RID p_part_multimesh) override;
		virtual void set_assembly_single_owner(bool p_enable) override;
		virtual void set_assembly_owner_mesh(RID p_mesh) override;
		virtual void set_ray_only(bool p_enable) override { ray_only = p_enable; }
		virtual void set_assembly_group(uint32_t p_group) override { assembly_group = p_group; }

		void age_out_motion(uint64_t p_frame);
	};

	// These are not used in the Forward+ path, it has different light clustering tech.
	virtual uint32_t get_max_lights_total() override { return 0; }
	// Starts the advanced variant group (motion vectors) as soon as a viewport needs it, so it compiles in the
	// background while the scene loads instead of as one burst on the first frame that draws motion vectors.
	virtual void motion_vectors_requested() override;
	virtual uint32_t get_max_lights_per_mesh() override { return 0; }

	static void _geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker);
	static void _geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker);

	SelfList<GeometryInstanceForwardClustered>::List geometry_instance_dirty_list;
	SelfList<GeometryInstanceSurfaceDataCache>::List geometry_surface_compilation_dirty_list;
	SelfList<GeometryInstanceSurfaceDataCache>::List geometry_surface_compilation_all_list;

	PagedAllocator<GeometryInstanceForwardClustered> geometry_instance_alloc;
	PagedAllocator<GeometryInstanceSurfaceDataCache> geometry_instance_surface_alloc;
	LocalVector<uint32_t> geometry_instance_rt_index_free_list;

	// Instances whose transform changed and whose motion hasn't aged out yet, so ageing visits only these.
	LocalVector<GeometryInstanceForwardClustered *> motion_age_list;
	BinaryMutex motion_age_mutex;
	void _motion_age_add(GeometryInstanceForwardClustered *p_instance);
	void _motion_age_remove(GeometryInstanceForwardClustered *p_instance);

public:
	// Ages out the motion of the instances that moved (GeometryInstanceForwardClustered::age_out_motion).
	void age_out_moved_instances(uint64_t p_frame);

protected:
	// The main view's dice spacing (RenderSceneDataRD::dice_spacing_per_metre / dice_spacing), for the shadow views,
	// which draw the camera's dice meshes. Set by RenderForwardClusteredPT::_prepare_raster_dicing().
	float raster_dice_spacing_per_metre = 0.0f;
	float raster_dice_spacing = 0.0f;
	float raster_dice_fade[4] = {}; // RenderSceneDataRD::dice_fade, likewise.
	float raster_dice_off_view[5] = {}; // RenderSceneDataRD::dice_off_view, likewise.
	uint32_t geometry_instance_rt_index_count = 0;
	uint64_t geometry_instance_rt_surfaces_version = 0;
	PagedAllocator<GeometryInstanceLightmapSH> geometry_instance_lightmap_sh;

	struct SurfacePipelineData {
		void *mesh_surface = nullptr;
		void *mesh_surface_shadow = nullptr;
		void *mesh_surface_depth = nullptr; // GeometryInstanceSurfaceDataCache::surface_depth
		SceneShaderForwardClustered::ShaderData *shader = nullptr;
		SceneShaderForwardClustered::ShaderData *shader_shadow = nullptr;
		bool instanced = false;
		bool uses_opaque = false;
		bool uses_transparent = false;
		bool uses_depth = false;
		bool can_use_lightmap = false;
		bool uses_oit = false; // blend_oit: drawn in the weighted blended OIT pass.
		bool uses_screen_texture = false; // Drawn depth-only with its own material by the refraction second layer.
		bool color_only = false; // color_material: no other pass draws it, but for color_normals.
		bool color_normals = false; // with color_only: the depth pass that writes normals and roughness draws it (is_color_whole()).
		SceneShaderForwardClustered::ShaderData::ColorSplit color_split = SceneShaderForwardClustered::ShaderData::COLOR_SPLIT_NONE; // with color_only
	};

	struct GlobalPipelineData {
		union {
			uint32_t key;

			struct {
				uint32_t texture_samples : 3;
				uint32_t use_reflection_probes : 1;
				uint32_t use_separate_specular : 1;
				uint32_t use_motion_vectors : 1;
				uint32_t use_normal_and_roughness : 1;
				uint32_t use_visibility_ids : 1; // with the normals and roughness, in the same pass
				uint32_t use_depth_visibility_ids : 1; // with the depth alone
				uint32_t use_lightmaps : 1;
				uint32_t use_voxelgi : 1;
				uint32_t use_sdfgi : 1;
				uint32_t use_multiview : 1;
				uint32_t use_16_bit_shadows : 1;
				uint32_t use_32_bit_shadows : 1;
				uint32_t use_shadow_cubemaps : 1;
				uint32_t use_shadow_dual_paraboloid : 1;
				uint32_t use_extra_passes : 1; // rendering/shader_compiler/precompile_extra_passes
				uint32_t use_refraction_second_layer : 1;
				uint32_t use_transparency_layer : 1; // path tracing with DLSS Ray Reconstruction
				uint32_t use_prepass_motion : 1; // moving surfaces write their motion vectors in the prepass
				uint32_t use_material_bake : 1; // scenario_bake_material_prepare() gave the bake pass's framebuffer
			};
		};
	};

	GlobalPipelineData global_pipeline_data_compiled = {};
	// The bake pass's framebuffer format (material_bake_prepare()), for the pipelines of materials writing BAKE_OUTPUT.
	RD::FramebufferFormatID material_bake_framebuffer_format = RD::INVALID_ID;
	GlobalPipelineData global_pipeline_data_required = {};

	typedef Pair<SceneShaderForwardClustered::ShaderData *, SceneShaderForwardClustered::ShaderData::PipelineKey> ShaderPipelinePair;

	void _update_global_pipeline_data_requirements_from_project();
	void _update_global_pipeline_data_requirements_from_light_storage();
	void _geometry_instance_add_surface_with_material(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, SceneShaderForwardClustered::MaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh);
	void _geometry_instance_add_surface_with_material_chain(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, SceneShaderForwardClustered::MaterialData *p_material, RID p_mat_src, RID p_mesh, bool p_rt_base_pass);
	void _geometry_instance_add_surface(GeometryInstanceForwardClustered *ginstance, uint32_t p_surface, RID p_material, RID p_mesh);
	void _geometry_instance_update(RenderGeometryInstance *p_geometry_instance);
	void _mesh_compile_pipeline_for_surface(SceneShaderForwardClustered::ShaderData *p_shader, void *p_mesh_surface, bool p_ubershader, bool p_instanced_surface, RSE::PipelineSource p_source, SceneShaderForwardClustered::ShaderData::PipelineKey &r_pipeline_key, Vector<ShaderPipelinePair> *r_pipeline_pairs = nullptr);
	void _mesh_compile_pipelines_for_surface(const SurfacePipelineData &p_surface, const GlobalPipelineData &p_global, RSE::PipelineSource p_source, Vector<ShaderPipelinePair> *r_pipeline_pairs = nullptr);
	void _mesh_generate_all_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global);
	// The pipelines a surface drawn with p_from needs once p_to draws it instead.
	void _mesh_generate_replacement_pipelines(const GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global, SceneShaderForwardClustered::ShaderData *p_from, SceneShaderForwardClustered::ShaderData *p_to);
	SurfacePipelineData _surface_pipeline_data(const GeometryInstanceSurfaceDataCache *p_surface_cache) const;
	virtual bool _shader_replacement_ready(RID p_shader, RID p_replaced_shader) override;
	virtual bool _shader_ready_for_mesh(RID p_shader, RID p_mesh, bool p_traced) override;
	void _mesh_generate_surface_pipelines(RID p_mesh, uint32_t p_surface, SceneShaderForwardClustered::ShaderData *p_shader, Vector<ShaderPipelinePair> *r_pipeline_pairs = nullptr);
	void _update_dirty_geometry_instances();
	bool dirty_geometry_instances_updated = false; // A scene was drawn since the last frame's geometry_instances_prepare().
	LocalVector<UndrawnView> undrawn_views;
	void _require_pipelines_of_undrawn_view(const UndrawnView &p_view);
	void _update_dirty_geometry_surfaces(); // Its first half: the surfaces, without compiling their pipelines.
	void _update_dirty_geometry_pipelines();

	// Global data about the scene that can be used to pre-allocate resources without relying on culling.
	struct GlobalSurfaceData {
		bool screen_texture_used = false;
		bool normal_texture_used = false;
		bool depth_texture_used = false;
		bool sss_used = false;
		bool multimesh_worth_culling = false;
	} global_surface_data;

	/* Render List */

	struct RenderList {
		LocalVector<GeometryInstanceSurfaceDataCache *> elements;
		LocalVector<RenderElementInfo> element_info;

		void clear() {
			elements.clear();
			element_info.clear();
		}

		//should eventually be replaced by radix

		struct SortByKey {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return (A->sort.sort_key2 == B->sort.sort_key2) ? (A->sort.sort_key1 < B->sort.sort_key1) : (A->sort.sort_key2 < B->sort.sort_key2);
			}
		};

		void sort_by_key() {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByKey> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		void sort_by_key_range(uint32_t p_from, uint32_t p_size) {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByKey> sorter;
			sorter.sort(elements.ptr() + p_from, p_size);
		}

		struct SortByDepth {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return (A->owner->depth < B->owner->depth);
			}
		};

		void sort_by_depth() { //used for shadows

			SortArray<GeometryInstanceSurfaceDataCache *, SortByDepth> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		struct SortByReverseDepthAndPriority {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return (A->sort.priority == B->sort.priority) ? (A->owner->depth > B->owner->depth) : (A->sort.priority < B->sort.priority);
			}
		};

		void sort_by_reverse_depth_and_priority() { //used for alpha

			SortArray<GeometryInstanceSurfaceDataCache *, SortByReverseDepthAndPriority> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		_FORCE_INLINE_ void add_element(GeometryInstanceSurfaceDataCache *p_element) {
			elements.push_back(p_element);
		}
	};

	RenderList render_list[RENDER_LIST_MAX];

	virtual void _update_shader_quality_settings() override;

	/* Effects */

	RendererRD::TAA *taa = nullptr;
	RendererRD::FSR2Effect *fsr2_effect = nullptr;
	RendererRD::DLSSEffect *dlss_effect = nullptr;
	RendererRD::SSEffects *ss_effects = nullptr;
	RendererRD::VisibleDraws *visible_draws = nullptr;
	void _process_visible_draws(const RenderDataRD *p_render_data, bool p_test_depth, const Rect2i &p_region);
	// Screen-space sun shadows (Bend Studio): made on first use; the frame they were last written for this viewport.
	RendererRD::ScreenSpaceShadows *screen_space_shadows = nullptr;
	static bool _screen_space_shadows_enabled();

#ifdef METAL_MFXTEMPORAL_ENABLED
	RendererRD::MFXTemporalEffect *mfx_temporal_effect = nullptr;
#endif
	RendererRD::MotionVectorsStore *motion_vectors_store = nullptr;

	/* Cluster builder */

	ClusterBuilderSharedDataRD cluster_builder_shared;
	ClusterBuilderRD *current_cluster_builder = nullptr;

	/* SDFGI */
	void _update_sdfgi(RenderDataRD *p_render_data);

	/* Volumetric fog */
	RID shadow_sampler;

	void _update_volumetric_fog(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const Projection &p_cam_projection, const Transform3D &p_cam_transform, const Transform3D &p_prev_cam_inv_transform, RID p_shadow_atlas, int p_directional_light_count, bool p_use_directional_shadows, int p_positional_light_count, int p_voxel_gi_count, const PagedArray<RID> &p_fog_volumes, const RendererRD::Fog::VolumetricFogRayQueryShadows *p_ray_query_shadows = nullptr);

	/* Render shadows */

	void _render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier = 0, float p_screen_mesh_lod_threshold = 0.0, bool p_open_pass = true, bool p_close_pass = true, bool p_clear_region = true, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Size2i &p_viewport_size = Size2i(1, 1), const Transform3D &p_main_cam_transform = Transform3D(), const RendererSceneRender::RenderShadowData *p_shadow_data = nullptr);
	// The last pass appended copies the still part into its target first.
	void _render_shadow_set_copy(RID p_from, RID p_to, const Vector3 &p_to_pos, const Vector3 &p_size, uint32_t p_layer, int p_from_layer = -1);
	void _render_shadow_add_copy(RID p_from, uint32_t p_from_layer, const Vector3 &p_from_pos, RID p_to, uint32_t p_to_layer, const Vector3 &p_to_pos, const Vector3 &p_size);
	void _render_shadow_begin();
	uint64_t secondary_list_frame = UINT64_MAX; // The frame whose elements render_list[RENDER_LIST_SECONDARY] holds.
	uint32_t _fill_secondary_list(const RenderDataRD &p_render_data, PassMode p_pass_mode);
	RenderListParameters _secondary_list_parameters(uint32_t p_from, bool p_reverse_cull, PassMode p_pass_mode, RID p_render_pass_uniform_set, bool p_force_wireframe = false);
	void _shadow_texel_lod(RenderSceneDataRD &r_scene_data, const Projection &p_projection, const Transform3D &p_transform, bool p_dual_paraboloid, int p_texels, int p_view_width, float p_screen_mesh_lod_threshold);
	bool shadow_lamp_layer = false; // the shadow being appended is a lamp's kept layer of still casters
	void _render_shadow_append(RID p_framebuffer, const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform, float p_zfar, float p_bias, float p_normal_bias, bool p_reverse_cull_face, bool p_use_dp, bool p_use_dp_flip, bool p_use_pancake, float p_lod_distance_multiplier = 0.0, float p_screen_mesh_lod_threshold = 0.0, const Rect2i &p_rect = Rect2i(), bool p_flip_y = false, bool p_clear_region = true, bool p_begin = true, bool p_end = true, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Size2i &p_viewport_size = Size2i(1, 1), const Transform3D &p_main_cam_transform = Transform3D());
	void _render_shadow_process();
	// Single-pass cascades: a directional light's cached cascades gathered by _render_shadow_pass() and drawn over
	// their copied layers in one pass per light when the shadows are processed.
	// The ShadowViews buffer (scene_forward_clustered_inc.glsl): four words, a clip rectangle for each view it may hold, then
	// the scene data of those it holds.
	static constexpr uint32_t SHADOW_VIEWS_MAX = 128;
	static constexpr uint32_t SHADOW_VIEWS_RECTS = 16;
	static constexpr uint32_t SHADOW_VIEWS_ORIGINS = SHADOW_VIEWS_RECTS + SHADOW_VIEWS_MAX * 16;
	static constexpr uint32_t SHADOW_VIEWS_HEADER = SHADOW_VIEWS_ORIGINS + SHADOW_VIEWS_MAX * 16;
	float thin_caster_push = 0.0; // The shadow pass being set up (RenderSceneDataRD::thin_caster_push).
	struct ShadowViewPending {
		RID light;
		RID framebuffer;
		Rect2i rect; // the cascade's rectangle of the atlas
		const PagedArray<RenderGeometryInstance *> *instances = nullptr;
		Projection projection;
		Transform3D transform;
		float zfar = 0.0;
		bool reverse_cull_face = false;
		bool use_pancake = false;
		float thin_caster_push = 0.0;
		bool flip_y = false;
		float lod_distance_multiplier = 0.0;
		float screen_mesh_lod_threshold = 0.0;
		uint32_t receiver_mask = 0xFFFFFFFF;
		bool own_target = false; // A cube's face, drawn beside others: its fragment coordinates count from its corner.
		bool moving_casters = false; // A lamp's, drawn over the kept layer of its still ones (mm_cull.lamp_moving_casters).
		RenderingServerTypes::RenderInfo *render_info = nullptr;
		Size2i viewport_size;
		Transform3D main_cam_transform;
	};
	LocalVector<ShadowViewPending> shadow_view_pending;
	// The cascades kept for some frames whose movers are drawn apart, once the cascades drawn this frame are.
	struct ShadowMoversPending {
		ShadowViewPending view;
		int cascade = 0;
		bool save = false;
		bool restore = false;
	};
	LocalVector<ShadowMoversPending> shadow_movers_pending;
	void _render_shadow_flush_movers();
	uint32_t fill_instance_flags_or = 0; // OR'd into every instance's flags by _fill_instance_data()
	RID shadow_views_bind; // the ShadowViews buffer for the render pass uniform set being made
	// Single-pass cascades: _fill_instance_data() also keeps a copy of each instance's data from this element on.
	LocalVector<SceneState::InstanceData> *fill_instance_capture = nullptr;
	uint32_t fill_instance_capture_from = 0;
	void _render_shadow_flush_views();
	void _render_shadow_append_views(const ShadowViewPending *p_views, uint32_t p_count);
	void _shadow_view_scene_data(const ShadowViewPending &p_view, const Projection &p_projection, RenderSceneDataRD &r_data) const;
	static Projection _shadow_view_to_rect(double p_sx, double p_sy, double p_cx, double p_cy);
	static void _shadow_view_clip_rect(double p_sx, double p_sy, double p_cx, double p_cy, bool p_flip_y, float *r_rect);
	// Single-pass lamps (rendering/lights_and_shadows/positional_shadow/single_pass_lamps, docs/ideas/shadow-caching.md):
	// the faces gathered by _render_shadow_pass(), what moves in them drawn in one pass per framebuffer.
	LocalVector<ShadowViewPending> shadow_lamp_pending;
	uint64_t shadow_object_stamp = 0; // the merged pass being filled (GeometryInstanceSurfaceDataCache::shadow_object_stamp)
	bool shadow_append_pages_only = false; // _render_shadow_append() draws only the surfaces drawn from streamed pages
	RID shadow_records_bind; // as shadow_views_bind, its elements' records
	static constexpr int SHADOW_LAMP_FACES_SIZE = 4096; // the largest side of the texture the omni lights' cube faces share
	struct ShadowLampFaces {
		struct Lamp {
			RID light;
			RID cube;
			RID atlas_fb;
			Rect2i atlas_rect;
			Vector2i second_half; // from the atlas square of one paraboloid to the other's, in squares
			uint32_t atlas_size = 0;
			float z_near = 0.0;
			float z_far = 0.0;
		};
		bool active = false; // _render_shadow_pass() puts cube faces into it
		RID texture;
		RID framebuffer;
		LocalVector<Rect2i> rects; // six per lamp
		uint32_t next = 0;
		LocalVector<Lamp> lamps;
	} shadow_lamp_faces;
	static bool _shadow_single_pass_lamps();
	void _render_shadow_append_lamps(const ShadowViewPending *p_views, uint32_t p_count);
	void _render_cube_shadows_merged(RenderDataRD *p_render_data, float p_lod_distance_multiplier, const Size2i &p_viewport_size);
	void _render_shadow_cube_to_atlas(RID p_light, RID p_cube, RID p_atlas_fb, const Rect2i &p_atlas_rect, const Vector2i &p_second_half, uint32_t p_atlas_size, float p_z_near, float p_z_far);
	void _render_shadow_add_clear(RID p_framebuffer, const Rect2i &p_rect);
	RID _shadow_records_buffer(uint32_t p_index, uint32_t p_records);
	RID _shadow_views_buffer(uint32_t p_index);
	void _render_shadow_end();
	static bool shadow_copies_grouped(); // rendering/lights_and_shadows/group_shadow_cache_copies, env RD_SHADOW_COPIES_GROUPED.

	/* Render Scene */
	void _process_ssao(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections);
	void _process_ssil(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_buffers, const Projection *p_projections, const Transform3D &p_transform);
	void _process_ssr(Ref<RenderSceneBuffersRD> p_render_buffers, RID p_environment, const RID *p_normal_slices, const Projection *p_projections, const Vector3 *p_eye_offsets, const Transform3D &p_transform);
	void _copy_framebuffer_to_ss_effects(Ref<RenderSceneBuffersRD> p_render_buffers, bool p_use_ssil, bool p_use_ssr);
	void _setup_lights_cluster_decals(RenderDataRD *p_render_data, uint32_t &r_directional_light_count, uint32_t &r_positional_light_count, bool p_raster_decals = true);
	void _pre_opaque_render(RenderDataRD *p_render_data, bool p_use_ssao, bool p_use_ssil, bool p_use_ssr, bool p_use_gi, const RID *p_normal_roughness_slices, RID p_voxel_gi_buffer);
	void _process_sss(Ref<RenderSceneBuffersRD> p_render_buffers, const Projection &p_camera);

	/* Debug */
	void _debug_draw_cluster(Ref<RenderSceneBuffersRD> p_render_buffers);

protected:
	/* setup */

	virtual RID _render_buffers_get_normal_texture(Ref<RenderSceneBuffersRD> p_render_buffers) override;
	virtual RID _render_buffers_get_velocity_texture(Ref<RenderSceneBuffersRD> p_render_buffers) override;

	virtual void environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;
	virtual void environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;
	virtual void environment_set_ssr_half_size(bool p_half_size) override;
	virtual void environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) override;

	virtual void sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) override;
	virtual void sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) override;

	/* Rendering */

	virtual void _render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) override;

	// Instance state pass (docs/ideas/gpu-driven-plants.md): every MultiMesh this frame's passes draw whose material has
	// an instance_state() gets it run once, before the first pass. Called at the top of each view's render.
	SafeNumeric<uint32_t> instance_state_draws[2][2]; // BERLENGA_MM_CULL_STATS=1: [shadow pass][state written this frame]
	SafeNumeric<uint32_t> motion_one_call_draws[2]; // The same: MultiMesh motion pass draws [one call for the whole draw].
	void _update_instance_states(RenderDataRD *p_render_data);

	// MultiMesh culling per view (docs/ideas/gpu-driven-plants.md, step 2): while a camera or shadow pass's render list
	// is filled, each large MultiMesh element gets a job (its records against that view's planes) and an indirect draw
	// command; the jobs run in compute before the pass draws, and the vertex stage reads its record through the job's
	// index list (set 1 binding 43). Raster passes only: the path tracer's lists never set a view.
public:
	// The camera's depth pyramid (docs/ideas/gpu-driven-plants.md, step 2b), shared with every raster occlusion test
	// (MultiMesh/cluster culling, the mesh-shader path). Built after the full depth prepass, before the colour pass,
	// from the prepass depth at internal resolution: R32F, each texel the farthest depth (reverse Z: the smallest
	// value) under it. Level 0 is a power of two per axis, at least half the depth buffer, and every level halves the
	// one below exactly: texel x of level k covers full-resolution pixels [x * 2^(k+1), (x + 1) * 2^(k+1)); texels
	// wholly past the screen hold 0 (no occluder). It lives in the render buffers (RB_SCOPE_FORWARD_CLUSTERED,
	// "mm_depth_pyramid") and keeps its content until the next build, so a pass before this frame's prepass reads
	// last frame's pyramid with that frame's view_projection.
	struct DepthPyramid {
		RID texture; // all levels; slices via the render buffers
		Size2i size; // level 0 (power of two per axis)
		Vector2 screen_texels; // the drawn depth's size / 2: level-0 texels across the screen (the render size's part with dynamic resolution)
		Size2i internal_size; // the render buffers' size when built: the texture is theirs only while it matches
		uint32_t levels = 0;
		Projection view_projection; // jittered, depth-corrected: clip z / w is the depth the prepass wrote
		uint64_t frame = 0; // RSG::rasterizer->get_frame_number() of the build; 0: never built
		RID uniform_buffer; // UBO (mat4 view_projection, vec2 screen_texels, float levels, float enabled) of the newest build of any viewport: valid for this one only between its build and the next viewport's
	};

protected:
	static constexpr uint32_t MM_CULL_MAX_BANDS = 8;
	struct MultiMeshCull {
		MultimeshCullShaderRD shader;
		RID shader_version;
		RID pipeline_cull;
		RID pipeline_fill;
		RID pipeline_mark; // step 5j: marks from the prepass's triangle IDs
		RID pipeline_order; // blended MultiMeshes' lists in record order (Job flag 16)

		using Job = MultiMeshCullJobRD; // multimesh_cull.glsl Job (multimesh_cull_job_rd.h)
		// A view of a multi-view job: its planes, LOD band edges (lod_edge[7]: its shadow LOD floor) and receiver mask,
		// in place of the job's own.
		struct JobView {
			float planes[6][4];
			float lod_edge[8];
			uint32_t plane_count;
			uint32_t receiver_mask; // 0xFFFFFFFF: none
			uint32_t pad0; // the first LOD band this view may take (its own job's LOD range), clamped to on the GPU
			uint32_t pad1; // the last
			float texel[4]; // x: the view's shadow texel in world metres (0: no thinning in this view), yzw 0
		};
		static_assert(sizeof(JobView) == 160);
		LocalVector<JobView> job_views;
		// Single-pass cascades (_render_shadow_append_views()): the multi-view job a surface's element draws in place of
		// its own, and whether the element just culled drew one (its instance then reads its cascade per record).
		HashMap<const GeometryInstanceSurfaceDataCache *, uint32_t> forced_job;
		uint32_t forced_commands = 0; // draw commands the forced jobs' elements still need (held back from the others)
		bool element_multi_view = false;
		bool list_blended = false; // _fill_instance_data() is filling the alpha list: its jobs keep record order
		uint32_t job_view_capacity = 0;
		uint32_t job_view_needed = 0;
		uint32_t job_views_uploaded = 0;
		RID job_view_buffer;
		// Batched cull (gpu_driven/multimesh_cull_batched): one dispatch per run over a table of the run's jobs, each
		// with its first workgroup and its MultiMesh's records and states by device address (cull binding 13).
		struct BatchEntry {
			uint32_t job;
			uint32_t first_group;
			uint32_t records_address[2];
			uint32_t states_address[2];
			uint32_t records_size; // vec4s: reads past them are skipped (device addresses have no robust access)
			uint32_t states_size;
		};
		static_assert(sizeof(BatchEntry) == 32);
		RID pipeline_cull_batched; // invalid without buffer device addresses
		RID batch_buffer;
		uint32_t batch_capacity = 0;
		uint32_t batch_needed = 0;
		uint32_t batch_used = 0;
		LocalVector<BatchEntry> batch_entries;
		uint32_t stat_cull_jobs = 0; // The PERF_FEATURES line and BERLENGA_MM_CULL_STATS=1's MM_CULL_DISPATCH
		uint32_t stat_cull_dispatches = 0;
		uint32_t stat_cluster_dispatches = 0;
		uint32_t cluster_jobs_tested = 0; // for the performance counters
		uint32_t cluster_jobs_batched = 0;
		uint64_t cluster_pairs = 0;
		uint32_t uncut_draws = 0; // MultiMesh draws too light for a job (_mm_cull_worth_job()).
		uint32_t empty_draws = 0; // Draws left out: their level draws nothing.
		// One run's jobs: those batched (entries first_entry onwards, groups workgroups) and those dispatched alone.
		struct CullRun {
			uint32_t first_entry = 0;
			uint32_t entry_count = 0;
			uint32_t groups = 0;
			LocalVector<uint32_t> singles;
			LocalVector<RID> buffers; // reached by address: declared to the frame graph (records and states)
			LocalVector<uint32_t> ordered; // jobs with flag 16, compacted in record order after the cull
		};
		// Mesh parts tested one by one (rendering/gpu_driven/part_culling, multimesh_cull.glsl's MODE_PART_*): per part job
		// what its GPU test reads, the buffers it reaches by address, and the ranges of the commands (a header, then a
		// range per command and per phase 2 copy). The lists of parts that show follow the records' in list_buffer.
		using PartJob = MultiMeshCullPartJobRD;
		static constexpr uint32_t PART_HEADER_UINTS = MULTIMESH_CULL_PART_HEADER_UINTS;
		static constexpr uint32_t PART_RANGE_UINTS = MULTIMESH_CULL_PART_RANGE_UINTS;
		static constexpr uint32_t PART_GROUP_UINTS = MULTIMESH_CULL_PART_GROUP_UINTS;
		static constexpr uint32_t PART_GROUPS_MAX = 131072; // 8 M parts, 34 MB
		RID pipeline_part_setup;
		RID pipeline_part_args;
		RID pipeline_part_cull; // invalid without buffer device addresses
		LocalVector<PartJob> part_jobs;
		LocalVector<RID> part_buffers; // the owners' and the parts' records
		RID part_job_buffer;
		RID part_range_buffer;
		uint32_t part_job_capacity = 0;
		uint32_t part_job_needed = 0;
		uint32_t part_jobs_uploaded = 0;
		uint32_t part_group_capacity = 0;
		uint64_t part_groups_needed = 0;
		uint32_t part_range_commands = 0; // the command capacity part_range_buffer was made for
		RID stat_part_ranges; // the ranges as the prepass drew them, copied before the colour pass's re-cull
		uint32_t stat_part_bytes = 0;

		float frame_time = 0.0; // the scene's time, as instance_state() stamps the state with

		// Step 2b: the camera's motion pass culls against a depth pyramid of the depth prepass.
		DepthPyramidShaderRD pyramid_shader;
		RID pyramid_shader_version;
		RID pipeline_pyramid_from_depth;
		RID pipeline_pyramid_from_level;
		RID occlusion_buffer; // UBO: view projection, pyramid size, levels, footprint texels (0: no test)
		HashMap<ObjectID, DepthPyramid> depth_pyramids; // per render buffers, the last one built (kept across frames)
		uint64_t depth_pyramid_requested = 0; // frame a caller asked for one even without occlusion jobs
		bool view_occlusion = false; // the list being filled is drawn after the prepass (the motion list)
		bool occlusion_pending = false; // occlusion jobs wait for the pyramid
		// The camera's opaque list feeds the depth prepass and then the colour pass: its jobs (flag 8, cluster flag 4) run
		// for the prepass with the frustum alone, then again against the prepass's pyramid before the colour pass.
		bool view_recull = false;
		// Two-phase occlusion of the camera's depth prepass (docs/ideas/gpu-driven-plants.md, step 5e; the scheme of
		// the mesh-shader path, mesh_hiz.phase): the opaque list's jobs cull against last frame's pyramid first, phase
		// 2 re-tests what they hid against the pyramid of phase 1's depth and draws what shows.
		bool two_phase = false; // decided before the opaque list is filled
		bool two_phase_ran = false; // phase 1 culled this frame: phase 2 must follow
		int prepass_phase = 0; // 1 or 2 while the camera's prepass records (the render list skips in phase 2)
		Size2i two_phase_size; // the render buffers' internal size the previous pyramid must match
		RID prev_occlusion_buffer; // UBO as occlusion_buffer, for last frame's pyramid

		// Step 5f: receiver masks of this frame's masked directional cascades (shadow_receiver_mask.glsl), which the
		// shadow views' MultiMesh jobs cull their records against.
		static constexpr uint32_t RECEIVER_MASK_MAX = 16;
		static constexpr uint32_t RECEIVER_GRID = 128;
		static constexpr uint32_t RECEIVER_BOX_MAX = 1024;
		ShadowReceiverMaskShaderRD receiver_shader;
		RID receiver_shader_version;
		RID pipeline_receiver_depth;
		RID pipeline_receiver_boxes;
		RID pipeline_receiver_fog;
		RID receiver_column_buffer; // the fog's columns: farthest depth seen through each (receiver_column_capacity uints)
		uint32_t receiver_column_capacity = 0;
		RID receiver_mask_buffer; // RECEIVER_MASK_MAX x 80 bytes
		RID receiver_grid_buffer; // RECEIVER_MASK_MAX x grid x grid uints
		RID receiver_camera_buffer; // UBO
		RID receiver_box_buffer; // RECEIVER_BOX_MAX x 2 vec4
		LocalVector<const void *> receiver_mask_owner; // the RenderShadowData each mask was built for
		uint32_t view_receiver_mask = 0xFFFFFFFF; // the mask the shadow list being filled culls against
		RID prev_pyramid;
		RID counter_snapshot_buffer; // the counters as phase 1 left them
		uint32_t recull_job_begin = 0;
		uint32_t recull_job_end = 0;
		uint32_t recull_cluster_begin = 0;
		uint32_t recull_cluster_end = 0;

		// The view the render list being filled is drawn from; valid only while a camera or shadow list is filled.
		bool view_valid = false;
		uint32_t view_id = 0;
		uint32_t view_plane_count = 0;
		Plane view_planes[6];
		// The view's LOD test (step 3b): records sorted per LOD by their own distance, as each were its own instance.
		bool view_lod = false;
		// This render's camera views pick each record's form (visibility range, fading itself) on the GPU, with a
		// dither crossfade per record; RendererSceneCull widens those instances' range tests to match.
		bool record_ranges = false;
		Vector3 view_eye;
		float view_lod_multiplier = 1.0;
		float view_lod_threshold = 0.0;
		float view_lod_floor = 0.0;
		// Cluster LOD (step 5c): the same measure, on whatever the multimesh_lod setting says.
		float view_dag_threshold = 0.0;
		float view_dag_multiplier = 1.0;
		float view_dag_floor = 0.0;
		// A lamp's shadow view: the lamp, and its texel LOD multiplier (RenderSceneDataRD::shadow_lod_multiplier). 0: none.
		Vector3 view_lod_light;
		float view_lod_light_multiplier = 0.0;
		float view_dag_light_multiplier = 0.0; // the cluster hierarchy's

		LocalVector<Job> jobs;
		LocalVector<RID> job_multimesh;
		// Scratch of _mm_cull_dispatch() and _mm_cull_run_prepare(), kept for its storage.
		LocalVector<uint32_t> zeros;
		LocalVector<uint32_t> run_jobs;
		AHashMap<RID, bool> declared_buffers;
		AHashMap<uint64_t, uint32_t> job_of; // (instance, view) -> job
		// Step 5j, the visible-record filter (docs/ideas/gpu-driven-plants.md): after the camera's prepass, a culled
		// record no prepass pixel kept is left out of the colour and motion passes. Per job: whether it may be filtered
		// (every element drawing from it is in the prepass and draws it whole), and the prepass job its marks come from.
		bool visible_filter_view = false; // the camera's lists of this frame are being filled with the filter on
		uint32_t shared_jobs = 0; // serve several sun cascades with one draw
		bool perf_reculled = false; // and their colour pass culled them again
		bool perf_counted = false; // the jobs below are of the render the counters stand for (perf_render_counted())
		bool visible_filter_jobs = false; // some job takes the filter this frame (the prepass then writes IDs)
		bool normals_reculled = false; // the lists were culled for the normals drawn after the depth (normals_after_depth)
		bool perf_tally = false; // this frame's prepass counts are read back, and what the marks take off them
		bool marks_written = false; // this frame's marks exist (the prepass wrote IDs and MODE_MARK ran)
		LocalVector<uint8_t> job_visible_ok;
		LocalVector<uint8_t> job_resolved; // The camera's opaque jobs: 1, the visibility resolve shades a surface it draws, 2: one is drawn again.
		LocalVector<uint32_t> job_visible_source; // 0xFFFFFFFF: none yet, 0xFFFFFFFE: conflicting
		AHashMap<const void *, uint32_t> prepass_job_of_surface; // camera's opaque list: surface -> its job
		RID mark_buffer; // a bit per list entry
		uint32_t mark_capacity = 0; // uints
		LocalVector<uint32_t> commands; // 5 uints each
		LocalVector<uint32_t> command_counters;
		// BERLENGA_MM_CULL_STATS=1 per view: each command's view (index into stat_views x 2, + 1 for the motion list),
		// triangles per instance, and 1 when its material discards (alpha scissor or discard).
		RID stat_prepass_counters; // the counts of the prepass's draws, copied before the colour pass's re-cull
		uint32_t stat_prepass_bytes = 0;
		uint32_t stat_prepass_jobs = 0;
		LocalVector<uint32_t> stat_command_view;
		LocalVector<uint32_t> stat_command_tris;
		HashMap<uint32_t, Pair<uint64_t, uint64_t>> stat_uncut; // per view: draws and triangles of the MultiMeshes without a job
		LocalVector<uint8_t> stat_command_alpha;
		LocalVector<String> stat_views;
		LocalVector<uint32_t> stat_cluster_view; // per cluster job, as stat_command_view
		HashSet<uint32_t> stat_clustered_jobs; // instance jobs whose draws go through cluster jobs
		uint32_t stat_shadow_views = 0;
		uint32_t list_used = 0;
		// Regions that start at 0 (the two-phase prepass's reject counts and drawn bits) are taken from the end of the list
		// buffer, downwards: one clear covers them all. A clear each made every job wait for the one before (the render graph
		// puts a barrier between any two writes of a buffer): 860 waits a frame with a thousand MultiMeshes.
		uint32_t list_zeroed_used = 0;
		uint32_t list_zeroed_cleared = 0; // the part of it already cleared this frame
		// What this render's jobs wanted past a full buffer, summed (each refused job's own size): the next frame grows to
		// used + spill in one step. Without it a frame only asked for the used part plus its largest refused job, and a
		// view that wants several times the room grew by doubling over many frames, its plants drawn uncut meanwhile.
		uint64_t job_spill = 0;
		uint64_t list_spill = 0;
		uint64_t command_spill = 0;
		uint64_t job_view_spill = 0;
		uint64_t cluster_job_spill = 0;
		uint64_t cluster_command_spill = 0;
		uint64_t cluster_count_spill = 0;
		uint32_t jobs_dispatched = 0;
		uint32_t commands_dispatched = 0;

		// Capacities for this frame's buffers, grown at the next frame from what the last one needed.
		uint32_t list_capacity = 0;
		uint32_t job_capacity = 0;
		uint32_t command_capacity = 0;
		uint32_t list_needed = 0;
		uint32_t list_peak = 0; // the most needed in the last list_peak_renders renders
		uint32_t list_peak_renders = 0;
		uint32_t job_needed = 0;
		uint32_t command_needed = 0;

		RID job_buffer;
		RID list_buffer;
		RID counter_buffer;
		RID command_buffer;
		RID command_counter_buffer;
		RID frame_set;

		// Step 5: cluster culling (multimesh_cull.glsl, MODE_CLUSTER).
		struct ClusterJob {
			float node[12];
			float planes[6][4];
			float eye[4]; // xyz: the view's position, w: margin on each cluster's radius
			uint32_t plane_count;
			uint32_t instance_job; // 0xFFFFFFFF: a lone mesh
			uint32_t cluster_count;
			uint32_t record_count;
			uint32_t command_offset; // uints into cluster_command_buffer: a command per cluster (compacted)
			uint32_t count_slot; // uint in cluster_count_buffer: how many commands
			uint32_t flags; // 1: backface cones, 2: against the depth pyramid
			uint32_t band; // the instance job's LOD band it reads
			uint32_t counters; // uints into cluster_count_buffer: per cluster, the records it survived in
			uint32_t cluster_list; // into the list buffer: per cluster, record_count entries (MultiMesh only); flag 64: the mesh's place in its draw
			float lod_threshold; // cluster LOD (step 5c): 0 draws the original geometry only
			float lod_floor;
			float lod_eye[4]; // xyz: the main camera, w: the LOD distance multiplier
			uint32_t drawn_bits; // two-phase prepass (flag 4): a bit per record slot x cluster phase 1 drew; 0xFFFFFFFF: none
			float displacement; // how far a vertex can move past the rest box (the mesh's custom AABB), mesh units
			// Flag 8: a lone mesh's draws carry their cluster's first triangle as first instance (visibility resolve IDs).
			// Flag 16: its small clusters go to the software rasterizer (docs/ideas/software-raster.md), sized by these.
			float sw_pixel_scale; // pixels a world unit covers at view depth 1
			float sw_max_edge; // rendering/gpu_driven/software_raster_max_edge_px
			// Flag 128: the visibility resolve shades it, so it is not culled again for the colour pass.
			// Flag 256: its vertices move by nobody knows how much, so its margin is a guess of a third of the mesh.
			// Flag 64: a lone mesh of a joined draw, whose jobs follow each other and share count_slot and command_offset.
			float lod_light[4]; // MultiMeshCullJobRD::lod_light
		};
		static_assert(sizeof(ClusterJob) == 256);
		RID pipeline_cluster;
		RID pipeline_cluster_fill;
		// A run's cluster jobs in one dispatch over the copies the instance cull kept (gpu_driven/cluster_culling_batched,
		// multimesh_cull.glsl binding 11): a header the GPU fills with the indirect dispatch, then an entry per job.
		struct ClusterBatchEntry {
			uint32_t job;
			uint32_t first_group; // and items: written by the GPU
			uint32_t items;
			uint32_t first_fill_group;
			uint32_t records_address[2];
			uint32_t clusters_address[2];
			uint32_t records_size; // vec4s
			uint32_t pad[3];
		};
		static_assert(sizeof(ClusterBatchEntry) == 48);
		static constexpr uint32_t CLUSTER_BATCH_HEADER_BYTES = 32;
		RID pipeline_cluster_setup; // these three invalid without buffer device addresses
		RID pipeline_cluster_batched;
		RID pipeline_cluster_fill_batched;
		RID cluster_batch_buffer;
		uint32_t cluster_batch_capacity = 0; // entries, over all runs of a render
		uint32_t cluster_batch_needed = 0;
		uint32_t cluster_batch_used = 0;
		LocalVector<ClusterBatchEntry> cluster_batch_entries; // scratch
		// One run's cluster jobs: those batched (entries first_entry onwards) and those dispatched alone.
		struct ClusterRun {
			uint32_t first_entry = 0;
			uint32_t entry_count = 0;
			uint32_t fill_groups = 0;
			LocalVector<uint32_t> singles;
			LocalVector<RID> buffers; // reached by address: the MultiMeshes' records and the clusters' tables
		};
		LocalVector<ClusterJob> cluster_jobs;
		LocalVector<RID> cluster_job_multimesh; // null for a lone mesh
		LocalVector<RID> cluster_job_table;
		LocalVector<RID> cluster_job_index_array;
		LocalVector<uint32_t> cluster_job_group; // jobs of the joined draw it starts (1: its own alone), 0: a later one of a joined draw
		uint32_t cluster_commands_used = 0; // uints
		uint32_t cluster_counts_used = 0; // uints after the count slots
		uint32_t cluster_jobs_dispatched = 0;
		uint32_t cluster_job_capacity = 0;
		uint32_t cluster_command_capacity = 0; // uints
		uint32_t cluster_count_capacity = 0; // uints after the count slots
		uint32_t cluster_job_needed = 0;
		uint32_t cluster_command_needed = 0;
		uint32_t cluster_count_needed = 0;
		RID cluster_job_buffer;
		// Two buffers, each under MM_CULL_MAX_BUFFER_BYTES: the compacted commands (5 uints per cluster), and the
		// counts (cluster_job_capacity count slots, then per cluster the records it survived in).
		RID cluster_command_buffer;
		RID cluster_count_buffer;
		RID dummy_buffer; // set 1 for a lone mesh
		RID dummy_set;
		bool view_shadow = false;
		// The shadow view's texel in world metres, for shadow thinning (Job.shadow_thin): set by the shadow pass after
		// _mm_cull_view(), which resets it to 0 (no thinning).
		float view_shadow_texel = 0.0f;
		// A shadow layer drawn for a cache (lod_distance_multiplier 0, PR 443's whole, rect and band layer draws): what
		// it draws must not depend on the camera, or pages drawn at different times disagree and never update.
		bool view_camera_free = false;
		Vector3 shadow_record_eye; // view_eye in kept shadow layers
		bool lamp_moving_casters = false; // the shadow view being filled is drawn every frame, not kept (_mm_cull_set_view())
		Vector3 view_origin; // the view's own position (the light's, in a shadow)
		bool cluster_supported = false;
		// Software rasterizer (docs/ideas/software-raster.md): the clusters the camera's prepass culls append
		// (multimesh_cull.glsl binding 15), and per cluster job its SOFTWARE_RASTER_JOB_UINTS (software_raster.glsl).
		RID sw_list_buffer;
		uint32_t sw_list_capacity = 0; // clusters
		uint32_t sw_list_needed = 0;
		RID sw_job_buffer; // cluster_job_capacity jobs
		LocalVector<uint32_t> sw_job_data;
	} mm_cull;

	static bool _mm_cull_stats_enabled();
	void _mm_cull_begin(const RenderDataRD *p_render_data, bool p_scene = true);
	void _mm_cull_perf_features();
	static void _mesh_hiz_counts_read(const Vector<uint8_t> &p_data);
	static void _mm_cull_prepass_read(const Vector<uint8_t> &p_data);
	static void _mm_cull_tally_read(const Vector<uint8_t> &p_data);
	static void _mm_cull_parts_read(const Vector<uint8_t> &p_data);
	static void _mm_cull_cluster_batch_read(const Vector<uint8_t> &p_data);
	// Tests each part of the kept records on its own after a record cull (MultiMeshCull::PartJob): the commands in
	// [p_from, p_to) for p_run (multimesh_cull.glsl's RUN_*). _mm_parts_reset() starts a prepass's or a re-cull's lists.
	void _mm_parts_reset(bool p_keep_totals = false);
	void _mm_parts_dispatch(RD::ComputeListID p_list, uint32_t p_from, uint32_t p_to, uint32_t p_run, bool p_camera_only, RID p_occlusion_set);
	static bool _part_poses_declared(const GeometryInstanceForwardClustered *p_instance);
	// The part job of a mesh part's cull job, plus one; 0: its parts are drawn with their record.
	uint32_t _mm_cull_part_job(const GeometryInstanceForwardClustered *p_instance, const MultiMeshCull::Job &p_job, float p_motion_margin, float p_room);

	// Streamed geometry drawn from its resident pages (docs/ideas/geometry-streaming-pool.md, step 4): this render's
	// traversal (null: rendering/streaming/raster_pages off, or no mesh shading), its view and jobs.
	RendererRD::GeometryPageRaster *page_raster = nullptr;
	void _pages_set_view(const Projection &p_projection, const Transform3D &p_transform, float p_view_height, float p_z_near, const Vector3 &p_main_eye);
	// Whether the surface will draw from its pages in this view (MultiMesh copies too), before its MultiMesh cull job.
	// The reach a mesh declares its vertex code moves vertices past the rest box (custom AABB beyond the rest AABB, in
	// the mesh's units); -1 when it declares no box.
	static float _mesh_declared_reach(RID p_mesh);
	static float _instance_motion_margin(const GeometryInstanceForwardClustered *p_instance);
	bool _pages_wanted(GeometryInstanceSurfaceDataCache *p_surface);
	// p_cull_job: the MultiMesh cull job whose visible records a MultiMesh's page job walks (0xFFFFFFFF: none).
	void _pages_pass_agrees(const GeometryInstanceSurfaceDataCache *p_surface, SceneShaderForwardClustered::ShaderData *p_shader, const SceneShaderForwardClustered::ShaderData::PipelineKey &p_key, uint32_t p_hash, bool p_color, RID &r_pipeline);
	uint32_t _pages_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_cull_command = 0, uint32_t p_cull_bands = 1);
	void _pages_dispatch();
	void _mm_cull_set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, const RenderSceneDataRD *p_scene_data);
	void _mm_cull_clear_view() { mm_cull.view_valid = false; }
	// A shadow view's cull state (_mm_cull_set_view() and the receiver mask), kept for a multi-view job.
	struct MultiMeshViewCull {
		Plane planes[6];
		uint32_t plane_count = 0;
		Vector3 eye;
		bool lod = false;
		float lod_multiplier = 0.0f;
		float lod_threshold = 0.0f;
		float lod_floor = 0.0f;
		bool camera_free = false;
		bool ranges = true;
		uint32_t receiver_mask = 0xFFFFFFFF;
		float shadow_texel = 0.0f; // MultiMeshCull::view_shadow_texel (JobView.texel.x)
	};
	void _mm_cull_view_snapshot(MultiMeshViewCull &r_view) const;
	// One job for a MultiMesh surface in the cascades of p_mask (at their p_lods), 0xFFFFFFFF when it can't be one.
	uint32_t _mm_cull_multi_view_job(GeometryInstanceSurfaceDataCache *p_surface, const MultiMeshViewCull *p_views, const uint32_t *p_lods, uint32_t p_mask);
	// The element's job and command (or 0 for none), recorded as its list is filled.
	static uint32_t _mm_band_lod(uint32_t p_lod_index, uint32_t p_levels, uint32_t p_band);
	// Where band p_band's records start in a job's list, from its list offset, as the cull fill writes them
	// (multimesh_cull.glsl, band_start()): each band holds count records, or in a multi-view job count for each view that
	// reaches the band. A mesh part's draws read from there (first instance, assembly_band_base).
	static _FORCE_INLINE_ uint32_t _mm_job_band_start(const MultiMeshCull::Job &p_job, uint32_t p_band) {
		if (p_job.views == 0) {
			return p_band * p_job.count;
		}
		uint32_t views = 0;
		for (uint32_t b = 0; b < p_band; b++) {
			views += (p_job.assembly[1] >> (b * 4)) & 0xF;
		}
		return views * p_job.count;
	}
	// The MultiMesh cull's visible records of one GPU-culled draw (element cull_command != 0), for a GPU pass that draws
	// the same records another way (paged MultiMesh copies, docs/ideas/cluster-blas-main.md): the same frustum, range,
	// thinning and LOD bands as its indirect draws. Band b (0 to bands - 1, at LOD _mm_band_lod(lod_index, band_levels, b))
	// lists list_buffer[list_offset + b * count + i] for i < counter_buffer[counter_index + b] (uints): the record in
	// bits 0-23, its range fade in 24-31. (Not a multi-view job's.) The prepass's phase 2 appends after the counts
	// counter_snapshot_buffer holds at the same index (phase 1's). Written by _mm_cull_begin()'s and the passes' cull
	// dispatches (multimesh_cull.glsl), so a pass reading it goes after them; valid for this frame.
	struct MultiMeshVisibleList {
		RID list_buffer;
		RID counter_buffer;
		RID counter_snapshot_buffer;
		uint32_t list_offset = 0;
		uint32_t count = 0; // the MultiMesh's records (the list's stride per band)
		uint32_t bands = 1;
		uint32_t counter_index = 0;
		uint32_t job = 0;
	};
	bool _mm_cull_visible_list(const RenderElementInfo &p_info, MultiMeshVisibleList &r_list) const;
	// p_paged: the surface draws from its geometry pages (_pages_wanted()): one band, and no occlusion of whole records
	// (the list must be final when the page traversal reads it; the task stage tests each cluster against the pyramid).
	void *_mm_cull_drawn_surface(const GeometryInstanceSurfaceDataCache *p_surface) const;
	bool _mm_cull_joins_levels(const GeometryInstanceSurfaceDataCache *p_surface) const;
	uint32_t _mm_cull_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, uint32_t &r_list_offset, uint32_t &r_bands, uint32_t &r_job, uint32_t &r_band_levels, bool &r_joined_levels, bool p_paged = false);
	bool _mm_clusters_allowed(const GeometryInstanceSurfaceDataCache *p_surface) const;
	// Step 5: the element's cluster job (1 + index, 0: none), for a mesh with clusters drawn at full detail.
	bool _mm_cluster_job(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_instance_job, MultiMeshCull::ClusterJob &r_job) const;
	uint32_t _mm_cluster_join(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, const MultiMeshCull::ClusterJob *const *p_jobs, uint32_t p_count, uint32_t p_stat_view);
	uint32_t _mm_cluster_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, uint32_t p_instance_job, uint32_t p_bands, uint32_t p_band_levels, uint32_t &r_cluster_bands);
	// The cluster jobs of one run from p_from on: _mm_cluster_prepare() (before the compute list) picks them and uploads
	// the batch's table; _mm_cluster_dispatch() records them in p_list.
	void _mm_cluster_prepare(uint32_t p_from, bool p_occlusion, uint32_t p_run, MultiMeshCull::ClusterRun &r_run, bool p_opaque_only = false);
	void _mm_cluster_dispatch(RD::ComputeListID p_list, const MultiMeshCull::ClusterRun &p_jobs, RID p_occlusion_set, uint32_t p_run);
	static float _lod_drop_scale(const GeometryInstanceForwardClustered *p_instance);
	static bool _mm_cull_worth_job(const GeometryInstanceForwardClustered *p_instance, uint32_t p_index_count);
	bool _mm_cull_record_ranges(const GeometryInstanceForwardClustered *p_instance) const;
	// p_shadows: the shadow views' jobs (their own --gpu-profile label, "MultiMesh Cull (Shadows)").
	void _mm_cull_dispatch(bool p_shadows = false);
	// After the depth prepass, before the motion pass: builds the pyramid (when p_depth is valid) and runs the
	// occlusion jobs. Without a pyramid they cull by the view alone, so their draws always get their instances.
	void _mm_cull_dispatch_occlusion(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, bool p_have_depth, bool p_before_normals = false);
	// Builds the prepass's depth pyramid once per frame (when the occlusion_culling setting is on, a single view and
	// a resolved prepass depth exist) and fills mm_cull.depth_pyramid and the occlusion UBO. Returns the pyramid, or
	// an invalid RID (the UBO then says disabled).
	RID _depth_pyramid_update(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, bool p_have_depth, bool p_force = false);
	// Step 5f: the receiver masks of this frame's masked directional cascades, from the camera's prepass depth.
	void _mm_receiver_masks_build(const RenderDataRD *p_render_data);
	// Two-phase prepass (step 5e): after phase 1's draws, the pyramid of its depth and phase 2's cull and commands.
	void _mm_cull_dispatch_phase_two(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers);
	// The MODE_CULL dispatches of one run: _mm_cull_run_prepare() (before the compute list) splits p_jobs into the
	// batched ones, their table uploaded, and those dispatched alone; _mm_cull_run_dispatch() records them in p_list
	// (sets 0 and 2 bound again after the pipeline switch), with push run and visible_filter.
	void _mm_cull_run_prepare(const LocalVector<uint32_t> &p_jobs, MultiMeshCull::CullRun &r_run);
	void _mm_cull_run_dispatch(RD::ComputeListID p_list, const MultiMeshCull::CullRun &p_run, uint32_t p_run_mode, uint32_t p_visible_filter, RID p_occlusion_set, uint32_t p_tally = 0);

	// Visibility buffer, phase 1 (docs/ideas/visibility-buffer.md): with BERLENGA_VIS_STATS=1 the camera's prepass
	// writes triangle IDs and a compute pass measures quad efficiency, printed at the next render (VIS_STATS line).
	// Visibility resolve, phase 2 (docs/ideas/visibility-buffer.md, rendering/forward_clustered/visibility_resolve): the
	// colour pass of static opaque meshes from the prepass's triangle IDs, one draw per material over the tiles it covers.
	// Phase 3 (visibility_resolve_multimesh): of MultiMeshes too, moving ones included.
	struct VisibilityResolve {
		struct Batch {
			SceneShaderForwardClustered::ShaderData *shader = nullptr;
			RID material_uniform_set;
			SceneShaderForwardClustered::ShaderSpecialization specialization = {};
			uint32_t first_element = 0; // its specialization is the batch's (the key holds every element bit that sets one)
			uint32_t elements = 0;
			bool multimesh = false;
			bool color_motion = false; // Writes motion vectors in the colour pass's second part (step 3i).
			bool normals = false; // The normal-roughness resolve has pixels of it.
		};
		struct BatchKey {
			const SceneShaderForwardClustered::ShaderData *shader = nullptr;
			RID uniform_set;
			uint64_t bits = 0; // _visibility_resolve_bits()

			bool operator==(const BatchKey &p_other) const { return shader == p_other.shader && uniform_set == p_other.uniform_set && bits == p_other.bits; }
			static uint32_t hash(const BatchKey &p_key) {
				uint32_t h = hash_murmur3_one_64(uint64_t(uintptr_t(p_key.shader)));
				h = hash_murmur3_one_64(p_key.uniform_set.get_id(), h);
				return hash_fmix32(hash_murmur3_one_64(p_key.bits, h));
			}
		};
		bool meshes = false; // the settings, where the view can: plain meshes, MultiMeshes
		bool multimeshes = false;
		bool list_records = false; // the camera's opaque list is being filled: its MultiMeshes are offered to the resolve
		bool active = false; // this frame's camera render resolves
		uint32_t pass_key = 0; // _visibility_resolve_pass_key(): the view's last colour pass until this frame's is known
		LocalVector<uint32_t> keys; // per opaque element: its batch + 1, 0: drawn forward
		LocalVector<SceneShaderForwardClustered::ShaderSpecialization> element_specialization; // set by the colour pass
		// Set by the camera's normal-roughness prepass for the software rasterizer's normal-roughness resolve.
		LocalVector<SceneShaderForwardClustered::ShaderSpecialization> prepass_specialization;
		uint64_t fill_usec = 0; // BERLENGA_VIS_STATS=1: processor time in _visibility_resolve_records()
		bool prepared = false; // _visibility_resolve_prepare() and _tiles() ran for this render (the normal-roughness resolve's)
		LocalVector<Batch> batches;
		LocalVector<uint32_t> table; // VisibilityResolveElement per opaque element (visibility_resolve_inc.glsl)
		LocalVector<uint32_t> record_words; // VisibilityResolveMultiMesh per MultiMesh, after the elements in table_buffer
		RID table_buffer;
		uint32_t table_capacity = 0;
		uint32_t resolved_elements = 0;
		uint32_t resolved_multimeshes = 0;
		// Why a MultiMesh surface is drawn forward, in the order of PERF_RESOLVE_LEFT_SURFACE and on.
		enum LeftOut {
			LEFT_SURFACE, // No depth draw, no triangles, or a surface the renderer splits or dices.
			LEFT_INSTANCE, // Particles, skinning, an indirect draw, a mirror, a fade, a lightmap, a streamed page.
			LEFT_MATERIAL, // Blending, a stencil, a depth test of its own, DEPTH written, light per vertex.
			LEFT_WAITING, // Its shader or pipeline is not ready for this view's colour pass yet.
			LEFT_BUFFERS, // No buffer address, or more triangles than an ID can name.
			LEFT_MAX,
		};
		uint32_t offered_multimeshes = 0; // Of the camera's opaque list, while the resolve takes MultiMeshes.
		uint32_t left_out[LEFT_MAX] = {};
		VisibilityResolveTilesShaderRD tiles_shader;
		RID tiles_version;
		RID tiles_pipelines[3]; // Count, args, scatter (visibility_resolve_tiles.glsl).
		RID tile_buffer; // Every batch's tiles, one after another.
		uint32_t tile_capacity = 0; // uints
		Size2i tiles_size; // The drawn part of the view, in pixels.
		RID tile_draw_buffer; // Per batch, its indirect draw.
		RID tile_cursor_buffer;
		uint32_t tile_batch_capacity = 0;
	} visibility_resolve;
	static constexpr uint32_t VISIBILITY_RESOLVE_ELEMENT_UINTS = 48; // 192 bytes
	static constexpr uint32_t VISIBILITY_RESOLVE_MULTIMESH_UINTS = 12; // VisibilityResolveMultiMesh before its bands
	static constexpr uint32_t VISIBILITY_RESOLVE_BAND_UINTS = 8; // VisibilityResolveBand
	bool _visibility_resolve_wanted(const RenderDataRD *p_render_data, bool p_reflection_probe, bool p_voxelgi, Ref<RenderSceneBuffersRD> p_render_buffers);
	void _visibility_resolve_prepare(const RenderDataRD *p_render_data);
	bool _visibility_resolve_debug_draw_ok() const;
	void _visibility_resolve_begin(bool p_wanted);
	void _visibility_resolve_tiles(const Ref<RenderSceneBuffersRD> &p_render_buffers);
	void _visibility_resolve_count();
	uint32_t _visibility_resolve_records(const GeometryInstanceSurfaceDataCache *p_surface, RenderElementInfo &r_info, uint32_t p_element);
	uint64_t _visibility_resolve_bits(const GeometryInstanceSurfaceDataCache *p_surface, const RenderElementInfo &p_info, bool p_multimesh) const;
	uint32_t _visibility_resolve_pass_key(RD::FramebufferFormatID p_framebuffer_format, uint32_t p_color_pass_flags, const SceneShaderForwardClustered::ShaderSpecialization &p_base_specialization, bool p_directional_soft_shadows) const;
	// What ShaderData::visibility_resolve.ready holds: an element's bits in this view's colour pass.
	uint64_t _visibility_resolve_ready_key(uint64_t p_bits) const { return (uint64_t(visibility_resolve.pass_key) << 32) | hash_murmur3_one_64(p_bits); }
	void _visibility_resolve_records_forward();
	bool _visibility_resolve_one_call(const GeometryInstanceSurfaceDataCache *p_surface, const SceneShaderForwardClustered::ShaderData *p_shader) const;
	// DrawCall::uv_offset of a prepass draw the resolve shades.
	static uint32_t _visibility_resolve_push(uint32_t p_bits, uint32_t p_band) { return 0x80000000u | (p_band << 5) | p_bits; }
	static bool _region_is_rendered_part(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers);
	void _dynamic_render_size_hold(Ref<RenderSceneBuffersRD> p_render_buffers, const RenderDataRD *p_render_data, const char *p_reason, bool p_screen_reads_scaled = false);
	void _visibility_resolve_draw(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, const RenderListParameters *p_params);
	void _visibility_resolve_draw_normal_roughness(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, RID p_uniform_set);
	void _visibility_resolve_normal_roughness(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, RID p_normal_roughness, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index);

	// Software rasterizer for small triangles (docs/ideas/software-raster.md, rendering/gpu_driven/software_raster): in
	// the camera's prepass the clusters of resolvable static meshes that are small on screen are rasterized in compute
	// (software_raster.glsl) into a 64-bit visibility buffer started from the hardware prepass's depth; an emit pass
	// writes what they won into the depth and triangle IDs, the normal-roughness resolve their normals, and the colour
	// pass's visibility resolve shades them.
	struct SoftwareRaster {
		SoftwareRasterShaderRD shader;
		RID shader_version;
		RID pipeline_seed;
		RID pipeline_raster;
		SoftwareRasterEmitShaderRD emit_shader;
		RID emit_version;
		HashMap<RD::FramebufferFormatID, RID> emit_pipelines;
		bool initialized = false;
		bool supported = false;
		bool view = false; // the camera's opaque list is being filled with software raster jobs
		bool active = false; // this render has software raster jobs
		float pixel_scale = 0.0f;
		float max_edge = 2.0f;
		uint32_t jobs = 0;
		uint32_t clusters = 0; // clusters of this render's jobs (the list's worst case)
		uint32_t reuse_jobs = 0; // jobs with per-cluster vertex lists (vertex reuse)
		bool edge_bound = false; // the split tests each cluster's longest edge (cluster job flag 32)
		RID vis_buffer;
		Size2i vis_size;
		bool stats_pending = false;
	} software_raster;
	static constexpr uint32_t SOFTWARE_RASTER_JOB_UINTS = 16;
	static constexpr uint32_t SOFTWARE_RASTER_MAX_CLUSTERS = (1u << 25) - 1; // the visibility buffer's 25 bit slot
	bool _software_raster_initialize();
	void _software_raster_begin(const RenderDataRD *p_render_data, bool p_resolve_wanted, bool p_reverse_cull);
	bool _software_raster_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_cluster_job, uint32_t p_element, uint32_t &r_instance_flags);
	void _software_raster_run(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, RID p_depth_texture);
	void _software_raster_stats_print();

	// The compute rasterizer of the sun's shadow maps (docs/ideas/software-raster.md, "Moving plants",
	// rendering/gpu_driven/shadow_compute_raster; render_compute_raster.cpp): the GPU-culled MultiMeshes of the
	// orthographic shadow passes, whose material's own vertex stage scene_compute_raster.glsl runs per meshlet. With
	// rendering/gpu_driven/prepass_compute_raster the camera's depth prepass too, for those the visibility resolve shades.
	static constexpr uint32_t COMPUTE_RASTER_PACK_MAX = 16; // RASTER_PACK_MAX
	struct ComputeRaster {
		// Where an element is drawn: a shadow pass, or the camera's prepass.
		struct View {
			bool visibility = false; // The camera's, from the opaque list; else from the secondary one.
			bool flip_cull = false;
			bool shadow_views = false;
			float texel = 0.0f; // World units a pixel, in a perspective view at a distance of 1.
			float distance = 0.0f; // To the element's nearest point, in a perspective view.
		};
		struct Draw {
			RID pipeline;
			RID material_uniform_set;
			// What the shader reaches by the addresses in call.
			RID meshlet_buffer;
			RID records_buffer;
			RID states_buffer;
			RID parts_buffer;
			uint32_t command = 0; // Its culled command; by clusters, its job's first in cluster_command_buffer.
			uint32_t clusters = 0; // Drawn by clusters: at most this many commands, count_slot says how many.
			uint32_t count_slot = 0;
			uint64_t triangles = 0; // Before the cull.
			uint32_t call[24] = {}; // DrawCall with USE_COMPUTE_RASTER (scene_forward_clustered_inc.glsl).
		};
		// The draws of one pass with one pipeline and material: a dispatch.
		struct Batch {
			RID pipeline;
			RID material_uniform_set;
			uint32_t draw_from = 0;
			uint32_t draw_count = 0;
			uint32_t first_block = 0; // Its draws lie in the GPU's tables in blocks of 64 that no other batch shares.
			uint32_t block_count = 0;
		};
		struct Pass {
			uint32_t batch_from = 0;
			uint32_t batch_count = 0;
			Rect2i rect;
			RID rp_uniform_set;
			RID views_buffer; // Single-pass cascades.
			uint32_t depth_offset = 0; // Its first word in depth_buffer.
		};
		// What one frame's shadow passes, or its camera's prepass, draw, and the buffers that takes.
		enum Left : uint8_t {
			LEFT_NOTHING, // Compute draws it.
			LEFT_OTHER,
			LEFT_UNCUT, // No GPU cull: a single mesh, or a MultiMesh too light for a job.
			LEFT_PAGES, // Drawn from streamed pages.
			LEFT_FORWARD, // The visibility resolve does not shade it.
			LEFT_MATERIAL,
			LEFT_MESH, // Its meshlets are being built, or have no room.
			LEFT_HEAVY, // A level of too many triangles, without clusters either.
			LEFT_LARGE, // Triangles too large for compute.
			LEFT_CLUSTERS,
			LEFT_NORMALS,
			LEFT_WAITING, // Its pipeline is compiling.
			LEFT_LIMIT, // No memory or names left.
			LEFT_FEW, // Its pass had too few triangles for a dispatch.
			LEFT_OFF, // The setting is off, or the device has no compute rasterizer.
			LEFT_MAX,
		};
		struct Work {
			LocalVector<Pass> passes;
			LocalVector<Draw> draws;
			LocalVector<Batch> batches;
			LocalVector<uint8_t> drawn; // Per element of the list.
			uint32_t block_count = 0;
			uint32_t cluster_sums = 0;
			uint64_t depth_bytes = 0;
			uint64_t groups = 0; // Before the cull, at most.
			LocalVector<uint32_t> draw_data; // The count pass's draws.
			LocalVector<uint32_t> call_data;
			LocalVector<uint32_t> batch_data;
			RID draw_buffer; // draw_data
			RID call_buffer; // call_data: the draws' DrawCall.
			RID count_buffer; // Per draw, its instances, the first of them and the workgroups before it in its block.
			RID block_buffer; // Per block, the workgroups of its batch's blocks before it.
			RID batch_buffer; // Per batch, its blocks and its workgroups.
			RID args_buffer; // Per batch, its dispatch.
			RID cluster_sum_buffer; // Per command of the draws by clusters, the workgroups before it in its draw.
			RID pass_buffer; // RasterPass per pass.
			RID depth_buffer; // A word a pixel (the camera's: two), every pass's rectangle after the other.
			LocalVector<RID> big_buffers; // Per pass, the triangles too large for compute, and their indirect draw.
			uint32_t big_triangles = 0;
			uint32_t depth_capacity = 0; // Bytes.
			uint32_t block_capacity = 0;
			uint32_t batch_capacity = 0;
			uint32_t cluster_sum_capacity = 0;
			uint32_t pass_capacity = 0;
			uint32_t stat_waiting = 0; // Elements whose pipeline was still compiling.
			uint32_t stat_refused[5] = {}; // Per reason: material, mesh, large triangles, clusters, normals.
			LocalVector<uint8_t> left; // Per element, why the hardware draws it (Left).
			bool thin_casters = false; // A draw of the camera's is of render_mode thin_shadow_caster.
			uint32_t stat_over_limit = 0; // Left to the hardware for the memory or the names they would take.

			void begin(uint32_t p_elements) {
				passes.clear();
				draws.clear();
				batches.clear();
				drawn.resize(p_elements);
				if (p_elements > 0) {
					memset(drawn.ptr(), 0, p_elements);
				}
				left.resize(p_elements);
				if (p_elements > 0) {
					memset(left.ptr(), LEFT_OTHER, p_elements);
				}
				block_count = 0;
				cluster_sums = 0;
				depth_bytes = 0;
				groups = 0;
				stat_waiting = 0;
				memset(stat_refused, 0, sizeof(stat_refused));
				stat_over_limit = 0;
				thin_casters = false;
			}
		};
		Work shadows;
		Work camera;
		// For the perf counters, of the one render after they were read: how many triangles compute drew, and why the
		// hardware drew the others: the shadows' and the camera's.
		bool tally_asked = false; // The counters were read since the last tally.
		bool tally_wanted = false; // In this render.
		PackedInt32Array tally_rows[2]; // Per draw the GPU culls, its counter, its triangles a record and its Left.
		PackedInt64Array tally_sums[2]; // The other draws' triangles, by Left.
		bool camera_normals = false; // A pass reads the normals of what camera drew: the resolve writes them.
		LocalVector<int> pass_of; // Per shadow pass, its entry in shadows.passes, -1: none.
		SoftwareRasterShaderRD args_shader;
		RID args_version;
		RID args_pipelines[3]; // MODE_COMPUTE_RASTER_COUNT, _ARGS, _BASES.
		ComputeRasterEmitShaderRD emit_shader;
		RID emit_version;
		HashMap<RD::FramebufferFormatID, RID> emit_pipelines[6]; // Depth, large triangles; the same with visibility IDs; and those marking thin casters.
		bool initialized = false;
		bool supported = false;
	} compute_raster;
	bool _compute_raster_initialize();
	bool _compute_raster_element(ComputeRaster::Work &r_work, const ComputeRaster::View &p_view, uint32_t p_element);
	void _compute_raster_pass_batches(ComputeRaster::Work &r_work, uint32_t p_draw_from, ComputeRaster::Pass &r_pass);
	void _compute_raster_shadows();
	void _compute_raster_camera_begin(const RenderDataRD *p_render_data, bool p_wanted, const Size2i &p_size, RID p_rp_uniform_set, const SceneShaderForwardClustered::ShaderSpecialization &p_base_specialization, RID p_normal_roughness);
	void _compute_raster_tally(const ComputeRaster::Work &p_work, RenderListType p_list, uint32_t p_from, uint32_t p_count, bool p_camera);
	void _compute_raster_tally_shadows();
	bool _compute_raster_tally_read_back(bool p_camera);
	static void _compute_raster_tally_read(const Vector<uint8_t> &p_data, const PackedInt32Array &p_rows, const PackedInt64Array &p_sums, bool p_camera);
	void _compute_raster_camera(const RenderDataRD *p_render_data, const Ref<RenderSceneBuffersRD> &p_render_buffers, uint32_t p_phase);
	void _compute_raster_print(const char *p_name, const ComputeRaster::Work &p_work);
	void _compute_raster_upload(ComputeRaster::Work &r_work, uint32_t p_big_triangles);
	void _compute_raster_dispatch(ComputeRaster::Work &r_work, uint32_t p_command_offset);
	void _compute_raster_emit(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_framebuffer_format, const ComputeRaster::Work &p_work, uint32_t p_pass, bool p_visibility);
	void _compute_raster_free();
	// The checks the visibility resolve makes on an opaque element (_visibility_resolve_prepare()), and its element table
	// entry (VISIBILITY_RESOLVE_ELEMENT_UINTS; the key words left 0): false when it is drawn forward. p_cluster_ids: the
	// lone mesh draws by clusters with their first triangle as first instance, so the IDs index its cluster buffer.
	bool _visibility_resolve_element_ok(const GeometryInstanceSurfaceDataCache *p_surface, bool p_uses_lightmap);
	bool _visibility_resolve_element_fill(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, bool p_cluster_ids, uint32_t *r_entry);

	struct VisibilityStats {
		VisibilityStatsShaderRD shader;
		RID shader_version;
		RID pipeline;
		RID buffer; // STATS_UINTS uints (visibility_stats.glsl)
		RID classes; // one uint per opaque element: its class (visibility_stats.glsl, CLASS_*)
		uint32_t classes_capacity = 0;
		LocalVector<uint32_t> class_data;
		bool pending = false;
		static constexpr uint32_t STATS_UINTS = 14;
		Size2i size;
	} visibility_stats;
	static bool _visibility_stats_enabled();
	void _visibility_stats_dispatch(Ref<RenderSceneBuffersRD> p_render_buffers, const Size2i &p_drawn_size);
	// Step 5j: notes an element's job for the visible-record filter, and the marks pass after the prepass.
	void _mm_visible_note(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_cull_command, uint32_t p_job, uint32_t p_cluster_job);
	void _mm_visible_marks(Ref<RenderSceneBuffersRD> p_render_buffers);
	void _visibility_stats_print();
	RID _mm_cull_list_buffer() const;
	// Multi-view jobs (single-pass shadow cascades): their views, 2 to 4; returns the Job.views value, 0 if out of room.
	uint32_t _mm_cull_job_views_add(const MultiMeshCull::JobView *p_views, uint32_t p_count);
	RID _mm_cull_occlusion_set(RID p_pyramid, RID p_uniform_buffer = RID());
	virtual void _render_buffers_debug_draw(const RenderDataRD *p_render_data) override;

	// The ray-traced GI tier (docs/ideas/raster-selective-rt-tier.md): a raster frame whose ambient light comes from a
	// ray-traced diffuse gather, written into the GI buffers SDFGI and VoxelGI write (RB_TEX_AMBIENT). The base
	// renderer has no ray tracing; the path tracing renderer answers both.
	virtual bool _rt_gi_wanted(const RenderDataRD *p_render_data) { return false; }
	// After the depth + normal-roughness prepass and before the opaque pass. False when the gather could not run this
	// frame (its pipeline still building): the GI buffers then hold alpha 0 and the raster ambient stays.
	virtual bool _render_rt_gi(RenderDataRD *p_render_data, const RendererRD::MaterialStorage::Samplers &p_samplers, uint32_t p_uniform_buffer_index, const Color &p_default_bg_color) { return false; }

	// 3D scaling/upscaling shared between the raster and raytraced render paths.
	enum Scale3DMode {
		SCALE_3D_NONE,
		SCALE_3D_FSR2,
		SCALE_3D_MFX,
		SCALE_3D_DLSS,
	};

	// Optional DLSS Ray Reconstruction guide buffers. Supplied by the caller so
	// the shared upscaler does not depend on the raytracing subsystem (the
	// raytraced path fills these in; the raster path leaves them inactive).
	struct DLSSRRGuideBuffers {
		bool active = false;
		RID diffuse_albedo;
		RID specular_albedo;
		RID normal_roughness;
		RID specular_motion_vectors;
	};

	Scale3DMode _resolve_scale_3d_mode(Ref<RenderSceneBuffersRD> p_render_buffers) const;
	Scale3DMode _resolve_scale_3d_mode(RSE::ViewportScaling3DMode p_mode) const;
	void _render_3d_upscaling(const RenderDataRD *p_render_data, Scale3DMode p_scale_type, bool p_using_taa, double p_time_step, const DLSSRRGuideBuffers &p_dlss_rr);
	virtual void _free_rt_viewport_state(RenderSceneBuffersRD *p_render_buffers);
	// Compiles pipelines a subclass draws the surface with, after the surface cache's own were queued.
	virtual void _mesh_generate_extra_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache) {}

	virtual void _render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region, float p_exposure_normalization) override;
	virtual void material_bake_prepare(RID p_framebuffer) override;
	virtual bool material_bake_is_ready(const PagedArray<RenderGeometryInstance *> &p_instances) override;
	virtual void _render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) override;
	virtual void _render_sdfgi(Ref<RenderSceneBuffersRD> p_render_buffers, const Vector3i &p_from, const Vector3i &p_size, const AABB &p_bounds, const PagedArray<RenderGeometryInstance *> &p_instances, const RID &p_albedo_texture, const RID &p_emission_texture, const RID &p_emission_aniso_texture, const RID &p_geom_facing_texture, float p_exposure_normalization) override;
	virtual bool _render_particle_collider_heightfield(RID p_fb, const Transform3D &p_cam_transform, const Projection &p_cam_projection, const PagedArray<RenderGeometryInstance *> &p_instances, bool p_clear) override;

public:
	static RenderForwardClustered *get_singleton() { return singleton; }

	// Call before the depth prepass of a frame (e.g. while filling the render list) to have the pyramid built this
	// frame even when no MultiMesh occlusion job asked for it.
	void request_depth_pyramid();
	// The last pyramid built for these render buffers (texture invalid if none); check frame against the current
	// frame number to tell this frame's from last frame's.
	DepthPyramid get_depth_pyramid(const Ref<RenderSceneBuffersRD> &p_render_buffers) const;

	// True when FRONT_FACING follows the mesh winding on mirrored instances instead of the screen winding.
	bool is_front_facing_preserved_when_mirrored() const { return preserve_front_facing_when_mirrored; }

	ClusterBuilderSharedDataRD *get_cluster_builder_shared() { return &cluster_builder_shared; }
	RendererRD::SSEffects *get_ss_effects() { return ss_effects; }

	/* callback from updating our lighting UBOs, used to populate cluster builder */
	virtual void setup_added_reflection_probe(const Transform3D &p_transform, const Vector3 &p_half_size) override;
	virtual void setup_added_light(const RSE::LightType p_type, const Transform3D &p_transform, float p_radius, float p_spot_aperture, const Vector2 &p_area_size) override;
	virtual void setup_added_decal(const Transform3D &p_transform, const Vector3 &p_half_size) override;

	virtual void base_uniforms_changed() override;

	/* SDFGI UPDATE */

	virtual void sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) override;
	RID sdfgi_get_ubo() const { return gi.sdfgi_ubo; }

	/* GEOMETRY INSTANCE */

	virtual RenderGeometryInstance *geometry_instance_create(RID p_base) override;
	virtual void geometry_instance_free(RenderGeometryInstance *p_geometry_instance) override;
	virtual void set_undrawn_views(const LocalVector<UndrawnView> &p_views) override { undrawn_views = p_views; }
	virtual void geometry_instances_prepare(bool p_undrawn_only) override;

	virtual uint32_t geometry_instance_get_pair_mask() override;
	virtual bool geometry_instance_supports_assembly_parts() const override { return true; }
	virtual bool geometry_instance_supports_ray_only() const override { return true; }

	/* PIPELINES */

	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) override;
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override;

	/* SHADER LIBRARY */

	virtual void enable_features(BitField<FeatureBits> p_feature_bits) override;
	virtual String get_name() const override;

	virtual bool free(RID p_rid) override;

	virtual void update() override;

	RenderForwardClustered();
	~RenderForwardClustered();
};
} // namespace RendererSceneRenderImplementation
