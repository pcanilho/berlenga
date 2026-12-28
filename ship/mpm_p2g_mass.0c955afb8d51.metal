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
    constant Params* m_58 [[id(0)]];
    device Particles* __restrict m_39 [[id(1)]];
    device GridAcc* __restrict m_242 [[id(2)]];
    device GridVel* __restrict m_268 [[id(3)]];
    device Colliders* __restrict m_273 [[id(4)]];
    device ColliderImp* __restrict m_277 [[id(5)]];
    device MMData* __restrict m_281 [[id(6)]];
    device SurfaceField* __restrict m_285 [[id(7)]];
    device SDFVoxels* __restrict m_289 [[id(8)]];
};

static inline __attribute__((always_inline))
bool particle_dead(thread const uint& p_id, device Particles& __restrict _39)
{
    return ((device float*)&_39.particles[p_id].v)[3u] > 0.5;
}

static inline __attribute__((always_inline))
void grid_local(thread const float3& x, thread int3& base, thread float3& fx, constant Params& _58)
{
    float3 gp = (x - _58.origin_dx.xyz) / float3(_58.origin_dx.w);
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
int node_index(thread const int3& c, constant Params& _58)
{
    return (((c.z * _58.res_count.y) + c.y) * _58.res_count.x) + c.x;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= uint((*spvDescriptorSet0.m_58).res_count.w))
    {
        return;
    }
    uint param = id;
    if (particle_dead(param, (*spvDescriptorSet0.m_39)))
    {
        return;
    }
    float3 x = (*spvDescriptorSet0.m_39).particles[id].x_d.xyz;
    float3 param_1 = x;
    int3 param_2;
    float3 param_3;
    grid_local(param_1, param_2, param_3, (*spvDescriptorSet0.m_58));
    int3 base = param_2;
    float3 fx = param_3;
    float param_4 = fx.x;
    float3 wx = bspline(param_4);
    float param_5 = fx.y;
    float3 wy = bspline(param_5);
    float param_6 = fx.z;
    float3 wz = bspline(param_6);
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
        {
            for (int k = 0; k < 3; k++)
            {
                int3 node = base + int3(i, j, k);
                bool _212 = any(node < int3(0));
                bool _223;
                if (!_212)
                {
                    _223 = any(node >= (*spvDescriptorSet0.m_58).res_count.xyz);
                }
                else
                {
                    _223 = _212;
                }
                if (_223)
                {
                    continue;
                }
                float w = (wx[i] * wy[j]) * wz[k];
                int3 param_7 = node;
                int _258 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet0.m_242).grid_i[(node_index(param_7, (*spvDescriptorSet0.m_58)) * 4) + 0], int((w * (*spvDescriptorSet0.m_58).fluid.w) * 8388608.0), memory_order_relaxed);
            }
        }
    }
}

