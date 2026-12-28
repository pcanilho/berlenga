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
    float4 section;
    float2 pixel_size;
    float luminance_multiplier;
    uint flags;
    float4 color;
};

constant spvUnsafeArray<float2, 4> _19 = spvUnsafeArray<float2, 4>({ float2(0.0), float2(0.0, 1.0), float2(1.0), float2(1.0, 0.0) });

struct main0_out
{
    float2 uv_interp [[user(locn0)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(constant Params& params [[buffer(0)]], uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    out.uv_interp = _19[int(gl_VertexIndex)];
    float2 vpos = out.uv_interp;
    if ((params.flags & 2u) != 0u)
    {
        vpos = params.section.xy + (vpos * params.section.zw);
    }
    out.gl_Position = float4((vpos * 2.0) - float2(1.0), 0.0, 1.0);
    if ((params.flags & 1u) != 0u)
    {
        out.uv_interp.y = 1.0 - out.uv_interp.y;
    }
    if ((params.flags & 256u) != 0u)
    {
        out.uv_interp = params.section.xy + (out.uv_interp * params.section.zw);
    }
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

