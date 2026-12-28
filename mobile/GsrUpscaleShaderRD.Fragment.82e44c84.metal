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
    bool _186 = all(base >= int2(0));
    bool _198;
    if (_186)
    {
        _198 = all((base + int2(1)) < params.part_size);
    }
    else
    {
        _198 = _186;
    }
    if (_198)
    {
        return source_color.gather(source_colorSmplr, p_coord, int2(0), component::y);
    }
    int2 i0 = clamp(base, int2(0), params.part_size - int2(1));
    int2 i1 = clamp(base + int2(1), int2(0), params.part_size - int2(1));
    return float4(source_color.read(uint2(int2(i0.x, i1.y)), 0).y, source_color.read(uint2(i1), 0).y, source_color.read(uint2(int2(i1.x, i0.y)), 0).y, source_color.read(uint2(i0), 0).y);
}

static inline __attribute__((always_inline))
float2 edge_direction(thread const float4& left, thread const float4& right)
{
    float RxLz = right.x + (-left.z);
    float RwLy = right.w + (-left.y);
    float2 delta;
    delta.x = RxLz + RwLy;
    delta.y = RxLz + (-RwLy);
    float length_inv = rsqrt(((delta.x * delta.x) + 3.0757400963921099901199340820312e-05) + (delta.y * delta.y));
    float2 dir;
    dir.x = delta.x * length_inv;
    dir.y = delta.y * length_inv;
    return dir;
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
float2 weight_y(thread const float& dx, thread const float& dy, thread const float& c, thread const float3& data)
{
    float std = data.x;
    float2 dir = data.yz;
    float edge_dis = (dx * dir.y) + (dy * dir.x);
    float x = ((dx * dx) + (dy * dy)) + ((edge_dis * edge_dis) * ((fast::clamp((c * c) * std, 0.0, 1.0) * 0.699999988079071044921875) + (-1.0)));
    float param = x;
    float w = fast_lanczos2(param);
    return float2(w, w * c);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp * params.part_uv;
    uv = fast::clamp(uv, params.texel_size * 0.5, (float2(params.part_size) - float2(0.5)) * params.texel_size);
    float3 _282 = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0)).xyz;
    float4 color;
    color.x = _282.x;
    color.y = _282.y;
    color.z = _282.z;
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
        float2 _366 = gather_green(param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr).wz;
        float4 up_down;
        up_down.x = _366.x;
        up_down.y = _366.y;
        float2 param_3 = coord + float2(0.0, params.texel_size.y);
        float2 _378 = gather_green(param_3, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr).yx;
        up_down.z = _378.x;
        up_down.w = _378.y;
        float mean = (((left.y + left.z) + right.x) + right.w) * 0.25;
        left -= float4(mean);
        right -= float4(mean);
        up_down -= float4(mean);
        color.w = color.y - mean;
        float sum = ((((abs(left.x) + abs(left.y)) + abs(left.z)) + abs(left.w)) + (((abs(right.x) + abs(right.y)) + abs(right.z)) + abs(right.w))) + (((abs(up_down.x) + abs(up_down.y)) + abs(up_down.z)) + abs(up_down.w));
        float sum_mean = 10.14185047149658203125 / sum;
        float std = sum_mean * sum_mean;
        float4 param_4 = left;
        float4 param_5 = right;
        float3 data = float3(std, edge_direction(param_4, param_5));
        float param_6 = pl.x;
        float param_7 = pl.y + 1.0;
        float param_8 = up_down.x;
        float3 param_9 = data;
        float2 aWY = weight_y(param_6, param_7, param_8, param_9);
        float param_10 = pl.x - 1.0;
        float param_11 = pl.y + 1.0;
        float param_12 = up_down.y;
        float3 param_13 = data;
        aWY += weight_y(param_10, param_11, param_12, param_13);
        float param_14 = pl.x - 1.0;
        float param_15 = pl.y - 2.0;
        float param_16 = up_down.z;
        float3 param_17 = data;
        aWY += weight_y(param_14, param_15, param_16, param_17);
        float param_18 = pl.x;
        float param_19 = pl.y - 2.0;
        float param_20 = up_down.w;
        float3 param_21 = data;
        aWY += weight_y(param_18, param_19, param_20, param_21);
        float param_22 = pl.x + 1.0;
        float param_23 = pl.y - 1.0;
        float param_24 = left.x;
        float3 param_25 = data;
        aWY += weight_y(param_22, param_23, param_24, param_25);
        float param_26 = pl.x;
        float param_27 = pl.y - 1.0;
        float param_28 = left.y;
        float3 param_29 = data;
        aWY += weight_y(param_26, param_27, param_28, param_29);
        float param_30 = pl.x;
        float param_31 = pl.y;
        float param_32 = left.z;
        float3 param_33 = data;
        aWY += weight_y(param_30, param_31, param_32, param_33);
        float param_34 = pl.x + 1.0;
        float param_35 = pl.y;
        float param_36 = left.w;
        float3 param_37 = data;
        aWY += weight_y(param_34, param_35, param_36, param_37);
        float param_38 = pl.x - 1.0;
        float param_39 = pl.y - 1.0;
        float param_40 = right.x;
        float3 param_41 = data;
        aWY += weight_y(param_38, param_39, param_40, param_41);
        float param_42 = pl.x - 2.0;
        float param_43 = pl.y - 1.0;
        float param_44 = right.y;
        float3 param_45 = data;
        aWY += weight_y(param_42, param_43, param_44, param_45);
        float param_46 = pl.x - 2.0;
        float param_47 = pl.y;
        float param_48 = right.z;
        float3 param_49 = data;
        aWY += weight_y(param_46, param_47, param_48, param_49);
        float param_50 = pl.x - 1.0;
        float param_51 = pl.y;
        float param_52 = right.w;
        float3 param_53 = data;
        aWY += weight_y(param_50, param_51, param_52, param_53);
        float final_y = aWY.y / aWY.x;
        float max_y = fast::max(fast::max(left.y, left.z), fast::max(right.x, right.w));
        float min_y = fast::min(fast::min(left.y, left.z), fast::min(right.x, right.w));
        float delta_y = fast::clamp(params.edge_sharpness * final_y, min_y, max_y) - color.w;
        delta_y = fast::clamp(delta_y, -0.090196080505847930908203125, 0.090196080505847930908203125);
        float4 _710 = color;
        float3 _720 = fast::clamp(_710.xyz + float3(delta_y), float3(0.0), float3(params.max_value));
        color.x = _720.x;
        color.y = _720.y;
        color.z = _720.z;
    }
    out.frag_color = float4(color.xyz, 1.0);
    return out;
}

