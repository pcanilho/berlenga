#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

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

struct Blocks
{
    uint blocks[1];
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
    constant Params* m_59 [[id(0)]];
    device Particles* __restrict m_42 [[id(1)]];
    device GridAcc* __restrict m_327 [[id(2)]];
    device GridVel* __restrict m_331 [[id(3)]];
    device Colliders* __restrict m_336 [[id(4)]];
    device ColliderImp* __restrict m_340 [[id(5)]];
    device MMData* __restrict m_344 [[id(6)]];
    device SurfaceField* __restrict m_348 [[id(7)]];
    device Blocks* __restrict m_130 [[id(8)]];
    device SDFVoxels* __restrict m_352 [[id(9)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _42)
{
    return ((device float*)&_42.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _59)
{
    float3 gp = (x - _59.origin_dx.xyz) / float3(_59.origin_dx.w);
    base = int3(floor(gp - float3(0.5)));
    fx = gp - float3(base);
}

static inline __attribute__((always_inline))
uint pack_block(thread const int3& bc)
{
    uint3 u = uint3(bc + int3(512));
    return (u.x | (u.y << uint(10))) | (u.z << uint(20));
}

static inline __attribute__((always_inline))
uint hash_u32(thread uint& k)
{
    k ^= (k >> uint(16));
    k *= 2146121005u;
    k ^= (k >> uint(15));
    k *= 2221713035u;
    k ^= (k >> uint(16));
    return k;
}

static inline __attribute__((always_inline))
void block_touch(thread const int3& bc, constant Params& _59, device Blocks& __restrict _130)
{
    if (_130.blocks[0] >= uint(_59.blockp.y))
    {
        return;
    }
    int3 param = bc;
    uint key = pack_block(param);
    uint param_1 = key;
    uint _149 = hash_u32(param_1);
    uint h = _149 & (uint(_59.blockp.x) - 1u);
    for (uint t = 0u; t < 48u; t++)
    {
        uint _175;
        do
        {
            _175 = 4294967295u;
        } while (!atomic_compare_exchange_weak_explicit((device atomic_uint*)&_130.blocks[(16u + uint(_59.blockp.y)) + h], &_175, key, memory_order_relaxed, memory_order_relaxed) && _175 == 4294967295u);
        uint prev = _175;
        if (prev == 4294967295u)
        {
            uint _182 = atomic_fetch_add_explicit((device atomic_uint*)&_130.blocks[0], 1u, memory_order_relaxed);
            uint slot = _182;
            if (slot >= uint(_59.blockp.y))
            {
                slot = uint(_59.blockp.y) - 1u;
            }
            _130.blocks[16u + slot] = key;
            _130.blocks[((16u + uint(_59.blockp.y)) + uint(_59.blockp.x)) + h] = slot;
            return;
        }
        if (prev == key)
        {
            return;
        }
        h = (h + 1u) & (uint(_59.blockp.x) - 1u);
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_59).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_42)))
    {
        return;
    }
    float3 x = (*spvDescriptorSet0.m_42).particles[id].x_d.xyz;
    float3 param_1 = x;
    int3 param_2;
    float3 param_3;
    grid_local(param_1, param_2, param_3, (*spvDescriptorSet0.m_59));
    int3 base = param_2;
    float3 fx = param_3;
    int3 base_bc = base >> int3(2);
    bool _272 = any(base_bc < int3(-500));
    bool _281;
    if (!_272)
    {
        _281 = any(base_bc > int3(499));
    }
    else
    {
        _281 = _272;
    }
    if (_281)
    {
        return;
    }
    for (int dz = 0; dz < 2; dz++)
    {
        for (int dy = 0; dy < 2; dy++)
        {
            for (int dx = 0; dx < 2; dx++)
            {
                int3 param_4 = base_bc + int3(dx, dy, dz);
                block_touch(param_4, (*spvDescriptorSet0.m_59), (*spvDescriptorSet0.m_130));
            }
        }
    }
}

