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
    half4 _1039 = half4(source_color.read(uint2(int2(i0.x, i1.y)), 0));
    half _1040 = _1039.y;
    half4 _1041 = half4(source_color.read(uint2(i1), 0));
    half _1042 = _1041.y;
    half4 _1043 = half4(source_color.read(uint2(int2(i1.x, i0.y)), 0));
    half _1044 = _1043.y;
    half4 _1045 = half4(source_color.read(uint2(i0), 0));
    half _1046 = _1045.y;
    return float4(half4(_1040, _1042, _1044, _1046));
}

static inline __attribute__((always_inline))
float2 edge_direction(thread const float4& left, thread const float4& right)
{
    half _1010 = -half(left.z);
    float RxLz = float(half(right.x) + _1010);
    half _1014 = -half(left.y);
    float RwLy = float(half(right.w) + _1014);
    float2 delta;
    delta.x = float(half(RxLz) + half(RwLy));
    half _1021 = -half(RwLy);
    delta.y = float(half(RxLz) + _1021);
    half _1029 = half(delta.y) * half(delta.y);
    half _1031 = half(float(half(delta.x) * half(delta.x)) + 3.0757400963921099901199340820312e-05) + _1029;
    float length_inv = float(rsqrt(_1031));
    float2 dir;
    dir.x = float(half(delta.x) * half(length_inv));
    dir.y = float(half(delta.y) * half(length_inv));
    return dir;
}

static inline __attribute__((always_inline))
float fast_lanczos2(thread const float& x)
{
    float wA = float(half(x) - half(4.0));
    half _962 = half(x) * half(wA);
    float wB = float(_962 - half(wA));
    wA = float(half(wA) * half(wA));
    return float(half(wB) * half(wA));
}

static inline __attribute__((always_inline))
float2 weight_y(thread const float& dx, thread const float& dy, thread const float& c, thread const float3& data)
{
    float std = data.x;
    float2 dir = float2(half3(data).yz);
    half _975 = half(dx) * half(dir.y);
    half _978 = half(dy) * half(dir.x);
    float edge_dis = float(_975 + _978);
    half _982 = half(dx) * half(dx);
    half _985 = half(dy) * half(dy);
    half _986 = _982 + _985;
    half _989 = half(edge_dis) * half(edge_dis);
    half _992 = half(c) * half(c);
    half _994 = _992 * half(std);
    half _997 = clamp(_994, half(0.0), half(1.0));
    half _999 = _997 * half(0.699999988079071044921875);
    half _1001 = _999 + half(-1.0);
    half _1002 = _989 * _1001;
    float x = float(_986 + _1002);
    float param = x;
    float w = fast_lanczos2(param);
    half _1006 = half(w) * half(c);
    return float2(half2(half(w), _1006));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp * params.part_uv;
    uv = fast::clamp(uv, params.texel_size * 0.5, (float2(params.part_size) - float2(0.5)) * params.texel_size);
    float3 _282 = float3(half4(spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0))).xyz);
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
    half _743 = half(left.z) - half(left.y);
    half _744 = abs(_743);
    half _747 = half(color.y) - half(left.y);
    half _748 = abs(_747);
    half _749 = _744 + _748;
    half _752 = half(color.y) - half(left.z);
    half _753 = abs(_752);
    float edge_vote = float(_749 + _753);
    if (edge_vote > params.edge_threshold)
    {
        coord.x += params.texel_size.x;
        float2 param_1 = coord + float2(params.texel_size.x, 0.0);
        float4 right = gather_green(param_1, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
        float2 param_2 = coord + float2(0.0, -params.texel_size.y);
        float2 _366 = float2(half4(gather_green(param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr)).wz);
        float4 up_down;
        up_down.x = _366.x;
        up_down.y = _366.y;
        float2 param_3 = coord + float2(0.0, params.texel_size.y);
        float2 _378 = float2(half4(gather_green(param_3, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr)).yx);
        up_down.z = _378.x;
        up_down.w = _378.y;
        half _761 = half(left.y) + half(left.z);
        half _763 = _761 + half(right.x);
        half _765 = _763 + half(right.w);
        float mean = float(_765 * half(0.25));
        half4 _769 = half4(half(mean));
        left = float4(half4(left) - _769);
        half4 _773 = half4(half(mean));
        right = float4(half4(right) - _773);
        half4 _777 = half4(half(mean));
        up_down = float4(half4(up_down) - _777);
        color.w = float(half(color.y) - half(mean));
        half _784 = abs(half(left.x));
        half _786 = abs(half(left.y));
        half _787 = _784 + _786;
        half _789 = abs(half(left.z));
        half _790 = _787 + _789;
        half _792 = abs(half(left.w));
        half _793 = _790 + _792;
        half _795 = abs(half(right.x));
        half _797 = abs(half(right.y));
        half _798 = _795 + _797;
        half _800 = abs(half(right.z));
        half _801 = _798 + _800;
        half _803 = abs(half(right.w));
        half _804 = _801 + _803;
        half _805 = _793 + _804;
        half _807 = abs(half(up_down.x));
        half _809 = abs(half(up_down.y));
        half _810 = _807 + _809;
        half _812 = abs(half(up_down.z));
        half _813 = _810 + _812;
        half _815 = abs(half(up_down.w));
        half _816 = _813 + _815;
        float sum = float(_805 + _816);
        float sum_mean = float(half(10.14185047149658203125) / half(sum));
        float std = float(half(sum_mean) * half(sum_mean));
        float4 param_4 = left;
        float4 param_5 = right;
        float2 _476 = edge_direction(param_4, param_5);
        half2 _824 = half2(_476);
        half _825 = _824.x;
        half2 _826 = half2(_476);
        half _827 = _826.y;
        float3 data = float3(half3(half(std), _825, _827));
        float param_6 = pl.x;
        float param_7 = float(half(pl.y) + half(1.0));
        float param_8 = up_down.x;
        float3 param_9 = data;
        float2 aWY = weight_y(param_6, param_7, param_8, param_9);
        float param_10 = float(half(pl.x) - half(1.0));
        float param_11 = float(half(pl.y) + half(1.0));
        float param_12 = up_down.y;
        float3 param_13 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_10, param_11, param_12, param_13)));
        float param_14 = float(half(pl.x) - half(1.0));
        float param_15 = float(half(pl.y) - half(2.0));
        float param_16 = up_down.z;
        float3 param_17 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_14, param_15, param_16, param_17)));
        float param_18 = pl.x;
        float param_19 = float(half(pl.y) - half(2.0));
        float param_20 = up_down.w;
        float3 param_21 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_18, param_19, param_20, param_21)));
        float param_22 = float(half(pl.x) + half(1.0));
        float param_23 = float(half(pl.y) - half(1.0));
        float param_24 = left.x;
        float3 param_25 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_22, param_23, param_24, param_25)));
        float param_26 = pl.x;
        float param_27 = float(half(pl.y) - half(1.0));
        float param_28 = left.y;
        float3 param_29 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_26, param_27, param_28, param_29)));
        float param_30 = pl.x;
        float param_31 = pl.y;
        float param_32 = left.z;
        float3 param_33 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_30, param_31, param_32, param_33)));
        float param_34 = float(half(pl.x) + half(1.0));
        float param_35 = pl.y;
        float param_36 = left.w;
        float3 param_37 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_34, param_35, param_36, param_37)));
        float param_38 = float(half(pl.x) - half(1.0));
        float param_39 = float(half(pl.y) - half(1.0));
        float param_40 = right.x;
        float3 param_41 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_38, param_39, param_40, param_41)));
        float param_42 = float(half(pl.x) - half(2.0));
        float param_43 = float(half(pl.y) - half(1.0));
        float param_44 = right.y;
        float3 param_45 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_42, param_43, param_44, param_45)));
        float param_46 = float(half(pl.x) - half(2.0));
        float param_47 = pl.y;
        float param_48 = right.z;
        float3 param_49 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_46, param_47, param_48, param_49)));
        float param_50 = float(half(pl.x) - half(1.0));
        float param_51 = pl.y;
        float param_52 = right.w;
        float3 param_53 = data;
        aWY = float2(half2(aWY) + half2(weight_y(param_50, param_51, param_52, param_53)));
        float final_y = float(half(aWY.y) / half(aWY.x));
        half _916 = max(half(left.y), half(left.z));
        half _919 = max(half(right.x), half(right.w));
        float max_y = float(max(_916, _919));
        half _923 = min(half(left.y), half(left.z));
        half _926 = min(half(right.x), half(right.w));
        float min_y = float(min(_923, _926));
        half _930 = half(params.edge_sharpness) * half(final_y);
        half _933 = clamp(_930, half(min_y), half(max_y));
        float delta_y = float(_933 - half(color.w));
        delta_y = float(clamp(half(delta_y), half(-0.090196080505847930908203125), half(0.090196080505847930908203125)));
        float4 _710 = color;
        half3 _941 = half4(_710).xyz;
        half3 _943 = half3(half(delta_y));
        half3 _944 = _941 + _943;
        half3 _946 = half3(half(0.0));
        half3 _948 = half3(half(params.max_value));
        float3 _720 = float3(clamp(_944, _946, _948));
        color.x = _720.x;
        color.y = _720.y;
        color.z = _720.z;
    }
    half3 _951 = half4(color).xyz;
    half _952 = _951.x;
    out.frag_color = float4(half4(_952, _951.yz, half(1.0)));
    return out;
}

