#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    uint total_elements;
    uint pad[3];
    int4 job_params;
};

struct SortBuffer
{
    float2 data[1];
};

struct spvDescriptorSetBuffer1
{
    device SortBuffer* __restrict sort_buffer [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint3 Gid = gl_WorkGroupID;
    uint3 GTid = gl_LocalInvocationID;
    int4 tgp;
    tgp.x = int(Gid.x) * 256;
    tgp.y = 0;
    tgp.z = int(params.total_elements);
    tgp.w = min(512, max(0, (tgp.z - (int(Gid.x) * 512))));
    uint localID = uint(tgp.x) + GTid.x;
    uint index_low = localID & uint(params.job_params.x - 1);
    uint index_high = 2u * (localID - index_low);
    uint index = (uint(tgp.y) + index_high) + index_low;
    uint nSwapElem = ((uint(tgp.y) + index_high) + uint(params.job_params.y)) + (uint(params.job_params.z) * index_low);
    if (nSwapElem < uint(tgp.y + tgp.z))
    {
        float2 a = (*spvDescriptorSet1.sort_buffer).data[index];
        float2 b = (*spvDescriptorSet1.sort_buffer).data[nSwapElem];
        if (a.x > b.x)
        {
            (*spvDescriptorSet1.sort_buffer).data[index] = b;
            (*spvDescriptorSet1.sort_buffer).data[nSwapElem] = a;
        }
    }
}

