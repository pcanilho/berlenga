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

kernel void main0(device CellDataBuffer& cell_data [[buffer(0)]], device CellChildrenBuffer& cell_children [[buffer(1)]], device Outputs& outputs [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint cell_index = gl_GlobalInvocationID.x;
    if (cell_index >= params.cell_count)
    {
        return;
    }
    cell_index += params.cell_offset;
    uint3 posu = uint3(cell_data.data[cell_index].position & 2047u, (cell_data.data[cell_index].position >> uint(11)) & 1023u, cell_data.data[cell_index].position >> uint(21));
    float4 albedo = unpack_unorm4x8_to_float(cell_data.data[cell_index].albedo);
    float3 light_accum = float3(0.0);
    float count = 0.0;
    for (uint i = 0u; i < 8u; i++)
    {
        uint child_index = cell_children.data[cell_index].children[i];
        if (child_index == 4294967295u)
        {
            continue;
        }
        light_accum += outputs.data[child_index].xyz;
        count += 1.0;
    }
    float divisor = mix(8.0, count, params.propagation);
    outputs.data[cell_index] = float4(light_accum / float3(divisor), 0.0);
}

