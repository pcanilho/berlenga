#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4 section;
    float2 pixel_size;
    float luminance_multiplier;
    uint flags;
    float4 color;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

struct main0_out
{
    float gl_FragDepth [[depth(any)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

static inline __attribute__((always_inline))
float depth_slope(thread const int2& p_pos, thread const int2& p_step, thread const float& p_depth, thread const int2& p_min, thread const int2& p_max, texture2d<float> source_depth, sampler source_depthSmplr)
{
    float l1 = source_depth.read(uint2(clamp(p_pos - p_step, p_min, p_max)), 0).x;
    float l2 = source_depth.read(uint2(clamp(p_pos - (p_step * int2(2)), p_min, p_max)), 0).x;
    float r1 = source_depth.read(uint2(clamp(p_pos + p_step, p_min, p_max)), 0).x;
    float r2 = source_depth.read(uint2(clamp(p_pos + (p_step * int2(2)), p_min, p_max)), 0).x;
    float2 off = abs(float2((2.0 * l1) - l2, (2.0 * r1) - r2) - float2(p_depth));
    float _107;
    if (any((p_pos - (p_step * int2(2))) < p_min))
    {
        _107 = 10000000000.0;
    }
    else
    {
        _107 = off.x;
    }
    off.x = _107;
    float _124;
    if (any((p_pos + (p_step * int2(2))) > p_max))
    {
        _124 = 10000000000.0;
    }
    else
    {
        _124 = off.y;
    }
    off.y = _124;
    float _139;
    if (off.x < off.y)
    {
        _139 = p_depth - l1;
    }
    else
    {
        _139 = r1 - p_depth;
    }
    float slope = _139;
    return (fast::min(off.x, off.y) <= (0.25 * abs(slope))) ? slope : 0.0;
}

static inline __attribute__((always_inline))
float depth_on_surface(thread const float2& p_uv, texture2d<float> source_depth, sampler source_depthSmplr, constant Params& params)
{
    float2 size = float2(int2(source_depth.get_width(), source_depth.get_height()));
    float4 _182;
    if ((params.flags & 256u) != 0u)
    {
        _182 = params.section;
    }
    else
    {
        _182 = float4(0.0, 0.0, 1.0, 1.0);
    }
    float4 section = _182;
    int2 first = int2(round(section.xy * size));
    int2 last = int2(round((section.xy + section.zw) * size)) - int2(1);
    float2 at = ((p_uv + params.color.xy) * size) - float2(0.5);
    int2 pos = clamp(int2(round(at)), first, last);
    float depth = source_depth.read(uint2(pos), 0).x;
    if (depth <= 0.0)
    {
        return depth;
    }
    float2 between = fast::clamp(at - float2(pos), float2(-0.5), float2(0.5));
    int2 param = pos;
    int2 param_1 = int2(1, 0);
    float param_2 = depth;
    int2 param_3 = first;
    int2 param_4 = last;
    depth += (depth_slope(param, param_1, param_2, param_3, param_4, source_depth, source_depthSmplr) * between.x);
    int2 param_5 = pos;
    int2 param_6 = int2(0, 1);
    float param_7 = depth;
    int2 param_8 = first;
    int2 param_9 = last;
    depth += (depth_slope(param_5, param_6, param_7, param_8, param_9, source_depth, source_depthSmplr) * between.y);
    return fast::clamp(depth, 0.0, 1.0);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float _295;
    if ((params.flags & 512u) != 0u)
    {
        float2 param = in.uv_interp;
        _295 = depth_on_surface(param, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr, params);
    }
    else
    {
        _295 = spvDescriptorSet0.source_depth.sample(spvDescriptorSet0.source_depthSmplr, in.uv_interp, level(0.0)).x;
    }
    out.gl_FragDepth = _295;
    return out;
}

