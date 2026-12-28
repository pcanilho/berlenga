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

struct spvDescriptorSetBuffer3
{
    texture2d<float, access::write> dest_buffer [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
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
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint read_index = (gl_LocalInvocationID.x + (gl_LocalInvocationID.y * 32u)) + 4u;
    float4 color_top = float4(0.0);
    color_top += (local_cache[read_index] * 0.2146070003509521484375);
    color_top += (local_cache[read_index + 1u] * 0.189879000186920166015625);
    color_top += (local_cache[read_index + 2u] * 0.13151399791240692138671875);
    color_top += (local_cache[read_index + 3u] * 0.071303002536296844482421875);
    color_top += (local_cache[read_index - 1u] * 0.189879000186920166015625);
    color_top += (local_cache[read_index - 2u] * 0.13151399791240692138671875);
    color_top += (local_cache[read_index - 3u] * 0.071303002536296844482421875);
    float4 color_bottom = float4(0.0);
    color_bottom += (local_cache[read_index + 16u] * 0.2146070003509521484375);
    color_bottom += (local_cache[(read_index + 1u) + 16u] * 0.189879000186920166015625);
    color_bottom += (local_cache[(read_index + 2u) + 16u] * 0.13151399791240692138671875);
    color_bottom += (local_cache[(read_index + 3u) + 16u] * 0.071303002536296844482421875);
    color_bottom += (local_cache[(read_index - 1u) + 16u] * 0.189879000186920166015625);
    color_bottom += (local_cache[(read_index - 2u) + 16u] * 0.13151399791240692138671875);
    color_bottom += (local_cache[(read_index - 3u) + 16u] * 0.071303002536296844482421875);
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
    color += (temp_cache[index] * 0.2146070003509521484375);
    color += (temp_cache[index + 1u] * 0.189879000186920166015625);
    color += (temp_cache[index + 2u] * 0.13151399791240692138671875);
    color += (temp_cache[index + 3u] * 0.071303002536296844482421875);
    color += (temp_cache[index - 1u] * 0.189879000186920166015625);
    color += (temp_cache[index - 2u] * 0.13151399791240692138671875);
    color += (temp_cache[index - 3u] * 0.071303002536296844482421875);
    spvDescriptorSet3.dest_buffer.write(color, uint2((pos + params.target)));
}

