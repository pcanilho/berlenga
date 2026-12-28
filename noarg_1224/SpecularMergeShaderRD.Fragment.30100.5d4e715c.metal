#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], texture2d<float> specular [[texture(0)]], texture2d<float> ssr [[texture(1)]], texture2d<float> diffuse [[texture(2)]], sampler specularSmplr [[sampler(0)]], sampler ssrSmplr [[sampler(1)]], sampler diffuseSmplr [[sampler(2)]])
{
    main0_out out = {};
    float3 _21 = specular.sample(specularSmplr, in.uv_interp).xyz;
    out.frag_color.x = _21.x;
    out.frag_color.y = _21.y;
    out.frag_color.z = _21.z;
    out.frag_color.w = 0.0;
    float4 ssr_color = ssr.sample(ssrSmplr, in.uv_interp);
    float4 _42 = out.frag_color;
    float3 _50 = mix(_42.xyz, ssr_color.xyz, float3(ssr_color.w));
    out.frag_color.x = _50.x;
    out.frag_color.y = _50.y;
    out.frag_color.z = _50.z;
    out.frag_color += diffuse.sample(diffuseSmplr, in.uv_interp);
    return out;
}

