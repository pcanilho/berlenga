#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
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

struct Pack
{
    uint data[1];
};

struct Job
{
    float3x4 node;
    spvUnsafeArray<float4, 6> planes;
    float4 eye;
    float4 lod_eye;
    uint cluster_count;
    uint visible_offset;
    uint plane_count;
    uint flags;
    float lod_threshold;
    float lod_floor;
    uint pad0;
    uint pad1;
};

struct Job_1
{
    float3x4 node;
    float4 planes[6];
    float4 eye;
    float4 lod_eye;
    uint cluster_count;
    uint visible_offset;
    uint plane_count;
    uint flags;
    float lod_threshold;
    float lod_floor;
    uint pad0;
    uint pad1;
};

struct Jobs
{
    Job_1 data[1];
};

struct Params
{
    uint job;
    uint job_end;
    uint capacity;
    uint visible_offset;
};

struct JobState
{
    uint clusters;
    uint indices;
    uint base;
    uint pad;
};

struct State
{
    uint used;
    uint needed;
    uint pad0;
    uint pad1;
    JobState jobs[1];
};

struct Visible
{
    uint cluster;
    uint offset;
};

struct VisibleClusters
{
    Visible data[1];
};

struct Visible_1
{
    uint cluster;
    uint offset;
};

struct spvDescriptorSetBuffer0
{
    device Jobs* __restrict jobs [[id(0)]];
    device State* __restrict state [[id(1)]];
    device VisibleClusters* __restrict visible_clusters [[id(2)]];
};

struct spvDescriptorSetBuffer1
{
    device Pack* __restrict pack [[id(0)]];
};

static inline __attribute__((always_inline))
float4 pack_vec4(thread const uint& p_at, device Pack& __restrict pack)
{
    return as_type<float4>(uint4(pack.data[p_at], pack.data[p_at + 1u], pack.data[p_at + 2u], pack.data[p_at + 3u]));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    Job _65;
    _65.node = (*spvDescriptorSet0.jobs).data[params.job].node;
    _65.planes[0] = (*spvDescriptorSet0.jobs).data[params.job].planes[0];
    _65.planes[1] = (*spvDescriptorSet0.jobs).data[params.job].planes[1];
    _65.planes[2] = (*spvDescriptorSet0.jobs).data[params.job].planes[2];
    _65.planes[3] = (*spvDescriptorSet0.jobs).data[params.job].planes[3];
    _65.planes[4] = (*spvDescriptorSet0.jobs).data[params.job].planes[4];
    _65.planes[5] = (*spvDescriptorSet0.jobs).data[params.job].planes[5];
    _65.eye = (*spvDescriptorSet0.jobs).data[params.job].eye;
    _65.lod_eye = (*spvDescriptorSet0.jobs).data[params.job].lod_eye;
    _65.cluster_count = (*spvDescriptorSet0.jobs).data[params.job].cluster_count;
    _65.visible_offset = (*spvDescriptorSet0.jobs).data[params.job].visible_offset;
    _65.plane_count = (*spvDescriptorSet0.jobs).data[params.job].plane_count;
    _65.flags = (*spvDescriptorSet0.jobs).data[params.job].flags;
    _65.lod_threshold = (*spvDescriptorSet0.jobs).data[params.job].lod_threshold;
    _65.lod_floor = (*spvDescriptorSet0.jobs).data[params.job].lod_floor;
    _65.pad0 = (*spvDescriptorSet0.jobs).data[params.job].pad0;
    _65.pad1 = (*spvDescriptorSet0.jobs).data[params.job].pad1;
    Job j = _65;
    uint ci = gl_GlobalInvocationID.x;
    if (ci >= j.cluster_count)
    {
        return;
    }
    uint row = 4u + (ci * 10u);
    uint param = row;
    float4 sphere = pack_vec4(param, (*spvDescriptorSet1.pack));
    uint own_group = (*spvDescriptorSet1.pack).data[1] + ((*spvDescriptorSet1.pack).data[row + 7u] * 5u);
    uint finer = (*spvDescriptorSet1.pack).data[row + 8u];
    float own_error = as_type<float>((*spvDescriptorSet1.pack).data[own_group + 4u]);
    float4x4 m = transpose(float4x4(float4(j.node[0]), float4(j.node[1]), float4(j.node[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3 col_len = float3(length(m[0].xyz), length(m[1].xyz), length(m[2].xyz));
    float scale = fast::max(fast::max(col_len.x, col_len.y), col_len.z);
    if ((own_error < 3.0000000054977557577780399428115e+38) || (finer != 4294967295u))
    {
        bool self_too_coarse = true;
        bool finer_fine_enough = false;
        if (j.lod_threshold > 0.0)
        {
            if (own_error < 3.0000000054977557577780399428115e+38)
            {
                uint param_1 = own_group;
                float4 own_sphere = pack_vec4(param_1, (*spvDescriptorSet1.pack));
                float d = distance((m * float4(own_sphere.xyz, 1.0)).xyz, j.lod_eye.xyz) - (own_sphere.w * scale);
                self_too_coarse = ((own_error * scale) / fast::max(d * j.lod_eye.w, fast::max(j.lod_floor, 9.9999999747524270787835121154785e-07))) > j.lod_threshold;
            }
            if (finer != 4294967295u)
            {
                uint finer_group = (*spvDescriptorSet1.pack).data[1] + (finer * 5u);
                uint param_2 = finer_group;
                float4 finer_sphere = pack_vec4(param_2, (*spvDescriptorSet1.pack));
                float d_1 = distance((m * float4(finer_sphere.xyz, 1.0)).xyz, j.lod_eye.xyz) - (finer_sphere.w * scale);
                finer_fine_enough = ((as_type<float>((*spvDescriptorSet1.pack).data[finer_group + 4u]) * scale) / fast::max(d_1 * j.lod_eye.w, fast::max(j.lod_floor, 9.9999999747524270787835121154785e-07))) <= j.lod_threshold;
            }
        }
        bool _297 = !self_too_coarse;
        bool _306;
        if (!_297)
        {
            _306 = (finer != 4294967295u) && (!finer_fine_enough);
        }
        else
        {
            _306 = _297;
        }
        if (_306)
        {
            return;
        }
    }
    float3 centre = (m * float4(sphere.xyz, 1.0)).xyz;
    float radius = (sphere.w * scale) + j.eye.w;
    for (uint p = 0u; p < j.plane_count; p++)
    {
        if ((dot(j.planes[p].xyz, centre) - j.planes[p].w) > radius)
        {
            return;
        }
    }
    bool _360 = (j.flags & 1u) != 0u;
    bool _374;
    if (_360)
    {
        _374 = determinant(float3x3(m[0].xyz, m[1].xyz, m[2].xyz)) > 0.0;
    }
    else
    {
        _374 = _360;
    }
    bool _389;
    if (_374)
    {
        _389 = fast::min(fast::min(col_len.x, col_len.y), col_len.z) > (scale * 0.9900000095367431640625);
    }
    else
    {
        _389 = _374;
    }
    if (_389)
    {
        int4 packed_cone = (int4(int((*spvDescriptorSet1.pack).data[row + 4u])) << int4(24, 16, 8, 0)) >> int4(24);
        float4 cone = float4(packed_cone) / float4(127.0);
        float3 to_centre = centre - j.eye.xyz;
        if (dot(to_centre, (float3x3(m[0].xyz, m[1].xyz, m[2].xyz) * cone.xyz) / float3(scale)) >= ((cone.w * length(to_centre)) + radius))
        {
            return;
        }
    }
    uint _455 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.state).jobs[params.job].clusters, 1u, memory_order_relaxed);
    uint k = _455;
    uint _468 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.state).jobs[params.job].indices, (((*spvDescriptorSet1.pack).data[row + 6u] & 127u) * 3u) + 3u, memory_order_relaxed);
    uint at = _468;
    Visible_1 _482 = Visible_1{ ci, at };
    Visible _485;
    _485.cluster = _482.cluster;
    _485.offset = _482.offset;
    (*spvDescriptorSet0.visible_clusters).data[j.visible_offset + k] = _485;
}

