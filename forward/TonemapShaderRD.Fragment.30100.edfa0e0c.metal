#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_float3 bcs;
    uint flags;
    float2 pixel_size;
    uint tonemapper;
    float output_max_value;
    uint2 glow_texture_size;
    float glow_intensity;
    float glow_map_strength;
    uint glow_mode;
    float glow_levels[7];
    float exposure;
    float white;
    float auto_exposure_scale;
    float luminance_multiplier;
    float4 tonemapper_params;
    float local_highlight_contrast;
    float local_shadow_contrast;
    float night_luminance;
    float vignette_tan_half_fov;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_auto_exposure [[id(0)]];
    sampler source_auto_exposureSmplr [[id(1)]];
    texture3d<float> local_exposure_grid [[id(2)]];
    sampler local_exposure_gridSmplr [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> source_glow [[id(0)]];
    sampler source_glowSmplr [[id(1)]];
    texture2d<float> glow_map [[id(2)]];
    sampler glow_mapSmplr [[id(3)]];
};

struct spvDescriptorSetBuffer3
{
    texture2d<float> source_color_correction [[id(0)]];
    sampler source_color_correctionSmplr [[id(1)]];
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
float rgb2luma(thread const float3& rgb)
{
    return sqrt(dot(rgb, float3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625)));
}

static inline __attribute__((always_inline))
float QUALITY(thread const float& q)
{
    float _1005;
    if (q < 5.0)
    {
        _1005 = 1.0;
    }
    else
    {
        float _1011;
        if (q > 5.0)
        {
            float _1017;
            if (q < 10.0)
            {
                _1017 = 2.0;
            }
            else
            {
                _1017 = (q < 11.0) ? 4.0 : 8.0;
            }
            _1011 = _1017;
        }
        else
        {
            _1011 = 1.5;
        }
        _1005 = _1011;
    }
    return _1005;
}

static inline __attribute__((always_inline))
float3 do_fxaa(thread const float3& color, thread const float& exposure, thread const float2& uv_interp, constant Params& params, texture2d<float> source_color, sampler source_colorSmplr)
{
    float3 param = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(0, 1)).xyz * exposure) * params.luminance_multiplier;
    float lumaUp = rgb2luma(param);
    float3 param_1 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(0, -1)).xyz * exposure) * params.luminance_multiplier;
    float lumaDown = rgb2luma(param_1);
    float3 param_2 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(-1, 0)).xyz * exposure) * params.luminance_multiplier;
    float lumaLeft = rgb2luma(param_2);
    float3 param_3 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(1, 0)).xyz * exposure) * params.luminance_multiplier;
    float lumaRight = rgb2luma(param_3);
    float3 param_4 = color;
    float lumaCenter = rgb2luma(param_4);
    float lumaMin = fast::min(lumaCenter, fast::min(fast::min(lumaUp, lumaDown), fast::min(lumaLeft, lumaRight)));
    float lumaMax = fast::max(lumaCenter, fast::max(fast::max(lumaUp, lumaDown), fast::max(lumaLeft, lumaRight)));
    float lumaRange = lumaMax - lumaMin;
    if (lumaRange < fast::max(0.031199999153614044189453125, lumaMax * 0.125))
    {
        return color;
    }
    float3 param_5 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(-1)).xyz * exposure) * params.luminance_multiplier;
    float lumaDownLeft = rgb2luma(param_5);
    float3 param_6 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(1)).xyz * exposure) * params.luminance_multiplier;
    float lumaUpRight = rgb2luma(param_6);
    float3 param_7 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(-1, 1)).xyz * exposure) * params.luminance_multiplier;
    float lumaUpLeft = rgb2luma(param_7);
    float3 param_8 = (source_color.sample(source_colorSmplr, uv_interp, level(0.0), int2(1, -1)).xyz * exposure) * params.luminance_multiplier;
    float lumaDownRight = rgb2luma(param_8);
    float lumaDownUp = lumaDown + lumaUp;
    float lumaLeftRight = lumaLeft + lumaRight;
    float lumaLeftCorners = lumaDownLeft + lumaUpLeft;
    float lumaDownCorners = lumaDownLeft + lumaDownRight;
    float lumaRightCorners = lumaDownRight + lumaUpRight;
    float lumaUpCorners = lumaUpRight + lumaUpLeft;
    float edgeHorizontal = (abs(((-2.0) * lumaLeft) + lumaLeftCorners) + (abs(((-2.0) * lumaCenter) + lumaDownUp) * 2.0)) + abs(((-2.0) * lumaRight) + lumaRightCorners);
    float edgeVertical = (abs(((-2.0) * lumaUp) + lumaUpCorners) + (abs(((-2.0) * lumaCenter) + lumaLeftRight) * 2.0)) + abs(((-2.0) * lumaDown) + lumaDownCorners);
    bool isHorizontal = edgeHorizontal >= edgeVertical;
    float _1339;
    if (isHorizontal)
    {
        _1339 = params.pixel_size.y;
    }
    else
    {
        _1339 = params.pixel_size.x;
    }
    float stepLength = _1339;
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
    float2 _1414;
    if (isHorizontal)
    {
        _1414 = float2(params.pixel_size.x, 0.0);
    }
    else
    {
        _1414 = float2(0.0, params.pixel_size.y);
    }
    float2 offset = _1414;
    float param_9 = 0.0;
    float2 uv1 = currentUv - (offset * QUALITY(param_9));
    float param_10 = 0.0;
    float2 uv2 = currentUv + (offset * QUALITY(param_10));
    float3 param_11 = (source_color.sample(source_colorSmplr, uv1, level(0.0)).xyz * exposure) * params.luminance_multiplier;
    float lumaEnd1 = rgb2luma(param_11);
    float3 param_12 = (source_color.sample(source_colorSmplr, uv2, level(0.0)).xyz * exposure) * params.luminance_multiplier;
    float lumaEnd2 = rgb2luma(param_12);
    lumaEnd1 -= lumaLocalAverage;
    lumaEnd2 -= lumaLocalAverage;
    bool reached1 = abs(lumaEnd1) >= gradientScaled;
    bool reached2 = abs(lumaEnd2) >= gradientScaled;
    bool reachedBoth = reached1 && reached2;
    if (!reached1)
    {
        float param_13 = 1.0;
        uv1 -= (offset * QUALITY(param_13));
    }
    if (!reached2)
    {
        float param_14 = 1.0;
        uv2 += (offset * QUALITY(param_14));
    }
    if (!reachedBoth)
    {
        for (int i = 2; i < 12; i++)
        {
            if (!reached1)
            {
                float3 param_15 = (source_color.sample(source_colorSmplr, uv1, level(0.0)).xyz * exposure) * params.luminance_multiplier;
                lumaEnd1 = rgb2luma(param_15);
                lumaEnd1 -= lumaLocalAverage;
            }
            if (!reached2)
            {
                float3 param_16 = (source_color.sample(source_colorSmplr, uv2, level(0.0)).xyz * exposure) * params.luminance_multiplier;
                lumaEnd2 = rgb2luma(param_16);
                lumaEnd2 -= lumaLocalAverage;
            }
            reached1 = abs(lumaEnd1) >= gradientScaled;
            reached2 = abs(lumaEnd2) >= gradientScaled;
            reachedBoth = reached1 && reached2;
            if (!reached1)
            {
                float param_17 = float(i);
                uv1 -= (offset * QUALITY(param_17));
            }
            if (!reached2)
            {
                float param_18 = float(i);
                uv2 += (offset * QUALITY(param_18));
            }
            if (reachedBoth)
            {
                break;
            }
        }
    }
    float _1595;
    if (isHorizontal)
    {
        _1595 = uv_interp.x - uv1.x;
    }
    else
    {
        _1595 = uv_interp.y - uv1.y;
    }
    float distance1 = _1595;
    float _1612;
    if (isHorizontal)
    {
        _1612 = uv2.x - uv_interp.x;
    }
    else
    {
        _1612 = uv2.y - uv_interp.y;
    }
    float distance2 = _1612;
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
    float3 finalColor = (source_color.sample(source_colorSmplr, finalUv, level(0.0)).xyz * exposure) * params.luminance_multiplier;
    return finalColor;
}

static inline __attribute__((always_inline))
float3 night_vision(thread const float3& p_color, thread const float& p_luminance)
{
    if (p_luminance <= 0.0)
    {
        return p_color;
    }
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
float w0(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * ((a * ((-a) + 3.0)) - 3.0)) + 1.0);
}

static inline __attribute__((always_inline))
float w1(thread const float& a)
{
    return 0.16666667163372039794921875 * (((a * a) * ((3.0 * a) - 6.0)) + 4.0);
}

static inline __attribute__((always_inline))
float g0(thread const float& a)
{
    float param = a;
    float param_1 = a;
    return w0(param) + w1(param_1);
}

static inline __attribute__((always_inline))
float w2(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * ((a * (((-3.0) * a) + 3.0)) + 3.0)) + 1.0);
}

static inline __attribute__((always_inline))
float w3(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * a) * a);
}

static inline __attribute__((always_inline))
float g1(thread const float& a)
{
    float param = a;
    float param_1 = a;
    return w2(param) + w3(param_1);
}

static inline __attribute__((always_inline))
float h0(thread const float& a)
{
    float param = a;
    float param_1 = a;
    float param_2 = a;
    return (-1.0) + (w1(param) / (w0(param_1) + w1(param_2)));
}

static inline __attribute__((always_inline))
float h1(thread const float& a)
{
    float param = a;
    float param_1 = a;
    float param_2 = a;
    return 1.0 + (w3(param) / (w2(param_1) + w3(param_2)));
}

static inline __attribute__((always_inline))
float4 texture2D_bicubic(texture2d<float> tex, sampler texSmplr, thread float2& uv, thread const int& p_lod, constant Params& params)
{
    float lod = float(p_lod);
    float2 tex_size = float2(params.glow_texture_size >> uint2(int2(p_lod)));
    float2 pixel_size = float2(1.0) / tex_size;
    uv = (uv * tex_size) + float2(0.5);
    float2 iuv = floor(uv);
    float2 fuv = fract(uv);
    float param = fuv.x;
    float g0x = g0(param);
    float param_1 = fuv.x;
    float g1x = g1(param_1);
    float param_2 = fuv.x;
    float h0x = h0(param_2);
    float param_3 = fuv.x;
    float h1x = h1(param_3);
    float param_4 = fuv.y;
    float h0y = h0(param_4);
    float param_5 = fuv.y;
    float h1y = h1(param_5);
    float2 p0 = (float2(iuv.x + h0x, iuv.y + h0y) - float2(0.5)) * pixel_size;
    float2 p1 = (float2(iuv.x + h1x, iuv.y + h0y) - float2(0.5)) * pixel_size;
    float2 p2 = (float2(iuv.x + h0x, iuv.y + h1y) - float2(0.5)) * pixel_size;
    float2 p3 = (float2(iuv.x + h1x, iuv.y + h1y) - float2(0.5)) * pixel_size;
    float param_6 = fuv.y;
    float param_7 = fuv.y;
    return (((tex.sample(texSmplr, p0, level(lod)) * g0x) + (tex.sample(texSmplr, p1, level(lod)) * g1x)) * g0(param_6)) + (((tex.sample(texSmplr, p2, level(lod)) * g0x) + (tex.sample(texSmplr, p3, level(lod)) * g1x)) * g1(param_7));
}

static inline __attribute__((always_inline))
float3 gather_glow(texture2d<float> tex, sampler texSmplr, thread const float2& uv, constant Params& params)
{
    float3 glow = float3(0.0);
    if (params.glow_levels[0] > 9.9999997473787516355514526367188e-05)
    {
        float2 param = uv;
        int param_1 = 0;
        float4 _691 = texture2D_bicubic(tex, texSmplr, param, param_1, params);
        glow += (_691.xyz * params.glow_levels[0]);
    }
    if (params.glow_levels[1] > 9.9999997473787516355514526367188e-05)
    {
        float2 param_2 = uv;
        int param_3 = 1;
        float4 _707 = texture2D_bicubic(tex, texSmplr, param_2, param_3, params);
        glow += (_707.xyz * params.glow_levels[1]);
    }
    if (params.glow_levels[2] > 9.9999997473787516355514526367188e-05)
    {
        float2 param_4 = uv;
        int param_5 = 2;
        float4 _723 = texture2D_bicubic(tex, texSmplr, param_4, param_5, params);
        glow += (_723.xyz * params.glow_levels[2]);
    }
    if (params.glow_levels[3] > 9.9999997473787516355514526367188e-05)
    {
        float2 param_6 = uv;
        int param_7 = 3;
        float4 _738 = texture2D_bicubic(tex, texSmplr, param_6, param_7, params);
        glow += (_738.xyz * params.glow_levels[3]);
    }
    if (params.glow_levels[4] > 9.9999997473787516355514526367188e-05)
    {
        float2 param_8 = uv;
        int param_9 = 4;
        float4 _753 = texture2D_bicubic(tex, texSmplr, param_8, param_9, params);
        glow += (_753.xyz * params.glow_levels[4]);
    }
    if (params.glow_levels[5] > 9.9999997473787516355514526367188e-05)
    {
        float2 param_10 = uv;
        int param_11 = 5;
        float4 _768 = texture2D_bicubic(tex, texSmplr, param_10, param_11, params);
        glow += (_768.xyz * params.glow_levels[5]);
    }
    if (params.glow_levels[6] > 9.9999997473787516355514526367188e-05)
    {
        float2 param_12 = uv;
        int param_13 = 6;
        float4 _784 = texture2D_bicubic(tex, texSmplr, param_12, param_13, params);
        glow += (_784.xyz * params.glow_levels[6]);
    }
    glow *= params.luminance_multiplier;
    return glow;
}

static inline __attribute__((always_inline))
float3 apply_glow(thread float3& color, thread float3& glow, thread const float& white, constant Params& params)
{
    if (params.glow_mode == 0u)
    {
        return color + glow;
    }
    else
    {
        if (params.glow_mode == 1u)
        {
            glow = fast::clamp(glow, float3(0.0), float3(white));
            color = (color + glow) - ((color * glow) / float3(white));
            return color;
        }
        else
        {
            if (params.glow_mode == 2u)
            {
                glow = fast::clamp(glow, float3(0.0), float3(1.0));
                float _845;
                if (color.x > 1.0)
                {
                    _845 = color.x;
                }
                else
                {
                    float _859;
                    if (color.x <= 0.25)
                    {
                        _859 = ((((16.0 * color.x) - 12.0) * color.x) + 4.0) * color.x;
                    }
                    else
                    {
                        _859 = sqrt(color.x);
                    }
                    _845 = color.x + (glow.x * (_859 - color.x));
                }
                color.x = _845;
                float _890;
                if (color.y > 1.0)
                {
                    _890 = color.y;
                }
                else
                {
                    float _903;
                    if (color.y <= 0.25)
                    {
                        _903 = ((((16.0 * color.y) - 12.0) * color.y) + 4.0) * color.y;
                    }
                    else
                    {
                        _903 = sqrt(color.y);
                    }
                    _890 = color.y + (glow.y * (_903 - color.y));
                }
                color.y = _890;
                float _932;
                if (color.z > 1.0)
                {
                    _932 = color.z;
                }
                else
                {
                    float _945;
                    if (color.z <= 0.25)
                    {
                        _945 = ((((16.0 * color.z) - 12.0) * color.z) + 4.0) * color.z;
                    }
                    else
                    {
                        _945 = sqrt(color.z);
                    }
                    _932 = color.z + (glow.z * (_945 - color.z));
                }
                color.z = _932;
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
    if (params.vignette_tan_half_fov <= 0.0)
    {
        return 1.0;
    }
    float2 ndc = (p_uv * 2.0) - float2(1.0);
    float aspect = params.pixel_size.y / params.pixel_size.x;
    float2 tan_xy = (ndc * params.vignette_tan_half_fov) * float2(aspect, 1.0);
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
    if (params.tonemapper == 0u)
    {
        return color;
    }
    color = fast::max(float3(0.0), color);
    if (params.tonemapper == 1u)
    {
        float3 param = color;
        return tonemap_reinhard(param, params);
    }
    else
    {
        if (params.tonemapper == 2u)
        {
            float3 param_1 = color;
            return tonemap_filmic(param_1, params);
        }
        else
        {
            if (params.tonemapper == 3u)
            {
                float3 param_2 = color;
                float3 _426 = tonemap_aces(param_2, params);
                return _426;
            }
            else
            {
                float3 param_3 = color;
                float3 _431 = tonemap_agx(param_3, params);
                return _431;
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

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, in.uv_interp, level(0.0));
    float4 _1805 = color;
    float3 _1807 = _1805.xyz * params.luminance_multiplier;
    color.x = _1807.x;
    color.y = _1807.y;
    color.z = _1807.z;
    float exposure = params.exposure;
    if ((params.flags & 4u) != 0u)
    {
        float metered = spvDescriptorSet1.source_auto_exposure.read(uint2(int2(0)), 0).x;
        exposure *= (1.0 / ((metered * params.luminance_multiplier) / params.auto_exposure_scale));
        if ((params.flags & 128u) != 0u)
        {
            float3 raw = color.xyz / float3(params.luminance_multiplier);
            float l = fast::max(raw.x, fast::max(raw.y, raw.z));
            float _1868;
            if (l > 0.0)
            {
                _1868 = log2(l);
            }
            else
            {
                _1868 = -16.0;
            }
            float ev = fast::clamp(_1868, -16.0, 16.0);
            float z = (ev - (-16.0)) / 32.0;
            float2 cell = spvDescriptorSet1.local_exposure_grid.sample(spvDescriptorSet1.local_exposure_gridSmplr, float3(in.uv_interp, z), level(0.0)).xy;
            float _1899;
            if (cell.y > 9.9999997473787516355514526367188e-05)
            {
                _1899 = cell.x / cell.y;
            }
            else
            {
                _1899 = ev;
            }
            float local_ev = _1899;
            float d = local_ev - log2(fast::max(metered, 9.9999999747524270787835121154785e-07));
            float _1921;
            if (d > 0.0)
            {
                _1921 = params.local_highlight_contrast;
            }
            else
            {
                _1921 = params.local_shadow_contrast;
            }
            float shift = d * (_1921 - 1.0);
            exposure *= exp2(fast::clamp(shift, -4.0, 4.0));
        }
    }
    float4 _1941 = color;
    float3 _1943 = _1941.xyz * exposure;
    color.x = _1943.x;
    color.y = _1943.y;
    color.z = _1943.z;
    if ((params.flags & 16u) != 0u)
    {
        float3 param = color.xyz;
        float param_1 = exposure;
        float2 param_2 = in.uv_interp;
        float3 _1964 = do_fxaa(param, param_1, param_2, params, spvDescriptorSet0.source_color, spvDescriptorSet0.source_colorSmplr);
        color.x = _1964.x;
        color.y = _1964.y;
        color.z = _1964.z;
    }
    float3 param_3 = color.xyz;
    float param_4 = params.night_luminance / fast::max(exposure, 9.9999999600419720025001879548654e-13);
    float3 _1981 = night_vision(param_3, param_4);
    color.x = _1981.x;
    color.y = _1981.y;
    color.z = _1981.z;
    bool _1991 = (params.flags & 2u) != 0u;
    bool _1997;
    if (_1991)
    {
        _1997 = params.glow_mode != 2u;
    }
    else
    {
        _1997 = _1991;
    }
    if (_1997)
    {
        float2 param_5 = in.uv_interp;
        float3 glow = gather_glow(spvDescriptorSet2.source_glow, spvDescriptorSet2.source_glowSmplr, param_5, params) * params.glow_intensity;
        if (params.glow_map_strength > 0.001000000047497451305389404296875)
        {
            glow = mix(glow, spvDescriptorSet2.glow_map.sample(spvDescriptorSet2.glow_mapSmplr, in.uv_interp).xyz * glow, float3(params.glow_map_strength));
        }
        if (params.glow_mode == 4u)
        {
            float4 _2032 = color;
            float3 _2039 = (_2032.xyz * (1.0 - params.glow_intensity)) + glow;
            color.x = _2039.x;
            color.y = _2039.y;
            color.z = _2039.z;
        }
        else
        {
            float3 param_6 = color.xyz;
            float3 param_7 = glow;
            float param_8 = params.white;
            float3 _2056 = apply_glow(param_6, param_7, param_8, params);
            color.x = _2056.x;
            color.y = _2056.y;
            color.z = _2056.z;
        }
    }
    float2 param_9 = in.uv_interp;
    float4 _2066 = color;
    float3 _2068 = _2066.xyz * natural_vignetting(param_9, params);
    color.x = _2068.x;
    color.y = _2068.y;
    color.z = _2068.z;
    float3 param_10 = color.xyz;
    float3 _2078 = apply_tonemapping(param_10, params);
    color.x = _2078.x;
    color.y = _2078.y;
    color.z = _2078.z;
    bool _2088 = (params.flags & 2u) != 0u;
    bool _2094;
    if (_2088)
    {
        _2094 = params.glow_mode == 2u;
    }
    else
    {
        _2094 = _2088;
    }
    if (_2094)
    {
        float2 param_11 = in.uv_interp;
        float3 glow_1 = gather_glow(spvDescriptorSet2.source_glow, spvDescriptorSet2.source_glowSmplr, param_11, params) * params.glow_intensity;
        if (params.glow_map_strength > 0.001000000047497451305389404296875)
        {
            glow_1 = mix(glow_1, spvDescriptorSet2.glow_map.sample(spvDescriptorSet2.glow_mapSmplr, in.uv_interp).xyz * glow_1, float3(params.glow_map_strength));
        }
        float3 param_12 = glow_1;
        float3 _2122 = apply_tonemapping(param_12, params);
        glow_1 = _2122;
        float3 param_13 = color.xyz;
        float3 param_14 = glow_1;
        float param_15 = params.white;
        float3 _2131 = apply_glow(param_13, param_14, param_15, params);
        color.x = _2131.x;
        color.y = _2131.y;
        color.z = _2131.z;
    }
    if ((params.flags & 1u) != 0u)
    {
        float4 _2144 = color;
        float3 _2148 = _2144.xyz * params.bcs[0u];
        color.x = _2148.x;
        color.y = _2148.y;
        color.z = _2148.z;
        float3 param_16 = color.xyz;
        float3 _2158 = linear_to_srgb(param_16);
        color.x = _2158.x;
        color.y = _2158.y;
        color.z = _2158.z;
        float4 _2166 = color;
        float3 _2171 = mix(float3(0.5), _2166.xyz, float3(params.bcs[1u]));
        color.x = _2171.x;
        color.y = _2171.y;
        color.z = _2171.z;
        float4 _2179 = color;
        float4 _2185 = color;
        float3 _2190 = mix(float3(dot(float3(1.0), _2179.xyz) * 0.3333333432674407958984375), _2185.xyz, float3(params.bcs[2u]));
        color.x = _2190.x;
        color.y = _2190.y;
        color.z = _2190.z;
        if ((params.flags & 8u) != 0u)
        {
            float4 _2204 = color;
            float3 _2206 = fast::clamp(_2204.xyz, float3(0.0), float3(1.0));
            color.x = _2206.x;
            color.y = _2206.y;
            color.z = _2206.z;
            float3 param_17 = color.xyz;
            float3 _2216 = apply_color_correction(param_17, spvDescriptorSet3.source_color_correction, spvDescriptorSet3.source_color_correctionSmplr);
            color.x = _2216.x;
            color.y = _2216.y;
            color.z = _2216.z;
        }
        else
        {
            if (!((params.flags & 64u) != 0u))
            {
                float3 param_18 = color.xyz;
                float3 _2235 = srgb_to_linear(param_18);
                color.x = _2235.x;
                color.y = _2235.y;
                color.z = _2235.z;
            }
        }
    }
    else
    {
        if ((params.flags & 64u) != 0u)
        {
            float3 param_19 = color.xyz;
            float3 _2252 = linear_to_srgb(param_19);
            color.x = _2252.x;
            color.y = _2252.y;
            color.z = _2252.z;
        }
    }
    if ((params.flags & 32u) != 0u)
    {
        float2 param_20 = gl_FragCoord.xy;
        float param_21 = 255.0;
        float4 _2274 = color;
        float3 _2276 = _2274.xyz + screen_space_dither(param_20, param_21);
        color.x = _2276.x;
        color.y = _2276.y;
        color.z = _2276.z;
    }
    out.frag_color = color;
    return out;
}

