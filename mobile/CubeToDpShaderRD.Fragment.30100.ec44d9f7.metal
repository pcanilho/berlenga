#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float z_far;
    float z_near;
    float2 texel_size;
};

struct spvDescriptorSetBuffer0
{
    texturecube<float> source_cube [[id(0)]];
    sampler source_cubeSmplr [[id(1)]];
};

struct main0_out
{
    float gl_FragDepth [[depth(any)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float2 uv = in.uv_interp;
    float2 texel_size = abs(params.texel_size);
    uv = fast::clamp((uv * (float2(1.0) + (texel_size * 2.0))) - texel_size, float2(0.0), float2(1.0));
    float3 normal = float3((uv * 2.0) - float2(1.0), 0.0);
    normal.z = 0.5 * (1.0 - dot(normal.xy, normal.xy));
    normal = fast::normalize(normal);
    normal.y = -normal.y;
    if (params.texel_size.x >= 0.0)
    {
        normal.z = -normal.z;
    }
    float depth = spvDescriptorSet0.source_cube.sample(spvDescriptorSet0.source_cubeSmplr, normal).x;
    float3 unorm = abs(normal);
    bool _95 = unorm.x >= unorm.y;
    bool _103;
    if (_95)
    {
        _103 = unorm.x >= unorm.z;
    }
    else
    {
        _103 = _95;
    }
    if (_103)
    {
        unorm = (normal.x > 0.0) ? float3(1.0, 0.0, 0.0) : float3(-1.0, 0.0, 0.0);
    }
    else
    {
        bool _118 = unorm.y > unorm.x;
        bool _126;
        if (_118)
        {
            _126 = unorm.y >= unorm.z;
        }
        else
        {
            _126 = _118;
        }
        if (_126)
        {
            unorm = (normal.y > 0.0) ? float3(0.0, 1.0, 0.0) : float3(0.0, -1.0, 0.0);
        }
        else
        {
            bool _140 = unorm.z > unorm.x;
            bool _148;
            if (_140)
            {
                _148 = unorm.z > unorm.y;
            }
            else
            {
                _148 = _140;
            }
            if (_148)
            {
                unorm = (normal.z > 0.0) ? float3(0.0, 0.0, 1.0) : float3(0.0, 0.0, -1.0);
            }
            else
            {
                unorm = float3(1.0, 0.0, 0.0);
            }
        }
    }
    float depth_fix = 1.0 / dot(normal, unorm);
    depth = (2.0 * depth) - 1.0;
    float linear_depth = ((2.0 * params.z_near) * params.z_far) / ((params.z_far + params.z_near) + (depth * (params.z_far - params.z_near)));
    depth = (params.z_far - (linear_depth * depth_fix)) / params.z_far;
    out.gl_FragDepth = depth;
    return out;
}

