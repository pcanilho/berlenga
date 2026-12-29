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

struct DrawCall
{
    uint uv_offset;
    uint instance_index;
    uint multimesh_motion_vectors_current_offset;
    uint multimesh_motion_vectors_previous_offset;
    uint assembly;
    uint assembly_band_base;
    uint assembly_band_parts;
    uint sc_packed_0;
    uint sc_packed_1;
    float sc_packed_2;
    uint sc_packed_3;
    uint uc_packed_0;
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

struct Transforms
{
    float4 data[1];
};

struct InstanceStates
{
    float4 data[1];
};

struct AssemblyParts
{
    float4 data[1];
};

struct _1045
{
    float m_v_wave_through;
    float3 m_wr_crest;
    float m_wr_sun_a2;
    float3 m_wr_sun_body;
    float4 m_wr_sun_glint;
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
    constant void* _m44_pad [[id(44)]];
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
    float4 motion_vector [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float4 color_interp [[user(locn2)]];
    uint record_fade_interp [[user(locn10)]];
    float4 screen_position [[user(locn12)]];
    float4 prev_screen_position [[user(locn13)]];
    float4 m_v_state [[user(locn16)]];
    float4 m_v_xz [[user(locn17)]];
};

static inline __attribute__((always_inline))
uint sc_packed_0(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_multimesh(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(12)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float2 dither_pixel(thread const float2& p_frag_coord, thread const int2& p_origin)
{
    return float2((int2(p_frag_coord) + p_origin) & int2(16383));
}

static inline __attribute__((always_inline))
uint uc_cull_mode(constant DrawCall& draw_call)
{
    return (draw_call.uc_packed_0 >> uint(0)) & 3u;
}

static inline __attribute__((always_inline))
uint sc_packed_3(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_shadow_near_cut(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 8388608u) != 0u;
}

static inline __attribute__((always_inline))
float m_water_clip_weight(thread const float2& m_p, constant MaterialUniforms& material, texture2d<float> m_water_clip_tex, sampler SAMPLER_NEAREST_CLAMP)
{
    float m_w = 0.0;
    bool _126 = any(m_p < material.m_water_clip_bounds.xy);
    bool _136;
    if (!_126)
    {
        _136 = any(m_p > material.m_water_clip_bounds.zw);
    }
    else
    {
        _136 = _126;
    }
    if (_136)
    {
        return m_w;
    }
    for (int m_i = 0; m_i < material.m_water_clip_count; m_i++)
    {
        float m_cu = (float(m_i) + 0.5) / 32.0;
        float4 m_sg = m_water_clip_tex.sample(SAMPLER_NEAREST_CLAMP, float2(m_cu, 0.25));
        float2 m_ab = m_sg.zw - m_sg.xy;
        float m_t = dot(m_p - m_sg.xy, m_ab) / fast::max(dot(m_ab, m_ab), 9.9999999747524270787835121154785e-07);
        float4 m_r = m_water_clip_tex.sample(SAMPLER_NEAREST_CLAMP, float2(m_cu, 0.75));
        if ((m_r.x < 0.0) && (m_t < 0.0))
        {
            continue;
        }
        m_t = fast::clamp(m_t, 0.0, 1.0);
        float m_rad = mix(abs(m_r.x), m_r.y, m_t);
        float2 m_d = m_p - (m_sg.xy + (m_ab * m_t));
        if (dot(m_d, m_d) < (m_rad * m_rad))
        {
            m_w = fast::max(m_w, mix(m_r.z, m_r.w, m_t));
        }
    }
    return m_w;
}

static inline __attribute__((always_inline))
float m_water_fade_noise(thread const float2& m_world_xz)
{
    uint2 m_c = uint2(int2(floor(m_world_xz * 500.0)));
    uint m_h = ((m_c.x * 747796405u) + (m_c.y * 2891336453u)) + 2654435769u;
    m_h = ((m_h >> ((m_h >> 28u) + 4u)) ^ m_h) * 277803737u;
    m_h = (m_h >> 22u) ^ m_h;
    return float(m_h) / 4294967296.0;
}

static inline __attribute__((always_inline))
bool sc_scene_roughness_limiter_enabled(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(18)) & 1u) != 0u;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    float2 motion_vector = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh(draw_call) ? in.record_fade_interp : 0u;
    bool needs_full_hit_unused;
    float2 streaming_uv;
    _1045 frag_to_light;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float2 param = gl_FragCoord.xy;
        int2 param_1 = (*spvDescriptorSet1.scene_data_block).data.dither_origin;
        float threshold = fract(52.98291778564453125 * fract(dot(dither_pixel(param, param_1), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _356;
        if ((record_fade & 128u) != 0u)
        {
            _356 = threshold >= share;
        }
        else
        {
            _356 = threshold < share;
        }
        if (_356)
        {
            discard_fragment();
        }
    }
    bool front_facing = gl_FrontFacing;
    if ((uc_cull_mode(draw_call) == 2u) && (!front_facing))
    {
        discard_fragment();
    }
    else
    {
        if ((uc_cull_mode(draw_call) == 1u) && front_facing)
        {
            discard_fragment();
        }
    }
    bool _387 = sc_shadow_near_cut(draw_call);
    bool _395;
    if (_387)
    {
        _395 = gl_FragCoord.w > 40.0;
    }
    else
    {
        _395 = _387;
    }
    if (_395)
    {
        discard_fragment();
    }
    float3 vertex0 = in.vertex_interp;
    float3 eye_offset = float3(0.0);
    float3 view_highp = -fast::normalize(in.vertex_interp);
    float3 albedo_highp = float3(1.0);
    float3 backlight_highp = float3(0.0);
    float4 transmittance_color_highp = float4(0.0, 0.0, 0.0, 1.0);
    float transmittance_depth_highp = 0.0;
    float transmittance_boost_highp = 0.0;
    float metallic_highp = 0.0;
    float specular_highp = 0.5;
    float3 emission_highp = float3(0.0);
    float emission_indirect = 1.0;
    float4 bake_output0 = float4(0.0);
    float4 bake_output1 = float4(0.0);
    float4 bake_output2 = float4(0.0);
    float4 bake_output3 = float4(0.0);
    float bake_output4 = 0.0;
    float transmission = 0.0;
    float ior = 0.0;
    float3 absorption = float3(0.0);
    float3 scattering = float3(0.0);
    float scattering_anisotropy = 0.0;
    float hair = 0.0;
    float3 hair_absorption = float3(-1.0);
    float2 hair_roughness = float2(0.300000011920928955078125);
    float roughness_highp = 1.0;
    float rim_highp = 0.0;
    float rim_tint_highp = 0.0;
    float clearcoat_highp = 0.0;
    float clearcoat_roughness_highp = 0.0;
    float3 specular_normal = float3(0.0);
    float anisotropy_highp = 0.0;
    float2 anisotropy_flow_highp = float2(1.0, 0.0);
    float4 fog_highp = float4(0.0);
    float ao_highp = 1.0;
    float ao_light_affect_highp = 0.0;
    float alpha_highp = 1.0;
    float3 binormal_highp = float3(0.0);
    float3 tangent_highp = float3(0.0);
    float3 normal_highp = in.normal_interp;
    if (!gl_FrontFacing)
    {
        normal_highp = -normal_highp;
    }
    float4 color_highp = in.color_interp;
    float normal_map_depth_highp = 1.0;
    float2 screen_uv = gl_FragCoord.xy * (*spvDescriptorSet1.scene_data_block).data.screen_pixel_size;
    float sss_strength_highp = 0.0;
    float4x4 inv_view_matrix = transpose(float4x4(float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0]), float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1]), float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 read_model_matrix = transpose(float4x4(float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[0]), float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[1]), float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float directional_shadow_offset = 0.0;
    float sun_shadow = 1.0;
    float3x3 model_normal_matrix;
    if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 16u) != 0u)
    {
        model_normal_matrix = transpose(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)));
    }
    else
    {
        model_normal_matrix = float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz);
    }
    float4x4 read_view_matrix = transpose(float4x4(float4((*spvDescriptorSet1.scene_data_block).data.view_matrix[0]), float4((*spvDescriptorSet1.scene_data_block).data.view_matrix[1]), float4((*spvDescriptorSet1.scene_data_block).data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float2 read_viewport_size = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    float _619;
    if ((*spvDescriptorSet3.material).m_water_clip_count > 0)
    {
        float2 param_2 = in.m_v_xz.xy;
        _619 = m_water_clip_weight(param_2, (*spvDescriptorSet3.material), spvDescriptorSet3.m_water_clip_tex, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP);
    }
    else
    {
        _619 = 0.0;
    }
    float m_clip_w = _619;
    bool _631 = m_clip_w > 0.0;
    bool _640;
    if (_631)
    {
        float2 param_3 = in.m_v_xz.xy;
        _640 = m_water_fade_noise(param_3) < m_clip_w;
    }
    else
    {
        _640 = _631;
    }
    bool m_clipped = _640;
    if (m_clip_w >= 1.0)
    {
        discard_fragment();
    }
    bool _651;
    if ((*spvDescriptorSet3.material).m_underwater_active != 0u)
    {
        _651 = !((*spvDescriptorSet3.material).m_underwater_camera_below != 0u);
    }
    else
    {
        _651 = inv_view_matrix[3].y > (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level);
    }
    bool m_camera_above = _651;
    bool _673 = gl_FrontFacing != m_camera_above;
    bool _680;
    if (_673)
    {
        _680 = in.m_v_state.y < 0.5;
    }
    else
    {
        _680 = _673;
    }
    bool _690;
    if (!_680)
    {
        _690 = ((*spvDescriptorSet3.material).m_underwater_active != 0u) && (!m_camera_above);
    }
    else
    {
        _690 = _680;
    }
    if (_690)
    {
        discard_fragment();
    }
    half3 view = half3(view_highp);
    half3 albedo = half3(albedo_highp);
    half3 backlight = half3(backlight_highp);
    half4 transmittance_color = half4(transmittance_color_highp);
    half transmittance_depth = half(transmittance_depth_highp);
    half transmittance_boost = half(transmittance_boost_highp);
    half metallic = half(metallic_highp);
    half specular = half(specular_highp);
    half3 emission = half3(emission_highp);
    half roughness = half(roughness_highp);
    half rim = half(rim_highp);
    half rim_tint = half(rim_tint_highp);
    half clearcoat = half(clearcoat_highp);
    half clearcoat_roughness = half(clearcoat_roughness_highp);
    half anisotropy = half(anisotropy_highp);
    half2 anisotropy_flow = half2(anisotropy_flow_highp);
    half ao = half(ao_highp);
    half ao_light_affect = half(ao_light_affect_highp);
    half alpha = half(alpha_highp);
    half normal_map_depth = half(normal_map_depth_highp);
    half sss_strength = half(sss_strength_highp);
    half4 fog = half4(fog_highp);
    half3 binormal = half3(binormal_highp);
    half3 tangent = half3(tangent_highp);
    half3 normal = half3(normal_highp);
    half4 color = half4(color_highp);
    half3 geo_normal = normalize(normal);
    normal = geo_normal;
    if (sc_scene_roughness_limiter_enabled(draw_call))
    {
        float3 dn = float3(normal);
        float3 dndu = dfdx(dn);
        float3 dndv = dfdy(dn);
        half roughness2 = roughness * roughness;
        half variance = half((*spvDescriptorSet1.scene_data_block).data.roughness_limiter_amount) * half(dot(dndu, dndu) + dot(dndv, dndv));
        half kernelRoughness2 = min(half(2.0) * variance, half((*spvDescriptorSet1.scene_data_block).data.roughness_limiter_limit));
        half filteredRoughness2 = min(half(1.0), roughness2 + kernelRoughness2);
        roughness = sqrt(filteredRoughness2);
    }
    half3 indirect_specular_light = half3(half(0.0));
    half3 energy_compensation = half3(half(1.0));
    half3 direct_specular_light = half3(half(0.0));
    half3 diffuse_light = half3(half(0.0));
    half3 ambient_light = half3(half(0.0));
    emission *= half((*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization);
    motion_vector = float2(0.0);
    if (in.prev_screen_position.w > 0.0)
    {
        motion_vector = (((in.prev_screen_position.xy / float2(in.prev_screen_position.w)) - (*spvDescriptorSet1.scene_data_block).prev_data.taa_jitter) - ((in.screen_position.xy / float2(in.screen_position.w)) - (*spvDescriptorSet1.scene_data_block).data.taa_jitter)) * 0.5;
    }
    out.motion_vector.xy = motion_vector;
    return out;
}

