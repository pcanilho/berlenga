#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct spvDescriptorSetBuffer0
{
    texture2d<float> oit_accum [[id(0)]];
    sampler oit_accumSmplr [[id(1)]];
    texture2d<float> oit_reveal [[id(2)]];
    sampler oit_revealSmplr [[id(3)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    int2 pos = int2(gl_FragCoord.xy);
    float4 accum = spvDescriptorSet0.oit_accum.read(uint2(pos), 0);
    float reveal = exp(-spvDescriptorSet0.oit_reveal.read(uint2(pos), 0).x);
    float3 average_color = accum.xyz / float3(fast::max(accum.w, 9.9999997473787516355514526367188e-05));
    out.frag_color = float4(average_color * (1.0 - reveal), 1.0 - reveal);
    return out;
}

