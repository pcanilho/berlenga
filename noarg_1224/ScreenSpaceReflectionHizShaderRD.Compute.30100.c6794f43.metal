#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int2 pad;
};

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> source [[texture(0)]], texture2d<float, access::write> dest [[texture(1)]], sampler sourceSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pixel_pos = int2(gl_GlobalInvocationID.xy);
    if (any(pixel_pos >= params.screen_size))
    {
        return;
    }
    float depth = source.read(uint2(((pixel_pos * int2(2)) + int2(0))), 0).x;
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(1, 0))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(0, 1))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(1))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(2, 0))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(2, 1))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(0, 2))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(1, 2))), 0).x);
    depth = fast::max(depth, source.read(uint2(((pixel_pos * int2(2)) + int2(2))), 0).x);
    dest.write(float4(depth, 0.0, 0.0, 0.0), uint2(pixel_pos));
}

