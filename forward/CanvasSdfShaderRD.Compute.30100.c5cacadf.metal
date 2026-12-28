#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 size;
    int stride;
    int shift;
    int2 base_size;
    uint2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> src_pixels [[id(0)]];
    texture2d<float, access::write> dst_sdf [[id(1)]];
    texture2d<int> src_process [[id(2)]];
    texture2d<int, access::write> dst_process [[id(3)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.size))
    {
        return;
    }
    int s = 1 << params.shift;
    int2 base = pos << int2(params.shift);
    int2 center = base + int2(params.shift);
    int2 rel = int2(32767);
    float d = 100000002004087734272.0;
    int found = 0;
    int solid_found = 0;
    for (int i = 0; i < s; i++)
    {
        for (int j = 0; j < s; j++)
        {
            int2 src_pos = base + int2(i, j);
            if (any(src_pos >= params.base_size))
            {
                continue;
            }
            bool solid = spvDescriptorSet0.src_pixels.read(uint2(src_pos)).x > 0.5;
            if (solid)
            {
                float dist = length(float2(src_pos - center));
                if (dist < d)
                {
                    d = dist;
                    rel = src_pos;
                }
                solid_found++;
            }
            found++;
        }
    }
    if (solid_found == found)
    {
        rel = int2(-32767);
    }
    spvDescriptorSet0.dst_process.write(int4(rel, 0, 0), uint2(pos));
}

