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
    float4 sdf_buf [[color(0)]];
};

fragment main0_out main0()
{
    main0_out out = {};
    float sdf_buf = {};
    sdf_buf = 1.0;
    out.sdf_buf.x = sdf_buf;
    return out;
}

