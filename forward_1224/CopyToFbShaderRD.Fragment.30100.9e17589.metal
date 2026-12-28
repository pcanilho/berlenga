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

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_color2 [[id(0)]];
    sampler source_color2Smplr [[id(1)]];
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

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp;
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0));
    color += spvDescriptorSet1.source_color2.sample(spvDescriptorSet1.source_color2Smplr, uv, level(0.0));
    uint flag_mode = (params.flags >> uint(28)) & 15u;
    if (flag_mode == 2u)
    {
        float _101 = color.w;
        float3 _102 = float3(_101);
        color.x = _102.x;
        color.y = _102.y;
        color.z = _102.z;
    }
    else
    {
        if ((params.flags & 4u) != 0u)
        {
            float _120 = color.x;
            float _122 = color.y;
            float _125 = color.z;
            float3 _127 = float3(fast::max(fast::max(_120, _122), _125));
            color.x = _127.x;
            color.y = _127.y;
            color.z = _127.z;
        }
    }
    if ((params.flags & 8u) != 0u)
    {
        float _142 = color.w;
        float4 _143 = color;
        float3 _145 = _143.xyz * _142;
        color.x = _145.x;
        color.y = _145.y;
        color.z = _145.z;
    }
    if ((params.flags & 16u) != 0u)
    {
        float3 param = color.xyz;
        float3 _162 = linear_to_srgb(param);
        color.x = _162.x;
        color.y = _162.y;
        color.z = _162.z;
        float4 _169 = color;
        float3 _174 = fast::clamp(_169.xyz, float3(0.0), float3(1.0));
        color.x = _174.x;
        color.y = _174.y;
        color.z = _174.z;
    }
    if ((params.flags & 32u) != 0u)
    {
        color.w = 1.0;
    }
    if ((params.flags & 64u) != 0u)
    {
        float3 param_1 = color.xyz;
        float3 _199 = srgb_to_linear(param_1);
        color.x = _199.x;
        color.y = _199.y;
        color.z = _199.z;
    }
    if ((params.flags & 128u) != 0u)
    {
        float4 _213 = color;
        float3 _223 = (fast::normalize((_213.xyz * 2.0) - float3(1.0)) * 0.5) + float3(0.5);
        color.x = _223.x;
        color.y = _223.y;
        color.z = _223.z;
    }
    if (flag_mode == 1u)
    {
        float _235 = color.x;
        float3 _243 = float3(log2(1.0 + (fast::max(_235, 0.0) * 1023.0)) / 10.0);
        color.x = _243.x;
        color.y = _243.y;
        color.z = _243.z;
    }
    out.frag_color = color / float4(params.luminance_multiplier);
    return out;
}

