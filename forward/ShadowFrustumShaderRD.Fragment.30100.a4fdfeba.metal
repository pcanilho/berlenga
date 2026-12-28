#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Info
{
    float4x4 mvp;
    float4 color;
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

fragment main0_out main0(constant Info& info [[buffer(0)]])
{
    main0_out out = {};
    out.frag_color = info.color;
    return out;
}

