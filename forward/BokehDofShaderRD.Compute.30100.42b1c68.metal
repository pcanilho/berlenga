#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct Params
{
    int2 size;
    float z_far;
    float z_near;
    uint orthogonal;
    float blur_size;
    float blur_scale;
    int blur_steps;
    uint blur_near_active;
    float blur_near_begin;
    float blur_near_end;
    uint blur_far_active;
    float blur_far_begin;
    float blur_far_end;
    uint second_pass;
    uint half_size;
    uint use_jitter;
    float jitter_seed;
    uint use_physical_near;
    uint use_physical_far;
    float blur_size_near;
    float blur_size_far;
    float depth_uv_scale_x;
    float depth_uv_scale_y;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::read_write> color_image [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_bokeh [[id(0)]];
    sampler source_bokehSmplr [[id(1)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos > params.size))
    {
        return;
    }
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = float2(pos) / float2(params.size);
    uv += (pixel_size * 0.5);
    spvImageFence(spvDescriptorSet0.color_image);
    float4 color = spvDescriptorSet0.color_image.read(uint2(pos));
    float4 bokeh = spvDescriptorSet1.source_bokeh.sample(spvDescriptorSet1.source_bokehSmplr, uv, level(0.0));
    float mix_amount;
    if (bokeh.w < color.w)
    {
        mix_amount = fast::min(1.0, fast::max(0.0, fast::max(abs(color.w), abs(bokeh.w)) - 0.0));
    }
    else
    {
        mix_amount = fast::min(1.0, fast::max(0.0, abs(color.w) - 0.0));
    }
    float4 _101 = color;
    float3 _107 = mix(_101.xyz, bokeh.xyz, float3(mix_amount));
    color.x = _107.x;
    color.y = _107.y;
    color.z = _107.z;
    color.w = 0.0;
    spvDescriptorSet0.color_image.write(color, uint2(pos));
}

