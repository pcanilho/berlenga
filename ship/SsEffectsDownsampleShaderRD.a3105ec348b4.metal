#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float2 pixel_size;
    float z_far;
    float z_near;
    uint orthogonal;
    float radius_sq;
    uint2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d_array<float, access::write> dest_image0 [[id(0)]];
};

static inline __attribute__((always_inline))
float4 screen_space_to_view_space_depth(thread const float4& p_depth, constant Params& params)
{
    if (params.orthogonal != 0u)
    {
        float4 depth = (p_depth * 2.0) - float4(1.0);
        return (-((depth * (params.z_far - params.z_near)) - float4(params.z_far + params.z_near))) / float4(2.0);
    }
    float depth_linearize_mul = params.z_near;
    float depth_linearize_add = params.z_far;
    return float4(depth_linearize_mul) / (float4(depth_linearize_add) - p_depth);
}

static inline __attribute__((always_inline))
void prepare_depths(thread float4& p_samples, thread const uint2& p_tid, constant Params& params, texture2d_array<float, access::write> dest_image0)
{
    float4 param = p_samples;
    p_samples = screen_space_to_view_space_depth(param, params);
    int3 _93 = int3(int2(p_tid), 0);
    dest_image0.write(float4(p_samples.w), uint2(_93.xy), uint(_93.z));
    int3 _103 = int3(int2(p_tid), 1);
    dest_image0.write(float4(p_samples.z), uint2(_103.xy), uint(_103.z));
    int3 _113 = int3(int2(p_tid), 2);
    dest_image0.write(float4(p_samples.x), uint2(_113.xy), uint(_113.z));
    int3 _122 = int3(int2(p_tid), 3);
    dest_image0.write(float4(p_samples.y), uint2(_122.xy), uint(_122.z));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 depth_buffer_coord = int2(4) * int2(gl_GlobalInvocationID.xy);
    int2 output_coord = int2(int3(gl_GlobalInvocationID).xy);
    float2 uv = (float2(depth_buffer_coord) + float2(0.5)) * params.pixel_size;
    float4 samples;
    samples.x = spvDescriptorSet0.source_depth.sample(spvDescriptorSet0.source_depthSmplr, uv, level(0.0), int2(0, 2)).x;
    samples.y = spvDescriptorSet0.source_depth.sample(spvDescriptorSet0.source_depthSmplr, uv, level(0.0), int2(2)).x;
    samples.z = spvDescriptorSet0.source_depth.sample(spvDescriptorSet0.source_depthSmplr, uv, level(0.0), int2(2, 0)).x;
    samples.w = spvDescriptorSet0.source_depth.sample(spvDescriptorSet0.source_depthSmplr, uv, level(0.0), int2(0)).x;
    float4 param = samples;
    uint2 param_1 = gl_GlobalInvocationID.xy;
    prepare_depths(param, param_1, params, spvDescriptorSet1.dest_image0);
}

