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

// Implementation of the GLSL radians() function
template<typename T>
inline T radians(T d)
{
    return d * T(0.01745329251);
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
    float4 m_albedo;
    int2 m_albedo_texture_size;
    float m_point_size;
    float m_roughness;
    float4 m_metallic_texture_channel;
    float m_specular;
    float m_metallic;
    float m_snow_amount;
    float m_snow_max_slope;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    float m_normal_scale;
    float3 m_uv1_scale;
    float3 m_uv1_offset;
    float3 m_uv2_scale;
    packed_float3 m_uv2_offset;
    uint m_weather_rain_rect;
    uint m_weather_rain_lies;
    uint m_weather_precip_phase;
    uint m_weather_warm_nose;
    uint m_weather_rain_fallback;
    float3 m_lichen_crust_color;
    float3 m_lichen_leafy_color;
    packed_float3 m_lichen_orange_color;
    float m_lichen_leafy_share;
    float m_lichen_orange_share;
    char _m28_pad[12];
    packed_float3 m_bark_wood_color;
    float m_bark_stripped_age;
    float m_wood_spiral;
    float2 m_bark_scan_scale;
    float m_bark_scan_strength;
    float2 m_wood_scan_scale;
    float m_wood_scan_strength;
    uint m_fire_char_rect;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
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

constant uint _835 = {};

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
    texture2d<float> m_texture_albedo [[id(1)]];
    texture2d<float> m_texture_metallic [[id(2)]];
    texture2d<float> m_texture_roughness [[id(3)]];
    texture2d<float> m_snow_map [[id(4)]];
    texture2d<float> m_snow_catch_map [[id(5)]];
    texture2d<float> m_snow_world_map [[id(6)]];
    texture2d<float> m_texture_normal [[id(7)]];
    texture2d<float> m_weather_rain_map [[id(8)]];
    texture2d<float> m_lichen_map [[id(9)]];
    texture2d<float> m_bark_scan [[id(10)]];
    texture2d<float> m_wood_scan [[id(11)]];
    texture2d<float> m_fire_state_map [[id(12)]];
};

constant spvUnsafeArray<float, 16> _1560 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float4 color_interp [[user(locn2)]];
    float2 uv_interp [[user(locn3)]];
    float2 uv2_interp [[user(locn4)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float2 m_bark_scan_off [[user(locn15)]];
    float m_bark_tree_y [[user(locn16)]];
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
    bool _1473;
    if (!false)
    {
        _1473 = !(!sc_camera_cutout_off());
    }
    else
    {
        _1473 = false;
    }
    if (_1473)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1497;
    if (m_p_projection[3].w == 1.0)
    {
        _1497 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1497 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1497;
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
    return m_w > ((_1560[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _1615 = any(m_uv < float2(0.0));
    bool _1622;
    if (!_1615)
    {
        _1622 = any(m_uv > float2(1.0));
    }
    else
    {
        _1622 = _1615;
    }
    if (_1622)
    {
        return float4(0.0);
    }
    float4 m_s = m_fire_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    return float4(m_s.x, m_s.y, (m_s.z * m_s.z) * 32.0, (m_s.w * m_s.w) * 48.0);
}

static inline __attribute__((always_inline))
float3 m_fire_glow_color(thread const float& m_g)
{
    return float3(1.0, 0.319999992847442626953125 * m_g, (0.0599999986588954925537109375 * m_g) * m_g) * m_g;
}

static inline __attribute__((always_inline))
float4 m_weather_rain_sample(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_rain_map)
{
    bool _3058 = ((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0;
    bool _3070;
    if (!_3058)
    {
        _3070 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_rain_lies])[0u]) != 0u);
    }
    else
    {
        _3070 = _3058;
    }
    if (_3070)
    {
        return float4(0.0);
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_rain_map.get_width(), m_weather_rain_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_rain_rect].xy) / global_shader_uniforms.data[material.m_weather_rain_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return m_weather_rain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
}

static inline __attribute__((always_inline))
float m_weather_glaze_apply(thread const float& m_p_mm, thread const float& m_p_porosity, thread const float& m_p_metallic, thread float3& m_r_albedo, thread float& m_r_roughness, thread float& m_r_specular)
{
    float m_cover = smoothstep(0.0, 1.0, m_p_mm);
    if (m_cover <= 0.0)
    {
        return 0.0;
    }
    m_r_albedo = mix(m_r_albedo, (m_r_albedo * 0.52499997615814208984375) / (float3(1.0) - (m_r_albedo * 0.4749999940395355224609375)), float3((m_cover * (1.0 - m_p_metallic)) * smoothstep(0.0, 0.5, m_p_porosity)));
    m_r_roughness = mix(m_r_roughness, 0.0599999986588954925537109375, m_cover);
    m_r_specular = mix(m_r_specular, 0.2249999940395355224609375, m_cover);
    return m_cover * smoothstep(0.5, 6.0, m_p_mm);
}

static inline __attribute__((always_inline))
float4 m_snow_map_bspline(texture2d<float> m_p_map, thread const float2& m_p_uv, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float2 m_size = float2(int2(m_p_map.get_width(), m_p_map.get_height()));
    float2 m_st = (m_p_uv * m_size) - float2(0.5);
    float2 m_i = floor(m_st);
    float2 m_f = m_st - m_i;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w0 = (((float2(1.0) - (m_f * 3.0)) + (m_f2 * 3.0)) - m_f3) / float2(6.0);
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w2 = (((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g0 = m_w0 + m_w1;
    float2 m_g1 = m_w2 + m_w3;
    float2 m_half_texel = float2(0.5) / m_size;
    float2 m_t0 = fast::clamp((((m_i + float2(0.5)) - float2(1.0)) + (m_w1 / m_g0)) / m_size, m_half_texel, float2(1.0) - m_half_texel);
    float2 m_t1 = fast::clamp((((m_i + float2(0.5)) + float2(1.0)) + (m_w3 / m_g1)) / m_size, m_half_texel, float2(1.0) - m_half_texel);
    return (((m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_t0, level(0.0)) * m_g0.x) + (m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t1.x, m_t0.y), level(0.0)) * m_g1.x)) * m_g0.y) + (((m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t0.x, m_t1.y), level(0.0)) * m_g0.x) + (m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_t1, level(0.0)) * m_g1.x)) * m_g1.y);
}

static inline __attribute__((always_inline))
float m_snow_value_noise(thread const float3& m_p_p)
{
    float3 m_i = floor(m_p_p);
    float3 m_f = fract(m_p_p);
    m_f = (m_f * m_f) * (float3(3.0) - (m_f * 2.0));
    float2 m_o = float2(0.0, 1.0);
    float m_a = fract(sin(dot(m_i, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_b = fract(sin(dot(m_i + m_o.yxx, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_c = fract(sin(dot(m_i + m_o.xyx, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_d = fract(sin(dot(m_i + m_o.yyx, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_e = fract(sin(dot(m_i + m_o.xxy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_g = fract(sin(dot(m_i + m_o.yxy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_k = fract(sin(dot(m_i + m_o.xyy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_l = fract(sin(dot(m_i + m_o.yyy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    return mix(mix(mix(m_a, m_b, m_f.x), mix(m_c, m_d, m_f.x), m_f.y), mix(mix(m_e, m_g, m_f.x), mix(m_k, m_l, m_f.x), m_f.y), m_f.z);
}

static inline __attribute__((always_inline))
float m_snow_subgrid(thread const float3& m_p_pos, thread const float& m_p_cell)
{
    float m_w0 = fast::clamp(2.0 - (9.0 / m_p_cell), 0.0, 1.0);
    float m_w1 = fast::clamp(2.0 - (3.5 / m_p_cell), 0.0, 1.0);
    float m_w2 = fast::clamp(2.0 - (1.2999999523162841796875 / m_p_cell), 0.0, 1.0);
    float3 param = m_p_pos / float3(9.0);
    float3 param_1 = (m_p_pos / float3(3.5)) + float3(17.0);
    float3 param_2 = (m_p_pos / float3(1.2999999523162841796875)) + float3(5.0);
    float m_n = (((0.550000011920928955078125 * m_w0) * (m_snow_value_noise(param) - 0.5)) + ((0.300000011920928955078125 * m_w1) * (m_snow_value_noise(param_1) - 0.5))) + ((0.1500000059604644775390625 * m_w2) * (m_snow_value_noise(param_2) - 0.5));
    float m_z = fast::clamp(m_n / 0.1500000059604644775390625, -3.0, 3.0);
    float3 param_3 = (m_p_pos / float3(1.10000002384185791015625)) + float3(3.0);
    float3 param_4 = (m_p_pos / float3(0.449999988079071044921875)) + float3(9.0);
    float m_m = (0.60000002384185791015625 * m_snow_value_noise(param_3)) + (0.4000000059604644775390625 * m_snow_value_noise(param_4));
    float m_zf = fast::clamp((m_m - 0.5) / 0.17000000178813934326171875, -3.0, 3.0);
    float m_kept = length(float3(0.550000011920928955078125 * m_w0, 0.300000011920928955078125 * m_w1, 0.1500000059604644775390625 * m_w2)) / 0.64420497417449951171875;
    return exp((((0.4699999988079071044921875 * m_z) + (0.5 * m_zf)) - ((0.5 * (0.4699999988079071044921875 * m_kept)) * (0.4699999988079071044921875 * m_kept))) - 0.125);
}

static inline __attribute__((always_inline))
float4 m_snow_cover_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float4 m_s = float4(0.0);
    bool m_have = false;
    float m_under = 0.0;
    float m_crown = 0.0;
    float m_crown_load = 0.0;
    float m_cell = 1.0;
    bool _2087 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _2097;
    if (_2087)
    {
        _2097 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _2097 = _2087;
    }
    if (_2097)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _2128 = all(m_wuv >= float2(0.0));
        bool _2134;
        if (_2128)
        {
            _2134 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _2134 = _2128;
        }
        if (_2134)
        {
            float2 param = m_wuv;
            m_s = m_snow_map_bspline(m_snow_world_map, param, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
            m_have = true;
        }
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        float _2188;
        if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
        {
            _2188 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _2188 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _2188;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            float2 param_1 = m_nuv;
            m_s = mix(m_s, m_snow_map_bspline(m_snow_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), float4(m_nw));
            m_cell = mix(m_have ? m_cell : 1.0, ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] / float(int2(m_snow_map.get_width(), m_snow_map.get_height()).x), m_nw);
            m_have = true;
            float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
            if (m_c.w > 0.5)
            {
                float m_dy = m_p_world_pos.y - m_c.x;
                m_under = ((1.0 - smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy)) * step(100.0, m_c.w)) * m_nw;
                m_crown = (smoothstep(1.5, 3.0, m_dy) * step(0.0500000007450580596923828125, m_c.z)) * m_nw;
                m_crown_load = fast::max(m_c.y, 0.0);
            }
        }
    }
    if (!m_have)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    bool _2299 = m_s.x <= 0.0;
    bool _2306;
    if (_2299)
    {
        _2306 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _2306 = _2299;
    }
    if (_2306)
    {
        return float4(0.0, m_s.y, fast::clamp(m_s.z, 0.0, 1.0), 1.0);
    }
    float3 param_2 = m_p_world_pos;
    float param_3 = m_cell;
    float m_cover = precise::tanh((fast::max(m_s.x, 0.0) * m_snow_subgrid(param_2, param_3)) / (0.00999999977648258209228515625 * fast::max(m_s.w * 10.0, 0.5))) * (1.0 - m_under);
    m_cover = mix(m_cover, fast::min(m_crown_load * 2.0, 1.0), m_crown);
    return float4(m_cover, m_s.y, fast::clamp(m_s.z, 0.0, 1.0), 1.0);
}

static inline __attribute__((always_inline))
float m_snow_cover_weight(thread const float& m_p_cover, thread const float& m_p_max_slope, thread const float3& m_p_geo_normal, thread const float3& m_p_normal)
{
    float m_cos_max = fast::min(cos(radians(m_p_max_slope)), 0.999000012874603271484375);
    float m_hold = smoothstep(m_cos_max, cos(radians(fast::max(m_p_max_slope - 20.0, 0.0))), m_p_geo_normal.y);
    float m_cover = fast::clamp(m_p_cover, 0.0, 1.0);
    float m_flat_share = fast::clamp(1.0 - ((1.0 - m_p_normal.y) / 0.300000011920928955078125), 0.0, 1.0);
    return m_hold * fast::max(smoothstep(1.0 - (1.2000000476837158203125 * m_cover), 1.2000000476837158203125 - (1.2000000476837158203125 * m_cover), m_flat_share), smoothstep(0.89999997615814208984375, 1.0, m_cover));
}

static inline __attribute__((always_inline))
void m_snow_cover_apply(thread const float& m_p_snow, thread const float& m_p_albedo, thread const float& m_p_wet, thread float3& m_r_albedo, thread float& m_r_roughness, thread float& m_r_metallic, thread float& m_r_specular)
{
    m_r_albedo = mix(m_r_albedo, float3(m_p_albedo), float3(m_p_snow));
    m_r_roughness = mix(m_r_roughness, mix(0.699999988079071044921875, 0.3499999940395355224609375, m_p_wet), m_p_snow);
    m_r_metallic = mix(m_r_metallic, 0.0, m_p_snow);
    m_r_specular = mix(m_r_specular, 0.3350000083446502685546875, m_p_snow);
}

static inline __attribute__((always_inline))
float m_snow_hoar_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _2632 = any(m_nuv < float2(0.0));
    bool _2639;
    if (!_2632)
    {
        _2639 = any(m_nuv > float2(1.0));
    }
    else
    {
        _2639 = _2632;
    }
    if (_2639)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float m_hoar = mod(m_c.w, 100.0) - 1.0;
    if (m_hoar <= 0.0)
    {
        return 0.0;
    }
    float m_dy = m_p_world_pos.y - m_c.x;
    float _2683;
    if (m_c.w >= 100.0)
    {
        _2683 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _2683 = 1.0;
    }
    float m_below = _2683;
    return ((m_hoar * 10.0) * m_below) * (1.0 - smoothstep(1.0, 1.5, m_dy));
}

static inline __attribute__((always_inline))
float4 m_snow_glint(thread const float3& m_p_pos, thread const float3& m_p_n, thread const float& m_p_footprint, thread const float& m_p_hoar)
{
    float m_hf = smoothstep(0.5, 4.0, m_p_hoar);
    float m_grain = fast::max(0.00200000009499490261077880859375, 0.000600000028498470783233642578125 * m_p_hoar);
    float m_share = mix(0.25, 0.3499999940395355224609375, m_hf);
    float m_level = floor(fast::max(log2(fast::max(m_p_footprint, m_grain) / m_grain), 0.0));
    if (m_level > 5.0)
    {
        return float4(m_p_n, 0.0);
    }
    float m_cell = m_grain * exp2(m_level);
    int3 m_q = int3(floor(m_p_pos / float3(m_cell)));
    uint m_h = (((uint(m_q.x) * 73856093u) ^ (uint(m_q.y) * 19349663u)) ^ (uint(m_q.z) * 83492791u)) ^ (uint(m_level) * 2654435761u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    float m_r0 = float(m_h & 1023u) / 1023.0;
    float m_r1 = float((m_h >> 10u) & 1023u) / 1024.0;
    float m_r2 = float((m_h >> 20u) & 1023u) / 1023.0;
    float m_grains = exp2(2.0 * m_level);
    float m_chance = fast::min(m_share * m_grains, 1.0);
    if (m_r0 >= m_chance)
    {
        return float4(m_p_n, 0.0);
    }
    float m_ct;
    if (m_r0 < (m_chance * m_hf))
    {
        m_ct = mix(0.5, 1.0, m_r1);
    }
    else
    {
        float m_tan2 = (0.1599999964237213134765625 * m_r1) / fast::max(1.0 - m_r1, 0.001000000047497451305389404296875);
        m_ct = rsqrt(1.0 + m_tan2);
    }
    float m_st = sqrt(fast::max(1.0 - (m_ct * m_ct), 0.0));
    float3 m_t = fast::normalize(cross(m_p_n, (abs(m_p_n.y) < 0.9900000095367431640625) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 m_b = cross(m_p_n, m_t);
    float m_phi = 6.283185482025146484375 * m_r2;
    float3 m_f = fast::normalize((m_p_n * m_ct) + (((m_t * cos(m_phi)) + (m_b * sin(m_phi))) * m_st));
    return float4(m_f, (m_share / m_chance) / sqrt(fast::max(m_share * m_grains, 1.0)));
}

static inline __attribute__((always_inline))
void m_snow_glint_apply(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float3 param = m_p_world_pos;
    float3 param_1 = m_p_world_pos;
    float3 param_2 = m_p_geo_normal;
    float param_3 = m_p_footprint;
    float param_4 = m_snow_hoar_at(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
    float4 m_g = m_snow_glint(param_1, param_2, param_3, param_4);
    float m_gw = (m_g.w * step(0.5, m_p_snow)) * (1.0 - smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, m_p_wet));
    if (m_gw <= 0.0)
    {
        return;
    }
    float2 m_nm = (m_r_normal_map.xy * 2.0) - float2(1.0);
    float3 m_base = fast::normalize(mix(m_r_normal, ((m_p_tangent * m_nm.x) + (m_p_binormal * m_nm.y)) + (m_r_normal * sqrt(fast::max(0.0, 1.0 - dot(m_nm, m_nm)))), float3(m_r_normal_map_depth)));
    float3 m_f = fast::normalize((m_p_view * float4(m_g.xyz, 0.0)).xyz);
    float3x3 m_tbf = float3x3(float3(m_p_tangent), float3(m_p_binormal), float3(m_f));
    if (abs(determinant(m_tbf)) > 0.001000000047497451305389404296875)
    {
        float3 m_k = spvInverse3x3(m_tbf) * m_base;
        if (m_k.z > 0.0)
        {
            m_k /= float3(length(m_k));
            m_r_normal = m_f;
            m_r_normal_map = float3((m_k.xy * 0.5) + float2(0.5), 1.0);
            m_r_normal_map_depth = 1.0;
            m_r_clearcoat = 0.449999988079071044921875 * m_gw;
            m_r_clearcoat_roughness = 0.5;
        }
    }
}

static inline __attribute__((always_inline))
float3 m_snow_grain_facet(thread const float3& m_p_pos, thread const float3& m_p_n, thread const float& m_p_hoar)
{
    float m_hf = smoothstep(0.5, 4.0, m_p_hoar);
    float m_grain = fast::max(0.00200000009499490261077880859375, 0.000600000028498470783233642578125 * m_p_hoar);
    int3 m_q = int3(floor(m_p_pos / float3(m_grain)));
    uint m_h = ((uint(m_q.x) * 73856093u) ^ (uint(m_q.y) * 19349663u)) ^ (uint(m_q.z) * 83492791u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    float m_r1 = float(m_h & 65535u) / 65536.0;
    float m_r2 = float(m_h >> 16u) / 65536.0;
    uint m_h2 = m_h * 2654435769u;
    m_h2 ^= (m_h2 >> 15u);
    float m_ct;
    if ((float(m_h2 & 65535u) / 65536.0) < m_hf)
    {
        m_ct = mix(0.5, 1.0, m_r1);
    }
    else
    {
        float m_tan2 = (0.1599999964237213134765625 * m_r1) / fast::max(1.0 - m_r1, 9.9999997473787516355514526367188e-05);
        m_ct = rsqrt(1.0 + m_tan2);
    }
    float m_st = sqrt(fast::max(1.0 - (m_ct * m_ct), 0.0));
    float3 m_t = fast::normalize(cross(m_p_n, (abs(m_p_n.y) < 0.9900000095367431640625) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 m_b = cross(m_p_n, m_t);
    float m_phi = 6.283185482025146484375 * m_r2;
    return fast::normalize((m_p_n * m_ct) + (((m_t * cos(m_phi)) + (m_b * sin(m_phi))) * m_st));
}

static inline __attribute__((always_inline))
void m_snow_glint_apply_specular(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, thread float& m_r_roughness, thread float3& m_r_specular_normal, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    if (true)
    {
        float3 param = m_p_world_pos;
        float3 param_1 = m_p_geo_normal;
        float param_2 = m_p_footprint;
        float param_3 = m_p_snow;
        float param_4 = m_p_wet;
        float4x4 param_5 = m_p_view;
        float3 param_6 = m_p_tangent;
        float3 param_7 = m_p_binormal;
        float3 param_8 = m_r_normal;
        float3 param_9 = m_r_normal_map;
        float param_10 = m_r_normal_map_depth;
        float param_11 = m_r_clearcoat;
        float param_12 = m_r_clearcoat_roughness;
        m_snow_glint_apply(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
        m_r_normal = param_8;
        m_r_normal_map = param_9;
        m_r_normal_map_depth = param_10;
        m_r_clearcoat = param_11;
        m_r_clearcoat_roughness = param_12;
        return;
    }
    float m_gw = step(0.5, m_p_snow) * (1.0 - smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, m_p_wet));
    if (m_gw <= 0.0)
    {
        return;
    }
    float3 param_13 = m_p_world_pos;
    float3 param_14 = m_p_world_pos;
    float3 param_15 = m_p_geo_normal;
    float param_16 = m_snow_hoar_at(param_13, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
    m_r_specular_normal = fast::normalize((m_p_view * float4(m_snow_grain_facet(param_14, param_15, param_16), 0.0)).xyz);
    m_r_roughness = mix(m_r_roughness, 0.2199999988079071044921875, m_gw);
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
    float2 _654;
    if (n.z >= 0.0)
    {
        _654 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _654 = oct_wrap(param);
    }
    n.x = _654.x;
    n.y = _654.y;
    float3 _669 = n;
    float2 _674 = (_669.xy * 0.5) + float2(0.5);
    n.x = _674.x;
    n.y = _674.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _686 = vec3_to_oct(param);
    float2 uv = _686;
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
            float _9131;
            if (dist > 0.0)
            {
                _9131 = s / dist;
            }
            else
            {
                _9131 = 0.0;
            }
            float y_s = mix(cam_y, y, _9131);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _9153;
            if (u < 0.001000000047497451305389404296875)
            {
                _9153 = 1.0 - (0.5 * u);
            }
            else
            {
                _9153 = (1.0 - exp(-u)) / u;
            }
            float g = _9153;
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
    int3 _8770 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_8770.xy), uint(_8770.z), 0).xy;
    int3 _8791 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_8791.xy), uint(_8791.z), 0).x;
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
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1371 = any(uv < float2(0.0));
    bool _1378;
    if (!_1371)
    {
        _1378 = any(uv > float2(1.0));
    }
    else
    {
        _1378 = _1371;
    }
    if (_1378)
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
bool sc_scene_use_reflection_cubemap()
{
    return ((sc_packed_0() >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_scene_use_ambient_cubemap()
{
    return ((sc_packed_0() >> uint(16)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_sdfgi()
{
    return (sc_packed_3() & 1u) != 0u;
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
    float2 _8072;
    if (n.z >= 0.0)
    {
        _8072 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _8072 = octahedron_wrap(param);
    }
    n.x = _8072.x;
    n.y = _8072.y;
    float3 _8087 = n;
    float2 _8091 = (_8087.xy * 0.5) + float2(0.5);
    n.x = _8091.x;
    n.y = _8091.y;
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
    int3 _8136 = tex_pos;
    int2 _8141 = (_8136.xy * int2(8)) + int2(1);
    tex_pos.x = _8141.x;
    tex_pos.y = _8141.y;
    float3 param = cam_normal;
    float2 _8151 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_8151 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 specular_accum;
    float3 specular_posf;
    if (use_specular)
    {
        specular_accum = float3(0.0);
        float3 param_1 = cam_specular_normal;
        float2 _8169 = octahedron_encode(param_1);
        specular_posf = (float3(tex_pos) + float3(_8169 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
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
        float3 _8313 = pos_uvw;
        float2 _8315 = _8313.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _8315.x;
        pos_uvw.y = _8315.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        if (use_specular)
        {
            float3 specular = float3(0.0);
            float3 pos_uvw_1 = specular_posf;
            float3 _8365 = pos_uvw_1;
            float2 _8367 = _8365.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
            pos_uvw_1.x = _8367.x;
            pos_uvw_1.y = _8367.y;
            pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
            if (roughness < 0.9900000095367431640625)
            {
                float3 _8394 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
                specular = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, _8394.xy, uint(rint(_8394.z)), level(0.0)).xyz;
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
        float _8430 = diffuse_accum.w;
        float4 _8431 = diffuse_accum;
        float3 _8434 = _8431.xyz / float3(_8430);
        diffuse_accum.x = _8434.x;
        diffuse_accum.y = _8434.y;
        diffuse_accum.z = _8434.z;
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
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const float3& ref_vec, thread const float3& normal, thread const float& roughness, thread const float3& ambient_light, thread const float3& cc_ref_vec, thread const float& cc_roughness, thread float4& cc_reflection_accum, thread float4& ambient_accum, thread float4& reflection_accum, constant SceneDataBlock& scene_data_block, const device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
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
    bool _7345 = reflections.data[ref_index].intensity > 0.0;
    bool _7351;
    if (_7345)
    {
        _7351 = reflection_accum.w < 1.0;
    }
    else
    {
        _7351 = _7345;
    }
    if (_7351)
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
        float3 _7443 = float3(reflection_uv, reflections.data[ref_index].index);
        float3 _7458 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7443.xy, uint(rint(_7443.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 reflection;
        reflection.x = _7458.x;
        reflection.y = _7458.y;
        reflection.z = _7458.z;
        reflection.w = reflection_blend;
        float _7468 = reflection.w;
        float4 _7469 = reflection;
        float3 _7471 = _7469.xyz * _7468;
        reflection.x = _7471.x;
        reflection.y = _7471.y;
        reflection.z = _7471.z;
        reflection_accum += reflection;
    }
    bool _7484 = reflections.data[ref_index].intensity > 0.0;
    bool _7490;
    if (_7484)
    {
        _7490 = cc_reflection_accum.w < 1.0;
    }
    else
    {
        _7490 = _7484;
    }
    if (_7490)
    {
        float3 local_cc_ref_vec = (reflections.data[ref_index].local_matrix * float4(cc_ref_vec, 0.0)).xyz;
        if (reflections.data[ref_index].box_project != 0u)
        {
            float3 nrdir_1 = fast::normalize(local_cc_ref_vec);
            float3 rbmax_1 = (box_extents - local_pos) / nrdir_1;
            float3 rbmin_1 = ((-box_extents) - local_pos) / nrdir_1;
            float3 rbminmax_1 = select(rbmin_1, rbmax_1, nrdir_1 > float3(0.0));
            float fa_1 = fast::min(fast::min(rbminmax_1.x, rbminmax_1.y), rbminmax_1.z);
            float3 posonbox_1 = local_pos + (nrdir_1 * fa_1);
            local_cc_ref_vec = posonbox_1 - float3(reflections.data[ref_index].box_offset);
        }
        float cc_reflection_blend = fast::max(0.0, blend - cc_reflection_accum.w);
        float cc_roughness_lod = sqrt(cc_roughness) * 7.0;
        float3 param_2 = local_cc_ref_vec;
        float2 param_3 = border_size;
        float2 cc_reflection_uv = vec3_to_oct_with_border(param_2, param_3);
        float3 _7578 = float3(cc_reflection_uv, reflections.data[ref_index].index);
        float3 _7591 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7578.xy, uint(rint(_7578.z)), level(cc_roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 cc_reflection;
        cc_reflection.x = _7591.x;
        cc_reflection.y = _7591.y;
        cc_reflection.z = _7591.z;
        cc_reflection.w = cc_reflection_blend;
        float _7601 = cc_reflection.w;
        float4 _7602 = cc_reflection;
        float3 _7604 = _7602.xyz * _7601;
        cc_reflection.x = _7604.x;
        cc_reflection.y = _7604.y;
        cc_reflection.z = _7604.z;
        cc_reflection_accum += cc_reflection;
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
            float3 param_4 = local_amb_vec;
            float2 param_5 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_4, param_5);
            float3 _7662 = float3(ambient_uv, reflections.data[ref_index].index);
            float3 _7671 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7662.xy, uint(rint(_7662.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(4.2535293329816107476463022935565e+37));
            float4 ambient_out;
            ambient_out.x = _7671.x;
            ambient_out.y = _7671.y;
            ambient_out.z = _7671.z;
            ambient_out.w = ambient_blend;
            float _7681 = ambient_out.w;
            float4 _7682 = ambient_out;
            float3 _7684 = _7682.xyz * _7681;
            ambient_out.x = _7684.x;
            ambient_out.y = _7684.y;
            ambient_out.z = _7684.z;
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
            float _7714 = ambient_out_1.w;
            float4 _7715 = ambient_out_1;
            float3 _7717 = _7715.xyz * _7714;
            ambient_out_1.x = _7717.x;
            ambient_out_1.y = _7717.y;
            ambient_out_1.z = _7717.z;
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
float3 f0_Clear_Coat_To_Surface(thread const float3& f0)
{
    return fast::clamp((f0 * ((f0 * (float3(0.94189202785491943359375) - (f0 * 0.26300799846649169921875))) + float3(0.346478998661041259765625))) - float3(0.02859980054199695587158203125), float3(0.0), float3(1.0));
}

static inline __attribute__((always_inline))
float SchlickFresnel(thread const float& u)
{
    float m = 1.0 - u;
    float m2 = m * m;
    return (m2 * m2) * m;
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
        float4 _4702 = float4(pos, depth, 1.0);
        float4 _4705 = _4702;
        _4705.z = _4702.w;
        return shadow.sample_compare(shadow_sampler, _4705.xy / _4705.z, _4702.z / _4705.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(); i++)
    {
        float4 _4771 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _4774 = _4771;
        _4774.z = _4771.w;
        avg += shadow.sample_compare(shadow_sampler, _4774.xy / _4774.z, _4771.z / _4774.z);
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
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _1055 = cloud_sky_data.info.x < 0.5;
    bool _1063;
    if (!_1055)
    {
        _1063 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1063 = _1055;
    }
    if (_1063)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1081 = any(uv < float2(0.0));
    bool _1088;
    if (!_1081)
    {
        _1088 = any(uv > float2(1.0));
    }
    else
    {
        _1088 = _1081;
    }
    if (_1088)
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
    bool _1237 = all(uv >= float2(0.0));
    bool _1243;
    if (_1237)
    {
        _1243 = all(uv <= float2(1.0));
    }
    else
    {
        _1243 = _1237;
    }
    bool inside = _1243;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1256;
        if (inside)
        {
            _1256 = proj.xyz * proj.w;
        }
        else
        {
            _1256 = float3(1.0);
        }
        return _1256;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1276;
    if (inside)
    {
        _1276 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1276 = 1.0;
    }
    float far_w = _1276;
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
    bool _7769 = any(uvw.xy < float2(0.0));
    bool _7777;
    if (!_7769)
    {
        _7777 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _7777 = _7769;
    }
    bool _7784;
    if (!_7777)
    {
        _7784 = uvw.z < 0.0;
    }
    else
    {
        _7784 = _7777;
    }
    if (_7784)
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
    bool _7890 = any(uvw.xy < float2(0.0));
    bool _7898;
    if (!_7890)
    {
        _7898 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _7898 = _7890;
    }
    bool _7905;
    if (!_7898)
    {
        _7905 = uvw.z <= 0.0;
    }
    else
    {
        _7905 = _7898;
    }
    if (_7905)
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
float D_GGX(thread const float& NoH, thread const float& roughness, thread const float3& n, thread const float3& h)
{
    float a = NoH * roughness;
    float k = roughness / ((1.0 - (NoH * NoH)) + (a * a));
    float d = (k * k) * 0.3183098733425140380859375;
    return d;
}

static inline __attribute__((always_inline))
float V_Kelemen(thread const float& LdotH)
{
    return 0.25 / ((LdotH * LdotH) + 9.9999997473787516355514526367188e-05);
}

static inline __attribute__((always_inline))
float V_GGX(thread const float& NdotL, thread const float& NdotV, thread const float& alpha)
{
    float v = 0.5 / mix((2.0 * NdotL) * NdotV, NdotL + NdotV, alpha);
    return v;
}

static inline __attribute__((always_inline))
void light_compute(thread const float3& N, thread const float3& L, thread const float3& V, thread const float& A, thread const float3& light_color, thread const bool& is_directional, thread const float& attenuation, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& specular_amount, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light)
{
    float NdotL = fast::min(A + dot(N, L), 1.0);
    float cNdotV = fast::max(dot(N, V), 9.9999997473787516355514526367188e-05);
    float cc_attenuation = 1.0;
    if (is_directional || (attenuation > 1.1754943508222875079687365372222e-38))
    {
        float cNdotL = fast::max(NdotL, 0.0);
        float3 H = fast::normalize(V + L);
        float cLdotH = fast::clamp(A + dot(L, H), 0.0, 1.0);
        float ccNdotL = fast::clamp(A + dot(vertex_normal, L), 0.0, 1.0);
        float ccNdotH = fast::clamp(A + dot(vertex_normal, H), 0.0, 1.0);
        float param = cLdotH;
        float cLdotH5 = SchlickFresnel(param);
        float param_1 = ccNdotH;
        float param_2 = mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness);
        float3 param_3 = vertex_normal;
        float3 param_4 = H;
        float Dr = D_GGX(param_1, param_2, param_3, param_4);
        float param_5 = cLdotH;
        float Gr = V_Kelemen(param_5);
        float Fr = mix(0.039999999105930328369140625, 1.0, cLdotH5) * clearcoat;
        cc_attenuation = 1.0 - Fr;
        float clearcoat_specular_brdf_NL = ((Dr * Gr) * Fr) * ccNdotL;
        specular_light += (((light_color * clearcoat_specular_brdf_NL) * attenuation) * specular_amount);
        if (metallic < 1.0)
        {
            float diffuse_brdf_NL = cNdotL * 0.3183098733425140380859375;
            diffuse_light += (((light_color * diffuse_brdf_NL) * attenuation) * cc_attenuation);
        }
        if (roughness > 0.0)
        {
            float cNdotH = fast::clamp(A + dot(N, H), 0.0, 1.0);
            float alpha_ggx = roughness * roughness;
            float param_6 = cNdotH;
            float param_7 = alpha_ggx;
            float3 param_8 = N;
            float3 param_9 = H;
            float D = D_GGX(param_6, param_7, param_8, param_9);
            float param_10 = cNdotL;
            float param_11 = cNdotV;
            float param_12 = alpha_ggx;
            float G = V_GGX(param_10, param_11, param_12);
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
        float4 _4907 = float4(pos, depth, 1.0);
        float4 _4910 = _4907;
        _4910.z = _4907.w;
        return shadow.sample_compare(shadow_sampler, _4910.xy / _4910.z, _4907.z / _4910.z);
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
        float4 _5019 = float4(sample_coord, depth, 1.0);
        float4 _5022 = _5019;
        _5022.z = _5019.w;
        avg += shadow.sample_compare(shadow_sampler, _5022.xy / _5022.z, _5019.z / _5022.z);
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
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    float omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    float size = 0.0;
    bool _5089 = sc_use_light_soft_shadows();
    bool _5096;
    if (_5089)
    {
        _5096 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _5096 = _5089;
    }
    if (_5096)
    {
        float t = omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _5117 = omni_attenuation > 1.1754943508222875079687365372222e-38;
    bool _5124;
    if (_5117)
    {
        _5124 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5124 = _5117;
    }
    if (_5124)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _5135 = base_uv_rect;
        float2 _5137 = _5135.xy + texel_size;
        base_uv_rect.x = _5137.x;
        base_uv_rect.y = _5137.y;
        float4 _5144 = base_uv_rect;
        float2 _5146 = _5144.zw - (texel_size * 2.0);
        base_uv_rect.z = _5146.x;
        base_uv_rect.w = _5146.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _5160;
        if (positional_shadow_offset > 0.0)
        {
            _5160 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _5160 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _5160;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _5214 = sc_use_light_soft_shadows();
        bool _5221;
        if (_5214)
        {
            _5221 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5221 = _5214;
        }
        if (_5221)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _5340 = uv_rect;
                    float2 _5342 = _5340.xy + flip_offset;
                    uv_rect.x = _5342.x;
                    uv_rect.y = _5342.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _5353 = pos.z;
                float3 _5354 = pos;
                float2 _5357 = _5354.xy / float2(_5353);
                pos.x = _5357.x;
                pos.y = _5357.y;
                float3 _5362 = pos;
                float2 _5366 = (_5362.xy * 0.5) + float2(0.5);
                pos.x = _5366.x;
                pos.y = _5366.y;
                float3 _5373 = pos;
                float2 _5378 = uv_rect.xy + (_5373.xy * uv_rect.zw);
                pos.x = _5378.x;
                pos.y = _5378.y;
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
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _5476 = uv_rect_1;
                        float2 _5478 = _5476.xy + flip_offset;
                        uv_rect_1.x = _5478.x;
                        uv_rect_1.y = _5478.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _5489 = pos_1.z;
                    float3 _5490 = pos_1;
                    float2 _5493 = _5490.xy / float2(_5489);
                    pos_1.x = _5493.x;
                    pos_1.y = _5493.y;
                    float3 _5498 = pos_1;
                    float2 _5502 = (_5498.xy * 0.5) + float2(0.5);
                    pos_1.x = _5502.x;
                    pos_1.y = _5502.y;
                    float3 _5509 = pos_1;
                    float2 _5514 = uv_rect_1.xy + (_5509.xy * uv_rect_1.zw);
                    pos_1.x = _5514.x;
                    pos_1.y = _5514.y;
                    float4 _5527 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _5530 = _5527;
                    _5530.z = _5527.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _5530.xy / _5530.z, _5527.z / _5530.z);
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
                float4 _5560 = uv_rect_2;
                float2 _5562 = _5560.xy + flip_offset;
                uv_rect_2.x = _5562.x;
                uv_rect_2.y = _5562.y;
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
    bool _5620 = sc_use_light_projector();
    bool _5629;
    if (_5620)
    {
        _5629 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5629 = _5620;
    }
    if (_5629)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _5666 = local_v.z;
        float3 _5667 = local_v;
        float2 _5670 = _5667.xy / float2(_5666);
        local_v.x = _5670.x;
        local_v.y = _5670.y;
        float3 _5675 = local_v;
        float2 _5679 = (_5675.xy * 0.5) + float2(0.5);
        local_v.x = _5679.x;
        local_v.y = _5679.y;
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
            float _5741 = local_v_ddx.z;
            float3 _5742 = local_v_ddx;
            float2 _5745 = _5742.xy / float2(_5741);
            local_v_ddx.x = _5745.x;
            local_v_ddx.y = _5745.y;
            float3 _5750 = local_v_ddx;
            float2 _5754 = (_5750.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _5754.x;
            local_v_ddx.y = _5754.y;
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
            float _5797 = local_v_ddy.z;
            float3 _5798 = local_v_ddy;
            float2 _5801 = _5798.xy / float2(_5797);
            local_v_ddy.x = _5801.x;
            local_v_ddy.y = _5801.y;
            float3 _5806 = local_v_ddy;
            float2 _5810 = (_5806.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _5810.x;
            local_v_ddy.y = _5810.y;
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
    float param_25 = clearcoat;
    float param_26 = clearcoat_roughness;
    float3 param_27 = vertex_normal;
    float3 param_28 = diffuse_light;
    float3 param_29 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29);
    alpha = param_22;
    diffuse_light = param_28;
    specular_light = param_29;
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
        float4 _4804 = float4(pos, depth, 1.0);
        float4 _4807 = _4804;
        _4807.z = _4804.w;
        return shadow.sample_compare(shadow_sampler, _4807.xy / _4807.z, _4804.z / _4807.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(); i++)
    {
        float4 _4868 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _4871 = _4868;
        _4871.z = _4868.w;
        avg += shadow.sample_compare(shadow_sampler, _4871.xy / _4871.z, _4868.z / _4871.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights)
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
    bool _5971 = sc_use_light_soft_shadows();
    bool _5978;
    if (_5971)
    {
        _5978 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _5978 = _5971;
    }
    if (_5978)
    {
        float t = spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _5999 = spot_attenuation > 1.1754943508222875079687365372222e-38;
    bool _6006;
    if (_5999)
    {
        _6006 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6006 = _5999;
    }
    if (_6006)
    {
        float3 normal_bias = ((normal * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(normal, light_rel_vec_norm)));
        float3 _6027;
        if (positional_shadow_offset > 0.0)
        {
            _6027 = light_rel_vec_norm * positional_shadow_offset;
        }
        else
        {
            _6027 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _6027;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _6062 = sc_use_light_soft_shadows();
        bool _6069;
        if (_6062)
        {
            _6069 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6069 = _6062;
        }
        if (_6069)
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
                    float4 _6248 = float4(suv_1, splane.z, 1.0);
                    float4 _6251 = _6248;
                    _6251.z = _6248.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _6251.xy / _6251.z, _6248.z / _6251.z);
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
    bool _6306 = sc_use_light_projector();
    bool _6314;
    if (_6306)
    {
        _6314 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _6314 = _6306;
    }
    if (_6314)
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
    float param_22 = clearcoat;
    float param_23 = clearcoat_roughness;
    float3 param_24 = vertex_normal;
    float3 param_25 = diffuse_light;
    float3 param_26 = specular_light;
    light_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26);
    alpha = param_19;
    diffuse_light = param_25;
    specular_light = param_26;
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
    float _3127;
    if (p_x >= 0.0)
    {
        _3127 = res;
    }
    else
    {
        _3127 = 3.1415927410125732421875 - res;
    }
    return _3127;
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
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    float EPSILON = 1.0000000116860974230803549289703e-07;
    float3 area_width = float3(area_lights.data[idx].area_width);
    float3 area_height = float3(area_lights.data[idx].area_height);
    bool _6501 = dot(area_width, area_width) < EPSILON;
    bool _6510;
    if (!_6501)
    {
        _6510 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _6510 = _6501;
    }
    if (_6510)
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
    bool _6611 = light_attenuation_raw > 1.1754943508222875079687365372222e-38;
    bool _6618;
    if (_6611)
    {
        _6618 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6618 = _6611;
    }
    if (_6618)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _6629 = base_uv_rect;
        float2 _6631 = _6629.xy + texel_size;
        base_uv_rect.x = _6631.x;
        base_uv_rect.y = _6631.y;
        float4 _6638 = base_uv_rect;
        float2 _6640 = _6638.zw - (texel_size * 2.0);
        base_uv_rect.z = _6640.x;
        base_uv_rect.w = _6640.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _6692 = sc_use_light_soft_shadows();
        bool _6699;
        if (_6692)
        {
            _6699 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6699 = _6692;
        }
        if (_6699)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _6815 = pos.z;
                float3 _6816 = pos;
                float2 _6819 = _6816.xy / float2(_6815);
                pos.x = _6819.x;
                pos.y = _6819.y;
                float3 _6824 = pos;
                float2 _6828 = (_6824.xy * 0.5) + float2(0.5);
                pos.x = _6828.x;
                pos.y = _6828.y;
                float3 _6835 = pos;
                float2 _6840 = uv_rect.xy + (_6835.xy * uv_rect.zw);
                pos.x = _6840.x;
                pos.y = _6840.y;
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
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _6935 = pos_1.z;
                    float3 _6936 = pos_1;
                    float2 _6939 = _6936.xy / float2(_6935);
                    pos_1.x = _6939.x;
                    pos_1.y = _6939.y;
                    float3 _6944 = pos_1;
                    float2 _6948 = (_6944.xy * 0.5) + float2(0.5);
                    pos_1.x = _6948.x;
                    pos_1.y = _6948.y;
                    float3 _6955 = pos_1;
                    float2 _6960 = uv_rect_1.xy + (_6955.xy * uv_rect_1.zw);
                    pos_1.x = _6960.x;
                    pos_1.y = _6960.y;
                    float4 _6973 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _6976 = _6973;
                    _6976.z = _6973.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _6976.xy / _6976.z, _6973.z / _6976.z);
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
    float3 cc_specular_tex_color = float3(1.0);
    float cc_specular_ltc = 0.0;
    float3 param_27 = vertex_normal;
    float3 param_28 = eye_vec;
    float param_29 = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness));
    spvUnsafeArray<float3, 4> param_30 = points;
    float4 param_31 = area_lights.data[idx].projector_rect;
    float param_32 = max_mipmap;
    float param_33;
    float2 param_34;
    float3 param_35;
    ltc_evaluate_specular(param_27, param_28, param_29, param_30, param_31, param_32, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ltc_lut1, ltc_lut1Smplr, ltc_lut2, ltc_lut2Smplr, param_33, param_34, param_35);
    cc_specular_ltc = param_33;
    float2 cc_fresnel = param_34;
    cc_specular_tex_color = param_35;
    float Fr = ((0.039999999105930328369140625 * fast::max(cc_fresnel.x, 0.0)) + (0.959999978542327880859375 * fast::max(cc_fresnel.y, 0.0))) * clearcoat;
    cc_attenuation = 1.0 - Fr;
    specular_light += (((((cc_specular_tex_color * cc_specular_ltc) * Fr) * color) * light_attenuation_ltc) * specular_amount);
    if (metallic < 1.0)
    {
        diffuse_light += ((((ltc_diffuse_tex_color * ltc_diffuse) * color) * light_attenuation_ltc) * cc_attenuation);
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

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]])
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
        bool _9269;
        if ((record_fade & 128u) != 0u)
        {
            _9269 = threshold >= share;
        }
        else
        {
            _9269 = threshold < share;
        }
        if (_9269)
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
    float2 uv = in.uv_interp;
    float2 uv2 = in.uv2_interp;
    float4 color_highp = in.color_interp;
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
    float3 m_fire_bark_emit = float3(0.0);
    float2 m_bark_scan_slope = float2(0.0);
    bool _9501;
    if (true)
    {
        _9501 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _9501 = true;
    }
    bool _9523;
    if (_9501)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _9523 = m_camera_cutout_discard(param, param_1, param_2, param_3, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _9523 = _9501;
    }
    if (_9523)
    {
        discard_fragment();
    }
    float2 m_base_uv = in.uv_interp;
    float4 m_albedo_tex = spvDescriptorSet3.m_texture_albedo.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv);
    m_albedo_tex *= color_highp;
    albedo_highp = (*spvDescriptorSet3.material).m_albedo.xyz * m_albedo_tex.xyz;
    float m_metallic_tex = dot(spvDescriptorSet3.m_texture_metallic.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv), (*spvDescriptorSet3.material).m_metallic_texture_channel);
    metallic_highp = m_metallic_tex * (*spvDescriptorSet3.material).m_metallic;
    specular_highp = (*spvDescriptorSet3.material).m_specular;
    float4 m_roughness_texture_channel = float4(0.0, 1.0, 0.0, 0.0);
    float m_roughness_tex = dot(spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv), m_roughness_texture_channel);
    roughness_highp = m_roughness_tex * (*spvDescriptorSet3.material).m_roughness;
    if ((*spvDescriptorSet3.material).m_bark_scan_strength > 0.0)
    {
        float2 m_suv = (m_base_uv * (*spvDescriptorSet3.material).m_bark_scan_scale) + in.m_bark_scan_off;
        float3 m_s1 = spvDescriptorSet3.m_bark_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_suv).xyz;
        float3 m_s2 = spvDescriptorSet3.m_bark_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, ((m_suv * 0.810000002384185791015625) + float2(0.430000007152557373046875, 0.61000001430511474609375))).xyz;
        float m_smx = smoothstep(0.300000011920928955078125, 0.699999988079071044921875, spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(0.310000002384185791015625, 0.070000000298023223876953125)) + float2(0.519999980926513671875, 0.180000007152557373046875))).y);
        float3 m_sd = mix(m_s1, m_s2, float3(m_smx));
        albedo_highp *= mix(1.0, m_sd.x * 2.0, (*spvDescriptorSet3.material).m_bark_scan_strength);
        m_bark_scan_slope = ((m_sd.yz - float2(0.5)) * 2.0) * (*spvDescriptorSet3.material).m_bark_scan_strength;
    }
    float m_bark_bare = 0.0;
    float3 m_bark_wood_n = float3(0.5, 0.5, 1.0);
    float m_bark_relief = spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z;
    float m_bare_field = fast::clamp(1.0 - (2.0 * color_highp.w), 0.0, 1.0);
    if (m_bare_field > 0.0)
    {
        float m_e1 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(1.10000002384185791015625, 0.3499999940395355224609375)) + float2(0.310000002384185791015625, 0.17000000178813934326171875))).y;
        float m_e2 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(5.0, 1.10000002384185791015625)) + float2(0.709999978542327880859375, 0.430000007152557373046875))).x;
        float m_e3 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(17.0, 3.0)) + float2(0.12999999523162841796875, 0.88999998569488525390625))).y;
        float m_edge_n = (((0.3499999940395355224609375 * m_bark_relief) + (0.300000011920928955078125 * m_e1)) + (0.2199999988079071044921875 * m_e2)) + (0.12999999523162841796875 * m_e3);
        m_bare_field += (0.5 * (0.5 - m_edge_n));
        m_bark_bare = smoothstep(0.4699999988079071044921875, 0.5299999713897705078125, m_bare_field);
    }
    float m_lw = fast::clamp((2.0 * color_highp.w) - 1.0, 0.0, 1.0);
    if (m_lw > 0.0040000001899898052215576171875)
    {
        m_lw *= (1.0 - smoothstep(0.0, -0.5, in.uv2_interp.y));
        m_lw *= (1.0 - smoothstep(0.0, -0.5, in.uv2_interp.x));
        float4 m_lm = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, in.uv2_interp);
        float m_bark_tone = fast::clamp(dot((*spvDescriptorSet3.material).m_albedo.xyz * m_albedo_tex.xyz, float3(0.300000011920928955078125, 0.5, 0.20000000298023223876953125)) / fast::max(dot(color_highp.xyz, float3(0.300000011920928955078125, 0.5, 0.20000000298023223876953125)), 0.001000000047497451305389404296875), 0.4000000059604644775390625, 1.39999997615814208984375);
        float m_ridge = mix(0.20000000298023223876953125, 1.2999999523162841796875, smoothstep(0.3499999940395355224609375, 0.75, spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z));
        float m_start = 0.60000002384185791015625 * fract(m_lm.z * 7.13000011444091796875);
        float m_grown = smoothstep(m_start, m_start + 0.20000000298023223876953125, m_lw);
        float m_tc = (((m_grown * m_lw) * 1.2000000476837158203125) * (1.0 - (0.4000000059604644775390625 * (*spvDescriptorSet3.material).m_lichen_leafy_share))) * m_ridge;
        float m_tf = m_lw * (0.1500000059604644775390625 + (0.5 * (*spvDescriptorSet3.material).m_lichen_leafy_share));
        float m_crust = 1.0 - smoothstep(m_tc - 0.07999999821186065673828125, m_tc, m_lm.x);
        float m_leafy = 1.0 - smoothstep(m_tf - 0.0599999986588954925537109375, m_tf, m_lm.y);
        float3 m_crust_col = ((*spvDescriptorSet3.material).m_lichen_crust_color * mix(float3(1.0), float3(0.89999997615814208984375, 1.0, 0.819999992847442626953125), float3(fract(m_lm.z * 5.30000019073486328125)))) * mix(0.819999992847442626953125, 1.10000002384185791015625, fract(m_lm.z * 13.69999980926513671875));
        float3 _9856;
        if (m_lm.z < (*spvDescriptorSet3.material).m_lichen_orange_share)
        {
            _9856 = float3((*spvDescriptorSet3.material).m_lichen_orange_color);
        }
        else
        {
            _9856 = m_crust_col;
        }
        float3 m_cc = (_9856 * mix(0.7799999713897705078125, 1.0499999523162841796875, m_lm.x)) * mix(1.0, m_bark_tone, 0.699999988079071044921875);
        float3 m_lc = ((*spvDescriptorSet3.material).m_lichen_leafy_color * mix(0.62000000476837158203125, 1.03999996185302734375, smoothstep(0.100000001490116119384765625, 0.89999997615814208984375, m_lm.y / fast::max(m_tf, 0.001000000047497451305389404296875)))) * mix(1.0, m_bark_tone, 0.25);
        albedo_highp = mix(albedo_highp, m_cc * m_lm.w, float3(m_crust * 0.85000002384185791015625));
        albedo_highp = mix(albedo_highp, m_lc * mix(1.0, m_lm.w, 0.60000002384185791015625), float3(m_leafy));
        roughness_highp = mix(roughness_highp, 0.89999997615814208984375, fast::max(m_crust, m_leafy));
    }
    if (m_bare_field > 0.0)
    {
        float2 m_wood_uv = m_base_uv + float2((*spvDescriptorSet3.material).m_wood_spiral * m_base_uv.y, 0.0);
        float m_warp = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_wood_uv.x * 0.60000002384185791015625, m_wood_uv.y * 0.119999997317790985107421875)).x;
        float m_mea = (spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.3499999940395355224609375) + 0.61000001430511474609375, m_wood_uv.y * 0.0900000035762786865234375)).y - 0.5) * 0.0599999986588954925537109375;
        float2 m_kq = m_wood_uv * float2(2.5, 0.829999983310699462890625);
        float2 m_kc = floor(m_kq);
        float m_kx_shift = 0.0;
        float m_knot = 0.0;
        for (int m_ky = -1; m_ky <= 1; m_ky++)
        {
            float2 m_cc_1 = m_kc + float2(0.0, float(m_ky));
            float m_kh = fract(sin(dot(m_cc_1, float2(17.299999237060546875, 91.6999969482421875))) * 43758.546875);
            if (m_kh < 0.5)
            {
                float2 m_ctr = (m_cc_1 + float2(0.20000000298023223876953125 + (0.60000002384185791015625 * fract(m_kh * 13.1000003814697265625)), 0.20000000298023223876953125 + (0.60000002384185791015625 * fract(m_kh * 7.69999980926513671875)))) / float2(2.5, 0.829999983310699462890625);
                float m_kr = (0.014999999664723873138427734375 + (0.02999999932944774627685546875 * fract(m_kh * 3.2999999523162841796875))) / 0.4000000059604644775390625;
                float2 m_dq = m_wood_uv - m_ctr;
                m_dq.x -= (round(m_dq.x * 1.0) * 1.0);
                float2 m_de = float2(m_dq.x, m_dq.y * 0.300000011920928955078125);
                float m_f = (m_kr * m_kr) / (dot(m_de, m_de) + ((0.300000011920928955078125 * m_kr) * m_kr));
                m_kx_shift += (m_dq.x * m_f);
                float m_kd = length(float2(m_dq.x, m_dq.y * 0.60000002384185791015625)) / m_kr;
                m_knot = fast::max(m_knot, (1.0 - smoothstep(0.550000011920928955078125, 0.75, m_kd)) * (0.75 + (0.25 * sin(m_kd * 30.0))));
            }
        }
        float m_fx = (((m_wood_uv.x - m_kx_shift) + m_mea) * 266.0) + (m_warp * 9.0);
        float m_fw = fwidth(m_fx);
        float m_fib = 0.5 + (0.5 * sin(6.283199787139892578125 * m_fx));
        m_fib = mix(m_fib, 0.5, smoothstep(0.25, 0.60000002384185791015625, m_fw));
        float m_bx = (m_wood_uv.x * 38.0) + (m_warp * 3.0);
        float m_kux = (m_wood_uv.x - m_kx_shift) + m_mea;
        float m_band = (0.60000002384185791015625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_kux * 9.0, m_wood_uv.y * 0.699999988079071044921875)).x) + (0.4000000059604644775390625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_kux * 31.0) + 0.4000000059604644775390625, m_wood_uv.y * 1.5)).x);
        float2 m_rq = float2(m_wood_uv.x * 140.0, (m_wood_uv.y * 26.0) + (m_warp * 2.0));
        float2 m_rc = floor(m_rq);
        float2 m_rl = fract(m_rq) - float2(0.5);
        float m_rh = fract(sin(dot(m_rc, float2(41.299999237060546875, 289.100006103515625))) * 43758.546875);
        float _10188;
        if (m_rh < 0.300000011920928955078125)
        {
            _10188 = (1.0 - smoothstep(0.119999997317790985107421875, 0.300000011920928955078125, abs(m_rl.x))) * (1.0 - smoothstep(0.25, 0.449999988079071044921875, abs(m_rl.y)));
        }
        else
        {
            _10188 = 0.0;
        }
        float m_ray = _10188;
        m_ray *= (1.0 - smoothstep(0.300000011920928955078125, 0.699999988079071044921875, fwidth(m_rq.x)));
        float m_grain = (0.550000011920928955078125 * m_fib) + (0.449999988079071044921875 * m_band);
        float m_wander = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.699999988079071044921875) + 0.5299999713897705078125, m_wood_uv.y * 0.0199999995529651641845703125)).x;
        float m_split = abs(fract((m_kux * 5.0) + (1.2000000476837158203125 * m_wander)) - 0.5);
        float m_run = smoothstep(0.5, 0.64999997615814208984375, spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.89999997615814208984375) + 0.20999999344348907470703125, m_wood_uv.y * 0.02999999932944774627685546875)).x);
        float m_checks = mix(1.0, smoothstep(0.00999999977648258209228515625, 0.070000000298023223876953125, m_split), m_run);
        float3 m_wood = ((float3((*spvDescriptorSet3.material).m_bark_wood_color) * (0.800000011920928955078125 + (0.319999992847442626953125 * m_grain))) * mix(0.300000011920928955078125, 1.0, m_checks)) * (1.0 - (0.300000011920928955078125 * m_ray));
        m_wood = mix(m_wood * float3(0.920000016689300537109375, 0.86000001430511474609375, 0.7799999713897705078125), m_wood * float3(1.08000004291534423828125, 1.08000004291534423828125, 1.059999942779541015625), float3(smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_band)));
        float m_fine = m_fib;
        float m_stain = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 1.2999999523162841796875) + 0.37000000476837158203125, (m_wood_uv.y * 0.60000002384185791015625) + 0.10999999940395355224609375)).x;
        float m_blot = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.550000011920928955078125) + 0.12999999523162841796875, (m_wood_uv.y * 0.2199999988079071044921875) + 0.61000001430511474609375)).y;
        float m_bleach = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.699999988079071044921875) + 0.519999980926513671875, (m_wood_uv.y * 0.300000011920928955078125) + 0.0500000007450580596923828125)).x;
        float m_zn = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.89999997615814208984375) + 0.709999978542327880859375, (m_wood_uv.y * 0.449999988079071044921875) + 0.2899999916553497314453125)).x;
        float m_zone = 1.0 - smoothstep(0.0040000001899898052215576171875, 0.01400000043213367462158203125, abs(m_zn - 0.5));
        m_wood *= mix(1.10000002384185791015625, 0.800000011920928955078125, smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_stain));
        m_wood = mix(m_wood, m_wood * float3(0.5, 0.4199999868869781494140625, 0.36000001430511474609375), float3(0.800000011920928955078125 * smoothstep(0.5, 0.7200000286102294921875, m_blot)));
        m_wood = mix(m_wood, float3(dot(m_wood, float3(0.3300000131130218505859375))) * 1.25, float3(0.5 * smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_bleach)));
        m_wood = mix(m_wood, m_wood * float3(0.3499999940395355224609375, 0.2800000011920928955078125, 0.2199999988079071044921875), float3(m_knot));
        float2 m_gq = m_wood_uv * float2(4.0, 1.60000002384185791015625);
        float2 m_gc = floor(m_gq);
        float2 m_gl = fract(m_gq);
        float m_gh = fract(sin(dot(m_gc, float2(127.09999847412109375, 311.70001220703125))) * 43758.546875);
        float m_gallery = 0.0;
        if (m_gh < 0.449999988079071044921875)
        {
            float m_gx = 0.3499999940395355224609375 + (0.300000011920928955078125 * fract(m_gh * 7.309999942779541015625));
            float m_along = smoothstep(0.100000001490116119384765625, 0.180000007152557373046875, m_gl.y) * (1.0 - smoothstep(0.819999992847442626953125, 0.89999997615814208984375, m_gl.y));
            float m_mother = (1.0 - smoothstep(0.01200000010430812835693359375, 0.02999999932944774627685546875, abs(m_gl.x - m_gx))) * m_along;
            float m_side = abs(m_gl.x - m_gx);
            float m_wig = abs(fract((m_gl.y * 11.0) + (0.60000002384185791015625 * sin((m_side * 25.0) + (m_gh * 20.0)))) - 0.5);
            float m_larva = ((1.0 - smoothstep(0.02999999932944774627685546875, 0.070000000298023223876953125, m_wig)) * (1.0 - smoothstep(0.119999997317790985107421875, 0.300000011920928955078125, m_side))) * m_along;
            m_gallery = fast::max(m_mother, 0.699999988079071044921875 * m_larva);
        }
        m_wood *= (1.0 - (0.64999997615814208984375 * m_gallery));
        m_wood = mix(m_wood, float3(0.02999999932944774627685546875, 0.02500000037252902984619140625, 0.0199999995529651641845703125), float3(0.85000002384185791015625 * m_zone));
        if ((*spvDescriptorSet3.material).m_bark_stripped_age >= 0.0)
        {
            float m_t = (*spvDescriptorSet3.material).m_bark_stripped_age;
            float3 m_c = mix(float3(0.689999997615814208984375, 0.17000000178813934326171875, 0.0199999995529651641845703125), float3(0.17000000178813934326171875, 0.02500000037252902984619140625, 0.008000000379979610443115234375), float3(smoothstep(0.0, 0.119999997317790985107421875, m_t)));
            m_c = mix(m_c, float3(0.032999999821186065673828125, 0.0130000002682209014892578125, 0.008000000379979610443115234375), float3(smoothstep(0.119999997317790985107421875, 1.0, m_t)));
            m_c = mix(m_c, float3(0.1500000059604644775390625, 0.0900000035762786865234375, 0.054999999701976776123046875), float3(smoothstep(1.0, 7.0, m_t)));
            float m_tone = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wood_uv * float2(1.7000000476837158203125, 0.60000002384185791015625)) + float2(0.20999999344348907470703125, 0.4000000059604644775390625))).y;
            float m_crk = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wood_uv * float2(7.0, 2.2000000476837158203125)) + float2(0.569999992847442626953125, 0.119999997317790985107421875))).x;
            float m_lines = 1.0 - smoothstep(0.014999999664723873138427734375, 0.0500000007450580596923828125, abs(m_crk - 0.5));
            m_c *= mix(0.85000002384185791015625, 1.12000000476837158203125, m_tone);
            m_c *= (1.0 - ((0.550000011920928955078125 * smoothstep(0.5, 5.0, m_t)) * m_lines));
            m_wood = m_c;
            m_bark_wood_n = float3(0.5, 0.5, 1.0);
        }
        float m_wchar = fast::clamp(((-in.uv2_interp.y) - 0.5) / 1.5, 0.0, 1.0);
        float m_char_w = 0.0;
        float m_char_h0 = 0.0;
        float m_char_h1 = 0.0;
        if (m_wchar > 0.0)
        {
            float m_wch_n = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 3.099999904632568359375) + 0.17000000178813934326171875, (m_wood_uv.y * 0.800000011920928955078125) + 0.5299999713897705078125)).y;
            float m_wch = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_wchar + (0.4000000059604644775390625 * (m_wch_n - 0.5)));
            float m_cw_n = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 2.2999999523162841796875) + 0.61000001430511474609375, (m_wood_uv.y * 0.89999997615814208984375) + 0.2700000107288360595703125)).x;
            float m_cx = (m_kux * 13.0) + (0.89999997615814208984375 * m_cw_n);
            float m_col = floor(m_cx);
            float m_colh = fract(sin((m_col * 91.6999969482421875) + 13.1000003814697265625) * 43758.546875);
            float m_cy = ((m_wood_uv.y * (3.0 + (2.0 * m_colh))) + (m_colh * 7.0)) + (0.5 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_col * 0.1369999945163726806640625, m_wood_uv.y * 0.699999988079071044921875)).y);
            float m_ex = abs(fract(m_cx) - 0.5);
            float m_ey = abs(fract(m_cy) - 0.5);
            float m_blk = smoothstep(0.014999999664723873138427734375, 0.0599999986588954925537109375, 0.5 - m_ex) * smoothstep(0.0199999995529651641845703125, 0.07999999821186065673828125, 0.5 - m_ey);
            m_blk = mix(1.0, m_blk, 1.0 - smoothstep(0.300000011920928955078125, 0.699999988079071044921875, fast::max(fwidth(m_cx), fwidth(m_cy))));
            float m_dome = (1.0 - (2.0 * m_ex)) * (1.0 - (2.0 * m_ey));
            float3 m_char_c = ((float3(0.04500000178813934326171875, 0.041000001132488250732421875, 0.037000000476837158203125) * mix(0.300000011920928955078125, 1.0, m_blk)) * (0.800000011920928955078125 + (0.3499999940395355224609375 * m_dome))) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_wch_n));
            m_wood = mix(m_wood, m_char_c, float3(m_wch));
            float m_ex1 = abs(fract(m_cx + 0.05200000107288360595703125) - 0.5);
            float m_blk1 = smoothstep(0.014999999664723873138427734375, 0.0599999986588954925537109375, 0.5 - m_ex1) * smoothstep(0.0199999995529651641845703125, 0.07999999821186065673828125, 0.5 - m_ey);
            m_char_w = m_wch;
            m_char_h0 = (0.5 * m_blk) + (0.300000011920928955078125 * m_dome);
            m_char_h1 = (0.5 * m_blk1) + ((0.300000011920928955078125 * (1.0 - (2.0 * m_ex1))) * (1.0 - (2.0 * m_ey)));
        }
        float2 m_wood_scan_slope = float2(0.0);
        if ((*spvDescriptorSet3.material).m_wood_scan_strength > 0.0)
        {
            float2 m_wuv = (m_wood_uv * (*spvDescriptorSet3.material).m_wood_scan_scale) + in.m_bark_scan_off.yx;
            float3 m_w1 = spvDescriptorSet3.m_wood_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_wuv).xyz;
            float3 m_w2 = spvDescriptorSet3.m_wood_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, ((m_wuv * 0.829999983310699462890625) + float2(0.2899999916553497314453125, 0.709999978542327880859375))).xyz;
            float m_wmx = smoothstep(0.300000011920928955078125, 0.699999988079071044921875, spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wood_uv * float2(0.2700000107288360595703125, 0.0599999986588954925537109375)) + float2(0.10999999940395355224609375, 0.829999983310699462890625))).y);
            float3 m_wd = mix(m_w1, m_w2, float3(m_wmx));
            float m_wk = (*spvDescriptorSet3.material).m_wood_scan_strength * (1.0 - m_char_w);
            m_wood *= mix(1.0, m_wd.x * 2.0, m_wk);
            m_wood_scan_slope = ((m_wd.yz - float2(0.5)) * 2.0) * m_wk;
        }
        float m_rim = smoothstep(0.25, 0.4699999988079071044921875, m_bare_field) * (1.0 - m_bark_bare);
        albedo_highp *= (1.0 - (0.449999988079071044921875 * m_rim));
        albedo_highp = mix(albedo_highp, m_wood, float3(m_bark_bare));
        roughness_highp = mix(roughness_highp, 0.800000011920928955078125, m_bark_bare);
        float m_du = 0.0040000001899898052215576171875;
        float m_split1 = abs(fract(((m_kux + m_du) * 5.0) + (1.2000000476837158203125 * m_wander)) - 0.5);
        float m_c1 = mix(1.0, smoothstep(0.00999999977648258209228515625, 0.070000000298023223876953125, m_split1), m_run);
        float m_bx1 = m_bx + (m_du * 38.0);
        float m_band1 = (0.60000002384185791015625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_kux + m_du) * 9.0, m_wood_uv.y * 0.699999988079071044921875)).x) + (0.4000000059604644775390625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(((m_kux + m_du) * 31.0) + 0.4000000059604644775390625, m_wood_uv.y * 1.5)).x);
        float m_h0 = ((0.60000002384185791015625 * m_band) + m_checks) - (0.60000002384185791015625 * m_gallery);
        float m_h1 = ((0.60000002384185791015625 * m_band1) + m_c1) - (0.60000002384185791015625 * m_gallery);
        m_h0 = mix(m_h0, 1.60000002384185791015625 * m_char_h0, m_char_w);
        m_h1 = mix(m_h1, 1.60000002384185791015625 * m_char_h1, m_char_w);
        float m_fib_n = (0.100000001490116119384765625 * cos(6.283199787139892578125 * m_fx)) * (1.0 - smoothstep(0.25, 0.60000002384185791015625, m_fw));
        m_bark_wood_n = float3(fast::clamp((0.5 - ((m_h1 - m_h0) * 4.0)) - m_fib_n, 0.0, 1.0), 0.5, 1.0);
        float3 _10944 = m_bark_wood_n;
        float2 _10951 = fast::clamp(_10944.xy + (m_wood_scan_slope * 0.5), float2(0.0), float2(1.0));
        m_bark_wood_n.x = _10951.x;
        m_bark_wood_n.y = _10951.y;
    }
    float m_silt = fast::clamp(((-in.uv2_interp.x) - 0.5) / 1.5, 0.0, 1.0);
    if (m_silt > 0.0)
    {
        float m_relief = spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z;
        float m_sn = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(2.2999999523162841796875, 0.699999988079071044921875)) + float2(0.189999997615814208984375, 0.769999980926513671875))).x;
        float m_sn2 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(9.0, 2.5)) + float2(0.61000001430511474609375, 0.070000000298023223876953125))).y;
        float m_cover = smoothstep(0.3499999940395355224609375, 0.75, ((m_silt * (1.60000002384185791015625 - (1.5 * m_relief))) + (0.300000011920928955078125 * (m_sn - 0.5))) + (0.119999997317790985107421875 * (m_sn2 - 0.5)));
        float3 m_silt_c = float3(0.12999999523162841796875, 0.104999996721744537353515625, 0.07500000298023223876953125) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_sn));
        m_silt_c = mix(m_silt_c, albedo_highp * float3(1.25, 1.10000002384185791015625, 0.89999997615814208984375), float3(0.3499999940395355224609375 * (1.0 - smoothstep(0.4000000059604644775390625, 0.800000011920928955078125, m_cover))));
        m_cover *= 0.85000002384185791015625;
        float m_band_1 = smoothstep(0.60000002384185791015625, 0.89999997615814208984375, m_silt) * (1.0 - smoothstep(0.89999997615814208984375, 1.0, m_silt));
        m_silt_c *= (1.0 - (0.25 * m_band_1));
        albedo_highp = mix(albedo_highp, m_silt_c, float3(m_cover));
        roughness_highp = mix(roughness_highp, 0.949999988079071044921875, m_cover);
    }
    float3 m_fire_w = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float2 param_4 = m_fire_w.xz;
    float4 m_fire_s = m_fire_state_at(param_4, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    if (m_fire_s.x > 0.0)
    {
        float m_fire_edge = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(1.2999999523162841796875, 0.4000000059604644775390625)) + float2(0.569999992847442626953125, 0.20999999344348907470703125))).x;
        float m_reach = m_fire_s.z * (0.699999988079071044921875 + (0.60000002384185791015625 * m_fire_edge));
        float m_charred = m_fire_s.x * (1.0 - smoothstep(0.800000011920928955078125, 1.0, (m_fire_w.y - in.m_bark_tree_y) / fast::max(m_reach, 0.0199999995529651641845703125)));
        float m_plates = spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z;
        albedo_highp = mix(albedo_highp, mix(albedo_highp * 0.25, float3(0.02999999932944774627685546875, 0.026000000536441802978515625, 0.02300000004470348358154296875), float3(smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_plates))), float3(m_charred));
        roughness_highp = mix(roughness_highp, 0.89999997615814208984375, m_charred);
        m_bark_bare *= (1.0 - m_charred);
        float m_fire_low = 1.0 - smoothstep(0.1500000059604644775390625, 0.5, m_fire_w.y - in.m_bark_tree_y);
        float m_fire_cracks = 1.0 - smoothstep(0.20000000298023223876953125, 0.449999988079071044921875, m_plates);
        float param_5 = m_fire_s.y;
        m_fire_bark_emit = (((m_fire_glow_color(param_5) * m_charred) * m_fire_low) * (0.1500000059604644775390625 + (0.85000002384185791015625 * m_fire_cracks))) * 3.0;
    }
    normal_map_highp = spvDescriptorSet3.m_texture_normal.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).xyz;
    normal_map_depth_highp = (*spvDescriptorSet3.material).m_normal_scale;
    float3 _11165 = normal_map_highp;
    float2 _11172 = fast::clamp(_11165.xy + (m_bark_scan_slope * 0.5), float2(0.0), float2(1.0));
    normal_map_highp.x = _11172.x;
    normal_map_highp.y = _11172.y;
    normal_map_highp = mix(normal_map_highp, m_bark_wood_n, float3(m_bark_bare * 0.85000002384185791015625));
    float3 param_6 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float param_7 = m_weather_rain_sample(param_6, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_rain_map).w;
    float param_8 = 0.300000011920928955078125;
    float param_9 = metallic_highp;
    float3 param_10 = albedo_highp;
    float param_11 = roughness_highp;
    float param_12 = specular_highp;
    float _11205 = m_weather_glaze_apply(param_7, param_8, param_9, param_10, param_11, param_12);
    albedo_highp = param_10;
    roughness_highp = param_11;
    specular_highp = param_12;
    float m_glaze_fill = _11205;
    normal_map_depth_highp *= (1.0 - m_glaze_fill);
    float3 m_snow_n_geo = fast::normalize((inv_view_matrix * float4(normal_highp, 0.0)).xyz);
    float3 m_snow_n = m_snow_n_geo;
    float3 m_snow_nm = float3((normal_map_highp.xy * 2.0) - float2(1.0), 0.0);
    m_snow_nm.z = sqrt(fast::max(0.0, 1.0 - dot(m_snow_nm.xy, m_snow_nm.xy)));
    m_snow_n = fast::normalize((inv_view_matrix * float4(fast::normalize(mix(normal_highp, ((tangent_highp * m_snow_nm.x) + (binormal_highp * m_snow_nm.y)) + (normal_highp * m_snow_nm.z), float3(normal_map_depth_highp))), 0.0)).xyz);
    float4 m_snow_s = float4((*spvDescriptorSet3.material).m_snow_amount, 0.85000002384185791015625, 0.0, 1.0);
    float3 param_13 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    m_snow_s = m_snow_cover_at(param_13, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
    m_snow_s.x *= (*spvDescriptorSet3.material).m_snow_amount;
    float param_14 = m_snow_s.x;
    float param_15 = (*spvDescriptorSet3.material).m_snow_max_slope;
    float3 param_16 = m_snow_n_geo;
    float3 param_17 = m_snow_n;
    float m_snow = m_snow_cover_weight(param_14, param_15, param_16, param_17);
    float m_snow_wet = m_snow_s.z;
    float m_snow_specular = specular_highp;
    float param_18 = m_snow;
    float param_19 = m_snow_s.y;
    float param_20 = m_snow_wet;
    float3 param_21 = albedo_highp;
    float param_22 = roughness_highp;
    float param_23 = metallic_highp;
    float param_24 = m_snow_specular;
    m_snow_cover_apply(param_18, param_19, param_20, param_21, param_22, param_23, param_24);
    albedo_highp = param_21;
    roughness_highp = param_22;
    metallic_highp = param_23;
    m_snow_specular = param_24;
    specular_highp = m_snow_specular;
    normal_map_highp = mix(normal_map_highp, float3(0.5, 0.5, 1.0), float3(m_snow));
    float m_snow_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
    float _11344;
    if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
    {
        _11344 = m_snow_pix;
    }
    else
    {
        _11344 = length(vertex0) * m_snow_pix;
    }
    float m_snow_fp = _11344;
    float3 param_25 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float3 param_26 = m_snow_n_geo;
    float param_27 = m_snow_fp;
    float param_28 = m_snow;
    float param_29 = m_snow_wet;
    float4x4 param_30 = read_view_matrix;
    float3 param_31 = tangent_highp;
    float3 param_32 = binormal_highp;
    float3 param_33 = normal_highp;
    float3 param_34 = normal_map_highp;
    float param_35 = normal_map_depth_highp;
    float param_36 = clearcoat_highp;
    float param_37 = clearcoat_roughness_highp;
    float param_38 = roughness_highp;
    float3 param_39 = specular_normal;
    m_snow_glint_apply_specular(param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
    normal_highp = param_33;
    normal_map_highp = param_34;
    normal_map_depth_highp = param_35;
    clearcoat_highp = param_36;
    clearcoat_roughness_highp = param_37;
    roughness_highp = param_38;
    specular_normal = param_39;
    emission_highp += m_fire_bark_emit;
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
    float4 color = color_highp;
    float3 normal_map = normal_map_highp;
    float3 geo_normal = fast::normalize(normal);
    float3 _11459 = normal_map;
    float2 _11463 = (_11459.xy * 2.0) - float2(1.0);
    normal_map.x = _11463.x;
    normal_map.y = _11463.y;
    normal_map.z = sqrt(fast::max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy)));
    normal = fast::normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), float3(normal_map_depth)));
    bool _11497 = !sc_disable_fog();
    bool _11504;
    if (_11497)
    {
        _11504 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _11504 = _11497;
    }
    if (_11504)
    {
        float3 param_40 = vertex0;
        fog = fog_process(param_40, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog())
    {
        float2 fog_uv = screen_uv;
        float2 param_41 = fog_uv;
        float param_42 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_41, param_42, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(fog.xyz * fog.w, 1.0 - fog.w);
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _11557 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _11557.x;
            res.y = _11557.y;
            res.z = _11557.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _11578 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _11578.x;
            res.y = _11578.y;
            res.z = _11578.z;
        }
        float opacity = 1.0 - res.w;
        float3 _11591;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _11591 = res.xyz / float3(opacity);
        }
        else
        {
            _11591 = float3(0.0);
        }
        fog = float4(_11591, opacity);
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_43 = 8u;
    uint decal_count = sc_decals(param_43);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _11633;
    float _11690;
    float _11704;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _11633 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _11633 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _11633;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _11675 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _11682;
        if (!_11675)
        {
            _11682 = any(uv_local > float3(1.0));
        }
        else
        {
            _11682 = _11675;
        }
        if (_11682)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _11690 = uv_local.y;
        }
        else
        {
            _11690 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _11704 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _11704 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _11690, _11704);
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
                float3 _11894 = decal_normal;
                float2 _11900 = (_11894.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _11900.x;
                decal_normal.y = _11900.y;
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
    float3 indirect_normal = normal;
    float3 param_44 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
    float3 param_45 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
    float sky_light_clouds = cloud_sky_light(param_44, param_45, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
    if (sc_scene_use_reflection_cubemap())
    {
        float3 ref_vec = reflect(-view, indirect_normal);
        ref_vec = mix(ref_vec, indirect_normal, float3(roughness * roughness));
        float horizon = fast::min(1.0 + dot(ref_vec, indirect_normal), 1.0);
        ref_vec = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * ref_vec;
        float lod = sqrt(roughness) * 7.0;
        float3 param_46 = ref_vec;
        float2 param_47 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_46, param_47);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
        indirect_specular_light *= (horizon * horizon);
    }
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 1u) != 0u)
    {
        ambient_light = (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.xyz;
        if (sc_scene_use_ambient_cubemap())
        {
            float3 ambient_dir = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * indirect_normal;
            float roughness_lod = 7.0;
            float3 param_48 = ambient_dir;
            float2 param_49 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
            float2 ambient_uv = vec3_to_oct_with_border(param_48, param_49);
            float3 octmap_ambient = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ambient_uv, level(roughness_lod)).xyz;
            float3 sky_ambient = fast::min(octmap_ambient * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
            ambient_light = mix(ambient_light, sky_ambient, float3((*spvDescriptorSet1.scene_data_block).data.ambient_color_sky_mix));
        }
    }
    float3 cc_specular_light = float3(0.0);
    float3 cc_ref_vec = float3(0.0);
    if (sc_scene_use_reflection_cubemap())
    {
        cc_ref_vec = reflect(-view, geo_normal);
        cc_ref_vec = mix(cc_ref_vec, geo_normal, float3(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness)));
        float3 cc_radiance_ref_vec = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * cc_ref_vec;
        float roughness_lod_1 = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness)) * 7.0;
        float3 param_50 = cc_radiance_ref_vec;
        float2 param_51 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv_1 = vec3_to_oct_with_border(param_50, param_51);
        float3 clearcoat_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv_1, level(roughness_lod_1)).xyz;
        cc_specular_light += fast::min(clearcoat_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
    }
    if (sc_use_sdfgi())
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
            bool _12432 = any(cascade_pos < float3(0.0));
            bool _12441;
            if (!_12432)
            {
                _12441 = any(cascade_pos >= float3((*spvDescriptorSet0.sdfgi).cascade_probe_size));
            }
            else
            {
                _12441 = _12432;
            }
            if (_12441)
            {
                continue;
            }
            cascade = i_1;
            break;
        }
        if (cascade < 8u)
        {
            bool use_specular = true;
            uint param_52 = cascade;
            float3 param_53 = cascade_pos;
            float3 param_54 = cam_pos;
            float3 param_55 = cam_normal;
            float3 param_56 = cam_reflection;
            bool param_57 = use_specular;
            float param_58 = roughness;
            float3 param_59;
            float3 param_60;
            float param_61;
            sdfgi_process(param_52, param_53, param_54, param_55, param_56, param_57, param_58, param_59, param_60, param_61, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
            float3 diffuse = param_59;
            float3 specular_1 = param_60;
            float blend = param_61;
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
                    uint param_62 = cascade + 1u;
                    float3 param_63 = cascade_pos;
                    float3 param_64 = cam_pos;
                    float3 param_65 = cam_normal;
                    float3 param_66 = cam_reflection;
                    bool param_67 = use_specular;
                    float param_68 = roughness;
                    float3 param_69;
                    float3 param_70;
                    float param_71;
                    sdfgi_process(param_62, param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, param_71, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
                    float3 diffuse2 = param_69;
                    float3 specular2 = param_70;
                    float blend2 = param_71;
                    diffuse = mix(diffuse, diffuse2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                    specular_1 = mix(specular_1, specular2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                }
            }
            ambient_light = diffuse;
            indirect_specular_light = specular_1;
        }
    }
    if (sc_use_ssao())
    {
        float2 param_72 = screen_uv;
        float ssao = spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_72, (*spvDescriptorSet1.scene_data_block))).x;
        ao = fast::min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, fast::max(ao_light_affect, (*spvDescriptorSet1.scene_data_block).data.ssao_light_affect), (*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect);
    }
    uint param_73 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_73);
    if (reflection_probe_count > 0u)
    {
        float4 reflection_accum = float4(0.0);
        float4 ambient_accum = float4(0.0);
        float4 cc_reflection_accum = float4(0.0);
        float3 bent_normal = normal;
        float3 ref_vec_1 = fast::normalize(reflect(-view, bent_normal));
        ref_vec_1 = mix(ref_vec_1, bent_normal, float3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _12634;
        for (uint i_2 = 0u; i_2 < reflection_probe_count; i_2++)
        {
            if (i_2 > 3u)
            {
                _12634 = (reflection_indices.y >> ((i_2 - 4u) * 8u)) & 255u;
            }
            else
            {
                _12634 = (reflection_indices.x >> (i_2 * 8u)) & 255u;
            }
            uint reflection_index = _12634;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _12659 = reflection_accum.w >= 1.0;
            bool _12665;
            if (_12659)
            {
                _12665 = cc_reflection_accum.w >= 1.0;
            }
            else
            {
                _12665 = _12659;
            }
            bool _12671;
            if (_12665)
            {
                _12671 = ambient_accum.w >= 1.0;
            }
            else
            {
                _12671 = _12665;
            }
            if (_12671)
            {
                break;
            }
            uint param_74 = reflection_index;
            float3 param_75 = vertex0;
            float3 param_76 = ref_vec_1;
            float3 param_77 = normal;
            float param_78 = roughness;
            float3 param_79 = ambient_light;
            float3 param_80 = cc_ref_vec;
            float param_81 = mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness);
            float4 param_82 = cc_reflection_accum;
            float4 param_83 = ambient_accum;
            float4 param_84 = reflection_accum;
            reflection_process(param_74, param_75, param_76, param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            cc_reflection_accum = param_82;
            ambient_accum = param_83;
            reflection_accum = param_84;
        }
        if (ambient_accum.w < 1.0)
        {
            float _12711 = ambient_accum.w;
            float4 _12714 = ambient_accum;
            float3 _12716 = (ambient_light * (1.0 - _12711)) + _12714.xyz;
            ambient_accum.x = _12716.x;
            ambient_accum.y = _12716.y;
            ambient_accum.z = _12716.z;
        }
        if (reflection_accum.w < 1.0)
        {
            float _12730 = reflection_accum.w;
            float4 _12733 = reflection_accum;
            float3 _12735 = (indirect_specular_light * (1.0 - _12730)) + _12733.xyz;
            reflection_accum.x = _12735.x;
            reflection_accum.y = _12735.y;
            reflection_accum.z = _12735.z;
        }
        if (cc_reflection_accum.w < 1.0)
        {
            float4 _12752 = cc_reflection_accum;
            float3 _12754 = (cc_specular_light * (1.0 - reflection_accum.w)) + _12752.xyz;
            cc_reflection_accum.x = _12754.x;
            cc_reflection_accum.y = _12754.y;
            cc_reflection_accum.z = _12754.z;
        }
        if (reflection_accum.w > 0.0)
        {
            indirect_specular_light = reflection_accum.xyz;
        }
        if (cc_reflection_accum.w > 0.0)
        {
            cc_specular_light = cc_reflection_accum.xyz;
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
    float param_85 = metallic;
    float param_86 = specular;
    float3 param_87 = albedo;
    float3 f0 = F0(param_85, param_86, param_87);
    float3 param_88 = f0;
    f0 = mix(f0, f0_Clear_Coat_To_Surface(param_88), float3(clearcoat));
    float4 r = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * roughness) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
    float ndotv = fast::clamp(dot(normal, view), 0.0, 1.0);
    float a004 = (fast::min(r.x * r.x, exp2((-9.27999973297119140625) * ndotv)) * r.x) + r.y;
    float2 env = (float2(-1.03999996185302734375, 1.03999996185302734375) * a004) + r.zw;
    energy_compensation = float3(1.0) + (f0 * ((1.0 / (env.x + env.y)) - 1.0));
    indirect_specular_light *= (energy_compensation * ((f0 * env.x) + float3(env.y * fast::clamp(50.0 * f0.y, metallic, 1.0))));
    float geo_NdotV = fast::max(dot(geo_normal, view), 9.9999997473787516355514526367188e-05);
    float param_89 = geo_NdotV;
    float NdotV5 = SchlickFresnel(param_89);
    float F = mix(0.039999999105930328369140625, 1.0, NdotV5) * clearcoat;
    float cc_attenuation = 1.0 - F;
    ambient_light *= cc_attenuation;
    indirect_specular_light *= cc_attenuation;
    indirect_specular_light += (cc_specular_light * F);
    uint param_90 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_90);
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
            bool _12971 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _12980;
            if (_12971)
            {
                _12980 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _12980 = _12971;
            }
            if (_12980)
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
                    float4 _13044 = v;
                    float3 _13046 = _13044.xyz + normal_bias;
                    v.x = _13046.x;
                    v.y = _13046.y;
                    v.z = _13046.z;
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
                        float4 _13097 = v_1;
                        float3 _13099 = _13097.xyz + normal_bias_1;
                        v_1.x = _13099.x;
                        v_1.y = _13099.y;
                        v_1.z = _13099.z;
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
                            float4 _13155 = v_2;
                            float3 _13157 = _13155.xyz + normal_bias_2;
                            v_2.x = _13157.x;
                            v_2.y = _13157.y;
                            v_2.z = _13157.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_2;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            float4 v_3 = float4(vertex0, 1.0);
                            float3 normal_bias_3 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w;
                            normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                            normal_bias_3 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                            float4 _13206 = v_3;
                            float3 _13208 = _13206.xyz + normal_bias_3;
                            v_3.x = _13208.x;
                            v_3.y = _13208.y;
                            v_3.z = _13208.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_3;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                        }
                    }
                }
                pssm_coord /= float4(pssm_coord.w);
                uint param_91 = i_3;
                bool blend_split = sc_directional_light_blend_split(param_91);
                float blend_split_weight = float(blend_split);
                float2 param_92 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                float4 param_93 = pssm_coord;
                float param_94 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_92, param_93, param_94, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                if (blend_split)
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                    {
                        float4 v_4 = float4(vertex0, 1.0);
                        float3 normal_bias_4 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y;
                        normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                        normal_bias_4 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _13300 = v_4;
                        float3 _13302 = _13300.xyz + normal_bias_4;
                        v_4.x = _13302.x;
                        v_4.y = _13302.y;
                        v_4.z = _13302.z;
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
                            float4 _13373 = v_5;
                            float3 _13375 = _13373.xyz + normal_bias_5;
                            v_5.x = _13375.x;
                            v_5.y = _13375.y;
                            v_5.z = _13375.z;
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
                                float4 _13444 = v_6;
                                float3 _13446 = _13444.xyz + normal_bias_6;
                                v_6.x = _13446.x;
                                v_6.y = _13446.y;
                                v_6.z = _13446.z;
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
                    float2 param_95 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                    float4 param_96 = pssm_coord;
                    float param_97 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    float shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_95, param_96, param_97, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    shadow = mix(shadow, shadow2, pssm_blend);
                }
                shadow = mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].fade_from, (*spvDescriptorSet0.directional_lights).data[i_3].fade_to, vertex0.z));
            }
            if (i_3 == 0u)
            {
                shadow *= sun_shadow;
                if (sc_use_screen_space_shadows())
                {
                    float contact_shadow = spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x;
                    shadow *= contact_shadow;
                }
            }
            shadows[i_3] = shadow;
        }
        uint param_98 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_98);
        float _13610;
        for (uint i_4 = 0u; i_4 < directional_lights_count_1; i_4++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_4].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _13583 = (*spvDescriptorSet0.directional_lights).data[i_4].bake_mode == 1u;
            bool _13592;
            if (_13583)
            {
                _13592 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _13592 = _13583;
            }
            if (_13592)
            {
                continue;
            }
            float shadow_1 = 1.0;
            shadow_1 = mix(1.0, shadows[i_4], (*spvDescriptorSet0.directional_lights).data[i_4].shadow_opacity);
            float param_99 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows())
            {
                _13610 = (*spvDescriptorSet0.directional_lights).data[i_4].size;
            }
            else
            {
                _13610 = 0.0;
            }
            float size_A = _13610;
            uint param_100 = i_4;
            float3 param_101 = vertex0;
            uint param_102 = i_4;
            float3 param_103 = vertex0;
            uint param_104 = i_4;
            float3 param_105 = vertex0;
            float3 param_106 = normal;
            float3 param_107 = float3((*spvDescriptorSet0.directional_lights).data[i_4].direction);
            float3 param_108 = view;
            float param_109 = size_A;
            float3 param_110 = (((float3((*spvDescriptorSet0.directional_lights).data[i_4].color) * (*spvDescriptorSet0.directional_lights).data[i_4].energy) * tint) * directional_cloud_projector(param_100, param_101, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_102, param_103, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_104, param_105, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b));
            bool param_111 = true;
            float param_112 = shadow_1;
            float3 param_113 = f0;
            float param_114 = roughness;
            float param_115 = metallic;
            float param_116 = (*spvDescriptorSet0.directional_lights).data[i_4].specular;
            float3 param_117 = albedo;
            float param_118 = alpha;
            float2 param_119 = screen_uv;
            float3 param_120 = energy_compensation;
            float param_121 = clearcoat;
            float param_122 = clearcoat_roughness;
            float3 param_123 = geo_normal;
            float3 param_124 = diffuse_light;
            float3 param_125 = direct_specular_light;
            light_compute(param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115, param_116, param_117, param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125);
            alpha = param_118;
            diffuse_light = param_124;
            direct_specular_light = param_125;
        }
    }
    uint param_126 = 8u;
    uint omni_light_count = sc_omni_lights(param_126);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _13713;
    for (uint i_5 = 0u; i_5 < omni_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _13713 = (omni_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _13713 = (omni_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index = _13713;
        if ((i_5 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_127 = light_index;
        float3 param_128 = vertex0;
        float3 param_129 = view;
        float3 param_130 = normal;
        float3 param_131 = vertex_ddx;
        float3 param_132 = vertex_ddy;
        float3 param_133 = f0;
        float param_134 = roughness;
        float param_135 = metallic;
        float param_136 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_137 = albedo;
        float param_138 = alpha;
        float2 param_139 = screen_uv;
        float3 param_140 = energy_compensation;
        float param_141 = clearcoat;
        float param_142 = clearcoat_roughness;
        float3 param_143 = geo_normal;
        float3 param_144 = diffuse_light;
        float3 param_145 = direct_specular_light;
        light_process_omni(param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, param_138, param_139, param_140, param_141, param_142, param_143, param_144, param_145, positional_shadow_offset, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_138;
        diffuse_light = param_144;
        direct_specular_light = param_145;
    }
    uint param_146 = 8u;
    uint spot_light_count = sc_spot_lights(param_146);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _13804;
    for (uint i_6 = 0u; i_6 < spot_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _13804 = (spot_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _13804 = (spot_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_1 = _13804;
        if ((i_6 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_147 = light_index_1;
        float3 param_148 = vertex0;
        float3 param_149 = view;
        float3 param_150 = normal;
        float3 param_151 = vertex_ddx;
        float3 param_152 = vertex_ddy;
        float3 param_153 = f0;
        float param_154 = roughness;
        float param_155 = metallic;
        float param_156 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_157 = albedo;
        float param_158 = alpha;
        float2 param_159 = screen_uv;
        float3 param_160 = energy_compensation;
        float param_161 = clearcoat;
        float param_162 = clearcoat_roughness;
        float3 param_163 = geo_normal;
        float3 param_164 = diffuse_light;
        float3 param_165 = direct_specular_light;
        light_process_spot(param_147, param_148, param_149, param_150, param_151, param_152, param_153, param_154, param_155, param_156, param_157, param_158, param_159, param_160, param_161, param_162, param_163, param_164, param_165, positional_shadow_offset, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_158;
        diffuse_light = param_164;
        direct_specular_light = param_165;
    }
    uint param_166 = 8u;
    uint area_light_count = sc_area_lights(param_166);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _13895;
    for (uint i_7 = 0u; i_7 < area_light_count; i_7++)
    {
        if (i_7 > 3u)
        {
            _13895 = (area_indices.y >> ((i_7 - 4u) * 8u)) & 255u;
        }
        else
        {
            _13895 = (area_indices.x >> (i_7 * 8u)) & 255u;
        }
        uint light_index_2 = _13895;
        if ((i_7 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_167 = light_index_2;
        float3 param_168 = vertex0;
        float3 param_169 = view;
        float3 param_170 = normal;
        float3 param_171 = vertex_ddx;
        float3 param_172 = vertex_ddy;
        float3 param_173 = f0;
        float param_174 = roughness;
        float param_175 = metallic;
        float param_176 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_177 = albedo;
        float param_178 = alpha;
        float2 param_179 = screen_uv;
        float3 param_180 = energy_compensation;
        float param_181 = clearcoat;
        float param_182 = clearcoat_roughness;
        float3 param_183 = geo_normal;
        float3 param_184 = diffuse_light;
        float3 param_185 = direct_specular_light;
        light_process_area(param_167, param_168, param_169, param_170, param_171, param_172, param_173, param_174, param_175, param_176, param_177, param_178, param_179, param_180, param_181, param_182, param_183, param_184, param_185, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_178;
        diffuse_light = param_184;
        direct_specular_light = param_185;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (1.0 - metallic);
    ambient_light *= (1.0 - metallic);
    float4 out_color = float4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    float4 _13998 = out_color;
    float3 _14005 = mix(_13998.xyz, fog.xyz, float3(fog.w));
    out_color.x = _14005.x;
    out_color.y = _14005.y;
    out_color.z = _14005.z;
    float4 _14012 = out_color;
    float3 _14016 = _14012.xyz / float3(sc_luminance_multiplier());
    out_color.x = _14016.x;
    out_color.y = _14016.y;
    out_color.z = _14016.z;
    out.frag_color = out_color;
    if (sc_float_color_dither())
    {
        float2 param_186 = gl_FragCoord.xy;
        float3 param_187 = out.frag_color.xyz;
        float3 param_188 = float_color_dither_noise(param_186);
        float3 _14037 = float_color_dither(param_187, param_188);
        out.frag_color.x = _14037.x;
        out.frag_color.y = _14037.y;
        out.frag_color.z = _14037.z;
    }
    else
    {
        if (sc_use_material_debanding())
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _14063 = out.frag_color;
            float3 _14065 = _14063.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _14065.x;
            out.frag_color.y = _14065.y;
            out.frag_color.z = _14065.z;
        }
    }
    return out;
}

