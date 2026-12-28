#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct DispatchData
{
    uint x;
    uint y;
    uint z;
    uint total_count;
};

struct ProcessVoxel
{
    uint position;
    uint albedo;
    uint light;
    uint light_aniso;
};

struct ProcessVoxels
{
    ProcessVoxel data[1];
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
    texture3d<uint, access::write> dst_albedo [[id(0)]];
    texture3d<uint, access::write> dst_facing [[id(1)]];
    texture3d<uint, access::write> dst_light [[id(2)]];
    texture3d<uint, access::write> dst_light_aniso [[id(3)]];
    const device DispatchData* __restrict dispatch_data [[id(4)]];
    const device ProcessVoxels* __restrict src_process_voxels [[id(5)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int index = int(gl_GlobalInvocationID.x);
    if (uint(index) >= (*spvDescriptorSet0.dispatch_data).total_count)
    {
        return;
    }
    int3 read_pos = (int3(int((*spvDescriptorSet0.src_process_voxels).data[index].position)) >> int3(0, 7, 14)) & int3(127);
    int3 write_pos = read_pos + int3(params.scroll);
    bool _66 = any(write_pos < int3(0));
    bool _78;
    if (!_66)
    {
        _78 = any(write_pos >= int3(params.grid_size));
    }
    else
    {
        _78 = _66;
    }
    if (_78)
    {
        return;
    }
    uint albedo = (((*spvDescriptorSet0.src_process_voxels).data[index].albedo & 32767u) << uint(1)) | 1u;
    spvDescriptorSet0.dst_albedo.write(uint4(albedo), uint3(write_pos));
    uint facing = ((*spvDescriptorSet0.src_process_voxels).data[index].albedo >> uint(15)) & 63u;
    spvDescriptorSet0.dst_facing.write(uint4(facing), uint3(write_pos));
    uint light = (*spvDescriptorSet0.src_process_voxels).data[index].light & 1073741823u;
    spvDescriptorSet0.dst_light.write(uint4(light), uint3(write_pos));
    uint light_aniso = (*spvDescriptorSet0.src_process_voxels).data[index].light_aniso & 1073741823u;
    spvDescriptorSet0.dst_light_aniso.write(uint4(light_aniso), uint3(write_pos));
}

