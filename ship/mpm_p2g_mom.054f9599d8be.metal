#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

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
    constant Params* m_81 [[id(0)]];
    device Particles* __restrict m_62 [[id(1)]];
    device GridAcc* __restrict m_775 [[id(2)]];
    device GridVel* __restrict m_1018 [[id(3)]];
    device Colliders* __restrict m_1023 [[id(4)]];
    device ColliderImp* __restrict m_1027 [[id(5)]];
    device MMData* __restrict m_1031 [[id(6)]];
    device SurfaceField* __restrict m_1035 [[id(7)]];
    device SDFVoxels* __restrict m_1039 [[id(8)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _62)
{
    return ((device float*)&_62.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _81)
{
    float3 gp = (x - _81.origin_dx.xyz) / float3(_81.origin_dx.w);
    base = int3(gp - float3(0.5));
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
void sym_eigen(thread float3x3& A, thread float3x3& V, thread float3& d)
{
    V = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    for (int s = 0; s < 6; s++)
    {
        for (int p = 0; p < 3; p++)
        {
            int q = spvSMod(p + 1, 3);
            float apq = A[q][p];
            if (abs(apq) < 9.9999999600419720025001879548654e-13)
            {
                continue;
            }
            float th = (A[q][q] - A[p][p]) / (2.0 * apq);
            float t = sign(th) / (abs(th) + sqrt((th * th) + 1.0));
            float c = rsqrt((t * t) + 1.0);
            float sn = t * c;
            float3x3 J = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
            J[p][p] = c;
            J[q][q] = c;
            J[q][p] = sn;
            J[p][q] = -sn;
            A = (transpose(J) * A) * J;
            V = V * J;
        }
    }
    d = float3(A[0].x, A[1].y, A[2].z);
}

static inline __attribute__((always_inline))
void svd3(thread const float3x3& F, thread float3x3& U, thread float3& sig, thread float3x3& V)
{
    float3x3 S = transpose(F) * F;
    float3x3 param = S;
    float3x3 param_1;
    float3 param_2;
    sym_eigen(param, param_1, param_2);
    V = param_1;
    float3 d = param_2;
    sig = sqrt(fast::max(d, float3(0.0)));
    float _283;
    if (sig.x > 9.9999999392252902907785028219223e-09)
    {
        _283 = 1.0 / sig.x;
    }
    else
    {
        _283 = 0.0;
    }
    float _294;
    if (sig.y > 9.9999999392252902907785028219223e-09)
    {
        _294 = 1.0 / sig.y;
    }
    else
    {
        _294 = 0.0;
    }
    float _305;
    if (sig.z > 9.9999999392252902907785028219223e-09)
    {
        _305 = 1.0 / sig.z;
    }
    else
    {
        _305 = 0.0;
    }
    float3 inv = float3(_283, _294, _305);
    U = (F * V) * float3x3(float3(inv.x, 0.0, 0.0), float3(0.0, inv.y, 0.0), float3(0.0, 0.0, inv.z));
}

static inline __attribute__((always_inline))
float3 dp_project(thread const float3& sig, thread const float& mu, thread const float& lambda, thread const float& alpha, thread const float& coh)
{
    float3 eps = log(fast::max(sig, float3(9.9999997473787516355514526367188e-05)));
    float tr = (eps.x + eps.y) + eps.z;
    float3 eps_hat = eps - float3(tr / 3.0);
    float ehn = length(eps_hat);
    if (ehn <= 9.999999717180685365747194737196e-10)
    {
        return fast::min(sig, float3(1.0));
    }
    if (tr >= 0.0)
    {
        return fast::min(exp(eps - eps_hat), float3(1.0));
    }
    float dg = (ehn + (((((3.0 * lambda) + (2.0 * mu)) / (2.0 * mu)) * tr) * alpha)) - coh;
    if (dg <= 0.0)
    {
        return sig;
    }
    return exp(eps - ((eps_hat * dg) / float3(ehn)));
}

static inline __attribute__((always_inline))
int node_index(thread const int3& c, constant Params& _81)
{
    return (((c.z * _81.res_count.y) + c.y) * _81.res_count.x) + c.x;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_81).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_62)))
    {
        return;
    }
    Particle_1 _434;
    _434.x_d = (*spvDescriptorSet0.m_62).particles[id].x_d;
    _434.v = (*spvDescriptorSet0.m_62).particles[id].v;
    _434.c0 = (*spvDescriptorSet0.m_62).particles[id].c0;
    _434.c1 = (*spvDescriptorSet0.m_62).particles[id].c1;
    _434.c2 = (*spvDescriptorSet0.m_62).particles[id].c2;
    _434.f0 = (*spvDescriptorSet0.m_62).particles[id].f0;
    _434.f1 = (*spvDescriptorSet0.m_62).particles[id].f1;
    _434.f2 = (*spvDescriptorSet0.m_62).particles[id].f2;
    Particle_1 p = _434;
    float3 x = p.x_d.xyz;
    float3 v = p.v.xyz;
    float3x3 C = float3x3(float3(p.c0.xyz), float3(p.c1.xyz), float3(p.c2.xyz));
    float3 param_1 = x;
    int3 param_2;
    float3 param_3;
    grid_local(param_1, param_2, param_3, (*spvDescriptorSet0.m_81));
    int3 base = param_2;
    float3 fx = param_3;
    float param_4 = fx.x;
    float3 wx = bspline(param_4);
    float param_5 = fx.y;
    float3 wy = bspline(param_5);
    float param_6 = fx.z;
    float3 wz = bspline(param_6);
    float3x3 affine;
    if ((*spvDescriptorSet0.m_81).bmax.w > 0.5)
    {
        float3x3 F = float3x3(float3(p.f0.xyz), float3(p.f1.xyz), float3(p.f2.xyz));
        float3x3 _525 = C * (*spvDescriptorSet0.m_81).gravity_dt.w;
        F = float3x3(float3(1.0, 0.0, 0.0) + _525[0], float3(0.0, 1.0, 0.0) + _525[1], float3(0.0, 0.0, 1.0) + _525[2]) * F;
        float3x3 param_7 = F;
        float3x3 param_8;
        float3 param_9;
        float3x3 param_10;
        svd3(param_7, param_8, param_9, param_10);
        float3x3 U = param_8;
        float3 sig = param_9;
        float3x3 V = param_10;
        float3 param_11 = sig;
        float param_12 = (*spvDescriptorSet0.m_81).gran.z;
        float param_13 = (*spvDescriptorSet0.m_81).gran.w;
        float param_14 = (*spvDescriptorSet0.m_81).gran.x;
        float param_15 = (*spvDescriptorSet0.m_81).gran.y;
        float3 sig_e = dp_project(param_11, param_12, param_13, param_14, param_15);
        float3x3 Fe = (U * float3x3(float3(sig_e.x, 0.0, 0.0), float3(0.0, sig_e.y, 0.0), float3(0.0, 0.0, sig_e.z))) * transpose(V);
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f0)[0u] = Fe[0].x;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f0)[1u] = Fe[0].y;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f0)[2u] = Fe[0].z;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f1)[0u] = Fe[1].x;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f1)[1u] = Fe[1].y;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f1)[2u] = Fe[1].z;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f2)[0u] = Fe[2].x;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f2)[1u] = Fe[2].y;
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].f2)[2u] = Fe[2].z;
        float3 eps = log(fast::max(sig_e, float3(9.9999997473787516355514526367188e-05)));
        float tr = (eps.x + eps.y) + eps.z;
        float J = (sig_e.x * sig_e.y) * sig_e.z;
        float3 tau_p = (eps * (2.0 * (*spvDescriptorSet0.m_81).gran.z)) + float3((*spvDescriptorSet0.m_81).gran.w * tr);
        float3x3 cauchy = ((U * (1.0 / fast::max(J, 9.9999997473787516355514526367188e-05))) * float3x3(float3(tau_p.x, 0.0, 0.0), float3(0.0, tau_p.y, 0.0), float3(0.0, 0.0, tau_p.z))) * transpose(U);
        float vol = ((*spvDescriptorSet0.m_81).fluid.w * J) / (*spvDescriptorSet0.m_81).fluid.x;
        float3x3 _675 = C * (*spvDescriptorSet0.m_81).fluid.w;
        float3x3 _689 = cauchy * ((((*spvDescriptorSet0.m_81).gravity_dt.w * vol) * 4.0) / ((*spvDescriptorSet0.m_81).origin_dx.w * (*spvDescriptorSet0.m_81).origin_dx.w));
        affine = float3x3(_675[0] - _689[0], _675[1] - _689[1], _675[2] - _689[2]);
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].x_d)[3u] = (*spvDescriptorSet0.m_81).fluid.x / fast::max(J, 9.9999997473787516355514526367188e-05);
    }
    else
    {
        float mass_here = 0.0;
        for (int i = 0; i < 3; i++)
        {
            for (int j = 0; j < 3; j++)
            {
                for (int k = 0; k < 3; k++)
                {
                    int3 node = base + int3(i, j, k);
                    bool _744 = any(node < int3(0));
                    bool _755;
                    if (!_744)
                    {
                        _755 = any(node >= (*spvDescriptorSet0.m_81).res_count.xyz);
                    }
                    else
                    {
                        _755 = _744;
                    }
                    if (_755)
                    {
                        continue;
                    }
                    float w = (wx[i] * wy[j]) * wz[k];
                    int3 param_16 = node;
                    mass_here += ((w * float((*spvDescriptorSet0.m_775).grid_i[(node_index(param_16, (*spvDescriptorSet0.m_81)) * 4) + 0])) / 8388608.0);
                }
            }
        }
        float density = mass_here / (((*spvDescriptorSet0.m_81).origin_dx.w * (*spvDescriptorSet0.m_81).origin_dx.w) * (*spvDescriptorSet0.m_81).origin_dx.w);
        float ratio = fast::clamp(density / (*spvDescriptorSet0.m_81).fluid.x, 0.60000002384185791015625, 2.0);
        float pressure = (*spvDescriptorSet0.m_81).fluid.y * (powr(ratio, 7.0) - 1.0);
        pressure = fast::max(pressure, (-0.00999999977648258209228515625) * (*spvDescriptorSet0.m_81).fluid.y);
        float _830 = -pressure;
        float3x3 stress = float3x3(float3(_830, 0.0, 0.0), float3(0.0, _830, 0.0), float3(0.0, 0.0, _830));
        float3x3 _839 = transpose(C);
        float3x3 _850 = float3x3(C[0] + _839[0], C[1] + _839[1], C[2] + _839[2]) * (*spvDescriptorSet0.m_81).fluid.z;
        stress = float3x3(stress[0] + _850[0], stress[1] + _850[1], stress[2] + _850[2]);
        float vol_1 = (*spvDescriptorSet0.m_81).fluid.w / fast::max(density, 1.0);
        float3x3 _871 = C * (*spvDescriptorSet0.m_81).fluid.w;
        float3x3 _884 = stress * ((((*spvDescriptorSet0.m_81).gravity_dt.w * vol_1) * 4.0) / ((*spvDescriptorSet0.m_81).origin_dx.w * (*spvDescriptorSet0.m_81).origin_dx.w));
        affine = float3x3(_871[0] - _884[0], _871[1] - _884[1], _871[2] - _884[2]);
        ((device float*)&(*spvDescriptorSet0.m_62).particles[id].x_d)[3u] = density;
    }
    for (int i_1 = 0; i_1 < 3; i_1++)
    {
        for (int j_1 = 0; j_1 < 3; j_1++)
        {
            for (int k_1 = 0; k_1 < 3; k_1++)
            {
                int3 node_1 = base + int3(i_1, j_1, k_1);
                bool _931 = any(node_1 < int3(0));
                bool _941;
                if (!_931)
                {
                    _941 = any(node_1 >= (*spvDescriptorSet0.m_81).res_count.xyz);
                }
                else
                {
                    _941 = _931;
                }
                if (_941)
                {
                    continue;
                }
                float w_1 = (wx[i_1] * wy[j_1]) * wz[k_1];
                float3 dpos = ((*spvDescriptorSet0.m_81).origin_dx.xyz + (float3(node_1) * (*spvDescriptorSet0.m_81).origin_dx.w)) - x;
                float3 contrib = ((v * (*spvDescriptorSet0.m_81).fluid.w) + (affine * dpos)) * w_1;
                int3 param_17 = node_1;
                int b = node_index(param_17, (*spvDescriptorSet0.m_81)) * 4;
                int _992 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_775).grid_i[b + 1], int(contrib.x * 8388608.0), memory_order_relaxed);
                int _1000 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_775).grid_i[b + 2], int(contrib.y * 8388608.0), memory_order_relaxed);
                int _1008 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_775).grid_i[b + 3], int(contrib.z * 8388608.0), memory_order_relaxed);
            }
        }
    }
}

