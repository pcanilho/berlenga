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

// Implementation of the GLSL mod() function, which is slightly different than Metal fmod()
template<typename Tx, typename Ty>
inline Tx mod(Tx x, Ty y)
{
    return x - y * floor(x / y);
}

// Implementation of the GLSL radians() function
template<typename T>
inline T radians(T d)
{
    return d * T(0.01745329251);
}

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

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct MaterialUniforms
{
    float4 m_albedo;
    int2 m_albedo_texture_size;
    float m_point_size;
    float m_roughness;
    float4 m_metallic_texture_channel;
    float m_specular;
    float m_metallic;
    float m_snow_amount;
    float m_snow_max_slope;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    float m_normal_scale;
    float3 m_uv1_scale;
    float3 m_uv1_offset;
    float3 m_uv2_scale;
    packed_float3 m_uv2_offset;
    uint m_weather_rain_rect;
    uint m_weather_rain_lies;
    uint m_weather_precip_phase;
    uint m_weather_warm_nose;
    uint m_weather_rain_fallback;
    float3 m_lichen_crust_color;
    float3 m_lichen_leafy_color;
    packed_float3 m_lichen_orange_color;
    float m_lichen_leafy_share;
    float m_lichen_orange_share;
    char _m28_pad[12];
    packed_float3 m_bark_wood_color;
    float m_bark_stripped_age;
    float m_wood_spiral;
    float2 m_bark_scan_scale;
    float m_bark_scan_strength;
    float2 m_wood_scan_scale;
    float m_wood_scan_strength;
    uint m_fire_char_rect;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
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
    float pad[2];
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

constant uint _862 = {};

struct spvDescriptorSetBuffer0
{
    sampler shadow_sampler [[id(0)]];
    const device OmniLights* __restrict omni_lights [[id(1)]];
    const device SpotLights* __restrict spot_lights [[id(2)]];
    const device AreaLights* __restrict area_lights [[id(3)]];
    const device ReflectionProbeData* __restrict reflections [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    const device Lightmaps* __restrict lightmaps [[id(6)]];
    const device LightmapCaptures* __restrict lightmap_captures [[id(7)]];
    texture2d<float> decal_atlas [[id(8)]];
    texture2d<float> decal_atlas_srgb [[id(9)]];
    const device Decals* __restrict decals [[id(10)]];
    const device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(11)]];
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
    const device InstanceDataBuffer* __restrict instances [[id(1)]];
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
    texture3d<float> volumetric_fog_texture [[id(38)]];
    texture2d_array<float> volumetric_fog_noise [[id(39)]];
    texture2d<float> ao_buffer [[id(40)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(41)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(42)]];
    constant void* _m43_pad [[id(43)]];
    const device PageFeedbackBuffer* __restrict page_feedback_buffer [[id(44)]];
    texture2d<float> screen_space_shadow [[id(45)]];
};

struct spvDescriptorSetBuffer2
{
    const device Transforms* __restrict transforms [[id(0)]];
    const device InstanceStates* __restrict instance_states [[id(1)]];
    const device AssemblyParts* __restrict assembly_parts [[id(2)]];
};

struct spvDescriptorSetBuffer3
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_texture_albedo [[id(1)]];
    texture2d<float> m_texture_metallic [[id(2)]];
    texture2d<float> m_texture_roughness [[id(3)]];
    texture2d<float> m_snow_map [[id(4)]];
    texture2d<float> m_snow_catch_map [[id(5)]];
    texture2d<float> m_snow_world_map [[id(6)]];
    texture2d<float> m_texture_normal [[id(7)]];
    texture2d<float> m_weather_rain_map [[id(8)]];
    texture2d<float> m_lichen_map [[id(9)]];
    texture2d<float> m_bark_scan [[id(10)]];
    texture2d<float> m_wood_scan [[id(11)]];
    texture2d<float> m_fire_state_map [[id(12)]];
};

constant spvUnsafeArray<float, 16> _1840 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float4 color_interp [[user(locn2)]];
    float2 uv_interp [[user(locn3)]];
    float2 uv2_interp [[user(locn4)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float2 m_bark_scan_off [[user(locn15)]];
    float m_bark_tree_y [[user(locn16)]];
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
uint uc_cull_mode(constant DrawCall& draw_call)
{
    return (draw_call.uc_packed_0 >> uint(0)) & 3u;
}

static inline __attribute__((always_inline))
uint sc_packed_3(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_camera_cutout_off(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 32u) != 0u;
}

static inline __attribute__((always_inline))
float m_camera_cutout_weight(thread const float3& m_p_world, thread const float3& m_p_target, thread const float3& m_p_axis, thread const float& m_p_radius, thread const float& m_p_floor)
{
    float3 m_q = m_p_world - m_p_target;
    float m_rel = dot(m_q, m_p_axis);
    float m_d = length(m_q - (m_p_axis * m_rel));
    return ((1.0 - smoothstep(0.699999988079071044921875 * m_p_radius, m_p_radius, m_d)) * (1.0 - smoothstep(-1.5, -0.5, m_rel))) * smoothstep(m_p_floor, m_p_floor + 0.300000011920928955078125, m_p_world.y);
}

static inline __attribute__((always_inline))
bool m_camera_cutout_discard(thread const float3& m_p_world, thread const float4x4& m_p_inv_view, thread const float4x4& m_p_projection, thread const float2& m_p_frag, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    bool _1756;
    if (!false)
    {
        _1756 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _1756 = false;
    }
    if (_1756)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1780;
    if (m_p_projection[3].w == 1.0)
    {
        _1780 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1780 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1780;
    float3 param = m_p_world;
    float3 param_1 = m_target;
    float3 param_2 = fast::normalize(m_axis);
    float param_3 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout])[3u];
    float param_4 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout_floor])[0u];
    float m_w = m_camera_cutout_weight(param, param_1, param_2, param_3, param_4);
    if (m_w <= 0.0)
    {
        return false;
    }
    int2 m_b = int2(m_p_frag) & int2(3);
    return m_w > ((_1840[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _1895 = any(m_uv < float2(0.0));
    bool _1902;
    if (!_1895)
    {
        _1902 = any(m_uv > float2(1.0));
    }
    else
    {
        _1902 = _1895;
    }
    if (_1902)
    {
        return float4(0.0);
    }
    float4 m_s = m_fire_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    return float4(m_s.x, m_s.y, (m_s.z * m_s.z) * 32.0, (m_s.w * m_s.w) * 48.0);
}

static inline __attribute__((always_inline))
float3 m_fire_glow_color(thread const float& m_g)
{
    return float3(1.0, 0.319999992847442626953125 * m_g, (0.0599999986588954925537109375 * m_g) * m_g) * m_g;
}

static inline __attribute__((always_inline))
float4 m_weather_rain_sample(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_rain_map)
{
    bool _3336 = ((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0;
    bool _3348;
    if (!_3336)
    {
        _3348 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_rain_lies])[0u]) != 0u);
    }
    else
    {
        _3348 = _3336;
    }
    if (_3348)
    {
        return float4(0.0);
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_rain_map.get_width(), m_weather_rain_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_rain_rect].xy) / global_shader_uniforms.data[material.m_weather_rain_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return m_weather_rain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
}

static inline __attribute__((always_inline))
float m_weather_glaze_apply(thread const float& m_p_mm, thread const float& m_p_porosity, thread const float& m_p_metallic, thread float3& m_r_albedo, thread float& m_r_roughness, thread float& m_r_specular)
{
    float m_cover = smoothstep(0.0, 1.0, m_p_mm);
    if (m_cover <= 0.0)
    {
        return 0.0;
    }
    m_r_albedo = mix(m_r_albedo, (m_r_albedo * 0.52499997615814208984375) / (float3(1.0) - (m_r_albedo * 0.4749999940395355224609375)), float3((m_cover * (1.0 - m_p_metallic)) * smoothstep(0.0, 0.5, m_p_porosity)));
    m_r_roughness = mix(m_r_roughness, 0.0599999986588954925537109375, m_cover);
    m_r_specular = mix(m_r_specular, 0.2249999940395355224609375, m_cover);
    return m_cover * smoothstep(0.5, 6.0, m_p_mm);
}

static inline __attribute__((always_inline))
float4 m_snow_map_bspline(texture2d<float> m_p_map, thread const float2& m_p_uv, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float2 m_size = float2(int2(m_p_map.get_width(), m_p_map.get_height()));
    float2 m_st = (m_p_uv * m_size) - float2(0.5);
    float2 m_i = floor(m_st);
    float2 m_f = m_st - m_i;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w0 = (((float2(1.0) - (m_f * 3.0)) + (m_f2 * 3.0)) - m_f3) / float2(6.0);
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w2 = (((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g0 = m_w0 + m_w1;
    float2 m_g1 = m_w2 + m_w3;
    float2 m_half_texel = float2(0.5) / m_size;
    float2 m_t0 = fast::clamp((((m_i + float2(0.5)) - float2(1.0)) + (m_w1 / m_g0)) / m_size, m_half_texel, float2(1.0) - m_half_texel);
    float2 m_t1 = fast::clamp((((m_i + float2(0.5)) + float2(1.0)) + (m_w3 / m_g1)) / m_size, m_half_texel, float2(1.0) - m_half_texel);
    return (((m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_t0, level(0.0)) * m_g0.x) + (m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t1.x, m_t0.y), level(0.0)) * m_g1.x)) * m_g0.y) + (((m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t0.x, m_t1.y), level(0.0)) * m_g0.x) + (m_p_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_t1, level(0.0)) * m_g1.x)) * m_g1.y);
}

static inline __attribute__((always_inline))
float m_snow_value_noise(thread const float3& m_p_p)
{
    float3 m_i = floor(m_p_p);
    float3 m_f = fract(m_p_p);
    m_f = (m_f * m_f) * (float3(3.0) - (m_f * 2.0));
    float2 m_o = float2(0.0, 1.0);
    float m_a = fract(sin(dot(m_i, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_b = fract(sin(dot(m_i + m_o.yxx, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_c = fract(sin(dot(m_i + m_o.xyx, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_d = fract(sin(dot(m_i + m_o.yyx, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_e = fract(sin(dot(m_i + m_o.xxy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_g = fract(sin(dot(m_i + m_o.yxy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_k = fract(sin(dot(m_i + m_o.xyy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    float m_l = fract(sin(dot(m_i + m_o.yyy, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    return mix(mix(mix(m_a, m_b, m_f.x), mix(m_c, m_d, m_f.x), m_f.y), mix(mix(m_e, m_g, m_f.x), mix(m_k, m_l, m_f.x), m_f.y), m_f.z);
}

static inline __attribute__((always_inline))
float m_snow_subgrid(thread const float3& m_p_pos, thread const float& m_p_cell)
{
    float m_w0 = fast::clamp(2.0 - (9.0 / m_p_cell), 0.0, 1.0);
    float m_w1 = fast::clamp(2.0 - (3.5 / m_p_cell), 0.0, 1.0);
    float m_w2 = fast::clamp(2.0 - (1.2999999523162841796875 / m_p_cell), 0.0, 1.0);
    float3 param = m_p_pos / float3(9.0);
    float3 param_1 = (m_p_pos / float3(3.5)) + float3(17.0);
    float3 param_2 = (m_p_pos / float3(1.2999999523162841796875)) + float3(5.0);
    float m_n = (((0.550000011920928955078125 * m_w0) * (m_snow_value_noise(param) - 0.5)) + ((0.300000011920928955078125 * m_w1) * (m_snow_value_noise(param_1) - 0.5))) + ((0.1500000059604644775390625 * m_w2) * (m_snow_value_noise(param_2) - 0.5));
    float m_z = fast::clamp(m_n / 0.1500000059604644775390625, -3.0, 3.0);
    float3 param_3 = (m_p_pos / float3(1.10000002384185791015625)) + float3(3.0);
    float3 param_4 = (m_p_pos / float3(0.449999988079071044921875)) + float3(9.0);
    float m_m = (0.60000002384185791015625 * m_snow_value_noise(param_3)) + (0.4000000059604644775390625 * m_snow_value_noise(param_4));
    float m_zf = fast::clamp((m_m - 0.5) / 0.17000000178813934326171875, -3.0, 3.0);
    float m_kept = length(float3(0.550000011920928955078125 * m_w0, 0.300000011920928955078125 * m_w1, 0.1500000059604644775390625 * m_w2)) / 0.64420497417449951171875;
    return exp((((0.4699999988079071044921875 * m_z) + (0.5 * m_zf)) - ((0.5 * (0.4699999988079071044921875 * m_kept)) * (0.4699999988079071044921875 * m_kept))) - 0.125);
}

static inline __attribute__((always_inline))
float4 m_snow_cover_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float4 m_s = float4(0.0);
    bool m_have = false;
    float m_under = 0.0;
    float m_crown = 0.0;
    float m_crown_load = 0.0;
    float m_cell = 1.0;
    bool _2366 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _2376;
    if (_2366)
    {
        _2376 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _2376 = _2366;
    }
    if (_2376)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _2406 = all(m_wuv >= float2(0.0));
        bool _2412;
        if (_2406)
        {
            _2412 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _2412 = _2406;
        }
        if (_2412)
        {
            float2 param = m_wuv;
            m_s = m_snow_map_bspline(m_snow_world_map, param, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
            m_have = true;
        }
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        float _2466;
        if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
        {
            _2466 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _2466 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _2466;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            float2 param_1 = m_nuv;
            m_s = mix(m_s, m_snow_map_bspline(m_snow_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), float4(m_nw));
            m_cell = mix(m_have ? m_cell : 1.0, ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] / float(int2(m_snow_map.get_width(), m_snow_map.get_height()).x), m_nw);
            m_have = true;
            float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
            if (m_c.w > 0.5)
            {
                float m_dy = m_p_world_pos.y - m_c.x;
                m_under = ((1.0 - smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy)) * step(100.0, m_c.w)) * m_nw;
                m_crown = (smoothstep(1.5, 3.0, m_dy) * step(0.0500000007450580596923828125, m_c.z)) * m_nw;
                m_crown_load = fast::max(m_c.y, 0.0);
            }
        }
    }
    if (!m_have)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    bool _2577 = m_s.x <= 0.0;
    bool _2584;
    if (_2577)
    {
        _2584 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _2584 = _2577;
    }
    if (_2584)
    {
        return float4(0.0, m_s.y, fast::clamp(m_s.z, 0.0, 1.0), 1.0);
    }
    float3 param_2 = m_p_world_pos;
    float param_3 = m_cell;
    float m_cover = precise::tanh((fast::max(m_s.x, 0.0) * m_snow_subgrid(param_2, param_3)) / (0.00999999977648258209228515625 * fast::max(m_s.w * 10.0, 0.5))) * (1.0 - m_under);
    m_cover = mix(m_cover, fast::min(m_crown_load * 2.0, 1.0), m_crown);
    return float4(m_cover, m_s.y, fast::clamp(m_s.z, 0.0, 1.0), 1.0);
}

static inline __attribute__((always_inline))
float m_snow_cover_weight(thread const float& m_p_cover, thread const float& m_p_max_slope, thread const float3& m_p_geo_normal, thread const float3& m_p_normal)
{
    float m_cos_max = fast::min(cos(radians(m_p_max_slope)), 0.999000012874603271484375);
    float m_hold = smoothstep(m_cos_max, cos(radians(fast::max(m_p_max_slope - 20.0, 0.0))), m_p_geo_normal.y);
    float m_cover = fast::clamp(m_p_cover, 0.0, 1.0);
    float m_flat_share = fast::clamp(1.0 - ((1.0 - m_p_normal.y) / 0.300000011920928955078125), 0.0, 1.0);
    return m_hold * fast::max(smoothstep(1.0 - (1.2000000476837158203125 * m_cover), 1.2000000476837158203125 - (1.2000000476837158203125 * m_cover), m_flat_share), smoothstep(0.89999997615814208984375, 1.0, m_cover));
}

static inline __attribute__((always_inline))
void m_snow_cover_apply(thread const float& m_p_snow, thread const float& m_p_albedo, thread const float& m_p_wet, thread float3& m_r_albedo, thread float& m_r_roughness, thread float& m_r_metallic, thread float& m_r_specular)
{
    m_r_albedo = mix(m_r_albedo, float3(m_p_albedo), float3(m_p_snow));
    m_r_roughness = mix(m_r_roughness, mix(0.699999988079071044921875, 0.3499999940395355224609375, m_p_wet), m_p_snow);
    m_r_metallic = mix(m_r_metallic, 0.0, m_p_snow);
    m_r_specular = mix(m_r_specular, 0.3350000083446502685546875, m_p_snow);
}

static inline __attribute__((always_inline))
float m_snow_hoar_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _2910 = any(m_nuv < float2(0.0));
    bool _2917;
    if (!_2910)
    {
        _2917 = any(m_nuv > float2(1.0));
    }
    else
    {
        _2917 = _2910;
    }
    if (_2917)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float m_hoar = mod(m_c.w, 100.0) - 1.0;
    if (m_hoar <= 0.0)
    {
        return 0.0;
    }
    float m_dy = m_p_world_pos.y - m_c.x;
    float _2961;
    if (m_c.w >= 100.0)
    {
        _2961 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _2961 = 1.0;
    }
    float m_below = _2961;
    return ((m_hoar * 10.0) * m_below) * (1.0 - smoothstep(1.0, 1.5, m_dy));
}

static inline __attribute__((always_inline))
float4 m_snow_glint(thread const float3& m_p_pos, thread const float3& m_p_n, thread const float& m_p_footprint, thread const float& m_p_hoar)
{
    float m_hf = smoothstep(0.5, 4.0, m_p_hoar);
    float m_grain = fast::max(0.00200000009499490261077880859375, 0.000600000028498470783233642578125 * m_p_hoar);
    float m_share = mix(0.25, 0.3499999940395355224609375, m_hf);
    float m_level = floor(fast::max(log2(fast::max(m_p_footprint, m_grain) / m_grain), 0.0));
    if (m_level > 5.0)
    {
        return float4(m_p_n, 0.0);
    }
    float m_cell = m_grain * exp2(m_level);
    int3 m_q = int3(floor(m_p_pos / float3(m_cell)));
    uint m_h = (((uint(m_q.x) * 73856093u) ^ (uint(m_q.y) * 19349663u)) ^ (uint(m_q.z) * 83492791u)) ^ (uint(m_level) * 2654435761u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    float m_r0 = float(m_h & 1023u) / 1023.0;
    float m_r1 = float((m_h >> 10u) & 1023u) / 1024.0;
    float m_r2 = float((m_h >> 20u) & 1023u) / 1023.0;
    float m_grains = exp2(2.0 * m_level);
    float m_chance = fast::min(m_share * m_grains, 1.0);
    if (m_r0 >= m_chance)
    {
        return float4(m_p_n, 0.0);
    }
    float m_ct;
    if (m_r0 < (m_chance * m_hf))
    {
        m_ct = mix(0.5, 1.0, m_r1);
    }
    else
    {
        float m_tan2 = (0.1599999964237213134765625 * m_r1) / fast::max(1.0 - m_r1, 0.001000000047497451305389404296875);
        m_ct = rsqrt(1.0 + m_tan2);
    }
    float m_st = sqrt(fast::max(1.0 - (m_ct * m_ct), 0.0));
    float3 m_t = fast::normalize(cross(m_p_n, (abs(m_p_n.y) < 0.9900000095367431640625) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 m_b = cross(m_p_n, m_t);
    float m_phi = 6.283185482025146484375 * m_r2;
    float3 m_f = fast::normalize((m_p_n * m_ct) + (((m_t * cos(m_phi)) + (m_b * sin(m_phi))) * m_st));
    return float4(m_f, (m_share / m_chance) / sqrt(fast::max(m_share * m_grains, 1.0)));
}

static inline __attribute__((always_inline))
void m_snow_glint_apply(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float3 param = m_p_world_pos;
    float3 param_1 = m_p_world_pos;
    float3 param_2 = m_p_geo_normal;
    float param_3 = m_p_footprint;
    float param_4 = m_snow_hoar_at(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
    float4 m_g = m_snow_glint(param_1, param_2, param_3, param_4);
    float m_gw = (m_g.w * step(0.5, m_p_snow)) * (1.0 - smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, m_p_wet));
    if (m_gw <= 0.0)
    {
        return;
    }
    float2 m_nm = (m_r_normal_map.xy * 2.0) - float2(1.0);
    float3 m_base = fast::normalize(mix(m_r_normal, ((m_p_tangent * m_nm.x) + (m_p_binormal * m_nm.y)) + (m_r_normal * sqrt(fast::max(0.0, 1.0 - dot(m_nm, m_nm)))), float3(m_r_normal_map_depth)));
    float3 m_f = fast::normalize((m_p_view * float4(m_g.xyz, 0.0)).xyz);
    float3x3 m_tbf = float3x3(float3(m_p_tangent), float3(m_p_binormal), float3(m_f));
    if (abs(determinant(m_tbf)) > 0.001000000047497451305389404296875)
    {
        float3 m_k = spvInverse3x3(m_tbf) * m_base;
        if (m_k.z > 0.0)
        {
            m_k /= float3(length(m_k));
            m_r_normal = m_f;
            m_r_normal_map = float3((m_k.xy * 0.5) + float2(0.5), 1.0);
            m_r_normal_map_depth = 1.0;
            m_r_clearcoat = 0.449999988079071044921875 * m_gw;
            m_r_clearcoat_roughness = 0.5;
        }
    }
}

static inline __attribute__((always_inline))
float3 m_snow_grain_facet(thread const float3& m_p_pos, thread const float3& m_p_n, thread const float& m_p_hoar)
{
    float m_hf = smoothstep(0.5, 4.0, m_p_hoar);
    float m_grain = fast::max(0.00200000009499490261077880859375, 0.000600000028498470783233642578125 * m_p_hoar);
    int3 m_q = int3(floor(m_p_pos / float3(m_grain)));
    uint m_h = ((uint(m_q.x) * 73856093u) ^ (uint(m_q.y) * 19349663u)) ^ (uint(m_q.z) * 83492791u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    float m_r1 = float(m_h & 65535u) / 65536.0;
    float m_r2 = float(m_h >> 16u) / 65536.0;
    uint m_h2 = m_h * 2654435769u;
    m_h2 ^= (m_h2 >> 15u);
    float m_ct;
    if ((float(m_h2 & 65535u) / 65536.0) < m_hf)
    {
        m_ct = mix(0.5, 1.0, m_r1);
    }
    else
    {
        float m_tan2 = (0.1599999964237213134765625 * m_r1) / fast::max(1.0 - m_r1, 9.9999997473787516355514526367188e-05);
        m_ct = rsqrt(1.0 + m_tan2);
    }
    float m_st = sqrt(fast::max(1.0 - (m_ct * m_ct), 0.0));
    float3 m_t = fast::normalize(cross(m_p_n, (abs(m_p_n.y) < 0.9900000095367431640625) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 m_b = cross(m_p_n, m_t);
    float m_phi = 6.283185482025146484375 * m_r2;
    return fast::normalize((m_p_n * m_ct) + (((m_t * cos(m_phi)) + (m_b * sin(m_phi))) * m_st));
}

static inline __attribute__((always_inline))
void m_snow_glint_apply_specular(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, thread float& m_r_roughness, thread float3& m_r_specular_normal, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    if (true)
    {
        float3 param = m_p_world_pos;
        float3 param_1 = m_p_geo_normal;
        float param_2 = m_p_footprint;
        float param_3 = m_p_snow;
        float param_4 = m_p_wet;
        float4x4 param_5 = m_p_view;
        float3 param_6 = m_p_tangent;
        float3 param_7 = m_p_binormal;
        float3 param_8 = m_r_normal;
        float3 param_9 = m_r_normal_map;
        float param_10 = m_r_normal_map_depth;
        float param_11 = m_r_clearcoat;
        float param_12 = m_r_clearcoat_roughness;
        m_snow_glint_apply(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
        m_r_normal = param_8;
        m_r_normal_map = param_9;
        m_r_normal_map_depth = param_10;
        m_r_clearcoat = param_11;
        m_r_clearcoat_roughness = param_12;
        return;
    }
    float m_gw = step(0.5, m_p_snow) * (1.0 - smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, m_p_wet));
    if (m_gw <= 0.0)
    {
        return;
    }
    float3 param_13 = m_p_world_pos;
    float3 param_14 = m_p_world_pos;
    float3 param_15 = m_p_geo_normal;
    float param_16 = m_snow_hoar_at(param_13, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
    m_r_specular_normal = fast::normalize((m_p_view * float4(m_snow_grain_facet(param_14, param_15, param_16), 0.0)).xyz);
    m_r_roughness = mix(m_r_roughness, 0.2199999988079071044921875, m_gw);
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
    float2 _665;
    if (n.z >= 0.0)
    {
        _665 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _665 = oct_wrap(param);
    }
    n.x = _665.x;
    n.y = _665.y;
    float3 _680 = n;
    float2 _685 = (_680.xy * 0.5) + float2(0.5);
    n.x = _685.x;
    n.y = _685.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _697 = vec3_to_oct(param);
    float2 uv = _697;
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
float4 fog_process(thread const float3& vertex0, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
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
            float _8942;
            if (dist > 0.0)
            {
                _8942 = s / dist;
            }
            else
            {
                _8942 = 0.0;
            }
            float y_s = mix(cam_y, y, _8942);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _8964;
            if (u < 0.001000000047497451305389404296875)
            {
                _8964 = 1.0 - (0.5 * u);
            }
            else
            {
                _8964 = (1.0 - exp(-u)) / u;
            }
            float g = _8964;
            float tau = ((fast::max(scene_data_block.data.fog_height_density, 0.0) * (dist - s)) * exp(fast::min((-k) * (fast::min(y_s, y) - scene_data_block.data.fog_height), 60.0))) * g;
            if (sc_use_depth_fog(draw_call))
            {
                fog_amount = fast::max(fog_amount, 1.0 - exp(-tau));
            }
            else
            {
                fog_amount = 1.0 - exp(-((dist * scene_data_block.data.fog_density) + tau));
            }
            return float4(fog_color, fog_amount);
        }
        float y_dist = y - scene_data_block.data.fog_height;
        float vfog_amount = 1.0 - exp(fast::min(0.0, y_dist * scene_data_block.data.fog_height_density));
        fog_amount = fast::max(vfog_amount, fog_amount);
    }
    return float4(fog_color, fog_amount);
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
    int3 _8581 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_8581.xy), uint(_8581.z), 0).xy;
    int3 _8602 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_8602.xy), uint(_8602.z), 0).x;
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
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1654 = any(uv < float2(0.0));
    bool _1661;
    if (!_1654)
    {
        _1661 = any(uv > float2(1.0));
    }
    else
    {
        _1661 = _1654;
    }
    if (_1661)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    if (cloud_sky_data.info.x < 0.5)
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
    float3 _1123 = uv;
    float2 _1128 = (_1123.xy * texture_size) + float2(0.5);
    uv.x = _1128.x;
    uv.y = _1128.y;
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
    float3 _1238 = float3(p0, uv.z);
    float3 _1250 = float3(p1, uv.z);
    float param_7 = fuv.y;
    float3 _1268 = float3(p2, uv.z);
    float3 _1280 = float3(p3, uv.z);
    return (((tex.sample(SAMPLER_LINEAR_CLAMP, _1238.xy, uint(rint(_1238.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1250.xy, uint(rint(_1250.z))) * g1x)) * g0(param_6)) + (((tex.sample(SAMPLER_LINEAR_CLAMP, _1268.xy, uint(rint(_1268.z))) * g0x) + (tex.sample(SAMPLER_LINEAR_CLAMP, _1280.xy, uint(rint(_1280.z))) * g1x)) * g1(param_7));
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
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const float3& ref_vec, thread const float3& normal, thread const float& roughness, thread const float3& ambient_light, thread const float3& cc_ref_vec, thread const float& cc_roughness, thread float4& cc_reflection_accum, thread float4& ambient_accum, thread float4& reflection_accum, constant SceneDataBlock& scene_data_block, const device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float3 box_extents = float3(reflections.data[ref_index].box_extents);
    float3 local_pos = (reflections.data[ref_index].local_matrix * float4(vertex0, 1.0)).xyz;
    if (any(abs(local_pos) > box_extents))
    {
        return;
    }
    float blend = 1.0;
    if (reflections.data[ref_index].blend_distance != 0.0)
    {
        float3 axis_blend_distance = fast::min(float3(reflections.data[ref_index].blend_distance), box_extents);
        float3 blend_axes_highp = (abs(local_pos) - box_extents) + axis_blend_distance;
        float3 blend_axes = blend_axes_highp / axis_blend_distance;
        blend_axes = fast::clamp(float3(1.0) - blend_axes, float3(0.0), float3(1.0));
        blend = powr((blend_axes.x * blend_axes.y) * blend_axes.z, 2.0);
    }
    float2 border_size = scene_data_block.data.reflection_atlas_border_size;
    bool _7622 = reflections.data[ref_index].intensity > 0.0;
    bool _7628;
    if (_7622)
    {
        _7628 = reflection_accum.w < 1.0;
    }
    else
    {
        _7628 = _7622;
    }
    if (_7628)
    {
        float3 local_ref_vec = (reflections.data[ref_index].local_matrix * float4(ref_vec, 0.0)).xyz;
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
        float reflection_blend = fast::max(0.0, blend - reflection_accum.w);
        float roughness_lod = sqrt(roughness) * 7.0;
        float3 param = local_ref_vec;
        float2 param_1 = border_size;
        float2 reflection_uv = vec3_to_oct_with_border(param, param_1);
        float3 _7719 = float3(reflection_uv, reflections.data[ref_index].index);
        float3 _7734 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7719.xy, uint(rint(_7719.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 reflection;
        reflection.x = _7734.x;
        reflection.y = _7734.y;
        reflection.z = _7734.z;
        reflection.w = reflection_blend;
        float _7744 = reflection.w;
        float4 _7745 = reflection;
        float3 _7747 = _7745.xyz * _7744;
        reflection.x = _7747.x;
        reflection.y = _7747.y;
        reflection.z = _7747.z;
        reflection_accum += reflection;
    }
    bool _7760 = reflections.data[ref_index].intensity > 0.0;
    bool _7766;
    if (_7760)
    {
        _7766 = cc_reflection_accum.w < 1.0;
    }
    else
    {
        _7766 = _7760;
    }
    if (_7766)
    {
        float3 local_cc_ref_vec = (reflections.data[ref_index].local_matrix * float4(cc_ref_vec, 0.0)).xyz;
        if (reflections.data[ref_index].box_project != 0u)
        {
            float3 nrdir_1 = fast::normalize(local_cc_ref_vec);
            float3 rbmax_1 = (box_extents - local_pos) / nrdir_1;
            float3 rbmin_1 = ((-box_extents) - local_pos) / nrdir_1;
            float3 rbminmax_1 = select(rbmin_1, rbmax_1, nrdir_1 > float3(0.0));
            float fa_1 = fast::min(fast::min(rbminmax_1.x, rbminmax_1.y), rbminmax_1.z);
            float3 posonbox_1 = local_pos + (nrdir_1 * fa_1);
            local_cc_ref_vec = posonbox_1 - float3(reflections.data[ref_index].box_offset);
        }
        float cc_reflection_blend = fast::max(0.0, blend - cc_reflection_accum.w);
        float cc_roughness_lod = sqrt(cc_roughness) * 7.0;
        float3 param_2 = local_cc_ref_vec;
        float2 param_3 = border_size;
        float2 cc_reflection_uv = vec3_to_oct_with_border(param_2, param_3);
        float3 _7854 = float3(cc_reflection_uv, reflections.data[ref_index].index);
        float3 _7867 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7854.xy, uint(rint(_7854.z)), level(cc_roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 cc_reflection;
        cc_reflection.x = _7867.x;
        cc_reflection.y = _7867.y;
        cc_reflection.z = _7867.z;
        cc_reflection.w = cc_reflection_blend;
        float _7877 = cc_reflection.w;
        float4 _7878 = cc_reflection;
        float3 _7880 = _7878.xyz * _7877;
        cc_reflection.x = _7880.x;
        cc_reflection.y = _7880.y;
        cc_reflection.z = _7880.z;
        cc_reflection_accum += cc_reflection;
    }
    if (ambient_accum.w >= 1.0)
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
            float3 local_amb_vec = (reflections.data[ref_index].local_matrix * float4(normal, 0.0)).xyz;
            float ambient_blend = fast::max(0.0, blend - ambient_accum.w);
            float roughness_lod_1 = 7.0;
            float3 param_4 = local_amb_vec;
            float2 param_5 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_4, param_5);
            float3 _7938 = float3(ambient_uv, reflections.data[ref_index].index);
            float3 _7947 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7938.xy, uint(rint(_7938.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(4.2535293329816107476463022935565e+37));
            float4 ambient_out;
            ambient_out.x = _7947.x;
            ambient_out.y = _7947.y;
            ambient_out.z = _7947.z;
            ambient_out.w = ambient_blend;
            float _7957 = ambient_out.w;
            float4 _7958 = ambient_out;
            float3 _7960 = _7958.xyz * _7957;
            ambient_out.x = _7960.x;
            ambient_out.y = _7960.y;
            ambient_out.z = _7960.z;
            ambient_accum += ambient_out;
            break;
        }
        case 2u:
        {
            float ambient_blend_1 = fast::max(0.0, blend - ambient_accum.w);
            float4 ambient_out_1;
            ambient_out_1.x = reflections.data[ref_index].ambient[0];
            ambient_out_1.y = reflections.data[ref_index].ambient[1];
            ambient_out_1.z = reflections.data[ref_index].ambient[2];
            ambient_out_1.w = ambient_blend_1;
            float _7990 = ambient_out_1.w;
            float4 _7991 = ambient_out_1;
            float3 _7993 = _7991.xyz * _7990;
            ambient_out_1.x = _7993.x;
            ambient_out_1.y = _7993.y;
            ambient_out_1.z = _7993.z;
            ambient_accum += ambient_out_1;
            break;
        }
    }
}

static inline __attribute__((always_inline))
float3 F0(thread const float& metallic, thread const float& specular, thread const float3& albedo)
{
    float dielectric = (0.1599999964237213134765625 * specular) * specular;
    return mix(float3(dielectric), albedo, float3(metallic));
}

static inline __attribute__((always_inline))
float3 f0_Clear_Coat_To_Surface(thread const float3& f0)
{
    return fast::clamp((f0 * ((f0 * (float3(0.94189202785491943359375) - (f0 * 0.26300799846649169921875))) + float3(0.346478998661041259765625))) - float3(0.02859980054199695587158203125), float3(0.0), float3(1.0));
}

static inline __attribute__((always_inline))
float SchlickFresnel(thread const float& u)
{
    float m = 1.0 - u;
    float m2 = m * m;
    return (m2 * m2) * m;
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
float sample_directional_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_directional_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _4979 = float4(pos, depth, 1.0);
        float4 _4982 = _4979;
        _4982.z = _4979.w;
        return shadow.sample_compare(shadow_sampler, _4982.xy / _4982.z, _4979.z / _4982.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(draw_call); i++)
    {
        float4 _5048 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _5051 = _5048;
        _5051.z = _5048.w;
        avg += shadow.sample_compare(shadow_sampler, _5051.xy / _5051.z, _5048.z / _5051.z);
    }
    return avg * (1.0 / float(sc_directional_soft_shadow_samples(draw_call)));
}

static inline __attribute__((always_inline))
bool sc_use_screen_space_shadows(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 4u) != 0u;
}

static inline __attribute__((always_inline))
float blur_shadow(thread const float& shadow)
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
    bool _1339 = cloud_sky_data.info.x < 0.5;
    bool _1347;
    if (!_1339)
    {
        _1347 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1347 = _1339;
    }
    if (_1347)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1365 = any(uv < float2(0.0));
    bool _1372;
    if (!_1365)
    {
        _1372 = any(uv > float2(1.0));
    }
    else
    {
        _1372 = _1365;
    }
    if (_1372)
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
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _1520 = all(uv >= float2(0.0));
    bool _1526;
    if (_1520)
    {
        _1526 = all(uv <= float2(1.0));
    }
    else
    {
        _1526 = _1520;
    }
    bool inside = _1526;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1539;
        if (inside)
        {
            _1539 = proj.xyz * proj.w;
        }
        else
        {
            _1539 = float3(1.0);
        }
        return _1539;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1559;
    if (inside)
    {
        _1559 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1559 = 1.0;
    }
    float far_w = _1559;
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
    bool _8045 = any(uvw.xy < float2(0.0));
    bool _8053;
    if (!_8045)
    {
        _8053 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _8053 = _8045;
    }
    bool _8060;
    if (!_8053)
    {
        _8060 = uvw.z < 0.0;
    }
    else
    {
        _8060 = _8053;
    }
    if (_8060)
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
    bool _8166 = any(uvw.xy < float2(0.0));
    bool _8174;
    if (!_8166)
    {
        _8174 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _8174 = _8166;
    }
    bool _8181;
    if (!_8174)
    {
        _8181 = uvw.z <= 0.0;
    }
    else
    {
        _8181 = _8174;
    }
    if (_8181)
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
float D_GGX(thread const float& NoH, thread const float& roughness, thread const float3& n, thread const float3& h)
{
    float a = NoH * roughness;
    float k = roughness / ((1.0 - (NoH * NoH)) + (a * a));
    float d = (k * k) * 0.3183098733425140380859375;
    return d;
}

static inline __attribute__((always_inline))
float V_Kelemen(thread const float& LdotH)
{
    return 0.25 / ((LdotH * LdotH) + 9.9999997473787516355514526367188e-05);
}

static inline __attribute__((always_inline))
float V_GGX(thread const float& NdotL, thread const float& NdotV, thread const float& alpha)
{
    float v = 0.5 / mix((2.0 * NdotL) * NdotV, NdotL + NdotV, alpha);
    return v;
}

static inline __attribute__((always_inline))
void light_compute(thread const float3& N, thread const float3& L, thread const float3& V, thread const float& A, thread const float3& light_color, thread const bool& is_directional, thread const float& attenuation, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& specular_amount, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light)
{
    float NdotL = fast::min(A + dot(N, L), 1.0);
    float cNdotV = fast::max(dot(N, V), 9.9999997473787516355514526367188e-05);
    float cc_attenuation = 1.0;
    if (is_directional || (attenuation > 1.1754943508222875079687365372222e-38))
    {
        float cNdotL = fast::max(NdotL, 0.0);
        float3 H = fast::normalize(V + L);
        float cLdotH = fast::clamp(A + dot(L, H), 0.0, 1.0);
        float ccNdotL = fast::clamp(A + dot(vertex_normal, L), 0.0, 1.0);
        float ccNdotH = fast::clamp(A + dot(vertex_normal, H), 0.0, 1.0);
        float param = cLdotH;
        float cLdotH5 = SchlickFresnel(param);
        float param_1 = ccNdotH;
        float param_2 = mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness);
        float3 param_3 = vertex_normal;
        float3 param_4 = H;
        float Dr = D_GGX(param_1, param_2, param_3, param_4);
        float param_5 = cLdotH;
        float Gr = V_Kelemen(param_5);
        float Fr = mix(0.039999999105930328369140625, 1.0, cLdotH5) * clearcoat;
        cc_attenuation = 1.0 - Fr;
        float clearcoat_specular_brdf_NL = ((Dr * Gr) * Fr) * ccNdotL;
        specular_light += (((light_color * clearcoat_specular_brdf_NL) * attenuation) * specular_amount);
        if (metallic < 1.0)
        {
            float diffuse_brdf_NL = cNdotL * 0.3183098733425140380859375;
            diffuse_light += (((light_color * diffuse_brdf_NL) * attenuation) * cc_attenuation);
        }
        if (roughness > 0.0)
        {
            float cNdotH = fast::clamp(A + dot(N, H), 0.0, 1.0);
            float alpha_ggx = roughness * roughness;
            float param_6 = cNdotH;
            float param_7 = alpha_ggx;
            float3 param_8 = N;
            float3 param_9 = H;
            float D = D_GGX(param_6, param_7, param_8, param_9);
            float param_10 = cNdotL;
            float param_11 = cNdotV;
            float param_12 = alpha_ggx;
            float G = V_GGX(param_10, param_11, param_12);
            float f90 = fast::clamp(dot(f0, float3(16.5)), metallic, 1.0);
            float3 F = f0 + ((float3(f90) - f0) * cLdotH5);
            float3 specular_brdf_NL = (((energy_compensation * cNdotL) * D) * F) * G;
            specular_light += ((((specular_brdf_NL * light_color) * attenuation) * cc_attenuation) * specular_amount);
        }
    }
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
float get_omni_attenuation(thread const float& _distance, thread const float& inv_range, thread const float& decay)
{
    float nd = _distance * inv_range;
    nd *= nd;
    nd *= nd;
    nd = fast::max(1.0 - nd, 0.0);
    nd *= nd;
    return nd * powr(fast::max(_distance, 9.9999997473787516355514526367188e-05), -decay);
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
float sample_omni_pcf_shadow(depth2d<float> shadow, thread const float& blur_scale, thread const float2& coord, thread const float4& uv_rect, thread const float2& flip_offset, thread const float& depth, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float2 pos = (coord * 0.5) + float2(0.5);
        pos = uv_rect.xy + (pos * uv_rect.zw);
        float4 _5184 = float4(pos, depth, 1.0);
        float4 _5187 = _5184;
        _5187.z = _5184.w;
        return shadow.sample_compare(shadow_sampler, _5187.xy / _5187.z, _5184.z / _5187.z);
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
        float4 _5296 = float4(sample_coord, depth, 1.0);
        float4 _5299 = _5296;
        _5299.z = _5296.w;
        avg += shadow.sample_compare(shadow_sampler, _5299.xy / _5299.z, _5296.z / _5299.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples(draw_call)));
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
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    float omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    float size = 0.0;
    bool _5366 = sc_use_light_soft_shadows(draw_call);
    bool _5373;
    if (_5366)
    {
        _5373 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _5373 = _5366;
    }
    if (_5373)
    {
        float t = omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _5394 = omni_attenuation > 1.1754943508222875079687365372222e-38;
    bool _5401;
    if (_5394)
    {
        _5401 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5401 = _5394;
    }
    if (_5401)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _5412 = base_uv_rect;
        float2 _5414 = _5412.xy + texel_size;
        base_uv_rect.x = _5414.x;
        base_uv_rect.y = _5414.y;
        float4 _5421 = base_uv_rect;
        float2 _5423 = _5421.zw - (texel_size * 2.0);
        base_uv_rect.z = _5423.x;
        base_uv_rect.w = _5423.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _5437;
        if (positional_shadow_offset > 0.0)
        {
            _5437 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _5437 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _5437;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _5491 = sc_use_light_soft_shadows(draw_call);
        bool _5498;
        if (_5491)
        {
            _5498 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5498 = _5491;
        }
        if (_5498)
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
            float3 tangent = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent, basis_normal));
            float z_norm = 1.0 - (shadow_len * omni_lights.data[idx].inv_radius);
            tangent *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            bitangent *= (omni_lights.data[idx].soft_shadow_size * omni_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _5617 = uv_rect;
                    float2 _5619 = _5617.xy + flip_offset;
                    uv_rect.x = _5619.x;
                    uv_rect.y = _5619.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _5630 = pos.z;
                float3 _5631 = pos;
                float2 _5634 = _5631.xy / float2(_5630);
                pos.x = _5634.x;
                pos.y = _5634.y;
                float3 _5639 = pos;
                float2 _5643 = (_5639.xy * 0.5) + float2(0.5);
                pos.x = _5643.x;
                pos.y = _5643.y;
                float3 _5650 = pos;
                float2 _5655 = uv_rect.xy + (_5650.xy * uv_rect.zw);
                pos.x = _5655.x;
                pos.y = _5655.y;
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
                tangent *= penumbra;
                bitangent *= penumbra;
                z_norm += (omni_lights.data[idx].inv_radius * omni_lights.data[idx].shadow_bias);
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _5753 = uv_rect_1;
                        float2 _5755 = _5753.xy + flip_offset;
                        uv_rect_1.x = _5755.x;
                        uv_rect_1.y = _5755.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _5766 = pos_1.z;
                    float3 _5767 = pos_1;
                    float2 _5770 = _5767.xy / float2(_5766);
                    pos_1.x = _5770.x;
                    pos_1.y = _5770.y;
                    float3 _5775 = pos_1;
                    float2 _5779 = (_5775.xy * 0.5) + float2(0.5);
                    pos_1.x = _5779.x;
                    pos_1.y = _5779.y;
                    float3 _5786 = pos_1;
                    float2 _5791 = uv_rect_1.xy + (_5786.xy * uv_rect_1.zw);
                    pos_1.x = _5791.x;
                    pos_1.y = _5791.y;
                    float4 _5804 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _5807 = _5804;
                    _5807.z = _5804.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _5807.xy / _5807.z, _5804.z / _5807.z);
                }
                shadow /= float(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(1.0, shadow, omni_lights.data[idx].shadow_opacity);
            }
            else
            {
                shadow = 1.0;
            }
        }
        else
        {
            float4 uv_rect_2 = base_uv_rect;
            float3 shadow_sample = fast::normalize(shadow_dir + normal_bias);
            if (shadow_sample.z >= 0.0)
            {
                float4 _5837 = uv_rect_2;
                float2 _5839 = _5837.xy + flip_offset;
                uv_rect_2.x = _5839.x;
                uv_rect_2.y = _5839.y;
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), omni_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(omni_lights.data[idx].color);
    bool _5897 = sc_use_light_projector(draw_call);
    bool _5906;
    if (_5897)
    {
        _5906 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5906 = _5897;
    }
    if (_5906)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _5943 = local_v.z;
        float3 _5944 = local_v;
        float2 _5947 = _5944.xy / float2(_5943);
        local_v.x = _5947.x;
        local_v.y = _5947.y;
        float3 _5952 = local_v;
        float2 _5956 = (_5952.xy * 0.5) + float2(0.5);
        local_v.x = _5956.x;
        local_v.y = _5956.y;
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
            float _6018 = local_v_ddx.z;
            float3 _6019 = local_v_ddx;
            float2 _6022 = _6019.xy / float2(_6018);
            local_v_ddx.x = _6022.x;
            local_v_ddx.y = _6022.y;
            float3 _6027 = local_v_ddx;
            float2 _6031 = (_6027.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _6031.x;
            local_v_ddx.y = _6031.y;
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
            float _6074 = local_v_ddy.z;
            float3 _6075 = local_v_ddy;
            float2 _6078 = _6075.xy / float2(_6074);
            local_v_ddy.x = _6078.x;
            local_v_ddy.y = _6078.y;
            float3 _6083 = local_v_ddy;
            float2 _6087 = (_6083.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _6087.x;
            local_v_ddy.y = _6087.y;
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
    float3 param_10 = normal;
    float3 param_11 = light_rel_vec_norm;
    float3 param_12 = eye_vec;
    float param_13 = size;
    float3 param_14 = color;
    bool param_15 = false;
    float param_16 = omni_attenuation * shadow;
    float3 param_17 = f0;
    float param_18 = roughness;
    float param_19 = metallic;
    float param_20 = omni_lights.data[idx].specular_amount;
    float3 param_21 = albedo;
    float param_22 = alpha;
    float2 param_23 = screen_uv;
    float3 param_24 = energy_compensation;
    float param_25 = clearcoat;
    float param_26 = clearcoat_roughness;
    float3 param_27 = vertex_normal;
    float3 param_28 = diffuse_light;
    float3 param_29 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29);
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
float sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _5081 = float4(pos, depth, 1.0);
        float4 _5084 = _5081;
        _5084.z = _5081.w;
        return shadow.sample_compare(shadow_sampler, _5084.xy / _5084.z, _5081.z / _5084.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float4 _5145 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _5148 = _5145;
        _5148.z = _5145.w;
        avg += shadow.sample_compare(shadow_sampler, _5148.xy / _5148.z, _5145.z / _5148.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples(draw_call)));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights)
{
    float3 light_rel_vec = float3(spot_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float3 light_rel_vec_norm = light_rel_vec / float3(light_length);
    float param = light_length;
    float param_1 = spot_lights.data[idx].inv_radius;
    float param_2 = spot_lights.data[idx].attenuation;
    float spot_attenuation = get_omni_attenuation(param, param_1, param_2);
    float3 spot_dir = float3(spot_lights.data[idx].direction);
    float cone_angle = spot_lights.data[idx].cone_angle;
    float scos = fast::max(dot(-light_rel_vec_norm, spot_dir), cone_angle);
    float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cone_angle));
    spot_attenuation *= (1.0 - powr(spot_rim, spot_lights.data[idx].cone_attenuation));
    float size = 0.0;
    bool _6248 = sc_use_light_soft_shadows(draw_call);
    bool _6255;
    if (_6248)
    {
        _6255 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _6255 = _6248;
    }
    if (_6255)
    {
        float t = spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _6276 = spot_attenuation > 1.1754943508222875079687365372222e-38;
    bool _6283;
    if (_6276)
    {
        _6283 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6283 = _6276;
    }
    if (_6283)
    {
        float3 normal_bias = ((normal * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(normal, light_rel_vec_norm)));
        float3 _6304;
        if (positional_shadow_offset > 0.0)
        {
            _6304 = light_rel_vec_norm * positional_shadow_offset;
        }
        else
        {
            _6304 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _6304;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _6339 = sc_use_light_soft_shadows(draw_call);
        bool _6346;
        if (_6339)
        {
            _6346 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6346 = _6339;
        }
        if (_6346)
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
                blocker_average /= blocker_count;
                float penumbra = ((-z_norm) + blocker_average) / (1.0 - blocker_average);
                uv_size *= penumbra;
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _6525 = float4(suv_1, splane.z, 1.0);
                    float4 _6528 = _6525;
                    _6528.z = _6525.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _6528.xy / _6528.z, _6525.z / _6528.z);
                }
                shadow /= float(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(1.0, shadow, spot_lights.data[idx].shadow_opacity);
            }
            else
            {
                shadow = 1.0;
            }
        }
        else
        {
            float3 shadow_uv_1 = float3((splane.xy * spot_lights.data[idx].atlas_rect.zw) + spot_lights.data[idx].atlas_rect.xy, splane.z);
            float2 param_4 = scene_data_block.data.shadow_atlas_pixel_size * spot_lights.data[idx].soft_shadow_scale;
            float3 param_5 = shadow_uv_1;
            float param_6 = taa_frame_count;
            shadow = mix(1.0, sample_pcf_shadow(shadow_atlas, param_4, param_5, param_6, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), spot_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(spot_lights.data[idx].color);
    bool _6583 = sc_use_light_projector(draw_call);
    bool _6591;
    if (_6583)
    {
        _6591 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _6591 = _6583;
    }
    if (_6591)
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
    float3 param_7 = normal;
    float3 param_8 = light_rel_vec_norm;
    float3 param_9 = eye_vec;
    float param_10 = size;
    float3 param_11 = color;
    bool param_12 = false;
    float param_13 = spot_attenuation * shadow;
    float3 param_14 = f0;
    float param_15 = roughness;
    float param_16 = metallic;
    float param_17 = spot_lights.data[idx].specular_amount;
    float3 param_18 = albedo;
    float param_19 = alpha;
    float2 param_20 = screen_uv;
    float3 param_21 = energy_compensation;
    float param_22 = clearcoat;
    float param_23 = clearcoat_roughness;
    float3 param_24 = vertex_normal;
    float3 param_25 = diffuse_light;
    float3 param_26 = specular_light;
    light_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26);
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
    float _3405;
    if (p_x >= 0.0)
    {
        _3405 = res;
    }
    else
    {
        _3405 = 3.1415927410125732421875 - res;
    }
    return _3405;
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
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread const float& clearcoat, thread const float& clearcoat_roughness, thread const float3& vertex_normal, thread float3& diffuse_light, thread float3& specular_light, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    float EPSILON = 1.0000000116860974230803549289703e-07;
    float3 area_width = float3(area_lights.data[idx].area_width);
    float3 area_height = float3(area_lights.data[idx].area_height);
    bool _6778 = dot(area_width, area_width) < EPSILON;
    bool _6787;
    if (!_6778)
    {
        _6787 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _6787 = _6778;
    }
    if (_6787)
    {
        return;
    }
    if (dot(float3(area_lights.data[idx].direction), vertex0 - float3(area_lights.data[idx].position)) <= 0.0)
    {
        return;
    }
    float a_len = length(area_width);
    float b_len = length(area_height);
    float a_half_len = a_len / 2.0;
    float b_half_len = b_len / 2.0;
    float3 light_center = float3(area_lights.data[idx].position);
    float3 light_to_vert = vertex0 - light_center;
    float3 area_a_dir = fast::normalize(area_width);
    float3 area_b_dir = fast::normalize(area_height);
    float3 area_direction = float3(area_lights.data[idx].direction);
    float3 pos_local_to_light = float3(dot(light_to_vert, area_a_dir), dot(light_to_vert, area_b_dir), dot(light_to_vert, -area_direction));
    float3 closest_point_local_to_light = float3(fast::clamp(pos_local_to_light.x, -a_half_len, a_half_len), fast::clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0.0);
    float dist = length(closest_point_local_to_light - pos_local_to_light);
    float light_length = fast::max(0.0, dist);
    float param = light_length;
    float param_1 = area_lights.data[idx].inv_radius;
    float param_2 = area_lights.data[idx].attenuation;
    float light_attenuation_raw = get_omni_attenuation(param, param_1, param_2);
    float light_attenuation_ltc = light_attenuation_raw * (light_length * light_length);
    float shadow = 1.0;
    bool _6888 = light_attenuation_raw > 1.1754943508222875079687365372222e-38;
    bool _6895;
    if (_6888)
    {
        _6895 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6895 = _6888;
    }
    if (_6895)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _6906 = base_uv_rect;
        float2 _6908 = _6906.xy + texel_size;
        base_uv_rect.x = _6908.x;
        base_uv_rect.y = _6908.y;
        float4 _6915 = base_uv_rect;
        float2 _6917 = _6915.zw - (texel_size * 2.0);
        base_uv_rect.z = _6917.x;
        base_uv_rect.w = _6917.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _6969 = sc_use_light_soft_shadows(draw_call);
        bool _6976;
        if (_6969)
        {
            _6976 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6976 = _6969;
        }
        if (_6976)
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
            float3 tangent = fast::normalize(cross(v0, basis_normal));
            float3 bitangent = fast::normalize(cross(tangent, basis_normal));
            float z_norm = 1.0 - (shadow_len * inv_center_range);
            tangent *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            bitangent *= (area_lights.data[idx].soft_shadow_size * area_lights.data[idx].soft_shadow_scale);
            for (uint i = 0u; i < sc_penumbra_shadow_samples(draw_call); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _7092 = pos.z;
                float3 _7093 = pos;
                float2 _7096 = _7093.xy / float2(_7092);
                pos.x = _7096.x;
                pos.y = _7096.y;
                float3 _7101 = pos;
                float2 _7105 = (_7101.xy * 0.5) + float2(0.5);
                pos.x = _7105.x;
                pos.y = _7105.y;
                float3 _7112 = pos;
                float2 _7117 = uv_rect.xy + (_7112.xy * uv_rect.zw);
                pos.x = _7117.x;
                pos.y = _7117.y;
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
                tangent *= penumbra;
                bitangent *= penumbra;
                z_norm += (inv_center_range * area_lights.data[idx].shadow_bias);
                shadow = 0.0;
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _7212 = pos_1.z;
                    float3 _7213 = pos_1;
                    float2 _7216 = _7213.xy / float2(_7212);
                    pos_1.x = _7216.x;
                    pos_1.y = _7216.y;
                    float3 _7221 = pos_1;
                    float2 _7225 = (_7221.xy * 0.5) + float2(0.5);
                    pos_1.x = _7225.x;
                    pos_1.y = _7225.y;
                    float3 _7232 = pos_1;
                    float2 _7237 = uv_rect_1.xy + (_7232.xy * uv_rect_1.zw);
                    pos_1.x = _7237.x;
                    pos_1.y = _7237.y;
                    float4 _7250 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _7253 = _7250;
                    _7253.z = _7250.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _7253.xy / _7253.z, _7250.z / _7253.z);
                }
                shadow /= float(sc_penumbra_shadow_samples(draw_call));
                shadow = mix(1.0, shadow, area_lights.data[idx].shadow_opacity);
            }
            else
            {
                shadow = 1.0;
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, draw_call, scene_data_block, shadow_sampler, gl_FragCoord), area_lights.data[idx].shadow_opacity);
        }
    }
    light_attenuation_ltc *= shadow;
    float light_attenuation = light_attenuation_raw * shadow;
    float3 color = float3(area_lights.data[idx].color);
    float max_mipmap = area_lights.data[idx].cone_angle;
    float3 h_area_width = area_width / float3(2.0);
    float3 h_area_height = area_height / float3(2.0);
    spvUnsafeArray<float3, 4> points;
    points[0] = ((float3(area_lights.data[idx].position) - h_area_width) - h_area_height) - vertex0;
    points[1] = ((float3(area_lights.data[idx].position) + h_area_width) - h_area_height) - vertex0;
    points[2] = ((float3(area_lights.data[idx].position) + h_area_width) + h_area_height) - vertex0;
    points[3] = ((float3(area_lights.data[idx].position) - h_area_width) + h_area_height) - vertex0;
    float ltc_diffuse = 0.0;
    float3 ltc_diffuse_tex_color = float3(1.0);
    float ltc_specular = 0.0;
    float3 ltc_specular_tex_color = float3(1.0);
    float2 ltc_fresnel = float2(0.0);
    float3 fresnel_color = float3(0.0);
    float3 param_10 = normal;
    float3 param_11 = eye_vec;
    float3x3 param_12 = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    spvUnsafeArray<float3, 4> param_13 = points;
    float4 param_14 = area_lights.data[idx].projector_rect;
    float param_15 = max_mipmap;
    float param_16;
    float3 param_17;
    ltc_evaluate(param_10, param_11, param_12, param_13, param_14, param_15, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, param_16, param_17);
    ltc_diffuse = param_16;
    ltc_diffuse_tex_color = param_17;
    float3 param_18 = normal;
    float3 param_19 = eye_vec;
    float param_20 = roughness;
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
    float f90 = fast::clamp(dot(f0, float3(16.5)), metallic, 1.0);
    fresnel_color = (f0 * fast::max(ltc_fresnel.x, 0.0)) + ((float3(f90) - f0) * fast::max(ltc_fresnel.y, 0.0));
    float specular_amount = area_lights.data[idx].specular_amount;
    float area = a_len * b_len;
    float cc_attenuation = 1.0;
    float3 cc_specular_tex_color = float3(1.0);
    float cc_specular_ltc = 0.0;
    float3 param_27 = vertex_normal;
    float3 param_28 = eye_vec;
    float param_29 = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness));
    spvUnsafeArray<float3, 4> param_30 = points;
    float4 param_31 = area_lights.data[idx].projector_rect;
    float param_32 = max_mipmap;
    float param_33;
    float2 param_34;
    float3 param_35;
    ltc_evaluate_specular(param_27, param_28, param_29, param_30, param_31, param_32, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ltc_lut1, ltc_lut1Smplr, ltc_lut2, ltc_lut2Smplr, param_33, param_34, param_35);
    cc_specular_ltc = param_33;
    float2 cc_fresnel = param_34;
    cc_specular_tex_color = param_35;
    float Fr = ((0.039999999105930328369140625 * fast::max(cc_fresnel.x, 0.0)) + (0.959999978542327880859375 * fast::max(cc_fresnel.y, 0.0))) * clearcoat;
    cc_attenuation = 1.0 - Fr;
    specular_light += (((((cc_specular_tex_color * cc_specular_ltc) * Fr) * color) * light_attenuation_ltc) * specular_amount);
    if (metallic < 1.0)
    {
        diffuse_light += ((((ltc_diffuse_tex_color * ltc_diffuse) * color) * light_attenuation_ltc) * cc_attenuation);
    }
    float3 spec = ((ltc_specular_tex_color * ltc_specular) * color) * fresnel_color;
    specular_light += (((spec * specular_amount) * light_attenuation_ltc) * cc_attenuation);
}

static inline __attribute__((always_inline))
float sc_packed_2(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_2;
}

static inline __attribute__((always_inline))
float sc_luminance_multiplier(constant DrawCall& draw_call)
{
    return sc_packed_2(draw_call);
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
    bool needs_full_hit_unused;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _9080;
        if ((record_fade & 128u) != 0u)
        {
            _9080 = threshold >= share;
        }
        else
        {
            _9080 = threshold < share;
        }
        if (_9080)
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
    float2 uv = in.uv_interp;
    float2 uv2 = in.uv2_interp;
    float4 color_highp = in.color_interp;
    float3 normal_map_highp = float3(0.5);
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
    float3 m_fire_bark_emit = float3(0.0);
    float2 m_bark_scan_slope = float2(0.0);
    bool _9326;
    if (true)
    {
        _9326 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _9326 = true;
    }
    bool _9348;
    if (_9326)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _9348 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _9348 = _9326;
    }
    if (_9348)
    {
        discard_fragment();
    }
    float2 m_base_uv = in.uv_interp;
    float4 m_albedo_tex = spvDescriptorSet3.m_texture_albedo.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv);
    m_albedo_tex *= color_highp;
    albedo_highp = (*spvDescriptorSet3.material).m_albedo.xyz * m_albedo_tex.xyz;
    float m_metallic_tex = dot(spvDescriptorSet3.m_texture_metallic.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv), (*spvDescriptorSet3.material).m_metallic_texture_channel);
    metallic_highp = m_metallic_tex * (*spvDescriptorSet3.material).m_metallic;
    specular_highp = (*spvDescriptorSet3.material).m_specular;
    float4 m_roughness_texture_channel = float4(0.0, 1.0, 0.0, 0.0);
    float m_roughness_tex = dot(spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv), m_roughness_texture_channel);
    roughness_highp = m_roughness_tex * (*spvDescriptorSet3.material).m_roughness;
    if ((*spvDescriptorSet3.material).m_bark_scan_strength > 0.0)
    {
        float2 m_suv = (m_base_uv * (*spvDescriptorSet3.material).m_bark_scan_scale) + in.m_bark_scan_off;
        float3 m_s1 = spvDescriptorSet3.m_bark_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_suv).xyz;
        float3 m_s2 = spvDescriptorSet3.m_bark_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, ((m_suv * 0.810000002384185791015625) + float2(0.430000007152557373046875, 0.61000001430511474609375))).xyz;
        float m_smx = smoothstep(0.300000011920928955078125, 0.699999988079071044921875, spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(0.310000002384185791015625, 0.070000000298023223876953125)) + float2(0.519999980926513671875, 0.180000007152557373046875))).y);
        float3 m_sd = mix(m_s1, m_s2, float3(m_smx));
        albedo_highp *= mix(1.0, m_sd.x * 2.0, (*spvDescriptorSet3.material).m_bark_scan_strength);
        m_bark_scan_slope = ((m_sd.yz - float2(0.5)) * 2.0) * (*spvDescriptorSet3.material).m_bark_scan_strength;
    }
    float m_bark_bare = 0.0;
    float3 m_bark_wood_n = float3(0.5, 0.5, 1.0);
    float m_bark_relief = spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z;
    float m_bare_field = fast::clamp(1.0 - (2.0 * color_highp.w), 0.0, 1.0);
    if (m_bare_field > 0.0)
    {
        float m_e1 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(1.10000002384185791015625, 0.3499999940395355224609375)) + float2(0.310000002384185791015625, 0.17000000178813934326171875))).y;
        float m_e2 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(5.0, 1.10000002384185791015625)) + float2(0.709999978542327880859375, 0.430000007152557373046875))).x;
        float m_e3 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(17.0, 3.0)) + float2(0.12999999523162841796875, 0.88999998569488525390625))).y;
        float m_edge_n = (((0.3499999940395355224609375 * m_bark_relief) + (0.300000011920928955078125 * m_e1)) + (0.2199999988079071044921875 * m_e2)) + (0.12999999523162841796875 * m_e3);
        m_bare_field += (0.5 * (0.5 - m_edge_n));
        m_bark_bare = smoothstep(0.4699999988079071044921875, 0.5299999713897705078125, m_bare_field);
    }
    float m_lw = fast::clamp((2.0 * color_highp.w) - 1.0, 0.0, 1.0);
    if (m_lw > 0.0040000001899898052215576171875)
    {
        m_lw *= (1.0 - smoothstep(0.0, -0.5, in.uv2_interp.y));
        m_lw *= (1.0 - smoothstep(0.0, -0.5, in.uv2_interp.x));
        float4 m_lm = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, in.uv2_interp);
        float m_bark_tone = fast::clamp(dot((*spvDescriptorSet3.material).m_albedo.xyz * m_albedo_tex.xyz, float3(0.300000011920928955078125, 0.5, 0.20000000298023223876953125)) / fast::max(dot(color_highp.xyz, float3(0.300000011920928955078125, 0.5, 0.20000000298023223876953125)), 0.001000000047497451305389404296875), 0.4000000059604644775390625, 1.39999997615814208984375);
        float m_ridge = mix(0.20000000298023223876953125, 1.2999999523162841796875, smoothstep(0.3499999940395355224609375, 0.75, spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z));
        float m_start = 0.60000002384185791015625 * fract(m_lm.z * 7.13000011444091796875);
        float m_grown = smoothstep(m_start, m_start + 0.20000000298023223876953125, m_lw);
        float m_tc = (((m_grown * m_lw) * 1.2000000476837158203125) * (1.0 - (0.4000000059604644775390625 * (*spvDescriptorSet3.material).m_lichen_leafy_share))) * m_ridge;
        float m_tf = m_lw * (0.1500000059604644775390625 + (0.5 * (*spvDescriptorSet3.material).m_lichen_leafy_share));
        float m_crust = 1.0 - smoothstep(m_tc - 0.07999999821186065673828125, m_tc, m_lm.x);
        float m_leafy = 1.0 - smoothstep(m_tf - 0.0599999986588954925537109375, m_tf, m_lm.y);
        float3 m_crust_col = ((*spvDescriptorSet3.material).m_lichen_crust_color * mix(float3(1.0), float3(0.89999997615814208984375, 1.0, 0.819999992847442626953125), float3(fract(m_lm.z * 5.30000019073486328125)))) * mix(0.819999992847442626953125, 1.10000002384185791015625, fract(m_lm.z * 13.69999980926513671875));
        float3 _9681;
        if (m_lm.z < (*spvDescriptorSet3.material).m_lichen_orange_share)
        {
            _9681 = float3((*spvDescriptorSet3.material).m_lichen_orange_color);
        }
        else
        {
            _9681 = m_crust_col;
        }
        float3 m_cc = (_9681 * mix(0.7799999713897705078125, 1.0499999523162841796875, m_lm.x)) * mix(1.0, m_bark_tone, 0.699999988079071044921875);
        float3 m_lc = ((*spvDescriptorSet3.material).m_lichen_leafy_color * mix(0.62000000476837158203125, 1.03999996185302734375, smoothstep(0.100000001490116119384765625, 0.89999997615814208984375, m_lm.y / fast::max(m_tf, 0.001000000047497451305389404296875)))) * mix(1.0, m_bark_tone, 0.25);
        albedo_highp = mix(albedo_highp, m_cc * m_lm.w, float3(m_crust * 0.85000002384185791015625));
        albedo_highp = mix(albedo_highp, m_lc * mix(1.0, m_lm.w, 0.60000002384185791015625), float3(m_leafy));
        roughness_highp = mix(roughness_highp, 0.89999997615814208984375, fast::max(m_crust, m_leafy));
    }
    if (m_bare_field > 0.0)
    {
        float2 m_wood_uv = m_base_uv + float2((*spvDescriptorSet3.material).m_wood_spiral * m_base_uv.y, 0.0);
        float m_warp = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_wood_uv.x * 0.60000002384185791015625, m_wood_uv.y * 0.119999997317790985107421875)).x;
        float m_mea = (spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.3499999940395355224609375) + 0.61000001430511474609375, m_wood_uv.y * 0.0900000035762786865234375)).y - 0.5) * 0.0599999986588954925537109375;
        float2 m_kq = m_wood_uv * float2(2.5, 0.829999983310699462890625);
        float2 m_kc = floor(m_kq);
        float m_kx_shift = 0.0;
        float m_knot = 0.0;
        for (int m_ky = -1; m_ky <= 1; m_ky++)
        {
            float2 m_cc_1 = m_kc + float2(0.0, float(m_ky));
            float m_kh = fract(sin(dot(m_cc_1, float2(17.299999237060546875, 91.6999969482421875))) * 43758.546875);
            if (m_kh < 0.5)
            {
                float2 m_ctr = (m_cc_1 + float2(0.20000000298023223876953125 + (0.60000002384185791015625 * fract(m_kh * 13.1000003814697265625)), 0.20000000298023223876953125 + (0.60000002384185791015625 * fract(m_kh * 7.69999980926513671875)))) / float2(2.5, 0.829999983310699462890625);
                float m_kr = (0.014999999664723873138427734375 + (0.02999999932944774627685546875 * fract(m_kh * 3.2999999523162841796875))) / 0.4000000059604644775390625;
                float2 m_dq = m_wood_uv - m_ctr;
                m_dq.x -= (round(m_dq.x * 1.0) * 1.0);
                float2 m_de = float2(m_dq.x, m_dq.y * 0.300000011920928955078125);
                float m_f = (m_kr * m_kr) / (dot(m_de, m_de) + ((0.300000011920928955078125 * m_kr) * m_kr));
                m_kx_shift += (m_dq.x * m_f);
                float m_kd = length(float2(m_dq.x, m_dq.y * 0.60000002384185791015625)) / m_kr;
                m_knot = fast::max(m_knot, (1.0 - smoothstep(0.550000011920928955078125, 0.75, m_kd)) * (0.75 + (0.25 * sin(m_kd * 30.0))));
            }
        }
        float m_fx = (((m_wood_uv.x - m_kx_shift) + m_mea) * 266.0) + (m_warp * 9.0);
        float m_fw = fwidth(m_fx);
        float m_fib = 0.5 + (0.5 * sin(6.283199787139892578125 * m_fx));
        m_fib = mix(m_fib, 0.5, smoothstep(0.25, 0.60000002384185791015625, m_fw));
        float m_bx = (m_wood_uv.x * 38.0) + (m_warp * 3.0);
        float m_kux = (m_wood_uv.x - m_kx_shift) + m_mea;
        float m_band = (0.60000002384185791015625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_kux * 9.0, m_wood_uv.y * 0.699999988079071044921875)).x) + (0.4000000059604644775390625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_kux * 31.0) + 0.4000000059604644775390625, m_wood_uv.y * 1.5)).x);
        float2 m_rq = float2(m_wood_uv.x * 140.0, (m_wood_uv.y * 26.0) + (m_warp * 2.0));
        float2 m_rc = floor(m_rq);
        float2 m_rl = fract(m_rq) - float2(0.5);
        float m_rh = fract(sin(dot(m_rc, float2(41.299999237060546875, 289.100006103515625))) * 43758.546875);
        float _10014;
        if (m_rh < 0.300000011920928955078125)
        {
            _10014 = (1.0 - smoothstep(0.119999997317790985107421875, 0.300000011920928955078125, abs(m_rl.x))) * (1.0 - smoothstep(0.25, 0.449999988079071044921875, abs(m_rl.y)));
        }
        else
        {
            _10014 = 0.0;
        }
        float m_ray = _10014;
        m_ray *= (1.0 - smoothstep(0.300000011920928955078125, 0.699999988079071044921875, fwidth(m_rq.x)));
        float m_grain = (0.550000011920928955078125 * m_fib) + (0.449999988079071044921875 * m_band);
        float m_wander = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.699999988079071044921875) + 0.5299999713897705078125, m_wood_uv.y * 0.0199999995529651641845703125)).x;
        float m_split = abs(fract((m_kux * 5.0) + (1.2000000476837158203125 * m_wander)) - 0.5);
        float m_run = smoothstep(0.5, 0.64999997615814208984375, spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.89999997615814208984375) + 0.20999999344348907470703125, m_wood_uv.y * 0.02999999932944774627685546875)).x);
        float m_checks = mix(1.0, smoothstep(0.00999999977648258209228515625, 0.070000000298023223876953125, m_split), m_run);
        float3 m_wood = ((float3((*spvDescriptorSet3.material).m_bark_wood_color) * (0.800000011920928955078125 + (0.319999992847442626953125 * m_grain))) * mix(0.300000011920928955078125, 1.0, m_checks)) * (1.0 - (0.300000011920928955078125 * m_ray));
        m_wood = mix(m_wood * float3(0.920000016689300537109375, 0.86000001430511474609375, 0.7799999713897705078125), m_wood * float3(1.08000004291534423828125, 1.08000004291534423828125, 1.059999942779541015625), float3(smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_band)));
        float m_fine = m_fib;
        float m_stain = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 1.2999999523162841796875) + 0.37000000476837158203125, (m_wood_uv.y * 0.60000002384185791015625) + 0.10999999940395355224609375)).x;
        float m_blot = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.550000011920928955078125) + 0.12999999523162841796875, (m_wood_uv.y * 0.2199999988079071044921875) + 0.61000001430511474609375)).y;
        float m_bleach = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.699999988079071044921875) + 0.519999980926513671875, (m_wood_uv.y * 0.300000011920928955078125) + 0.0500000007450580596923828125)).x;
        float m_zn = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 0.89999997615814208984375) + 0.709999978542327880859375, (m_wood_uv.y * 0.449999988079071044921875) + 0.2899999916553497314453125)).x;
        float m_zone = 1.0 - smoothstep(0.0040000001899898052215576171875, 0.01400000043213367462158203125, abs(m_zn - 0.5));
        m_wood *= mix(1.10000002384185791015625, 0.800000011920928955078125, smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_stain));
        m_wood = mix(m_wood, m_wood * float3(0.5, 0.4199999868869781494140625, 0.36000001430511474609375), float3(0.800000011920928955078125 * smoothstep(0.5, 0.7200000286102294921875, m_blot)));
        m_wood = mix(m_wood, float3(dot(m_wood, float3(0.3300000131130218505859375))) * 1.25, float3(0.5 * smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_bleach)));
        m_wood = mix(m_wood, m_wood * float3(0.3499999940395355224609375, 0.2800000011920928955078125, 0.2199999988079071044921875), float3(m_knot));
        float2 m_gq = m_wood_uv * float2(4.0, 1.60000002384185791015625);
        float2 m_gc = floor(m_gq);
        float2 m_gl = fract(m_gq);
        float m_gh = fract(sin(dot(m_gc, float2(127.09999847412109375, 311.70001220703125))) * 43758.546875);
        float m_gallery = 0.0;
        if (m_gh < 0.449999988079071044921875)
        {
            float m_gx = 0.3499999940395355224609375 + (0.300000011920928955078125 * fract(m_gh * 7.309999942779541015625));
            float m_along = smoothstep(0.100000001490116119384765625, 0.180000007152557373046875, m_gl.y) * (1.0 - smoothstep(0.819999992847442626953125, 0.89999997615814208984375, m_gl.y));
            float m_mother = (1.0 - smoothstep(0.01200000010430812835693359375, 0.02999999932944774627685546875, abs(m_gl.x - m_gx))) * m_along;
            float m_side = abs(m_gl.x - m_gx);
            float m_wig = abs(fract((m_gl.y * 11.0) + (0.60000002384185791015625 * sin((m_side * 25.0) + (m_gh * 20.0)))) - 0.5);
            float m_larva = ((1.0 - smoothstep(0.02999999932944774627685546875, 0.070000000298023223876953125, m_wig)) * (1.0 - smoothstep(0.119999997317790985107421875, 0.300000011920928955078125, m_side))) * m_along;
            m_gallery = fast::max(m_mother, 0.699999988079071044921875 * m_larva);
        }
        m_wood *= (1.0 - (0.64999997615814208984375 * m_gallery));
        m_wood = mix(m_wood, float3(0.02999999932944774627685546875, 0.02500000037252902984619140625, 0.0199999995529651641845703125), float3(0.85000002384185791015625 * m_zone));
        if ((*spvDescriptorSet3.material).m_bark_stripped_age >= 0.0)
        {
            float m_t = (*spvDescriptorSet3.material).m_bark_stripped_age;
            float3 m_c = mix(float3(0.689999997615814208984375, 0.17000000178813934326171875, 0.0199999995529651641845703125), float3(0.17000000178813934326171875, 0.02500000037252902984619140625, 0.008000000379979610443115234375), float3(smoothstep(0.0, 0.119999997317790985107421875, m_t)));
            m_c = mix(m_c, float3(0.032999999821186065673828125, 0.0130000002682209014892578125, 0.008000000379979610443115234375), float3(smoothstep(0.119999997317790985107421875, 1.0, m_t)));
            m_c = mix(m_c, float3(0.1500000059604644775390625, 0.0900000035762786865234375, 0.054999999701976776123046875), float3(smoothstep(1.0, 7.0, m_t)));
            float m_tone = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wood_uv * float2(1.7000000476837158203125, 0.60000002384185791015625)) + float2(0.20999999344348907470703125, 0.4000000059604644775390625))).y;
            float m_crk = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wood_uv * float2(7.0, 2.2000000476837158203125)) + float2(0.569999992847442626953125, 0.119999997317790985107421875))).x;
            float m_lines = 1.0 - smoothstep(0.014999999664723873138427734375, 0.0500000007450580596923828125, abs(m_crk - 0.5));
            m_c *= mix(0.85000002384185791015625, 1.12000000476837158203125, m_tone);
            m_c *= (1.0 - ((0.550000011920928955078125 * smoothstep(0.5, 5.0, m_t)) * m_lines));
            m_wood = m_c;
            m_bark_wood_n = float3(0.5, 0.5, 1.0);
        }
        float m_wchar = fast::clamp(((-in.uv2_interp.y) - 0.5) / 1.5, 0.0, 1.0);
        float m_char_w = 0.0;
        float m_char_h0 = 0.0;
        float m_char_h1 = 0.0;
        if (m_wchar > 0.0)
        {
            float m_wch_n = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 3.099999904632568359375) + 0.17000000178813934326171875, (m_wood_uv.y * 0.800000011920928955078125) + 0.5299999713897705078125)).y;
            float m_wch = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_wchar + (0.4000000059604644775390625 * (m_wch_n - 0.5)));
            float m_cw_n = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_wood_uv.x * 2.2999999523162841796875) + 0.61000001430511474609375, (m_wood_uv.y * 0.89999997615814208984375) + 0.2700000107288360595703125)).x;
            float m_cx = (m_kux * 13.0) + (0.89999997615814208984375 * m_cw_n);
            float m_col = floor(m_cx);
            float m_colh = fract(sin((m_col * 91.6999969482421875) + 13.1000003814697265625) * 43758.546875);
            float m_cy = ((m_wood_uv.y * (3.0 + (2.0 * m_colh))) + (m_colh * 7.0)) + (0.5 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_col * 0.1369999945163726806640625, m_wood_uv.y * 0.699999988079071044921875)).y);
            float m_ex = abs(fract(m_cx) - 0.5);
            float m_ey = abs(fract(m_cy) - 0.5);
            float m_blk = smoothstep(0.014999999664723873138427734375, 0.0599999986588954925537109375, 0.5 - m_ex) * smoothstep(0.0199999995529651641845703125, 0.07999999821186065673828125, 0.5 - m_ey);
            m_blk = mix(1.0, m_blk, 1.0 - smoothstep(0.300000011920928955078125, 0.699999988079071044921875, fast::max(fwidth(m_cx), fwidth(m_cy))));
            float m_dome = (1.0 - (2.0 * m_ex)) * (1.0 - (2.0 * m_ey));
            float3 m_char_c = ((float3(0.04500000178813934326171875, 0.041000001132488250732421875, 0.037000000476837158203125) * mix(0.300000011920928955078125, 1.0, m_blk)) * (0.800000011920928955078125 + (0.3499999940395355224609375 * m_dome))) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_wch_n));
            m_wood = mix(m_wood, m_char_c, float3(m_wch));
            float m_ex1 = abs(fract(m_cx + 0.05200000107288360595703125) - 0.5);
            float m_blk1 = smoothstep(0.014999999664723873138427734375, 0.0599999986588954925537109375, 0.5 - m_ex1) * smoothstep(0.0199999995529651641845703125, 0.07999999821186065673828125, 0.5 - m_ey);
            m_char_w = m_wch;
            m_char_h0 = (0.5 * m_blk) + (0.300000011920928955078125 * m_dome);
            m_char_h1 = (0.5 * m_blk1) + ((0.300000011920928955078125 * (1.0 - (2.0 * m_ex1))) * (1.0 - (2.0 * m_ey)));
        }
        float2 m_wood_scan_slope = float2(0.0);
        if ((*spvDescriptorSet3.material).m_wood_scan_strength > 0.0)
        {
            float2 m_wuv = (m_wood_uv * (*spvDescriptorSet3.material).m_wood_scan_scale) + in.m_bark_scan_off.yx;
            float3 m_w1 = spvDescriptorSet3.m_wood_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_wuv).xyz;
            float3 m_w2 = spvDescriptorSet3.m_wood_scan.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, ((m_wuv * 0.829999983310699462890625) + float2(0.2899999916553497314453125, 0.709999978542327880859375))).xyz;
            float m_wmx = smoothstep(0.300000011920928955078125, 0.699999988079071044921875, spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wood_uv * float2(0.2700000107288360595703125, 0.0599999986588954925537109375)) + float2(0.10999999940395355224609375, 0.829999983310699462890625))).y);
            float3 m_wd = mix(m_w1, m_w2, float3(m_wmx));
            float m_wk = (*spvDescriptorSet3.material).m_wood_scan_strength * (1.0 - m_char_w);
            m_wood *= mix(1.0, m_wd.x * 2.0, m_wk);
            m_wood_scan_slope = ((m_wd.yz - float2(0.5)) * 2.0) * m_wk;
        }
        float m_rim = smoothstep(0.25, 0.4699999988079071044921875, m_bare_field) * (1.0 - m_bark_bare);
        albedo_highp *= (1.0 - (0.449999988079071044921875 * m_rim));
        albedo_highp = mix(albedo_highp, m_wood, float3(m_bark_bare));
        roughness_highp = mix(roughness_highp, 0.800000011920928955078125, m_bark_bare);
        float m_du = 0.0040000001899898052215576171875;
        float m_split1 = abs(fract(((m_kux + m_du) * 5.0) + (1.2000000476837158203125 * m_wander)) - 0.5);
        float m_c1 = mix(1.0, smoothstep(0.00999999977648258209228515625, 0.070000000298023223876953125, m_split1), m_run);
        float m_bx1 = m_bx + (m_du * 38.0);
        float m_band1 = (0.60000002384185791015625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2((m_kux + m_du) * 9.0, m_wood_uv.y * 0.699999988079071044921875)).x) + (0.4000000059604644775390625 * spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(((m_kux + m_du) * 31.0) + 0.4000000059604644775390625, m_wood_uv.y * 1.5)).x);
        float m_h0 = ((0.60000002384185791015625 * m_band) + m_checks) - (0.60000002384185791015625 * m_gallery);
        float m_h1 = ((0.60000002384185791015625 * m_band1) + m_c1) - (0.60000002384185791015625 * m_gallery);
        m_h0 = mix(m_h0, 1.60000002384185791015625 * m_char_h0, m_char_w);
        m_h1 = mix(m_h1, 1.60000002384185791015625 * m_char_h1, m_char_w);
        float m_fib_n = (0.100000001490116119384765625 * cos(6.283199787139892578125 * m_fx)) * (1.0 - smoothstep(0.25, 0.60000002384185791015625, m_fw));
        m_bark_wood_n = float3(fast::clamp((0.5 - ((m_h1 - m_h0) * 4.0)) - m_fib_n, 0.0, 1.0), 0.5, 1.0);
        float3 _10770 = m_bark_wood_n;
        float2 _10777 = fast::clamp(_10770.xy + (m_wood_scan_slope * 0.5), float2(0.0), float2(1.0));
        m_bark_wood_n.x = _10777.x;
        m_bark_wood_n.y = _10777.y;
    }
    float m_silt = fast::clamp(((-in.uv2_interp.x) - 0.5) / 1.5, 0.0, 1.0);
    if (m_silt > 0.0)
    {
        float m_relief = spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z;
        float m_sn = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(2.2999999523162841796875, 0.699999988079071044921875)) + float2(0.189999997615814208984375, 0.769999980926513671875))).x;
        float m_sn2 = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(9.0, 2.5)) + float2(0.61000001430511474609375, 0.070000000298023223876953125))).y;
        float m_cover = smoothstep(0.3499999940395355224609375, 0.75, ((m_silt * (1.60000002384185791015625 - (1.5 * m_relief))) + (0.300000011920928955078125 * (m_sn - 0.5))) + (0.119999997317790985107421875 * (m_sn2 - 0.5)));
        float3 m_silt_c = float3(0.12999999523162841796875, 0.104999996721744537353515625, 0.07500000298023223876953125) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_sn));
        m_silt_c = mix(m_silt_c, albedo_highp * float3(1.25, 1.10000002384185791015625, 0.89999997615814208984375), float3(0.3499999940395355224609375 * (1.0 - smoothstep(0.4000000059604644775390625, 0.800000011920928955078125, m_cover))));
        m_cover *= 0.85000002384185791015625;
        float m_band_1 = smoothstep(0.60000002384185791015625, 0.89999997615814208984375, m_silt) * (1.0 - smoothstep(0.89999997615814208984375, 1.0, m_silt));
        m_silt_c *= (1.0 - (0.25 * m_band_1));
        albedo_highp = mix(albedo_highp, m_silt_c, float3(m_cover));
        roughness_highp = mix(roughness_highp, 0.949999988079071044921875, m_cover);
    }
    float3 m_fire_w = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float2 param_4 = m_fire_w.xz;
    float4 m_fire_s = m_fire_state_at(param_4, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    if (m_fire_s.x > 0.0)
    {
        float m_fire_edge = spvDescriptorSet3.m_lichen_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_base_uv * float2(1.2999999523162841796875, 0.4000000059604644775390625)) + float2(0.569999992847442626953125, 0.20999999344348907470703125))).x;
        float m_reach = m_fire_s.z * (0.699999988079071044921875 + (0.60000002384185791015625 * m_fire_edge));
        float m_charred = m_fire_s.x * (1.0 - smoothstep(0.800000011920928955078125, 1.0, (m_fire_w.y - in.m_bark_tree_y) / fast::max(m_reach, 0.0199999995529651641845703125)));
        float m_plates = spvDescriptorSet3.m_texture_roughness.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).z;
        albedo_highp = mix(albedo_highp, mix(albedo_highp * 0.25, float3(0.02999999932944774627685546875, 0.026000000536441802978515625, 0.02300000004470348358154296875), float3(smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_plates))), float3(m_charred));
        roughness_highp = mix(roughness_highp, 0.89999997615814208984375, m_charred);
        m_bark_bare *= (1.0 - m_charred);
        float m_fire_low = 1.0 - smoothstep(0.1500000059604644775390625, 0.5, m_fire_w.y - in.m_bark_tree_y);
        float m_fire_cracks = 1.0 - smoothstep(0.20000000298023223876953125, 0.449999988079071044921875, m_plates);
        float param_5 = m_fire_s.y;
        m_fire_bark_emit = (((m_fire_glow_color(param_5) * m_charred) * m_fire_low) * (0.1500000059604644775390625 + (0.85000002384185791015625 * m_fire_cracks))) * 3.0;
    }
    normal_map_highp = spvDescriptorSet3.m_texture_normal.sample(spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv).xyz;
    normal_map_depth_highp = (*spvDescriptorSet3.material).m_normal_scale;
    float3 _10991 = normal_map_highp;
    float2 _10998 = fast::clamp(_10991.xy + (m_bark_scan_slope * 0.5), float2(0.0), float2(1.0));
    normal_map_highp.x = _10998.x;
    normal_map_highp.y = _10998.y;
    normal_map_highp = mix(normal_map_highp, m_bark_wood_n, float3(m_bark_bare * 0.85000002384185791015625));
    float3 param_6 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float param_7 = m_weather_rain_sample(param_6, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_rain_map).w;
    float param_8 = 0.300000011920928955078125;
    float param_9 = metallic_highp;
    float3 param_10 = albedo_highp;
    float param_11 = roughness_highp;
    float param_12 = specular_highp;
    float _11031 = m_weather_glaze_apply(param_7, param_8, param_9, param_10, param_11, param_12);
    albedo_highp = param_10;
    roughness_highp = param_11;
    specular_highp = param_12;
    float m_glaze_fill = _11031;
    normal_map_depth_highp *= (1.0 - m_glaze_fill);
    float3 m_snow_n_geo = fast::normalize((inv_view_matrix * float4(normal_highp, 0.0)).xyz);
    float3 m_snow_n = m_snow_n_geo;
    float3 m_snow_nm = float3((normal_map_highp.xy * 2.0) - float2(1.0), 0.0);
    m_snow_nm.z = sqrt(fast::max(0.0, 1.0 - dot(m_snow_nm.xy, m_snow_nm.xy)));
    m_snow_n = fast::normalize((inv_view_matrix * float4(fast::normalize(mix(normal_highp, ((tangent_highp * m_snow_nm.x) + (binormal_highp * m_snow_nm.y)) + (normal_highp * m_snow_nm.z), float3(normal_map_depth_highp))), 0.0)).xyz);
    float4 m_snow_s = float4((*spvDescriptorSet3.material).m_snow_amount, 0.85000002384185791015625, 0.0, 1.0);
    float3 param_13 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    m_snow_s = m_snow_cover_at(param_13, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
    m_snow_s.x *= (*spvDescriptorSet3.material).m_snow_amount;
    float param_14 = m_snow_s.x;
    float param_15 = (*spvDescriptorSet3.material).m_snow_max_slope;
    float3 param_16 = m_snow_n_geo;
    float3 param_17 = m_snow_n;
    float m_snow = m_snow_cover_weight(param_14, param_15, param_16, param_17);
    float m_snow_wet = m_snow_s.z;
    float m_snow_specular = specular_highp;
    float param_18 = m_snow;
    float param_19 = m_snow_s.y;
    float param_20 = m_snow_wet;
    float3 param_21 = albedo_highp;
    float param_22 = roughness_highp;
    float param_23 = metallic_highp;
    float param_24 = m_snow_specular;
    m_snow_cover_apply(param_18, param_19, param_20, param_21, param_22, param_23, param_24);
    albedo_highp = param_21;
    roughness_highp = param_22;
    metallic_highp = param_23;
    m_snow_specular = param_24;
    specular_highp = m_snow_specular;
    normal_map_highp = mix(normal_map_highp, float3(0.5, 0.5, 1.0), float3(m_snow));
    float m_snow_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
    float _11170;
    if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
    {
        _11170 = m_snow_pix;
    }
    else
    {
        _11170 = length(vertex0) * m_snow_pix;
    }
    float m_snow_fp = _11170;
    float3 param_25 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float3 param_26 = m_snow_n_geo;
    float param_27 = m_snow_fp;
    float param_28 = m_snow;
    float param_29 = m_snow_wet;
    float4x4 param_30 = read_view_matrix;
    float3 param_31 = tangent_highp;
    float3 param_32 = binormal_highp;
    float3 param_33 = normal_highp;
    float3 param_34 = normal_map_highp;
    float param_35 = normal_map_depth_highp;
    float param_36 = clearcoat_highp;
    float param_37 = clearcoat_roughness_highp;
    float param_38 = roughness_highp;
    float3 param_39 = specular_normal;
    m_snow_glint_apply_specular(param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
    normal_highp = param_33;
    normal_map_highp = param_34;
    normal_map_depth_highp = param_35;
    clearcoat_highp = param_36;
    clearcoat_roughness_highp = param_37;
    roughness_highp = param_38;
    specular_normal = param_39;
    emission_highp += m_fire_bark_emit;
    float3 view = view_highp;
    float3 albedo = albedo_highp;
    float3 backlight = backlight_highp;
    float4 transmittance_color = transmittance_color_highp;
    float transmittance_depth = transmittance_depth_highp;
    float transmittance_boost = transmittance_boost_highp;
    float metallic = metallic_highp;
    float specular = specular_highp;
    float3 emission = emission_highp;
    float roughness = roughness_highp;
    float rim = rim_highp;
    float rim_tint = rim_tint_highp;
    float clearcoat = clearcoat_highp;
    float clearcoat_roughness = clearcoat_roughness_highp;
    float anisotropy = anisotropy_highp;
    float2 anisotropy_flow = anisotropy_flow_highp;
    float ao = ao_highp;
    float ao_light_affect = ao_light_affect_highp;
    float alpha = alpha_highp;
    float normal_map_depth = normal_map_depth_highp;
    float sss_strength = sss_strength_highp;
    float4 fog = fog_highp;
    float3 binormal = binormal_highp;
    float3 tangent = tangent_highp;
    float3 normal = normal_highp;
    float4 color = color_highp;
    float3 normal_map = normal_map_highp;
    float3 geo_normal = fast::normalize(normal);
    float3 _11285 = normal_map;
    float2 _11289 = (_11285.xy * 2.0) - float2(1.0);
    normal_map.x = _11289.x;
    normal_map.y = _11289.y;
    normal_map.z = sqrt(fast::max(0.0, 1.0 - dot(normal_map.xy, normal_map.xy)));
    normal = fast::normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), float3(normal_map_depth)));
    bool _11323 = !sc_disable_fog(draw_call);
    bool _11330;
    if (_11323)
    {
        _11330 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _11330 = _11323;
    }
    if (_11330)
    {
        float3 param_40 = vertex0;
        fog = fog_process(param_40, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.radiance_octmap);
    }
    if (sc_use_volumetric_fog(draw_call))
    {
        float2 fog_uv = screen_uv;
        float2 param_41 = fog_uv;
        float param_42 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_41, param_42, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(fog.xyz * fog.w, 1.0 - fog.w);
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _11383 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _11383.x;
            res.y = _11383.y;
            res.z = _11383.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _11404 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _11404.x;
            res.y = _11404.y;
            res.z = _11404.z;
        }
        float opacity = 1.0 - res.w;
        float3 _11417;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _11417 = res.xyz / float3(opacity);
        }
        else
        {
            _11417 = float3(0.0);
        }
        fog = float4(_11417, opacity);
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_43 = 8u;
    uint decal_count = sc_decals(param_43, draw_call);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _11459;
    float _11516;
    float _11530;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _11459 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _11459 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _11459;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _11501 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _11508;
        if (!_11501)
        {
            _11508 = any(uv_local > float3(1.0));
        }
        else
        {
            _11508 = _11501;
        }
        if (_11508)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _11516 = uv_local.y;
        }
        else
        {
            _11516 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _11530 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _11530 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _11516, _11530);
        if ((*spvDescriptorSet0.decals).data[decal_index].normal_fade > 0.0)
        {
            fade *= smoothstep((*spvDescriptorSet0.decals).data[decal_index].normal_fade, 1.0, (dot(geo_normal, float3((*spvDescriptorSet0.decals).data[decal_index].normal)) * 0.5) + 0.5);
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
            albedo = mix(albedo, decal_albedo.xyz, float3(decal_albedo.w * (*spvDescriptorSet0.decals).data[decal_index].albedo_mix));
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
                float3 _11720 = decal_normal;
                float2 _11726 = (_11720.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _11726.x;
                decal_normal.y = _11726.y;
                decal_normal.z = sqrt(fast::max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
                decal_normal = ((*spvDescriptorSet0.decals).data[decal_index].normal_xform * decal_normal.xzy).xyz;
                normal = fast::normalize(mix(normal, decal_normal, float3(decal_albedo.w)));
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
                ao = mix(ao, decal_orm.x, decal_albedo.w);
                roughness = mix(roughness, decal_orm.y, decal_albedo.w);
                metallic = mix(metallic, decal_orm.z, decal_albedo.w);
            }
        }
        if (any((*spvDescriptorSet0.decals).data[decal_index].emission_rect != float4(0.0)))
        {
            if (sc_decal_use_mipmaps(draw_call))
            {
                emission += ((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), gradient2d(ddx * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw, ddy * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
            else
            {
                emission += ((spvDescriptorSet0.decal_atlas_srgb.sample(spvDescriptorSet1.decal_sampler, ((uv_local.xz * (*spvDescriptorSet0.decals).data[decal_index].emission_rect.zw) + (*spvDescriptorSet0.decals).data[decal_index].emission_rect.xy), level(0.0)).xyz * (*spvDescriptorSet0.decals).data[decal_index].emission_energy) * fade);
            }
        }
    }
    if (sc_scene_roughness_limiter_enabled(draw_call))
    {
        float3 dn = normal;
        float3 dndu = dfdx(dn);
        float3 dndv = dfdy(dn);
        float roughness2 = roughness * roughness;
        float variance = (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_amount * (dot(dndu, dndu) + dot(dndv, dndv));
        float kernelRoughness2 = fast::min(2.0 * variance, (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_limit);
        float filteredRoughness2 = fast::min(1.0, roughness2 + kernelRoughness2);
        roughness = sqrt(filteredRoughness2);
    }
    float3 indirect_specular_light = float3(0.0);
    float3 energy_compensation = float3(1.0);
    float3 direct_specular_light = float3(0.0);
    float3 diffuse_light = float3(0.0);
    float3 ambient_light = float3(0.0);
    emission *= (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
    float3 indirect_normal = normal;
    float3 param_44 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
    float3 param_45 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
    float sky_light_clouds = cloud_sky_light(param_44, param_45, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture);
    if (sc_scene_use_reflection_cubemap(draw_call))
    {
        float3 ref_vec = reflect(-view, indirect_normal);
        ref_vec = mix(ref_vec, indirect_normal, float3(roughness * roughness));
        float horizon = fast::min(1.0 + dot(ref_vec, indirect_normal), 1.0);
        ref_vec = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * ref_vec;
        float lod = sqrt(roughness) * 7.0;
        float3 param_46 = ref_vec;
        float2 param_47 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_46, param_47);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
        indirect_specular_light *= (horizon * horizon);
    }
    float3 cc_specular_light = float3(0.0);
    float3 cc_ref_vec = float3(0.0);
    if (sc_scene_use_reflection_cubemap(draw_call))
    {
        cc_ref_vec = reflect(-view, geo_normal);
        cc_ref_vec = mix(cc_ref_vec, geo_normal, float3(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness)));
        float3 cc_radiance_ref_vec = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * cc_ref_vec;
        float roughness_lod = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness)) * 7.0;
        float3 param_48 = cc_radiance_ref_vec;
        float2 param_49 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv_1 = vec3_to_oct_with_border(param_48, param_49);
        float3 clearcoat_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv_1, level(roughness_lod)).xyz;
        cc_specular_light += fast::min(clearcoat_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(4.2535293329816107476463022935565e+37));
    }
    if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 128u) != 0u)
    {
        uint index = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset;
        float3 wnormal = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * indirect_normal;
        float norm = (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization;
        ambient_light += (((*spvDescriptorSet0.lightmap_captures).data[index].sh[0].xyz * 0.88622701168060302734375) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[1].xyz * 1.02332699298858642578125) * wnormal.y) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[2].xyz * 1.02332699298858642578125) * wnormal.z) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[3].xyz * 1.02332699298858642578125) * wnormal.x) * norm);
        ambient_light += (((((*spvDescriptorSet0.lightmap_captures).data[index].sh[4].xyz * 0.85808598995208740234375) * wnormal.x) * wnormal.y) * norm);
        ambient_light += (((((*spvDescriptorSet0.lightmap_captures).data[index].sh[5].xyz * 0.85808598995208740234375) * wnormal.y) * wnormal.z) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[6].xyz * 0.2477079927921295166015625) * (((3.0 * wnormal.z) * wnormal.z) - 1.0)) * norm);
        ambient_light += (((((*spvDescriptorSet0.lightmap_captures).data[index].sh[7].xyz * 0.85808598995208740234375) * wnormal.x) * wnormal.z) * norm);
        ambient_light += ((((*spvDescriptorSet0.lightmap_captures).data[index].sh[8].xyz * 0.429042994976043701171875) * ((wnormal.x * wnormal.x) - (wnormal.y * wnormal.y))) * norm);
    }
    else
    {
        if (((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u)
        {
            bool uses_sh = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 512u) != 0u;
            uint ofs = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset & 65535u;
            uint slice = (*spvDescriptorSet1.instances).data[draw_call.instance_index].gi_offset >> uint(16);
            float2 _12326 = (uv2 * (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.zw) + (*spvDescriptorSet1.instances).data[draw_call.instance_index].lightmap_uv_scale.xy;
            float3 uvw;
            uvw.x = _12326.x;
            uvw.y = _12326.y;
            uvw.z = float(slice);
            if (uses_sh)
            {
                uvw.z *= 4.0;
                float3 lm_light_l0;
                float3 lm_light_l1n1;
                float3 lm_light_l1_0;
                float3 lm_light_l1p1;
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_50 = uvw + float3(0.0);
                    float2 param_51 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _12363 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_50, param_51, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l0 = _12363.xyz;
                    float3 param_52 = uvw + float3(0.0, 0.0, 1.0);
                    float2 param_53 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _12375 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_52, param_53, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1n1 = (_12375.xyz - float3(0.5)) * 2.0;
                    float3 param_54 = uvw + float3(0.0, 0.0, 2.0);
                    float2 param_55 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _12390 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_54, param_55, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1_0 = (_12390.xyz - float3(0.5)) * 2.0;
                    float3 param_56 = uvw + float3(0.0, 0.0, 3.0);
                    float2 param_57 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _12405 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_56, param_57, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    lm_light_l1p1 = (_12405.xyz - float3(0.5)) * 2.0;
                }
                else
                {
                    float3 _12416 = uvw + float3(0.0);
                    lm_light_l0 = spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _12416.xy, uint(rint(_12416.z)), level(0.0)).xyz;
                    float3 _12425 = uvw + float3(0.0, 0.0, 1.0);
                    lm_light_l1n1 = (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _12425.xy, uint(rint(_12425.z)), level(0.0)).xyz - float3(0.5)) * 2.0;
                    float3 _12436 = uvw + float3(0.0, 0.0, 2.0);
                    lm_light_l1_0 = (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _12436.xy, uint(rint(_12436.z)), level(0.0)).xyz - float3(0.5)) * 2.0;
                    float3 _12447 = uvw + float3(0.0, 0.0, 3.0);
                    lm_light_l1p1 = (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, _12447.xy, uint(rint(_12447.z)), level(0.0)).xyz - float3(0.5)) * 2.0;
                }
                float3 n = fast::normalize((*spvDescriptorSet0.lightmaps).data[ofs].normal_xform * indirect_normal);
                float exposure_normalization = (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization;
                ambient_light += (lm_light_l0 * exposure_normalization);
                ambient_light += ((((lm_light_l1n1 * n.y) * lm_light_l0) * exposure_normalization) * 4.0);
                ambient_light += ((((lm_light_l1_0 * n.z) * lm_light_l0) * exposure_normalization) * 4.0);
                ambient_light += ((((lm_light_l1p1 * n.x) * lm_light_l0) * exposure_normalization) * 4.0);
            }
            else
            {
                if (sc_use_lightmap_bicubic_filter(draw_call))
                {
                    float3 param_58 = uvw;
                    float2 param_59 = (*spvDescriptorSet0.lightmaps).data[ofs].light_texture_size;
                    float4 _12514 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[ofs], param_58, param_59, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    ambient_light += (_12514.xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
                else
                {
                    ambient_light += (spvDescriptorSet1.lightmap_textures[ofs].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw.xy, uint(rint(uvw.z)), level(0.0)).xyz * (*spvDescriptorSet0.lightmaps).data[ofs].exposure_normalization);
                }
            }
        }
    }
    if (sc_use_ssao(draw_call))
    {
        float2 param_60 = screen_uv;
        float ssao = spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_60, (*spvDescriptorSet1.scene_data_block))).x;
        ao = fast::min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, fast::max(ao_light_affect, (*spvDescriptorSet1.scene_data_block).data.ssao_light_affect), (*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect);
    }
    uint param_61 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_61, draw_call);
    if (reflection_probe_count > 0u)
    {
        float4 reflection_accum = float4(0.0);
        float4 ambient_accum = float4(0.0);
        float4 cc_reflection_accum = float4(0.0);
        float3 bent_normal = normal;
        float3 ref_vec_1 = fast::normalize(reflect(-view, bent_normal));
        ref_vec_1 = mix(ref_vec_1, bent_normal, float3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _12609;
        for (uint i_1 = 0u; i_1 < reflection_probe_count; i_1++)
        {
            if (i_1 > 3u)
            {
                _12609 = (reflection_indices.y >> ((i_1 - 4u) * 8u)) & 255u;
            }
            else
            {
                _12609 = (reflection_indices.x >> (i_1 * 8u)) & 255u;
            }
            uint reflection_index = _12609;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _12634 = reflection_accum.w >= 1.0;
            bool _12640;
            if (_12634)
            {
                _12640 = cc_reflection_accum.w >= 1.0;
            }
            else
            {
                _12640 = _12634;
            }
            bool _12646;
            if (_12640)
            {
                _12646 = ambient_accum.w >= 1.0;
            }
            else
            {
                _12646 = _12640;
            }
            if (_12646)
            {
                break;
            }
            uint param_62 = reflection_index;
            float3 param_63 = vertex0;
            float3 param_64 = ref_vec_1;
            float3 param_65 = normal;
            float param_66 = roughness;
            float3 param_67 = ambient_light;
            float3 param_68 = cc_ref_vec;
            float param_69 = mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, clearcoat_roughness);
            float4 param_70 = cc_reflection_accum;
            float4 param_71 = ambient_accum;
            float4 param_72 = reflection_accum;
            reflection_process(param_62, param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, param_71, param_72, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            cc_reflection_accum = param_70;
            ambient_accum = param_71;
            reflection_accum = param_72;
        }
        if (ambient_accum.w < 1.0)
        {
            float _12686 = ambient_accum.w;
            float4 _12689 = ambient_accum;
            float3 _12691 = (ambient_light * (1.0 - _12686)) + _12689.xyz;
            ambient_accum.x = _12691.x;
            ambient_accum.y = _12691.y;
            ambient_accum.z = _12691.z;
        }
        if (reflection_accum.w < 1.0)
        {
            float _12705 = reflection_accum.w;
            float4 _12708 = reflection_accum;
            float3 _12710 = (indirect_specular_light * (1.0 - _12705)) + _12708.xyz;
            reflection_accum.x = _12710.x;
            reflection_accum.y = _12710.y;
            reflection_accum.z = _12710.z;
        }
        if (cc_reflection_accum.w < 1.0)
        {
            float4 _12727 = cc_reflection_accum;
            float3 _12729 = (cc_specular_light * (1.0 - reflection_accum.w)) + _12727.xyz;
            cc_reflection_accum.x = _12729.x;
            cc_reflection_accum.y = _12729.y;
            cc_reflection_accum.z = _12729.z;
        }
        if (reflection_accum.w > 0.0)
        {
            indirect_specular_light = reflection_accum.xyz;
        }
        if (cc_reflection_accum.w > 0.0)
        {
            cc_specular_light = cc_reflection_accum.xyz;
        }
    }
    ambient_light *= ao;
    float specular_occlusion = (((ambient_light.x * 0.300000011920928955078125) + (ambient_light.y * 0.589999973773956298828125)) + (ambient_light.z * 0.10999999940395355224609375)) * 2.0;
    specular_occlusion = fast::min(specular_occlusion * 4.0, 1.0);
    float reflective_f = (1.0 - roughness) * metallic;
    specular_occlusion = fast::max(fast::min((reflective_f * specular_occlusion) * 10.0, 1.0), specular_occlusion);
    indirect_specular_light *= specular_occlusion;
    ambient_light *= albedo;
    ao = mix(1.0, ao, ao_light_affect);
    float param_73 = metallic;
    float param_74 = specular;
    float3 param_75 = albedo;
    float3 f0 = F0(param_73, param_74, param_75);
    float3 param_76 = f0;
    f0 = mix(f0, f0_Clear_Coat_To_Surface(param_76), float3(clearcoat));
    float4 r = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * roughness) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
    float ndotv = fast::clamp(dot(normal, view), 0.0, 1.0);
    float a004 = (fast::min(r.x * r.x, exp2((-9.27999973297119140625) * ndotv)) * r.x) + r.y;
    float2 env = (float2(-1.03999996185302734375, 1.03999996185302734375) * a004) + r.zw;
    energy_compensation = float3(1.0) + (f0 * ((1.0 / (env.x + env.y)) - 1.0));
    indirect_specular_light *= (energy_compensation * ((f0 * env.x) + float3(env.y * fast::clamp(50.0 * f0.y, metallic, 1.0))));
    float geo_NdotV = fast::max(dot(geo_normal, view), 9.9999997473787516355514526367188e-05);
    float param_77 = geo_NdotV;
    float NdotV5 = SchlickFresnel(param_77);
    float F = mix(0.039999999105930328369140625, 1.0, NdotV5) * clearcoat;
    float cc_attenuation = 1.0 - F;
    ambient_light *= cc_attenuation;
    indirect_specular_light *= cc_attenuation;
    indirect_specular_light += (cc_specular_light * F);
    uint param_78 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_78, draw_call);
    if (directional_lights_count > 0u)
    {
        float shadowmask = 1.0;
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
                    float3 param_79 = uvw_1;
                    float2 param_80 = (*spvDescriptorSet0.lightmaps).data[ofs_1].light_texture_size;
                    float4 _12975 = textureArray_bicubic(spvDescriptorSet1.lightmap_textures[8u + ofs_1], param_79, param_80, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
                    shadowmask = _12975.x;
                }
                else
                {
                    shadowmask = spvDescriptorSet1.lightmap_textures[8u + ofs_1].sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, uvw_1.xy, uint(rint(uvw_1.z)), level(0.0)).x;
                }
            }
        }
        spvUnsafeArray<float, 8> shadows;
        if (shadowmask_mode != 3u)
        {
            float4 pssm_coord;
            float blur_factor;
            float pssm_blend;
            float blur_factor2;
            for (uint i_2 = 0u; i_2 < directional_lights_count; i_2++)
            {
                if (!(((*spvDescriptorSet0.directional_lights).data[i_2].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
                {
                    continue;
                }
                bool _13016 = (*spvDescriptorSet0.directional_lights).data[i_2].bake_mode == 1u;
                bool _13025;
                if (_13016)
                {
                    _13025 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
                }
                else
                {
                    _13025 = _13016;
                }
                if (_13025)
                {
                    continue;
                }
                float shadow = 1.0;
                if ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_opacity > 0.001000000047497451305389404296875)
                {
                    float depth_z = -vertex0.z;
                    float3 light_dir = float3((*spvDescriptorSet0.directional_lights).data[i_2].direction);
                    float3 base_normal_bias = geo_normal * (1.0 - fast::max(0.0, dot(light_dir, -geo_normal)));
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                    {
                        float4 v = float4(vertex0, 1.0);
                        float3 normal_bias = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.x;
                        normal_bias -= (light_dir * dot(light_dir, normal_bias));
                        normal_bias += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.x + directional_shadow_offset));
                        float4 _13089 = v;
                        float3 _13091 = _13089.xyz + normal_bias;
                        v.x = _13091.x;
                        v.y = _13091.y;
                        v.z = _13091.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix1 * v;
                        blur_factor = 1.0;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                        {
                            float4 v_1 = float4(vertex0, 1.0);
                            float3 normal_bias_1 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y;
                            normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                            normal_bias_1 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _13142 = v_1;
                            float3 _13144 = _13142.xyz + normal_bias_1;
                            v_1.x = _13144.x;
                            v_1.y = _13144.y;
                            v_1.z = _13144.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_1;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                            {
                                float4 v_2 = float4(vertex0, 1.0);
                                float3 normal_bias_2 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z;
                                normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                                normal_bias_2 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _13200 = v_2;
                                float3 _13202 = _13200.xyz + normal_bias_2;
                                v_2.x = _13202.x;
                                v_2.y = _13202.y;
                                v_2.z = _13202.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_2;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                float4 v_3 = float4(vertex0, 1.0);
                                float3 normal_bias_3 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w;
                                normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                                normal_bias_3 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                float4 _13251 = v_3;
                                float3 _13253 = _13251.xyz + normal_bias_3;
                                v_3.x = _13253.x;
                                v_3.y = _13253.y;
                                v_3.z = _13253.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_3;
                                blur_factor = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    uint param_81 = i_2;
                    bool blend_split = sc_directional_light_blend_split(param_81, draw_call);
                    float blend_split_weight = float(blend_split);
                    float2 param_82 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                    float4 param_83 = pssm_coord;
                    float param_84 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_82, param_83, param_84, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    if (blend_split)
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x)
                        {
                            float4 v_4 = float4(vertex0, 1.0);
                            float3 normal_bias_4 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.y;
                            normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                            normal_bias_4 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.y + directional_shadow_offset));
                            float4 _13345 = v_4;
                            float3 _13347 = _13345.xyz + normal_bias_4;
                            v_4.x = _13347.x;
                            v_4.y = _13347.y;
                            v_4.z = _13347.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix2 * v_4;
                            pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x, depth_z);
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y)
                            {
                                float4 v_5 = float4(vertex0, 1.0);
                                float3 normal_bias_5 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.z;
                                normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                                normal_bias_5 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.z + directional_shadow_offset));
                                float4 _13418 = v_5;
                                float3 _13420 = _13418.xyz + normal_bias_5;
                                v_5.x = _13420.x;
                                v_5.y = _13420.y;
                                v_5.z = _13420.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix3 * v_5;
                                pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.y, depth_z);
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z;
                            }
                            else
                            {
                                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z)
                                {
                                    float4 v_6 = float4(vertex0, 1.0);
                                    float3 normal_bias_6 = base_normal_bias * (*spvDescriptorSet0.directional_lights).data[i_2].shadow_normal_bias.w;
                                    normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                    normal_bias_6 += (light_dir * ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_bias.w + directional_shadow_offset));
                                    float4 _13489 = v_6;
                                    float3 _13491 = _13489.xyz + normal_bias_6;
                                    v_6.x = _13491.x;
                                    v_6.y = _13491.y;
                                    v_6.z = _13491.z;
                                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_matrix4 * v_6;
                                    pssm_blend = smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.z, depth_z);
                                    blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_2].shadow_split_offsets.w;
                                }
                                else
                                {
                                    pssm_blend = 0.0;
                                    blur_factor2 = 1.0;
                                }
                            }
                        }
                        pssm_coord /= float4(pssm_coord.w);
                        float2 param_85 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_2].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                        float4 param_86 = pssm_coord;
                        float param_87 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                        float shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_85, param_86, param_87, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                        shadow = mix(shadow, shadow2, pssm_blend);
                    }
                    if (shadowmask_mode == 1u)
                    {
                        shadow = mix(shadow, shadowmask, smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z));
                    }
                    else
                    {
                        if (shadowmask_mode == 2u)
                        {
                            shadow = shadowmask * mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z));
                        }
                        else
                        {
                            shadow = mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i_2].fade_from, (*spvDescriptorSet0.directional_lights).data[i_2].fade_to, vertex0.z));
                        }
                    }
                }
                if (i_2 == 0u)
                {
                    shadow *= sun_shadow;
                    if (sc_use_screen_space_shadows(draw_call))
                    {
                        float contact_shadow = spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x;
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
        uint param_88 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_88, draw_call);
        float _13693;
        for (uint i_3 = 0u; i_3 < directional_lights_count_1; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _13666 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _13675;
            if (_13666)
            {
                _13675 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _13675 = _13666;
            }
            if (_13675)
            {
                continue;
            }
            float shadow_1 = 1.0;
            shadow_1 = mix(1.0, shadows[i_3], (*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity);
            float param_89 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows(draw_call))
            {
                _13693 = (*spvDescriptorSet0.directional_lights).data[i_3].size;
            }
            else
            {
                _13693 = 0.0;
            }
            float size_A = _13693;
            uint param_90 = i_3;
            float3 param_91 = vertex0;
            uint param_92 = i_3;
            float3 param_93 = vertex0;
            uint param_94 = i_3;
            float3 param_95 = vertex0;
            float3 param_96 = normal;
            float3 param_97 = float3((*spvDescriptorSet0.directional_lights).data[i_3].direction);
            float3 param_98 = view;
            float param_99 = size_A;
            float3 param_100 = (((float3((*spvDescriptorSet0.directional_lights).data[i_3].color) * (*spvDescriptorSet0.directional_lights).data[i_3].energy) * tint) * directional_cloud_projector(param_90, param_91, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_92, param_93, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_94, param_95, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b));
            bool param_101 = true;
            float param_102 = shadow_1;
            float3 param_103 = f0;
            float param_104 = roughness;
            float param_105 = metallic;
            float param_106 = (*spvDescriptorSet0.directional_lights).data[i_3].specular;
            float3 param_107 = albedo;
            float param_108 = alpha;
            float2 param_109 = screen_uv;
            float3 param_110 = energy_compensation;
            float param_111 = clearcoat;
            float param_112 = clearcoat_roughness;
            float3 param_113 = geo_normal;
            float3 param_114 = diffuse_light;
            float3 param_115 = direct_specular_light;
            light_compute(param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115);
            alpha = param_108;
            diffuse_light = param_114;
            direct_specular_light = param_115;
        }
    }
    uint param_116 = 8u;
    uint omni_light_count = sc_omni_lights(param_116, draw_call);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _13796;
    for (uint i_4 = 0u; i_4 < omni_light_count; i_4++)
    {
        if (i_4 > 3u)
        {
            _13796 = (omni_indices.y >> ((i_4 - 4u) * 8u)) & 255u;
        }
        else
        {
            _13796 = (omni_indices.x >> (i_4 * 8u)) & 255u;
        }
        uint light_index = _13796;
        if ((i_4 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_117 = light_index;
        float3 param_118 = vertex0;
        float3 param_119 = view;
        float3 param_120 = normal;
        float3 param_121 = vertex_ddx;
        float3 param_122 = vertex_ddy;
        float3 param_123 = f0;
        float param_124 = roughness;
        float param_125 = metallic;
        float param_126 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_127 = albedo;
        float param_128 = alpha;
        float2 param_129 = screen_uv;
        float3 param_130 = energy_compensation;
        float param_131 = clearcoat;
        float param_132 = clearcoat_roughness;
        float3 param_133 = geo_normal;
        float3 param_134 = diffuse_light;
        float3 param_135 = direct_specular_light;
        light_process_omni(param_117, param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, positional_shadow_offset, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_128;
        diffuse_light = param_134;
        direct_specular_light = param_135;
    }
    uint param_136 = 8u;
    uint spot_light_count = sc_spot_lights(param_136, draw_call);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _13887;
    for (uint i_5 = 0u; i_5 < spot_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _13887 = (spot_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _13887 = (spot_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index_1 = _13887;
        if ((i_5 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_137 = light_index_1;
        float3 param_138 = vertex0;
        float3 param_139 = view;
        float3 param_140 = normal;
        float3 param_141 = vertex_ddx;
        float3 param_142 = vertex_ddy;
        float3 param_143 = f0;
        float param_144 = roughness;
        float param_145 = metallic;
        float param_146 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_147 = albedo;
        float param_148 = alpha;
        float2 param_149 = screen_uv;
        float3 param_150 = energy_compensation;
        float param_151 = clearcoat;
        float param_152 = clearcoat_roughness;
        float3 param_153 = geo_normal;
        float3 param_154 = diffuse_light;
        float3 param_155 = direct_specular_light;
        light_process_spot(param_137, param_138, param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, param_149, param_150, param_151, param_152, param_153, param_154, param_155, positional_shadow_offset, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_148;
        diffuse_light = param_154;
        direct_specular_light = param_155;
    }
    uint param_156 = 8u;
    uint area_light_count = sc_area_lights(param_156, draw_call);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _13978;
    for (uint i_6 = 0u; i_6 < area_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _13978 = (area_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _13978 = (area_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_2 = _13978;
        if ((i_6 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_157 = light_index_2;
        float3 param_158 = vertex0;
        float3 param_159 = view;
        float3 param_160 = normal;
        float3 param_161 = vertex_ddx;
        float3 param_162 = vertex_ddy;
        float3 param_163 = f0;
        float param_164 = roughness;
        float param_165 = metallic;
        float param_166 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        float3 param_167 = albedo;
        float param_168 = alpha;
        float2 param_169 = screen_uv;
        float3 param_170 = energy_compensation;
        float param_171 = clearcoat;
        float param_172 = clearcoat_roughness;
        float3 param_173 = geo_normal;
        float3 param_174 = diffuse_light;
        float3 param_175 = direct_specular_light;
        light_process_area(param_157, param_158, param_159, param_160, param_161, param_162, param_163, param_164, param_165, param_166, param_167, param_168, param_169, param_170, param_171, param_172, param_173, param_174, param_175, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_168;
        diffuse_light = param_174;
        direct_specular_light = param_175;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (1.0 - metallic);
    ambient_light *= (1.0 - metallic);
    float4 out_color = float4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    float4 _14081 = out_color;
    float3 _14088 = mix(_14081.xyz, fog.xyz, float3(fog.w));
    out_color.x = _14088.x;
    out_color.y = _14088.y;
    out_color.z = _14088.z;
    float4 _14095 = out_color;
    float3 _14099 = _14095.xyz / float3(sc_luminance_multiplier(draw_call));
    out_color.x = _14099.x;
    out_color.y = _14099.y;
    out_color.z = _14099.z;
    out.frag_color = out_color;
    if (sc_float_color_dither(draw_call))
    {
        float2 param_176 = gl_FragCoord.xy;
        float3 param_177 = out.frag_color.xyz;
        float3 param_178 = float_color_dither_noise(param_176);
        float3 _14120 = float_color_dither(param_177, param_178);
        out.frag_color.x = _14120.x;
        out.frag_color.y = _14120.y;
        out.frag_color.z = _14120.z;
    }
    else
    {
        if (sc_use_material_debanding(draw_call))
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _14146 = out.frag_color;
            float3 _14148 = _14146.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _14148.x;
            out.frag_color.y = _14148.y;
            out.frag_color.z = _14148.z;
        }
    }
    return out;
}

