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

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Blur& blur [[buffer(1)]])
{
    main0_out out = {};
    float2 pix_size = blur.dest_pixel_size;
    float2 _29;
    if (all(blur.source_part == float2(1.0)))
    {
        _29 = float2(2.0);
    }
    else
    {
        _29 = blur.source_part - (float2(0.5) / float2(int2(spvDescriptorSet0.source_color.get_width(), spvDescriptorSet0.source_color.get_height())));
    }
    float2 uv_max = _29;
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, fast::min(in.uv_interp + (float2(-0.5) * pix_size), uv_max));
    color += spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, fast::min(in.uv_interp + (float2(0.5, -0.5) * pix_size), uv_max));
    color += spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, fast::min(in.uv_interp + (float2(0.5) * pix_size), uv_max));
    color += spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, fast::min(in.uv_interp + (float2(-0.5, 0.5) * pix_size), uv_max));
    out.frag_color = color / float4(4.0);
    return out;
}

