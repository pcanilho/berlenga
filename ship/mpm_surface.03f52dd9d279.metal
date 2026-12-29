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
    constant Params* m_45 [[id(0)]];
    device Particles* __restrict m_26 [[id(1)]];
    device GridAcc* __restrict m_262 [[id(2)]];
    device GridVel* __restrict m_266 [[id(3)]];
    device Colliders* __restrict m_271 [[id(4)]];
    device ColliderImp* __restrict m_275 [[id(5)]];
    device MMData* __restrict m_279 [[id(6)]];
    device SurfaceField* __restrict m_242 [[id(7)]];
    device SDFVoxels* __restrict m_283 [[id(8)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _26)
{
    return ((device float*)&_26.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
int node_index(thread const int3& c, constant Params& _45)
{
    return (((c.z * _45.res_count.y) + c.y) * _45.res_count.x) + c.x;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_45).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_26)))
    {
        return;
    }
    float3 x = (*spvDescriptorSet0.m_26).particles[id].x_d.xyz;
    float h = fast::max((*spvDescriptorSet0.m_45).extra.w, (*spvDescriptorSet0.m_45).origin_dx.w);
    float h2 = h * h;
    float norm = ((315.0 / (201.0619354248046875 * powr(h, 9.0))) * (*spvDescriptorSet0.m_45).fluid.w) * (*spvDescriptorSet0.m_45).bmin.w;
    int R = min((int(ceil(h / (*spvDescriptorSet0.m_45).origin_dx.w)) + 1), 6);
    int3 base = int3(floor((x - (*spvDescriptorSet0.m_45).origin_dx.xyz) / float3((*spvDescriptorSet0.m_45).origin_dx.w)));
    int _146 = -R;
    for (int dz = _146; dz <= R; dz++)
    {
        int _157 = -R;
        for (int dy = _157; dy <= R; dy++)
        {
            int _168 = -R;
            for (int dx = _168; dx <= R; dx++)
            {
                int3 nc = base + int3(dx, dy, dz);
                bool _188 = any(nc < int3(0));
                bool _199;
                if (!_188)
                {
                    _199 = any(nc >= (*spvDescriptorSet0.m_45).res_count.xyz);
                }
                else
                {
                    _199 = _188;
                }
                if (_199)
                {
                    continue;
                }
                float3 np = (*spvDescriptorSet0.m_45).origin_dx.xyz + (float3(nc) * (*spvDescriptorSet0.m_45).origin_dx.w);
                float d2 = dot(np - x, np - x);
                if (d2 >= h2)
                {
                    continue;
                }
                float t = h2 - d2;
                float dens = ((norm * t) * t) * t;
                int3 param_1 = nc;
                int _252 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_242).surf_i[node_index(param_1, (*spvDescriptorSet0.m_45))], int(dens * 256.0), memory_order_relaxed);
            }
        }
    }
}

