#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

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

// Returns the determinant of a 2x2 matrix.
static inline __attribute__((always_inline))
float spvDet2x2(float a1, float a2, float b1, float b2)
{
    return a1 * b2 - b1 * a2;
}

// Returns the inverse of a matrix, by using the algorithm of calculating the classical
// adjoint and dividing by the determinant. The contents of the matrix are changed.
static inline __attribute__((always_inline))
float3x3 spvInverse3x3(float3x3 m)
{
    float3x3 adj;	// The adjoint matrix (inverse after dividing by determinant)

    // Create the transpose of the cofactors, as the classical adjoint of the matrix.
    adj[0][0] =  spvDet2x2(m[1][1], m[1][2], m[2][1], m[2][2]);
    adj[0][1] = -spvDet2x2(m[0][1], m[0][2], m[2][1], m[2][2]);
    adj[0][2] =  spvDet2x2(m[0][1], m[0][2], m[1][1], m[1][2]);

    adj[1][0] = -spvDet2x2(m[1][0], m[1][2], m[2][0], m[2][2]);
    adj[1][1] =  spvDet2x2(m[0][0], m[0][2], m[2][0], m[2][2]);
    adj[1][2] = -spvDet2x2(m[0][0], m[0][2], m[1][0], m[1][2]);

    adj[2][0] =  spvDet2x2(m[1][0], m[1][1], m[2][0], m[2][1]);
    adj[2][1] = -spvDet2x2(m[0][0], m[0][1], m[2][0], m[2][1]);
    adj[2][2] =  spvDet2x2(m[0][0], m[0][1], m[1][0], m[1][1]);

    // Calculate the determinant as a combination of the cofactors of the first row.
    float det = (adj[0][0] * m[0][0]) + (adj[0][1] * m[1][0]) + (adj[0][2] * m[2][0]);

    // Divide the classical adjoint matrix by the determinant.
    // If determinant is zero, matrix is not invertable, so leave it unchanged.
    return (det != 0.0f) ? (adj * (1.0f / det)) : m;
}

struct DrawCall
{
    uint uv_offset;
    uint instance_index;
    uint multimesh_motion_vectors_current_offset;
    uint multimesh_motion_vectors_previous_offset;
    uint assembly;
    uint assembly_band_base;
    uint assembly_band_parts;
    uint sc_packed_0;
    uint sc_packed_1;
    float sc_packed_2;
    uint sc_packed_3;
    uint uc_packed_0;
};

struct SceneData
{
    float4x4 projection_matrix;
    float4x4 inv_projection_matrix;
    float3x4 inv_view_matrix;
    float3x4 view_matrix;
    float4x4 projection_matrix_view[2];
    float4x4 inv_projection_matrix_view[2];
    float4 eye_offset[2];
    float4x4 main_cam_inv_view_matrix;
    float2 viewport_size;
    float2 screen_pixel_size;
    float4 directional_penumbra_shadow_kernel[32];
    float4 directional_soft_shadow_kernel[32];
    float4 penumbra_shadow_kernel[32];
    float4 soft_shadow_kernel[32];
    float2 shadow_atlas_pixel_size;
    float2 directional_shadow_pixel_size;
    float radiance_pixel_size;
    float radiance_border_size;
    float2 reflection_atlas_border_size;
    uint directional_light_count;
    float dual_paraboloid_side;
    float z_far;
    float z_near;
    float roughness_limiter_amount;
    float roughness_limiter_limit;
    float opaque_prepass_threshold;
    uint flags;
    float3x3 radiance_inverse_xform;
    float4 ambient_light_color_energy;
    float ambient_color_sky_mix;
    float fog_density;
    float fog_height;
    float fog_height_density;
    float fog_depth_curve;
    float fog_depth_begin;
    float fog_depth_end;
    float fog_sun_scatter;
    packed_float3 fog_light_color;
    float fog_aerial_perspective;
    float time;
    float taa_frame_count;
    float2 taa_jitter;
    float emissive_exposure_normalization;
    float IBL_exposure_normalization;
    uint camera_visible_layers;
    float pass_alpha_multiplier;
    float fog_sky_affect;
    uint frame_number;
    float fog_height_falloff;
    float fog_height_start;
    float shadow_texel;
    float volumetric_fog_inv_length;
    float volumetric_fog_detail_spread;
    uint volumetric_fog_sampling;
    float buffer_uv_scale_x;
    float buffer_uv_scale_y;
    float ssao_light_affect;
    float ssao_ao_affect;
    float dice_spacing_per_metre;
    float dice_spacing;
    float dice_fade_scale;
    float dice_fade_bias;
    float dice_pixel_per_metre;
    float dice_pixel;
    float dice_off_view_scale;
    float thin_caster_push;
    float4 dice_view_sides;
    int2 dither_origin;
    int2 pad_dither;
};

struct SceneDataBlock
{
    SceneData data;
    SceneData prev_data;
};

struct CloudSkyDataBlock
{
    float4 rect;
    float4 info;
};

struct DirectionalLightData
{
    packed_float3 direction;
    float energy;
    packed_float3 color;
    float size;
    float specular;
    uint mask;
    float softshadow_angle;
    float soft_shadow_scale;
    uint blend_splits;
    float shadow_opacity;
    float fade_from;
    float fade_to;
    uint2 pad;
    uint bake_mode;
    float volumetric_fog_energy;
    float4 shadow_bias;
    float4 shadow_normal_bias;
    float4 shadow_transmittance_bias;
    float4 shadow_z_range;
    float4 shadow_soft_reach;
    float4 shadow_split_offsets;
    float4x4 shadow_matrix1;
    float4x4 shadow_matrix2;
    float4x4 shadow_matrix3;
    float4x4 shadow_matrix4;
    float2 uv_scale1;
    float2 uv_scale2;
    float2 uv_scale3;
    float2 uv_scale4;
    float4 projector_rect;
    float4 projector_u;
    float4 projector_v;
    float4 volume_shadow_u;
    float4 volume_shadow_v;
    float4 volume_shadow_w;
    float4 smoke_shadow_u;
    float4 smoke_shadow_v;
    float4 smoke_shadow_w;
    float4 smoke_shadow_params;
};

struct DirectionalLights
{
    DirectionalLightData data[8];
};

struct MaterialUniforms
{
    int m_texture_width;
    float4 m_hair_color;
    float3 m_fibre_absorption;
    packed_float3 m_fibre_absorption_pheo;
    float m_grey_ratio;
    float m_sun_bleach;
    float m_mass_d;
    float2 m_fibre_roughness;
    float m_root_width;
    float m_tip_width;
    float m_screen_width_scale;
    float m_lod_width_scale;
    int m_slot_points;
    int m_dom_maps;
    float4 m_dom_slot[16];
    packed_float3 m_dom_layers;
    int m_dom_cells;
    float m_dom_density;
    float m_snow_cover;
    int m_dom_snow_slot;
    float m_thick_px;
    int m_card_samples;
};

struct InstanceData
{
    float3x4 transform;
    float4 compressed_aabb_position_pad;
    packed_float3 compressed_aabb_size_pad;
    uint material_feedback_index;
    float4 uv_scale;
    uint flags;
    uint instance_uniforms_ofs;
    uint gi_offset;
    uint layer_mask;
    float3x4 prev_transform;
    float4 lightmap_uv_scale;
    uint2 reflection_probes;
    uint2 omni_lights;
    uint2 spot_lights;
    uint2 area_lights;
    uint2 decals;
    uint2 padding;
};

struct InstanceDataBuffer
{
    InstanceData data[1];
};

struct _3200
{
    float3 m_dom_world;
    float2 m_hair_clump;
    float m_hair_snow;
    float3 m_light_tangent;
};

struct LightData
{
    packed_float3 position;
    float inv_radius;
    packed_float3 direction;
    float size;
    packed_float3 color;
    float attenuation;
    packed_float3 area_width;
    float cone_attenuation;
    packed_float3 area_height;
    float cone_angle;
    float specular_amount;
    float shadow_opacity;
    float shadow_near_scale;
    float pad;
    float4 atlas_rect;
    float4x4 shadow_matrix;
    float shadow_bias;
    float shadow_normal_bias;
    float transmittance_bias;
    float soft_shadow_size;
    float soft_shadow_scale;
    uint mask;
    float volumetric_fog_energy;
    uint bake_mode;
    float4 projector_rect;
};

struct OmniLights
{
    LightData data[1];
};

struct SpotLights
{
    LightData data[1];
};

struct AreaLights
{
    LightData data[1];
};

struct ReflectionData
{
    packed_float3 box_extents;
    float index;
    packed_float3 box_offset;
    uint mask;
    packed_float3 ambient;
    float intensity;
    float blend_distance;
    uint exterior;
    uint box_project;
    uint ambient_mode;
    float exposure_normalization;
    float pad0;
    float pad1;
    float pad2;
    float4x4 local_matrix;
};

struct ReflectionProbeData
{
    ReflectionData data[1];
};

struct MaterialFeedbackBuffer
{
    uint data[1];
};

struct DecalData
{
    float4x4 xform;
    packed_float3 inv_extents;
    float albedo_mix;
    float4 albedo_rect;
    float4 normal_rect;
    float4 orm_rect;
    float4 emission_rect;
    float4 modulate;
    float emission_energy;
    uint mask;
    float upper_fade;
    float lower_fade;
    float3x4 normal_xform;
    packed_float3 normal;
    float normal_fade;
};

struct Decals
{
    DecalData data[1];
};

struct LightmapCapture
{
    float4 sh[9];
};

struct LightmapCaptures
{
    LightmapCapture data[1];
};

struct Lightmap
{
    float3x3 normal_xform;
    float2 light_texture_size;
    float exposure_normalization;
    uint flags;
};

struct Lightmaps
{
    Lightmap data[1];
};

constant bool sc_emulate_point_size_tmp [[function_constant(3)]];
constant bool sc_emulate_point_size = is_function_constant_defined(sc_emulate_point_size_tmp) ? sc_emulate_point_size_tmp : false;

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct PageFeedbackBuffer
{
    uint data[1];
};

struct SDFVoxelGICascadeData
{
    packed_float3 position;
    float to_probe;
    packed_int3 probe_world_offset;
    float to_cell;
    packed_float3 pad;
    float exposure_normalization;
};

struct SDFGI
{
    packed_float3 grid_size;
    uint max_cascades;
    uint use_occlusion;
    int probe_axis_size;
    float probe_to_uvw;
    float normal_bias;
    packed_float3 lightprobe_tex_pixel_size;
    float energy;
    packed_float3 lightprobe_uv_offset;
    float y_mult;
    packed_float3 occlusion_clamp;
    uint pad3;
    packed_float3 occlusion_renormalize;
    uint pad4;
    packed_float3 cascade_probe_size;
    uint pad5;
    SDFVoxelGICascadeData cascades[8];
};

struct Transforms
{
    float4 data[1];
};

struct InstanceStates
{
    float4 data[1];
};

struct AssemblyParts
{
    float4 data[1];
};

constant uint _767 = {};

struct spvDescriptorSetBuffer0
{
    sampler shadow_sampler [[id(0)]];
    device OmniLights* omni_lights [[id(1)]];
    device SpotLights* spot_lights [[id(2)]];
    device AreaLights* area_lights [[id(3)]];
    device ReflectionProbeData* reflections [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    device Lightmaps* lightmaps [[id(6)]];
    device LightmapCaptures* lightmap_captures [[id(7)]];
    texture2d<float> decal_atlas [[id(8)]];
    texture2d<float> decal_atlas_srgb [[id(9)]];
    device Decals* decals [[id(10)]];
    device GlobalShaderUniformData* global_shader_uniforms [[id(11)]];
    sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(12)]];
    texture2d<float> ltc_lut1 [[id(13)]];
    sampler ltc_lut1Smplr [[id(14)]];
    texture2d<float> ltc_lut2 [[id(15)]];
    sampler ltc_lut2Smplr [[id(16)]];
    texture2d<float> area_light_atlas [[id(17)]];
    constant SDFGI* sdfgi [[id(18)]];
    texture3d<float> volume_shadow_texture [[id(19)]];
    texture2d<float> smoke_shadow_a [[id(20)]];
    texture2d<float> smoke_shadow_b [[id(21)]];
    texture2d<float> cloud_sky_texture [[id(22)]];
    constant CloudSkyDataBlock* cloud_sky_data [[id(23)]];
};

struct spvDescriptorSetBuffer1
{
    constant SceneDataBlock* scene_data_block [[id(0)]];
    device InstanceDataBuffer* instances [[id(1)]];
    texture2d<float> radiance_octmap [[id(2)]];
    texture2d_array<float> reflection_atlas [[id(3)]];
    depth2d<float> shadow_atlas [[id(4)]];
    depth2d<float> directional_shadow_atlas [[id(5)]];
    array<texture2d_array<float>, 16> lightmap_textures [[id(6)]];
    texture2d<float> depth_buffer [[id(22)]];
    texture2d<float> color_buffer [[id(23)]];
    sampler decal_sampler [[id(24)]];
    sampler light_projector_sampler [[id(25)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(26)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(27)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(28)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(29)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(30)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(31)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(32)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(33)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(34)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(35)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(36)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(37)]];
    device MaterialFeedbackBuffer* material_feedback [[id(38)]];
    texture3d<float> volumetric_fog_texture [[id(39)]];
    texture2d_array<float> volumetric_fog_noise [[id(40)]];
    texture2d<float> ao_buffer [[id(41)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(42)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(43)]];
    constant void* _m44_pad [[id(44)]];
    device PageFeedbackBuffer* page_feedback_buffer [[id(45)]];
    texture2d<float> screen_space_shadow [[id(46)]];
};

struct spvDescriptorSetBuffer2
{
    device Transforms* transforms [[id(0)]];
    device InstanceStates* instance_states [[id(1)]];
    device AssemblyParts* assembly_parts [[id(2)]];
};

struct spvDescriptorSetBuffer3
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_hair_positions [[id(1)]];
    texture2d<float> m_hair_previous_positions [[id(2)]];
    texture2d<float> m_hair_deep_shadow [[id(3)]];
    texture2d<float> m_card_data [[id(4)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float2 uv_interp [[user(locn3)]];
    float2 uv2_interp [[user(locn4)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float4 m_dom_past [[user(locn15)]];
    float4 m_dom_trans [[user(locn16)]];
    float m_strand_across [[user(locn17)]];
    float m_strand_drawn_px [[user(locn18)]];
    float m_strand_half_px [[user(locn19)]];
    float m_strand_seed [[user(locn20), flat]];
    float3 m_strand_tangent [[user(locn21)]];
};

static inline __attribute__((always_inline))
uint sc_packed_0(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_multimesh(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(12)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float2 dither_pixel(thread const float2& p_frag_coord, thread const int2& p_origin)
{
    return float2((int2(p_frag_coord) + p_origin) & int2(16383));
}

static inline __attribute__((always_inline))
uint uc_cull_mode(constant DrawCall& draw_call)
{
    return (draw_call.uc_packed_0 >> uint(0)) & 3u;
}

static inline __attribute__((always_inline))
void m_fibre_look(thread const float& m_p_seed, thread const float& m_p_along, thread float3& m_r_sigma, thread float3& m_r_color, constant MaterialUniforms& material)
{
    m_r_sigma = material.m_fibre_absorption;
    m_r_color = material.m_hair_color.xyz;
    bool _1639 = material.m_grey_ratio <= 0.0;
    bool _1645;
    if (_1639)
    {
        _1645 = material.m_sun_bleach <= 0.0;
    }
    else
    {
        _1645 = _1639;
    }
    if (_1645)
    {
        return;
    }
    float m_bleach = material.m_sun_bleach * smoothstep(0.20000000298023223876953125, 1.0, m_p_along);
    float3 m_eu = material.m_fibre_absorption - float3(material.m_fibre_absorption_pheo);
    m_r_sigma = (m_eu * (1.0 - (0.800000011920928955078125 * m_bleach))) + (float3(material.m_fibre_absorption_pheo) * (1.0 - (0.300000011920928955078125 * m_bleach)));
    m_r_color = exp(sqrt(m_r_sigma) * (-material.m_mass_d));
    float3 m_grey_color = exp(float3(0.173205077648162841796875, 0.212132036685943603515625, 0.300000011920928955078125) * (-material.m_mass_d));
    if (m_p_seed < 0.0)
    {
        m_r_sigma = mix(m_r_sigma, float3(0.02999999932944774627685546875, 0.04500000178813934326171875, 0.0900000035762786865234375), float3(material.m_grey_ratio));
        m_r_color = mix(m_r_color, m_grey_color, float3(material.m_grey_ratio));
    }
    else
    {
        if (fract((m_p_seed * 113.1699981689453125) + 0.37000000476837158203125) < material.m_grey_ratio)
        {
            m_r_sigma = float3(0.02999999932944774627685546875, 0.04500000178813934326171875, 0.0900000035762786865234375);
            m_r_color = m_grey_color;
        }
    }
}

static inline __attribute__((always_inline))
bool sc_material_feedback(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(19)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_disable_fog(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(5)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_fog_aerial_perspective(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(7)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float2 oct_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _553;
    if (n.z >= 0.0)
    {
        _553 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _553 = oct_wrap(param);
    }
    n.x = _553.x;
    n.y = _553.y;
    float3 _568 = n;
    float2 _573 = (_568.xy * 0.5) + float2(0.5);
    n.x = _573.x;
    n.y = _573.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _585 = vec3_to_oct(param);
    float2 uv = _585;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
bool sc_use_fog_sun_scatter(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(8)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_packed_1(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_1;
}

static inline __attribute__((always_inline))
uint option_to_count(thread const uint& option, thread const uint& bound)
{
    switch (option)
    {
        case 0u:
        {
            return 0u;
        }
        case 1u:
        {
            return 1u;
        }
        case 2u:
        {
            return bound;
        }
    }
}

static inline __attribute__((always_inline))
uint sc_directional_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(20)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
bool sc_use_depth_fog(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(6)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_fog_height_density(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(9)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
half4 fog_process(thread const float3& vertex0, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
{
    float3 fog_color = float3(scene_data_block.data.fog_light_color);
    if (sc_use_fog_aerial_perspective(draw_call))
    {
        float3 sky_fog_color = float3(0.0);
        float3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex0;
        float mip_level = mix(0.14285714924335479736328125, 1.0, 1.0 - ((abs(vertex0.z) - scene_data_block.data.z_near) / (scene_data_block.data.z_far - scene_data_block.data.z_near)));
        float roughness_lod = mip_level * 7.0;
        float3 param = cube_view;
        float2 param_1 = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
        float2 cube_uv = vec3_to_oct_with_border(param, param_1);
        sky_fog_color = radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, cube_uv, level(roughness_lod)).xyz;
        fog_color = mix(fog_color, sky_fog_color * 1.0, float3(scene_data_block.data.fog_aerial_perspective));
    }
    if (sc_use_fog_sun_scatter(draw_call))
    {
        float4 sun_scatter = float4(0.0);
        float sun_total = 0.0;
        float3 view = fast::normalize(vertex0);
        uint param_2 = scene_data_block.data.directional_light_count;
        uint directional_lights_count = sc_directional_lights(param_2, draw_call);
        for (uint i = 0u; i < directional_lights_count; i++)
        {
            float3 light_color = float3(directional_lights.data[i].color) * directional_lights.data[i].energy;
            float light_amount = powr(fast::max(dot(view, float3(directional_lights.data[i].direction)), 0.0), 8.0);
            fog_color += ((light_color * light_amount) * scene_data_block.data.fog_sun_scatter);
        }
    }
    float fog_amount = 0.0;
    if (sc_use_depth_fog(draw_call))
    {
        float fog_z = smoothstep(scene_data_block.data.fog_depth_begin, scene_data_block.data.fog_depth_end, length(vertex0));
        float fog_quad_amount = powr(fog_z, scene_data_block.data.fog_depth_curve) * scene_data_block.data.fog_density;
        fog_amount = fog_quad_amount;
    }
    else
    {
        fog_amount = 1.0 - exp(fast::min(0.0, (-length(vertex0)) * scene_data_block.data.fog_density));
    }
    if (sc_use_fog_height_density(draw_call))
    {
        float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
        float y = (inv_view_matrix * float4(vertex0, 1.0)).y;
        if (scene_data_block.data.fog_height_falloff > 0.0)
        {
            float dist = length(vertex0);
            float cam_y = inv_view_matrix[3].y;
            float s = fast::min(scene_data_block.data.fog_height_start, dist);
            float _7594;
            if (dist > 0.0)
            {
                _7594 = s / dist;
            }
            else
            {
                _7594 = 0.0;
            }
            float y_s = mix(cam_y, y, _7594);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _7616;
            if (u < 0.001000000047497451305389404296875)
            {
                _7616 = 1.0 - (0.5 * u);
            }
            else
            {
                _7616 = (1.0 - exp(-u)) / u;
            }
            float g = _7616;
            float tau = ((fast::max(scene_data_block.data.fog_height_density, 0.0) * (dist - s)) * exp(fast::min((-k) * (fast::min(y_s, y) - scene_data_block.data.fog_height), 60.0))) * g;
            if (sc_use_depth_fog(draw_call))
            {
                fog_amount = fast::max(fog_amount, 1.0 - exp(-tau));
            }
            else
            {
                fog_amount = 1.0 - exp(-((dist * scene_data_block.data.fog_density) + tau));
            }
            return half4(half3(fog_color), half(fog_amount));
        }
        float y_dist = y - scene_data_block.data.fog_height;
        float vfog_amount = 1.0 - exp(fast::min(0.0, y_dist * scene_data_block.data.fog_height_density));
        fog_amount = fast::max(vfog_amount, fog_amount);
    }
    return half4(half3(fog_color), half(fog_amount));
}

static inline __attribute__((always_inline))
bool sc_use_volumetric_fog(constant DrawCall& draw_call)
{
    return ((sc_packed_1(draw_call) >> uint(31)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample_bicubic(texture3d<float> p_fog, sampler p_sampler, thread const float3& p_uvw)
{
    float2 size = float2(int3(p_fog.get_width(), p_fog.get_height(), p_fog.get_depth()).xy);
    float2 texel = (p_uvw.xy * size) - float2(0.5);
    float2 base = floor(texel);
    float2 f = texel - base;
    float2 f2 = f * f;
    float2 f3 = f2 * f;
    float2 w0 = (((float2(1.0) - (f * 3.0)) + (f2 * 3.0)) - f3) / float2(6.0);
    float2 w1 = ((float2(4.0) - (f2 * 6.0)) + (f3 * 3.0)) / float2(6.0);
    float2 w2 = (((float2(1.0) + (f * 3.0)) + (f2 * 3.0)) - (f3 * 3.0)) / float2(6.0);
    float2 w3 = f3 / float2(6.0);
    float2 g0 = w0 + w1;
    float2 g1 = w2 + w3;
    float2 uv0 = ((base - float2(0.5)) + (w1 / g0)) / size;
    float2 uv1 = ((base + float2(1.5)) + (w3 / g1)) / size;
    float4 s00 = p_fog.sample(p_sampler, float3(uv0.x, uv0.y, p_uvw.z), level(0.0));
    float4 s10 = p_fog.sample(p_sampler, float3(uv1.x, uv0.y, p_uvw.z), level(0.0));
    float4 s01 = p_fog.sample(p_sampler, float3(uv0.x, uv1.y, p_uvw.z), level(0.0));
    float4 s11 = p_fog.sample(p_sampler, float3(uv1.x, uv1.y, p_uvw.z), level(0.0));
    return (((s00 * g0.x) + (s10 * g1.x)) * g0.y) + (((s01 * g0.x) + (s11 * g1.x)) * g1.y);
}

static inline __attribute__((always_inline))
float3 volumetric_fog_bayer_3d(thread const uint2& p_pixel)
{
    uint2 f = p_pixel & uint2(1u);
    uint2 c = (p_pixel >> uint2(1u)) & uint2(1u);
    uint3 cell = uint3(((f.x ^ f.y) << 1u) | (c.x ^ c.y), (f.y << 1u) | c.x, (c.y << 1u) | f.x);
    return (float3(cell) + float3(0.5)) * 0.25;
}

static inline __attribute__((always_inline))
float3 volumetric_fog_r3(thread const uint& p_frame)
{
    return float3(uint3(p_frame) * uint3(3518319154u, 2882110344u, 2360945575u)) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample_jittered(texture3d<float> p_fog, sampler p_sampler, thread const float3& p_uvw, thread const float3& p_noise)
{
    float3 offset = (p_noise - float3(0.5)) / float3(int3(p_fog.get_width(), p_fog.get_height(), p_fog.get_depth()));
    float4 a = p_fog.sample(p_sampler, (p_uvw + offset), level(0.0));
    float4 b = p_fog.sample(p_sampler, (p_uvw - offset), level(0.0));
    return (a + b) * 0.5;
}

static inline __attribute__((always_inline))
float3 volumetric_fog_fast_noise(texture2d_array<float> p_noise, sampler p_sampler, thread const uint2& p_pixel, thread const uint& p_frame)
{
    uint3 size = uint3(int3(p_noise.get_width(), p_noise.get_height(), p_noise.get_array_size()));
    uint loop = p_frame / size.z;
    uint param = loop;
    uint2 pixel = p_pixel + uint2(volumetric_fog_r3(param).xy * float2(size.xy));
    int layer = int(p_frame % size.z);
    int3 _7233 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_7233.xy), uint(_7233.z), 0).xy;
    int3 _7254 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_7254.xy), uint(_7254.z), 0).x;
    return float3(xy, z);
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample(texture3d<float> p_fog, texture2d_array<float> p_noise, sampler p_sampler, thread const float3& p_uvw, thread const uint& p_mode, thread const uint2& p_pixel, thread const uint& p_frame)
{
    switch (p_mode)
    {
        case 1u:
        {
            float3 param = p_uvw;
            return volumetric_fog_sample_bicubic(p_fog, p_sampler, param);
        }
        case 2u:
        {
            uint2 param_1 = p_pixel;
            uint param_2 = p_frame;
            float3 param_3 = p_uvw;
            float3 param_4 = fract(volumetric_fog_bayer_3d(param_1) + volumetric_fog_r3(param_2));
            return volumetric_fog_sample_jittered(p_fog, p_sampler, param_3, param_4);
        }
        case 3u:
        {
            uint2 param_5 = p_pixel;
            uint param_6 = p_frame;
            float3 param_7 = p_uvw;
            float3 param_8 = volumetric_fog_fast_noise(p_noise, p_sampler, param_5, param_6);
            return volumetric_fog_sample_jittered(p_fog, p_sampler, param_7, param_8);
        }
        default:
        {
            return p_fog.sample(p_sampler, p_uvw, level(0.0));
        }
    }
}

static inline __attribute__((always_inline))
float4 volumetric_fog_process(thread const float2& screen_uv, thread const float& z, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, thread float4& gl_FragCoord, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise)
{
    float3 fog_pos = float3(screen_uv, z * scene_data_block.data.volumetric_fog_inv_length);
    if (fog_pos.z < 0.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    else
    {
        if (fog_pos.z < 1.0)
        {
            fog_pos.z = powr(fog_pos.z, scene_data_block.data.volumetric_fog_detail_spread);
        }
    }
    float3 param = fog_pos;
    uint param_1 = scene_data_block.data.volumetric_fog_sampling & 255u;
    uint2 param_2 = uint2(gl_FragCoord.xy);
    uint param_3 = scene_data_block.data.frame_number;
    return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, param, param_1, param_2, param_3);
}

static inline __attribute__((always_inline))
uint sc_decals(thread const uint& bound, constant DrawCall& draw_call)
{
    if (((sc_packed_1(draw_call) >> uint(22)) & 1u) != 0u)
    {
        return bound;
    }
    else
    {
        return 0u;
    }
}

static inline __attribute__((always_inline))
bool sc_decal_use_mipmaps(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(3)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_scene_roughness_limiter_enabled(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_packed_3(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_clouds_off(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 16777216u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1565 = any(uv < float2(0.0));
    bool _1572;
    if (!_1565)
    {
        _1572 = any(uv > float2(1.0));
    }
    else
    {
        _1572 = _1565;
    }
    if (_1572)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    bool _1599 = sc_clouds_off(draw_call);
    bool _1606;
    if (!_1599)
    {
        _1606 = cloud_sky_data.info.x < 0.5;
    }
    else
    {
        _1606 = _1599;
    }
    if (_1606)
    {
        return 1.0;
    }
    float3 param = p_world;
    float param_1 = p_cam.y;
    float3 param_2 = p_cam;
    float param_3 = p_cam.y;
    return fast::min(cloud_sky_visibility(param, param_1, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture) / fast::max(cloud_sky_visibility(param_2, param_3, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture), 0.0199999995529651641845703125), 1.0);
}

static inline __attribute__((always_inline))
bool sc_scene_use_reflection_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_lightmap_bicubic_filter(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(10)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float w0(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * ((a * ((-a) + 3.0)) - 3.0)) + 1.0);
}

static inline __attribute__((always_inline))
float w1(thread const float& a)
{
    return 0.16666667163372039794921875 * (((a * a) * ((3.0 * a) - 6.0)) + 4.0);
}

static inline __attribute__((always_inline))
float g0(thread const float& a)
{
    float param = a;
    float param_1 = a;
    return w0(param) + w1(param_1);
}

static inline __attribute__((always_inline))
float w2(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * ((a * (((-3.0) * a) + 3.0)) + 3.0)) + 1.0);
}

static inline __attribute__((always_inline))
float w3(thread const float& a)
{
    return 0.16666667163372039794921875 * ((a * a) * a);
}

static inline __attribute__((always_inline))
float g1(thread const float& a)
{
    float param = a;
    float param_1 = a;
    return w2(param) + w3(param_1);
}

static inline __attribute__((always_inline))
float h0(thread const float& a)
{
    float param = a;
    float param_1 = a;
    float param_2 = a;
    return (-1.0) + (w1(param) / (w0(param_1) + w1(param_2)));
}

static inline __attribute__((always_inline))
float h1(thread const float& a)
{
    float param = a;
    float param_1 = a;
    float param_2 = a;
    return 1.0 + (w3(param) / (w2(param_1) + w3(param_2)));
}

static inline __attribute__((always_inline))
float4 textureArray_bicubic(texture2d_array<float> tex, thread float3& uv, thread const float2& texture_size, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 texel_size = float2(1.0) / texture_size;
    float3 _1029 = uv;
    float2 _1034 = (_1029.xy * texture_size) + float2(0.5);
    uv.x = _1034.x;
    uv.y = _1034.y;
    float2 iuv = floor(uv.xy);
    float2 fuv = fract(uv.xy);
    float param = fuv.x;
    float g0x = g0(param);
    float param_1 = fuv.x;
    float g1x = g1(param_1);
    float param_2 = fuv.x;
    float h0x = h0(param_2);
    float param_3 = fuv.x;
    float h1x = h1(param_3);
    float param_4 = fuv.y;
    float h0y = h0(param_4);
    float param_5 = fuv.y;
    float h1y = h1(param_5);
    float2 p0 = (float2(iuv.x + h0x, iuv.y + h0y) - float2(0.5)) * texel_size;
    float2 p1 = (float2(iuv.x + h1x, iuv.y + h0y) - float2(0.5)) * texel_size;
    float2 p2 = (float2(iuv.x + h0x, iuv.y + h1y) - float2(0.5)) * texel_size;
    float2 p3 = (float2(iuv.x + h1x, iuv.y + h1y) - float2(0.5)) * texel_size;
    float param_6 = fuv.y;
    float3 _1144 = float3(p0, uv.z);
    float3 _1156 = float3(p1, uv.z);
    float param_7 = fuv.y;
    float3 _1174 = float3(p2, uv.z);
    float3 _1186 = float3(p3, uv.z);
    return (((tex.sample(SAMPLER_LINEAR_CLAMP, _1144.xy, uint(rint(_1144.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1156.xy, uint(rint(_1156.z))) * g1x)) * g0(param_6)) + (((tex.sample(SAMPLER_LINEAR_CLAMP, _1174.xy, uint(rint(_1174.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1186.xy, uint(rint(_1186.z))) * g1x)) * g1(param_7));
}

static inline __attribute__((always_inline))
bool sc_use_ssao(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 2u) != 0u;
}

static inline __attribute__((always_inline))
float2 part_uv(thread const float2& uv, constant SceneDataBlock& scene_data_block)
{
    float2 share = float2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y);
    if (any(share < float2(1.0)))
    {
        return fast::min(uv, float2(1.0) - (scene_data_block.data.screen_pixel_size * 0.5)) * share;
    }
    return uv;
}

static inline __attribute__((always_inline))
float2 multiview_uv(thread const float2& uv, constant SceneDataBlock& scene_data_block)
{
    float2 param = uv;
    return part_uv(param, scene_data_block);
}

static inline __attribute__((always_inline))
uint sc_reflection_probes(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(18)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const half3& ref_vec, thread const half3& normal, thread const half& roughness, thread const half3& ambient_light, thread half4& ambient_accum, thread half4& reflection_accum, constant SceneDataBlock& scene_data_block, device ReflectionProbeData& reflections, texture2d_array<float> reflection_atlas, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float3 box_extents = float3(reflections.data[ref_index].box_extents);
    float3 local_pos = (reflections.data[ref_index].local_matrix * float4(vertex0, 1.0)).xyz;
    if (any(abs(local_pos) > box_extents))
    {
        return;
    }
    half blend = half(1.0);
    if (reflections.data[ref_index].blend_distance != 0.0)
    {
        float3 axis_blend_distance = fast::min(float3(reflections.data[ref_index].blend_distance), box_extents);
        float3 blend_axes_highp = (abs(local_pos) - box_extents) + axis_blend_distance;
        half3 blend_axes = half3(blend_axes_highp / axis_blend_distance);
        blend_axes = clamp(half3(half(1.0)) - blend_axes, half3(half(0.0)), half3(half(1.0)));
        blend = powr((blend_axes.x * blend_axes.y) * blend_axes.z, half(2.0));
    }
    float2 border_size = scene_data_block.data.reflection_atlas_border_size;
    bool _6394 = reflections.data[ref_index].intensity > 0.0;
    bool _6400;
    if (_6394)
    {
        _6400 = reflection_accum.w < half(1.0);
    }
    else
    {
        _6400 = _6394;
    }
    if (_6400)
    {
        float3 local_ref_vec = (reflections.data[ref_index].local_matrix * float4(float3(ref_vec), 0.0)).xyz;
        if (reflections.data[ref_index].box_project != 0u)
        {
            float3 nrdir = fast::normalize(local_ref_vec);
            float3 rbmax = (box_extents - local_pos) / nrdir;
            float3 rbmin = ((-box_extents) - local_pos) / nrdir;
            float3 rbminmax = select(rbmin, rbmax, nrdir > float3(0.0));
            float fa = fast::min(fast::min(rbminmax.x, rbminmax.y), rbminmax.z);
            float3 posonbox = local_pos + (nrdir * fa);
            local_ref_vec = posonbox - float3(reflections.data[ref_index].box_offset);
        }
        half reflection_blend = max(half(0.0), blend - reflection_accum.w);
        float roughness_lod = float(sqrt(roughness)) * 7.0;
        float3 param = local_ref_vec;
        float2 param_1 = border_size;
        float2 reflection_uv = vec3_to_oct_with_border(param, param_1);
        float3 _6494 = float3(reflection_uv, reflections.data[ref_index].index);
        half3 _6510 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _6494.xy, uint(rint(_6494.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(8188.0)));
        half4 reflection;
        reflection.x = _6510.x;
        reflection.y = _6510.y;
        reflection.z = _6510.z;
        reflection.w = reflection_blend;
        half _6520 = reflection.w;
        half4 _6521 = reflection;
        half3 _6523 = _6521.xyz * _6520;
        reflection.x = _6523.x;
        reflection.y = _6523.y;
        reflection.z = _6523.z;
        reflection_accum += reflection;
    }
    if (ambient_accum.w >= half(1.0))
    {
        return;
    }
    switch (reflections.data[ref_index].ambient_mode)
    {
        case 0u:
        {
            break;
        }
        case 1u:
        {
            float3 local_amb_vec = (reflections.data[ref_index].local_matrix * float4(float3(normal), 0.0)).xyz;
            half ambient_blend = max(half(0.0), blend - ambient_accum.w);
            float roughness_lod_1 = 7.0;
            float3 param_2 = local_amb_vec;
            float2 param_3 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_2, param_3);
            float3 _6582 = float3(ambient_uv, reflections.data[ref_index].index);
            half3 _6592 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _6582.xy, uint(rint(_6582.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(8188.0)));
            half4 ambient_out;
            ambient_out.x = _6592.x;
            ambient_out.y = _6592.y;
            ambient_out.z = _6592.z;
            ambient_out.w = ambient_blend;
            half _6602 = ambient_out.w;
            half4 _6603 = ambient_out;
            half3 _6605 = _6603.xyz * _6602;
            ambient_out.x = _6605.x;
            ambient_out.y = _6605.y;
            ambient_out.z = _6605.z;
            ambient_accum += ambient_out;
            break;
        }
        case 2u:
        {
            half ambient_blend_1 = max(half(0.0), blend - ambient_accum.w);
            half3 _6626 = half3(float3(reflections.data[ref_index].ambient));
            half4 ambient_out_1;
            ambient_out_1.x = _6626.x;
            ambient_out_1.y = _6626.y;
            ambient_out_1.z = _6626.z;
            ambient_out_1.w = ambient_blend_1;
            half _6636 = ambient_out_1.w;
            half4 _6637 = ambient_out_1;
            half3 _6639 = _6637.xyz * _6636;
            ambient_out_1.x = _6639.x;
            ambient_out_1.y = _6639.y;
            ambient_out_1.z = _6639.z;
            ambient_accum += ambient_out_1;
            break;
        }
    }
}

static inline __attribute__((always_inline))
half3 F0(thread const half& metallic, thread const half& specular, thread const half3& albedo)
{
    half dielectric = (half(0.159912109375) * specular) * specular;
    return mix(half3(dielectric), albedo, half3(metallic));
}

static inline __attribute__((always_inline))
bool sc_directional_light_blend_split(thread const uint& i, constant DrawCall& draw_call)
{
    return ((sc_packed_1(draw_call) >> (23u + i)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_directional_soft_shadow_samples(constant DrawCall& draw_call)
{
    return (sc_packed_1(draw_call) >> uint(0)) & 63u;
}

static inline __attribute__((always_inline))
float quick_hash(thread const float2& pos)
{
    return fract(52.98291778564453125 * fract(dot(pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
half sample_directional_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_directional_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _3733 = float4(pos, depth, 1.0);
        float4 _3736 = _3733;
        _3736.z = _3733.w;
        return half(shadow.sample_compare(shadow_sampler, _3736.xy / _3736.z, _3733.z / _3736.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(draw_call); i++)
    {
        float4 _3802 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _3805 = _3802;
        _3805.z = _3802.w;
        avg += shadow.sample_compare(shadow_sampler, _3805.xy / _3805.z, _3802.z / _3805.z);
    }
    return half(avg * (1.0 / float(sc_directional_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
bool sc_use_screen_space_shadows(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 4u) != 0u;
}

static inline __attribute__((always_inline))
half blur_shadow(thread const half& shadow)
{
    return shadow;
}

static inline __attribute__((always_inline))
bool sc_use_light_soft_shadows(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    bool _1247 = cloud_sky_data.info.x < 0.5;
    bool _1255;
    if (!_1247)
    {
        _1255 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1255 = _1247;
    }
    if (_1255)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1273 = any(uv < float2(0.0));
    bool _1280;
    if (!_1273)
    {
        _1280 = any(uv > float2(1.0));
    }
    else
    {
        _1280 = _1273;
    }
    if (_1280)
    {
        int last = int(cloud_sky_texture.get_num_mip_levels()) - 1;
        float t_up = cloud_sky_texture.read(uint2(int2(0)), last).w;
        return 1.0 / (1.0 + (((1.0 / fast::max(t_up, 0.001000000047497451305389404296875)) - 1.0) / p_to_sun.y));
    }
    float h = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0)).z;
    if (p_world.y >= h)
    {
        return 1.0;
    }
    float2 q = ((p_world.xz + ((p_to_sun.xz / float2(p_to_sun.y)) * (h - p_world.y))) - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    float tau = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, fast::clamp(q, float2(0.0), float2(1.0)), level(0.0)).y;
    return 1.0 / (1.0 + ((0.11249999701976776123046875 * tau) / p_to_sun.y));
}

static inline __attribute__((always_inline))
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    if (sc_clouds_off(draw_call))
    {
        return float3(1.0);
    }
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _1431 = all(uv >= float2(0.0));
    bool _1437;
    if (_1431)
    {
        _1437 = all(uv <= float2(1.0));
    }
    else
    {
        _1437 = _1431;
    }
    bool inside = _1437;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1450;
        if (inside)
        {
            _1450 = proj.xyz * proj.w;
        }
        else
        {
            _1450 = float3(1.0);
        }
        return _1450;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1470;
    if (inside)
    {
        _1470 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1470 = 1.0;
    }
    float far_w = _1470;
    float3 near = proj.xyz * proj.w;
    if (far_w <= 0.0)
    {
        return near;
    }
    float4 v = float4(p_vertex, 1.0);
    float3 world = float3(dot(scene_data_block.data.inv_view_matrix[0], v), dot(scene_data_block.data.inv_view_matrix[1], v), dot(scene_data_block.data.inv_view_matrix[2], v));
    float3 d = float3(directional_lights.data[p_index].direction);
    float3 to_sun = fast::normalize(float3(dot(scene_data_block.data.inv_view_matrix[0].xyz, d), dot(scene_data_block.data.inv_view_matrix[1].xyz, d), dot(scene_data_block.data.inv_view_matrix[2].xyz, d)));
    float3 param = world;
    float3 param_1 = to_sun;
    return mix(near, float3(cloud_far_sun(param, param_1, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture) * proj.w), float3(far_w));
}

static inline __attribute__((always_inline))
float directional_volume_shadow(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture3d<float> volume_shadow_texture)
{
    float4 u = directional_lights.data[p_index].volume_shadow_u;
    if (all(u == float4(0.0)))
    {
        return 1.0;
    }
    float4 v4 = float4(p_vertex, 1.0);
    float3 uvw = float3(dot(v4, u), dot(v4, directional_lights.data[p_index].volume_shadow_v), dot(v4, directional_lights.data[p_index].volume_shadow_w));
    bool _6691 = any(uvw.xy < float2(0.0));
    bool _6699;
    if (!_6691)
    {
        _6699 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _6699 = _6691;
    }
    bool _6706;
    if (!_6699)
    {
        _6706 = uvw.z < 0.0;
    }
    else
    {
        _6706 = _6699;
    }
    if (_6706)
    {
        return 1.0;
    }
    float optical_depth = volume_shadow_texture.sample(SAMPLER_LINEAR_CLAMP, float3(uvw.xy, fast::min(uvw.z, 1.0)), level(0.0)).x;
    float w = as_type<float>(directional_lights.data[p_index].pad.x);
    float g = as_type<float>(directional_lights.data[p_index].pad.y);
    float direct = exp((-optical_depth) * (1.0 - ((w * g) * g)));
    float tau_s = ((1.0 - g) * w) * optical_depth;
    float tau_a = (1.0 - w) * optical_depth;
    float total = exp(-sqrt((3.0 * tau_a) * (tau_a + tau_s))) / (1.0 + (0.75 * tau_s));
    return fast::max(direct, total);
}

static inline __attribute__((always_inline))
float directional_smoke_shadow(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> smoke_shadow_a, texture2d<float> smoke_shadow_b)
{
    float4 u = directional_lights.data[p_index].smoke_shadow_u;
    if (all(u == float4(0.0)))
    {
        return 1.0;
    }
    float4 v4 = float4(p_vertex, 1.0);
    float3 uvw = float3(dot(v4, u), dot(v4, directional_lights.data[p_index].smoke_shadow_v), dot(v4, directional_lights.data[p_index].smoke_shadow_w));
    bool _6816 = any(uvw.xy < float2(0.0));
    bool _6824;
    if (!_6816)
    {
        _6824 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _6824 = _6816;
    }
    bool _6831;
    if (!_6824)
    {
        _6831 = uvw.z <= 0.0;
    }
    else
    {
        _6831 = _6824;
    }
    if (_6831)
    {
        return 1.0;
    }
    float4 a = smoke_shadow_a.sample(SAMPLER_LINEAR_CLAMP, uvw.xy, level(0.0));
    float t = a.x;
    if (t < 9.9999997473787516355514526367188e-05)
    {
        return 1.0;
    }
    float z = uvw.z;
    float absorbed;
    if (directional_lights.data[p_index].smoke_shadow_params.x < 1.5)
    {
        float mean = a.y / t;
        float front = fast::min(1.0 - a.w, mean);
        absorbed = t * fast::clamp((z - front) / fast::max(2.0 * (mean - front), 0.001000000047497451305389404296875), 0.0, 1.0);
    }
    else
    {
        if (z >= 1.0)
        {
            absorbed = t;
        }
        else
        {
            float4 b = smoke_shadow_b.sample(SAMPLER_LINEAR_CLAMP, uvw.xy, level(0.0));
            float3 c = float3(a.y, a.w, b.y);
            float3 s = float3(a.z, b.x, b.z);
            float3 k = float3(1.0, 2.0, 3.0);
            float3 phase = (k * 6.283185482025146484375) * z;
            float3 terms = (float3(0.853552997112274169921875, 0.5, 0.146447002887725830078125) * ((c * sin(phase)) + (s * (float3(1.0) - cos(phase))))) / (k * 3.1415927410125732421875);
            absorbed = fast::clamp((((t * z) + terms.x) + terms.y) + terms.z, 0.0, t);
        }
    }
    return exp(-absorbed);
}

static inline __attribute__((always_inline))
float m_hair_g(thread float& m_b, thread const float& m_x)
{
    m_b = fast::max(m_b, 0.001000000047497451305389404296875);
    return exp((((-0.5) * m_x) * m_x) / (m_b * m_b)) / (2.5066282749176025390625 * m_b);
}

static inline __attribute__((always_inline))
float m_hair_f(thread const float& m_c)
{
    return 0.0465000011026859283447265625 + (0.953499972820281982421875 * powr(1.0 - fast::clamp(m_c, 0.0, 1.0), 5.0));
}

static inline __attribute__((always_inline))
void light_compute(thread const half3& N, thread const half3& L, thread const half3& V, thread const half& A, thread const half3& light_color, thread const bool& is_directional, thread const half& attenuation, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const half& specular_amount, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half3& B, thread const half3& T, thread const half& anisotropy, thread half3& diffuse_light, thread half3& specular_light, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant MaterialUniforms& material, device InstanceDataBuffer& instances, thread _3200& frag_to_light, thread float4& m_dom_trans)
{
    float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 read_view_matrix = transpose(float4x4(float4(scene_data_block.data.view_matrix[0]), float4(scene_data_block.data.view_matrix[1]), float4(scene_data_block.data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    uint instance_index = draw_call.instance_index;
    float4x4 read_model_matrix = transpose(float4x4(float4(instances.data[instance_index].transform[0]), float4(instances.data[instance_index].transform[1]), float4(instances.data[instance_index].transform[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    float roughness_highp = float(roughness);
    float metallic_highp = float(metallic);
    float3 albedo_highp = float3(albedo);
    float alpha_highp = float(alpha);
    float3 normal_highp = float3(N);
    float3 light_highp = float3(L);
    float3 view_highp = float3(V);
    float specular_amount_highp = float(specular_amount);
    float3 light_color_highp = float3(light_color);
    float attenuation_highp = float(attenuation);
    float3 diffuse_light_highp = float3(diffuse_light);
    float3 specular_light_highp = float3(specular_light);
    bool is_area = false;
    float area_diffuse = 1.0;
    float area_specular = 1.0;
    float3 area_diffuse_tex_color = float3(1.0);
    float3 area_specular_tex_color = float3(1.0);
    float3 m_T = fast::normalize(frag_to_light.m_light_tangent);
    float3 m_base = albedo_highp;
    float m_sin_l = fast::clamp(dot(m_T, light_highp), -1.0, 1.0);
    float m_sin_v = fast::clamp(dot(m_T, view_highp), -1.0, 1.0);
    float m_cos_d = fast::max(cos(0.5 * abs(asin(m_sin_v) - asin(m_sin_l))), 0.0500000007450580596923828125);
    float3 m_lp = light_highp - (m_T * m_sin_l);
    float3 m_vp = view_highp - (m_T * m_sin_v);
    float m_cos_phi = dot(m_lp, m_vp) * rsqrt((dot(m_lp, m_lp) * dot(m_vp, m_vp)) + 9.9999997473787516355514526367188e-05);
    float m_cos_half_phi = sqrt(fast::clamp(0.5 + (0.5 * m_cos_phi), 0.0, 1.0));
    float m_n_prime = (1.190000057220458984375 / m_cos_d) + (0.36000001430511474609375 * m_cos_d);
    float m_bm = material.m_fibre_roughness.x;
    float m_b = ((0.726000010967254638671875 * m_bm) + ((0.811999976634979248046875 * m_bm) * m_bm)) + (3.7000000476837158203125 * powr(m_bm, 20.0));
    float3 m_s = float3(0.0);
    float m_sa = -0.06994284689426422119140625;
    float m_ca = 0.997551023960113525390625;
    float m_shift = (2.0 * m_sa) * (((m_ca * m_cos_half_phi) * sqrt(1.0 - (m_sin_v * m_sin_v))) + (m_sa * m_sin_v));
    float param = (m_b * 1.41420996189117431640625) * m_cos_half_phi;
    float param_1 = (m_sin_l + m_sin_v) - m_shift;
    float _3324 = m_hair_g(param, param_1);
    float param_2 = sqrt(fast::clamp(0.5 + (0.5 * dot(view_highp, light_highp)), 0.0, 1.0));
    m_s += float3(((_3324 * 0.25) * m_cos_half_phi) * m_hair_f(param_2));
    float m_a = 1.0 / m_n_prime;
    float m_h = m_cos_half_phi * (1.0 + (m_a * (0.60000002384185791015625 - (0.800000011920928955078125 * m_cos_phi))));
    float param_3 = m_cos_d * sqrt(fast::clamp(1.0 - (m_h * m_h), 0.0, 1.0));
    float m_f = m_hair_f(param_3);
    float3 m_tp = powr(m_base, float3((0.5 * sqrt(fast::clamp(1.0 - (((m_h * m_h) * m_a) * m_a), 0.0, 1.0))) / m_cos_d));
    float param_4 = 0.5 * m_b;
    float param_5 = (m_sin_l + m_sin_v) - 0.0350000001490116119384765625;
    float _3391 = m_hair_g(param_4, param_5);
    m_s += (m_tp * (((_3391 * exp(((-3.650000095367431640625) * m_cos_phi) - 3.980000019073486328125)) * (1.0 - m_f)) * (1.0 - m_f)));
    float param_6 = 0.5 * m_cos_d;
    m_f = m_hair_f(param_6);
    m_tp = powr(m_base, float3(0.800000011920928955078125 / m_cos_d));
    float param_7 = 2.0 * m_b;
    float param_8 = (m_sin_l + m_sin_v) - 0.14000000059604644775390625;
    float _3427 = m_hair_g(param_7, param_8);
    m_s += (m_tp * ((((_3427 * exp((17.0 * m_cos_phi) - 16.7800006866455078125)) * (1.0 - m_f)) * (1.0 - m_f)) * m_f));
    float3 m_vn = view_highp - (m_T * m_sin_v);
    float3 _3458;
    if (dot(m_vn, m_vn) > 9.9999999392252902907785028219223e-09)
    {
        _3458 = fast::normalize(m_vn);
    }
    else
    {
        _3458 = view_highp;
    }
    m_vn = _3458;
    float m_wrap = fast::clamp((dot(m_vn, light_highp) + 1.0) * 0.25, 0.0, 1.0);
    float m_scatter = 0.3183098733425140380859375 * mix(m_wrap, 1.0 - abs(m_sin_l), 0.3300000131130218505859375);
    float m_luma = fast::max(dot(m_base, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)), 9.9999997473787516355514526367188e-05);
    float m_attenuation = attenuation_highp;
    float _3494;
    if (is_directional)
    {
        _3494 = fast::clamp(m_attenuation, 0.0, 1.0);
    }
    else
    {
        _3494 = 1.0;
    }
    float m_shadow = _3494;
    if (material.m_dom_maps > 0)
    {
        float3 m_lw = fast::normalize(float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * light_highp);
        float3 _3562;
        float _3603;
        for (int m_k = 0; m_k < 4; m_k++)
        {
            if (m_k >= material.m_dom_maps)
            {
                break;
            }
            if (m_k == material.m_dom_snow_slot)
            {
                continue;
            }
            float4 m_sl = material.m_dom_slot[(m_k * 4) + 3];
            bool m_is_local = material.m_dom_slot[(m_k * 4) + 1].w > 0.5;
            if (m_is_local == is_directional)
            {
                continue;
            }
            if (m_is_local)
            {
                _3562 = fast::normalize((material.m_dom_slot[m_k * 4].xyz + (m_sl.xyz * m_sl.w)) - frag_to_light.m_dom_world);
            }
            else
            {
                _3562 = m_sl.xyz;
            }
            float3 m_to_light = _3562;
            if (dot(m_lw, m_to_light) > 0.999000012874603271484375)
            {
                float m_tr = fast::clamp(m_dom_trans[m_k], 0.0, 1.0);
                m_attenuation *= m_tr;
                if (is_directional)
                {
                    _3603 = fast::clamp(m_attenuation, 0.0, 1.0);
                }
                else
                {
                    _3603 = m_tr;
                }
                m_shadow = _3603;
                break;
            }
        }
    }
    m_attenuation *= frag_to_light.m_hair_clump.x;
    if ((frag_to_light.m_hair_clump.y > 0.0) && (m_cos_phi > 0.0))
    {
        float m_a_f = 0.909099996089935302734375 * dot(sqrt(m_base), float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
        float m_p_s = (1.0 - frag_to_light.m_hair_clump.y) * (1.0 - m_cos_phi);
        float m_p_m = (1.0 - frag_to_light.m_hair_clump.y) * 0.20000000298023223876953125;
        m_attenuation *= ((m_p_s * m_a_f) + fast::max((1.0 - m_p_m) - m_p_s, 0.0));
    }
    m_s += ((sqrt(m_base) * m_scatter) * powr(m_base / float3(m_luma), float3(1.0 - m_shadow)));
    if (frag_to_light.m_hair_snow > 0.5)
    {
        diffuse_light_highp += ((light_color_highp * (fast::max(dot(normal_highp, light_highp), 0.0) * attenuation_highp)) / float3(3.1415927410125732421875));
    }
    else
    {
        specular_light_highp += ((fast::max(m_s, float3(0.0)) * light_color_highp) * m_attenuation);
    }
    alpha = half(alpha_highp);
    diffuse_light = half3(diffuse_light_highp);
    specular_light = half3(specular_light_highp);
}

static inline __attribute__((always_inline))
uint sc_omni_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(12)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
half get_omni_attenuation(thread const float& _distance, thread const float& inv_range, thread const float& decay)
{
    float nd = _distance * inv_range;
    nd *= nd;
    nd *= nd;
    nd = fast::max(1.0 - nd, 0.0);
    nd *= nd;
    return half(nd * powr(fast::max(_distance, 9.9999997473787516355514526367188e-05), -decay));
}

static inline __attribute__((always_inline))
uint sc_penumbra_shadow_samples(constant DrawCall& draw_call)
{
    return (sc_packed_0(draw_call) >> uint(26)) & 63u;
}

static inline __attribute__((always_inline))
uint sc_soft_shadow_samples(constant DrawCall& draw_call)
{
    return (sc_packed_0(draw_call) >> uint(20)) & 63u;
}

static inline __attribute__((always_inline))
half sample_omni_pcf_shadow(depth2d<float> shadow, thread const float& blur_scale, thread const float2& coord, thread const float4& uv_rect, thread const float2& flip_offset, thread const float& depth, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float2 pos = (coord * 0.5) + float2(0.5);
        pos = uv_rect.xy + (pos * uv_rect.zw);
        float4 _3941 = float4(pos, depth, 1.0);
        float4 _3944 = _3941;
        _3944.z = _3941.w;
        return half(shadow.sample_compare(shadow_sampler, _3944.xy / _3944.z, _3941.z / _3944.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    float2 offset_scale = (scene_data_block.data.shadow_atlas_pixel_size * (blur_scale * 2.0)) / uv_rect.zw;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float2 offset = offset_scale * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy);
        float2 sample_coord = coord + offset;
        float sample_coord_length_squared = dot(sample_coord, sample_coord);
        bool do_flip = sample_coord_length_squared > 1.0;
        if (do_flip)
        {
            float len = sqrt(sample_coord_length_squared);
            sample_coord *= ((2.0 / len) - 1.0);
        }
        sample_coord = (sample_coord * 0.5) + float2(0.5);
        sample_coord = uv_rect.xy + (sample_coord * uv_rect.zw);
        if (do_flip)
        {
            sample_coord += flip_offset;
        }
        float4 _4054 = float4(sample_coord, depth, 1.0);
        float4 _4057 = _4054;
        _4057.z = _4054.w;
        avg += shadow.sample_compare(shadow_sampler, _4057.xy / _4057.z, _4054.z / _4057.z);
    }
    return half(avg * (1.0 / float(sc_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
bool sc_use_light_projector(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(0)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_projector_use_mipmaps(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(4)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half3& binormal, thread const half3& tangent, thread const half& anisotropy, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, constant MaterialUniforms& material, device InstanceDataBuffer& instances, thread _3200& frag_to_light, thread float4& m_dom_trans, sampler shadow_sampler, thread float4& gl_FragCoord, device OmniLights& omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    half omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    half size = half(0.0);
    bool _4127 = sc_use_light_soft_shadows(draw_call);
    bool _4134;
    if (_4127)
    {
        _4134 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _4134 = _4127;
    }
    if (_4134)
    {
        half t = half(omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _4158 = omni_attenuation > half(6.103515625e-05);
    bool _4165;
    if (_4158)
    {
        _4165 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _4165 = _4158;
    }
    if (_4165)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _4176 = base_uv_rect;
        float2 _4178 = _4176.xy + texel_size;
        base_uv_rect.x = _4178.x;
        base_uv_rect.y = _4178.y;
        float4 _4185 = base_uv_rect;
        float2 _4187 = _4185.zw - (texel_size * 2.0);
        base_uv_rect.z = _4187.x;
        base_uv_rect.w = _4187.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _4201;
        if (positional_shadow_offset > 0.0)
        {
            _4201 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _4201 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _4201;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _4256 = sc_use_light_soft_shadows(draw_call);
        bool _4263;
        if (_4256)
        {
            _4263 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _4263 = _4256;
        }
        if (_4263)
        {
            float blocker_count = 0.0;
            float blocker_average = 0.0;
            float2 param_3 = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
            float r = (quick_hash(param_3) * 2.0) * 3.1415927410125732421875;
            float sr = sin(r);
            float cr = cos(r);
            float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
            float3 basis_normal = shadow_dir;
            float3 v0 = (abs(basis_normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
            float3 tangent_1 = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent_1, basis_normal));
            float z_norm = 1.0 - (shadow_len * omni_lights.data[idx].inv_radius);
            tangent_1 *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            bitangent *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent_1 * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _4383 = uv_rect;
                    float2 _4385 = _4383.xy + flip_offset;
                    uv_rect.x = _4385.x;
                    uv_rect.y = _4385.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _4396 = pos.z;
                float3 _4397 = pos;
                float2 _4400 = _4397.xy / float2(_4396);
                pos.x = _4400.x;
                pos.y = _4400.y;
                float3 _4405 = pos;
                float2 _4409 = (_4405.xy * 0.5) + float2(0.5);
                pos.x = _4409.x;
                pos.y = _4409.y;
                float3 _4416 = pos;
                float2 _4421 = uv_rect.xy + (_4416.xy * uv_rect.zw);
                pos.x = _4421.x;
                pos.y = _4421.y;
                float d = float4(shadow_atlas.sample(SAMPLER_LINEAR_CLAMP, pos.xy, level(0.0))).x;
                if (d > z_norm)
                {
                    blocker_average += d;
                    blocker_count += 1.0;
                }
            }
            if (blocker_count > 0.0)
            {
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                tangent_1 *= penumbra;
                bitangent *= penumbra;
                z_norm += (omni_lights.data[idx].inv_radius * omni_lights.data[idx].shadow_bias);
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent_1 * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _4519 = uv_rect_1;
                        float2 _4521 = _4519.xy + flip_offset;
                        uv_rect_1.x = _4521.x;
                        uv_rect_1.y = _4521.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _4532 = pos_1.z;
                    float3 _4533 = pos_1;
                    float2 _4536 = _4533.xy / float2(_4532);
                    pos_1.x = _4536.x;
                    pos_1.y = _4536.y;
                    float3 _4541 = pos_1;
                    float2 _4545 = (_4541.xy * 0.5) + float2(0.5);
                    pos_1.x = _4545.x;
                    pos_1.y = _4545.y;
                    float3 _4552 = pos_1;
                    float2 _4557 = uv_rect_1.xy + (_4552.xy * uv_rect_1.zw);
                    pos_1.x = _4557.x;
                    pos_1.y = _4557.y;
                    float4 _4570 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _4573 = _4570;
                    _4573.z = _4570.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _4573.xy / _4573.z, _4570.z / _4573.z));
                }
                shadow /= half(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(half(1.0), shadow, half(omni_lights.data[idx].shadow_opacity));
            }
            else
            {
                shadow = half(1.0);
            }
        }
        else
        {
            float4 uv_rect_2 = base_uv_rect;
            float3 shadow_sample = fast::normalize(shadow_dir + normal_bias);
            if (shadow_sample.z >= 0.0)
            {
                float4 _4605 = uv_rect_2;
                float2 _4607 = _4605.xy + flip_offset;
                uv_rect_2.x = _4607.x;
                uv_rect_2.y = _4607.y;
                flip_offset *= (-1.0);
            }
            shadow_sample.z = 1.0 + abs(shadow_sample.z);
            float2 pos_2 = shadow_sample.xy / float2(shadow_sample.z);
            float depth = shadow_len - omni_lights.data[idx].shadow_bias;
            depth *= omni_lights.data[idx].inv_radius;
            depth = 1.0 - depth;
            float param_4 = omni_lights.data[idx].soft_shadow_scale / shadow_sample.z;
            float2 param_5 = pos_2;
            float4 param_6 = uv_rect_2;
            float2 param_7 = flip_offset;
            float param_8 = depth;
            float param_9 = taa_frame_count;
            shadow = mix(half(1.0), sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), half(omni_lights.data[idx].shadow_opacity));
        }
    }
    float3 color = float3(omni_lights.data[idx].color);
    bool _4666 = sc_use_light_projector(draw_call);
    bool _4675;
    if (_4666)
    {
        _4675 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _4675 = _4666;
    }
    if (_4675)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _4712 = local_v.z;
        float3 _4713 = local_v;
        float2 _4716 = _4713.xy / float2(_4712);
        local_v.x = _4716.x;
        local_v.y = _4716.y;
        float3 _4721 = local_v;
        float2 _4725 = (_4721.xy * 0.5) + float2(0.5);
        local_v.x = _4725.x;
        local_v.y = _4725.y;
        float2 proj_uv = local_v.xy * atlas_rect.zw;
        float2 texel_size_1 = float2(1.0) / float2(int2(decal_atlas_srgb.get_width(), decal_atlas_srgb.get_height()));
        proj_uv = fast::clamp(proj_uv, texel_size_1 * 0.5, atlas_rect.zw - (texel_size_1 * 0.5));
        if (sc_projector_use_mipmaps(draw_call))
        {
            float3 local_v_ddx = (omni_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddx, 1.0)).xyz;
            local_v_ddx = fast::normalize(local_v_ddx);
            if (local_v_ddx.z >= 0.0)
            {
                local_v_ddx.z += 1.0;
            }
            else
            {
                local_v_ddx.z = 1.0 - local_v_ddx.z;
            }
            float _4787 = local_v_ddx.z;
            float3 _4788 = local_v_ddx;
            float2 _4791 = _4788.xy / float2(_4787);
            local_v_ddx.x = _4791.x;
            local_v_ddx.y = _4791.y;
            float3 _4796 = local_v_ddx;
            float2 _4800 = (_4796.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _4800.x;
            local_v_ddx.y = _4800.y;
            float2 proj_uv_ddx = (local_v_ddx.xy * atlas_rect.zw) - proj_uv;
            float3 local_v_ddy = (omni_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddy, 1.0)).xyz;
            local_v_ddy = fast::normalize(local_v_ddy);
            if (local_v_ddy.z >= 0.0)
            {
                local_v_ddy.z += 1.0;
            }
            else
            {
                local_v_ddy.z = 1.0 - local_v_ddy.z;
            }
            float _4843 = local_v_ddy.z;
            float3 _4844 = local_v_ddy;
            float2 _4847 = _4844.xy / float2(_4843);
            local_v_ddy.x = _4847.x;
            local_v_ddy.y = _4847.y;
            float3 _4852 = local_v_ddy;
            float2 _4856 = (_4852.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _4856.x;
            local_v_ddy.y = _4856.y;
            float2 proj_uv_ddy = (local_v_ddy.xy * atlas_rect.zw) - proj_uv;
            float4 proj = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + atlas_rect.xy), gradient2d(proj_uv_ddx, proj_uv_ddy));
            color *= (proj.xyz * proj.w);
        }
        else
        {
            float4 proj_1 = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + atlas_rect.xy), level(0.0));
            color *= (proj_1.xyz * proj_1.w);
        }
    }
    float3 light_rel_vec_norm = light_rel_vec / float3(light_length);
    half3 param_10 = normal;
    half3 param_11 = half3(light_rel_vec_norm);
    half3 param_12 = eye_vec;
    half param_13 = size;
    half3 param_14 = half3(color);
    bool param_15 = false;
    half param_16 = omni_attenuation * shadow;
    half3 param_17 = f0;
    half param_18 = roughness;
    half param_19 = metallic;
    half param_20 = half(omni_lights.data[idx].specular_amount);
    half3 param_21 = albedo;
    half param_22 = alpha;
    float2 param_23 = screen_uv;
    half3 param_24 = energy_compensation;
    half3 param_25 = binormal;
    half3 param_26 = tangent;
    half param_27 = anisotropy;
    half3 param_28 = diffuse_light;
    half3 param_29 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29, draw_call, scene_data_block, material, instances, frag_to_light, m_dom_trans);
    alpha = param_22;
    diffuse_light = param_28;
    specular_light = param_29;
}

static inline __attribute__((always_inline))
uint sc_spot_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(14)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
half sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _3836 = float4(pos, depth, 1.0);
        float4 _3839 = _3836;
        _3839.z = _3836.w;
        return half(shadow.sample_compare(shadow_sampler, _3839.xy / _3839.z, _3836.z / _3839.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float4 _3901 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _3904 = _3901;
        _3904.z = _3901.w;
        avg += shadow.sample_compare(shadow_sampler, _3904.xy / _3904.z, _3901.z / _3904.z);
    }
    return half(avg * (1.0 / float(sc_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half3& binormal, thread const half3& tangent, thread const half& anisotropy, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, constant MaterialUniforms& material, device InstanceDataBuffer& instances, thread _3200& frag_to_light, thread float4& m_dom_trans, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, device SpotLights& spot_lights)
{
    float3 light_rel_vec = float3(spot_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    half3 light_rel_vec_norm = half3(light_rel_vec / float3(light_length));
    float param = light_length;
    float param_1 = spot_lights.data[idx].inv_radius;
    float param_2 = spot_lights.data[idx].attenuation;
    half spot_attenuation = get_omni_attenuation(param, param_1, param_2);
    float3 spot_dir = float3(spot_lights.data[idx].direction);
    float cone_angle = spot_lights.data[idx].cone_angle;
    float scos = fast::max(dot(-float3(light_rel_vec_norm), spot_dir), cone_angle);
    float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cone_angle));
    spot_attenuation *= half(1.0 - powr(spot_rim, spot_lights.data[idx].cone_attenuation));
    half size = half(0.0);
    bool _5023 = sc_use_light_soft_shadows(draw_call);
    bool _5030;
    if (_5023)
    {
        _5030 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _5030 = _5023;
    }
    if (_5030)
    {
        half t = half(spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _5052 = spot_attenuation > half(6.103515625e-05);
    bool _5059;
    if (_5052)
    {
        _5059 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5059 = _5052;
    }
    if (_5059)
    {
        float3 normal_bias = ((float3(normal) * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - float(abs(dot(normal, light_rel_vec_norm))));
        float3 _5082;
        if (positional_shadow_offset > 0.0)
        {
            _5082 = float3(light_rel_vec_norm) * positional_shadow_offset;
        }
        else
        {
            _5082 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _5082;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _5118 = sc_use_light_soft_shadows(draw_call);
        bool _5125;
        if (_5118)
        {
            _5125 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5125 = _5118;
        }
        if (_5125)
        {
            float z_norm = dot(spot_dir, -light_rel_vec) * spot_lights.data[idx].inv_radius;
            float2 shadow_uv = (splane.xy * spot_lights.data[idx].atlas_rect.zw) + spot_lights.data[idx].atlas_rect.xy;
            float blocker_count = 0.0;
            float blocker_average = 0.0;
            float2 param_3 = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
            float r = (quick_hash(param_3) * 2.0) * 3.1415927410125732421875;
            float sr = sin(r);
            float cr = cos(r);
            float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
            float uv_size = (spot_lights.data[idx].soft_shadow_size * z_norm) * spot_lights.data[idx].soft_shadow_scale;
            float2 clamp_max = spot_lights.data[idx].atlas_rect.xy + spot_lights.data[idx].atlas_rect.zw;
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 suv = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy) * uv_size);
                suv = fast::clamp(suv, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                float d = float4(shadow_atlas.sample(SAMPLER_LINEAR_CLAMP, suv, level(0.0))).x;
                if (d > splane.z)
                {
                    blocker_average += d;
                    blocker_count += 1.0;
                }
            }
            if (blocker_count > 0.0)
            {
                blocker_average /= (blocker_count * spot_lights.data[idx].shadow_near_scale);
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                uv_size *= penumbra;
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _5308 = float4(suv_1, splane.z, 1.0);
                    float4 _5311 = _5308;
                    _5311.z = _5308.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _5311.xy / _5311.z, _5308.z / _5311.z));
                }
                shadow /= half(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(half(1.0), shadow, half(spot_lights.data[idx].shadow_opacity));
            }
            else
            {
                shadow = half(1.0);
            }
        }
        else
        {
            float3 shadow_uv_1 = float3((splane.xy * spot_lights.data[idx].atlas_rect.zw) + spot_lights.data[idx].atlas_rect.xy, splane.z);
            float2 param_4 = scene_data_block.data.shadow_atlas_pixel_size * spot_lights.data[idx].soft_shadow_scale;
            float3 param_5 = shadow_uv_1;
            float param_6 = taa_frame_count;
            shadow = mix(half(1.0), sample_pcf_shadow(shadow_atlas, param_4, param_5, param_6, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), half(spot_lights.data[idx].shadow_opacity));
        }
    }
    float3 color = float3(spot_lights.data[idx].color);
    bool _5369 = sc_use_light_projector(draw_call);
    bool _5377;
    if (_5369)
    {
        _5377 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5377 = _5369;
    }
    if (_5377)
    {
        float4 splane_1 = spot_lights.data[idx].shadow_matrix * float4(vertex0, 1.0);
        splane_1 /= float4(splane_1.w);
        float2 proj_uv = splane_1.xy * spot_lights.data[idx].projector_rect.zw;
        if (sc_projector_use_mipmaps(draw_call))
        {
            float4 splane_ddx = spot_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddx, 1.0);
            splane_ddx /= float4(splane_ddx.w);
            float2 proj_uv_ddx = (splane_ddx.xy * spot_lights.data[idx].projector_rect.zw) - proj_uv;
            float4 splane_ddy = spot_lights.data[idx].shadow_matrix * float4(vertex0 + vertex_ddy, 1.0);
            splane_ddy /= float4(splane_ddy.w);
            float2 proj_uv_ddy = (splane_ddy.xy * spot_lights.data[idx].projector_rect.zw) - proj_uv;
            float4 proj = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + spot_lights.data[idx].projector_rect.xy), gradient2d(proj_uv_ddx, proj_uv_ddy));
            color *= (proj.xyz * proj.w);
        }
        else
        {
            float4 proj_1 = decal_atlas_srgb.sample(light_projector_sampler, (proj_uv + spot_lights.data[idx].projector_rect.xy), level(0.0));
            color *= (proj_1.xyz * proj_1.w);
        }
    }
    half3 param_7 = normal;
    half3 param_8 = light_rel_vec_norm;
    half3 param_9 = eye_vec;
    half param_10 = size;
    half3 param_11 = half3(color);
    bool param_12 = false;
    half param_13 = spot_attenuation * shadow;
    half3 param_14 = f0;
    half param_15 = roughness;
    half param_16 = metallic;
    half param_17 = half(spot_lights.data[idx].specular_amount);
    half3 param_18 = albedo;
    half param_19 = alpha;
    float2 param_20 = screen_uv;
    half3 param_21 = energy_compensation;
    half3 param_22 = binormal;
    half3 param_23 = tangent;
    half param_24 = anisotropy;
    half3 param_25 = diffuse_light;
    half3 param_26 = specular_light;
    light_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, draw_call, scene_data_block, material, instances, frag_to_light, m_dom_trans);
    alpha = param_19;
    diffuse_light = param_25;
    specular_light = param_26;
}

static inline __attribute__((always_inline))
uint sc_area_lights(thread const uint& bound, constant DrawCall& draw_call)
{
    uint option = (sc_packed_1(draw_call) >> uint(16)) & 3u;
    uint param = option;
    uint param_1 = bound;
    return option_to_count(param, param_1);
}

static inline __attribute__((always_inline))
void clip_quad_to_horizon(thread spvUnsafeArray<float3, 5>& L, thread int& vertex_count)
{
    int config = 0;
    if (L[0].y > 0.0)
    {
        config++;
    }
    if (L[1].y > 0.0)
    {
        config += 2;
    }
    if (L[2].y > 0.0)
    {
        config += 4;
    }
    if (L[3].y > 0.0)
    {
        config += 8;
    }
    vertex_count = 0;
    if (config == 0)
    {
    }
    else
    {
        if (config == 1)
        {
            vertex_count = 3;
            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
            L[2] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
        }
        else
        {
            if (config == 2)
            {
                vertex_count = 3;
                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
            }
            else
            {
                if (config == 3)
                {
                    vertex_count = 4;
                    L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
                    L[3] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
                }
                else
                {
                    if (config == 4)
                    {
                        vertex_count = 3;
                        L[0] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                        L[1] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                    }
                    else
                    {
                        if (config == 5)
                        {
                            vertex_count = 0;
                        }
                        else
                        {
                            if (config == 6)
                            {
                                vertex_count = 4;
                                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                                L[3] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                            }
                            else
                            {
                                if (config == 7)
                                {
                                    vertex_count = 5;
                                    L[4] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
                                    L[3] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                                }
                                else
                                {
                                    if (config == 8)
                                    {
                                        vertex_count = 3;
                                        L[0] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                        L[1] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                        L[2] = L[3];
                                    }
                                    else
                                    {
                                        if (config == 9)
                                        {
                                            vertex_count = 4;
                                            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
                                            L[2] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                        }
                                        else
                                        {
                                            if (config == 10)
                                            {
                                                vertex_count = 0;
                                            }
                                            else
                                            {
                                                if (config == 11)
                                                {
                                                    vertex_count = 5;
                                                    L[4] = L[3];
                                                    L[3] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                                    L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
                                                }
                                                else
                                                {
                                                    if (config == 12)
                                                    {
                                                        vertex_count = 4;
                                                        L[1] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                                                        L[0] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                                    }
                                                    else
                                                    {
                                                        if (config == 13)
                                                        {
                                                            vertex_count = 5;
                                                            L[4] = L[3];
                                                            L[3] = L[2];
                                                            L[2] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                                                            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
                                                        }
                                                        else
                                                        {
                                                            if (config == 14)
                                                            {
                                                                vertex_count = 5;
                                                                L[4] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                                                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                                                            }
                                                            else
                                                            {
                                                                if (config == 15)
                                                                {
                                                                    vertex_count = 4;
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (vertex_count == 3)
    {
        L[3] = L[0];
    }
    if (vertex_count == 4)
    {
        L[4] = L[0];
    }
}

static inline __attribute__((always_inline))
float3 integrate_edge_hill(thread const float3& p0, thread const float3& p1)
{
    float cosTheta = dot(p0, p1);
    float x = cosTheta;
    float y = abs(x);
    float a = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y)) * y);
    float b = 3.4506800174713134765625 + ((4.18813991546630859375 + y) * y);
    float theta_sintheta = a / b;
    if (x < 0.0)
    {
        theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x * x))) - theta_sintheta;
    }
    return cross(p0, p1) * theta_sintheta;
}

static inline __attribute__((always_inline))
float3 fetch_ltc_lod(thread const float2& uv, thread const float4& texture_rect, thread const float& lod, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler)
{
    float low = fast::min(fast::max(floor(lod), 0.0), max_mipmap - 1.0);
    float high = fast::min(fast::max(floor(lod + 1.0), 1.0), max_mipmap);
    float2 sample_pos = texture_rect.xy + (fast::clamp(uv, float2(0.0), float2(1.0)) * texture_rect.zw);
    float4 sample_col_low = area_light_atlas.sample(texture_sampler, sample_pos, level(low));
    float4 sample_col_high = area_light_atlas.sample(texture_sampler, sample_pos, level(high));
    float blend = high - fast::clamp(lod, high - 1.0, high);
    float4 sample_col = mix(sample_col_high, sample_col_low, float4(blend));
    return sample_col.xyz * sample_col.w;
}

static inline __attribute__((always_inline))
float3 fetch_ltc_filtered_texture_with_form_factor(thread const float4& texture_rect, thread const spvUnsafeArray<float3, 4>& L, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler)
{
    float3 L0 = fast::normalize(L[0]);
    float3 L1 = fast::normalize(L[1]);
    float3 L2 = fast::normalize(L[2]);
    float3 L3 = fast::normalize(L[3]);
    float3 F = float3(0.0);
    float3 param = L0;
    float3 param_1 = L1;
    F += integrate_edge_hill(param, param_1);
    float3 param_2 = L1;
    float3 param_3 = L2;
    F += integrate_edge_hill(param_2, param_3);
    float3 param_4 = L2;
    float3 param_5 = L3;
    F += integrate_edge_hill(param_4, param_5);
    float3 param_6 = L3;
    float3 param_7 = L0;
    F += integrate_edge_hill(param_6, param_7);
    float lod = 0.0;
    float2 uv;
    if (dot(F, F) < 1.000000016862383526387164645044e-16)
    {
        uv = float2(0.5);
        lod = max_mipmap;
    }
    else
    {
        float3 lx = L[1] - L[0];
        float3 ly = L[3] - L[0];
        float3 ln = cross(lx, ly);
        float dist_x_area = dot(L[0], ln);
        float d = dist_x_area / dot(F, ln);
        float3 isec = F * d;
        float3 li = isec - L[0];
        float dot_lxy = dot(lx, ly);
        float inv_dot_lxlx = 1.0 / dot(lx, lx);
        float3 ly_ = ly - ((lx * dot_lxy) * inv_dot_lxlx);
        uv.y = dot(li, ly_) / dot(ly_, ly_);
        uv.x = (dot(li, lx) * inv_dot_lxlx) - ((dot_lxy * inv_dot_lxlx) * uv.y);
        lod = abs(dist_x_area) / powr(dot(ln, ln), 0.75);
        lod = log(2048.0 * lod) / 1.098612308502197265625;
    }
    float2 param_8 = float2(1.0) - uv;
    float4 param_9 = texture_rect;
    float param_10 = lod;
    float param_11 = max_mipmap;
    return fetch_ltc_lod(param_8, param_9, param_10, param_11, area_light_atlas, texture_sampler);
}

static inline __attribute__((always_inline))
float integrate_edge(thread const float3& p_proj0, thread const float3& p_proj1, thread const float3& p0, thread const float3& p1)
{
    float epsilon = 9.9999997473787516355514526367188e-06;
    bool opposite_sides = dot(p_proj0, p_proj1) < ((-1.0) + epsilon);
    if (opposite_sides)
    {
        float3 half_point_t = p0 + (fast::normalize(p1 - p0) * dot(p0, fast::normalize(p0 - p1)));
        float3 half_point = fast::normalize(half_point_t);
        float theta_sintheta = 0.0;
        float cosTheta = dot(p_proj0, half_point);
        float x = cosTheta;
        float y = abs(x);
        float a = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y)) * y);
        float b = 3.4506800174713134765625 + ((4.18813991546630859375 + y) * y);
        theta_sintheta = a / b;
        if (x < 0.0)
        {
            theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x * x))) - theta_sintheta;
        }
        float aa = (cross(p_proj0, half_point) * theta_sintheta).y;
        float cosTheta_1 = dot(half_point, p_proj1);
        float x_1 = cosTheta_1;
        float y_1 = abs(x_1);
        float a_1 = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y_1)) * y_1);
        float b_1 = 3.4506800174713134765625 + ((4.18813991546630859375 + y_1) * y_1);
        theta_sintheta = a_1 / b_1;
        if (x_1 < 0.0)
        {
            theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x_1 * x_1))) - theta_sintheta;
        }
        float bb = (cross(half_point, p_proj1) * theta_sintheta).y;
        return aa + bb;
    }
    else
    {
        float cosTheta_2 = dot(p_proj0, p_proj1);
        float x_2 = cosTheta_2;
        float y_2 = abs(x_2);
        float a_2 = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y_2)) * y_2);
        float b_2 = 3.4506800174713134765625 + ((4.18813991546630859375 + y_2) * y_2);
        float theta_sintheta_1 = a_2 / b_2;
        if (x_2 < 0.0)
        {
            theta_sintheta_1 = (3.1415927410125732421875 * rsqrt(1.0 - (x_2 * x_2))) - theta_sintheta_1;
        }
        return (cross(p_proj0, p_proj1) * theta_sintheta_1).y;
    }
}

static inline __attribute__((always_inline))
float ltc_integrate_clipped_quad(thread const spvUnsafeArray<float3, 5>& L, thread const spvUnsafeArray<float3, 5>& L_proj, thread const int& vertices_above_horizon)
{
    float3 param = L_proj[0];
    float3 param_1 = L_proj[1];
    float3 param_2 = L[0];
    float3 param_3 = L[1];
    float I = integrate_edge(param, param_1, param_2, param_3);
    float3 param_4 = L_proj[1];
    float3 param_5 = L_proj[2];
    float3 param_6 = L[1];
    float3 param_7 = L[2];
    I += integrate_edge(param_4, param_5, param_6, param_7);
    float3 param_8 = L_proj[2];
    float3 param_9 = L_proj[3];
    float3 param_10 = L[2];
    float3 param_11 = L[3];
    I += integrate_edge(param_8, param_9, param_10, param_11);
    if (vertices_above_horizon >= 4)
    {
        float3 param_12 = L_proj[3];
        float3 param_13 = L_proj[4];
        float3 param_14 = L[3];
        float3 param_15 = L[4];
        I += integrate_edge(param_12, param_13, param_14, param_15);
    }
    if (vertices_above_horizon == 5)
    {
        float3 param_16 = L_proj[4];
        float3 param_17 = L_proj[0];
        float3 param_18 = L[4];
        float3 param_19 = L[0];
        I += integrate_edge(param_16, param_17, param_18, param_19);
    }
    return abs(I);
}

static inline __attribute__((always_inline))
void ltc_evaluate(thread const float3& normal, thread const float3& eye_vec, thread float3x3& M_inv, thread const spvUnsafeArray<float3, 4>& points, thread const float4& texture_rect, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler, thread float& integral, thread float3& tex_color)
{
    tex_color = float3(1.0);
    float3 z = -fast::normalize(eye_vec - (normal * dot(eye_vec, normal)));
    float3 x = cross(normal, z);
    M_inv = M_inv * transpose(float3x3(float3(x), float3(normal), float3(z)));
    spvUnsafeArray<float3, 5> L;
    L[0] = M_inv * points[0];
    L[1] = M_inv * points[1];
    L[2] = M_inv * points[2];
    L[3] = M_inv * points[3];
    spvUnsafeArray<float3, 4> L_unclipped;
    L_unclipped[0] = L[0];
    L_unclipped[1] = L[1];
    L_unclipped[2] = L[2];
    L_unclipped[3] = L[3];
    spvUnsafeArray<float3, 5> param = L;
    int param_1;
    clip_quad_to_horizon(param, param_1);
    L = param;
    int n = param_1;
    if (n == 0)
    {
        integral = 0.0;
        return;
    }
    spvUnsafeArray<float3, 5> L_proj;
    L_proj[0] = fast::normalize(L[0]);
    L_proj[1] = fast::normalize(L[1]);
    L_proj[2] = fast::normalize(L[2]);
    L_proj[3] = fast::normalize(L[3]);
    L_proj[4] = fast::normalize(L[4]);
    if (any(texture_rect != float4(0.0)))
    {
        float4 param_2 = texture_rect;
        spvUnsafeArray<float3, 4> param_3 = L_unclipped;
        float param_4 = max_mipmap;
        tex_color = fetch_ltc_filtered_texture_with_form_factor(param_2, param_3, param_4, area_light_atlas, texture_sampler);
    }
    float3 pnorm = fast::normalize(cross(L_proj[0] - L_proj[1], L_proj[2] - L_proj[1]));
    if (abs(dot(pnorm, L_proj[0])) < 1.0000000133514319600180897396058e-10)
    {
        float3 r10 = points[0] - points[1];
        float3 r12 = points[2] - points[1];
        float alpha = (-dot(points[1], r10)) / dot(r10, r10);
        float beta = (-dot(points[1], r12)) / dot(r12, r12);
        if ((((0.0 < alpha) && (alpha < 1.0)) && (0.0 < beta)) && (beta < 1.0))
        {
            integral = 1.0;
            return;
        }
        else
        {
            integral = 0.0;
            return;
        }
    }
    spvUnsafeArray<float3, 5> param_5 = L;
    spvUnsafeArray<float3, 5> param_6 = L_proj;
    int param_7 = n;
    float I = ltc_integrate_clipped_quad(param_5, param_6, param_7);
    integral = I / 6.283185482025146484375;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _1768;
    if (p_x >= 0.0)
    {
        _1768 = res;
    }
    else
    {
        _1768 = 3.1415927410125732421875 - res;
    }
    return _1768;
}

static inline __attribute__((always_inline))
void ltc_evaluate_specular(thread const float3& normal, thread const float3& eye_vec, thread const float& roughness, thread const spvUnsafeArray<float3, 4>& points, thread const float4& texture_rect, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr, thread float& ltc_specular, thread float2& fresnel, thread float3& ltc_specular_tex_color)
{
    float param = dot(normal, eye_vec);
    float theta = acos_approx(param);
    float2 lut_pos = float2(fast::max(roughness, 0.0199999995529651641845703125), theta / 1.57079637050628662109375);
    float2 lut_uv = (lut_pos * 0.984375) + float2(0.0078125);
    float4 M_brdf_abcd = ltc_lut1.sample(ltc_lut1Smplr, lut_uv);
    float3 M_brdf_e_mag_fres = ltc_lut2.sample(ltc_lut2Smplr, lut_uv).xyz;
    float scale = 1.0 / ((M_brdf_abcd.x * M_brdf_e_mag_fres.x) - (M_brdf_abcd.y * M_brdf_abcd.w));
    float3x3 M_inv = float3x3(float3(float3(0.0, 0.0, 1.0 / M_brdf_abcd.z)), float3(float3((-M_brdf_abcd.w) * scale, M_brdf_abcd.x * scale, 0.0)), float3(float3((-M_brdf_e_mag_fres.x) * scale, M_brdf_abcd.y * scale, 0.0)));
    float3 param_1 = normal;
    float3 param_2 = eye_vec;
    float3x3 param_3 = M_inv;
    spvUnsafeArray<float3, 4> param_4 = points;
    float4 param_5 = texture_rect;
    float param_6 = max_mipmap;
    float param_7;
    float3 param_8;
    ltc_evaluate(param_1, param_2, param_3, param_4, param_5, param_6, area_light_atlas, texture_sampler, param_7, param_8);
    ltc_specular = param_7;
    ltc_specular_tex_color = param_8;
    fresnel = M_brdf_e_mag_fres.yz;
}

static inline __attribute__((always_inline))
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread const half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half3& binormal, thread const half3& tangent, thread const half& anisotropy, thread half3& diffuse_light, thread half3& specular_light, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, device AreaLights& area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    half EPSILON = half(5.9604644775390625e-08);
    half3 area_width = half3(float3(area_lights.data[idx].area_width));
    half3 area_height = half3(float3(area_lights.data[idx].area_height));
    bool _5568 = dot(area_width, area_width) < EPSILON;
    bool _5577;
    if (!_5568)
    {
        _5577 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _5577 = _5568;
    }
    if (_5577)
    {
        return;
    }
    if (dot(float3(area_lights.data[idx].direction), vertex0 - float3(area_lights.data[idx].position)) <= 0.0)
    {
        return;
    }
    half a_len = length(area_width);
    half b_len = length(area_height);
    half a_half_len = a_len / half(2.0);
    half b_half_len = b_len / half(2.0);
    half3 light_center = half3(float3(area_lights.data[idx].position));
    half3 light_to_vert = half3(vertex0) - light_center;
    half3 area_a_dir = normalize(area_width);
    half3 area_b_dir = normalize(area_height);
    half3 area_direction = half3(float3(area_lights.data[idx].direction));
    half3 pos_local_to_light = half3(dot(light_to_vert, area_a_dir), dot(light_to_vert, area_b_dir), dot(light_to_vert, -area_direction));
    half3 closest_point_local_to_light = half3(clamp(pos_local_to_light.x, -a_half_len, a_half_len), clamp(pos_local_to_light.y, -b_half_len, b_half_len), half(0.0));
    half dist = length(closest_point_local_to_light - pos_local_to_light);
    half light_length = max(half(0.0), dist);
    float param = float(light_length);
    float param_1 = area_lights.data[idx].inv_radius;
    float param_2 = area_lights.data[idx].attenuation;
    half light_attenuation_raw = get_omni_attenuation(param, param_1, param_2);
    half light_attenuation_ltc = light_attenuation_raw * (light_length * light_length);
    half shadow = half(1.0);
    bool _5683 = light_attenuation_raw > half(6.103515625e-05);
    bool _5690;
    if (_5683)
    {
        _5690 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5690 = _5683;
    }
    if (_5690)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _5701 = base_uv_rect;
        float2 _5703 = _5701.xy + texel_size;
        base_uv_rect.x = _5703.x;
        base_uv_rect.y = _5703.y;
        float4 _5710 = base_uv_rect;
        float2 _5712 = _5710.zw - (texel_size * 2.0);
        base_uv_rect.z = _5712.x;
        base_uv_rect.w = _5712.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _5765 = sc_use_light_soft_shadows(draw_call);
        bool _5772;
        if (_5765)
        {
            _5772 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5772 = _5765;
        }
        if (_5772)
        {
            float blocker_count = 0.0;
            float blocker_average = 0.0;
            float2 param_3 = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
            float r = (quick_hash(param_3) * 2.0) * 3.1415927410125732421875;
            float sr = sin(r);
            float cr = cos(r);
            float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
            float3 basis_normal = shadow_dir;
            float3 v0 = (abs(basis_normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
            float3 tangent_1 = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent_1, basis_normal));
            float z_norm = 1.0 - (shadow_len * inv_center_range);
            tangent_1 *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            bitangent *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent_1 * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _5888 = pos.z;
                float3 _5889 = pos;
                float2 _5892 = _5889.xy / float2(_5888);
                pos.x = _5892.x;
                pos.y = _5892.y;
                float3 _5897 = pos;
                float2 _5901 = (_5897.xy * 0.5) + float2(0.5);
                pos.x = _5901.x;
                pos.y = _5901.y;
                float3 _5908 = pos;
                float2 _5913 = uv_rect.xy + (_5908.xy * uv_rect.zw);
                pos.x = _5913.x;
                pos.y = _5913.y;
                float d = float4(shadow_atlas.sample(SAMPLER_LINEAR_CLAMP, pos.xy, level(0.0))).x;
                if (d > z_norm)
                {
                    blocker_average += d;
                    blocker_count += 1.0;
                }
            }
            if (blocker_count > 0.0)
            {
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                tangent_1 *= penumbra;
                bitangent *= penumbra;
                z_norm += (inv_center_range * area_lights.data[idx].shadow_bias);
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent_1 * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _6008 = pos_1.z;
                    float3 _6009 = pos_1;
                    float2 _6012 = _6009.xy / float2(_6008);
                    pos_1.x = _6012.x;
                    pos_1.y = _6012.y;
                    float3 _6017 = pos_1;
                    float2 _6021 = (_6017.xy * 0.5) + float2(0.5);
                    pos_1.x = _6021.x;
                    pos_1.y = _6021.y;
                    float3 _6028 = pos_1;
                    float2 _6033 = uv_rect_1.xy + (_6028.xy * uv_rect_1.zw);
                    pos_1.x = _6033.x;
                    pos_1.y = _6033.y;
                    float4 _6046 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _6049 = _6046;
                    _6049.z = _6046.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _6049.xy / _6049.z, _6046.z / _6049.z));
                }
                shadow /= half(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(half(1.0), shadow, half(area_lights.data[idx].shadow_opacity));
            }
            else
            {
                shadow = half(1.0);
            }
        }
        else
        {
            float4 uv_rect_2 = base_uv_rect;
            float3 shadow_sample = fast::normalize(shadow_dir + normal_bias);
            shadow_sample.z = 1.0 + abs(shadow_sample.z);
            float2 pos_2 = shadow_sample.xy / float2(shadow_sample.z);
            float depth = shadow_len - area_lights.data[idx].shadow_bias;
            depth *= inv_center_range;
            depth = 1.0 - depth;
            float param_4 = area_lights.data[idx].soft_shadow_scale / shadow_sample.z;
            float2 param_5 = pos_2;
            float4 param_6 = uv_rect_2;
            float2 param_7 = float2(0.0);
            float param_8 = depth;
            float param_9 = taa_frame_count;
            shadow = mix(half(1.0), sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), half(area_lights.data[idx].shadow_opacity));
        }
    }
    light_attenuation_ltc *= shadow;
    half light_attenuation = light_attenuation_raw * shadow;
    half3 color = half3(float3(area_lights.data[idx].color));
    float max_mipmap = area_lights.data[idx].cone_angle;
    half3 h_area_width = area_width / half3(half(2.0));
    half3 h_area_height = area_height / half3(half(2.0));
    spvUnsafeArray<float3, 4> points;
    points[0] = ((float3(area_lights.data[idx].position) - float3(h_area_width)) - float3(h_area_height)) - vertex0;
    points[1] = ((float3(area_lights.data[idx].position) + float3(h_area_width)) - float3(h_area_height)) - vertex0;
    points[2] = ((float3(area_lights.data[idx].position) + float3(h_area_width)) + float3(h_area_height)) - vertex0;
    points[3] = ((float3(area_lights.data[idx].position) - float3(h_area_width)) + float3(h_area_height)) - vertex0;
    float ltc_diffuse = 0.0;
    float3 ltc_diffuse_tex_color = float3(1.0);
    float ltc_specular = 0.0;
    float3 ltc_specular_tex_color = float3(1.0);
    float2 ltc_fresnel = float2(0.0);
    half3 fresnel_color = half3(half(0.0));
    float3 param_10 = float3(normal);
    float3 param_11 = float3(eye_vec);
    float3x3 param_12 = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    spvUnsafeArray<float3, 4> param_13 = points;
    float4 param_14 = area_lights.data[idx].projector_rect;
    float param_15 = max_mipmap;
    float param_16;
    float3 param_17;
    ltc_evaluate(param_10, param_11, param_12, param_13, param_14, param_15, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, param_16, param_17);
    ltc_diffuse = param_16;
    ltc_diffuse_tex_color = param_17;
    float3 param_18 = float3(normal);
    float3 param_19 = float3(eye_vec);
    float param_20 = float(roughness);
    spvUnsafeArray<float3, 4> param_21 = points;
    float4 param_22 = area_lights.data[idx].projector_rect;
    float param_23 = max_mipmap;
    float param_24;
    float2 param_25;
    float3 param_26;
    ltc_evaluate_specular(param_18, param_19, param_20, param_21, param_22, param_23, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ltc_lut1, ltc_lut1Smplr, ltc_lut2, ltc_lut2Smplr, param_24, param_25, param_26);
    ltc_specular = param_24;
    ltc_fresnel = param_25;
    ltc_specular_tex_color = param_26;
    half f90 = clamp(dot(f0, half3(half(16.5))), metallic, half(1.0));
    fresnel_color = (f0 * max(half(ltc_fresnel.x), half(0.0))) + ((half3(f90) - f0) * max(half(ltc_fresnel.y), half(0.0)));
    half specular_amount = half(area_lights.data[idx].specular_amount);
    half area = a_len * b_len;
    half cc_attenuation = half(1.0);
    if (metallic < half(1.0))
    {
        diffuse_light += ((((half3(ltc_diffuse_tex_color) * half(ltc_diffuse)) * color) * light_attenuation_ltc) * cc_attenuation);
    }
    half3 spec = ((half3(ltc_specular_tex_color) * half(ltc_specular)) * color) * fresnel_color;
    specular_light += (((spec * specular_amount) * light_attenuation_ltc) * cc_attenuation);
}

static inline __attribute__((always_inline))
float sc_packed_2(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_2;
}

static inline __attribute__((always_inline))
half sc_luminance_multiplier(constant DrawCall& draw_call)
{
    return half(sc_packed_2(draw_call));
}

static inline __attribute__((always_inline))
bool sc_float_color_dither(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 8u) != 0u;
}

static inline __attribute__((always_inline))
float3 float_color_dither_noise(thread const float2& p_pixel)
{
    return fract(float3(dot(float2(171.0, 231.0), p_pixel + float2(0.535000026226043701171875, 8.715000152587890625))) / float3(103.0, 71.0, 97.0));
}

static inline __attribute__((always_inline))
float3 float_color_dither(thread const float3& p_color, thread const float3& p_noise)
{
    float3 color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    float3 power = as_type<float3>(as_type<uint3>(fast::max(color, float3(6.103515625e-05))) & uint3(2139095040u));
    float3 step_size = power * float3(0.015625, 0.015625, 0.03125);
    return floor((color / step_size) + p_noise) * step_size;
}

static inline __attribute__((always_inline))
bool sc_use_material_debanding(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(11)) & 1u) != 0u;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh(draw_call) ? in.record_fade_interp : 0u;
    _3200 frag_to_light;
    bool needs_full_hit_unused;
    float2 streaming_uv_1;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float2 param = gl_FragCoord.xy;
        int2 param_1 = (*spvDescriptorSet1.scene_data_block).data.dither_origin;
        float threshold = fract(52.98291778564453125 * fract(dot(dither_pixel(param, param_1), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _7742;
        if ((record_fade & 128u) != 0u)
        {
            _7742 = threshold >= share;
        }
        else
        {
            _7742 = threshold < share;
        }
        if (_7742)
        {
            discard_fragment();
        }
    }
    bool front_facing = gl_FrontFacing;
    if ((uc_cull_mode(draw_call) == 2u) && (!front_facing))
    {
        discard_fragment();
    }
    else
    {
        if ((uc_cull_mode(draw_call) == 1u) && front_facing)
        {
            discard_fragment();
        }
    }
    float3 vertex0 = in.vertex_interp;
    float3 eye_offset = float3(0.0);
    float3 view_highp = -fast::normalize(in.vertex_interp);
    float3 albedo_highp = float3(1.0);
    float3 backlight_highp = float3(0.0);
    float4 transmittance_color_highp = float4(0.0, 0.0, 0.0, 1.0);
    float transmittance_depth_highp = 0.0;
    float transmittance_boost_highp = 0.0;
    float metallic_highp = 0.0;
    float specular_highp = 0.5;
    float3 emission_highp = float3(0.0);
    float emission_indirect = 1.0;
    float4 bake_output0 = float4(0.0);
    float4 bake_output1 = float4(0.0);
    float4 bake_output2 = float4(0.0);
    float4 bake_output3 = float4(0.0);
    float bake_output4 = 0.0;
    float transmission = 0.0;
    float ior = 0.0;
    float3 absorption = float3(0.0);
    float3 scattering = float3(0.0);
    float scattering_anisotropy = 0.0;
    float hair = 0.0;
    float3 hair_absorption = float3(-1.0);
    float2 hair_roughness = float2(0.300000011920928955078125);
    float roughness_highp = 1.0;
    float rim_highp = 0.0;
    float rim_tint_highp = 0.0;
    float clearcoat_highp = 0.0;
    float clearcoat_roughness_highp = 0.0;
    float3 specular_normal = float3(0.0);
    float anisotropy_highp = 0.0;
    float2 anisotropy_flow_highp = float2(1.0, 0.0);
    float4 fog_highp = float4(0.0);
    float ao_highp = 1.0;
    float ao_light_affect_highp = 0.0;
    float alpha_highp = 1.0;
    float3 binormal_highp = in.binormal_interp;
    float3 tangent_highp = in.tangent_interp;
    float3 normal_highp = in.normal_interp;
    if (!gl_FrontFacing)
    {
        normal_highp = -normal_highp;
    }
    float2 uv = in.uv_interp;
    float2 uv2 = in.uv2_interp;
    float normal_map_depth_highp = 1.0;
    float2 screen_uv = gl_FragCoord.xy * (*spvDescriptorSet1.scene_data_block).data.screen_pixel_size;
    float sss_strength_highp = 0.0;
    float4x4 inv_view_matrix = transpose(float4x4(float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0]), float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1]), float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 read_model_matrix = transpose(float4x4(float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[0]), float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[1]), float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float directional_shadow_offset = 0.0;
    float sun_shadow = 1.0;
    float3x3 model_normal_matrix;
    if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 16u) != 0u)
    {
        model_normal_matrix = transpose(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)));
    }
    else
    {
        model_normal_matrix = float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz);
    }
    float4x4 read_view_matrix = transpose(float4x4(float4((*spvDescriptorSet1.scene_data_block).data.view_matrix[0]), float4((*spvDescriptorSet1.scene_data_block).data.view_matrix[1]), float4((*spvDescriptorSet1.scene_data_block).data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float2 read_viewport_size = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    frag_to_light.m_light_tangent = in.m_strand_tangent;
    frag_to_light.m_hair_snow = 0.0;
    frag_to_light.m_hair_clump.x = 1.0;
    frag_to_light.m_hair_clump.y = 0.0;
    float param_2 = in.m_strand_seed;
    float param_3 = in.uv_interp.y;
    float3 param_4;
    float3 param_5;
    m_fibre_look(param_2, param_3, param_4, param_5, (*spvDescriptorSet3.material));
    float3 m_sigma = param_4;
    float3 m_mass = param_5;
    albedo_highp = m_mass;
    roughness_highp = (*spvDescriptorSet3.material).m_fibre_roughness.x;
    anisotropy_highp = 0.800000011920928955078125;
    anisotropy_flow_highp = float2(1.0, 0.0);
    hair = 1.0;
    hair_absorption = m_sigma;
    hair_roughness = (*spvDescriptorSet3.material).m_fibre_roughness;
    float m_coverage = 1.0;
    if (true)
    {
        float m_d = abs(in.m_strand_across) * in.m_strand_drawn_px;
        if (in.m_strand_half_px >= 0.5)
        {
            m_coverage = fast::clamp((in.m_strand_half_px - m_d) + 0.5, 0.0, 1.0);
        }
        else
        {
            m_coverage = fast::clamp(((2.0 * in.m_strand_half_px) / in.m_strand_drawn_px) * (1.0 - (m_d / in.m_strand_drawn_px)), 0.0, 1.0);
        }
    }
    if (false)
    {
        m_coverage *= (1.0 - (0.910000026226043701171875 * dot(sqrt(m_mass), float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875))));
    }
    if (false)
    {
        float m_noise = fract((52.98291778564453125 * fract(dot(gl_FragCoord.xy, float2(0.067110560834407806396484375, 0.005837149918079376220703125)))) + in.m_strand_seed);
        if (m_coverage <= m_noise)
        {
            discard_fragment();
        }
        m_coverage = 1.0;
    }
    frag_to_light.m_dom_world = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    if ((((*spvDescriptorSet3.material).m_dom_maps > 0) && true) && true)
    {
        float m_local_past = -1.0;
        for (int m_k = 0; m_k < 4; m_k++)
        {
            if (m_k >= (*spvDescriptorSet3.material).m_dom_maps)
            {
                break;
            }
            if (m_k == (*spvDescriptorSet3.material).m_dom_snow_slot)
            {
                continue;
            }
            if ((*spvDescriptorSet3.material).m_dom_slot[(m_k * 4) + 1].w > 0.5)
            {
                m_local_past = fast::max(m_local_past, in.m_dom_past[m_k]);
            }
            else
            {
                if (in.m_dom_past[m_k] >= 0.0)
                {
                    directional_shadow_offset = in.m_dom_past[m_k] + 0.004999999888241291046142578125;
                }
            }
        }
        if (m_local_past >= 0.0)
        {
            positional_shadow_offset = m_local_past + 0.004999999888241291046142578125;
        }
    }
    alpha_highp = m_coverage;
    half3 view = half3(view_highp);
    half3 albedo = half3(albedo_highp);
    half3 backlight = half3(backlight_highp);
    half4 transmittance_color = half4(transmittance_color_highp);
    half transmittance_depth = half(transmittance_depth_highp);
    half transmittance_boost = half(transmittance_boost_highp);
    half metallic = half(metallic_highp);
    half specular = half(specular_highp);
    half3 emission = half3(emission_highp);
    half roughness = half(roughness_highp);
    half rim = half(rim_highp);
    half rim_tint = half(rim_tint_highp);
    half clearcoat = half(clearcoat_highp);
    half clearcoat_roughness = half(clearcoat_roughness_highp);
    half anisotropy = half(anisotropy_highp);
    half2 anisotropy_flow = half2(anisotropy_flow_highp);
    half ao = half(ao_highp);
    half ao_light_affect = half(ao_light_affect_highp);
    half alpha = half(alpha_highp);
    half normal_map_depth = half(normal_map_depth_highp);
    half sss_strength = half(sss_strength_highp);
    half4 fog = half4(fog_highp);
    half3 binormal = half3(binormal_highp);
    half3 tangent = half3(tangent_highp);
    half3 normal = half3(normal_highp);
    half3 geo_normal = normalize(normal);
    if (sc_material_feedback(draw_call))
    {
        float2 streaming_uv = in.uv_interp;
        float2 uv_dx = dfdx(streaming_uv);
        float2 uv_dy = dfdy(streaming_uv);
        float px_sq = dot(uv_dx, uv_dx);
        float py_sq = dot(uv_dy, uv_dy);
        float min_sq = fast::min(px_sq, py_sq);
        float max_sq = fast::max(px_sq, py_sq);
        float lod_sq = fast::max(min_sq, max_sq / 256.0);
        uint required_mip = ~as_type<uint>(lod_sq);
        if (simd_max(required_mip) == required_mip)
        {
            uint material_feedback_index = (*spvDescriptorSet1.instances).data[draw_call.instance_index].material_feedback_index;
            uint _8266 = atomic_fetch_max_explicit((device atomic_uint*)&(*spvDescriptorSet1.material_feedback).data[material_feedback_index], required_mip, memory_order_relaxed);
        }
    }
    normal = geo_normal;
    if (anisotropy > half(0.0099945068359375))
    {
        half3x3 rot = half3x3(half3(tangent), half3(binormal), half3(normal));
        tangent = normalize(rot * half3(anisotropy_flow.x, anisotropy_flow.y, half(0.0)));
        binormal = normalize(rot * half3(-anisotropy_flow.y, anisotropy_flow.x, half(0.0)));
    }
    bool _8310 = !sc_disable_fog(draw_call);
    bool _8317;
    if (_8310)
    {
        _8317 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _8317 = _8310;
    }
    if (_8317)
    {
        float3 param_6 = vertex0;
        fog = fog_process(param_6, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog(draw_call))
    {
        float2 fog_uv = screen_uv;
        float2 param_7 = fog_uv;
        float param_8 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_7, param_8, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(float3(fog.xyz) * float(fog.w), 1.0 - float(fog.w));
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _8373 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _8373.x;
            res.y = _8373.y;
            res.z = _8373.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _8394 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _8394.x;
            res.y = _8394.y;
            res.z = _8394.z;
        }
        float opacity = 1.0 - res.w;
        float3 _8407;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _8407 = res.xyz / float3(opacity);
        }
        else
        {
            _8407 = float3(0.0);
        }
        fog = half4(half3(_8407), half(opacity));
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_9 = 8u;
    uint decal_count = sc_decals(param_9, draw_call);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _8451;
    float _8508;
    float _8522;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _8451 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _8451 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _8451;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _8493 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _8500;
        if (!_8493)
        {
            _8500 = any(uv_local > float3(1.0));
        }
        else
        {
            _8500 = _8493;
        }
        if (_8500)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _8508 = uv_local.y;
        }
        else
        {
            _8508 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _8522 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _8522 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _8508, _8522);
        if ((*spvDescriptorSet0.decals).data[decal_index].normal_fade > 0.0)
        {
            fade *= smoothstep((*spvDescriptorSet0.decals).data[decal_index].normal_fade, 1.0, (dot(float3(geo_normal), float3((*spvDescriptorSet0.decals).data[decal_index].normal)) * 0.5) + 0.5);
        }
        float2 ddx = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex_ddx, 0.0)).xz;
        float2 ddy = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex_ddy, 0.0)).xz;
        if (any((*spvDescriptorSet0.decals).data[decal_index].albedo_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps(draw_call))
            {
                decal_albedo = spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw));
            }
            else
            {
                decal_albedo = spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].albedo_rect.xy), level(0.0));
            }
            decal_albedo *= (*spvDescriptorSet0.decals).data[decal_index].modulate;
            decal_albedo.w *= fade;
            albedo = half3(mix(float3(albedo), decal_albedo.xyz, float3(decal_albedo.w * (*spvDescriptorSet0.decals).data[decal_index].albedo_mix)));
            if (any((*spvDescriptorSet0.decals).data[decal_index].normal_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps(draw_call))
                {
                    decal_normal = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].normal_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw)).xyz;
                }
                else
                {
                    decal_normal = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].normal_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].normal_rect.xy), level(0.0)).xyz;
                }
                float3 _8715 = decal_normal;
                float2 _8721 = (_8715.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _8721.x;
                decal_normal.y = _8721.y;
                decal_normal.z = sqrt(fast::max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
                decal_normal = ((*spvDescriptorSet0.decals).data[decal_index].normal_xform * decal_normal.xzy).xyz;
                normal = half3(fast::normalize(mix(float3(normal), decal_normal, float3(decal_albedo.w))));
            }
            if (any((*spvDescriptorSet0.decals).data[decal_index].orm_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps(draw_call))
                {
                    decal_orm = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].orm_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw)).xyz;
                }
                else
                {
                    decal_orm = spvDescriptorSet0.decal_atlas.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].orm_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].orm_rect.xy), level(0.0)).xyz;
                }
                ao = half(mix(float(ao), decal_orm.x, decal_albedo.w));
                roughness = half(mix(float(roughness), decal_orm.y, decal_albedo.w));
                metallic = half(mix(float(metallic), decal_orm.z, decal_albedo.w));
            }
        }
        if (any((*spvDescriptorSet0.decals).data[decal_index].emission_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps(draw_call))
            {
                emission += half3((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
            else
            {
                emission += half3((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), level(0.0)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
        }
    }
    if (sc_scene_roughness_limiter_enabled(draw_call))
    {
        float3 dn = float3(normal);
        float3 dndu = dfdx(dn);
        float3 dndv = dfdy(dn);
        half roughness2 = roughness * roughness;
        half variance = half((*spvDescriptorSet1.scene_data_block).data.roughness_limiter_amount) * half(dot(dndu, dndu) + dot(dndv, dndv));
        half kernelRoughness2 = min(half(2.0) * variance, half((*spvDescriptorSet1.scene_data_block).data.roughness_limiter_limit));
        half filteredRoughness2 = min(half(1.0), roughness2 + kernelRoughness2);
        roughness = sqrt(filteredRoughness2);
    }
    half3 indirect_specular_light = half3(half(0.0));
    half3 energy_compensation = half3(half(1.0));
    half3 direct_specular_light = half3(half(0.0));
    half3 diffuse_light = half3(half(0.0));
    half3 ambient_light = half3(half(0.0));
    emission *= half((*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization);
    half3 t_sq = tangent - (normal * dot(tangent, normal));
    if (dot(t_sq, t_sq) > half(9.9956989288330078125e-05))
    {
        tangent = normalize(t_sq);
        binormal = cross(normal, tangent);
    }
    half3 indirect_normal = normal;
    float _8989;
    if (false)
    {
        _8989 = 1.0;
    }
    else
    {
        float3 param_10 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
        float3 param_11 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
        _8989 = cloud_sky_light(param_10, param_11, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture);
    }
    float sky_light_clouds = _8989;
    bool _9032;
    if (true)
    {
        _9032 = sc_scene_use_reflection_cubemap(draw_call);
    }
    else
    {
        _9032 = true;
    }
    if (_9032)
    {
        half3 anisotropic_direction = (float(anisotropy) >= 0.0) ? binormal : tangent;
        half3 anisotropic_tangent = cross(anisotropic_direction, view);
        half3 anisotropic_normal = cross(anisotropic_tangent, anisotropic_direction);
        half3 bent_normal = normalize(mix(indirect_normal, anisotropic_normal, half3(abs(anisotropy) * clamp(half(5.0) * roughness, half(0.0), half(1.0)))));
        half3 ref_vec = reflect(-view, bent_normal);
        ref_vec = mix(ref_vec, bent_normal, half3(roughness * roughness));
        half horizon = min(half(1.0) + dot(ref_vec, indirect_normal), half(1.0));
        ref_vec = half3((*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(ref_vec));
        float lod = float(sqrt(roughness)) * 7.0;
        float3 param_12 = float3(ref_vec);
        float2 param_13 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_12, param_13);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = half3(fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
        indirect_specular_light *= (horizon * horizon);
    }
    if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 128u) != 0u)
    {
        uint index = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset;
        half4x4 _9156 = half4x4(half4(inv_view_matrix[0]), half4(inv_view_matrix[1]), half4(inv_view_matrix[2]), half4(inv_view_matrix[3]));
        half3 wnormal = half3x3(_9156[0].xyz, _9156[1].xyz, _9156[2].xyz) * indirect_normal;
        half norm = half((*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization);
        ambient_light += ((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[0].xyz) * half(0.8857421875)) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[1].xyz) * half(1.0224609375)) * wnormal.y) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[2].xyz) * half(1.0224609375)) * wnormal.z) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[3].xyz) * half(1.0224609375)) * wnormal.x) * norm);
        ambient_light += ((((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[4].xyz) * half(0.85791015625)) * wnormal.x) * wnormal.y) * norm);
        ambient_light += ((((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[5].xyz) * half(0.85791015625)) * wnormal.y) * wnormal.z) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[6].xyz) * half(0.2476806640625)) * (((half(3.0) * wnormal.z) * wnormal.z) - half(1.0))) * norm);
        ambient_light += ((((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[7].xyz) * half(0.85791015625)) * wnormal.x) * wnormal.z) * norm);
        ambient_light += (((half3((*spvDescriptorSet0.lightmap_captures).data[index].sh[8].xyz) * half(0.428955078125)) * ((wnormal.x * wnormal.x) - (wnormal.y * wnormal.y))) * norm);
    }
    else
    {
        if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u)
        {
            bool uses_sh = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 512u) != 0u;
            uint ofs = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset & 65535u;
            uint slice = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset >> uint(16);
            float2 _9363 = (uv2 * (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.zw) + (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.xy;
            float3 uvw;
            uvw.x = _9363.x;
            uvw.y = _9363.y;
            uvw.z = float(slice);
            if (uses_sh)
            {
                uvw.z *= 4.0;
                half3 lm_light_l0;
                half3 lm_light_l1n1;
                half3 lm_light_l1_0;
                half3 lm_light_l1p1;
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_14 = uvw + float3(0.0);
                    float2 param_15 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _9400 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_14, param_15, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l0 = half3(_9400.xyz);
                    float3 param_16 = uvw + float3(0.0, 0.0, 1.0);
                    float2 param_17 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _9413 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_16, param_17, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1n1 = half3((_9413.xyz - float3(0.5)) * 2.0);
                    float3 param_18 = uvw + float3(0.0, 0.0, 2.0);
                    float2 param_19 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _9430 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_18, param_19, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1_0 = half3((_9430.xyz - float3(0.5)) * 2.0);
                    float3 param_20 = uvw + float3(0.0, 0.0, 3.0);
                    float2 param_21 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _9446 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_20, param_21, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1p1 = half3((_9446.xyz - float3(0.5)) * 2.0);
                }
                else
                {
                    float3 _9458 = uvw + float3(0.0);
                    lm_light_l0 = half3(spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _9458.xy, uint(rint(_9458.z)), level(0.0)).xyz);
                    float3 _9468 = uvw + float3(0.0, 0.0, 1.0);
                    lm_light_l1n1 = half3((spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _9468.xy, uint(rint(_9468.z)), level(0.0)).xyz - float3(0.5)) * 2.0);
                    float3 _9480 = uvw + float3(0.0, 0.0, 2.0);
                    lm_light_l1_0 = half3((spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _9480.xy, uint(rint(_9480.z)), level(0.0)).xyz - float3(0.5)) * 2.0);
                    float3 _9492 = uvw + float3(0.0, 0.0, 3.0);
                    lm_light_l1p1 = half3((spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _9492.xy, uint(rint(_9492.z)), level(0.0)).xyz - float3(0.5)) * 2.0);
                }
                half3 n = half3(fast::normalize((*spvDescriptorSet0.lightmaps).data[ofs].normal_xform * float3(indirect_normal)));
                half exposure_normalization = half((*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                ambient_light += (lm_light_l0 * exposure_normalization);
                ambient_light += ((((lm_light_l1n1 * n.y) * lm_light_l0) * exposure_normalization) * half(4.0));
                ambient_light += ((((lm_light_l1_0 * n.z) * lm_light_l0) * exposure_normalization) * half(4.0));
                ambient_light += ((((lm_light_l1p1 * n.x) * lm_light_l0) * exposure_normalization) * half(4.0));
            }
            else
            {
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_22 = uvw;
                    float2 param_23 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _9564 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_22, param_23, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    ambient_light += half3(_9564.xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
                else
                {
                    ambient_light += half3(spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw.xy, uint(rint(uvw.z)), level(0.0)).xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
            }
        }
    }
    if (sc_use_ssao(draw_call))
    {
        float2 param_24 = screen_uv;
        half ssao = half(spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_24, (*spvDescriptorSet1.scene_data_block))).x);
        ao = min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, max(ao_light_affect, half((*spvDescriptorSet1.scene_data_block).data.ssao_light_affect)), half((*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect));
    }
    uint param_25 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_25, draw_call);
    if (reflection_probe_count > 0u)
    {
        half4 reflection_accum = half4(half(0.0));
        half4 ambient_accum = half4(half(0.0));
        half3 anisotropic_direction_1 = (float(anisotropy) >= 0.0) ? binormal : tangent;
        half3 anisotropic_tangent_1 = cross(anisotropic_direction_1, view);
        half3 anisotropic_normal_1 = cross(anisotropic_tangent_1, anisotropic_direction_1);
        half3 bent_normal_1 = normalize(mix(normal, anisotropic_normal_1, half3(abs(anisotropy) * clamp(half(5.0) * roughness, half(0.0), half(1.0)))));
        half3 ref_vec_1 = normalize(reflect(-view, bent_normal_1));
        ref_vec_1 = mix(ref_vec_1, bent_normal_1, half3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _9689;
        for (uint i_1 = 0u; i_1 < reflection_probe_count; i_1++)
        {
            if (i_1 > 3u)
            {
                _9689 = (reflection_indices.y >> ((i_1 - 4u) * 8u)) & 255u;
            }
            else
            {
                _9689 = (reflection_indices.x >> (i_1 * 8u)) & 255u;
            }
            uint reflection_index = _9689;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _9714 = reflection_accum.w >= half(1.0);
            bool _9720;
            if (_9714)
            {
                _9720 = ambient_accum.w >= half(1.0);
            }
            else
            {
                _9720 = _9714;
            }
            if (_9720)
            {
                break;
            }
            uint param_26 = reflection_index;
            float3 param_27 = vertex0;
            half3 param_28 = ref_vec_1;
            half3 param_29 = normal;
            half param_30 = roughness;
            half3 param_31 = ambient_light;
            half4 param_32 = ambient_accum;
            half4 param_33 = reflection_accum;
            reflection_process(param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            ambient_accum = param_32;
            reflection_accum = param_33;
        }
        if (ambient_accum.w < half(1.0))
        {
            half _9752 = ambient_accum.w;
            half4 _9755 = ambient_accum;
            half3 _9757 = (ambient_light * (half(1.0) - _9752)) + _9755.xyz;
            ambient_accum.x = _9757.x;
            ambient_accum.y = _9757.y;
            ambient_accum.z = _9757.z;
        }
        if (reflection_accum.w < half(1.0))
        {
            half _9771 = reflection_accum.w;
            half4 _9774 = reflection_accum;
            half3 _9776 = (indirect_specular_light * (half(1.0) - _9771)) + _9774.xyz;
            reflection_accum.x = _9776.x;
            reflection_accum.y = _9776.y;
            reflection_accum.z = _9776.z;
        }
        if (reflection_accum.w > half(0.0))
        {
            indirect_specular_light = reflection_accum.xyz;
        }
    }
    ambient_light *= ao;
    half specular_occlusion = (((ambient_light.x * half(0.2998046875)) + (ambient_light.y * half(0.58984375))) + (ambient_light.z * half(0.1099853515625))) * half(2.0);
    specular_occlusion = min(specular_occlusion * half(4.0), half(1.0));
    half reflective_f = (half(1.0) - roughness) * metallic;
    specular_occlusion = max(min((reflective_f * specular_occlusion) * half(10.0), half(1.0)), specular_occlusion);
    indirect_specular_light *= specular_occlusion;
    ambient_light *= albedo;
    ao = mix(half(1.0), ao, ao_light_affect);
    half param_34 = metallic;
    half param_35 = specular;
    half3 param_36 = albedo;
    half3 f0 = F0(param_34, param_35, param_36);
    if (true)
    {
        half4 r = (half4(half(-1.0), half(-0.027496337890625), half(-0.57177734375), half(0.0219879150390625)) * roughness) + half4(half(1.0), half(0.04248046875), half(1.0390625), half(-0.03997802734375));
        half ndotv = clamp(dot(normal, view), half(0.0), half(1.0));
        half a004 = (min(r.x * r.x, exp2(half(-9.2734375) * ndotv)) * r.x) + r.y;
        half2 env = (half2(half(-1.0390625), half(1.0390625)) * a004) + r.zw;
        energy_compensation = half3(half(1.0)) + (f0 * ((half(1.0) / (env.x + env.y)) - half(1.0)));
        indirect_specular_light *= (energy_compensation * ((f0 * env.x) + half3(env.y * clamp(half(50.0) * f0.y, metallic, half(1.0)))));
    }
    uint param_37 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_37, draw_call);
    if (directional_lights_count > 0u)
    {
        half shadowmask = half(1.0);
        uint shadowmask_mode = 0u;
        if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u)
        {
            uint ofs_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset & 65535u;
            shadowmask_mode = (*spvDescriptorSet0.lightmaps).data[ofs_1].flags;
            if (shadowmask_mode != 0u)
            {
                uint slice_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset >> uint(16);
                float2 scaled_uv = (uv2 * (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.zw) + (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.xy;
                float3 uvw_1 = float3(scaled_uv, float(slice_1));
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_38 = uvw_1;
                    float2 param_39 = (*spvDescriptorSet0.lightmaps).data[ofs_1].light_texture_size;
                    float4 _9987 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[8u + ofs_1], param_38, param_39, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    shadowmask = half(_9987.x);
                }
                else
                {
                    shadowmask = half(spvDescriptorSet1.lightmap_textures[8u + ofs_1].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw_1.xy, uint(rint(uvw_1.z)), level(0.0)).x);
                }
            }
        }
        spvUnsafeArray<half, 8> shadows;
        if (shadowmask_mode != 3u)
        {
            float4 pssm_coord;
            float blur_factor;
            half pssm_blend;
            float blur_factor2;
            for (uint i_2 = 0u; i_2 < directional_lights_count; i_2++)
            {
                if (!(((*spvDescriptorSet0.directional_lights).data[i_2].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
                {
                    continue;
                }
                bool _10030 = (*spvDescriptorSet0.directional_lights).data[i_2].bake_mode == 1u;
                bool _10039;
                if (_10030)
                {
                    _10039 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
                }
                else
                {
                    _10039 = _10030;
                }
                if (_10039)
                {
                    continue;
                }
                half shadow = half(1.0);
                if ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_opacity > 0.001000000047497451305389404296875)
                {
                    float depth_z = -vertex0.z;
                    half3 light_dir = half3(float3((*spvDescriptorSet0.directional_lights).data[i_2].direction));
                    half3 base_normal_bias = geo_normal * (half(1.0) - max(half(0.0), dot(light_dir, -geo_normal)));
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                    {
                        float4 v = float4(vertex0, 1.0);
                        half3 normal_bias = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.x);
                        normal_bias -= (light_dir * dot(light_dir, normal_bias));
                        normal_bias += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.x + directional_shadow_offset));
                        float4 _10107 = v;
                        float3 _10109 = _10107.xyz + float3(normal_bias);
                        v.x = _10109.x;
                        v.y = _10109.y;
                        v.z = _10109.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix1 * v;
                        blur_factor = 1.0;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                        {
                            float4 v_1 = float4(vertex0, 1.0);
                            half3 normal_bias_1 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y);
                            normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                            normal_bias_1 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _10164 = v_1;
                            float3 _10166 = _10164.xyz + float3(normal_bias_1);
                            v_1.x = _10166.x;
                            v_1.y = _10166.y;
                            v_1.z = _10166.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_1;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                            {
                                float4 v_2 = float4(vertex0, 1.0);
                                half3 normal_bias_2 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z);
                                normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                                normal_bias_2 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _10225 = v_2;
                                float3 _10227 = _10225.xyz + float3(normal_bias_2);
                                v_2.x = _10227.x;
                                v_2.y = _10227.y;
                                v_2.z = _10227.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_2;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                float4 v_3 = float4(vertex0, 1.0);
                                half3 normal_bias_3 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w);
                                normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                                normal_bias_3 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                float4 _10279 = v_3;
                                float3 _10281 = _10279.xyz + float3(normal_bias_3);
                                v_3.x = _10281.x;
                                v_3.y = _10281.y;
                                v_3.z = _10281.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_3;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    uint param_40 = i_2;
                    bool blend_split = sc_directional_light_blend_split(param_40, draw_call);
                    float blend_split_weight = float(blend_split);
                    float2 param_41 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                    float4 param_42 = pssm_coord;
                    float param_43 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_41, param_42, param_43, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    if (blend_split)
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                        {
                            float4 v_4 = float4(vertex0, 1.0);
                            half3 normal_bias_4 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y);
                            normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                            normal_bias_4 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _10376 = v_4;
                            float3 _10378 = _10376.xyz + float3(normal_bias_4);
                            v_4.x = _10378.x;
                            v_4.y = _10378.y;
                            v_4.z = _10378.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_4;
                            pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x, depth_z));
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                            {
                                float4 v_5 = float4(vertex0, 1.0);
                                half3 normal_bias_5 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z);
                                normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                                normal_bias_5 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _10454 = v_5;
                                float3 _10456 = _10454.xyz + float3(normal_bias_5);
                                v_5.x = _10456.x;
                                v_5.y = _10456.y;
                                v_5.z = _10456.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_5;
                                pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y, depth_z));
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                                {
                                    float4 v_6 = float4(vertex0, 1.0);
                                    half3 normal_bias_6 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w);
                                    normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                    normal_bias_6 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                    float4 _10529 = v_6;
                                    float3 _10531 = _10529.xyz + float3(normal_bias_6);
                                    v_6.x = _10531.x;
                                    v_6.y = _10531.y;
                                    v_6.z = _10531.z;
                                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_6;
                                    pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z, depth_z));
                                    blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                                }
                                else
                                {
                                    pssm_blend = half(0.0);
                                    blur_factor2 = 1.0;
                                }
                            }
                        }
                        pssm_coord /= float4(pssm_coord.w);
                        float2 param_44 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                        float4 param_45 = pssm_coord;
                        float param_46 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                        half shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_44, param_45, param_46, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                        shadow = mix(shadow, shadow2, pssm_blend);
                    }
                    if (shadowmask_mode == 1u)
                    {
                        shadow = mix(shadow, shadowmask, half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z)));
                    }
                    else
                    {
                        if (shadowmask_mode == 2u)
                        {
                            shadow = shadowmask * mix(shadow, half(1.0), half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z)));
                        }
                        else
                        {
                            shadow = mix(shadow, half(1.0), half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z)));
                        }
                    }
                }
                if (i_2 == 0u)
                {
                    shadow *= half(sun_shadow);
                    if (sc_use_screen_space_shadows(draw_call))
                    {
                        half contact_shadow = half(spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x);
                        shadow *= contact_shadow;
                    }
                }
                shadows[i_2] = shadow;
            }
        }
        else
        {
            shadows[0] = shadowmask;
        }
        uint param_47 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_47, draw_call);
        float _10740;
        for (uint i_3 = 0u; i_3 < directional_lights_count_1; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _10712 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _10721;
            if (_10712)
            {
                _10721 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _10721 = _10712;
            }
            if (_10721)
            {
                continue;
            }
            half shadow_1 = half(1.0);
            shadow_1 = mix(half(1.0), shadows[i_3], half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity));
            half param_48 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows(draw_call))
            {
                _10740 = (*spvDescriptorSet0.directional_lights).data[i_3].size;
            }
            else
            {
                _10740 = 0.0;
            }
            float size_A = _10740;
            uint param_49 = i_3;
            float3 param_50 = vertex0;
            uint param_51 = i_3;
            float3 param_52 = vertex0;
            uint param_53 = i_3;
            float3 param_54 = vertex0;
            half3 param_55 = normal;
            half3 param_56 = half3(float3((*spvDescriptorSet0.directional_lights).data[i_3].direction));
            half3 param_57 = view;
            half param_58 = min(half(size_A), half(65504.0));
            half3 param_59 = half3((((float3((*spvDescriptorSet0.directional_lights).data[i_3].color) * (*spvDescriptorSet0.directional_lights).data[i_3].energy) * tint) * directional_cloud_projector(param_49, param_50, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_51, param_52, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_53, param_54, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b)));
            bool param_60 = true;
            half param_61 = shadow_1;
            half3 param_62 = f0;
            half param_63 = roughness;
            half param_64 = metallic;
            half param_65 = half((*spvDescriptorSet0.directional_lights).data[i_3].specular);
            half3 param_66 = albedo;
            half param_67 = alpha;
            float2 param_68 = screen_uv;
            half3 param_69 = energy_compensation;
            half3 param_70 = binormal;
            half3 param_71 = tangent;
            half param_72 = anisotropy;
            half3 param_73 = diffuse_light;
            half3 param_74 = direct_specular_light;
            light_compute(param_55, param_56, param_57, param_58, param_59, param_60, param_61, param_62, param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, param_71, param_72, param_73, param_74, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet3.material), (*spvDescriptorSet1.instances), frag_to_light, in.m_dom_trans);
            alpha = param_67;
            diffuse_light = param_73;
            direct_specular_light = param_74;
        }
    }
    uint param_75 = 8u;
    uint omni_light_count = sc_omni_lights(param_75, draw_call);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _10849;
    for (uint i_4 = 0u; i_4 < omni_light_count; i_4++)
    {
        if (i_4 > 3u)
        {
            _10849 = (omni_indices.y >> ((i_4 - 4u) * 8u)) & 255u;
        }
        else
        {
            _10849 = (omni_indices.x >> (i_4 * 8u)) & 255u;
        }
        uint light_index = _10849;
        if ((i_4 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_76 = light_index;
        float3 param_77 = vertex0;
        half3 param_78 = view;
        half3 param_79 = normal;
        float3 param_80 = vertex_ddx;
        float3 param_81 = vertex_ddy;
        half3 param_82 = f0;
        half param_83 = roughness;
        half param_84 = metallic;
        float param_85 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_86 = albedo;
        half param_87 = alpha;
        float2 param_88 = screen_uv;
        half3 param_89 = energy_compensation;
        half3 param_90 = binormal;
        half3 param_91 = tangent;
        half param_92 = anisotropy;
        half3 param_93 = diffuse_light;
        half3 param_94 = direct_specular_light;
        light_process_omni(param_76, param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, param_85, param_86, param_87, param_88, param_89, param_90, param_91, param_92, param_93, param_94, positional_shadow_offset, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, (*spvDescriptorSet3.material), (*spvDescriptorSet1.instances), frag_to_light, in.m_dom_trans, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_87;
        diffuse_light = param_93;
        direct_specular_light = param_94;
    }
    uint param_95 = 8u;
    uint spot_light_count = sc_spot_lights(param_95, draw_call);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _10940;
    for (uint i_5 = 0u; i_5 < spot_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _10940 = (spot_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _10940 = (spot_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index_1 = _10940;
        if ((i_5 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_96 = light_index_1;
        float3 param_97 = vertex0;
        half3 param_98 = view;
        half3 param_99 = normal;
        float3 param_100 = vertex_ddx;
        float3 param_101 = vertex_ddy;
        half3 param_102 = f0;
        half param_103 = roughness;
        half param_104 = metallic;
        float param_105 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_106 = albedo;
        half param_107 = alpha;
        float2 param_108 = screen_uv;
        half3 param_109 = energy_compensation;
        half3 param_110 = binormal;
        half3 param_111 = tangent;
        half param_112 = anisotropy;
        half3 param_113 = diffuse_light;
        half3 param_114 = direct_specular_light;
        light_process_spot(param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, positional_shadow_offset, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, (*spvDescriptorSet3.material), (*spvDescriptorSet1.instances), frag_to_light, in.m_dom_trans, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_107;
        diffuse_light = param_113;
        direct_specular_light = param_114;
    }
    uint param_115 = 8u;
    uint area_light_count = sc_area_lights(param_115, draw_call);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _11031;
    for (uint i_6 = 0u; i_6 < area_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _11031 = (area_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _11031 = (area_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_2 = _11031;
        if ((i_6 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_116 = light_index_2;
        float3 param_117 = vertex0;
        half3 param_118 = view;
        half3 param_119 = normal;
        float3 param_120 = vertex_ddx;
        float3 param_121 = vertex_ddy;
        half3 param_122 = f0;
        half param_123 = roughness;
        half param_124 = metallic;
        float param_125 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_126 = albedo;
        half param_127 = alpha;
        float2 param_128 = screen_uv;
        half3 param_129 = energy_compensation;
        half3 param_130 = binormal;
        half3 param_131 = tangent;
        half param_132 = anisotropy;
        half3 param_133 = diffuse_light;
        half3 param_134 = direct_specular_light;
        light_process_area(param_116, param_117, param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_127;
        diffuse_light = param_133;
        direct_specular_light = param_134;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (half(1.0) - metallic);
    ambient_light *= (half(1.0) - metallic);
    half4 out_color = half4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    half4 _11134 = out_color;
    half3 _11141 = mix(_11134.xyz, fog.xyz, half3(fog.w));
    out_color.x = _11141.x;
    out_color.y = _11141.y;
    out_color.z = _11141.z;
    half4 _11148 = out_color;
    half3 _11152 = _11148.xyz / half3(sc_luminance_multiplier(draw_call));
    out_color.x = _11152.x;
    out_color.y = _11152.y;
    out_color.z = _11152.z;
    out.frag_color = float4(out_color);
    if (sc_float_color_dither(draw_call))
    {
        float2 param_135 = gl_FragCoord.xy;
        float3 param_136 = out.frag_color.xyz;
        float3 param_137 = float_color_dither_noise(param_135);
        float3 _11174 = float_color_dither(param_136, param_137);
        out.frag_color.x = _11174.x;
        out.frag_color.y = _11174.y;
        out.frag_color.z = _11174.z;
    }
    else
    {
        if (sc_use_material_debanding(draw_call))
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _11201 = out.frag_color;
            float3 _11203 = _11201.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _11203.x;
            out.frag_color.y = _11203.y;
            out.frag_color.z = _11203.z;
        }
    }
    return out;
}

