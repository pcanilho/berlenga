// Scene data stores all our 3D rendering globals for a frame such as our matrices
// where this information is independent of the different RD implementations.
// This enables us to use this UBO in our main scene render shaders but also in
// effects that need access to this data.

#define SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT (1 << 0)
#define SCENE_DATA_FLAGS_USE_AMBIENT_CUBEMAP (1 << 1)
#define SCENE_DATA_FLAGS_USE_REFLECTION_CUBEMAP (1 << 2)
#define SCENE_DATA_FLAGS_USE_ROUGHNESS_LIMITER (1 << 3)
#define SCENE_DATA_FLAGS_USE_FOG (1 << 4)
#define SCENE_DATA_FLAGS_USE_UV2_MATERIAL (1 << 5)
#define SCENE_DATA_FLAGS_USE_PANCAKE_SHADOWS (1 << 6)
#define SCENE_DATA_FLAGS_IN_SHADOW_PASS (1 << 7)
#define SCENE_DATA_FLAGS_USE_DEPTH_FOG (1 << 8)
#define SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG (1 << 9)
#define SCENE_DATA_FLAGS_DEBUG_VOLUMETRIC_FOG_TRANSMITTANCE (1 << 10)
#define SCENE_DATA_FLAGS_PEEL_FRONT (1 << 11)
#define SCENE_DATA_FLAGS_PEEL_BEHIND (1 << 12)
#define SCENE_DATA_FLAGS_PEEL_ACTIVE (1 << 13)
#define SCENE_DATA_FLAGS_PEEL_FRONT_COLOR (1 << 14)
#define SCENE_DATA_FLAGS_BAKE_PASS (1 << 15)
#define SCENE_DATA_FLAGS_STOCHASTIC_FILTERING (1 << 16)
#define SCENE_DATA_FLAGS_MOTION_PREVIOUS_VERTEX (1 << 17) // rendering/gpu_driven/motion_previous_vertex
#define SCENE_DATA_FLAGS_RECEIVER_PLANE_BIAS (1 << 18) // rendering/lights_and_shadows/directional_shadow/receiver_plane_bias

struct SceneData {
	mat4 projection_matrix;
	mat4 inv_projection_matrix;
	mat3x4 inv_view_matrix;
	mat3x4 view_matrix;

#ifdef USE_DOUBLE_PRECISION
	vec4 inv_view_precision;
#endif

	// only used for multiview
	mat4 projection_matrix_view[MAX_VIEWS];
	mat4 inv_projection_matrix_view[MAX_VIEWS];
	vec4 eye_offset[MAX_VIEWS];

	// Used for billboards to cast correct shadows.
	mat4 main_cam_inv_view_matrix;

	vec2 viewport_size;
	vec2 screen_pixel_size;

	// Use vec4s because std140 doesn't play nice with vec2s, z and w are wasted.
	vec4 directional_penumbra_shadow_kernel[32];
	vec4 directional_soft_shadow_kernel[32];
	vec4 penumbra_shadow_kernel[32];
	vec4 soft_shadow_kernel[32];

	vec2 shadow_atlas_pixel_size;
	vec2 directional_shadow_pixel_size;

	float radiance_pixel_size;
	float radiance_border_size;
	vec2 reflection_atlas_border_size;

	uint directional_light_count;
	float dual_paraboloid_side;
	float z_far;
	float z_near;

	float roughness_limiter_amount;
	float roughness_limiter_limit;
	float opaque_prepass_threshold;
	uint flags;

	mat3 radiance_inverse_xform;

	vec4 ambient_light_color_energy;

	float ambient_color_sky_mix;
	float fog_density;
	float fog_height;
	float fog_height_density;

	float fog_depth_curve;
	float fog_depth_begin;
	float fog_depth_end;
	float fog_sun_scatter;

	vec3 fog_light_color;
	float fog_aerial_perspective;

	float time;
	float taa_frame_count;
	vec2 taa_jitter;

	float emissive_exposure_normalization;
	float IBL_exposure_normalization;
	uint camera_visible_layers;
	float pass_alpha_multiplier;
	float fog_sky_affect;
	uint frame_number; // Monotonic, unlike taa_frame_count which wraps with the jitter cycle.
	float fog_height_falloff; // 1/m; 0 keeps the legacy height fog.
	float fog_height_start; // m along the ray.

	// SHADOW_TEXEL: a directional shadow pass's texel size in world units (m); 0 in every other pass.
	float shadow_texel;
	// The Mobile renderer's froxel fog lookup (docs/ideas/mobile-volumetric-fog.md); 0 in Forward+, which keeps its own.
	float volumetric_fog_inv_length;
	float volumetric_fog_detail_spread;
	uint volumetric_fog_sampling;

	// Dynamic resolution (docs/ideas/dynamic-resolution.md): the rendered part of the screen-space buffers in UV
	// (render size / internal size); screen UV (the view's 0..1) times it reads them. 1 without dynamic resolution.
	float buffer_uv_scale_x;
	float buffer_uv_scale_y;
	// The Mobile renderer's screen-space ambient occlusion (docs/ideas/mobile-ssao-water.md); 0 in Forward+, which keeps
	// its own.
	float ssao_light_affect;
	float ssao_ao_affect;
	// DISPLACEMENT_SPACING on raster dice draws (INSTANCE_FLAGS_DICED): metres per metre of distance from the main
	// camera, plus a flat term for orthogonal views; 0 when nothing is diced.
	float dice_spacing_per_metre;
	float dice_spacing;
	// Displacement fade (displacement_fade()): scale and bias on the relief's height in pixels, and the metres a pixel
	// spans, per metre of distance and flat (orthogonal views). Scale 0: no fade.
	float dice_fade_scale;
	float dice_fade_bias;
	float dice_pixel_per_metre;
	float dice_pixel;
	// The dicing outside the view (dice_off_view()): how much coarser at most (1 or less: no change), and the tangents
	// between the view axis and its left, top, right and bottom sides.
	float dice_off_view_scale;
	// render_mode thin_shadow_caster: how far (m) a directional shadow pass moves it towards the light; 0 in other passes.
	float thin_caster_push;
	vec4 dice_view_sides;
	// Shadow passes: from a fragment's pixel to the light's own texels (dither_pixel()); 0 in other passes.
	ivec2 dither_origin;
	ivec2 pad_dither;
};

// The pixel a pattern per pixel goes by: the screen's, and in a shadow pass the light's own texel, which is the same in the
// atlas and in a kept layer, and stays in place when a cascade moves with the camera.
vec2 dither_pixel(vec2 p_frag_coord, ivec2 p_origin) {
	return vec2((ivec2(p_frag_coord) + p_origin) & 0x3FFF);
}

// DITHER_COORD: the pixel's centre as FRAGCOORD.xy gives it, and in a shadow pass that of the light's own texel.
vec2 dither_coord(vec2 p_frag_coord, ivec2 p_origin) {
	return p_origin == ivec2(0) ? p_frag_coord : dither_pixel(p_frag_coord, p_origin) + 0.5;
}

// A bake camera (RenderingServer.scenario_bake_material) whose near plane lies behind it, as far as its far plane lies past
// what it is to hold: surfaces in either margin are drawn only where that slab has none, the nearest to it first. The camera's
// own plane is at p_projection[3][2] of the (reversed) depth range, over 1 without a margin.
float bake_margin_depth(float p_depth, mat4 p_projection) {
	return p_projection[3][3] != 0.0 && p_depth > p_projection[3][2] ? 1.0 - p_depth : p_depth;
}

// How much of a displacement of at most p_bound metres is kept at p_distance from the camera: all while the bound spans
// rendering/pathtracing/displacement_fade_start_pixels or more on screen, none from displacement_fade_end_pixels down.
// Right at the camera no point moves by more than half its distance from it. Collision knows nothing of the relief, so an
// eye may stand nearer to a surface than the relief is high; one that never comes nearer than half the way cannot pass it.
float displacement_fade(float p_bound, float p_distance, vec2 p_pixel, vec2 p_fade) {
	float pixel = p_pixel.x * p_distance + p_pixel.y;
	float kept = p_fade.x > 0.0 && pixel > 0.0 ? clamp(p_bound / pixel * p_fade.x + p_fade.y, 0.0, 1.0) : 1.0;
	return p_pixel.x > 0.0 ? min(kept, 0.5 * p_distance / max(p_bound, 1e-6)) : kept; // not in an orthogonal view
}

// How much coarser than the dice rate the ground at p_point (view space) is split for lying outside the view, for
// DISPLACEMENT_SPACING: edge_off_view() in raytracing_dice.glsl for an edge of no length. At least the edges' own
// factor around the point, so the relief is never filtered finer than it is sampled.
float dice_off_view(vec3 p_point, vec4 p_sides, float p_scale) {
	if (p_scale <= 1.0) {
		return 1.0;
	}
	vec4 past = (vec4(-p_point.x, p_point.y, p_point.x, -p_point.y) + p_sides * p_point.z) * inversesqrt(1.0 + p_sides * p_sides);
	float most = max(max(max(past.x, past.y), max(past.z, past.w)), p_point.z);
	return mix(1.0, p_scale, smoothstep(0.1, 0.4, most / max(length(p_point), 1e-4)));
}
