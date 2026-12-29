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

struct Garment
{
    uint4 garment[1];
};

struct Params
{
    int4 counts;
    int4 counts2;
    float4 _step;
    float4 gravity;
    float4 limits;
    float4 out_x;
    float4 out_y;
    float4 out_z;
    float4 self_params;
    float4 water;
    float4 water_flow;
    int4 starts;
    int4 starts2;
    int4 starts3;
};

struct Pass
{
    int mode;
    int batch_start;
    int batch_count;
    float frac;
};

struct Particles
{
    float4 particles[1];
};

struct Cells
{
    uint cells[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_104 [[id(0)]];
    device Garment* __restrict m_92 [[id(1)]];
    device Particles* __restrict m_1168 [[id(2)]];
    device Cells* __restrict m_1454 [[id(3)]];
    texture2d<float, access::write> pos_image [[id(4)]];
    texture2d<float, access::write> nrm_image [[id(5)]];
};

static inline __attribute__((always_inline))
uint4 constraint(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    return _92.garment[uint(_104.starts.w) + i];
}

static inline __attribute__((always_inline))
float4 capsule(thread const int& i, device Garment& __restrict _92, constant Params& _104)
{
    return as_type<float4>(_92.garment[_104.starts2.w + i]);
}

static inline __attribute__((always_inline))
float2 closest_segments(thread const float3& p1, thread const float3& q1, thread const float3& p2, thread const float3& q2)
{
    float3 d1 = q1 - p1;
    float3 d2 = q2 - p2;
    float3 r = p1 - p2;
    float a = dot(d1, d1);
    float e = dot(d2, d2);
    float f = dot(d2, r);
    float s;
    float t;
    if (a <= 9.9999999600419720025001879548654e-13)
    {
        s = 0.0;
        float _461;
        if (e > 9.9999999600419720025001879548654e-13)
        {
            _461 = fast::clamp(f / e, 0.0, 1.0);
        }
        else
        {
            _461 = 0.0;
        }
        t = _461;
        return float2(s, t);
    }
    float c = dot(d1, r);
    if (e <= 9.9999999600419720025001879548654e-13)
    {
        return float2(fast::clamp((-c) / a, 0.0, 1.0), 0.0);
    }
    float b = dot(d1, d2);
    float denom = (a * e) - (b * b);
    float _503;
    if (denom > 9.9999999600419720025001879548654e-13)
    {
        _503 = fast::clamp(((b * f) - (c * e)) / denom, 0.0, 1.0);
    }
    else
    {
        _503 = 0.0;
    }
    s = _503;
    t = ((b * s) + f) / e;
    if (t < 0.0)
    {
        t = 0.0;
        s = fast::clamp((-c) / a, 0.0, 1.0);
    }
    else
    {
        if (t > 1.0)
        {
            t = 1.0;
            s = fast::clamp((b - c) / a, 0.0, 1.0);
        }
    }
    return float2(s, t);
}

static inline __attribute__((always_inline))
uint cell_hash(thread const int3& c, constant Params& _104)
{
    return ((uint(c.x * 73856093) ^ uint(c.y * 19349663)) ^ uint(c.z * 83492791)) & uint(_104.counts.y - 1);
}

static inline __attribute__((always_inline))
float4 rest(thread const uint& i, device Garment& __restrict _92)
{
    return as_type<float4>(_92.garment[i]);
}

static inline __attribute__((always_inline))
uint4 skin_idx(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    return _92.garment[uint(_104.starts.y) + i];
}

static inline __attribute__((always_inline))
float4 skin_w(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    return as_type<float4>(_92.garment[uint(_104.starts.z) + i]);
}

static inline __attribute__((always_inline))
float4x4 bone(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    uint at = uint(_104.starts3.x) + (i * 4u);
    return float4x4(float4(as_type<float4>(_92.garment[at])), float4(as_type<float4>(_92.garment[at + 1u])), float4(as_type<float4>(_92.garment[at + 2u])), float4(as_type<float4>(_92.garment[at + 3u])));
}

static inline __attribute__((always_inline))
float4x4 skin_matrix(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    uint param = i;
    uint4 b = skin_idx(param, _92, _104);
    uint param_1 = i;
    float4 w = skin_w(param_1, _92, _104);
    uint param_2 = b.x;
    float4x4 _315 = bone(param_2, _92, _104) * w.x;
    uint param_3 = b.y;
    float4x4 _322 = bone(param_3, _92, _104) * w.y;
    float4x4 _335 = float4x4(_315[0] + _322[0], _315[1] + _322[1], _315[2] + _322[2], _315[3] + _322[3]);
    uint param_4 = b.z;
    float4x4 _342 = bone(param_4, _92, _104) * w.z;
    float4x4 _355 = float4x4(_335[0] + _342[0], _335[1] + _342[1], _335[2] + _342[2], _335[3] + _342[3]);
    uint param_5 = b.w;
    float4x4 _362 = bone(param_5, _92, _104) * w.w;
    return float4x4(_355[0] + _362[0], _355[1] + _362[1], _355[2] + _362[2], _355[3] + _362[3]);
}

static inline __attribute__((always_inline))
float3 skin(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    uint param = i;
    uint param_1 = i;
    return (skin_matrix(param, _92, _104) * float4(rest(param_1, _92).xyz, 1.0)).xyz;
}

static inline __attribute__((always_inline))
float4 rest_normal(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    return as_type<float4>(_92.garment[uint(_104.starts.x) + i]);
}

static inline __attribute__((always_inline))
float3 skin_normal(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    uint param = i;
    float4x4 _396 = skin_matrix(param, _92, _104);
    uint param_1 = i;
    float3 n = float3x3(_396[0].xyz, _396[1].xyz, _396[2].xyz) * rest_normal(param_1, _92, _104).xyz;
    float l = length(n);
    float3 _416;
    if (l > 9.9999999392252902907785028219223e-09)
    {
        _416 = n / float3(l);
    }
    else
    {
        _416 = float3(0.0, 1.0, 0.0);
    }
    return _416;
}

static inline __attribute__((always_inline))
uint2 tether(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    uint4 two = _92.garment[uint(_104.starts2.x) + (i >> uint(1))];
    uint2 _166;
    if ((i & 1u) == 0u)
    {
        _166 = two.xy;
    }
    else
    {
        _166 = two.zw;
    }
    return _166;
}

static inline __attribute__((always_inline))
void project_capsules(thread float3& p, thread const float3& prev_p, thread const float& frac, device Garment& __restrict _92, constant Params& _104)
{
    float thickness = _104.gravity.w;
    float3 q;
    float r;
    float3 n;
    float3 _733;
    float3 _781;
    float3 _834;
    for (int c = 0; c < _104.counts2.x; c++)
    {
        int param = c * 4;
        int param_1 = (c * 4) + 2;
        float4 a = mix(capsule(param, _92, _104), capsule(param_1, _92, _104), float4(frac));
        int param_2 = (c * 4) + 1;
        int param_3 = (c * 4) + 3;
        float4 b = mix(capsule(param_2, _92, _104), capsule(param_3, _92, _104), float4(frac));
        float3 ab = b.xyz - a.xyz;
        float len2 = fast::max(dot(ab, ab), 9.9999999392252902907785028219223e-09);
        float tp = fast::clamp(dot(prev_p - a.xyz, ab) / len2, 0.0, 1.0);
        float3 qp = a.xyz + (ab * tp);
        float3 dp = prev_p - qp;
        float dpl = length(dp);
        float rp = mix(a.w, b.w, tp) + thickness;
        float3 param_4 = prev_p;
        float3 param_5 = p;
        float3 param_6 = a.xyz;
        float3 param_7 = b.xyz;
        float2 st = closest_segments(param_4, param_5, param_6, param_7);
        float3 on_path = mix(prev_p, p, float3(st.x));
        float3 on_axis = a.xyz + (ab * st.y);
        float r_path = mix(a.w, b.w, st.y) + thickness;
        bool _679 = dpl >= (rp * 0.980000019073486328125);
        bool _687;
        if (_679)
        {
            _687 = distance(on_path, on_axis) < r_path;
        }
        else
        {
            _687 = _679;
        }
        if (_687)
        {
            float tq = fast::clamp(dot(p - a.xyz, ab) / len2, 0.0, 1.0);
            q = a.xyz + (ab * tq);
            r = mix(a.w, b.w, tq) + thickness;
            float3 side = dp - (ab * (dot(dp, ab) / len2));
            float sl = length(side);
            if (sl > 9.9999999747524270787835121154785e-07)
            {
                _733 = side / float3(sl);
            }
            else
            {
                _733 = dp / float3(fast::max(dpl, 9.9999999747524270787835121154785e-07));
            }
            n = _733;
            float3 d = p - q;
            float3 tangential = d - (n * dot(d, n));
            p = (q + tangential) + (n * r);
            float3 dd = p - q;
            float ddl = length(dd);
            if (ddl < r)
            {
                if (ddl > 9.9999999747524270787835121154785e-07)
                {
                    _781 = dd / float3(ddl);
                }
                else
                {
                    _781 = n;
                }
                p = q + (_781 * r);
            }
        }
        else
        {
            float t = fast::clamp(dot(p - a.xyz, ab) / len2, 0.0, 1.0);
            q = a.xyz + (ab * t);
            r = mix(a.w, b.w, t) + thickness;
            float3 d_1 = p - q;
            float dist = length(d_1);
            if (dist >= r)
            {
                continue;
            }
            if (dist > 9.9999999747524270787835121154785e-07)
            {
                _834 = d_1 / float3(dist);
            }
            else
            {
                _834 = float3(0.0, 1.0, 0.0);
            }
            n = _834;
            p = q + (n * r);
        }
        float3 v = p - prev_p;
        float3 vt = v - (n * dot(v, n));
        p -= (vt * _104.limits.z);
    }
}

static inline __attribute__((always_inline))
void project_boxes(thread float3& p, thread const float3& prev_p, thread const float& frac, device Garment& __restrict _92, constant Params& _104)
{
    float thickness = _104.gravity.w;
    spvUnsafeArray<float3, 3> u;
    float3 _941;
    float3 e;
    for (int k = 0; k < _104.counts2.w; k++)
    {
        int base = 256 + (k * 8);
        int param = base;
        int param_1 = base + 4;
        float4 c = mix(capsule(param, _92, _104), capsule(param_1, _92, _104), float4(frac));
        if (c.w < 0.5)
        {
            continue;
        }
        for (int j = 0; j < 3; j++)
        {
            int param_2 = (base + 1) + j;
            int param_3 = (base + 5) + j;
            float3 ax = mix(capsule(param_2, _92, _104).xyz, capsule(param_3, _92, _104).xyz, float3(frac));
            float h = length(ax);
            if (h > 9.9999999747524270787835121154785e-07)
            {
                _941 = ax / float3(h);
            }
            else
            {
                _941 = float3(0.0);
            }
            u[j] = _941;
            e[j] = h + thickness;
        }
        float3 d = p - c.xyz;
        float3 lp = float3(dot(d, u[0]), dot(d, u[1]), dot(d, u[2]));
        if (any(abs(lp) >= e))
        {
            continue;
        }
        float3 dq = prev_p - c.xyz;
        float3 lq = float3(dot(dq, u[0]), dot(dq, u[1]), dot(dq, u[2]));
        int axis = 0;
        float side = 1.0;
        if (any(abs(lq) >= e))
        {
            float3 out_by = abs(lq) / fast::max(e, float3(9.9999999747524270787835121154785e-07));
            axis = int(out_by.y > out_by.x);
            axis = (out_by.z > out_by[axis]) ? 2 : axis;
            side = (lq[axis] < 0.0) ? (-1.0) : 1.0;
        }
        else
        {
            float3 depth = e - abs(lp);
            axis = int(depth.y < depth.x);
            axis = (depth.z < depth[axis]) ? 2 : axis;
            side = (lp[axis] < 0.0) ? (-1.0) : 1.0;
        }
        lp[axis] = side * e[axis];
        float3 n = u[axis] * side;
        p = ((c.xyz + (u[0] * lp.x)) + (u[1] * lp.y)) + (u[2] * lp.z);
        float3 v = p - prev_p;
        float3 vt = v - (n * dot(v, n));
        p -= (vt * _104.limits.z);
    }
}

static inline __attribute__((always_inline))
uint adj_offset(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    return ((device uint*)&_92.garment[uint(_104.starts2.y) + (i >> uint(2))])[i & 3u];
}

static inline __attribute__((always_inline))
uint2 adj_pair(thread const uint& i, device Garment& __restrict _92, constant Params& _104)
{
    uint4 two = _92.garment[uint(_104.starts2.z) + (i >> uint(1))];
    uint2 _203;
    if ((i & 1u) == 0u)
    {
        _203 = two.xy;
    }
    else
    {
        _203 = two.zw;
    }
    return _203;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Pass& pass [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint i = gl_GlobalInvocationID.x;
    int mode = pass.mode;
    if (mode == 2)
    {
        if (i >= uint(pass.batch_count))
        {
            return;
        }
        uint param = uint(pass.batch_start) + i;
        uint4 pair = constraint(param, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
        float4 c = as_type<float4>(pair);
        uint a = pair.x;
        uint b = pair.y;
        float4 pa = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + a];
        float4 pb = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + b];
        float wsum = pa.w + pb.w;
        if (wsum <= 0.0)
        {
            return;
        }
        float3 d = pb.xyz - pa.xyz;
        float len = length(d);
        if (len < 1.0000000116860974230803549289703e-07)
        {
            return;
        }
        float k = 1.0 - powr(fast::max(1.0 - (c.w * (*spvDescriptorSet0.m_104)._step.w), 0.0), (*spvDescriptorSet0.m_104).self_params.y);
        float3 corr = (d * ((len - c.z) / (len * wsum))) * k;
        float3 qa = pa.xyz + (corr * pa.w);
        float3 qb = pb.xyz - (corr * pb.w);
        if (c.w >= 0.999000012874603271484375)
        {
            for (int k_1 = 0; k_1 < (*spvDescriptorSet0.m_104).counts2.x; k_1++)
            {
                int param_1 = k_1 * 4;
                int param_2 = (k_1 * 4) + 2;
                float4 ca = mix(capsule(param_1, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), capsule(param_2, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), float4(pass.frac));
                int param_3 = (k_1 * 4) + 1;
                int param_4 = (k_1 * 4) + 3;
                float4 cb = mix(capsule(param_3, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), capsule(param_4, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), float4(pass.frac));
                float3 param_5 = qa;
                float3 param_6 = qb;
                float3 param_7 = ca.xyz;
                float3 param_8 = cb.xyz;
                float2 st = closest_segments(param_5, param_6, param_7, param_8);
                float3 on_edge = mix(qa, qb, float3(st.x));
                float3 on_axis = mix(ca.xyz, cb.xyz, float3(st.y));
                float r = mix(ca.w, cb.w, st.y) + (*spvDescriptorSet0.m_104).gravity.w;
                float3 dn = on_edge - on_axis;
                float dl = length(dn);
                if ((dl >= r) || (dl < 9.9999999747524270787835121154785e-07))
                {
                    continue;
                }
                float3 n = dn / float3(dl);
                float wa = (1.0 - st.x) * pa.w;
                float wb = st.x * pb.w;
                float denom = ((1.0 - st.x) * wa) + (st.x * wb);
                if (denom < 9.9999999747524270787835121154785e-07)
                {
                    continue;
                }
                float lambda = (r - dl) / denom;
                qa += (n * (lambda * wa));
                qb += (n * (lambda * wb));
            }
        }
        uint _1416 = (0u * uint((*spvDescriptorSet0.m_104).counts.x)) + a;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1416])[0u] = qa.x;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1416])[1u] = qa.y;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1416])[2u] = qa.z;
        uint _1430 = (0u * uint((*spvDescriptorSet0.m_104).counts.x)) + b;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1430])[0u] = qb.x;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1430])[1u] = qb.y;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1430])[2u] = qb.z;
        return;
    }
    if (mode == 6)
    {
        if (i < uint((*spvDescriptorSet0.m_104).counts.y))
        {
            (*spvDescriptorSet0.m_1454).cells[uint((*spvDescriptorSet0.m_104).counts.x) + i] = 4294967295u;
        }
        return;
    }
    if (i >= uint((*spvDescriptorSet0.m_104).counts.x))
    {
        return;
    }
    if (mode == 7)
    {
        int3 c_1 = int3(floor((*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz / float3((*spvDescriptorSet0.m_104).self_params.x)));
        int3 param_9 = c_1;
        uint _1502 = atomic_exchange_explicit((device atomic_uint*)&(*spvDescriptorSet0.m_1454).cells[uint((*spvDescriptorSet0.m_104).counts.x) + cell_hash(param_9, (*spvDescriptorSet0.m_104))], i, memory_order_relaxed);
        (*spvDescriptorSet0.m_1454).cells[i] = _1502;
        return;
    }
    if (mode == 8)
    {
        float4 pi = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i];
        float3 acc = float3(0.0);
        if (pi.w > 0.0)
        {
            float h = (*spvDescriptorSet0.m_104).self_params.x;
            uint param_10 = i;
            float3 ri = rest(param_10, (*spvDescriptorSet0.m_92)).xyz;
            int3 c_2 = int3(floor(pi.xyz / float3(h)));
            for (int dz = -1; dz <= 1; dz++)
            {
                for (int dy = -1; dy <= 1; dy++)
                {
                    for (int dx = -1; dx <= 1; dx++)
                    {
                        int3 param_11 = c_2 + int3(dx, dy, dz);
                        uint j = (*spvDescriptorSet0.m_1454).cells[uint((*spvDescriptorSet0.m_104).counts.x) + cell_hash(param_11, (*spvDescriptorSet0.m_104))];
                        for (int guard = 0; (guard < 48) && (j != 4294967295u); guard++)
                        {
                            if (j != i)
                            {
                                float4 pj = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + j];
                                float3 d_1 = pi.xyz - pj.xyz;
                                float l = length(d_1);
                                bool _1620 = (l < h) && (l > 1.0000000116860974230803549289703e-07);
                                bool _1633;
                                if (_1620)
                                {
                                    uint param_12 = j;
                                    _1633 = distance(ri, rest(param_12, (*spvDescriptorSet0.m_92)).xyz) > (h * 1.5);
                                }
                                else
                                {
                                    _1633 = _1620;
                                }
                                if (_1633)
                                {
                                    acc += ((d_1 / float3(l)) * (((h - l) * pi.w) / (pi.w + pj.w)));
                                }
                            }
                            j = (*spvDescriptorSet0.m_1454).cells[j];
                        }
                    }
                }
            }
        }
        (*spvDescriptorSet0.m_1168).particles[(5u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(acc * 0.5, 0.0);
        return;
    }
    if (mode == 9)
    {
        if (((device float*)&(*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i])[3u] > 0.0)
        {
            uint _1702 = (0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i;
            float4 _1710 = (*spvDescriptorSet0.m_1168).particles[(5u * uint((*spvDescriptorSet0.m_104).counts.x)) + i];
            float4 _1713 = (*spvDescriptorSet0.m_1168).particles[_1702];
            float3 _1715 = _1713.xyz + _1710.xyz;
            ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1702])[0u] = _1715.x;
            ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1702])[1u] = _1715.y;
            ((device float*)&(*spvDescriptorSet0.m_1168).particles[_1702])[2u] = _1715.z;
        }
        return;
    }
    if (mode == 0)
    {
        (*spvDescriptorSet0.m_1168).particles[(3u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = (*spvDescriptorSet0.m_1168).particles[(2u * uint((*spvDescriptorSet0.m_104).counts.x)) + i];
        uint param_13 = i;
        (*spvDescriptorSet0.m_1168).particles[(2u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(skin(param_13, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), 0.0);
        uint param_14 = i;
        (*spvDescriptorSet0.m_1168).particles[(4u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(skin_normal(param_14, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), 0.0);
        return;
    }
    if (mode == 5)
    {
        uint param_15 = i;
        float4 tt = float4(skin(param_15, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), 0.0);
        (*spvDescriptorSet0.m_1168).particles[(2u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = tt;
        uint param_16 = i;
        (*spvDescriptorSet0.m_1168).particles[(4u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(skin_normal(param_16, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104)), 0.0);
        (*spvDescriptorSet0.m_1168).particles[(3u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = tt;
        uint param_17 = i;
        (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(tt.xyz, float(rest(param_17, (*spvDescriptorSet0.m_92)).w > 0.0));
        (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = tt;
        return;
    }
    float3 t = mix((*spvDescriptorSet0.m_1168).particles[(3u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz, (*spvDescriptorSet0.m_1168).particles[(2u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz, float3(pass.frac));
    uint param_18 = i;
    float max_dist = rest(param_18, (*spvDescriptorSet0.m_92)).w;
    if (mode == 1)
    {
        float4 p = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i];
        if (max_dist <= 0.0)
        {
            (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(p.xyz, 0.0);
            (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(t, 0.0);
            return;
        }
        float3 t_last = mix((*spvDescriptorSet0.m_1168).particles[(3u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz, (*spvDescriptorSet0.m_1168).particles[(2u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz, float3(fast::max(pass.frac - (1.0 / float(max((*spvDescriptorSet0.m_104).counts.z, 1))), 0.0)));
        float3 v_anim = t - t_last;
        float3 v = v_anim + (((p.xyz - (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz) - v_anim) * (*spvDescriptorSet0.m_104)._step.y);
        float3 g = (*spvDescriptorSet0.m_104).gravity.xyz;
        if (p.y < (*spvDescriptorSet0.m_104).water.x)
        {
            float3 d_2 = p.xyz - (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz;
            v -= ((d_2 - ((*spvDescriptorSet0.m_104).water_flow.xyz * (*spvDescriptorSet0.m_104)._step.x)) * (1.0 - exp((-(*spvDescriptorSet0.m_104).water.y) * (*spvDescriptorSet0.m_104)._step.x)));
            g *= (*spvDescriptorSet0.m_104).water.z;
        }
        (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(p.xyz, 0.0);
        float3 np = (p.xyz + v) + ((g * (*spvDescriptorSet0.m_104)._step.x) * (*spvDescriptorSet0.m_104)._step.x);
        (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i] = float4(mix(np, t, float3((*spvDescriptorSet0.m_104)._step.z)), p.w);
        return;
    }
    if (mode == 3)
    {
        float4 p_1 = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i];
        if (p_1.w <= 0.0)
        {
            return;
        }
        float3 q = p_1.xyz;
        uint param_19 = i;
        uint2 te = tether(param_19, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
        uint anchor = te.x;
        if (anchor != 4294967295u)
        {
            float3 ap = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + anchor].xyz;
            float3 d_3 = q - ap;
            float len_1 = length(d_3);
            float allowed = as_type<float>(te.y) * (*spvDescriptorSet0.m_104).limits.x;
            if (len_1 > allowed)
            {
                q = mix(q, ap + (d_3 * (allowed / len_1)), float3((*spvDescriptorSet0.m_104).limits.y));
            }
        }
        if ((*spvDescriptorSet0.m_104).limits.w >= 0.0)
        {
            float3 n_1 = (*spvDescriptorSet0.m_1168).particles[(4u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz;
            float inward = dot(q - t, n_1);
            if (inward < (-(*spvDescriptorSet0.m_104).limits.w))
            {
                q -= (n_1 * (inward + (*spvDescriptorSet0.m_104).limits.w));
            }
        }
        float3 off = q - t;
        float ol = length(off);
        if (ol > max_dist)
        {
            q = t + (off * (max_dist / ol));
        }
        float3 param_20 = q;
        float3 param_21 = (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz;
        float param_22 = pass.frac;
        project_capsules(param_20, param_21, param_22, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
        q = param_20;
        float3 param_23 = q;
        float3 param_24 = (*spvDescriptorSet0.m_1168).particles[(1u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz;
        float param_25 = pass.frac;
        project_boxes(param_23, param_24, param_25, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
        q = param_23;
        uint _2229 = (0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_2229])[0u] = q.x;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_2229])[1u] = q.y;
        ((device float*)&(*spvDescriptorSet0.m_1168).particles[_2229])[2u] = q.z;
        return;
    }
    if (mode == 4)
    {
        float3 p_2 = (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + i].xyz;
        float3 n_2 = float3(0.0);
        uint param_26 = i;
        uint k_2 = adj_offset(param_26, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
        for (;;)
        {
            uint _2264 = i + 1u;
            uint param_27 = _2264;
            uint _2266 = adj_offset(param_27, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
            if (k_2 < _2266)
            {
                uint param_28 = k_2;
                uint2 o = adj_pair(param_28, (*spvDescriptorSet0.m_92), (*spvDescriptorSet0.m_104));
                n_2 += cross((*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + o.x].xyz - p_2, (*spvDescriptorSet0.m_1168).particles[(0u * uint((*spvDescriptorSet0.m_104).counts.x)) + o.y].xyz - p_2);
                k_2++;
                continue;
            }
            else
            {
                break;
            }
        }
        float nl = length(n_2);
        float3 _2306;
        if (nl > 9.9999999600419720025001879548654e-13)
        {
            _2306 = n_2 / float3(nl);
        }
        else
        {
            _2306 = float3(0.0, 1.0, 0.0);
        }
        n_2 = _2306;
        float3 lp = float3(dot((*spvDescriptorSet0.m_104).out_x.xyz, p_2) + (*spvDescriptorSet0.m_104).out_x.w, dot((*spvDescriptorSet0.m_104).out_y.xyz, p_2) + (*spvDescriptorSet0.m_104).out_y.w, dot((*spvDescriptorSet0.m_104).out_z.xyz, p_2) + (*spvDescriptorSet0.m_104).out_z.w);
        float3 ln = float3(dot((*spvDescriptorSet0.m_104).out_x.xyz, n_2), dot((*spvDescriptorSet0.m_104).out_y.xyz, n_2), dot((*spvDescriptorSet0.m_104).out_z.xyz, n_2));
        float lnl = length(ln);
        float3 _2363;
        if (lnl > 9.9999999600419720025001879548654e-13)
        {
            _2363 = ln / float3(lnl);
        }
        else
        {
            _2363 = float3(0.0, 1.0, 0.0);
        }
        ln = _2363;
        int2 px = int2(spvSMod(int(i), (*spvDescriptorSet0.m_104).counts2.y), int(i) / (*spvDescriptorSet0.m_104).counts2.y);
        spvDescriptorSet0.pos_image.write(float4(lp, 1.0), uint2(px));
        spvDescriptorSet0.nrm_image.write(float4(ln, 0.0), uint2(px));
        return;
    }
}

