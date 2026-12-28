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
    float threshold;
    float reserved;
    float2 part_uv_max;
    float2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> color_tex [[id(0)]];
    sampler color_texSmplr [[id(1)]];
};

struct main0_out
{
    float4 edges [[color(0)]];
};

struct main0_in
{
    float2 tex_coord [[user(locn0)]];
    float4 offset_0 [[user(locn1)]];
    float4 offset_1 [[user(locn2)]];
    float4 offset_2 [[user(locn3)]];
};

static inline __attribute__((always_inline))
float3 read_color(thread const float2& uv, texture2d<float> color_tex, sampler color_texSmplr, constant Params& params)
{
    return color_tex.sample(color_texSmplr, fast::min(uv, params.part_uv_max)).xyz;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 edges = {};
    spvUnsafeArray<float4, 3> offset = {};
    offset[0] = in.offset_0;
    offset[1] = in.offset_1;
    offset[2] = in.offset_2;
    float2 threshold = float2(params.threshold);
    float2 param = in.tex_coord;
    float3 C = read_color(param, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    float2 param_1 = offset[0].xy;
    float3 Cleft = read_color(param_1, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    float3 t = abs(C - Cleft);
    float4 delta;
    delta.x = fast::max(fast::max(t.x, t.y), t.z);
    float2 param_2 = offset[0].zw;
    float3 Ctop = read_color(param_2, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    t = abs(C - Ctop);
    delta.y = fast::max(fast::max(t.x, t.y), t.z);
    edges = step(threshold, delta.xy);
    if (dot(edges, float2(1.0)) == 0.0)
    {
        discard_fragment();
    }
    float2 param_3 = offset[1].xy;
    float3 Cright = read_color(param_3, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    t = abs(C - Cright);
    delta.z = fast::max(fast::max(t.x, t.y), t.z);
    float2 param_4 = offset[1].zw;
    float3 Cbottom = read_color(param_4, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    t = abs(C - Cbottom);
    delta.w = fast::max(fast::max(t.x, t.y), t.z);
    float2 max_delta = fast::max(delta.xy, delta.zw);
    float2 param_5 = offset[2].xy;
    float3 Cleftleft = read_color(param_5, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    t = abs(Cleft - Cleftleft);
    delta.z = fast::max(fast::max(t.x, t.y), t.z);
    float2 param_6 = offset[2].zw;
    float3 Ctoptop = read_color(param_6, spvDescriptorSet0.color_tex, spvDescriptorSet0.color_texSmplr, params);
    t = abs(Ctop - Ctoptop);
    delta.w = fast::max(fast::max(t.x, t.y), t.z);
    max_delta = fast::max(max_delta, delta.zw);
    float final_delta = fast::max(max_delta.x, max_delta.y);
    edges *= step(float2(final_delta), delta.xy * 2.0);
    out.edges.xy = edges;
    return out;
}

