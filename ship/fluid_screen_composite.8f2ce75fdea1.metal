#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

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

struct spvDescriptorSetBuffer0
{
    constant Params* p [[id(0)]];
    texture2d<float> zimg [[id(1)]];
    texture2d<uint> thick_img [[id(2)]];
    texture2d<float, access::write> surf_a [[id(3)]];
    texture2d<float, access::write> surf_b [[id(4)]];
    texture2d<float> scene_depth [[id(5)]];
    sampler scene_depthSmplr [[id(6)]];
    texture2d<uint> foam_depth_img [[id(7)]];
    texture2d<uint> foam_img [[id(8)]];
    texture2d<float, access::write> liquid_depth [[id(9)]];
    texture2d<uint> raw_depth [[id(10)]];
};

static inline __attribute__((always_inline))
float3 view_pos(thread const float2& px, thread const float& z, constant Params& p)
{
    float2 ndc = (((px + float2(0.5)) / float2(p.size.xy)) * 2.0) - float2(1.0);
    float4 v = p.inv_proj * float4(ndc, 0.5, 1.0);
    float3 dir = v.xyz / float3(v.w);
    return dir * (z / (-dir.z));
}

static inline __attribute__((always_inline))
float zat(thread int2& q, thread const float& fallback, constant Params& p, texture2d<float> zimg)
{
    q = clamp(q, int2(0), p.size.xy - int2(1));
    float z = zimg.read(uint2(q)).x;
    return (z > 1000000015047466219876688855040.0) ? fallback : z;
}

static inline __attribute__((always_inline))
float rzat(thread int2& q, constant Params& p, texture2d<uint> raw_depth)
{
    q = clamp(q, int2(0), p.size.xy - int2(1));
    return as_type<float>(raw_depth.read(uint2(q)).x);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 fpx = int2(gl_GlobalInvocationID.xy);
    if (any(fpx >= (*spvDescriptorSet0.p).frame.xy))
    {
        return;
    }
    float2 uv = (float2(fpx) + float2(0.5)) / float2((*spvDescriptorSet0.p).frame.xy);
    float sd = spvDescriptorSet0.scene_depth.read(uint2(fpx), 0).x;
    float4 sv = (*spvDescriptorSet0.p).inv_proj * float4((uv * 2.0) - float2(1.0), sd, 1.0);
    float scene_z = (-sv.z) / sv.w;
    float out_depth = sd;
    float surface_z = 1000000015047466219876688855040.0;
    float3 n = float3(0.0, 0.0, 1.0);
    float z_out = 0.0;
    float T = 0.0;
    float a = 0.0;
    float fa = 0.0;
    float2 l = ((float2(fpx) + float2(0.5)) / float2(float((*spvDescriptorSet0.p).frame.z))) - float2(0.5);
    int2 b = int2(floor(l));
    float2 t = l - float2(b);
    spvUnsafeArray<int2, 4> _232 = spvUnsafeArray<int2, 4>({ b, b + int2(1, 0), b + int2(0, 1), b + int2(1) });
    spvUnsafeArray<int2, 4> qs = _232;
    spvUnsafeArray<float, 4> _261 = spvUnsafeArray<float, 4>({ (1.0 - t.x) * (1.0 - t.y), t.x * (1.0 - t.y), (1.0 - t.x) * t.y, t.x * t.y });
    spvUnsafeArray<float, 4> ws = _261;
    float coverage = 0.0;
    float z = 0.0;
    float best = -1.0;
    int2 px = b;
    float foam = 0.0;
    float foam_z = 1000000015047466219876688855040.0;
    for (int k = 0; k < 4; k++)
    {
        int2 q = clamp(qs[k], int2(0), (*spvDescriptorSet0.p).size.xy - int2(1));
        float fk = float(spvDescriptorSet0.foam_img.read(uint2(q)).x) / 1000.0;
        if (fk > 0.0)
        {
            foam += (fk * ws[k]);
            foam_z = fast::min(foam_z, as_type<float>(spvDescriptorSet0.foam_depth_img.read(uint2(q)).x));
        }
        float zk = spvDescriptorSet0.zimg.read(uint2(q)).x;
        if (zk > 1000000015047466219876688855040.0)
        {
            continue;
        }
        coverage += ws[k];
        z += (zk * ws[k]);
        T += ((float(spvDescriptorSet0.thick_img.read(uint2(q)).x) / (*spvDescriptorSet0.p).misc.w) * ws[k]);
        if (ws[k] > best)
        {
            best = ws[k];
            px = q;
        }
    }
    bool _371 = coverage > 0.0;
    bool _379;
    if (_371)
    {
        _379 = (z / coverage) <= scene_z;
    }
    else
    {
        _379 = _371;
    }
    if (_379)
    {
        z /= coverage;
        T /= coverage;
        float zc = spvDescriptorSet0.zimg.read(uint2(px)).x;
        float2 param = float2(px);
        float param_1 = zc;
        float3 P = view_pos(param, param_1, (*spvDescriptorSet0.p));
        int2 param_2 = px + int2(1, 0);
        float param_3 = 1000000015047466219876688855040.0;
        float _405 = zat(param_2, param_3, (*spvDescriptorSet0.p), spvDescriptorSet0.zimg);
        float zr = _405;
        int2 param_4 = px - int2(1, 0);
        float param_5 = 1000000015047466219876688855040.0;
        float _411 = zat(param_4, param_5, (*spvDescriptorSet0.p), spvDescriptorSet0.zimg);
        float zl = _411;
        int2 param_6 = px + int2(0, 1);
        float param_7 = 1000000015047466219876688855040.0;
        float _417 = zat(param_6, param_7, (*spvDescriptorSet0.p), spvDescriptorSet0.zimg);
        float zu = _417;
        int2 param_8 = px - int2(0, 1);
        float param_9 = 1000000015047466219876688855040.0;
        float _423 = zat(param_8, param_9, (*spvDescriptorSet0.p), spvDescriptorSet0.zimg);
        float zd = _423;
        bool _428 = zr < 100000001504746621987668885504.0;
        bool _446;
        if (_428)
        {
            bool _432 = zl > 100000001504746621987668885504.0;
            bool _445;
            if (!_432)
            {
                _445 = abs(zr - zc) < abs(zc - zl);
            }
            else
            {
                _445 = _432;
            }
            _446 = _445;
        }
        else
        {
            _446 = _428;
        }
        bool use_r = _446;
        bool _449 = zu < 100000001504746621987668885504.0;
        bool _467;
        if (_449)
        {
            bool _453 = zd > 100000001504746621987668885504.0;
            bool _466;
            if (!_453)
            {
                _466 = abs(zu - zc) < abs(zc - zd);
            }
            else
            {
                _466 = _453;
            }
            _467 = _466;
        }
        else
        {
            _467 = _449;
        }
        bool use_u = _467;
        float3 _470;
        if (use_r)
        {
            float2 param_10 = float2(px + int2(1, 0));
            float param_11 = zr;
            _470 = view_pos(param_10, param_11, (*spvDescriptorSet0.p)) - P;
        }
        else
        {
            float3 _485;
            if (zl < 100000001504746621987668885504.0)
            {
                float2 param_12 = float2(px - int2(1, 0));
                float param_13 = zl;
                _485 = P - view_pos(param_12, param_13, (*spvDescriptorSet0.p));
            }
            else
            {
                float2 param_14 = float2(px + int2(1, 0));
                float param_15 = zc;
                _485 = view_pos(param_14, param_15, (*spvDescriptorSet0.p)) - P;
            }
            _470 = _485;
        }
        float3 ddx = _470;
        float3 _511;
        if (use_u)
        {
            float2 param_16 = float2(px + int2(0, 1));
            float param_17 = zu;
            _511 = view_pos(param_16, param_17, (*spvDescriptorSet0.p)) - P;
        }
        else
        {
            float3 _526;
            if (zd < 100000001504746621987668885504.0)
            {
                float2 param_18 = float2(px - int2(0, 1));
                float param_19 = zd;
                _526 = P - view_pos(param_18, param_19, (*spvDescriptorSet0.p));
            }
            else
            {
                float2 param_20 = float2(px + int2(0, 1));
                float param_21 = zc;
                _526 = view_pos(param_20, param_21, (*spvDescriptorSet0.p)) - P;
            }
            _511 = _526;
        }
        float3 ddy = _511;
        n = fast::normalize(cross(ddx, ddy));
        float radius_px = (((((*spvDescriptorSet0.p).absorption.w * 0.5) * abs((*spvDescriptorSet0.p).proj[1].y)) * 0.5) * float((*spvDescriptorSet0.p).size.y)) / zc;
        float probe = fast::clamp(radius_px * 2.5, 3.0, 24.0);
        float pooled = 0.0;
        for (int k_1 = 0; k_1 < 8; k_1++)
        {
            float2 dir = float2(cos(float(k_1) * 0.785398006439208984375), sin(float(k_1) * 0.785398006439208984375));
            int2 param_22 = px + int2(round(dir * probe));
            float param_23 = 1000000015047466219876688855040.0;
            float _606 = zat(param_22, param_23, (*spvDescriptorSet0.p), spvDescriptorSet0.zimg);
            pooled += float(_606 < 100000001504746621987668885504.0);
        }
        pooled /= 8.0;
        int2 param_24 = px;
        float _619 = rzat(param_24, (*spvDescriptorSet0.p), spvDescriptorSet0.raw_depth);
        float rc = _619;
        if ((pooled < 1.0) && (rc < 1000000015047466219876688855040.0))
        {
            float2 param_25 = float2(px);
            float param_26 = rc;
            float3 RP = view_pos(param_25, param_26, (*spvDescriptorSet0.p));
            int2 param_27 = px + int2(1, 0);
            float _638 = rzat(param_27, (*spvDescriptorSet0.p), spvDescriptorSet0.raw_depth);
            float rr = _638;
            int2 param_28 = px - int2(1, 0);
            float _643 = rzat(param_28, (*spvDescriptorSet0.p), spvDescriptorSet0.raw_depth);
            float rl = _643;
            int2 param_29 = px + int2(0, 1);
            float _648 = rzat(param_29, (*spvDescriptorSet0.p), spvDescriptorSet0.raw_depth);
            float ru = _648;
            int2 param_30 = px - int2(0, 1);
            float _653 = rzat(param_30, (*spvDescriptorSet0.p), spvDescriptorSet0.raw_depth);
            float rd = _653;
            bool _656 = rr < 1000000015047466219876688855040.0;
            bool _674;
            if (_656)
            {
                bool _660 = rl >= 1000000015047466219876688855040.0;
                bool _673;
                if (!_660)
                {
                    _673 = abs(rr - rc) < abs(rc - rl);
                }
                else
                {
                    _673 = _660;
                }
                _674 = _673;
            }
            else
            {
                _674 = _656;
            }
            bool rur = _674;
            bool _677 = ru < 1000000015047466219876688855040.0;
            bool _695;
            if (_677)
            {
                bool _681 = rd >= 1000000015047466219876688855040.0;
                bool _694;
                if (!_681)
                {
                    _694 = abs(ru - rc) < abs(rc - rd);
                }
                else
                {
                    _694 = _681;
                }
                _695 = _694;
            }
            else
            {
                _695 = _677;
            }
            bool ruu = _695;
            float3 _698;
            if (rur)
            {
                float2 param_31 = float2(px + int2(1, 0));
                float param_32 = rr;
                _698 = view_pos(param_31, param_32, (*spvDescriptorSet0.p)) - RP;
            }
            else
            {
                float3 _713;
                if (rl < 1000000015047466219876688855040.0)
                {
                    float2 param_33 = float2(px - int2(1, 0));
                    float param_34 = rl;
                    _713 = RP - view_pos(param_33, param_34, (*spvDescriptorSet0.p));
                }
                else
                {
                    _713 = float3(1.0, 0.0, 0.0);
                }
                _698 = _713;
            }
            float3 rdx = _698;
            float3 _731;
            if (ruu)
            {
                float2 param_35 = float2(px + int2(0, 1));
                float param_36 = ru;
                _731 = view_pos(param_35, param_36, (*spvDescriptorSet0.p)) - RP;
            }
            else
            {
                float3 _746;
                if (rd < 1000000015047466219876688855040.0)
                {
                    float2 param_37 = float2(px - int2(0, 1));
                    float param_38 = rd;
                    _746 = RP - view_pos(param_37, param_38, (*spvDescriptorSet0.p));
                }
                else
                {
                    _746 = float3(0.0, 1.0, 0.0);
                }
                _731 = _746;
            }
            float3 rdy = _731;
            float3 rn = fast::normalize(cross(rdx, rdy));
            if (dot(rn, fast::normalize(-RP)) < 0.0)
            {
                rn = -rn;
            }
            n = fast::normalize(mix(rn, n, float3(smoothstep(0.100000001490116119384765625, 0.3499999940395355224609375, pooled))));
        }
        if (dot(n, fast::normalize(-P)) < 0.0)
        {
            n = -n;
        }
        a = smoothstep(0.0, (*spvDescriptorSet0.p).light_color.w, T) * coverage;
        z_out = z;
        if (a > 0.5)
        {
            float4 v = (*spvDescriptorSet0.p).inv_proj * float4((uv * 2.0) - float2(1.0), 0.5, 1.0);
            float3 dir_1 = v.xyz / float3(v.w);
            float4 c = (*spvDescriptorSet0.p).proj * float4(dir_1 * (z / (-dir_1.z)), 1.0);
            out_depth = c.z / c.w;
            surface_z = z;
        }
    }
    if ((foam > 0.0) && (foam_z <= scene_z))
    {
        float under = fast::max(foam_z - surface_z, 0.0);
        fa = (1.0 - exp((-foam) * 1.5)) * exp((-under) * 12.0);
        if (a <= 0.0)
        {
            z_out = foam_z;
        }
    }
    spvDescriptorSet0.surf_a.write(float4(n, T * (*spvDescriptorSet0.p).shading.z), uint2(fpx));
    float _901;
    if (sv.w > 0.0)
    {
        _901 = fast::min(scene_z, 60000.0);
    }
    else
    {
        _901 = 60000.0;
    }
    spvDescriptorSet0.surf_b.write(float4(z_out, a, fa, _901), uint2(fpx));
    spvDescriptorSet0.liquid_depth.write(float4(out_depth), uint2(fpx));
}

