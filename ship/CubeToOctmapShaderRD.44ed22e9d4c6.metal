#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float border_size;
    uint pad1;
    uint pad2;
    uint pad3;
};

struct spvDescriptorSetBuffer0
{
    texturecube<float> source_cube [[id(0)]];
    sampler source_cubeSmplr [[id(1)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _46 = v;
    float3 _51 = v;
    float2 _53 = _51.xy + ((-sign(_46.xy)) * t);
    v.x = _53.x;
    v.y = _53.y;
    return fast::normalize(v);
}

static inline __attribute__((always_inline))
float3 oct_to_vec3_with_border(thread float2& uv, thread const float& border_size)
{
    uv = (uv - float2(0.5)) * (2.0 / border_size);
    float2 mask = step(float2(1.0), abs(uv));
    uv = (fast::clamp(uv, float2(-1.0), float2(1.0)) * 2.0) - uv;
    uv = mix(uv, -uv, mask.yx);
    float2 param = uv;
    return oct_to_vec3(param);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 param = (in.uv_interp * 0.5) + float2(0.5);
    float param_1 = params.border_size;
    float3 _111 = oct_to_vec3_with_border(param, param_1);
    float3 dir = _111;
    out.frag_color = float4(spvDescriptorSet0.source_cube.sample(spvDescriptorSet0.source_cubeSmplr, dir).xyz, 1.0);
    return out;
}

