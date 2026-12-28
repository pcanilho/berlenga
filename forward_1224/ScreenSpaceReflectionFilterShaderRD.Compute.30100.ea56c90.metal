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
    int2 screen_size;
    uint mip_level;
    int pad;
    int2 rendered_size;
    int2 source_rendered_size;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source [[id(0)]];
    sampler sourceSmplr [[id(1)]];
    texture2d<float, access::write> dest [[id(2)]];
};

constant spvUnsafeArray<float, 7> _554 = spvUnsafeArray<float, 7>({ 0.071303434669971466064453125, 0.13151411712169647216796875, 0.189879238605499267578125, 0.2146064341068267822265625, 0.189879238605499267578125, 0.13151411712169647216796875, 0.071303434669971466064453125 });

static inline __attribute__((always_inline))
float4 get_sample(thread const int2& pixel_pos, constant Params& params, texture2d<float> source, sampler sourceSmplr)
{
    if (params.rendered_size.x > 0)
    {
        float2 source_pos = ((float2(clamp(pixel_pos, int2(0), params.rendered_size - int2(1))) + float2(0.5)) * float2(params.source_rendered_size)) / float2(params.rendered_size);
        return source.sample(sourceSmplr, (source_pos / float2(int2(source.get_width(), source.get_height()))), level(0.0));
    }
    return source.sample(sourceSmplr, ((float2(pixel_pos) + float2(0.5)) / float2(params.screen_size)), level(0.0));
}

static inline __attribute__((always_inline))
float get_weight(thread const float4& c, constant Params& params)
{
    return mix(fast::clamp(float(params.mip_level) * 0.20000000298023223876953125, 0.0, 1.0), 1.0, c.w);
}

static inline __attribute__((always_inline))
float4 apply_gaus_horz(thread const int2& local, constant Params& params, threadgroup spvUnsafeArray<spvUnsafeArray<float4, 16>, 16>& cache)
{
    float4 c0 = cache[local.x - 3][local.y];
    float4 param = c0;
    float w0 = 0.071303434669971466064453125 * get_weight(param, params);
    float4 c1 = cache[local.x - 2][local.y];
    float4 param_1 = c1;
    float w1 = 0.13151411712169647216796875 * get_weight(param_1, params);
    float4 c2 = cache[local.x - 1][local.y];
    float4 param_2 = c2;
    float w2 = 0.189879238605499267578125 * get_weight(param_2, params);
    float4 c3 = cache[local.x][local.y];
    float4 param_3 = c3;
    float w3 = 0.2146064341068267822265625 * get_weight(param_3, params);
    float4 c4 = cache[local.x + 1][local.y];
    float4 param_4 = c4;
    float w4 = 0.189879238605499267578125 * get_weight(param_4, params);
    float4 c5 = cache[local.x + 2][local.y];
    float4 param_5 = c5;
    float w5 = 0.13151411712169647216796875 * get_weight(param_5, params);
    float4 c6 = cache[local.x + 3][local.y];
    float4 param_6 = c6;
    float w6 = 0.071303434669971466064453125 * get_weight(param_6, params);
    float4 c = ((((((c0 * w0) + (c1 * w1)) + (c2 * w2)) + (c3 * w3)) + (c4 * w4)) + (c5 * w5)) + (c6 * w6);
    float w = (((((w0 + w1) + w2) + w3) + w4) + w5) + w6;
    if (w > 0.0)
    {
        c /= float4(w);
    }
    else
    {
        c = float4(0.0);
    }
    return c;
}

static inline __attribute__((always_inline))
float4 apply_gaus_vert(thread const int2& local, constant Params& params, threadgroup spvUnsafeArray<spvUnsafeArray<float4, 16>, 8>& temp_cache)
{
    float4 c0 = temp_cache[local.x][local.y - 3];
    float4 param = c0;
    float w0 = 0.071303434669971466064453125 * get_weight(param, params);
    float4 c1 = temp_cache[local.x][local.y - 2];
    float4 param_1 = c1;
    float w1 = 0.13151411712169647216796875 * get_weight(param_1, params);
    float4 c2 = temp_cache[local.x][local.y - 1];
    float4 param_2 = c2;
    float w2 = 0.189879238605499267578125 * get_weight(param_2, params);
    float4 c3 = temp_cache[local.x][local.y];
    float4 param_3 = c3;
    float w3 = 0.2146064341068267822265625 * get_weight(param_3, params);
    float4 c4 = temp_cache[local.x][local.y + 1];
    float4 param_4 = c4;
    float w4 = 0.189879238605499267578125 * get_weight(param_4, params);
    float4 c5 = temp_cache[local.x][local.y + 2];
    float4 param_5 = c5;
    float w5 = 0.13151411712169647216796875 * get_weight(param_5, params);
    float4 c6 = temp_cache[local.x][local.y + 3];
    float4 param_6 = c6;
    float w6 = 0.071303434669971466064453125 * get_weight(param_6, params);
    float4 c = ((((((c0 * w0) + (c1 * w1)) + (c2 * w2)) + (c3 * w3)) + (c4 * w4)) + (c5 * w5)) + (c6 * w6);
    float w = (((((w0 + w1) + w2) + w3) + w4) + w5) + w6;
    if (w > 0.0)
    {
        c /= float4(w);
    }
    else
    {
        c = float4(0.0);
    }
    return c;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<spvUnsafeArray<float4, 16>, 16> cache;
    threadgroup spvUnsafeArray<spvUnsafeArray<float4, 16>, 8> temp_cache;
    int2 global = int2(gl_GlobalInvocationID.xy);
    int2 local = int2(gl_LocalInvocationID.xy);
    int2 param = ((global + local) - int2(4)) + int2(0);
    cache[(local.x * 2) + 0][(local.y * 2) + 0] = get_sample(param, params, spvDescriptorSet0.source, spvDescriptorSet0.sourceSmplr);
    int2 param_1 = ((global + local) - int2(4)) + int2(1, 0);
    cache[(local.x * 2) + 1][(local.y * 2) + 0] = get_sample(param_1, params, spvDescriptorSet0.source, spvDescriptorSet0.sourceSmplr);
    int2 param_2 = ((global + local) - int2(4)) + int2(0, 1);
    cache[(local.x * 2) + 0][(local.y * 2) + 1] = get_sample(param_2, params, spvDescriptorSet0.source, spvDescriptorSet0.sourceSmplr);
    int2 param_3 = ((global + local) - int2(4)) + int2(1);
    cache[(local.x * 2) + 1][(local.y * 2) + 1] = get_sample(param_3, params, spvDescriptorSet0.source, spvDescriptorSet0.sourceSmplr);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    int2 param_4 = int2(local.x + 4, (local.y * 2) + 0);
    temp_cache[local.x][(local.y * 2) + 0] = apply_gaus_horz(param_4, params, cache);
    int2 param_5 = int2(local.x + 4, (local.y * 2) + 1);
    temp_cache[local.x][(local.y * 2) + 1] = apply_gaus_horz(param_5, params, cache);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (any(global >= params.screen_size))
    {
        return;
    }
    int2 param_6 = local + int2(0, 4);
    spvDescriptorSet0.dest.write(apply_gaus_vert(param_6, params, temp_cache), uint2(global));
}

