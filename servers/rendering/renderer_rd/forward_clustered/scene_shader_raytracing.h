/**************************************************************************/
/*  scene_shader_raytracing.h                                             */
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

#include "core/object/worker_thread_pool.h"
#include "core/templates/hash_set.h"
#include "core/templates/local_vector.h"
#include "core/templates/safe_refcount.h"
#include "servers/rendering/renderer_rd/forward_clustered/render_raytracing_capture.h"
#include "servers/rendering/renderer_rd/pipeline_hash_map_rd.h"
#include "servers/rendering/renderer_rd/renderer_scene_render_rd.h" // IWYU pragma: keep
#include "servers/rendering/renderer_rd/shaders/raytracing/scene_raytracing_raygen.glsl.gen.h"
#include "servers/rendering/rendering_server.h"

namespace RendererSceneRenderImplementation {

class SceneShaderRaytracing {
private:
	static SceneShaderRaytracing *singleton;
	static Mutex singleton_mutex;

public:
	enum ShaderGroup {
		SHADER_GROUP_BASE, // Always compiled at the beginning.
		SHADER_GROUP_ADVANCED,
		SHADER_GROUP_MULTIVIEW,
		SHADER_GROUP_ADVANCED_MULTIVIEW,
	};

	enum ShaderVersion {
		SHADER_VERSION_OPAQUE, // Single simplified opaque pass
		SHADER_VERSION_MAX
	};

	enum ShaderColorPassFlags {
		SHADER_COLOR_PASS_FLAG_NONE = 0 // Simplified: no flags needed
	};

	enum PipelineVersion {
		PIPELINE_VERSION_OPAQUE, // Single simplified opaque pass
		PIPELINE_VERSION_MAX
	};

	enum PipelineColorPassFlags {
		PIPELINE_COLOR_PASS_FLAG_NONE = 0 // Simplified: no flags needed
	};

	// Raytracing specialization constant flags (must match shader RT_FLAG_* defines).
	// Bits 0-25:  Feature flags
	// Bits 26-27: Sample mode (RaytracingSampleMode)
	// Bits 28-31: Max bounce count (0 = direct lighting only)
	enum RaytracingFlags {
		RT_FLAG_NONE = 0,
		RT_FLAG_DEBUG_VIS_ENABLED = (1 << 0),
		RT_FLAG_DLSS_RR_ENABLED = (1 << 1),
		RT_FLAG_FOG_ENABLED = (1 << 2),
		RT_FLAG_SER_ENABLED = (1 << 3),
		RT_FLAG_RAY_QUERY_SHADOWS_ENABLED = (1 << 4),
		RT_FLAG_DEPTH_COMPOSITE_ENABLED = (1 << 5),
		RT_FLAG_TIMING_ENABLED = (1 << 6),
		RT_FLAG_VOLUMETRIC_FOG_ENABLED = (1 << 7),
		RT_FLAG_DECALS_ENABLED = (1 << 8), // rendering/pathtracing/max_decals > 0.
		// Off-by-default reuse passes: compiled out while off, so their per-pixel state is not kept live across traces.
		RT_FLAG_INDIRECT_REUSE_ENABLED = (1 << 9), // rendering/pathtracing/indirect_reuse.
		RT_FLAG_LIGHT_REUSE_ENABLED = (1 << 10), // rendering/pathtracing/light_reuse.
		// Scene-feature elision (rendering/pathtracing/scene_feature_elision): set while no material holds the
		// BaseMaterial3D feature, so its code folds out of the hit shaders. compute_scene_elision_flags().
		RT_FLAG_SCENE_NO_SNOW = (1 << 11), // Neither Snow (and snow_on_body) nor Glaze.
		// Not a material feature: no omni, spot or area light reaches the view and no surface is sampled as a light, lately
		// (RenderRaytracing::scene_elision_flags()). The hit shaders keep the directional lights and the sky.
		RT_FLAG_SCENE_NO_LOCAL_LIGHTS = (1 << 12),
		RT_FLAG_SCENE_NO_GROUND = (1 << 13), // Ground Deform (patch and terrain), with its sand grain glints.
		// Not a material feature: no blended surface was in view of the paths lately (RenderRaytracing::scene_elision_flags()).
		// Leaves the ray generation's walk through blended layers out, a quarter of its code, and the hits' part of it.
		RT_FLAG_SCENE_NO_BLENDED_LAYERS = (1 << 14),
		RT_FLAG_SCENE_NO_CANOPY_WET = (1 << 15), // wetness_canopy (a leaf's intercepted water and beads).
		RT_FLAG_SCENE_NO_MOVING_WET = (1 << 16), // A moving body's: wetness_moving (slipstream and wiper), wetness_body (its own water) and Mud (a vehicle's).
		RT_FLAG_SCENE_NO_HAIR = (1 << 17), // Neither BaseMaterial3D Hair (shader HAIR is not elided) nor subsurface scattering.
		RT_FLAG_SKY_NEE_ENABLED = (1 << 18), // rendering/pathtracing/sky_light_sampling (raytracing_sky_nee_inc.glsl).
		// Indirect light reuse's passes after the trace, in a variant of their own (render_forward_clustered_pt.cpp): the
		// trace's variant folds the passes and the hit shaders' replay out, so its raygen keeps only the trace's state.
		RT_FLAG_IR_PASSES = (1 << 19),
		// Not a material feature: no procedural or swept-sphere caster exists, so an inline shadow ray never needs the
		// pipeline fallback and the closest hit drops its traced shadow ray (rendering/pathtracing/shadow_fallback_elision).
		RT_FLAG_SCENE_NO_SHADOW_FALLBACK = (1 << 20),
		// rendering/pathtracing/indirect_reuse_enhanced, with indirect_reuse: the Enhanced rules and the hybrid shift are
		// compiled in only then (off, the trace's hit shader is about a sixth smaller).
		RT_FLAG_IR_ENHANCED = (1 << 24),
		// rendering/pathtracing/path_core 1 (docs/ideas/pt-core-occupancy.md, Form A): the path core's raygen variants, the
		// sample mode field picking camera/finish (0) or bounce (1) (path_camera_flags(), path_bounce_flags()). Ray
		// generation only (RT_HIT_STAGE_FLAGS_MASK), so they share the trace variant's hit groups; only raygens compile.
		RT_FLAG_PATH_CORE = (1 << 25),
		// The ray-traced GI tier's gather (docs/ideas/raster-selective-rt-tier.md): raygen traces one diffuse ray per
		// block from the raster G-buffer instead of a camera path (scene_raytracing_raygen.glsl, RT_HYBRID_GI).
		RT_FLAG_HYBRID_GI = (1 << 23),
		// Not material features: no simulated or dense gas volume was published lately (RTVolumes::seen_recently()), and
		// no material bounds a medium, water or caustics (RenderRaytracing::scene_elision_flags()). With subsurface
		// scattering they are the raygen's largest optional blocks (docs/ideas/pt-raygen-scene-elision.md).
		RT_FLAG_SCENE_NO_VOLUME = (1 << 21),
		RT_FLAG_SCENE_NO_MEDIA = (1 << 22),
		RT_FLAG_SCENE_ELISION_MASK = RT_FLAG_SCENE_NO_SNOW | RT_FLAG_SCENE_NO_LOCAL_LIGHTS | RT_FLAG_SCENE_NO_GROUND |
				RT_FLAG_SCENE_NO_BLENDED_LAYERS | RT_FLAG_SCENE_NO_CANOPY_WET | RT_FLAG_SCENE_NO_MOVING_WET | RT_FLAG_SCENE_NO_HAIR |
				RT_FLAG_SCENE_NO_SHADOW_FALLBACK | RT_FLAG_SCENE_NO_VOLUME | RT_FLAG_SCENE_NO_MEDIA,
		// No simulated gas was published lately (RTVolumes::simulated_seen_recently()): of the gas code only the dense boxes'
		// (waterfall mist) stays. It shares RT_FLAG_IR_ENHANCED's bit, which means nothing without indirect light reuse, so
		// it is a scene feature only in flags without RT_FLAG_INDIRECT_REUSE_ENABLED: take scene_elision_mask() of them.
		RT_FLAG_SCENE_NO_SIMULATED_GAS = RT_FLAG_IR_ENHANCED,
	};
	// The bits of p_rt_flags that leave a scene feature out.
	static constexpr uint32_t scene_elision_mask(uint32_t p_rt_flags) {
		return uint32_t(RT_FLAG_SCENE_ELISION_MASK) | ((p_rt_flags & RT_FLAG_INDIRECT_REUSE_ENABLED) ? 0u : uint32_t(RT_FLAG_SCENE_NO_SIMULATED_GAS));
	}

	// Sample count encoding (must match shader RT_SAMPLE_MODE_* defines).
	// Fixed modes are compile-time loop counts; DYNAMIC reads RT_PARAM_SAMPLE_COUNT.
	enum RaytracingSampleMode : uint32_t {
		RT_SAMPLE_MODE_1 = 0,
		RT_SAMPLE_MODE_2 = 1,
		RT_SAMPLE_MODE_4 = 2,
		RT_SAMPLE_MODE_DYNAMIC = 3,
	};

	constexpr static uint32_t RT_SAMPLE_MODE_SHIFT = 26;
	constexpr static uint32_t RT_SAMPLE_MODE_MASK = 0x3;

	constexpr static uint32_t RT_MAX_BOUNCES_SHIFT = 28;
	constexpr static uint32_t RT_MAX_BOUNCES_MASK = 0xF;
	// Upper bound exposed by Environment::pathtracing_max_bounces.
	constexpr static uint32_t RT_MAX_BOUNCES_LIMIT = 8;

	static_assert(RT_SAMPLE_MODE_SHIFT + 2 == RT_MAX_BOUNCES_SHIFT && RT_MAX_BOUNCES_SHIFT + 4 == 32, "Sample mode and bounces occupy the top 6 bits.");
	static_assert(RT_MAX_BOUNCES_LIMIT <= RT_MAX_BOUNCES_MASK, "Bounce limit must fit the bounce field.");
	static_assert(uint32_t(RT_FLAG_PATH_CORE) < (1u << RT_SAMPLE_MODE_SHIFT), "Feature flags must stay below the sample mode field; update when adding flags.");
	// The bits of rt_flags the hit stages (closest hit, any hit, intersection) are specialized on: all but the sample
	// mode, which only the ray generation shader reads (RT_GET_SAMPLE_MODE/COUNT in raytracing_common_inc.glsl). A
	// sample count change then leaves every hit group as it was, and only the ray generation shader compiles again.
	// RT_FLAG_PATH_CORE is raygen-only as well: the bounce variant shares the trace variant's hit groups. So is
	// RT_FLAG_DEPTH_COMPOSITE_ENABLED, which tells caustics_flags() from light_grid_flags().
	constexpr static uint32_t RT_HIT_STAGE_FLAGS_MASK = ~((RT_SAMPLE_MODE_MASK << RT_SAMPLE_MODE_SHIFT) | uint32_t(RT_FLAG_PATH_CORE) | uint32_t(RT_FLAG_DEPTH_COMPOSITE_ENABLED));

	// The reuse passes' variant of a traced variant p_rt_flags (render_forward_clustered_pt.cpp): sample mode cleared,
	// RT_FLAG_IR_PASSES set.
	static uint32_t ir_pass_flags(uint32_t p_rt_flags);
	// The path core's variants of a traced variant p_rt_flags (rendering/pathtracing/path_core 1): RT_FLAG_PATH_CORE set,
	// the sample mode field 0 for the camera and finish passes' raygen, 1 for the bounce passes'.
	static uint32_t path_camera_flags(uint32_t p_rt_flags);
	static uint32_t path_bounce_flags(uint32_t p_rt_flags);
	// rendering/pathtracing/path_core 2 (Form B, the wavefront): its raygen variant, sample mode field 2, for the bounce
	// passes' extend and resume dispatches (RT_PASS_PATH_EXTEND/RESUME); the camera and finish passes are path_core 1's.
	static uint32_t path_wavefront_flags(uint32_t p_rt_flags);
	static bool emissive_pool_enabled(); // rendering/pathtracing/emissive_light_pool
	// The transparents' light grid (rendering/pathtracing/transparent_lighting): its raygen variant, sample mode field 3,
	// for the passes that refresh it after the trace (RT_PASS_GRID_*), whichever path core traced.
	static uint32_t light_grid_flags(uint32_t p_rt_flags);
	// The caustics' photons (rendering/pathtracing/caustics_own_pass): their raygen variant, sample mode field 3 as the
	// light grid's plus the depth composite's bit, which the hit stages do not read. It runs before the trace.
	static uint32_t caustics_flags(uint32_t p_rt_flags);
	static bool caustics_own_pass(); // Read once: the trace's raygen is compiled without the photons then.
	// Whether a trace of p_rt_flags has photons to send in that variant.
	static bool caustics_pass_wanted(uint32_t p_rt_flags);
	// Whether the settings ask for it: on, and the transparents are rasterised (with traced transparency nothing reads it).
	static bool light_grid_wanted();
	// The wavefront's shade kernels (scene_raytracing_raygen.glsl #[closest_hit] under RT_STAGE_SHADE): each hit group's
	// closest hit compiled as a compute shader, with the specialization constants of its camera and its bounce hit
	// group in p_wf_flags' pipeline. Built on a worker for the hit groups that pipeline holds, again when it changes.
	// True once every one of them has both kernels; until then the bounce passes run as path_core 1's.
	bool request_wavefront_kernels(uint32_t p_wf_flags);
	// Kernel of sort key p_key (hit group slot * 2 + bounce hit group), and the shader its uniform sets are made for;
	// RID() for a slot the pipeline has no hit group in. Valid after request_wavefront_kernels() returned true.
	RID get_wavefront_kernel(uint32_t p_wf_flags, uint32_t p_key) const;
	RID get_wavefront_kernel_shader(uint32_t p_wf_flags, uint32_t p_slot) const;
	uint32_t get_wavefront_kernel_slots(uint32_t p_wf_flags) const;

	// RT pipeline limits (must match GLSL payload/hit attribute struct sizes).
	// 1: primary/bounce from raygen
	// 2: shadow ray from closest_hit (NEE), unless it is a ray query (_recursion_depth())
	constexpr static uint32_t RT_MAX_RECURSION_DEPTH = 2;

	// Size of the float params buffer, injected into the RT shaders as RT_PARAM_COUNT.
	static constexpr int RT_PARAM_COUNT = 136;
	static_assert(RT_PARAM_COUNT % 4 == 0, "rt_params is a std140 vec4 array.");

	// Pathtracing parameter indices for the params buffer.
	// Must match RT_PARAM_* defines in raytracing_inc.glsl.
	static constexpr int RT_PARAM_VIS_MODE = 0;
	static constexpr int RT_DEBUG_TIMING_HEATMAP = RS::PT_DEBUG_TIMING_HEATMAP;
	static constexpr int RT_DEBUG_DYNAMIC_GEOMETRY = RS::PT_DEBUG_DYNAMIC_GEOMETRY;
	static constexpr int RT_PARAM_SAMPLE_COUNT = 1;
	static constexpr int RT_PARAM_MAX_BOUNCES = 2;
	static constexpr int RT_PARAM_DENOISER = 3;
	static constexpr int RT_PARAM_MAX_TRANSPARENCY_LAYERS = 4;
	static constexpr int RT_PARAM_TRANSPARENCY_MAX_BOUNCE = 5;
	static constexpr int RT_PARAM_TRANSPARENT_COUNT = 6;
	static constexpr int RT_PARAM_TRANSPARENCY_INDIRECT_RANGE = 7;
	static constexpr int RT_PARAM_TRANSPARENCY_INDIRECT_FADE = 8;
	static constexpr int RT_PARAM_SKY_SCREEN_ENABLED = 9;
	static constexpr int RT_PARAM_VOLUMETRIC_FOG_INV_LENGTH = 10; // 0 = volumetric fog disabled.
	static constexpr int RT_PARAM_VOLUMETRIC_FOG_DETAIL_SPREAD = 11;
	static constexpr int RT_PARAM_VOLUMETRIC_FOG_SKY_AFFECT = 12;
	static constexpr int RT_PARAM_FOG_USE_LEGACY_BLENDING = 13;
	static constexpr int RT_PARAM_LIGHT_COUNT = 14;
	static constexpr int RT_PARAM_FRAME_INDEX = 15;
	static constexpr int RT_PARAM_DECAL_COUNT = 16;
	static constexpr int RT_PARAM_DECAL_MODE = 17; // RTDecalMode.
	static constexpr int RT_PARAM_TRANSPARENCY_DOMINANT_LAYER_ALPHA = 18; // 0 = transparent layers never own depth/velocity.
	static constexpr int RT_PARAM_MAX_TRANSPARENCY_LAYERS_REFLECTION = 19;
	static constexpr int RT_PARAM_MAX_TRANSPARENCY_LAYERS_INDIRECT = 20;
	static constexpr int RT_PARAM_SELF_SHADOW_MASK = 21; // RTShadowGroupTable::self_shadow_bit | tiny_bit << 8.
	static constexpr int RT_PARAM_VOLUMETRIC_FOG_SAMPLING = 22; // RSE::EnvironmentVolumetricFogSampling.
	static constexpr int RT_PARAM_MATERIAL_FEATURES = 23; // RT_MATERIAL_FEATURE_* bits of the traced material features.
	static constexpr uint32_t RT_MATERIAL_FEATURE_CLEARCOAT = 1; // rendering/pathtracing/clearcoat.
	static constexpr uint32_t RT_MATERIAL_FEATURE_BACK_LIGHTING = 2; // rendering/pathtracing/back_lighting.
	static constexpr uint32_t RT_MATERIAL_FEATURE_TRANSMISSION = 4; // rendering/pathtracing/transmission.
	static constexpr uint32_t RT_MATERIAL_FEATURE_REFRACTION = 8; // rendering/pathtracing/refraction.
	static constexpr uint32_t RT_MATERIAL_FEATURE_SUBSURFACE = 16; // rendering/pathtracing/subsurface_scattering.
	static constexpr uint32_t RT_MATERIAL_FEATURE_HAIR = 32; // rendering/pathtracing/hair.
	// Not a setting: some traced material can bound a medium (RenderRaytracing::_materials_bound_media()). Without one, the
	// camera medium probe and the caustic photons are skipped; they could find nothing.
	static constexpr uint32_t RT_MATERIAL_FEATURE_MEDIA = 64;
	static constexpr uint32_t RT_MATERIAL_FEATURE_SER_HINTS = 128; // rendering/pathtracing/ser_coherence_hints: material bits for reordering.
	// rendering/pathtracing/bounce_hit_groups: rays past the camera's hit take each material's bounce hit group.
	static constexpr uint32_t RT_MATERIAL_FEATURE_BOUNCE_HIT_GROUPS = 256;
	// rendering/pathtracing/bounce_light_selection: past a diffuse bounce, one shadow ray for the lights' and the sky's samples.
	static constexpr uint32_t RT_MATERIAL_FEATURE_BOUNCE_LIGHT_SELECTION = 512;
	// rendering/pathtracing/ser_termination_hint: the reordering's hint also says whether the hit will likely end in the radiance cache.
	static constexpr uint32_t RT_MATERIAL_FEATURE_SER_TERMINATION_HINT = 1024;
	// rendering/pathtracing/specular_filtering: specular lobes widened by the normals a sample's footprint covers.
	static constexpr uint32_t RT_MATERIAL_FEATURE_SPECULAR_FILTERING = 2048;
	// rendering/pathtracing/opacity_micromap_2state_sky_visibility: the sky's visibility ray reads the micromaps as the
	// bounce ray it stands in for does (two-state, RT_SKY_VISIBILITY_RAY_FLAGS). Only where RT_OMM_2STATE_INDIRECT is on.
	static constexpr uint32_t RT_MATERIAL_FEATURE_SKY_VISIBILITY_2STATE = 4096;
	// rendering/pathtracing/cheap_camera_hits: camera hits take the cheap hit groups first.
	static constexpr uint32_t RT_MATERIAL_FEATURE_CHEAP_CAMERA_HITS = 8192;
	// rendering/pathtracing/diffuse_hit_groups: rays past a diffuse scatter take the diffuse hit groups.
	static constexpr uint32_t RT_MATERIAL_FEATURE_DIFFUSE_HIT_GROUPS = 16384;
	static constexpr uint32_t RT_MATERIAL_FEATURE_SKY_RAY_BY_SHARE = 32768; // rendering/pathtracing/sky_ray_by_share.
	// rendering/pathtracing/ser_thin_shadow_hint: the reordering's hint also says whether the hit's shadow rays filter
	// through thin casters. Only while a material of that kind is in use.
	static constexpr uint32_t RT_MATERIAL_FEATURE_SER_THIN_SHADOW_HINT = 65536;
	// rendering/pathtracing/thin_shadow_share_by_throughput: after a bounce fewer shadow rays filter through thin casters.
	static constexpr uint32_t RT_MATERIAL_FEATURE_THIN_LIGHT_BY_MATERIAL = 262144; // rendering/pathtracing/thin_shadow_light_by_material.
	static constexpr uint32_t RT_MATERIAL_FEATURE_THIN_LIGHT_COVERED = 1048576; // Not a setting: fire, mud or snow may lie on herbs, so their shader tells their light.
	static constexpr uint32_t RT_MATERIAL_FEATURE_HAZE_RAY_BY_SHARE = 2097152; // rendering/pathtracing/haze_ray_by_share.
	static constexpr uint32_t RT_MATERIAL_FEATURE_THIN_SHARE_BY_THROUGHPUT = 131072;
	// rendering/pathtracing/radiance_cache_before_hit: with shader execution reordering, raygen ends bounces in the radiance
	// cache before their hit program starts.
	static constexpr uint32_t RT_MATERIAL_FEATURE_CACHE_BEFORE_HIT = 524288;
	// Hit SBT layout: four records a hit group slot, the camera's hit group, the bounce one, the cheap one and the diffuse
	// one, chosen by traceRayEXT's sbtRecordOffset. sbtRecordStride is four too, so geometry g of a BLAS takes the g-th
	// slot after its TLAS instance's (rt_sbt_record()): the first RT_SBT_DEFAULT_RUN are all slot 0, for the usual mesh of
	// several surfaces; then each other slot once, for a BLAS of one geometry; then the runs of get_sbt_run(), for the
	// rest. Must match raytracing_inc.glsl.
	// Eight with rendering/pathtracing/shared_hit_lighting, set once by init(): the same four again, whose closest hit is
	// the material step alone (RT_HIT_STEP), and one last slot, RT_SBT_LIGHT_SLOT, that holds the one lighting step.
	static constexpr uint32_t RT_SBT_RAY_TYPES_WHOLE = 4;
	static inline uint32_t rt_sbt_ray_types = RT_SBT_RAY_TYPES_WHOLE;
	static constexpr uint32_t RT_SBT_DEFAULT_RUN = 64;
	static constexpr uint32_t RT_SBT_SLOTS = 4096;
	static constexpr uint32_t RT_SBT_RUN_SLOTS = 4096;
	static constexpr uint32_t RT_SBT_LIGHT_SLOT = RT_SBT_DEFAULT_RUN - 1 + RT_SBT_SLOTS + RT_SBT_RUN_SLOTS; // In table order, not a hit group slot.
	static bool rt_shared_hit_lighting() { return rt_sbt_ray_types > RT_SBT_RAY_TYPES_WHOLE; }
	static uint32_t rt_sbt_records() { return (RT_SBT_LIGHT_SLOT + (rt_shared_hit_lighting() ? 1 : 0)) * rt_sbt_ray_types; }
	// The first record of a slot, or of what get_sbt_run() returned, and back.
	static uint32_t rt_sbt_record(uint32_t p_slot) { return (p_slot == 0 ? 0 : p_slot + RT_SBT_DEFAULT_RUN - 1) * rt_sbt_ray_types; }
	static uint32_t rt_sbt_slot(uint32_t p_record) { return p_record < RT_SBT_DEFAULT_RUN * rt_sbt_ray_types ? 0 : p_record / rt_sbt_ray_types - RT_SBT_DEFAULT_RUN + 1; }
	static constexpr uint32_t RT_SBT_RAY_TYPE_BOUNCE = 1;
	static constexpr uint32_t RT_SBT_RAY_TYPE_CHEAP = 2;
	static constexpr uint32_t RT_SBT_RAY_TYPE_DIFFUSE = 3;
	// Specialization constant RT_BOUNCE_HIT_GROUP (raytracing_common_inc.glsl): true in the bounce hit groups.
	static constexpr uint32_t RT_BOUNCE_HIT_GROUP_CONSTANT_ID = 1;
	// RT_CHEAP_HIT_GROUP (raytracing_inc.glsl): true in the cheap hit groups.
	static constexpr uint32_t RT_CHEAP_HIT_GROUP_CONSTANT_ID = 2;
	// RT_DIFFUSE_HIT_GROUP (raytracing_inc.glsl): true in the diffuse hit groups, with RT_BOUNCE_HIT_GROUP.
	static constexpr uint32_t RT_DIFFUSE_HIT_GROUP_CONSTANT_ID = 3;
	// RT_HIT_STEP (raytracing_inc.glsl, rendering/pathtracing/shared_hit_lighting): 0 the whole hit, 1 its material, 2 its lighting.
	static constexpr uint32_t RT_HIT_STEP_CONSTANT_ID = 4;
	// Which path vertices receive decals (rendering/pathtracing/decals). Must match RT_DECAL_MODE_* in GLSL.
	enum RTDecalMode {
		RT_DECAL_MODE_ALL_HITS = 0,
		RT_DECAL_MODE_SKIP_AFTER_DIFFUSE = 1,
		RT_DECAL_MODE_SINGULAR_ONLY = 2,
	};
	static inline RaytracingSampleMode rt_sample_mode_from_count(uint32_t p_sample_count) {
		switch (p_sample_count) {
			case 0:
			case 1:
				return RT_SAMPLE_MODE_1;
			case 2:
				return RT_SAMPLE_MODE_2;
			case 4:
				return RT_SAMPLE_MODE_4;
			default:
				return RT_SAMPLE_MODE_DYNAMIC;
		}
	}
	// The raster transparent pass's traced light cache (max_transparency_layers 0).
	static constexpr int RT_PARAM_PLIGHT_NEAR = 25;
	static constexpr int RT_PARAM_PLIGHT_FAR = 26;
	static constexpr int RT_PARAM_PLIGHT_STATE = 27;
	static constexpr int RT_PARAM_PLIGHT_BOUNCE = 28;
	static constexpr int RT_PARAM_PLIGHT_TILE = 29;
	static constexpr int RT_PARAM_LIGHT_VISIBILITY = 30; // 1: light selection reads and feeds the light visibility memory (binding 44).
	static constexpr int RT_PARAM_RADIANCE_CACHE = 31; // 1: bounce paths read and train the radiance cache, 2: at every bounce (radiance_cache_every_bounce), plus radiance_cache_fine_levels (binding 45).
	// Background for camera rays that miss when the environment shows a color, not a sky (linear, energy applied).
	static constexpr int RT_PARAM_BG_COLOR_R = 32;
	static constexpr int RT_PARAM_BG_COLOR_G = 33;
	static constexpr int RT_PARAM_BG_COLOR_B = 34;
	static constexpr int RT_PARAM_BG_COLOR_ENABLED = 35;
	// Water caustics for the first directional light (binding 46, raytracing_caustics_inc.glsl).
	static constexpr int RT_PARAM_CAUSTICS_STATE = 36; // 0 off, else 1 + the slot written + 4 when last frame's is valid.
	static constexpr int RT_PARAM_CAUSTICS_SIZE = 37; // the square's width, metres
	static constexpr int RT_PARAM_SSS_SCALE = 38; // subsurface scattering radius at strength 1, metres
	// BaseMaterial3D Wetness: WeatherMap3D's state map (bindless index) and its world XZ rect.
	static constexpr int RT_PARAM_WETNESS_MAP = 39;
	static constexpr int RT_PARAM_WETNESS_RECT_X = 40;
	static constexpr int RT_PARAM_WETNESS_RECT_Y = 41;
	static constexpr int RT_PARAM_WETNESS_RECT_W = 42; // 0 = no weather map
	static constexpr int RT_PARAM_WETNESS_RECT_H = 43;
	// Light reuse across pixels and frames (binding 51, ReSTIR DI): 0 off, else 1 + the slot written + 2 when last frame's is valid.
	static constexpr int RT_PARAM_LIGHT_REUSE = 44;
	// SnowCover3D snow map for BaseMaterial3D Snow: bindless index and world XZ rect (width 0 = none).
	static constexpr int RT_PARAM_SNOW_MAP = 45;
	static constexpr int RT_PARAM_SNOW_RECT_X = 46;
	static constexpr int RT_PARAM_SNOW_RECT_Y = 47;
	static constexpr int RT_PARAM_SNOW_RECT_W = 48;
	static constexpr int RT_PARAM_SNOW_RECT_H = 49;
	// Its world tier (the coarse pack over the whole terrain): bindless index and rect (width 0 = none).
	static constexpr int RT_PARAM_SNOW_WORLD_MAP = 50;
	static constexpr int RT_PARAM_SNOW_WORLD_RECT_X = 51;
	static constexpr int RT_PARAM_SNOW_WORLD_RECT_Y = 52;
	static constexpr int RT_PARAM_SNOW_WORLD_RECT_W = 53;
	static constexpr int RT_PARAM_SNOW_WORLD_RECT_H = 54;
	// The near square's catch map (snow_catch_map, the snow map's rect): bindless index, 0 = none.
	static constexpr int RT_PARAM_SNOW_CATCH_MAP = 55;
	// Indirect light reuse (binding 52, ReSTIR GI): 0 off, else 1 + the slot written + 2 when last frame's is valid.
	static constexpr int RT_PARAM_INDIRECT_REUSE = 56;
	static constexpr int RT_PARAM_TRANSMISSION_BOUNCES = 58; // Extra segments for smooth transmission past the first, outside max bounces (rendering/pathtracing/transmission_bounces).
	static constexpr int RT_PARAM_SNOW_EXACT_GLINTS = 57; // 1: every snow grain is a facet, per ray (docs/ideas/snow.md, follow-up 5).
	// GroundSurface3D's deform map (ground_deform_map: dent, rim, albedo and roughness factors) for its
	// BaseMaterial3D patch: bindless index (0 = none) and the field's world XZ origin and size.
	static constexpr int RT_PARAM_GROUND_DEFORM_MAP = 60;
	static constexpr int RT_PARAM_GROUND_DEFORM_X = 61;
	static constexpr int RT_PARAM_GROUND_DEFORM_Z = 62;
	static constexpr int RT_PARAM_GROUND_DEFORM_SIZE = 63;
	// WeatherMap3D contact wetness (wet where water has been, weather_contact_map): bindless index
	// (0 = none), the square's world XZ origin and its side.
	static constexpr int RT_PARAM_CONTACT_WET_MAP = 64;
	static constexpr int RT_PARAM_CONTACT_WET_X = 65;
	static constexpr int RT_PARAM_CONTACT_WET_Z = 66;
	static constexpr int RT_PARAM_CONTACT_WET_SIZE = 67;
	// GroundSurface3D's ripple map (window, sand share over the patch, a row of numbers) for the far ripples.
	static constexpr int RT_PARAM_GROUND_RIPPLE_MAP = 68;
	// GroundSurface3D's pore water map (wetness, sheen; its last row the rect) for the wet sand look.
	static constexpr int RT_PARAM_GROUND_WET_MAP = 69;
	// GroundSurface3D's finer near field (docs/ideas/mud.md, stage 0): bindless index (0 = none), its world XZ
	// origin and size; used inside its square, faded into the main field over its outer half metre.
	static constexpr int RT_PARAM_GROUND_NEAR_MAP = 70;
	static constexpr int RT_PARAM_GROUND_NEAR_X = 71;
	static constexpr int RT_PARAM_GROUND_NEAR_Z = 72;
	static constexpr int RT_PARAM_GROUND_NEAR_SIZE = 73;
	static constexpr int RT_PARAM_VEHICLE_MUD_SPLATS = 74;
	// WeatherMap3D's precipitation phase (weather_precip_phase): air temperature at the reference ground (C), its
	// lapse (K/m), relative humidity, the reference ground height (m). The raindrop rings' rain share.
	static constexpr int RT_PARAM_PRECIP_TEMPERATURE = 75;
	static constexpr int RT_PARAM_PRECIP_LAPSE = 76;
	static constexpr int RT_PARAM_PRECIP_HUMIDITY = 77;
	static constexpr int RT_PARAM_PRECIP_GROUND = 78;
	static constexpr int RT_PARAM_RAIN_MAP = 79;
	static constexpr int RT_PARAM_HAZE_SIGMA = 80; // WeatherMap3D aerosol haze as a traced medium: extinction (1/m) at the base, 0 = none
	static constexpr int RT_PARAM_HAZE_ALBEDO = 81;
	static constexpr int RT_PARAM_HAZE_HEIGHT = 82; // scale height (m)
	static constexpr int RT_PARAM_HAZE_BASE = 83; // base height, relative to rt_origin
	static constexpr int RT_PARAM_HAZE_REACH = 84; // how far rays that reach the sky carry it (the sky's own aerosol starts there)
	// WeatherMap3D's warm layer aloft (weather_warm_nose): its peak (C, 1 or less none) and base (m above the ground),
	// for the rain share under freezing rain.
	static constexpr int RT_PARAM_PRECIP_NOSE = 85;
	static constexpr int RT_PARAM_PRECIP_NOSE_BASE = 86;
	// WeatherMap3D's 10 m wind (weather_wind_map) over the wetness rect, for the rain a face catches. 0 = none.
	static constexpr int RT_PARAM_WIND_MAP = 89;
	// rendering/pathtracing/opacity_micromap_2state_shadow_footprint: the pixel footprint (m) from which light shadow
	// rays read the opacity micromaps in their two-state form (rt_shadow_omm_flags(); 0 = off).
	static constexpr int RT_PARAM_OMM_SHADOW_FOOTPRINT = 90;
	// The camera cut-out round the player (camera_cutout, camera_cutout_floor): target (world), radius (m, 0 none), floor.
	static constexpr int RT_PARAM_CUTOUT_X = 92;
	static constexpr int RT_PARAM_CUTOUT_Y = 93;
	static constexpr int RT_PARAM_CUTOUT_Z = 94;
	static constexpr int RT_PARAM_CUTOUT_RADIUS = 95;
	static constexpr int RT_PARAM_CUTOUT_FLOOR = 96;
	// WeatherMap3D's cloud sky map (weather_cloud_sky_map, weather_cloud_sky_rect): a bounce's sky through the clouds.
	// 0 = none. Its corner (world x, z); it spans RT_CLOUD_SKY_EXTENT (raytracing_inc.glsl).
	static constexpr int RT_PARAM_CLOUD_SKY_MAP = 97;
	static constexpr int RT_PARAM_CLOUD_SKY_X = 98;
	static constexpr int RT_PARAM_CLOUD_SKY_Z = 99;
	// The mud scan for the plain-material ground patch (ground_mud_albedo, _normal, _roughness, _height: bindless
	// indices, 0 none; ground_mud_params x, y: 1 / tile, normal strength). 107 free.
	static constexpr int RT_PARAM_GROUND_MUD_ALBEDO = 100;
	static constexpr int RT_PARAM_GROUND_MUD_NORMAL = 101;
	static constexpr int RT_PARAM_GROUND_MUD_ROUGHNESS = 102;
	static constexpr int RT_PARAM_GROUND_MUD_HEIGHT = 103;
	static constexpr int RT_PARAM_GROUND_MUD_SCALE = 104;
	static constexpr int RT_PARAM_GROUND_MUD_NORMAL_STRENGTH = 105;
	static constexpr int RT_PARAM_GROUND_MUD_ROUGHNESS_MEAN = 106;
	static constexpr int RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL = 107; // 1: a bounce the cache ends skips the material (raytracing_radiance_cache_inc.glsl).
	// The sand scans for the plain-material ground patch's sand (TerrainMaterial3D's sand layer and beach overlay;
	// material.cpp ground_sand_detail()): bindless indices (0 none), 1 / tile, normal strength, roughness mean each,
	// then the beach band (sea level, beach height), then the sand and beach scans' height maps (bindless
	// indices, 0 none; sand puddles and drying).
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_ALBEDO = 108;
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_NORMAL = 109;
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_ROUGHNESS = 110;
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_SCALE = 111;
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_NORMAL_STRENGTH = 112;
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_ROUGHNESS_MEAN = 113;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_ALBEDO = 114;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_NORMAL = 115;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_ROUGHNESS = 116;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_SCALE = 117;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_NORMAL_STRENGTH = 118;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_ROUGHNESS_MEAN = 119;
	static constexpr int RT_PARAM_GROUND_BEACH_SEA_LEVEL = 120;
	static constexpr int RT_PARAM_GROUND_BEACH_HEIGHT = 121;
	static constexpr int RT_PARAM_GROUND_SAND_SCAN_HEIGHT = 122;
	static constexpr int RT_PARAM_GROUND_BEACH_SCAN_HEIGHT = 123;
	// rendering/pathtracing/thin_shadow_ray_share: the share of the light shadow rays that filter through thin casters,
	// which carry the opaque geometry flag (0 = off).
	static constexpr int RT_PARAM_THIN_SHADOW_SHARE = 124;
	// The render buffers' sampler mipmap bias (bindings 16-27): what the hit shaders' texture reads add to their level.
	static constexpr int RT_PARAM_TEXTURE_MIPMAP_BIAS = 125;
	// rendering/pathtracing/curved_mirror_motion: Ray Reconstruction's specular motion and primary surface replacement
	// follow the mirror's curvature (raytracing_closest_hit_common_inc.glsl, rt_hit_curvature()).
	static constexpr int RT_PARAM_DLSS_RR_CURVED_MIRRORS = 126;
	// rendering/pathtracing/shadow_transmittance_roulette: the light a shadow ray carries through back-lit, glass and
	// blended casters, below which Russian roulette decides whether it goes on (0 = off: filtered down to 1e-3).
	static constexpr int RT_PARAM_SHADOW_ROULETTE = 127;
	// rendering/pathtracing/bounce_ray_rate: the share of the samples that light what their first bounce hits, in
	// steps of 1/64 (1 = all of them, 0 is never written).
	static constexpr int RT_PARAM_BOUNCE_RATE = 128;
	// rendering/pathtracing/sun_clearance_map (RTSunClearance): the map's bindless index (0 = none), the sun's slope
	// (x, z), the map's corner (x, z) under it, 1 / the cell size and the height above which the whole scene is clear.
	static constexpr int RT_PARAM_SUN_CLEARANCE_MAP = 129;
	static constexpr int RT_PARAM_SUN_CLEARANCE_SLOPE_X = 130;
	static constexpr int RT_PARAM_SUN_CLEARANCE_SLOPE_Z = 131;
	static constexpr int RT_PARAM_SUN_CLEARANCE_CORNER_X = 132;
	static constexpr int RT_PARAM_SUN_CLEARANCE_CORNER_Z = 133;
	static constexpr int RT_PARAM_SUN_CLEARANCE_INV_CELL = 134;
	static constexpr int RT_PARAM_SUN_CLEARANCE_TOP = 135;
	// With no weather map, the rain RainFall3D falls (weather_rain_fallback.x, mm/h liquid): the rings' rain then.
	static constexpr int RT_PARAM_RAIN_FALLBACK = 87;
	// Footsteps and splashes in the ground's standing water (water_impacts, water_impact_info): the impacts' texture
	// and their count, packed as (bindless index + 1) * 32 + count; 0 none.
	static constexpr int RT_PARAM_WATER_IMPACTS = 88;

	static inline uint32_t rt_flags_pack(uint32_t p_flags, uint32_t p_sample_count, uint32_t p_max_bounces) {
		uint32_t result = p_flags;
		result |= uint32_t(rt_sample_mode_from_count(p_sample_count)) << RT_SAMPLE_MODE_SHIFT;
		result |= MIN(p_max_bounces, RT_MAX_BOUNCES_LIMIT) << RT_MAX_BOUNCES_SHIFT;
		return result;
	}

	// Build the full packed rt_flags from pathtracing environment settings.
	// `p_environment` may be invalid (RT active with no pathtracing environment).
	static uint32_t compute_rt_flags(RID p_environment, bool p_fog_enabled, bool p_volumetric_fog_enabled);
	// RT_FLAG_SCENE_NO_* for the BaseMaterial3D features no material holds; 0 with scene_feature_elision off.
	static uint32_t compute_scene_elision_flags(bool p_indirect_reuse);
	// Whether no caster needs the traced shadow ray behind the inline ones.
	static bool _shadow_fallback_unused();
	// Procedural (intersection shader) instances alive, for RT_FLAG_SCENE_NO_SHADOW_FALLBACK.
	static inline SafeNumeric<uint32_t> procedural_instance_count{ 0u };
	// Custom materials traced last frame whose shadow runs their own any-hit (RenderRaytracing::_refresh_custom_shader_slots),
	// for rendering/pathtracing/inline_shadow_rays_auto. Unknown (UINT32_MAX) until the first traced frames, and while none
	// has been seen for fewer than 30 refreshes in a row.
	static inline SafeNumeric<uint32_t> shadow_callable_materials{ UINT32_MAX };

	static bool is_debug_vis_mode(int p_debug_mode) { return p_debug_mode != 0 && p_debug_mode != RT_DEBUG_TIMING_HEATMAP; }
	static RSE::PathtracingDenoiser get_effective_denoiser(RID p_environment);

	static RTVertexCapture::VertexDependencies compute_vertex_capture_dependencies(const String &p_code);

	static inline bool is_material_buffer_uniform(const ShaderLanguage::ShaderNode::Uniform &p_uniform, const Vector<uint32_t> &p_uniform_offsets) {
		return !ShaderLanguage::is_sampler_type(p_uniform.type) && p_uniform.scope != ShaderLanguage::ShaderNode::Uniform::SCOPE_INSTANCE &&
				p_uniform.order >= 0 && p_uniform.order < (int)p_uniform_offsets.size();
	}

	static inline uint32_t material_buffer_uniform_size(const ShaderLanguage::ShaderNode::Uniform &p_uniform) {
		if (p_uniform.scope == ShaderLanguage::ShaderNode::Uniform::SCOPE_GLOBAL) {
			return ShaderLanguage::get_datatype_size(ShaderLanguage::TYPE_UINT);
		}
		const uint32_t size = ShaderLanguage::get_datatype_size(p_uniform.type);
		if (p_uniform.array_size <= 0) {
			return size;
		}
		const uint32_t array_bytes = size * p_uniform.array_size;
		const uint32_t granule = 16 * p_uniform.array_size;
		return (array_bytes + granule - 1) / granule * granule;
	}

	struct ShaderSpecialization {
		union {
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

			uint32_t packed_0;
		};

		union {
			struct {
				uint32_t multimesh : 1;
				uint32_t multimesh_format_2d : 1;
				uint32_t multimesh_has_color : 1;
				uint32_t multimesh_has_custom_data : 1;
			};

			uint32_t packed_1;
		};

		uint32_t packed_2;
	};

	struct UbershaderConstants {
		union {
			struct {
				uint32_t cull_mode : 2;
			};

			uint32_t packed_0;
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
			DEPTH_TEST_ENABLED
		};

		enum Cull {
			CULL_DISABLED,
			CULL_FRONT,
			CULL_BACK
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

		struct PipelineKey {
			RD::VertexFormatID vertex_format_id = 0;
			RD::FramebufferFormatID framebuffer_format_id = 0;
			RD::PolygonCullMode cull_mode = RD::POLYGON_CULL_MAX;
			RSE::PrimitiveType primitive_type = RSE::PRIMITIVE_MAX;
			PipelineVersion version = PipelineVersion::PIPELINE_VERSION_MAX;
			uint32_t color_pass_flags = 0;
			ShaderSpecialization shader_specialization = {};
			uint32_t wireframe = false;
			uint32_t ubershader = false;

			uint32_t hash() const {
				uint32_t h = hash_murmur3_one_64(vertex_format_id);
				h = hash_murmur3_one_32(framebuffer_format_id, h);
				h = hash_murmur3_one_32(cull_mode, h);
				h = hash_murmur3_one_32(primitive_type, h);
				h = hash_murmur3_one_32(version, h);
				h = hash_murmur3_one_32(color_pass_flags, h);
				h = hash_murmur3_one_32(shader_specialization.packed_0, h);
				h = hash_murmur3_one_32(shader_specialization.packed_1, h);
				h = hash_murmur3_one_32(shader_specialization.packed_2, h);
				h = hash_murmur3_one_32(wireframe, h);
				h = hash_murmur3_one_32(ubershader, h);
				return hash_fmix32(h);
			}
		};

		void _create_pipeline(PipelineKey p_pipeline_key);
		PipelineHashMapRD<PipelineKey, ShaderData, void (ShaderData::*)(PipelineKey)> pipeline_hash_map;

		RID version;
		RID raygen_version;

		static const uint32_t VERTEX_INPUT_MASKS_SIZE = SHADER_VERSION_MAX; // Simplified to just one shader version
		std::atomic<uint64_t> vertex_input_masks[VERTEX_INPUT_MASKS_SIZE] = {};

		Vector<ShaderCompiler::GeneratedCode::Texture> texture_uniforms;

		Vector<uint32_t> ubo_offsets;
		uint32_t ubo_size = 0;

		String code;

		DepthDraw depth_draw = DEPTH_DRAW_OPAQUE;
		DepthTest depth_test = DEPTH_TEST_ENABLED;

		int blend_mode = BLEND_MODE_MIX;
		int alpha_antialiasing_mode = ALPHA_ANTIALIASING_OFF;

		bool uses_point_size = false;
		bool uses_alpha = false;
		bool uses_blend_alpha = false;
		bool uses_alpha_clip = false;
		bool uses_alpha_antialiasing = false;
		bool uses_depth_prepass_alpha = false;
		bool uses_discard = false;
		bool uses_roughness = false;
		bool uses_normal = false;
		bool uses_tangent = false;
		bool uses_particle_trails = false;
		bool uses_normal_map = false;
		bool wireframe = false;

		bool unshaded = false;
		bool uses_vertex = false;
		bool uses_position = false;
		bool uses_sss = false;
		bool uses_transmittance = false;
		bool uses_screen_texture = false;
		bool uses_depth_texture = false;
		bool uses_normal_texture = false;
		bool uses_time = false;
		bool uses_vertex_time = false;
		bool uses_fragment_time = false;
		bool writes_modelview_or_projection = false;
		bool uses_world_coordinates = false;
		bool uses_screen_texture_mipmaps = false;
		Cull cull_mode = CULL_DISABLED;

		uint64_t last_pass = 0;
		uint32_t index = 0;

		_FORCE_INLINE_ bool uses_alpha_pass() const {
			bool has_read_screen_alpha = uses_screen_texture || uses_depth_texture || uses_normal_texture;
			bool has_base_alpha = (uses_alpha && (!uses_alpha_clip || uses_alpha_antialiasing)) || has_read_screen_alpha;
			bool has_blend_alpha = uses_blend_alpha;
			bool has_alpha = has_base_alpha || has_blend_alpha;
			bool no_depth_draw = depth_draw == DEPTH_DRAW_DISABLED;
			bool no_depth_test = depth_test == DEPTH_TEST_DISABLED;
			return has_alpha || has_read_screen_alpha || no_depth_draw || no_depth_test;
		}

		_FORCE_INLINE_ bool uses_depth_in_alpha_pass() const {
			bool no_depth_draw = depth_draw == DEPTH_DRAW_DISABLED;
			bool no_depth_test = depth_test == DEPTH_TEST_DISABLED;
			return (uses_depth_prepass_alpha || uses_alpha_antialiasing) && !(no_depth_draw || no_depth_test);
		}

		_FORCE_INLINE_ bool uses_shared_shadow_material() const {
			bool backface_culling = cull_mode == CULL_BACK;
			return !uses_particle_trails && !writes_modelview_or_projection && !uses_vertex && !uses_position && !uses_discard && !uses_depth_prepass_alpha && !uses_alpha_clip && !uses_alpha_antialiasing && backface_culling && !uses_point_size && !uses_world_coordinates && !wireframe;
		}

		virtual void set_code(const String &p_Code);

		virtual bool is_animated() const;
		virtual bool casts_shadows() const;
		virtual RenderingServerTypes::ShaderNativeSourceCode get_native_source_code() const;
		virtual Pair<ShaderRD *, RID> get_native_shader_and_version() const;
		ShaderVersion _get_shader_version(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const;
		RID _get_shader_variant(ShaderVersion p_shader_version) const;
		void _clear_vertex_input_mask_cache();
		RID get_shader_variant(PipelineVersion p_pipeline_version, uint32_t p_color_pass_flags, bool p_ubershader) const;
		RID get_raygen_shader_variant() const;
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
		return static_cast<SceneShaderRaytracing *>(singleton)->_create_shader_func();
	}

	static SceneShaderRaytracing *get_singleton();
	// Shadow rays as inline ray queries (RT_FLAG_RAY_QUERY_SHADOWS_ENABLED).
	static bool use_inline_shadow_rays();
	static bool _shadow_callables_enabled();
	static bool _variant_calls(uint32_t p_rt_flags);
	static uint32_t _recursion_depth(uint32_t p_rt_flags);
	static int _shadow_call_batch();
	// Shadow rays let the hardware accept opaque geometry (rendering/pathtracing/opaque_shadow_traversal, read once):
	// only surfaces opaque to every ray, shadow rays included, get the opaque geometry flag.
	static bool opaque_shadow_traversal();
	// Thin casters keep the opaque geometry flag and only a share of the light shadow rays filters through them
	// (rendering/pathtracing/thin_shadow_ray_share above 0 at start-up, with opaque shadow traversal).
	static bool thin_casters_opaque();
	static bool raster_only_discards_ignored();
	static bool discards_only_raster_passes(const String &p_code);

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
		virtual ~MaterialData();
	};

	RendererRD::MaterialStorage::MaterialData *_create_material_func(ShaderData *p_shader);
	static RendererRD::MaterialStorage::MaterialData *_create_material_funcs(RendererRD::MaterialStorage::ShaderData *p_shader) {
		return static_cast<SceneShaderRaytracing *>(singleton)->_create_material_func(static_cast<ShaderData *>(p_shader));
	}

	SceneRaytracingRaygenShaderRD raygen_shader;

	struct TextureUniformInfo {
		StringName name;
		ShaderLanguage::ShaderNode::Uniform::Hint hint = ShaderLanguage::ShaderNode::Uniform::HINT_NONE;
		bool use_color = false;
		bool is_global = false;
		uint32_t buffer_offset = 0; // Stored as bindless index in UBO
	};

	// Preprocessed custom HG GLSL (templates filled per compile). One entry per slot, all variants.
	struct CustomShaderEntry {
		String vertex_code;
		String fragment_code;
		String fragment_globals;
		String intersection_code;
		String intersection_globals;
		String uniform_members; // GLSL struct members for uniform buffer
		uint32_t uniform_total_size = 0;
		Vector<uint32_t> uniform_offsets;
		HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
		Vector<TextureUniformInfo> texture_uniforms; // Sampler2D packed as bindless indices after UBO
		bool uses_alpha_clip = false; // Writes ALPHA_SCISSOR_THRESHOLD; needs per-HG any-hit
		bool needs_full_any_hit = false; // Blend-transparent or alpha: per-HG any-hit for peel/scissor evaluation
		bool casts_transmitted_shadow = false; // Writes TRANSMISSION or BACKLIGHT: shadow rays keep the light it lets through.
		bool bounds_medium = false; // Writes TRANSMISSION and IOR: rays cross it into a medium, so it is traced from both sides.
		bool displaces = false; // vertex() writes DISPLACEMENT: tessellated displacement dices the surface.
		bool may_refract = false; // Writes TRANSMISSION and IOR, procedural too: a path or caustic photon can cross it into a medium.
		bool uses_subsurface = false; // Writes SSS_STRENGTH. Read off the generated code, so the saved entries need no field.
		bool uses_scene_depth = false; // Reads SCENE_DEPTH; gates the rt_scene_depth imageLoad
		bool uses_instance_custom = false; // Gates the MultiMesh custom-data buffer read.
		bool uses_custom_attribs = false; // Reads CUSTOM0-3: gates their vertex fetch (GeometryData::custom_layout).
		bool whole_surface = false; // Nothing cuts the surface, blends it, or bends a ray at it: a shadow ray needs only the light it lets through.
		bool thin_caster = false; // render_mode rt_thin_caster, and nothing cuts the surface or blends it.
		bool albedo_opacity = false; // render_mode rt_opacity_albedo, and nothing else cuts the surface or lets light through its solid parts.
		bool rest_variants = false; // render_mode rt_vertex_rest_variants: gates the read of a rested copy's hit.
		bool is_procedural = false; // Uses intersection shader instead of triangle geometry
		String render_mode_defines; // The render modes the hit shading reads (hair_strands, hair_cards, sss_mode_skin).
		uint32_t alpha_texture_buffer_offset = UINT32_MAX; // Byte offset of hint_alpha texture index in CustomMaterialUniforms UBO; UINT32_MAX if absent
	};

	// 128-bit identity (dual hash64 with distinct salt). Treated as source equality.
	struct SourceHash128 {
		uint64_t a = 0;
		uint64_t b = 0;
		bool operator==(const SourceHash128 &p_o) const { return a == p_o.a && b == p_o.b; }
		bool is_zero() const { return a == 0 && b == 0; }
	};
	struct SourceHash128Hasher {
		static _FORCE_INLINE_ uint32_t hash(const SourceHash128 &p_h) {
			// Mix both halves so a-only collisions don't create bucket pile-ups.
			// Constant: integral part of the Golden Ratio's fractional part 0.61803398875… multiplied by 2^64
			return hash_one_uint64(p_h.a ^ (p_h.b * 0x9E3779B97F4A7C15ULL));
		}
	};

	enum class HGState : uint8_t {
		Empty,
		Pending, // Preprocessed; SPIR-V compile not done for this bundle yet.
		Ready, // Per-HG RID valid; next rebuild will publish.
		Failed, // Permanent compile failure for this slot in this bundle.
	};

	// Append-only by source hash. Index 0 = default HG.
	struct HitGroupSlot {
		SourceHash128 source_hash;
		HGState state = HGState::Empty;
		CustomShaderEntry entry;
		// Held at start-up for a material the last launch had in this slot (_load_slot_order), not registered yet.
		bool reserved = false;
		// Held slot whose hit group code came from the last launch (_load_hit_group_entries): Ready before its material
		// registers, so the pipeline holds it from the first rebuild. Its entry has no uniform defaults until then.
		bool preloaded = false;
		// Held for a material of the project's pipeline list (_add_listed_materials): this scene may never use it.
		bool listed = false;
	};

	LocalVector<HitGroupSlot> hit_group_slots;
	HashMap<SourceHash128, uint32_t, SourceHash128Hasher> source_hash_to_slot;

	// One RD RT pipeline variant (rt_flags key). Owns base + per-slot HG shaders (RG+miss baked in per HG).
	struct PipelineBundle {
		RID pipeline; // RD::free_rid on swap (deferred internally).
		RID hit_sbt; // RD::free_rid on swap.
		RD::HitShaderBindingTableRange hit_sbt_range;
		LocalVector<uint32_t> slot_hit_groups; // rt_sbt_ray_types a live slot: the pipeline's hit group of each ray type.
		LocalVector<uint32_t> light_hit_groups; // As many, for the records of RT_SBT_LIGHT_SLOT (shared_hit_lighting).
		RID base_shader; // Immutable for variant lifetime; uniform_set is bound to this.

		// Parallel to hit_group_slots.
		LocalVector<RID> per_hg_shaders;
		LocalVector<HGState> per_hg_states;

		// Baked into current pipeline (TLAS skip / is_hg_ready_in_bundle).
		LocalVector<bool> live_ready_mask;
		uint32_t live_hg_count = 0;

		bool dirty = false;
		bool initial_pipeline_built = false;
		uint64_t built_tick = 0; // The traced frame `pipeline` was built in.
		bool link_failed = false; // The last rebuild: materials are missing until the next one, which a new material starts.
		// Built at start-up (_precompile_recorded_variants(), its place there from 1; 0: not): linked with the materials
		// known by then even if no frame has asked for it yet, unless another built variant already stands in for it.
		uint32_t startup = 0;

		// Last traced frame (bundle_tick) and time this variant was asked for. A variant nobody asks
		// for any more (the start-up guess, a sample count or debug view changed since) is not
		// rebuilt when materials arrive, and is freed after a while: each holds a full set of
		// hit-group pipelines, which a CPU driver keeps in system memory.
		uint64_t last_used_tick = 0;
		uint64_t last_used_usec = 0;
		// The rasterizer frame it was last asked for: bundle_tick only moves on traced frames, so on raster frames a
		// variant last traced long ago would still look "traced lately" by its tick.
		uint64_t last_used_frame = 0;
	};

	HashMap<uint32_t, PipelineBundle> pipeline_bundles;

	// The hit groups of BLASes with several geometries (get_sbt_run()): slots, one a geometry, run after run. Runs stay for
	// good: they are few, as they name hit groups and not meshes.
	struct SBTRun {
		uint32_t begin = 0;
		uint32_t count = 0;
	};
	LocalVector<uint32_t> sbt_run_slots;
	HashMap<uint64_t, SBTRun> sbt_runs;
	void _fill_sbt_records(const PipelineBundle &p_bundle, uint32_t p_first, uint32_t p_count, LocalVector<uint32_t> &r_hit_groups) const;
	uint64_t bundle_tick = 2; // Advanced once per traced frame by drain_completed_compiles().
	uint32_t traced_rt_flags = UINT32_MAX;
	void _mark_bundle_used(PipelineBundle &r_bundle);
	void _evict_unused_bundles();

	// Single-lane async bundle rebuild (worker: SPIR-V + raytracing_pipeline_create; main: SBT + swap).
	// No queue: a dirty bundle IS the target state (SceneShaderRaytracing::PipelineBundle::dirty), always
	// re-read fresh the moment the lane has capacity — never a stale pre-built snapshot waiting in line.
	struct PipelineBuildTask;
	struct CompileLane {
		mutable Mutex mutex;
		PipelineBuildTask *to_be_built = nullptr; // In flight; owned by the worker until done.
	};

	uint32_t register_custom_shader(uint32_t p_shader_id, RID p_material);
	uint32_t register_procedural_shader(uint32_t p_shader_id, RID p_material);
	// Whether the traced pipeline has the hit group of this custom shader, which nothing drawn uses yet. Starts its
	// build when it has not, without the wait of a first use. True while nothing is path traced.
	bool prepare_hit_group(RID p_shader);

	const CustomShaderEntry *get_custom_shader_entry(uint32_t p_slot_index) const;
	uint32_t get_hit_group_slot_count() const { return hit_group_slots.size(); }

	bool is_hg_ready_in_bundle(uint32_t p_slot_index, uint32_t p_rt_flags) const;
	// The hit groups ready in the variant's pipeline (is_hg_ready_in_bundle() of each), slot 0 included.
	void get_ready_hit_groups(uint32_t p_rt_flags, LocalVector<uint8_t> &r_ready) const;
	// Whether the material's hits run its own shader's code, not the standard hit group.
	static bool material_has_hit_group(RID p_material);
	// Render thread, as a surface is made: counts those whose material has a hit group no view has asked for yet.
	static void note_surface_material(RID p_material);
	uint64_t get_new_material_surfaces() const { return new_material_surfaces; }
	// Whether a view traced with the variant leaves this hit group's surfaces out, or shows a stand-in's look, until a
	// build lands: false once it is linked, and when it won't be (its shader or the last link failed).
	bool is_hit_group_awaited(uint32_t p_slot_index, uint32_t p_rt_flags) const;
	// No build for the materials that have arrived is due or running, for the variant or its light reuse passes': they
	// are linked, or the link failed.
	bool is_linking_done(uint32_t p_rt_flags) const;
	// Hit groups are linked in the background while frames are drawn: views may show the scene without them.
	bool traces_before_linked() const;
	// A frame that isn't traced: installs the builds that finished and starts the next.
	void poll_builds();
	uint32_t get_ready_version() const { return ready_version; }
	// A variant a traced view needs is building (RENDERING_NOT_READY_RT_SHADER_COMPILATION).
	bool is_compiling();
	// A recorded variant is building at start-up before any view asked for it (RENDERING_NOT_READY_PIPELINE_PRECOMPILE).
	bool is_precompiling() const;
	// Each rendered frame, traced or not: installs finished precompiles and starts the ones that waited for a shared
	// compile context.
	void poll_precompiles();
	// The project traced in an earlier launch on this device and precompiling is on: the renderer sets path tracing up
	// on its first frame (a loading screen), not on the first traced frame.
	static bool wants_startup_precompile();
	// Built, and no rebuild waits or runs for it: every material that has arrived is in its pipeline.
	bool is_pipeline_bundle_complete(uint32_t p_rt_flags) const;
	// On a CPU device, before anything has been traced: true while this variant's pipeline still lacks materials that
	// have arrived. Its driver compiles the whole pipeline to machine code at the first trace, so a pipeline about to be
	// replaced costs as much as the last one (minutes, gigabytes); the frame is prepared and its trace left out.
	bool holds_first_trace(uint32_t p_rt_flags) const;
	void mark_traced() { traced_once = true; }
	// The same, or its last rebuild failed and none is on its way: it won't hold more by waiting.
	bool is_pipeline_bundle_settled(uint32_t p_rt_flags) const;
	// The variant this frame is traced with: its rebuild goes first.
	void set_traced_variant(uint32_t p_rt_flags);
	// While the scene loads, keeps compiled in the features the last launch's scene used, so the variant it ends with
	// is the one built, not one per step of its loading (rendering/pathtracing/precompile/predict_scene_features).
	// p_rt_flags carries this frame's elision; returns it as is once the materials have settled.
	uint32_t predict_loading_variant(uint32_t p_rt_flags);
	void drain_completed_compiles();
	void finalize_custom_shaders();

	const PipelineBundle &ensure_pipeline_bundle(uint32_t p_rt_flags);
	// Asynchronous first build of a variant: returns true once its bundle is ready.
	// Until then the variant compiles and creates its pipeline on a worker thread,
	// so the caller can render without path tracing instead of stalling. Falls back
	// to a synchronous build when async compilation is off or the worker failed.
	bool request_pipeline_bundle(uint32_t p_rt_flags);
	bool is_pipeline_bundle_ready(uint32_t p_rt_flags) const;
	// The variant to trace a frame that asks for p_rt_flags with: its own once that holds every material (p_own_ready: it
	// is built), else another that draws the same picture, or as last time (p_last_flags). UINT32_MAX: none is built.
	// p_last_leaves_out: the last variant may also go on without a scene feature that has just come back. For light
	// gathered off screen only: seen directly, the surface would show without it.
	uint32_t find_variant_to_trace(uint32_t p_rt_flags, uint32_t p_last_flags, bool p_own_ready, bool p_last_leaves_out = false) const;
	// The variant to keep built beside the traced one, that leaves no scene feature out: p_full_flags, or a built one
	// that does the same.
	uint32_t find_standby_variant(uint32_t p_full_flags) const;

	RID get_raytracing_pipeline(uint32_t p_rt_flags) { return ensure_pipeline_bundle(p_rt_flags).pipeline; }
	RID get_hit_sbt(uint32_t p_rt_flags) { return ensure_pipeline_bundle(p_rt_flags).hit_sbt; }
	// Render thread: the TLAS instance's slot for a BLAS whose geometry g takes hit group slot p_slots[g]. UINT32_MAX when
	// the table has no room for one more list: trace the geometries in BLASes of their own.
	uint32_t get_sbt_run(Span<uint32_t> p_slots);
	uint32_t get_sbt_run(uint32_t p_slot, uint32_t p_count); // p_count geometries, all with one hit group.
	RID get_pipeline_base_shader(uint32_t p_rt_flags) { return ensure_pipeline_bundle(p_rt_flags).base_shader; }

	// Uniform set layout shader (same as base_shader).
	RID get_pipeline_shader_rd(uint32_t p_rt_flags) { return ensure_pipeline_bundle(p_rt_flags).base_shader; }

private:
	// Source-hash slot management.
	uint32_t _register_slot(const SourceHash128 &p_hash, const String &p_code, bool p_is_procedural);
	// The slots in the order the last launch filled them, kept beside the SPIR-V cache: materials register in
	// loading order, which changes from launch to launch, and the linked pipeline's hit groups follow the slots,
	// so without this the link never matched the Vulkan pipeline cache and added to it every launch.
	bool slot_order_dirty = false;
	String _slot_order_path() const;
	void _load_slot_order();
	void _save_slot_order();
	// Recorded hit groups (docs/ideas/pipeline-precompilation.md, "Link once per scene load"): the code of each
	// material's hit group, kept beside the slot order, so the next launch builds them all before the materials load.
	String _hit_group_entries_path() const;
	static Dictionary _entry_to_dict(const CustomShaderEntry &p_entry);
	static bool _entry_from_dict(const Dictionary &p_dict, CustomShaderEntry &r_entry);
	void _load_hit_group_entries();
	void _save_hit_group_entries();
	bool _has_filled_slots() const;

	// The project's pipeline list (docs/ideas/pipeline-precompilation.md, "A list shipped with the project"): what a
	// first launch, which has recorded nothing yet, builds at start-up. Variants by feature name and materials as shader
	// source, so a list from another engine build still reads right. Recorded with --record-pathtracing-pipelines.
	struct ListedMaterial {
		String code;
		bool procedural = false;
	};
	HashMap<SourceHash128, ListedMaterial, SourceHash128Hasher> listed_materials;
	bool recording_list = false;
	static String _pipeline_list_path();
	void _load_pipeline_list();
	void _save_pipeline_list();
	void _add_listed_materials();
	// A recorded variant as this device and these settings would ask for it, or UINT32_MAX when they never would.
	uint32_t _fit_recorded_variant(uint32_t p_rt_flags) const;
	// What tracing with p_flags in place of p_rt_flags costs, or UINT32_MAX when it would not draw the same picture.
	// p_last: the variant traced last, which may go on without what has just been switched on. p_this_frame: in the scene
	// as it is now, not in any that asks for p_rt_flags.
	static uint32_t _stand_in_cost(uint32_t p_flags, uint32_t p_rt_flags, bool p_last, bool p_this_frame);
	// Traced with indirect light reuse: needs its passes' variant (ir_pass_flags()) beside it.
	static bool _needs_passes(uint32_t p_rt_flags);
	// Materials in the variant's pipeline, and in its passes' if it needs them. UINT32_MAX: every one that has arrived.
	uint32_t _ready_materials(uint32_t p_rt_flags) const;
	// Another variant holds every material that has arrived and draws whatever asks for p_rt_flags. A passes' variant is
	// covered once every trace that runs with it is.
	bool _is_covered(uint32_t p_rt_flags) const;

	// Recorded variants (docs/ideas/pipeline-precompilation.md): the variants the last launches traced, most
	// traced first, kept beside the slot order and keyed by engine build and device. At start-up the first few
	// are built on workers before any frame asks for them, as Unreal's bundled PSO cache does for its pipelines.
	struct RecordedVariant {
		uint32_t rt_flags = 0;
		uint64_t traced_frames = 0; // This launch's count (0 for a variant only read from the file).
	};
	LocalVector<RecordedVariant> recorded_variants;
	LocalVector<RecordedVariant> listed_variants; // The project's list's, with the frames they were traced for there.
	bool recorded_variants_dirty = false;
	static constexpr uint64_t RECORD_AFTER_TRACED_FRAMES = 8; // A variant traced only while a scene loads in stays out.
	static constexpr uint32_t RECORDED_VARIANTS_KEPT = 8;
	String _recorded_variants_path() const;
	String _recorded_variants_header() const;
	void _load_recorded_variants();
	void _save_recorded_variants();
	void _count_traced_variant(uint32_t p_rt_flags);

	// Scene-feature prediction (docs/ideas/pipeline-precompilation.md, "Cold start: link once"): the elided features
	// (RT_FLAG_SCENE_NO_* bits) the scene used, by name, so a flag renumbered by a new build still reads right.
	uint32_t predicted_present_features = 0; // The last launch's.
	uint32_t seen_present_features = 0; // This launch's.
	uint32_t saved_present_features = 0;
	bool scene_features_settled = false;
	uint64_t prediction_start_usec = 0;
	uint64_t last_slot_fill_usec = 0;
	uint64_t last_slot_fill_tick = 0; // The same moment in traced frames (bundle_tick).
	bool traced_once = false;
	uint64_t new_material_surfaces = 1;
	bool _before_first_cpu_trace() const;
	static bool _waits_for_links();
	static constexpr uint64_t CPU_SETTLE_TICKS = 6; // Traced frames without a new material before a CPU device links and traces.
	uint64_t frames_quiet_since_fill = 0; // last_slot_fill_usec the frame count below runs from.
	uint32_t frames_since_slot_fill = 0;
	static constexpr uint64_t SCENE_FEATURES_SETTLE_USEC = 5000000; // No material arrived for this long: loaded.
	static constexpr uint32_t SCENE_FEATURES_SETTLE_FRAMES = 120; // ... and for this many frames.
	static constexpr uint64_t SCENE_FEATURES_GIVE_UP_USEC = 120000000; // Settle regardless (a build that never lands).
	String _scene_features_path() const;
	void _load_scene_features();
	void _save_scene_features();
	void _precompile_recorded_variants();
	LocalVector<Pair<uint32_t, uint32_t>> pending_precompiles; // (Flags and place, PipelineBundle::startup.) Recorded variants waiting for a compile context another one is building.
	static bool _precompile_allowed_on_device();
	bool _preprocess_shader(const String &p_code, bool p_is_procedural, CustomShaderEntry &r_entry);
	// Translated on a worker for a shader not drawn yet (prepare_hit_group()); _register_slot() takes them.
	struct PreparedEntry {
		String code;
		CustomShaderEntry entry;
		bool valid = false;
		SafeFlag done;
		WorkerThreadPool::TaskID task = WorkerThreadPool::INVALID_TASK_ID;
	};
	HashMap<SourceHash128, PreparedEntry *, SourceHash128Hasher> prepared_entries;
	void _prepare_entry(PreparedEntry *p_prepared);
	void _wait_for_prepared_entry(PreparedEntry *p_prepared);
	Mutex compiler_mutex; // workers translate with it too
	void _strip_texture_globals(String &r_globals, const String &p_tex_name);
	void _finalize_uniforms_with_textures(CustomShaderEntry &r_entry, const ShaderCompiler::GeneratedCode &p_gen_code, const HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> &p_uniforms, bool p_strip_intersection_globals);

	// Bundle build / rebuild.
	void _bundle_resize_for_slots(PipelineBundle &r_bundle);
	bool _build_initial_bundle(uint32_t p_rt_flags, PipelineBundle &r_bundle);
	RID _create_initial_pipeline(uint32_t p_rt_flags, RID p_base_shader);
	bool _finish_initial_bundle(uint32_t p_rt_flags, PipelineBundle &r_bundle, RID p_pipeline);

	// Compile lane / worker.
	void _start_next_build_if_idle(); // Picks the next dirty bundle (if any) and starts building it.
	void _build_pipeline_worker(PipelineBuildTask *p_task);
	static void _build_pipeline_worker_static(void *p_userdata);
	void _finalize_pipeline_build(PipelineBuildTask *p_task);
	void _release_build_shaders(PipelineBuildTask *p_task); // Those it made, when no bundle takes them.
	void _drain_finished_builds();
	void _drain_lane_inline_main_thread();
	void _join_lane_for_shutdown();
	PipelineBuildTask *_make_pipeline_build_task(uint32_t p_rt_flags, PipelineBundle &p_bundle);
	// BERLENGA_SHADER_CHECK provider (ShaderRD::check_all_variants()): the variant contexts and live hit groups.
	static void _add_check_jobs(LocalVector<ShaderRD::CheckJob> &r_jobs);

	// Eager/late stage assembly bits cached per variant for compile workers.
	struct VariantCompileContext {
		Vector<RD::ShaderStageSPIRVData> base_non_hit_stages; // RAYGEN + MISS spirv.
		RD::ShaderStageSPIRVData base_any_hit_stage; // Used when slot doesn't override AH.
		bool base_any_hit_valid = false;
		String ch_template; // Template GLSL with /* RT_CUSTOM_* */ markers.
		String ch_base; // The base hit group's closest hit (HG0), for its wavefront shade kernel (path_core 2).
		String ah_template;
		String is_template;
		// The shadow callable (inline shadow ray variants, _shadow_callables_enabled()): every hit group gets one,
		// a custom shader with its own any-hit its own from this template, the others the base shader's.
		String call_template;
		bool has_callables = false;
		Vector<uint8_t> base_binary; // All base stages, shared by the bundles that differ only in specialization constants.
	};
	// Keyed by _compile_context_key(): what changes the GLSL, not the full rt_flags.
	HashMap<uint32_t, VariantCompileContext> variant_compile_contexts;

	bool _ensure_variant_compile_context(uint32_t p_rt_flags);
	bool _build_variant_compile_context(uint32_t p_rt_flags);
	bool _prepare_variant_sources(uint32_t p_rt_flags, VariantCompileContext &r_ctx, Vector<String> &r_sources);
	bool _compile_variant_context(const Vector<String> &p_sources, VariantCompileContext &r_ctx);

	// A variant's first build on a worker (request_pipeline_bundle). Owned by the
	// render thread; the worker only fills ctx/base_shader/pipeline and sets ok.
	struct VariantBuildTask {
		uint32_t rt_flags = 0;
		bool need_ctx = false; // Compile the GLSL; otherwise base_binary is given.
		bool ctx_only = false; // Warm-up: compile the context, no pipeline.
		bool speculative = false; // A recorded variant built before any view asked for it.
		uint32_t startup = 0; // PipelineBundle::startup.
		Vector<String> sources;
		VariantCompileContext ctx;
		Vector<uint8_t> base_binary;
		RID base_shader;
		RID pipeline;
		bool ok = false;
		uint64_t start_usec = 0;
		uint64_t shaders_usec = 0;
		uint64_t end_usec = 0;
		WorkerThreadPool::TaskID worker_id = WorkerThreadPool::INVALID_TASK_ID;
	};
	LocalVector<VariantBuildTask *> variant_tasks;
	HashSet<uint32_t> failed_async_variants;
	static void _variant_build_worker_static(void *p_userdata);
	void _variant_build_worker(VariantBuildTask *p_task);
	void _start_variant_task(uint32_t p_rt_flags, bool p_ctx_only, uint32_t p_startup = 0);
	void _poll_variant_tasks(bool p_wait);
	static uint32_t _compile_context_key(uint32_t p_rt_flags);
	static bool _records_hits(uint32_t p_rt_flags);
	// GLSL to SPIR-V through a disk cache in the shader cache's user dir. Locks spirv_compile_mutex on a miss.
	Vector<uint8_t> _compile_spirv_cached(RD::ShaderStage p_stage, const String &p_source, String *r_error, bool p_serialize = true);
	Vector<RD::ShaderStageSPIRVData> _compile_stages_cached(const Vector<String> &p_stage_sources);

	bool async_compilation_enabled = true;
	bool parallel_builds = false; // rendering/pathtracing/precompile/parallel_hit_groups on a device that allows it.
	Mutex spirv_compile_mutex; // Serialize glslang calls (RD::shader_compile_spirv_from_source).
	// Hit group and base shaders shared by the variants that compile them from the same SPIR-V (variants that differ
	// only in what the stages read as specialization constants), so the driver's per hit group libraries, keyed on
	// the shader and its specialization constants, are reused instead of compiled again for every variant. Counted:
	// a bundle releases its shaders with _shader_release(). Any thread.
	struct SharedShader {
		RID rid;
		uint32_t refs = 0;
	};
	HashMap<uint64_t, SharedShader> shared_shaders;
	HashMap<RID, uint64_t> shared_shader_keys;
	Mutex shared_shaders_mutex;
	static uint64_t _shader_key(const Vector<RD::ShaderStageSPIRVData> &p_stages);
	static uint64_t _shader_key(const Vector<uint8_t> &p_binary);
	RID _shader_acquire(uint64_t p_key);
	RID _shader_share(uint64_t p_key, RID p_new);
	RID _shader_from_bytecode_shared(const Vector<uint8_t> &p_binary);
	void _shader_release(RID p_shader);
	static Vector<RD::PipelineSpecializationConstant> _hit_stage_spec_constants(uint32_t p_rt_flags);
	// rendering/pathtracing/path_core 2's shade kernels for one variant's pipeline (request_wavefront_kernels()). The
	// worker fills shaders/pipelines from sources and sets done; the render thread reads them only after.
	struct WavefrontKernels {
		uint32_t rt_flags = 0;
		RID for_pipeline; // The variant's raytracing pipeline when the build started: its hit groups.
		LocalVector<String> sources; // A slot's closest hit with RT_STAGE_SHADE, empty where the pipeline has none.
		LocalVector<RID> shaders; // A slot.
		LocalVector<RID> pipelines; // A key: slot * 2 + bounce hit group.
		bool failed = false;
		SafeFlag done;
		WorkerThreadPool::TaskID worker_id = WorkerThreadPool::INVALID_TASK_ID;
		uint64_t start_usec = 0;
	};
	HashMap<uint32_t, WavefrontKernels *> wavefront_kernels;
	static void _build_wavefront_kernels_static(void *p_userdata);
	void _build_wavefront_kernels(WavefrontKernels *p_kernels);
	static void _free_wavefront_kernels(WavefrontKernels *p_kernels);
	void _free_all_wavefront_kernels();
	CompileLane compile_lane;
	uint32_t ready_version = 0;

public:
	void invalidate_pipeline_bundles();

	ShaderCompiler compiler;

	RID default_shader;
	RID default_material;
	RID overdraw_material_shader;
	RID overdraw_material;
	RID debug_shadow_splits_material_shader;
	RID debug_shadow_splits_material;
	RID default_shader_rd;
	RID raygen_shader_version;
	RID default_shader_sdfgi_rd;

	RID default_vec4_xform_buffer;
	RID default_vec4_xform_uniform_set;

	RID shadow_sampler;

	RID default_material_uniform_set;
	ShaderData *default_material_shader_ptr = nullptr;

	RID overdraw_material_uniform_set;
	ShaderData *overdraw_material_shader_ptr = nullptr;

	RID debug_shadow_splits_material_uniform_set;
	ShaderData *debug_shadow_splits_material_shader_ptr = nullptr;

	ShaderSpecialization default_specialization = {};

	uint32_t pipeline_compilations[RSE::PIPELINE_SOURCE_MAX] = {};

	~SceneShaderRaytracing();

	void init(const String p_defines);
	void set_default_specialization(const ShaderSpecialization &p_specialization);
	void enable_advanced_shader_group(bool p_needs_multiview = false);
	bool is_multiview_shader_group_enabled() const;
	bool is_advanced_shader_group_enabled(bool p_multiview) const;
	uint32_t get_pipeline_compilations(RSE::PipelineSource p_source);

protected:
	SceneShaderRaytracing();
};

} // namespace RendererSceneRenderImplementation
