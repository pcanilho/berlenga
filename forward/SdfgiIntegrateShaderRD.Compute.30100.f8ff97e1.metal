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
    packed_float3 grid_size;
    uint max_cascades;
    uint probe_axis_size;
    uint cascade;
    uint history_index;
    uint history_size;
    uint ray_count;
    float ray_bias;
    int2 image_size;
    packed_int3 world_offset;
    uint sky_flags;
    packed_int3 scroll;
    float sky_energy;
    packed_float3 sky_color_or_orientation;
    float y_mult;
    float2 sky_irradiance_border_size;
    uint store_ambient_texture;
    uint pad;
};

struct CascadeData
{
    packed_float3 offset;
    float to_cell;
    packed_int3 probe_world_offset;
    uint pad;
    float4 pad2;
};

struct Cascades
{
    CascadeData data[8];
};

struct SH
{
    spvUnsafeArray<float, 48> c;
};

struct spvDescriptorSetBuffer0
{
    array<texture3d<float>, 8> sdf_cascades [[id(0)]];
    array<texture3d<float>, 8> light_cascades [[id(8)]];
    array<texture3d<float>, 8> aniso0_cascades [[id(16)]];
    array<texture3d<float>, 8> aniso1_cascades [[id(24)]];
    sampler linear_sampler [[id(32)]];
    constant Cascades* cascades [[id(33)]];
    texture2d_array<uint> lightprobe_texture_data [[id(34)]];
    texture2d_array<int, access::write> lightprobe_history_texture [[id(35)]];
    texture2d<int, access::write> lightprobe_average_texture [[id(36)]];
    texture2d_array<int> lightprobe_history_scroll_texture [[id(37)]];
    texture2d<int> lightprobe_average_scroll_texture [[id(38)]];
    texture2d<int> lightprobe_average_parent_texture [[id(39)]];
    texture2d_array<float, access::write> lightprobe_ambient_texture [[id(40)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> sky_irradiance [[id(0)]];
    sampler linear_sampler_mipmaps [[id(1)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<SH, 64> sh_accum;
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.image_size))
    {
        return;
    }
    uint probe_index = gl_LocalInvocationID.x + (gl_LocalInvocationID.y * 8u);
    for (uint j = 0u; j < params.history_size; j++)
    {
        for (int i = 0; i < 16; i++)
        {
            int3 spos = int3(pos.x, (pos.y * 16) + i, int(j));
            int4 value = spvDescriptorSet0.lightprobe_history_scroll_texture.read(uint2(spos.xy), uint(spos.z));
            spvDescriptorSet0.lightprobe_history_texture.write(value, uint2(spos.xy), uint(spos.z));
        }
    }
    for (int i_1 = 0; i_1 < 16; i_1++)
    {
        int2 spos_1 = int2(pos.x, (pos.y * 16) + i_1);
        int4 average = spvDescriptorSet0.lightprobe_average_scroll_texture.read(uint2(spos_1));
        spvDescriptorSet0.lightprobe_average_texture.write(average, uint2(spos_1));
    }
}

