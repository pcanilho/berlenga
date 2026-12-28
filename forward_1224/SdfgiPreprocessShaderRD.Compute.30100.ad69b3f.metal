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
    packed_int3 scroll;
    int grid_size;
    packed_int3 probe_offset;
    int step_size;
    uint half_size;
    uint occlusion_index;
    int cascade;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    array<texture3d<float, access::write>, 8> dst_occlusion [[id(0)]];
    texture3d<uint> src_occlusion [[id(8)]];
};

constant spvUnsafeArray<uint, 8> _109 = spvUnsafeArray<uint, 8>({ 12u, 8u, 4u, 0u, 28u, 24u, 20u, 16u });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int3 pos = int3(gl_GlobalInvocationID);
    if (any(pos >= (int3(params.grid_size) - abs(int3(params.scroll)))))
    {
        return;
    }
    int3 read_pos = pos + max(int3(0), (-int3(params.scroll)));
    int3 write_pos = pos + max(int3(0), int3(params.scroll));
    read_pos.z += (params.cascade * params.grid_size);
    uint occlusion = spvDescriptorSet0.src_occlusion.read(uint3(read_pos)).x;
    read_pos.x += params.grid_size;
    occlusion |= (spvDescriptorSet0.src_occlusion.read(uint3(read_pos)).x << uint(16));
    for (uint i = 0u; i < 8u; i++)
    {
        float o = float((occlusion >> _109[i]) & 15u) / 15.0;
        spvDescriptorSet0.dst_occlusion[i].write(float4(o), uint3(write_pos));
    }
}

