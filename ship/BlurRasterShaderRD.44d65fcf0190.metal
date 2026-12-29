#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Blur
{
    float2 dest_pixel_size;
    float2 source_pixel_size;
    float2 source_part;
    uint flags;
    float glow_level;
    float glow_strength;
    float glow_bloom;
    float glow_hdr_threshold;
    float glow_hdr_scale;
    float glow_exposure;
    float glow_white;
    float glow_luminance_cap;
    float luminance_multiplier;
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

static inline __attribute__((always_inline))
float4 BloomDownKernel4(texture2d<float> Tex, sampler TexSmplr, thread const float2& uv0, constant Blur& blur)
{
    float2 RcpSrcTexRes = blur.source_pixel_size;
    float2 tc = ((uv0 * 2.0) + float2(1.0)) * RcpSrcTexRes;
    float la = 0.25;
    float2 o = RcpSrcTexRes * (0.5 + la);
    float4 c = float4(0.0);
    c += (Tex.sample(TexSmplr, (tc + (float2(-1.0) * o)), level(0.0)) * 0.25);
    c += (Tex.sample(TexSmplr, (tc + (float2(1.0, -1.0) * o)), level(0.0)) * 0.25);
    c += (Tex.sample(TexSmplr, (tc + (float2(-1.0, 1.0) * o)), level(0.0)) * 0.25);
    c += (Tex.sample(TexSmplr, (tc + (float2(1.0) * o)), level(0.0)) * 0.25);
    return c;
}

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Blur& blur [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 param = floor(gl_FragCoord.xy);
    out.frag_color = BloomDownKernel4(spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, param, blur);
    out.frag_color *= blur.glow_strength;
    return out;
}

