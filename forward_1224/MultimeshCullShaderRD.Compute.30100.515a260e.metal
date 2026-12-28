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

struct ClusterCounts
{
    uint data[1];
};

struct ClusterCommands
{
    uint data[1];
};

struct Job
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
    Job data[1];
};

struct RecordsRef
{
    float4 data[1];
};

struct Lists
{
    uint data[1];
};

struct Counters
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

struct SoftwareRasterList
{
    uint header[4];
    uint4 entries[1];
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

static inline __attribute__((always_inline))
uint cluster_batch_entry(thread const uint& p_first, thread const uint& p_count, thread const uint& p_group, thread const bool& p_fill, device ClusterBatch& __restrict cluster_batch)
{
    uint lo = p_first;
    uint hi = (p_first + p_count) - 1u;
    uint _45;
    while (lo < hi)
    {
        uint mid = ((lo + hi) + 1u) >> 1u;
        if (p_fill)
        {
            _45 = cluster_batch.entries[mid].first_fill_group;
        }
        else
        {
            _45 = cluster_batch.entries[mid].first_group;
        }
        if (_45 <= p_group)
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
uint2 cluster_range(thread const uint& p_row, device ClustersRef* thread & clusters, thread uint& clusters_size)
{
    return uint2(clusters->data[min((p_row + 5u), (clusters_size - 1u))], ((clusters->data[min((p_row + 6u), (clusters_size - 1u))] & 65535u) + 1u) * 3u);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint group = params.group_base + gl_WorkGroupID.x;
    uint param = params.job;
    uint param_1 = params.command_count;
    uint param_2 = group;
    bool param_3 = true;
    uint _142 = cluster_batch_entry(param, param_1, param_2, param_3, (*spvDescriptorSet0.cluster_batch));
    ClusterBatchEntry_1 _146;
    _146.job = (*spvDescriptorSet0.cluster_batch).entries[_142].job;
    _146.first_group = (*spvDescriptorSet0.cluster_batch).entries[_142].first_group;
    _146.items = (*spvDescriptorSet0.cluster_batch).entries[_142].items;
    _146.first_fill_group = (*spvDescriptorSet0.cluster_batch).entries[_142].first_fill_group;
    _146.records_address = (*spvDescriptorSet0.cluster_batch).entries[_142].records_address;
    _146.clusters_address = (*spvDescriptorSet0.cluster_batch).entries[_142].clusters_address;
    _146.records_size = (*spvDescriptorSet0.cluster_batch).entries[_142].records_size;
    _146.pad0 = (*spvDescriptorSet0.cluster_batch).entries[_142].pad0;
    _146.pad1 = (*spvDescriptorSet0.cluster_batch).entries[_142].pad1;
    _146.pad2 = (*spvDescriptorSet0.cluster_batch).entries[_142].pad2;
    ClusterBatchEntry_1 entry = _146;
    device ClustersRef* clusters = reinterpret_cast<device ClustersRef*>(as_type<ulong>(entry.clusters_address));
    uint clusters_size = clusters->data[3];
    uint job = entry.job;
    uint ci = ((group - entry.first_fill_group) * 64u) + gl_LocalInvocationID.x;
    ClusterJob _186;
    _186.node[0] = (*spvDescriptorSet0.cluster_jobs).data[job].node[0];
    _186.node[1] = (*spvDescriptorSet0.cluster_jobs).data[job].node[1];
    _186.node[2] = (*spvDescriptorSet0.cluster_jobs).data[job].node[2];
    _186.planes[0] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[0];
    _186.planes[1] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[1];
    _186.planes[2] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[2];
    _186.planes[3] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[3];
    _186.planes[4] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[4];
    _186.planes[5] = (*spvDescriptorSet0.cluster_jobs).data[job].planes[5];
    _186.eye = (*spvDescriptorSet0.cluster_jobs).data[job].eye;
    _186.plane_count = (*spvDescriptorSet0.cluster_jobs).data[job].plane_count;
    _186.instance_job = (*spvDescriptorSet0.cluster_jobs).data[job].instance_job;
    _186.cluster_count = (*spvDescriptorSet0.cluster_jobs).data[job].cluster_count;
    _186.record_count = (*spvDescriptorSet0.cluster_jobs).data[job].record_count;
    _186.command_offset = (*spvDescriptorSet0.cluster_jobs).data[job].command_offset;
    _186.count_slot = (*spvDescriptorSet0.cluster_jobs).data[job].count_slot;
    _186.flags = (*spvDescriptorSet0.cluster_jobs).data[job].flags;
    _186.band = (*spvDescriptorSet0.cluster_jobs).data[job].band;
    _186.counters = (*spvDescriptorSet0.cluster_jobs).data[job].counters;
    _186.cluster_list = (*spvDescriptorSet0.cluster_jobs).data[job].cluster_list;
    _186.lod_threshold = (*spvDescriptorSet0.cluster_jobs).data[job].lod_threshold;
    _186.lod_floor = (*spvDescriptorSet0.cluster_jobs).data[job].lod_floor;
    _186.lod_eye = (*spvDescriptorSet0.cluster_jobs).data[job].lod_eye;
    _186.drawn_bits = (*spvDescriptorSet0.cluster_jobs).data[job].drawn_bits;
    _186.displacement = (*spvDescriptorSet0.cluster_jobs).data[job].displacement;
    _186.sw_pixel_scale = (*spvDescriptorSet0.cluster_jobs).data[job].sw_pixel_scale;
    _186.sw_max_edge = (*spvDescriptorSet0.cluster_jobs).data[job].sw_max_edge;
    _186.lod_light = (*spvDescriptorSet0.cluster_jobs).data[job].lod_light;
    ClusterJob cj = _186;
    device RecordsRef* records;
    if (ci >= cj.cluster_count)
    {
        return;
    }
    uint n = (*spvDescriptorSet0.cluster_counts).data[cj.counters + ci];
    if (n == 0u)
    {
        return;
    }
    uint param_4 = 4u + (ci * 10u);
    uint2 range = cluster_range(param_4, clusters, clusters_size);
    uint _227 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.cluster_counts).data[cj.count_slot], 1u, memory_order_relaxed);
    uint at = cj.command_offset + (_227 * 5u);
    (*spvDescriptorSet0.cluster_commands).data[at + 0u] = range.y;
    (*spvDescriptorSet0.cluster_commands).data[at + 1u] = n;
    (*spvDescriptorSet0.cluster_commands).data[at + 2u] = range.x;
    (*spvDescriptorSet0.cluster_commands).data[at + 3u] = 0u;
    uint _259;
    if (cj.instance_job != 4294967295u)
    {
        _259 = (cj.cluster_list + (ci * cj.record_count)) - (*spvDescriptorSet0.jobs).data[cj.instance_job].list_offset;
    }
    else
    {
        uint _291;
        if ((cj.flags & 64u) != 0u)
        {
            _291 = cj.cluster_list;
        }
        else
        {
            uint _302;
            if ((cj.flags & 8u) != 0u)
            {
                _302 = range.x / 3u;
            }
            else
            {
                _302 = 0u;
            }
            _291 = _302;
        }
        _259 = _291;
    }
    (*spvDescriptorSet0.cluster_commands).data[at + 4u] = _259;
}

