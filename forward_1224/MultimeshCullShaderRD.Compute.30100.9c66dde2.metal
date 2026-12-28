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

// Implementation of the GLSL findLSB() function
template<typename T>
inline T spvFindLSB(T x)
{
    return select(ctz(x), T(-1), x == T(0));
}

struct RecordsRef;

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

struct Lists
{
    uint data[1];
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

struct PartJob_1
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
    PartJob_1 data[1];
};

struct RecordsRef
{
    float4 data[1];
};

struct Counters
{
    uint data[1];
};

struct Commands
{
    uint data[1];
};

struct PhaseOneCounters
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
uint assembly_thin_parts(thread const uint& word, thread const uint& level0)
{
    uint parts = word & 16777215u;
    uint _step = word >> 30u;
    if ((_step == 0u) || (parts == 0u))
    {
        return parts;
    }
    uint _757;
    if (_step == 1u)
    {
        _757 = 192u;
    }
    else
    {
        _757 = (_step == 2u) ? 128u : 96u;
    }
    uint mul = _757;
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
    uint _826;
    if (lod > whole)
    {
        _826 = lod - whole;
    }
    else
    {
        _826 = 0u;
    }
    uint param = assembly.x;
    uint param_1 = _826;
    return max(assembly_thin_parts(param, param_1), 1u);
}

static inline __attribute__((always_inline))
bool part_lean(thread const PartJob& pj, thread const float4& s0, thread const float4& s1, thread const float4& s2, thread const float& weight, thread const float& size, thread const float& far, thread float3x3& r_turn, thread float& r_grow)
{
    r_turn = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    r_grow = 0.0;
    bool _68 = s1.x != 0.0;
    bool _76;
    if (!_68)
    {
        _76 = s1.y != 0.0;
    }
    else
    {
        _76 = _68;
    }
    bool _84;
    if (!_76)
    {
        _84 = s1.w != 0.0;
    }
    else
    {
        _84 = _76;
    }
    bool _91;
    if (!_84)
    {
        _91 = s2.x != 0.0;
    }
    else
    {
        _91 = _84;
    }
    if (_91)
    {
        return false;
    }
    float ws = length(s0.xz);
    if (ws > 9.9999997473787516355514526367188e-05)
    {
        float2 wd = s0.xz / float2(ws);
        float2 lean = (wd * (s0.y + s2.z)) + (float2(-wd.y, wd.x) * s2.w);
        float len = length(lean);
        if (len > 9.9999999747524270787835121154785e-07)
        {
            float a = fast::min(len, pj.lean.x) * fast::clamp(weight, 0.0, 1.0);
            float3 axis = float3(lean.y, 0.0, -lean.x) / float3(len);
            float s = sin(a);
            float c = cos(a);
            float3x3 cross_axis = float3x3(float3(float3(0.0, axis.z, -axis.y)), float3(float3(-axis.z, 0.0, axis.x)), float3(float3(axis.y, -axis.x, 0.0)));
            float3x3 _199 = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0)) * c;
            float3x3 _202 = cross_axis * s;
            float3x3 _212 = float3x3(_199[0] + _202[0], _199[1] + _202[1], _199[2] + _202[2]);
            float3x3 _218 = float3x3(axis * axis.x, axis * axis.y, axis * axis.z) * (1.0 - c);
            r_turn = float3x3(_212[0] + _218[0], _212[1] + _218[1], _212[2] + _218[2]);
        }
    }
    float turn = (1.2999999523162841796875 * fast::min(0.100000001490116119384765625 * powr(ws / 6.0, 1.83333337306976318359375), 0.25)) + (0.100000001490116119384765625 * smoothstep(1.35000002384185791015625, 1.75499999523162841796875, ws));
    float k = (233.75 * size) / fast::max(far, 0.00999999977648258209228515625);
    float card = pj.lean.y;
    float small = fast::min(card, 0.125 / k);
    r_grow = small * (((1.0 + turn) * 2.8285000324249267578125) - 1.0);
    float peak = fast::min(card, ((0.25 * (1.0 + turn)) * (1.0 + turn)) / k);
    if (peak > small)
    {
        r_grow = fast::max(r_grow, ((1.0 + turn) * sqrt(peak / k)) - peak);
    }
    r_grow = fast::max(r_grow, card * turn);
    return true;
}

static inline __attribute__((always_inline))
uint receiver_orderable(thread const float& p_value)
{
    uint b = as_type<uint>(p_value);
    uint _313;
    if ((b & 2147483648u) != 0u)
    {
        _313 = ~b;
    }
    else
    {
        _313 = b | 2147483648u;
    }
    return _313;
}

static inline __attribute__((always_inline))
bool shadow_received(thread const uint& p_mask, thread const float3& p_centre, thread const float3& p_extent, device ReceiverMasks& __restrict receiver_masks, device ReceiverGrids& __restrict receiver_grids)
{
    spvUnsafeArray<float4, 3> _338;
    _338[0] = receiver_masks.data[p_mask].to_light[0];
    _338[1] = receiver_masks.data[p_mask].to_light[1];
    _338[2] = receiver_masks.data[p_mask].to_light[2];
    spvUnsafeArray<float4, 3> to_light = _338;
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]])
{
    threadgroup uint part_visible;
    threadgroup uint part_hidden;
    threadgroup uint part_visible_base;
    threadgroup uint part_hidden_base;
    if (gl_LocalInvocationID.x == 0u)
    {
        part_visible = 0u;
        part_hidden = 0u;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint group = ((*spvDescriptorSet0.part_ranges).first + (gl_WorkGroupID.y * 1024u)) + gl_WorkGroupID.x;
    uint _878;
    if (group < (*spvDescriptorSet0.part_ranges).used)
    {
        _878 = (*spvDescriptorSet0.lists).data[(*spvDescriptorSet0.part_ranges).table_base + group];
    }
    else
    {
        _878 = 4294967295u;
    }
    uint at = _878;
    bool used = at != 4294967295u;
    uint _905 = used ? at : 0u;
    PartRange_1 _909;
    _909.first_group = (*spvDescriptorSet0.part_ranges).ranges[_905].first_group;
    _909.items = (*spvDescriptorSet0.part_ranges).ranges[_905].items;
    _909.fresh = (*spvDescriptorSet0.part_ranges).ranges[_905].fresh;
    _909.first_record = (*spvDescriptorSet0.part_ranges).ranges[_905].first_record;
    _909.visible = (*spvDescriptorSet0.part_ranges).ranges[_905].visible;
    _909.hidden = (*spvDescriptorSet0.part_ranges).ranges[_905].hidden;
    _909.pad0 = (*spvDescriptorSet0.part_ranges).ranges[_905].pad0;
    _909.pad1 = (*spvDescriptorSet0.part_ranges).ranges[_905].pad1;
    PartRange_1 r = _909;
    uint item = ((group - r.first_group) * 64u) + gl_LocalInvocationID.x;
    bool _928;
    if (used)
    {
        _928 = item < r.items;
    }
    else
    {
        _928 = used;
    }
    bool active_item = _928;
    uint raw = 0u;
    bool visible = false;
    bool hide = false;
    if (active_item)
    {
        uint _943;
        if (params.run == 2u)
        {
            _943 = at - params.phase_two_commands;
        }
        else
        {
            _943 = at;
        }
        uint c = _943;
        uint k = (*spvDescriptorSet0.command_counters).data[c];
        uint band = k % 8u;
        uint job = k / 8u;
        uint4 assembly = (*spvDescriptorSet0.jobs).data[job].assembly;
        uint parts = assembly.x & 16777215u;
        uint4 param = assembly;
        uint param_1 = band;
        uint per = assembly_band_parts(param, param_1);
        uint band_start = band * (*spvDescriptorSet0.jobs).data[job].count;
        if (item < r.fresh)
        {
            raw = ((band_start * parts) + (r.first_record * per)) + item;
        }
        else
        {
            PartRange_1 _1019;
            _1019.first_group = (*spvDescriptorSet0.part_ranges).ranges[c].first_group;
            _1019.items = (*spvDescriptorSet0.part_ranges).ranges[c].items;
            _1019.fresh = (*spvDescriptorSet0.part_ranges).ranges[c].fresh;
            _1019.first_record = (*spvDescriptorSet0.part_ranges).ranges[c].first_record;
            _1019.visible = (*spvDescriptorSet0.part_ranges).ranges[c].visible;
            _1019.hidden = (*spvDescriptorSet0.part_ranges).ranges[c].hidden;
            _1019.pad0 = (*spvDescriptorSet0.part_ranges).ranges[c].pad0;
            _1019.pad1 = (*spvDescriptorSet0.part_ranges).ranges[c].pad1;
            PartRange_1 one = _1019;
            raw = (*spvDescriptorSet0.lists).data[(((*spvDescriptorSet0.part_ranges).region_base + ((one.first_group + ((one.items + 63u) / 64u)) * 64u)) - 1u) - (item - r.fresh)];
        }
        uint rel = raw - (band_start * parts);
        uint index = (*spvDescriptorSet0.lists).data[((*spvDescriptorSet0.jobs).data[job].list_offset + band_start) + (rel / per)] & 16777215u;
        uint _1070 = (assembly.w >> 8u) - 1u;
        PartJob _1074;
        _1074.records_address = (*spvDescriptorSet0.part_jobs).data[_1070].records_address;
        _1074.parts_address = (*spvDescriptorSet0.part_jobs).data[_1070].parts_address;
        _1074.records_size = (*spvDescriptorSet0.part_jobs).data[_1070].records_size;
        _1074.parts_size = (*spvDescriptorSet0.part_jobs).data[_1070].parts_size;
        _1074.custom_offset = (*spvDescriptorSet0.part_jobs).data[_1070].custom_offset;
        _1074.state_base = (*spvDescriptorSet0.part_jobs).data[_1070].state_base;
        _1074.box_centre = (*spvDescriptorSet0.part_jobs).data[_1070].box_centre;
        _1074.box_half = (*spvDescriptorSet0.part_jobs).data[_1070].box_half;
        _1074.states_address = (*spvDescriptorSet0.part_jobs).data[_1070].states_address;
        _1074.states_size = (*spvDescriptorSet0.part_jobs).data[_1070].states_size;
        _1074.state_per = (*spvDescriptorSet0.part_jobs).data[_1070].state_per;
        _1074.lean = (*spvDescriptorSet0.part_jobs).data[_1070].lean;
        PartJob pj = _1074;
        uint stride = (*spvDescriptorSet0.jobs).data[job].stride;
        uint part_stride = (assembly.x >> 24u) & 7u;
        uint ofs = min(((*spvDescriptorSet0.jobs).data[job].base + (index * stride)), (max(pj.records_size, 3u) - 3u));
        uint pofs = min(((rel % per) * part_stride), (max(pj.parts_size, 3u) - 3u));
        device RecordsRef* records = reinterpret_cast<device RecordsRef*>(as_type<ulong>(pj.records_address));
        device RecordsRef* part_records = reinterpret_cast<device RecordsRef*>(as_type<ulong>(pj.parts_address));
        float4x4 rec = transpose(float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(records->data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0)));
        float4x4 part = transpose(float4x4(float4(part_records->data[pofs + 0u]), float4(part_records->data[pofs + 1u]), float4(part_records->data[pofs + 2u]), float4(0.0, 0.0, 0.0, 1.0)));
        float4x4 node = transpose(float4x4(float4((*spvDescriptorSet0.jobs).data[job].node[0]), float4((*spvDescriptorSet0.jobs).data[job].node[1]), float4((*spvDescriptorSet0.jobs).data[job].node[2]), float4(0.0, 0.0, 0.0, 1.0)));
        float4x4 m = node * rec;
        float4x4 mp = m * part;
        float grown = sqrt(float(parts) / float(per));
        float3 rest = (part * float4(pj.box_centre.xyz * grown, 1.0)).xyz;
        float3 centre = (m * float4(rest, 1.0)).xyz;
        bool known = true;
        if (pj.lean.x > 0.0)
        {
            device RecordsRef* states = reinterpret_cast<device RecordsRef*>(as_type<ulong>(pj.states_address));
            uint sofs = min((pj.state_base + (index * pj.state_per)), (max(pj.states_size, 3u) - 3u));
            float4 s0 = states->data[sofs + 0u];
            float4 s1 = states->data[sofs + 1u];
            float4 s2 = states->data[sofs + 2u];
            float _1318;
            if (pj.custom_offset != 4294967295u)
            {
                _1318 = part_records->data[min((((rel % per) * part_stride) + pj.custom_offset), (max(pj.parts_size, 1u) - 1u))].x;
            }
            else
            {
                _1318 = 1.0;
            }
            float weight = _1318;
            float size = length(m[0].xyz);
            float part_size = length(part[0].xyz) * grown;
            float _1356;
            if (pj.lean.z > 0.0)
            {
                _1356 = 1000000.0;
            }
            else
            {
                _1356 = length(centre - (*spvDescriptorSet0.jobs).data[job].lod_eye.xyz) + ((length(pj.box_half.xyz) * part_size) * size);
            }
            float far = _1356;
            PartJob param_2 = pj;
            float4 param_3 = s0;
            float4 param_4 = s1;
            float4 param_5 = s2;
            float param_6 = weight;
            float param_7 = size;
            float param_8 = far;
            float3x3 param_9;
            float param_10;
            bool _1398 = part_lean(param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10);
            float3x3 turn = param_9;
            float grow = param_10;
            known = _1398;
            float3x3 posed = turn * float3x3(part[0].xyz, part[1].xyz, part[2].xyz);
            float3 half_size = (float3x3(float3(abs(posed[0])), float3(abs(posed[1])), float3(abs(posed[2]))) * (pj.box_half.xyz * grown)) + float3((grow * part_size) + 0.0030000000260770320892333984375);
            rest = turn * rest;
            float top = fast::max(rest.y + half_size.y, 0.00999999977648258209228515625);
            float bottom = rest.y - half_size.y;
            rest.y = 0.5 * (top + bottom);
            half_size.y = 0.5 * (top - bottom);
            centre = (m * float4(rest * s0.w, 1.0)).xyz - float3(0.0, s1.z, 0.0);
            m = float4x4(float4(m[0] * s0.w), float4(m[1] * s0.w), float4(m[2] * s0.w), float4(m[3]));
            mp = float4x4(float4(float4(m[0].xyz * half_size.x, 0.0)), float4(float4(m[1].xyz * half_size.y, 0.0)), float4(float4(m[2].xyz * half_size.z, 0.0)), float4(0.0, 0.0, 0.0, 1.0));
        }
        float3 _1582;
        if (pj.lean.x > 0.0)
        {
            _1582 = float3(1.0);
        }
        else
        {
            _1582 = pj.box_half.xyz * grown;
        }
        float3 half_axes = _1582;
        float3 extent = float3x3(float3(abs(mp[0].xyz)), float3(abs(mp[1].xyz)), float3(abs(mp[2].xyz))) * half_axes;
        extent += ((float3x3(float3(abs(m[0].xyz)), float3(abs(m[1].xyz)), float3(abs(m[2].xyz))) * float3(pj.box_centre.w)) + float3(pj.box_half.w));
        visible = true;
        uint _1658;
        if (known)
        {
            _1658 = (*spvDescriptorSet0.jobs).data[job].plane_count;
        }
        else
        {
            _1658 = 0u;
        }
        uint plane_count = _1658;
        for (uint p = 0u; visible && (p < plane_count); p++)
        {
            float4 pl = (*spvDescriptorSet0.jobs).data[job].planes[p];
            visible = (dot(pl.xyz, centre) - pl.w) <= dot(abs(pl.xyz), extent);
        }
        uint mask = (*spvDescriptorSet0.jobs).data[job].receiver_mask;
        bool _1707 = (visible && known) && (mask != 4294967295u);
        bool _1718;
        if (_1707)
        {
            uint param_11 = mask;
            float3 param_12 = centre;
            float3 param_13 = extent;
            _1718 = !shadow_received(param_11, param_12, param_13, (*spvDescriptorSet0.receiver_masks), (*spvDescriptorSet0.receiver_grids));
        }
        else
        {
            _1718 = _1707;
        }
        if (_1718)
        {
            visible = false;
        }
        uint flags = (*spvDescriptorSet0.jobs).data[job].flags;
        bool _1729 = (flags & 8u) != 0u;
        bool _1737;
        if (_1729)
        {
            _1737 = (*spvDescriptorSet0.jobs).data[job].reject_offset != 4294967295u;
        }
        else
        {
            _1737 = _1729;
        }
        bool two_phase = _1737;
        bool _1741 = (flags & 8u) != 0u;
        bool _1747;
        if (_1741)
        {
            _1747 = params.run != 0u;
        }
        else
        {
            _1747 = _1741;
        }
        bool _1755;
        if (_1747)
        {
            _1755 = (params.run != 3u) || two_phase;
        }
        else
        {
            _1755 = _1747;
        }
        bool opaque_run = _1755;
        bool _1758 = visible && known;
        bool _1766;
        if (_1758)
        {
            _1766 = ((flags & 1u) != 0u) || opaque_run;
        }
        else
        {
            _1766 = _1758;
        }
        bool _1772;
        if (_1766)
        {
            _1772 = (*spvDescriptorSet2.occlusion).footprint_texels > 0.5;
        }
        else
        {
            _1772 = _1766;
        }
        bool _1780;
        if (_1772)
        {
            float3 param_14 = centre;
            float3 param_15 = extent;
            _1780 = occluded(param_14, param_15, (*spvDescriptorSet2.occlusion), spvDescriptorSet2.depth_pyramid);
        }
        else
        {
            _1780 = _1772;
        }
        if (_1780)
        {
            visible = false;
            hide = (params.run == 3u) && two_phase;
        }
    }
    uint slot = 0u;
    if (visible)
    {
        uint _1792 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&part_visible, 1u, memory_order_relaxed);
        slot = _1792;
    }
    else
    {
        if (hide)
        {
            uint _1797 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&part_hidden, 1u, memory_order_relaxed);
            slot = _1797;
        }
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if ((gl_LocalInvocationID.x == 0u) && used)
    {
        uint _1808;
        if (part_visible > 0u)
        {
            uint _1814 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).ranges[at].visible, part_visible, memory_order_relaxed);
            _1808 = _1814;
        }
        else
        {
            _1808 = 0u;
        }
        part_visible_base = _1808;
        uint _1820;
        if (part_hidden > 0u)
        {
            uint _1826 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).ranges[at].hidden, part_hidden, memory_order_relaxed);
            _1820 = _1826;
        }
        else
        {
            _1820 = 0u;
        }
        part_hidden_base = _1820;
        uint _1835 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).tested, min((r.items - item), 64u), memory_order_relaxed);
        uint _1838 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).kept, part_visible, memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint region = (*spvDescriptorSet0.part_ranges).region_base + (r.first_group * 64u);
    if (visible)
    {
        (*spvDescriptorSet0.lists).data[(region + part_visible_base) + slot] = raw;
    }
    else
    {
        if (hide)
        {
            (*spvDescriptorSet0.lists).data[(((region + (((r.items + 63u) / 64u) * 64u)) - 1u) - part_hidden_base) - slot] = raw;
        }
    }
}

