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
constant bool glow_mode_add_tmp [[function_constant(13)]];
constant bool glow_mode_add = is_function_constant_defined(glow_mode_add_tmp) ? glow_mode_add_tmp : false;
constant bool glow_mode_screen_tmp [[function_constant(14)]];
constant bool glow_mode_screen = is_function_constant_defined(glow_mode_screen_tmp) ? glow_mode_screen_tmp : false;
constant bool glow_mode_softlight_tmp [[function_constant(15)]];
constant bool glow_mode_softlight = is_function_constant_defined(glow_mode_softlight_tmp) ? glow_mode_softlight_tmp : false;
constant bool use_fxaa_tmp [[function_constant(4)]];
constant bool use_fxaa = is_function_constant_defined(use_fxaa_tmp) ? use_fxaa_tmp : false;
constant bool use_night_vision_tmp [[function_constant(18)]];
constant bool use_night_vision = is_function_constant_defined(use_night_vision_tmp) ? use_night_vision_tmp : false;
constant bool use_glow_tmp [[function_constant(1)]];
constant bool use_glow = is_function_constant_defined(use_glow_tmp) ? use_glow_tmp : false;
constant bool _1607 = (!glow_mode_softlight);
constant bool _1608 = (use_glow && _1607);
constant bool use_glow_map_tmp [[function_constant(2)]];
constant bool use_glow_map = is_function_constant_defined(use_glow_map_tmp) ? use_glow_map_tmp : false;
constant bool glow_mode_mix_tmp [[function_constant(17)]];
constant bool glow_mode_mix = is_function_constant_defined(glow_mode_mix_tmp) ? glow_mode_mix_tmp : false;
constant bool use_natural_vignetting_tmp [[function_constant(19)]];
constant bool use_natural_vignetting = is_function_constant_defined(use_natural_vignetting_tmp) ? use_natural_vignetting_tmp : false;
constant bool _1695 = (use_glow && glow_mode_softlight);
constant bool use_bcs_tmp [[function_constant(0)]];
constant bool use_bcs = is_function_constant_defined(use_bcs_tmp) ? use_bcs_tmp : false;
constant bool use_color_correction_tmp [[function_constant(3)]];
constant bool use_color_correction = is_function_constant_defined(use_color_correction_tmp) ? use_color_correction_tmp : false;
constant bool convert_to_srgb_tmp [[function_constant(7)]];
constant bool convert_to_srgb = is_function_constant_defined(convert_to_srgb_tmp) ? convert_to_srgb_tmp : false;
constant bool _1817 = (!convert_to_srgb);
constant bool deband_8_bit_tmp [[function_constant(5)]];
constant bool deband_8_bit = is_function_constant_defined(deband_8_bit_tmp) ? deband_8_bit_tmp : false;
constant bool deband_10_bit_tmp [[function_constant(6)]];
constant bool deband_10_bit = is_function_constant_defined(deband_10_bit_tmp) ? deband_10_bit_tmp : false;
constant bool tonemapper_agx_tmp [[function_constant(12)]];
constant bool tonemapper_agx = is_function_constant_defined(tonemapper_agx_tmp) ? tonemapper_agx_tmp : false;
constant bool glow_mode_replace_tmp [[function_constant(16)]];
constant bool glow_mode_replace = is_function_constant_defined(glow_mode_replace_tmp) ? glow_mode_replace_tmp : false;

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
    texture2d<float> source_glow [[id(2)]];
    sampler source_glowSmplr [[id(3)]];
    texture2d<float> glow_map [[id(4)]];
    sampler glow_mapSmplr [[id(5)]];
    texture2d<float> source_color_correction [[id(6)]];
    sampler source_color_correctionSmplr [[id(7)]];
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
bool fxaa_part(constant Params& params)
{
    return any(params.part_uv_scale != float2(1.0));
}

static inline __attribute__((always_inline))
float4 fxaa_tap(thread const float2& uv, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    float2 _669;
    if (fxaa_part(params))
    {
        _669 = fast::min(uv, (float2(1.0) / params.part_uv_scale) - (params.src_pixel_size * 0.5));
    }
    else
    {
        _669 = uv;
    }
    return source_color.sample(source_colorSmplr, _669, level(0.0));
}

static inline __attribute__((always_inline))
float rgb2luma(thread const float3& rgb)
{
    return sqrt(dot(rgb, float3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625)));
}

static inline __attribute__((always_inline))
float QUALITY(thread const float& q)
{
    float _620;
    if (q < 5.0)
    {
        _620 = 1.0;
    }
    else
    {
        float _626;
        if (q > 5.0)
        {
            float _632;
            if (q < 10.0)
            {
                _632 = 2.0;
            }
            else
            {
                _632 = (q < 11.0) ? 4.0 : 8.0;
            }
            _626 = _632;
        }
        else
        {
            _626 = 1.5;
        }
        _620 = _626;
    }
    return _620;
}

static inline __attribute__((always_inline))
float3 do_fxaa(thread const float3& color, thread const float& exposure, thread const float2& uv_interp, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    float4 _693;
    if (fxaa_part(params))
    {
        float2 param = uv_interp + (float2(0.0, 1.0) * params.src_pixel_size);
        _693 = fxaa_tap(param, params, source_color, source_colorSmplr);
    }
    else
    {
        _693 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(0, 1));
    }
    float3 param_1 = (_693.xyz * exposure) * params.luminance_multiplier;
    float lumaUp = rgb2luma(param_1);
    float4 _722;
    if (fxaa_part(params))
    {
        float2 param_2 = uv_interp + (float2(0.0, -1.0) * params.src_pixel_size);
        _722 = fxaa_tap(param_2, params, source_color, source_colorSmplr);
    }
    else
    {
        _722 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(0, -1));
    }
    float3 param_3 = (_722.xyz * exposure) * params.luminance_multiplier;
    float lumaDown = rgb2luma(param_3);
    float4 _751;
    if (fxaa_part(params))
    {
        float2 param_4 = uv_interp + (float2(-1.0, 0.0) * params.src_pixel_size);
        _751 = fxaa_tap(param_4, params, source_color, source_colorSmplr);
    }
    else
    {
        _751 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(-1, 0));
    }
    float3 param_5 = (_751.xyz * exposure) * params.luminance_multiplier;
    float lumaLeft = rgb2luma(param_5);
    float4 _778;
    if (fxaa_part(params))
    {
        float2 param_6 = uv_interp + (float2(1.0, 0.0) * params.src_pixel_size);
        _778 = fxaa_tap(param_6, params, source_color, source_colorSmplr);
    }
    else
    {
        _778 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(1, 0));
    }
    float3 param_7 = (_778.xyz * exposure) * params.luminance_multiplier;
    float lumaRight = rgb2luma(param_7);
    float3 param_8 = color;
    float lumaCenter = rgb2luma(param_8);
    float lumaMin = fast::min(lumaCenter, fast::min(fast::min(lumaUp, lumaDown), fast::min(lumaLeft, lumaRight)));
    float lumaMax = fast::max(lumaCenter, fast::max(fast::max(lumaUp, lumaDown), fast::max(lumaLeft, lumaRight)));
    float lumaRange = lumaMax - lumaMin;
    if (lumaRange < fast::max(0.031199999153614044189453125, lumaMax * 0.125))
    {
        return color;
    }
    float4 _844;
    if (fxaa_part(params))
    {
        float2 param_9 = uv_interp + (float2(-1.0) * params.src_pixel_size);
        _844 = fxaa_tap(param_9, params, source_color, source_colorSmplr);
    }
    else
    {
        _844 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(-1));
    }
    float3 param_10 = (_844.xyz * exposure) * params.luminance_multiplier;
    float lumaDownLeft = rgb2luma(param_10);
    float4 _871;
    if (fxaa_part(params))
    {
        float2 param_11 = uv_interp + (float2(1.0) * params.src_pixel_size);
        _871 = fxaa_tap(param_11, params, source_color, source_colorSmplr);
    }
    else
    {
        _871 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(1));
    }
    float3 param_12 = (_871.xyz * exposure) * params.luminance_multiplier;
    float lumaUpRight = rgb2luma(param_12);
    float4 _897;
    if (fxaa_part(params))
    {
        float2 param_13 = uv_interp + (float2(-1.0, 1.0) * params.src_pixel_size);
        _897 = fxaa_tap(param_13, params, source_color, source_colorSmplr);
    }
    else
    {
        _897 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(-1, 1));
    }
    float3 param_14 = (_897.xyz * exposure) * params.luminance_multiplier;
    float lumaUpLeft = rgb2luma(param_14);
    float4 _924;
    if (fxaa_part(params))
    {
        float2 param_15 = uv_interp + (float2(1.0, -1.0) * params.src_pixel_size);
        _924 = fxaa_tap(param_15, params, source_color, source_colorSmplr);
    }
    else
    {
        _924 = source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(1, -1));
    }
    float3 param_16 = (_924.xyz * exposure) * params.luminance_multiplier;
    float lumaDownRight = rgb2luma(param_16);
    float lumaDownUp = lumaDown + lumaUp;
    float lumaLeftRight = lumaLeft + lumaRight;
    float lumaLeftCorners = lumaDownLeft + lumaUpLeft;
    float lumaDownCorners = lumaDownLeft + lumaDownRight;
    float lumaRightCorners = lumaDownRight + lumaUpRight;
    float lumaUpCorners = lumaUpRight + lumaUpLeft;
    float edgeHorizontal = (abs(((-2.0) * lumaLeft) + lumaLeftCorners) + (abs(((-2.0) * lumaCenter) + lumaDownUp) * 2.0)) + abs(((-2.0) * lumaRight) + lumaRightCorners);
    float edgeVertical = (abs(((-2.0) * lumaUp) + lumaUpCorners) + (abs(((-2.0) * lumaCenter) + lumaLeftRight) * 2.0)) + abs(((-2.0) * lumaDown) + lumaDownCorners);
    bool isHorizontal = edgeHorizontal >= edgeVertical;
    float _1019;
    if (isHorizontal)
    {
        _1019 = params.src_pixel_size.y;
    }
    else
    {
        _1019 = params.src_pixel_size.x;
    }
    float stepLength = _1019;
    float luma1 = isHorizontal ? lumaDown : lumaLeft;
    float luma2 = isHorizontal ? lumaUp : lumaRight;
    float gradient1 = luma1 - lumaCenter;
    float gradient2 = luma2 - lumaCenter;
    bool is1Steepest = abs(gradient1) >= abs(gradient2);
    float gradientScaled = 0.25 * fast::max(abs(gradient1), abs(gradient2));
    float lumaLocalAverage = 0.0;
    if (is1Steepest)
    {
        stepLength = -stepLength;
        lumaLocalAverage = 0.5 * (luma1 + lumaCenter);
    }
    else
    {
        lumaLocalAverage = 0.5 * (luma2 + lumaCenter);
    }
    float2 currentUv = uv_interp;
    if (isHorizontal)
    {
        currentUv.y += (stepLength * 0.5);
    }
    else
    {
        currentUv.x += (stepLength * 0.5);
    }
    float2 _1094;
    if (isHorizontal)
    {
        _1094 = float2(params.src_pixel_size.x, 0.0);
    }
    else
    {
        _1094 = float2(0.0, params.src_pixel_size.y);
    }
    float2 offset = _1094;
    float param_17 = 0.0;
    float2 uv1 = currentUv - (offset * QUALITY(param_17));
    float param_18 = 0.0;
    float2 uv2 = currentUv + (offset * QUALITY(param_18));
    float2 param_19 = uv1;
    float3 param_20 = (fxaa_tap(param_19, params, source_color, source_colorSmplr).xyz * exposure) * params.luminance_multiplier;
    float lumaEnd1 = rgb2luma(param_20);
    float2 param_21 = uv2;
    float3 param_22 = (fxaa_tap(param_21, params, source_color, source_colorSmplr).xyz * exposure) * params.luminance_multiplier;
    float lumaEnd2 = rgb2luma(param_22);
    lumaEnd1 -= lumaLocalAverage;
    lumaEnd2 -= lumaLocalAverage;
    bool reached1 = abs(lumaEnd1) >= gradientScaled;
    bool reached2 = abs(lumaEnd2) >= gradientScaled;
    bool reachedBoth = reached1 && reached2;
    if (!reached1)
    {
        float param_23 = 1.0;
        uv1 -= (offset * QUALITY(param_23));
    }
    if (!reached2)
    {
        float param_24 = 1.0;
        uv2 += (offset * QUALITY(param_24));
    }
    if (!reachedBoth)
    {
        for (int i = 2; i < 12; i++)
        {
            if (!reached1)
            {
                float2 param_25 = uv1;
                float3 param_26 = (fxaa_tap(param_25, params, source_color, source_colorSmplr).xyz * exposure) * params.luminance_multiplier;
                lumaEnd1 = rgb2luma(param_26);
                lumaEnd1 -= lumaLocalAverage;
            }
            if (!reached2)
            {
                float2 param_27 = uv2;
                float3 param_28 = (fxaa_tap(param_27, params, source_color, source_colorSmplr).xyz * exposure) * params.luminance_multiplier;
                lumaEnd2 = rgb2luma(param_28);
                lumaEnd2 -= lumaLocalAverage;
            }
            reached1 = abs(lumaEnd1) >= gradientScaled;
            reached2 = abs(lumaEnd2) >= gradientScaled;
            reachedBoth = reached1 && reached2;
            if (!reached1)
            {
                float param_29 = float(i);
                uv1 -= (offset * QUALITY(param_29));
            }
            if (!reached2)
            {
                float param_30 = float(i);
                uv2 += (offset * QUALITY(param_30));
            }
            if (reachedBoth)
            {
                break;
            }
        }
    }
    float _1276;
    if (isHorizontal)
    {
        _1276 = uv_interp.x - uv1.x;
    }
    else
    {
        _1276 = uv_interp.y - uv1.y;
    }
    float distance1 = _1276;
    float _1293;
    if (isHorizontal)
    {
        _1293 = uv2.x - uv_interp.x;
    }
    else
    {
        _1293 = uv2.y - uv_interp.y;
    }
    float distance2 = _1293;
    bool isDirection1 = distance1 < distance2;
    float distanceFinal = fast::min(distance1, distance2);
    float edgeThickness = distance1 + distance2;
    bool isLumaCenterSmaller = lumaCenter < lumaLocalAverage;
    bool correctVariation1 = (lumaEnd1 < 0.0) != isLumaCenterSmaller;
    bool correctVariation2 = (lumaEnd2 < 0.0) != isLumaCenterSmaller;
    bool correctVariation = isDirection1 ? correctVariation1 : correctVariation2;
    float pixelOffset = ((-distanceFinal) / edgeThickness) + 0.5;
    float finalOffset = correctVariation ? pixelOffset : 0.0;
    float lumaAverage = 0.083333335816860198974609375 * (((2.0 * (lumaDownUp + lumaLeftRight)) + lumaLeftCorners) + lumaRightCorners);
    float subPixelOffset1 = fast::clamp(abs(lumaAverage - lumaCenter) / lumaRange, 0.0, 1.0);
    float subPixelOffset2 = ((((-2.0) * subPixelOffset1) + 3.0) * subPixelOffset1) * subPixelOffset1;
    float subPixelOffsetFinal = (subPixelOffset2 * subPixelOffset2) * 0.75;
    finalOffset = fast::max(finalOffset, subPixelOffsetFinal);
    float2 finalUv = uv_interp;
    if (isHorizontal)
    {
        finalUv.y += (finalOffset * stepLength);
    }
    else
    {
        finalUv.x += (finalOffset * stepLength);
    }
    float2 param_31 = finalUv;
    float3 finalColor = (fxaa_tap(param_31, params, source_color, source_colorSmplr).xyz * exposure) * params.luminance_multiplier;
    return finalColor;
}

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
float3 gather_glow(constant Params& params, thread float4& gl_FragCoord, texture2d<float> source_glow, sampler source_glowSmplr)
{
    float2 uv = gl_FragCoord.xy * params.dest_pixel_size;
    return source_glow.sample(source_glowSmplr, (uv * params.part_uv_scale), level(0.0)).xyz * params.luminance_multiplier;
}

static inline __attribute__((always_inline))
float3 apply_glow(thread float3& color, thread float3& glow, thread const float& white)
{
    if (glow_mode_add)
    {
        return color + glow;
    }
    else
    {
        if (glow_mode_screen)
        {
            glow = fast::clamp(glow, float3(0.0), float3(white));
            color = (color + glow) - ((color * glow) / float3(white));
            return color;
        }
        else
        {
            if (glow_mode_softlight)
            {
                glow = fast::clamp(glow, float3(0.0), float3(1.0));
                float _459;
                if (color.x > 1.0)
                {
                    _459 = color.x;
                }
                else
                {
                    float _473;
                    if (color.x <= 0.25)
                    {
                        _473 = ((((16.0 * color.x) - 12.0) * color.x) + 4.0) * color.x;
                    }
                    else
                    {
                        _473 = sqrt(color.x);
                    }
                    _459 = color.x + (glow.x * (_473 - color.x));
                }
                color.x = _459;
                float _505;
                if (color.y > 1.0)
                {
                    _505 = color.y;
                }
                else
                {
                    float _518;
                    if (color.y <= 0.25)
                    {
                        _518 = ((((16.0 * color.y) - 12.0) * color.y) + 4.0) * color.y;
                    }
                    else
                    {
                        _518 = sqrt(color.y);
                    }
                    _505 = color.y + (glow.y * (_518 - color.y));
                }
                color.y = _505;
                float _547;
                if (color.z > 1.0)
                {
                    _547 = color.z;
                }
                else
                {
                    float _560;
                    if (color.z <= 0.25)
                    {
                        _560 = ((((16.0 * color.z) - 12.0) * color.z) + 4.0) * color.z;
                    }
                    else
                    {
                        _560 = sqrt(color.z);
                    }
                    _547 = color.z + (glow.z * (_560 - color.z));
                }
                color.z = _547;
                return color;
            }
            else
            {
                return glow;
            }
        }
    }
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
                float3 _384 = tonemap_aces(param_2, params);
                return _384;
            }
            else
            {
                float3 param_3 = color;
                float3 _389 = tonemap_agx(param_3, params);
                return _389;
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
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, in.uv_interp, level(0.0));
    float4 _1546 = color;
    float3 _1548 = _1546.xyz * params.luminance_multiplier;
    color.x = _1548.x;
    color.y = _1548.y;
    color.z = _1548.z;
    float4 _1558 = color;
    float3 _1560 = _1558.xyz * params.exposure;
    color.x = _1560.x;
    color.y = _1560.y;
    color.z = _1560.z;
    if (use_fxaa)
    {
        float3 param = color.xyz;
        float param_1 = params.exposure;
        float2 param_2 = in.uv_interp;
        float3 _1578 = do_fxaa(param, param_1, param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
        color.x = _1578.x;
        color.y = _1578.y;
        color.z = _1578.z;
    }
    if (use_night_vision)
    {
        float3 param_3 = color.xyz;
        float param_4 = params.night_luminance / fast::max(params.exposure, 9.9999999600419720025001879548654e-13);
        float3 _1599 = night_vision(param_3, param_4);
        color.x = _1599.x;
        color.y = _1599.y;
        color.z = _1599.z;
    }
    if (_1608)
    {
        float3 glow = gather_glow(params, gl_FragCoord, spvDescriptorSet0.source_glow, spvDescriptorSet0.source_glowSmplr) * params.glow_intensity;
        if (use_glow_map)
        {
            glow = mix(glow, spvDescriptorSet0.glow_map.sample(spvDescriptorSet0.glow_mapSmplr, (in.uv_interp * params.part_uv_scale)).xyz * glow, float3(params.glow_map_strength));
        }
        if (glow_mode_mix)
        {
            float4 _1639 = color;
            float3 _1646 = (_1639.xyz * (1.0 - params.glow_intensity)) + glow;
            color.x = _1646.x;
            color.y = _1646.y;
            color.z = _1646.z;
        }
        else
        {
            float3 param_5 = color.xyz;
            float3 param_6 = glow;
            float param_7 = params.white;
            float3 _1663 = apply_glow(param_5, param_6, param_7);
            color.x = _1663.x;
            color.y = _1663.y;
            color.z = _1663.z;
        }
    }
    if (use_natural_vignetting)
    {
        float2 param_8 = in.uv_interp;
        float4 _1676 = color;
        float3 _1678 = _1676.xyz * natural_vignetting(param_8, params);
        color.x = _1678.x;
        color.y = _1678.y;
        color.z = _1678.z;
    }
    float3 param_9 = color.xyz;
    float3 _1688 = apply_tonemapping(param_9, params);
    color.x = _1688.x;
    color.y = _1688.y;
    color.z = _1688.z;
    if (_1695)
    {
        float3 glow_1 = gather_glow(params, gl_FragCoord, spvDescriptorSet0.source_glow, spvDescriptorSet0.source_glowSmplr) * params.glow_intensity;
        if (use_glow_map)
        {
            glow_1 = mix(glow_1, spvDescriptorSet0.glow_map.sample(spvDescriptorSet0.glow_mapSmplr, (in.uv_interp * params.part_uv_scale)).xyz * glow_1, float3(params.glow_map_strength));
        }
        float3 param_10 = glow_1;
        float3 _1721 = apply_tonemapping(param_10, params);
        glow_1 = _1721;
        float3 param_11 = color.xyz;
        float3 param_12 = glow_1;
        float param_13 = params.white;
        float3 _1730 = apply_glow(param_11, param_12, param_13);
        color.x = _1730.x;
        color.y = _1730.y;
        color.z = _1730.z;
    }
    if (use_bcs)
    {
        float4 _1740 = color;
        float3 _1744 = _1740.xyz * params.bcs[0u];
        color.x = _1744.x;
        color.y = _1744.y;
        color.z = _1744.z;
        float3 param_14 = color.xyz;
        float3 _1754 = linear_to_srgb(param_14);
        color.x = _1754.x;
        color.y = _1754.y;
        color.z = _1754.z;
        float4 _1762 = color;
        float3 _1767 = mix(float3(0.5), _1762.xyz, float3(params.bcs[1u]));
        color.x = _1767.x;
        color.y = _1767.y;
        color.z = _1767.z;
        float4 _1775 = color;
        float4 _1781 = color;
        float3 _1786 = mix(float3(dot(float3(1.0), _1775.xyz) * 0.3333333432674407958984375), _1781.xyz, float3(params.bcs[2u]));
        color.x = _1786.x;
        color.y = _1786.y;
        color.z = _1786.z;
        if (use_color_correction)
        {
            float4 _1796 = color;
            float3 _1798 = fast::clamp(_1796.xyz, float3(0.0), float3(1.0));
            color.x = _1798.x;
            color.y = _1798.y;
            color.z = _1798.z;
            float3 param_15 = color.xyz;
            float3 _1808 = apply_color_correction(param_15, spvDescriptorSet0.source_color_correction, spvDescriptorSet0.source_color_correctionSmplr);
            color.x = _1808.x;
            color.y = _1808.y;
            color.z = _1808.z;
        }
        else
        {
            if (_1817)
            {
                float3 param_16 = color.xyz;
                float3 _1823 = srgb_to_linear(param_16);
                color.x = _1823.x;
                color.y = _1823.y;
                color.z = _1823.z;
            }
        }
    }
    else
    {
        if (convert_to_srgb)
        {
            float3 param_17 = color.xyz;
            float3 _1836 = linear_to_srgb(param_17);
            color.x = _1836.x;
            color.y = _1836.y;
            color.z = _1836.z;
        }
    }
    if (deband_8_bit)
    {
        float2 param_18 = gl_FragCoord.xy;
        float param_19 = 255.0;
        float4 _1852 = color;
        float3 _1854 = _1852.xyz + screen_space_dither(param_18, param_19);
        color.x = _1854.x;
        color.y = _1854.y;
        color.z = _1854.z;
    }
    else
    {
        if (deband_10_bit)
        {
            float2 param_20 = gl_FragCoord.xy;
            float param_21 = 1023.0;
            float4 _1871 = color;
            float3 _1873 = _1871.xyz + screen_space_dither(param_20, param_21);
            color.x = _1873.x;
            color.y = _1873.y;
            color.z = _1873.z;
        }
    }
    out.frag_color = color;
    return out;
}

