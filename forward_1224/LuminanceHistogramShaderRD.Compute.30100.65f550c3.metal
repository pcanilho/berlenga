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

struct Params
{
    int2 source_size;
    float max_luminance;
    float min_luminance;
    float exposure_adjust;
    float low_fraction;
    float high_fraction;
    uint set_immediate;
    float dark_luminance;
    float dark_strength;
    float pad[2];
};

struct Histogram
{
    uint bins[64];
};

struct spvDescriptorSetBuffer0
{
    device Histogram* __restrict histogram [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_texture [[id(0)]];
    sampler source_textureSmplr [[id(1)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    threadgroup spvUnsafeArray<uint, 64> local_bins;
    uint t = gl_LocalInvocationIndex;
    if (t < 64u)
    {
        local_bins[t] = 0u;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (all(pos < params.source_size))
    {
        float3 v = spvDescriptorSet1.source_texture.read(uint2(pos), 0).xyz;
        float l = fast::max(v.x, fast::max(v.y, v.z));
        float _81;
        if (l > 0.0)
        {
            _81 = (log2(l) - (-16.0)) / 32.0;
        }
        else
        {
            _81 = 0.0;
        }
        float f = _81;
        uint bin = uint(fast::clamp(f * 64.0, 0.0, 63.0));
        uint _101 = atomic_fetch_add_explicit((threadgroup atomic_uint*)&local_bins[bin], 1u, memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    bool _103 = t < 64u;
    bool _110;
    if (_103)
    {
        _110 = local_bins[t] != 0u;
    }
    else
    {
        _110 = _103;
    }
    if (_110)
    {
        uint _123 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet0.histogram).bins[t], local_bins[t], memory_order_relaxed);
    }
}

