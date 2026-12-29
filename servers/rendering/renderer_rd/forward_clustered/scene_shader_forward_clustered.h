/**************************************************************************/
/*  scene_shader_forward_clustered.h                                      */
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

#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_capture.h"
#include "servers/rendering/renderer_rd/instance_state_rd.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/scene_compute_raster.glsl.gen.h"
#include "servers/rendering/renderer_rd/shaders/forward_clustered/scene_forward_clustered.glsl.gen.h"
#include "servers/rendering/renderer_rd/storage_rd/material_storage.h"
#include "servers/rendering/rendering_billboard.h"
#include "servers/rendering/rendering_server_types.h"

namespace RendererSceneRenderImplementation {

class SceneShaderForwardClustered {
private:
	static SceneShaderForwardClustered *singleton;
	static Mutex singleton_mutex;
	// The compilers', apart from the one above: a worker can hold it for as long as a big shader takes to translate,
	// and frames take the other one.
	static Mutex compiler_mutex;

public:
	enum ShaderGroup {
		SHADER_GROUP_BASE, // Always compiled at the beginning.
		SHADER_GROUP_ADVANCED,
		SHADER_GROUP_MULTIVIEW,
		SHADER_GROUP_ADVANCED_MULTIVIEW,
		SHADER_GROUP_OIT, // Compiled on first blend_oit material.
		SHADER_GROUP_OIT_MULTIVIEW,
		SHADER_GROUP_OIT_UNUSED, // OIT combos that are never requested; never enabled.
		SHADER_GROUP_RT_CAPTURE, // Path tracer vertex capture; compiled on first capture.
		SHADER_GROUP_VISIBILITY_IDS, // Normal-roughness prepass with triangle IDs; compiled when the IDs are first wanted.
		SHADER_GROUP_DEPTH_VISIBILITY_IDS, // Depth prepass with triangle IDs and no normals; compiled when first wanted.
		SHADER_GROUP_DEPTH_VISIBILITY_IDS_MOTION, // The same writing motion vectors too.
		SHADER_GROUP_PREPASS_MOTION, // Prepass versions writing motion vectors (step 3h); compiled when first wanted.
		SHADER_GROUP_MESH, // Mesh shading depth pass (meshlet surfaces in shadow passes); compiled on first use.
		SHADER_GROUP_MESH_PAGES, // Mesh shading from streamed geometry pages (geometry-streaming-pool.md step 4); on first use.
		SHADER_GROUP_MESH_PAGES_MULTIVIEW, // The page versions in multiview passes (XR); on first use.
		SHADER_GROUP_MESH_PAGES_IDS, // The page versions of the prepass writing triangle IDs; on first use.
		SHADER_GROUP_MESH_PAGES_MOTION, // Of the prepass writing motion vectors.
		SHADER_GROUP_MESH_PAGES_IDS_MOTION, // Of the prepass writing both.
	};

	// Not an enum because these values are constants that are processed as numbers
	// to arrive at a unique version for a particular shader.
	struct ShaderVersion {
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS = 0;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_DP = 1;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS = 2;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI = 3;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_MULTIVIEW = 4;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW = 5;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW = 6;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_WITH_MATERIAL = 7;
		constexpr static uint16_t SHADER_VERSION_DEPTH_PASS_WITH_SDF = 8;
		constexpr static uint16_t SHADER_VERSION_COLOR_PASS = 9;
	};

	enum ShaderColorPassFlags {
		SHADER_COLOR_PASS_FLAG_UBERSHADER = 1 << 0,
		SHADER_COLOR_PASS_FLAG_SEPARATE_SPECULAR = 1 << 1,
		SHADER_COLOR_PASS_FLAG_LIGHTMAP = 1 << 2,
		SHADER_COLOR_PASS_FLAG_MULTIVIEW = 1 << 3,
		SHADER_COLOR_PASS_FLAG_MOTION_VECTORS = 1 << 4,
		SHADER_COLOR_PASS_FLAG_OIT = 1 << 5,
		SHADER_COLOR_PASS_FLAG_COUNT = 1 << 6
	};

	// Single variant after the color pass combinations; has no ubershader.
	static constexpr uint16_t SHADER_VERSION_RT_CAPTURE = ShaderVersion::SHADER_VERSION_COLOR_PASS * 2 + SHADER_COLOR_PASS_FLAG_COUNT;
	// The normal-roughness prepass that also writes triangle IDs (docs/ideas/visibility-buffer.md), then its ubershader.
	// A version, not a specialization: its fragment stage has a second output, which only the IDs' framebuffer takes.
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS = SHADER_VERSION_RT_CAPTURE + 1;
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_UBERSHADER = SHADER_VERSION_RT_CAPTURE + 2;
	// The prepass's moving surfaces writing their motion vectors too (docs/ideas/gpu-driven-plants.md, step 3h; UE's
	// r.VelocityOutputPass 0): the depth versions with the color pass key's MOTION_VECTORS flag, then each ubershader.
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_MOTION = SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_UBERSHADER + 1;
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MOTION = SHADER_VERSION_DEPTH_PASS_MOTION + 2;
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_MOTION = SHADER_VERSION_DEPTH_PASS_MOTION + 4;
	// Depth and triangle IDs only, for a view whose normals nothing reads: the material runs no further than its discard
	// (docs/ideas/visibility-buffer.md, "What the prepass costs"). Then its ubershader, and both with motion vectors.
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS = SHADER_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS_MOTION + 2;
	static constexpr uint16_t SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS_MOTION = SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS + 2;
	static constexpr uint16_t SHADER_VERSION_LAST = SHADER_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS_MOTION + 1;
	// Task and mesh stages instead of the vertex stage (docs/ideas/raster-mesh-shader-clusters.md); no ubershader.
	// Depth, depth with normal and roughness (and voxel GI), then opaque colour by separate specular (bit 0) and motion
	// vectors (bit 1).
	static constexpr uint16_t SHADER_VERSION_MESH_DEPTH_PASS = SHADER_VERSION_LAST + 1; // SHADER_VERSION_LAST is the last motion ubershader, not a count.
	static constexpr uint16_t SHADER_VERSION_MESH_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS = SHADER_VERSION_MESH_DEPTH_PASS + 1;
	static constexpr uint16_t SHADER_VERSION_MESH_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI = SHADER_VERSION_MESH_DEPTH_PASS + 2;
	static constexpr uint16_t SHADER_VERSION_MESH_COLOR_PASS = SHADER_VERSION_MESH_DEPTH_PASS + 3;
	static constexpr uint16_t SHADER_VERSION_MESH_MAX = SHADER_VERSION_MESH_COLOR_PASS + 4;
	// The same seven versions drawing streamed pages (MESH_PAGES), in the same order.
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_DEPTH_PASS = SHADER_VERSION_MESH_MAX;
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_SEVEN_MAX = SHADER_VERSION_MESH_PAGES_DEPTH_PASS + (SHADER_VERSION_MESH_MAX - SHADER_VERSION_MESH_DEPTH_PASS);
	// Page only: an omni light's dual paraboloid shadow half (MODE_DUAL_PARABOLOID), then the seven in multiview.
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_DEPTH_PASS_DP = SHADER_VERSION_MESH_PAGES_SEVEN_MAX;
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_MULTIVIEW_DEPTH_PASS = SHADER_VERSION_MESH_PAGES_DEPTH_PASS_DP + 1;
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_MAX = SHADER_VERSION_MESH_PAGES_MULTIVIEW_DEPTH_PASS + (SHADER_VERSION_MESH_MAX - SHADER_VERSION_MESH_DEPTH_PASS);
	// Page only: the prepass with triangle IDs, with motion vectors and with both, each without (first) and with normal and
	// roughness. The colour pass tests depth EQUAL, so a surface it draws from pages has pages in every kind of prepass.
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_PREPASS = SHADER_VERSION_MESH_PAGES_MAX;
	static constexpr uint16_t SHADER_VERSION_MESH_PAGES_PREPASS_MAX = SHADER_VERSION_MESH_PAGES_PREPASS + 6;
	// The color pass flags a mesh shading colour variant exists for.
	static constexpr uint32_t MESH_COLOR_PASS_FLAGS = (1 << 1) | (1 << 4); // PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR | _MOTION_VECTORS

	enum PipelineVersion {
		PIPELINE_VERSION_DEPTH_PASS,
		PIPELINE_VERSION_DEPTH_PASS_DP,
		PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS,
		PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI,
		PIPELINE_VERSION_DEPTH_PASS_WITH_MATERIAL,
		PIPELINE_VERSION_DEPTH_PASS_WITH_SDF,
		PIPELINE_VERSION_DEPTH_PASS_MULTIVIEW,
		PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_MULTIVIEW,
		PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VOXEL_GI_MULTIVIEW,
		PIPELINE_VERSION_COLOR_PASS,
		PIPELINE_VERSION_RT_CAPTURE,
		PIPELINE_VERSION_DEPTH_PASS_WITH_NORMAL_AND_ROUGHNESS_AND_VISIBILITY_IDS,
		PIPELINE_VERSION_DEPTH_PASS_WITH_VISIBILITY_IDS,
		PIPELINE_VERSION_MAX
	};

	enum PipelineColorPassFlags {
		PIPELINE_COLOR_PASS_FLAG_TRANSPARENT = 1 << 0, // Can't combine with SEPARATE_SPECULAR.
		PIPELINE_COLOR_PASS_FLAG_SEPARATE_SPECULAR = 1 << 1, // Can't combine with TRANSPARENT.
		PIPELINE_COLOR_PASS_FLAG_LIGHTMAP = 1 << 2,
		PIPELINE_COLOR_PASS_FLAG_MULTIVIEW = 1 << 3,
		PIPELINE_COLOR_PASS_FLAG_MOTION_VECTORS = 1 << 4,
		PIPELINE_COLOR_PASS_FLAG_OIT = 1 << 5, // Only combines with TRANSPARENT (+ LIGHTMAP/MULTIVIEW).
		// Drawn into the path tracer's transparency layer (premultiplied colour and
		// coverage, laid over Ray Reconstruction's output): additive and subtractive
		// blends leave the coverage alone there, or they would hide what's under them.
		PIPELINE_COLOR_PASS_FLAG_TRANSPARENCY_LAYER = 1 << 6,
		PIPELINE_COLOR_PASS_FLAG_OPTIONS = 7,
		PIPELINE_COLOR_PASS_FLAG_COMBINATIONS = 1 << PIPELINE_COLOR_PASS_FLAG_OPTIONS,
	};

	struct ShaderSpecialization {
		union {
			uint32_t packed_0;

			struct {
				uint32_t use_forward_gi : 1;
				uint32_t use_light_projector : 1;
				uint32_t use_light_soft_shadows : 1;
				uint32_t use_directional_soft_shadows : 1;
				uint32_t decal_use_mipmaps : 1;
				uint32_t projector_use_mipmaps : 1;
				uint32_t use_depth_fog : 1;
				uint32_t use_lightmap_bicubic_filter : 1;
				uint32_t soft_shadow_samples : 6;
				uint32_t penumbra_shadow_samples : 6;
				uint32_t directional_soft_shadow_samples : 6;
				uint32_t directional_penumbra_shadow_samples : 6;
			};
		};

		union {
			uint32_t packed_1;

			struct {
				uint32_t multimesh : 1;
				uint32_t multimesh_format_2d : 1;
				uint32_t multimesh_has_color : 1;
				uint32_t multimesh_has_custom_data : 1;
				uint32_t fog_use_legacy_blending : 1;
				uint32_t cluster_has_area_light : 1;
				uint32_t material_debug_mode : 5; // See material_debug_mode_from_environment().
				uint32_t volumetric_fog_sampling : 2; // RSE::EnvironmentVolumetricFogSampling.
				uint32_t material_feedback : 1; // Texture streaming: write the sampled mips (TextureStreaming).
				uint32_t camera_cutout_off : 1; // The camera cut-out cannot reach this draw (CAMERA_CUTOUT_REACH false).
				uint32_t visibility_ids : 1; // The prepass also writes triangle IDs (docs/ideas/visibility-buffer.md).
				uint32_t shadow_views : 1; // A light's cascades in one pass (ShadowViews; docs/ideas/shadow-caching.md).
				uint32_t dither_fade : 1; // A visibility-range fade drawn opaque, dithered (rendering/visibility_range/dithered_fade).
				uint32_t color_after_prepass : 1; // Colour pass of a surface the depth prepass cut out already: no alpha-test or crossfade discard.
				uint32_t instance_state_valid : 1; // The MultiMesh's instance state was written this frame: vertex() needs no fallback.
				uint32_t motion_one_call : 1; // Nothing but time and the camera changed since last frame: PREVIOUS_VERTEX is certain to hold.
				uint32_t region_off : 8; // Bit n: no region of gate n reaches this draw (REGION_REACHn false; shader_set_region_gate).
				uint32_t bake_pass : 1; // render_material()'s bake pass (IN_BAKE_PASS), which needs none of the material's code for the view.
				uint32_t shadow_near_cut : 1; // A lamp's view with casters before its near plane (PipelineKey::clamp_depth): drops what LAMP_SHADOW_NEAR would.
			};
		};

		uint32_t packed_2;
	};

	static uint32_t material_debug_mode_from_environment(int p_pathtracing_debug_mode);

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

		enum DiffuseMode {
			DIFFUSE_LAMBERT,
			DIFFUSE_BURLEY,
			DIFFUSE_LAMBERT_WRAP,
			DIFFUSE_TOON,
		};

		enum SpecularMode {
			SPECULAR_SCHLICK_GGX,
			SPECULAR_TOON,
			SPECULAR_DISABLED,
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

		// The colour pass's draws of an instance that shares its pixels between two materials
		// (RenderingServer.instance_geometry_set_color_material()), told apart by the stencil's highest bit.
		enum ColorSplit : uint32_t {
			COLOR_SPLIT_NONE, // the draws of everything else
			COLOR_SPLIT_PICK, // the pick material, depth only: marks what it does not discard
			COLOR_SPLIT_PICKED, // the colour material, on the marked pixels
			COLOR_SPLIT_REST, // the instance's own material, on the others
		};
		static constexpr uint32_t COLOR_SPLIT_STENCIL = 0x80;

		struct PipelineKey {
			RD::VertexFormatID vertex_format_id;
			RD::FramebufferFormatID framebuffer_format_id;
			RD::PolygonCullMode cull_mode = RD::POLYGON_CULL_MAX;
			RD::PolygonFrontFace front_face = RD::POLYGON_FRONT_FACE_CLOCKWISE;
			RSE::PrimitiveType primitive_type = RSE::PRIMITIVE_MAX;
			PipelineVersion version = PipelineVersion::PIPELINE_VERSION_MAX;
			uint32_t color_pass_flags = 0;
			ShaderSpecialization shader_specialization = {};
			uint32_t wireframe = false;
			uint32_t ubershader = false;
			uint32_t color_split = COLOR_SPLIT_NONE;
			uint32_t mesh_shading = 0; // 1: the variant with task and mesh stages (vertex_format_id INVALID_ID); 2: its page variant.
			uint32_t own_depth = 0; // An opaque colour pass without a depth prepass before it: tests and writes depth itself.
			uint32_t after_depth = 0; // Normals and roughness over a finished depth prepass: tests its depth for equality, writes none.
			uint32_t clamp_depth = 0; // A lamp's shadow with casters before its near plane (RenderGeometryInstanceBase::shadow_view_has_near_casters()).

			uint32_t hash() const {
				uint32_t h = hash_murmur3_one_64(vertex_format_id);
				h = hash_murmur3_one_32(framebuffer_format_id, h);
				h = hash_murmur3_one_32(cull_mode, h);
				h = hash_murmur3_one_32(front_face, h);
				h = hash_murmur3_one_32(primitive_type, h);
				h = hash_murmur3_one_32(version, h);
				h = hash_murmur3_one_32(color_pass_flags, h);
				h = hash_murmur3_one_32(shader_specialization.packed_0, h);
				h = hash_murmur3_one_32(shader_specialization.packed_1, h);
				h = hash_murmur3_one_32(shader_specialization.packed_2, h);
				h = hash_murmur3_one_32(wireframe, h);
				h = hash_murmur3_one_32(ubershader, h);
				h = hash_murmur3_one_32(mesh_shading, h);
				h = hash_murmur3_one_32(own_depth | (after_depth << 1) | (clamp_depth << 2), h);
				h = hash_murmur3_one_32(color_split, h);
				return hash_fmix32(h);
			}
		};

		void _create_pipeline(PipelineKey p_pipeline_key);
		PipelineHashMapRD<PipelineKey, ShaderData, void (ShaderData::*)(PipelineKey)> pipeline_hash_map;

		// instance_geometry_set_color_material(): one log line when a shader first draws in place of a surface's own, with how
		// long that waited for its pipelines. Timings taken before it are of the slower shader.
		uint64_t color_wait_from = 0;
		bool color_ready_logged = false;
		void log_color_ready(bool p_ready, bool p_split);

		RID version;

		static const uint32_t VERTEX_INPUT_MASKS_SIZE = SHADER_VERSION_MESH_PAGES_PREPASS_MAX;
		std::atomic<uint64_t> vertex_input_masks[VERTEX_INPUT_MASKS_SIZE] = {};

		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;

		Vector<uint32_t> ubo_offsets;
		uint32_t ubo_size = 0;

		String code;

		DepthDraw depth_draw = DEPTH_DRAW_OPAQUE;
		DepthTest depth_test = DEPTH_TEST_ENABLED;

		int blend_mode = BLEND_MODE_MIX;
		int depth_test_disabledi = 0;
		int depth_test_invertedi = 0;
		int alpha_antialiasing_mode = ALPHA_ANTIALIASING_OFF;

		bool uses_point_size = false;
		bool uses_alpha = false;
		bool uses_blend_alpha = false;
		bool uses_alpha_clip = false;
		bool uses_alpha_antialiasing = false;
		bool uses_depth_prepass_alpha = false;
		// render_mode alpha_motion_vectors: drawn in the alpha pass, it still writes its motion
		// vectors, blended by its alpha (Unreal's translucent "Output Velocity").
		bool uses_alpha_motion_vectors = false;
		// render_mode rt_force_opaque / rt_force_transparent of the shader itself, for shaders without an RT variant.
		bool rt_force_opaque = false;
		bool rt_force_transparent = false;
		bool hair_strands = false; // render_mode hair_strands: the path tracer may trace it as swept spheres.
		// render_mode rt_position_raster_only: the shader writes POSITION only when !IN_PATH_TRACER (strands expanded
		// to camera-facing ribbons in clip space), so its geometry is world geometry the path tracer traces.
		bool rt_position_raster_only = false;
		bool uses_discard = false;
		// render_mode rt_opacity_albedo: the cut-out is BaseMaterial3D's (texture_albedo.a * albedo.a at UV1 against
		// alpha_scissor_threshold) and anything else only cuts more, so opacity micromaps can be baked from those
		// uniforms. Opaque micro-triangles are exact only when the camera cut-out is the shader's only discard.
		bool rt_opacity_albedo = false;
		// render_mode rt_thin_caster: BACKLIGHT passes only a small part of the light (a grass blade, a leaf), so the path
		// tracer flags the uncut surface opaque and filters a share of the shadow rays through it.
		bool rt_thin_caster = false;
		// render_mode thin_shadow_caster: its pixels are marked for the screen-space sun shadows (ScreenSpaceShadows).
		bool thin_shadow_caster = false;
		// The only discards are BaseMaterial3D's camera cut-out, which never applies in shadow passes: shadows can
		// use the shared shadow material, the camera's depth prepass keeps the material's own shader.
		bool discard_only_camera_cutout = false;
		// Every discard sits in a page bake or the camera cut-out: none runs in a colour pass the cut cannot reach.
		bool discard_only_bake_or_cutout = false;
		// The shader has the camera cut-out (BaseMaterial3D camera_cutout, get_camera_cutout_functions_code()).
		bool has_camera_cutout = false;
		// The light water mirrors onto the surface (BaseMaterial3D water_light, get_water_light_shader_code()): the path
		// tracer runs the shader's own lines for it.
		bool has_water_light = false;
		bool uses_roughness = false;
		bool uses_normal = false;
		bool uses_tangent = false;
		bool writes_tangent = false;
		bool uses_particle_trails = false;
		bool uses_normal_map = false;
		bool uses_bent_normal_map = false;
		bool uses_msdf = false;
		bool uses_vertex_color = false;
		bool uses_instance_custom = false;
		bool wireframe = false;

		bool unshaded = false;
		bool shadows_disabled = false; // render_mode shadows_disabled: receives no shadows
		bool fog_disabled = false;
		DiffuseMode diffuse_mode = DIFFUSE_LAMBERT;
		SpecularMode specular_mode = SPECULAR_SCHLICK_GGX;
		bool uses_vertex = false;
		bool declares_displacement_max = false; // writes DISPLACEMENT and bounds it with a displacement_max uniform
		void _add_displacement_defines(Vector<String> &r_defines) const;
		bool uses_position = false;
		// A screen-space overlay: POSITION placed in clip space and not world geometry, so the path tracer leaves it
		// out of the TLAS and draws it over the traced frame.
		bool is_screen_overlay() const { return uses_position && !rt_position_raster_only; }
		bool uses_sss = false;
		bool uses_transmittance = false;
		bool uses_screen_texture = false;
		bool uses_bake_output = false; // writes BAKE_OUTPUT0..3 (scenario_bake_material's bake pass)
		bool uses_depth_texture = false;
		bool uses_normal_texture = false;
		bool uses_time = false;
		bool uses_previous_vertex = false;
		bool uses_vertex_time = false;
		bool uses_vertex_previous_frame = false; // vertex() tells last frame's call apart: it may move without TIME.
		bool uses_fragment_time = false;
		bool writes_modelview_or_projection = false;
		bool mesh_cull_safe = false; // Moves no vertex: the mesh shading path may cull its meshlets with their bounds.
		// Also: fragments keep the raster depth and the normal depth test, stencil off: meshlets behind the depth
		// prepass draw nothing in the colour pass, so its task stage may skip them.
		bool mesh_hiz_safe = false;
		// Moves vertices only in vertex(), in model space: a box its mesh declares for every pose (custom AABB) bounds
		// them, so a page draw may cull clusters by spheres grown by that reach (no normal cones: the normals move too).
		bool mesh_bound_cull_safe = false;
		bool mesh_bound_hiz_safe = false; // mesh_bound_cull_safe, and the depth conditions of mesh_hiz_safe.
		bool writes_depth = false;
		bool uses_world_coordinates = false;
		RenderingBillboard::Settings billboard;
		RTVertexCapture::ShaderTraits rt_capture;
		RSE::RTBlasUpdate rt_blas_update = RSE::RT_BLAS_UPDATE_AUTO;
		bool uses_screen_texture_mipmaps = false;
		bool uses_z_clip_scale = false;
		RSE::CullMode cull_mode = RSE::CULL_MODE_DISABLED;

		bool stencil_enabled = false;
		uint32_t stencil_flags = 0;
		StencilCompare stencil_compare = STENCIL_COMPARE_LESS;
		uint32_t stencil_reference = 0;

		uint64_t last_pass = 0;
		uint32_t index = 0;

		// RT Classification. Lazily allocated only when the shader has `#if defined(RT)` divergence.
		struct RTClassification {
			String code;
			DepthDraw depth_draw = DEPTH_DRAW_OPAQUE;
			DepthTest depth_test = DEPTH_TEST_ENABLED;
			int blend_mode = BLEND_MODE_MIX;
			int alpha_antialiasing_mode = ALPHA_ANTIALIASING_OFF;
			RSE::CullMode cull_mode = RSE::CULL_MODE_BACK;
			bool uses_alpha = false;
			bool uses_blend_alpha = false;
			bool uses_alpha_clip = false;
			bool uses_alpha_antialiasing = false;
			bool uses_depth_prepass_alpha = false;
			bool uses_screen_texture = false;
			bool uses_depth_texture = false;
			bool uses_normal_texture = false;
			bool force_opaque = false; // render_mode rt_force_opaque
			bool force_transparent = false; // render_mode rt_force_transparent
			bool unshaded = false; // render_mode unshaded in the RT variant
			bool fog_disabled = false; // render_mode fog_disabled in the RT variant
		};
		RTClassification *rt = nullptr;

		// The shader's instance_state() (docs/ideas/gpu-driven-plants.md), for instance_state_pass.
		RendererRD::InstanceStateRD::Program instance_state;

		// Visibility resolve (docs/ideas/visibility-buffer.md, phase 2): the same code compiled a second time with the
		// vertex function run inside the fragment stage (varyings as plain globals), into the resolve shader's versions.
		// Compiled on the first resolve draw of the material; not valid when it fails or its uniform layout differs.
		struct VisibilityResolve {
			bool tried = false;
			RID version;
			HashMap<uint64_t, RID> pipelines; // framebuffer format, separate specular and specialization -> pipeline
			struct Request { // A pipeline a worker thread makes.
				ShaderData *shader = nullptr;
				RD::FramebufferFormatID framebuffer_format = 0;
				int variant = 0; // VISIBILITY_RESOLVE_VARIANT_*
				ShaderSpecialization specialization = {};
				WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
				RID pipeline;
			};
			HashMap<uint64_t, Request *> requests;
			HashSet<uint64_t> ready; // RenderForwardClustered::_visibility_resolve_ready_key() of the elements whose pipelines are made
		} visibility_resolve;
		// p_wait false: no wait for its compile, which the first call starts on the worker threads; false until it is done.
		bool visibility_resolve_compile(bool p_wait = true);
		static void _visibility_resolve_request_task(void *p_request);
		RID _visibility_resolve_pipeline_create(RD::FramebufferFormatID p_framebuffer_format, int p_variant, const ShaderSpecialization &p_specialization) const;
		// An element of this ready key was drawn forward: has a worker make the pipeline its resolve needs, then lets it in (ready).
		void visibility_resolve_request(uint64_t p_ready_key, RD::FramebufferFormatID p_framebuffer_format, bool p_separate_specular, bool p_motion_vectors, const ShaderSpecialization &p_specialization);
		void _free_visibility_resolve();
		RID get_visibility_resolve_pipeline(RD::FramebufferFormatID p_framebuffer_format, bool p_separate_specular, bool p_motion_vectors, const ShaderSpecialization &p_specialization);
		// Has a worker make a pipeline; true once it has one, which may be null when it failed.
		bool _visibility_resolve_pipeline_request(uint64_t p_key, RD::FramebufferFormatID p_framebuffer_format, int p_variant, const ShaderSpecialization &p_specialization, RID &r_pipeline);
		// The same for get_visibility_resolve_normal_roughness_pipeline(): true when it is there to draw with.
		bool visibility_resolve_normal_roughness_request(RD::FramebufferFormatID p_framebuffer_format, const ShaderSpecialization &p_specialization);
		// The normal-roughness target alone: the prepass's outputs for the pixels the software rasterizer drew.
		RID get_visibility_resolve_normal_roughness_pipeline(RD::FramebufferFormatID p_framebuffer_format, const ShaderSpecialization &p_specialization);

		// The compute rasterizer (docs/ideas/software-raster.md, "Moving plants"): the same code compiled once more with
		// vertex() alone, into scene_compute_raster.glsl. The compile and its pipelines run on workers, from the first
		// draw that asks; the hardware draws the material until they are done, or for good when they fail.
		struct ComputeRasterKey {
			ShaderSpecialization specialization = {};
			bool visibility = false; // The camera's prepass: depth and name in 64 bits a pixel.
			uint32_t hash() const {
				return hash_fmix32(hash_murmur3_one_32(visibility, hash_murmur3_one_32(specialization.packed_1, hash_murmur3_one_32(specialization.packed_0))));
			}
		};
		struct ComputeRaster {
			Mutex mutex; // The version, between the workers that ask for its first pipelines.
			bool tried = false;
			RID version;
		} compute_raster;
		PipelineHashMapRD<ComputeRasterKey, ShaderData, void (ShaderData::*)(ComputeRasterKey)> compute_raster_pipelines;
		RID _compute_raster_compile(bool p_visibility);
		void _create_compute_raster_pipeline(ComputeRasterKey p_key);
		void _free_compute_raster();
		// Depth-only draws whose every covered pixel is written at the vertices' own depth.
		bool compute_raster_ok() const {
			return !uses_alpha && !uses_alpha_clip && !uses_alpha_antialiasing && !uses_depth_prepass_alpha && (!uses_discard || discard_only_camera_cutout) && !writes_depth && !uses_point_size && !uses_particle_trails && !wireframe && !uses_position && depth_draw != DEPTH_DRAW_DISABLED && depth_test == DEPTH_TEST_ENABLED;
		}

		enum RTBlendClass {
			RT_BLEND_OPAQUE,
			RT_BLEND_MIX,
			RT_BLEND_ACCUM,
			RT_BLEND_OIT,
		};

		_FORCE_INLINE_ bool uses_alpha_pass() const {
			bool has_read_screen_alpha = uses_screen_texture || uses_depth_texture || uses_normal_texture;
			bool has_base_alpha = (uses_alpha && (!uses_alpha_clip || uses_alpha_antialiasing)) || has_read_screen_alpha;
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

		// RT-side alpha-pass helpers; fall back to raster when no divergence.
		_FORCE_INLINE_ bool rt_uses_alpha_pass() const {
			if (!rt) {
				if (rt_force_opaque) {
					return false;
				}
				if (rt_force_transparent) {
					return true;
				}
				// Alpha to coverage is raster's MSAA edge on an alpha cut: the path tracer cuts at the
				// threshold in the any-hit (_rt_uses_alpha_scissor) and shades the rest as opaque.
				// Peeled as transparent, such leaves and needles lost their indirect light and
				// shaded black where the sun did not reach.
				const bool has_read_screen_alpha = uses_screen_texture || uses_depth_texture || uses_normal_texture;
				const bool has_alpha = (uses_alpha && !uses_alpha_clip) || has_read_screen_alpha || uses_blend_alpha;
				return has_alpha || depth_draw == DEPTH_DRAW_DISABLED || depth_test != DEPTH_TEST_ENABLED;
			}
			if (rt->force_opaque) {
				return false;
			}
			if (rt->force_transparent) {
				return true;
			}
			// Screen/depth reads are shimmed in RT; they do not force transparency.
			bool has_base_alpha = rt->uses_alpha && !rt->uses_alpha_clip; // Alpha to coverage: a cut, as above.
			bool has_blend_alpha = rt->uses_blend_alpha;
			bool has_alpha = has_base_alpha || has_blend_alpha;
			bool no_depth_draw = rt->depth_draw == DEPTH_DRAW_DISABLED;
			bool no_depth_test = rt->depth_test != DEPTH_TEST_ENABLED;
			return has_alpha || no_depth_draw || no_depth_test;
		}

		_FORCE_INLINE_ RTBlendClass rt_blend_class() const {
			if (!rt_uses_alpha_pass()) {
				return RT_BLEND_OPAQUE;
			}
			const int bm = rt ? rt->blend_mode : blend_mode;
			const DepthDraw rt_depth_draw = rt ? rt->depth_draw : depth_draw;
			// Depth-writing transparency must be visited in deterministic
			// front-to-back order so its nearest hit can stop traversal.
			if (rt_depth_draw == DEPTH_DRAW_ALWAYS) {
				return RT_BLEND_MIX;
			}
			switch (bm) {
				case BLEND_MODE_ADD:
				case BLEND_MODE_SUB:
					return RT_BLEND_ACCUM;
				case BLEND_MODE_OIT:
					return RT_BLEND_OIT;
				case BLEND_MODE_MUL: // Orders against Mix; peels as tinted transmittance.
				default: // MIX / PREMULT / A2C / depth-prepass.
					return RT_BLEND_MIX;
			}
		}

		_FORCE_INLINE_ bool rt_depth_draw_always() const {
			return (rt ? rt->depth_draw : depth_draw) == DEPTH_DRAW_ALWAYS;
		}

		_FORCE_INLINE_ bool rt_uses_depth_in_alpha_pass() const {
			if (!rt) {
				return uses_depth_in_alpha_pass();
			}
			bool no_depth_draw = rt->depth_draw == DEPTH_DRAW_DISABLED;
			bool no_depth_test = rt->depth_test != DEPTH_TEST_ENABLED;
			return (rt->uses_depth_prepass_alpha || rt->uses_alpha_antialiasing) && !(no_depth_draw || no_depth_test);
		}

		_FORCE_INLINE_ RSE::CullMode rt_cull_mode() const {
			return rt ? rt->cull_mode : cull_mode;
		}

		_FORCE_INLINE_ bool uses_shared_shadow_material() const {
			bool backface_culling = cull_mode == RSE::CULL_MODE_BACK;
			return !uses_particle_trails && !writes_modelview_or_projection && !uses_vertex && !uses_position && (!uses_discard || discard_only_camera_cutout) && !uses_depth_prepass_alpha && !uses_alpha_clip && !uses_alpha_antialiasing && backface_culling && !uses_point_size && !uses_world_coordinates && !billboard.is_camera_dependent() && !wireframe && !uses_z_clip_scale && !stencil_enabled;
		}

		// A material of the shared shadow material that the camera's own depth prepass still draws with its own shader:
		// one that writes DEPTH (the passes after the prepass test for exactly that depth), or a camera cut-out in reach.
		_FORCE_INLINE_ bool camera_depth_uses_own_shader(bool p_in_camera_cutout) const {
			return writes_depth || (discard_only_camera_cutout && p_in_camera_cutout);
		}

		virtual void set_code(const String &p_Code) override;
		virtual void set_code_rt(const String &p_code_rt) override;
		virtual bool requires_custom_rt_hit_group() const override;

		virtual bool is_animated() const override;
		virtual bool casts_shadows() const override;
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const override;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const override;
		uint16_t _get_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const;
		// The mesh shading variant for a pass, or 0 when there is none.
		static uint16_t get_mesh_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_pages = false);
		static ShaderGroup get_mesh_shader_group(uint16_t p_mesh_shader_version);
		static uint16_t _get_mesh_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags);
		RID _get_shader_variant(uint16_t p_shader_version) const;
		void _clear_vertex_input_mask_cache();
		RID get_shader_variant(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const;
		uint64_t get_vertex_input_mask(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader);
		RD::PolygonCullMode get_cull_mode_from_cull_variant(CullVariant p_cull_variant);
		bool is_valid() const;

		SelfList<ShaderData> shader_list_element;
		ShaderData();
		virtual ~ShaderData();
	};

	SelfList<ShaderData>::List shader_list;

	RendererRD::MaterialStorage::ShaderData *_create_shader_func();
	static RendererRD::MaterialStorage::ShaderData *_create_shader_funcs() {
		return static_cast<SceneShaderForwardClustered *>(singleton)->_create_shader_func();
	}

	struct MaterialData : public RendererRD::MaterialStorage::MaterialData {
		ShaderData *shader_data = nullptr;
		RID uniform_set;
		uint64_t last_pass = 0;
		uint32_t index = 0;
		RID next_pass;
		uint8_t priority;
		// The material's bound on its DISPLACEMENT in the mesh's units (its displacement_max uniform); -1: none declared.
		float displacement_max = -1.0f;
		virtual void set_render_priority(int p_priority);
		virtual void set_next_pass(RID p_pass);
		virtual bool update_parameters(const HashMap<StringName, Variant> &p_parameters, bool p_uniform_dirty, bool p_textures_dirty);
		// The material's uniforms and textures for the instance state pass (its set 3), made on first use.
		RID instance_state_uniform_set;
		// The same uniforms and textures for the visibility resolve version (stage visibility differs), made on first use.
		RID visibility_resolve_uniform_set;
		RID get_visibility_resolve_uniform_set();
		virtual ~MaterialData();
	};

	RendererRD::MaterialStorage::MaterialData *_create_material_func(ShaderData *p_shader);
	static RendererRD::MaterialStorage::MaterialData *_create_material_funcs(RendererRD::MaterialStorage::ShaderData *p_shader) {
		return static_cast<SceneShaderForwardClustered *>(singleton)->_create_material_func(static_cast<ShaderData *>(p_shader));
	}

	SceneForwardClusteredShaderRD shader;
	ShaderCompiler compiler;

	// Visibility resolve (docs/ideas/visibility-buffer.md, phase 2): a shader of its own from the same template with only
	// the resolve's variants (VISIBILITY_RESOLVE_VARIANT_*), so a material's resolve version compiles nothing else.
	enum {
		VISIBILITY_RESOLVE_VARIANT_COLOR,
		VISIBILITY_RESOLVE_VARIANT_SEPARATE_SPECULAR,
		VISIBILITY_RESOLVE_VARIANT_MOTION_VECTORS,
		VISIBILITY_RESOLVE_VARIANT_SEPARATE_SPECULAR_MOTION_VECTORS,
		VISIBILITY_RESOLVE_VARIANT_NORMAL_ROUGHNESS, // the software rasterizer's pixels' normal and roughness (prepass outputs)
		VISIBILITY_RESOLVE_VARIANT_MAX,
	};
	SceneForwardClusteredShaderRD visibility_resolve_shader;
	ShaderCompiler visibility_resolve_compiler;
	bool visibility_resolve_initialized = false;
	String visibility_resolve_defines;
	RID visibility_resolve_default_shader_rd; // the default material's resolve version: the render pass set's layout
	bool visibility_resolve_supported() const;

	// The compute rasterizer's versions (ShaderData::compute_raster).
	SceneComputeRasterShaderRD compute_raster_shader;
	ShaderCompiler compute_raster_compiler;
	bool compute_raster_initialized = false;
	bool compute_raster_supported = false;
	bool compute_raster_initialize(); // false: unsupported; call on the render thread.
	bool visibility_resolve_initialize(); // false: unsupported or failed; call on the render thread.

	RendererRD::InstanceStateRD instance_state_pass; // docs/ideas/gpu-driven-plants.md
	static RendererRD::InstanceStateRD::Material _instance_state_material(RID p_material);
	bool emulate_point_size = false;
	bool depth_prepass_enabled = false;

	RID default_shader;
	RID default_material;
	RID overdraw_material_shader;
	RID overdraw_material;
	RID debug_shadow_splits_material_shader;
	RID debug_shadow_splits_material;
	RID default_shader_rd;
	RID default_multiview_shader_rd; // Made on first use: get_default_shader_rd(true).
	RID default_shader_sdfgi_rd;

	RID default_vec4_xform_buffer;
	RID default_vec4_xform_uniform_set;
	RID default_material_feedback_buffer;
	// Bound by the depth pre-pass alone: depth variants never write the feedback, and a buffer shared with other passes
	// would order them after it in the frame graph (async-lighting.md).
	RID depth_prepass_material_feedback_buffer;

	RID shadow_sampler;

	RID default_material_uniform_set;
	ShaderData *default_material_shader_ptr = nullptr;

	RID overdraw_material_uniform_set;
	ShaderData *overdraw_material_shader_ptr = nullptr;

	RID debug_shadow_splits_material_uniform_set;
	ShaderData *debug_shadow_splits_material_shader_ptr = nullptr;

	ShaderSpecialization default_specialization = {};

	uint32_t pipeline_compilations[RSE::PIPELINE_SOURCE_MAX] = {};

	SceneShaderForwardClustered();
	~SceneShaderForwardClustered();

	void init(const String p_defines);
	void set_default_specialization(const ShaderSpecialization &p_specialization);
	void enable_multiview_shader_group();
	void enable_advanced_shader_group(bool p_needs_multiview = false);
	void enable_visibility_ids_shader_group();
	void enable_depth_visibility_ids_shader_group(bool p_motion);
	void enable_prepass_motion_shader_group();
	void enable_oit_shader_group(bool p_needs_multiview = false);
	// rendering/oit/extinction_revealage (restart): the revealage target sums optical depth -ln(1 - alpha) with
	// additive blending (R16F), resolved as exp(-sum), instead of multiplying (1 - alpha) into an R8 target.
	static bool oit_extinction_revealage();
	bool is_multiview_shader_group_enabled() const;
	// The default material's colour pass shader, a multiview variant for multiview passes (whose render pass set binds
	// texture arrays); the multiview one is made on first use, as the multiview group is enabled only for XR.
	RID get_default_shader_rd(bool p_is_multiview = false);
	bool is_advanced_shader_group_enabled(bool p_multiview) const;
	bool is_oit_shader_group_enabled() const;
	uint32_t get_pipeline_compilations(RSE::PipelineSource p_source);
};

} // namespace RendererSceneRenderImplementation
