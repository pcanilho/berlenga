#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float3x3 orientation;
    float4 projection;
    packed_float3 position;
    float time;
    float2 border_size;
    float luminance_multiplier;
    float brightness_multiplier;
    float res_luminance_multiplier;
    uint float_color_dither;
    float2 half_res_jitter;
};

struct MaterialUniforms
{
    float4 m_sky_top_color;
    float4 m_sky_horizon_color;
    float m_inv_sky_curve;
    float4 m_ground_bottom_color;
    float4 m_ground_horizon_color;
    float m_inv_ground_curve;
    float m_sun_angle_max;
    float m_inv_sun_curve;
    float m_exposure;
    float4 m_sky_cover_modulate;
};

struct DirectionalLightData
{
    float4 direction_energy;
    float4 color_size;
    uint enabled;
    char _m0_final_padding[12];
};

struct DirectionalLights
{
    DirectionalLightData data[4];
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct SkySceneData
{
    float4x4 combined_reprojection[2];
    float4x4 view_inv_projections[2];
    float4 view_eye_offsets[2];
    uint volumetric_fog_enabled;
    float volumetric_fog_inv_length;
    float volumetric_fog_detail_spread;
    float volumetric_fog_sky_affect;
    uint fog_enabled;
    float fog_sky_affect;
    float fog_density;
    float fog_sun_scatter;
    packed_float3 fog_light_color;
    float fog_aerial_perspective;
    float z_far;
    uint directional_light_count;
    uint fog_use_legacy_blending;
    uint volumetric_fog_sampling;
    uint frame_number;
    uint reprojection_block;
    uint reprojection_period;
    uint reproject_tile;
    float4 reproject_to_prev[3];
    float4 reproject_prev_projection;
    float4 far_panorama_origin;
    float4 far_panorama_band;
    float2 hidden_mask_scale;
    uint reprojection_block_height;
    float pad_hidden_mask;
    float4 reproject_uv;
};

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> volumetric_fog_noise [[id(0)]];
    const device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(1)]];
    constant SkySceneData* sky_scene_data [[id(2)]];
    constant DirectionalLights* directional_lights [[id(3)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(4)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(5)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(6)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(7)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(8)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(9)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(10)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(11)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(12)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(13)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(14)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(15)]];
};

struct spvDescriptorSetBuffer1
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_sky_cover [[id(1)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> radiance [[id(0)]];
    texture2d<float> half_res [[id(1)]];
    texture2d<float> quarter_res [[id(2)]];
    texture2d<float> far_panorama_color [[id(3)]];
    texture2d<float> far_panorama_depth [[id(4)]];
    texture2d<float> hidden_mask [[id(5)]];
};

struct spvDescriptorSetBuffer3
{
    texture3d<float> volumetric_fog_texture [[id(0)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _77 = v;
    float3 _82 = v;
    float2 _84 = _82.xy + ((-sign(_77.xy)) * t);
    v.x = _84.x;
    v.y = _84.y;
    return fast::normalize(v);
}

static inline __attribute__((always_inline))
float3 oct_to_vec3_with_border(thread float2& uv, thread const float& border_size)
{
    uv = (uv - float2(0.5)) * (2.0 / border_size);
    float2 mask = step(float2(1.0), abs(uv));
    uv = (fast::clamp(uv, float2(-1.0), float2(1.0)) * 2.0) - uv;
    uv = mix(uv, -uv, mask.yx);
    float2 param = uv;
    return oct_to_vec3(param);
}

static inline __attribute__((always_inline))
float atan2_approx(thread const float& y, thread const float& x)
{
    float a = fast::min(abs(x), abs(y)) / fast::max(abs(x), abs(y));
    float s = a * a;
    float poly = 0.087292902171611785888671875;
    poly = (-0.3018949925899505615234375) + (poly * s);
    poly = 1.0 + (poly * s);
    poly *= a;
    float _263;
    if (abs(y) > abs(x))
    {
        _263 = 1.57079637050628662109375 - poly;
    }
    else
    {
        _263 = poly;
    }
    float r = _263;
    float _273;
    if (x < 0.0)
    {
        _273 = 3.1415927410125732421875 - r;
    }
    else
    {
        _273 = r;
    }
    r = _273;
    float _283;
    if (y < 0.0)
    {
        _283 = -r;
    }
    else
    {
        _283 = r;
    }
    r = _283;
    return r;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _216;
    if (p_x >= 0.0)
    {
        _216 = res;
    }
    else
    {
        _216 = 3.1415927410125732421875 - res;
    }
    return _216;
}

static inline __attribute__((always_inline))
float3 interleaved_gradient_noise(thread const float2& pos)
{
    float res = (fract(52.98291778564453125 * fract(dot(pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125)))) * 2.0) - 1.0;
    return float3(res, -res, res) / float3(255.0);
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
void sky_finish(thread const float3& color, thread const float& alpha, thread const float& reprojection_depth, thread const float3& cube_normal, thread const float2& uv, thread const float4& custom_fog, thread float4& frag_color, constant Params& params, thread float4& gl_FragCoord)
{
    frag_color.x = color.x;
    frag_color.y = color.y;
    frag_color.z = color.z;
    frag_color.w = alpha;
    float4 _307 = frag_color;
    float3 _318 = _307.xyz * params.brightness_multiplier;
    frag_color.x = _318.x;
    frag_color.y = _318.y;
    frag_color.z = _318.z;
    float4 _325 = frag_color;
    float3 _330 = _325.xyz * params.luminance_multiplier;
    frag_color.x = _330.x;
    frag_color.y = _330.y;
    frag_color.z = _330.z;
    if (false)
    {
        frag_color.w = 0.0;
    }
    float2 param = gl_FragCoord.xy;
    float4 _350 = frag_color;
    float3 _352 = _350.xyz + (interleaved_gradient_noise(param) * params.luminance_multiplier);
    frag_color.x = _352.x;
    frag_color.y = _352.y;
    frag_color.z = _352.z;
    if (params.float_color_dither != 0u)
    {
        float2 param_1 = gl_FragCoord.xy;
        float3 param_2 = frag_color.xyz;
        float3 param_3 = float_color_dither_noise(param_1);
        float3 _374 = float_color_dither(param_2, param_3);
        frag_color.x = _374.x;
        frag_color.y = _374.y;
        frag_color.z = _374.z;
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 uv = (in.uv_interp * 0.5) + float2(0.5);
    float2 param = uv;
    float param_1 = params.border_size.y;
    float3 _395 = oct_to_vec3_with_border(param, param_1);
    float3 cube_normal = _395;
    float param_2 = cube_normal.x;
    float param_3 = -cube_normal.z;
    float param_4 = cube_normal.y;
    float2 panorama_coords = float2(atan2_approx(param_2, param_3), acos_approx(param_4));
    if (panorama_coords.x < 0.0)
    {
        panorama_coords.x += 6.283185482025146484375;
    }
    panorama_coords /= float2(6.283185482025146484375, 3.1415927410125732421875);
    float3 color = float3(0.0);
    float alpha = 1.0;
    float reprojection_depth = 0.0;
    float4 half_res_color = float4(1.0);
    float4 quarter_res_color = float4(1.0);
    float4 custom_fog = float4(0.0);
    float _435;
    if (params.brightness_multiplier > 0.0)
    {
        _435 = 1.0 / params.brightness_multiplier;
    }
    else
    {
        _435 = 0.0;
    }
    float inv_brightness = _435;
    float4 _448 = half_res_color;
    float3 _450 = _448.xyz * (inv_brightness / params.res_luminance_multiplier);
    half_res_color.x = _450.x;
    half_res_color.y = _450.y;
    half_res_color.z = _450.z;
    float4 _461 = quarter_res_color;
    float3 _463 = _461.xyz * (inv_brightness / params.res_luminance_multiplier);
    quarter_res_color.x = _463.x;
    quarter_res_color.y = _463.y;
    quarter_res_color.z = _463.z;
    float m_v_angle = fast::clamp(cube_normal.y, -1.0, 1.0);
    float3 m_sky = mix((*spvDescriptorSet1.material).m_sky_top_color.xyz, (*spvDescriptorSet1.material).m_sky_horizon_color.xyz, float3(fast::clamp(powr(1.0 - m_v_angle, (*spvDescriptorSet1.material).m_inv_sky_curve), 0.0, 1.0)));
    if ((*spvDescriptorSet0.directional_lights).data[0].enabled != 0u)
    {
        float m_sun_angle = dot((*spvDescriptorSet0.directional_lights).data[0].direction_energy.xyz, cube_normal);
        float m_sun_size = cos((*spvDescriptorSet0.directional_lights).data[0].color_size.w);
        if (m_sun_angle > m_sun_size)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[0].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[0].direction_energy.w;
        }
        else
        {
            if (m_sun_angle > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2 = (m_sun_size - m_sun_angle) / (m_sun_size - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[0].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[0].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    if ((*spvDescriptorSet0.directional_lights).data[1].enabled != 0u)
    {
        float m_sun_angle_1 = dot((*spvDescriptorSet0.directional_lights).data[1].direction_energy.xyz, cube_normal);
        float m_sun_size_1 = cos((*spvDescriptorSet0.directional_lights).data[1].color_size.w);
        if (m_sun_angle_1 > m_sun_size_1)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[1].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[1].direction_energy.w;
        }
        else
        {
            if (m_sun_angle_1 > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2_1 = (m_sun_size_1 - m_sun_angle_1) / (m_sun_size_1 - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[1].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[1].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2_1, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    if ((*spvDescriptorSet0.directional_lights).data[2].enabled != 0u)
    {
        float m_sun_angle_2 = dot((*spvDescriptorSet0.directional_lights).data[2].direction_energy.xyz, cube_normal);
        float m_sun_size_2 = cos((*spvDescriptorSet0.directional_lights).data[2].color_size.w);
        if (m_sun_angle_2 > m_sun_size_2)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[2].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[2].direction_energy.w;
        }
        else
        {
            if (m_sun_angle_2 > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2_2 = (m_sun_size_2 - m_sun_angle_2) / (m_sun_size_2 - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[2].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[2].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2_2, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    if ((*spvDescriptorSet0.directional_lights).data[3].enabled != 0u)
    {
        float m_sun_angle_3 = dot((*spvDescriptorSet0.directional_lights).data[3].direction_energy.xyz, cube_normal);
        float m_sun_size_3 = cos((*spvDescriptorSet0.directional_lights).data[3].color_size.w);
        if (m_sun_angle_3 > m_sun_size_3)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[3].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[3].direction_energy.w;
        }
        else
        {
            if (m_sun_angle_3 > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2_3 = (m_sun_size_3 - m_sun_angle_3) / (m_sun_size_3 - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[3].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[3].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2_3, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    float3 m_ground = mix((*spvDescriptorSet1.material).m_ground_bottom_color.xyz, (*spvDescriptorSet1.material).m_ground_horizon_color.xyz, float3(fast::clamp(powr(1.0 + m_v_angle, (*spvDescriptorSet1.material).m_inv_ground_curve), 0.0, 1.0)));
    color = mix(m_ground, m_sky, float3(step(0.0, cube_normal.y))) * (*spvDescriptorSet1.material).m_exposure;
    float3 param_5 = color;
    float param_6 = alpha;
    float param_7 = reprojection_depth;
    float3 param_8 = cube_normal;
    float2 param_9 = uv;
    float4 param_10 = custom_fog;
    sky_finish(param_5, param_6, param_7, param_8, param_9, param_10, out.frag_color, params, gl_FragCoord);
    return out;
}

