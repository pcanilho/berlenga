#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4 section;
    float2 pixel_size;
    float luminance_multiplier;
    uint flags;
    float4 color;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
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
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * 0.94786727428436279296875, float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float ticks = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, in.uv_interp, level(0.0)).x;
    float heat = smoothstep(0.0, params.color.x, ticks);
    float3 _66;
    if (heat < 0.5)
    {
        _66 = mix(float3(0.100000001490116119384765625, 0.89999997615814208984375, 0.20000000298023223876953125), float3(0.100000001490116119384765625, 0.699999988079071044921875, 0.89999997615814208984375), float3(heat * 2.0));
    }
    else
    {
        _66 = mix(float3(0.100000001490116119384765625, 0.699999988079071044921875, 0.89999997615814208984375), float3(0.800000011920928955078125, 0.100000001490116119384765625, 1.0), float3((heat * 2.0) - 1.0));
    }
    float3 tint = _66;
    if ((params.flags & 64u) != 0u)
    {
        float3 param = tint;
        tint = srgb_to_linear(param);
    }
    out.frag_color = float4(tint, params.color.y);
    return out;
}

