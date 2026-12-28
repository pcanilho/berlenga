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

struct ClustersRef;
struct RecordsRef;

struct ClusterJob
{
    spvUnsafeArray<float4, 3> node;
    spvUnsafeArray<float4, 6> planes;
    float4 eye;
    uint plane_count;
    uint instance_job;
    uint cluster_count;
    uint record_count;
    uint command_offset;
    uint count_slot;
    uint flags;
    uint band;
    uint counters;
    uint cluster_list;
    float lod_threshold;
    float lod_floor;
    float4 lod_eye;
    uint drawn_bits;
    float displacement;
    float sw_pixel_scale;
    float sw_max_edge;
    float4 lod_light;
};

struct ClusterBatchEntry
{
    uint job;
    uint first_group;
    uint items;
    uint first_fill_group;
    uint2 records_address;
    uint2 clusters_address;
    uint records_size;
    uint pad0;
    uint pad1;
    uint pad2;
};

struct ClusterBatch
{
    uint args[3];
    uint groups;
    uint frame_groups;
    uint pad0;
    uint pad1;
    uint pad2;
    ClusterBatchEntry entries[1];
};

struct ClustersRef
{
    uint data[1];
};

struct Occlusion
{
    float4x4 view_projection;
    float2 pyramid_size;
    float pyramid_levels;
    float footprint_texels;
};

struct ClusterBatchEntry_1
{
    uint job;
    uint first_group;
    uint items;
    uint first_fill_group;
    uint2 records_address;
    uint2 clusters_address;
    uint records_size;
    uint pad0;
    uint pad1;
    uint pad2;
};

struct Params
{
    uint job;
    uint command_count;
    uint run;
    uint phase_two_commands;
    uint visible_filter;
    uint group_base;
    uint group_clusters;
    uint parts_shadow_after;
};

struct RecordsRef
{
    float4 data[1];
};

struct ClusterJob_1
{
    float4 node[3];
    float4 planes[6];
    float4 eye;
    uint plane_count;
    uint instance_job;
    uint cluster_count;
    uint record_count;
    uint command_offset;
    uint count_slot;
    uint flags;
    uint band;
    uint counters;
    uint cluster_list;
    float lod_threshold;
    float lod_floor;
    float4 lod_eye;
    uint drawn_bits;
    float displacement;
    float sw_pixel_scale;
    float sw_max_edge;
    float4 lod_light;
};

struct ClusterJobs
{
    ClusterJob_1 data[1];
};

struct Job
{
    spvUnsafeArray<float4, 3> node;
    float4 aabb_position;
    float4 aabb_size;
    float4 lod_position;
    float4 lod_size;
    float4 near_position;
    float4 near_size;
    spvUnsafeArray<float4, 6> planes;
    uint count;
    uint stride;
    uint base;
    uint format_2d;
    uint plane_count;
    uint list_offset;
    uint counter;
    uint flags;
    uint cull_flags;
    float state_time;
    uint lod_bands;
    uint lod_first;
    float4 lod_eye;
    spvUnsafeArray<float4, 2> lod_edge;
    float4 range;
    uint reject_offset;
    uint receiver_mask;
    uint visible_base;
    uint views;
    float4 shadow_thin;
    uint4 assembly;
    float4 lod_light;
};

struct Job_1
{
    float4 node[3];
    float4 aabb_position;
    float4 aabb_size;
    float4 lod_position;
    float4 lod_size;
    float4 near_position;
    float4 near_size;
    float4 planes[6];
    uint count;
    uint stride;
    uint base;
    uint format_2d;
    uint plane_count;
    uint list_offset;
    uint counter;
    uint flags;
    uint cull_flags;
    float state_time;
    uint lod_bands;
    uint lod_first;
    float4 lod_eye;
    float4 lod_edge[2];
    float4 range;
    uint reject_offset;
    uint receiver_mask;
    uint visible_base;
    uint views;
    float4 shadow_thin;
    uint4 assembly;
    float4 lod_light;
};

struct Jobs
{
    Job_1 data[1];
};

struct Counters
{
    uint data[1];
};

struct Lists
{
    uint data[1];
};

struct SoftwareRasterList
{
    uint header[4];
    uint4 entries[1];
};

struct ClusterCounts
{
    uint data[1];
};

struct Commands
{
    uint data[1];
};

struct CommandCounters
{
    uint data[1];
};

struct PhaseOneCounters
{
    uint data[1];
};

struct ReceiverMask
{
    float4 to_light[3];
    float4 extent;
    float4 range;
};

struct ReceiverMasks
{
    ReceiverMask data[1];
};

struct ReceiverGrids
{
    uint data[1];
};

struct VisibleMarks
{
    uint data[1];
};

struct JobView
{
    float4 planes[6];
    float4 lod_edge[2];
    uint plane_count;
    uint receiver_mask;
    uint pad0;
    uint pad1;
    float4 texel;
};

struct JobViews
{
    JobView data[1];
};

struct BatchEntry
{
    uint job;
    uint first_group;
    uint2 records_address;
    uint2 states_address;
    uint records_size;
    uint states_size;
};

struct BatchEntries
{
    BatchEntry data[1];
};

struct PartJob
{
    uint2 records_address;
    uint2 parts_address;
    uint records_size;
    uint parts_size;
    uint custom_offset;
    uint state_base;
    float4 box_centre;
    float4 box_half;
    uint2 states_address;
    uint states_size;
    uint state_per;
    float4 lean;
};

struct PartJobs
{
    PartJob data[1];
};

struct PartRange
{
    uint first_group;
    uint items;
    uint fresh;
    uint first_record;
    uint visible;
    uint hidden;
    uint pad0;
    uint pad1;
};

struct PartRanges
{
    uint args[3];
    uint used;
    uint first;
    uint given;
    uint capacity;
    uint table_base;
    uint region_base;
    uint tested;
    uint kept;
    uint uncut;
    uint shadow_groups;
    uint shadow_groups_most;
    PartRange ranges[1];
};

struct ClusterCommands
{
    uint data[1];
};

struct spvDescriptorSetBuffer0
{
    device Jobs* __restrict jobs [[id(0)]];
    device Lists* __restrict lists [[id(1)]];
    device Counters* __restrict counters [[id(2)]];
    device Commands* __restrict commands [[id(3)]];
    device CommandCounters* __restrict command_counters [[id(4)]];
    device ClusterJobs* __restrict cluster_jobs [[id(5)]];
    device ClusterCommands* __restrict cluster_commands [[id(6)]];
    device PhaseOneCounters* __restrict phase_one_counters [[id(7)]];
    device ReceiverMasks* __restrict receiver_masks [[id(8)]];
    device ReceiverGrids* __restrict receiver_grids [[id(9)]];
    device VisibleMarks* __restrict visible_marks [[id(10)]];
    device ClusterBatch* __restrict cluster_batch [[id(11)]];
    device JobViews* __restrict job_views [[id(12)]];
    device BatchEntries* __restrict batch_entries [[id(13)]];
    device ClusterCounts* __restrict cluster_counts [[id(14)]];
    device SoftwareRasterList* __restrict sw_list [[id(15)]];
    device PartJobs* __restrict part_jobs [[id(16)]];
    device PartRanges* __restrict part_ranges [[id(17)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> depth_pyramid [[id(0)]];
    constant Occlusion* occlusion [[id(1)]];
};

static inline __attribute__((always_inline))
uint cluster_batch_entry(thread const uint& p_first, thread const uint& p_count, thread const uint& p_group, thread const bool& p_fill, device ClusterBatch& __restrict cluster_batch)
{
    uint lo = p_first;
    uint hi = (p_first + p_count) - 1u;
    uint _113;
    while (lo < hi)
    {
        uint mid = ((lo + hi) + 1u) >> 1u;
        if (p_fill)
        {
            _113 = cluster_batch.entries[mid].first_fill_group;
        }
        else
        {
            _113 = cluster_batch.entries[mid].first_group;
        }
        if (_113 <= p_group)
        {
            lo = mid;
        }
        else
        {
            hi = mid - 1u;
        }
    }
    return lo;
}

static inline __attribute__((always_inline))
float4 cluster_vec4(thread const uint& p_at, device ClustersRef* thread & clusters, thread uint& clusters_size)
{
    return as_type<float4>(uint4(clusters->data[min(p_at, (clusters_size - 1u))], clusters->data[min((p_at + 1u), (clusters_size - 1u))], clusters->data[min((p_at + 2u), (clusters_size - 1u))], clusters->data[min((p_at + 3u), (clusters_size - 1u))]));
}

static inline __attribute__((always_inline))
float cluster_lod_distance(thread const ClusterJob& p_job, thread const float3& p_centre, thread const float& p_radius)
{
    float d = fast::max((distance(p_centre, p_job.lod_eye.xyz) - p_radius) * p_job.lod_eye.w, fast::max(p_job.lod_floor, 9.9999999747524270787835121154785e-07));
    if (p_job.lod_light.w > 0.0)
    {
        d = fast::max(d, (distance(p_centre, p_job.lod_light.xyz) - p_radius) * p_job.lod_light.w);
    }
    return d;
}

static inline __attribute__((always_inline))
bool occluded(thread const float3& p_centre, thread const float3& p_extent, constant Occlusion& occlusion, texture2d<float> depth_pyramid)
{
    float2 lo = float2(1000000015047466219876688855040.0);
    float2 hi = float2(-1000000015047466219876688855040.0);
    float nearest = 0.0;
    for (int i = 0; i < 8; i++)
    {
        float3 corner = p_centre + (p_extent * float3(((i & 1) != 0) ? 1.0 : (-1.0), ((i & 2) != 0) ? 1.0 : (-1.0), ((i & 4) != 0) ? 1.0 : (-1.0)));
        float4 clip = occlusion.view_projection * float4(corner, 1.0);
        if (clip.w <= 9.9999997473787516355514526367188e-06)
        {
            return false;
        }
        float3 ndc = clip.xyz / float3(clip.w);
        lo = fast::min(lo, ndc.xy);
        hi = fast::max(hi, ndc.xy);
        nearest = fast::max(nearest, ndc.z);
    }
    if (nearest >= 1.0)
    {
        return false;
    }
    float2 last = ceil(occlusion.pyramid_size) - float2(1.0);
    float2 t0 = fast::clamp((((lo * 0.5) + float2(0.5)) * occlusion.pyramid_size) - float2(1.0), float2(0.0), last);
    float2 t1 = fast::clamp((((hi * 0.5) + float2(0.5)) * occlusion.pyramid_size) + float2(1.0), float2(0.0), last);
    float span = fast::max(t1.x - t0.x, t1.y - t0.y);
    int level0 = clamp(int(ceil(log2(fast::max(span / (occlusion.footprint_texels - 1.0), 1.0)))), 0, int(occlusion.pyramid_levels) - 1);
    int2 a = int2(t0) >> int2(level0);
    int2 b = int2(t1) >> int2(level0);
    for (int y = a.y; y <= b.y; y++)
    {
        for (int x = a.x; x <= b.x; x++)
        {
            if (depth_pyramid.read(uint2(int2(x, y)), level0).x <= nearest)
            {
                return false;
            }
        }
    }
    return true;
}

static inline __attribute__((always_inline))
uint2 cluster_range(thread const uint& p_row, device ClustersRef* thread & clusters, thread uint& clusters_size)
{
    return uint2(clusters->data[min((p_row + 5u), (clusters_size - 1u))], ((clusters->data[min((p_row + 6u), (clusters_size - 1u))] & 65535u) + 1u) * 3u);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint group = (gl_WorkGroupID.y * 65535u) + gl_WorkGroupID.x;
    device ClustersRef* clusters;
    uint clusters_size;
    device RecordsRef* records;
    if (group >= (*spvDescriptorSet0.cluster_batch).groups)
    {
        return;
    }
    uint param = params.job;
    uint param_1 = params.command_count;
    uint param_2 = group;
    bool param_3 = false;
    uint _460 = cluster_batch_entry(param, param_1, param_2, param_3, (*spvDescriptorSet0.cluster_batch));
    ClusterBatchEntry_1 _464;
    _464.job = (*spvDescriptorSet0.cluster_batch).entries[_460].job;
    _464.first_group = (*spvDescriptorSet0.cluster_batch).entries[_460].first_group;
    _464.items = (*spvDescriptorSet0.cluster_batch).entries[_460].items;
    _464.first_fill_group = (*spvDescriptorSet0.cluster_batch).entries[_460].first_fill_group;
    _464.records_address = (*spvDescriptorSet0.cluster_batch).entries[_460].records_address;
    _464.clusters_address = (*spvDescriptorSet0.cluster_batch).entries[_460].clusters_address;
    _464.records_size = (*spvDescriptorSet0.cluster_batch).entries[_460].records_size;
    _464.pad0 = (*spvDescriptorSet0.cluster_batch).entries[_460].pad0;
    _464.pad1 = (*spvDescriptorSet0.cluster_batch).entries[_460].pad1;
    _464.pad2 = (*spvDescriptorSet0.cluster_batch).entries[_460].pad2;
    ClusterBatchEntry_1 entry = _464;
    records = reinterpret_cast<device RecordsRef*>(as_type<ulong>(entry.records_address));
    clusters = reinterpret_cast<device ClustersRef*>(as_type<ulong>(entry.clusters_address));
    clusters_size = clusters->data[3];
    uint job = entry.job;
    uint gid = ((group - entry.first_group) * 64u) + gl_LocalInvocationID.x;
    if (gid >= entry.items)
    {
        return;
    }
    ClusterJob _514;
    _514.node[0] = (*spvDescriptorSet0.cluster_jobs).data[job].node[0];
    _514.node[1] = (*spvDescriptorSet0.cluster_jobs).data[job].node[1];
    _514.node[2] = (*spvDescriptorSet0.cluster_jobs).data[job].node[2];
    _514.planes[0] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[0];
    _514.planes[1] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[1];
    _514.planes[2] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[2];
    _514.planes[3] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[3];
    _514.planes[4] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[4];
    _514.planes[5] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[5];
    _514.eye = (*spvDescriptorSet0.cluster_jobs).data[job].eye;
    _514.plane_count = (*spvDescriptorSet0.cluster_jobs).data[job].plane_count;
    _514.instance_job = (*spvDescriptorSet0.cluster_jobs).data[job].instance_job;
    _514.cluster_count = (*spvDescriptorSet0.cluster_jobs).data[job].cluster_count;
    _514.record_count = (*spvDescriptorSet0.cluster_jobs).data[job].record_count;
    _514.command_offset = (*spvDescriptorSet0.cluster_jobs).data[job].command_offset;
    _514.count_slot = (*spvDescriptorSet0.cluster_jobs).data[job].count_slot;
    _514.flags = (*spvDescriptorSet0.cluster_jobs).data[job].flags;
    _514.band = (*spvDescriptorSet0.cluster_jobs).data[job].band;
    _514.counters = (*spvDescriptorSet0.cluster_jobs).data[job].counters;
    _514.cluster_list = (*spvDescriptorSet0.cluster_jobs).data[job].cluster_list;
    _514.lod_threshold = (*spvDescriptorSet0.cluster_jobs).data[job].lod_threshold;
    _514.lod_floor = (*spvDescriptorSet0.cluster_jobs).data[job].lod_floor;
    _514.lod_eye = (*spvDescriptorSet0.cluster_jobs).data[job].lod_eye;
    _514.drawn_bits = (*spvDescriptorSet0.cluster_jobs).data[job].drawn_bits;
    _514.displacement = (*spvDescriptorSet0.cluster_jobs).data[job].displacement;
    _514.sw_pixel_scale = (*spvDescriptorSet0.cluster_jobs).data[job].sw_pixel_scale;
    _514.sw_max_edge = (*spvDescriptorSet0.cluster_jobs).data[job].sw_max_edge;
    _514.lod_light = (*spvDescriptorSet0.cluster_jobs).data[job].lod_light;
    ClusterJob cj = _514;
    if (gid >= (cj.record_count * cj.cluster_count))
    {
        return;
    }
    uint slot = gid / cj.cluster_count;
    uint ci = gid - (slot * cj.cluster_count);
    float4x4 m = transpose(float4x4(float4(cj.node[0]), float4(cj.node[1]), float4(cj.node[2]), float4(0.0, 0.0, 0.0, 1.0)));
    if (cj.instance_job != 4294967295u)
    {
        Job _591;
        _591.node[0] = (*spvDescriptorSet0.jobs).data[cj.instance_job].node[0];
        _591.node[1] = (*spvDescriptorSet0.jobs).data[cj.instance_job].node[1];
        _591.node[2] = (*spvDescriptorSet0.jobs).data[cj.instance_job].node[2];
        _591.aabb_position = (*spvDescriptorSet0.jobs).data[cj.instance_job].aabb_position;
        _591.aabb_size = (*spvDescriptorSet0.jobs).data[cj.instance_job].aabb_size;
        _591.lod_position = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_position;
        _591.lod_size = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_size;
        _591.near_position = (*spvDescriptorSet0.jobs).data[cj.instance_job].near_position;
        _591.near_size = (*spvDescriptorSet0.jobs).data[cj.instance_job].near_size;
        _591.planes[0] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[0];
        _591.planes[1] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[1];
        _591.planes[2] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[2];
        _591.planes[3] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[3];
        _591.planes[4] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[4];
        _591.planes[5] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[5];
        _591.count = (*spvDescriptorSet0.jobs).data[cj.instance_job].count;
        _591.stride = (*spvDescriptorSet0.jobs).data[cj.instance_job].stride;
        _591.base = (*spvDescriptorSet0.jobs).data[cj.instance_job].base;
        _591.format_2d = (*spvDescriptorSet0.jobs).data[cj.instance_job].format_2d;
        _591.plane_count = (*spvDescriptorSet0.jobs).data[cj.instance_job].plane_count;
        _591.list_offset = (*spvDescriptorSet0.jobs).data[cj.instance_job].list_offset;
        _591.counter = (*spvDescriptorSet0.jobs).data[cj.instance_job].counter;
        _591.flags = (*spvDescriptorSet0.jobs).data[cj.instance_job].flags;
        _591.cull_flags = (*spvDescriptorSet0.jobs).data[cj.instance_job].cull_flags;
        _591.state_time = (*spvDescriptorSet0.jobs).data[cj.instance_job].state_time;
        _591.lod_bands = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_bands;
        _591.lod_first = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_first;
        _591.lod_eye = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_eye;
        _591.lod_edge[0] = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_edge[0];
        _591.lod_edge[1] = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_edge[1];
        _591.range = (*spvDescriptorSet0.jobs).data[cj.instance_job].range;
        _591.reject_offset = (*spvDescriptorSet0.jobs).data[cj.instance_job].reject_offset;
        _591.receiver_mask = (*spvDescriptorSet0.jobs).data[cj.instance_job].receiver_mask;
        _591.visible_base = (*spvDescriptorSet0.jobs).data[cj.instance_job].visible_base;
        _591.views = (*spvDescriptorSet0.jobs).data[cj.instance_job].views;
        _591.shadow_thin = (*spvDescriptorSet0.jobs).data[cj.instance_job].shadow_thin;
        _591.assembly = (*spvDescriptorSet0.jobs).data[cj.instance_job].assembly;
        _591.lod_light = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_light;
        Job j = _591;
        if (slot >= (*spvDescriptorSet0.counters).data[j.counter + cj.band])
        {
            return;
        }
        uint index = (*spvDescriptorSet0.lists).data[(j.list_offset + (cj.band * j.count)) + slot] & 16777215u;
        uint ofs = j.base + (index * j.stride);
        uint rec_vec4s = (j.format_2d != 0u) ? 2u : 3u;
        ofs = min(ofs, (max(entry.records_size, rec_vec4s) - rec_vec4s));
        float4x4 rec;
        if (j.format_2d != 0u)
        {
            rec = transpose(float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0)));
        }
        else
        {
            rec = transpose(float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(records->data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0)));
        }
        m = m * rec;
    }
    uint row = 4u + (ci * 10u);
    uint param_4 = row;
    float4 sphere = cluster_vec4(param_4, clusters, clusters_size);
    float3 col_len = float3(length(m[0].xyz), length(m[1].xyz), length(m[2].xyz));
    float scale = fast::max(fast::max(col_len.x, col_len.y), col_len.z);
    uint own_group = clusters->data[min(1u, (clusters_size - 1u))] + (clusters->data[min((row + 7u), (clusters_size - 1u))] * 5u);
    float own_error = as_type<float>(clusters->data[min((own_group + 4u), (clusters_size - 1u))]);
    uint finer = clusters->data[min((row + 8u), (clusters_size - 1u))];
    if ((own_error < 3.0000000054977557577780399428115e+38) || (finer != 4294967295u))
    {
        bool finer_fine_enough = false;
        bool self_too_coarse = true;
        if (cj.lod_threshold > 0.0)
        {
            if (own_error < 3.0000000054977557577780399428115e+38)
            {
                uint param_5 = own_group;
                float4 own_sphere = cluster_vec4(param_5, clusters, clusters_size);
                ClusterJob param_6 = cj;
                float3 param_7 = (m * float4(own_sphere.xyz, 1.0)).xyz;
                float param_8 = own_sphere.w * scale;
                self_too_coarse = ((own_error * scale) / cluster_lod_distance(param_6, param_7, param_8)) > cj.lod_threshold;
            }
            if (finer != 4294967295u)
            {
                uint finer_group = clusters->data[min(1u, (clusters_size - 1u))] + (finer * 5u);
                uint param_9 = finer_group;
                float4 finer_sphere = cluster_vec4(param_9, clusters, clusters_size);
                ClusterJob param_10 = cj;
                float3 param_11 = (m * float4(finer_sphere.xyz, 1.0)).xyz;
                float param_12 = finer_sphere.w * scale;
                finer_fine_enough = ((as_type<float>(clusters->data[min((finer_group + 4u), (clusters_size - 1u))]) * scale) / cluster_lod_distance(param_10, param_11, param_12)) <= cj.lod_threshold;
            }
        }
        bool _904 = !self_too_coarse;
        bool _913;
        if (!_904)
        {
            _913 = (finer != 4294967295u) && (!finer_fine_enough);
        }
        else
        {
            _913 = _904;
        }
        if (_913)
        {
            return;
        }
    }
    float3 centre = (m * float4(sphere.xyz, 1.0)).xyz;
    float radius = ((sphere.w + cj.displacement) * scale) + cj.eye.w;
    bool visible = true;
    for (uint p = 0u; p < cj.plane_count; p++)
    {
        if ((dot(cj.planes[p].xyz, centre) - cj.planes[p].w) > radius)
        {
            visible = false;
            break;
        }
    }
    bool _974;
    if (visible)
    {
        _974 = (cj.flags & 1u) != 0u;
    }
    else
    {
        _974 = visible;
    }
    bool _980;
    if (_974)
    {
        _980 = cj.eye.w == 0.0;
    }
    else
    {
        _980 = _974;
    }
    bool _994;
    if (_980)
    {
        _994 = determinant(float3x3(m[0].xyz, m[1].xyz, m[2].xyz)) > 0.0;
    }
    else
    {
        _994 = _980;
    }
    bool _1009;
    if (_994)
    {
        _1009 = fast::min(fast::min(col_len.x, col_len.y), col_len.z) > (scale * 0.9900000095367431640625);
    }
    else
    {
        _1009 = _994;
    }
    if (_1009)
    {
        int4 packed_cone = (int4(int(clusters->data[min((row + 4u), (clusters_size - 1u))])) << int4(24, 16, 8, 0)) >> int4(24);
        float4 cone = float4(packed_cone) / float4(127.0);
        float3 to_centre = centre - cj.eye.xyz;
        if (dot(to_centre, (float3x3(m[0].xyz, m[1].xyz, m[2].xyz) * cone.xyz) / float3(scale)) >= ((cone.w * length(to_centre)) + radius))
        {
            visible = false;
        }
    }
    bool _1073 = (cj.flags & 4u) != 0u;
    bool _1079;
    if (_1073)
    {
        _1079 = params.run != 0u;
    }
    else
    {
        _1079 = _1073;
    }
    bool _1092;
    if (_1079)
    {
        bool _1084 = params.run != 3u;
        bool _1091;
        if (!_1084)
        {
            _1091 = cj.drawn_bits != 4294967295u;
        }
        else
        {
            _1091 = _1084;
        }
        _1092 = _1091;
    }
    else
    {
        _1092 = _1079;
    }
    bool opaque_run = _1092;
    bool _1102;
    if (visible)
    {
        _1102 = ((cj.flags & 2u) != 0u) || opaque_run;
    }
    else
    {
        _1102 = visible;
    }
    bool _1108;
    if (_1102)
    {
        _1108 = (*spvDescriptorSet2.occlusion).footprint_texels > 0.5;
    }
    else
    {
        _1108 = _1102;
    }
    bool _1117;
    if (_1108)
    {
        float3 param_13 = centre;
        float3 param_14 = float3(radius);
        _1117 = occluded(param_13, param_14, (*spvDescriptorSet2.occlusion), spvDescriptorSet2.depth_pyramid);
    }
    else
    {
        _1117 = _1108;
    }
    if (_1117)
    {
        visible = false;
    }
    bool _1123 = (cj.flags & 4u) != 0u;
    bool _1129;
    if (_1123)
    {
        _1129 = cj.drawn_bits != 4294967295u;
    }
    else
    {
        _1129 = _1123;
    }
    if (_1129)
    {
        uint bit = (slot * cj.cluster_count) + ci;
        if ((params.run == 3u) && visible)
        {
            uint _1156 = atomic_fetch_or_explicit((device atomic_uint*)&(*spvDescriptorSet0.lists).data[cj.drawn_bits + (bit / 32u)], 1u << (bit % 32u), memory_order_relaxed);
        }
        else
        {
            bool _1162 = (params.run == 2u) && visible;
            bool _1177;
            if (_1162)
            {
                _1177 = ((*spvDescriptorSet0.lists).data[cj.drawn_bits + (bit / 32u)] & (1u << (bit % 32u))) != 0u;
            }
            else
            {
                _1177 = _1162;
            }
            if (_1177)
            {
                visible = false;
            }
        }
    }
    bool _1188;
    if (visible)
    {
        _1188 = (cj.flags & 16u) != 0u;
    }
    else
    {
        _1188 = visible;
    }
    bool _1194;
    if (_1188)
    {
        _1194 = params.run != 1u;
    }
    else
    {
        _1194 = _1188;
    }
    if (_1194)
    {
        float depth = dot(centre - cj.eye.xyz, -cj.planes[0].xyz);
        bool in_front = (dot(cj.planes[0].xyz, centre) - cj.planes[0].w) < (-radius);
        uint param_15 = row;
        uint2 range = cluster_range(param_15, clusters, clusters_size);
        float longest_edge = float2(as_type<half2>(clusters->data[min((row + 6u), (clusters_size - 1u))])).y;
        float radius_px = (radius * cj.sw_pixel_scale) / fast::max(depth, 9.9999999747524270787835121154785e-07);
        float edge_px = radius_px * sqrt(6.283185482025146484375 / float(range.y / 3u));
        if (((cj.flags & 32u) != 0u) && (longest_edge > 0.0))
        {
            edge_px = ((longest_edge * scale) * cj.sw_pixel_scale) / fast::max(depth - radius, 9.9999999747524270787835121154785e-07);
        }
        bool _1278 = in_front && (radius_px <= 32.0);
        bool _1286;
        if (_1278)
        {
            _1286 = edge_px <= cj.sw_max_edge;
        }
        else
        {
            _1286 = _1278;
        }
        if (_1286)
        {
            uint _1296 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.sw_list).header[0], 1u, memory_order_relaxed);
            uint at = _1296;
            if (at < (*spvDescriptorSet0.sw_list).header[3])
            {
                (*spvDescriptorSet0.sw_list).entries[at] = uint4(job, range, 0u);
                return;
            }
        }
    }
    if (visible)
    {
        uint _1325 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.cluster_counts).data[cj.counters + ci], 1u, memory_order_relaxed);
        uint k = _1325;
        if (cj.instance_job != 4294967295u)
        {
            Job _1336;
            _1336.node[0] = (*spvDescriptorSet0.jobs).data[cj.instance_job].node[0];
            _1336.node[1] = (*spvDescriptorSet0.jobs).data[cj.instance_job].node[1];
            _1336.node[2] = (*spvDescriptorSet0.jobs).data[cj.instance_job].node[2];
            _1336.aabb_position = (*spvDescriptorSet0.jobs).data[cj.instance_job].aabb_position;
            _1336.aabb_size = (*spvDescriptorSet0.jobs).data[cj.instance_job].aabb_size;
            _1336.lod_position = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_position;
            _1336.lod_size = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_size;
            _1336.near_position = (*spvDescriptorSet0.jobs).data[cj.instance_job].near_position;
            _1336.near_size = (*spvDescriptorSet0.jobs).data[cj.instance_job].near_size;
            _1336.planes[0] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[0];
            _1336.planes[1] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[1];
            _1336.planes[2] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[2];
            _1336.planes[3] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[3];
            _1336.planes[4] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[4];
            _1336.planes[5] = (*spvDescriptorSet0.jobs).data[cj.instance_job].planes[5];
            _1336.count = (*spvDescriptorSet0.jobs).data[cj.instance_job].count;
            _1336.stride = (*spvDescriptorSet0.jobs).data[cj.instance_job].stride;
            _1336.base = (*spvDescriptorSet0.jobs).data[cj.instance_job].base;
            _1336.format_2d = (*spvDescriptorSet0.jobs).data[cj.instance_job].format_2d;
            _1336.plane_count = (*spvDescriptorSet0.jobs).data[cj.instance_job].plane_count;
            _1336.list_offset = (*spvDescriptorSet0.jobs).data[cj.instance_job].list_offset;
            _1336.counter = (*spvDescriptorSet0.jobs).data[cj.instance_job].counter;
            _1336.flags = (*spvDescriptorSet0.jobs).data[cj.instance_job].flags;
            _1336.cull_flags = (*spvDescriptorSet0.jobs).data[cj.instance_job].cull_flags;
            _1336.state_time = (*spvDescriptorSet0.jobs).data[cj.instance_job].state_time;
            _1336.lod_bands = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_bands;
            _1336.lod_first = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_first;
            _1336.lod_eye = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_eye;
            _1336.lod_edge[0] = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_edge[0];
            _1336.lod_edge[1] = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_edge[1];
            _1336.range = (*spvDescriptorSet0.jobs).data[cj.instance_job].range;
            _1336.reject_offset = (*spvDescriptorSet0.jobs).data[cj.instance_job].reject_offset;
            _1336.receiver_mask = (*spvDescriptorSet0.jobs).data[cj.instance_job].receiver_mask;
            _1336.visible_base = (*spvDescriptorSet0.jobs).data[cj.instance_job].visible_base;
            _1336.views = (*spvDescriptorSet0.jobs).data[cj.instance_job].views;
            _1336.shadow_thin = (*spvDescriptorSet0.jobs).data[cj.instance_job].shadow_thin;
            _1336.assembly = (*spvDescriptorSet0.jobs).data[cj.instance_job].assembly;
            _1336.lod_light = (*spvDescriptorSet0.jobs).data[cj.instance_job].lod_light;
            Job j_1 = _1336;
            (*spvDescriptorSet0.lists).data[(cj.cluster_list + (ci * cj.record_count)) + k] = (*spvDescriptorSet0.lists).data[(j_1.list_offset + (cj.band * j_1.count)) + slot];
        }
    }
}

