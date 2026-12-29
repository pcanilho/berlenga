#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Samples
{
    float4 color;
    float weight;
    float4 box_center;
    float4 box_square;
    float box_weight;
    float4 box_min;
    float4 box_max;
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
float4 tonemap(thread float4& p_color)
{
    p_color = fast::min(float4(64000.0), fast::max(float4(0.0), p_color));
    float _114 = p_color.x;
    float _117 = p_color.y;
    float _120 = p_color.z;
    float4 _124 = p_color;
    float3 _127 = _124.xyz / float3(1.0 + fast::max(_114, fast::max(_117, _120)));
    p_color.x = _127.x;
    p_color.y = _127.y;
    p_color.z = _127.z;
    return p_color;
}

static inline __attribute__((always_inline))
float fast_lanczos(thread const float& p_base)
{
    float y = float(half(p_base) - half(1.0));
    float y2 = float(half(y) * half(y));
    half _1131 = half(0.75) * half(y);
    half _1133 = _1131 + half(y2);
    return float(_1133 * half(y2));
}

static inline __attribute__((always_inline))
void add_sample(thread Samples& r_samples, thread const int2& p_texel, thread const int2& p_offset, thread const float2& p_distance, thread const float& p_kernel, thread const float& p_curve, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    int2 texel = clamp(p_texel + p_offset, int2(0), int2(params.part_size) - int2(1));
    float4 param = source_color.read(uint2(texel), 0);
    float4 _418 = tonemap(param);
    float4 color = _418;
    float2 apart = p_distance + float2(p_offset);
    float apart_squared = float(dot(half2(apart), half2(apart)));
    half _1237 = half(apart_squared) * half(p_kernel);
    float param_1 = float(clamp(_1237, half(0.0), half(1.0)));
    float weight = fast_lanczos(param_1);
    half4 _1243 = half4(color) * half(weight);
    r_samples.color = float4(half4(r_samples.color) + _1243);
    r_samples.weight = float(half(r_samples.weight) + half(weight));
    half _1251 = half(apart_squared) * half(p_curve);
    float box_weight = float(exp(_1251));
    half4 _1255 = half4(color) * half(box_weight);
    r_samples.box_center = float4(half4(r_samples.box_center) + _1255);
    half4 _1260 = half4(color) * half4(color);
    half4 _1262 = _1260 * half(box_weight);
    r_samples.box_square = float4(half4(r_samples.box_square) + _1262);
    r_samples.box_weight = float(half(r_samples.box_weight) + half(box_weight));
    r_samples.box_min = float4(min(half4(r_samples.box_min), half4(color)));
    r_samples.box_max = float4(max(half4(r_samples.box_max), half4(color)));
}

static inline __attribute__((always_inline))
float4 history_filtered(thread const float2& p_uv, constant Params& params, texture2d<float> source_history, sampler source_historySmplr)
{
    float2 texel_size = float2(1.0) / params.output_size;
    float2 position = p_uv * params.output_size;
    float2 center = floor(position - float2(0.5)) + float2(0.5);
    float2 f = position - center;
    half2 _1138 = half2(f) * half(0.5);
    half2 _1140 = half2(half(1.0));
    half2 _1141 = _1140 - _1138;
    half2 _1143 = half2(f) * _1141;
    half2 _1145 = half2(half(-0.5));
    half2 _1146 = _1145 + _1143;
    float2 w0 = float2(half2(f) * _1146);
    half2 _1151 = half2(f) * half2(f);
    half2 _1154 = half2(f) * half(1.5);
    half2 _1156 = half2(half(-2.5));
    half2 _1157 = _1156 + _1154;
    half2 _1158 = _1151 * _1157;
    half2 _1160 = half2(half(1.0));
    float2 w1 = float2(_1160 + _1158);
    half2 _1164 = half2(f) * half(1.5);
    half2 _1166 = half2(half(2.0));
    half2 _1167 = _1166 - _1164;
    half2 _1169 = half2(f) * _1167;
    half2 _1171 = half2(half(0.5));
    half2 _1172 = _1171 + _1169;
    float2 w2 = float2(half2(f) * _1172);
    half2 _1177 = half2(f) * half2(f);
    half2 _1180 = half2(f) * half(0.5);
    half2 _1182 = half2(half(-0.5));
    half2 _1183 = _1182 + _1180;
    float2 w3 = float2(_1177 * _1183);
    float2 w12 = float2(half2(w1) + half2(w2));
    float2 uv0 = (center - float2(1.0)) * texel_size;
    float2 uv12 = (center + float2(half2(w2) / half2(w12))) * texel_size;
    float2 uv3 = (center + float2(2.0)) * texel_size;
    float4 param = source_history.sample(source_historySmplr, uv12, level(0.0));
    float4 _283 = tonemap(param);
    float4 sum = _283 * float(half(w12.x) * half(w12.y));
    float4 param_1 = source_history.sample(source_historySmplr, float2(uv12.x, uv0.y), level(0.0));
    float4 _298 = tonemap(param_1);
    sum += (_298 * float(half(w12.x) * half(w0.y)));
    float4 param_2 = source_history.sample(source_historySmplr, float2(uv0.x, uv12.y), level(0.0));
    float4 _315 = tonemap(param_2);
    sum += (_315 * float(half(w0.x) * half(w12.y)));
    float4 param_3 = source_history.sample(source_historySmplr, float2(uv3.x, uv12.y), level(0.0));
    float4 _332 = tonemap(param_3);
    sum += (_332 * float(half(w3.x) * half(w12.y)));
    float4 param_4 = source_history.sample(source_historySmplr, float2(uv12.x, uv3.y), level(0.0));
    float4 _349 = tonemap(param_4);
    sum += (_349 * float(half(w12.x) * half(w3.y)));
    half _1208 = half(w12.x) * half(w12.y);
    half _1211 = half(w12.x) * half(w0.y);
    half _1212 = _1208 + _1211;
    half _1215 = half(w0.x) * half(w12.y);
    half _1216 = _1212 + _1215;
    half _1219 = half(w3.x) * half(w12.y);
    half _1220 = _1216 + _1219;
    half _1223 = half(w12.x) * half(w3.y);
    float weight = float(_1220 + _1223);
    half4 _1226 = half4(half(weight));
    half4 _1228 = half4(sum) / _1226;
    float4 _394 = float4(clamp(_1228, half4(float4(0.0)), half4(float4(1.0))));
    return _394;
}

static inline __attribute__((always_inline))
float4 tonemap_inverse(thread float4& p_color)
{
    float _139 = p_color.x;
    float _141 = p_color.y;
    float _143 = p_color.z;
    float4 _148 = p_color;
    float3 _151 = _148.xyz / float3(fast::max(1.5624755178578197956085205078125e-05, 1.0 - fast::max(_139, fast::max(_141, _143))));
    p_color.x = _151.x;
    p_color.y = _151.y;
    p_color.z = _151.z;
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
    half _961 = half(motion_length) * half(0.0199999995529651641845703125);
    half _964 = clamp(_961, half(0.0), half(1.0));
    float curve = float(mix(half(-2.0), half(-3.0), _964));
    float2 apart = ((float2(texel) + float2(0.5)) - params.jitter) - (in.uv_interp * params.part_size);
    Samples samples;
    samples.color = float4(0.0);
    samples.weight = 0.0;
    samples.box_center = float4(0.0);
    samples.box_square = float4(0.0);
    samples.box_weight = 0.0;
    samples.box_min = float4(1.0);
    samples.box_max = float4(0.0);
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
    half4 _984 = half4(half(samples.box_weight));
    float4 box_center = float4(half4(samples.box_center) / _984);
    half4 _988 = half4(half(samples.box_weight));
    half4 _990 = half4(samples.box_square) / _988;
    half4 _993 = half4(box_center) * half4(box_center);
    half4 _994 = _990 - _993;
    half4 _995 = abs(_994);
    float4 box_deviation = float4(sqrt(_995));
    half _999 = max(half(samples.box_max.y), half(samples.box_max.z));
    half _1001 = max(half(samples.box_max.x), _999);
    half _1003 = half(1.0) - _1001;
    float overshoot = float(half(0.07500000298023223876953125) * _1003);
    half4 _1007 = half4(half(samples.weight));
    half4 _1009 = half4(samples.color) / _1007;
    half4 _1011 = half4(half(0.07500000298023223876953125));
    half4 _1013 = half4(samples.box_min) - _1011;
    half4 _1015 = max(half4(float4(0.0)), _1013);
    half4 _1017 = half4(half(overshoot));
    half4 _1019 = half4(samples.box_max) + _1017;
    half4 _1021 = min(half4(float4(1.0)), _1019);
    float4 color = float4(clamp(_1009, _1015, _1021));
    float color_weight = float(half(samples.weight) * half(0.3333333432674407958984375));
    float2 history_uv = in.uv_interp - (motion * 0.5);
    if (!(params.reset != 0u))
    {
        history_uv = fast::clamp(history_uv, float2(0.0), float2(1.0));
        float4 history;
        if (motion_length > 0.00999999977648258209228515625)
        {
            float2 param_30 = history_uv;
            history = history_filtered(param_30, params, spvDescriptorSet0.source_history, spvDescriptorSet0.source_historySmplr);
        }
        else
        {
            float4 param_31 = spvDescriptorSet0.source_history.sample(spvDescriptorSet0.source_historySmplr, history_uv, level(0.0));
            float4 _746 = tonemap(param_31);
            history = _746;
        }
        float history_weight = float(half(1.0) - half(edge));
        half _1031 = half(color_weight) * half(10.0);
        half _1034 = half(10.0) * half(motion_length);
        half _1037 = clamp(_1034, half(0.0), half(1.0));
        half _1039 = mix(half(history_weight), _1031, _1037);
        history_weight = float(min(half(history_weight), _1039));
        half _1044 = half(motion_length) * half(0.0500000007450580596923828125);
        half _1047 = clamp(_1044, half(0.0), half(1.0));
        half _1050 = mix(half(history_weight), half(color_weight), _1047);
        history_weight = float(min(half(history_weight), _1050));
        half _1055 = half(motion_length) * half(0.0500000007450580596923828125);
        half _1058 = clamp(_1055, half(0.0), half(1.0));
        float4 box_size = box_deviation * mix(params.box_scale, 1.0, float(max(half(edge), _1058)));
        half4 _1063 = half4(box_center) - half4(box_size);
        float4 box_min = float4(max(half4(samples.box_min), _1063));
        half4 _1068 = half4(box_center) + half4(box_size);
        float4 box_max = float4(min(half4(samples.box_max), _1068));
        float4 clamped = float4(clamp(half4(history), half4(box_min), half4(box_max)));
        float uncovered = 0.0;
        if (params.last_part.x > 0.0)
        {
            float last_moved = spvDescriptorSet0.source_last_motion_edge.sample(spvDescriptorSet0.source_last_motion_edgeSmplr, (history_uv * params.last_part), level(0.0)).w;
            uncovered = fast::clamp((abs(last_moved - motion_edge.w) * params.output_size.x) - 0.5, 0.0, 1.0);
        }
        float contribution = 1.0;
        if (any(clamped != history))
        {
            float _843;
            if ((abs(motion.x) + abs(motion.y)) > 9.9999999747524270787835121154785e-07)
            {
                _843 = 0.0;
            }
            else
            {
                _843 = params.still_contribution;
            }
            contribution = _843;
        }
        half4 _1076 = half4(half(contribution));
        history = float4(mix(half4(clamped), half4(history), _1076));
        half4 _1081 = half4(half(uncovered));
        history = float4(mix(half4(history), half4(box_center), _1081));
        half _1087 = min(half(history_weight), half(0.100000001490116119384765625));
        half _1090 = half(1.0) - half(uncovered);
        half _1092 = half(contribution) * _1090;
        history_weight = float(mix(_1087, half(history_weight), _1092));
        half _1097 = half(history_weight) + half(color_weight);
        half _1099 = max(half(9.9999997473787516355514526367188e-05), _1097);
        half _1101 = half(color_weight) / _1099;
        half _1104 = clamp(_1101, half(0.0), half(1.0));
        half4 _1105 = half4(_1104);
        color = float4(mix(half4(history), half4(color), _1105));
    }
    else
    {
        half _1111 = half(0.100000001490116119384765625) + half(color_weight);
        half _1113 = max(half(9.9999997473787516355514526367188e-05), _1111);
        half _1115 = half(color_weight) / _1113;
        half _1118 = clamp(_1115, half(0.0), half(1.0));
        half4 _1119 = half4(_1118);
        color = float4(mix(half4(box_center), half4(color), _1119));
    }
    float4 param_32 = color;
    float4 _895 = tonemap_inverse(param_32);
    float4 linear_color = _895;
    out.frag_color = linear_color;
    if (params.dither != 0)
    {
        float2 param_33 = gl_FragCoord.xy + float2(params.noise_offset);
        float3 _noise = float_color_dither_noise(param_33);
        if (params.dither == 1)
        {
            float3 param_34 = out.frag_color.xyz;
            float3 param_35 = _noise;
            float3 _928 = float_color_dither(param_34, param_35);
            out.frag_color.x = _928.x;
            out.frag_color.y = _928.y;
            out.frag_color.z = _928.z;
        }
        else
        {
            float4 _943 = out.frag_color;
            float3 _945 = _943.xyz + ((_noise - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _945.x;
            out.frag_color.y = _945.y;
            out.frag_color.z = _945.z;
        }
    }
    return out;
}

