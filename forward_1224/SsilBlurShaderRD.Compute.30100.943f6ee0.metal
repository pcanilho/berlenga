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
    texture2d<float> source_ssil [[id(0)]];
    sampler source_ssilSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> source_edges [[id(0)]];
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
float4 part_tap(thread const float2& p_coord, thread const int2& p_offset, constant Params& params, texture2d<float> source_ssil, sampler source_ssilSmplr)
{
    float2 param = p_coord + (float2(p_offset) * params.half_screen_pixel_size);
    return source_ssil.sample(source_ssilSmplr, part_mirror_uv(param, params), level(0.0));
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
void add_sample(thread const float4& p_ssil_value, thread const float& p_edge_value, thread float4& r_sum, thread float& r_sum_weight)
{
    float weight = p_edge_value;
    r_sum += (p_ssil_value * weight);
    r_sum_weight += weight;
}

static inline __attribute__((always_inline))
float4 sample_blurred(thread const int2& p_pos, thread const float2& p_coord, constant Params& params, texture2d<float> source_ssil, sampler source_ssilSmplr, texture2d<float> source_edges)
{
    float4 vC;
    float4 vL;
    float4 vT;
    float4 vR;
    float4 vB;
    if (part_only(params))
    {
        vC = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0));
        float2 param = p_coord;
        int2 param_1 = int2(-1, 0);
        vL = part_tap(param, param_1, params, source_ssil, source_ssilSmplr);
        float2 param_2 = p_coord;
        int2 param_3 = int2(0, -1);
        vT = part_tap(param_2, param_3, params, source_ssil, source_ssilSmplr);
        float2 param_4 = p_coord;
        int2 param_5 = int2(1, 0);
        vR = part_tap(param_4, param_5, params, source_ssil, source_ssilSmplr);
        float2 param_6 = p_coord;
        int2 param_7 = int2(0, 1);
        vB = part_tap(param_6, param_7, params, source_ssil, source_ssilSmplr);
    }
    else
    {
        vC = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(0));
        vL = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(-1, 0));
        vT = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(0, -1));
        vR = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(1, 0));
        vB = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(0, 1));
    }
    float packed_edges = source_edges.read(uint2(p_pos)).x;
    float param_8 = packed_edges;
    float4 edgesLRTB = unpack_edges(param_8, params);
    float sum_weight = 0.5;
    float4 sum = vC * sum_weight;
    float4 param_9 = vL;
    float param_10 = edgesLRTB.x;
    float4 param_11 = sum;
    float param_12 = sum_weight;
    add_sample(param_9, param_10, param_11, param_12);
    sum = param_11;
    sum_weight = param_12;
    float4 param_13 = vR;
    float param_14 = edgesLRTB.y;
    float4 param_15 = sum;
    float param_16 = sum_weight;
    add_sample(param_13, param_14, param_15, param_16);
    sum = param_15;
    sum_weight = param_16;
    float4 param_17 = vT;
    float param_18 = edgesLRTB.z;
    float4 param_19 = sum;
    float param_20 = sum_weight;
    add_sample(param_17, param_18, param_19, param_20);
    sum = param_19;
    sum_weight = param_20;
    float4 param_21 = vB;
    float param_22 = edgesLRTB.w;
    float4 param_23 = sum;
    float param_24 = sum_weight;
    add_sample(param_21, param_22, param_23, param_24);
    sum = param_23;
    sum_weight = param_24;
    float4 ssil_avg = sum / float4(sum_weight);
    float4 ssil_value = ssil_avg;
    return ssil_value;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    int2 param = ssC;
    float2 param_1 = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) * params.half_screen_pixel_size;
    float4 sampled = sample_blurred(param, param_1, params, spvDescriptorSet0.source_ssil, spvDescriptorSet0.source_ssilSmplr, spvDescriptorSet2.source_edges);
    spvDescriptorSet1.dest_image.write(sampled, uint2(ssC));
}

