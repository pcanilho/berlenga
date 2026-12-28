#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct CanvasData
{
    float4x4 canvas_transform;
    float4x4 screen_transform;
    float4x4 canvas_normal_transform;
    float4 canvas_modulation;
    float2 screen_pixel_size;
    float time;
    uint use_pixel_snap;
    float4 sdf_to_tex;
    float2 screen_to_sdf;
    float2 sdf_to_screen;
    uint directional_light_count;
    float tex_to_sdf;
    float shadow_pixel_size;
    uint flags;
};

struct Params
{
    uint sc_packed_0;
    uint specular_shininess;
    uint batch_flags;
    uint pad0;
    float2 msdf;
    float2 color_texture_pixel_size;
    float2 world_x;
    float2 world_y;
    float2 world_ofs;
    uint flags;
    uint instance_uniforms_ofs;
    float4 modulation;
    uint4 lights;
};

struct Transforms
{
    float4 data[1];
};

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;

struct Light
{
    float2x4 texture_matrix;
    float2x4 shadow_matrix;
    float4 color;
    uint shadow_color;
    uint flags;
    float shadow_pixel_size;
    float height;
    float2 position;
    float shadow_zfar_inv;
    float shadow_y_ofs;
    float4 atlas_rect;
};

struct LightData
{
    Light data[1];
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    constant CanvasData* canvas_data [[id(0)]];
    const device LightData* __restrict light_array [[id(1)]];
    texture2d<float> atlas_texture [[id(2)]];
    texture2d<float> shadow_atlas_texture [[id(3)]];
    sampler shadow_sampler [[id(4)]];
    texture2d<float> color_buffer [[id(5)]];
    texture2d<float> sdf_texture [[id(6)]];
    const device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(7)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(8)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(9)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(10)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(11)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(12)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(13)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(14)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(15)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(16)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(17)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(18)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(19)]];
};

struct spvDescriptorSetBuffer2
{
    const device Transforms* __restrict transforms [[id(0)]];
};

struct spvDescriptorSetBuffer3
{
    texture2d<float> color_texture [[id(0)]];
    texture2d<float> normal_texture [[id(1)]];
    texture2d<float> specular_texture [[id(2)]];
    sampler texture_sampler [[id(3)]];
};

struct main0_out
{
    float4 uv_vertex_interp [[user(locn0)]];
    float4 color_interp [[user(locn1)]];
    float4 gl_Position [[position]];
    float gl_PointSize [[point_size]];
};

struct main0_in
{
    float2 vertex_attrib [[attribute(0)]];
    float4 color_attrib [[attribute(3)]];
    float2 uv_attrib [[attribute(4)]];
    uint4 bone_attrib [[attribute(10)]];
    float4 weight_attrib [[attribute(11)]];
};

static inline __attribute__((always_inline))
float3 srgb_to_linear(thread const float3& color)
{
    return select(powr((color + float3(0.054999999701976776123046875)) * 0.94786727428436279296875, float3(2.400000095367431640625)), color * 0.077399380505084991455078125, color < float3(0.040449999272823333740234375));
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    float4 instance_custom = float4(0.0);
    float2 vertex0 = in.vertex_attrib;
    float4 color = in.color_attrib;
    if (((*spvDescriptorSet0.canvas_data).flags & 1u) != 0u)
    {
        float3 param = color.xyz;
        float3 _68 = srgb_to_linear(param);
        color.x = _68.x;
        color.y = _68.y;
        color.z = _68.z;
    }
    color *= params.modulation;
    float2 uv = in.uv_attrib;
    uint4 bones = in.bone_attrib;
    float4 bone_weights = in.weight_attrib;
    float4x4 model_matrix = float4x4(float4(float4(params.world_x, 0.0, 0.0)), float4(float4(params.world_y, 0.0, 0.0)), float4(0.0, 0.0, 1.0, 0.0), float4(float4(params.world_ofs, 0.0, 1.0)));
    uint instancing = params.batch_flags & 127u;
    if (instancing > 1u)
    {
        uint stride = 4u;
        uint trail_size = instancing;
        uint offset = (trail_size * stride) * uint(int(gl_InstanceIndex));
        uint boffset = offset + (in.bone_attrib.x * stride);
        float2 new_vertex = (float4(vertex0, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet2.transforms).data[boffset + 0u]), float4((*spvDescriptorSet2.transforms).data[boffset + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy * in.weight_attrib.x;
        float4 pcolor = (*spvDescriptorSet2.transforms).data[boffset + 2u] * in.weight_attrib.x;
        if (in.weight_attrib.y > 0.001000000047497451305389404296875)
        {
            uint boffset_1 = offset + (in.bone_attrib.y * stride);
            new_vertex += ((float4(vertex0, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet2.transforms).data[boffset_1 + 0u]), float4((*spvDescriptorSet2.transforms).data[boffset_1 + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy * in.weight_attrib.y);
            pcolor += ((*spvDescriptorSet2.transforms).data[boffset_1 + 2u] * in.weight_attrib.y);
        }
        if (in.weight_attrib.z > 0.001000000047497451305389404296875)
        {
            uint boffset_2 = offset + (in.bone_attrib.z * stride);
            new_vertex += ((float4(vertex0, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet2.transforms).data[boffset_2 + 0u]), float4((*spvDescriptorSet2.transforms).data[boffset_2 + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy * in.weight_attrib.z);
            pcolor += ((*spvDescriptorSet2.transforms).data[boffset_2 + 2u] * in.weight_attrib.z);
        }
        if (in.weight_attrib.w > 0.001000000047497451305389404296875)
        {
            uint boffset_3 = offset + (in.bone_attrib.w * stride);
            new_vertex += ((float4(vertex0, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet2.transforms).data[boffset_3 + 0u]), float4((*spvDescriptorSet2.transforms).data[boffset_3 + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy * in.weight_attrib.w);
            pcolor += ((*spvDescriptorSet2.transforms).data[boffset_3 + 2u] * in.weight_attrib.w);
        }
        instance_custom = (*spvDescriptorSet2.transforms).data[offset + 3u];
        vertex0 = new_vertex;
        color *= pcolor;
    }
    else
    {
        if (instancing == 1u)
        {
            uint stride_1 = (2u + extract_bits(params.batch_flags, uint(7), uint(1))) + extract_bits(params.batch_flags, uint(8), uint(1));
            uint offset_1 = stride_1 * uint(int(gl_InstanceIndex));
            float4x4 matrix = float4x4(float4((*spvDescriptorSet2.transforms).data[offset_1 + 0u]), float4((*spvDescriptorSet2.transforms).data[offset_1 + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
            offset_1 += 2u;
            if ((params.batch_flags & 128u) != 0u)
            {
                color *= (*spvDescriptorSet2.transforms).data[offset_1];
                offset_1++;
            }
            if ((params.batch_flags & 256u) != 0u)
            {
                instance_custom = (*spvDescriptorSet2.transforms).data[offset_1];
            }
            matrix = transpose(matrix);
            model_matrix = model_matrix * matrix;
        }
    }
    float point_size = 1.0;
    vertex0 = (model_matrix * float4(vertex0, 0.0, 1.0)).xy;
    out.color_interp = color;
    vertex0 = ((*spvDescriptorSet0.canvas_data).canvas_transform * float4(vertex0, 0.0, 1.0)).xy;
    if ((*spvDescriptorSet0.canvas_data).use_pixel_snap != 0u)
    {
        vertex0 = floor(vertex0 + float2(0.5));
        uv += float2(9.9999997473787516355514526367188e-06);
    }
    out.uv_vertex_interp = float4(uv, vertex0);
    out.gl_Position = (*spvDescriptorSet0.canvas_data).screen_transform * float4(vertex0, 0.0, 1.0);
    out.gl_PointSize = point_size;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

