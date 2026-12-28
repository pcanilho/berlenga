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
    float border_size;
    uint size;
    uint pad1;
    uint pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_octmap [[id(0)]];
    sampler source_octmapSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_octmap [[id(0)]];
};

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _56 = v;
    float3 _61 = v;
    float2 _63 = _61.xy + ((-sign(_56.xy)) * t);
    v.x = _63.x;
    v.y = _63.y;
    return fast::normalize(v);
}

static inline __attribute__((always_inline))
float3 oct_to_vec3_with_border(thread float2& uv, thread const float& border_size)
{
    uv = (uv - float2(0.5)) * (2.0 / border_size);
    float2 mask = step(float2(1.0), abs(uv));
    uv = (fast::clamp(uv, float2(-1.0), float2(1.0)) * 2.0) - uv;
    uv = mix(uv, -uv, mask.yx);
    float2 param = uv;
    return oct_to_vec3(param);
}

static inline __attribute__((always_inline))
float calcWeight(thread const float& u, thread const float& v, constant Params& params)
{
    float2 param = (float2(u, v) * 0.5) + float2(0.5);
    float param_1 = params.border_size;
    float3 _155 = oct_to_vec3_with_border(param, param_1);
    float3 d = _155;
    return 1.0 / powr(abs(d.z) + 1.0, 3.0);
}

static inline __attribute__((always_inline))
float3 float_color_dither(thread const float3& p_color, thread const float3& p_noise)
{
    float3 color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    float3 power = as_type<float3>(as_type<uint3>(fast::max(color, float3(6.103515625e-05))) & uint3(2139095040u));
    float3 step_size = power * float3(0.015625, 0.015625, 0.03125);
    return floor((color / step_size) + p_noise) * step_size;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint2 id = gl_GlobalInvocationID.xy;
    bool _180 = id.x < params.size;
    bool _188;
    if (_180)
    {
        _188 = id.y < params.size;
    }
    else
    {
        _188 = _180;
    }
    if (_188)
    {
        float inv_size = 1.0 / float(params.size);
        uint2 sample_id = id;
        float u0 = ((((float(sample_id.x) * 2.0) + 1.0) - 0.75) * inv_size) - 1.0;
        float u1 = ((((float(sample_id.x) * 2.0) + 1.0) + 0.75) * inv_size) - 1.0;
        float v0 = ((((float(sample_id.y) * 2.0) + 1.0) - 0.75) * inv_size) - 1.0;
        float v1 = ((((float(sample_id.y) * 2.0) + 1.0) + 0.75) * inv_size) - 1.0;
        float param = u0;
        float param_1 = v0;
        spvUnsafeArray<float, 4> weights;
        weights[0] = calcWeight(param, param_1, params);
        float param_2 = u1;
        float param_3 = v0;
        weights[1] = calcWeight(param_2, param_3, params);
        float param_4 = u0;
        float param_5 = v1;
        weights[2] = calcWeight(param_4, param_5, params);
        float param_6 = u1;
        float param_7 = v1;
        weights[3] = calcWeight(param_6, param_7, params);
        float wsum = 0.5 / (((weights[0] + weights[1]) + weights[2]) + weights[3]);
        for (int i = 0; i < 4; i++)
        {
            weights[i] = (weights[i] * wsum) + 0.125;
        }
        float4 color = spvDescriptorSet0.source_octmap.sample(spvDescriptorSet0.source_octmapSmplr, ((float2(u0, v0) * 0.5) + float2(0.5)), level(0.0)) * weights[0];
        color += (spvDescriptorSet0.source_octmap.sample(spvDescriptorSet0.source_octmapSmplr, ((float2(u1, v0) * 0.5) + float2(0.5)), level(0.0)) * weights[1]);
        color += (spvDescriptorSet0.source_octmap.sample(spvDescriptorSet0.source_octmapSmplr, ((float2(u0, v1) * 0.5) + float2(0.5)), level(0.0)) * weights[2]);
        color += (spvDescriptorSet0.source_octmap.sample(spvDescriptorSet0.source_octmapSmplr, ((float2(u1, v1) * 0.5) + float2(0.5)), level(0.0)) * weights[3]);
        float3 param_8 = color.xyz;
        float3 param_9 = float3(0.5);
        float3 _365 = float_color_dither(param_8, param_9);
        color.x = _365.x;
        color.y = _365.y;
        color.z = _365.z;
        spvDescriptorSet1.dest_octmap.write(color, uint2(int2(id)));
    }
}

