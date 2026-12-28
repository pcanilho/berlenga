#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int2 rendered_half_size;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
    texture2d<float> source_normal_roughness [[id(2)]];
    sampler source_normal_roughnessSmplr [[id(3)]];
    texture2d<float> source_depth_half [[id(4)]];
    sampler source_depth_halfSmplr [[id(5)]];
    texture2d<float> source_normal_roughness_half [[id(6)]];
    sampler source_normal_roughness_halfSmplr [[id(7)]];
    texture2d<float> source_color [[id(8)]];
    sampler source_colorSmplr [[id(9)]];
    texture2d<float> source_mip_level [[id(10)]];
    sampler source_mip_levelSmplr [[id(11)]];
    texture2d<float, access::write> output_color [[id(12)]];
};

static inline __attribute__((always_inline))
void get_sample(thread const float& depth, thread const float3& normal, thread const float& roughness, thread int2& pixel_pos, thread float4& color, thread float& weight, constant Params& params, texture2d<float> source_depth_half, sampler source_depth_halfSmplr, texture2d<float> source_normal_roughness_half, sampler source_normal_roughness_halfSmplr, texture2d<float> source_color, sampler source_colorSmplr, texture2d<float> source_mip_level, sampler source_mip_levelSmplr)
{
    if (params.rendered_half_size.x > 0)
    {
        pixel_pos = min(pixel_pos, (params.rendered_half_size - int2(1)));
    }
    float sample_depth = source_depth_half.read(uint2(pixel_pos), 0).x;
    float4 sample_normal_roughness = source_normal_roughness_half.read(uint2(pixel_pos), 0);
    float3 sample_normal = fast::normalize((sample_normal_roughness.xyz * 2.0) - float3(1.0));
    float sample_roughness = sample_normal_roughness.w;
    if (sample_roughness > 0.5)
    {
        sample_roughness = 1.0 - sample_roughness;
    }
    sample_roughness /= 0.4980392158031463623046875;
    float2 uv = (float2(pixel_pos) + float2(0.5)) / (float2(params.screen_size) * 0.5);
    if (params.rendered_half_size.x > 0)
    {
        uv *= (float2(params.rendered_half_size) / float2(int2(source_color.get_width(), source_color.get_height())));
    }
    float mip_level = source_mip_level.read(uint2(pixel_pos), 0).x * 14.0;
    color = source_color.sample(source_colorSmplr, uv, level(mip_level));
    float4 _125 = color;
    float4 _133 = color;
    float3 _136 = _133.xyz / float3(1.0 - dot(_125.xyz, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
    color.x = _136.x;
    color.y = _136.y;
    color.z = _136.z;
    float depth_diff = abs(depth - sample_depth);
    float weight_depth = exp((-depth_diff) * 2048.0);
    float normal_diff = fast::clamp(1.0 - dot(normal, sample_normal), 0.0, 1.0);
    float weight_normal = exp((-normal_diff) * 32.0);
    float roughness_diff = abs(roughness - sample_roughness);
    float weight_roughness = exp((-roughness_diff) * 16.0);
    weight = (weight_depth * weight_normal) * weight_roughness;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pixel_pos = int2(gl_GlobalInvocationID.xy);
    if (any(pixel_pos >= params.screen_size))
    {
        return;
    }
    float depth = spvDescriptorSet0.source_depth.read(uint2(pixel_pos), 0).x;
    float4 normal_roughness = spvDescriptorSet0.source_normal_roughness.read(uint2(pixel_pos), 0);
    float3 normal = fast::normalize((normal_roughness.xyz * 2.0) - float3(1.0));
    float roughness = normal_roughness.w;
    if (roughness > 0.5)
    {
        roughness = 1.0 - roughness;
    }
    roughness /= 0.4980392158031463623046875;
    float2 half_tex_coord = (float2(pixel_pos) + float2(0.5)) * 0.5;
    float2 bilinear_weights = fract(half_tex_coord);
    float param = depth;
    float3 param_1 = normal;
    float param_2 = roughness;
    int2 param_3 = ((pixel_pos - int2(1)) / int2(2)) + int2(0);
    float4 param_4;
    float param_5;
    get_sample(param, param_1, param_2, param_3, param_4, param_5, params, spvDescriptorSet0.source_depth_half, spvDescriptorSet0.source_depth_halfSmplr, spvDescriptorSet0.source_normal_roughness_half, spvDescriptorSet0.source_normal_roughness_halfSmplr, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, spvDescriptorSet0.source_mip_level, spvDescriptorSet0.source_mip_levelSmplr);
    float4 color0 = param_4;
    float weight0 = param_5;
    float param_6 = depth;
    float3 param_7 = normal;
    float param_8 = roughness;
    int2 param_9 = ((pixel_pos - int2(1)) / int2(2)) + int2(1, 0);
    float4 param_10;
    float param_11;
    get_sample(param_6, param_7, param_8, param_9, param_10, param_11, params, spvDescriptorSet0.source_depth_half, spvDescriptorSet0.source_depth_halfSmplr, spvDescriptorSet0.source_normal_roughness_half, spvDescriptorSet0.source_normal_roughness_halfSmplr, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, spvDescriptorSet0.source_mip_level, spvDescriptorSet0.source_mip_levelSmplr);
    float4 color1 = param_10;
    float weight1 = param_11;
    float param_12 = depth;
    float3 param_13 = normal;
    float param_14 = roughness;
    int2 param_15 = ((pixel_pos - int2(1)) / int2(2)) + int2(0, 1);
    float4 param_16;
    float param_17;
    get_sample(param_12, param_13, param_14, param_15, param_16, param_17, params, spvDescriptorSet0.source_depth_half, spvDescriptorSet0.source_depth_halfSmplr, spvDescriptorSet0.source_normal_roughness_half, spvDescriptorSet0.source_normal_roughness_halfSmplr, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, spvDescriptorSet0.source_mip_level, spvDescriptorSet0.source_mip_levelSmplr);
    float4 color2 = param_16;
    float weight2 = param_17;
    float param_18 = depth;
    float3 param_19 = normal;
    float param_20 = roughness;
    int2 param_21 = ((pixel_pos - int2(1)) / int2(2)) + int2(1);
    float4 param_22;
    float param_23;
    get_sample(param_18, param_19, param_20, param_21, param_22, param_23, params, spvDescriptorSet0.source_depth_half, spvDescriptorSet0.source_depth_halfSmplr, spvDescriptorSet0.source_normal_roughness_half, spvDescriptorSet0.source_normal_roughness_halfSmplr, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr, spvDescriptorSet0.source_mip_level, spvDescriptorSet0.source_mip_levelSmplr);
    float4 color3 = param_22;
    float weight3 = param_23;
    weight0 *= (bilinear_weights.x * bilinear_weights.y);
    weight1 *= ((1.0 - bilinear_weights.x) * bilinear_weights.y);
    weight2 *= (bilinear_weights.x * (1.0 - bilinear_weights.y));
    weight3 *= ((1.0 - bilinear_weights.x) * (1.0 - bilinear_weights.y));
    float4 result_color = (((color0 * weight0) + (color1 * weight1)) + (color2 * weight2)) + (color3 * weight3);
    float result_weight = ((weight0 + weight1) + weight2) + weight3;
    if (result_weight > 0.0)
    {
        result_color /= float4(result_weight);
    }
    else
    {
        result_color = float4(0.0);
    }
    spvDescriptorSet0.output_color.write(result_color, uint2(pixel_pos));
}

