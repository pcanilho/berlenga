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
    float4 A = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(-1.0))));
    float4 B = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(0.0, -1.0))));
    float4 C = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(1.0, -1.0))));
    float4 D = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(-0.5))));
    float4 E = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(0.5, -0.5))));
    float4 F = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(-1.0, 0.0))));
    float4 G = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, in.uv_interp);
    float4 H = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(1.0, 0.0))));
    float4 I = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(-0.5, 0.5))));
    float4 J = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(0.5))));
    float4 K = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(-1.0, 1.0))));
    float4 L = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(0.0, 1.0))));
    float4 M = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (in.uv_interp + (blur.dest_pixel_size * float2(1.0))));
    float base_weight = 0.125;
    float lesser_weight = 0.03125;
    out.frag_color = (((D + E) + I) + J) * base_weight;
    out.frag_color += ((((A + B) + G) + F) * lesser_weight);
    out.frag_color += ((((B + C) + H) + G) * lesser_weight);
    out.frag_color += ((((F + G) + L) + K) * lesser_weight);
    out.frag_color += ((((G + H) + M) + L) * lesser_weight);
    return out;
}

