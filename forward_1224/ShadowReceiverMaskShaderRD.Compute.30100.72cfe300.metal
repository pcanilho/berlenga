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

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Mask
{
    spvUnsafeArray<float4, 3> to_light;
    float4 extent;
    float4 range;
};

struct Mask_1
{
    float4 to_light[3];
    float4 extent;
    float4 range;
};

struct Masks
{
    Mask_1 data[1];
};

struct Grids
{
    uint data[1];
};

struct Camera
{
    float4x4 inv_view_projection;
    float4 origin;
    float4 forward;
    int4 size;
    float4 right;
    float4 up;
    float4 fog_extents;
    float4 fog;
    int4 fog_size;
};

struct Columns
{
    uint data[1];
};

struct spvDescriptorSetBuffer0
{
    device Masks* __restrict masks [[id(0)]];
    device Grids* __restrict grids [[id(1)]];
    constant Camera* camera [[id(2)]];
    texture2d<float> depth_buffer [[id(3)]];
    device Columns* __restrict columns [[id(4)]];
};

static inline __attribute__((always_inline))
float3 to_light_point(thread const uint& p_mask, thread const float3& p_world, device Masks& __restrict masks)
{
    Mask _230;
    _230.to_light[0] = masks.data[p_mask].to_light[0];
    _230.to_light[1] = masks.data[p_mask].to_light[1];
    _230.to_light[2] = masks.data[p_mask].to_light[2];
    _230.extent = masks.data[p_mask].extent;
    _230.range = masks.data[p_mask].range;
    Mask m = _230;
    return (p_world * float3x3(float3(m.to_light[0].xyz), float3(m.to_light[1].xyz), float3(m.to_light[2].xyz))) + float3(m.to_light[0].w, m.to_light[1].w, m.to_light[2].w);
}

static inline __attribute__((always_inline))
uint orderable(thread const float& p_value)
{
    uint b = as_type<uint>(p_value);
    uint _40;
    if ((b & 2147483648u) != 0u)
    {
        _40 = ~b;
    }
    else
    {
        _40 = b | 2147483648u;
    }
    return _40;
}

static inline __attribute__((always_inline))
void mark_light(thread const uint& p_mask, thread const float3& lc, thread const float3& le, thread const int2& p_cell_only, device Masks& __restrict masks, device Grids& __restrict grids)
{
    Mask _68;
    _68.to_light[0] = masks.data[p_mask].to_light[0];
    _68.to_light[1] = masks.data[p_mask].to_light[1];
    _68.to_light[2] = masks.data[p_mask].to_light[2];
    _68.extent = masks.data[p_mask].extent;
    _68.range = masks.data[p_mask].range;
    Mask m = _68;
    float2 texel = (m.extent.xy * 2.0) / float2(128.0);
    int2 c0 = int2(floor(((lc.xy - le.xy) + m.extent.xy) / texel));
    int2 c1 = int2(floor(((lc.xy + le.xy) + m.extent.xy) / texel));
    bool _114 = any(c1 < int2(0));
    bool _123;
    if (!_114)
    {
        _123 = any(c0 >= int2(128));
    }
    else
    {
        _123 = _114;
    }
    if (_123)
    {
        return;
    }
    float param = -(lc.z - le.z);
    uint deepest = orderable(param);
    if (p_cell_only.x >= 0)
    {
        bool _146 = all(p_cell_only >= c0);
        bool _153;
        if (_146)
        {
            _153 = all(p_cell_only <= c1);
        }
        else
        {
            _153 = _146;
        }
        if (_153)
        {
            uint _177 = atomic_fetch_max_explicit((device atomic_uint*)&grids.data[(((p_mask * 128u) * 128u) + (uint(p_cell_only.y) * 128u)) + uint(p_cell_only.x)], deepest, memory_order_relaxed);
        }
        return;
    }
    c0 = clamp(c0, int2(0), int2(127));
    c1 = clamp(c1, int2(0), int2(127));
    for (int y = c0.y; y <= c1.y; y++)
    {
        for (int x = c0.x; x <= c1.x; x++)
        {
            uint _221 = atomic_fetch_max_explicit((device atomic_uint*)&grids.data[(((p_mask * 128u) * 128u) + (uint(y) * 128u)) + uint(x)], deepest, memory_order_relaxed);
        }
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]])
{
    threadgroup int2 group_column;
    threadgroup spvUnsafeArray<uint, 4> group_far;
    int2 p = int2(gl_GlobalInvocationID.xy);
    bool inside = all(p < (*spvDescriptorSet0.camera).size.xy);
    float _294;
    if (inside)
    {
        _294 = spvDescriptorSet0.depth_buffer.read(uint2(p), 0).x;
    }
    else
    {
        _294 = 1.0;
    }
    float depth = _294;
    float2 ndc = (((float2(p) + float2(0.5)) / float2((*spvDescriptorSet0.camera).size.xy)) * 2.0) - float2(1.0);
    if ((*spvDescriptorSet0.camera).fog_size.x > 0)
    {
        float4 near_world = (*spvDescriptorSet0.camera).inv_view_projection * float4(ndc, 1.0, 1.0);
        float3 ray = (near_world.xyz / float3(near_world.w)) - (*spvDescriptorSet0.camera).origin.xyz;
        float2 slope = float2(dot(ray, (*spvDescriptorSet0.camera).right.xyz), dot(ray, (*spvDescriptorSet0.camera).up.xyz)) / float2(fast::max(dot(ray, (*spvDescriptorSet0.camera).forward.xyz), 9.9999999747524270787835121154785e-07));
        float2 unit = (((slope * (*spvDescriptorSet0.camera).fog.x) / (*spvDescriptorSet0.camera).fog_extents.zw) * 0.5) + float2(0.5);
        int2 column = clamp(int2(floor(unit * float2((*spvDescriptorSet0.camera).fog_size.xy))), int2(0), (*spvDescriptorSet0.camera).fog_size.xy - int2(1));
        if (gl_LocalInvocationIndex == 0u)
        {
            group_column = column;
        }
        if (gl_LocalInvocationIndex < 4u)
        {
            group_far[gl_LocalInvocationIndex] = 0u;
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
        uint _424;
        if (inside)
        {
            _424 = ~as_type<uint>(fast::max(depth, 0.0));
        }
        else
        {
            _424 = 0u;
        }
        uint far_inverted = _424;
        int2 slot = column - group_column;
        bool _439 = all(slot >= int2(0));
        bool _446;
        if (_439)
        {
            _446 = all(slot < int2(2));
        }
        else
        {
            _446 = _439;
        }
        if (_446)
        {
            uint _457 = atomic_fetch_max_explicit((threadgroup atomic_uint*)&group_far[(slot.y * 2) + slot.x], far_inverted, memory_order_relaxed);
        }
        else
        {
            if (inside)
            {
                uint _476 = atomic_fetch_max_explicit((device atomic_uint*)&(*spvDescriptorSet0.columns).data[(column.y * (*spvDescriptorSet0.camera).fog_size.x) + column.x], far_inverted, memory_order_relaxed);
            }
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
        bool _478 = gl_LocalInvocationIndex < 4u;
        bool _485;
        if (_478)
        {
            _485 = group_far[gl_LocalInvocationIndex] != 0u;
        }
        else
        {
            _485 = _478;
        }
        if (_485)
        {
            int2 c = group_column + int2(int(gl_LocalInvocationIndex & 1u), int(gl_LocalInvocationIndex >> 1u));
            if (all(c < (*spvDescriptorSet0.camera).fog_size.xy))
            {
                uint _518 = atomic_fetch_max_explicit((device atomic_uint*)&(*spvDescriptorSet0.columns).data[(c.y * (*spvDescriptorSet0.camera).fog_size.x) + c.x], group_far[gl_LocalInvocationIndex], memory_order_relaxed);
            }
        }
    }
    if ((!inside) || (depth <= 0.0))
    {
        return;
    }
    float4 world = (*spvDescriptorSet0.camera).inv_view_projection * float4(ndc, depth, 1.0);
    float3 pos = world.xyz / float3(world.w);
    float view_depth = dot(pos - (*spvDescriptorSet0.camera).origin.xyz, (*spvDescriptorSet0.camera).forward.xyz);
    bool _557 = p.x == 0;
    bool _567;
    if (!_557)
    {
        _567 = p.x == ((*spvDescriptorSet0.camera).size.x - 1);
    }
    else
    {
        _567 = _557;
    }
    bool _570 = p.y == 0;
    bool _580;
    if (!_570)
    {
        _580 = p.y == ((*spvDescriptorSet0.camera).size.y - 1);
    }
    else
    {
        _580 = _570;
    }
    bool2 border = bool2(_567, _580);
    bool _592;
    if (border.x)
    {
        _592 = (p.y & 15) == 0;
    }
    else
    {
        _592 = border.x;
    }
    bool _605;
    if (!_592)
    {
        bool _604;
        if (border.y)
        {
            _604 = (p.x & 15) == 0;
        }
        else
        {
            _604 = border.y;
        }
        _605 = _604;
    }
    else
    {
        _605 = _592;
    }
    bool edge = _605 || all(border);
    bool _611 = (*spvDescriptorSet0.camera).up.w > 0.0;
    bool _625;
    if (_611)
    {
        bool _624;
        if (!edge)
        {
            _624 = all((p & int2(3)) == int2(1));
        }
        else
        {
            _624 = edge;
        }
        _625 = _624;
    }
    else
    {
        _625 = _611;
    }
    if (_625)
    {
        float move = 0.0;
        for (int i = 0; i < (*spvDescriptorSet0.camera).size.z; i++)
        {
            move = fast::max(move, ((device float*)&(*spvDescriptorSet0.masks).data[i].range)[3u]);
        }
        float3 ray_1 = (pos - (*spvDescriptorSet0.camera).origin.xyz) / float3(fast::max(view_depth, 0.00999999977648258209228515625));
        float parallax = ((move * float((*spvDescriptorSet0.camera).size.y)) * 0.5) / ((*spvDescriptorSet0.camera).up.w * fast::max(view_depth, 0.00999999977648258209228515625));
        for (int k = 0; (k < 48) && (parallax >= 1.0); k++)
        {
            float angle = float(k & 7) * 0.785398185253143310546875;
            int2 q = p + int2(round(((float2(cos(angle), sin(angle)) * parallax) * float((k >> 3) + 1)) / float2(6.0)));
            bool _711 = any(q < int2(0));
            bool _721;
            if (!_711)
            {
                _721 = any(q >= (*spvDescriptorSet0.camera).size.xy);
            }
            else
            {
                _721 = _711;
            }
            if (_721)
            {
                continue;
            }
            float beside = spvDescriptorSet0.depth_buffer.read(uint2(q), 0).x;
            if ((beside <= 0.0) || (beside >= depth))
            {
                continue;
            }
            float4 w = (*spvDescriptorSet0.camera).inv_view_projection * float4((((float2(q) + float2(0.5)) / float2((*spvDescriptorSet0.camera).size.xy)) * 2.0) - float2(1.0), beside, 1.0);
            float beside_depth = dot((w.xyz / float3(w.w)) - (*spvDescriptorSet0.camera).origin.xyz, (*spvDescriptorSet0.camera).forward.xyz);
            float3 behind = (*spvDescriptorSet0.camera).origin.xyz + (ray_1 * beside_depth);
            for (int i_1 = 0; i_1 < (*spvDescriptorSet0.camera).size.z; i_1++)
            {
                bool _795 = ((device float*)&(*spvDescriptorSet0.masks).data[i_1].range)[3u] > 0.0;
                bool _803;
                if (_795)
                {
                    _803 = beside_depth >= ((device float*)&(*spvDescriptorSet0.masks).data[i_1].range)[0u];
                }
                else
                {
                    _803 = _795;
                }
                bool _811;
                if (_803)
                {
                    _811 = beside_depth <= ((device float*)&(*spvDescriptorSet0.masks).data[i_1].range)[1u];
                }
                else
                {
                    _811 = _803;
                }
                if (_811)
                {
                    uint param = uint(i_1);
                    float3 param_1 = behind;
                    float3 lc = to_light_point(param, param_1, (*spvDescriptorSet0.masks));
                    lc.z -= ((device float*)&(*spvDescriptorSet0.masks).data[i_1].range)[2u];
                    uint param_2 = uint(i_1);
                    float3 param_3 = lc;
                    float3 param_4 = float3(0.0);
                    int2 param_5 = int2(-1);
                    mark_light(param_2, param_3, param_4, param_5, (*spvDescriptorSet0.masks), (*spvDescriptorSet0.grids));
                }
            }
        }
        float hidden_to = 0.0;
        if (edge)
        {
            float farthest = 1.0;
            for (int k_1 = 0; k_1 < 48; k_1++)
            {
                int2 q_1 = int2((((k_1 * 2) + 1) * (*spvDescriptorSet0.camera).size.x) / 96, clamp((p.y + (spvSMod(k_1, 3) * 8)) - 8, 0, (*spvDescriptorSet0.camera).size.y - 1));
                farthest = fast::min(farthest, spvDescriptorSet0.depth_buffer.read(uint2(q_1), 0).x);
            }
            float4 w_1 = (*spvDescriptorSet0.camera).inv_view_projection * float4(ndc, fast::max(farthest, 9.999999717180685365747194737196e-10), 1.0);
            float _898;
            if (farthest <= 0.0)
            {
                _898 = 1000000015047466219876688855040.0;
            }
            else
            {
                _898 = dot((w_1.xyz / float3(w_1.w)) - (*spvDescriptorSet0.camera).origin.xyz, (*spvDescriptorSet0.camera).forward.xyz);
            }
            hidden_to = _898;
        }
        for (int i_2 = 0; (i_2 < (*spvDescriptorSet0.camera).size.z) && edge; i_2++)
        {
            Mask _934;
            _934.to_light[0] = (*spvDescriptorSet0.masks).data[i_2].to_light[0];
            _934.to_light[1] = (*spvDescriptorSet0.masks).data[i_2].to_light[1];
            _934.to_light[2] = (*spvDescriptorSet0.masks).data[i_2].to_light[2];
            _934.extent = (*spvDescriptorSet0.masks).data[i_2].extent;
            _934.range = (*spvDescriptorSet0.masks).data[i_2].range;
            Mask m = _934;
            float from = fast::max(view_depth, m.range.x);
            float to = fast::min(hidden_to, m.range.y);
            if ((m.range.w <= 0.0) || (from >= to))
            {
                continue;
            }
            uint param_6 = uint(i_2);
            float3 param_7 = (*spvDescriptorSet0.camera).origin.xyz + (ray_1 * from);
            float3 a = to_light_point(param_6, param_7, (*spvDescriptorSet0.masks));
            uint param_8 = uint(i_2);
            float3 param_9 = (*spvDescriptorSet0.camera).origin.xyz + (ray_1 * to);
            float3 b = to_light_point(param_8, param_9, (*spvDescriptorSet0.masks));
            int steps = clamp(int(ceil(length(b.xy - a.xy) / fast::min(m.extent.z, m.extent.w))), 1, 128);
            for (int k_2 = 0; k_2 <= steps; k_2++)
            {
                float3 lc_1 = mix(a, b, float3(float(k_2) / float(steps)));
                lc_1.z -= m.range.z;
                uint param_10 = uint(i_2);
                float3 param_11 = lc_1;
                float3 param_12 = float3(0.0);
                int2 param_13 = int2(-1);
                mark_light(param_10, param_11, param_12, param_13, (*spvDescriptorSet0.masks), (*spvDescriptorSet0.grids));
            }
        }
    }
    for (int i_3 = 0; i_3 < (*spvDescriptorSet0.camera).size.z; i_3++)
    {
        bool _1048 = view_depth < ((device float*)&(*spvDescriptorSet0.masks).data[i_3].range)[0u];
        bool _1057;
        if (!_1048)
        {
            _1057 = view_depth > ((device float*)&(*spvDescriptorSet0.masks).data[i_3].range)[1u];
        }
        else
        {
            _1057 = _1048;
        }
        if (_1057)
        {
            continue;
        }
        uint param_14 = uint(i_3);
        float3 param_15 = pos;
        float3 lc_2 = to_light_point(param_14, param_15, (*spvDescriptorSet0.masks));
        lc_2.z -= ((device float*)&(*spvDescriptorSet0.masks).data[i_3].range)[2u];
        uint param_16 = uint(i_3);
        float3 param_17 = lc_2;
        float3 param_18 = float3(0.0);
        int2 param_19 = int2(-1);
        mark_light(param_16, param_17, param_18, param_19, (*spvDescriptorSet0.masks), (*spvDescriptorSet0.grids));
    }
}

