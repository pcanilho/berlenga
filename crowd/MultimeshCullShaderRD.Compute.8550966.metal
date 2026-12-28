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
    float grid[4096];
};

struct ReceiverMasks
{
    ReceiverMask data[1];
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
    uint _728;
    if (_step == 1u)
    {
        _728 = 192u;
    }
    else
    {
        _728 = (_step == 2u) ? 128u : 96u;
    }
    uint mul = _728;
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
    uint _798;
    if (lod > whole)
    {
        _798 = lod - whole;
    }
    else
    {
        _798 = 0u;
    }
    uint param = assembly.x;
    uint param_1 = _798;
    return max(assembly_thin_parts(param, param_1), 1u);
}

static inline __attribute__((always_inline))
bool part_lean(thread const PartJob& pj, thread const float4& s0, thread const float4& s1, thread const float4& s2, thread const float& weight, thread const float& size, thread const float& far, thread float3x3& r_turn, thread float& r_grow)
{
    r_turn = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    r_grow = 0.0;
    bool _64 = s1.x != 0.0;
    bool _72;
    if (!_64)
    {
        _72 = s1.y != 0.0;
    }
    else
    {
        _72 = _64;
    }
    bool _80;
    if (!_72)
    {
        _80 = s1.w != 0.0;
    }
    else
    {
        _80 = _72;
    }
    bool _87;
    if (!_80)
    {
        _87 = s2.x != 0.0;
    }
    else
    {
        _87 = _80;
    }
    if (_87)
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
            float3x3 _195 = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0)) * c;
            float3x3 _198 = cross_axis * s;
            float3x3 _208 = float3x3(_195[0] + _198[0], _195[1] + _198[1], _195[2] + _198[2]);
            float3x3 _214 = float3x3(axis * axis.x, axis * axis.y, axis * axis.z) * (1.0 - c);
            r_turn = float3x3(_208[0] + _214[0], _208[1] + _214[1], _208[2] + _214[2]);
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
bool shadow_received(thread const uint& p_mask, thread const float3& p_centre, thread const float3& p_extent, device ReceiverMasks& __restrict receiver_masks)
{
    spvUnsafeArray<float4, 3> _318;
    _318[0] = receiver_masks.data[p_mask].to_light[0];
    _318[1] = receiver_masks.data[p_mask].to_light[1];
    _318[2] = receiver_masks.data[p_mask].to_light[2];
    spvUnsafeArray<float4, 3> to_light = _318;
    float4 window = receiver_masks.data[p_mask].extent;
    float3 lc = (p_centre * float3x3(float3(to_light[0].xyz), float3(to_light[1].xyz), float3(to_light[2].xyz))) + float3(to_light[0].w, to_light[1].w, to_light[2].w);
    float3 le = p_extent * float3x3(float3(abs(to_light[0].xyz)), float3(abs(to_light[1].xyz)), float3(abs(to_light[2].xyz)));
    float2 texel = (window.xy * 2.0) / float2(64.0);
    int2 c0 = clamp(int2(floor((((lc.xy - le.xy) - window.zw) + window.xy) / texel)), int2(0), int2(63));
    int2 c1 = clamp(int2(floor((((lc.xy + le.xy) + window.zw) + window.xy) / texel)), int2(0), int2(63));
    if ((((c1.x - c0.x) + 1) * ((c1.y - c0.y) + 1)) > 1024)
    {
        return true;
    }
    float nearest = -(lc.z + le.z);
    for (int y = c0.y; y <= c1.y; y++)
    {
        for (int x = c0.x; x <= c1.x; x++)
        {
            if (receiver_masks.data[p_mask].grid[(uint(y) * 64u) + uint(x)] >= nearest)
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
    uint _851;
    if (group < (*spvDescriptorSet0.part_ranges).used)
    {
        _851 = (*spvDescriptorSet0.lists).data[(*spvDescriptorSet0.part_ranges).table_base + group];
    }
    else
    {
        _851 = 4294967295u;
    }
    uint at = _851;
    bool used = at != 4294967295u;
    uint _878 = used ? at : 0u;
    PartRange_1 _882;
    _882.first_group = (*spvDescriptorSet0.part_ranges).ranges[_878].first_group;
    _882.items = (*spvDescriptorSet0.part_ranges).ranges[_878].items;
    _882.fresh = (*spvDescriptorSet0.part_ranges).ranges[_878].fresh;
    _882.first_record = (*spvDescriptorSet0.part_ranges).ranges[_878].first_record;
    _882.visible = (*spvDescriptorSet0.part_ranges).ranges[_878].visible;
    _882.hidden = (*spvDescriptorSet0.part_ranges).ranges[_878].hidden;
    _882.pad0 = (*spvDescriptorSet0.part_ranges).ranges[_878].pad0;
    _882.pad1 = (*spvDescriptorSet0.part_ranges).ranges[_878].pad1;
    PartRange_1 r = _882;
    uint item = ((group - r.first_group) * 64u) + gl_LocalInvocationID.x;
    bool _900;
    if (used)
    {
        _900 = item < r.items;
    }
    else
    {
        _900 = used;
    }
    bool active_item = _900;
    uint raw = 0u;
    bool visible = false;
    bool hide = false;
    if (active_item)
    {
        uint _915;
        if (params.run == 2u)
        {
            _915 = at - params.phase_two_commands;
        }
        else
        {
            _915 = at;
        }
        uint c = _915;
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
            PartRange_1 _991;
            _991.first_group = (*spvDescriptorSet0.part_ranges).ranges[c].first_group;
            _991.items = (*spvDescriptorSet0.part_ranges).ranges[c].items;
            _991.fresh = (*spvDescriptorSet0.part_ranges).ranges[c].fresh;
            _991.first_record = (*spvDescriptorSet0.part_ranges).ranges[c].first_record;
            _991.visible = (*spvDescriptorSet0.part_ranges).ranges[c].visible;
            _991.hidden = (*spvDescriptorSet0.part_ranges).ranges[c].hidden;
            _991.pad0 = (*spvDescriptorSet0.part_ranges).ranges[c].pad0;
            _991.pad1 = (*spvDescriptorSet0.part_ranges).ranges[c].pad1;
            PartRange_1 one = _991;
            raw = (*spvDescriptorSet0.lists).data[(((*spvDescriptorSet0.part_ranges).region_base + ((one.first_group + ((one.items + 63u) / 64u)) * 64u)) - 1u) - (item - r.fresh)];
        }
        uint rel = raw - (band_start * parts);
        uint index = (*spvDescriptorSet0.lists).data[((*spvDescriptorSet0.jobs).data[job].list_offset + band_start) + (rel / per)] & 16777215u;
        uint _1042 = (assembly.w >> 8u) - 1u;
        PartJob _1046;
        _1046.records_address = (*spvDescriptorSet0.part_jobs).data[_1042].records_address;
        _1046.parts_address = (*spvDescriptorSet0.part_jobs).data[_1042].parts_address;
        _1046.records_size = (*spvDescriptorSet0.part_jobs).data[_1042].records_size;
        _1046.parts_size = (*spvDescriptorSet0.part_jobs).data[_1042].parts_size;
        _1046.custom_offset = (*spvDescriptorSet0.part_jobs).data[_1042].custom_offset;
        _1046.state_base = (*spvDescriptorSet0.part_jobs).data[_1042].state_base;
        _1046.box_centre = (*spvDescriptorSet0.part_jobs).data[_1042].box_centre;
        _1046.box_half = (*spvDescriptorSet0.part_jobs).data[_1042].box_half;
        _1046.states_address = (*spvDescriptorSet0.part_jobs).data[_1042].states_address;
        _1046.states_size = (*spvDescriptorSet0.part_jobs).data[_1042].states_size;
        _1046.state_per = (*spvDescriptorSet0.part_jobs).data[_1042].state_per;
        _1046.lean = (*spvDescriptorSet0.part_jobs).data[_1042].lean;
        PartJob pj = _1046;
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
            float _1290;
            if (pj.custom_offset != 4294967295u)
            {
                _1290 = part_records->data[min((((rel % per) * part_stride) + pj.custom_offset), (max(pj.parts_size, 1u) - 1u))].x;
            }
            else
            {
                _1290 = 1.0;
            }
            float weight = _1290;
            float size = length(m[0].xyz);
            float part_size = length(part[0].xyz) * grown;
            float _1328;
            if (pj.lean.z > 0.0)
            {
                _1328 = 1000000.0;
            }
            else
            {
                _1328 = length(centre - (*spvDescriptorSet0.jobs).data[job].lod_eye.xyz) + ((length(pj.box_half.xyz) * part_size) * size);
            }
            float far = _1328;
            PartJob param_2 = pj;
            float4 param_3 = s0;
            float4 param_4 = s1;
            float4 param_5 = s2;
            float param_6 = weight;
            float param_7 = size;
            float param_8 = far;
            float3x3 param_9;
            float param_10;
            bool _1370 = part_lean(param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10);
            float3x3 turn = param_9;
            float grow = param_10;
            known = _1370;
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
        float3 _1554;
        if (pj.lean.x > 0.0)
        {
            _1554 = float3(1.0);
        }
        else
        {
            _1554 = pj.box_half.xyz * grown;
        }
        float3 half_axes = _1554;
        float3 extent = float3x3(float3(abs(mp[0].xyz)), float3(abs(mp[1].xyz)), float3(abs(mp[2].xyz))) * half_axes;
        extent += ((float3x3(float3(abs(m[0].xyz)), float3(abs(m[1].xyz)), float3(abs(m[2].xyz))) * float3(pj.box_centre.w)) + float3(pj.box_half.w));
        visible = true;
        uint _1630;
        if (known)
        {
            _1630 = (*spvDescriptorSet0.jobs).data[job].plane_count;
        }
        else
        {
            _1630 = 0u;
        }
        uint plane_count = _1630;
        for (uint p = 0u; visible && (p < plane_count); p++)
        {
            float4 pl = (*spvDescriptorSet0.jobs).data[job].planes[p];
            visible = (dot(pl.xyz, centre) - pl.w) <= dot(abs(pl.xyz), extent);
        }
        uint mask = (*spvDescriptorSet0.jobs).data[job].receiver_mask;
        bool _1679 = (visible && known) && (mask != 4294967295u);
        bool _1690;
        if (_1679)
        {
            uint param_11 = mask;
            float3 param_12 = centre;
            float3 param_13 = extent;
            _1690 = !shadow_received(param_11, param_12, param_13, (*spvDescriptorSet0.receiver_masks));
        }
        else
        {
            _1690 = _1679;
        }
        if (_1690)
        {
            visible = false;
        }
        uint flags = (*spvDescriptorSet0.jobs).data[job].flags;
        bool _1701 = (flags & 8u) != 0u;
        bool _1709;
        if (_1701)
        {
            _1709 = (*spvDescriptorSet0.jobs).data[job].reject_offset != 4294967295u;
        }
        else
        {
            _1709 = _1701;
        }
        bool two_phase = _1709;
        bool _1713 = (flags & 8u) != 0u;
        bool _1719;
        if (_1713)
        {
            _1719 = params.run != 0u;
        }
        else
        {
            _1719 = _1713;
        }
        bool _1727;
        if (_1719)
        {
            _1727 = (params.run != 3u) || two_phase;
        }
        else
        {
            _1727 = _1719;
        }
        bool opaque_run = _1727;
        bool _1730 = visible && known;
        bool _1738;
        if (_1730)
        {
            _1738 = ((flags & 1u) != 0u) || opaque_run;
        }
        else
        {
            _1738 = _1730;
        }
        bool _1744;
        if (_1738)
        {
            _1744 = (*spvDescriptorSet2.occlusion).footprint_texels > 0.5;
        }
        else
        {
            _1744 = _1738;
        }
        bool _1752;
        if (_1744)
        {
            float3 param_14 = centre;
            float3 param_15 = extent;
            _1752 = occluded(param_14, param_15, (*spvDescriptorSet2.occlusion), spvDescriptorSet2.depth_pyramid);
        }
        else
        {
            _1752 = _1744;
        }
        if (_1752)
        {
            visible = false;
            hide = (params.run == 3u) && two_phase;
            if (params.run == 2u)
            {
                uint _1765 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&part_hidden, 1u, memory_order_relaxed);
            }
        }
    }
    uint slot = 0u;
    if (visible)
    {
        uint _1770 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&part_visible, 1u, memory_order_relaxed);
        slot = _1770;
    }
    else
    {
        if (hide)
        {
            uint _1775 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&part_hidden, 1u, memory_order_relaxed);
            slot = _1775;
        }
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if ((gl_LocalInvocationID.x == 0u) && used)
    {
        uint _1786;
        if (part_visible > 0u)
        {
            uint _1792 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).ranges[at].visible, part_visible, memory_order_relaxed);
            _1786 = _1792;
        }
        else
        {
            _1786 = 0u;
        }
        part_visible_base = _1786;
        uint _1798;
        if (part_hidden > 0u)
        {
            uint _1804 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).ranges[at].hidden, part_hidden, memory_order_relaxed);
            _1798 = _1804;
        }
        else
        {
            _1798 = 0u;
        }
        part_hidden_base = _1798;
        uint _1813 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).tested, min((r.items - item), 64u), memory_order_relaxed);
        uint _1816 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.part_ranges).kept, part_visible, memory_order_relaxed);
        if (params.run == 2u)
        {
            uint _1839 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[(params.group_base * 4u) + (*spvDescriptorSet0.command_counters).data[at - params.phase_two_commands]], part_hidden, memory_order_relaxed);
        }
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

