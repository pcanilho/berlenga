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

struct MMData
{
    float mm[1];
};

struct GridAcc
{
    int grid_i[1];
};

struct GridVel
{
    float4 grid_v[1];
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

struct ColliderImp
{
    int cimp[1];
};

struct SurfaceField
{
    int surf_i[1];
};

struct SDFVoxels
{
    float sdf_voxels[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_44 [[id(0)]];
    device Particles* __restrict m_19 [[id(1)]];
    device GridAcc* __restrict m_307 [[id(2)]];
    device GridVel* __restrict m_311 [[id(3)]];
    device Colliders* __restrict m_316 [[id(4)]];
    device ColliderImp* __restrict m_320 [[id(5)]];
    device MMData* __restrict m_82 [[id(6)]];
    device SurfaceField* __restrict m_324 [[id(7)]];
    device SDFVoxels* __restrict m_328 [[id(8)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _19)
{
    return ((device float*)&_19.particles[p_id].v)[3u] > 0.5;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_44).res_count.w))
    {
        return;
    }
    float3 x = (*spvDescriptorSet0.m_19).particles[id].x_d.xyz;
    uint o = id * 12u;
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_19)))
    {
        for (uint k = 0u; k < 12u; k++)
        {
            (*spvDescriptorSet0.m_82).mm[o + k] = 0.0;
        }
        return;
    }
    float3x3 m = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    if ((*spvDescriptorSet0.m_44).bmax.w > 1.5)
    {
        uint h = (id * 747796405u) + 2891336453u;
        h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
        h = (h >> 22u) ^ h;
        float3 r = float3(float(h & 1023u), float((h >> 10u) & 1023u), float((h >> 20u) & 1023u)) / float3(1023.0);
        float3 axis = fast::normalize(((r * 2.0) - float3(1.0)) + float3(0.001000000047497451305389404296875));
        float angle = (r.x * 6.283185482025146484375) + (((x.x + x.y) + x.z) * 8.0);
        float c = cos(angle);
        float sn = sin(angle);
        float3x3 k_1 = float3x3(float3(0.0, axis.z, -axis.y), float3(-axis.z, 0.0, axis.x), float3(axis.y, -axis.x, 0.0));
        float3x3 _205 = k_1 * sn;
        float3x3 _215 = float3x3(float3(1.0, 0.0, 0.0) + _205[0], float3(0.0, 1.0, 0.0) + _205[1], float3(0.0, 0.0, 1.0) + _205[2]);
        float3x3 _221 = (k_1 * k_1) * (1.0 - c);
        m = float3x3(_215[0] + _221[0], _215[1] + _221[1], _215[2] + _221[2]) * (0.75 + (0.5 * r.y));
    }
    (*spvDescriptorSet0.m_82).mm[o + 0u] = m[0].x;
    (*spvDescriptorSet0.m_82).mm[o + 1u] = m[1].x;
    (*spvDescriptorSet0.m_82).mm[o + 2u] = m[2].x;
    (*spvDescriptorSet0.m_82).mm[o + 3u] = x.x;
    (*spvDescriptorSet0.m_82).mm[o + 4u] = m[0].y;
    (*spvDescriptorSet0.m_82).mm[o + 5u] = m[1].y;
    (*spvDescriptorSet0.m_82).mm[o + 6u] = m[2].y;
    (*spvDescriptorSet0.m_82).mm[o + 7u] = x.y;
    (*spvDescriptorSet0.m_82).mm[o + 8u] = m[0].z;
    (*spvDescriptorSet0.m_82).mm[o + 9u] = m[1].z;
    (*spvDescriptorSet0.m_82).mm[o + 10u] = m[2].z;
    (*spvDescriptorSet0.m_82).mm[o + 11u] = x.z;
}

