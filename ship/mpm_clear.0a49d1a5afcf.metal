#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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

struct GridAcc
{
    int grid_i[1];
};

struct GridVel
{
    float4 grid_v[1];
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
    device Particles* __restrict m_84 [[id(1)]];
    device GridAcc* __restrict m_54 [[id(2)]];
    device GridVel* __restrict m_74 [[id(3)]];
    device Colliders* __restrict m_89 [[id(4)]];
    device ColliderImp* __restrict m_93 [[id(5)]];
    device MMData* __restrict m_97 [[id(6)]];
    device SurfaceField* __restrict m_101 [[id(7)]];
    device SDFVoxels* __restrict m_105 [[id(8)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint n = gl_GlobalInvocationID.x;
    uint node_count = uint(((*spvDescriptorSet0.m_23).res_count.x * (*spvDescriptorSet0.m_23).res_count.y) * (*spvDescriptorSet0.m_23).res_count.z);
    if (n >= node_count)
    {
        return;
    }
    int b = int(n) * 4;
    (*spvDescriptorSet0.m_54).grid_i[b + 0] = 0;
    (*spvDescriptorSet0.m_54).grid_i[b + 1] = 0;
    (*spvDescriptorSet0.m_54).grid_i[b + 2] = 0;
    (*spvDescriptorSet0.m_54).grid_i[b + 3] = 0;
    (*spvDescriptorSet0.m_74).grid_v[n] = float4(0.0);
}

