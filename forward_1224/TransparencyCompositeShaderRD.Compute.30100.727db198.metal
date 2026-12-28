#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct Params
{
    int2 size;
    float2 jitter_uv;
    float2 layer_uv_scale;
    int particles_layer;
    int pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> layer_texture [[id(0)]];
    sampler layer_textureSmplr [[id(1)]];
    texture2d<float> particles_texture [[id(2)]];
    sampler particles_textureSmplr [[id(3)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::read_write> color_image [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.size))
    {
        return;
    }
    float2 uv = ((float2(pos) + float2(0.5)) / float2(params.size)) + params.jitter_uv;
    float2 half_texel = float2(0.5) / float2(int2(spvDescriptorSet0.layer_texture.get_width(), spvDescriptorSet0.layer_texture.get_height()));
    uv = fast::clamp(uv * params.layer_uv_scale, half_texel, params.layer_uv_scale - half_texel);
    float4 layer = spvDescriptorSet0.layer_texture.sample(spvDescriptorSet0.layer_textureSmplr, uv, level(0.0));
    float4 _86;
    if (params.particles_layer != 0)
    {
        _86 = spvDescriptorSet0.particles_texture.read(uint2(pos), 0);
    }
    else
    {
        _86 = float4(0.0);
    }
    float4 particles = _86;
    spvImageFence(spvDescriptorSet1.color_image);
    float4 base = spvDescriptorSet1.color_image.read(uint2(pos));
    float3 res = layer.xyz + (base.xyz * (1.0 - layer.w));
    spvDescriptorSet1.color_image.write(float4(particles.xyz + (res * (1.0 - particles.w)), base.w), uint2(pos));
}

