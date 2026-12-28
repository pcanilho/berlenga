#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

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

struct ProcessVoxel
{
    uint position;
    uint albedo;
    uint light;
    uint light_aniso;
};

struct DispatchData
{
    uint x;
    uint y;
    uint z;
    uint total_count;
};

struct ProcessVoxel_1
{
    uint position;
    uint albedo;
    uint light;
    uint light_aniso;
};

struct ProcessVoxels
{
    ProcessVoxel_1 data[1];
};

struct spvDescriptorSetBuffer0
{
    texture3d<uint> src_positions [[id(0)]];
    texture3d<uint> src_albedo [[id(1)]];
    array<texture3d<float>, 8> src_occlusion [[id(2)]];
    texture3d<uint> src_light [[id(10)]];
    texture3d<uint> src_light_aniso [[id(11)]];
    texture3d<uint> src_facing [[id(12)]];
    texture3d<float, access::write> dst_sdf [[id(13)]];
    texture3d<uint, access::write> dst_occlusion [[id(14)]];
    device DispatchData* __restrict dispatch_data [[id(15)]];
    device ProcessVoxels* __restrict dst_process_voxels [[id(16)]];
};

constant spvUnsafeArray<uint, 8> _106 = spvUnsafeArray<uint, 8>({ 12u, 8u, 4u, 0u, 28u, 24u, 20u, 16u });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    threadgroup uint store_position_count;
    threadgroup spvUnsafeArray<ProcessVoxel, 64> store_positions;
    threadgroup uint store_from_index;
    int3 local = int3(gl_LocalInvocationID);
    int3 pos = int3(gl_GlobalInvocationID);
    uint4 p = spvDescriptorSet0.src_positions.read(uint3(pos));
    bool solid = false;
    float d;
    if (all(int3(p.xyz) == pos))
    {
        d = 0.0;
        solid = true;
    }
    else
    {
        d = 1.0 + length(float3(p.xyz) - float3(pos));
    }
    d /= 255.0;
    spvDescriptorSet0.dst_sdf.write(float4(d), uint3(pos));
    uint occlusion = 0u;
    for (int i = 0; i < 8; i++)
    {
        float occ = spvDescriptorSet0.src_occlusion[i].read(uint3(pos)).x;
        occlusion |= (uint(fast::clamp(occ * 15.0, 0.0, 15.0)) << _106[i]);
    }
    int3 occ_pos = pos;
    occ_pos.z += (params.cascade * params.grid_size);
    spvDescriptorSet0.dst_occlusion.write(uint4(occlusion & 65535u), uint3(occ_pos));
    occ_pos.x += params.grid_size;
    spvDescriptorSet0.dst_occlusion.write(uint4(occlusion >> uint(16)), uint3(occ_pos));
    if (all(local == int3(0)))
    {
        store_position_count = 0u;
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    if (solid)
    {
        uint _171 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&store_position_count, 1u, memory_order_relaxed);
        uint index = _171;
        store_positions[index].position = uint((pos.x | (pos.y << 7)) | (pos.z << 14));
        uint bit_index = 0u;
        uint neighbour_bits = 0u;
        for (int i_1 = -1; i_1 <= 1; i_1++)
        {
            for (int j = -1; j <= 1; j++)
            {
                for (int k = -1; k <= 1; k++)
                {
                    if (((i_1 == 0) && (j == 0)) && (k == 0))
                    {
                        continue;
                    }
                    int3 npos = pos + int3(i_1, j, k);
                    bool _239 = all(npos >= int3(0));
                    bool _248;
                    if (_239)
                    {
                        _248 = all(npos < int3(params.grid_size));
                    }
                    else
                    {
                        _248 = _239;
                    }
                    if (_248)
                    {
                        p = spvDescriptorSet0.src_positions.read(uint3(npos));
                        if (all(int3(p.xyz) == pos))
                        {
                            neighbour_bits |= uint(1 << int(bit_index));
                        }
                    }
                    bit_index++;
                }
            }
        }
        uint rgb = spvDescriptorSet0.src_albedo.read(uint3(pos)).x;
        uint facing = spvDescriptorSet0.src_facing.read(uint3(pos)).x;
        store_positions[index].albedo = rgb >> uint(1);
        store_positions[index].albedo |= ((facing & 63u) << uint(15));
        store_positions[index].albedo |= (neighbour_bits << uint(21));
        store_positions[index].position |= ((neighbour_bits >> uint(11)) << uint(21));
        store_positions[index].light = spvDescriptorSet0.src_light.read(uint3(pos)).x;
        store_positions[index].light_aniso = spvDescriptorSet0.src_light_aniso.read(uint3(pos)).x;
        store_positions[index].light |= ((neighbour_bits >> uint(22)) << uint(30));
        store_positions[index].light_aniso |= ((neighbour_bits >> uint(24)) << uint(30));
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    bool _357 = all(local == int3(0));
    bool _362;
    if (_357)
    {
        _362 = store_position_count > 0u;
    }
    else
    {
        _362 = _357;
    }
    if (_362)
    {
        uint _372 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.dispatch_data).total_count, store_position_count, memory_order_relaxed);
        store_from_index = _372;
        uint group_count = (((store_from_index + store_position_count) - 1u) / 64u) + 1u;
        uint _382 = atomic_fetch_max_explicit((device atomic_uint*)&(*spvDescriptorSet0.dispatch_data).x, group_count, memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    uint read_index = uint((((local.z * 4) * 4) + (local.y * 4)) + local.x);
    uint write_index = store_from_index + read_index;
    if (read_index < store_position_count)
    {
        ProcessVoxel_1 _418;
        _418.position = store_positions[read_index].position;
        _418.albedo = store_positions[read_index].albedo;
        _418.light = store_positions[read_index].light;
        _418.light_aniso = store_positions[read_index].light_aniso;
        (*spvDescriptorSet0.dst_process_voxels).data[write_index] = _418;
    }
    if (all(pos == int3(0)))
    {
        (*spvDescriptorSet0.dispatch_data).y = 1u;
        (*spvDescriptorSet0.dispatch_data).z = 1u;
    }
}

