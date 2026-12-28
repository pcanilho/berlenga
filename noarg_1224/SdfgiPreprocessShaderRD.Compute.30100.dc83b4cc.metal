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

kernel void main0(texture3d<uint> src_color [[texture(0)]], texture3d<uint, access::write> dst_positions [[texture(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int3 pos = int3(gl_GlobalInvocationID);
    uint c = src_color.read(uint3(pos)).x;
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
    dst_positions.write(v, uint3(pos));
}

