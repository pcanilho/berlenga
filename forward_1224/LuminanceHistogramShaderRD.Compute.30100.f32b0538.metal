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

struct Histogram
{
    uint bins[64];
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

struct spvDescriptorSetBuffer0
{
    device Histogram* __restrict histogram [[id(0)]];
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

static inline __attribute__((always_inline))
float bin_center(thread const uint& p_bin)
{
    return exp2((-16.0) + ((float(p_bin) + 0.5) * 0.5));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]])
{
    threadgroup spvUnsafeArray<uint, 64> counts;
    uint t = gl_LocalInvocationIndex;
    counts[t] = (*spvDescriptorSet0.histogram).bins[t];
    threadgroup_barrier(mem_flags::mem_threadgroup);
    (*spvDescriptorSet0.histogram).bins[t] = 0u;
    if (t != 0u)
    {
        return;
    }
    uint total = 0u;
    for (uint i = 0u; i < 64u; i++)
    {
        total += counts[i];
    }
    float low = float(total) * params.low_fraction;
    float high = float(total) * params.high_fraction;
    float below = 0.0;
    float sum = 0.0;
    float weight = 0.0;
    for (uint i_1 = 0u; i_1 < 64u; i_1++)
    {
        float c = float(counts[i_1]);
        float take = fast::clamp(below + c, low, high) - fast::clamp(below, low, high);
        uint param = i_1;
        sum += (take * bin_center(param));
        weight += take;
        below += c;
    }
    float _140;
    if (weight > 0.0)
    {
        _140 = sum / weight;
    }
    else
    {
        _140 = 0.0;
    }
    float avg = _140;
    bool _154 = (params.dark_luminance > 0.0) && (avg > 0.0);
    bool _161;
    if (_154)
    {
        _161 = avg < params.dark_luminance;
    }
    else
    {
        _161 = _154;
    }
    if (_161)
    {
        float compensation = fast::max(powr(avg / params.dark_luminance, params.dark_strength), 0.0625);
        avg /= compensation;
    }
    if (params.set_immediate == 0u)
    {
        float prev_lum = spvDescriptorSet2.prev_luminance.read(uint2(int2(0)), 0).x;
        avg = prev_lum + ((avg - prev_lum) * fast::min(params.exposure_adjust, 1.0));
    }
    avg = fast::clamp(avg, params.min_luminance, params.max_luminance);
    spvDescriptorSet1.dest_luminance.write(float4(avg), uint2(int2(0)));
}

