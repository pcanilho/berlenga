#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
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

struct SurfaceField
{
    int surf_i[1];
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

struct SDFVoxels
{
    float sdf_voxels[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_105 [[id(0)]];
    device Particles* __restrict m_34 [[id(1)]];
    device GridAcc* __restrict m_494 [[id(2)]];
    device GridVel* __restrict m_498 [[id(3)]];
    device Colliders* __restrict m_503 [[id(4)]];
    device ColliderImp* __restrict m_507 [[id(5)]];
    device MMData* __restrict m_511 [[id(6)]];
    device SurfaceField* __restrict m_470 [[id(7)]];
    device Blocks* __restrict m_126 [[id(8)]];
    device SDFVoxels* __restrict m_515 [[id(9)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _34)
{
    return ((device float*)&_34.particles[p_id].v)[3u] > 0.5;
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
int block_lookup(thread const int3& bc, constant Params& _105, device Blocks& __restrict _126)
{
    int3 param = bc;
    uint key = pack_block(param);
    uint param_1 = key;
    uint _101 = hash_u32(param_1);
    uint h = _101 & (uint(_105.blockp.x) - 1u);
    for (uint t = 0u; t < 48u; t++)
    {
        uint k = _126.blocks[(16u + uint(_105.blockp.y)) + h];
        if (k == key)
        {
            uint v = _126.blocks[((16u + uint(_105.blockp.y)) + uint(_105.blockp.x)) + h];
            for (int g = 0; (v == 4294967295u) && (g < 1024); g++)
            {
                v = _126.blocks[((16u + uint(_105.blockp.y)) + uint(_105.blockp.x)) + h];
            }
            return int(v);
        }
        if (k == 4294967295u)
        {
            return -1;
        }
        h = (h + 1u) & (uint(_105.blockp.x) - 1u);
    }
    return -1;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_105).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_34)))
    {
        return;
    }
    float3 x = (*spvDescriptorSet0.m_34).particles[id].x_d.xyz;
    float h = fast::max((*spvDescriptorSet0.m_105).extra.w, (*spvDescriptorSet0.m_105).origin_dx.w);
    float h2 = h * h;
    float norm = ((315.0 / (201.0619354248046875 * powr(h, 9.0))) * (*spvDescriptorSet0.m_105).fluid.w) * (*spvDescriptorSet0.m_105).bmin.w;
    int R = min((int(ceil(h / (*spvDescriptorSet0.m_105).origin_dx.w)) + 1), 4);
    int3 base = int3(floor((x - (*spvDescriptorSet0.m_105).origin_dx.xyz) / float3((*spvDescriptorSet0.m_105).origin_dx.w)));
    int3 lo_bc = (base - int3(R)) >> int3(2);
    spvUnsafeArray<int, 27> kbs;
    for (int a = 0; a < 3; a++)
    {
        for (int b = 0; b < 3; b++)
        {
            for (int c = 0; c < 3; c++)
            {
                int3 param_1 = lo_bc + int3(a, b, c);
                kbs[(((c * 3) + b) * 3) + a] = block_lookup(param_1, (*spvDescriptorSet0.m_105), (*spvDescriptorSet0.m_126));
            }
        }
    }
    int _342 = -R;
    for (int dz = _342; dz <= R; dz++)
    {
        int _353 = -R;
        for (int dy = _353; dy <= R; dy++)
        {
            int _364 = -R;
            for (int dx = _364; dx <= R; dx++)
            {
                int3 nc = base + int3(dx, dy, dz);
                int3 d = (nc >> int3(2)) - lo_bc;
                bool _390 = any(d < int3(0));
                bool _398;
                if (!_390)
                {
                    _398 = any(d > int3(2));
                }
                else
                {
                    _398 = _390;
                }
                if (_398)
                {
                    continue;
                }
                int slot = kbs[(((d.z * 3) + d.y) * 3) + d.x];
                if (slot < 0)
                {
                    continue;
                }
                float3 np = (*spvDescriptorSet0.m_105).origin_dx.xyz + (float3(nc) * (*spvDescriptorSet0.m_105).origin_dx.w);
                float dd = dot(np - x, np - x);
                if (dd >= h2)
                {
                    continue;
                }
                int3 lc = nc & int3(3);
                int idx = ((slot * 64) + (((lc.z * 4) + lc.y) * 4)) + lc.x;
                float t = h2 - dd;
                int _484 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_470).surf_i[idx], int((((norm * t) * t) * t) * 256.0), memory_order_relaxed);
            }
        }
    }
}

