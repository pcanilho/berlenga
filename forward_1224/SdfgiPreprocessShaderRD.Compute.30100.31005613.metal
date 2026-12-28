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

constant spvUnsafeArray<int3, 27> _266 = spvUnsafeArray<int3, 27>({ int3(-1), int3(-1, -1, 0), int3(-1, -1, 1), int3(-1, 0, -1), int3(-1, 0, 0), int3(-1, 0, 1), int3(-1, 1, -1), int3(-1, 1, 0), int3(-1, 1, 1), int3(0, -1, -1), int3(0, -1, 0), int3(0, -1, 1), int3(0, 0, -1), int3(0), int3(0, 0, 1), int3(0, 1, -1), int3(0, 1, 0), int3(0, 1, 1), int3(1, -1, -1), int3(1, -1, 0), int3(1, -1, 1), int3(1, 0, -1), int3(1, 0, 0), int3(1, 0, 1), int3(1, 1, -1), int3(1, 1, 0), int3(1) });

static inline __attribute__((always_inline))
void group_store(thread const int3& p_pos, thread const uint4& p_value, threadgroup spvUnsafeArray<uint4, 1000>& group_positions)
{
    uint offset = uint((((p_pos.z * 10) * 10) + (p_pos.y * 10)) + p_pos.x);
    group_positions[offset] = p_value;
}

static inline __attribute__((always_inline))
uint4 group_load(thread const int3& p_pos, threadgroup spvUnsafeArray<uint4, 1000>& group_positions)
{
    uint offset = uint((((p_pos.z * 10) * 10) + (p_pos.y * 10)) + p_pos.x);
    return group_positions[offset];
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<uint4, 1000> group_positions;
    int3 group_offset = spvSMod(int3(gl_WorkGroupID), int3(params.step_size));
    int3 group_pos = group_offset + ((int3(gl_WorkGroupID) / int3(params.step_size)) * int3(8 * params.step_size));
    if (all(int3(gl_LocalInvocationID) < int3(5)))
    {
        int3 base_pos = int3(gl_LocalInvocationID) * int3(2);
        uint4 q;
        for (uint i = 0u; i < 8u; i++)
        {
            int3 load_pos = base_pos + ((int3(int(i)) >> int3(0, 1, 2)) & int3(1));
            int3 load_global_pos = group_pos + ((load_pos - int3(1)) * int3(params.step_size));
            bool _146 = all(load_global_pos >= int3(0));
            bool _155;
            if (_146)
            {
                _155 = all(load_global_pos < int3(params.grid_size));
            }
            else
            {
                _155 = _146;
            }
            if (_155)
            {
                q = spvDescriptorSet0.src_positions.read(uint3(load_global_pos));
            }
            else
            {
                q = uint4(0u);
            }
            int3 param = load_pos;
            uint4 param_1 = q;
            group_store(param, param_1, group_positions);
        }
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    int3 global_pos = group_pos + (int3(gl_LocalInvocationID) * int3(params.step_size));
    bool _187 = any(global_pos < int3(0));
    bool _197;
    if (!_187)
    {
        _197 = any(global_pos >= int3(params.grid_size));
    }
    else
    {
        _197 = _187;
    }
    if (_197)
    {
        return;
    }
    int3 local_pos = int3(gl_LocalInvocationID) + int3(1);
    uint4 closest = uint4(0u);
    float closest_dist = 0.0;
    float3 posf = float3(global_pos);
    if (params.half_size != 0u)
    {
        posf = (posf * 2.0) + float3(0.5);
    }
    for (uint i_1 = 0u; i_1 < 27u; i_1++)
    {
        int3 param_2 = local_pos + _266[i_1];
        uint4 point = group_load(param_2, group_positions);
        if (point.w == 0u)
        {
            continue;
        }
        float dist = distance(posf, float3(point.xyz));
        if ((closest.w == 0u) || (dist < closest_dist))
        {
            closest = point;
            closest_dist = dist;
        }
    }
    spvDescriptorSet0.dst_positions.write(closest, uint3(global_pos));
}

