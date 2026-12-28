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

// Returns the determinant of a 3x3 matrix.
static inline __attribute__((always_inline))
float spvDet3x3(float a1, float a2, float a3, float b1, float b2, float b3, float c1, float c2, float c3)
{
    return a1 * spvDet2x2(b2, b3, c2, c3) - b1 * spvDet2x2(a2, a3, c2, c3) + c1 * spvDet2x2(a2, a3, b2, b3);
}

// Returns the inverse of a matrix, by using the algorithm of calculating the classical
// adjoint and dividing by the determinant. The contents of the matrix are changed.
static inline __attribute__((always_inline))
float4x4 spvInverse4x4(float4x4 m)
{
    float4x4 adj;	// The adjoint matrix (inverse after dividing by determinant)

    // Create the transpose of the cofactors, as the classical adjoint of the matrix.
    adj[0][0] =  spvDet3x3(m[1][1], m[1][2], m[1][3], m[2][1], m[2][2], m[2][3], m[3][1], m[3][2], m[3][3]);
    adj[0][1] = -spvDet3x3(m[0][1], m[0][2], m[0][3], m[2][1], m[2][2], m[2][3], m[3][1], m[3][2], m[3][3]);
    adj[0][2] =  spvDet3x3(m[0][1], m[0][2], m[0][3], m[1][1], m[1][2], m[1][3], m[3][1], m[3][2], m[3][3]);
    adj[0][3] = -spvDet3x3(m[0][1], m[0][2], m[0][3], m[1][1], m[1][2], m[1][3], m[2][1], m[2][2], m[2][3]);

    adj[1][0] = -spvDet3x3(m[1][0], m[1][2], m[1][3], m[2][0], m[2][2], m[2][3], m[3][0], m[3][2], m[3][3]);
    adj[1][1] =  spvDet3x3(m[0][0], m[0][2], m[0][3], m[2][0], m[2][2], m[2][3], m[3][0], m[3][2], m[3][3]);
    adj[1][2] = -spvDet3x3(m[0][0], m[0][2], m[0][3], m[1][0], m[1][2], m[1][3], m[3][0], m[3][2], m[3][3]);
    adj[1][3] =  spvDet3x3(m[0][0], m[0][2], m[0][3], m[1][0], m[1][2], m[1][3], m[2][0], m[2][2], m[2][3]);

    adj[2][0] =  spvDet3x3(m[1][0], m[1][1], m[1][3], m[2][0], m[2][1], m[2][3], m[3][0], m[3][1], m[3][3]);
    adj[2][1] = -spvDet3x3(m[0][0], m[0][1], m[0][3], m[2][0], m[2][1], m[2][3], m[3][0], m[3][1], m[3][3]);
    adj[2][2] =  spvDet3x3(m[0][0], m[0][1], m[0][3], m[1][0], m[1][1], m[1][3], m[3][0], m[3][1], m[3][3]);
    adj[2][3] = -spvDet3x3(m[0][0], m[0][1], m[0][3], m[1][0], m[1][1], m[1][3], m[2][0], m[2][1], m[2][3]);

    adj[3][0] = -spvDet3x3(m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]);
    adj[3][1] =  spvDet3x3(m[0][0], m[0][1], m[0][2], m[2][0], m[2][1], m[2][2], m[3][0], m[3][1], m[3][2]);
    adj[3][2] = -spvDet3x3(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[3][0], m[3][1], m[3][2]);
    adj[3][3] =  spvDet3x3(m[0][0], m[0][1], m[0][2], m[1][0], m[1][1], m[1][2], m[2][0], m[2][1], m[2][2]);

    // Calculate the determinant as a combination of the cofactors of the first row.
    float det = (adj[0][0] * m[0][0]) + (adj[0][1] * m[1][0]) + (adj[0][2] * m[2][0]) + (adj[0][3] * m[3][0]);

    // Divide the classical adjoint matrix by the determinant.
    // If determinant is zero, matrix is not invertable, so leave it unchanged.
    return (det != 0.0f) ? (adj * (1.0f / det)) : m;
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

struct m_GroundCracks
{
    float3 m_dist;
    float3 m_width;
    float3 m_depth;
    float2 m_dir1;
    float2 m_dir2;
    float2 m_dir3;
    float m_curl;
    float m_reach;
    float m_scale;
};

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

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct MaterialUniforms
{
    uint m_terrain_geology_rect;
    uint m_terrain_dune_cover_rect;
    uint m_terrain_tile_flow_rect;
    uint m_terrain_sand_interdune_rect;
    uint m_terrain_sand_wind;
    uint m_terrain_climate_rect;
    uint m_sea_tide;
    uint m_weather_climate;
    float4 m_tm_bare_soil_color;
    float4 m_tm_bare_alluvium_color;
    float4 m_tm_bare_cold_color;
    float4 m_tm_cured_cover_color;
    float4 m_tm_tundra_cover_color;
    uint m_weather_climate_july;
    uint m_grass_ground_rect;
    uint m_grass_ground_color;
    uint m_grass_ground_dry;
    uint m_grass_ground_params;
    uint m_grass_canopy;
    uint m_grass_ground_fade;
    uint m_grass_ground_far;
    uint m_grass_ground_far_lobe1;
    uint m_grass_ground_far_lobe2;
    uint m_grass_ground_under;
    uint m_grass_ground_under_far;
    uint m_grass_ground_far_scale;
    uint m_grass_ground_sun;
    uint m_grass_ground_view;
    uint m_grass_graze_rect;
    uint m_grass_mow_rect;
    uint m_crop_ground_rect;
    uint m_crop_ground_sun;
    uint m_crop_ground_lobe1;
    uint m_crop_ground_lobe2;
    uint m_crop_ground_view;
    uint m_crop_ground_fade;
    uint m_forest_floor_rect;
    uint m_forest_scan_tile;
    uint m_vegetation_far_rect;
    uint m_vegetation_far_range;
    uint m_vegetation_far_shade;
    uint m_ground_wear_rect;
    uint m_terrain_ice_flow_rect;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
    uint m_weather_map_rect;
    uint m_weather_contact_rect;
    uint m_weather_wet_lies;
    uint m_weather_contact_lies;
    uint m_weather_frost_lies;
    uint m_weather_spray_rect;
    uint m_weather_spray_lies;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    uint m_ground_deform_rect;
    uint m_ground_deform_height_rect;
    uint m_ground_deform_skirt;
    uint m_ground_deform_near_rect;
    uint m_ground_ripple_rect;
    uint m_ground_mud_params;
    uint m_ground_sand_scan_params;
    uint m_ground_beach_scan_params;
    uint m_ground_beach_band;
    float m_ground_deform_serial;
    uint m_terrain_stand_rect;
    uint m_terrain_cliff_relief;
    uint m_terrain_bank_relief;
    uint m_terrain_cover_rect;
    uint m_terrain_frost_rect;
    uint m_rock_far_cover_rect;
    uint m_rock_contact_rect;
    float m_tm_far_start;
    float m_tm_far_fade;
    uint m_vegetation_near_radius;
    uint m_terrain_canopy_rect;
    float m_tm_canopy_start;
    float m_tm_canopy_fade;
    float m_tm_canopy_shade;
    float m_tm_canopy_specular;
    uint m_vegetation_tree_reach;
    uint m_terrain_cliff_rect;
    float m_tm_varnish;
    uint m_terrain_sky_rect;
    uint m_terrain_sky_full;
    uint m_terrain_sky_full2;
    uint m_terrain_sky_full3;
    uint m_terrain_sky_below;
    uint m_terrain_sky_near_rect;
    uint m_terrain_sky_near_grid;
    float m_tm_sky_occlusion;
    uint m_terrain_sun_horizon_frame;
    uint m_terrain_sun_horizon_size;
    uint m_terrain_sun_near_frame;
    uint m_terrain_sun_near_size;
    float m_tm_far_shadow_start;
    float m_tm_sea_level;
    float m_tm_beach_height;
    float m_tm_rock_cos;
    float m_tm_cliff_cos;
    float m_tm_rock_detail_scale;
    float m_tm_scree_blocks_distance;
    float m_tm_alluvium_area;
    float m_tm_blend_depth;
    int m_tm_detail_octaves;
    float m_tm_wetness;
    float m_tm_face_weathering;
    float m_tm_latitude;
    float m_tm_snow;
    float m_tm_snow_max_slope;
    uint m_tm_gc_on;
    float4 m_tm_gc_near_rect;
    float4 m_tm_gc_far_rect;
    float3 m_tm_gc_reach;
    float3 m_tm_gc_band;
    float3 m_tm_gc_size;
    float3 m_tm_gc_colors[8];
    float m_displacement_max;
    float4 m_tm_rock_color;
    float m_tm_rock_roughness;
    float m_tm_rock_normal;
    float m_tm_rock_scale;
    float m_tm_rock_porosity;
    float2 m_tm_rock_disp;
    float4 m_tm_scree_color;
    float m_tm_scree_roughness;
    float m_tm_scree_normal;
    float m_tm_scree_scale;
    float m_tm_scree_porosity;
    float2 m_tm_scree_disp;
    float4 m_tm_soil_color;
    float m_tm_soil_roughness;
    float m_tm_soil_normal;
    float m_tm_soil_scale;
    float m_tm_soil_porosity;
    float2 m_tm_soil_disp;
    float4 m_tm_alluvium_color;
    float m_tm_alluvium_roughness;
    float m_tm_alluvium_normal;
    float m_tm_alluvium_scale;
    float m_tm_alluvium_porosity;
    float2 m_tm_alluvium_disp;
    float4 m_tm_sand_color;
    float m_tm_sand_roughness;
    float m_tm_sand_normal;
    float m_tm_sand_scale;
    float m_tm_sand_porosity;
    float2 m_tm_sand_disp;
    uint m_ground_deform_land_rect;
    uint m_terrain_vt_params;
    uint m_terrain_vt_sun;
    uint m_terrain_vt_params2;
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

struct InstanceStates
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
    texture2d<float> m_terrain_geology_map [[id(1)]];
    texture2d<float> m_terrain_dune_cover_map [[id(2)]];
    texture2d<float> m_terrain_tile_flow_map [[id(3)]];
    texture2d<float> m_terrain_sand_interdune_map [[id(4)]];
    texture2d<float> m_terrain_climate_map [[id(5)]];
    texture2d<float> m_grass_ground_map [[id(6)]];
    texture2d<float> m_grass_ground_litter [[id(7)]];
    texture2d<float> m_grass_graze_map [[id(8)]];
    texture2d<float> m_grass_mow_map [[id(9)]];
    texture2d<float> m_grass_mow_state [[id(10)]];
    texture2d<float> m_crop_ground_map [[id(11)]];
    texture2d<float> m_crop_ground_plots [[id(12)]];
    texture2d<float> m_forest_floor_map [[id(13)]];
    texture2d<float> m_forest_scan_leaves [[id(14)]];
    texture2d<float> m_forest_scan_needles [[id(15)]];
    texture2d<float> m_forest_scan_moss [[id(16)]];
    texture2d<float> m_vegetation_far_map [[id(17)]];
    texture2d<float> m_ground_wear_map [[id(18)]];
    texture2d<float> m_terrain_detail_keep_map [[id(19)]];
    texture2d<float> m_terrain_ice_flow [[id(20)]];
    texture2d<float> m_weather_state_map [[id(21)]];
    texture2d<float> m_weather_contact_map [[id(22)]];
    texture2d<float> m_weather_frost_map [[id(23)]];
    texture2d<float> m_weather_spray_map [[id(24)]];
    texture2d<float> m_snow_map [[id(25)]];
    texture2d<float> m_snow_catch_map [[id(26)]];
    texture2d<float> m_snow_world_map [[id(27)]];
    texture2d<float> m_ground_deform_map [[id(28)]];
    texture2d<float> m_ground_deform_height [[id(29)]];
    texture2d<float> m_ground_deform_near_map [[id(30)]];
    texture2d<float> m_ground_ripple_map [[id(31)]];
    texture2d<float> m_ground_ripple_far [[id(32)]];
    texture2d<float> m_ground_wet_map [[id(33)]];
    texture2d<float> m_ground_mud_albedo [[id(34)]];
    texture2d<float> m_ground_mud_normal [[id(35)]];
    texture2d<float> m_ground_mud_roughness [[id(36)]];
    texture2d<float> m_ground_mud_height [[id(37)]];
    texture2d<float> m_ground_sand_scan_albedo [[id(38)]];
    texture2d<float> m_ground_sand_scan_normal [[id(39)]];
    texture2d<float> m_ground_sand_scan_roughness [[id(40)]];
    texture2d<float> m_ground_sand_scan_height [[id(41)]];
    texture2d<float> m_ground_beach_scan_albedo [[id(42)]];
    texture2d<float> m_ground_beach_scan_normal [[id(43)]];
    texture2d<float> m_ground_beach_scan_roughness [[id(44)]];
    texture2d<float> m_ground_beach_scan_height [[id(45)]];
    texture2d<float> m_terrain_stand_map [[id(46)]];
    texture2d<float> m_terrain_cover_map [[id(47)]];
    texture2d<float> m_rock_contact_map [[id(48)]];
    texture2d<float> m_rock_far_cover_map [[id(49)]];
    texture2d<float> m_rock_far_reach_map [[id(50)]];
    texture2d<float> m_terrain_frost_map [[id(51)]];
    texture2d<float> m_terrain_canopy_map [[id(52)]];
    texture2d<float> m_terrain_canopy_color [[id(53)]];
    texture2d<float> m_terrain_cliff_map [[id(54)]];
    texture2d<float> m_terrain_cliff_foot_map [[id(55)]];
    texture2d_array<float> m_terrain_sky_map [[id(56)]];
    texture2d<float> m_terrain_ground_albedo [[id(57)]];
    texture2d_array<float> m_terrain_sky_near_map [[id(58)]];
    texture2d<float> m_terrain_sun_horizon_map [[id(59)]];
    texture2d<float> m_terrain_sun_near_map [[id(60)]];
    texture2d<float> m_tm_gc_near [[id(61)]];
    texture2d<float> m_tm_gc_far [[id(62)]];
    texture2d<float> m_ground_deform_land_n [[id(63)]];
    texture2d<float> m_terrain_vt_atlas0 [[id(64)]];
    texture2d<float> m_terrain_vt_atlas1 [[id(65)]];
    texture2d<float> m_terrain_vt_atlas2 [[id(66)]];
    texture2d<float> m_terrain_vt_atlas3 [[id(67)]];
    texture2d<float> m_terrain_vt_atlas4 [[id(68)]];
    texture2d<float> m_terrain_vt_atlas5 [[id(69)]];
    texture2d<float> m_terrain_vt_atlas6 [[id(70)]];
    texture2d<float> m_terrain_vt_atlas7 [[id(71)]];
    texture2d<float> m_terrain_vt_side_hash [[id(72)]];
    texture2d<float> m_terrain_vt_indirection [[id(73)]];
    texture2d<float> m_terrain_vt_levels [[id(74)]];
};

struct main0_out
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float m_tm_cl_kj [[user(locn15)]];
    float4 m_tm_cl_n [[user(locn16)]];
    float4 m_tm_cl_p [[user(locn17)]];
    float3 m_tm_proj_n [[user(locn18)]];
    float2 m_tm_tc_g [[user(locn19)]];
    float4 m_tm_tc_p [[user(locn20)]];
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float2 uv2_attrib [[attribute(5)]];
    float4 custom0_attrib [[attribute(6)]];
    float4 custom1_attrib [[attribute(7)]];
    float4 custom2_attrib [[attribute(8)]];
    float4 custom3_attrib [[attribute(9)]];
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
    uint _462;
    if (sc_multimesh())
    {
        _462 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _462 = 0u;
    }
    uint cull_list = _462;
    uint _488;
    if (sc_assembly())
    {
        _488 = draw_call.assembly & 16777215u;
    }
    else
    {
        _488 = 0u;
    }
    uint parts = _488;
    if (parts != 0u)
    {
        bool _503 = cull_list != 0u;
        bool _510;
        if (_503)
        {
            _510 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _510 = _503;
        }
        if (_510)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _554;
    if (cull_list != 0u)
    {
        _554 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _554 = 0u;
    }
    uint entry = _554;
    uint _569;
    if (cull_list != 0u)
    {
        _569 = entry & 16777215u;
    }
    else
    {
        _569 = record_slot;
    }
    vertex_instance_index = int(_569);
    record_fade_interp = entry >> 24u;
    float _585;
    if (cull_list != 0u)
    {
        _585 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _585 = 0.0;
    }
    global_shadow_texel = _585;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _339 = v;
    float3 _344 = v;
    float2 _346 = _344.xy + ((-sign(_339.xy)) * t);
    v.x = _346.x;
    v.y = _346.y;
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
    bool _4981 = p_normal_in.z > 0.0;
    bool _4988;
    if (!_4981)
    {
        _4988 = p_normal_in.w < 1.0;
    }
    else
    {
        _4988 = _4981;
    }
    float binormal_sign;
    if (_4988)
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
float m_terrain_dune_cover(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_dune_cover_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_dg = (m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_dune_cover_rect].xy) / global_shader_uniforms.data[material.m_terrain_dune_cover_rect].zw;
    bool _4303 = any(m_dg < float2(0.0));
    bool _4310;
    if (!_4303)
    {
        _4310 = any(m_dg > float2(1.0));
    }
    else
    {
        _4310 = _4303;
    }
    if (_4310)
    {
        return 0.0;
    }
    float2 m_ds = float2(int2(m_terrain_dune_cover_map.get_width(), m_terrain_dune_cover_map.get_height()));
    return m_terrain_dune_cover_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_dg * (m_ds - float2(1.0))) + float2(0.5)) / m_ds), level(0.0)).x;
}

static inline __attribute__((always_inline))
float4 m_terrain_geology(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map)
{
    float2 m_size = float2(int2(m_terrain_geology_map.get_width(), m_terrain_geology_map.get_height()));
    float2 m_g = fast::clamp((m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_geology_rect].xy) / global_shader_uniforms.data[material.m_terrain_geology_rect].zw, float2(0.0), float2(1.0));
    float4 m_r = m_terrain_geology_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_g * (m_size - float2(1.0))) + float2(0.5)) / m_size), level(0.0));
    float3 param = m_world_pos;
    float m_d = m_terrain_dune_cover(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_dune_cover_map);
    if (m_d > 0.0)
    {
        m_r.x = -fast::max(fast::max(-m_r.x, 0.0), m_d);
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_wc_terracette_soil(thread const float4& m_g)
{
    return smoothstep(0.0500000007450580596923828125, 0.20000000298023223876953125, m_g.x) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, fast::max(fast::clamp(m_g.y, 0.0, 1.0), abs(m_g.z))));
}

static inline __attribute__((always_inline))
bool sc_region_off(thread const uint& p_gate)
{
    return ((sc_packed_3() >> (6u + p_gate)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float m_tm_unturned(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_terrain_stand_map, sampler SAMPLER_LINEAR_REPEAT)
{
    uint param = 5u;
    bool _4126 = !(!sc_region_off(param));
    bool _4136;
    if (!_4126)
    {
        _4136 = ((device float*)&global_shader_uniforms.data[material.m_terrain_stand_rect])[2u] <= 0.0;
    }
    else
    {
        _4136 = _4126;
    }
    if (_4136)
    {
        return 1.0;
    }
    float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_stand_rect].xy) / global_shader_uniforms.data[material.m_terrain_stand_rect].zw;
    bool _4157 = any(m_uv < float2(0.0));
    bool _4164;
    if (!_4157)
    {
        _4164 = any(m_uv > float2(1.0));
    }
    else
    {
        _4164 = _4157;
    }
    if (_4164)
    {
        return 1.0;
    }
    return 1.0 - smoothstep(0.0, 0.5, m_terrain_stand_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).w);
}

static inline __attribute__((always_inline))
float m_tm_terracette_eta(thread const float2& m_grad, thread const float& m_width)
{
    float m_d = fast::max(((0.5 * m_width) * length(m_grad)) / 2.0, 0.0040000001899898052215576171875);
    return 1.0 - smoothstep(0.0625, 0.125, m_d);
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
float m_wc_tc_int(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _4435;
    if (m_ph < 0.2800000011920928955078125)
    {
        _4435 = (((-0.5) * m_ph) * m_ph) + (0.14000000059604644775390625 * m_ph);
    }
    else
    {
        _4435 = (0.1944444477558135986328125 * (((1.0 - m_ph) * (1.0 - m_ph)) - 0.518400013446807861328125)) + (0.14000000059604644775390625 * (m_ph - 0.2800000011920928955078125));
    }
    return _4435;
}

static inline __attribute__((always_inline))
float m_wc_tc_o(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _4468;
    if (m_ph < 0.2800000011920928955078125)
    {
        _4468 = -m_ph;
    }
    else
    {
        _4468 = ((-0.2800000011920928955078125) * (1.0 - m_ph)) / 0.7200000286102294921875;
    }
    return _4468 + 0.14000000059604644775390625;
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
float2 m_tm_terracette(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_stand_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map)
{
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _4896 = (m_share > 0.0) && true;
    bool _4904;
    if (_4896)
    {
        _4904 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _4904 = _4896;
    }
    if (_4904)
    {
        float3 param = m_p;
        float4 param_1 = m_terrain_geology(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map);
        m_share *= m_wc_terracette_soil(param_1);
    }
    if (m_share > 0.0)
    {
        float3 param_2 = m_p;
        m_share *= m_tm_unturned(param_2, global_shader_uniforms, material, m_terrain_stand_map, SAMPLER_LINEAR_REPEAT);
    }
    float2 param_3 = m_grad;
    float param_4 = m_width;
    float m_eta = m_tm_terracette_eta(param_3, param_4);
    float2 _4931;
    if (m_eta > 0.0)
    {
        float3 param_5 = m_p;
        float2 param_6 = m_grad;
        float param_7 = m_width;
        float param_8 = m_share * m_eta;
        _4931 = m_wc_terracette_step(param_5, param_6, param_7, param_8);
    }
    else
    {
        _4931 = float2(0.0);
    }
    return _4931;
}

static inline __attribute__((always_inline))
float m_ground_deform_near_weight(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    if (((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_e = fast::min(m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy, (global_shader_uniforms.data[material.m_ground_deform_near_rect].xy + float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])) - m_p_xz);
    return smoothstep(0.0, 1.0, fast::min(m_e.x, m_e.y));
}

static inline __attribute__((always_inline))
float4 m_ground_deform_sample(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _1902 = any(m_uv < float2(0.0));
    bool _1909;
    if (!_1902)
    {
        _1909 = any(m_uv > float2(1.0));
    }
    else
    {
        _1909 = _1902;
    }
    if (_1909)
    {
        return float4(0.0, 0.0, 1.0, 1.0);
    }
    float4 m_d = m_ground_deform_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    float2 param = m_p_xz;
    float m_nw = m_ground_deform_near_weight(param, global_shader_uniforms, material);
    if (m_nw > 0.0)
    {
        m_d = mix(m_d, m_ground_deform_near_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])), level(0.0)), float4(m_nw));
    }
    return m_d;
}

static inline __attribute__((always_inline))
int m_ground_wet_blocks(thread const int2& m_p_ts, texture2d<float> m_ground_wet_map, sampler SAMPLER_LINEAR_CLAMP)
{
    int m_b = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _1093 = m_p_ts.x > m_k;
        bool _1115;
        if (_1093)
        {
            _1115 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_p_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _1115 = _1093;
        }
        if (_1115)
        {
            m_b++;
        }
    }
    return m_b;
}

static inline __attribute__((always_inline))
float4 m_ground_wet_block(thread const float2& m_p_xz, thread const float4& m_p_rect, thread const int& m_p_block, thread const int2& m_p_ts, thread const float& m_p_rows, texture2d<float> m_ground_wet_map, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 m_uv = (m_p_xz - m_p_rect.xy) / float2(fast::max(m_p_rect.z, 0.001000000047497451305389404296875));
    bool _1026 = m_p_rect.z <= 0.0;
    bool _1034;
    if (!_1026)
    {
        _1034 = any(m_uv < float2(0.0));
    }
    else
    {
        _1034 = _1026;
    }
    bool _1042;
    if (!_1034)
    {
        _1042 = any(m_uv > float2(1.0));
    }
    else
    {
        _1042 = _1034;
    }
    if (_1042)
    {
        return float4(0.0);
    }
    float m_v = fast::clamp(m_uv.y * m_p_rows, 0.5, m_p_rows - 0.5) + (float(m_p_block) * m_p_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_CLAMP, float2(m_uv.x, m_v / float(m_p_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float4 m_ground_crack_state(thread const float2& m_p_xz, texture2d<float> m_ground_wet_map, sampler SAMPLER_LINEAR_CLAMP)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _1134 = !(!sc_region_off(param));
    bool _1141;
    if (!_1134)
    {
        _1141 = m_ts.x < 3;
    }
    else
    {
        _1141 = _1134;
    }
    bool _1148;
    if (!_1141)
    {
        _1148 = m_ts.y < 2;
    }
    else
    {
        _1148 = _1141;
    }
    if (_1148)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _1166 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _1184;
    if (!_1166)
    {
        _1184 = abs(m_ground_wet_map.read(uint2(int2(2, m_ts.y - 1)), 0).w - 4.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _1184 = _1166;
    }
    if (_1184)
    {
        return float4(0.0);
    }
    int m_far = int(abs(m_ground_wet_map.read(uint2(int2(1, m_ts.y - 1)), 0).w - 3.5) < 0.00999999977648258209228515625);
    int2 param_1 = m_ts;
    float2 param_2 = m_p_xz;
    float4 param_3 = m_r;
    int param_4 = 1 + m_far;
    int2 param_5 = m_ts;
    float param_6 = float((m_ts.y - 1) / m_ground_wet_blocks(param_1, m_ground_wet_map, SAMPLER_LINEAR_CLAMP));
    return m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, m_ground_wet_map, SAMPLER_LINEAR_CLAMP);
}

static inline __attribute__((always_inline))
float2 m_ground_crack_hash(thread const int2& m_p_c, thread const uint& m_p_salt)
{
    uint m_h = ((uint(m_p_c.x) * 73856093u) ^ (uint(m_p_c.y) * 19349663u)) ^ (m_p_salt * 83492791u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return float2(float(m_h & 65535u), float(m_h >> 16u)) / float2(65535.0);
}

static inline __attribute__((always_inline))
float2 m_ground_crack_noise(thread const float2& m_p_p, thread const uint& m_p_salt)
{
    int2 m_i = int2(floor(m_p_p));
    float2 m_f = fract(m_p_p);
    m_f = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    int2 param = m_i;
    uint param_1 = m_p_salt;
    float2 m_a = m_ground_crack_hash(param, param_1);
    int2 param_2 = m_i + int2(1, 0);
    uint param_3 = m_p_salt;
    float2 m_b = m_ground_crack_hash(param_2, param_3);
    int2 param_4 = m_i + int2(0, 1);
    uint param_5 = m_p_salt;
    float2 m_c = m_ground_crack_hash(param_4, param_5);
    int2 param_6 = m_i + int2(1);
    uint param_7 = m_p_salt;
    float2 m_d = m_ground_crack_hash(param_6, param_7);
    return mix(mix(m_a, m_b, float2(m_f.x)), mix(m_c, m_d, float2(m_f.x)), float2(m_f.y));
}

static inline __attribute__((always_inline))
float2 m_ground_crack_seed(thread const int2& m_p_c, thread const float& m_p_jitter)
{
    int2 param = m_p_c;
    uint param_1 = 0u;
    return float2(float(m_p_c.x) + (0.5 * float(m_p_c.y)), 0.866025388240814208984375 * float(m_p_c.y)) + ((m_ground_crack_hash(param, param_1) - float2(0.5)) * m_p_jitter);
}

static inline __attribute__((always_inline))
m_GroundCracks m_ground_cracks(thread const float2& m_p_xz, thread const float4& m_p_c)
{
    float m_reg = fast::clamp(m_p_c.z, 0.0, 1.0);
    float m_open = fast::clamp(m_p_c.x, 0.0, 1.0);
    float m_thick = 0.25 * m_p_c.y;
    float m_skin = fast::clamp(-m_p_c.z, 0.0, 1.0);
    float m_s1 = m_p_c.y * mix(2.400000095367431640625, 1.10000002384185791015625, m_reg);
    float2 m_q = m_p_xz / float2(m_s1);
    float2 param = m_q * 0.800000011920928955078125;
    uint param_1 = 5u;
    float2 param_2 = m_q * 6.0;
    uint param_3 = 6u;
    m_q += (((m_ground_crack_noise(param, param_1) - float2(0.5)) * 0.2199999988079071044921875) + ((m_ground_crack_noise(param_2, param_3) - float2(0.5)) * 0.02500000037252902984619140625));
    float m_jit = mix(0.89999997615814208984375, 0.25, m_reg);
    float2 m_l = float2(m_q.x - (m_q.y * 0.57735025882720947265625), m_q.y * 1.1547005176544189453125);
    int2 m_c = int2(floor(m_l));
    float2 m_best = float2(0.0);
    int2 m_id = m_c;
    float m_bd = 1000000000.0;
    for (int m_j = -1; m_j <= 2; m_j++)
    {
        for (int m_i = -1; m_i <= 2; m_i++)
        {
            int2 m_k = m_c + int2(m_i, m_j);
            int2 param_4 = m_k;
            float param_5 = m_jit;
            float2 m_r = m_ground_crack_seed(param_4, param_5) - m_q;
            float m_d = dot(m_r, m_r);
            if (m_d < m_bd)
            {
                m_bd = m_d;
                m_best = m_r;
                m_id = m_k;
            }
        }
    }
    float m_e1 = 1000000000.0;
    float2 m_n1 = float2(1.0, 0.0);
    float2 m_nn = float2(1.0, 0.0);
    float m_nnd = 1000000000.0;
    for (int m_j_1 = -2; m_j_1 <= 2; m_j_1++)
    {
        for (int m_i_1 = -2; m_i_1 <= 2; m_i_1++)
        {
            int2 m_k_1 = m_id + int2(m_i_1, m_j_1);
            if (all(m_k_1 == m_id))
            {
                continue;
            }
            int2 param_6 = m_k_1;
            float param_7 = m_jit;
            float2 m_dr = (m_ground_crack_seed(param_6, param_7) - m_q) - m_best;
            float m_dl = dot(m_dr, m_dr);
            if (m_dl > 9.9999999392252902907785028219223e-09)
            {
                float2 m_dn = m_dr * rsqrt(m_dl);
                float m_e = dot(m_best + (m_dr * 0.5), m_dn);
                if (m_e < m_e1)
                {
                    m_e1 = m_e;
                    m_n1 = m_dn;
                }
                if (m_dl < m_nnd)
                {
                    m_nnd = m_dl;
                    m_nn = m_dn;
                }
            }
        }
    }
    float2 m_x = -m_best;
    int2 param_8 = m_id;
    uint param_9 = 2u;
    float2 m_h2 = m_ground_crack_hash(param_8, param_9);
    int2 param_10 = m_id;
    uint param_11 = 3u;
    float2 m_h3 = m_ground_crack_hash(param_10, param_11);
    float m_a2 = (m_h2.y - 0.5) * 0.4000000059604644775390625;
    float2 m_u2 = float2((m_nn.x * cos(m_a2)) - (m_nn.y * sin(m_a2)), (m_nn.x * sin(m_a2)) + (m_nn.y * cos(m_a2)));
    float2 m_v2 = float2(-m_u2.y, m_u2.x);
    float m_t2 = dot(m_x, m_v2) - ((m_h2.x - 0.5) * 0.1599999964237213134765625);
    bool m_split2 = ((m_h2.x * 0.699999988079071044921875) + (m_h2.y * 0.300000011920928955078125)) < (0.920000016689300537109375 - (0.75 * m_reg));
    float m_side = float(m_t2 >= 0.0);
    float2 _1656;
    if (m_side > 0.5)
    {
        _1656 = m_h3;
    }
    else
    {
        int2 param_12 = m_id;
        uint param_13 = 4u;
        _1656 = m_ground_crack_hash(param_12, param_13);
    }
    float2 m_h3s = _1656;
    float m_t3 = dot(m_x, m_u2) - ((m_h3s.x - 0.5) * 0.5);
    float m_len3 = mix(0.25, 0.89999997615814208984375, m_h3s.y);
    bool _1684 = m_split2 && (m_skin < 0.5);
    bool _1699;
    if (_1684)
    {
        _1699 = ((m_h3s.x * 0.5) + (m_h3s.y * 0.5)) < (0.75 - (0.64999997615814208984375 * m_reg));
    }
    else
    {
        _1699 = _1684;
    }
    bool m_split3 = _1699;
    float m_strain = mix(0.07999999821186065673828125, 0.119999997317790985107421875, m_skin) * m_s1;
    float2 param_14 = m_q * 3.0;
    uint param_15 = 7u;
    float2 m_wander = m_ground_crack_noise(param_14, param_15);
    m_GroundCracks m_g;
    m_g.m_width = float3(0.5 * smoothstep(0.0, 0.5, m_open), 0.300000011920928955078125 * smoothstep(0.300000011920928955078125, 0.800000011920928955078125, m_open), 0.17000000178813934326171875 * smoothstep(0.60000002384185791015625, 1.0, m_open)) * m_strain;
    m_g.m_width *= float3(0.550000011920928955078125 + (0.89999997615814208984375 * m_wander.x), 0.550000011920928955078125 + (0.89999997615814208984375 * m_wander.y), 0.5 + m_wander.x);
    m_g.m_width.z *= smoothstep(m_len3, 0.550000011920928955078125 * m_len3, abs(m_t2));
    m_g.m_depth = (float3(1.0, 0.75, 0.449999988079071044921875) * (m_thick * mix(1.0, 0.4000000059604644775390625, m_skin))) * fast::clamp(4.0 * m_open, 0.0, 1.0);
    float _1772;
    if (m_split2)
    {
        _1772 = abs(m_t2);
    }
    else
    {
        _1772 = 1000.0;
    }
    bool _1787;
    if (m_split3)
    {
        _1787 = abs(m_t2) < m_len3;
    }
    else
    {
        _1787 = m_split3;
    }
    float _1788;
    if (_1787)
    {
        _1788 = abs(m_t3);
    }
    else
    {
        _1788 = 1000.0;
    }
    m_g.m_dist = float3(fast::max(m_e1, 0.0), _1772, _1788) * m_s1;
    m_g.m_dir1 = -m_n1;
    float2 _1804;
    if (m_t2 >= 0.0)
    {
        _1804 = m_v2;
    }
    else
    {
        _1804 = -m_v2;
    }
    m_g.m_dir2 = _1804;
    float2 _1815;
    if (m_t3 >= 0.0)
    {
        _1815 = m_u2;
    }
    else
    {
        _1815 = -m_u2;
    }
    m_g.m_dir3 = _1815;
    m_g.m_curl = ((fast::max(m_p_c.w, 0.0) * m_open) * mix(0.3499999940395355224609375, 0.5, m_skin)) * m_thick;
    m_g.m_reach = mix(0.0599999986588954925537109375, 0.180000007152557373046875, m_skin) * m_s1;
    m_g.m_scale = m_s1;
    return m_g;
}

static inline __attribute__((always_inline))
float4 m_ground_crack_height(thread const m_GroundCracks& m_p_g, thread const float& m_p_fw)
{
    float m_fw = fast::max(m_p_fw, 9.9999997473787516355514526367188e-05);
    float m_h = 0.0;
    float2 m_slope = float2(0.0);
    float m_cover = 0.0;
    float m_reach = fast::max(m_p_g.m_reach, 0.5 * m_fw);
    float m_flat_all = 1.0;
    float _692;
    float _700;
    float _713;
    float _721;
    float _734;
    float _743;
    float2 _756;
    float2 _764;
    spvUnsafeArray<float, 3> m_fl;
    spvUnsafeArray<float2, 3> m_fg;
    float2 _814;
    float _870;
    for (int m_k = 0; m_k < 3; m_k++)
    {
        if (m_k == 0)
        {
            _692 = m_p_g.m_dist.x;
        }
        else
        {
            if (m_k == 1)
            {
                _700 = m_p_g.m_dist.y;
            }
            else
            {
                _700 = m_p_g.m_dist.z;
            }
            _692 = _700;
        }
        float m_d = _692;
        if (m_k == 0)
        {
            _713 = m_p_g.m_width.x;
        }
        else
        {
            if (m_k == 1)
            {
                _721 = m_p_g.m_width.y;
            }
            else
            {
                _721 = m_p_g.m_width.z;
            }
            _713 = _721;
        }
        float m_w = _713;
        if (m_k == 0)
        {
            _734 = m_p_g.m_depth.x;
        }
        else
        {
            if (m_k == 1)
            {
                _743 = m_p_g.m_depth.y;
            }
            else
            {
                _743 = m_p_g.m_depth.z;
            }
            _734 = _743;
        }
        float m_dp = _734;
        if (m_k == 0)
        {
            _756 = m_p_g.m_dir1;
        }
        else
        {
            if (m_k == 1)
            {
                _764 = m_p_g.m_dir2;
            }
            else
            {
                _764 = m_p_g.m_dir3;
            }
            _756 = _764;
        }
        float2 m_dir = _756;
        m_fl[m_k] = 1.0;
        m_fg[m_k] = float2(0.0);
        if (m_w <= 0.0)
        {
            continue;
        }
        float m_e = fast::max(m_d - (0.5 * m_w), 0.0);
        float m_x = exp((-m_e) / m_reach) * smoothstep(0.0, 0.004999999888241291046142578125, m_w);
        m_fl[m_k] = 1.0 - m_x;
        if (m_d > (0.5 * m_w))
        {
            _814 = m_dir * (m_x / m_reach);
        }
        else
        {
            _814 = float2(0.0);
        }
        m_fg[m_k] = _814;
        m_flat_all *= m_fl[m_k];
        float m_hw = 0.5 * fast::max(m_w, m_fw);
        float m_deep = m_dp * fast::min(m_w / m_fw, 1.0);
        if (m_d < m_hw)
        {
            float m_t = 1.0 - (m_d / m_hw);
            float m_s = smoothstep(0.0, 0.3499999940395355224609375, m_t);
            float m_hk = (-m_deep) * m_s;
            if (m_hk < m_h)
            {
                m_h = m_hk;
                if (m_t < 0.3499999940395355224609375)
                {
                    _870 = ((6.0 * (m_t / 0.3499999940395355224609375)) * (1.0 - (m_t / 0.3499999940395355224609375))) / 0.3499999940395355224609375;
                }
                else
                {
                    _870 = 0.0;
                }
                float m_ds = _870;
                m_slope = m_dir * ((m_deep * m_ds) / m_hw);
            }
            m_cover = fast::max(m_cover, fast::min(m_w / m_fw, 1.0) * ((m_t < 0.3499999940395355224609375) ? m_s : 1.0));
        }
    }
    float m_fade = 1.0 - smoothstep(0.039999999105930328369140625 * m_p_g.m_scale, 0.119999997317790985107421875 * m_p_g.m_scale, m_fw);
    float m_curl_fade = 1.0 - smoothstep(m_p_g.m_reach, 3.0 * m_p_g.m_reach, m_fw);
    float m_keep = fast::max(m_fade, m_curl_fade);
    m_h *= m_keep;
    m_slope *= m_keep;
    if (m_p_g.m_curl > 0.0)
    {
        float m_c = (m_p_g.m_curl * (m_p_g.m_reach / m_reach)) * m_keep;
        m_h += (m_c * (1.0 - m_flat_all));
        float2 m_g = (((m_fg[0] * m_fl[1]) * m_fl[2]) + ((m_fg[1] * m_fl[0]) * m_fl[2])) + ((m_fg[2] * m_fl[0]) * m_fl[1]);
        m_slope -= (m_g * m_c);
    }
    float m_mean = fast::clamp((dot(m_p_g.m_width, float3(1.0)) * 2.0) / fast::max(m_p_g.m_scale, 9.9999997473787516355514526367188e-05), 0.0, 1.0);
    return float4(m_h, m_slope, mix(m_mean, m_cover, m_fade));
}

static inline __attribute__((always_inline))
float m_ground_deform_top(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_wet_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_deform_height)
{
    float2 param = m_p_xz;
    float4 m_d = m_ground_deform_sample(param, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float m_h = (m_ground_deform_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_p_xz - global_shader_uniforms.data[material.m_ground_deform_height_rect].xy) / global_shader_uniforms.data[material.m_ground_deform_height_rect].zw), level(0.0)).x - m_d.x) + fast::max(m_d.y, 0.0);
    float2 param_1 = m_p_xz;
    float4 m_cs = m_ground_crack_state(param_1, m_ground_wet_map, SAMPLER_LINEAR_CLAMP);
    bool _1993 = m_cs.x > 0.0;
    bool _1999;
    if (_1993)
    {
        _1999 = m_cs.y > 0.0;
    }
    else
    {
        _1999 = _1993;
    }
    if (_1999)
    {
        float2 param_2 = m_p_xz;
        float m_e = fast::max(mix(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[3u], ((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[3u], m_ground_deform_near_weight(param_2, global_shader_uniforms, material)), 0.001000000047497451305389404296875);
        float2 param_3 = m_p_xz;
        float4 param_4 = m_cs;
        m_GroundCracks param_5 = m_ground_cracks(param_3, param_4);
        float param_6 = 1.5 * m_e;
        m_h += m_ground_crack_height(param_5, param_6).x;
    }
    return m_h;
}

static inline __attribute__((always_inline))
float m_ground_deform_lowered(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float2 m_e = fast::min(m_p_xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy, (global_shader_uniforms.data[material.m_ground_deform_rect].xy + float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u])) - m_p_xz);
    return smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_deform_skirt])[1u], ((device float*)&global_shader_uniforms.data[material.m_ground_deform_skirt])[1u] + ((device float*)&global_shader_uniforms.data[material.m_ground_deform_skirt])[2u], fast::min(m_e.x, m_e.y));
}

static inline __attribute__((always_inline))
float m_ground_ripple(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    uint param = 1u;
    bool _2036 = !(!sc_region_off(param));
    bool _2046;
    if (!_2036)
    {
        _2046 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _2046 = _2036;
    }
    if (_2046)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_ripple_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u]);
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u];
    if (fast::min(m_e.x, m_e.y) <= 0.0)
    {
        return 0.0;
    }
    float m_rows = float(int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height()).y);
    m_uv.y *= ((((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] / fast::max(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u], 9.9999997473787516355514526367188e-05)) / m_rows);
    float2 m_r = m_ground_ripple_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).xy;
    return (m_r.x * m_r.y) * smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u], 0.1500000059604644775390625 * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u], fast::min(m_e.x, m_e.y));
}

static inline __attribute__((always_inline))
void m_ground_deform_vertex(thread const float4x4& m_p_model, thread float3& m_r_vertex, thread float3& m_r_normal, thread float3& m_r_tangent, thread float3& m_r_binormal, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_wet_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_deform_height, texture2d<float> m_ground_ripple_map)
{
    uint param = 1u;
    bool _2143 = !(!sc_region_off(param));
    bool _2152;
    if (!_2143)
    {
        _2152 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _2152 = _2143;
    }
    if (_2152)
    {
        return;
    }
    float3 m_w = (m_p_model * float4(m_r_vertex, 1.0)).xyz;
    float4x4 m_to_model = spvInverse4x4(m_p_model);
    if (false)
    {
        float2 param_1 = m_w.xz;
        float m_e = fast::max(mix(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[3u], ((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[3u], m_ground_deform_near_weight(param_1, global_shader_uniforms, material)), 0.001000000047497451305389404296875);
        float2 param_2 = m_w.xz + float2(m_e, 0.0);
        float2 param_3 = m_w.xz - float2(m_e, 0.0);
        float2 param_4 = m_w.xz + float2(0.0, m_e);
        float2 param_5 = m_w.xz - float2(0.0, m_e);
        float2 m_slope = float2(m_ground_deform_top(param_2, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height) - m_ground_deform_top(param_3, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height), m_ground_deform_top(param_4, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height) - m_ground_deform_top(param_5, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height)) / float2(2.0 * m_e);
        float2 param_6 = m_w.xz;
        float2 param_7 = m_w.xz;
        m_w.y = m_ground_deform_top(param_6, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height) - (0.0500000007450580596923828125 * (1.0 - m_ground_deform_lowered(param_7, global_shader_uniforms, material)));
        uint param_8 = 1u;
        bool _2237 = !sc_region_off(param_8);
        bool _2245;
        if (_2237)
        {
            _2245 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
        }
        else
        {
            _2245 = _2237;
        }
        if (_2245)
        {
            float m_er = fast::max(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u], 0.001000000047497451305389404296875);
            float2 param_9 = m_w.xz;
            m_w.y += m_ground_ripple(param_9, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map);
            float2 param_10 = m_w.xz + float2(m_er, 0.0);
            float2 param_11 = m_w.xz - float2(m_er, 0.0);
            float2 param_12 = m_w.xz + float2(0.0, m_er);
            float2 param_13 = m_w.xz - float2(0.0, m_er);
            m_slope += (float2(m_ground_ripple(param_10, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map) - m_ground_ripple(param_11, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map), m_ground_ripple(param_12, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map) - m_ground_ripple(param_13, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map)) / float2(2.0 * m_er));
        }
        float3x3 m_n_to_model = transpose(float3x3(m_p_model[0].xyz, m_p_model[1].xyz, m_p_model[2].xyz));
        m_r_normal = fast::normalize(m_n_to_model * fast::normalize(float3(-m_slope.x, 1.0, -m_slope.y)));
        m_r_tangent = fast::normalize(m_n_to_model * fast::normalize(float3(1.0, m_slope.x, 0.0)));
        m_r_binormal = fast::normalize(m_n_to_model * fast::normalize(float3(0.0, m_slope.y, 1.0)));
    }
    else
    {
        float2 param_14 = m_w.xz;
        m_w.y -= (((device float*)&global_shader_uniforms.data[material.m_ground_deform_skirt])[0u] * m_ground_deform_lowered(param_14, global_shader_uniforms, material));
    }
    m_r_vertex = (m_to_model * float4(m_w, 1.0)).xyz;
}

static inline __attribute__((always_inline))
float4 m_tm_cl_node(thread const float2& m_g, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_land_n)
{
    int2 m_i = clamp(int2(m_g - global_shader_uniforms.data[material.m_ground_deform_land_rect].xy), int2(0), max((int2(global_shader_uniforms.data[material.m_ground_deform_land_rect].zw) - int2(1)), int2(0)));
    return m_ground_deform_land_n.read(uint2(m_i), 0);
}

static inline __attribute__((always_inline))
float3 m_tm_cl_unit(thread const float2& m_v)
{
    return float3(m_v.x, sqrt(fast::max(1.0 - dot(m_v, m_v), 0.0)), m_v.y);
}

static inline __attribute__((always_inline))
float3 m_tm_cl_land_n(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_land_n)
{
    float2 m_f = (m_xz - global_shader_uniforms.data[material.m_terrain_cliff_relief].zw) / float2(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u]);
    float2 m_g = floor(m_f);
    float2 m_u = m_f - m_g;
    float2 param = m_g;
    float2 param_1 = m_tm_cl_node(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).xy;
    float2 param_2 = m_g + float2(1.0, 0.0);
    float2 param_3 = m_tm_cl_node(param_2, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).xy;
    float3 m_a = mix(m_tm_cl_unit(param_1), m_tm_cl_unit(param_3), float3(m_u.x));
    float2 param_4 = m_g + float2(0.0, 1.0);
    float2 param_5 = m_tm_cl_node(param_4, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).xy;
    float2 param_6 = m_g + float2(1.0);
    float2 param_7 = m_tm_cl_node(param_6, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).xy;
    float3 m_b = mix(m_tm_cl_unit(param_5), m_tm_cl_unit(param_7), float3(m_u.x));
    return fast::normalize(mix(m_a, m_b, float3(m_u.y)));
}

static inline __attribute__((always_inline))
float3 m_tm_cl_land_cn(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_land_n)
{
    float2 m_f = (m_xz - global_shader_uniforms.data[material.m_terrain_cliff_relief].zw) / float2(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u]);
    float2 m_g = floor(m_f);
    float2 m_u = m_f - m_g;
    float2 param = m_g;
    float2 param_1 = m_tm_cl_node(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).zw;
    float2 param_2 = m_g + float2(1.0, 0.0);
    float2 param_3 = m_tm_cl_node(param_2, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).zw;
    float3 m_a = mix(m_tm_cl_unit(param_1), m_tm_cl_unit(param_3), float3(m_u.x));
    float2 param_4 = m_g + float2(0.0, 1.0);
    float2 param_5 = m_tm_cl_node(param_4, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).zw;
    float2 param_6 = m_g + float2(1.0);
    float2 param_7 = m_tm_cl_node(param_6, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n).zw;
    float3 m_b = mix(m_tm_cl_unit(param_5), m_tm_cl_unit(param_7), float3(m_u.x));
    return fast::normalize(mix(m_a, m_b, float3(m_u.y)));
}

static inline __attribute__((always_inline))
float2 m_tm_cl_weights(thread const float3& m_n)
{
    float m_wt = 1.0 - fast::clamp((m_n.y - 0.4699999988079071044921875) / 0.1699999868869781494140625, 0.0, 1.0);
    float m_wb = 1.0 - fast::clamp((m_n.y - 0.64300000667572021484375) / 0.122999966144561767578125, 0.0, 1.0);
    m_wt = (m_wt * m_wt) * (3.0 - (2.0 * m_wt));
    m_wb = ((m_wb * m_wb) * (3.0 - (2.0 * m_wb))) * (1.0 - m_wt);
    return float2(m_wt, m_wb);
}

static inline __attribute__((always_inline))
float2 m_tm_cl_weights_at(thread const float2& m_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_land_n, texture2d<float> m_terrain_stand_map, sampler SAMPLER_LINEAR_REPEAT)
{
    float3 param = float3(m_xz.x, 0.0, m_xz.y);
    float m_unturned = m_tm_unturned(param, global_shader_uniforms, material, m_terrain_stand_map, SAMPLER_LINEAR_REPEAT);
    float m_r = 2.625 * fast::max(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u], ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[0u]);
    if (m_r < (0.25 * ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u]))
    {
        float2 param_1 = m_xz;
        float3 param_2 = m_tm_cl_land_n(param_1, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n);
        return m_tm_cl_weights(param_2) * m_unturned;
    }
    float2 m_w = float2(0.0);
    for (int m_j = 0; m_j < 3; m_j++)
    {
        for (int m_i = 0; m_i < 3; m_i++)
        {
            float m_t = (2.0 - abs(float(m_i) - 1.0)) * (2.0 - abs(float(m_j) - 1.0));
            float2 param_3 = m_xz + ((float2(float(m_i) - 1.0, float(m_j) - 1.0) * 2.0) * m_r);
            float3 param_4 = m_tm_cl_land_n(param_3, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n);
            m_w += (m_tm_cl_weights(param_4) * m_t);
        }
    }
    return m_w * (m_unturned / 16.0);
}

static inline __attribute__((always_inline))
float m_tm_cl_hash(thread const int& m_a, thread const int& m_b, thread const int& m_c)
{
    uint m_h = ((uint(m_a) * 2376512323u) ^ (uint(m_b) * 3625334849u)) ^ (uint(m_c) * 3407524639u);
    m_h ^= (m_h >> 13u);
    m_h *= 1540483477u;
    m_h ^= (m_h >> 15u);
    return float(m_h & 16777215u) / 16777215.0;
}

static inline __attribute__((always_inline))
float m_tm_cl_noise(thread const float3& m_p)
{
    float3 m_i = floor(m_p);
    float3 m_f = m_p - m_i;
    m_f = (m_f * m_f) * (float3(3.0) - (m_f * 2.0));
    int3 m_q = int3(m_i) + int3(0, 0, 7919);
    float m_r = 0.0;
    for (int m_k = 0; m_k < 8; m_k++)
    {
        int3 m_o = int3(m_k, m_k >> 1, m_k >> 2) & int3(1);
        float3 m_w = mix(float3(1.0) - m_f, m_f, float3(m_o));
        int param = m_q.x + m_o.x;
        int param_1 = m_q.y + m_o.y;
        int param_2 = m_q.z + m_o.z;
        m_r += (m_tm_cl_hash(param, param_1, param_2) * ((m_w.x * m_w.y) * m_w.z));
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_tm_cl_proud(thread const float3& m_p, thread const int& m_b)
{
    int param = m_b;
    int param_1 = 11;
    int param_2 = 3;
    float m_hard = m_tm_cl_hash(param, param_1, param_2);
    float _2961;
    if (m_hard > 0.75)
    {
        _2961 = 0.60000002384185791015625 + ((1.39999997615814208984375 * (m_hard - 0.75)) * 4.0);
    }
    else
    {
        _2961 = (m_hard - 0.4000000059604644775390625) * 0.89999997615814208984375;
    }
    float m_base = _2961;
    float3 param_3 = float3(m_p.x * 0.0599999986588954925537109375, float(m_b) * 1.37000000476837158203125, m_p.z * 0.0599999986588954925537109375);
    float m_run = m_tm_cl_noise(param_3);
    return (m_base * smoothstep(0.4000000059604644775390625, 0.699999988079071044921875, m_run)) * (0.60000002384185791015625 + (0.800000011920928955078125 * m_run));
}

static inline __attribute__((always_inline))
float m_tm_cl_joint(thread const float3& m_p, thread const int& m_b)
{
    int param = m_b;
    int param_1 = 5;
    int param_2 = 1;
    float m_u = ((m_p.x * 0.800000011920928955078125) + (m_p.z * 0.60000002384185791015625)) + (m_tm_cl_hash(param, param_1, param_2) * 4.5);
    int m_jb = int(floor(m_u / 4.5));
    float m_fu = m_u - (float(m_jb) * 4.5);
    int param_3 = m_b;
    int param_4 = m_jb;
    int param_5 = 9;
    float m_j0 = m_tm_cl_hash(param_3, param_4, param_5) - 0.5;
    int param_6 = m_b;
    int param_7 = m_jb + 1;
    int param_8 = 9;
    float m_j1 = m_tm_cl_hash(param_6, param_7, param_8) - 0.5;
    float m_tu = fast::clamp((m_fu - 3.0) / 1.5, 0.0, 1.0);
    return 1.2000000476837158203125 * mix(m_j0, m_j1, (m_tu * m_tu) * (3.0 - (2.0 * m_tu)));
}

static inline __attribute__((always_inline))
float m_tm_cl_beds(thread const float3& m_p, thread const float& m_p_steep, thread const float& m_p_relief, thread int& m_r_bed)
{
    float3 param = m_p * 0.0500000007450580596923828125;
    float3 param_1 = (m_p * 0.0130000002682209014892578125) + float3(5.0, 0.0, 2.0);
    float m_yb = (m_p.y + ((m_tm_cl_noise(param) - 0.5) * 4.0)) + ((m_tm_cl_noise(param_1) - 0.5) * 10.0);
    int m_unit = int(floor(m_yb / 12.0));
    float m_fu0 = m_yb - (float(m_unit) * 12.0);
    int param_2 = m_unit;
    int param_3 = 21;
    int param_4 = 4;
    int m_nb = 1 + int(m_tm_cl_hash(param_2, param_3, param_4) * 4.999000072479248046875);
    float m_wsum = 0.0;
    spvUnsafeArray<float, 5> m_wb;
    float _3059;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        if (m_i < m_nb)
        {
            int param_5 = m_unit;
            int param_6 = m_i;
            int param_7 = 17;
            int param_8 = m_unit;
            int param_9 = m_i;
            int param_10 = 19;
            _3059 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _3059 = 0.0;
        }
        m_wb[m_i] = _3059;
        m_wsum += m_wb[m_i];
    }
    int m_bi = m_nb - 1;
    float m_lo = 0.0;
    float m_T = 12.0;
    float m_acc = 0.0;
    bool m_found = false;
    for (int m_i_1 = 0; m_i_1 < 5; m_i_1++)
    {
        if ((m_i_1 < m_nb) && (!m_found))
        {
            float m_th = (12.0 * m_wb[m_i_1]) / m_wsum;
            bool _3126 = m_fu0 < (m_acc + m_th);
            bool _3134;
            if (!_3126)
            {
                _3134 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _3134 = _3126;
            }
            if (_3134)
            {
                m_bi = m_i_1;
                m_T = m_th;
                m_lo = m_acc;
                m_found = true;
            }
            m_acc += m_th;
        }
    }
    int m_bed = (m_unit * 8) + m_bi;
    int _3156;
    if ((m_bi + 1) < m_nb)
    {
        _3156 = m_bed + 1;
    }
    else
    {
        _3156 = (m_unit + 1) * 8;
    }
    int m_bed_up = _3156;
    int m_bed_dn = m_bed - 1;
    float m_T_dn = 0.0;
    if (m_bi > 0)
    {
        m_T_dn = (12.0 * m_wb[m_bi - 1]) / m_wsum;
    }
    else
    {
        int param_11 = m_unit - 1;
        int param_12 = 21;
        int param_13 = 4;
        int m_nb_dn = 1 + int(m_tm_cl_hash(param_11, param_12, param_13) * 4.999000072479248046875);
        float m_ws_dn = 0.0;
        float m_wl = 0.0;
        for (int m_i_2 = 0; m_i_2 < 5; m_i_2++)
        {
            if (m_i_2 < m_nb_dn)
            {
                int param_14 = m_unit - 1;
                int param_15 = m_i_2;
                int param_16 = 17;
                int param_17 = m_unit - 1;
                int param_18 = m_i_2;
                int param_19 = 19;
                m_wl = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_14, param_15, param_16) + m_tm_cl_hash(param_17, param_18, param_19)) - 1.0)) * 1.7000000476837158203125);
                m_ws_dn += m_wl;
            }
        }
        m_bed_dn = (((m_unit - 1) * 8) + m_nb_dn) - 1;
        m_T_dn = (12.0 * m_wl) / m_ws_dn;
    }
    float m_fy = m_fu0 - m_lo;
    float3 param_20 = m_p;
    int param_21 = m_bed_dn;
    float3 param_22 = m_p;
    int param_23 = m_bed_dn;
    float m_a_dn = m_tm_cl_proud(param_20, param_21) + m_tm_cl_joint(param_22, param_23);
    float3 param_24 = m_p;
    int param_25 = m_bed;
    float3 param_26 = m_p;
    int param_27 = m_bed;
    float m_a0 = m_tm_cl_proud(param_24, param_25) + m_tm_cl_joint(param_26, param_27);
    float3 param_28 = m_p;
    int param_29 = m_bed_up;
    float3 param_30 = m_p;
    int param_31 = m_bed_up;
    float m_a1 = m_tm_cl_proud(param_28, param_29) + m_tm_cl_joint(param_30, param_31);
    float m_steep = fast::min(m_p_steep, 6.0 * fast::max(m_p_relief, 0.0));
    float m_o = m_a0;
    float m_d = m_a0 - m_a_dn;
    float m_req = fast::max(fast::min(1.5, fast::max(0.60000002384185791015625, m_T_dn * 0.5)), fast::max(1.2000000476837158203125 * abs(m_d), (2.599999904632568359375 * m_steep) * abs(m_d)));
    float m_lo_dn = fast::min(m_T_dn, m_req);
    float m_up_dn = m_req - m_lo_dn;
    if (m_up_dn > 0.0)
    {
        float m_carry = m_a_dn + (m_d * (m_lo_dn / m_req));
        float m_lip_up = fast::min(m_up_dn, m_T * 0.89999997615814208984375);
        float m_tb = fast::clamp(m_fy / m_lip_up, 0.0, 1.0);
        m_o = mix(m_carry, m_a0, (m_tb * m_tb) * (3.0 - (2.0 * m_tb)));
    }
    float m_d_1 = m_a1 - m_a0;
    float m_req_1 = fast::max(fast::min(1.5, fast::max(0.60000002384185791015625, m_T * 0.5)), fast::max(1.2000000476837158203125 * abs(m_d_1), (2.599999904632568359375 * m_steep) * abs(m_d_1)));
    float m_lip = fast::min(m_T, m_req_1);
    float _3375;
    if (m_req_1 > m_lip)
    {
        _3375 = m_a0 + (m_d_1 * (m_lip / m_req_1));
    }
    else
    {
        _3375 = m_a1;
    }
    float m_target = _3375;
    float m_ty = fast::clamp((m_fy - (m_T - m_lip)) / m_lip, 0.0, 1.0);
    m_o = mix(m_o, m_target, (m_ty * m_ty) * (3.0 - (2.0 * m_ty)));
    m_r_bed = m_bed;
    return m_o;
}

static inline __attribute__((always_inline))
float m_tm_cl_offset_nj(thread const float3& m_p, thread const float& m_steep, thread const float& m_k)
{
    float3 param = m_p;
    float param_1 = m_steep;
    float param_2 = m_k;
    int param_3;
    float _3420 = m_tm_cl_beds(param, param_1, param_2, param_3);
    int m_bed = param_3;
    float m_o = _3420;
    float3 m_pf = float3(m_p.x, m_p.y * 0.25, m_p.z);
    float m_fl = smoothstep(0.25, 0.699999988079071044921875, fast::min(m_steep, 6.0 * fast::max(m_k, 0.0)));
    float3 param_4 = m_p * 0.699999988079071044921875;
    float3 param_5 = (m_p * 2.099999904632568359375) + float3(3.0, 1.0, 7.0);
    float3 param_6 = m_pf * 0.699999988079071044921875;
    float3 param_7 = (m_pf * 2.099999904632568359375) + float3(3.0, 1.0, 7.0);
    m_o += mix((0.5 * (m_tm_cl_noise(param_4) - 0.5)) + (0.20000000298023223876953125 * (m_tm_cl_noise(param_5) - 0.5)), (0.5 * (m_tm_cl_noise(param_6) - 0.5)) + (0.20000000298023223876953125 * (m_tm_cl_noise(param_7) - 0.5)), m_fl);
    return m_o;
}

static inline __attribute__((always_inline))
float m_tm_bk_offset(thread const float3& m_p)
{
    float3 param = (m_p * 0.070000000298023223876953125) + float3(11.0, 3.0, 5.0);
    float m_yb = m_p.y + ((m_tm_cl_noise(param) - 0.5) * 6.0);
    int m_unit = int(floor(m_yb / 6.0));
    float m_t = (m_yb / 6.0) - float(m_unit);
    int param_1 = m_unit;
    int param_2 = 31;
    int param_3 = 7;
    float m_strength = 0.4000000059604644775390625 + (0.60000002384185791015625 * m_tm_cl_hash(param_1, param_2, param_3));
    float3 param_4 = float3(m_p.x * 0.0900000035762786865234375, float(m_unit) * 1.71000003814697265625, m_p.z * 0.0900000035762786865234375);
    float m_run = m_tm_cl_noise(param_4);
    float m_amp = m_strength * smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_run);
    float m_tl = (m_t - 0.25) / 0.17000000178813934326171875;
    float m_ts = (m_t - 0.7799999713897705078125) / 0.119999997317790985107421875;
    float m_ends = smoothstep(0.0, 0.100000001490116119384765625, m_t) * (1.0 - smoothstep(0.89999997615814208984375, 1.0, m_t));
    float m_o = (m_amp * ((0.89999997615814208984375 * exp((-m_tl) * m_tl)) - exp((-m_ts) * m_ts))) * m_ends;
    float3 param_5 = (m_p * 0.3499999940395355224609375) + float3(2.0, 9.0, 4.0);
    float3 param_6 = (m_p * 1.10000002384185791015625) + float3(7.0, 2.0, 8.0);
    m_o += ((0.3499999940395355224609375 * (m_tm_cl_noise(param_5) - 0.5)) + (0.1500000059604644775390625 * (m_tm_cl_noise(param_6) - 0.5)));
    return m_o;
}

static inline __attribute__((always_inline))
float2 m_tm_cl_scale(thread const float3& m_p, thread const float2& m_k, thread float& m_tn, thread const float3& m_m, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    m_tn = fast::min(m_tn, 6.0);
    float3 m_st = (m_m * (0.4000000059604644775390625 / fast::max(m_tn, 0.100000001490116119384765625))) - float3(0.0, 0.4000000059604644775390625, 0.0);
    float m_pc = 0.0;
    float m_pb = 0.0;
    float2 m_g = float2(0.0);
    float _4012;
    float _4036;
    for (int m_i = -5; m_i <= 5; m_i++)
    {
        float3 m_q = m_p + (m_st * float(m_i));
        if (m_k.x > 0.0)
        {
            float3 param = m_q;
            float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            _4012 = m_tm_cl_offset_nj(param, param_1, param_2);
        }
        else
        {
            _4012 = 0.0;
        }
        float m_oc = _4012;
        if (m_k.y > 0.0)
        {
            float3 param_3 = m_q;
            _4036 = m_tm_bk_offset(param_3);
        }
        else
        {
            _4036 = 0.0;
        }
        float m_ob = _4036;
        if (m_i > (-5))
        {
            m_g = fast::max(m_g, (fast::max(float2(m_pc - m_oc, m_pb - m_ob), float2(0.0)) / float2(0.4000000059604644775390625)) * (1.0 - (abs(float(m_i) - 0.5) / 5.5)));
        }
        m_pc = m_oc;
        m_pb = m_ob;
    }
    return fast::min(m_k, float2(0.800000011920928955078125, 0.60000002384185791015625) / fast::max(m_g * m_tn, float2(9.9999997473787516355514526367188e-05)));
}

static inline __attribute__((always_inline))
float m_tm_cl_joint_amp(thread const int& m_blk, thread const int& m_col)
{
    int param = m_blk;
    int param_1 = m_col;
    int param_2 = 71;
    float m_h = m_tm_cl_hash(param, param_1, param_2);
    int param_3 = m_blk;
    int param_4 = m_col;
    int param_5 = 73;
    float m_on = (m_tm_cl_hash(param_3, param_4, param_5) > 0.300000011920928955078125) ? 1.0 : 0.25;
    return (0.25 + ((0.60000002384185791015625 * m_h) * m_h)) * m_on;
}

static inline __attribute__((always_inline))
float m_tm_cl_joints(thread const float3& m_p, thread const float& m_steep)
{
    float3 param = (m_p * 0.1500000059604644775390625) + float3(4.0);
    float m_sd = (((m_p.y + (0.100000001490116119384765625 * m_p.x)) - (0.070000000298023223876953125 * m_p.z)) / 2.400000095367431640625) + (0.3499999940395355224609375 * (m_tm_cl_noise(param) - 0.5));
    float3 param_1 = (m_p * 0.20000000298023223876953125) + float3(9.0, 2.0, 6.0);
    float m_sj = (((0.7990000247955322265625 * m_p.x) + (0.6019999980926513671875 * m_p.z)) / 2.599999904632568359375) + (0.300000011920928955078125 * (m_tm_cl_noise(param_1) - 0.5));
    int m_cd = int(floor(m_sd));
    float m_fr = m_sd - float(m_cd);
    int param_2 = m_cd;
    int param_3 = 61;
    int param_4 = 5;
    float m_b = 0.300000011920928955078125 + (0.4000000059604644775390625 * m_tm_cl_hash(param_2, param_3, param_4));
    int m_blk = m_cd * 2;
    float m_f = m_fr;
    float m_T = 2.400000095367431640625;
    int param_5 = m_cd;
    int param_6 = 67;
    int param_7 = 5;
    if (m_tm_cl_hash(param_5, param_6, param_7) > 0.449999988079071044921875)
    {
        if (m_fr < m_b)
        {
            m_f = m_fr / m_b;
            m_T = m_b * 2.400000095367431640625;
        }
        else
        {
            m_f = (m_fr - m_b) / (1.0 - m_b);
            m_T = (1.0 - m_b) * 2.400000095367431640625;
            m_blk++;
        }
    }
    int m_cj = int(floor(m_sj));
    float m_gj = m_sj - float(m_cj);
    float m_dist = fast::min(m_gj, 1.0 - m_gj) * 2.599999904632568359375;
    float m_seam = 0.5 * (1.0 - smoothstep(0.0, 0.60000002384185791015625, m_dist));
    int _2737;
    if (m_gj < 0.5)
    {
        _2737 = m_cj - 1;
    }
    else
    {
        _2737 = m_cj + 1;
    }
    int m_cn = _2737;
    float m_st = fast::max(m_steep, 0.0500000007450580596923828125);
    int param_8 = m_blk;
    int param_9 = m_cj;
    int param_10 = m_blk;
    int param_11 = m_cn;
    float m_A = fast::min(mix(m_tm_cl_joint_amp(param_8, param_9), m_tm_cl_joint_amp(param_10, param_11), m_seam), (0.75 * m_T) / m_st);
    bool _2770 = m_blk == (m_cd * 2);
    bool _2779;
    if (_2770)
    {
        int param_12 = m_cd;
        int param_13 = 67;
        int param_14 = 5;
        _2779 = m_tm_cl_hash(param_12, param_13, param_14) > 0.449999988079071044921875;
    }
    else
    {
        _2779 = _2770;
    }
    int m_blk_up;
    float m_T_up;
    if (_2779)
    {
        m_blk_up = m_blk + 1;
        m_T_up = (1.0 - m_b) * 2.400000095367431640625;
    }
    else
    {
        int param_15 = m_cd + 1;
        int param_16 = 61;
        int param_17 = 5;
        float m_b_up = 0.300000011920928955078125 + (0.4000000059604644775390625 * m_tm_cl_hash(param_15, param_16, param_17));
        m_blk_up = (m_cd + 1) * 2;
        int param_18 = m_cd + 1;
        int param_19 = 67;
        int param_20 = 5;
        float _2809;
        if (m_tm_cl_hash(param_18, param_19, param_20) > 0.449999988079071044921875)
        {
            _2809 = m_b_up * 2.400000095367431640625;
        }
        else
        {
            _2809 = 2.400000095367431640625;
        }
        m_T_up = _2809;
    }
    int param_21 = m_blk_up;
    int param_22 = m_cj;
    int param_23 = m_blk_up;
    int param_24 = m_cn;
    float m_A_up = fast::min(mix(m_tm_cl_joint_amp(param_21, param_22), m_tm_cl_joint_amp(param_23, param_24), m_seam), (0.75 * m_T_up) / m_st);
    float m_r = fast::min(fast::max(0.60000002384185791015625, 0.60000002384185791015625 * (m_A + m_A_up)), 0.449999988079071044921875 * m_T);
    float m_u = m_f * m_T;
    if (m_u <= (m_T - m_r))
    {
        return m_A * (m_f - 0.5);
    }
    float m_t = (m_u - (m_T - m_r)) / m_r;
    return mix(m_A * (((m_T - m_r) / m_T) - 0.5), (-0.5) * m_A_up, (m_t * m_t) * (3.0 - (2.0 * m_t)));
}

static inline __attribute__((always_inline))
float m_tm_cl_disp(thread const float3& m_p, thread const float3& m_k, thread const float& m_tn, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _3478;
    if (m_k.x > 0.0)
    {
        float3 param = m_p;
        float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
        _3478 = m_k.x * m_tm_cl_offset_nj(param, param_1, param_2);
    }
    else
    {
        _3478 = 0.0;
    }
    float _3504;
    if (m_k.y > 0.0)
    {
        float3 param_3 = m_p;
        _3504 = m_k.y * m_tm_bk_offset(param_3);
    }
    else
    {
        _3504 = 0.0;
    }
    float _3519;
    if (m_k.z > 0.0)
    {
        float3 param_4 = m_p;
        float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _3519 = m_k.z * m_tm_cl_joints(param_4, param_5);
    }
    else
    {
        _3519 = 0.0;
    }
    return (_3478 + _3504) + _3519;
}

static inline __attribute__((always_inline))
float3 m_tm_cl_frame_normal(thread const float3& m_du, thread const float3& m_dv, thread const float3& m_nb)
{
    float3 m_nn = cross(m_dv, m_du);
    float m_l2 = dot(m_nn, m_nn);
    if (m_l2 <= 9.9999999600419720025001879548654e-13)
    {
        return m_nb;
    }
    m_nn *= rsqrt(m_l2);
    float m_cn = dot(m_nn, m_nb);
    float3 _3743;
    if (m_cn < 0.3499999940395355224609375)
    {
        _3743 = fast::normalize(mix(m_nb, m_nn, float3(smoothstep(0.0, 0.3499999940395355224609375, m_cn))));
    }
    else
    {
        _3743 = m_nn;
    }
    return _3743;
}

static inline __attribute__((always_inline))
float3 m_tm_cl_normals(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k0, thread const float& m_e0, thread const bool& m_both, thread const float3& m_k, thread const float& m_e, thread float3& m_r_n0, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 m_t1 = cross(m_nb, float3(0.0, 1.0, 0.0));
    float3 _3773;
    if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
    {
        _3773 = fast::normalize(m_t1);
    }
    else
    {
        _3773 = float3(1.0, 0.0, 0.0);
    }
    m_t1 = _3773;
    float3 m_t2 = cross(m_t1, m_nb);
    float m_tn = length(m_nb.xz) / fast::max(m_nb.y, 0.001000000047497451305389404296875);
    float3 m_du0 = float3(0.0);
    float3 m_dv0 = float3(0.0);
    float3 m_du = float3(0.0);
    float3 m_dv = float3(0.0);
    int _3800 = m_both ? 0 : 4;
    float3 _3820;
    float3 _3831;
    float3 _3842;
    float3 _3878;
    float3 _3885;
    float3 _3896;
    float3 _3903;
    for (int m_i = _3800; m_i < 8; m_i++)
    {
        int m_j = m_i & 3;
        float m_ej = (m_i < 4) ? m_e0 : m_e;
        if (m_j == 0)
        {
            _3820 = m_p + (m_t1 * m_ej);
        }
        else
        {
            if (m_j == 1)
            {
                _3831 = m_p - (m_t1 * m_ej);
            }
            else
            {
                if (m_j == 2)
                {
                    _3842 = m_p + (m_t2 * m_ej);
                }
                else
                {
                    _3842 = m_p - (m_t2 * m_ej);
                }
                _3831 = _3842;
            }
            _3820 = _3831;
        }
        float3 m_q = _3820;
        float3 param = m_q;
        float3 param_1 = (m_i < 4) ? m_k0 : m_k;
        float param_2 = m_tn;
        float3 m_tp = m_q + (m_m * m_tm_cl_disp(param, param_1, param_2, global_shader_uniforms, material));
        if (m_j == 0)
        {
            _3878 = m_tp;
        }
        else
        {
            if (m_j == 1)
            {
                _3885 = -m_tp;
            }
            else
            {
                _3885 = float3(0.0);
            }
            _3878 = _3885;
        }
        float3 m_a = _3878;
        if (m_j == 2)
        {
            _3896 = m_tp;
        }
        else
        {
            if (m_j == 3)
            {
                _3903 = -m_tp;
            }
            else
            {
                _3903 = float3(0.0);
            }
            _3896 = _3903;
        }
        float3 m_b = _3896;
        m_du0 += ((m_i < 4) ? m_a : float3(0.0));
        m_dv0 += ((m_i < 4) ? m_b : float3(0.0));
        m_du += ((m_i < 4) ? float3(0.0) : m_a);
        m_dv += ((m_i < 4) ? float3(0.0) : m_b);
    }
    float3 _3938;
    if (m_both)
    {
        float3 param_3 = m_du0;
        float3 param_4 = m_dv0;
        float3 param_5 = m_nb;
        _3938 = m_tm_cl_frame_normal(param_3, param_4, param_5);
    }
    else
    {
        _3938 = m_nb;
    }
    m_r_n0 = _3938;
    float3 param_6 = m_du;
    float3 param_7 = m_dv;
    float3 param_8 = m_nb;
    return m_tm_cl_frame_normal(param_6, param_7, param_8);
}

static inline __attribute__((always_inline))
float3 m_tm_cl_normal(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k, thread const float& m_e, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_nb;
    float3 param_2 = m_k;
    float param_3 = m_e;
    bool param_4 = false;
    float3 param_5 = m_k;
    float param_6 = m_e;
    float3 param_7;
    float3 _3975 = m_tm_cl_normals(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, global_shader_uniforms, material);
    float3 m_n0 = param_7;
    return _3975;
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread float3& tangent_highp, thread float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const uint& scene_flags, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread const float4& screen_position_output, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device InstanceDataBuffer& __restrict instances, constant DrawCall& draw_call, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_wet_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_deform_height, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_deform_land_n, texture2d<float> m_terrain_stand_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, const device Transforms& __restrict transforms, const device AssemblyParts& __restrict assembly_parts, thread float4& custom2_attrib, thread float4& custom3_attrib, thread float4& m_tm_cl_p, thread float4& custom0_attrib, thread float4& m_tm_cl_n, thread float4& custom1_attrib, thread float& m_tm_cl_kj, thread float3& m_tm_proj_n, thread float4& m_tm_tc_p, thread float2& m_tm_tc_g, thread float3& vertex_interp, thread float3& normal_interp, thread float3& tangent_interp, thread float3& binormal_interp, thread float4& gl_Position, thread float2& uv2_attrib)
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
        bool _5242 = sc_assembly();
        bool _5250;
        if (_5242)
        {
            _5250 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _5250 = _5242;
        }
        if (_5250)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _5262;
        if (sc_assembly())
        {
            _5262 = draw_call.assembly & 16777215u;
        }
        else
        {
            _5262 = 0u;
        }
        if (_5262 != 0u)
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
            float4 _5352;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _5352 = assembly_parts.data[o];
            }
            else
            {
                _5352 = float4(0.0);
            }
            instance_custom = _5352;
        }
        matrix = transpose(matrix);
        read_model_matrix = model_matrix * matrix;
        model_matrix = read_model_matrix;
        model_normal_matrix = model_normal_matrix * float3x3(matrix[0].xyz, matrix[1].xyz, matrix[2].xyz);
    }
    float4 uv_scale = instances.data[instance_index].uv_scale;
    if (any(uv_scale != float4(0.0)))
    {
    }
    float3 eye_offset = float3(0.0);
    float roughness_highp = 1.0;
    float4x4 read_view_matrix = transpose(float4x4(float4(in_view_matrix[0]), float4(in_view_matrix[1]), float4(in_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 modelview = read_view_matrix * model_matrix;
    float3x3 modelview_normal = float3x3(read_view_matrix[0].xyz, read_view_matrix[1].xyz, read_view_matrix[2].xyz) * model_normal_matrix;
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    float4 m_land_custom2 = false ? float4(0.0) : custom2_attrib;
    float4 m_land_custom3 = false ? float4(0.0) : custom3_attrib;
    m_tm_cl_p = false ? float4(0.0) : custom0_attrib;
    m_tm_cl_n = false ? float4(0.0) : custom1_attrib;
    m_tm_cl_kj = m_land_custom2.x;
    m_tm_proj_n = m_land_custom2.yzw;
    bool _5467;
    if (true)
    {
        _5467 = m_land_custom3.w > 0.5;
    }
    else
    {
        _5467 = true;
    }
    bool _5475;
    if (_5467)
    {
        _5475 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[2u] > 0.0;
    }
    else
    {
        _5475 = _5467;
    }
    if (_5475)
    {
        float3 m_rf_w = (read_model_matrix * float4(vertex0, 1.0)).xyz;
        float _5494;
        if ((scene_data_block.data.flags & 32768u) != 0u)
        {
            _5494 = 2.0 / (abs(projection_matrix[1].y) * read_viewport_size.y);
        }
        else
        {
            float _5510;
            if (((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[3u] > 0.5)
            {
                _5510 = 1.0 / ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[2u];
            }
            else
            {
                _5510 = distance(m_rf_w, scene_data_block.data.main_cam_inv_view_matrix[3].xyz) / ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[2u];
            }
            _5494 = _5510;
        }
        float m_rf_fp = _5494;
        float m_rf_eta = 1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_rf_fp);
        if (m_rf_eta < 1.0)
        {
            vertex0 = mix(m_land_custom3.xyz, vertex0, float3(m_rf_eta));
            normal_highp = fast::normalize(mix(custom1_attrib.xyz, normal_highp, float3(m_rf_eta)));
        }
    }
    m_tm_tc_p = float4(0.0);
    m_tm_tc_g = float2(0.0);
    bool _5560 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] > 0.0;
    bool _5566;
    if (_5560)
    {
        _5566 = m_land_custom3.w > 0.5;
    }
    else
    {
        _5566 = _5560;
    }
    bool _5575;
    if (_5566)
    {
        _5575 = dot(m_tm_cl_n.xyz, m_tm_cl_n.xyz) > 0.5;
    }
    else
    {
        _5575 = _5566;
    }
    if (_5575)
    {
        float3 m_tc_p = (read_model_matrix * float4(m_land_custom3.xyz, 1.0)).xyz;
        float3 m_tc_n = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * m_tm_cl_n.xyz);
        float2 m_tc_g = (-m_tc_n.xz) / float2(fast::max(m_tc_n.y, 0.0500000007450580596923828125));
        m_tm_tc_p = float4(m_tc_p, 1.0);
        m_tm_tc_g = m_tc_g;
        if (true)
        {
            float _5624;
            if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u] > 0.0)
            {
                _5624 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u];
            }
            else
            {
                _5624 = 1.0;
            }
            float _5637;
            if ((scene_data_block.data.flags & 32768u) != 0u)
            {
                _5637 = (2.0 / (abs(projection_matrix[1].y) * read_viewport_size.y)) * ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[2u];
            }
            else
            {
                _5637 = distance(m_tc_p, scene_data_block.data.main_cam_inv_view_matrix[3].xyz);
            }
            float m_tc_w = 2.0 * fast::max(_5624, _5637 / 64.0);
            float3 param = m_tc_p;
            float2 param_1 = m_tc_g;
            float param_2 = m_tc_w;
            float m_tc_o = m_tm_terracette(param, param_1, param_2, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_stand_map, SAMPLER_LINEAR_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map).x;
            vertex0 += (spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)) * float3(0.0, m_tc_o, 0.0));
        }
    }
    if ((!((scene_data_block.data.flags & 32768u) != 0u)) && true)
    {
        float4x4 param_3 = read_model_matrix;
        float3 param_4 = vertex0;
        float3 param_5 = normal_highp;
        float3 param_6 = tangent_highp;
        float3 param_7 = binormal_highp;
        m_ground_deform_vertex(param_3, param_4, param_5, param_6, param_7, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height, m_ground_ripple_map);
        vertex0 = param_4;
        normal_highp = param_5;
        tangent_highp = param_6;
        binormal_highp = param_7;
    }
    float3 m_gd_w = (read_model_matrix * float4(vertex0, 1.0)).xyz;
    bool _5731;
    if (false)
    {
        uint param_8 = 1u;
        bool _5722 = !sc_region_off(param_8);
        bool _5730;
        if (_5722)
        {
            _5730 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] > 0.0;
        }
        else
        {
            _5730 = _5722;
        }
        _5731 = _5730;
    }
    else
    {
        _5731 = false;
    }
    if (_5731)
    {
        float2 param_9 = m_gd_w.xz;
        float2 param_10 = m_gd_w.xz;
        m_gd_w.y = m_ground_deform_top(param_9, global_shader_uniforms, material, m_ground_wet_map, SAMPLER_LINEAR_CLAMP, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map, m_ground_deform_height) - (0.0500000007450580596923828125 * (1.0 - m_ground_deform_lowered(param_10, global_shader_uniforms, material)));
        uint param_11 = 1u;
        bool _5748 = !sc_region_off(param_11);
        bool _5756;
        if (_5748)
        {
            _5756 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
        }
        else
        {
            _5756 = _5748;
        }
        if (_5756)
        {
            float2 param_12 = m_gd_w.xz;
            m_gd_w.y += m_ground_ripple(param_12, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map);
        }
    }
    vertex0.y += (0.0 * material.m_ground_deform_serial);
    bool _5782;
    if (false)
    {
        _5782 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] > 0.0;
    }
    else
    {
        _5782 = false;
    }
    bool _5790;
    if (_5782)
    {
        _5790 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u] > 0.0;
    }
    else
    {
        _5790 = _5782;
    }
    bool _5804;
    if (_5790)
    {
        uint param_13 = 1u;
        bool _5795 = !sc_region_off(param_13);
        bool _5803;
        if (_5795)
        {
            _5803 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] > 0.0;
        }
        else
        {
            _5803 = _5795;
        }
        _5804 = _5803;
    }
    else
    {
        _5804 = _5790;
    }
    if (_5804)
    {
        float3 m_tc_p_1 = m_gd_w;
        float2 param_14 = m_tc_p_1.xz;
        float3 m_tc_n_1 = m_tm_cl_land_n(param_14, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n);
        float2 m_tc_g_1 = (-m_tc_n_1.xz) / float2(fast::max(m_tc_n_1.y, 0.0500000007450580596923828125));
        m_tm_tc_p = float4(m_tc_p_1, 1.0);
        m_tm_tc_g = m_tc_g_1;
        if (true)
        {
            float3 param_15 = m_tc_p_1;
            float2 param_16 = m_tc_g_1;
            float param_17 = 2.0 * fast::max(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[3u], 0.0500000007450580596923828125);
            float m_tc_o_1 = m_tm_terracette(param_15, param_16, param_17, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_stand_map, SAMPLER_LINEAR_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map).x;
            vertex0 += (spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)) * float3(0.0, m_tc_o_1, 0.0));
        }
    }
    bool _5866;
    if (true)
    {
        _5866 = !((scene_data_block.data.flags & 32768u) != 0u);
    }
    else
    {
        _5866 = true;
    }
    bool _5867 = _5866 && true;
    bool _5877;
    if (_5867)
    {
        _5877 = (custom0_attrib.w + custom1_attrib.w) > 0.0;
    }
    else
    {
        _5877 = _5867;
    }
    bool _5891;
    if (_5877)
    {
        uint param_18 = 1u;
        bool _5882 = !sc_region_off(param_18);
        bool _5890;
        if (_5882)
        {
            _5890 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] > 0.0;
        }
        else
        {
            _5890 = _5882;
        }
        _5891 = _5890;
    }
    else
    {
        _5891 = _5877;
    }
    if (_5891)
    {
        float2 param_19 = (read_model_matrix * float4(vertex0, 1.0)).xz;
        float m_cl_lw = m_ground_deform_lowered(param_19, global_shader_uniforms, material);
        float2 m_cl_mh = custom1_attrib.xz;
        bool _5909 = m_cl_lw > 0.0;
        bool _5916;
        if (_5909)
        {
            _5916 = dot(m_cl_mh, m_cl_mh) > 9.9999999392252902907785028219223e-09;
        }
        else
        {
            _5916 = _5909;
        }
        if (_5916)
        {
            vertex0 -= ((float3(m_cl_mh.x, 0.0, m_cl_mh.y) * rsqrt(dot(m_cl_mh, m_cl_mh))) * ((1.5 * (custom0_attrib.w + custom1_attrib.w)) * m_cl_lw));
        }
    }
    bool _5947;
    if (false)
    {
        _5947 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] > 0.0;
    }
    else
    {
        _5947 = false;
    }
    bool _5961;
    if (_5947)
    {
        uint param_20 = 1u;
        bool _5952 = !sc_region_off(param_20);
        bool _5960;
        if (_5952)
        {
            _5960 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] > 0.0;
        }
        else
        {
            _5960 = _5952;
        }
        _5961 = _5960;
    }
    else
    {
        _5961 = _5947;
    }
    if (_5961)
    {
        float3 _5965;
        if (false)
        {
            _5965 = m_gd_w;
        }
        else
        {
            _5965 = (read_model_matrix * float4(vertex0, 1.0)).xyz;
        }
        float3 m_cl_w = _5965;
        if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u] > 0.0)
        {
            float2 param_21 = m_cl_w.xz;
            m_tm_proj_n = m_tm_cl_land_cn(param_21, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n);
        }
        float3 _5996;
        if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u] > 0.0)
        {
            float2 param_22 = m_cl_w.xz;
            _5996 = m_tm_cl_land_n(param_22, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n);
        }
        else
        {
            _5996 = float3(0.0, 1.0, 0.0);
        }
        float3 m_cl_nw = _5996;
        float m_cl_ml = length(m_cl_nw.xz);
        float2 _6015;
        if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u] > 0.0)
        {
            float2 param_23 = m_cl_w.xz;
            _6015 = m_tm_cl_weights_at(param_23, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_land_n, m_terrain_stand_map, SAMPLER_LINEAR_REPEAT);
        }
        else
        {
            _6015 = float2(0.0);
        }
        float2 m_cl_wts = _6015;
        float m_cl_wt = m_cl_wts.x;
        float m_cl_wb = m_cl_wts.y;
        if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[1u] > 0.0)
        {
            m_tm_cl_n = float4(m_cl_nw, 0.0);
        }
        bool _6043 = m_cl_ml > 9.9999997473787516355514526367188e-05;
        bool _6062;
        if (_6043)
        {
            bool _6047 = m_cl_wt > 0.0;
            bool _6061;
            if (!_6047)
            {
                bool _6052 = m_cl_wb > 0.0;
                bool _6060;
                if (_6052)
                {
                    _6060 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[0u] > 0.0;
                }
                else
                {
                    _6060 = _6052;
                }
                _6061 = _6060;
            }
            else
            {
                _6061 = _6047;
            }
            _6062 = _6061;
        }
        else
        {
            _6062 = _6043;
        }
        if (_6062)
        {
            float3 m_cl_p = m_cl_w;
            float3 m_cl_m = float3(m_cl_nw.x, 0.0, m_cl_nw.z) / float3(m_cl_ml);
            float3 m_cl_k = float3(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_cl_wt, ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[0u] * m_cl_wb, ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_cl_wt);
            if (true)
            {
                float3 param_24 = m_cl_p;
                float2 param_25 = m_cl_k.xy;
                float param_26 = m_cl_ml / fast::max(m_cl_nw.y, 0.001000000047497451305389404296875);
                float3 param_27 = m_cl_m;
                float2 _6111 = m_tm_cl_scale(param_24, param_25, param_26, param_27, global_shader_uniforms, material);
                m_cl_k.x = _6111.x;
                m_cl_k.y = _6111.y;
            }
            m_tm_cl_p = float4(m_cl_p, m_cl_k.x);
            m_tm_cl_n = float4(m_cl_nw, m_cl_k.y);
            m_tm_cl_kj = m_cl_k.z;
            if (true)
            {
                float4x4 m_cl_inv = spvInverse4x4(read_model_matrix);
                float3 param_28 = m_cl_p;
                float3 param_29 = m_cl_k;
                float param_30 = m_cl_ml / fast::max(m_cl_nw.y, 0.001000000047497451305389404296875);
                vertex0 = (m_cl_inv * float4(m_cl_w + (m_cl_m * m_tm_cl_disp(param_28, param_29, param_30, global_shader_uniforms, material)), 1.0)).xyz;
                float3 param_31 = m_cl_p;
                float3 param_32 = m_cl_nw;
                float3 param_33 = m_cl_k;
                float param_34 = 0.300000011920928955078125;
                normal_highp = fast::normalize(transpose(float3x3(m_cl_inv[0].xyz, m_cl_inv[1].xyz, m_cl_inv[2].xyz)) * m_tm_cl_normal(param_31, param_32, param_33, param_34, global_shader_uniforms, material));
            }
        }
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
    float4 _6227 = float4(vertex_interp, 1.0);
    float4 _6228 = projection_matrix * _6227;
    gl_Position = _6228;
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
        float2 _6270 = uv_dest_attrib + uv_offset;
        float2 _6271 = _6270 * 2.0;
        float2 _6272 = float2(1.0);
        float2 _6273 = _6271 - _6272;
        float _6275 = _6273.x;
        gl_Position.x = _6275;
        float _6277 = _6273.y;
        gl_Position.y = _6277;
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
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_deform_height, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_deform_land_n, spvDescriptorSet3.m_terrain_stand_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), in.custom2_attrib, in.custom3_attrib, out.m_tm_cl_p, in.custom0_attrib, out.m_tm_cl_n, in.custom1_attrib, out.m_tm_cl_kj, out.m_tm_proj_n, out.m_tm_tc_p, out.m_tm_tc_g, out.vertex_interp, out.normal_interp, out.tangent_interp, out.binormal_interp, out.gl_Position, in.uv2_attrib);
    float4 screen_position = param_22;
    float3 previous_vertex_unused;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

