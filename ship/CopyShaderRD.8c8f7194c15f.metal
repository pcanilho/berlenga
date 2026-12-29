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
    int4 section;
    int2 target;
    uint flags;
    float luminance_multiplier;
    float glow_strength;
    float glow_bloom;
    float glow_hdr_threshold;
    float glow_hdr_scale;
    float glow_exposure;
    float glow_white;
    float glow_luminance_cap;
    float glow_auto_exposure_scale;
    float camera_z_far;
    float camera_z_near;
    float2 octmap_border_size;
    float4 set_color;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_auto_exposure [[id(0)]];
    sampler source_auto_exposureSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer3
{
    texture2d<float, access::write> dest_buffer [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<float4, 256> local_cache;
    threadgroup spvUnsafeArray<float4, 128> temp_cache;
    int2 pos = int2(gl_GlobalInvocationID.xy);
    float2 quad_center_uv = fast::clamp((float2((uint2(params.section.xy) + gl_GlobalInvocationID.xy) + gl_LocalInvocationID.xy) - float2(3.5)) / float2(params.section.zw), float2(0.5) / float2(params.section.zw), float2(1.0) - (float2(1.5) / float2(params.section.zw)));
    uint dest_index = (gl_LocalInvocationID.x * 2u) + ((gl_LocalInvocationID.y * 2u) * 16u);
    local_cache[dest_index] = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, quad_center_uv, level(0.0));
    local_cache[dest_index + 1u] = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (quad_center_uv + float2(1.0 / float(params.section.z), 0.0)), level(0.0));
    local_cache[dest_index + 16u] = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (quad_center_uv + float2(0.0, 1.0 / float(params.section.w))), level(0.0));
    local_cache[(dest_index + 16u) + 1u] = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, (quad_center_uv + (float2(1.0) / float2(params.section.zw))), level(0.0));
    if ((params.flags & 16u) != 0u)
    {
        float3 tonemap_col = float3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625) / float3(fast::max(params.glow_luminance_cap, 6.0));
        local_cache[dest_index] /= float4(1.0 + dot(local_cache[dest_index].xyz, tonemap_col));
        uint _175 = dest_index + 1u;
        local_cache[_175] /= float4(1.0 + dot(local_cache[dest_index + 1u].xyz, tonemap_col));
        uint _190 = dest_index + 16u;
        local_cache[_190] /= float4(1.0 + dot(local_cache[dest_index + 16u].xyz, tonemap_col));
        uint _206 = (dest_index + 16u) + 1u;
        local_cache[_206] /= float4(1.0 + dot(local_cache[(dest_index + 16u) + 1u].xyz, tonemap_col));
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint read_index = (gl_LocalInvocationID.x + (gl_LocalInvocationID.y * 32u)) + 4u;
    float4 color_top = float4(0.0);
    color_top += (local_cache[read_index] * 0.2023999989032745361328125);
    color_top += (local_cache[read_index + 1u] * 0.17900000512599945068359375);
    color_top += (local_cache[read_index + 2u] * 0.12399999797344207763671875);
    color_top += (local_cache[read_index + 3u] * 0.067199997603893280029296875);
    color_top += (local_cache[read_index - 1u] * 0.17900000512599945068359375);
    color_top += (local_cache[read_index - 2u] * 0.12399999797344207763671875);
    color_top += (local_cache[read_index - 3u] * 0.067199997603893280029296875);
    color_top += (local_cache[read_index + 4u] * 0.02850000001490116119384765625);
    color_top += (local_cache[read_index - 4u] * 0.02850000001490116119384765625);
    float4 color_bottom = float4(0.0);
    color_bottom += (local_cache[read_index + 16u] * 0.2023999989032745361328125);
    color_bottom += (local_cache[(read_index + 1u) + 16u] * 0.17900000512599945068359375);
    color_bottom += (local_cache[(read_index + 2u) + 16u] * 0.12399999797344207763671875);
    color_bottom += (local_cache[(read_index + 3u) + 16u] * 0.067199997603893280029296875);
    color_bottom += (local_cache[(read_index - 1u) + 16u] * 0.17900000512599945068359375);
    color_bottom += (local_cache[(read_index - 2u) + 16u] * 0.12399999797344207763671875);
    color_bottom += (local_cache[(read_index - 3u) + 16u] * 0.067199997603893280029296875);
    color_bottom += (local_cache[(read_index + 4u) + 16u] * 0.02850000001490116119384765625);
    color_bottom += (local_cache[(read_index - 4u) + 16u] * 0.02850000001490116119384765625);
    uint write_index = (gl_LocalInvocationID.y * 2u) + (gl_LocalInvocationID.x * 16u);
    temp_cache[write_index] = color_top;
    temp_cache[write_index + 1u] = color_bottom;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (any(pos >= params.section.zw))
    {
        return;
    }
    uint index = (gl_LocalInvocationID.y + (gl_LocalInvocationID.x * 16u)) + 4u;
    float4 color = float4(0.0);
    color += (temp_cache[index] * 0.2023999989032745361328125);
    color += (temp_cache[index + 1u] * 0.17900000512599945068359375);
    color += (temp_cache[index + 2u] * 0.12399999797344207763671875);
    color += (temp_cache[index + 3u] * 0.067199997603893280029296875);
    color += (temp_cache[index - 1u] * 0.17900000512599945068359375);
    color += (temp_cache[index - 2u] * 0.12399999797344207763671875);
    color += (temp_cache[index - 3u] * 0.067199997603893280029296875);
    color += (temp_cache[index + 4u] * 0.02850000001490116119384765625);
    color += (temp_cache[index - 4u] * 0.02850000001490116119384765625);
    if ((params.flags & 16u) != 0u)
    {
        color /= float4(1.0 - dot(color.xyz, float3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625) / float3(fast::max(params.glow_luminance_cap, 6.0))));
    }
    color *= params.glow_strength;
    if ((params.flags & 16u) != 0u)
    {
        color /= float4(spvDescriptorSet1.source_auto_exposure.read(uint2(int2(0)), 0).x / params.glow_auto_exposure_scale);
        color *= params.glow_exposure;
        float luminance = fast::max(color.x, fast::max(color.y, color.z));
        float feedback = fast::max(smoothstep(params.glow_hdr_threshold, params.glow_hdr_threshold + params.glow_hdr_scale, luminance), params.glow_bloom);
        color = fast::min(color * feedback, float4(params.glow_luminance_cap));
    }
    spvDescriptorSet3.dest_buffer.write(color, uint2((pos + params.target)));
}

