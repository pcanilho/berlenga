#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
    texture2d<float> source_normal_roughness [[id(2)]];
    sampler source_normal_roughnessSmplr [[id(3)]];
    texture2d<float, access::write> dest_depth [[id(4)]];
    texture2d<float, access::write> dest_normal_roughness [[id(5)]];
};

static inline __attribute__((always_inline))
void get_sample(thread const int2& sample_pos, thread float& depth, thread int2& winner_sample_pos, texture2d<float> source_depth, sampler source_depthSmplr)
{
    float sample_depth = source_depth.read(uint2(sample_pos), 0).x;
    if (depth < sample_depth)
    {
        depth = sample_depth;
        winner_sample_pos = sample_pos;
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pixel_pos = int2(gl_GlobalInvocationID.xy);
    if (any(pixel_pos >= params.screen_size))
    {
        return;
    }
    int2 sample_pos = (pixel_pos * int2(2)) + int2(0);
    float depth = spvDescriptorSet0.source_depth.read(uint2(sample_pos), 0).x;
    int2 param = (pixel_pos * int2(2)) + int2(1, 0);
    float param_1 = depth;
    int2 param_2 = sample_pos;
    get_sample(param, param_1, param_2, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_1;
    sample_pos = param_2;
    int2 param_3 = (pixel_pos * int2(2)) + int2(0, 1);
    float param_4 = depth;
    int2 param_5 = sample_pos;
    get_sample(param_3, param_4, param_5, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_4;
    sample_pos = param_5;
    int2 param_6 = (pixel_pos * int2(2)) + int2(1);
    float param_7 = depth;
    int2 param_8 = sample_pos;
    get_sample(param_6, param_7, param_8, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_7;
    sample_pos = param_8;
    int2 param_9 = (pixel_pos * int2(2)) + int2(2, 0);
    float param_10 = depth;
    int2 param_11 = sample_pos;
    get_sample(param_9, param_10, param_11, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_10;
    sample_pos = param_11;
    int2 param_12 = (pixel_pos * int2(2)) + int2(2, 1);
    float param_13 = depth;
    int2 param_14 = sample_pos;
    get_sample(param_12, param_13, param_14, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_13;
    sample_pos = param_14;
    int2 param_15 = (pixel_pos * int2(2)) + int2(0, 2);
    float param_16 = depth;
    int2 param_17 = sample_pos;
    get_sample(param_15, param_16, param_17, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_16;
    sample_pos = param_17;
    int2 param_18 = (pixel_pos * int2(2)) + int2(1, 2);
    float param_19 = depth;
    int2 param_20 = sample_pos;
    get_sample(param_18, param_19, param_20, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_19;
    sample_pos = param_20;
    int2 param_21 = (pixel_pos * int2(2)) + int2(2);
    float param_22 = depth;
    int2 param_23 = sample_pos;
    get_sample(param_21, param_22, param_23, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    depth = param_22;
    sample_pos = param_23;
    spvDescriptorSet0.dest_depth.write(float4(depth, 0.0, 0.0, 0.0), uint2(pixel_pos));
    spvDescriptorSet0.dest_normal_roughness.write(spvDescriptorSet0.source_normal_roughness.read(uint2(sample_pos), 0), uint2(pixel_pos));
}

