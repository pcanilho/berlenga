#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float2 inv_size;
    float2 pad;
    float2 part_uv_max;
    float2 pad2;
};

struct main0_out
{
    float2 tex_coord [[user(locn0)]];
    float4 offset [[user(locn1)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(constant Params& params [[buffer(2)]], uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    float2 vertex_base;
    if (int(gl_VertexIndex) == 0)
    {
        vertex_base = float2(-1.0);
    }
    else
    {
        if (int(gl_VertexIndex) == 1)
        {
            vertex_base = float2(-1.0, 3.0);
        }
        else
        {
            vertex_base = float2(3.0, -1.0);
        }
    }
    out.gl_Position = float4(vertex_base, 0.0, 1.0);
    out.tex_coord = fast::clamp(vertex_base, float2(0.0), float2(1.0)) * 2.0;
    out.offset = fma(params.inv_size.xyxy, float4(1.0, 0.0, 0.0, 1.0), out.tex_coord.xyxy);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

