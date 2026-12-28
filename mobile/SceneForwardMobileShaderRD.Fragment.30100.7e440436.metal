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

constant bool sc_emulate_point_size_tmp [[function_constant(3)]];
constant bool sc_emulate_point_size = is_function_constant_defined(sc_emulate_point_size_tmp) ? sc_emulate_point_size_tmp : false;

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

struct LightmapCapture
{
    float4 sh[9];
};

struct LightmapCaptures
{
    LightmapCapture data[1];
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

struct CloudSkyDataBlock
{
    float4 rect;
    float4 info;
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
    texture2d<float> shadow_atlas [[id(4)]];
    texture2d<float> directional_shadow_atlas [[id(5)]];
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

constant spvUnsafeArray<float, 16> _370 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_out
{
    float4 albedo_output_buffer [[color(0)]];
    float4 normal_output_buffer [[color(1)]];
    float4 orm_output_buffer [[color(2)]];
    float4 emission_output_buffer [[color(3)]];
    float4 depth_output_buffer [[color(4)]];
    float gl_FragDepth [[depth(less)]];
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
    bool _279;
    if (!false)
    {
        _279 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _279 = false;
    }
    if (_279)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _304;
    if (m_p_projection[3].w == 1.0)
    {
        _304 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _304 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _304;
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
    return m_w > ((_370[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _431 = any(m_uv < float2(0.0));
    bool _439;
    if (!_431)
    {
        _439 = any(m_uv > float2(1.0));
    }
    else
    {
        _439 = _431;
    }
    if (_439)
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
    bool _1884 = ((device float*)&global_shader_uniforms.data[material.m_weather_rain_rect])[2u] <= 0.0;
    bool _1896;
    if (!_1884)
    {
        _1896 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_rain_lies])[0u]) != 0u);
    }
    else
    {
        _1896 = _1884;
    }
    if (_1896)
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
    bool _908 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _918;
    if (_908)
    {
        _918 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _918 = _908;
    }
    if (_918)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _948 = all(m_wuv >= float2(0.0));
        bool _954;
        if (_948)
        {
            _954 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _954 = _948;
        }
        if (_954)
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
        float _1009;
        if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
        {
            _1009 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _1009 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _1009;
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
    bool _1120 = m_s.x <= 0.0;
    bool _1127;
    if (_1120)
    {
        _1127 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _1127 = _1120;
    }
    if (_1127)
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
    bool _1456 = any(m_nuv < float2(0.0));
    bool _1463;
    if (!_1456)
    {
        _1463 = any(m_nuv > float2(1.0));
    }
    else
    {
        _1463 = _1456;
    }
    if (_1463)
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
    float _1507;
    if (m_c.w >= 100.0)
    {
        _1507 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _1507 = 1.0;
    }
    float m_below = _1507;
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
bool sc_scene_roughness_limiter_enabled(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float bake_margin_depth(thread const float& p_depth, thread const float4x4& p_projection)
{
    bool _171 = p_projection[3].w != 0.0;
    bool _179;
    if (_171)
    {
        _179 = p_depth > p_projection[3].z;
    }
    else
    {
        _179 = _171;
    }
    float _180;
    if (_179)
    {
        _180 = 1.0 - p_depth;
    }
    else
    {
        _180 = p_depth;
    }
    return _180;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    float depth_output_buffer = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh(draw_call) ? in.record_fade_interp : 0u;
    bool needs_full_hit_unused;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _1972;
        if ((record_fade & 128u) != 0u)
        {
            _1972 = threshold >= share;
        }
        else
        {
            _1972 = threshold < share;
        }
        if (_1972)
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
    bool _2240;
    if (true)
    {
        _2240 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _2240 = true;
    }
    bool _2262;
    if (_2240)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _2262 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _2262 = _2240;
    }
    if (_2262)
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
        float3 _2604;
        if (m_lm.z < (*spvDescriptorSet3.material).m_lichen_orange_share)
        {
            _2604 = float3((*spvDescriptorSet3.material).m_lichen_orange_color);
        }
        else
        {
            _2604 = m_crust_col;
        }
        float3 m_cc = (_2604 * mix(0.7799999713897705078125, 1.0499999523162841796875, m_lm.x)) * mix(1.0, m_bark_tone, 0.699999988079071044921875);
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
        float _2939;
        if (m_rh < 0.300000011920928955078125)
        {
            _2939 = (1.0 - smoothstep(0.119999997317790985107421875, 0.300000011920928955078125, abs(m_rl.x))) * (1.0 - smoothstep(0.25, 0.449999988079071044921875, abs(m_rl.y)));
        }
        else
        {
            _2939 = 0.0;
        }
        float m_ray = _2939;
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
        float3 _3700 = m_bark_wood_n;
        float2 _3707 = fast::clamp(_3700.xy + (m_wood_scan_slope * 0.5), float2(0.0), float2(1.0));
        m_bark_wood_n.x = _3707.x;
        m_bark_wood_n.y = _3707.y;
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
    float3 _3922 = normal_map_highp;
    float2 _3929 = fast::clamp(_3922.xy + (m_bark_scan_slope * 0.5), float2(0.0), float2(1.0));
    normal_map_highp.x = _3929.x;
    normal_map_highp.y = _3929.y;
    normal_map_highp = mix(normal_map_highp, m_bark_wood_n, float3(m_bark_bare * 0.85000002384185791015625));
    float3 param_6 = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float param_7 = m_weather_rain_sample(param_6, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_rain_map).w;
    float param_8 = 0.300000011920928955078125;
    float param_9 = metallic_highp;
    float3 param_10 = albedo_highp;
    float param_11 = roughness_highp;
    float param_12 = specular_highp;
    float _3962 = m_weather_glaze_apply(param_7, param_8, param_9, param_10, param_11, param_12);
    albedo_highp = param_10;
    roughness_highp = param_11;
    specular_highp = param_12;
    float m_glaze_fill = _3962;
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
    float _4101;
    if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
    {
        _4101 = m_snow_pix;
    }
    else
    {
        _4101 = length(vertex0) * m_snow_pix;
    }
    float m_snow_fp = _4101;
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
    half4 color = half4(color_highp);
    half3 normal_map = half3(normal_map_highp);
    half3 geo_normal = normalize(normal);
    half3 _4251 = normal_map;
    half2 _4257 = (_4251.xy * half(2.0)) - half2(half(1.0));
    normal_map.x = _4257.x;
    normal_map.y = _4257.y;
    normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(normal_map.xy, normal_map.xy)));
    normal = normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), half3(normal_map_depth)));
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
    float _4354;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
    {
        float param_40 = gl_FragCoord.z;
        float4x4 param_41 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        _4354 = bake_margin_depth(param_40, param_41);
    }
    else
    {
        _4354 = gl_FragCoord.z;
    }
    out.gl_FragDepth = _4354;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
    {
        out.albedo_output_buffer = bake_output0;
        out.normal_output_buffer = bake_output1;
        out.orm_output_buffer = bake_output2;
        out.emission_output_buffer = bake_output3;
        depth_output_buffer = -vertex0.z;
        out.depth_output_buffer.x = depth_output_buffer;
        return out;
    }
    float3 _4389 = float3(albedo);
    out.albedo_output_buffer.x = _4389.x;
    out.albedo_output_buffer.y = _4389.y;
    out.albedo_output_buffer.z = _4389.z;
    out.albedo_output_buffer.w = float(alpha);
    float3 _4403 = (float3(normal) * 0.5) + float3(0.5);
    out.normal_output_buffer.x = _4403.x;
    out.normal_output_buffer.y = _4403.y;
    out.normal_output_buffer.z = _4403.z;
    out.normal_output_buffer.w = 0.0;
    depth_output_buffer = -vertex0.z;
    out.orm_output_buffer.x = float(ao);
    out.orm_output_buffer.y = float(roughness);
    out.orm_output_buffer.z = float(metallic);
    out.orm_output_buffer.w = float(sss_strength);
    float3 _4427 = float3(emission);
    out.emission_output_buffer.x = _4427.x;
    out.emission_output_buffer.y = _4427.y;
    out.emission_output_buffer.z = _4427.z;
    out.emission_output_buffer.w = 0.0;
    out.depth_output_buffer.x = depth_output_buffer;
    return out;
}

