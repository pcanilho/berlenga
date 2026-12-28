#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_int3 limits;
    uint stack_size;
    float emission_scale;
    float propagation;
    float dynamic_range;
    uint light_count;
    uint cell_offset;
    uint cell_count;
    float aniso_strength;
    float cell_size;
};

struct CellData
{
    uint position;
    uint albedo;
    uint emission;
    uint normal;
};

struct CellDataBuffer
{
    CellData data[1];
};

struct Outputs
{
    float4 data[1];
};

struct CellChildren
{
    uint children[8];
};

struct CellChildrenBuffer
{
    CellChildren data[1];
};

struct spvDescriptorSetBuffer0
{
    const device CellChildrenBuffer* cell_children [[id(0)]];
    const device CellDataBuffer* cell_data [[id(1)]];
    const device Outputs* outputs [[id(2)]];
    texture3d<float, access::write> color_tex [[id(3)]];
    texture3d<float> texture_sdf [[id(4)]];
    sampler texture_sampler [[id(5)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint cell_index = gl_GlobalInvocationID.x;
    if (cell_index >= params.cell_count)
    {
        return;
    }
    cell_index += params.cell_offset;
    uint3 posu = uint3((*spvDescriptorSet0.cell_data).data[cell_index].position & 2047u, ((*spvDescriptorSet0.cell_data).data[cell_index].position >> uint(11)) & 1023u, (*spvDescriptorSet0.cell_data).data[cell_index].position >> uint(21));
    float4 albedo = unpack_unorm4x8_to_float((*spvDescriptorSet0.cell_data).data[cell_index].albedo);
    spvDescriptorSet0.color_tex.write(float4((*spvDescriptorSet0.outputs).data[cell_index].xyz / float3(params.dynamic_range), albedo.w), uint3(int3(posu)));
}

