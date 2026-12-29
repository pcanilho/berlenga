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

fragment void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]])
{
}

