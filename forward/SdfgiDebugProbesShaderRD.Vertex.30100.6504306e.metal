#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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

struct main0_out
{
    float3 normal_interp [[user(locn0)]];
    uint probe_index [[user(locn1)]];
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

vertex main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint gl_InstanceIndex [[instance_id]], uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    out.probe_index = uint(int(gl_InstanceIndex));
    uint param = uint(int(gl_VertexIndex));
    out.normal_interp = get_sphere_vertex(param, params);
    float3 vertex0 = out.normal_interp * 0.20000000298023223876953125;
    float probe_cell_size = (float3(params.grid_size) / float3(float(params.probe_axis_size - 1))).x / (*spvDescriptorSet0.cascades).data[params.cascade].to_cell;
    int3 probe_cell;
    probe_cell.x = int(out.probe_index % uint(params.probe_axis_size));
    probe_cell.y = int(out.probe_index / uint(params.probe_axis_size * params.probe_axis_size));
    probe_cell.z = int((out.probe_index / uint(params.probe_axis_size)) % uint(params.probe_axis_size));
    vertex0 += ((float3((*spvDescriptorSet0.cascades).data[params.cascade].offset) + (float3(probe_cell) * probe_cell_size)) / float3(1.0, params.y_mult, 1.0));
    out.gl_Position = (*spvDescriptorSet0.scene_data).projection[0] * float4(vertex0, 1.0);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

