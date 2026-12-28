#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_float3 bcs;
    float luminance_multiplier;
    float2 src_pixel_size;
    float2 dest_pixel_size;
    float glow_intensity;
    float glow_map_strength;
    float exposure;
    float white;
    float4 tonemapper_params;
    float output_max_value;
    float night_luminance;
    float2 part_uv_scale;
    float2 vignette_tan;
    float2 pad;
};

constant bool tonemapper_linear_tmp [[function_constant(8)]];
constant bool tonemapper_linear = is_function_constant_defined(tonemapper_linear_tmp) ? tonemapper_linear_tmp : false;
constant bool tonemapper_reinhard_tmp [[function_constant(9)]];
constant bool tonemapper_reinhard = is_function_constant_defined(tonemapper_reinhard_tmp) ? tonemapper_reinhard_tmp : false;
constant bool tonemapper_filmic_tmp [[function_constant(10)]];
constant bool tonemapper_filmic = is_function_constant_defined(tonemapper_filmic_tmp) ? tonemapper_filmic_tmp : false;
constant bool tonemapper_aces_tmp [[function_constant(11)]];
constant bool tonemapper_aces = is_function_constant_defined(tonemapper_aces_tmp) ? tonemapper_aces_tmp : false;
constant bool use_night_vision_tmp [[function_constant(18)]];
constant bool use_night_vision = is_function_constant_defined(use_night_vision_tmp) ? use_night_vision_tmp : false;
constant bool use_natural_vignetting_tmp [[function_constant(19)]];
constant bool use_natural_vignetting = is_function_constant_defined(use_natural_vignetting_tmp) ? use_natural_vignetting_tmp : false;
constant bool use_bcs_tmp [[function_constant(0)]];
constant bool use_bcs = is_function_constant_defined(use_bcs_tmp) ? use_bcs_tmp : false;
constant bool use_color_correction_tmp [[function_constant(3)]];
constant bool use_color_correction = is_function_constant_defined(use_color_correction_tmp) ? use_color_correction_tmp : false;
constant bool convert_to_srgb_tmp [[function_constant(7)]];
constant bool convert_to_srgb = is_function_constant_defined(convert_to_srgb_tmp) ? convert_to_srgb_tmp : false;
constant bool _676 = (!convert_to_srgb);
constant bool deband_8_bit_tmp [[function_constant(5)]];
constant bool deband_8_bit = is_function_constant_defined(deband_8_bit_tmp) ? deband_8_bit_tmp : false;
constant bool deband_10_bit_tmp [[function_constant(6)]];
constant bool deband_10_bit = is_function_constant_defined(deband_10_bit_tmp) ? deband_10_bit_tmp : false;
constant bool use_glow_tmp [[function_constant(1)]];
constant bool use_glow = is_function_constant_defined(use_glow_tmp) ? use_glow_tmp : false;
constant bool use_glow_map_tmp [[function_constant(2)]];
constant bool use_glow_map = is_function_constant_defined(use_glow_map_tmp) ? use_glow_map_tmp : false;
constant bool use_fxaa_tmp [[function_constant(4)]];
constant bool use_fxaa = is_function_constant_defined(use_fxaa_tmp) ? use_fxaa_tmp : false;
constant bool tonemapper_agx_tmp [[function_constant(12)]];
constant bool tonemapper_agx = is_function_constant_defined(tonemapper_agx_tmp) ? tonemapper_agx_tmp : false;
constant bool glow_mode_add_tmp [[function_constant(13)]];
constant bool glow_mode_add = is_function_constant_defined(glow_mode_add_tmp) ? glow_mode_add_tmp : false;
constant bool glow_mode_screen_tmp [[function_constant(14)]];
constant bool glow_mode_screen = is_function_constant_defined(glow_mode_screen_tmp) ? glow_mode_screen_tmp : false;
constant bool glow_mode_softlight_tmp [[function_constant(15)]];
constant bool glow_mode_softlight = is_function_constant_defined(glow_mode_softlight_tmp) ? glow_mode_softlight_tmp : false;
constant bool glow_mode_replace_tmp [[function_constant(16)]];
constant bool glow_mode_replace = is_function_constant_defined(glow_mode_replace_tmp) ? glow_mode_replace_tmp : false;
constant bool glow_mode_mix_tmp [[function_constant(17)]];
constant bool glow_mode_mix = is_function_constant_defined(glow_mode_mix_tmp) ? glow_mode_mix_tmp : false;

struct spvDescriptorSetBuffer0
{
    texture2d<float> input_color [[id(0)]];
    texture2d<float> source_glow [[id(1)]];
    sampler source_glowSmplr [[id(2)]];
    texture2d<float> glow_map [[id(3)]];
    sampler glow_mapSmplr [[id(4)]];
    texture2d<float> source_color_correction [[id(5)]];
    sampler source_color_correctionSmplr [[id(6)]];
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
float3 night_vision(thread const float3& p_color, thread const float& p_luminance)
{
    float3 xyz = float3x3(float3(0.4124000072479248046875, 0.2125999927520751953125, 0.01930000074207782745361328125), float3(0.3576000034809112548828125, 0.715200006961822509765625, 0.119199998676776885986328125), float3(0.1805000007152557373046875, 0.072200000286102294921875, 0.950500011444091796875)) * fast::max(p_color, float3(0.0));
    float photopic = xyz.y * p_luminance;
    float rods = 1.0 - fast::clamp((log2(fast::max(photopic, 9.9999999600419720025001879548654e-13)) - (-7.643856048583984375)) / 9.9657840728759765625, 0.0, 1.0);
    if (rods <= 0.0)
    {
        return p_color;
    }
    float scotopic = fast::max(xyz.y * ((1.33000004291534423828125 * (1.0 + ((xyz.y + xyz.z) / fast::max(xyz.x, 9.999999717180685365747194737196e-10)))) - 1.67999994754791259765625), 0.0);
    float3 rod_color = float3(1.0499999523162841796875, 0.9700000286102294921875, 1.269999980926513671875) * (scotopic / 2.5959551334381103515625);
    return mix(p_color, rod_color, float3(rods));
}

static inline __attribute__((always_inline))
float natural_vignetting(thread const float2& p_uv, constant Params& params)
{
    float2 tan_xy = (((p_uv * params.part_uv_scale) * 2.0) - float2(1.0)) * params.vignette_tan;
    float cos2 = 1.0 / (1.0 + dot(tan_xy, tan_xy));
    return cos2 * cos2;
}

static inline __attribute__((always_inline))
float3 tonemap_reinhard(thread const float3& color, constant Params& params)
{
    float white_squared = params.tonemapper_params.x;
    return (color * (float3(1.0) + (color / float3(white_squared)))) / (float3(1.0) + (color / float3(params.output_max_value)));
}

static inline __attribute__((always_inline))
float3 tonemap_filmic(thread const float3& color, constant Params& params)
{
    float3 color_tonemapped = (((color * ((color * 0.87999999523162841796875) + float3(0.0599999986588954925537109375))) + float3(0.00200000009499490261077880859375)) / ((color * ((color * 0.87999999523162841796875) + float3(0.60000002384185791015625))) + float3(0.0599999986588954925537109375))) - float3(0.0333333350718021392822265625);
    return color_tonemapped / float3(params.tonemapper_params.x);
}

static inline __attribute__((always_inline))
float3 tonemap_aces(thread float3& color, constant Params& params)
{
    color *= float3x3(float3(1.07494199275970458984375, 0.638243973255157470703125, 0.08681400120258331298828125), float3(0.13680000603199005126953125, 1.63501203060150146484375, 0.02818799950182437896728515625), float3(0.0511200018227100372314453125, 0.24089400470256805419921875, 1.50798594951629638671875));
    float3 color_tonemapped = ((color * (color + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((color * ((color * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625));
    color_tonemapped *= float3x3(float3(1.60475003719329833984375, -0.5310800075531005859375, -0.0736699998378753662109375), float3(-0.10208000242710113525390625, 1.108129978179931640625, -0.00604999996721744537353515625), float3(-0.00326999998651444911956787109375, -0.07276000082492828369140625, 1.0760200023651123046875));
    return color_tonemapped / float3(params.tonemapper_params.x);
}

static inline __attribute__((always_inline))
float3 allenwp_curve(thread const float3& x, constant Params& params)
{
    float awp_shoulder_max = params.output_max_value - 0.180000007152557373046875;
    float awp_contrast = params.tonemapper_params.x;
    float awp_toe_a = params.tonemapper_params.y;
    float awp_slope = params.tonemapper_params.z;
    float awp_w = params.tonemapper_params.w;
    float3 s = x - float3(0.180000007152557373046875);
    float3 slope_s = s * awp_slope;
    s = (slope_s * (float3(1.0) + (s / float3(awp_w)))) / (float3(1.0) + (slope_s / float3(awp_shoulder_max)));
    s += float3(0.180000007152557373046875);
    float3 t = powr(x, float3(awp_contrast));
    t /= (t + float3(awp_toe_a));
    return select(s, t, x < float3(0.180000007152557373046875));
}

static inline __attribute__((always_inline))
float3 tonemap_agx(thread float3& color, constant Params& params)
{
    color = float3x3(float3(0.544814765453338623046875, 0.1404169499874114990234375, 0.088810421526432037353515625), float3(0.373787403106689453125, 0.754137575626373291015625, 0.17887175083160400390625), float3(0.081397853791713714599609375, 0.105445496737957000732421875, 0.73231780529022216796875)) * color;
    float3 param = color;
    color = allenwp_curve(param, params);
    color = fast::min(float3(params.output_max_value), color);
    color = float3x3(float3(1.9648873805999755859375, -0.299313366413116455078125, -0.1643527448177337646484375), float3(-0.85598850250244140625, 1.32639801502227783203125, -0.2381839752197265625), float3(-0.108898915350437164306640625, -0.0270846001803874969482421875, 1.40253674983978271484375)) * color;
    return color;
}

static inline __attribute__((always_inline))
float3 apply_tonemapping(thread float3& color, constant Params& params)
{
    if (tonemapper_linear)
    {
        return color;
    }
    color = fast::max(float3(0.0), color);
    if (tonemapper_reinhard)
    {
        float3 param = color;
        return tonemap_reinhard(param, params);
    }
    else
    {
        if (tonemapper_filmic)
        {
            float3 param_1 = color;
            return tonemap_filmic(param_1, params);
        }
        else
        {
            if (tonemapper_aces)
            {
                float3 param_2 = color;
                float3 _354 = tonemap_aces(param_2, params);
                return _354;
            }
            else
            {
                float3 param_3 = color;
                float3 _359 = tonemap_agx(param_3, params);
                return _359;
            }
        }
    }
}

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread const float3& color)
{
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

static inline __attribute__((always_inline))
float3 apply_color_correction(thread float3& color, texture2d<float> source_color_correction, sampler source_color_correctionSmplr)
{
    color.x = source_color_correction.sample(source_color_correctionSmplr, float2(color.x, 0.0)).x;
    color.y = source_color_correction.sample(source_color_correctionSmplr, float2(color.y, 0.0)).y;
    color.z = source_color_correction.sample(source_color_correctionSmplr, float2(color.z, 0.0)).z;
    return color;
}

static inline __attribute__((always_inline))
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * float3(0.94786727428436279296875), float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

static inline __attribute__((always_inline))
float3 screen_space_dither(thread const float2& frag_coord, thread const float& bit_alignment_diviser)
{
    float3 dither = float3(dot(float2(171.0, 231.0), frag_coord));
    dither = fract(dither / float3(103.0, 71.0, 97.0));
    return (dither - float3(0.5)) / float3(bit_alignment_diviser);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float4 color = spvDescriptorSet0.input_color.read(uint2(gl_FragCoord.xy));
    float4 _527 = color;
    float3 _529 = _527.xyz * params.luminance_multiplier;
    color.x = _529.x;
    color.y = _529.y;
    color.z = _529.z;
    float4 _539 = color;
    float3 _541 = _539.xyz * params.exposure;
    color.x = _541.x;
    color.y = _541.y;
    color.z = _541.z;
    if (use_night_vision)
    {
        float3 param = color.xyz;
        float param_1 = params.night_luminance / fast::max(params.exposure, 9.9999999600419720025001879548654e-13);
        float3 _562 = night_vision(param, param_1);
        color.x = _562.x;
        color.y = _562.y;
        color.z = _562.z;
    }
    if (use_natural_vignetting)
    {
        float2 param_2 = in.uv_interp;
        float4 _577 = color;
        float3 _579 = _577.xyz * natural_vignetting(param_2, params);
        color.x = _579.x;
        color.y = _579.y;
        color.z = _579.z;
    }
    float3 param_3 = color.xyz;
    float3 _589 = apply_tonemapping(param_3, params);
    color.x = _589.x;
    color.y = _589.y;
    color.z = _589.z;
    if (use_bcs)
    {
        float4 _599 = color;
        float3 _603 = _599.xyz * params.bcs[0u];
        color.x = _603.x;
        color.y = _603.y;
        color.z = _603.z;
        float3 param_4 = color.xyz;
        float3 _613 = linear_to_srgb(param_4);
        color.x = _613.x;
        color.y = _613.y;
        color.z = _613.z;
        float4 _621 = color;
        float3 _626 = mix(float3(0.5), _621.xyz, float3(params.bcs[1u]));
        color.x = _626.x;
        color.y = _626.y;
        color.z = _626.z;
        float4 _634 = color;
        float4 _640 = color;
        float3 _645 = mix(float3(dot(float3(1.0), _634.xyz) * 0.3333333432674407958984375), _640.xyz, float3(params.bcs[2u]));
        color.x = _645.x;
        color.y = _645.y;
        color.z = _645.z;
        if (use_color_correction)
        {
            float4 _655 = color;
            float3 _657 = fast::clamp(_655.xyz, float3(0.0), float3(1.0));
            color.x = _657.x;
            color.y = _657.y;
            color.z = _657.z;
            float3 param_5 = color.xyz;
            float3 _667 = apply_color_correction(param_5, spvDescriptorSet0.source_color_correction, spvDescriptorSet0.source_color_correctionSmplr);
            color.x = _667.x;
            color.y = _667.y;
            color.z = _667.z;
        }
        else
        {
            if (_676)
            {
                float3 param_6 = color.xyz;
                float3 _682 = srgb_to_linear(param_6);
                color.x = _682.x;
                color.y = _682.y;
                color.z = _682.z;
            }
        }
    }
    else
    {
        if (convert_to_srgb)
        {
            float3 param_7 = color.xyz;
            float3 _695 = linear_to_srgb(param_7);
            color.x = _695.x;
            color.y = _695.y;
            color.z = _695.z;
        }
    }
    if (deband_8_bit)
    {
        float2 param_8 = gl_FragCoord.xy;
        float param_9 = 255.0;
        float4 _713 = color;
        float3 _715 = _713.xyz + screen_space_dither(param_8, param_9);
        color.x = _715.x;
        color.y = _715.y;
        color.z = _715.z;
    }
    else
    {
        if (deband_10_bit)
        {
            float2 param_10 = gl_FragCoord.xy;
            float param_11 = 1023.0;
            float4 _732 = color;
            float3 _734 = _732.xyz + screen_space_dither(param_10, param_11);
            color.x = _734.x;
            color.y = _734.y;
            color.z = _734.z;
        }
    }
    out.frag_color = color;
    return out;
}

