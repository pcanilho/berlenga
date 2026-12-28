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
    constant Params* m_110 [[id(0)]];
    device Particles* __restrict m_62 [[id(1)]];
    device GridAcc* __restrict m_589 [[id(2)]];
    device GridVel* __restrict m_837 [[id(3)]];
    device Colliders* __restrict m_842 [[id(4)]];
    device ColliderImp* __restrict m_846 [[id(5)]];
    device MMData* __restrict m_850 [[id(6)]];
    device SurfaceField* __restrict m_854 [[id(7)]];
    device Blocks* __restrict m_202 [[id(8)]];
    device SDFVoxels* __restrict m_858 [[id(9)]];
};

constant spvUnsafeArray<bool, 8> _289 = spvUnsafeArray<bool, 8>({ false, false, false, false, false, false, false, false });

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _62)
{
    return ((device float*)&_62.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _110)
{
    float3 gp = (x - _110.origin_dx.xyz) / float3(_110.origin_dx.w);
    base = int3(floor(gp - float3(0.5)));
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
int block_lookup(thread const int3& bc, constant Params& _110, device Blocks& __restrict _202)
{
    int3 param = bc;
    uint key = pack_block(param);
    uint param_1 = key;
    uint _182 = hash_u32(param_1);
    uint h = _182 & (uint(_110.blockp.x) - 1u);
    for (uint t = 0u; t < 48u; t++)
    {
        uint k = _202.blocks[(16u + uint(_110.blockp.y)) + h];
        if (k == key)
        {
            uint v = _202.blocks[((16u + uint(_110.blockp.y)) + uint(_110.blockp.x)) + h];
            for (int g = 0; (v == 4294967295u) && (g < 1024); g++)
            {
                v = _202.blocks[((16u + uint(_110.blockp.y)) + uint(_110.blockp.x)) + h];
            }
            return int(v);
        }
        if (k == 4294967295u)
        {
            return -1;
        }
        h = (h + 1u) & (uint(_110.blockp.x) - 1u);
    }
    return -1;
}

static inline __attribute__((always_inline))
void resolve_blocks(thread const int3& base_bc, thread const int3& top_bc, thread spvUnsafeArray<int, 8>& bs, constant Params& _110, device Blocks& __restrict _202)
{
    bool3 split = top_bc != base_bc;
    spvUnsafeArray<bool, 8> have = spvUnsafeArray<bool, 8>({ false, false, false, false, false, false, false, false });
    spvUnsafeArray<int, 8> cache;
    for (int dz = 0; dz < 2; dz++)
    {
        for (int dy = 0; dy < 2; dy++)
        {
            for (int dx = 0; dx < 2; dx++)
            {
                int ix = split.x ? dx : 0;
                int iy = split.y ? dy : 0;
                int iz = split.z ? dz : 0;
                int key = ((iz * 4) + (iy * 2)) + ix;
                if (!have[key])
                {
                    int3 param = base_bc + int3(ix, iy, iz);
                    cache[key] = block_lookup(param, _110, _202);
                    have[key] = true;
                }
                bs[((dz * 4) + (dy * 2)) + dx] = cache[key];
            }
        }
    }
}

static inline __attribute__((always_inline))
int cell_slot(thread const int3& c, thread const int3& base_bc, thread const spvUnsafeArray<int, 8>& bs)
{
    int3 cbc = c >> int3(2);
    int3 d = cbc - base_bc;
    int slot = bs[((d.z * 4) + (d.y * 2)) + d.x];
    if (slot < 0)
    {
        return -1;
    }
    int3 lc = c & int3(3);
    int lin = (((lc.z * 4) + lc.y) * 4) + lc.x;
    return (slot * 64) + lin;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_110).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_62)))
    {
        return;
    }
    Particle_1 _454;
    _454.x_d = (*spvDescriptorSet0.m_62).particles[id].x_d;
    _454.v = (*spvDescriptorSet0.m_62).particles[id].v;
    _454.c0 = (*spvDescriptorSet0.m_62).particles[id].c0;
    _454.c1 = (*spvDescriptorSet0.m_62).particles[id].c1;
    _454.c2 = (*spvDescriptorSet0.m_62).particles[id].c2;
    _454.f0 = (*spvDescriptorSet0.m_62).particles[id].f0;
    _454.f1 = (*spvDescriptorSet0.m_62).particles[id].f1;
    _454.f2 = (*spvDescriptorSet0.m_62).particles[id].f2;
    Particle_1 p = _454;
    float3 x = p.x_d.xyz;
    float3 v = p.v.xyz;
    float3x3 C = float3x3(float3(p.c0.xyz), float3(p.c1.xyz), float3(p.c2.xyz));
    float3 param_1 = x;
    int3 param_2;
    float3 param_3;
    grid_local(param_1, param_2, param_3, (*spvDescriptorSet0.m_110));
    int3 base = param_2;
    float3 fx = param_3;
    float param_4 = fx.x;
    float3 wx = bspline(param_4);
    float param_5 = fx.y;
    float3 wy = bspline(param_5);
    float param_6 = fx.z;
    float3 wz = bspline(param_6);
    int3 base_bc = base >> int3(2);
    int3 param_7 = base_bc;
    int3 param_8 = (base + int3(2)) >> int3(2);
    spvUnsafeArray<int, 8> param_9;
    resolve_blocks(param_7, param_8, param_9, (*spvDescriptorSet0.m_110), (*spvDescriptorSet0.m_202));
    spvUnsafeArray<int, 8> bs = param_9;
    float mass_here = 0.0;
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
        {
            for (int k = 0; k < 3; k++)
            {
                int3 param_10 = base + int3(i, j, k);
                int3 param_11 = base_bc;
                spvUnsafeArray<int, 8> param_12 = bs;
                int idx = cell_slot(param_10, param_11, param_12);
                if (idx < 0)
                {
                    continue;
                }
                float w = (wx[i] * wy[j]) * wz[k];
                mass_here += (((w * float((*spvDescriptorSet0.m_589).grid_i[(idx * 4) + 0])) / 8388608.0) * (*spvDescriptorSet0.m_110).fluid.w);
            }
        }
    }
    float density = mass_here / (((*spvDescriptorSet0.m_110).origin_dx.w * (*spvDescriptorSet0.m_110).origin_dx.w) * (*spvDescriptorSet0.m_110).origin_dx.w);
    float ratio = fast::clamp(density / (*spvDescriptorSet0.m_110).fluid.x, 0.60000002384185791015625, 2.0);
    float pressure = (*spvDescriptorSet0.m_110).fluid.y * (powr(ratio, 7.0) - 1.0);
    pressure = fast::max(pressure, (-0.00999999977648258209228515625) * (*spvDescriptorSet0.m_110).fluid.y);
    float _646 = -pressure;
    float3x3 stress = float3x3(float3(_646, 0.0, 0.0), float3(0.0, _646, 0.0), float3(0.0, 0.0, _646));
    float3x3 _655 = transpose(C);
    float3x3 _666 = float3x3(C[0] + _655[0], C[1] + _655[1], C[2] + _655[2]) * (*spvDescriptorSet0.m_110).fluid.z;
    stress = float3x3(stress[0] + _666[0], stress[1] + _666[1], stress[2] + _666[2]);
    float vol = (*spvDescriptorSet0.m_110).fluid.w / fast::max(density, 1.0);
    float3x3 _688 = C * (*spvDescriptorSet0.m_110).fluid.w;
    float3x3 _702 = stress * ((((*spvDescriptorSet0.m_110).gravity_dt.w * vol) * 4.0) / ((*spvDescriptorSet0.m_110).origin_dx.w * (*spvDescriptorSet0.m_110).origin_dx.w));
    float3x3 affine = float3x3(_688[0] - _702[0], _688[1] - _702[1], _688[2] - _702[2]);
    ((device float*)&(*spvDescriptorSet0.m_62).particles[id].x_d)[3u] = density;
    for (int i_1 = 0; i_1 < 3; i_1++)
    {
        for (int j_1 = 0; j_1 < 3; j_1++)
        {
            for (int k_1 = 0; k_1 < 3; k_1++)
            {
                int3 node = base + int3(i_1, j_1, k_1);
                int3 param_13 = node;
                int3 param_14 = base_bc;
                spvUnsafeArray<int, 8> param_15 = bs;
                int idx_1 = cell_slot(param_13, param_14, param_15);
                if (idx_1 < 0)
                {
                    continue;
                }
                float w_1 = (wx[i_1] * wy[j_1]) * wz[k_1];
                float3 dpos = ((*spvDescriptorSet0.m_110).origin_dx.xyz + (float3(node) * (*spvDescriptorSet0.m_110).origin_dx.w)) - x;
                float3 contrib = (((v * (*spvDescriptorSet0.m_110).fluid.w) + (affine * dpos)) * w_1) / float3(fast::max((*spvDescriptorSet0.m_110).fluid.w, 9.9999999600419720025001879548654e-13));
                int _809 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_589).grid_i[(idx_1 * 4) + 1], int(contrib.x * 8388608.0), memory_order_relaxed);
                int _818 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_589).grid_i[(idx_1 * 4) + 2], int(contrib.y * 8388608.0), memory_order_relaxed);
                int _827 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_589).grid_i[(idx_1 * 4) + 3], int(contrib.z * 8388608.0), memory_order_relaxed);
            }
        }
    }
}

