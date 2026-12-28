#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float4 color_interp [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    out.frag_color = in.color_interp;
    int x = spvSMod(int(gl_FragCoord.x), 4);
    int y = spvSMod(int(gl_FragCoord.y), 4);
    int index = x + (y * 4);
    float limit = 0.0;
    if (x < 8)
    {
        if (index == 0)
        {
            limit = 0.0625;
        }
        if (index == 1)
        {
            limit = 0.5625;
        }
        if (index == 2)
        {
            limit = 0.1875;
        }
        if (index == 3)
        {
            limit = 0.6875;
        }
        if (index == 4)
        {
            limit = 0.8125;
        }
        if (index == 5)
        {
            limit = 0.3125;
        }
        if (index == 6)
        {
            limit = 0.9375;
        }
        if (index == 7)
        {
            limit = 0.4375;
        }
        if (index == 8)
        {
            limit = 0.25;
        }
        if (index == 9)
        {
            limit = 0.75;
        }
        if (index == 10)
        {
            limit = 0.125;
        }
        if (index == 11)
        {
            limit = 0.625;
        }
        if (index == 12)
        {
            limit = 1.0;
        }
        if (index == 13)
        {
            limit = 0.5;
        }
        if (index == 14)
        {
            limit = 0.875;
        }
        if (index == 15)
        {
            limit = 0.375;
        }
    }
    if (out.frag_color.w < limit)
    {
        discard_fragment();
    }
    return out;
}

