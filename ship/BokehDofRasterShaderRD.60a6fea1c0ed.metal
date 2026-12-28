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

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]])
{
    main0_out out = {};
    float weight = {};
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = in.uv_interp;
    if (params.half_size != 0u)
    {
        pixel_size *= 0.5;
    }
    float2 param = uv;
    float4 color = read_color(param, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    float alpha = color.w;
    float2 param_1 = uv;
    color.w = read_weight(param_1, params, spvDescriptorSet1.source_weight, spvDescriptorSet1.source_weightSmplr);
    float4 color_accum = color;
    float accum = 1.0;
    float radius = params.blur_scale;
    for (float ang = 0.0; radius < params.blur_size; ang += 2.3999631404876708984375)
    {
        float2 uv_adj = uv + ((float2(cos(ang), sin(ang)) * pixel_size) * radius);
        float2 param_2 = uv_adj;
        float4 sample_color = read_color(param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
        float2 param_3 = uv_adj;
        sample_color.w = read_weight(param_3, params, spvDescriptorSet1.source_weight, spvDescriptorSet1.source_weightSmplr);
        float limit = abs(sample_color.w);
        if (sample_color.w > color.w)
        {
            limit = fast::clamp(limit, 0.0, abs(color.w) * 2.0);
        }
        limit -= 0.0;
        float m = smoothstep(radius - 0.5, radius + 0.5, limit);
        color_accum += mix(color_accum / float4(accum), sample_color, float4(m));
        accum += 1.0;
        radius += (params.blur_scale / radius);
    }
    color_accum /= float4(accum);
    out.frag_color.x = color_accum.xyz.x;
    out.frag_color.y = color_accum.xyz.y;
    out.frag_color.z = color_accum.xyz.z;
    out.frag_color.w = alpha;
    weight = color_accum.w;
    out.weight.x = weight;
    return out;
}

