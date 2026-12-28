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
    float depth_share_x;
    float depth_share_y;
    float pad1;
    float pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_weight [[id(0)]];
    sampler source_weightSmplr [[id(1)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
    float4 weight [[color(1)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

static inline __attribute__((always_inline))
float2 part_uv_max(constant Params& params)
{
    return float2(params.depth_uv_scale_x, params.depth_uv_scale_y);
}

static inline __attribute__((always_inline))
float4 read_color(thread const float2& uv, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    return source_color.sample(source_colorSmplr, fast::min(uv, part_uv_max(params)), level(0.0));
}

static inline __attribute__((always_inline))
float read_weight(thread const float2& uv, constant Params& params, texture2d<float> source_weight, sampler source_weightSmplr)
{
    return source_weight.sample(source_weightSmplr, fast::min(uv, part_uv_max(params)), level(0.0)).x;
}

static inline __attribute__((always_inline))
float hash12n(thread float2& p)
{
    p = fract(p * float2(5.398700237274169921875, 5.442100048065185546875));
    p += float2(dot(p.yx, p + float2(21.5351009368896484375, 14.3136997222900390625)));
    return fract((p.x * p.y) * 95.43070220947265625);
}

static inline __attribute__((always_inline))
float4 weighted_filter_dir(thread float2& dir, thread float2& uv, thread const float2& pixel_size, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr, texture2d<float> source_weight, sampler source_weightSmplr)
{
    dir *= pixel_size;
    float2 param = uv;
    float4 color = read_color(param, params, source_color, source_colorSmplr);
    float2 param_1 = uv;
    color.w = read_weight(param_1, params, source_weight, source_weightSmplr);
    float4 accum = color;
    float total = 1.0;
    if (params.use_jitter != 0u)
    {
        float2 param_2 = uv + float2(params.jitter_seed);
        float _130 = hash12n(param_2);
        uv += (dir * (_130 - 0.5));
    }
    for (int i = 1; i <= params.blur_steps; i++)
    {
        float radius = float(i) * params.blur_scale;
        bool _161 = !(params.blur_near_active != 0u);
        bool _169;
        if (_161)
        {
            _169 = (radius - 0.5) >= color.w;
        }
        else
        {
            _169 = _161;
        }
        if (_169)
        {
            float rest = 2.0 * float((params.blur_steps - i) + 1);
            accum += (color * rest);
            total += rest;
            break;
        }
        float2 param_3 = uv - (dir * radius);
        float2 param_4 = uv - (dir * radius);
        float4 side_a = float4(read_color(param_3, params, source_color, source_colorSmplr).xyz, read_weight(param_4, params, source_weight, source_weightSmplr));
        float2 param_5 = uv + (dir * radius);
        float2 param_6 = uv + (dir * radius);
        float4 side_b = float4(read_color(param_5, params, source_color, source_colorSmplr).xyz, read_weight(param_6, params, source_weight, source_weightSmplr));
        float2 limit = select(float2(abs(color.w)), abs(float2(side_a.w, side_b.w)), float2(side_a.w, side_b.w) < float2(color.w)) - float2(0.0);
        float2 m = smoothstep(float2(radius - 0.5), float2(radius + 0.5), limit);
        accum += (mix(color, side_a, float4(m.x)) + mix(color, side_b, float4(m.y)));
        total += 2.0;
    }
    return accum / float4(total);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]])
{
    main0_out out = {};
    float weight = {};
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = in.uv_interp;
    float2 param = uv;
    float alpha = read_color(param, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr).w;
    float2 dir = (params.second_pass != 0u) ? float2(0.866025388240814208984375, 0.5) : float2(0.0, 1.0);
    float2 param_1 = dir;
    float2 param_2 = uv;
    float2 param_3 = pixel_size;
    float4 _322 = weighted_filter_dir(param_1, param_2, param_3, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, spvDescriptorSet1.source_weight, spvDescriptorSet1.source_weightSmplr);
    float4 color = _322;
    if (params.second_pass != 0u)
    {
        dir = float2(-0.866025388240814208984375, 0.5);
        float2 param_4 = dir;
        float2 param_5 = uv;
        float2 param_6 = pixel_size;
        float4 _337 = weighted_filter_dir(param_4, param_5, param_6, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, spvDescriptorSet1.source_weight, spvDescriptorSet1.source_weightSmplr);
        float4 color2 = _337;
        float4 _338 = color;
        float3 _342 = fast::min(_338.xyz, color2.xyz);
        color.x = _342.x;
        color.y = _342.y;
        color.z = _342.z;
        color.w = (color.w + color2.w) * 0.5;
    }
    out.frag_color = color;
    out.frag_color.w = alpha;
    weight = color.w;
    out.weight.x = weight;
    return out;
}

