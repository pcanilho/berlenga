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
    float y = p_base - 1.0;
    float y2 = y * y;
    return ((0.75 * y) + y2) * y2;
}

static inline __attribute__((always_inline))
void add_sample(thread Samples& r_samples, thread const int2& p_texel, thread const int2& p_offset, thread const float2& p_distance, thread const float& p_kernel, thread const float& p_curve, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    int2 texel = clamp(p_texel + p_offset, int2(0), int2(params.part_size) - int2(1));
    float4 param = source_color.read(uint2(texel), 0);
    float4 _418 = tonemap(param);
    float4 color = _418;
    float2 apart = p_distance + float2(p_offset);
    float apart_squared = dot(apart, apart);
    float param_1 = fast::clamp(apart_squared * p_kernel, 0.0, 1.0);
    float weight = fast_lanczos(param_1);
    r_samples.color += (color * weight);
    r_samples.weight += weight;
    float box_weight = exp(apart_squared * p_curve);
    r_samples.box_center += (color * box_weight);
    r_samples.box_square += ((color * color) * box_weight);
    r_samples.box_weight += box_weight;
    r_samples.box_min = fast::min(r_samples.box_min, color);
    r_samples.box_max = fast::max(r_samples.box_max, color);
}

static inline __attribute__((always_inline))
float4 history_filtered(thread const float2& p_uv, constant Params& params, texture2d<float> source_history, sampler source_historySmplr)
{
    float2 texel_size = float2(1.0) / params.output_size;
    float2 position = p_uv * params.output_size;
    float2 center = floor(position - float2(0.5)) + float2(0.5);
    float2 f = position - center;
    float2 w0 = f * (float2(-0.5) + (f * (float2(1.0) - (f * 0.5))));
    float2 w1 = float2(1.0) + ((f * f) * (float2(-2.5) + (f * 1.5)));
    float2 w2 = f * (float2(0.5) + (f * (float2(2.0) - (f * 1.5))));
    float2 w3 = (f * f) * (float2(-0.5) + (f * 0.5));
    float2 w12 = w1 + w2;
    float2 uv0 = (center - float2(1.0)) * texel_size;
    float2 uv12 = (center + (w2 / w12)) * texel_size;
    float2 uv3 = (center + float2(2.0)) * texel_size;
    float4 param = source_history.sample(source_historySmplr, uv12, level(0.0));
    float4 _283 = tonemap(param);
    float4 sum = _283 * (w12.x * w12.y);
    float4 param_1 = source_history.sample(source_historySmplr, float2(uv12.x, uv0.y), level(0.0));
    float4 _298 = tonemap(param_1);
    sum += (_298 * (w12.x * w0.y));
    float4 param_2 = source_history.sample(source_historySmplr, float2(uv0.x, uv12.y), level(0.0));
    float4 _315 = tonemap(param_2);
    sum += (_315 * (w0.x * w12.y));
    float4 param_3 = source_history.sample(source_historySmplr, float2(uv3.x, uv12.y), level(0.0));
    float4 _332 = tonemap(param_3);
    sum += (_332 * (w3.x * w12.y));
    float4 param_4 = source_history.sample(source_historySmplr, float2(uv12.x, uv3.y), level(0.0));
    float4 _349 = tonemap(param_4);
    sum += (_349 * (w12.x * w3.y));
    float weight = ((((w12.x * w12.y) + (w12.x * w0.y)) + (w0.x * w12.y)) + (w3.x * w12.y)) + (w12.x * w3.y);
    float4 _394 = fast::clamp(sum / float4(weight), float4(0.0), float4(1.0));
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
    float kernel0 = 0.5 * mix(params.scale, kernel_min, 0.25 * edge);
    float curve = mix(-2.0, -3.0, fast::clamp(motion_length * 0.0199999995529651641845703125, 0.0, 1.0));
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
    float param_4 = kernel0 * kernel0;
    float param_5 = curve;
    add_sample(param, param_1, param_2, param_3, param_4, param_5, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param;
    Samples param_6 = samples;
    int2 param_7 = texel;
    int2 param_8 = int2(1, 0);
    float2 param_9 = apart;
    float param_10 = kernel0 * kernel0;
    float param_11 = curve;
    add_sample(param_6, param_7, param_8, param_9, param_10, param_11, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_6;
    Samples param_12 = samples;
    int2 param_13 = texel;
    int2 param_14 = int2(-1, 0);
    float2 param_15 = apart;
    float param_16 = kernel0 * kernel0;
    float param_17 = curve;
    add_sample(param_12, param_13, param_14, param_15, param_16, param_17, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_12;
    Samples param_18 = samples;
    int2 param_19 = texel;
    int2 param_20 = int2(0);
    float2 param_21 = apart;
    float param_22 = kernel0 * kernel0;
    float param_23 = curve;
    add_sample(param_18, param_19, param_20, param_21, param_22, param_23, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_18;
    Samples param_24 = samples;
    int2 param_25 = texel;
    int2 param_26 = int2(0, -1);
    float2 param_27 = apart;
    float param_28 = kernel0 * kernel0;
    float param_29 = curve;
    add_sample(param_24, param_25, param_26, param_27, param_28, param_29, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
    samples = param_24;
    float4 box_center = samples.box_center / float4(samples.box_weight);
    float4 box_deviation = sqrt(abs((samples.box_square / float4(samples.box_weight)) - (box_center * box_center)));
    float overshoot = 0.07500000298023223876953125 * (1.0 - fast::max(samples.box_max.x, fast::max(samples.box_max.y, samples.box_max.z)));
    float4 color = fast::clamp(samples.color / float4(samples.weight), fast::max(float4(0.0), samples.box_min - float4(0.07500000298023223876953125)), fast::min(float4(1.0), samples.box_max + float4(overshoot)));
    float color_weight = samples.weight * 0.3333333432674407958984375;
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
        float history_weight = 1.0 - edge;
        history_weight = fast::min(history_weight, mix(history_weight, color_weight * 10.0, fast::clamp(10.0 * motion_length, 0.0, 1.0)));
        history_weight = fast::min(history_weight, mix(history_weight, color_weight, fast::clamp(motion_length * 0.0500000007450580596923828125, 0.0, 1.0)));
        float4 box_size = box_deviation * mix(params.box_scale, 1.0, fast::max(edge, fast::clamp(motion_length * 0.0500000007450580596923828125, 0.0, 1.0)));
        float4 box_min = fast::max(samples.box_min, box_center - box_size);
        float4 box_max = fast::min(samples.box_max, box_center + box_size);
        float4 clamped = fast::clamp(history, box_min, box_max);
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
        history = mix(clamped, history, float4(contribution));
        history = mix(history, box_center, float4(uncovered));
        history_weight = mix(fast::min(history_weight, 0.100000001490116119384765625), history_weight, contribution * (1.0 - uncovered));
        color = mix(history, color, float4(fast::clamp(color_weight / fast::max(9.9999997473787516355514526367188e-05, history_weight + color_weight), 0.0, 1.0)));
    }
    else
    {
        color = mix(box_center, color, float4(fast::clamp(color_weight / fast::max(9.9999997473787516355514526367188e-05, 0.100000001490116119384765625 + color_weight), 0.0, 1.0)));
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

