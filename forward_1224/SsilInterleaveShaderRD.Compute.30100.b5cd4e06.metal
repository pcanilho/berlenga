#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float inv_sharpness;
    uint size_modifier;
    float2 pixel_size;
    float2 part_uv_max;
    float2 pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d_array<float> source_texture [[id(0)]];
    sampler source_textureSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d_array<float> source_edges [[id(0)]];
};

static inline __attribute__((always_inline))
float2 part_clamp_uv(thread const float2& p_uv, constant Params& params)
{
    float2 _26;
    if (params.part_uv_max.x < 1.5)
    {
        _26 = fast::min(p_uv, params.part_uv_max);
    }
    else
    {
        _26 = p_uv;
    }
    return _26;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    if (any(ssC >= int2(float2(1.0) / params.pixel_size)))
    {
        return;
    }
    float2 uv = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) * params.pixel_size;
    float2 param = uv;
    float3 _88 = float3(part_clamp_uv(param, params), 0.0);
    float4 a = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _88.xy, uint(rint(_88.z)), level(0.0));
    float2 param_1 = uv;
    float3 _97 = float3(part_clamp_uv(param_1, params), 1.0);
    float4 b = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _97.xy, uint(rint(_97.z)), level(0.0));
    float2 param_2 = uv;
    float3 _107 = float3(part_clamp_uv(param_2, params), 2.0);
    float4 c = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _107.xy, uint(rint(_107.z)), level(0.0));
    float2 param_3 = uv;
    float3 _117 = float3(part_clamp_uv(param_3, params), 3.0);
    float4 d = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _117.xy, uint(rint(_117.z)), level(0.0));
    float4 avg = (((a + b) + c) + d) * 0.25;
    spvDescriptorSet0.dest_image.write(avg, uint2(int2(gl_GlobalInvocationID.xy)));
}

