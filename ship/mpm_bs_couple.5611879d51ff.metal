#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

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
    float4 blockp;
    float4 diffuse_a;
    float4 diffuse_b;
    float4 diffuse_c;
};

struct Blocks
{
    uint blocks[1];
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
    constant Params* m_122 [[id(0)]];
    device Particles* __restrict m_838 [[id(1)]];
    device GridAcc* __restrict m_842 [[id(2)]];
    device GridVel* __restrict m_602 [[id(3)]];
    device Colliders* __restrict m_101 [[id(4)]];
    device ColliderImp* __restrict m_704 [[id(5)]];
    device MMData* __restrict m_846 [[id(6)]];
    device SurfaceField* __restrict m_850 [[id(7)]];
    device Blocks* __restrict m_580 [[id(8)]];
    device SDFVoxels* __restrict m_69 [[id(9)]];
};

static inline __attribute__((always_inline))
int3 unpack_block(thread const uint& k)
{
    return int3(int(k & 1023u), int((k >> uint(10)) & 1023u), int((k >> uint(20)) & 1023u)) - int3(512);
}

static inline __attribute__((always_inline))
float3 _qrot(thread const float4& q, thread const float3& v)
{
    return v + (cross(q.xyz, cross(q.xyz, v) + (v * q.w)) * 2.0);
}

static inline __attribute__((always_inline))
float sdf_voxel(thread const uint& first, thread const int3& size, thread const int3& c, device SDFVoxels& __restrict _69)
{
    return _69.sdf_voxels[first + uint(c.x + (size.x * (c.y + (size.y * c.z))))];
}

static inline __attribute__((always_inline))
float collider_baked(thread const int& i, thread const float3& p, device SDFVoxels& __restrict _69, device Colliders& __restrict _101, constant Params& _122)
{
    float3 half_size = _101.colliders[i].c1.xyz;
    float beyond = length(fast::max(abs(p) - half_size, float3(0.0)));
    if (beyond > _122.origin_dx.w)
    {
        return beyond;
    }
    uint head = uint(((device float*)&_101.colliders[i].c2)[3u] + 0.5);
    int3 size = int3(int(_69.sdf_voxels[head]), int(_69.sdf_voxels[head + 1u]), int(_69.sdf_voxels[head + 2u]));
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
    float s = mix(mix(mix(sdf_voxel(param, param_1, param_2, _69), sdf_voxel(param_3, param_4, param_5, _69), f.x), mix(sdf_voxel(param_6, param_7, param_8, _69), sdf_voxel(param_9, param_10, param_11, _69), f.x), f.y), mix(mix(sdf_voxel(param_12, param_13, param_14, _69), sdf_voxel(param_15, param_16, param_17, _69), f.x), mix(sdf_voxel(param_18, param_19, param_20, _69), sdf_voxel(param_21, param_22, param_23, _69), f.x), f.y), f.z);
    return (s * ((device float*)&_101.colliders[i].c1)[3u]) + beyond;
}

static inline __attribute__((always_inline))
float collider_sdf(thread const int& i, thread const float3& wp, device SDFVoxels& __restrict _69, device Colliders& __restrict _101, constant Params& _122)
{
    int type = int(((device float*)&_101.colliders[i].c0)[3u]);
    float3 ctr = _101.colliders[i].c0.xyz;
    if (type == 2)
    {
        return dot(wp - ctr, fast::normalize(_101.colliders[i].c1.xyz));
    }
    float4 q = _101.colliders[i].c3;
    float4 param = float4(-q.xyz, q.w);
    float3 param_1 = wp - ctr;
    float3 p = _qrot(param, param_1);
    if (type == 4)
    {
        int param_2 = i;
        float3 param_3 = p;
        return collider_baked(param_2, param_3, _69, _101, _122);
    }
    if (type == 5)
    {
        float2 d = float2(length(p.xz) - ((device float*)&_101.colliders[i].c1)[0u], abs(p.y) - ((device float*)&_101.colliders[i].c1)[1u]);
        return length(fast::max(d, float2(0.0))) + fast::min(fast::max(d.x, d.y), 0.0);
    }
    if (type == 1)
    {
        float3 d_1 = abs(p) - _101.colliders[i].c1.xyz;
        return length(fast::max(d_1, float3(0.0))) + fast::min(fast::max(d_1.x, fast::max(d_1.y, d_1.z)), 0.0);
    }
    if (type == 3)
    {
        p.y -= fast::clamp(p.y, -((device float*)&_101.colliders[i].c1)[1u], ((device float*)&_101.colliders[i].c1)[1u]);
        return length(p) - ((device float*)&_101.colliders[i].c1)[0u];
    }
    return length(p) - ((device float*)&_101.colliders[i].c1)[0u];
}

static inline __attribute__((always_inline))
float3 collider_normal(thread const int& i, thread const float3& wp, device SDFVoxels& __restrict _69, device Colliders& __restrict _101, constant Params& _122)
{
    float e = _122.origin_dx.w * 0.25;
    float2 k = float2(1.0, -1.0);
    int param = i;
    float3 param_1 = wp + (k.xyy * e);
    int param_2 = i;
    float3 param_3 = wp + (k.yyx * e);
    int param_4 = i;
    float3 param_5 = wp + (k.yxy * e);
    int param_6 = i;
    float3 param_7 = wp + (k.xxx * e);
    float3 n = (((k.xyy * collider_sdf(param, param_1, _69, _101, _122)) + (k.yyx * collider_sdf(param_2, param_3, _69, _101, _122))) + (k.yxy * collider_sdf(param_4, param_5, _69, _101, _122))) + (k.xxx * collider_sdf(param_6, param_7, _69, _101, _122));
    float len = length(n);
    float3 _557;
    if (len > 9.9999999747524270787835121154785e-07)
    {
        _557 = n / float3(len);
    }
    else
    {
        _557 = float3(0.0, 1.0, 0.0);
    }
    return _557;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint bslot = gl_WorkGroupID.x;
    if (bslot >= (*spvDescriptorSet0.m_580).blocks[0])
    {
        return;
    }
    uint lin = gl_LocalInvocationID.x;
    uint idx = (bslot * 64u) + lin;
    float4 gv = (*spvDescriptorSet0.m_602).grid_v[idx];
    if (gv.w <= 9.999999717180685365747194737196e-10)
    {
        return;
    }
    uint param = (*spvDescriptorSet0.m_580).blocks[16u + bslot];
    int3 bc = unpack_block(param);
    int3 lc = int3(int(lin) & 3, (int(lin) >> 2) & 3, int(lin) >> 4);
    float3 wp = (*spvDescriptorSet0.m_122).origin_dx.xyz + (float3((bc * int3(4)) + lc) * (*spvDescriptorSet0.m_122).origin_dx.w);
    float3 vel = gv.xyz;
    float m = gv.w;
    float skin = 0.5 * (*spvDescriptorSet0.m_122).origin_dx.w;
    float buried = 1.0 * (*spvDescriptorSet0.m_122).origin_dx.w;
    for (int ci = 0; ci < int((*spvDescriptorSet0.m_122).extra.x); ci++)
    {
        int param_1 = ci;
        float3 param_2 = wp;
        float sd = collider_sdf(param_1, param_2, (*spvDescriptorSet0.m_69), (*spvDescriptorSet0.m_101), (*spvDescriptorSet0.m_122));
        if (sd >= skin)
        {
            continue;
        }
        float3 cv = (*spvDescriptorSet0.m_101).colliders[ci].c2.xyz;
        if (sd < (-buried))
        {
            float3 dvv = cv - vel;
            int _718 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_704).cimp[(ci * 4) + 0], int(((-m) * dvv.x) * 1024.0), memory_order_relaxed);
            int _730 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_704).cimp[(ci * 4) + 1], int(((-m) * dvv.y) * 1024.0), memory_order_relaxed);
            int _742 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_704).cimp[(ci * 4) + 2], int(((-m) * dvv.z) * 1024.0), memory_order_relaxed);
            vel = cv;
            continue;
        }
        int param_3 = ci;
        float3 param_4 = wp;
        float3 nh = collider_normal(param_3, param_4, (*spvDescriptorSet0.m_69), (*spvDescriptorSet0.m_101), (*spvDescriptorSet0.m_122));
        float3 rel = vel - cv;
        float vn = dot(rel, nh);
        bool penetrating = sd < 0.0;
        if ((vn >= 0.0) && (!penetrating))
        {
            continue;
        }
        float3 rel_t = rel - (nh * fast::min(vn, 0.0));
        float3 nvel = cv + (rel_t * fast::clamp(1.0 - (*spvDescriptorSet0.m_122).extra.y, 0.0, 1.0));
        float3 dv = nvel - vel;
        float3 imp = dv * (-m);
        int _804 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_704).cimp[(ci * 4) + 0], int(imp.x * 1024.0), memory_order_relaxed);
        int _813 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_704).cimp[(ci * 4) + 1], int(imp.y * 1024.0), memory_order_relaxed);
        int _822 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_704).cimp[(ci * 4) + 2], int(imp.z * 1024.0), memory_order_relaxed);
        vel = nvel;
    }
    ((device float*)&(*spvDescriptorSet0.m_602).grid_v[idx])[0u] = vel.x;
    ((device float*)&(*spvDescriptorSet0.m_602).grid_v[idx])[1u] = vel.y;
    ((device float*)&(*spvDescriptorSet0.m_602).grid_v[idx])[2u] = vel.z;
}

