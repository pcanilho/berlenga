#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct TexBlitData
{
    float2 offset;
    float2 size;
    float4 modulate;
    float2 pad;
    int convert_to_srgb;
    float time;
};

struct main0_out
{
    float4 out_color0 [[color(0)]];
};

struct main0_in
{
    float2 uv [[user(locn0)]];
};

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread float3& color)
{
    color = fast::clamp(color, float3(0.0), float3(1.0));
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

fragment main0_out main0(main0_in in [[stage_in]], constant TexBlitData& data [[buffer(0)]], texture2d<float> source0 [[texture(0)]], texture2d<float> source1 [[texture(1)]], texture2d<float> source2 [[texture(2)]], texture2d<float> source3 [[texture(3)]], sampler SAMPLER_NEAREST_CLAMP [[sampler(0)]])
{
    main0_out out = {};
    float4 color0 = float4(0.0, 0.0, 0.0, 1.0);
    float4 color1 = float4(0.0, 0.0, 0.0, 1.0);
    float4 color2 = float4(0.0, 0.0, 0.0, 1.0);
    float4 color3 = float4(0.0, 0.0, 0.0, 1.0);
    color0 = source0.sample(SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    color1 = source1.sample(SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    color2 = source2.sample(SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    color3 = source3.sample(SAMPLER_NEAREST_CLAMP, in.uv) * data.modulate;
    out.out_color0 = color0;
    if ((uint(data.convert_to_srgb) & 1u) != 0u)
    {
        float3 param = out.out_color0.xyz;
        float3 _117 = linear_to_srgb(param);
        out.out_color0.x = _117.x;
        out.out_color0.y = _117.y;
        out.out_color0.z = _117.z;
    }
    return out;
}

