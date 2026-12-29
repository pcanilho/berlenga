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
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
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
float3 linear_to_srgb(thread const float3& color)
{
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

static inline __attribute__((always_inline))
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * 0.94786727428436279296875, float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp;
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0));
    uint flag_mode = (params.flags >> uint(28)) & 15u;
    if (flag_mode == 2u)
    {
        float _95 = color.w;
        float3 _96 = float3(_95);
        color.x = _96.x;
        color.y = _96.y;
        color.z = _96.z;
    }
    else
    {
        if ((params.flags & 4u) != 0u)
        {
            float _114 = color.x;
            float _116 = color.y;
            float _119 = color.z;
            float3 _121 = float3(fast::max(fast::max(_114, _116), _119));
            color.x = _121.x;
            color.y = _121.y;
            color.z = _121.z;
        }
    }
    if ((params.flags & 8u) != 0u)
    {
        float _136 = color.w;
        float4 _137 = color;
        float3 _139 = _137.xyz * _136;
        color.x = _139.x;
        color.y = _139.y;
        color.z = _139.z;
    }
    if ((params.flags & 16u) != 0u)
    {
        float3 param = color.xyz;
        float3 _156 = linear_to_srgb(param);
        color.x = _156.x;
        color.y = _156.y;
        color.z = _156.z;
        float4 _163 = color;
        float3 _168 = fast::clamp(_163.xyz, float3(0.0), float3(1.0));
        color.x = _168.x;
        color.y = _168.y;
        color.z = _168.z;
    }
    if ((params.flags & 32u) != 0u)
    {
        color.w = 1.0;
    }
    if ((params.flags & 64u) != 0u)
    {
        float3 param_1 = color.xyz;
        float3 _193 = srgb_to_linear(param_1);
        color.x = _193.x;
        color.y = _193.y;
        color.z = _193.z;
    }
    if ((params.flags & 128u) != 0u)
    {
        float4 _207 = color;
        float3 _217 = (fast::normalize((_207.xyz * 2.0) - float3(1.0)) * 0.5) + float3(0.5);
        color.x = _217.x;
        color.y = _217.y;
        color.z = _217.z;
    }
    if (flag_mode == 1u)
    {
        float _229 = color.x;
        float3 _237 = float3(log2(1.0 + (fast::max(_229, 0.0) * 1023.0)) / 10.0);
        color.x = _237.x;
        color.y = _237.y;
        color.z = _237.z;
    }
    out.frag_color = color / float4(params.luminance_multiplier);
    return out;
}

