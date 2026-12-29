/**************************************************************************/
/*  scene_shader_forward_mobile.h                                         */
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

#include "servers/rendering/renderer_rd/instance_state_rd.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/shaders/forward_mobile/scene_forward_mobile.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/rendering_server_types.h"

namespace RendererSceneRenderImplementation {

class SceneShaderForwardMobile {
private:
	static SceneShaderForwardMobile *singleton;
	static Mutex singleton_mutex;
	// The compilers', apart from the one above: a worker can hold it for as long as a big shader takes to translate,
	// and frames take the other one.
	static Mutex compiler_mutex;

public:
	enum ShaderVersion {
		SHADER_VERSION_COLOR_PASS,
		SHADER_VERSION_LIGHTMAP_COLOR_PASS,
		SHADER_VERSION_SHADOW_PASS,
		SHADER_VERSION_SHADOW_PASS_DP,
		SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL,

		SHADER_VERSION_COLOR_PASS_MULTIVIEW,
		SHADER_VERSION_LIGHTMAP_COLOR_PASS_MULTIVIEW,
		SHADER_VERSION_SHADOW_PASS_MULTIVIEW,
		SHADER_VERSION_MOTION_VECTORS_MULTIVIEW,

		SHADER_VERSION_DEPTH_PASS_WITH_SDF, // SDFGI voxelisation (rendering/global_illumination/sdfgi/mobile/enabled).

		// The camera's depth prepass, drawn only for screen-space ambient occlusion (Environment.ssao_enabled) and
		// screen-space sun shadows (rendering/lights_and_shadows/mobile/screen_space_shadows).
		SHADER_VERSION_DEPTH_PASS,
		SHADER_VERSION_DEPTH_PASS_MULTIVIEW,

		// How what moves by itself moved on the screen, for a temporal upscaler (docs/ideas/mobile-temporal-upscaling.md).
		SHADER_VERSION_MOTION_VECTORS,

		SHADER_VERSION_MAX
	};

	enum ShaderCount {
		SHADER_COUNT_NONE,
		SHADER_COUNT_SINGLE,
		SHADER_COUNT_MULTIPLE
	};

	_FORCE_INLINE_ static ShaderCount shader_count_for(uint32_t p_count) {
		if (p_count == 0) {
			return SHADER_COUNT_NONE;
		} else if (p_count == 1) {
			return SHADER_COUNT_SINGLE;
		} else {
			return SHADER_COUNT_MULTIPLE;
		}
	}

	enum ShaderGroup {
		SHADER_GROUP_FP32,
		SHADER_GROUP_FP32_MULTIVIEW,
		SHADER_GROUP_FP16,
		SHADER_GROUP_FP16_MULTIVIEW,
		SHADER_GROUP_FP32_SDF,
		SHADER_GROUP_FP16_SDF,
		SHADER_GROUP_FP32_DEPTH,
		SHADER_GROUP_FP16_DEPTH,
		SHADER_GROUP_FP32_MOTION,
		SHADER_GROUP_FP16_MOTION,
	};

	struct ShaderSpecialization {
		union {
			uint32_t packed_0;

			struct {
				uint32_t use_light_projector : 1;
				uint32_t use_light_soft_shadows : 1;
				uint32_t use_directional_soft_shadows : 1;
				uint32_t decal_use_mipmaps : 1;

				uint32_t projector_use_mipmaps : 1;
				uint32_t disable_fog : 1;
				uint32_t use_depth_fog : 1;
				uint32_t use_fog_aerial_perspective : 1;

				uint32_t use_fog_sun_scatter : 1;
				uint32_t use_fog_height_density : 1;
				uint32_t use_lightmap_bicubic_filter : 1;
				uint32_t use_material_debanding : 1;

				uint32_t multimesh : 1;
				uint32_t multimesh_format_2d : 1;
				uint32_t multimesh_has_color : 1;
				uint32_t multimesh_has_custom_data : 1;

				uint32_t scene_use_ambient_cubemap : 1;
				uint32_t scene_use_reflection_cubemap : 1;
				uint32_t scene_roughness_limiter_enabled : 1;
				uint32_t material_feedback : 1;

				uint32_t soft_shadow_samples : 6;
				uint32_t penumbra_shadow_samples : 6;
			};
		};

		union {
			uint32_t packed_1;

			struct {
				uint32_t directional_soft_shadow_samples : 6;
				uint32_t directional_penumbra_shadow_samples : 6;
				uint32_t omni_lights : 2;
				uint32_t spot_lights : 2;
				uint32_t area_lights : 2;
				uint32_t reflection_probes : 2;
				uint32_t directional_lights : 2;
				uint32_t decals : 1;
				uint32_t directional_light_blend_splits : 8;
				uint32_t use_volumetric_fog : 1;
			};
		};

		union {
			float packed_2;
			float luminance_multiplier;
		};

		union {
			uint32_t packed_3;

			struct {
				uint32_t use_sdfgi : 1; // SDFGI probes light the surface (rendering/global_illumination/sdfgi/mobile/enabled).
				uint32_t use_ssao : 1; // Screen-space ambient occlusion from the depth prepass (Environment.ssao_enabled).
				uint32_t use_screen_space_shadows : 1; // Contact shadows of the first directional light (mobile/screen_space_shadows).
				uint32_t float_color_dither : 1; // The color buffer is B10G11R11: rounds with noise, against bands.
				uint32_t page_feedback : 1; // This draw's turn to ask for pages (PageFeedbackRD).
				uint32_t camera_cutout_off : 1; // The camera cut-out cannot reach this draw (CAMERA_CUTOUT_REACH false).
				uint32_t region_off : 8; // Bit n: no region of gate n reaches this draw (REGION_REACHn false; shader_set_region_gate).
				uint32_t sss_specular_only : 1; // Skin's reflections, without the light its blur spreads (_process_sss()).
				uint32_t sss_diffuse_only : 1; // Skin's light to blur, its strength in the alpha.
				uint32_t instance_state_per : 3; // vec4s per record of the MultiMesh's instance state, written this frame; 0: none.
				uint32_t record_fade : 1; // A culled MultiMesh whose records fade by a per-pixel discard (scene_forward_mobile.glsl, record_fade): shades at 1x1.
				uint32_t assembly : 1; // A mesh part (draw_call.assembly).
				uint32_t bake_pass : 1; // render_material()'s bake pass (IN_BAKE_PASS), which needs none of the material's code for the view.
				uint32_t half_size : 1; // Drawn at half the size each way (render_mode half_resolution): the depth copy has four pixels to this one.
				uint32_t shadow_near_cut : 1; // A lamp's view with casters before its near plane (PipelineKey::clamp_depth): drops what LAMP_SHADOW_NEAR would.
				uint32_t clouds_off : 1; // No directional light has a projector and there is no cloud sky map (cloud_sky_inc.glsl returns 1).
				uint32_t padding_3 : 6;
				uint32_t shade_once : 1; // One triangle that shades the varyings kept in textures (render_mode shade_once).
			};
		};
	};

	struct UbershaderConstants {
		union {
			uint32_t packed_0;

			struct {
				uint32_t cull_mode : 2;
			};
		};
	};

	struct ShaderData : public RendererRD::MaterialStorage::ShaderData {
		enum DepthDraw {
			DEPTH_DRAW_DISABLED,
			DEPTH_DRAW_OPAQUE,
			DEPTH_DRAW_ALWAYS
		};

		enum DepthTest {
			DEPTH_TEST_DISABLED,
			DEPTH_TEST_ENABLED,
			DEPTH_TEST_ENABLED_INVERTED,
		};

		enum CullVariant {
			CULL_VARIANT_NORMAL,
			CULL_VARIANT_REVERSED,
			CULL_VARIANT_DOUBLE_SIDED,
			CULL_VARIANT_MAX

		};

		enum AlphaAntiAliasing {
			ALPHA_ANTIALIASING_OFF,
			ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE,
			ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE
		};

		enum StencilFlags {
			STENCIL_FLAG_READ = 1,
			STENCIL_FLAG_WRITE = 2,
			STENCIL_FLAG_WRITE_DEPTH_FAIL = 4,
		};

		enum StencilCompare {
			STENCIL_COMPARE_LESS,
			STENCIL_COMPARE_EQUAL,
			STENCIL_COMPARE_LESS_OR_EQUAL,
			STENCIL_COMPARE_GREATER,
			STENCIL_COMPARE_NOT_EQUAL,
			STENCIL_COMPARE_GREATER_OR_EQUAL,
			STENCIL_COMPARE_ALWAYS,
			STENCIL_COMPARE_MAX // Not an actual operator, just the amount of operators.
		};

		struct PipelineKey {
			RD::VertexFormatID vertex_format_id;
			RD::FramebufferFormatID framebuffer_format_id;
			RD::PolygonCullMode cull_mode = RD::POLYGON_CULL_MAX;
			RSE::PrimitiveType primitive_type = RSE::PRIMITIVE_MAX;
			ShaderSpecialization shader_specialization = {};
			ShaderVersion version = SHADER_VERSION_MAX;
			uint32_t render_pass = 0;
			uint32_t wireframe = false;
			uint32_t ubershader = false;
			uint32_t clamp_depth = 0; // A lamp's shadow with casters before its near plane (RenderGeometryInstanceBase::shadow_view_has_near_casters()).

			uint32_t hash() const {
				uint32_t h = hash_murmur3_one_32(vertex_format_id);
				h = hash_murmur3_one_32(framebuffer_format_id, h);
				h = hash_murmur3_one_32(cull_mode, h);
				h = hash_murmur3_one_32(primitive_type, h);
				h = hash_murmur3_one_32(shader_specialization.packed_0, h);
				h = hash_murmur3_one_32(shader_specialization.packed_1, h);
				h = hash_murmur3_one_float(shader_specialization.packed_2, h);
				h = hash_murmur3_one_32(shader_specialization.packed_3, h);
				h = hash_murmur3_one_32(version, h);
				h = hash_murmur3_one_32(render_pass, h);
				h = hash_murmur3_one_32(wireframe, h);
				h = hash_murmur3_one_32(ubershader | (clamp_depth << 1), h);
				return hash_fmix32(h);
			}
		};

		void _create_pipeline(PipelineKey p_pipeline_key);
		PipelineHashMapRD<PipelineKey, ShaderData, void (ShaderData::*)(PipelineKey)> pipeline_hash_map;

		RID version;

		static const uint32_t VERTEX_INPUT_MASKS_SIZE = SHADER_VERSION_MAX * 2;
		std::atomic<uint64_t> vertex_input_masks[VERTEX_INPUT_MASKS_SIZE] = {};

		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;

		Vector<uint32_t> ubo_offsets;
		uint32_t ubo_size = 0;

		String code;

		DepthDraw depth_draw;
		DepthTest depth_test;

		int blend_mode = BLEND_MODE_MIX;
		int depth_test_disabledi = 0;
		int depth_test_invertedi = 0;
		int alpha_antialiasing_mode = ALPHA_ANTIALIASING_OFF;
		int cull_mode = RSE::CULL_MODE_BACK;

		bool uses_point_size = false;
		bool uses_alpha = false;
		bool uses_blend_alpha = false;
		bool uses_alpha_clip = false;
		bool uses_alpha_antialiasing = false;
		bool uses_depth_prepass_alpha = false;
		bool uses_discard = false;
		bool writes_depth = false;
		// The only discards are BaseMaterial3D's camera cut-out, which never applies in shadow passes.
		bool discard_only_camera_cutout = false;
		bool has_camera_cutout = false; // it calls camera_cutout_discard()
		// Its discards only cut a side page's bake or the camera cut-out: with camera_cutout_off it takes coarse shading rates.
		bool discard_only_bake_or_cutout = false;
		bool uses_page_feedback = false;
		// The shader's instance_state() (docs/ideas/mobile-instance-state.md), for instance_state_pass.
		RendererRD::InstanceStateRD::Program instance_state;
		bool uses_roughness = false;
		bool uses_normal = false;
		bool uses_tangent = false;
		bool writes_tangent = false;
		bool uses_particle_trails = false;
		// render_mode shade_once, with varyings that can be kept: SHADER_VERSION_LIGHTMAP_COLOR_PASS writes them.
		bool shade_once = false;
		uint32_t shade_once_targets = 0; // What they are kept in, 0 where the render modes need the usual draw.
		uint32_t shade_once_half_mask = 0;
		bool shade_once_depth_pair = false;

		bool half_resolution = false; // render_mode half_resolution, on a surface that can be drawn so (HalfSizeBlend).
		bool thin_shadow_caster = false; // Its pixels are marked for the screen-space sun shadows (ScreenSpaceShadows).
		bool uses_normal_map = false;
		bool uses_bent_normal_map = false;
		bool wireframe = false;

		bool unshaded = false;
		bool uses_vertex = false;
		bool uses_vertex_id = false;
		bool uses_position = false;
		bool uses_sss = false;
		bool uses_transmittance = false;
		bool uses_screen_texture = false;
		bool uses_depth_texture = false;
		bool uses_normal_texture = false;
		bool uses_screen_texture_mipmaps = false;
		bool uses_time = false;
		bool uses_vertex_time = false;
		bool uses_vertex_previous_frame = false; // vertex() tells last frame's call apart: it may move without TIME.
		bool uses_fragment_time = false;
		bool writes_modelview_or_projection = false;
		bool uses_world_coordinates = false;
		bool uses_billboard_transform = false;
		bool uses_bake_output = false; // writes BAKE_OUTPUT0..3 (scenario_bake_material's bake pass)

		bool stencil_enabled = false;
		uint32_t stencil_flags = 0;
		StencilCompare stencil_compare = STENCIL_COMPARE_LESS;
		uint32_t stencil_reference = 0;

		uint64_t last_pass = 0;
		uint32_t index = 0;

		_FORCE_INLINE_ bool uses_alpha_pass() const {
			bool has_read_screen_alpha = uses_screen_texture || uses_depth_texture || uses_normal_texture;
			bool has_base_alpha = (uses_alpha && (!uses_alpha_clip || uses_alpha_antialiasing));
			bool has_blend_alpha = uses_blend_alpha;
			bool has_alpha = has_base_alpha || has_blend_alpha;
			bool no_depth_draw = depth_draw == DEPTH_DRAW_DISABLED;
			bool no_depth_test = depth_test != DEPTH_TEST_ENABLED;
			return has_alpha || has_read_screen_alpha || no_depth_draw || no_depth_test;
		}

		_FORCE_INLINE_ bool uses_depth_in_alpha_pass() const {
			bool no_depth_draw = depth_draw == DEPTH_DRAW_DISABLED;
			bool no_depth_test = depth_test != DEPTH_TEST_ENABLED;
			return (uses_depth_prepass_alpha || uses_alpha_antialiasing) && !(no_depth_draw || no_depth_test);
		}

		_FORCE_INLINE_ bool uses_shared_shadow_material() const {
			bool backface_culling = cull_mode == RSE::CULL_MODE_BACK;
			return !uses_particle_trails && !writes_modelview_or_projection && !uses_vertex && (!uses_discard || discard_only_camera_cutout) && !uses_depth_prepass_alpha && !uses_alpha_clip && !uses_alpha_antialiasing && !uses_point_size && !uses_world_coordinates && !uses_billboard_transform && !wireframe && !stencil_enabled && backface_culling;
		}

		virtual void set_code(const String &p_Code);
		virtual bool is_animated() const;
		virtual bool casts_shadows() const;
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const;
		RD::PolygonCullMode get_cull_mode_from_cull_variant(CullVariant p_cull_variant);
		void _clear_vertex_input_mask_cache();
		RID get_shader_variant(ShaderVersion p_shader_version, bool p_ubershader) const;
		uint64_t get_vertex_input_mask(ShaderVersion p_shader_version, bool p_ubershader);
		bool is_valid() const;

		SelfList<ShaderData> shader_list_element;

		ShaderData();
		virtual ~ShaderData();
	};

	RendererRD::MaterialStorage::ShaderData *_create_shader_func();
	static RendererRD::MaterialStorage::ShaderData *_create_shader_funcs() {
		return static_cast<SceneShaderForwardMobile *>(singleton)->_create_shader_func();
	}

	struct MaterialData : public RendererRD::MaterialStorage::MaterialData {
		ShaderData *shader_data = nullptr;
		RID uniform_set;
		uint64_t last_pass = 0;
		uint32_t index = 0;
		RID next_pass;
		uint8_t priority;
		virtual void set_render_priority(int p_priority);
		virtual void set_next_pass(RID p_pass);
		virtual bool update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty);
		// The material's uniforms and textures for instance_state_pass, made on first use.
		RID instance_state_uniform_set;
		virtual ~MaterialData();
	};

	SelfList<ShaderData>::List shader_list;

	RendererRD::MaterialStorage::MaterialData *_create_material_func(ShaderData *p_shader);
	static RendererRD::MaterialStorage::MaterialData *_create_material_funcs(RendererRD::MaterialStorage::ShaderData *p_shader) {
		return static_cast<SceneShaderForwardMobile *>(singleton)->_create_material_func(static_cast<ShaderData *>(p_shader));
	}

	SceneForwardMobileShaderRD shader;
	ShaderCompiler compiler;
	// Not initialized (so every vertex() works the values out itself) where the GPU allows too few storage buffers a stage.
	RendererRD::InstanceStateRD instance_state_pass; // docs/ideas/mobile-instance-state.md
	static RendererRD::InstanceStateRD::Material _instance_state_material(RID p_material);
	bool use_fp16 = false;
	bool emulate_point_size = false;

	RID default_shader;
	RID default_material;
	RID overdraw_material_shader;
	RID overdraw_material;
	RID debug_shadow_splits_material_shader;
	RID debug_shadow_splits_material;
	RID default_shader_rd;
	RID default_multiview_shader_rd; // Made on first use: get_default_shader_rd(true).
	RID default_shader_sdfgi_rd; // The default material's SDF variant, once the SDF group is enabled.

	RID default_vec4_xform_buffer;
	RID default_vec4_xform_uniform_set;
	RID default_material_feedback_buffer;

	RID shadow_sampler;

	RID default_material_uniform_set;
	ShaderData *default_material_shader_ptr = nullptr;

	RID overdraw_material_uniform_set;
	ShaderData *overdraw_material_shader_ptr = nullptr;

	RID debug_shadow_splits_material_uniform_set;
	ShaderData *debug_shadow_splits_material_shader_ptr = nullptr;

	SceneShaderForwardMobile();
	~SceneShaderForwardMobile();

	ShaderSpecialization default_specialization = {};

	uint32_t pipeline_compilations[RSE::PIPELINE_SOURCE_MAX] = {};

	void init(const String p_defines);
	void set_default_specialization(const ShaderSpecialization &p_specialization);
	uint32_t get_pipeline_compilations(RSE::PipelineSource p_source);
	void enable_fp32_shader_group();
	void enable_fp16_shader_group();
	void enable_multiview_shader_group();
	void enable_sdf_shader_group();
	void enable_depth_shader_group();
	void enable_motion_shader_group();
	void set_baked_precisions(bool p_fp32, bool p_fp16);
	bool is_multiview_shader_group_enabled() const;
	// The shader a render pass set is made for: under multiview its screen textures are arrays.
	RID get_default_shader_rd(bool p_is_multiview = false);
};

} // namespace RendererSceneRenderImplementation
