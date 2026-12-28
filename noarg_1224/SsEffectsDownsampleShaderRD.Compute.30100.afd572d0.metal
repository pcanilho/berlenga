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

static inline __attribute__((always_inline))
float screen_space_to_view_space_depth(thread const float& p_depth, constant Params& params)
{
    if (params.orthogonal != 0u)
    {
        float depth = (p_depth * 2.0) - 1.0;
        return (-((depth * (params.z_far - params.z_near)) - (params.z_far + params.z_near))) / 2.0;
    }
    float depth_linearize_mul = params.z_near;
    float depth_linearize_add = params.z_far;
    return depth_linearize_mul / (depth_linearize_add - p_depth);
}

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> source_depth [[texture(0)]], texture2d_array<float, access::write> dest_image0 [[texture(1)]], sampler source_depthSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    float sample_00 = source_depth.read(uint2(int2(int((4u * gl_GlobalInvocationID.x) + 0u), int((4u * gl_GlobalInvocationID.y) + 0u))), 0).x;
    float sample_11 = source_depth.read(uint2(int2(int((4u * gl_GlobalInvocationID.x) + 2u), int((4u * gl_GlobalInvocationID.y) + 2u))), 0).x;
    float param = sample_00;
    sample_00 = screen_space_to_view_space_depth(param, params);
    float param_1 = sample_11;
    sample_11 = screen_space_to_view_space_depth(param_1, params);
    int3 _128 = int3(int2(gl_GlobalInvocationID.xy), 0);
    dest_image0.write(float4(sample_00), uint2(_128.xy), uint(_128.z));
    int3 _137 = int3(int2(gl_GlobalInvocationID.xy), 3);
    dest_image0.write(float4(sample_11), uint2(_137.xy), uint(_137.z));
}

