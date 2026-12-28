#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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
    device PartJobs* __restrict part_jobs [[id(6)]];
    device PartRanges* __restrict part_ranges [[id(7)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint pass_first = (*spvDescriptorSet0.part_ranges).first + (*spvDescriptorSet0.part_ranges).given;
    uint capacity = (*spvDescriptorSet0.part_ranges).capacity - min((*spvDescriptorSet0.part_ranges).given, (params.parts_shadow_after - min(pass_first, params.parts_shadow_after)));
    if (gl_LocalInvocationID.x == 0u)
    {
        uint first = pass_first;
        uint used = min((*spvDescriptorSet0.part_ranges).used, capacity);
        (*spvDescriptorSet0.part_ranges).first = first;
        (*spvDescriptorSet0.part_ranges).used = used;
        (*spvDescriptorSet0.part_ranges).given = used - first;
        bool _74 = params.parts_shadow_after != 0u;
        bool _81;
        if (_74)
        {
            _81 = (*spvDescriptorSet0.part_ranges).uncut > 0u;
        }
        else
        {
            _81 = _74;
        }
        if (_81)
        {
            (*spvDescriptorSet0.part_ranges).shadow_groups_most = max((*spvDescriptorSet0.part_ranges).shadow_groups_most, (*spvDescriptorSet0.part_ranges).shadow_groups);
        }
        (*spvDescriptorSet0.part_ranges).args[0] = min((used - first), 1024u);
        (*spvDescriptorSet0.part_ranges).args[1] = (((used - first) + 1024u) - 1u) / 1024u;
    }
}

