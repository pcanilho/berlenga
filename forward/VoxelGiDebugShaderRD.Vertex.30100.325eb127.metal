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

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Params
{
    float4x4 projection;
    uint cell_offset;
    float dynamic_range;
    float alpha;
    uint level0;
    packed_int3 bounds;
    uint pad;
};

struct CellData
{
    uint position;
    uint albedo;
    uint emission;
    uint normal;
};

struct CellDataBuffer
{
    CellData data[1];
};

struct spvDescriptorSetBuffer0
{
    const device CellDataBuffer* cell_data [[id(0)]];
    texture3d<float> color_tex [[id(1)]];
    sampler tex_sampler [[id(2)]];
};

constant spvUnsafeArray<float3, 36> _23 = spvUnsafeArray<float3, 36>({ float3(-1.0), float3(-1.0, -1.0, 1.0), float3(-1.0, 1.0, 1.0), float3(1.0, 1.0, -1.0), float3(-1.0), float3(-1.0, 1.0, -1.0), float3(1.0, -1.0, 1.0), float3(-1.0), float3(1.0, -1.0, -1.0), float3(1.0, 1.0, -1.0), float3(1.0, -1.0, -1.0), float3(-1.0), float3(-1.0), float3(-1.0, 1.0, 1.0), float3(-1.0, 1.0, -1.0), float3(1.0, -1.0, 1.0), float3(-1.0, -1.0, 1.0), float3(-1.0), float3(-1.0, 1.0, 1.0), float3(-1.0, -1.0, 1.0), float3(1.0, -1.0, 1.0), float3(1.0), float3(1.0, -1.0, -1.0), float3(1.0, 1.0, -1.0), float3(1.0, -1.0, -1.0), float3(1.0), float3(1.0, -1.0, 1.0), float3(1.0), float3(1.0, 1.0, -1.0), float3(-1.0, 1.0, -1.0), float3(1.0), float3(-1.0, 1.0, -1.0), float3(-1.0, 1.0, 1.0), float3(1.0), float3(-1.0, 1.0, 1.0), float3(1.0, -1.0, 1.0) });

struct main0_out
{
    float4 color_interp [[user(locn0)]];
    float4 gl_Position [[position]];
};

vertex main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint gl_VertexIndex [[vertex_id]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    float3 vertex0 = (_23[int(gl_VertexIndex)] * 0.5) + float3(0.5);
    uint3 posu = uint3(uint(spvSMod(int(gl_InstanceIndex), params.bounds[0u])), uint(spvSMod(int(gl_InstanceIndex) / params.bounds[0u], params.bounds[1u])), uint(int(gl_InstanceIndex) / (params.bounds[1u] * params.bounds[0u])));
    out.color_interp = spvDescriptorSet0.color_tex.read(uint3(int3(posu)), int(params.level0));
    float scale = float(1 << int(params.level0));
    out.gl_Position = params.projection * float4((float3(posu) + vertex0) * scale, 1.0);
    if (out.color_interp.w == 0.0)
    {
        out.gl_Position = float4(0.0);
    }
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

