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

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]])
{
    main0_out out = {};
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, in.uv_interp, level(0.0));
    out.frag_color = color;
    return out;
}

