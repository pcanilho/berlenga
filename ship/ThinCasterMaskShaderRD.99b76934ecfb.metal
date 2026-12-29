#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct main0_out
{
    float4 mask_output [[color(0)]];
};

fragment main0_out main0()
{
    main0_out out = {};
    float mask_output = {};
    mask_output = 1.0;
    out.mask_output.x = mask_output;
    return out;
}

