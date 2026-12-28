#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    uint band_power;
    uint sections_in_band;
    uint band_mask;
    float section_arc;
    float3 grid_size;
    uint cascade;
    uint pad;
    float y_mult;
    uint probe_debug_index;
    int probe_axis_size;
};

struct spvDescriptorSetBuffer0
{
    constant void* _m0_pad [[id(0)]];
    texture2d_array<float> lightprobe_texture [[id(1)]];
    sampler linear_sampler [[id(2)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float visibility [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]])
{
    main0_out out = {};
    out.frag_color = float4(float3(1.0, in.visibility, in.visibility), 1.0);
    return out;
}

