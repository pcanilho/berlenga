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
    bool solid = spvDescriptorSet0.src_pixels.read(uint2(pos)).x > 0.5;
    spvDescriptorSet0.dst_process.write(solid ? int4(-32767, -32767, 0, 0) : int4(32767, 32767, 0, 0), uint2(pos));
}

