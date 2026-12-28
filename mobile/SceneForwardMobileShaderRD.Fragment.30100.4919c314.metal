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
    float3 m_base_color;
    float3 m_tip_color;
    float3 m_dry_color;
    float3 m_rt_thin_caster_light;
    float2 m_fallback_wind;
    float m_wind_response;
    float m_view_facing;
    float4 m_fade_band;
    float m_canopy_height;
    float4 m_ring_band;
    float4 m_ground_data_rect;
    float m_dormant;
    float m_season_height;
    float4 m_lodge_rect;
    float m_fairy_rings;
    float m_snowmelt;
    float2 m_melt_band0;
    float4 m_melt_bands[16];
    float4 m_flood_rect;
    float m_terracettes;
    float m_deer_beds;
    float m_deer_bed_day;
    float4 m_trample_rect;
    float4 m_burn_flush_rect;
    float4 m_graze_rect;
    float m_graze_height;
    float4 m_mow_rect;
    uint m_climate_bare;
    uint m_terrain_climate_rect;
    uint m_weather_climate;
    uint m_terrain_frost_rect;
    uint m_weather_climate_july;
    uint m_terrain_bank_relief;
    uint m_terrain_geology_rect;
    uint m_weather_contact_rect;
    uint m_weather_spray_rect;
    uint m_weather_wet_lies;
    uint m_weather_contact_lies;
    uint m_weather_frost_lies;
    uint m_weather_spray_lies;
    uint m_fire_wind_rect;
    uint m_weather_map_rect;
    uint m_weather_wind_info;
    uint m_weather_shelter_rect;
    uint m_weather_patch_info;
    uint m_weather_eddy_info;
    uint m_weather_eddy_scale;
    uint m_weather_ground_height;
    uint m_weather_vortex_0;
    uint m_weather_vortex_1;
    uint m_weather_vortex_2;
    uint m_weather_vortex_3;
    uint m_weather_vortex_up;
    uint m_weather_gust_front_0a;
    uint m_weather_gust_front_0b;
    uint m_weather_gust_front_0c;
    uint m_weather_gust_front_1a;
    uint m_weather_gust_front_1b;
    uint m_weather_gust_front_1c;
    uint m_weather_gust_front_2a;
    uint m_weather_gust_front_2b;
    uint m_weather_gust_front_2c;
    uint m_weather_gust_front_3a;
    uint m_weather_gust_front_3b;
    uint m_weather_gust_front_3c;
    uint m_weather_terrain_rect;
    uint m_weather_terrain_info;
    uint m_ground_deform_rect;
    uint m_ground_deform_near_rect;
    uint m_plant_mud_lies;
    uint m_ground_wear_rect;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
    float m_color_variation;
    float m_fibre_shading;
    float m_blade_arch;
    uint m_blade_state;
    float2 m_shadow_thin;
    uint m_fire_char_rect;
    float m_dryness;
    float m_sward_lai;
    float m_overstory_lai;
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
    texture2d<float> m_ground_data_map [[id(1)]];
    texture2d<float> m_lodge_map [[id(2)]];
    texture2d<float> m_flood_map [[id(3)]];
    texture2d<float> m_trample_map [[id(4)]];
    texture2d<float> m_burn_flush_map [[id(5)]];
    texture2d<float> m_graze_map [[id(6)]];
    texture2d<float> m_mow_map [[id(7)]];
    texture2d<float> m_mow_state [[id(8)]];
    texture2d<float> m_terrain_climate_map [[id(9)]];
    texture2d<float> m_terrain_frost_map [[id(10)]];
    texture2d<float> m_terrain_geology_map [[id(11)]];
    texture2d<float> m_weather_state_map [[id(12)]];
    texture2d<float> m_weather_contact_map [[id(13)]];
    texture2d<float> m_weather_frost_map [[id(14)]];
    texture2d<float> m_weather_spray_map [[id(15)]];
    texture2d<float> m_fire_wind_map [[id(16)]];
    texture2d<float> m_weather_wind_map [[id(17)]];
    texture2d<float> m_weather_gusts [[id(18)]];
    texture2d<float> m_weather_shelter_map [[id(19)]];
    texture2d<float> m_weather_terrain_map [[id(20)]];
    texture2d<float> m_ground_deform_map [[id(21)]];
    texture2d<float> m_ground_deform_near_map [[id(22)]];
    texture2d<float> m_ground_wet_map [[id(23)]];
    texture2d<float> m_ground_wear_map [[id(24)]];
    texture2d<float> m_snow_map [[id(25)]];
    texture2d<float> m_snow_catch_map [[id(26)]];
    texture2d<float> m_snow_world_map [[id(27)]];
    texture2d<float> m_fire_state_map [[id(28)]];
    texture2d<float> m_fire_char_map [[id(29)]];
};

constant spvUnsafeArray<float, 16> _298 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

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
    float2 uv_interp [[user(locn3)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float3 m_v_cut [[user(locn15)]];
    float m_v_dry [[user(locn16)]];
    float m_v_fairy_dead [[user(locn17)]];
    float m_v_flush [[user(locn18)]];
    float m_v_frost [[user(locn19)]];
    float m_v_graze [[user(locn20)]];
    float m_v_hay [[user(locn21)]];
    float m_v_light [[user(locn22)]];
    float3 m_v_melt [[user(locn23)]];
    float m_v_salt [[user(locn24)]];
    float m_v_snow [[user(locn25)]];
    float m_v_soft [[user(locn26)]];
    float m_v_t [[user(locn27)]];
    float3 m_v_tint [[user(locn28)]];
    float m_v_trod [[user(locn29)]];
    float2 m_v_wash [[user(locn30)]];
    float m_v_wet [[user(locn31)]];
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
    bool _207;
    if (!false)
    {
        _207 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _207 = false;
    }
    if (_207)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _233;
    if (m_p_projection[3].w == 1.0)
    {
        _233 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _233 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _233;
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
    return m_w > ((_298[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
float m_grass_unpack_half(thread const float& m_v)
{
    return fast::clamp((fract(m_v) - 0.0500000007450580596923828125) / 0.89999997615814208984375, 0.0, 1.0) * 0.100000001490116119384765625;
}

static inline __attribute__((always_inline))
float m_grass_unpack_salt(thread const float& m_v)
{
    return floor(m_v) / 255.0;
}

static inline __attribute__((always_inline))
float3 m_vegetation_light_tint(thread float3& m_c, thread const float& m_light)
{
    float m_shade = 1.0 - fast::clamp(m_light, 0.0, 1.0);
    float m_sun = smoothstep(1.0, 1.2999999523162841796875, m_light);
    m_c *= mix(float3(1.0), float3(0.7200000286102294921875, 0.85000002384185791015625, 0.839999973773956298828125), float3(m_shade));
    return mix(m_c, m_c * float3(1.12000000476837158203125, 1.0499999523162841796875, 0.7400000095367431640625), float3(m_sun));
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _417 = any(m_uv < float2(0.0));
    bool _424;
    if (!_417)
    {
        _424 = any(m_uv > float2(1.0));
    }
    else
    {
        _424 = _417;
    }
    if (_424)
    {
        return float4(0.0);
    }
    float4 m_s = m_fire_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    return float4(m_s.x, m_s.y, (m_s.z * m_s.z) * 32.0, (m_s.w * m_s.w) * 48.0);
}

static inline __attribute__((always_inline))
float m_fire_ash_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_fire_char_map, sampler SAMPLER_LINEAR_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _345 = any(m_uv < float2(0.0));
    bool _353;
    if (!_345)
    {
        _353 = any(m_uv > float2(1.0));
    }
    else
    {
        _353 = _345;
    }
    if (_353)
    {
        return 0.0;
    }
    float3 m_c = m_fire_char_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).xyz;
    return fast::clamp((m_c.y - 0.02999999932944774627685546875) / 0.319999992847442626953125, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float4 m_grass_ground_mud(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_wet_map)
{
    if (!(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_plant_mud_lies])[0u]) != 0u))
    {
        return float4(0.0);
    }
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    bool _478 = m_ts.x < 5;
    bool _485;
    if (!_478)
    {
        _485 = m_ts.y < 2;
    }
    else
    {
        _485 = _478;
    }
    if (_485)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _506 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _524;
    if (!_506)
    {
        _524 = abs(m_ground_wet_map.read(uint2(int2(4, m_ts.y - 1)), 0).w - 6.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _524 = _506;
    }
    bool _531;
    if (!_524)
    {
        _531 = m_r.z <= 0.0;
    }
    else
    {
        _531 = _524;
    }
    if (_531)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_p_xz - m_r.xy) / float2(m_r.z);
    bool _546 = any(m_uv < float2(0.0));
    bool _553;
    if (!_546)
    {
        _553 = any(m_uv > float2(1.0));
    }
    else
    {
        _553 = _546;
    }
    if (_553)
    {
        return float4(0.0);
    }
    int m_blocks = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _570 = m_ts.x > m_k;
        bool _590;
        if (_570)
        {
            _590 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _590 = _570;
        }
        m_blocks += int(_590);
    }
    bool _601 = m_ts.x > 5;
    bool _618;
    if (_601)
    {
        _618 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _618 = _601;
    }
    bool _624 = m_ts.x > 6;
    bool _641;
    if (_624)
    {
        _641 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _641 = _624;
    }
    bool _646 = m_ts.x > 7;
    bool _663;
    if (_646)
    {
        _663 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _663 = _646;
    }
    int m_at = (((m_blocks - 1) - int(_618)) - int(_641)) - int(_663);
    float m_rows = float((m_ts.y - 1) / m_blocks);
    float m_v = fast::clamp(m_uv.y * m_rows, 0.5, m_rows - 0.5) + (float(m_at) * m_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_uv.x, m_v / float(m_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float m_grass_mud_apply(thread const float4& m_p_mud, thread const float3& m_p_w, thread const float& m_p_up, thread float3& m_r_albedo)
{
    if (m_p_mud.x <= 0.0)
    {
        return 0.0;
    }
    float m_reach = mix(0.119999997317790985107421875, 0.449999988079071044921875, m_p_mud.x);
    float m_m = m_p_mud.x * (1.0 - smoothstep(0.300000011920928955078125 * m_reach, m_reach, m_p_up));
    float m_speck = fract(sin(dot(floor(m_p_w * 160.0), float3(12.98980045318603515625, 78.233001708984375, 37.71900177001953125))) * 43758.546875);
    float m_cover = smoothstep(m_speck - 0.1500000059604644775390625, m_speck + 0.1500000059604644775390625, 1.2999999523162841796875 * m_m);
    m_r_albedo = mix(m_r_albedo, m_p_mud.yzw * 0.800000011920928955078125, float3(m_cover));
    return m_cover;
}

static inline __attribute__((always_inline))
float3 m_fire_glow_color(thread const float& m_g)
{
    return float3(1.0, 0.319999992847442626953125 * m_g, (0.0599999986588954925537109375 * m_g) * m_g) * m_g;
}

static inline __attribute__((always_inline))
bool sc_scene_roughness_limiter_enabled(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float bake_margin_depth(thread const float& p_depth, thread const float4x4& p_projection)
{
    bool _99 = p_projection[3].w != 0.0;
    bool _107;
    if (_99)
    {
        _107 = p_depth > p_projection[3].z;
    }
    else
    {
        _107 = _99;
    }
    float _108;
    if (_107)
    {
        _108 = 1.0 - p_depth;
    }
    else
    {
        _108 = p_depth;
    }
    return _108;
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
        bool _840;
        if ((record_fade & 128u) != 0u)
        {
            _840 = threshold >= share;
        }
        else
        {
            _840 = threshold < share;
        }
        if (_840)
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
    bool _1106;
    if (true)
    {
        _1106 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _1106 = true;
    }
    bool _1128;
    if (_1106)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _1128 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _1128 = _1106;
    }
    if (_1128)
    {
        discard_fragment();
    }
    float m_crop_q = floor((in.m_v_graze + 0.5) * 0.5);
    float m_graze = in.m_v_graze - (2.0 * m_crop_q);
    float m_crop = m_crop_q / 255.0;
    float m_t = smoothstep(0.0, 1.0, in.m_v_t);
    m_t = 1.0 - ((1.0 - m_t) * m_crop);
    float m_dry_share = fast::clamp(((*spvDescriptorSet3.material).m_dryness * (1.0 - (0.699999988079071044921875 * (1.0 - fast::clamp(in.m_v_light, 0.0, 1.0))))) + (0.25 * smoothstep(1.0, 1.2999999523162841796875, in.m_v_light)), 0.0, 1.0);
    m_dry_share *= (1.0 - (0.85000002384185791015625 * in.m_v_flush));
    m_dry_share *= (1.0 - (0.699999988079071044921875 * m_graze));
    float3 m_tipc = mix((*spvDescriptorSet3.material).m_tip_color, (*spvDescriptorSet3.material).m_dry_color, float3(step(1.0 - m_dry_share, in.m_v_dry) * smoothstep(0.300000011920928955078125, 1.0, in.m_v_t)));
    float3 m_c = mix((*spvDescriptorSet3.material).m_base_color, m_tipc, float3(m_t)) * in.m_v_tint;
    m_c = mix(m_c, mix((*spvDescriptorSet3.material).m_dry_color, float3(0.62000000476837158203125, 0.60000002384185791015625, 0.449999988079071044921875), float3(0.60000002384185791015625)), float3(((m_graze * smoothstep(0.819999992847442626953125, 1.0, in.m_v_t)) * step(0.800000011920928955078125, fract(in.m_v_dry * 17.299999237060546875))) * 0.60000002384185791015625));
    float m_dead = step(1.0 - fast::max(m_dry_share * 0.300000011920928955078125, ((*spvDescriptorSet3.material).m_dormant * 0.85000002384185791015625) * (1.0 - in.m_v_flush)), in.m_v_dry);
    float3 m_straw = mix((*spvDescriptorSet3.material).m_dry_color, float3(dot((*spvDescriptorSet3.material).m_dry_color, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(1.0, 0.959999978542327880859375, 0.87999999523162841796875), float3(0.5)) * 0.85000002384185791015625;
    m_c = mix(m_c, (m_straw * mix(0.699999988079071044921875, 1.0, m_t)) * (0.75 + (0.5 * fract(in.m_v_dry * 31.0))), float3(m_dead));
    m_c = mix(m_c, (mix((*spvDescriptorSet3.material).m_dry_color, m_straw, float3(0.4000000059604644775390625)) * float3(0.85000002384185791015625, 0.7200000286102294921875, 0.550000011920928955078125)) * mix(0.75, 1.0, m_t), float3(in.m_v_fairy_dead * mix(0.699999988079071044921875, 1.0, m_t)));
    if ((in.m_v_melt.x + in.m_v_melt.y) > 0.0)
    {
        float3 m_pale = mix(m_c, (float3(dot(m_c, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(1.14999997615814208984375, 1.12000000476837158203125, 0.800000011920928955078125)) + float3(0.039999999105930328369140625, 0.039999999105930328369140625, 0.0), float3(0.64999997615814208984375));
        m_c = mix(m_c, m_pale, float3(in.m_v_melt.x));
        float3 m_lint = float3(0.7200000286102294921875, 0.709999978542327880859375, 0.689999997615814208984375);
        float3 m_crust = mix(m_straw, float3(0.60000002384185791015625, 0.569999992847442626953125, 0.519999980926513671875), float3(0.60000002384185791015625));
        m_c = mix(m_c, mix(m_lint, m_crust, float3(smoothstep(1.0, 5.0, in.m_v_melt.z))), float3(in.m_v_melt.y * mix(0.800000011920928955078125, 1.0, m_t)));
    }
    if ((in.m_v_wash.x + in.m_v_wash.y) > 0.0)
    {
        m_c = mix(m_c, mix(m_c, m_straw, float3(0.5)), float3(in.m_v_wash.x * 0.5));
        m_c = mix(m_c, float3(0.3400000035762786865234375, 0.300000011920928955078125, 0.23000000417232513427734375) * mix(0.800000011920928955078125, 1.0, m_t), float3(in.m_v_wash.y * 0.550000011920928955078125));
    }
    if (in.m_v_cut.y > 0.0)
    {
        float3 m_sheath = mix(m_c * float3(1.2999999523162841796875, 1.14999997615814208984375, 0.550000011920928955078125), m_straw, float3(0.20000000298023223876953125));
        float m_below = 1.0 - smoothstep(in.m_v_cut.y - 0.039999999105930328369140625, in.m_v_cut.y + 0.00999999977648258209228515625, in.m_v_t);
        float m_cut_end = smoothstep(in.m_v_cut.y - 0.119999997317790985107421875, in.m_v_cut.y - 0.0199999995529651641845703125, in.m_v_t) * m_below;
        m_c = mix(m_c, mix(m_sheath, m_straw * 1.14999997615814208984375, float3(0.5 * m_cut_end)), float3((m_below * in.m_v_cut.z) * 0.64999997615814208984375));
    }
    if (in.m_v_hay >= 0.0)
    {
        float3 m_wilted = mix(m_c, float3(dot(m_c, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(0.920000016689300537109375, 1.059999942779541015625, 0.7799999713897705078125), float3(0.300000011920928955078125));
        float3 m_hay_c = float3(0.4199999868869781494140625, 0.4000000059604644775390625, 0.17000000178813934326171875) * (0.800000011920928955078125 + (0.4000000059604644775390625 * fract(in.m_v_dry * 23.0)));
        m_c = mix(m_wilted, m_hay_c, float3(smoothstep(0.300000011920928955078125, 3.0, in.m_v_hay) * 0.85000002384185791015625));
        m_c = mix(m_c, float3(dot(m_c, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(0.949999988079071044921875, 0.85000002384185791015625, 0.62000000476837158203125), float3(in.m_v_cut.z * 0.75));
    }
    float3 m_tip_mean = mix((*spvDescriptorSet3.material).m_tip_color, (*spvDescriptorSet3.material).m_dry_color, float3(m_dry_share * 0.60000002384185791015625));
    float3 m_mean_c = mix((*spvDescriptorSet3.material).m_base_color, m_tip_mean, float3(0.60000002384185791015625)) * in.m_v_tint;
    float m_dead_share = fast::max(m_dry_share * 0.300000011920928955078125, ((*spvDescriptorSet3.material).m_dormant * 0.85000002384185791015625) * (1.0 - in.m_v_flush));
    m_mean_c = mix(m_mean_c, m_straw * 0.85000002384185791015625, float3(m_dead_share));
    m_c = mix(m_c, m_mean_c, float3(0.5 * in.m_v_soft));
    float m_x = abs(in.uv_interp.x - 0.5) * 2.0;
    float m_fw = fast::max(fwidth(in.uv_interp.x), 9.9999997473787516355514526367188e-05);
    float param_4 = in.m_v_salt;
    float m_blade_half = m_grass_unpack_half(param_4);
    if (false && (m_blade_half > 0.0))
    {
        m_fw = fast::max(0.0 / (2.0 * m_blade_half), 9.9999997473787516355514526367188e-05);
    }
    float param_5 = in.m_v_salt;
    float m_salt = m_grass_unpack_salt(param_5);
    float m_detail = 1.0 - smoothstep(0.07999999821186065673828125, 0.25, m_fw);
    float m_rib = 1.0 - smoothstep(0.0, 0.119999997317790985107421875 + m_fw, m_x);
    float m_veins = 0.5 + (0.5 * cos((m_x * 6.283199787139892578125) * 3.5));
    m_c *= (1.0 + (m_detail * (((0.180000007152557373046875 * m_rib) - ((0.070000000298023223876953125 * m_veins) * (1.0 - m_rib))) - ((0.119999997317790985107421875 * m_x) * m_x))));
    float m_s = (in.uv_interp.x - 0.5) * 2.0;
    float m_half_sign = m_s / (abs(m_s) + (2.0 * m_fw));
    float m_fold = (((*spvDescriptorSet3.material).m_fibre_shading * m_detail) * (1.0 - in.m_v_soft)) * ((m_half_sign * 0.375) - (m_s * 0.449999988079071044921875));
    m_fold *= (gl_FrontFacing ? 1.0 : (-1.0));
    normal_map_highp = float3(0.5 + (0.5 * fast::clamp(m_fold, -1.0, 1.0)), 0.5, 1.0);
    float3 param_6 = m_c;
    float param_7 = in.m_v_light;
    float3 _1634 = m_vegetation_light_tint(param_6, param_7);
    m_c = _1634;
    float m_wet_factor = 0.800000011920928955078125;
    m_c *= mix(1.0, 0.7200000286102294921875, in.m_v_trod);
    float2 m_fire_xz = (inv_view_matrix * float4(vertex0, 1.0)).xz;
    float2 param_8 = m_fire_xz;
    float4 m_fire_f = m_fire_state_at(param_8, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    float m_v_burn = m_fire_f.x;
    float m_v_glow = m_fire_f.y;
    if (m_v_burn > 0.0)
    {
        float2 param_9 = m_fire_xz;
        float m_fleck = step(1.0 - mix(0.0199999995529651641845703125, 0.5, m_fire_ash_at(param_9, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_fire_char_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT)), fract(in.m_v_dry * 41.0)) * smoothstep(0.60000002384185791015625, 1.0, m_v_burn);
        float3 m_ch = mix(float3(0.0350000001490116119384765625, 0.02999999932944774627685546875, 0.02700000070035457611083984375), float3(0.3499999940395355224609375, 0.3400000035762786865234375, 0.3300000131130218505859375), float3(m_fleck));
        m_c = mix(m_c, m_ch, float3(smoothstep(0.0, 0.5, m_v_burn)));
    }
    float3 m_mud_w = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float2 param_10 = m_mud_w.xz;
    float4 param_11 = m_grass_ground_mud(param_10, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_wet_map);
    float3 param_12 = m_mud_w;
    float param_13 = in.m_v_t * 0.300000011920928955078125;
    float3 param_14 = m_c;
    float _1716 = m_grass_mud_apply(param_11, param_12, param_13, param_14);
    m_c = param_14;
    float m_mud_c = _1716;
    m_c = mix(m_c, float3(0.300000011920928955078125, 0.2199999988079071044921875, 0.100000001490116119384765625) * in.m_v_tint, float3(m_salt * smoothstep(1.0 - m_salt, 1.2000000476837158203125 - (0.5 * m_salt), in.m_v_t)));
    float m_frost_c = in.m_v_frost * mix(0.4000000059604644775390625, 1.0, in.m_v_t);
    m_c = mix(m_c, float3(0.7799999713897705078125, 0.800000011920928955078125, 0.839999973773956298828125), float3(0.60000002384185791015625 * m_frost_c));
    float m_wet_c = in.m_v_wet * (1.0 - m_frost_c);
    m_c = mix(m_c, float3(0.85000002384185791015625), float3(in.m_v_snow));
    albedo_highp = mix(m_c, (m_c * 0.52499997615814208984375) / (float3(1.0) - (m_c * 0.4749999940395355224609375)), float3(0.5 * m_wet_c));
    roughness_highp = mix(mix(mix((mix(0.550000011920928955078125, 0.75, in.m_v_trod) * mix(1.0, m_wet_factor, 0.5 * m_wet_c)) * mix(1.0, 0.4000000059604644775390625, m_wet_c), 0.85000002384185791015625, m_mud_c), 0.949999988079071044921875, smoothstep(0.0, 0.5, m_v_burn)), 0.85000002384185791015625, m_frost_c);
    roughness_highp = mix(roughness_highp, 0.699999988079071044921875, in.m_v_snow);
    float _1796;
    if (in.m_v_hay >= 0.0)
    {
        _1796 = smoothstep(0.300000011920928955078125, 2.0, in.m_v_hay);
    }
    else
    {
        _1796 = 0.0;
    }
    float m_hay_dry = _1796;
    roughness_highp = mix(roughness_highp, fast::max(roughness_highp, 0.800000011920928955078125), m_hay_dry);
    float m_fib = (*spvDescriptorSet3.material).m_fibre_shading * (1.0 - fast::max(m_wet_c, fast::max(m_frost_c, fast::max(m_mud_c, in.m_v_snow))));
    m_fib *= (1.0 - (0.60000002384185791015625 * m_hay_dry));
    m_fib *= (1.0 - smoothstep(0.300000011920928955078125, 0.800000011920928955078125, m_fw));
    roughness_highp = mix(roughness_highp, fast::max(roughness_highp, 0.800000011920928955078125), in.m_v_soft);
    float3 m_nw = fwidth(normal_highp);
    float m_kernel = fast::min(0.25 * dot(m_nw, m_nw), 0.180000007152557373046875);
    float m_a = roughness_highp * roughness_highp;
    roughness_highp = sqrt(sqrt((m_a * m_a) + m_kernel));
    float param_15 = m_v_glow;
    emission_highp = ((m_fire_glow_color(param_15) * 4.0) * smoothstep(0.4000000059604644775390625, 1.0, in.m_v_t)) * step(0.001000000047497451305389404296875, m_v_burn);
    specular_highp = mix(mix(0.3499999940395355224609375, 0.20000000298023223876953125, in.m_v_trod), 0.20000000298023223876953125, m_hay_dry);
    anisotropy_highp = m_fib;
    anisotropy_flow_highp = float2(0.0, 1.0);
    backlight_highp = albedo_highp * 0.699999988079071044921875;
    float m_scatter = fast::clamp(dot(albedo_highp, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375)) * 1.7000000476837158203125, 0.0, 0.949999988079071044921875);
    ao_highp = exp(((-0.800000011920928955078125) * sqrt(1.0 - m_scatter)) * ((((*spvDescriptorSet3.material).m_sward_lai * in.m_v_cut.x) * (1.0 - in.m_v_t)) + (*spvDescriptorSet3.material).m_overstory_lai));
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
    half3 normal_map = half3(normal_map_highp);
    half3 geo_normal = normalize(normal);
    half3 _1989 = normal_map;
    half2 _1995 = (_1989.xy * half(2.0)) - half2(half(1.0));
    normal_map.x = _1995.x;
    normal_map.y = _1995.y;
    normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(normal_map.xy, normal_map.xy)));
    normal = normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), half3(normal_map_depth)));
    if (anisotropy > half(0.0099945068359375))
    {
        half3x3 rot = half3x3(half3(tangent), half3(binormal), half3(normal));
        tangent = normalize(rot * half3(anisotropy_flow.x, anisotropy_flow.y, half(0.0)));
        binormal = normalize(rot * half3(-anisotropy_flow.y, anisotropy_flow.x, half(0.0)));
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
    float _2136;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
    {
        float param_16 = gl_FragCoord.z;
        float4x4 param_17 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        _2136 = bake_margin_depth(param_16, param_17);
    }
    else
    {
        _2136 = gl_FragCoord.z;
    }
    out.gl_FragDepth = _2136;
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
    float3 _2171 = float3(albedo);
    out.albedo_output_buffer.x = _2171.x;
    out.albedo_output_buffer.y = _2171.y;
    out.albedo_output_buffer.z = _2171.z;
    out.albedo_output_buffer.w = float(alpha);
    float3 _2185 = (float3(normal) * 0.5) + float3(0.5);
    out.normal_output_buffer.x = _2185.x;
    out.normal_output_buffer.y = _2185.y;
    out.normal_output_buffer.z = _2185.z;
    out.normal_output_buffer.w = 0.0;
    depth_output_buffer = -vertex0.z;
    out.orm_output_buffer.x = float(ao);
    out.orm_output_buffer.y = float(roughness);
    out.orm_output_buffer.z = float(metallic);
    out.orm_output_buffer.w = float(sss_strength);
    float3 _2209 = float3(emission);
    out.emission_output_buffer.x = _2209.x;
    out.emission_output_buffer.y = _2209.y;
    out.emission_output_buffer.z = _2209.z;
    out.emission_output_buffer.w = 0.0;
    out.depth_output_buffer.x = depth_output_buffer;
    return out;
}

