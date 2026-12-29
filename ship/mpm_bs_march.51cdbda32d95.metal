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

struct MeshCount
{
    uint tri_count;
    uint tri_budget;
};

struct MeshVerts
{
    float4 mverts[1];
};

struct MeshNorms
{
    float4 mnorms[1];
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

struct SDFVoxels
{
    float sdf_voxels[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_132 [[id(0)]];
    device Particles* __restrict m_1258 [[id(1)]];
    device GridAcc* __restrict m_1262 [[id(2)]];
    device GridVel* __restrict m_1266 [[id(3)]];
    device Colliders* __restrict m_1271 [[id(4)]];
    device ColliderImp* __restrict m_1275 [[id(5)]];
    device MMData* __restrict m_1279 [[id(6)]];
    device SurfaceField* __restrict m_347 [[id(7)]];
    device Blocks* __restrict m_154 [[id(8)]];
    device SDFVoxels* __restrict m_1283 [[id(9)]];
};

struct spvDescriptorSetBuffer1
{
    device MeshVerts* __restrict m_455 [[id(0)]];
    device MeshNorms* __restrict m_484 [[id(1)]];
    device MeshCount* __restrict m_439 [[id(2)]];
};

constant spvUnsafeArray<int3, 8> _719 = spvUnsafeArray<int3, 8>({ int3(0), int3(1, 0, 0), int3(1, 1, 0), int3(0, 1, 0), int3(0, 0, 1), int3(1, 0, 1), int3(1), int3(0, 1, 1) });
constant spvUnsafeArray<int, 24> _799 = spvUnsafeArray<int, 24>({ 0, 1, 2, 6, 0, 2, 3, 6, 0, 3, 7, 6, 0, 7, 4, 6, 0, 4, 5, 6, 0, 5, 1, 6 });
constant spvUnsafeArray<int, 6> _870 = spvUnsafeArray<int, 6>({ 0, 0, 0, 1, 1, 2 });
constant spvUnsafeArray<int, 6> _877 = spvUnsafeArray<int, 6>({ 1, 2, 3, 2, 3, 3 });
constant spvUnsafeArray<int, 12> _994 = spvUnsafeArray<int, 12>({ 0, 1, 2, 0, 3, 4, 1, 3, 5, 2, 4, 5 });

static inline __attribute__((always_inline))
int3 unpack_block(thread const uint& k)
{
    return int3(int(k & 1023u), int((k >> uint(10)) & 1023u), int((k >> uint(20)) & 1023u)) - int3(512);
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
int block_lookup(thread const int3& bc, constant Params& _132, device Blocks& __restrict _154)
{
    int3 param = bc;
    uint key = pack_block(param);
    uint param_1 = key;
    uint _127 = hash_u32(param_1);
    uint h = _127 & (uint(_132.blockp.x) - 1u);
    for (uint t = 0u; t < 48u; t++)
    {
        uint k = _154.blocks[(16u + uint(_132.blockp.y)) + h];
        if (k == key)
        {
            uint v = _154.blocks[((16u + uint(_132.blockp.y)) + uint(_132.blockp.x)) + h];
            for (int g = 0; (v == 4294967295u) && (g < 1024); g++)
            {
                v = _154.blocks[((16u + uint(_132.blockp.y)) + uint(_132.blockp.x)) + h];
            }
            return int(v);
        }
        if (k == 4294967295u)
        {
            return -1;
        }
        h = (h + 1u) & (uint(_132.blockp.x) - 1u);
    }
    return -1;
}

static inline __attribute__((always_inline))
float dsample(thread const int3& c, constant Params& _132, device Blocks& __restrict _154, device SurfaceField& __restrict _347)
{
    int3 param = c >> int3(2);
    int slot = block_lookup(param, _132, _154);
    if (slot < 0)
    {
        return 0.0;
    }
    int3 lc = c & int3(3);
    return float(_347.surf_i[((slot * 64) + (((lc.z * 4) + lc.y) * 4)) + lc.x]) / 256.0;
}

static inline __attribute__((always_inline))
float sh_at(thread const int3& n, threadgroup spvUnsafeArray<float, 343>& sh_density)
{
    int3 i = n + int3(1);
    return sh_density[(((i.z * 7) + i.y) * 7) + i.x];
}

static inline __attribute__((always_inline))
float3 smooth_normal(thread const float3& fx, thread const spvUnsafeArray<float3, 8>& cg)
{
    float3 g = mix(mix(mix(cg[0], cg[1], float3(fx.x)), mix(cg[3], cg[2], float3(fx.x)), float3(fx.y)), mix(mix(cg[4], cg[5], float3(fx.x)), mix(cg[7], cg[6], float3(fx.x)), float3(fx.y)), float3(fx.z));
    float len = length(g);
    float3 _314;
    if (len > 9.9999999747524270787835121154785e-07)
    {
        _314 = (-g) / float3(len);
    }
    else
    {
        _314 = float3(0.0, 1.0, 0.0);
    }
    return _314;
}

static inline __attribute__((always_inline))
void write_tri(thread const float3& p0, thread float3& p1, thread float3& p2, thread const float3& f0, thread float3& f1, thread float3& f2, thread const spvUnsafeArray<float3, 8>& cg, constant Params& _132, device MeshCount& __restrict _439, device MeshVerts& __restrict _455, device MeshNorms& __restrict _484)
{
    float mx = _132.origin_dx.w * 3.0;
    bool _380 = distance(p0, p1) > mx;
    bool _389;
    if (!_380)
    {
        _389 = distance(p1, p2) > mx;
    }
    else
    {
        _389 = _380;
    }
    bool _398;
    if (!_389)
    {
        _398 = distance(p2, p0) > mx;
    }
    else
    {
        _398 = _389;
    }
    if (_398)
    {
        return;
    }
    float3 fn = cross(p1 - p0, p2 - p0);
    float3 param = ((f0 + f1) + f2) * 0.3333333432674407958984375;
    spvUnsafeArray<float3, 8> param_1 = cg;
    float3 outn = smooth_normal(param, param_1);
    if (dot(fn, outn) > 0.0)
    {
        float3 tp = p1;
        p1 = p2;
        p2 = tp;
        float3 tf = f1;
        f1 = f2;
        f2 = tf;
    }
    uint _441 = atomic_fetch_add_explicit((device atomic_uint*)&_439.tri_count, 1u, memory_order_relaxed);
    uint slot = _441;
    if (slot >= _439.tri_budget)
    {
        return;
    }
    uint o = slot * 3u;
    _455.mverts[o + 0u] = float4(p0, 0.0);
    _455.mverts[o + 1u] = float4(p1, 0.0);
    _455.mverts[o + 2u] = float4(p2, 0.0);
    float3 param_2 = f0;
    spvUnsafeArray<float3, 8> param_3 = cg;
    _484.mnorms[o + 0u] = float4(smooth_normal(param_2, param_3), 0.0);
    float3 param_4 = f1;
    spvUnsafeArray<float3, 8> param_5 = cg;
    _484.mnorms[o + 1u] = float4(smooth_normal(param_4, param_5), 0.0);
    float3 param_6 = f2;
    spvUnsafeArray<float3, 8> param_7 = cg;
    _484.mnorms[o + 2u] = float4(smooth_normal(param_6, param_7), 0.0);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<float, 343> sh_density;
    threadgroup spvUnsafeArray<float, 729> sh_raw;
    uint bslot = gl_WorkGroupID.x;
    if (bslot >= (*spvDescriptorSet0.m_154).blocks[0])
    {
        return;
    }
    uint lin = gl_LocalInvocationID.x;
    uint param = (*spvDescriptorSet0.m_154).blocks[16u + bslot];
    int3 bc = unpack_block(param);
    int3 lc = int3(int(lin) & 3, (int(lin) >> 2) & 3, int(lin) >> 4);
    int3 cell = (bc * int3(4)) + lc;
    int _565 = int(lin);
    for (int i = _565; i < 729; i += 64)
    {
        int3 n = int3(spvSMod(i, 9), spvSMod(i / 9, 9), i / 81) - int3(2);
        int3 param_1 = (bc * int3(4)) + n;
        sh_raw[i] = dsample(param_1, (*spvDescriptorSet0.m_132), (*spvDescriptorSet0.m_154), (*spvDescriptorSet0.m_347));
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    int _605 = int(lin);
    for (int i_1 = _605; i_1 < 343; i_1 += 64)
    {
        int3 n_1 = int3(spvSMod(i_1, 7), spvSMod(i_1 / 7, 7), i_1 / 49) + int3(1);
        float sum = 0.0;
        for (int dz = -1; dz <= 1; dz++)
        {
            for (int dy = -1; dy <= 1; dy++)
            {
                for (int dx = -1; dx <= 1; dx++)
                {
                    int3 m = n_1 + int3(dx, dy, dz);
                    float w = float(((2 - abs(dx)) * (2 - abs(dy))) * (2 - abs(dz)));
                    sum += (w * sh_raw[(((m.z * 9) + m.y) * 9) + m.x]);
                }
            }
        }
        sh_density[i_1] = sum * 0.015625;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    spvUnsafeArray<float, 8> cv;
    spvUnsafeArray<float3, 8> cp;
    spvUnsafeArray<float3, 8> cg;
    for (int k = 0; k < 8; k++)
    {
        int3 n_2 = lc + _719[k];
        int3 param_2 = n_2;
        cv[k] = sh_at(param_2, sh_density);
        cp[k] = (*spvDescriptorSet0.m_132).origin_dx.xyz + (float3(cell + _719[k]) * (*spvDescriptorSet0.m_132).origin_dx.w);
        int3 param_3 = n_2 + int3(1, 0, 0);
        int3 param_4 = n_2 - int3(1, 0, 0);
        int3 param_5 = n_2 + int3(0, 1, 0);
        int3 param_6 = n_2 - int3(0, 1, 0);
        int3 param_7 = n_2 + int3(0, 0, 1);
        int3 param_8 = n_2 - int3(0, 0, 1);
        cg[k] = float3(sh_at(param_3, sh_density) - sh_at(param_4, sh_density), sh_at(param_5, sh_density) - sh_at(param_6, sh_density), sh_at(param_7, sh_density) - sh_at(param_8, sh_density));
    }
    spvUnsafeArray<float3, 6> ev;
    spvUnsafeArray<float3, 6> ef;
    for (int t = 0; t < 6; t++)
    {
        spvUnsafeArray<int, 4> _825 = spvUnsafeArray<int, 4>({ _799[(t * 4) + 0], _799[(t * 4) + 1], _799[(t * 4) + 2], _799[(t * 4) + 3] });
        spvUnsafeArray<int, 4> lcn = _825;
        int mask = 0;
        for (int k_1 = 0; k_1 < 4; k_1++)
        {
            if (cv[lcn[k_1]] >= (*spvDescriptorSet0.m_132).extra.z)
            {
                mask |= (1 << k_1);
            }
        }
        if ((mask == 0) || (mask == 15))
        {
            continue;
        }
        for (int e = 0; e < 6; e++)
        {
            int i_2 = _870[e];
            int j = _877[e];
            if (((mask >> i_2) & 1) != ((mask >> j) & 1))
            {
                float vi = cv[lcn[i_2]];
                float vj = cv[lcn[j]];
                float tt = fast::clamp(((*spvDescriptorSet0.m_132).extra.z - vi) / ((vj - vi) + 9.9999999392252902907785028219223e-09), 0.0, 1.0);
                ev[e] = mix(cp[lcn[i_2]], cp[lcn[j]], float3(tt));
                ef[e] = mix(float3(_719[lcn[i_2]]), float3(_719[lcn[j]]), float3(tt));
            }
        }
        int inside = popcount(mask);
        if ((inside == 1) || (inside == 3))
        {
            int lone = 0;
            for (int k_2 = 0; k_2 < 4; k_2++)
            {
                bool bit = ((mask >> k_2) & 1) != 0;
                if ((inside == 1) == bit)
                {
                    lone = k_2;
                }
            }
            float3 param_9 = ev[_994[(lone * 3) + 0]];
            float3 param_10 = ev[_994[(lone * 3) + 1]];
            float3 param_11 = ev[_994[(lone * 3) + 2]];
            float3 param_12 = ef[_994[(lone * 3) + 0]];
            float3 param_13 = ef[_994[(lone * 3) + 1]];
            float3 param_14 = ef[_994[(lone * 3) + 2]];
            spvUnsafeArray<float3, 8> param_15 = cg;
            write_tri(param_9, param_10, param_11, param_12, param_13, param_14, param_15, (*spvDescriptorSet0.m_132), (*spvDescriptorSet1.m_439), (*spvDescriptorSet1.m_455), (*spvDescriptorSet1.m_484));
        }
        else
        {
            int in0 = -1;
            int in1 = -1;
            int out0 = -1;
            int out1 = -1;
            for (int k_3 = 0; k_3 < 4; k_3++)
            {
                if (((mask >> k_3) & 1) != 0)
                {
                    if (in0 < 0)
                    {
                        in0 = k_3;
                    }
                    else
                    {
                        in1 = k_3;
                    }
                }
                else
                {
                    if (out0 < 0)
                    {
                        out0 = k_3;
                    }
                    else
                    {
                        out1 = k_3;
                    }
                }
            }
            int e_ac = -1;
            int e_ad = -1;
            int e_bc = -1;
            int e_bd = -1;
            for (int e_1 = 0; e_1 < 6; e_1++)
            {
                int a = _870[e_1];
                int b = _877[e_1];
                bool _1118 = (a == in0) && (b == out0);
                bool _1129;
                if (!_1118)
                {
                    _1129 = (a == out0) && (b == in0);
                }
                else
                {
                    _1129 = _1118;
                }
                if (_1129)
                {
                    e_ac = e_1;
                }
                bool _1139 = (a == in0) && (b == out1);
                bool _1150;
                if (!_1139)
                {
                    _1150 = (a == out1) && (b == in0);
                }
                else
                {
                    _1150 = _1139;
                }
                if (_1150)
                {
                    e_ad = e_1;
                }
                bool _1160 = (a == in1) && (b == out0);
                bool _1171;
                if (!_1160)
                {
                    _1171 = (a == out0) && (b == in1);
                }
                else
                {
                    _1171 = _1160;
                }
                if (_1171)
                {
                    e_bc = e_1;
                }
                bool _1181 = (a == in1) && (b == out1);
                bool _1192;
                if (!_1181)
                {
                    _1192 = (a == out1) && (b == in1);
                }
                else
                {
                    _1192 = _1181;
                }
                if (_1192)
                {
                    e_bd = e_1;
                }
            }
            float3 param_16 = ev[e_ac];
            float3 param_17 = ev[e_ad];
            float3 param_18 = ev[e_bd];
            float3 param_19 = ef[e_ac];
            float3 param_20 = ef[e_ad];
            float3 param_21 = ef[e_bd];
            spvUnsafeArray<float3, 8> param_22 = cg;
            write_tri(param_16, param_17, param_18, param_19, param_20, param_21, param_22, (*spvDescriptorSet0.m_132), (*spvDescriptorSet1.m_439), (*spvDescriptorSet1.m_455), (*spvDescriptorSet1.m_484));
            float3 param_23 = ev[e_ac];
            float3 param_24 = ev[e_bd];
            float3 param_25 = ev[e_bc];
            float3 param_26 = ef[e_ac];
            float3 param_27 = ef[e_bd];
            float3 param_28 = ef[e_bc];
            spvUnsafeArray<float3, 8> param_29 = cg;
            write_tri(param_23, param_24, param_25, param_26, param_27, param_28, param_29, (*spvDescriptorSet0.m_132), (*spvDescriptorSet1.m_439), (*spvDescriptorSet1.m_455), (*spvDescriptorSet1.m_484));
        }
    }
}

