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
    float4 region_rect = float4(0.0, 0.0, float2(1.0) / params.color_texture_pixel_size);
    color *= spvDescriptorSet3.color_texture.sample(spvDescriptorSet3.texture_sampler, uv);
    uint light_count = in.varying_B.x & 15u;
    bool _94 = (light_count + (*spvDescriptorSet0.canvas_data).directional_light_count) > 0u;
    bool _98;
    if (_94)
    {
        _98 = sc_use_lighting();
    }
    else
    {
        _98 = _94;
    }
    bool using_light = _98;
    bool normal_used = false;
    bool _116;
    if (!normal_used)
    {
        bool _115;
        if (using_light)
        {
            _115 = (params.batch_flags & 512u) != 0u;
        }
        else
        {
            _115 = using_light;
        }
        _116 = _115;
    }
    else
    {
        _116 = normal_used;
    }
    float3 normal;
    if (_116)
    {
        float2 _135 = (spvDescriptorSet3.normal_texture.sample(spvDescriptorSet3.texture_sampler, uv).xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
        normal.x = _135.x;
        normal.y = _135.y;
        normal.z = sqrt(fast::max(0.0, 1.0 - dot(normal.xy, normal.xy)));
        normal_used = true;
    }
    else
    {
        normal = float3(0.0, 0.0, 1.0);
    }
    bool specular_shininess_used = false;
    bool _170;
    if (!specular_shininess_used)
    {
        bool _161 = using_light && normal_used;
        bool _169;
        if (_161)
        {
            _169 = (params.batch_flags & 1024u) != 0u;
        }
        else
        {
            _169 = _161;
        }
        _170 = _169;
    }
    else
    {
        _170 = specular_shininess_used;
    }
    float4 specular_shininess;
    if (_170)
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
        float _221 = m_c.w;
        float4 _222 = m_c;
        float3 _225 = _222.xyz / float3(_221);
        m_c.x = _225.x;
        m_c.y = _225.y;
        m_c.z = _225.z;
    }
    color *= m_c;
    if (normal_used)
    {
        float3 _253 = normal;
        float2 _255 = float2x2(float2(fast::normalize(in.varying_A.xy)), float2(fast::normalize(in.varying_A.zw))) * _253.xy;
        normal.x = _255.x;
        normal.y = _255.y;
        normal = fast::normalize(((*spvDescriptorSet0.canvas_data).canvas_normal_transform * float4(normal, 0.0)).xyz);
    }
    float4 base_color = color;
    out.frag_color = color;
    return out;
}

