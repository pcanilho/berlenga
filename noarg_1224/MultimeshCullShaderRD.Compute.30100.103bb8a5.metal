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

struct Clusters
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

static inline __attribute__((always_inline))
uint2 cluster_range(thread const uint& p_row, device Clusters& __restrict clusters)
{
    return uint2(clusters.data[p_row + 5u], ((clusters.data[p_row + 6u] & 65535u) + 1u) * 3u);
}

kernel void main0(device Clusters& __restrict clusters [[buffer(0)]], device ClusterJobs& __restrict cluster_jobs [[buffer(1)]], device ClusterCounts& __restrict cluster_counts [[buffer(2)]], device ClusterCommands& __restrict cluster_commands [[buffer(3)]], device Jobs& __restrict jobs [[buffer(4)]], constant Params& params [[buffer(5)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint job = params.job;
    uint ci = gl_GlobalInvocationID.x;
    if (params.group_clusters != 0u)
    {
        job += (ci / params.group_clusters);
        ci %= params.group_clusters;
        if (job >= (params.job + params.command_count))
        {
            return;
        }
    }
    ClusterJob _100;
    _100.node[0] = cluster_jobs.data[job].node[0];
    _100.node[1] = cluster_jobs.data[job].node[1];
    _100.node[2] = cluster_jobs.data[job].node[2];
    _100.planes[0] = cluster_jobs.data[job].planes[0];
    _100.planes[1] = cluster_jobs.data[job].planes[1];
    _100.planes[2] = cluster_jobs.data[job].planes[2];
    _100.planes[3] = cluster_jobs.data[job].planes[3];
    _100.planes[4] = cluster_jobs.data[job].planes[4];
    _100.planes[5] = cluster_jobs.data[job].planes[5];
    _100.eye = cluster_jobs.data[job].eye;
    _100.plane_count = cluster_jobs.data[job].plane_count;
    _100.instance_job = cluster_jobs.data[job].instance_job;
    _100.cluster_count = cluster_jobs.data[job].cluster_count;
    _100.record_count = cluster_jobs.data[job].record_count;
    _100.command_offset = cluster_jobs.data[job].command_offset;
    _100.count_slot = cluster_jobs.data[job].count_slot;
    _100.flags = cluster_jobs.data[job].flags;
    _100.band = cluster_jobs.data[job].band;
    _100.counters = cluster_jobs.data[job].counters;
    _100.cluster_list = cluster_jobs.data[job].cluster_list;
    _100.lod_threshold = cluster_jobs.data[job].lod_threshold;
    _100.lod_floor = cluster_jobs.data[job].lod_floor;
    _100.lod_eye = cluster_jobs.data[job].lod_eye;
    _100.drawn_bits = cluster_jobs.data[job].drawn_bits;
    _100.displacement = cluster_jobs.data[job].displacement;
    _100.sw_pixel_scale = cluster_jobs.data[job].sw_pixel_scale;
    _100.sw_max_edge = cluster_jobs.data[job].sw_max_edge;
    _100.lod_light = cluster_jobs.data[job].lod_light;
    ClusterJob cj = _100;
    if (ci >= cj.cluster_count)
    {
        return;
    }
    uint n = cluster_counts.data[cj.counters + ci];
    if (n == 0u)
    {
        return;
    }
    uint param = 4u + (ci * 10u);
    uint2 range = cluster_range(param, clusters);
    uint _143 = atomic_fetch_add_explicit((device atomic_uint*)&cluster_counts.data[cj.count_slot], 1u, memory_order_relaxed);
    uint at = cj.command_offset + (_143 * 5u);
    cluster_commands.data[at + 0u] = range.y;
    cluster_commands.data[at + 1u] = n;
    cluster_commands.data[at + 2u] = range.x;
    cluster_commands.data[at + 3u] = 0u;
    uint _175;
    if (cj.instance_job != 4294967295u)
    {
        _175 = (cj.cluster_list + (ci * cj.record_count)) - jobs.data[cj.instance_job].list_offset;
    }
    else
    {
        uint _208;
        if ((cj.flags & 64u) != 0u)
        {
            _208 = cj.cluster_list;
        }
        else
        {
            uint _219;
            if ((cj.flags & 8u) != 0u)
            {
                _219 = range.x / 3u;
            }
            else
            {
                _219 = 0u;
            }
            _208 = _219;
        }
        _175 = _208;
    }
    cluster_commands.data[at + 4u] = _175;
}

