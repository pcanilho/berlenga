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

struct ReceiverMask
{
    float4 to_light[3];
    float4 extent;
    float grid[4096];
};

struct ReceiverMasks
{
    ReceiverMask data[1];
};

struct spvDescriptorSetBuffer0
{
    device Jobs* __restrict jobs [[id(0)]];
    device Lists* __restrict lists [[id(1)]];
    device Counters* __restrict counters [[id(2)]];
    device Commands* __restrict commands [[id(3)]];
    device CommandCounters* __restrict command_counters [[id(4)]];
    device ReceiverMasks* __restrict receiver_masks [[id(5)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<uint, 64> order_live;
    Job _38;
    _38.node[0] = (*spvDescriptorSet0.jobs).data[params.job].node[0];
    _38.node[1] = (*spvDescriptorSet0.jobs).data[params.job].node[1];
    _38.node[2] = (*spvDescriptorSet0.jobs).data[params.job].node[2];
    _38.aabb_position = (*spvDescriptorSet0.jobs).data[params.job].aabb_position;
    _38.aabb_size = (*spvDescriptorSet0.jobs).data[params.job].aabb_size;
    _38.lod_position = (*spvDescriptorSet0.jobs).data[params.job].lod_position;
    _38.lod_size = (*spvDescriptorSet0.jobs).data[params.job].lod_size;
    _38.near_position = (*spvDescriptorSet0.jobs).data[params.job].near_position;
    _38.near_size = (*spvDescriptorSet0.jobs).data[params.job].near_size;
    _38.planes[0] = (*spvDescriptorSet0.jobs).data[params.job].planes[0];
    _38.planes[1] = (*spvDescriptorSet0.jobs).data[params.job].planes[1];
    _38.planes[2] = (*spvDescriptorSet0.jobs).data[params.job].planes[2];
    _38.planes[3] = (*spvDescriptorSet0.jobs).data[params.job].planes[3];
    _38.planes[4] = (*spvDescriptorSet0.jobs).data[params.job].planes[4];
    _38.planes[5] = (*spvDescriptorSet0.jobs).data[params.job].planes[5];
    _38.count = (*spvDescriptorSet0.jobs).data[params.job].count;
    _38.stride = (*spvDescriptorSet0.jobs).data[params.job].stride;
    _38.base = (*spvDescriptorSet0.jobs).data[params.job].base;
    _38.format_2d = (*spvDescriptorSet0.jobs).data[params.job].format_2d;
    _38.plane_count = (*spvDescriptorSet0.jobs).data[params.job].plane_count;
    _38.list_offset = (*spvDescriptorSet0.jobs).data[params.job].list_offset;
    _38.counter = (*spvDescriptorSet0.jobs).data[params.job].counter;
    _38.flags = (*spvDescriptorSet0.jobs).data[params.job].flags;
    _38.cull_flags = (*spvDescriptorSet0.jobs).data[params.job].cull_flags;
    _38.state_time = (*spvDescriptorSet0.jobs).data[params.job].state_time;
    _38.lod_bands = (*spvDescriptorSet0.jobs).data[params.job].lod_bands;
    _38.lod_first = (*spvDescriptorSet0.jobs).data[params.job].lod_first;
    _38.lod_eye = (*spvDescriptorSet0.jobs).data[params.job].lod_eye;
    _38.lod_edge[0] = (*spvDescriptorSet0.jobs).data[params.job].lod_edge[0];
    _38.lod_edge[1] = (*spvDescriptorSet0.jobs).data[params.job].lod_edge[1];
    _38.range = (*spvDescriptorSet0.jobs).data[params.job].range;
    _38.reject_offset = (*spvDescriptorSet0.jobs).data[params.job].reject_offset;
    _38.receiver_mask = (*spvDescriptorSet0.jobs).data[params.job].receiver_mask;
    _38.visible_base = (*spvDescriptorSet0.jobs).data[params.job].visible_base;
    _38.views = (*spvDescriptorSet0.jobs).data[params.job].views;
    _38.shadow_thin = (*spvDescriptorSet0.jobs).data[params.job].shadow_thin;
    _38.assembly = (*spvDescriptorSet0.jobs).data[params.job].assembly;
    _38.lod_light = (*spvDescriptorSet0.jobs).data[params.job].lod_light;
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
                _90 = (*spvDescriptorSet0.lists).data[base + i];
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
                (*spvDescriptorSet0.lists).data[(base + kept) + rank] = e;
            }
            kept += live;
            threadgroup_barrier(mem_flags::mem_device);
        }
        if (lane == 0u)
        {
            (*spvDescriptorSet0.counters).data[j.counter + b] = kept;
        }
    }
}

