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
    device Columns* __restrict columns [[id(3)]];
};

static inline __attribute__((always_inline))
float3 to_light_point(thread const uint& p_mask, thread const float3& p_world, device Masks& __restrict masks)
{
    Mask _236;
    _236.to_light[0] = masks.data[p_mask].to_light[0];
    _236.to_light[1] = masks.data[p_mask].to_light[1];
    _236.to_light[2] = masks.data[p_mask].to_light[2];
    _236.extent = masks.data[p_mask].extent;
    _236.range = masks.data[p_mask].range;
    Mask m = _236;
    return (p_world * float3x3(float3(m.to_light[0].xyz), float3(m.to_light[1].xyz), float3(m.to_light[2].xyz))) + float3(m.to_light[0].w, m.to_light[1].w, m.to_light[2].w);
}

static inline __attribute__((always_inline))
uint orderable(thread const float& p_value)
{
    uint b = as_type<uint>(p_value);
    uint _46;
    if ((b & 2147483648u) != 0u)
    {
        _46 = ~b;
    }
    else
    {
        _46 = b | 2147483648u;
    }
    return _46;
}

static inline __attribute__((always_inline))
void mark_light(thread const uint& p_mask, thread const float3& lc, thread const float3& le, thread const int2& p_cell_only, device Masks& __restrict masks, device Grids& __restrict grids)
{
    Mask _74;
    _74.to_light[0] = masks.data[p_mask].to_light[0];
    _74.to_light[1] = masks.data[p_mask].to_light[1];
    _74.to_light[2] = masks.data[p_mask].to_light[2];
    _74.extent = masks.data[p_mask].extent;
    _74.range = masks.data[p_mask].range;
    Mask m = _74;
    float2 texel = (m.extent.xy * 2.0) / float2(128.0);
    int2 c0 = int2(floor(((lc.xy - le.xy) + m.extent.xy) / texel));
    int2 c1 = int2(floor(((lc.xy + le.xy) + m.extent.xy) / texel));
    bool _120 = any(c1 < int2(0));
    bool _129;
    if (!_120)
    {
        _129 = any(c0 >= int2(128));
    }
    else
    {
        _129 = _120;
    }
    if (_129)
    {
        return;
    }
    float param = -(lc.z - le.z);
    uint deepest = orderable(param);
    if (p_cell_only.x >= 0)
    {
        bool _152 = all(p_cell_only >= c0);
        bool _159;
        if (_152)
        {
            _159 = all(p_cell_only <= c1);
        }
        else
        {
            _159 = _152;
        }
        if (_159)
        {
            uint _183 = atomic_fetch_max_explicit((device atomic_uint*)&grids.data[(((p_mask * 128u) * 128u) + (uint(p_cell_only.y) * 128u)) + uint(p_cell_only.x)], deepest, memory_order_relaxed);
        }
        return;
    }
    c0 = clamp(c0, int2(0), int2(127));
    c1 = clamp(c1, int2(0), int2(127));
    for (int y = c0.y; y <= c1.y; y++)
    {
        for (int x = c0.x; x <= c1.x; x++)
        {
            uint _227 = atomic_fetch_max_explicit((device atomic_uint*)&grids.data[(((p_mask * 128u) * 128u) + (uint(y) * 128u)) + uint(x)], deepest, memory_order_relaxed);
        }
    }
}

static inline __attribute__((always_inline))
void mark(thread const uint& p_mask, thread const float3& p_centre, thread const float3& p_extent, thread const int2& p_cell_only, device Masks& __restrict masks, device Grids& __restrict grids)
{
    Mask _279;
    _279.to_light[0] = masks.data[p_mask].to_light[0];
    _279.to_light[1] = masks.data[p_mask].to_light[1];
    _279.to_light[2] = masks.data[p_mask].to_light[2];
    _279.extent = masks.data[p_mask].extent;
    _279.range = masks.data[p_mask].range;
    Mask m = _279;
    float3 le = p_extent * float3x3(float3(abs(m.to_light[0].xyz)), float3(abs(m.to_light[1].xyz)), float3(abs(m.to_light[2].xyz)));
    uint param = p_mask;
    float3 param_1 = p_centre;
    uint param_2 = p_mask;
    float3 param_3 = to_light_point(param, param_1, masks);
    float3 param_4 = le;
    int2 param_5 = p_cell_only;
    mark_light(param_2, param_3, param_4, param_5, masks, grids);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int3 f = int3(gl_GlobalInvocationID);
    if (any(f >= (*spvDescriptorSet0.camera).fog_size.xyz))
    {
        return;
    }
    uint far_inverted = 0u;
    int around = int((*spvDescriptorSet0.camera).fog.z);
    int _358 = max((f.y - around), 0);
    for (int y = _358; y <= min((f.y + around), ((*spvDescriptorSet0.camera).fog_size.y - 1)); y++)
    {
        int _380 = max((f.x - around), 0);
        for (int x = _380; x <= min((f.x + around), ((*spvDescriptorSet0.camera).fog_size.x - 1)); x++)
        {
            far_inverted = max(far_inverted, (*spvDescriptorSet0.columns).data[(y * (*spvDescriptorSet0.camera).fog_size.x) + x]);
        }
    }
    if (far_inverted == 0u)
    {
        return;
    }
    float far_depth = as_type<float>(~far_inverted);
    float fog_length = (*spvDescriptorSet0.camera).fog.x;
    float spread = (*spvDescriptorSet0.camera).fog.y;
    float reach = fog_length;
    if (far_depth > 0.0)
    {
        float4 w = (*spvDescriptorSet0.camera).inv_view_projection * float4(0.0, 0.0, far_depth, 1.0);
        reach = fast::min(dot((w.xyz / float3(w.w)) - (*spvDescriptorSet0.camera).origin.xyz, (*spvDescriptorSet0.camera).forward.xyz), fog_length);
    }
    int last = int(floor(powr(fast::clamp(reach / fog_length, 0.0, 1.0), 1.0 / spread) * float((*spvDescriptorSet0.camera).fog_size.z))) + int((*spvDescriptorSet0.camera).fog.w);
    if (f.z > last)
    {
        return;
    }
    float3 cell = float3(1.0) / float3((*spvDescriptorSet0.camera).fog_size.xyz);
    float u0 = powr(float(f.z) * cell.z, spread);
    float u1 = powr(float(f.z + 1) * cell.z, spread);
    float3 lo = float3(1000000015047466219876688855040.0);
    float3 hi = float3(-1000000015047466219876688855040.0);
    for (int k = 0; k < 8; k++)
    {
        float u = ((k & 4) != 0) ? u1 : u0;
        float2 half_extent = mix((*spvDescriptorSet0.camera).fog_extents.xy, (*spvDescriptorSet0.camera).fog_extents.zw, float2(u));
        float2 unit = (float2(f.xy) + float2(float(k & 1), float((k >> 1) & 1))) * cell.xy;
        float2 v = ((unit * 2.0) - float2(1.0)) * half_extent;
        float3 corner = (((*spvDescriptorSet0.camera).origin.xyz + ((*spvDescriptorSet0.camera).right.xyz * v.x)) + ((*spvDescriptorSet0.camera).up.xyz * v.y)) + ((*spvDescriptorSet0.camera).forward.xyz * (fog_length * u));
        lo = fast::min(lo, corner);
        hi = fast::max(hi, corner);
    }
    float near_view = fog_length * u0;
    float far_view = fog_length * u1;
    for (int i = 0; i < (*spvDescriptorSet0.camera).size.z; i++)
    {
        bool _625 = far_view < ((device float*)&(*spvDescriptorSet0.masks).data[i].range)[0u];
        bool _634;
        if (!_625)
        {
            _634 = near_view > ((device float*)&(*spvDescriptorSet0.masks).data[i].range)[1u];
        }
        else
        {
            _634 = _625;
        }
        if (_634)
        {
            continue;
        }
        uint param = uint(i);
        float3 param_1 = (lo + hi) * 0.5;
        float3 param_2 = (hi - lo) * 0.5;
        int2 param_3 = int2(-1);
        mark(param, param_1, param_2, param_3, (*spvDescriptorSet0.masks), (*spvDescriptorSet0.grids));
    }
}

