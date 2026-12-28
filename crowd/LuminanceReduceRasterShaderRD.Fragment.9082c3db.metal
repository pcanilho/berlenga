#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct PushConstant
{
    int2 source_size;
    int2 dest_size;
    float exposure_adjust;
    float min_luminance;
    float max_luminance;
    uint pad1;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_exposure [[id(0)]];
    sampler source_exposureSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> prev_luminance [[id(0)]];
    sampler prev_luminanceSmplr [[id(1)]];
};

struct main0_out
{
    float4 luminance [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant PushConstant& settings [[buffer(2)]])
{
    main0_out out = {};
    float luminance = {};
    int2 dest_pos = int2(in.uv_interp * float2(settings.dest_size));
    int2 src_pos = int2(in.uv_interp * float2(settings.source_size));
    int2 next_pos = ((dest_pos + int2(1)) * settings.source_size) / settings.dest_size;
    next_pos = max(next_pos, (src_pos + int2(1)));
    float3 source_color = float3(0.0);
    for (int i = src_pos.x; i < next_pos.x; i++)
    {
        for (int j = src_pos.y; j < next_pos.y; j++)
        {
            source_color += spvDescriptorSet0.source_exposure.read(uint2(int2(i, j)), 0).xyz;
        }
    }
    source_color /= float3(float((next_pos.x - src_pos.x) * (next_pos.y - src_pos.y)));
    luminance = source_color.x;
    luminance = fast::clamp(luminance, settings.min_luminance, settings.max_luminance);
    float prev_lum = spvDescriptorSet1.prev_luminance.read(uint2(int2(0)), 0).x;
    luminance = prev_lum + ((luminance - prev_lum) * fast::clamp(settings.exposure_adjust, 0.0, 1.0));
    out.luminance.x = luminance;
    return out;
}

