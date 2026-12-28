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

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float4 layer = spvDescriptorSet0.source_color.read(uint2(int2(gl_FragCoord.xy)), 0);
    bool _33 = layer.w < 0.0;
    bool _40;
    if (_33)
    {
        _40 = layer.w > (-1.89999997615814208984375);
    }
    else
    {
        _40 = _33;
    }
    if (!_40)
    {
        discard_fragment();
    }
    float alpha = fast::max((-layer.w) - 0.75, 0.0);
    out.frag_color = float4(abs(layer.xyz / float3(layer.w)) * alpha, alpha);
    return out;
}

