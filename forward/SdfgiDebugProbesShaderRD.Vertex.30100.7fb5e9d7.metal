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
    uint band_power;
    uint sections_in_band;
    uint band_mask;
    float section_arc;
    packed_float3 grid_size;
    uint cascade;
    uint pad;
    float y_mult;
    uint probe_debug_index;
    int probe_axis_size;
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

struct SceneData
{
    float4x4 projection[2];
};

struct spvDescriptorSetBuffer0
{
    constant Cascades* cascades [[id(0)]];
    texture2d<float> _m1_pad [[id(1)]];
    sampler linear_sampler [[id(2)]];
    texture3d<float> occlusion_texture [[id(3)]];
    constant SceneData* scene_data [[id(4)]];
};

constant spvUnsafeArray<float4, 4> _315 = spvUnsafeArray<float4, 4>({ float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0) });

struct main0_out
{
    float visibility [[user(locn0)]];
    float4 gl_Position [[position]];
};

static inline __attribute__((always_inline))
float3 get_sphere_vertex(thread const uint& p_vertex_id, constant Params& params)
{
    float x_angle = float(p_vertex_id & 1u) + float(p_vertex_id >> params.band_power);
    float y_angle = float((p_vertex_id & params.band_mask) >> uint(1)) + float((p_vertex_id >> params.band_power) * params.sections_in_band);
    x_angle *= (params.section_arc * 0.5);
    y_angle *= (-params.section_arc);
    float3 point = float3(sin(x_angle) * sin(y_angle), cos(x_angle), sin(x_angle) * cos(y_angle));
    return point;
}

vertex main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint gl_VertexIndex [[vertex_id]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    int probe_index = int(params.probe_debug_index);
    uint param = uint(int(gl_VertexIndex));
    float3 vertex0 = get_sphere_vertex(param, params) * 0.00999999977648258209228515625;
    float probe_cell_size = (float3(params.grid_size) / float3(float(params.probe_axis_size - 1))).x / (*spvDescriptorSet0.cascades).data[params.cascade].to_cell;
    int3 probe_cell;
    probe_cell.x = spvSMod(probe_index, params.probe_axis_size);
    probe_cell.y = spvSMod(probe_index, params.probe_axis_size * params.probe_axis_size) / params.probe_axis_size;
    probe_cell.z = probe_index / (params.probe_axis_size * params.probe_axis_size);
    vertex0 += ((float3((*spvDescriptorSet0.cascades).data[params.cascade].offset) + (float3(probe_cell) * probe_cell_size)) / float3(1.0, params.y_mult, 1.0));
    int probe_voxels = int(params.grid_size[0u]) / (params.probe_axis_size - 1);
    int occluder_index = int(gl_InstanceIndex);
    int diameter = probe_voxels * 2;
    int3 occluder_pos;
    occluder_pos.x = spvSMod(occluder_index, diameter);
    occluder_pos.y = occluder_index / (diameter * diameter);
    occluder_pos.z = spvSMod(occluder_index / diameter, diameter);
    float cell_size = 1.0 / (*spvDescriptorSet0.cascades).data[params.cascade].to_cell;
    int3 occluder_offset = occluder_pos - int3(diameter / 2);
    vertex0 += (((float3(occluder_offset) + float3(0.5)) * cell_size) / float3(1.0, params.y_mult, 1.0));
    int3 global_cell = probe_cell + int3((*spvDescriptorSet0.cascades).data[params.cascade].probe_world_offset);
    uint occlusion_layer = 0u;
    if ((global_cell.x & 1) != 0)
    {
        occlusion_layer |= 1u;
    }
    if ((global_cell.y & 1) != 0)
    {
        occlusion_layer |= 2u;
    }
    if ((global_cell.z & 1) != 0)
    {
        occlusion_layer |= 4u;
    }
    int3 tex_pos = (probe_cell * int3(probe_voxels)) + occluder_offset;
    tex_pos.z += (int(params.cascade) * int3(float3(params.grid_size)).x);
    if (occlusion_layer >= 4u)
    {
        tex_pos.x += int(params.grid_size[0u]);
        occlusion_layer &= 3u;
    }
    out.visibility = dot(spvDescriptorSet0.occlusion_texture.read(uint3(tex_pos), 0), _315[occlusion_layer]);
    out.gl_Position = (*spvDescriptorSet0.scene_data).projection[0] * float4(vertex0, 1.0);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

