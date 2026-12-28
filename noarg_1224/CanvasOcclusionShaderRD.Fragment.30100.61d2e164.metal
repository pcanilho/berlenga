#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Constants
{
    float4x4 projection;
    float2x4 modelview;
    float2 direction;
    float z_far;
    uint cull_mode;
};

struct main0_out
{
    float4 distance_buf [[color(0)]];
};

struct main0_in
{
    float depth [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant Constants& constants [[buffer(0)]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    float distance_buf = {};
    bool front_facing = gl_FrontFacing;
    if ((constants.cull_mode == 2u) && (!front_facing))
    {
        discard_fragment();
    }
    else
    {
        if ((constants.cull_mode == 1u) && front_facing)
        {
            discard_fragment();
        }
    }
    distance_buf = in.depth / constants.z_far;
    out.distance_buf.x = distance_buf;
    return out;
}

