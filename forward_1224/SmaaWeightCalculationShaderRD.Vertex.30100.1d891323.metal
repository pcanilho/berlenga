#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

struct Params
{
    float2 inv_size;
    int2 size;
    float4 subsample_indices;
    float2 part_uv_max;
    float2 pad;
};

struct main0_out
{
    float2 tex_coord [[user(locn0)]];
    float2 pix_coord [[user(locn1)]];
    float4 offset_0 [[user(locn2)]];
    float4 offset_1 [[user(locn3)]];
    float4 offset_2 [[user(locn4)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(constant Params& params [[buffer(2)]], uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    spvUnsafeArray<float4, 3> offset = {};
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
    out.pix_coord = out.tex_coord * float2(params.size);
    offset[0] = fma(params.inv_size.xyxy, float4(-0.25, -0.125, 1.25, -0.125), out.tex_coord.xyxy);
    offset[1] = fma(params.inv_size.xyxy, float4(-0.125, -0.25, -0.125, 1.25), out.tex_coord.xyxy);
    offset[2] = fma(params.inv_size.xxyy, float4(-64.0, 64.0, -64.0, 64.0), float4(offset[0].xz, offset[1].yw));
    out.offset_0 = offset[0];
    out.offset_1 = offset[1];
    out.offset_2 = offset[2];
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

