#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 size;
    float z_far;
    float z_near;
    uint orthogonal;
    float blur_size;
    float blur_scale;
    int blur_steps;
    uint blur_near_active;
    float blur_near_begin;
    float blur_near_end;
    uint blur_far_active;
    float blur_far_begin;
    float blur_far_end;
    uint second_pass;
    uint half_size;
    uint use_jitter;
    float jitter_seed;
    uint use_physical_near;
    uint use_physical_far;
    float blur_size_near;
    float blur_size_far;
    float depth_uv_scale_x;
    float depth_uv_scale_y;
    float depth_share_x;
    float depth_share_y;
    float pad1;
    float pad2;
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

