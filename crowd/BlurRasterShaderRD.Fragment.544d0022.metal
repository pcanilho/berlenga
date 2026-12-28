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

constant bool use_blend_color_tmp [[function_constant(1)]];
constant bool use_blend_color = is_function_constant_defined(use_blend_color_tmp) ? use_blend_color_tmp : false;
constant bool use_debanding_tmp [[function_constant(0)]];
constant bool use_debanding = is_function_constant_defined(use_debanding_tmp) ? use_debanding_tmp : false;

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> blend_color [[id(0)]];
    sampler blend_colorSmplr [[id(1)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

static inline __attribute__((always_inline))
float4 BloomUpKernel4(texture2d<float> Tex, sampler TexSmplr, thread const float2& uv0, constant Blur& blur)
{
    float2 RcpSrcTexRes = blur.source_pixel_size;
    float2 uv = (uv0 * 0.5) + float2(0.5);
    float2 uvI = floor(uv);
    float2 uvF = uv - uvI;
    float2 tc = uvI * RcpSrcTexRes;
    float lw = 0.35738599300384521484375;
    float la = 0.78125;
    float lb = 0.046875;
    float2 l = float2((-1.5) + la, 0.5 + lb);
    float2 _95;
    if (uvF.x == 0.0)
    {
        _95 = l;
    }
    else
    {
        _95 = -l.yx;
    }
    float2 lx = _95;
    float2 _109;
    if (uvF.y == 0.0)
    {
        _109 = l;
    }
    else
    {
        _109 = -l.yx;
    }
    float2 ly = _109;
    lx *= RcpSrcTexRes.xx;
    ly *= RcpSrcTexRes.yy;
    float4 c00 = Tex.sample(TexSmplr, (tc + float2(lx.x, ly.x)), level(0.0));
    float4 c10 = Tex.sample(TexSmplr, (tc + float2(lx.y, ly.x)), level(0.0));
    float4 c01 = Tex.sample(TexSmplr, (tc + float2(lx.x, ly.y)), level(0.0));
    float4 c11 = Tex.sample(TexSmplr, (tc + float2(lx.y, ly.y)), level(0.0));
    float2 w = abs((uvF * 2.0) - float2(lw));
    float4 cx0 = (c00 * (1.0 - w.x)) + (c10 * w.x);
    float4 cx1 = (c01 * (1.0 - w.x)) + (c11 * w.x);
    float4 cxy = (cx0 * (1.0 - w.y)) + (cx1 * w.y);
    return cxy;
}

static inline __attribute__((always_inline))
float3 screen_space_dither(thread const float2& frag_coord, thread const float& bit_alignment_diviser)
{
    float3 dither = float3(dot(float2(171.0, 231.0), frag_coord));
    dither = fract(dither / float3(103.0, 71.0, 97.0));
    return (dither - float3(0.5)) / float3(bit_alignment_diviser);
}

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Blur& blur [[buffer(2)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 param = floor(gl_FragCoord.xy);
    out.frag_color = BloomUpKernel4(spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, param, blur) * blur.glow_strength;
    if (use_blend_color)
    {
        float2 uv = floor(gl_FragCoord.xy) + float2(0.5);
        out.frag_color += (spvDescriptorSet1.blend_color.sample(spvDescriptorSet1.blend_colorSmplr, (uv * blur.dest_pixel_size), level(0.0)) * blur.glow_level);
    }
    if (use_debanding)
    {
        float2 param_1 = gl_FragCoord.xy;
        float param_2 = 1023.0;
        float4 _259 = out.frag_color;
        float3 _261 = _259.xyz + screen_space_dither(param_1, param_2);
        out.frag_color.x = _261.x;
        out.frag_color.y = _261.y;
        out.frag_color.z = _261.z;
    }
    return out;
}

