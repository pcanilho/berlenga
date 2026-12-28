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
float load_edges(thread const int2& p_pos, constant Params& params, texture2d<float> source_edges)
{
    bool _84 = part_only(params);
    bool _98;
    if (_84)
    {
        _98 = any(p_pos >= int2((params.part_uv_max / params.half_screen_pixel_size) + float2(0.5)));
    }
    else
    {
        _98 = _84;
    }
    if (_98)
    {
        return 0.0;
    }
    return source_edges.read(uint2(p_pos)).x;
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
float4 sample_blurred_wide(thread const int2& p_pos, thread const float2& p_coord, constant Params& params, texture2d<float> source_edges, texture2d<float> source_ssil, sampler source_ssilSmplr)
{
    float4 ssil_value;
    float4 ssil_valueL;
    float4 ssil_valueT;
    float4 ssil_valueR;
    float4 ssil_valueB;
    if (part_only(params))
    {
        ssil_value = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0));
        float2 param = p_coord;
        int2 param_1 = int2(-2, 0);
        ssil_valueL = part_tap(param, param_1, params, source_ssil, source_ssilSmplr);
        float2 param_2 = p_coord;
        int2 param_3 = int2(0, -2);
        ssil_valueT = part_tap(param_2, param_3, params, source_ssil, source_ssilSmplr);
        float2 param_4 = p_coord;
        int2 param_5 = int2(2, 0);
        ssil_valueR = part_tap(param_4, param_5, params, source_ssil, source_ssilSmplr);
        float2 param_6 = p_coord;
        int2 param_7 = int2(0, 2);
        ssil_valueB = part_tap(param_6, param_7, params, source_ssil, source_ssilSmplr);
    }
    else
    {
        ssil_value = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(0));
        ssil_valueL = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(-2, 0));
        ssil_valueT = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(0, -2));
        ssil_valueR = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(2, 0));
        ssil_valueB = source_ssil.sample(source_ssilSmplr, p_coord, level(0.0), int2(0, 2));
    }
    int2 param_8 = p_pos;
    float param_9 = load_edges(param_8, params, source_edges);
    float4 edgesLRTB = unpack_edges(param_9, params);
    int2 param_10 = p_pos + int2(-2, 0);
    float param_11 = load_edges(param_10, params, source_edges);
    edgesLRTB.x *= unpack_edges(param_11, params).y;
    int2 param_12 = p_pos + int2(0, -2);
    float param_13 = load_edges(param_12, params, source_edges);
    edgesLRTB.z *= unpack_edges(param_13, params).w;
    int2 param_14 = p_pos + int2(2, 0);
    float param_15 = load_edges(param_14, params, source_edges);
    edgesLRTB.y *= unpack_edges(param_15, params).x;
    int2 param_16 = p_pos + int2(0, 2);
    float param_17 = load_edges(param_16, params, source_edges);
    edgesLRTB.w *= unpack_edges(param_17, params).z;
    float sum_weight = 0.800000011920928955078125;
    float4 sum = ssil_value * sum_weight;
    float4 param_18 = ssil_valueL;
    float param_19 = edgesLRTB.x;
    float4 param_20 = sum;
    float param_21 = sum_weight;
    add_sample(param_18, param_19, param_20, param_21);
    sum = param_20;
    sum_weight = param_21;
    float4 param_22 = ssil_valueR;
    float param_23 = edgesLRTB.y;
    float4 param_24 = sum;
    float param_25 = sum_weight;
    add_sample(param_22, param_23, param_24, param_25);
    sum = param_24;
    sum_weight = param_25;
    float4 param_26 = ssil_valueT;
    float param_27 = edgesLRTB.z;
    float4 param_28 = sum;
    float param_29 = sum_weight;
    add_sample(param_26, param_27, param_28, param_29);
    sum = param_28;
    sum_weight = param_29;
    float4 param_30 = ssil_valueB;
    float param_31 = edgesLRTB.w;
    float4 param_32 = sum;
    float param_33 = sum_weight;
    add_sample(param_30, param_31, param_32, param_33);
    sum = param_32;
    sum_weight = param_33;
    float4 ssil_avg = sum / float4(sum_weight);
    ssil_value = ssil_avg;
    return ssil_value;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    int2 param = ssC;
    float2 param_1 = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) * params.half_screen_pixel_size;
    float4 sampled = sample_blurred_wide(param, param_1, params, spvDescriptorSet2.source_edges, spvDescriptorSet0.source_ssil, spvDescriptorSet0.source_ssilSmplr);
    spvDescriptorSet1.dest_image.write(sampled, uint2(ssC));
}

