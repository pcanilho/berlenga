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

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;
constant uint pso_sc_packed_1_tmp [[function_constant(1)]];
constant uint pso_sc_packed_1 = is_function_constant_defined(pso_sc_packed_1_tmp) ? pso_sc_packed_1_tmp : 0u;
constant float pso_sc_packed_2_tmp [[function_constant(2)]];
constant float pso_sc_packed_2 = is_function_constant_defined(pso_sc_packed_2_tmp) ? pso_sc_packed_2_tmp : 2.0;
constant uint pso_sc_packed_3_tmp [[function_constant(4)]];
constant uint pso_sc_packed_3 = is_function_constant_defined(pso_sc_packed_3_tmp) ? pso_sc_packed_3_tmp : 0u;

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

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct MaterialUniforms
{
    float3 m_base_color;
    float3 m_tip_color;
    float3 m_dry_color;
    float3 m_rt_thin_caster_light;
    float2 m_fallback_wind;
    float m_wind_response;
    float m_view_facing;
    float4 m_fade_band;
    float m_canopy_height;
    float4 m_ring_band;
    float4 m_ground_data_rect;
    float m_dormant;
    float m_season_height;
    float4 m_lodge_rect;
    float m_fairy_rings;
    float m_snowmelt;
    float2 m_melt_band0;
    float4 m_melt_bands[16];
    float4 m_flood_rect;
    float m_terracettes;
    float m_deer_beds;
    float m_deer_bed_day;
    float4 m_trample_rect;
    float4 m_burn_flush_rect;
    float4 m_graze_rect;
    float m_graze_height;
    float4 m_mow_rect;
    uint m_climate_bare;
    uint m_terrain_climate_rect;
    uint m_weather_climate;
    uint m_terrain_frost_rect;
    uint m_weather_climate_july;
    uint m_terrain_bank_relief;
    uint m_terrain_geology_rect;
    uint m_weather_contact_rect;
    uint m_weather_spray_rect;
    uint m_weather_wet_lies;
    uint m_weather_contact_lies;
    uint m_weather_frost_lies;
    uint m_weather_spray_lies;
    uint m_fire_wind_rect;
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
    uint m_ground_deform_rect;
    uint m_ground_deform_near_rect;
    uint m_plant_mud_lies;
    uint m_ground_wear_rect;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
    float m_color_variation;
    float m_fibre_shading;
    float m_blade_arch;
    uint m_blade_state;
    float2 m_shadow_thin;
    uint m_fire_char_rect;
    float m_dryness;
    float m_sward_lai;
    float m_overstory_lai;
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
    float pad[2];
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

struct LightmapCapture
{
    float4 sh[9];
};

struct LightmapCaptures
{
    LightmapCapture data[1];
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

constant bool sc_emulate_point_size_tmp [[function_constant(3)]];
constant bool sc_emulate_point_size = is_function_constant_defined(sc_emulate_point_size_tmp) ? sc_emulate_point_size_tmp : false;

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

constant uint _779 = {};

struct spvDescriptorSetBuffer0
{
    sampler shadow_sampler [[id(0)]];
    const device OmniLights* __restrict omni_lights [[id(1)]];
    const device SpotLights* __restrict spot_lights [[id(2)]];
    const device AreaLights* __restrict area_lights [[id(3)]];
    const device ReflectionProbeData* __restrict reflections [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    const device Lightmaps* __restrict lightmaps [[id(6)]];
    const device LightmapCaptures* __restrict lightmap_captures [[id(7)]];
    texture2d<float> decal_atlas [[id(8)]];
    texture2d<float> decal_atlas_srgb [[id(9)]];
    const device Decals* __restrict decals [[id(10)]];
    const device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(11)]];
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
    const device InstanceDataBuffer* __restrict instances [[id(1)]];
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
    texture3d<float> volumetric_fog_texture [[id(38)]];
    texture2d_array<float> volumetric_fog_noise [[id(39)]];
    texture2d<float> ao_buffer [[id(40)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(41)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(42)]];
    constant void* _m43_pad [[id(43)]];
    const device PageFeedbackBuffer* __restrict page_feedback_buffer [[id(44)]];
    texture2d<float> screen_space_shadow [[id(45)]];
};

struct spvDescriptorSetBuffer2
{
    const device Transforms* __restrict transforms [[id(0)]];
    const device InstanceStates* __restrict instance_states [[id(1)]];
    const device AssemblyParts* __restrict assembly_parts [[id(2)]];
};

struct spvDescriptorSetBuffer3
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_ground_data_map [[id(1)]];
    texture2d<float> m_lodge_map [[id(2)]];
    texture2d<float> m_flood_map [[id(3)]];
    texture2d<float> m_trample_map [[id(4)]];
    texture2d<float> m_burn_flush_map [[id(5)]];
    texture2d<float> m_graze_map [[id(6)]];
    texture2d<float> m_mow_map [[id(7)]];
    texture2d<float> m_mow_state [[id(8)]];
    texture2d<float> m_terrain_climate_map [[id(9)]];
    texture2d<float> m_terrain_frost_map [[id(10)]];
    texture2d<float> m_terrain_geology_map [[id(11)]];
    texture2d<float> m_weather_state_map [[id(12)]];
    texture2d<float> m_weather_contact_map [[id(13)]];
    texture2d<float> m_weather_frost_map [[id(14)]];
    texture2d<float> m_weather_spray_map [[id(15)]];
    texture2d<float> m_fire_wind_map [[id(16)]];
    texture2d<float> m_weather_wind_map [[id(17)]];
    texture2d<float> m_weather_gusts [[id(18)]];
    texture2d<float> m_weather_shelter_map [[id(19)]];
    texture2d<float> m_weather_terrain_map [[id(20)]];
    texture2d<float> m_ground_deform_map [[id(21)]];
    texture2d<float> m_ground_deform_near_map [[id(22)]];
    texture2d<float> m_ground_wet_map [[id(23)]];
    texture2d<float> m_ground_wear_map [[id(24)]];
    texture2d<float> m_snow_map [[id(25)]];
    texture2d<float> m_snow_catch_map [[id(26)]];
    texture2d<float> m_snow_world_map [[id(27)]];
    texture2d<float> m_fire_state_map [[id(28)]];
    texture2d<float> m_fire_char_map [[id(29)]];
};

constant spvUnsafeArray<float, 16> _1759 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float2 uv_interp [[user(locn3)]];
    float2 uv2_interp [[user(locn4)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float3 m_v_cut [[user(locn15)]];
    float m_v_dry [[user(locn16)]];
    float m_v_fairy_dead [[user(locn17)]];
    float m_v_flush [[user(locn18)]];
    float m_v_frost [[user(locn19)]];
    float m_v_graze [[user(locn20)]];
    float m_v_hay [[user(locn21)]];
    float m_v_light [[user(locn22)]];
    float3 m_v_melt [[user(locn23)]];
    float m_v_salt [[user(locn24)]];
    float m_v_snow [[user(locn25)]];
    float m_v_soft [[user(locn26)]];
    float m_v_t [[user(locn27)]];
    float3 m_v_tint [[user(locn28)]];
    float m_v_trod [[user(locn29)]];
    float2 m_v_wash [[user(locn30)]];
    float m_v_wet [[user(locn31)]];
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
bool sc_camera_cutout_off()
{
    return (sc_packed_3() & 32u) != 0u;
}

static inline __attribute__((always_inline))
float m_camera_cutout_weight(thread const float3& m_p_world, thread const float3& m_p_target, thread const float3& m_p_axis, thread const float& m_p_radius, thread const float& m_p_floor)
{
    float3 m_q = m_p_world - m_p_target;
    float m_rel = dot(m_q, m_p_axis);
    float m_d = length(m_q - (m_p_axis * m_rel));
    return ((1.0 - smoothstep(0.699999988079071044921875 * m_p_radius, m_p_radius, m_d)) * (1.0 - smoothstep(-1.5, -0.5, m_rel))) * smoothstep(m_p_floor, m_p_floor + 0.300000011920928955078125, m_p_world.y);
}

static inline __attribute__((always_inline))
bool m_camera_cutout_discard(thread const float3& m_p_world, thread const float4x4& m_p_inv_view, thread const float4x4& m_p_projection, thread const float2& m_p_frag, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    bool _1674;
    if (!false)
    {
        _1674 = !(!sc_camera_cutout_off());
    }
    else
    {
        _1674 = false;
    }
    if (_1674)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1700;
    if (m_p_projection[3].w == 1.0)
    {
        _1700 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1700 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1700;
    float3 param = m_p_world;
    float3 param_1 = m_target;
    float3 param_2 = fast::normalize(m_axis);
    float param_3 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout])[3u];
    float param_4 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout_floor])[0u];
    float m_w = m_camera_cutout_weight(param, param_1, param_2, param_3, param_4);
    if (m_w <= 0.0)
    {
        return false;
    }
    int2 m_b = int2(m_p_frag) & int2(3);
    return m_w > ((_1759[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
float m_grass_unpack_half(thread const float& m_v)
{
    return fast::clamp((fract(m_v) - 0.0500000007450580596923828125) / 0.89999997615814208984375, 0.0, 1.0) * 0.100000001490116119384765625;
}

static inline __attribute__((always_inline))
float m_grass_unpack_salt(thread const float& m_v)
{
    return floor(m_v) / 255.0;
}

static inline __attribute__((always_inline))
float3 m_vegetation_light_tint(thread float3& m_c, thread const float& m_light)
{
    float m_shade = 1.0 - fast::clamp(m_light, 0.0, 1.0);
    float m_sun = smoothstep(1.0, 1.2999999523162841796875, m_light);
    m_c *= mix(float3(1.0), float3(0.7200000286102294921875, 0.85000002384185791015625, 0.839999973773956298828125), float3(m_shade));
    return mix(m_c, m_c * float3(1.12000000476837158203125, 1.0499999523162841796875, 0.7400000095367431640625), float3(m_sun));
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _1866 = any(m_uv < float2(0.0));
    bool _1873;
    if (!_1866)
    {
        _1873 = any(m_uv > float2(1.0));
    }
    else
    {
        _1873 = _1866;
    }
    if (_1873)
    {
        return float4(0.0);
    }
    float4 m_s = m_fire_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    return float4(m_s.x, m_s.y, (m_s.z * m_s.z) * 32.0, (m_s.w * m_s.w) * 48.0);
}

static inline __attribute__((always_inline))
float m_fire_ash_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_char_map, sampler SAMPLER_LINEAR_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _1801 = any(m_uv < float2(0.0));
    bool _1808;
    if (!_1801)
    {
        _1808 = any(m_uv > float2(1.0));
    }
    else
    {
        _1808 = _1801;
    }
    if (_1808)
    {
        return 0.0;
    }
    float3 m_c = m_fire_char_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).xyz;
    return fast::clamp((m_c.y - 0.02999999932944774627685546875) / 0.319999992847442626953125, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float4 m_grass_ground_mud(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_wet_map)
{
    if (!(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_plant_mud_lies])[0u]) != 0u))
    {
        return float4(0.0);
    }
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    bool _1926 = m_ts.x < 5;
    bool _1933;
    if (!_1926)
    {
        _1933 = m_ts.y < 2;
    }
    else
    {
        _1933 = _1926;
    }
    if (_1933)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _1953 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _1971;
    if (!_1953)
    {
        _1971 = abs(m_ground_wet_map.read(uint2(int2(4, m_ts.y - 1)), 0).w - 6.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _1971 = _1953;
    }
    bool _1978;
    if (!_1971)
    {
        _1978 = m_r.z <= 0.0;
    }
    else
    {
        _1978 = _1971;
    }
    if (_1978)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_p_xz - m_r.xy) / float2(m_r.z);
    bool _1993 = any(m_uv < float2(0.0));
    bool _2000;
    if (!_1993)
    {
        _2000 = any(m_uv > float2(1.0));
    }
    else
    {
        _2000 = _1993;
    }
    if (_2000)
    {
        return float4(0.0);
    }
    int m_blocks = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _2016 = m_ts.x > m_k;
        bool _2036;
        if (_2016)
        {
            _2036 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _2036 = _2016;
        }
        m_blocks += int(_2036);
    }
    bool _2047 = m_ts.x > 5;
    bool _2064;
    if (_2047)
    {
        _2064 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _2064 = _2047;
    }
    bool _2069 = m_ts.x > 6;
    bool _2086;
    if (_2069)
    {
        _2086 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _2086 = _2069;
    }
    bool _2091 = m_ts.x > 7;
    bool _2108;
    if (_2091)
    {
        _2108 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _2108 = _2091;
    }
    int m_at = (((m_blocks - 1) - int(_2064)) - int(_2086)) - int(_2108);
    float m_rows = float((m_ts.y - 1) / m_blocks);
    float m_v = fast::clamp(m_uv.y * m_rows, 0.5, m_rows - 0.5) + (float(m_at) * m_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_uv.x, m_v / float(m_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float m_grass_mud_apply(thread const float4& m_p_mud, thread const float3& m_p_w, thread const float& m_p_up, thread float3& m_r_albedo)
{
    if (m_p_mud.x <= 0.0)
    {
        return 0.0;
    }
    float m_reach = mix(0.119999997317790985107421875, 0.449999988079071044921875, m_p_mud.x);
    float m_m = m_p_mud.x * (1.0 - smoothstep(0.300000011920928955078125 * m_reach, m_reach, m_p_up));
    float m_speck = fract(sin(dot(floor(m_p_w * 160.0), float3(12.98980045318603515625, 78.233001708984375, 37.71900177001953125))) * 43758.546875);
    float m_cover = smoothstep(m_speck - 0.1500000059604644775390625, m_speck + 0.1500000059604644775390625, 1.2999999523162841796875 * m_m);
    m_r_albedo = mix(m_r_albedo, m_p_mud.yzw * 0.800000011920928955078125, float3(m_cover));
    return m_cover;
}

static inline __attribute__((always_inline))
float3 m_fire_glow_color(thread const float& m_g)
{
    return float3(1.0, 0.319999992847442626953125 * m_g, (0.0599999986588954925537109375 * m_g) * m_g) * m_g;
}

static inline __attribute__((always_inline))
bool sc_disable_fog()
{
    return ((sc_packed_0() >> uint(5)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_fog_aerial_perspective()
{
    return ((sc_packed_0() >> uint(7)) & 1u) != 0u;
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
    float2 _598;
    if (n.z >= 0.0)
    {
        _598 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _598 = oct_wrap(param);
    }
    n.x = _598.x;
    n.y = _598.y;
    float3 _613 = n;
    float2 _618 = (_613.xy * 0.5) + float2(0.5);
    n.x = _618.x;
    n.y = _618.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _630 = vec3_to_oct(param);
    float2 uv = _630;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
bool sc_use_fog_sun_scatter()
{
    return ((sc_packed_0() >> uint(8)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_packed_1()
{
    return pso_sc_packed_1;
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
uint sc_directional_lights(thread const uint& bound)
{
    uint option = (sc_packed_1() >> uint(20)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
bool sc_use_depth_fog()
{
    return ((sc_packed_0() >> uint(6)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_fog_height_density()
{
    return ((sc_packed_0() >> uint(9)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float4 fog_process(thread const float3& vertex0, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
{
    float3 fog_color = float3(scene_data_block.data.fog_light_color);
    if (sc_use_fog_aerial_perspective())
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
    if (sc_use_fog_sun_scatter())
    {
        float4 sun_scatter = float4(0.0);
        float sun_total = 0.0;
        float3 view = fast::normalize(vertex0);
        uint param_2 = scene_data_block.data.directional_light_count;
        uint directional_lights_count = sc_directional_lights(param_2);
        for (uint i = 0u; i < directional_lights_count; i++)
        {
            float3 light_color = float3(directional_lights.data[i].color) * directional_lights.data[i].energy;
            float light_amount = powr(fast::max(dot(view, float3(directional_lights.data[i].direction)), 0.0), 8.0);
            fog_color += ((light_color * light_amount) * scene_data_block.data.fog_sun_scatter);
        }
    }
    float fog_amount = 0.0;
    if (sc_use_depth_fog())
    {
        float fog_z = smoothstep(scene_data_block.data.fog_depth_begin, scene_data_block.data.fog_depth_end, length(vertex0));
        float fog_quad_amount = powr(fog_z, scene_data_block.data.fog_depth_curve) * scene_data_block.data.fog_density;
        fog_amount = fog_quad_amount;
    }
    else
    {
        fog_amount = 1.0 - exp(fast::min(0.0, (-length(vertex0)) * scene_data_block.data.fog_density));
    }
    if (sc_use_fog_height_density())
    {
        float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
        float y = (inv_view_matrix * float4(vertex0, 1.0)).y;
        if (scene_data_block.data.fog_height_falloff > 0.0)
        {
            float dist = length(vertex0);
            float cam_y = inv_view_matrix[3].y;
            float s = fast::min(scene_data_block.data.fog_height_start, dist);
            float _7759;
            if (dist > 0.0)
            {
                _7759 = s / dist;
            }
            else
            {
                _7759 = 0.0;
            }
            float y_s = mix(cam_y, y, _7759);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _7781;
            if (u < 0.001000000047497451305389404296875)
            {
                _7781 = 1.0 - (0.5 * u);
            }
            else
            {
                _7781 = (1.0 - exp(-u)) / u;
            }
            float g = _7781;
            float tau = ((fast::max(scene_data_block.data.fog_height_density, 0.0) * (dist - s)) * exp(fast::min((-k) * (fast::min(y_s, y) - scene_data_block.data.fog_height), 60.0))) * g;
            if (sc_use_depth_fog())
            {
                fog_amount = fast::max(fog_amount, 1.0 - exp(-tau));
            }
            else
            {
                fog_amount = 1.0 - exp(-((dist * scene_data_block.data.fog_density) + tau));
            }
            return float4(fog_color, fog_amount);
        }
        float y_dist = y - scene_data_block.data.fog_height;
        float vfog_amount = 1.0 - exp(fast::min(0.0, y_dist * scene_data_block.data.fog_height_density));
        fog_amount = fast::max(vfog_amount, fog_amount);
    }
    return float4(fog_color, fog_amount);
}

static inline __attribute__((always_inline))
bool sc_use_volumetric_fog()
{
    return ((sc_packed_1() >> uint(31)) & 1u) != 0u;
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
    int3 _7398 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_7398.xy), uint(_7398.z), 0).xy;
    int3 _7419 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_7419.xy), uint(_7419.z), 0).x;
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
float4 volumetric_fog_process(thread const float2& screen_uv, thread const float& z, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, thread float4& gl_FragCoord, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise)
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
uint sc_decals(thread const uint& bound)
{
    if (((sc_packed_1() >> uint(22)) & 1u) != 0u)
    {
        return bound;
    }
    else
    {
        return 0u;
    }
}

static inline __attribute__((always_inline))
bool sc_decal_use_mipmaps()
{
    return ((sc_packed_0() >> uint(3)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_scene_roughness_limiter_enabled()
{
    return ((sc_packed_0() >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1572 = any(uv < float2(0.0));
    bool _1579;
    if (!_1572)
    {
        _1579 = any(uv > float2(1.0));
    }
    else
    {
        _1579 = _1572;
    }
    if (_1579)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    if (cloud_sky_data.info.x < 0.5)
    {
        return 1.0;
    }
    float3 param = p_world;
    float param_1 = p_cam.y;
    float3 param_2 = p_cam;
    float param_3 = p_cam.y;
    return fast::min(cloud_sky_visibility(param, param_1, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture) / fast::max(cloud_sky_visibility(param_2, param_3, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture), 0.0199999995529651641845703125), 1.0);
}

static inline __attribute__((always_inline))
bool sc_scene_use_reflection_cubemap()
{
    return ((sc_packed_0() >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_lightmap_bicubic_filter()
{
    return ((sc_packed_0() >> uint(10)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float w0(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * ((a * ((-a) + 3.0)) - 3.0)) + 1.0);
}

static inline __attribute__((always_inline))
float w1(thread const float& a)
{
    return 0.16666667163372039794921875 * (((a * a) * ((3.0 * a) - 6.0)) + 4.0);
}

static inline __attribute__((always_inline))
float g0(thread const float& a)
{
    float param = a;
    float param_1 = a;
    return w0(param) + w1(param_1);
}

static inline __attribute__((always_inline))
float w2(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * ((a * (((-3.0) * a) + 3.0)) + 3.0)) + 1.0);
}

static inline __attribute__((always_inline))
float w3(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * a) * a);
}

static inline __attribute__((always_inline))
float g1(thread const float& a)
{
    float param = a;
    float param_1 = a;
    return w2(param) + w3(param_1);
}

static inline __attribute__((always_inline))
float h0(thread const float& a)
{
    float param = a;
    float param_1 = a;
    float param_2 = a;
    return (-1.0) + (w1(param) / (w0(param_1) + w1(param_2)));
}

static inline __attribute__((always_inline))
float h1(thread const float& a)
{
    float param = a;
    float param_1 = a;
    float param_2 = a;
    return 1.0 + (w3(param) / (w2(param_1) + w3(param_2)));
}

static inline __attribute__((always_inline))
float4 textureArray_bicubic(texture2d_array<float> tex, thread float3& uv, thread const float2& texture_size, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 texel_size = float2(1.0) / texture_size;
    float3 _1041 = uv;
    float2 _1046 = (_1041.xy * texture_size) + float2(0.5);
    uv.x = _1046.x;
    uv.y = _1046.y;
    float2 iuv = floor(uv.xy);
    float2 fuv = fract(uv.xy);
    float param = fuv.x;
    float g0x = g0(param);
    float param_1 = fuv.x;
    float g1x = g1(param_1);
    float param_2 = fuv.x;
    float h0x = h0(param_2);
    float param_3 = fuv.x;
    float h1x = h1(param_3);
    float param_4 = fuv.y;
    float h0y = h0(param_4);
    float param_5 = fuv.y;
    float h1y = h1(param_5);
    float2 p0 = (float2(iuv.x + h0x, iuv.y + h0y) - float2(0.5)) * texel_size;
    float2 p1 = (float2(iuv.x + h1x, iuv.y + h0y) - float2(0.5)) * texel_size;
    float2 p2 = (float2(iuv.x + h0x, iuv.y + h1y) - float2(0.5)) * texel_size;
    float2 p3 = (float2(iuv.x + h1x, iuv.y + h1y) - float2(0.5)) * texel_size;
    float param_6 = fuv.y;
    float3 _1156 = float3(p0, uv.z);
    float3 _1168 = float3(p1, uv.z);
    float param_7 = fuv.y;
    float3 _1186 = float3(p2, uv.z);
    float3 _1198 = float3(p3, uv.z);
    return (((tex.sample(SAMPLER_LINEAR_CLAMP, _1156.xy, uint(rint(_1156.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1168.xy, uint(rint(_1168.z))) * g1x)) * g0(param_6)) + (((tex.sample(SAMPLER_LINEAR_CLAMP, _1186.xy, uint(rint(_1186.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1198.xy, uint(rint(_1198.z))) * g1x)) * g1(param_7));
}

static inline __attribute__((always_inline))
bool sc_use_ssao()
{
    return (sc_packed_3() & 2u) != 0u;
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
uint sc_reflection_probes(thread const uint& bound)
{
    uint option = (sc_packed_1() >> uint(18)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const float3& ref_vec, thread const float3& normal, thread const float& roughness, thread const float3& ambient_light, thread float4& ambient_accum, thread float4& reflection_accum, constant SceneDataBlock& scene_data_block, const device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float3 box_extents = float3(reflections.data[ref_index].box_extents);
    float3 local_pos = (reflections.data[ref_index].local_matrix * float4(vertex0, 1.0)).xyz;
    if (any(abs(local_pos) > box_extents))
    {
        return;
    }
    float blend = 1.0;
    if (reflections.data[ref_index].blend_distance != 0.0)
    {
        float3 axis_blend_distance = fast::min(float3(reflections.data[ref_index].blend_distance), box_extents);
        float3 blend_axes_highp = (abs(local_pos) - box_extents) + axis_blend_distance;
        float3 blend_axes = blend_axes_highp / axis_blend_distance;
        blend_axes = fast::clamp(float3(1.0) - blend_axes, float3(0.0), float3(1.0));
        blend = powr((blend_axes.x * blend_axes.y) * blend_axes.z, 2.0);
    }
    float2 border_size = scene_data_block.data.reflection_atlas_border_size;
    bool _6567 = reflections.data[ref_index].intensity > 0.0;
    bool _6573;
    if (_6567)
    {
        _6573 = reflection_accum.w < 1.0;
    }
    else
    {
        _6573 = _6567;
    }
    if (_6573)
    {
        float3 local_ref_vec = (reflections.data[ref_index].local_matrix * float4(ref_vec, 0.0)).xyz;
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
        float reflection_blend = fast::max(0.0, blend - reflection_accum.w);
        float roughness_lod = sqrt(roughness) * 7.0;
        float3 param = local_ref_vec;
        float2 param_1 = border_size;
        float2 reflection_uv = vec3_to_oct_with_border(param, param_1);
        float3 _6664 = float3(reflection_uv, reflections.data[ref_index].index);
        float3 _6679 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _6664.xy, uint(rint(_6664.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 reflection;
        reflection.x = _6679.x;
        reflection.y = _6679.y;
        reflection.z = _6679.z;
        reflection.w = reflection_blend;
        float _6689 = reflection.w;
        float4 _6690 = reflection;
        float3 _6692 = _6690.xyz * _6689;
        reflection.x = _6692.x;
        reflection.y = _6692.y;
        reflection.z = _6692.z;
        reflection_accum += reflection;
    }
    if (ambient_accum.w >= 1.0)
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
            float3 local_amb_vec = (reflections.data[ref_index].local_matrix * float4(normal, 0.0)).xyz;
            float ambient_blend = fast::max(0.0, blend - ambient_accum.w);
            float roughness_lod_1 = 7.0;
            float3 param_2 = local_amb_vec;
            float2 param_3 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_2, param_3);
            float3 _6750 = float3(ambient_uv, reflections.data[ref_index].index);
            float3 _6759 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _6750.xy, uint(rint(_6750.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(4.2535293329816107476463022935565e+37));
            float4 ambient_out;
            ambient_out.x = _6759.x;
            ambient_out.y = _6759.y;
            ambient_out.z = _6759.z;
            ambient_out.w = ambient_blend;
            float _6769 = ambient_out.w;
            float4 _6770 = ambient_out;
            float3 _6772 = _6770.xyz * _6769;
            ambient_out.x = _6772.x;
            ambient_out.y = _6772.y;
            ambient_out.z = _6772.z;
            ambient_accum += ambient_out;
            break;
        }
        case 2u:
        {
            float ambient_blend_1 = fast::max(0.0, blend - ambient_accum.w);
            float4 ambient_out_1;
            ambient_out_1.x = reflections.data[ref_index].ambient[0];
            ambient_out_1.y = reflections.data[ref_index].ambient[1];
            ambient_out_1.z = reflections.data[ref_index].ambient[2];
            ambient_out_1.w = ambient_blend_1;
            float _6802 = ambient_out_1.w;
            float4 _6803 = ambient_out_1;
            float3 _6805 = _6803.xyz * _6802;
            ambient_out_1.x = _6805.x;
            ambient_out_1.y = _6805.y;
            ambient_out_1.z = _6805.z;
            ambient_accum += ambient_out_1;
            break;
        }
    }
}

static inline __attribute__((always_inline))
float3 F0(thread const float& metallic, thread const float& specular, thread const float3& albedo)
{
    float dielectric = (0.1599999964237213134765625 * specular) * specular;
    return mix(float3(dielectric), albedo, float3(metallic));
}

static inline __attribute__((always_inline))
bool sc_directional_light_blend_split(thread const uint& i)
{
    return ((sc_packed_1() >> (23u + i)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_directional_soft_shadow_samples()
{
    return (sc_packed_1() >> uint(0)) & 63u;
}

static inline __attribute__((always_inline))
float quick_hash(thread const float2& pos)
{
    return fract(52.98291778564453125 * fract(dot(pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
float sample_directional_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_directional_soft_shadow_samples() == 0u)
    {
        float4 _3911 = float4(pos, depth, 1.0);
        float4 _3914 = _3911;
        _3914.z = _3911.w;
        return shadow.sample_compare(shadow_sampler, _3914.xy / _3914.z, _3911.z / _3914.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(); i++)
    {
        float4 _3980 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _3983 = _3980;
        _3983.z = _3980.w;
        avg += shadow.sample_compare(shadow_sampler, _3983.xy / _3983.z, _3980.z / _3983.z);
    }
    return avg * (1.0 / float(sc_directional_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
bool sc_use_screen_space_shadows()
{
    return (sc_packed_3() & 4u) != 0u;
}

static inline __attribute__((always_inline))
float blur_shadow(thread const float& shadow)
{
    return shadow;
}

static inline __attribute__((always_inline))
bool sc_use_light_soft_shadows()
{
    return ((sc_packed_0() >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    bool _1257 = cloud_sky_data.info.x < 0.5;
    bool _1265;
    if (!_1257)
    {
        _1265 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1265 = _1257;
    }
    if (_1265)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1283 = any(uv < float2(0.0));
    bool _1290;
    if (!_1283)
    {
        _1290 = any(uv > float2(1.0));
    }
    else
    {
        _1290 = _1283;
    }
    if (_1290)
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
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _1438 = all(uv >= float2(0.0));
    bool _1444;
    if (_1438)
    {
        _1444 = all(uv <= float2(1.0));
    }
    else
    {
        _1444 = _1438;
    }
    bool inside = _1444;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1457;
        if (inside)
        {
            _1457 = proj.xyz * proj.w;
        }
        else
        {
            _1457 = float3(1.0);
        }
        return _1457;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1477;
    if (inside)
    {
        _1477 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1477 = 1.0;
    }
    float far_w = _1477;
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
    return mix(near, float3(cloud_far_sun(param, param_1, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture) * proj.w), float3(far_w));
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
    bool _6857 = any(uvw.xy < float2(0.0));
    bool _6865;
    if (!_6857)
    {
        _6865 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _6865 = _6857;
    }
    bool _6872;
    if (!_6865)
    {
        _6872 = uvw.z < 0.0;
    }
    else
    {
        _6872 = _6865;
    }
    if (_6872)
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
    bool _6981 = any(uvw.xy < float2(0.0));
    bool _6989;
    if (!_6981)
    {
        _6989 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _6989 = _6981;
    }
    bool _6996;
    if (!_6989)
    {
        _6996 = uvw.z <= 0.0;
    }
    else
    {
        _6996 = _6989;
    }
    if (_6996)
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
float D_GGX_anisotropic(thread const float& cos_theta_m, thread const float& alpha_x, thread const float& alpha_y, thread const float& cos_phi, thread const float& sin_phi)
{
    float alpha2 = alpha_x * alpha_y;
    float3 v = float3(alpha_y * cos_phi, alpha_x * sin_phi, alpha2 * cos_theta_m);
    float v2 = dot(v, v);
    float w2_1 = alpha2 / v2;
    return ((alpha2 * w2_1) * w2_1) * 0.3183098733425140380859375;
}

static inline __attribute__((always_inline))
float V_GGX_anisotropic(thread const float& alpha_x, thread const float& alpha_y, thread const float& TdotV, thread const float& TdotL, thread const float& BdotV, thread const float& BdotL, thread const float& NdotV, thread const float& NdotL)
{
    float Lambda_V = NdotL * length(float3(alpha_x * TdotV, alpha_y * BdotV, NdotV));
    float Lambda_L = NdotV * length(float3(alpha_x * TdotL, alpha_y * BdotL, NdotL));
    float v = 0.5 / (Lambda_V + Lambda_L);
    return v;
}

static inline __attribute__((always_inline))
float SchlickFresnel(thread const float& u)
{
    float m = 1.0 - u;
    float m2 = m * m;
    return (m2 * m2) * m;
}

static inline __attribute__((always_inline))
void light_compute(thread const float3& N, thread const float3& L, thread const float3& V, thread const float& A, thread const float3& light_color, thread const bool& is_directional, thread const float& attenuation, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& specular_amount, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& B, thread const float3& T, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light)
{
    float NdotL = fast::min(A + dot(N, L), 1.0);
    float cNdotV = fast::max(dot(N, V), 9.9999997473787516355514526367188e-05);
    float cc_attenuation = 1.0;
    if (is_directional || (attenuation > 1.1754943508222875079687365372222e-38))
    {
        float cNdotL = fast::max(NdotL, 0.0);
        float3 H = fast::normalize(V + L);
        float cLdotH = fast::clamp(A + dot(L, H), 0.0, 1.0);
        if (metallic < 1.0)
        {
            float diffuse_brdf_NL = cNdotL * 0.3183098733425140380859375;
            diffuse_light += (((light_color * diffuse_brdf_NL) * attenuation) * cc_attenuation);
            diffuse_light += (((light_color * (float3(0.3183098733425140380859375) - float3(diffuse_brdf_NL))) * backlight) * attenuation);
        }
        if (roughness > 0.0)
        {
            float cNdotH = fast::clamp(A + dot(N, H), 0.0, 1.0);
            float alpha_ggx = roughness * roughness;
            float aspect = sqrt(1.0 - (anisotropy * 0.89999997615814208984375));
            float ax = alpha_ggx / aspect;
            float ay = alpha_ggx * aspect;
            float XdotH = dot(T, H);
            float YdotH = dot(B, H);
            float param = cNdotH;
            float param_1 = ax;
            float param_2 = ay;
            float param_3 = XdotH;
            float param_4 = YdotH;
            float D = D_GGX_anisotropic(param, param_1, param_2, param_3, param_4);
            float param_5 = ax;
            float param_6 = ay;
            float param_7 = dot(T, V);
            float param_8 = dot(T, L);
            float param_9 = dot(B, V);
            float param_10 = dot(B, L);
            float param_11 = cNdotV;
            float param_12 = cNdotL;
            float G = V_GGX_anisotropic(param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12);
            float param_13 = cLdotH;
            float cLdotH5 = SchlickFresnel(param_13);
            float f90 = fast::clamp(dot(f0, float3(16.5)), metallic, 1.0);
            float3 F = f0 + ((float3(f90) - f0) * cLdotH5);
            float3 specular_brdf_NL = (((energy_compensation * cNdotL) * D) * F) * G;
            specular_light += ((((specular_brdf_NL * light_color) * attenuation) * cc_attenuation) * specular_amount);
        }
    }
}

static inline __attribute__((always_inline))
uint sc_omni_lights(thread const uint& bound)
{
    uint option = (sc_packed_1() >> uint(12)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
float get_omni_attenuation(thread const float& _distance, thread const float& inv_range, thread const float& decay)
{
    float nd = _distance * inv_range;
    nd *= nd;
    nd *= nd;
    nd = fast::max(1.0 - nd, 0.0);
    nd *= nd;
    return nd * powr(fast::max(_distance, 9.9999997473787516355514526367188e-05), -decay);
}

static inline __attribute__((always_inline))
uint sc_penumbra_shadow_samples()
{
    return (sc_packed_0() >> uint(26)) & 63u;
}

static inline __attribute__((always_inline))
uint sc_soft_shadow_samples()
{
    return (sc_packed_0() >> uint(20)) & 63u;
}

static inline __attribute__((always_inline))
float sample_omni_pcf_shadow(depth2d<float> shadow, thread const float& blur_scale, thread const float2& coord, thread const float4& uv_rect, thread const float2& flip_offset, thread const float& depth, thread const float& taa_frame_count, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    if (sc_soft_shadow_samples() == 0u)
    {
        float2 pos = (coord * 0.5) + float2(0.5);
        pos = uv_rect.xy + (pos * uv_rect.zw);
        float4 _4116 = float4(pos, depth, 1.0);
        float4 _4119 = _4116;
        _4119.z = _4116.w;
        return shadow.sample_compare(shadow_sampler, _4119.xy / _4119.z, _4116.z / _4119.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    float2 offset_scale = (scene_data_block.data.shadow_atlas_pixel_size * (blur_scale * 2.0)) / uv_rect.zw;
    for (uint i = 0u; i < sc_soft_shadow_samples(); i++)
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
        float4 _4228 = float4(sample_coord, depth, 1.0);
        float4 _4231 = _4228;
        _4231.z = _4228.w;
        avg += shadow.sample_compare(shadow_sampler, _4231.xy / _4231.z, _4228.z / _4231.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
bool sc_use_light_projector()
{
    return ((sc_packed_0() >> uint(0)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_projector_use_mipmaps()
{
    return ((sc_packed_0() >> uint(4)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& binormal, thread const float3& tangent, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    float omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    float size = 0.0;
    bool _4298 = sc_use_light_soft_shadows();
    bool _4305;
    if (_4298)
    {
        _4305 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _4305 = _4298;
    }
    if (_4305)
    {
        float t = omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _4326 = omni_attenuation > 1.1754943508222875079687365372222e-38;
    bool _4333;
    if (_4326)
    {
        _4333 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _4333 = _4326;
    }
    if (_4333)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _4344 = base_uv_rect;
        float2 _4346 = _4344.xy + texel_size;
        base_uv_rect.x = _4346.x;
        base_uv_rect.y = _4346.y;
        float4 _4353 = base_uv_rect;
        float2 _4355 = _4353.zw - (texel_size * 2.0);
        base_uv_rect.z = _4355.x;
        base_uv_rect.w = _4355.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _4369;
        if (positional_shadow_offset > 0.0)
        {
            _4369 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _4369 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _4369;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _4423 = sc_use_light_soft_shadows();
        bool _4430;
        if (_4423)
        {
            _4430 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _4430 = _4423;
        }
        if (_4430)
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
            float3 tangent_1 = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent_1, basis_normal));
            float z_norm = 1.0 - (shadow_len * omni_lights.data[idx].inv_radius);
            tangent_1 *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            bitangent *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent_1 * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _4552 = uv_rect;
                    float2 _4554 = _4552.xy + flip_offset;
                    uv_rect.x = _4554.x;
                    uv_rect.y = _4554.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _4565 = pos.z;
                float3 _4566 = pos;
                float2 _4569 = _4566.xy / float2(_4565);
                pos.x = _4569.x;
                pos.y = _4569.y;
                float3 _4574 = pos;
                float2 _4578 = (_4574.xy * 0.5) + float2(0.5);
                pos.x = _4578.x;
                pos.y = _4578.y;
                float3 _4585 = pos;
                float2 _4590 = uv_rect.xy + (_4585.xy * uv_rect.zw);
                pos.x = _4590.x;
                pos.y = _4590.y;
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
                tangent_1 *= penumbra;
                bitangent *= penumbra;
                z_norm += (omni_lights.data[idx].inv_radius * omni_lights.data[idx].shadow_bias);
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent_1 * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _4688 = uv_rect_1;
                        float2 _4690 = _4688.xy + flip_offset;
                        uv_rect_1.x = _4690.x;
                        uv_rect_1.y = _4690.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _4701 = pos_1.z;
                    float3 _4702 = pos_1;
                    float2 _4705 = _4702.xy / float2(_4701);
                    pos_1.x = _4705.x;
                    pos_1.y = _4705.y;
                    float3 _4710 = pos_1;
                    float2 _4714 = (_4710.xy * 0.5) + float2(0.5);
                    pos_1.x = _4714.x;
                    pos_1.y = _4714.y;
                    float3 _4721 = pos_1;
                    float2 _4726 = uv_rect_1.xy + (_4721.xy * uv_rect_1.zw);
                    pos_1.x = _4726.x;
                    pos_1.y = _4726.y;
                    float4 _4739 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _4742 = _4739;
                    _4742.z = _4739.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _4742.xy / _4742.z, _4739.z / _4742.z);
                }
                shadow /= float(sc_penumbra_shadow_samples());
                shadow = mix(1.0, shadow, omni_lights.data[idx].shadow_opacity);
            }
            else
            {
                shadow = 1.0;
            }
        }
        else
        {
            float4 uv_rect_2 = base_uv_rect;
            float3 shadow_sample = fast::normalize(shadow_dir + normal_bias);
            if (shadow_sample.z >= 0.0)
            {
                float4 _4772 = uv_rect_2;
                float2 _4774 = _4772.xy + flip_offset;
                uv_rect_2.x = _4774.x;
                uv_rect_2.y = _4774.y;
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, scene_data_block, shadow_sampler, gl_FragCoord), omni_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(omni_lights.data[idx].color);
    bool _4832 = sc_use_light_projector();
    bool _4841;
    if (_4832)
    {
        _4841 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _4841 = _4832;
    }
    if (_4841)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _4878 = local_v.z;
        float3 _4879 = local_v;
        float2 _4882 = _4879.xy / float2(_4878);
        local_v.x = _4882.x;
        local_v.y = _4882.y;
        float3 _4887 = local_v;
        float2 _4891 = (_4887.xy * 0.5) + float2(0.5);
        local_v.x = _4891.x;
        local_v.y = _4891.y;
        float2 proj_uv = local_v.xy * atlas_rect.zw;
        float2 texel_size_1 = float2(1.0) / float2(int2(decal_atlas_srgb.get_width(), decal_atlas_srgb.get_height()));
        proj_uv = fast::clamp(proj_uv, texel_size_1 * 0.5, atlas_rect.zw - (texel_size_1 * 0.5));
        if (sc_projector_use_mipmaps())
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
            float _4953 = local_v_ddx.z;
            float3 _4954 = local_v_ddx;
            float2 _4957 = _4954.xy / float2(_4953);
            local_v_ddx.x = _4957.x;
            local_v_ddx.y = _4957.y;
            float3 _4962 = local_v_ddx;
            float2 _4966 = (_4962.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _4966.x;
            local_v_ddx.y = _4966.y;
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
            float _5009 = local_v_ddy.z;
            float3 _5010 = local_v_ddy;
            float2 _5013 = _5010.xy / float2(_5009);
            local_v_ddy.x = _5013.x;
            local_v_ddy.y = _5013.y;
            float3 _5018 = local_v_ddy;
            float2 _5022 = (_5018.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _5022.x;
            local_v_ddy.y = _5022.y;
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
    float3 param_10 = normal;
    float3 param_11 = light_rel_vec_norm;
    float3 param_12 = eye_vec;
    float param_13 = size;
    float3 param_14 = color;
    bool param_15 = false;
    float param_16 = omni_attenuation * shadow;
    float3 param_17 = f0;
    float param_18 = roughness;
    float param_19 = metallic;
    float param_20 = omni_lights.data[idx].specular_amount;
    float3 param_21 = albedo;
    float param_22 = alpha;
    float2 param_23 = screen_uv;
    float3 param_24 = energy_compensation;
    float3 param_25 = backlight;
    float3 param_26 = binormal;
    float3 param_27 = tangent;
    float param_28 = anisotropy;
    float3 param_29 = diffuse_light;
    float3 param_30 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30);
    alpha = param_22;
    diffuse_light = param_29;
    specular_light = param_30;
}

static inline __attribute__((always_inline))
uint sc_spot_lights(thread const uint& bound)
{
    uint option = (sc_packed_1() >> uint(14)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
float sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples() == 0u)
    {
        float4 _4013 = float4(pos, depth, 1.0);
        float4 _4016 = _4013;
        _4016.z = _4013.w;
        return shadow.sample_compare(shadow_sampler, _4016.xy / _4016.z, _4013.z / _4016.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(); i++)
    {
        float4 _4077 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _4080 = _4077;
        _4080.z = _4077.w;
        avg += shadow.sample_compare(shadow_sampler, _4080.xy / _4080.z, _4077.z / _4080.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& binormal, thread const float3& tangent, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights)
{
    float3 light_rel_vec = float3(spot_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float3 light_rel_vec_norm = light_rel_vec / float3(light_length);
    float param = light_length;
    float param_1 = spot_lights.data[idx].inv_radius;
    float param_2 = spot_lights.data[idx].attenuation;
    float spot_attenuation = get_omni_attenuation(param, param_1, param_2);
    float3 spot_dir = float3(spot_lights.data[idx].direction);
    float cone_angle = spot_lights.data[idx].cone_angle;
    float scos = fast::max(dot(-light_rel_vec_norm, spot_dir), cone_angle);
    float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cone_angle));
    spot_attenuation *= (1.0 - powr(spot_rim, spot_lights.data[idx].cone_attenuation));
    float size = 0.0;
    bool _5185 = sc_use_light_soft_shadows();
    bool _5192;
    if (_5185)
    {
        _5192 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _5192 = _5185;
    }
    if (_5192)
    {
        float t = spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _5213 = spot_attenuation > 1.1754943508222875079687365372222e-38;
    bool _5220;
    if (_5213)
    {
        _5220 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5220 = _5213;
    }
    if (_5220)
    {
        float3 normal_bias = ((normal * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(normal, light_rel_vec_norm)));
        float3 _5241;
        if (positional_shadow_offset > 0.0)
        {
            _5241 = light_rel_vec_norm * positional_shadow_offset;
        }
        else
        {
            _5241 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _5241;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _5276 = sc_use_light_soft_shadows();
        bool _5283;
        if (_5276)
        {
            _5283 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5283 = _5276;
        }
        if (_5283)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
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
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                uv_size *= penumbra;
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _5462 = float4(suv_1, splane.z, 1.0);
                    float4 _5465 = _5462;
                    _5465.z = _5462.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _5465.xy / _5465.z, _5462.z / _5465.z);
                }
                shadow /= float(sc_penumbra_shadow_samples());
                shadow = mix(1.0, shadow, spot_lights.data[idx].shadow_opacity);
            }
            else
            {
                shadow = 1.0;
            }
        }
        else
        {
            float3 shadow_uv_1 = float3((splane.xy * spot_lights.data[idx].atlas_rect.zw) + spot_lights.data[idx].atlas_rect.xy, splane.z);
            float2 param_4 = scene_data_block.data.shadow_atlas_pixel_size * spot_lights.data[idx].soft_shadow_scale;
            float3 param_5 = shadow_uv_1;
            float param_6 = taa_frame_count;
            shadow = mix(1.0, sample_pcf_shadow(shadow_atlas, param_4, param_5, param_6, scene_data_block, shadow_sampler, gl_FragCoord), spot_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(spot_lights.data[idx].color);
    bool _5520 = sc_use_light_projector();
    bool _5528;
    if (_5520)
    {
        _5528 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5528 = _5520;
    }
    if (_5528)
    {
        float4 splane_1 = spot_lights.data[idx].shadow_matrix * float4(vertex0, 1.0);
        splane_1 /= float4(splane_1.w);
        float2 proj_uv = splane_1.xy * spot_lights.data[idx].projector_rect.zw;
        if (sc_projector_use_mipmaps())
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
    float3 param_7 = normal;
    float3 param_8 = light_rel_vec_norm;
    float3 param_9 = eye_vec;
    float param_10 = size;
    float3 param_11 = color;
    bool param_12 = false;
    float param_13 = spot_attenuation * shadow;
    float3 param_14 = f0;
    float param_15 = roughness;
    float param_16 = metallic;
    float param_17 = spot_lights.data[idx].specular_amount;
    float3 param_18 = albedo;
    float param_19 = alpha;
    float2 param_20 = screen_uv;
    float3 param_21 = energy_compensation;
    float3 param_22 = backlight;
    float3 param_23 = binormal;
    float3 param_24 = tangent;
    float param_25 = anisotropy;
    float3 param_26 = diffuse_light;
    float3 param_27 = specular_light;
    light_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27);
    alpha = param_19;
    diffuse_light = param_26;
    specular_light = param_27;
}

static inline __attribute__((always_inline))
uint sc_area_lights(thread const uint& bound)
{
    uint option = (sc_packed_1() >> uint(16)) & 3u;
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
    float _2261;
    if (p_x >= 0.0)
    {
        _2261 = res;
    }
    else
    {
        _2261 = 3.1415927410125732421875 - res;
    }
    return _2261;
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
float quad_solid_angle(thread const spvUnsafeArray<float3, 4>& L)
{
    float3 c1 = cross(L[0], L[1]);
    float3 c2 = cross(L[1], L[2]);
    float3 c3 = cross(L[2], L[3]);
    float3 c4 = cross(L[3], L[0]);
    float3 n0 = fast::normalize(c1);
    float3 n1 = fast::normalize(c2);
    float3 n2 = fast::normalize(c3);
    float3 n3 = fast::normalize(c4);
    float g0_1 = acos(fast::clamp(dot(-n0, n1), -1.0, 1.0));
    float g1_1 = acos(fast::clamp(dot(-n1, n2), -1.0, 1.0));
    float g2 = acos(fast::clamp(dot(-n2, n3), -1.0, 1.0));
    float g3 = acos(fast::clamp(dot(-n3, n0), -1.0, 1.0));
    float angle_sum = ((g0_1 + g1_1) + g2) + g3;
    return fast::clamp(angle_sum - 6.283185482025146484375, 0.0, 6.283185482025146484375);
}

static inline __attribute__((always_inline))
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& binormal, thread const float3& tangent, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    float EPSILON = 1.0000000116860974230803549289703e-07;
    float3 area_width = float3(area_lights.data[idx].area_width);
    float3 area_height = float3(area_lights.data[idx].area_height);
    bool _5717 = dot(area_width, area_width) < EPSILON;
    bool _5726;
    if (!_5717)
    {
        _5726 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _5726 = _5717;
    }
    if (_5726)
    {
        return;
    }
    if (dot(float3(area_lights.data[idx].direction), vertex0 - float3(area_lights.data[idx].position)) <= 0.0)
    {
        return;
    }
    float a_len = length(area_width);
    float b_len = length(area_height);
    float a_half_len = a_len / 2.0;
    float b_half_len = b_len / 2.0;
    float3 light_center = float3(area_lights.data[idx].position);
    float3 light_to_vert = vertex0 - light_center;
    float3 area_a_dir = fast::normalize(area_width);
    float3 area_b_dir = fast::normalize(area_height);
    float3 area_direction = float3(area_lights.data[idx].direction);
    float3 pos_local_to_light = float3(dot(light_to_vert, area_a_dir), dot(light_to_vert, area_b_dir), dot(light_to_vert, -area_direction));
    float3 closest_point_local_to_light = float3(fast::clamp(pos_local_to_light.x, -a_half_len, a_half_len), fast::clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0.0);
    float dist = length(closest_point_local_to_light - pos_local_to_light);
    float light_length = fast::max(0.0, dist);
    float param = light_length;
    float param_1 = area_lights.data[idx].inv_radius;
    float param_2 = area_lights.data[idx].attenuation;
    float light_attenuation_raw = get_omni_attenuation(param, param_1, param_2);
    float light_attenuation_ltc = light_attenuation_raw * (light_length * light_length);
    float shadow = 1.0;
    bool _5827 = light_attenuation_raw > 1.1754943508222875079687365372222e-38;
    bool _5834;
    if (_5827)
    {
        _5834 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5834 = _5827;
    }
    if (_5834)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _5845 = base_uv_rect;
        float2 _5847 = _5845.xy + texel_size;
        base_uv_rect.x = _5847.x;
        base_uv_rect.y = _5847.y;
        float4 _5854 = base_uv_rect;
        float2 _5856 = _5854.zw - (texel_size * 2.0);
        base_uv_rect.z = _5856.x;
        base_uv_rect.w = _5856.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _5908 = sc_use_light_soft_shadows();
        bool _5915;
        if (_5908)
        {
            _5915 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5915 = _5908;
        }
        if (_5915)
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
            float3 tangent_1 = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent_1, basis_normal));
            float z_norm = 1.0 - (shadow_len * inv_center_range);
            tangent_1 *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            bitangent *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent_1 * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _6031 = pos.z;
                float3 _6032 = pos;
                float2 _6035 = _6032.xy / float2(_6031);
                pos.x = _6035.x;
                pos.y = _6035.y;
                float3 _6040 = pos;
                float2 _6044 = (_6040.xy * 0.5) + float2(0.5);
                pos.x = _6044.x;
                pos.y = _6044.y;
                float3 _6051 = pos;
                float2 _6056 = uv_rect.xy + (_6051.xy * uv_rect.zw);
                pos.x = _6056.x;
                pos.y = _6056.y;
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
                tangent_1 *= penumbra;
                bitangent *= penumbra;
                z_norm += (inv_center_range * area_lights.data[idx].shadow_bias);
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent_1 * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _6151 = pos_1.z;
                    float3 _6152 = pos_1;
                    float2 _6155 = _6152.xy / float2(_6151);
                    pos_1.x = _6155.x;
                    pos_1.y = _6155.y;
                    float3 _6160 = pos_1;
                    float2 _6164 = (_6160.xy * 0.5) + float2(0.5);
                    pos_1.x = _6164.x;
                    pos_1.y = _6164.y;
                    float3 _6171 = pos_1;
                    float2 _6176 = uv_rect_1.xy + (_6171.xy * uv_rect_1.zw);
                    pos_1.x = _6176.x;
                    pos_1.y = _6176.y;
                    float4 _6189 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _6192 = _6189;
                    _6192.z = _6189.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _6192.xy / _6192.z, _6189.z / _6192.z);
                }
                shadow /= float(sc_penumbra_shadow_samples());
                shadow = mix(1.0, shadow, area_lights.data[idx].shadow_opacity);
            }
            else
            {
                shadow = 1.0;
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, scene_data_block, shadow_sampler, gl_FragCoord), area_lights.data[idx].shadow_opacity);
        }
    }
    light_attenuation_ltc *= shadow;
    float light_attenuation = light_attenuation_raw * shadow;
    float3 color = float3(area_lights.data[idx].color);
    float max_mipmap = area_lights.data[idx].cone_angle;
    float3 h_area_width = area_width / float3(2.0);
    float3 h_area_height = area_height / float3(2.0);
    spvUnsafeArray<float3, 4> points;
    points[0] = ((float3(area_lights.data[idx].position) - h_area_width) - h_area_height) - vertex0;
    points[1] = ((float3(area_lights.data[idx].position) + h_area_width) - h_area_height) - vertex0;
    points[2] = ((float3(area_lights.data[idx].position) + h_area_width) + h_area_height) - vertex0;
    points[3] = ((float3(area_lights.data[idx].position) - h_area_width) + h_area_height) - vertex0;
    float ltc_diffuse = 0.0;
    float3 ltc_diffuse_tex_color = float3(1.0);
    float ltc_specular = 0.0;
    float3 ltc_specular_tex_color = float3(1.0);
    float2 ltc_fresnel = float2(0.0);
    float3 fresnel_color = float3(0.0);
    float3 param_10 = normal;
    float3 param_11 = eye_vec;
    float3x3 param_12 = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    spvUnsafeArray<float3, 4> param_13 = points;
    float4 param_14 = area_lights.data[idx].projector_rect;
    float param_15 = max_mipmap;
    float param_16;
    float3 param_17;
    ltc_evaluate(param_10, param_11, param_12, param_13, param_14, param_15, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, param_16, param_17);
    ltc_diffuse = param_16;
    ltc_diffuse_tex_color = param_17;
    float3 param_18 = normal;
    float3 param_19 = eye_vec;
    float param_20 = roughness;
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
    float f90 = fast::clamp(dot(f0, float3(16.5)), metallic, 1.0);
    fresnel_color = (f0 * fast::max(ltc_fresnel.x, 0.0)) + ((float3(f90) - f0) * fast::max(ltc_fresnel.y, 0.0));
    float specular_amount = area_lights.data[idx].specular_amount;
    float area = a_len * b_len;
    float cc_attenuation = 1.0;
    float3 isotropic_light_color = float3(1.0);
    if (any(area_lights.data[idx].projector_rect != float4(0.0)))
    {
        float lod = dist / sqrt(area);
        lod = log(2048.0 * lod) / 1.098612308502197265625;
        float2 uv = (closest_point_local_to_light.xy + float2(a_half_len, b_half_len)) / float2(a_len, b_len);
        float2 param_27 = float2(1.0) - uv;
        float4 param_28 = area_lights.data[idx].projector_rect;
        float param_29 = lod;
        float param_30 = max_mipmap;
        isotropic_light_color = fetch_ltc_lod(param_27, param_28, param_29, param_30, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
    }
    spvUnsafeArray<float3, 4> param_31 = points;
    float solid_angle = quad_solid_angle(param_31);
    if (metallic < 1.0)
    {
        diffuse_light += ((((ltc_diffuse_tex_color * ltc_diffuse) * color) * light_attenuation_ltc) * cc_attenuation);
        diffuse_light += ((((color * fast::max((solid_angle / 3.1415927410125732421875) - ltc_diffuse, 0.0)) * backlight) * isotropic_light_color) * light_attenuation_ltc);
    }
    float3 spec = ((ltc_specular_tex_color * ltc_specular) * color) * fresnel_color;
    specular_light += (((spec * specular_amount) * light_attenuation_ltc) * cc_attenuation);
}

static inline __attribute__((always_inline))
float sc_packed_2()
{
    return pso_sc_packed_2;
}

static inline __attribute__((always_inline))
float sc_luminance_multiplier()
{
    return sc_packed_2();
}

static inline __attribute__((always_inline))
bool sc_float_color_dither()
{
    return (sc_packed_3() & 8u) != 0u;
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
bool sc_use_material_debanding()
{
    return ((sc_packed_0() >> uint(11)) & 1u) != 0u;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh() ? in.record_fade_interp : 0u;
    bool needs_full_hit_unused;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _7897;
        if ((record_fade & 128u) != 0u)
        {
            _7897 = threshold >= share;
        }
        else
        {
            _7897 = threshold < share;
        }
        if (_7897)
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
    float3 binormal_highp = in.binormal_interp;
    float3 tangent_highp = in.tangent_interp;
    float3 normal_highp = in.normal_interp;
    if (!gl_FrontFacing)
    {
        normal_highp = -normal_highp;
    }
    float2 uv = in.uv_interp;
    float2 uv2 = in.uv2_interp;
    float3 normal_map_highp = float3(0.5);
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
    bool _8133;
    if (true)
    {
        _8133 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _8133 = true;
    }
    bool _8155;
    if (_8133)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _8155 = m_camera_cutout_discard(param, param_1, param_2, param_3, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _8155 = _8133;
    }
    if (_8155)
    {
        discard_fragment();
    }
    float m_crop_q = floor((in.m_v_graze + 0.5) * 0.5);
    float m_graze = in.m_v_graze - (2.0 * m_crop_q);
    float m_crop = m_crop_q / 255.0;
    float m_t = smoothstep(0.0, 1.0, in.m_v_t);
    m_t = 1.0 - ((1.0 - m_t) * m_crop);
    float m_dry_share = fast::clamp(((*spvDescriptorSet3.material).m_dryness * (1.0 - (0.699999988079071044921875 * (1.0 - fast::clamp(in.m_v_light, 0.0, 1.0))))) + (0.25 * smoothstep(1.0, 1.2999999523162841796875, in.m_v_light)), 0.0, 1.0);
    m_dry_share *= (1.0 - (0.85000002384185791015625 * in.m_v_flush));
    m_dry_share *= (1.0 - (0.699999988079071044921875 * m_graze));
    float3 m_tipc = mix((*spvDescriptorSet3.material).m_tip_color, (*spvDescriptorSet3.material).m_dry_color, float3(step(1.0 - m_dry_share, in.m_v_dry) * smoothstep(0.300000011920928955078125, 1.0, in.m_v_t)));
    float3 m_c = mix((*spvDescriptorSet3.material).m_base_color, m_tipc, float3(m_t)) * in.m_v_tint;
    m_c = mix(m_c, mix((*spvDescriptorSet3.material).m_dry_color, float3(0.62000000476837158203125, 0.60000002384185791015625, 0.449999988079071044921875), float3(0.60000002384185791015625)), float3(((m_graze * smoothstep(0.819999992847442626953125, 1.0, in.m_v_t)) * step(0.800000011920928955078125, fract(in.m_v_dry * 17.299999237060546875))) * 0.60000002384185791015625));
    float m_dead = step(1.0 - fast::max(m_dry_share * 0.300000011920928955078125, ((*spvDescriptorSet3.material).m_dormant * 0.85000002384185791015625) * (1.0 - in.m_v_flush)), in.m_v_dry);
    float3 m_straw = mix((*spvDescriptorSet3.material).m_dry_color, float3(dot((*spvDescriptorSet3.material).m_dry_color, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(1.0, 0.959999978542327880859375, 0.87999999523162841796875), float3(0.5)) * 0.85000002384185791015625;
    m_c = mix(m_c, (m_straw * mix(0.699999988079071044921875, 1.0, m_t)) * (0.75 + (0.5 * fract(in.m_v_dry * 31.0))), float3(m_dead));
    m_c = mix(m_c, (mix((*spvDescriptorSet3.material).m_dry_color, m_straw, float3(0.4000000059604644775390625)) * float3(0.85000002384185791015625, 0.7200000286102294921875, 0.550000011920928955078125)) * mix(0.75, 1.0, m_t), float3(in.m_v_fairy_dead * mix(0.699999988079071044921875, 1.0, m_t)));
    if ((in.m_v_melt.x + in.m_v_melt.y) > 0.0)
    {
        float3 m_pale = mix(m_c, (float3(dot(m_c, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(1.14999997615814208984375, 1.12000000476837158203125, 0.800000011920928955078125)) + float3(0.039999999105930328369140625, 0.039999999105930328369140625, 0.0), float3(0.64999997615814208984375));
        m_c = mix(m_c, m_pale, float3(in.m_v_melt.x));
        float3 m_lint = float3(0.7200000286102294921875, 0.709999978542327880859375, 0.689999997615814208984375);
        float3 m_crust = mix(m_straw, float3(0.60000002384185791015625, 0.569999992847442626953125, 0.519999980926513671875), float3(0.60000002384185791015625));
        m_c = mix(m_c, mix(m_lint, m_crust, float3(smoothstep(1.0, 5.0, in.m_v_melt.z))), float3(in.m_v_melt.y * mix(0.800000011920928955078125, 1.0, m_t)));
    }
    if ((in.m_v_wash.x + in.m_v_wash.y) > 0.0)
    {
        m_c = mix(m_c, mix(m_c, m_straw, float3(0.5)), float3(in.m_v_wash.x * 0.5));
        m_c = mix(m_c, float3(0.3400000035762786865234375, 0.300000011920928955078125, 0.23000000417232513427734375) * mix(0.800000011920928955078125, 1.0, m_t), float3(in.m_v_wash.y * 0.550000011920928955078125));
    }
    if (in.m_v_cut.y > 0.0)
    {
        float3 m_sheath = mix(m_c * float3(1.2999999523162841796875, 1.14999997615814208984375, 0.550000011920928955078125), m_straw, float3(0.20000000298023223876953125));
        float m_below = 1.0 - smoothstep(in.m_v_cut.y - 0.039999999105930328369140625, in.m_v_cut.y + 0.00999999977648258209228515625, in.m_v_t);
        float m_cut_end = smoothstep(in.m_v_cut.y - 0.119999997317790985107421875, in.m_v_cut.y - 0.0199999995529651641845703125, in.m_v_t) * m_below;
        m_c = mix(m_c, mix(m_sheath, m_straw * 1.14999997615814208984375, float3(0.5 * m_cut_end)), float3((m_below * in.m_v_cut.z) * 0.64999997615814208984375));
    }
    if (in.m_v_hay >= 0.0)
    {
        float3 m_wilted = mix(m_c, float3(dot(m_c, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(0.920000016689300537109375, 1.059999942779541015625, 0.7799999713897705078125), float3(0.300000011920928955078125));
        float3 m_hay_c = float3(0.4199999868869781494140625, 0.4000000059604644775390625, 0.17000000178813934326171875) * (0.800000011920928955078125 + (0.4000000059604644775390625 * fract(in.m_v_dry * 23.0)));
        m_c = mix(m_wilted, m_hay_c, float3(smoothstep(0.300000011920928955078125, 3.0, in.m_v_hay) * 0.85000002384185791015625));
        m_c = mix(m_c, float3(dot(m_c, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(0.949999988079071044921875, 0.85000002384185791015625, 0.62000000476837158203125), float3(in.m_v_cut.z * 0.75));
    }
    float3 m_tip_mean = mix((*spvDescriptorSet3.material).m_tip_color, (*spvDescriptorSet3.material).m_dry_color, float3(m_dry_share * 0.60000002384185791015625));
    float3 m_mean_c = mix((*spvDescriptorSet3.material).m_base_color, m_tip_mean, float3(0.60000002384185791015625)) * in.m_v_tint;
    float m_dead_share = fast::max(m_dry_share * 0.300000011920928955078125, ((*spvDescriptorSet3.material).m_dormant * 0.85000002384185791015625) * (1.0 - in.m_v_flush));
    m_mean_c = mix(m_mean_c, m_straw * 0.85000002384185791015625, float3(m_dead_share));
    m_c = mix(m_c, m_mean_c, float3(0.5 * in.m_v_soft));
    float m_x = abs(in.uv_interp.x - 0.5) * 2.0;
    float m_fw = fast::max(fwidth(in.uv_interp.x), 9.9999997473787516355514526367188e-05);
    float param_4 = in.m_v_salt;
    float m_blade_half = m_grass_unpack_half(param_4);
    if (false && (m_blade_half > 0.0))
    {
        m_fw = fast::max(0.0 / (2.0 * m_blade_half), 9.9999997473787516355514526367188e-05);
    }
    float param_5 = in.m_v_salt;
    float m_salt = m_grass_unpack_salt(param_5);
    float m_detail = 1.0 - smoothstep(0.07999999821186065673828125, 0.25, m_fw);
    float m_rib = 1.0 - smoothstep(0.0, 0.119999997317790985107421875 + m_fw, m_x);
    float m_veins = 0.5 + (0.5 * cos((m_x * 6.283199787139892578125) * 3.5));
    m_c *= (1.0 + (m_detail * (((0.180000007152557373046875 * m_rib) - ((0.070000000298023223876953125 * m_veins) * (1.0 - m_rib))) - ((0.119999997317790985107421875 * m_x) * m_x))));
    float m_s = (in.uv_interp.x - 0.5) * 2.0;
    float m_half_sign = m_s / (abs(m_s) + (2.0 * m_fw));
    float m_fold = (((*spvDescriptorSet3.material).m_fibre_shading * m_detail) * (1.0 - in.m_v_soft)) * ((m_half_sign * 0.375) - (m_s * 0.449999988079071044921875));
    m_fold *= (gl_FrontFacing ? 1.0 : (-1.0));
    normal_map_highp = float3(0.5 + (0.5 * fast::clamp(m_fold, -1.0, 1.0)), 0.5, 1.0);
    float3 param_6 = m_c;
    float param_7 = in.m_v_light;
    float3 _8655 = m_vegetation_light_tint(param_6, param_7);
    m_c = _8655;
    float m_wet_factor = 0.800000011920928955078125;
    m_c *= mix(1.0, 0.7200000286102294921875, in.m_v_trod);
    float2 m_fire_xz = (inv_view_matrix * float4(vertex0, 1.0)).xz;
    float2 param_8 = m_fire_xz;
    float4 m_fire_f = m_fire_state_at(param_8, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    float m_v_burn = m_fire_f.x;
    float m_v_glow = m_fire_f.y;
    if (m_v_burn > 0.0)
    {
        float2 param_9 = m_fire_xz;
        float m_fleck = step(1.0 - mix(0.0199999995529651641845703125, 0.5, m_fire_ash_at(param_9, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_fire_char_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT)), fract(in.m_v_dry * 41.0)) * smoothstep(0.60000002384185791015625, 1.0, m_v_burn);
        float3 m_ch = mix(float3(0.0350000001490116119384765625, 0.02999999932944774627685546875, 0.02700000070035457611083984375), float3(0.3499999940395355224609375, 0.3400000035762786865234375, 0.3300000131130218505859375), float3(m_fleck));
        m_c = mix(m_c, m_ch, float3(smoothstep(0.0, 0.5, m_v_burn)));
    }
    float3 m_mud_w = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float2 param_10 = m_mud_w.xz;
    float4 param_11 = m_grass_ground_mud(param_10, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_wet_map);
    float3 param_12 = m_mud_w;
    float param_13 = in.m_v_t * 0.300000011920928955078125;
    float3 param_14 = m_c;
    float _8737 = m_grass_mud_apply(param_11, param_12, param_13, param_14);
    m_c = param_14;
    float m_mud_c = _8737;
    m_c = mix(m_c, float3(0.300000011920928955078125, 0.2199999988079071044921875, 0.100000001490116119384765625) * in.m_v_tint, float3(m_salt * smoothstep(1.0 - m_salt, 1.2000000476837158203125 - (0.5 * m_salt), in.m_v_t)));
    float m_frost_c = in.m_v_frost * mix(0.4000000059604644775390625, 1.0, in.m_v_t);
    m_c = mix(m_c, float3(0.7799999713897705078125, 0.800000011920928955078125, 0.839999973773956298828125), float3(0.60000002384185791015625 * m_frost_c));
    float m_wet_c = in.m_v_wet * (1.0 - m_frost_c);
    m_c = mix(m_c, float3(0.85000002384185791015625), float3(in.m_v_snow));
    albedo_highp = mix(m_c, (m_c * 0.52499997615814208984375) / (float3(1.0) - (m_c * 0.4749999940395355224609375)), float3(0.5 * m_wet_c));
    roughness_highp = mix(mix(mix((mix(0.550000011920928955078125, 0.75, in.m_v_trod) * mix(1.0, m_wet_factor, 0.5 * m_wet_c)) * mix(1.0, 0.4000000059604644775390625, m_wet_c), 0.85000002384185791015625, m_mud_c), 0.949999988079071044921875, smoothstep(0.0, 0.5, m_v_burn)), 0.85000002384185791015625, m_frost_c);
    roughness_highp = mix(roughness_highp, 0.699999988079071044921875, in.m_v_snow);
    float _8817;
    if (in.m_v_hay >= 0.0)
    {
        _8817 = smoothstep(0.300000011920928955078125, 2.0, in.m_v_hay);
    }
    else
    {
        _8817 = 0.0;
    }
    float m_hay_dry = _8817;
    roughness_highp = mix(roughness_highp, fast::max(roughness_highp, 0.800000011920928955078125), m_hay_dry);
    float m_fib = (*spvDescriptorSet3.material).m_fibre_shading * (1.0 - fast::max(m_wet_c, fast::max(m_frost_c, fast::max(m_mud_c, in.m_v_snow))));
    m_fib *= (1.0 - (0.60000002384185791015625 * m_hay_dry));
    m_fib *= (1.0 - smoothstep(0.300000011920928955078125, 0.800000011920928955078125, m_fw));
    roughness_highp = mix(roughness_highp, fast::max(roughness_highp, 0.800000011920928955078125), in.m_v_soft);
    float3 m_nw = fwidth(normal_highp);
    float m_kernel = fast::min(0.25 * dot(m_nw, m_nw), 0.180000007152557373046875);
    float m_a = roughness_highp * roughness_highp;
    roughness_highp = sqrt(sqrt((m_a * m_a) + m_kernel));
    float param_15 = m_v_glow;
    emission_highp = ((m_fire_glow_color(param_15) * 4.0) * smoothstep(0.4000000059604644775390625, 1.0, in.m_v_t)) * step(0.001000000047497451305389404296875, m_v_burn);
    specular_highp = mix(mix(0.3499999940395355224609375, 0.20000000298023223876953125, in.m_v_trod), 0.20000000298023223876953125, m_hay_dry);
    anisotropy_highp = m_fib;
    anisotropy_flow_highp = float2(0.0, 1.0);
    backlight_highp = albedo_highp * 0.699999988079071044921875;
    float m_scatter = fast::clamp(dot(albedo_highp, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375)) * 1.7000000476837158203125, 0.0, 0.949999988079071044921875);
    ao_highp = exp(((-0.800000011920928955078125) * sqrt(1.0 - m_scatter)) * ((((*spvDescriptorSet3.material).m_sward_lai * in.m_v_cut.x) * (1.0 - in.m_v_t)) + (*spvDescriptorSet3.material).m_overstory_lai));
    float3 view = view_highp;
    float3 albedo = albedo_highp;
    float3 backlight = backlight_highp;
    float4 transmittance_color = transmittance_color_highp;
    float transmittance_depth = transmittance_depth_highp;
    float transmittance_boost = transmittance_boost_highp;
    float metallic = metallic_highp;
    float specular = specular_highp;
    float3 emission = emission_highp;
    float roughness = roughness_highp;
    float rim = rim_highp;
    float rim_tint = rim_tint_highp;
    float clearcoat = clearcoat_highp;
    float clearcoat_roughness = clearcoat_roughness_highp;
    float anisotropy = anisotropy_highp;
    float2 anisotropy_flow = anisotropy_flow_highp;
    float ao = ao_highp;
    float ao_light_affect = ao_light_affect_highp;
    float alpha = alpha_highp;
    float normal_map_depth = normal_map_depth_highp;
    float sss_strength = sss_strength_highp;
    float4 fog = fog_highp;
    float3 binormal = binormal_highp;
    float3 tangent = tangent_highp;
    float3 normal = normal_highp;
    float3 normal_map = normal_map_highp;
    float3 geo_normal = fast::normalize(normal);
    float3 _8975 = normal_map;
    float2 _8979 = (_8975.xy * 2.0) - float2(1.0);
    normal_map.x = _8979.x;
    normal_map.y = _8979.y;
    normal_map.z = sqrt(fast::max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy)));
    normal = fast::normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), float3(normal_map_depth)));
    if (anisotropy > 0.00999999977648258209228515625)
    {
        float3x3 rot = float3x3(float3(tangent), float3(binormal), float3(normal));
        tangent = fast::normalize(rot * float3(anisotropy_flow.x, anisotropy_flow.y, 0.0));
        binormal = fast::normalize(rot * float3(-anisotropy_flow.y, anisotropy_flow.x, 0.0));
    }
    bool _9051 = !sc_disable_fog();
    bool _9058;
    if (_9051)
    {
        _9058 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _9058 = _9051;
    }
    if (_9058)
    {
        float3 param_16 = vertex0;
        fog = fog_process(param_16, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog())
    {
        float2 fog_uv = screen_uv;
        float2 param_17 = fog_uv;
        float param_18 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_17, param_18, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(fog.xyz * fog.w, 1.0 - fog.w);
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _9111 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _9111.x;
            res.y = _9111.y;
            res.z = _9111.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _9132 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _9132.x;
            res.y = _9132.y;
            res.z = _9132.z;
        }
        float opacity = 1.0 - res.w;
        float3 _9145;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _9145 = res.xyz / float3(opacity);
        }
        else
        {
            _9145 = float3(0.0);
        }
        fog = float4(_9145, opacity);
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_19 = 8u;
    uint decal_count = sc_decals(param_19);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _9187;
    float _9244;
    float _9258;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _9187 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _9187 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _9187;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _9229 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _9236;
        if (!_9229)
        {
            _9236 = any(uv_local > float3(1.0));
        }
        else
        {
            _9236 = _9229;
        }
        if (_9236)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _9244 = uv_local.y;
        }
        else
        {
            _9244 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _9258 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _9258 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _9244, _9258);
        if ((*spvDescriptorSet0.decals).data[decal_index].normal_fade > 0.0)
        {
            fade *= smoothstep((*spvDescriptorSet0.decals).data[decal_index].normal_fade, 1.0, (dot(geo_normal, float3((*spvDescriptorSet0.decals).data[decal_index].normal)) * 0.5) + 0.5);
        }
        float2 ddx = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex_ddx, 0.0)).xz;
        float2 ddy = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex_ddy, 0.0)).xz;
        if (any((*spvDescriptorSet0.decals).data[decal_index].albedo_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps())
            {
                decal_albedo = spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw));
            }
            else
            {
                decal_albedo = spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.xy), level(0.0));
            }
            decal_albedo *= (*spvDescriptorSet0.decals).data[decal_index].modulate;
            decal_albedo.w *= fade;
            albedo = mix(albedo, decal_albedo.xyz, float3(decal_albedo.w * (*spvDescriptorSet0.decals).data[decal_index].albedo_mix));
            if (any((*spvDescriptorSet0.decals).data[decal_index].normal_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps())
                {
                    decal_normal = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].normal_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw)).xyz;
                }
                else
                {
                    decal_normal = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].normal_rect.xy), level(0.0)).xyz;
                }
                float3 _9448 = decal_normal;
                float2 _9454 = (_9448.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _9454.x;
                decal_normal.y = _9454.y;
                decal_normal.z = sqrt(fast::max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
                decal_normal = ((*spvDescriptorSet0.decals).data[decal_index].normal_xform * decal_normal.xzy).xyz;
                normal = fast::normalize(mix(normal, decal_normal, float3(decal_albedo.w)));
            }
            if (any((*spvDescriptorSet0.decals).data[decal_index].orm_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps())
                {
                    decal_orm = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].orm_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw)).xyz;
                }
                else
                {
                    decal_orm = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].orm_rect.xy), level(0.0)).xyz;
                }
                ao = mix(ao, decal_orm.x, decal_albedo.w);
                roughness = mix(roughness, decal_orm.y, decal_albedo.w);
                metallic = mix(metallic, decal_orm.z, decal_albedo.w);
            }
        }
        if (any((*spvDescriptorSet0.decals).data[decal_index].emission_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps())
            {
                emission += ((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
            else
            {
                emission += ((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), level(0.0)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
        }
    }
    if (sc_scene_roughness_limiter_enabled())
    {
        float3 dn = normal;
        float3 dndu = dfdx(dn);
        float3 dndv = dfdy(dn);
        float roughness2 = roughness * roughness;
        float variance = (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_amount * (dot(dndu, dndu) + dot(dndv, dndv));
        float kernelRoughness2 = fast::min(2.0 * variance, (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_limit);
        float filteredRoughness2 = fast::min(1.0, roughness2 + kernelRoughness2);
        roughness = sqrt(filteredRoughness2);
    }
    float3 indirect_specular_light = float3(0.0);
    float3 energy_compensation = float3(1.0);
    float3 direct_specular_light = float3(0.0);
    float3 diffuse_light = float3(0.0);
    float3 ambient_light = float3(0.0);
    emission *= (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
    float3 t_sq = tangent - (normal * dot(tangent, normal));
    if (dot(t_sq, t_sq) > 9.9999997473787516355514526367188e-05)
    {
        tangent = fast::normalize(t_sq);
        binormal = cross(normal, tangent);
    }
    float3 indirect_normal = normal;
    float3 param_20 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
    float3 param_21 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
    float sky_light_clouds = cloud_sky_light(param_20, param_21, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture);
    if (sc_scene_use_reflection_cubemap())
    {
        float3 anisotropic_direction = (anisotropy >= 0.0) ? binormal : tangent;
        float3 anisotropic_tangent = cross(anisotropic_direction, view);
        float3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
        float3 bent_normal = fast::normalize(mix(indirect_normal, anisotropic_normal, float3(abs(anisotropy) * fast::clamp(5.0 * roughness, 0.0, 1.0))));
        float3 ref_vec = reflect(-view, bent_normal);
        ref_vec = mix(ref_vec, bent_normal, float3(roughness * roughness));
        float horizon = fast::min(1.0 + dot(ref_vec, indirect_normal), 1.0);
        ref_vec = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * ref_vec;
        float lod = sqrt(roughness) * 7.0;
        float3 param_22 = ref_vec;
        float2 param_23 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_22, param_23);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
        indirect_specular_light *= (horizon * horizon);
    }
    if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 128u) != 0u)
    {
        uint index = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset;
        float3 wnormal = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * indirect_normal;
        float norm = (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization;
        ambient_light += (((*spvDescriptorSet0.lightmap_captures).data[index].sh[0].xyz * 0.88622701168060302734375) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[1].xyz * 1.02332699298858642578125) * wnormal.y) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[2].xyz * 1.02332699298858642578125) * wnormal.z) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[3].xyz * 1.02332699298858642578125) * wnormal.x) * norm);
        ambient_light += (((((*spvDescriptorSet0.lightmap_captures).data[index].sh[4].xyz * 0.85808598995208740234375) * wnormal.x) * wnormal.y) * norm);
        ambient_light += (((((*spvDescriptorSet0.lightmap_captures).data[index].sh[5].xyz * 0.85808598995208740234375) * wnormal.y) * wnormal.z) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[6].xyz * 0.2477079927921295166015625) * (((3.0 * wnormal.z) * wnormal.z) - 1.0)) * norm);
        ambient_light += (((((*spvDescriptorSet0.lightmap_captures).data[index].sh[7].xyz * 0.85808598995208740234375) * wnormal.x) * wnormal.z) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[8].xyz * 0.429042994976043701171875) * ((wnormal.x * wnormal.x) - (wnormal.y * wnormal.y))) * norm);
    }
    else
    {
        if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u)
        {
            bool uses_sh = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 512u) != 0u;
            uint ofs = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset & 65535u;
            uint slice = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset >> uint(16);
            float2 _10044 = (uv2 * (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.zw) + (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.xy;
            float3 uvw;
            uvw.x = _10044.x;
            uvw.y = _10044.y;
            uvw.z = float(slice);
            if (uses_sh)
            {
                uvw.z *= 4.0;
                float3 lm_light_l0;
                float3 lm_light_l1n1;
                float3 lm_light_l1_0;
                float3 lm_light_l1p1;
                if (sc_use_lightmap_bicubic_filter())
                {
                    float3 param_24 = uvw + float3(0.0);
                    float2 param_25 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10081 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_24, param_25, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l0 = _10081.xyz;
                    float3 param_26 = uvw + float3(0.0, 0.0, 1.0);
                    float2 param_27 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10093 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_26, param_27, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1n1 = (_10093.xyz - float3(0.5)) * 2.0;
                    float3 param_28 = uvw + float3(0.0, 0.0, 2.0);
                    float2 param_29 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10108 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_28, param_29, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1_0 = (_10108.xyz - float3(0.5)) * 2.0;
                    float3 param_30 = uvw + float3(0.0, 0.0, 3.0);
                    float2 param_31 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10123 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_30, param_31, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1p1 = (_10123.xyz - float3(0.5)) * 2.0;
                }
                else
                {
                    float3 _10134 = uvw + float3(0.0);
                    lm_light_l0 = spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10134.xy, uint(rint(_10134.z)), level(0.0)).xyz;
                    float3 _10143 = uvw + float3(0.0, 0.0, 1.0);
                    lm_light_l1n1 = (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10143.xy, uint(rint(_10143.z)), level(0.0)).xyz - float3(0.5)) * 2.0;
                    float3 _10154 = uvw + float3(0.0, 0.0, 2.0);
                    lm_light_l1_0 = (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10154.xy, uint(rint(_10154.z)), level(0.0)).xyz - float3(0.5)) * 2.0;
                    float3 _10165 = uvw + float3(0.0, 0.0, 3.0);
                    lm_light_l1p1 = (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10165.xy, uint(rint(_10165.z)), level(0.0)).xyz - float3(0.5)) * 2.0;
                }
                float3 n = fast::normalize((*spvDescriptorSet0.lightmaps).data[ofs].normal_xform * indirect_normal);
                float exposure_normalization = (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization;
                ambient_light += (lm_light_l0 * exposure_normalization);
                ambient_light += ((((lm_light_l1n1 * n.y) * lm_light_l0) * exposure_normalization) * 4.0);
                ambient_light += ((((lm_light_l1_0 * n.z) * lm_light_l0) * exposure_normalization) * 4.0);
                ambient_light += ((((lm_light_l1p1 * n.x) * lm_light_l0) * exposure_normalization) * 4.0);
            }
            else
            {
                if (sc_use_lightmap_bicubic_filter())
                {
                    float3 param_32 = uvw;
                    float2 param_33 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10232 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_32, param_33, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    ambient_light += (_10232.xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
                else
                {
                    ambient_light += (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw.xy, uint(rint(uvw.z)), level(0.0)).xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
            }
        }
    }
    if (sc_use_ssao())
    {
        float2 param_34 = screen_uv;
        float ssao = spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_34, (*spvDescriptorSet1.scene_data_block))).x;
        ao = fast::min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, fast::max(ao_light_affect, (*spvDescriptorSet1.scene_data_block).data.ssao_light_affect), (*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect);
    }
    uint param_35 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_35);
    if (reflection_probe_count > 0u)
    {
        float4 reflection_accum = float4(0.0);
        float4 ambient_accum = float4(0.0);
        float3 anisotropic_direction_1 = (anisotropy >= 0.0) ? binormal : tangent;
        float3 anisotropic_tangent_1 = cross(anisotropic_direction_1, view);
        float3 anisotropic_normal_1 = cross(anisotropic_tangent_1, anisotropic_direction_1);
        float3 bent_normal_1 = fast::normalize(mix(normal, anisotropic_normal_1, float3(abs(anisotropy) * fast::clamp(5.0 * roughness, 0.0, 1.0))));
        float3 ref_vec_1 = fast::normalize(reflect(-view, bent_normal_1));
        ref_vec_1 = mix(ref_vec_1, bent_normal_1, float3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _10350;
        for (uint i_1 = 0u; i_1 < reflection_probe_count; i_1++)
        {
            if (i_1 > 3u)
            {
                _10350 = (reflection_indices.y >> ((i_1 - 4u) * 8u)) & 255u;
            }
            else
            {
                _10350 = (reflection_indices.x >> (i_1 * 8u)) & 255u;
            }
            uint reflection_index = _10350;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _10375 = reflection_accum.w >= 1.0;
            bool _10381;
            if (_10375)
            {
                _10381 = ambient_accum.w >= 1.0;
            }
            else
            {
                _10381 = _10375;
            }
            if (_10381)
            {
                break;
            }
            uint param_36 = reflection_index;
            float3 param_37 = vertex0;
            float3 param_38 = ref_vec_1;
            float3 param_39 = normal;
            float param_40 = roughness;
            float3 param_41 = ambient_light;
            float4 param_42 = ambient_accum;
            float4 param_43 = reflection_accum;
            reflection_process(param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            ambient_accum = param_42;
            reflection_accum = param_43;
        }
        if (ambient_accum.w < 1.0)
        {
            float _10413 = ambient_accum.w;
            float4 _10416 = ambient_accum;
            float3 _10418 = (ambient_light * (1.0 - _10413)) + _10416.xyz;
            ambient_accum.x = _10418.x;
            ambient_accum.y = _10418.y;
            ambient_accum.z = _10418.z;
        }
        if (reflection_accum.w < 1.0)
        {
            float _10432 = reflection_accum.w;
            float4 _10435 = reflection_accum;
            float3 _10437 = (indirect_specular_light * (1.0 - _10432)) + _10435.xyz;
            reflection_accum.x = _10437.x;
            reflection_accum.y = _10437.y;
            reflection_accum.z = _10437.z;
        }
        if (reflection_accum.w > 0.0)
        {
            indirect_specular_light = reflection_accum.xyz;
        }
    }
    ambient_light *= ao;
    float specular_occlusion = (((ambient_light.x * 0.300000011920928955078125) + (ambient_light.y * 0.589999973773956298828125)) + (ambient_light.z * 0.10999999940395355224609375)) * 2.0;
    specular_occlusion = fast::min(specular_occlusion * 4.0, 1.0);
    float reflective_f = (1.0 - roughness) * metallic;
    specular_occlusion = fast::max(fast::min((reflective_f * specular_occlusion) * 10.0, 1.0), specular_occlusion);
    indirect_specular_light *= specular_occlusion;
    ambient_light *= albedo;
    ao = mix(1.0, ao, ao_light_affect);
    float param_44 = metallic;
    float param_45 = specular;
    float3 param_46 = albedo;
    float3 f0 = F0(param_44, param_45, param_46);
    float4 r = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * roughness) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
    float ndotv = fast::clamp(dot(normal, view), 0.0, 1.0);
    float a004 = (fast::min(r.x * r.x, exp2((-9.27999973297119140625) * ndotv)) * r.x) + r.y;
    float2 env = (float2(-1.03999996185302734375, 1.03999996185302734375) * a004) + r.zw;
    energy_compensation = float3(1.0) + (f0 * ((1.0 / (env.x + env.y)) - 1.0));
    indirect_specular_light *= (energy_compensation * ((f0 * env.x) + float3(env.y * fast::clamp(50.0 * f0.y, metallic, 1.0))));
    uint param_47 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_47);
    if (directional_lights_count > 0u)
    {
        float shadowmask = 1.0;
        uint shadowmask_mode = 0u;
        if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u)
        {
            uint ofs_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset & 65535u;
            shadowmask_mode = (*spvDescriptorSet0.lightmaps).data[ofs_1].flags;
            if (shadowmask_mode != 0u)
            {
                uint slice_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset >> uint(16);
                float2 scaled_uv = (uv2 * (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.zw) + (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.xy;
                float3 uvw_1 = float3(scaled_uv, float(slice_1));
                if (sc_use_lightmap_bicubic_filter())
                {
                    float3 param_48 = uvw_1;
                    float2 param_49 = (*spvDescriptorSet0.lightmaps).data[ofs_1].light_texture_size;
                    float4 _10641 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[8u + ofs_1], param_48, param_49, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    shadowmask = _10641.x;
                }
                else
                {
                    shadowmask = spvDescriptorSet1.lightmap_textures[8u + ofs_1].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw_1.xy, uint(rint(uvw_1.z)), level(0.0)).x;
                }
            }
        }
        spvUnsafeArray<float, 8> shadows;
        if (shadowmask_mode != 3u)
        {
            float4 pssm_coord;
            float blur_factor;
            float pssm_blend;
            float blur_factor2;
            for (uint i_2 = 0u; i_2 < directional_lights_count; i_2++)
            {
                if (!(((*spvDescriptorSet0.directional_lights).data[i_2].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
                {
                    continue;
                }
                bool _10682 = (*spvDescriptorSet0.directional_lights).data[i_2].bake_mode == 1u;
                bool _10691;
                if (_10682)
                {
                    _10691 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
                }
                else
                {
                    _10691 = _10682;
                }
                if (_10691)
                {
                    continue;
                }
                float shadow = 1.0;
                if ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_opacity > 0.001000000047497451305389404296875)
                {
                    float depth_z = -vertex0.z;
                    float3 light_dir = float3((*spvDescriptorSet0.directional_lights).data[i_2].direction);
                    float3 base_normal_bias = geo_normal * (1.0 - fast::max(0.0, dot(light_dir, -geo_normal)));
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                    {
                        float4 v = float4(vertex0, 1.0);
                        float3 normal_bias = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.x;
                        normal_bias -= (light_dir * dot(light_dir, normal_bias));
                        normal_bias += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.x + directional_shadow_offset));
                        float4 _10755 = v;
                        float3 _10757 = _10755.xyz + normal_bias;
                        v.x = _10757.x;
                        v.y = _10757.y;
                        v.z = _10757.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix1 * v;
                        blur_factor = 1.0;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                        {
                            float4 v_1 = float4(vertex0, 1.0);
                            float3 normal_bias_1 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y;
                            normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                            normal_bias_1 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _10808 = v_1;
                            float3 _10810 = _10808.xyz + normal_bias_1;
                            v_1.x = _10810.x;
                            v_1.y = _10810.y;
                            v_1.z = _10810.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_1;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                            {
                                float4 v_2 = float4(vertex0, 1.0);
                                float3 normal_bias_2 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z;
                                normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                                normal_bias_2 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _10866 = v_2;
                                float3 _10868 = _10866.xyz + normal_bias_2;
                                v_2.x = _10868.x;
                                v_2.y = _10868.y;
                                v_2.z = _10868.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_2;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                float4 v_3 = float4(vertex0, 1.0);
                                float3 normal_bias_3 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w;
                                normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                                normal_bias_3 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                float4 _10917 = v_3;
                                float3 _10919 = _10917.xyz + normal_bias_3;
                                v_3.x = _10919.x;
                                v_3.y = _10919.y;
                                v_3.z = _10919.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_3;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    uint param_50 = i_2;
                    bool blend_split = sc_directional_light_blend_split(param_50);
                    float blend_split_weight = float(blend_split);
                    float2 param_51 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                    float4 param_52 = pssm_coord;
                    float param_53 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_51, param_52, param_53, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    if (blend_split)
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                        {
                            float4 v_4 = float4(vertex0, 1.0);
                            float3 normal_bias_4 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y;
                            normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                            normal_bias_4 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _11011 = v_4;
                            float3 _11013 = _11011.xyz + normal_bias_4;
                            v_4.x = _11013.x;
                            v_4.y = _11013.y;
                            v_4.z = _11013.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_4;
                            pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x, depth_z);
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                            {
                                float4 v_5 = float4(vertex0, 1.0);
                                float3 normal_bias_5 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z;
                                normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                                normal_bias_5 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _11084 = v_5;
                                float3 _11086 = _11084.xyz + normal_bias_5;
                                v_5.x = _11086.x;
                                v_5.y = _11086.y;
                                v_5.z = _11086.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_5;
                                pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y, depth_z);
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                                {
                                    float4 v_6 = float4(vertex0, 1.0);
                                    float3 normal_bias_6 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w;
                                    normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                    normal_bias_6 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                    float4 _11155 = v_6;
                                    float3 _11157 = _11155.xyz + normal_bias_6;
                                    v_6.x = _11157.x;
                                    v_6.y = _11157.y;
                                    v_6.z = _11157.z;
                                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_6;
                                    pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z, depth_z);
                                    blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                                }
                                else
                                {
                                    pssm_blend = 0.0;
                                    blur_factor2 = 1.0;
                                }
                            }
                        }
                        pssm_coord /= float4(pssm_coord.w);
                        float2 param_54 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                        float4 param_55 = pssm_coord;
                        float param_56 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                        float shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_54, param_55, param_56, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                        shadow = mix(shadow, shadow2, pssm_blend);
                    }
                    if (shadowmask_mode == 1u)
                    {
                        shadow = mix(shadow, shadowmask, smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z));
                    }
                    else
                    {
                        if (shadowmask_mode == 2u)
                        {
                            shadow = shadowmask * mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z));
                        }
                        else
                        {
                            shadow = mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z));
                        }
                    }
                }
                if (i_2 == 0u)
                {
                    shadow *= sun_shadow;
                    if (sc_use_screen_space_shadows())
                    {
                        float contact_shadow = spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x;
                        float3 contact_plane = cross(vertex_ddx, vertex_ddy);
                        contact_plane *= (sign(dot(contact_plane, view)) / fast::max(length(contact_plane), 9.9999996826552253889678874634872e-21));
                        contact_shadow = mix(1.0, contact_shadow, smoothstep(0.0, 0.25, dot(contact_plane, float3((*spvDescriptorSet0.directional_lights).data[i_2].direction))));
                        shadow *= contact_shadow;
                    }
                }
                shadows[i_2] = shadow;
            }
        }
        else
        {
            shadows[0] = shadowmask;
        }
        uint param_57 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_57);
        float _11382;
        for (uint i_3 = 0u; i_3 < directional_lights_count_1; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _11355 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _11364;
            if (_11355)
            {
                _11364 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _11364 = _11355;
            }
            if (_11364)
            {
                continue;
            }
            float shadow_1 = 1.0;
            shadow_1 = mix(1.0, shadows[i_3], (*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity);
            float param_58 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows())
            {
                _11382 = (*spvDescriptorSet0.directional_lights).data[i_3].size;
            }
            else
            {
                _11382 = 0.0;
            }
            float size_A = _11382;
            uint param_59 = i_3;
            float3 param_60 = vertex0;
            uint param_61 = i_3;
            float3 param_62 = vertex0;
            uint param_63 = i_3;
            float3 param_64 = vertex0;
            float3 param_65 = normal;
            float3 param_66 = float3((*spvDescriptorSet0.directional_lights).data[i_3].direction);
            float3 param_67 = view;
            float param_68 = size_A;
            float3 param_69 = (((float3((*spvDescriptorSet0.directional_lights).data[i_3].color) * (*spvDescriptorSet0.directional_lights).data[i_3].energy) * tint) * directional_cloud_projector(param_59, param_60, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_61, param_62, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_63, param_64, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b));
            bool param_70 = true;
            float param_71 = shadow_1;
            float3 param_72 = f0;
            float param_73 = roughness;
            float param_74 = metallic;
            float param_75 = (*spvDescriptorSet0.directional_lights).data[i_3].specular;
            float3 param_76 = albedo;
            float param_77 = alpha;
            float2 param_78 = screen_uv;
            float3 param_79 = energy_compensation;
            float3 param_80 = backlight;
            float3 param_81 = binormal;
            float3 param_82 = tangent;
            float param_83 = anisotropy;
            float3 param_84 = diffuse_light;
            float3 param_85 = direct_specular_light;
            light_compute(param_65, param_66, param_67, param_68, param_69, param_70, param_71, param_72, param_73, param_74, param_75, param_76, param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, param_85);
            alpha = param_77;
            diffuse_light = param_84;
            direct_specular_light = param_85;
        }
    }
    uint param_86 = 8u;
    uint omni_light_count = sc_omni_lights(param_86);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _11487;
    for (uint i_4 = 0u; i_4 < omni_light_count; i_4++)
    {
        if (i_4 > 3u)
        {
            _11487 = (omni_indices.y >> ((i_4 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11487 = (omni_indices.x >> (i_4 * 8u)) & 255u;
        }
        uint light_index = _11487;
        if ((i_4 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_87 = light_index;
        float3 param_88 = vertex0;
        float3 param_89 = view;
        float3 param_90 = normal;
        float3 param_91 = vertex_ddx;
        float3 param_92 = vertex_ddy;
        float3 param_93 = f0;
        float param_94 = roughness;
        float param_95 = metallic;
        float param_96 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_97 = albedo;
        float param_98 = alpha;
        float2 param_99 = screen_uv;
        float3 param_100 = energy_compensation;
        float3 param_101 = backlight;
        float3 param_102 = binormal;
        float3 param_103 = tangent;
        float param_104 = anisotropy;
        float3 param_105 = diffuse_light;
        float3 param_106 = direct_specular_light;
        light_process_omni(param_87, param_88, param_89, param_90, param_91, param_92, param_93, param_94, param_95, param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, positional_shadow_offset, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_98;
        diffuse_light = param_105;
        direct_specular_light = param_106;
    }
    uint param_107 = 8u;
    uint spot_light_count = sc_spot_lights(param_107);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _11580;
    for (uint i_5 = 0u; i_5 < spot_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _11580 = (spot_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11580 = (spot_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index_1 = _11580;
        if ((i_5 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_108 = light_index_1;
        float3 param_109 = vertex0;
        float3 param_110 = view;
        float3 param_111 = normal;
        float3 param_112 = vertex_ddx;
        float3 param_113 = vertex_ddy;
        float3 param_114 = f0;
        float param_115 = roughness;
        float param_116 = metallic;
        float param_117 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_118 = albedo;
        float param_119 = alpha;
        float2 param_120 = screen_uv;
        float3 param_121 = energy_compensation;
        float3 param_122 = backlight;
        float3 param_123 = binormal;
        float3 param_124 = tangent;
        float param_125 = anisotropy;
        float3 param_126 = diffuse_light;
        float3 param_127 = direct_specular_light;
        light_process_spot(param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115, param_116, param_117, param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125, param_126, param_127, positional_shadow_offset, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_119;
        diffuse_light = param_126;
        direct_specular_light = param_127;
    }
    uint param_128 = 8u;
    uint area_light_count = sc_area_lights(param_128);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _11673;
    for (uint i_6 = 0u; i_6 < area_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _11673 = (area_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11673 = (area_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_2 = _11673;
        if ((i_6 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_129 = light_index_2;
        float3 param_130 = vertex0;
        float3 param_131 = view;
        float3 param_132 = normal;
        float3 param_133 = vertex_ddx;
        float3 param_134 = vertex_ddy;
        float3 param_135 = f0;
        float param_136 = roughness;
        float param_137 = metallic;
        float param_138 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_139 = albedo;
        float param_140 = alpha;
        float2 param_141 = screen_uv;
        float3 param_142 = energy_compensation;
        float3 param_143 = backlight;
        float3 param_144 = binormal;
        float3 param_145 = tangent;
        float param_146 = anisotropy;
        float3 param_147 = diffuse_light;
        float3 param_148 = direct_specular_light;
        light_process_area(param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, param_138, param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_140;
        diffuse_light = param_147;
        direct_specular_light = param_148;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (1.0 - metallic);
    ambient_light *= (1.0 - metallic);
    float4 out_color = float4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    float4 _11778 = out_color;
    float3 _11785 = mix(_11778.xyz, fog.xyz, float3(fog.w));
    out_color.x = _11785.x;
    out_color.y = _11785.y;
    out_color.z = _11785.z;
    float4 _11792 = out_color;
    float3 _11796 = _11792.xyz / float3(sc_luminance_multiplier());
    out_color.x = _11796.x;
    out_color.y = _11796.y;
    out_color.z = _11796.z;
    out.frag_color = out_color;
    if (sc_float_color_dither())
    {
        float2 param_149 = gl_FragCoord.xy;
        float3 param_150 = out.frag_color.xyz;
        float3 param_151 = float_color_dither_noise(param_149);
        float3 _11817 = float_color_dither(param_150, param_151);
        out.frag_color.x = _11817.x;
        out.frag_color.y = _11817.y;
        out.frag_color.z = _11817.z;
    }
    else
    {
        if (sc_use_material_debanding())
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _11844 = out.frag_color;
            float3 _11846 = _11844.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _11846.x;
            out.frag_color.y = _11846.y;
            out.frag_color.z = _11846.z;
        }
    }
    return out;
}

