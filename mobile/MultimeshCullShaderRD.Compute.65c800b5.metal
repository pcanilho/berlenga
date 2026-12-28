#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of the GLSL findLSB() function
template<typename T>
inline T spvFindLSB(T x)
{
    return select(ctz(x), T(-1), x == T(0));
}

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

struct CommandCounters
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

struct Counters
{
    uint data[1];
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

struct PartRange_1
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
    PartRange_1 ranges[1];
};

struct Commands
{
    uint data[1];
};

struct Lists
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

static inline __attribute__((always_inline))
uint assembly_thin_parts(thread const uint& word, thread const uint& level0)
{
    uint parts = word & 16777215u;
    uint _step = word >> 30u;
    if ((_step == 0u) || (parts == 0u))
    {
        return parts;
    }
    uint _43;
    if (_step == 1u)
    {
        _43 = 192u;
    }
    else
    {
        _43 = (_step == 2u) ? 128u : 96u;
    }
    uint mul = _43;
    for (uint i = 0u; (i < level0) && (parts > 1u); i++)
    {
        parts = ((parts * mul) + 255u) >> 8u;
    }
    return parts;
}

static inline __attribute__((always_inline))
uint assembly_band_parts(thread const uint4& assembly, thread const uint& band)
{
    uint lod = assembly.y;
    if (band > 0u)
    {
        uint levels = assembly.z;
        for (uint b = 1u; b < band; b++)
        {
            levels &= (levels - 1u);
        }
        lod = uint(int(spvFindLSB(levels)));
    }
    uint whole = assembly.w & 255u;
    uint _117;
    if (lod > whole)
    {
        _117 = lod - whole;
    }
    else
    {
        _117 = 0u;
    }
    uint param = assembly.x;
    uint param_1 = _117;
    return max(assembly_thin_parts(param, param_1), 1u);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint c = params.job + gl_GlobalInvocationID.x;
    if (c >= params.command_count)
    {
        return;
    }
    uint k = (*spvDescriptorSet0.command_counters).data[c];
    uint4 assembly = (*spvDescriptorSet0.jobs).data[k / 8u].assembly;
    uint4 param = assembly;
    uint param_1 = k % 8u;
    uint per = assembly_band_parts(param, param_1);
    if (params.run == 3u)
    {
        (*spvDescriptorSet0.counters).data[params.group_base + k] = (*spvDescriptorSet0.counters).data[k];
    }
    if ((assembly.w >> 8u) != 0u)
    {
        bool phase_2 = params.run == 2u;
        uint _221;
        if (phase_2)
        {
            _221 = params.phase_two_commands + c;
        }
        else
        {
            _221 = c;
        }
        uint at = _221;
        PartRange _246;
        _246.first_group = (*spvDescriptorSet0.part_ranges).ranges[at].first_group;
        _246.items = (*spvDescriptorSet0.part_ranges).ranges[at].items;
        _246.fresh = (*spvDescriptorSet0.part_ranges).ranges[at].fresh;
        _246.first_record = (*spvDescriptorSet0.part_ranges).ranges[at].first_record;
        _246.visible = (*spvDescriptorSet0.part_ranges).ranges[at].visible;
        _246.hidden = (*spvDescriptorSet0.part_ranges).ranges[at].hidden;
        _246.pad0 = (*spvDescriptorSet0.part_ranges).ranges[at].pad0;
        _246.pad1 = (*spvDescriptorSet0.part_ranges).ranges[at].pad1;
        PartRange r = _246;
        uint count = r.visible;
        uint first_instance = 2147483648u | ((*spvDescriptorSet0.part_ranges).region_base + (r.first_group * 64u));
        if (r.first_group == 4294967295u)
        {
            bool _276;
            if (phase_2)
            {
                _276 = (*spvDescriptorSet0.part_ranges).ranges[c].first_group == 4294967295u;
            }
            else
            {
                _276 = phase_2;
            }
            uint _277;
            if (_276)
            {
                _277 = (*spvDescriptorSet0.counters).data[params.group_base + k];
            }
            else
            {
                _277 = 0u;
            }
            uint first = _277;
            count = ((*spvDescriptorSet0.counters).data[k] - first) * per;
            first_instance = (((k % 8u) * (*spvDescriptorSet0.jobs).data[k / 8u].count) * (assembly.x & 16777215u)) + (first * per);
        }
        (*spvDescriptorSet0.commands).data[(at * 5u) + 0u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 0u];
        (*spvDescriptorSet0.commands).data[(at * 5u) + 1u] = count;
        (*spvDescriptorSet0.commands).data[(at * 5u) + 2u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 2u];
        (*spvDescriptorSet0.commands).data[(at * 5u) + 3u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 3u];
        (*spvDescriptorSet0.commands).data[(at * 5u) + 4u] = first_instance;
        return;
    }
    if (params.run == 2u)
    {
        uint first_1 = (*spvDescriptorSet0.counters).data[params.group_base + k];
        uint at_1 = (params.phase_two_commands + c) * 5u;
        (*spvDescriptorSet0.commands).data[at_1 + 0u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 0u];
        (*spvDescriptorSet0.commands).data[at_1 + 1u] = ((*spvDescriptorSet0.counters).data[k] - first_1) * per;
        (*spvDescriptorSet0.commands).data[at_1 + 2u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 2u];
        (*spvDescriptorSet0.commands).data[at_1 + 3u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 3u];
        (*spvDescriptorSet0.commands).data[at_1 + 4u] = (*spvDescriptorSet0.commands).data[(c * 5u) + 4u] + (first_1 * per);
        return;
    }
    (*spvDescriptorSet0.commands).data[(c * 5u) + 1u] = (*spvDescriptorSet0.counters).data[k] * per;
}

