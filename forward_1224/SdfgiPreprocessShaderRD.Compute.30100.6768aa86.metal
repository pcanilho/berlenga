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

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Params
{
    int3 scroll;
    int grid_size;
    int3 probe_offset;
    int step_size;
    uint half_size;
    uint occlusion_index;
    int cascade;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    texture3d<uint> src_color [[id(0)]];
    texture3d<uint, access::write> dst_positions [[id(1)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int3 pos = int3(gl_GlobalInvocationID);
    int3 base_pos = pos * int3(2);
    int closest_count = 0;
    spvUnsafeArray<uint4, 8> closest;
    for (uint i = 0u; i < 8u; i++)
    {
        int3 src_pos = base_pos + ((int3(int(i)) >> int3(0, 1, 2)) & int3(1));
        uint c = spvDescriptorSet0.src_color.read(uint3(src_pos)).x;
        if ((c & 1u) != 0u)
        {
            uint4 v = uint4(uint3(src_pos), 255u);
            closest[closest_count] = v;
            closest_count++;
        }
    }
    if (closest_count == 0)
    {
        spvDescriptorSet0.dst_positions.write(uint4(0u), uint3(pos));
    }
    else
    {
        int3 indexv = (pos & int3(1)) * int3(1, 2, 4);
        int index = spvSMod((indexv.x | indexv.y) | indexv.z, closest_count);
        spvDescriptorSet0.dst_positions.write(closest[index], uint3(pos));
    }
}

