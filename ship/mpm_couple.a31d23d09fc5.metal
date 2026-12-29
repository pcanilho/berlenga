#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Params
{
    float4 gravity_dt;
    float4 origin_dx;
    int4 res_count;
    float4 fluid;
    float4 bmin;
    float4 bmax;
    float4 extra;
    float4 gran;
};

struct SDFVoxels
{
    float sdf_voxels[1];
};

struct Collider
{
    float4 c0;
    float4 c1;
    float4 c2;
    float4 c3;
};

struct Colliders
{
    Collider colliders[1];
};

struct GridVel
{
    float4 grid_v[1];
};

struct ColliderImp
{
    int cimp[1];
};

struct Particle
{
    float4 x_d;
    float4 v;
    float4 c0;
    float4 c1;
    float4 c2;
    float4 f0;
    float4 f1;
    float4 f2;
};

struct Particles
{
    Particle particles[1];
};

struct GridAcc
{
    int grid_i[1];
};

struct MMData
{
    float mm[1];
};

struct SurfaceField
{
    int surf_i[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_51 [[id(0)]];
    device Particles* __restrict m_821 [[id(1)]];
    device GridAcc* __restrict m_825 [[id(2)]];
    device GridVel* __restrict m_604 [[id(3)]];
    device Colliders* __restrict m_114 [[id(4)]];
    device ColliderImp* __restrict m_687 [[id(5)]];
    device MMData* __restrict m_829 [[id(6)]];
    device SurfaceField* __restrict m_833 [[id(7)]];
    device SDFVoxels* __restrict m_84 [[id(8)]];
};

static inline __attribute__((always_inline))
int3 node_coord(thread const int& n, constant Params& _51)
{
    int x = spvSMod(n, _51.res_count.x);
    int y = spvSMod(n / _51.res_count.x, _51.res_count.y);
    int z = n / (_51.res_count.x * _51.res_count.y);
    return int3(x, y, z);
}

static inline __attribute__((always_inline))
float3 _qrot(thread const float4& q, thread const float3& v)
{
    return v + (cross(q.xyz, cross(q.xyz, v) + (v * q.w)) * 2.0);
}

static inline __attribute__((always_inline))
float sdf_voxel(thread const uint& first, thread const int3& size, thread const int3& c, device SDFVoxels& __restrict _84)
{
    return _84.sdf_voxels[first + uint(c.x + (size.x * (c.y + (size.y * c.z))))];
}

static inline __attribute__((always_inline))
float collider_baked(thread const int& i, thread const float3& p, constant Params& _51, device SDFVoxels& __restrict _84, device Colliders& __restrict _114)
{
    float3 half_size = _114.colliders[i].c1.xyz;
    float beyond = length(fast::max(abs(p) - half_size, float3(0.0)));
    if (beyond > _51.origin_dx.w)
    {
        return beyond;
    }
    uint head = uint(((device float*)&_114.colliders[i].c2)[3u] + 0.5);
    int3 size = int3(int(_84.sdf_voxels[head]), int(_84.sdf_voxels[head + 1u]), int(_84.sdf_voxels[head + 2u]));
    uint first = head + 3u;
    float3 g = fast::clamp(((((p / half_size) * 0.5) + float3(0.5)) * float3(size)) - float3(0.5), float3(0.0), float3(size - int3(1)));
    int3 a = int3(g);
    int3 b = min((a + int3(1)), (size - int3(1)));
    float3 f = g - float3(a);
    uint param = first;
    int3 param_1 = size;
    int3 param_2 = a;
    uint param_3 = first;
    int3 param_4 = size;
    int3 param_5 = int3(b.x, a.y, a.z);
    uint param_6 = first;
    int3 param_7 = size;
    int3 param_8 = int3(a.x, b.y, a.z);
    uint param_9 = first;
    int3 param_10 = size;
    int3 param_11 = int3(b.x, b.y, a.z);
    uint param_12 = first;
    int3 param_13 = size;
    int3 param_14 = int3(a.x, a.y, b.z);
    uint param_15 = first;
    int3 param_16 = size;
    int3 param_17 = int3(b.x, a.y, b.z);
    uint param_18 = first;
    int3 param_19 = size;
    int3 param_20 = int3(a.x, b.y, b.z);
    uint param_21 = first;
    int3 param_22 = size;
    int3 param_23 = b;
    float s = mix(mix(mix(sdf_voxel(param, param_1, param_2, _84), sdf_voxel(param_3, param_4, param_5, _84), f.x), mix(sdf_voxel(param_6, param_7, param_8, _84), sdf_voxel(param_9, param_10, param_11, _84), f.x), f.y), mix(mix(sdf_voxel(param_12, param_13, param_14, _84), sdf_voxel(param_15, param_16, param_17, _84), f.x), mix(sdf_voxel(param_18, param_19, param_20, _84), sdf_voxel(param_21, param_22, param_23, _84), f.x), f.y), f.z);
    return (s * ((device float*)&_114.colliders[i].c1)[3u]) + beyond;
}

static inline __attribute__((always_inline))
float collider_sdf(thread const int& i, thread const float3& wp, constant Params& _51, device SDFVoxels& __restrict _84, device Colliders& __restrict _114)
{
    int type = int(((device float*)&_114.colliders[i].c0)[3u]);
    float3 ctr = _114.colliders[i].c0.xyz;
    if (type == 2)
    {
        return dot(wp - ctr, fast::normalize(_114.colliders[i].c1.xyz));
    }
    float4 q = _114.colliders[i].c3;
    float4 param = float4(-q.xyz, q.w);
    float3 param_1 = wp - ctr;
    float3 p = _qrot(param, param_1);
    if (type == 4)
    {
        int param_2 = i;
        float3 param_3 = p;
        return collider_baked(param_2, param_3, _51, _84, _114);
    }
    if (type == 5)
    {
        float2 d = float2(length(p.xz) - ((device float*)&_114.colliders[i].c1)[0u], abs(p.y) - ((device float*)&_114.colliders[i].c1)[1u]);
        return length(fast::max(d, float2(0.0))) + fast::min(fast::max(d.x, d.y), 0.0);
    }
    if (type == 1)
    {
        float3 d_1 = abs(p) - _114.colliders[i].c1.xyz;
        return length(fast::max(d_1, float3(0.0))) + fast::min(fast::max(d_1.x, fast::max(d_1.y, d_1.z)), 0.0);
    }
    if (type == 3)
    {
        p.y -= fast::clamp(p.y, -((device float*)&_114.colliders[i].c1)[1u], ((device float*)&_114.colliders[i].c1)[1u]);
        return length(p) - ((device float*)&_114.colliders[i].c1)[0u];
    }
    return length(p) - ((device float*)&_114.colliders[i].c1)[0u];
}

static inline __attribute__((always_inline))
float3 collider_normal(thread const int& i, thread const float3& wp, constant Params& _51, device SDFVoxels& __restrict _84, device Colliders& __restrict _114)
{
    float e = _51.origin_dx.w * 0.25;
    float2 k = float2(1.0, -1.0);
    int param = i;
    float3 param_1 = wp + (k.xyy * e);
    int param_2 = i;
    float3 param_3 = wp + (k.yyx * e);
    int param_4 = i;
    float3 param_5 = wp + (k.yxy * e);
    int param_6 = i;
    float3 param_7 = wp + (k.xxx * e);
    float3 n = (((k.xyy * collider_sdf(param, param_1, _51, _84, _114)) + (k.yyx * collider_sdf(param_2, param_3, _51, _84, _114))) + (k.yxy * collider_sdf(param_4, param_5, _51, _84, _114))) + (k.xxx * collider_sdf(param_6, param_7, _51, _84, _114));
    float len = length(n);
    float3 _565;
    if (len > 9.9999999747524270787835121154785e-07)
    {
        _565 = n / float3(len);
    }
    else
    {
        _565 = float3(0.0, 1.0, 0.0);
    }
    return _565;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint n = gl_GlobalInvocationID.x;
    uint node_count = uint(((*spvDescriptorSet0.m_51).res_count.x * (*spvDescriptorSet0.m_51).res_count.y) * (*spvDescriptorSet0.m_51).res_count.z);
    if (n >= node_count)
    {
        return;
    }
    float4 gv = (*spvDescriptorSet0.m_604).grid_v[n];
    if (gv.w <= 9.999999717180685365747194737196e-10)
    {
        return;
    }
    int param = int(n);
    int3 c = node_coord(param, (*spvDescriptorSet0.m_51));
    float3 wp = (*spvDescriptorSet0.m_51).origin_dx.xyz + (float3(c) * (*spvDescriptorSet0.m_51).origin_dx.w);
    float3 vel = gv.xyz;
    float m = gv.w;
    float skin = 0.5 * (*spvDescriptorSet0.m_51).origin_dx.w;
    float buried = 1.0 * (*spvDescriptorSet0.m_51).origin_dx.w;
    for (int ci = 0; ci < int((*spvDescriptorSet0.m_51).extra.x); ci++)
    {
        int param_1 = ci;
        float3 param_2 = wp;
        float sd = collider_sdf(param_1, param_2, (*spvDescriptorSet0.m_51), (*spvDescriptorSet0.m_84), (*spvDescriptorSet0.m_114));
        if (sd >= skin)
        {
            continue;
        }
        float3 cv = (*spvDescriptorSet0.m_114).colliders[ci].c2.xyz;
        if (sd < (-buried))
        {
            float3 dvv = cv - vel;
            int _701 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_687).cimp[(ci * 4) + 0], int(((-m) * dvv.x) * 1024.0), memory_order_relaxed);
            int _713 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_687).cimp[(ci * 4) + 1], int(((-m) * dvv.y) * 1024.0), memory_order_relaxed);
            int _725 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_687).cimp[(ci * 4) + 2], int(((-m) * dvv.z) * 1024.0), memory_order_relaxed);
            vel = cv;
            continue;
        }
        int param_3 = ci;
        float3 param_4 = wp;
        float3 nh = collider_normal(param_3, param_4, (*spvDescriptorSet0.m_51), (*spvDescriptorSet0.m_84), (*spvDescriptorSet0.m_114));
        float3 rel = vel - cv;
        float vn = dot(rel, nh);
        bool penetrating = sd < 0.0;
        if ((vn >= 0.0) && (!penetrating))
        {
            continue;
        }
        float3 rel_t = rel - (nh * fast::min(vn, 0.0));
        float3 nvel = cv + (rel_t * fast::clamp(1.0 - (*spvDescriptorSet0.m_51).extra.y, 0.0, 1.0));
        float3 dv = nvel - vel;
        float3 imp = dv * (-m);
        int _787 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_687).cimp[(ci * 4) + 0], int(imp.x * 1024.0), memory_order_relaxed);
        int _796 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_687).cimp[(ci * 4) + 1], int(imp.y * 1024.0), memory_order_relaxed);
        int _805 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_687).cimp[(ci * 4) + 2], int(imp.z * 1024.0), memory_order_relaxed);
        vel = nvel;
    }
    ((device float*)&(*spvDescriptorSet0.m_604).grid_v[n])[0u] = vel.x;
    ((device float*)&(*spvDescriptorSet0.m_604).grid_v[n])[1u] = vel.y;
    ((device float*)&(*spvDescriptorSet0.m_604).grid_v[n])[2u] = vel.z;
}

