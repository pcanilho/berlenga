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

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;
constant uint pso_sc_packed_3_tmp [[function_constant(4)]];
constant uint pso_sc_packed_3 = is_function_constant_defined(pso_sc_packed_3_tmp) ? pso_sc_packed_3_tmp : 0u;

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

struct DrawCall
{
    uint uv_offset;
    uint instance_index;
    uint multimesh_motion_vectors_current_offset;
    uint multimesh_motion_vectors_previous_offset;
    uint assembly;
    uint assembly_band_base;
    uint assembly_band_parts;
};

struct CullLists
{
    uint data[1];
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

struct InstanceStates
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

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct Transforms
{
    float4 data[1];
};

struct AssemblyParts
{
    float4 data[1];
};

constant uint pso_sc_packed_1_tmp [[function_constant(1)]];
constant uint pso_sc_packed_1 = is_function_constant_defined(pso_sc_packed_1_tmp) ? pso_sc_packed_1_tmp : 0u;
constant float pso_sc_packed_2_tmp [[function_constant(2)]];
constant float pso_sc_packed_2 = is_function_constant_defined(pso_sc_packed_2_tmp) ? pso_sc_packed_2_tmp : 2.0;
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
    const device CullLists* __restrict cull_lists [[id(43)]];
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

struct main0_out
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
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float2 uv_attrib [[attribute(4)]];
    float2 uv2_attrib [[attribute(5)]];
};

static inline __attribute__((always_inline))
uint sc_packed_0()
{
    return pso_sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_multimesh()
{
    return ((sc_packed_0() >> uint(12)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_packed_3()
{
    return pso_sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_assembly()
{
    return (sc_packed_3() & 1048576u) != 0u;
}

static inline __attribute__((always_inline))
void cull_list_resolve(thread float& global_shadow_texel, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, thread uint& gl_InstanceIndex, const device InstanceDataBuffer& __restrict instances, constant DrawCall& draw_call, const device CullLists& __restrict cull_lists, thread int& vertex_instance_index, thread uint& record_fade_interp, constant SceneDataBlock& scene_data_block)
{
    uint record_slot = uint(int(gl_InstanceIndex));
    uint _628;
    if (sc_multimesh())
    {
        _628 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _628 = 0u;
    }
    uint cull_list = _628;
    uint _654;
    if (sc_assembly())
    {
        _654 = draw_call.assembly & 16777215u;
    }
    else
    {
        _654 = 0u;
    }
    uint parts = _654;
    if (parts != 0u)
    {
        bool _669 = cull_list != 0u;
        bool _676;
        if (_669)
        {
            _676 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _676 = _669;
        }
        if (_676)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _720;
    if (cull_list != 0u)
    {
        _720 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _720 = 0u;
    }
    uint entry = _720;
    uint _735;
    if (cull_list != 0u)
    {
        _735 = entry & 16777215u;
    }
    else
    {
        _735 = record_slot;
    }
    vertex_instance_index = int(_735);
    record_fade_interp = entry >> 24u;
    float _751;
    if (cull_list != 0u)
    {
        _751 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _751 = 0.0;
    }
    global_shadow_texel = _751;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _507 = v;
    float3 _512 = v;
    float2 _514 = _512.xy + ((-sign(_507.xy)) * t);
    v.x = _514.x;
    v.y = _514.y;
    return fast::normalize(v);
}

static inline __attribute__((always_inline))
void axis_angle_to_tbn(thread const float3& axis, thread const float& angle, thread float3& tangent, thread float3& binormal, thread float3& normal)
{
    float c = cos(angle);
    float s = sin(angle);
    float3 omc_axis = axis * (1.0 - c);
    float3 s_axis = axis * s;
    tangent = (omc_axis.xxx * axis) + float3(c, -s_axis.z, s_axis.y);
    binormal = (omc_axis.yyy * axis) + float3(s_axis.z, c, -s_axis.x);
    normal = (omc_axis.zzz * axis) + float3(-s_axis.y, s_axis.x, c);
}

static inline __attribute__((always_inline))
void _unpack_vertex_attributes(thread const float4& p_vertex_in, thread const float3& p_compressed_aabb_position, thread const float3& p_compressed_aabb_size, thread const float4& p_normal_in, thread float3& r_normal, thread float3& r_tangent, thread float3& r_binormal, thread float3& r_vertex)
{
    r_vertex = (p_vertex_in.xyz * p_compressed_aabb_size) + p_compressed_aabb_position;
    float2 param = (p_normal_in.xy * 2.0) - float2(1.0);
    r_normal = oct_to_vec3(param);
    bool _7667 = p_normal_in.z > 0.0;
    bool _7674;
    if (!_7667)
    {
        _7674 = p_normal_in.w < 1.0;
    }
    else
    {
        _7674 = _7667;
    }
    float binormal_sign;
    if (_7674)
    {
        float2 signed_tangent_attrib = (p_normal_in.zw * 2.0) - float2(1.0);
        float2 param_1 = float2(signed_tangent_attrib.x, (abs(signed_tangent_attrib.y) * 2.0) - 1.0);
        r_tangent = oct_to_vec3(param_1);
        binormal_sign = sign(signed_tangent_attrib.y);
        r_binormal = fast::normalize(cross(r_normal, r_tangent) * binormal_sign);
    }
    else
    {
        float angle = p_vertex_in.w;
        binormal_sign = (angle > 0.5) ? 1.0 : (-1.0);
        angle = abs((angle * 2.0) - 1.0) * 3.1415927410125732421875;
        float3 axis = r_normal;
        float3 param_2 = axis;
        float param_3 = angle;
        float3 param_4;
        float3 param_5;
        float3 param_6;
        axis_angle_to_tbn(param_2, param_3, param_4, param_5, param_6);
        r_tangent = param_4;
        r_binormal = param_5;
        r_normal = param_6;
        r_binormal *= binormal_sign;
    }
}

static inline __attribute__((always_inline))
bool sc_multimesh_format_2d()
{
    return ((sc_packed_0() >> uint(13)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_color()
{
    return ((sc_packed_0() >> uint(14)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_custom_data()
{
    return ((sc_packed_0() >> uint(15)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint multimesh_stride()
{
    uint stride = uint(sc_multimesh_format_2d() ? 2 : 3);
    stride += uint(int(sc_multimesh_has_color()));
    stride += uint(int(sc_multimesh_has_custom_data()));
    return stride;
}

static inline __attribute__((always_inline))
float3 m_grass_rest_blade(thread const float& m_p_t, thread const float& m_p_side, thread const float& m_p_lean, thread const float& m_p_arch, thread const float& m_p_bite, thread float3& m_r_normal, thread float3& m_r_tangent)
{
    float m_ang = fast::min(m_p_lean, 1.4500000476837158203125);
    float3 m_tip = float3(0.0, cos(m_ang), sin(m_ang));
    float3 m_mid = float3(0.0, 0.62000000476837158203125 * cos(m_ang * 0.3499999940395355224609375), 0.180000007152557373046875 * sin(m_ang));
    float3 m_p = (m_mid * ((2.0 * m_p_t) * (1.0 - m_p_t))) + (m_tip * (m_p_t * m_p_t));
    float3 m_tangent = fast::normalize(((m_mid * (2.0 * (1.0 - m_p_t))) + ((m_tip - m_mid) * (2.0 * m_p_t))) + float3(0.0, 9.9999997473787516355514526367188e-05, 0.0));
    if (m_p_arch >= 0.0)
    {
        float m_b0 = m_ang * 0.300000011920928955078125;
        float m_b1 = fast::min(m_ang + m_p_arch, 2.5);
        float m_db = m_b1 - m_b0;
        float m_bt = m_b0 + (m_db * m_p_t);
        float2 _7202;
        if (abs(m_db) > 0.001000000047497451305389404296875)
        {
            _7202 = float2(cos(m_b0) - cos(m_bt), sin(m_bt) - sin(m_b0)) / float2(m_db);
        }
        else
        {
            _7202 = float2(sin(m_b0), cos(m_b0)) * m_p_t;
        }
        float2 m_arc = _7202;
        m_p = float3(0.0, m_arc.y, m_arc.x);
        m_tangent = float3(0.0, cos(m_bt), sin(m_bt));
    }
    float3 m_across = float3(1.0, 0.0, 0.0);
    float m_tl = m_p_t * m_p_bite;
    m_p += ((m_across * m_p_side) * (1.0 - ((0.89999997615814208984375 * m_tl) * m_tl)));
    m_r_normal = fast::normalize(fast::normalize(cross(m_across, m_tangent)) + ((m_across * m_p_side) * 0.89999997615814208984375));
    m_r_tangent = m_tangent;
    return m_p;
}

static inline __attribute__((always_inline))
uint sc_instance_state_per()
{
    return (sc_packed_3() >> 16u) & 7u;
}

static inline __attribute__((always_inline))
bool instance_state_valid()
{
    return (sc_instance_state_per() != 0u) && true;
}

static inline __attribute__((always_inline))
void m_grass_kept(thread const uint4& m_k0, thread const uint4& m_k1, thread const uint4& m_k2, thread float4& m_r_pose0, thread float4& m_r_pose1, thread float4& m_r_pose2, thread float& m_graze, thread float& m_crop, thread float& m_hay, thread float3& m_cut, thread float& m_fairy_dead, thread float3& m_melt, thread float2& m_wash, thread float2& m_snow_pk, thread float& m_salt, thread float& m_flush, thread float3& m_tint, thread float3& m_ground_n)
{
    float2 m_b_hay = float2(as_type<half2>(m_k1.y));
    float2 m_scale_lift = float2(as_type<half2>(m_k0.z));
    float4 m_u0 = unpack_unorm4x8_to_float(m_k2.x);
    float4 m_u1 = unpack_unorm4x8_to_float(m_k2.y);
    float4 m_u2 = unpack_unorm4x8_to_float(m_k2.z);
    m_graze = m_u0.x;
    m_crop = m_u0.y;
    m_fairy_dead = m_u0.z;
    m_flush = m_u0.w;
    m_hay = m_b_hay.y;
    m_r_pose0 = float4(float2(as_type<half2>(m_k0.x)), float2(as_type<half2>(m_k0.y)));
    m_r_pose1 = float4(m_crop, m_scale_lift.x, float(m_k1.w >> 24u), 0.0);
    m_r_pose2 = float4(float2(as_type<half2>(m_k0.w)), 0.0, m_scale_lift.y);
    m_tint = float3(float2(as_type<half2>(m_k1.x)), m_b_hay.x);
    m_snow_pk = float2(as_type<half2>(m_k1.z));
    m_melt = float3(m_u1.zw, float2(as_type<half2>(m_k1.w)).x);
    m_salt = float((m_k1.w >> 16u) & 255u) / 255.0;
    m_wash = m_u1.xy;
    m_cut = float3(m_u2.z, unpack_unorm2x16_to_float(m_k2.z).x, m_u2.w);
    float2 m_oct = unpack_snorm2x16_to_float(m_k2.w);
    m_ground_n = fast::normalize(float3(m_oct.x, (1.0 - abs(m_oct.x)) - abs(m_oct.y), m_oct.y));
}

static inline __attribute__((always_inline))
void m_grass_blade_weather(thread const float3& m_base_w, thread float& m_wet, thread float& m_frost, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_state_map, texture2d<float> m_weather_frost_map, texture2d<float> m_weather_contact_map)
{
    m_wet = 0.0;
    m_frost = 0.0;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] > 0.0)
    {
        float2 m_half_texel = float2(0.5) / float2(int2(m_weather_state_map.get_width(), m_weather_state_map.get_height()));
        float2 m_uv = fast::clamp((m_base_w.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
        float _6465;
        if (as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_wet_lies])[0u]) != 0u)
        {
            _6465 = m_weather_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y;
        }
        else
        {
            _6465 = 0.0;
        }
        m_wet = _6465;
        float _6483;
        if (as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u)
        {
            _6483 = smoothstep(0.0, 0.300000011920928955078125, m_weather_frost_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).x);
        }
        else
        {
            _6483 = 0.0;
        }
        m_frost = _6483;
    }
    bool _6501 = ((device float*)&global_shader_uniforms.data[material.m_weather_contact_rect])[2u] > 0.0;
    bool _6511;
    if (_6501)
    {
        _6511 = as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_contact_lies])[0u]) != 0u;
    }
    else
    {
        _6511 = _6501;
    }
    if (_6511)
    {
        float2 m_cuv = (m_base_w.xz - global_shader_uniforms.data[material.m_weather_contact_rect].xy) / global_shader_uniforms.data[material.m_weather_contact_rect].zw;
        float2 m_ce = fast::min(m_cuv, float2(1.0) - m_cuv);
        float m_edge = smoothstep(0.0, 0.100000001490116119384765625, fast::min(m_ce.x, m_ce.y));
        if (m_edge > 0.0)
        {
            m_wet = fast::max(m_wet, m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cuv, level(0.0)).x * m_edge);
        }
    }
}

static inline __attribute__((always_inline))
float4 instance_state_read(thread const uint& p_index, thread int& vertex_instance_index, const device InstanceStates& __restrict instance_states)
{
    if ((p_index < sc_instance_state_per()) && true)
    {
        return instance_states.data[(1u + (uint(vertex_instance_index) * sc_instance_state_per())) + p_index];
    }
    return float4(0.0);
}

static inline __attribute__((always_inline))
uint m_grass_word_bits(thread const float& m_word)
{
    uint m_u = as_type<uint>(m_word);
    return (m_u & 536870911u) | ((m_u >> 2u) & 536870912u);
}

static inline __attribute__((always_inline))
float m_grass_get(thread const uint& m_word, thread const uint& m_shift, thread const uint& m_bits)
{
    uint m_top = (1u << m_bits) - 1u;
    return float((m_word >> m_shift) & m_top) / float(m_top);
}

static inline __attribute__((always_inline))
void m_grass_state_unpack_shade(thread const float4& m_pose1, thread const float4& m_pose2, thread const float4& m_shade, thread float& m_graze, thread float3& m_cut, thread float& m_fairy_dead, thread float3& m_fairy, thread float3& m_melt, thread float2& m_wash, thread float2& m_snow_pk, thread float& m_drift, thread float3& m_ground_n, thread float& m_salt, thread float& m_flush, thread float& m_wet, thread float& m_frost)
{
    float param = m_pose1.z;
    uint m_a = m_grass_word_bits(param);
    uint param_1 = m_a;
    uint param_2 = 2u;
    uint param_3 = 8u;
    uint param_4 = m_a;
    uint param_5 = 10u;
    uint param_6 = 8u;
    uint param_7 = m_a;
    uint param_8 = 18u;
    uint param_9 = 8u;
    m_melt = float3(m_grass_get(param_1, param_2, param_3), m_grass_get(param_4, param_5, param_6), m_grass_get(param_7, param_8, param_9) * 64.0);
    m_fairy_dead = float((m_a >> 26u) & 1u);
    float param_10 = m_pose2.y;
    uint m_b = m_grass_word_bits(param_10);
    float param_11 = m_pose2.z;
    uint m_c = m_grass_word_bits(param_11);
    uint param_12 = m_c;
    uint param_13 = 10u;
    uint param_14 = 10u;
    uint param_15 = m_c;
    uint param_16 = 20u;
    uint param_17 = 10u;
    m_wash = float2(m_grass_get(param_12, param_13, param_14), m_grass_get(param_15, param_16, param_17));
    float param_18 = m_shade.x;
    uint m_d = m_grass_word_bits(param_18);
    uint param_19 = m_d;
    uint param_20 = 0u;
    uint param_21 = 14u;
    m_drift = (m_grass_get(param_19, param_20, param_21) * 2.0) - 1.0;
    float param_22 = m_shade.y;
    uint m_e = m_grass_word_bits(param_22);
    uint param_23 = m_d;
    uint param_24 = 14u;
    uint param_25 = 16u;
    uint param_26 = m_e;
    uint param_27 = 20u;
    uint param_28 = 10u;
    m_snow_pk = float2(m_grass_get(param_23, param_24, param_25) * 8.0, m_grass_get(param_26, param_27, param_28) * 1000.0);
    uint param_29 = m_e;
    uint param_30 = 0u;
    uint param_31 = 10u;
    uint param_32 = m_e;
    uint param_33 = 10u;
    uint param_34 = 10u;
    float2 m_n = (float2(m_grass_get(param_29, param_30, param_31), m_grass_get(param_32, param_33, param_34)) * 2.0) - float2(1.0);
    m_ground_n = float3(m_n.x, sqrt(fast::max(1.0 - dot(m_n, m_n), 0.0)), m_n.y);
    float param_35 = m_shade.z;
    uint m_f = m_grass_word_bits(param_35);
    uint param_36 = m_f;
    uint param_37 = 0u;
    uint param_38 = 8u;
    m_graze = m_grass_get(param_36, param_37, param_38);
    uint param_39 = m_f;
    uint param_40 = 8u;
    uint param_41 = 8u;
    m_salt = m_grass_get(param_39, param_40, param_41);
    uint param_42 = m_f;
    uint param_43 = 16u;
    uint param_44 = 8u;
    m_flush = m_grass_get(param_42, param_43, param_44);
    uint param_45 = m_f;
    uint param_46 = 24u;
    uint param_47 = 6u;
    m_fairy = float3(m_grass_get(param_45, param_46, param_47), 0.0, 0.0);
    float param_48 = m_shade.w;
    uint m_g = m_grass_word_bits(param_48);
    uint param_49 = m_g;
    uint param_50 = 0u;
    uint param_51 = 10u;
    m_wet = m_grass_get(param_49, param_50, param_51);
    uint param_52 = m_g;
    uint param_53 = 10u;
    uint param_54 = 10u;
    m_frost = m_grass_get(param_52, param_53, param_54);
    uint param_55 = m_g;
    uint param_56 = 20u;
    uint param_57 = 10u;
    uint param_58 = m_b;
    uint param_59 = 20u;
    uint param_60 = 10u;
    uint param_61 = m_c;
    uint param_62 = 0u;
    uint param_63 = 10u;
    m_cut = float3(m_grass_get(param_55, param_56, param_57), m_grass_get(param_58, param_59, param_60), m_grass_get(param_61, param_62, param_63));
}

static inline __attribute__((always_inline))
void m_grass_state_unpack_pose(thread float4& m_pose1, thread float4& m_pose2, thread float& m_hay)
{
    float param = m_pose1.z;
    m_pose1.z = float(m_grass_word_bits(param) & 3u);
    float param_1 = m_pose2.y;
    uint m_w1 = m_grass_word_bits(param_1);
    uint m_hay_q = (m_w1 >> 10u) & 1023u;
    float _7417;
    if (m_hay_q == 0u)
    {
        _7417 = -1.0;
    }
    else
    {
        _7417 = (float(m_hay_q - 1u) / 1022.0) * 4.0;
    }
    m_hay = _7417;
    float3 m_shift = float3(0.0);
    if (m_hay_q != 0u)
    {
        float param_2 = m_pose2.x;
        uint m_w0 = m_grass_word_bits(param_2);
        uint param_3 = m_w0;
        uint param_4 = 0u;
        uint param_5 = 15u;
        uint param_6 = m_w0;
        uint param_7 = 15u;
        uint param_8 = 15u;
        uint param_9 = m_w1;
        uint param_10 = 0u;
        uint param_11 = 10u;
        m_shift = float3(((float2(m_grass_get(param_3, param_4, param_5), m_grass_get(param_6, param_7, param_8)) - float2(0.5)) * 2.0) * 2.5, m_grass_get(param_9, param_10, param_11) * 0.319999992847442626953125);
    }
    m_pose2.x = m_shift.x;
    m_pose2.y = m_shift.y;
    m_pose2.z = m_shift.z;
}

static inline __attribute__((always_inline))
float2 m_grass_rot(thread const float2& m_p, thread const float& m_a)
{
    float m_s = sin(m_a);
    float m_c = cos(m_a);
    return float2((m_c * m_p.x) - (m_s * m_p.y), (m_s * m_p.x) + (m_c * m_p.y));
}

static inline __attribute__((always_inline))
float m_grass_hash(thread const float2& m_p)
{
    return fract(sin(dot(m_p, float2(127.09999847412109375, 311.70001220703125))) * 43758.546875);
}

static inline __attribute__((always_inline))
float m_grass_noise(thread const float2& m_p)
{
    float2 m_i = floor(m_p);
    float2 m_f = fract(m_p);
    m_f = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 param = m_i;
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 param_3 = m_i + float2(1.0);
    return mix(mix(m_grass_hash(param), m_grass_hash(param_1), m_f.x), mix(m_grass_hash(param_2), m_grass_hash(param_3), m_f.x), m_f.y);
}

static inline __attribute__((always_inline))
float m_grass_patch_drift(thread const float2& m_xz)
{
    float2 param = m_xz;
    float param_1 = 0.60000002384185791015625;
    float2 param_2 = (m_grass_rot(param, param_1) * 0.02099999971687793731689453125) + float2(5.19999980926513671875);
    float2 param_3 = m_xz;
    float param_4 = 2.099999904632568359375;
    float2 param_5 = (m_grass_rot(param_3, param_4) * 0.02099999971687793731689453125) - float2(7.900000095367431640625);
    float2 m_warp = float2(m_grass_noise(param_2), m_grass_noise(param_5)) - float2(0.5);
    float2 m_q = m_xz + (m_warp * 30.0);
    float2 param_6 = m_q;
    float param_7 = 0.37000000476837158203125;
    float2 param_8 = m_grass_rot(param_6, param_7) * 0.0142999999225139617919921875;
    float2 param_9 = m_q;
    float param_10 = 1.90999996662139892578125;
    float2 param_11 = (m_grass_rot(param_9, param_10) * 0.039999999105930328369140625) + float2(3.7000000476837158203125);
    float m_drift = (m_grass_noise(param_8) * 0.64999997615814208984375) + (m_grass_noise(param_11) * 0.3499999940395355224609375);
    float m_d = (m_drift - 0.5) * 2.2000000476837158203125;
    return m_d / (1.0 + abs(m_d));
}

static inline __attribute__((always_inline))
float m_grass_salt_burn(thread const float2& m_p_xz, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_spray_map)
{
    bool _6653 = ((device float*)&global_shader_uniforms.data[material.m_weather_spray_rect])[2u] <= 0.0;
    bool _6665;
    if (!_6653)
    {
        _6665 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_spray_lies])[0u]) != 0u);
    }
    else
    {
        _6665 = _6653;
    }
    if (_6665)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_weather_spray_rect].xy) / global_shader_uniforms.data[material.m_weather_spray_rect].zw;
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float m_edge = smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_e.x, m_e.y));
    float _6698;
    if (m_edge > 0.0)
    {
        _6698 = smoothstep(0.1500000059604644775390625, 0.85000002384185791015625, m_weather_spray_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y) * m_edge;
    }
    else
    {
        _6698 = 0.0;
    }
    return _6698;
}

static inline __attribute__((always_inline))
void m_grass_blade_shade(thread const float3& m_base_w, thread const bool& m_ground, thread float& m_drift, thread float3& m_ground_n, thread float& m_salt, thread float& m_flush, thread float& m_wet, thread float& m_frost, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_data_map, texture2d<float> m_weather_state_map, texture2d<float> m_weather_frost_map, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_spray_map)
{
    float2 param = m_base_w.xz;
    m_drift = m_grass_patch_drift(param);
    m_ground_n = float3(0.0, 1.0, 0.0);
    bool _6726;
    if (m_ground)
    {
        _6726 = material.m_ground_data_rect.z > 0.0;
    }
    else
    {
        _6726 = m_ground;
    }
    if (_6726)
    {
        float2 m_ts = float2(int2(m_ground_data_map.get_width(), m_ground_data_map.get_height()));
        float2 m_uv = (m_base_w.xz - material.m_ground_data_rect.xy) / material.m_ground_data_rect.zw;
        float2 m_du = float2(1.0 / m_ts.x, 0.0);
        float2 m_dv = float2(0.0, 1.0 / m_ts.y);
        float m_hx = m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_du), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_du), level(0.0)).x;
        float m_hz = m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_dv), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_dv), level(0.0)).x;
        float2 m_cell = (material.m_ground_data_rect.zw * 2.0) / m_ts;
        m_ground_n = fast::normalize(float3((-m_hx) / m_cell.x, 1.0, (-m_hz) / m_cell.y));
    }
    float2 param_1 = m_base_w.xz;
    m_salt = m_grass_salt_burn(param_1, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_spray_map);
    m_flush = 0.0;
    if (material.m_burn_flush_rect.z > 0.0)
    {
        float2 m_fuv = (m_base_w.xz - material.m_burn_flush_rect.xy) / material.m_burn_flush_rect.zw;
        bool _6834 = all(m_fuv >= float2(0.0));
        bool _6840;
        if (_6834)
        {
            _6840 = all(m_fuv <= float2(1.0));
        }
        else
        {
            _6840 = _6834;
        }
        if (_6840)
        {
            m_flush = m_burn_flush_map.sample(SAMPLER_LINEAR_CLAMP, m_fuv, level(0.0)).x;
        }
    }
    float3 param_2 = m_base_w;
    float param_3;
    float param_4;
    m_grass_blade_weather(param_2, param_3, param_4, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_state_map, m_weather_frost_map, m_weather_contact_map);
    m_wet = param_3;
    m_frost = param_4;
}

static inline __attribute__((always_inline))
float m_wc_climate_mm(thread const float3& m_p, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT)
{
    float m_mm = -1.0;
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_climate_rect])[2u] > 0.0)
    {
        float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_climate_rect].xy) / global_shader_uniforms.data[material.m_terrain_climate_rect].zw;
        bool _2269 = all(m_uv >= float2(0.0));
        bool _2275;
        if (_2269)
        {
            _2275 = all(m_uv <= float2(1.0));
        }
        else
        {
            _2275 = _2269;
        }
        if (_2275)
        {
            m_mm = m_terrain_climate_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y * 1000.0;
        }
    }
    bool _2289 = m_mm < 0.0;
    bool _2298;
    if (_2289)
    {
        _2298 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0;
    }
    else
    {
        _2298 = _2289;
    }
    if (_2298)
    {
        m_mm = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[0u];
    }
    return m_mm;
}

static inline __attribute__((always_inline))
float m_wc_climate_july(thread const float3& m_p, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float _2217;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[3u] > 0.0)
    {
        _2217 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[0u] - ((((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[1u] * (m_p.y - ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[2u])) * 0.001000000047497451305389404296875);
    }
    else
    {
        _2217 = 99.0;
    }
    return _2217;
}

static inline __attribute__((always_inline))
float m_wc_climate_bare(thread const float3& m_p, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, material, global_shader_uniforms, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT);
    float _2315;
    if (m_mm < 0.0)
    {
        _2315 = 0.0;
    }
    else
    {
        _2315 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _2315;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, material, global_shader_uniforms)));
    return 1.0 - ((1.0 - m_dry) * (1.0 - m_cold));
}

static inline __attribute__((always_inline))
float m_wc_vn_hash(thread const float3& m_p)
{
    uint3 m_q = uint3(int3(m_p));
    uint m_h = ((m_q.x * 1597334677u) ^ (m_q.y * 3812015801u)) ^ (m_q.z * 2741598763u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_wc_vn(thread const float3& m_p)
{
    float3 m_i = floor(m_p);
    float3 m_f = fract(m_p);
    m_f = (m_f * m_f) * (float3(3.0) - (m_f * 2.0));
    float m_r = 0.0;
    for (int m_k = 0; m_k < 8; m_k++)
    {
        float3 m_o = float3(int3(m_k, m_k >> 1, m_k >> 2) & int3(1));
        float3 m_w = mix(float3(1.0) - m_f, m_f, m_o);
        float3 param = m_i + m_o;
        m_r += (m_wc_vn_hash(param) * ((m_w.x * m_w.y) * m_w.z));
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_wc_bare_patch(thread const float3& m_p, thread const float& m_bare, thread const float& m_fp)
{
    if (m_bare <= 0.0)
    {
        return 0.0;
    }
    float3 param = float3(m_p.x / 4.0, 3.7000000476837158203125, m_p.z / 4.0);
    float3 param_1 = float3(m_p.x / 1.2999999523162841796875, 8.1000003814697265625, m_p.z / 1.2999999523162841796875);
    float m_v = (0.64999997615814208984375 * m_wc_vn(param)) + (0.3499999940395355224609375 * m_wc_vn(param_1));
    float m_b = fast::clamp(m_bare, 0.00999999977648258209228515625, 0.9900000095367431640625);
    float m_t = 0.5 + ((0.1599999964237213134765625 * log(m_b / (1.0 - m_b))) / 1.7000000476837158203125);
    float m_e = fast::max(0.02999999932944774627685546875, m_fp * 0.20000000298023223876953125);
    float m_px = 1.0 - smoothstep(m_t - m_e, m_t + m_e, m_v);
    return mix(m_px, m_bare, smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_fp));
}

static inline __attribute__((always_inline))
float m_wc_climate_stature(thread const float3& m_p, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float3 param = m_p;
    return 0.300000011920928955078125 + (0.699999988079071044921875 * smoothstep(3.0, 11.0, m_wc_climate_july(param, material, global_shader_uniforms)));
}

static inline __attribute__((always_inline))
float m_wc_sorted_keep(thread const float& m_stones)
{
    return 0.0199999995529651641845703125 + ((0.180000007152557373046875 * smoothstep(0.1500000059604644775390625, 0.4000000059604644775390625, m_stones)) * (1.0 - smoothstep(0.60000002384185791015625, 0.85000002384185791015625, m_stones)));
}

static inline __attribute__((always_inline))
uint m_fairy_mix32(thread uint& m_x)
{
    m_x ^= (m_x >> 16u);
    m_x *= 2146121005u;
    m_x ^= (m_x >> 15u);
    m_x *= 2221713035u;
    m_x ^= (m_x >> 16u);
    return m_x;
}

static inline __attribute__((always_inline))
float m_fairy_unit(thread const uint& m_x)
{
    return float(m_x >> 8u) / 16777216.0;
}

static inline __attribute__((always_inline))
float3 m_fairy_ring_bands(thread const float2& m_p)
{
    int2 m_c = int2(floor(m_p / float2(40.0)));
    uint param = (uint(m_c.y) * 3625334849u) ^ 99540897u;
    uint _1796 = m_fairy_mix32(param);
    uint param_1 = (uint(m_c.x) * 2376512323u) ^ _1796;
    uint _1799 = m_fairy_mix32(param_1);
    uint m_h0 = _1799;
    uint param_2 = m_h0;
    if (m_fairy_unit(param_2) >= 0.300000011920928955078125)
    {
        return float3(0.0);
    }
    uint param_3 = m_h0 ^ 2654435769u;
    uint _1811 = m_fairy_mix32(param_3);
    uint param_4 = _1811;
    float m_u1 = m_fairy_unit(param_4);
    float m_radius = 2.0 + ((12.0 * m_u1) * m_u1);
    float m_room = (40.0 - (2.0 * m_radius)) - 2.0;
    uint param_5 = m_h0 ^ 2246822507u;
    uint _1839 = m_fairy_mix32(param_5);
    uint param_6 = _1839;
    uint param_7 = m_h0 ^ 3266489909u;
    uint _1856 = m_fairy_mix32(param_7);
    uint param_8 = _1856;
    float2 m_centre = float2((((float(m_c.x) * 40.0) + m_radius) + 1.0) + (m_room * m_fairy_unit(param_6)), (((float(m_c.y) * 40.0) + m_radius) + 1.0) + (m_room * m_fairy_unit(param_8)));
    float2 m_to = m_p - m_centre;
    float m_d = length(m_to) - m_radius;
    if ((m_d > 0.560000002384185791015625) || (m_d < (-1.11000001430511474609375)))
    {
        return float3(0.0);
    }
    float m_arc = 1.0;
    uint param_9 = m_h0 ^ 668265263u;
    uint _1886 = m_fairy_mix32(param_9);
    uint param_10 = _1886;
    float m_broken = m_fairy_unit(param_10);
    if (m_broken > 0.4000000059604644775390625)
    {
        float m_th = precise::atan2(m_to.y, m_to.x);
        uint param_11 = m_h0 ^ 374761393u;
        uint _1903 = m_fairy_mix32(param_11);
        uint param_12 = _1903;
        float m_pa = m_fairy_unit(param_12) * 6.283185482025146484375;
        uint param_13 = m_h0 ^ 3550635116u;
        uint _1911 = m_fairy_mix32(param_13);
        uint param_14 = _1911;
        float m_pb = m_fairy_unit(param_14) * 6.283185482025146484375;
        float m_s = (0.60000002384185791015625 * sin((3.0 * m_th) + m_pa)) + (0.4000000059604644775390625 * sin((5.0 * m_th) + m_pb));
        m_arc = smoothstep(-0.25, 0.0500000007450580596923828125, (m_s + 0.60000002384185791015625) - (0.60000002384185791015625 * m_broken));
    }
    float m_dark = smoothstep(-0.0500000007450580596923828125, 0.07999999821186065673828125, m_d) * (1.0 - smoothstep(0.430000007152557373046875, 0.550000011920928955078125, m_d));
    float m_dead = smoothstep(-0.5, -0.4000000059604644775390625, m_d) * (1.0 - smoothstep(-0.07999999821186065673828125, 0.0199999995529651641845703125, m_d));
    float m_inner = (0.5 * smoothstep(-1.10000002384185791015625, -0.949999988079071044921875, m_d)) * (1.0 - smoothstep(-0.550000011920928955078125, -0.449999988079071044921875, m_d));
    return float3(m_dark, m_dead, m_inner) * m_arc;
}

static inline __attribute__((always_inline))
float3 m_wc_terracette(thread const float3& m_p, thread const float2& m_grad)
{
    float m_steep = length(m_grad);
    float m_form = smoothstep(0.4699999988079071044921875, 0.699999988079071044921875, m_steep) * (1.0 - smoothstep(1.0, 1.25, m_steep));
    if (m_form <= 0.0)
    {
        return float3(0.0);
    }
    float m_coh = smoothstep(0.5, 1.0, m_steep);
    float3 param = float3((m_p.x * 0.070000000298023223876953125) + 41.0, 5.30000019073486328125, m_p.z * 0.070000000298023223876953125);
    float3 param_1 = float3((m_p.x * 0.23000000417232513427734375) + 7.0, 9.1000003814697265625, m_p.z * 0.23000000417232513427734375);
    float m_jog = ((m_wc_vn(param) - 0.5) * mix(1.10000002384185791015625, 0.449999988079071044921875, m_coh)) + ((m_wc_vn(param_1) - 0.5) * 0.300000011920928955078125);
    float m_vl = (m_p.y / 2.0) + m_jog;
    float3 param_2 = float3((m_p.x * 0.0199999995529651641845703125) + 9.0, 4.400000095367431640625, m_p.z * 0.0199999995529651641845703125);
    float m_v = m_vl + (0.119999997317790985107421875 * sin((3.7699115276336669921875 * m_vl) + (6.0 * m_wc_vn(param_2))));
    float m_n = floor(m_v);
    float m_ph = m_v - m_n;
    float m_tread = smoothstep(0.0, 0.0500000007450580596923828125, m_ph) * (1.0 - smoothstep(0.23999999463558197021484375, 0.310000002384185791015625, m_ph));
    float3 param_3 = float3((m_p.x * 0.04500000178813934326171875) + 3.0, m_n + 17.0, m_p.z * 0.04500000178813934326171875);
    float m_seg = m_wc_vn(param_3);
    float3 param_4 = float3((((0.800000011920928955078125 * m_p.x) + (0.60000002384185791015625 * m_p.z)) * 0.0500000007450580596923828125) + 13.0, 2.900000095367431640625, ((0.800000011920928955078125 * m_p.z) - (0.60000002384185791015625 * m_p.x)) * 0.0500000007450580596923828125);
    float3 param_5 = float3(((0.60000002384185791015625 * m_p.x) - (0.800000011920928955078125 * m_p.z)) * 0.12999999523162841796875, 6.69999980926513671875, ((0.60000002384185791015625 * m_p.z) + (0.800000011920928955078125 * m_p.x)) * 0.12999999523162841796875);
    float m_pa = (0.64999997615814208984375 * m_wc_vn(param_4)) + (0.3499999940395355224609375 * m_wc_vn(param_5));
    float3 param_6 = float3((((0.959999978542327880859375 * m_p.x) + (0.2800000011920928955078125 * m_p.z)) * 0.008000000379979610443115234375) + 5.0, 1.2999999523162841796875, ((0.959999978542327880859375 * m_p.z) - (0.2800000011920928955078125 * m_p.x)) * 0.008000000379979610443115234375);
    float m_pb = m_wc_vn(param_6);
    float m_graze = smoothstep(0.319999992847442626953125, 0.5, m_pa) * smoothstep(0.25, 0.5, m_pb);
    m_tread *= ((m_form * m_graze) * smoothstep(0.37999999523162841796875, 0.62000000476837158203125, m_seg));
    return float3(m_tread, m_ph, m_form);
}

static inline __attribute__((always_inline))
void m_grass_blade_stand(thread const float3& m_base_w, thread const float3x3& m_to_local, thread const float& m_rnd, thread float& m_h, thread float& m_w, thread float& m_graze, thread float& m_crop, thread float& m_hay, thread float3& m_cut, thread float3& m_hay_shift, thread float& m_hay_lift, thread float2& m_hay_lay, thread float3& m_fairy, thread float& m_fairy_dead, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_graze_map, texture2d<float> m_terrain_frost_map, texture2d<float> m_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_mow_state, texture2d<float> m_ground_data_map)
{
    if (material.m_burn_flush_rect.z > 0.0)
    {
        float2 m_fuv_h = (m_base_w.xz - material.m_burn_flush_rect.xy) / material.m_burn_flush_rect.zw;
        bool _2590 = all(m_fuv_h >= float2(0.0));
        bool _2596;
        if (_2590)
        {
            _2596 = all(m_fuv_h <= float2(1.0));
        }
        else
        {
            _2596 = _2590;
        }
        if (_2596)
        {
            m_h *= (1.0 - (0.89999997615814208984375 * sqrt(m_burn_flush_map.sample(SAMPLER_LINEAR_CLAMP, m_fuv_h, level(0.0)).x)));
        }
    }
    m_graze = 0.0;
    m_crop = 1.0;
    if (material.m_graze_rect.z > 0.0)
    {
        float2 m_guv = (m_base_w.xz - material.m_graze_rect.xy) / material.m_graze_rect.zw;
        bool _2631 = all(m_guv >= float2(0.0));
        bool _2637;
        if (_2631)
        {
            _2637 = all(m_guv <= float2(1.0));
        }
        else
        {
            _2637 = _2631;
        }
        if (_2637)
        {
            float2 m_gr = m_graze_map.sample(SAMPLER_LINEAR_CLAMP, m_guv, level(0.0)).xy;
            m_graze = m_gr.x;
            if (fract(m_rnd * 7.769999980926513671875) < m_gr.y)
            {
                m_h = 0.0;
                m_w = 0.0;
            }
            m_h *= (1.0 - (0.5 * m_gr.y));
            float2 param = (m_base_w.xz * 1.2999999523162841796875) + float2(3.099999904632568359375);
            float2 param_1 = (m_base_w.xz * 0.310000002384185791015625) + float2(17.0);
            float m_mosaic = (m_grass_noise(param) * 0.550000011920928955078125) + (m_grass_noise(param_1) * 0.449999988079071044921875);
            float m_patch_h = mix(0.64999997615814208984375, 1.5, smoothstep(0.300000011920928955078125, 0.75, m_mosaic)) * (1.0 + (1.2000000476837158203125 * smoothstep(0.7200000286102294921875, 0.86000001430511474609375, m_mosaic)));
            float m_bite = fract(m_rnd * 5.309999942779541015625);
            float m_crop_h = (material.m_graze_height * m_patch_h) * ((0.5 + ((0.800000011920928955078125 * m_bite) * m_bite)) + ((fract(m_rnd * 3.1700000762939453125) < 0.119999997317790985107421875) ? 0.60000002384185791015625 : 0.0));
            float m_h_full = m_h;
            m_h = mix(m_h, fast::min(m_h, m_crop_h), m_graze);
            m_crop = fast::clamp(m_h / fast::max(m_h_full, 9.9999997473787516355514526367188e-05), 0.0, 1.0);
            m_w *= (1.0 - (m_graze * (0.449999988079071044921875 + (0.20000000298023223876953125 * fract(m_rnd * 9.13000011444091796875)))));
        }
    }
    if (material.m_climate_bare != 0u)
    {
        float3 param_2 = m_base_w;
        float m_cb = m_wc_climate_bare(param_2, material, global_shader_uniforms, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT);
        bool _2757 = m_cb > 0.0;
        bool _2771;
        if (_2757)
        {
            float3 param_3 = m_base_w;
            float param_4 = m_cb;
            float param_5 = 0.0;
            _2771 = fract(m_rnd * 23.1700000762939453125) < m_wc_bare_patch(param_3, param_4, param_5);
        }
        else
        {
            _2771 = _2757;
        }
        if (_2771)
        {
            m_h = 0.0;
            m_w = 0.0;
        }
        float3 param_6 = m_base_w;
        m_h *= m_wc_climate_stature(param_6, material, global_shader_uniforms);
        if (((device float*)&global_shader_uniforms.data[material.m_terrain_frost_rect])[2u] > 0.0)
        {
            float2 m_fuv = (m_base_w.xz - global_shader_uniforms.data[material.m_terrain_frost_rect].xy) / global_shader_uniforms.data[material.m_terrain_frost_rect].zw;
            bool _2804 = all(m_fuv >= float2(0.0));
            bool _2810;
            if (_2804)
            {
                _2810 = all(m_fuv <= float2(1.0));
            }
            else
            {
                _2810 = _2804;
            }
            if (_2810)
            {
                float2 m_fr = m_terrain_frost_map.sample(SAMPLER_LINEAR_REPEAT, m_fuv, level(0.0)).xy;
                bool _2823 = m_fr.x > 0.0;
                bool _2838;
                if (_2823)
                {
                    float param_7 = m_fr.y;
                    _2838 = fract(m_rnd * 31.70999908447265625) >= mix(1.0, m_wc_sorted_keep(param_7), m_fr.x);
                }
                else
                {
                    _2838 = _2823;
                }
                if (_2838)
                {
                    m_h = 0.0;
                    m_w = 0.0;
                }
            }
        }
    }
    m_hay = -1.0;
    m_cut = float3(1.0, 0.0, 0.0);
    m_hay_shift = float3(0.0);
    m_hay_lift = 0.0;
    m_hay_lay = float2(0.0);
    if (material.m_mow_rect.z > 0.0)
    {
        float2 m_muv = (m_base_w.xz - material.m_mow_rect.xy) / material.m_mow_rect.zw;
        bool _2860 = all(m_muv >= float2(0.0));
        bool _2866;
        if (_2860)
        {
            _2866 = all(m_muv < float2(1.0));
        }
        else
        {
            _2866 = _2860;
        }
        if (_2866)
        {
            int m_mi = int((m_mow_map.sample(SAMPLER_NEAREST_CLAMP, m_muv, level(0.0)).x * 255.0) + 0.5);
            if (m_mi > 0)
            {
                float4 m_ms = m_mow_state.read(uint2(int2(m_mi - 1, 0)), 0);
                float m_md = m_ms.x;
                if (m_md >= 0.0)
                {
                    float m_stub = 0.07500000298023223876953125 + (0.02500000037252902984619140625 * fract(m_rnd * 29.299999237060546875));
                    float m_regrown = fast::min(m_h, m_stub + (fast::max(m_h - m_stub, 0.0) * smoothstep(4.0, 42.0, m_md)));
                    m_cut.x = fast::clamp(m_regrown / fast::max(m_h, 0.001000000047497451305389404296875), 0.0, 1.0);
                    if ((fract(m_rnd * 13.69999980926513671875) >= 0.60000002384185791015625) || (m_md >= 3.5))
                    {
                        m_h = m_regrown;
                        float2 _2953 = float2(fast::clamp(m_stub / fast::max(m_regrown, 0.001000000047497451305389404296875), 0.0, 1.0), 1.0 - (0.60000002384185791015625 * smoothstep(5.0, 21.0, m_md)));
                        m_cut.y = _2953.x;
                        m_cut.z = _2953.y;
                    }
                    else
                    {
                        float2 m_rd = float2(cos(m_ms.y), sin(m_ms.y));
                        float2 m_rn = float2(-m_rd.y, m_rd.x);
                        float _2977;
                        if (m_md < 1.0)
                        {
                            _2977 = 3.0;
                        }
                        else
                        {
                            _2977 = (m_md < 2.5) ? 0.0 : 6.0;
                        }
                        float m_pitch = _2977;
                        float m_half_w = (m_md < 1.0) ? 0.800000011920928955078125 : 0.60000002384185791015625;
                        float _2992;
                        if (m_md < 1.0)
                        {
                            _2992 = 0.100000001490116119384765625;
                        }
                        else
                        {
                            _2992 = (m_md < 2.5) ? 0.0350000001490116119384765625 : 0.300000011920928955078125;
                        }
                        float m_heap = _2992;
                        float m_across = 0.0;
                        float m_la = fract(m_rnd * 4.30000019073486328125) * 6.283199787139892578125;
                        if (m_pitch > 0.0)
                        {
                            float m_u = dot(m_base_w.xz, m_rn);
                            float m_row = floor(m_u / m_pitch);
                            float m_uc = (((m_row + 0.5) * m_pitch) + (0.20000000298023223876953125 * sin((dot(m_base_w.xz, m_rd) * 0.0599999986588954925537109375) + (m_row * 1.7000000476837158203125)))) + (0.07999999821186065673828125 * sin((dot(m_base_w.xz, m_rd) * 0.2700000107288360595703125) + (m_row * 0.4000000059604644775390625)));
                            float m_rel = fast::clamp(m_u - m_uc, (-0.5) * m_pitch, 0.5 * m_pitch);
                            float m_nrel = (m_rel * m_half_w) / (0.5 * m_pitch);
                            m_hay_shift = float3(m_rn.x, 0.0, m_rn.y) * (m_nrel - m_rel);
                            m_across = m_nrel / m_half_w;
                            m_la = (precise::atan2(m_rd.y, m_rd.x) + ((fract(m_rnd * 4.30000019073486328125) < 0.5) ? 0.0 : 3.1415998935699462890625)) + ((fract(m_rnd * 7.900000095367431640625) - 0.5) * 1.2999999523162841796875);
                        }
                        m_hay_lift = (m_heap * (1.0 - (m_across * m_across))) * fract(m_rnd * 3.309999942779541015625);
                        float2 m_lw = float2(cos(m_la), sin(m_la));
                        float2 m_ll = (m_to_local * float3(m_lw.x, 0.0, m_lw.y)).xz;
                        float2 _3129;
                        if (length(m_ll) > 9.9999997473787516355514526367188e-05)
                        {
                            _3129 = fast::normalize(m_ll);
                        }
                        else
                        {
                            _3129 = float2(0.0, 1.0);
                        }
                        m_hay_lay = _3129;
                        m_w *= ((m_pitch > 0.0) ? 1.0 : 1.39999997615814208984375);
                        m_hay = m_md;
                        m_cut.z = smoothstep(2.0, 25.0, m_ms.z);
                    }
                }
            }
        }
    }
    m_fairy_dead = 0.0;
    m_fairy = float3(0.0);
    if (material.m_fairy_rings > 0.0)
    {
        float2 param_8 = m_base_w.xz;
        m_fairy = m_fairy_ring_bands(param_8);
        m_h *= (1.0 + (0.4000000059604644775390625 * (m_fairy.x + m_fairy.z)));
        if (m_fairy.y > 0.0)
        {
            if (fract(m_rnd * 27.299999237060546875) < (0.300000011920928955078125 * m_fairy.y))
            {
                m_h = 0.0;
                m_w = 0.0;
            }
            m_h *= (1.0 - (0.3499999940395355224609375 * m_fairy.y));
            m_fairy_dead = step(fract(m_rnd * 19.1000003814697265625), 0.89999997615814208984375 * m_fairy.y);
        }
    }
    bool _3197 = material.m_terracettes > 0.0;
    bool _3204;
    if (_3197)
    {
        _3204 = material.m_ground_data_rect.z > 0.0;
    }
    else
    {
        _3204 = _3197;
    }
    bool _3209;
    if (_3204)
    {
        _3209 = m_hay < 0.0;
    }
    else
    {
        _3209 = _3204;
    }
    if (_3209)
    {
        float2 m_tts = float2(int2(m_ground_data_map.get_width(), m_ground_data_map.get_height()));
        float2 m_tuv = (m_base_w.xz - material.m_ground_data_rect.xy) / material.m_ground_data_rect.zw;
        float2 m_tdu = float2(1.0 / m_tts.x, 0.0);
        float2 m_tdv = float2(0.0, 1.0 / m_tts.y);
        float2 m_tcell = (material.m_ground_data_rect.zw * 2.0) / m_tts;
        float2 m_grad = float2(m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv + m_tdu), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv - m_tdu), level(0.0)).x, m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv + m_tdv), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv - m_tdv), level(0.0)).x) / m_tcell;
        float3 param_9 = m_base_w;
        float2 param_10 = m_grad;
        float3 m_terr = m_wc_terracette(param_9, param_10);
        float m_form = m_terr.z;
        if (m_form > 0.0)
        {
            float m_tread = m_terr.x;
            if (m_tread > 0.0)
            {
                if (fract(m_rnd * 33.09999847412109375) < (0.699999988079071044921875 * m_tread))
                {
                    m_h = 0.0;
                    m_w = 0.0;
                }
                m_h *= mix(1.0, 0.300000011920928955078125, m_tread);
            }
            else
            {
                m_h *= (1.0 + (0.1500000059604644775390625 * m_form));
            }
        }
    }
}

static inline __attribute__((always_inline))
float2 m_grass_band_scale(thread const float& m_p_w, thread const float& m_p_order, thread const float2& m_p_base_xz, thread const float4& m_p_fade_band, thread const float4& m_p_ring_band)
{
    if (m_p_w < 0.0)
    {
        float m_rd = fast::max(length(m_p_base_xz - m_p_fade_band.xy), 0.001000000047497451305389404296875);
        float m_rk = fast::min((m_p_ring_band.x * m_p_ring_band.x) / (m_rd * m_rd), 1.0);
        float _1662;
        if (m_p_fade_band.w > 0.0)
        {
            _1662 = fast::clamp((m_p_fade_band.z - m_rd) / m_p_fade_band.w, 0.0, 1.0);
        }
        else
        {
            _1662 = 0.0;
        }
        float m_near_keep = _1662;
        float _1679;
        if (m_p_ring_band.z > 0.0)
        {
            _1679 = fast::clamp((m_p_ring_band.y - m_rd) / m_p_ring_band.z, 0.0, 1.0);
        }
        else
        {
            _1679 = 1.0;
        }
        float m_far_keep = _1679;
        float m_rank = exp2((-floor(m_p_order)) / 1024.0);
        return float2(fast::min(rsqrt(m_rk), m_p_ring_band.w), smoothstep(1.0, 1.39999997615814208984375, ((m_rk * (1.0 - m_near_keep)) * m_far_keep) / m_rank));
    }
    if (m_p_fade_band.w > 0.0)
    {
        float m_keep_b = fast::clamp((m_p_fade_band.z - length(m_p_base_xz - m_p_fade_band.xy)) / m_p_fade_band.w, 0.0, 1.0);
        float m_order = floor(m_p_order) / 256.0;
        return float2(1.0, smoothstep(m_order, m_order + 0.1500000059604644775390625, m_keep_b * 1.14999997615814208984375));
    }
    return float2(1.0);
}

static inline __attribute__((always_inline))
float2 m_snow_pack_at(thread const float3& m_p_world_pos, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    bool _5231 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _5242;
    if (_5231)
    {
        _5242 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _5242 = _5231;
    }
    if (_5242)
    {
        return float2(0.0);
    }
    float4 m_s = float4(0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _5272 = all(m_wuv >= float2(0.0));
        bool _5278;
        if (_5272)
        {
            _5278 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _5278 = _5272;
        }
        if (_5278)
        {
            float2 m_wh = float2(0.5) / float2(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()));
            m_s = m_snow_world_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_wuv, m_wh, float2(1.0) - m_wh), level(0.0));
        }
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        float _5336;
        if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
        {
            _5336 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _5336 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _5336;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            m_s = mix(m_s, m_snow_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)), float4(m_nw));
        }
    }
    return float2(fast::max(m_s.x, 0.0), fast::max(m_s.w, 0.0) * 1000.0);
}

static inline __attribute__((always_inline))
float m_weather_open_profile(thread const float& m_z, thread const float& m_z0)
{
    return log(fast::max(m_z, 1.5 * m_z0) / m_z0) / log(10.0 / m_z0);
}

static inline __attribute__((always_inline))
float m_weather_shelter_factor(thread float& m_z, thread const float& m_z0, thread const float4& m_c)
{
    m_z = fast::max(m_z, 0.00999999977648258209228515625);
    float m_f = 1.0;
    bool _4491 = m_c.x > 0.0500000007450580596923828125;
    bool _4497;
    if (_4491)
    {
        _4497 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _4497 = _4491;
    }
    if (_4497)
    {
        float m_zb = fast::max(60.0, 4.0 * m_c.x);
        if (m_z < m_zb)
        {
            float m_d = 0.699999988079071044921875 * m_c.x;
            float m_z0c = 0.100000001490116119384765625 * m_c.x;
            float param = m_zb;
            float param_1 = m_z0;
            float m_ub = m_weather_open_profile(param, param_1);
            float m_span = log((m_zb - m_d) / m_z0c);
            float _4537;
            if (m_z >= m_c.x)
            {
                _4537 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _4537 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _4537;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _4584 = m_c.z < 1.0;
    bool _4590;
    if (_4584)
    {
        _4590 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _4590 = _4584;
    }
    if (_4590)
    {
        m_f *= mix(m_c.z, 1.0, smoothstep(m_c.w, 2.0 * m_c.w, m_z));
    }
    return fast::clamp(m_f, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_weather_patch_hash(thread const int& m_x, thread const int& m_y)
{
    uint m_h = (uint(m_x & 1023) * 1597334677u) ^ (uint(m_y & 1023) * 3812015801u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_weather_patch_value(thread const float2& m_p)
{
    float2 m_f = floor(m_p);
    int2 m_i = int2(m_f);
    float2 m_t = m_p - m_f;
    float2 m_u = (m_t * m_t) * (float2(3.0) - (m_t * 2.0));
    int param = m_i.x;
    int param_1 = m_i.y;
    float m_a = m_weather_patch_hash(param, param_1);
    int param_2 = m_i.x + 1;
    int param_3 = m_i.y;
    float m_b = m_weather_patch_hash(param_2, param_3);
    int param_4 = m_i.x;
    int param_5 = m_i.y + 1;
    float m_cc = m_weather_patch_hash(param_4, param_5);
    int param_6 = m_i.x + 1;
    int param_7 = m_i.y + 1;
    float m_d = m_weather_patch_hash(param_6, param_7);
    return mix(mix(m_a, m_b, m_u.x), mix(m_cc, m_d, m_u.x), m_u.y);
}

static inline __attribute__((always_inline))
float m_weather_patch(thread const float2& m_xz, thread const float& m_z, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float m_fade = 1.0 - smoothstep(0.5 / ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u], 2.0 / ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u], m_z);
    if ((((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[3u] <= 0.0) || (m_fade <= 0.0))
    {
        return 1.0;
    }
    float2 m_q = (m_xz - global_shader_uniforms.data[material.m_weather_patch_info].xy) * ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u];
    float2 param = m_q;
    float2 param_1 = (m_q * 2.0) + float2(17.0);
    float m_n = (0.64999997615814208984375 * m_weather_patch_value(param)) + (0.3499999940395355224609375 * m_weather_patch_value(param_1));
    return fast::max(1.0 + ((m_fade * ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[3u]) * (m_n - 0.5)), 0.0500000007450580596923828125);
}

static inline __attribute__((always_inline))
float m_grass_wind_fronts(thread const float& m_along_pos, thread const float& m_across_pos, thread const float& m_uc, thread const float& m_time, thread float& m_patchy, constant MaterialUniforms& material)
{
    float m_hc = fast::max(material.m_canopy_height, 0.0500000007450580596923828125);
    float m_a = m_along_pos - (m_uc * m_time);
    float m_bent = (m_along_pos + (m_hc * sin(((6.283199787139892578125 * m_across_pos) / (2.5 * m_hc)) + sin((6.283199787139892578125 * m_a) / (4.0 * m_hc))))) + ((0.5 * m_hc) * sin((6.283199787139892578125 * ((m_across_pos / m_hc) - (m_a / (2.5 * m_hc)))) + 2.0));
    m_patchy = 0.5 + ((0.5 * sin(6.283199787139892578125 * ((m_across_pos / (4.0 * m_hc)) + (m_a / (2.5 * m_hc))))) * sin((6.283199787139892578125 * ((m_across_pos / (1.5 * m_hc)) - (m_a / (3.0 * m_hc)))) + 1.7000000476837158203125));
    return m_bent;
}

static inline __attribute__((always_inline))
float3 m_grass_weather_wind(thread const float3& m_wp, thread const float& m_height, thread const float& m_omega0, thread const float& m_zeta, thread const float& m_jitter, thread const float& m_time, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts)
{
    bool _4614 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _4623;
    if (!_4614)
    {
        _4623 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _4623 = _4614;
    }
    if (_4623)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _4683 = m_su.x >= 0.0;
        bool _4689;
        if (_4683)
        {
            _4689 = m_su.y >= 0.0;
        }
        else
        {
            _4689 = _4683;
        }
        bool _4695;
        if (_4689)
        {
            _4695 = m_su.x <= 1.0;
        }
        else
        {
            _4695 = _4689;
        }
        bool _4701;
        if (_4695)
        {
            _4701 = m_su.y <= 1.0;
        }
        else
        {
            _4701 = _4695;
        }
        if (_4701)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _4722 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _4722;
    float param_3 = m_z;
    float param_4 = m_z0;
    float m_profile = m_weather_open_profile(param_3, param_4);
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_profile * m_f) * m_weather_patch(param_5, param_6, material, global_shader_uniforms));
    float3 m_v = float3(m_m.x, 0.0, m_m.y);
    float m_speed = length(m_m10);
    bool _4752 = m_speed < 0.001000000047497451305389404296875;
    bool _4761;
    if (!_4752)
    {
        _4761 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _4761 = _4752;
    }
    if (_4761)
    {
        return m_v;
    }
    float m_sigma = (((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] * m_speed) * sqrt(m_f);
    float2 m_ea = global_shader_uniforms.data[material.m_weather_wind_info].xy;
    float2 m_ec = float2(-m_ea.y, m_ea.x);
    float m_a = dot(m_wp.xz, m_ea);
    float m_cr = dot(m_wp.xz, m_ec);
    float3 m_g = float3(0.0);
    float m_c;
    for (int m_i = 0; m_i < 24; m_i++)
    {
        float4 m_w = m_weather_gusts.read(uint2(int2(m_i, 0)), 0);
        float m_r = (abs(m_w.x) * m_speed) / m_omega0;
        float m_ph = ((m_w.x * m_a) + (m_w.y * m_cr)) + m_w.w;
        if (m_r < 0.25)
        {
            m_c = m_w.z * cos(m_ph);
        }
        else
        {
            if (m_r > 4.0)
            {
                m_c = 0.0;
            }
            else
            {
                float m_re = 1.0 - (m_r * m_r);
                float m_im = (2.0 * m_zeta) * m_r;
                float m_mag = fast::max(sqrt((m_re * m_re) + (m_im * m_im)), 9.9999997473787516355514526367188e-05);
                m_c = ((m_w.z * fast::min(1.0 / m_mag, 1.0)) / m_mag) * ((cos(m_ph) * m_re) + (sin(m_ph) * m_im));
            }
        }
        if (m_i < 8)
        {
            m_g.x += m_c;
        }
        else
        {
            if (m_i < 16)
            {
                m_g.y += m_c;
            }
            else
            {
                m_g.z += m_c;
            }
        }
    }
    float2 m_along = m_m10 / float2(m_speed);
    float2 m_across = float2(-m_along.y, m_along.x);
    float m_f0 = m_omega0 / 6.283199787139892578125;
    float m_lu = 56.700000762939453125 / m_speed;
    float m_density = (((m_sigma * m_sigma) * 4.0) * m_lu) / powr(1.0 + ((6.0 * m_f0) * m_lu), 1.66666662693023681640625);
    float m_amp = sqrt(((m_density * 3.1415998935699462890625) * m_f0) / (4.0 * m_zeta));
    float m_uc = fast::max(((1.7999999523162841796875 * m_profile) * m_f) * m_speed, 0.300000011920928955078125);
    float m_wa = m_omega0 * (1.0 - m_zeta);
    float m_wb = m_omega0 * (1.0 + m_zeta);
    float m_across_pos = dot(m_wp.xz, m_across);
    float m_along_pos = dot(m_wp.xz, m_along);
    float param_7 = m_along_pos;
    float param_8 = m_across_pos;
    float param_9 = m_uc;
    float param_10 = m_time;
    float param_11;
    float _5002 = m_grass_wind_fronts(param_7, param_8, param_9, param_10, param_11, material);
    float m_patchy = param_11;
    m_along_pos = _5002;
    float m_res = (m_amp * m_patchy) * (cos((m_wa * (m_time - (m_along_pos / m_uc))) + (m_jitter * 2.0)) + cos(((m_wb * (m_time - (m_along_pos / m_uc))) + 2.099999904632568359375) + (m_jitter * 2.0)));
    float2 m_hz = (((m_along * m_g.x) + (m_across * m_g.y)) * m_sigma) + (m_along * m_res);
    return m_v + float3(m_hz.x, m_g.z * m_sigma, m_hz.y);
}

static inline __attribute__((always_inline))
float m_vegetation_kaimal_gusts(thread const float& m_along_pos, thread const float& m_u, thread const float& m_time, thread const float& m_jitter)
{
    float m_g = 0.0;
    float m_n = 0.0199999995529651641845703125;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        float m_x = (m_n * 56.700000762939453125) / fast::max(m_u, 0.300000011920928955078125);
        float m_f = (4.0 * m_x) / powr(1.0 + (6.0 * m_x), 1.66666662693023681640625);
        m_g += ((0.300000011920928955078125 * sqrt((2.0 * m_f) * 1.09860002994537353515625)) * cos((((6.283199787139892578125 * m_n) * ((m_along_pos / fast::max(m_u, 0.300000011920928955078125)) - m_time)) + (float(m_i) * 2.099999904632568359375)) + (m_jitter * 0.5)));
        m_n *= 3.0;
    }
    return m_g;
}

static inline __attribute__((always_inline))
float3 m_grass_wind_ambient(thread const float3& m_wp, thread const float& m_h, thread const float& m_time, thread const float& m_omega0, thread const float& m_jitter, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] > 0.0)
    {
        float3 param = m_wp;
        float param_1 = m_h;
        float param_2 = m_omega0;
        float param_3 = 0.1500000059604644775390625;
        float param_4 = m_jitter;
        float param_5 = m_time;
        return m_grass_weather_wind(param, param_1, param_2, param_3, param_4, param_5, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts);
    }
    float m_s = length(material.m_fallback_wind);
    if (m_s < 9.9999997473787516355514526367188e-05)
    {
        return float3(0.0);
    }
    float2 m_d = material.m_fallback_wind / float2(m_s);
    float m_al = dot(m_wp.xz, m_d);
    float m_cr = dot(m_wp.xz, float2(-m_d.y, m_d.x));
    float param_6 = m_al;
    float param_7 = m_cr;
    float param_8 = 1.7999999523162841796875 * m_s;
    float param_9 = m_time;
    float param_10;
    float _5182 = m_grass_wind_fronts(param_6, param_7, param_8, param_9, param_10, material);
    float m_patchy = param_10;
    m_al = _5182;
    float param_11 = m_al;
    float param_12 = m_s;
    float param_13 = m_time;
    float param_14 = m_jitter;
    float m_g = 1.0 + (m_patchy * m_vegetation_kaimal_gusts(param_11, param_12, param_13, param_14));
    return float3(material.m_fallback_wind.x, 0.0, material.m_fallback_wind.y) * m_g;
}

static inline __attribute__((always_inline))
float3 m_fire_wind_at(thread const float2& m_xz, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_fire_wind_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_wind_rect])[2u] <= 0.0)
    {
        return float3(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_wind_rect].xy) / global_shader_uniforms.data[material.m_fire_wind_rect].zw;
    bool _4207 = any(m_uv < float2(0.0));
    bool _4214;
    if (!_4207)
    {
        _4214 = any(m_uv > float2(1.0));
    }
    else
    {
        _4214 = _4207;
    }
    if (_4214)
    {
        return float3(0.0);
    }
    float2 m_w = m_fire_wind_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).xy;
    return float3(m_w.x, 0.0, m_w.y);
}

static inline __attribute__((always_inline))
float3 m_grass_wind(thread const float3& m_wp, thread const float& m_h, thread const float& m_time, thread const float& m_omega0, thread const float& m_jitter, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_fire_wind_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts)
{
    float3 param = m_wp;
    float param_1 = m_h;
    float param_2 = m_time;
    float param_3 = m_omega0;
    float param_4 = m_jitter;
    float2 param_5 = m_wp.xz;
    return m_grass_wind_ambient(param, param_1, param_2, param_3, param_4, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts) + m_fire_wind_at(param_5, material, global_shader_uniforms, SAMPLER_LINEAR_REPEAT, m_fire_wind_map);
}

static inline __attribute__((always_inline))
float m_snow_press(thread const float2& m_p_pack, thread const float& m_p_stiffness)
{
    float m_load = (m_p_pack.y * 9.81000041961669921875) * m_p_pack.x;
    return smoothstep(0.0, 1.0, m_load / (300.0 * fast::max(m_p_stiffness * m_p_stiffness, 0.0500000007450580596923828125))) * smoothstep(0.0199999995529651641845703125, 0.0599999986588954925537109375, m_p_pack.x);
}

static inline __attribute__((always_inline))
float m_grass_ground_worn(thread const float2& m_p_xz, thread const float& m_p_resistance, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map)
{
    bool _3568 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[3u] <= 0.0;
    bool _3577;
    if (!_3568)
    {
        _3577 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u] <= 0.0;
    }
    else
    {
        _3577 = _3568;
    }
    if (_3577)
    {
        return 1.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_wear_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u]);
    bool _3597 = any(m_uv < float2(0.0));
    bool _3604;
    if (!_3597)
    {
        _3604 = any(m_uv > float2(1.0));
    }
    else
    {
        _3604 = _3597;
    }
    if (_3604)
    {
        return 1.0;
    }
    float m_passes = m_ground_wear_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x;
    float m_x = (20.0 * m_passes) / fast::max(m_p_resistance, 1.0);
    float _3625;
    if (m_x > 0.0)
    {
        _3625 = (1.0 - smoothstep(2.5, 5.0, m_x)) / (1.0 + (m_x * m_x));
    }
    else
    {
        _3625 = 1.0;
    }
    return _3625;
}

static inline __attribute__((always_inline))
float4 m_grass_ground_mud(thread const float2& m_p_xz, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_wet_map)
{
    if (!(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_plant_mud_lies])[0u]) != 0u))
    {
        return float4(0.0);
    }
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    bool _3345 = m_ts.x < 5;
    bool _3352;
    if (!_3345)
    {
        _3352 = m_ts.y < 2;
    }
    else
    {
        _3352 = _3345;
    }
    if (_3352)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _3370 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _3388;
    if (!_3370)
    {
        _3388 = abs(m_ground_wet_map.read(uint2(int2(4, m_ts.y - 1)), 0).w - 6.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _3388 = _3370;
    }
    bool _3395;
    if (!_3388)
    {
        _3395 = m_r.z <= 0.0;
    }
    else
    {
        _3395 = _3388;
    }
    if (_3395)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_p_xz - m_r.xy) / float2(m_r.z);
    bool _3410 = any(m_uv < float2(0.0));
    bool _3417;
    if (!_3410)
    {
        _3417 = any(m_uv > float2(1.0));
    }
    else
    {
        _3417 = _3410;
    }
    if (_3417)
    {
        return float4(0.0);
    }
    int m_blocks = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _3433 = m_ts.x > m_k;
        bool _3453;
        if (_3433)
        {
            _3453 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _3453 = _3433;
        }
        m_blocks += int(_3453);
    }
    bool _3464 = m_ts.x > 5;
    bool _3481;
    if (_3464)
    {
        _3481 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _3481 = _3464;
    }
    bool _3486 = m_ts.x > 6;
    bool _3503;
    if (_3486)
    {
        _3503 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _3503 = _3486;
    }
    bool _3509 = m_ts.x > 7;
    bool _3526;
    if (_3509)
    {
        _3526 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _3526 = _3509;
    }
    int m_at = (((m_blocks - 1) - int(_3481)) - int(_3503)) - int(_3526);
    float m_rows = float((m_ts.y - 1) / m_blocks);
    float m_v = fast::clamp(m_uv.y * m_rows, 0.5, m_rows - 0.5) + (float(m_at) * m_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_uv.x, m_v / float(m_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float3 m_grass_ground_opened(thread const float2& m_p_xz, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_wear_map, texture2d<float> m_ground_deform_map, texture2d<float> m_ground_deform_near_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0)
    {
        float2 param = m_p_xz;
        float param_1 = 300.0;
        float m_worn = m_grass_ground_worn(param, param_1, material, global_shader_uniforms, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
        return float3(smoothstep(1.0, 0.60000002384185791015625, m_worn), 1.0 - m_worn, 0.0);
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _3676 = any(m_uv < float2(0.0));
    bool _3683;
    if (!_3676)
    {
        _3683 = any(m_uv > float2(1.0));
    }
    else
    {
        _3683 = _3676;
    }
    if (_3683)
    {
        float2 param_2 = m_p_xz;
        float param_3 = 300.0;
        float m_worn_1 = m_grass_ground_worn(param_2, param_3, material, global_shader_uniforms, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
        return float3(smoothstep(1.0, 0.60000002384185791015625, m_worn_1), 1.0 - m_worn_1, 0.0);
    }
    float4 m_d = m_ground_deform_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    if (((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u] > 0.0)
    {
        float2 m_e = fast::min(m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy, (global_shader_uniforms.data[material.m_ground_deform_near_rect].xy + float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])) - m_p_xz);
        float m_nw = smoothstep(0.0, 1.0, fast::min(m_e.x, m_e.y));
        if (m_nw > 0.0)
        {
            m_d = mix(m_d, m_ground_deform_near_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])), level(0.0)), float4(m_nw));
        }
    }
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float2 param_4 = m_p_xz;
    float m_thrown = m_grass_ground_mud(param_4, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_wet_map).x;
    float m_flat_ = fast::max(smoothstep(0.00200000009499490261077880859375, 0.008000000379979610443115234375, abs(m_d.x)) * (1.0 - fast::min(4.0 * m_regrown, 1.0)), smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z)) * (1.0 - m_thrown));
    float m_relief = smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, abs(m_d.x)) * (1.0 - m_regrown);
    float _3811;
    if (m_d.w < 0.0)
    {
        _3811 = 1.0;
    }
    else
    {
        _3811 = smoothstep(0.0005000000237487256526947021484375, 0.0030000000260770320892333984375, m_d.y);
    }
    float m_water = _3811;
    float2 param_5 = m_p_xz;
    float param_6 = 300.0;
    float m_worn_2 = m_grass_ground_worn(param_5, param_6, material, global_shader_uniforms, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
    if (m_worn_2 < 1.0)
    {
        m_flat_ = fast::max(m_flat_, smoothstep(1.0, 0.60000002384185791015625, m_worn_2));
        m_water = fast::max(m_water, 1.0 - m_worn_2);
    }
    return float3(m_flat_, fast::max(m_relief, m_water), m_d.x);
}

static inline __attribute__((always_inline))
uint m_deer_mix32(thread uint& m_x)
{
    m_x ^= (m_x >> 16u);
    m_x *= 2146121005u;
    m_x ^= (m_x >> 15u);
    m_x *= 2221713035u;
    m_x ^= (m_x >> 16u);
    return m_x;
}

static inline __attribute__((always_inline))
float m_deer_unit(thread const uint& m_x)
{
    return float(m_x >> 8u) / 16777216.0;
}

static inline __attribute__((always_inline))
float3 m_deer_bed(thread const float2& m_p, thread const float& m_day)
{
    int2 m_c = int2(floor(m_p / float2(32.0)));
    uint param = (uint(m_c.y) * 2246822519u) ^ 233720813u;
    uint _1251 = m_deer_mix32(param);
    uint param_1 = (uint(m_c.x) * 2654435761u) ^ _1251;
    uint _1254 = m_deer_mix32(param_1);
    uint m_h0 = _1254;
    uint param_2 = m_h0;
    if (m_deer_unit(param_2) >= 0.4000000059604644775390625)
    {
        return float3(0.0);
    }
    float m_m = 3.7999999523162841796875;
    uint param_3 = m_h0 ^ 668265263u;
    uint _1280 = m_deer_mix32(param_3);
    uint param_4 = _1280;
    uint param_5 = m_h0 ^ 374761393u;
    uint _1298 = m_deer_mix32(param_5);
    uint param_6 = _1298;
    float2 m_site = float2(((float(m_c.x) * 32.0) + m_m) + ((32.0 - (2.0 * m_m)) * m_deer_unit(param_4)), ((float(m_c.y) * 32.0) + m_m) + ((32.0 - (2.0 * m_m)) * m_deer_unit(param_6)));
    float2 m_ds = m_p - m_site;
    if (dot(m_ds, m_ds) > 12.95999908447265625)
    {
        return float3(0.0);
    }
    uint param_7 = m_h0 ^ 3550635116u;
    uint _1321 = m_deer_mix32(param_7);
    uint param_8 = _1321;
    bool m_red = m_deer_unit(param_8) < 0.300000011920928955078125;
    uint param_9 = m_h0 ^ 4251993797u;
    uint _1330 = m_deer_mix32(param_9);
    uint param_10 = _1330;
    int m_n = 1 + int(m_deer_unit(param_10) * 2.999000072479248046875);
    float3 m_best = float3(0.0);
    float _1369;
    float _1398;
    float2 _1529;
    for (int m_i = 0; m_i < m_n; m_i++)
    {
        uint param_11 = m_h0 ^ (2654435769u * uint(m_i + 1));
        uint _1356 = m_deer_mix32(param_11);
        uint m_hb = _1356;
        uint param_12 = m_hb ^ 1u;
        uint _1361 = m_deer_mix32(param_12);
        uint param_13 = _1361;
        float m_ang = m_deer_unit(param_13) * 6.283185482025146484375;
        if (m_i == 0)
        {
            _1369 = 0.0;
        }
        else
        {
            uint param_14 = m_hb ^ 2u;
            uint _1379 = m_deer_mix32(param_14);
            uint param_15 = _1379;
            _1369 = 2.599999904632568359375 * (0.449999988079071044921875 + (0.550000011920928955078125 * m_deer_unit(param_15)));
        }
        float m_dist = _1369;
        float2 m_cc = m_site + (float2(cos(m_ang), sin(m_ang)) * m_dist);
        if (m_red)
        {
            uint param_16 = m_hb ^ 3u;
            uint _1405 = m_deer_mix32(param_16);
            uint param_17 = _1405;
            _1398 = 1.2999999523162841796875 + (0.4000000059604644775390625 * m_deer_unit(param_17));
        }
        else
        {
            uint param_18 = m_hb ^ 3u;
            uint _1414 = m_deer_mix32(param_18);
            uint param_19 = _1414;
            _1398 = 0.89999997615814208984375 + (0.300000011920928955078125 * m_deer_unit(param_19));
        }
        float m_len = _1398;
        uint param_20 = m_hb ^ 4u;
        uint _1425 = m_deer_mix32(param_20);
        uint param_21 = _1425;
        float m_yaw = m_deer_unit(param_21) * 6.283185482025146484375;
        float2 m_ax = float2(cos(m_yaw), sin(m_yaw));
        float2 m_ay = float2(-m_ax.y, m_ax.x);
        float2 m_d = m_p - m_cc;
        float m_u = dot(m_d, m_ax) / (0.5 * m_len);
        float m_v = dot(m_d, m_ay) / (0.310000002384185791015625 * m_len);
        float m_q = sqrt((m_u * m_u) + (m_v * m_v));
        if (m_q >= 1.0)
        {
            continue;
        }
        uint param_22 = m_hb ^ 5u;
        uint _1482 = m_deer_mix32(param_22);
        uint param_23 = _1482;
        float m_period = 6.0 + (8.0 * m_deer_unit(param_23));
        uint param_24 = m_hb ^ 6u;
        uint _1494 = m_deer_mix32(param_24);
        uint param_25 = _1494;
        float m_age = mod(m_day + (m_period * m_deer_unit(param_25)), m_period);
        float m_press = (1.0 - smoothstep(0.699999988079071044921875, 1.0, m_q)) * (1.0 - smoothstep(0.5, 10.0, m_age));
        if (m_press <= m_best.x)
        {
            continue;
        }
        float m_turn = ((m_hb & 128u) != 0u) ? 1.0 : (-1.0);
        if (length(m_d) > 9.9999997473787516355514526367188e-05)
        {
            _1529 = fast::normalize(m_d);
        }
        else
        {
            _1529 = m_ax;
        }
        float2 m_radial = _1529;
        float2 m_tang = float2(-m_radial.y, m_radial.x) * m_turn;
        m_best = float3(m_press, fast::normalize(m_tang + (m_radial * 0.449999988079071044921875)));
    }
    return m_best;
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _1591 = any(m_uv < float2(0.0));
    bool _1599;
    if (!_1591)
    {
        _1599 = any(m_uv > float2(1.0));
    }
    else
    {
        _1599 = _1591;
    }
    if (_1599)
    {
        return float4(0.0);
    }
    float4 m_s = m_fire_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    return float4(m_s.x, m_s.y, (m_s.z * m_s.z) * 32.0, (m_s.w * m_s.w) * 48.0);
}

static inline __attribute__((always_inline))
float m_wc_terracette_soil(thread const float4& m_g)
{
    return smoothstep(0.0500000007450580596923828125, 0.20000000298023223876953125, m_g.x) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, fast::max(fast::clamp(m_g.y, 0.0, 1.0), abs(m_g.z))));
}

static inline __attribute__((always_inline))
float m_wc_tc_int(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _3867;
    if (m_ph < 0.2800000011920928955078125)
    {
        _3867 = (((-0.5) * m_ph) * m_ph) + (0.14000000059604644775390625 * m_ph);
    }
    else
    {
        _3867 = (0.1944444477558135986328125 * (((1.0 - m_ph) * (1.0 - m_ph)) - 0.518400013446807861328125)) + (0.14000000059604644775390625 * (m_ph - 0.2800000011920928955078125));
    }
    return _3867;
}

static inline __attribute__((always_inline))
float m_wc_tc_o(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _3900;
    if (m_ph < 0.2800000011920928955078125)
    {
        _3900 = -m_ph;
    }
    else
    {
        _3900 = ((-0.2800000011920928955078125) * (1.0 - m_ph)) / 0.7200000286102294921875;
    }
    return _3900 + 0.14000000059604644775390625;
}

static inline __attribute__((always_inline))
float2 m_wc_terracette_step(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, thread const float& m_share)
{
    if (m_share <= 0.0)
    {
        return float2(0.0);
    }
    float3 param = m_p;
    float2 param_1 = m_grad;
    float3 m_t = m_wc_terracette(param, param_1);
    if (m_t.z <= 0.0)
    {
        return float2(0.0);
    }
    float m_steep = length(m_grad);
    float3 param_2 = float3(m_p.x, m_p.y - ((m_t.y - 0.14000000059604644775390625) * 2.0), m_p.z);
    float2 param_3 = m_grad;
    float m_k = m_wc_terracette(param_2, param_3).x * m_share;
    float m_d = fast::max(((0.5 * m_width) * m_steep) / 2.0, 0.0040000001899898052215576171875);
    if ((m_k <= 0.0) || (m_d >= 0.5))
    {
        return float2(0.0);
    }
    float m_f = 1.0 - smoothstep(0.300000011920928955078125, 0.5, m_d);
    float param_4 = m_t.y + m_d;
    float param_5 = m_t.y - m_d;
    float param_6 = m_t.y + m_d;
    float param_7 = m_t.y - m_d;
    return float2((2.0 * m_k) * (m_wc_tc_int(param_4) - m_wc_tc_int(param_5)), m_k * (m_wc_tc_o(param_6) - m_wc_tc_o(param_7))) * (m_f / (2.0 * m_d));
}

static inline __attribute__((always_inline))
float m_grass_terracette_lift(thread const float3& m_root, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_data_map, texture2d<float> m_terrain_geology_map)
{
    bool _4019 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] <= 0.0;
    bool _4026;
    if (!_4019)
    {
        _4026 = material.m_ground_data_rect.z <= 0.0;
    }
    else
    {
        _4026 = _4019;
    }
    if (_4026)
    {
        return 0.0;
    }
    float2 m_ts = float2(int2(m_ground_data_map.get_width(), m_ground_data_map.get_height()));
    float2 m_uv = (m_root.xz - material.m_ground_data_rect.xy) / material.m_ground_data_rect.zw;
    float2 m_du = float2(1.0 / m_ts.x, 0.0);
    float2 m_dv = float2(0.0, 1.0 / m_ts.y);
    float2 m_cell = (material.m_ground_data_rect.zw * 2.0) / m_ts;
    float2 m_grad = float2(m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_du), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_du), level(0.0)).x, m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_dv), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_dv), level(0.0)).x) / m_cell;
    float3 m_p = float3(m_root.x, m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x, m_root.z);
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0)
    {
        float2 m_gs = float2(int2(m_terrain_geology_map.get_width(), m_terrain_geology_map.get_height()));
        float2 m_g = fast::clamp((m_root.xz - global_shader_uniforms.data[material.m_terrain_geology_rect].xy) / global_shader_uniforms.data[material.m_terrain_geology_rect].zw, float2(0.0), float2(1.0));
        float4 param = m_terrain_geology_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_g * (m_gs - float2(1.0))) + float2(0.5)) / m_gs), level(0.0));
        m_share *= m_wc_terracette_soil(param);
    }
    float3 param_1 = m_p;
    float2 param_2 = m_grad;
    float param_3 = 0.5;
    float param_4 = m_share;
    return m_wc_terracette_step(param_1, param_2, param_3, param_4).x;
}

static inline __attribute__((always_inline))
void m_grass_blade_pose(thread const float3& m_base_w, thread const float3x3& m_to_local, thread const float4& m_custom, thread const float4& m_band, thread const float& m_time, thread const bool& m_wind_given, thread const float4& m_wind_lift, thread float4& m_r_pose0, thread float4& m_r_pose1, thread float4& m_r_pose2, thread float& m_graze, thread float& m_crop, thread float& m_hay, thread float3& m_cut, thread float& m_fairy_dead, thread float3& m_fairy, thread float3& m_melt, thread float2& m_wash, thread float2& m_snow_pk, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_graze_map, texture2d<float> m_terrain_frost_map, texture2d<float> m_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_mow_state, texture2d<float> m_ground_data_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_wear_map, texture2d<float> m_ground_deform_map, texture2d<float> m_ground_deform_near_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_fire_wind_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_trample_map, texture2d<float> m_lodge_map, texture2d<float> m_flood_map)
{
    float m_h = m_custom.x * material.m_season_height;
    float m_w = m_custom.y;
    float m_rest_lean = m_custom.z - (floor(m_custom.z / 4.0) * 4.0);
    float m_rnd = fract(m_custom.w);
    float3 param = m_base_w;
    float3x3 param_1 = m_to_local;
    float param_2 = m_rnd;
    float param_3 = m_h;
    float param_4 = m_w;
    float param_5;
    float param_6;
    float param_7;
    float3 param_8;
    float3 param_9;
    float param_10;
    float2 param_11;
    float3 param_12;
    float param_13;
    m_grass_blade_stand(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, material, global_shader_uniforms, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_graze_map, m_terrain_frost_map, m_mow_map, SAMPLER_NEAREST_CLAMP, m_mow_state, m_ground_data_map);
    m_h = param_3;
    m_w = param_4;
    m_graze = param_5;
    m_crop = param_6;
    m_hay = param_7;
    m_cut = param_8;
    float3 m_hay_shift = param_9;
    float m_hay_lift = param_10;
    float2 m_hay_lay = param_11;
    m_fairy = param_12;
    m_fairy_dead = param_13;
    bool m_ring_blade = m_w < 0.0;
    float param_14 = m_custom.y;
    float param_15 = m_custom.w;
    float2 param_16 = m_base_w.xz;
    float4 param_17 = m_band;
    float4 param_18 = material.m_ring_band;
    float2 m_band_s = m_grass_band_scale(param_14, param_15, param_16, param_17, param_18);
    m_w = abs(m_w) * m_band_s.x;
    float3 param_19 = m_base_w;
    m_snow_pk = m_snow_pack_at(param_19, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_world_map, m_snow_map);
    bool _5505;
    if (!true)
    {
        _5505 = m_snow_pk.x > 0.00999999977648258209228515625;
    }
    else
    {
        _5505 = true;
    }
    bool m_shape = _5505;
    float2 m_off = float2(0.0, m_rest_lean);
    if (m_shape && true)
    {
        float m_omega0 = 6.283199787139892578125 * fast::clamp(2.5 * sqrt(0.680000007152557373046875 / fast::max(m_h, 0.0500000007450580596923828125)), 1.0, 4.0);
        float3 _5524;
        if (m_wind_given)
        {
            _5524 = m_wind_lift.xyz;
        }
        else
        {
            float3 param_20 = m_base_w;
            float param_21 = fast::max(m_h, 0.0500000007450580596923828125);
            float param_22 = m_time;
            float param_23 = m_omega0;
            float param_24 = m_rnd;
            _5524 = m_to_local * m_grass_wind(param_20, param_21, param_22, param_23, param_24, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, SAMPLER_LINEAR_REPEAT, m_fire_wind_map, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts);
        }
        float3 m_wind_l = _5524;
        float2 m_wl = m_wind_l.xz;
        float m_ws = length(m_wl);
        float m_bend = ((0.000869999988935887813568115234375 * (material.m_wind_response / 0.119999997317790985107421875)) * m_ws) * m_ws;
        float2 _5563;
        if (m_ws > 9.9999997473787516355514526367188e-05)
        {
            _5563 = m_wl / float2(m_ws);
        }
        else
        {
            _5563 = float2(0.0);
        }
        m_off += (_5563 * fast::min(m_bend, 1.2999999523162841796875));
        if (material.m_trample_rect.z > 0.0)
        {
            float2 m_tuv = (m_base_w.xz - material.m_trample_rect.xy) / material.m_trample_rect.zw;
            bool _5596 = all(m_tuv > float2(0.0));
            bool _5602;
            if (_5596)
            {
                _5602 = all(m_tuv < float2(1.0));
            }
            else
            {
                _5602 = _5596;
            }
            if (_5602)
            {
                float2 m_b = m_trample_map.sample(SAMPLER_LINEAR_CLAMP, m_tuv, level(0.0)).xy;
                float m_bl = length(m_b);
                if (m_bl > 0.001000000047497451305389404296875)
                {
                    float2 m_bd = (m_to_local * float3(m_b.x, 0.0, m_b.y)).xz;
                    m_off = mix(m_off, fast::normalize(m_bd) * 1.39999997615814208984375, float2(smoothstep(0.0, 1.0, fast::min(m_bl, 1.0))));
                }
            }
        }
    }
    float2 param_25 = m_snow_pk;
    float param_26 = 1.0;
    float m_snow_p = m_snow_press(param_25, param_26);
    if (m_snow_p > 0.0)
    {
        float m_sa = fract(m_rnd * 61.700000762939453125) * 6.283199787139892578125;
        m_off = mix(m_off, float2(cos(m_sa), sin(m_sa)) * 1.4500000476837158203125, float2(m_snow_p));
        m_h *= (1.0 - (smoothstep(0.0599999986588954925537109375, 0.119999997317790985107421875, m_snow_pk.x) * smoothstep(0.699999988079071044921875, 1.0, m_snow_p)));
    }
    m_melt = float3(0.0);
    if (material.m_snowmelt > 0.0)
    {
        float m_fi = fast::clamp((m_base_w.y - material.m_melt_band0.x) / material.m_melt_band0.y, 0.0, 14.99899959564208984375);
        int m_bi = int(m_fi);
        float2 m_lb = mix(material.m_melt_bands[m_bi].xy, material.m_melt_bands[m_bi + 1].xy, float2(fract(m_fi)));
        float2 param_27 = (m_base_w.xz * 0.0900000035762786865234375) + float2(41.0);
        float2 param_28 = (m_base_w.xz * 0.60000002384185791015625) + float2(5.0);
        float m_drift = ((m_grass_noise(param_27) - 0.5) * 16.0) + ((m_grass_noise(param_28) - 0.5) * 6.0);
        float m_lie = m_lb.x + m_drift;
        float m_since = m_lb.y - (fast::max(m_drift, 0.0) * 0.5);
        if (((m_lb.y >= 0.0) && (m_since >= 0.0)) && (m_lie > 20.0))
        {
            float m_mat = smoothstep(20.0, 60.0, m_lie) * (1.0 - smoothstep(4.0, 24.0, m_since));
            float2 param_29 = (m_base_w.xz * 0.449999988079071044921875) + float2(13.0);
            float m_swirl = (m_grass_noise(param_29) * 12.5659999847412109375) + ((fract(m_rnd * 37.09999847412109375) - 0.5) * 0.89999997615814208984375);
            m_off = mix(m_off, float2(cos(m_swirl), sin(m_swirl)) * 1.35000002384185791015625, float2(m_mat));
            float2 param_30 = (m_base_w.xz * 2.2000000476837158203125) + float2(9.1000003814697265625);
            float2 param_31 = (m_base_w.xz * 0.1500000059604644775390625) + float2(77.0);
            float m_spot = smoothstep(0.60000002384185791015625, 0.680000007152557373046875, m_grass_noise(param_30)) * smoothstep(0.300000011920928955078125, 0.5, m_grass_noise(param_31));
            float m_mould = (m_spot * smoothstep(45.0, 75.0, m_lie)) * (1.0 - smoothstep(12.0, 40.0, m_since));
            m_melt = float3(m_mat, m_mould, m_since);
        }
    }
    float2 param_32 = m_base_w.xz;
    float3 m_go = m_grass_ground_opened(param_32, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wet_map, m_ground_wear_map, m_ground_deform_map, m_ground_deform_near_map);
    if ((m_go.x + m_go.y) > 0.0)
    {
        float m_ga = fract(m_rnd * 41.299999237060546875) * 6.283199787139892578125;
        m_off = mix(m_off, float2(cos(m_ga), sin(m_ga)) * 1.4500000476837158203125, float2(m_go.x));
        m_h *= (1.0 - (m_go.y * step(fract(m_rnd * 23.8999996185302734375), (0.9700000286102294921875 * m_go.y) + 0.0199999995529651641845703125)));
    }
    if (m_rnd > (1.0 - (material.m_dormant * 0.85000002384185791015625)))
    {
        float m_la = fract(m_rnd * 53.700000762939453125) * 6.283199787139892578125;
        m_off = (m_off * 0.4000000059604644775390625) + (float2(cos(m_la), sin(m_la)) * (0.89999997615814208984375 + (0.4000000059604644775390625 * fract(m_rnd * 17.299999237060546875))));
        m_h *= 0.800000011920928955078125;
    }
    if (material.m_lodge_rect.z > 0.0)
    {
        float2 m_luv = (m_base_w.xz - material.m_lodge_rect.xy) / material.m_lodge_rect.zw;
        bool _5915 = all(m_luv > float2(0.0));
        bool _5921;
        if (_5915)
        {
            _5921 = all(m_luv < float2(1.0));
        }
        else
        {
            _5921 = _5915;
        }
        if (_5921)
        {
            float3 m_lg = m_lodge_map.sample(SAMPLER_LINEAR_CLAMP, m_luv, level(0.0)).xyz;
            float m_la_1 = m_lg.z * (1.0 - m_graze);
            float m_lr = fract(m_rnd * 61.700000762939453125);
            bool _5943 = m_la_1 > 0.0040000001899898052215576171875;
            bool _5950;
            if (_5943)
            {
                _5950 = m_lr < (m_la_1 * 1.60000002384185791015625);
            }
            else
            {
                _5950 = _5943;
            }
            if (_5950)
            {
                float2 m_ld = (m_lg.xy * 2.0) - float2(1.0);
                float m_lj = (fract(m_rnd * 13.8999996185302734375) - 0.5) * 0.60000002384185791015625;
                m_ld = float2x2(float2(float2(cos(m_lj), sin(m_lj))), float2(float2(-sin(m_lj), cos(m_lj)))) * m_ld;
                float2 m_ldl = (m_to_local * float3(m_ld.x, 0.0, m_ld.y)).xz;
                float2 _5999;
                if (length(m_ldl) > 9.9999997473787516355514526367188e-05)
                {
                    _5999 = fast::normalize(m_ldl);
                }
                else
                {
                    _5999 = float2(0.0, 1.0);
                }
                m_ldl = _5999;
                float m_down = (m_lr < (m_la_1 * 1.0499999523162841796875)) ? 1.0 : 0.449999988079071044921875;
                m_off = mix(m_off, (m_ldl * (1.14999997615814208984375 + (0.300000011920928955078125 * fract(m_rnd * 7.30000019073486328125)))) * m_down, float2(mix(0.699999988079071044921875, 0.949999988079071044921875, m_down)));
                m_h *= mix(1.0, 0.930000007152557373046875, m_down);
            }
        }
    }
    float m_bed_face_up = 0.0;
    bool _6038 = material.m_deer_beds > 0.0;
    bool _6043;
    if (_6038)
    {
        _6043 = m_hay < 0.0;
    }
    else
    {
        _6043 = _6038;
    }
    if (_6043 && (m_h > 0.119999997317790985107421875))
    {
        float2 param_33 = m_base_w.xz;
        float param_34 = material.m_deer_bed_day;
        float3 m_bed = m_deer_bed(param_33, param_34);
        if (m_bed.x > 0.0)
        {
            float m_bj = (fract(m_rnd * 23.8999996185302734375) - 0.5) * 0.5;
            float2 m_bd_1 = float2x2(float2(float2(cos(m_bj), sin(m_bj))), float2(float2(-sin(m_bj), cos(m_bj)))) * m_bed.yz;
            float2 m_bdl = (m_to_local * float3(m_bd_1.x, 0.0, m_bd_1.y)).xz;
            float2 _6103;
            if (length(m_bdl) > 9.9999997473787516355514526367188e-05)
            {
                _6103 = fast::normalize(m_bdl);
            }
            else
            {
                _6103 = float2(0.0, 1.0);
            }
            m_bdl = _6103;
            float _6115;
            if (fract(m_rnd * 41.299999237060546875) < 0.800000011920928955078125)
            {
                _6115 = m_bed.x;
            }
            else
            {
                _6115 = 0.5 * m_bed.x;
            }
            float m_flat_k = _6115;
            m_off = mix(m_off, m_bdl * (1.2000000476837158203125 + (0.25 * fract(m_rnd * 3.7000000476837158203125))), float2(m_flat_k));
            m_h *= mix(1.0, 0.85000002384185791015625, m_bed.x);
            m_w *= mix(1.0, 2.7999999523162841796875, m_flat_k);
            m_bed_face_up = step(0.5, m_flat_k);
        }
    }
    m_wash = float2(0.0);
    if (material.m_flood_rect.z > 0.0)
    {
        float2 m_fuv = (m_base_w.xz - material.m_flood_rect.xy) / material.m_flood_rect.zw;
        bool _6167 = all(m_fuv > float2(0.0));
        bool _6173;
        if (_6167)
        {
            _6173 = all(m_fuv < float2(1.0));
        }
        else
        {
            _6173 = _6167;
        }
        if (_6173)
        {
            float4 m_fl = m_flood_map.sample(SAMPLER_LINEAR_CLAMP, m_fuv, level(0.0));
            float2 param_35 = (m_base_w.xz * 1.7000000476837158203125) + float2(3.0);
            float m_line = m_fl.x + ((m_grass_noise(param_35) - 0.5) * 0.0599999986588954925537109375);
            bool _6199 = m_fl.w > 0.5;
            bool _6205;
            if (_6199)
            {
                _6205 = m_fl.y >= 0.0;
            }
            else
            {
                _6205 = _6199;
            }
            float _6206;
            if (_6205)
            {
                _6206 = 1.0 - smoothstep(m_line - 0.039999999105930328369140625, m_line, m_base_w.y);
            }
            else
            {
                _6206 = 0.0;
            }
            float m_under = _6206;
            if (m_under > 0.0)
            {
                float m_comb = m_under * (1.0 - smoothstep(7.0, 35.0, m_fl.y));
                float2 _6235;
                if (m_fl.z < 50.0)
                {
                    _6235 = float2(cos(m_fl.z), sin(m_fl.z));
                }
                else
                {
                    _6235 = float2(cos(m_rnd * 6.283199787139892578125), sin(m_rnd * 6.283199787139892578125));
                }
                float2 m_fd = _6235;
                float m_fj = (fract(m_rnd * 19.700000762939453125) - 0.5) * 0.5;
                m_fd = float2x2(float2(float2(cos(m_fj), sin(m_fj))), float2(float2(-sin(m_fj), cos(m_fj)))) * m_fd;
                float2 m_fdl = (m_to_local * float3(m_fd.x, 0.0, m_fd.y)).xz;
                float2 _6293;
                if (length(m_fdl) > 9.9999997473787516355514526367188e-05)
                {
                    _6293 = fast::normalize(m_fdl);
                }
                else
                {
                    _6293 = float2(0.0, 1.0);
                }
                m_fdl = _6293;
                m_off = mix(m_off, m_fdl * (1.2999999523162841796875 + (0.20000000298023223876953125 * fract(m_rnd * 5.30000019073486328125))), float2(m_comb * 0.949999988079071044921875));
                float m_strand = smoothstep(m_line - 0.119999997317790985107421875, m_line - 0.070000000298023223876953125, m_base_w.y);
                m_h *= mix(1.0, mix(0.89999997615814208984375, 0.4000000059604644775390625, m_strand), m_comb);
                m_wash = float2(m_comb, m_under * (1.0 - smoothstep(20.0, 120.0, m_fl.y)));
            }
        }
    }
    float2 param_36 = m_base_w.xz;
    float4 m_fire_s = m_fire_state_at(param_36, material, global_shader_uniforms, m_fire_state_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    if (m_fire_s.x > 0.0)
    {
        float m_gone = smoothstep(0.0, 0.85000002384185791015625, m_fire_s.x);
        float m_stub = fast::clamp((0.02999999932944774627685546875 + (0.02999999932944774627685546875 * fract(m_rnd * 29.299999237060546875))) / fast::max(m_h, 0.00999999977648258209228515625), 0.0, 1.0);
        m_h *= mix(1.0, m_stub, m_gone);
        m_w *= mix(1.0, 0.60000002384185791015625, m_gone);
        m_off *= (1.0 - (0.800000011920928955078125 * m_gone));
    }
    if (m_hay >= 0.0)
    {
        m_off = m_hay_lay * (1.41999995708465576171875 + (0.0599999986588954925537109375 * fract(m_rnd * 9.69999980926513671875)));
    }
    float m_scale = m_band_s.y;
    m_r_pose0 = float4(m_off, m_h, m_w);
    m_r_pose1 = float4(m_crop, m_scale, m_bed_face_up + (m_ring_blade ? 2.0 : 0.0), m_go.z);
    float _6410;
    if (m_wind_given)
    {
        _6410 = m_wind_lift.w;
    }
    else
    {
        float3 param_37 = m_base_w;
        _6410 = m_grass_terracette_lift(param_37, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_data_map, m_terrain_geology_map);
    }
    m_r_pose2 = float4(m_hay_shift.x, m_hay_shift.z, m_hay_lift, _6410);
}

static inline __attribute__((always_inline))
float3 m_grass_drift_tint(thread const float& m_d, thread const float& m_blade, thread const float& m_value, thread const float& m_variation)
{
    float m_hue = (m_d * 0.550000011920928955078125) + ((m_blade - 0.5) * 0.60000002384185791015625);
    float3 m_warm = float3(1.13999998569488525390625, 1.059999942779541015625, 0.699999988079071044921875);
    float3 m_cool = float3(0.86000001430511474609375, 0.9700000286102294921875, 1.019999980926513671875);
    float3 _6873;
    if (m_hue > 0.0)
    {
        _6873 = mix(float3(1.0), m_warm, float3(fast::min(m_hue, 1.0)));
    }
    else
    {
        _6873 = mix(float3(1.0), m_cool, float3(fast::min(-m_hue, 1.0)));
    }
    float3 m_tint = _6873;
    m_tint *= (0.800000011920928955078125 + (0.4000000059604644775390625 * m_value));
    return mix(float3(1.0), m_tint, float3(m_variation));
}

static inline __attribute__((always_inline))
float m_grass_soft(thread const float& m_p_d)
{
    return smoothstep(6.0, 35.0, m_p_d);
}

static inline __attribute__((always_inline))
void m_grass_keep(thread const float4& m_pose0, thread const float4& m_pose1, thread const float4& m_pose2, thread const float& m_graze, thread const float& m_crop, thread const float& m_hay, thread const float3& m_cut, thread const float& m_fairy_dead, thread const float3& m_melt, thread const float2& m_wash, thread const float2& m_snow_pk, thread const float& m_salt, thread const float& m_flush, thread const float3& m_tint, thread const float3& m_ground_n, thread uint4& m_r_0, thread uint4& m_r_1, thread uint4& m_r_2)
{
    float _6909;
    if (m_hay >= 0.0)
    {
        _6909 = m_pose2.z;
    }
    else
    {
        _6909 = 0.0;
    }
    float m_lift = (m_pose2.w - m_pose1.w) + _6909;
    float2 m_oct = m_ground_n.xz / float2((abs(m_ground_n.x) + m_ground_n.y) + abs(m_ground_n.z));
    m_r_0 = uint4(as_type<uint>(half2(m_pose0.xy)), as_type<uint>(half2(m_pose0.zw)), as_type<uint>(half2(float2(m_pose1.y, m_lift))), as_type<uint>(half2(m_pose2.xy)));
    m_r_1 = uint4(as_type<uint>(half2(m_tint.xy)), as_type<uint>(half2(float2(m_tint.z, m_hay))), as_type<uint>(half2(m_snow_pk)), (as_type<uint>(half2(float2(m_melt.z, 0.0))) | (uint((fast::clamp(m_salt, 0.0, 1.0) * 255.0) + 0.5) << 16u)) | (uint(m_pose1.z + 0.5) << 24u));
    m_r_2 = uint4(pack_float_to_unorm4x8(float4(m_graze, m_crop, m_fairy_dead, m_flush)), pack_float_to_unorm4x8(float4(m_wash, m_melt.xy)), pack_float_to_unorm2x16(float2(m_cut.y, 0.0)) | pack_float_to_unorm4x8(float4(0.0, 0.0, m_cut.x, m_cut.z)), pack_float_to_snorm2x16(m_oct));
}

static inline __attribute__((always_inline))
float3 m_grass_blade_point(thread const float4& m_pose0, thread const float4& m_pose1, thread const float4& m_pose2, thread const float& m_hay, thread const float& m_t, thread const float& m_side, thread const float& m_rnd, thread const float3x3& m_to_local, thread const float3& m_base_w, thread const float3& m_cam_w, thread float3& m_r_tangent, thread float3& m_r_across, thread float& m_r_half, constant MaterialUniforms& material)
{
    float2 m_off = m_pose0.xy;
    float m_h = m_pose0.z;
    float m_w = m_pose0.w;
    float m_crop = m_pose1.x;
    float m_bed_face_up = mod(m_pose1.z, 2.0);
    bool m_ring_blade = m_pose1.z >= 2.0;
    float3 m_hay_shift = float3(m_pose2.x, 0.0, m_pose2.y);
    float m_hay_lift = m_pose2.z;
    float m_ang = fast::min(length(m_off), 1.4500000476837158203125);
    float2 _842;
    if (length(m_off) > 9.9999997473787516355514526367188e-05)
    {
        _842 = fast::normalize(m_off);
    }
    else
    {
        _842 = float2(0.0, 1.0);
    }
    float2 m_dir = _842;
    float3 m_tip = float3(m_dir.x * sin(m_ang), cos(m_ang), m_dir.y * sin(m_ang)) * m_h;
    float3 m_mid = float3(0.0, (m_h * 0.62000000476837158203125) * cos(m_ang * 0.3499999940395355224609375), 0.0) + (((float3(m_dir.x, 0.0, m_dir.y) * m_h) * 0.180000007152557373046875) * sin(m_ang));
    float3 m_p = (m_mid * ((2.0 * m_t) * (1.0 - m_t))) + (m_tip * (m_t * m_t));
    float3 m_tangent = fast::normalize(((m_mid * (2.0 * (1.0 - m_t))) + ((m_tip - m_mid) * (2.0 * m_t))) + float3(0.0, 9.9999997473787516355514526367188e-05, 0.0));
    if ((material.m_blade_arch > 0.0) && (m_hay < 0.0))
    {
        float m_arch = ((material.m_blade_arch * (0.5 + fract(m_rnd * 23.700000762939453125))) * smoothstep(0.1500000059604644775390625, 0.800000011920928955078125, m_h)) * 1.60000002384185791015625;
        float m_b0 = m_ang * 0.300000011920928955078125;
        float m_b1 = fast::min(m_ang + m_arch, 2.5);
        float m_db = m_b1 - m_b0;
        float m_bt = m_b0 + (m_db * m_t);
        float2 _974;
        if (abs(m_db) > 0.001000000047497451305389404296875)
        {
            _974 = float2(cos(m_b0) - cos(m_bt), sin(m_bt) - sin(m_b0)) / float2(m_db);
        }
        else
        {
            _974 = float2(sin(m_b0), cos(m_b0)) * m_t;
        }
        float2 m_arc = _974;
        m_p = ((float3(m_dir.x, 0.0, m_dir.y) * m_arc.x) + float3(0.0, m_arc.y, 0.0)) * m_h;
        m_tangent = float3(m_dir.x * sin(m_bt), cos(m_bt), m_dir.y * sin(m_bt));
    }
    float3 _1030;
    if (m_bed_face_up > 0.5)
    {
        _1030 = float3(m_dir.y, 0.0, -m_dir.x);
    }
    else
    {
        _1030 = float3(1.0, 0.0, 0.0);
    }
    float3 m_across = _1030;
    if ((material.m_blade_arch > 0.0) && (m_hay < 0.0))
    {
        m_across = float3(m_dir.y, 0.0, -m_dir.x);
    }
    float m_tl = m_t * m_crop;
    float m_taper = 1.0 - ((0.89999997615814208984375 * m_tl) * m_tl);
    m_p += (((m_across * m_side) * m_w) * m_taper);
    float3 m_half_w = (m_across * m_w) * m_taper;
    float3 m_cam_l = m_to_local * (m_cam_w - m_base_w);
    float2 _1092;
    if (false)
    {
        _1092 = float2(0.0);
    }
    else
    {
        _1092 = m_p.xz;
    }
    float2 m_to_cam = m_cam_l.xz - _1092;
    float m_cam_d = length(m_to_cam);
    if (m_cam_d > 0.001000000047497451305389404296875)
    {
        m_to_cam /= float2(m_cam_d);
        float m_edge = 1.0 - abs(m_to_cam.y);
        float2 m_widen = ((((float2(-m_to_cam.y, m_to_cam.x) * sign(m_to_cam.x + 9.9999999747524270787835121154785e-07)) * m_w) * m_taper) * m_edge) * material.m_view_facing;
        float3 _1142 = m_p;
        float2 _1144 = _1142.xz + (m_widen * m_side);
        m_p.x = _1144.x;
        m_p.z = _1144.y;
        float3 _1150 = m_half_w;
        float2 _1152 = _1150.xz + m_widen;
        m_half_w.x = _1152.x;
        m_half_w.z = _1152.y;
    }
    m_p *= m_pose1.y;
    m_p -= (m_to_local * float3(0.0, m_pose1.w, 0.0));
    if (m_hay >= 0.0)
    {
        m_p += (m_to_local * (m_hay_shift + float3(0.0, m_hay_lift, 0.0)));
    }
    m_p += (m_to_local * float3(0.0, m_pose2.w, 0.0));
    m_r_tangent = m_tangent;
    m_r_across = m_across;
    m_r_half = length(m_half_w) * abs(m_pose1.y);
    return m_p;
}

static inline __attribute__((always_inline))
int m_grass_rest_variant(thread const float& m_p_lean, thread const float& m_p_arch_share, thread const float& m_p_bite, thread const bool& m_p_arched)
{
    int m_lean_bin = int(fast::clamp(floor(((fast::min(m_p_lean, 1.4500000476837158203125) / 1.4500000476837158203125) * 15.0) + 0.5), 0.0, 15.0));
    int m_arch_bin = 0;
    if (m_p_arched && (m_p_arch_share >= 0.0))
    {
        m_arch_bin = 1 + int(fast::clamp(floor(((m_p_arch_share / 1.5) * 8.0) + 0.5), 0.0, 8.0));
    }
    int m_bite_bin = int(fast::clamp(floor(((1.0 - (m_p_bite * m_p_bite)) * 3.0) + 0.5), 0.0, 3.0));
    return (((m_lean_bin * (m_p_arched ? 10 : 1)) + m_arch_bin) * 4) + m_bite_bin;
}

static inline __attribute__((always_inline))
float m_grass_pack_salt_half(thread const float& m_salt, thread const float& m_half_w)
{
    return (round(fast::clamp(m_salt, 0.0, 1.0) * 255.0) + 0.0500000007450580596923828125) + (0.89999997615814208984375 * fast::clamp(m_half_w / 0.100000001490116119384765625, 0.0, 1.0));
}

static inline __attribute__((always_inline))
float m_grass_snow_cover(thread const float2& m_p_pack, thread const float& m_p_height)
{
    if (m_p_pack.x <= 0.00200000009499490261077880859375)
    {
        return 0.0;
    }
    float m_z0 = fast::max(0.100000001490116119384765625 * m_p_height, 0.0040000001899898052215576171875);
    return precise::tanh(m_p_pack.x / ((2.5 * m_z0) * fast::max(m_p_pack.y / 100.0, 0.5)));
}

static inline __attribute__((always_inline))
float m_grass_snow_coat(thread const float2& m_p_pack, thread const float& m_p_rnd, thread const float& m_p_t, thread const float& m_p_height)
{
    float2 param = m_p_pack;
    float param_1 = m_p_height;
    float m_f = m_grass_snow_cover(param, param_1);
    float _7346;
    if (m_f > 0.0)
    {
        _7346 = step(fract((m_p_rnd * 29.3700008392333984375) + 0.709999978542327880859375), m_f) * (1.0 - smoothstep(0.699999988079071044921875, 0.9700000286102294921875, m_p_t));
    }
    else
    {
        _7346 = 0.0;
    }
    return _7346;
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread float3& tangent_highp, thread float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const uint& scene_flags, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread const float4& screen_position_output, thread float& global_shadow_texel, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device InstanceDataBuffer& __restrict instances, constant DrawCall& draw_call, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, const device InstanceStates& __restrict instance_states, constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_graze_map, texture2d<float> m_terrain_frost_map, texture2d<float> m_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_mow_state, texture2d<float> m_ground_data_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_wear_map, texture2d<float> m_ground_deform_map, texture2d<float> m_ground_deform_near_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_fire_wind_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_trample_map, texture2d<float> m_lodge_map, texture2d<float> m_flood_map, texture2d<float> m_weather_state_map, texture2d<float> m_weather_frost_map, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_spray_map, const device Transforms& __restrict transforms, const device AssemblyParts& __restrict assembly_parts, thread float2& uv_interp, thread float2& uv_attrib, thread float& m_v_t, thread float& m_v_trod, thread float& m_v_light, thread float& m_v_graze, thread float& m_v_hay, thread float3& m_v_cut, thread float& m_v_fairy_dead, thread float3& m_v_melt, thread float2& m_v_wash, thread float3& previous_vertex_unused, thread float& m_v_dry, thread float& m_v_wet, thread float& m_v_frost, thread float& m_v_salt, thread float& m_v_snow, thread float3& m_v_tint, thread float& m_v_flush, thread float& m_v_soft, thread float3& vertex_interp, thread float3& normal_interp, thread float3& tangent_interp, thread float3& binormal_interp, thread float4& gl_Position, thread float2& uv2_attrib)
{
    float4 instance_custom = float4(0.0);
    float4x4 inv_view_matrix = transpose(float4x4(float4(in_inv_view_matrix[0]), float4(in_inv_view_matrix[1]), float4(in_inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 model_matrix = transpose(float4x4(float4(in_model_matrix[0]), float4(in_model_matrix[1]), float4(in_model_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3x3 model_normal_matrix;
    if ((instances.data[instance_index].flags & 16u) != 0u)
    {
        model_normal_matrix = transpose(spvInverse3x3(float3x3(model_matrix[0].xyz, model_matrix[1].xyz, model_matrix[2].xyz)));
    }
    else
    {
        model_normal_matrix = float3x3(model_matrix[0].xyz, model_matrix[1].xyz, model_matrix[2].xyz);
    }
    float4x4 read_model_matrix = model_matrix;
    float4x4 assembly_matrix = model_matrix;
    float4x4 assembly_part_matrix = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    float4 assembly_custom = float4(0.0);
    if (sc_multimesh())
    {
        uint stride = multimesh_stride();
        uint offset = stride * (uint(vertex_instance_index) + multimesh_offset);
        float4x4 matrix;
        if (sc_multimesh_format_2d())
        {
            matrix = float4x4(float4(transforms.data[offset + 0u]), float4(transforms.data[offset + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
            offset += 2u;
        }
        else
        {
            matrix = float4x4(float4(transforms.data[offset + 0u]), float4(transforms.data[offset + 1u]), float4(transforms.data[offset + 2u]), float4(0.0, 0.0, 0.0, 1.0));
            offset += 3u;
        }
        if (sc_multimesh_has_color())
        {
            offset++;
        }
        if (sc_multimesh_has_custom_data())
        {
            instance_custom = transforms.data[offset];
        }
        bool _7926 = sc_assembly();
        bool _7933;
        if (_7926)
        {
            _7933 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _7933 = _7926;
        }
        if (_7933)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _7945;
        if (sc_assembly())
        {
            _7945 = draw_call.assembly & 16777215u;
        }
        else
        {
            _7945 = 0u;
        }
        if (_7945 != 0u)
        {
            uint o = vertex_assembly_part * ((draw_call.assembly >> 24u) & 7u);
            float4 k = float4(float3(vertex_assembly_scale), 1.0);
            float4x4 part_rows = float4x4(float4(assembly_parts.data[o + 0u] * k), float4(assembly_parts.data[o + 1u] * k), float4(assembly_parts.data[o + 2u] * k), float4(0.0, 0.0, 0.0, 1.0));
            assembly_part_matrix = transpose(part_rows);
            matrix = part_rows * matrix;
            o += 3u;
            if ((draw_call.assembly & 134217728u) != 0u)
            {
                o++;
            }
            float4 _8035;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _8035 = assembly_parts.data[o];
            }
            else
            {
                _8035 = float4(0.0);
            }
            instance_custom = _8035;
        }
        matrix = transpose(matrix);
        read_model_matrix = model_matrix * matrix;
        model_matrix = read_model_matrix;
        model_normal_matrix = model_normal_matrix * float3x3(matrix[0].xyz, matrix[1].xyz, matrix[2].xyz);
    }
    uv_interp = uv_attrib;
    float4 uv_scale = instances.data[instance_index].uv_scale;
    if (any(uv_scale != float4(0.0)))
    {
        uv_interp = (uv_interp - float2(0.5)) * uv_scale.xy;
    }
    float3 eye_offset = float3(0.0);
    int rt_rest_variant = -1;
    float4x4 rt_rest_transform = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    uint4 rt_keep_0 = uint4(0u);
    uint4 rt_keep_1 = uint4(0u);
    uint4 rt_keep_2 = uint4(0u);
    float roughness_highp = 1.0;
    float4x4 read_view_matrix = transpose(float4x4(float4(in_view_matrix[0]), float4(in_view_matrix[1]), float4(in_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 modelview = read_view_matrix * model_matrix;
    float3x3 modelview_normal = float3x3(read_view_matrix[0].xyz, read_view_matrix[1].xyz, read_view_matrix[2].xyz) * model_normal_matrix;
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    bool _8141;
    if (false)
    {
        _8141 = instance_custom.x < 0.0;
    }
    else
    {
        _8141 = false;
    }
    if (_8141)
    {
        bool _8147 = instance_custom.w < 0.0;
        bool _8154;
        if (!_8147)
        {
            _8154 = material.m_blade_arch <= 0.0;
        }
        else
        {
            _8154 = _8147;
        }
        float _8155;
        if (_8154)
        {
            _8155 = -1.0;
        }
        else
        {
            _8155 = (material.m_blade_arch * instance_custom.w) * 1.60000002384185791015625;
        }
        float m_arch_c = _8155;
        m_v_t = vertex0.y;
        float param = vertex0.y;
        float param_1 = vertex0.x;
        float param_2 = instance_custom.z;
        float param_3 = m_arch_c;
        float param_4 = instance_custom.y;
        float3 param_5;
        float3 param_6;
        float3 _8188 = m_grass_rest_blade(param, param_1, param_2, param_3, param_4, param_5, param_6);
        float3 m_n_c = param_5;
        float3 m_tangent_c = param_6;
        vertex0 = _8188;
        normal_highp = m_n_c;
        float3 m_fib_c = float3(1.0, 0.0, 0.0) - (normal_highp * normal_highp.x);
        float3 _8203;
        if (dot(m_fib_c, m_fib_c) > 9.9999999392252902907785028219223e-09)
        {
            _8203 = fast::normalize(m_fib_c);
        }
        else
        {
            _8203 = fast::normalize(cross(normal_highp, m_tangent_c));
        }
        tangent_highp = _8203;
        binormal_highp = fast::normalize(cross(normal_highp, tangent_highp));
        rt_rest_variant = -1;
    }
    else
    {
        float m_light_q = floor(instance_custom.z / 4.0);
        float m_rest_lean = instance_custom.z - (m_light_q * 4.0);
        m_v_trod = smoothstep(1.10000002384185791015625, 2.2000000476837158203125, m_rest_lean);
        m_v_light = (m_light_q / 100.0) * 1.5;
        float m_rnd = fract(instance_custom.w);
        float _8242;
        if (false)
        {
            _8242 = uv_interp.y;
        }
        else
        {
            _8242 = vertex0.y;
        }
        float m_t = _8242;
        float _8252;
        if (false)
        {
            _8252 = uv_interp.x - 0.5;
        }
        else
        {
            _8252 = vertex0.x;
        }
        float m_side = _8252;
        float3 m_base_w = (read_model_matrix * float4(0.0, 0.0, 0.0, 1.0)).xyz;
        float3x3 m_to_local = spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz));
        bool m_st = (instance_state_valid() && (material.m_blade_state != 0u)) && true;
        float4 m_pose0;
        float4 m_pose1;
        float4 m_pose2;
        float m_graze;
        float m_crop_f;
        float m_hay;
        float3 m_cut;
        float m_fairy_dead;
        float3 m_melt;
        float2 m_wash;
        float2 m_snow_pk;
        float m_salt;
        float m_flush;
        float3 m_tint;
        float3 m_ground_n;
        float m_wet;
        float m_frost;
        float3 m_fairy;
        if (false)
        {
            uint4 param_7 = rt_keep_0;
            uint4 param_8 = rt_keep_1;
            uint4 param_9 = rt_keep_2;
            float4 param_10;
            float4 param_11;
            float4 param_12;
            float param_13;
            float param_14;
            float param_15;
            float3 param_16;
            float param_17;
            float3 param_18;
            float2 param_19;
            float2 param_20;
            float param_21;
            float param_22;
            float3 param_23;
            float3 param_24;
            m_grass_kept(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24);
            m_pose0 = param_10;
            m_pose1 = param_11;
            m_pose2 = param_12;
            m_graze = param_13;
            m_crop_f = param_14;
            m_hay = param_15;
            m_cut = param_16;
            m_fairy_dead = param_17;
            m_melt = param_18;
            m_wash = param_19;
            m_snow_pk = param_20;
            m_salt = param_21;
            m_flush = param_22;
            m_tint = param_23;
            m_ground_n = param_24;
            float3 param_25 = m_base_w;
            float param_26;
            float param_27;
            m_grass_blade_weather(param_25, param_26, param_27, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_state_map, m_weather_frost_map, m_weather_contact_map);
            m_wet = param_26;
            m_frost = param_27;
            m_fairy = float3(0.0);
        }
        else
        {
            bool m_ground = material.m_fade_band.w > 0.0;
            float4 m_band = material.m_fade_band;
            if (false)
            {
                float3 m_band_cam = scene_data_block.data.main_cam_inv_view_matrix[3].xyz;
                float2 _8373;
                if (distance(m_band_cam.xz, material.m_fade_band.xy) < (0.0599999986588954925537109375 * distance(m_band_cam, m_base_w)))
                {
                    _8373 = m_band_cam.xz;
                }
                else
                {
                    _8373 = material.m_fade_band.xy;
                }
                m_band.x = _8373.x;
                m_band.y = _8373.y;
            }
            float m_drift;
            if (m_st)
            {
                uint param_28 = 0u;
                m_pose0 = instance_state_read(param_28, vertex_instance_index, instance_states);
                uint param_29 = 1u;
                m_pose1 = instance_state_read(param_29, vertex_instance_index, instance_states);
                uint param_30 = 2u;
                m_pose2 = instance_state_read(param_30, vertex_instance_index, instance_states);
                uint param_31 = 3u;
                float4 param_32 = m_pose1;
                float4 param_33 = m_pose2;
                float4 param_34 = instance_state_read(param_31, vertex_instance_index, instance_states);
                float param_35;
                float3 param_36;
                float param_37;
                float3 param_38;
                float3 param_39;
                float2 param_40;
                float2 param_41;
                float param_42;
                float3 param_43;
                float param_44;
                float param_45;
                float param_46;
                float param_47;
                m_grass_state_unpack_shade(param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, param_46, param_47);
                m_graze = param_35;
                m_cut = param_36;
                m_fairy_dead = param_37;
                m_fairy = param_38;
                m_melt = param_39;
                m_wash = param_40;
                m_snow_pk = param_41;
                m_drift = param_42;
                m_ground_n = param_43;
                m_salt = param_44;
                m_flush = param_45;
                m_wet = param_46;
                m_frost = param_47;
                float4 param_48 = m_pose1;
                float4 param_49 = m_pose2;
                float param_50;
                m_grass_state_unpack_pose(param_48, param_49, param_50);
                m_pose1 = param_48;
                m_pose2 = param_49;
                m_hay = param_50;
                m_crop_f = m_pose1.x;
            }
            else
            {
                float3 param_51 = m_base_w;
                bool param_52 = m_ground;
                float param_53;
                float3 param_54;
                float param_55;
                float param_56;
                float param_57;
                float param_58;
                m_grass_blade_shade(param_51, param_52, param_53, param_54, param_55, param_56, param_57, param_58, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_ground_data_map, m_weather_state_map, m_weather_frost_map, m_weather_contact_map, m_weather_spray_map);
                m_drift = param_53;
                m_ground_n = param_54;
                m_salt = param_55;
                m_flush = param_56;
                m_wet = param_57;
                m_frost = param_58;
                float3 param_59 = m_base_w;
                float3x3 param_60 = m_to_local;
                float4 param_61 = instance_custom;
                float4 param_62 = m_band;
                float param_63 = scene_data_block.data.time;
                bool param_64 = false;
                float4 param_65 = float4(0.0);
                float4 param_66;
                float4 param_67;
                float4 param_68;
                float param_69;
                float param_70;
                float param_71;
                float3 param_72;
                float param_73;
                float3 param_74;
                float3 param_75;
                float2 param_76;
                float2 param_77;
                m_grass_blade_pose(param_59, param_60, param_61, param_62, param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, param_71, param_72, param_73, param_74, param_75, param_76, param_77, material, global_shader_uniforms, m_fire_state_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_graze_map, m_terrain_frost_map, m_mow_map, SAMPLER_NEAREST_CLAMP, m_mow_state, m_ground_data_map, m_ground_wet_map, m_ground_wear_map, m_ground_deform_map, m_ground_deform_near_map, m_terrain_geology_map, m_fire_wind_map, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts, m_snow_world_map, m_snow_map, m_trample_map, m_lodge_map, m_flood_map);
                m_pose0 = param_66;
                m_pose1 = param_67;
                m_pose2 = param_68;
                m_graze = param_69;
                m_crop_f = param_70;
                m_hay = param_71;
                m_cut = param_72;
                m_fairy_dead = param_73;
                m_fairy = param_74;
                m_melt = param_75;
                m_wash = param_76;
                m_snow_pk = param_77;
            }
            float param_78 = m_drift;
            float param_79 = fract((m_rnd * 7.309999942779541015625) + 0.12999999523162841796875);
            float param_80 = fract((m_rnd * 13.69999980926513671875) + 0.5099999904632568359375);
            float param_81 = material.m_color_variation;
            m_tint = m_grass_drift_tint(param_78, param_79, param_80, param_81);
            if (material.m_fade_band.w > 0.0)
            {
                float param_82 = m_drift;
                float param_83 = 0.5;
                float param_84 = 0.5;
                float param_85 = material.m_color_variation;
                float param_86 = length(m_base_w.xz - material.m_fade_band.xy);
                m_tint = mix(m_tint, m_grass_drift_tint(param_82, param_83, param_84, param_85), float3(0.5 * m_grass_soft(param_86)));
            }
            m_tint *= mix(float3(1.0), float3(1.10000002384185791015625, 1.2200000286102294921875, 0.839999973773956298828125), float3(m_flush));
            m_tint *= mix(float3(1.0), float3(1.059999942779541015625, 1.15999996662139892578125, 0.87999999523162841796875), float3(m_graze));
            m_tint *= mix(float3(1.0), float3(0.60000002384185791015625, 0.86000001430511474609375, 0.5), float3(fast::clamp(m_fairy.x + m_fairy.z, 0.0, 1.0)));
            float4 param_87 = m_pose0;
            float4 param_88 = m_pose1;
            float4 param_89 = m_pose2;
            float param_90 = m_graze;
            float param_91 = m_crop_f;
            float param_92 = m_hay;
            float3 param_93 = m_cut;
            float param_94 = m_fairy_dead;
            float3 param_95 = m_melt;
            float2 param_96 = m_wash;
            float2 param_97 = m_snow_pk;
            float param_98 = m_salt;
            float param_99 = m_flush;
            float3 param_100 = m_tint;
            float3 param_101 = m_ground_n;
            uint4 param_102;
            uint4 param_103;
            uint4 param_104;
            m_grass_keep(param_87, param_88, param_89, param_90, param_91, param_92, param_93, param_94, param_95, param_96, param_97, param_98, param_99, param_100, param_101, param_102, param_103, param_104);
            rt_keep_0 = param_102;
            rt_keep_1 = param_103;
            rt_keep_2 = param_104;
        }
        m_v_graze = m_graze;
        m_v_hay = m_hay;
        m_v_cut = m_cut;
        m_v_fairy_dead = m_fairy_dead;
        m_v_melt = m_melt;
        m_v_wash = m_wash;
        float m_h = m_pose0.z;
        float m_crop = m_pose1.x;
        bool m_ring_blade = m_pose1.z >= 2.0;
        bool _8637;
        if (!true)
        {
            _8637 = m_snow_pk.x > 0.00999999977648258209228515625;
        }
        else
        {
            _8637 = true;
        }
        bool m_shape = _8637;
        float3 m_p = float3(0.0);
        float3 m_across = float3(1.0, 0.0, 0.0);
        float3 m_tangent = float3(0.0, 1.0, 0.0);
        float m_blade_half = 0.0;
        if (m_shape)
        {
            float m_side_w = m_side;
            bool _8648 = global_shadow_texel > 0.0;
            bool _8655;
            if (_8648)
            {
                _8655 = material.m_shadow_thin.x > 0.0;
            }
            else
            {
                _8655 = _8648;
            }
            if (_8655)
            {
                m_side_w = m_side / fast::clamp(material.m_shadow_thin.x / global_shadow_texel, material.m_shadow_thin.y, 1.0);
            }
            float4 param_105 = m_pose0;
            float4 param_106 = m_pose1;
            float4 param_107 = m_pose2;
            float param_108 = m_v_hay;
            float param_109 = m_t;
            float param_110 = m_side_w;
            float param_111 = m_rnd;
            float3x3 param_112 = m_to_local;
            float3 param_113 = m_base_w;
            float3 param_114 = scene_data_block.data.main_cam_inv_view_matrix[3].xyz;
            float3 param_115;
            float3 param_116;
            float param_117;
            float3 _8692 = m_grass_blade_point(param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115, param_116, param_117, material);
            m_tangent = param_115;
            m_across = param_116;
            m_blade_half = param_117;
            m_p = _8692;
            float3 m_n = fast::normalize(cross(m_across, m_tangent));
            if (false)
            {
                bool m_stp = false && (material.m_blade_state != 0u);
                float4 m_q0;
                float4 m_q1;
                float4 m_q2;
                float m_q_hay;
                if (m_stp)
                {
                    m_q0 = float4(0.0);
                    m_q1 = float4(0.0);
                    m_q2 = float4(0.0);
                    float4 param_118 = m_q1;
                    float4 param_119 = m_q2;
                    float param_120;
                    m_grass_state_unpack_pose(param_118, param_119, param_120);
                    m_q1 = param_118;
                    m_q2 = param_119;
                    m_q_hay = param_120;
                }
                else
                {
                    float3 param_121 = m_base_w;
                    float3x3 param_122 = m_to_local;
                    float4 param_123 = instance_custom;
                    float4 param_124 = material.m_fade_band;
                    float param_125 = scene_data_block.prev_data.time;
                    bool param_126 = false;
                    float4 param_127 = float4(0.0);
                    float4 param_128;
                    float4 param_129;
                    float4 param_130;
                    float param_131;
                    float param_132;
                    float param_133;
                    float3 param_134;
                    float param_135;
                    float3 param_136;
                    float3 param_137;
                    float2 param_138;
                    float2 param_139;
                    m_grass_blade_pose(param_121, param_122, param_123, param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, param_138, param_139, material, global_shader_uniforms, m_fire_state_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_graze_map, m_terrain_frost_map, m_mow_map, SAMPLER_NEAREST_CLAMP, m_mow_state, m_ground_data_map, m_ground_wet_map, m_ground_wear_map, m_ground_deform_map, m_ground_deform_near_map, m_terrain_geology_map, m_fire_wind_map, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts, m_snow_world_map, m_snow_map, m_trample_map, m_lodge_map, m_flood_map);
                    m_q0 = param_128;
                    m_q1 = param_129;
                    m_q2 = param_130;
                    float m_q_graze = param_131;
                    float m_q_crop = param_132;
                    m_q_hay = param_133;
                    float3 m_q_cut = param_134;
                    float m_q_fairy_dead = param_135;
                    float3 m_q_fairy = param_136;
                    float3 m_q_melt = param_137;
                    float2 m_q_wash = param_138;
                    float2 m_q_snow = param_139;
                }
                float4 param_140 = m_q0;
                float4 param_141 = m_q1;
                float4 param_142 = m_q2;
                float param_143 = m_v_hay;
                float param_144 = m_t;
                float param_145 = m_side;
                float param_146 = m_rnd;
                float3x3 param_147 = m_to_local;
                float3 param_148 = m_base_w;
                float3 param_149 = scene_data_block.data.main_cam_inv_view_matrix[3].xyz;
                float3 param_150;
                float3 param_151;
                float param_152;
                float3 _8802 = m_grass_blade_point(param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, param_149, param_150, param_151, param_152, material);
                float3 m_q_tangent = param_150;
                float3 m_q_across = param_151;
                float m_q_half = param_152;
                previous_vertex_unused = _8802;
            }
            vertex0 = m_p;
            normal_highp = fast::normalize(m_n + ((m_across * m_side) * 0.89999997615814208984375));
            if (false)
            {
                float m_h_r = m_pose0.z;
                float m_w_r = m_pose0.w;
                float m_ang_r = fast::min(length(m_pose0.xy), 1.4500000476837158203125);
                float2 _8832;
                if (length(m_pose0.xy) > 9.9999997473787516355514526367188e-05)
                {
                    _8832 = fast::normalize(m_pose0.xy);
                }
                else
                {
                    _8832 = float2(0.0, 1.0);
                }
                float2 m_dir_r = _8832;
                bool m_arched_r = material.m_blade_arch > 0.0;
                bool _8850;
                if (m_arched_r)
                {
                    _8850 = m_v_hay < 0.0;
                }
                else
                {
                    _8850 = m_arched_r;
                }
                float _8851;
                if (_8850)
                {
                    _8851 = (0.5 + fract(m_rnd * 23.700000762939453125)) * smoothstep(0.1500000059604644775390625, 0.800000011920928955078125, m_h_r);
                }
                else
                {
                    _8851 = -1.0;
                }
                float m_share_r = _8851;
                float m_sc_r = m_pose1.y;
                bool _8869 = (m_h_r * m_sc_r) > 9.9999997473787516355514526367188e-06;
                bool _8876;
                if (_8869)
                {
                    _8876 = (m_w_r * m_sc_r) > 9.9999999747524270787835121154785e-07;
                }
                else
                {
                    _8876 = _8869;
                }
                int _8877;
                if (_8876)
                {
                    float param_153 = m_ang_r;
                    float param_154 = m_share_r;
                    float param_155 = m_crop;
                    bool param_156 = m_arched_r;
                    _8877 = m_grass_rest_variant(param_153, param_154, param_155, param_156);
                }
                else
                {
                    _8877 = -1;
                }
                rt_rest_variant = _8877;
                float3 m_shift_r = (-(m_to_local * float3(0.0, m_pose1.w, 0.0))) + (m_to_local * float3(0.0, m_pose2.w, 0.0));
                if (m_v_hay >= 0.0)
                {
                    m_shift_r += (m_to_local * (float3(m_pose2.x, 0.0, m_pose2.y) + float3(0.0, m_pose2.z, 0.0)));
                }
                float3 m_across_r = m_across;
                float2 m_cam_r = (m_to_local * (scene_data_block.data.main_cam_inv_view_matrix[3].xyz - m_base_w)).xz;
                float m_cam_dr = length(m_cam_r);
                if (m_cam_dr > 0.001000000047497451305389404296875)
                {
                    m_cam_r /= float2(m_cam_dr);
                    m_across_r += (((float3(-m_cam_r.y, 0.0, m_cam_r.x) * sign(m_cam_r.x + 9.9999999747524270787835121154785e-07)) * (1.0 - abs(m_cam_r.y))) * material.m_view_facing);
                }
                rt_rest_transform = float4x4(float4(float4((m_across_r * m_w_r) * m_sc_r, 0.0)), float4(float4(0.0, m_h_r * m_sc_r, 0.0, 0.0)), float4(float4((float3(m_dir_r.x, 0.0, m_dir_r.y) * m_h_r) * m_sc_r, 0.0)), float4(float4(m_shift_r, 1.0)));
            }
        }
        m_v_t = m_t;
        m_v_dry = m_rnd;
        m_v_wet = m_wet;
        m_v_frost = m_frost;
        float param_157 = m_salt;
        float param_158 = m_blade_half;
        m_v_salt = m_grass_pack_salt_half(param_157, param_158);
        float _9033;
        if (m_snow_pk.x > 0.00999999977648258209228515625)
        {
            _9033 = fast::clamp(((m_snow_pk.x - m_p.y) / 0.00999999977648258209228515625) + 0.5, 0.0, 1.0);
        }
        else
        {
            _9033 = 0.0;
        }
        float2 param_159 = m_snow_pk;
        float param_160 = m_rnd;
        float param_161 = m_t;
        float param_162 = m_h;
        m_v_snow = fast::max(_9033, m_grass_snow_coat(param_159, param_160, param_161, param_162));
        m_v_tint = m_tint;
        m_v_flush = m_flush;
        m_v_soft = 0.0;
        if (material.m_fade_band.w > 0.0)
        {
            float m_soft_d = length(m_base_w.xz - material.m_fade_band.xy);
            float param_163 = m_soft_d;
            float m_soft = m_grass_soft(param_163);
            m_v_soft = m_soft;
            float m_soft_mix = 0.550000011920928955078125 * m_soft;
            if (m_ring_blade)
            {
                m_soft_mix = mix(0.550000011920928955078125, 0.85000002384185791015625, smoothstep(material.m_ring_band.x, mix(material.m_ring_band.x, material.m_ring_band.y, 0.5), m_soft_d));
            }
            float m_face = (dot(normal_highp, (m_to_local * (scene_data_block.data.main_cam_inv_view_matrix[3].xyz - m_base_w)) - m_p) < 0.0) ? (-1.0) : 1.0;
            normal_highp = fast::normalize(mix(normal_highp * m_face, fast::normalize(m_to_local * m_ground_n), float3(m_soft_mix))) * m_face;
        }
        if (m_shape)
        {
            float3 m_fib_t = m_across - (normal_highp * dot(m_across, normal_highp));
            float3 _9137;
            if (dot(m_fib_t, m_fib_t) > 9.9999999392252902907785028219223e-09)
            {
                _9137 = fast::normalize(m_fib_t);
            }
            else
            {
                _9137 = fast::normalize(cross(normal_highp, m_tangent));
            }
            tangent_highp = _9137;
            binormal_highp = fast::normalize(cross(normal_highp, tangent_highp));
        }
        m_v_graze += (2.0 * round(m_crop * 255.0));
    }
    half roughness = half(roughness_highp);
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    normal_highp = modelview_normal * normal_highp;
    binormal_highp = modelview_normal * binormal_highp;
    tangent_highp = modelview_normal * tangent_highp;
    vertex_interp = vertex0;
    normal_interp = float3(half3(fast::normalize(normal_highp)));
    tangent_interp = float3(half3(fast::normalize(tangent_highp)));
    binormal_interp = float3(half3(fast::normalize(binormal_highp)));
    float4 _9207 = float4(vertex_interp, 1.0);
    float4 _9208 = projection_matrix * _9207;
    gl_Position = _9208;
    float _9216 = projection_matrix[2].z * scene_data_block.data.thin_caster_push;
    float _9219 = gl_Position.z + _9216;
    gl_Position.z = _9219;
    if ((scene_flags & 64u) != 0u)
    {
        if (gl_Position.z >= 0.99989998340606689453125)
        {
            gl_Position.z = 0.99989998340606689453125;
        }
    }
    if ((scene_flags & 32u) != 0u)
    {
        float2 uv_dest_attrib;
        if (any(uv_scale != float4(0.0)))
        {
            uv_dest_attrib = (uv2_attrib - float2(0.5)) * uv_scale.zw;
        }
        else
        {
            uv_dest_attrib = uv2_attrib;
        }
        float2 uv_offset = float2(as_type<half2>(draw_call.uv_offset));
        float2 _9260 = uv_dest_attrib + uv_offset;
        float2 _9261 = _9260 * 2.0;
        float2 _9262 = float2(1.0);
        float2 _9263 = _9261 - _9262;
        float _9265 = _9263.x;
        gl_Position.x = _9265;
        float _9267 = _9263.y;
        gl_Position.y = _9267;
        gl_Position.z = 9.9999997473787516355514526367188e-06;
        gl_Position.w = 1.0;
    }
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    float global_shadow_texel = 0.0;
    uint vertex_assembly_part = 0u;
    float vertex_assembly_scale = 1.0;
    int vertex_instance_index;
    cull_list_resolve(global_shadow_texel, vertex_assembly_part, vertex_assembly_scale, gl_InstanceIndex, (*spvDescriptorSet1.instances), draw_call, (*spvDescriptorSet1.cull_lists), vertex_instance_index, out.record_fade_interp, (*spvDescriptorSet1.scene_data_block));
    float4 param = in.vertex_angle_attrib;
    float3 param_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_position_pad.xyz;
    float3 param_2 = float3((*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_size_pad);
    float4 param_3 = in.axis_tangent_attrib;
    float3 param_4;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    _unpack_vertex_attributes(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
    float3 normal = param_4;
    float3 tangent = param_5;
    float3 binormal = param_6;
    float3 vertex0 = param_7;
    float3 param_8 = vertex0;
    float3 param_9 = normal;
    float3 param_10 = tangent;
    float3 param_11 = binormal;
    uint param_12 = draw_call.instance_index;
    uint param_13 = draw_call.multimesh_motion_vectors_current_offset;
    float3x4 param_14 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].transform;
    uint param_15 = (*spvDescriptorSet1.scene_data_block).data.flags;
    float4x4 param_16 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
    float4x4 param_17 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
    float3x4 param_18 = (*spvDescriptorSet1.scene_data_block).data.view_matrix;
    float3x4 param_19 = (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix;
    float2 param_20 = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    uint param_21 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    float4 param_22;
    float3 previous_vertex_unused;
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, global_shadow_texel, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet2.instance_states), (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_climate_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_burn_flush_map, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_graze_map, spvDescriptorSet3.m_terrain_frost_map, spvDescriptorSet3.m_mow_map, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_mow_state, spvDescriptorSet3.m_ground_data_map, spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_fire_wind_map, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map, spvDescriptorSet3.m_weather_gusts, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_trample_map, spvDescriptorSet3.m_lodge_map, spvDescriptorSet3.m_flood_map, spvDescriptorSet3.m_weather_state_map, spvDescriptorSet3.m_weather_frost_map, spvDescriptorSet3.m_weather_contact_map, spvDescriptorSet3.m_weather_spray_map, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.uv_interp, in.uv_attrib, out.m_v_t, out.m_v_trod, out.m_v_light, out.m_v_graze, out.m_v_hay, out.m_v_cut, out.m_v_fairy_dead, out.m_v_melt, out.m_v_wash, previous_vertex_unused, out.m_v_dry, out.m_v_wet, out.m_v_frost, out.m_v_salt, out.m_v_snow, out.m_v_tint, out.m_v_flush, out.m_v_soft, out.vertex_interp, out.normal_interp, out.tangent_interp, out.binormal_interp, out.gl_Position, in.uv2_attrib);
    float4 screen_position = param_22;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

