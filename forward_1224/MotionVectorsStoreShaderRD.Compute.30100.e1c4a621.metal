#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 reprojection_matrix;
    float2 resolution;
    uint pad[2];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> depth_buffer [[id(0)]];
    sampler depth_bufferSmplr [[id(1)]];
    texture2d<float, access::write> velocity_buffer [[id(2)]];
};

static inline __attribute__((always_inline))
float2 derive_motion_vector(thread const float2& uv, thread const float& depth, thread const float4x4& reprojection_matrix)
{
    float4 previous_pos_ndc = reprojection_matrix * float4((uv * 2.0) - float2(1.0), (depth * 2.0) - 1.0, 1.0);
    return (float2(0.5) + ((previous_pos_ndc.xy / float2(previous_pos_ndc.w)) * 0.5)) - uv;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    if (any(float2(gl_GlobalInvocationID.xy) >= params.resolution))
    {
        return;
    }
    int2 pos = int2(gl_GlobalInvocationID.xy);
    float depth = spvDescriptorSet0.depth_buffer.read(uint2(pos), 0).x;
    float2 uv = (float2(pos) + float2(0.5)) / params.resolution;
    float2 param = uv;
    float param_1 = depth;
    float4x4 param_2 = params.reprojection_matrix;
    float2 velocity = derive_motion_vector(param, param_1, param_2);
    spvDescriptorSet0.velocity_buffer.write(float4(velocity, 0.0, 0.0), uint2(pos));
}

