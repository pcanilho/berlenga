/**************************************************************************/
/*  render_scene_data_rd.h                                                */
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

#include "servers/rendering/renderer_scene_render.h"
#include "servers/rendering/storage/render_scene_data.h"

// This is a container for data related to rendering a single frame of a viewport where we load this data into a UBO
// that can be used by the main scene shader but also by various effects.

class RenderSceneDataRD : public RenderSceneData {
	GDCLASS(RenderSceneDataRD, RenderSceneData);

public:
	bool calculate_motion_vectors = false;

	Transform3D cam_transform;
	Projection cam_projection;
	Vector2 taa_jitter;
	float taa_frame_count = 0.0f;
	uint32_t camera_visible_layers;
	bool cam_orthogonal = false;
	bool flip_y = false;

	// For billboards to cast correct shadows.
	Transform3D main_cam_transform;

	// For stereo rendering
	uint32_t view_count = 1;
	Vector3 view_eye_offset[RendererSceneRender::MAX_RENDER_VIEWS];
	Projection view_projection[RendererSceneRender::MAX_RENDER_VIEWS];

	Transform3D prev_cam_transform;
	Projection prev_cam_projection;
	Vector2 prev_taa_jitter;
	Projection prev_view_projection[RendererSceneRender::MAX_RENDER_VIEWS];

	float z_near = 0.0;
	float z_far = 0.0;

	float lod_distance_multiplier = 0.0;
	float screen_mesh_lod_threshold = 0.0;
	// Shadow passes of an orthographic (directional) cascade: the LOD distance (times the multiplier) a caster is never
	// refined below. Detail finer than the cascade's texel cannot show in its depth map, so a caster takes the coarser of
	// the camera's LOD and the one whose error fits a texel (as a shadow map's own resolution picks the LOD for virtual
	// shadow maps). 0: the camera's LOD only.
	float shadow_lod_floor = 0.0;
	// Shadow passes of a lamp (spot or omni): the same rule in perspective (docs/ideas/lamp-shadow-lod.md). A caster also
	// takes the LOD whose error fits a texel of the lamp's map at its distance from the lamp: the LOD distance is at
	// least the distance from shadow_lod_eye times shadow_lod_multiplier. 0: the camera's LOD only.
	Vector3 shadow_lod_eye;
	float shadow_lod_multiplier = 0.0;
	// What the cluster hierarchy takes the floor and the multiplier above by: 2 where a mesh's discrete levels are held to
	// half a texel (a whole mesh changes at once), 1 where both go by the same.
	float shadow_cluster_lod_scale = 1.0;
	// A directional light's kept shadow layer: no camera goes into it (render_shadow_append()'s LOD multiplier 0).
	bool shadow_layer_kept = false;
	// SHADOW_TEXEL (docs/ideas/grass-shadow-lod.md): the world size of one texel of the directional cascade this shadow
	// pass draws (2 / (projection x scale * drawn width)); 0 outside directional shadow passes.
	float shadow_texel = 0.0;
	// Shadow passes: added to a fragment's pixel, it counts the light's texels from the world's origin for a cascade and
	// from the map's corner for a lamp. A pattern per pixel (a range fade's) keyed on it stays where it is when a caster
	// goes between the atlas and a kept layer, and when a cascade moves with the camera. 0 in other passes.
	Point2i dither_origin;
	void set_dither_origin(const Projection &p_projection, const Transform3D &p_transform, const Rect2i &p_rect);
	// render_mode thin_shadow_caster (docs/ideas/grass-shadow-lod.md): how far towards the light (m) a directional shadow
	// pass moves such casters: the receivers' depth and normal bias, which are as long as a short blade and take its
	// shadow away; 0 in other passes.
	float thin_caster_push = 0.0;
	// DISPLACEMENT_SPACING on raster dice draws: the dice rate's metres per metre of distance from the main camera
	// (orthogonal views: dice_spacing, flat); 0 when nothing is diced (RenderForwardClusteredPT::_prepare_raster_dicing).
	float dice_spacing_per_metre = 0.0;
	float dice_spacing = 0.0;
	// Displacement fade (scene_data_inc.glsl, displacement_fade()): scale, bias, metres a pixel spans per metre of
	// distance and flat (orthogonal views).
	float dice_fade[4] = {};
	// The dicing outside the view (scene_data_inc.glsl, dice_off_view()): the tangents to its left, top, right and
	// bottom sides, then how much coarser it gets at most.
	float dice_off_view[5] = {};
	// The Mobile renderer's froxel fog (docs/ideas/mobile-volumetric-fog.md): the scene shader's lookup into the fog
	// volume. Forward+ keeps these in its own implementation data and leaves them 0.
	float volumetric_fog_inv_length = 0.0;
	float volumetric_fog_detail_spread = 0.0;
	uint32_t volumetric_fog_sampling = 0; // RSE::EnvironmentVolumetricFogSampling
	// The Mobile renderer's screen-space ambient occlusion (docs/ideas/mobile-ssao-water.md): how much it darkens
	// direct light and how much of it the material AO channel follows. Forward+ keeps these in its own data and leaves 0.
	float ssao_light_affect = 0.0;
	float ssao_ao_affect = 0.0;

	uint32_t directional_light_count = 0;
	float dual_paraboloid_side = 0.0;
	float opaque_prepass_threshold = 0.0;
	bool material_uv2_mode = false;
	float emissive_exposure_normalization = 0.0;
	bool shadow_pass = false;
	bool bake_pass = false; // render_material()'s bake pass (IN_BAKE_PASS)
	bool stochastic_filtering = false; // SCENE_DATA_FLAGS_STOCHASTIC_FILTERING: the view is resolved temporally and the setting is on
	uint32_t peel_flags = 0; // SCENE_DATA_FLAGS_PEEL_* for the next uniform buffer setup
	static constexpr uint32_t PEEL_FRONT = 1 << 11; // SCENE_DATA_FLAGS_PEEL_FRONT
	static constexpr uint32_t PEEL_BEHIND = 1 << 12; // SCENE_DATA_FLAGS_PEEL_BEHIND
	static constexpr uint32_t PEEL_ACTIVE = 1 << 13; // SCENE_DATA_FLAGS_PEEL_ACTIVE
	static constexpr uint32_t PEEL_FRONT_COLOR = 1 << 14; // SCENE_DATA_FLAGS_PEEL_FRONT_COLOR

	Size2 shadow_atlas_pixel_size;
	Size2 directional_shadow_pixel_size;

	float radiance_pixel_size;
	float radiance_border_size;
	Size2 reflection_atlas_border_size;

	float time;
	float time_step;

	uint32_t frame_number = 0; ///< Monotonic frame counter, unlike taa_frame_count which wraps with the jitter cycle.
	// Dynamic resolution: the rendered part of the screen-space buffers in UV (render size / internal size).
	Vector2 buffer_uv_scale = Vector2(1, 1);
	Vector2 prev_buffer_uv_scale = Vector2(1, 1); // last frame's buffer_uv_scale, in the previous-frame UBO

	virtual Transform3D get_cam_transform() const override;
	virtual Projection get_cam_projection() const override;

	virtual uint32_t get_view_count() const override;
	virtual Vector3 get_view_eye_offset(uint32_t p_view) const override;
	virtual Projection get_view_projection(uint32_t p_view) const override;

	RID create_uniform_buffer();
	void update_ubo(RID p_uniform_buffer, RSE::ViewportDebugDraw p_debug_mode, RID p_env, RID p_reflection_probe_instance, RID p_camera_attributes, bool p_pancake_shadows, const Size2i &p_screen_size, const Size2 &p_viewport_size, const Color &p_default_bg_color, bool p_opaque_render_buffers, bool p_apply_alpha_multiplier, const Vector3 &p_origin = Vector3());
	virtual RID get_uniform_buffer() const override;

	static uint32_t get_uniform_buffer_size_bytes() { return sizeof(UBODATA); }
	// One frame's scene data alone (no previous frame), as the shader's SceneData struct.
	static uint32_t get_scene_data_size_bytes() { return sizeof(UBO); }
	// When set, update_ubo() also copies the frame's scene data there (single-pass cascades gather each cascade's).
	void *scene_data_out = nullptr;

private:
	RID uniform_buffer; // loaded into this uniform buffer (supplied externally)

	enum SceneDataFlags {
		SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT = 1 << 0,
		SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP = 1 << 1,
		SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP = 1 << 2,
		SCENE_DATA_FLAGS_USE_ROUGHNESS_LIMITER = 1 << 3,
		SCENE_DATA_FLAGS_USE_FOG = 1 << 4,
		SCENE_DATA_FLAGS_USE_UV2_MATERIAL = 1 << 5,
		SCENE_DATA_FLAGS_USE_PANCAKE_SHADOWS = 1 << 6,
		SCENE_DATA_FLAGS_IN_SHADOW_PASS = 1 << 7, // Only used by Forward+ renderer.
		SCENE_DATA_FLAGS_USE_DEPTH_FOG = 1 << 8,
		SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG = 1 << 9,
		SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG_TRANSMITTANCE = 1 << 10,
		// Two-layer refraction (Forward+): the front-depth pass and the second-layer pass draw only screen-reading
		// surfaces, the second layer only behind the front one (render_forward_clustered.cpp, peel passes).
		SCENE_DATA_FLAGS_PEEL_FRONT = 1 << 11,
		SCENE_DATA_FLAGS_PEEL_BEHIND = 1 << 12,
		SCENE_DATA_FLAGS_PEEL_ACTIVE = 1 << 13, // the transparent pass, with a peeled screen copy
		SCENE_DATA_FLAGS_PEEL_FRONT_COLOR = 1 << 14, // the front layer, in colour
		SCENE_DATA_FLAGS_BAKE_PASS = 1 << 15, // render_material()'s bake pass: the material writes BAKE_OUTPUT0..3
		SCENE_DATA_FLAGS_STOCHASTIC_FILTERING = 1 << 16, // STOCHASTIC_FILTERING (docs/ideas/stochastic-texture-filtering.md)
		// One-call motion vectors (docs/ideas/gpu-driven-plants.md, step 3g): materials writing PREVIOUS_VERTEX skip
		// the previous-frame vertex() call (rendering/gpu_driven/motion_previous_vertex, read every frame).
		SCENE_DATA_FLAGS_MOTION_PREVIOUS_VERTEX = 1 << 17, // 16: STF (coordinator allocation)
		// Sun PCF taps compare at the receiver's plane (scene_forward_lights_inc.glsl, directional_receiver_plane()).
		SCENE_DATA_FLAGS_RECEIVER_PLANE_BIAS = 1 << 18,
		SCENE_DATA_FLAGS_MAX
	};

	// Must match Environment::RT_DEBUG_VOLUMETRIC_FOG(_TRANSMITTANCE), shared with the path tracer.
	static constexpr int DEBUG_MODE_VOLUMETRIC_FOG = 25;
	static constexpr int DEBUG_MODE_VOLUMETRIC_FOG_TRANSMITTANCE = 26;

	// This struct is loaded into Set 1 - Binding 0, populated at start of rendering a frame, must match with shader code
	struct UBO {
		float projection_matrix[16];
		float inv_projection_matrix[16];
		float inv_view_matrix[12];
		float view_matrix[12];

#ifdef REAL_T_IS_DOUBLE
		float inv_view_precision[4];
#endif

		float projection_matrix_view[RendererSceneRender::MAX_RENDER_VIEWS][16];
		float inv_projection_matrix_view[RendererSceneRender::MAX_RENDER_VIEWS][16];
		float eye_offset[RendererSceneRender::MAX_RENDER_VIEWS][4];

		float main_cam_inv_view_matrix[16];

		float viewport_size[2];
		float screen_pixel_size[2];

		float directional_penumbra_shadow_kernel[128]; //32 vec4s
		float directional_soft_shadow_kernel[128];
		float penumbra_shadow_kernel[128];
		float soft_shadow_kernel[128];

		float shadow_atlas_pixel_size[2];
		float directional_shadow_pixel_size[2];

		float radiance_pixel_size;
		float radiance_border_size;
		float reflection_atlas_border_size[2];

		uint32_t directional_light_count;
		float dual_paraboloid_side;
		float z_far;
		float z_near;

		float roughness_limiter_amount;
		float roughness_limiter_limit;
		float opaque_prepass_threshold;
		uint32_t flags;

		float radiance_inverse_xform[12];

		float ambient_light_color_energy[4];

		float ambient_color_sky_mix;
		float fog_density;
		float fog_height;
		float fog_height_density;

		float fog_depth_curve;
		float fog_depth_begin;
		float fog_depth_end;
		float fog_sun_scatter;

		float fog_light_color[3];
		float fog_aerial_perspective;

		float time;
		float taa_frame_count; // Used to add break up samples over multiple frames. Value is an integer from 0 to taa_phase_count -1.
		float taa_jitter[2];

		float emissive_exposure_normalization; // Needed to normalize emissive when using physical units.
		float IBL_exposure_normalization; // Adjusts for baked exposure.
		uint32_t camera_visible_layers;
		float pass_alpha_multiplier;

		float fog_sky_affect;
		uint32_t frame_number;
		float fog_height_falloff; // 1/m; 0 keeps the legacy height fog.
		float fog_height_start; // m; the exponential height fog starts this far along the ray.

		float shadow_texel; // SHADOW_TEXEL: a directional shadow pass's texel in world units; 0 in other passes.
		// Mobile's froxel fog lookup (volumetric_fog_* above); 0 in Forward+.
		float volumetric_fog_inv_length;
		float volumetric_fog_detail_spread;
		uint32_t volumetric_fog_sampling;

		float buffer_uv_scale[2]; // dynamic resolution: render size / internal size (scene_data_inc.glsl)
		float ssao_light_affect; // Mobile SSAO (above); 0 in Forward+.
		float ssao_ao_affect;
		float dice_spacing_per_metre; // DISPLACEMENT_SPACING on raster dice draws (see dice_spacing_per_metre above)
		float dice_spacing;
		float dice_fade[4];
		float dice_off_view_scale;
		float thin_caster_push; // render_mode thin_shadow_caster (see above); 0 outside directional shadow passes
		float dice_view_sides[4];
		int32_t dither_origin[2]; // shadow passes: a pixel's place in the light's own texels (see dither_origin above)
		int32_t pad_dither[2];
	};

	struct UBODATA {
		UBO ubo;
		UBO prev_ubo;
	};
};
