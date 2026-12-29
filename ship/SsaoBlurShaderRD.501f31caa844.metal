#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float edge_sharpness;
    float pad;
    float2 half_screen_pixel_size;
    float2 part_uv_max;
    float2 pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_ssao [[id(0)]];
    sampler source_ssaoSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

static inline __attribute__((always_inline))
bool part_only(constant Params& params)
{
    return params.part_uv_max.x < 1.5;
}

static inline __attribute__((always_inline))
float2 part_mirror_uv(thread const float2& p_uv, constant Params& params)
{
    float2 edge = params.part_uv_max + (params.half_screen_pixel_size * 0.5);
    return select(p_uv, (edge * 2.0) - p_uv, p_uv > edge);
}

static inline __attribute__((always_inline))
float4 unpack_edges(thread const float& p_packed_val, constant Params& params)
{
    uint packed_val = uint(p_packed_val * 255.5);
    float4 edgesLRTB;
    edgesLRTB.x = float((packed_val >> uint(6)) & 3u) / 3.0;
    edgesLRTB.y = float((packed_val >> uint(4)) & 3u) / 3.0;
    edgesLRTB.z = float((packed_val >> uint(2)) & 3u) / 3.0;
    edgesLRTB.w = float((packed_val >> uint(0)) & 3u) / 3.0;
    return fast::clamp(edgesLRTB + float4(params.edge_sharpness), float4(0.0), float4(1.0));
}

static inline __attribute__((always_inline))
void add_sample(thread const float& p_ssao_value, thread const float& p_edge_value, thread float& r_sum, thread float& r_sum_weight)
{
    float weight = p_edge_value;
    r_sum += (weight * p_ssao_value);
    r_sum_weight += weight;
}

static inline __attribute__((always_inline))
float2 sample_blurred_wide(thread const float2& p_coord, constant Params& params, texture2d<float> source_ssao, sampler source_ssaoSmplr)
{
    float2 vC;
    float2 vL;
    float2 vT;
    float2 vR;
    float2 vB;
    if (part_only(params))
    {
        float2 px = params.half_screen_pixel_size;
        vC = source_ssao.sample(source_ssaoSmplr, p_coord, level(0.0)).xy;
        float2 param = p_coord + (float2(-2.0, 0.0) * px);
        vL = source_ssao.sample(source_ssaoSmplr, part_mirror_uv(param, params), level(0.0)).xy;
        float2 param_1 = p_coord + (float2(0.0, -2.0) * px);
        vT = source_ssao.sample(source_ssaoSmplr, part_mirror_uv(param_1, params), level(0.0)).xy;
        float2 param_2 = p_coord + (float2(2.0, 0.0) * px);
        vR = source_ssao.sample(source_ssaoSmplr, part_mirror_uv(param_2, params), level(0.0)).xy;
        float2 param_3 = p_coord + (float2(0.0, 2.0) * px);
        vB = source_ssao.sample(source_ssaoSmplr, part_mirror_uv(param_3, params), level(0.0)).xy;
    }
    else
    {
        vC = source_ssao.sample(source_ssaoSmplr, p_coord, level(0.0), int2(0)).xy;
        vL = source_ssao.sample(source_ssaoSmplr, p_coord, level(0.0), int2(-2, 0)).xy;
        vT = source_ssao.sample(source_ssaoSmplr, p_coord, level(0.0), int2(0, -2)).xy;
        vR = source_ssao.sample(source_ssaoSmplr, p_coord, level(0.0), int2(2, 0)).xy;
        vB = source_ssao.sample(source_ssaoSmplr, p_coord, level(0.0), int2(0, 2)).xy;
    }
    float packed_edges = vC.y;
    float param_4 = packed_edges;
    float4 edgesLRTB = unpack_edges(param_4, params);
    float param_5 = vL.y;
    edgesLRTB.x *= unpack_edges(param_5, params).y;
    float param_6 = vT.y;
    edgesLRTB.z *= unpack_edges(param_6, params).w;
    float param_7 = vR.y;
    edgesLRTB.y *= unpack_edges(param_7, params).x;
    float param_8 = vB.y;
    edgesLRTB.w *= unpack_edges(param_8, params).z;
    float ssao_value = vC.x;
    float ssao_valueL = vL.x;
    float ssao_valueT = vT.x;
    float ssao_valueR = vR.x;
    float ssao_valueB = vB.x;
    float sum_weight = 0.800000011920928955078125;
    float sum = ssao_value * sum_weight;
    float param_9 = ssao_valueL;
    float param_10 = edgesLRTB.x;
    float param_11 = sum;
    float param_12 = sum_weight;
    add_sample(param_9, param_10, param_11, param_12);
    sum = param_11;
    sum_weight = param_12;
    float param_13 = ssao_valueR;
    float param_14 = edgesLRTB.y;
    float param_15 = sum;
    float param_16 = sum_weight;
    add_sample(param_13, param_14, param_15, param_16);
    sum = param_15;
    sum_weight = param_16;
    float param_17 = ssao_valueT;
    float param_18 = edgesLRTB.z;
    float param_19 = sum;
    float param_20 = sum_weight;
    add_sample(param_17, param_18, param_19, param_20);
    sum = param_19;
    sum_weight = param_20;
    float param_21 = ssao_valueB;
    float param_22 = edgesLRTB.w;
    float param_23 = sum;
    float param_24 = sum_weight;
    add_sample(param_21, param_22, param_23, param_24);
    sum = param_23;
    sum_weight = param_24;
    float ssao_avg = sum / sum_weight;
    ssao_value = ssao_avg;
    return float2(ssao_value, packed_edges);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    float2 param = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) * params.half_screen_pixel_size;
    float2 sampled = sample_blurred_wide(param, params, spvDescriptorSet0.source_ssao, spvDescriptorSet0.source_ssaoSmplr);
    spvDescriptorSet1.dest_image.write(float4(sampled, 0.0, 0.0), uint2(ssC));
}

