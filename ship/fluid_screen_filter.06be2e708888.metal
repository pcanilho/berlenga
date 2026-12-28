#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 view;
    float4x4 proj;
    float4x4 inv_proj;
    float4 absorption;
    float4 unused_a;
    float4 unused_b;
    float4 light_color;
    float4 misc;
    int4 size;
    int4 frame;
    float4 surface;
    float4 shading;
    float4 emission;
    float4 foam;
    int4 foam_n;
};

struct Push
{
    int2 dir;
    int2 pad;
};

struct spvDescriptorSetBuffer0
{
    constant Params* p [[id(0)]];
    texture2d<float> src [[id(1)]];
    texture2d<float, access::write> dst [[id(2)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 px = int2(gl_GlobalInvocationID.xy);
    if (any(px >= (*spvDescriptorSet0.p).size.xy))
    {
        return;
    }
    float z = spvDescriptorSet0.src.read(uint2(px)).x;
    if (z > 1000000015047466219876688855040.0)
    {
        spvDescriptorSet0.dst.write(float4(z), uint2(px));
        return;
    }
    float rpx = ((((*spvDescriptorSet0.p).misc.y * abs((*spvDescriptorSet0.p).proj[1].y)) * 0.5) * float((*spvDescriptorSet0.p).size.y)) / z;
    int steps = int(fast::clamp(ceil(rpx), 1.0, 8.0));
    float stride = 1.0;
    float sigma_s = float(steps) * 0.5;
    float sigma_z = (*spvDescriptorSet0.p).absorption.w;
    float sum = 0.0;
    float wsum = 0.0;
    int _102 = -steps;
    for (int j = _102; j <= steps; j++)
    {
        int _113 = -steps;
        for (int i = _113; i <= steps; i++)
        {
            float2 o = float2(float(i), float(j)) * stride;
            int2 q = clamp(px + int2(round(o)), int2(0), (*spvDescriptorSet0.p).size.xy - int2(1));
            float zq = spvDescriptorSet0.src.read(uint2(q)).x;
            if (zq > 1000000015047466219876688855040.0)
            {
                continue;
            }
            float dz = zq - z;
            float w = exp((-dot(o, o)) / ((2.0 * sigma_s) * sigma_s)) * exp(((-dz) * dz) / ((2.0 * sigma_z) * sigma_z));
            sum += (zq * w);
            wsum += w;
        }
    }
    spvDescriptorSet0.dst.write(float4(sum / fast::max(wsum, 9.9999999747524270787835121154785e-07)), uint2(px));
}

