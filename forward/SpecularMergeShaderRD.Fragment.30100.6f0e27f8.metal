#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct spvDescriptorSetBuffer0
{
    texture2d<float> specular [[id(0)]];
    sampler specularSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> ssr [[id(0)]];
    sampler ssrSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> diffuse [[id(0)]];
    sampler diffuseSmplr [[id(1)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]])
{
    main0_out out = {};
    float3 _21 = spvDescriptorSet0.specular.sample(spvDescriptorSet0.specularSmplr, in.uv_interp).xyz;
    out.frag_color.x = _21.x;
    out.frag_color.y = _21.y;
    out.frag_color.z = _21.z;
    out.frag_color.w = 0.0;
    float4 ssr_color = spvDescriptorSet1.ssr.sample(spvDescriptorSet1.ssrSmplr, in.uv_interp);
    float4 _42 = out.frag_color;
    float3 _50 = mix(_42.xyz, ssr_color.xyz, float3(ssr_color.w));
    out.frag_color.x = _50.x;
    out.frag_color.y = _50.y;
    out.frag_color.z = _50.z;
    out.frag_color += spvDescriptorSet2.diffuse.sample(spvDescriptorSet2.diffuseSmplr, in.uv_interp);
    return out;
}

