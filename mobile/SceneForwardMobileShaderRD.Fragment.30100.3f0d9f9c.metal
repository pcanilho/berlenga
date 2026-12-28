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

constant uint _865 = {};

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
};

constant spvUnsafeArray<float, 16> _1844 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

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
    bool _1760;
    if (!false)
    {
        _1760 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _1760 = false;
    }
    if (_1760)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1784;
    if (m_p_projection[3].w == 1.0)
    {
        _1784 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1784 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1784;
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
    return m_w > ((_1844[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
float4 m_weather_rain_sample(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_rain_map)
{
    bool _3264 = ((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0;
    bool _3276;
    if (!_3264)
    {
        _3276 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_rain_lies])[0u]) != 0u);
    }
    else
    {
        _3276 = _3264;
    }
    if (_3276)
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
    bool _2293 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _2303;
    if (_2293)
    {
        _2303 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _2303 = _2293;
    }
    if (_2303)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _2333 = all(m_wuv >= float2(0.0));
        bool _2339;
        if (_2333)
        {
            _2339 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _2339 = _2333;
        }
        if (_2339)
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
        float _2393;
        if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
        {
            _2393 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _2393 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _2393;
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
    bool _2504 = m_s.x <= 0.0;
    bool _2511;
    if (_2504)
    {
        _2511 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _2511 = _2504;
    }
    if (_2511)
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
    bool _2837 = any(m_nuv < float2(0.0));
    bool _2844;
    if (!_2837)
    {
        _2844 = any(m_nuv > float2(1.0));
    }
    else
    {
        _2844 = _2837;
    }
    if (_2844)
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
    float _2888;
    if (m_c.w >= 100.0)
    {
        _2888 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _2888 = 1.0;
    }
    float m_below = _2888;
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
    float2 _668;
    if (n.z >= 0.0)
    {
        _668 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _668 = oct_wrap(param);
    }
    n.x = _668.x;
    n.y = _668.y;
    float3 _683 = n;
    float2 _688 = (_683.xy * 0.5) + float2(0.5);
    n.x = _688.x;
    n.y = _688.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _700 = vec3_to_oct(param);
    float2 uv = _700;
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
            float _8965;
            if (dist > 0.0)
            {
                _8965 = s / dist;
            }
            else
            {
                _8965 = 0.0;
            }
            float y_s = mix(cam_y, y, _8965);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _8987;
            if (u < 0.001000000047497451305389404296875)
            {
                _8987 = 1.0 - (0.5 * u);
            }
            else
            {
                _8987 = (1.0 - exp(-u)) / u;
            }
            float g = _8987;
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
    int3 _8604 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_8604.xy), uint(_8604.z), 0).xy;
    int3 _8625 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_8625.xy), uint(_8625.z), 0).x;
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
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1658 = any(uv < float2(0.0));
    bool _1665;
    if (!_1658)
    {
        _1665 = any(uv > float2(1.0));
    }
    else
    {
        _1665 = _1658;
    }
    if (_1665)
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
bool sc_scene_use_reflection_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_lightmap_bicubic_filter(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(10)) & 1u) != 0u;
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
    float3 _1127 = uv;
    float2 _1132 = (_1127.xy * texture_size) + float2(0.5);
    uv.x = _1132.x;
    uv.y = _1132.y;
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
    float3 _1242 = float3(p0, uv.z);
    float3 _1254 = float3(p1, uv.z);
    float param_7 = fuv.y;
    float3 _1272 = float3(p2, uv.z);
    float3 _1284 = float3(p3, uv.z);
    return (((tex.sample(SAMPLER_LINEAR_CLAMP, _1242.xy, uint(rint(_1242.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1254.xy, uint(rint(_1254.z))) * g1x)) * g0(param_6)) + (((tex.sample(SAMPLER_LINEAR_CLAMP, _1272.xy, uint(rint(_1272.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1284.xy, uint(rint(_1284.z))) * g1x)) * g1(param_7));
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
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const half3& ref_vec, thread const half3& normal, thread const half& roughness, thread const half3& ambient_light, thread const half3& cc_ref_vec, thread const half& cc_roughness, thread half4& cc_reflection_accum, thread half4& ambient_accum, thread half4& reflection_accum, constant SceneDataBlock& scene_data_block, const device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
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
    bool _7633 = reflections.data[ref_index].intensity > 0.0;
    bool _7639;
    if (_7633)
    {
        _7639 = reflection_accum.w < half(1.0);
    }
    else
    {
        _7639 = _7633;
    }
    if (_7639)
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
        float3 _7732 = float3(reflection_uv, reflections.data[ref_index].index);
        half3 _7748 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7732.xy, uint(rint(_7732.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(8188.0)));
        half4 reflection;
        reflection.x = _7748.x;
        reflection.y = _7748.y;
        reflection.z = _7748.z;
        reflection.w = reflection_blend;
        half _7758 = reflection.w;
        half4 _7759 = reflection;
        half3 _7761 = _7759.xyz * _7758;
        reflection.x = _7761.x;
        reflection.y = _7761.y;
        reflection.z = _7761.z;
        reflection_accum += reflection;
    }
    bool _7774 = reflections.data[ref_index].intensity > 0.0;
    bool _7780;
    if (_7774)
    {
        _7780 = cc_reflection_accum.w < half(1.0);
    }
    else
    {
        _7780 = _7774;
    }
    if (_7780)
    {
        float3 local_cc_ref_vec = (reflections.data[ref_index].local_matrix * float4(float3(cc_ref_vec), 0.0)).xyz;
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
        half cc_reflection_blend = max(half(0.0), blend - cc_reflection_accum.w);
        float cc_roughness_lod = float(sqrt(cc_roughness)) * 7.0;
        float3 param_2 = local_cc_ref_vec;
        float2 param_3 = border_size;
        float2 cc_reflection_uv = vec3_to_oct_with_border(param_2, param_3);
        float3 _7870 = float3(cc_reflection_uv, reflections.data[ref_index].index);
        half3 _7884 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7870.xy, uint(rint(_7870.z)), level(cc_roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(8188.0)));
        half4 cc_reflection;
        cc_reflection.x = _7884.x;
        cc_reflection.y = _7884.y;
        cc_reflection.z = _7884.z;
        cc_reflection.w = cc_reflection_blend;
        half _7894 = cc_reflection.w;
        half4 _7895 = cc_reflection;
        half3 _7897 = _7895.xyz * _7894;
        cc_reflection.x = _7897.x;
        cc_reflection.y = _7897.y;
        cc_reflection.z = _7897.z;
        cc_reflection_accum += cc_reflection;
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
            float3 param_4 = local_amb_vec;
            float2 param_5 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_4, param_5);
            float3 _7956 = float3(ambient_uv, reflections.data[ref_index].index);
            half3 _7966 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7956.xy, uint(rint(_7956.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(8188.0)));
            half4 ambient_out;
            ambient_out.x = _7966.x;
            ambient_out.y = _7966.y;
            ambient_out.z = _7966.z;
            ambient_out.w = ambient_blend;
            half _7976 = ambient_out.w;
            half4 _7977 = ambient_out;
            half3 _7979 = _7977.xyz * _7976;
            ambient_out.x = _7979.x;
            ambient_out.y = _7979.y;
            ambient_out.z = _7979.z;
            ambient_accum += ambient_out;
            break;
        }
        case 2u:
        {
            half ambient_blend_1 = max(half(0.0), blend - ambient_accum.w);
            half3 _8000 = half3(float3(reflections.data[ref_index].ambient));
            half4 ambient_out_1;
            ambient_out_1.x = _8000.x;
            ambient_out_1.y = _8000.y;
            ambient_out_1.z = _8000.z;
            ambient_out_1.w = ambient_blend_1;
            half _8010 = ambient_out_1.w;
            half4 _8011 = ambient_out_1;
            half3 _8013 = _8011.xyz * _8010;
            ambient_out_1.x = _8013.x;
            ambient_out_1.y = _8013.y;
            ambient_out_1.z = _8013.z;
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
half3 f0_Clear_Coat_To_Surface(thread const half3& f0)
{
    return clamp((f0 * ((f0 * (half3(half(0.94140625)) - (f0 * half(0.262939453125)))) + half3(half(0.346435546875)))) - half3(half(0.028594970703125)), half3(half(0.0)), half3(half(1.0)));
}

static inline __attribute__((always_inline))
half SchlickFresnel(thread const half& u)
{
    half m = half(1.0) - u;
    half m2 = m * m;
    return (m2 * m2) * m;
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
        float4 _4922 = float4(pos, depth, 1.0);
        float4 _4925 = _4922;
        _4925.z = _4922.w;
        return half(shadow.sample_compare(shadow_sampler, _4925.xy / _4925.z, _4922.z / _4925.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(draw_call); i++)
    {
        float4 _4992 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _4995 = _4992;
        _4995.z = _4992.w;
        avg += shadow.sample_compare(shadow_sampler, _4995.xy / _4995.z, _4992.z / _4995.z);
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
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    bool _1343 = cloud_sky_data.info.x < 0.5;
    bool _1351;
    if (!_1343)
    {
        _1351 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1351 = _1343;
    }
    if (_1351)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1369 = any(uv < float2(0.0));
    bool _1376;
    if (!_1369)
    {
        _1376 = any(uv > float2(1.0));
    }
    else
    {
        _1376 = _1369;
    }
    if (_1376)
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
    bool _1524 = all(uv >= float2(0.0));
    bool _1530;
    if (_1524)
    {
        _1530 = all(uv <= float2(1.0));
    }
    else
    {
        _1530 = _1524;
    }
    bool inside = _1530;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1543;
        if (inside)
        {
            _1543 = proj.xyz * proj.w;
        }
        else
        {
            _1543 = float3(1.0);
        }
        return _1543;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1563;
    if (inside)
    {
        _1563 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1563 = 1.0;
    }
    float far_w = _1563;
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
    bool _8065 = any(uvw.xy < float2(0.0));
    bool _8073;
    if (!_8065)
    {
        _8073 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _8073 = _8065;
    }
    bool _8080;
    if (!_8073)
    {
        _8080 = uvw.z < 0.0;
    }
    else
    {
        _8080 = _8073;
    }
    if (_8080)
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
    bool _8189 = any(uvw.xy < float2(0.0));
    bool _8197;
    if (!_8189)
    {
        _8197 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _8197 = _8189;
    }
    bool _8204;
    if (!_8197)
    {
        _8204 = uvw.z <= 0.0;
    }
    else
    {
        _8204 = _8197;
    }
    if (_8204)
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
half D_GGX(thread const half& NoH, thread const half& roughness, thread const half3& n, thread const half3& h)
{
    half a = NoH * roughness;
    half3 NxH = cross(n, h);
    half k = roughness / (dot(NxH, NxH) + (a * a));
    half d = (k * k) * half(0.318115234375);
    return min(d, half(65504.0));
}

static inline __attribute__((always_inline))
half V_Kelemen(thread const half& LdotH)
{
    return min(half(0.25) / ((LdotH * LdotH) + half(9.9956989288330078125e-05)), half(65504.0));
}

static inline __attribute__((always_inline))
half V_GGX(thread const half& NdotL, thread const half& NdotV, thread const half& alpha)
{
    half v = half(0.5) / mix((half(2.0) * NdotL) * NdotV, NdotL + NdotV, alpha);
    return min(v, half(65504.0));
}

static inline __attribute__((always_inline))
void light_compute(thread const half3& N, thread const half3& L, thread const half3& V, thread const half& A, thread const half3& light_color, thread const bool& is_directional, thread const half& attenuation, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const half& specular_amount, thread const half3& albedo, thread const half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light)
{
    half NdotL = min(A + dot(N, L), half(1.0));
    half cNdotV = max(dot(N, V), half(9.9956989288330078125e-05));
    half cc_attenuation = half(1.0);
    if (is_directional || (attenuation > half(6.103515625e-05)))
    {
        half cNdotL = max(NdotL, half(0.0));
        half3 H = normalize(V + L);
        half cLdotH = clamp(A + dot(L, H), half(0.0), half(1.0));
        half ccNdotL = clamp(A + dot(vertex_normal, L), half(0.0), half(1.0));
        half ccNdotH = clamp(A + dot(vertex_normal, H), half(0.0), half(1.0));
        half param = cLdotH;
        half cLdotH5 = SchlickFresnel(param);
        half param_1 = ccNdotH;
        half param_2 = mix(half(0.00099945068359375), half(0.0999755859375), clearcoat_roughness);
        half3 param_3 = vertex_normal;
        half3 param_4 = H;
        half Dr = D_GGX(param_1, param_2, param_3, param_4);
        half param_5 = cLdotH;
        half Gr = V_Kelemen(param_5);
        half Fr = mix(half(0.03997802734375), half(1.0), cLdotH5) * clearcoat;
        cc_attenuation = half(1.0) - Fr;
        half clearcoat_specular_brdf_NL = ((Dr * Gr) * Fr) * ccNdotL;
        specular_light += (((light_color * clearcoat_specular_brdf_NL) * attenuation) * specular_amount);
        if (metallic < half(1.0))
        {
            half diffuse_brdf_NL = cNdotL * half(0.318115234375);
            diffuse_light += (((light_color * diffuse_brdf_NL) * attenuation) * cc_attenuation);
        }
        if (roughness > half(0.0))
        {
            half cNdotH = clamp(A + dot(N, H), half(0.0), half(1.0));
            half alpha_ggx = roughness * roughness;
            half param_6 = cNdotH;
            half param_7 = alpha_ggx;
            half3 param_8 = N;
            half3 param_9 = H;
            half D = D_GGX(param_6, param_7, param_8, param_9);
            half param_10 = cNdotL;
            half param_11 = cNdotV;
            half param_12 = alpha_ggx;
            half G = V_GGX(param_10, param_11, param_12);
            half f90 = clamp(dot(f0, half3(half(16.5))), metallic, half(1.0));
            half3 F = f0 + ((half3(f90) - f0) * cLdotH5);
            half3 specular_brdf_NL = (((energy_compensation * cNdotL) * D) * F) * G;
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
        float4 _5131 = float4(pos, depth, 1.0);
        float4 _5134 = _5131;
        _5134.z = _5131.w;
        return half(shadow.sample_compare(shadow_sampler, _5134.xy / _5134.z, _5131.z / _5134.z));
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
        float4 _5244 = float4(sample_coord, depth, 1.0);
        float4 _5247 = _5244;
        _5247.z = _5244.w;
        avg += shadow.sample_compare(shadow_sampler, _5247.xy / _5247.z, _5244.z / _5247.z);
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
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    half omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    half size = half(0.0);
    bool _5316 = sc_use_light_soft_shadows(draw_call);
    bool _5323;
    if (_5316)
    {
        _5323 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _5323 = _5316;
    }
    if (_5323)
    {
        half t = half(omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _5345 = omni_attenuation > half(6.103515625e-05);
    bool _5352;
    if (_5345)
    {
        _5352 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5352 = _5345;
    }
    if (_5352)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _5363 = base_uv_rect;
        float2 _5365 = _5363.xy + texel_size;
        base_uv_rect.x = _5365.x;
        base_uv_rect.y = _5365.y;
        float4 _5372 = base_uv_rect;
        float2 _5374 = _5372.zw - (texel_size * 2.0);
        base_uv_rect.z = _5374.x;
        base_uv_rect.w = _5374.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _5388;
        if (positional_shadow_offset > 0.0)
        {
            _5388 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _5388 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _5388;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _5443 = sc_use_light_soft_shadows(draw_call);
        bool _5450;
        if (_5443)
        {
            _5450 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5450 = _5443;
        }
        if (_5450)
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
                    float4 _5569 = uv_rect;
                    float2 _5571 = _5569.xy + flip_offset;
                    uv_rect.x = _5571.x;
                    uv_rect.y = _5571.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _5582 = pos.z;
                float3 _5583 = pos;
                float2 _5586 = _5583.xy / float2(_5582);
                pos.x = _5586.x;
                pos.y = _5586.y;
                float3 _5591 = pos;
                float2 _5595 = (_5591.xy * 0.5) + float2(0.5);
                pos.x = _5595.x;
                pos.y = _5595.y;
                float3 _5602 = pos;
                float2 _5607 = uv_rect.xy + (_5602.xy * uv_rect.zw);
                pos.x = _5607.x;
                pos.y = _5607.y;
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
                        float4 _5705 = uv_rect_1;
                        float2 _5707 = _5705.xy + flip_offset;
                        uv_rect_1.x = _5707.x;
                        uv_rect_1.y = _5707.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _5718 = pos_1.z;
                    float3 _5719 = pos_1;
                    float2 _5722 = _5719.xy / float2(_5718);
                    pos_1.x = _5722.x;
                    pos_1.y = _5722.y;
                    float3 _5727 = pos_1;
                    float2 _5731 = (_5727.xy * 0.5) + float2(0.5);
                    pos_1.x = _5731.x;
                    pos_1.y = _5731.y;
                    float3 _5738 = pos_1;
                    float2 _5743 = uv_rect_1.xy + (_5738.xy * uv_rect_1.zw);
                    pos_1.x = _5743.x;
                    pos_1.y = _5743.y;
                    float4 _5756 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _5759 = _5756;
                    _5759.z = _5756.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _5759.xy / _5759.z, _5756.z / _5759.z));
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
                float4 _5791 = uv_rect_2;
                float2 _5793 = _5791.xy + flip_offset;
                uv_rect_2.x = _5793.x;
                uv_rect_2.y = _5793.y;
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
    bool _5852 = sc_use_light_projector(draw_call);
    bool _5860;
    if (_5852)
    {
        _5860 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5860 = _5852;
    }
    if (_5860)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _5897 = local_v.z;
        float3 _5898 = local_v;
        float2 _5901 = _5898.xy / float2(_5897);
        local_v.x = _5901.x;
        local_v.y = _5901.y;
        float3 _5906 = local_v;
        float2 _5910 = (_5906.xy * 0.5) + float2(0.5);
        local_v.x = _5910.x;
        local_v.y = _5910.y;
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
            float _5972 = local_v_ddx.z;
            float3 _5973 = local_v_ddx;
            float2 _5976 = _5973.xy / float2(_5972);
            local_v_ddx.x = _5976.x;
            local_v_ddx.y = _5976.y;
            float3 _5981 = local_v_ddx;
            float2 _5985 = (_5981.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _5985.x;
            local_v_ddx.y = _5985.y;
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
            float _6028 = local_v_ddy.z;
            float3 _6029 = local_v_ddy;
            float2 _6032 = _6029.xy / float2(_6028);
            local_v_ddy.x = _6032.x;
            local_v_ddy.y = _6032.y;
            float3 _6037 = local_v_ddy;
            float2 _6041 = (_6037.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _6041.x;
            local_v_ddy.y = _6041.y;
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
    half param_25 = clearcoat;
    half param_26 = clearcoat_roughness;
    half3 param_27 = vertex_normal;
    half3 param_28 = diffuse_light;
    half3 param_29 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29);
    alpha = param_22;
    diffuse_light = param_28;
    specular_light = param_29;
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
        float4 _5026 = float4(pos, depth, 1.0);
        float4 _5029 = _5026;
        _5029.z = _5026.w;
        return half(shadow.sample_compare(shadow_sampler, _5029.xy / _5029.z, _5026.z / _5029.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float4 _5091 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _5094 = _5091;
        _5094.z = _5091.w;
        avg += shadow.sample_compare(shadow_sampler, _5094.xy / _5094.z, _5091.z / _5094.z);
    }
    return half(avg * (1.0 / float(sc_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights)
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
    bool _6208 = sc_use_light_soft_shadows(draw_call);
    bool _6215;
    if (_6208)
    {
        _6215 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _6215 = _6208;
    }
    if (_6215)
    {
        half t = half(spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _6237 = spot_attenuation > half(6.103515625e-05);
    bool _6244;
    if (_6237)
    {
        _6244 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6244 = _6237;
    }
    if (_6244)
    {
        float3 normal_bias = ((float3(normal) * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - float(abs(dot(normal, light_rel_vec_norm))));
        float3 _6267;
        if (positional_shadow_offset > 0.0)
        {
            _6267 = float3(light_rel_vec_norm) * positional_shadow_offset;
        }
        else
        {
            _6267 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _6267;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _6303 = sc_use_light_soft_shadows(draw_call);
        bool _6310;
        if (_6303)
        {
            _6310 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6310 = _6303;
        }
        if (_6310)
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
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _6489 = float4(suv_1, splane.z, 1.0);
                    float4 _6492 = _6489;
                    _6492.z = _6489.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _6492.xy / _6492.z, _6489.z / _6492.z));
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
    bool _6550 = sc_use_light_projector(draw_call);
    bool _6558;
    if (_6550)
    {
        _6558 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _6558 = _6550;
    }
    if (_6558)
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
    half param_22 = clearcoat;
    half param_23 = clearcoat_roughness;
    half3 param_24 = vertex_normal;
    half3 param_25 = diffuse_light;
    half3 param_26 = specular_light;
    light_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26);
    alpha = param_19;
    diffuse_light = param_25;
    specular_light = param_26;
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
    float _3333;
    if (p_x >= 0.0)
    {
        _3333 = res;
    }
    else
    {
        _3333 = 3.1415927410125732421875 - res;
    }
    return _3333;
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
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread const half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    half EPSILON = half(5.9604644775390625e-08);
    half3 area_width = half3(float3(area_lights.data[idx].area_width));
    half3 area_height = half3(float3(area_lights.data[idx].area_height));
    bool _6749 = dot(area_width, area_width) < EPSILON;
    bool _6758;
    if (!_6749)
    {
        _6758 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _6758 = _6749;
    }
    if (_6758)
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
    bool _6863 = light_attenuation_raw > half(6.103515625e-05);
    bool _6870;
    if (_6863)
    {
        _6870 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6870 = _6863;
    }
    if (_6870)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _6881 = base_uv_rect;
        float2 _6883 = _6881.xy + texel_size;
        base_uv_rect.x = _6883.x;
        base_uv_rect.y = _6883.y;
        float4 _6890 = base_uv_rect;
        float2 _6892 = _6890.zw - (texel_size * 2.0);
        base_uv_rect.z = _6892.x;
        base_uv_rect.w = _6892.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _6945 = sc_use_light_soft_shadows(draw_call);
        bool _6952;
        if (_6945)
        {
            _6952 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6952 = _6945;
        }
        if (_6952)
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
                float _7068 = pos.z;
                float3 _7069 = pos;
                float2 _7072 = _7069.xy / float2(_7068);
                pos.x = _7072.x;
                pos.y = _7072.y;
                float3 _7077 = pos;
                float2 _7081 = (_7077.xy * 0.5) + float2(0.5);
                pos.x = _7081.x;
                pos.y = _7081.y;
                float3 _7088 = pos;
                float2 _7093 = uv_rect.xy + (_7088.xy * uv_rect.zw);
                pos.x = _7093.x;
                pos.y = _7093.y;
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
                    float _7188 = pos_1.z;
                    float3 _7189 = pos_1;
                    float2 _7192 = _7189.xy / float2(_7188);
                    pos_1.x = _7192.x;
                    pos_1.y = _7192.y;
                    float3 _7197 = pos_1;
                    float2 _7201 = (_7197.xy * 0.5) + float2(0.5);
                    pos_1.x = _7201.x;
                    pos_1.y = _7201.y;
                    float3 _7208 = pos_1;
                    float2 _7213 = uv_rect_1.xy + (_7208.xy * uv_rect_1.zw);
                    pos_1.x = _7213.x;
                    pos_1.y = _7213.y;
                    float4 _7226 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _7229 = _7226;
                    _7229.z = _7226.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _7229.xy / _7229.z, _7226.z / _7229.z));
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
    float3 cc_specular_tex_color = float3(1.0);
    float cc_specular_ltc = 0.0;
    float3 param_27 = float3(vertex_normal);
    float3 param_28 = float3(eye_vec);
    float param_29 = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, float(clearcoat_roughness)));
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
    half Fr = ((half(0.03997802734375) * max(half(cc_fresnel.x), half(0.0))) + (half(0.9599609375) * max(half(cc_fresnel.y), half(0.0)))) * clearcoat;
    cc_attenuation = half(1.0) - Fr;
    specular_light += (((((half3(cc_specular_tex_color) * half(cc_specular_ltc)) * Fr) * color) * light_attenuation_ltc) * specular_amount);
    if (metallic < half(1.0))
    {
        diffuse_light += ((((half3(ltc_diffuse_tex_color) * half(ltc_diffuse)) * color) * light_attenuation_ltc) * cc_attenuation);
    }
    half3 spec = ((half3(ltc_specular_tex_color) * half(ltc_specular)) * color) * fresnel_color;
    specular_light += (((spec * specular_amount) * light_attenuation_ltc) * cc_attenuation);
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
        bool _9107;
        if ((record_fade & 128u) != 0u)
        {
            _9107 = threshold >= share;
        }
        else
        {
            _9107 = threshold < share;
        }
        if (_9107)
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
    bool _9351;
    if (true)
    {
        _9351 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _9351 = true;
    }
    bool _9373;
    if (_9351)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _9373 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _9373 = _9351;
    }
    if (_9373)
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
    normal_map_highp = spvDescriptorSet3.m_texture_normal.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).xyz;
    normal_map_depth_highp = (*spvDescriptorSet3.material).m_normal_scale;
    float3 param_4 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float param_5 = m_weather_rain_sample(param_4, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_rain_map).w;
    float param_6 = 0.300000011920928955078125;
    float param_7 = metallic_highp;
    float3 param_8 = albedo_highp;
    float param_9 = roughness_highp;
    float param_10 = specular_highp;
    float _9456 = m_weather_glaze_apply(param_5, param_6, param_7, param_8, param_9, param_10);
    albedo_highp = param_8;
    roughness_highp = param_9;
    specular_highp = param_10;
    float m_glaze_fill = _9456;
    normal_map_depth_highp *= (1.0 - m_glaze_fill);
    float3 m_snow_n_geo = fast::normalize((inv_view_matrix * float4(normal_highp, 0.0)).xyz);
    float3 m_snow_n = m_snow_n_geo;
    float3 m_snow_nm = float3((normal_map_highp.xy * 2.0) - float2(1.0), 0.0);
    m_snow_nm.z = sqrt(fast::max(0.0, 1.0 - dot(m_snow_nm.xy, m_snow_nm.xy)));
    m_snow_n = fast::normalize((inv_view_matrix * float4(fast::normalize(mix(normal_highp, ((tangent_highp * m_snow_nm.x) + (binormal_highp * m_snow_nm.y)) + (normal_highp * m_snow_nm.z), float3(normal_map_depth_highp))), 0.0)).xyz);
    float4 m_snow_s = float4((*spvDescriptorSet3.material).m_snow_amount, 0.85000002384185791015625, 0.0, 1.0);
    float3 param_11 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    m_snow_s = m_snow_cover_at(param_11, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
    m_snow_s.x *= (*spvDescriptorSet3.material).m_snow_amount;
    float param_12 = m_snow_s.x;
    float param_13 = (*spvDescriptorSet3.material).m_snow_max_slope;
    float3 param_14 = m_snow_n_geo;
    float3 param_15 = m_snow_n;
    float m_snow = m_snow_cover_weight(param_12, param_13, param_14, param_15);
    float m_snow_wet = m_snow_s.z;
    float m_snow_specular = specular_highp;
    float param_16 = m_snow;
    float param_17 = m_snow_s.y;
    float param_18 = m_snow_wet;
    float3 param_19 = albedo_highp;
    float param_20 = roughness_highp;
    float param_21 = metallic_highp;
    float param_22 = m_snow_specular;
    m_snow_cover_apply(param_16, param_17, param_18, param_19, param_20, param_21, param_22);
    albedo_highp = param_19;
    roughness_highp = param_20;
    metallic_highp = param_21;
    m_snow_specular = param_22;
    specular_highp = m_snow_specular;
    normal_map_highp = mix(normal_map_highp, float3(0.5, 0.5, 1.0), float3(m_snow));
    float m_snow_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
    float _9596;
    if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
    {
        _9596 = m_snow_pix;
    }
    else
    {
        _9596 = length(vertex0) * m_snow_pix;
    }
    float m_snow_fp = _9596;
    float3 param_23 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float3 param_24 = m_snow_n_geo;
    float param_25 = m_snow_fp;
    float param_26 = m_snow;
    float param_27 = m_snow_wet;
    float4x4 param_28 = read_view_matrix;
    float3 param_29 = tangent_highp;
    float3 param_30 = binormal_highp;
    float3 param_31 = normal_highp;
    float3 param_32 = normal_map_highp;
    float param_33 = normal_map_depth_highp;
    float param_34 = clearcoat_highp;
    float param_35 = clearcoat_roughness_highp;
    float param_36 = roughness_highp;
    float3 param_37 = specular_normal;
    m_snow_glint_apply_specular(param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, param_34, param_35, param_36, param_37, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
    normal_highp = param_31;
    normal_map_highp = param_32;
    normal_map_depth_highp = param_33;
    clearcoat_highp = param_34;
    clearcoat_roughness_highp = param_35;
    roughness_highp = param_36;
    specular_normal = param_37;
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
    half3 normal_map = half3(normal_map_highp);
    half3 geo_normal = normalize(normal);
    half3 _9737 = normal_map;
    half2 _9741 = (_9737.xy * half(2.0)) - half2(half(1.0));
    normal_map.x = _9741.x;
    normal_map.y = _9741.y;
    normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(normal_map.xy, normal_map.xy)));
    normal = normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), half3(normal_map_depth)));
    bool _9775 = !sc_disable_fog(draw_call);
    bool _9782;
    if (_9775)
    {
        _9782 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _9782 = _9775;
    }
    if (_9782)
    {
        float3 param_38 = vertex0;
        fog = fog_process(param_38, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog(draw_call))
    {
        float2 fog_uv = screen_uv;
        float2 param_39 = fog_uv;
        float param_40 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_39, param_40, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(float3(fog.xyz) * float(fog.w), 1.0 - float(fog.w));
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _9838 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _9838.x;
            res.y = _9838.y;
            res.z = _9838.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _9859 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _9859.x;
            res.y = _9859.y;
            res.z = _9859.z;
        }
        float opacity = 1.0 - res.w;
        float3 _9872;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _9872 = res.xyz / float3(opacity);
        }
        else
        {
            _9872 = float3(0.0);
        }
        fog = half4(half3(_9872), half(opacity));
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_41 = 8u;
    uint decal_count = sc_decals(param_41, draw_call);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _9916;
    float _9973;
    float _9987;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _9916 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _9916 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _9916;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _9958 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _9965;
        if (!_9958)
        {
            _9965 = any(uv_local > float3(1.0));
        }
        else
        {
            _9965 = _9958;
        }
        if (_9965)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _9973 = uv_local.y;
        }
        else
        {
            _9973 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _9987 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _9987 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _9973, _9987);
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
                float3 _10180 = decal_normal;
                float2 _10186 = (_10180.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _10186.x;
                decal_normal.y = _10186.y;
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
    float3 param_42 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
    float3 param_43 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
    float sky_light_clouds = cloud_sky_light(param_42, param_43, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture);
    if (sc_scene_use_reflection_cubemap(draw_call))
    {
        half3 ref_vec = reflect(-view, indirect_normal);
        ref_vec = mix(ref_vec, indirect_normal, half3(roughness * roughness));
        half horizon = min(half(1.0) + dot(ref_vec, indirect_normal), half(1.0));
        ref_vec = half3((*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(ref_vec));
        float lod = float(sqrt(roughness)) * 7.0;
        float3 param_44 = float3(ref_vec);
        float2 param_45 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_44, param_45);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = half3(fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
        indirect_specular_light *= (horizon * horizon);
    }
    half3 cc_specular_light = half3(half(0.0));
    half3 cc_ref_vec = half3(half(0.0));
    if (sc_scene_use_reflection_cubemap(draw_call))
    {
        cc_ref_vec = reflect(-view, geo_normal);
        cc_ref_vec = mix(cc_ref_vec, geo_normal, half3(mix(half(0.00099945068359375), half(0.0999755859375), clearcoat_roughness)));
        half3 cc_radiance_ref_vec = half3((*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(cc_ref_vec));
        float roughness_lod = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, float(clearcoat_roughness))) * 7.0;
        float3 param_46 = float3(cc_radiance_ref_vec);
        float2 param_47 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv_1 = vec3_to_oct_with_border(param_46, param_47);
        float3 clearcoat_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv_1, level(roughness_lod)).xyz;
        cc_specular_light += half3(fast::min(clearcoat_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
    }
    if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 128u) != 0u)
    {
        uint index = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset;
        half4x4 _10627 = half4x4(half4(inv_view_matrix[0]), half4(inv_view_matrix[1]), half4(inv_view_matrix[2]), half4(inv_view_matrix[3]));
        half3 wnormal = half3x3(_10627[0].xyz, _10627[1].xyz, _10627[2].xyz) * indirect_normal;
        half norm = half((*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization);
        ambient_light += ((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[0].xyz) * half(0.8857421875)) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[1].xyz) * half(1.0224609375)) * wnormal.y) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[2].xyz) * half(1.0224609375)) * wnormal.z) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[3].xyz) * half(1.0224609375)) * wnormal.x) * norm);
        ambient_light += ((((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[4].xyz) * half(0.85791015625)) * wnormal.x) * wnormal.y) * norm);
        ambient_light += ((((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[5].xyz) * half(0.85791015625)) * wnormal.y) * wnormal.z) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[6].xyz) * half(0.2476806640625)) * (((half(3.0) * wnormal.z) * wnormal.z) - half(1.0))) * norm);
        ambient_light += ((((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[7].xyz) * half(0.85791015625)) * wnormal.x) * wnormal.z) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[8].xyz) * half(0.428955078125)) * ((wnormal.x * wnormal.x) - (wnormal.y * wnormal.y))) * norm);
    }
    else
    {
        if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u)
        {
            bool uses_sh = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 512u) != 0u;
            uint ofs = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset & 65535u;
            uint slice = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset >> uint(16);
            float2 _10834 = (uv2 * (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.zw) + (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.xy;
            float3 uvw;
            uvw.x = _10834.x;
            uvw.y = _10834.y;
            uvw.z = float(slice);
            if (uses_sh)
            {
                uvw.z *= 4.0;
                half3 lm_light_l0;
                half3 lm_light_l1n1;
                half3 lm_light_l1_0;
                half3 lm_light_l1p1;
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_48 = uvw + float3(0.0);
                    float2 param_49 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10871 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_48, param_49, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l0 = half3(_10871.xyz);
                    float3 param_50 = uvw + float3(0.0, 0.0, 1.0);
                    float2 param_51 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10884 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_50, param_51, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1n1 = half3((_10884.xyz - float3(0.5)) * 2.0);
                    float3 param_52 = uvw + float3(0.0, 0.0, 2.0);
                    float2 param_53 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10900 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_52, param_53, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1_0 = half3((_10900.xyz - float3(0.5)) * 2.0);
                    float3 param_54 = uvw + float3(0.0, 0.0, 3.0);
                    float2 param_55 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _10916 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_54, param_55, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1p1 = half3((_10916.xyz - float3(0.5)) * 2.0);
                }
                else
                {
                    float3 _10928 = uvw + float3(0.0);
                    lm_light_l0 = half3(spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10928.xy, uint(rint(_10928.z)), level(0.0)).xyz);
                    float3 _10938 = uvw + float3(0.0, 0.0, 1.0);
                    lm_light_l1n1 = half3((spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10938.xy, uint(rint(_10938.z)), level(0.0)).xyz - float3(0.5)) * 2.0);
                    float3 _10950 = uvw + float3(0.0, 0.0, 2.0);
                    lm_light_l1_0 = half3((spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10950.xy, uint(rint(_10950.z)), level(0.0)).xyz - float3(0.5)) * 2.0);
                    float3 _10962 = uvw + float3(0.0, 0.0, 3.0);
                    lm_light_l1p1 = half3((spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _10962.xy, uint(rint(_10962.z)), level(0.0)).xyz - float3(0.5)) * 2.0);
                }
                half3 n = half3(fast::normalize((*spvDescriptorSet0.lightmaps).data[ofs].normal_xform * float3(indirect_normal)));
                half exposure_normalization = half((*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                ambient_light += (lm_light_l0 * exposure_normalization);
                ambient_light += ((((lm_light_l1n1 * n.y) * lm_light_l0) * exposure_normalization) * half(4.0));
                ambient_light += ((((lm_light_l1_0 * n.z) * lm_light_l0) * exposure_normalization) * half(4.0));
                ambient_light += ((((lm_light_l1p1 * n.x) * lm_light_l0) * exposure_normalization) * half(4.0));
            }
            else
            {
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_56 = uvw;
                    float2 param_57 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _11034 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_56, param_57, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    ambient_light += half3(_11034.xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
                else
                {
                    ambient_light += half3(spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw.xy, uint(rint(uvw.z)), level(0.0)).xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
            }
        }
    }
    if (sc_use_ssao(draw_call))
    {
        float2 param_58 = screen_uv;
        half ssao = half(spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_58, (*spvDescriptorSet1.scene_data_block))).x);
        ao = min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, max(ao_light_affect, half((*spvDescriptorSet1.scene_data_block).data.ssao_light_affect)), half((*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect));
    }
    uint param_59 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_59, draw_call);
    if (reflection_probe_count > 0u)
    {
        half4 reflection_accum = half4(half(0.0));
        half4 ambient_accum = half4(half(0.0));
        half4 cc_reflection_accum = half4(half(0.0));
        half3 bent_normal = normal;
        half3 ref_vec_1 = normalize(reflect(-view, bent_normal));
        ref_vec_1 = mix(ref_vec_1, bent_normal, half3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _11135;
        for (uint i_1 = 0u; i_1 < reflection_probe_count; i_1++)
        {
            if (i_1 > 3u)
            {
                _11135 = (reflection_indices.y >> ((i_1 - 4u) * 8u)) & 255u;
            }
            else
            {
                _11135 = (reflection_indices.x >> (i_1 * 8u)) & 255u;
            }
            uint reflection_index = _11135;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _11160 = reflection_accum.w >= half(1.0);
            bool _11166;
            if (_11160)
            {
                _11166 = cc_reflection_accum.w >= half(1.0);
            }
            else
            {
                _11166 = _11160;
            }
            bool _11172;
            if (_11166)
            {
                _11172 = ambient_accum.w >= half(1.0);
            }
            else
            {
                _11172 = _11166;
            }
            if (_11172)
            {
                break;
            }
            uint param_60 = reflection_index;
            float3 param_61 = vertex0;
            half3 param_62 = ref_vec_1;
            half3 param_63 = normal;
            half param_64 = roughness;
            half3 param_65 = ambient_light;
            half3 param_66 = cc_ref_vec;
            half param_67 = mix(half(0.00099945068359375), half(0.0999755859375), clearcoat_roughness);
            half4 param_68 = cc_reflection_accum;
            half4 param_69 = ambient_accum;
            half4 param_70 = reflection_accum;
            reflection_process(param_60, param_61, param_62, param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            cc_reflection_accum = param_68;
            ambient_accum = param_69;
            reflection_accum = param_70;
        }
        if (ambient_accum.w < half(1.0))
        {
            half _11212 = ambient_accum.w;
            half4 _11215 = ambient_accum;
            half3 _11217 = (ambient_light * (half(1.0) - _11212)) + _11215.xyz;
            ambient_accum.x = _11217.x;
            ambient_accum.y = _11217.y;
            ambient_accum.z = _11217.z;
        }
        if (reflection_accum.w < half(1.0))
        {
            half _11231 = reflection_accum.w;
            half4 _11234 = reflection_accum;
            half3 _11236 = (indirect_specular_light * (half(1.0) - _11231)) + _11234.xyz;
            reflection_accum.x = _11236.x;
            reflection_accum.y = _11236.y;
            reflection_accum.z = _11236.z;
        }
        if (cc_reflection_accum.w < half(1.0))
        {
            half4 _11253 = cc_reflection_accum;
            half3 _11255 = (cc_specular_light * (half(1.0) - reflection_accum.w)) + _11253.xyz;
            cc_reflection_accum.x = _11255.x;
            cc_reflection_accum.y = _11255.y;
            cc_reflection_accum.z = _11255.z;
        }
        if (reflection_accum.w > half(0.0))
        {
            indirect_specular_light = reflection_accum.xyz;
        }
        if (cc_reflection_accum.w > half(0.0))
        {
            cc_specular_light = cc_reflection_accum.xyz;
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
    half param_71 = metallic;
    half param_72 = specular;
    half3 param_73 = albedo;
    half3 f0 = F0(param_71, param_72, param_73);
    half3 param_74 = f0;
    f0 = mix(f0, f0_Clear_Coat_To_Surface(param_74), half3(clearcoat));
    half4 r = (half4(half(-1.0), half(-0.027496337890625), half(-0.57177734375), half(0.0219879150390625)) * roughness) + half4(half(1.0), half(0.04248046875), half(1.0390625), half(-0.03997802734375));
    half ndotv = clamp(dot(normal, view), half(0.0), half(1.0));
    half a004 = (min(r.x * r.x, exp2(half(-9.2734375) * ndotv)) * r.x) + r.y;
    half2 env = (half2(half(-1.0390625), half(1.0390625)) * a004) + r.zw;
    energy_compensation = half3(half(1.0)) + (f0 * ((half(1.0) / (env.x + env.y)) - half(1.0)));
    indirect_specular_light *= (energy_compensation * ((f0 * env.x) + half3(env.y * clamp(half(50.0) * f0.y, metallic, half(1.0)))));
    half geo_NdotV = max(dot(geo_normal, view), half(9.9956989288330078125e-05));
    half param_75 = geo_NdotV;
    half NdotV5 = SchlickFresnel(param_75);
    half F = mix(half(0.03997802734375), half(1.0), NdotV5) * clearcoat;
    half cc_attenuation = half(1.0) - F;
    ambient_light *= cc_attenuation;
    indirect_specular_light *= cc_attenuation;
    indirect_specular_light += (cc_specular_light * F);
    uint param_76 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_76, draw_call);
    if (directional_lights_count > 0u)
    {
        half shadowmask = half(1.0);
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
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_77 = uvw_1;
                    float2 param_78 = (*spvDescriptorSet0.lightmaps).data[ofs_1].light_texture_size;
                    float4 _11506 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[8u + ofs_1], param_77, param_78, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    shadowmask = half(_11506.x);
                }
                else
                {
                    shadowmask = half(spvDescriptorSet1.lightmap_textures[8u + ofs_1].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw_1.xy, uint(rint(uvw_1.z)), level(0.0)).x);
                }
            }
        }
        spvUnsafeArray<half, 8> shadows;
        if (shadowmask_mode != 3u)
        {
            float4 pssm_coord;
            float blur_factor;
            half pssm_blend;
            float blur_factor2;
            for (uint i_2 = 0u; i_2 < directional_lights_count; i_2++)
            {
                if (!(((*spvDescriptorSet0.directional_lights).data[i_2].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
                {
                    continue;
                }
                bool _11549 = (*spvDescriptorSet0.directional_lights).data[i_2].bake_mode == 1u;
                bool _11558;
                if (_11549)
                {
                    _11558 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
                }
                else
                {
                    _11558 = _11549;
                }
                if (_11558)
                {
                    continue;
                }
                half shadow = half(1.0);
                if ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_opacity > 0.001000000047497451305389404296875)
                {
                    float depth_z = -vertex0.z;
                    half3 light_dir = half3(float3((*spvDescriptorSet0.directional_lights).data[i_2].direction));
                    half3 base_normal_bias = geo_normal * (half(1.0) - max(half(0.0), dot(light_dir, -geo_normal)));
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                    {
                        float4 v = float4(vertex0, 1.0);
                        half3 normal_bias = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.x);
                        normal_bias -= (light_dir * dot(light_dir, normal_bias));
                        normal_bias += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.x + directional_shadow_offset));
                        float4 _11626 = v;
                        float3 _11628 = _11626.xyz + float3(normal_bias);
                        v.x = _11628.x;
                        v.y = _11628.y;
                        v.z = _11628.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix1 * v;
                        blur_factor = 1.0;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                        {
                            float4 v_1 = float4(vertex0, 1.0);
                            half3 normal_bias_1 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y);
                            normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                            normal_bias_1 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _11682 = v_1;
                            float3 _11684 = _11682.xyz + float3(normal_bias_1);
                            v_1.x = _11684.x;
                            v_1.y = _11684.y;
                            v_1.z = _11684.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_1;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                            {
                                float4 v_2 = float4(vertex0, 1.0);
                                half3 normal_bias_2 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z);
                                normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                                normal_bias_2 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _11743 = v_2;
                                float3 _11745 = _11743.xyz + float3(normal_bias_2);
                                v_2.x = _11745.x;
                                v_2.y = _11745.y;
                                v_2.z = _11745.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_2;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                float4 v_3 = float4(vertex0, 1.0);
                                half3 normal_bias_3 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w);
                                normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                                normal_bias_3 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                float4 _11797 = v_3;
                                float3 _11799 = _11797.xyz + float3(normal_bias_3);
                                v_3.x = _11799.x;
                                v_3.y = _11799.y;
                                v_3.z = _11799.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_3;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    uint param_79 = i_2;
                    bool blend_split = sc_directional_light_blend_split(param_79, draw_call);
                    float blend_split_weight = float(blend_split);
                    float2 param_80 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                    float4 param_81 = pssm_coord;
                    float param_82 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_80, param_81, param_82, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    if (blend_split)
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                        {
                            float4 v_4 = float4(vertex0, 1.0);
                            half3 normal_bias_4 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y);
                            normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                            normal_bias_4 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _11894 = v_4;
                            float3 _11896 = _11894.xyz + float3(normal_bias_4);
                            v_4.x = _11896.x;
                            v_4.y = _11896.y;
                            v_4.z = _11896.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_4;
                            pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x, depth_z));
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                            {
                                float4 v_5 = float4(vertex0, 1.0);
                                half3 normal_bias_5 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z);
                                normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                                normal_bias_5 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _11971 = v_5;
                                float3 _11973 = _11971.xyz + float3(normal_bias_5);
                                v_5.x = _11973.x;
                                v_5.y = _11973.y;
                                v_5.z = _11973.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_5;
                                pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y, depth_z));
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                                {
                                    float4 v_6 = float4(vertex0, 1.0);
                                    half3 normal_bias_6 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w);
                                    normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                    normal_bias_6 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                    float4 _12046 = v_6;
                                    float3 _12048 = _12046.xyz + float3(normal_bias_6);
                                    v_6.x = _12048.x;
                                    v_6.y = _12048.y;
                                    v_6.z = _12048.z;
                                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_6;
                                    pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z, depth_z));
                                    blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                                }
                                else
                                {
                                    pssm_blend = half(0.0);
                                    blur_factor2 = 1.0;
                                }
                            }
                        }
                        pssm_coord /= float4(pssm_coord.w);
                        float2 param_83 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                        float4 param_84 = pssm_coord;
                        float param_85 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                        half shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_83, param_84, param_85, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                        shadow = mix(shadow, shadow2, pssm_blend);
                    }
                    if (shadowmask_mode == 1u)
                    {
                        shadow = mix(shadow, shadowmask, half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z)));
                    }
                    else
                    {
                        if (shadowmask_mode == 2u)
                        {
                            shadow = shadowmask * mix(shadow, half(1.0), half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z)));
                        }
                        else
                        {
                            shadow = mix(shadow, half(1.0), half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z)));
                        }
                    }
                }
                if (i_2 == 0u)
                {
                    shadow *= half(sun_shadow);
                    if (sc_use_screen_space_shadows(draw_call))
                    {
                        half contact_shadow = half(spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x);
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
        uint param_86 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_86, draw_call);
        float _12257;
        for (uint i_3 = 0u; i_3 < directional_lights_count_1; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _12229 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _12238;
            if (_12229)
            {
                _12238 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _12238 = _12229;
            }
            if (_12238)
            {
                continue;
            }
            half shadow_1 = half(1.0);
            shadow_1 = mix(half(1.0), shadows[i_3], half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity));
            half param_87 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows(draw_call))
            {
                _12257 = (*spvDescriptorSet0.directional_lights).data[i_3].size;
            }
            else
            {
                _12257 = 0.0;
            }
            float size_A = _12257;
            uint param_88 = i_3;
            float3 param_89 = vertex0;
            uint param_90 = i_3;
            float3 param_91 = vertex0;
            uint param_92 = i_3;
            float3 param_93 = vertex0;
            half3 param_94 = normal;
            half3 param_95 = half3(float3((*spvDescriptorSet0.directional_lights).data[i_3].direction));
            half3 param_96 = view;
            half param_97 = min(half(size_A), half(65504.0));
            half3 param_98 = half3((((float3((*spvDescriptorSet0.directional_lights).data[i_3].color) * (*spvDescriptorSet0.directional_lights).data[i_3].energy) * tint) * directional_cloud_projector(param_88, param_89, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_90, param_91, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_92, param_93, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b)));
            bool param_99 = true;
            half param_100 = shadow_1;
            half3 param_101 = f0;
            half param_102 = roughness;
            half param_103 = metallic;
            half param_104 = half((*spvDescriptorSet0.directional_lights).data[i_3].specular);
            half3 param_105 = albedo;
            half param_106 = alpha;
            float2 param_107 = screen_uv;
            half3 param_108 = energy_compensation;
            half param_109 = clearcoat;
            half param_110 = clearcoat_roughness;
            half3 param_111 = geo_normal;
            half3 param_112 = diffuse_light;
            half3 param_113 = direct_specular_light;
            light_compute(param_94, param_95, param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113);
            alpha = param_106;
            diffuse_light = param_112;
            direct_specular_light = param_113;
        }
    }
    uint param_114 = 8u;
    uint omni_light_count = sc_omni_lights(param_114, draw_call);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _12365;
    for (uint i_4 = 0u; i_4 < omni_light_count; i_4++)
    {
        if (i_4 > 3u)
        {
            _12365 = (omni_indices.y >> ((i_4 - 4u) * 8u)) & 255u;
        }
        else
        {
            _12365 = (omni_indices.x >> (i_4 * 8u)) & 255u;
        }
        uint light_index = _12365;
        if ((i_4 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_115 = light_index;
        float3 param_116 = vertex0;
        half3 param_117 = view;
        half3 param_118 = normal;
        float3 param_119 = vertex_ddx;
        float3 param_120 = vertex_ddy;
        half3 param_121 = f0;
        half param_122 = roughness;
        half param_123 = metallic;
        float param_124 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_125 = albedo;
        half param_126 = alpha;
        float2 param_127 = screen_uv;
        half3 param_128 = energy_compensation;
        half param_129 = clearcoat;
        half param_130 = clearcoat_roughness;
        half3 param_131 = geo_normal;
        half3 param_132 = diffuse_light;
        half3 param_133 = direct_specular_light;
        light_process_omni(param_115, param_116, param_117, param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, positional_shadow_offset, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_126;
        diffuse_light = param_132;
        direct_specular_light = param_133;
    }
    uint param_134 = 8u;
    uint spot_light_count = sc_spot_lights(param_134, draw_call);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _12456;
    for (uint i_5 = 0u; i_5 < spot_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _12456 = (spot_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _12456 = (spot_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index_1 = _12456;
        if ((i_5 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_135 = light_index_1;
        float3 param_136 = vertex0;
        half3 param_137 = view;
        half3 param_138 = normal;
        float3 param_139 = vertex_ddx;
        float3 param_140 = vertex_ddy;
        half3 param_141 = f0;
        half param_142 = roughness;
        half param_143 = metallic;
        float param_144 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_145 = albedo;
        half param_146 = alpha;
        float2 param_147 = screen_uv;
        half3 param_148 = energy_compensation;
        half param_149 = clearcoat;
        half param_150 = clearcoat_roughness;
        half3 param_151 = geo_normal;
        half3 param_152 = diffuse_light;
        half3 param_153 = direct_specular_light;
        light_process_spot(param_135, param_136, param_137, param_138, param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, param_149, param_150, param_151, param_152, param_153, positional_shadow_offset, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_146;
        diffuse_light = param_152;
        direct_specular_light = param_153;
    }
    uint param_154 = 8u;
    uint area_light_count = sc_area_lights(param_154, draw_call);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _12547;
    for (uint i_6 = 0u; i_6 < area_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _12547 = (area_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _12547 = (area_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_2 = _12547;
        if ((i_6 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_155 = light_index_2;
        float3 param_156 = vertex0;
        half3 param_157 = view;
        half3 param_158 = normal;
        float3 param_159 = vertex_ddx;
        float3 param_160 = vertex_ddy;
        half3 param_161 = f0;
        half param_162 = roughness;
        half param_163 = metallic;
        float param_164 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_165 = albedo;
        half param_166 = alpha;
        float2 param_167 = screen_uv;
        half3 param_168 = energy_compensation;
        half param_169 = clearcoat;
        half param_170 = clearcoat_roughness;
        half3 param_171 = geo_normal;
        half3 param_172 = diffuse_light;
        half3 param_173 = direct_specular_light;
        light_process_area(param_155, param_156, param_157, param_158, param_159, param_160, param_161, param_162, param_163, param_164, param_165, param_166, param_167, param_168, param_169, param_170, param_171, param_172, param_173, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_166;
        diffuse_light = param_172;
        direct_specular_light = param_173;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (half(1.0) - metallic);
    ambient_light *= (half(1.0) - metallic);
    half4 out_color = half4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    half4 _12650 = out_color;
    half3 _12657 = mix(_12650.xyz, fog.xyz, half3(fog.w));
    out_color.x = _12657.x;
    out_color.y = _12657.y;
    out_color.z = _12657.z;
    half4 _12664 = out_color;
    half3 _12668 = _12664.xyz / half3(sc_luminance_multiplier(draw_call));
    out_color.x = _12668.x;
    out_color.y = _12668.y;
    out_color.z = _12668.z;
    out.frag_color = float4(out_color);
    if (sc_float_color_dither(draw_call))
    {
        float2 param_174 = gl_FragCoord.xy;
        float3 param_175 = out.frag_color.xyz;
        float3 param_176 = float_color_dither_noise(param_174);
        float3 _12690 = float_color_dither(param_175, param_176);
        out.frag_color.x = _12690.x;
        out.frag_color.y = _12690.y;
        out.frag_color.z = _12690.z;
    }
    else
    {
        if (sc_use_material_debanding(draw_call))
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _12716 = out.frag_color;
            float3 _12718 = _12716.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _12718.x;
            out.frag_color.y = _12718.y;
            out.frag_color.z = _12718.z;
        }
    }
    return out;
}

