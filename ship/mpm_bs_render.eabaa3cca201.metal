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
    float4 blockp;
    float4 diffuse_a;
    float4 diffuse_b;
    float4 diffuse_c;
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

struct Blocks
{
    uint blocks[1];
};

struct SDFVoxels
{
    float sdf_voxels[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_44 [[id(0)]];
    device Particles* __restrict m_19 [[id(1)]];
    device GridAcc* __restrict m_148 [[id(2)]];
    device GridVel* __restrict m_152 [[id(3)]];
    device Colliders* __restrict m_157 [[id(4)]];
    device ColliderImp* __restrict m_161 [[id(5)]];
    device MMData* __restrict m_82 [[id(6)]];
    device SurfaceField* __restrict m_165 [[id(7)]];
    device Blocks* __restrict m_169 [[id(8)]];
    device SDFVoxels* __restrict m_173 [[id(9)]];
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
    (*spvDescriptorSet0.m_82).mm[o + 0u] = 1.0;
    (*spvDescriptorSet0.m_82).mm[o + 1u] = 0.0;
    (*spvDescriptorSet0.m_82).mm[o + 2u] = 0.0;
    (*spvDescriptorSet0.m_82).mm[o + 3u] = x.x;
    (*spvDescriptorSet0.m_82).mm[o + 4u] = 0.0;
    (*spvDescriptorSet0.m_82).mm[o + 5u] = 1.0;
    (*spvDescriptorSet0.m_82).mm[o + 6u] = 0.0;
    (*spvDescriptorSet0.m_82).mm[o + 7u] = x.y;
    (*spvDescriptorSet0.m_82).mm[o + 8u] = 0.0;
    (*spvDescriptorSet0.m_82).mm[o + 9u] = 0.0;
    (*spvDescriptorSet0.m_82).mm[o + 10u] = 1.0;
    (*spvDescriptorSet0.m_82).mm[o + 11u] = x.z;
}

