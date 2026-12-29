#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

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
    constant Params* m_20 [[id(0)]];
    device Particles* __restrict m_250 [[id(1)]];
    device GridAcc* __restrict m_87 [[id(2)]];
    device GridVel* __restrict m_105 [[id(3)]];
    device Colliders* __restrict m_255 [[id(4)]];
    device ColliderImp* __restrict m_259 [[id(5)]];
    device MMData* __restrict m_263 [[id(6)]];
    device SurfaceField* __restrict m_267 [[id(7)]];
    device SDFVoxels* __restrict m_271 [[id(8)]];
};

static inline __attribute__((always_inline))
int3 node_coord(thread const int& n, constant Params& _20)
{
    int x = spvSMod(n, _20.res_count.x);
    int y = spvSMod(n / _20.res_count.x, _20.res_count.y);
    int z = n / (_20.res_count.x * _20.res_count.y);
    return int3(x, y, z);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint n = gl_GlobalInvocationID.x;
    uint node_count = uint(((*spvDescriptorSet0.m_20).res_count.x * (*spvDescriptorSet0.m_20).res_count.y) * (*spvDescriptorSet0.m_20).res_count.z);
    if (n >= node_count)
    {
        return;
    }
    int b = int(n) * 4;
    float m = float((*spvDescriptorSet0.m_87).grid_i[b + 0]) / 8388608.0;
    if (m <= 9.999999717180685365747194737196e-10)
    {
        (*spvDescriptorSet0.m_105).grid_v[n] = float4(0.0);
        return;
    }
    float3 mom = float3(float((*spvDescriptorSet0.m_87).grid_i[b + 1]), float((*spvDescriptorSet0.m_87).grid_i[b + 2]), float((*spvDescriptorSet0.m_87).grid_i[b + 3])) / float3(8388608.0);
    float3 vel = mom / float3(m);
    vel += ((*spvDescriptorSet0.m_20).gravity_dt.xyz * (*spvDescriptorSet0.m_20).gravity_dt.w);
    int param = int(n);
    int3 c = node_coord(param, (*spvDescriptorSet0.m_20));
    bool _159 = c.x < 2;
    bool _165;
    if (_159)
    {
        _165 = vel.x < 0.0;
    }
    else
    {
        _165 = _159;
    }
    if (_165)
    {
        vel.x = 0.0;
    }
    bool _171 = c.y < 2;
    bool _177;
    if (_171)
    {
        _177 = vel.y < 0.0;
    }
    else
    {
        _177 = _171;
    }
    if (_177)
    {
        vel.y = 0.0;
    }
    bool _183 = c.z < 2;
    bool _189;
    if (_183)
    {
        _189 = vel.z < 0.0;
    }
    else
    {
        _189 = _183;
    }
    if (_189)
    {
        vel.z = 0.0;
    }
    bool _198 = c.x >= ((*spvDescriptorSet0.m_20).res_count.x - 2);
    bool _204;
    if (_198)
    {
        _204 = vel.x > 0.0;
    }
    else
    {
        _204 = _198;
    }
    if (_204)
    {
        vel.x = 0.0;
    }
    bool _213 = c.y >= ((*spvDescriptorSet0.m_20).res_count.y - 2);
    bool _219;
    if (_213)
    {
        _219 = vel.y > 0.0;
    }
    else
    {
        _219 = _213;
    }
    if (_219)
    {
        vel.y = 0.0;
    }
    bool _228 = c.z >= ((*spvDescriptorSet0.m_20).res_count.z - 2);
    bool _234;
    if (_228)
    {
        _234 = vel.z > 0.0;
    }
    else
    {
        _234 = _228;
    }
    if (_234)
    {
        vel.z = 0.0;
    }
    (*spvDescriptorSet0.m_105).grid_v[n] = float4(vel, m);
}

