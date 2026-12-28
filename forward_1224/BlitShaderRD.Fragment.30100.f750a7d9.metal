#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Pos
{
    float4 src_rect;
    float4 dst_rect;
    float rotation_sin;
    float rotation_cos;
    float2 eye_center;
    float k1;
    float k2;
    float upscale;
    float aspect_ratio;
    uint layer;
    uint source_is_srgb;
    uint use_debanding;
    uint target_color_space;
    float reference_multiplier;
    float output_max_value;
    uint pad1;
    uint pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> src_rt [[id(0)]];
    sampler src_rtSmplr [[id(1)]];
};

struct main0_out
{
    float4 color [[color(0)]];
};

struct main0_in
{
    float2 uv [[user(locn0)]];
};

static inline __attribute__((always_inline))
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * 0.94786727428436279296875, float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

static inline __attribute__((always_inline))
float3 linear_to_pq(thread const float3& y)
{
    float3 ym = powr(fast::max(y, float3(0.0)), float3(0.1593017578125));
    return powr((float3(0.8359375) + (ym * 18.8515625)) / (float3(1.0) + (ym * 18.6875)), float3(78.84375));
}

static inline __attribute__((always_inline))
float3 screen_space_dither(thread const float2& frag_coord)
{
    float3 dither = float3(dot(float2(171.0, 231.0), frag_coord));
    dither = fract(dither / float3(103.0, 71.0, 97.0));
    return (dither - float3(0.5)) / float3(255.0);
}

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread const float3& color)
{
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Pos& data [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 coords = (((in.uv - data.src_rect.xy) / data.src_rect.zw) * 2.0) - float2(1.0);
    float2 offset = coords - data.eye_center;
    offset.y /= data.aspect_ratio;
    float2 offset_sq = offset * offset;
    float radius_sq = offset_sq.x + offset_sq.y;
    float radius_s4 = radius_sq * radius_sq;
    float distortion_scale = (1.0 + (data.k1 * radius_sq)) + (data.k2 * radius_s4);
    offset *= distortion_scale;
    offset.y *= data.aspect_ratio;
    coords = offset + data.eye_center;
    coords /= float2(data.upscale);
    bool _204 = coords.x < (-1.0);
    bool _211;
    if (!_204)
    {
        _211 = coords.y < (-1.0);
    }
    else
    {
        _211 = _204;
    }
    bool _218;
    if (!_211)
    {
        _218 = coords.x > 1.0;
    }
    else
    {
        _218 = _211;
    }
    bool _225;
    if (!_218)
    {
        _225 = coords.y > 1.0;
    }
    else
    {
        _225 = _218;
    }
    if (_225)
    {
        out.color = float4(0.0, 0.0, 0.0, 1.0);
    }
    else
    {
        coords = (coords + float2(1.0)) / float2(2.0);
        if (any(data.src_rect.zw != float2(1.0)))
        {
            coords = fast::min(data.src_rect.xy + (coords * data.src_rect.zw), (data.src_rect.xy + data.src_rect.zw) - (float2(0.5) / float2(int3(spvDescriptorSet0.src_rt.get_width(), spvDescriptorSet0.src_rt.get_height(), spvDescriptorSet0.src_rt.get_array_size()).xy)));
        }
        float3 _285 = float3(coords, float(data.layer));
        out.color = spvDescriptorSet0.src_rt.sample(spvDescriptorSet0.src_rtSmplr, _285.xy, uint(rint(_285.z)));
    }
    if (data.target_color_space == 0u)
    {
        if ((data.source_is_srgb != 0u) == true)
        {
            float3 param = out.color.xyz;
            float3 _304 = srgb_to_linear(param);
            out.color.x = _304.x;
            out.color.y = _304.y;
            out.color.z = _304.z;
        }
        float4 _313 = out.color;
        float3 _319 = fast::clamp(_313.xyz, float3(0.0), float3(data.output_max_value));
        out.color.x = _319.x;
        out.color.y = _319.y;
        out.color.z = _319.z;
        float4 _329 = out.color;
        float3 _331 = _329.xyz * data.reference_multiplier;
        out.color.x = _331.x;
        out.color.y = _331.y;
        out.color.z = _331.z;
    }
    else
    {
        if (data.target_color_space == 2u)
        {
            if ((data.source_is_srgb != 0u) == true)
            {
                float3 param_1 = out.color.xyz;
                float3 _353 = srgb_to_linear(param_1);
                out.color.x = _353.x;
                out.color.y = _353.y;
                out.color.z = _353.z;
            }
            float4 _360 = out.color;
            float3 _365 = fast::clamp(_360.xyz, float3(0.0), float3(data.output_max_value));
            out.color.x = _365.x;
            out.color.y = _365.y;
            out.color.z = _365.z;
            float3 param_2 = float3x3(float3(0.627403914928436279296875, 0.069097287952899932861328125, 0.01639143936336040496826171875), float3(0.3292830288410186767578125, 0.9195404052734375, 0.08801330626010894775390625), float3(0.0433130674064159393310546875, 0.01136231608688831329345703125, 0.895595252513885498046875)) * (out.color.xyz * data.reference_multiplier);
            float3 _393 = linear_to_pq(param_2);
            out.color.x = _393.x;
            out.color.y = _393.y;
            out.color.z = _393.z;
            if (data.use_debanding != 0u)
            {
                float2 param_3 = gl_FragCoord.xy;
                float4 _414 = out.color;
                float3 _416 = _414.xyz + (screen_space_dither(param_3) * 0.2492668628692626953125);
                out.color.x = _416.x;
                out.color.y = _416.y;
                out.color.z = _416.z;
            }
        }
        else
        {
            if (data.target_color_space == 1u)
            {
                if ((data.source_is_srgb != 0u) == false)
                {
                    float3 param_4 = out.color.xyz;
                    float3 _439 = linear_to_srgb(param_4);
                    out.color.x = _439.x;
                    out.color.y = _439.y;
                    out.color.z = _439.z;
                    if (data.use_debanding != 0u)
                    {
                        float2 param_5 = gl_FragCoord.xy;
                        float4 _455 = out.color;
                        float3 _457 = _455.xyz + screen_space_dither(param_5);
                        out.color.x = _457.x;
                        out.color.y = _457.y;
                        out.color.z = _457.z;
                    }
                }
            }
        }
    }
    return out;
}

