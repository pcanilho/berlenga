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

struct Pos
{
    float4 src_rect;
    float4 dst_rect;
    float rotation_sin;
    float rotation_cos;
    float2 eye_center;
    float k1;
    float k2;
    float upscale;
    float aspect_ratio;
    uint layer;
    uint source_is_srgb;
    uint use_debanding;
    uint target_color_space;
    float reference_multiplier;
    float output_max_value;
    uint pad1;
    uint pad2;
};

constant spvUnsafeArray<float2, 4> _53 = spvUnsafeArray<float2, 4>({ float2(0.0), float2(0.0, 1.0), float2(1.0), float2(1.0, 0.0) });

struct main0_out
{
    float2 uv [[user(locn0)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(constant Pos& data [[buffer(0)]], uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    float4x4 swapchain_transform = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    swapchain_transform[0].x = data.rotation_cos;
    swapchain_transform[0].y = -data.rotation_sin;
    swapchain_transform[1].x = data.rotation_sin;
    swapchain_transform[1].y = data.rotation_cos;
    out.uv = data.src_rect.xy + (_53[int(gl_VertexIndex)] * data.src_rect.zw);
    float2 vtx = data.dst_rect.xy + (_53[int(gl_VertexIndex)] * data.dst_rect.zw);
    out.gl_Position = swapchain_transform * float4((vtx * 2.0) - float2(1.0), 0.0, 1.0);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

