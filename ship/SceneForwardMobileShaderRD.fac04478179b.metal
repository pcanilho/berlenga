#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

// Implementation of the GLSL mod() function, which is slightly different than Metal fmod()
template<typename Tx, typename Ty>
inline Tx mod(Tx x, Ty y)
{
    return x - y * floor(x / y);
}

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

struct CloudSkyDataBlock
{
    float4 rect;
    float4 info;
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

struct GlobalShaderUniformData
{
    float4 data[1];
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

struct _15429
{
    float m_v_wave_through;
    float3 m_wr_crest;
    float m_wr_sun_a2;
    float3 m_wr_sun_body;
    float4 m_wr_sun_glint;
};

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

constant bool sc_emulate_point_size_tmp [[function_constant(3)]];
constant bool sc_emulate_point_size = is_function_constant_defined(sc_emulate_point_size_tmp) ? sc_emulate_point_size_tmp : false;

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

struct MaterialFeedbackBuffer
{
    uint data[1];
};

struct PageFeedbackBuffer
{
    uint data[1];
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

constant uint _1412 = {};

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
    depth2d<float> shadow_atlas [[id(4)]];
    depth2d<float> directional_shadow_atlas [[id(5)]];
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
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float4 color_interp [[user(locn2)]];
    uint record_fade_interp [[user(locn10)]];
    float4 m_v_normal_shore [[user(locn15)]];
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
float m_water_clip_weight(thread const float2& m_p, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_water_clip_tex)
{
    float m_w = 0.0;
    bool _11326 = any(m_p < material.m_water_clip_bounds.xy);
    bool _11336;
    if (!_11326)
    {
        _11336 = any(m_p > material.m_water_clip_bounds.zw);
    }
    else
    {
        _11336 = _11326;
    }
    if (_11336)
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
float4 m_grid_baked(texture2d<float> m_p_tex, thread const float2& m_p_uv, sampler SAMPLER_LINEAR_CLAMP)
{
    return m_p_tex.sample(SAMPLER_LINEAR_CLAMP, m_p_uv, level(0.0));
}

static inline __attribute__((always_inline))
float m_beyond_w(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    float2 m_a = abs((m_world_xz - material.m_grid_center) / material.m_ripple_domain_size);
    float _3187;
    if (material.m_open_sea_beyond != 0u)
    {
        _3187 = smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_a.x, m_a.y));
    }
    else
    {
        _3187 = 0.0;
    }
    return _3187;
}

static inline __attribute__((always_inline))
float m_depth_r(thread const float2& m_world_xz, thread const float2& m_cuv_r, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex)
{
    float2 param = m_cuv_r;
    float m_d = m_grid_baked(m_shore_depth_tex, param, SAMPLER_LINEAR_CLAMP).x;
    float2 param_1 = m_world_xz;
    return mix(m_d, 1000.0, m_beyond_w(param_1, material));
}

static inline __attribute__((always_inline))
float m_lee_at(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    bool _3229;
    if (!true)
    {
        _3229 = !(material.m_wave_shelter != 0u);
    }
    else
    {
        _3229 = true;
    }
    if (_3229)
    {
        return 1.0;
    }
    return 1.0;
}

static inline __attribute__((always_inline))
float m_fade_r(thread const float2& m_world_xz, thread const float2& m_cuv_r, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_ocean_fade_tex)
{
    float m_fade = m_ocean_fade_tex.sample(SAMPLER_LINEAR_CLAMP, m_cuv_r).x;
    float2 param = m_world_xz;
    float2 param_1 = m_world_xz;
    return mix(m_fade, 1.0, m_beyond_w(param, material)) * m_lee_at(param_1, material);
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
    float _6753;
    if (m_i == 0)
    {
        _6753 = m_a.y;
    }
    else
    {
        _6753 = m_a.w;
    }
    m_ShoreTrain m_t;
    m_t.m_height = _6753;
    float2 _6765;
    if (m_i == 0)
    {
        _6765 = m_b.xy;
    }
    else
    {
        _6765 = m_b.zw;
    }
    m_t.m_g = _6765;
    float _6778;
    if (m_i == 0)
    {
        _6778 = material.m_shore_wave_omega.x;
    }
    else
    {
        _6778 = material.m_shore_wave_omega.y;
    }
    float m_om = _6778;
    float _6789;
    if (m_i == 0)
    {
        _6789 = m_a.x;
    }
    else
    {
        _6789 = m_a.z;
    }
    m_t.m_th = _6789 - (m_om * material.m_water_time);
    m_t.m_k = fast::max(length(m_t.m_g), 9.9999997473787516355514526367188e-06);
    m_t.m_vary = m_vary;
    float param = m_t.m_th;
    float param_1 = float(m_i);
    float m_r = m_shore_wave_set(param, param_1, material);
    float m_height = m_t.m_height;
    float _6826;
    if (m_i == 0)
    {
        _6826 = m_c.x;
    }
    else
    {
        _6826 = m_c.y;
    }
    float m_stage_raw = _6826;
    float param_2 = m_r;
    float param_3 = m_height;
    float param_4 = m_stage_raw;
    m_shore_per_wave(param_2, param_3, param_4);
    m_height = param_3;
    m_stage_raw = param_4;
    float m_xi = m_c.z * rsqrt(fast::max(m_r, 0.0500000007450580596923828125));
    float m_plunging = (smoothstep(0.3499999940395355224609375, 0.60000002384185791015625, m_xi) * (1.0 - smoothstep(2.599999904632568359375, 3.2999999523162841796875, m_xi))) * material.m_shore_curl;
    m_t.m_brk = smoothstep(0.800000011920928955078125, 0.980000019073486328125, m_height / fast::max(0.7799999713897705078125 * m_depth, 0.001000000047497451305389404296875));
    bool _6873 = m_t.m_height <= 9.9999997473787516355514526367188e-05;
    bool _6880;
    if (!_6873)
    {
        _6880 = m_t.m_k <= 9.9999997473787516355514526367188e-06;
    }
    else
    {
        _6880 = _6873;
    }
    float _6881;
    if (_6880)
    {
        _6881 = 0.0;
    }
    else
    {
        _6881 = ((0.5 * m_height) * m_vary) * m_inside;
    }
    m_t.m_amp = _6881;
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
bool m_shore_trains(thread const float2& m_world_xz, thread m_ShoreTrain& m_r_first, thread m_ShoreTrain& m_r_second, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_shore_wave_tex_b, texture2d<float> m_shore_wave_tex_c)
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
    float m_depth = fast::max(m_depth_r(param_3, param_4, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex), 0.0);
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
    float _6241 = m_shore_front_warp(param, param_1, param_2);
    float m_dps = param_2;
    float m_ps = _6241;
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
bool m_shore_trains_tangents(thread const float2& m_world_xz, thread m_ShoreTrain& m_r_first, thread m_ShoreTrain& m_r_second, thread float3& m_r_tx, thread float3& m_r_tz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_shore_wave_tex_b, texture2d<float> m_shore_wave_tex_c)
{
    m_r_tx = float3(0.0);
    m_r_tz = float3(0.0);
    float2 _7113;
    float2 _7119;
    m_ShoreTrain param_1;
    m_ShoreTrain param_2;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        if (m_i == 0)
        {
            _7113 = float2(0.0);
        }
        else
        {
            if (m_i == 1)
            {
                _7119 = float2(1.0, 0.0);
            }
            else
            {
                _7119 = float2(-0.5, (m_i == 2) ? 0.866025388240814208984375 : (-0.866025388240814208984375));
            }
            _7113 = _7119;
        }
        float2 m_way = _7113;
        float2 param = m_world_xz + (m_way * 0.07999999821186065673828125);
        bool _7141 = m_shore_trains(param, param_1, param_2, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_shore_wave_tex_a, m_shore_wave_tex_b, m_shore_wave_tex_c);
        m_ShoreTrain m_a = param_1;
        m_ShoreTrain m_b = param_2;
        bool m_here = _7141;
        if (m_i == 0)
        {
            m_r_first = m_a;
            m_r_second = m_b;
            if (!m_here)
            {
                return false;
            }
            if (fast::max(m_a.m_amp, m_b.m_amp) <= 0.0)
            {
                break;
            }
        }
        else
        {
            m_ShoreTrain param_3 = m_a;
            m_ShoreTrain param_4 = m_b;
            float param_5 = m_r_first.m_th + dot(m_r_first.m_g, m_way * 0.07999999821186065673828125);
            float param_6 = m_r_second.m_th + dot(m_r_second.m_g, m_way * 0.07999999821186065673828125);
            float3 m_at = m_shore_offset(param_3, param_4, param_5, param_6) / float3(0.119999997317790985107421875);
            m_r_tx += (m_at * m_way.x);
            m_r_tz += (m_at * m_way.y);
        }
    }
    return true;
}

static inline __attribute__((always_inline))
float m_contact_foam_at(thread const float2& m_world_xz, thread const float& m_footprint)
{
    if (true)
    {
        return 0.0;
    }
    return 0.0;
}

static inline __attribute__((always_inline))
float2 m_wf_hash2(thread const float2& m_v)
{
    float3 m_p3 = fract(m_v.xyx * float3(0.103100001811981201171875, 0.10300000011920928955078125, 0.097300000488758087158203125));
    m_p3 += float3(dot(m_p3, m_p3.yzx + float3(33.3300018310546875)));
    return fract((m_p3.xx + m_p3.yz) * m_p3.zy);
}

static inline __attribute__((always_inline))
float m_wf_structure(thread const float2& m_p, thread const float& m_amount, thread const float& m_footprint, thread const float2& m_p_streak, thread const float& m_p_stretch, thread const float& m_p_detail_scale, thread const float& m_p_crisp, texture2d_array<float> m_wf_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float m_a = fast::clamp(m_amount, 0.0, 1.0);
    if (m_a <= 0.0)
    {
        return 0.0;
    }
    float2 _2257;
    if (dot(m_p_streak, m_p_streak) > 9.9999999747524270787835121154785e-07)
    {
        _2257 = fast::normalize(m_p_streak);
    }
    else
    {
        _2257 = float2(1.0, 0.0);
    }
    float2 m_sd = _2257;
    float2 m_q0 = m_p * m_p_detail_scale;
    float2 m_q = float2(dot(m_q0, m_sd) / (1.0 + m_p_stretch), dot(m_q0, float2(-m_sd.y, m_sd.x)));
    float2 m_g = m_q / float2(7.0);
    float2 m_sk = float2(m_g.x - (m_g.y * 0.57735025882720947265625), m_g.y * 1.1547005176544189453125);
    float2 m_b = floor(m_sk);
    float2 m_f = m_sk - m_b;
    float m_z = (1.0 - m_f.x) - m_f.y;
    float m_up = step(m_z, 0.0);
    spvUnsafeArray<float2, 3> _2339 = spvUnsafeArray<float2, 3>({ m_b + float2(m_up), m_b + float2(m_up, 1.0 - m_up), m_b + float2(1.0 - m_up, m_up) });
    spvUnsafeArray<float2, 3> m_v = _2339;
    float3 _2343;
    if (m_up > 0.0)
    {
        _2343 = float3(-m_z, 1.0 - m_f.y, 1.0 - m_f.x);
    }
    else
    {
        _2343 = float3(m_z, m_f.y, m_f.x);
    }
    float3 m_w = _2343;
    m_w = (m_w * m_w) * m_w;
    m_w = ((m_w * m_w) * m_w) * m_w;
    m_w /= float3((m_w.x + m_w.y) + m_w.z);
    float m_level = sqrt(m_a) * 9.0;
    float m_layer = fast::min(floor(m_level / 3.0), 2.0);
    float4 m_m = fast::clamp(float4(1.0) - abs(float4(m_level - (m_layer * 3.0)) - float4(0.0, 1.0, 2.0, 3.0)), float4(0.0), float4(1.0));
    float m_lod = fast::max(log2((fast::max(m_footprint * m_p_detail_scale, 9.9999999747524270787835121154785e-07) * 1024.0) / 15.35999965667724609375) - 1.0, 0.0);
    float4 m_s = float4(0.0);
    for (int m_i = 0; m_i < 3; m_i++)
    {
        float2 param = m_v[m_i];
        float2 m_h = m_wf_hash2(param);
        float2 m_at = (m_q - (float2(m_v[m_i].x + (0.5 * m_v[m_i].y), m_v[m_i].y * 0.866025388240814208984375) * 7.0)) * ((step(float2(0.5), fract(m_h * 37.0)) * 2.0) - float2(1.0));
        float3 _2483 = float3((m_at / float2(15.35999965667724609375)) + m_h, m_layer);
        m_s += (m_wf_table.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, _2483.xy, uint(rint(_2483.z)), level(m_lod)) * m_w[m_i]);
    }
    return dot(m_s, m_m);
}

static inline __attribute__((always_inline))
float m_foam_structure(thread const float2& m_p, thread const float& m_amount, thread const float& m_footprint, texture2d_array<float> m_wf_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material)
{
    float2 param = m_p;
    float param_1 = m_amount;
    float param_2 = m_footprint;
    float2 param_3 = material.m_foam_streak_dir;
    float param_4 = 0.5;
    float param_5 = material.m_foam_detail_scale;
    float param_6 = material.m_foam_crisp;
    return m_wf_structure(param, param_1, param_2, param_3, param_4, param_5, param_6, m_wf_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
}

static inline __attribute__((always_inline))
float m_body_foam_at(thread const float2& m_world_xz, thread const float& m_footprint, sampler SAMPLER_LINEAR_CLAMP, texture2d_array<float> m_wf_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, texture2d<float> m_body_foam_tex)
{
    if (material.m_body_foam_rect.z <= 0.0)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_xz - material.m_body_foam_rect.xy) / float2(material.m_body_foam_rect.z);
    float m_edge = fast::min(fast::min(m_uv.x, m_uv.y), fast::min(1.0 - m_uv.x, 1.0 - m_uv.y));
    if (m_edge <= 0.0)
    {
        return 0.0;
    }
    float m_amount = fast::min(m_body_foam_tex.sample(SAMPLER_LINEAR_CLAMP, m_uv).z, 1.0) * smoothstep(0.0, 0.100000001490116119384765625, m_edge);
    if (m_amount < 0.00999999977648258209228515625)
    {
        return 0.0;
    }
    float2 param = m_world_xz;
    float param_1 = m_amount;
    float param_2 = m_footprint;
    return m_foam_structure(param, param_1, param_2, m_wf_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material);
}

static inline __attribute__((always_inline))
float m_water_pixel_footprint(thread const float2& m_p_xz, thread const float3& m_p_world, thread const float3& m_p_camera, thread const float4x4& m_p_projection, thread const float2& m_p_viewport)
{
    float2 m_fw = fwidth(m_p_xz);
    return fast::max(fast::max(m_fw.x, m_fw.y), 9.9999997473787516355514526367188e-06);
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
        return m_tex.sample(SAMPLER_LINEAR_REPEAT, m_uv);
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
    float4 m_s = ((m_tex.sample(SAMPLER_LINEAR_REPEAT, (m_uv + m_tb_offset(param_5))) * m_w.x) + (m_tex.sample(SAMPLER_LINEAR_REPEAT, (m_uv + m_tb_offset(param_6))) * m_w.y)) + (m_tex.sample(SAMPLER_LINEAR_REPEAT, (m_uv + m_tb_offset(param_7))) * m_w.z);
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
float m_far_shown(thread const int& m_i, thread const float& m_footprint, constant MaterialUniforms& material)
{
    float m_lo = material.m_cascade_k_lo[m_i];
    float m_hi = material.m_cascade_k_hi[m_i];
    float _4313;
    if (m_hi > (m_lo * 1.00010001659393310546875))
    {
        _4313 = fast::clamp(log((3.1415927410125732421875 / (2.0 * m_footprint)) / m_lo) / log(m_hi / m_lo), 0.0, 1.0);
    }
    else
    {
        _4313 = 1.0;
    }
    float m_shown = _4313;
    return mix(1.0, m_shown, material.m_far_filter);
}

static inline __attribute__((always_inline))
bool m_cascade_blends(thread const float2& m_p_domain, constant MaterialUniforms& material)
{
    bool _2594 = material.m_tile_blend != 0u;
    bool _2604;
    if (_2594)
    {
        _2604 = m_p_domain.x < (material.m_ocean_domain_size.x * 1.0099999904632568359375);
    }
    else
    {
        _2604 = _2594;
    }
    return _2604;
}

static inline __attribute__((always_inline))
float4 m_ocean_deriv_filtered_inc(thread const float2& m_world_xz, thread const float& m_footprint, thread float4& m_r_all, thread float& m_r_hidden, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _4342 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _4342;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    float4 m_d0 = m_wave_tex(m_ocean_deriv_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT);
    int param_7 = 0;
    float param_8 = m_footprint;
    float m_s0 = m_far_shown(param_7, param_8, material);
    m_r_all = m_d0;
    float4 m_f = m_d0 * m_s0;
    m_r_hidden = material.m_cascade_variance.x * (1.0 - m_s0);
    if (material.m_wave_cascade_count > 1)
    {
        float2 param_9 = material.m_cascade_domain_1;
        float2 param_10 = material.m_cascade_domain_1;
        float2 param_11 = m_world_xz;
        bool param_12 = m_cascade_blends(param_9, material);
        float4 param_13 = m_o;
        float param_14 = m_w;
        float4 m_d = m_wave_tex(m_cascade_deriv_1, param_10, param_11, param_12, param_13, param_14, SAMPLER_LINEAR_REPEAT);
        int param_15 = 1;
        float param_16 = m_footprint;
        float m_sh = m_far_shown(param_15, param_16, material);
        m_r_all += m_d;
        m_f += (m_d * m_sh);
        m_r_hidden += (material.m_cascade_variance.y * (1.0 - m_sh));
    }
    if (material.m_wave_cascade_count > 2)
    {
        float2 param_17 = material.m_cascade_domain_2;
        float2 param_18 = material.m_cascade_domain_2;
        float2 param_19 = m_world_xz;
        bool param_20 = m_cascade_blends(param_17, material);
        float4 param_21 = m_o;
        float param_22 = m_w;
        float4 m_d_1 = m_wave_tex(m_cascade_deriv_2, param_18, param_19, param_20, param_21, param_22, SAMPLER_LINEAR_REPEAT);
        int param_23 = 2;
        float param_24 = m_footprint;
        float m_sh_1 = m_far_shown(param_23, param_24, material);
        m_r_all += m_d_1;
        m_f += (m_d_1 * m_sh_1);
        m_r_hidden += (material.m_cascade_variance.z * (1.0 - m_sh_1));
    }
    if (material.m_wave_cascade_count > 3)
    {
        float2 param_25 = material.m_cascade_domain_3;
        float2 param_26 = material.m_cascade_domain_3;
        float2 param_27 = m_world_xz;
        bool param_28 = m_cascade_blends(param_25, material);
        float4 param_29 = m_o;
        float param_30 = m_w;
        float4 m_d_2 = m_wave_tex(m_cascade_deriv_3, param_26, param_27, param_28, param_29, param_30, SAMPLER_LINEAR_REPEAT);
        int param_31 = 3;
        float param_32 = m_footprint;
        float m_sh_2 = m_far_shown(param_31, param_32, material);
        m_r_all += m_d_2;
        m_f += (m_d_2 * m_sh_2);
        m_r_hidden += (material.m_cascade_variance.w * (1.0 - m_sh_2));
    }
    m_r_hidden *= material.m_far_filter;
    return m_f;
}

static inline __attribute__((always_inline))
float m_reflect_at(thread const float2& m_world_xz, thread float2& m_r_m, thread float2& m_r_n, constant MaterialUniforms& material)
{
    m_r_m = m_world_xz;
    m_r_n = float2(0.0);
    bool _4612;
    if (!true)
    {
        _4612 = material.m_wave_reflection <= 0.0;
    }
    else
    {
        _4612 = true;
    }
    if (_4612)
    {
        return 0.0;
    }
    return 0.0;
}

static inline __attribute__((always_inline))
float4 m_ocean_disp_all_inc(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_disp_tex, texture2d<float> m_cascade_disp_1, texture2d<float> m_cascade_disp_2, texture2d<float> m_cascade_disp_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _4514 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _4514;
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
float3 m_mirror_jacobian(thread const float& m_a, thread const float& m_b, thread const float& m_c, thread const float2& m_n)
{
    float2x2 _4254 = float2x2(float2(float2(m_n.x * m_n.x, m_n.x * m_n.y)), float2(float2(m_n.x * m_n.y, m_n.y * m_n.y))) * 2.0;
    float2x2 m_r = float2x2(float2(1.0, 0.0) - _4254[0], float2(0.0, 1.0) - _4254[1]);
    float2x2 m_j = (m_r * float2x2(float2(float2(m_a, m_c)), float2(float2(m_c, m_b)))) * m_r;
    return float3(m_j[0].x, m_j[1].y, m_j[1].x);
}

static inline __attribute__((always_inline))
float2 m_mirror_vec(thread const float2& m_v, thread const float2& m_n)
{
    return m_v - (m_n * (2.0 * dot(m_v, m_n)));
}

static inline __attribute__((always_inline))
float4 m_ocean_deriv_filtered(thread const float2& m_world_xz, thread const float& m_footprint, thread float4& m_r_all, thread float& m_r_hidden, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3, texture2d<float> m_ocean_disp_tex, texture2d<float> m_cascade_disp_1, texture2d<float> m_cascade_disp_2, texture2d<float> m_cascade_disp_3)
{
    float4 m_f = float4(0.0);
    m_r_all = float4(0.0);
    m_r_hidden = 0.0;
    float2 m_at = m_world_xz;
    float m_kr = 0.0;
    float4 param_2;
    float param_3;
    float2 m_n;
    float2 param_5;
    float2 param_6;
    for (int m_k = 0; m_k < 2; m_k++)
    {
        float2 param = m_at;
        float param_1 = m_footprint;
        float4 _4639 = m_ocean_deriv_filtered_inc(param, param_1, param_2, param_3, material, SAMPLER_LINEAR_REPEAT, m_ocean_deriv_tex, m_cascade_deriv_1, m_cascade_deriv_2, m_cascade_deriv_3);
        float4 m_all_k = param_2;
        float m_hidden_k = param_3;
        float4 m_f_k = _4639;
        if (m_k == 0)
        {
            m_f = m_f_k;
            m_r_all = m_all_k;
            m_r_hidden = m_hidden_k;
            float2 param_4 = m_world_xz;
            float _4654 = m_reflect_at(param_4, param_5, param_6, material);
            m_at = param_5;
            m_n = param_6;
            m_kr = _4654;
            if (m_kr <= 0.0)
            {
                break;
            }
        }
        else
        {
            float2 param_7 = m_at;
            float m_c_m = m_ocean_disp_all_inc(param_7, material, SAMPLER_LINEAR_REPEAT, m_ocean_disp_tex, m_cascade_disp_1, m_cascade_disp_2, m_cascade_disp_3).z;
            float param_8 = m_f_k.z;
            float param_9 = m_f_k.w;
            float param_10 = m_c_m;
            float2 param_11 = m_n;
            float3 m_jf = m_mirror_jacobian(param_8, param_9, param_10, param_11);
            float param_12 = m_all_k.z;
            float param_13 = m_all_k.w;
            float param_14 = m_c_m;
            float2 param_15 = m_n;
            float3 m_ja = m_mirror_jacobian(param_12, param_13, param_14, param_15);
            float2 param_16 = m_f_k.xy;
            float2 param_17 = m_n;
            float4 _4700 = m_f;
            float2 _4702 = _4700.xy + (m_mirror_vec(param_16, param_17) * m_kr);
            m_f.x = _4702.x;
            m_f.y = _4702.y;
            float4 _4711 = m_f;
            float2 _4713 = _4711.zw + (m_jf.xy * m_kr);
            m_f.z = _4713.x;
            m_f.w = _4713.y;
            float2 param_18 = m_all_k.xy;
            float2 param_19 = m_n;
            float4 _4726 = m_r_all;
            float2 _4728 = _4726.xy + (m_mirror_vec(param_18, param_19) * m_kr);
            m_r_all.x = _4728.x;
            m_r_all.y = _4728.y;
            float4 _4737 = m_r_all;
            float2 _4739 = _4737.zw + (m_ja.xy * m_kr);
            m_r_all.z = _4739.x;
            m_r_all.w = _4739.y;
            m_r_hidden += ((m_kr * m_kr) * m_hidden_k);
        }
    }
    return m_f;
}

static inline __attribute__((always_inline))
float4 m_ocean_deriv_all_inc(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _4761 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _4761;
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
            float _4873 = m_reflect_at(param_1, param_2, param_3, material);
            m_at = param_2;
            m_n = param_3;
            m_kr = _4873;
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
            float4 _4907 = m_v;
            float2 _4909 = _4907.xy + (m_mirror_vec(param_9, param_10) * m_kr);
            m_v.x = _4909.x;
            m_v.y = _4909.y;
            m_v.z += (m_kr * m_j.z);
        }
    }
    return m_v;
}

static inline __attribute__((always_inline))
float m_wf_noise32(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 m_i = floor(m_p);
    float2 m_f = m_p - m_i;
    half2 _24948 = half2(m_f) * half2(m_f);
    half2 _24951 = half2(m_f) * half(2.0);
    half2 _24953 = half2(half(3.0));
    half2 _24954 = _24953 - _24951;
    float2 m_u = float2(_24948 * _24954);
    float4 m_n = float4(half4(m_wf_lattice.gather(SAMPLER_NEAREST_REPEAT, ((m_i + float2(1.0)) / float2(256.0)), int2(0), component::w)).wzxy);
    half2 _24959 = half4(m_n).xz;
    half2 _24961 = half4(m_n).yw;
    half2 _24963 = half2(half(m_u.x));
    float2 m_m = float2(mix(_24959, _24961, _24963));
    float _7250 = float(mix(half(m_m.x), half(m_m.y), half(m_u.y)));
    return _7250;
}

static inline __attribute__((always_inline))
float m_wf_fbm(thread const float2& m_p, thread const float& m_lod, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wf_fbm_table)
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
    float _7317 = m_r;
    return _7317;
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
    half2 _24927 = half2(m_f) * half2(m_f);
    half2 _24930 = half2(m_f) * half(2.0);
    half2 _24932 = half2(half(3.0));
    half2 _24933 = _24932 - _24930;
    float2 m_u = float2(_24927 * _24933);
    float2 param = m_i;
    float4 m_c = m_wf_corners(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    half2 _24936 = half4(m_c).xz;
    half2 _24938 = half4(m_c).yw;
    half2 _24940 = half2(half(m_u.x));
    float2 m_m = float2(mix(_24936, _24938, _24940));
    float _3330 = float(mix(half(m_m.x), half(m_m.y), half(m_u.y)));
    return _3330;
}

static inline __attribute__((always_inline))
float2 m_wf_rot(thread const float2& m_p)
{
    return float2((0.800000011920928955078125 * m_p.x) - (0.60000002384185791015625 * m_p.y), (0.60000002384185791015625 * m_p.x) + (0.800000011920928955078125 * m_p.y));
}

static inline __attribute__((always_inline))
float m_shore_train_white(thread const m_ShoreTrain& m_t, thread const int& m_i, thread const float2& m_world_xz, thread const float& m_th, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wf_fbm_table)
{
    float m_brk = m_t.m_brk;
    float m_skew = m_t.m_skew;
    float m_front = m_t.m_front;
    float m_steep = m_t.m_steep;
    float2 m_dir = m_t.m_g / float2(m_t.m_k);
    float param = m_th - (m_skew * cos(m_th));
    float param_1 = 1.0 - m_front;
    float param_2;
    float _7370 = m_shore_front_warp(param, param_1, param_2);
    float m_dps = param_2;
    float m_ps = _7370;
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
    float m_trail = (0.699999988079071044921875 * exp((-m_behind) * mix(5.0, 3.0, fast::clamp(m_steep, 0.0, 1.0)))) * mix(0.449999988079071044921875, 1.0, smoothstep(0.300000011920928955078125, 0.64999997615814208984375, m_wf_fbm(param_5, param_6, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table)));
    float2 m_rq = float2(dot(m_world_xz, m_dir) * 0.25, dot(m_world_xz, float2(-m_dir.y, m_dir.x)) * 0.699999988079071044921875);
    float2 param_7 = (m_world_xz * 0.0900000035762786865234375) + float2(2.2999999523162841796875, float(m_i) * 4.69999980926513671875);
    float param_8 = 0.0;
    float2 param_9 = (m_world_xz * 0.0900000035762786865234375) - float2(float(m_i) * 3.2999999523162841796875, 7.900000095367431640625);
    float param_10 = 0.0;
    m_rq += ((float2(m_wf_fbm(param_7, param_8, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table), m_wf_fbm(param_9, param_10, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table)) - float2(0.5)) * 2.400000095367431640625);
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
    float m_torn = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_wf_fbm(param_17, param_18, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table));
    float2 m_rel_c = m_world_xz - material.m_grid_center;
    float2 _7559;
    if (material.m_mesh_open != 0u)
    {
        _7559 = m_rel_c - material.m_mesh_offset;
    }
    else
    {
        _7559 = m_rel_c;
    }
    float m_rip_far = smoothstep(12.0, 25.0, length(_7559));
    float m_rip = 1.0 - (((0.60000002384185791015625 * m_rip_far) * m_torn) * smoothstep(0.579999983310699462890625, 0.680000007152557373046875, m_rn));
    m_r_white = fast::max(m_r_white, ((m_brk * m_t.m_vary) * m_spill) * fast::max(m_rip * smoothstep(0.3499999940395355224609375, 0.949999988079071044921875, cos(m_ps)), m_trail));
    m_r_white = fast::max(m_r_white, m_t.m_drop_w * m_lip);
    return m_r_white;
}

static inline __attribute__((always_inline))
float m_shore_trains_white(thread const m_ShoreTrain& m_first, thread const m_ShoreTrain& m_second, thread const float2& m_world_xz, thread const float2& m_off, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wf_fbm_table)
{
    float m_white = 0.0;
    for (int m_i = 0; m_i < 2; m_i++)
    {
        m_ShoreTrain m_t = (m_i == 0) ? m_first : m_second;
        bool _7624 = m_t.m_amp > 0.0;
        bool _7637;
        if (_7624)
        {
            bool _7629 = m_t.m_brk > 0.0;
            bool _7636;
            if (!_7629)
            {
                _7636 = m_t.m_drop_w > 0.0;
            }
            else
            {
                _7636 = _7629;
            }
            _7637 = _7636;
        }
        else
        {
            _7637 = _7624;
        }
        if (_7637)
        {
            m_ShoreTrain param = m_t;
            int param_1 = m_i;
            float2 param_2 = m_world_xz + m_off;
            float param_3 = m_t.m_th + dot(m_t.m_g, m_off);
            m_white = fast::max(m_white, m_shore_train_white(param, param_1, param_2, param_3, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material, m_wf_lattice, SAMPLER_NEAREST_REPEAT, m_wf_fbm_table));
        }
    }
    return m_white;
}

static inline __attribute__((always_inline))
float m_foam_value_noise(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 param = m_p;
    return m_wf_noise(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
}

static inline __attribute__((always_inline))
float m_ocean_foam_all(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _2988 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _2988;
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
float m_foam_hash(thread const float2& m_p)
{
    float3 m_p3 = fract(m_p.xyx * 0.103100001811981201171875);
    m_p3 += float3(dot(m_p3, m_p3.yzx + float3(33.3300018310546875)));
    return fract((m_p3.x + m_p3.y) * m_p3.z);
}

static inline __attribute__((always_inline))
float4 m_ocean_tex(texture2d<float> m_tex, thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _3344 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3344;
    float2 param_2 = material.m_ocean_domain_size;
    float2 param_3 = m_world_xz;
    bool param_4 = material.m_tile_blend != 0u;
    float4 param_5 = m_o;
    float param_6 = m_w;
    return m_wave_tex(m_tex, param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_REPEAT);
}

static inline __attribute__((always_inline))
float2 m_wake_one(texture2d<float> m_tex, thread const float4& m_rect, thread const float2& m_world_xz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material)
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
    float4 m_t = m_tex.sample(SAMPLER_LINEAR_CLAMP, m_uv);
    return (float2(m_t.x, m_t.y + m_t.z) * smoothstep(0.0, 0.100000001490116119384765625, m_edge)) * mix(1.0, m_outside, m_rect.w);
}

static inline __attribute__((always_inline))
float2 m_wake_sample(thread const float2& m_world_xz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3)
{
    float4 param = material.m_wake_rect_0;
    float2 param_1 = m_world_xz;
    float4 param_2 = material.m_wake_rect_1;
    float2 param_3 = m_world_xz;
    float4 param_4 = material.m_wake_rect_2;
    float2 param_5 = m_world_xz;
    float4 param_6 = material.m_wake_rect_3;
    float2 param_7 = m_world_xz;
    float2 m_w = ((m_wake_one(m_wake_height_0, param, param_1, SAMPLER_LINEAR_CLAMP, material) + m_wake_one(m_wake_height_1, param_2, param_3, SAMPLER_LINEAR_CLAMP, material)) + m_wake_one(m_wake_height_2, param_4, param_5, SAMPLER_LINEAR_CLAMP, material)) + m_wake_one(m_wake_height_3, param_6, param_7, SAMPLER_LINEAR_CLAMP, material);
    if (all(m_w == float2(0.0)))
    {
        return m_w;
    }
    float2 m_cuv_r = fast::clamp(((m_world_xz - material.m_grid_center) / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float2 param_8 = m_world_xz;
    float2 param_9 = m_cuv_r;
    return m_w * smoothstep(0.0, 0.300000011920928955078125, m_depth_r(param_8, param_9, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex));
}

static inline __attribute__((always_inline))
float m_wake_foam(thread const float2& m_world_xz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3)
{
    float2 param = m_world_xz;
    return fast::min(m_wake_sample(param, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3).y, 1.0);
}

static inline __attribute__((always_inline))
float m_foam_at_with(thread const float2& m_world_xz, thread const float4& m_der, thread const float3& m_disp, thread const float& m_fade, thread const float& m_shore_white, sampler SAMPLER_LINEAR_CLAMP, texture2d_array<float> m_wf_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3, texture2d<float> m_shore_depth_tex, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3)
{
    float2 m_rel = m_world_xz - material.m_grid_center;
    float2 _3517;
    if (material.m_mesh_open != 0u)
    {
        _3517 = m_rel - material.m_mesh_offset;
    }
    else
    {
        _3517 = m_rel;
    }
    float m_view_dist = length(_3517);
    float2 param = (m_world_xz * 1.2999999523162841796875) + float2(3.099999904632568359375);
    float2 param_1 = (m_world_xz * 1.2999999523162841796875) - float2(5.30000019073486328125);
    float2 m_wander = float2(m_foam_value_noise(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT), m_foam_value_noise(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) - float2(0.5);
    float2 param_2 = m_world_xz + (m_wander * 0.5);
    float m_amount = m_ocean_foam_all(param_2, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3) * m_fade;
    bool _3559 = material.m_wave_cascade_count > 1;
    bool _3566;
    if (_3559)
    {
        _3566 = material.m_foam_crest_threshold > (-50.0);
    }
    else
    {
        _3566 = _3559;
    }
    if (_3566)
    {
        float m_s = -material.m_choppiness;
        float m_dxz = m_disp.z;
        float m_jacobian = ((1.0 + (m_s * m_der.z)) * (1.0 + (m_s * m_der.w))) - (((m_s * m_s) * m_dxz) * m_dxz);
        m_amount = fast::max(m_amount, fast::clamp((material.m_foam_crest_threshold - m_jacobian) / 0.25, 0.0, 1.0) * m_fade);
    }
    if (material.m_foam_streaks > 0.0)
    {
        float2 m_sd = material.m_foam_streak_dir;
        float m_lane = floor(dot(m_world_xz, float2(-m_sd.y, m_sd.x)) * 3.0);
        float2 param_3 = float2(m_lane, 3.7000000476837158203125);
        float m_d1 = 1.5 + (5.0 * m_foam_hash(param_3));
        float2 param_4 = float2(m_lane, 9.1000003814697265625);
        float m_d2 = 4.0 + (8.0 * m_foam_hash(param_4));
        float2 param_5 = m_world_xz - (m_sd * m_d1);
        float2 param_6 = m_world_xz - (m_sd * m_d2);
        float m_trail = fast::min(fast::max(m_ocean_tex(m_ocean_foam_tex, param_5, material, SAMPLER_LINEAR_REPEAT).x * (1.0 - (m_d1 / 14.0)), m_ocean_tex(m_ocean_foam_tex, param_6, material, SAMPLER_LINEAR_REPEAT).x * (1.0 - (m_d2 / 14.0))), 1.0);
        m_amount = fast::max(m_amount, ((0.800000011920928955078125 * m_trail) * m_fade) * material.m_foam_streaks);
        float m_along = dot(m_world_xz, m_sd);
        float2 param_7 = float2(m_along * 0.0199999995529651641845703125, 3.099999904632568359375);
        float2 param_8 = float2(m_along * 0.100000001490116119384765625, 8.30000019073486328125);
        float m_across = (dot(m_world_xz, float2(-m_sd.y, m_sd.x)) + (1.5 * m_foam_value_noise(param_7, m_wf_lattice, SAMPLER_NEAREST_REPEAT))) + (0.4000000059604644775390625 * m_foam_value_noise(param_8, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
        float2 m_sq = float2(m_along * 0.07999999821186065673828125, m_across * 4.0);
        float2 param_9 = m_sq;
        float2 param_10 = (m_sq * float2(3.0, 2.099999904632568359375)) + float2(5.0);
        float2 param_11 = (m_sq * float2(9.0, 1.2999999523162841796875)) + float2(11.0);
        float m_v = ((0.550000011920928955078125 * m_foam_value_noise(param_9, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.300000011920928955078125 * m_foam_value_noise(param_10, m_wf_lattice, SAMPLER_NEAREST_REPEAT))) + (0.1500000059604644775390625 * m_foam_value_noise(param_11, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
        float2 param_12 = float2(m_along * 0.25, m_across * 2.0) + float2(3.0);
        float m_broken = smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_foam_value_noise(param_12, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
        float2 param_13 = float2(m_along * 0.00999999977648258209228515625, m_across * 0.02999999932944774627685546875);
        float m_streak = (smoothstep(0.550000011920928955078125, 0.7799999713897705078125, m_v) * m_broken) * (0.60000002384185791015625 + (0.4000000059604644775390625 * m_foam_value_noise(param_13, m_wf_lattice, SAMPLER_NEAREST_REPEAT)));
        m_streak = mix(m_streak, 0.0599999986588954925537109375, fast::clamp(((0.00200000009499490261077880859375 * m_view_dist) * 4.0) - 0.20000000298023223876953125, 0.0, 1.0));
        m_amount = fast::max(m_amount, ((0.60000002384185791015625 * m_streak) * m_fade) * material.m_foam_streaks);
    }
    m_amount = fast::max(m_amount, m_shore_white);
    float2 param_14 = m_world_xz - (m_disp.xy * (material.m_choppiness * m_fade));
    m_amount = fast::max(m_amount, m_wake_foam(param_14, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3));
    if (m_amount < 0.001000000047497451305389404296875)
    {
        return 0.0;
    }
    float m_s_1 = (-material.m_choppiness) * m_fade;
    float m_jac = ((1.0 + (m_s_1 * m_der.z)) * (1.0 + (m_s_1 * m_der.w))) - (((m_s_1 * m_s_1) * m_disp.z) * m_disp.z);
    m_amount *= mix(1.2000000476837158203125, 0.85000002384185791015625, smoothstep(0.4000000059604644775390625, 1.39999997615814208984375, m_jac));
    float2 param_15 = m_world_xz;
    float4 param_16;
    float _3853 = m_flow_phases(param_15, param_16, material);
    float4 m_o = param_16;
    float m_w = _3853;
    float m_footprint = (0.00200000009499490261077880859375 * m_view_dist) + 0.00200000009499490261077880859375;
    float m_f = 0.0;
    float2 _3872;
    float _3897;
    for (int m_k = 0; m_k < 2; m_k++)
    {
        if (m_k == 0)
        {
            _3872 = m_o.xy;
        }
        else
        {
            _3872 = m_o.zw;
        }
        float2 param_17 = m_world_xz - _3872;
        float param_18 = m_amount;
        float param_19 = m_footprint;
        float m_f_k = m_foam_structure(param_17, param_18, param_19, m_wf_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material);
        if (m_w >= 1.0)
        {
            m_f = m_f_k;
            break;
        }
        if (m_k == 0)
        {
            _3897 = m_w;
        }
        else
        {
            _3897 = 1.0 - m_w;
        }
        m_f += (m_f_k * _3897);
    }
    return m_f;
}

static inline __attribute__((always_inline))
float m_weather_open_profile(thread const float& m_z, thread const float& m_z0)
{
    return log(fast::max(m_z, 1.5 * m_z0) / m_z0) / log(10.0 / m_z0);
}

static inline __attribute__((always_inline))
float m_weather_shelter_factor(thread float& m_z, thread const float& m_z0, thread const float4& m_c)
{
    m_z = fast::max(m_z, 0.00999999977648258209228515625);
    float m_f = 1.0;
    bool _9305 = m_c.x > 0.0500000007450580596923828125;
    bool _9311;
    if (_9305)
    {
        _9311 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _9311 = _9305;
    }
    if (_9311)
    {
        float m_zb = fast::max(60.0, 4.0 * m_c.x);
        if (m_z < m_zb)
        {
            float m_d = 0.699999988079071044921875 * m_c.x;
            float m_z0c = 0.100000001490116119384765625 * m_c.x;
            float param = m_zb;
            float param_1 = m_z0;
            float m_ub = m_weather_open_profile(param, param_1);
            float m_span = log((m_zb - m_d) / m_z0c);
            float _9351;
            if (m_z >= m_c.x)
            {
                _9351 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _9351 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _9351;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _9398 = m_c.z < 1.0;
    bool _9404;
    if (_9398)
    {
        _9404 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _9404 = _9398;
    }
    if (_9404)
    {
        m_f *= mix(m_c.z, 1.0, smoothstep(m_c.w, 2.0 * m_c.w, m_z));
    }
    return fast::clamp(m_f, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_weather_patch_hash(thread const int& m_x, thread const int& m_y)
{
    uint m_h = (uint(m_x & 1023) * 1597334677u) ^ (uint(m_y & 1023) * 3812015801u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_weather_patch_value(thread const float2& m_p)
{
    float2 m_f = floor(m_p);
    int2 m_i = int2(m_f);
    float2 m_t = m_p - m_f;
    float2 m_u = (m_t * m_t) * (float2(3.0) - (m_t * 2.0));
    int param = m_i.x;
    int param_1 = m_i.y;
    float m_a = m_weather_patch_hash(param, param_1);
    int param_2 = m_i.x + 1;
    int param_3 = m_i.y;
    float m_b = m_weather_patch_hash(param_2, param_3);
    int param_4 = m_i.x;
    int param_5 = m_i.y + 1;
    float m_cc = m_weather_patch_hash(param_4, param_5);
    int param_6 = m_i.x + 1;
    int param_7 = m_i.y + 1;
    float m_d = m_weather_patch_hash(param_6, param_7);
    return mix(mix(m_a, m_b, m_u.x), mix(m_cc, m_d, m_u.x), m_u.y);
}

static inline __attribute__((always_inline))
float m_weather_patch(thread const float2& m_xz, thread const float& m_z, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms)
{
    float m_fade = 1.0 - smoothstep(0.5 / ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u], 2.0 / ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u], m_z);
    if ((((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[3u] <= 0.0) || (m_fade <= 0.0))
    {
        return 1.0;
    }
    float2 m_q = (m_xz - global_shader_uniforms.data[material.m_weather_patch_info].xy) * ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u];
    float2 param = m_q;
    float2 param_1 = (m_q * 2.0) + float2(17.0);
    float m_n = (0.64999997615814208984375 * m_weather_patch_value(param)) + (0.3499999940395355224609375 * m_weather_patch_value(param_1));
    return fast::max(1.0 + ((m_fade * ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[3u]) * (m_n - 0.5)), 0.0500000007450580596923828125);
}

static inline __attribute__((always_inline))
float4 m_weather_terrain(thread const float2& m_xz, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms, texture2d<float> m_weather_terrain_map)
{
    bool _9428 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[2u] <= 0.0;
    bool _9438;
    if (!_9428)
    {
        _9438 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_rect])[2u] <= 0.0;
    }
    else
    {
        _9438 = _9428;
    }
    if (_9438)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float2 m_u = (m_xz - global_shader_uniforms.data[material.m_weather_terrain_rect].xy) / global_shader_uniforms.data[material.m_weather_terrain_rect].zw;
    bool _9460 = m_u.x < 0.0;
    bool _9467;
    if (!_9460)
    {
        _9467 = m_u.y < 0.0;
    }
    else
    {
        _9467 = _9460;
    }
    bool _9474;
    if (!_9467)
    {
        _9474 = m_u.x > 1.0;
    }
    else
    {
        _9474 = _9467;
    }
    bool _9481;
    if (!_9474)
    {
        _9481 = m_u.y > 1.0;
    }
    else
    {
        _9481 = _9474;
    }
    if (_9481)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float4 m_t = m_weather_terrain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_u, level(0.0));
    m_t.w += ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[0u];
    return m_t;
}

static inline __attribute__((always_inline))
float3 m_weather_terrain_wind(thread const float4& m_t, thread const float2& m_mean, thread const float& m_h, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms)
{
    float m_fade = exp((-fast::max(m_h, 0.0)) / fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[1u], 1.0));
    float m_w = 1.0 + ((m_t.x - 1.0) * m_fade);
    float m_a = m_t.y * m_fade;
    float2 m_m = float2((m_mean.x * cos(m_a)) - (m_mean.y * sin(m_a)), (m_mean.x * sin(m_a)) + (m_mean.y * cos(m_a))) * m_w;
    return float3(m_m.x, (length(m_m) * m_t.z) * m_fade, m_m.y);
}

static inline __attribute__((always_inline))
float3 m_weather_gust(thread const float3& m_wp, thread const float2& m_mean10, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms, texture2d<float> m_weather_gusts)
{
    float m_speed = length(m_mean10);
    bool _8702 = m_speed < 0.001000000047497451305389404296875;
    bool _8712;
    if (!_8702)
    {
        _8712 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _8712 = _8702;
    }
    if (_8712)
    {
        return float3(0.0);
    }
    float m_sigma = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] * m_speed;
    float2 m_ea = global_shader_uniforms.data[material.m_weather_wind_info].xy;
    float2 m_ec = float2(-m_ea.y, m_ea.x);
    float m_a = dot(m_wp.xz, m_ea);
    float m_cr = dot(m_wp.xz, m_ec);
    float3 m_g = float3(0.0);
    for (int m_i = 0; m_i < 24; m_i++)
    {
        float4 m_w = m_weather_gusts.read(uint2(int2(m_i, 0)), 0);
        float m_v = m_w.z * cos(((m_w.x * m_a) + (m_w.y * m_cr)) + m_w.w);
        if (m_i < 8)
        {
            m_g.x += m_v;
        }
        else
        {
            if (m_i < 16)
            {
                m_g.y += m_v;
            }
            else
            {
                m_g.z += m_v;
            }
        }
    }
    float2 m_along = m_mean10 / float2(m_speed);
    float2 m_across = float2(-m_along.y, m_along.x);
    float2 m_hz = ((m_along * m_g.x) + (m_across * m_g.y)) * m_sigma;
    return float3(m_hz.x, m_g.z * m_sigma, m_hz.y);
}

static inline __attribute__((always_inline))
uint m_weather_eddy_hash(thread const int3& m_c)
{
    uint3 m_u = uint3(m_c) & uint3(255u);
    uint m_h = ((m_u.x * 73856093u) ^ (m_u.y * 19349663u)) ^ (m_u.z * 83492791u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return m_h;
}

static inline __attribute__((always_inline))
float m_weather_eddy_noise(thread const float3& m_x, thread const int& m_seed, thread float3& m_grad)
{
    float3 m_fl = floor(m_x);
    int3 m_i = int3(m_fl) + (int3(m_seed) * int3(31, 57, 113));
    float3 m_f = m_x - m_fl;
    float3 m_u = ((m_f * m_f) * m_f) * ((m_f * ((m_f * 6.0) - float3(15.0))) + float3(10.0));
    float3 m_du = ((m_f * 30.0) * m_f) * ((m_f * (m_f - float3(2.0))) + float3(1.0));
    int3 param = m_i;
    float m_a = float(m_weather_eddy_hash(param) & 16777215u) * 5.9604644775390625e-08;
    int3 param_1 = m_i + int3(1, 0, 0);
    float m_b = float(m_weather_eddy_hash(param_1) & 16777215u) * 5.9604644775390625e-08;
    int3 param_2 = m_i + int3(0, 1, 0);
    float m_c = float(m_weather_eddy_hash(param_2) & 16777215u) * 5.9604644775390625e-08;
    int3 param_3 = m_i + int3(1, 1, 0);
    float m_d = float(m_weather_eddy_hash(param_3) & 16777215u) * 5.9604644775390625e-08;
    int3 param_4 = m_i + int3(0, 0, 1);
    float m_e = float(m_weather_eddy_hash(param_4) & 16777215u) * 5.9604644775390625e-08;
    int3 param_5 = m_i + int3(1, 0, 1);
    float m_g = float(m_weather_eddy_hash(param_5) & 16777215u) * 5.9604644775390625e-08;
    int3 param_6 = m_i + int3(0, 1, 1);
    float m_h = float(m_weather_eddy_hash(param_6) & 16777215u) * 5.9604644775390625e-08;
    int3 param_7 = m_i + int3(1);
    float m_k = float(m_weather_eddy_hash(param_7) & 16777215u) * 5.9604644775390625e-08;
    float m_k1 = m_b - m_a;
    float m_k2 = m_c - m_a;
    float m_k3 = m_e - m_a;
    float m_k4 = ((m_a - m_b) - m_c) + m_d;
    float m_k5 = ((m_a - m_c) - m_e) + m_h;
    float m_k6 = ((m_a - m_b) - m_e) + m_g;
    float m_k7 = (((((((-m_a) + m_b) + m_c) - m_d) + m_e) - m_g) - m_h) + m_k;
    m_grad = m_du * float3(((m_k1 + (m_k4 * m_u.y)) + (m_k6 * m_u.z)) + ((m_k7 * m_u.y) * m_u.z), ((m_k2 + (m_k5 * m_u.z)) + (m_k4 * m_u.x)) + ((m_k7 * m_u.z) * m_u.x), ((m_k3 + (m_k6 * m_u.x)) + (m_k5 * m_u.y)) + ((m_k7 * m_u.x) * m_u.y));
    return (((((((m_a + (m_k1 * m_u.x)) + (m_k2 * m_u.y)) + (m_k3 * m_u.z)) + ((m_k4 * m_u.x) * m_u.y)) + ((m_k5 * m_u.y) * m_u.z)) + ((m_k6 * m_u.z) * m_u.x)) + (((m_k7 * m_u.x) * m_u.y) * m_u.z)) - 0.5;
}

static inline __attribute__((always_inline))
float3 m_weather_eddy(thread const float3& m_wp, thread const float& m_h, thread const float& m_sigma, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms)
{
    float m_inv = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[2u];
    float m_s = m_h * m_inv;
    bool _8467 = m_inv <= 0.0;
    bool _8477;
    if (!_8467)
    {
        _8477 = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] <= 0.0;
    }
    else
    {
        _8477 = _8467;
    }
    if (((_8477 || (m_sigma <= 0.0)) || (m_s <= 0.0)) || (m_s >= 4.0))
    {
        return float3(0.0);
    }
    float3 m_q = float3((m_wp.x - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[0u]) * m_inv, (m_wp.y * m_inv) + ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[3u], (m_wp.z - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[1u]) * m_inv);
    float m_sr = fast::min(m_s, 1.0);
    float _8525;
    if (m_s < 1.0)
    {
        _8525 = (((15.0 * m_sr) - (((10.0 * m_sr) * m_sr) * m_sr)) + (((((3.0 * m_sr) * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _8525 = 1.0;
    }
    float m_ramp = _8525;
    float _8554;
    if (m_s < 1.0)
    {
        _8554 = ((15.0 - ((30.0 * m_sr) * m_sr)) + ((((15.0 * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _8554 = 0.0;
    }
    float m_ramp_slope = _8554;
    float m_t = fast::clamp((m_s - 2.0) * 0.5, 0.0, 1.0);
    float m_fade = 1.0 - ((m_t * m_t) * (3.0 - (2.0 * m_t)));
    float _8591;
    if (m_s > 2.0)
    {
        _8591 = ((-3.0) * m_t) * (1.0 - m_t);
    }
    else
    {
        _8591 = 0.0;
    }
    float m_fade_slope = _8591;
    float m_r = m_ramp * m_fade;
    float m_rs = (m_ramp_slope * m_fade) + (m_ramp * m_fade_slope);
    float3x3 m_turn = transpose(float3x3(float3(0.0, 0.800000011920928955078125, 0.60000002384185791015625), float3(-0.800000011920928955078125, 0.36000001430511474609375, -0.4799999892711639404296875), float3(-0.60000002384185791015625, -0.4799999892711639404296875, 0.63999998569488525390625)));
    float3 m_tq = m_turn * m_q;
    float3 param = m_tq;
    int param_1 = 0;
    float3 param_2;
    float _8634 = m_weather_eddy_noise(param, param_1, param_2);
    float3 m_g0 = param_2;
    float m_n0 = _8634;
    float3 param_3 = m_tq;
    int param_4 = 1;
    float3 param_5;
    float _8641 = m_weather_eddy_noise(param_3, param_4, param_5);
    float3 m_g1 = param_5;
    float3 param_6 = m_tq;
    int param_7 = 2;
    float3 param_8;
    float _8649 = m_weather_eddy_noise(param_6, param_7, param_8);
    float3 m_g2 = param_8;
    float m_n2 = _8649;
    m_g0 *= m_turn;
    m_g1 *= m_turn;
    m_g2 *= m_turn;
    float3 m_curl = (float3(m_g2.y - m_g1.z, m_g0.z - m_g2.x, m_g1.x - m_g0.y) * m_r) + float3(m_rs * m_n2, 0.0, (-m_rs) * m_n0);
    return m_curl * (((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] * m_sigma);
}

static inline __attribute__((always_inline))
float3 m_weather_vortex(thread const float3& m_wp, thread const float& m_h, thread const float4& m_v, thread const float& m_up)
{
    float m_R = m_v.z;
    float2 m_d = m_wp.xz - m_v.xy;
    float m_r = length(m_d);
    bool _9579 = m_R <= 0.0;
    bool _9587;
    if (!_9579)
    {
        _9587 = m_r > (5.0 * m_R);
    }
    else
    {
        _9587 = _9579;
    }
    bool _9595;
    if (!_9587)
    {
        _9595 = m_h > (10.0 * m_R);
    }
    else
    {
        _9595 = _9587;
    }
    if (_9595)
    {
        return float3(0.0);
    }
    float m_q = m_r / m_R;
    float m_sw = abs(m_v.w);
    float _9611;
    if (m_q < 1.0)
    {
        _9611 = m_q;
    }
    else
    {
        _9611 = 1.0 / m_q;
    }
    float m_vt = (m_sw * _9611) * (1.0 - smoothstep(3.0, 5.0, m_q));
    float m_vh = 1.0 - smoothstep(4.0 * m_R, 10.0 * m_R, m_h);
    float3 m_w = float3(0.0, m_up * exp((-m_q) * m_q), 0.0);
    if (m_r > 9.9999997473787516355514526367188e-05)
    {
        float2 m_rad = m_d / float2(m_r);
        float2 m_tg = float2(-m_rad.y, m_rad.x) * sign(m_v.w);
        float m_inflow = (((0.300000011920928955078125 * m_sw) * fast::min(m_q, 1.0)) * (1.0 - smoothstep(0.5 * m_R, m_R, m_h))) * (1.0 - smoothstep(2.0, 4.0, m_q));
        float2 _9684 = (m_tg * m_vt) - (m_rad * m_inflow);
        m_w.x = _9684.x;
        m_w.z = _9684.y;
    }
    return m_w * m_vh;
}

static inline __attribute__((always_inline))
float3 m_weather_vortices(thread const float3& m_wp, thread const float& m_h, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms)
{
    float3 param = m_wp;
    float param_1 = m_h;
    float4 param_2 = global_shader_uniforms.data[material.m_weather_vortex_0];
    float param_3 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[0u];
    float3 param_4 = m_wp;
    float param_5 = m_h;
    float4 param_6 = global_shader_uniforms.data[material.m_weather_vortex_1];
    float param_7 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[1u];
    float3 param_8 = m_wp;
    float param_9 = m_h;
    float4 param_10 = global_shader_uniforms.data[material.m_weather_vortex_2];
    float param_11 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[2u];
    float3 param_12 = m_wp;
    float param_13 = m_h;
    float4 param_14 = global_shader_uniforms.data[material.m_weather_vortex_3];
    float param_15 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[3u];
    return ((m_weather_vortex(param, param_1, param_2, param_3) + m_weather_vortex(param_4, param_5, param_6, param_7)) + m_weather_vortex(param_8, param_9, param_10, param_11)) + m_weather_vortex(param_12, param_13, param_14, param_15);
}

static inline __attribute__((always_inline))
float m_weather_erf(thread const float& m_x)
{
    float m_t = 1.0 / (1.0 + (0.3275910913944244384765625 * abs(m_x)));
    float m_y = 1.0 - ((((((((((1.0614054203033447265625 * m_t) - 1.45315206050872802734375) * m_t) + 1.42141377925872802734375) * m_t) - 0.284496724605560302734375) * m_t) + 0.254829585552215576171875) * m_t) * exp((-m_x) * m_x));
    return sign(m_x) * m_y;
}

static inline __attribute__((always_inline))
float m_weather_wood_profile(thread const float& m_x)
{
    float _8886;
    if (m_x <= 0.0)
    {
        _8886 = 0.0;
    }
    else
    {
        float param = 0.699999988079071044921875 * m_x;
        _8886 = (1.5499999523162841796875 * powr(m_x, 0.16666667163372039794921875)) * (1.0 - m_weather_erf(param));
    }
    return _8886;
}

static inline __attribute__((always_inline))
float3 m_weather_gust_front(thread const float3& m_wp, thread const float& m_h, thread const float4& m_a, thread const float4& m_b, thread const float4& m_c)
{
    if (m_b.x == 0.0)
    {
        return float3(0.0);
    }
    float2 m_rel = m_wp.xz - m_a.xy;
    float m_along = dot(m_rel, m_a.zw);
    float m_since = m_c.w - (m_along / m_b.w);
    bool _8930 = m_along < 0.0;
    bool _8938;
    if (!_8930)
    {
        _8938 = m_along > m_b.z;
    }
    else
    {
        _8938 = _8930;
    }
    if (_8938 || (m_since <= 0.0))
    {
        return float3(0.0);
    }
    float _8950;
    if (m_since < m_c.x)
    {
        _8950 = m_since / m_c.x;
    }
    else
    {
        _8950 = exp((-(m_since - m_c.x)) / m_c.y);
    }
    float m_env = _8950;
    float m_across = length(m_rel - (m_a.zw * m_along));
    float m_fade = exp((((-0.5) * m_across) * m_across) / (m_b.y * m_b.y)) * (1.0 - smoothstep(0.60000002384185791015625 * m_b.z, m_b.z, m_along));
    float m_ref = fast::min(10.0, 0.18359999358654022216796875 * m_c.z);
    float param = fast::max(m_h, 0.0) / m_c.z;
    float param_1 = m_ref / m_c.z;
    float m_prof = m_weather_wood_profile(param) / m_weather_wood_profile(param_1);
    return float3(m_a.z, 0.0, m_a.w) * (((m_b.x * m_env) * m_fade) * m_prof);
}

static inline __attribute__((always_inline))
float3 m_weather_gust_fronts(thread const float3& m_wp, thread const float& m_h, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms)
{
    float3 param = m_wp;
    float param_1 = m_h;
    float4 param_2 = global_shader_uniforms.data[material.m_weather_gust_front_0a];
    float4 param_3 = global_shader_uniforms.data[material.m_weather_gust_front_0b];
    float4 param_4 = global_shader_uniforms.data[material.m_weather_gust_front_0c];
    float3 param_5 = m_wp;
    float param_6 = m_h;
    float4 param_7 = global_shader_uniforms.data[material.m_weather_gust_front_1a];
    float4 param_8 = global_shader_uniforms.data[material.m_weather_gust_front_1b];
    float4 param_9 = global_shader_uniforms.data[material.m_weather_gust_front_1c];
    float3 param_10 = m_wp;
    float param_11 = m_h;
    float4 param_12 = global_shader_uniforms.data[material.m_weather_gust_front_2a];
    float4 param_13 = global_shader_uniforms.data[material.m_weather_gust_front_2b];
    float4 param_14 = global_shader_uniforms.data[material.m_weather_gust_front_2c];
    float3 param_15 = m_wp;
    float param_16 = m_h;
    float4 param_17 = global_shader_uniforms.data[material.m_weather_gust_front_3a];
    float4 param_18 = global_shader_uniforms.data[material.m_weather_gust_front_3b];
    float4 param_19 = global_shader_uniforms.data[material.m_weather_gust_front_3c];
    return ((m_weather_gust_front(param, param_1, param_2, param_3, param_4) + m_weather_gust_front(param_5, param_6, param_7, param_8, param_9)) + m_weather_gust_front(param_10, param_11, param_12, param_13, param_14)) + m_weather_gust_front(param_15, param_16, param_17, param_18, param_19);
}

static inline __attribute__((always_inline))
float3 m_weather_wind(thread const float3& m_wp, thread const float& m_height, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms, texture2d<float> m_weather_gusts, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map)
{
    bool _9768 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _9777;
    if (!_9768)
    {
        _9777 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _9777 = _9768;
    }
    if (_9777)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _9835 = m_su.x >= 0.0;
        bool _9841;
        if (_9835)
        {
            _9841 = m_su.y >= 0.0;
        }
        else
        {
            _9841 = _9835;
        }
        bool _9847;
        if (_9841)
        {
            _9847 = m_su.x <= 1.0;
        }
        else
        {
            _9847 = _9841;
        }
        bool _9853;
        if (_9847)
        {
            _9853 = m_su.y <= 1.0;
        }
        else
        {
            _9853 = _9847;
        }
        if (_9853)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _9874 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _9874;
    float param_3 = m_z;
    float param_4 = m_z0;
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_weather_open_profile(param_3, param_4) * m_f) * m_weather_patch(param_5, param_6, material, global_shader_uniforms));
    float3 m_mean = float3(m_m.x, 0.0, m_m.y);
    float m_gs = 1.0;
    float2 param_7 = m_wp.xz;
    float4 m_t = m_weather_terrain(param_7, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material, global_shader_uniforms, m_weather_terrain_map);
    bool _9906 = m_t.x != 1.0;
    bool _9913;
    if (!_9906)
    {
        _9913 = m_t.y != 0.0;
    }
    else
    {
        _9913 = _9906;
    }
    bool _9920;
    if (!_9913)
    {
        _9920 = m_t.z != 0.0;
    }
    else
    {
        _9920 = _9913;
    }
    if (_9920)
    {
        float4 param_8 = m_t;
        float2 param_9 = m_m;
        float param_10 = m_z;
        m_mean = m_weather_terrain_wind(param_8, param_9, param_10, material, global_shader_uniforms);
        float _9933;
        if (length(m_m) > 9.9999997473787516355514526367188e-05)
        {
            _9933 = length(m_mean.xz) / length(m_m);
        }
        else
        {
            _9933 = 1.0;
        }
        m_gs = _9933;
    }
    float3 param_11 = m_wp;
    float2 param_12 = m_m10;
    float3 param_13 = m_wp;
    float param_14 = m_z;
    float param_15 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] * length(m_m10);
    float3 param_16 = m_wp;
    float param_17 = m_z;
    float3 param_18 = m_wp;
    float param_19 = m_z;
    return ((m_mean + ((m_weather_gust(param_11, param_12, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material, global_shader_uniforms, m_weather_gusts) + m_weather_eddy(param_13, param_14, param_15, material, global_shader_uniforms)) * (sqrt(m_f) * m_gs))) + m_weather_vortices(param_16, param_17, material, global_shader_uniforms)) + m_weather_gust_fronts(param_18, param_19, material, global_shader_uniforms);
}

static inline __attribute__((always_inline))
float m_water_short_slope_var(thread const float& m_u10)
{
    return 0.0005000000237487256526947021484375 + ((0.0024999999441206455230712890625 + (0.00511999987065792083740234375 * m_u10)) * smoothstep(0.699999988079071044921875, 2.5, m_u10));
}

static inline __attribute__((always_inline))
float m_water_cats_paw(thread const float2& m_xz, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms, texture2d<float> m_weather_gusts, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map)
{
    bool _9988 = !(material.m_cats_paws != 0u);
    bool _9997;
    if (!_9988)
    {
        _9997 = !(material.m_weather_possible != 0u);
    }
    else
    {
        _9997 = _9988;
    }
    bool _10006;
    if (!_9997)
    {
        _10006 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _10006 = _9997;
    }
    if (_10006)
    {
        return 1.0;
    }
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float3 param = float3(m_xz.x, 0.0, m_xz.y);
    float param_1 = 2.0;
    float3 m_w = m_weather_wind(param, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material, global_shader_uniforms, m_weather_gusts, m_weather_terrain_map, m_weather_wind_map, m_weather_shelter_map);
    float param_2 = 2.0;
    float param_3 = m_z0;
    float m_u_local = length(m_w.xz) / fast::max(m_weather_open_profile(param_2, param_3), 0.001000000047497451305389404296875);
    float param_4 = m_u_local;
    float param_5 = length(m_m10);
    return fast::clamp(m_water_short_slope_var(param_4) / m_water_short_slope_var(param_5), 0.100000001490116119384765625, 4.0);
}

static inline __attribute__((always_inline))
float4 m_cascade_tex(texture2d<float> m_tex, thread const float2& m_domain, thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _3151 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3151;
    float2 param_2 = m_domain;
    float2 param_3 = m_domain;
    float2 param_4 = m_world_xz;
    bool param_5 = m_cascade_blends(param_2, material);
    float4 param_6 = m_o;
    float param_7 = m_w;
    return m_wave_tex(m_tex, param_3, param_4, param_5, param_6, param_7, SAMPLER_LINEAR_REPEAT);
}

static inline __attribute__((always_inline))
float2 m_grid_bspline_slope(texture2d<float> m_p_tex, thread const float2& m_p_uv, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 m_sz = float2(int2(m_p_tex.get_width(), m_p_tex.get_height()));
    float2 m_p = (m_p_uv * m_sz) - float2(0.5);
    float2 m_i = floor(m_p);
    float2 m_f = m_p - m_i;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g1 = ((((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0)) + m_w3;
    float2 m_g0 = float2(1.0) - m_g1;
    float2 m_h0 = ((m_i - float2(0.5)) + (m_w1 / m_g0)) / m_sz;
    float2 m_h1 = ((m_i + float2(1.5)) + (m_w3 / m_g1)) / m_sz;
    float2 m_a1 = (m_f * 2.0) - (m_f2 * 1.5);
    float2 m_a3 = m_f2 * 0.5;
    float2 m_d = (float2(0.5) + m_f) - m_f2;
    float2 m_k0 = ((m_i - float2(0.5)) + (m_a1 / m_d)) / m_sz;
    float2 m_k1 = ((m_i + float2(1.5)) + (m_a3 / m_d)) / m_sz;
    float m_x = (m_g0.y * (m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_k1.x, m_h0.y), level(0.0)).x - m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_k0.x, m_h0.y), level(0.0)).x)) + (m_g1.y * (m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_k1.x, m_h1.y), level(0.0)).x - m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_k0.x, m_h1.y), level(0.0)).x));
    float m_y = (m_g0.x * (m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h0.x, m_k1.y), level(0.0)).x - m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h0.x, m_k0.y), level(0.0)).x)) + (m_g1.x * (m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h1.x, m_k1.y), level(0.0)).x - m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h1.x, m_k0.y), level(0.0)).x));
    return (float2(m_x, m_y) * m_d) * m_sz;
}

static inline __attribute__((always_inline))
float m_wake_height(thread const float2& m_world_xz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3)
{
    float2 param = m_world_xz;
    return m_wake_sample(param, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3).x;
}

static inline __attribute__((always_inline))
float3 m_surface_normal_pixel(thread const float2& m_world_xz, thread const float4& m_der, thread const float3& m_disp, thread const float& m_fade, thread const float& m_depth, thread const float3& m_shore_tx, thread const float3& m_shore_tz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3, texture2d<float> m_ripple_height_tex)
{
    float2 m_rel = m_world_xz - material.m_grid_center;
    float2 m_cuv_r = fast::clamp((m_rel / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float m_s = (-material.m_choppiness) * m_fade;
    float m_dxz = m_disp.z;
    float2 param = m_cuv_r;
    float2 m_r_slope = m_grid_bspline_slope(m_ripple_height_tex, param, SAMPLER_LINEAR_CLAMP) / material.m_ripple_domain_size;
    float m_rx = m_r_slope.x;
    float m_rz = m_r_slope.y;
    float m_wet_w = smoothstep(0.0, 0.1500000059604644775390625, m_depth);
    m_rx *= m_wet_w;
    m_rz *= m_wet_w;
    float2 m_wake_xz = m_world_xz + (m_disp.xy * m_s);
    float2 param_1 = m_wake_xz + float2(0.119999997317790985107421875, 0.0);
    float2 param_2 = m_wake_xz - float2(0.119999997317790985107421875, 0.0);
    m_rx += ((m_wake_height(param_1, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3) - m_wake_height(param_2, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3)) / 0.23999999463558197021484375);
    float2 param_3 = m_wake_xz + float2(0.0, 0.119999997317790985107421875);
    float2 param_4 = m_wake_xz - float2(0.0, 0.119999997317790985107421875);
    m_rz += ((m_wake_height(param_3, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3) - m_wake_height(param_4, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3)) / 0.23999999463558197021484375);
    float3 m_tx = float3(1.0 + (m_s * m_der.z), (m_der.x * m_fade) + m_rx, m_s * m_dxz);
    float3 m_tz = float3(m_s * m_dxz, (m_der.y * m_fade) + m_rz, 1.0 + (m_s * m_der.w));
    m_tx += m_shore_tx;
    m_tz += m_shore_tz;
    return fast::normalize(cross(m_tz, m_tx));
}

static inline __attribute__((always_inline))
float m_roller_crest(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _5758 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _5758;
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
    float2 _5870;
    float _5876;
    float _5887;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        if (m_i == 0)
        {
            _5870 = float2(0.0);
        }
        else
        {
            if (m_i == 1)
            {
                _5876 = 1.2000000476837158203125;
            }
            else
            {
                _5876 = (m_i == 2) ? (-1.2000000476837158203125) : 0.0;
            }
            if (m_i == 3)
            {
                _5887 = 1.2000000476837158203125;
            }
            else
            {
                _5887 = (m_i == 4) ? (-1.2000000476837158203125) : 0.0;
            }
            _5870 = float2(_5876, _5887);
        }
        float2 m_o = _5870;
        float2 param = m_c + m_o;
        m_m += m_ocean_foam_all(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3);
        float2 param_1 = m_c + m_o;
        m_cr += m_roller_crest(param_1, material, SAMPLER_LINEAR_REPEAT, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
    }
    m_r_crest = m_cr / 5.0;
    return smoothstep(0.300000011920928955078125, 0.75, m_m / 5.0);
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
float m_roller_height_grad(thread const float2& m_world_xz, thread float2& m_r_grad, thread float& m_r_fold, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    m_r_grad = float2(0.0);
    m_r_fold = 0.0;
    bool _5923 = material.m_roller_strength <= 0.0;
    bool _5930;
    if (!_5923)
    {
        _5930 = material.m_wave_cascade_count < 2;
    }
    else
    {
        _5930 = _5923;
    }
    bool _5937;
    if (!_5930)
    {
        _5937 = material.m_foam_crest_threshold < (-50.0);
    }
    else
    {
        _5937 = _5930;
    }
    if (_5937)
    {
        return 0.0;
    }
    float2 param = m_world_xz;
    float param_1;
    float _5946 = m_roller_band(param, param_1, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
    float m_crest = param_1;
    float m_b = _5946;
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
float m_foam_fbm(thread const float2& m_p, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float2 param = m_p;
    float2 param_1 = (m_p * 2.2999999523162841796875) + float2(7.099999904632568359375);
    float2 param_2 = (m_p * 5.099999904632568359375) - float2(3.2999999523162841796875);
    return ((0.5 * m_foam_value_noise(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.300000011920928955078125 * m_foam_value_noise(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT))) + (0.20000000298023223876953125 * m_foam_value_noise(param_2, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
}

static inline __attribute__((always_inline))
float3 m_foam_bubble_normal(thread const float2& m_p, thread const float& m_footprint, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT)
{
    float m_grain = 1.0 - fast::clamp((m_footprint - 0.014999999664723873138427734375) / 0.039999999105930328369140625, 0.0, 1.0);
    if (m_grain <= 0.0)
    {
        return float3(0.0, 1.0, 0.0);
    }
    float2 param = (m_p * 16.0) + float2(4.69999980926513671875);
    float m_h0 = m_foam_fbm(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    float2 param_1 = ((m_p + float2(0.00999999977648258209228515625, 0.0)) * 16.0) + float2(4.69999980926513671875);
    float m_hx = m_foam_fbm(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    float2 param_2 = ((m_p + float2(0.0, 0.00999999977648258209228515625)) * 16.0) + float2(4.69999980926513671875);
    float m_hz = m_foam_fbm(param_2, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    float2 m_g = ((float2(m_hx - m_h0, m_hz - m_h0) / float2(0.00999999977648258209228515625)) * 0.02999999932944774627685546875) * m_grain;
    return fast::normalize(float3(-m_g.x, 1.0, -m_g.y));
}

static inline __attribute__((always_inline))
float4 m_weather_rain_sample(thread const float3& m_p_world_pos, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms, texture2d<float> m_weather_rain_map)
{
    bool _13647 = ((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0;
    bool _13659;
    if (!_13647)
    {
        _13659 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_rain_lies])[0u]) != 0u);
    }
    else
    {
        _13659 = _13647;
    }
    if (_13659)
    {
        return float4(0.0);
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_rain_map.get_width(), m_weather_rain_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_rain_rect].xy) / global_shader_uniforms.data[material.m_weather_rain_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return m_weather_rain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
}

static inline __attribute__((always_inline))
float m_weather_air_temperature_at(thread const float3& m_p_world_pos, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms)
{
    return ((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[0u] - (((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[1u] * (m_p_world_pos.y - ((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[3u]));
}

static inline __attribute__((always_inline))
float m_rain_liquid_share(thread const float& m_p_celsius, thread const float& m_p_humidity)
{
    float m_e = ((-10.03999996185302734375) + (1.40999996662139892578125 * m_p_celsius)) + ((0.0900000035762786865234375 * fast::clamp(m_p_humidity, 0.0, 1.0)) * 100.0);
    return 1.0 - (1.0 / (1.0 + exp(fast::clamp(m_e, -60.0, 60.0))));
}

static inline __attribute__((always_inline))
float m_rain_liquid_share_nose(thread const float& m_p_celsius, thread const float& m_p_humidity, thread const float& m_p_height, thread const float& m_p_nose_celsius, thread const float& m_p_nose_base)
{
    float param = m_p_celsius;
    float param_1 = m_p_humidity;
    float m_plain = m_rain_liquid_share(param, param_1);
    if (m_p_nose_celsius <= 1.0)
    {
        return m_plain;
    }
    float m_x = fast::min((m_p_nose_celsius - 1.0) / 2.0, 1.0);
    float m_melt = (m_x * m_x) * (3.0 - (2.0 * m_x));
    if (m_p_height >= m_p_nose_base)
    {
        return fast::max(m_plain, m_melt);
    }
    float m_pa = 9810.0 * log(1.0 + ((0.5 * m_p_nose_celsius) / 273.149993896484375));
    float _13580;
    if (m_p_celsius < 0.0)
    {
        _13580 = (9.81000041961669921875 * (m_p_nose_base - m_p_height)) * (-log(1.0 + ((0.5 * m_p_celsius) / 273.149993896484375)));
    }
    else
    {
        _13580 = 0.0;
    }
    float m_na = _13580;
    float m_stays = 46.0 + (0.660000026226043701171875 * m_pa);
    float m_pellets = 66.0 + (0.660000026226043701171875 * m_pa);
    return fast::max(m_plain, m_melt * (1.0 - fast::clamp((m_na - m_stays) / (m_pellets - m_stays), 0.0, 1.0)));
}

static inline __attribute__((always_inline))
float m_weather_rainfall_at(thread const float3& m_p_world_pos, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, const device GlobalShaderUniformData& global_shader_uniforms, texture2d<float> m_weather_rain_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0)
    {
        return fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_rain_fallback])[0u], 0.0);
    }
    float3 param = m_p_world_pos;
    float m_r = m_weather_rain_sample(param, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material, global_shader_uniforms, m_weather_rain_map).x;
    float _13721;
    if (m_r > 0.0)
    {
        float3 param_1 = m_p_world_pos;
        float param_2 = m_weather_air_temperature_at(param_1, material, global_shader_uniforms);
        float param_3 = ((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[2u];
        float param_4 = m_p_world_pos.y - ((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[3u];
        float param_5 = ((device float*)&global_shader_uniforms.data[material.m_weather_warm_nose])[0u];
        float param_6 = ((device float*)&global_shader_uniforms.data[material.m_weather_warm_nose])[1u];
        _13721 = m_r * m_rain_liquid_share_nose(param_2, param_3, param_4, param_5, param_6);
    }
    else
    {
        _13721 = 0.0;
    }
    return _13721;
}

static inline __attribute__((always_inline))
float m_rain_impact_flux(thread const float& m_p_rate, thread const float& m_p_d1, thread const float& m_p_d2)
{
    if (m_p_rate <= 0.0)
    {
        return 0.0;
    }
    float m_lam = 4.099999904632568359375 * powr(fast::max(m_p_rate, 0.00999999977648258209228515625), -0.20999999344348907470703125);
    float m_l2 = m_lam + 0.60000002384185791015625;
    float m_f = ((9.6499996185302734375 * (exp((-m_lam) * m_p_d1) - exp((-m_lam) * m_p_d2))) / m_lam) - ((10.30000019073486328125 * (exp((-m_l2) * m_p_d1) - exp((-m_l2) * m_p_d2))) / m_l2);
    return fast::max(8000.0 * m_f, 0.0) * fast::clamp(m_p_rate / 0.00999999977648258209228515625, 0.0, 1.0);
}

static inline __attribute__((always_inline))
uint m_rain_ring_hash(thread uint& m_x)
{
    m_x ^= (m_x >> 16u);
    m_x *= 2146121005u;
    m_x ^= (m_x >> 15u);
    m_x *= 2221713035u;
    m_x ^= (m_x >> 16u);
    return m_x;
}

static inline __attribute__((always_inline))
float m_rain_ring_rand(thread const uint& m_x)
{
    uint param = m_x;
    uint _5022 = m_rain_ring_hash(param);
    return float(_5022 >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float2 m_rain_ring_slope(thread const float2& m_p_d, thread const float& m_p_age, thread const float& m_p_life, thread const float& m_p_slope, thread const float& m_p_footprint)
{
    float m_r = length(m_p_d);
    float m_t = fast::max(m_p_age, 0.0199999995529651641845703125);
    float m_L = powr(2.7000498903362313285470008850098e-06 * m_t, 0.3333333432674407958984375);
    float m_z = (m_r - (0.177576005458831787109375 * m_t)) / m_L;
    bool _5051 = m_z < (-2.5);
    bool _5061;
    if (!_5051)
    {
        _5061 = m_r > ((0.4199999868869781494140625 * m_t) + 0.00999999977648258209228515625);
    }
    else
    {
        _5061 = _5051;
    }
    if (_5061 || (m_r > 0.4600000083446502685546875))
    {
        return float2(0.0);
    }
    float m_h = ((((m_p_slope * 0.004999999888241291046142578125) * smoothstep(0.0, 0.100000001490116119384765625, m_p_age)) * (1.0 - smoothstep(0.699999988079071044921875, 1.0, m_p_age / m_p_life))) * smoothstep(0.0030000000260770320892333984375, 0.008000000379979610443115234375, m_r)) * (1.0 - smoothstep(0.37999999523162841796875, 0.4600000083446502685546875, m_r));
    float m_b = smoothstep(0.0, 2.0, m_z);
    float m_d = 0.0;
    if (m_b < 1.0)
    {
        float m_zp = fast::min(m_z, 2.5);
        float m_ai = 0.3549950122833251953125 + (m_zp * (0.2597469985485076904296875 + (m_zp * (0.0003010070067830383777618408203125 + (m_zp * ((-0.0613815002143383026123046875) + (m_zp * ((-0.02201429940760135650634765625) + (m_zp * (0.00141119002364575862884521484375 + (m_zp * (0.0022098799236118793487548828125 + (m_zp * (0.00017814899911172688007354736328125 + (m_zp * (-5.5485801567556336522102355957031e-05))))))))))))))));
        float m_aid = 0.2597469985485076904296875 + (m_zp * (0.000602014013566076755523681640625 + (m_zp * ((-0.1841450035572052001953125) + (m_zp * ((-0.088057197630405426025390625) + (m_zp * (0.0070559498853981494903564453125 + (m_zp * (0.013259300030767917633056640625 + (m_zp * (0.001247039996087551116943359375 + (m_zp * (-0.00044388600508682429790496826171875))))))))))))));
        float m_th = ((144.3860015869140625 * m_r) - (40.4420013427734375 * m_t)) - 0.785398185253143310546875;
        float m_aa = (0.012144899927079677581787109375 / (m_L * sqrt(m_r))) * exp((-0.041694633662700653076171875) * m_t);
        m_d += (((1.0 - m_b) * m_aa) * (((m_aid / m_L) * cos(m_th)) - ((144.3860015869140625 * m_ai) * sin(m_th))));
    }
    if (m_b > 0.0)
    {
        float m_u = fast::max(m_r / m_t, 0.177593767642974853515625);
        float m_k = fast::max((m_u * m_u) / 0.00016379999578930437564849853515625, 187.7017974853515625);
        for (int m_i = 0; m_i < 3; m_i++)
        {
            float m_wi = sqrt((9.81000041961669921875 * m_k) + (((7.280000136233866214752197265625e-05 * m_k) * m_k) * m_k));
            float m_cgi = (9.81000041961669921875 + ((0.00021840000408701598644256591796875 * m_k) * m_k)) / (2.0 * m_wi);
            m_k = fast::max(m_k - ((m_cgi - m_u) / fast::max(((0.00021840000408701598644256591796875 * m_k) / m_wi) - ((m_cgi * m_cgi) / m_wi), 9.999999717180685365747194737196e-10)), 147.273712158203125);
        }
        float m_w = sqrt((9.81000041961669921875 * m_k) + (((7.280000136233866214752197265625e-05 * m_k) * m_k) * m_k));
        float m_cg = (9.81000041961669921875 + ((0.00021840000408701598644256591796875 * m_k) * m_k)) / (2.0 * m_w);
        float m_w2 = fast::max(((0.00021840000408701598644256591796875 * m_k) / m_w) - ((m_cg * m_cg) / m_w), 9.999999717180685365747194737196e-10);
        float m_ac = (0.0004593330086208879947662353515625 * sqrt(m_k / ((m_r * m_t) * m_w2))) * exp(((-m_k) * m_k) * (6.2499998421117197722196578979492e-06 + (1.9999999949504854157567024230957e-06 * m_t)));
        float m_wl = 6.283185482025146484375 / m_k;
        m_d -= ((((m_b * m_ac) * m_k) * sin(((m_k * m_r) - (m_w * m_t)) - 1.5707962512969970703125)) * (1.0 - smoothstep(0.300000011920928955078125 * m_wl, m_wl, m_p_footprint)));
    }
    return (m_p_d * (m_h * m_d)) / float2(fast::max(m_r, 9.9999997473787516355514526367188e-05));
}

static inline __attribute__((always_inline))
float2 m_rain_ring_layer(thread const float2& m_p_xz, thread const float& m_p_time, thread const float& m_p_cell, thread const float& m_p_life, thread const float& m_p_slope, thread const float& m_p_live, thread const float& m_p_footprint, thread const uint& m_p_seed)
{
    float2 m_g = m_p_xz / float2(m_p_cell);
    int2 m_c0 = int2(floor(m_g));
    float2 m_acc = float2(0.0);
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            int2 m_c = m_c0 + int2(m_i, m_j);
            uint param = ((uint(m_c.x) * 73856093u) ^ (uint(m_c.y) * 19349663u)) ^ m_p_seed;
            uint _5422 = m_rain_ring_hash(param);
            uint m_h = _5422;
            uint param_1 = m_h;
            float m_u = (m_p_time / m_p_life) + m_rain_ring_rand(param_1);
            float m_period = floor(m_u);
            uint param_2 = m_h ^ (uint(int(m_period)) * 83492791u);
            uint _5443 = m_rain_ring_hash(param_2);
            uint m_h2 = _5443;
            uint param_3 = m_h2;
            if (m_rain_ring_rand(param_3) >= m_p_live)
            {
                continue;
            }
            uint param_4 = m_h2 + 1u;
            uint param_5 = m_h2 + 2u;
            float2 m_centre = ((float2(m_c) + float2(0.1500000059604644775390625)) + (float2(m_rain_ring_rand(param_4), m_rain_ring_rand(param_5)) * 0.699999988079071044921875)) * m_p_cell;
            float m_age = (m_u - m_period) * m_p_life;
            uint param_6 = m_h2 + 3u;
            float2 param_7 = m_p_xz - m_centre;
            float param_8 = m_age;
            float param_9 = m_p_life;
            float param_10 = m_p_slope * (0.60000002384185791015625 + (0.800000011920928955078125 * m_rain_ring_rand(param_6)));
            float param_11 = m_p_footprint;
            m_acc += m_rain_ring_slope(param_7, param_8, param_9, param_10, param_11);
        }
    }
    return m_acc;
}

static inline __attribute__((always_inline))
float3 m_rain_ripples(thread const float2& m_p_xz, thread const float& m_p_time, thread const float& m_p_rate, thread const float& m_p_footprint)
{
    if (m_p_rate < 0.00999999977648258209228515625)
    {
        return float3(0.0);
    }
    float3 m_r = float3(0.0);
    float _5522;
    float _5528;
    float _5534;
    float _5547;
    float _5553;
    float _5559;
    float _5572;
    float _5579;
    float _5586;
    float _5627;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        if (m_i == 0)
        {
            _5522 = 0.5;
        }
        else
        {
            if (m_i == 1)
            {
                _5528 = 1.0;
            }
            else
            {
                if (m_i == 2)
                {
                    _5534 = 2.0;
                }
                else
                {
                    _5534 = (m_i == 3) ? 3.0 : 4.0;
                }
                _5528 = _5534;
            }
            _5522 = _5528;
        }
        float m_d1 = _5522;
        if (m_i == 0)
        {
            _5547 = 1.0;
        }
        else
        {
            if (m_i == 1)
            {
                _5553 = 2.0;
            }
            else
            {
                if (m_i == 2)
                {
                    _5559 = 3.0;
                }
                else
                {
                    _5559 = (m_i == 3) ? 4.0 : 8.0;
                }
                _5553 = _5559;
            }
            _5547 = _5553;
        }
        float m_d2 = _5547;
        if (m_i == 0)
        {
            _5572 = 6.2999999499879777431488037109375e-05;
        }
        else
        {
            if (m_i == 1)
            {
                _5579 = 0.0009699999936856329441070556640625;
            }
            else
            {
                if (m_i == 2)
                {
                    _5586 = 0.009499999694526195526123046875;
                }
                else
                {
                    _5586 = (m_i == 3) ? 0.0384999997913837432861328125 : 0.11200000345706939697265625;
                }
                _5579 = _5586;
            }
            _5572 = _5579;
        }
        float m_s0 = _5572;
        float param = m_p_rate;
        float param_1 = m_d1;
        float param_2 = m_d2;
        float m_flux = m_rain_impact_flux(param, param_1, param_2);
        float m_n = ((m_flux * 0.4099999964237213134765625) * 0.4099999964237213134765625) * 1.75;
        float m_variance = (((m_flux * m_s0) * m_s0) * 0.0425000004470348358154296875) * 1.05330002307891845703125;
        if (m_i == 0)
        {
            _5627 = 0.0;
        }
        else
        {
            _5627 = 1.0 - smoothstep(0.009420000016689300537109375, 0.0313999988138675689697265625, m_p_footprint);
        }
        float m_shown = _5627;
        float m_live = fast::min(m_n, 1.0);
        m_r.z += (m_variance * ((1.0 - m_shown) + ((m_shown * fast::max(m_n - 1.0, 0.0)) / fast::max(m_n, 9.9999999747524270787835121154785e-07))));
        if ((m_shown > 0.00999999977648258209228515625) && (m_live > 9.9999997473787516355514526367188e-05))
        {
            float2 param_3 = m_p_xz;
            float param_4 = m_p_time;
            float param_5 = 0.4099999964237213134765625;
            float param_6 = 1.75;
            float param_7 = m_s0;
            float param_8 = m_live;
            float param_9 = m_p_footprint;
            uint param_10 = uint(m_i + 1) * 2654435761u;
            float3 _5685 = m_r;
            float2 _5687 = _5685.xy + (m_rain_ring_layer(param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10) * m_shown);
            m_r.x = _5687.x;
            m_r.y = _5687.y;
        }
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_rain_ripple_roughness(thread const float& m_p_roughness, thread const float& m_p_variance)
{
    float m_a = m_p_roughness * m_p_roughness;
    return sqrt(sqrt((m_a * m_a) + (2.0 * m_p_variance)));
}

static inline __attribute__((always_inline))
float2 m_shore_pattern_uv(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    float2 m_u = ((m_world_xz - material.m_grid_center) / material.m_ripple_domain_size) + float2(0.5);
    return float2(1.0) - abs(mod(m_u, float2(2.0)) - float2(1.0));
}

static inline __attribute__((always_inline))
float4 m_grid_bspline(texture2d<float> m_p_tex, thread const float2& m_p_uv, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 m_sz = float2(int2(m_p_tex.get_width(), m_p_tex.get_height()));
    float2 m_p = (m_p_uv * m_sz) - float2(0.5);
    float2 m_i = floor(m_p);
    float2 m_f = m_p - m_i;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w0 = (((float2(1.0) - (m_f * 3.0)) + (m_f2 * 3.0)) - m_f3) / float2(6.0);
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w2 = (((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g0 = m_w0 + m_w1;
    float2 m_g1 = m_w2 + m_w3;
    float2 m_h0 = ((m_i - float2(0.5)) + (m_w1 / m_g0)) / m_sz;
    float2 m_h1 = ((m_i + float2(1.5)) + (m_w3 / m_g1)) / m_sz;
    return (((m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h0.x, m_h0.y), level(0.0)) * m_g0.x) + (m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h1.x, m_h0.y), level(0.0)) * m_g1.x)) * m_g0.y) + (((m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h0.x, m_h1.y), level(0.0)) * m_g0.x) + (m_p_tex.sample(SAMPLER_LINEAR_CLAMP, float2(m_h1.x, m_h1.y), level(0.0)) * m_g1.x)) * m_g1.y);
}

static inline __attribute__((always_inline))
float4 m_ocean_height_all_inc(thread const float2& m_world_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _6306 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _6306;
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
            float _6418 = m_reflect_at(param_1, param_2, param_3, material);
            m_at = param_2;
            float2 m_n = param_3;
            m_kr = _6418;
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
float m_shore_signal(thread const float2& m_world_xz, thread const float& m_time, thread const float& m_depth, thread const float& m_swash, thread const float& m_shore_eta, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3)
{
    float2 param = m_world_xz;
    float m_eta = m_ocean_height_all(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3).x + m_shore_eta;
    float2 m_p = m_world_xz * 0.449999988079071044921875;
    float2 param_1 = m_p + float2(m_time * 0.119999997317790985107421875, m_time * 0.0500000007450580596923828125);
    float2 param_2 = (m_p * 2.400000095367431640625) - float2(m_time * 0.070000000298023223876953125, 0.0);
    float m_n = (0.64999997615814208984375 * m_foam_value_noise(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.3499999940395355224609375 * m_foam_value_noise(param_2, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float m_wave = fast::clamp(m_eta / fast::max(material.m_swash_wave_height, 0.001000000047497451305389404296875), -1.0, 1.0);
    float m_offset = (material.m_swash_reach * material.m_shore_wave_activity) * fast::clamp((0.5 + ((m_n - 0.5) * 1.60000002384185791015625)) - (0.3499999940395355224609375 * m_wave), 0.0, 1.0);
    float2 m_q = m_world_xz * material.m_shore_detail_scale;
    float2 param_3 = (m_q * 2.2999999523162841796875) + float2(m_time * 0.25, 0.0);
    float2 param_4 = (m_q * 6.099999904632568359375) + float2(3.0, m_time * 0.4000000059604644775390625);
    float2 param_5 = (m_q * 15.0) - float2(7.0);
    float m_eb = ((0.5 * m_foam_value_noise(param_3, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.300000011920928955078125 * m_foam_value_noise(param_4, m_wf_lattice, SAMPLER_NEAREST_REPEAT))) + (0.20000000298023223876953125 * m_foam_value_noise(param_5, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float2 param_6 = m_world_xz;
    float m_run_up = m_swash * (1.0 - m_beyond_w(param_6, material));
    float m_jitter = (((m_eb - 0.5) * 2.0) * material.m_swash_edge_breakup) * material.m_shore_wave_activity;
    float _6556;
    if (m_depth > 0.0)
    {
        _6556 = m_jitter;
    }
    else
    {
        _6556 = fast::min(m_jitter, m_run_up);
    }
    m_jitter = _6556;
    return ((m_depth - (m_offset * (1.0 - smoothstep(0.0, 0.07999999821186065673828125, m_run_up)))) + m_run_up) + m_jitter;
}

static inline __attribute__((always_inline))
float m_shore_foam_at(thread const float2& m_world_xz, thread const float& m_footprint, sampler SAMPLER_LINEAR_CLAMP, texture2d_array<float> m_wf_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, constant MaterialUniforms& material, texture2d<float> m_wf_lattice, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_shore_foam_tex)
{
    float2 m_q = ((m_world_xz * material.m_foam_detail_scale) * 2.2000000476837158203125) + float2(31.0);
    float2 param = m_q;
    float2 param_1 = (m_q * 2.2999999523162841796875) - float2(11.0);
    float m_ns = (0.5 * m_foam_value_noise(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) + (0.5 * m_foam_value_noise(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT));
    float2 param_2 = m_world_xz;
    float2 param_3 = m_shore_pattern_uv(param_2, material);
    float2 param_4 = m_world_xz;
    float m_shore = m_grid_bspline(m_shore_foam_tex, param_3, SAMPLER_LINEAR_CLAMP).x * (1.0 - m_beyond_w(param_4, material));
    float m_g = fast::clamp((m_shore * (1.0 + material.m_shore_foam_breakup)) - (m_ns * material.m_shore_foam_breakup), 0.0, 1.0);
    m_g = (m_g * m_g) * (3.0 - (2.0 * m_g));
    if (m_g <= 0.0)
    {
        return 0.0;
    }
    float2 param_5 = m_world_xz + float2(material.m_water_time * 0.0500000007450580596923828125, (-material.m_water_time) * 0.02999999932944774627685546875);
    float param_6 = ((0.5 * m_g) * m_g) + (0.100000001490116119384765625 * m_g);
    float param_7 = m_footprint;
    return m_foam_structure(param_5, param_6, param_7, m_wf_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material) * material.m_shore_foam_strength;
}

static inline __attribute__((always_inline))
bool m_water_raster_lit(constant MaterialUniforms& material)
{
    bool _10068 = material.m_raster_reflections != 0u;
    bool _10075;
    if (_10068)
    {
        _10075 = material.m_raster_sky_energy > 0.0;
    }
    else
    {
        _10075 = _10068;
    }
    return _10075;
}

static inline __attribute__((always_inline))
float3 m_water_raster_body_light(constant MaterialUniforms& material)
{
    if (!m_water_raster_lit(material))
    {
        return float3(1.0);
    }
    return (float3(material.m_raster_sky_irradiance) * material.m_raster_sky_energy) / float3(3.1415927410125732421875);
}

static inline __attribute__((always_inline))
float m_water_medium_g(thread const float3& m_b_w, thread const float3& m_b_s, thread const float& m_g_w)
{
    float3 m_share = m_b_s / fast::max(m_b_w + m_b_s, float3(9.9999999747524270787835121154785e-07));
    return mix(m_g_w, fast::min(m_g_w, 0.5), fast::max(m_share.x, fast::max(m_share.y, m_share.z)));
}

static inline __attribute__((always_inline))
float3 m_water_medium_scattering(thread const float3& m_b_w, thread const float3& m_b_s, thread const float& m_g_w)
{
    if (fast::max(m_b_s.x, fast::max(m_b_s.y, m_b_s.z)) <= 0.0)
    {
        return m_b_w;
    }
    float3 param = m_b_w;
    float3 param_1 = m_b_s;
    float param_2 = m_g_w;
    float m_g = m_water_medium_g(param, param_1, param_2);
    return ((fast::max(m_b_w, float3(0.0)) * (1.0 - m_g_w)) + (fast::max(m_b_s, float3(0.0)) * 0.0759999752044677734375)) / float3(fast::max(1.0 - m_g, 0.0500000007450580596923828125));
}

static inline __attribute__((always_inline))
float m_water_jitter(thread float2& m_p_frag, thread const float& m_p_time)
{
    m_p_frag += float2(5.588237762451171875 * floor(m_p_time * 60.0));
    return fract(52.98291778564453125 * fract(dot(m_p_frag, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
float2 part_uv(thread const float2& uv, constant SceneDataBlock& scene_data_block)
{
    float2 share = float2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y);
    if (any(share < float2(1.0)))
    {
        return fast::min(uv, float2(1.0) - (scene_data_block.data.screen_pixel_size * 0.5)) * share;
    }
    return uv;
}

static inline __attribute__((always_inline))
float2 multiview_uv(thread const float2& uv, constant SceneDataBlock& scene_data_block)
{
    float2 param = uv;
    return part_uv(param, scene_data_block);
}

static inline __attribute__((always_inline))
float sc_packed_2(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_2;
}

static inline __attribute__((always_inline))
half sc_luminance_multiplier(constant DrawCall& draw_call)
{
    return half(sc_packed_2(draw_call));
}

static inline __attribute__((always_inline))
uint sc_packed_3(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_clouds_off(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 16777216u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _1633 = cloud_sky_data.info.x < 0.5;
    bool _1641;
    if (!_1633)
    {
        _1641 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1641 = _1633;
    }
    if (_1641)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1659 = any(uv < float2(0.0));
    bool _1666;
    if (!_1659)
    {
        _1666 = any(uv > float2(1.0));
    }
    else
    {
        _1666 = _1659;
    }
    if (_1666)
    {
        int last = int(cloud_sky_texture.get_num_mip_levels()) - 1;
        float t_up = cloud_sky_texture.read(uint2(int2(0)), last).w;
        return 1.0 / (1.0 + (((1.0 / fast::max(t_up, 0.001000000047497451305389404296875)) - 1.0) / p_to_sun.y));
    }
    float h = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0)).z;
    if (p_world.y >= h)
    {
        return 1.0;
    }
    float2 q = ((p_world.xz + ((p_to_sun.xz / float2(p_to_sun.y)) * (h - p_world.y))) - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    float tau = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, fast::clamp(q, float2(0.0), float2(1.0)), level(0.0)).y;
    return 1.0 / (1.0 + ((0.11249999701976776123046875 * tau) / p_to_sun.y));
}

static inline __attribute__((always_inline))
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    if (sc_clouds_off(draw_call))
    {
        return float3(1.0);
    }
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _1818 = all(uv >= float2(0.0));
    bool _1824;
    if (_1818)
    {
        _1824 = all(uv <= float2(1.0));
    }
    else
    {
        _1824 = _1818;
    }
    bool inside = _1824;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1837;
        if (inside)
        {
            _1837 = proj.xyz * proj.w;
        }
        else
        {
            _1837 = float3(1.0);
        }
        return _1837;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1857;
    if (inside)
    {
        _1857 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1857 = 1.0;
    }
    float far_w = _1857;
    float3 near = proj.xyz * proj.w;
    if (far_w <= 0.0)
    {
        return near;
    }
    float4 v = float4(p_vertex, 1.0);
    float3 world = float3(dot(scene_data_block.data.inv_view_matrix[0], v), dot(scene_data_block.data.inv_view_matrix[1], v), dot(scene_data_block.data.inv_view_matrix[2], v));
    float3 d = float3(directional_lights.data[p_index].direction);
    float3 to_sun = fast::normalize(float3(dot(scene_data_block.data.inv_view_matrix[0].xyz, d), dot(scene_data_block.data.inv_view_matrix[1].xyz, d), dot(scene_data_block.data.inv_view_matrix[2].xyz, d)));
    float3 param = world;
    float3 param_1 = to_sun;
    return mix(near, float3(cloud_far_sun(param, param_1, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP) * proj.w), float3(far_w));
}

static inline __attribute__((always_inline))
float3 sun_visibility(thread const float3& p_world, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, depth2d<float> directional_shadow_atlas, sampler shadow_sampler)
{
    if (scene_data_block.data.directional_light_count == 0u)
    {
        return float3(1.0);
    }
    float4x4 view = transpose(float4x4(float4(scene_data_block.data.view_matrix[0]), float4(scene_data_block.data.view_matrix[1]), float4(scene_data_block.data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3 vertex0 = (view * float4(p_world, 1.0)).xyz;
    float shadow = 1.0;
    if (directional_lights.data[0].shadow_opacity > 0.001000000047497451305389404296875)
    {
        float depth_z = -vertex0.z;
        float4 splits = directional_lights.data[0].shadow_split_offsets;
        float4 coord = float4(-1.0);
        if (depth_z < splits.x)
        {
            coord = directional_lights.data[0].shadow_matrix1 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.x), 1.0);
        }
        else
        {
            if (depth_z < splits.y)
            {
                coord = directional_lights.data[0].shadow_matrix2 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.y), 1.0);
            }
            else
            {
                if (depth_z < splits.z)
                {
                    coord = directional_lights.data[0].shadow_matrix3 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.z), 1.0);
                }
                else
                {
                    if (depth_z < splits.w)
                    {
                        coord = directional_lights.data[0].shadow_matrix4 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.w), 1.0);
                    }
                }
            }
        }
        if (coord.w > 0.0)
        {
            coord /= float4(coord.w);
            float4 _2187 = float4(coord.xy, coord.z, 1.0);
            float4 _2190 = _2187;
            _2190.z = _2187.w;
            shadow = directional_shadow_atlas.sample_compare(shadow_sampler, _2190.xy / _2190.z, _2187.z / _2190.z);
            shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[0].fade_from, directional_lights.data[0].fade_to, vertex0.z));
            shadow = mix(1.0, shadow, directional_lights.data[0].shadow_opacity);
        }
    }
    uint param = 0u;
    float3 param_1 = vertex0;
    return directional_cloud_projector(param, param_1, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, directional_lights, decal_atlas_srgb, light_projector_sampler) * shadow;
}

static inline __attribute__((always_inline))
float3 m_water_clear_through_ex(texture2d<float> m_p_screen, texture2d<float> m_p_depth, thread const float3& m_p_s, thread const float3& m_v, thread const float3& m_n, thread const float2& m_uv, thread const float& m_z_bed, thread const float3& m_p_ab, thread const float3& m_p_sc, thread const float& m_p_g, thread const float3& m_p_sun_dir, thread const float3& m_p_sun_irr, thread const float3& m_p_sky, thread const float& m_p_jitter, thread const float4x4& m_proj, thread const float4x4& m_view, thread const float4x4& m_inv_proj, thread const float4x4& m_inv_view, thread const bool& m_p_march, thread float3& m_r_seen, thread float3& m_r_bed, thread float& m_r_sun_share, thread float3& m_r_amb, thread const float& m_p_exposure, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, depth2d<float> directional_shadow_atlas, sampler shadow_sampler, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP)
{
    float3 m_t = refract(m_v, m_n, 0.750187575817108154296875);
    if (dot(m_t, m_t) < 9.9999999747524270787835121154785e-07)
    {
        m_t = m_v;
    }
    float2 param = m_uv;
    float m_d0 = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param, scene_data_block)).x;
    float m_len0 = 10000.0;
    if (m_d0 > 0.0)
    {
        float4 m_b = m_inv_proj * float4((m_uv * 2.0) - float2(1.0), m_d0, 1.0);
        m_len0 = distance((m_inv_view * float4(m_b.xyz / float3(m_b.w), 1.0)).xyz, m_p_s);
    }
    float m_z_screen = fast::max(-m_v.y, 0.0) * fast::min(m_len0, 1000.0);
    float _10142;
    if (m_z_bed >= 0.0)
    {
        _10142 = fast::min(m_z_bed, (m_len0 < 10000.0) ? m_z_screen : 1000.0);
    }
    else
    {
        _10142 = m_z_screen;
    }
    float m_z0 = _10142;
    float m_len_r = fast::min(m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125), 60.0);
    float2 m_uv_r = m_uv;
    float _10167;
    if (m_len0 < 10000.0)
    {
        _10167 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
    }
    else
    {
        _10167 = m_len0;
    }
    float m_len = _10167;
    float4 m_cs = (m_proj * m_view) * float4(m_p_s, 1.0);
    float m_d_s = m_cs.z / m_cs.w;
    float4 m_c = (m_proj * m_view) * float4(m_p_s + (m_t * m_len_r), 1.0);
    if (m_c.w > 0.0)
    {
        float2 m_off = (((m_c.xy / float2(m_c.w)) * 0.5) + float2(0.5)) - m_uv;
        float2 m_m = float2(0.5) / float2(int2(m_p_screen.get_width(), m_p_screen.get_height()));
        float2 m_room = fast::max(mix((float2(1.0) - m_m) - m_uv, m_uv - m_m, float2(m_off < float2(0.0))), float2(0.0));
        float2 m_k2 = mix(float2(1.0), fast::clamp((m_room * 0.5) / abs(m_off), float2(0.0), float2(1.0)), float2(abs(m_off) > float2(1.0000000116860974230803549289703e-07)));
        float m_k = fast::min(m_k2.x, m_k2.y);
        float2 m_q_full = m_uv + (m_off * m_k);
        if (m_p_march)
        {
            float3 m_vs = (m_view * float4(m_p_s, 1.0)).xyz;
            float3 m_vt = (m_view * float4(m_t, 0.0)).xyz * (m_len_r * m_k);
            float2 m_q_last = m_uv;
            float _10306;
            if (m_len0 < 10000.0)
            {
                _10306 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
            }
            else
            {
                _10306 = m_len0;
            }
            float m_len_last = _10306;
            bool m_hidden = false;
            float m_f_last = 0.0;
            float _10629;
            float _10646;
            for (int m_i = 1; m_i <= 10; m_i++)
            {
                float m_f = float(m_i) / 10.0;
                float3 m_pv = m_vs + (m_vt * m_f);
                float4 m_cp = m_proj * float4(m_pv, 1.0);
                if (m_cp.w <= 0.0)
                {
                    break;
                }
                float2 m_q = ((m_cp.xy / float2(m_cp.w)) * 0.5) + float2(0.5);
                float2 param_1 = m_q;
                float m_d1 = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param_1, scene_data_block), level(0.0)).x;
                float4 m_b_1 = m_inv_proj * float4((m_q * 2.0) - float2(1.0), m_d1, 1.0);
                float3 m_w = (m_inv_view * float4(m_b_1.xyz / float3(m_b_1.w), 1.0)).xyz;
                bool _10398 = m_d1 > m_d_s;
                bool _10407;
                if (!_10398)
                {
                    _10407 = m_w.y > m_p_s.y;
                }
                else
                {
                    _10407 = _10398;
                }
                if (_10407)
                {
                    m_hidden = true;
                    break;
                }
                float m_dz = (m_b_1.z / m_b_1.w) - m_pv.z;
                if (m_dz > 0.0)
                {
                    float m_lo = m_f_last;
                    float m_hi = m_f;
                    for (int m_j = 0; m_j < 4; m_j++)
                    {
                        float m_fm = 0.5 * (m_lo + m_hi);
                        float3 m_pm = m_vs + (m_vt * m_fm);
                        float4 m_cm = m_proj * float4(m_pm, 1.0);
                        float2 m_qm = ((m_cm.xy / float2(m_cm.w)) * 0.5) + float2(0.5);
                        float2 param_2 = m_qm;
                        float m_dm = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param_2, scene_data_block), level(0.0)).x;
                        float4 m_bm = m_inv_proj * float4((m_qm * 2.0) - float2(1.0), m_dm, 1.0);
                        if (((m_bm.z / m_bm.w) - m_pm.z) > 0.0)
                        {
                            m_hi = m_fm;
                        }
                        else
                        {
                            m_lo = m_fm;
                        }
                    }
                    float3 m_ph = m_vs + (m_vt * m_hi);
                    float4 m_ch = m_proj * float4(m_ph, 1.0);
                    m_q = ((m_ch.xy / float2(m_ch.w)) * 0.5) + float2(0.5);
                    float2 param_3 = m_q;
                    m_d1 = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param_3, scene_data_block), level(0.0)).x;
                    m_b_1 = m_inv_proj * float4((m_q * 2.0) - float2(1.0), m_d1, 1.0);
                    m_w = (m_inv_view * float4(m_b_1.xyz / float3(m_b_1.w), 1.0)).xyz;
                    float3 m_pl = m_vs + (m_vt * m_lo);
                    float4 m_cl = m_proj * float4(m_pl, 1.0);
                    float2 m_ql = ((m_cl.xy / float2(m_cl.w)) * 0.5) + float2(0.5);
                    float2 param_4 = m_ql;
                    float4 m_bl = m_inv_proj * float4((m_ql * 2.0) - float2(1.0), m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param_4, scene_data_block), level(0.0)).x, 1.0);
                    if (abs((m_bl.z / m_bl.w) - (m_b_1.z / m_b_1.w)) > ((0.0500000007450580596923828125 + (0.02999999932944774627685546875 * abs(m_ph.z))) + (2.0 * abs(m_pl.z - m_ph.z))))
                    {
                        m_hidden = true;
                        break;
                    }
                    m_q_last = m_q;
                    if (m_d1 > 0.0)
                    {
                        _10629 = distance(m_w, m_p_s);
                    }
                    else
                    {
                        _10629 = (m_len_r * m_k) * m_hi;
                    }
                    m_len_last = _10629;
                    break;
                }
                m_q_last = m_q;
                if (m_d1 > 0.0)
                {
                    _10646 = distance(m_w, m_p_s);
                }
                else
                {
                    _10646 = (m_len_r * m_k) * m_f;
                }
                m_len_last = _10646;
                m_f_last = m_f;
            }
            m_uv_r = m_hidden ? m_uv : m_q_last;
            float _10667;
            if (m_hidden)
            {
                float _10672;
                if (m_len0 < 10000.0)
                {
                    _10672 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
                }
                else
                {
                    _10672 = m_len0;
                }
                _10667 = _10672;
            }
            else
            {
                _10667 = m_len_last;
            }
            m_len = _10667;
        }
        float _10763;
        for (int m_i_1 = 0; m_i_1 < (m_p_march ? 0 : 3); m_i_1++)
        {
            float2 m_q_1 = mix(m_uv, m_q_full, float2(exp2(-float(m_i_1))));
            float2 param_5 = m_q_1;
            float m_d1_1 = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param_5, scene_data_block)).x;
            float2 param_6 = m_q_1;
            float4 m_d4 = m_p_depth.gather(SAMPLER_NEAREST_CLAMP, multiview_uv(param_6, scene_data_block), int2(0), component::x);
            if (fast::max(fast::max(m_d4.x, m_d4.y), fast::max(m_d4.z, m_d4.w)) <= m_d_s)
            {
                m_uv_r = m_q_1;
                m_len = 10000.0;
                if ((m_i_1 > 0) || (m_k < 1.0))
                {
                    float2 m_sz = float2(int2(m_p_depth.get_width(), m_p_depth.get_height()));
                    m_uv_r = (floor(m_q_1 * m_sz) + float2(0.5)) / m_sz;
                    if (m_len0 < 10000.0)
                    {
                        _10763 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
                    }
                    else
                    {
                        _10763 = m_len0;
                    }
                    m_len = _10763;
                }
                else
                {
                    if (m_d1_1 > 0.0)
                    {
                        float4 m_b_2 = m_inv_proj * float4((m_q_1 * 2.0) - float2(1.0), m_d1_1, 1.0);
                        m_len = distance((m_inv_view * float4(m_b_2.xyz / float3(m_b_2.w), 1.0)).xyz, m_p_s);
                    }
                }
                break;
            }
        }
    }
    if (m_z_bed >= 0.0)
    {
        m_len = fast::min(m_len, (m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125)) + 0.25);
    }
    float3 m_st = fast::max(m_p_ab, float3(0.0)) + fast::max(m_p_sc, float3(0.0));
    float m_mu = fast::max(-m_p_sun_dir.y, 0.0500000007450580596923828125);
    float m_z_b = fast::max(-m_t.y, 0.0) * fast::min(m_len, 1000.0);
    float m_w_sun = (dot(m_p_sun_irr, float3(0.3333333432674407958984375)) * m_mu) / 3.1415927410125732421875;
    float m_w_sky = dot(m_p_sky, float3(0.3333333432674407958984375));
    float3 _10856;
    if ((m_w_sun + m_w_sky) > 0.0)
    {
        _10856 = ((exp(((-m_st) * m_z_b) / float3(m_mu)) * m_w_sun) + (exp(((-m_st) * 1.2000000476837158203125) * m_z_b) * m_w_sky)) / float3(m_w_sun + m_w_sky);
    }
    else
    {
        _10856 = exp((-m_st) * m_z_b);
    }
    float3 m_down = _10856;
    float2 param_7 = m_uv_r;
    float3 m_scr = (m_p_screen.sample(SAMPLER_LINEAR_CLAMP, multiview_uv(param_7, scene_data_block)) * float4(float3(float(sc_luminance_multiplier(draw_call))), 1.0)).xyz * m_p_exposure;
    float3 m_into = float3(1.0);
    if (m_water_raster_lit(material))
    {
        float m_cos_air = fast::max(-fast::normalize(material.m_raster_sun_travel).y, 0.0);
        float3 m_e_sun = material.m_raster_sun_irradiance * m_cos_air;
        float3 m_e_sky = float3(material.m_raster_sky_irradiance) * material.m_raster_sky_energy;
        float3 m_total = m_e_sun + m_e_sky;
        m_into = mix(float3(1.0), ((m_p_sun_irr * m_cos_air) + (m_e_sky * 0.9340000152587890625)) / fast::max(m_total, float3(9.9999999747524270787835121154785e-07)), step(float3(9.9999999747524270787835121154785e-07), m_total));
    }
    float3 m_seen = ((m_scr * m_into) * m_down) * exp((-m_st) * m_len);
    m_r_seen = m_seen;
    m_r_amb = m_into * m_down;
    m_r_bed = m_p_s + (m_t * fast::min(m_len, 1000.0));
    float3 m_s_sun = exp(((-m_st) * m_z_b) / float3(m_mu)) * m_w_sun;
    float3 m_s_sky = exp(((-m_st) * 1.2000000476837158203125) * m_z_b) * m_w_sky;
    m_r_sun_share = dot(m_s_sun, float3(1.0)) / fast::max(dot(m_s_sun + m_s_sky, float3(1.0)), 9.9999999747524270787835121154785e-07);
    float3 m_a = m_st / float3(m_mu);
    float3 m_ka = m_st - (m_a * m_t.y);
    float m_far = fast::min(m_len, 10000.0);
    float m_k_mean = fast::max(dot(m_ka, float3(0.3333333432674407958984375)), 0.001000000047497451305389404296875);
    float m_spent = (1.0 - exp((-m_k_mean) * m_far)) / 4.0;
    float m_s0 = 0.0;
    float3 m_e0 = float3(1.0);
    float3 m_seg_sun = float3(0.0);
    float3 m_vis = float3(1.0);
    float _11058;
    for (int m_i_2 = 0; m_i_2 < 4; m_i_2++)
    {
        float m_sj = fast::min((-log(1.0 - (m_spent * (float(m_i_2) + m_p_jitter)))) / m_k_mean, m_far);
        if ((m_i_2 + 1) < 4)
        {
            _11058 = fast::min((-log(1.0 - (m_spent * float(m_i_2 + 1)))) / m_k_mean, m_far);
        }
        else
        {
            _11058 = m_far;
        }
        float m_s1 = _11058;
        float3 param_8 = (m_p_s + (m_t * m_sj)) - (m_p_sun_dir * (fast::max((-m_t.y) * m_sj, 0.0) / m_mu));
        m_vis = sun_visibility(param_8, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, directional_lights, decal_atlas_srgb, light_projector_sampler, directional_shadow_atlas, shadow_sampler);
        float3 m_e1 = exp((-m_ka) * m_s1);
        m_seg_sun += (m_vis * mix(float3(m_s1 - m_s0), (m_e0 - m_e1) / fast::max(m_ka, float3(9.999999717180685365747194737196e-10)), step(float3(9.9999997473787516355514526367188e-05), m_ka * (m_s1 - m_s0))));
        m_s0 = m_s1;
        m_e0 = m_e1;
    }
    float3 m_kb = m_st - ((m_st * 1.2000000476837158203125) * m_t.y);
    float3 m_seg_sky = mix(float3(m_len), (float3(1.0) - exp((-m_kb) * m_len)) / m_kb, step(float3(9.9999997473787516355514526367188e-05), abs(m_kb * m_len)));
    float m_cth = dot(m_p_sun_dir, -m_t);
    float m_g2 = m_p_g * m_p_g;
    float m_hg = (1.0 - m_g2) / (12.56637096405029296875 * powr(fast::max((1.0 + m_g2) - ((2.0 * m_p_g) * m_cth), 9.9999997473787516355514526367188e-05), 1.5));
    float3 m_sun = (m_p_sun_irr * m_hg) * m_seg_sun;
    float3 m_sky = (m_p_sky * 0.5) * m_seg_sky;
    float3 m_single = fast::max(m_p_sc, float3(0.0)) * (m_sun + m_sky);
    float3 m_bb = fast::max(m_p_sc, float3(0.0)) * (1.0 - m_p_g);
    float3 m_aa = fast::max(m_p_ab, float3(0.0));
    float3 m_wp = m_bb / fast::max(m_aa + m_bb, float3(9.9999999747524270787835121154785e-07));
    float m_turbid = smoothstep(0.100000001490116119384765625, 1.0, fast::max(m_bb.x, fast::max(m_bb.y, m_bb.z)));
    if (m_turbid > 0.0)
    {
        float3 m_gam = sqrt(fast::max(float3(1.0) - m_wp, float3(0.0)));
        float m_wpm = fast::max(fast::max(m_wp.x, fast::max(m_wp.y, m_wp.z)), 9.9999997473787516355514526367188e-05);
        float3 m_rd = (((float3(1.0) - m_gam) / (float3(1.0) + m_gam)) * powr(m_wp / float3(m_wpm), float3(0.20000000298023223876953125))) * 0.800000011920928955078125;
        float3 m_sig = sqrt((m_aa * 3.0) * (m_aa + m_bb));
        float3 m_held = float3(1.0) - exp(((m_sig * (-2.0)) * fast::max(-m_t.y, 0.0500000007450580596923828125)) * fast::min(m_len, 1000.0));
        float3 m_multi = (((m_rd * ((m_p_sun_irr * m_mu) + (m_p_sky * 3.1415927410125732421875))) / float3(3.1415927410125732421875)) * m_held) * m_vis;
        m_single = mix(m_single, m_multi, float3(m_turbid));
        m_seen = mix(m_seen, m_scr * (float3(1.0) - m_held), float3(m_turbid));
        m_r_seen = m_seen;
    }
    m_r_seen *= 0.562781393527984619140625;
    return (m_seen + m_single) * 0.562781393527984619140625;
}

static inline __attribute__((always_inline))
float m_water_lamp_falloff(thread const float& m_p_path, thread const float& m_p_e2, thread const int& m_i, constant MaterialUniforms& material)
{
    float m_nd = m_p_path / material.m_raster_lamp_pos[m_i].w;
    m_nd *= m_nd;
    m_nd *= m_nd;
    m_nd = fast::max(1.0 - m_nd, 0.0);
    return (m_nd * m_nd) * powr(fast::max(m_p_e2, 9.9999999392252902907785028219223e-09), (-0.5) * material.m_raster_lamp_color[m_i].w);
}

static inline __attribute__((always_inline))
float m_water_lamp_cone(thread const int& m_i, thread const float3& m_l, constant MaterialUniforms& material)
{
    float m_cutoff = material.m_raster_lamp_dir[m_i].w;
    if (m_cutoff < (-1.5))
    {
        return 1.0;
    }
    float m_scos = dot(m_l, material.m_raster_lamp_dir[m_i].xyz);
    if (m_scos <= m_cutoff)
    {
        return 0.0;
    }
    float m_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - m_scos) / fast::max(1.0 - m_cutoff, 9.9999997473787516355514526367188e-05));
    return fast::max(1.0 - powr(m_rim, material.m_raster_lamp_rim[m_i].x), 0.0);
}

static inline __attribute__((always_inline))
float m_water_lamp_at(thread const int& m_i, thread const float3& m_x, thread const float& m_p_level, thread float3& m_r_dir, thread float& m_r_water, constant MaterialUniforms& material)
{
    float3 m_c = material.m_raster_lamp_pos[m_i].xyz;
    float m_a = m_c.y - m_p_level;
    if (m_a <= 0.0)
    {
        float3 m_l = m_x - m_c;
        float m_r = fast::max(length(m_l), 0.001000000047497451305389404296875);
        m_r_dir = m_l / float3(m_r);
        m_r_water = m_r;
        float param = m_r;
        float param_1 = m_r * m_r;
        int param_2 = m_i;
        int param_3 = m_i;
        float3 param_4 = m_r_dir;
        return m_water_lamp_falloff(param, param_1, param_2, material) * m_water_lamp_cone(param_3, param_4, material);
    }
    float m_b = fast::max(m_p_level - m_x.y, 0.001000000047497451305389404296875);
    float2 m_h = m_x.xz - m_c.xz;
    float m_rho = length(m_h);
    float2 _11632;
    if (m_rho > 9.9999999747524270787835121154785e-07)
    {
        _11632 = m_h / float2(m_rho);
    }
    else
    {
        _11632 = float2(1.0, 0.0);
    }
    float2 m_u = _11632;
    float m_s = (m_rho * m_a) / (m_a + (m_b / 1.3329999446868896484375));
    for (int m_k = 0; m_k < 4; m_k++)
    {
        float m_ra = sqrt((m_a * m_a) + (m_s * m_s));
        float m_rb = sqrt((m_b * m_b) + ((m_rho - m_s) * (m_rho - m_s)));
        float m_f = (m_s / m_ra) - ((1.3329999446868896484375 * (m_rho - m_s)) / m_rb);
        float m_df = ((m_a * m_a) / ((m_ra * m_ra) * m_ra)) + (((1.3329999446868896484375 * m_b) * m_b) / ((m_rb * m_rb) * m_rb));
        m_s = fast::clamp(m_s - (m_f / m_df), 0.0, m_rho);
    }
    float m_ra_1 = sqrt((m_a * m_a) + (m_s * m_s));
    float m_rb_1 = sqrt((m_b * m_b) + ((m_rho - m_s) * (m_rho - m_s)));
    float m_ci = m_a / m_ra_1;
    float m_si = m_s / m_ra_1;
    float m_ct = m_b / m_rb_1;
    float m_stt = (m_rho - m_s) / m_rb_1;
    float m_rs = (m_ci - (1.3329999446868896484375 * m_ct)) / (m_ci + (1.3329999446868896484375 * m_ct));
    float m_rp = ((1.3329999446868896484375 * m_ci) - m_ct) / ((1.3329999446868896484375 * m_ci) + m_ct);
    float m_tr = 1.0 - (0.5 * ((m_rs * m_rs) + (m_rp * m_rp)));
    float m_e2 = (m_a + (m_b / 1.3329999446868896484375)) * (m_a + (m_b / 1.3329999446868896484375));
    if (m_si > 9.9999997473787516355514526367188e-05)
    {
        float m_dr = (m_a / (m_ci * m_ci)) + (((m_b / (m_ct * m_ct)) * m_ci) / (1.3329999446868896484375 * m_ct));
        m_e2 = ((m_rho * m_dr) * m_ct) / m_si;
    }
    m_r_dir = float3(m_u.x * m_stt, -m_ct, m_u.y * m_stt);
    m_r_water = m_rb_1;
    float param_5 = m_ra_1 + m_rb_1;
    float param_6 = m_e2;
    int param_7 = m_i;
    int param_8 = m_i;
    float3 param_9 = float3(m_u.x * m_si, -m_ci, m_u.y * m_si);
    return (m_tr * m_water_lamp_falloff(param_5, param_6, param_7, material)) * m_water_lamp_cone(param_8, param_9, material);
}

static inline __attribute__((always_inline))
float3 m_water_lamp_bed(thread const float3& m_p_bed, thread const float& m_p_level, thread const float3& m_p_st, thread const float3& m_p_amb, constant MaterialUniforms& material)
{
    if (material.m_raster_lamp_count <= 0)
    {
        return float3(0.0);
    }
    float3 m_lit = float3(0.0);
    if (m_water_raster_lit(material))
    {
        m_lit = (material.m_raster_sun_irradiance * fast::max(-fast::normalize(material.m_raster_sun_travel).y, 0.0)) + (float3(material.m_raster_sky_irradiance) * material.m_raster_sky_energy);
    }
    float m_sum = dot(m_lit, float3(0.3333333432674407958984375));
    spvUnsafeArray<float3, 4> m_raw;
    spvUnsafeArray<float3, 4> m_fix;
    float3 param_8;
    float param_9;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        m_raw[m_i] = float3(0.0);
        m_fix[m_i] = float3(0.0);
        if (m_i >= material.m_raster_lamp_count)
        {
            continue;
        }
        float3 m_l = m_p_bed - material.m_raster_lamp_pos[m_i].xyz;
        float m_d = fast::max(length(m_l), 0.001000000047497451305389404296875);
        float m_up = fast::max((-m_l.y) / m_d, 0.0);
        float param = m_d;
        float param_1 = m_d * m_d;
        int param_2 = m_i;
        int param_3 = m_i;
        float3 param_4 = m_l / float3(m_d);
        float m_e_raw = (m_water_lamp_falloff(param, param_1, param_2, material) * m_water_lamp_cone(param_3, param_4, material)) * m_up;
        int param_5 = m_i;
        float3 param_6 = m_p_bed;
        float param_7 = m_p_level;
        float _12145 = m_water_lamp_at(param_5, param_6, param_7, param_8, param_9, material);
        float3 m_dir = param_8;
        float m_rw = param_9;
        float m_e_true = _12145 * fast::max(-m_dir.y, 0.0);
        m_raw[m_i] = material.m_raster_lamp_color[m_i].xyz * m_e_raw;
        m_fix[m_i] = (material.m_raster_lamp_color[m_i].xyz * m_e_true) * exp((-m_p_st) * m_rw);
        m_sum += dot(m_raw[m_i], float3(0.3333333432674407958984375));
    }
    float3 m_mult = float3(0.0);
    if (m_sum > 9.9999999747524270787835121154785e-07)
    {
        for (int m_i_1 = 0; m_i_1 < min(material.m_raster_lamp_count, 4); m_i_1++)
        {
            float m_share = dot(m_raw[m_i_1], float3(0.3333333432674407958984375)) / m_sum;
            if (m_share > 9.9999997473787516355514526367188e-06)
            {
                m_mult += ((((m_fix[m_i_1] / fast::max(m_raw[m_i_1], float3(9.9999999747524270787835121154785e-07))) / fast::max(m_p_amb, float3(9.9999997473787516355514526367188e-05))) - float3(1.0)) * m_share);
            }
        }
    }
    return fast::max(m_mult, float3(-1.0));
}

static inline __attribute__((always_inline))
float3 m_water_lamp_beams(thread const float3& m_p_s, thread const float3& m_t, thread const float& m_p_len, thread const float& m_p_level, thread const float3& m_p_st, thread const float3& m_p_sc, thread const float& m_p_g, thread const float& m_p_jitter, constant MaterialUniforms& material)
{
    float3 m_total = float3(0.0);
    float m_g2 = m_p_g * m_p_g;
    float m_len = fast::min(m_p_len, 6.0 / fast::max(dot(m_p_st, float3(0.3333333432674407958984375)), 0.001000000047497451305389404296875));
    float3 param_3;
    float param_4;
    for (int m_i = 0; m_i < min(material.m_raster_lamp_count, 4); m_i++)
    {
        float3 m_oc = m_p_s - material.m_raster_lamp_pos[m_i].xyz;
        float m_range = material.m_raster_lamp_pos[m_i].w;
        float m_bq = dot(m_oc, m_t);
        float m_disc = (m_bq * m_bq) - (dot(m_oc, m_oc) - (m_range * m_range));
        if (m_disc <= 0.0)
        {
            continue;
        }
        float m_sq = sqrt(m_disc);
        float m_t0 = fast::max((-m_bq) - m_sq, 0.0);
        float m_t1 = fast::min((-m_bq) + m_sq, m_len);
        if (m_t1 <= m_t0)
        {
            continue;
        }
        float m_dt = (m_t1 - m_t0) / 12.0;
        float3 m_sum = float3(0.0);
        for (int m_k = 0; m_k < 12; m_k++)
        {
            float m_tt = m_t0 + ((float(m_k) + m_p_jitter) * m_dt);
            int param = m_i;
            float3 param_1 = m_p_s + (m_t * m_tt);
            float param_2 = m_p_level;
            float _11987 = m_water_lamp_at(param, param_1, param_2, param_3, param_4, material);
            float3 m_dir = param_3;
            float m_rw = param_4;
            float m_e = _11987;
            if (m_e <= 0.0)
            {
                continue;
            }
            float m_hg = (1.0 - m_g2) / (12.56637096405029296875 * powr(fast::max((1.0 + m_g2) - ((2.0 * m_p_g) * dot(m_dir, -m_t)), 9.9999997473787516355514526367188e-05), 1.5));
            m_sum += ((exp((-m_p_st) * (m_rw + m_tt)) * (m_e * m_hg)) * m_dt);
        }
        m_total += (material.m_raster_lamp_color[m_i].xyz * m_sum);
    }
    return (fast::max(m_p_sc, float3(0.0)) * m_total) * 0.562781393527984619140625;
}

static inline __attribute__((always_inline))
float m_bubbles_under(thread const float2& m_world_xz, thread const float3& m_d, thread const float3& m_n, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_foam_tex, texture2d<float> m_cascade_foam_1, texture2d<float> m_cascade_foam_2, texture2d<float> m_cascade_foam_3)
{
    float3 m_t = refract(m_d, m_n, 0.750187575817108154296875);
    if (dot(m_t, m_t) < 9.9999999747524270787835121154785e-07)
    {
        return 0.0;
    }
    float2 m_step_xz = m_t.xz / float2(fast::max(-m_t.y, 0.25));
    float m_b = 0.0;
    for (int m_k = 0; m_k < 3; m_k++)
    {
        float2 param = m_world_xz + ((m_step_xz * material.m_bubble_depth) * float3(0.4000000059604644775390625, 1.0, 1.7999999523162841796875)[m_k]);
        m_b += m_ocean_foam_all(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3);
    }
    return smoothstep(0.119999997317790985107421875, 0.60000002384185791015625, m_b / 3.0) * smoothstep(0.1500000059604644775390625, 0.4000000059604644775390625, -m_d.y);
}

static inline __attribute__((always_inline))
float4 m_water_raster_reflect_ex(thread const float3& m_p_albedo, thread const float& m_p_alpha, thread const float3& m_p_normal, thread const float3& m_p_world, thread const float3& m_p_camera, thread const float& m_p_surface, thread const float& m_p_roughness, thread const float3& m_p_sun_albedo, thread float3& m_r_sun_body, thread float4& m_r_sun_glint, thread float& m_r_sun_a2, thread float3& m_r_sky, thread float& m_r_f, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_raster_sky_panorama)
{
    m_r_sky = float3(0.0);
    m_r_f = 0.0;
    m_r_sun_body = float3(0.0);
    m_r_sun_glint = float4(0.0, 1.0, 0.0, 0.0);
    m_r_sun_a2 = 1.0;
    float3 m_v = fast::normalize(m_p_camera - m_p_world);
    float3 _12270;
    if (dot(m_p_normal, m_v) < 0.0)
    {
        _12270 = m_p_normal - (m_v * (2.0 * dot(m_p_normal, m_v)));
    }
    else
    {
        _12270 = m_p_normal;
    }
    float3 m_n_w = _12270;
    m_n_w = fast::normalize(m_n_w);
    if (!(material.m_raster_reflections != 0u))
    {
        float m_a2_off = m_p_roughness * m_p_roughness;
        m_a2_off *= m_a2_off;
        float3 m_dndx_off = dfdx(m_n_w);
        float3 m_dndy_off = dfdy(m_n_w);
        m_r_sun_a2 = fast::clamp(m_a2_off + fast::min(0.5 * (dot(m_dndx_off, m_dndx_off) + dot(m_dndy_off, m_dndy_off)), 0.180000007152557373046875), 9.9999999747524270787835121154785e-07, 0.999000012874603271484375);
        m_r_sun_glint = float4(m_n_w, (-m_p_surface) / fast::max(m_p_alpha, 9.9999997473787516355514526367188e-05));
        return float4(m_p_albedo, m_p_alpha);
    }
    float m_nv = fast::clamp(dot(m_n_w, m_v), 0.001000000047497451305389404296875, 1.0);
    float m_sig = sqrt(0.5 * powr(m_p_roughness, 4.0));
    float3 m_tv = m_v - (m_n_w * m_nv);
    float3 _12356;
    if (dot(m_tv, m_tv) > 9.9999999392252902907785028219223e-09)
    {
        _12356 = fast::normalize(m_tv);
    }
    else
    {
        _12356 = float3(0.0);
    }
    m_tv = _12356;
    float m_f_eff = 0.0;
    float3 m_add = float3(0.0);
    float m_wsum = 0.0;
    float _12377;
    for (int m_k = 0; m_k < 3; m_k++)
    {
        if (m_k == 0)
        {
            _12377 = 0.0;
        }
        else
        {
            _12377 = ((m_k == 1) ? 1.73205077648162841796875 : (-1.73205077648162841796875)) * m_sig;
        }
        float m_s_k = _12377;
        float m_g_k = (m_k == 0) ? 0.666666686534881591796875 : 0.16666670143604278564453125;
        float3 m_n_k = fast::normalize(m_n_w + (m_tv * m_s_k));
        float m_nv_k = dot(m_n_k, m_v);
        if (m_nv_k <= 0.0)
        {
            continue;
        }
        float m_w_k = (m_g_k * m_nv_k) / fast::max(dot(m_n_k, m_n_w), 0.001000000047497451305389404296875);
        m_nv_k = fast::clamp(m_nv_k, 0.001000000047497451305389404296875, 1.0);
        float m_st = sqrt(fast::max(1.0 - (m_nv_k * m_nv_k), 0.0)) / 1.3329999446868896484375;
        float m_ct = sqrt(fast::max(1.0 - (m_st * m_st), 0.0));
        float m_rs = (m_nv_k - (1.3329999446868896484375 * m_ct)) / (m_nv_k + (1.3329999446868896484375 * m_ct));
        float m_rp = ((1.3329999446868896484375 * m_nv_k) - m_ct) / ((1.3329999446868896484375 * m_nv_k) + m_ct);
        float m_f_k = 0.5 * ((m_rs * m_rs) + (m_rp * m_rp));
        float3 m_r = reflect(-m_v, m_n_k);
        if (m_r.y < 0.0)
        {
            float m_c2 = fast::clamp(-m_r.y, 0.001000000047497451305389404296875, 1.0);
            float m_st2 = sqrt(fast::max(1.0 - (m_c2 * m_c2), 0.0)) / 1.3329999446868896484375;
            float m_ct2 = sqrt(fast::max(1.0 - (m_st2 * m_st2), 0.0));
            float m_rs2 = (m_c2 - (1.3329999446868896484375 * m_ct2)) / (m_c2 + (1.3329999446868896484375 * m_ct2));
            float m_rp2 = ((1.3329999446868896484375 * m_c2) - m_ct2) / ((1.3329999446868896484375 * m_c2) + m_ct2);
            m_f_k *= (0.5 * ((m_rs2 * m_rs2) + (m_rp2 * m_rp2)));
            m_r.y = -m_r.y;
        }
        m_f_eff += (m_w_k * m_f_k);
        m_wsum += m_w_k;
        if (material.m_raster_sky_energy > 0.0)
        {
            m_r.y = fast::max(m_r.y, 0.00999999977648258209228515625);
            m_r = fast::normalize(m_r);
            float2 m_pc = float2(precise::atan2(m_r.x, -m_r.z) + 3.1415927410125732421875, acos(fast::clamp(m_r.y, -1.0, 1.0))) / float2(6.283185482025146484375, 3.1415927410125732421875);
            m_add += ((fast::max(m_raster_sky_panorama.sample(SAMPLER_LINEAR_REPEAT, m_pc, level(0.0)).xyz, float3(0.0)) * (m_w_k * m_f_k)) * material.m_raster_sky_energy);
        }
    }
    m_f_eff = (m_f_eff / fast::max(m_wsum, 9.9999999747524270787835121154785e-07)) * m_p_surface;
    m_add *= (m_p_surface / fast::max(m_wsum, 9.9999999747524270787835121154785e-07));
    float m_a2 = m_p_roughness * m_p_roughness;
    m_a2 *= m_a2;
    float3 m_dndx = dfdx(m_n_w);
    float3 m_dndy = dfdy(m_n_w);
    m_a2 = fast::clamp(m_a2 + fast::min(0.5 * (dot(m_dndx, m_dndx) + dot(m_dndy, m_dndy)), 0.180000007152557373046875), 9.9999999747524270787835121154785e-07, 0.999000012874603271484375);
    float m_a_new = 1.0 - ((1.0 - m_p_alpha) * (1.0 - m_f_eff));
    float m_inv = 1.0 / fast::max(m_a_new, 9.9999997473787516355514526367188e-05);
    if (m_water_raster_lit(material))
    {
        m_r_sun_body = (((m_p_sun_albedo * m_p_alpha) * (1.0 - m_f_eff)) * m_inv) / float3(3.1415927410125732421875);
    }
    m_r_sun_glint = float4(m_n_w, m_p_surface * m_inv);
    m_r_sun_a2 = m_a2;
    m_r_sky = m_add;
    m_r_f = m_f_eff;
    return float4((((m_p_albedo * m_p_alpha) * (1.0 - m_f_eff)) + m_add) * m_inv, m_a_new);
}

static inline __attribute__((always_inline))
bool m_water_screen_march(texture2d<float> m_p_screen, texture2d<float> m_p_depth, thread const float3& m_p_vtx, thread const float3& m_r, thread const float& m_p_jitter, thread const float& m_p_max_d, thread const float4x4& m_proj, thread const float4x4& m_inv_proj, thread float3& m_r_seen, thread float& m_r_fade, thread const float& m_p_exposure, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP)
{
    m_r_seen = float3(0.0);
    m_r_fade = 0.0;
    float m_MAX_D = m_p_max_d;
    float m_t_prev = 0.0;
    float4 m_c0 = m_proj * float4(m_p_vtx, 1.0);
    float4 m_cr = m_proj * float4(m_r, 0.0);
    float4 m_to_z = float4(m_inv_proj[2].zw, m_inv_proj[3].zw);
    float _12707;
    if (m_r.z > 0.0)
    {
        _12707 = fast::min(m_MAX_D, fast::max((-0.05099999904632568359375) - m_p_vtx.z, 0.0) / m_r.z);
    }
    else
    {
        _12707 = m_MAX_D;
    }
    float m_t_way = fast::max(_12707 - 0.02999999932944774627685546875, 0.0);
    float4 m_c_start = m_c0 + (m_cr * 0.02999999932944774627685546875);
    float4 m_c_end = m_c_start + (m_cr * m_t_way);
    float2 m_s_start = m_c_start.xy / float2(fast::max(m_c_start.w, 9.9999997473787516355514526367188e-05));
    float2 m_s_way = (m_c_end.xy / float2(fast::max(m_c_end.w, 9.9999997473787516355514526367188e-05))) - m_s_start;
    float2 m_s_side = float2((m_s_way.x < 0.0) ? (-1.0) : 1.0, (m_s_way.y < 0.0) ? (-1.0) : 1.0);
    float2 m_s_exit = ((m_s_side * 0.999000012874603271484375) - m_s_start) / (m_s_way + (m_s_side * 9.9999999747524270787835121154785e-07));
    float m_u_end = fast::clamp(fast::min(m_s_exit.x, m_s_exit.y), 0.0, 1.0);
    float _12785;
    if (m_r.z <= 0.0)
    {
        _12785 = m_p_vtx.z + 0.1500000059604644775390625;
    }
    else
    {
        _12785 = 0.0;
    }
    float m_cover = _12785;
    bool m_front_prev = true;
    float _12805;
    for (int m_i = 0; m_i < 24; m_i++)
    {
        if (m_i == 23)
        {
            _12805 = m_u_end;
        }
        else
        {
            _12805 = (m_u_end * (float(m_i) + m_p_jitter)) / 24.0;
        }
        float m_u = _12805;
        float m_t = 0.02999999932944774627685546875 + (((m_t_way * m_u) * m_c_start.w) / mix(m_c_end.w, m_c_start.w, m_u));
        float m_qz = m_p_vtx.z + (m_r.z * m_t);
        if (m_qz > (-0.0500000007450580596923828125))
        {
            break;
        }
        float2 m_uv = (((m_c0.xy + (m_cr.xy * m_t)) / float2(m_c0.w + (m_cr.w * m_t))) * 0.5) + float2(0.5);
        bool _12870 = any(m_uv < float2(0.0));
        bool _12877;
        if (!_12870)
        {
            _12877 = any(m_uv > float2(1.0));
        }
        else
        {
            _12877 = _12870;
        }
        if (_12877)
        {
            break;
        }
        float2 param = m_uv;
        float m_depth = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param, scene_data_block), level(0.0)).x;
        if (m_depth <= 0.0)
        {
            m_front_prev = true;
            m_t_prev = m_t;
            continue;
        }
        float2 m_b = (m_to_z.xy * m_depth) + m_to_z.zw;
        float m_sz = m_b.x / m_b.y;
        if (m_sz > m_cover)
        {
            continue;
        }
        float m_dz = m_sz - m_qz;
        float m_thick = (0.1500000059604644775390625 + ((0.119999997317790985107421875 * (m_t - m_t_prev)) / fast::max(-m_r.z, 0.100000001490116119384765625))) + (0.0500000007450580596923828125 * m_t);
        bool _12935 = m_dz > 0.0;
        bool _12943;
        if (_12935)
        {
            _12943 = (m_dz < m_thick) || m_front_prev;
        }
        else
        {
            _12943 = _12935;
        }
        if (_12943)
        {
            float m_lo = m_t_prev;
            float m_hi = m_t;
            float m_hit_dz = m_dz;
            float2 m_hit_uv = m_uv;
            for (int m_k = 0; m_k < 6; m_k++)
            {
                float m_m = 0.5 * (m_lo + m_hi);
                float m_qzm = m_p_vtx.z + (m_r.z * m_m);
                float2 m_uvm = (((m_c0.xy + (m_cr.xy * m_m)) / float2(m_c0.w + (m_cr.w * m_m))) * 0.5) + float2(0.5);
                float2 param_1 = m_uvm;
                float m_depth_m = m_p_depth.sample(SAMPLER_NEAREST_CLAMP, multiview_uv(param_1, scene_data_block), level(0.0)).x;
                float2 m_bm = (m_to_z.xy * m_depth_m) + m_to_z.zw;
                float m_szm = m_bm.x / m_bm.y;
                if (((m_depth_m > 0.0) && (m_szm > m_qzm)) && (m_szm <= m_cover))
                {
                    m_hi = m_m;
                    m_hit_dz = m_szm - m_qzm;
                    m_hit_uv = m_uvm;
                }
                else
                {
                    m_lo = m_m;
                }
            }
            if (m_hit_dz <= ((0.1500000059604644775390625 + ((0.119999997317790985107421875 * (m_t - m_t_prev)) / fast::max(-m_r.z, 0.100000001490116119384765625))) + (0.0500000007450580596923828125 * m_hi)))
            {
                float2 m_e = fast::min(m_hit_uv, float2(1.0) - m_hit_uv);
                m_r_fade = smoothstep(0.0, 0.0599999986588954925537109375, fast::min(m_e.x, m_e.y)) * (1.0 - smoothstep(0.699999988079071044921875 * m_MAX_D, m_MAX_D, m_hi));
                float2 param_2 = m_hit_uv;
                m_r_seen = (m_p_screen.sample(SAMPLER_LINEAR_CLAMP, multiview_uv(param_2, scene_data_block), level(0.0)) * float4(float3(float(sc_luminance_multiplier(draw_call))), 1.0)).xyz * m_p_exposure;
                return true;
            }
        }
        m_front_prev = m_dz <= 0.0;
        if ((((m_i == 23) && (m_u_end >= 1.0)) && (m_dz > 0.0)) && (m_MAX_D >= 1000.0))
        {
            float2 m_e_1 = fast::min(m_uv, float2(1.0) - m_uv);
            m_r_fade = smoothstep(0.0, 0.0599999986588954925537109375, fast::min(m_e_1.x, m_e_1.y));
            float2 param_3 = m_uv;
            m_r_seen = (m_p_screen.sample(SAMPLER_LINEAR_CLAMP, multiview_uv(param_3, scene_data_block), level(0.0)) * float4(float3(float(sc_luminance_multiplier(draw_call))), 1.0)).xyz * m_p_exposure;
            return true;
        }
        m_t_prev = m_t;
    }
    return false;
}

static inline __attribute__((always_inline))
float4 m_water_screen_over_sky(texture2d<float> m_p_screen, texture2d<float> m_p_depth, thread const float4& m_p_refl, thread const float3& m_p_sky, thread const float& m_p_f, thread const float3& m_p_n, thread const float3& m_p_vtx, thread const float& m_p_jitter, thread const float& m_p_max_d, thread const float4x4& m_proj, thread const float4x4& m_inv_proj, thread const float& m_p_exposure, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP)
{
    if (m_p_f <= 0.0)
    {
        return m_p_refl;
    }
    float3 m_v = fast::normalize(m_p_vtx);
    float3 _13159;
    if (dot(m_p_n, m_v) > 0.0)
    {
        _13159 = fast::normalize(m_p_n - (m_v * (2.0 * dot(m_p_n, m_v))));
    }
    else
    {
        _13159 = m_p_n;
    }
    float3 m_n = _13159;
    float3 m_r = reflect(m_v, m_n);
    float3 param = m_p_vtx;
    float3 param_1 = m_r;
    float param_2 = m_p_jitter;
    float param_3 = m_p_max_d;
    float4x4 param_4 = m_proj;
    float4x4 param_5 = m_inv_proj;
    float param_8 = m_p_exposure;
    float3 param_6;
    float param_7;
    bool _13196 = m_water_screen_march(m_p_screen, m_p_depth, param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, draw_call, scene_data_block, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP);
    float3 m_seen = param_6;
    float m_fade = param_7;
    if (!_13196)
    {
        return m_p_refl;
    }
    float3 m_pre = (m_p_refl.xyz * m_p_refl.w) + (((m_seen * m_p_f) - m_p_sky) * m_fade);
    return float4(fast::max(m_pre, float3(0.0)) / float3(fast::max(m_p_refl.w, 9.9999997473787516355514526367188e-05)), m_p_refl.w);
}

static inline __attribute__((always_inline))
float4 m_water_screen_reflect(texture2d<float> m_p_screen, texture2d<float> m_p_depth, thread const float4& m_p_refl, thread const float3& m_p_n, thread const float3& m_p_vtx, thread const float2& m_p_uv, thread const float& m_p_surface, thread const float& m_p_jitter, thread const float4x4& m_proj, thread const float4x4& m_inv_proj, thread const float& m_p_exposure, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP)
{
    float3 m_v = fast::normalize(m_p_vtx);
    float3 _13241;
    if (dot(m_p_n, m_v) > 0.0)
    {
        _13241 = fast::normalize(m_p_n - (m_v * (2.0 * dot(m_p_n, m_v))));
    }
    else
    {
        _13241 = m_p_n;
    }
    float3 m_n = _13241;
    float3 m_r = reflect(m_v, m_n);
    float m_nv = fast::clamp(-dot(m_n, m_v), 0.001000000047497451305389404296875, 1.0);
    float m_st = sqrt(fast::max(1.0 - (m_nv * m_nv), 0.0)) / 1.3329999446868896484375;
    float m_ct = sqrt(fast::max(1.0 - (m_st * m_st), 0.0));
    float m_rs = (m_nv - (1.3329999446868896484375 * m_ct)) / (m_nv + (1.3329999446868896484375 * m_ct));
    float m_rp = ((1.3329999446868896484375 * m_nv) - m_ct) / ((1.3329999446868896484375 * m_nv) + m_ct);
    float m_f = (0.5 * ((m_rs * m_rs) + (m_rp * m_rp))) * m_p_surface;
    if (m_f <= 0.0)
    {
        return m_p_refl;
    }
    float3 param = m_p_vtx;
    float3 param_1 = m_r;
    float param_2 = m_p_jitter;
    float param_3 = 24.0;
    float4x4 param_4 = m_proj;
    float4x4 param_5 = m_inv_proj;
    float param_8 = m_p_exposure;
    float3 param_6;
    float param_7;
    bool _13335 = m_water_screen_march(m_p_screen, m_p_depth, param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, draw_call, scene_data_block, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP);
    float3 m_seen = param_6;
    float m_fade = param_7;
    if (!_13335)
    {
        float3 m_dark = (m_p_refl.xyz * m_p_refl.w) * (1.0 - m_f);
        float m_a_d = 1.0 - ((1.0 - m_p_refl.w) * (1.0 - m_f));
        return float4(m_dark / float3(fast::max(m_a_d, 9.9999997473787516355514526367188e-05)), m_a_d);
    }
    m_seen *= m_fade;
    float m_a_new = 1.0 - ((1.0 - m_p_refl.w) * (1.0 - m_f));
    return float4((((m_p_refl.xyz * m_p_refl.w) * (1.0 - m_f)) + (m_seen * m_f)) / float3(fast::max(m_a_new, 9.9999997473787516355514526367188e-05)), m_a_new);
}

static inline __attribute__((always_inline))
bool m_in_wake_rect(thread const float4& m_rect, thread const float2& m_world_xz)
{
    bool _4160 = m_rect.z > 0.0;
    bool _4168;
    if (_4160)
    {
        _4168 = all(m_world_xz > m_rect.xy);
    }
    else
    {
        _4168 = _4160;
    }
    bool _4180;
    if (_4168)
    {
        _4180 = all(m_world_xz < (m_rect.xy + float2(m_rect.z)));
    }
    else
    {
        _4180 = _4168;
    }
    return _4180;
}

static inline __attribute__((always_inline))
bool m_in_wake(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    float4 param = material.m_wake_rect_0;
    float2 param_1 = m_world_xz;
    bool _4188 = m_in_wake_rect(param, param_1);
    bool _4198;
    if (!_4188)
    {
        float4 param_2 = material.m_wake_rect_1;
        float2 param_3 = m_world_xz;
        _4198 = m_in_wake_rect(param_2, param_3);
    }
    else
    {
        _4198 = _4188;
    }
    bool _4208;
    if (!_4198)
    {
        float4 param_4 = material.m_wake_rect_2;
        float2 param_5 = m_world_xz;
        _4208 = m_in_wake_rect(param_4, param_5);
    }
    else
    {
        _4208 = _4198;
    }
    bool _4218;
    if (!_4208)
    {
        float4 param_6 = material.m_wake_rect_3;
        float2 param_7 = m_world_xz;
        _4218 = m_in_wake_rect(param_6, param_7);
    }
    else
    {
        _4218 = _4208;
    }
    return _4218;
}

static inline __attribute__((always_inline))
float m_wave_height_near(thread const float2& m_world_xz, thread const float2& m_sway, thread const float& m_fade, thread const bool& m_shore_here, thread const m_ShoreTrain& m_first, thread const m_ShoreTrain& m_second, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_shore_depth_tex, texture2d<float> m_wake_height_0, texture2d<float> m_wake_height_1, texture2d<float> m_wake_height_2, texture2d<float> m_wake_height_3, texture2d<float> m_ocean_height_tex, texture2d<float> m_cascade_height_1, texture2d<float> m_cascade_height_2, texture2d<float> m_cascade_height_3, texture2d<float> m_shore_wave_tex_a, texture2d<float> m_ripple_height_tex)
{
    float2 m_rel = m_world_xz - material.m_grid_center;
    float2 m_cuv_r = fast::clamp((m_rel / material.m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float2 m_from_center = abs(m_rel / material.m_ripple_domain_size);
    float m_inside = 1.0 - smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_from_center.x, m_from_center.y));
    float2 param = m_world_xz;
    float m_h = mix(material.m_water_level, m_ripple_height_tex.sample(SAMPLER_LINEAR_CLAMP, m_cuv_r).x, m_inside) + (m_ocean_height_all(param, material, SAMPLER_LINEAR_REPEAT, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3).x * m_fade);
    if (m_shore_here)
    {
        float4 m_a = m_shore_wave_tex_a.sample(SAMPLER_LINEAR_CLAMP, m_cuv_r);
        m_ShoreTrain param_1 = m_first;
        float param_2 = m_a.x - (material.m_shore_wave_omega.x * material.m_water_time);
        m_h += (m_shore_profile(param_1, param_2).x * fast::min(m_a.y / fast::max(m_first.m_height, 9.9999997473787516355514526367188e-05), 2.0));
        m_ShoreTrain param_3 = m_second;
        float param_4 = m_a.z - (material.m_shore_wave_omega.y * material.m_water_time);
        m_h += (m_shore_profile(param_3, param_4).x * fast::min(m_a.w / fast::max(m_second.m_height, 9.9999997473787516355514526367188e-05), 2.0));
    }
    float2 param_5 = m_world_xz + m_sway;
    return m_h + m_wake_height(param_5, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_wake_height_0, m_wake_height_1, m_wake_height_2, m_wake_height_3);
}

static inline __attribute__((always_inline))
float3 m_uw_sigma_t(constant MaterialUniforms& material)
{
    float3 param = material.m_pathtraced_scattering;
    float3 param_1 = float3(material.m_sediment_scattering);
    float param_2 = material.m_pathtraced_scattering_anisotropy;
    return fast::max(material.m_pathtraced_absorption + material.m_sediment_absorption, float3(0.0)) + fast::max(m_water_medium_scattering(param, param_1, param_2), float3(0.0));
}

static inline __attribute__((always_inline))
bool sc_disable_fog(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(5)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_fog_aerial_perspective(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(7)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float2 oct_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _1204;
    if (n.z >= 0.0)
    {
        _1204 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _1204 = oct_wrap(param);
    }
    n.x = _1204.x;
    n.y = _1204.y;
    float3 _1219 = n;
    float2 _1224 = (_1219.xy * 0.5) + float2(0.5);
    n.x = _1224.x;
    n.y = _1224.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _1236 = vec3_to_oct(param);
    float2 uv = _1236;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
bool sc_use_fog_sun_scatter(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(8)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_packed_1(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_1;
}

static inline __attribute__((always_inline))
uint option_to_count(thread const uint& option, thread const uint& bound)
{
    switch (option)
    {
        case 0u:
        {
            return 0u;
        }
        case 1u:
        {
            return 1u;
        }
        case 2u:
        {
            return bound;
        }
    }
}

static inline __attribute__((always_inline))
uint sc_directional_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(20)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
bool sc_use_depth_fog(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(6)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_fog_height_density(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(9)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
half4 fog_process(thread const float3& vertex0, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
{
    float3 fog_color = float3(scene_data_block.data.fog_light_color);
    if (sc_use_fog_aerial_perspective(draw_call))
    {
        float3 sky_fog_color = float3(0.0);
        float3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex0;
        float mip_level = mix(0.14285714924335479736328125, 1.0, 1.0 - ((abs(vertex0.z) - scene_data_block.data.z_near) / (scene_data_block.data.z_far - scene_data_block.data.z_near)));
        float roughness_lod = mip_level * 7.0;
        float3 param = cube_view;
        float2 param_1 = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
        float2 cube_uv = vec3_to_oct_with_border(param, param_1);
        sky_fog_color = radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, cube_uv, level(roughness_lod)).xyz;
        fog_color = mix(fog_color, sky_fog_color * 1.0, float3(scene_data_block.data.fog_aerial_perspective));
    }
    if (sc_use_fog_sun_scatter(draw_call))
    {
        float4 sun_scatter = float4(0.0);
        float sun_total = 0.0;
        float3 view = fast::normalize(vertex0);
        uint param_2 = scene_data_block.data.directional_light_count;
        uint directional_lights_count = sc_directional_lights(param_2, draw_call);
        for (uint i = 0u; i < directional_lights_count; i++)
        {
            float3 light_color = float3(directional_lights.data[i].color) * directional_lights.data[i].energy;
            float light_amount = powr(fast::max(dot(view, float3(directional_lights.data[i].direction)), 0.0), 8.0);
            fog_color += ((light_color * light_amount) * scene_data_block.data.fog_sun_scatter);
        }
    }
    float fog_amount = 0.0;
    if (sc_use_depth_fog(draw_call))
    {
        float fog_z = smoothstep(scene_data_block.data.fog_depth_begin, scene_data_block.data.fog_depth_end, length(vertex0));
        float fog_quad_amount = powr(fog_z, scene_data_block.data.fog_depth_curve) * scene_data_block.data.fog_density;
        fog_amount = fog_quad_amount;
    }
    else
    {
        fog_amount = 1.0 - exp(fast::min(0.0, (-length(vertex0)) * scene_data_block.data.fog_density));
    }
    if (sc_use_fog_height_density(draw_call))
    {
        float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
        float y = (inv_view_matrix * float4(vertex0, 1.0)).y;
        if (scene_data_block.data.fog_height_falloff > 0.0)
        {
            float dist = length(vertex0);
            float cam_y = inv_view_matrix[3].y;
            float s = fast::min(scene_data_block.data.fog_height_start, dist);
            float _19836;
            if (dist > 0.0)
            {
                _19836 = s / dist;
            }
            else
            {
                _19836 = 0.0;
            }
            float y_s = mix(cam_y, y, _19836);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _19858;
            if (u < 0.001000000047497451305389404296875)
            {
                _19858 = 1.0 - (0.5 * u);
            }
            else
            {
                _19858 = (1.0 - exp(-u)) / u;
            }
            float g = _19858;
            float tau = ((fast::max(scene_data_block.data.fog_height_density, 0.0) * (dist - s)) * exp(fast::min((-k) * (fast::min(y_s, y) - scene_data_block.data.fog_height), 60.0))) * g;
            if (sc_use_depth_fog(draw_call))
            {
                fog_amount = fast::max(fog_amount, 1.0 - exp(-tau));
            }
            else
            {
                fog_amount = 1.0 - exp(-((dist * scene_data_block.data.fog_density) + tau));
            }
            return half4(half3(fog_color), half(fog_amount));
        }
        float y_dist = y - scene_data_block.data.fog_height;
        float vfog_amount = 1.0 - exp(fast::min(0.0, y_dist * scene_data_block.data.fog_height_density));
        fog_amount = fast::max(vfog_amount, fog_amount);
    }
    return half4(half3(fog_color), half(fog_amount));
}

static inline __attribute__((always_inline))
bool sc_use_volumetric_fog(constant DrawCall& draw_call)
{
    return ((sc_packed_1(draw_call) >> uint(31)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample_bicubic(texture3d<float> p_fog, sampler p_sampler, thread const float3& p_uvw)
{
    float2 size = float2(int3(p_fog.get_width(), p_fog.get_height(), p_fog.get_depth()).xy);
    float2 texel = (p_uvw.xy * size) - float2(0.5);
    float2 base = floor(texel);
    float2 f = texel - base;
    float2 f2 = f * f;
    float2 f3 = f2 * f;
    float2 w0 = (((float2(1.0) - (f * 3.0)) + (f2 * 3.0)) - f3) / float2(6.0);
    float2 w1 = ((float2(4.0) - (f2 * 6.0)) + (f3 * 3.0)) / float2(6.0);
    float2 w2 = (((float2(1.0) + (f * 3.0)) + (f2 * 3.0)) - (f3 * 3.0)) / float2(6.0);
    float2 w3 = f3 / float2(6.0);
    float2 g0 = w0 + w1;
    float2 g1 = w2 + w3;
    float2 uv0 = ((base - float2(0.5)) + (w1 / g0)) / size;
    float2 uv1 = ((base + float2(1.5)) + (w3 / g1)) / size;
    float4 s00 = p_fog.sample(p_sampler, float3(uv0.x, uv0.y, p_uvw.z), level(0.0));
    float4 s10 = p_fog.sample(p_sampler, float3(uv1.x, uv0.y, p_uvw.z), level(0.0));
    float4 s01 = p_fog.sample(p_sampler, float3(uv0.x, uv1.y, p_uvw.z), level(0.0));
    float4 s11 = p_fog.sample(p_sampler, float3(uv1.x, uv1.y, p_uvw.z), level(0.0));
    return (((s00 * g0.x) + (s10 * g1.x)) * g0.y) + (((s01 * g0.x) + (s11 * g1.x)) * g1.y);
}

static inline __attribute__((always_inline))
float3 volumetric_fog_bayer_3d(thread const uint2& p_pixel)
{
    uint2 f = p_pixel & uint2(1u);
    uint2 c = (p_pixel >> uint2(1u)) & uint2(1u);
    uint3 cell = uint3(((f.x ^ f.y) << 1u) | (c.x ^ c.y), (f.y << 1u) | c.x, (c.y << 1u) | f.x);
    return (float3(cell) + float3(0.5)) * 0.25;
}

static inline __attribute__((always_inline))
float3 volumetric_fog_r3(thread const uint& p_frame)
{
    return float3(uint3(p_frame) * uint3(3518319154u, 2882110344u, 2360945575u)) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample_jittered(texture3d<float> p_fog, sampler p_sampler, thread const float3& p_uvw, thread const float3& p_noise)
{
    float3 offset = (p_noise - float3(0.5)) / float3(int3(p_fog.get_width(), p_fog.get_height(), p_fog.get_depth()));
    float4 a = p_fog.sample(p_sampler, (p_uvw + offset), level(0.0));
    float4 b = p_fog.sample(p_sampler, (p_uvw - offset), level(0.0));
    return (a + b) * 0.5;
}

static inline __attribute__((always_inline))
float3 volumetric_fog_fast_noise(texture2d_array<float> p_noise, sampler p_sampler, thread const uint2& p_pixel, thread const uint& p_frame)
{
    uint3 size = uint3(int3(p_noise.get_width(), p_noise.get_height(), p_noise.get_array_size()));
    uint loop = p_frame / size.z;
    uint param = loop;
    uint2 pixel = p_pixel + uint2(volumetric_fog_r3(param).xy * float2(size.xy));
    int layer = int(p_frame % size.z);
    int3 _19481 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_19481.xy), uint(_19481.z), 0).xy;
    int3 _19502 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_19502.xy), uint(_19502.z), 0).x;
    return float3(xy, z);
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample(texture3d<float> p_fog, texture2d_array<float> p_noise, sampler p_sampler, thread const float3& p_uvw, thread const uint& p_mode, thread const uint2& p_pixel, thread const uint& p_frame)
{
    switch (p_mode)
    {
        case 1u:
        {
            float3 param = p_uvw;
            return volumetric_fog_sample_bicubic(p_fog, p_sampler, param);
        }
        case 2u:
        {
            uint2 param_1 = p_pixel;
            uint param_2 = p_frame;
            float3 param_3 = p_uvw;
            float3 param_4 = fract(volumetric_fog_bayer_3d(param_1) + volumetric_fog_r3(param_2));
            return volumetric_fog_sample_jittered(p_fog, p_sampler, param_3, param_4);
        }
        case 3u:
        {
            uint2 param_5 = p_pixel;
            uint param_6 = p_frame;
            float3 param_7 = p_uvw;
            float3 param_8 = volumetric_fog_fast_noise(p_noise, p_sampler, param_5, param_6);
            return volumetric_fog_sample_jittered(p_fog, p_sampler, param_7, param_8);
        }
        default:
        {
            return p_fog.sample(p_sampler, p_uvw, level(0.0));
        }
    }
}

static inline __attribute__((always_inline))
float4 volumetric_fog_process(thread const float2& screen_uv, thread const float& z, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, thread float4& gl_FragCoord, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise)
{
    float3 fog_pos = float3(screen_uv, z * scene_data_block.data.volumetric_fog_inv_length);
    if (fog_pos.z < 0.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    else
    {
        if (fog_pos.z < 1.0)
        {
            fog_pos.z = powr(fog_pos.z, scene_data_block.data.volumetric_fog_detail_spread);
        }
    }
    float3 param = fog_pos;
    uint param_1 = scene_data_block.data.volumetric_fog_sampling & 255u;
    uint2 param_2 = uint2(gl_FragCoord.xy);
    uint param_3 = scene_data_block.data.frame_number;
    return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, param, param_1, param_2, param_3);
}

static inline __attribute__((always_inline))
uint sc_decals(thread const uint& bound, constant DrawCall& draw_call)
{
    if (((sc_packed_1(draw_call) >> uint(22)) & 1u) != 0u)
    {
        return bound;
    }
    else
    {
        return 0u;
    }
}

static inline __attribute__((always_inline))
bool sc_decal_use_mipmaps(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(3)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_scene_roughness_limiter_enabled(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1952 = any(uv < float2(0.0));
    bool _1959;
    if (!_1952)
    {
        _1959 = any(uv > float2(1.0));
    }
    else
    {
        _1959 = _1952;
    }
    if (_1959)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, constant DrawCall& draw_call, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _1986 = sc_clouds_off(draw_call);
    bool _1993;
    if (!_1986)
    {
        _1993 = cloud_sky_data.info.x < 0.5;
    }
    else
    {
        _1993 = _1986;
    }
    if (_1993)
    {
        return 1.0;
    }
    float3 param = p_world;
    float param_1 = p_cam.y;
    float3 param_2 = p_cam;
    float param_3 = p_cam.y;
    return fast::min(cloud_sky_visibility(param, param_1, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP) / fast::max(cloud_sky_visibility(param_2, param_3, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP), 0.0199999995529651641845703125), 1.0);
}

static inline __attribute__((always_inline))
bool sc_scene_use_reflection_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_scene_use_ambient_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(16)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_sdfgi(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float2 octahedron_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 octahedron_encode(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _18786;
    if (n.z >= 0.0)
    {
        _18786 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _18786 = octahedron_wrap(param);
    }
    n.x = _18786.x;
    n.y = _18786.y;
    float3 _18801 = n;
    float2 _18805 = (_18801.xy * 0.5) + float2(0.5);
    n.x = _18805.x;
    n.y = _18805.y;
    return n.xy;
}

static inline __attribute__((always_inline))
void sdfgi_process(thread const uint& cascade, thread float3& cascade_pos, thread const float3& cam_pos, thread const float3& cam_normal, thread const float3& cam_specular_normal, thread const bool& use_specular, thread const float& roughness, thread float3& diffuse_light, thread float3& specular_light, thread float& blend, sampler SAMPLER_LINEAR_CLAMP, constant SDFGI& sdfgi, texture3d<float> sdfgi_occlusion_cascades, texture2d_array<float> sdfgi_lightprobe_texture)
{
    cascade_pos += (cam_normal * sdfgi.normal_bias);
    float3 base_pos = floor(cascade_pos);
    int3 probe_base_pos = int3(base_pos);
    float4 diffuse_accum = float4(0.0);
    int3 tex_pos = int3(probe_base_pos.xy, int(cascade));
    tex_pos.x += (probe_base_pos.z * sdfgi.probe_axis_size);
    int3 _18849 = tex_pos;
    int2 _18854 = (_18849.xy * int2(8)) + int2(1);
    tex_pos.x = _18854.x;
    tex_pos.y = _18854.y;
    float3 param = cam_normal;
    float2 _18864 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_18864 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 specular_accum;
    float3 specular_posf;
    if (use_specular)
    {
        specular_accum = float3(0.0);
        float3 param_1 = cam_specular_normal;
        float2 _18882 = octahedron_encode(param_1);
        specular_posf = (float3(tex_pos) + float3(_18882 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    }
    float4 light_accum = float4(0.0);
    float weight_accum = 0.0;
    for (uint j = 0u; j < 8u; j++)
    {
        int3 offset = (int3(int(j)) >> int3(0, 1, 2)) & int3(1);
        int3 probe_posi = probe_base_pos;
        probe_posi += offset;
        float3 probe_pos = float3(probe_posi);
        float3 probe_to_pos = cascade_pos - probe_pos;
        float3 probe_dir = fast::normalize(-probe_to_pos);
        float3 trilinear = float3(1.0) - abs(probe_to_pos);
        float weight = ((trilinear.x * trilinear.y) * trilinear.z) * fast::max(0.004999999888241291046142578125, dot(cam_normal, probe_dir));
        if (sdfgi.use_occlusion != 0u)
        {
            int3 occ_indexv = abs((int3(sdfgi.cascades[cascade].probe_world_offset) + probe_posi) & int3(1)) * int3(1, 2, 4);
            float4 occ_mask = float4(int4(occ_indexv.x | occ_indexv.y) == int4(0, 1, 2, 3));
            float3 occ_pos = fast::clamp(cascade_pos, probe_pos - float3(sdfgi.occlusion_clamp), probe_pos + float3(sdfgi.occlusion_clamp)) * sdfgi.probe_to_uvw;
            occ_pos.z += float(cascade);
            if (occ_indexv.z != 0)
            {
                occ_pos.x += 1.0;
            }
            occ_pos *= float3(sdfgi.occlusion_renormalize);
            float occlusion = dot(sdfgi_occlusion_cascades.sample(SAMPLER_LINEAR_CLAMP, occ_pos, level(0.0)), occ_mask);
            weight *= fast::max(occlusion, 0.00999999977648258209228515625);
        }
        float3 pos_uvw = diffuse_posf;
        float3 _19025 = pos_uvw;
        float2 _19027 = _19025.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _19027.x;
        pos_uvw.y = _19027.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        if (use_specular)
        {
            float3 specular = float3(0.0);
            float3 pos_uvw_1 = specular_posf;
            float3 _19077 = pos_uvw_1;
            float2 _19079 = _19077.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
            pos_uvw_1.x = _19079.x;
            pos_uvw_1.y = _19079.y;
            pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
            if (roughness < 0.9900000095367431640625)
            {
                float3 _19107 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
                specular = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, _19107.xy, uint(rint(_19107.z)), level(0.0)).xyz;
            }
            if (roughness > 0.5)
            {
                specular = mix(specular, sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw_1.xy, uint(rint(pos_uvw_1.z)), level(0.0)).xyz, float3((roughness - 0.5) * 2.0));
            }
            specular_accum += ((specular * weight) * sdfgi.cascades[cascade].exposure_normalization);
        }
    }
    if (diffuse_accum.w > 0.0)
    {
        float _19143 = diffuse_accum.w;
        float4 _19144 = diffuse_accum;
        float3 _19147 = _19144.xyz / float3(_19143);
        diffuse_accum.x = _19147.x;
        diffuse_accum.y = _19147.y;
        diffuse_accum.z = _19147.z;
    }
    diffuse_light = diffuse_accum.xyz;
    if (use_specular)
    {
        if (diffuse_accum.w > 0.0)
        {
            specular_accum /= float3(diffuse_accum.w);
        }
        specular_light = specular_accum;
    }
    float blend_from = (float(sdfgi.probe_axis_size - 1) / 2.0) - 2.5;
    float blend_to = blend_from + 2.0;
    float3 inner_pos = cam_pos * sdfgi.cascades[cascade].to_probe;
    float len = length(inner_pos);
    inner_pos = abs(fast::normalize(inner_pos));
    len *= fast::max(inner_pos.x, fast::max(inner_pos.y, inner_pos.z));
    if (len >= blend_from)
    {
        blend = smoothstep(blend_from, blend_to, len);
    }
    else
    {
        blend = 0.0;
    }
}

static inline __attribute__((always_inline))
bool sc_use_ssao(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 2u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_reflection_probes(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(18)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const half3& ref_vec, thread const half3& normal, thread const half& roughness, thread const half3& ambient_light, thread half4& ambient_accum, thread half4& reflection_accum, constant SceneDataBlock& scene_data_block, const device ReflectionProbeData& reflections, texture2d_array<float> reflection_atlas, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float3 box_extents = float3(reflections.data[ref_index].box_extents);
    float3 local_pos = (reflections.data[ref_index].local_matrix * float4(vertex0, 1.0)).xyz;
    if (any(abs(local_pos) > box_extents))
    {
        return;
    }
    half blend = half(1.0);
    if (reflections.data[ref_index].blend_distance != 0.0)
    {
        float3 axis_blend_distance = fast::min(float3(reflections.data[ref_index].blend_distance), box_extents);
        float3 blend_axes_highp = (abs(local_pos) - box_extents) + axis_blend_distance;
        half3 blend_axes = half3(blend_axes_highp / axis_blend_distance);
        blend_axes = clamp(half3(half(1.0)) - blend_axes, half3(half(0.0)), half3(half(1.0)));
        blend = powr((blend_axes.x * blend_axes.y) * blend_axes.z, half(2.0));
    }
    float2 border_size = scene_data_block.data.reflection_atlas_border_size;
    bool _18191 = reflections.data[ref_index].intensity > 0.0;
    bool _18197;
    if (_18191)
    {
        _18197 = reflection_accum.w < half(1.0);
    }
    else
    {
        _18197 = _18191;
    }
    if (_18197)
    {
        float3 local_ref_vec = (reflections.data[ref_index].local_matrix * float4(float3(ref_vec), 0.0)).xyz;
        if (reflections.data[ref_index].box_project != 0u)
        {
            float3 nrdir = fast::normalize(local_ref_vec);
            float3 rbmax = (box_extents - local_pos) / nrdir;
            float3 rbmin = ((-box_extents) - local_pos) / nrdir;
            float3 rbminmax = select(rbmin, rbmax, nrdir > float3(0.0));
            float fa = fast::min(fast::min(rbminmax.x, rbminmax.y), rbminmax.z);
            float3 posonbox = local_pos + (nrdir * fa);
            local_ref_vec = posonbox - float3(reflections.data[ref_index].box_offset);
        }
        half reflection_blend = max(half(0.0), blend - reflection_accum.w);
        float roughness_lod = float(sqrt(roughness)) * 7.0;
        float3 param = local_ref_vec;
        float2 param_1 = border_size;
        float2 reflection_uv = vec3_to_oct_with_border(param, param_1);
        float3 _18290 = float3(reflection_uv, reflections.data[ref_index].index);
        half3 _18306 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _18290.xy, uint(rint(_18290.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(8188.0)));
        half4 reflection;
        reflection.x = _18306.x;
        reflection.y = _18306.y;
        reflection.z = _18306.z;
        reflection.w = reflection_blend;
        half _18316 = reflection.w;
        half4 _18317 = reflection;
        half3 _18319 = _18317.xyz * _18316;
        reflection.x = _18319.x;
        reflection.y = _18319.y;
        reflection.z = _18319.z;
        reflection_accum += reflection;
    }
    if (ambient_accum.w >= half(1.0))
    {
        return;
    }
    switch (reflections.data[ref_index].ambient_mode)
    {
        case 0u:
        {
            break;
        }
        case 1u:
        {
            float3 local_amb_vec = (reflections.data[ref_index].local_matrix * float4(float3(normal), 0.0)).xyz;
            half ambient_blend = max(half(0.0), blend - ambient_accum.w);
            float roughness_lod_1 = 7.0;
            float3 param_2 = local_amb_vec;
            float2 param_3 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_2, param_3);
            float3 _18378 = float3(ambient_uv, reflections.data[ref_index].index);
            half3 _18388 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _18378.xy, uint(rint(_18378.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(8188.0)));
            half4 ambient_out;
            ambient_out.x = _18388.x;
            ambient_out.y = _18388.y;
            ambient_out.z = _18388.z;
            ambient_out.w = ambient_blend;
            half _18398 = ambient_out.w;
            half4 _18399 = ambient_out;
            half3 _18401 = _18399.xyz * _18398;
            ambient_out.x = _18401.x;
            ambient_out.y = _18401.y;
            ambient_out.z = _18401.z;
            ambient_accum += ambient_out;
            break;
        }
        case 2u:
        {
            half ambient_blend_1 = max(half(0.0), blend - ambient_accum.w);
            half3 _18422 = half3(float3(reflections.data[ref_index].ambient));
            half4 ambient_out_1;
            ambient_out_1.x = _18422.x;
            ambient_out_1.y = _18422.y;
            ambient_out_1.z = _18422.z;
            ambient_out_1.w = ambient_blend_1;
            half _18432 = ambient_out_1.w;
            half4 _18433 = ambient_out_1;
            half3 _18435 = _18433.xyz * _18432;
            ambient_out_1.x = _18435.x;
            ambient_out_1.y = _18435.y;
            ambient_out_1.z = _18435.z;
            ambient_accum += ambient_out_1;
            break;
        }
    }
}

static inline __attribute__((always_inline))
half3 F0(thread const half& metallic, thread const half& specular, thread const half3& albedo)
{
    half dielectric = (half(0.159912109375) * specular) * specular;
    return mix(half3(dielectric), albedo, half3(metallic));
}

static inline __attribute__((always_inline))
bool sc_directional_light_blend_split(thread const uint& i, constant DrawCall& draw_call)
{
    return ((sc_packed_1(draw_call) >> (23u + i)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_directional_soft_shadow_samples(constant DrawCall& draw_call)
{
    return (sc_packed_1(draw_call) >> uint(0)) & 63u;
}

static inline __attribute__((always_inline))
float quick_hash(thread const float2& pos)
{
    return fract(52.98291778564453125 * fract(dot(pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
half sample_directional_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_directional_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _15547 = float4(pos, depth, 1.0);
        float4 _15550 = _15547;
        _15550.z = _15547.w;
        return half(shadow.sample_compare(shadow_sampler, _15550.xy / _15550.z, _15547.z / _15550.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(draw_call); i++)
    {
        float4 _15614 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _15617 = _15614;
        _15617.z = _15614.w;
        avg += shadow.sample_compare(shadow_sampler, _15617.xy / _15617.z, _15614.z / _15617.z);
    }
    return half(avg * (1.0 / float(sc_directional_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
bool sc_use_screen_space_shadows(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 4u) != 0u;
}

static inline __attribute__((always_inline))
half blur_shadow(thread const half& shadow)
{
    return shadow;
}

static inline __attribute__((always_inline))
bool sc_use_light_soft_shadows(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float directional_volume_shadow(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture3d<float> volume_shadow_texture)
{
    float4 u = directional_lights.data[p_index].volume_shadow_u;
    if (all(u == float4(0.0)))
    {
        return 1.0;
    }
    float4 v4 = float4(p_vertex, 1.0);
    float3 uvw = float3(dot(v4, u), dot(v4, directional_lights.data[p_index].volume_shadow_v), dot(v4, directional_lights.data[p_index].volume_shadow_w));
    bool _18484 = any(uvw.xy < float2(0.0));
    bool _18492;
    if (!_18484)
    {
        _18492 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _18492 = _18484;
    }
    bool _18499;
    if (!_18492)
    {
        _18499 = uvw.z < 0.0;
    }
    else
    {
        _18499 = _18492;
    }
    if (_18499)
    {
        return 1.0;
    }
    float optical_depth = volume_shadow_texture.sample(SAMPLER_LINEAR_CLAMP, float3(uvw.xy, fast::min(uvw.z, 1.0)), level(0.0)).x;
    float w = as_type<float>(directional_lights.data[p_index].pad.x);
    float g = as_type<float>(directional_lights.data[p_index].pad.y);
    float direct = exp((-optical_depth) * (1.0 - ((w * g) * g)));
    float tau_s = ((1.0 - g) * w) * optical_depth;
    float tau_a = (1.0 - w) * optical_depth;
    float total = exp(-sqrt((3.0 * tau_a) * (tau_a + tau_s))) / (1.0 + (0.75 * tau_s));
    return fast::max(direct, total);
}

static inline __attribute__((always_inline))
float directional_smoke_shadow(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> smoke_shadow_a, texture2d<float> smoke_shadow_b)
{
    float4 u = directional_lights.data[p_index].smoke_shadow_u;
    if (all(u == float4(0.0)))
    {
        return 1.0;
    }
    float4 v4 = float4(p_vertex, 1.0);
    float3 uvw = float3(dot(v4, u), dot(v4, directional_lights.data[p_index].smoke_shadow_v), dot(v4, directional_lights.data[p_index].smoke_shadow_w));
    bool _18605 = any(uvw.xy < float2(0.0));
    bool _18613;
    if (!_18605)
    {
        _18613 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _18613 = _18605;
    }
    bool _18620;
    if (!_18613)
    {
        _18620 = uvw.z <= 0.0;
    }
    else
    {
        _18620 = _18613;
    }
    if (_18620)
    {
        return 1.0;
    }
    float4 a = smoke_shadow_a.sample(SAMPLER_LINEAR_CLAMP, uvw.xy, level(0.0));
    float t = a.x;
    if (t < 9.9999997473787516355514526367188e-05)
    {
        return 1.0;
    }
    float z = uvw.z;
    float absorbed;
    if (directional_lights.data[p_index].smoke_shadow_params.x < 1.5)
    {
        float mean = a.y / t;
        float front = fast::min(1.0 - a.w, mean);
        absorbed = t * fast::clamp((z - front) / fast::max(2.0 * (mean - front), 0.001000000047497451305389404296875), 0.0, 1.0);
    }
    else
    {
        if (z >= 1.0)
        {
            absorbed = t;
        }
        else
        {
            float4 b = smoke_shadow_b.sample(SAMPLER_LINEAR_CLAMP, uvw.xy, level(0.0));
            float3 c = float3(a.y, a.w, b.y);
            float3 s = float3(a.z, b.x, b.z);
            float3 k = float3(1.0, 2.0, 3.0);
            float3 phase = (k * 6.283185482025146484375) * z;
            float3 terms = (float3(0.853552997112274169921875, 0.5, 0.146447002887725830078125) * ((c * sin(phase)) + (s * (float3(1.0) - cos(phase))))) / (k * 3.1415927410125732421875);
            absorbed = fast::clamp((((t * z) + terms.x) + terms.y) + terms.z, 0.0, t);
        }
    }
    return exp(-absorbed);
}

static inline __attribute__((always_inline))
float3 m_water_raster_sun_light(thread const float3& m_p_light, thread const float3& m_p_view, thread const float3& m_p_irradiance, thread const bool& m_p_directional, thread const float4x4& m_p_inv_view, thread const float3& m_p_body, thread const float4& m_p_glint, thread const float& m_p_a2)
{
    float3 m_l = fast::normalize(float3x3(m_p_inv_view[0].xyz, m_p_inv_view[1].xyz, m_p_inv_view[2].xyz) * m_p_light);
    float3 _13773;
    if (m_p_directional)
    {
        _13773 = (m_p_body * m_p_irradiance) * fast::max(m_l.y, 0.0);
    }
    else
    {
        _13773 = float3(0.0);
    }
    float3 m_add = _13773;
    float3 m_n_w = m_p_glint.xyz;
    float m_a2 = m_p_a2;
    float _13794;
    if (m_p_glint.w < 0.0)
    {
        float _13798;
        if (m_p_directional)
        {
            _13798 = 0.0;
        }
        else
        {
            _13798 = -m_p_glint.w;
        }
        _13794 = _13798;
    }
    else
    {
        _13794 = m_p_glint.w;
    }
    float m_weight = _13794;
    float m_nl = dot(m_n_w, m_l);
    if ((m_weight > 0.0) && (m_nl > 0.0))
    {
        float3 m_v = fast::normalize(float3x3(m_p_inv_view[0].xyz, m_p_inv_view[1].xyz, m_p_inv_view[2].xyz) * m_p_view);
        float m_nv = fast::clamp(dot(m_n_w, m_v), 0.001000000047497451305389404296875, 1.0);
        float3 m_hv = fast::normalize(m_l + m_v);
        float m_nh = fast::clamp(dot(m_n_w, m_hv), 0.0, 1.0);
        float m_nh2 = fast::max(m_nh * m_nh, 9.9999997473787516355514526367188e-05);
        float m_d_bk = exp((-(1.0 - m_nh2)) / (m_nh2 * m_a2)) / (((3.1415927410125732421875 * m_a2) * m_nh2) * m_nh2);
        float m_fh = 0.0199999995529651641845703125 + (0.980000019073486328125 * powr(1.0 - fast::clamp(dot(m_hv, m_v), 0.0, 1.0), 5.0));
        float m_ab = sqrt(m_a2);
        float m_cv = m_nv / fast::max(m_ab * sqrt(fast::max(1.0 - (m_nv * m_nv), 9.9999999747524270787835121154785e-07)), 9.9999999747524270787835121154785e-07);
        float m_cl = m_nl / fast::max(m_ab * sqrt(fast::max(1.0 - (m_nl * m_nl), 9.9999999747524270787835121154785e-07)), 9.9999999747524270787835121154785e-07);
        float _13908;
        if (m_cv < 1.60000002384185791015625)
        {
            _13908 = ((1.0 - (1.25899994373321533203125 * m_cv)) + ((0.3959999978542327880859375 * m_cv) * m_cv)) / ((3.5350000858306884765625 * m_cv) + ((2.1809999942779541015625 * m_cv) * m_cv));
        }
        else
        {
            _13908 = 0.0;
        }
        float m_lv = _13908;
        float _13936;
        if (m_cl < 1.60000002384185791015625)
        {
            _13936 = ((1.0 - (1.25899994373321533203125 * m_cl)) + ((0.3959999978542327880859375 * m_cl) * m_cl)) / ((3.5350000858306884765625 * m_cl) + ((2.1809999942779541015625 * m_cl) * m_cl));
        }
        else
        {
            _13936 = 0.0;
        }
        float m_ll = _13936;
        float m_vis = 1.0 / ((((1.0 + m_lv) + m_ll) * 4.0) * fast::max(m_nl * m_nv, 9.9999997473787516355514526367188e-06));
        m_add += ((m_p_irradiance * (((m_fh * m_d_bk) * m_vis) * m_nl)) * m_weight);
    }
    return m_add;
}

static inline __attribute__((always_inline))
void light_compute(thread const half3& N, thread const half3& L, thread const half3& V, thread const half& A, thread const half3& light_color, thread const bool& is_directional, thread const half& attenuation, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const half& specular_amount, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread half3& diffuse_light, thread half3& specular_light, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, const device InstanceDataBuffer& instances, thread _15429& frag_to_light)
{
    float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 read_view_matrix = transpose(float4x4(float4(scene_data_block.data.view_matrix[0]), float4(scene_data_block.data.view_matrix[1]), float4(scene_data_block.data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    uint instance_index = draw_call.instance_index;
    float4x4 read_model_matrix = transpose(float4x4(float4(instances.data[instance_index].transform[0]), float4(instances.data[instance_index].transform[1]), float4(instances.data[instance_index].transform[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    float roughness_highp = float(roughness);
    float metallic_highp = float(metallic);
    float3 albedo_highp = float3(albedo);
    float alpha_highp = float(alpha);
    float3 normal_highp = float3(N);
    float3 light_highp = float3(L);
    float3 view_highp = float3(V);
    float specular_amount_highp = float(specular_amount);
    float3 light_color_highp = float3(light_color);
    float attenuation_highp = float(attenuation);
    float3 diffuse_light_highp = float3(diffuse_light);
    float3 specular_light_highp = float3(specular_light);
    bool is_area = false;
    float area_diffuse = 1.0;
    float area_specular = 1.0;
    float3 area_diffuse_tex_color = float3(1.0);
    float3 area_specular_tex_color = float3(1.0);
    float _15426;
    if (is_directional)
    {
        _15426 = frag_to_light.m_v_wave_through;
    }
    else
    {
        _15426 = 1.0;
    }
    float m_through = _15426;
    diffuse_light_highp += ((((light_color_highp * attenuation_highp) * m_through) * fast::max(dot(normal_highp, light_highp), 0.0)) / float3(3.1415927410125732421875));
    float3 param = light_highp;
    float3 param_1 = view_highp;
    float3 param_2 = light_color_highp * attenuation_highp;
    bool param_3 = is_directional;
    float4x4 param_4 = inv_view_matrix;
    float3 param_5 = frag_to_light.m_wr_sun_body * m_through;
    float4 param_6 = frag_to_light.m_wr_sun_glint;
    float param_7 = frag_to_light.m_wr_sun_a2;
    specular_light_highp += m_water_raster_sun_light(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
    bool _15485;
    if (is_directional)
    {
        _15485 = dot(frag_to_light.m_wr_crest, float3(1.0)) > 0.0;
    }
    else
    {
        _15485 = is_directional;
    }
    if (_15485)
    {
        float m_toward = powr(fast::max(dot(light_highp, -view_highp), 0.0), 4.0);
        float m_back = 0.5 - (0.5 * dot(light_highp, normal_highp));
        specular_light_highp += (((light_color_highp * attenuation_highp) * frag_to_light.m_wr_crest) * (((m_toward * m_back) * m_back) * m_back));
    }
    alpha = half(alpha_highp);
    diffuse_light = half3(diffuse_light_highp);
    specular_light = half3(specular_light_highp);
}

static inline __attribute__((always_inline))
uint sc_omni_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(12)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
half get_omni_attenuation(thread const float& _distance, thread const float& inv_range, thread const float& decay)
{
    float nd = _distance * inv_range;
    nd *= nd;
    nd *= nd;
    nd = fast::max(1.0 - nd, 0.0);
    nd *= nd;
    return half(nd * powr(fast::max(_distance, 9.9999997473787516355514526367188e-05), -decay));
}

static inline __attribute__((always_inline))
uint sc_penumbra_shadow_samples(constant DrawCall& draw_call)
{
    return (sc_packed_0(draw_call) >> uint(26)) & 63u;
}

static inline __attribute__((always_inline))
uint sc_soft_shadow_samples(constant DrawCall& draw_call)
{
    return (sc_packed_0(draw_call) >> uint(20)) & 63u;
}

static inline __attribute__((always_inline))
half sample_omni_pcf_shadow(depth2d<float> shadow, thread const float& blur_scale, thread const float2& coord, thread const float4& uv_rect, thread const float2& flip_offset, thread const float& depth, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float2 pos = (coord * 0.5) + float2(0.5);
        pos = uv_rect.xy + (pos * uv_rect.zw);
        float4 _15753 = float4(pos, depth, 1.0);
        float4 _15756 = _15753;
        _15756.z = _15753.w;
        return half(shadow.sample_compare(shadow_sampler, _15756.xy / _15756.z, _15753.z / _15756.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    float2 offset_scale = (scene_data_block.data.shadow_atlas_pixel_size * (blur_scale * 2.0)) / uv_rect.zw;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float2 offset = offset_scale * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy);
        float2 sample_coord = coord + offset;
        float sample_coord_length_squared = dot(sample_coord, sample_coord);
        bool do_flip = sample_coord_length_squared > 1.0;
        if (do_flip)
        {
            float len = sqrt(sample_coord_length_squared);
            sample_coord *= ((2.0 / len) - 1.0);
        }
        sample_coord = (sample_coord * 0.5) + float2(0.5);
        sample_coord = uv_rect.xy + (sample_coord * uv_rect.zw);
        if (do_flip)
        {
            sample_coord += flip_offset;
        }
        float4 _15866 = float4(sample_coord, depth, 1.0);
        float4 _15869 = _15866;
        _15869.z = _15866.w;
        avg += shadow.sample_compare(shadow_sampler, _15869.xy / _15869.z, _15866.z / _15869.z);
    }
    return half(avg * (1.0 / float(sc_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
bool sc_use_light_projector(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(0)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_projector_use_mipmaps(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(4)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, const device InstanceDataBuffer& instances, thread _15429& frag_to_light, thread float4& gl_FragCoord, const device OmniLights& omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    half omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    half size = half(0.0);
    bool _15938 = sc_use_light_soft_shadows(draw_call);
    bool _15945;
    if (_15938)
    {
        _15945 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _15945 = _15938;
    }
    if (_15945)
    {
        half t = half(omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _15969 = omni_attenuation > half(6.103515625e-05);
    bool _15976;
    if (_15969)
    {
        _15976 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _15976 = _15969;
    }
    if (_15976)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _15987 = base_uv_rect;
        float2 _15989 = _15987.xy + texel_size;
        base_uv_rect.x = _15989.x;
        base_uv_rect.y = _15989.y;
        float4 _15996 = base_uv_rect;
        float2 _15998 = _15996.zw - (texel_size * 2.0);
        base_uv_rect.z = _15998.x;
        base_uv_rect.w = _15998.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _16012;
        if (positional_shadow_offset > 0.0)
        {
            _16012 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _16012 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _16012;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _16067 = sc_use_light_soft_shadows(draw_call);
        bool _16074;
        if (_16067)
        {
            _16074 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _16074 = _16067;
        }
        if (_16074)
        {
            float blocker_count = 0.0;
            float blocker_average = 0.0;
            float2 param_3 = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
            float r = (quick_hash(param_3) * 2.0) * 3.1415927410125732421875;
            float sr = sin(r);
            float cr = cos(r);
            float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
            float3 basis_normal = shadow_dir;
            float3 v0 = (abs(basis_normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
            float3 tangent = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent, basis_normal));
            float z_norm = 1.0 - (shadow_len * omni_lights.data[idx].inv_radius);
            tangent *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            bitangent *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _16193 = uv_rect;
                    float2 _16195 = _16193.xy + flip_offset;
                    uv_rect.x = _16195.x;
                    uv_rect.y = _16195.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _16206 = pos.z;
                float3 _16207 = pos;
                float2 _16210 = _16207.xy / float2(_16206);
                pos.x = _16210.x;
                pos.y = _16210.y;
                float3 _16215 = pos;
                float2 _16219 = (_16215.xy * 0.5) + float2(0.5);
                pos.x = _16219.x;
                pos.y = _16219.y;
                float3 _16226 = pos;
                float2 _16231 = uv_rect.xy + (_16226.xy * uv_rect.zw);
                pos.x = _16231.x;
                pos.y = _16231.y;
                float d = float4(shadow_atlas.sample(SAMPLER_LINEAR_CLAMP, pos.xy, level(0.0))).x;
                if (d > z_norm)
                {
                    blocker_average += d;
                    blocker_count += 1.0;
                }
            }
            if (blocker_count > 0.0)
            {
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                tangent *= penumbra;
                bitangent *= penumbra;
                z_norm += (omni_lights.data[idx].inv_radius * omni_lights.data[idx].shadow_bias);
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _16329 = uv_rect_1;
                        float2 _16331 = _16329.xy + flip_offset;
                        uv_rect_1.x = _16331.x;
                        uv_rect_1.y = _16331.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _16342 = pos_1.z;
                    float3 _16343 = pos_1;
                    float2 _16346 = _16343.xy / float2(_16342);
                    pos_1.x = _16346.x;
                    pos_1.y = _16346.y;
                    float3 _16351 = pos_1;
                    float2 _16355 = (_16351.xy * 0.5) + float2(0.5);
                    pos_1.x = _16355.x;
                    pos_1.y = _16355.y;
                    float3 _16362 = pos_1;
                    float2 _16367 = uv_rect_1.xy + (_16362.xy * uv_rect_1.zw);
                    pos_1.x = _16367.x;
                    pos_1.y = _16367.y;
                    float4 _16380 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _16383 = _16380;
                    _16383.z = _16380.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _16383.xy / _16383.z, _16380.z / _16383.z));
                }
                shadow /= half(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(half(1.0), shadow, half(omni_lights.data[idx].shadow_opacity));
            }
            else
            {
                shadow = half(1.0);
            }
        }
        else
        {
            float4 uv_rect_2 = base_uv_rect;
            float3 shadow_sample = fast::normalize(shadow_dir + normal_bias);
            if (shadow_sample.z >= 0.0)
            {
                float4 _16415 = uv_rect_2;
                float2 _16417 = _16415.xy + flip_offset;
                uv_rect_2.x = _16417.x;
                uv_rect_2.y = _16417.y;
                flip_offset *= (-1.0);
            }
            shadow_sample.z = 1.0 + abs(shadow_sample.z);
            float2 pos_2 = shadow_sample.xy / float2(shadow_sample.z);
            float depth = shadow_len - omni_lights.data[idx].shadow_bias;
            depth *= omni_lights.data[idx].inv_radius;
            depth = 1.0 - depth;
            float param_4 = omni_lights.data[idx].soft_shadow_scale / shadow_sample.z;
            float2 param_5 = pos_2;
            float4 param_6 = uv_rect_2;
            float2 param_7 = flip_offset;
            float param_8 = depth;
            float param_9 = taa_frame_count;
            shadow = mix(half(1.0), sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), half(omni_lights.data[idx].shadow_opacity));
        }
    }
    float3 color = float3(omni_lights.data[idx].color);
    bool _16476 = sc_use_light_projector(draw_call);
    bool _16484;
    if (_16476)
    {
        _16484 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _16484 = _16476;
    }
    if (_16484)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _16521 = local_v.z;
        float3 _16522 = local_v;
        float2 _16525 = _16522.xy / float2(_16521);
        local_v.x = _16525.x;
        local_v.y = _16525.y;
        float3 _16530 = local_v;
        float2 _16534 = (_16530.xy * 0.5) + float2(0.5);
        local_v.x = _16534.x;
        local_v.y = _16534.y;
        float2 proj_uv = local_v.xy * atlas_rect.zw;
        float2 texel_size_1 = float2(1.0) / float2(int2(decal_atlas_srgb.get_width(), decal_atlas_srgb.get_height()));
        proj_uv = fast::clamp(proj_uv, texel_size_1 * 0.5, atlas_rect.zw - (texel_size_1 * 0.5));
        if (sc_projector_use_mipmaps(draw_call))
        {
            float3 local_v_ddx = (omni_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddx, 1.0)).xyz;
            local_v_ddx = fast::normalize(local_v_ddx);
            if (local_v_ddx.z >= 0.0)
            {
                local_v_ddx.z += 1.0;
            }
            else
            {
                local_v_ddx.z = 1.0 - local_v_ddx.z;
            }
            float _16596 = local_v_ddx.z;
            float3 _16597 = local_v_ddx;
            float2 _16600 = _16597.xy / float2(_16596);
            local_v_ddx.x = _16600.x;
            local_v_ddx.y = _16600.y;
            float3 _16605 = local_v_ddx;
            float2 _16609 = (_16605.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _16609.x;
            local_v_ddx.y = _16609.y;
            float2 proj_uv_ddx = (local_v_ddx.xy * atlas_rect.zw) - proj_uv;
            float3 local_v_ddy = (omni_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddy, 1.0)).xyz;
            local_v_ddy = fast::normalize(local_v_ddy);
            if (local_v_ddy.z >= 0.0)
            {
                local_v_ddy.z += 1.0;
            }
            else
            {
                local_v_ddy.z = 1.0 - local_v_ddy.z;
            }
            float _16652 = local_v_ddy.z;
            float3 _16653 = local_v_ddy;
            float2 _16656 = _16653.xy / float2(_16652);
            local_v_ddy.x = _16656.x;
            local_v_ddy.y = _16656.y;
            float3 _16661 = local_v_ddy;
            float2 _16665 = (_16661.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _16665.x;
            local_v_ddy.y = _16665.y;
            float2 proj_uv_ddy = (local_v_ddy.xy * atlas_rect.zw) - proj_uv;
            float4 proj = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + atlas_rect.xy), gradient2d(proj_uv_ddx, proj_uv_ddy));
            color *= (proj.xyz * proj.w);
        }
        else
        {
            float4 proj_1 = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + atlas_rect.xy), level(0.0));
            color *= (proj_1.xyz * proj_1.w);
        }
    }
    float3 light_rel_vec_norm = light_rel_vec / float3(light_length);
    half3 param_10 = normal;
    half3 param_11 = half3(light_rel_vec_norm);
    half3 param_12 = eye_vec;
    half param_13 = size;
    half3 param_14 = half3(color);
    bool param_15 = false;
    half param_16 = omni_attenuation * shadow;
    half3 param_17 = f0;
    half param_18 = roughness;
    half param_19 = metallic;
    half param_20 = half(omni_lights.data[idx].specular_amount);
    half3 param_21 = albedo;
    half param_22 = alpha;
    float2 param_23 = screen_uv;
    half3 param_24 = energy_compensation;
    half3 param_25 = diffuse_light;
    half3 param_26 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, draw_call, scene_data_block, instances, frag_to_light);
    alpha = param_22;
    diffuse_light = param_25;
    specular_light = param_26;
}

static inline __attribute__((always_inline))
uint sc_spot_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(14)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
half sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _15648 = float4(pos, depth, 1.0);
        float4 _15651 = _15648;
        _15651.z = _15648.w;
        return half(shadow.sample_compare(shadow_sampler, _15651.xy / _15651.z, _15648.z / _15651.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float4 _15713 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _15716 = _15713;
        _15716.z = _15713.w;
        avg += shadow.sample_compare(shadow_sampler, _15716.xy / _15716.z, _15713.z / _15716.z);
    }
    return half(avg * (1.0 / float(sc_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, const device InstanceDataBuffer& instances, thread _15429& frag_to_light, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& spot_lights)
{
    float3 light_rel_vec = float3(spot_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    half3 light_rel_vec_norm = half3(light_rel_vec / float3(light_length));
    float param = light_length;
    float param_1 = spot_lights.data[idx].inv_radius;
    float param_2 = spot_lights.data[idx].attenuation;
    half spot_attenuation = get_omni_attenuation(param, param_1, param_2);
    float3 spot_dir = float3(spot_lights.data[idx].direction);
    float cone_angle = spot_lights.data[idx].cone_angle;
    float scos = fast::max(dot(-float3(light_rel_vec_norm), spot_dir), cone_angle);
    float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cone_angle));
    spot_attenuation *= half(1.0 - powr(spot_rim, spot_lights.data[idx].cone_attenuation));
    half size = half(0.0);
    bool _16826 = sc_use_light_soft_shadows(draw_call);
    bool _16833;
    if (_16826)
    {
        _16833 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _16833 = _16826;
    }
    if (_16833)
    {
        half t = half(spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _16855 = spot_attenuation > half(6.103515625e-05);
    bool _16862;
    if (_16855)
    {
        _16862 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _16862 = _16855;
    }
    if (_16862)
    {
        float3 normal_bias = ((float3(normal) * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - float(abs(dot(normal, light_rel_vec_norm))));
        float3 _16885;
        if (positional_shadow_offset > 0.0)
        {
            _16885 = float3(light_rel_vec_norm) * positional_shadow_offset;
        }
        else
        {
            _16885 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _16885;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _16921 = sc_use_light_soft_shadows(draw_call);
        bool _16928;
        if (_16921)
        {
            _16928 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _16928 = _16921;
        }
        if (_16928)
        {
            float z_norm = dot(spot_dir, -light_rel_vec) * spot_lights.data[idx].inv_radius;
            float2 shadow_uv = (splane.xy * spot_lights.data[idx].atlas_rect.zw) + spot_lights.data[idx].atlas_rect.xy;
            float blocker_count = 0.0;
            float blocker_average = 0.0;
            float2 param_3 = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
            float r = (quick_hash(param_3) * 2.0) * 3.1415927410125732421875;
            float sr = sin(r);
            float cr = cos(r);
            float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
            float uv_size = (spot_lights.data[idx].soft_shadow_size * z_norm) * spot_lights.data[idx].soft_shadow_scale;
            float2 clamp_max = spot_lights.data[idx].atlas_rect.xy + spot_lights.data[idx].atlas_rect.zw;
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 suv = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy) * uv_size);
                suv = fast::clamp(suv, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                float d = float4(shadow_atlas.sample(SAMPLER_LINEAR_CLAMP, suv, level(0.0))).x;
                if (d > splane.z)
                {
                    blocker_average += d;
                    blocker_count += 1.0;
                }
            }
            if (blocker_count > 0.0)
            {
                blocker_average /= (blocker_count * spot_lights.data[idx].shadow_near_scale);
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                uv_size *= penumbra;
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _17111 = float4(suv_1, splane.z, 1.0);
                    float4 _17114 = _17111;
                    _17114.z = _17111.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _17114.xy / _17114.z, _17111.z / _17114.z));
                }
                shadow /= half(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(half(1.0), shadow, half(spot_lights.data[idx].shadow_opacity));
            }
            else
            {
                shadow = half(1.0);
            }
        }
        else
        {
            float3 shadow_uv_1 = float3((splane.xy * spot_lights.data[idx].atlas_rect.zw) + spot_lights.data[idx].atlas_rect.xy, splane.z);
            float2 param_4 = scene_data_block.data.shadow_atlas_pixel_size * spot_lights.data[idx].soft_shadow_scale;
            float3 param_5 = shadow_uv_1;
            float param_6 = taa_frame_count;
            shadow = mix(half(1.0), sample_pcf_shadow(shadow_atlas, param_4, param_5, param_6, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), half(spot_lights.data[idx].shadow_opacity));
        }
    }
    float3 color = float3(spot_lights.data[idx].color);
    bool _17172 = sc_use_light_projector(draw_call);
    bool _17180;
    if (_17172)
    {
        _17180 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _17180 = _17172;
    }
    if (_17180)
    {
        float4 splane_1 = spot_lights.data[idx].shadow_matrix * float4(vertex0, 1.0);
        splane_1 /= float4(splane_1.w);
        float2 proj_uv = splane_1.xy * spot_lights.data[idx].projector_rect.zw;
        if (sc_projector_use_mipmaps(draw_call))
        {
            float4 splane_ddx = spot_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddx, 1.0);
            splane_ddx /= float4(splane_ddx.w);
            float2 proj_uv_ddx = (splane_ddx.xy * spot_lights.data[idx].projector_rect.zw) - proj_uv;
            float4 splane_ddy = spot_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddy, 1.0);
            splane_ddy /= float4(splane_ddy.w);
            float2 proj_uv_ddy = (splane_ddy.xy * spot_lights.data[idx].projector_rect.zw) - proj_uv;
            float4 proj = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + spot_lights.data[idx].projector_rect.xy), gradient2d(proj_uv_ddx, proj_uv_ddy));
            color *= (proj.xyz * proj.w);
        }
        else
        {
            float4 proj_1 = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + spot_lights.data[idx].projector_rect.xy), level(0.0));
            color *= (proj_1.xyz * proj_1.w);
        }
    }
    half3 param_7 = normal;
    half3 param_8 = light_rel_vec_norm;
    half3 param_9 = eye_vec;
    half param_10 = size;
    half3 param_11 = half3(color);
    bool param_12 = false;
    half param_13 = spot_attenuation * shadow;
    half3 param_14 = f0;
    half param_15 = roughness;
    half param_16 = metallic;
    half param_17 = half(spot_lights.data[idx].specular_amount);
    half3 param_18 = albedo;
    half param_19 = alpha;
    float2 param_20 = screen_uv;
    half3 param_21 = energy_compensation;
    half3 param_22 = diffuse_light;
    half3 param_23 = specular_light;
    light_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, draw_call, scene_data_block, instances, frag_to_light);
    alpha = param_19;
    diffuse_light = param_22;
    specular_light = param_23;
}

static inline __attribute__((always_inline))
uint sc_area_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(16)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
void clip_quad_to_horizon(thread spvUnsafeArray<float3, 5>& L, thread int& vertex_count)
{
    int config = 0;
    if (L[0].y > 0.0)
    {
        config++;
    }
    if (L[1].y > 0.0)
    {
        config += 2;
    }
    if (L[2].y > 0.0)
    {
        config += 4;
    }
    if (L[3].y > 0.0)
    {
        config += 8;
    }
    vertex_count = 0;
    if (config == 0)
    {
    }
    else
    {
        if (config == 1)
        {
            vertex_count = 3;
            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
            L[2] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
        }
        else
        {
            if (config == 2)
            {
                vertex_count = 3;
                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
            }
            else
            {
                if (config == 3)
                {
                    vertex_count = 4;
                    L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
                    L[3] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
                }
                else
                {
                    if (config == 4)
                    {
                        vertex_count = 3;
                        L[0] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                        L[1] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                    }
                    else
                    {
                        if (config == 5)
                        {
                            vertex_count = 0;
                        }
                        else
                        {
                            if (config == 6)
                            {
                                vertex_count = 4;
                                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                                L[3] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                            }
                            else
                            {
                                if (config == 7)
                                {
                                    vertex_count = 5;
                                    L[4] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
                                    L[3] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                                }
                                else
                                {
                                    if (config == 8)
                                    {
                                        vertex_count = 3;
                                        L[0] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                        L[1] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                        L[2] = L[3];
                                    }
                                    else
                                    {
                                        if (config == 9)
                                        {
                                            vertex_count = 4;
                                            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
                                            L[2] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                        }
                                        else
                                        {
                                            if (config == 10)
                                            {
                                                vertex_count = 0;
                                            }
                                            else
                                            {
                                                if (config == 11)
                                                {
                                                    vertex_count = 5;
                                                    L[4] = L[3];
                                                    L[3] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                                    L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
                                                }
                                                else
                                                {
                                                    if (config == 12)
                                                    {
                                                        vertex_count = 4;
                                                        L[1] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                                                        L[0] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                                    }
                                                    else
                                                    {
                                                        if (config == 13)
                                                        {
                                                            vertex_count = 5;
                                                            L[4] = L[3];
                                                            L[3] = L[2];
                                                            L[2] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                                                            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
                                                        }
                                                        else
                                                        {
                                                            if (config == 14)
                                                            {
                                                                vertex_count = 5;
                                                                L[4] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                                                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                                                            }
                                                            else
                                                            {
                                                                if (config == 15)
                                                                {
                                                                    vertex_count = 4;
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (vertex_count == 3)
    {
        L[3] = L[0];
    }
    if (vertex_count == 4)
    {
        L[4] = L[0];
    }
}

static inline __attribute__((always_inline))
float3 integrate_edge_hill(thread const float3& p0, thread const float3& p1)
{
    float cosTheta = dot(p0, p1);
    float x = cosTheta;
    float y = abs(x);
    float a = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y)) * y);
    float b = 3.4506800174713134765625 + ((4.18813991546630859375 + y) * y);
    float theta_sintheta = a / b;
    if (x < 0.0)
    {
        theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x * x))) - theta_sintheta;
    }
    return cross(p0, p1) * theta_sintheta;
}

static inline __attribute__((always_inline))
float3 fetch_ltc_lod(thread const float2& uv, thread const float4& texture_rect, thread const float& lod, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler)
{
    float low = fast::min(fast::max(floor(lod), 0.0), max_mipmap - 1.0);
    float high = fast::min(fast::max(floor(lod + 1.0), 1.0), max_mipmap);
    float2 sample_pos = texture_rect.xy + (fast::clamp(uv, float2(0.0), float2(1.0)) * texture_rect.zw);
    float4 sample_col_low = area_light_atlas.sample(texture_sampler, sample_pos, level(low));
    float4 sample_col_high = area_light_atlas.sample(texture_sampler, sample_pos, level(high));
    float blend = high - fast::clamp(lod, high - 1.0, high);
    float4 sample_col = mix(sample_col_high, sample_col_low, float4(blend));
    return sample_col.xyz * sample_col.w;
}

static inline __attribute__((always_inline))
float3 fetch_ltc_filtered_texture_with_form_factor(thread const float4& texture_rect, thread const spvUnsafeArray<float3, 4>& L, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler)
{
    float3 L0 = fast::normalize(L[0]);
    float3 L1 = fast::normalize(L[1]);
    float3 L2 = fast::normalize(L[2]);
    float3 L3 = fast::normalize(L[3]);
    float3 F = float3(0.0);
    float3 param = L0;
    float3 param_1 = L1;
    F += integrate_edge_hill(param, param_1);
    float3 param_2 = L1;
    float3 param_3 = L2;
    F += integrate_edge_hill(param_2, param_3);
    float3 param_4 = L2;
    float3 param_5 = L3;
    F += integrate_edge_hill(param_4, param_5);
    float3 param_6 = L3;
    float3 param_7 = L0;
    F += integrate_edge_hill(param_6, param_7);
    float lod = 0.0;
    float2 uv;
    if (dot(F, F) < 1.000000016862383526387164645044e-16)
    {
        uv = float2(0.5);
        lod = max_mipmap;
    }
    else
    {
        float3 lx = L[1] - L[0];
        float3 ly = L[3] - L[0];
        float3 ln = cross(lx, ly);
        float dist_x_area = dot(L[0], ln);
        float d = dist_x_area / dot(F, ln);
        float3 isec = F * d;
        float3 li = isec - L[0];
        float dot_lxy = dot(lx, ly);
        float inv_dot_lxlx = 1.0 / dot(lx, lx);
        float3 ly_ = ly - ((lx * dot_lxy) * inv_dot_lxlx);
        uv.y = dot(li, ly_) / dot(ly_, ly_);
        uv.x = (dot(li, lx) * inv_dot_lxlx) - ((dot_lxy * inv_dot_lxlx) * uv.y);
        lod = abs(dist_x_area) / powr(dot(ln, ln), 0.75);
        lod = log(2048.0 * lod) / 1.098612308502197265625;
    }
    float2 param_8 = float2(1.0) - uv;
    float4 param_9 = texture_rect;
    float param_10 = lod;
    float param_11 = max_mipmap;
    return fetch_ltc_lod(param_8, param_9, param_10, param_11, area_light_atlas, texture_sampler);
}

static inline __attribute__((always_inline))
float integrate_edge(thread const float3& p_proj0, thread const float3& p_proj1, thread const float3& p0, thread const float3& p1)
{
    float epsilon = 9.9999997473787516355514526367188e-06;
    bool opposite_sides = dot(p_proj0, p_proj1) < ((-1.0) + epsilon);
    if (opposite_sides)
    {
        float3 half_point_t = p0 + (fast::normalize(p1 - p0) * dot(p0, fast::normalize(p0 - p1)));
        float3 half_point = fast::normalize(half_point_t);
        float theta_sintheta = 0.0;
        float cosTheta = dot(p_proj0, half_point);
        float x = cosTheta;
        float y = abs(x);
        float a = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y)) * y);
        float b = 3.4506800174713134765625 + ((4.18813991546630859375 + y) * y);
        theta_sintheta = a / b;
        if (x < 0.0)
        {
            theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x * x))) - theta_sintheta;
        }
        float aa = (cross(p_proj0, half_point) * theta_sintheta).y;
        float cosTheta_1 = dot(half_point, p_proj1);
        float x_1 = cosTheta_1;
        float y_1 = abs(x_1);
        float a_1 = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y_1)) * y_1);
        float b_1 = 3.4506800174713134765625 + ((4.18813991546630859375 + y_1) * y_1);
        theta_sintheta = a_1 / b_1;
        if (x_1 < 0.0)
        {
            theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x_1 * x_1))) - theta_sintheta;
        }
        float bb = (cross(half_point, p_proj1) * theta_sintheta).y;
        return aa + bb;
    }
    else
    {
        float cosTheta_2 = dot(p_proj0, p_proj1);
        float x_2 = cosTheta_2;
        float y_2 = abs(x_2);
        float a_2 = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y_2)) * y_2);
        float b_2 = 3.4506800174713134765625 + ((4.18813991546630859375 + y_2) * y_2);
        float theta_sintheta_1 = a_2 / b_2;
        if (x_2 < 0.0)
        {
            theta_sintheta_1 = (3.1415927410125732421875 * rsqrt(1.0 - (x_2 * x_2))) - theta_sintheta_1;
        }
        return (cross(p_proj0, p_proj1) * theta_sintheta_1).y;
    }
}

static inline __attribute__((always_inline))
float ltc_integrate_clipped_quad(thread const spvUnsafeArray<float3, 5>& L, thread const spvUnsafeArray<float3, 5>& L_proj, thread const int& vertices_above_horizon)
{
    float3 param = L_proj[0];
    float3 param_1 = L_proj[1];
    float3 param_2 = L[0];
    float3 param_3 = L[1];
    float I = integrate_edge(param, param_1, param_2, param_3);
    float3 param_4 = L_proj[1];
    float3 param_5 = L_proj[2];
    float3 param_6 = L[1];
    float3 param_7 = L[2];
    I += integrate_edge(param_4, param_5, param_6, param_7);
    float3 param_8 = L_proj[2];
    float3 param_9 = L_proj[3];
    float3 param_10 = L[2];
    float3 param_11 = L[3];
    I += integrate_edge(param_8, param_9, param_10, param_11);
    if (vertices_above_horizon >= 4)
    {
        float3 param_12 = L_proj[3];
        float3 param_13 = L_proj[4];
        float3 param_14 = L[3];
        float3 param_15 = L[4];
        I += integrate_edge(param_12, param_13, param_14, param_15);
    }
    if (vertices_above_horizon == 5)
    {
        float3 param_16 = L_proj[4];
        float3 param_17 = L_proj[0];
        float3 param_18 = L[4];
        float3 param_19 = L[0];
        I += integrate_edge(param_16, param_17, param_18, param_19);
    }
    return abs(I);
}

static inline __attribute__((always_inline))
void ltc_evaluate(thread const float3& normal, thread const float3& eye_vec, thread float3x3& M_inv, thread const spvUnsafeArray<float3, 4>& points, thread const float4& texture_rect, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler, thread float& integral, thread float3& tex_color)
{
    tex_color = float3(1.0);
    float3 z = -fast::normalize(eye_vec - (normal * dot(eye_vec, normal)));
    float3 x = cross(normal, z);
    M_inv = M_inv * transpose(float3x3(float3(x), float3(normal), float3(z)));
    spvUnsafeArray<float3, 5> L;
    L[0] = M_inv * points[0];
    L[1] = M_inv * points[1];
    L[2] = M_inv * points[2];
    L[3] = M_inv * points[3];
    spvUnsafeArray<float3, 4> L_unclipped;
    L_unclipped[0] = L[0];
    L_unclipped[1] = L[1];
    L_unclipped[2] = L[2];
    L_unclipped[3] = L[3];
    spvUnsafeArray<float3, 5> param = L;
    int param_1;
    clip_quad_to_horizon(param, param_1);
    L = param;
    int n = param_1;
    if (n == 0)
    {
        integral = 0.0;
        return;
    }
    spvUnsafeArray<float3, 5> L_proj;
    L_proj[0] = fast::normalize(L[0]);
    L_proj[1] = fast::normalize(L[1]);
    L_proj[2] = fast::normalize(L[2]);
    L_proj[3] = fast::normalize(L[3]);
    L_proj[4] = fast::normalize(L[4]);
    if (any(texture_rect != float4(0.0)))
    {
        float4 param_2 = texture_rect;
        spvUnsafeArray<float3, 4> param_3 = L_unclipped;
        float param_4 = max_mipmap;
        tex_color = fetch_ltc_filtered_texture_with_form_factor(param_2, param_3, param_4, area_light_atlas, texture_sampler);
    }
    float3 pnorm = fast::normalize(cross(L_proj[0] - L_proj[1], L_proj[2] - L_proj[1]));
    if (abs(dot(pnorm, L_proj[0])) < 1.0000000133514319600180897396058e-10)
    {
        float3 r10 = points[0] - points[1];
        float3 r12 = points[2] - points[1];
        float alpha = (-dot(points[1], r10)) / dot(r10, r10);
        float beta = (-dot(points[1], r12)) / dot(r12, r12);
        if ((((0.0 < alpha) && (alpha < 1.0)) && (0.0 < beta)) && (beta < 1.0))
        {
            integral = 1.0;
            return;
        }
        else
        {
            integral = 0.0;
            return;
        }
    }
    spvUnsafeArray<float3, 5> param_5 = L;
    spvUnsafeArray<float3, 5> param_6 = L_proj;
    int param_7 = n;
    float I = ltc_integrate_clipped_quad(param_5, param_6, param_7);
    integral = I / 6.283185482025146484375;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _14001;
    if (p_x >= 0.0)
    {
        _14001 = res;
    }
    else
    {
        _14001 = 3.1415927410125732421875 - res;
    }
    return _14001;
}

static inline __attribute__((always_inline))
void ltc_evaluate_specular(thread const float3& normal, thread const float3& eye_vec, thread const float& roughness, thread const spvUnsafeArray<float3, 4>& points, thread const float4& texture_rect, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr, thread float& ltc_specular, thread float2& fresnel, thread float3& ltc_specular_tex_color)
{
    float param = dot(normal, eye_vec);
    float theta = acos_approx(param);
    float2 lut_pos = float2(fast::max(roughness, 0.0199999995529651641845703125), theta / 1.57079637050628662109375);
    float2 lut_uv = (lut_pos * 0.984375) + float2(0.0078125);
    float4 M_brdf_abcd = ltc_lut1.sample(ltc_lut1Smplr, lut_uv);
    float3 M_brdf_e_mag_fres = ltc_lut2.sample(ltc_lut2Smplr, lut_uv).xyz;
    float scale = 1.0 / ((M_brdf_abcd.x * M_brdf_e_mag_fres.x) - (M_brdf_abcd.y * M_brdf_abcd.w));
    float3x3 M_inv = float3x3(float3(float3(0.0, 0.0, 1.0 / M_brdf_abcd.z)), float3(float3((-M_brdf_abcd.w) * scale, M_brdf_abcd.x * scale, 0.0)), float3(float3((-M_brdf_e_mag_fres.x) * scale, M_brdf_abcd.y * scale, 0.0)));
    float3 param_1 = normal;
    float3 param_2 = eye_vec;
    float3x3 param_3 = M_inv;
    spvUnsafeArray<float3, 4> param_4 = points;
    float4 param_5 = texture_rect;
    float param_6 = max_mipmap;
    float param_7;
    float3 param_8;
    ltc_evaluate(param_1, param_2, param_3, param_4, param_5, param_6, area_light_atlas, texture_sampler, param_7, param_8);
    ltc_specular = param_7;
    ltc_specular_tex_color = param_8;
    fresnel = M_brdf_e_mag_fres.yz;
}

static inline __attribute__((always_inline))
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread const half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread half3& diffuse_light, thread half3& specular_light, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    half EPSILON = half(5.9604644775390625e-08);
    half3 area_width = half3(float3(area_lights.data[idx].area_width));
    half3 area_height = half3(float3(area_lights.data[idx].area_height));
    bool _17365 = dot(area_width, area_width) < EPSILON;
    bool _17374;
    if (!_17365)
    {
        _17374 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _17374 = _17365;
    }
    if (_17374)
    {
        return;
    }
    if (dot(float3(area_lights.data[idx].direction), vertex0 - float3(area_lights.data[idx].position)) <= 0.0)
    {
        return;
    }
    half a_len = length(area_width);
    half b_len = length(area_height);
    half a_half_len = a_len / half(2.0);
    half b_half_len = b_len / half(2.0);
    half3 light_center = half3(float3(area_lights.data[idx].position));
    half3 light_to_vert = half3(vertex0) - light_center;
    half3 area_a_dir = normalize(area_width);
    half3 area_b_dir = normalize(area_height);
    half3 area_direction = half3(float3(area_lights.data[idx].direction));
    half3 pos_local_to_light = half3(dot(light_to_vert, area_a_dir), dot(light_to_vert, area_b_dir), dot(light_to_vert, -area_direction));
    half3 closest_point_local_to_light = half3(clamp(pos_local_to_light.x, -a_half_len, a_half_len), clamp(pos_local_to_light.y, -b_half_len, b_half_len), half(0.0));
    half dist = length(closest_point_local_to_light - pos_local_to_light);
    half light_length = max(half(0.0), dist);
    float param = float(light_length);
    float param_1 = area_lights.data[idx].inv_radius;
    float param_2 = area_lights.data[idx].attenuation;
    half light_attenuation_raw = get_omni_attenuation(param, param_1, param_2);
    half light_attenuation_ltc = light_attenuation_raw * (light_length * light_length);
    half shadow = half(1.0);
    bool _17480 = light_attenuation_raw > half(6.103515625e-05);
    bool _17487;
    if (_17480)
    {
        _17487 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _17487 = _17480;
    }
    if (_17487)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _17498 = base_uv_rect;
        float2 _17500 = _17498.xy + texel_size;
        base_uv_rect.x = _17500.x;
        base_uv_rect.y = _17500.y;
        float4 _17507 = base_uv_rect;
        float2 _17509 = _17507.zw - (texel_size * 2.0);
        base_uv_rect.z = _17509.x;
        base_uv_rect.w = _17509.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _17562 = sc_use_light_soft_shadows(draw_call);
        bool _17569;
        if (_17562)
        {
            _17569 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _17569 = _17562;
        }
        if (_17569)
        {
            float blocker_count = 0.0;
            float blocker_average = 0.0;
            float2 param_3 = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
            float r = (quick_hash(param_3) * 2.0) * 3.1415927410125732421875;
            float sr = sin(r);
            float cr = cos(r);
            float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
            float3 basis_normal = shadow_dir;
            float3 v0 = (abs(basis_normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
            float3 tangent = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent, basis_normal));
            float z_norm = 1.0 - (shadow_len * inv_center_range);
            tangent *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            bitangent *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _17685 = pos.z;
                float3 _17686 = pos;
                float2 _17689 = _17686.xy / float2(_17685);
                pos.x = _17689.x;
                pos.y = _17689.y;
                float3 _17694 = pos;
                float2 _17698 = (_17694.xy * 0.5) + float2(0.5);
                pos.x = _17698.x;
                pos.y = _17698.y;
                float3 _17705 = pos;
                float2 _17710 = uv_rect.xy + (_17705.xy * uv_rect.zw);
                pos.x = _17710.x;
                pos.y = _17710.y;
                float d = float4(shadow_atlas.sample(SAMPLER_LINEAR_CLAMP, pos.xy, level(0.0))).x;
                if (d > z_norm)
                {
                    blocker_average += d;
                    blocker_count += 1.0;
                }
            }
            if (blocker_count > 0.0)
            {
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                tangent *= penumbra;
                bitangent *= penumbra;
                z_norm += (inv_center_range * area_lights.data[idx].shadow_bias);
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _17805 = pos_1.z;
                    float3 _17806 = pos_1;
                    float2 _17809 = _17806.xy / float2(_17805);
                    pos_1.x = _17809.x;
                    pos_1.y = _17809.y;
                    float3 _17814 = pos_1;
                    float2 _17818 = (_17814.xy * 0.5) + float2(0.5);
                    pos_1.x = _17818.x;
                    pos_1.y = _17818.y;
                    float3 _17825 = pos_1;
                    float2 _17830 = uv_rect_1.xy + (_17825.xy * uv_rect_1.zw);
                    pos_1.x = _17830.x;
                    pos_1.y = _17830.y;
                    float4 _17843 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _17846 = _17843;
                    _17846.z = _17843.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _17846.xy / _17846.z, _17843.z / _17846.z));
                }
                shadow /= half(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(half(1.0), shadow, half(area_lights.data[idx].shadow_opacity));
            }
            else
            {
                shadow = half(1.0);
            }
        }
        else
        {
            float4 uv_rect_2 = base_uv_rect;
            float3 shadow_sample = fast::normalize(shadow_dir + normal_bias);
            shadow_sample.z = 1.0 + abs(shadow_sample.z);
            float2 pos_2 = shadow_sample.xy / float2(shadow_sample.z);
            float depth = shadow_len - area_lights.data[idx].shadow_bias;
            depth *= inv_center_range;
            depth = 1.0 - depth;
            float param_4 = area_lights.data[idx].soft_shadow_scale / shadow_sample.z;
            float2 param_5 = pos_2;
            float4 param_6 = uv_rect_2;
            float2 param_7 = float2(0.0);
            float param_8 = depth;
            float param_9 = taa_frame_count;
            shadow = mix(half(1.0), sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), half(area_lights.data[idx].shadow_opacity));
        }
    }
    light_attenuation_ltc *= shadow;
    half light_attenuation = light_attenuation_raw * shadow;
    half3 color = half3(float3(area_lights.data[idx].color));
    float max_mipmap = area_lights.data[idx].cone_angle;
    half3 h_area_width = area_width / half3(half(2.0));
    half3 h_area_height = area_height / half3(half(2.0));
    spvUnsafeArray<float3, 4> points;
    points[0] = ((float3(area_lights.data[idx].position) - float3(h_area_width)) - float3(h_area_height)) - vertex0;
    points[1] = ((float3(area_lights.data[idx].position) + float3(h_area_width)) - float3(h_area_height)) - vertex0;
    points[2] = ((float3(area_lights.data[idx].position) + float3(h_area_width)) + float3(h_area_height)) - vertex0;
    points[3] = ((float3(area_lights.data[idx].position) - float3(h_area_width)) + float3(h_area_height)) - vertex0;
    float ltc_diffuse = 0.0;
    float3 ltc_diffuse_tex_color = float3(1.0);
    float ltc_specular = 0.0;
    float3 ltc_specular_tex_color = float3(1.0);
    float2 ltc_fresnel = float2(0.0);
    half3 fresnel_color = half3(half(0.0));
    float3 param_10 = float3(normal);
    float3 param_11 = float3(eye_vec);
    float3x3 param_12 = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    spvUnsafeArray<float3, 4> param_13 = points;
    float4 param_14 = area_lights.data[idx].projector_rect;
    float param_15 = max_mipmap;
    float param_16;
    float3 param_17;
    ltc_evaluate(param_10, param_11, param_12, param_13, param_14, param_15, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, param_16, param_17);
    ltc_diffuse = param_16;
    ltc_diffuse_tex_color = param_17;
    float3 param_18 = float3(normal);
    float3 param_19 = float3(eye_vec);
    float param_20 = float(roughness);
    spvUnsafeArray<float3, 4> param_21 = points;
    float4 param_22 = area_lights.data[idx].projector_rect;
    float param_23 = max_mipmap;
    float param_24;
    float2 param_25;
    float3 param_26;
    ltc_evaluate_specular(param_18, param_19, param_20, param_21, param_22, param_23, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ltc_lut1, ltc_lut1Smplr, ltc_lut2, ltc_lut2Smplr, param_24, param_25, param_26);
    ltc_specular = param_24;
    ltc_fresnel = param_25;
    ltc_specular_tex_color = param_26;
    half f90 = clamp(dot(f0, half3(half(16.5))), metallic, half(1.0));
    fresnel_color = (f0 * max(half(ltc_fresnel.x), half(0.0))) + ((half3(f90) - f0) * max(half(ltc_fresnel.y), half(0.0)));
    half specular_amount = half(area_lights.data[idx].specular_amount);
    half area = a_len * b_len;
    half cc_attenuation = half(1.0);
    if (metallic < half(1.0))
    {
        diffuse_light += ((((half3(ltc_diffuse_tex_color) * half(ltc_diffuse)) * color) * light_attenuation_ltc) * cc_attenuation);
    }
    half3 spec = ((half3(ltc_specular_tex_color) * half(ltc_specular)) * color) * fresnel_color;
    specular_light += (((spec * specular_amount) * light_attenuation_ltc) * cc_attenuation);
}

static inline __attribute__((always_inline))
bool sc_float_color_dither(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 8u) != 0u;
}

static inline __attribute__((always_inline))
float3 float_color_dither_noise(thread const float2& p_pixel)
{
    return fract(float3(dot(float2(171.0, 231.0), p_pixel + float2(0.535000026226043701171875, 8.715000152587890625))) / float3(103.0, 71.0, 97.0));
}

static inline __attribute__((always_inline))
float3 float_color_dither(thread const float3& p_color, thread const float3& p_noise)
{
    float3 color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    float3 power = as_type<float3>(as_type<uint3>(fast::max(color, float3(6.103515625e-05))) & uint3(2139095040u));
    float3 step_size = power * float3(0.015625, 0.015625, 0.03125);
    return floor((color / step_size) + p_noise) * step_size;
}

static inline __attribute__((always_inline))
bool sc_use_material_debanding(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(11)) & 1u) != 0u;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh(draw_call) ? in.record_fade_interp : 0u;
    _15429 frag_to_light;
    bool needs_full_hit_unused;
    float2 streaming_uv;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float2 param = gl_FragCoord.xy;
        int2 param_1 = (*spvDescriptorSet1.scene_data_block).data.dither_origin;
        float threshold = fract(52.98291778564453125 * fract(dot(dither_pixel(param, param_1), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _19983;
        if ((record_fade & 128u) != 0u)
        {
            _19983 = threshold >= share;
        }
        else
        {
            _19983 = threshold < share;
        }
        if (_19983)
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
    float _20210;
    if ((*spvDescriptorSet3.material).m_water_clip_count > 0)
    {
        float2 param_2 = in.m_v_xz.xy;
        _20210 = m_water_clip_weight(param_2, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_water_clip_tex);
    }
    else
    {
        _20210 = 0.0;
    }
    float m_clip_w = _20210;
    bool _20222 = m_clip_w > 0.0;
    bool _20231;
    if (_20222)
    {
        float2 param_3 = in.m_v_xz.xy;
        _20231 = m_water_fade_noise(param_3) < m_clip_w;
    }
    else
    {
        _20231 = _20222;
    }
    bool m_clipped = _20231;
    if (m_clip_w >= 1.0)
    {
        discard_fragment();
    }
    bool _20241;
    if ((*spvDescriptorSet3.material).m_underwater_active != 0u)
    {
        _20241 = !((*spvDescriptorSet3.material).m_underwater_camera_below != 0u);
    }
    else
    {
        _20241 = inv_view_matrix[3].y > (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level);
    }
    bool m_camera_above = _20241;
    bool _20261 = gl_FrontFacing != m_camera_above;
    bool _20269;
    if (_20261)
    {
        _20269 = in.m_v_state.y < 0.5;
    }
    else
    {
        _20269 = _20261;
    }
    bool _20279;
    if (!_20269)
    {
        _20279 = ((*spvDescriptorSet3.material).m_underwater_active != 0u) && (!m_camera_above);
    }
    else
    {
        _20279 = _20269;
    }
    if (_20279)
    {
        discard_fragment();
    }
    float3 m_world_normal = in.m_v_normal_shore.xyz;
    if (in.m_v_state.y > 0.5)
    {
        float m_nl = length(in.m_v_normal_shore.xyz);
        float3 _20297;
        if (m_nl > 0.001000000047497451305389404296875)
        {
            _20297 = in.m_v_normal_shore.xyz / float3(m_nl);
        }
        else
        {
            _20297 = float3(0.0, 1.0, 0.0);
        }
        m_world_normal = _20297;
    }
    float2 m_rest_uv = fast::clamp(((in.m_v_xz.xy - (*spvDescriptorSet3.material).m_grid_center) / (*spvDescriptorSet3.material).m_ripple_domain_size) + float2(0.5), float2(0.0), float2(1.0));
    float2 param_4 = in.m_v_xz.xy;
    float2 param_5 = m_rest_uv;
    float m_rest_depth = m_depth_r(param_4, param_5, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_shore_depth_tex);
    float2 param_6 = in.m_v_xz.xy;
    float2 param_7 = m_rest_uv;
    float m_rest_fade = m_fade_r(param_6, param_7, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_ocean_fade_tex);
    float2 param_8 = in.m_v_xz.xy;
    m_ShoreTrain param_9;
    m_ShoreTrain param_10;
    float3 param_11;
    float3 param_12;
    bool _20345 = m_shore_trains_tangents(param_8, param_9, param_10, param_11, param_12, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_shore_wave_tex_a, spvDescriptorSet3.m_shore_wave_tex_b, spvDescriptorSet3.m_shore_wave_tex_c);
    m_ShoreTrain m_shore_first = param_9;
    m_ShoreTrain m_shore_second = param_10;
    float3 m_shore_tx = param_11;
    float3 m_shore_tz = param_12;
    bool m_shore_here = _20345;
    float2 m_fw_drawn = fwidth(in.m_v_xz.zw);
    float m_contact_footprint = fast::max(fast::max(m_fw_drawn.x, m_fw_drawn.y), 9.9999997473787516355514526367188e-05);
    float2 param_13 = in.m_v_xz.zw;
    float param_14 = m_contact_footprint;
    float2 param_15 = in.m_v_xz.zw;
    float param_16 = m_contact_footprint;
    float m_solid_foam = fast::max(m_contact_foam_at(param_13, param_14), m_body_foam_at(param_15, param_16, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_wf_table, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), spvDescriptorSet3.m_body_foam_tex));
    float m_foam = fast::max(in.m_v_state.x, m_solid_foam);
    float m_water_roughness = (*spvDescriptorSet3.material).m_pathtraced_roughness;
    bool _20389;
    if (true)
    {
        _20389 = in.m_v_state.y < 0.5;
    }
    else
    {
        _20389 = true;
    }
    if (_20389)
    {
        float2 param_17 = in.m_v_xz.xy;
        float3 param_18 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float3 param_19 = inv_view_matrix[3].xyz;
        float4x4 param_20 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_21 = read_viewport_size;
        float m_footprint_px = m_water_pixel_footprint(param_17, param_18, param_19, param_20, param_21);
        float2 param_22 = in.m_v_xz.xy;
        float param_23 = m_footprint_px;
        float4 param_24;
        float param_25;
        float4 _20425 = m_ocean_deriv_filtered(param_22, param_23, param_24, param_25, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_deriv_tex, spvDescriptorSet3.m_cascade_deriv_1, spvDescriptorSet3.m_cascade_deriv_2, spvDescriptorSet3.m_cascade_deriv_3, spvDescriptorSet3.m_ocean_disp_tex, spvDescriptorSet3.m_cascade_disp_1, spvDescriptorSet3.m_cascade_disp_2, spvDescriptorSet3.m_cascade_disp_3);
        float4 m_der = param_24;
        float m_hidden_var = param_25;
        float4 m_der_n = _20425;
        float2 param_26 = in.m_v_xz.xy;
        float3 m_disp = m_ocean_disp_all(param_26, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_deriv_tex, spvDescriptorSet3.m_cascade_deriv_1, spvDescriptorSet3.m_cascade_deriv_2, spvDescriptorSet3.m_cascade_deriv_3, spvDescriptorSet3.m_ocean_disp_tex, spvDescriptorSet3.m_cascade_disp_1, spvDescriptorSet3.m_cascade_disp_2, spvDescriptorSet3.m_cascade_disp_3).xyz;
        m_ShoreTrain param_27 = m_shore_first;
        m_ShoreTrain param_28 = m_shore_second;
        float2 param_29 = in.m_v_xz.xy;
        float2 param_30 = float2(0.0);
        float2 param_31 = in.m_v_xz.xy;
        float4 param_32 = m_der;
        float3 param_33 = m_disp;
        float param_34 = m_rest_fade;
        float param_35 = m_shore_trains_white(param_27, param_28, param_29, param_30, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_wf_fbm_table);
        m_foam = fast::max(m_foam_at_with(param_31, param_32, param_33, param_34, param_35, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_wf_table, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_foam_tex, spvDescriptorSet3.m_cascade_foam_1, spvDescriptorSet3.m_cascade_foam_2, spvDescriptorSet3.m_cascade_foam_3, spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_wake_height_0, spvDescriptorSet3.m_wake_height_1, spvDescriptorSet3.m_wake_height_2, spvDescriptorSet3.m_wake_height_3), m_solid_foam);
        m_der = m_der_n;
        float m_a = (*spvDescriptorSet3.material).m_pathtraced_roughness * (*spvDescriptorSet3.material).m_pathtraced_roughness;
        m_water_roughness = sqrt(sqrt((m_a * m_a) + m_hidden_var));
        if ((*spvDescriptorSet3.material).m_detail_enabled != 0u)
        {
            float2 param_36 = in.m_v_xz.xy;
            float3 param_37 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
            float3 param_38 = inv_view_matrix[3].xyz;
            float4x4 param_39 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
            float2 param_40 = read_viewport_size;
            float m_footprint = m_water_pixel_footprint(param_36, param_37, param_38, param_39, param_40);
            float m_k_hi = 3.1415927410125732421875 / (*spvDescriptorSet3.material).m_detail_texel;
            float m_shown = fast::clamp(log((3.1415927410125732421875 / (2.0 * m_footprint)) / (*spvDescriptorSet3.material).m_detail_k_min) / log(m_k_hi / (*spvDescriptorSet3.material).m_detail_k_min), 0.0, 1.0);
            float2 param_41 = in.m_v_xz.xy;
            float m_paw = m_water_cats_paw(param_41, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_weather_gusts, spvDescriptorSet3.m_weather_terrain_map, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map);
            if (m_shown > 0.0)
            {
                float2 param_42 = (*spvDescriptorSet3.material).m_detail_domain;
                float2 param_43 = in.m_v_xz.xy;
                m_der += (m_cascade_tex(spvDescriptorSet3.m_detail_deriv_tex, param_42, param_43, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT) * (m_shown * sqrt(m_paw)));
            }
            float m_a_1 = (*spvDescriptorSet3.material).m_pathtraced_roughness * (*spvDescriptorSet3.material).m_pathtraced_roughness;
            m_water_roughness = sqrt(sqrt(((m_a_1 * m_a_1) + m_hidden_var) + (((*spvDescriptorSet3.material).m_detail_variance * m_paw) * (1.0 - m_shown))));
        }
        float2 param_44 = in.m_v_xz.xy;
        float4 param_45 = m_der;
        float3 param_46 = m_disp;
        float param_47 = m_rest_fade;
        float param_48 = m_rest_depth;
        float3 param_49 = m_shore_tx;
        float3 param_50 = m_shore_tz;
        m_world_normal = m_surface_normal_pixel(param_44, param_45, param_46, param_47, param_48, param_49, param_50, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_wake_height_0, spvDescriptorSet3.m_wake_height_1, spvDescriptorSet3.m_wake_height_2, spvDescriptorSet3.m_wake_height_3, spvDescriptorSet3.m_ripple_height_tex);
        bool _20580 = (*spvDescriptorSet3.material).m_roller_strength > 0.0;
        bool _20592;
        if (_20580)
        {
            bool _20584 = m_foam > 0.0500000007450580596923828125;
            bool _20591;
            if (!_20584)
            {
                _20591 = in.m_v_state.z > 0.004999999888241291046142578125;
            }
            else
            {
                _20591 = _20584;
            }
            _20592 = _20591;
        }
        else
        {
            _20592 = _20580;
        }
        if (_20592)
        {
            float2 param_51 = in.m_v_xz.xy;
            float2 param_52;
            float param_53;
            float _20602 = m_roller_height_grad(param_51, param_52, param_53, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_foam_tex, spvDescriptorSet3.m_cascade_foam_1, spvDescriptorSet3.m_cascade_foam_2, spvDescriptorSet3.m_cascade_foam_3, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3);
            float2 m_g = param_52;
            float m_fold = param_53;
            m_world_normal = fast::normalize(m_world_normal - float3(m_g.x, 0.0, m_g.y));
            m_foam = fast::max(m_foam, fast::max(smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_fold), smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, in.m_v_state.z)));
        }
        float m_nl_1 = length(in.m_v_normal_shore.xyz);
        float3 _20628;
        if (m_nl_1 > 0.001000000047497451305389404296875)
        {
            _20628 = in.m_v_normal_shore.xyz / float3(m_nl_1);
        }
        else
        {
            _20628 = float3(0.0, 1.0, 0.0);
        }
        float3 m_smooth_n = _20628;
        m_world_normal = fast::normalize(mix(m_world_normal, m_smooth_n, float3(fast::clamp(m_foam, 0.0, 1.0))));
        float m_foam_soft = m_foam;
        if ((*spvDescriptorSet3.material).m_foam_crisp > 0.0)
        {
            float m_fwf = fast::max(fwidth(m_foam), 0.001000000047497451305389404296875);
            float m_stepped = fast::clamp(((m_foam - 0.300000011920928955078125) / (3.0 * m_fwf)) + 0.5, 0.0, 1.0);
            m_stepped *= fast::min(m_foam + (2.0 * m_fwf), 1.0);
            m_foam = mix(m_foam, fast::max(m_stepped, 0.800000011920928955078125 * m_foam), (*spvDescriptorSet3.material).m_foam_crisp);
        }
        if (m_foam > 0.00999999977648258209228515625)
        {
            float2 m_fw = fwidth(in.m_v_xz.xy);
            float2 param_54 = in.m_v_xz.xy;
            float param_55 = fast::max(m_fw.x, m_fw.y);
            float3 m_bn = m_foam_bubble_normal(param_54, param_55, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT);
            m_world_normal = fast::normalize(m_world_normal + ((float3(m_bn.x, 0.0, m_bn.z) * m_foam) * (*spvDescriptorSet3.material).m_foam_grain_tilt));
        }
        float2 m_rdx = dfdx(in.m_v_xz.xy);
        float2 m_rdy = dfdy(in.m_v_xz.xy);
        float m_fdx = dfdx(m_foam_soft);
        float m_fdy = dfdy(m_foam_soft);
        float m_rdet = (m_rdx.x * m_rdy.y) - (m_rdx.y * m_rdy.x);
        bool _20740 = (*spvDescriptorSet3.material).m_foam_relief > 0.0;
        bool _20747;
        if (_20740)
        {
            _20747 = abs(m_rdet) > 9.9999999600419720025001879548654e-13;
        }
        else
        {
            _20747 = _20740;
        }
        if (_20747)
        {
            float2 m_fg = float2((m_rdy.y * m_fdx) - (m_rdx.y * m_fdy), (m_rdx.x * m_fdy) - (m_rdy.x * m_fdx)) / float2(m_rdet);
            m_fg = fast::clamp((m_fg * 0.02999999932944774627685546875) * (*spvDescriptorSet3.material).m_foam_relief, float2(-1.2000000476837158203125), float2(1.2000000476837158203125));
            m_world_normal = fast::normalize(m_world_normal - float3(m_fg.x, 0.0, m_fg.y));
        }
    }
    bool _20797 = ((*spvDescriptorSet3.material).m_rain_rings != 0u) && ((*spvDescriptorSet3.material).m_rain_possible != 0u);
    bool _20803;
    if (_20797)
    {
        _20803 = in.m_v_state.y < 0.5;
    }
    else
    {
        _20803 = _20797;
    }
    if (_20803)
    {
        float3 param_56 = float3(in.m_v_xz.z, ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_weather_precip_phase])[3u], in.m_v_xz.w);
        float m_rr_rate = m_weather_rainfall_at(param_56, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_weather_rain_map);
        if (m_rr_rate > 0.0)
        {
            float2 m_rr_fw = fwidth(in.m_v_xz.zw);
            float m_rr_fp = fast::max(fast::max(m_rr_fw.x, m_rr_fw.y), 9.9999997473787516355514526367188e-06);
            float2 param_57 = in.m_v_xz.zw;
            float param_58 = (*spvDescriptorSet1.scene_data_block).data.time;
            float param_59 = m_rr_rate;
            float param_60 = m_rr_fp;
            float3 m_rr = m_rain_ripples(param_57, param_58, param_59, param_60) * (1.0 - fast::clamp(m_foam, 0.0, 1.0));
            m_world_normal = fast::normalize(m_world_normal - float3(m_rr.x, 0.0, m_rr.y));
            float param_61 = m_water_roughness;
            float param_62 = m_rr.z;
            m_water_roughness = m_rain_ripple_roughness(param_61, param_62);
        }
    }
    float3 m_n = fast::normalize((read_view_matrix * float4(m_world_normal, 0.0)).xyz);
    float m_ndotl = fast::clamp(dot(m_n, float3(0.300000011920928955078125, 0.85000002384185791015625, 0.4000000059604644775390625)), 0.0, 1.0);
    bool m_shallow_here = m_rest_depth < (((*spvDescriptorSet3.material).m_shore_wave_activity * ((*spvDescriptorSet3.material).m_swash_reach + (*spvDescriptorSet3.material).m_swash_edge_breakup)) + fast::max(0.60000002384185791015625, 4.0 * fast::max((*spvDescriptorSet3.material).m_shore_edge_softness, 0.001000000047497451305389404296875)));
    bool _20903;
    if (m_shallow_here)
    {
        _20903 = in.m_v_state.y <= 0.5;
    }
    else
    {
        _20903 = m_shallow_here;
    }
    bool m_at_edge = _20903;
    float4 _20906;
    if (m_shallow_here)
    {
        float2 param_63 = in.m_v_xz.xy;
        float2 param_64 = m_shore_pattern_uv(param_63, (*spvDescriptorSet3.material));
        _20906 = m_grid_bspline(spvDescriptorSet3.m_swash_tex, param_64, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
    }
    else
    {
        _20906 = float4(0.0);
    }
    float4 m_swash = _20906;
    float _20922;
    if (in.m_v_state.y > 0.5)
    {
        _20922 = 1.0;
    }
    else
    {
        float _20927;
        if (m_at_edge)
        {
            m_ShoreTrain param_65 = m_shore_first;
            float param_66 = m_shore_first.m_th;
            m_ShoreTrain param_67 = m_shore_second;
            float param_68 = m_shore_second.m_th;
            float2 param_69 = in.m_v_xz.xy;
            float param_70 = (*spvDescriptorSet3.material).m_water_time;
            float param_71 = m_rest_depth;
            float param_72 = m_swash.x;
            float param_73 = m_shore_profile(param_65, param_66).x + m_shore_profile(param_67, param_68).x;
            _20927 = m_shore_signal(param_69, param_70, param_71, param_72, param_73, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3);
        }
        else
        {
            _20927 = m_rest_depth;
        }
        _20922 = _20927;
    }
    float m_shore = _20922;
    if (m_at_edge)
    {
        float2 param_74 = in.m_v_xz.xy;
        float param_75 = m_contact_footprint;
        m_foam = fast::max(m_foam, m_shore_foam_at(param_74, param_75, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_wf_table, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_shore_foam_tex) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.60000002384185791015625, m_shore)));
    }
    float m_soft = fast::max((*spvDescriptorSet3.material).m_shore_edge_softness, 0.001000000047497451305389404296875) * mix(0.20000000298023223876953125, 1.0, smoothstep(-0.0500000007450580596923828125, 0.100000001490116119384765625, m_rest_depth));
    float m_edge_rough = mix(fast::max(m_water_roughness, 0.319999992847442626953125), m_water_roughness, smoothstep(m_soft * 0.5, m_soft * 4.0, m_shore));
    if (m_at_edge)
    {
        float m_rim = smoothstep(0.0, m_soft * 0.5, m_shore) * (1.0 - smoothstep(m_soft * 0.60000002384185791015625, m_soft * 2.2000000476837158203125, m_shore));
        float2 param_76 = (in.m_v_xz.xy * 6.0) * (*spvDescriptorSet3.material).m_shore_detail_scale;
        m_rim *= (((*spvDescriptorSet3.material).m_shore_rim_strength * (*spvDescriptorSet3.material).m_shore_wave_activity) * (0.550000011920928955078125 + (0.449999988079071044921875 * m_foam_value_noise(param_76, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT))));
        m_rim *= m_swash.w;
        m_foam = fast::max(m_foam, m_rim * (1.0 - in.m_v_state.y));
    }
    float m_shallow = (1.0 - m_rest_fade) * (*spvDescriptorSet3.material).m_shallow_tint;
    float3 m_base_rgb = mix((*spvDescriptorSet3.material).m_water_color.xyz, (*spvDescriptorSet3.material).m_shallow_color.xyz, float3(m_shallow)) * mix(0.75, 1.14999997615814208984375, m_ndotl);
    float3 m_unlit_rgb = m_base_rgb;
    m_base_rgb *= m_water_raster_body_light((*spvDescriptorSet3.material));
    float m_base_a = mix((*spvDescriptorSet3.material).m_water_color.w, (*spvDescriptorSet3.material).m_shallow_color.w, m_shallow);
    m_base_a *= mix(0.4000000059604644775390625, 1.0, smoothstep(0.0, 0.25, m_shore));
    float3 m_p_w = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float m_mu = fast::max(abs(fast::normalize(m_p_w - inv_view_matrix[3].xyz).y), 0.0500000007450580596923828125);
    float m_sigma = dot((*spvDescriptorSet3.material).m_pathtraced_absorption + (*spvDescriptorSet3.material).m_sediment_absorption, float3(0.3333333432674407958984375));
    float m_bed = fast::max(m_rest_depth, 0.0);
    m_base_a = mix(1.0, m_base_a, exp(((-m_sigma) * m_bed) * (1.0 + (1.0 / m_mu))));
    bool m_clear = false;
    bool _21129 = ((*spvDescriptorSet3.material).m_clear_water != 0u) && m_camera_above;
    bool _21135;
    if (_21129)
    {
        _21135 = in.m_v_state.y < 0.5;
    }
    else
    {
        _21135 = _21129;
    }
    m_clear = _21135;
    if (m_clear)
    {
        float3 m_p_s = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float m_bed_d = m_rest_depth;
        float _21154;
        if (m_bed_d < 999.0)
        {
            _21154 = fast::max((m_bed_d + m_p_s.y) - (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level), 0.0);
        }
        else
        {
            _21154 = -1.0;
        }
        float m_z_bed = _21154;
        float3 param_77 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
        float3 param_78 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
        float param_79 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
        float3 param_80 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
        float3 param_81 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
        float param_82 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
        float2 param_83 = gl_FragCoord.xy;
        float param_84 = (*spvDescriptorSet1.scene_data_block).data.time;
        float _21212 = m_water_jitter(param_83, param_84);
        float3 param_85 = m_p_s;
        float3 param_86 = fast::normalize(m_p_s - inv_view_matrix[3].xyz);
        float3 param_87 = m_world_normal;
        float2 param_88 = screen_uv;
        float param_89 = m_z_bed;
        float3 param_90 = (*spvDescriptorSet3.material).m_pathtraced_absorption + (*spvDescriptorSet3.material).m_sediment_absorption;
        float3 param_91 = m_water_medium_scattering(param_77, param_78, param_79);
        float param_92 = m_water_medium_g(param_80, param_81, param_82);
        float3 param_93 = (*spvDescriptorSet3.material).m_underwater_sun_direction;
        float3 param_94 = (*spvDescriptorSet3.material).m_underwater_sun_irradiance;
        float3 param_95 = float3((*spvDescriptorSet3.material).m_underwater_sky_radiance);
        float param_96 = _21212;
        float4x4 param_97 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float4x4 param_98 = read_view_matrix;
        float4x4 param_99 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
        float4x4 param_100 = inv_view_matrix;
        bool param_101 = false;
        float param_106 = 1.0 / (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
        float3 param_102;
        float3 param_103;
        float param_104;
        float3 param_105;
        float3 _21258 = m_water_clear_through_ex(spvDescriptorSet1.color_buffer, spvDescriptorSet1.depth_buffer, param_85, param_86, param_87, param_88, param_89, param_90, param_91, param_92, param_93, param_94, param_95, param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet1.directional_shadow_atlas, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP);
        float3 m_seen = param_102;
        float3 m_bed_p = param_103;
        float m_sun_share = param_104;
        float3 m_amb = param_105;
        m_base_rgb = _21258;
        if ((*spvDescriptorSet3.material).m_raster_lamp_count > 0)
        {
            float3 param_107 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
            float3 param_108 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
            float param_109 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
            float3 m_st_w = ((*spvDescriptorSet3.material).m_pathtraced_absorption + (*spvDescriptorSet3.material).m_sediment_absorption) + m_water_medium_scattering(param_107, param_108, param_109);
            float m_lvl = read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level;
            float3 param_110 = m_bed_p;
            float param_111 = m_lvl;
            float3 param_112 = m_st_w;
            float3 param_113 = m_amb;
            m_base_rgb += (m_seen * m_water_lamp_bed(param_110, param_111, param_112, param_113, (*spvDescriptorSet3.material)));
            float3 m_t_w = refract(fast::normalize(m_p_s - inv_view_matrix[3].xyz), m_world_normal, 0.750187575817108154296875);
            if (dot(m_t_w, m_t_w) > 9.9999999747524270787835121154785e-07)
            {
                float3 param_114 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
                float3 param_115 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
                float param_116 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
                float3 param_117 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
                float3 param_118 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
                float param_119 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
                float2 param_120 = gl_FragCoord.xy;
                float param_121 = (*spvDescriptorSet1.scene_data_block).data.time;
                float _21348 = m_water_jitter(param_120, param_121);
                float3 param_122 = m_p_s;
                float3 param_123 = m_t_w;
                float param_124 = distance(m_p_s, m_bed_p);
                float param_125 = m_lvl;
                float3 param_126 = m_st_w;
                float3 param_127 = m_water_medium_scattering(param_114, param_115, param_116);
                float param_128 = m_water_medium_g(param_117, param_118, param_119);
                float param_129 = _21348;
                m_base_rgb += m_water_lamp_beams(param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, (*spvDescriptorSet3.material));
            }
        }
        if (((*spvDescriptorSet3.material).m_caustics_on != 0u) && (m_sun_share > 0.0))
        {
            float3 m_r = (*spvDescriptorSet3.material).m_underwater_sun_direction;
            float m_z = fast::max((read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level) - m_bed_p.y, 0.0);
            float3 m_l = (m_bed_p + (m_r * ((*spvDescriptorSet3.material).m_caustics_ref_depth - (m_z / fast::max(-m_r.y, 0.0500000007450580596923828125))))) - (*spvDescriptorSet3.material).m_caustics_origin;
            float2 m_cuv = ((float2(dot(m_l, (*spvDescriptorSet3.material).m_caustics_right), dot(m_l, float3((*spvDescriptorSet3.material).m_caustics_up))) / float2((*spvDescriptorSet3.material).m_caustics_half_extent)) * 0.5) + float2(0.5);
            bool _21427 = all(m_cuv > float2(0.0));
            bool _21433;
            if (_21427)
            {
                _21433 = all(m_cuv < float2(1.0));
            }
            else
            {
                _21433 = _21427;
            }
            if (_21433)
            {
                float2 m_c = spvDescriptorSet3.m_caustics_tex.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, m_cuv).xy;
                float m_e = m_c.x + (1.0 - fast::clamp(m_c.y, 0.0, 1.0));
                float2 m_edge = fast::min(m_cuv, float2(1.0) - m_cuv);
                float m_zr = (*spvDescriptorSet3.material).m_caustics_ref_depth * fast::max(-m_r.y, 0.0500000007450580596923828125);
                m_e = mix(1.0, m_e, smoothstep(0.0, 0.07999999821186065673828125, fast::min(m_edge.x, m_edge.y)) * (1.0 - smoothstep(3.0 * m_zr, 8.0 * m_zr, m_z)));
                float2 m_x_in = abs((m_bed_p.xz - (m_r.xz * (m_z / fast::max(-m_r.y, 0.0500000007450580596923828125)))) - (*spvDescriptorSet3.material).m_caustics_origin.xz);
                m_e = mix(1.0, m_e, 1.0 - smoothstep(0.875 * (*spvDescriptorSet3.material).m_caustics_grid_half, (*spvDescriptorSet3.material).m_caustics_grid_half, fast::max(m_x_in.x, m_x_in.y)));
                float3 param_130 = m_bed_p;
                float m_vis = dot(sun_visibility(param_130, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet1.directional_shadow_atlas, spvDescriptorSet0.shadow_sampler), float3(0.3333333432674407958984375));
                m_base_rgb += (((m_seen * m_sun_share) * m_vis) * (m_e - 1.0));
            }
        }
        m_unlit_rgb = float3(0.0);
        m_base_a = 1.0;
    }
    float m_bubbles = 0.0;
    bool _21534 = (*spvDescriptorSet3.material).m_bubble_strength > 0.0;
    bool _21540;
    if (_21534)
    {
        _21540 = in.m_v_state.y < 0.5;
    }
    else
    {
        _21540 = _21534;
    }
    bool _21551;
    if (_21540)
    {
        _21551 = inv_view_matrix[3].y > (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level);
    }
    else
    {
        _21551 = _21540;
    }
    if (_21551)
    {
        float3 m_p_b = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float2 param_131 = in.m_v_xz.xy;
        float3 param_132 = fast::normalize(m_p_b - inv_view_matrix[3].xyz);
        float3 param_133 = m_world_normal;
        m_bubbles = m_bubbles_under(param_131, param_132, param_133, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_foam_tex, spvDescriptorSet3.m_cascade_foam_1, spvDescriptorSet3.m_cascade_foam_2, spvDescriptorSet3.m_cascade_foam_3) * m_rest_fade;
        float m_bk = fast::clamp(m_bubbles * (*spvDescriptorSet3.material).m_bubble_strength, 0.0, 0.85000002384185791015625);
        m_base_rgb = mix(m_base_rgb, float3((*spvDescriptorSet3.material).m_bubble_color) * m_water_raster_body_light((*spvDescriptorSet3.material)), float3(m_bk));
        m_unlit_rgb = mix(m_unlit_rgb, float3((*spvDescriptorSet3.material).m_bubble_color) * step(9.9999999747524270787835121154785e-07, dot(m_unlit_rgb, float3(1.0))), float3(m_bk));
    }
    albedo_highp = mix(m_base_rgb, (*spvDescriptorSet3.material).m_foam_color.xyz, float3(m_foam));
    float m_water_a = mix(m_base_a, (*spvDescriptorSet3.material).m_foam_color.w, m_foam) * smoothstep(0.0, m_soft, m_shore);
    float2 m_wp = in.m_v_xz.xy * (*spvDescriptorSet3.material).m_shore_detail_scale;
    float m_wet = 0.0;
    if (m_rest_depth < 0.3499999940395355224609375)
    {
        float2 param_134 = m_wp * 1.7000000476837158203125;
        float2 param_135 = (m_wp * 5.30000019073486328125) + float2(7.0);
        float m_wn = (0.60000002384185791015625 * m_foam_value_noise(param_134, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT)) + (0.4000000059604644775390625 * m_foam_value_noise(param_135, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT));
        m_wet = fast::clamp((m_swash.y - (0.3499999940395355224609375 * m_wn)) / 0.64999997615814208984375, 0.0, 1.0);
    }
    m_wet *= ((1.0 - smoothstep(0.0500000007450580596923828125, 0.3499999940395355224609375, m_rest_depth)) * (1.0 - in.m_v_state.y));
    float m_wet_a = (((m_wet * m_wet) * (3.0 - (2.0 * m_wet))) * (*spvDescriptorSet3.material).m_wet_sand_color.w) * (1.0 - m_water_a);
    float m_a0 = m_water_a + m_wet_a;
    float m_inv_a0 = 1.0 / fast::max(m_a0, 9.9999997473787516355514526367188e-05);
    float3 m_open_rgb = ((m_base_rgb * (1.0 - m_foam)) * m_water_a) * m_inv_a0;
    float3 m_open_unlit = ((m_unlit_rgb * (1.0 - m_foam)) * m_water_a) * m_inv_a0;
    float3 m_lit_rgb = ((((*spvDescriptorSet3.material).m_foam_color.xyz * m_foam) * m_water_a) + ((*spvDescriptorSet3.material).m_wet_sand_color.xyz * m_wet_a)) * m_inv_a0;
    float4 m_refl = float4(m_open_rgb, m_a0);
    float3 _21726;
    if (m_water_raster_lit((*spvDescriptorSet3.material)))
    {
        _21726 = m_open_unlit / float3(3.1415927410125732421875);
    }
    else
    {
        _21726 = float3(0.0);
    }
    float3 m_sun_body = _21726;
    float4 m_sun_glint = float4(0.0, 1.0, 0.0, 0.0);
    float m_sun_a2 = 1.0;
    if (m_camera_above)
    {
        float m_mirror = smoothstep(0.0, m_soft, m_shore) * (1.0 - m_foam);
        float3 param_136 = m_open_rgb;
        float param_137 = m_a0;
        float3 param_138 = m_world_normal;
        float3 param_139 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float3 param_140 = inv_view_matrix[3].xyz;
        float param_141 = m_mirror;
        float param_142 = m_edge_rough;
        float3 param_143 = m_open_unlit;
        float3 param_144;
        float4 param_145;
        float param_146;
        float3 param_147;
        float param_148;
        float4 _21778 = m_water_raster_reflect_ex(param_136, param_137, param_138, param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_raster_sky_panorama);
        m_sun_body = param_144;
        m_sun_glint = param_145;
        m_sun_a2 = param_146;
        float3 m_sky_part = param_147;
        float m_sky_f = param_148;
        m_refl = _21778;
        if ((*spvDescriptorSet3.material).m_screen_reflections != 0u)
        {
            if ((*spvDescriptorSet3.material).m_raster_reflections != 0u)
            {
                float2 param_149 = gl_FragCoord.xy;
                float param_150 = (*spvDescriptorSet1.scene_data_block).data.time;
                float _21801 = m_water_jitter(param_149, param_150);
                float4 param_151 = m_refl;
                float3 param_152 = m_sky_part;
                float param_153 = m_sky_f;
                float3 param_154 = m_n;
                float3 param_155 = vertex0;
                float param_156 = _21801;
                float param_157 = 4000.0;
                float4x4 param_158 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
                float4x4 param_159 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
                float param_160 = 1.0 / (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
                m_refl = m_water_screen_over_sky(spvDescriptorSet1.color_buffer, spvDescriptorSet1.depth_buffer, param_151, param_152, param_153, param_154, param_155, param_156, param_157, param_158, param_159, param_160, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP);
            }
            else
            {
                float2 param_161 = gl_FragCoord.xy;
                float param_162 = (*spvDescriptorSet1.scene_data_block).data.time;
                float _21833 = m_water_jitter(param_161, param_162);
                float4 param_163 = m_refl;
                float3 param_164 = m_n;
                float3 param_165 = vertex0;
                float2 param_166 = screen_uv;
                float param_167 = m_mirror;
                float param_168 = _21833;
                float4x4 param_169 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
                float4x4 param_170 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
                float param_171 = 1.0 / (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
                m_refl = m_water_screen_reflect(spvDescriptorSet1.color_buffer, spvDescriptorSet1.depth_buffer, param_163, param_164, param_165, param_166, param_167, param_168, param_169, param_170, param_171, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP);
            }
        }
    }
    frag_to_light.m_wr_sun_body = m_sun_body;
    frag_to_light.m_v_wave_through = 1.0;
    bool _21866 = ((*spvDescriptorSet3.material).m_wave_shadows != 0u) && ((*spvDescriptorSet3.material).m_raster_reflections != 0u);
    bool _21872;
    if (_21866)
    {
        _21872 = in.m_v_state.y < 0.5;
    }
    else
    {
        _21872 = _21866;
    }
    if (_21872)
    {
        float3 m_to_sun = -fast::normalize((*spvDescriptorSet3.material).m_raster_sun_travel);
        float3 m_to_eye = fast::normalize(inv_view_matrix[3].xyz - (inv_view_matrix * float4(vertex0, 1.0)).xyz);
        float m_nh = dot(m_sun_glint.xyz, fast::normalize(m_to_sun + m_to_eye));
        bool _21905 = m_sun_glint.w > 0.0;
        bool _21913;
        if (_21905)
        {
            _21913 = dot(m_sun_glint.xyz, m_to_sun) > 0.0;
        }
        else
        {
            _21913 = _21905;
        }
        bool _21916 = _21913 && (m_nh > 0.0);
        bool _21930;
        if (_21916)
        {
            _21930 = (1.0 - (m_nh * m_nh)) < (((7.0 * m_sun_a2) * m_nh) * m_nh);
        }
        else
        {
            _21930 = _21916;
        }
        bool m_glitters = _21930;
        bool _21938 = ((m_foam * m_water_a) + m_wet_a) > 0.0040000001899898052215576171875;
        bool _21945;
        if (!_21938)
        {
            _21945 = dot(m_sun_body, float3(1.0)) > 9.9999997473787516355514526367188e-05;
        }
        else
        {
            _21945 = _21938;
        }
        bool m_lit = _21945;
        bool _21948 = m_to_sun.y > 0.00999999977648258209228515625;
        bool _21954;
        if (_21948)
        {
            _21954 = m_glitters || m_lit;
        }
        else
        {
            _21954 = _21948;
        }
        if (_21954)
        {
            float3 m_p0 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
            float m_base_y = read_model_matrix[3].y;
            float m_reach = fast::min(2.5 / m_to_sun.y, 25.0);
            float m_inside = 0.0;
            float2 param_172 = m_p0.xz;
            bool _21982 = m_in_wake(param_172, (*spvDescriptorSet3.material));
            bool _21995;
            if (!_21982)
            {
                float2 param_173 = m_p0.xz + (m_to_sun.xz * m_reach);
                _21995 = m_in_wake(param_173, (*spvDescriptorSet3.material));
            }
            else
            {
                _21995 = _21982;
            }
            float _21996;
            if (_21995)
            {
                _21996 = (*spvDescriptorSet3.material).m_wake_top;
            }
            else
            {
                _21996 = 0.0;
            }
            float m_top = (*spvDescriptorSet3.material).m_surface_top + _21996;
            if ((*spvDescriptorSet3.material).m_shore_waves_enabled != 0u)
            {
                float2 m_at_a = (((m_p0.xz + ((m_to_sun.xz * m_reach) * 0.25)) - (*spvDescriptorSet3.material).m_grid_center) / (*spvDescriptorSet3.material).m_ripple_domain_size) + float2(0.5);
                float2 m_at_b = (((m_p0.xz + ((m_to_sun.xz * m_reach) * 0.75)) - (*spvDescriptorSet3.material).m_grid_center) / (*spvDescriptorSet3.material).m_ripple_domain_size) + float2(0.5);
                m_top += fast::max(spvDescriptorSet3.m_shore_wave_tex_c.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, fast::clamp(m_at_a, float2(0.0), float2(1.0))).w, spvDescriptorSet3.m_shore_wave_tex_c.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, fast::clamp(m_at_b, float2(0.0), float2(1.0))).w);
            }
            m_top = m_base_y + fast::max(m_top, (m_p0.y - m_base_y) + 0.20000000298023223876953125);
            for (int m_i = 0; m_i < 6; m_i++)
            {
                float m_u0 = float(m_i) / 6.0;
                float m_u1 = float(m_i + 1) / 6.0;
                float m_dt = m_reach * ((m_u1 * m_u1) - (m_u0 * m_u0));
                float m_um = (m_u0 + m_u1) * 0.5;
                float3 m_q = m_p0 + (m_to_sun * (((m_reach * m_um) * m_um) + 0.0500000007450580596923828125));
                if (m_q.y >= m_top)
                {
                    break;
                }
                float2 param_174 = m_q.xz;
                float2 param_175 = m_p0.xz - in.m_v_xz.xy;
                float param_176 = m_rest_fade;
                bool param_177 = m_shore_here;
                m_ShoreTrain param_178 = m_shore_first;
                m_ShoreTrain param_179 = m_shore_second;
                float m_h = m_base_y + m_wave_height_near(param_174, param_175, param_176, param_177, param_178, param_179, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_wake_height_0, spvDescriptorSet3.m_wake_height_1, spvDescriptorSet3.m_wake_height_2, spvDescriptorSet3.m_wake_height_3, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3, spvDescriptorSet3.m_shore_wave_tex_a, spvDescriptorSet3.m_ripple_height_tex);
                m_inside += (fast::clamp((m_h - m_q.y) / fast::max(m_to_sun.y * m_dt, 0.001000000047497451305389404296875), 0.0, 1.0) * m_dt);
            }
            float m_sig = dot(m_uw_sigma_t((*spvDescriptorSet3.material)), float3(0.3333333432674407958984375));
            frag_to_light.m_v_wave_through = exp((-m_sig) * m_inside);
            m_sun_glint.w *= exp((-6.0) * m_inside);
        }
    }
    frag_to_light.m_wr_sun_glint = m_sun_glint;
    frag_to_light.m_wr_sun_a2 = m_sun_a2;
    float3 param_180 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
    float3 param_181 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
    float param_182 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
    float3 m_albedo = fast::max(m_water_medium_scattering(param_180, param_181, param_182), float3(0.0)) / fast::max(m_uw_sigma_t((*spvDescriptorSet3.material)), float3(9.9999997473787516355514526367188e-05));
    float m_above = smoothstep(1.5, 2.5, in.m_v_state.w / fast::max((*spvDescriptorSet3.material).m_crest_sigma, 0.0199999995529651641845703125));
    m_above = fast::max(m_above, smoothstep(0.3499999940395355224609375, 1.0, in.m_v_normal_shore.w));
    frag_to_light.m_wr_crest = ((((((m_albedo * ((*spvDescriptorSet3.material).m_crest_glow * 2.0)) * m_above) * (1.0 - m_foam)) * m_water_a) * m_inv_a0) * smoothstep(0.0, m_soft, m_shore)) * (1.0 - in.m_v_state.y);
    float _22236;
    if (m_a0 < 0.99989998340606689453125)
    {
        _22236 = fast::clamp((1.0 - m_refl.w) / (1.0 - m_a0), 0.0, 1.0);
    }
    else
    {
        _22236 = 1.0;
    }
    float m_through = _22236;
    float m_lit_w = fast::clamp(((m_foam * m_water_a) + m_wet_a) * m_inv_a0, 0.0, 1.0);
    normal_highp = m_n;
    emission_highp = m_refl.xyz;
    albedo_highp = ((m_lit_rgb * m_a0) * m_through) / float3(fast::max(m_refl.w, 9.9999997473787516355514526367188e-05));
    roughness_highp = 0.85000002384185791015625;
    specular_highp = 0.25 * m_lit_w;
    metallic_highp = 0.0;
    alpha_highp = m_refl.w * (1.0 - m_clip_w);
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
    bool _22362 = !sc_disable_fog(draw_call);
    bool _22369;
    if (_22362)
    {
        _22369 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _22369 = _22362;
    }
    if (_22369)
    {
        float3 param_183 = vertex0;
        fog = fog_process(param_183, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog(draw_call))
    {
        float2 fog_uv = screen_uv;
        float2 param_184 = fog_uv;
        float param_185 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_184, param_185, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(float3(fog.xyz) * float(fog.w), 1.0 - float(fog.w));
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _22425 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _22425.x;
            res.y = _22425.y;
            res.z = _22425.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _22446 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _22446.x;
            res.y = _22446.y;
            res.z = _22446.z;
        }
        float opacity = 1.0 - res.w;
        float3 _22459;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _22459 = res.xyz / float3(opacity);
        }
        else
        {
            _22459 = float3(0.0);
        }
        fog = half4(half3(_22459), half(opacity));
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_186 = 8u;
    uint decal_count = sc_decals(param_186, draw_call);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _22503;
    float _22560;
    float _22574;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _22503 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _22503 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _22503;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _22545 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _22552;
        if (!_22545)
        {
            _22552 = any(uv_local > float3(1.0));
        }
        else
        {
            _22552 = _22545;
        }
        if (_22552)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _22560 = uv_local.y;
        }
        else
        {
            _22560 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _22574 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _22574 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _22560, _22574);
        if ((*spvDescriptorSet0.decals).data[decal_index].normal_fade > 0.0)
        {
            fade *= smoothstep((*spvDescriptorSet0.decals).data[decal_index].normal_fade, 1.0, (dot(float3(geo_normal), float3((*spvDescriptorSet0.decals).data[decal_index].normal)) * 0.5) + 0.5);
        }
        float2 ddx = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex_ddx, 0.0)).xz;
        float2 ddy = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex_ddy, 0.0)).xz;
        if (any((*spvDescriptorSet0.decals).data[decal_index].albedo_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps(draw_call))
            {
                decal_albedo = spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw));
            }
            else
            {
                decal_albedo = spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.xy), level(0.0));
            }
            decal_albedo *= (*spvDescriptorSet0.decals).data[decal_index].modulate;
            decal_albedo.w *= fade;
            albedo = half3(mix(float3(albedo), decal_albedo.xyz, float3(decal_albedo.w * (*spvDescriptorSet0.decals).data[decal_index].albedo_mix)));
            if (any((*spvDescriptorSet0.decals).data[decal_index].normal_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps(draw_call))
                {
                    decal_normal = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].normal_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw)).xyz;
                }
                else
                {
                    decal_normal = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].normal_rect.xy), level(0.0)).xyz;
                }
                float3 _22767 = decal_normal;
                float2 _22772 = (_22767.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _22772.x;
                decal_normal.y = _22772.y;
                decal_normal.z = sqrt(fast::max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
                decal_normal = ((*spvDescriptorSet0.decals).data[decal_index].normal_xform * decal_normal.xzy).xyz;
                normal = half3(fast::normalize(mix(float3(normal), decal_normal, float3(decal_albedo.w))));
            }
            if (any((*spvDescriptorSet0.decals).data[decal_index].orm_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps(draw_call))
                {
                    decal_orm = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].orm_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw)).xyz;
                }
                else
                {
                    decal_orm = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].orm_rect.xy), level(0.0)).xyz;
                }
                ao = half(mix(float(ao), decal_orm.x, decal_albedo.w));
                roughness = half(mix(float(roughness), decal_orm.y, decal_albedo.w));
                metallic = half(mix(float(metallic), decal_orm.z, decal_albedo.w));
            }
        }
        if (any((*spvDescriptorSet0.decals).data[decal_index].emission_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps(draw_call))
            {
                emission += half3((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
            else
            {
                emission += half3((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), level(0.0)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
        }
    }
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
    half3 indirect_normal = normal;
    float _23018;
    if (false)
    {
        _23018 = 1.0;
    }
    else
    {
        float3 param_187 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
        float3 param_188 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
        _23018 = cloud_sky_light(param_187, param_188, draw_call, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
    }
    float sky_light_clouds = _23018;
    bool _23061;
    if (true)
    {
        _23061 = sc_scene_use_reflection_cubemap(draw_call);
    }
    else
    {
        _23061 = true;
    }
    if (_23061)
    {
        half3 ref_vec = reflect(-view, indirect_normal);
        ref_vec = mix(ref_vec, indirect_normal, half3(roughness * roughness));
        half horizon = min(half(1.0) + dot(ref_vec, indirect_normal), half(1.0));
        ref_vec = half3((*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(ref_vec));
        float lod = float(sqrt(roughness)) * 7.0;
        float3 param_189 = float3(ref_vec);
        float2 param_190 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_189, param_190);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = half3(fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
        indirect_specular_light *= (horizon * horizon);
    }
    bool _23137;
    if (true)
    {
        _23137 = ((*spvDescriptorSet1.scene_data_block).data.flags & 1u) != 0u;
    }
    else
    {
        _23137 = true;
    }
    if (_23137)
    {
        ambient_light = half3((*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.xyz);
        if (sc_scene_use_ambient_cubemap(draw_call))
        {
            float3 ambient_dir = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(indirect_normal);
            float roughness_lod = 7.0;
            float3 param_191 = ambient_dir;
            float2 param_192 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
            float2 ambient_uv = vec3_to_oct_with_border(param_191, param_192);
            float3 octmap_ambient = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ambient_uv, level(roughness_lod)).xyz;
            half3 sky_ambient = half3(fast::min(octmap_ambient * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
            ambient_light = mix(ambient_light, sky_ambient, half3(half((*spvDescriptorSet1.scene_data_block).data.ambient_color_sky_mix)));
        }
    }
    if (sc_use_sdfgi(draw_call))
    {
        float3 cam_pos = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * vertex0;
        float3 cam_normal = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * float3(indirect_normal);
        float3 cam_reflection = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * reflect(-float3(view), float3(indirect_normal));
        cam_pos.y *= (*spvDescriptorSet0.sdfgi).y_mult;
        cam_normal.y *= (*spvDescriptorSet0.sdfgi).y_mult;
        cam_normal = fast::normalize(cam_normal);
        cam_reflection.y *= (*spvDescriptorSet0.sdfgi).y_mult;
        cam_reflection = fast::normalize(cam_reflection);
        uint cascade = 4294967295u;
        float3 cascade_pos;
        for (uint i_1 = 0u; i_1 < (*spvDescriptorSet0.sdfgi).max_cascades; i_1++)
        {
            cascade_pos = (cam_pos - float3((*spvDescriptorSet0.sdfgi).cascades[i_1].position)) * (*spvDescriptorSet0.sdfgi).cascades[i_1].to_probe;
            bool _23282 = any(cascade_pos < float3(0.0));
            bool _23291;
            if (!_23282)
            {
                _23291 = any(cascade_pos >= float3((*spvDescriptorSet0.sdfgi).cascade_probe_size));
            }
            else
            {
                _23291 = _23282;
            }
            if (_23291)
            {
                continue;
            }
            cascade = i_1;
            break;
        }
        if (cascade < 8u)
        {
            bool use_specular = true;
            uint param_193 = cascade;
            float3 param_194 = cascade_pos;
            float3 param_195 = cam_pos;
            float3 param_196 = cam_normal;
            float3 param_197 = cam_reflection;
            bool param_198 = use_specular;
            float param_199 = float(roughness);
            float3 param_200;
            float3 param_201;
            float param_202;
            sdfgi_process(param_193, param_194, param_195, param_196, param_197, param_198, param_199, param_200, param_201, param_202, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
            float3 diffuse = param_200;
            float3 specular_1 = param_201;
            float blend = param_202;
            diffuse *= (*spvDescriptorSet0.sdfgi).energy;
            specular_1 *= (*spvDescriptorSet0.sdfgi).energy;
            if (blend > 0.0)
            {
                if (cascade == ((*spvDescriptorSet0.sdfgi).max_cascades - 1u))
                {
                    diffuse = mix(diffuse, float3(ambient_light), float3(blend));
                    specular_1 = mix(specular_1, float3(indirect_specular_light), float3(blend));
                }
                else
                {
                    cascade_pos = (cam_pos - float3((*spvDescriptorSet0.sdfgi).cascades[cascade + 1u].position)) * (*spvDescriptorSet0.sdfgi).cascades[cascade + 1u].to_probe;
                    uint param_203 = cascade + 1u;
                    float3 param_204 = cascade_pos;
                    float3 param_205 = cam_pos;
                    float3 param_206 = cam_normal;
                    float3 param_207 = cam_reflection;
                    bool param_208 = use_specular;
                    float param_209 = float(roughness);
                    float3 param_210;
                    float3 param_211;
                    float param_212;
                    sdfgi_process(param_203, param_204, param_205, param_206, param_207, param_208, param_209, param_210, param_211, param_212, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
                    float3 diffuse2 = param_210;
                    float3 specular2 = param_211;
                    float blend2 = param_212;
                    diffuse = mix(diffuse, diffuse2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                    specular_1 = mix(specular_1, specular2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                }
            }
            ambient_light = half3(diffuse);
            indirect_specular_light = half3(specular_1);
        }
    }
    if (sc_use_ssao(draw_call))
    {
        float2 param_213 = screen_uv;
        half ssao = half(spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_213, (*spvDescriptorSet1.scene_data_block))).x);
        ao = min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, max(ao_light_affect, half((*spvDescriptorSet1.scene_data_block).data.ssao_light_affect)), half((*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect));
    }
    uint param_214 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_214, draw_call);
    if (reflection_probe_count > 0u)
    {
        half4 reflection_accum = half4(half(0.0));
        half4 ambient_accum = half4(half(0.0));
        half3 bent_normal = normal;
        half3 ref_vec_1 = normalize(reflect(-view, bent_normal));
        ref_vec_1 = mix(ref_vec_1, bent_normal, half3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _23491;
        for (uint i_2 = 0u; i_2 < reflection_probe_count; i_2++)
        {
            if (i_2 > 3u)
            {
                _23491 = (reflection_indices.y >> ((i_2 - 4u) * 8u)) & 255u;
            }
            else
            {
                _23491 = (reflection_indices.x >> (i_2 * 8u)) & 255u;
            }
            uint reflection_index = _23491;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _23516 = reflection_accum.w >= half(1.0);
            bool _23522;
            if (_23516)
            {
                _23522 = ambient_accum.w >= half(1.0);
            }
            else
            {
                _23522 = _23516;
            }
            if (_23522)
            {
                break;
            }
            uint param_215 = reflection_index;
            float3 param_216 = vertex0;
            half3 param_217 = ref_vec_1;
            half3 param_218 = normal;
            half param_219 = roughness;
            half3 param_220 = ambient_light;
            half4 param_221 = ambient_accum;
            half4 param_222 = reflection_accum;
            reflection_process(param_215, param_216, param_217, param_218, param_219, param_220, param_221, param_222, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            ambient_accum = param_221;
            reflection_accum = param_222;
        }
        if (ambient_accum.w < half(1.0))
        {
            half _23554 = ambient_accum.w;
            half4 _23557 = ambient_accum;
            half3 _23559 = (ambient_light * (half(1.0) - _23554)) + _23557.xyz;
            ambient_accum.x = _23559.x;
            ambient_accum.y = _23559.y;
            ambient_accum.z = _23559.z;
        }
        if (reflection_accum.w < half(1.0))
        {
            half _23573 = reflection_accum.w;
            half4 _23576 = reflection_accum;
            half3 _23578 = (indirect_specular_light * (half(1.0) - _23573)) + _23576.xyz;
            reflection_accum.x = _23578.x;
            reflection_accum.y = _23578.y;
            reflection_accum.z = _23578.z;
        }
        if (reflection_accum.w > half(0.0))
        {
            indirect_specular_light = reflection_accum.xyz;
        }
        if (ambient_accum.w > half(0.0))
        {
            ambient_light = ambient_accum.xyz;
        }
    }
    ambient_light *= ao;
    half specular_occlusion = (((ambient_light.x * half(0.2998046875)) + (ambient_light.y * half(0.58984375))) + (ambient_light.z * half(0.1099853515625))) * half(2.0);
    specular_occlusion = min(specular_occlusion * half(4.0), half(1.0));
    half reflective_f = (half(1.0) - roughness) * metallic;
    specular_occlusion = max(min((reflective_f * specular_occlusion) * half(10.0), half(1.0)), specular_occlusion);
    indirect_specular_light *= specular_occlusion;
    ambient_light *= albedo;
    ao = mix(half(1.0), ao, ao_light_affect);
    half param_223 = metallic;
    half param_224 = specular;
    half3 param_225 = albedo;
    half3 f0 = F0(param_223, param_224, param_225);
    if (true)
    {
        half4 r = (half4(half(-1.0), half(-0.027496337890625), half(-0.57177734375), half(0.0219879150390625)) * roughness) + half4(half(1.0), half(0.04248046875), half(1.0390625), half(-0.03997802734375));
        half ndotv = clamp(dot(normal, view), half(0.0), half(1.0));
        half a004 = (min(r.x * r.x, exp2(half(-9.2734375) * ndotv)) * r.x) + r.y;
        half2 env = (half2(half(-1.0390625), half(1.0390625)) * a004) + r.zw;
        energy_compensation = half3(half(1.0)) + (f0 * ((half(1.0) / (env.x + env.y)) - half(1.0)));
        indirect_specular_light *= (energy_compensation * ((f0 * env.x) + half3(env.y * clamp(half(50.0) * f0.y, metallic, half(1.0)))));
    }
    uint param_226 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_226, draw_call);
    if (directional_lights_count > 0u)
    {
        half shadowmask = half(1.0);
        float4 pssm_coord;
        float blur_factor;
        half pssm_blend;
        float blur_factor2;
        spvUnsafeArray<half, 8> shadows;
        for (uint i_3 = 0u; i_3 < directional_lights_count; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _23761 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _23770;
            if (_23761)
            {
                _23770 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _23770 = _23761;
            }
            if (_23770)
            {
                continue;
            }
            half shadow = half(1.0);
            if ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity > 0.001000000047497451305389404296875)
            {
                float depth_z = -vertex0.z;
                half3 light_dir = half3(float3((*spvDescriptorSet0.directional_lights).data[i_3].direction));
                half3 base_normal_bias = geo_normal * (half(1.0) - max(half(0.0), dot(light_dir, -geo_normal)));
                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                {
                    float4 v = float4(vertex0, 1.0);
                    half3 normal_bias = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.x);
                    normal_bias -= (light_dir * dot(light_dir, normal_bias));
                    normal_bias += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.x + directional_shadow_offset));
                    float4 _23838 = v;
                    float3 _23840 = _23838.xyz + float3(normal_bias);
                    v.x = _23840.x;
                    v.y = _23840.y;
                    v.z = _23840.z;
                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix1 * v;
                    blur_factor = 1.0;
                }
                else
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y)
                    {
                        float4 v_1 = float4(vertex0, 1.0);
                        half3 normal_bias_1 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y);
                        normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                        normal_bias_1 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _23894 = v_1;
                        float3 _23896 = _23894.xyz + float3(normal_bias_1);
                        v_1.x = _23896.x;
                        v_1.y = _23896.y;
                        v_1.z = _23896.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix2 * v_1;
                        blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z)
                        {
                            float4 v_2 = float4(vertex0, 1.0);
                            half3 normal_bias_2 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.z);
                            normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                            normal_bias_2 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.z + directional_shadow_offset));
                            float4 _23955 = v_2;
                            float3 _23957 = _23955.xyz + float3(normal_bias_2);
                            v_2.x = _23957.x;
                            v_2.y = _23957.y;
                            v_2.z = _23957.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_2;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            float4 v_3 = float4(vertex0, 1.0);
                            half3 normal_bias_3 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w);
                            normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                            normal_bias_3 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                            float4 _24009 = v_3;
                            float3 _24011 = _24009.xyz + float3(normal_bias_3);
                            v_3.x = _24011.x;
                            v_3.y = _24011.y;
                            v_3.z = _24011.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_3;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                        }
                    }
                }
                pssm_coord /= float4(pssm_coord.w);
                uint param_227 = i_3;
                bool blend_split = sc_directional_light_blend_split(param_227, draw_call);
                float blend_split_weight = float(blend_split);
                float2 param_228 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                float4 param_229 = pssm_coord;
                float param_230 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_228, param_229, param_230, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                if (blend_split)
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                    {
                        float4 v_4 = float4(vertex0, 1.0);
                        half3 normal_bias_4 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y);
                        normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                        normal_bias_4 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _24104 = v_4;
                        float3 _24106 = _24104.xyz + float3(normal_bias_4);
                        v_4.x = _24106.x;
                        v_4.y = _24106.y;
                        v_4.z = _24106.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix2 * v_4;
                        pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x, depth_z));
                        blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y)
                        {
                            float4 v_5 = float4(vertex0, 1.0);
                            half3 normal_bias_5 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.z);
                            normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                            normal_bias_5 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.z + directional_shadow_offset));
                            float4 _24181 = v_5;
                            float3 _24183 = _24181.xyz + float3(normal_bias_5);
                            v_5.x = _24183.x;
                            v_5.y = _24183.y;
                            v_5.z = _24183.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_5;
                            pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y, depth_z));
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z)
                            {
                                float4 v_6 = float4(vertex0, 1.0);
                                half3 normal_bias_6 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w);
                                normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                normal_bias_6 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                                float4 _24256 = v_6;
                                float3 _24258 = _24256.xyz + float3(normal_bias_6);
                                v_6.x = _24258.x;
                                v_6.y = _24258.y;
                                v_6.z = _24258.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_6;
                                pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z, depth_z));
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                            }
                            else
                            {
                                pssm_blend = half(0.0);
                                blur_factor2 = 1.0;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    float2 param_231 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                    float4 param_232 = pssm_coord;
                    float param_233 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    half shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_231, param_232, param_233, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    shadow = mix(shadow, shadow2, pssm_blend);
                }
                shadow = mix(shadow, half(1.0), half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].fade_from, (*spvDescriptorSet0.directional_lights).data[i_3].fade_to, vertex0.z)));
            }
            if (i_3 == 0u)
            {
                shadow *= half(sun_shadow);
                if (sc_use_screen_space_shadows(draw_call))
                {
                    half contact_shadow = half(spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x);
                    shadow *= contact_shadow;
                }
            }
            shadows[i_3] = shadow;
        }
        uint param_234 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_234, draw_call);
        float _24426;
        for (uint i_4 = 0u; i_4 < directional_lights_count_1; i_4++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_4].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _24398 = (*spvDescriptorSet0.directional_lights).data[i_4].bake_mode == 1u;
            bool _24407;
            if (_24398)
            {
                _24407 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _24407 = _24398;
            }
            if (_24407)
            {
                continue;
            }
            half shadow_1 = half(1.0);
            shadow_1 = mix(half(1.0), shadows[i_4], half((*spvDescriptorSet0.directional_lights).data[i_4].shadow_opacity));
            half param_235 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows(draw_call))
            {
                _24426 = (*spvDescriptorSet0.directional_lights).data[i_4].size;
            }
            else
            {
                _24426 = 0.0;
            }
            float size_A = _24426;
            uint param_236 = i_4;
            float3 param_237 = vertex0;
            uint param_238 = i_4;
            float3 param_239 = vertex0;
            uint param_240 = i_4;
            float3 param_241 = vertex0;
            half3 param_242 = normal;
            half3 param_243 = half3(float3((*spvDescriptorSet0.directional_lights).data[i_4].direction));
            half3 param_244 = view;
            half param_245 = min(half(size_A), half(65504.0));
            half3 param_246 = half3((((float3((*spvDescriptorSet0.directional_lights).data[i_4].color) * (*spvDescriptorSet0.directional_lights).data[i_4].energy) * tint) * directional_cloud_projector(param_236, param_237, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_238, param_239, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_240, param_241, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b)));
            bool param_247 = true;
            half param_248 = shadow_1;
            half3 param_249 = f0;
            half param_250 = roughness;
            half param_251 = metallic;
            half param_252 = half((*spvDescriptorSet0.directional_lights).data[i_4].specular);
            half3 param_253 = albedo;
            half param_254 = alpha;
            float2 param_255 = screen_uv;
            half3 param_256 = energy_compensation;
            half3 param_257 = diffuse_light;
            half3 param_258 = direct_specular_light;
            light_compute(param_242, param_243, param_244, param_245, param_246, param_247, param_248, param_249, param_250, param_251, param_252, param_253, param_254, param_255, param_256, param_257, param_258, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet1.instances), frag_to_light);
            alpha = param_254;
            diffuse_light = param_257;
            direct_specular_light = param_258;
        }
    }
    uint param_259 = 8u;
    uint omni_light_count = sc_omni_lights(param_259, draw_call);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _24529;
    for (uint i_5 = 0u; i_5 < omni_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _24529 = (omni_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _24529 = (omni_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index = _24529;
        if ((i_5 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_260 = light_index;
        float3 param_261 = vertex0;
        half3 param_262 = view;
        half3 param_263 = normal;
        float3 param_264 = vertex_ddx;
        float3 param_265 = vertex_ddy;
        half3 param_266 = f0;
        half param_267 = roughness;
        half param_268 = metallic;
        float param_269 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_270 = albedo;
        half param_271 = alpha;
        float2 param_272 = screen_uv;
        half3 param_273 = energy_compensation;
        half3 param_274 = diffuse_light;
        half3 param_275 = direct_specular_light;
        light_process_omni(param_260, param_261, param_262, param_263, param_264, param_265, param_266, param_267, param_268, param_269, param_270, param_271, param_272, param_273, param_274, param_275, positional_shadow_offset, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet1.instances), frag_to_light, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_271;
        diffuse_light = param_274;
        direct_specular_light = param_275;
    }
    uint param_276 = 8u;
    uint spot_light_count = sc_spot_lights(param_276, draw_call);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _24614;
    for (uint i_6 = 0u; i_6 < spot_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _24614 = (spot_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _24614 = (spot_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_1 = _24614;
        if ((i_6 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_277 = light_index_1;
        float3 param_278 = vertex0;
        half3 param_279 = view;
        half3 param_280 = normal;
        float3 param_281 = vertex_ddx;
        float3 param_282 = vertex_ddy;
        half3 param_283 = f0;
        half param_284 = roughness;
        half param_285 = metallic;
        float param_286 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_287 = albedo;
        half param_288 = alpha;
        float2 param_289 = screen_uv;
        half3 param_290 = energy_compensation;
        half3 param_291 = diffuse_light;
        half3 param_292 = direct_specular_light;
        light_process_spot(param_277, param_278, param_279, param_280, param_281, param_282, param_283, param_284, param_285, param_286, param_287, param_288, param_289, param_290, param_291, param_292, positional_shadow_offset, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet1.instances), frag_to_light, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_288;
        diffuse_light = param_291;
        direct_specular_light = param_292;
    }
    uint param_293 = 8u;
    uint area_light_count = sc_area_lights(param_293, draw_call);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _24699;
    for (uint i_7 = 0u; i_7 < area_light_count; i_7++)
    {
        if (i_7 > 3u)
        {
            _24699 = (area_indices.y >> ((i_7 - 4u) * 8u)) & 255u;
        }
        else
        {
            _24699 = (area_indices.x >> (i_7 * 8u)) & 255u;
        }
        uint light_index_2 = _24699;
        if ((i_7 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_294 = light_index_2;
        float3 param_295 = vertex0;
        half3 param_296 = view;
        half3 param_297 = normal;
        float3 param_298 = vertex_ddx;
        float3 param_299 = vertex_ddy;
        half3 param_300 = f0;
        half param_301 = roughness;
        half param_302 = metallic;
        float param_303 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_304 = albedo;
        half param_305 = alpha;
        float2 param_306 = screen_uv;
        half3 param_307 = energy_compensation;
        half3 param_308 = diffuse_light;
        half3 param_309 = direct_specular_light;
        light_process_area(param_294, param_295, param_296, param_297, param_298, param_299, param_300, param_301, param_302, param_303, param_304, param_305, param_306, param_307, param_308, param_309, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_305;
        diffuse_light = param_308;
        direct_specular_light = param_309;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (half(1.0) - metallic);
    ambient_light *= (half(1.0) - metallic);
    half4 out_color = half4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    half4 _24796 = out_color;
    half3 _24803 = mix(_24796.xyz, fog.xyz, half3(fog.w));
    out_color.x = _24803.x;
    out_color.y = _24803.y;
    out_color.z = _24803.z;
    half4 _24810 = out_color;
    half3 _24814 = _24810.xyz / half3(sc_luminance_multiplier(draw_call));
    out_color.x = _24814.x;
    out_color.y = _24814.y;
    out_color.z = _24814.z;
    out.frag_color = float4(out_color);
    if (sc_float_color_dither(draw_call))
    {
        float2 param_310 = gl_FragCoord.xy;
        float3 param_311 = out.frag_color.xyz;
        float3 param_312 = float_color_dither_noise(param_310);
        float3 _24836 = float_color_dither(param_311, param_312);
        out.frag_color.x = _24836.x;
        out.frag_color.y = _24836.y;
        out.frag_color.z = _24836.z;
    }
    else
    {
        if (sc_use_material_debanding(draw_call))
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _24863 = out.frag_color;
            float3 _24865 = _24863.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _24865.x;
            out.frag_color.y = _24865.y;
            out.frag_color.z = _24865.z;
        }
    }
    return out;
}

