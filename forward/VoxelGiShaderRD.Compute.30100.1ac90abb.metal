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
    device CellChildrenBuffer* cell_children [[id(0)]];
    device CellDataBuffer* cell_data [[id(1)]];
    device Outputs* outputs [[id(2)]];
    texture3d<float> color_texture [[id(3)]];
    texture3d<float> texture_sdf [[id(4)]];
    sampler texture_sampler [[id(5)]];
};

constant spvUnsafeArray<float3, 6> _168 = spvUnsafeArray<float3, 6>({ float3(0.0, 0.0, 1.0), float3(0.86602497100830078125, 0.0, 0.5), float3(0.2676169872283935546875, 0.823638975620269775390625, 0.5), float3(-0.7006289958953857421875, 0.509037017822265625, 0.5), float3(-0.7006289958953857421875, -0.509037017822265625, 0.5), float3(0.2676169872283935546875, -0.823638975620269775390625, 0.5) });
constant spvUnsafeArray<float, 6> _174 = spvUnsafeArray<float, 6>({ 0.25, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625 });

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
    float3 pos = float3(posu) + float3(0.5);
    int3 ipos = int3(posu);
    float4 normal = unpack_snorm4x8_to_float((*spvDescriptorSet0.cell_data).data[cell_index].normal);
    float3 accum = (*spvDescriptorSet0.outputs).data[cell_index].xyz;
    if (length(normal.xyz) > 0.20000000298023223876953125)
    {
        float3 v0 = (abs(normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
        float3 tangent = fast::normalize(cross(v0, normal.xyz));
        float3 bitangent = fast::normalize(cross(tangent, normal.xyz));
        float3x3 normal_mat = float3x3(float3(tangent), float3(bitangent), float3(normal.xyz));
        float tan_half_angle = 0.57700002193450927734375;
        for (int i = 0; i < 6; i++)
        {
            float3 direction = normal_mat * _168[i];
            float4 color = float4(0.0);
            float dist = 1.5;
            float max_distance = length(float3(int3(params.limits)));
            float3 cell_size = float3(1.0) / float3(int3(params.limits));
            for (;;)
            {
                bool _215 = dist < max_distance;
                bool _223;
                if (_215)
                {
                    _223 = color.w < 0.949999988079071044921875;
                }
                else
                {
                    _223 = _215;
                }
                if (_223)
                {
                    float diameter = fast::max(1.0, (2.0 * tan_half_angle) * dist);
                    float3 uvw_pos = (pos + (direction * dist)) * cell_size;
                    float half_diameter = diameter * 0.5;
                    float log2_diameter = log2(diameter);
                    float4 scolor = spvDescriptorSet0.color_texture.sample(spvDescriptorSet0.texture_sampler, uvw_pos, level(log2_diameter));
                    float a = 1.0 - color.w;
                    color += (scolor * a);
                    dist += half_diameter;
                    continue;
                }
                else
                {
                    break;
                }
            }
            color *= ((float4(albedo.xyz, 1.0) * _174[i]) * params.dynamic_range);
            accum += color.xyz;
        }
    }
    (*spvDescriptorSet0.outputs).data[cell_index] = float4(accum, 0.0);
}

