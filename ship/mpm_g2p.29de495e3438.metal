#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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

struct Particle_1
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

struct GridVel
{
    float4 grid_v[1];
};

struct GridAcc
{
    int grid_i[1];
};

struct ColliderImp
{
    int cimp[1];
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
    constant Params* m_84 [[id(0)]];
    device Particles* __restrict m_66 [[id(1)]];
    device GridAcc* __restrict m_1059 [[id(2)]];
    device GridVel* __restrict m_765 [[id(3)]];
    device Colliders* __restrict m_181 [[id(4)]];
    device ColliderImp* __restrict m_1063 [[id(5)]];
    device MMData* __restrict m_1067 [[id(6)]];
    device SurfaceField* __restrict m_1071 [[id(7)]];
    device SDFVoxels* __restrict m_154 [[id(8)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _66)
{
    return ((device float*)&_66.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _84)
{
    float3 gp = (x - _84.origin_dx.xyz) / float3(_84.origin_dx.w);
    base = int3(gp - float3(0.5));
    fx = gp - float3(base);
}

static inline __attribute__((always_inline))
float3 bspline(thread const float& fx)
{
    float3 w;
    w.x = (0.5 * (1.5 - fx)) * (1.5 - fx);
    w.y = 0.75 - ((fx - 1.0) * (fx - 1.0));
    w.z = (0.5 * (fx - 0.5)) * (fx - 0.5);
    return w;
}

static inline __attribute__((always_inline))
int node_index(thread const int3& c, constant Params& _84)
{
    return (((c.z * _84.res_count.y) + c.y) * _84.res_count.x) + c.x;
}

static inline __attribute__((always_inline))
float3 _qrot(thread const float4& q, thread const float3& v)
{
    return v + (cross(q.xyz, cross(q.xyz, v) + (v * q.w)) * 2.0);
}

static inline __attribute__((always_inline))
float sdf_voxel(thread const uint& first, thread const int3& size, thread const int3& c, device SDFVoxels& __restrict _154)
{
    return _154.sdf_voxels[first + uint(c.x + (size.x * (c.y + (size.y * c.z))))];
}

static inline __attribute__((always_inline))
float collider_baked(thread const int& i, thread const float3& p, constant Params& _84, device SDFVoxels& __restrict _154, device Colliders& __restrict _181)
{
    float3 half_size = _181.colliders[i].c1.xyz;
    float beyond = length(fast::max(abs(p) - half_size, float3(0.0)));
    if (beyond > _84.origin_dx.w)
    {
        return beyond;
    }
    uint head = uint(((device float*)&_181.colliders[i].c2)[3u] + 0.5);
    int3 size = int3(int(_154.sdf_voxels[head]), int(_154.sdf_voxels[head + 1u]), int(_154.sdf_voxels[head + 2u]));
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
    float s = mix(mix(mix(sdf_voxel(param, param_1, param_2, _154), sdf_voxel(param_3, param_4, param_5, _154), f.x), mix(sdf_voxel(param_6, param_7, param_8, _154), sdf_voxel(param_9, param_10, param_11, _154), f.x), f.y), mix(mix(sdf_voxel(param_12, param_13, param_14, _154), sdf_voxel(param_15, param_16, param_17, _154), f.x), mix(sdf_voxel(param_18, param_19, param_20, _154), sdf_voxel(param_21, param_22, param_23, _154), f.x), f.y), f.z);
    return (s * ((device float*)&_181.colliders[i].c1)[3u]) + beyond;
}

static inline __attribute__((always_inline))
float collider_sdf(thread const int& i, thread const float3& wp, constant Params& _84, device SDFVoxels& __restrict _154, device Colliders& __restrict _181)
{
    int type = int(((device float*)&_181.colliders[i].c0)[3u]);
    float3 ctr = _181.colliders[i].c0.xyz;
    if (type == 2)
    {
        return dot(wp - ctr, fast::normalize(_181.colliders[i].c1.xyz));
    }
    float4 q = _181.colliders[i].c3;
    float4 param = float4(-q.xyz, q.w);
    float3 param_1 = wp - ctr;
    float3 p = _qrot(param, param_1);
    if (type == 4)
    {
        int param_2 = i;
        float3 param_3 = p;
        return collider_baked(param_2, param_3, _84, _154, _181);
    }
    if (type == 5)
    {
        float2 d = float2(length(p.xz) - ((device float*)&_181.colliders[i].c1)[0u], abs(p.y) - ((device float*)&_181.colliders[i].c1)[1u]);
        return length(fast::max(d, float2(0.0))) + fast::min(fast::max(d.x, d.y), 0.0);
    }
    if (type == 1)
    {
        float3 d_1 = abs(p) - _181.colliders[i].c1.xyz;
        return length(fast::max(d_1, float3(0.0))) + fast::min(fast::max(d_1.x, fast::max(d_1.y, d_1.z)), 0.0);
    }
    if (type == 3)
    {
        p.y -= fast::clamp(p.y, -((device float*)&_181.colliders[i].c1)[1u], ((device float*)&_181.colliders[i].c1)[1u]);
        return length(p) - ((device float*)&_181.colliders[i].c1)[0u];
    }
    return length(p) - ((device float*)&_181.colliders[i].c1)[0u];
}

static inline __attribute__((always_inline))
float3 collider_normal(thread const int& i, thread const float3& wp, constant Params& _84, device SDFVoxels& __restrict _154, device Colliders& __restrict _181)
{
    float e = _84.origin_dx.w * 0.25;
    float2 k = float2(1.0, -1.0);
    int param = i;
    float3 param_1 = wp + (k.xyy * e);
    int param_2 = i;
    float3 param_3 = wp + (k.yyx * e);
    int param_4 = i;
    float3 param_5 = wp + (k.yxy * e);
    int param_6 = i;
    float3 param_7 = wp + (k.xxx * e);
    float3 n = (((k.xyy * collider_sdf(param, param_1, _84, _154, _181)) + (k.yyx * collider_sdf(param_2, param_3, _84, _154, _181))) + (k.yxy * collider_sdf(param_4, param_5, _84, _154, _181))) + (k.xxx * collider_sdf(param_6, param_7, _84, _154, _181));
    float len = length(n);
    float3 _625;
    if (len > 9.9999999747524270787835121154785e-07)
    {
        _625 = n / float3(len);
    }
    else
    {
        _625 = float3(0.0, 1.0, 0.0);
    }
    return _625;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_84).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_66)))
    {
        return;
    }
    Particle_1 _665;
    _665.x_d = (*spvDescriptorSet0.m_66).particles[id].x_d;
    _665.v = (*spvDescriptorSet0.m_66).particles[id].v;
    _665.c0 = (*spvDescriptorSet0.m_66).particles[id].c0;
    _665.c1 = (*spvDescriptorSet0.m_66).particles[id].c1;
    _665.c2 = (*spvDescriptorSet0.m_66).particles[id].c2;
    _665.f0 = (*spvDescriptorSet0.m_66).particles[id].f0;
    _665.f1 = (*spvDescriptorSet0.m_66).particles[id].f1;
    _665.f2 = (*spvDescriptorSet0.m_66).particles[id].f2;
    Particle_1 p = _665;
    float3 x = p.x_d.xyz;
    float3 param_1 = x;
    int3 param_2;
    float3 param_3;
    grid_local(param_1, param_2, param_3, (*spvDescriptorSet0.m_84));
    int3 base = param_2;
    float3 fx = param_3;
    float param_4 = fx.x;
    float3 wx = bspline(param_4);
    float param_5 = fx.y;
    float3 wy = bspline(param_5);
    float param_6 = fx.z;
    float3 wz = bspline(param_6);
    float3 new_v = float3(0.0);
    float3x3 new_C = float3x3(float3(0.0), float3(0.0), float3(0.0));
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
        {
            for (int k = 0; k < 3; k++)
            {
                int3 node = base + int3(i, j, k);
                bool _734 = any(node < int3(0));
                bool _745;
                if (!_734)
                {
                    _745 = any(node >= (*spvDescriptorSet0.m_84).res_count.xyz);
                }
                else
                {
                    _745 = _734;
                }
                if (_745)
                {
                    continue;
                }
                float w = (wx[i] * wy[j]) * wz[k];
                int3 param_7 = node;
                float3 gv = (*spvDescriptorSet0.m_765).grid_v[node_index(param_7, (*spvDescriptorSet0.m_84))].xyz;
                float3 dpos = ((*spvDescriptorSet0.m_84).origin_dx.xyz + (float3(node) * (*spvDescriptorSet0.m_84).origin_dx.w)) - x;
                new_v += (gv * w);
                float3x3 _801 = float3x3(gv * dpos.x, gv * dpos.y, gv * dpos.z) * ((4.0 / ((*spvDescriptorSet0.m_84).origin_dx.w * (*spvDescriptorSet0.m_84).origin_dx.w)) * w);
                new_C = float3x3(new_C[0] + _801[0], new_C[1] + _801[1], new_C[2] + _801[2]);
            }
        }
    }
    float damp = ((*spvDescriptorSet0.m_84).bmax.w > 0.5) ? 0.99199998378753662109375 : 0.995999991893768310546875;
    if ((*spvDescriptorSet0.m_84).bmax.w > 1.5)
    {
        damp = mix(damp, 1.0, smoothstep(0.5, 1.5, length(new_v)));
    }
    new_v *= damp;
    float sp = length(new_v);
    if (sp > 25.0)
    {
        new_v *= (25.0 / sp);
    }
    x += (new_v * (*spvDescriptorSet0.m_84).gravity_dt.w);
    for (int ci = 0; ci < int((*spvDescriptorSet0.m_84).extra.x); ci++)
    {
        int param_8 = ci;
        float3 param_9 = x;
        float sd = collider_sdf(param_8, param_9, (*spvDescriptorSet0.m_84), (*spvDescriptorSet0.m_154), (*spvDescriptorSet0.m_181));
        if (sd < 0.0)
        {
            int param_10 = ci;
            float3 param_11 = x;
            float3 nh = collider_normal(param_10, param_11, (*spvDescriptorSet0.m_84), (*spvDescriptorSet0.m_154), (*spvDescriptorSet0.m_181));
            x += (nh * ((-sd) + 9.9999997473787516355514526367188e-05));
            float vn = dot(new_v - (*spvDescriptorSet0.m_181).colliders[ci].c2.xyz, nh);
            if (vn < 0.0)
            {
                new_v -= (nh * vn);
            }
        }
    }
    float3 lo = (*spvDescriptorSet0.m_84).bmin.xyz + float3((*spvDescriptorSet0.m_84).origin_dx.w * 1.5);
    float3 hi = (*spvDescriptorSet0.m_84).bmax.xyz - float3((*spvDescriptorSet0.m_84).origin_dx.w * 1.5);
    if (x.x < lo.x)
    {
        x.x = lo.x;
        new_v.x *= (-0.20000000298023223876953125);
    }
    if (x.y < lo.y)
    {
        x.y = lo.y;
        new_v.y *= (-0.20000000298023223876953125);
    }
    if (x.z < lo.z)
    {
        x.z = lo.z;
        new_v.z *= (-0.20000000298023223876953125);
    }
    if (x.x > hi.x)
    {
        x.x = hi.x;
        new_v.x *= (-0.20000000298023223876953125);
    }
    if (x.y > hi.y)
    {
        x.y = hi.y;
        new_v.y *= (-0.20000000298023223876953125);
    }
    if (x.z > hi.z)
    {
        x.z = hi.z;
        new_v.z *= (-0.20000000298023223876953125);
    }
    (*spvDescriptorSet0.m_66).particles[id].x_d = float4(x, p.x_d.w);
    (*spvDescriptorSet0.m_66).particles[id].v = float4(new_v, 0.0);
    (*spvDescriptorSet0.m_66).particles[id].c0 = float4(new_C[0], 0.0);
    (*spvDescriptorSet0.m_66).particles[id].c1 = float4(new_C[1], 0.0);
    (*spvDescriptorSet0.m_66).particles[id].c2 = float4(new_C[2], 0.0);
}

