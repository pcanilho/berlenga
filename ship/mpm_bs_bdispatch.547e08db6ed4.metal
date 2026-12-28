#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Blocks
{
    uint blocks[1];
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

struct BArgs
{
    uint bargs[1];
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

struct MMData
{
    float mm[1];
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
    constant Params* m_23 [[id(0)]];
    device Particles* __restrict m_47 [[id(1)]];
    device GridAcc* __restrict m_51 [[id(2)]];
    device GridVel* __restrict m_55 [[id(3)]];
    device Colliders* __restrict m_60 [[id(4)]];
    device ColliderImp* __restrict m_64 [[id(5)]];
    device MMData* __restrict m_68 [[id(6)]];
    device SurfaceField* __restrict m_72 [[id(7)]];
    device Blocks* __restrict m_12 [[id(8)]];
    device SDFVoxels* __restrict m_76 [[id(9)]];
    device BArgs* __restrict m_36 [[id(10)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]])
{
    uint n = min((*spvDescriptorSet0.m_12).blocks[0], uint((*spvDescriptorSet0.m_23).blockp.y));
    (*spvDescriptorSet0.m_12).blocks[0] = n;
    (*spvDescriptorSet0.m_36).bargs[0] = n;
    (*spvDescriptorSet0.m_36).bargs[1] = 1u;
    (*spvDescriptorSet0.m_36).bargs[2] = 1u;
}

