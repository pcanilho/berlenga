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

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float, access::write> dst_sdf [[texture(1)]], texture2d<int> src_process [[texture(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.size))
    {
        return;
    }
    int2 base = pos << int2(params.shift);
    int2 center = base + int2(params.shift);
    int2 rel = src_process.read(uint2(pos)).xy;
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
    dst_sdf.write(float4(d), uint2(pos));
}

