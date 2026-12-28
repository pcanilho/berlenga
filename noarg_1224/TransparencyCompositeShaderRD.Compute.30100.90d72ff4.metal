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

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> layer_texture [[texture(0)]], texture2d<float> particles_texture [[texture(1)]], texture2d<float, access::read_write> color_image [[texture(2)]], sampler layer_textureSmplr [[sampler(0)]], sampler particles_textureSmplr [[sampler(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.size))
    {
        return;
    }
    float2 uv = ((float2(pos) + float2(0.5)) / float2(params.size)) + params.jitter_uv;
    float2 half_texel = float2(0.5) / float2(int2(layer_texture.get_width(), layer_texture.get_height()));
    uv = fast::clamp(uv * params.layer_uv_scale, half_texel, params.layer_uv_scale - half_texel);
    float4 layer = layer_texture.sample(layer_textureSmplr, uv, level(0.0));
    float4 _86;
    if (params.particles_layer != 0)
    {
        _86 = particles_texture.read(uint2(pos), 0);
    }
    else
    {
        _86 = float4(0.0);
    }
    float4 particles = _86;
    spvImageFence(color_image);
    float4 base = color_image.read(uint2(pos));
    float3 res = layer.xyz + (base.xyz * (1.0 - layer.w));
    color_image.write(float4(particles.xyz + (res * (1.0 - particles.w)), base.w), uint2(pos));
}

