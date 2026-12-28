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

struct MaterialUniforms
{
    float m_rayleigh;
    float4 m_rayleigh_color;
    float m_mie;
    float m_mie_eccentricity;
    float4 m_mie_color;
    float m_turbidity;
    float m_sun_disk_scale;
    float4 m_ground_color;
    float m_exposure;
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
    texture2d<float> m_night_sky [[id(1)]];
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
    float3 _81 = v;
    float3 _86 = v;
    float2 _88 = _86.xy + ((-sign(_81.xy)) * t);
    v.x = _88.x;
    v.y = _88.y;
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
    float _287;
    if (abs(y) > abs(x))
    {
        _287 = 1.57079637050628662109375 - poly;
    }
    else
    {
        _287 = poly;
    }
    float r = _287;
    float _297;
    if (x < 0.0)
    {
        _297 = 3.1415927410125732421875 - r;
    }
    else
    {
        _297 = r;
    }
    r = _297;
    float _307;
    if (y < 0.0)
    {
        _307 = -r;
    }
    else
    {
        _307 = r;
    }
    r = _307;
    return r;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _240;
    if (p_x >= 0.0)
    {
        _240 = res;
    }
    else
    {
        _240 = 3.1415927410125732421875 - res;
    }
    return _240;
}

static inline __attribute__((always_inline))
float m_henyey_greenstein(thread const float& m_cos_theta, thread const float& m_g)
{
    return (0.079577468335628509521484375 * (1.0 - (m_g * m_g))) / powr((1.0 + (m_g * m_g)) - ((2.0 * m_g) * m_cos_theta), 1.5);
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
    float4 _331 = frag_color;
    float3 _342 = _331.xyz * params.brightness_multiplier;
    frag_color.x = _342.x;
    frag_color.y = _342.y;
    frag_color.z = _342.z;
    float4 _349 = frag_color;
    float3 _354 = _349.xyz * params.luminance_multiplier;
    frag_color.x = _354.x;
    frag_color.y = _354.y;
    frag_color.z = _354.z;
    if (false)
    {
        frag_color.w = 0.0;
    }
    float2 param = gl_FragCoord.xy;
    float4 _374 = frag_color;
    float3 _376 = _374.xyz + (interleaved_gradient_noise(param) * params.luminance_multiplier);
    frag_color.x = _376.x;
    frag_color.y = _376.y;
    frag_color.z = _376.z;
    if (params.float_color_dither != 0u)
    {
        float2 param_1 = gl_FragCoord.xy;
        float3 param_2 = frag_color.xyz;
        float3 param_3 = float_color_dither_noise(param_1);
        float3 _398 = float_color_dither(param_2, param_3);
        frag_color.x = _398.x;
        frag_color.y = _398.y;
        frag_color.z = _398.z;
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 uv = (in.uv_interp * 0.5) + float2(0.5);
    float2 param = uv;
    float param_1 = params.border_size.y;
    float3 _419 = oct_to_vec3_with_border(param, param_1);
    float3 cube_normal = _419;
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
    float _459;
    if (params.brightness_multiplier > 0.0)
    {
        _459 = 1.0 / params.brightness_multiplier;
    }
    else
    {
        _459 = 0.0;
    }
    float inv_brightness = _459;
    float4 _472 = half_res_color;
    float3 _474 = _472.xyz * (inv_brightness / params.res_luminance_multiplier);
    half_res_color.x = _474.x;
    half_res_color.y = _474.y;
    half_res_color.z = _474.z;
    float4 _485 = quarter_res_color;
    float3 _487 = _485.xyz * (inv_brightness / params.res_luminance_multiplier);
    quarter_res_color.x = _487.x;
    quarter_res_color.y = _487.y;
    quarter_res_color.z = _487.z;
    if ((*spvDescriptorSet0.directional_lights).data[0].enabled != 0u)
    {
        float m_zenith_angle = fast::clamp(dot(float3(0.0, 1.0, 0.0), fast::normalize((*spvDescriptorSet0.directional_lights).data[0].direction_energy.xyz)), -1.0, 1.0);
        float m_sun_energy = fast::max(0.0, 0.757000029087066650390625 * m_zenith_angle) * (*spvDescriptorSet0.directional_lights).data[0].direction_energy.w;
        float m_sun_fade = 1.0 - fast::clamp(1.0 - exp((*spvDescriptorSet0.directional_lights).data[0].direction_energy.y), 0.0, 1.0);
        float m_rayleigh_coefficient = (*spvDescriptorSet1.material).m_rayleigh - (1.0 * (1.0 - m_sun_fade));
        float3 m_rayleigh_beta = ((*spvDescriptorSet1.material).m_rayleigh_color.xyz * m_rayleigh_coefficient) * 9.9999997473787516355514526367188e-05;
        float3 m_mie_beta = ((*spvDescriptorSet1.material).m_mie_color.xyz * ((*spvDescriptorSet1.material).m_turbidity * (*spvDescriptorSet1.material).m_mie)) * 0.0004339999868534505367279052734375;
        float m_zenith = fast::max(0.0, dot(float3(0.0, 1.0, 0.0), cube_normal));
        float m_optical_mass = 1.0 / (m_zenith + (0.1500000059604644775390625 * powr(3.8849999904632568359375 + (54.5 * m_zenith), -1.2530000209808349609375)));
        float m_rayleigh_scatter = 8400.0 * m_optical_mass;
        float m_mie_scatter = 1250.0 * m_optical_mass;
        float3 m_extinction = exp(-((m_rayleigh_beta * m_rayleigh_scatter) + (m_mie_beta * m_mie_scatter)));
        float m_cos_theta = dot(cube_normal, fast::normalize((*spvDescriptorSet0.directional_lights).data[0].direction_energy.xyz));
        float m_rayleigh_phase = 0.0596831031143665313720703125 * (1.0 + powr((m_cos_theta * 0.5) + 0.5, 2.0));
        float3 m_betaRTheta = m_rayleigh_beta * m_rayleigh_phase;
        float param_5 = m_cos_theta;
        float param_6 = (*spvDescriptorSet1.material).m_mie_eccentricity;
        float m_mie_phase = m_henyey_greenstein(param_5, param_6);
        float3 m_betaMTheta = m_mie_beta * m_mie_phase;
        float3 m_Lin = powr((((m_betaRTheta + m_betaMTheta) / (m_rayleigh_beta + m_mie_beta)) * m_sun_energy) * (float3(1.0) - m_extinction), float3(1.5));
        m_Lin *= mix(float3(1.0), powr((((m_betaRTheta + m_betaMTheta) / (m_rayleigh_beta + m_mie_beta)) * m_sun_energy) * m_extinction, float3(0.5)), float3(fast::clamp(powr(1.0 - m_zenith_angle, 5.0), 0.0, 1.0)));
        m_Lin *= mix((*spvDescriptorSet1.material).m_ground_color.xyz, float3(1.0), float3(smoothstep(-0.100000001490116119384765625, 0.100000001490116119384765625, dot(float3(0.0, 1.0, 0.0), cube_normal))));
        float m_sunAngularDiameterCos = cos((*spvDescriptorSet0.directional_lights).data[0].color_size.w * (*spvDescriptorSet1.material).m_sun_disk_scale);
        float m_sunAngularDiameterCos2 = cos(((*spvDescriptorSet0.directional_lights).data[0].color_size.w * (*spvDescriptorSet1.material).m_sun_disk_scale) * 0.5);
        float m_sundisk = smoothstep(m_sunAngularDiameterCos, m_sunAngularDiameterCos2, m_cos_theta);
        float3 m_L0 = ((m_extinction * m_sun_energy) * m_sundisk) * (*spvDescriptorSet0.directional_lights).data[0].color_size.xyz;
        float3 m_color = m_Lin + m_L0;
        color = powr(m_color, float3(1.0 / (1.2000000476837158203125 + (1.2000000476837158203125 * m_sun_fade))));
        color *= (*spvDescriptorSet1.material).m_exposure;
    }
    else
    {
        color *= (*spvDescriptorSet1.material).m_exposure;
    }
    float3 param_7 = color;
    float param_8 = alpha;
    float param_9 = reprojection_depth;
    float3 param_10 = cube_normal;
    float2 param_11 = uv;
    float4 param_12 = custom_fog;
    sky_finish(param_7, param_8, param_9, param_10, param_11, param_12, out.frag_color, params, gl_FragCoord);
    return out;
}

