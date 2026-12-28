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
    texture3d<float> source_grid [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture3d<float, access::write> dest_grid [[id(0)]];
};

constant spvUnsafeArray<float, 5> _123 = spvUnsafeArray<float, 5>({ 1.0, 4.0, 6.0, 4.0, 1.0 });
constant spvUnsafeArray<float, 3> _139 = spvUnsafeArray<float, 3>({ 1.0, 2.0, 1.0 });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int3 pos = int3(gl_GlobalInvocationID);
    bool _31 = any(pos.xy >= params.grid_size);
    bool _41;
    if (!_31)
    {
        _41 = pos.z >= 32;
    }
    else
    {
        _41 = _31;
    }
    if (_41)
    {
        return;
    }
    float2 sum = float2(0.0);
    for (int z = -1; z <= 1; z++)
    {
        int sz = pos.z + z;
        if ((sz < 0) || (sz >= 32))
        {
            continue;
        }
        for (int y = -2; y <= 2; y++)
        {
            for (int x = -2; x <= 2; x++)
            {
                int2 s = clamp(pos.xy + int2(x, y), int2(0), params.grid_size - int2(1));
                sum += (spvDescriptorSet0.source_grid.read(uint3(int3(s, sz))).xy * ((_123[x + 2] * _123[y + 2]) * _139[z + 1]));
            }
        }
    }
    spvDescriptorSet1.dest_grid.write(float4(sum / float2(1024.0), 0.0, 0.0), uint3(pos));
}

