#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source [[id(0)]];
    sampler sourceSmplr [[id(1)]];
    texture2d<float, access::write> dest [[id(2)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pixel_pos = int2(gl_GlobalInvocationID.xy);
    if (any(pixel_pos >= params.screen_size))
    {
        return;
    }
    float depth = spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(0))), 0).x;
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(1, 0))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(0, 1))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(1))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(2, 0))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(2, 1))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(0, 2))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(1, 2))), 0).x);
    depth = fast::max(depth, spvDescriptorSet0.source.read(uint2(((pixel_pos * int2(2)) + int2(2))), 0).x);
    spvDescriptorSet0.dest.write(float4(depth, 0.0, 0.0, 0.0), uint2(pixel_pos));
}

