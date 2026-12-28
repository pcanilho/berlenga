#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;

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

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct Transforms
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
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float4 uv_vertex_interp [[user(locn0)]];
    float4 color_interp [[user(locn1)]];
};

static inline __attribute__((always_inline))
uint sc_packed_0()
{
    return pso_sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_use_lighting()
{
    return ((sc_packed_0() >> uint(0)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float3 light_normal_compute(thread const float3& light_vec, thread const float3& normal, thread const float3& base_color, thread const float3& light_color, thread const float4& specular_shininess, thread const bool& specular_shininess_used)
{
    float cNdotL = fast::max(0.0, dot(normal, light_vec));
    if (specular_shininess_used)
    {
        float3 view = float3(0.0, 0.0, 1.0);
        float3 half_vec = fast::normalize(view + light_vec);
        float cNdotV = fast::max(dot(normal, view), 0.0);
        float cNdotH = fast::max(dot(normal, half_vec), 0.0);
        float cVdotH = fast::max(dot(view, half_vec), 0.0);
        float cLdotH = fast::max(dot(light_vec, half_vec), 0.0);
        float shininess = exp2((15.0 * specular_shininess.w) + 1.0) * 0.25;
        float blinn = powr(cNdotH, shininess);
        blinn *= ((shininess + 8.0) * 0.0397887341678142547607421875);
        float s = blinn / fast::max((4.0 * cNdotV) * cNdotL, 0.75);
        return ((specular_shininess.xyz * light_color) * s) + ((light_color * base_color) * cNdotL);
    }
    else
    {
        return (light_color * base_color) * cNdotL;
    }
}

static inline __attribute__((always_inline))
float texture_shadow(thread const float4& p, constant CanvasData& canvas_data, texture2d<float> shadow_atlas_texture, sampler shadow_sampler)
{
    float2 unit_p = floor(p.xy / float2(canvas_data.shadow_pixel_size)) * canvas_data.shadow_pixel_size;
    float depth = p.z;
    float fx = fract(p.x / canvas_data.shadow_pixel_size);
    float2 tap = shadow_atlas_texture.gather(shadow_sampler, unit_p, int2(0), component::x).zw;
    return mix(step(tap.y, depth), step(tap.x, depth), fx);
}

static inline __attribute__((always_inline))
float4 light_shadow_compute(thread const uint& light_base, thread const float4& light_color, thread const float4& shadow_uv, constant CanvasData& canvas_data, texture2d<float> shadow_atlas_texture, sampler shadow_sampler, const device LightData& __restrict light_array)
{
    uint shadow_mode = light_array.data[light_base].flags & 12582912u;
    float shadow;
    if (shadow_mode == 0u)
    {
        float2 unit_p = floor(shadow_uv.xy / float2(canvas_data.shadow_pixel_size)) * canvas_data.shadow_pixel_size;
        float depth_sample = shadow_atlas_texture.sample(shadow_sampler, unit_p).x;
        shadow = step(depth_sample, shadow_uv.z);
    }
    else
    {
        if (shadow_mode == 4194304u)
        {
            float4 shadow_pixel_size = float4(light_array.data[light_base].shadow_pixel_size, 0.0, 0.0, 0.0);
            shadow = 0.0;
            float4 param = shadow_uv - (shadow_pixel_size * 2.0);
            shadow += texture_shadow(param, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_1 = shadow_uv - shadow_pixel_size;
            shadow += texture_shadow(param_1, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_2 = shadow_uv;
            shadow += texture_shadow(param_2, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_3 = shadow_uv + shadow_pixel_size;
            shadow += texture_shadow(param_3, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_4 = shadow_uv + (shadow_pixel_size * 2.0);
            shadow += texture_shadow(param_4, canvas_data, shadow_atlas_texture, shadow_sampler);
            shadow /= 5.0;
        }
        else
        {
            float4 shadow_pixel_size_1 = float4(light_array.data[light_base].shadow_pixel_size, 0.0, 0.0, 0.0);
            shadow = 0.0;
            float4 param_5 = shadow_uv - (shadow_pixel_size_1 * 6.0);
            shadow += texture_shadow(param_5, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_6 = shadow_uv - (shadow_pixel_size_1 * 5.0);
            shadow += texture_shadow(param_6, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_7 = shadow_uv - (shadow_pixel_size_1 * 4.0);
            shadow += texture_shadow(param_7, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_8 = shadow_uv - (shadow_pixel_size_1 * 3.0);
            shadow += texture_shadow(param_8, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_9 = shadow_uv - (shadow_pixel_size_1 * 2.0);
            shadow += texture_shadow(param_9, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_10 = shadow_uv - shadow_pixel_size_1;
            shadow += texture_shadow(param_10, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_11 = shadow_uv;
            shadow += texture_shadow(param_11, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_12 = shadow_uv + shadow_pixel_size_1;
            shadow += texture_shadow(param_12, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_13 = shadow_uv + (shadow_pixel_size_1 * 2.0);
            shadow += texture_shadow(param_13, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_14 = shadow_uv + (shadow_pixel_size_1 * 3.0);
            shadow += texture_shadow(param_14, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_15 = shadow_uv + (shadow_pixel_size_1 * 4.0);
            shadow += texture_shadow(param_15, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_16 = shadow_uv + (shadow_pixel_size_1 * 5.0);
            shadow += texture_shadow(param_16, canvas_data, shadow_atlas_texture, shadow_sampler);
            float4 param_17 = shadow_uv + (shadow_pixel_size_1 * 6.0);
            shadow += texture_shadow(param_17, canvas_data, shadow_atlas_texture, shadow_sampler);
            shadow /= 13.0;
        }
    }
    float4 shadow_color = unpack_unorm4x8_to_float(light_array.data[light_base].shadow_color);
    shadow_color.w *= light_color.w;
    return mix(light_color, shadow_color, float4(shadow));
}

static inline __attribute__((always_inline))
void light_blend_compute(thread const uint& light_base, thread const float4& light_color, thread float3& color, const device LightData& __restrict light_array)
{
    uint blend_mode = light_array.data[light_base].flags & 196608u;
    switch (blend_mode)
    {
        case 0u:
        {
            color += (light_color.xyz * light_color.w);
            break;
        }
        case 65536u:
        {
            color -= (light_color.xyz * light_color.w);
            break;
        }
        case 131072u:
        {
            color = mix(color, light_color.xyz, float3(light_color.w));
            break;
        }
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]])
{
    main0_out out = {};
    float4 color = in.color_interp;
    float2 uv = in.uv_vertex_interp.xy;
    float2 vertex0 = in.uv_vertex_interp.zw;
    float4 region_rect = float4(0.0, 0.0, float2(1.0) / params.color_texture_pixel_size);
    color *= spvDescriptorSet3.color_texture.sample(spvDescriptorSet3.texture_sampler, uv);
    uint light_count = params.flags & 15u;
    bool _510 = (light_count + (*spvDescriptorSet0.canvas_data).directional_light_count) > 0u;
    bool _514;
    if (_510)
    {
        _514 = sc_use_lighting();
    }
    else
    {
        _514 = _510;
    }
    bool using_light = _514;
    bool normal_used = false;
    bool _531;
    if (!normal_used)
    {
        bool _530;
        if (using_light)
        {
            _530 = (params.batch_flags & 512u) != 0u;
        }
        else
        {
            _530 = using_light;
        }
        _531 = _530;
    }
    else
    {
        _531 = normal_used;
    }
    float3 normal;
    if (_531)
    {
        float2 _547 = (spvDescriptorSet3.normal_texture.sample(spvDescriptorSet3.texture_sampler, uv).xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
        normal.x = _547.x;
        normal.y = _547.y;
        normal.z = sqrt(fast::max(0.0, 1.0 - dot(normal.xy, normal.xy)));
        normal_used = true;
    }
    else
    {
        normal = float3(0.0, 0.0, 1.0);
    }
    bool specular_shininess_used = false;
    bool _579;
    if (!specular_shininess_used)
    {
        bool _570 = using_light && normal_used;
        bool _578;
        if (_570)
        {
            _578 = (params.batch_flags & 1024u) != 0u;
        }
        else
        {
            _578 = _570;
        }
        _579 = _578;
    }
    else
    {
        _579 = specular_shininess_used;
    }
    float4 specular_shininess;
    if (_579)
    {
        specular_shininess = spvDescriptorSet3.specular_texture.sample(spvDescriptorSet3.texture_sampler, uv);
        specular_shininess *= unpack_unorm4x8_to_float(params.specular_shininess);
        specular_shininess_used = true;
    }
    else
    {
        specular_shininess = float4(1.0);
    }
    float2 screen_uv = float2(0.0);
    float3 light_vertex = float3(vertex0, 0.0);
    float2 shadow_vertex = vertex0;
    float normal_map_depth = 1.0;
    if (normal_used)
    {
        float3 _626 = normal;
        float2 _628 = float2x2(float2(fast::normalize(params.world_x)), float2(fast::normalize(params.world_y))) * _626.xy;
        normal.x = _628.x;
        normal.y = _628.y;
        normal = fast::normalize(((*spvDescriptorSet0.canvas_data).canvas_normal_transform * float4(normal, 0.0)).xyz);
    }
    float4 base_color = color;
    color *= (*spvDescriptorSet0.canvas_data).canvas_modulation;
    if (sc_use_lighting())
    {
        for (uint i = 0u; i < (*spvDescriptorSet0.canvas_data).directional_light_count; i++)
        {
            uint light_base = i;
            float2 direction = (*spvDescriptorSet0.light_array).data[light_base].position;
            float4 light_color = (*spvDescriptorSet0.light_array).data[light_base].color;
            if (normal_used)
            {
                float3 light_vec = fast::normalize(mix(float3(direction, 0.0), float3(0.0, 0.0, 1.0), float3((*spvDescriptorSet0.light_array).data[light_base].height)));
                float3 param = light_vec;
                float3 param_1 = normal;
                float3 param_2 = base_color.xyz;
                float3 param_3 = light_color.xyz;
                float4 param_4 = specular_shininess;
                bool param_5 = specular_shininess_used;
                float3 _704 = light_normal_compute(param, param_1, param_2, param_3, param_4, param_5);
                light_color.x = _704.x;
                light_color.y = _704.y;
                light_color.z = _704.z;
            }
            else
            {
                float4 _714 = light_color;
                float3 _716 = _714.xyz * base_color.xyz;
                light_color.x = _716.x;
                light_color.y = _716.y;
                light_color.z = _716.z;
            }
            if (((*spvDescriptorSet0.light_array).data[light_base].flags & 1048576u) != 0u)
            {
                float2 shadow_pos = (float4(shadow_vertex, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet0.light_array).data[light_base].shadow_matrix[0]), float4((*spvDescriptorSet0.light_array).data[light_base].shadow_matrix[1]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy;
                float4 shadow_uv = float4(shadow_pos.x, (*spvDescriptorSet0.light_array).data[light_base].shadow_y_ofs, shadow_pos.y * (*spvDescriptorSet0.light_array).data[light_base].shadow_zfar_inv, 1.0);
                uint param_6 = light_base;
                float4 param_7 = light_color;
                float4 param_8 = shadow_uv;
                light_color = light_shadow_compute(param_6, param_7, param_8, (*spvDescriptorSet0.canvas_data), spvDescriptorSet0.shadow_atlas_texture, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet0.light_array));
            }
            uint param_9 = light_base;
            float4 param_10 = light_color;
            float3 param_11 = color.xyz;
            light_blend_compute(param_9, param_10, param_11, (*spvDescriptorSet0.light_array));
            color.x = param_11.x;
            color.y = param_11.y;
            color.z = param_11.z;
        }
        float tex_ofs;
        float _distance;
        for (uint i_1 = 0u; i_1 < 16u; i_1++)
        {
            if (i_1 >= light_count)
            {
                break;
            }
            uint light_base_1 = extract_bits(params.lights[i_1 >> uint(2)], uint((int(i_1) & 3) * 8), uint(8));
            float2 tex_uv = (float4(vertex0, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet0.light_array).data[light_base_1].texture_matrix[0]), float4((*spvDescriptorSet0.light_array).data[light_base_1].texture_matrix[1]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy;
            float2 tex_uv_atlas = (tex_uv * (*spvDescriptorSet0.light_array).data[light_base_1].atlas_rect.zw) + (*spvDescriptorSet0.light_array).data[light_base_1].atlas_rect.xy;
            bool _879 = any(tex_uv < float2(0.0));
            bool _887;
            if (!_879)
            {
                _887 = any(tex_uv >= float2(1.0));
            }
            else
            {
                _887 = _879;
            }
            if (_887)
            {
                continue;
            }
            float4 light_color_1 = spvDescriptorSet0.atlas_texture.sample(spvDescriptorSet3.texture_sampler, tex_uv_atlas, level(0.0));
            float4 light_base_color = (*spvDescriptorSet0.light_array).data[light_base_1].color;
            float4 _907 = light_color_1;
            float3 _909 = _907.xyz * (light_base_color.xyz * light_base_color.w);
            light_color_1.x = _909.x;
            light_color_1.y = _909.y;
            light_color_1.z = _909.z;
            if (normal_used)
            {
                float3 light_pos = float3((*spvDescriptorSet0.light_array).data[light_base_1].position, (*spvDescriptorSet0.light_array).data[light_base_1].height);
                float3 pos = light_vertex;
                float3 light_vec_1 = fast::normalize(light_pos - pos);
                float3 param_12 = light_vec_1;
                float3 param_13 = normal;
                float3 param_14 = base_color.xyz;
                float3 param_15 = light_color_1.xyz;
                float4 param_16 = specular_shininess;
                bool param_17 = specular_shininess_used;
                float3 _950 = light_normal_compute(param_12, param_13, param_14, param_15, param_16, param_17);
                light_color_1.x = _950.x;
                light_color_1.y = _950.y;
                light_color_1.z = _950.z;
            }
            else
            {
                float4 _960 = light_color_1;
                float3 _962 = _960.xyz * base_color.xyz;
                light_color_1.x = _962.x;
                light_color_1.y = _962.y;
                light_color_1.z = _962.z;
            }
            bool _973 = ((*spvDescriptorSet0.light_array).data[light_base_1].flags & 1048576u) != 0u;
            bool _984;
            if (_973)
            {
                _984 = (params.flags & uint(8192 << int(i_1))) != 0u;
            }
            else
            {
                _984 = _973;
            }
            if (_984)
            {
                float2 shadow_pos_1 = (float4(shadow_vertex, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet0.light_array).data[light_base_1].shadow_matrix[0]), float4((*spvDescriptorSet0.light_array).data[light_base_1].shadow_matrix[1]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy;
                float2 pos_norm = fast::normalize(shadow_pos_1);
                float2 pos_abs = abs(pos_norm);
                float2 pos_box = pos_norm / float2(fast::max(pos_abs.x, pos_abs.y));
                float2 pos_rot = pos_norm * float2x2(float2(0.707106769084930419921875, -0.707106769084930419921875), float2(0.707106769084930419921875));
                if (pos_rot.y > 0.0)
                {
                    if (pos_rot.x > 0.0)
                    {
                        tex_ofs = (pos_box.y * 0.125) + 0.125;
                        _distance = shadow_pos_1.x;
                    }
                    else
                    {
                        tex_ofs = (pos_box.x * (-0.125)) + 0.375;
                        _distance = shadow_pos_1.y;
                    }
                }
                else
                {
                    if (pos_rot.x < 0.0)
                    {
                        tex_ofs = (pos_box.y * (-0.125)) + 0.625;
                        _distance = -shadow_pos_1.x;
                    }
                    else
                    {
                        tex_ofs = (pos_box.x * 0.125) + 0.875;
                        _distance = -shadow_pos_1.y;
                    }
                }
                _distance *= (*spvDescriptorSet0.light_array).data[light_base_1].shadow_zfar_inv;
                float4 shadow_uv_1 = float4(tex_ofs, (*spvDescriptorSet0.light_array).data[light_base_1].shadow_y_ofs, _distance, 1.0);
                uint param_18 = light_base_1;
                float4 param_19 = light_color_1;
                float4 param_20 = shadow_uv_1;
                light_color_1 = light_shadow_compute(param_18, param_19, param_20, (*spvDescriptorSet0.canvas_data), spvDescriptorSet0.shadow_atlas_texture, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet0.light_array));
            }
            uint param_21 = light_base_1;
            float4 param_22 = light_color_1;
            float3 param_23 = color.xyz;
            light_blend_compute(param_21, param_22, param_23, (*spvDescriptorSet0.light_array));
            color.x = param_23.x;
            color.y = param_23.y;
            color.z = param_23.z;
        }
    }
    out.frag_color = color;
    return out;
}

