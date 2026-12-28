#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float2 texel_size;
    float2 texture_size;
    float2 part_uv;
    int2 part_size;
    float edge_threshold;
    float edge_sharpness;
    float max_value;
    float pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

static inline __attribute__((always_inline))
float4 gather_green(thread const float2& p_coord, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    int2 base = int2(floor((p_coord * params.texture_size) - float2(0.5)));
    bool _99 = all(base >= int2(0));
    bool _111;
    if (_99)
    {
        _111 = all((base + int2(1)) < params.part_size);
    }
    else
    {
        _111 = _99;
    }
    if (_111)
    {
        return source_color.gather(source_colorSmplr, p_coord, int2(0), component::y);
    }
    int2 i0 = clamp(base, int2(0), params.part_size - int2(1));
    int2 i1 = clamp(base + int2(1), int2(0), params.part_size - int2(1));
    return float4(source_color.read(uint2(int2(i0.x, i1.y)), 0).y, source_color.read(uint2(i1), 0).y, source_color.read(uint2(int2(i1.x, i0.y)), 0).y, source_color.read(uint2(i0), 0).y);
}

static inline __attribute__((always_inline))
float fast_lanczos2(thread const float& x)
{
    float wA = x - 4.0;
    float wB = (x * wA) - wA;
    wA *= wA;
    return wB * wA;
}

static inline __attribute__((always_inline))
float2 weight_y(thread const float& dx, thread const float& dy, thread const float& c, thread const float& data)
{
    float std = data;
    float x = (((dx * dx) + (dy * dy)) * 0.550000011920928955078125) + fast::clamp(abs(c) * std, 0.0, 1.0);
    float param = x;
    float w = fast_lanczos2(param);
    return float2(w, w * c);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp * params.part_uv;
    uv = fast::clamp(uv, params.texel_size * 0.5, (float2(params.part_size) - float2(0.5)) * params.texel_size);
    float3 _200 = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0)).xyz;
    float4 color;
    color.x = _200.x;
    color.y = _200.y;
    color.z = _200.z;
    float2 img_coord = (uv * params.texture_size) + float2(-0.5, 0.5);
    float2 img_coord_pixel = floor(img_coord);
    float2 coord = img_coord_pixel * params.texel_size;
    float2 pl = img_coord + (-img_coord_pixel);
    float2 param = coord;
    float4 left = gather_green(param, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    float edge_vote = (abs(left.z - left.y) + abs(color.y - left.y)) + abs(color.y - left.z);
    if (edge_vote > params.edge_threshold)
    {
        coord.x += params.texel_size.x;
        float2 param_1 = coord + float2(params.texel_size.x, 0.0);
        float4 right = gather_green(param_1, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
        float2 param_2 = coord + float2(0.0, -params.texel_size.y);
        float2 _285 = gather_green(param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr).wz;
        float4 up_down;
        up_down.x = _285.x;
        up_down.y = _285.y;
        float2 param_3 = coord + float2(0.0, params.texel_size.y);
        float2 _297 = gather_green(param_3, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr).yx;
        up_down.z = _297.x;
        up_down.w = _297.y;
        float mean = (((left.y + left.z) + right.x) + right.w) * 0.25;
        left -= float4(mean);
        right -= float4(mean);
        up_down -= float4(mean);
        color.w = color.y - mean;
        float sum = ((((abs(left.x) + abs(left.y)) + abs(left.z)) + abs(left.w)) + (((abs(right.x) + abs(right.y)) + abs(right.z)) + abs(right.w))) + (((abs(up_down.x) + abs(up_down.y)) + abs(up_down.z)) + abs(up_down.w));
        float sum_mean = 10.14185047149658203125 / sum;
        float std = sum_mean * sum_mean;
        float data = std;
        float param_4 = pl.x;
        float param_5 = pl.y + 1.0;
        float param_6 = up_down.x;
        float param_7 = data;
        float2 aWY = weight_y(param_4, param_5, param_6, param_7);
        float param_8 = pl.x - 1.0;
        float param_9 = pl.y + 1.0;
        float param_10 = up_down.y;
        float param_11 = data;
        aWY += weight_y(param_8, param_9, param_10, param_11);
        float param_12 = pl.x - 1.0;
        float param_13 = pl.y - 2.0;
        float param_14 = up_down.z;
        float param_15 = data;
        aWY += weight_y(param_12, param_13, param_14, param_15);
        float param_16 = pl.x;
        float param_17 = pl.y - 2.0;
        float param_18 = up_down.w;
        float param_19 = data;
        aWY += weight_y(param_16, param_17, param_18, param_19);
        float param_20 = pl.x + 1.0;
        float param_21 = pl.y - 1.0;
        float param_22 = left.x;
        float param_23 = data;
        aWY += weight_y(param_20, param_21, param_22, param_23);
        float param_24 = pl.x;
        float param_25 = pl.y - 1.0;
        float param_26 = left.y;
        float param_27 = data;
        aWY += weight_y(param_24, param_25, param_26, param_27);
        float param_28 = pl.x;
        float param_29 = pl.y;
        float param_30 = left.z;
        float param_31 = data;
        aWY += weight_y(param_28, param_29, param_30, param_31);
        float param_32 = pl.x + 1.0;
        float param_33 = pl.y;
        float param_34 = left.w;
        float param_35 = data;
        aWY += weight_y(param_32, param_33, param_34, param_35);
        float param_36 = pl.x - 1.0;
        float param_37 = pl.y - 1.0;
        float param_38 = right.x;
        float param_39 = data;
        aWY += weight_y(param_36, param_37, param_38, param_39);
        float param_40 = pl.x - 2.0;
        float param_41 = pl.y - 1.0;
        float param_42 = right.y;
        float param_43 = data;
        aWY += weight_y(param_40, param_41, param_42, param_43);
        float param_44 = pl.x - 2.0;
        float param_45 = pl.y;
        float param_46 = right.z;
        float param_47 = data;
        aWY += weight_y(param_44, param_45, param_46, param_47);
        float param_48 = pl.x - 1.0;
        float param_49 = pl.y;
        float param_50 = right.w;
        float param_51 = data;
        aWY += weight_y(param_48, param_49, param_50, param_51);
        float final_y = aWY.y / aWY.x;
        float max_y = fast::max(fast::max(left.y, left.z), fast::max(right.x, right.w));
        float min_y = fast::min(fast::min(left.y, left.z), fast::min(right.x, right.w));
        float delta_y = fast::clamp(params.edge_sharpness * final_y, min_y, max_y) - color.w;
        delta_y = fast::clamp(delta_y, -0.090196080505847930908203125, 0.090196080505847930908203125);
        float4 _622 = color;
        float3 _632 = fast::clamp(_622.xyz + float3(delta_y), float3(0.0), float3(params.max_value));
        color.x = _632.x;
        color.y = _632.y;
        color.z = _632.z;
    }
    out.frag_color = float4(color.xyz, 1.0);
    return out;
}

