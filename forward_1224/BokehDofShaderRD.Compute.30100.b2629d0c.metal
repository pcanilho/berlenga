#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 size;
    float z_far;
    float z_near;
    uint orthogonal;
    float blur_size;
    float blur_scale;
    int blur_steps;
    uint blur_near_active;
    float blur_near_begin;
    float blur_near_end;
    uint blur_far_active;
    float blur_far_begin;
    float blur_far_end;
    uint second_pass;
    uint half_size;
    uint use_jitter;
    float jitter_seed;
    uint use_physical_near;
    uint use_physical_far;
    float blur_size_near;
    float blur_size_far;
    float depth_uv_scale_x;
    float depth_uv_scale_y;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::write> bokeh_image [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> color_texture [[id(0)]];
    sampler color_textureSmplr [[id(1)]];
};

static inline __attribute__((always_inline))
float hash12n(thread float2& p)
{
    p = fract(p * float2(5.398700237274169921875, 5.442100048065185546875));
    p += float2(dot(p.yx, p + float2(21.5351009368896484375, 14.3136997222900390625)));
    return fract((p.x * p.y) * 95.43070220947265625);
}

static inline __attribute__((always_inline))
float4 weighted_filter_dir(thread float2& dir, thread float2& uv, thread const float2& pixel_size, texture2d<float> color_texture, sampler color_textureSmplr, constant Params& params)
{
    dir *= pixel_size;
    float4 color = color_texture.sample(color_textureSmplr, uv, level(0.0));
    float4 accum = color;
    float total = 1.0;
    if (params.use_jitter != 0u)
    {
        float2 param = uv + float2(params.jitter_seed);
        float _90 = hash12n(param);
        uv += (dir * (_90 - 0.5));
    }
    for (int i = 1; i <= params.blur_steps; i++)
    {
        float radius = float(i) * params.blur_scale;
        bool _121 = !(params.blur_near_active != 0u);
        bool _130;
        if (_121)
        {
            _130 = (radius - 0.5) >= color.w;
        }
        else
        {
            _130 = _121;
        }
        if (_130)
        {
            float rest = 2.0 * float((params.blur_steps - i) + 1);
            accum += (color * rest);
            total += rest;
            break;
        }
        float4 side_a = color_texture.sample(color_textureSmplr, (uv - (dir * radius)), level(0.0));
        float4 side_b = color_texture.sample(color_textureSmplr, (uv + (dir * radius)), level(0.0));
        float2 limit = select(float2(abs(color.w)), abs(float2(side_a.w, side_b.w)), float2(side_a.w, side_b.w) < float2(color.w)) - float2(0.0);
        float2 m = smoothstep(float2(radius - 0.5), float2(radius + 0.5), limit);
        accum += (mix(color, side_a, float4(m.x)) + mix(color, side_b, float4(m.y)));
        total += 2.0;
    }
    return accum / float4(total);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos > params.size))
    {
        return;
    }
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = float2(pos) / float2(params.size);
    bool _260 = params.second_pass != 0u;
    bool _269;
    if (!_260)
    {
        _269 = !(params.half_size != 0u);
    }
    else
    {
        _269 = _260;
    }
    if (_269)
    {
        uv += (pixel_size * 0.5);
    }
    else
    {
        uv += (pixel_size * 0.25);
    }
    float2 dir = (params.second_pass != 0u) ? float2(0.866025388240814208984375, 0.5) : float2(0.0, 1.0);
    float2 param = dir;
    float2 param_1 = uv;
    float2 param_2 = pixel_size;
    float4 _297 = weighted_filter_dir(param, param_1, param_2, spvDescriptorSet1.color_texture, spvDescriptorSet1.color_textureSmplr, params);
    float4 color = _297;
    if (params.second_pass != 0u)
    {
        dir = float2(-0.866025388240814208984375, 0.5);
        float2 param_3 = dir;
        float2 param_4 = uv;
        float2 param_5 = pixel_size;
        float4 _312 = weighted_filter_dir(param_3, param_4, param_5, spvDescriptorSet1.color_texture, spvDescriptorSet1.color_textureSmplr, params);
        float4 color2 = _312;
        float4 _314 = color;
        float3 _318 = fast::min(_314.xyz, color2.xyz);
        color.x = _318.x;
        color.y = _318.y;
        color.z = _318.z;
        color.w = (color.w + color2.w) * 0.5;
    }
    spvDescriptorSet0.bokeh_image.write(color, uint2(pos));
}

