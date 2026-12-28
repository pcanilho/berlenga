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

struct Params
{
    float4x4 inv_projection;
    int2 origin;
    int2 size;
    uint item_count;
    uint flags;
    uint pad0;
    uint pad1;
};

struct Slot
{
    uint visible;
    uint drawn_serial;
    uint seen_serial;
    uint args[9];
    uint pad[4];
};

struct Slots
{
    Slot data[1];
};

struct Item
{
    packed_float3 box_min;
    uint slot;
    packed_float3 box_max;
    uint serial;
    uint args[9];
    uint pad[3];
};

struct Items
{
    Item data[1];
};

struct spvDescriptorSetBuffer0
{
    device Slots* __restrict slots [[id(0)]];
    device Items* __restrict items [[id(1)]];
    texture2d<float> depth_buffer [[id(2)]];
    sampler depth_bufferSmplr [[id(3)]];
};

constant spvUnsafeArray<float2, 4> _324 = spvUnsafeArray<float2, 4>({ float2(0.0), float2(8.0, 0.0), float2(8.0), float2(0.0, 8.0) });

static inline __attribute__((always_inline))
float3 point_at(thread const float2& p_ndc, thread const float& p_depth, constant Params& params)
{
    float4 h = params.inv_projection * float4(p_ndc, p_depth, 1.0);
    return h.xyz / float3(h.w);
}

static inline __attribute__((always_inline))
bool group_meets(thread const spvUnsafeArray<float3, 4>& p_near, thread const spvUnsafeArray<float3, 4>& p_far, thread const float3& p_min, thread const float3& p_max)
{
    float3 lo = fast::min(fast::min(fast::min(p_near[0], p_near[1]), fast::min(p_near[2], p_near[3])), fast::min(fast::min(p_far[0], p_far[1]), fast::min(p_far[2], p_far[3])));
    float3 hi = fast::max(fast::max(fast::max(p_near[0], p_near[1]), fast::max(p_near[2], p_near[3])), fast::max(fast::max(p_far[0], p_far[1]), fast::max(p_far[2], p_far[3])));
    float3 pad = float3(0.00999999977648258209228515625) + (fast::max(abs(lo), abs(hi)) * 9.9999997473787516355514526367188e-06);
    bool _126 = any(p_min > (hi + pad));
    bool _136;
    if (!_126)
    {
        _136 = any(p_max < (lo - pad));
    }
    else
    {
        _136 = _126;
    }
    if (_136)
    {
        return false;
    }
    float3 middle = (((p_far[0] + p_far[1]) + p_far[2]) + p_far[3]) * 0.25;
    float3 centre = (p_min + p_max) * 0.5;
    float3 half_size = ((p_max - p_min) * 0.5) + pad;
    for (int s = 0; s < 4; s++)
    {
        float3 n = cross(p_far[(s + 1) & 3] - p_far[s], p_near[s] - p_far[s]);
        n *= ((dot(n, middle - p_far[s]) < 0.0) ? (-1.0) : 1.0);
        if ((dot(n, centre - p_far[s]) + dot(abs(n), half_size)) < 0.0)
        {
            return false;
        }
    }
    return true;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]])
{
    threadgroup uint group_far;
    threadgroup spvUnsafeArray<uint, 8> group_items;
    int2 pos = int2(gl_GlobalInvocationID.xy);
    bool inside = all(pos < params.size);
    if (gl_LocalInvocationIndex == 0u)
    {
        group_far = 4294967295u;
        for (int w = 0; w < 8; w++)
        {
            group_items[w] = 0u;
        }
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    float depth = 0.0;
    if (inside)
    {
        depth = spvDescriptorSet0.depth_buffer.read(uint2((pos + params.origin)), 0).x;
        uint _297 = atomic_fetch_min_explicit((threadgroup atomic_uint*)&group_far, as_type<uint>(fast::max(depth, 0.0)), memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    float far_depth = as_type<float>(group_far);
    float2 corner = float2(gl_WorkGroupID.xy * uint2(8u));
    spvUnsafeArray<float3, 4> near_points;
    spvUnsafeArray<float3, 4> far_points;
    for (int c = 0; c < 4; c++)
    {
        float2 at = (((corner + _324[c]) / float2(params.size)) * 2.0) - float2(1.0);
        float2 param = at;
        float param_1 = 1.0;
        near_points[c] = point_at(param, param_1, params);
        float2 param_2 = at;
        float param_3 = far_depth;
        far_points[c] = point_at(param_2, param_3, params);
    }
    for (uint i = gl_LocalInvocationIndex; i < params.item_count; i += 64u)
    {
        bool _390 = (*spvDescriptorSet0.slots).data[(*spvDescriptorSet0.items).data[i].slot].visible == 0u;
        bool _407;
        if (_390)
        {
            spvUnsafeArray<float3, 4> param_4 = near_points;
            spvUnsafeArray<float3, 4> param_5 = far_points;
            float3 param_6 = float3((*spvDescriptorSet0.items).data[i].box_min);
            float3 param_7 = float3((*spvDescriptorSet0.items).data[i].box_max);
            _407 = group_meets(param_4, param_5, param_6, param_7);
        }
        else
        {
            _407 = _390;
        }
        if (_407)
        {
            uint _418 = atomic_fetch_or_explicit((threadgroup atomic_uint*)&group_items[i >> 5u], 1u << (i & 31u), memory_order_relaxed);
        }
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (!inside)
    {
        return;
    }
    float2 ndc = (((float2(pos) + float2(0.5)) / float2(params.size)) * 2.0) - float2(1.0);
    float2 param_8 = ndc;
    float param_9 = 1.0;
    float3 from = point_at(param_8, param_9, params);
    float2 param_10 = ndc;
    float param_11 = depth;
    float3 along = point_at(param_10, param_11, params) - from;
    float3 inv_along = float3(1.0) / select(along, float3(9.9999996826552253889678874634872e-21), abs(along) < float3(9.9999996826552253889678874634872e-21));
    for (uint w_1 = 0u; (w_1 * 32u) < params.item_count; w_1++)
    {
        uint left = group_items[w_1];
        while (left != 0u)
        {
            uint i_1 = (w_1 * 32u) + uint(int(spvFindLSB(left)));
            left &= (left - 1u);
            float3 t0 = (float3((*spvDescriptorSet0.items).data[i_1].box_min) - from) * inv_along;
            float3 t1 = (float3((*spvDescriptorSet0.items).data[i_1].box_max) - from) * inv_along;
            float3 t_in = fast::min(t0, t1);
            float3 t_out = fast::max(t0, t1);
            float enter = fast::max(fast::max(t_in.x, t_in.y), fast::max(t_in.z, 0.0));
            float leave = fast::min(fast::min(t_out.x, t_out.y), fast::min(t_out.z, 1.0));
            if (enter <= leave)
            {
                uint slot = (*spvDescriptorSet0.items).data[i_1].slot;
                if ((*spvDescriptorSet0.slots).data[slot].visible == 0u)
                {
                    (*spvDescriptorSet0.slots).data[slot].visible = 1u;
                }
            }
        }
    }
}

