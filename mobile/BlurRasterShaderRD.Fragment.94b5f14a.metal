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

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Blur& blur [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 block_pos = floor(gl_FragCoord.xy) * 4.0;
    float2 end = fast::max((float2(1.0) / blur.source_pixel_size) - float2(4.0), float2(0.0));
    block_pos = fast::clamp(block_pos, float2(0.0), end);
    float2 to_uv = blur.source_pixel_size * blur.source_part;
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, ((block_pos + float2(1.0)) * to_uv), level(0.0));
    color += spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, ((block_pos + float2(1.0, 3.0)) * to_uv), level(0.0));
    color += spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, ((block_pos + float2(3.0, 1.0)) * to_uv), level(0.0));
    color += spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, ((block_pos + float2(3.0)) * to_uv), level(0.0));
    out.frag_color = color * 0.25;
    out.frag_color *= blur.glow_strength;
    out.frag_color *= blur.glow_strength;
    out.frag_color *= blur.luminance_multiplier;
    out.frag_color *= blur.glow_exposure;
    float luminance = fast::max(out.frag_color.x, fast::max(out.frag_color.y, out.frag_color.z));
    float feedback = fast::max(smoothstep(blur.glow_hdr_threshold, blur.glow_hdr_threshold + blur.glow_hdr_scale, luminance), blur.glow_bloom);
    out.frag_color = fast::min(out.frag_color * feedback, float4(blur.glow_luminance_cap)) / float4(blur.luminance_multiplier);
    return out;
}

