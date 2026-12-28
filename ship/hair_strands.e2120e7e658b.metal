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

// Returns the determinant of a 2x2 matrix.
static inline __attribute__((always_inline))
float spvDet2x2(float a1, float a2, float b1, float b2)
{
    return a1 * b2 - b1 * a2;
}

// Returns the determinant of a 3x3 matrix.
static inline __attribute__((always_inline))
float spvDet3x3(float a1, float a2, float a3, float b1, float b2, float b3, float c1, float c2, float c3)
{
    return a1 * spvDet2x2(b2, b3, c2, c3) - b1 * spvDet2x2(a2, a3, c2, c3) + c1 * spvDet2x2(a2, a3, b2, b3);
}

// Returns the inverse of a matrix, by using the algorithm of calculating the classical
// adjoint and dividing by the determinant. The contents of the matrix are changed.
static inline __attribute__((always_inline))
float4x4 spvInverse4x4(float4x4 m)
{
    float4x4 adj;	// The adjoint matrix (inverse after dividing by determinant)

    // Create the transpose of the cofactors, as the classical adjoint of the matrix.
    adj[0][0] =  spvDet3x3(m[1][1], m[1][2], m[1][3], m[2][1], m[2][2], m[2][3], m[3][1], m[3][2], m[3][3]);
    adj[0][1] = -spvDet3x3(m[0][1], m[0][2], m[0][3], m[2][1], m[2][2], m[2][3], m[3][1], m[3][2], m[3][3]);
    adj[0][2] =  spvDet3x3(m[0][1], m[0][2], m[0][3], m[1][1], m[1][2], m[1][3], m[3][1], m[3][2], m[3][3]);
    adj[0][3] = -spvDet3x3(m[0][1], m[0][2], m[0][3], m[1][1], m[1][2], m[1][3], m[2][1], m[2][2], m[2][3]);

    adj[1][0] = -spvDet3x3(m[1][0], m[1][2], m[1][3], m[2][0], m[2][2], m[2][3], m[3][0], m[3][2], m[3][3]);
    adj[1][1] =  spvDet3x3(m[0][0], m[0][2], m[0][3], m[2][0], m[2][2], m[2][3], m[3][0], m[3][2], m[3][3]);
    adj[1][2] = -spvDet3x3(m[0][0], m[0][2], m[0][3], m[1][0], m[1][2], m[1][3], m[3][0], m[3][2], m[3][3]);
    adj[1][3] =  spvDet3x3(m[0][0], m[0][2], m[0][3], m[1][0], m[1][2], m[1][3], m[2][0], m[2][2], m[2][3]);

    adj[2][0] =  spvDet3x3(m[1][0], m[1][1], m[1][3], m[2][0], m[2][1], m[2][3], m[3][0], m[3][1], m[3][3]);
    adj[2][1] = -spvDet3x3(m[0][0], m[0][1], m[0][3], m[2][0], m[2][1], m[2][3], m[3][0], m[3][1], m[3][3]);
    adj[2][2] =  spvDet3x3(m[0][0], m[0][1], m[0][3], m[1][0], m[1][1], m[1][3], m[3][0], m[3][1], m[3][3]);
    adj[2][3] = -spvDet3x3(m[0][0], m[0][1], m[0][3], m[1][0], m[1][1], m[1][3], m[2][0], m[2][1], m[2][3]);

    adj[3][0] = -spvDet3x3(m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]);
    adj[3][1] =  spvDet3x3(m[0][0], m[0][1], m[0][2], m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]);
    adj[3][2] = -spvDet3x3(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[3][0], m[3][1], m[3][2]);
    adj[3][3] =  spvDet3x3(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2]);

    // Calculate the determinant as a combination of the cofactors of the first row.
    float det = (adj[0][0] * m[0][0]) + (adj[0][1] * m[1][0]) + (adj[0][2] * m[2][0]) + (adj[0][3] * m[3][0]);

    // Divide the classical adjoint matrix by the determinant.
    // If determinant is zero, matrix is not invertable, so leave it unchanged.
    return (det != 0.0f) ? (adj * (1.0f / det)) : m;
}

struct Groom
{
    uint4 groom[1];
};

struct Params
{
    int4 counts;
    float4 _step;
    float4 accel;
    float4 wind;
    float4 misc;
    float4 air;
    float4 inertia;
    float4x4 xform_prev;
    float4x4 xform_cur;
    float4x4 world_to_out;
    float4x4 world_to_view;
    float4 spheres[32];
    float4 sdf_origin;
    int4 sdf_dims;
    float4 sdf_misc;
    float4 vol_origin;
    float4 vol_misc;
    float4 dom_misc;
    float4 dom_layers;
    float4 dom_slot[16];
    float4 coll_misc;
    float4 cloth_misc;
    float4x4 cloth_xform;
    float4 bind_misc;
    int4 groom_starts;
    int4 groom_starts2;
};

struct Binding
{
    uint4 binding[1];
};

struct Moved
{
    uint moved[48];
    float4 anchors[1];
};

struct Pass
{
    int mode;
    float frac;
    float frac_prev;
    int pad1;
    int count;
    int active_now;
    int active_last;
    int first;
};

struct Sdf
{
    uint sdf[1];
};

struct Tris
{
    float4 tris[1];
};

struct Vol
{
    int vol[1];
};

struct Pos
{
    float4 pos[1];
};

struct DomDepth
{
    uint dom_depth[1];
};

struct DomAccum
{
    int dom_accum[1];
};

struct CollCells
{
    int coll_cells[1];
};

struct CollDelta
{
    float4 coll_delta[1];
};

struct Prev
{
    float4 prev[1];
};

struct ClothTris
{
    int4 cloth_tris[1];
};

struct Order
{
    float2 order[1];
};

struct Last
{
    float4 last[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_215 [[id(0)]];
    device Groom* __restrict m_186 [[id(1)]];
    device Pos* __restrict m_1789 [[id(2)]];
    device Prev* __restrict m_2872 [[id(3)]];
    texture2d<float, access::write> out_image [[id(4)]];
    device Order* __restrict m_4074 [[id(5)]];
    device Tris* __restrict m_1161 [[id(6)]];
    device Sdf* __restrict m_1091 [[id(7)]];
    device Vol* __restrict m_1417 [[id(8)]];
    texture2d<float, access::write> prev_image [[id(9)]];
    device Last* __restrict m_4466 [[id(10)]];
    device DomDepth* __restrict m_1994 [[id(11)]];
    device DomAccum* __restrict m_2039 [[id(12)]];
    texture2d<float, access::write> dom_image [[id(13)]];
    device CollCells* __restrict m_2742 [[id(14)]];
    device CollDelta* __restrict m_2782 [[id(15)]];
    texture2d<float> cloth_image [[id(16)]];
    device ClothTris* __restrict m_3651 [[id(17)]];
    device Binding* __restrict m_295 [[id(18)]];
    device Moved* __restrict m_356 [[id(19)]];
};

static inline __attribute__((always_inline))
int groom_int(thread const int& p_start, thread const int& i, device Groom& __restrict _186)
{
    return int(((device uint*)&_186.groom[p_start + (i >> 2)])[i & 3]);
}

static inline __attribute__((always_inline))
int ranked(thread const int& i, device Groom& __restrict _186, constant Params& _215)
{
    int param = _215.groom_starts2.x;
    int param_1 = i;
    return groom_int(param, param_1, _186);
}

static inline __attribute__((always_inline))
int card_first(constant Params& _215)
{
    return int(abs(_215.sdf_misc.w) + 0.5);
}

static inline __attribute__((always_inline))
bool is_card_strand(thread const int& s, constant Params& _215)
{
    bool _770 = _215.sdf_misc.w != 0.0;
    bool _776;
    if (_770)
    {
        _776 = s >= card_first(_215);
    }
    else
    {
        _776 = _770;
    }
    return _776;
}

static inline __attribute__((always_inline))
int2 strands(thread const int& i, device Groom& __restrict _186, constant Params& _215)
{
    uint4 two = _186.groom[_215.groom_starts.y + (i >> 1)];
    uint2 _244;
    if ((i & 1) == 0)
    {
        _244 = two.xy;
    }
    else
    {
        _244 = two.zw;
    }
    return int2(_244);
}

static inline __attribute__((always_inline))
bool dom_local(thread float4& slot_u)
{
    return slot_u.w > 0.5;
}

static inline __attribute__((always_inline))
float3 dom_light_pos(thread float4& slot_c, thread float4& slot_l)
{
    return slot_c.xyz + (slot_l.xyz * slot_l.w);
}

static inline __attribute__((always_inline))
float3 dom_ray(thread const float3& p, thread float4& slot_u, thread float4& slot_c, thread float4& slot_l)
{
    float3 _1714;
    if (dom_local(slot_u))
    {
        _1714 = fast::normalize(p - dom_light_pos(slot_c, slot_l));
    }
    else
    {
        _1714 = -slot_l.xyz;
    }
    return _1714;
}

static inline __attribute__((always_inline))
float dom_cell(thread const float3& p, constant Params& _215, thread float4& slot_u, thread float4& slot_c, thread float4& slot_l, thread float4& slot_v)
{
    float n = _215.dom_misc.x;
    if (!dom_local(slot_u))
    {
        return (2.0 * slot_c.w) / n;
    }
    return ((2.0 * fast::max(-dot(p - dom_light_pos(slot_c, slot_l), slot_l.xyz), 9.9999997473787516355514526367188e-05)) * slot_v.w) / n;
}

static inline __attribute__((always_inline))
float3 dom_map(thread const float3& p, constant Params& _215, thread float4& slot_u, thread float4& slot_c, thread float4& slot_l, thread float4& slot_v)
{
    int n = int(_215.dom_misc.x);
    if (!dom_local(slot_u))
    {
        float3 d = p - slot_c.xyz;
        float size = 2.0 * slot_c.w;
        return float3((((dot(d, slot_u.xyz) / size) + 0.5) * float(n)) - 0.5, (((dot(d, slot_v.xyz) / size) + 0.5) * float(n)) - 0.5, fast::max(slot_c.w - dot(d, slot_l.xyz), 0.0));
    }
    float3 d_1 = p - dom_light_pos(slot_c, slot_l);
    float z = fast::max(-dot(d_1, slot_l.xyz), 9.9999997473787516355514526367188e-05);
    float2 s = float2(dot(d_1, slot_u.xyz), dot(d_1, slot_v.xyz)) / float2(z * slot_v.w);
    return float3((((s * 0.5) + float2(0.5)) * float(n)) - float2(0.5), fast::max(length(d_1) - (slot_l.w - slot_c.w), 0.0));
}

static inline __attribute__((always_inline))
void dom_strand(thread const int& s, thread const int& p_slot, thread const bool& accumulate, device Groom& __restrict _186, constant Params& _215, thread float4& slot_u, thread float4& slot_c, thread float4& slot_l, thread float4& slot_v, device Pos& __restrict _1789, device DomDepth& __restrict _1994, device DomAccum& __restrict _2039)
{
    int n = int(_215.dom_misc.x);
    int cells = n * n;
    int param = s;
    int first = strands(param, _186, _215).x;
    int param_1 = s;
    int count = strands(param_1, _186, _215).y;
    int _1884;
    int _2026;
    for (int i = 0; (i + 1) < count; i++)
    {
        float3 a = _1789.pos[first + i].xyz;
        float3 b = _1789.pos[(first + i) + 1].xyz;
        float3 ab = b - a;
        float3 mid = (a + b) * 0.5;
        float3 param_2 = mid;
        float3 ray = dom_ray(param_2, slot_u, slot_c, slot_l);
        float3 param_3 = mid;
        float cell = dom_cell(param_3, _215, slot_u, slot_c, slot_l, slot_v);
        float across = length(ab - (ray * dot(ab, ray)));
        int samples = clamp(int(ceil(across / cell)), 1, 64);
        float along = (float(i) + 0.5) / float(max((count - 1), 1));
        float width = mix(_215.dom_misc.y, _215.dom_misc.z, along);
        float coverage = (width * (across / float(samples))) / (cell * cell);
        int param_4 = s;
        if (is_card_strand(param_4, _215))
        {
            width *= fast::clamp(((device float*)&_1789.pos[first + i])[3u], 0.5, 4.0);
        }
        int param_5 = s;
        if (is_card_strand(param_5, _215))
        {
            _1884 = clamp(int((0.5 * width) / cell), 0, 4);
        }
        else
        {
            _1884 = 0;
        }
        int spread = _1884;
        float share = coverage / float(((2 * spread) + 1) * ((2 * spread) + 1));
        for (int k = 0; k < samples; k++)
        {
            float3 param_6 = mix(a, b, float3((float(k) + 0.5) / float(samples)));
            float3 m = dom_map(param_6, _215, slot_u, slot_c, slot_l, slot_v);
            int _1930 = -spread;
            for (int dy = _1930; dy <= spread; dy++)
            {
                int _1941 = -spread;
                for (int dx = _1941; dx <= spread; dx++)
                {
                    int2 cc = int2(floor(m.xy + float2(0.5))) + int2(dx, dy);
                    bool _1966 = any(cc < int2(0));
                    bool _1975;
                    if (!_1966)
                    {
                        _1975 = any(cc >= int2(n));
                    }
                    else
                    {
                        _1975 = _1966;
                    }
                    if (_1975)
                    {
                        continue;
                    }
                    int ci = (cc.y * n) + cc.x;
                    if (!accumulate)
                    {
                        uint _2005 = atomic_fetch_min_explicit((device atomic_uint*)&_1994.dom_depth[((p_slot * cells) * 2) + ci], as_type<uint>(m.z), memory_order_relaxed);
                        continue;
                    }
                    float rel = m.z - as_type<float>(_1994.dom_depth[((p_slot * cells) * 2) + ci]);
                    if (rel < _215.dom_layers.x)
                    {
                        _2026 = 0;
                    }
                    else
                    {
                        _2026 = (rel < _215.dom_layers.y) ? 1 : 2;
                    }
                    int layer = _2026;
                    int _2054 = atomic_fetch_add_explicit((device atomic_int*)&_2039.dom_accum[(((p_slot * cells) + ci) * 3) + layer], int((share * 65536.0) + 0.5), memory_order_relaxed);
                }
            }
        }
    }
}

static inline __attribute__((always_inline))
int point_strand(thread const int& i, device Groom& __restrict _186, constant Params& _215)
{
    int param = _215.groom_starts.w;
    int param_1 = i;
    return groom_int(param, param_1, _186);
}

static inline __attribute__((always_inline))
int coll_hash(thread const int3& c, thread const int& buckets)
{
    uint h = ((uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u)) ^ (uint(c.z) * 83492791u);
    return int(h & uint(buckets - 1));
}

static inline __attribute__((always_inline))
int vol_index(thread const int3& c, constant Params& _215)
{
    int g = int(_215.vol_misc.w);
    return (((c.z * g) + c.y) * g) + c.x;
}

static inline __attribute__((always_inline))
int sdf_cells(constant Params& _215)
{
    return (_215.sdf_dims.x * _215.sdf_dims.y) * _215.sdf_dims.z;
}

static inline __attribute__((always_inline))
float3 sdf_centre(thread const int3& c, constant Params& _215)
{
    return _215.sdf_origin.xyz + ((float3(c) + float3(0.5)) * _215.sdf_origin.w);
}

static inline __attribute__((always_inline))
float3 closest_on_triangle(thread const float3& p, thread const float3& a, thread const float3& b, thread const float3& c)
{
    float3 ab = b - a;
    float3 ac = c - a;
    float3 ap = p - a;
    float d1 = dot(ab, ap);
    float d2 = dot(ac, ap);
    if ((d1 <= 0.0) && (d2 <= 0.0))
    {
        return a;
    }
    float3 bp = p - b;
    float d3 = dot(ab, bp);
    float d4 = dot(ac, bp);
    if ((d3 >= 0.0) && (d4 <= d3))
    {
        return b;
    }
    float vc = (d1 * d4) - (d3 * d2);
    if (((vc <= 0.0) && (d1 >= 0.0)) && (d3 <= 0.0))
    {
        return a + (ab * (d1 / (d1 - d3)));
    }
    float3 cp = p - c;
    float d5 = dot(ab, cp);
    float d6 = dot(ac, cp);
    if ((d6 >= 0.0) && (d5 <= d6))
    {
        return c;
    }
    float vb = (d5 * d2) - (d1 * d6);
    if (((vb <= 0.0) && (d2 >= 0.0)) && (d6 <= 0.0))
    {
        return a + (ac * (d2 / (d2 - d6)));
    }
    float va = (d3 * d6) - (d5 * d4);
    bool _1021 = va <= 0.0;
    bool _1028;
    if (_1021)
    {
        _1028 = (d4 - d3) >= 0.0;
    }
    else
    {
        _1028 = _1021;
    }
    bool _1035;
    if (_1028)
    {
        _1035 = (d5 - d6) >= 0.0;
    }
    else
    {
        _1035 = _1028;
    }
    if (_1035)
    {
        return b + ((c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))));
    }
    float denom = 1.0 / ((va + vb) + vc);
    return (a + (ab * (vb * denom))) + (ac * (vc * denom));
}

static inline __attribute__((always_inline))
int3 sdf_coord(thread const int& i, constant Params& _215)
{
    return int3(spvSMod(i, _215.sdf_dims.x), spvSMod(i / _215.sdf_dims.x, _215.sdf_dims.y), i / (_215.sdf_dims.x * _215.sdf_dims.y));
}

static inline __attribute__((always_inline))
float tri_distance(thread const float3& p, thread const int& t, device Tris& __restrict _1161)
{
    float3 param = p;
    float3 param_1 = _1161.tris[t * 3].xyz;
    float3 param_2 = _1161.tris[(t * 3) + 1].xyz;
    float3 param_3 = _1161.tris[(t * 3) + 2].xyz;
    return length(p - closest_on_triangle(param, param_1, param_2, param_3));
}

static inline __attribute__((always_inline))
float4 rest(thread const int& i, device Groom& __restrict _186)
{
    return as_type<float4>(_186.groom[i]);
}

static inline __attribute__((always_inline))
float sdf_cell(thread int3& c, constant Params& _215, device Sdf& __restrict _1091)
{
    c = clamp(c, int3(0), _215.sdf_dims.xyz - int3(1));
    return as_type<float>(_1091.sdf[(((c.z * _215.sdf_dims.y) + c.y) * _215.sdf_dims.x) + c.x]);
}

static inline __attribute__((always_inline))
float sdf_at(thread const float3& p, constant Params& _215, device Sdf& __restrict _1091)
{
    float3 g = ((p - _215.sdf_origin.xyz) / float3(_215.sdf_origin.w)) - float3(0.5);
    int3 c = int3(floor(g));
    float3 f = g - float3(c);
    int3 param = c;
    float _1213 = sdf_cell(param, _215, _1091);
    int3 param_1 = c + int3(1, 0, 0);
    float _1218 = sdf_cell(param_1, _215, _1091);
    float x00 = mix(_1213, _1218, f.x);
    int3 param_2 = c + int3(0, 1, 0);
    float _1227 = sdf_cell(param_2, _215, _1091);
    int3 param_3 = c + int3(1, 1, 0);
    float _1232 = sdf_cell(param_3, _215, _1091);
    float x10 = mix(_1227, _1232, f.x);
    int3 param_4 = c + int3(0, 0, 1);
    float _1241 = sdf_cell(param_4, _215, _1091);
    int3 param_5 = c + int3(1, 0, 1);
    float _1246 = sdf_cell(param_5, _215, _1091);
    float x01 = mix(_1241, _1246, f.x);
    int3 param_6 = c + int3(0, 1, 1);
    float _1255 = sdf_cell(param_6, _215, _1091);
    int3 param_7 = c + int3(1);
    float _1260 = sdf_cell(param_7, _215, _1091);
    float x11 = mix(_1255, _1260, f.x);
    return mix(mix(x00, x10, f.y), mix(x01, x11, f.y), f.z);
}

static inline __attribute__((always_inline))
float3 to_world(thread const float4x4& m, thread const float3& p)
{
    return (m * float4(p, 1.0)).xyz;
}

static inline __attribute__((always_inline))
void count_moved(thread const int& p_point, thread const float3& p_now, constant Params& _215, device Moved& __restrict _356, constant Pass& pass)
{
    int stride = max((_215.counts.y / 65536), 1);
    if (spvSMod(p_point, stride) == 0)
    {
        int a = p_point / stride;
        float um = fast::max(distance(_356.anchors[a].xyz, p_now) * 1000000.0, 1.0);
        uint _376 = atomic_fetch_add_explicit((device atomic_uint*)&_356.moved[clamp(int(2.0 * log2(um)), 0, 47)], 1u, memory_order_relaxed);
        if ((pass.pad1 & 2) != 0)
        {
            _356.anchors[a] = float4(p_now, 1.0);
        }
    }
}

static inline __attribute__((always_inline))
int render_points(thread const int& i, device Groom& __restrict _186, constant Params& _215)
{
    int param = _215.groom_starts.z;
    int param_1 = i;
    return groom_int(param, param_1, _186);
}

static inline __attribute__((always_inline))
float strand_rank(thread const int& s)
{
    uint v = (uint(s) * 747796405u) + 2891336453u;
    uint w = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    w = (w >> 22u) ^ w;
    return float(w) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float4 follow(thread const int& i, device Groom& __restrict _186, constant Params& _215)
{
    return as_type<float4>(_186.groom[_215.groom_starts.x + i]);
}

static inline __attribute__((always_inline))
int4 bind_slots(thread const int& i, device Binding& __restrict _295)
{
    return int4(_295.binding[i]);
}

static inline __attribute__((always_inline))
float4 bind_bary(thread const int& i, constant Params& _215, device Binding& __restrict _295)
{
    return as_type<float4>(_295.binding[_215.counts.x + i]);
}

static inline __attribute__((always_inline))
float4 bind_rest(thread const int& i, constant Params& _215, device Binding& __restrict _295)
{
    return as_type<float4>(_295.binding[(_215.counts.x * 2) + i]);
}

static inline __attribute__((always_inline))
float4x4 triangle_frame(thread const float3& a, thread const float3& b, thread const float3& c, thread const float3& bary)
{
    float3 e = b - a;
    float3 n = cross(e, c - a);
    bool _418 = dot(e, e) < 9.9999996826552253889678874634872e-21;
    bool _427;
    if (!_418)
    {
        _427 = dot(n, n) < 1.0000000195414813782625560981111e-24;
    }
    else
    {
        _427 = _418;
    }
    if (_427)
    {
        return float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(float4(((a * bary.x) + (b * bary.y)) + (c * bary.z), 1.0)));
    }
    float3 x = fast::normalize(e);
    float3 z = fast::normalize(n);
    float3 y = cross(z, x);
    return float4x4(float4(float4(x, 0.0)), float4(float4(y, 0.0)), float4(float4(z, 0.0)), float4(float4(((a * bary.x) + (b * bary.y)) + (c * bary.z), 1.0)));
}

static inline __attribute__((always_inline))
float4 bind_pose(thread const int& i, constant Params& _215, device Binding& __restrict _295)
{
    return as_type<float4>(_295.binding[((_215.counts.x * 2) + _215.groom_starts2.z) + i]);
}

static inline __attribute__((always_inline))
float4x4 strand_xform(thread const int& p_strand, thread const float4x4& p_node, thread const float& p_frac, constant Params& _215, device Binding& __restrict _295)
{
    if (_215.bind_misc.x < 0.5)
    {
        return p_node;
    }
    int param = p_strand;
    int4 sl = bind_slots(param, _295);
    if (sl.w == 0)
    {
        return p_node;
    }
    int param_1 = p_strand;
    float3 bary = bind_bary(param_1, _215, _295).xyz;
    int param_2 = sl.x;
    int param_3 = sl.y;
    int param_4 = sl.z;
    float3 param_5 = bind_rest(param_2, _215, _295).xyz;
    float3 param_6 = bind_rest(param_3, _215, _295).xyz;
    float3 param_7 = bind_rest(param_4, _215, _295).xyz;
    float3 param_8 = bary;
    float4x4 r = triangle_frame(param_5, param_6, param_7, param_8);
    int param_9 = sl.x * 2;
    int param_10 = (sl.x * 2) + 1;
    float3 a = mix(bind_pose(param_9, _215, _295).xyz, bind_pose(param_10, _215, _295).xyz, float3(p_frac));
    int param_11 = sl.y * 2;
    int param_12 = (sl.y * 2) + 1;
    float3 b = mix(bind_pose(param_11, _215, _295).xyz, bind_pose(param_12, _215, _295).xyz, float3(p_frac));
    int param_13 = sl.z * 2;
    int param_14 = (sl.z * 2) + 1;
    float3 c = mix(bind_pose(param_13, _215, _295).xyz, bind_pose(param_14, _215, _295).xyz, float3(p_frac));
    float3 param_15 = a;
    float3 param_16 = b;
    float3 param_17 = c;
    float3 param_18 = bary;
    float4x4 now = triangle_frame(param_15, param_16, param_17, param_18);
    float3x3 rt = transpose(float3x3(r[0].xyz, r[1].xyz, r[2].xyz));
    float4x4 r_inv = float4x4(float4(float4(rt[0], 0.0)), float4(float4(rt[1], 0.0)), float4(float4(rt[2], 0.0)), float4(float4(-(rt * r[3].xyz), 1.0)));
    return now * r_inv;
}

static inline __attribute__((always_inline))
bool skipped_by_cards(thread const int& s, device Groom& __restrict _186, constant Params& _215)
{
    bool _781 = _215.sdf_misc.w < 0.0;
    bool _787;
    if (_781)
    {
        _787 = s < card_first(_215);
    }
    else
    {
        _787 = _781;
    }
    bool _796;
    if (_787)
    {
        int param = s * 2;
        _796 = follow(param, _186, _215).w >= 0.0;
    }
    else
    {
        _796 = _787;
    }
    return _796;
}

static inline __attribute__((always_inline))
float3 rotate_between(thread const float3& a, thread const float3& b, thread const float3& v)
{
    float3 k = cross(a, b);
    float c = dot(a, b);
    if (c < (-0.999000012874603271484375))
    {
        return v;
    }
    return ((v * c) + cross(k, v)) + (k * (dot(k, v) / (1.0 + c)));
}

static inline __attribute__((always_inline))
float hash11(thread const float& x)
{
    return fract(sin(x * 12.98980045318603515625) * 43758.546875);
}

static inline __attribute__((always_inline))
float3 eddies(thread float3& q)
{
    float3 a = sin(((q.yzx * float3(1.7000000476837158203125, 1.89999997615814208984375, 2.099999904632568359375)) + (q.zxy * float3(2.2999999523162841796875, 2.900000095367431640625, 1.2999999523162841796875))) + float3(1.10000002384185791015625, 2.2999999523162841796875, 0.699999988079071044921875));
    q *= 2.309999942779541015625;
    float3 b = sin(((q.zxy * float3(1.2999999523162841796875, 2.2000000476837158203125, 1.60000002384185791015625)) + (q.yzx * float3(2.7000000476837158203125, 1.39999997615814208984375, 2.5))) + float3(0.4000000059604644775390625, 1.89999997615814208984375, 2.7999999523162841796875));
    return (a + (b * 0.5)) / float3(1.5);
}

static inline __attribute__((always_inline))
float4 vol_sample(thread const float3& q, constant Params& _215, device Vol& __restrict _1417)
{
    int g = int(_215.vol_misc.w);
    float3 u = ((q - _215.vol_origin.xyz) / float3(_215.vol_origin.w)) - float3(0.5);
    int3 c = int3(floor(u));
    float3 f = u - float3(c);
    float4 acc = float4(0.0);
    for (int k = 0; k < 8; k++)
    {
        int3 o = int3(k & 1, (k >> 1) & 1, k >> 2);
        int3 cc = c + o;
        bool _1377 = any(cc < int3(0));
        bool _1386;
        if (!_1377)
        {
            _1386 = any(cc >= int3(g));
        }
        else
        {
            _1386 = _1377;
        }
        if (_1386)
        {
            continue;
        }
        float3 wv = mix(float3(1.0) - f, f, float3(o));
        float w = (wv.x * wv.y) * wv.z;
        int3 param = cc;
        int i = vol_index(param, _215) * 4;
        acc += (float4(float(_1417.vol[i]), float(_1417.vol[i + 1]), float(_1417.vol[i + 2]), float(_1417.vol[i + 3])) * w);
    }
    acc /= float4(1024.0);
    float3 _1454;
    if (acc.x > 9.9999997473787516355514526367188e-05)
    {
        _1454 = acc.yzw / float3(acc.x);
    }
    else
    {
        _1454 = float3(0.0);
    }
    return float4(acc.x, _1454);
}

static inline __attribute__((always_inline))
float vol_rest(thread const int& i, device Groom& __restrict _186, constant Params& _215)
{
    int param = _215.groom_starts2.y;
    int param_1 = i;
    return as_type<float>(groom_int(param, param_1, _186));
}

static inline __attribute__((always_inline))
float vol_excess(thread const float3& q, device Groom& __restrict _186, constant Params& _215, device Vol& __restrict _1417)
{
    int g = int(_215.vol_misc.w);
    float3 u = ((q - _215.vol_origin.xyz) / float3(_215.vol_origin.w)) - float3(0.5);
    int3 c = int3(floor(u));
    float3 f = u - float3(c);
    float cur = 0.0;
    float rest_1 = 0.0;
    for (int k = 0; k < 8; k++)
    {
        int3 o = int3(k & 1, (k >> 1) & 1, k >> 2);
        int3 cc = c + o;
        bool _1522 = any(cc < int3(0));
        bool _1531;
        if (!_1522)
        {
            _1531 = any(cc >= int3(g));
        }
        else
        {
            _1531 = _1522;
        }
        if (_1531)
        {
            continue;
        }
        float3 wv = mix(float3(1.0) - f, f, float3(o));
        float w = (wv.x * wv.y) * wv.z;
        int3 param = cc;
        int i = vol_index(param, _215);
        cur += ((w * float(_1417.vol[i * 4])) / 1024.0);
        int param_1 = i;
        rest_1 += (w * vol_rest(param_1, _186, _215));
    }
    return fast::max(cur - fast::max(rest_1, 0.5 * _215.vol_misc.z), 0.0) / fast::max(_215.vol_misc.z, 0.001000000047497451305389404296875);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Pass& pass [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<float2, 1024> sort_block;
    int id = int(gl_GlobalInvocationID.x);
    int slot_points = int((*spvDescriptorSet0.m_215).inertia.z + 0.5);
    bool _2079 = pass.mode >= 14;
    float4 slot_u;
    float4 slot_c;
    float4 slot_l;
    float4 slot_v;
    bool _2086;
    if (_2079)
    {
        _2086 = pass.mode <= 19;
    }
    else
    {
        _2086 = _2079;
    }
    if (_2086)
    {
        int n = int((*spvDescriptorSet0.m_215).dom_misc.x);
        int cells = n * n;
        int slot = clamp(pass.pad1, 0, 3);
        slot_c = (*spvDescriptorSet0.m_215).dom_slot[slot * 4];
        slot_u = (*spvDescriptorSet0.m_215).dom_slot[(slot * 4) + 1];
        slot_v = (*spvDescriptorSet0.m_215).dom_slot[(slot * 4) + 2];
        slot_l = (*spvDescriptorSet0.m_215).dom_slot[(slot * 4) + 3];
        int depth_base = (slot * cells) * 2;
        if (pass.mode == 14)
        {
            if (id < cells)
            {
                (*spvDescriptorSet0.m_1994).dom_depth[depth_base + id] = 2130706432u;
                (*spvDescriptorSet0.m_1994).dom_depth[(depth_base + cells) + id] = 2130706432u;
                (*spvDescriptorSet0.m_2039).dom_accum[((slot * cells) + id) * 3] = 0;
                (*spvDescriptorSet0.m_2039).dom_accum[(((slot * cells) + id) * 3) + 1] = 0;
                (*spvDescriptorSet0.m_2039).dom_accum[(((slot * cells) + id) * 3) + 2] = 0;
            }
        }
        else
        {
            bool _2172 = pass.mode == 15;
            bool _2179;
            if (!_2172)
            {
                _2179 = pass.mode == 18;
            }
            else
            {
                _2179 = _2172;
            }
            if (_2179)
            {
                if (id < pass.count)
                {
                    int param = pass.first + id;
                    int s = ranked(param, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
                    int param_1 = s;
                    if (((*spvDescriptorSet0.m_215).sdf_misc.w < 0.0) == is_card_strand(param_1, (*spvDescriptorSet0.m_215)))
                    {
                        int param_2 = s;
                        int param_3 = slot;
                        bool param_4 = pass.mode == 18;
                        dom_strand(param_2, param_3, param_4, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), slot_u, slot_c, slot_l, slot_v, (*spvDescriptorSet0.m_1789), (*spvDescriptorSet0.m_1994), (*spvDescriptorSet0.m_2039));
                    }
                }
            }
            else
            {
                if (pass.mode == 16)
                {
                    if (id < cells)
                    {
                        float2 uv = ((float2(float(spvSMod(id, n)), float(id / n)) + float2(0.5)) / float2(float(n))) - float2(0.5);
                        float3 o;
                        float3 dir;
                        float t0;
                        if (dom_local(slot_u))
                        {
                            o = dom_light_pos(slot_c, slot_l);
                            dir = fast::normalize((-slot_l.xyz) + (((slot_u.xyz * uv.x) + (slot_v.xyz * uv.y)) * (2.0 * slot_v.w)));
                            t0 = slot_l.w - slot_c.w;
                        }
                        else
                        {
                            o = (slot_c.xyz + (((slot_u.xyz * uv.x) + (slot_v.xyz * uv.y)) * (2.0 * slot_c.w))) + (slot_l.xyz * slot_c.w);
                            dir = -slot_l.xyz;
                            t0 = 0.0;
                        }
                        float nearest = as_type<float>(2130706432u);
                        for (int k = 0; k < (*spvDescriptorSet0.m_215).counts.w; k++)
                        {
                            float3 oc = o - (*spvDescriptorSet0.m_215).spheres[k].xyz;
                            float b = dot(oc, dir);
                            float disc = (b * b) - (dot(oc, oc) - ((*spvDescriptorSet0.m_215).spheres[k].w * (*spvDescriptorSet0.m_215).spheres[k].w));
                            if (disc > 0.0)
                            {
                                float t = (-b) - sqrt(disc);
                                if (t > 0.0)
                                {
                                    nearest = fast::min(nearest, fast::max(t - t0, 0.0));
                                }
                            }
                        }
                        (*spvDescriptorSet0.m_1994).dom_depth[(depth_base + cells) + id] = as_type<uint>(nearest);
                    }
                }
                else
                {
                    if (pass.mode == 17)
                    {
                        if (id < (*spvDescriptorSet0.m_215).sdf_dims.w)
                        {
                            float3 param_5 = (*spvDescriptorSet0.m_1161).tris[id * 3].xyz;
                            float3 a = dom_map(param_5, (*spvDescriptorSet0.m_215), slot_u, slot_c, slot_l, slot_v);
                            float3 param_6 = (*spvDescriptorSet0.m_1161).tris[(id * 3) + 1].xyz;
                            float3 b_1 = dom_map(param_6, (*spvDescriptorSet0.m_215), slot_u, slot_c, slot_l, slot_v);
                            float3 param_7 = (*spvDescriptorSet0.m_1161).tris[(id * 3) + 2].xyz;
                            float3 c = dom_map(param_7, (*spvDescriptorSet0.m_215), slot_u, slot_c, slot_l, slot_v);
                            int2 lo = max(int2(ceil(fast::min(a.xy, fast::min(b_1.xy, c.xy)))), int2(0));
                            int2 hi = min(int2(floor(fast::max(a.xy, fast::max(b_1.xy, c.xy)))), int2(n - 1));
                            hi = min(hi, (lo + int2(63)));
                            float area = ((b_1.x - a.x) * (c.y - a.y)) - ((b_1.y - a.y) * (c.x - a.x));
                            if (abs(area) > 9.9999999392252902907785028219223e-09)
                            {
                                for (int y = lo.y; y <= hi.y; y++)
                                {
                                    for (int x = lo.x; x <= hi.x; x++)
                                    {
                                        float2 q = float2(float(x), float(y));
                                        float w0 = (((b_1.x - q.x) * (c.y - q.y)) - ((b_1.y - q.y) * (c.x - q.x))) / area;
                                        float w1 = (((c.x - q.x) * (a.y - q.y)) - ((c.y - q.y) * (a.x - q.x))) / area;
                                        float w2 = (1.0 - w0) - w1;
                                        if (((w0 >= 0.0) && (w1 >= 0.0)) && (w2 >= 0.0))
                                        {
                                            uint _2596 = atomic_fetch_min_explicit((device atomic_uint*)&(*spvDescriptorSet0.m_1994).dom_depth[((depth_base + cells) + (y * n)) + x], as_type<uint>(((w0 * a.z) + (w1 * b_1.z)) + (w2 * c.z)), memory_order_relaxed);
                                        }
                                    }
                                }
                            }
                        }
                    }
                    else
                    {
                        if (pass.mode == 19)
                        {
                            if (id < cells)
                            {
                                int2 c_1 = int2(spvSMod(id, n), id / n);
                                int ai = ((slot * cells) + id) * 3;
                                float c1 = float((*spvDescriptorSet0.m_2039).dom_accum[ai]) / 65536.0;
                                float c2 = c1 + (float((*spvDescriptorSet0.m_2039).dom_accum[ai + 1]) / 65536.0);
                                float c3 = c2 + (float((*spvDescriptorSet0.m_2039).dom_accum[ai + 2]) / 65536.0);
                                uint front = (*spvDescriptorSet0.m_1994).dom_depth[depth_base + id];
                                int2 at = c_1 + int2(0, slot * n);
                                float _2671;
                                if (front == 2130706432u)
                                {
                                    _2671 = 1000000000.0;
                                }
                                else
                                {
                                    _2671 = as_type<float>(front);
                                }
                                spvDescriptorSet0.dom_image.write(float4(_2671, c1, c2, c3), uint2(at));
                                uint opaque = (*spvDescriptorSet0.m_1994).dom_depth[(depth_base + cells) + id];
                                float _2698;
                                if (opaque == 2130706432u)
                                {
                                    _2698 = 1000000000.0;
                                }
                                else
                                {
                                    _2698 = as_type<float>(opaque);
                                }
                                spvDescriptorSet0.dom_image.write(float4(_2698, 0.0, 0.0, 0.0), uint2((at + int2(n, 0))));
                            }
                        }
                    }
                }
            }
        }
        return;
    }
    bool _2710 = pass.mode >= 20;
    bool _2716;
    if (_2710)
    {
        _2716 = pass.mode <= 23;
    }
    else
    {
        _2716 = _2710;
    }
    if (_2716)
    {
        float r = (*spvDescriptorSet0.m_215).coll_misc.x;
        int buckets = int((*spvDescriptorSet0.m_215).coll_misc.y);
        float cell = 2.0 * r;
        if (pass.mode == 20)
        {
            if (id < buckets)
            {
                (*spvDescriptorSet0.m_2742).coll_cells[id * 9] = 0;
            }
            return;
        }
        if (id >= pass.count)
        {
            return;
        }
        int param_8 = ((*spvDescriptorSet0.m_215).counts.x * 2) + id;
        id = ranked(param_8, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        int param_9 = id;
        int s_1 = point_strand(param_9, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        int param_10 = s_1;
        int local_i = id - strands(param_10, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x;
        if (pass.mode == 23)
        {
            float4 d = (*spvDescriptorSet0.m_2782).coll_delta[id];
            bool _2787 = local_i >= 2;
            bool _2796;
            if (_2787)
            {
                _2796 = dot(d.xyz, d.xyz) > 0.0;
            }
            else
            {
                _2796 = _2787;
            }
            if (_2796)
            {
                float4 _2803 = (*spvDescriptorSet0.m_1789).pos[id];
                float3 _2805 = _2803.xyz + d.xyz;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[id])[0u] = _2805.x;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[id])[1u] = _2805.y;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[id])[2u] = _2805.z;
            }
            (*spvDescriptorSet0.m_2782).coll_delta[id] = float4(0.0);
            return;
        }
        if (local_i < 1)
        {
            return;
        }
        float3 p = (*spvDescriptorSet0.m_1789).pos[id].xyz;
        int3 c_2 = int3(floor(p / float3(cell)));
        if (pass.mode == 21)
        {
            int3 param_11 = c_2;
            int param_12 = buckets;
            int b_2 = coll_hash(param_11, param_12) * 9;
            int _2848 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_2742).coll_cells[b_2], 1, memory_order_relaxed);
            int slot_1 = _2848;
            if (slot_1 < 8)
            {
                (*spvDescriptorSet0.m_2742).coll_cells[(b_2 + 1) + slot_1] = id;
            }
            return;
        }
        if (local_i < 2)
        {
            return;
        }
        float3 corr = float3(0.0);
        int touching = 0;
        float3 v = p - (*spvDescriptorSet0.m_2872).prev[id].xyz;
        float3 slide = float3(0.0);
        for (int k_1 = 0; k_1 < 27; k_1++)
        {
            int3 cc = (c_2 + int3(spvSMod(k_1, 3), spvSMod(k_1 / 3, 3), k_1 / 9)) - int3(1);
            int3 param_13 = cc;
            int param_14 = buckets;
            int b_3 = coll_hash(param_13, param_14) * 9;
            int nb = min((*spvDescriptorSet0.m_2742).coll_cells[b_3], 8);
            for (int j = 0; j < nb; j++)
            {
                int o_1 = (*spvDescriptorSet0.m_2742).coll_cells[(b_3 + 1) + j];
                int param_15 = o_1;
                if (point_strand(param_15, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)) == s_1)
                {
                    continue;
                }
                float3 q_1 = (*spvDescriptorSet0.m_1789).pos[o_1].xyz;
                float3 d_1 = p - q_1;
                float dist2 = dot(d_1, d_1);
                if ((dist2 >= ((4.0 * r) * r)) || (dist2 < 9.9999998245167004418121337039338e-15))
                {
                    continue;
                }
                float dist = sqrt(dist2);
                float3 nrm = d_1 / float3(dist);
                corr += (nrm * (0.5 * ((2.0 * r) - dist)));
                float3 rel = v - (q_1 - (*spvDescriptorSet0.m_2872).prev[o_1].xyz);
                slide += (rel - (nrm * dot(rel, nrm)));
                touching++;
            }
        }
        if (touching > 0)
        {
            corr *= ((*spvDescriptorSet0.m_215).coll_misc.w / float(touching));
            corr -= ((slide * (*spvDescriptorSet0.m_215).coll_misc.z) / float3(float(touching)));
            (*spvDescriptorSet0.m_2782).coll_delta[id] = float4(corr, 0.0);
        }
        return;
    }
    if (pass.mode == 12)
    {
        int g = int((*spvDescriptorSet0.m_215).vol_misc.w);
        if (id < (((g * g) * g) * 4))
        {
            (*spvDescriptorSet0.m_1417).vol[id] = 0;
        }
        return;
    }
    if (pass.mode == 13)
    {
        if (id >= pass.count)
        {
            return;
        }
        int param_16 = pass.first + id;
        id = ranked(param_16, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        int g_1 = int((*spvDescriptorSet0.m_215).vol_misc.w);
        float4x4 to_groom = spvInverse4x4((*spvDescriptorSet0.m_215).xform_cur);
        float _3086;
        if ((*spvDescriptorSet0.m_215)._step.x > 0.0)
        {
            _3086 = 1.0 / (*spvDescriptorSet0.m_215)._step.x;
        }
        else
        {
            _3086 = 0.0;
        }
        float inv_dt = _3086;
        int param_17 = id;
        int first = strands(param_17, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x;
        int param_18 = id;
        int n_1 = strands(param_18, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y;
        for (int i = 1; i < n_1; i++)
        {
            float3 p_1 = (*spvDescriptorSet0.m_1789).pos[first + i].xyz;
            float3 v_1 = (p_1 - (*spvDescriptorSet0.m_2872).prev[first + i].xyz) * inv_dt;
            float3 u = (((to_groom * float4(p_1, 1.0)).xyz - (*spvDescriptorSet0.m_215).vol_origin.xyz) / float3((*spvDescriptorSet0.m_215).vol_origin.w)) - float3(0.5);
            int3 c_3 = int3(floor(u));
            float3 f = u - float3(c_3);
            for (int k_2 = 0; k_2 < 8; k_2++)
            {
                int3 o_2 = int3(k_2 & 1, (k_2 >> 1) & 1, k_2 >> 2);
                int3 cc_1 = c_3 + o_2;
                bool _3182 = any(cc_1 < int3(0));
                bool _3191;
                if (!_3182)
                {
                    _3191 = any(cc_1 >= int3(g_1));
                }
                else
                {
                    _3191 = _3182;
                }
                if (_3191)
                {
                    continue;
                }
                float3 wv = mix(float3(1.0) - f, f, float3(o_2));
                float w = (wv.x * wv.y) * wv.z;
                int3 param_19 = cc_1;
                int ci = vol_index(param_19, (*spvDescriptorSet0.m_215)) * 4;
                int _3222 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_1417).vol[ci], int(w * 1024.0), memory_order_relaxed);
                int _3232 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_1417).vol[ci + 1], int((w * v_1.x) * 1024.0), memory_order_relaxed);
                int _3242 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_1417).vol[ci + 2], int((w * v_1.y) * 1024.0), memory_order_relaxed);
                int _3252 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_1417).vol[ci + 3], int((w * v_1.z) * 1024.0), memory_order_relaxed);
            }
        }
        return;
    }
    if (pass.mode == 6)
    {
        if (id < sdf_cells((*spvDescriptorSet0.m_215)))
        {
            (*spvDescriptorSet0.m_1091).sdf[id] = 2130706432u;
            (*spvDescriptorSet0.m_1091).sdf[sdf_cells((*spvDescriptorSet0.m_215)) + id] = 4294967295u;
        }
        return;
    }
    bool _3278 = pass.mode == 7;
    bool _3285;
    if (!_3278)
    {
        _3285 = pass.mode == 9;
    }
    else
    {
        _3285 = _3278;
    }
    if (_3285)
    {
        if (id >= (*spvDescriptorSet0.m_215).sdf_dims.w)
        {
            return;
        }
        float3 a_1 = (*spvDescriptorSet0.m_1161).tris[id * 3].xyz;
        float3 b_4 = (*spvDescriptorSet0.m_1161).tris[(id * 3) + 1].xyz;
        float3 c_4 = (*spvDescriptorSet0.m_1161).tris[(id * 3) + 2].xyz;
        float cell_1 = (*spvDescriptorSet0.m_215).sdf_origin.w;
        int3 lo_1 = max(int3(floor(((fast::min(a_1, fast::min(b_4, c_4)) - float3(cell_1)) - (*spvDescriptorSet0.m_215).sdf_origin.xyz) / float3(cell_1))), int3(0));
        int3 hi_1 = min(int3(floor(((fast::max(a_1, fast::max(b_4, c_4)) + float3(cell_1)) - (*spvDescriptorSet0.m_215).sdf_origin.xyz) / float3(cell_1))), ((*spvDescriptorSet0.m_215).sdf_dims.xyz - int3(1)));
        for (int z = lo_1.z; z <= hi_1.z; z++)
        {
            for (int y_1 = lo_1.y; y_1 <= hi_1.y; y_1++)
            {
                for (int x_1 = lo_1.x; x_1 <= hi_1.x; x_1++)
                {
                    int3 param_20 = int3(x_1, y_1, z);
                    float3 p_2 = sdf_centre(param_20, (*spvDescriptorSet0.m_215));
                    float3 param_21 = p_2;
                    float3 param_22 = a_1;
                    float3 param_23 = b_4;
                    float3 param_24 = c_4;
                    uint key = as_type<uint>(length(p_2 - closest_on_triangle(param_21, param_22, param_23, param_24)));
                    int ci_1 = (((z * (*spvDescriptorSet0.m_215).sdf_dims.y) + y_1) * (*spvDescriptorSet0.m_215).sdf_dims.x) + x_1;
                    if (pass.mode == 7)
                    {
                        uint _3438 = atomic_fetch_min_explicit((device atomic_uint*)&(*spvDescriptorSet0.m_1091).sdf[ci_1], key, memory_order_relaxed);
                    }
                    else
                    {
                        if ((*spvDescriptorSet0.m_1091).sdf[ci_1] == key)
                        {
                            (*spvDescriptorSet0.m_1091).sdf[sdf_cells((*spvDescriptorSet0.m_215)) + ci_1] = uint(id);
                        }
                    }
                }
            }
        }
        return;
    }
    if (pass.mode == 10)
    {
        if (id >= sdf_cells((*spvDescriptorSet0.m_215)))
        {
            return;
        }
        int param_25 = id;
        int3 c_5 = sdf_coord(param_25, (*spvDescriptorSet0.m_215));
        int3 param_26 = c_5;
        float3 p_3 = sdf_centre(param_26, (*spvDescriptorSet0.m_215));
        uint best = (*spvDescriptorSet0.m_1091).sdf[sdf_cells((*spvDescriptorSet0.m_215)) + id];
        float _3489;
        if (best == 4294967295u)
        {
            _3489 = 3.0000000054977557577780399428115e+38;
        }
        else
        {
            float3 param_27 = p_3;
            int param_28 = int(best);
            _3489 = tri_distance(param_27, param_28, (*spvDescriptorSet0.m_1161));
        }
        float best_d = _3489;
        int k_3 = pass.pad1;
        for (int z_1 = -1; z_1 <= 1; z_1++)
        {
            for (int y_2 = -1; y_2 <= 1; y_2++)
            {
                for (int x_2 = -1; x_2 <= 1; x_2++)
                {
                    int3 n_2 = c_5 + (int3(x_2, y_2, z_1) * int3(k_3));
                    bool _3541 = any(n_2 < int3(0));
                    bool _3551;
                    if (!_3541)
                    {
                        _3551 = any(n_2 >= (*spvDescriptorSet0.m_215).sdf_dims.xyz);
                    }
                    else
                    {
                        _3551 = _3541;
                    }
                    if (_3551)
                    {
                        continue;
                    }
                    uint t_1 = (*spvDescriptorSet0.m_1091).sdf[(sdf_cells((*spvDescriptorSet0.m_215)) + (((n_2.z * (*spvDescriptorSet0.m_215).sdf_dims.y) + n_2.y) * (*spvDescriptorSet0.m_215).sdf_dims.x)) + n_2.x];
                    if ((t_1 == 4294967295u) || (t_1 == best))
                    {
                        continue;
                    }
                    float3 param_29 = p_3;
                    int param_30 = int(t_1);
                    float d_2 = tri_distance(param_29, param_30, (*spvDescriptorSet0.m_1161));
                    if (d_2 < best_d)
                    {
                        best_d = d_2;
                        best = t_1;
                    }
                }
            }
        }
        (*spvDescriptorSet0.m_1091).sdf[sdf_cells((*spvDescriptorSet0.m_215)) + id] = best;
        return;
    }
    if (pass.mode == 24)
    {
        int n_3 = int((*spvDescriptorSet0.m_215).cloth_misc.x + 0.5);
        if (id >= n_3)
        {
            return;
        }
        int w_1 = max(int((*spvDescriptorSet0.m_215).cloth_misc.y + 0.5), 1);
        int base = (int((*spvDescriptorSet0.m_215).cloth_misc.z + 0.5) + id) * 3;
        for (int k_4 = 0; k_4 < 3; k_4++)
        {
            int p_4 = ((device int*)&(*spvDescriptorSet0.m_3651).cloth_tris[id])[k_4];
            float3 q_2 = spvDescriptorSet0.cloth_image.read(uint2(int2(spvSMod(p_4, w_1), p_4 / w_1))).xyz;
            (*spvDescriptorSet0.m_1161).tris[base + k_4] = float4(((*spvDescriptorSet0.m_215).cloth_xform * float4(q_2, 1.0)).xyz, 2.0);
        }
        return;
    }
    if (pass.mode == 11)
    {
        if (id >= sdf_cells((*spvDescriptorSet0.m_215)))
        {
            return;
        }
        uint t_2 = (*spvDescriptorSet0.m_1091).sdf[sdf_cells((*spvDescriptorSet0.m_215)) + id];
        if (t_2 == 4294967295u)
        {
            (*spvDescriptorSet0.m_1091).sdf[id] = 2130706432u;
            return;
        }
        int param_31 = id;
        int3 param_32 = sdf_coord(param_31, (*spvDescriptorSet0.m_215));
        float3 p_5 = sdf_centre(param_32, (*spvDescriptorSet0.m_215));
        float3 a_2 = (*spvDescriptorSet0.m_1161).tris[t_2 * 3u].xyz;
        float3 b_5 = (*spvDescriptorSet0.m_1161).tris[(t_2 * 3u) + 1u].xyz;
        float3 c_6 = (*spvDescriptorSet0.m_1161).tris[(t_2 * 3u) + 2u].xyz;
        float3 param_33 = p_5;
        float3 param_34 = a_2;
        float3 param_35 = b_5;
        float3 param_36 = c_6;
        float3 q_3 = closest_on_triangle(param_33, param_34, param_35, param_36);
        float d_3 = length(p_5 - q_3);
        float3 n_4 = cross(b_5 - a_2, c_6 - a_2);
        float _3769;
        if (dot(p_5 - q_3, n_4) < 0.0)
        {
            _3769 = -d_3;
        }
        else
        {
            _3769 = d_3;
        }
        float sd = _3769;
        float _3783;
        if (((device float*)&(*spvDescriptorSet0.m_1161).tris[t_2 * 3u])[3u] > 1.5)
        {
            _3783 = sd - (*spvDescriptorSet0.m_215).cloth_misc.w;
        }
        else
        {
            _3783 = sd;
        }
        (*spvDescriptorSet0.m_1091).sdf[id] = as_type<uint>(_3783);
        return;
    }
    if (pass.mode == 8)
    {
        if (id >= pass.count)
        {
            return;
        }
        int param_37 = pass.first + id;
        id = ranked(param_37, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        int param_38 = id;
        int first_1 = strands(param_38, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x;
        int param_39 = id;
        int n_5 = strands(param_39, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y;
        int param_40 = id;
        float _3828;
        if (is_card_strand(param_40, (*spvDescriptorSet0.m_215)))
        {
            int param_41 = first_1;
            _3828 = rest(param_41, (*spvDescriptorSet0.m_186)).w;
        }
        else
        {
            _3828 = 0.0;
        }
        float card_margin = _3828;
        float3 lo_2 = (*spvDescriptorSet0.m_215).sdf_origin.xyz;
        float3 hi_2 = (*spvDescriptorSet0.m_215).sdf_origin.xyz + (float3((*spvDescriptorSet0.m_215).sdf_dims.xyz) * (*spvDescriptorSet0.m_215).sdf_origin.w);
        float h = 0.5 * (*spvDescriptorSet0.m_215).sdf_origin.w;
        for (int i_1 = 2; i_1 < n_5; i_1++)
        {
            float3 p_6 = (*spvDescriptorSet0.m_1789).pos[first_1 + i_1].xyz;
            bool _3876 = any(p_6 < lo_2);
            bool _3884;
            if (!_3876)
            {
                _3884 = any(p_6 > hi_2);
            }
            else
            {
                _3884 = _3876;
            }
            if (_3884)
            {
                continue;
            }
            float3 param_42 = p_6;
            float d_4 = sdf_at(param_42, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091));
            float margin = (*spvDescriptorSet0.m_215).sdf_misc.y + card_margin;
            if (d_4 >= margin)
            {
                continue;
            }
            float3 param_43 = p_6 + float3(h, 0.0, 0.0);
            float3 param_44 = p_6 - float3(h, 0.0, 0.0);
            float3 param_45 = p_6 + float3(0.0, h, 0.0);
            float3 param_46 = p_6 - float3(0.0, h, 0.0);
            float3 param_47 = p_6 + float3(0.0, 0.0, h);
            float3 param_48 = p_6 - float3(0.0, 0.0, h);
            float3 g_2 = float3(sdf_at(param_43, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091)) - sdf_at(param_44, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091)), sdf_at(param_45, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091)) - sdf_at(param_46, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091)), sdf_at(param_47, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091)) - sdf_at(param_48, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1091)));
            if (dot(g_2, g_2) < 9.9999999600419720025001879548654e-13)
            {
                continue;
            }
            p_6 += (fast::normalize(g_2) * (margin - d_4));
            (*spvDescriptorSet0.m_1789).pos[first_1 + i_1] = float4(p_6, ((device float*)&(*spvDescriptorSet0.m_1789).pos[first_1 + i_1])[3u]);
            (*spvDescriptorSet0.m_2872).prev[first_1 + i_1] = float4(p_6, 1.0);
        }
        return;
    }
    if (pass.mode == 4)
    {
        if (id >= pass.count)
        {
            return;
        }
        int _4002;
        if (pass.pad1 > 0)
        {
            _4002 = card_first((*spvDescriptorSet0.m_215)) + id;
        }
        else
        {
            int _4014;
            if (id < pass.active_now)
            {
                int param_49 = id;
                _4014 = ranked(param_49, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
            }
            else
            {
                _4014 = (*spvDescriptorSet0.m_215).counts.x;
            }
            _4002 = _4014;
        }
        int s_2 = _4002;
        float key_1 = 3.0000000054977557577780399428115e+38;
        bool _4029 = s_2 < (*spvDescriptorSet0.m_215).counts.x;
        bool _4037;
        if (_4029)
        {
            int param_50 = s_2;
            _4037 = strands(param_50, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y > 0;
        }
        else
        {
            _4037 = _4029;
        }
        if (_4037)
        {
            int param_51 = s_2;
            int param_52 = s_2;
            float3 mid = (*spvDescriptorSet0.m_1789).pos[strands(param_51, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x + (strands(param_52, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y / 2)].xyz;
            key_1 = ((*spvDescriptorSet0.m_215).world_to_view * float4(mid, 1.0)).z;
            int param_53 = s_2;
            if (is_card_strand(param_53, (*spvDescriptorSet0.m_215)))
            {
                key_1 -= 10000000.0;
            }
        }
        (*spvDescriptorSet0.m_4074).order[id] = float2(key_1, float(s_2));
        return;
    }
    if (pass.mode == 5)
    {
        if (id >= pass.count)
        {
            return;
        }
        int strides = int(pass.frac_prev + 0.5);
        int size = 1 << strides;
        int shortest = int(pass.frac + 0.5) >> (strides - 1);
        int base_1 = ((id & (~(shortest - 1))) << strides) | (id & (shortest - 1));
        bool ascending = (base_1 & pass.pad1) == 0;
        spvUnsafeArray<float2, 8> held;
        for (int i_2 = 0; i_2 < size; i_2++)
        {
            held[i_2] = (*spvDescriptorSet0.m_4074).order[base_1 + (i_2 * shortest)];
        }
        int _4157 = size >> 1;
        for (int j_1 = _4157; j_1 > 0; j_1 = j_1 >> 1)
        {
            for (int i_3 = 0; i_3 < size; i_3++)
            {
                if ((i_3 & j_1) != 0)
                {
                    continue;
                }
                float2 a_3 = held[i_3];
                float2 b_6 = held[i_3 | j_1];
                if ((a_3.x > b_6.x) == ascending)
                {
                    held[i_3] = b_6;
                    held[i_3 | j_1] = a_3;
                }
            }
        }
        for (int i_4 = 0; i_4 < size; i_4++)
        {
            (*spvDescriptorSet0.m_4074).order[base_1 + (i_4 * shortest)] = held[i_4];
        }
        return;
    }
    if (pass.mode == 25)
    {
        int base_2 = int(gl_WorkGroupID.x) * 1024;
        int me = int(gl_LocalInvocationID.x);
        int size_1 = min(1024, pass.count);
        float2 _4274;
        for (int i_5 = me; i_5 < 1024; i_5 += 64)
        {
            if ((base_2 + i_5) < pass.count)
            {
                _4274 = (*spvDescriptorSet0.m_4074).order[base_2 + i_5];
            }
            else
            {
                _4274 = float2(0.0);
            }
            sort_block[i_5] = _4274;
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
        int _4294;
        if (pass.pad1 > 0)
        {
            _4294 = pass.pad1;
        }
        else
        {
            _4294 = 2;
        }
        bool _4309;
        int k_5 = _4294;
        for (;;)
        {
            if (pass.pad1 > 0)
            {
                _4309 = k_5 == pass.pad1;
            }
            else
            {
                _4309 = k_5 <= size_1;
            }
            if (_4309)
            {
                int _4325 = min(k_5, size_1) >> 1;
                for (int j_2 = _4325; j_2 > 0; j_2 = j_2 >> 1)
                {
                    for (int t_3 = me; t_3 < (size_1 / 2); t_3 += 64)
                    {
                        int i_6 = ((t_3 & (~(j_2 - 1))) << 1) | (t_3 & (j_2 - 1));
                        bool ascending_1 = ((base_2 + i_6) & k_5) == 0;
                        float2 a_4 = sort_block[i_6];
                        float2 b_7 = sort_block[i_6 | j_2];
                        if ((a_4.x > b_7.x) == ascending_1)
                        {
                            sort_block[i_6] = b_7;
                            sort_block[i_6 | j_2] = a_4;
                        }
                    }
                    threadgroup_barrier(mem_flags::mem_threadgroup);
                }
                k_5 = k_5 << 1;
                continue;
            }
            else
            {
                break;
            }
        }
        for (int i_7 = me; i_7 < 1024; i_7 += 64)
        {
            if ((base_2 + i_7) < pass.count)
            {
                (*spvDescriptorSet0.m_4074).order[base_2 + i_7] = sort_block[i_7];
            }
        }
        return;
    }
    if (pass.mode == 2)
    {
        int w_2 = max((*spvDescriptorSet0.m_215).counts.z, 1);
        bool history = (pass.pad1 & 1) != 0;
        if (slot_points <= 0)
        {
            if (id >= (*spvDescriptorSet0.m_215).counts.y)
            {
                return;
            }
            float4x4 param_54 = (*spvDescriptorSet0.m_215).world_to_out;
            float3 param_55 = (*spvDescriptorSet0.m_1789).pos[id].xyz;
            float3 o_3 = to_world(param_54, param_55);
            float3 _4460;
            if (history)
            {
                _4460 = (*spvDescriptorSet0.m_4466).last[id].xyz;
            }
            else
            {
                _4460 = o_3;
            }
            float3 before = _4460;
            int param_56 = id;
            float3 param_57 = o_3;
            count_moved(param_56, param_57, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_356), pass);
            (*spvDescriptorSet0.m_4466).last[id] = float4(o_3, 1.0);
            spvDescriptorSet0.out_image.write(float4(o_3, 1.0), uint2(int2(spvSMod(id, w_2), id / w_2)));
            spvDescriptorSet0.prev_image.write(float4(before, 1.0), uint2(int2(spvSMod(id, w_2), id / w_2)));
            return;
        }
        if (id >= (pass.count * slot_points))
        {
            return;
        }
        if ((id / slot_points) >= pass.active_now)
        {
            spvDescriptorSet0.out_image.write(float4(0.0, 0.0, 0.0, -1.0), uint2(int2(spvSMod(id, w_2), id / w_2)));
            spvDescriptorSet0.prev_image.write(float4(0.0, 0.0, 0.0, -1.0), uint2(int2(spvSMod(id, w_2), id / w_2)));
            return;
        }
        int strand = int(((device float*)&(*spvDescriptorSet0.m_4074).order[id / slot_points])[1u] + 0.5);
        int k_6 = spvSMod(id, slot_points);
        int param_58 = strand;
        int sn = strands(param_58, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y;
        int param_59 = (strand * 2) + 1;
        int rn = render_points(param_59, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        int param_60 = strand * 2;
        int ri = render_points(param_60, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)) + clamp(k_6, 0, max((rn - 1), 0));
        int param_61 = ((*spvDescriptorSet0.m_215).counts.x * 2) + ri;
        int local_k = clamp(render_points(param_61, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)), 0, max((sn - 1), 0));
        int param_62 = strand;
        int sp = strands(param_62, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x + local_k;
        float _4608;
        if (k_6 < rn)
        {
            _4608 = float(local_k) / float(max((sn - 1), 1));
        }
        else
        {
            _4608 = -1.0;
        }
        float along = _4608;
        bool _4621 = along >= 0.0;
        bool _4627;
        if (_4621)
        {
            int param_63 = strand;
            _4627 = is_card_strand(param_63, (*spvDescriptorSet0.m_215));
        }
        else
        {
            _4627 = _4621;
        }
        if (_4627)
        {
            along += (4.0 + (8.0 * floor((fast::clamp(((device float*)&(*spvDescriptorSet0.m_1789).pos[sp])[3u], 0.0, 8.0) * 64.0) + 0.5)));
        }
        else
        {
            bool _4645 = along >= 0.0;
            bool _4654;
            if (_4645)
            {
                int param_64 = strand;
                _4654 = strand_rank(param_64) >= (*spvDescriptorSet0.m_215).air.w;
            }
            else
            {
                _4654 = _4645;
            }
            if (_4654)
            {
                along += 2.0;
            }
        }
        float4x4 param_65 = (*spvDescriptorSet0.m_215).world_to_out;
        float3 param_66 = (*spvDescriptorSet0.m_1789).pos[sp].xyz;
        float3 o_4 = to_world(param_65, param_66);
        float3 before_1 = o_4;
        if (k_6 < rn)
        {
            bool _4688;
            if (history)
            {
                int param_67 = (*spvDescriptorSet0.m_215).counts.x + strand;
                _4688 = ranked(param_67, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)) < pass.active_last;
            }
            else
            {
                _4688 = history;
            }
            float3 _4689;
            if (_4688)
            {
                _4689 = (*spvDescriptorSet0.m_4466).last[sp].xyz;
            }
            else
            {
                _4689 = o_4;
            }
            before_1 = _4689;
            int param_68 = sp;
            float3 param_69 = o_4;
            count_moved(param_68, param_69, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_356), pass);
            (*spvDescriptorSet0.m_4466).last[sp] = float4(o_4, 1.0);
        }
        spvDescriptorSet0.out_image.write(float4(o_4, along), uint2(int2(spvSMod(id, w_2), id / w_2)));
        float _4729;
        if ((*spvDescriptorSet0.m_215).sdf_misc.w != 0.0)
        {
            int param_70 = strand;
            int param_71 = strands(param_70, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x;
            _4729 = rest(param_71, (*spvDescriptorSet0.m_186)).w;
        }
        else
        {
            _4729 = 0.0;
        }
        float clump = _4729;
        int param_72 = strand;
        float _4753;
        if (is_card_strand(param_72, (*spvDescriptorSet0.m_215)))
        {
            _4753 = (-2.0) - float(strand - card_first((*spvDescriptorSet0.m_215)));
        }
        else
        {
            _4753 = along + (8.0 * clump);
        }
        spvDescriptorSet0.prev_image.write(float4(before_1, _4753), uint2(int2(spvSMod(id, w_2), id / w_2)));
        return;
    }
    if (id >= pass.count)
    {
        return;
    }
    int param_73 = pass.first + id;
    id = ranked(param_73, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
    int param_74 = id;
    int first_2 = strands(param_74, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x;
    int param_75 = id;
    int n_6 = strands(param_75, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y;
    if (n_6 <= 0)
    {
        return;
    }
    int param_76 = id * 2;
    bool is_guide = follow(param_76, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).w < 0.0;
    int param_77 = id;
    float _4812;
    if (is_card_strand(param_77, (*spvDescriptorSet0.m_215)))
    {
        int param_78 = first_2;
        _4812 = rest(param_78, (*spvDescriptorSet0.m_186)).w;
    }
    else
    {
        _4812 = 0.0;
    }
    float card_margin_1 = _4812;
    if (pass.mode == 1)
    {
        int param_79 = id;
        float4x4 param_80 = (*spvDescriptorSet0.m_215).xform_cur;
        float param_81 = 1.0;
        float4x4 mr = strand_xform(param_79, param_80, param_81, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_295));
        for (int i_8 = 0; i_8 < n_6; i_8++)
        {
            int param_82 = first_2 + i_8;
            float4x4 param_83 = mr;
            float3 param_84 = rest(param_82, (*spvDescriptorSet0.m_186)).xyz;
            float3 p_7 = to_world(param_83, param_84);
            (*spvDescriptorSet0.m_1789).pos[first_2 + i_8] = float4(p_7, 1.0);
            (*spvDescriptorSet0.m_2872).prev[first_2 + i_8] = float4(p_7, 1.0);
        }
        return;
    }
    float4x4 _4897 = float4x4((*spvDescriptorSet0.m_215).xform_cur[0] - (*spvDescriptorSet0.m_215).xform_prev[0], (*spvDescriptorSet0.m_215).xform_cur[1] - (*spvDescriptorSet0.m_215).xform_prev[1], (*spvDescriptorSet0.m_215).xform_cur[2] - (*spvDescriptorSet0.m_215).xform_prev[2], (*spvDescriptorSet0.m_215).xform_cur[3] - (*spvDescriptorSet0.m_215).xform_prev[3]) * pass.frac;
    float4x4 node_m = float4x4((*spvDescriptorSet0.m_215).xform_prev[0] + _4897[0], (*spvDescriptorSet0.m_215).xform_prev[1] + _4897[1], (*spvDescriptorSet0.m_215).xform_prev[2] + _4897[2], (*spvDescriptorSet0.m_215).xform_prev[3] + _4897[3]);
    float3x3 node_basis = float3x3(node_m[0].xyz, node_m[1].xyz, node_m[2].xyz);
    int param_85 = id;
    float4x4 param_86 = node_m;
    float param_87 = pass.frac;
    float4x4 m = strand_xform(param_85, param_86, param_87, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_295));
    float3x3 basis = float3x3(m[0].xyz, m[1].xyz, m[2].xyz);
    if (pass.mode == 3)
    {
        bool _4950;
        if (!is_guide)
        {
            int param_88 = id;
            _4950 = skipped_by_cards(param_88, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        }
        else
        {
            _4950 = is_guide;
        }
        if (_4950)
        {
            return;
        }
        int param_89 = id * 2;
        float4 gi = follow(param_89, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        int param_90 = (id * 2) + 1;
        float4 gw = follow(param_90, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215));
        float clump_1 = (*spvDescriptorSet0.m_215).sdf_misc.z;
        spvUnsafeArray<float4x4, 3> gm;
        float4x4 _4984;
        for (int c_7 = 0; c_7 < 3; c_7++)
        {
            if (gw[c_7] > 0.0)
            {
                int param_91 = int(gi[c_7] + 0.5);
                float4x4 param_92 = node_m;
                float param_93 = pass.frac;
                _4984 = strand_xform(param_91, param_92, param_93, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_295));
            }
            else
            {
                _4984 = node_m;
            }
            gm[c_7] = _4984;
        }
        spvUnsafeArray<float3, 3> g_now;
        spvUnsafeArray<float3, 3> g_rest;
        int _5109;
        float _5352;
        for (int i_9 = 0; i_9 < n_6; i_9++)
        {
            float t_4 = float(i_9) / float(max((n_6 - 1), 1));
            float keep = 1.0 - (clump_1 * smoothstep(0.0, 0.300000011920928955078125, t_4));
            int param_94 = first_2 + i_9;
            float4x4 param_95 = m;
            float3 param_96 = rest(param_94, (*spvDescriptorSet0.m_186)).xyz;
            float3 own = to_world(param_95, param_96);
            float3 p_8 = float3(0.0);
            for (int c_8 = 0; c_8 < 3; c_8++)
            {
                g_now[c_8] = float3(0.0);
                g_rest[c_8] = float3(0.0);
                float w_3 = gw[c_8];
                if (w_3 <= 0.0)
                {
                    continue;
                }
                int g_3 = int(gi[c_8] + 0.5);
                int param_97 = g_3;
                int gf = strands(param_97, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).x;
                int param_98 = g_3;
                int gn = strands(param_98, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215)).y;
                float fi = t_4 * float(gn - 1);
                int i0 = min(int(fi), (gn - 1));
                int i1 = min((i0 + 1), (gn - 1));
                float f_1 = fi - float(i0);
                if (i0 == i1)
                {
                    _5109 = max((i0 - 1), 0);
                }
                else
                {
                    _5109 = i0;
                }
                int s0 = _5109;
                float3 gp = mix((*spvDescriptorSet0.m_1789).pos[gf + i0].xyz, (*spvDescriptorSet0.m_1789).pos[gf + i1].xyz, float3(f_1));
                int param_99 = gf + i0;
                int param_100 = gf + i1;
                float4x4 param_101 = gm[c_8];
                float3 param_102 = mix(rest(param_99, (*spvDescriptorSet0.m_186)).xyz, rest(param_100, (*spvDescriptorSet0.m_186)).xyz, float3(f_1));
                float3 gr = to_world(param_101, param_102);
                float3 d_cur = (*spvDescriptorSet0.m_1789).pos[gf + i1].xyz - (*spvDescriptorSet0.m_1789).pos[gf + s0].xyz;
                int param_103 = gf + i1;
                int param_104 = gf + s0;
                float3 d_rest = float3x3(gm[c_8][0].xyz, gm[c_8][1].xyz, gm[c_8][2].xyz) * (rest(param_103, (*spvDescriptorSet0.m_186)).xyz - rest(param_104, (*spvDescriptorSet0.m_186)).xyz);
                g_now[c_8] = gp;
                g_rest[c_8] = gr;
                float3 off = (own - gr) * keep;
                bool _5210 = dot(d_cur, d_cur) > 9.9999998245167004418121337039338e-15;
                bool _5217;
                if (_5210)
                {
                    _5217 = dot(d_rest, d_rest) > 9.9999998245167004418121337039338e-15;
                }
                else
                {
                    _5217 = _5210;
                }
                if (_5217)
                {
                    float3 param_105 = fast::normalize(d_rest);
                    float3 param_106 = fast::normalize(d_cur);
                    float3 param_107 = off;
                    off = rotate_between(param_105, param_106, param_107);
                }
                p_8 += ((gp + off) * w_3);
            }
            if (i_9 == 0)
            {
                p_8 = own;
            }
            for (int s_3 = 0; s_3 < (*spvDescriptorSet0.m_215).counts.w; s_3++)
            {
                float3 d_5 = p_8 - (*spvDescriptorSet0.m_215).spheres[s_3].xyz;
                float r_1 = ((*spvDescriptorSet0.m_215).spheres[s_3].w + (*spvDescriptorSet0.m_215).misc.y) + card_margin_1;
                float l2 = dot(d_5, d_5);
                if ((l2 < (r_1 * r_1)) && (l2 > 9.9999998245167004418121337039338e-15))
                {
                    p_8 = (*spvDescriptorSet0.m_215).spheres[s_3].xyz + (d_5 * (r_1 / sqrt(l2)));
                }
            }
            float fan = 1.0;
            int param_108 = id;
            if (is_card_strand(param_108, (*spvDescriptorSet0.m_215)))
            {
                float d_now = 0.0;
                float d_rest_1 = 0.0;
                for (int c_9 = 0; c_9 < 3; c_9++)
                {
                    int e = spvSMod(c_9 + 1, 3);
                    bool _5319 = gw[c_9] > 0.0;
                    bool _5326;
                    if (_5319)
                    {
                        _5326 = gw[e] > 0.0;
                    }
                    else
                    {
                        _5326 = _5319;
                    }
                    if (_5326)
                    {
                        d_now += distance(g_now[c_9], g_now[e]);
                        d_rest_1 += distance(g_rest[c_9], g_rest[e]);
                    }
                }
                if (d_rest_1 > 9.9999997473787516355514526367188e-06)
                {
                    _5352 = fast::clamp(d_now / d_rest_1, 0.5, 4.0);
                }
                else
                {
                    _5352 = 1.0;
                }
                fan = _5352;
            }
            (*spvDescriptorSet0.m_1789).pos[first_2 + i_9] = float4(p_8, fan);
        }
        return;
    }
    if (!is_guide)
    {
        return;
    }
    float dt = (*spvDescriptorSet0.m_215)._step.x;
    float _5385;
    if (dt > 0.0)
    {
        _5385 = 1.0 / dt;
    }
    else
    {
        _5385 = 0.0;
    }
    float inv_dt_1 = _5385;
    float3 old0 = (*spvDescriptorSet0.m_1789).pos[first_2].xyz;
    int param_109 = first_2;
    float4x4 param_110 = m;
    float3 param_111 = rest(param_109, (*spvDescriptorSet0.m_186)).xyz;
    float3 new0 = to_world(param_110, param_111);
    (*spvDescriptorSet0.m_2872).prev[first_2] = float4(old0, 1.0);
    (*spvDescriptorSet0.m_1789).pos[first_2] = float4(new0, 1.0);
    if (n_6 < 2)
    {
        return;
    }
    float3 old1 = (*spvDescriptorSet0.m_1789).pos[first_2 + 1].xyz;
    float3 oldold1 = (*spvDescriptorSet0.m_2872).prev[first_2 + 1].xyz;
    int param_112 = first_2 + 1;
    float4x4 param_113 = m;
    float3 param_114 = rest(param_112, (*spvDescriptorSet0.m_186)).xyz;
    float3 new1 = to_world(param_113, param_114);
    (*spvDescriptorSet0.m_2872).prev[first_2 + 1] = float4(old1, 1.0);
    (*spvDescriptorSet0.m_1789).pos[first_2 + 1] = float4(new1, 1.0);
    if (n_6 < 3)
    {
        return;
    }
    float param_115 = float(id);
    float gust = 1.0 + (((*spvDescriptorSet0.m_215).wind.w * sin(((*spvDescriptorSet0.m_215).misc.z * 2.2999999523162841796875) + (hash11(param_115) * 6.283199787139892578125))) * (0.60000002384185791015625 + (0.4000000059604644775390625 * sin(((*spvDescriptorSet0.m_215).misc.z * 0.699999988079071044921875) + (float(id) * 0.0130000002682209014892578125)))));
    float3 air_v = (*spvDescriptorSet0.m_215).wind.xyz * gust;
    float wind_speed = length((*spvDescriptorSet0.m_215).wind.xyz);
    float decay = (*spvDescriptorSet0.m_215)._step.y;
    float global_range = (*spvDescriptorSet0.m_215)._step.w * float(n_6);
    bool volume = (*spvDescriptorSet0.m_215).vol_misc.w > 0.5;
    float4x4 _5523;
    if (volume)
    {
        _5523 = spvInverse4x4((*spvDescriptorSet0.m_215).xform_cur);
    }
    else
    {
        _5523 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    float4x4 to_groom_1 = _5523;
    for (int i_10 = 2; i_10 < n_6; i_10++)
    {
        int k_7 = first_2 + i_10;
        float3 p_9 = (*spvDescriptorSet0.m_1789).pos[k_7].xyz;
        float3 v_2 = (p_9 - (*spvDescriptorSet0.m_2872).prev[k_7].xyz) * inv_dt_1;
        float3 a_5 = air_v;
        if (((*spvDescriptorSet0.m_215).air.y > 0.0) && (wind_speed > 0.001000000047497451305389404296875))
        {
            float3 param_116 = (p_9 - ((*spvDescriptorSet0.m_215).wind.xyz * (*spvDescriptorSet0.m_215).misc.z)) / float3(fast::max((*spvDescriptorSet0.m_215).air.z, 0.001000000047497451305389404296875));
            float3 _5588 = eddies(param_116);
            a_5 += (_5588 * ((*spvDescriptorSet0.m_215).air.y * wind_speed));
        }
        v_2 = (a_5 + ((v_2 - a_5) * decay)) + ((*spvDescriptorSet0.m_215).accel.xyz * dt);
        if (volume)
        {
            float3 q_4 = (to_groom_1 * float4(p_9, 1.0)).xyz;
            float3 param_117 = q_4;
            float4 s_4 = vol_sample(param_117, (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417));
            if (s_4.x > 0.001000000047497451305389404296875)
            {
                v_2 = mix(v_2, s_4.yzw, float3((*spvDescriptorSet0.m_215).vol_misc.x));
            }
            float h_1 = 0.5 * (*spvDescriptorSet0.m_215).vol_origin.w;
            float3 param_118 = q_4 + float3(h_1, 0.0, 0.0);
            float3 param_119 = q_4 - float3(h_1, 0.0, 0.0);
            float3 param_120 = q_4 + float3(0.0, h_1, 0.0);
            float3 param_121 = q_4 - float3(0.0, h_1, 0.0);
            float3 param_122 = q_4 + float3(0.0, 0.0, h_1);
            float3 param_123 = q_4 - float3(0.0, 0.0, h_1);
            float3 gq = float3(vol_excess(param_118, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417)) - vol_excess(param_119, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417)), vol_excess(param_120, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417)) - vol_excess(param_121, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417)), vol_excess(param_122, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417)) - vol_excess(param_123, (*spvDescriptorSet0.m_186), (*spvDescriptorSet0.m_215), (*spvDescriptorSet0.m_1417))) / float3(2.0 * h_1);
            float crossed = dt / (0.4000000059604644775390625 * (*spvDescriptorSet0.m_215).vol_origin.w);
            float wave2 = (*spvDescriptorSet0.m_215).vol_misc.y * fast::max(s_4.x / fast::max((*spvDescriptorSet0.m_215).vol_misc.z, 0.001000000047497451305389404296875), 1.0);
            v_2 -= (((node_basis * gq) * ((*spvDescriptorSet0.m_215).vol_misc.y / (1.0 + ((wave2 * crossed) * crossed)))) * dt);
        }
        float3 np = p_9 + (v_2 * dt);
        if (float(i_10) < global_range)
        {
            int param_124 = k_7;
            float4x4 param_125 = m;
            float3 param_126 = rest(param_124, (*spvDescriptorSet0.m_186)).xyz;
            np += ((to_world(param_125, param_126) - np) * (*spvDescriptorSet0.m_215)._step.z);
        }
        (*spvDescriptorSet0.m_2872).prev[k_7] = float4(p_9, 1.0);
        (*spvDescriptorSet0.m_1789).pos[k_7] = float4(np, 1.0);
    }
    float3 u_1 = old1 - old0;
    float3 w_4 = new1 - new0;
    bool _5770 = dot(u_1, u_1) > 9.9999998245167004418121337039338e-15;
    bool _5777;
    if (_5770)
    {
        _5777 = dot(w_4, w_4) > 9.9999998245167004418121337039338e-15;
    }
    else
    {
        _5777 = _5770;
    }
    if (_5777)
    {
        u_1 = fast::normalize(u_1);
        w_4 = fast::normalize(w_4);
        float shock = (length((new1 - (old1 * 2.0)) + oldold1) * inv_dt_1) * inv_dt_1;
        float _5801;
        if (shock > (*spvDescriptorSet0.m_215).misc.w)
        {
            _5801 = 1.0;
        }
        else
        {
            _5801 = (*spvDescriptorSet0.m_215).misc.x;
        }
        float vsp = _5801;
        if (vsp > 0.0)
        {
            for (int i_11 = 2; i_11 < n_6; i_11++)
            {
                int k_8 = first_2 + i_11;
                float3 p_10 = (*spvDescriptorSet0.m_1789).pos[k_8].xyz;
                float3 pp = (*spvDescriptorSet0.m_2872).prev[k_8].xyz;
                float3 param_127 = u_1;
                float3 param_128 = w_4;
                float3 param_129 = p_10 - old0;
                float3 _5850 = mix(p_10, new0 + rotate_between(param_127, param_128, param_129), float3(vsp));
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_8])[0u] = _5850.x;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_8])[1u] = _5850.y;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_8])[2u] = _5850.z;
                float3 param_130 = u_1;
                float3 param_131 = w_4;
                float3 param_132 = pp - old0;
                float3 _5872 = mix(pp, new0 + rotate_between(param_130, param_131, param_132), float3(vsp));
                ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_8])[0u] = _5872.x;
                ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_8])[1u] = _5872.y;
                ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_8])[2u] = _5872.z;
            }
        }
    }
    int local_iterations = int((*spvDescriptorSet0.m_215).inertia.x + 0.5);
    for (int it = 0; it < local_iterations; it++)
    {
        for (int i_12 = 1; i_12 < (n_6 - 1); i_12++)
        {
            int k_9 = first_2 + i_12;
            float3 p_11 = (*spvDescriptorSet0.m_1789).pos[k_9].xyz;
            float3 next = (*spvDescriptorSet0.m_1789).pos[k_9 + 1].xyz;
            float3 last = p_11 - (*spvDescriptorSet0.m_1789).pos[k_9 - 1].xyz;
            int param_133 = k_9;
            int param_134 = k_9 - 1;
            float3 bind_last = basis * (rest(param_133, (*spvDescriptorSet0.m_186)).xyz - rest(param_134, (*spvDescriptorSet0.m_186)).xyz);
            int param_135 = k_9 + 1;
            int param_136 = k_9;
            float3 bind = basis * (rest(param_135, (*spvDescriptorSet0.m_186)).xyz - rest(param_136, (*spvDescriptorSet0.m_186)).xyz);
            bool _5957 = dot(last, last) > 9.9999998245167004418121337039338e-15;
            bool _5964;
            if (_5957)
            {
                _5964 = dot(bind_last, bind_last) > 9.9999998245167004418121337039338e-15;
            }
            else
            {
                _5964 = _5957;
            }
            if (_5964)
            {
                float3 param_137 = fast::normalize(bind_last);
                float3 param_138 = fast::normalize(last);
                float3 param_139 = bind;
                bind = rotate_between(param_137, param_138, param_139);
            }
            float3 del = ((p_11 + bind) - next) * (*spvDescriptorSet0.m_215).accel.w;
            if (i_12 >= 2)
            {
                float3 _5992 = p_11 - del;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_9])[0u] = _5992.x;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_9])[1u] = _5992.y;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_9])[2u] = _5992.z;
            }
            int _6000 = k_9 + 1;
            float3 _6003 = next + del;
            ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6000])[0u] = _6003.x;
            ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6000])[1u] = _6003.y;
            ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6000])[2u] = _6003.z;
        }
    }
    int length_iterations = int((*spvDescriptorSet0.m_215).inertia.y + 0.5);
    for (int it_1 = 0; it_1 < length_iterations; it_1++)
    {
        for (int i_13 = 1; i_13 < (n_6 - 1); i_13++)
        {
            int k_10 = first_2 + i_13;
            float3 p0 = (*spvDescriptorSet0.m_1789).pos[k_10].xyz;
            float3 p1 = (*spvDescriptorSet0.m_1789).pos[k_10 + 1].xyz;
            float3 d_6 = p1 - p0;
            float len = fast::max(length(d_6), 1.0000000116860974230803549289703e-07);
            int param_140 = k_10 + 1;
            d_6 *= (1.0 - (rest(param_140, (*spvDescriptorSet0.m_186)).w / len));
            if (i_13 >= 2)
            {
                float3 _6080 = p0 + (d_6 * 0.5);
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_10])[0u] = _6080.x;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_10])[1u] = _6080.y;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_10])[2u] = _6080.z;
                int _6088 = k_10 + 1;
                float3 _6092 = p1 - (d_6 * 0.5);
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6088])[0u] = _6092.x;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6088])[1u] = _6092.y;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6088])[2u] = _6092.z;
            }
            else
            {
                int _6101 = k_10 + 1;
                float3 _6104 = p1 - d_6;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6101])[0u] = _6104.x;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6101])[1u] = _6104.y;
                ((device float*)&(*spvDescriptorSet0.m_1789).pos[_6101])[2u] = _6104.z;
            }
        }
    }
    float max_move = (*spvDescriptorSet0.m_215).air.x * dt;
    for (int i_14 = 2; i_14 < n_6; i_14++)
    {
        int k_11 = first_2 + i_14;
        float3 p_12 = (*spvDescriptorSet0.m_1789).pos[k_11].xyz;
        bool hit = false;
        for (int s_5 = 0; s_5 < (*spvDescriptorSet0.m_215).counts.w; s_5++)
        {
            float3 d_7 = p_12 - (*spvDescriptorSet0.m_215).spheres[s_5].xyz;
            float r_2 = (*spvDescriptorSet0.m_215).spheres[s_5].w + (*spvDescriptorSet0.m_215).misc.y;
            float l2_1 = dot(d_7, d_7);
            if ((l2_1 < (r_2 * r_2)) && (l2_1 > 9.9999998245167004418121337039338e-15))
            {
                p_12 = (*spvDescriptorSet0.m_215).spheres[s_5].xyz + (d_7 * (r_2 / sqrt(l2_1)));
                hit = true;
            }
        }
        ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_11])[0u] = p_12.x;
        ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_11])[1u] = p_12.y;
        ((device float*)&(*spvDescriptorSet0.m_1789).pos[k_11])[2u] = p_12.z;
        if (hit)
        {
            ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_11])[0u] = p_12.x;
            ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_11])[1u] = p_12.y;
            ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_11])[2u] = p_12.z;
        }
        else
        {
            if (max_move > 0.0)
            {
                float3 d_8 = p_12 - (*spvDescriptorSet0.m_2872).prev[k_11].xyz;
                float l = length(d_8);
                if (l > max_move)
                {
                    float3 _6238 = p_12 - (d_8 * (max_move / l));
                    ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_11])[0u] = _6238.x;
                    ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_11])[1u] = _6238.y;
                    ((device float*)&(*spvDescriptorSet0.m_2872).prev[k_11])[2u] = _6238.z;
                }
            }
        }
    }
}

