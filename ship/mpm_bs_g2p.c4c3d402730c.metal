#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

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
    constant Params* m_137 [[id(0)]];
    device Particles* __restrict m_89 [[id(1)]];
    device GridAcc* __restrict m_1318 [[id(2)]];
    device GridVel* __restrict m_1074 [[id(3)]];
    device Colliders* __restrict m_482 [[id(4)]];
    device ColliderImp* __restrict m_1322 [[id(5)]];
    device MMData* __restrict m_1326 [[id(6)]];
    device SurfaceField* __restrict m_1330 [[id(7)]];
    device Blocks* __restrict m_229 [[id(8)]];
    device SDFVoxels* __restrict m_455 [[id(9)]];
};

constant spvUnsafeArray<bool, 8> _315 = spvUnsafeArray<bool, 8>({ false, false, false, false, false, false, false, false });

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _89)
{
    return ((device float*)&_89.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _137)
{
    float3 gp = (x - _137.origin_dx.xyz) / float3(_137.origin_dx.w);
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
int block_lookup(thread const int3& bc, constant Params& _137, device Blocks& __restrict _229)
{
    int3 param = bc;
    uint key = pack_block(param);
    uint param_1 = key;
    uint _209 = hash_u32(param_1);
    uint h = _209 & (uint(_137.blockp.x) - 1u);
    for (uint t = 0u; t < 48u; t++)
    {
        uint k = _229.blocks[(16u + uint(_137.blockp.y)) + h];
        if (k == key)
        {
            uint v = _229.blocks[((16u + uint(_137.blockp.y)) + uint(_137.blockp.x)) + h];
            for (int g = 0; (v == 4294967295u) && (g < 1024); g++)
            {
                v = _229.blocks[((16u + uint(_137.blockp.y)) + uint(_137.blockp.x)) + h];
            }
            return int(v);
        }
        if (k == 4294967295u)
        {
            return -1;
        }
        h = (h + 1u) & (uint(_137.blockp.x) - 1u);
    }
    return -1;
}

static inline __attribute__((always_inline))
void resolve_blocks(thread const int3& base_bc, thread const int3& top_bc, thread spvUnsafeArray<int, 8>& bs, constant Params& _137, device Blocks& __restrict _229)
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
                    cache[key] = block_lookup(param, _137, _229);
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

static inline __attribute__((always_inline))
float3 _qrot(thread const float4& q, thread const float3& v)
{
    return v + (cross(q.xyz, cross(q.xyz, v) + (v * q.w)) * 2.0);
}

static inline __attribute__((always_inline))
float sdf_voxel(thread const uint& first, thread const int3& size, thread const int3& c, device SDFVoxels& __restrict _455)
{
    return _455.sdf_voxels[first + uint(c.x + (size.x * (c.y + (size.y * c.z))))];
}

static inline __attribute__((always_inline))
float collider_baked(thread const int& i, thread const float3& p, constant Params& _137, device SDFVoxels& __restrict _455, device Colliders& __restrict _482)
{
    float3 half_size = _482.colliders[i].c1.xyz;
    float beyond = length(fast::max(abs(p) - half_size, float3(0.0)));
    if (beyond > _137.origin_dx.w)
    {
        return beyond;
    }
    uint head = uint(((device float*)&_482.colliders[i].c2)[3u] + 0.5);
    int3 size = int3(int(_455.sdf_voxels[head]), int(_455.sdf_voxels[head + 1u]), int(_455.sdf_voxels[head + 2u]));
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
    float s = mix(mix(mix(sdf_voxel(param, param_1, param_2, _455), sdf_voxel(param_3, param_4, param_5, _455), f.x), mix(sdf_voxel(param_6, param_7, param_8, _455), sdf_voxel(param_9, param_10, param_11, _455), f.x), f.y), mix(mix(sdf_voxel(param_12, param_13, param_14, _455), sdf_voxel(param_15, param_16, param_17, _455), f.x), mix(sdf_voxel(param_18, param_19, param_20, _455), sdf_voxel(param_21, param_22, param_23, _455), f.x), f.y), f.z);
    return (s * ((device float*)&_482.colliders[i].c1)[3u]) + beyond;
}

static inline __attribute__((always_inline))
float collider_sdf(thread const int& i, thread const float3& wp, constant Params& _137, device SDFVoxels& __restrict _455, device Colliders& __restrict _482)
{
    int type = int(((device float*)&_482.colliders[i].c0)[3u]);
    float3 ctr = _482.colliders[i].c0.xyz;
    if (type == 2)
    {
        return dot(wp - ctr, fast::normalize(_482.colliders[i].c1.xyz));
    }
    float4 q = _482.colliders[i].c3;
    float4 param = float4(-q.xyz, q.w);
    float3 param_1 = wp - ctr;
    float3 p = _qrot(param, param_1);
    if (type == 4)
    {
        int param_2 = i;
        float3 param_3 = p;
        return collider_baked(param_2, param_3, _137, _455, _482);
    }
    if (type == 5)
    {
        float2 d = float2(length(p.xz) - ((device float*)&_482.colliders[i].c1)[0u], abs(p.y) - ((device float*)&_482.colliders[i].c1)[1u]);
        return length(fast::max(d, float2(0.0))) + fast::min(fast::max(d.x, d.y), 0.0);
    }
    if (type == 1)
    {
        float3 d_1 = abs(p) - _482.colliders[i].c1.xyz;
        return length(fast::max(d_1, float3(0.0))) + fast::min(fast::max(d_1.x, fast::max(d_1.y, d_1.z)), 0.0);
    }
    if (type == 3)
    {
        p.y -= fast::clamp(p.y, -((device float*)&_482.colliders[i].c1)[1u], ((device float*)&_482.colliders[i].c1)[1u]);
        return length(p) - ((device float*)&_482.colliders[i].c1)[0u];
    }
    return length(p) - ((device float*)&_482.colliders[i].c1)[0u];
}

static inline __attribute__((always_inline))
float3 collider_normal(thread const int& i, thread const float3& wp, constant Params& _137, device SDFVoxels& __restrict _455, device Colliders& __restrict _482)
{
    float e = _137.origin_dx.w * 0.25;
    float2 k = float2(1.0, -1.0);
    int param = i;
    float3 param_1 = wp + (k.xyy * e);
    int param_2 = i;
    float3 param_3 = wp + (k.yyx * e);
    int param_4 = i;
    float3 param_5 = wp + (k.yxy * e);
    int param_6 = i;
    float3 param_7 = wp + (k.xxx * e);
    float3 n = (((k.xyy * collider_sdf(param, param_1, _137, _455, _482)) + (k.yyx * collider_sdf(param_2, param_3, _137, _455, _482))) + (k.yxy * collider_sdf(param_4, param_5, _137, _455, _482))) + (k.xxx * collider_sdf(param_6, param_7, _137, _455, _482));
    float len = length(n);
    float3 _924;
    if (len > 9.9999999747524270787835121154785e-07)
    {
        _924 = n / float3(len);
    }
    else
    {
        _924 = float3(0.0, 1.0, 0.0);
    }
    return _924;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_137).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_89)))
    {
        return;
    }
    Particle_1 _964;
    _964.x_d = (*spvDescriptorSet0.m_89).particles[id].x_d;
    _964.v = (*spvDescriptorSet0.m_89).particles[id].v;
    _964.c0 = (*spvDescriptorSet0.m_89).particles[id].c0;
    _964.c1 = (*spvDescriptorSet0.m_89).particles[id].c1;
    _964.c2 = (*spvDescriptorSet0.m_89).particles[id].c2;
    _964.f0 = (*spvDescriptorSet0.m_89).particles[id].f0;
    _964.f1 = (*spvDescriptorSet0.m_89).particles[id].f1;
    _964.f2 = (*spvDescriptorSet0.m_89).particles[id].f2;
    Particle_1 p = _964;
    float3 x = p.x_d.xyz;
    float3 param_1 = x;
    int3 param_2;
    float3 param_3;
    grid_local(param_1, param_2, param_3, (*spvDescriptorSet0.m_137));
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
    resolve_blocks(param_7, param_8, param_9, (*spvDescriptorSet0.m_137), (*spvDescriptorSet0.m_229));
    spvUnsafeArray<int, 8> bs = param_9;
    float3 new_v = float3(0.0);
    float3x3 new_C = float3x3(float3(0.0), float3(0.0), float3(0.0));
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
        {
            for (int k = 0; k < 3; k++)
            {
                int3 node = base + int3(i, j, k);
                int3 param_10 = node;
                int3 param_11 = base_bc;
                spvUnsafeArray<int, 8> param_12 = bs;
                int idx = cell_slot(param_10, param_11, param_12);
                if (idx < 0)
                {
                    continue;
                }
                float w = (wx[i] * wy[j]) * wz[k];
                float3 gv = (*spvDescriptorSet0.m_1074).grid_v[idx].xyz;
                float3 dpos = ((*spvDescriptorSet0.m_137).origin_dx.xyz + (float3(node) * (*spvDescriptorSet0.m_137).origin_dx.w)) - x;
                new_v += (gv * w);
                float3x3 _1108 = float3x3(gv * dpos.x, gv * dpos.y, gv * dpos.z) * ((4.0 / ((*spvDescriptorSet0.m_137).origin_dx.w * (*spvDescriptorSet0.m_137).origin_dx.w)) * w);
                new_C = float3x3(new_C[0] + _1108[0], new_C[1] + _1108[1], new_C[2] + _1108[2]);
            }
        }
    }
    new_v *= exp((-1.2000000476837158203125) * (*spvDescriptorSet0.m_137).gravity_dt.w);
    float sp = length(new_v);
    if (sp > 25.0)
    {
        new_v *= (25.0 / sp);
    }
    x += (new_v * (*spvDescriptorSet0.m_137).gravity_dt.w);
    for (int ci = 0; ci < int((*spvDescriptorSet0.m_137).extra.x); ci++)
    {
        int param_13 = ci;
        float3 param_14 = x;
        float sd = collider_sdf(param_13, param_14, (*spvDescriptorSet0.m_137), (*spvDescriptorSet0.m_455), (*spvDescriptorSet0.m_482));
        if (sd < 0.0)
        {
            int param_15 = ci;
            float3 param_16 = x;
            float3 nh = collider_normal(param_15, param_16, (*spvDescriptorSet0.m_137), (*spvDescriptorSet0.m_455), (*spvDescriptorSet0.m_482));
            x += (nh * ((-sd) + 9.9999997473787516355514526367188e-05));
            float vn = dot(new_v - (*spvDescriptorSet0.m_482).colliders[ci].c2.xyz, nh);
            if (vn < 0.0)
            {
                new_v -= (nh * vn);
            }
        }
    }
    float floor_y = (*spvDescriptorSet0.m_137).origin_dx.y + ((*spvDescriptorSet0.m_137).origin_dx.w * 1.5);
    if (x.y < floor_y)
    {
        x.y = floor_y;
        new_v.y *= (-0.20000000298023223876953125);
    }
    float3 far = float3(1950.0) * (*spvDescriptorSet0.m_137).origin_dx.w;
    bool _1237 = !all(x == x);
    bool _1250;
    if (!_1237)
    {
        _1250 = any(abs(x - (*spvDescriptorSet0.m_137).origin_dx.xyz) > far);
    }
    else
    {
        _1250 = _1237;
    }
    if (_1250)
    {
        x = fast::clamp(x, (*spvDescriptorSet0.m_137).origin_dx.xyz - far, (*spvDescriptorSet0.m_137).origin_dx.xyz + far);
        if (!all(x == x))
        {
            x = (*spvDescriptorSet0.m_137).origin_dx.xyz;
        }
        new_v = float3(0.0);
    }
    (*spvDescriptorSet0.m_89).particles[id].x_d = float4(x, p.x_d.w);
    (*spvDescriptorSet0.m_89).particles[id].v = float4(new_v, 0.0);
    (*spvDescriptorSet0.m_89).particles[id].c0 = float4(new_C[0], 0.0);
    (*spvDescriptorSet0.m_89).particles[id].c1 = float4(new_C[1], 0.0);
    (*spvDescriptorSet0.m_89).particles[id].c2 = float4(new_C[2], 0.0);
}

