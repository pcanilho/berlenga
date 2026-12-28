#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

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
    texture3d<float> texture_sdf [[id(2)]];
    sampler texture_sampler [[id(3)]];
    texture3d<float, access::read_write> color_texture [[id(4)]];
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
    if (accum.w < 0.001000000047497451305389404296875)
    {
        return;
    }
    int3 pos = ((int3(params.x_dir) * int3(params.rect_pos.x + pos_xy.x)) + (int3(params.y_dir) * int3(params.rect_pos.y + pos_xy.y))) + (abs(int3(params.z_dir)) * int3(int(accum_z)));
    float z_frac = fract(accum_z);
    float _301;
    float4 result;
    for (int i_1 = 0; i_1 < 2; i_1++)
    {
        int3 pos3d = pos + (abs(int3(params.z_dir)) * int3(i_1));
        bool _284 = any(pos3d < int3(0));
        bool _293;
        if (!_284)
        {
            _293 = any(pos3d >= int3(params.limits));
        }
        else
        {
            _293 = _284;
        }
        if (_293)
        {
            continue;
        }
        if (i_1 == 0)
        {
            _301 = 1.0 - z_frac;
        }
        else
        {
            _301 = z_frac;
        }
        float4 color_blit = accum * _301;
        spvImageFence(spvDescriptorSet0.color_texture);
        float4 color = spvDescriptorSet0.color_texture.read(uint3(pos3d));
        float4 _320 = color;
        float3 _322 = _320.xyz * params.dynamic_range;
        color.x = _322.x;
        color.y = _322.y;
        color.z = _322.z;
        float sa = 1.0 - color_blit.w;
        result.w = (color.w * sa) + color_blit.w;
        if (result.w == 0.0)
        {
            result = float4(0.0);
        }
        else
        {
            float _362 = result.w;
            float3 _364 = (((color.xyz * color.w) * sa) + (color_blit.xyz * color_blit.w)) / float3(_362);
            result.x = _364.x;
            result.y = _364.y;
            result.z = _364.z;
            color = result;
        }
        float4 _374 = color;
        float3 _377 = _374.xyz / float3(params.dynamic_range);
        color.x = _377.x;
        color.y = _377.y;
        color.z = _377.z;
        spvDescriptorSet0.color_texture.write(color, uint3(pos3d));
    }
}

