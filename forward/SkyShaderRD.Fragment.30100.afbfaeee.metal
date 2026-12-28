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
    float4 m_clear_color;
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
    float3 _74 = v;
    float3 _79 = v;
    float2 _81 = _79.xy + ((-sign(_74.xy)) * t);
    v.x = _81.x;
    v.y = _81.y;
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
    float _238;
    if (abs(y) > abs(x))
    {
        _238 = 1.57079637050628662109375 - poly;
    }
    else
    {
        _238 = poly;
    }
    float r = _238;
    float _248;
    if (x < 0.0)
    {
        _248 = 3.1415927410125732421875 - r;
    }
    else
    {
        _248 = r;
    }
    r = _248;
    float _258;
    if (y < 0.0)
    {
        _258 = -r;
    }
    else
    {
        _258 = r;
    }
    r = _258;
    return r;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _191;
    if (p_x >= 0.0)
    {
        _191 = res;
    }
    else
    {
        _191 = 3.1415927410125732421875 - res;
    }
    return _191;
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
    float4 _282 = frag_color;
    float3 _293 = _282.xyz * params.brightness_multiplier;
    frag_color.x = _293.x;
    frag_color.y = _293.y;
    frag_color.z = _293.z;
    float4 _300 = frag_color;
    float3 _305 = _300.xyz * params.luminance_multiplier;
    frag_color.x = _305.x;
    frag_color.y = _305.y;
    frag_color.z = _305.z;
    if (false)
    {
        frag_color.w = 0.0;
    }
    if (params.float_color_dither != 0u)
    {
        float2 param = gl_FragCoord.xy;
        float3 param_1 = frag_color.xyz;
        float3 param_2 = float_color_dither_noise(param);
        float3 _333 = float_color_dither(param_1, param_2);
        frag_color.x = _333.x;
        frag_color.y = _333.y;
        frag_color.z = _333.z;
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 uv = (in.uv_interp * 0.5) + float2(0.5);
    float2 param = uv;
    float param_1 = params.border_size.y;
    float3 _354 = oct_to_vec3_with_border(param, param_1);
    float3 cube_normal = _354;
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
    float _394;
    if (params.brightness_multiplier > 0.0)
    {
        _394 = 1.0 / params.brightness_multiplier;
    }
    else
    {
        _394 = 0.0;
    }
    float inv_brightness = _394;
    float4 _407 = half_res_color;
    float3 _409 = _407.xyz * (inv_brightness / params.res_luminance_multiplier);
    half_res_color.x = _409.x;
    half_res_color.y = _409.y;
    half_res_color.z = _409.z;
    float4 _420 = quarter_res_color;
    float3 _422 = _420.xyz * (inv_brightness / params.res_luminance_multiplier);
    quarter_res_color.x = _422.x;
    quarter_res_color.y = _422.y;
    quarter_res_color.z = _422.z;
    color = (*spvDescriptorSet1.material).m_clear_color.xyz;
    float3 param_5 = color;
    float param_6 = alpha;
    float param_7 = reprojection_depth;
    float3 param_8 = cube_normal;
    float2 param_9 = uv;
    float4 param_10 = custom_fog;
    sky_finish(param_5, param_6, param_7, param_8, param_9, param_10, out.frag_color, params, gl_FragCoord);
    return out;
}

