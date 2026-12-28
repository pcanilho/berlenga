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

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float, access::read_write> color_image [[texture(0)]], texture2d<float> source_bokeh [[texture(1)]], sampler source_bokehSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos > params.size))
    {
        return;
    }
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = float2(pos) / float2(params.size);
    uv += (pixel_size * 0.5);
    spvImageFence(color_image);
    float4 color = color_image.read(uint2(pos));
    float4 bokeh = source_bokeh.sample(source_bokehSmplr, uv, level(0.0));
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
    color_image.write(color, uint2(pos));
}

