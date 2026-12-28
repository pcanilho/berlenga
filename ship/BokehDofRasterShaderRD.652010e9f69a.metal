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
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

struct main0_out
{
    float4 weight [[color(0)]];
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
float get_depth_at_pos(thread float2& uv, constant Params& params, texture2d<float> source_depth, sampler source_depthSmplr)
{
    float2 share = float2(params.depth_share_x, params.depth_share_y);
    if (any(share < float2(1.0)))
    {
        uv = fast::min(uv * share, share - (float2(0.5) / float2(int2(source_depth.get_width(), source_depth.get_height()))));
    }
    float depth = (source_depth.sample(source_depthSmplr, fast::min(uv, part_uv_max(params)), level(0.0)).x * 2.0) - 1.0;
    if (params.orthogonal != 0u)
    {
        depth = (-((depth * (params.z_far - params.z_near)) - (params.z_far + params.z_near))) / 2.0;
    }
    else
    {
        depth = ((2.0 * params.z_near) * params.z_far) / ((params.z_far + params.z_near) + (depth * (params.z_far - params.z_near)));
    }
    return depth;
}

static inline __attribute__((always_inline))
float get_blur_size(thread const float& depth, constant Params& params)
{
    bool _136 = params.blur_near_active != 0u;
    bool _144;
    if (_136)
    {
        _144 = depth < params.blur_near_begin;
    }
    else
    {
        _144 = _136;
    }
    if (_144)
    {
        if (params.use_physical_near != 0u)
        {
            float d = abs(params.blur_near_begin - depth);
            return ((-(d / (params.blur_near_begin - d))) * params.blur_size_near) - 0.0;
        }
        else
        {
            return ((-(1.0 - smoothstep(params.blur_near_end, params.blur_near_begin, depth))) * params.blur_size) - 0.0;
        }
    }
    bool _191 = params.blur_far_active != 0u;
    bool _199;
    if (_191)
    {
        _199 = depth > params.blur_far_begin;
    }
    else
    {
        _199 = _191;
    }
    if (_199)
    {
        if (params.use_physical_far != 0u)
        {
            float d_1 = abs(params.blur_far_begin - depth);
            return ((d_1 / (params.blur_far_begin + d_1)) * params.blur_size_far) + 0.0;
        }
        else
        {
            return (smoothstep(params.blur_far_begin, params.blur_far_end, depth) * params.blur_size) + 0.0;
        }
    }
    return 0.0;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float weight = {};
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = in.uv_interp;
    float2 param = uv;
    float _255 = get_depth_at_pos(param, params, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    float center_depth = _255;
    float param_1 = center_depth;
    weight = get_blur_size(param_1, params);
    out.weight.x = weight;
    return out;
}

