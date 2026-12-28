#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct main0_out
{
    float2 uv_interp [[user(locn0)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(uint gl_VertexIndex [[vertex_id]])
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
    out.uv_interp = fast::clamp(vertex_base, float2(0.0), float2(1.0)) * 2.0;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

