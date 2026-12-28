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
float4 m_filter_preview_colors(thread const float4& m_input_color, thread const float4& m_factors)
{
    float4 m_output_color = m_input_color * float4(m_factors.xyz, m_input_color.w);
    m_output_color.w = mix(1.0, m_output_color.w, m_factors.w);
    float m_csum = ((m_factors.x + m_factors.y) + m_factors.z) + m_factors.w;
    float m_single = fast::clamp(2.0 - m_csum, 0.0, 1.0);
    for (int m_i = 0; m_i < 4; m_i++)
    {
        float m_c = m_input_color[m_i];
        m_output_color = mix(m_output_color, float4(m_c, m_c, m_c, 1.0), float4(m_factors[m_i] * m_single));
    }
    return m_output_color;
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
    bool _577 = (light_count + (*spvDescriptorSet0.canvas_data).directional_light_count) > 0u;
    bool _581;
    if (_577)
    {
        _581 = sc_use_lighting();
    }
    else
    {
        _581 = _577;
    }
    bool using_light = _581;
    bool normal_used = false;
    bool _598;
    if (!normal_used)
    {
        bool _597;
        if (using_light)
        {
            _597 = (params.batch_flags & 512u) != 0u;
        }
        else
        {
            _597 = using_light;
        }
        _598 = _597;
    }
    else
    {
        _598 = normal_used;
    }
    float3 normal;
    if (_598)
    {
        float2 _614 = (spvDescriptorSet3.normal_texture.sample(spvDescriptorSet3.texture_sampler, uv).xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
        normal.x = _614.x;
        normal.y = _614.y;
        normal.z = sqrt(fast::max(0.0, 1.0 - dot(normal.xy, normal.xy)));
        normal_used = true;
    }
    else
    {
        normal = float3(0.0, 0.0, 1.0);
    }
    bool specular_shininess_used = false;
    bool _646;
    if (!specular_shininess_used)
    {
        bool _637 = using_light && normal_used;
        bool _645;
        if (_637)
        {
            _645 = (params.batch_flags & 1024u) != 0u;
        }
        else
        {
            _645 = _637;
        }
        _646 = _645;
    }
    else
    {
        _646 = specular_shininess_used;
    }
    float4 specular_shininess;
    if (_646)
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
    float4 param = spvDescriptorSet3.color_texture.sample(spvDescriptorSet3.texture_sampler, uv, level(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[params.instance_uniforms_ofs + 1u])[0u]));
    float4 param_1 = (*spvDescriptorSet0.global_shader_uniforms).data[params.instance_uniforms_ofs + 0u];
    color = m_filter_preview_colors(param, param_1);
    if (normal_used)
    {
        float3 _715 = normal;
        float2 _717 = float2x2(float2(fast::normalize(params.world_x)), float2(fast::normalize(params.world_y))) * _715.xy;
        normal.x = _717.x;
        normal.y = _717.y;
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
                float3 param_2 = light_vec;
                float3 param_3 = normal;
                float3 param_4 = base_color.xyz;
                float3 param_5 = light_color.xyz;
                float4 param_6 = specular_shininess;
                bool param_7 = specular_shininess_used;
                float3 _792 = light_normal_compute(param_2, param_3, param_4, param_5, param_6, param_7);
                light_color.x = _792.x;
                light_color.y = _792.y;
                light_color.z = _792.z;
            }
            else
            {
                float4 _802 = light_color;
                float3 _804 = _802.xyz * base_color.xyz;
                light_color.x = _804.x;
                light_color.y = _804.y;
                light_color.z = _804.z;
            }
            if (((*spvDescriptorSet0.light_array).data[light_base].flags & 1048576u) != 0u)
            {
                float2 shadow_pos = (float4(shadow_vertex, 0.0, 1.0) * float4x4(float4((*spvDescriptorSet0.light_array).data[light_base].shadow_matrix[0]), float4((*spvDescriptorSet0.light_array).data[light_base].shadow_matrix[1]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0))).xy;
                float4 shadow_uv = float4(shadow_pos.x, (*spvDescriptorSet0.light_array).data[light_base].shadow_y_ofs, shadow_pos.y * (*spvDescriptorSet0.light_array).data[light_base].shadow_zfar_inv, 1.0);
                uint param_8 = light_base;
                float4 param_9 = light_color;
                float4 param_10 = shadow_uv;
                light_color = light_shadow_compute(param_8, param_9, param_10, (*spvDescriptorSet0.canvas_data), spvDescriptorSet0.shadow_atlas_texture, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet0.light_array));
            }
            uint param_11 = light_base;
            float4 param_12 = light_color;
            float3 param_13 = color.xyz;
            light_blend_compute(param_11, param_12, param_13, (*spvDescriptorSet0.light_array));
            color.x = param_13.x;
            color.y = param_13.y;
            color.z = param_13.z;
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
            bool _967 = any(tex_uv < float2(0.0));
            bool _975;
            if (!_967)
            {
                _975 = any(tex_uv >= float2(1.0));
            }
            else
            {
                _975 = _967;
            }
            if (_975)
            {
                continue;
            }
            float4 light_color_1 = spvDescriptorSet0.atlas_texture.sample(spvDescriptorSet3.texture_sampler, tex_uv_atlas, level(0.0));
            float4 light_base_color = (*spvDescriptorSet0.light_array).data[light_base_1].color;
            float4 _995 = light_color_1;
            float3 _997 = _995.xyz * (light_base_color.xyz * light_base_color.w);
            light_color_1.x = _997.x;
            light_color_1.y = _997.y;
            light_color_1.z = _997.z;
            if (normal_used)
            {
                float3 light_pos = float3((*spvDescriptorSet0.light_array).data[light_base_1].position, (*spvDescriptorSet0.light_array).data[light_base_1].height);
                float3 pos = light_vertex;
                float3 light_vec_1 = fast::normalize(light_pos - pos);
                float3 param_14 = light_vec_1;
                float3 param_15 = normal;
                float3 param_16 = base_color.xyz;
                float3 param_17 = light_color_1.xyz;
                float4 param_18 = specular_shininess;
                bool param_19 = specular_shininess_used;
                float3 _1038 = light_normal_compute(param_14, param_15, param_16, param_17, param_18, param_19);
                light_color_1.x = _1038.x;
                light_color_1.y = _1038.y;
                light_color_1.z = _1038.z;
            }
            else
            {
                float4 _1048 = light_color_1;
                float3 _1050 = _1048.xyz * base_color.xyz;
                light_color_1.x = _1050.x;
                light_color_1.y = _1050.y;
                light_color_1.z = _1050.z;
            }
            bool _1061 = ((*spvDescriptorSet0.light_array).data[light_base_1].flags & 1048576u) != 0u;
            bool _1072;
            if (_1061)
            {
                _1072 = (params.flags & uint(8192 << int(i_1))) != 0u;
            }
            else
            {
                _1072 = _1061;
            }
            if (_1072)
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
                uint param_20 = light_base_1;
                float4 param_21 = light_color_1;
                float4 param_22 = shadow_uv_1;
                light_color_1 = light_shadow_compute(param_20, param_21, param_22, (*spvDescriptorSet0.canvas_data), spvDescriptorSet0.shadow_atlas_texture, spvDescriptorSet0.shadow_sampler, (*spvDescriptorSet0.light_array));
            }
            uint param_23 = light_base_1;
            float4 param_24 = light_color_1;
            float3 param_25 = color.xyz;
            light_blend_compute(param_23, param_24, param_25, (*spvDescriptorSet0.light_array));
            color.x = param_25.x;
            color.y = param_25.y;
            color.z = param_25.z;
        }
    }
    out.frag_color = color;
    return out;
}

