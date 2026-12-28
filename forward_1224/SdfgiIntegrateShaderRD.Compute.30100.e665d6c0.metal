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

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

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
    texture2d_array<int> lightprobe_history_texture [[id(35)]];
    texture2d<int> lightprobe_average_texture [[id(36)]];
    texture2d_array<int, access::write> lightprobe_history_scroll_texture [[id(37)]];
    texture2d<int, access::write> lightprobe_average_scroll_texture [[id(38)]];
    texture2d<int> lightprobe_average_parent_texture [[id(39)]];
    texture2d_array<float, access::write> lightprobe_ambient_texture [[id(40)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> sky_irradiance [[id(0)]];
    sampler linear_sampler_mipmaps [[id(1)]];
};

constant spvUnsafeArray<float4, 16> _284 = spvUnsafeArray<float4, 16>({ float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0) });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<SH, 64> sh_accum;
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.image_size))
    {
        return;
    }
    uint probe_index = gl_LocalInvocationID.x + (gl_LocalInvocationID.y * 8u);
    int3 probe_cell;
    probe_cell.x = spvSMod(pos.x, int(params.probe_axis_size));
    probe_cell.y = pos.y;
    probe_cell.z = pos.x / int(params.probe_axis_size);
    int3 read_probe = probe_cell - int3(params.scroll);
    bool _85 = all(read_probe >= int3(0));
    bool _95;
    if (_85)
    {
        _95 = all(read_probe < int3(int(params.probe_axis_size)));
    }
    else
    {
        _95 = _85;
    }
    if (_95)
    {
        int2 tex_pos = read_probe.xy;
        tex_pos.x += (read_probe.z * int(params.probe_axis_size));
        for (uint j = 0u; j < params.history_size; j++)
        {
            for (int i = 0; i < 16; i++)
            {
                int3 src_pos = int3(tex_pos.x, (tex_pos.y * 16) + i, int(j));
                int3 dst_pos = int3(pos.x, (pos.y * 16) + i, int(j));
                int4 value = spvDescriptorSet0.lightprobe_history_texture.read(uint2(src_pos.xy), uint(src_pos.z));
                spvDescriptorSet0.lightprobe_history_scroll_texture.write(value, uint2(dst_pos.xy), uint(dst_pos.z));
            }
        }
        for (int i_1 = 0; i_1 < 16; i_1++)
        {
            int2 src_pos_1 = int2(tex_pos.x, (tex_pos.y * 16) + i_1);
            int2 dst_pos_1 = int2(pos.x, (pos.y * 16) + i_1);
            int4 value_1 = spvDescriptorSet0.lightprobe_average_texture.read(uint2(src_pos_1));
            spvDescriptorSet0.lightprobe_average_scroll_texture.write(value_1, uint2(dst_pos_1));
        }
    }
    else
    {
        if (params.cascade < (params.max_cascades - 1u))
        {
            float cell_to_probe = params.grid_size[0u] / float(params.probe_axis_size - 1u);
            float probe_cell_size = cell_to_probe / (*spvDescriptorSet0.cascades).data[params.cascade].to_cell;
            float3 probe_pos = float3((*spvDescriptorSet0.cascades).data[params.cascade].offset) + (float3(probe_cell) * probe_cell_size);
            float probe_cell_size_next = cell_to_probe / (*spvDescriptorSet0.cascades).data[params.cascade + 1u].to_cell;
            probe_pos -= float3((*spvDescriptorSet0.cascades).data[params.cascade + 1u].offset);
            probe_pos /= float3(probe_cell_size_next);
            int3 probe_posi = int3(probe_pos);
            spvUnsafeArray<float4, 16> average_light = spvUnsafeArray<float4, 16>({ float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0), float4(0.0) });
            float total_weight = 0.0;
            for (int i_2 = 0; i_2 < 8; i_2++)
            {
                int3 offset = probe_posi + ((int3(i_2) >> int3(0, 1, 2)) & int3(1));
                float3 trilinear = float3(1.0) - abs(probe_pos - float3(offset));
                float weight = (trilinear.x * trilinear.y) * trilinear.z;
                int2 tex_pos_1 = offset.xy;
                tex_pos_1.x += (offset.z * int(params.probe_axis_size));
                for (int j_1 = 0; j_1 < 16; j_1++)
                {
                    int2 src_pos_2 = int2(tex_pos_1.x, (tex_pos_1.y * 16) + j_1);
                    int4 average = spvDescriptorSet0.lightprobe_average_parent_texture.read(uint2(src_pos_2));
                    float4 value_2 = (float4(average) / float4(float(params.history_size))) / float4(1024.0);
                    average_light[j_1] += (value_2 * weight);
                }
                total_weight += weight;
            }
            if (total_weight > 0.0)
            {
                total_weight = 1.0 / total_weight;
            }
            for (int i_3 = 0; i_3 < 16; i_3++)
            {
                int4 ivalue = clamp(int4((average_light[i_3] * total_weight) * 1024.0), int4(-32768), int4(32767));
                int3 dst_pos_2 = int3(pos.x, (pos.y * 16) + i_3, 0);
                for (uint j_2 = 0u; j_2 < params.history_size; j_2++)
                {
                    dst_pos_2.z = int(j_2);
                    spvDescriptorSet0.lightprobe_history_scroll_texture.write(ivalue, uint2(dst_pos_2.xy), uint(dst_pos_2.z));
                }
                ivalue *= int4(int(params.history_size));
                spvDescriptorSet0.lightprobe_average_scroll_texture.write(ivalue, uint2(dst_pos_2.xy));
            }
        }
        else
        {
            for (uint j_3 = 0u; j_3 < params.history_size; j_3++)
            {
                int2 tex_pos_2 = probe_cell.xy;
                tex_pos_2.x += (probe_cell.z * int(params.probe_axis_size));
                for (int i_4 = 0; i_4 < 16; i_4++)
                {
                    int3 src_pos_3 = int3(tex_pos_2.x, (tex_pos_2.y * 16) + i_4, int(j_3));
                    int3 dst_pos_3 = int3(pos.x, (pos.y * 16) + i_4, int(j_3));
                    int4 value_3 = spvDescriptorSet0.lightprobe_history_texture.read(uint2(dst_pos_3.xy), uint(dst_pos_3.z));
                    spvDescriptorSet0.lightprobe_history_scroll_texture.write(value_3, uint2(dst_pos_3.xy), uint(dst_pos_3.z));
                }
            }
            for (int i_5 = 0; i_5 < 16; i_5++)
            {
                int2 spos = int2(pos.x, (pos.y * 16) + i_5);
                int4 average_1 = spvDescriptorSet0.lightprobe_average_texture.read(uint2(spos));
                spvDescriptorSet0.lightprobe_average_scroll_texture.write(average_1, uint2(spos));
            }
        }
    }
}

