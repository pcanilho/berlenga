#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float2 inv_size;
    uint use_debanding;
    float pad;
    float2 part_uv_max;
    float2 pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> color_tex [[id(0)]];
    sampler color_texSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> blend_tex [[id(0)]];
    sampler blend_texSmplr [[id(1)]];
};

struct main0_out
{
    float4 out_color [[color(0)]];
};

struct main0_in
{
    float2 tex_coord [[user(locn0)]];
    float4 offset [[user(locn1)]];
};

static inline __attribute__((always_inline))
void SMAAMovc(thread const bool2& cond, thread float2& variable, thread const float2& value)
{
    if (cond.x)
    {
        variable.x = value.x;
    }
    if (cond.y)
    {
        variable.y = value.y;
    }
}

static inline __attribute__((always_inline))
void SMAAMovc(thread const bool4& cond, thread float4& variable, thread const float4& value)
{
    bool2 param = cond.xy;
    float2 param_1 = variable.xy;
    float2 param_2 = value.xy;
    SMAAMovc(param, param_1, param_2);
    variable.x = param_1.x;
    variable.y = param_1.y;
    bool2 param_3 = cond.zw;
    float2 param_4 = variable.zw;
    float2 param_5 = value.zw;
    SMAAMovc(param_3, param_4, param_5);
    variable.z = param_4.x;
    variable.w = param_4.y;
}

static inline __attribute__((always_inline))
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * 0.94786727428436279296875, float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread const float3& color)
{
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

static inline __attribute__((always_inline))
float3 screen_space_dither(thread const float2& frag_coord, thread const float& bit_alignment_diviser)
{
    float3 dither = float3(dot(float2(171.0, 231.0), frag_coord));
    dither = fract(dither / float3(103.0, 71.0, 97.0));
    return (dither - float3(0.5)) / float3(bit_alignment_diviser);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float4 a;
    a.x = spvDescriptorSet1.blend_tex.sample(spvDescriptorSet1.blend_texSmplr, fast::min(in.offset.xy, params.part_uv_max)).w;
    a.y = spvDescriptorSet1.blend_tex.sample(spvDescriptorSet1.blend_texSmplr, fast::min(in.offset.zw, params.part_uv_max)).y;
    float2 _190 = spvDescriptorSet1.blend_tex.sample(spvDescriptorSet1.blend_texSmplr, in.tex_coord).xz;
    a.w = _190.x;
    a.z = _190.y;
    if (dot(a, float4(1.0)) < 9.9999997473787516355514526367188e-06)
    {
        out.out_color = spvDescriptorSet0.color_tex.sample(spvDescriptorSet0.color_texSmplr, in.tex_coord, level(0.0));
    }
    else
    {
        bool h = fast::max(a.x, a.z) > fast::max(a.y, a.w);
        float4 blending_offset = float4(0.0, a.y, 0.0, a.w);
        float2 blending_weight = a.yw;
        bool4 param = bool4(h);
        float4 param_1 = blending_offset;
        float4 param_2 = float4(a.x, 0.0, a.z, 0.0);
        SMAAMovc(param, param_1, param_2);
        blending_offset = param_1;
        bool2 param_3 = bool2(h);
        float2 param_4 = blending_weight;
        float2 param_5 = a.xz;
        SMAAMovc(param_3, param_4, param_5);
        blending_weight = param_4;
        blending_weight /= float2(dot(blending_weight, float2(1.0)));
        float4 blending_coord = fma(blending_offset, float4(params.inv_size, -params.inv_size), in.tex_coord.xyxy);
        float3 param_6 = spvDescriptorSet0.color_tex.sample(spvDescriptorSet0.color_texSmplr, fast::min(blending_coord.xy, params.part_uv_max), level(0.0)).xyz;
        float3 _289 = srgb_to_linear(param_6) * blending_weight.x;
        out.out_color.x = _289.x;
        out.out_color.y = _289.y;
        out.out_color.z = _289.z;
        float3 param_7 = spvDescriptorSet0.color_tex.sample(spvDescriptorSet0.color_texSmplr, fast::min(blending_coord.zw, params.part_uv_max), level(0.0)).xyz;
        float4 _310 = out.out_color;
        float3 _312 = _310.xyz + (srgb_to_linear(param_7) * blending_weight.y);
        out.out_color.x = _312.x;
        out.out_color.y = _312.y;
        out.out_color.z = _312.z;
        float3 param_8 = out.out_color.xyz;
        float3 _322 = linear_to_srgb(param_8);
        out.out_color.x = _322.x;
        out.out_color.y = _322.y;
        out.out_color.z = _322.z;
        out.out_color.w = spvDescriptorSet0.color_tex.sample(spvDescriptorSet0.color_texSmplr, in.tex_coord).w;
    }
    if (params.use_debanding != 0u)
    {
        float2 param_9 = gl_FragCoord.xy;
        float param_10 = 255.0;
        float4 _348 = out.out_color;
        float3 _350 = _348.xyz + screen_space_dither(param_9, param_10);
        out.out_color.x = _350.x;
        out.out_color.y = _350.y;
        out.out_color.z = _350.z;
    }
    return out;
}

