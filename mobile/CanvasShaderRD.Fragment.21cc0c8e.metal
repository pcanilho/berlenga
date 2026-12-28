#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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
};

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
        float param = msdf_sample.x;
        float param_1 = msdf_sample.y;
        float param_2 = msdf_sample.z;
        float d = msdf_median(param, param_1, param_2);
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
                float _252 = color.w;
                float3 _253 = lcd_sample.xyz * _252;
                color.x = _253.x;
                color.y = _253.y;
                color.z = _253.z;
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
    bool _288 = (light_count + (*spvDescriptorSet0.canvas_data).directional_light_count) > 0u;
    bool _292;
    if (_288)
    {
        _292 = sc_use_lighting();
    }
    else
    {
        _292 = _288;
    }
    bool using_light = _292;
    bool normal_used = false;
    bool _309;
    if (!normal_used)
    {
        bool _308;
        if (using_light)
        {
            _308 = (params.batch_flags & 512u) != 0u;
        }
        else
        {
            _308 = using_light;
        }
        _309 = _308;
    }
    else
    {
        _309 = normal_used;
    }
    float3 normal;
    if (_309)
    {
        float2 _326 = (spvDescriptorSet3.normal_texture.sample(spvDescriptorSet3.texture_sampler, uv).xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
        normal.x = _326.x;
        normal.y = _326.y;
        if ((in.varying_B.x & 32u) != 0u)
        {
            float3 _338 = normal;
            normal.x = _338.yx.x;
            normal.y = _338.yx.y;
        }
        float3 _347 = normal;
        float2 _349 = _347.xy * sign(src_rect.zw);
        normal.x = _349.x;
        normal.y = _349.y;
        normal.z = sqrt(fast::max(0.0, 1.0 - dot(normal.xy, normal.xy)));
        normal_used = true;
    }
    else
    {
        normal = float3(0.0, 0.0, 1.0);
    }
    bool specular_shininess_used = false;
    bool _382;
    if (!specular_shininess_used)
    {
        bool _373 = using_light && normal_used;
        bool _381;
        if (_373)
        {
            _381 = (params.batch_flags & 1024u) != 0u;
        }
        else
        {
            _381 = _373;
        }
        _382 = _381;
    }
    else
    {
        _382 = specular_shininess_used;
    }
    float4 specular_shininess;
    if (_382)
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
        float _430 = m_c.w;
        float4 _431 = m_c;
        float3 _434 = _431.xyz / float3(_430);
        m_c.x = _434.x;
        m_c.y = _434.y;
        m_c.z = _434.z;
    }
    color *= m_c;
    if (normal_used)
    {
        float3 _462 = normal;
        float2 _464 = float2x2(float2(fast::normalize(in.varying_A.xy)), float2(fast::normalize(in.varying_A.zw))) * _462.xy;
        normal.x = _464.x;
        normal.y = _464.y;
        normal = fast::normalize(((*spvDescriptorSet0.canvas_data).canvas_normal_transform * float4(normal, 0.0)).xyz);
    }
    float4 base_color = color;
    out.frag_color = color;
    return out;
}

