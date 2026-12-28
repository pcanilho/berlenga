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
    int2 base = pos << int2(params.shift);
    int2 center = base + int2(params.shift);
    int2 rel = spvDescriptorSet0.src_process.read(uint2(pos)).xy;
    bool solid = rel.x < 0;
    if (solid)
    {
        rel = (-rel) - int2(1);
    }
    float d = length(float2(rel - center));
    if (solid)
    {
        d = -d;
    }
    d /= 16384.0;
    d = fast::clamp(d, -1.0, 1.0);
    spvDescriptorSet0.dst_sdf.write(float4(d), uint2(pos));
}

