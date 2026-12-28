#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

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
    float pad[3];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_luminance [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_luminance [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> prev_luminance [[id(0)]];
    sampler prev_luminanceSmplr [[id(1)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    threadgroup spvUnsafeArray<float, 64> tmp_data;
    uint t = (gl_LocalInvocationID.y * 8u) + gl_LocalInvocationID.x;
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos < params.source_size))
    {
        tmp_data[t] = spvDescriptorSet0.source_luminance.read(uint2(pos)).x;
    }
    else
    {
        tmp_data[t] = 0.0;
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    uint size = 32u;
    do
    {
        if (t < size)
        {
            tmp_data[t] += tmp_data[t + size];
        }
        threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
        size = size >> uint(1);
    } while (size >= 1u);
    if (t == 0u)
    {
        int2 rect_size = min((params.source_size - pos), int2(8));
        float avg = tmp_data[0] / float(rect_size.x * rect_size.y);
        pos /= int2(8);
        float prev_lum = spvDescriptorSet2.prev_luminance.read(uint2(int2(0)), 0).x;
        avg = fast::clamp(prev_lum + ((avg - prev_lum) * params.exposure_adjust), params.min_luminance, params.max_luminance);
        spvDescriptorSet1.dest_luminance.write(float4(avg), uint2(pos));
    }
}

