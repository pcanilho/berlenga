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
    half4 _899 = half4(source_color.read(uint2(int2(i0.x, i1.y)), 0));
    half _900 = _899.y;
    half4 _901 = half4(source_color.read(uint2(i1), 0));
    half _902 = _901.y;
    half4 _903 = half4(source_color.read(uint2(int2(i1.x, i0.y)), 0));
    half _904 = _903.y;
    half4 _905 = half4(source_color.read(uint2(i0), 0));
    half _906 = _905.y;
    return float4(half4(_900, _902, _904, _906));
}

static inline __attribute__((always_inline))
float fast_lanczos2(thread const float& x)
{
    float wA = float(half(x) - half(4.0));
    half _868 = half(x) * half(wA);
    float wB = float(_868 - half(wA));
    wA = float(half(wA) * half(wA));
    return float(half(wB) * half(wA));
}

static inline __attribute__((always_inline))
float2 weight_y(thread const float& dx, thread const float& dy, thread const float& c, thread const float& data)
{
    float std = data;
    half _879 = half(dx) * half(dx);
    half _882 = half(dy) * half(dy);
    half _883 = _879 + _882;
    half _885 = _883 * half(0.550000011920928955078125);
    half _887 = abs(half(c));
    half _889 = _887 * half(std);
    half _892 = clamp(_889, half(0.0), half(1.0));
    float x = float(_885 + _892);
    float param = x;
    float w = fast_lanczos2(param);
    half _896 = half(w) * half(c);
    return float2(half2(half(w), _896));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp * params.part_uv;
    uv = fast::clamp(uv, params.texel_size * 0.5, (float2(params.part_size) - float2(0.5)) * params.texel_size);
    float3 _200 = float3(half4(spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0))).xyz);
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
    half _655 = half(left.z) - half(left.y);
    half _656 = abs(_655);
    half _659 = half(color.y) - half(left.y);
    half _660 = abs(_659);
    half _661 = _656 + _660;
    half _664 = half(color.y) - half(left.z);
    half _665 = abs(_664);
    float edge_vote = float(_661 + _665);
    if (edge_vote > params.edge_threshold)
    {
        coord.x += params.texel_size.x;
        float2 param_1 = coord + float2(params.texel_size.x, 0.0);
        float4 right = gather_green(param_1, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
        float2 param_2 = coord + float2(0.0, -params.texel_size.y);
        float2 _285 = float2(half4(gather_green(param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr)).wz);
        float4 up_down;
        up_down.x = _285.x;
        up_down.y = _285.y;
        float2 param_3 = coord + float2(0.0, params.texel_size.y);
        float2 _297 = float2(half4(gather_green(param_3, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr)).yx);
        up_down.z = _297.x;
        up_down.w = _297.y;
        half _673 = half(left.y) + half(left.z);
        half _675 = _673 + half(right.x);
        half _677 = _675 + half(right.w);
        float mean = float(_677 * half(0.25));
        half4 _681 = half4(half(mean));
        left = float4(half4(left) - _681);
        half4 _685 = half4(half(mean));
        right = float4(half4(right) - _685);
        half4 _689 = half4(half(mean));
        up_down = float4(half4(up_down) - _689);
        color.w = float(half(color.y) - half(mean));
        half _696 = abs(half(left.x));
        half _698 = abs(half(left.y));
        half _699 = _696 + _698;
        half _701 = abs(half(left.z));
        half _702 = _699 + _701;
        half _704 = abs(half(left.w));
        half _705 = _702 + _704;
        half _707 = abs(half(right.x));
        half _709 = abs(half(right.y));
        half _710 = _707 + _709;
        half _712 = abs(half(right.z));
        half _713 = _710 + _712;
        half _715 = abs(half(right.w));
        half _716 = _713 + _715;
        half _717 = _705 + _716;
        half _719 = abs(half(up_down.x));
        half _721 = abs(half(up_down.y));
        half _722 = _719 + _721;
        half _724 = abs(half(up_down.z));
        half _725 = _722 + _724;
        half _727 = abs(half(up_down.w));
        half _728 = _725 + _727;
        float sum = float(_717 + _728);
        float sum_mean = float(half(10.14185047149658203125) / half(sum));
        float std = float(half(sum_mean) * half(sum_mean));
        float data = std;
        float param_4 = pl.x;
        float param_5 = float(half(pl.y) + half(1.0));
        float param_6 = up_down.x;
        float param_7 = data;
        float2 aWY = weight_y(param_4, param_5, param_6, param_7);
        float param_8 = float(half(pl.x) - half(1.0));
        float param_9 = float(half(pl.y) + half(1.0));
        float param_10 = up_down.y;
        float param_11 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_8, param_9, param_10, param_11)));
        float param_12 = float(half(pl.x) - half(1.0));
        float param_13 = float(half(pl.y) - half(2.0));
        float param_14 = up_down.z;
        float param_15 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_12, param_13, param_14, param_15)));
        float param_16 = pl.x;
        float param_17 = float(half(pl.y) - half(2.0));
        float param_18 = up_down.w;
        float param_19 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_16, param_17, param_18, param_19)));
        float param_20 = float(half(pl.x) + half(1.0));
        float param_21 = float(half(pl.y) - half(1.0));
        float param_22 = left.x;
        float param_23 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_20, param_21, param_22, param_23)));
        float param_24 = pl.x;
        float param_25 = float(half(pl.y) - half(1.0));
        float param_26 = left.y;
        float param_27 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_24, param_25, param_26, param_27)));
        float param_28 = pl.x;
        float param_29 = pl.y;
        float param_30 = left.z;
        float param_31 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_28, param_29, param_30, param_31)));
        float param_32 = float(half(pl.x) + half(1.0));
        float param_33 = pl.y;
        float param_34 = left.w;
        float param_35 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_32, param_33, param_34, param_35)));
        float param_36 = float(half(pl.x) - half(1.0));
        float param_37 = float(half(pl.y) - half(1.0));
        float param_38 = right.x;
        float param_39 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_36, param_37, param_38, param_39)));
        float param_40 = float(half(pl.x) - half(2.0));
        float param_41 = float(half(pl.y) - half(1.0));
        float param_42 = right.y;
        float param_43 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_40, param_41, param_42, param_43)));
        float param_44 = float(half(pl.x) - half(2.0));
        float param_45 = pl.y;
        float param_46 = right.z;
        float param_47 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_44, param_45, param_46, param_47)));
        float param_48 = float(half(pl.x) - half(1.0));
        float param_49 = pl.y;
        float param_50 = right.w;
        float param_51 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_48, param_49, param_50, param_51)));
        float final_y = float(half(aWY.y) / half(aWY.x));
        half _822 = max(half(left.y), half(left.z));
        half _825 = max(half(right.x), half(right.w));
        float max_y = float(max(_822, _825));
        half _829 = min(half(left.y), half(left.z));
        half _832 = min(half(right.x), half(right.w));
        float min_y = float(min(_829, _832));
        half _836 = half(params.edge_sharpness) * half(final_y);
        half _839 = clamp(_836, half(min_y), half(max_y));
        float delta_y = float(_839 - half(color.w));
        delta_y = float(clamp(half(delta_y), half(-0.090196080505847930908203125), half(0.090196080505847930908203125)));
        float4 _622 = color;
        half3 _847 = half4(_622).xyz;
        half3 _849 = half3(half(delta_y));
        half3 _850 = _847 + _849;
        half3 _852 = half3(half(0.0));
        half3 _854 = half3(half(params.max_value));
        float3 _632 = float3(clamp(_850, _852, _854));
        color.x = _632.x;
        color.y = _632.y;
        color.z = _632.z;
    }
    half3 _857 = half4(color).xyz;
    half _858 = _857.x;
    out.frag_color = float4(half4(_858, _857.yz, half(1.0)));
    return out;
}

