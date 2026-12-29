#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Returns the determinant of a 2x2 matrix.
static inline __attribute__((always_inline))
float spvDet2x2(float a1, float a2, float b1, float b2)
{
    return a1 * b2 - b1 * a2;
}

// Returns the determinant of a 3x3 matrix.
static inline __attribute__((always_inline))
float spvDet3x3(float a1, float a2, float a3, float b1, float b2, float b3, float c1, float c2, float c3)
{
    return a1 * spvDet2x2(b2, b3, c2, c3) - b1 * spvDet2x2(a2, a3, c2, c3) + c1 * spvDet2x2(a2, a3, b2, b3);
}

// Returns the inverse of a matrix, by using the algorithm of calculating the classical
// adjoint and dividing by the determinant. The contents of the matrix are changed.
static inline __attribute__((always_inline))
float4x4 spvInverse4x4(float4x4 m)
{
    float4x4 adj;	// The adjoint matrix (inverse after dividing by determinant)

    // Create the transpose of the cofactors, as the classical adjoint of the matrix.
    adj[0][0] =  spvDet3x3(m[1][1], m[1][2], m[1][3], m[2][1], m[2][2], m[2][3], m[3][1], m[3][2], m[3][3]);
    adj[0][1] = -spvDet3x3(m[0][1], m[0][2], m[0][3], m[2][1], m[2][2], m[2][3], m[3][1], m[3][2], m[3][3]);
    adj[0][2] =  spvDet3x3(m[0][1], m[0][2], m[0][3], m[1][1], m[1][2], m[1][3], m[3][1], m[3][2], m[3][3]);
    adj[0][3] = -spvDet3x3(m[0][1], m[0][2], m[0][3], m[1][1], m[1][2], m[1][3], m[2][1], m[2][2], m[2][3]);

    adj[1][0] = -spvDet3x3(m[1][0], m[1][2], m[1][3], m[2][0], m[2][2], m[2][3], m[3][0], m[3][2], m[3][3]);
    adj[1][1] =  spvDet3x3(m[0][0], m[0][2], m[0][3], m[2][0], m[2][2], m[2][3], m[3][0], m[3][2], m[3][3]);
    adj[1][2] = -spvDet3x3(m[0][0], m[0][2], m[0][3], m[1][0], m[1][2], m[1][3], m[3][0], m[3][2], m[3][3]);
    adj[1][3] =  spvDet3x3(m[0][0], m[0][2], m[0][3], m[1][0], m[1][2], m[1][3], m[2][0], m[2][2], m[2][3]);

    adj[2][0] =  spvDet3x3(m[1][0], m[1][1], m[1][3], m[2][0], m[2][1], m[2][3], m[3][0], m[3][1], m[3][3]);
    adj[2][1] = -spvDet3x3(m[0][0], m[0][1], m[0][3], m[2][0], m[2][1], m[2][3], m[3][0], m[3][1], m[3][3]);
    adj[2][2] =  spvDet3x3(m[0][0], m[0][1], m[0][3], m[1][0], m[1][1], m[1][3], m[3][0], m[3][1], m[3][3]);
    adj[2][3] = -spvDet3x3(m[0][0], m[0][1], m[0][3], m[1][0], m[1][1], m[1][3], m[2][0], m[2][1], m[2][3]);

    adj[3][0] = -spvDet3x3(m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]);
    adj[3][1] =  spvDet3x3(m[0][0], m[0][1], m[0][2], m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]);
    adj[3][2] = -spvDet3x3(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[3][0], m[3][1], m[3][2]);
    adj[3][3] =  spvDet3x3(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2]);

    // Calculate the determinant as a combination of the cofactors of the first row.
    float det = (adj[0][0] * m[0][0]) + (adj[0][1] * m[1][0]) + (adj[0][2] * m[2][0]) + (adj[0][3] * m[3][0]);

    // Divide the classical adjoint matrix by the determinant.
    // If determinant is zero, matrix is not invertable, so leave it unchanged.
    return (det != 0.0f) ? (adj * (1.0f / det)) : m;
}

// Returns the inverse of a matrix, by using the algorithm of calculating the classical
// adjoint and dividing by the determinant. The contents of the matrix are changed.
static inline __attribute__((always_inline))
float3x3 spvInverse3x3(float3x3 m)
{
    float3x3 adj;	// The adjoint matrix (inverse after dividing by determinant)

    // Create the transpose of the cofactors, as the classical adjoint of the matrix.
    adj[0][0] =  spvDet2x2(m[1][1], m[1][2], m[2][1], m[2][2]);
    adj[0][1] = -spvDet2x2(m[0][1], m[0][2], m[2][1], m[2][2]);
    adj[0][2] =  spvDet2x2(m[0][1], m[0][2], m[1][1], m[1][2]);

    adj[1][0] = -spvDet2x2(m[1][0], m[1][2], m[2][0], m[2][2]);
    adj[1][1] =  spvDet2x2(m[0][0], m[0][2], m[2][0], m[2][2]);
    adj[1][2] = -spvDet2x2(m[0][0], m[0][2], m[1][0], m[1][2]);

    adj[2][0] =  spvDet2x2(m[1][0], m[1][1], m[2][0], m[2][1]);
    adj[2][1] = -spvDet2x2(m[0][0], m[0][1], m[2][0], m[2][1]);
    adj[2][2] =  spvDet2x2(m[0][0], m[0][1], m[1][0], m[1][1]);

    // Calculate the determinant as a combination of the cofactors of the first row.
    float det = (adj[0][0] * m[0][0]) + (adj[0][1] * m[1][0]) + (adj[0][2] * m[2][0]);

    // Divide the classical adjoint matrix by the determinant.
    // If determinant is zero, matrix is not invertable, so leave it unchanged.
    return (det != 0.0f) ? (adj * (1.0f / det)) : m;
}

struct m_ShoreTrain
{
    float m_th;
    float m_height;
    float m_amp;
    float m_k;
    float2 m_g;
    float m_brk;
    float m_vary;
    float m_steep;
    float m_drop_w;
    float m_skew;
    float m_front;
    float m_q;
    float m_hor;
};

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;
constant uint pso_sc_packed_3_tmp [[function_constant(4)]];
constant uint pso_sc_packed_3 = is_function_constant_defined(pso_sc_packed_3_tmp) ? pso_sc_packed_3_tmp : 0u;

struct InstanceData
{
    float3x4 transform;
    float4 compressed_aabb_position_pad;
    packed_float3 compressed_aabb_size_pad;
    uint material_feedback_index;
    float4 uv_scale;
    uint flags;
    uint instance_uniforms_ofs;
    uint gi_offset;
    uint layer_mask;
    float3x4 prev_transform;
    float4 lightmap_uv_scale;
    uint2 reflection_probes;
    uint2 omni_lights;
    uint2 spot_lights;
    uint2 area_lights;
    uint2 decals;
    uint2 padding;
};

struct InstanceDataBuffer
{
    InstanceData data[1];
};

struct DrawCall
{
    uint uv_offset;
    uint instance_index;
    uint multimesh_motion_vectors_current_offset;
    uint multimesh_motion_vectors_previous_offset;
    uint assembly;
    uint assembly_band_base;
    uint assembly_band_parts;
};

struct CullLists
{
    uint data[1];
};

struct SceneData
{
    float4x4 projection_matrix;
    float4x4 inv_projection_matrix;
    float3x4 inv_view_matrix;
    float3x4 view_matrix;
    float4x4 projection_matrix_view[2];
    float4x4 inv_projection_matrix_view[2];
    float4 eye_offset[2];
    float4x4 main_cam_inv_view_matrix;
    float2 viewport_size;
    float2 screen_pixel_size;
    float4 directional_penumbra_shadow_kernel[32];
    float4 directional_soft_shadow_kernel[32];
    float4 penumbra_shadow_kernel[32];
    float4 soft_shadow_kernel[32];
    float2 shadow_atlas_pixel_size;
    float2 directional_shadow_pixel_size;
    float radiance_pixel_size;
    float radiance_border_size;
    float2 reflection_atlas_border_size;
    uint directional_light_count;
    float dual_paraboloid_side;
    float z_far;
    float z_near;
    float roughness_limiter_amount;
    float roughness_limiter_limit;
    float opaque_prepass_threshold;
    uint flags;
    float3x3 radiance_inverse_xform;
    float4 ambient_light_color_energy;
    float ambient_color_sky_mix;
    float fog_density;
    float fog_height;
    float fog_height_density;
    float fog_depth_curve;
    float fog_depth_begin;
    float fog_depth_end;
    float fog_sun_scatter;
    packed_float3 fog_light_color;
    float fog_aerial_perspective;
    float time;
    float taa_frame_count;
    float2 taa_jitter;
    float emissive_exposure_normalization;
    float IBL_exposure_normalization;
    uint camera_visible_layers;
    float pass_alpha_multiplier;
    float fog_sky_affect;
    uint frame_number;
    float fog_height_falloff;
    float fog_height_start;
    float shadow_texel;
    float volumetric_fog_inv_length;
    float volumetric_fog_detail_spread;
    uint volumetric_fog_sampling;
    float buffer_uv_scale_x;
    float buffer_uv_scale_y;
    float ssao_light_affect;
    float ssao_ao_affect;
    float dice_spacing_per_metre;
    float dice_spacing;
    float dice_fade_scale;
    float dice_fade_bias;
    float dice_pixel_per_metre;
    float dice_pixel;
    float dice_off_view_scale;
    float thin_caster_push;
    float4 dice_view_sides;
    int2 dither_origin;
    int2 pad_dither;
};

struct SceneDataBlock
{
    SceneData data;
    SceneData prev_data;
};

struct MaterialUniforms
{
    float m_choppiness;
    float m_foam_crest_threshold;
    float m_roller_strength;
    float2 m_roller_dir;
    uint m_per_pixel_normals;
    float2 m_ripple_domain_size;
    float2 m_ocean_domain_size;
    int m_wave_cascade_count;
    float2 m_cascade_domain_1;
    float2 m_cascade_domain_2;
    float2 m_cascade_domain_3;
    uint m_detail_enabled;
    uint m_detail_geometry;
    float m_mesh_near_step;
    float m_mesh_growth;
    float m_mesh_core_step;
    uint m_mesh_open;
    float m_mesh_core_half;
    float2 m_detail_domain;
    float m_detail_texel;
    float m_detail_k_min;
    float m_detail_variance;
    float m_far_filter;
    float4 m_cascade_k_lo;
    float4 m_cascade_k_hi;
    float4 m_cascade_variance;
    packed_float3 m_bubble_color;
    float m_bubble_strength;
    float m_bubble_depth;
    float m_bubble_scattering;
    uint m_shore_waves_enabled;
    float2 m_shore_wave_omega;
    float m_shore_curl;
    float m_shore_groups;
    float2 m_grid_center;
    uint m_open_sea_beyond;
    float2 m_mesh_offset;
    float4 m_wake_rect_0;
    float4 m_wake_rect_1;
    float4 m_wake_rect_2;
    float4 m_wake_rect_3;
    float4 m_body_foam_rect;
    float m_water_level;
    float m_water_time;
    float4 m_water_color;
    float3 m_pathtraced_absorption;
    float3 m_sediment_absorption;
    float3 m_pathtraced_scattering;
    packed_float3 m_sediment_scattering;
    float m_pathtraced_scattering_anisotropy;
    float m_pathtraced_roughness;
    float m_pathtraced_glint_roughness;
    float4 m_foam_color;
    float m_foam_breakup;
    float m_foam_detail_scale;
    float m_foam_crisp;
    float m_foam_relief;
    float m_foam_grain_tilt;
    float m_foam_streaks;
    float2 m_foam_streak_dir;
    float m_shore_foam_strength;
    float m_shore_foam_breakup;
    float m_wave_reflection;
    uint m_wave_shelter;
    uint m_contact_foam_on;
    float2 m_contact_center;
    float m_contact_extent;
    float m_contact_foam_width;
    float m_contact_foam_strength;
    float m_contact_wave_height;
    float4 m_shallow_color;
    float m_shallow_tint;
    float m_shore_edge_softness;
    float m_swash_reach;
    float m_swash_film_thickness;
    float m_swash_edge_breakup;
    float m_shore_detail_scale;
    float4 m_wet_sand_color;
    float m_swash_wave_height;
    float m_shore_rim_strength;
    float m_shore_wave_activity;
    int m_water_clip_count;
    float4 m_water_clip_bounds;
    uint m_underwater_active;
    uint m_underwater_camera_below;
    float3 m_underwater_sun_direction;
    float3 m_underwater_sun_irradiance;
    packed_float3 m_underwater_sky_radiance;
    float m_underwater_meniscus;
    uint m_underwater_caustic_shafts;
    int m_uw_lamp_count;
    float4 m_uw_lamp_pos[4];
    float4 m_uw_lamp_dir[4];
    float4 m_uw_lamp_color[4];
    float4 m_uw_lamp_rim[4];
    uint m_weather_rain_rect;
    uint m_weather_rain_lies;
    uint m_weather_precip_phase;
    uint m_weather_warm_nose;
    uint m_weather_rain_fallback;
    uint m_rain_rings;
    uint m_rain_possible;
    uint m_weather_map_rect;
    uint m_weather_wind_info;
    uint m_weather_shelter_rect;
    uint m_weather_patch_info;
    uint m_weather_eddy_info;
    uint m_weather_eddy_scale;
    uint m_weather_ground_height;
    uint m_weather_vortex_0;
    uint m_weather_vortex_1;
    uint m_weather_vortex_2;
    uint m_weather_vortex_3;
    uint m_weather_vortex_up;
    uint m_weather_gust_front_0a;
    uint m_weather_gust_front_0b;
    uint m_weather_gust_front_0c;
    uint m_weather_gust_front_1a;
    uint m_weather_gust_front_1b;
    uint m_weather_gust_front_1c;
    uint m_weather_gust_front_2a;
    uint m_weather_gust_front_2b;
    uint m_weather_gust_front_2c;
    uint m_weather_gust_front_3a;
    uint m_weather_gust_front_3b;
    uint m_weather_gust_front_3c;
    uint m_weather_terrain_rect;
    uint m_weather_terrain_info;
    uint m_cats_paws;
    uint m_weather_possible;
    uint m_raster_reflections;
    float m_raster_sky_energy;
    float3 m_raster_sun_travel;
    float3 m_raster_sun_irradiance;
    packed_float3 m_raster_sky_irradiance;
    int m_raster_lamp_count;
    float4 m_raster_lamp_pos[4];
    float4 m_raster_lamp_dir[4];
    float4 m_raster_lamp_color[4];
    float4 m_raster_lamp_rim[4];
    uint m_clear_water;
    uint m_screen_reflections;
    uint m_caustics_on;
    float3 m_caustics_origin;
    float3 m_caustics_right;
    packed_float3 m_caustics_up;
    float m_caustics_half_extent;
    float m_caustics_ref_depth;
    float m_caustics_grid_half;
    uint m_wave_shadows;
    float m_surface_top;
    float m_wake_top;
    float m_crest_glow;
    float m_crest_sigma;
    uint m_flow_baked;
    float2 m_current;
    float m_flow_period;
    uint m_flow_foam_live;
    uint m_flow_advected;
    uint m_plume_enabled;
    uint m_tile_blend;
    uint m_shore_ground_on;
    uint m_rt_full_anyhit;
    float4 m_shore_ground_rect;
};

struct Transforms
{
    float4 data[1];
};

struct AssemblyParts
{
    float4 data[1];
};

constant uint pso_sc_packed_1_tmp [[function_constant(1)]];
constant uint pso_sc_packed_1 = is_function_constant_defined(pso_sc_packed_1_tmp) ? pso_sc_packed_1_tmp : 0u;
constant float pso_sc_packed_2_tmp [[function_constant(2)]];
constant float pso_sc_packed_2 = is_function_constant_defined(pso_sc_packed_2_tmp) ? pso_sc_packed_2_tmp : 2.0;
constant bool sc_emulate_point_size_tmp [[function_constant(3)]];
constant bool sc_emulate_point_size = is_function_constant_defined(sc_emulate_point_size_tmp) ? sc_emulate_point_size_tmp : false;

struct LightData
{
    packed_float3 position;
    float inv_radius;
    packed_float3 direction;
    float size;
    packed_float3 color;
    float attenuation;
    packed_float3 area_width;
    float cone_attenuation;
    packed_float3 area_height;
    float cone_angle;
    float specular_amount;
    float shadow_opacity;
    float shadow_near_scale;
    float pad;
    float4 atlas_rect;
    float4x4 shadow_matrix;
    float shadow_bias;
    float shadow_normal_bias;
    float transmittance_bias;
    float soft_shadow_size;
    float soft_shadow_scale;
    uint mask;
    float volumetric_fog_energy;
    uint bake_mode;
    float4 projector_rect;
};

struct OmniLights
{
    LightData data[1];
};

struct SpotLights
{
    LightData data[1];
};

struct AreaLights
{
    LightData data[1];
};

struct ReflectionData
{
    packed_float3 box_extents;
    float index;
    packed_float3 box_offset;
    uint mask;
    packed_float3 ambient;
    float intensity;
    float blend_distance;
    uint exterior;
    uint box_project;
    uint ambient_mode;
    float exposure_normalization;
    float pad0;
    float pad1;
    float pad2;
    float4x4 local_matrix;
};

struct ReflectionProbeData
{
    ReflectionData data[1];
};

struct DirectionalLightData
{
    packed_float3 direction;
    float energy;
    packed_float3 color;
    float size;
    float specular;
    uint mask;
    float softshadow_angle;
    float soft_shadow_scale;
    uint blend_splits;
    float shadow_opacity;
    float fade_from;
    float fade_to;
    uint2 pad;
    uint bake_mode;
    float volumetric_fog_energy;
    float4 shadow_bias;
    float4 shadow_normal_bias;
    float4 shadow_transmittance_bias;
    float4 shadow_z_range;
    float4 shadow_soft_reach;
    float4 shadow_split_offsets;
    float4x4 shadow_matrix1;
    float4x4 shadow_matrix2;
    float4x4 shadow_matrix3;
    float4x4 shadow_matrix4;
    float2 uv_scale1;
    float2 uv_scale2;
    float2 uv_scale3;
    float2 uv_scale4;
    float4 projector_rect;
    float4 projector_u;
    float4 projector_v;
    float4 volume_shadow_u;
    float4 volume_shadow_v;
    float4 volume_shadow_w;
    float4 smoke_shadow_u;
    float4 smoke_shadow_v;
    float4 smoke_shadow_w;
    float4 smoke_shadow_params;
};

struct DirectionalLights
{
    DirectionalLightData data[8];
};

struct Lightmap
{
    float3x3 normal_xform;
    float2 light_texture_size;
    float exposure_normalization;
    uint flags;
};

struct Lightmaps
{
    Lightmap data[1];
};

struct LightmapCapture
{
    float4 sh[9];
};

struct LightmapCaptures
{
    LightmapCapture data[1];
};

struct DecalData
{
    float4x4 xform;
    packed_float3 inv_extents;
    float albedo_mix;
    float4 albedo_rect;
    float4 normal_rect;
    float4 orm_rect;
    float4 emission_rect;
    float4 modulate;
    float emission_energy;
    uint mask;
    float upper_fade;
    float lower_fade;
    float3x4 normal_xform;
    packed_float3 normal;
    float normal_fade;
};

struct Decals
{
    DecalData data[1];
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct CloudSkyDataBlock
{
    float4 rect;
    float4 info;
};

struct MaterialFeedbackBuffer
{
    uint data[1];
};

struct PageFeedbackBuffer
{
    uint data[1];
};

struct SDFVoxelGICascadeData
{
    packed_float3 position;
    float to_probe;
    packed_int3 probe_world_offset;
    float to_cell;
    packed_float3 pad;
    float exposure_normalization;
};

struct SDFGI
{
    packed_float3 grid_size;
    uint max_cascades;
    uint use_occlusion;
    int probe_axis_size;
    float probe_to_uvw;
    float normal_bias;
    packed_float3 lightprobe_tex_pixel_size;
    float energy;
    packed_float3 lightprobe_uv_offset;
    float y_mult;
    packed_float3 occlusion_clamp;
    uint pad3;
    packed_float3 occlusion_renormalize;
    uint pad4;
    packed_float3 cascade_probe_size;
    uint pad5;
    SDFVoxelGICascadeData cascades[8];
};

struct InstanceStates
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    sampler shadow_sampler [[id(0)]];
    const device OmniLights* omni_lights [[id(1)]];
    const device SpotLights* spot_lights [[id(2)]];
    const device AreaLights* area_lights [[id(3)]];
    const device ReflectionProbeData* reflections [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    const device Lightmaps* lightmaps [[id(6)]];
    const device LightmapCaptures* lightmap_captures [[id(7)]];
    texture2d<float> decal_atlas [[id(8)]];
    texture2d<float> decal_atlas_srgb [[id(9)]];
    const device Decals* decals [[id(10)]];
    const device GlobalShaderUniformData* global_shader_uniforms [[id(11)]];
    sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(12)]];
    texture2d<float> ltc_lut1 [[id(13)]];
    sampler ltc_lut1Smplr [[id(14)]];
    texture2d<float> ltc_lut2 [[id(15)]];
    sampler ltc_lut2Smplr [[id(16)]];
    texture2d<float> area_light_atlas [[id(17)]];
    constant SDFGI* sdfgi [[id(18)]];
    texture3d<float> volume_shadow_texture [[id(19)]];
    texture2d<float> smoke_shadow_a [[id(20)]];
    texture2d<float> smoke_shadow_b [[id(21)]];
    texture2d<float> cloud_sky_texture [[id(22)]];
    constant CloudSkyDataBlock* cloud_sky_data [[id(23)]];
};

struct spvDescriptorSetBuffer1
{
    constant SceneDataBlock* scene_data_block [[id(0)]];
    const device InstanceDataBuffer* instances [[id(1)]];
    texture2d<float> radiance_octmap [[id(2)]];
    texture2d_array<float> reflection_atlas [[id(3)]];
    texture2d<float> shadow_atlas [[id(4)]];
    texture2d<float> directional_shadow_atlas [[id(5)]];
    array<texture2d_array<float>, 16> lightmap_textures [[id(6)]];
    texture2d<float> depth_buffer [[id(22)]];
    texture2d<float> color_buffer [[id(23)]];
    sampler decal_sampler [[id(24)]];
    sampler light_projector_sampler [[id(25)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(26)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(27)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(28)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(29)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(30)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(31)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(32)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(33)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(34)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(35)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(36)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(37)]];
    const device MaterialFeedbackBuffer* material_feedback [[id(38)]];
    texture3d<float> volumetric_fog_texture [[id(39)]];
    texture2d_array<float> volumetric_fog_noise [[id(40)]];
    texture2d<float> ao_buffer [[id(41)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(42)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(43)]];
    const device CullLists* cull_lists [[id(44)]];
    const device PageFeedbackBuffer* page_feedback_buffer [[id(45)]];
    texture2d<float> screen_space_shadow [[id(46)]];
};

struct spvDescriptorSetBuffer2
{
    const device Transforms* transforms [[id(0)]];
    const device InstanceStates* instance_states [[id(1)]];
    const device AssemblyParts* assembly_parts [[id(2)]];
};

struct spvDescriptorSetBuffer3
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_ripple_height_tex [[id(1)]];
    texture2d<float> m_ocean_height_tex [[id(2)]];
    texture2d<float> m_ocean_fade_tex [[id(3)]];
    texture2d<float> m_ocean_disp_tex [[id(4)]];
    texture2d<float> m_ocean_deriv_tex [[id(5)]];
    texture2d<float> m_cascade_height_1 [[id(6)]];
    texture2d<float> m_cascade_height_2 [[id(7)]];
    texture2d<float> m_cascade_height_3 [[id(8)]];
    texture2d<float> m_cascade_disp_1 [[id(9)]];
    texture2d<float> m_cascade_disp_2 [[id(10)]];
    texture2d<float> m_cascade_disp_3 [[id(11)]];
    texture2d<float> m_cascade_deriv_1 [[id(12)]];
    texture2d<float> m_cascade_deriv_2 [[id(13)]];
    texture2d<float> m_cascade_deriv_3 [[id(14)]];
    texture2d<float> m_cascade_foam_1 [[id(15)]];
    texture2d<float> m_cascade_foam_2 [[id(16)]];
    texture2d<float> m_cascade_foam_3 [[id(17)]];
    texture2d<float> m_detail_deriv_tex [[id(18)]];
    texture2d<float> m_detail_height_tex [[id(19)]];
    texture2d<float> m_detail_disp_tex [[id(20)]];
    texture2d<float> m_shore_wave_tex_a [[id(21)]];
    texture2d<float> m_shore_wave_tex_b [[id(22)]];
    texture2d<float> m_shore_wave_tex_c [[id(23)]];
    texture2d<float> m_wake_height_0 [[id(24)]];
    texture2d<float> m_wake_height_1 [[id(25)]];
    texture2d<float> m_wake_height_2 [[id(26)]];
    texture2d<float> m_wake_height_3 [[id(27)]];
    texture2d<float> m_body_foam_tex [[id(28)]];
    texture2d<float> m_ocean_foam_tex [[id(29)]];
    texture2d<float> m_shore_foam_tex [[id(30)]];
    texture2d<float> m_contact_foam_tex [[id(31)]];
    texture2d<float> m_shore_depth_tex [[id(32)]];
    texture2d<float> m_swash_tex [[id(33)]];
    texture2d<float> m_water_clip_tex [[id(34)]];
    texture2d<float> m_weather_rain_map [[id(35)]];
    texture2d<float> m_weather_wind_map [[id(36)]];
    texture2d<float> m_weather_gusts [[id(37)]];
    texture2d<float> m_weather_shelter_map [[id(38)]];
    texture2d<float> m_weather_terrain_map [[id(39)]];
    texture2d<float> m_raster_sky_panorama [[id(40)]];
    texture2d<float> m_wf_lattice [[id(41)]];
    texture2d<float> m_wf_fbm_table [[id(42)]];
    texture2d_array<float> m_wf_table [[id(43)]];
    texture2d<float> m_caustics_tex [[id(44)]];
    texture2d<float> m_flow_tex [[id(45)]];
    texture2d<float> m_flow_offset_tex [[id(46)]];
    texture2d<float> m_plume_tex [[id(47)]];
    texture2d<float> m_shore_ground_tex [[id(48)]];
};

struct main0_out
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float4 color_interp [[user(locn2)]];
    uint record_fade_interp [[user(locn10)]];
    float4 screen_position [[user(locn12)]];
    float4 prev_screen_position [[user(locn13)]];
    float4 m_v_normal_shore [[user(locn15)]];
    float4 m_v_state [[user(locn16)]];
    float4 m_v_xz [[user(locn17)]];
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float4 color_attrib [[attribute(3)]];
    float4 previous_vertex_attrib [[attribute(12)]];
    float4 previous_normal_attrib [[attribute(13)]];
};

static inline __attribute__((always_inline))
uint sc_packed_0()
{
    return pso_sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_multimesh()
{
    return ((sc_packed_0() >> uint(12)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_packed_3()
{
    return pso_sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_assembly()
{
    return (sc_packed_3() & 1048576u) != 0u;
}

static inline __attribute__((always_inline))
void cull_list_resolve(thread float& global_shadow_texel, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, thread uint& gl_InstanceIndex, const device InstanceDataBuffer& instances, constant DrawCall& draw_call, const device CullLists& cull_lists, thread int& vertex_instance_index, thread uint& record_fade_interp, constant SceneDataBlock& scene_data_block)
{
    uint record_slot = uint(int(gl_InstanceIndex));
    uint _470;
    if (sc_multimesh())
    {
        _470 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _470 = 0u;
    }
    uint cull_list = _470;
    uint _496;
    if (sc_assembly())
    {
        _496 = draw_call.assembly & 16777215u;
    }
    else
    {
        _496 = 0u;
    }
    uint parts = _496;
    if (parts != 0u)
    {
        bool _511 = cull_list != 0u;
        bool _518;
        if (_511)
        {
            _518 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _518 = _511;
        }
        if (_518)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _562;
    if (cull_list != 0u)
    {
        _562 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _562 = 0u;
    }
    uint entry = _562;
    uint _577;
    if (cull_list != 0u)
    {
        _577 = entry & 16777215u;
    }
    else
    {
        _577 = record_slot;
    }
    vertex_instance_index = int(_577);
    record_fade_interp = entry >> 24u;
    float _593;
    if (cull_list != 0u)
    {
        _593 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _593 = 0.0;
    }
    global_shadow_texel = _593;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _356 = v;
    float3 _361 = v;
    float2 _363 = _361.xy + ((-sign(_356.xy)) * t);
    v.x = _363.x;
    v.y = _363.y;
    return fast::normalize(v);
}

static inline __attribute__((always_inline))
void axis_angle_to_tbn(thread const float3& axis, thread const float& angle, thread float3& tangent, thread float3& binormal, thread float3& normal)
{
    float c = cos(angle);
    float s = sin(angle);
    float3 omc_axis = axis * (1.0 - c);
    float3 s_axis = axis * s;
    tangent = (omc_axis.xxx * axis) + float3(c, -s_axis.z, s_axis.y);
    binormal = (omc_axis.yyy * axis) + float3(s_axis.z, c, -s_axis.x);
    normal = (omc_axis.zzz * axis) + float3(-s_axis.y, s_axis.x, c);
}

static inline __attribute__((always_inline))
void _unpack_vertex_attributes(thread const float4& p_vertex_in, thread const float3& p_compressed_aabb_position, thread const float3& p_compressed_aabb_size, thread const float4& p_normal_in, thread float3& r_normal, thread float3& r_tangent, thread float3& r_binormal, thread float3& r_vertex)
{
    r_vertex = (p_vertex_in.xyz * p_compressed_aabb_size) + p_compressed_aabb_position;
    float2 param = (p_normal_in.xy * 2.0) - float2(1.0);
    r_normal = oct_to_vec3(param);
    bool _3786 = p_normal_in.z > 0.0;
    bool _3793;
    if (!_3786)
    {
        _3793 = p_normal_in.w < 1.0;
    }
    else
    {
        _3793 = _3786;
    }
    float binormal_sign;
    if (_3793)
    {
        float2 signed_tangent_attrib = (p_normal_in.zw * 2.0) - float2(1.0);
        float2 param_1 = float2(signed_tangent_attrib.x, (abs(signed_tangent_attrib.y) * 2.0) - 1.0);
        r_tangent = oct_to_vec3(param_1);
        binormal_sign = sign(signed_tangent_attrib.y);
        r_binormal = fast::normalize(cross(r_normal, r_tangent) * binormal_sign);
    }
    else
    {
        float angle = p_vertex_in.w;
        binormal_sign = (angle > 0.5) ? 1.0 : (-1.0);
        angle = abs((angle * 2.0) - 1.0) * 3.1415927410125732421875;
        float3 axis = r_normal;
        float3 param_2 = axis;
        float param_3 = angle;
        float3 param_4;
        float3 param_5;
        float3 param_6;
        axis_angle_to_tbn(param_2, param_3, param_4, param_5, param_6);
        r_tangent = param_4;
        r_binormal = param_5;
        r_normal = param_6;
        r_binormal *= binormal_sign;
    }
}

static inline __attribute__((always_inline))
bool sc_multimesh_format_2d()
{
    return ((sc_packed_0() >> uint(13)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_color()
{
    return ((sc_packed_0() >> uint(14)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_custom_data()
{
    return ((sc_packed_0() >> uint(15)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint multimesh_stride()
{
    uint stride = uint(sc_multimesh_format_2d() ? 2 : 3);
    stride += uint(int(sc_multimesh_has_color()));
    stride += uint(int(sc_multimesh_has_custom_data()));
    return stride;
}

static inline __attribute__((always_inline))
float m_beyond_w(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    float2 m_a = abs((m_world_xz - material.m_grid_center) / material.m_ripple_domain_size);
    float _1072;
    if (material.m_open_sea_beyond != 0u)
    {
        _1072 = smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_a.x, m_a.y));
    }
    else
    {
        _1072 = 0.0;
    }
    return _1072;
}

static inline __attribute__((always_inline))
float m_lee_at(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    bool _1093;
    if (!true)
    {
        _1093 = !(material.m_wave_shelter != 0u);
    }
    else
    {
        _1093 = true;
    }
    if (_1093)
    {
        return 1.0;
    }
    return 1.0;
}

static inline __attribute__((always_inline))
float m_fade_r(thread const float2& m_world_xz, thread const float2& m_cuv_r, constant MaterialUniforms& material, texture2d<float> m_ocean_fade_tex, sampler SAMPLER_LINEAR_CLAMP)
{
    float m_fade = m_ocean_fade_tex.sample(SAMPLER_LINEAR_CLAMP, m_cuv_r, level(0.0)).x;
    float2 param = m_world_xz;
    float2 param_1 = m_world_xz;
    return mix(m_fade, 1.0, m_beyond_w(param, material)) * m_lee_at(param_1, material);
}

static inline __attribute__((always_inline))
float2 m_flow_at(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    float2 m_rel = m_world_xz - material.m_grid_center;
    float2 m_a = abs(m_rel / material.m_ripple_domain_size);
    float2 m_cuv = fast::clamp((m_rel / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float m_outside = smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_a.x, m_a.y));
    float2 m_f = material.m_current;
    return m_f;
}

static inline __attribute__((always_inline))
float m_flow_hash(thread const float2& m_p)
{
    float3 m_p3 = fract(m_p.xyx * 0.103100001811981201171875);
    m_p3 += float3(dot(m_p3, m_p3.yzx + float3(33.3300018310546875)));
    return fract((m_p3.x + m_p3.y) * m_p3.z);
}

static inline __attribute__((always_inline))
float m_flow_value_noise(thread const float2& m_p)
{
    float2 m_i = floor(m_p);
    float2 m_f = fract(m_p);
    float2 m_u = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 param = m_i;
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 param_3 = m_i + float2(1.0);
    return mix(mix(m_flow_hash(param), m_flow_hash(param_1), m_u.x), mix(m_flow_hash(param_2), m_flow_hash(param_3), m_u.x), m_u.y);
}

static inline __attribute__((always_inline))
float m_flow_phases(thread const float2& m_world_xz, thread float4& m_r_offsets, constant MaterialUniforms& material)
{
    float2 param = m_world_xz;
    float2 m_f = m_flow_at(param, material);
    m_r_offsets = float4(0.0);
    if (dot(m_f, m_f) < 9.9999999392252902907785028219223e-09)
    {
        return 1.0;
    }
    float2 param_1 = m_world_xz * 0.0500000007450580596923828125;
    float m_t = (material.m_water_time / fast::max(material.m_flow_period, 0.0500000007450580596923828125)) + m_flow_value_noise(param_1);
    float m_p_a = fract(m_t);
    float m_p_b = fract(m_t + 0.5);
    m_r_offsets = (m_f.xyxy * (float2(m_p_a, m_p_b).xxyy - float4(0.5))) * material.m_flow_period;
    return 1.0 - abs(1.0 - (2.0 * m_p_a));
}

static inline __attribute__((always_inline))
void m_tb_triangle(thread const float2& m_p, thread float2& m_v0, thread float2& m_v1, thread float2& m_v2, thread float3& m_w)
{
    float2 m_sk = float2(m_p.x - (m_p.y * 0.57735025882720947265625), m_p.y * 1.1547005176544189453125);
    float2 m_b = floor(m_sk);
    float2 m_f = m_sk - m_b;
    float m_z = (1.0 - m_f.x) - m_f.y;
    if (m_z > 0.0)
    {
        m_w = float3(m_z, m_f.y, m_f.x);
        m_v0 = m_b;
        m_v1 = m_b + float2(0.0, 1.0);
        m_v2 = m_b + float2(1.0, 0.0);
    }
    else
    {
        m_w = float3(-m_z, 1.0 - m_f.y, 1.0 - m_f.x);
        m_v0 = m_b + float2(1.0);
        m_v1 = m_b + float2(1.0, 0.0);
        m_v2 = m_b + float2(0.0, 1.0);
    }
}

static inline __attribute__((always_inline))
float2 m_tb_offset(thread const float2& m_v)
{
    uint2 m_q = uint2(int2(m_v) + int2(32768));
    uint m_h = (m_q.x * 1597334677u) ^ (m_q.y * 3812015801u);
    m_h = (m_h ^ (m_h >> 16u)) * 2246822519u;
    m_h = (m_h ^ (m_h >> 13u)) * 3266489917u;
    m_h ^= (m_h >> 16u);
    return float2(float(m_h & 65535u), float(m_h >> 16u)) * 1.52587890625e-05;
}

static inline __attribute__((always_inline))
float4 m_tb_tex(texture2d<float> m_tex, thread const float2& m_uv, thread const bool& m_on, sampler SAMPLER_LINEAR_REPEAT)
{
    if (!m_on)
    {
        return m_tex.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0));
    }
    float2 param = m_uv * 2.0;
    float2 param_1;
    float2 param_2;
    float2 param_3;
    float3 param_4;
    m_tb_triangle(param, param_1, param_2, param_3, param_4);
    float2 m_v0 = param_1;
    float2 m_v1 = param_2;
    float2 m_v2 = param_3;
    float3 m_w = param_4;
    float2 param_5 = m_v0;
    float2 param_6 = m_v1;
    float2 param_7 = m_v2;
    float4 m_s = ((m_tex.sample(SAMPLER_LINEAR_REPEAT, (m_uv + m_tb_offset(param_5)), level(0.0)) * m_w.x) + (m_tex.sample(SAMPLER_LINEAR_REPEAT, (m_uv + m_tb_offset(param_6)), level(0.0)) * m_w.y)) + (m_tex.sample(SAMPLER_LINEAR_REPEAT, (m_uv + m_tb_offset(param_7)), level(0.0)) * m_w.z);
    return m_s * rsqrt(dot(m_w, m_w));
}

static inline __attribute__((always_inline))
float4 m_wave_tex(texture2d<float> m_tex, thread const float2& m_p_domain, thread const float2& m_world_xz, thread const bool& m_tb, thread const float4& m_o, thread const float& m_w, sampler SAMPLER_LINEAR_REPEAT)
{
    float2 m_uv = (m_world_xz / m_p_domain) + float2(0.5);
    if (m_w >= 1.0)
    {
        float2 param = m_uv;
        bool param_1 = m_tb;
        return m_tb_tex(m_tex, param, param_1, SAMPLER_LINEAR_REPEAT);
    }
    float2 param_2 = m_uv - (m_o.xy / m_p_domain);
    bool param_3 = m_tb;
    float2 param_4 = m_uv - (m_o.zw / m_p_domain);
    bool param_5 = m_tb;
    return (m_tb_tex(m_tex, param_2, param_3, SAMPLER_LINEAR_REPEAT) * m_w) + (m_tb_tex(m_tex, param_4, param_5, SAMPLER_LINEAR_REPEAT) * (1.0 - m_w));
}

static inline __attribute__((always_inline))
bool m_cascade_blends(thread const float2& m_p_domain, constant MaterialUniforms& material)
{
    bool _632 = material.m_tile_blend != 0u;
    bool _642;
    if (_632)
    {
        _642 = m_p_domain.x < (material.m_ocean_domain_size.x * 1.0099999904632568359375);
    }
    else
    {
        _642 = _632;
    }
    return _642;
}

static inline __attribute__((always_inline))
float4 m_ocean_disp_all_inc(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_disp_tex, texture2d<float> m_cascade_disp_1, texture2d<float> m_cascade_disp_2, texture2d<float> m_cascade_disp_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _3021 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3021;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    float4 m_v = m_wave_tex(m_ocean_disp_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT);
    if (material.m_wave_cascade_count > 1)
    {
        float2 param_7 = material.m_cascade_domain_1;
        float2 param_8 = material.m_cascade_domain_1;
        float2 param_9 = m_world_xz;
        bool param_10 = m_cascade_blends(param_7, material);
        float4 param_11 = m_o;
        float param_12 = m_w;
        m_v += m_wave_tex(m_cascade_disp_1, param_8, param_9, param_10, param_11, param_12, SAMPLER_LINEAR_REPEAT);
    }
    if (material.m_wave_cascade_count > 2)
    {
        float2 param_13 = material.m_cascade_domain_2;
        float2 param_14 = material.m_cascade_domain_2;
        float2 param_15 = m_world_xz;
        bool param_16 = m_cascade_blends(param_13, material);
        float4 param_17 = m_o;
        float param_18 = m_w;
        m_v += m_wave_tex(m_cascade_disp_2, param_14, param_15, param_16, param_17, param_18, SAMPLER_LINEAR_REPEAT);
    }
    if (material.m_wave_cascade_count > 3)
    {
        float2 param_19 = material.m_cascade_domain_3;
        float2 param_20 = material.m_cascade_domain_3;
        float2 param_21 = m_world_xz;
        bool param_22 = m_cascade_blends(param_19, material);
        float4 param_23 = m_o;
        float param_24 = m_w;
        m_v += m_wave_tex(m_cascade_disp_3, param_20, param_21, param_22, param_23, param_24, SAMPLER_LINEAR_REPEAT);
    }
    return m_v;
}

static inline __attribute__((always_inline))
float m_reflect_at(thread const float2& m_world_xz, thread float2& m_r_m, thread float2& m_r_n, constant MaterialUniforms& material)
{
    m_r_m = m_world_xz;
    m_r_n = float2(0.0);
    bool _3119;
    if (!true)
    {
        _3119 = material.m_wave_reflection <= 0.0;
    }
    else
    {
        _3119 = true;
    }
    if (_3119)
    {
        return 0.0;
    }
    return 0.0;
}

static inline __attribute__((always_inline))
float4 m_ocean_deriv_all_inc(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _2926 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _2926;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    float4 m_v = m_wave_tex(m_ocean_deriv_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT);
    if (material.m_wave_cascade_count > 1)
    {
        float2 param_7 = material.m_cascade_domain_1;
        float2 param_8 = material.m_cascade_domain_1;
        float2 param_9 = m_world_xz;
        bool param_10 = m_cascade_blends(param_7, material);
        float4 param_11 = m_o;
        float param_12 = m_w;
        m_v += m_wave_tex(m_cascade_deriv_1, param_8, param_9, param_10, param_11, param_12, SAMPLER_LINEAR_REPEAT);
    }
    if (material.m_wave_cascade_count > 2)
    {
        float2 param_13 = material.m_cascade_domain_2;
        float2 param_14 = material.m_cascade_domain_2;
        float2 param_15 = m_world_xz;
        bool param_16 = m_cascade_blends(param_13, material);
        float4 param_17 = m_o;
        float param_18 = m_w;
        m_v += m_wave_tex(m_cascade_deriv_2, param_14, param_15, param_16, param_17, param_18, SAMPLER_LINEAR_REPEAT);
    }
    if (material.m_wave_cascade_count > 3)
    {
        float2 param_19 = material.m_cascade_domain_3;
        float2 param_20 = material.m_cascade_domain_3;
        float2 param_21 = m_world_xz;
        bool param_22 = m_cascade_blends(param_19, material);
        float4 param_23 = m_o;
        float param_24 = m_w;
        m_v += m_wave_tex(m_cascade_deriv_3, param_20, param_21, param_22, param_23, param_24, SAMPLER_LINEAR_REPEAT);
    }
    return m_v;
}

static inline __attribute__((always_inline))
float3 m_mirror_jacobian(thread const float& m_a, thread const float& m_b, thread const float& m_c, thread const float2& m_n)
{
    float2x2 _2876 = float2x2(float2(float2(m_n.x * m_n.x, m_n.x * m_n.y)), float2(float2(m_n.x * m_n.y, m_n.y * m_n.y))) * 2.0;
    float2x2 m_r = float2x2(float2(1.0, 0.0) - _2876[0], float2(0.0, 1.0) - _2876[1]);
    float2x2 m_j = (m_r * float2x2(float2(float2(m_a, m_c)), float2(float2(m_c, m_b)))) * m_r;
    return float3(m_j[0].x, m_j[1].y, m_j[1].x);
}

static inline __attribute__((always_inline))
float2 m_mirror_vec(thread const float2& m_v, thread const float2& m_n)
{
    return m_v - (m_n * (2.0 * dot(m_v, m_n)));
}

static inline __attribute__((always_inline))
float4 m_ocean_disp_all(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3, texture2d<float> m_ocean_disp_tex, texture2d<float> m_cascade_disp_1, texture2d<float> m_cascade_disp_2, texture2d<float> m_cascade_disp_3)
{
    float4 m_v = float4(0.0);
    float2 m_at = m_world_xz;
    float m_kr = 0.0;
    float2 m_n;
    float2 param_2;
    float2 param_3;
    for (int m_k = 0; m_k < 2; m_k++)
    {
        float2 param = m_at;
        float4 m_d = m_ocean_disp_all_inc(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_disp_tex, m_cascade_disp_1, m_cascade_disp_2, m_cascade_disp_3);
        if (m_k == 0)
        {
            m_v = m_d;
            float2 param_1 = m_world_xz;
            float _3151 = m_reflect_at(param_1, param_2, param_3, material);
            m_at = param_2;
            m_n = param_3;
            m_kr = _3151;
            if (m_kr <= 0.0)
            {
                break;
            }
        }
        else
        {
            float2 param_4 = m_at;
            float4 m_jm = m_ocean_deriv_all_inc(param_4, material, SAMPLER_LINEAR_REPEAT, m_ocean_deriv_tex, m_cascade_deriv_1, m_cascade_deriv_2, m_cascade_deriv_3);
            float param_5 = m_jm.z;
            float param_6 = m_jm.w;
            float param_7 = m_d.z;
            float2 param_8 = m_n;
            float3 m_j = m_mirror_jacobian(param_5, param_6, param_7, param_8);
            float2 param_9 = m_d.xy;
            float2 param_10 = m_n;
            float4 _3185 = m_v;
            float2 _3187 = _3185.xy + (m_mirror_vec(param_9, param_10) * m_kr);
            m_v.x = _3187.x;
            m_v.y = _3187.y;
            m_v.z += (m_kr * m_j.z);
        }
    }
    return m_v;
}

static inline __attribute__((always_inline))
float4 m_ocean_height_all_inc(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _3210 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3210;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    float4 m_v = m_wave_tex(m_ocean_height_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT);
    if (material.m_wave_cascade_count > 1)
    {
        float2 param_7 = material.m_cascade_domain_1;
        float2 param_8 = material.m_cascade_domain_1;
        float2 param_9 = m_world_xz;
        bool param_10 = m_cascade_blends(param_7, material);
        float4 param_11 = m_o;
        float param_12 = m_w;
        m_v += m_wave_tex(m_cascade_height_1, param_8, param_9, param_10, param_11, param_12, SAMPLER_LINEAR_REPEAT);
    }
    if (material.m_wave_cascade_count > 2)
    {
        float2 param_13 = material.m_cascade_domain_2;
        float2 param_14 = material.m_cascade_domain_2;
        float2 param_15 = m_world_xz;
        bool param_16 = m_cascade_blends(param_13, material);
        float4 param_17 = m_o;
        float param_18 = m_w;
        m_v += m_wave_tex(m_cascade_height_2, param_14, param_15, param_16, param_17, param_18, SAMPLER_LINEAR_REPEAT);
    }
    if (material.m_wave_cascade_count > 3)
    {
        float2 param_19 = material.m_cascade_domain_3;
        float2 param_20 = material.m_cascade_domain_3;
        float2 param_21 = m_world_xz;
        bool param_22 = m_cascade_blends(param_19, material);
        float4 param_23 = m_o;
        float param_24 = m_w;
        m_v += m_wave_tex(m_cascade_height_3, param_20, param_21, param_22, param_23, param_24, SAMPLER_LINEAR_REPEAT);
    }
    return m_v;
}

static inline __attribute__((always_inline))
float4 m_ocean_height_all(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float4 m_v = float4(0.0);
    float2 m_at = m_world_xz;
    float m_kr = 0.0;
    float2 param_2;
    float2 param_3;
    for (int m_k = 0; m_k < 2; m_k++)
    {
        float2 param = m_at;
        float4 m_h = m_ocean_height_all_inc(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
        if (m_k == 0)
        {
            m_v = m_h;
            float2 param_1 = m_world_xz;
            float _3322 = m_reflect_at(param_1, param_2, param_3, material);
            m_at = param_2;
            float2 m_n = param_3;
            m_kr = _3322;
            if (m_kr <= 0.0)
            {
                break;
            }
        }
        else
        {
            m_v.x += (m_kr * m_h.x);
        }
    }
    return m_v;
}

static inline __attribute__((always_inline))
float4 m_grid_baked(texture2d<float> m_p_tex, thread const float2& m_p_uv, sampler SAMPLER_LINEAR_CLAMP)
{
    return m_p_tex.sample(SAMPLER_LINEAR_CLAMP, m_p_uv, level(0.0));
}

static inline __attribute__((always_inline))
float m_depth_r(thread const float2& m_world_xz, thread const float2& m_cuv_r, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_shore_depth_tex)
{
    float2 param = m_cuv_r;
    float m_d = m_grid_baked(m_shore_depth_tex, param, SAMPLER_LINEAR_CLAMP).x;
    float2 param_1 = m_world_xz;
    return mix(m_d, 1000.0, m_beyond_w(param_1, material));
}

static inline __attribute__((always_inline))
float m_shore_wave_set(thread const float& m_th, thread const float& m_train, constant MaterialUniforms& material)
{
    float m_x = m_th * 0.15915493667125701904296875;
    float2 m_s = float2(0.0);
    m_s += float2(cos((((-0.4460000097751617431640625) * m_x) + 0.0) + (1.7000000476837158203125 * m_train)), sin((((-0.4460000097751617431640625) * m_x) + 0.0) + (1.7000000476837158203125 * m_train)));
    m_s += float2(cos((((-0.20700000226497650146484375) * m_x) + 2.099999904632568359375) + (3.099999904632568359375 * m_train)), sin((((-0.20700000226497650146484375) * m_x) + 2.099999904632568359375) + (3.099999904632568359375 * m_train)));
    m_s += float2(cos(((0.02500000037252902984619140625 * m_x) + 4.400000095367431640625) + (0.699999988079071044921875 * m_train)), sin(((0.02500000037252902984619140625 * m_x) + 4.400000095367431640625) + (0.699999988079071044921875 * m_train)));
    m_s += float2(cos(((0.2949999868869781494140625 * m_x) + 1.2999999523162841796875) + (2.2999999523162841796875 * m_train)), sin(((0.2949999868869781494140625 * m_x) + 1.2999999523162841796875) + (2.2999999523162841796875 * m_train)));
    m_s += float2(cos(((0.4900000095367431640625 * m_x) + 5.599999904632568359375) + (4.900000095367431640625 * m_train)), sin(((0.4900000095367431640625 * m_x) + 5.599999904632568359375) + (4.900000095367431640625 * m_train)));
    return mix(1.0, length(m_s) * 0.447213590145111083984375, material.m_shore_groups);
}

static inline __attribute__((always_inline))
void m_shore_per_wave(thread const float& m_r, thread float& m_height, thread float& m_stage)
{
    float m_sb = m_stage;
    if (m_sb < 2.9900000095367431640625)
    {
        m_height *= (fast::min(m_r * m_sb, 1.0) / fast::max(fast::min(m_sb, 1.0), 0.001000000047497451305389404296875));
        m_stage = m_r * m_sb;
    }
}

static inline __attribute__((always_inline))
m_ShoreTrain m_shore_train(thread const int& m_i, thread const float2& m_world_xz, thread const float4& m_a, thread const float4& m_b, thread const float4& m_c, thread const float& m_depth, thread const float& m_vary, thread const float& m_inside, constant MaterialUniforms& material)
{
    float _2016;
    if (m_i == 0)
    {
        _2016 = m_a.y;
    }
    else
    {
        _2016 = m_a.w;
    }
    m_ShoreTrain m_t;
    m_t.m_height = _2016;
    float2 _2028;
    if (m_i == 0)
    {
        _2028 = m_b.xy;
    }
    else
    {
        _2028 = m_b.zw;
    }
    m_t.m_g = _2028;
    float _2041;
    if (m_i == 0)
    {
        _2041 = material.m_shore_wave_omega.x;
    }
    else
    {
        _2041 = material.m_shore_wave_omega.y;
    }
    float m_om = _2041;
    float _2053;
    if (m_i == 0)
    {
        _2053 = m_a.x;
    }
    else
    {
        _2053 = m_a.z;
    }
    m_t.m_th = _2053 - (m_om * material.m_water_time);
    m_t.m_k = fast::max(length(m_t.m_g), 9.9999997473787516355514526367188e-06);
    m_t.m_vary = m_vary;
    float param = m_t.m_th;
    float param_1 = float(m_i);
    float m_r = m_shore_wave_set(param, param_1, material);
    float m_height = m_t.m_height;
    float _2090;
    if (m_i == 0)
    {
        _2090 = m_c.x;
    }
    else
    {
        _2090 = m_c.y;
    }
    float m_stage_raw = _2090;
    float param_2 = m_r;
    float param_3 = m_height;
    float param_4 = m_stage_raw;
    m_shore_per_wave(param_2, param_3, param_4);
    m_height = param_3;
    m_stage_raw = param_4;
    float m_xi = m_c.z * rsqrt(fast::max(m_r, 0.0500000007450580596923828125));
    float m_plunging = (smoothstep(0.3499999940395355224609375, 0.60000002384185791015625, m_xi) * (1.0 - smoothstep(2.599999904632568359375, 3.2999999523162841796875, m_xi))) * material.m_shore_curl;
    m_t.m_brk = smoothstep(0.800000011920928955078125, 0.980000019073486328125, m_height / fast::max(0.7799999713897705078125 * m_depth, 0.001000000047497451305389404296875));
    bool _2140 = m_t.m_height <= 9.9999997473787516355514526367188e-05;
    bool _2147;
    if (!_2140)
    {
        _2147 = m_t.m_k <= 9.9999997473787516355514526367188e-06;
    }
    else
    {
        _2147 = _2140;
    }
    float _2148;
    if (_2147)
    {
        _2148 = 0.0;
    }
    else
    {
        _2148 = ((0.5 * m_height) * m_vary) * m_inside;
    }
    m_t.m_amp = _2148;
    float m_stage = fast::clamp((m_stage_raw - 0.949999988079071044921875) / 1.0, 0.0, 1.0);
    float m_throw_w = ((m_plunging * m_vary) * smoothstep(0.0, 0.449999988079071044921875, m_stage)) * (1.0 - smoothstep(0.699999988079071044921875, 1.0, m_stage));
    m_t.m_drop_w = ((m_plunging * m_vary) * smoothstep(0.300000011920928955078125, 0.75, m_stage)) * (1.0 - smoothstep(0.800000011920928955078125, 1.0, m_stage));
    m_t.m_skew = fast::min((0.60000002384185791015625 * m_t.m_brk) + (0.300000011920928955078125 * m_throw_w), 0.920000016689300537109375);
    m_t.m_steep = ((m_plunging * m_vary) * smoothstep(0.0, 0.300000011920928955078125, m_stage)) * (1.0 - (0.5 * smoothstep(0.800000011920928955078125, 1.0, m_stage)));
    m_t.m_front = mix(0.5, fast::clamp(((m_t.m_k * 3.0) * m_t.m_amp) / 6.283185482025146484375, 0.0199999995529651641845703125, 0.5), fast::clamp(m_t.m_steep, 0.0, 1.0));
    m_t.m_q = 1.0 + (1.5 * m_t.m_brk);
    m_t.m_hor = fast::min(m_t.m_amp, 0.800000011920928955078125 / m_t.m_k) * 0.800000011920928955078125;
    return m_t;
}

static inline __attribute__((always_inline))
bool m_shore_trains(thread const float2& m_world_xz, thread m_ShoreTrain& m_r_first, thread m_ShoreTrain& m_r_second, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_shore_depth_tex, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_shore_wave_tex_b, texture2d<float> m_shore_wave_tex_c)
{
    m_r_first.m_th = 0.0;
    m_r_first.m_height = 0.0;
    m_r_first.m_amp = 0.0;
    m_r_first.m_k = 1.0;
    m_r_first.m_g = float2(1.0, 0.0);
    m_r_first.m_brk = 0.0;
    m_r_first.m_vary = 0.0;
    m_r_first.m_steep = 0.0;
    m_r_first.m_drop_w = 0.0;
    m_r_first.m_skew = 0.0;
    m_r_first.m_front = 0.5;
    m_r_first.m_q = 1.0;
    m_r_first.m_hor = 0.0;
    m_r_second = m_r_first;
    if (!(material.m_shore_waves_enabled != 0u))
    {
        return false;
    }
    float2 m_rel = m_world_xz - material.m_grid_center;
    float2 m_cuv_r = fast::clamp((m_rel / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float2 m_a_c = abs(m_rel / material.m_ripple_domain_size);
    float m_inside = 1.0 - smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_a_c.x, m_a_c.y));
    if (m_inside <= 0.0)
    {
        return false;
    }
    float2 param = m_cuv_r;
    float4 m_a = m_grid_baked(m_shore_wave_tex_a, param, SAMPLER_LINEAR_CLAMP);
    if (fast::max(m_a.y, m_a.w) <= 9.9999997473787516355514526367188e-05)
    {
        return false;
    }
    float2 param_1 = m_cuv_r;
    float4 m_b = m_grid_baked(m_shore_wave_tex_b, param_1, SAMPLER_LINEAR_CLAMP);
    float2 param_2 = m_cuv_r;
    float4 m_c = m_grid_baked(m_shore_wave_tex_c, param_2, SAMPLER_LINEAR_CLAMP);
    float2 param_3 = m_world_xz;
    float2 param_4 = m_cuv_r;
    float m_depth = fast::max(m_depth_r(param_3, param_4, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex), 0.0);
    float2 param_5 = (m_world_xz * 0.039999999105930328369140625) + float2(material.m_water_time * 0.02999999932944774627685546875, 0.0);
    float m_vary = 0.550000011920928955078125 + (0.449999988079071044921875 * m_flow_value_noise(param_5));
    int param_6 = 0;
    float2 param_7 = m_world_xz;
    float4 param_8 = m_a;
    float4 param_9 = m_b;
    float4 param_10 = m_c;
    float param_11 = m_depth;
    float param_12 = m_vary;
    float param_13 = m_inside;
    m_r_first = m_shore_train(param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, material);
    int param_14 = 1;
    float2 param_15 = m_world_xz;
    float4 param_16 = m_a;
    float4 param_17 = m_b;
    float4 param_18 = m_c;
    float param_19 = m_depth;
    float param_20 = m_vary;
    float param_21 = m_inside;
    m_r_second = m_shore_train(param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, material);
    return true;
}

static inline __attribute__((always_inline))
float m_shore_front_warp(thread const float& m_u, thread const float& m_b, thread float& m_r_dps)
{
    float m_uw = m_u - (6.283185482025146484375 * floor((m_u + 3.1415927410125732421875) / 6.283185482025146484375));
    float m_uc = 3.1415927410125732421875 * ((2.0 * m_b) - 1.0);
    if (m_uw < m_uc)
    {
        m_r_dps = 0.5 / m_b;
        return (-3.1415927410125732421875) + ((m_uw + 3.1415927410125732421875) * m_r_dps);
    }
    m_r_dps = 0.5 / (1.0 - m_b);
    return (m_uw - m_uc) * m_r_dps;
}

static inline __attribute__((always_inline))
float2 m_shore_profile(thread const m_ShoreTrain& m_t, thread const float& m_th)
{
    float param = m_th - (m_t.m_skew * cos(m_th));
    float param_1 = 1.0 - m_t.m_front;
    float param_2;
    float _1800 = m_shore_front_warp(param, param_1, param_2);
    float m_dps = param_2;
    float m_ps = _1800;
    float m_base = fast::max(0.5 + (0.5 * cos(m_ps)), 0.0);
    float m_eta = (m_t.m_amp * 2.0) * (powr(m_base, m_t.m_q) - rsqrt(3.1415927410125732421875 * (m_t.m_q + 0.25)));
    float m_pc = m_ps - (6.283185482025146484375 * floor((m_ps + 3.1415927410125732421875) / 6.283185482025146484375));
    float m_drop_x = (m_pc - 0.3499999940395355224609375) / 0.3499999940395355224609375;
    m_eta -= (((1.60000002384185791015625 * m_t.m_amp) * m_t.m_drop_w) * exp((-m_drop_x) * m_drop_x));
    return float2(m_eta, (-m_t.m_hor) * sin(m_ps));
}

static inline __attribute__((always_inline))
float3 m_shore_offset(thread const m_ShoreTrain& m_first, thread const m_ShoreTrain& m_second, thread const float& m_th_first, thread const float& m_th_second)
{
    m_ShoreTrain param = m_first;
    float param_1 = m_th_first;
    float2 m_w0 = m_shore_profile(param, param_1);
    m_ShoreTrain param_2 = m_second;
    float param_3 = m_th_second;
    float2 m_w1 = m_shore_profile(param_2, param_3);
    float2 m_sway = ((m_first.m_g / float2(m_first.m_k)) * m_w0.y) + ((m_second.m_g / float2(m_second.m_k)) * m_w1.y);
    return float3(m_sway.x, m_w0.x + m_w1.x, m_sway.y);
}

static inline __attribute__((always_inline))
float3 m_shore_wave(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_shore_depth_tex, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_shore_wave_tex_b, texture2d<float> m_shore_wave_tex_c)
{
    float2 param = m_world_xz;
    m_ShoreTrain param_1;
    m_ShoreTrain param_2;
    bool _3394 = m_shore_trains(param, param_1, param_2, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex, m_shore_wave_tex_a, m_shore_wave_tex_b, m_shore_wave_tex_c);
    m_ShoreTrain m_first = param_1;
    m_ShoreTrain m_second = param_2;
    if (!_3394)
    {
        return float3(0.0);
    }
    m_ShoreTrain param_3 = m_first;
    m_ShoreTrain param_4 = m_second;
    float param_5 = m_first.m_th;
    float param_6 = m_second.m_th;
    return m_shore_offset(param_3, param_4, param_5, param_6);
}

static inline __attribute__((always_inline))
float2 m_wake_one(texture2d<float> m_tex, thread const float4& m_rect, thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP)
{
    if (m_rect.z <= 0.0)
    {
        return float2(0.0);
    }
    float2 m_uv = (m_world_xz - m_rect.xy) / float2(m_rect.z);
    float m_edge = fast::min(fast::min(m_uv.x, m_uv.y), fast::min(1.0 - m_uv.x, 1.0 - m_uv.y));
    if (m_edge <= 0.0)
    {
        return float2(0.0);
    }
    float2 m_from_center = abs((m_world_xz - material.m_grid_center) / material.m_ripple_domain_size);
    float m_outside = smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_from_center.x, m_from_center.y));
    float4 m_t = m_tex.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0));
    return (float2(m_t.x, m_t.y + m_t.z) * smoothstep(0.0, 0.100000001490116119384765625, m_edge)) * mix(1.0, m_outside, m_rect.w);
}

static inline __attribute__((always_inline))
float2 m_wake_sample(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3)
{
    float4 param = material.m_wake_rect_0;
    float2 param_1 = m_world_xz;
    float4 param_2 = material.m_wake_rect_1;
    float2 param_3 = m_world_xz;
    float4 param_4 = material.m_wake_rect_2;
    float2 param_5 = m_world_xz;
    float4 param_6 = material.m_wake_rect_3;
    float2 param_7 = m_world_xz;
    float2 m_w = ((m_wake_one(m_wake_height_0, param, param_1, material, SAMPLER_LINEAR_CLAMP) + m_wake_one(m_wake_height_1, param_2, param_3, material, SAMPLER_LINEAR_CLAMP)) + m_wake_one(m_wake_height_2, param_4, param_5, material, SAMPLER_LINEAR_CLAMP)) + m_wake_one(m_wake_height_3, param_6, param_7, material, SAMPLER_LINEAR_CLAMP);
    if (all(m_w == float2(0.0)))
    {
        return m_w;
    }
    float2 m_cuv_r = fast::clamp(((m_world_xz - material.m_grid_center) / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float2 param_8 = m_world_xz;
    float2 param_9 = m_cuv_r;
    return m_w * smoothstep(0.0, 0.300000011920928955078125, m_depth_r(param_8, param_9, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex));
}

static inline __attribute__((always_inline))
float m_wake_height(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3)
{
    float2 param = m_world_xz;
    return m_wake_sample(param, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3).x;
}

static inline __attribute__((always_inline))
float3 m_surface_offset(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_fade_tex, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3, texture2d<float> m_shore_depth_tex, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_shore_wave_tex_b, texture2d<float> m_shore_wave_tex_c, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3, texture2d<float> m_ocean_disp_tex, texture2d<float> m_cascade_disp_1, texture2d<float> m_cascade_disp_2, texture2d<float> m_cascade_disp_3, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3, texture2d<float> m_ripple_height_tex)
{
    float2 m_rel = m_world_xz - material.m_grid_center;
    float2 m_cuv_r = fast::clamp((m_rel / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float2 param = m_world_xz;
    float2 param_1 = m_cuv_r;
    float m_fade = m_fade_r(param, param_1, material, m_ocean_fade_tex, SAMPLER_LINEAR_CLAMP);
    float2 param_2 = m_world_xz;
    float2 m_d = m_ocean_disp_all(param_2, material, SAMPLER_LINEAR_REPEAT, m_ocean_deriv_tex, m_cascade_deriv_1, m_cascade_deriv_2, m_cascade_deriv_3, m_ocean_disp_tex, m_cascade_disp_1, m_cascade_disp_2, m_cascade_disp_3).xy * ((-material.m_choppiness) * m_fade);
    float2 m_from_center = abs(m_rel / material.m_ripple_domain_size);
    float m_inside = 1.0 - smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_from_center.x, m_from_center.y));
    float m_ripple = mix(material.m_water_level, m_ripple_height_tex.sample(SAMPLER_LINEAR_CLAMP, m_cuv_r, level(0.0)).x, m_inside);
    float2 param_3 = m_world_xz;
    float m_h = m_ripple + (m_ocean_height_all(param_3, material, SAMPLER_LINEAR_REPEAT, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3).x * m_fade);
    float2 param_4 = m_world_xz;
    float3 m_shore = m_shore_wave(param_4, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex, m_shore_wave_tex_a, m_shore_wave_tex_b, m_shore_wave_tex_c);
    m_h += m_shore.y;
    m_d += m_shore.xz;
    float2 param_5 = m_world_xz + m_d;
    m_h += m_wake_height(param_5, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3);
    float2 param_6 = m_world_xz;
    float2 param_7 = m_cuv_r;
    float m_ground = material.m_water_level - m_depth_r(param_6, param_7, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex);
    if ((m_ground + material.m_swash_film_thickness) > m_h)
    {
        float2 m_du = float2(0.3499999940395355224609375) / material.m_ripple_domain_size;
        float2 param_8 = m_world_xz - float2(0.3499999940395355224609375, 0.0);
        float2 param_9 = fast::clamp(m_cuv_r - float2(m_du.x, 0.0), float2(0.0), float2(1.0));
        float2 param_10 = m_world_xz + float2(0.3499999940395355224609375, 0.0);
        float2 param_11 = fast::clamp(m_cuv_r + float2(m_du.x, 0.0), float2(0.0), float2(1.0));
        float m_gx = m_depth_r(param_8, param_9, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex) - m_depth_r(param_10, param_11, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex);
        float2 param_12 = m_world_xz - float2(0.0, 0.3499999940395355224609375);
        float2 param_13 = fast::clamp(m_cuv_r - float2(0.0, m_du.y), float2(0.0), float2(1.0));
        float2 param_14 = m_world_xz + float2(0.0, 0.3499999940395355224609375);
        float2 param_15 = fast::clamp(m_cuv_r + float2(0.0, m_du.y), float2(0.0), float2(1.0));
        float m_gz = m_depth_r(param_12, param_13, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex) - m_depth_r(param_14, param_15, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex);
        float m_steep = length(float2(m_gx, m_gz)) / 0.699999988079071044921875;
        float m_runup = 1.0 - smoothstep(3.0, 6.0, m_ground - material.m_water_level);
        m_h = mix(m_h, fast::max(m_h, m_ground + material.m_swash_film_thickness), m_runup * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_steep)));
    }
    return float3(m_d.x, m_h, m_d.y);
}

static inline __attribute__((always_inline))
float m_far_shown(thread const int& m_i, thread const float& m_footprint, constant MaterialUniforms& material)
{
    float m_lo = material.m_cascade_k_lo[m_i];
    float m_hi = material.m_cascade_k_hi[m_i];
    float _1135;
    if (m_hi > (m_lo * 1.00010001659393310546875))
    {
        _1135 = fast::clamp(log((3.1415927410125732421875 / (2.0 * m_footprint)) / m_lo) / log(m_hi / m_lo), 0.0, 1.0);
    }
    else
    {
        _1135 = 1.0;
    }
    float m_shown = _1135;
    return mix(1.0, m_shown, material.m_far_filter);
}

static inline __attribute__((always_inline))
float4 m_ocean_tex(texture2d<float> m_tex, thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _1165 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _1165;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    return m_wave_tex(m_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT);
}

static inline __attribute__((always_inline))
float4 m_cascade_tex(texture2d<float> m_tex, thread const float2& m_domain, thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _1042 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _1042;
    float2 param_2 = m_domain;
    float2 param_3 = m_domain;
    float2 param_4 = m_world_xz;
    bool param_5 = m_cascade_blends(param_2, material);
    float4 param_6 = m_o;
    float param_7 = m_w;
    return m_wave_tex(m_tex, param_3, param_4, param_5, param_6, param_7, SAMPLER_LINEAR_REPEAT);
}

static inline __attribute__((always_inline))
float m_wf_noise32(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 m_i = floor(m_p);
    float2 m_f = m_p - m_i;
    half2 _5300 = half2(m_f) * half2(m_f);
    half2 _5303 = half2(m_f) * half(2.0);
    half2 _5305 = half2(half(3.0));
    half2 _5306 = _5305 - _5303;
    float2 m_u = float2(_5300 * _5306);
    float4 m_n = float4(half4(m_wf_lattice.gather(SAMPLER_NEAREST_REPEAT, ((m_i + float2(1.0)) / float2(256.0)), int2(0), component::w)).wzxy);
    half2 _5311 = half4(m_n).xz;
    half2 _5313 = half4(m_n).yw;
    half2 _5315 = half2(half(m_u.x));
    float2 m_m = float2(mix(_5311, _5313, _5315));
    float _2417 = float(mix(half(m_m.x), half(m_m.y), half(m_u.y)));
    return _2417;
}

static inline __attribute__((always_inline))
float m_wf_fbm(thread const float2& m_p, thread const float& m_lod, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wf_fbm_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (m_lod >= (-4.0))
    {
        return m_wf_fbm_table.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (m_p / float2(32.0)), level(m_lod)).x;
    }
    float2 param = m_p;
    float m_r = 0.5 * m_wf_noise32(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    float2 param_1 = float2((2.0 * m_p.x) - m_p.y, m_p.x + (2.0 * m_p.y)) + float2(7.099999904632568359375);
    m_r += (0.300000011920928955078125 * m_wf_noise32(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float2 param_2 = float2(m_p.x - (5.0 * m_p.y), (5.0 * m_p.x) + m_p.y) - float2(3.2999999523162841796875);
    m_r += (0.20000000298023223876953125 * m_wf_noise32(param_2, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float _2487 = m_r;
    return _2487;
}

static inline __attribute__((always_inline))
float4 m_wf_corners(thread const float2& m_i, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    return m_wf_lattice.gather(SAMPLER_NEAREST_REPEAT, ((m_i + float2(1.0)) / float2(256.0)), int2(0), component::x).wzxy;
}

static inline __attribute__((always_inline))
float m_wf_noise(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 m_i = floor(m_p);
    float2 m_f = m_p - m_i;
    half2 _5279 = half2(m_f) * half2(m_f);
    half2 _5282 = half2(m_f) * half(2.0);
    half2 _5284 = half2(half(3.0));
    half2 _5285 = _5284 - _5282;
    float2 m_u = float2(_5279 * _5285);
    float2 param = m_i;
    float4 m_c = m_wf_corners(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    half2 _5288 = half4(m_c).xz;
    half2 _5290 = half4(m_c).yw;
    half2 _5292 = half2(half(m_u.x));
    float2 m_m = float2(mix(_5288, _5290, _5292));
    float _1291 = float(mix(half(m_m.x), half(m_m.y), half(m_u.y)));
    return _1291;
}

static inline __attribute__((always_inline))
float2 m_wf_rot(thread const float2& m_p)
{
    return float2((0.800000011920928955078125 * m_p.x) - (0.60000002384185791015625 * m_p.y), (0.60000002384185791015625 * m_p.x) + (0.800000011920928955078125 * m_p.y));
}

static inline __attribute__((always_inline))
float m_shore_train_white(thread const m_ShoreTrain& m_t, thread const int& m_i, thread const float2& m_world_xz, thread const float& m_th, constant MaterialUniforms& material, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wf_fbm_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float m_brk = m_t.m_brk;
    float m_skew = m_t.m_skew;
    float m_front = m_t.m_front;
    float m_steep = m_t.m_steep;
    float2 m_dir = m_t.m_g / float2(m_t.m_k);
    float param = m_th - (m_skew * cos(m_th));
    float param_1 = 1.0 - m_front;
    float param_2;
    float _2540 = m_shore_front_warp(param, param_1, param_2);
    float m_dps = param_2;
    float m_ps = _2540;
    float m_pc = m_ps - (6.283185482025146484375 * floor((m_ps + 3.1415927410125732421875) / 6.283185482025146484375));
    float m_lip_x = (m_pc - 0.20000000298023223876953125) / 0.449999988079071044921875;
    float m_lip = exp((-m_lip_x) * m_lip_x);
    float m_r_white = 0.0;
    float m_crest_u = 3.1415927410125732421875 * (1.0 - (2.0 * m_front));
    float m_behind = fract((m_crest_u - (m_th - (m_skew * cos(m_th)))) / 6.283185482025146484375);
    float2 param_3 = (m_world_xz * 0.0900000035762786865234375) + float2(float(m_i) * 7.30000019073486328125, 0.0);
    float2 param_4 = (m_world_xz * 0.310000002384185791015625) - float2(0.0, float(m_i) * 3.099999904632568359375);
    float m_sect = (m_flow_value_noise(param_3) * 0.64999997615814208984375) + (m_flow_value_noise(param_4) * 0.3499999940395355224609375);
    float m_spill = mix(0.300000011920928955078125, 1.0, smoothstep(0.300000011920928955078125, 0.62000000476837158203125, m_sect));
    float2 param_5 = (m_world_xz * 0.449999988079071044921875) + float2(2.7000000476837158203125);
    float param_6 = 0.0;
    float m_trail = (0.699999988079071044921875 * exp((-m_behind) * mix(5.0, 3.0, fast::clamp(m_steep, 0.0, 1.0)))) * mix(0.449999988079071044921875, 1.0, smoothstep(0.300000011920928955078125, 0.64999997615814208984375, m_wf_fbm(param_5, param_6, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)));
    float2 m_rq = float2(dot(m_world_xz, m_dir) * 0.25, dot(m_world_xz, float2(-m_dir.y, m_dir.x)) * 0.699999988079071044921875);
    float2 param_7 = (m_world_xz * 0.0900000035762786865234375) + float2(2.2999999523162841796875, float(m_i) * 4.69999980926513671875);
    float param_8 = 0.0;
    float2 param_9 = (m_world_xz * 0.0900000035762786865234375) - float2(float(m_i) * 3.2999999523162841796875, 7.900000095367431640625);
    float param_10 = 0.0;
    m_rq += ((float2(m_wf_fbm(param_7, param_8, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), m_wf_fbm(param_9, param_10, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)) - float2(0.5)) * 2.400000095367431640625);
    m_rq += float2(float(m_i) * 5.099999904632568359375, 1.2999999523162841796875);
    float2 param_11 = m_rq;
    float2 param_12 = m_rq;
    float2 param_13 = (m_wf_rot(param_12) * 1.16999995708465576171875) + float2(5.30000019073486328125);
    float2 param_14 = m_rq;
    float2 param_15 = m_wf_rot(param_14);
    float2 param_16 = (m_wf_rot(param_15) * 2.599999904632568359375) - float2(2.099999904632568359375);
    float m_rn = ((0.36000001430511474609375 * m_wf_noise(param_11, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.36000001430511474609375 * m_wf_noise(param_13, m_wf_lattice, SAMPLER_NEAREST_REPEAT))) + (0.2800000011920928955078125 * m_wf_noise(param_16, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float2 param_17 = (m_world_xz * 0.070000000298023223876953125) + float2(float(m_i) * 9.1000003814697265625, 6.19999980926513671875);
    float param_18 = 0.0;
    float m_torn = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_wf_fbm(param_17, param_18, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT));
    float2 m_rel_c = m_world_xz - material.m_grid_center;
    float2 _2737;
    if (material.m_mesh_open != 0u)
    {
        _2737 = m_rel_c - material.m_mesh_offset;
    }
    else
    {
        _2737 = m_rel_c;
    }
    float m_rip_far = smoothstep(12.0, 25.0, length(_2737));
    float m_rip = 1.0 - (((0.60000002384185791015625 * m_rip_far) * m_torn) * smoothstep(0.579999983310699462890625, 0.680000007152557373046875, m_rn));
    m_r_white = fast::max(m_r_white, ((m_brk * m_t.m_vary) * m_spill) * fast::max(m_rip * smoothstep(0.3499999940395355224609375, 0.949999988079071044921875, cos(m_ps)), m_trail));
    m_r_white = fast::max(m_r_white, m_t.m_drop_w * m_lip);
    return m_r_white;
}

static inline __attribute__((always_inline))
float m_shore_trains_white(thread const m_ShoreTrain& m_first, thread const m_ShoreTrain& m_second, thread const float2& m_world_xz, thread const float2& m_off, constant MaterialUniforms& material, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wf_fbm_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float m_white = 0.0;
    for (int m_i = 0; m_i < 2; m_i++)
    {
        m_ShoreTrain m_t = (m_i == 0) ? m_first : m_second;
        bool _2803 = m_t.m_amp > 0.0;
        bool _2816;
        if (_2803)
        {
            bool _2808 = m_t.m_brk > 0.0;
            bool _2815;
            if (!_2808)
            {
                _2815 = m_t.m_drop_w > 0.0;
            }
            else
            {
                _2815 = _2808;
            }
            _2816 = _2815;
        }
        else
        {
            _2816 = _2803;
        }
        if (_2816)
        {
            m_ShoreTrain param = m_t;
            int param_1 = m_i;
            float2 param_2 = m_world_xz + m_off;
            float param_3 = m_t.m_th + dot(m_t.m_g, m_off);
            m_white = fast::max(m_white, m_shore_train_white(param, param_1, param_2, param_3, material, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT));
        }
    }
    return m_white;
}

static inline __attribute__((always_inline))
float m_ocean_foam_all(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _1305 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _1305;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    float m_f = m_wave_tex(m_ocean_foam_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT).x;
    if (material.m_wave_cascade_count > 1)
    {
        float2 param_7 = material.m_cascade_domain_1;
        float2 param_8 = material.m_cascade_domain_1;
        float2 param_9 = m_world_xz;
        bool param_10 = m_cascade_blends(param_7, material);
        float4 param_11 = m_o;
        float param_12 = m_w;
        m_f = fast::max(m_f, m_wave_tex(m_cascade_foam_1, param_8, param_9, param_10, param_11, param_12, SAMPLER_LINEAR_REPEAT).x);
    }
    if (material.m_wave_cascade_count > 2)
    {
        float2 param_13 = material.m_cascade_domain_2;
        float2 param_14 = material.m_cascade_domain_2;
        float2 param_15 = m_world_xz;
        bool param_16 = m_cascade_blends(param_13, material);
        float4 param_17 = m_o;
        float param_18 = m_w;
        m_f = fast::max(m_f, m_wave_tex(m_cascade_foam_2, param_14, param_15, param_16, param_17, param_18, SAMPLER_LINEAR_REPEAT).x);
    }
    if (material.m_wave_cascade_count > 3)
    {
        float2 param_19 = material.m_cascade_domain_3;
        float2 param_20 = material.m_cascade_domain_3;
        float2 param_21 = m_world_xz;
        bool param_22 = m_cascade_blends(param_19, material);
        float4 param_23 = m_o;
        float param_24 = m_w;
        m_f = fast::max(m_f, m_wave_tex(m_cascade_foam_3, param_20, param_21, param_22, param_23, param_24, SAMPLER_LINEAR_REPEAT).x);
    }
    return fast::min(m_f, 1.0);
}

static inline __attribute__((always_inline))
float m_roller_crest(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _1412 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _1412;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    float2 param_7 = material.m_cascade_domain_1;
    float2 param_8 = material.m_cascade_domain_1;
    float2 param_9 = m_world_xz;
    bool param_10 = m_cascade_blends(param_7, material);
    float4 param_11 = m_o;
    float param_12 = m_w;
    float m_h_short = m_wave_tex(m_ocean_height_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT).x + m_wave_tex(m_cascade_height_1, param_8, param_9, param_10, param_11, param_12, SAMPLER_LINEAR_REPEAT).x;
    float m_h_long = 0.0;
    if (material.m_wave_cascade_count > 2)
    {
        float2 param_13 = material.m_cascade_domain_2;
        float2 param_14 = material.m_cascade_domain_2;
        float2 param_15 = m_world_xz;
        bool param_16 = m_cascade_blends(param_13, material);
        float4 param_17 = m_o;
        float param_18 = m_w;
        m_h_long += m_wave_tex(m_cascade_height_2, param_14, param_15, param_16, param_17, param_18, SAMPLER_LINEAR_REPEAT).x;
    }
    if (material.m_wave_cascade_count > 3)
    {
        float2 param_19 = material.m_cascade_domain_3;
        float2 param_20 = material.m_cascade_domain_3;
        float2 param_21 = m_world_xz;
        bool param_22 = m_cascade_blends(param_19, material);
        float4 param_23 = m_o;
        float param_24 = m_w;
        m_h_long += m_wave_tex(m_cascade_height_3, param_20, param_21, param_22, param_23, param_24, SAMPLER_LINEAR_REPEAT).x;
    }
    return fast::max(m_h_short, 0.0) + fast::max(m_h_long, 0.0);
}

static inline __attribute__((always_inline))
float m_roller_band(thread const float2& m_world_xz, thread float& m_r_crest, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float2 m_c = m_world_xz - (material.m_roller_dir * 0.4000000059604644775390625);
    float m_m = 0.0;
    float m_cr = 0.0;
    float2 _1525;
    float _1531;
    float _1543;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        if (m_i == 0)
        {
            _1525 = float2(0.0);
        }
        else
        {
            if (m_i == 1)
            {
                _1531 = 1.2000000476837158203125;
            }
            else
            {
                _1531 = (m_i == 2) ? (-1.2000000476837158203125) : 0.0;
            }
            if (m_i == 3)
            {
                _1543 = 1.2000000476837158203125;
            }
            else
            {
                _1543 = (m_i == 4) ? (-1.2000000476837158203125) : 0.0;
            }
            _1525 = float2(_1531, _1543);
        }
        float2 m_o = _1525;
        float2 param = m_c + m_o;
        m_m += m_ocean_foam_all(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3);
        float2 param_1 = m_c + m_o;
        m_cr += m_roller_crest(param_1, material, SAMPLER_LINEAR_REPEAT, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
    }
    m_r_crest = m_cr / 5.0;
    return smoothstep(0.300000011920928955078125, 0.75, m_m / 5.0);
}

static inline __attribute__((always_inline))
float m_foam_value_noise(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 param = m_p;
    return m_wf_noise(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
}

static inline __attribute__((always_inline))
float2 m_foam_noise_grad(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 m_i = floor(m_p);
    float2 m_f = fract(m_p);
    float2 m_du = (m_f * 6.0) * (float2(1.0) - m_f);
    float2 m_u = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 param = m_i;
    float4 m_c = m_wf_corners(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    return m_du * (float2(m_c.y - m_c.x, m_c.z - m_c.x) + (m_u.yx * (((m_c.x - m_c.y) - m_c.z) + m_c.w)));
}

static inline __attribute__((always_inline))
float m_roller_height_grad(thread const float2& m_world_xz, thread float2& m_r_grad, thread float& m_r_fold, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    m_r_grad = float2(0.0);
    m_r_fold = 0.0;
    bool _1581 = material.m_roller_strength <= 0.0;
    bool _1588;
    if (!_1581)
    {
        _1588 = material.m_wave_cascade_count < 2;
    }
    else
    {
        _1588 = _1581;
    }
    bool _1596;
    if (!_1588)
    {
        _1596 = material.m_foam_crest_threshold < (-50.0);
    }
    else
    {
        _1596 = _1588;
    }
    if (_1596)
    {
        return 0.0;
    }
    float2 param = m_world_xz;
    float param_1;
    float _1605 = m_roller_band(param, param_1, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
    float m_crest = param_1;
    float m_b = _1605;
    m_r_fold = m_b;
    if ((m_b <= 0.0) || (m_crest <= 0.0))
    {
        return 0.0;
    }
    float2 m_q = (m_world_xz * 0.550000011920928955078125) - ((material.m_roller_dir * material.m_water_time) * 0.60000002384185791015625);
    float2 m_q1 = m_q + float2(0.0, material.m_water_time * 0.3499999940395355224609375);
    float2 m_q2 = (m_q * 2.099999904632568359375) - float2(material.m_water_time * 0.5, 3.0);
    float2 m_q3 = (m_q * 14.0) + float2(material.m_water_time * 2.2999999523162841796875, (-material.m_water_time) * 1.7000000476837158203125);
    float2 m_q4 = (m_q * 35.0) - float2(material.m_water_time * 3.099999904632568359375, 5.0);
    float2 param_2 = m_q1;
    float2 param_3 = m_q2;
    float m_churn = (0.699999988079071044921875 * m_foam_value_noise(param_2, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.300000011920928955078125 * m_foam_value_noise(param_3, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float m_k = ((material.m_roller_strength * 0.5) * m_crest) * sqrt(m_b);
    float m_cap = 0.4000000059604644775390625 * material.m_roller_strength;
    float m_raw = m_k * (0.5 + (0.800000011920928955078125 * m_churn));
    float m_e = precise::tanh(m_raw / m_cap);
    float2 param_4 = m_q1;
    float2 param_5 = m_q2;
    float2 param_6 = m_q3;
    float2 param_7 = m_q4;
    m_r_grad = (((m_foam_noise_grad(param_4, m_wf_lattice, SAMPLER_NEAREST_REPEAT) * 0.3849999904632568359375) + (m_foam_noise_grad(param_5, m_wf_lattice, SAMPLER_NEAREST_REPEAT) * 0.3465000092983245849609375)) * (((1.0 - (m_e * m_e)) * m_k) * 0.800000011920928955078125)) + (((m_foam_noise_grad(param_6, m_wf_lattice, SAMPLER_NEAREST_REPEAT) * 0.046199999749660491943359375) + (m_foam_noise_grad(param_7, m_wf_lattice, SAMPLER_NEAREST_REPEAT) * 0.0481249988079071044921875)) * (m_b * material.m_roller_strength));
    return m_cap * m_e;
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread const float3& tangent_highp, thread const float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const uint& scene_flags, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread float4& screen_position_output, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device InstanceDataBuffer& instances, constant DrawCall& draw_call, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_fade_tex, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3, texture2d<float> m_shore_depth_tex, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_shore_wave_tex_b, texture2d<float> m_shore_wave_tex_c, texture2d<float> m_wf_fbm_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3, texture2d<float> m_ocean_disp_tex, texture2d<float> m_cascade_disp_1, texture2d<float> m_cascade_disp_2, texture2d<float> m_cascade_disp_3, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3, texture2d<float> m_ripple_height_tex, thread float4& color_attrib, const device Transforms& transforms, const device AssemblyParts& assembly_parts, thread float4& m_v_state, thread float4& m_v_xz, thread float4& m_v_normal_shore, texture2d<float> m_detail_height_tex, texture2d<float> m_detail_disp_tex, thread float4& color_interp, thread float3& vertex_interp, thread float3& normal_interp, thread float4& gl_Position)
{
    float4 instance_custom = float4(0.0);
    float4 color_highp = color_attrib;
    float4x4 inv_view_matrix = transpose(float4x4(float4(in_inv_view_matrix[0]), float4(in_inv_view_matrix[1]), float4(in_inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 model_matrix = transpose(float4x4(float4(in_model_matrix[0]), float4(in_model_matrix[1]), float4(in_model_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3x3 model_normal_matrix;
    if ((instances.data[instance_index].flags & 16u) != 0u)
    {
        model_normal_matrix = transpose(spvInverse3x3(float3x3(model_matrix[0].xyz, model_matrix[1].xyz, model_matrix[2].xyz)));
    }
    else
    {
        model_normal_matrix = float3x3(model_matrix[0].xyz, model_matrix[1].xyz, model_matrix[2].xyz);
    }
    float4x4 read_model_matrix = model_matrix;
    float4x4 assembly_matrix = model_matrix;
    float4x4 assembly_part_matrix = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    float4 assembly_custom = float4(0.0);
    if (sc_multimesh())
    {
        uint stride = multimesh_stride();
        uint offset = stride * (uint(vertex_instance_index) + multimesh_offset);
        float4x4 matrix;
        if (sc_multimesh_format_2d())
        {
            matrix = float4x4(float4(transforms.data[offset + 0u]), float4(transforms.data[offset + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
            offset += 2u;
        }
        else
        {
            matrix = float4x4(float4(transforms.data[offset + 0u]), float4(transforms.data[offset + 1u]), float4(transforms.data[offset + 2u]), float4(0.0, 0.0, 0.0, 1.0));
            offset += 3u;
        }
        if (sc_multimesh_has_color())
        {
            color_highp *= transforms.data[offset];
            offset++;
        }
        if (sc_multimesh_has_custom_data())
        {
            instance_custom = transforms.data[offset];
        }
        bool _4057 = sc_assembly();
        bool _4065;
        if (_4057)
        {
            _4065 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _4065 = _4057;
        }
        if (_4065)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _4077;
        if (sc_assembly())
        {
            _4077 = draw_call.assembly & 16777215u;
        }
        else
        {
            _4077 = 0u;
        }
        if (_4077 != 0u)
        {
            uint o = vertex_assembly_part * ((draw_call.assembly >> 24u) & 7u);
            float4 k = float4(float3(vertex_assembly_scale), 1.0);
            float4x4 part_rows = float4x4(float4(assembly_parts.data[o + 0u] * k), float4(assembly_parts.data[o + 1u] * k), float4(assembly_parts.data[o + 2u] * k), float4(0.0, 0.0, 0.0, 1.0));
            assembly_part_matrix = transpose(part_rows);
            matrix = part_rows * matrix;
            o += 3u;
            if ((draw_call.assembly & 134217728u) != 0u)
            {
                color_highp *= assembly_parts.data[o];
                o++;
            }
            float4 _4173;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _4173 = assembly_parts.data[o];
            }
            else
            {
                _4173 = float4(0.0);
            }
            instance_custom = _4173;
        }
        matrix = transpose(matrix);
        read_model_matrix = model_matrix * matrix;
        model_matrix = read_model_matrix;
        model_normal_matrix = model_normal_matrix * float3x3(matrix[0].xyz, matrix[1].xyz, matrix[2].xyz);
    }
    float4 uv_scale = instances.data[instance_index].uv_scale;
    if (any(uv_scale != float4(0.0)))
    {
    }
    float3 eye_offset = float3(0.0);
    float roughness_highp = 1.0;
    float4x4 read_view_matrix = transpose(float4x4(float4(in_view_matrix[0]), float4(in_view_matrix[1]), float4(in_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 modelview = read_view_matrix * model_matrix;
    float3x3 modelview_normal = float3x3(read_view_matrix[0].xyz, read_view_matrix[1].xyz, read_view_matrix[2].xyz) * model_normal_matrix;
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    m_v_state.z = 0.0;
    m_v_state.y = 0.0;
    if (color_highp.w < 0.5)
    {
        m_v_state.y = 1.0;
        float2 _4275 = (read_model_matrix * float4(vertex0, 1.0)).xz;
        m_v_xz.x = _4275.x;
        m_v_xz.y = _4275.y;
        float4 _4280 = m_v_xz;
        m_v_xz.z = _4280.xy.x;
        m_v_xz.w = _4280.xy.y;
        float3 _4295 = fast::normalize((read_model_matrix * float4(normal_highp, 0.0)).xyz);
        m_v_normal_shore.x = _4295.x;
        m_v_normal_shore.y = _4295.y;
        m_v_normal_shore.z = _4295.z;
        m_v_state.x = color_highp.x;
    }
    else
    {
        float m_ring_r = fast::max(abs(vertex0.x), abs(vertex0.z));
        vertex0 += (spvInverse4x4(read_model_matrix) * float4(material.m_mesh_offset.x, 0.0, material.m_mesh_offset.y, 0.0)).xyz;
        float3 m_world_pos = (read_model_matrix * float4(vertex0, 1.0)).xyz;
        m_v_xz.x = m_world_pos.xz.x;
        m_v_xz.y = m_world_pos.xz.y;
        float4 _4340 = m_v_xz;
        m_v_xz.z = _4340.xy.x;
        m_v_xz.w = _4340.xy.y;
        float2 param = m_world_pos.xz;
        float3 m_so = m_surface_offset(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_fade_tex, SAMPLER_LINEAR_CLAMP, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3, m_shore_depth_tex, m_shore_wave_tex_a, m_shore_wave_tex_b, m_shore_wave_tex_c, m_ocean_deriv_tex, m_cascade_deriv_1, m_cascade_deriv_2, m_cascade_deriv_3, m_ocean_disp_tex, m_cascade_disp_1, m_cascade_disp_2, m_cascade_disp_3, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3, m_ripple_height_tex);
        if (material.m_mesh_open != 0u)
        {
            float _4360;
            if (material.m_mesh_near_step > 0.0)
            {
                _4360 = (material.m_mesh_core_step - material.m_mesh_near_step) / material.m_mesh_growth;
            }
            else
            {
                _4360 = 0.0;
            }
            float m_r_core_g = _4360;
            float _4377;
            if (m_ring_r < m_r_core_g)
            {
                _4377 = material.m_mesh_near_step + (material.m_mesh_growth * m_ring_r);
            }
            else
            {
                float _4393;
                if (m_ring_r < material.m_mesh_core_half)
                {
                    _4393 = material.m_mesh_core_step;
                }
                else
                {
                    _4393 = material.m_mesh_core_step + (0.1500000059604644775390625 * (m_ring_r - material.m_mesh_core_half));
                }
                _4377 = _4393;
            }
            float m_vstep_g = _4377;
            float2 m_cuv_g = fast::clamp(((m_world_pos.xz - material.m_grid_center) / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
            float3 m_lost = float3(0.0);
            int param_1 = 0;
            float param_2 = m_vstep_g;
            float m_l = 1.0 - m_far_shown(param_1, param_2, material);
            if (m_l > 0.0)
            {
                float2 param_3 = m_world_pos.xz;
                float2 m_dd = m_ocean_tex(m_ocean_disp_tex, param_3, material, SAMPLER_LINEAR_REPEAT).xy;
                float2 param_4 = m_world_pos.xz;
                m_lost += (float3((-material.m_choppiness) * m_dd.x, m_ocean_tex(m_ocean_height_tex, param_4, material, SAMPLER_LINEAR_REPEAT).x, (-material.m_choppiness) * m_dd.y) * m_l);
            }
            if (material.m_wave_cascade_count > 1)
            {
                int param_5 = 1;
                float param_6 = m_vstep_g;
                m_l = 1.0 - m_far_shown(param_5, param_6, material);
                if (m_l > 0.0)
                {
                    float2 param_7 = material.m_cascade_domain_1;
                    float2 param_8 = m_world_pos.xz;
                    float2 m_dd_1 = m_cascade_tex(m_cascade_disp_1, param_7, param_8, material, SAMPLER_LINEAR_REPEAT).xy;
                    float2 param_9 = material.m_cascade_domain_1;
                    float2 param_10 = m_world_pos.xz;
                    m_lost += (float3((-material.m_choppiness) * m_dd_1.x, m_cascade_tex(m_cascade_height_1, param_9, param_10, material, SAMPLER_LINEAR_REPEAT).x, (-material.m_choppiness) * m_dd_1.y) * m_l);
                }
            }
            if (material.m_wave_cascade_count > 2)
            {
                int param_11 = 2;
                float param_12 = m_vstep_g;
                m_l = 1.0 - m_far_shown(param_11, param_12, material);
                if (m_l > 0.0)
                {
                    float2 param_13 = material.m_cascade_domain_2;
                    float2 param_14 = m_world_pos.xz;
                    float2 m_dd_2 = m_cascade_tex(m_cascade_disp_2, param_13, param_14, material, SAMPLER_LINEAR_REPEAT).xy;
                    float2 param_15 = material.m_cascade_domain_2;
                    float2 param_16 = m_world_pos.xz;
                    m_lost += (float3((-material.m_choppiness) * m_dd_2.x, m_cascade_tex(m_cascade_height_2, param_15, param_16, material, SAMPLER_LINEAR_REPEAT).x, (-material.m_choppiness) * m_dd_2.y) * m_l);
                }
            }
            if (material.m_wave_cascade_count > 3)
            {
                int param_17 = 3;
                float param_18 = m_vstep_g;
                m_l = 1.0 - m_far_shown(param_17, param_18, material);
                if (m_l > 0.0)
                {
                    float2 param_19 = material.m_cascade_domain_3;
                    float2 param_20 = m_world_pos.xz;
                    float2 m_dd_3 = m_cascade_tex(m_cascade_disp_3, param_19, param_20, material, SAMPLER_LINEAR_REPEAT).xy;
                    float2 param_21 = material.m_cascade_domain_3;
                    float2 param_22 = m_world_pos.xz;
                    m_lost += (float3((-material.m_choppiness) * m_dd_3.x, m_cascade_tex(m_cascade_height_3, param_21, param_22, material, SAMPLER_LINEAR_REPEAT).x, (-material.m_choppiness) * m_dd_3.y) * m_l);
                }
            }
            float2 param_23 = m_world_pos.xz;
            float2 param_24 = m_cuv_g;
            m_so -= (m_lost * m_fade_r(param_23, param_24, material, m_ocean_fade_tex, SAMPLER_LINEAR_CLAMP));
        }
        vertex0 += m_so;
        float2 _4622 = m_world_pos.xz + m_so.xz;
        m_v_xz.z = _4622.x;
        m_v_xz.w = _4622.y;
        float2 param_25 = m_world_pos.xz;
        float _4635;
        if (material.m_wave_cascade_count > 1)
        {
            float2 param_26 = material.m_cascade_domain_1;
            float2 param_27 = m_world_pos.xz;
            _4635 = m_cascade_tex(m_cascade_height_1, param_26, param_27, material, SAMPLER_LINEAR_REPEAT).x;
        }
        else
        {
            _4635 = 0.0;
        }
        m_v_state.w = m_ocean_tex(m_ocean_height_tex, param_25, material, SAMPLER_LINEAR_REPEAT).x + _4635;
        m_v_normal_shore.w = 0.0;
        if (material.m_shore_waves_enabled != 0u)
        {
            float2 param_28 = m_world_pos.xz;
            m_ShoreTrain param_29;
            m_ShoreTrain param_30;
            bool _4663 = m_shore_trains(param_28, param_29, param_30, material, SAMPLER_LINEAR_CLAMP, m_shore_depth_tex, m_shore_wave_tex_a, m_shore_wave_tex_b, m_shore_wave_tex_c);
            m_ShoreTrain m_s_first = param_29;
            m_ShoreTrain m_s_second = param_30;
            m_ShoreTrain param_31 = m_s_first;
            float param_32 = m_s_first.m_th;
            m_ShoreTrain param_33 = m_s_second;
            float param_34 = m_s_second.m_th;
            float m_s_eta = m_shore_profile(param_31, param_32).x + m_shore_profile(param_33, param_34).x;
            m_ShoreTrain param_35 = m_s_first;
            m_ShoreTrain param_36 = m_s_second;
            float2 param_37 = m_world_pos.xz;
            float2 param_38 = float2(0.0);
            float m_s_white = m_shore_trains_white(param_35, param_36, param_37, param_38, material, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            float4 m_s_a = m_shore_wave_tex_a.sample(SAMPLER_LINEAR_CLAMP, fast::clamp(((m_world_pos.xz - material.m_grid_center) / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0)), level(0.0));
            float m_s_h = fast::max(m_s_a.y, m_s_a.w);
            float _4716;
            if (m_s_h > 0.0500000007450580596923828125)
            {
                _4716 = fast::clamp(m_s_eta / (0.5 * m_s_h), 0.0, 1.5) * (1.0 - smoothstep(0.20000000298023223876953125, 0.60000002384185791015625, m_s_white));
            }
            else
            {
                _4716 = 0.0;
            }
            m_v_normal_shore.w = _4716;
        }
        bool _4733 = material.m_roller_strength > 0.0;
        bool _4739;
        if (_4733)
        {
            _4739 = material.m_foam_crest_threshold > (-50.0);
        }
        else
        {
            _4739 = _4733;
        }
        bool _4745;
        if (_4739)
        {
            _4745 = material.m_wave_cascade_count > 1;
        }
        else
        {
            _4745 = _4739;
        }
        if (_4745)
        {
            float2 param_39 = m_world_pos.xz;
            float2 param_40;
            float param_41;
            float _4756 = m_roller_height_grad(param_39, param_40, param_41, material, SAMPLER_LINEAR_REPEAT, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
            float2 m_rg = param_40;
            float m_rb = param_41;
            float m_rh = _4756;
            m_v_state.z = m_rh / (0.4000000059604644775390625 * material.m_roller_strength);
            vertex0 += (spvInverse4x4(read_model_matrix) * float4((material.m_roller_dir.x * m_rh) * 0.25, m_rh, (material.m_roller_dir.y * m_rh) * 0.25, 0.0)).xyz;
        }
        bool _4785 = material.m_detail_geometry != 0u;
        bool _4791;
        if (_4785)
        {
            _4791 = material.m_mesh_near_step > 0.0;
        }
        else
        {
            _4791 = _4785;
        }
        if (_4791)
        {
            float m_r_core = (material.m_mesh_core_step - material.m_mesh_near_step) / material.m_mesh_growth;
            float _4807;
            if (m_ring_r < m_r_core)
            {
                _4807 = material.m_mesh_near_step + (material.m_mesh_growth * m_ring_r);
            }
            else
            {
                float _4822;
                if (m_ring_r < material.m_mesh_core_half)
                {
                    _4822 = material.m_mesh_core_step;
                }
                else
                {
                    _4822 = material.m_mesh_core_step + (0.1500000059604644775390625 * (m_ring_r - material.m_mesh_core_half));
                }
                _4807 = _4822;
            }
            float m_vstep = _4807;
            float m_k_hi = 3.1415927410125732421875 / material.m_detail_texel;
            float m_carried = fast::clamp(log((3.1415927410125732421875 / (2.0 * m_vstep)) / material.m_detail_k_min) / log(m_k_hi / material.m_detail_k_min), 0.0, 1.0);
            if (m_carried > 0.0)
            {
                float2 m_cuv_r = fast::clamp(((m_world_pos.xz - material.m_grid_center) / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
                float2 param_42 = m_world_pos.xz;
                float2 param_43 = m_cuv_r;
                float m_fade = m_fade_r(param_42, param_43, material, m_ocean_fade_tex, SAMPLER_LINEAR_CLAMP);
                float2 param_44 = material.m_detail_domain;
                float2 param_45 = m_world_pos.xz;
                float m_dh = m_cascade_tex(m_detail_height_tex, param_44, param_45, material, SAMPLER_LINEAR_REPEAT).x;
                float2 param_46 = material.m_detail_domain;
                float2 param_47 = m_world_pos.xz;
                float2 m_dd_4 = m_cascade_tex(m_detail_disp_tex, param_46, param_47, material, SAMPLER_LINEAR_REPEAT).xy * (-material.m_choppiness);
                vertex0 += (((spvInverse4x4(read_model_matrix) * float4(m_dd_4.x, m_dh, m_dd_4.y, 0.0)).xyz * m_carried) * m_fade);
            }
        }
        m_v_normal_shore.x = 0.0;
        m_v_normal_shore.y = 1.0;
        m_v_normal_shore.z = 0.0;
        m_v_state.x = 0.0;
    }
    color_interp = float4(half4(color_highp));
    half roughness = half(roughness_highp);
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    normal_highp = modelview_normal * normal_highp;
    vertex_interp = vertex0;
    normal_interp = float3(half3(fast::normalize(normal_highp)));
    float4 _4970 = float4(vertex_interp, 1.0);
    float4 _4971 = projection_matrix * _4970;
    gl_Position = _4971;
    if ((scene_flags & 64u) != 0u)
    {
        if (gl_Position.z >= 0.99989998340606689453125)
        {
            gl_Position.z = 0.99989998340606689453125;
        }
    }
    screen_position_output = gl_Position;
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    float global_shadow_texel = 0.0;
    uint vertex_assembly_part = 0u;
    float vertex_assembly_scale = 1.0;
    float global_time = 0.0;
    bool global_previous_frame = false;
    bool instance_state_current = true;
    int vertex_instance_index;
    cull_list_resolve(global_shadow_texel, vertex_assembly_part, vertex_assembly_scale, gl_InstanceIndex, (*spvDescriptorSet1.instances), draw_call, (*spvDescriptorSet1.cull_lists), vertex_instance_index, out.record_fade_interp, (*spvDescriptorSet1.scene_data_block));
    float4 param = in.previous_vertex_attrib;
    float3 param_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_position_pad.xyz;
    float3 param_2 = float3((*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_size_pad);
    float4 param_3 = in.previous_normal_attrib;
    float3 param_4;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    _unpack_vertex_attributes(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
    float3 prev_normal = param_4;
    float3 prev_tangent = param_5;
    float3 prev_binormal = param_6;
    float3 prev_vertex = param_7;
    instance_state_current = false;
    global_previous_frame = true;
    global_time = (*spvDescriptorSet1.scene_data_block).prev_data.time;
    float3 param_8 = prev_vertex;
    float3 param_9 = prev_normal;
    float3 param_10 = prev_tangent;
    float3 param_11 = prev_binormal;
    uint param_12 = draw_call.instance_index;
    uint param_13 = draw_call.multimesh_motion_vectors_previous_offset;
    float3x4 param_14 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].prev_transform;
    uint param_15 = (*spvDescriptorSet1.scene_data_block).prev_data.flags;
    float4x4 param_16 = (*spvDescriptorSet1.scene_data_block).prev_data.projection_matrix;
    float4x4 param_17 = (*spvDescriptorSet1.scene_data_block).prev_data.inv_projection_matrix;
    float3x4 param_18 = (*spvDescriptorSet1.scene_data_block).prev_data.view_matrix;
    float3x4 param_19 = (*spvDescriptorSet1.scene_data_block).prev_data.inv_view_matrix;
    float2 param_20 = (*spvDescriptorSet1.scene_data_block).prev_data.viewport_size;
    uint param_21 = (*spvDescriptorSet1.scene_data_block).prev_data.directional_light_count;
    float4 param_22;
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_fade_tex, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ocean_foam_tex, spvDescriptorSet3.m_cascade_foam_1, spvDescriptorSet3.m_cascade_foam_2, spvDescriptorSet3.m_cascade_foam_3, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3, spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_shore_wave_tex_a, spvDescriptorSet3.m_shore_wave_tex_b, spvDescriptorSet3.m_shore_wave_tex_c, spvDescriptorSet3.m_wf_fbm_table, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ocean_deriv_tex, spvDescriptorSet3.m_cascade_deriv_1, spvDescriptorSet3.m_cascade_deriv_2, spvDescriptorSet3.m_cascade_deriv_3, spvDescriptorSet3.m_ocean_disp_tex, spvDescriptorSet3.m_cascade_disp_1, spvDescriptorSet3.m_cascade_disp_2, spvDescriptorSet3.m_cascade_disp_3, spvDescriptorSet3.m_wake_height_0, spvDescriptorSet3.m_wake_height_1, spvDescriptorSet3.m_wake_height_2, spvDescriptorSet3.m_wake_height_3, spvDescriptorSet3.m_ripple_height_tex, in.color_attrib, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.m_v_state, out.m_v_xz, out.m_v_normal_shore, spvDescriptorSet3.m_detail_height_tex, spvDescriptorSet3.m_detail_disp_tex, out.color_interp, out.vertex_interp, out.normal_interp, out.gl_Position);
    out.prev_screen_position = param_22;
    instance_state_current = true;
    global_previous_frame = false;
    global_time = (*spvDescriptorSet1.scene_data_block).data.time;
    float4 param_23 = in.vertex_angle_attrib;
    float3 param_24 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_position_pad.xyz;
    float3 param_25 = float3((*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_size_pad);
    float4 param_26 = in.axis_tangent_attrib;
    float3 param_27;
    float3 param_28;
    float3 param_29;
    float3 param_30;
    _unpack_vertex_attributes(param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30);
    float3 normal = param_27;
    float3 tangent = param_28;
    float3 binormal = param_29;
    float3 vertex0 = param_30;
    float3 param_31 = vertex0;
    float3 param_32 = normal;
    float3 param_33 = tangent;
    float3 param_34 = binormal;
    uint param_35 = draw_call.instance_index;
    uint param_36 = draw_call.multimesh_motion_vectors_current_offset;
    float3x4 param_37 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].transform;
    uint param_38 = (*spvDescriptorSet1.scene_data_block).data.flags;
    float4x4 param_39 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
    float4x4 param_40 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
    float3x4 param_41 = (*spvDescriptorSet1.scene_data_block).data.view_matrix;
    float3x4 param_42 = (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix;
    float2 param_43 = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    uint param_44 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    float4 param_45;
    vertex_shader(param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_fade_tex, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ocean_foam_tex, spvDescriptorSet3.m_cascade_foam_1, spvDescriptorSet3.m_cascade_foam_2, spvDescriptorSet3.m_cascade_foam_3, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3, spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_shore_wave_tex_a, spvDescriptorSet3.m_shore_wave_tex_b, spvDescriptorSet3.m_shore_wave_tex_c, spvDescriptorSet3.m_wf_fbm_table, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ocean_deriv_tex, spvDescriptorSet3.m_cascade_deriv_1, spvDescriptorSet3.m_cascade_deriv_2, spvDescriptorSet3.m_cascade_deriv_3, spvDescriptorSet3.m_ocean_disp_tex, spvDescriptorSet3.m_cascade_disp_1, spvDescriptorSet3.m_cascade_disp_2, spvDescriptorSet3.m_cascade_disp_3, spvDescriptorSet3.m_wake_height_0, spvDescriptorSet3.m_wake_height_1, spvDescriptorSet3.m_wake_height_2, spvDescriptorSet3.m_wake_height_3, spvDescriptorSet3.m_ripple_height_tex, in.color_attrib, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.m_v_state, out.m_v_xz, out.m_v_normal_shore, spvDescriptorSet3.m_detail_height_tex, spvDescriptorSet3.m_detail_disp_tex, out.color_interp, out.vertex_interp, out.normal_interp, out.gl_Position);
    out.screen_position = param_45;
    float3 previous_vertex_unused;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

