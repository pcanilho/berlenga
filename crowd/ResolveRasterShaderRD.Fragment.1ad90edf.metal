#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 pad;
    int sample_count;
    int pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d_ms<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

struct main0_out
{
    float4 out_depth [[color(0)]];
};

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float out_depth = {};
    int2 pos = int2(gl_FragCoord.xy);
    float depth_avg = 0.0;
    for (int i = 0; i < params.sample_count; i++)
    {
        depth_avg += spvDescriptorSet0.source_depth.read(uint2(pos), i).x;
    }
    depth_avg /= float(params.sample_count);
    out_depth = depth_avg;
    out.out_depth.x = out_depth;
    return out;
}

