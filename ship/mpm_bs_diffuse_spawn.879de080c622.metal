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

struct GridVel
{
    float4 grid_v[1];
};

struct DiffuseHead
{
    uint dhead[1];
};

struct Diffuse
{
    float4 diffuse[1];
};

struct GridAcc
{
    int grid_i[1];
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

struct DiffuseOut
{
    float4 dout[1];
};

struct spvDescriptorSetBuffer0
{
    constant Params* m_123 [[id(0)]];
    device Particles* __restrict m_75 [[id(1)]];
    device GridAcc* __restrict m_1093 [[id(2)]];
    device GridVel* __restrict m_693 [[id(3)]];
    device Colliders* __restrict m_1098 [[id(4)]];
    device ColliderImp* __restrict m_1102 [[id(5)]];
    device MMData* __restrict m_1106 [[id(6)]];
    device SurfaceField* __restrict m_1110 [[id(7)]];
    device Blocks* __restrict m_215 [[id(8)]];
    device SDFVoxels* __restrict m_1114 [[id(9)]];
    device Diffuse* __restrict m_1068 [[id(10)]];
    device DiffuseHead* __restrict m_1058 [[id(11)]];
    device DiffuseOut* __restrict m_1118 [[id(12)]];
};

constant spvUnsafeArray<bool, 8> _302 = spvUnsafeArray<bool, 8>({ false, false, false, false, false, false, false, false });

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _75)
{
    return ((device float*)&_75.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
float potential(thread const float& I, thread const float& lo, thread const float& hi)
{
    return (fast::min(I, hi) - fast::min(I, lo)) / fast::max(hi - lo, 9.9999999747524270787835121154785e-07);
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _123)
{
    float3 gp = (x - _123.origin_dx.xyz) / float3(_123.origin_dx.w);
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
int block_lookup(thread const int3& bc, constant Params& _123, device Blocks& __restrict _215)
{
    int3 param = bc;
    uint key = pack_block(param);
    uint param_1 = key;
    uint _195 = hash_u32(param_1);
    uint h = _195 & (uint(_123.blockp.x) - 1u);
    for (uint t = 0u; t < 48u; t++)
    {
        uint k = _215.blocks[(16u + uint(_123.blockp.y)) + h];
        if (k == key)
        {
            uint v = _215.blocks[((16u + uint(_123.blockp.y)) + uint(_123.blockp.x)) + h];
            for (int g = 0; (v == 4294967295u) && (g < 1024); g++)
            {
                v = _215.blocks[((16u + uint(_123.blockp.y)) + uint(_123.blockp.x)) + h];
            }
            return int(v);
        }
        if (k == 4294967295u)
        {
            return -1;
        }
        h = (h + 1u) & (uint(_123.blockp.x) - 1u);
    }
    return -1;
}

static inline __attribute__((always_inline))
void resolve_blocks(thread const int3& base_bc, thread const int3& top_bc, thread spvUnsafeArray<int, 8>& bs, constant Params& _123, device Blocks& __restrict _215)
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
                    cache[key] = block_lookup(param, _123, _215);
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
uint pcg(thread const uint& v)
{
    uint state = (v * 747796405u) + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

static inline __attribute__((always_inline))
float rand01(thread uint& s)
{
    uint param = s;
    s = pcg(param);
    return float(s >> uint(8)) * 5.9604644775390625e-08;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    bool _500 = id >= uint((*spvDescriptorSet0.m_123).res_count.w);
    bool _509;
    if (!_500)
    {
        _509 = uint((*spvDescriptorSet0.m_123).diffuse_a.w) == 0u;
    }
    else
    {
        _509 = _500;
    }
    if (_509)
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_75)))
    {
        return;
    }
    float3 x = (*spvDescriptorSet0.m_75).particles[id].x_d.xyz;
    float3 v = (*spvDescriptorSet0.m_75).particles[id].v.xyz;
    float speed = length(v);
    float param_1 = (0.5 * speed) * speed;
    float param_2 = (*spvDescriptorSet0.m_123).diffuse_c.z;
    float param_3 = (*spvDescriptorSet0.m_123).diffuse_c.w;
    float ik = potential(param_1, param_2, param_3);
    if (ik <= 0.0)
    {
        return;
    }
    float3 param_4 = x;
    int3 param_5;
    float3 param_6;
    grid_local(param_4, param_5, param_6, (*spvDescriptorSet0.m_123));
    int3 base = param_5;
    float3 fx = param_6;
    float param_7 = fx.x;
    float3 wx = bspline(param_7);
    float param_8 = fx.y;
    float3 wy = bspline(param_8);
    float param_9 = fx.z;
    float3 wz = bspline(param_9);
    int3 base_bc = base >> int3(2);
    int3 param_10 = base_bc;
    int3 param_11 = (base + int3(2)) >> int3(2);
    spvUnsafeArray<int, 8> param_12;
    resolve_blocks(param_10, param_11, param_12, (*spvDescriptorSet0.m_123), (*spvDescriptorSet0.m_215));
    spvUnsafeArray<int, 8> bs = param_12;
    float3x3 C = float3x3(float3((*spvDescriptorSet0.m_75).particles[id].c0.xyz), float3((*spvDescriptorSet0.m_75).particles[id].c1.xyz), float3((*spvDescriptorSet0.m_75).particles[id].c2.xyz));
    float3 x_then = x - (v * (*spvDescriptorSet0.m_123).gravity_dt.w);
    float m_rest = (((*spvDescriptorSet0.m_123).fluid.x * (*spvDescriptorSet0.m_123).origin_dx.w) * (*spvDescriptorSet0.m_123).origin_dx.w) * (*spvDescriptorSet0.m_123).origin_dx.w;
    float ta = 0.0;
    float m = 0.0;
    float3 mc = float3(0.0);
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
        {
            for (int k = 0; k < 3; k++)
            {
                int3 node = base + int3(i, j, k);
                int3 param_13 = node;
                int3 param_14 = base_bc;
                spvUnsafeArray<int, 8> param_15 = bs;
                int idx = cell_slot(param_13, param_14, param_15);
                if (idx < 0)
                {
                    continue;
                }
                float4 g = (*spvDescriptorSet0.m_693).grid_v[idx];
                if (g.w <= 0.0)
                {
                    continue;
                }
                float w = (wx[i] * wy[j]) * wz[k];
                float3 xn = (*spvDescriptorSet0.m_123).origin_dx.xyz + (float3(node) * (*spvDescriptorSet0.m_123).origin_dx.w);
                float3 vij = (v + (C * (xn - x_then))) - g.xyz;
                float3 xij = x - xn;
                float lv = length(vij);
                float lx = length(xij);
                float wl = w * fast::clamp(g.w / m_rest, 0.0, 1.0);
                if ((lv > 9.9999999747524270787835121154785e-07) && (lx > 9.9999999747524270787835121154785e-07))
                {
                    ta += ((wl * lv) * (1.0 - dot(vij / float3(lv), xij / float3(lx))));
                }
                m += (w * g.w);
                mc += (xn * (w * g.w));
            }
        }
    }
    if (m <= 0.0)
    {
        return;
    }
    float3 off = x - (mc / float3(m));
    float lo = length(off);
    float iwc = 0.0;
    bool _817 = (lo > 9.9999999747524270787835121154785e-07) && (speed > 9.9999999747524270787835121154785e-07);
    bool _831;
    if (_817)
    {
        _831 = dot(v / float3(speed), off / float3(lo)) >= 0.60000002384185791015625;
    }
    else
    {
        _831 = _817;
    }
    if (_831)
    {
        float param_16 = lo / (*spvDescriptorSet0.m_123).origin_dx.w;
        float param_17 = 0.449999988079071044921875;
        float param_18 = 1.0;
        iwc = potential(param_16, param_17, param_18);
    }
    float param_19 = ta;
    float param_20 = (*spvDescriptorSet0.m_123).diffuse_c.x;
    float param_21 = (*spvDescriptorSet0.m_123).diffuse_c.y;
    float ita = potential(param_19, param_20, param_21);
    float n = ((ik * (*spvDescriptorSet0.m_123).diffuse_a.y) * (ita + (0.5 * iwc))) * (*spvDescriptorSet0.m_123).diffuse_a.x;
    if (n <= 0.0)
    {
        return;
    }
    uint param_22 = (id * 9781u) + (uint((*spvDescriptorSet0.m_123).diffuse_a.z) * 6271u);
    uint s = pcg(param_22);
    int count = int(n);
    uint param_23 = s;
    float _888 = rand01(param_23);
    s = param_23;
    if (_888 < fract(n))
    {
        count++;
    }
    count = min(count, 4);
    float3 _902;
    if (speed > 9.9999999747524270787835121154785e-07)
    {
        _902 = v / float3(speed);
    }
    else
    {
        _902 = float3(0.0, 1.0, 0.0);
    }
    float3 dir = _902;
    float3 helper = (abs(dir.y) < 0.89999997615814208984375) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 e1 = fast::normalize(cross(dir, helper));
    float3 e2 = cross(dir, e1);
    float rv = (*spvDescriptorSet0.m_123).origin_dx.w * 0.5;
    for (int c = 0; c < count; c++)
    {
        uint param_24 = s;
        float _946 = rand01(param_24);
        s = param_24;
        float r = rv * sqrt(_946);
        uint param_25 = s;
        float _954 = rand01(param_25);
        s = param_25;
        float th = 6.283185482025146484375 * _954;
        uint param_26 = s;
        float _960 = rand01(param_26);
        s = param_26;
        float h = (_960 * speed) * (*spvDescriptorSet0.m_123).diffuse_a.x;
        float3 lat = (e1 * (r * cos(th))) + (e2 * (r * sin(th)));
        float3 xd = (x + lat) + (dir * h);
        float3 vd = v + lat;
        float a = 1.0 / ((*spvDescriptorSet0.m_123).diffuse_b.w * (*spvDescriptorSet0.m_123).diffuse_b.w);
        float b = 1.0 / ((*spvDescriptorSet0.m_123).diffuse_b.z * (*spvDescriptorSet0.m_123).diffuse_b.z);
        uint param_27 = s;
        float _1011 = rand01(param_27);
        s = param_27;
        float rad = 1.0 / sqrt(a - (_1011 * (a - b)));
        uint param_28 = s;
        float _1023 = rand01(param_28);
        s = param_28;
        float u1 = fast::max(_1023, 9.9999999747524270787835121154785e-07);
        uint param_29 = s;
        float _1029 = rand01(param_29);
        s = param_29;
        float u2 = _1029;
        float z = sqrt((-2.0) * log(u1)) * cos(6.283185482025146484375 * u2);
        float life = fast::max((*spvDescriptorSet0.m_123).diffuse_b.x * (1.0 + (0.4000000059604644775390625 * z)), 0.100000001490116119384765625 * (*spvDescriptorSet0.m_123).diffuse_b.x);
        uint _1060 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.m_1058).dhead[0], 1u, memory_order_relaxed);
        uint slot = _1060 % uint((*spvDescriptorSet0.m_123).diffuse_a.w);
        (*spvDescriptorSet0.m_1068).diffuse[slot * 2u] = float4(xd, life);
        (*spvDescriptorSet0.m_1068).diffuse[(slot * 2u) + 1u] = float4(vd, rad);
    }
}

