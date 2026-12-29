#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Blur
{
    float2 dest_pixel_size;
    float2 source_pixel_size;
    float2 source_part;
    uint flags;
    float glow_level;
    float glow_strength;
    float glow_bloom;
    float glow_hdr_threshold;
    float glow_hdr_scale;
    float glow_exposure;
    float glow_white;
    float glow_luminance_cap;
    float luminance_multiplier;
};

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

