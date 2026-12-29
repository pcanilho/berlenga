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

struct spvDescriptorSetBuffer2
{
    texture2d<float> original_weight [[id(0)]];
    sampler original_weightSmplr [[id(1)]];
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

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]])
{
    main0_out out = {};
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = in.uv_interp;
    float2 param = uv;
    float3 _78 = read_color(param, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr).xyz;
    out.frag_color.x = _78.x;
    out.frag_color.y = _78.y;
    out.frag_color.z = _78.z;
    float2 param_1 = uv;
    float blurred_weight = read_weight(param_1, params, spvDescriptorSet1.source_weight, spvDescriptorSet1.source_weightSmplr);
    float sharp_weight = spvDescriptorSet2.original_weight.sample(spvDescriptorSet2.original_weightSmplr, uv).x;
    float mix_amount;
    if (blurred_weight < sharp_weight)
    {
        mix_amount = fast::min(1.0, fast::max(0.0, fast::max(abs(sharp_weight), abs(blurred_weight)) - 0.0));
    }
    else
    {
        mix_amount = fast::min(1.0, fast::max(0.0, abs(sharp_weight) - 0.0));
    }
    out.frag_color.w = mix_amount;
    return out;
}

