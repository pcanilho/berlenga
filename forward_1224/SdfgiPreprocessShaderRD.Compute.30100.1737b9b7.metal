#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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
    uint c = spvDescriptorSet0.src_color.read(uint3(pos)).x;
    uint4 v;
    if ((c & 1u) != 0u)
    {
        uint3 _37 = uint3(pos);
        v.x = _37.x;
        v.y = _37.y;
        v.z = _37.z;
        v.w = 255u;
    }
    else
    {
        v.x = 0u;
        v.y = 0u;
        v.z = 0u;
        v.w = 0u;
    }
    spvDescriptorSet0.dst_positions.write(v, uint3(pos));
}

