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
    constant Params* m_43 [[id(0)]];
    device Particles* __restrict m_888 [[id(1)]];
    device GridAcc* __restrict m_892 [[id(2)]];
    device GridVel* __restrict m_896 [[id(3)]];
    device Colliders* __restrict m_901 [[id(4)]];
    device ColliderImp* __restrict m_905 [[id(5)]];
    device MMData* __restrict m_909 [[id(6)]];
    device SurfaceField* __restrict m_76 [[id(7)]];
    device SDFVoxels* __restrict m_913 [[id(8)]];
};

struct spvDescriptorSetBuffer1
{
    device MeshVerts* __restrict m_329 [[id(0)]];
    device MeshNorms* __restrict m_358 [[id(1)]];
    device MeshCount* __restrict m_312 [[id(2)]];
};

constant spvUnsafeArray<int3, 8> _454 = spvUnsafeArray<int3, 8>({ int3(0), int3(1, 0, 0), int3(1, 1, 0), int3(0, 1, 0), int3(0, 0, 1), int3(1, 0, 1), int3(1), int3(0, 1, 1) });
constant spvUnsafeArray<int, 24> _504 = spvUnsafeArray<int, 24>({ 0, 1, 2, 6, 0, 2, 3, 6, 0, 3, 7, 6, 0, 7, 4, 6, 0, 4, 5, 6, 0, 5, 1, 6 });
constant spvUnsafeArray<int, 6> _576 = spvUnsafeArray<int, 6>({ 0, 0, 0, 1, 1, 2 });
constant spvUnsafeArray<int, 6> _583 = spvUnsafeArray<int, 6>({ 1, 2, 3, 2, 3, 3 });
constant spvUnsafeArray<int, 12> _680 = spvUnsafeArray<int, 12>({ 0, 1, 2, 0, 3, 4, 1, 3, 5, 2, 4, 5 });

static inline __attribute__((always_inline))
int node_index(thread const int3& c, constant Params& _43)
{
    return (((c.z * _43.res_count.y) + c.y) * _43.res_count.x) + c.x;
}

static inline __attribute__((always_inline))
float dsample(thread int3& c, constant Params& _43, device SurfaceField& __restrict _76)
{
    c = clamp(c, int3(0), _43.res_count.xyz - int3(1));
    int3 param = c;
    return float(_76.surf_i[node_index(param, _43)]) / 256.0;
}

static inline __attribute__((always_inline))
float dsample_w(thread const float3& wp, constant Params& _43, device SurfaceField& __restrict _76)
{
    float3 g = (wp - _43.origin_dx.xyz) / float3(_43.origin_dx.w);
    int3 b = int3(floor(g));
    float3 f = g - float3(b);
    int3 param = b + int3(0);
    float _115 = dsample(param, _43, _76);
    int3 param_1 = b + int3(1, 0, 0);
    float _120 = dsample(param_1, _43, _76);
    float c00 = mix(_115, _120, f.x);
    int3 param_2 = b + int3(0, 1, 0);
    float _129 = dsample(param_2, _43, _76);
    int3 param_3 = b + int3(1, 1, 0);
    float _134 = dsample(param_3, _43, _76);
    float c10 = mix(_129, _134, f.x);
    int3 param_4 = b + int3(0, 0, 1);
    float _143 = dsample(param_4, _43, _76);
    int3 param_5 = b + int3(1, 0, 1);
    float _148 = dsample(param_5, _43, _76);
    float c01 = mix(_143, _148, f.x);
    int3 param_6 = b + int3(0, 1, 1);
    float _157 = dsample(param_6, _43, _76);
    int3 param_7 = b + int3(1);
    float _162 = dsample(param_7, _43, _76);
    float c11 = mix(_157, _162, f.x);
    return mix(mix(c00, c10, f.y), mix(c01, c11, f.y), f.z);
}

static inline __attribute__((always_inline))
float3 dnormal(thread const float3& wp, constant Params& _43, device SurfaceField& __restrict _76)
{
    float e = _43.origin_dx.w * 0.5;
    float3 param = wp + float3(e, 0.0, 0.0);
    float3 param_1 = wp - float3(e, 0.0, 0.0);
    float3 param_2 = wp + float3(0.0, e, 0.0);
    float3 param_3 = wp - float3(0.0, e, 0.0);
    float3 param_4 = wp + float3(0.0, 0.0, e);
    float3 param_5 = wp - float3(0.0, 0.0, e);
    float3 n = float3(dsample_w(param, _43, _76) - dsample_w(param_1, _43, _76), dsample_w(param_2, _43, _76) - dsample_w(param_3, _43, _76), dsample_w(param_4, _43, _76) - dsample_w(param_5, _43, _76));
    float len = length(n);
    float3 _235;
    if (len > 9.9999999747524270787835121154785e-07)
    {
        _235 = (-n) / float3(len);
    }
    else
    {
        _235 = float3(0.0, 1.0, 0.0);
    }
    return _235;
}

static inline __attribute__((always_inline))
void write_tri(thread const float3& p0, thread float3& p1, thread float3& p2, constant Params& _43, device SurfaceField& __restrict _76, device MeshCount& __restrict _312, device MeshVerts& __restrict _329, device MeshNorms& __restrict _358)
{
    float mx = _43.origin_dx.w * 3.0;
    bool _258 = distance(p0, p1) > mx;
    bool _267;
    if (!_258)
    {
        _267 = distance(p1, p2) > mx;
    }
    else
    {
        _267 = _258;
    }
    bool _276;
    if (!_267)
    {
        _276 = distance(p2, p0) > mx;
    }
    else
    {
        _276 = _267;
    }
    if (_276)
    {
        return;
    }
    float3 fn = cross(p1 - p0, p2 - p0);
    float3 param = ((p0 + p1) + p2) * 0.3333333432674407958984375;
    float3 outn = dnormal(param, _43, _76);
    if (dot(fn, outn) > 0.0)
    {
        float3 t = p1;
        p1 = p2;
        p2 = t;
    }
    uint _315 = atomic_fetch_add_explicit((device atomic_uint*)&_312.tri_count, 1u, memory_order_relaxed);
    uint slot = _315;
    if (slot >= _312.tri_budget)
    {
        return;
    }
    uint o = slot * 3u;
    _329.mverts[o + 0u] = float4(p0, 0.0);
    _329.mverts[o + 1u] = float4(p1, 0.0);
    _329.mverts[o + 2u] = float4(p2, 0.0);
    float3 param_1 = p0;
    _358.mnorms[o + 0u] = float4(dnormal(param_1, _43, _76), 0.0);
    float3 param_2 = p1;
    _358.mnorms[o + 1u] = float4(dnormal(param_2, _43, _76), 0.0);
    float3 param_3 = p2;
    _358.mnorms[o + 2u] = float4(dnormal(param_3, _43, _76), 0.0);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    int3 d1 = (*spvDescriptorSet0.m_43).res_count.xyz - int3(1);
    uint cells = uint((d1.x * d1.y) * d1.z);
    if (id >= cells)
    {
        return;
    }
    int3 cell = int3(spvSMod(int(id), d1.x), spvSMod(int(id) / d1.x, d1.y), int(id) / (d1.x * d1.y));
    spvUnsafeArray<float, 8> cv;
    spvUnsafeArray<float3, 8> cp;
    for (int k = 0; k < 8; k++)
    {
        int3 cc = cell + _454[k];
        int3 param = cc;
        float _467 = dsample(param, (*spvDescriptorSet0.m_43), (*spvDescriptorSet0.m_76));
        cv[k] = _467;
        cp[k] = (*spvDescriptorSet0.m_43).origin_dx.xyz + (float3(cc) * (*spvDescriptorSet0.m_43).origin_dx.w);
    }
    spvUnsafeArray<float3, 6> ev;
    for (int t = 0; t < 6; t++)
    {
        spvUnsafeArray<int, 4> _530 = spvUnsafeArray<int, 4>({ _504[(t * 4) + 0], _504[(t * 4) + 1], _504[(t * 4) + 2], _504[(t * 4) + 3] });
        spvUnsafeArray<int, 4> lc = _530;
        int mask = 0;
        for (int k_1 = 0; k_1 < 4; k_1++)
        {
            if (cv[lc[k_1]] >= (*spvDescriptorSet0.m_43).extra.z)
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
            int i = _576[e];
            int j = _583[e];
            if (((mask >> i) & 1) != ((mask >> j) & 1))
            {
                float vi = cv[lc[i]];
                float vj = cv[lc[j]];
                float tt = fast::clamp(((*spvDescriptorSet0.m_43).extra.z - vi) / ((vj - vi) + 9.9999999392252902907785028219223e-09), 0.0, 1.0);
                ev[e] = mix(cp[lc[i]], cp[lc[j]], float3(tt));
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
            float3 param_1 = ev[_680[(lone * 3) + 0]];
            float3 param_2 = ev[_680[(lone * 3) + 1]];
            float3 param_3 = ev[_680[(lone * 3) + 2]];
            write_tri(param_1, param_2, param_3, (*spvDescriptorSet0.m_43), (*spvDescriptorSet0.m_76), (*spvDescriptorSet1.m_312), (*spvDescriptorSet1.m_329), (*spvDescriptorSet1.m_358));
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
                int a = _576[e_1];
                int b = _583[e_1];
                bool _776 = (a == in0) && (b == out0);
                bool _787;
                if (!_776)
                {
                    _787 = (a == out0) && (b == in0);
                }
                else
                {
                    _787 = _776;
                }
                if (_787)
                {
                    e_ac = e_1;
                }
                bool _797 = (a == in0) && (b == out1);
                bool _808;
                if (!_797)
                {
                    _808 = (a == out1) && (b == in0);
                }
                else
                {
                    _808 = _797;
                }
                if (_808)
                {
                    e_ad = e_1;
                }
                bool _818 = (a == in1) && (b == out0);
                bool _829;
                if (!_818)
                {
                    _829 = (a == out0) && (b == in1);
                }
                else
                {
                    _829 = _818;
                }
                if (_829)
                {
                    e_bc = e_1;
                }
                bool _839 = (a == in1) && (b == out1);
                bool _850;
                if (!_839)
                {
                    _850 = (a == out1) && (b == in1);
                }
                else
                {
                    _850 = _839;
                }
                if (_850)
                {
                    e_bd = e_1;
                }
            }
            float3 param_4 = ev[e_ac];
            float3 param_5 = ev[e_ad];
            float3 param_6 = ev[e_bd];
            write_tri(param_4, param_5, param_6, (*spvDescriptorSet0.m_43), (*spvDescriptorSet0.m_76), (*spvDescriptorSet1.m_312), (*spvDescriptorSet1.m_329), (*spvDescriptorSet1.m_358));
            float3 param_7 = ev[e_ac];
            float3 param_8 = ev[e_bd];
            float3 param_9 = ev[e_bc];
            write_tri(param_7, param_8, param_9, (*spvDescriptorSet0.m_43), (*spvDescriptorSet0.m_76), (*spvDescriptorSet1.m_312), (*spvDescriptorSet1.m_329), (*spvDescriptorSet1.m_358));
        }
    }
}

