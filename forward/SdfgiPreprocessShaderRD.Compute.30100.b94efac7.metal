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
    texture3d<uint> src_positions_half [[id(1)]];
    texture3d<uint, access::write> dst_positions [[id(2)]];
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
        v = spvDescriptorSet0.src_positions_half.read(uint3((pos >> int3(1))));
        float d = length(float3(int3(v.xyz) - pos));
        int3 vbase = int3(v.xyz - (v.xyz & uint3(1u)));
        for (int i = 0; i < 8; i++)
        {
            int3 bits = (int3(i) >> int3(0, 1, 2)) & int3(1);
            int3 p = vbase + bits;
            float d2 = length(float3(p - pos));
            if (d2 < d)
            {
                uint c2 = spvDescriptorSet0.src_color.read(uint3(p)).x;
                if ((c2 & 1u) != 0u)
                {
                    uint3 _123 = uint3(p);
                    v.x = _123.x;
                    v.y = _123.y;
                    v.z = _123.z;
                    d = d2;
                }
            }
        }
    }
    spvDescriptorSet0.dst_positions.write(v, uint3(pos));
}

