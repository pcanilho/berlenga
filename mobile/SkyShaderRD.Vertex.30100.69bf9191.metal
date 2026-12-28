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
    float3x3 orientation;
    float4 projection;
    float3 position;
    float time;
    float2 pad;
    float luminance_multiplier;
    float brightness_multiplier;
    float res_luminance_multiplier;
    uint float_color_dither;
    float2 half_res_jitter;
};

constant spvUnsafeArray<float2, 3> _20 = spvUnsafeArray<float2, 3>({ float2(-1.0, -3.0), float2(-1.0, 1.0), float2(3.0, 1.0) });

struct main0_out
{
    float2 uv_interp [[user(locn0)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    out.uv_interp = _20[int(gl_VertexIndex)];
    out.gl_Position = float4(out.uv_interp, 0.0, 1.0);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

