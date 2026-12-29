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

struct _14905
{
    float m_v_wave_through;
    float3 m_wr_crest;
    float m_wr_sun_a2;
    float3 m_wr_sun_body;
    float4 m_wr_sun_glint;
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
    float4 albedo_output_buffer [[color(0)]];
    float4 normal_output_buffer [[color(1)]];
    float4 orm_output_buffer [[color(2)]];
    float4 emission_output_buffer [[color(3)]];
    float4 depth_output_buffer [[color(4)]];
    float gl_FragDepth [[depth(less)]];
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
    bool _10551 = any(m_p < material.m_water_clip_bounds.xy);
    bool _10561;
    if (!_10551)
    {
        _10561 = any(m_p > material.m_water_clip_bounds.zw);
    }
    else
    {
        _10561 = _10551;
    }
    if (_10561)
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
    float _2407;
    if (material.m_open_sea_beyond != 0u)
    {
        _2407 = smoothstep(0.4600000083446502685546875, 0.5, fast::max(m_a.x, m_a.y));
    }
    else
    {
        _2407 = 0.0;
    }
    return _2407;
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
    bool _2449;
    if (!true)
    {
        _2449 = !(material.m_wave_shelter != 0u);
    }
    else
    {
        _2449 = true;
    }
    if (_2449)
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
    float _5976;
    if (m_i == 0)
    {
        _5976 = m_a.y;
    }
    else
    {
        _5976 = m_a.w;
    }
    m_ShoreTrain m_t;
    m_t.m_height = _5976;
    float2 _5988;
    if (m_i == 0)
    {
        _5988 = m_b.xy;
    }
    else
    {
        _5988 = m_b.zw;
    }
    m_t.m_g = _5988;
    float _6001;
    if (m_i == 0)
    {
        _6001 = material.m_shore_wave_omega.x;
    }
    else
    {
        _6001 = material.m_shore_wave_omega.y;
    }
    float m_om = _6001;
    float _6012;
    if (m_i == 0)
    {
        _6012 = m_a.x;
    }
    else
    {
        _6012 = m_a.z;
    }
    m_t.m_th = _6012 - (m_om * material.m_water_time);
    m_t.m_k = fast::max(length(m_t.m_g), 9.9999997473787516355514526367188e-06);
    m_t.m_vary = m_vary;
    float param = m_t.m_th;
    float param_1 = float(m_i);
    float m_r = m_shore_wave_set(param, param_1, material);
    float m_height = m_t.m_height;
    float _6049;
    if (m_i == 0)
    {
        _6049 = m_c.x;
    }
    else
    {
        _6049 = m_c.y;
    }
    float m_stage_raw = _6049;
    float param_2 = m_r;
    float param_3 = m_height;
    float param_4 = m_stage_raw;
    m_shore_per_wave(param_2, param_3, param_4);
    m_height = param_3;
    m_stage_raw = param_4;
    float m_xi = m_c.z * rsqrt(fast::max(m_r, 0.0500000007450580596923828125));
    float m_plunging = (smoothstep(0.3499999940395355224609375, 0.60000002384185791015625, m_xi) * (1.0 - smoothstep(2.599999904632568359375, 3.2999999523162841796875, m_xi))) * material.m_shore_curl;
    m_t.m_brk = smoothstep(0.800000011920928955078125, 0.980000019073486328125, m_height / fast::max(0.7799999713897705078125 * m_depth, 0.001000000047497451305389404296875));
    bool _6096 = m_t.m_height <= 9.9999997473787516355514526367188e-05;
    bool _6103;
    if (!_6096)
    {
        _6103 = m_t.m_k <= 9.9999997473787516355514526367188e-06;
    }
    else
    {
        _6103 = _6096;
    }
    float _6104;
    if (_6103)
    {
        _6104 = 0.0;
    }
    else
    {
        _6104 = ((0.5 * m_height) * m_vary) * m_inside;
    }
    m_t.m_amp = _6104;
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
    float _5464 = m_shore_front_warp(param, param_1, param_2);
    float m_dps = param_2;
    float m_ps = _5464;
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
    float2 _6336;
    float2 _6342;
    m_ShoreTrain param_1;
    m_ShoreTrain param_2;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        if (m_i == 0)
        {
            _6336 = float2(0.0);
        }
        else
        {
            if (m_i == 1)
            {
                _6342 = float2(1.0, 0.0);
            }
            else
            {
                _6342 = float2(-0.5, (m_i == 2) ? 0.866025388240814208984375 : (-0.866025388240814208984375));
            }
            _6336 = _6342;
        }
        float2 m_way = _6336;
        float2 param = m_world_xz + (m_way * 0.07999999821186065673828125);
        bool _6364 = m_shore_trains(param, param_1, param_2, SAMPLER_LINEAR_CLAMP, material, m_shore_depth_tex, m_shore_wave_tex_a, m_shore_wave_tex_b, m_shore_wave_tex_c);
        m_ShoreTrain m_a = param_1;
        m_ShoreTrain m_b = param_2;
        bool m_here = _6364;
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
    float2 _1470;
    if (dot(m_p_streak, m_p_streak) > 9.9999999747524270787835121154785e-07)
    {
        _1470 = fast::normalize(m_p_streak);
    }
    else
    {
        _1470 = float2(1.0, 0.0);
    }
    float2 m_sd = _1470;
    float2 m_q0 = m_p * m_p_detail_scale;
    float2 m_q = float2(dot(m_q0, m_sd) / (1.0 + m_p_stretch), dot(m_q0, float2(-m_sd.y, m_sd.x)));
    float2 m_g = m_q / float2(7.0);
    float2 m_sk = float2(m_g.x - (m_g.y * 0.57735025882720947265625), m_g.y * 1.1547005176544189453125);
    float2 m_b = floor(m_sk);
    float2 m_f = m_sk - m_b;
    float m_z = (1.0 - m_f.x) - m_f.y;
    float m_up = step(m_z, 0.0);
    spvUnsafeArray<float2, 3> _1552 = spvUnsafeArray<float2, 3>({ m_b + float2(m_up), m_b + float2(m_up, 1.0 - m_up), m_b + float2(1.0 - m_up, m_up) });
    spvUnsafeArray<float2, 3> m_v = _1552;
    float3 _1556;
    if (m_up > 0.0)
    {
        _1556 = float3(-m_z, 1.0 - m_f.y, 1.0 - m_f.x);
    }
    else
    {
        _1556 = float3(m_z, m_f.y, m_f.x);
    }
    float3 m_w = _1556;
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
        float3 _1698 = float3((m_at / float2(15.35999965667724609375)) + m_h, m_layer);
        m_s += (m_wf_table.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, _1698.xy, uint(rint(_1698.z)), level(m_lod)) * m_w[m_i]);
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
    float _3534;
    if (m_hi > (m_lo * 1.00010001659393310546875))
    {
        _3534 = fast::clamp(log((3.1415927410125732421875 / (2.0 * m_footprint)) / m_lo) / log(m_hi / m_lo), 0.0, 1.0);
    }
    else
    {
        _3534 = 1.0;
    }
    float m_shown = _3534;
    return mix(1.0, m_shown, material.m_far_filter);
}

static inline __attribute__((always_inline))
bool m_cascade_blends(thread const float2& m_p_domain, constant MaterialUniforms& material)
{
    bool _1810 = material.m_tile_blend != 0u;
    bool _1821;
    if (_1810)
    {
        _1821 = m_p_domain.x < (material.m_ocean_domain_size.x * 1.0099999904632568359375);
    }
    else
    {
        _1821 = _1810;
    }
    return _1821;
}

static inline __attribute__((always_inline))
float4 m_ocean_deriv_filtered_inc(thread const float2& m_world_xz, thread const float& m_footprint, thread float4& m_r_all, thread float& m_r_hidden, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ocean_deriv_tex, texture2d<float> m_cascade_deriv_1, texture2d<float> m_cascade_deriv_2, texture2d<float> m_cascade_deriv_3)
{
    float2 param = m_world_xz;
    float4 param_1;
    float _3563 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3563;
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
    bool _3833;
    if (!true)
    {
        _3833 = material.m_wave_reflection <= 0.0;
    }
    else
    {
        _3833 = true;
    }
    if (_3833)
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
    float _3735 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3735;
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
    float2x2 _3475 = float2x2(float2(float2(m_n.x * m_n.x, m_n.x * m_n.y)), float2(float2(m_n.x * m_n.y, m_n.y * m_n.y))) * 2.0;
    float2x2 m_r = float2x2(float2(1.0, 0.0) - _3475[0], float2(0.0, 1.0) - _3475[1]);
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
        float4 _3860 = m_ocean_deriv_filtered_inc(param, param_1, param_2, param_3, material, SAMPLER_LINEAR_REPEAT, m_ocean_deriv_tex, m_cascade_deriv_1, m_cascade_deriv_2, m_cascade_deriv_3);
        float4 m_all_k = param_2;
        float m_hidden_k = param_3;
        float4 m_f_k = _3860;
        if (m_k == 0)
        {
            m_f = m_f_k;
            m_r_all = m_all_k;
            m_r_hidden = m_hidden_k;
            float2 param_4 = m_world_xz;
            float _3875 = m_reflect_at(param_4, param_5, param_6, material);
            m_at = param_5;
            m_n = param_6;
            m_kr = _3875;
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
            float4 _3921 = m_f;
            float2 _3923 = _3921.xy + (m_mirror_vec(param_16, param_17) * m_kr);
            m_f.x = _3923.x;
            m_f.y = _3923.y;
            float4 _3932 = m_f;
            float2 _3934 = _3932.zw + (m_jf.xy * m_kr);
            m_f.z = _3934.x;
            m_f.w = _3934.y;
            float2 param_18 = m_all_k.xy;
            float2 param_19 = m_n;
            float4 _3947 = m_r_all;
            float2 _3949 = _3947.xy + (m_mirror_vec(param_18, param_19) * m_kr);
            m_r_all.x = _3949.x;
            m_r_all.y = _3949.y;
            float4 _3958 = m_r_all;
            float2 _3960 = _3958.zw + (m_ja.xy * m_kr);
            m_r_all.z = _3960.x;
            m_r_all.w = _3960.y;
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
    float _3982 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _3982;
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
            float _4094 = m_reflect_at(param_1, param_2, param_3, material);
            m_at = param_2;
            m_n = param_3;
            m_kr = _4094;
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
            float4 _4128 = m_v;
            float2 _4130 = _4128.xy + (m_mirror_vec(param_9, param_10) * m_kr);
            m_v.x = _4130.x;
            m_v.y = _4130.y;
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
    half2 _15685 = half2(m_f) * half2(m_f);
    half2 _15688 = half2(m_f) * half(2.0);
    half2 _15690 = half2(half(3.0));
    half2 _15691 = _15690 - _15688;
    float2 m_u = float2(_15685 * _15691);
    float4 m_n = float4(half4(m_wf_lattice.gather(SAMPLER_NEAREST_REPEAT, ((m_i + float2(1.0)) / float2(256.0)), int2(0), component::w)).wzxy);
    half2 _15696 = half4(m_n).xz;
    half2 _15698 = half4(m_n).yw;
    half2 _15700 = half2(half(m_u.x));
    float2 m_m = float2(mix(_15696, _15698, _15700));
    float _6473 = float(mix(half(m_m.x), half(m_m.y), half(m_u.y)));
    return _6473;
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
    float _6540 = m_r;
    return _6540;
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
    half2 _15664 = half2(m_f) * half2(m_f);
    half2 _15667 = half2(m_f) * half(2.0);
    half2 _15669 = half2(half(3.0));
    half2 _15670 = _15669 - _15667;
    float2 m_u = float2(_15664 * _15670);
    float2 param = m_i;
    float4 m_c = m_wf_corners(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT);
    half2 _15673 = half4(m_c).xz;
    half2 _15675 = half4(m_c).yw;
    half2 _15677 = half2(half(m_u.x));
    float2 m_m = float2(mix(_15673, _15675, _15677));
    float _2550 = float(mix(half(m_m.x), half(m_m.y), half(m_u.y)));
    return _2550;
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
    float _6593 = m_shore_front_warp(param, param_1, param_2);
    float m_dps = param_2;
    float m_ps = _6593;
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
    float2 _6782;
    if (material.m_mesh_open != 0u)
    {
        _6782 = m_rel_c - material.m_mesh_offset;
    }
    else
    {
        _6782 = m_rel_c;
    }
    float m_rip_far = smoothstep(12.0, 25.0, length(_6782));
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
        bool _6847 = m_t.m_amp > 0.0;
        bool _6860;
        if (_6847)
        {
            bool _6852 = m_t.m_brk > 0.0;
            bool _6859;
            if (!_6852)
            {
                _6859 = m_t.m_drop_w > 0.0;
            }
            else
            {
                _6859 = _6852;
            }
            _6860 = _6859;
        }
        else
        {
            _6860 = _6847;
        }
        if (_6860)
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
    float _2207 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _2207;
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
    float _2564 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _2564;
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
    float2 _2738;
    if (material.m_mesh_open != 0u)
    {
        _2738 = m_rel - material.m_mesh_offset;
    }
    else
    {
        _2738 = m_rel;
    }
    float m_view_dist = length(_2738);
    float2 param = (m_world_xz * 1.2999999523162841796875) + float2(3.099999904632568359375);
    float2 param_1 = (m_world_xz * 1.2999999523162841796875) - float2(5.30000019073486328125);
    float2 m_wander = float2(m_foam_value_noise(param, m_wf_lattice, SAMPLER_NEAREST_REPEAT), m_foam_value_noise(param_1, m_wf_lattice, SAMPLER_NEAREST_REPEAT)) - float2(0.5);
    float2 param_2 = m_world_xz + (m_wander * 0.5);
    float m_amount = m_ocean_foam_all(param_2, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3) * m_fade;
    bool _2780 = material.m_wave_cascade_count > 1;
    bool _2787;
    if (_2780)
    {
        _2787 = material.m_foam_crest_threshold > (-50.0);
    }
    else
    {
        _2787 = _2780;
    }
    if (_2787)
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
    float _3074 = m_flow_phases(param_15, param_16, material);
    float4 m_o = param_16;
    float m_w = _3074;
    float m_footprint = (0.00200000009499490261077880859375 * m_view_dist) + 0.00200000009499490261077880859375;
    float m_f = 0.0;
    float2 _3093;
    float _3118;
    for (int m_k = 0; m_k < 2; m_k++)
    {
        if (m_k == 0)
        {
            _3093 = m_o.xy;
        }
        else
        {
            _3093 = m_o.zw;
        }
        float2 param_17 = m_world_xz - _3093;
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
            _3118 = m_w;
        }
        else
        {
            _3118 = 1.0 - m_w;
        }
        m_f += (m_f_k * _3118);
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
    bool _8530 = m_c.x > 0.0500000007450580596923828125;
    bool _8536;
    if (_8530)
    {
        _8536 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _8536 = _8530;
    }
    if (_8536)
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
            float _8576;
            if (m_z >= m_c.x)
            {
                _8576 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _8576 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _8576;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _8623 = m_c.z < 1.0;
    bool _8629;
    if (_8623)
    {
        _8629 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _8629 = _8623;
    }
    if (_8629)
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
    bool _8653 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[2u] <= 0.0;
    bool _8663;
    if (!_8653)
    {
        _8663 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_rect])[2u] <= 0.0;
    }
    else
    {
        _8663 = _8653;
    }
    if (_8663)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float2 m_u = (m_xz - global_shader_uniforms.data[material.m_weather_terrain_rect].xy) / global_shader_uniforms.data[material.m_weather_terrain_rect].zw;
    bool _8685 = m_u.x < 0.0;
    bool _8692;
    if (!_8685)
    {
        _8692 = m_u.y < 0.0;
    }
    else
    {
        _8692 = _8685;
    }
    bool _8699;
    if (!_8692)
    {
        _8699 = m_u.x > 1.0;
    }
    else
    {
        _8699 = _8692;
    }
    bool _8706;
    if (!_8699)
    {
        _8706 = m_u.y > 1.0;
    }
    else
    {
        _8706 = _8699;
    }
    if (_8706)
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
    bool _7927 = m_speed < 0.001000000047497451305389404296875;
    bool _7937;
    if (!_7927)
    {
        _7937 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _7937 = _7927;
    }
    if (_7937)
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
    bool _7691 = m_inv <= 0.0;
    bool _7701;
    if (!_7691)
    {
        _7701 = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] <= 0.0;
    }
    else
    {
        _7701 = _7691;
    }
    if (((_7701 || (m_sigma <= 0.0)) || (m_s <= 0.0)) || (m_s >= 4.0))
    {
        return float3(0.0);
    }
    float3 m_q = float3((m_wp.x - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[0u]) * m_inv, (m_wp.y * m_inv) + ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[3u], (m_wp.z - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[1u]) * m_inv);
    float m_sr = fast::min(m_s, 1.0);
    float _7749;
    if (m_s < 1.0)
    {
        _7749 = (((15.0 * m_sr) - (((10.0 * m_sr) * m_sr) * m_sr)) + (((((3.0 * m_sr) * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _7749 = 1.0;
    }
    float m_ramp = _7749;
    float _7778;
    if (m_s < 1.0)
    {
        _7778 = ((15.0 - ((30.0 * m_sr) * m_sr)) + ((((15.0 * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _7778 = 0.0;
    }
    float m_ramp_slope = _7778;
    float m_t = fast::clamp((m_s - 2.0) * 0.5, 0.0, 1.0);
    float m_fade = 1.0 - ((m_t * m_t) * (3.0 - (2.0 * m_t)));
    float _7815;
    if (m_s > 2.0)
    {
        _7815 = ((-3.0) * m_t) * (1.0 - m_t);
    }
    else
    {
        _7815 = 0.0;
    }
    float m_fade_slope = _7815;
    float m_r = m_ramp * m_fade;
    float m_rs = (m_ramp_slope * m_fade) + (m_ramp * m_fade_slope);
    float3x3 m_turn = transpose(float3x3(float3(0.0, 0.800000011920928955078125, 0.60000002384185791015625), float3(-0.800000011920928955078125, 0.36000001430511474609375, -0.4799999892711639404296875), float3(-0.60000002384185791015625, -0.4799999892711639404296875, 0.63999998569488525390625)));
    float3 m_tq = m_turn * m_q;
    float3 param = m_tq;
    int param_1 = 0;
    float3 param_2;
    float _7859 = m_weather_eddy_noise(param, param_1, param_2);
    float3 m_g0 = param_2;
    float m_n0 = _7859;
    float3 param_3 = m_tq;
    int param_4 = 1;
    float3 param_5;
    float _7866 = m_weather_eddy_noise(param_3, param_4, param_5);
    float3 m_g1 = param_5;
    float3 param_6 = m_tq;
    int param_7 = 2;
    float3 param_8;
    float _7874 = m_weather_eddy_noise(param_6, param_7, param_8);
    float3 m_g2 = param_8;
    float m_n2 = _7874;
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
    bool _8804 = m_R <= 0.0;
    bool _8812;
    if (!_8804)
    {
        _8812 = m_r > (5.0 * m_R);
    }
    else
    {
        _8812 = _8804;
    }
    bool _8820;
    if (!_8812)
    {
        _8820 = m_h > (10.0 * m_R);
    }
    else
    {
        _8820 = _8812;
    }
    if (_8820)
    {
        return float3(0.0);
    }
    float m_q = m_r / m_R;
    float m_sw = abs(m_v.w);
    float _8836;
    if (m_q < 1.0)
    {
        _8836 = m_q;
    }
    else
    {
        _8836 = 1.0 / m_q;
    }
    float m_vt = (m_sw * _8836) * (1.0 - smoothstep(3.0, 5.0, m_q));
    float m_vh = 1.0 - smoothstep(4.0 * m_R, 10.0 * m_R, m_h);
    float3 m_w = float3(0.0, m_up * exp((-m_q) * m_q), 0.0);
    if (m_r > 9.9999997473787516355514526367188e-05)
    {
        float2 m_rad = m_d / float2(m_r);
        float2 m_tg = float2(-m_rad.y, m_rad.x) * sign(m_v.w);
        float m_inflow = (((0.300000011920928955078125 * m_sw) * fast::min(m_q, 1.0)) * (1.0 - smoothstep(0.5 * m_R, m_R, m_h))) * (1.0 - smoothstep(2.0, 4.0, m_q));
        float2 _8909 = (m_tg * m_vt) - (m_rad * m_inflow);
        m_w.x = _8909.x;
        m_w.z = _8909.y;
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
    float _8111;
    if (m_x <= 0.0)
    {
        _8111 = 0.0;
    }
    else
    {
        float param = 0.699999988079071044921875 * m_x;
        _8111 = (1.5499999523162841796875 * powr(m_x, 0.16666667163372039794921875)) * (1.0 - m_weather_erf(param));
    }
    return _8111;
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
    bool _8155 = m_along < 0.0;
    bool _8163;
    if (!_8155)
    {
        _8163 = m_along > m_b.z;
    }
    else
    {
        _8163 = _8155;
    }
    if (_8163 || (m_since <= 0.0))
    {
        return float3(0.0);
    }
    float _8175;
    if (m_since < m_c.x)
    {
        _8175 = m_since / m_c.x;
    }
    else
    {
        _8175 = exp((-(m_since - m_c.x)) / m_c.y);
    }
    float m_env = _8175;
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
    bool _8993 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _9002;
    if (!_8993)
    {
        _9002 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _9002 = _8993;
    }
    if (_9002)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _9060 = m_su.x >= 0.0;
        bool _9066;
        if (_9060)
        {
            _9066 = m_su.y >= 0.0;
        }
        else
        {
            _9066 = _9060;
        }
        bool _9072;
        if (_9066)
        {
            _9072 = m_su.x <= 1.0;
        }
        else
        {
            _9072 = _9066;
        }
        bool _9078;
        if (_9072)
        {
            _9078 = m_su.y <= 1.0;
        }
        else
        {
            _9078 = _9072;
        }
        if (_9078)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _9099 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _9099;
    float param_3 = m_z;
    float param_4 = m_z0;
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_weather_open_profile(param_3, param_4) * m_f) * m_weather_patch(param_5, param_6, material, global_shader_uniforms));
    float3 m_mean = float3(m_m.x, 0.0, m_m.y);
    float m_gs = 1.0;
    float2 param_7 = m_wp.xz;
    float4 m_t = m_weather_terrain(param_7, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, material, global_shader_uniforms, m_weather_terrain_map);
    bool _9131 = m_t.x != 1.0;
    bool _9138;
    if (!_9131)
    {
        _9138 = m_t.y != 0.0;
    }
    else
    {
        _9138 = _9131;
    }
    bool _9145;
    if (!_9138)
    {
        _9145 = m_t.z != 0.0;
    }
    else
    {
        _9145 = _9138;
    }
    if (_9145)
    {
        float4 param_8 = m_t;
        float2 param_9 = m_m;
        float param_10 = m_z;
        m_mean = m_weather_terrain_wind(param_8, param_9, param_10, material, global_shader_uniforms);
        float _9158;
        if (length(m_m) > 9.9999997473787516355514526367188e-05)
        {
            _9158 = length(m_mean.xz) / length(m_m);
        }
        else
        {
            _9158 = 1.0;
        }
        m_gs = _9158;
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
    bool _9213 = !(material.m_cats_paws != 0u);
    bool _9222;
    if (!_9213)
    {
        _9222 = !(material.m_weather_possible != 0u);
    }
    else
    {
        _9222 = _9213;
    }
    bool _9231;
    if (!_9222)
    {
        _9231 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _9231 = _9222;
    }
    if (_9231)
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
    float _2371 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _2371;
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
    float _4980 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _4980;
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
    float2 _5092;
    float _5098;
    float _5109;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        if (m_i == 0)
        {
            _5092 = float2(0.0);
        }
        else
        {
            if (m_i == 1)
            {
                _5098 = 1.2000000476837158203125;
            }
            else
            {
                _5098 = (m_i == 2) ? (-1.2000000476837158203125) : 0.0;
            }
            if (m_i == 3)
            {
                _5109 = 1.2000000476837158203125;
            }
            else
            {
                _5109 = (m_i == 4) ? (-1.2000000476837158203125) : 0.0;
            }
            _5092 = float2(_5098, _5109);
        }
        float2 m_o = _5092;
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
    bool _5146 = material.m_roller_strength <= 0.0;
    bool _5153;
    if (!_5146)
    {
        _5153 = material.m_wave_cascade_count < 2;
    }
    else
    {
        _5153 = _5146;
    }
    bool _5160;
    if (!_5153)
    {
        _5160 = material.m_foam_crest_threshold < (-50.0);
    }
    else
    {
        _5160 = _5153;
    }
    if (_5160)
    {
        return 0.0;
    }
    float2 param = m_world_xz;
    float param_1;
    float _5169 = m_roller_band(param, param_1, material, SAMPLER_LINEAR_REPEAT, m_ocean_foam_tex, m_cascade_foam_1, m_cascade_foam_2, m_cascade_foam_3, m_ocean_height_tex, m_cascade_height_1, m_cascade_height_2, m_cascade_height_3);
    float m_crest = param_1;
    float m_b = _5169;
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
    bool _12874 = ((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0;
    bool _12886;
    if (!_12874)
    {
        _12886 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_rain_lies])[0u]) != 0u);
    }
    else
    {
        _12886 = _12874;
    }
    if (_12886)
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
    float _12807;
    if (m_p_celsius < 0.0)
    {
        _12807 = (9.81000041961669921875 * (m_p_nose_base - m_p_height)) * (-log(1.0 + ((0.5 * m_p_celsius) / 273.149993896484375)));
    }
    else
    {
        _12807 = 0.0;
    }
    float m_na = _12807;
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
    float _12948;
    if (m_r > 0.0)
    {
        float3 param_1 = m_p_world_pos;
        float param_2 = m_weather_air_temperature_at(param_1, material, global_shader_uniforms);
        float param_3 = ((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[2u];
        float param_4 = m_p_world_pos.y - ((device float*)&global_shader_uniforms.data[material.m_weather_precip_phase])[3u];
        float param_5 = ((device float*)&global_shader_uniforms.data[material.m_weather_warm_nose])[0u];
        float param_6 = ((device float*)&global_shader_uniforms.data[material.m_weather_warm_nose])[1u];
        _12948 = m_r * m_rain_liquid_share_nose(param_2, param_3, param_4, param_5, param_6);
    }
    else
    {
        _12948 = 0.0;
    }
    return _12948;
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
    uint _4243 = m_rain_ring_hash(param);
    return float(_4243 >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float2 m_rain_ring_slope(thread const float2& m_p_d, thread const float& m_p_age, thread const float& m_p_life, thread const float& m_p_slope, thread const float& m_p_footprint)
{
    float m_r = length(m_p_d);
    float m_t = fast::max(m_p_age, 0.0199999995529651641845703125);
    float m_L = powr(2.7000498903362313285470008850098e-06 * m_t, 0.3333333432674407958984375);
    float m_z = (m_r - (0.177576005458831787109375 * m_t)) / m_L;
    bool _4272 = m_z < (-2.5);
    bool _4282;
    if (!_4272)
    {
        _4282 = m_r > ((0.4199999868869781494140625 * m_t) + 0.00999999977648258209228515625);
    }
    else
    {
        _4282 = _4272;
    }
    if (_4282 || (m_r > 0.4600000083446502685546875))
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
            uint _4643 = m_rain_ring_hash(param);
            uint m_h = _4643;
            uint param_1 = m_h;
            float m_u = (m_p_time / m_p_life) + m_rain_ring_rand(param_1);
            float m_period = floor(m_u);
            uint param_2 = m_h ^ (uint(int(m_period)) * 83492791u);
            uint _4664 = m_rain_ring_hash(param_2);
            uint m_h2 = _4664;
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
    float _4744;
    float _4750;
    float _4756;
    float _4769;
    float _4775;
    float _4781;
    float _4794;
    float _4801;
    float _4808;
    float _4849;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        if (m_i == 0)
        {
            _4744 = 0.5;
        }
        else
        {
            if (m_i == 1)
            {
                _4750 = 1.0;
            }
            else
            {
                if (m_i == 2)
                {
                    _4756 = 2.0;
                }
                else
                {
                    _4756 = (m_i == 3) ? 3.0 : 4.0;
                }
                _4750 = _4756;
            }
            _4744 = _4750;
        }
        float m_d1 = _4744;
        if (m_i == 0)
        {
            _4769 = 1.0;
        }
        else
        {
            if (m_i == 1)
            {
                _4775 = 2.0;
            }
            else
            {
                if (m_i == 2)
                {
                    _4781 = 3.0;
                }
                else
                {
                    _4781 = (m_i == 3) ? 4.0 : 8.0;
                }
                _4775 = _4781;
            }
            _4769 = _4775;
        }
        float m_d2 = _4769;
        if (m_i == 0)
        {
            _4794 = 6.2999999499879777431488037109375e-05;
        }
        else
        {
            if (m_i == 1)
            {
                _4801 = 0.0009699999936856329441070556640625;
            }
            else
            {
                if (m_i == 2)
                {
                    _4808 = 0.009499999694526195526123046875;
                }
                else
                {
                    _4808 = (m_i == 3) ? 0.0384999997913837432861328125 : 0.11200000345706939697265625;
                }
                _4801 = _4808;
            }
            _4794 = _4801;
        }
        float m_s0 = _4794;
        float param = m_p_rate;
        float param_1 = m_d1;
        float param_2 = m_d2;
        float m_flux = m_rain_impact_flux(param, param_1, param_2);
        float m_n = ((m_flux * 0.4099999964237213134765625) * 0.4099999964237213134765625) * 1.75;
        float m_variance = (((m_flux * m_s0) * m_s0) * 0.0425000004470348358154296875) * 1.05330002307891845703125;
        if (m_i == 0)
        {
            _4849 = 0.0;
        }
        else
        {
            _4849 = 1.0 - smoothstep(0.009420000016689300537109375, 0.0313999988138675689697265625, m_p_footprint);
        }
        float m_shown = _4849;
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
            float3 _4907 = m_r;
            float2 _4909 = _4907.xy + (m_rain_ring_layer(param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10) * m_shown);
            m_r.x = _4909.x;
            m_r.y = _4909.y;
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
    float _5529 = m_flow_phases(param, param_1, material);
    float4 m_o = param_1;
    float m_w = _5529;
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
            float _5641 = m_reflect_at(param_1, param_2, param_3, material);
            m_at = param_2;
            float2 m_n = param_3;
            m_kr = _5641;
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
    float _5779;
    if (m_depth > 0.0)
    {
        _5779 = m_jitter;
    }
    else
    {
        _5779 = fast::min(m_jitter, m_run_up);
    }
    m_jitter = _5779;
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
    bool _9293 = material.m_raster_reflections != 0u;
    bool _9300;
    if (_9293)
    {
        _9300 = material.m_raster_sky_energy > 0.0;
    }
    else
    {
        _9300 = _9293;
    }
    return _9300;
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
    bool _912 = cloud_sky_data.info.x < 0.5;
    bool _920;
    if (!_912)
    {
        _920 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _920 = _912;
    }
    if (_920)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _938 = any(uv < float2(0.0));
    bool _945;
    if (!_938)
    {
        _945 = any(uv > float2(1.0));
    }
    else
    {
        _945 = _938;
    }
    if (_945)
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
    bool _1102 = all(uv >= float2(0.0));
    bool _1108;
    if (_1102)
    {
        _1108 = all(uv <= float2(1.0));
    }
    else
    {
        _1108 = _1102;
    }
    bool inside = _1108;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1121;
        if (inside)
        {
            _1121 = proj.xyz * proj.w;
        }
        else
        {
            _1121 = float3(1.0);
        }
        return _1121;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1141;
    if (inside)
    {
        _1141 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1141 = 1.0;
    }
    float far_w = _1141;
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
            float4 _1400 = float4(coord.xy, coord.z, 1.0);
            float4 _1403 = _1400;
            _1403.z = _1400.w;
            shadow = directional_shadow_atlas.sample_compare(shadow_sampler, _1403.xy / _1403.z, _1400.z / _1403.z);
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
    float _9367;
    if (m_z_bed >= 0.0)
    {
        _9367 = fast::min(m_z_bed, (m_len0 < 10000.0) ? m_z_screen : 1000.0);
    }
    else
    {
        _9367 = m_z_screen;
    }
    float m_z0 = _9367;
    float m_len_r = fast::min(m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125), 60.0);
    float2 m_uv_r = m_uv;
    float _9392;
    if (m_len0 < 10000.0)
    {
        _9392 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
    }
    else
    {
        _9392 = m_len0;
    }
    float m_len = _9392;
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
            float _9531;
            if (m_len0 < 10000.0)
            {
                _9531 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
            }
            else
            {
                _9531 = m_len0;
            }
            float m_len_last = _9531;
            bool m_hidden = false;
            float m_f_last = 0.0;
            float _9854;
            float _9871;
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
                bool _9623 = m_d1 > m_d_s;
                bool _9632;
                if (!_9623)
                {
                    _9632 = m_w.y > m_p_s.y;
                }
                else
                {
                    _9632 = _9623;
                }
                if (_9632)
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
                        _9854 = distance(m_w, m_p_s);
                    }
                    else
                    {
                        _9854 = (m_len_r * m_k) * m_hi;
                    }
                    m_len_last = _9854;
                    break;
                }
                m_q_last = m_q;
                if (m_d1 > 0.0)
                {
                    _9871 = distance(m_w, m_p_s);
                }
                else
                {
                    _9871 = (m_len_r * m_k) * m_f;
                }
                m_len_last = _9871;
                m_f_last = m_f;
            }
            m_uv_r = m_hidden ? m_uv : m_q_last;
            float _9892;
            if (m_hidden)
            {
                float _9897;
                if (m_len0 < 10000.0)
                {
                    _9897 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
                }
                else
                {
                    _9897 = m_len0;
                }
                _9892 = _9897;
            }
            else
            {
                _9892 = m_len_last;
            }
            m_len = _9892;
        }
        float _9988;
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
                        _9988 = m_z0 / fast::max(-m_t.y, 0.0500000007450580596923828125);
                    }
                    else
                    {
                        _9988 = m_len0;
                    }
                    m_len = _9988;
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
    float3 _10081;
    if ((m_w_sun + m_w_sky) > 0.0)
    {
        _10081 = ((exp(((-m_st) * m_z_b) / float3(m_mu)) * m_w_sun) + (exp(((-m_st) * 1.2000000476837158203125) * m_z_b) * m_w_sky)) / float3(m_w_sun + m_w_sky);
    }
    else
    {
        _10081 = exp((-m_st) * m_z_b);
    }
    float3 m_down = _10081;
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
    float _10283;
    for (int m_i_2 = 0; m_i_2 < 4; m_i_2++)
    {
        float m_sj = fast::min((-log(1.0 - (m_spent * (float(m_i_2) + m_p_jitter)))) / m_k_mean, m_far);
        if ((m_i_2 + 1) < 4)
        {
            _10283 = fast::min((-log(1.0 - (m_spent * float(m_i_2 + 1)))) / m_k_mean, m_far);
        }
        else
        {
            _10283 = m_far;
        }
        float m_s1 = _10283;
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
    float2 _10857;
    if (m_rho > 9.9999999747524270787835121154785e-07)
    {
        _10857 = m_h / float2(m_rho);
    }
    else
    {
        _10857 = float2(1.0, 0.0);
    }
    float2 m_u = _10857;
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
        float _11372 = m_water_lamp_at(param_5, param_6, param_7, param_8, param_9, material);
        float3 m_dir = param_8;
        float m_rw = param_9;
        float m_e_true = _11372 * fast::max(-m_dir.y, 0.0);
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
            float _11212 = m_water_lamp_at(param, param_1, param_2, param_3, param_4, material);
            float3 m_dir = param_3;
            float m_rw = param_4;
            float m_e = _11212;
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
    float3 _11497;
    if (dot(m_p_normal, m_v) < 0.0)
    {
        _11497 = m_p_normal - (m_v * (2.0 * dot(m_p_normal, m_v)));
    }
    else
    {
        _11497 = m_p_normal;
    }
    float3 m_n_w = _11497;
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
    float3 _11583;
    if (dot(m_tv, m_tv) > 9.9999999392252902907785028219223e-09)
    {
        _11583 = fast::normalize(m_tv);
    }
    else
    {
        _11583 = float3(0.0);
    }
    m_tv = _11583;
    float m_f_eff = 0.0;
    float3 m_add = float3(0.0);
    float m_wsum = 0.0;
    float _11604;
    for (int m_k = 0; m_k < 3; m_k++)
    {
        if (m_k == 0)
        {
            _11604 = 0.0;
        }
        else
        {
            _11604 = ((m_k == 1) ? 1.73205077648162841796875 : (-1.73205077648162841796875)) * m_sig;
        }
        float m_s_k = _11604;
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
    float _11934;
    if (m_r.z > 0.0)
    {
        _11934 = fast::min(m_MAX_D, fast::max((-0.05099999904632568359375) - m_p_vtx.z, 0.0) / m_r.z);
    }
    else
    {
        _11934 = m_MAX_D;
    }
    float m_t_way = fast::max(_11934 - 0.02999999932944774627685546875, 0.0);
    float4 m_c_start = m_c0 + (m_cr * 0.02999999932944774627685546875);
    float4 m_c_end = m_c_start + (m_cr * m_t_way);
    float2 m_s_start = m_c_start.xy / float2(fast::max(m_c_start.w, 9.9999997473787516355514526367188e-05));
    float2 m_s_way = (m_c_end.xy / float2(fast::max(m_c_end.w, 9.9999997473787516355514526367188e-05))) - m_s_start;
    float2 m_s_side = float2((m_s_way.x < 0.0) ? (-1.0) : 1.0, (m_s_way.y < 0.0) ? (-1.0) : 1.0);
    float2 m_s_exit = ((m_s_side * 0.999000012874603271484375) - m_s_start) / (m_s_way + (m_s_side * 9.9999999747524270787835121154785e-07));
    float m_u_end = fast::clamp(fast::min(m_s_exit.x, m_s_exit.y), 0.0, 1.0);
    float _12012;
    if (m_r.z <= 0.0)
    {
        _12012 = m_p_vtx.z + 0.1500000059604644775390625;
    }
    else
    {
        _12012 = 0.0;
    }
    float m_cover = _12012;
    bool m_front_prev = true;
    float _12032;
    for (int m_i = 0; m_i < 24; m_i++)
    {
        if (m_i == 23)
        {
            _12032 = m_u_end;
        }
        else
        {
            _12032 = (m_u_end * (float(m_i) + m_p_jitter)) / 24.0;
        }
        float m_u = _12032;
        float m_t = 0.02999999932944774627685546875 + (((m_t_way * m_u) * m_c_start.w) / mix(m_c_end.w, m_c_start.w, m_u));
        float m_qz = m_p_vtx.z + (m_r.z * m_t);
        if (m_qz > (-0.0500000007450580596923828125))
        {
            break;
        }
        float2 m_uv = (((m_c0.xy + (m_cr.xy * m_t)) / float2(m_c0.w + (m_cr.w * m_t))) * 0.5) + float2(0.5);
        bool _12097 = any(m_uv < float2(0.0));
        bool _12104;
        if (!_12097)
        {
            _12104 = any(m_uv > float2(1.0));
        }
        else
        {
            _12104 = _12097;
        }
        if (_12104)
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
        bool _12162 = m_dz > 0.0;
        bool _12170;
        if (_12162)
        {
            _12170 = (m_dz < m_thick) || m_front_prev;
        }
        else
        {
            _12170 = _12162;
        }
        if (_12170)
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
    float3 _12386;
    if (dot(m_p_n, m_v) > 0.0)
    {
        _12386 = fast::normalize(m_p_n - (m_v * (2.0 * dot(m_p_n, m_v))));
    }
    else
    {
        _12386 = m_p_n;
    }
    float3 m_n = _12386;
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
    bool _12423 = m_water_screen_march(m_p_screen, m_p_depth, param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, draw_call, scene_data_block, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP);
    float3 m_seen = param_6;
    float m_fade = param_7;
    if (!_12423)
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
    float3 _12468;
    if (dot(m_p_n, m_v) > 0.0)
    {
        _12468 = fast::normalize(m_p_n - (m_v * (2.0 * dot(m_p_n, m_v))));
    }
    else
    {
        _12468 = m_p_n;
    }
    float3 m_n = _12468;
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
    bool _12562 = m_water_screen_march(m_p_screen, m_p_depth, param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, draw_call, scene_data_block, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP);
    float3 m_seen = param_6;
    float m_fade = param_7;
    if (!_12562)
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
    bool _3381 = m_rect.z > 0.0;
    bool _3389;
    if (_3381)
    {
        _3389 = all(m_world_xz > m_rect.xy);
    }
    else
    {
        _3389 = _3381;
    }
    bool _3401;
    if (_3389)
    {
        _3401 = all(m_world_xz < (m_rect.xy + float2(m_rect.z)));
    }
    else
    {
        _3401 = _3389;
    }
    return _3401;
}

static inline __attribute__((always_inline))
bool m_in_wake(thread const float2& m_world_xz, constant MaterialUniforms& material)
{
    float4 param = material.m_wake_rect_0;
    float2 param_1 = m_world_xz;
    bool _3409 = m_in_wake_rect(param, param_1);
    bool _3419;
    if (!_3409)
    {
        float4 param_2 = material.m_wake_rect_1;
        float2 param_3 = m_world_xz;
        _3419 = m_in_wake_rect(param_2, param_3);
    }
    else
    {
        _3419 = _3409;
    }
    bool _3429;
    if (!_3419)
    {
        float4 param_4 = material.m_wake_rect_2;
        float2 param_5 = m_world_xz;
        _3429 = m_in_wake_rect(param_4, param_5);
    }
    else
    {
        _3429 = _3419;
    }
    bool _3439;
    if (!_3429)
    {
        float4 param_6 = material.m_wake_rect_3;
        float2 param_7 = m_world_xz;
        _3439 = m_in_wake_rect(param_6, param_7);
    }
    else
    {
        _3439 = _3429;
    }
    return _3439;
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
bool sc_scene_roughness_limiter_enabled(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_bake_pass(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 2097152u) != 0u;
}

static inline __attribute__((always_inline))
float bake_margin_depth(thread const float& p_depth, thread const float4x4& p_projection)
{
    bool _777 = p_projection[3].w != 0.0;
    bool _785;
    if (_777)
    {
        _785 = p_depth > p_projection[3].z;
    }
    else
    {
        _785 = _777;
    }
    float _786;
    if (_785)
    {
        _786 = 1.0 - p_depth;
    }
    else
    {
        _786 = p_depth;
    }
    return _786;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    float depth_output_buffer = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh(draw_call) ? in.record_fade_interp : 0u;
    _14905 frag_to_light;
    bool needs_full_hit_unused;
    float2 streaming_uv;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float2 param = gl_FragCoord.xy;
        int2 param_1 = (*spvDescriptorSet1.scene_data_block).data.dither_origin;
        float threshold = fract(52.98291778564453125 * fract(dot(dither_pixel(param, param_1), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _13023;
        if ((record_fade & 128u) != 0u)
        {
            _13023 = threshold >= share;
        }
        else
        {
            _13023 = threshold < share;
        }
        if (_13023)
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
    float _13256;
    if ((*spvDescriptorSet3.material).m_water_clip_count > 0)
    {
        float2 param_2 = in.m_v_xz.xy;
        _13256 = m_water_clip_weight(param_2, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_water_clip_tex);
    }
    else
    {
        _13256 = 0.0;
    }
    float m_clip_w = _13256;
    bool _13268 = m_clip_w > 0.0;
    bool _13277;
    if (_13268)
    {
        float2 param_3 = in.m_v_xz.xy;
        _13277 = m_water_fade_noise(param_3) < m_clip_w;
    }
    else
    {
        _13277 = _13268;
    }
    bool m_clipped = _13277;
    if (m_clip_w >= 1.0)
    {
        discard_fragment();
    }
    bool _13287;
    if ((*spvDescriptorSet3.material).m_underwater_active != 0u)
    {
        _13287 = !((*spvDescriptorSet3.material).m_underwater_camera_below != 0u);
    }
    else
    {
        _13287 = inv_view_matrix[3].y > (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level);
    }
    bool m_camera_above = _13287;
    bool _13307 = gl_FrontFacing != m_camera_above;
    bool _13315;
    if (_13307)
    {
        _13315 = in.m_v_state.y < 0.5;
    }
    else
    {
        _13315 = _13307;
    }
    bool _13325;
    if (!_13315)
    {
        _13325 = ((*spvDescriptorSet3.material).m_underwater_active != 0u) && (!m_camera_above);
    }
    else
    {
        _13325 = _13315;
    }
    if (_13325)
    {
        discard_fragment();
    }
    float3 m_world_normal = in.m_v_normal_shore.xyz;
    if (in.m_v_state.y > 0.5)
    {
        float m_nl = length(in.m_v_normal_shore.xyz);
        float3 _13343;
        if (m_nl > 0.001000000047497451305389404296875)
        {
            _13343 = in.m_v_normal_shore.xyz / float3(m_nl);
        }
        else
        {
            _13343 = float3(0.0, 1.0, 0.0);
        }
        m_world_normal = _13343;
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
    bool _13391 = m_shore_trains_tangents(param_8, param_9, param_10, param_11, param_12, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_shore_depth_tex, spvDescriptorSet3.m_shore_wave_tex_a, spvDescriptorSet3.m_shore_wave_tex_b, spvDescriptorSet3.m_shore_wave_tex_c);
    m_ShoreTrain m_shore_first = param_9;
    m_ShoreTrain m_shore_second = param_10;
    float3 m_shore_tx = param_11;
    float3 m_shore_tz = param_12;
    bool m_shore_here = _13391;
    float2 m_fw_drawn = fwidth(in.m_v_xz.zw);
    float m_contact_footprint = fast::max(fast::max(m_fw_drawn.x, m_fw_drawn.y), 9.9999997473787516355514526367188e-05);
    float2 param_13 = in.m_v_xz.zw;
    float param_14 = m_contact_footprint;
    float2 param_15 = in.m_v_xz.zw;
    float param_16 = m_contact_footprint;
    float m_solid_foam = fast::max(m_contact_foam_at(param_13, param_14), m_body_foam_at(param_15, param_16, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_wf_table, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet3.material), spvDescriptorSet3.m_body_foam_tex));
    float m_foam = fast::max(in.m_v_state.x, m_solid_foam);
    float m_water_roughness = (*spvDescriptorSet3.material).m_pathtraced_roughness;
    bool _13435;
    if (true)
    {
        _13435 = in.m_v_state.y < 0.5;
    }
    else
    {
        _13435 = true;
    }
    if (_13435)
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
        float4 _13471 = m_ocean_deriv_filtered(param_22, param_23, param_24, param_25, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_deriv_tex, spvDescriptorSet3.m_cascade_deriv_1, spvDescriptorSet3.m_cascade_deriv_2, spvDescriptorSet3.m_cascade_deriv_3, spvDescriptorSet3.m_ocean_disp_tex, spvDescriptorSet3.m_cascade_disp_1, spvDescriptorSet3.m_cascade_disp_2, spvDescriptorSet3.m_cascade_disp_3);
        float4 m_der = param_24;
        float m_hidden_var = param_25;
        float4 m_der_n = _13471;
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
        bool _13626 = (*spvDescriptorSet3.material).m_roller_strength > 0.0;
        bool _13638;
        if (_13626)
        {
            bool _13630 = m_foam > 0.0500000007450580596923828125;
            bool _13637;
            if (!_13630)
            {
                _13637 = in.m_v_state.z > 0.004999999888241291046142578125;
            }
            else
            {
                _13637 = _13630;
            }
            _13638 = _13637;
        }
        else
        {
            _13638 = _13626;
        }
        if (_13638)
        {
            float2 param_51 = in.m_v_xz.xy;
            float2 param_52;
            float param_53;
            float _13648 = m_roller_height_grad(param_51, param_52, param_53, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ocean_foam_tex, spvDescriptorSet3.m_cascade_foam_1, spvDescriptorSet3.m_cascade_foam_2, spvDescriptorSet3.m_cascade_foam_3, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3);
            float2 m_g = param_52;
            float m_fold = param_53;
            m_world_normal = fast::normalize(m_world_normal - float3(m_g.x, 0.0, m_g.y));
            m_foam = fast::max(m_foam, fast::max(smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_fold), smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, in.m_v_state.z)));
        }
        float m_nl_1 = length(in.m_v_normal_shore.xyz);
        float3 _13674;
        if (m_nl_1 > 0.001000000047497451305389404296875)
        {
            _13674 = in.m_v_normal_shore.xyz / float3(m_nl_1);
        }
        else
        {
            _13674 = float3(0.0, 1.0, 0.0);
        }
        float3 m_smooth_n = _13674;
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
        bool _13786 = (*spvDescriptorSet3.material).m_foam_relief > 0.0;
        bool _13793;
        if (_13786)
        {
            _13793 = abs(m_rdet) > 9.9999999600419720025001879548654e-13;
        }
        else
        {
            _13793 = _13786;
        }
        if (_13793)
        {
            float2 m_fg = float2((m_rdy.y * m_fdx) - (m_rdx.y * m_fdy), (m_rdx.x * m_fdy) - (m_rdy.x * m_fdx)) / float2(m_rdet);
            m_fg = fast::clamp((m_fg * 0.02999999932944774627685546875) * (*spvDescriptorSet3.material).m_foam_relief, float2(-1.2000000476837158203125), float2(1.2000000476837158203125));
            m_world_normal = fast::normalize(m_world_normal - float3(m_fg.x, 0.0, m_fg.y));
        }
    }
    bool _13843 = ((*spvDescriptorSet3.material).m_rain_rings != 0u) && ((*spvDescriptorSet3.material).m_rain_possible != 0u);
    bool _13849;
    if (_13843)
    {
        _13849 = in.m_v_state.y < 0.5;
    }
    else
    {
        _13849 = _13843;
    }
    if (_13849)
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
    bool _13949;
    if (m_shallow_here)
    {
        _13949 = in.m_v_state.y <= 0.5;
    }
    else
    {
        _13949 = m_shallow_here;
    }
    bool m_at_edge = _13949;
    float4 _13952;
    if (m_shallow_here)
    {
        float2 param_63 = in.m_v_xz.xy;
        float2 param_64 = m_shore_pattern_uv(param_63, (*spvDescriptorSet3.material));
        _13952 = m_grid_bspline(spvDescriptorSet3.m_swash_tex, param_64, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
    }
    else
    {
        _13952 = float4(0.0);
    }
    float4 m_swash = _13952;
    float _13968;
    if (in.m_v_state.y > 0.5)
    {
        _13968 = 1.0;
    }
    else
    {
        float _13973;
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
            _13973 = m_shore_signal(param_69, param_70, param_71, param_72, param_73, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_wf_lattice, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ocean_height_tex, spvDescriptorSet3.m_cascade_height_1, spvDescriptorSet3.m_cascade_height_2, spvDescriptorSet3.m_cascade_height_3);
        }
        else
        {
            _13973 = m_rest_depth;
        }
        _13968 = _13973;
    }
    float m_shore = _13968;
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
    bool _14175 = ((*spvDescriptorSet3.material).m_clear_water != 0u) && m_camera_above;
    bool _14181;
    if (_14175)
    {
        _14181 = in.m_v_state.y < 0.5;
    }
    else
    {
        _14181 = _14175;
    }
    m_clear = _14181;
    if (m_clear)
    {
        float3 m_p_s = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float m_bed_d = m_rest_depth;
        float _14200;
        if (m_bed_d < 999.0)
        {
            _14200 = fast::max((m_bed_d + m_p_s.y) - (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level), 0.0);
        }
        else
        {
            _14200 = -1.0;
        }
        float m_z_bed = _14200;
        float3 param_77 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
        float3 param_78 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
        float param_79 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
        float3 param_80 = (*spvDescriptorSet3.material).m_pathtraced_scattering;
        float3 param_81 = float3((*spvDescriptorSet3.material).m_sediment_scattering);
        float param_82 = (*spvDescriptorSet3.material).m_pathtraced_scattering_anisotropy;
        float2 param_83 = gl_FragCoord.xy;
        float param_84 = (*spvDescriptorSet1.scene_data_block).data.time;
        float _14258 = m_water_jitter(param_83, param_84);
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
        float param_96 = _14258;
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
        float3 _14304 = m_water_clear_through_ex(spvDescriptorSet1.color_buffer, spvDescriptorSet1.depth_buffer, param_85, param_86, param_87, param_88, param_89, param_90, param_91, param_92, param_93, param_94, param_95, param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet1.directional_shadow_atlas, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP);
        float3 m_seen = param_102;
        float3 m_bed_p = param_103;
        float m_sun_share = param_104;
        float3 m_amb = param_105;
        m_base_rgb = _14304;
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
                float _14394 = m_water_jitter(param_120, param_121);
                float3 param_122 = m_p_s;
                float3 param_123 = m_t_w;
                float param_124 = distance(m_p_s, m_bed_p);
                float param_125 = m_lvl;
                float3 param_126 = m_st_w;
                float3 param_127 = m_water_medium_scattering(param_114, param_115, param_116);
                float param_128 = m_water_medium_g(param_117, param_118, param_119);
                float param_129 = _14394;
                m_base_rgb += m_water_lamp_beams(param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, (*spvDescriptorSet3.material));
            }
        }
        if (((*spvDescriptorSet3.material).m_caustics_on != 0u) && (m_sun_share > 0.0))
        {
            float3 m_r = (*spvDescriptorSet3.material).m_underwater_sun_direction;
            float m_z = fast::max((read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level) - m_bed_p.y, 0.0);
            float3 m_l = (m_bed_p + (m_r * ((*spvDescriptorSet3.material).m_caustics_ref_depth - (m_z / fast::max(-m_r.y, 0.0500000007450580596923828125))))) - (*spvDescriptorSet3.material).m_caustics_origin;
            float2 m_cuv = ((float2(dot(m_l, (*spvDescriptorSet3.material).m_caustics_right), dot(m_l, float3((*spvDescriptorSet3.material).m_caustics_up))) / float2((*spvDescriptorSet3.material).m_caustics_half_extent)) * 0.5) + float2(0.5);
            bool _14473 = all(m_cuv > float2(0.0));
            bool _14479;
            if (_14473)
            {
                _14479 = all(m_cuv < float2(1.0));
            }
            else
            {
                _14479 = _14473;
            }
            if (_14479)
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
    bool _14581 = (*spvDescriptorSet3.material).m_bubble_strength > 0.0;
    bool _14587;
    if (_14581)
    {
        _14587 = in.m_v_state.y < 0.5;
    }
    else
    {
        _14587 = _14581;
    }
    bool _14598;
    if (_14587)
    {
        _14598 = inv_view_matrix[3].y > (read_model_matrix[3].y + (*spvDescriptorSet3.material).m_water_level);
    }
    else
    {
        _14598 = _14587;
    }
    if (_14598)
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
    float3 _14775;
    if (m_water_raster_lit((*spvDescriptorSet3.material)))
    {
        _14775 = m_open_unlit / float3(3.1415927410125732421875);
    }
    else
    {
        _14775 = float3(0.0);
    }
    float3 m_sun_body = _14775;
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
        float4 _14827 = m_water_raster_reflect_ex(param_136, param_137, param_138, param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_raster_sky_panorama);
        m_sun_body = param_144;
        m_sun_glint = param_145;
        m_sun_a2 = param_146;
        float3 m_sky_part = param_147;
        float m_sky_f = param_148;
        m_refl = _14827;
        if ((*spvDescriptorSet3.material).m_screen_reflections != 0u)
        {
            if ((*spvDescriptorSet3.material).m_raster_reflections != 0u)
            {
                float2 param_149 = gl_FragCoord.xy;
                float param_150 = (*spvDescriptorSet1.scene_data_block).data.time;
                float _14850 = m_water_jitter(param_149, param_150);
                float4 param_151 = m_refl;
                float3 param_152 = m_sky_part;
                float param_153 = m_sky_f;
                float3 param_154 = m_n;
                float3 param_155 = vertex0;
                float param_156 = _14850;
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
                float _14882 = m_water_jitter(param_161, param_162);
                float4 param_163 = m_refl;
                float3 param_164 = m_n;
                float3 param_165 = vertex0;
                float2 param_166 = screen_uv;
                float param_167 = m_mirror;
                float param_168 = _14882;
                float4x4 param_169 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
                float4x4 param_170 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
                float param_171 = 1.0 / (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
                m_refl = m_water_screen_reflect(spvDescriptorSet1.color_buffer, spvDescriptorSet1.depth_buffer, param_163, param_164, param_165, param_166, param_167, param_168, param_169, param_170, param_171, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP);
            }
        }
    }
    frag_to_light.m_wr_sun_body = m_sun_body;
    frag_to_light.m_v_wave_through = 1.0;
    bool _14919 = ((*spvDescriptorSet3.material).m_wave_shadows != 0u) && ((*spvDescriptorSet3.material).m_raster_reflections != 0u);
    bool _14925;
    if (_14919)
    {
        _14925 = in.m_v_state.y < 0.5;
    }
    else
    {
        _14925 = _14919;
    }
    if (_14925)
    {
        float3 m_to_sun = -fast::normalize((*spvDescriptorSet3.material).m_raster_sun_travel);
        float3 m_to_eye = fast::normalize(inv_view_matrix[3].xyz - (inv_view_matrix * float4(vertex0, 1.0)).xyz);
        float m_nh = dot(m_sun_glint.xyz, fast::normalize(m_to_sun + m_to_eye));
        bool _14958 = m_sun_glint.w > 0.0;
        bool _14966;
        if (_14958)
        {
            _14966 = dot(m_sun_glint.xyz, m_to_sun) > 0.0;
        }
        else
        {
            _14966 = _14958;
        }
        bool _14969 = _14966 && (m_nh > 0.0);
        bool _14983;
        if (_14969)
        {
            _14983 = (1.0 - (m_nh * m_nh)) < (((7.0 * m_sun_a2) * m_nh) * m_nh);
        }
        else
        {
            _14983 = _14969;
        }
        bool m_glitters = _14983;
        bool _14991 = ((m_foam * m_water_a) + m_wet_a) > 0.0040000001899898052215576171875;
        bool _14998;
        if (!_14991)
        {
            _14998 = dot(m_sun_body, float3(1.0)) > 9.9999997473787516355514526367188e-05;
        }
        else
        {
            _14998 = _14991;
        }
        bool m_lit = _14998;
        bool _15001 = m_to_sun.y > 0.00999999977648258209228515625;
        bool _15007;
        if (_15001)
        {
            _15007 = m_glitters || m_lit;
        }
        else
        {
            _15007 = _15001;
        }
        if (_15007)
        {
            float3 m_p0 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
            float m_base_y = read_model_matrix[3].y;
            float m_reach = fast::min(2.5 / m_to_sun.y, 25.0);
            float m_inside = 0.0;
            float2 param_172 = m_p0.xz;
            bool _15035 = m_in_wake(param_172, (*spvDescriptorSet3.material));
            bool _15048;
            if (!_15035)
            {
                float2 param_173 = m_p0.xz + (m_to_sun.xz * m_reach);
                _15048 = m_in_wake(param_173, (*spvDescriptorSet3.material));
            }
            else
            {
                _15048 = _15035;
            }
            float _15049;
            if (_15048)
            {
                _15049 = (*spvDescriptorSet3.material).m_wake_top;
            }
            else
            {
                _15049 = 0.0;
            }
            float m_top = (*spvDescriptorSet3.material).m_surface_top + _15049;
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
    float _15290;
    if (m_a0 < 0.99989998340606689453125)
    {
        _15290 = fast::clamp((1.0 - m_refl.w) / (1.0 - m_a0), 0.0, 1.0);
    }
    else
    {
        _15290 = 1.0;
    }
    float m_through = _15290;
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
    float _15481;
    if (sc_bake_pass(draw_call))
    {
        float param_183 = gl_FragCoord.z;
        float4x4 param_184 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        _15481 = bake_margin_depth(param_183, param_184);
    }
    else
    {
        _15481 = gl_FragCoord.z;
    }
    out.gl_FragDepth = _15481;
    if (sc_bake_pass(draw_call))
    {
        out.albedo_output_buffer = bake_output0;
        out.normal_output_buffer = bake_output1;
        out.orm_output_buffer = bake_output2;
        out.emission_output_buffer = bake_output3;
        depth_output_buffer = -vertex0.z;
        out.depth_output_buffer.x = depth_output_buffer;
        return out;
    }
    float3 _15513 = float3(albedo);
    out.albedo_output_buffer.x = _15513.x;
    out.albedo_output_buffer.y = _15513.y;
    out.albedo_output_buffer.z = _15513.z;
    out.albedo_output_buffer.w = float(alpha);
    float3 _15527 = (float3(normal) * 0.5) + float3(0.5);
    out.normal_output_buffer.x = _15527.x;
    out.normal_output_buffer.y = _15527.y;
    out.normal_output_buffer.z = _15527.z;
    out.normal_output_buffer.w = 0.0;
    depth_output_buffer = -vertex0.z;
    out.orm_output_buffer.x = float(ao);
    out.orm_output_buffer.y = float(roughness);
    out.orm_output_buffer.z = float(metallic);
    out.orm_output_buffer.w = float(sss_strength);
    float3 _15551 = float3(emission);
    out.emission_output_buffer.x = _15551.x;
    out.emission_output_buffer.y = _15551.y;
    out.emission_output_buffer.z = _15551.z;
    out.emission_output_buffer.w = 0.0;
    out.depth_output_buffer.x = depth_output_buffer;
    return out;
}

