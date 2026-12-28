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

kernel void main0(const device DispatchData& __restrict dispatch_data [[buffer(0)]], const device ProcessVoxels& __restrict src_process_voxels [[buffer(1)]], constant Params& params [[buffer(2)]], texture3d<uint, access::write> dst_albedo [[texture(0)]], texture3d<uint, access::write> dst_facing [[texture(1)]], texture3d<uint, access::write> dst_light [[texture(2)]], texture3d<uint, access::write> dst_light_aniso [[texture(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int index = int(gl_GlobalInvocationID.x);
    if (uint(index) >= dispatch_data.total_count)
    {
        return;
    }
    int3 read_pos = (int3(int(src_process_voxels.data[index].position)) >> int3(0, 7, 14)) & int3(127);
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
    uint albedo = ((src_process_voxels.data[index].albedo & 32767u) << uint(1)) | 1u;
    dst_albedo.write(uint4(albedo), uint3(write_pos));
    uint facing = (src_process_voxels.data[index].albedo >> uint(15)) & 63u;
    dst_facing.write(uint4(facing), uint3(write_pos));
    uint light = src_process_voxels.data[index].light & 1073741823u;
    dst_light.write(uint4(light), uint3(write_pos));
    uint light_aniso = src_process_voxels.data[index].light_aniso & 1073741823u;
    dst_light_aniso.write(uint4(light_aniso), uint3(write_pos));
}

