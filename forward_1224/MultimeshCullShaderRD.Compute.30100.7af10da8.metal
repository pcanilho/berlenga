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

struct RecordsRef;
struct StatesRef;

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

struct Occlusion
{
    float4x4 view_projection;
    float2 pyramid_size;
    float pyramid_levels;
    float footprint_texels;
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

struct BatchEntry_1
{
    uint job;
    uint first_group;
    uint2 records_address;
    uint2 states_address;
    uint records_size;
    uint states_size;
};

struct RecordsRef
{
    float4 data[1];
};

struct StatesRef
{
    float4 data[1];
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

struct Lists
{
    uint data[1];
};

struct JobView
{
    spvUnsafeArray<float4, 6> planes;
    spvUnsafeArray<float4, 2> lod_edge;
    uint plane_count;
    uint receiver_mask;
    uint pad0;
    uint pad1;
    float4 texel;
};

struct JobView_1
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
    JobView_1 data[1];
};

struct Counters
{
    uint data[1];
};

struct VisibleMarks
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
float thin_rank(thread const float3& p_origin)
{
    uint3 v = as_type<uint3>(p_origin);
    uint h = (v.x * 747796405u) + 2891336453u;
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    h = (h >> 22u) ^ h;
    h ^= ((v.y * 1664525u) + 1013904223u);
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    h = (h >> 22u) ^ h;
    h ^= ((v.z * 22695477u) + 1u);
    h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
    h = (h >> 22u) ^ h;
    return float(h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
uint receiver_orderable(thread const float& p_value)
{
    uint b = as_type<uint>(p_value);
    uint _55;
    if ((b & 2147483648u) != 0u)
    {
        _55 = ~b;
    }
    else
    {
        _55 = b | 2147483648u;
    }
    return _55;
}

static inline __attribute__((always_inline))
bool shadow_received(thread const uint& p_mask, thread const float3& p_centre, thread const float3& p_extent, device ReceiverMasks& __restrict receiver_masks, device ReceiverGrids& __restrict receiver_grids)
{
    spvUnsafeArray<float4, 3> _80;
    _80[0] = receiver_masks.data[p_mask].to_light[0];
    _80[1] = receiver_masks.data[p_mask].to_light[1];
    _80[2] = receiver_masks.data[p_mask].to_light[2];
    spvUnsafeArray<float4, 3> to_light = _80;
    float4 window = receiver_masks.data[p_mask].extent;
    float3 lc = (p_centre * float3x3(float3(to_light[0].xyz), float3(to_light[1].xyz), float3(to_light[2].xyz))) + float3(to_light[0].w, to_light[1].w, to_light[2].w);
    float3 le = p_extent * float3x3(float3(abs(to_light[0].xyz)), float3(abs(to_light[1].xyz)), float3(abs(to_light[2].xyz)));
    float2 texel = (window.xy * 2.0) / float2(128.0);
    int2 c0 = clamp(int2(floor((((lc.xy - le.xy) - window.zw) + window.xy) / texel)), int2(0), int2(127));
    int2 c1 = clamp(int2(floor((((lc.xy + le.xy) + window.zw) + window.xy) / texel)), int2(0), int2(127));
    if ((((c1.x - c0.x) + 1) * ((c1.y - c0.y) + 1)) > 1024)
    {
        return true;
    }
    float param = -(lc.z + le.z);
    uint nearest = receiver_orderable(param);
    for (int y = c0.y; y <= c1.y; y++)
    {
        for (int x = c0.x; x <= c1.x; x++)
        {
            if (receiver_grids.data[((p_mask * 128u) * 128u) + ((uint(y) * 128u) + uint(x))] >= nearest)
            {
                return true;
            }
        }
    }
    return false;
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
uint band_start(thread const Job& j, thread const uint& p_band)
{
    if (j.views == 0u)
    {
        return p_band * j.count;
    }
    uint views = 0u;
    for (uint b = 0u; b < p_band; b++)
    {
        views += ((j.assembly.y >> (b * 4u)) & 15u);
    }
    return views * j.count;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint group = params.group_base + gl_WorkGroupID.x;
    uint lo = params.job;
    uint hi = (params.job + params.command_count) - 1u;
    device RecordsRef* records;
    device StatesRef* states;
    while (lo < hi)
    {
        uint mid = ((lo + hi) + 1u) >> 1u;
        if ((*spvDescriptorSet0.batch_entries).data[mid].first_group <= group)
        {
            lo = mid;
        }
        else
        {
            hi = mid - 1u;
        }
    }
    BatchEntry_1 _664;
    _664.job = (*spvDescriptorSet0.batch_entries).data[lo].job;
    _664.first_group = (*spvDescriptorSet0.batch_entries).data[lo].first_group;
    _664.records_address = (*spvDescriptorSet0.batch_entries).data[lo].records_address;
    _664.states_address = (*spvDescriptorSet0.batch_entries).data[lo].states_address;
    _664.records_size = (*spvDescriptorSet0.batch_entries).data[lo].records_size;
    _664.states_size = (*spvDescriptorSet0.batch_entries).data[lo].states_size;
    BatchEntry_1 entry = _664;
    records = reinterpret_cast<device RecordsRef*>(as_type<ulong>(entry.records_address));
    states = reinterpret_cast<device StatesRef*>(as_type<ulong>(entry.states_address));
    Job _696;
    _696.node[0] = (*spvDescriptorSet0.jobs).data[entry.job].node[0];
    _696.node[1] = (*spvDescriptorSet0.jobs).data[entry.job].node[1];
    _696.node[2] = (*spvDescriptorSet0.jobs).data[entry.job].node[2];
    _696.aabb_position = (*spvDescriptorSet0.jobs).data[entry.job].aabb_position;
    _696.aabb_size = (*spvDescriptorSet0.jobs).data[entry.job].aabb_size;
    _696.lod_position = (*spvDescriptorSet0.jobs).data[entry.job].lod_position;
    _696.lod_size = (*spvDescriptorSet0.jobs).data[entry.job].lod_size;
    _696.near_position = (*spvDescriptorSet0.jobs).data[entry.job].near_position;
    _696.near_size = (*spvDescriptorSet0.jobs).data[entry.job].near_size;
    _696.planes[0] = (*spvDescriptorSet0.jobs).data[entry.job].planes[0];
    _696.planes[1] = (*spvDescriptorSet0.jobs).data[entry.job].planes[1];
    _696.planes[2] = (*spvDescriptorSet0.jobs).data[entry.job].planes[2];
    _696.planes[3] = (*spvDescriptorSet0.jobs).data[entry.job].planes[3];
    _696.planes[4] = (*spvDescriptorSet0.jobs).data[entry.job].planes[4];
    _696.planes[5] = (*spvDescriptorSet0.jobs).data[entry.job].planes[5];
    _696.count = (*spvDescriptorSet0.jobs).data[entry.job].count;
    _696.stride = (*spvDescriptorSet0.jobs).data[entry.job].stride;
    _696.base = (*spvDescriptorSet0.jobs).data[entry.job].base;
    _696.format_2d = (*spvDescriptorSet0.jobs).data[entry.job].format_2d;
    _696.plane_count = (*spvDescriptorSet0.jobs).data[entry.job].plane_count;
    _696.list_offset = (*spvDescriptorSet0.jobs).data[entry.job].list_offset;
    _696.counter = (*spvDescriptorSet0.jobs).data[entry.job].counter;
    _696.flags = (*spvDescriptorSet0.jobs).data[entry.job].flags;
    _696.cull_flags = (*spvDescriptorSet0.jobs).data[entry.job].cull_flags;
    _696.state_time = (*spvDescriptorSet0.jobs).data[entry.job].state_time;
    _696.lod_bands = (*spvDescriptorSet0.jobs).data[entry.job].lod_bands;
    _696.lod_first = (*spvDescriptorSet0.jobs).data[entry.job].lod_first;
    _696.lod_eye = (*spvDescriptorSet0.jobs).data[entry.job].lod_eye;
    _696.lod_edge[0] = (*spvDescriptorSet0.jobs).data[entry.job].lod_edge[0];
    _696.lod_edge[1] = (*spvDescriptorSet0.jobs).data[entry.job].lod_edge[1];
    _696.range = (*spvDescriptorSet0.jobs).data[entry.job].range;
    _696.reject_offset = (*spvDescriptorSet0.jobs).data[entry.job].reject_offset;
    _696.receiver_mask = (*spvDescriptorSet0.jobs).data[entry.job].receiver_mask;
    _696.visible_base = (*spvDescriptorSet0.jobs).data[entry.job].visible_base;
    _696.views = (*spvDescriptorSet0.jobs).data[entry.job].views;
    _696.shadow_thin = (*spvDescriptorSet0.jobs).data[entry.job].shadow_thin;
    _696.assembly = (*spvDescriptorSet0.jobs).data[entry.job].assembly;
    _696.lod_light = (*spvDescriptorSet0.jobs).data[entry.job].lod_light;
    Job j = _696;
    uint index = ((group - entry.first_group) * 64u) + gl_LocalInvocationID.x;
    uint records_size = entry.records_size;
    uint states_size = entry.states_size;
    if (params.run == 2u)
    {
        bool _723 = j.reject_offset == 4294967295u;
        bool _737;
        if (!_723)
        {
            _737 = index >= (*spvDescriptorSet0.lists).data[j.reject_offset];
        }
        else
        {
            _737 = _723;
        }
        if (_737)
        {
            return;
        }
        index = (*spvDescriptorSet0.lists).data[(j.reject_offset + 1u) + index];
    }
    if (index >= j.count)
    {
        return;
    }
    uint ofs = j.base + (index * j.stride);
    uint rec_vec4s = (j.format_2d != 0u) ? 2u : 3u;
    if ((ofs + rec_vec4s) > records_size)
    {
        return;
    }
    ofs = min(ofs, (max(records_size, rec_vec4s) - rec_vec4s));
    float4x4 rec;
    if (j.format_2d != 0u)
    {
        rec = transpose(float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0)));
    }
    else
    {
        rec = transpose(float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(records->data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0)));
    }
    float4x4 node = transpose(float4x4(float4(j.node[0]), float4(j.node[1]), float4(j.node[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 m = node * rec;
    bool is_near = distance(m[3].xyz, j.lod_eye.xyz) < j.near_position.w;
    float3 _914;
    if (is_near)
    {
        _914 = j.near_size.xyz;
    }
    else
    {
        _914 = j.aabb_size.xyz;
    }
    float3 half_size = _914 * 0.5;
    float3 _930;
    if (is_near)
    {
        _930 = j.near_position.xyz;
    }
    else
    {
        _930 = j.aabb_position.xyz;
    }
    float3 centre = (m * float4(_930 + half_size, 1.0)).xyz;
    float3x3 am = float3x3(float3(abs(m[0].xyz)), float3(abs(m[1].xyz)), float3(abs(m[2].xyz)));
    float3 extent = (am * half_size) + float3(j.aabb_position.w);
    centre.y += ((j.aabb_size.w - j.near_size.w) * 0.5);
    extent.y += ((j.aabb_size.w + j.near_size.w) * 0.5);
    uint _1008;
    if (j.views == 0u)
    {
        _1008 = 1u;
    }
    else
    {
        _1008 = (j.views >> 24u) & 15u;
    }
    uint view_count = _1008;
    uint _1693;
    for (uint view = 0u; view < view_count; view++)
    {
        uint2 view_bands = uint2(0u, j.lod_bands - 1u);
        float thin_texel = j.shadow_thin.z;
        if (j.views != 0u)
        {
            uint _1057 = (j.views & 16777215u) + view;
            JobView _1061;
            _1061.planes[0] = (*spvDescriptorSet0.job_views).data[_1057].planes[0];
            _1061.planes[1] = (*spvDescriptorSet0.job_views).data[_1057].planes[1];
            _1061.planes[2] = (*spvDescriptorSet0.job_views).data[_1057].planes[2];
            _1061.planes[3] = (*spvDescriptorSet0.job_views).data[_1057].planes[3];
            _1061.planes[4] = (*spvDescriptorSet0.job_views).data[_1057].planes[4];
            _1061.planes[5] = (*spvDescriptorSet0.job_views).data[_1057].planes[5];
            _1061.lod_edge[0] = (*spvDescriptorSet0.job_views).data[_1057].lod_edge[0];
            _1061.lod_edge[1] = (*spvDescriptorSet0.job_views).data[_1057].lod_edge[1];
            _1061.plane_count = (*spvDescriptorSet0.job_views).data[_1057].plane_count;
            _1061.receiver_mask = (*spvDescriptorSet0.job_views).data[_1057].receiver_mask;
            _1061.pad0 = (*spvDescriptorSet0.job_views).data[_1057].pad0;
            _1061.pad1 = (*spvDescriptorSet0.job_views).data[_1057].pad1;
            _1061.texel = (*spvDescriptorSet0.job_views).data[_1057].texel;
            JobView jv = _1061;
            j.planes = jv.planes;
            j.plane_count = jv.plane_count;
            j.lod_edge = jv.lod_edge;
            j.receiver_mask = jv.receiver_mask;
            view_bands = uint2(jv.pad0, jv.pad1);
            thin_texel = jv.texel.x;
        }
        bool visible = true;
        bool hidden = false;
        uint ordered_band = 4294967295u;
        uint ordered_entry = 0u;
        bool _1094 = j.cull_flags != 4294967295u;
        bool _1104;
        if (_1094)
        {
            _1104 = (j.cull_flags + (index / 4u)) < states_size;
        }
        else
        {
            _1104 = _1094;
        }
        bool _1115;
        if (_1104)
        {
            _1115 = states->data[0].w == j.state_time;
        }
        else
        {
            _1115 = _1104;
        }
        bool _1133;
        if (_1115)
        {
            _1133 = states->data[min((j.cull_flags + (index / 4u)), (max(states_size, 1u) - 1u))][index % 4u] > 0.5;
        }
        else
        {
            _1133 = _1115;
        }
        if (_1133)
        {
            visible = false;
        }
        uint p = 0u;
        for (;;)
        {
            bool _1149;
            if (visible)
            {
                _1149 = p < j.plane_count;
            }
            else
            {
                _1149 = visible;
            }
            if (_1149)
            {
                float4 pl = j.planes[p];
                float r = dot(abs(pl.xyz), extent);
                if ((dot(pl.xyz, centre) - pl.w) > r)
                {
                    visible = false;
                    break;
                }
                p++;
                continue;
            }
            else
            {
                break;
            }
        }
        bool _1180;
        if (visible)
        {
            _1180 = j.shadow_thin.x > 0.0;
        }
        else
        {
            _1180 = visible;
        }
        if (_1180 && (thin_texel > 0.0))
        {
            float keep = fast::clamp(j.shadow_thin.x / thin_texel, j.shadow_thin.y, 1.0);
            bool _1195 = keep < 1.0;
            bool _1205;
            if (_1195)
            {
                float3 param = rec[3].xyz;
                _1205 = thin_rank(param) >= keep;
            }
            else
            {
                _1205 = _1195;
            }
            if (_1205)
            {
                visible = false;
            }
        }
        bool _1214;
        if (visible)
        {
            _1214 = j.receiver_mask != 4294967295u;
        }
        else
        {
            _1214 = visible;
        }
        bool _1226;
        if (_1214)
        {
            uint param_1 = j.receiver_mask;
            float3 param_2 = centre;
            float3 param_3 = extent;
            _1226 = !shadow_received(param_1, param_2, param_3, (*spvDescriptorSet0.receiver_masks), (*spvDescriptorSet0.receiver_grids));
        }
        else
        {
            _1226 = _1214;
        }
        if (_1226)
        {
            visible = false;
        }
        uint fade = 0u;
        if ((j.flags & 6u) != 0u)
        {
            float d = distance(m[3].xyz, j.lod_eye.xyz);
            bool _1248 = (j.flags & 4u) != 0u;
            bool _1256;
            if (_1248)
            {
                _1256 = d > j.range.z;
            }
            else
            {
                _1256 = _1248;
            }
            if (_1256)
            {
                bool _1266;
                if (visible)
                {
                    _1266 = d < j.range.w;
                }
                else
                {
                    _1266 = visible;
                }
                visible = _1266;
                float s = smoothstep(0.0, 1.0, (d - j.range.z) / fast::max(j.range.w - j.range.z, 9.9999999747524270787835121154785e-07));
                fade = uint(round(s * 127.0));
            }
            else
            {
                bool _1290 = (j.flags & 2u) != 0u;
                bool _1297;
                if (_1290)
                {
                    _1297 = d < j.range.y;
                }
                else
                {
                    _1297 = _1290;
                }
                if (_1297)
                {
                    bool _1307;
                    if (visible)
                    {
                        _1307 = d > j.range.x;
                    }
                    else
                    {
                        _1307 = visible;
                    }
                    visible = _1307;
                    float s_1 = smoothstep(0.0, 1.0, (d - j.range.x) / fast::max(j.range.y - j.range.x, 9.9999999747524270787835121154785e-07));
                    fade = 128u | uint(round(s_1 * 127.0));
                }
            }
            if ((fade == 128u) || (fade == 127u))
            {
                visible = false;
            }
        }
        bool _1338 = (j.flags & 8u) != 0u;
        bool _1344;
        if (_1338)
        {
            _1344 = params.run != 0u;
        }
        else
        {
            _1344 = _1338;
        }
        bool _1357;
        if (_1344)
        {
            bool _1349 = params.run != 3u;
            bool _1356;
            if (!_1349)
            {
                _1356 = j.reject_offset != 4294967295u;
            }
            else
            {
                _1356 = _1349;
            }
            _1357 = _1356;
        }
        else
        {
            _1357 = _1344;
        }
        bool opaque_run = _1357;
        bool _1367;
        if (visible)
        {
            _1367 = ((j.flags & 1u) != 0u) || opaque_run;
        }
        else
        {
            _1367 = visible;
        }
        bool _1373;
        if (_1367)
        {
            _1373 = (*spvDescriptorSet2.occlusion).footprint_texels > 0.5;
        }
        else
        {
            _1373 = _1367;
        }
        bool _1381;
        if (_1373)
        {
            float3 param_4 = centre;
            float3 param_5 = extent;
            _1381 = occluded(param_4, param_5, (*spvDescriptorSet2.occlusion), spvDescriptorSet2.depth_pyramid);
        }
        else
        {
            _1381 = _1373;
        }
        if (_1381)
        {
            visible = false;
            bool _1386 = params.run == 1u;
            bool _1392;
            if (_1386)
            {
                _1392 = params.phase_two_commands != 0u;
            }
            else
            {
                _1392 = _1386;
            }
            if (_1392)
            {
                uint _1403 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[params.phase_two_commands - 1u], 1u, memory_order_relaxed);
            }
            bool _1406 = params.run == 3u;
            bool _1413;
            if (_1406)
            {
                _1413 = (j.flags & 8u) != 0u;
            }
            else
            {
                _1413 = _1406;
            }
            bool _1419;
            if (_1413)
            {
                _1419 = j.reject_offset != 4294967295u;
            }
            else
            {
                _1419 = _1413;
            }
            if (_1419)
            {
                uint _1426 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.lists).data[j.reject_offset], 1u, memory_order_relaxed);
                uint r_1 = _1426;
                (*spvDescriptorSet0.lists).data[(j.reject_offset + 1u) + r_1] = index;
            }
        }
        if (visible || hidden)
        {
            uint band = 0u;
            if (j.lod_bands > 1u)
            {
                float3 lod_half = j.lod_size.xyz * 0.5;
                float3 lod_centre = (m * float4(j.lod_position.xyz + lod_half, 1.0)).xyz;
                float3 gap = fast::max(abs(j.lod_eye.xyz - lod_centre) - (am * lod_half), float3(0.0));
                float rec_scale = fast::max(fast::max(length(rec[0].xyz), length(rec[1].xyz)), length(rec[2].xyz));
                float eff = fast::max(length(gap) * j.lod_eye.w, j.lod_edge[1].w);
                if (j.lod_light.w > 0.0)
                {
                    float3 light_gap = fast::max(fast::max((centre - extent) - j.lod_light.xyz, j.lod_light.xyz - (centre + extent)), float3(0.0));
                    eff = fast::max(eff, length(light_gap) * j.lod_light.w);
                }
                eff /= fast::max(rec_scale, 9.9999999747524270787835121154785e-07);
                for (uint b = 1u; b < j.lod_bands; b++)
                {
                    if (eff < j.lod_edge[(b - 1u) >> 2u][(b - 1u) & 3u])
                    {
                        break;
                    }
                    band = b;
                }
            }
            band = clamp(band, view_bands.x, view_bands.y);
            uint empty_band = (j.flags >> 8u) & 15u;
            bool kept = (empty_band == 0u) || (band < empty_band);
            bool _1580 = params.visible_filter != 0u;
            bool _1587;
            if (_1580)
            {
                _1587 = j.visible_base != 4294967295u;
            }
            else
            {
                _1587 = _1580;
            }
            bool _1601;
            if (_1587)
            {
                bool _1593 = (j.flags & 1u) != 0u;
                bool _1600;
                if (!_1593)
                {
                    _1600 = params.run == 1u;
                }
                else
                {
                    _1600 = _1593;
                }
                _1601 = _1600;
            }
            else
            {
                _1601 = _1587;
            }
            if (_1601)
            {
                uint key = j.visible_base + index;
                bool marked = ((*spvDescriptorSet0.visible_marks).data[key >> 5u] & (1u << (key & 31u))) != 0u;
                bool _1628 = kept && (!marked);
                bool _1634;
                if (_1628)
                {
                    _1634 = params.run == 1u;
                }
                else
                {
                    _1634 = _1628;
                }
                bool _1640;
                if (_1634)
                {
                    _1640 = params.phase_two_commands != 0u;
                }
                else
                {
                    _1640 = _1634;
                }
                if (_1640)
                {
                    uint _1646 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[params.phase_two_commands], 1u, memory_order_relaxed);
                }
                kept = kept && marked;
            }
            bool _1658;
            if (kept)
            {
                _1658 = (j.flags & 16u) != 0u;
            }
            else
            {
                _1658 = kept;
            }
            if (_1658)
            {
                ordered_band = band;
                ordered_entry = index | (fade << 24u);
            }
            else
            {
                if (kept)
                {
                    uint _1677 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[j.counter + band], 1u, memory_order_relaxed);
                    uint slot = _1677;
                    Job param_6 = j;
                    uint param_7 = band;
                    if (j.views != 0u)
                    {
                        _1693 = view << 22u;
                    }
                    else
                    {
                        _1693 = 0u;
                    }
                    (*spvDescriptorSet0.lists).data[(j.list_offset + band_start(param_6, param_7)) + slot] = (index | _1693) | (fade << 24u);
                }
            }
        }
        if ((j.flags & 16u) != 0u)
        {
            for (uint b_1 = 0u; b_1 < j.lod_bands; b_1++)
            {
                (*spvDescriptorSet0.lists).data[(j.list_offset + (b_1 * j.count)) + index] = (b_1 == ordered_band) ? ordered_entry : 4294967295u;
            }
        }
    }
}

