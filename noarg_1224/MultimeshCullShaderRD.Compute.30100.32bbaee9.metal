#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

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

struct ClusterJob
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
    ClusterJob data[1];
};

struct ClusterCommands
{
    uint data[1];
};

struct ClusterCounts
{
    uint data[1];
};

struct SoftwareRasterList
{
    uint header[4];
    uint4 entries[1];
};

kernel void main0(device Jobs& __restrict jobs [[buffer(0)]], device Lists& __restrict lists [[buffer(1)]], device Counters& __restrict counters [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<uint, 64> order_live;
    Job _38;
    _38.node[0] = jobs.data[params.job].node[0];
    _38.node[1] = jobs.data[params.job].node[1];
    _38.node[2] = jobs.data[params.job].node[2];
    _38.aabb_position = jobs.data[params.job].aabb_position;
    _38.aabb_size = jobs.data[params.job].aabb_size;
    _38.lod_position = jobs.data[params.job].lod_position;
    _38.lod_size = jobs.data[params.job].lod_size;
    _38.near_position = jobs.data[params.job].near_position;
    _38.near_size = jobs.data[params.job].near_size;
    _38.planes[0] = jobs.data[params.job].planes[0];
    _38.planes[1] = jobs.data[params.job].planes[1];
    _38.planes[2] = jobs.data[params.job].planes[2];
    _38.planes[3] = jobs.data[params.job].planes[3];
    _38.planes[4] = jobs.data[params.job].planes[4];
    _38.planes[5] = jobs.data[params.job].planes[5];
    _38.count = jobs.data[params.job].count;
    _38.stride = jobs.data[params.job].stride;
    _38.base = jobs.data[params.job].base;
    _38.format_2d = jobs.data[params.job].format_2d;
    _38.plane_count = jobs.data[params.job].plane_count;
    _38.list_offset = jobs.data[params.job].list_offset;
    _38.counter = jobs.data[params.job].counter;
    _38.flags = jobs.data[params.job].flags;
    _38.cull_flags = jobs.data[params.job].cull_flags;
    _38.state_time = jobs.data[params.job].state_time;
    _38.lod_bands = jobs.data[params.job].lod_bands;
    _38.lod_first = jobs.data[params.job].lod_first;
    _38.lod_eye = jobs.data[params.job].lod_eye;
    _38.lod_edge[0] = jobs.data[params.job].lod_edge[0];
    _38.lod_edge[1] = jobs.data[params.job].lod_edge[1];
    _38.range = jobs.data[params.job].range;
    _38.reject_offset = jobs.data[params.job].reject_offset;
    _38.receiver_mask = jobs.data[params.job].receiver_mask;
    _38.visible_base = jobs.data[params.job].visible_base;
    _38.views = jobs.data[params.job].views;
    _38.shadow_thin = jobs.data[params.job].shadow_thin;
    _38.assembly = jobs.data[params.job].assembly;
    _38.lod_light = jobs.data[params.job].lod_light;
    Job j = _38;
    uint slots = j.count;
    uint lane = gl_LocalInvocationID.x;
    uint _90;
    uint _132;
    for (uint b = 0u; b < j.lod_bands; b++)
    {
        uint base = j.list_offset + (b * slots);
        uint kept = 0u;
        for (uint c0 = 0u; c0 < slots; c0 += 64u)
        {
            uint i = c0 + lane;
            if (i < slots)
            {
                _90 = lists.data[base + i];
            }
            else
            {
                _90 = 4294967295u;
            }
            uint e = _90;
            order_live[lane] = uint(e != 4294967295u);
            threadgroup_barrier(mem_flags::mem_device);
            uint rank = 0u;
            uint live = 0u;
            for (uint k = 0u; k < 64u; k++)
            {
                if (k < lane)
                {
                    _132 = order_live[k];
                }
                else
                {
                    _132 = 0u;
                }
                rank += _132;
                live += order_live[k];
            }
            if (e != 4294967295u)
            {
                lists.data[(base + kept) + rank] = e;
            }
            kept += live;
            threadgroup_barrier(mem_flags::mem_device);
        }
        if (lane == 0u)
        {
            counters.data[j.counter + b] = kept;
        }
    }
}

