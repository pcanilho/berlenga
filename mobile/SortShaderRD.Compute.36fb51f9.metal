#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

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

kernel void main0(constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]])
{
    threadgroup spvUnsafeArray<float2, 512> g_LDS;
    uint3 Gid = gl_WorkGroupID;
    uint3 DTid = gl_GlobalInvocationID;
    uint3 GTid = gl_LocalInvocationID;
    uint GI = gl_LocalInvocationIndex;
    int4 tgp;
    tgp.x = int(Gid.x * 256u);
    tgp.y = 0;
    tgp.z = int(params.total_elements);
    tgp.w = int(min(512u, max(0u, (params.total_elements - (Gid.x * 512u)))));
    int GlobalBaseIndex = int(uint(tgp.y + (tgp.x * 2)) + GTid.x);
    int LocalBaseIndex = int(GI);
    int i = 0;
    for (; i < 2; i++)
    {
        if ((GI + uint(i * 256)) < uint(tgp.w))
        {
            g_LDS[LocalBaseIndex + (i * 256)] = (*spvDescriptorSet1.sort_buffer).data[GlobalBaseIndex + (i * 256)];
        }
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    for (int nMergeSubSize = 256; nMergeSubSize > 0; nMergeSubSize = nMergeSubSize >> 1)
    {
        int tmp_index = int(GI);
        int index_low = tmp_index & (nMergeSubSize - 1);
        int index_high = 2 * (tmp_index - index_low);
        int index = index_high + index_low;
        int nSwapElem = (index_high + nMergeSubSize) + index_low;
        if (nSwapElem < tgp.w)
        {
            float2 a = g_LDS[index];
            float2 b = g_LDS[nSwapElem];
            if (a.x > b.x)
            {
                g_LDS[index] = b;
                g_LDS[nSwapElem] = a;
            }
        }
        threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    }
    i = 0;
    for (; i < 2; i++)
    {
        if ((GI + uint(i * 256)) < uint(tgp.w))
        {
            (*spvDescriptorSet1.sort_buffer).data[GlobalBaseIndex + (i * 256)] = g_LDS[LocalBaseIndex + (i * 256)];
        }
    }
}

