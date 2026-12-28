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

struct CellChildren
{
    uint children[8];
};

struct CellChildrenBuffer
{
    CellChildren data[1];
};

struct Outputs
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    device CellChildrenBuffer* cell_children [[id(0)]];
    device CellDataBuffer* cell_data [[id(1)]];
    device Outputs* outputs [[id(2)]];
    texture3d<float> texture_sdf [[id(3)]];
    sampler texture_sampler [[id(4)]];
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
    float3 light_accum = float3(0.0);
    float count = 0.0;
    for (uint i = 0u; i < 8u; i++)
    {
        uint child_index = (*spvDescriptorSet0.cell_children).data[cell_index].children[i];
        if (child_index == 4294967295u)
        {
            continue;
        }
        light_accum += (*spvDescriptorSet0.outputs).data[child_index].xyz;
        count += 1.0;
    }
    float divisor = mix(8.0, count, params.propagation);
    (*spvDescriptorSet0.outputs).data[cell_index] = float4(light_accum / float3(divisor), 0.0);
}

