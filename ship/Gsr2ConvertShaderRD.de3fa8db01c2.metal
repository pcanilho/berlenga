#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 reprojection;
    float2 texel_size;
    float2 part_texel_size;
    int2 part_max;
    float depth_separation;
    uint same_camera;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
    texture2d<float> source_motion [[id(2)]];
    sampler source_motionSmplr [[id(3)]];
};

struct main0_out
{
    float4 frag_motion [[color(0)]];
};

static inline __attribute__((always_inline))
float2 camera_motion(thread const float2& p_uv, thread const float& p_depth, constant Params& params)
{
    if (params.same_camera != 0u)
    {
        return float2(0.0);
    }
    float4 previous = params.reprojection * float4(p_uv, p_depth, 1.0);
    return (previous.xy / float2(previous.w)) - p_uv;
}

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 frag_motion = {};
    int2 pixel = int2(gl_FragCoord.xy);
    float2 uv = gl_FragCoord.xy * params.part_texel_size;
    float2 motion = spvDescriptorSet0.source_motion.read(uint2(pixel), 0).xy;
    if (motion.x <= (-1.0))
    {
        float2 param = uv;
        float param_1 = spvDescriptorSet0.source_depth.read(uint2(pixel), 0).x;
        motion = camera_motion(param, param_1, params);
    }
    frag_motion = motion;
    out.frag_motion.xy = frag_motion;
    return out;
}

