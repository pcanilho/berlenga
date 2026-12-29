#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Blocks
{
    uint blocks[1];
};

struct GridAcc
{
    int grid_i[1];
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
    constant Params* m_91 [[id(0)]];
    device Particles* __restrict m_204 [[id(1)]];
    device GridAcc* __restrict m_78 [[id(2)]];
    device GridVel* __restrict m_106 [[id(3)]];
    device Colliders* __restrict m_209 [[id(4)]];
    device ColliderImp* __restrict m_213 [[id(5)]];
    device MMData* __restrict m_217 [[id(6)]];
    device SurfaceField* __restrict m_221 [[id(7)]];
    device Blocks* __restrict m_46 [[id(8)]];
    device SDFVoxels* __restrict m_225 [[id(9)]];
};

static inline __attribute__((always_inline))
int3 unpack_block(thread const uint& k)
{
    return int3(int(k & 1023u), int((k >> uint(10)) & 1023u), int((k >> uint(20)) & 1023u)) - int3(512);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint bslot = gl_WorkGroupID.x;
    if (bslot >= (*spvDescriptorSet0.m_46).blocks[0])
    {
        return;
    }
    uint lin = gl_LocalInvocationID.x;
    uint idx = (bslot * 64u) + lin;
    int b = int(idx) * 4;
    float m = (float((*spvDescriptorSet0.m_78).grid_i[b + 0]) / 8388608.0) * (*spvDescriptorSet0.m_91).fluid.w;
    if (m <= 9.999999717180685365747194737196e-10)
    {
        (*spvDescriptorSet0.m_106).grid_v[idx] = float4(0.0);
        return;
    }
    float3 mom = (float3(float((*spvDescriptorSet0.m_78).grid_i[b + 1]), float((*spvDescriptorSet0.m_78).grid_i[b + 2]), float((*spvDescriptorSet0.m_78).grid_i[b + 3])) / float3(8388608.0)) * (*spvDescriptorSet0.m_91).fluid.w;
    float3 vel = (mom / float3(m)) + ((*spvDescriptorSet0.m_91).gravity_dt.xyz * (*spvDescriptorSet0.m_91).gravity_dt.w);
    uint param = (*spvDescriptorSet0.m_46).blocks[16u + bslot];
    int3 bc = unpack_block(param);
    int3 lc = int3(int(lin) & 3, (int(lin) >> 2) & 3, int(lin) >> 4);
    int3 c = (bc * int3(4)) + lc;
    bool _182 = c.y < 2;
    bool _188;
    if (_182)
    {
        _188 = vel.y < 0.0;
    }
    else
    {
        _188 = _182;
    }
    if (_188)
    {
        vel.y = 0.0;
    }
    (*spvDescriptorSet0.m_106).grid_v[idx] = float4(vel, m);
}

