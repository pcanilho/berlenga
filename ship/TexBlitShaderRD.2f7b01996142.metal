#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct TexBlitData
{
    float2 offset;
    float2 size;
    float4 modulate;
    float2 pad;
    int convert_to_srgb;
    float time;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source0 [[id(0)]];
    texture2d<float> source1 [[id(1)]];
    texture2d<float> source2 [[id(2)]];
    texture2d<float> source3 [[id(3)]];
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

struct main0_out
{
    float4 out_color0 [[color(0)]];
    float4 out_color1 [[color(1)]];
    float4 out_color2 [[color(2)]];
    float4 out_color3 [[color(3)]];
};

struct main0_in
{
    float2 uv [[user(locn0)]];
};

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread float3& color)
{
    color = fast::clamp(color, float3(0.0), float3(1.0));
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant TexBlitData& data [[buffer(1)]])
{
    main0_out out = {};
    float4 color0 = float4(0.0, 0.0, 0.0, 1.0);
    float4 color1 = float4(0.0, 0.0, 0.0, 1.0);
    float4 color2 = float4(0.0, 0.0, 0.0, 1.0);
    float4 color3 = float4(0.0, 0.0, 0.0, 1.0);
    color0 = spvDescriptorSet0.source0.sample(spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    color1 = spvDescriptorSet0.source1.sample(spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    color2 = spvDescriptorSet0.source2.sample(spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    color3 = spvDescriptorSet0.source3.sample(spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    out.out_color0 = color0;
    out.out_color1 = color1;
    out.out_color2 = color2;
    out.out_color3 = color3;
    if ((uint(data.convert_to_srgb) & 1u) != 0u)
    {
        float3 param = out.out_color0.xyz;
        float3 _123 = linear_to_srgb(param);
        out.out_color0.x = _123.x;
        out.out_color0.y = _123.y;
        out.out_color0.z = _123.z;
    }
    if ((uint(data.convert_to_srgb) & 2u) != 0u)
    {
        float3 param_1 = out.out_color1.xyz;
        float3 _142 = linear_to_srgb(param_1);
        out.out_color1.x = _142.x;
        out.out_color1.y = _142.y;
        out.out_color1.z = _142.z;
    }
    if ((uint(data.convert_to_srgb) & 4u) != 0u)
    {
        float3 param_2 = out.out_color2.xyz;
        float3 _160 = linear_to_srgb(param_2);
        out.out_color2.x = _160.x;
        out.out_color2.y = _160.y;
        out.out_color2.z = _160.z;
    }
    if ((uint(data.convert_to_srgb) & 8u) != 0u)
    {
        float3 param_3 = out.out_color3.xyz;
        float3 _178 = linear_to_srgb(param_3);
        out.out_color3.x = _178.x;
        out.out_color3.y = _178.y;
        out.out_color3.z = _178.z;
    }
    return out;
}

