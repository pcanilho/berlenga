#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4 section;
    float2 pixel_size;
    float luminance_multiplier;
    uint flags;
    float4 color;
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

fragment main0_out main0(constant Params& params [[buffer(0)]])
{
    main0_out out = {};
    out.frag_color = params.color;
    return out;
}

