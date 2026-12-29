#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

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

struct Points
{
    float4 pts[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* p [[id(0)]];
    texture2d<uint, access::read_write> foam_depth_img [[id(1)]];
    texture2d<uint, access::read_write> foam_img [[id(2)]];
    const device Points* m_117 [[id(3)]];
    texture2d<float> scene_depth [[id(4)]];
    sampler scene_depthSmplr [[id(5)]];
};

static inline __attribute__((always_inline))
float scene_eye_depth(thread const int2& px, constant Params& p, texture2d<float> scene_depth, sampler scene_depthSmplr)
{
    int2 fpx = min(((px * int2(p.frame.z)) + int2(p.frame.z / 2)), (p.frame.xy - int2(1)));
    float d = scene_depth.read(uint2(fpx), 0).x;
    float2 ndc = (((float2(fpx) + float2(0.5)) / float2(p.frame.xy)) * 2.0) - float2(1.0);
    float4 v = p.inv_proj * float4(ndc, d, 1.0);
    return (-v.z) / v.w;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uint((*spvDescriptorSet0.p).foam_n.x))
    {
        return;
    }
    float4 pt = (*spvDescriptorSet0.m_117).pts[i];
    float r = pt.w;
    float4 vp = (*spvDescriptorSet0.p).view * float4(pt.xyz, 1.0);
    float z = -vp.z;
    if (z < (r + 0.00999999977648258209228515625))
    {
        return;
    }
    float4 c = (*spvDescriptorSet0.p).proj * vp;
    float2 cpx = (((c.xy / float2(c.w)) * 0.5) + float2(0.5)) * float2((*spvDescriptorSet0.p).size.xy);
    float rpx = fast::max((((r * abs((*spvDescriptorSet0.p).proj[1].y)) * 0.5) * float((*spvDescriptorSet0.p).size.y)) / z, 0.75);
    int R = int(ceil(fast::min(rpx, (*spvDescriptorSet0.p).misc.z)));
    int2 cc = int2(floor(cpx));
    int _201 = -R;
    for (int y = _201; y <= R; y++)
    {
        int _212 = -R;
        for (int x = _212; x <= R; x++)
        {
            int2 px = cc + int2(x, y);
            bool _231 = any(px < int2(0));
            bool _241;
            if (!_231)
            {
                _241 = any(px >= (*spvDescriptorSet0.p).size.xy);
            }
            else
            {
                _241 = _231;
            }
            if (_241)
            {
                continue;
            }
            float2 d = ((float2(px) + float2(0.5)) - cpx) / float2(rpx);
            float d2 = dot(d, d);
            bool _260 = d2 > 1.0;
            bool _271;
            if (!_260)
            {
                int2 param = px;
                _271 = (z - r) > scene_eye_depth(param, (*spvDescriptorSet0.p), spvDescriptorSet0.scene_depth, spvDescriptorSet0.scene_depthSmplr);
            }
            else
            {
                _271 = _260;
            }
            if (_271)
            {
                continue;
            }
            uint _289 = spvDescriptorSet0.foam_depth_img.atomic_fetch_min(uint2(px), as_type<uint>(z - (r * sqrt(1.0 - d2)))).x;
            uint _298 = spvDescriptorSet0.foam_img.atomic_fetch_add(uint2(px), uint((1.0 - d2) * 1000.0)).x;
        }
    }
}

