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

struct Counters
{
    uint data[1];
};

struct Lists
{
    uint data[1];
};

struct Records
{
    float4 data[1];
};

struct States
{
    float4 data[1];
};

struct Commands
{
    uint data[1];
};

struct CommandCounters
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
};

struct spvDescriptorSetBuffer1
{
    device Records* __restrict records [[id(0)]];
    device States* __restrict states [[id(1)]];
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
bool shadow_received(thread const uint& p_mask, thread const float3& p_centre, thread const float3& p_extent, device ReceiverMasks& __restrict receiver_masks)
{
    spvUnsafeArray<float4, 3> _58;
    _58[0] = receiver_masks.data[p_mask].to_light[0];
    _58[1] = receiver_masks.data[p_mask].to_light[1];
    _58[2] = receiver_masks.data[p_mask].to_light[2];
    spvUnsafeArray<float4, 3> to_light = _58;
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    Job _591;
    _591.node[0] = (*spvDescriptorSet0.jobs).data[params.job].node[0];
    _591.node[1] = (*spvDescriptorSet0.jobs).data[params.job].node[1];
    _591.node[2] = (*spvDescriptorSet0.jobs).data[params.job].node[2];
    _591.aabb_position = (*spvDescriptorSet0.jobs).data[params.job].aabb_position;
    _591.aabb_size = (*spvDescriptorSet0.jobs).data[params.job].aabb_size;
    _591.lod_position = (*spvDescriptorSet0.jobs).data[params.job].lod_position;
    _591.lod_size = (*spvDescriptorSet0.jobs).data[params.job].lod_size;
    _591.near_position = (*spvDescriptorSet0.jobs).data[params.job].near_position;
    _591.near_size = (*spvDescriptorSet0.jobs).data[params.job].near_size;
    _591.planes[0] = (*spvDescriptorSet0.jobs).data[params.job].planes[0];
    _591.planes[1] = (*spvDescriptorSet0.jobs).data[params.job].planes[1];
    _591.planes[2] = (*spvDescriptorSet0.jobs).data[params.job].planes[2];
    _591.planes[3] = (*spvDescriptorSet0.jobs).data[params.job].planes[3];
    _591.planes[4] = (*spvDescriptorSet0.jobs).data[params.job].planes[4];
    _591.planes[5] = (*spvDescriptorSet0.jobs).data[params.job].planes[5];
    _591.count = (*spvDescriptorSet0.jobs).data[params.job].count;
    _591.stride = (*spvDescriptorSet0.jobs).data[params.job].stride;
    _591.base = (*spvDescriptorSet0.jobs).data[params.job].base;
    _591.format_2d = (*spvDescriptorSet0.jobs).data[params.job].format_2d;
    _591.plane_count = (*spvDescriptorSet0.jobs).data[params.job].plane_count;
    _591.list_offset = (*spvDescriptorSet0.jobs).data[params.job].list_offset;
    _591.counter = (*spvDescriptorSet0.jobs).data[params.job].counter;
    _591.flags = (*spvDescriptorSet0.jobs).data[params.job].flags;
    _591.cull_flags = (*spvDescriptorSet0.jobs).data[params.job].cull_flags;
    _591.state_time = (*spvDescriptorSet0.jobs).data[params.job].state_time;
    _591.lod_bands = (*spvDescriptorSet0.jobs).data[params.job].lod_bands;
    _591.lod_first = (*spvDescriptorSet0.jobs).data[params.job].lod_first;
    _591.lod_eye = (*spvDescriptorSet0.jobs).data[params.job].lod_eye;
    _591.lod_edge[0] = (*spvDescriptorSet0.jobs).data[params.job].lod_edge[0];
    _591.lod_edge[1] = (*spvDescriptorSet0.jobs).data[params.job].lod_edge[1];
    _591.range = (*spvDescriptorSet0.jobs).data[params.job].range;
    _591.reject_offset = (*spvDescriptorSet0.jobs).data[params.job].reject_offset;
    _591.receiver_mask = (*spvDescriptorSet0.jobs).data[params.job].receiver_mask;
    _591.visible_base = (*spvDescriptorSet0.jobs).data[params.job].visible_base;
    _591.views = (*spvDescriptorSet0.jobs).data[params.job].views;
    _591.shadow_thin = (*spvDescriptorSet0.jobs).data[params.job].shadow_thin;
    _591.assembly = (*spvDescriptorSet0.jobs).data[params.job].assembly;
    _591.lod_light = (*spvDescriptorSet0.jobs).data[params.job].lod_light;
    Job j = _591;
    uint index = gl_GlobalInvocationID.x;
    if (params.run == 2u)
    {
        bool _607 = j.reject_offset == 4294967295u;
        bool _628;
        if (!_607)
        {
            _628 = index >= (*spvDescriptorSet0.counters).data[(params.group_base * 3u) + j.counter];
        }
        else
        {
            _628 = _607;
        }
        if (_628)
        {
            return;
        }
        index = (*spvDescriptorSet0.lists).data[j.reject_offset + index];
    }
    if (index >= j.count)
    {
        return;
    }
    uint ofs = j.base + (index * j.stride);
    float4x4 rec;
    if (j.format_2d != 0u)
    {
        rec = transpose(float4x4(float4((*spvDescriptorSet1.records).data[ofs + 0u]), float4((*spvDescriptorSet1.records).data[ofs + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0)));
    }
    else
    {
        rec = transpose(float4x4(float4((*spvDescriptorSet1.records).data[ofs + 0u]), float4((*spvDescriptorSet1.records).data[ofs + 1u]), float4((*spvDescriptorSet1.records).data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0)));
    }
    float4x4 node = transpose(float4x4(float4(j.node[0]), float4(j.node[1]), float4(j.node[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 m = node * rec;
    bool is_near = distance(m[3].xyz, j.lod_eye.xyz) < j.near_position.w;
    float3 _786;
    if (is_near)
    {
        _786 = j.near_size.xyz;
    }
    else
    {
        _786 = j.aabb_size.xyz;
    }
    float3 half_size = _786 * 0.5;
    float3 _802;
    if (is_near)
    {
        _802 = j.near_position.xyz;
    }
    else
    {
        _802 = j.aabb_position.xyz;
    }
    float3 centre = (m * float4(_802 + half_size, 1.0)).xyz;
    float3x3 am = float3x3(float3(abs(m[0].xyz)), float3(abs(m[1].xyz)), float3(abs(m[2].xyz)));
    float3 extent = (am * half_size) + float3(j.aabb_position.w);
    centre.y += ((j.aabb_size.w - j.near_size.w) * 0.5);
    extent.y += ((j.aabb_size.w + j.near_size.w) * 0.5);
    uint _880;
    if (j.views == 0u)
    {
        _880 = 1u;
    }
    else
    {
        _880 = (j.views >> 24u) & 15u;
    }
    uint view_count = _880;
    uint _1455;
    for (uint view = 0u; view < view_count; view++)
    {
        uint2 view_bands = uint2(0u, j.lod_bands - 1u);
        float thin_texel = j.shadow_thin.z;
        bool visible = true;
        bool hidden = false;
        uint ordered_band = 4294967295u;
        uint ordered_entry = 0u;
        bool _919 = (j.cull_flags != 4294967295u) && true;
        bool _932;
        if (_919)
        {
            _932 = ((device float*)&(*spvDescriptorSet1.states).data[0])[3u] == j.state_time;
        }
        else
        {
            _932 = _919;
        }
        bool _945;
        if (_932)
        {
            _945 = ((device float*)&(*spvDescriptorSet1.states).data[j.cull_flags + (index / 4u)])[index % 4u] > 0.5;
        }
        else
        {
            _945 = _932;
        }
        if (_945)
        {
            visible = false;
        }
        uint p = 0u;
        for (;;)
        {
            bool _962;
            if (visible)
            {
                _962 = p < j.plane_count;
            }
            else
            {
                _962 = visible;
            }
            if (_962)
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
        bool _994;
        if (visible)
        {
            _994 = j.shadow_thin.x > 0.0;
        }
        else
        {
            _994 = visible;
        }
        if (_994 && (thin_texel > 0.0))
        {
            float keep = fast::clamp(j.shadow_thin.x / thin_texel, j.shadow_thin.y, 1.0);
            bool _1009 = keep < 1.0;
            bool _1019;
            if (_1009)
            {
                float3 param = rec[3].xyz;
                _1019 = thin_rank(param) >= keep;
            }
            else
            {
                _1019 = _1009;
            }
            if (_1019)
            {
                visible = false;
            }
        }
        bool _1029;
        if (visible)
        {
            _1029 = j.receiver_mask != 4294967295u;
        }
        else
        {
            _1029 = visible;
        }
        bool _1041;
        if (_1029)
        {
            uint param_1 = j.receiver_mask;
            float3 param_2 = centre;
            float3 param_3 = extent;
            _1041 = !shadow_received(param_1, param_2, param_3, (*spvDescriptorSet0.receiver_masks));
        }
        else
        {
            _1041 = _1029;
        }
        if (_1041)
        {
            visible = false;
        }
        uint fade = 0u;
        if ((j.flags & 6u) != 0u)
        {
            float d = distance(m[3].xyz, j.lod_eye.xyz);
            bool _1063 = (j.flags & 4u) != 0u;
            bool _1071;
            if (_1063)
            {
                _1071 = d > j.range.z;
            }
            else
            {
                _1071 = _1063;
            }
            if (_1071)
            {
                bool _1081;
                if (visible)
                {
                    _1081 = d < j.range.w;
                }
                else
                {
                    _1081 = visible;
                }
                visible = _1081;
                float s = smoothstep(0.0, 1.0, (d - j.range.z) / fast::max(j.range.w - j.range.z, 9.9999999747524270787835121154785e-07));
                fade = uint(round(s * 127.0));
            }
            else
            {
                bool _1105 = (j.flags & 2u) != 0u;
                bool _1112;
                if (_1105)
                {
                    _1112 = d < j.range.y;
                }
                else
                {
                    _1112 = _1105;
                }
                if (_1112)
                {
                    bool _1122;
                    if (visible)
                    {
                        _1122 = d > j.range.x;
                    }
                    else
                    {
                        _1122 = visible;
                    }
                    visible = _1122;
                    float s_1 = smoothstep(0.0, 1.0, (d - j.range.x) / fast::max(j.range.y - j.range.x, 9.9999999747524270787835121154785e-07));
                    fade = 128u | uint(round(s_1 * 127.0));
                }
            }
            if ((fade == 128u) || (fade == 127u))
            {
                visible = false;
            }
        }
        bool _1154 = (j.flags & 8u) != 0u;
        bool _1160;
        if (_1154)
        {
            _1160 = params.run != 0u;
        }
        else
        {
            _1160 = _1154;
        }
        bool _1173;
        if (_1160)
        {
            bool _1165 = params.run != 3u;
            bool _1172;
            if (!_1165)
            {
                _1172 = j.reject_offset != 4294967295u;
            }
            else
            {
                _1172 = _1165;
            }
            _1173 = _1172;
        }
        else
        {
            _1173 = _1160;
        }
        bool opaque_run = _1173;
        bool _1183;
        if (visible)
        {
            _1183 = ((j.flags & 1u) != 0u) || opaque_run;
        }
        else
        {
            _1183 = visible;
        }
        bool _1189;
        if (_1183)
        {
            _1189 = (*spvDescriptorSet2.occlusion).footprint_texels > 0.5;
        }
        else
        {
            _1189 = _1183;
        }
        bool _1197;
        if (_1189)
        {
            float3 param_4 = centre;
            float3 param_5 = extent;
            _1197 = occluded(param_4, param_5, (*spvDescriptorSet2.occlusion), spvDescriptorSet2.depth_pyramid);
        }
        else
        {
            _1197 = _1189;
        }
        if (_1197)
        {
            visible = false;
            bool _1202 = params.run == 1u;
            bool _1208;
            if (_1202)
            {
                _1208 = params.phase_two_commands != 0u;
            }
            else
            {
                _1208 = _1202;
            }
            if (_1208)
            {
                uint _1215 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[params.phase_two_commands - 1u], 1u, memory_order_relaxed);
            }
            bool _1218 = params.run == 3u;
            bool _1225;
            if (_1218)
            {
                _1225 = (j.flags & 8u) != 0u;
            }
            else
            {
                _1225 = _1218;
            }
            bool _1231;
            if (_1225)
            {
                _1231 = j.reject_offset != 4294967295u;
            }
            else
            {
                _1231 = _1225;
            }
            if (_1231)
            {
                uint _1242 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[(params.group_base * 3u) + j.counter], 1u, memory_order_relaxed);
                uint r_1 = _1242;
                (*spvDescriptorSet0.lists).data[j.reject_offset + r_1] = index;
            }
            hidden = params.run == 2u;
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
            if (hidden)
            {
                if (kept)
                {
                    uint _1412 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[(params.group_base * 2u) + (j.counter + band)], 1u, memory_order_relaxed);
                }
                kept = false;
            }
            bool _1421;
            if (kept)
            {
                _1421 = (j.flags & 16u) != 0u;
            }
            else
            {
                _1421 = kept;
            }
            if (_1421)
            {
                ordered_band = band;
                ordered_entry = index | (fade << 24u);
            }
            else
            {
                if (kept)
                {
                    uint _1439 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.counters).data[j.counter + band], 1u, memory_order_relaxed);
                    uint slot = _1439;
                    Job param_6 = j;
                    uint param_7 = band;
                    if (j.views != 0u)
                    {
                        _1455 = view << 22u;
                    }
                    else
                    {
                        _1455 = 0u;
                    }
                    (*spvDescriptorSet0.lists).data[(j.list_offset + band_start(param_6, param_7)) + slot] = (index | _1455) | (fade << 24u);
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

