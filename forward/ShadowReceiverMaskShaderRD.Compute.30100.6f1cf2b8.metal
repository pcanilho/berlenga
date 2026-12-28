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

struct Boxes
{
    float4 data[1];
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
    device Boxes* __restrict boxes [[id(3)]];
    device Columns* __restrict columns [[id(4)]];
};

static inline __attribute__((always_inline))
bool clip_to_view(thread const float3& p_centre, thread const float3& p_extent, thread const float& p_near, thread const float& p_far, thread float3& r_centre, thread float3& r_extent, constant Camera& camera)
{
    float3 rel = p_centre - camera.origin.xyz;
    float3 cv = float3(dot(rel, camera.right.xyz), dot(rel, camera.up.xyz), dot(rel, camera.forward.xyz));
    float3 ev = float3(dot(p_extent, abs(camera.right.xyz)), dot(p_extent, abs(camera.up.xyz)), dot(p_extent, abs(camera.forward.xyz)));
    float z0 = fast::max(cv.z - ev.z, p_near);
    float z1 = fast::min(cv.z + ev.z, p_far);
    if (z0 > z1)
    {
        return false;
    }
    float2 lo = cv.xy - ev.xy;
    float2 hi = cv.xy + ev.xy;
    if (camera.right.w >= 0.0)
    {
        float2 reach = float2(camera.right.w, camera.up.w) * fast::max(z1, 0.0);
        lo = fast::max(lo, -reach);
        hi = fast::min(hi, reach);
        if (any(lo > hi))
        {
            return false;
        }
    }
    r_centre = float3((lo + hi) * 0.5, (z0 + z1) * 0.5);
    r_extent = float3((hi - lo) * 0.5, (z1 - z0) * 0.5);
    return true;
}

static inline __attribute__((always_inline))
float3 to_light_point(thread const uint& p_mask, thread const float3& p_world, device Masks& __restrict masks)
{
    Mask _245;
    _245.to_light[0] = masks.data[p_mask].to_light[0];
    _245.to_light[1] = masks.data[p_mask].to_light[1];
    _245.to_light[2] = masks.data[p_mask].to_light[2];
    _245.extent = masks.data[p_mask].extent;
    _245.range = masks.data[p_mask].range;
    Mask m = _245;
    return (p_world * float3x3(float3(m.to_light[0].xyz), float3(m.to_light[1].xyz), float3(m.to_light[2].xyz))) + float3(m.to_light[0].w, m.to_light[1].w, m.to_light[2].w);
}

static inline __attribute__((always_inline))
uint orderable(thread const float& p_value)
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
void mark_light(thread const uint& p_mask, thread const float3& lc, thread const float3& le, thread const int2& p_cell_only, device Masks& __restrict masks, device Grids& __restrict grids)
{
    Mask _83;
    _83.to_light[0] = masks.data[p_mask].to_light[0];
    _83.to_light[1] = masks.data[p_mask].to_light[1];
    _83.to_light[2] = masks.data[p_mask].to_light[2];
    _83.extent = masks.data[p_mask].extent;
    _83.range = masks.data[p_mask].range;
    Mask m = _83;
    float2 texel = (m.extent.xy * 2.0) / float2(128.0);
    int2 c0 = int2(floor(((lc.xy - le.xy) + m.extent.xy) / texel));
    int2 c1 = int2(floor(((lc.xy + le.xy) + m.extent.xy) / texel));
    bool _129 = any(c1 < int2(0));
    bool _138;
    if (!_129)
    {
        _138 = any(c0 >= int2(128));
    }
    else
    {
        _138 = _129;
    }
    if (_138)
    {
        return;
    }
    float param = -(lc.z - le.z);
    uint deepest = orderable(param);
    if (p_cell_only.x >= 0)
    {
        bool _161 = all(p_cell_only >= c0);
        bool _168;
        if (_161)
        {
            _168 = all(p_cell_only <= c1);
        }
        else
        {
            _168 = _161;
        }
        if (_168)
        {
            uint _192 = atomic_fetch_max_explicit((device atomic_uint*)&grids.data[(((p_mask * 128u) * 128u) + (uint(p_cell_only.y) * 128u)) + uint(p_cell_only.x)], deepest, memory_order_relaxed);
        }
        return;
    }
    c0 = clamp(c0, int2(0), int2(127));
    c1 = clamp(c1, int2(0), int2(127));
    for (int y = c0.y; y <= c1.y; y++)
    {
        for (int x = c0.x; x <= c1.x; x++)
        {
            uint _236 = atomic_fetch_max_explicit((device atomic_uint*)&grids.data[(((p_mask * 128u) * 128u) + (uint(y) * 128u)) + uint(x)], deepest, memory_order_relaxed);
        }
    }
}

static inline __attribute__((always_inline))
void mark_view(thread const uint& p_mask, thread const float3& p_centre, thread const float3& p_extent, thread const int2& p_cell_only, device Masks& __restrict masks, device Grids& __restrict grids, constant Camera& camera)
{
    Mask _288;
    _288.to_light[0] = masks.data[p_mask].to_light[0];
    _288.to_light[1] = masks.data[p_mask].to_light[1];
    _288.to_light[2] = masks.data[p_mask].to_light[2];
    _288.extent = masks.data[p_mask].extent;
    _288.range = masks.data[p_mask].range;
    Mask m = _288;
    float3 world = ((camera.origin.xyz + (camera.right.xyz * p_centre.x)) + (camera.up.xyz * p_centre.y)) + (camera.forward.xyz * p_centre.z);
    float3x3 rows = float3x3(float3(m.to_light[0].xyz), float3(m.to_light[1].xyz), float3(m.to_light[2].xyz));
    float3 le = ((abs(camera.right.xyz * rows) * p_extent.x) + (abs(camera.up.xyz * rows) * p_extent.y)) + (abs(camera.forward.xyz * rows) * p_extent.z);
    uint param = p_mask;
    float3 param_1 = world;
    uint param_2 = p_mask;
    float3 param_3 = to_light_point(param, param_1, masks);
    float3 param_4 = le;
    int2 param_5 = p_cell_only;
    mark_light(param_2, param_3, param_4, param_5, masks, grids);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 cell = int2(gl_GlobalInvocationID.xy);
    uint z = gl_GlobalInvocationID.z;
    uint mask = z % uint((*spvDescriptorSet0.camera).size.z);
    uint box = z / uint((*spvDescriptorSet0.camera).size.z);
    bool _552 = box >= uint((*spvDescriptorSet0.camera).size.w);
    bool _559;
    if (!_552)
    {
        _559 = any(cell >= int2(128));
    }
    else
    {
        _559 = _552;
    }
    if (_559)
    {
        return;
    }
    float3 centre = (*spvDescriptorSet0.boxes).data[box * 2u].xyz;
    float3 extent = (*spvDescriptorSet0.boxes).data[(box * 2u) + 1u].xyz;
    float near = ((device float*)&(*spvDescriptorSet0.masks).data[mask].range)[0u];
    if ((*spvDescriptorSet0.camera).fog_size.w != 0)
    {
        near = fast::max(near, (*spvDescriptorSet0.camera).fog.x);
    }
    float3 param = centre;
    float3 param_1 = extent;
    float param_2 = near;
    float param_3 = ((device float*)&(*spvDescriptorSet0.masks).data[mask].range)[1u];
    float3 param_4;
    float3 param_5;
    bool _611 = clip_to_view(param, param_1, param_2, param_3, param_4, param_5, (*spvDescriptorSet0.camera));
    float3 vc = param_4;
    float3 ve = param_5;
    if (!_611)
    {
        return;
    }
    uint param_6 = mask;
    float3 param_7 = vc;
    float3 param_8 = ve;
    int2 param_9 = cell;
    mark_view(param_6, param_7, param_8, param_9, (*spvDescriptorSet0.masks), (*spvDescriptorSet0.grids), (*spvDescriptorSet0.camera));
}

