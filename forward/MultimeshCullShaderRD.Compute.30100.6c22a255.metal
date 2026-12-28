#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

// Implementation of the GLSL findLSB() function
template<typename T>
inline T spvFindLSB(T x)
{
    return select(ctz(x), T(-1), x == T(0));
}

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

struct Counters
{
    uint data[1];
};

struct PhaseOneCounters
{
    uint data[1];
};

struct Lists
{
    uint data[1];
};

struct Commands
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
    uint pass_first = (*spvDescriptorSet0.part_ranges).first + (*spvDescriptorSet0.part_ranges).given;
    uint capacity = (*spvDescriptorSet0.part_ranges).capacity - min((*spvDescriptorSet0.part_ranges).given, (params.parts_shadow_after - min(pass_first, params.parts_shadow_after)));
    uint c = params.job + gl_GlobalInvocationID.x;
    if (c >= params.command_count)
    {
        return;
    }
    uint k = (*spvDescriptorSet0.command_counters).data[c];
    uint4 assembly = (*spvDescriptorSet0.jobs).data[k / 8u].assembly;
    if ((assembly.w >> 8u) == 0u)
    {
        return;
    }
    bool _221 = params.visible_filter != 0u;
    bool _232;
    if (_221)
    {
        _232 = ((*spvDescriptorSet0.jobs).data[k / 8u].flags & 32u) != 0u;
    }
    else
    {
        _232 = _221;
    }
    if (_232)
    {
        return;
    }
    PartRange_1 r = PartRange_1{ 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    uint at = c;
    uint records_kept = (*spvDescriptorSet0.counters).data[k];
    uint hidden = 0u;
    if (params.run == 2u)
    {
        at = params.phase_two_commands + c;
        r.first_record = (*spvDescriptorSet0.phase_one_counters).data[k];
        records_kept -= r.first_record;
        uint _278;
        if ((*spvDescriptorSet0.part_ranges).ranges[c].first_group != 4294967295u)
        {
            _278 = (*spvDescriptorSet0.part_ranges).ranges[c].hidden;
        }
        else
        {
            _278 = 0u;
        }
        hidden = _278;
    }
    uint4 param = assembly;
    uint param_1 = k % 8u;
    r.fresh = records_kept * assembly_band_parts(param, param_1);
    r.items = r.fresh + hidden;
    uint groups = (r.items + 63u) / 64u;
    if (groups > 0u)
    {
        if (params.parts_shadow_after != 0u)
        {
            uint _320 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).shadow_groups, groups, memory_order_relaxed);
        }
        uint first = 4294967295u;
        bool _324 = groups <= capacity;
        bool _331;
        if (_324)
        {
            _331 = (*spvDescriptorSet0.part_ranges).used < capacity;
        }
        else
        {
            _331 = _324;
        }
        if (_331)
        {
            uint _336 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).used, groups, memory_order_relaxed);
            first = _336;
            for (uint g = first; g < min((first + groups), capacity); g++)
            {
                (*spvDescriptorSet0.lists).data[(*spvDescriptorSet0.part_ranges).table_base + g] = ((first + groups) <= capacity) ? at : 4294967295u;
            }
        }
        bool _371 = first < capacity;
        bool _379;
        if (_371)
        {
            _379 = (first + groups) <= capacity;
        }
        else
        {
            _379 = _371;
        }
        r.first_group = _379 ? first : 4294967295u;
        uint _388;
        if (r.first_group == 4294967295u)
        {
            _388 = r.items;
        }
        else
        {
            _388 = 0u;
        }
        uint _395 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).uncut, _388, memory_order_relaxed);
    }
    PartRange _400;
    _400.first_group = r.first_group;
    _400.items = r.items;
    _400.fresh = r.fresh;
    _400.first_record = r.first_record;
    _400.visible = r.visible;
    _400.hidden = r.hidden;
    _400.pad0 = r.pad0;
    _400.pad1 = r.pad1;
    (*spvDescriptorSet0.part_ranges).ranges[at] = _400;
}

