/**************************************************************************/
/*  render_forward_mobile.h                                               */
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
#include "servers/rendering/renderer_rd/effects/gsr2.h"
#ifdef METAL_ENABLED
#include "servers/rendering/renderer_rd/effects/metal_fx.h"
#endif
#include "servers/rendering/renderer_rd/effects/half_size_blend.h"
#include "servers/rendering/renderer_rd/effects/screen_space_shadows.h"
#include "servers/rendering/renderer_rd/effects/ss_effects.h"
#include "servers/rendering/renderer_rd/forward_mobile/cluster_compact_rd.h"
#include "servers/rendering/renderer_rd/forward_mobile/scene_shader_forward_mobile.h"
#include "servers/rendering/renderer_rd/multimesh_cull_job_rd.h"
#include "servers/rendering/renderer_rd/page_feedback_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/depth_pyramid.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/multimesh_cull.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/mesh_storage.h"

#define RB_SCOPE_MOBILE SNAME("mobile")
#define RB_TEX_SCREEN_SPACE_SHADOWS SNAME("screen_space_shadows")
#define RB_TEX_THIN_CASTERS SNAME("thin_casters")
#define RB_TEX_SSS_DIFFUSE SNAME("sss_diffuse")
#define RB_TEX_HALF_SIZE_COLOR SNAME("half_size_color")
#define RB_TEX_HALF_SIZE_DEPTH SNAME("half_size_depth")
#define RB_TEX_SSS_DIFFUSE_MSAA SNAME("sss_diffuse_msaa")
#define RB_TEX_SHADE_ONCE_DEPTH SNAME("shade_once_depth")

class ClusterBuilderRD;
class ClusterBuilderSharedDataRD;

namespace RendererSceneRenderImplementation {

class RenderForwardMobile : public RendererSceneRenderRD {
	friend SceneShaderForwardMobile;

protected:
	struct GeometryInstanceSurfaceDataCache;

private:
	static RenderForwardMobile *singleton;

	/* Scene Shader */

	enum {
		SCENE_UNIFORM_SET = 0,
		RENDER_PASS_UNIFORM_SET = 1,
		TRANSFORMS_UNIFORM_SET = 2,
		MATERIAL_UNIFORM_SET = 3,
	};

	enum {
		MAX_LIGHTMAPS = 8,
		MAX_RDL_CULL = 8, // maximum number of reflection probes, decals or lights we can cull per geometry instance
		INSTANCE_DATA_BUFFER_MIN_SIZE = 4096
	};

	enum RenderListType {
		RENDER_LIST_OPAQUE, //used for opaque objects
		RENDER_LIST_ALPHA, //used for transparent objects
		RENDER_LIST_SECONDARY, //used for shadows and other objects
		RENDER_LIST_MAX
	};

	/* Scene Shader */

	SceneShaderForwardMobile scene_shader;
	bool disable_ubershaders = false;
	bool assembly_parts = false; // Mesh parts under MultiMesh records (set 2 binding 2); not on GPUs with few storage buffers.
	PageFeedbackRD *page_feedback = nullptr; // PAGE_FEEDBACK requests (virtual textures), set 1 binding 37

	/* Render Buffer */

	// A color pass's framebuffer: with the post-process subpass (into a render target of so many samples) or without, its
	// color format and its rate image. A bit each in color_passes (_pipeline_color_pass()), by the view's own samples.
	enum PipelineTarget {
		PIPELINE_TARGET_LDR,
		PIPELINE_TARGET_ALPHA, // A transparent viewport, in the alpha color format.
		PIPELINE_TARGET_HDR,
		PIPELINE_TARGET_MAX
	};
	enum PipelineVRS {
		PIPELINE_VRS_NONE,
		PIPELINE_VRS,
		PIPELINE_VRS_DEPTH_RESOLVE, // MSAA under Adaptive rates, which keep the depth.
		PIPELINE_VRS_NONE_DEPTH_RESOLVE, // MSAA without rates, where something else reads the depth.
		PIPELINE_VRS_MAX
	};
	static constexpr uint32_t PIPELINE_SAMPLES_MAX = RD::TEXTURE_SAMPLES_8 + 1; // As RSE::ViewportMSAA.
	static constexpr uint32_t PIPELINE_POST_PASS_MAX = 1 + PIPELINE_SAMPLES_MAX;
	static constexpr uint32_t PIPELINE_COLOR_PASS_MAX = PIPELINE_POST_PASS_MAX * PIPELINE_TARGET_MAX * PIPELINE_VRS_MAX;
	static_assert(PIPELINE_COLOR_PASS_MAX <= 64);
	static constexpr uint64_t _pipeline_color_pass(bool p_subpass_post_pass, RD::TextureSamples p_target_samples, PipelineTarget p_target, PipelineVRS p_vrs) {
		const uint32_t post_pass = p_subpass_post_pass ? 1 + uint32_t(p_target_samples) : 0;
		return uint64_t(1) << (post_pass + PIPELINE_POST_PASS_MAX * (uint32_t(p_target) + PIPELINE_TARGET_MAX * uint32_t(p_vrs)));
	}

	struct GlobalPipelineData {
		union {
			uint32_t flags = 0;

			struct {
				uint32_t use_reflection_probes : 1;
				uint32_t use_lightmaps : 1;
				uint32_t use_multiview : 1;
				uint32_t use_16_bit_shadows : 1;
				uint32_t use_32_bit_shadows : 1;
				uint32_t use_shadow_cubemaps : 1;
				uint32_t use_shadow_dual_paraboloid : 1;
				uint32_t use_depth_prepass : PIPELINE_SAMPLES_MAX; // screen-space ambient occlusion: a bit for each of the views' samples
				uint32_t use_sss : PIPELINE_SAMPLES_MAX; // the light under skin, in its own target for the blur: likewise
				uint32_t use_material_bake : 1; // scenario_bake_material_prepare() gave the bake pass's framebuffer
				uint32_t use_object_motion : 1; // a temporal upscaler
			};
		};
		uint64_t color_passes[PIPELINE_SAMPLES_MAX] = {}; // _pipeline_color_pass(), by RD::TextureSamples

		bool has_color_passes() const {
			uint64_t any = 0;
			for (uint64_t passes : color_passes) {
				any |= passes;
			}
			return any != 0;
		}
		void add(const GlobalPipelineData &p_data) {
			flags |= p_data.flags;
			for (uint32_t i = 0; i < PIPELINE_SAMPLES_MAX; i++) {
				color_passes[i] |= p_data.color_passes[i];
			}
		}
		bool has_all(const GlobalPipelineData &p_data) const {
			bool all = (p_data.flags & ~flags) == 0;
			for (uint32_t i = 0; i < PIPELINE_SAMPLES_MAX; i++) {
				all = all && (p_data.color_passes[i] & ~color_passes[i]) == 0;
			}
			return all;
		}
		bool operator==(const GlobalPipelineData &p_data) const {
			for (uint32_t i = 0; i < PIPELINE_SAMPLES_MAX; i++) {
				if (color_passes[i] != p_data.color_passes[i]) {
					return false;
				}
			}
			return flags == p_data.flags;
		}
		bool operator!=(const GlobalPipelineData &p_data) const { return !(*this == p_data); }
	};

	class RenderBufferDataForwardMobile : public RenderBufferCustomDataRD {
		GDCLASS(RenderBufferDataForwardMobile, RenderBufferCustomDataRD);

	public:
		enum FramebufferConfigType {
			FB_CONFIG_RENDER_PASS, // Single pass framebuffer for normal rendering.
			FB_CONFIG_RENDER_AND_POST_PASS, // Two subpasses, one for normal rendering, one for post processing.
			FB_CONFIG_MAX
		};

		RID get_color_fbs(FramebufferConfigType p_config_type, bool p_resolve_depth = false);
		virtual void free_data() override;
		virtual void configure(RenderSceneBuffersRD *p_render_buffers) override;

		RID get_motion_vectors_fb();
		// What moves by itself, tested against the main pass's depth, for a temporal upscaler.
		RID get_object_motion_fb();

		// Temporal upscaling (docs/ideas/mobile-temporal-upscaling.md).
		struct Upscaling {
			uint64_t last_frame = UINT64_MAX; // upscaled
			uint32_t still_frames = 0; // in a row with the camera at rest
			Vector2 last_part; // Of the last motion texture, in UV, where something moved by itself in it; else 0.
			bool history_copied = false; // The history has its own copy of the last output, which a pass then drew over.
#ifdef METAL_MFXTEMPORAL_ENABLED
			RendererRD::MFXTemporalContext *mfx_context = nullptr;
			bool mfx_dynamic_content = false;
#endif
		} upscaling;
#ifdef METAL_MFXTEMPORAL_ENABLED
		// Returns true when the scaler is new, and has no history.
		bool ensure_mfx_temporal(RendererRD::MFXTemporalEffect *p_effect, bool p_dynamic_content);
#endif
		// Split lighting: the light under skin (its strength in the alpha), tested against the main pass's depth.
		RID get_sss_fb();
		// What a surface shaded once keeps (render_mode shade_once): its varyings, and a depth buffer of its own.
		RID get_shade_once_fb(const SceneShaderForwardMobile::ShaderData *p_shader, Vector<RID> &r_textures);
		// Blended surfaces of render_mode half_resolution: color and coverage, and the depth they are tested against.
		RID get_half_size_fb();
		// The camera's depth prepass (screen-space ambient occlusion): the main pass's depth buffer, resolved into the
		// single-sample depth texture when MSAA is on.
		RID get_depth_prepass_fb();

		RendererRD::SSEffects::SSAORenderBuffers ssao;

		// What the last frame drew this view with. A frame that needs more keeps to it until the pipelines are there.
		struct Drawn {
			bool valid = false;
			bool post_subpass = false;
			bool depth_prepass = false;
			bool sss = false;
			GlobalPipelineData needs;
		} drawn;
		uint64_t change_visible_ready_usec = 0; // When all in view was ready for the change being prepared; 0: not yet.

		// Two-phase occlusion of the camera's plants (docs/ideas/mobile-occlusion-culling.md): the depth pyramid of the last
		// frame that drew in two passes, and whether the second pass is worth it here.
		struct Occlusion {
			bool built = false; // the pyramid holds a frame of this size
			Projection view_projection; // as that frame drew
			Vector2 screen_texels; // half the depth it was built from
			float levels = 0.0f;
			uint64_t last_frame = 0; // drawn
			uint32_t frames_in_a_row = 0;
			uint64_t listed_triangles = 0; // the most the last frame's culled plants could draw
			bool paying = false; // the last count hid enough
			uint32_t rest = 0; // frames of the last rest, longer each time in a row
			uint64_t rest_until = 0;
			// One frame in many is counted, once it pays. A count tells which MultiMeshes hide enough to be worth a second
			// round of draws; a share of the others joins each counted frame, so every one gets its turn.
			bool counted = false; // this frame
			uint32_t count_turn = 0;
			uint64_t read_frame = 0;
			uint64_t parts_read_frame = 0;
			struct Member {
				bool in = false;
				uint64_t frame = 0; // of the last count
			};
			HashMap<uint64_t, Member> members;
			struct Read { // a count on its way back
				struct Job {
					uint64_t key = 0;
					uint32_t first_counter = 0;
					uint32_t commands = 0;
				};
				LocalVector<Job> jobs;
				LocalVector<uint32_t> triangles; // per counter, of one record
				LocalVector<uint32_t> part_triangles; // of one of its parts, over the surfaces
				LocalVector<uint32_t> part_counts; // the surfaces that counted each hidden part
				uint32_t parts_from = 0; // where the parts' counters start
				uint64_t enough = 0;
				bool every = false; // every MultiMesh took part
			};
			HashMap<uint32_t, Read> reads;
			uint32_t next_read = 0;
		} occlusion;
		void occlusion_read(const Vector<uint8_t> &p_counts, uint32_t p_read);
		void parts_read(const Vector<uint8_t> &p_header);

		// The froxel fog's light clusters (lights only); made the first time this viewport draws volumetric fog.
		ClusterBuilderRD *fog_cluster_builder = nullptr;
		~RenderBufferDataForwardMobile();

	private:
		RenderSceneBuffersRD *render_buffers = nullptr;
	};

	virtual void setup_render_buffer_data(Ref<RenderSceneBuffersRD> p_render_buffers) override;

	struct LTC {
		RID lut1_texture;
		RID lut2_texture;
	} ltc;

	/* Rendering */

	enum PassMode {
		PASS_MODE_COLOR,
		// PASS_MODE_COLOR_SPECULAR,
		PASS_MODE_COLOR_TRANSPARENT,
		PASS_MODE_SHADOW,
		PASS_MODE_SHADOW_DP,
		// PASS_MODE_DEPTH,
		// PASS_MODE_DEPTH_NORMAL_ROUGHNESS,
		// PASS_MODE_DEPTH_NORMAL_ROUGHNESS_VOXEL_GI,
		PASS_MODE_DEPTH_MATERIAL,
		PASS_MODE_SDF, // SDFGI voxelisation (rendering/global_illumination/sdfgi/mobile/enabled).
		PASS_MODE_MOTION_VECTORS,
		PASS_MODE_DEPTH, // The camera's depth prepass, drawn only for screen-space ambient occlusion.
	};

	struct RenderElementInfo;

	enum MultiMeshCullPhase {
		MM_CULL_PHASE_ALL,
		MM_CULL_PHASE_ONE,
		MM_CULL_PHASE_TWO,
	};

	struct RenderListParameters {
		GeometryInstanceSurfaceDataCache **elements = nullptr;
		RenderElementInfo *element_info = nullptr;
		int element_count = 0;
		bool reverse_cull = false;
		PassMode pass_mode = PASS_MODE_COLOR;
		// bool no_gi = false;
		uint32_t view_count = 1;
		RID render_pass_uniform_set;
		bool force_wireframe = false;
		Vector2 uv_offset;
		SceneShaderForwardMobile::ShaderSpecialization base_specialization;
		float lod_distance_multiplier = 0.0;
		float screen_mesh_lod_threshold = 0.0;
		RD::FramebufferFormatID framebuffer_format = 0;
		uint32_t element_offset = 0;
		uint32_t subpass = 0;
		bool use_material_feedback = false;
		bool sss_split = false; // PASS_MODE_COLOR: surfaces with split lighting draw their reflections only
		bool sss_diffuse = false; // only those surfaces, and the rest of their light
		int shade_once_element = -1; // Drawn from what the pass before kept of it (render_mode shade_once),
		bool shade_once_write = false; // which is this pass: only that element, its varyings.
		bool only_moving = false; // PASS_MODE_MOTION_VECTORS: what moves by itself, for one view's temporal upscaler
		// Two-phase occlusion: MM_CULL_PHASE_ONE draws all but the records it left to phase two, MM_CULL_PHASE_TWO only
		// those that show, MM_CULL_PHASE_ALL both (a pass after them; the same as one where the frame has one phase).
		MultiMeshCullPhase cull_phase = MM_CULL_PHASE_ALL;

		RenderListParameters(GeometryInstanceSurfaceDataCache **p_elements, RenderElementInfo *p_element_info, int p_element_count, bool p_reverse_cull, PassMode p_pass_mode, RID p_render_pass_uniform_set, SceneShaderForwardMobile::ShaderSpecialization p_base_specialization, bool p_force_wireframe = false, const Vector2 &p_uv_offset = Vector2(), float p_lod_distance_multiplier = 0.0, float p_screen_mesh_lod_threshold = 0.0, uint32_t p_view_count = 1, uint32_t p_element_offset = 0, bool p_use_material_feedback = false) {
			elements = p_elements;
			element_info = p_element_info;
			element_count = p_element_count;
			reverse_cull = p_reverse_cull;
			pass_mode = p_pass_mode;
			// no_gi = p_no_gi;
			view_count = p_view_count;
			render_pass_uniform_set = p_render_pass_uniform_set;
			force_wireframe = p_force_wireframe;
			uv_offset = p_uv_offset;
			lod_distance_multiplier = p_lod_distance_multiplier;
			screen_mesh_lod_threshold = p_screen_mesh_lod_threshold;
			element_offset = p_element_offset;
			base_specialization = p_base_specialization;
			use_material_feedback = p_use_material_feedback;
		}
	};

	// Surfaces with render_mode shade_once (docs/ideas/shade-once.md): one a view has its varyings kept in textures, then
	// each pixel shaded once. Returns its place in the alpha list, or -1.
	int _shade_once_pick(const RenderDataRD *p_render_data) const;
	void _shade_once_keep(const RenderDataRD *p_render_data, RenderBufferDataForwardMobile *p_buffers, const RenderListParameters &p_params);
	Vector<RID> shade_once_textures; // Of the view being drawn, for its transparent pass's set.

	// Blended surfaces of render_mode half_resolution (docs/ideas/half-resolution-blended.md): the last of the alpha list,
	// drawn before the transparent pass, which lays them over the picture at its end.
	bool _half_size_possible(const RenderDataRD *p_render_data) const;
	void _half_size_render(RenderDataRD *p_render_data, RenderBufferDataForwardMobile *p_buffers, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, bool p_reverse_cull, SceneShaderForwardMobile::ShaderSpecialization p_specialization, const Size2i &p_render_size, const Color &p_default_bg_color);
	void _half_size_blend(RD::DrawListID p_draw_list, RD::FramebufferFormatID p_fb_format, RenderDataRD *p_render_data, const Size2i &p_render_size, bool p_float_color_dither);

	/* Render shadows */

	// p_shadow_data: the culling's record of this pass, when it may be kept in two parts (RenderShadowData::cached, with
	// rendering/lights_and_shadows/mobile/cached_shadows; docs/ideas/mobile-shadow-caching.md). p_viewport_size: the
	// camera's, for a cascade's texel LOD floor.
	void _render_shadow_pass(RID p_light, RID p_shadow_atlas, int p_pass, const PagedArray<RenderGeometryInstance *> &p_instances, float p_lod_distance_multiplier = 0, float p_screen_mesh_lod_threshold = 0.0, bool p_open_pass = true, bool p_close_pass = true, bool p_clear_region = true, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Transform3D &p_main_cam_transform = Transform3D(), const RendererSceneRender::RenderShadowData *p_shadow_data = nullptr, const Size2i &p_viewport_size = Size2i());
	void _render_shadow_begin();
	uint64_t secondary_list_frame = UINT64_MAX; // The frame whose elements render_list[RENDER_LIST_SECONDARY] holds.
	uint32_t _fill_secondary_list(const RenderDataRD &p_render_data, PassMode p_pass_mode);
	RenderListParameters _secondary_list_parameters(uint32_t p_from, bool p_reverse_cull, PassMode p_pass_mode, RID p_render_pass_uniform_set);
	float thin_caster_push = 0.0; // The shadow pass being set up (RenderSceneDataRD::thin_caster_push).
	void _render_shadow_append(RID p_framebuffer, const PagedArray<RenderGeometryInstance *> &p_instances, const Projection &p_projection, const Transform3D &p_transform, float p_zfar, float p_bias, float p_normal_bias, bool p_use_dp, bool p_use_dp_flip, bool p_use_pancake, float p_lod_distance_multiplier = 0.0, float p_screen_mesh_lod_threshold = 0.0, const Rect2i &p_rect = Rect2i(), bool p_flip_y = false, bool p_clear_region = true, bool p_begin = true, bool p_end = true, RenderingServerTypes::RenderInfo *p_render_info = nullptr, const Transform3D &p_main_cam_transform = Transform3D(), const Size2i &p_viewport_size = Size2i());
	// Cached shadows (docs/ideas/mobile-shadow-caching.md): the last pass appended first takes `p_from` (a whole
	// cached texture, or one layer of a cube) into its framebuffer's texture `p_to` at `p_to_pos`; an extra copy of its
	// own (a cached cascade scrolled within its layer) goes in as a pass with nothing to draw.
	void _render_shadow_set_copy(RID p_from, RID p_to, const Vector3 &p_to_pos, const Vector3 &p_size, uint32_t p_layer, int p_from_layer = -1);
	void _render_shadow_add_copy(RID p_from, uint32_t p_from_layer, const Vector3 &p_from_pos, RID p_to, uint32_t p_to_layer, const Vector3 &p_to_pos, const Vector3 &p_size);
	static bool _cached_shadows_enabled();
	static bool _cached_shadow_restore_in_pass();
	void _render_shadow_process();
	void _render_shadow_end();

	/* Render Scene */

	RID _setup_render_pass_uniform_set(RenderListType p_render_list, const RenderDataRD *p_render_data, RID p_radiance_texture, const RendererRD::MaterialStorage::Samplers &p_samplers, bool p_use_directional_shadow_atlas = false, uint32_t p_pass_offset = 0u, const RID *p_sdfgi_targets = nullptr);

	// SDFGI voxelisation targets (albedo, emission, emission aniso, geometry facing) and the region it fills.
	struct SDFGIRegionUBO {
		float to_bounds[16];
		int32_t offset[3];
		uint32_t pad0;
		int32_t size[3];
		uint32_t pad1;
	};
	RID sdfgi_region_ubo;
	RID sdfgi_empty_ubo; // Bound when GI is not initialised (Mobile SDFGI off).
	HashMap<Size2i, RID> sdfgi_framebuffer_size_cache;
	void _pre_opaque_render(RenderDataRD *p_render_data);

	/* Volumetric fog (docs/ideas/mobile-volumetric-fog.md): the Forward+ froxel fog, lit through light clusters built
	 * for the fog alone. */
	bool volumetric_fog_supported = false; // rendering/environment/volumetric_fog/mobile/enabled, read at startup.
	ClusterBuilderSharedDataRD *fog_cluster_shared = nullptr;
	ClusterBuilderRD *current_fog_cluster_builder = nullptr; // Set while this frame's light buffers are filled.
	RD::DataFormat color_format = RD::DATA_FORMAT_A2B10G10R10_UNORM_PACK32; // rendering/viewport/mobile_color_format, chosen at startup.
	bool sdfgi_supported = false; // rendering/global_illumination/sdfgi/mobile/enabled, read at startup.
	uint32_t fog_positional_light_count = 0; // This frame's omni + spot + area lights, for the fog's light loop.
	void _sdfgi_prepare(RenderDataRD *p_render_data);
	bool _volumetric_fog_wanted(const RenderDataRD *p_render_data) const;
	void _update_vrs_before_opaque(const RenderDataRD *p_render_data, bool p_depth_prepass, const Size2i &p_written_size);

	/* Temporal upscaling (docs/ideas/mobile-temporal-upscaling.md) */

	RendererRD::GSR2 *gsr2 = nullptr;
	void _ensure_gsr2();
#ifdef METAL_MFXTEMPORAL_ENABLED
	RendererRD::MFXTemporalEffect *mfx_temporal_effect = nullptr;
#endif
	// Whether the headset wants motion vectors of its own (XRInterface), in its own format.
	static bool _headset_motion_vectors(Ref<RenderSceneBuffersRD> p_render_buffers);
	static bool _upscales_temporally(Ref<RenderSceneBuffersRD> p_render_buffers);
	static bool _scaling_upscales_temporally(RSE::ViewportScaling3DMode p_mode, uint32_t p_view_count);
	uint32_t _mark_moving(RenderListType p_render_list); // Returns how many of its elements move by themselves.
	// From the drawn part of the internal texture to RB_TEX_COLOR_UPSCALED.
	void _upscale_temporally(const RenderDataRD *p_render_data, const RendererRD::MaterialStorage::Samplers &p_samplers, bool p_reverse_cull, const SceneShaderForwardMobile::ShaderSpecialization &p_base_specialization);

	const char *_dynamic_render_size_hold_reason(const RenderDataRD *p_render_data, bool p_depth_override);
	void _volumetric_fog_prepare(RenderDataRD *p_render_data);
	void _volumetric_fog_update(RenderDataRD *p_render_data);
	Vector3i _volumetric_fog_size(const Size2i &p_internal_size) const;

	uint64_t lightmap_texture_array_version = 0xFFFFFFFF;

	void _update_render_base_uniform_set();

	void _fill_instance_data(RenderListType p_render_list, uint32_t p_offset = 0, int32_t p_max_elements = -1, bool p_update_buffer = true);
	void _fill_render_list(RenderListType p_render_list, const RenderDataRD *p_render_data, PassMode p_pass_mode, bool p_append = false);

	void _setup_environment(const RenderDataRD *p_render_data, bool p_no_fog, const Size2i &p_screen_size, const Size2 &p_viewport_size, const Color &p_default_bg_color, bool p_opaque_render_buffers = false, bool p_pancake_shadows = false);
	void _setup_lightmaps(const RenderDataRD *p_render_data, const PagedArray<RID> &p_lightmaps, const Transform3D &p_cam_transform);

	RID render_base_uniform_set;
	RID volume_shadow_texture_bound; // the textures render_base_uniform_set holds (smoke_shadow_inc.glsl)
	RID smoke_shadow_bound[2];
	RID lamp_smoke_shadows_bound;
	RID cloud_sky_texture_bound; // the clouds' sky map render_base_uniform_set holds

	/* Light map */

	struct LightmapData {
		float normal_xform[12];
		float texture_size[2];
		float exposure_normalization;
		uint32_t flags;
	};

	struct LightmapCaptureData {
		float sh[9 * 4];
	};

	/* Scene state */

	struct SceneState {
		MultiUmaBuffer<1u> uniform_buffers = MultiUmaBuffer<1u>("SceneState::uniform_buffers");

		struct PushConstantUbershader {
			SceneShaderForwardMobile::ShaderSpecialization specialization;
			SceneShaderForwardMobile::UbershaderConstants constants;
		};

		struct PushConstant {
			uint32_t uv_offset;
			uint32_t base_index;
			uint32_t multimesh_motion_vectors_current_offset;
			uint32_t multimesh_motion_vectors_previous_offset;
			uint32_t assembly; // A mesh part: MeshStorage::multimesh_get_assembly_word().
			uint32_t assembly_band_base; // The list slot its level of detail's records start at, and the part records they draw.
			uint32_t assembly_band_parts;
			PushConstantUbershader ubershader;
		};

		struct InstanceData {
			float transform[12];
			float compressed_aabb_position[4];
			float compressed_aabb_size[3];
			uint32_t material_feedback_index; // Index into the material feedback buffer.
			float uv_scale[4];
			uint32_t flags;
			uint32_t instance_uniforms_ofs; // Base offset in global buffer for instance variables.
			uint32_t gi_offset; // GI information when using lightmapping (VCT or lightmap index).
			uint32_t layer_mask;
			float prev_transform[12];
			float lightmap_uv_scale[4]; // Doubles as uv_offset when needed.
			uint32_t reflection_probes[2]; // Packed reflection probes.
			uint32_t omni_lights[2]; // Packed omni lights.
			uint32_t spot_lights[2]; // Packed spot lights.
			uint32_t area_lights[2]; // Packed area lights.
			uint32_t decals[2]; // Packed spot lights.
			uint32_t padding[2];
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

		MultiUmaBuffer<1u> instance_buffer[RENDER_LIST_MAX] = { MultiUmaBuffer<1u>("RENDER_LIST_OPAQUE"), MultiUmaBuffer<1u>("RENDER_LIST_ALPHA"), MultiUmaBuffer<1u>("RENDER_LIST_SECONDARY") };
		InstanceData *curr_gpu_ptr[RENDER_LIST_MAX] = {};
		// What the secondary list was filled with, the only list filled in parts, as Forward+'s: an append that has to map a
		// new buffer copies the elements before it from here.
		LocalVector<InstanceData> secondary_mirror;

		// !BAS! We need to change lightmaps, we're not going to do this with a buffer but pushing the used lightmap in
		LightmapData lightmaps[MAX_LIGHTMAPS];
		RID lightmap_ids[MAX_LIGHTMAPS];
		bool lightmap_has_sh[MAX_LIGHTMAPS];
		uint32_t lightmaps_used = 0;
		uint32_t max_lightmaps;
		RID lightmap_buffer;

		LightmapCaptureData *lightmap_captures = nullptr;
		uint32_t max_lightmap_captures;
		RID lightmap_capture_buffer;

		bool used_screen_texture = false;
		bool used_depth_texture = false;
		bool used_lightmap = false;
		bool used_opaque_stencil = false;
		bool used_stencil = false; // by any surface in the camera's lists
		bool used_thin_casters = false; // an opaque surface of render_mode thin_shadow_caster
		bool used_sss = false; // an opaque surface with split lighting is in view
		Rect2 sss_bounds; // where on the screen, 0 to 1, over all views
		uint32_t half_size_count = 0; // the last of the alpha list: blended surfaces drawn at half resolution
		Rect2 half_size_bounds; // likewise

		struct ShadowPass {
			uint32_t element_from;
			uint32_t element_count;
			bool flip_cull;
			PassMode pass_mode;

			RID rp_uniform_set;
			float lod_distance_multiplier;
			float screen_mesh_lod_threshold;

			RID framebuffer;
			Rect2i rect;
			bool clear_depth;

			bool near_casters = false; // Some lie before a lamp's near plane: RenderGeometryInstanceBase::shadow_view_has_near_casters().

			// Its index among the scene data uploads of this shadow batch (one per drawn pass, none for a copy): what
			// _setup_render_pass_uniform_set's offset counts back from.
			uint32_t uniform_index = 0;
			// Cached shadows: a copy before it is drawn (copy_from valid), into copy_to at copy_to_pos, copy_size texels,
			// from copy_from_layer at copy_from_pos into copy_layer. copy_only: nothing drawn. restore_in_pass: the copy
			// is a 2D cache written by a quad into this pass's own render pass instead (copy_to is its framebuffer's).
			RID copy_from;
			RID copy_to;
			Vector3 copy_from_pos;
			Vector3 copy_to_pos;
			Vector3 copy_size;
			uint32_t copy_layer = 0;
			uint32_t copy_from_layer = 0;
			bool copy_only = false;
			bool restore_in_pass = false;
			bool movers = false; // What goes places over a kept cascade, and the copies it needs: after everything else.
		};
		uint32_t shadow_uniform_count = 0;

		LocalVector<ShadowPass> shadow_passes;
		LocalVector<const ShadowPass *> shadow_pass_order; // _render_shadow_end()'s, kept for its memory

		void grow_instance_buffer(RenderListType p_render_list, uint32_t p_req_element_count, bool p_append);
	} scene_state;

	/* Render List */

	// !BAS! Render list can probably be reused between clustered and mobile?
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

		struct SortByKeyAndStencil {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				bool a_stencil = A->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL;
				bool b_stencil = B->flags & GeometryInstanceSurfaceDataCache::FLAG_USES_STENCIL;
				if (a_stencil != b_stencil) {
					return a_stencil < b_stencil;
				}
				return (A->sort.sort_key2 == B->sort.sort_key2) ? (A->sort.sort_key1 < B->sort.sort_key1) : (A->sort.sort_key2 < B->sort.sort_key2);
			}
		};

		void sort_by_key_and_stencil() {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByKeyAndStencil> sorter;
			sorter.sort(elements.ptr(), elements.size());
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

		// Then those of render_mode half_resolution, last, for one range each to draw.
		struct SortByHalfSizeReverseDepthAndPriority {
			_FORCE_INLINE_ bool operator()(const GeometryInstanceSurfaceDataCache *A, const GeometryInstanceSurfaceDataCache *B) const {
				return A->shader->half_resolution == B->shader->half_resolution ? SortByReverseDepthAndPriority()(A, B) : B->shader->half_resolution;
			}
		};

		void sort_by_half_size_reverse_depth_and_priority() {
			SortArray<GeometryInstanceSurfaceDataCache *, SortByHalfSizeReverseDepthAndPriority> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		void sort_by_reverse_depth_and_priority() { //used for alpha

			SortArray<GeometryInstanceSurfaceDataCache *, SortByReverseDepthAndPriority> sorter;
			sorter.sort(elements.ptr(), elements.size());
		}

		_FORCE_INLINE_ void add_element(GeometryInstanceSurfaceDataCache *p_element) {
			elements.push_back(p_element);
		}
	};

	struct RenderElementInfo {
		union {
			struct {
				uint32_t lod_index : 8;
				uint32_t uses_lightmap : 1;
				// A GPU-culled MultiMesh (docs/ideas/mobile-multimesh-culling.md): its first indirect command + 1 (0: drawn
				// directly) and its LOD bands, a command each.
				uint32_t cull_bands : 4;
				uint32_t cull_command : 19;
			};
			uint32_t value;
		};
		uint32_t cluster_job : 30; // 1 + the ClusterCompactRD job drawing it, 0: none.
		uint32_t moves : 1; // By itself, since the last frame (_mark_moving()).
		uint32_t joined_levels : 1; // The culled draw's commands name their levels in the surface's joined index array.
	};

	static_assert(std::is_trivially_destructible_v<RenderElementInfo>);
	static_assert(std::is_trivially_constructible_v<RenderElementInfo>);

	template <PassMode p_pass_mode>
	_FORCE_INLINE_ void _render_list_template(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	void _render_list(RenderingDevice::DrawListID p_draw_list, RenderingDevice::FramebufferFormatID p_framebuffer_Format, RenderListParameters *p_params, uint32_t p_from_element, uint32_t p_to_element);
	void _render_list_with_draw_list(RenderListParameters *p_params, RID p_framebuffer, BitField<RD::DrawFlags> p_clear_colors = RD::DRAW_DEFAULT_ALL, const Vector<Color> &p_clear_color_values = Vector<Color>(), float p_clear_depth_value = 0.0, uint32_t p_clear_stencil_value = 0, const Rect2 &p_region = Rect2());

	RenderList render_list[RENDER_LIST_MAX];

protected:
	/* setup */
	virtual void _update_shader_quality_settings() override;

	virtual RD::DataFormat _render_buffers_get_preferred_color_format() override;
	virtual RD::DataFormat _render_buffers_get_alpha_color_format() override;
	virtual RD::DataFormat _render_buffers_get_map_color_format() override;
	static RD::DataFormat _choose_color_format();
	virtual bool _render_buffers_can_be_storage() override;

	virtual RID _render_buffers_get_normal_texture(Ref<RenderSceneBuffersRD> p_render_buffers) override;
	virtual RID _render_buffers_get_velocity_texture(Ref<RenderSceneBuffersRD> p_render_buffers) override;

	// Screen-space ambient occlusion (docs/ideas/mobile-ssao-water.md): Forward+'s effect, fed by a depth prepass and
	// normals rebuilt from depth. Made the first time a viewport draws it, so projects without SSAO compile nothing.
	RendererRD::SSEffects *ss_effects = nullptr;
	struct SSAOQuality {
		RSE::EnvironmentSSAOQuality quality = RSE::ENV_SSAO_QUALITY_MEDIUM;
		bool half_size = true;
		float adaptive_target = 0.5;
		int blur_passes = 2;
		float fadeout_from = 50.0;
		float fadeout_to = 300.0;
	} ssao_quality;
	bool _ssao_wanted(const RenderDataRD *p_render_data) const;
	void _process_ssao(RenderDataRD *p_render_data);

	// Screen-space sun shadows (docs/ideas/mobile-shadow-budget.md): Forward+'s effect, from the same prepass.
	RendererRD::ScreenSpaceShadows *screen_space_shadows = nullptr;
	RendererRD::HalfSizeBlend *half_size_blend = nullptr;
	void _ensure_screen_space_shadows();
	bool _screen_space_shadows_wanted(const RenderDataRD *p_render_data, bool p_has_prepass) const;
	bool _process_screen_space_shadows(RenderDataRD *p_render_data, RID p_thin_casters);
	RID _take_thin_casters(RenderDataRD *p_render_data, bool p_mask);

	struct {
		RSE::SubSurfaceScatteringQuality quality = RSE::SUB_SURFACE_SCATTERING_QUALITY_DISABLED;
		float scale = 0.05;
		float depth_scale = 0.01;
	} sss_settings;
	void _ensure_ss_effects();
	void _process_sss(RenderDataRD *p_render_data, const Rect2i &p_rect);

	virtual void environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override;
	virtual void environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override {}
	virtual void environment_set_ssr_half_size(bool p_half_size) override {}
	virtual void environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) override {}

	virtual void sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) override;
	virtual void sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) override;

	/* Geometry instance */

	class GeometryInstanceForwardMobile;

	// When changing any of these enums, remember to change the corresponding enums in the shader files as well.
	enum {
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
	};

	struct GeometryInstanceLightmapSH {
		Color sh[9];
	};

	// Cached data for drawing surfaces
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
			FLAG_USES_STENCIL = 131072,
			FLAG_COVERED_BY_OPAQUE_PASS = 262144, // a next pass or overlay writes the same pixels: no split lighting
		};

		union {
			struct {
				uint64_t sort_key1;
				uint64_t sort_key2;
			};
			struct {
				// Needs to be grouped together to be used in RenderElementInfo, as the value is masked directly.
				uint64_t lod_index : 8;
				uint64_t uses_lightmap : 1;
				uint64_t pad : 3;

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
		uint32_t surface_index = 0;

		void *surface = nullptr;
		RID material_uniform_set;
		SceneShaderForwardMobile::ShaderData *shader = nullptr;
		SceneShaderForwardMobile::MaterialData *material = nullptr;

		void *surface_shadow = nullptr;
		RID material_uniform_set_shadow;
		SceneShaderForwardMobile::ShaderData *shader_shadow = nullptr;

		// instance_geometry_set_color_material(): what the opaque colour pass draws instead, from the first frame none of its
		// pipelines is compiling (color_ready).
		SceneShaderForwardMobile::MaterialData *color_material = nullptr;
		bool color_ready = false;
		SceneShaderForwardMobile::MaterialData *get_color_material() const { return color_ready ? color_material : material; }
		SceneShaderForwardMobile::ShaderData *get_color_shader() const { return color_ready ? color_material->shader_data : shader; }
		// Drawn in two parts where the light under the surface is blurred (_process_sss()). A second draw would count twice
		// in the stencil, and shine through a next pass on the same pixels.
		bool has_split_lighting() const { return (flags & (FLAG_USES_SUBSURFACE_SCATTERING | FLAG_PASS_OPAQUE | FLAG_USES_STENCIL | FLAG_COVERED_BY_OPAQUE_PASS)) == (FLAG_USES_SUBSURFACE_SCATTERING | FLAG_PASS_OPAQUE) && !color_ready; }
		RID get_color_uniform_set() const { return color_ready ? color_material->uniform_set : material_uniform_set; }

		// The camera's lists: this draw's turn to write texture streaming and page feedback (PageFeedbackRD::is_turn()).
		bool feedback_turn = false;
		uint64_t feedback_frame = UINT64_MAX - 1; // the last frame it was in view

		uint8_t color_region_off = 0; // The camera's list: bit n, no region of gate n of the colour shader reaches it.

		GeometryInstanceSurfaceDataCache *next = nullptr;
		GeometryInstanceForwardMobile *owner = nullptr;

		SelfList<GeometryInstanceSurfaceDataCache> compilation_dirty_element;
		SelfList<GeometryInstanceSurfaceDataCache> compilation_all_element;

		GeometryInstanceSurfaceDataCache() :
				compilation_dirty_element(this), compilation_all_element(this) {}
	};

	class GeometryInstanceForwardMobile : public RenderGeometryInstanceBase {
	public:
		//used during rendering
		RID transforms_uniform_set;
		bool use_projector = false;
		bool use_soft_shadow = false;
		bool in_camera_cutout = true; // The camera's list: the camera cut-out may reach it (CameraCutoutReach).
		bool store_transform_cache = true; // If true we copy our transform into our per-draw buffer, if false we use our transforms UBO and clear our per-draw transform.
		uint32_t instance_count = 0;
		uint32_t trail_steps = 1;

		uint64_t prev_transform_change_frame = UINT_MAX;
		bool prev_transform_dirty = true;
		bool transform_set = false; // Once: before, it has no place to have moved from.
		Transform3D prev_transform;
		// A material of this MultiMesh's surfaces with an instance_state() (docs/ideas/mobile-instance-state.md); null: none.
		RID instance_state_material;
		bool instance_state_refused = false; // Its parts have states of two shaders: none runs.
		// Mesh parts (docs/ideas/plant-assemblies.md): the part MultiMesh drawn under each record of the base, or a part of a
		// single instance's mesh; and the word the scene shader reads (0: neither).
		RID assembly_part;
		bool assembly_single_owner = false;
		uint32_t assembly = 0;
		RID scenario;
		_FORCE_INLINE_ uint32_t get_part_count() const { return assembly & RendererRD::MeshStorage::ASSEMBLY_PART_COUNT_MASK; }

		// lightmap
		uint32_t gi_offset_cache = 0; // !BAS! Should rename this to lightmap_offset_cache, in forward clustered this was shared between gi and lightmap
		RID lightmap_instance;
		Rect2 lightmap_uv_scale;
		uint32_t lightmap_slice_index;
		GeometryInstanceLightmapSH *lightmap_sh = nullptr;

		// culled light info
		uint32_t reflection_probe_count = 0;
		RendererRD::ForwardID reflection_probes[MAX_RDL_CULL];
		uint32_t omni_light_count = 0;
		RendererRD::ForwardID omni_lights[MAX_RDL_CULL];
		uint32_t spot_light_count = 0;
		RendererRD::ForwardID spot_lights[MAX_RDL_CULL];
		uint32_t area_light_count = 0;
		RendererRD::ForwardID area_lights[MAX_RDL_CULL];
		uint32_t decals_count = 0;
		RendererRD::ForwardID decals[MAX_RDL_CULL];

		GeometryInstanceSurfaceDataCache *surface_caches = nullptr;

		// do we use this?
		SelfList<GeometryInstanceForwardMobile> dirty_list_element;

		GeometryInstanceForwardMobile() :
				dirty_list_element(this) {}

		virtual void _mark_dirty() override;
		void update_multimesh_uniform_set(); // Its records, their instance state and its part's records (set 2).

		virtual void set_scenario(RID p_scenario) override;
		virtual void set_transform(const Transform3D &p_transform, const AABB &p_aabb, const AABB &p_transformed_aabb) override;
		virtual void reset_motion_vectors() override;
		virtual void set_use_lightmap(RID p_lightmap_instance, const Rect2 &p_lightmap_uv_scale, int p_lightmap_slice_index) override;
		virtual void set_lightmap_capture(const Color *p_sh9) override;

		virtual void clear_light_instances() override;
		virtual void pair_light_instance(const RID p_light_instance, RSE::LightType light_type, uint32_t placement_idx) override;
		virtual void pair_reflection_probe_instances(const RID *p_reflection_probe_instances, uint32_t p_reflection_probe_instance_count) override;
		virtual void pair_decal_instances(const RID *p_decal_instances, uint32_t p_decal_instance_count) override;
		virtual void pair_voxel_gi_instances(const RID *p_voxel_gi_instances, uint32_t p_voxel_gi_instance_count) override {}

		virtual void set_softshadow_projector_pairing(bool p_softshadow, bool p_projector) override;
		virtual void set_assembly_part(RID p_part_multimesh) override;
		virtual void set_assembly_single_owner(bool p_enable) override;
	};

	virtual uint32_t get_max_lights_total() override;
	virtual uint32_t get_max_lights_per_mesh() override;

	/* Rendering */

	virtual void _render_scene(RenderDataRD *p_render_data, const Color &p_default_bg_color) override;

	virtual void _render_material(const Transform3D &p_cam_transform, const Projection &p_cam_projection, bool p_cam_orthogonal, const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region, float p_exposure_normalization) override;
	virtual void scenario_freed(RID p_scenario) override;
	virtual void material_bake_prepare(RID p_framebuffer) override;
	virtual bool material_bake_is_ready(const PagedArray<RenderGeometryInstance *> &p_instances) override;
	// Per-record visibility ranges (RendererSceneCull) follow the MultiMesh cull (docs/ideas/mobile-multimesh-culling.md).
	virtual bool supports_multimesh_record_ranges(uint32_t p_view_count = 1) const override { return _mm_cull_enabled(); }
	virtual void set_shadow_record_eye(const Vector3 &p_eye) override { mm_cull.shadow_record_eye = p_eye; }
	virtual void _render_uv2(const PagedArray<RenderGeometryInstance *> &p_instances, RID p_framebuffer, const Rect2i &p_region) override;
	virtual void _render_sdfgi(Ref<RenderSceneBuffersRD> p_render_buffers, const Vector3i &p_from, const Vector3i &p_size, const AABB &p_bounds, const PagedArray<RenderGeometryInstance *> &p_instances, const RID &p_albedo_texture, const RID &p_emission_texture, const RID &p_emission_aniso_texture, const RID &p_geom_facing_texture, float p_exposure_normalization) override;
	virtual bool _render_particle_collider_heightfield(RID p_fb, const Transform3D &p_cam_transform, const Projection &p_cam_projection, const PagedArray<RenderGeometryInstance *> &p_instances, bool p_clear) override;

	/* Forward ID */

	class ForwardIDStorageMobile : public RendererRD::ForwardIDStorage {
	public:
		struct ForwardIDAllocator {
			LocalVector<bool> allocations;
			LocalVector<uint8_t> map;
			LocalVector<uint64_t> last_pass;
		};

		ForwardIDAllocator forward_id_allocators[RendererRD::FORWARD_ID_MAX];

	public:
		virtual RendererRD::ForwardID allocate_forward_id(RendererRD::ForwardIDType p_type) override;
		virtual void free_forward_id(RendererRD::ForwardIDType p_type, RendererRD::ForwardID p_id) override;
		virtual void map_forward_id(RendererRD::ForwardIDType p_type, RendererRD::ForwardID p_id, uint32_t p_index, uint64_t p_last_pass) override;
		virtual bool uses_forward_ids() const override { return true; }
	};

	ForwardIDStorageMobile *forward_id_storage_mobile = nullptr;

	void fill_push_constant_instance_indices(SceneState::InstanceData *p_instance_data, const GeometryInstanceForwardMobile *p_instance);

	virtual RendererRD::ForwardIDStorage *create_forward_id_storage() override {
		forward_id_storage_mobile = memnew(ForwardIDStorageMobile);
		return forward_id_storage_mobile;
	}

	struct ForwardIDByMapSort {
		uint8_t map;
		RendererRD::ForwardID forward_id;
		bool operator<(const ForwardIDByMapSort &p_sort) const {
			return map > p_sort.map;
		}
	};

public:
	static RenderForwardMobile *get_singleton() { return singleton; }

	virtual RID reflection_probe_create_framebuffer(RID p_color, RID p_depth) override;

	/* SDFGI UPDATE */

	virtual void sdfgi_update(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_environment, const Vector3 &p_world_position) override;

	/* GEOMETRY INSTANCE */

	static void _geometry_instance_dependency_changed(Dependency::DependencyChangedNotification p_notification, DependencyTracker *p_tracker);
	static void _geometry_instance_dependency_deleted(const RID &p_dependency, DependencyTracker *p_tracker);

	SelfList<GeometryInstanceForwardMobile>::List geometry_instance_dirty_list;
	SelfList<GeometryInstanceSurfaceDataCache>::List geometry_surface_compilation_dirty_list;
	SelfList<GeometryInstanceSurfaceDataCache>::List geometry_surface_compilation_all_list;

	PagedAllocator<GeometryInstanceForwardMobile> geometry_instance_alloc;
	PagedAllocator<GeometryInstanceSurfaceDataCache> geometry_instance_surface_alloc;
	PagedAllocator<GeometryInstanceLightmapSH> geometry_instance_lightmap_sh;

	struct SurfacePipelineData {
		void *mesh_surface = nullptr;
		void *mesh_surface_shadow = nullptr;
		SceneShaderForwardMobile::ShaderData *shader = nullptr;
		SceneShaderForwardMobile::ShaderData *shader_shadow = nullptr;
		bool instanced = false;
		bool uses_opaque = false;
		bool uses_transparent = false;
		bool uses_depth = false;
		bool can_use_lightmap = false;
		bool color_only = false; // color_material: no other pass draws it.
	};

	/* MultiMesh culling per record (docs/ideas/mobile-multimesh-culling.md) */

	// Forward+'s cull, LOD bands and range fades per record, in the same shader (multimesh_cull.glsl, MODE_CULL then
	// MODE_FILL): a job per large MultiMesh and view, an indirect draw per surface and band, the vertex stage reading
	// its record through the job's list (set 1, binding 36). No clusters, parts or multi-view jobs.
	static constexpr uint32_t MM_CULL_MIN_INSTANCES = 64;
	static constexpr uint32_t MM_CULL_MAX_BANDS = 8; // multimesh_cull.glsl's lod_edge holds 7 band edges
	static constexpr uint32_t MM_CULL_MAX_COMMANDS = (1u << 19) - 1; // RenderElementInfo::cull_command
	// MODE_CULL: set 0's six, the records and their states. Many phones allow exactly 8 a stage: one more here turns the culling off there.
	static constexpr uint32_t MM_CULL_STORAGE_BUFFERS = 8;
	// The counter buffer's parts, each job_capacity x MM_CULL_MAX_BANDS counters (multimesh_cull.glsl, MM_CULL_BASIC).
	static constexpr uint32_t MM_CULL_COUNTER_PARTS = 5;
	static constexpr uint32_t MM_CULL_HIDDEN_PART = 2;
	static constexpr uint32_t MM_CULL_REJECT_PART = 3;
	static constexpr uint32_t MM_CULL_HIDDEN_PARTS_PART = 4; // mesh parts, of records that show

	struct MultiMeshCull {
		MultimeshCullShaderRD shader;
		RID shader_version;
		RID pipeline_cull;
		RID pipeline_fill;
		RID pipeline_order; // blended MultiMeshes' lists in record order (Job flag 16)
		bool first_instance = false; // SUPPORTS_DRAW_INDIRECT_FIRST_INSTANCE: LOD bands past the first

		RID job_buffer;
		RID list_buffer;
		RID counter_buffer;
		RID command_buffer;
		RID command_counter_buffer;
		RID receiver_buffer; // The sun cascades' receiver grids (docs/ideas/mobile-shadow-receivers.md).
		RID no_list_buffer; // the scene's binding 36 while no list exists
		RID occlusion_buffer; // set 2's UBO, enabled 0
		RID occlusion_set;
		RID frame_set;

		// Two-phase occlusion (docs/ideas/mobile-occlusion-culling.md).
		DepthPyramidShaderRD pyramid_shader;
		RID pyramid_shader_version;
		RID pipeline_pyramid_from_depth;
		RID pipeline_pyramid_from_level;
		RID occlusion_test_buffer; // set 2's UBO, for the pyramid tested against
		bool two_phase = false; // this render's camera jobs keep what phase one hides; its commands have a phase two copy
		bool two_phase_ran = false; // some job does: phase two must follow
		bool two_phase_tested = false; // phase one had a pyramid to test against
		uint32_t camera_jobs = 0; // the camera's jobs and commands
		uint32_t camera_commands = 0;
		// Mesh parts tested one by one, of the MultiMeshes in two phases (Forward+'s rendering/gpu_driven/part_culling): the
		// parts' passes and the fill that draws their lists, with a set of their own. Without device addresses: none.
		MultimeshCullShaderRD parts_shader;
		RID parts_shader_version;
		RID pipeline_part_setup;
		RID pipeline_part_args;
		RID pipeline_part_cull;
		RID pipeline_part_fill;
		RID parts_set;
		RID part_job_buffer;
		RID part_range_buffer;
		uint32_t part_jobs_dispatched = 0;
		LocalVector<MultiMeshCullPartJobRD> part_jobs;
		LocalVector<RID> part_buffers; // reached by address
		uint32_t part_job_capacity = 0;
		uint32_t part_job_needed = 0;
		uint32_t part_range_commands = 0; // the command capacity part_range_buffer was made for
		uint32_t part_group_capacity = 0;
		uint64_t part_groups_needed = 0;
		// Room for the shadow views' parts past part_group_capacity, as many workgroups as they were last counted to ask for:
		// what the camera leaves of its own is little in a wood, and their worst case (every record of every cascade) far
		// more than any frame takes.
		uint32_t shadow_part_group_capacity = 0;
		uint32_t shadow_part_groups_wanted = 0;
		uint64_t shadow_parts_read_frame = 0;
		LocalVector<uint64_t> job_occlusion_key; // which MultiMesh (and surface) a job is, from one frame to the next
		RenderBufferDataForwardMobile *occlusion_data = nullptr; // while two_phase

		uint32_t job_capacity = 0;
		uint32_t list_capacity = 0; // uints
		uint32_t command_capacity = 0; // 5 uints each
		uint32_t job_needed = 0;
		uint32_t list_needed = 0;
		uint32_t command_needed = 0;
		// What did not fit this render, counted into the needs above.
		uint64_t job_spill = 0;
		uint64_t list_spill = 0;
		uint64_t command_spill = 0;

		LocalVector<MultiMeshCullJobRD> jobs;
		LocalVector<RID> job_multimesh;
		LocalVector<uint32_t> commands;
		LocalVector<uint32_t> command_counters;
		LocalVector<uint32_t> command_shadow; // 0: the camera's, else the shadow view's place in stat_views, from 1 (BERLENGA_MM_CULL_STATS)
		LocalVector<Vector2> stat_views; // Per shadow view: how many metres wide (0: a lamp's), and 1 for a layer that is kept.
		LocalVector<uint32_t> command_parts; // The part records each kept record draws, 1 for a MultiMesh's own mesh (stats)
		HashMap<uint64_t, uint32_t> job_of;
		uint32_t list_used = 0;
		uint32_t jobs_dispatched = 0;
		uint32_t commands_dispatched = 0;
		bool perf_counted = false; // The jobs below are of the render the counters stand for (perf_render_counted()).
		uint32_t uncut_draws = 0; // MultiMesh draws too light for a job, or past the buffers' room.
		uint32_t empty_draws = 0; // Draws left out: their level draws nothing.

		// The view jobs are made for (_mm_cull_set_view()), invalid between views.
		bool view_valid = false;
		bool view_shadow = false;
		bool view_shadow_lod = false; // the view's LOD picks take shadow-only levels (RenderSceneDataRD::shadow_pass)
		float view_shadow_texel = 0.0f; // a cascade's texel in world metres, for the thinning (0: none)
		uint32_t view_id = 0;
		Plane view_planes[6];
		uint32_t view_plane_count = 0;
		Vector3 view_eye; // the main camera: LOD and ranges go by it, in shadow views too
		// A shadow layer drawn for a cache (lod_distance_multiplier 0): what it draws must not depend on the camera.
		bool view_camera_free = false;
		Vector3 shadow_record_eye; // view_eye in kept shadow layers
		bool lamp_moving_casters = false; // the shadow view being filled is drawn every frame, not kept (_mm_cull_set_view())
		float view_lod_multiplier = 1.0f;
		float view_lod_threshold = 0.0f;
		float view_lod_floor = 0.0f; // a shadow view's LOD floor
		float frame_time = 0.0f;
		bool record_ranges = false;

		// A sun cascade's grid of what the camera sees in it, from the culling (RenderShadowData::receiver_grid).
		static constexpr uint32_t RECEIVER_MASK_MAX = 8;
		struct ReceiverMask { // multimesh_cull.glsl
			float to_light[12];
			float extent[4]; // half the window's width and height; how much a caster grows by either way
			float grid[RenderShadowData::RECEIVER_GRID * RenderShadowData::RECEIVER_GRID];
		};
		LocalVector<const RenderShadowData *> receiver_mask_owner; // Which mask is whose, while this frame's shadows are set up.
		uint32_t view_receiver_mask = 0xFFFFFFFF; // the shadow view's, for casters drawn for this camera alone
	} mm_cull;
	void _mm_receiver_masks_upload(const RenderDataRD *p_render_data);
	uint32_t _mm_receiver_mask_of(const RenderShadowData *p_shadow_data) const;

	bool _mm_cull_enabled() const;
	void _mm_cull_init();
	void _mm_cull_free();
	void _mm_cull_begin();
	void _mm_cull_set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, const RenderSceneDataRD *p_scene_data);
	void _mm_cull_clear_view() { mm_cull.view_valid = false; }
	bool _mm_cull_record_ranges(const GeometryInstanceForwardMobile *p_instance) const;
	bool _mm_cull_worth_job(const GeometryInstanceForwardMobile *p_instance, uint32_t p_index_count) const;
	// The element's first command + 1 (0: drawn directly), its list offset and its bands.
	void *_mm_cull_drawn_surface(const GeometryInstanceSurfaceDataCache *p_surface) const;
	bool _mm_cull_joins_levels(const GeometryInstanceSurfaceDataCache *p_surface) const;
	uint32_t _mm_cull_element(GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index, uint32_t &r_list_offset, uint32_t &r_bands, uint32_t &r_band_levels, bool &r_joined_levels);
	static float _lod_drop_scale(const GeometryInstanceForwardMobile *p_instance);
	static uint32_t _mm_band_lod(uint32_t p_lod_index, uint32_t p_levels, uint32_t p_band);
	void _mm_cull_dispatch(bool p_shadows);
	// 1 + the job that tests each of p_instance's parts, 0 where they are drawn with their record.
	uint32_t _mm_cull_part_job(const GeometryInstanceForwardMobile *p_instance, const MultiMeshCullJobRD &p_job, float p_motion_margin, float p_room);
	void _mm_parts_begin(bool p_remade);
	bool _mm_cull_view_cuts(const AABB &p_box) const;
	static void _mm_shadow_parts_read(const Vector<uint8_t> &p_header);
	void _mm_parts_dispatch(RD::ComputeListID p_list, uint32_t p_run, uint32_t p_from, uint32_t p_commands, RID p_occlusion_set, bool p_shadows);
	RID _mm_cull_occlusion_set(RID p_pyramid, RID p_uniform_buffer);
	// Whether this render's opaque pass is drawn in two phases, before its jobs are made.
	void _occlusion_begin(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, Ref<RenderBufferDataForwardMobile> p_data);
	// Whether a job of the camera's keeps what phase one hides for phase two.
	bool _occlusion_takes(uint64_t p_key, uint64_t p_triangles) const;
	void _occlusion_listed(Ref<RenderBufferDataForwardMobile> p_data);
	// After phase one's draws: the pyramid of their depth, and the records behind the last one tested against it.
	void _occlusion_phase_two(const RenderDataRD *p_render_data, Ref<RenderSceneBuffersRD> p_render_buffers, Ref<RenderBufferDataForwardMobile> p_data);
	RID _mm_cull_list_buffer() const;

	// Heavy meshes drawn by the clusters a view needs (docs/ideas/mobile-cluster-culling.md).
	ClusterCompactRD *cluster_compact = nullptr;
	bool _clusters_enabled() const;
	void _clusters_set_view(const Projection &p_projection, const Transform3D &p_transform, bool p_shadow, const RenderSceneDataRD &p_scene_data);
	uint32_t _cluster_element(const GeometryInstanceSurfaceDataCache *p_surface, uint32_t p_lod_index);

	GlobalPipelineData global_pipeline_data_compiled = {};
	GlobalPipelineData global_pipeline_data_required = {};
	// What a world's own views draw with. A small view in a format of its own (the boot splash, a baked helper texture)
	// would otherwise have every surface of the game compile its pipelines in that format as well.
	struct WorldPipelineData {
		GlobalPipelineData compiled = {};
		GlobalPipelineData required = {};
	};
	HashMap<RID, WorldPipelineData> world_pipeline_data; // By scenario.
	PipelineTarget root_pipeline_target = PIPELINE_TARGET_LDR;
	// What the views in the main viewport's format draw with, for meshes and worlds that nothing has drawn yet. Its color
	// passes are a guess until such a view has drawn. Of views that differ in samples, the largest counts.
	GlobalPipelineData root_pipeline_data = {};
	bool root_pipeline_data_drawn = false;
	RD::TextureSamples root_pipeline_samples = RD::TEXTURE_SAMPLES_1;
	uint64_t root_pipeline_frame = 0;
	int64_t root_pipeline_pixels = 0; // Of this frame's largest so far, and of the frame's before.
	int64_t root_pipeline_pixels_before = 0;
	bool _draws_as_root(PipelineTarget p_target, RD::TextureSamples p_samples, const Size2i &p_size);
	GlobalPipelineData _pipeline_data_for(RID p_scenario) const;
	// The bake pass's framebuffer format (material_bake_prepare()), for the pipelines of materials writing BAKE_OUTPUT.
	RD::FramebufferFormatID material_bake_framebuffer_format = RD::INVALID_ID;

	typedef Pair<SceneShaderForwardMobile::ShaderData *, SceneShaderForwardMobile::ShaderData::PipelineKey> ShaderPipelinePair;

	void _update_global_pipeline_data_requirements_from_project();
	void _update_global_pipeline_data_requirements_from_light_storage();
	void _geometry_instance_add_surface_with_material(GeometryInstanceForwardMobile *ginstance, uint32_t p_surface, SceneShaderForwardMobile::MaterialData *p_material, uint32_t p_material_id, uint32_t p_shader_id, RID p_mesh);
	void _geometry_instance_add_surface_with_material_chain(GeometryInstanceForwardMobile *ginstance, uint32_t p_surface, SceneShaderForwardMobile::MaterialData *p_material, RID p_mat_src, RID p_mesh, bool p_base_pass = false);
	void _geometry_instance_add_surface(GeometryInstanceForwardMobile *ginstance, uint32_t p_surface, RID p_material, RID p_mesh);
	void _geometry_instance_update(RenderGeometryInstance *p_geometry_instance);
	void _mesh_compile_pipeline_for_surface(SceneShaderForwardMobile::ShaderData *p_shader, void *p_mesh_surface, bool p_instanced_surface, RSE::PipelineSource p_source, SceneShaderForwardMobile::ShaderData::PipelineKey &r_pipeline_key, Vector<ShaderPipelinePair> *r_pipeline_pairs = nullptr);
	void _mesh_compile_pipelines_for_surface(const SurfacePipelineData &p_surface, const GlobalPipelineData &p_global, RSE::PipelineSource p_source, Vector<ShaderPipelinePair> *r_pipeline_pairs = nullptr);
	void _mesh_generate_all_pipelines_for_surface_cache(GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global);
	// The pipelines a surface drawn with p_from needs once p_to draws it instead.
	void _mesh_generate_replacement_pipelines(const GeometryInstanceSurfaceDataCache *p_surface_cache, const GlobalPipelineData &p_global, SceneShaderForwardMobile::ShaderData *p_from, SceneShaderForwardMobile::ShaderData *p_to);
	SurfacePipelineData _surface_pipeline_data(const GeometryInstanceSurfaceDataCache *p_surface_cache) const;
	virtual bool _shader_replacement_ready(RID p_shader, RID p_replaced_shader) override;
	virtual bool _shader_ready_for_mesh(RID p_shader, RID p_mesh, bool p_traced) override;
	void _mesh_generate_surface_pipelines(RID p_mesh, uint32_t p_surface, SceneShaderForwardMobile::ShaderData *p_shader, Vector<ShaderPipelinePair> *r_pipeline_pairs = nullptr);
	void _update_dirty_geometry_instances();
	bool dirty_geometry_instances_updated = false; // A scene was drawn since the last frame's geometry_instances_prepare().
	void _update_dirty_geometry_pipelines();
	// Whether this view would draw with p_needs without waiting; what is missing starts to compile, in the background.
	bool _view_pipelines_ready(const GlobalPipelineData &p_needs, WorldPipelineData &r_world, uint64_t &r_visible_ready_usec);

	// Global data about the scene that can be used to pre-allocate resources without relying on culling.
	struct GlobalSurfaceData {
		bool screen_texture_used = false;
		bool depth_texture_used = false;
	} global_surface_data;

	virtual RenderGeometryInstance *geometry_instance_create(RID p_base) override;
	virtual void geometry_instance_free(RenderGeometryInstance *p_geometry_instance) override;
	virtual void geometry_instances_prepare(bool p_undrawn_only) override;

	virtual uint32_t geometry_instance_get_pair_mask() override;
	virtual bool geometry_instance_supports_assembly_parts() const override { return assembly_parts; }

	/* PIPELINES */

	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) override;
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override;

	/* SHADER LIBRARY */

	virtual void enable_features(BitField<FeatureBits> p_feature_bits) override;
	virtual String get_name() const override;

	virtual bool free(RID p_rid) override;

	virtual void update() override;

	virtual void base_uniforms_changed() override;

	virtual bool is_dynamic_gi_supported() const override;
	virtual bool is_sdfgi_supported() const override;
	virtual bool is_volumetric_supported() const override;
	// Cached sun and lamp shadows, with rendering/lights_and_shadows/mobile/cached_shadows (docs/ideas/mobile-shadow-caching.md).
	virtual bool supports_cached_shadows() const override { return _cached_shadows_enabled(); }
	virtual bool supports_kept_cascade_movers() const override { return _cached_shadows_enabled(); }
	virtual bool shadow_receiver_masks_used(const Ref<RenderSceneBuffers> &p_render_buffers) const override;
	virtual bool shadow_receiver_masks_from_culling() const override { return true; }
	virtual void setup_added_light(const RSE::LightType p_type, const Transform3D &p_transform, float p_radius, float p_spot_aperture, const Vector2 &p_area_size) override;
	virtual uint32_t get_max_elements() const override;

	RenderForwardMobile();
	~RenderForwardMobile();
};
} // namespace RendererSceneRenderImplementation
