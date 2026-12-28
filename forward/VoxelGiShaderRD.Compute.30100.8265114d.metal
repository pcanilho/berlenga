#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_int3 limits;
    uint light_count;
    packed_int3 x_dir;
    float z_base;
    packed_int3 y_dir;
    float z_sign;
    packed_int3 z_dir;
    float pos_multiplier;
    int2 rect_pos;
    int2 rect_size;
    int2 prev_rect_ofs;
    int2 prev_rect_size;
    uint flip_x;
    uint flip_y;
    float dynamic_range;
    uint on_mipmap;
    float propagation;
    float cell_size;
    float pad[2];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_light [[id(0)]];
    texture2d<float> source_depth [[id(1)]];
    texture2d<float, access::write> light [[id(2)]];
    texture2d<float, access::write> depth [[id(3)]];
    texture3d<float> texture_sdf [[id(4)]];
    sampler texture_sampler [[id(5)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos_xy = int2(gl_GlobalInvocationID.xy);
    if (any(pos_xy >= params.rect_size))
    {
        return;
    }
    int2 uv_xy = pos_xy;
    if (params.flip_x != 0u)
    {
        uv_xy.x = (params.rect_size.x - pos_xy.x) - 1;
    }
    if (params.flip_y != 0u)
    {
        uv_xy.y = (params.rect_size.y - pos_xy.y) - 1;
    }
    float4 accum = float4(0.0);
    float accum_z = 0.0;
    float count = 0.0;
    for (int i = 0; i < 4; i++)
    {
        int2 ofs = ((pos_xy * int2(2)) + int2(i & 1, i >> 1)) - params.prev_rect_ofs;
        bool _107 = any(ofs < int2(0));
        bool _117;
        if (!_107)
        {
            _117 = any(ofs >= params.prev_rect_size);
        }
        else
        {
            _117 = _107;
        }
        if (_117)
        {
            continue;
        }
        if (params.flip_x != 0u)
        {
            ofs.x = (params.prev_rect_size.x - ofs.x) - 1;
        }
        if (params.flip_y != 0u)
        {
            ofs.y = (params.prev_rect_size.y - ofs.y) - 1;
        }
        float4 light = spvDescriptorSet0.source_light.read(uint2(ofs));
        if (light.w == 0.0)
        {
            continue;
        }
        accum += light;
        float z = spvDescriptorSet0.source_depth.read(uint2(ofs)).x;
        accum_z += (z * 0.5);
        count += 1.0;
    }
    if (params.on_mipmap != 0u)
    {
        float4 _194 = accum;
        float3 _197 = _194.xyz / float3(mix(8.0, count, params.propagation));
        accum.x = _197.x;
        accum.y = _197.y;
        accum.z = _197.z;
        accum.w /= 8.0;
    }
    else
    {
        accum /= float4(4.0);
    }
    if (count == 0.0)
    {
        accum_z = 0.0;
    }
    else
    {
        accum_z /= count;
    }
    spvDescriptorSet0.light.write(accum, uint2(uv_xy));
    spvDescriptorSet0.depth.write(float4(accum_z), uint2(uv_xy));
}

