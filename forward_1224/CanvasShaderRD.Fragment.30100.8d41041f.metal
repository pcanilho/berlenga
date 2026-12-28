#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of the GLSL mod() function, which is slightly different than Metal fmod()
template<typename Tx, typename Ty>
inline Tx mod(Tx x, Ty y)
{
    return x - y * floor(x / y);
}

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;

struct Params
{
    uint sc_packed_0;
    uint specular_shininess;
    uint batch_flags;
    uint pad0;
    float2 msdf;
    float2 color_texture_pixel_size;
};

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
    float4 varying_A [[user(locn2), flat]];
    uint4 varying_B [[user(locn3)]];
    float4 varying_D [[user(locn5), flat]];
    float4 varying_E [[user(locn6), flat]];
    float4 varying_F [[user(locn7), flat]];
    float2 pixel_size_interp [[user(locn8)]];
};

static inline __attribute__((always_inline))
float map_ninepatch_axis(thread const float& pixel, thread const float& draw_size, thread const float& tex_pixel_size, thread const float& margin_begin, thread const float& margin_end, thread const int& np_repeat, thread int& draw_center, thread uint4& varying_B)
{
    float tex_size = 1.0 / tex_pixel_size;
    if (pixel < margin_begin)
    {
        return pixel * tex_pixel_size;
    }
    else
    {
        if (pixel >= (draw_size - margin_end))
        {
            return (tex_size - (draw_size - pixel)) * tex_pixel_size;
        }
        else
        {
            draw_center -= (1 - int(extract_bits(varying_B.x, uint(8), uint(1))));
            if (np_repeat == 0)
            {
                float ratio = (pixel - margin_begin) / ((draw_size - margin_begin) - margin_end);
                return (margin_begin + (ratio * ((tex_size - margin_begin) - margin_end))) * tex_pixel_size;
            }
            else
            {
                if (np_repeat == 1)
                {
                    float ofs = mod(pixel - margin_begin, (tex_size - margin_begin) - margin_end);
                    return (margin_begin + ofs) * tex_pixel_size;
                }
                else
                {
                    if (np_repeat == 2)
                    {
                        float src_area = (draw_size - margin_begin) - margin_end;
                        float dst_area = (tex_size - margin_begin) - margin_end;
                        float scale = fast::max(1.0, floor((src_area / fast::max(dst_area, 1.0000000116860974230803549289703e-07)) + 0.5));
                        float ratio_1 = (pixel - margin_begin) / src_area;
                        ratio_1 = mod(ratio_1 * scale, 1.0);
                        return (margin_begin + (ratio_1 * dst_area)) * tex_pixel_size;
                    }
                    else
                    {
                        return 0.0;
                    }
                }
            }
        }
    }
}

static inline __attribute__((always_inline))
uint sc_packed_0()
{
    return pso_sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_use_msdf()
{
    return ((sc_packed_0() >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float msdf_median(thread const float& r, thread const float& g, thread const float& b)
{
    return fast::max(fast::min(r, g), fast::min(fast::max(r, g), b));
}

static inline __attribute__((always_inline))
bool sc_use_lcd()
{
    return ((sc_packed_0() >> uint(2)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_lighting()
{
    return ((sc_packed_0() >> uint(0)) & 1u) != 0u;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float4 color = in.color_interp;
    float2 uv = in.uv_vertex_interp.xy;
    float2 vertex0 = in.uv_vertex_interp.zw;
    float4 src_rect = float4(float2(as_type<half2>(in.varying_B.z)), float2(as_type<half2>(in.varying_B.w)));
    float4 region_rect = src_rect;
    int draw_center = 2;
    float param = in.pixel_size_interp.x;
    float param_1 = abs(in.varying_E.x);
    float param_2 = in.varying_E.z;
    float param_3 = in.varying_D.x;
    float param_4 = in.varying_D.z;
    int param_5 = int(extract_bits(in.varying_B.x, uint(9), uint(2)));
    int param_6 = draw_center;
    float _275 = map_ninepatch_axis(param, param_1, param_2, param_3, param_4, param_5, param_6, in.varying_B);
    draw_center = param_6;
    float param_7 = in.pixel_size_interp.y;
    float param_8 = abs(in.varying_E.y);
    float param_9 = in.varying_E.w;
    float param_10 = in.varying_D.y;
    float param_11 = in.varying_D.w;
    int param_12 = int(extract_bits(in.varying_B.x, uint(11), uint(2)));
    int param_13 = draw_center;
    float _301 = map_ninepatch_axis(param_7, param_8, param_9, param_10, param_11, param_12, param_13, in.varying_B);
    draw_center = param_13;
    uv = float2(_275, _301);
    if (draw_center == 0)
    {
        color.w = 0.0;
    }
    float4 ninepatch_src_rect = in.varying_F;
    uv = (uv * ninepatch_src_rect.zw) + ninepatch_src_rect.xy;
    if ((in.varying_B.x & 16u) != 0u)
    {
        float2 half_texpixel = params.color_texture_pixel_size * 0.5;
        uv = fast::clamp(uv, src_rect.xy + half_texpixel, (src_rect.xy + abs(src_rect.zw)) - half_texpixel);
    }
    if (sc_use_msdf())
    {
        float px_range = params.msdf.x;
        float outline_thickness = params.msdf.y;
        float4 msdf_sample = spvDescriptorSet3.color_texture.sample(spvDescriptorSet3.texture_sampler, uv);
        float2 msdf_size = float2(int2(spvDescriptorSet3.color_texture.get_width(), spvDescriptorSet3.color_texture.get_height()));
        float2 dest_size = float2(1.0) / fwidth(uv);
        float px_size = fast::max(0.5 * dot(float2(px_range) / msdf_size, dest_size), 1.0);
        float param_14 = msdf_sample.x;
        float param_15 = msdf_sample.y;
        float param_16 = msdf_sample.z;
        float d = msdf_median(param_14, param_15, param_16);
        if (outline_thickness > 0.0)
        {
            float cr = fast::clamp(outline_thickness, 0.0, (px_range / 2.0) - 1.0) / px_range;
            d = fast::min(d, msdf_sample.w);
            float a = fast::clamp(((d - 0.5) + cr) * px_size, 0.0, 1.0);
            color.w = a * color.w;
        }
        else
        {
            float a_1 = fast::clamp(((d - 0.5) * px_size) + 0.5, 0.0, 1.0);
            color.w = a_1 * color.w;
        }
    }
    else
    {
        if (sc_use_lcd())
        {
            float4 lcd_sample = spvDescriptorSet3.color_texture.sample(spvDescriptorSet3.texture_sampler, uv);
            if (lcd_sample.w == 1.0)
            {
                float _468 = color.w;
                float3 _469 = lcd_sample.xyz * _468;
                color.x = _469.x;
                color.y = _469.y;
                color.z = _469.z;
            }
            else
            {
                color = float4(0.0);
            }
        }
        else
        {
            color *= spvDescriptorSet3.color_texture.sample(spvDescriptorSet3.texture_sampler, uv);
        }
    }
    uint light_count = in.varying_B.x & 15u;
    bool _504 = (light_count + (*spvDescriptorSet0.canvas_data).directional_light_count) > 0u;
    bool _508;
    if (_504)
    {
        _508 = sc_use_lighting();
    }
    else
    {
        _508 = _504;
    }
    bool using_light = _508;
    bool normal_used = false;
    bool _525;
    if (!normal_used)
    {
        bool _524;
        if (using_light)
        {
            _524 = (params.batch_flags & 512u) != 0u;
        }
        else
        {
            _524 = using_light;
        }
        _525 = _524;
    }
    else
    {
        _525 = normal_used;
    }
    float3 normal;
    if (_525)
    {
        float2 _542 = (spvDescriptorSet3.normal_texture.sample(spvDescriptorSet3.texture_sampler, uv).xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
        normal.x = _542.x;
        normal.y = _542.y;
        if ((in.varying_B.x & 32u) != 0u)
        {
            float3 _554 = normal;
            normal.x = _554.yx.x;
            normal.y = _554.yx.y;
        }
        float3 _563 = normal;
        float2 _565 = _563.xy * sign(src_rect.zw);
        normal.x = _565.x;
        normal.y = _565.y;
        normal.z = sqrt(fast::max(0.0, 1.0 - dot(normal.xy, normal.xy)));
        normal_used = true;
    }
    else
    {
        normal = float3(0.0, 0.0, 1.0);
    }
    bool specular_shininess_used = false;
    bool _598;
    if (!specular_shininess_used)
    {
        bool _589 = using_light && normal_used;
        bool _597;
        if (_589)
        {
            _597 = (params.batch_flags & 1024u) != 0u;
        }
        else
        {
            _597 = _589;
        }
        _598 = _597;
    }
    else
    {
        _598 = specular_shininess_used;
    }
    float4 specular_shininess;
    if (_598)
    {
        specular_shininess = spvDescriptorSet3.specular_texture.sample(spvDescriptorSet3.texture_sampler, uv);
        specular_shininess *= unpack_unorm4x8_to_float(params.specular_shininess);
        specular_shininess_used = true;
    }
    else
    {
        specular_shininess = float4(1.0);
    }
    float2 screen_uv = gl_FragCoord.xy * (*spvDescriptorSet0.canvas_data).screen_pixel_size;
    float3 light_vertex = float3(vertex0, 0.0);
    float2 shadow_vertex = vertex0;
    float normal_map_depth = 1.0;
    float4 m_c = spvDescriptorSet0.color_buffer.sample(spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, screen_uv, level(0.0));
    if (m_c.w > 9.9999997473787516355514526367188e-05)
    {
        float _646 = m_c.w;
        float4 _647 = m_c;
        float3 _650 = _647.xyz / float3(_646);
        m_c.x = _650.x;
        m_c.y = _650.y;
        m_c.z = _650.z;
    }
    color *= m_c;
    if (normal_used)
    {
        float3 _678 = normal;
        float2 _680 = float2x2(float2(fast::normalize(in.varying_A.xy)), float2(fast::normalize(in.varying_A.zw))) * _678.xy;
        normal.x = _680.x;
        normal.y = _680.y;
        normal = fast::normalize(((*spvDescriptorSet0.canvas_data).canvas_normal_transform * float4(normal, 0.0)).xyz);
    }
    float4 base_color = color;
    out.frag_color = color;
    return out;
}

