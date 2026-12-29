#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Samples
{
    float3 color;
    float weight;
    float3 box_center;
    float3 box_square;
    float box_weight;
    float3 box_min;
    float3 box_max;
};

struct Params
{
    float2 part_size;
    float2 part_texel_size;
    float2 jitter;
    float2 output_size;
    float scale;
    float box_scale;
    float still_contribution;
    uint reset;
    int dither;
    float noise_offset;
    float2 last_part;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
    texture2d<float> source_motion_edge [[id(2)]];
    sampler source_motion_edgeSmplr [[id(3)]];
    texture2d<float> source_history [[id(4)]];
    sampler source_historySmplr [[id(5)]];
    texture2d<float> source_last_motion_edge [[id(6)]];
    sampler source_last_motion_edgeSmplr [[id(7)]];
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
float3 tonemap(thread float3& p_color)
{
    p_color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    p_color /= float3(1.0 + fast::max(p_color.x, fast::max(p_color.y, p_color.z)));
    return p_color;
}

static inline __attribute__((always_inline))
float fast_lanczos(thread const float& p_base)
{
    float y = float(half(p_base) - half(1.0));
    float y2 = float(half(y) * half(y));
    half _1125 = half(0.75) * half(y);
    half _1127 = _1125 + half(y2);
    return float(_1127 * half(y2));
}

static inline __attribute__((always_inline))
void add_sample(thread Samples& r_samples, thread const int2& p_texel, thread const int2& p_offset, thread const float2& p_distance, thread const float& p_kernel, thread const float& p_curve, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    int2 texel = clamp(p_texel + p_offset, int2(0), int2(params.part_size) - int2(1));
    float3 param = source_color.read(uint2(texel), 0).xyz;
    float3 _406 = tonemap(param);
    float3 color = _406;
    float2 apart = p_distance + float2(p_offset);
    float apart_squared = float(dot(half2(apart), half2(apart)));
    half _1231 = half(apart_squared) * half(p_kernel);
    float param_1 = float(clamp(_1231, half(0.0), half(1.0)));
    float weight = fast_lanczos(param_1);
    half3 _1237 = half3(color) * half(weight);
    r_samples.color = float3(half3(r_samples.color) + _1237);
    r_samples.weight = float(half(r_samples.weight) + half(weight));
    half _1245 = half(apart_squared) * half(p_curve);
    float box_weight = float(exp(_1245));
    half3 _1249 = half3(color) * half(box_weight);
    r_samples.box_center = float3(half3(r_samples.box_center) + _1249);
    half3 _1254 = half3(color) * half3(color);
    half3 _1256 = _1254 * half(box_weight);
    r_samples.box_square = float3(half3(r_samples.box_square) + _1256);
    r_samples.box_weight = float(half(r_samples.box_weight) + half(box_weight));
    r_samples.box_min = float3(min(half3(r_samples.box_min), half3(color)));
    r_samples.box_max = float3(max(half3(r_samples.box_max), half3(color)));
}

static inline __attribute__((always_inline))
float3 history_filtered(thread const float2& p_uv, constant Params& params, texture2d<float> source_history, sampler source_historySmplr)
{
    float2 texel_size = float2(1.0) / params.output_size;
    float2 position = p_uv * params.output_size;
    float2 center = floor(position - float2(0.5)) + float2(0.5);
    float2 f = position - center;
    half2 _1132 = half2(f) * half(0.5);
    half2 _1134 = half2(half(1.0));
    half2 _1135 = _1134 - _1132;
    half2 _1137 = half2(f) * _1135;
    half2 _1139 = half2(half(-0.5));
    half2 _1140 = _1139 + _1137;
    float2 w0 = float2(half2(f) * _1140);
    half2 _1145 = half2(f) * half2(f);
    half2 _1148 = half2(f) * half(1.5);
    half2 _1150 = half2(half(-2.5));
    half2 _1151 = _1150 + _1148;
    half2 _1152 = _1145 * _1151;
    half2 _1154 = half2(half(1.0));
    float2 w1 = float2(_1154 + _1152);
    half2 _1158 = half2(f) * half(1.5);
    half2 _1160 = half2(half(2.0));
    half2 _1161 = _1160 - _1158;
    half2 _1163 = half2(f) * _1161;
    half2 _1165 = half2(half(0.5));
    half2 _1166 = _1165 + _1163;
    float2 w2 = float2(half2(f) * _1166);
    half2 _1171 = half2(f) * half2(f);
    half2 _1174 = half2(f) * half(0.5);
    half2 _1176 = half2(half(-0.5));
    half2 _1177 = _1176 + _1174;
    float2 w3 = float2(_1171 * _1177);
    float2 w12 = float2(half2(w1) + half2(w2));
    float2 uv0 = (center - float2(1.0)) * texel_size;
    float2 uv12 = (center + float2(half2(w2) / half2(w12))) * texel_size;
    float2 uv3 = (center + float2(2.0)) * texel_size;
    float3 param = source_history.sample(source_historySmplr, uv12, level(0.0)).xyz;
    float3 _266 = tonemap(param);
    float3 sum = _266 * float(half(w12.x) * half(w12.y));
    float3 param_1 = source_history.sample(source_historySmplr, float2(uv12.x, uv0.y), level(0.0)).xyz;
    float3 _282 = tonemap(param_1);
    sum += (_282 * float(half(w12.x) * half(w0.y)));
    float3 param_2 = source_history.sample(source_historySmplr, float2(uv0.x, uv12.y), level(0.0)).xyz;
    float3 _300 = tonemap(param_2);
    sum += (_300 * float(half(w0.x) * half(w12.y)));
    float3 param_3 = source_history.sample(source_historySmplr, float2(uv3.x, uv12.y), level(0.0)).xyz;
    float3 _318 = tonemap(param_3);
    sum += (_318 * float(half(w3.x) * half(w12.y)));
    float3 param_4 = source_history.sample(source_historySmplr, float2(uv12.x, uv3.y), level(0.0)).xyz;
    float3 _336 = tonemap(param_4);
    sum += (_336 * float(half(w12.x) * half(w3.y)));
    half _1202 = half(w12.x) * half(w12.y);
    half _1205 = half(w12.x) * half(w0.y);
    half _1206 = _1202 + _1205;
    half _1209 = half(w0.x) * half(w12.y);
    half _1210 = _1206 + _1209;
    half _1213 = half(w3.x) * half(w12.y);
    half _1214 = _1210 + _1213;
    half _1217 = half(w12.x) * half(w3.y);
    float weight = float(_1214 + _1217);
    half3 _1220 = half3(half(weight));
    half3 _1222 = half3(sum) / _1220;
    float3 _381 = float3(clamp(_1222, half3(float3(0.0)), half3(float3(1.0))));
    return _381;
}

static inline __attribute__((always_inline))
float3 tonemap_inverse(thread float3& p_color)
{
    p_color /= float3(fast::max(1.5624755178578197956085205078125e-05, 1.0 - fast::max(p_color.x, fast::max(p_color.y, p_color.z))));
    return p_color;
}

static inline __attribute__((always_inline))
float3 float_color_dither_noise(thread const float2& p_pixel)
{
    return fract(float3(dot(float2(171.0, 231.0), p_pixel + float2(0.535000026226043701171875, 8.715000152587890625))) / float3(103.0, 71.0, 97.0));
}

static inline __attribute__((always_inline))
float3 float_color_dither(thread const float3& p_color, thread const float3& p_noise)
{
    float3 color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    float3 power = as_type<float3>(as_type<uint3>(fast::max(color, float3(6.103515625e-05))) & uint3(2139095040u));
    float3 step_size = power * float3(0.015625, 0.015625, 0.03125);
    return floor((color / step_size) + p_noise) * step_size;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 jittered_uv = fast::clamp(in.uv_interp + (params.jitter * params.part_texel_size), float2(0.0), float2(1.0));
    int2 texel = min(int2(jittered_uv * params.part_size), (int2(params.part_size) - int2(1)));
    float4 motion_edge = spvDescriptorSet0.source_motion_edge.read(uint2(texel), 0);
    float2 motion = motion_edge.xy;
    float edge = motion_edge.z;
    float motion_length = fast::min(length(motion * params.output_size), 1000.0);
    float kernel_min = fast::max(1.0, 0.300000011920928955078125 + (0.300000011920928955078125 * params.scale));
    float kernel0 = 0.5 * mix(params.scale, kernel_min, float(half(0.25) * half(edge)));
    half _955 = half(motion_length) * half(0.0199999995529651641845703125);
    half _958 = clamp(_955, half(0.0), half(1.0));
    float curve = float(mix(half(-2.0), half(-3.0), _958));
    float2 apart = ((float2(texel) + float2(0.5)) - params.jitter) - (in.uv_interp * params.part_size);
    Samples samples;
    samples.color = float3(0.0);
    samples.weight = 0.0;
    samples.box_center = float3(0.0);
    samples.box_square = float3(0.0);
    samples.box_weight = 0.0;
    samples.box_min = float3(1.0);
    samples.box_max = float3(0.0);
    Samples param = samples;
    int2 param_1 = texel;
    int2 param_2 = int2(0, 1);
    float2 param_3 = apart;
    float param_4 = float(half(kernel0) * half(kernel0));
    float param_5 = curve;
    add_sample(param, param_1, param_2, param_3, param_4, param_5, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param;
    Samples param_6 = samples;
    int2 param_7 = texel;
    int2 param_8 = int2(1, 0);
    float2 param_9 = apart;
    float param_10 = float(half(kernel0) * half(kernel0));
    float param_11 = curve;
    add_sample(param_6, param_7, param_8, param_9, param_10, param_11, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_6;
    Samples param_12 = samples;
    int2 param_13 = texel;
    int2 param_14 = int2(-1, 0);
    float2 param_15 = apart;
    float param_16 = float(half(kernel0) * half(kernel0));
    float param_17 = curve;
    add_sample(param_12, param_13, param_14, param_15, param_16, param_17, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_12;
    Samples param_18 = samples;
    int2 param_19 = texel;
    int2 param_20 = int2(0);
    float2 param_21 = apart;
    float param_22 = float(half(kernel0) * half(kernel0));
    float param_23 = curve;
    add_sample(param_18, param_19, param_20, param_21, param_22, param_23, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_18;
    Samples param_24 = samples;
    int2 param_25 = texel;
    int2 param_26 = int2(0, -1);
    float2 param_27 = apart;
    float param_28 = float(half(kernel0) * half(kernel0));
    float param_29 = curve;
    add_sample(param_24, param_25, param_26, param_27, param_28, param_29, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_24;
    half3 _978 = half3(half(samples.box_weight));
    float3 box_center = float3(half3(samples.box_center) / _978);
    half3 _982 = half3(half(samples.box_weight));
    half3 _984 = half3(samples.box_square) / _982;
    half3 _987 = half3(box_center) * half3(box_center);
    half3 _988 = _984 - _987;
    half3 _989 = abs(_988);
    float3 box_deviation = float3(sqrt(_989));
    half _993 = max(half(samples.box_max.y), half(samples.box_max.z));
    half _995 = max(half(samples.box_max.x), _993);
    half _997 = half(1.0) - _995;
    float overshoot = float(half(0.07500000298023223876953125) * _997);
    half3 _1001 = half3(half(samples.weight));
    half3 _1003 = half3(samples.color) / _1001;
    half3 _1005 = half3(half(0.07500000298023223876953125));
    half3 _1007 = half3(samples.box_min) - _1005;
    half3 _1009 = max(half3(float3(0.0)), _1007);
    half3 _1011 = half3(half(overshoot));
    half3 _1013 = half3(samples.box_max) + _1011;
    half3 _1015 = min(half3(float3(1.0)), _1013);
    float3 color = float3(clamp(_1003, _1009, _1015));
    float color_weight = float(half(samples.weight) * half(0.3333333432674407958984375));
    float2 history_uv = in.uv_interp - (motion * 0.5);
    if (!(params.reset != 0u))
    {
        history_uv = fast::clamp(history_uv, float2(0.0), float2(1.0));
        float3 history;
        if (motion_length > 0.00999999977648258209228515625)
        {
            float2 param_30 = history_uv;
            history = history_filtered(param_30, params, spvDescriptorSet0.source_history, spvDescriptorSet0.source_historySmplr);
        }
        else
        {
            float3 param_31 = spvDescriptorSet0.source_history.sample(spvDescriptorSet0.source_historySmplr, history_uv, level(0.0)).xyz;
            float3 _736 = tonemap(param_31);
            history = _736;
        }
        float history_weight = float(half(1.0) - half(edge));
        half _1025 = half(color_weight) * half(10.0);
        half _1028 = half(10.0) * half(motion_length);
        half _1031 = clamp(_1028, half(0.0), half(1.0));
        half _1033 = mix(half(history_weight), _1025, _1031);
        history_weight = float(min(half(history_weight), _1033));
        half _1038 = half(motion_length) * half(0.0500000007450580596923828125);
        half _1041 = clamp(_1038, half(0.0), half(1.0));
        half _1044 = mix(half(history_weight), half(color_weight), _1041);
        history_weight = float(min(half(history_weight), _1044));
        half _1049 = half(motion_length) * half(0.0500000007450580596923828125);
        half _1052 = clamp(_1049, half(0.0), half(1.0));
        float3 box_size = box_deviation * mix(params.box_scale, 1.0, float(max(half(edge), _1052)));
        half3 _1057 = half3(box_center) - half3(box_size);
        float3 box_min = float3(max(half3(samples.box_min), _1057));
        half3 _1062 = half3(box_center) + half3(box_size);
        float3 box_max = float3(min(half3(samples.box_max), _1062));
        float3 clamped = float3(clamp(half3(history), half3(box_min), half3(box_max)));
        float uncovered = 0.0;
        if (params.last_part.x > 0.0)
        {
            float last_moved = spvDescriptorSet0.source_last_motion_edge.sample(spvDescriptorSet0.source_last_motion_edgeSmplr, (history_uv * params.last_part), level(0.0)).w;
            uncovered = fast::clamp((abs(last_moved - motion_edge.w) * params.output_size.x) - 0.5, 0.0, 1.0);
        }
        float contribution = 1.0;
        if (any(clamped != history))
        {
            float _833;
            if ((abs(motion.x) + abs(motion.y)) > 9.9999999747524270787835121154785e-07)
            {
                _833 = 0.0;
            }
            else
            {
                _833 = params.still_contribution;
            }
            contribution = _833;
        }
        half3 _1070 = half3(half(contribution));
        history = float3(mix(half3(clamped), half3(history), _1070));
        half3 _1075 = half3(half(uncovered));
        history = float3(mix(half3(history), half3(box_center), _1075));
        half _1081 = min(half(history_weight), half(0.100000001490116119384765625));
        half _1084 = half(1.0) - half(uncovered);
        half _1086 = half(contribution) * _1084;
        history_weight = float(mix(_1081, half(history_weight), _1086));
        half _1091 = half(history_weight) + half(color_weight);
        half _1093 = max(half(9.9999997473787516355514526367188e-05), _1091);
        half _1095 = half(color_weight) / _1093;
        half _1098 = clamp(_1095, half(0.0), half(1.0));
        half3 _1099 = half3(_1098);
        color = float3(mix(half3(history), half3(color), _1099));
    }
    else
    {
        half _1105 = half(0.100000001490116119384765625) + half(color_weight);
        half _1107 = max(half(9.9999997473787516355514526367188e-05), _1105);
        half _1109 = half(color_weight) / _1107;
        half _1112 = clamp(_1109, half(0.0), half(1.0));
        half3 _1113 = half3(_1112);
        color = float3(mix(half3(box_center), half3(color), _1113));
    }
    float3 param_32 = color;
    float3 _885 = tonemap_inverse(param_32);
    float3 linear_color = _885;
    out.frag_color = float4(linear_color, 1.0);
    if (params.dither != 0)
    {
        float2 param_33 = gl_FragCoord.xy + float2(params.noise_offset);
        float3 _noise = float_color_dither_noise(param_33);
        if (params.dither == 1)
        {
            float3 param_34 = out.frag_color.xyz;
            float3 param_35 = _noise;
            float3 _922 = float_color_dither(param_34, param_35);
            out.frag_color.x = _922.x;
            out.frag_color.y = _922.y;
            out.frag_color.z = _922.z;
        }
        else
        {
            float4 _937 = out.frag_color;
            float3 _939 = _937.xyz + ((_noise - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _939.x;
            out.frag_color.y = _939.y;
            out.frag_color.z = _939.z;
        }
    }
    return out;
}

