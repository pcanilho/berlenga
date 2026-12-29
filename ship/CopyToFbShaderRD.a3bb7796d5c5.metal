#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct ResType
{
    float _m0;
    float _m1;
};

struct Params
{
    float4 section;
    float2 pixel_size;
    float luminance_multiplier;
    uint flags;
    float4 color;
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
float3 linear_to_srgb(thread const float3& color)
{
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

static inline __attribute__((always_inline))
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * 0.94786727428436279296875, float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp;
    ResType _70;
    _70._m0 = modf(uv.y * 2.0, _70._m1);
    float side = _70._m1;
    uv.y = _70._m0;
    side = (side * 2.0) - 1.0;
    float3 normal = float3((uv * 2.0) - float2(1.0), 0.0);
    normal.z = 0.5 - (0.5 * ((normal.x * normal.x) + (normal.y * normal.y)));
    normal *= (-side);
    normal = fast::normalize(normal);
    float2 st = float2(precise::atan2(normal.x, normal.z), acos(normal.y));
    if (st.x < 0.0)
    {
        st.x += 6.283185482025146484375;
    }
    uv = st / float2(6.283185482025146484375, 3.1415927410125732421875);
    if (side < 0.0)
    {
        uv = float2(1.0) - uv;
    }
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, uv, level(0.0));
    uint flag_mode = (params.flags >> uint(28)) & 15u;
    if (flag_mode == 2u)
    {
        float _171 = color.w;
        float3 _172 = float3(_171);
        color.x = _172.x;
        color.y = _172.y;
        color.z = _172.z;
    }
    else
    {
        if ((params.flags & 4u) != 0u)
        {
            float _188 = color.x;
            float _190 = color.y;
            float _193 = color.z;
            float3 _195 = float3(fast::max(fast::max(_188, _190), _193));
            color.x = _195.x;
            color.y = _195.y;
            color.z = _195.z;
        }
    }
    if ((params.flags & 8u) != 0u)
    {
        float _210 = color.w;
        float4 _211 = color;
        float3 _213 = _211.xyz * _210;
        color.x = _213.x;
        color.y = _213.y;
        color.z = _213.z;
    }
    if ((params.flags & 16u) != 0u)
    {
        float3 param = color.xyz;
        float3 _230 = linear_to_srgb(param);
        color.x = _230.x;
        color.y = _230.y;
        color.z = _230.z;
        float4 _237 = color;
        float3 _241 = fast::clamp(_237.xyz, float3(0.0), float3(1.0));
        color.x = _241.x;
        color.y = _241.y;
        color.z = _241.z;
    }
    if ((params.flags & 32u) != 0u)
    {
        color.w = 1.0;
    }
    if ((params.flags & 64u) != 0u)
    {
        float3 param_1 = color.xyz;
        float3 _266 = srgb_to_linear(param_1);
        color.x = _266.x;
        color.y = _266.y;
        color.z = _266.z;
    }
    if ((params.flags & 128u) != 0u)
    {
        float4 _280 = color;
        float3 _288 = (fast::normalize((_280.xyz * 2.0) - float3(1.0)) * 0.5) + float3(0.5);
        color.x = _288.x;
        color.y = _288.y;
        color.z = _288.z;
    }
    if (flag_mode == 1u)
    {
        float _300 = color.x;
        float3 _308 = float3(log2(1.0 + (fast::max(_300, 0.0) * 1023.0)) / 10.0);
        color.x = _308.x;
        color.y = _308.y;
        color.z = _308.z;
    }
    out.frag_color = color / float4(params.luminance_multiplier);
    return out;
}

