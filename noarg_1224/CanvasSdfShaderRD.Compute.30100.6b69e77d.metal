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

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> src_pixels [[texture(0)]], texture2d<int, access::write> dst_process [[texture(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.size))
    {
        return;
    }
    bool solid = src_pixels.read(uint2(pos)).x > 0.5;
    dst_process.write(solid ? int4(-32767, -32767, 0, 0) : int4(32767, 32767, 0, 0), uint2(pos));
}

