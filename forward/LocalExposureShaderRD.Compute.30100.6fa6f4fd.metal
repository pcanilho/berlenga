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
    int2 source_size;
    int2 grid_size;
    int cell_size;
    int pad[3];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_texture [[id(0)]];
    sampler source_textureSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture3d<float, access::write> grid [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<spvUnsafeArray<float2, 32>, 64> partial;
    int2 cell = int2(gl_WorkGroupID.xy);
    uint t = gl_LocalInvocationIndex;
    spvUnsafeArray<float2, 32> acc;
    for (int i = 0; i < 32; i++)
    {
        acc[i] = float2(0.0);
    }
    int2 origin = cell * int2(params.cell_size);
    int _67 = int(gl_LocalInvocationID.y);
    float _134;
    for (int y = _67; y < params.cell_size; y += 8)
    {
        int _81 = int(gl_LocalInvocationID.x);
        for (int x = _81; x < params.cell_size; x += 8)
        {
            int2 pos = origin + int2(x, y);
            if (any(pos >= params.source_size))
            {
                continue;
            }
            float3 v = spvDescriptorSet0.source_texture.read(uint2(pos), 0).xyz;
            float l = fast::max(v.x, fast::max(v.y, v.z));
            if (l > 0.0)
            {
                _134 = log2(l);
            }
            else
            {
                _134 = -16.0;
            }
            float ev = fast::clamp(_134, -16.0, 16.0);
            float z = (((ev - (-16.0)) / 32.0) * 32.0) - 0.5;
            float zf = floor(z);
            float f = z - zf;
            int z0 = clamp(int(zf), 0, 31);
            int z1 = clamp(int(zf) + 1, 0, 31);
            acc[z0] += (float2(ev, 1.0) * (1.0 - f));
            acc[z1] += (float2(ev, 1.0) * f);
        }
    }
    for (int i_1 = 0; i_1 < 32; i_1++)
    {
        partial[t][i_1] = acc[i_1];
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (t < 32u)
    {
        float2 sum = float2(0.0);
        for (int i_2 = 0; i_2 < 64; i_2++)
        {
            sum += partial[i_2][t];
        }
        sum /= float2(float(params.cell_size * params.cell_size));
        spvDescriptorSet1.grid.write(float4(sum, 0.0, 0.0), uint3(int3(cell, int(t))));
    }
}

