#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 inv_projection;
    int2 size;
    uint quarter;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
    texture2d<float, access::write> dest_normal [[id(2)]];
};

static inline __attribute__((always_inline))
float3 view_position(thread int2& p_pos, constant Params& params, texture2d<float> source_depth, sampler source_depthSmplr)
{
    p_pos = clamp(p_pos, int2(0), params.size - int2(1));
    float depth = source_depth.read(uint2(p_pos), 0).x;
    float2 uv = (float2(p_pos) + float2(0.5)) / float2(params.size);
    float4 ndc = float4((uv * 2.0) - float2(1.0), depth, 1.0);
    float4 view = params.inv_projection * ndc;
    return view.xyz / float3(view.w);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (params.quarter != 0u)
    {
        pos = ((pos >> int2(1)) * int2(4)) + (pos & int2(1));
    }
    if (any(pos >= params.size))
    {
        return;
    }
    int2 param = pos;
    float3 _121 = view_position(param, params, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    float3 c = _121;
    int2 param_1 = pos + int2(-1, 0);
    float3 _128 = view_position(param_1, params, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    float3 l = _128;
    int2 param_2 = pos + int2(1, 0);
    float3 _134 = view_position(param_2, params, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    float3 r = _134;
    int2 param_3 = pos + int2(0, -1);
    float3 _140 = view_position(param_3, params, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    float3 t = _140;
    int2 param_4 = pos + int2(0, 1);
    float3 _146 = view_position(param_4, params, spvDescriptorSet0.source_depth, spvDescriptorSet0.source_depthSmplr);
    float3 b = _146;
    float3 _162;
    if (abs(l.z - c.z) < abs(r.z - c.z))
    {
        _162 = c - l;
    }
    else
    {
        _162 = r - c;
    }
    float3 dx = _162;
    float3 _187;
    if (abs(t.z - c.z) < abs(b.z - c.z))
    {
        _187 = c - t;
    }
    else
    {
        _187 = b - c;
    }
    float3 dy = _187;
    float3 n = cross(dy, dx);
    float len = length(n);
    float3 _208;
    if (len > 0.0)
    {
        _208 = n / float3(len);
    }
    else
    {
        _208 = float3(0.0, 0.0, 1.0);
    }
    n = _208;
    if (dot(n, -c) < 0.0)
    {
        n = -n;
    }
    spvDescriptorSet0.dest_normal.write(float4((n * 0.5) + float3(0.5), 0.0), uint2(pos));
}

