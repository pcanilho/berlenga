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
    uint cell_index = uint(int(gl_InstanceIndex)) + params.cell_offset;
    uint3 posu = uint3((*spvDescriptorSet0.cell_data).data[cell_index].position & 2047u, ((*spvDescriptorSet0.cell_data).data[cell_index].position >> uint(11)) & 1023u, (*spvDescriptorSet0.cell_data).data[cell_index].position >> uint(21));
    float3 _114 = float3(uint3((*spvDescriptorSet0.cell_data).data[cell_index].emission & 511u, ((*spvDescriptorSet0.cell_data).data[cell_index].emission >> uint(9)) & 511u, ((*spvDescriptorSet0.cell_data).data[cell_index].emission >> uint(18)) & 511u)) * powr(2.0, (float((*spvDescriptorSet0.cell_data).data[cell_index].emission >> uint(27)) - 15.0) - 9.0);
    out.color_interp.x = _114.x;
    out.color_interp.y = _114.y;
    out.color_interp.z = _114.z;
    float scale = float(1 << int(params.level0));
    out.gl_Position = params.projection * float4((float3(posu) + vertex0) * scale, 1.0);
    out.color_interp.w = params.alpha;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

