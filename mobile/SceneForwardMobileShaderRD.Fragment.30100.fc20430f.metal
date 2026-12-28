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

constant uint _789 = {};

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

constant spvUnsafeArray<float, 16> _1514 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float2 uv_interp [[user(locn3)]];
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
bool sc_camera_cutout_off(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 32u) != 0u;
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
bool m_camera_cutout_discard(thread const float3& m_p_world, thread const float4x4& m_p_inv_view, thread const float4x4& m_p_projection, thread const float2& m_p_frag, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    bool _1426;
    if (!false)
    {
        _1426 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _1426 = false;
    }
    if (_1426)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1452;
    if (m_p_projection[3].w == 1.0)
    {
        _1452 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1452 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1452;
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
    return m_w > ((_1514[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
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
    bool _1621 = any(m_uv < float2(0.0));
    bool _1628;
    if (!_1621)
    {
        _1628 = any(m_uv > float2(1.0));
    }
    else
    {
        _1628 = _1621;
    }
    if (_1628)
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
    bool _1556 = any(m_uv < float2(0.0));
    bool _1563;
    if (!_1556)
    {
        _1563 = any(m_uv > float2(1.0));
    }
    else
    {
        _1563 = _1556;
    }
    if (_1563)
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
    bool _1681 = m_ts.x < 5;
    bool _1688;
    if (!_1681)
    {
        _1688 = m_ts.y < 2;
    }
    else
    {
        _1688 = _1681;
    }
    if (_1688)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _1708 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _1726;
    if (!_1708)
    {
        _1726 = abs(m_ground_wet_map.read(uint2(int2(4, m_ts.y - 1)), 0).w - 6.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _1726 = _1708;
    }
    bool _1733;
    if (!_1726)
    {
        _1733 = m_r.z <= 0.0;
    }
    else
    {
        _1733 = _1726;
    }
    if (_1733)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_p_xz - m_r.xy) / float2(m_r.z);
    bool _1748 = any(m_uv < float2(0.0));
    bool _1755;
    if (!_1748)
    {
        _1755 = any(m_uv > float2(1.0));
    }
    else
    {
        _1755 = _1748;
    }
    if (_1755)
    {
        return float4(0.0);
    }
    int m_blocks = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _1771 = m_ts.x > m_k;
        bool _1791;
        if (_1771)
        {
            _1791 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _1791 = _1771;
        }
        m_blocks += int(_1791);
    }
    bool _1802 = m_ts.x > 5;
    bool _1819;
    if (_1802)
    {
        _1819 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _1819 = _1802;
    }
    bool _1824 = m_ts.x > 6;
    bool _1841;
    if (_1824)
    {
        _1841 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _1841 = _1824;
    }
    bool _1846 = m_ts.x > 7;
    bool _1863;
    if (_1846)
    {
        _1863 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _1863 = _1846;
    }
    int m_at = (((m_blocks - 1) - int(_1819)) - int(_1841)) - int(_1863);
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
    float2 _591;
    if (n.z >= 0.0)
    {
        _591 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _591 = oct_wrap(param);
    }
    n.x = _591.x;
    n.y = _591.y;
    float3 _606 = n;
    float2 _611 = (_606.xy * 0.5) + float2(0.5);
    n.x = _611.x;
    n.y = _611.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _623 = vec3_to_oct(param);
    float2 uv = _623;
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
float4 fog_process(thread const float3& vertex0, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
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
            float _7982;
            if (dist > 0.0)
            {
                _7982 = s / dist;
            }
            else
            {
                _7982 = 0.0;
            }
            float y_s = mix(cam_y, y, _7982);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _8004;
            if (u < 0.001000000047497451305389404296875)
            {
                _8004 = 1.0 - (0.5 * u);
            }
            else
            {
                _8004 = (1.0 - exp(-u)) / u;
            }
            float g = _8004;
            float tau = ((fast::max(scene_data_block.data.fog_height_density, 0.0) * (dist - s)) * exp(fast::min((-k) * (fast::min(y_s, y) - scene_data_block.data.fog_height), 60.0))) * g;
            if (sc_use_depth_fog(draw_call))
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
    int3 _7621 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_7621.xy), uint(_7621.z), 0).xy;
    int3 _7642 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_7642.xy), uint(_7642.z), 0).x;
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
    bool _1324 = any(uv < float2(0.0));
    bool _1331;
    if (!_1324)
    {
        _1331 = any(uv > float2(1.0));
    }
    else
    {
        _1331 = _1324;
    }
    if (_1331)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    if (cloud_sky_data.info.x < 0.5)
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
    float2 _6921;
    if (n.z >= 0.0)
    {
        _6921 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _6921 = octahedron_wrap(param);
    }
    n.x = _6921.x;
    n.y = _6921.y;
    float3 _6936 = n;
    float2 _6940 = (_6936.xy * 0.5) + float2(0.5);
    n.x = _6940.x;
    n.y = _6940.y;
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
    int3 _6987 = tex_pos;
    int2 _6992 = (_6987.xy * int2(8)) + int2(1);
    tex_pos.x = _6992.x;
    tex_pos.y = _6992.y;
    float3 param = cam_normal;
    float2 _7002 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_7002 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 specular_accum;
    float3 specular_posf;
    if (use_specular)
    {
        specular_accum = float3(0.0);
        float3 param_1 = cam_specular_normal;
        float2 _7020 = octahedron_encode(param_1);
        specular_posf = (float3(tex_pos) + float3(_7020 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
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
        float3 _7164 = pos_uvw;
        float2 _7166 = _7164.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _7166.x;
        pos_uvw.y = _7166.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        if (use_specular)
        {
            float3 specular = float3(0.0);
            float3 pos_uvw_1 = specular_posf;
            float3 _7216 = pos_uvw_1;
            float2 _7218 = _7216.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
            pos_uvw_1.x = _7218.x;
            pos_uvw_1.y = _7218.y;
            pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
            if (roughness < 0.9900000095367431640625)
            {
                float3 _7246 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
                specular = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, _7246.xy, uint(rint(_7246.z)), level(0.0)).xyz;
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
        float _7282 = diffuse_accum.w;
        float4 _7283 = diffuse_accum;
        float3 _7286 = _7283.xyz / float3(_7282);
        diffuse_accum.x = _7286.x;
        diffuse_accum.y = _7286.y;
        diffuse_accum.z = _7286.z;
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
uint sc_reflection_probes(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(18)) & 3u;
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
    bool _6323 = reflections.data[ref_index].intensity > 0.0;
    bool _6329;
    if (_6323)
    {
        _6329 = reflection_accum.w < 1.0;
    }
    else
    {
        _6329 = _6323;
    }
    if (_6329)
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
        float3 _6421 = float3(reflection_uv, reflections.data[ref_index].index);
        float3 _6436 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _6421.xy, uint(rint(_6421.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 reflection;
        reflection.x = _6436.x;
        reflection.y = _6436.y;
        reflection.z = _6436.z;
        reflection.w = reflection_blend;
        float _6446 = reflection.w;
        float4 _6447 = reflection;
        float3 _6449 = _6447.xyz * _6446;
        reflection.x = _6449.x;
        reflection.y = _6449.y;
        reflection.z = _6449.z;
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
            float3 _6507 = float3(ambient_uv, reflections.data[ref_index].index);
            float3 _6516 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _6507.xy, uint(rint(_6507.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(4.2535293329816107476463022935565e+37));
            float4 ambient_out;
            ambient_out.x = _6516.x;
            ambient_out.y = _6516.y;
            ambient_out.z = _6516.z;
            ambient_out.w = ambient_blend;
            float _6526 = ambient_out.w;
            float4 _6527 = ambient_out;
            float3 _6529 = _6527.xyz * _6526;
            ambient_out.x = _6529.x;
            ambient_out.y = _6529.y;
            ambient_out.z = _6529.z;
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
            float _6559 = ambient_out_1.w;
            float4 _6560 = ambient_out_1;
            float3 _6562 = _6560.xyz * _6559;
            ambient_out_1.x = _6562.x;
            ambient_out_1.y = _6562.y;
            ambient_out_1.z = _6562.z;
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
float sample_directional_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_directional_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _3667 = float4(pos, depth, 1.0);
        float4 _3670 = _3667;
        _3670.z = _3667.w;
        return shadow.sample_compare(shadow_sampler, _3670.xy / _3670.z, _3667.z / _3670.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(draw_call); i++)
    {
        float4 _3736 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _3739 = _3736;
        _3739.z = _3736.w;
        avg += shadow.sample_compare(shadow_sampler, _3739.xy / _3739.z, _3736.z / _3739.z);
    }
    return avg * (1.0 / float(sc_directional_soft_shadow_samples(draw_call)));
}

static inline __attribute__((always_inline))
bool sc_use_screen_space_shadows(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 4u) != 0u;
}

static inline __attribute__((always_inline))
float blur_shadow(thread const float& shadow)
{
    return shadow;
}

static inline __attribute__((always_inline))
bool sc_use_light_soft_shadows(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _1008 = cloud_sky_data.info.x < 0.5;
    bool _1016;
    if (!_1008)
    {
        _1016 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1016 = _1008;
    }
    if (_1016)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1034 = any(uv < float2(0.0));
    bool _1041;
    if (!_1034)
    {
        _1041 = any(uv > float2(1.0));
    }
    else
    {
        _1041 = _1034;
    }
    if (_1041)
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
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _1190 = all(uv >= float2(0.0));
    bool _1196;
    if (_1190)
    {
        _1196 = all(uv <= float2(1.0));
    }
    else
    {
        _1196 = _1190;
    }
    bool inside = _1196;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1209;
        if (inside)
        {
            _1209 = proj.xyz * proj.w;
        }
        else
        {
            _1209 = float3(1.0);
        }
        return _1209;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1229;
    if (inside)
    {
        _1229 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1229 = 1.0;
    }
    float far_w = _1229;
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
float directional_volume_shadow(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture3d<float> volume_shadow_texture)
{
    float4 u = directional_lights.data[p_index].volume_shadow_u;
    if (all(u == float4(0.0)))
    {
        return 1.0;
    }
    float4 v4 = float4(p_vertex, 1.0);
    float3 uvw = float3(dot(v4, u), dot(v4, directional_lights.data[p_index].volume_shadow_v), dot(v4, directional_lights.data[p_index].volume_shadow_w));
    bool _6614 = any(uvw.xy < float2(0.0));
    bool _6622;
    if (!_6614)
    {
        _6622 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _6622 = _6614;
    }
    bool _6629;
    if (!_6622)
    {
        _6629 = uvw.z < 0.0;
    }
    else
    {
        _6629 = _6622;
    }
    if (_6629)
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
    bool _6738 = any(uvw.xy < float2(0.0));
    bool _6746;
    if (!_6738)
    {
        _6746 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _6746 = _6738;
    }
    bool _6753;
    if (!_6746)
    {
        _6753 = uvw.z <= 0.0;
    }
    else
    {
        _6753 = _6746;
    }
    if (_6753)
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
    float w2 = alpha2 / v2;
    return ((alpha2 * w2) * w2) * 0.3183098733425140380859375;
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
uint sc_omni_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(12)) & 3u;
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
float sample_omni_pcf_shadow(depth2d<float> shadow, thread const float& blur_scale, thread const float2& coord, thread const float4& uv_rect, thread const float2& flip_offset, thread const float& depth, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float2 pos = (coord * 0.5) + float2(0.5);
        pos = uv_rect.xy + (pos * uv_rect.zw);
        float4 _3872 = float4(pos, depth, 1.0);
        float4 _3875 = _3872;
        _3875.z = _3872.w;
        return shadow.sample_compare(shadow_sampler, _3875.xy / _3875.z, _3872.z / _3875.z);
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
        float4 _3984 = float4(sample_coord, depth, 1.0);
        float4 _3987 = _3984;
        _3987.z = _3984.w;
        avg += shadow.sample_compare(shadow_sampler, _3987.xy / _3987.z, _3984.z / _3987.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples(draw_call)));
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
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& binormal, thread const float3& tangent, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    float omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    float size = 0.0;
    bool _4054 = sc_use_light_soft_shadows(draw_call);
    bool _4061;
    if (_4054)
    {
        _4061 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _4061 = _4054;
    }
    if (_4061)
    {
        float t = omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _4082 = omni_attenuation > 1.1754943508222875079687365372222e-38;
    bool _4089;
    if (_4082)
    {
        _4089 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _4089 = _4082;
    }
    if (_4089)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _4100 = base_uv_rect;
        float2 _4102 = _4100.xy + texel_size;
        base_uv_rect.x = _4102.x;
        base_uv_rect.y = _4102.y;
        float4 _4109 = base_uv_rect;
        float2 _4111 = _4109.zw - (texel_size * 2.0);
        base_uv_rect.z = _4111.x;
        base_uv_rect.w = _4111.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _4125;
        if (positional_shadow_offset > 0.0)
        {
            _4125 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _4125 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _4125;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _4179 = sc_use_light_soft_shadows(draw_call);
        bool _4186;
        if (_4179)
        {
            _4186 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _4186 = _4179;
        }
        if (_4186)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent_1 * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _4308 = uv_rect;
                    float2 _4310 = _4308.xy + flip_offset;
                    uv_rect.x = _4310.x;
                    uv_rect.y = _4310.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _4321 = pos.z;
                float3 _4322 = pos;
                float2 _4325 = _4322.xy / float2(_4321);
                pos.x = _4325.x;
                pos.y = _4325.y;
                float3 _4330 = pos;
                float2 _4334 = (_4330.xy * 0.5) + float2(0.5);
                pos.x = _4334.x;
                pos.y = _4334.y;
                float3 _4341 = pos;
                float2 _4346 = uv_rect.xy + (_4341.xy * uv_rect.zw);
                pos.x = _4346.x;
                pos.y = _4346.y;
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
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent_1 * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _4444 = uv_rect_1;
                        float2 _4446 = _4444.xy + flip_offset;
                        uv_rect_1.x = _4446.x;
                        uv_rect_1.y = _4446.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _4457 = pos_1.z;
                    float3 _4458 = pos_1;
                    float2 _4461 = _4458.xy / float2(_4457);
                    pos_1.x = _4461.x;
                    pos_1.y = _4461.y;
                    float3 _4466 = pos_1;
                    float2 _4470 = (_4466.xy * 0.5) + float2(0.5);
                    pos_1.x = _4470.x;
                    pos_1.y = _4470.y;
                    float3 _4477 = pos_1;
                    float2 _4482 = uv_rect_1.xy + (_4477.xy * uv_rect_1.zw);
                    pos_1.x = _4482.x;
                    pos_1.y = _4482.y;
                    float4 _4495 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _4498 = _4495;
                    _4498.z = _4495.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _4498.xy / _4498.z, _4495.z / _4498.z);
                }
                shadow /= float(sc_penumbra_shadow_samples(draw_call));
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
                float4 _4528 = uv_rect_2;
                float2 _4530 = _4528.xy + flip_offset;
                uv_rect_2.x = _4530.x;
                uv_rect_2.y = _4530.y;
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), omni_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(omni_lights.data[idx].color);
    bool _4588 = sc_use_light_projector(draw_call);
    bool _4597;
    if (_4588)
    {
        _4597 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _4597 = _4588;
    }
    if (_4597)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _4634 = local_v.z;
        float3 _4635 = local_v;
        float2 _4638 = _4635.xy / float2(_4634);
        local_v.x = _4638.x;
        local_v.y = _4638.y;
        float3 _4643 = local_v;
        float2 _4647 = (_4643.xy * 0.5) + float2(0.5);
        local_v.x = _4647.x;
        local_v.y = _4647.y;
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
            float _4709 = local_v_ddx.z;
            float3 _4710 = local_v_ddx;
            float2 _4713 = _4710.xy / float2(_4709);
            local_v_ddx.x = _4713.x;
            local_v_ddx.y = _4713.y;
            float3 _4718 = local_v_ddx;
            float2 _4722 = (_4718.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _4722.x;
            local_v_ddx.y = _4722.y;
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
            float _4765 = local_v_ddy.z;
            float3 _4766 = local_v_ddy;
            float2 _4769 = _4766.xy / float2(_4765);
            local_v_ddy.x = _4769.x;
            local_v_ddy.y = _4769.y;
            float3 _4774 = local_v_ddy;
            float2 _4778 = (_4774.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _4778.x;
            local_v_ddy.y = _4778.y;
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
uint sc_spot_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(14)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
float sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _3769 = float4(pos, depth, 1.0);
        float4 _3772 = _3769;
        _3772.z = _3769.w;
        return shadow.sample_compare(shadow_sampler, _3772.xy / _3772.z, _3769.z / _3772.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float4 _3833 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _3836 = _3833;
        _3836.z = _3833.w;
        avg += shadow.sample_compare(shadow_sampler, _3836.xy / _3836.z, _3833.z / _3836.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples(draw_call)));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& binormal, thread const float3& tangent, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights)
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
    bool _4941 = sc_use_light_soft_shadows(draw_call);
    bool _4948;
    if (_4941)
    {
        _4948 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _4948 = _4941;
    }
    if (_4948)
    {
        float t = spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _4969 = spot_attenuation > 1.1754943508222875079687365372222e-38;
    bool _4976;
    if (_4969)
    {
        _4976 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _4976 = _4969;
    }
    if (_4976)
    {
        float3 normal_bias = ((normal * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(normal, light_rel_vec_norm)));
        float3 _4997;
        if (positional_shadow_offset > 0.0)
        {
            _4997 = light_rel_vec_norm * positional_shadow_offset;
        }
        else
        {
            _4997 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _4997;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _5032 = sc_use_light_soft_shadows(draw_call);
        bool _5039;
        if (_5032)
        {
            _5039 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5039 = _5032;
        }
        if (_5039)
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
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                uv_size *= penumbra;
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _5218 = float4(suv_1, splane.z, 1.0);
                    float4 _5221 = _5218;
                    _5221.z = _5218.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _5221.xy / _5221.z, _5218.z / _5221.z);
                }
                shadow /= float(sc_penumbra_shadow_samples(draw_call));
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
            shadow = mix(1.0, sample_pcf_shadow(shadow_atlas, param_4, param_5, param_6, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), spot_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(spot_lights.data[idx].color);
    bool _5276 = sc_use_light_projector(draw_call);
    bool _5284;
    if (_5276)
    {
        _5284 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5284 = _5276;
    }
    if (_5284)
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
    float _2016;
    if (p_x >= 0.0)
    {
        _2016 = res;
    }
    else
    {
        _2016 = 3.1415927410125732421875 - res;
    }
    return _2016;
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
    float g0 = acos(fast::clamp(dot(-n0, n1), -1.0, 1.0));
    float g1 = acos(fast::clamp(dot(-n1, n2), -1.0, 1.0));
    float g2 = acos(fast::clamp(dot(-n2, n3), -1.0, 1.0));
    float g3 = acos(fast::clamp(dot(-n3, n0), -1.0, 1.0));
    float angle_sum = ((g0 + g1) + g2) + g3;
    return fast::clamp(angle_sum - 6.283185482025146484375, 0.0, 6.283185482025146484375);
}

static inline __attribute__((always_inline))
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float3& backlight, thread const float3& binormal, thread const float3& tangent, thread const float& anisotropy, thread float3& diffuse_light, thread float3& specular_light, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    float EPSILON = 1.0000000116860974230803549289703e-07;
    float3 area_width = float3(area_lights.data[idx].area_width);
    float3 area_height = float3(area_lights.data[idx].area_height);
    bool _5473 = dot(area_width, area_width) < EPSILON;
    bool _5482;
    if (!_5473)
    {
        _5482 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _5482 = _5473;
    }
    if (_5482)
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
    bool _5583 = light_attenuation_raw > 1.1754943508222875079687365372222e-38;
    bool _5590;
    if (_5583)
    {
        _5590 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5590 = _5583;
    }
    if (_5590)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _5601 = base_uv_rect;
        float2 _5603 = _5601.xy + texel_size;
        base_uv_rect.x = _5603.x;
        base_uv_rect.y = _5603.y;
        float4 _5610 = base_uv_rect;
        float2 _5612 = _5610.zw - (texel_size * 2.0);
        base_uv_rect.z = _5612.x;
        base_uv_rect.w = _5612.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _5664 = sc_use_light_soft_shadows(draw_call);
        bool _5671;
        if (_5664)
        {
            _5671 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5671 = _5664;
        }
        if (_5671)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent_1 * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _5787 = pos.z;
                float3 _5788 = pos;
                float2 _5791 = _5788.xy / float2(_5787);
                pos.x = _5791.x;
                pos.y = _5791.y;
                float3 _5796 = pos;
                float2 _5800 = (_5796.xy * 0.5) + float2(0.5);
                pos.x = _5800.x;
                pos.y = _5800.y;
                float3 _5807 = pos;
                float2 _5812 = uv_rect.xy + (_5807.xy * uv_rect.zw);
                pos.x = _5812.x;
                pos.y = _5812.y;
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
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent_1 * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _5907 = pos_1.z;
                    float3 _5908 = pos_1;
                    float2 _5911 = _5908.xy / float2(_5907);
                    pos_1.x = _5911.x;
                    pos_1.y = _5911.y;
                    float3 _5916 = pos_1;
                    float2 _5920 = (_5916.xy * 0.5) + float2(0.5);
                    pos_1.x = _5920.x;
                    pos_1.y = _5920.y;
                    float3 _5927 = pos_1;
                    float2 _5932 = uv_rect_1.xy + (_5927.xy * uv_rect_1.zw);
                    pos_1.x = _5932.x;
                    pos_1.y = _5932.y;
                    float4 _5945 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _5948 = _5945;
                    _5948.z = _5945.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _5948.xy / _5948.z, _5945.z / _5948.z);
                }
                shadow /= float(sc_penumbra_shadow_samples(draw_call));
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), area_lights.data[idx].shadow_opacity);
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
float sc_packed_2(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_2;
}

static inline __attribute__((always_inline))
float sc_luminance_multiplier(constant DrawCall& draw_call)
{
    return sc_packed_2(draw_call);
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
    bool needs_full_hit_unused;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _8120;
        if ((record_fade & 128u) != 0u)
        {
            _8120 = threshold >= share;
        }
        else
        {
            _8120 = threshold < share;
        }
        if (_8120)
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
    float3 binormal_highp = in.binormal_interp;
    float3 tangent_highp = in.tangent_interp;
    float3 normal_highp = in.normal_interp;
    if (!gl_FrontFacing)
    {
        normal_highp = -normal_highp;
    }
    float2 uv = in.uv_interp;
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
    bool _8365;
    if (true)
    {
        _8365 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _8365 = true;
    }
    bool _8387;
    if (_8365)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _8387 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _8387 = _8365;
    }
    if (_8387)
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
    float3 _8887 = m_vegetation_light_tint(param_6, param_7);
    m_c = _8887;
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
    float _8969 = m_grass_mud_apply(param_11, param_12, param_13, param_14);
    m_c = param_14;
    float m_mud_c = _8969;
    m_c = mix(m_c, float3(0.300000011920928955078125, 0.2199999988079071044921875, 0.100000001490116119384765625) * in.m_v_tint, float3(m_salt * smoothstep(1.0 - m_salt, 1.2000000476837158203125 - (0.5 * m_salt), in.m_v_t)));
    float m_frost_c = in.m_v_frost * mix(0.4000000059604644775390625, 1.0, in.m_v_t);
    m_c = mix(m_c, float3(0.7799999713897705078125, 0.800000011920928955078125, 0.839999973773956298828125), float3(0.60000002384185791015625 * m_frost_c));
    float m_wet_c = in.m_v_wet * (1.0 - m_frost_c);
    m_c = mix(m_c, float3(0.85000002384185791015625), float3(in.m_v_snow));
    albedo_highp = mix(m_c, (m_c * 0.52499997615814208984375) / (float3(1.0) - (m_c * 0.4749999940395355224609375)), float3(0.5 * m_wet_c));
    roughness_highp = mix(mix(mix((mix(0.550000011920928955078125, 0.75, in.m_v_trod) * mix(1.0, m_wet_factor, 0.5 * m_wet_c)) * mix(1.0, 0.4000000059604644775390625, m_wet_c), 0.85000002384185791015625, m_mud_c), 0.949999988079071044921875, smoothstep(0.0, 0.5, m_v_burn)), 0.85000002384185791015625, m_frost_c);
    roughness_highp = mix(roughness_highp, 0.699999988079071044921875, in.m_v_snow);
    float _9049;
    if (in.m_v_hay >= 0.0)
    {
        _9049 = smoothstep(0.300000011920928955078125, 2.0, in.m_v_hay);
    }
    else
    {
        _9049 = 0.0;
    }
    float m_hay_dry = _9049;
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
    float3 _9207 = normal_map;
    float2 _9211 = (_9207.xy * 2.0) - float2(1.0);
    normal_map.x = _9211.x;
    normal_map.y = _9211.y;
    normal_map.z = sqrt(fast::max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy)));
    normal = fast::normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), float3(normal_map_depth)));
    if (anisotropy > 0.00999999977648258209228515625)
    {
        float3x3 rot = float3x3(float3(tangent), float3(binormal), float3(normal));
        tangent = fast::normalize(rot * float3(anisotropy_flow.x, anisotropy_flow.y, 0.0));
        binormal = fast::normalize(rot * float3(-anisotropy_flow.y, anisotropy_flow.x, 0.0));
    }
    bool _9283 = !sc_disable_fog(draw_call);
    bool _9290;
    if (_9283)
    {
        _9290 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _9290 = _9283;
    }
    if (_9290)
    {
        float3 param_16 = vertex0;
        fog = fog_process(param_16, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog(draw_call))
    {
        float2 fog_uv = screen_uv;
        float2 param_17 = fog_uv;
        float param_18 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_17, param_18, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(fog.xyz * fog.w, 1.0 - fog.w);
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _9343 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _9343.x;
            res.y = _9343.y;
            res.z = _9343.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _9364 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _9364.x;
            res.y = _9364.y;
            res.z = _9364.z;
        }
        float opacity = 1.0 - res.w;
        float3 _9377;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _9377 = res.xyz / float3(opacity);
        }
        else
        {
            _9377 = float3(0.0);
        }
        fog = float4(_9377, opacity);
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_19 = 8u;
    uint decal_count = sc_decals(param_19, draw_call);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _9419;
    float _9476;
    float _9490;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _9419 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _9419 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _9419;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _9461 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _9468;
        if (!_9461)
        {
            _9468 = any(uv_local > float3(1.0));
        }
        else
        {
            _9468 = _9461;
        }
        if (_9468)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _9476 = uv_local.y;
        }
        else
        {
            _9476 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _9490 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _9490 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _9476, _9490);
        if ((*spvDescriptorSet0.decals).data[decal_index].normal_fade > 0.0)
        {
            fade *= smoothstep((*spvDescriptorSet0.decals).data[decal_index].normal_fade, 1.0, (dot(geo_normal, float3((*spvDescriptorSet0.decals).data[decal_index].normal)) * 0.5) + 0.5);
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
            albedo = mix(albedo, decal_albedo.xyz, float3(decal_albedo.w * (*spvDescriptorSet0.decals).data[decal_index].albedo_mix));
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
                float3 _9680 = decal_normal;
                float2 _9686 = (_9680.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _9686.x;
                decal_normal.y = _9686.y;
                decal_normal.z = sqrt(fast::max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
                decal_normal = ((*spvDescriptorSet0.decals).data[decal_index].normal_xform * decal_normal.xzy).xyz;
                normal = fast::normalize(mix(normal, decal_normal, float3(decal_albedo.w)));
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
                ao = mix(ao, decal_orm.x, decal_albedo.w);
                roughness = mix(roughness, decal_orm.y, decal_albedo.w);
                metallic = mix(metallic, decal_orm.z, decal_albedo.w);
            }
        }
        if (any((*spvDescriptorSet0.decals).data[decal_index].emission_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps(draw_call))
            {
                emission += ((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
            else
            {
                emission += ((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), level(0.0)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
        }
    }
    if (sc_scene_roughness_limiter_enabled(draw_call))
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
    float sky_light_clouds = cloud_sky_light(param_20, param_21, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
    if (sc_scene_use_reflection_cubemap(draw_call))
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
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 1u) != 0u)
    {
        ambient_light = (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.xyz;
        if (sc_scene_use_ambient_cubemap(draw_call))
        {
            float3 ambient_dir = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * indirect_normal;
            float roughness_lod = 7.0;
            float3 param_24 = ambient_dir;
            float2 param_25 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
            float2 ambient_uv = vec3_to_oct_with_border(param_24, param_25);
            float3 octmap_ambient = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ambient_uv, level(roughness_lod)).xyz;
            float3 sky_ambient = fast::min(octmap_ambient * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
            ambient_light = mix(ambient_light, sky_ambient, float3((*spvDescriptorSet1.scene_data_block).data.ambient_color_sky_mix));
        }
    }
    if (sc_use_sdfgi(draw_call))
    {
        float3 cam_pos = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * vertex0;
        float3 cam_normal = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * indirect_normal;
        float3 cam_reflection = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * reflect(-view, indirect_normal);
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
            bool _10207 = any(cascade_pos < float3(0.0));
            bool _10216;
            if (!_10207)
            {
                _10216 = any(cascade_pos >= float3((*spvDescriptorSet0.sdfgi).cascade_probe_size));
            }
            else
            {
                _10216 = _10207;
            }
            if (_10216)
            {
                continue;
            }
            cascade = i_1;
            break;
        }
        if (cascade < 8u)
        {
            bool use_specular = true;
            uint param_26 = cascade;
            float3 param_27 = cascade_pos;
            float3 param_28 = cam_pos;
            float3 param_29 = cam_normal;
            float3 param_30 = cam_reflection;
            bool param_31 = use_specular;
            float param_32 = roughness;
            float3 param_33;
            float3 param_34;
            float param_35;
            sdfgi_process(param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, param_34, param_35, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
            float3 diffuse = param_33;
            float3 specular_1 = param_34;
            float blend = param_35;
            diffuse *= (*spvDescriptorSet0.sdfgi).energy;
            specular_1 *= (*spvDescriptorSet0.sdfgi).energy;
            if (blend > 0.0)
            {
                if (cascade == ((*spvDescriptorSet0.sdfgi).max_cascades - 1u))
                {
                    diffuse = mix(diffuse, ambient_light, float3(blend));
                    specular_1 = mix(specular_1, indirect_specular_light, float3(blend));
                }
                else
                {
                    cascade_pos = (cam_pos - float3((*spvDescriptorSet0.sdfgi).cascades[cascade + 1u].position)) * (*spvDescriptorSet0.sdfgi).cascades[cascade + 1u].to_probe;
                    uint param_36 = cascade + 1u;
                    float3 param_37 = cascade_pos;
                    float3 param_38 = cam_pos;
                    float3 param_39 = cam_normal;
                    float3 param_40 = cam_reflection;
                    bool param_41 = use_specular;
                    float param_42 = roughness;
                    float3 param_43;
                    float3 param_44;
                    float param_45;
                    sdfgi_process(param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
                    float3 diffuse2 = param_43;
                    float3 specular2 = param_44;
                    float blend2 = param_45;
                    diffuse = mix(diffuse, diffuse2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                    specular_1 = mix(specular_1, specular2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                }
            }
            ambient_light = diffuse;
            indirect_specular_light = specular_1;
        }
    }
    if (sc_use_ssao(draw_call))
    {
        float2 param_46 = screen_uv;
        float ssao = spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_46, (*spvDescriptorSet1.scene_data_block))).x;
        ao = fast::min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, fast::max(ao_light_affect, (*spvDescriptorSet1.scene_data_block).data.ssao_light_affect), (*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect);
    }
    uint param_47 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_47, draw_call);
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
        uint _10432;
        for (uint i_2 = 0u; i_2 < reflection_probe_count; i_2++)
        {
            if (i_2 > 3u)
            {
                _10432 = (reflection_indices.y >> ((i_2 - 4u) * 8u)) & 255u;
            }
            else
            {
                _10432 = (reflection_indices.x >> (i_2 * 8u)) & 255u;
            }
            uint reflection_index = _10432;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _10457 = reflection_accum.w >= 1.0;
            bool _10463;
            if (_10457)
            {
                _10463 = ambient_accum.w >= 1.0;
            }
            else
            {
                _10463 = _10457;
            }
            if (_10463)
            {
                break;
            }
            uint param_48 = reflection_index;
            float3 param_49 = vertex0;
            float3 param_50 = ref_vec_1;
            float3 param_51 = normal;
            float param_52 = roughness;
            float3 param_53 = ambient_light;
            float4 param_54 = ambient_accum;
            float4 param_55 = reflection_accum;
            reflection_process(param_48, param_49, param_50, param_51, param_52, param_53, param_54, param_55, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            ambient_accum = param_54;
            reflection_accum = param_55;
        }
        if (ambient_accum.w < 1.0)
        {
            float _10495 = ambient_accum.w;
            float4 _10498 = ambient_accum;
            float3 _10500 = (ambient_light * (1.0 - _10495)) + _10498.xyz;
            ambient_accum.x = _10500.x;
            ambient_accum.y = _10500.y;
            ambient_accum.z = _10500.z;
        }
        if (reflection_accum.w < 1.0)
        {
            float _10514 = reflection_accum.w;
            float4 _10517 = reflection_accum;
            float3 _10519 = (indirect_specular_light * (1.0 - _10514)) + _10517.xyz;
            reflection_accum.x = _10519.x;
            reflection_accum.y = _10519.y;
            reflection_accum.z = _10519.z;
        }
        if (reflection_accum.w > 0.0)
        {
            indirect_specular_light = reflection_accum.xyz;
        }
        if (ambient_accum.w > 0.0)
        {
            ambient_light = ambient_accum.xyz;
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
    float param_56 = metallic;
    float param_57 = specular;
    float3 param_58 = albedo;
    float3 f0 = F0(param_56, param_57, param_58);
    float4 r = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * roughness) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
    float ndotv = fast::clamp(dot(normal, view), 0.0, 1.0);
    float a004 = (fast::min(r.x * r.x, exp2((-9.27999973297119140625) * ndotv)) * r.x) + r.y;
    float2 env = (float2(-1.03999996185302734375, 1.03999996185302734375) * a004) + r.zw;
    energy_compensation = float3(1.0) + (f0 * ((1.0 / (env.x + env.y)) - 1.0));
    indirect_specular_light *= (energy_compensation * ((f0 * env.x) + float3(env.y * fast::clamp(50.0 * f0.y, metallic, 1.0))));
    uint param_59 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_59, draw_call);
    if (directional_lights_count > 0u)
    {
        float shadowmask = 1.0;
        float4 pssm_coord;
        float blur_factor;
        float pssm_blend;
        float blur_factor2;
        spvUnsafeArray<float, 8> shadows;
        for (uint i_3 = 0u; i_3 < directional_lights_count; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _10694 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _10703;
            if (_10694)
            {
                _10703 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _10703 = _10694;
            }
            if (_10703)
            {
                continue;
            }
            float shadow = 1.0;
            if ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity > 0.001000000047497451305389404296875)
            {
                float depth_z = -vertex0.z;
                float3 light_dir = float3((*spvDescriptorSet0.directional_lights).data[i_3].direction);
                float3 base_normal_bias = geo_normal * (1.0 - fast::max(0.0, dot(light_dir, -geo_normal)));
                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                {
                    float4 v = float4(vertex0, 1.0);
                    float3 normal_bias = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.x;
                    normal_bias -= (light_dir * dot(light_dir, normal_bias));
                    normal_bias += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.x + directional_shadow_offset));
                    float4 _10767 = v;
                    float3 _10769 = _10767.xyz + normal_bias;
                    v.x = _10769.x;
                    v.y = _10769.y;
                    v.z = _10769.z;
                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix1 * v;
                    blur_factor = 1.0;
                }
                else
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y)
                    {
                        float4 v_1 = float4(vertex0, 1.0);
                        float3 normal_bias_1 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y;
                        normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                        normal_bias_1 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _10820 = v_1;
                        float3 _10822 = _10820.xyz + normal_bias_1;
                        v_1.x = _10822.x;
                        v_1.y = _10822.y;
                        v_1.z = _10822.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix2 * v_1;
                        blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z)
                        {
                            float4 v_2 = float4(vertex0, 1.0);
                            float3 normal_bias_2 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.z;
                            normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                            normal_bias_2 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.z + directional_shadow_offset));
                            float4 _10878 = v_2;
                            float3 _10880 = _10878.xyz + normal_bias_2;
                            v_2.x = _10880.x;
                            v_2.y = _10880.y;
                            v_2.z = _10880.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_2;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            float4 v_3 = float4(vertex0, 1.0);
                            float3 normal_bias_3 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w;
                            normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                            normal_bias_3 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                            float4 _10929 = v_3;
                            float3 _10931 = _10929.xyz + normal_bias_3;
                            v_3.x = _10931.x;
                            v_3.y = _10931.y;
                            v_3.z = _10931.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_3;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                        }
                    }
                }
                pssm_coord /= float4(pssm_coord.w);
                uint param_60 = i_3;
                bool blend_split = sc_directional_light_blend_split(param_60, draw_call);
                float blend_split_weight = float(blend_split);
                float2 param_61 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                float4 param_62 = pssm_coord;
                float param_63 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_61, param_62, param_63, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                if (blend_split)
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                    {
                        float4 v_4 = float4(vertex0, 1.0);
                        float3 normal_bias_4 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y;
                        normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                        normal_bias_4 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _11023 = v_4;
                        float3 _11025 = _11023.xyz + normal_bias_4;
                        v_4.x = _11025.x;
                        v_4.y = _11025.y;
                        v_4.z = _11025.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix2 * v_4;
                        pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x, depth_z);
                        blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y)
                        {
                            float4 v_5 = float4(vertex0, 1.0);
                            float3 normal_bias_5 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.z;
                            normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                            normal_bias_5 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.z + directional_shadow_offset));
                            float4 _11096 = v_5;
                            float3 _11098 = _11096.xyz + normal_bias_5;
                            v_5.x = _11098.x;
                            v_5.y = _11098.y;
                            v_5.z = _11098.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_5;
                            pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y, depth_z);
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z)
                            {
                                float4 v_6 = float4(vertex0, 1.0);
                                float3 normal_bias_6 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w;
                                normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                normal_bias_6 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                                float4 _11167 = v_6;
                                float3 _11169 = _11167.xyz + normal_bias_6;
                                v_6.x = _11169.x;
                                v_6.y = _11169.y;
                                v_6.z = _11169.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_6;
                                pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z, depth_z);
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                            }
                            else
                            {
                                pssm_blend = 0.0;
                                blur_factor2 = 1.0;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    float2 param_64 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                    float4 param_65 = pssm_coord;
                    float param_66 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    float shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_64, param_65, param_66, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    shadow = mix(shadow, shadow2, pssm_blend);
                }
                shadow = mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].fade_from, (*spvDescriptorSet0.directional_lights).data[i_3].fade_to, vertex0.z));
            }
            if (i_3 == 0u)
            {
                shadow *= sun_shadow;
                if (sc_use_screen_space_shadows(draw_call))
                {
                    float contact_shadow = spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x;
                    float3 contact_plane = cross(vertex_ddx, vertex_ddy);
                    contact_plane *= (sign(dot(contact_plane, view)) / fast::max(length(contact_plane), 9.9999996826552253889678874634872e-21));
                    contact_shadow = mix(1.0, contact_shadow, smoothstep(0.0, 0.25, dot(contact_plane, float3((*spvDescriptorSet0.directional_lights).data[i_3].direction))));
                    shadow *= contact_shadow;
                }
            }
            shadows[i_3] = shadow;
        }
        uint param_67 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_67, draw_call);
        float _11356;
        for (uint i_4 = 0u; i_4 < directional_lights_count_1; i_4++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_4].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _11329 = (*spvDescriptorSet0.directional_lights).data[i_4].bake_mode == 1u;
            bool _11338;
            if (_11329)
            {
                _11338 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _11338 = _11329;
            }
            if (_11338)
            {
                continue;
            }
            float shadow_1 = 1.0;
            shadow_1 = mix(1.0, shadows[i_4], (*spvDescriptorSet0.directional_lights).data[i_4].shadow_opacity);
            float param_68 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows(draw_call))
            {
                _11356 = (*spvDescriptorSet0.directional_lights).data[i_4].size;
            }
            else
            {
                _11356 = 0.0;
            }
            float size_A = _11356;
            uint param_69 = i_4;
            float3 param_70 = vertex0;
            uint param_71 = i_4;
            float3 param_72 = vertex0;
            uint param_73 = i_4;
            float3 param_74 = vertex0;
            float3 param_75 = normal;
            float3 param_76 = float3((*spvDescriptorSet0.directional_lights).data[i_4].direction);
            float3 param_77 = view;
            float param_78 = size_A;
            float3 param_79 = (((float3((*spvDescriptorSet0.directional_lights).data[i_4].color) * (*spvDescriptorSet0.directional_lights).data[i_4].energy) * tint) * directional_cloud_projector(param_69, param_70, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_71, param_72, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_73, param_74, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b));
            bool param_80 = true;
            float param_81 = shadow_1;
            float3 param_82 = f0;
            float param_83 = roughness;
            float param_84 = metallic;
            float param_85 = (*spvDescriptorSet0.directional_lights).data[i_4].specular;
            float3 param_86 = albedo;
            float param_87 = alpha;
            float2 param_88 = screen_uv;
            float3 param_89 = energy_compensation;
            float3 param_90 = backlight;
            float3 param_91 = binormal;
            float3 param_92 = tangent;
            float param_93 = anisotropy;
            float3 param_94 = diffuse_light;
            float3 param_95 = direct_specular_light;
            light_compute(param_75, param_76, param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, param_85, param_86, param_87, param_88, param_89, param_90, param_91, param_92, param_93, param_94, param_95);
            alpha = param_87;
            diffuse_light = param_94;
            direct_specular_light = param_95;
        }
    }
    uint param_96 = 8u;
    uint omni_light_count = sc_omni_lights(param_96, draw_call);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _11461;
    for (uint i_5 = 0u; i_5 < omni_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _11461 = (omni_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11461 = (omni_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index = _11461;
        if ((i_5 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_97 = light_index;
        float3 param_98 = vertex0;
        float3 param_99 = view;
        float3 param_100 = normal;
        float3 param_101 = vertex_ddx;
        float3 param_102 = vertex_ddy;
        float3 param_103 = f0;
        float param_104 = roughness;
        float param_105 = metallic;
        float param_106 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_107 = albedo;
        float param_108 = alpha;
        float2 param_109 = screen_uv;
        float3 param_110 = energy_compensation;
        float3 param_111 = backlight;
        float3 param_112 = binormal;
        float3 param_113 = tangent;
        float param_114 = anisotropy;
        float3 param_115 = diffuse_light;
        float3 param_116 = direct_specular_light;
        light_process_omni(param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115, param_116, positional_shadow_offset, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_108;
        diffuse_light = param_115;
        direct_specular_light = param_116;
    }
    uint param_117 = 8u;
    uint spot_light_count = sc_spot_lights(param_117, draw_call);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _11554;
    for (uint i_6 = 0u; i_6 < spot_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _11554 = (spot_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11554 = (spot_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_1 = _11554;
        if ((i_6 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_118 = light_index_1;
        float3 param_119 = vertex0;
        float3 param_120 = view;
        float3 param_121 = normal;
        float3 param_122 = vertex_ddx;
        float3 param_123 = vertex_ddy;
        float3 param_124 = f0;
        float param_125 = roughness;
        float param_126 = metallic;
        float param_127 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_128 = albedo;
        float param_129 = alpha;
        float2 param_130 = screen_uv;
        float3 param_131 = energy_compensation;
        float3 param_132 = backlight;
        float3 param_133 = binormal;
        float3 param_134 = tangent;
        float param_135 = anisotropy;
        float3 param_136 = diffuse_light;
        float3 param_137 = direct_specular_light;
        light_process_spot(param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, positional_shadow_offset, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_129;
        diffuse_light = param_136;
        direct_specular_light = param_137;
    }
    uint param_138 = 8u;
    uint area_light_count = sc_area_lights(param_138, draw_call);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _11647;
    for (uint i_7 = 0u; i_7 < area_light_count; i_7++)
    {
        if (i_7 > 3u)
        {
            _11647 = (area_indices.y >> ((i_7 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11647 = (area_indices.x >> (i_7 * 8u)) & 255u;
        }
        uint light_index_2 = _11647;
        if ((i_7 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_139 = light_index_2;
        float3 param_140 = vertex0;
        float3 param_141 = view;
        float3 param_142 = normal;
        float3 param_143 = vertex_ddx;
        float3 param_144 = vertex_ddy;
        float3 param_145 = f0;
        float param_146 = roughness;
        float param_147 = metallic;
        float param_148 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_149 = albedo;
        float param_150 = alpha;
        float2 param_151 = screen_uv;
        float3 param_152 = energy_compensation;
        float3 param_153 = backlight;
        float3 param_154 = binormal;
        float3 param_155 = tangent;
        float param_156 = anisotropy;
        float3 param_157 = diffuse_light;
        float3 param_158 = direct_specular_light;
        light_process_area(param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, param_149, param_150, param_151, param_152, param_153, param_154, param_155, param_156, param_157, param_158, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_150;
        diffuse_light = param_157;
        direct_specular_light = param_158;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (1.0 - metallic);
    ambient_light *= (1.0 - metallic);
    float4 out_color = float4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    float4 _11752 = out_color;
    float3 _11759 = mix(_11752.xyz, fog.xyz, float3(fog.w));
    out_color.x = _11759.x;
    out_color.y = _11759.y;
    out_color.z = _11759.z;
    float4 _11766 = out_color;
    float3 _11770 = _11766.xyz / float3(sc_luminance_multiplier(draw_call));
    out_color.x = _11770.x;
    out_color.y = _11770.y;
    out_color.z = _11770.z;
    out.frag_color = out_color;
    if (sc_float_color_dither(draw_call))
    {
        float2 param_159 = gl_FragCoord.xy;
        float3 param_160 = out.frag_color.xyz;
        float3 param_161 = float_color_dither_noise(param_159);
        float3 _11791 = float_color_dither(param_160, param_161);
        out.frag_color.x = _11791.x;
        out.frag_color.y = _11791.y;
        out.frag_color.z = _11791.z;
    }
    else
    {
        if (sc_use_material_debanding(draw_call))
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _11818 = out.frag_color;
            float3 _11820 = _11818.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _11820.x;
            out.frag_color.y = _11820.y;
            out.frag_color.z = _11820.z;
        }
    }
    return out;
}

