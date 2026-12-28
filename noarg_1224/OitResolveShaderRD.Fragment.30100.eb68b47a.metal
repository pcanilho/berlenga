#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct main0_out
{
    float4 frag_color [[color(0)]];
};

fragment main0_out main0(texture2d<float> oit_accum [[texture(0)]], texture2d<float> oit_reveal [[texture(1)]], sampler oit_accumSmplr [[sampler(0)]], sampler oit_revealSmplr [[sampler(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    int2 pos = int2(gl_FragCoord.xy);
    float4 accum = oit_accum.read(uint2(pos), 0);
    float reveal = exp(-oit_reveal.read(uint2(pos), 0).x);
    float3 average_color = accum.xyz / float3(fast::max(accum.w, 9.9999997473787516355514526367188e-05));
    out.frag_color = float4(average_color * (1.0 - reveal), 1.0 - reveal);
    return out;
}

