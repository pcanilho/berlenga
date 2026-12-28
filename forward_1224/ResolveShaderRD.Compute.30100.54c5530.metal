#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int sample_count;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d_ms<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_depth [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.screen_size))
    {
        return;
    }
    float depth_avg = 0.0;
    for (int i = 0; i < params.sample_count; i++)
    {
        depth_avg += spvDescriptorSet0.source_depth.read(uint2(pos), i).x;
    }
    depth_avg /= float(params.sample_count);
    spvDescriptorSet1.dest_depth.write(float4(depth_avg), uint2(pos));
}

