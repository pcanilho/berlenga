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
    texture3d<uint> src_positions [[id(0)]];
    texture3d<uint, access::write> dst_positions [[id(1)]];
};

constant spvUnsafeArray<int3, 26> _131 = spvUnsafeArray<int3, 26>({ int3(-1), int3(-1, -1, 0), int3(-1, -1, 1), int3(-1, 0, -1), int3(-1, 0, 0), int3(-1, 0, 1), int3(-1, 1, -1), int3(-1, 1, 0), int3(-1, 1, 1), int3(0, -1, -1), int3(0, -1, 0), int3(0, -1, 1), int3(0, 0, -1), int3(0, 0, 1), int3(0, 1, -1), int3(0, 1, 0), int3(0, 1, 1), int3(1, -1, -1), int3(1, -1, 0), int3(1, -1, 1), int3(1, 0, -1), int3(1, 0, 0), int3(1, 0, 1), int3(1, 1, -1), int3(1, 1, 0), int3(1) });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int3 pos = int3(gl_GlobalInvocationID);
    float3 posf = float3(pos);
    if (params.half_size != 0u)
    {
        posf = (posf * 2.0) + float3(0.5);
    }
    uint4 p = spvDescriptorSet0.src_positions.read(uint3(pos));
    bool _52 = !(params.half_size != 0u);
    bool _66;
    if (_52)
    {
        _66 = all(p == uint4(uint3(pos), 255u));
    }
    else
    {
        _66 = _52;
    }
    if (_66)
    {
        spvDescriptorSet0.dst_positions.write(p, uint3(pos));
        return;
    }
    float p_dist;
    if (p.w != 0u)
    {
        p_dist = distance(posf, float3(p.xyz));
    }
    else
    {
        p_dist = 0.0;
    }
    for (uint i = 0u; i < 26u; i++)
    {
        int3 ofs = pos + (_131[i] * int3(params.step_size));
        bool _148 = any(ofs < int3(0));
        bool _158;
        if (!_148)
        {
            _158 = any(ofs >= int3(params.grid_size));
        }
        else
        {
            _158 = _148;
        }
        if (_158)
        {
            continue;
        }
        uint4 q = spvDescriptorSet0.src_positions.read(uint3(ofs));
        if (q.w == 0u)
        {
            continue;
        }
        float q_dist = distance(posf, float3(q.xyz));
        if ((p.w == 0u) || (q_dist < p_dist))
        {
            p = q;
            p_dist = q_dist;
        }
    }
    spvDescriptorSet0.dst_positions.write(p, uint3(pos));
}

