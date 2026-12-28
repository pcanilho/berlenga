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

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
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

struct m_TmProj
{
    float2 m_uv0;
    float2 m_uv1;
    float2 m_uv2;
    float2 m_uv3;
    float3 m_t0;
    float3 m_t1;
    float3 m_t2;
    float3 m_t3;
    float3 m_b0;
    float3 m_b1;
    float3 m_b2;
    float3 m_b3;
    float3 m_d0;
    float3 m_d1;
    float3 m_d2;
    float3 m_d3;
    float m_w0;
    float m_w1;
    float m_w2;
    float m_w3;
};

struct m_TmRdNear
{
    float3 m_q0;
    float m_reach;
    float4 m_c0;
    float4 m_c1;
    float4 m_c2;
    float4 m_c3;
};

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;
constant uint pso_sc_packed_3_tmp [[function_constant(4)]];
constant uint pso_sc_packed_3 = is_function_constant_defined(pso_sc_packed_3_tmp) ? pso_sc_packed_3_tmp : 0u;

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
    texture2d<float> m_weather_state_map [[id(19)]];
    texture2d<float> m_weather_contact_map [[id(20)]];
    texture2d<float> m_weather_frost_map [[id(21)]];
    texture2d<float> m_weather_spray_map [[id(22)]];
    texture2d<float> m_snow_map [[id(23)]];
    texture2d<float> m_snow_catch_map [[id(24)]];
    texture2d<float> m_snow_world_map [[id(25)]];
    texture2d<float> m_ground_deform_map [[id(26)]];
    texture2d<float> m_ground_deform_height [[id(27)]];
    texture2d<float> m_ground_deform_near_map [[id(28)]];
    texture2d<float> m_ground_ripple_map [[id(29)]];
    texture2d<float> m_ground_ripple_far [[id(30)]];
    texture2d<float> m_ground_wet_map [[id(31)]];
    texture2d<float> m_ground_mud_albedo [[id(32)]];
    texture2d<float> m_ground_mud_normal [[id(33)]];
    texture2d<float> m_ground_mud_roughness [[id(34)]];
    texture2d<float> m_ground_mud_height [[id(35)]];
    texture2d<float> m_ground_sand_scan_albedo [[id(36)]];
    texture2d<float> m_ground_sand_scan_normal [[id(37)]];
    texture2d<float> m_ground_sand_scan_roughness [[id(38)]];
    texture2d<float> m_ground_sand_scan_height [[id(39)]];
    texture2d<float> m_ground_beach_scan_albedo [[id(40)]];
    texture2d<float> m_ground_beach_scan_normal [[id(41)]];
    texture2d<float> m_ground_beach_scan_roughness [[id(42)]];
    texture2d<float> m_ground_beach_scan_height [[id(43)]];
    texture2d<float> m_terrain_stand_map [[id(44)]];
    texture2d<float> m_terrain_cover_map [[id(45)]];
    texture2d<float> m_rock_contact_map [[id(46)]];
    texture2d<float> m_rock_far_cover_map [[id(47)]];
    texture2d<float> m_rock_far_reach_map [[id(48)]];
    texture2d<float> m_terrain_frost_map [[id(49)]];
    texture2d<float> m_terrain_canopy_map [[id(50)]];
    texture2d<float> m_terrain_canopy_color [[id(51)]];
    texture2d<float> m_terrain_cliff_map [[id(52)]];
    texture2d<float> m_terrain_cliff_foot_map [[id(53)]];
    texture2d_array<float> m_terrain_sky_map [[id(54)]];
    texture2d<float> m_terrain_ground_albedo [[id(55)]];
    texture2d_array<float> m_terrain_sky_near_map [[id(56)]];
    texture2d<float> m_terrain_sun_horizon_map [[id(57)]];
    texture2d<float> m_terrain_sun_near_map [[id(58)]];
    texture2d<float> m_tm_gc_near [[id(59)]];
    texture2d<float> m_tm_gc_far [[id(60)]];
    texture2d<float> m_ground_deform_land_n [[id(61)]];
    texture2d<float> m_terrain_vt_atlas0 [[id(62)]];
    texture2d<float> m_terrain_vt_atlas1 [[id(63)]];
    texture2d<float> m_terrain_vt_atlas2 [[id(64)]];
    texture2d<float> m_terrain_vt_atlas3 [[id(65)]];
    texture2d<float> m_terrain_vt_atlas4 [[id(66)]];
    texture2d<float> m_terrain_vt_atlas5 [[id(67)]];
    texture2d<float> m_terrain_vt_atlas6 [[id(68)]];
    texture2d<float> m_terrain_vt_atlas7 [[id(69)]];
    texture2d<float> m_terrain_vt_side_hash [[id(70)]];
    texture2d<float> m_terrain_vt_indirection [[id(71)]];
    texture2d<float> m_terrain_vt_levels [[id(72)]];
};

constant spvUnsafeArray<float, 16> _1584 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });
constant spvUnsafeArray<float3, 3> _12005 = spvUnsafeArray<float3, 3>({ float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0) });
constant spvUnsafeArray<float, 5> _16087 = spvUnsafeArray<float, 5>({ 0.60000002384185791015625, 0.2199999988079071044921875, 0.07999999821186065673828125, 0.02999999932944774627685546875, 0.010999999940395355224609375 });
constant spvUnsafeArray<float, 5> _16157 = spvUnsafeArray<float, 5>({ 0.449999988079071044921875, 0.4000000059604644775390625, 0.3499999940395355224609375, 0.300000011920928955078125, 0.25 });
constant spvUnsafeArray<float, 3> _19405 = spvUnsafeArray<float, 3>({ 0.0350000001490116119384765625, 0.01400000043213367462158203125, 0.006000000052154064178466796875 });
constant spvUnsafeArray<float, 3> _19449 = spvUnsafeArray<float, 3>({ 0.0, 0.02999999932944774627685546875, 0.02999999932944774627685546875 });
constant spvUnsafeArray<float, 5> _25264 = spvUnsafeArray<float, 5>({ 0.0, 0.0, 0.0, 0.0, 0.0 });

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
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float m_tm_cl_kj [[user(locn15)]];
    float4 m_tm_cl_n [[user(locn16)]];
    float4 m_tm_cl_p [[user(locn17)]];
    float3 m_tm_proj_n [[user(locn18)]];
    float2 m_tm_tc_g [[user(locn19)]];
    float4 m_tm_tc_p [[user(locn20)]];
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
bool sc_camera_cutout_off()
{
    return (sc_packed_3() & 32u) != 0u;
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
bool m_camera_cutout_discard(thread const float3& m_p_world, thread const float4x4& m_p_inv_view, thread const float4x4& m_p_projection, thread const float2& m_p_frag, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    bool _1497;
    if (!false)
    {
        _1497 = !(!sc_camera_cutout_off());
    }
    else
    {
        _1497 = false;
    }
    if (_1497)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1521;
    if (m_p_projection[3].w == 1.0)
    {
        _1521 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1521 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1521;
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
    return m_w > ((_1584[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
uint m_tm_oct_pack(thread float3& m_n)
{
    m_n /= float3((abs(m_n.x) + abs(m_n.y)) + abs(m_n.z));
    float2 _16208;
    if (m_n.y >= 0.0)
    {
        _16208 = m_n.xz;
    }
    else
    {
        _16208 = (float2(1.0) - abs(m_n.zx)) * float2((m_n.x >= 0.0) ? 1.0 : (-1.0), (m_n.z >= 0.0) ? 1.0 : (-1.0));
    }
    float2 m_o = _16208;
    return pack_float_to_snorm2x16(m_o);
}

static inline __attribute__((always_inline))
bool sc_region_off(thread const uint& p_gate)
{
    return ((sc_packed_3() >> (6u + p_gate)) & 1u) != 0u;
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
    bool _6103 = any(m_uv < float2(0.0));
    bool _6110;
    if (!_6103)
    {
        _6110 = any(m_uv > float2(1.0));
    }
    else
    {
        _6110 = _6103;
    }
    if (_6110)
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
int m_ground_wet_blocks(thread const int2& m_p_ts, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int m_b = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _6352 = m_p_ts.x > m_k;
        bool _6372;
        if (_6352)
        {
            _6372 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_p_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _6372 = _6352;
        }
        if (_6372)
        {
            m_b++;
        }
    }
    return m_b;
}

static inline __attribute__((always_inline))
float4 m_ground_wet_block(thread const float2& m_p_xz, thread const float4& m_p_rect, thread const int& m_p_block, thread const int2& m_p_ts, thread const float& m_p_rows, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    float2 m_uv = (m_p_xz - m_p_rect.xy) / float2(fast::max(m_p_rect.z, 0.001000000047497451305389404296875));
    bool _6293 = m_p_rect.z <= 0.0;
    bool _6300;
    if (!_6293)
    {
        _6300 = any(m_uv < float2(0.0));
    }
    else
    {
        _6300 = _6293;
    }
    bool _6307;
    if (!_6300)
    {
        _6307 = any(m_uv > float2(1.0));
    }
    else
    {
        _6307 = _6300;
    }
    if (_6307)
    {
        return float4(0.0);
    }
    float m_v = fast::clamp(m_uv.y * m_p_rows, 0.5, m_p_rows - 0.5) + (float(m_p_block) * m_p_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_CLAMP, float2(m_uv.x, m_v / float(m_p_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float4 m_ground_crack_state(thread const float2& m_p_xz, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _16350 = !(!sc_region_off(param));
    bool _16357;
    if (!_16350)
    {
        _16357 = m_ts.x < 3;
    }
    else
    {
        _16357 = _16350;
    }
    bool _16364;
    if (!_16357)
    {
        _16364 = m_ts.y < 2;
    }
    else
    {
        _16364 = _16357;
    }
    if (_16364)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _16382 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _16399;
    if (!_16382)
    {
        _16399 = abs(m_ground_wet_map.read(uint2(int2(2, m_ts.y - 1)), 0).w - 4.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _16399 = _16382;
    }
    if (_16399)
    {
        return float4(0.0);
    }
    int m_far = int(abs(m_ground_wet_map.read(uint2(int2(1, m_ts.y - 1)), 0).w - 3.5) < 0.00999999977648258209228515625);
    int2 param_1 = m_ts;
    float2 param_2 = m_p_xz;
    float4 param_3 = m_r;
    int param_4 = 1 + m_far;
    int2 param_5 = m_ts;
    float param_6 = float((m_ts.y - 1) / m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map));
    return m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
}

static inline __attribute__((always_inline))
float4 m_ground_deposit_state(thread const float2& m_p_xz, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _6391 = !(!sc_region_off(param));
    bool _6399;
    if (!_6391)
    {
        _6399 = m_ts.x < 6;
    }
    else
    {
        _6399 = _6391;
    }
    bool _6406;
    if (!_6399)
    {
        _6406 = m_ts.y < 2;
    }
    else
    {
        _6406 = _6399;
    }
    if (_6406)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _6424 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _6442;
    if (!_6424)
    {
        _6442 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _6442 = _6424;
    }
    if (_6442)
    {
        return float4(0.0);
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _6453 = m_ts.x > 6;
    bool _6470;
    if (_6453)
    {
        _6470 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _6470 = _6453;
    }
    int m_salt = int(_6470);
    bool _6475 = m_ts.x > 7;
    bool _6492;
    if (_6475)
    {
        _6492 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _6492 = _6475;
    }
    int m_sand = int(_6492);
    float2 param_2 = m_p_xz;
    float4 param_3 = m_r;
    int param_4 = ((m_b - 1) - m_salt) - m_sand;
    int2 param_5 = m_ts;
    float param_6 = float((m_ts.y - 1) / m_b);
    return m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
}

static inline __attribute__((always_inline))
float m_ground_sand_share(thread const float2& m_p_xz, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _7162 = !(!sc_region_off(param));
    bool _7169;
    if (!_7162)
    {
        _7169 = m_ts.x < 8;
    }
    else
    {
        _7169 = _7162;
    }
    bool _7176;
    if (!_7169)
    {
        _7176 = m_ts.y < 2;
    }
    else
    {
        _7176 = _7169;
    }
    if (_7176)
    {
        return 0.0;
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _7194 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _7211;
    if (!_7194)
    {
        _7211 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _7211 = _7194;
    }
    if (_7211)
    {
        return 0.0;
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float2 param_2 = m_p_xz;
    float4 param_3 = m_r;
    int param_4 = m_b - 1;
    int2 param_5 = m_ts;
    float param_6 = float((m_ts.y - 1) / m_b);
    return fast::clamp(m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x, 0.0, 1.0);
}

static inline __attribute__((always_inline))
bool m_tm_patch_touched(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map)
{
    uint param = 1u;
    bool _16442 = !(!sc_region_off(param));
    bool _16451;
    if (!_16442)
    {
        _16451 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _16451 = _16442;
    }
    if (_16451)
    {
        return false;
    }
    float2 param_1 = m_p_xz;
    float4 m_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    bool _16462 = abs(m_d.x) > 0.006000000052154064178466796875;
    bool _16469;
    if (!_16462)
    {
        _16469 = m_d.y > 9.9999997473787516355514526367188e-06;
    }
    else
    {
        _16469 = _16462;
    }
    bool _16478;
    if (!_16469)
    {
        _16478 = abs(m_d.z - 1.0) > 0.00999999977648258209228515625;
    }
    else
    {
        _16478 = _16469;
    }
    bool _16487;
    if (!_16478)
    {
        _16487 = abs(m_d.w - 1.0) > 0.00999999977648258209228515625;
    }
    else
    {
        _16487 = _16478;
    }
    if (_16487)
    {
        return true;
    }
    float2 param_2 = m_p_xz;
    float4 m_cs = m_ground_crack_state(param_2, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _16497 = m_cs.x > 0.0;
    bool _16503;
    if (_16497)
    {
        _16503 = m_cs.y > 0.0;
    }
    else
    {
        _16503 = _16497;
    }
    bool _16512;
    if (!_16503)
    {
        float2 param_3 = m_p_xz;
        _16512 = m_ground_deposit_state(param_3, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x > 0.0;
    }
    else
    {
        _16512 = _16503;
    }
    bool _16520;
    if (!_16512)
    {
        float2 param_4 = m_p_xz;
        _16520 = m_ground_sand_share(param_4, SAMPLER_LINEAR_CLAMP, m_ground_wet_map) > 0.0;
    }
    else
    {
        _16520 = _16512;
    }
    return _16520;
}

static inline __attribute__((always_inline))
void m_tm_vt_axes(thread const int& m_p_side, thread const float3& m_p_dx, thread const float3& m_p_dy, thread float2& m_r_dx, thread float2& m_r_dy)
{
    if (m_p_side < 0)
    {
        m_r_dx = float2(m_p_dx.x, -m_p_dx.z);
        m_r_dy = float2(m_p_dy.x, -m_p_dy.z);
    }
    else
    {
        float m_sg = ((m_p_side == 0) || (m_p_side == 3)) ? (-1.0) : 1.0;
        float _20874;
        if (m_p_side < 2)
        {
            _20874 = m_p_dx.z;
        }
        else
        {
            _20874 = m_p_dx.x;
        }
        m_r_dx = float2(m_sg * _20874, m_p_dx.y);
        float _20890;
        if (m_p_side < 2)
        {
            _20890 = m_p_dy.z;
        }
        else
        {
            _20890 = m_p_dy.x;
        }
        m_r_dy = float2(m_sg * _20890, m_p_dy.y);
    }
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_key(thread const int& m_p_side, thread const int& m_p_level, thread const float3& m_p_wp, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_levels)
{
    bool _21254 = m_p_level < 0;
    bool _21266;
    if (!_21254)
    {
        _21266 = m_p_level >= (int(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[1u]) - 1);
    }
    else
    {
        _21266 = _21254;
    }
    if (_21266)
    {
        return uint2(0u);
    }
    float m_ps = m_terrain_vt_levels.read(uint2(int2(m_p_level, 0)), 0).z;
    uint m_l1 = uint(m_p_level + 1) << 28u;
    if (m_p_side < 0)
    {
        int2 m_pg = int2(floor(m_p_wp.xz / float2(m_ps)));
        uint m_x = uint(m_pg.x) & 268435455u;
        uint m_z = uint(m_pg.y) & 268435455u;
        return uint2(m_l1 | (m_x >> 4u), (m_x << 28u) | m_z);
    }
    float3 m_q = m_p_wp / float3(m_ps);
    float3 _21324;
    if (m_p_side < 2)
    {
        _21324 = m_q.zyx;
    }
    else
    {
        _21324 = m_q;
    }
    float3 m_qs = _21324;
    int3 m_pg_1 = int3(floor(m_qs));
    uint m_a = uint(m_pg_1.x) & 524287u;
    uint m_b = uint(m_pg_1.y) & 524287u;
    uint m_s = uint(m_pg_1.z) & 524287u;
    return uint2(((m_l1 | (uint(m_p_side + 1) << 25u)) | (m_a << 6u)) | (m_b >> 13u), (m_b << 19u) | m_s);
}

static inline __attribute__((always_inline))
int m_tm_vt_side_slot(thread const int& m_p_level, thread const int& m_p_side, thread const int3& m_p_page, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_side_hash)
{
    uint m_h = (((uint(m_p_page.x) * 73856093u) ^ (uint(m_p_page.y) * 19349663u)) ^ (uint(m_p_page.z) * 83492791u)) ^ (uint((m_p_level * 4) + m_p_side) * 2654435761u);
    m_h ^= (m_h >> 13u);
    m_h *= 1540483477u;
    m_h ^= (m_h >> 15u);
    float m_tag = float((m_p_level * 4) + m_p_side);
    for (int m_j = 0; m_j < 8; m_j++)
    {
        uint m_idx = (m_h + uint(m_j)) & 4095u;
        float4 m_e = m_terrain_vt_side_hash.read(uint2(int2(int(m_idx & 63u), int(m_idx >> 6u))), 0);
        if (m_e.w < 0.0)
        {
            return -1;
        }
        bool _20982 = all(m_e.xyz == float3(m_p_page));
        bool _20992;
        if (_20982)
        {
            _20992 = floor(m_e.w / 4096.0) == m_tag;
        }
        else
        {
            _20992 = _20982;
        }
        if (_20992)
        {
            return int(m_e.w - (m_tag * 4096.0));
        }
    }
    return -1;
}

static inline __attribute__((always_inline))
bool m_tm_vt_find(thread const int& m_p_side, thread const int& m_p_level, thread const float3& m_p_wp, thread float2& m_r_uv, thread float& m_r_scale, thread float& m_r_depth, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_side_hash, texture2d<float> m_terrain_vt_levels, texture2d<float> m_terrain_vt_indirection)
{
    m_r_uv = float2(0.0);
    m_r_scale = 0.0;
    m_r_depth = 0.0;
    if (m_p_level >= int(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[1u]))
    {
        return false;
    }
    float4 m_lv = m_terrain_vt_levels.read(uint2(int2(m_p_level, 0)), 0);
    float2 m_slot = float2(-1.0);
    float2 m_f = float2(0.0);
    if (m_p_side < 0)
    {
        float2 m_pg = (m_p_wp.xz - m_lv.xy) / float2(m_lv.z);
        float2 m_pf = floor(m_pg);
        int2 m_idx = int2(m_pf);
        bool _21051 = m_idx.x >= 0;
        bool _21057;
        if (_21051)
        {
            _21057 = m_idx.y >= 0;
        }
        else
        {
            _21057 = _21051;
        }
        bool _21064;
        if (_21057)
        {
            _21064 = m_idx.x < 64;
        }
        else
        {
            _21064 = _21057;
        }
        bool _21070;
        if (_21064)
        {
            _21070 = m_idx.y < 64;
        }
        else
        {
            _21070 = _21064;
        }
        if (_21070)
        {
            float4 m_e = m_terrain_vt_indirection.read(uint2(int2(m_idx.x, m_idx.y + (m_p_level * 64))), 0);
            if (m_e.z > 0.5)
            {
                m_slot = floor((m_e.xy * 255.0) + float2(0.5));
                m_f = m_pg - m_pf;
                m_f.y = 1.0 - m_f.y;
                m_r_depth = 1.0 - abs((2.0 * fract(m_p_wp.y / ((2.0 * m_lv.z) * 1.0625))) - 1.0);
            }
        }
    }
    else
    {
        float3 m_q = m_p_wp / float3(m_lv.z);
        float3 _21129;
        if (m_p_side < 2)
        {
            _21129 = m_q.zyx;
        }
        else
        {
            _21129 = m_q;
        }
        float3 m_qs = _21129;
        float3 m_pf_1 = floor(m_qs);
        int param = m_p_level;
        int param_1 = m_p_side;
        int3 param_2 = int3(m_pf_1);
        int m_sl = m_tm_vt_side_slot(param, param_1, param_2, SAMPLER_NEAREST_CLAMP, m_terrain_vt_side_hash);
        if (m_sl >= 0)
        {
            int m_pages = int(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[2u]) / 272;
            m_slot = float2(float(spvSMod(m_sl, m_pages)), float(m_sl / m_pages));
            m_f = m_qs.xy - m_pf_1.xy;
            float _21180;
            if ((m_p_side == 0) || (m_p_side == 3))
            {
                _21180 = 1.0 - m_f.x;
            }
            else
            {
                _21180 = m_f.x;
            }
            m_f.x = _21180;
            float m_b = 0.03125;
            float _21199;
            if ((m_p_side == 0) || (m_p_side == 2))
            {
                _21199 = ((m_pf_1.z + 1.0) + m_b) - m_qs.z;
            }
            else
            {
                _21199 = m_qs.z - (m_pf_1.z - m_b);
            }
            float m_d = _21199;
            m_r_depth = m_d * 0.941176474094390869140625;
        }
    }
    if (m_slot.x < 0.0)
    {
        return false;
    }
    m_r_uv = (((m_slot * 272.0) + float2(8.0)) + (m_f * 256.0)) / float2(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[2u]);
    m_r_scale = 256.0 / (m_lv.z * ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[2u]);
    return true;
}

static inline __attribute__((always_inline))
float m_tm_vt_stones_apart(thread const float& m_p_texel, constant MaterialUniforms& material)
{
    return float(m_p_texel < (0.07999999821186065673828125 * material.m_tm_rock_detail_scale));
}

static inline __attribute__((always_inline))
bool m_tm_vt_sample(thread const int& m_p_side, thread const bool& m_p_depth, thread const bool& m_p_above, thread const bool& m_p_coarser, thread const bool& m_p_any, thread const bool& m_p_retry, thread const float3& m_p_wp, thread const float3& m_p_dx, thread const float3& m_p_dy, thread float4& m_r0, thread float4& m_r1, thread float4& m_r2, thread float4& m_r3, thread uint2& m_r_key, thread int& m_r_side, thread float& m_r_bare, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_side_hash, texture2d<float> m_terrain_vt_levels, texture2d<float> m_terrain_vt_indirection, texture2d<float> m_terrain_vt_atlas0, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, texture2d<float> m_terrain_vt_atlas4, texture2d<float> m_terrain_vt_atlas1, texture2d<float> m_terrain_vt_atlas2, texture2d<float> m_terrain_vt_atlas3)
{
    m_r_bare = 0.0;
    m_r_key = uint2(0u);
    m_r_side = m_p_side;
    int param = m_p_side;
    float3 param_1 = m_p_dx;
    float3 param_2 = m_p_dy;
    float2 param_3;
    float2 param_4;
    m_tm_vt_axes(param, param_1, param_2, param_3, param_4);
    float2 m_dx = param_3;
    float2 m_dy = param_4;
    float m_la = length(m_dx);
    float m_lb = length(m_dy);
    float m_an = fast::max(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params2])[0u], 1.0);
    bool m_above = ((m_p_above && (m_p_side >= 0)) && (!m_p_any)) && (!m_p_coarser);
    int _21422;
    if (m_p_any || m_p_coarser)
    {
        _21422 = 1;
    }
    else
    {
        _21422 = int(fast::clamp(ceil(fast::max(m_la, m_lb) / fast::max(m_an * fast::min(m_la, m_lb), 9.9999999600419720025001879548654e-13)), 1.0, 5.0));
    }
    int m_taps = _21422;
    float m_fp = fast::max(fast::min(m_la, m_lb), fast::max(m_la, m_lb) / (m_an * float(m_taps)));
    float m_lf = fast::max(log2(fast::max(m_fp, 9.999999717180685365747194737196e-10) / ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[0u]), 0.0);
    int param_5 = m_p_side;
    int param_6 = int(floor(m_lf));
    float3 param_7 = m_p_wp;
    m_r_key = m_tm_vt_key(param_5, param_6, param_7, global_shader_uniforms, material, SAMPLER_NEAREST_CLAMP, m_terrain_vt_levels);
    bool m_next = ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[3u] > 1.5;
    bool m_coarser = m_p_coarser || m_p_any;
    int m_levels = int(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[1u]);
    bool m_any = m_p_any;
    int _21493;
    if (m_coarser)
    {
        _21493 = min(int(floor(m_lf)), (m_levels - 1));
    }
    else
    {
        _21493 = int(floor(m_lf));
    }
    int m_lv0 = _21493;
    int m_lv = m_lv0;
    int m_side = m_p_side;
    float m_bc = ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params2])[2u];
    float m_inv_taps = 1.0 / float(m_taps);
    float3 _21524;
    if (m_la > m_lb)
    {
        _21524 = m_p_dx * m_inv_taps;
    }
    else
    {
        _21524 = m_p_dx;
    }
    float3 m_rx = _21524;
    float3 _21537;
    if (m_la > m_lb)
    {
        _21537 = m_p_dy;
    }
    else
    {
        _21537 = m_p_dy * m_inv_taps;
    }
    float3 m_ry = _21537;
    float3 m_along = (m_la > m_lb) ? m_p_dx : m_p_dy;
    m_r3 = float4(0.0);
    m_r2 = float4(0.0);
    m_r1 = float4(0.0);
    m_r0 = float4(0.0);
    float m_why = 3.0;
    float m_why0 = 0.0;
    float m_held = 0.0;
    int m_tap = 0;
    float2 param_11;
    float2 param_12;
    float3 _21651;
    float3 _21663;
    float2 param_19;
    float param_20;
    float param_21;
    float2 param_25;
    float2 param_26;
    for (int m_it = 0; m_it < 58; m_it++)
    {
        if (m_tap >= m_taps)
        {
            bool _21573 = m_above && (m_why == 2.0);
            bool _21581;
            if (_21573)
            {
                _21581 = m_held < (0.5 * float(m_taps));
            }
            else
            {
                _21581 = _21573;
            }
            if (_21581)
            {
                m_above = false;
                m_side = -1;
                int param_8 = m_side;
                float3 param_9 = m_p_dx;
                float3 param_10 = m_p_dy;
                m_tm_vt_axes(param_8, param_9, param_10, param_11, param_12);
                m_dx = param_11;
                m_dy = param_12;
                float m_ua = length(m_dx);
                float m_ub = length(m_dy);
                m_taps = int(fast::clamp(ceil(fast::max(m_ua, m_ub) / fast::max(m_an * fast::min(m_ua, m_ub), 9.9999999600419720025001879548654e-13)), 1.0, 5.0));
                m_lf = fast::max(log2(fast::max(fast::max(fast::min(m_ua, m_ub), fast::max(m_ua, m_ub) / (m_an * float(m_taps))), 9.999999717180685365747194737196e-10) / ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[0u]), 0.0);
                m_lv0 = int(floor(m_lf));
                m_lv = m_lv0;
                int param_13 = m_side;
                int param_14 = m_lv;
                float3 param_15 = m_p_wp;
                m_r_key = m_tm_vt_key(param_13, param_14, param_15, global_shader_uniforms, material, SAMPLER_NEAREST_CLAMP, m_terrain_vt_levels);
                m_inv_taps = 1.0 / float(m_taps);
                if (m_ua > m_ub)
                {
                    _21651 = m_p_dx * m_inv_taps;
                }
                else
                {
                    _21651 = m_p_dx;
                }
                m_rx = _21651;
                if (m_ua > m_ub)
                {
                    _21663 = m_p_dy;
                }
                else
                {
                    _21663 = m_p_dy * m_inv_taps;
                }
                m_ry = _21663;
                m_along = (m_ua > m_ub) ? m_p_dx : m_p_dy;
                m_why = 3.0;
                m_held = 0.0;
                m_tap = 0;
                m_r3 = float4(0.0);
                m_r2 = float4(0.0);
                m_r1 = float4(0.0);
                m_r0 = float4(0.0);
                m_r_bare = 0.0;
                continue;
            }
            bool _21682 = (!m_p_retry) || m_any;
            bool _21691;
            if (!_21682)
            {
                _21691 = m_held >= (0.5 * float(m_taps));
            }
            else
            {
                _21691 = _21682;
            }
            if (_21691)
            {
                break;
            }
            m_any = true;
            m_coarser = true;
            m_why0 = m_why;
            m_taps = 1;
            m_tap = 0;
            m_held = 0.0;
            m_inv_taps = 1.0;
            m_rx = m_p_dx;
            m_ry = m_p_dy;
            m_r3 = float4(0.0);
            m_r2 = float4(0.0);
            m_r1 = float4(0.0);
            m_r0 = float4(0.0);
            m_r_bare = 0.0;
            m_lf = fast::max(log2(fast::max(fast::max(fast::min(m_la, m_lb), fast::max(m_la, m_lb) / m_an), 9.999999717180685365747194737196e-10) / ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[0u]), 0.0);
            m_lv0 = min(int(floor(m_lf)), (m_levels - 1));
            m_lv = m_lv0;
            m_side = m_p_side;
        }
        int param_16 = m_side;
        int param_17 = m_lv;
        float3 param_18 = m_p_wp + (m_along * (((float(m_tap) + 0.5) * m_inv_taps) - 0.5));
        bool _21744 = m_tm_vt_find(param_16, param_17, param_18, param_19, param_20, param_21, global_shader_uniforms, material, SAMPLER_NEAREST_CLAMP, m_terrain_vt_side_hash, m_terrain_vt_levels, m_terrain_vt_indirection);
        float2 m_uv = param_19;
        float m_sc = param_20;
        float m_dep = param_21;
        if (!_21744)
        {
            m_why = 1.0;
            if (!m_coarser)
            {
                bool _21759 = m_next && (m_lv == m_lv0);
                bool _21766;
                if (_21759)
                {
                    _21766 = (m_lv0 + 1) < m_levels;
                }
                else
                {
                    _21766 = _21759;
                }
                if (_21766)
                {
                    m_lv++;
                    continue;
                }
                m_lv = m_lv0;
                m_tap++;
            }
            else
            {
                if ((m_lv + 1) < m_levels)
                {
                    m_lv++;
                }
                else
                {
                    if (m_side >= 0)
                    {
                        m_side = -1;
                        m_lv = m_lv0;
                    }
                    else
                    {
                        break;
                    }
                }
            }
            continue;
        }
        int param_22 = m_side;
        float3 param_23 = m_rx;
        float3 param_24 = m_ry;
        m_tm_vt_axes(param_22, param_23, param_24, param_25, param_26);
        m_dx = param_25;
        m_dy = param_26;
        float2 m_gx = m_dx * m_sc;
        float2 m_gy = m_dy * m_sc;
        float4 m_a0 = m_terrain_vt_atlas0.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, m_uv, gradient2d(m_gx, m_gy));
        float m_cov = m_a0.w;
        if (m_cov < ((m_any && (m_side < 0)) ? 0.001000000047497451305389404296875 : 0.5))
        {
            if (m_any && (m_side >= 0))
            {
                m_side = -1;
                m_lv = m_lv0;
            }
            else
            {
                m_tap++;
                m_lv = m_coarser ? m_lv : m_lv0;
            }
            continue;
        }
        m_tap++;
        m_lv = m_coarser ? m_lv : m_lv0;
        float m_hz = 0.0;
        float4 m_d0 = m_terrain_vt_atlas4.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, m_uv, gradient2d(m_gx, m_gy));
        bool _21868 = (m_side >= 0) || m_p_depth;
        bool _21880;
        if (!_21868)
        {
            _21880 = ((m_p_side >= 0) && (!m_any)) && (!m_coarser);
        }
        else
        {
            _21880 = _21868;
        }
        if (_21880)
        {
            float m_off = abs((m_d0.z / m_cov) - m_dep);
            m_off *= 272.0;
            if ((m_off > 4.0) && (!m_any))
            {
                m_why = 2.0;
                continue;
            }
            m_hz = m_d0.w;
        }
        float2 m_n2 = m_terrain_vt_atlas1.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, m_uv, gradient2d(m_gx, m_gy)).xy;
        float4 m_a2 = m_terrain_vt_atlas2.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, m_uv, gradient2d(m_gx, m_gy));
        float4 _21922 = m_a2;
        float4 _21924 = m_a2;
        float2 _21928 = mix(_21922.zw, _21924.xy, float2(m_bc));
        m_a2.x = _21928.x;
        m_a2.y = _21928.y;
        m_r0 += float4(m_a0.xyz, m_a2.x);
        m_r1 += float4(m_n2, m_a2.y, m_cov);
        m_r2 += m_terrain_vt_atlas3.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, m_uv, gradient2d(m_gx, m_gy));
        m_r3 += float4(m_d0.xy, m_hz, 0.0);
        m_held += 1.0;
        float param_27 = 1.0 / (m_sc * ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[2u]);
        m_r_bare += m_tm_vt_stones_apart(param_27, material);
    }
    m_r_side = m_side;
    if (m_held < (0.5 * float(m_taps)))
    {
        m_r3 = float4(0.0, 0.0, 0.0, m_why);
        return false;
    }
    m_r_bare /= m_held;
    float m_k = 1.0 / m_r1.w;
    m_r0 *= m_k;
    m_r1 *= m_k;
    m_r2 *= m_k;
    m_r3 *= m_k;
    m_r3.w = m_why0;
    return true;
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
    float _13313;
    if (m_hard > 0.75)
    {
        _13313 = 0.60000002384185791015625 + ((1.39999997615814208984375 * (m_hard - 0.75)) * 4.0);
    }
    else
    {
        _13313 = (m_hard - 0.4000000059604644775390625) * 0.89999997615814208984375;
    }
    float m_base = _13313;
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
    float _13406;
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
            _13406 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _13406 = 0.0;
        }
        m_wb[m_i] = _13406;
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
            bool _13470 = m_fu0 < (m_acc + m_th);
            bool _13478;
            if (!_13470)
            {
                _13478 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _13478 = _13470;
            }
            if (_13478)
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
    int _13499;
    if ((m_bi + 1) < m_nb)
    {
        _13499 = m_bed + 1;
    }
    else
    {
        _13499 = (m_unit + 1) * 8;
    }
    int m_bed_up = _13499;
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
    float _13718;
    if (m_req_1 > m_lip)
    {
        _13718 = m_a0 + (m_d_1 * (m_lip / m_req_1));
    }
    else
    {
        _13718 = m_a1;
    }
    float m_target = _13718;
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
    float _13763 = m_tm_cl_beds(param, param_1, param_2, param_3);
    int m_bed = param_3;
    float m_o = _13763;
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
    int _13092;
    if (m_gj < 0.5)
    {
        _13092 = m_cj - 1;
    }
    else
    {
        _13092 = m_cj + 1;
    }
    int m_cn = _13092;
    float m_st = fast::max(m_steep, 0.0500000007450580596923828125);
    int param_8 = m_blk;
    int param_9 = m_cj;
    int param_10 = m_blk;
    int param_11 = m_cn;
    float m_A = fast::min(mix(m_tm_cl_joint_amp(param_8, param_9), m_tm_cl_joint_amp(param_10, param_11), m_seam), (0.75 * m_T) / m_st);
    bool _13125 = m_blk == (m_cd * 2);
    bool _13134;
    if (_13125)
    {
        int param_12 = m_cd;
        int param_13 = 67;
        int param_14 = 5;
        _13134 = m_tm_cl_hash(param_12, param_13, param_14) > 0.449999988079071044921875;
    }
    else
    {
        _13134 = _13125;
    }
    int m_blk_up;
    float m_T_up;
    if (_13134)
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
        float _13164;
        if (m_tm_cl_hash(param_18, param_19, param_20) > 0.449999988079071044921875)
        {
            _13164 = m_b_up * 2.400000095367431640625;
        }
        else
        {
            _13164 = 2.400000095367431640625;
        }
        m_T_up = _13164;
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
    float _13820;
    if (m_k.x > 0.0)
    {
        float3 param = m_p;
        float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
        _13820 = m_k.x * m_tm_cl_offset_nj(param, param_1, param_2);
    }
    else
    {
        _13820 = 0.0;
    }
    float _13847;
    if (m_k.y > 0.0)
    {
        float3 param_3 = m_p;
        _13847 = m_k.y * m_tm_bk_offset(param_3);
    }
    else
    {
        _13847 = 0.0;
    }
    float _13862;
    if (m_k.z > 0.0)
    {
        float3 param_4 = m_p;
        float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _13862 = m_k.z * m_tm_cl_joints(param_4, param_5);
    }
    else
    {
        _13862 = 0.0;
    }
    return (_13820 + _13847) + _13862;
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
    float3 _13907;
    if (m_cn < 0.3499999940395355224609375)
    {
        _13907 = fast::normalize(mix(m_nb, m_nn, float3(smoothstep(0.0, 0.3499999940395355224609375, m_cn))));
    }
    else
    {
        _13907 = m_nn;
    }
    return _13907;
}

static inline __attribute__((always_inline))
float3 m_tm_cl_normals(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k0, thread const float& m_e0, thread const bool& m_both, thread const float3& m_k, thread const float& m_e, thread float3& m_r_n0, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 m_t1 = cross(m_nb, float3(0.0, 1.0, 0.0));
    float3 _13937;
    if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
    {
        _13937 = fast::normalize(m_t1);
    }
    else
    {
        _13937 = float3(1.0, 0.0, 0.0);
    }
    m_t1 = _13937;
    float3 m_t2 = cross(m_t1, m_nb);
    float m_tn = length(m_nb.xz) / fast::max(m_nb.y, 0.001000000047497451305389404296875);
    float3 m_du0 = float3(0.0);
    float3 m_dv0 = float3(0.0);
    float3 m_du = float3(0.0);
    float3 m_dv = float3(0.0);
    int _13962 = m_both ? 0 : 4;
    float3 _13982;
    float3 _13993;
    float3 _14004;
    float3 _14040;
    float3 _14047;
    float3 _14058;
    float3 _14065;
    for (int m_i = _13962; m_i < 8; m_i++)
    {
        int m_j = m_i & 3;
        float m_ej = (m_i < 4) ? m_e0 : m_e;
        if (m_j == 0)
        {
            _13982 = m_p + (m_t1 * m_ej);
        }
        else
        {
            if (m_j == 1)
            {
                _13993 = m_p - (m_t1 * m_ej);
            }
            else
            {
                if (m_j == 2)
                {
                    _14004 = m_p + (m_t2 * m_ej);
                }
                else
                {
                    _14004 = m_p - (m_t2 * m_ej);
                }
                _13993 = _14004;
            }
            _13982 = _13993;
        }
        float3 m_q = _13982;
        float3 param = m_q;
        float3 param_1 = (m_i < 4) ? m_k0 : m_k;
        float param_2 = m_tn;
        float3 m_tp = m_q + (m_m * m_tm_cl_disp(param, param_1, param_2, global_shader_uniforms, material));
        if (m_j == 0)
        {
            _14040 = m_tp;
        }
        else
        {
            if (m_j == 1)
            {
                _14047 = -m_tp;
            }
            else
            {
                _14047 = float3(0.0);
            }
            _14040 = _14047;
        }
        float3 m_a = _14040;
        if (m_j == 2)
        {
            _14058 = m_tp;
        }
        else
        {
            if (m_j == 3)
            {
                _14065 = -m_tp;
            }
            else
            {
                _14065 = float3(0.0);
            }
            _14058 = _14065;
        }
        float3 m_b = _14058;
        m_du0 += ((m_i < 4) ? m_a : float3(0.0));
        m_dv0 += ((m_i < 4) ? m_b : float3(0.0));
        m_du += ((m_i < 4) ? float3(0.0) : m_a);
        m_dv += ((m_i < 4) ? float3(0.0) : m_b);
    }
    float3 _14100;
    if (m_both)
    {
        float3 param_3 = m_du0;
        float3 param_4 = m_dv0;
        float3 param_5 = m_nb;
        _14100 = m_tm_cl_frame_normal(param_3, param_4, param_5);
    }
    else
    {
        _14100 = m_nb;
    }
    m_r_n0 = _14100;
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
    float3 _14137 = m_tm_cl_normals(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, global_shader_uniforms, material);
    float3 m_n0 = param_7;
    return _14137;
}

static inline __attribute__((always_inline))
float3 m_tm_vt_normal(thread const float2& m_p_stored, thread const int& m_p_side)
{
    float2 m_vt_n = (m_p_stored * 2.0) - float2(1.0);
    float m_vt_nz = sqrt(fast::max(1.0 - dot(m_vt_n, m_vt_n), 0.0));
    float3 _20742;
    if (m_p_side < 0)
    {
        _20742 = float3(m_vt_n.x, m_vt_nz, m_vt_n.y);
    }
    else
    {
        float3 _20754;
        if (m_p_side < 2)
        {
            float _20759;
            if (m_p_side == 0)
            {
                _20759 = m_vt_nz;
            }
            else
            {
                _20759 = -m_vt_nz;
            }
            _20754 = float3(_20759, m_vt_n.y, m_vt_n.x);
        }
        else
        {
            float _20779;
            if (m_p_side == 2)
            {
                _20779 = m_vt_nz;
            }
            else
            {
                _20779 = -m_vt_nz;
            }
            _20754 = float3(m_vt_n.x, m_vt_n.y, _20779);
        }
        _20742 = _20754;
    }
    return fast::normalize(_20742);
}

static inline __attribute__((always_inline))
float2 m_tm_patch_slope(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float2 param = m_p_xz;
    float m_e = fast::max(mix(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[3u], ((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[3u], m_ground_deform_near_weight(param, global_shader_uniforms, material)), 0.001000000047497451305389404296875);
    float2 param_1 = m_p_xz + float2(m_e, 0.0);
    float2 param_2 = m_p_xz - float2(m_e, 0.0);
    float2 param_3 = m_p_xz + float2(0.0, m_e);
    float2 param_4 = m_p_xz - float2(0.0, m_e);
    return float2(m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map).x - m_ground_deform_sample(param_2, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map).x, m_ground_deform_sample(param_3, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map).x - m_ground_deform_sample(param_4, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map).x) / float2(2.0 * m_e);
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_report(thread const int& m_p_need, thread const bool& m_p_page, thread const float3& m_p_wp)
{
    int2 m_pg = int2(floor(m_p_wp.xz / float2(16.0)));
    uint m_x = uint(m_pg.x) & 268435455u;
    uint m_z = uint(m_pg.y) & 268435455u;
    return uint2((((m_p_page ? 14u : 15u) << 28u) | (uint(m_p_need) << 24u)) | (m_x >> 4u), (m_x << 28u) | m_z);
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_report_patch(thread const uint2& m_p_report, thread const bool& m_p_patch)
{
    uint _20833;
    if (m_p_patch)
    {
        _20833 = m_p_report.y ^ 67108864u;
    }
    else
    {
        _20833 = m_p_report.y;
    }
    return uint2(m_p_report.x, _20833);
}

static inline __attribute__((always_inline))
float m_tm_vn_hash(thread const float3& m_p)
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
float m_tm_vn(thread const float3& m_p)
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
        m_r += (m_tm_vn_hash(param) * ((m_w.x * m_w.y) * m_w.z));
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_terrain_dune_cover(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_dune_cover_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_dg = (m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_dune_cover_rect].xy) / global_shader_uniforms.data[material.m_terrain_dune_cover_rect].zw;
    bool _11433 = any(m_dg < float2(0.0));
    bool _11440;
    if (!_11433)
    {
        _11440 = any(m_dg > float2(1.0));
    }
    else
    {
        _11440 = _11433;
    }
    if (_11440)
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
float2 m_terrain_gully(thread const float3& m_world_pos, thread const float& m_ny, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_terrain_tile_flow_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_tile_flow_rect])[2u] <= 0.0)
    {
        return float2(0.0);
    }
    float2 m_size = float2(int2(m_terrain_tile_flow_map.get_width(), m_terrain_tile_flow_map.get_height()));
    float2 m_g = fast::clamp((m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_tile_flow_rect].xy) / global_shader_uniforms.data[material.m_terrain_tile_flow_rect].zw, float2(0.0), float2(1.0));
    float2 m_uv = ((m_g * (m_size - float2(1.0))) + float2(0.5)) / m_size;
    float2 m_f = m_terrain_tile_flow_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).xy;
    float m_cell = ((device float*)&global_shader_uniforms.data[material.m_terrain_tile_flow_rect])[2u] / fast::max(m_size.x - 1.0, 1.0);
    float m_s = sqrt(fast::max(1.0 - (m_ny * m_ny), 0.0)) / fast::max(m_ny, 0.0500000007450580596923828125);
    float m_idx = (((m_f.x * m_cell) * m_cell) * m_s) * m_s;
    float2 m_o = float2(3.0) / m_size;
    float m_m = 0.25 * (((m_terrain_tile_flow_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + float2(m_o.x, 0.0)), level(0.0)).x + m_terrain_tile_flow_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - float2(m_o.x, 0.0)), level(0.0)).x) + m_terrain_tile_flow_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + float2(0.0, m_o.y)), level(0.0)).x) + m_terrain_tile_flow_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - float2(0.0, m_o.y)), level(0.0)).x);
    float m_conc = m_f.x / fast::max(m_m, 0.00999999977648258209228515625);
    return float2((smoothstep(300.0, 1200.0, m_idx) * smoothstep(1.5, 3.0, m_conc)) * (1.0 - smoothstep(0.9700000286102294921875, 0.99500000476837158203125, m_ny)), m_f.y);
}

static inline __attribute__((always_inline))
float2 m_tm_layer_common(thread const float3& m_p, thread const float3& m_n, thread const float3& m_dpx, thread const float3& m_dpy, thread float3& m_r_dn)
{
    float3 param = (m_p / float3(9.0)) + float3(31.0);
    float3 param_1 = (m_p / float3(2.2000000476837158203125)) + float3(47.0);
    float2 m_lc = float2((0.839999973773956298828125 + (0.319999992847442626953125 * m_tm_vn(param))) * (0.87999999523162841796875 + (0.23999999463558197021484375 * m_tm_vn(param_1))), 1.0);
    m_r_dn = float3(0.0);
    float m_fp = fast::max(length(m_dpx), length(m_dpy));
    float3x3 m_rk = float3x3(float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0));
    for (int m_k = 0; m_k < 5; m_k++)
    {
        float m_f = 1.0 - smoothstep(0.25 * _16087[m_k], 0.60000002384185791015625 * _16087[m_k], m_fp);
        if (m_f <= 0.0)
        {
            break;
        }
        float3 m_q = ((m_rk * m_p) / float3(_16087[m_k])) + float3(13.0 * float(m_k));
        float3 param_2 = m_q;
        float m_v0 = m_tm_vn(param_2);
        float3 param_3 = m_q + float3(0.3499999940395355224609375, 0.0, 0.0);
        float3 param_4 = m_q + float3(0.0, 0.3499999940395355224609375, 0.0);
        float3 param_5 = m_q + float3(0.0, 0.0, 0.3499999940395355224609375);
        float3 m_g = float3(m_tm_vn(param_3), m_tm_vn(param_4), m_tm_vn(param_5)) - float3(m_v0);
        m_g = transpose(m_rk) * m_g;
        m_g -= (m_n * dot(m_g, m_n));
        m_r_dn -= ((m_g * _16157[m_k]) * m_f);
        m_lc.y *= (1.0 + ((0.14000000059604644775390625 * (m_v0 - 0.5)) * m_f));
        m_rk = float3x3(float3(0.0, 0.800000011920928955078125, 0.60000002384185791015625), float3(-0.800000011920928955078125, 0.36000001430511474609375, -0.4799999892711639404296875), float3(-0.60000002384185791015625, -0.4799999892711639404296875, 0.63999998569488525390625)) * m_rk;
    }
    return m_lc;
}

static inline __attribute__((always_inline))
void m_tm_plane(thread const float3& m_p, thread const float& m_tilt, thread const int& m_k, thread const float& m_scale, thread float2& m_uv, thread float3& m_t, thread float3& m_b, thread float3& m_d)
{
    float m_st = sin(m_tilt);
    float m_ct = cos(m_tilt);
    if (abs(m_st) < 0.001000000047497451305389404296875)
    {
        m_t = float3(1.0, 0.0, 0.0);
        m_b = float3(0.0, 0.0, (m_ct > 0.0) ? 1.0 : (-1.0));
        m_d = float3(0.0, (m_ct > 0.0) ? 1.0 : (-1.0), 0.0);
    }
    else
    {
        float m_a = float(m_k) * 0.785398185253143310546875;
        float2 m_h = float2(cos(m_a), sin(m_a));
        m_d = float3(m_st * m_h.x, m_ct, m_st * m_h.y);
        m_t = float3(-m_h.y, 0.0, m_h.x);
        m_b = cross(m_t, m_d);
    }
    m_uv = float2(dot(m_p, m_t), dot(m_p, m_b)) * m_scale;
}

static inline __attribute__((always_inline))
m_TmProj m_tm_projection(thread const float3& m_p, thread const float3& m_n, thread const float& m_scale, thread const bool& m_cliff)
{
    m_TmProj m_r;
    m_r.m_uv0 = m_p.xz * m_scale;
    m_r.m_t0 = float3(1.0, 0.0, 0.0);
    m_r.m_b0 = float3(0.0, 0.0, 1.0);
    m_r.m_d0 = float3(0.0, 1.0, 0.0);
    m_r.m_uv1 = m_r.m_uv0;
    m_r.m_uv2 = m_r.m_uv0;
    m_r.m_uv3 = m_r.m_uv0;
    m_r.m_t1 = m_r.m_t0;
    m_r.m_t2 = m_r.m_t0;
    m_r.m_t3 = m_r.m_t0;
    m_r.m_b1 = m_r.m_b0;
    m_r.m_b2 = m_r.m_b0;
    m_r.m_b3 = m_r.m_b0;
    m_r.m_d1 = m_r.m_d0;
    m_r.m_d2 = m_r.m_d0;
    m_r.m_d3 = m_r.m_d0;
    m_r.m_w0 = 1.0;
    m_r.m_w1 = 0.0;
    m_r.m_w2 = 0.0;
    m_r.m_w3 = 0.0;
    if (!m_cliff)
    {
        return m_r;
    }
    if (false)
    {
        float3 m_a = abs(m_n);
        bool _11952 = m_a.x > m_a.y;
        bool _11960;
        if (_11952)
        {
            _11960 = m_a.x > m_a.z;
        }
        else
        {
            _11960 = _11952;
        }
        int _11961;
        if (_11960)
        {
            _11961 = 0;
        }
        else
        {
            _11961 = (m_a.y > m_a.z) ? 1 : 2;
        }
        int m_ma = _11961;
        bool _11977 = m_a.x < m_a.y;
        bool _11985;
        if (_11977)
        {
            _11985 = m_a.x < m_a.z;
        }
        else
        {
            _11985 = _11977;
        }
        int _11986;
        if (_11985)
        {
            _11986 = 0;
        }
        else
        {
            _11986 = (m_a.y < m_a.z) ? 1 : 2;
        }
        int m_mi = _11986;
        int m_me = (3 - m_mi) - m_ma;
        m_r.m_t0 = _12005[spvSMod(m_ma + 1, 3)];
        m_r.m_b0 = _12005[spvSMod(m_ma + 2, 3)];
        m_r.m_d0 = _12005[m_ma];
        m_r.m_t1 = _12005[spvSMod(m_me + 1, 3)];
        m_r.m_b1 = _12005[spvSMod(m_me + 2, 3)];
        m_r.m_d1 = _12005[m_me];
        m_r.m_uv0 = float2(dot(m_p, m_r.m_t0), dot(m_p, m_r.m_b0)) * m_scale;
        m_r.m_uv1 = float2(dot(m_p, m_r.m_t1), dot(m_p, m_r.m_b1)) * m_scale;
        float2 m_w = float2(m_a[m_ma], m_a[m_me]);
        m_w = fast::clamp((m_w - float2(0.577300012111663818359375)) / float2(0.422699987888336181640625), float2(0.0), float2(1.0));
        m_w = ((m_w * m_w) * m_w) * m_w;
        float m_sw = m_w.x + m_w.y;
        float _12096;
        if (m_sw > 9.9999999600419720025001879548654e-13)
        {
            _12096 = m_w.x / m_sw;
        }
        else
        {
            _12096 = 1.0;
        }
        m_r.m_w0 = _12096;
        float _12108;
        if (m_sw > 9.9999999600419720025001879548654e-13)
        {
            _12108 = m_w.y / m_sw;
        }
        else
        {
            _12108 = 0.0;
        }
        m_r.m_w1 = _12108;
        return m_r;
    }
    float m_s = acos(fast::clamp(m_n.y, -1.0, 1.0)) * 57.295780181884765625;
    float m_lo;
    float m_hi;
    float m_wu;
    if (m_s < 50.0)
    {
        m_lo = 0.0;
        m_hi = 50.0;
        m_wu = smoothstep(35.0, 50.0, m_s);
    }
    else
    {
        if (m_s < 90.0)
        {
            m_lo = 50.0;
            m_hi = 90.0;
            m_wu = smoothstep(60.0, 80.0, m_s);
        }
        else
        {
            if (m_s < 130.0)
            {
                m_lo = 90.0;
                m_hi = 130.0;
                m_wu = smoothstep(100.0, 120.0, m_s);
            }
            else
            {
                m_lo = 130.0;
                m_hi = 180.0;
                m_wu = smoothstep(145.0, 165.0, m_s);
            }
        }
    }
    float m_as = precise::atan2(m_n.z, m_n.x) / 0.785398185253143310546875;
    if (length(m_n.xz) < 9.9999997473787516355514526367188e-05)
    {
        m_as = 0.0;
    }
    float m_af = floor(m_as);
    float m_fa = m_as - m_af;
    int m_k0 = spvSMod(spvSMod(int(m_af), 8) + 8, 8);
    int m_k1 = spvSMod(m_k0 + 1, 8);
    float m_wa = smoothstep(0.25, 0.75, m_fa);
    float m_tl = radians(m_lo);
    float m_th = radians(m_hi);
    bool m_pole_lo = m_lo < 1.0;
    bool m_pole_hi = m_hi > 179.0;
    float _12211;
    if (m_pole_lo)
    {
        _12211 = 1.0;
    }
    else
    {
        _12211 = 1.0 - m_wa;
    }
    m_r.m_w0 = (1.0 - m_wu) * _12211;
    float _12221;
    if (m_pole_lo)
    {
        _12221 = 0.0;
    }
    else
    {
        _12221 = (1.0 - m_wu) * m_wa;
    }
    m_r.m_w1 = _12221;
    float _12233;
    if (m_pole_hi)
    {
        _12233 = 1.0;
    }
    else
    {
        _12233 = 1.0 - m_wa;
    }
    m_r.m_w2 = m_wu * _12233;
    float _12243;
    if (m_pole_hi)
    {
        _12243 = 0.0;
    }
    else
    {
        _12243 = m_wu * m_wa;
    }
    m_r.m_w3 = _12243;
    float4 m_wq = float4(m_r.m_w0, m_r.m_w1, m_r.m_w2, m_r.m_w3);
    m_wq *= step(float4(0.00999999977648258209228515625), m_wq);
    m_wq /= float4(fast::max(((m_wq.x + m_wq.y) + m_wq.z) + m_wq.w, 9.9999999747524270787835121154785e-07));
    m_r.m_w0 = m_wq.x;
    m_r.m_w1 = m_wq.y;
    m_r.m_w2 = m_wq.z;
    m_r.m_w3 = m_wq.w;
    float3 param = m_p;
    float param_1 = m_tl;
    int param_2 = m_k0;
    float param_3 = m_scale;
    float2 param_4;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    m_tm_plane(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
    m_r.m_uv0 = param_4;
    m_r.m_t0 = param_5;
    m_r.m_b0 = param_6;
    m_r.m_d0 = param_7;
    if (m_r.m_w1 > 0.0)
    {
        float3 param_8 = m_p;
        float param_9 = m_tl;
        int param_10 = m_k1;
        float param_11 = m_scale;
        float2 param_12;
        float3 param_13;
        float3 param_14;
        float3 param_15;
        m_tm_plane(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        m_r.m_uv1 = param_12;
        m_r.m_t1 = param_13;
        m_r.m_b1 = param_14;
        m_r.m_d1 = param_15;
    }
    if (m_r.m_w2 > 0.0)
    {
        float3 param_16 = m_p;
        float param_17 = m_th;
        int param_18 = m_k0;
        float param_19 = m_scale;
        float2 param_20;
        float3 param_21;
        float3 param_22;
        float3 param_23;
        m_tm_plane(param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23);
        m_r.m_uv2 = param_20;
        m_r.m_t2 = param_21;
        m_r.m_b2 = param_22;
        m_r.m_d2 = param_23;
    }
    if (m_r.m_w3 > 0.0)
    {
        float3 param_24 = m_p;
        float param_25 = m_th;
        int param_26 = m_k1;
        float param_27 = m_scale;
        float2 param_28;
        float3 param_29;
        float3 param_30;
        float3 param_31;
        m_tm_plane(param_24, param_25, param_26, param_27, param_28, param_29, param_30, param_31);
        m_r.m_uv3 = param_28;
        m_r.m_t3 = param_29;
        m_r.m_b3 = param_30;
        m_r.m_d3 = param_31;
    }
    return m_r;
}

static inline __attribute__((always_inline))
float4 m_tm_pick4(thread const float4& m_w, thread float& m_xi)
{
    if (m_xi < 0.0)
    {
        return m_w;
    }
    float m_s = ((m_w.x + m_w.y) + m_w.z) + m_w.w;
    float m_u = m_xi * m_s;
    float m_c = 0.0;
    int m_last = 0;
    for (int m_k = 0; m_k < 4; m_k++)
    {
        if (m_w[m_k] > 0.0)
        {
            m_last = m_k;
        }
    }
    for (int m_k_1 = 0; m_k_1 < 4; m_k_1++)
    {
        bool _11782 = m_w[m_k_1] > 0.0;
        bool _11796;
        if (_11782)
        {
            _11796 = (m_u < (m_c + m_w[m_k_1])) || (m_k_1 == m_last);
        }
        else
        {
            _11796 = _11782;
        }
        if (_11796)
        {
            m_xi = fast::clamp((m_u - m_c) / m_w[m_k_1], 0.0, 0.999999940395355224609375);
            float4 m_r = float4(0.0);
            m_r[m_k_1] = m_s;
            return m_r;
        }
        m_c += m_w[m_k_1];
    }
    return m_w;
}

static inline __attribute__((always_inline))
float m_tm_drip_1d(thread float& m_u, thread const float& m_y, thread const float& m_t, thread const float& m_fp, thread const float& m_seed, thread const float& m_C, thread const float& m_wmin, thread const float& m_wmax)
{
    float3 param = float3(m_u / (3.0 * m_C), m_y * 0.119999997317790985107421875, m_seed);
    m_u += ((0.300000011920928955078125 * m_C) * (m_tm_vn(param) - 0.5));
    float m_ci = floor(m_u / m_C);
    float3 param_1 = float3(m_ci, m_seed, 3.0);
    float m_h1 = m_tm_vn_hash(param_1);
    float3 param_2 = float3(m_ci, m_seed, 5.0);
    float m_h2 = m_tm_vn_hash(param_2);
    float3 param_3 = float3(m_ci, m_seed, 7.0);
    float m_h3 = m_tm_vn_hash(param_3);
    float3 param_4 = float3(m_ci, m_seed, 11.0);
    float m_h4 = m_tm_vn_hash(param_4);
    float m_tt = m_t / (0.25 + (0.75 * mix(m_h4, m_h3, 0.699999988079071044921875)));
    float m_present = step(0.4000000059604644775390625, m_h1) * step(m_tt, 1.0);
    float3 param_5 = float3(m_ci * 3.099999904632568359375, m_y / 0.89999997615814208984375, m_seed + 2.0);
    float m_w = (mix(m_wmin, m_wmax, m_h3 * m_h3) * (1.0 - (0.699999988079071044921875 * smoothstep(0.300000011920928955078125, 1.0, m_tt)))) * (0.60000002384185791015625 + (0.800000011920928955078125 * m_tm_vn(param_5)));
    float3 param_6 = float3(m_ci * 5.69999980926513671875, m_y / 1.7999999523162841796875, m_seed + 4.0);
    float m_centre = (((m_ci + 0.1500000059604644775390625) + (0.699999988079071044921875 * m_h2)) * m_C) + ((0.4000000059604644775390625 * m_C) * (m_tm_vn(param_6) - 0.5));
    float m_aa = fast::max(fast::max(0.5 * m_fp, 0.1500000059604644775390625 * m_w), 0.00200000009499490261077880859375);
    float m_cov = (((m_present * (0.550000011920928955078125 + (0.449999988079071044921875 * m_h3))) * (1.0 - (0.699999988079071044921875 * smoothstep(0.0, 1.0, m_tt)))) * fast::max(fast::min(m_centre + (0.5 * m_w), m_u + m_aa) - fast::max(m_centre - (0.5 * m_w), m_u - m_aa), 0.0)) / (2.0 * m_aa);
    float m_mean = ((0.300000011920928955078125 * (m_wmin + m_wmax)) / m_C) * (1.0 - smoothstep(0.3499999940395355224609375, 1.0, m_t));
    return mix(m_cov, m_mean, smoothstep(0.300000011920928955078125 * m_C, m_C, m_fp));
}

static inline __attribute__((always_inline))
float m_tm_drip(thread const float3& m_p, thread const float3& m_n, thread const float& m_t, thread const float& m_fp, thread const float& m_seed, thread const float& m_C, thread const float& m_wmin, thread const float& m_wmax)
{
    float m_k = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, abs(m_n.x) / ((abs(m_n.x) + abs(m_n.z)) + 9.9999997473787516355514526367188e-06));
    float _14429;
    if (m_k < 1.0)
    {
        float param = m_p.x;
        float param_1 = m_p.y;
        float param_2 = m_t;
        float param_3 = m_fp;
        float param_4 = m_seed;
        float param_5 = m_C;
        float param_6 = m_wmin;
        float param_7 = m_wmax;
        float _14450 = m_tm_drip_1d(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
        _14429 = _14450;
    }
    else
    {
        _14429 = 0.0;
    }
    float m_a = _14429;
    float _14456;
    if (m_k > 0.0)
    {
        float param_8 = m_p.z;
        float param_9 = m_p.y;
        float param_10 = m_t;
        float param_11 = m_fp;
        float param_12 = m_seed + 17.0;
        float param_13 = m_C;
        float param_14 = m_wmin;
        float param_15 = m_wmax;
        float _14478 = m_tm_drip_1d(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        _14456 = _14478;
    }
    else
    {
        _14456 = 0.0;
    }
    float m_b = _14456;
    return mix(m_a, m_b, m_k);
}

static inline __attribute__((always_inline))
void m_tm_rock(thread const float3& m_p, thread const float3& m_n, thread const bool& m_cliff, thread const float3& m_dpx, thread const float3& m_dpy, thread const float& m_xi, thread const float4& m_om, thread const float4& m_om2, thread const float2& m_lc, thread const float3& m_lc_dn, thread float3& m_albedo, thread float& m_rough, thread float3& m_dn, thread float& m_h, thread float& m_dm, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_n;
    float param_2 = material.m_tm_rock_scale;
    bool param_3 = m_cliff;
    m_TmProj m_pr = m_tm_projection(param, param_1, param_2, param_3);
    float4 m_pra = float4(m_pr.m_w0, m_pr.m_w1, m_pr.m_w2, m_pr.m_w3);
    float m_prx = m_xi;
    float4 param_4 = m_pra;
    float param_5 = m_prx;
    float4 _18018 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _18018;
    float3 m_sd = float3(1.0);
    float m_sr = 1.0;
    float3 m_sdn = float3(0.0);
    float m_sh = 0.5;
    float m_sm = 0.0;
    m_albedo = material.m_tm_rock_color.xyz * m_sd;
    m_rough = fast::min(material.m_tm_rock_roughness * m_sr, 1.0);
    m_dn = m_sdn;
    m_h = m_sh;
    m_dm = m_sm;
    m_albedo *= (m_lc.x * m_lc.y);
    m_dn += m_lc_dn;
    float m_face = 1.0 - smoothstep(0.550000011920928955078125, 0.85000002384185791015625, m_n.y);
    if (m_face > 0.0)
    {
        float m_fp = fast::max(length(m_dpx), length(m_dpy));
        float3 param_6 = float3(m_p.x / 15.0, 0.0, m_p.z / 15.0) + float3(9.0);
        float m_sy = m_p.y + (4.0 * m_tm_vn(param_6));
        float m_band = floor(m_sy / 10.0);
        float m_below = 10.0 * (1.0 - fract(m_sy / 10.0));
        float3 param_7 = float3(m_band, 61.0, 0.0);
        float3 param_8 = m_p;
        float3 param_9 = m_n;
        float param_10 = m_below / (3.0 + (7.0 * m_tm_vn_hash(param_7)));
        float param_11 = m_fp;
        float param_12 = (m_band * 1.7000000476837158203125) + 71.0;
        float param_13 = 2.0;
        float param_14 = 0.100000001490116119384765625;
        float param_15 = 0.800000011920928955078125;
        float m_sk = m_tm_drip(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        float3 param_16 = float3(m_p.x / 6.0, m_band * 3.099999904632568359375, m_p.z / 6.0) + float3(17.0);
        m_sk *= smoothstep(0.300000011920928955078125, 0.550000011920928955078125, m_tm_vn(param_16));
        m_sk = mix(m_sk, 0.01421550102531909942626953125, smoothstep(0.60000002384185791015625, 2.0, m_fp));
        float3 param_17 = float3(m_p.x / 40.0, m_p.y / 0.89999997615814208984375, m_p.z / 40.0) + float3(5.0);
        float m_bed = m_tm_vn(param_17);
        m_bed = mix(m_bed, 0.5, smoothstep(0.2249999940395355224609375, 0.449999988079071044921875, m_fp));
        float m_ease = m_face * 1.0;
        m_albedo = mix(m_albedo, material.m_tm_rock_color.xyz, float3(0.5 * m_ease));
        float3 param_18 = (m_p / float3(18.0)) + float3(3.0);
        m_albedo *= mix(1.0, ((1.10000002384185791015625 - (0.5 * m_sk)) * (0.86000001430511474609375 + (0.2800000011920928955078125 * m_bed))) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_tm_vn(param_18))), m_face);
        m_dn *= (1.0 - (0.85000002384185791015625 * m_ease));
    }
}

static inline __attribute__((always_inline))
void m_tm_scree(thread const float3& m_p, thread const float3& m_n, thread const bool& m_cliff, thread const float3& m_dpx, thread const float3& m_dpy, thread const float& m_xi, thread const float4& m_om, thread const float4& m_om2, thread const float2& m_lc, thread const float3& m_lc_dn, thread float3& m_albedo, thread float& m_rough, thread float3& m_dn, thread float& m_h, thread float& m_dm, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_n;
    float param_2 = material.m_tm_scree_scale;
    bool param_3 = m_cliff;
    m_TmProj m_pr = m_tm_projection(param, param_1, param_2, param_3);
    float4 m_pra = float4(m_pr.m_w0, m_pr.m_w1, m_pr.m_w2, m_pr.m_w3);
    float m_prx = m_xi;
    float4 param_4 = m_pra;
    float param_5 = m_prx;
    float4 _19505 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _19505;
    float3 m_sd = float3(1.0);
    float m_sr = 1.0;
    float3 m_sdn = float3(0.0);
    float m_sh = 0.5;
    float m_sm = 0.0;
    m_albedo = material.m_tm_scree_color.xyz * m_sd;
    m_rough = fast::min(material.m_tm_scree_roughness * m_sr, 1.0);
    m_dn = m_sdn;
    m_h = m_sh;
    m_dm = m_sm;
    m_albedo *= (m_lc.x * m_lc.y);
    m_dn += m_lc_dn;
}

static inline __attribute__((always_inline))
float m_wc_climate_mm(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float m_mm = -1.0;
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_climate_rect])[2u] > 0.0)
    {
        float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_climate_rect].xy) / global_shader_uniforms.data[material.m_terrain_climate_rect].zw;
        bool _4864 = all(m_uv >= float2(0.0));
        bool _4870;
        if (_4864)
        {
            _4870 = all(m_uv <= float2(1.0));
        }
        else
        {
            _4870 = _4864;
        }
        if (_4870)
        {
            m_mm = m_terrain_climate_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y * 1000.0;
        }
    }
    bool _4883 = m_mm < 0.0;
    bool _4892;
    if (_4883)
    {
        _4892 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0;
    }
    else
    {
        _4892 = _4883;
    }
    if (_4892)
    {
        m_mm = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[0u];
    }
    return m_mm;
}

static inline __attribute__((always_inline))
float m_wc_climate_july(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _5074;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[3u] > 0.0)
    {
        _5074 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[0u] - ((((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[1u] * (m_p.y - ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[2u])) * 0.001000000047497451305389404296875);
    }
    else
    {
        _5074 = 99.0;
    }
    return _5074;
}

static inline __attribute__((always_inline))
float m_wc_climate_bare(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _15107;
    if (m_mm < 0.0)
    {
        _15107 = 0.0;
    }
    else
    {
        _15107 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _15107;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, global_shader_uniforms, material)));
    return 1.0 - ((1.0 - m_dry) * (1.0 - m_cold));
}

static inline __attribute__((always_inline))
float m_tm_climate_bare(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float _15133;
    if (true)
    {
        float3 param = m_p;
        _15133 = m_wc_climate_bare(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    }
    else
    {
        _15133 = 0.0;
    }
    return _15133;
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
float m_wc_climate_bare_cold(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _22699;
    if (m_mm < 0.0)
    {
        _22699 = 0.0;
    }
    else
    {
        _22699 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _22699;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, global_shader_uniforms, material)));
    return m_cold / fast::max(m_dry + m_cold, 9.9999997473787516355514526367188e-06);
}

static inline __attribute__((always_inline))
float m_wc_climate_tundra(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 param = m_p;
    return 1.0 - smoothstep(3.0, 11.0, m_wc_climate_july(param, global_shader_uniforms, material));
}

static inline __attribute__((always_inline))
float m_wc_climate_cured(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0)
    {
        return 1.0 - fast::clamp(smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[1u]) * smoothstep(-8.0, 2.0, ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[2u]), 0.0, 1.0);
    }
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _4930;
    if (m_mm < 0.0)
    {
        _4930 = 0.0;
    }
    else
    {
        _4930 = 1.0 - smoothstep(500.0, 1000.0, m_mm);
    }
    return _4930;
}

static inline __attribute__((always_inline))
float m_tm_climate_cured(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float _15143;
    if (true)
    {
        float3 param = m_p;
        _15143 = m_wc_climate_cured(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    }
    else
    {
        _15143 = 0.0;
    }
    return _15143;
}

static inline __attribute__((always_inline))
float3 m_ground_wet_at(thread const float3& m_p_world, thread const float3& m_p_normal, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _6526 = !(!sc_region_off(param));
    bool _6533;
    if (!_6526)
    {
        _6533 = m_ts.y < 2;
    }
    else
    {
        _6533 = _6526;
    }
    if (_6533)
    {
        return float3(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    if (abs(m_r.w - 2.5) > 0.00999999977648258209228515625)
    {
        return float3(0.0);
    }
    float4 _6559;
    if (m_ts.x > 1)
    {
        _6559 = m_ground_wet_map.read(uint2(int2(1, m_ts.y - 1)), 0);
    }
    else
    {
        _6559 = float4(0.0);
    }
    float4 m_rf = _6559;
    bool m_far = abs(m_rf.w - 3.5) < 0.00999999977648258209228515625;
    int2 param_1 = m_ts;
    float m_rows = float((m_ts.y - 1) / m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map));
    float2 param_2 = m_p_world.xz;
    float4 param_3 = m_r;
    int param_4 = 0;
    int2 param_5 = m_ts;
    float param_6 = m_rows;
    float4 m_wn = m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float4 _6602;
    if (m_far)
    {
        float2 param_7 = m_p_world.xz;
        float4 param_8 = m_rf;
        int param_9 = 1;
        int2 param_10 = m_ts;
        float param_11 = m_rows;
        _6602 = m_ground_wet_block(param_7, param_8, param_9, param_10, param_11, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    }
    else
    {
        _6602 = float4(0.0);
    }
    float4 m_wf = _6602;
    float3 m_w = float3(mix(m_wf.xy, m_wn.xy, float2(m_wn.w)), m_wn.z * m_wn.w);
    return float3(fast::clamp(m_w.x, 0.0, 1.0) * smoothstep(-0.60000002384185791015625, 0.20000000298023223876953125, m_p_normal.y), smoothstep(0.949999988079071044921875, 1.0, m_w.y) * smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_p_normal.y), fast::clamp(m_w.z, 0.0, 1.0));
}

static inline __attribute__((always_inline))
float m_ground_deform_mud_d(thread const float3& m_p_world, thread const float4& m_d, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float m_worked = fast::max(smoothstep(0.008000000379979610443115234375, 0.02999999932944774627685546875, abs(m_d.x)), smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z))) * (1.0 - m_regrown);
    bool _6678 = m_d.w >= 0.0;
    bool _6684;
    if (_6678)
    {
        _6684 = m_d.w <= 1.0;
    }
    else
    {
        _6684 = _6678;
    }
    float _6685;
    if (_6684)
    {
        _6685 = 1.0 - smoothstep(0.699999988079071044921875, 0.920000016689300537109375, m_d.w);
    }
    else
    {
        _6685 = 0.0;
    }
    float3 param = m_p_world;
    float3 param_1 = float3(0.0, 1.0, 0.0);
    float m_plastic = fast::max(_6685, smoothstep(0.3499999940395355224609375, 0.550000011920928955078125, m_ground_wet_at(param, param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x));
    float _6706;
    if (m_d.w < 0.0)
    {
        _6706 = smoothstep(0.0, 0.0199999995529651641845703125, -m_d.w);
    }
    else
    {
        _6706 = 0.0;
    }
    float m_wallow = _6706;
    float2 param_2 = m_p_world.xz;
    float m_laid = fast::clamp(m_ground_deposit_state(param_2, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x, 0.0, 1.0);
    return fast::clamp(fast::max(m_worked * m_plastic, fast::max(m_wallow, m_laid)), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_ground_deform_mud(thread const float3& m_p_world, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map)
{
    bool _6748;
    if (!true)
    {
        uint param = 1u;
        bool _6738 = !(!sc_region_off(param));
        bool _6747;
        if (!_6738)
        {
            _6747 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6747 = _6738;
        }
        _6748 = _6747;
    }
    else
    {
        _6748 = true;
    }
    if (_6748)
    {
        return 0.0;
    }
    float2 param_1 = m_p_world.xz;
    float3 param_2 = m_p_world;
    float4 param_3 = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    return m_ground_deform_mud_d(param_2, param_3, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
}

static inline __attribute__((always_inline))
float m_tm_burn_cover(thread const float3& m_p, thread const float& m_b)
{
    float m_age = (1.0 - m_b) * 10.19999980926513671875;
    float3 param = (m_p * 0.670000016689300537109375) + float3(131.0);
    float3 param_1 = (m_p * 0.20000000298023223876953125) + float3(137.0);
    float m_n = (0.60000002384185791015625 * m_tm_vn(param)) + (0.4000000059604644775390625 * m_tm_vn(param_1));
    float m_left = 1.0 - smoothstep(0.4000000059604644775390625, 3.0, m_age + ((m_n - 0.5) * 2.2000000476837158203125));
    float3 param_2 = (m_p * 0.3300000131130218505859375) + float3(139.0);
    float m_edge = smoothstep(0.3499999940395355224609375, 0.60000002384185791015625, (m_b * 6.0) * (0.75 + (0.5 * m_tm_vn(param_2))));
    return fast::clamp(m_left * m_edge, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_tm_turned_cover(thread const float3& m_p, thread const float& m_a, thread const float2& m_uv, thread const float& m_ny)
{
    if (m_a <= 0.0)
    {
        return 0.0;
    }
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float3 param = (m_p * 1.2999999523162841796875) + float3(23.0);
    float3 param_1 = (m_p * 4.099999904632568359375) + float3(3.0);
    float m_n = (m_tm_vn(param) * 0.5) + (m_tm_vn(param_1) * 0.5);
    return (smoothstep(0.4000000059604644775390625, 0.60000002384185791015625, m_a + (((m_n - 0.5) * 0.800000011920928955078125) * (1.0 - m_a))) * smoothstep(0.300000011920928955078125, 0.449999988079071044921875, m_ny)) * smoothstep(0.0, 0.0599999986588954925537109375, fast::min(m_e.x, m_e.y));
}

static inline __attribute__((always_inline))
void m_tm_soil(thread const float3& m_p, thread const float3& m_n, thread const bool& m_cliff, thread const float3& m_dpx, thread const float3& m_dpy, thread const float& m_xi, thread const float4& m_om, thread const float4& m_om2, thread const float2& m_lc, thread const float3& m_lc_dn, thread float3& m_albedo, thread float& m_rough, thread float3& m_dn, thread float& m_h, thread float& m_dm, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_n;
    float param_2 = material.m_tm_soil_scale;
    bool param_3 = m_cliff;
    m_TmProj m_pr = m_tm_projection(param, param_1, param_2, param_3);
    float4 m_pra = float4(m_pr.m_w0, m_pr.m_w1, m_pr.m_w2, m_pr.m_w3);
    float m_prx = m_xi;
    float4 param_4 = m_pra;
    float param_5 = m_prx;
    float4 _19996 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _19996;
    float3 m_sd = float3(1.0);
    float m_sr = 1.0;
    float3 m_sdn = float3(0.0);
    float m_sh = 0.5;
    float m_sm = 0.0;
    m_albedo = material.m_tm_soil_color.xyz * m_sd;
    m_rough = fast::min(material.m_tm_soil_roughness * m_sr, 1.0);
    m_dn = m_sdn;
    m_h = m_sh;
    m_dm = m_sm;
    m_albedo *= (m_lc.x * m_lc.y);
    m_dn += m_lc_dn;
}

static inline __attribute__((always_inline))
float3 m_tm_cured_cover(thread const float3& m_p, thread const float& m_fp, thread const float3& m_soil, constant MaterialUniforms& material)
{
    float3 param = (m_p * 2.7999999523162841796875) + float3(71.0);
    float m_t1 = m_tm_vn(param);
    float3 param_1 = (m_p * 9.0) + float3(83.0);
    float m_t2 = m_tm_vn(param_1);
    float3 param_2 = (m_p * 0.699999988079071044921875) + float3(97.0);
    float m_t3 = m_tm_vn(param_2);
    float3 param_3 = (m_p * 0.300000011920928955078125) + float3(113.0);
    float m_t4 = m_tm_vn(param_3);
    float m_n1 = 1.0 - smoothstep(0.039999999105930328369140625, 0.14000000059604644775390625, m_fp);
    float m_n2 = 1.0 - smoothstep(0.01200000010430812835693359375, 0.04500000178813934326171875, m_fp);
    float m_n3 = 1.0 - smoothstep(0.1500000059604644775390625, 0.5, m_fp);
    float3 m_straw = material.m_tm_cured_cover_color.xyz * float3(1.15999996662139892578125, 1.13999998569488525390625, 1.03999996185302734375);
    float3 m_litter = material.m_tm_cured_cover_color.xyz * float3(0.800000011920928955078125, 0.87999999523162841796875, 1.08000004291534423828125);
    float3 m_c = mix(m_straw, m_litter, float3(fast::clamp((0.4000000059604644775390625 + (((m_t3 - 0.5) * 1.60000002384185791015625) * m_n3)) + (((m_t2 - 0.5) * 0.699999988079071044921875) * m_n2), 0.0, 1.0)));
    m_c *= (0.7200000286102294921875 + (0.560000002384185791015625 * m_t4));
    float m_tuft = 1.0 - smoothstep(0.36000001430511474609375, 0.660000026226043701171875, m_t1);
    m_c *= (mix(0.959999978542327880859375, 0.62000000476837158203125 + (0.680000007152557373046875 * m_tuft), m_n1) * mix(1.0, 0.75 + (0.5 * m_t2), m_n2));
    float m_gap = mix(0.319999992847442626953125 + (0.4000000059604644775390625 * (0.5 - m_t4)), smoothstep(0.4799999892711639404296875, 0.60000002384185791015625, m_t1 + (((m_t2 - 0.5) * 0.300000011920928955078125) * m_n2)), m_n1);
    return mix(m_c, m_soil, float3(m_gap * 0.949999988079071044921875));
}

static inline __attribute__((always_inline))
float3 m_tm_burn_tint(thread const float3& m_p, thread const float& m_b, thread const float& m_p_turned)
{
    float m_age = (1.0 - m_b) * 10.19999980926513671875;
    float3 param = (m_p * 0.89999997615814208984375) + float3(149.0);
    float m_ash = ((1.0 - smoothstep(0.0500000007450580596923828125, 0.4000000059604644775390625, m_age)) * smoothstep(0.449999988079071044921875, 0.699999988079071044921875, m_tm_vn(param))) * (1.0 - smoothstep(0.0, 0.300000011920928955078125, m_p_turned));
    float3 param_1 = (m_p * 3.099999904632568359375) + float3(151.0);
    float3 m_char_col = float3(0.05200000107288360595703125, 0.046999998390674591064453125, 0.0419999994337558746337890625) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_tm_vn(param_1)));
    return mix(m_char_col, float3(0.319999992847442626953125, 0.310000002384185791015625, 0.2899999916553497314453125), float3(m_ash));
}

static inline __attribute__((always_inline))
void m_tm_alluvium(thread const float3& m_p, thread const float3& m_n, thread const bool& m_cliff, thread const float3& m_dpx, thread const float3& m_dpy, thread const float& m_xi, thread const float4& m_om, thread const float4& m_om2, thread const float2& m_lc, thread const float3& m_lc_dn, thread float3& m_albedo, thread float& m_rough, thread float3& m_dn, thread float& m_h, thread float& m_dm, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_n;
    float param_2 = material.m_tm_alluvium_scale;
    bool param_3 = m_cliff;
    m_TmProj m_pr = m_tm_projection(param, param_1, param_2, param_3);
    float4 m_pra = float4(m_pr.m_w0, m_pr.m_w1, m_pr.m_w2, m_pr.m_w3);
    float m_prx = m_xi;
    float4 param_4 = m_pra;
    float param_5 = m_prx;
    float4 _12426 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _12426;
    float3 m_sd = float3(1.0);
    float m_sr = 1.0;
    float3 m_sdn = float3(0.0);
    float m_sh = 0.5;
    float m_sm = 0.0;
    m_albedo = material.m_tm_alluvium_color.xyz * m_sd;
    m_rough = fast::min(material.m_tm_alluvium_roughness * m_sr, 1.0);
    m_dn = m_sdn;
    m_h = m_sh;
    m_dm = m_sm;
    m_albedo *= (m_lc.x * m_lc.y);
    m_dn += m_lc_dn;
}

static inline __attribute__((always_inline))
void m_tm_sand(thread const float3& m_p, thread const float3& m_n, thread const bool& m_cliff, thread const float3& m_dpx, thread const float3& m_dpy, thread const float& m_xi, thread const float4& m_om, thread const float4& m_om2, thread const float2& m_lc, thread const float3& m_lc_dn, thread float3& m_albedo, thread float& m_rough, thread float3& m_dn, thread float& m_h, thread float& m_dm, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_n;
    float param_2 = material.m_tm_sand_scale;
    bool param_3 = m_cliff;
    m_TmProj m_pr = m_tm_projection(param, param_1, param_2, param_3);
    float4 m_pra = float4(m_pr.m_w0, m_pr.m_w1, m_pr.m_w2, m_pr.m_w3);
    float m_prx = m_xi;
    float4 param_4 = m_pra;
    float param_5 = m_prx;
    float4 _19233 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _19233;
    float3 m_sd = float3(1.0);
    float m_sr = 1.0;
    float3 m_sdn = float3(0.0);
    float m_sh = 0.5;
    float m_sm = 0.0;
    m_albedo = material.m_tm_sand_color.xyz * m_sd;
    m_rough = fast::min(material.m_tm_sand_roughness * m_sr, 1.0);
    m_dn = m_sdn;
    m_h = m_sh;
    m_dm = m_sm;
    m_albedo *= m_lc.x;
}

static inline __attribute__((always_inline))
float3 m_tm_grain_n(thread const float2& m_x)
{
    float2 m_i = floor(m_x);
    float2 m_f = m_x - m_i;
    float2 m_u = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 m_du = (m_f * 6.0) * (float2(1.0) - m_f);
    int2 m_q = int2(m_i);
    spvUnsafeArray<float, 4> m_h;
    for (int m_k = 0; m_k < 4; m_k++)
    {
        uint m_hh = (uint(m_q.x + (m_k & 1)) * 2376512323u) ^ (uint(m_q.y + (m_k >> 1)) * 3625334849u);
        m_hh ^= (m_hh >> 13u);
        m_hh *= 1540483477u;
        m_hh ^= (m_hh >> 15u);
        m_h[m_k] = float(m_hh & 65535u) / 65535.0;
    }
    float m_e = ((m_h[0] - m_h[1]) - m_h[2]) + m_h[3];
    return float3(((m_h[0] + ((m_h[1] - m_h[0]) * m_u.x)) + ((m_h[2] - m_h[0]) * m_u.y)) + ((m_e * m_u.x) * m_u.y), m_du * (float2(m_h[1] - m_h[0], m_h[2] - m_h[0]) + (m_u.yx * m_e)));
}

static inline __attribute__((always_inline))
float3 m_tm_sand_grain(thread const float3& m_p, thread const float& m_fp, thread float3& m_albedo)
{
    float3 m_dn = float3(0.0);
    for (int m_k = 0; m_k < 3; m_k++)
    {
        float m_f = 1.0 - smoothstep(0.25 * _19405[m_k], 0.60000002384185791015625 * _19405[m_k], m_fp);
        if (m_f <= 0.0)
        {
            break;
        }
        float2 param = (m_p.xz / float2(_19405[m_k])) + float2(17.0 * float(m_k), 5.0 * float(m_k));
        float3 m_v = m_tm_grain_n(param);
        m_dn -= ((float3(m_v.y, 0.0, m_v.z) * _19449[m_k]) * m_f);
        m_albedo *= (1.0 + ((((m_k == 2) ? 0.119999997317790985107421875 : 0.039999999105930328369140625) * (m_v.x - 0.5)) * m_f));
    }
    return m_dn;
}

static inline __attribute__((always_inline))
float m_terrain_sand_interdune(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_sand_interdune_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_sand_interdune_rect])[2u] <= 0.0)
    {
        return -1.0;
    }
    float2 m_size = float2(int2(m_terrain_sand_interdune_map.get_width(), m_terrain_sand_interdune_map.get_height()));
    float2 m_g = fast::clamp((m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_sand_interdune_rect].xy) / global_shader_uniforms.data[material.m_terrain_sand_interdune_rect].zw, float2(0.0), float2(1.0));
    return m_terrain_sand_interdune_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_g * (m_size - float2(1.0))) + float2(0.5)) / m_size), level(0.0)).x;
}

static inline __attribute__((always_inline))
float m_tm_dune_hash(thread const int2& m_p_c, thread const uint& m_p_s)
{
    uint m_h = ((uint(m_p_c.x) * 2376512323u) ^ (uint(m_p_c.y) * 3625334849u)) ^ (m_p_s * 3407524639u);
    m_h = (m_h ^ (m_h >> 16u)) * 2146121005u;
    m_h = (m_h ^ (m_h >> 15u)) * 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_tm_dune_vn(thread const float2& m_p_p, thread const uint& m_p_s)
{
    float2 m_i = floor(m_p_p);
    float2 m_f = m_p_p - m_i;
    float2 m_u = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    int2 m_c = int2(m_i);
    int2 param = m_c;
    uint param_1 = m_p_s;
    int2 param_2 = m_c + int2(1, 0);
    uint param_3 = m_p_s;
    int2 param_4 = m_c + int2(0, 1);
    uint param_5 = m_p_s;
    int2 param_6 = m_c + int2(1);
    uint param_7 = m_p_s;
    return mix(mix(m_tm_dune_hash(param, param_1), m_tm_dune_hash(param_2, param_3), m_u.x), mix(m_tm_dune_hash(param_4, param_5), m_tm_dune_hash(param_6, param_7), m_u.x), m_u.y);
}

static inline __attribute__((always_inline))
float m_tm_dune_lag(thread const float2& m_p_xz, thread const float& m_p_normal_y, thread const float& m_p_interdune)
{
    if (m_p_interdune < 0.0)
    {
        return 0.0;
    }
    float m_thin = m_p_interdune;
    float2 param = m_p_xz / float2(23.0);
    uint param_1 = 43u;
    return (m_thin * smoothstep(0.930000007152557373046875, 0.980000019073486328125, m_p_normal_y)) * mix(0.449999988079071044921875, 1.0, m_tm_dune_vn(param, param_1));
}

static inline __attribute__((always_inline))
float3 m_tm_dune_tone(thread const float2& m_p_xz, thread const float& m_p_normal_y, thread const float& m_p_interdune)
{
    float3 m_t = float3(1.0);
    if (m_p_interdune >= 0.0)
    {
        float m_thin = m_p_interdune;
        float2 param = m_p_xz / float2(420.0);
        uint param_1 = 41u;
        float2 param_2 = m_p_xz / float2(130.0);
        uint param_3 = 42u;
        float m_age = smoothstep(0.25, 0.699999988079071044921875, (0.64999997615814208984375 * m_tm_dune_vn(param, param_1)) + (0.3499999940395355224609375 * m_tm_dune_vn(param_2, param_3)));
        m_t *= mix(float3(1.0), float3(1.14999997615814208984375, 0.930000007152557373046875, 0.7799999713897705078125), float3(m_age * (0.699999988079071044921875 + (0.300000011920928955078125 * m_thin))));
        float2 param_4 = m_p_xz;
        float param_5 = m_p_normal_y;
        float param_6 = m_p_interdune;
        float m_lag = m_tm_dune_lag(param_4, param_5, param_6);
        m_t *= mix(float3(1.0), float3(0.839999973773956298828125, 0.7400000095367431640625, 0.62000000476837158203125), float3(m_lag));
    }
    float m_slip = smoothstep(0.7799999713897705078125, 0.839999973773956298828125, m_p_normal_y) * (1.0 - smoothstep(0.87999999523162841796875, 0.930000007152557373046875, m_p_normal_y));
    m_t *= mix(float3(1.0), float3(1.08000004291534423828125, 1.07000005245208740234375, 1.0499999523162841796875), float3(m_slip));
    return m_t;
}

static inline __attribute__((always_inline))
float m_tm_granule_phase(thread const float2& m_p_xz, thread const float2& m_p_k, thread const float2& m_p_t)
{
    float m_along = dot(m_p_xz, m_p_k);
    float m_across = dot(m_p_xz, m_p_t);
    float2 param = float2(m_along / 6.0, m_across / 5.0);
    uint param_1 = 52u;
    float2 param_2 = m_p_xz / float2(9.0);
    uint param_3 = 51u;
    float m_s = ((m_along / 1.10000002384185791015625) + (2.5 * m_tm_dune_vn(param, param_1))) + (1.2000000476837158203125 * m_tm_dune_vn(param_2, param_3));
    return m_s;
}

static inline __attribute__((always_inline))
float2 m_tm_granule_ripples(thread const float2& m_p_xz, thread const float& m_p_weight, thread const float2& m_p_wind, thread const float& m_p_fp, thread float3& m_p_tint)
{
    m_p_tint = float3(1.0);
    bool _15902 = m_p_weight <= 0.0;
    bool _15910;
    if (!_15902)
    {
        _15910 = dot(m_p_wind, m_p_wind) < 0.5;
    }
    else
    {
        _15910 = _15902;
    }
    if (_15910)
    {
        return float2(0.0);
    }
    float2 m_k = m_p_wind;
    float2 m_t = float2(-m_k.y, m_k.x);
    float m_along = dot(m_p_xz, m_k);
    float m_across = dot(m_p_xz, m_t);
    float2 param = float2(m_along / 3.0, m_across / 15.0);
    uint param_1 = 53u;
    float m_amp = m_p_weight * smoothstep(0.1500000059604644775390625, 0.5, m_tm_dune_vn(param, param_1));
    if (m_amp <= 0.0)
    {
        return float2(0.0);
    }
    float m_e = 0.02999999932944774627685546875;
    float2 param_2 = m_p_xz;
    float2 param_3 = m_k;
    float2 param_4 = m_t;
    float m_s = m_tm_granule_phase(param_2, param_3, param_4);
    float2 param_5 = m_p_xz + float2(m_e, 0.0);
    float2 param_6 = m_k;
    float2 param_7 = m_t;
    float2 param_8 = m_p_xz + float2(0.0, m_e);
    float2 param_9 = m_k;
    float2 param_10 = m_t;
    float2 m_gs = float2(m_tm_granule_phase(param_5, param_6, param_7) - m_s, m_tm_granule_phase(param_8, param_9, param_10) - m_s);
    m_gs /= float2(m_e);
    float m_c = 0.5 + (0.5 * cos(6.283185482025146484375 * m_s));
    float m_lam = 1.0 / fast::max(length(m_gs), 0.300000011920928955078125);
    float m_resolved = 1.0 - smoothstep(0.1500000059604644775390625 * m_lam, 0.300000011920928955078125 * m_lam, m_p_fp);
    float3 m_crest = float3(1.08000004291534423828125, 1.0499999523162841796875, 0.9900000095367431640625);
    float3 m_trough = float3(0.949999988079071044921875, 0.920000016689300537109375, 0.87000000476837158203125);
    float3 m_rt = mix(m_trough, m_crest, float3(smoothstep(0.3499999940395355224609375, 0.800000011920928955078125, m_c)));
    float3 m_mt = mix(m_trough, m_crest, float3(0.4000000059604644775390625));
    m_p_tint = mix(float3(1.0), mix(m_mt, m_rt, float3(m_resolved)), float3(m_amp));
    float m_dhds = (0.039999999105930328369140625 * m_amp) * ((-3.1415927410125732421875) * sin(6.283185482025146484375 * m_s));
    return m_gs * (m_resolved * m_dhds);
}

static inline __attribute__((always_inline))
float2 m_tm_cl_scale(thread const float3& m_p, thread const float2& m_k, thread float& m_tn, thread const float3& m_m, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    m_tn = fast::min(m_tn, 6.0);
    float3 m_st = (m_m * (0.4000000059604644775390625 / fast::max(m_tn, 0.100000001490116119384765625))) - float3(0.0, 0.4000000059604644775390625, 0.0);
    float m_pc = 0.0;
    float m_pb = 0.0;
    float2 m_g = float2(0.0);
    float _14174;
    float _14198;
    for (int m_i = -5; m_i <= 5; m_i++)
    {
        float3 m_q = m_p + (m_st * float(m_i));
        if (m_k.x > 0.0)
        {
            float3 param = m_q;
            float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            _14174 = m_tm_cl_offset_nj(param, param_1, param_2);
        }
        else
        {
            _14174 = 0.0;
        }
        float m_oc = _14174;
        if (m_k.y > 0.0)
        {
            float3 param_3 = m_q;
            _14198 = m_tm_bk_offset(param_3);
        }
        else
        {
            _14198 = 0.0;
        }
        float m_ob = _14198;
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
float m_wc_terracette_soil(thread const float4& m_g)
{
    return smoothstep(0.0500000007450580596923828125, 0.20000000298023223876953125, m_g.x) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, fast::max(fast::clamp(m_g.y, 0.0, 1.0), abs(m_g.z))));
}

static inline __attribute__((always_inline))
float m_tm_unturned(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_stand_map)
{
    uint param = 5u;
    bool _20045 = !(!sc_region_off(param));
    bool _20055;
    if (!_20045)
    {
        _20055 = ((device float*)&global_shader_uniforms.data[material.m_terrain_stand_rect])[2u] <= 0.0;
    }
    else
    {
        _20055 = _20045;
    }
    if (_20055)
    {
        return 1.0;
    }
    float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_stand_rect].xy) / global_shader_uniforms.data[material.m_terrain_stand_rect].zw;
    bool _20076 = any(m_uv < float2(0.0));
    bool _20083;
    if (!_20076)
    {
        _20083 = any(m_uv > float2(1.0));
    }
    else
    {
        _20083 = _20076;
    }
    if (_20083)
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
    float _20118;
    if (m_ph < 0.2800000011920928955078125)
    {
        _20118 = (((-0.5) * m_ph) * m_ph) + (0.14000000059604644775390625 * m_ph);
    }
    else
    {
        _20118 = (0.1944444477558135986328125 * (((1.0 - m_ph) * (1.0 - m_ph)) - 0.518400013446807861328125)) + (0.14000000059604644775390625 * (m_ph - 0.2800000011920928955078125));
    }
    return _20118;
}

static inline __attribute__((always_inline))
float m_wc_tc_o(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _20150;
    if (m_ph < 0.2800000011920928955078125)
    {
        _20150 = -m_ph;
    }
    else
    {
        _20150 = ((-0.2800000011920928955078125) * (1.0 - m_ph)) / 0.7200000286102294921875;
    }
    return _20150 + 0.14000000059604644775390625;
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
float2 m_tm_terracette(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_terrain_stand_map)
{
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _20553 = (m_share > 0.0) && true;
    bool _20561;
    if (_20553)
    {
        _20561 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _20561 = _20553;
    }
    if (_20561)
    {
        float3 param = m_p;
        float4 param_1 = m_terrain_geology(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map);
        m_share *= m_wc_terracette_soil(param_1);
    }
    if (m_share > 0.0)
    {
        float3 param_2 = m_p;
        m_share *= m_tm_unturned(param_2, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_stand_map);
    }
    float2 param_3 = m_grad;
    float param_4 = m_width;
    float m_eta = m_tm_terracette_eta(param_3, param_4);
    float2 _20588;
    if (m_eta > 0.0)
    {
        float3 param_5 = m_p;
        float2 param_6 = m_grad;
        float param_7 = m_width;
        float param_8 = m_share * m_eta;
        _20588 = m_wc_terracette_step(param_5, param_6, param_7, param_8);
    }
    else
    {
        _20588 = float2(0.0);
    }
    return _20588;
}

static inline __attribute__((always_inline))
float m_tm_terracette_var(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_terrain_stand_map)
{
    float2 param = m_grad;
    float param_1 = m_width;
    float m_eta = m_tm_terracette_eta(param, param_1);
    bool _20613 = m_eta >= 1.0;
    bool _20622;
    if (!_20613)
    {
        _20622 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] <= 0.0;
    }
    else
    {
        _20622 = _20613;
    }
    if (_20622)
    {
        return 0.0;
    }
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _20638;
    if (true)
    {
        _20638 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _20638 = true;
    }
    if (_20638)
    {
        float3 param_2 = m_p;
        float4 param_3 = m_terrain_geology(param_2, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map);
        m_share *= m_wc_terracette_soil(param_3);
    }
    float3 param_4 = m_p;
    m_share *= m_tm_unturned(param_4, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_stand_map);
    float3 param_5 = m_p;
    float2 param_6 = m_grad;
    float param_7 = 0.25 / fast::max(length(m_grad), 0.0500000007450580596923828125);
    float param_8 = m_share;
    float m_sl = length(m_grad) * m_wc_terracette_step(param_5, param_6, param_7, param_8).y;
    return (m_sl * m_sl) * (1.0 - (m_eta * m_eta));
}

static inline __attribute__((always_inline))
float m_tm_cl_seep(thread const float3& m_p, thread const float3& m_n, thread const float& m_fp)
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
    float _14539;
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
            _14539 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _14539 = 0.0;
        }
        m_wb[m_i] = _14539;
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
            bool _14603 = m_fu0 < (m_acc + m_th);
            bool _14611;
            if (!_14603)
            {
                _14611 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _14611 = _14603;
            }
            if (_14611)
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
    int _14632;
    if ((m_bi + 1) < m_nb)
    {
        _14632 = m_bed + 1;
    }
    else
    {
        _14632 = (m_unit + 1) * 8;
    }
    int m_bed_up = _14632;
    float m_below = m_T - (m_fu0 - m_lo);
    float3 param_11 = m_p;
    int param_12 = m_bed_up;
    float3 param_13 = m_p;
    int param_14 = m_bed;
    float m_ledge = 0.3499999940395355224609375 + (0.64999997615814208984375 * fast::clamp(1.5 * (m_tm_cl_proud(param_11, param_12) - m_tm_cl_proud(param_13, param_14)), 0.0, 1.0));
    int param_15 = m_bed;
    int param_16 = 41;
    int param_17 = 3;
    float m_L = 3.0 + (9.0 * m_tm_cl_hash(param_15, param_16, param_17));
    float m_t = m_below / m_L;
    float3 param_18 = float3(m_p.x * 0.20000000298023223876953125, float(m_bed) * 0.5299999713897705078125, m_p.z * 0.20000000298023223876953125);
    float m_group = m_tm_cl_noise(param_18);
    float3 param_19 = m_p;
    float3 param_20 = m_n;
    float param_21 = m_t;
    float param_22 = m_fp;
    float param_23 = (float(m_bed) * 0.37000000476837158203125) + 5.0;
    float param_24 = 0.89999997615814208984375;
    float param_25 = 0.0500000007450580596923828125;
    float param_26 = 0.2199999988079071044921875;
    float m_lines = m_tm_drip(param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26);
    return (((m_ledge * smoothstep(0.0, 0.1500000059604644775390625, m_below)) * (0.550000011920928955078125 + (0.449999988079071044921875 * exp((-2.0) * m_t)))) * m_lines) * smoothstep(0.449999988079071044921875, 0.699999988079071044921875, m_group);
}

static inline __attribute__((always_inline))
float m_wc_varnish(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _22729;
    if (m_mm < 0.0)
    {
        _22729 = 0.0;
    }
    else
    {
        _22729 = 1.0 - smoothstep(180.0, 400.0, m_mm);
    }
    return _22729;
}

static inline __attribute__((always_inline))
float m_wc_cliff_above_foot(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_cliff_foot_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_rect])[2u] > 0.0)
    {
        float2 m_v_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_cliff_rect].xy) / global_shader_uniforms.data[material.m_terrain_cliff_rect].zw;
        bool _22226 = all(m_v_uv > float2(0.0199999995529651641845703125));
        bool _22233;
        if (_22226)
        {
            _22233 = all(m_v_uv < float2(0.980000019073486328125));
        }
        else
        {
            _22233 = _22226;
        }
        if (_22233)
        {
            return m_p.y - m_terrain_cliff_foot_map.sample(SAMPLER_LINEAR_REPEAT, m_v_uv, level(0.0)).x;
        }
    }
    return 1000.0;
}

static inline __attribute__((always_inline))
float m_wc_drip_1d(thread float& m_u, thread const float& m_y, thread const float& m_t, thread const float& m_fp, thread const float& m_seed, thread const float& m_C, thread const float& m_wmin, thread const float& m_wmax)
{
    float3 param = float3(m_u / (3.0 * m_C), m_y * 0.119999997317790985107421875, m_seed);
    m_u += ((0.300000011920928955078125 * m_C) * (m_wc_vn(param) - 0.5));
    float m_ci = floor(m_u / m_C);
    float3 param_1 = float3(m_ci, m_seed, 3.0);
    float m_h1 = m_wc_vn_hash(param_1);
    float3 param_2 = float3(m_ci, m_seed, 5.0);
    float m_h2 = m_wc_vn_hash(param_2);
    float3 param_3 = float3(m_ci, m_seed, 7.0);
    float m_h3 = m_wc_vn_hash(param_3);
    float3 param_4 = float3(m_ci, m_seed, 11.0);
    float m_h4 = m_wc_vn_hash(param_4);
    float m_tt = m_t / (0.25 + (0.75 * mix(m_h4, m_h3, 0.699999988079071044921875)));
    float m_present = step(0.4000000059604644775390625, m_h1) * step(m_tt, 1.0);
    float3 param_5 = float3(m_ci * 3.099999904632568359375, m_y / 0.89999997615814208984375, m_seed + 2.0);
    float m_w = (mix(m_wmin, m_wmax, m_h3 * m_h3) * (1.0 - (0.699999988079071044921875 * smoothstep(0.300000011920928955078125, 1.0, m_tt)))) * (0.60000002384185791015625 + (0.800000011920928955078125 * m_wc_vn(param_5)));
    float3 param_6 = float3(m_ci * 5.69999980926513671875, m_y / 1.7999999523162841796875, m_seed + 4.0);
    float m_centre = (((m_ci + 0.1500000059604644775390625) + (0.699999988079071044921875 * m_h2)) * m_C) + ((0.4000000059604644775390625 * m_C) * (m_wc_vn(param_6) - 0.5));
    float m_aa = fast::max(fast::max(0.5 * m_fp, 0.1500000059604644775390625 * m_w), 0.00200000009499490261077880859375);
    float m_cov = (((m_present * (0.550000011920928955078125 + (0.449999988079071044921875 * m_h3))) * (1.0 - (0.699999988079071044921875 * smoothstep(0.0, 1.0, m_tt)))) * fast::max(fast::min(m_centre + (0.5 * m_w), m_u + m_aa) - fast::max(m_centre - (0.5 * m_w), m_u - m_aa), 0.0)) / (2.0 * m_aa);
    float m_mean = ((0.300000011920928955078125 * (m_wmin + m_wmax)) / m_C) * (1.0 - smoothstep(0.3499999940395355224609375, 1.0, m_t));
    return mix(m_cov, m_mean, smoothstep(0.300000011920928955078125 * m_C, m_C, m_fp));
}

static inline __attribute__((always_inline))
float m_wc_drip(thread const float3& m_p, thread const float3& m_n, thread const float& m_t, thread const float& m_fp, thread const float& m_seed, thread const float& m_C, thread const float& m_wmin, thread const float& m_wmax)
{
    float m_k = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, abs(m_n.x) / ((abs(m_n.x) + abs(m_n.z)) + 9.9999997473787516355514526367188e-06));
    float _22432;
    if (m_k < 1.0)
    {
        float param = m_p.x;
        float param_1 = m_p.y;
        float param_2 = m_t;
        float param_3 = m_fp;
        float param_4 = m_seed;
        float param_5 = m_C;
        float param_6 = m_wmin;
        float param_7 = m_wmax;
        float _22453 = m_wc_drip_1d(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
        _22432 = _22453;
    }
    else
    {
        _22432 = 0.0;
    }
    float m_a = _22432;
    float _22459;
    if (m_k > 0.0)
    {
        float param_8 = m_p.z;
        float param_9 = m_p.y;
        float param_10 = m_t;
        float param_11 = m_fp;
        float param_12 = m_seed + 17.0;
        float param_13 = m_C;
        float param_14 = m_wmin;
        float param_15 = m_wmax;
        float _22481 = m_wc_drip_1d(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        _22459 = _22481;
    }
    else
    {
        _22459 = 0.0;
    }
    float m_b = _22459;
    return mix(m_a, m_b, m_k);
}

static inline __attribute__((always_inline))
float4 m_wc_cliff_varnish(thread const float3& m_p, thread const float3& m_n, thread const float& m_fp, thread const float& m_k, thread const float& m_shade, thread const float& m_wall, thread const float& m_amount, thread const float& m_above_foot)
{
    float m_vv = fast::clamp(m_amount, 0.0, 1.0);
    if (m_vv <= 0.0)
    {
        return float4(1.0, 1.0, 1.0, 0.0);
    }
    float3 param = float3(m_p.x / 40.0, 0.0, m_p.z / 40.0) + float3(41.0);
    float m_v_sy = m_p.y + (10.0 * m_wc_vn(param));
    float m_v_band = floor(m_v_sy / 60.0);
    float m_v_below = 60.0 * (1.0 - fract(m_v_sy / 60.0));
    float3 param_1 = float3(m_v_band, 83.0, 0.0);
    float m_v_run = 35.0 + (45.0 * m_wc_vn_hash(param_1));
    float3 param_2 = m_p;
    float3 param_3 = m_n;
    float param_4 = m_v_below / m_v_run;
    float param_5 = m_fp;
    float param_6 = (m_v_band * 2.2999999523162841796875) + 97.0;
    float param_7 = 7.0;
    float param_8 = 0.5;
    float param_9 = 6.0;
    float m_curtain = m_wc_drip(param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9);
    float3 param_10 = m_p;
    float3 param_11 = m_n;
    float param_12 = m_v_below / (0.60000002384185791015625 * m_v_run);
    float param_13 = m_fp;
    float param_14 = (m_v_band * 3.099999904632568359375) + 151.0;
    float param_15 = 2.5;
    float param_16 = 0.1500000059604644775390625;
    float param_17 = 1.2000000476837158203125;
    m_curtain = fast::max(m_curtain, 0.699999988079071044921875 * m_wc_drip(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17));
    float3 param_18 = float3(m_p.x / 18.0, m_v_band * 1.7000000476837158203125, m_p.z / 18.0) + float3(23.0);
    m_curtain *= smoothstep(0.20000000298023223876953125, 0.4000000059604644775390625, m_wc_vn(param_18));
    m_curtain = smoothstep(0.02999999932944774627685546875, 0.3499999940395355224609375, m_curtain);
    m_curtain *= ((1.0 - (0.3499999940395355224609375 * m_shade)) * m_wall);
    float3 param_19 = (m_p / float3(7.0)) + float3(31.0);
    float m_film = 0.5 + (0.5 * mix(0.5, m_wc_vn(param_19), m_k));
    float3 param_20 = float3(m_p.x / 11.0, 0.0, m_p.z / 11.0) + float3(7.0);
    float m_iron = fast::clamp((1.0 - smoothstep(1.5 + (2.5 * m_wc_vn(param_20)), 7.0, m_above_foot)) * smoothstep(-0.5, 0.5, m_above_foot), 0.0, 1.0);
    float3 param_21 = (m_p * 0.699999988079071044921875) + float3(13.0);
    float m_v_n = mix(0.5, m_wc_vn(param_21), m_k);
    float3 m_f = mix(float3(1.0), float3(0.62000000476837158203125, 0.560000002384185791015625, 0.5), float3((m_vv * m_film) * (1.0 - m_iron)));
    m_f *= mix(float3(1.0), float3(0.85000002384185791015625, 0.519999980926513671875, 0.300000011920928955078125) * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_v_n)), float3((m_vv * 0.75) * m_iron));
    m_f *= mix(float3(1.0), float3(0.070000000298023223876953125, 0.0599999986588954925537109375, 0.054999999701976776123046875) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_v_n)), float3((m_vv * m_curtain) * (1.0 - m_iron)));
    return float4(m_f, (m_vv * m_curtain) * (1.0 - m_iron));
}

static inline __attribute__((always_inline))
float m_tm_ros_dens(thread const float2& m_c, thread const float& m_w3, thread const float& m_shift)
{
    float3 param = float3(m_c * 0.2199999988079071044921875, m_w3 * 0.2199999988079071044921875) + float3(13.0);
    float3 param_1 = float3(m_c * 0.800000011920928955078125, m_w3 * 0.800000011920928955078125) + float3(19.0);
    return 0.9700000286102294921875 * smoothstep(0.5 - m_shift, 0.579999983310699462890625 - m_shift, (0.699999988079071044921875 * m_tm_vn(param)) + (0.300000011920928955078125 * m_tm_vn(param_1)));
}

static inline __attribute__((always_inline))
float4 m_tm_rosettes(thread const float2& m_q, thread const float& m_w3, thread const float& m_shift, thread const float& m_yellow_bias, thread const float& m_fp)
{
    float2 m_g = m_q / float2(0.1500000059604644775390625);
    float2 m_i = floor(m_g);
    float m_aa = fast::max(m_fp, 0.00200000009499490261077880859375);
    float m_close = 1.0 - smoothstep(0.02999999932944774627685546875, 0.119999997317790985107421875, m_fp);
    float3 param = float3(m_q * 7.0, m_w3 * 7.0) + float3(5.0);
    float3 param_1 = float3(m_q * 22.0, m_w3 * 22.0) + float3(9.0);
    float m_lobe = ((m_tm_vn(param) - 0.5) * 0.1599999964237213134765625) + (((m_tm_vn(param_1) - 0.5) * 0.0599999986588954925537109375) * m_close);
    float m_e = 1000.0;
    float m_best = 1000.0;
    float m_yel = 0.0;
    float m_tone = 1.0;
    float m_rel = 1.0;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_k = -1; m_k <= 1; m_k++)
        {
            float2 m_c = m_i + float2(float(m_j), float(m_k));
            float3 param_2 = float3(m_c, 91.0);
            float m_h0 = m_tm_vn_hash(param_2);
            float2 param_3 = (m_c + float2(0.5)) * 0.1500000059604644775390625;
            float param_4 = m_w3;
            float param_5 = m_shift;
            if (m_h0 < m_tm_ros_dens(param_3, param_4, param_5))
            {
                float3 param_6 = float3(m_c, 93.0);
                float m_h1 = m_tm_vn_hash(param_6);
                float3 param_7 = float3(m_c, 95.0);
                float m_h2 = m_tm_vn_hash(param_7);
                float3 param_8 = float3(m_c, 97.0);
                float m_h3 = m_tm_vn_hash(param_8);
                float2 m_d = (m_g - ((m_c + float2(0.1500000059604644775390625)) + (float2(m_h1, m_h2) * 0.699999988079071044921875))) * 0.1500000059604644775390625;
                float m_rad = 0.0500000007450580596923828125 + (0.0599999986588954925537109375 * m_h3);
                float m_ei = (length(m_d) - m_rad) + (m_lobe * fast::min(m_rad * 2.5, 1.0));
                float m_hk = fast::clamp(0.5 + ((0.5 * (m_e - m_ei)) / 0.039999999105930328369140625), 0.0, 1.0);
                m_e = mix(m_e, m_ei, m_hk) - ((0.039999999105930328369140625 * m_hk) * (1.0 - m_hk));
                if (m_ei < m_best)
                {
                    m_best = m_ei;
                    m_yel = step(1.0 - m_yellow_bias, fract((m_h0 * 17.299999237060546875) + m_h3)) * step(0.3499999940395355224609375, m_h3);
                    m_tone = 0.819999992847442626953125 + (0.300000011920928955078125 * fract((m_h1 * 31.700000762939453125) + m_h2));
                    m_rel = fast::clamp(length(m_d) / fast::max(m_rad, 0.001000000047497451305389404296875), 0.0, 1.0);
                }
            }
        }
    }
    float m_cov = 1.0 - smoothstep(-m_aa, m_aa, m_e);
    float m_band = ((1.0 - smoothstep(0.0, fast::max(0.02999999932944774627685546875, 1.5 * m_aa), -m_e)) * m_cov) * (1.0 - smoothstep(0.0500000007450580596923828125, 0.20000000298023223876953125, m_fp));
    m_tone *= (1.0 + (0.180000007152557373046875 * (1.0 - smoothstep(0.0, 0.699999988079071044921875, m_rel))));
    float4 m_r = float4(m_cov, m_yel, m_band, m_tone);
    float m_far = smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_fp / 0.1500000059604644775390625);
    float4 _19181;
    if (m_far > 0.0)
    {
        float2 param_9 = m_q;
        float param_10 = m_w3;
        float param_11 = m_shift;
        _19181 = mix(m_r, float4(0.550000011920928955078125 * m_tm_ros_dens(param_9, param_10, param_11), m_yellow_bias * 0.60000002384185791015625, 0.0, 1.0), float4(m_far));
    }
    else
    {
        _19181 = m_r;
    }
    return _19181;
}

static inline __attribute__((always_inline))
m_TmRdNear m_tm_rd_near_none()
{
    m_TmRdNear m_n;
    m_n.m_q0 = float3(0.0);
    m_n.m_reach = -1.0;
    m_n.m_c0 = float4(0.0);
    m_n.m_c1 = float4(0.0);
    m_n.m_c2 = float4(0.0);
    m_n.m_c3 = float4(0.0);
    return m_n;
}

static inline __attribute__((always_inline))
float m_tm_rd_clamp(thread const float& m_w, thread const float& m_per)
{
    return 1.0 - smoothstep(0.25, 0.5, m_w / m_per);
}

static inline __attribute__((always_inline))
float3 sun_direction(constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights)
{
    if (scene_data_block.data.directional_light_count == 0u)
    {
        return float3(0.0);
    }
    float4x4 _1427 = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3x3 inv_view = float3x3(_1427[0].xyz, _1427[1].xyz, _1427[2].xyz);
    return fast::normalize(inv_view * float3(directional_lights.data[0].direction));
}

static inline __attribute__((always_inline))
float3 relief_sun_direction(constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights)
{
    return sun_direction(scene_data_block, directional_lights);
}

static inline __attribute__((always_inline))
float3 m_tm_rd_hash3(thread const float3& m_p)
{
    uint3 m_v = (uint3(int3(floor(m_p))) * uint3(1664525u)) + uint3(1013904223u);
    m_v.x += (m_v.y * m_v.z);
    m_v.y += (m_v.z * m_v.x);
    m_v.z += (m_v.x * m_v.y);
    m_v ^= (m_v >> uint3(16u));
    m_v.x += (m_v.y * m_v.z);
    m_v.y += (m_v.z * m_v.x);
    m_v.z += (m_v.x * m_v.y);
    return float3(m_v) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float m_tm_rd_noise(thread const float3& m_p)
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
        m_r += (m_tm_rd_hash3(param).x * ((m_w.x * m_w.y) * m_w.z));
    }
    return m_r;
}

static inline __attribute__((always_inline))
float3 m_tm_rd_stone_warp(thread const float3& m_q)
{
    float3 param = m_q * 0.37000000476837158203125;
    float3 param_1 = (m_q * 0.4099999964237213134765625) + float3(5.0);
    float3 param_2 = (m_q * 0.3300000131130218505859375) + float3(9.0);
    return (float3(m_tm_rd_noise(param), m_tm_rd_noise(param_1), m_tm_rd_noise(param_2)) - float3(0.5)) * 0.89999997615814208984375;
}

static inline __attribute__((always_inline))
float m_tm_rd_near_pick(thread const m_TmRdNear& m_n, thread const float3& m_q, thread float4& m_a, thread float4& m_b)
{
    float4 m_o = float4(m_q - m_n.m_q0, 0.0);
    float4 m_c0 = m_n.m_c0 - m_o;
    float4 m_c1 = m_n.m_c1 - m_o;
    float4 m_c2 = m_n.m_c2 - m_o;
    float4 m_c3 = m_n.m_c3 - m_o;
    float4 m_dd = float4(dot(m_c0.xyz, m_c0.xyz), dot(m_c1.xyz, m_c1.xyz), dot(m_c2.xyz, m_c2.xyz), dot(m_c3.xyz, m_c3.xyz));
    bool m_sw = m_dd.y < m_dd.x;
    m_a = m_sw ? m_c1 : m_c0;
    m_b = m_sw ? m_c0 : m_c1;
    float m_da = fast::min(m_dd.x, m_dd.y);
    float m_db = fast::max(m_dd.x, m_dd.y);
    bool m_n1 = m_dd.z < m_da;
    bool m_n2 = m_dd.z < m_db;
    float4 _16903;
    if (m_n1)
    {
        _16903 = m_a;
    }
    else
    {
        _16903 = m_n2 ? m_c2 : m_b;
    }
    m_b = _16903;
    float _16914;
    if (m_n1)
    {
        _16914 = m_da;
    }
    else
    {
        float _16920;
        if (m_n2)
        {
            _16920 = m_dd.z;
        }
        else
        {
            _16920 = m_db;
        }
        _16914 = _16920;
    }
    m_db = _16914;
    m_a = m_n1 ? m_c2 : m_a;
    m_da = fast::min(m_da, m_dd.z);
    m_n1 = m_dd.w < m_da;
    m_n2 = m_dd.w < m_db;
    float4 _16946;
    if (m_n1)
    {
        _16946 = m_a;
    }
    else
    {
        _16946 = m_n2 ? m_c3 : m_b;
    }
    m_b = _16946;
    float _16957;
    if (m_n1)
    {
        _16957 = m_da;
    }
    else
    {
        float _16963;
        if (m_n2)
        {
            _16963 = m_dd.w;
        }
        else
        {
            _16963 = m_db;
        }
        _16957 = _16963;
    }
    m_db = _16957;
    m_a = m_n1 ? m_c3 : m_a;
    return (m_n.m_reach - length(m_o.xyz)) - sqrt(m_db);
}

static inline __attribute__((always_inline))
float4 m_tm_rd_near_cell(thread const float3& m_p, thread const float3& m_f, thread const int& m_i)
{
    float3 m_o = float3(float(spvSMod(m_i, 3)), float(spvSMod(m_i / 3, 3)), float(m_i / 9)) - float3(1.0);
    float3 param = m_p + m_o;
    float3 m_hsh = m_tm_rd_hash3(param);
    return float4(((m_o + (m_hsh * 0.800000011920928955078125)) + float3(0.100000001490116119384765625)) - m_f, m_hsh.x);
}

static inline __attribute__((always_inline))
m_TmRdNear m_tm_rd_near(thread const float3& m_p)
{
    float3 m_i = floor(m_p);
    float3 m_f = fract(m_p);
    uint4 m_k = uint4(2130706432u);
    uint m_k5 = 2130706432u;
    for (int m_c = 0; m_c < 27; m_c++)
    {
        float3 param = m_i;
        float3 param_1 = m_f;
        int param_2 = m_c;
        float4 m_a = m_tm_rd_near_cell(param, param_1, param_2);
        uint m_key = (as_type<uint>(dot(m_a.xyz, m_a.xyz)) & 4294967264u) | uint(m_c);
        uint m_lo = min(m_k.x, m_key);
        m_key = max(m_k.x, m_key);
        m_k.x = m_lo;
        m_lo = min(m_k.y, m_key);
        m_key = max(m_k.y, m_key);
        m_k.y = m_lo;
        m_lo = min(m_k.z, m_key);
        m_key = max(m_k.z, m_key);
        m_k.z = m_lo;
        m_lo = min(m_k.w, m_key);
        m_key = max(m_k.w, m_key);
        m_k.w = m_lo;
        m_k5 = min(m_k5, m_key);
    }
    m_TmRdNear m_n;
    m_n.m_q0 = m_p;
    float3 param_3 = m_i;
    float3 param_4 = m_f;
    int param_5 = int(m_k.x & 31u);
    m_n.m_c0 = m_tm_rd_near_cell(param_3, param_4, param_5);
    float3 param_6 = m_i;
    float3 param_7 = m_f;
    int param_8 = int(m_k.y & 31u);
    m_n.m_c1 = m_tm_rd_near_cell(param_6, param_7, param_8);
    float3 param_9 = m_i;
    float3 param_10 = m_f;
    int param_11 = int(m_k.z & 31u);
    m_n.m_c2 = m_tm_rd_near_cell(param_9, param_10, param_11);
    float3 param_12 = m_i;
    float3 param_13 = m_f;
    int param_14 = int(m_k.w & 31u);
    m_n.m_c3 = m_tm_rd_near_cell(param_12, param_13, param_14);
    float3 m_m = fast::min(m_f, float3(1.0) - m_f);
    m_n.m_reach = fast::min(sqrt(as_type<float>(m_k5 & 4294967264u)), 1.10000002384185791015625 + fast::min(m_m.x, fast::min(m_m.y, m_m.z)));
    return m_n;
}

static inline __attribute__((always_inline))
void m_tm_rd_near_get(thread m_TmRdNear& m_n, thread const float3& m_q, thread float4& m_a, thread float4& m_b)
{
    m_TmRdNear param = m_n;
    float3 param_1 = m_q;
    float4 param_2;
    float4 param_3;
    float _16993 = m_tm_rd_near_pick(param, param_1, param_2, param_3);
    m_a = param_2;
    m_b = param_3;
    if (_16993 < 0.0)
    {
        float3 param_4 = m_q;
        m_n = m_tm_rd_near(param_4);
        m_TmRdNear param_5 = m_n;
        float3 param_6 = m_q;
        float4 param_7;
        float4 param_8;
        float _17008 = m_tm_rd_near_pick(param_5, param_6, param_7, param_8);
        m_a = param_7;
        m_b = param_8;
    }
}

static inline __attribute__((always_inline))
float3 m_tm_rd_chip_cells(thread const float3& m_q)
{
    return (m_q * 2.5) + float3(31.0);
}

static inline __attribute__((always_inline))
float m_tm_rd_stone1(thread const float4& m_a, thread const float4& m_b, thread const float& m_fill, thread const float& m_side, thread float& m_se)
{
    float m_h2 = fract(m_a.w * 17.3099994659423828125);
    float m_h4 = fract(m_a.w * 41.369998931884765625);
    m_se = dot((m_a.xyz + m_b.xyz) * 0.5, fast::normalize((m_b.xyz - m_a.xyz) + float3(9.9999997473787516355514526367188e-06))) - mix(0.0599999986588954925537109375, 0.23999999463558197021484375, m_h2 * m_h2);
    if (m_h4 > m_fill)
    {
        m_se = -0.5;
        return 0.0;
    }
    float3 m_g1 = (float3(fract(m_a.w * 5.769999980926513671875), fract(m_a.w * 9.13000011444091796875), fract(m_a.w * 3.71000003814697265625)) - float3(0.5)) * 3.400000095367431640625;
    float3 m_g2 = (float3(fract(m_a.w * 2.309999942779541015625), fract(m_a.w * 6.530000209808349609375), fract(m_a.w * 11.8999996185302734375)) - float3(0.5)) * 3.400000095367431640625;
    float m_top = (0.3499999940395355224609375 + (0.550000011920928955078125 * (1.0 - m_h2))) + fast::min(dot(-m_a.xyz, m_g1), dot(-m_a.xyz, m_g2) + 0.119999997317790985107421875);
    float m_sb = fast::clamp(m_se / m_side, 0.0, 1.0);
    return (fast::clamp(m_top, 0.1500000059604644775390625, 1.0) * m_sb) * (2.0 - m_sb);
}

static inline __attribute__((always_inline))
float3 m_tm_rd_pom(thread const float3& m_p, thread const float3& m_n, thread const float3& m_v, thread const float& m_h, thread const float& m_j, thread float& m_kc, thread const float& m_fp, thread const float3& m_l, thread const float& m_sun_e, thread m_TmRdNear& m_big, thread m_TmRdNear& m_chip, thread float& m_depth, thread float& m_sun, constant MaterialUniforms& material)
{
    float m_cells = 1.0 / (0.449999988079071044921875 * material.m_tm_rock_detail_scale);
    float m_down = fast::max(-dot(m_v, m_n), 0.07999999821186065673828125);
    float3 m_lat = m_v - (m_n * dot(m_v, m_n));
    float m_t_max = fast::min(m_h / m_down, (0.5 * material.m_tm_rock_detail_scale) / fast::max(length(m_lat), 9.9999997473787516355514526367188e-05));
    int m_steps = clamp(int((m_t_max * length(m_lat)) / fast::max(0.0030000000260770320892333984375 * material.m_tm_rock_detail_scale, m_fp)) + 8, 12, 96);
    float m_side = 0.0500000007450580596923828125;
    float m_t0 = 0.0;
    float m_d0 = 0.0;
    float m_s0 = 0.0;
    float m_t1 = 0.0;
    float m_d1 = 0.0;
    float m_s1 = 0.0;
    float m_up = dot(m_l, m_n);
    float m_latl = 1.0;
    float m_st = 1.0;
    float m_off = 0.0;
    float3 m_p0 = m_p;
    float3 m_hit = m_p;
    m_depth = 0.0;
    m_sun = 1.0;
    float3 param = m_p * m_cells;
    float3 m_w0 = m_tm_rd_stone_warp(param);
    float3 m_wm = float3(0.0);
    float3 m_w1 = float3(0.0);
    bool m_fresh = true;
    int m_mode = 0;
    int m_i = 1;
    float _17325;
    float _17342;
    float4 m_a;
    float4 m_b;
    float4 param_5;
    float4 param_6;
    float4 param_10;
    float4 param_11;
    float4 param_14;
    float4 param_15;
    float param_20;
    float4 param_24;
    float4 param_25;
    float param_30;
    float _17508;
    for (int m_k = 0; (m_k < 160) && (m_mode < 3); m_k++)
    {
        if (m_fresh)
        {
            m_fresh = false;
            float3 param_1 = (m_p0 + (m_lat * (0.5 * m_t_max))) * m_cells;
            m_wm = m_tm_rd_stone_warp(param_1);
            float3 param_2 = (m_p0 + (m_lat * m_t_max)) * m_cells;
            m_w1 = m_tm_rd_stone_warp(param_2);
        }
        for (int m_m = 0; m_m < 160; m_m++)
        {
            if (m_mode == 0)
            {
                _17325 = (m_t_max * ((float(m_i) - 1.0) + m_j)) / float(m_steps - 1);
            }
            else
            {
                if (m_mode == 1)
                {
                    _17342 = 0.5 * (m_t0 + m_t1);
                }
                else
                {
                    _17342 = fast::min((((float(m_i) - m_off) + 0.5) * m_st) / m_latl, m_t_max);
                }
                _17325 = _17342;
            }
            float m_t = _17325;
            float m_u = m_t / m_t_max;
            float3 m_q = ((((m_p0 + (m_lat * m_t)) * m_cells) + (m_w0 * ((1.0 - m_u) * (1.0 - (2.0 * m_u))))) + (m_wm * ((4.0 * m_u) * (1.0 - m_u)))) + (m_w1 * (m_u * ((2.0 * m_u) - 1.0)));
            if (m_m == 0)
            {
                m_TmRdNear param_3 = m_big;
                float3 param_4 = m_q;
                m_tm_rd_near_get(param_3, param_4, param_5, param_6);
                m_big = param_3;
                m_a = param_5;
                m_b = param_6;
                if (m_kc > 0.0)
                {
                    float3 param_7 = m_q;
                    m_TmRdNear param_8 = m_chip;
                    float3 param_9 = m_tm_rd_chip_cells(param_7);
                    m_tm_rd_near_get(param_8, param_9, param_10, param_11);
                    m_chip = param_8;
                    m_a = param_10;
                    m_b = param_11;
                }
            }
            m_TmRdNear param_12 = m_big;
            float3 param_13 = m_q;
            float _17438 = m_tm_rd_near_pick(param_12, param_13, param_14, param_15);
            m_a = param_14;
            m_b = param_15;
            if ((_17438 < 0.0) && (m_m > 0))
            {
                break;
            }
            float4 param_16 = m_a;
            float4 param_17 = m_b;
            float param_18 = 0.550000011920928955078125;
            float param_19 = m_side;
            float _17458 = m_tm_rd_stone1(param_16, param_17, param_18, param_19, param_20);
            float m_se = param_20;
            float m_top = _17458;
            if ((m_se <= 0.0500000007450580596923828125) && (m_kc > 0.0))
            {
                float3 param_21 = m_q;
                m_TmRdNear param_22 = m_chip;
                float3 param_23 = m_tm_rd_chip_cells(param_21);
                float _17475 = m_tm_rd_near_pick(param_22, param_23, param_24, param_25);
                m_a = param_24;
                m_b = param_25;
                if ((_17475 < 0.0) && (m_m > 0))
                {
                    break;
                }
                float4 param_26 = m_a;
                float4 param_27 = m_b;
                float param_28 = 0.60000002384185791015625;
                float param_29 = m_side;
                float _17496 = m_tm_rd_stone1(param_26, param_27, param_28, param_29, param_30);
                m_se = param_30;
                m_top = fast::max(m_top, (0.449999988079071044921875 * m_kc) * _17496);
            }
            float m_s = m_h * (1.0 - m_top);
            if (m_mode == 2)
            {
                _17508 = m_depth - (m_t * m_up);
            }
            else
            {
                _17508 = m_t * m_down;
            }
            float m_d = _17508;
            m_i++;
            if (m_mode == 2)
            {
                float m_w = fast::max(m_t * 0.02999999932944774627685546875, m_sun_e);
                m_sun = fast::min(m_sun, smoothstep(-m_w, m_w, (m_s - m_d) + (0.00200000009499490261077880859375 * material.m_tm_rock_detail_scale)));
                if (m_i > m_steps)
                {
                    m_mode = 3;
                    break;
                }
                continue;
            }
            if (m_d >= m_s)
            {
                m_t1 = m_t;
                m_d1 = m_d;
                m_s1 = m_s;
            }
            else
            {
                m_t0 = m_t;
                m_d0 = m_d;
                m_s0 = m_s;
            }
            float m_th = m_t_max;
            if (m_mode == 0)
            {
                if (m_d >= m_s)
                {
                    m_mode = 1;
                    m_i = 0;
                    continue;
                }
                if (m_i <= m_steps)
                {
                    continue;
                }
            }
            else
            {
                if (m_i < 4)
                {
                    continue;
                }
                m_th = mix(m_t0, m_t1, fast::clamp((m_s0 - m_d0) / fast::max((m_s0 - m_d0) - (m_s1 - m_d1), 9.9999997473787516355514526367188e-06), 0.0, 1.0));
            }
            m_hit = m_p + (m_lat * m_th);
            m_depth = m_th * m_down;
            float3 m_l_lat = m_l - (m_n * m_up);
            m_latl = length(m_l_lat);
            bool _17626 = (dot(m_l, m_l) < 0.5) || (m_up <= 0.0199999995529651641845703125);
            bool _17632;
            if (!_17626)
            {
                _17632 = m_depth <= 9.9999997473787516355514526367188e-05;
            }
            else
            {
                _17632 = _17626;
            }
            if (_17632 || (m_latl < 0.001000000047497451305389404296875))
            {
                m_mode = 3;
                break;
            }
            m_mode = 2;
            m_i = 1;
            m_fresh = true;
            m_u = m_th / m_t_max;
            m_w0 = ((m_w0 * ((1.0 - m_u) * (1.0 - (2.0 * m_u)))) + (m_wm * ((4.0 * m_u) * (1.0 - m_u)))) + (m_w1 * (m_u * ((2.0 * m_u) - 1.0)));
            m_p0 = m_hit;
            m_lat = m_l_lat;
            m_t_max = fast::min(m_depth / m_up, (0.5 * material.m_tm_rock_detail_scale) / m_latl);
            m_kc = 1.0;
            m_side = 0.1500000059604644775390625;
            m_st = 0.00999999977648258209228515625 * material.m_tm_rock_detail_scale;
            m_off = fract(dot(m_hit, m_l_lat / float3(m_latl)) / m_st);
            m_steps = min((int(ceil((m_t_max * m_latl) / m_st)) + 1), 32);
            break;
        }
    }
    m_sun = mix(1.0, m_sun, smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, m_h / (0.300000011920928955078125 * material.m_tm_rock_detail_scale)));
    return m_hit;
}

static inline __attribute__((always_inline))
float4 m_tm_rd_block(thread const float3& m_q, thread const float& m_h, thread const float3& m_c)
{
    float3 m_bh = float3(m_h, fract(m_h * 7.13000011444091796875), fract(m_h * 13.69999980926513671875));
    float3 param = (m_q * 0.60000002384185791015625) + (m_bh * 40.0);
    float m_tilt = (m_tm_rd_noise(param) - 0.5) * 0.119999997317790985107421875;
    float3 m_bg = (float3(m_bh.y, m_bh.z, fract(m_h * 29.299999237060546875)) - float3(0.5)) * float3(0.14000000059604644775390625, 0.07999999821186065673828125, 0.14000000059604644775390625);
    float m_facet = dot((-m_c) * float3(2.599999904632568359375, 1.2999999523162841796875, 3.400000095367431640625), m_bg);
    return float4((((m_bh.x - 0.5) * 0.0500000007450580596923828125) + m_tilt) + m_facet, m_h, 0.0, 0.0);
}

static inline __attribute__((always_inline))
float m_tm_rd_stone(thread const float3& m_p, thread const float& m_kc, thread const float& m_side, thread m_TmRdNear& m_big, thread m_TmRdNear& m_chip, thread float& m_id, thread float& m_se, constant MaterialUniforms& material)
{
    float3 m_q = m_p / float3(0.449999988079071044921875 * material.m_tm_rock_detail_scale);
    float3 param = m_q;
    m_q += m_tm_rd_stone_warp(param);
    m_TmRdNear param_1 = m_big;
    float3 param_2 = m_q;
    float4 param_3;
    float4 param_4;
    m_tm_rd_near_get(param_1, param_2, param_3, param_4);
    m_big = param_1;
    float4 m_a = param_3;
    float4 m_b = param_4;
    m_id = m_a.w;
    float4 param_5 = m_a;
    float4 param_6 = m_b;
    float param_7 = 0.550000011920928955078125;
    float param_8 = m_side;
    float param_9;
    float _17749 = m_tm_rd_stone1(param_5, param_6, param_7, param_8, param_9);
    m_se = param_9;
    float m_top = _17749;
    if ((m_se > 0.0500000007450580596923828125) || (m_kc <= 0.0))
    {
        return m_top;
    }
    float3 param_10 = m_q;
    m_TmRdNear param_11 = m_chip;
    float3 param_12 = m_tm_rd_chip_cells(param_10);
    float4 param_13;
    float4 param_14;
    m_tm_rd_near_get(param_11, param_12, param_13, param_14);
    m_chip = param_11;
    m_a = param_13;
    m_b = param_14;
    float4 param_15 = m_a;
    float4 param_16 = m_b;
    float param_17 = 0.60000002384185791015625;
    float param_18 = m_side;
    float param_19;
    float _17784 = m_tm_rd_stone1(param_15, param_16, param_17, param_18, param_19);
    float m_se2 = param_19;
    float m_small = (0.449999988079071044921875 * m_kc) * _17784;
    float _17790;
    if (m_small > m_top)
    {
        _17790 = m_a.w;
    }
    else
    {
        _17790 = m_id;
    }
    m_id = _17790;
    m_se = fast::max(m_se, m_se2 / 2.5);
    return fast::max(m_top, m_small);
}

static inline __attribute__((always_inline))
float2 m_tm_rd_height(thread const float3& m_p, thread const float& m_face, thread const float& m_scree, thread const float& m_blocks, thread const float3& m_dx, thread const float3& m_dy, thread m_TmRdNear& m_face_n, thread m_TmRdNear& m_big, thread m_TmRdNear& m_chip, constant MaterialUniforms& material)
{
    float m_hgt = 0.0;
    float m_shade = 1.0;
    float m_wmax = fast::max(length(m_dx), length(m_dy)) / material.m_tm_rock_detail_scale;
    if (m_face > 0.0)
    {
        float3 m_q = m_p / float3(material.m_tm_rock_detail_scale);
        float3 param = m_q * 0.20999999344348907470703125;
        float3 param_1 = (m_q * 0.23000000417232513427734375) + float3(3.0);
        float3 param_2 = (m_q * 0.189999997615814208984375) + float3(7.0);
        float3 m_warp = float3(m_tm_rd_noise(param), m_tm_rd_noise(param_1), m_tm_rd_noise(param_2)) - float3(0.5);
        float3 m_bq = float3(dot(m_q.xz, float2(0.765999972820281982421875, 0.64300000667572021484375)) / 2.599999904632568359375, m_q.y / 1.2999999523162841796875, dot(m_q.xz, float2(-0.64300000667572021484375, 0.765999972820281982421875)) / 3.400000095367431640625) + (m_warp * float3(0.3499999940395355224609375, 0.5, 0.3499999940395355224609375));
        m_TmRdNear param_3 = m_face_n;
        float3 param_4 = m_bq;
        float4 param_5;
        float4 param_6;
        m_tm_rd_near_get(param_3, param_4, param_5, param_6);
        m_face_n = param_3;
        float4 m_bc = param_5;
        float4 m_bc2 = param_6;
        float3 m_bn = fast::normalize((m_bc2.xyz - m_bc.xyz) + float3(9.9999997473787516355514526367188e-06));
        float m_d = (0.5 * (length(m_bc2.xyz) - length(m_bc.xyz))) * 2.2000000476837158203125;
        float m_pair = fract(sin(dot(float2(fast::min(m_bc.w, m_bc2.w), fast::max(m_bc.w, m_bc2.w)), float2(127.09999847412109375, 311.70001220703125))) * 43758.546875);
        float m_bed = smoothstep(0.550000011920928955078125, 0.85000002384185791015625, abs(m_bn.y));
        float m_vert = 1.0 - smoothstep(0.100000001490116119384765625, 0.25, abs(m_bn.y));
        float m_set_k = fast::max(smoothstep(0.800000011920928955078125, 0.920000016689300537109375, abs(m_bn.y)), m_vert);
        float3 param_7 = (m_q * 0.449999988079071044921875) + float3(31.0);
        float m_persist = smoothstep(0.449999988079071044921875, 0.60000002384185791015625, m_tm_rd_noise(param_7));
        float m_open = (smoothstep(0.0, 0.25, mix(0.550000011920928955078125, 0.89999997615814208984375, m_bed) - m_pair) * m_set_k) * m_persist;
        float3 param_8 = (m_q * 0.89999997615814208984375) + float3(11.0);
        float m_cw = mix(0.0, mix(0.00999999977648258209228515625, 0.070000000298023223876953125, m_tm_rd_noise(param_8)), m_open);
        float m_pw = m_wmax + 0.00999999977648258209228515625;
        float m_cov = fast::clamp((fast::min(m_d + (0.5 * m_pw), 0.5 * m_cw) - fast::max(m_d - (0.5 * m_pw), (-0.5) * m_cw)) / m_pw, 0.0, 1.0);
        float param_9 = m_wmax;
        float param_10 = 1.2000000476837158203125;
        float m_kb = m_tm_rd_clamp(param_9, param_10);
        float m_crack_shade = mix(1.0, mix(1.0, mix(0.89999997615814208984375, 0.7799999713897705078125, m_open), m_cov) / 0.9927999973297119140625, m_kb);
        float param_11 = m_wmax;
        float param_12 = 0.20000000298023223876953125;
        float m_kc = m_tm_rd_clamp(param_11, param_12);
        float3 param_13 = m_q;
        float param_14 = m_bc.w;
        float3 param_15 = m_bc.xyz;
        float4 m_b1 = m_tm_rd_block(param_13, param_14, param_15);
        float3 param_16 = m_q;
        float param_17 = m_bc2.w;
        float3 param_18 = m_bc2.xyz;
        float4 m_b2 = m_tm_rd_block(param_16, param_17, param_18);
        float m_wx = 0.5 * (1.0 - smoothstep(0.0, fast::max(0.25, 2.0 * m_pw), m_d));
        float4 m_tight = mix(m_b1, m_b2, float4(m_wx));
        float m_edge = smoothstep(0.0, fast::max(0.119999997317790985107421875, 2.0 * m_pw), m_d);
        float m_blk = m_kc * mix(m_tight.x, m_b1.x * m_edge, m_open);
        float m_tone = mix(m_tight.y, mix(0.5 * (m_b1.y + m_b2.y), m_b1.y, m_edge), m_open);
        float param_19 = m_wmax;
        float param_20 = 0.769999980926513671875;
        float3 param_21 = m_q * 1.2999999523162841796875;
        float param_22 = m_wmax;
        float param_23 = 0.23999999463558197021484375;
        float3 param_24 = m_q * 4.099999904632568359375;
        float m_rough = ((m_tm_rd_clamp(param_19, param_20) * (m_tm_rd_noise(param_21) - 0.5)) * 0.07999999821186065673828125) + ((m_tm_rd_clamp(param_22, param_23) * (m_tm_rd_noise(param_24) - 0.5)) * 0.02500000037252902984619140625);
        float m_lip = fast::max(0.0599999986588954925537109375, 2.0 * m_pw);
        float m_crel = ((m_kc * m_open) * (smoothstep(0.0, m_lip, m_d) - 1.0)) * fast::min(0.0599999986588954925537109375, 0.449999988079071044921875 * m_lip);
        m_hgt += (m_face * ((m_crel + m_blk) + m_rough));
        m_shade = mix(m_shade, m_crack_shade * (1.0 + ((m_kb * 0.14000000059604644775390625) * (m_tone - 0.5))), m_face);
    }
    if (m_scree > 0.0)
    {
        float m_id = 0.0;
        float m_se = -0.5;
        float m_stone = 0.0;
        if (m_blocks > 0.0)
        {
            float param_25 = m_wmax;
            float param_26 = 0.180000007152557373046875;
            float3 param_27 = m_p;
            float param_28 = m_tm_rd_clamp(param_25, param_26);
            float param_29 = 0.0500000007450580596923828125;
            m_TmRdNear param_30 = m_big;
            m_TmRdNear param_31 = m_chip;
            float param_32;
            float param_33;
            float _18600 = m_tm_rd_stone(param_27, param_28, param_29, param_30, param_31, param_32, param_33, material);
            m_big = param_30;
            m_chip = param_31;
            m_id = param_32;
            m_se = param_33;
            m_stone = m_blocks * _18600;
        }
        float param_34 = m_wmax;
        float param_35 = 0.449999988079071044921875;
        float m_ks = m_tm_rd_clamp(param_34, param_35);
        m_hgt += ((((m_scree * m_ks) * m_stone) * 0.300000011920928955078125) * material.m_tm_rock_detail_scale);
        float m_st_shade = mix(1.0, mix(1.0, 0.800000011920928955078125 + (0.4000000059604644775390625 * m_id), step(0.0, m_se)), m_blocks);
        float m_gap = mix(1.0, 1.0 - smoothstep(0.0, 0.02999999932944774627685546875, m_se), m_blocks);
        float param_36 = m_wmax;
        float param_37 = 0.04500000178813934326171875;
        float m_kg = m_tm_rd_clamp(param_36, param_37);
        float m_gs = 1.0;
        if ((m_kg > 0.0) && (m_gap > 0.0))
        {
            float3 m_pw_1 = mod(m_p, float3(64.0));
            float3 param_38 = (m_pw_1 * (22.0 / material.m_tm_rock_detail_scale)) + float3(17.0);
            float m_gn = m_tm_rd_noise(param_38);
            float3 param_39 = (m_pw_1 * (57.0 / material.m_tm_rock_detail_scale)) + float3(3.0);
            float m_gn2 = m_tm_rd_noise(param_39);
            float param_40 = m_wmax;
            float param_41 = 0.01750000007450580596923828125;
            float m_k2 = m_tm_rd_clamp(param_40, param_41);
            m_gn = mix(0.5, m_gn, m_kg);
            m_gn2 = mix(0.5, m_gn2, m_k2);
            float m_gc = smoothstep(0.449999988079071044921875, 0.800000011920928955078125, (0.60000002384185791015625 * m_gn) + (0.4000000059604644775390625 * m_gn2));
            float param_42 = m_wmax;
            float param_43 = 0.0166999995708465576171875;
            float m_kf = m_tm_rd_clamp(param_42, param_43);
            float3 param_44 = m_pw_1 * (60.0 / material.m_tm_rock_detail_scale);
            float m_fines = ((m_kf * (m_tm_rd_noise(param_44) - 0.5)) * 0.0040000001899898052215576171875) * material.m_tm_rock_detail_scale;
            m_hgt += ((m_scree * m_gap) * (((m_kg * ((m_gc * 0.00999999977648258209228515625) - 0.0030000000260770320892333984375)) * material.m_tm_rock_detail_scale) + m_fines));
            m_gs = mix(1.0, ((0.920000016689300537109375 + (0.07999999821186065673828125 * m_gc)) * (0.87999999523162841796875 + (0.23999999463558197021484375 * m_gn2))) / 0.954999983310699462890625, m_kg);
        }
        m_shade = mix(m_shade, mix(1.0, m_st_shade * mix(1.0, m_gs, m_gap), m_ks), m_scree);
    }
    return float2(m_hgt, m_shade);
}

static inline __attribute__((always_inline))
float3 m_tm_rock_detail(thread const float3& m_p, thread const float3& m_n, thread const float3& m_sn, thread const float& m_face, thread const float& m_scree, thread const float& m_blocks, thread const float3& m_dx, thread const float3& m_dy, thread m_TmRdNear& m_big, thread m_TmRdNear& m_chip, thread float& m_shade, constant MaterialUniforms& material)
{
    m_shade = 1.0;
    float m_wmax = fast::max(length(m_dx), length(m_dy)) / material.m_tm_rock_detail_scale;
    if (((m_face + m_scree) <= 0.001000000047497451305389404296875) || (m_wmax > 0.60000002384185791015625))
    {
        return m_sn;
    }
    float m_e = fast::max(0.00150000001303851604461669921875, (0.5 * m_wmax) * material.m_tm_rock_detail_scale);
    float2 m_h0 = float2(0.0);
    float3 m_hxyz = float3(0.0);
    m_TmRdNear m_face_n = m_tm_rd_near_none();
    float3 _18800;
    float3 _18806;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        if (m_i == 1)
        {
            _18800 = float3(1.0, 0.0, 0.0);
        }
        else
        {
            if (m_i == 2)
            {
                _18806 = float3(0.0, 1.0, 0.0);
            }
            else
            {
                _18806 = (m_i == 3) ? float3(0.0, 0.0, 1.0) : float3(0.0);
            }
            _18800 = _18806;
        }
        float3 m_o = _18800;
        float3 param = m_p + (m_o * m_e);
        float param_1 = m_face;
        float param_2 = m_scree;
        float param_3 = m_blocks;
        float3 param_4 = m_dx;
        float3 param_5 = m_dy;
        m_TmRdNear param_6 = m_face_n;
        m_TmRdNear param_7 = m_big;
        m_TmRdNear param_8 = m_chip;
        float2 _18838 = m_tm_rd_height(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, material);
        m_face_n = param_6;
        m_big = param_7;
        m_chip = param_8;
        float2 m_hh = _18838;
        m_h0 = (m_i == 0) ? m_hh : m_h0;
        m_hxyz += (m_o * m_hh.x);
    }
    float m_hx = m_hxyz.x;
    float m_hy = m_hxyz.y;
    float m_hz = m_hxyz.z;
    float3 m_grad = float3(m_hx - m_h0.x, m_hy - m_h0.x, m_hz - m_h0.x) / float3(m_e);
    float3 m_sg = m_grad - (m_n * dot(m_n, m_grad));
    float m_sgl = length(m_sg);
    m_sg *= fast::min(1.0, mix(4.0, 0.699999988079071044921875, smoothstep(0.00999999977648258209228515625, 0.0500000007450580596923828125, m_wmax)) / fast::max(m_sgl, 9.9999999747524270787835121154785e-07));
    m_shade = m_h0.y;
    return fast::normalize(m_sn - m_sg);
}

static inline __attribute__((always_inline))
float3 m_tm_rd_stone_color(thread const float3& m_p, thread const float& m_wmax, thread m_TmRdNear& m_big, thread m_TmRdNear& m_chip, constant MaterialUniforms& material)
{
    float param = m_wmax;
    float param_1 = 0.449999988079071044921875;
    float m_ks = m_tm_rd_clamp(param, param_1);
    if (m_ks <= 0.0)
    {
        return float3(1.25);
    }
    float param_2 = m_wmax;
    float param_3 = 0.180000007152557373046875;
    float3 param_4 = m_p;
    float param_5 = m_tm_rd_clamp(param_2, param_3);
    float param_6 = 0.0500000007450580596923828125;
    m_TmRdNear param_7 = m_big;
    m_TmRdNear param_8 = m_chip;
    float param_9;
    float param_10;
    float _17836 = m_tm_rd_stone(param_4, param_5, param_6, param_7, param_8, param_9, param_10, material);
    m_big = param_7;
    m_chip = param_8;
    float m_hid = param_9;
    float m_se = param_10;
    float m_st = _17836;
    float m_on = smoothstep(0.0, 0.0199999995529651641845703125, m_se) * step(0.001000000047497451305389404296875, m_st);
    if (m_on <= 0.0)
    {
        return mix(float3(1.25), float3(1.2999999523162841796875, 1.269999980926513671875, 1.2000000476837158203125), float3(m_ks));
    }
    float m_fresh = step(fract(m_hid * 7.71000003814697265625), 0.20000000298023223876953125);
    float m_tone = fract(m_hid * 3.36999988555908203125);
    float3 m_col = mix(float3(1.03999996185302734375, 1.0, 0.939999997615814208984375), float3(0.9700000286102294921875, 1.0, 1.03999996185302734375), float3(fract(m_hid * 19.299999237060546875))) * mix(0.75, 1.5, m_tone);
    m_col = mix(m_col, float3(1.75, 1.7799999713897705078125, 1.85000002384185791015625), float3(m_fresh));
    float3 m_q = mod(m_p, float3(64.0)) / float3(material.m_tm_rock_detail_scale);
    float param_11 = m_wmax;
    float param_12 = 0.006000000052154064178466796875;
    float m_kg = m_tm_rd_clamp(param_11, param_12);
    float3 param_13 = m_q * 140.0;
    float param_14 = m_wmax;
    float param_15 = 0.0199999995529651641845703125;
    float3 param_16 = (m_q * 45.0) + float3(7.0);
    m_col *= ((1.0 + ((m_kg * (m_tm_rd_noise(param_13) - 0.5)) * 0.300000011920928955078125)) + ((m_tm_rd_clamp(param_14, param_15) * (m_tm_rd_noise(param_16) - 0.5)) * 0.1500000059604644775390625));
    float param_17 = m_wmax;
    float param_18 = 0.0500000007450580596923828125;
    float m_kl = m_tm_rd_clamp(param_17, param_18);
    float3 param_19 = (m_q * 14.0) + float3(m_hid * 50.0);
    float3 param_20 = (m_q * 38.0) + float3(11.0);
    float m_ln = (0.64999997615814208984375 * m_tm_rd_noise(param_19)) + (0.3499999940395355224609375 * m_tm_rd_noise(param_20));
    float m_lichen = ((m_kl * (1.0 - m_fresh)) * smoothstep(0.62000000476837158203125, 0.680000007152557373046875, m_ln)) * step(0.3499999940395355224609375, fract(m_hid * 13.1000003814697265625));
    float3 m_lc = (fract(m_hid * 23.8999996185302734375) < 0.25) ? float3(1.0499999523162841796875, 1.14999997615814208984375, 0.550000011920928955078125) : float3(1.10000002384185791015625, 1.15999996662139892578125, 1.0);
    m_col = mix(m_col, m_lc, float3(m_lichen));
    return mix(float3(1.25), mix(float3(1.2999999523162841796875, 1.269999980926513671875, 1.2000000476837158203125), m_col, float3(m_on)), float3(m_ks));
}

static inline __attribute__((always_inline))
float m_tm_cl_rise(thread const float3& m_nb, thread const float3& m_m, thread const float3& m_l, thread float3& m_r_t)
{
    float m_rise = dot(m_l, m_nb) / fast::max(dot(m_m, m_nb), 0.300000011920928955078125);
    m_r_t = m_l - (m_m * m_rise);
    return m_rise;
}

static inline __attribute__((always_inline))
float m_tm_cl_horizon_lit(thread const float3& m_nb, thread const float3& m_l, thread const float& m_h)
{
    float3 param = m_nb;
    float3 param_1 = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 param_2 = m_l;
    float3 param_3;
    float _12688 = m_tm_cl_rise(param, param_1, param_2, param_3);
    float3 m_lt = param_3;
    float m_rise = _12688;
    if (m_rise <= 0.0199999995529651641845703125)
    {
        return 1.0;
    }
    float m_run = fast::max(length(m_lt), 0.001000000047497451305389404296875);
    float m_w = fast::max((0.009300000034272670745849609375 * m_run) / ((m_run * m_run) + (m_rise * m_rise)), 0.0062000001780688762664794921875);
    return smoothstep(-m_w, m_w, (atan(m_rise / m_run) - (m_h * 1.5707962512969970703125)) + (0.5 * m_w));
}

static inline __attribute__((always_inline))
float m_tm_cl_rest_coarse(thread const float3& m_p, thread const float3& m_k, thread const float& m_tn, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float m_o = 0.0;
    if (m_k.x > 0.0)
    {
        float m_fl = smoothstep(0.25, 0.699999988079071044921875, fast::min(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn, 6.0 * fast::max(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u], 0.0)));
        float _14748;
        if (m_fl < 1.0)
        {
            float3 param = m_p * 0.699999988079071044921875;
            _14748 = 0.5 * (m_tm_cl_noise(param) - 0.5);
        }
        else
        {
            _14748 = 0.0;
        }
        float m_even = _14748;
        float _14762;
        if (m_fl > 0.0)
        {
            float3 param_1 = float3(m_p.x, m_p.y * 0.25, m_p.z) * 0.699999988079071044921875;
            _14762 = 0.5 * (m_tm_cl_noise(param_1) - 0.5);
        }
        else
        {
            _14762 = 0.0;
        }
        float m_drawn = _14762;
        m_o = m_k.x * mix(m_even, m_drawn, m_fl);
    }
    float _14791;
    if (m_k.y > 0.0)
    {
        float3 param_2 = m_p;
        _14791 = m_k.y * m_tm_bk_offset(param_2);
    }
    else
    {
        _14791 = 0.0;
    }
    float _14806;
    if (m_k.z > 0.0)
    {
        float3 param_3 = m_p;
        float param_4 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _14806 = m_k.z * m_tm_cl_joints(param_3, param_4);
    }
    else
    {
        _14806 = 0.0;
    }
    return (m_o + _14791) + _14806;
}

static inline __attribute__((always_inline))
float m_tm_cl_shadow(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k, thread const float3& m_l, thread const float& m_e, thread const float& m_j, thread const bool& m_hz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 param = m_nb;
    float3 param_1 = m_m;
    float3 param_2 = m_l;
    float3 param_3;
    float _14843 = m_tm_cl_rise(param, param_1, param_2, param_3);
    float3 m_lt = param_3;
    float m_rise = _14843;
    if ((m_rise <= 0.0199999995529651641845703125) && (!m_hz))
    {
        return 1.0;
    }
    float m_run = fast::max(length(m_lt), 0.001000000047497451305389404296875);
    float m_tn = length(m_nb.xz) / fast::max(m_nb.y, 0.001000000047497451305389404296875);
    float m_t_max = fast::clamp((4.0 * ((m_k.x + m_k.y) + m_k.z)) / fast::max(m_rise, 0.0199999995529651641845703125), 1.0, 16.0);
    float m_rest = ((0.25 * m_k.x) + (1.14999997615814208984375 * m_k.y)) + (0.425000011920928955078125 * m_k.z);
    float m_top = m_rest + (3.400000095367431640625 * m_k.x);
    float m_vis = 1.0;
    float m_hs = 0.0;
    float m_o0 = 0.0;
    int m_steps = m_hz ? 40 : 12;
    float _14926;
    bool _14955;
    float _14993;
    int param_7;
    bool _15025;
    for (int m_i = -1; m_i < m_steps; m_i++)
    {
        float m_u = (float(m_i) + m_j) / float(m_steps);
        if (m_i < 0)
        {
            _14926 = 0.0;
        }
        else
        {
            _14926 = fast::max((m_t_max * m_u) * m_u, 2.0 * m_e);
        }
        float m_t = _14926;
        float m_s = m_o0 + (m_rise * m_t);
        float m_w = fast::max(m_t * 0.009300000034272670745849609375, m_e);
        bool _14951 = m_i >= 0;
        bool _14979;
        if (_14951)
        {
            if (m_hz)
            {
                _14955 = (m_top - m_o0) <= (m_hs * m_t);
            }
            else
            {
                bool _14967 = m_vis <= 0.0;
                bool _14977;
                if (!_14967)
                {
                    _14977 = (m_s - m_top) >= (0.5 * m_w);
                }
                else
                {
                    _14977 = _14967;
                }
                _14955 = _14977;
            }
            _14979 = _14955;
        }
        else
        {
            _14979 = _14951;
        }
        if (_14979)
        {
            break;
        }
        float3 m_a = m_p + (m_lt * m_t);
        if (m_k.x > 0.0)
        {
            float3 param_4 = m_a;
            float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_6 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            float _15014 = m_tm_cl_beds(param_4, param_5, param_6, param_7);
            int m_bed = param_7;
            _14993 = m_k.x * _15014;
        }
        else
        {
            _14993 = 0.0;
        }
        float m_o = _14993;
        bool _15020 = m_i < 0;
        bool _15047;
        if (!_15020)
        {
            if (m_hz)
            {
                _15025 = ((m_o + m_rest) - m_o0) > (m_hs * m_t);
            }
            else
            {
                _15025 = ((m_s - m_o) - m_rest) < (0.5 * m_w);
            }
            _15047 = _15025;
        }
        else
        {
            _15047 = _15020;
        }
        if (_15047)
        {
            float3 param_8 = m_a;
            float3 param_9 = m_k;
            float param_10 = m_tn;
            m_o += m_tm_cl_rest_coarse(param_8, param_9, param_10, global_shader_uniforms, material);
            if (m_i < 0)
            {
                m_o0 = m_o;
            }
            else
            {
                m_hs = fast::max(m_hs, (m_o - m_o0) / m_t);
                m_vis = fast::min(m_vis, smoothstep(-m_w, m_w, (m_s - m_o) + (0.5 * m_w)));
            }
        }
    }
    float _15087;
    if (m_hz)
    {
        _15087 = atan(m_hs / m_run) / 1.5707962512969970703125;
    }
    else
    {
        _15087 = m_vis;
    }
    return _15087;
}

static inline __attribute__((always_inline))
float3 m_tm_gc_type_color(texture2d<float> m_m, thread const float2& m_uv, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP)
{
    int2 m_sz = int2(m_m.get_width(), m_m.get_height());
    float2 m_t = (fast::clamp(m_uv, float2(0.0), float2(1.0)) * float2(m_sz)) - float2(0.5);
    float2 m_b = floor(m_t);
    float2 m_f = m_t - m_b;
    float3 m_c = float3(0.0);
    float m_w = 0.0;
    float _15516;
    float _15528;
    for (int m_j = 0; m_j < 2; m_j++)
    {
        for (int m_i = 0; m_i < 2; m_i++)
        {
            int2 m_q = clamp(int2(m_b) + int2(m_i, m_j), int2(0), m_sz - int2(1));
            float4 m_s = m_m.read(uint2(m_q), 0);
            if (m_i == 0)
            {
                _15516 = 1.0 - m_f.x;
            }
            else
            {
                _15516 = m_f.x;
            }
            if (m_j == 0)
            {
                _15528 = 1.0 - m_f.y;
            }
            else
            {
                _15528 = m_f.y;
            }
            float m_wb = (_15516 * _15528) * (((m_s.x + m_s.y) + m_s.z) + 0.001000000047497451305389404296875);
            m_c += (material.m_tm_gc_colors[clamp(int((m_s.w * 255.0) + 0.5) / 32, 0, 7)] * m_wb);
            m_w += m_wb;
        }
    }
    return m_c / float3(fast::max(m_w, 9.9999999747524270787835121154785e-07));
}

static inline __attribute__((always_inline))
float3 m_tm_gc_cover(thread const float2& m_xz, thread float3& m_stone, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_tm_gc_far, texture2d<float> m_tm_gc_near)
{
    float2 m_un = (m_xz - material.m_tm_gc_near_rect.xy) / material.m_tm_gc_near_rect.zw;
    float2 m_uf = (m_xz - material.m_tm_gc_far_rect.xy) / material.m_tm_gc_far_rect.zw;
    float2 m_en = fast::min(m_un, float2(1.0) - m_un);
    float m_wn = smoothstep(0.0, 0.125, fast::min(m_en.x, m_en.y));
    float2 m_ef = fast::min(m_uf, float2(1.0) - m_uf);
    float m_wf = smoothstep(0.0, 0.02999999932944774627685546875, fast::min(m_ef.x, m_ef.y));
    float3 m_c = m_tm_gc_far.sample(SAMPLER_LINEAR_CLAMP, m_uf).xyz * m_wf;
    float3 _15637;
    if (m_wn < 1.0)
    {
        float2 param = m_uf;
        _15637 = m_tm_gc_type_color(m_tm_gc_far, param, material, SAMPLER_LINEAR_CLAMP);
    }
    else
    {
        _15637 = float3(0.0);
    }
    m_stone = _15637;
    if (m_wn > 0.0)
    {
        m_c = mix(m_c, m_tm_gc_near.sample(SAMPLER_LINEAR_CLAMP, m_un).xyz, float3(m_wn));
        float2 param_1 = m_un;
        m_stone = mix(m_stone, m_tm_gc_type_color(m_tm_gc_near, param_1, material, SAMPLER_LINEAR_CLAMP), float3(m_wn));
    }
    return m_c * 0.5;
}

static inline __attribute__((always_inline))
float3 m_tm_gc_hash3(thread const float2& m_c)
{
    float3 m_p3 = fract(m_c.xyx * float3(0.103100001811981201171875, 0.10300000011920928955078125, 0.097300000488758087158203125));
    m_p3 += float3(dot(m_p3, m_p3.yzx + float3(33.3300018310546875)));
    return fract((m_p3.xxy + m_p3.yzz) * m_p3.zyx);
}

static inline __attribute__((always_inline))
float m_tm_gc_noise(thread const float2& m_p)
{
    float2 m_i = floor(m_p);
    float2 m_f = fract(m_p);
    m_f = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 param = m_i;
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 param_3 = m_i + float2(1.0);
    return mix(mix(m_tm_gc_hash3(param).x, m_tm_gc_hash3(param_1).x, m_f.x), mix(m_tm_gc_hash3(param_2).x, m_tm_gc_hash3(param_3).x, m_f.x), m_f.y);
}

static inline __attribute__((always_inline))
float m_tm_gc_grain(thread const float2& m_p_world, thread const float& m_s, thread const float& m_cover, thread float& m_tone, thread float3& m_gn)
{
    float m_ang = fract(m_s * 137.50799560546875) * 6.283185482025146484375;
    float2x2 m_rot = float2x2(float2(float2(cos(m_ang), sin(m_ang))), float2(float2(-sin(m_ang), cos(m_ang))));
    float2 m_p = m_rot * m_p_world;
    float m_g = 1.25 * m_s;
    float2 m_cell = floor(m_p / float2(m_g));
    float2 param = m_cell + float2(0.5 * m_s);
    float3 m_h = m_tm_gc_hash3(param);
    m_tone = 0.699999988079071044921875 + (0.5 * m_h.z);
    m_gn = float3(0.0, 1.0, 0.0);
    if (m_h.x >= (m_cover * 1.9900000095367431640625))
    {
        return 0.0;
    }
    float m_r = (0.5 * m_s) * (0.75 + (0.5 * fract(m_h.y * 7.13000011444091796875)));
    float2 m_o = ((m_cell + float2(0.5)) + ((m_h.xy - float2(0.5)) * 0.3499999940395355224609375)) * m_g;
    float2 m_d = (m_p - m_o) / float2(m_r);
    float m_q = dot(m_d, m_d);
    if (m_q >= 1.0)
    {
        return 0.0;
    }
    float m_z = sqrt(1.0 - m_q);
    float2 m_dw = transpose(m_rot) * m_d;
    m_gn = fast::normalize(float3(m_dw.x, m_z * 1.2000000476837158203125, m_dw.y));
    m_tone *= (0.550000011920928955078125 + (0.449999988079071044921875 * m_z));
    return 1.0;
}

static inline __attribute__((always_inline))
float2 m_forest_floor_at(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_forest_floor_map)
{
    uint param = 4u;
    bool _2780 = !(!sc_region_off(param));
    bool _2790;
    if (!_2780)
    {
        _2790 = ((device float*)&global_shader_uniforms.data[material.m_forest_floor_rect])[2u] <= 0.0;
    }
    else
    {
        _2790 = _2780;
    }
    if (_2790)
    {
        return float2(0.0);
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_forest_floor_rect].xy) / global_shader_uniforms.data[material.m_forest_floor_rect].zw;
    bool _2811 = any(m_uv < float2(0.0));
    bool _2818;
    if (!_2811)
    {
        _2818 = any(m_uv > float2(1.0));
    }
    else
    {
        _2818 = _2811;
    }
    if (_2818)
    {
        return float2(0.0);
    }
    return m_forest_floor_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).xy;
}

static inline __attribute__((always_inline))
float2 m_ff_hash2(thread float2& m_p)
{
    m_p = float2(dot(m_p, float2(127.09999847412109375, 311.70001220703125)), dot(m_p, float2(269.5, 183.3000030517578125)));
    return fract(sin(m_p) * 43758.546875);
}

static inline __attribute__((always_inline))
float m_ff_noise(thread const float2& m_p)
{
    float2 m_i = floor(m_p);
    float2 m_f = fract(m_p);
    m_f = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 param = m_i;
    float2 _2749 = m_ff_hash2(param);
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 _2754 = m_ff_hash2(param_1);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 _2762 = m_ff_hash2(param_2);
    float2 param_3 = m_i + float2(1.0);
    float2 _2767 = m_ff_hash2(param_3);
    return mix(mix(_2749.x, _2754.x, m_f.x), mix(_2762.x, _2767.x, m_f.x), m_f.y);
}

static inline __attribute__((always_inline))
float4 m_ff_leaf_layer(thread const float2& m_xz, thread const float& m_s, thread const float& m_seed)
{
    float2 m_p = (m_xz / float2(m_s)) + float2(m_seed);
    float2 m_cell = floor(m_p);
    float m_best = -1.0;
    float4 m_col = float4(0.0);
    float3 _2987;
    float3 _2997;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            float2 param = m_c;
            float2 _2889 = m_ff_hash2(param);
            float2 m_h = _2889;
            float2 param_1 = m_c + float2(17.3099994659423828125);
            float2 _2896 = m_ff_hash2(param_1);
            float2 m_h2 = _2896;
            float2 m_centre = (m_c + float2(0.1500000059604644775390625)) + (m_h * 0.699999988079071044921875);
            float m_ang = m_h.y * 6.283199787139892578125;
            float2 m_dir = float2(cos(m_ang), sin(m_ang));
            float2 m_q = m_p - m_centre;
            float m_len = 0.550000011920928955078125 + (0.4000000059604644775390625 * m_h2.x);
            float m_u = dot(m_q, m_dir) / m_len;
            float m_v = dot(m_q, float2(-m_dir.y, m_dir.x)) / (m_len * 0.60000002384185791015625);
            float m_wdt = ((1.0 - (m_u * m_u)) * (1.0 - (0.3499999940395355224609375 * m_u))) * (0.699999988079071044921875 + (0.300000011920928955078125 * m_h2.y));
            float m_inside = m_wdt - (m_v * m_v);
            bool _2962 = m_inside > 0.0;
            bool _2969;
            if (_2962)
            {
                _2969 = m_h2.y > m_best;
            }
            else
            {
                _2969 = _2962;
            }
            if (_2969)
            {
                m_best = m_h2.y;
                float m_k = fract((m_h.x * 7.13000011444091796875) + (m_h2.x * 3.7000000476837158203125));
                if (m_k < 0.550000011920928955078125)
                {
                    _2987 = float3(0.23999999463558197021484375, 0.115000002086162567138671875, 0.04500000178813934326171875);
                }
                else
                {
                    if (m_k < 0.800000011920928955078125)
                    {
                        _2997 = float3(0.1500000059604644775390625, 0.07999999821186065673828125, 0.037000000476837158203125);
                    }
                    else
                    {
                        _2997 = (m_k < 0.920000016689300537109375) ? float3(0.300000011920928955078125, 0.189999997615814208984375, 0.100000001490116119384765625) : float3(0.1500000059604644775390625, 0.119999997317790985107421875, 0.085000000894069671630859375);
                    }
                    _2987 = _2997;
                }
                float3 m_c0 = _2987;
                float2 param_2 = (m_q * 3.0) + m_c;
                m_c0 *= (0.85000002384185791015625 + (0.300000011920928955078125 * m_ff_noise(param_2)));
                float m_vein = 1.0 + ((0.25 * (1.0 - smoothstep(0.0, 0.0599999986588954925537109375, abs(m_v)))) * step(-0.89999997615814208984375, m_u));
                float m_rim = 0.699999988079071044921875 + (0.300000011920928955078125 * smoothstep(0.0, 0.25, m_inside));
                m_col = float4((m_c0 * m_vein) * m_rim, 1.0);
            }
        }
    }
    return m_col;
}

static inline __attribute__((always_inline))
float3 m_ff_layer_blend(thread const float3& m_under, thread const float4& m_layer, thread const float3& m_mean, thread const float& m_cover, thread const float& m_fine)
{
    return mix(mix(m_under, m_layer.xyz, float3(m_layer.w)), mix(m_under, m_mean, float3(m_cover)), float3(m_fine));
}

static inline __attribute__((always_inline))
float m_ff_scan(texture2d<float> m_t, thread const float& m_tile, thread const float2& m_xz, thread const float& m_mask, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT)
{
    if (m_tile <= 0.0)
    {
        return 1.0;
    }
    float2 m_a = m_xz / float2(m_tile);
    float2 m_b = (float2x2(float2(0.60000002384185791015625, 0.800000011920928955078125), float2(-0.800000011920928955078125, 0.60000002384185791015625)) * (m_xz / float2(m_tile))) + float2(0.37000000476837158203125, 0.709999978542327880859375);
    float m_w = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_mask);
    return 2.0 * mix(m_t.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_a).x, m_t.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_b).x, m_w);
}

static inline __attribute__((always_inline))
float4 m_ff_needle_layer(thread const float2& m_xz, thread const float& m_s, thread const float& m_seed)
{
    float2 m_p = (m_xz / float2(m_s)) + float2(m_seed);
    float2 m_cell = floor(m_p);
    float4 m_col = float4(0.0);
    float3 _3181;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            for (int m_n = 0; m_n < 2; m_n++)
            {
                float2 param = m_c + float2(float(m_n) * 31.700000762939453125);
                float2 _3109 = m_ff_hash2(param);
                float2 m_h = _3109;
                float2 param_1 = (m_c + float2(float(m_n) * 31.700000762939453125)) + float2(5.099999904632568359375);
                float2 _3121 = m_ff_hash2(param_1);
                float2 m_h2 = _3121;
                float2 m_q = m_p - (m_c + m_h);
                float m_ang = m_h2.x * 6.283199787139892578125;
                float2 m_dir = float2(cos(m_ang), sin(m_ang));
                float m_u = dot(m_q, m_dir);
                float m_v = dot(m_q, float2(-m_dir.y, m_dir.x));
                float m_half_len = 0.800000011920928955078125 + (0.60000002384185791015625 * m_h2.y);
                bool _3159 = abs(m_u) < m_half_len;
                bool _3165;
                if (_3159)
                {
                    _3165 = abs(m_v) < 0.07999999821186065673828125;
                }
                else
                {
                    _3165 = _3159;
                }
                if (_3165)
                {
                    float m_k = fract((m_h.x * 5.30000019073486328125) + (m_h2.y * 2.099999904632568359375));
                    if (m_k < 0.5)
                    {
                        _3181 = float3(0.2700000107288360595703125, 0.119999997317790985107421875, 0.039999999105930328369140625);
                    }
                    else
                    {
                        _3181 = (m_k < 0.800000011920928955078125) ? float3(0.1599999964237213134765625, 0.0900000035762786865234375, 0.04500000178813934326171875) : float3(0.3400000035762786865234375, 0.25, 0.14000000059604644775390625);
                    }
                    float3 m_c0 = _3181;
                    m_col = float4(m_c0 * (0.800000011920928955078125 + (0.20000000298023223876953125 * (1.0 - (abs(m_v) / 0.07999999821186065673828125)))), 1.0);
                }
            }
        }
    }
    return m_col;
}

static inline __attribute__((always_inline))
float3 m_forest_litter(thread const float3& m_world_pos, thread const float& m_conifer, thread const float& m_footprint, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss)
{
    float2 m_xz = m_world_pos.xz;
    float2 param = m_xz * 2.2999999523162841796875;
    float3 m_c = float3(0.0500000007450580596923828125, 0.034000001847743988037109375, 0.0199999995529651641845703125) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_ff_noise(param)));
    float2 param_1 = (m_xz * 0.3499999940395355224609375) + float2(3.0);
    float m_needle = smoothstep(-0.119999997317790985107421875, 0.119999997317790985107421875, m_conifer - (0.25 + (0.5 * m_ff_noise(param_1))));
    if (m_needle < 0.999000012874603271484375)
    {
        float3 m_leaves = m_c;
        float3 m_mean = float3(0.20000000298023223876953125, 0.100000001490116119384765625, 0.04500000178813934326171875);
        float m_f0 = smoothstep(0.02999999932944774627685546875, 0.100000001490116119384765625, m_footprint);
        float m_f1 = smoothstep(0.02199999988079071044921875, 0.07500000298023223876953125, m_footprint);
        float4 _3310;
        if (m_f0 < 1.0)
        {
            float2 param_2 = m_xz;
            float param_3 = 0.0599999986588954925537109375;
            float param_4 = 0.0;
            _3310 = m_ff_leaf_layer(param_2, param_3, param_4);
        }
        else
        {
            _3310 = float4(0.0);
        }
        float3 param_5 = m_leaves;
        float4 param_6 = _3310;
        float3 param_7 = m_mean;
        float param_8 = 0.85000002384185791015625;
        float param_9 = m_f0;
        m_leaves = m_ff_layer_blend(param_5, param_6, param_7, param_8, param_9);
        float4 _3331;
        if (m_f1 < 1.0)
        {
            float2 param_10 = m_xz;
            float param_11 = 0.04500000178813934326171875;
            float param_12 = 41.0;
            _3331 = m_ff_leaf_layer(param_10, param_11, param_12);
        }
        else
        {
            _3331 = float4(0.0);
        }
        float3 param_13 = m_leaves;
        float4 param_14 = _3331;
        float3 param_15 = m_mean;
        float param_16 = 0.60000002384185791015625;
        float param_17 = m_f1;
        m_leaves = m_ff_layer_blend(param_13, param_14, param_15, param_16, param_17);
        float2 param_18 = (m_xz * 0.070000000298023223876953125) + float2(11.0);
        float m_pm = m_ff_noise(param_18);
        float param_19 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[0u];
        float2 param_20 = m_xz;
        float param_21 = m_pm;
        m_leaves *= mix(1.0, m_ff_scan(m_forest_scan_leaves, param_19, param_20, param_21, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT), mix(0.60000002384185791015625, 1.0, m_f1));
        float2 param_22 = m_xz * 0.800000011920928955078125;
        m_leaves *= (0.75 + (0.449999988079071044921875 * m_ff_noise(param_22)));
        float param_23 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[0u] * 7.0;
        float2 param_24 = m_xz + float2(3.099999904632568359375);
        float param_25 = 1.0 - m_pm;
        m_leaves *= mix(1.0, m_ff_scan(m_forest_scan_leaves, param_23, param_24, param_25, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT), 0.550000011920928955078125);
        m_c = mix(m_c, m_leaves, float3(1.0 - m_needle));
    }
    if (m_needle > 0.001000000047497451305389404296875)
    {
        float2 param_26 = (m_xz * 5.0) + float2(2.0);
        float3 m_duff = float3(0.10999999940395355224609375, 0.0599999986588954925537109375, 0.0280000008642673492431640625) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_ff_noise(param_26)));
        float m_f = smoothstep(0.00999999977648258209228515625, 0.02999999932944774627685546875, m_footprint);
        float4 _3431;
        if (m_f < 1.0)
        {
            float2 param_27 = m_xz;
            float param_28 = 0.02500000037252902984619140625;
            float param_29 = 7.0;
            _3431 = m_ff_needle_layer(param_27, param_28, param_29);
        }
        else
        {
            _3431 = float4(0.0);
        }
        float3 param_30 = m_duff;
        float4 param_31 = _3431;
        float3 param_32 = float3(0.17000000178813934326171875, 0.085000000894069671630859375, 0.0350000001490116119384765625);
        float param_33 = 0.75;
        float param_34 = m_f;
        m_duff = m_ff_layer_blend(param_30, param_31, param_32, param_33, param_34);
        float4 _3455;
        if (m_f < 1.0)
        {
            float2 param_35 = m_xz;
            float param_36 = 0.01899999938905239105224609375;
            float param_37 = 23.0;
            _3455 = m_ff_needle_layer(param_35, param_36, param_37);
        }
        else
        {
            _3455 = float4(0.0);
        }
        float3 param_38 = m_duff;
        float4 param_39 = _3455;
        float3 param_40 = float3(0.17000000178813934326171875, 0.085000000894069671630859375, 0.0350000001490116119384765625);
        float param_41 = 0.60000002384185791015625;
        float param_42 = m_f;
        m_duff = m_ff_layer_blend(param_38, param_39, param_40, param_41, param_42);
        float2 param_43 = (m_xz * 0.070000000298023223876953125) + float2(23.0);
        float param_44 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[1u];
        float2 param_45 = m_xz;
        float param_46 = m_ff_noise(param_43);
        m_duff *= mix(1.0, m_ff_scan(m_forest_scan_needles, param_44, param_45, param_46, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT), mix(0.60000002384185791015625, 1.0, m_f));
        float2 param_47 = (m_xz * 1.10000002384185791015625) + float2(9.0);
        m_duff *= (0.800000011920928955078125 + (0.3499999940395355224609375 * m_ff_noise(param_47)));
        float2 param_48 = (m_xz * 0.0500000007450580596923828125) + float2(41.0);
        float param_49 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[1u] * 7.0;
        float2 param_50 = m_xz + float2(5.30000019073486328125);
        float param_51 = m_ff_noise(param_48);
        m_duff *= mix(1.0, m_ff_scan(m_forest_scan_needles, param_49, param_50, param_51, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT), 0.550000011920928955078125);
        float2 param_52 = (m_xz * 0.449999988079071044921875) + float2(17.0);
        float2 param_53 = m_xz * 2.7000000476837158203125;
        float m_moss = smoothstep(0.37999999523162841796875, 0.62000000476837158203125, (m_ff_noise(param_52) * 0.699999988079071044921875) + (m_ff_noise(param_53) * 0.300000011920928955078125));
        float2 param_54 = (m_xz * 4.0) + float2(5.0);
        float3 m_moss_c = float3(0.12999999523162841796875, 0.189999997615814208984375, 0.0350000001490116119384765625) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_ff_noise(param_54)));
        float _3563;
        if (((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[2u] > 0.0)
        {
            float2 param_55 = (m_xz * 0.0900000035762786865234375) + float2(31.0);
            float param_56 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[2u];
            float2 param_57 = m_xz;
            float param_58 = m_ff_noise(param_55);
            _3563 = m_ff_scan(m_forest_scan_moss, param_56, param_57, param_58, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT);
        }
        else
        {
            float2 param_59 = m_xz * 23.0;
            _3563 = 0.699999988079071044921875 + (0.5 * m_ff_noise(param_59));
        }
        m_moss_c *= _3563;
        m_duff = mix(m_duff, m_moss_c, float3(m_moss * 0.85000002384185791015625));
        m_c = mix(m_c, m_duff, float3(m_needle));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float3 m_forest_floor(thread const float3& m_world_pos, thread const float3& m_albedo, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_forest_floor_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss)
{
    float3 param = m_world_pos;
    float2 m_f = m_forest_floor_at(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_forest_floor_map);
    float2 param_1 = m_world_pos.xz * 0.60000002384185791015625;
    float2 param_2 = (m_world_pos.xz * 2.2999999523162841796875) + float2(5.099999904632568359375);
    float m_n = (m_ff_noise(param_1) * 0.64999997615814208984375) + (m_ff_noise(param_2) * 0.3499999940395355224609375);
    float m_cover = smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_f.x + (0.300000011920928955078125 * (m_n - 0.5)));
    if (m_cover <= 0.0)
    {
        return m_albedo;
    }
    float2 m_fw = fwidth(m_world_pos.xz);
    float m_footprint = fast::max(m_fw.x, m_fw.y);
    float3 param_3 = m_world_pos;
    float param_4 = m_f.y;
    float param_5 = m_footprint;
    return mix(m_albedo, m_forest_litter(param_3, param_4, param_5, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_forest_scan_leaves, m_forest_scan_needles, m_forest_scan_moss), float3(m_cover));
}

static inline __attribute__((always_inline))
float m_crop_ground_field(thread const float3& m_world_pos, thread float4& m_r_look, thread float4& m_r_drill, thread float& m_r_wheel, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT)
{
    m_r_look = float4(0.0);
    m_r_drill = float4(0.0);
    m_r_wheel = 0.0;
    uint param = 4u;
    bool _1750 = !(!sc_region_off(param));
    bool _1759;
    if (!_1750)
    {
        _1759 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _1759 = _1750;
    }
    if (_1759)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    bool _1782 = any(m_uv < float2(0.0));
    bool _1789;
    if (!_1782)
    {
        _1789 = any(m_uv >= float2(1.0));
    }
    else
    {
        _1789 = _1782;
    }
    if (_1789)
    {
        return 0.0;
    }
    int2 m_size = int2(m_crop_ground_map.get_width(), m_crop_ground_map.get_height());
    float4 m_m = m_crop_ground_map.read(uint2(int2(m_uv * float2(m_size))), 0);
    int m_slot = int((m_m.x * 255.0) + 0.5);
    if (m_slot == 0)
    {
        return 0.0;
    }
    m_r_look = m_crop_ground_plots.read(uint2(int2(m_slot, 0)), 0);
    m_r_drill = m_crop_ground_plots.read(uint2(int2(m_slot, 1)), 0);
    m_r_wheel = m_crop_ground_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y;
    return 1.0;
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
float m_crop_ground_field_slot(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT)
{
    uint param = 4u;
    bool _1849 = !(!sc_region_off(param));
    bool _1858;
    if (!_1849)
    {
        _1858 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _1858 = _1849;
    }
    if (_1858)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    bool _1879 = any(m_uv < float2(0.0));
    bool _1886;
    if (!_1879)
    {
        _1886 = any(m_uv >= float2(1.0));
    }
    else
    {
        _1886 = _1879;
    }
    if (_1886)
    {
        return 0.0;
    }
    int2 m_size = int2(m_crop_ground_map.get_width(), m_crop_ground_map.get_height());
    return floor((m_crop_ground_map.read(uint2(int2(m_uv * float2(m_size))), 0).x * 255.0) + 0.5);
}

static inline __attribute__((always_inline))
float m_crop_canopy_h(thread const float2& m_q, thread const float2& m_nrow, thread const float& m_row_spacing, thread const float& m_H, thread const float& m_closed, thread const float& m_ear_f, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT)
{
    float m_u = dot(m_q, m_nrow) / fast::max(m_row_spacing, 0.02999999932944774627685546875);
    float m_rows = mix(0.550000011920928955078125 + (0.449999988079071044921875 * (0.5 + (0.5 * cos(m_u * 6.283199787139892578125)))), 1.0, m_closed * m_closed);
    float2 param = (m_q * 1.7999999523162841796875) + float2(5.30000019073486328125);
    float m_clump = m_grass_noise(param);
    float2 param_1 = (m_q * 14.0) + float2(9.1000003814697265625);
    float m_ears = mix(0.5, m_grass_noise(param_1), m_ear_f);
    float2 m_uv = (m_q - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    float m_lane = m_crop_ground_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y;
    return ((m_H * ((0.7400000095367431640625 + (0.1599999964237213134765625 * m_clump)) + (0.1599999964237213134765625 * m_ears))) * m_rows) * (1.0 - (0.949999988079071044921875 * m_lane));
}

static inline __attribute__((always_inline))
float3 m_crop_ground(thread const float3& m_world_pos, thread const float3& m_albedo, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT)
{
    float3 param = m_world_pos;
    float4 param_1;
    float4 param_2;
    float param_3;
    float _1920 = m_crop_ground_field(param, param_1, param_2, param_3, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float4 m_look = param_1;
    float4 m_drill = param_2;
    float m_wheel = param_3;
    if (_1920 <= 0.0)
    {
        return m_albedo;
    }
    float2 m_xz = m_world_pos.xz;
    float2 m_d = float2(cos(m_drill.x), sin(m_drill.x));
    float m_u = dot(m_xz, float2(-m_d.y, m_d.x)) / fast::max(m_drill.y, 0.02999999932944774627685546875);
    float m_slot_line = smoothstep(0.3499999940395355224609375, 0.0, abs(fract(m_u) - 0.5) - 0.300000011920928955078125);
    float2 param_4 = m_xz * 6.0;
    float3 m_soil = (m_albedo * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_grass_noise(param_4)))) * mix(1.0, 0.85000002384185791015625, m_slot_line);
    m_soil = mix(m_soil, m_albedo * float3(0.85000002384185791015625, 0.819999992847442626953125, 0.800000011920928955078125), float3(m_wheel * 0.60000002384185791015625));
    float m_dist = length(m_xz - global_shader_uniforms.data[material.m_crop_ground_fade].xy);
    float m_gone = 0.0;
    float m_dropped = 0.0;
    if (m_drill.w > 0.0)
    {
        float _2009;
        if (((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] < 0.0)
        {
            _2009 = 1.0;
        }
        else
        {
            _2009 = 1.0 - fast::clamp((m_drill.z - m_dist) / m_drill.w, 0.0, 1.0);
        }
        m_gone = _2009;
        float m_radius = m_drill.z / 0.9700000286102294921875;
        m_dropped = smoothstep(0.1500000059604644775390625, 0.85000002384185791015625, m_dist / m_radius);
    }
    float2 param_5 = (m_xz * 0.119999997317790985107421875) + float2(1.7000000476837158203125);
    float2 param_6 = (m_xz * 0.449999988079071044921875) + float2(8.1000003814697265625);
    float m_patchy = (m_grass_noise(param_5) * 0.60000002384185791015625) + (m_grass_noise(param_6) * 0.4000000059604644775390625);
    float2 param_7 = (m_xz * 7.0) + float2(2.2000000476837158203125);
    float m_speck = mix(m_grass_noise(param_7), 0.5, smoothstep(0.300000011920928955078125, 1.0, length(fwidth(m_xz * 7.0))));
    float m_row_show = (1.0 - smoothstep(0.25, 0.60000002384185791015625, fwidth(m_u))) * (1.0 - (0.800000011920928955078125 * smoothstep(0.5, 0.949999988079071044921875, m_look.w)));
    float m_rows = mix(1.0, smoothstep(0.100000001490116119384765625, 0.60000002384185791015625, 0.5 + (0.5 * cos(m_u * 6.283199787139892578125))), m_row_show);
    float2 param_8 = (m_xz * 1.7999999523162841796875) + float2(5.30000019073486328125);
    float m_clump = mix(m_grass_noise(param_8), 0.5, smoothstep(0.4000000059604644775390625, 1.0, length(fwidth(m_xz * 1.7999999523162841796875))));
    float m_even = fast::clamp((m_look.w - 0.60000002384185791015625) / 0.3499999940395355224609375, 0.0, 1.0);
    float3 m_canopy = ((m_look.xyz * (1.0 + (((0.439999997615814208984375 * m_patchy) - 0.2199999988079071044921875) * mix(1.0, 0.25, m_even)))) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_speck))) * (1.0 + (((0.4000000059604644775390625 * m_clump) - 0.20000000298023223876953125) * mix(1.0, 0.5, m_even)));
    float2 m_to_far = m_xz - global_shader_uniforms.data[material.m_crop_ground_fade].xy;
    float m_to_far_len = length(m_to_far);
    if ((((device float*)&global_shader_uniforms.data[material.m_crop_ground_sun])[2u] > 0.0) && (m_to_far_len > 0.001000000047497451305389404296875))
    {
        float m_c1 = dot(m_to_far / float2(m_to_far_len), global_shader_uniforms.data[material.m_crop_ground_sun].xy);
        m_canopy *= fast::max(float3(1.0) + (((global_shader_uniforms.data[material.m_crop_ground_lobe1].xyz * m_c1) + (global_shader_uniforms.data[material.m_crop_ground_lobe2].xyz * (((2.0 * m_c1) * m_c1) - 1.0))) * ((device float*)&global_shader_uniforms.data[material.m_crop_ground_sun])[2u]), float3(0.100000001490116119384765625));
    }
    float m_cover = m_look.w * (1.0 - (m_wheel * 0.60000002384185791015625));
    float m_mu = 1.0;
    if (((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] != 0.0)
    {
        float3 m_to_eye = float3(((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[0u], ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[2u], ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[1u]) - m_world_pos;
        m_mu = fast::clamp(m_to_eye.y / fast::max(length(m_to_eye), 0.001000000047497451305389404296875), 0.0500000007450580596923828125, 1.0);
        m_cover = 1.0 - powr(1.0 - fast::clamp(m_cover, 0.0, 0.999000012874603271484375), 1.0 / m_mu);
    }
    float3 m_shaded = m_soil * mix(1.0, 0.550000011920928955078125, m_look.w);
    float3 m_near = mix(m_shaded, m_canopy, float3(m_cover * m_dropped));
    float3 m_far = mix(m_shaded, m_canopy, float3(m_cover * mix(m_rows, 1.0, fast::max(m_look.w * m_look.w, 1.0 - (m_mu * m_mu)))));
    m_far = mix(m_far, mix(m_canopy * 0.550000011920928955078125, m_soil * 0.75, float3(0.60000002384185791015625)), float3(((m_wheel * m_look.w) * m_mu) * (1.0 - smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, length(fwidth(m_xz))))));
    float3 param_9 = m_world_pos;
    float4 m_sw = m_crop_ground_plots.read(uint2(int2(int(m_crop_ground_field_slot(param_9, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT)), 2)), 0);
    float m_H = m_sw.w;
    bool _2319 = (m_gone > 0.0) && (m_H > 0.0500000007450580596923828125);
    bool _2327;
    if (_2319)
    {
        _2327 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] != 0.0;
    }
    else
    {
        _2327 = _2319;
    }
    if (_2327)
    {
        float3 m_eye = float3(((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[0u], ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[2u], ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[1u]);
        float3 m_v = m_world_pos - m_eye;
        float m_vl = length(m_v);
        m_v /= float3(fast::max(m_vl, 0.001000000047497451305389404296875));
        float m_dv = -m_v.y;
        if (m_dv > 0.0040000001899898052215576171875)
        {
            float2 m_nrow = float2(-m_d.y, m_d.x);
            float m_s_max = fast::min(m_H / m_dv, fast::min(30.0, m_vl * 0.89999997615814208984375));
            float m_px_m = length(fwidth(m_xz));
            float m_px_lat = (m_vl * length(fwidth(m_v))) * 0.699999988079071044921875;
            float m_px_lane = fwidth(dot(m_xz, float2(-m_d.y, m_d.x)));
            float m_ear_f = 1.0 - smoothstep(0.02999999932944774627685546875, 0.119999997317790985107421875, m_px_m);
            float m_closed = fast::clamp((m_look.w - 0.300000011920928955078125) / 0.64999997615814208984375, 0.0, 1.0);
            float m_hit_s = -1.0;
            float m_prev_s = m_s_max;
            float m_prev_d = -m_H;
            for (int m_i = 0; m_i <= 24; m_i++)
            {
                float m_st = m_s_max * (1.0 - (float(m_i) / 24.0));
                float2 param_10 = m_xz - (m_v.xz * m_st);
                float2 param_11 = m_nrow;
                float param_12 = m_drill.y;
                float param_13 = m_H;
                float param_14 = m_closed;
                float param_15 = m_ear_f;
                float m_dd = m_crop_canopy_h(param_10, param_11, param_12, param_13, param_14, param_15, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT) - (m_st * m_dv);
                if (m_dd >= 0.0)
                {
                    m_hit_s = mix(m_prev_s, m_st, m_prev_d / fast::min(m_prev_d - m_dd, -9.9999997473787516355514526367188e-06));
                    break;
                }
                m_prev_s = m_st;
                m_prev_d = m_dd;
            }
            float m_lane_res = 1.0 - smoothstep(0.07999999821186065673828125, 0.300000011920928955078125, m_px_lane);
            float3 m_relief = mix(m_canopy * 0.800000011920928955078125, mix(m_soil, m_canopy, float3(0.300000011920928955078125)) * mix(1.0, 0.75, m_look.w), float3(m_lane_res));
            if (m_hit_s >= 0.0)
            {
                float2 m_q = m_xz - (m_v.xz * m_hit_s);
                float m_depth = fast::clamp((m_hit_s * m_dv) / m_H, 0.0, 1.0);
                float m_grain = 0.0;
                float m_fq = 14.0;
                float m_finer = 0.0;
                for (int m_k = 0; m_k < 3; m_k++)
                {
                    float m_a = 1.0 - smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_px_lat * m_fq);
                    float2 param_16 = ((m_q * m_fq) + float2(float(m_k) * 3.7000000476837158203125)) + float2(9.1000003814697265625);
                    m_grain += ((m_a * (1.0 - m_finer)) * (m_grass_noise(param_16) - 0.5));
                    m_finer = fast::max(m_finer, m_a);
                    m_fq *= 0.5;
                }
                m_relief = (m_canopy * fast::max(1.0 + (1.2999999523162841796875 * m_grain), 0.300000011920928955078125)) * mix(mix(0.4199999868869781494140625, 0.699999988079071044921875, 1.0 - m_lane_res), 1.2999999523162841796875, m_depth * m_depth);
            }
            float3 param_17 = m_world_pos;
            m_far = mix(m_far, (m_relief * global_shader_uniforms.data[material.m_crop_ground_view].xyz) * m_crop_ground_plots.read(uint2(int2(int(m_crop_ground_field_slot(param_17, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT)), 3)), 0).xyz, float3(m_gone));
        }
    }
    if (m_sw.z > 0.0)
    {
        float m_um = dot(m_xz, float2(-m_d.y, m_d.x));
        float m_vm = dot(m_xz, m_d);
        float m_sway = (0.25 * sin((m_vm * 0.0500000007450580596923828125) + (floor(m_um / m_sw.x) * 1.7000000476837158203125))) + (0.100000001490116119384765625 * sin((m_vm * 0.20999999344348907470703125) + (floor(m_um / m_sw.x) * 0.300000011920928955078125)));
        float m_across = abs(mod(m_um - m_sway, m_sw.x) - (0.5 * m_sw.x)) / m_sw.y;
        float m_heap = fast::clamp(1.0 - (m_across * m_across), 0.0, 1.0) * (0.75 + (0.5 * m_speck));
        float3 m_straw = (m_look.xyz * 1.2999999523162841796875) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_patchy));
        m_far = mix(m_far, m_straw, float3(smoothstep(0.0, 1.0, m_heap) * 0.5));
        float m_pass_side = smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, abs((fract(m_um / (2.0 * m_sw.x)) * 2.0) - 1.0));
        m_far *= mix(0.86000001430511474609375, 1.10000002384185791015625, m_pass_side);
        m_near = mix(m_near, m_straw * 0.550000011920928955078125, float3(smoothstep(0.0, 0.5, m_heap) * (1.0 - m_dropped)));
    }
    return mix(m_near, m_far, float3(m_gone));
}

static inline __attribute__((always_inline))
float m_grass_streaks(thread const float2& m_xz, thread const float& m_p_turn_scale, thread const float& m_p_turn_offset, thread const float2& m_p_s1, thread const float2& m_p_s2, thread const float& m_p_o2)
{
    float2 m_g = m_xz * 0.5;
    float2 m_i = floor(m_g);
    float2 m_f = smoothstep(float2(0.0), float2(1.0), fract(m_g));
    float m_s = 0.0;
    for (int m_k = 0; m_k < 4; m_k++)
    {
        float2 m_o = float2(float(spvSMod(m_k, 2)), float(m_k / 2));
        float2 m_c = (m_i + m_o) * 2.0;
        float2 param = (m_c * m_p_turn_scale) + float2(m_p_turn_offset);
        float m_ang = m_grass_noise(param) * 6.283199787139892578125;
        float2 m_dir = float2(cos(m_ang), sin(m_ang));
        float2 m_d = m_xz - m_c;
        float2 m_q = float2(dot(m_d, m_dir), dot(m_d, float2(-m_dir.y, m_dir.x))) + (m_c * 1.618000030517578125);
        float2 param_1 = m_q * m_p_s1;
        float2 param_2 = (m_q * m_p_s2) + float2(m_p_o2);
        float m_v = (m_grass_noise(param_1) * 0.60000002384185791015625) + (m_grass_noise(param_2) * 0.4000000059604644775390625);
        float2 m_wv = mix(float2(1.0) - m_f, m_f, m_o);
        m_s += ((m_v * m_wv.x) * m_wv.y);
    }
    return fast::clamp(0.5 + ((m_s - 0.5) * 1.2999999523162841796875), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float3 m_grass_ground_undergrowth(thread const float3& m_world_pos, thread const float3& m_albedo, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_grass_ground_litter)
{
    uint param = 3u;
    bool _4102 = !(!sc_region_off(param));
    bool _4111;
    if (!_4102)
    {
        _4111 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _4111 = _4102;
    }
    if (_4111)
    {
        return m_albedo;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    bool _4133 = any(m_uv < float2(0.0));
    bool _4140;
    if (!_4133)
    {
        _4140 = any(m_uv > float2(1.0));
    }
    else
    {
        _4140 = _4133;
    }
    if (_4140)
    {
        return m_albedo;
    }
    float4 m_l = m_grass_ground_litter.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0));
    if (m_l.w <= 0.0)
    {
        return m_albedo;
    }
    float3 m_c = (m_l.xyz * m_l.xyz) / float3(m_l.w);
    float2 m_xz = m_world_pos.xz;
    float2 param_1 = m_xz;
    float param_2 = 0.89999997615814208984375;
    float param_3 = 3.7000000476837158203125;
    float2 param_4 = float2(6.0, 38.0);
    float2 param_5 = float2(2.5, 15.0);
    float param_6 = 5.30000019073486328125;
    float m_strands = m_grass_streaks(param_1, param_2, param_3, param_4, param_5, param_6);
    float2 param_7 = m_xz * 0.800000011920928955078125;
    m_c *= ((0.699999988079071044921875 + (0.550000011920928955078125 * m_strands)) + (0.1500000059604644775390625 * (m_grass_noise(param_7) - 0.5)));
    return mix(m_albedo, m_c, float3(m_l.w));
}

static inline __attribute__((always_inline))
float m_grass_ground_tread(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_grass_ground_map)
{
    uint param = 3u;
    bool _3939 = !(!sc_region_off(param));
    bool _3948;
    if (!_3939)
    {
        _3948 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _3948 = _3939;
    }
    if (_3948)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    bool _3969 = any(m_uv < float2(0.0));
    bool _3976;
    if (!_3969)
    {
        _3976 = any(m_uv > float2(1.0));
    }
    else
    {
        _3976 = _3969;
    }
    if (_3976)
    {
        return 0.0;
    }
    return m_grass_ground_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y;
}

static inline __attribute__((always_inline))
float3 m_grass_path_soil(thread const float3& m_world_pos, thread const float3& m_albedo, thread const float& m_tread)
{
    float2 m_xz = m_world_pos.xz;
    float2 param = (m_xz * 2.2999999523162841796875) + float2(9.1000003814697265625);
    float3 m_soil = mix(m_albedo, float3(0.085000000894069671630859375, 0.061999998986721038818359375, 0.0419999994337558746337890625), float3(0.64999997615814208984375)) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_grass_noise(param)));
    float2 param_1 = (m_xz * 0.699999988079071044921875) + float2(4.400000095367431640625);
    float2 param_2 = m_xz * 3.099999904632568359375;
    float m_damp = smoothstep(0.550000011920928955078125, 0.75, (m_grass_noise(param_1) * 0.699999988079071044921875) + (m_grass_noise(param_2) * 0.300000011920928955078125)) * smoothstep(0.5, 0.89999997615814208984375, m_tread);
    m_soil *= mix(1.0, 0.62000000476837158203125, m_damp);
    float m_bare = smoothstep(0.3499999940395355224609375, 0.85000002384185791015625, m_tread);
    float2 m_cell = floor(m_xz * 10.0);
    float m_st = 0.0;
    float m_st_c = 0.0;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            float2 param_3 = (m_c * 1.309999942779541015625) + float2(7.69999980926513671875);
            float m_h0 = m_grass_hash(param_3);
            if (m_h0 > 0.449999988079071044921875)
            {
                continue;
            }
            float2 param_4 = m_c + float2(3.099999904632568359375);
            float2 param_5 = m_c + float2(9.3999996185302734375);
            float2 m_o = float2(m_grass_hash(param_4), m_grass_hash(param_5));
            float2 m_d = (m_xz * 10.0) - (m_c + m_o);
            float2 param_6 = m_c + float2(5.900000095367431640625);
            float m_ang = m_grass_hash(param_6) * 3.1415998935699462890625;
            m_d = float2(dot(m_d, float2(cos(m_ang), sin(m_ang))), dot(m_d, float2(-sin(m_ang), cos(m_ang))));
            float2 param_7 = m_c + float2(2.2000000476837158203125);
            m_d.y *= (1.0 + (0.800000011920928955078125 * m_grass_hash(param_7)));
            float2 param_8 = m_c + float2(4.599999904632568359375);
            float m_r = mix(0.07999999821186065673828125, 0.319999992847442626953125, powr(m_grass_hash(param_8), 1.5));
            float m_k = length(m_d) / m_r;
            float m_in_s = 1.0 - smoothstep(0.85000002384185791015625, 1.0, m_k);
            if (m_in_s > m_st)
            {
                m_st = m_in_s;
                float2 param_9 = m_c + float2(8.30000019073486328125);
                m_st_c = m_grass_hash(param_9);
            }
        }
    }
    float2 param_10 = m_xz * 140.0;
    float3 m_stone_c = (float3(0.20999999344348907470703125, 0.189999997615814208984375, 0.1599999964237213134765625) * (0.60000002384185791015625 + (0.60000002384185791015625 * m_st_c))) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_grass_noise(param_10)));
    m_soil = mix(m_soil, m_stone_c, float3(m_st * m_bare));
    float2 param_11 = (m_xz * 90.0) + float2(5.30000019073486328125);
    m_soil *= (0.920000016689300537109375 + (0.07999999821186065673828125 * m_grass_noise(param_11)));
    return mix(m_albedo, m_soil, float3(smoothstep(0.0, 0.60000002384185791015625, m_tread)));
}

static inline __attribute__((always_inline))
float m_grass_ground_worn(thread const float2& m_p_xz, thread const float& m_p_resistance, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map)
{
    bool _3717 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[3u] <= 0.0;
    bool _3726;
    if (!_3717)
    {
        _3726 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u] <= 0.0;
    }
    else
    {
        _3726 = _3717;
    }
    if (_3726)
    {
        return 1.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_wear_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u]);
    bool _3746 = any(m_uv < float2(0.0));
    bool _3753;
    if (!_3746)
    {
        _3753 = any(m_uv > float2(1.0));
    }
    else
    {
        _3753 = _3746;
    }
    if (_3753)
    {
        return 1.0;
    }
    float m_passes = m_ground_wear_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x;
    float m_x = (20.0 * m_passes) / fast::max(m_p_resistance, 1.0);
    float _3774;
    if (m_x > 0.0)
    {
        _3774 = (1.0 - smoothstep(2.5, 5.0, m_x)) / (1.0 + (m_x * m_x));
    }
    else
    {
        _3774 = 1.0;
    }
    return _3774;
}

static inline __attribute__((always_inline))
float m_grass_ground_cover(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    uint param = 3u;
    bool _3793 = !(!sc_region_off(param));
    bool _3803;
    if (!_3793)
    {
        _3803 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _3803 = _3793;
    }
    if (_3803)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    float2 m_half_texel = float2(0.5) / float2(int2(m_grass_ground_map.get_width(), m_grass_ground_map.get_height()));
    float2 m_outside = fast::max(m_half_texel - m_uv, m_uv - (float2(1.0) - m_half_texel));
    float m_inside = 1.0 - fast::clamp(fast::max(m_outside.x, m_outside.y) / m_half_texel.x, 0.0, 1.0);
    float _3872;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[1u] > 0.0)
    {
        _3872 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[1u];
    }
    else
    {
        _3872 = 300.0;
    }
    float2 param_1 = m_world_pos.xz;
    float param_2 = _3872;
    return (m_grass_ground_map.sample(SAMPLER_LINEAR_REPEAT, fast::clamp(m_uv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)).x * m_inside) * m_grass_ground_worn(param_1, param_2, global_shader_uniforms, material, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
}

static inline __attribute__((always_inline))
float2 m_grass_rot(thread const float2& m_p, thread const float& m_a)
{
    float m_s = sin(m_a);
    float m_c = cos(m_a);
    return float2((m_c * m_p.x) - (m_s * m_p.y), (m_s * m_p.x) + (m_c * m_p.y));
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
float3 m_grass_drift_tint(thread const float& m_d, thread const float& m_blade, thread const float& m_value, thread const float& m_variation)
{
    float m_hue = (m_d * 0.550000011920928955078125) + ((m_blade - 0.5) * 0.60000002384185791015625);
    float3 m_warm = float3(1.13999998569488525390625, 1.059999942779541015625, 0.699999988079071044921875);
    float3 m_cool = float3(0.86000001430511474609375, 0.9700000286102294921875, 1.019999980926513671875);
    float3 _4440;
    if (m_hue > 0.0)
    {
        _4440 = mix(float3(1.0), m_warm, float3(fast::min(m_hue, 1.0)));
    }
    else
    {
        _4440 = mix(float3(1.0), m_cool, float3(fast::min(-m_hue, 1.0)));
    }
    float3 m_tint = _4440;
    m_tint *= (0.800000011920928955078125 + (0.4000000059604644775390625 * m_value));
    return mix(float3(1.0), m_tint, float3(m_variation));
}

static inline __attribute__((always_inline))
float3 m_grass_patch_tint(thread const float2& m_xz, thread const float& m_blade, thread const float& m_value, thread const float& m_variation)
{
    float2 param = m_xz;
    float param_1 = m_grass_patch_drift(param);
    float param_2 = m_blade;
    float param_3 = m_value;
    float param_4 = m_variation;
    return m_grass_drift_tint(param_1, param_2, param_3, param_4);
}

static inline __attribute__((always_inline))
float2 m_grass_graze_at(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_graze_map, sampler SAMPLER_LINEAR_CLAMP)
{
    if (((device float*)&global_shader_uniforms.data[material.m_grass_graze_rect])[2u] <= 0.0)
    {
        return float2(0.0);
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_graze_rect].xy) / global_shader_uniforms.data[material.m_grass_graze_rect].zw;
    bool _3691 = any(m_uv < float2(0.0));
    bool _3698;
    if (!_3691)
    {
        _3698 = any(m_uv > float2(1.0));
    }
    else
    {
        _3698 = _3691;
    }
    if (_3698)
    {
        return float2(0.0);
    }
    return m_grass_graze_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).xy;
}

static inline __attribute__((always_inline))
float3 m_grass_turf_green(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_graze_map, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 m_xz = m_world_pos.xz;
    float2 param = m_xz;
    float param_1 = 0.60000002384185791015625;
    float param_2 = 0.0;
    float2 param_3 = float2(9.0, 70.0);
    float2 param_4 = float2(4.0, 31.0);
    float param_5 = 7.099999904632568359375;
    float m_streak = m_grass_streaks(param, param_1, param_2, param_3, param_4, param_5);
    float2 param_6 = m_xz * 3.0;
    float2 param_7 = m_xz;
    float param_8 = m_grass_noise(param_6);
    float param_9 = m_streak;
    float param_10 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[0u];
    float3 m_c = global_shader_uniforms.data[material.m_grass_ground_color].xyz * m_grass_patch_tint(param_7, param_8, param_9, param_10);
    m_c *= (0.699999988079071044921875 + (0.60000002384185791015625 * m_streak));
    float2 param_11 = m_xz;
    float param_12 = 0.60000002384185791015625;
    float param_13 = 0.0;
    float2 param_14 = float2(5.0, 40.0);
    float2 param_15 = float2(5.0, 40.0);
    float param_16 = 13.0;
    float2 param_17 = m_xz * 1.2999999523162841796875;
    float m_thatch = (m_grass_streaks(param_11, param_12, param_13, param_14, param_15, param_16) * 0.5) + (m_grass_noise(param_17) * 0.5);
    float3 param_18 = m_world_pos;
    float m_lawn = m_grass_graze_at(param_18, global_shader_uniforms, material, m_grass_graze_map, SAMPLER_LINEAR_CLAMP).x;
    m_c = mix(m_c, global_shader_uniforms.data[material.m_grass_ground_dry].xyz * (0.25 + (0.20000000298023223876953125 * m_streak)), float3((0.800000011920928955078125 * (1.0 - (0.699999988079071044921875 * m_lawn))) * smoothstep(0.800000011920928955078125 - (((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u] * 0.5), 0.949999988079071044921875 - (((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u] * 0.5), m_thatch)));
    m_c *= mix(float3(1.0), float3(1.059999942779541015625, 1.15999996662139892578125, 0.87999999523162841796875), float3(m_lawn));
    return m_c;
}

static inline __attribute__((always_inline))
float m_grass_turf_cured(thread const float3& m_world_pos, thread float& m_r_climate, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    m_r_climate = 0.0;
    float3 param = m_world_pos;
    m_r_climate = m_wc_climate_cured(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map) * smoothstep(0.300000011920928955078125, 0.699999988079071044921875, ((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u]);
    return fast::max(smoothstep(0.449999988079071044921875, 0.949999988079071044921875, ((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u]), m_r_climate);
}

static inline __attribute__((always_inline))
float3 m_grass_turf_cure(thread const float3& m_world_pos, thread const float3& m_c, thread const float& m_cured, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_graze_map, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 m_xz = m_world_pos.xz;
    float2 param = (m_xz * 1.7000000476837158203125) + float2(5.099999904632568359375);
    float2 param_1 = (m_xz * 0.699999988079071044921875) + float2(3.2999999523162841796875);
    float3 m_straw = (powr(global_shader_uniforms.data[material.m_grass_ground_dry].xyz, float3(2.2000000476837158203125)) * (0.64999997615814208984375 + (0.25 * m_grass_noise(param)))) * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_grass_noise(param_1)));
    float3 param_2 = m_world_pos;
    return mix(m_c, m_straw, float3((m_cured * 0.89999997615814208984375) * (1.0 - (0.60000002384185791015625 * m_grass_graze_at(param_2, global_shader_uniforms, material, m_grass_graze_map, SAMPLER_LINEAR_CLAMP).x))));
}

static inline __attribute__((always_inline))
float3 m_grass_mow_ground(thread const float3& m_world_pos, thread float3& m_turf, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_grass_mow_state)
{
    if (((device float*)&global_shader_uniforms.data[material.m_grass_mow_rect])[2u] <= 0.0)
    {
        return m_turf;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_mow_rect].xy) / global_shader_uniforms.data[material.m_grass_mow_rect].zw;
    bool _4231 = any(m_uv < float2(0.0));
    bool _4238;
    if (!_4231)
    {
        _4238 = any(m_uv >= float2(1.0));
    }
    else
    {
        _4238 = _4231;
    }
    if (_4238)
    {
        return m_turf;
    }
    int m_mi = int((m_grass_mow_map.sample(SAMPLER_NEAREST_CLAMP, m_uv, level(0.0)).x * 255.0) + 0.5);
    if (m_mi <= 0)
    {
        return m_turf;
    }
    float4 m_ms = m_grass_mow_state.read(uint2(int2(m_mi - 1, 0)), 0);
    float m_md = m_ms.x;
    if (m_md < 0.0)
    {
        return m_turf;
    }
    float m_stub = 1.0 - smoothstep(4.0, 42.0, m_md);
    m_turf = mix(m_turf, m_turf * float3(1.13999998569488525390625, 1.10000002384185791015625, 0.800000011920928955078125), float3(m_stub));
    if (m_md < 3.5)
    {
        float2 m_rd = float2(cos(m_ms.y), sin(m_ms.y));
        float2 m_rn = float2(-m_rd.y, m_rd.x);
        float _4316;
        if (m_md < 1.0)
        {
            _4316 = 3.0;
        }
        else
        {
            _4316 = (m_md < 2.5) ? 0.0 : 6.0;
        }
        float m_pitch = _4316;
        float m_half_w = (m_md < 1.0) ? 0.800000011920928955078125 : 0.60000002384185791015625;
        float m_lie = 0.60000002384185791015625;
        if (m_pitch > 0.0)
        {
            float m_u = dot(m_world_pos.xz, m_rn);
            float m_row = floor(m_u / m_pitch);
            float m_v = dot(m_world_pos.xz, m_rd);
            float m_uc = (((m_row + 0.5) * m_pitch) + (0.20000000298023223876953125 * sin((m_v * 0.0599999986588954925537109375) + (m_row * 1.7000000476837158203125)))) + (0.07999999821186065673828125 * sin((m_v * 0.2700000107288360595703125) + (m_row * 0.4000000059604644775390625)));
            float m_across = abs(m_u - m_uc) / m_half_w;
            m_lie = 1.0 - smoothstep(0.699999988079071044921875, 1.0499999523162841796875, m_across);
        }
        float2 param = m_world_pos.xz * 2.099999904632568359375;
        float3 m_cured = float3(0.4199999868869781494140625, 0.4000000059604644775390625, 0.17000000178813934326171875) * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_grass_noise(param)));
        float3 m_hay = mix(m_turf * float3(0.949999988079071044921875, 1.019999980926513671875, 0.800000011920928955078125), m_cured, float3(smoothstep(0.300000011920928955078125, 3.0, m_md) * 0.85000002384185791015625));
        m_hay = mix(m_hay, float3(dot(m_hay, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375))) * float3(0.949999988079071044921875, 0.85000002384185791015625, 0.62000000476837158203125), float3(smoothstep(2.0, 25.0, m_ms.z) * 0.75));
        m_turf = mix(m_turf, m_hay, float3(m_lie * 0.89999997615814208984375));
    }
    return m_turf;
}

static inline __attribute__((always_inline))
float m_grass_ground_patchy(thread const float3& m_world_pos, thread const float& m_cover, thread const float& m_gone)
{
    float2 m_xz = m_world_pos.xz;
    float2 param = m_xz * 0.89999997615814208984375;
    float2 param_1 = (m_xz * 3.7000000476837158203125) + float2(2.2999999523162841796875);
    float m_clump = (m_grass_noise(param) * 0.60000002384185791015625) + (m_grass_noise(param_1) * 0.4000000059604644775390625);
    float m_patchy = smoothstep(0.0, 0.25, m_cover - (0.75 * (1.0 - m_clump)));
    float2 param_2 = (m_xz * 18.0) + float2(4.099999904632568359375);
    float m_tufts = mix(0.550000011920928955078125, 1.0, smoothstep(0.300000011920928955078125, 0.5, m_grass_noise(param_2)));
    return mix(m_patchy * mix(1.0, m_tufts, 1.0 - m_cover), m_cover, m_gone);
}

static inline __attribute__((always_inline))
float3 m_grass_ground(thread const float3& m_world_pos, thread float3& m_albedo, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_forest_floor_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss, texture2d<float> m_grass_graze_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map, texture2d<float> m_grass_ground_litter, texture2d<float> m_grass_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_grass_mow_state, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_world_pos;
    float3 param_1 = m_albedo;
    m_albedo = m_forest_floor(param, param_1, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_forest_floor_map, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_forest_scan_leaves, m_forest_scan_needles, m_forest_scan_moss);
    float3 param_2 = m_world_pos;
    float3 param_3 = m_albedo;
    m_albedo = m_crop_ground(param_2, param_3, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float3 param_4 = m_world_pos;
    float3 param_5 = m_albedo;
    m_albedo = m_grass_ground_undergrowth(param_4, param_5, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_litter);
    float3 param_6 = m_world_pos;
    float m_tread = m_grass_ground_tread(param_6, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_map);
    if (m_tread > 0.0)
    {
        float3 param_7 = m_world_pos;
        float3 param_8 = m_albedo;
        float param_9 = m_tread;
        m_albedo = m_grass_path_soil(param_7, param_8, param_9);
    }
    float3 param_10 = m_world_pos;
    float m_cover = m_grass_ground_cover(param_10, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map);
    if (m_cover <= 0.0)
    {
        return m_albedo;
    }
    float m_gone = 0.0;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        m_gone = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    float m_gone_u = 0.0;
    bool _5182 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0;
    bool _5190;
    if (_5182)
    {
        _5190 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0;
    }
    else
    {
        _5190 = _5182;
    }
    if (_5190)
    {
        m_gone_u = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0);
    }
    float3 param_11 = m_world_pos;
    float3 m_turf_green = m_grass_turf_green(param_11, global_shader_uniforms, material, m_grass_graze_map, SAMPLER_LINEAR_CLAMP);
    float3 param_12 = m_world_pos;
    float param_13;
    float _5223 = m_grass_turf_cured(param_12, param_13, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float m_cured_climate = param_13;
    float m_cured = _5223;
    float3 param_14 = m_world_pos;
    float3 param_15 = m_turf_green;
    float param_16 = m_cured;
    float3 m_turf = m_grass_turf_cure(param_14, param_15, param_16, global_shader_uniforms, material, m_grass_graze_map, SAMPLER_LINEAR_CLAMP);
    if ((m_gone > 0.0) || (m_gone_u > 0.0))
    {
        float2 m_xz = m_world_pos.xz;
        float2 param_17 = m_xz * 3.0;
        float2 param_18 = m_xz;
        float param_19 = m_grass_noise(param_17);
        float param_20 = 0.5;
        float param_21 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[0u];
        float3 m_tint = m_grass_patch_tint(param_18, param_19, param_20, param_21);
        float3 m_lobe = float3(1.0);
        float2 m_to = m_xz - global_shader_uniforms.data[material.m_grass_ground_view].xz;
        float m_to_len = length(m_to);
        if ((((device float*)&global_shader_uniforms.data[material.m_grass_ground_sun])[2u] > 0.0) && (m_to_len > 0.001000000047497451305389404296875))
        {
            float m_c1 = dot(m_to / float2(m_to_len), global_shader_uniforms.data[material.m_grass_ground_sun].xy);
            m_lobe = fast::max(float3(1.0) + (((global_shader_uniforms.data[material.m_grass_ground_far_lobe1].xyz * m_c1) + (global_shader_uniforms.data[material.m_grass_ground_far_lobe2].xyz * (((2.0 * m_c1) * m_c1) - 1.0))) * ((device float*)&global_shader_uniforms.data[material.m_grass_ground_sun])[2u]), float3(0.100000001490116119384765625));
        }
        float m_lum = fast::clamp(dot(m_turf_green, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375)) / fast::max(dot(global_shader_uniforms.data[material.m_grass_ground_color].xyz, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375)), 0.001000000047497451305389404296875), 0.5, 1.5);
        float3 m_under = (mix(global_shader_uniforms.data[material.m_grass_ground_under_far].xyz, powr(global_shader_uniforms.data[material.m_grass_ground_dry].xyz, float3(2.2000000476837158203125)) * 0.800000011920928955078125, float3(m_cured_climate * 0.89999997615814208984375)) * m_tint) * m_lobe;
        if (m_gone_u > 0.0)
        {
            m_turf = mix(m_turf, m_under * m_lum, float3(m_gone_u));
        }
        if (m_gone > 0.0)
        {
            float3 m_far = (global_shader_uniforms.data[material.m_grass_ground_far].xyz * m_tint) * m_lobe;
            if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0)
            {
                m_far = mix(m_under, m_far, float3(((device float*)&global_shader_uniforms.data[material.m_grass_ground_far])[3u]));
            }
            m_far = mix(m_far, ((powr(global_shader_uniforms.data[material.m_grass_ground_dry].xyz, float3(2.2000000476837158203125)) * 0.800000011920928955078125) * m_tint) * m_lobe, float3(m_cured_climate * 0.89999997615814208984375));
            m_turf = mix(m_turf, m_far * m_lum, float3(m_gone));
        }
        float3 param_22 = m_world_pos;
        float3 param_23 = m_turf;
        float3 _5424 = m_grass_mow_ground(param_22, param_23, global_shader_uniforms, material, m_grass_mow_map, SAMPLER_NEAREST_CLAMP, m_grass_mow_state);
        m_turf = mix(m_turf, _5424, float3(fast::max(m_gone, m_gone_u)));
    }
    float3 param_24 = m_world_pos;
    float m_tundra = m_wc_climate_tundra(param_24, global_shader_uniforms, material);
    if (m_tundra > 0.0)
    {
        float2 m_xz_1 = m_world_pos.xz;
        float2 param_25 = (m_xz_1 * 1.10000002384185791015625) + float2(11.0);
        float2 param_26 = (m_xz_1 * 4.69999980926513671875) + float2(2.0);
        float m_m = (m_grass_noise(param_25) * 0.60000002384185791015625) + (m_grass_noise(param_26) * 0.4000000059604644775390625);
        float3 m_fell = float3(0.087243020534515380859375, 0.07603187859058380126953125, 0.0357544310390949249267578125);
        float3 m_mat = mix(m_fell * float3(0.89999997615814208984375, 1.059999942779541015625, 0.819999992847442626953125), m_fell * float3(1.39999997615814208984375, 1.37999999523162841796875, 1.5), float3(smoothstep(0.560000002384185791015625, 0.7200000286102294921875, m_m)));
        m_mat = mix(m_fell * 0.62000000476837158203125, m_mat, float3(smoothstep(0.20000000298023223876953125, 0.3400000035762786865234375, m_m)));
        m_turf = mix(m_turf, m_mat, float3(m_tundra));
    }
    m_gone = fast::max(m_gone, m_gone_u);
    float3 param_27 = m_world_pos;
    float2 m_lawn = m_grass_graze_at(param_27, global_shader_uniforms, material, m_grass_graze_map, SAMPLER_LINEAR_CLAMP);
    float m_closed = m_lawn.x * (1.0 - m_lawn.y);
    float3 param_28 = m_world_pos;
    float param_29 = m_cover;
    float param_30 = fast::max(m_gone, m_closed);
    float m_w = m_grass_ground_patchy(param_28, param_29, param_30) * mix(((device float*)&global_shader_uniforms.data[material.m_grass_ground_color])[3u], 1.0, fast::max(m_gone, m_closed));
    return mix(m_albedo, m_turf, float3(m_w * (1.0 - m_lawn.y)));
}

static inline __attribute__((always_inline))
float m_vegetation_keep(thread const float& m_d, thread const float& m_range)
{
    return fast::clamp((m_range - m_d) / (m_range * 0.64999997615814208984375), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float3 m_vegetation_far(thread const float3& m_world_pos, thread const float3& m_albedo, thread const float3& m_camera_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_vegetation_far_map)
{
    uint param = 4u;
    bool _22031 = !(!sc_region_off(param));
    bool _22041;
    if (!_22031)
    {
        _22041 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_rect])[2u] <= 0.0;
    }
    else
    {
        _22041 = _22031;
    }
    bool _22051;
    if (!_22041)
    {
        _22051 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_range])[0u] <= 0.0;
    }
    else
    {
        _22051 = _22041;
    }
    if (_22051)
    {
        return m_albedo;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_vegetation_far_rect].xy) / global_shader_uniforms.data[material.m_vegetation_far_rect].zw;
    bool _22073 = any(m_uv < float2(0.0));
    bool _22080;
    if (!_22073)
    {
        _22080 = any(m_uv > float2(1.0));
    }
    else
    {
        _22080 = _22073;
    }
    if (_22080)
    {
        return m_albedo;
    }
    float param_1 = length(m_world_pos - m_camera_pos);
    float param_2 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_range])[0u];
    float m_gone = 1.0 - m_vegetation_keep(param_1, param_2);
    if (m_gone <= 0.0)
    {
        return m_albedo;
    }
    float4 m_f = m_vegetation_far_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0));
    float m_shade = mix(1.0, ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_shade])[0u], m_f.w * m_gone);
    return ((m_albedo * (1.0 - (m_f.w * m_gone))) + ((m_f.xyz * m_f.xyz) * m_gone)) * m_shade;
}

static inline __attribute__((always_inline))
float m_ground_deform_exposed(thread const float3& m_p_world, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _6233;
    if (!true)
    {
        uint param = 1u;
        bool _6223 = !(!sc_region_off(param));
        bool _6232;
        if (!_6223)
        {
            _6232 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6232 = _6223;
        }
        _6233 = _6232;
    }
    else
    {
        _6233 = true;
    }
    if (_6233)
    {
        return 0.0;
    }
    float2 param_1 = m_p_world.xz;
    float4 m_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float m_relief = smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, abs(m_d.x)) * (1.0 - m_regrown);
    float m_turned = smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z));
    float _6266;
    if (m_d.w < 0.0)
    {
        _6266 = 1.0;
    }
    else
    {
        _6266 = smoothstep(0.0005000000237487256526947021484375, 0.0030000000260770320892333984375, m_d.y);
    }
    float m_water = _6266;
    return fast::max(fast::max(m_relief, m_turned), m_water);
}

static inline __attribute__((always_inline))
float m_ground_deform_relief(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float2 param = m_p_xz;
    float4 m_d = m_ground_deform_sample(param, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    return fast::max(m_d.y, 0.0) - m_d.x;
}

static inline __attribute__((always_inline))
float m_ground_ripple(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    uint param = 1u;
    bool _6998 = !(!sc_region_off(param));
    bool _7008;
    if (!_6998)
    {
        _7008 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _7008 = _6998;
    }
    if (_7008)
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
float m_ground_sand_beach(thread const float3& m_p_world, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _7109;
    if (((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[3u] > 0.5)
    {
        _7109 = 1.0 - smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[1u], ((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[1u] + 4.0, m_p_world.y - ((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[0u]);
    }
    else
    {
        _7109 = 0.0;
    }
    float m_beach = _7109;
    float _7138;
    if (((device float*)&global_shader_uniforms.data[material.m_ground_beach_scan_params])[3u] > 0.5)
    {
        _7138 = (((device float*)&global_shader_uniforms.data[material.m_ground_sand_scan_params])[3u] > 0.5) ? m_beach : 1.0;
    }
    else
    {
        _7138 = 0.0;
    }
    return _7138;
}

static inline __attribute__((always_inline))
void m_ground_mud_prepare(thread const float3& m_p_world, thread float4& m_r_d, thread float4& m_r_h4, thread float4& m_r_mud, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_mud_height, texture2d<float> m_ground_sand_scan_height, texture2d<float> m_ground_beach_scan_height)
{
    m_r_d = float4(0.0, 0.0, 1.0, 1.0);
    m_r_h4 = float4(0.0);
    m_r_mud = float4(0.0);
    bool _7256;
    if (!true)
    {
        uint param = 1u;
        bool _7246 = !(!sc_region_off(param));
        bool _7255;
        if (!_7246)
        {
            _7255 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _7255 = _7246;
        }
        _7256 = _7255;
    }
    else
    {
        _7256 = true;
    }
    if (_7256)
    {
        return;
    }
    float2 m_xz = m_p_world.xz;
    float2 param_1 = m_xz;
    m_r_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float3 param_2 = m_p_world;
    float4 param_3 = m_r_d;
    float m_m = m_ground_deform_mud_d(param_2, param_3, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float _7275;
    if (m_m < 1.0)
    {
        float2 param_4 = m_xz;
        _7275 = m_ground_sand_share(param_4, SAMPLER_LINEAR_CLAMP, m_ground_wet_map) * (1.0 - m_m);
    }
    else
    {
        _7275 = 0.0;
    }
    float m_s = _7275;
    if ((m_m <= 0.0) && (m_s <= 0.0))
    {
        return;
    }
    float2 param_5 = m_xz + float2(0.07999999821186065673828125, 0.0);
    float2 param_6 = m_xz - float2(0.07999999821186065673828125, 0.0);
    float2 param_7 = m_xz + float2(0.0, 0.07999999821186065673828125);
    float2 param_8 = m_xz - float2(0.0, 0.07999999821186065673828125);
    m_r_h4 = float4(m_ground_deform_relief(param_5, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map), m_ground_deform_relief(param_6, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map), m_ground_deform_relief(param_7, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map), m_ground_deform_relief(param_8, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map));
    float m_rel = 0.0;
    bool _7315 = m_m > 0.0;
    bool _7324;
    if (_7315)
    {
        _7324 = ((device float*)&global_shader_uniforms.data[material.m_ground_mud_params])[3u] > 0.5;
    }
    else
    {
        _7324 = _7315;
    }
    if (_7324)
    {
        m_rel = (0.014999999664723873138427734375 * (m_ground_mud_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, (m_xz * ((device float*)&global_shader_uniforms.data[material.m_ground_mud_params])[0u])).x - m_ground_mud_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, float2(0.5), level(14.0)).x)) * smoothstep(0.0, 0.5, m_m);
    }
    if (m_s > 0.0)
    {
        float2 param_9 = m_xz;
        float m_sh = m_ground_ripple(param_9, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map);
        float3 param_10 = m_p_world;
        float m_beach = m_ground_sand_beach(param_10, global_shader_uniforms, material);
        if ((((device float*)&global_shader_uniforms.data[material.m_ground_sand_scan_params])[3u] > 0.5) && (m_beach < 1.0))
        {
            m_sh += (((0.008000000379979610443115234375 * (m_ground_sand_scan_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, (m_xz * ((device float*)&global_shader_uniforms.data[material.m_ground_sand_scan_params])[0u])).x - m_ground_sand_scan_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, float2(0.5), level(14.0)).x)) * (1.0 - m_beach)) * smoothstep(0.0, 0.5, m_s));
        }
        if (m_beach > 0.0)
        {
            m_sh += (((0.008000000379979610443115234375 * (m_ground_beach_scan_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, (m_xz * ((device float*)&global_shader_uniforms.data[material.m_ground_beach_scan_params])[0u])).x - m_ground_beach_scan_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, float2(0.5), level(14.0)).x)) * m_beach) * smoothstep(0.0, 0.5, m_s));
        }
        m_rel += m_sh;
    }
    float m_e = ((fast::max(m_r_d.y, 0.0) - m_r_d.x) - (0.25 * dot(m_r_h4, float4(1.0)))) + m_rel;
    m_r_mud = float4(m_m, m_rel, fast::clamp(m_e / 0.014999999664723873138427734375, -1.0, 1.0), m_s);
}

static inline __attribute__((always_inline))
float2 m_ground_mud_rim(thread const float4& m_p_mud)
{
    return float2(m_p_mud.z, fast::max(m_p_mud.x, m_p_mud.w));
}

static inline __attribute__((always_inline))
float2 m_ground_mud_rim_tint(thread const float2& m_p_tint, thread const float2& m_p_rim)
{
    float m_f = 1.0 - ((m_p_rim.x * m_p_rim.y) * ((m_p_rim.x > 0.0) ? 0.800000011920928955078125 : 0.4000000059604644775390625));
    float _7485;
    if (m_p_tint.y <= 1.0)
    {
        _7485 = fast::max(1.0 - ((1.0 - m_p_tint.y) * m_f), 0.0);
    }
    else
    {
        _7485 = m_p_tint.y;
    }
    return float2(fast::max(1.0 - ((1.0 - m_p_tint.x) * m_f), 0.0), _7485);
}

static inline __attribute__((always_inline))
float m_ground_ripple_hash(thread const int2& m_p_c, thread const uint& m_p_s)
{
    uint m_h = ((uint(m_p_c.x) * 2376512323u) ^ (uint(m_p_c.y) * 3625334849u)) ^ (m_p_s * 3407524639u);
    m_h = (m_h ^ (m_h >> 16u)) * 2146121005u;
    m_h = (m_h ^ (m_h >> 15u)) * 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_ground_ripple_vn(thread const float2& m_p_p, thread const uint& m_p_s)
{
    float2 m_i = floor(m_p_p);
    float2 m_f = m_p_p - m_i;
    float2 m_u = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    int2 m_c = int2(m_i);
    int2 param = m_c;
    uint param_1 = m_p_s;
    int2 param_2 = m_c + int2(1, 0);
    uint param_3 = m_p_s;
    int2 param_4 = m_c + int2(0, 1);
    uint param_5 = m_p_s;
    int2 param_6 = m_c + int2(1);
    uint param_7 = m_p_s;
    return mix(mix(m_ground_ripple_hash(param, param_1), m_ground_ripple_hash(param_2, param_3), m_u.x), mix(m_ground_ripple_hash(param_4, param_5), m_ground_ripple_hash(param_6, param_7), m_u.x), m_u.y);
}

static inline __attribute__((always_inline))
float3 m_ground_mud_subsoil(thread const float2& m_p_xz, thread const float& m_p_dent, thread const float& m_p_ny, thread const float& m_p_mud)
{
    if (m_p_mud <= 0.0)
    {
        return float3(1.0);
    }
    float2 param = m_p_xz / float2(0.4000000059604644775390625);
    uint param_1 = 43u;
    float m_top = 0.119999997317790985107421875 + (0.0599999986588954925537109375 * (m_ground_ripple_vn(param, param_1) - 0.5));
    float m_k = (smoothstep(m_top - 0.02999999932944774627685546875, m_top + 0.02999999932944774627685546875, m_p_dent) * m_p_mud) * mix(1.0, 0.5, smoothstep(0.85000002384185791015625, 0.949999988079071044921875, m_p_ny));
    return mix(float3(1.0), float3(2.2000000476837158203125, 1.89999997615814208984375, 1.14999997615814208984375), float3(m_k));
}

static inline __attribute__((always_inline))
float3 m_ground_tyre_smear(thread const float2& m_p_xz, thread const float4& m_p_d, thread const float4& m_p_h4, thread const float& m_p_ny, thread const float& m_p_fp, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float m_a = m_p_d.w;
    float _9028;
    if ((m_a >= 0.0) && (m_a <= 1.0))
    {
        _9028 = 1.0 - m_a;
    }
    else
    {
        _9028 = 0.0;
    }
    float m_sm = (_9028 * smoothstep(0.5, 0.85000002384185791015625, m_p_ny)) * (1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_p_fp));
    if (m_sm <= 0.0)
    {
        return float3(0.0, 0.0, 1.0);
    }
    float2 m_xz = m_p_xz;
    float2 param = m_xz + float2(-0.07999999821186065673828125);
    spvUnsafeArray<float, 9> m_hh;
    m_hh[0] = m_ground_deform_relief(param, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    m_hh[1] = m_p_h4.w;
    float2 param_1 = m_xz + float2(0.07999999821186065673828125, -0.07999999821186065673828125);
    m_hh[2] = m_ground_deform_relief(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    m_hh[3] = m_p_h4.y;
    m_hh[4] = fast::max(m_p_d.y, 0.0) - m_p_d.x;
    m_hh[5] = m_p_h4.x;
    float2 param_2 = m_xz + float2(-0.07999999821186065673828125, 0.07999999821186065673828125);
    m_hh[6] = m_ground_deform_relief(param_2, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    m_hh[7] = m_p_h4.z;
    float2 param_3 = m_xz + float2(0.07999999821186065673828125);
    m_hh[8] = m_ground_deform_relief(param_3, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float m_txx = 0.0;
    float m_txz = 0.0;
    float m_tzz = 0.0;
    for (int m_j = 0; m_j < 2; m_j++)
    {
        for (int m_i = 0; m_i < 2; m_i++)
        {
            float m_gx = (((m_hh[((m_j * 3) + m_i) + 1] + m_hh[((m_j * 3) + m_i) + 4]) - m_hh[(m_j * 3) + m_i]) - m_hh[((m_j * 3) + m_i) + 3]) / 0.1599999964237213134765625;
            float m_gz = (((m_hh[((m_j * 3) + m_i) + 3] + m_hh[((m_j * 3) + m_i) + 4]) - m_hh[(m_j * 3) + m_i]) - m_hh[((m_j * 3) + m_i) + 1]) / 0.1599999964237213134765625;
            m_txx += (m_gx * m_gx);
            m_txz += (m_gx * m_gz);
            m_tzz += (m_gz * m_gz);
        }
    }
    float m_tr = m_txx + m_tzz;
    if (m_tr < 9.9999997473787516355514526367188e-05)
    {
        return float3(0.0, 0.0, 1.0);
    }
    float m_coh = sqrt(((m_txx - m_tzz) * (m_txx - m_tzz)) + ((4.0 * m_txz) * m_txz)) / m_tr;
    float m_th = 0.5 * precise::atan2(2.0 * m_txz, m_txx - m_tzz);
    float2 m_across = float2(cos(m_th), sin(m_th));
    float2 m_along = float2(-m_across.y, m_across.x);
    float2 m_q = float2(dot(m_xz, m_across) / 0.0040000001899898052215576171875, dot(m_xz, m_along) / 0.119999997317790985107421875);
    float2 m_q2 = float2(dot(m_xz, m_across) / 0.0199999995529651641845703125, dot(m_xz, m_along) / 0.5);
    float m_k1 = 1.0 - smoothstep(0.00200000009499490261077880859375, 0.008000000379979610443115234375, m_p_fp);
    float2 param_4 = m_q;
    uint param_5 = 41u;
    float m_n0 = mix(0.5, m_ground_ripple_vn(param_4, param_5), m_k1);
    float2 param_6 = m_q2;
    uint param_7 = 42u;
    float m_n2 = m_ground_ripple_vn(param_6, param_7);
    float2 param_8 = m_q + float2(0.5, 0.0);
    uint param_9 = 41u;
    float2 param_10 = m_q - float2(0.5, 0.0);
    uint param_11 = 41u;
    float m_dn = m_ground_ripple_vn(param_8, param_9) - m_ground_ripple_vn(param_10, param_11);
    float m_w = m_sm * smoothstep(0.300000011920928955078125, 0.699999988079071044921875, m_coh);
    float2 m_sl = (((m_across * m_dn) * 0.20000000298023223876953125) * m_w) * m_k1;
    return float3(m_sl, mix(1.0, (0.300000011920928955078125 + (0.5 * m_n0)) + (0.4000000059604644775390625 * m_n2), m_w));
}

static inline __attribute__((always_inline))
float3 m_ground_ripple_sort_tint(thread const float& m_p_t, thread const float2& m_p_xz, thread const float& m_p_resolved, thread const float& m_p_amp)
{
    float2 param = m_p_xz / float2(7.0);
    uint param_1 = 31u;
    float m_heavy = mix(0.3499999940395355224609375, 1.0, m_ground_ripple_vn(param, param_1));
    float3 m_lag = mix(float3(1.0), float3(0.5, 0.4799999892711639404296875, 0.4699999988079071044921875), float3(0.60000002384185791015625 * m_heavy));
    float3 m_coarse = float3(1.0499999523162841796875, 1.0, 0.920000016689300537109375);
    float3 m_rt = mix(float3(1.0), m_lag, float3(smoothstep(0.20000000298023223876953125, 0.75, -m_p_t))) * mix(float3(1.0), m_coarse, float3(smoothstep(0.300000011920928955078125, 0.800000011920928955078125, m_p_t)));
    float3 m_mt = mix(float3(1.0), mix(float3(1.0), m_lag, float3(0.25)) * mix(float3(1.0), m_coarse, float3(0.25)), float3(fast::clamp(m_p_amp, 0.0, 1.0)));
    return mix(m_mt, m_rt, float3(m_p_resolved));
}

static inline __attribute__((always_inline))
float m_ground_ripple_amp(thread const float2& m_p)
{
    float2 param = m_p / float2(6.0);
    uint param_1 = 7u;
    float2 param_2 = m_p / float2(1.7999999523162841796875);
    uint param_3 = 8u;
    float m_amp = mix(0.20000000298023223876953125, 1.0, smoothstep(0.100000001490116119384765625, 0.89999997615814208984375, (0.5 * m_ground_ripple_vn(param, param_1)) + (0.5 * m_ground_ripple_vn(param_2, param_3))));
    float2 param_4 = m_p / float2(16.0);
    uint param_5 = 15u;
    float2 param_6 = m_p / float2(5.0);
    uint param_7 = 16u;
    m_amp *= smoothstep(0.36000001430511474609375, 0.60000002384185791015625, (0.699999988079071044921875 * m_ground_ripple_vn(param_4, param_5)) + (0.300000011920928955078125 * m_ground_ripple_vn(param_6, param_7)));
    return m_amp;
}

static inline __attribute__((always_inline))
float3 m_ground_ripple_vary(thread const float2& m_p_xz, thread const float2& m_p_k)
{
    float2 m_p = m_p_xz;
    float2 param = m_p / float2(24.0);
    uint param_1 = 1u;
    float2 param_2 = m_p / float2(24.0);
    uint param_3 = 2u;
    float2 m_o = (float2(m_ground_ripple_vn(param, param_1), m_ground_ripple_vn(param_2, param_3)) - float2(0.5)) * 4.0;
    float2 param_4 = m_p / float2(6.0);
    uint param_5 = 3u;
    float2 param_6 = m_p / float2(6.0);
    uint param_7 = 4u;
    m_o += ((float2(m_ground_ripple_vn(param_4, param_5), m_ground_ripple_vn(param_6, param_7)) - float2(0.5)) * 1.2000000476837158203125);
    float2 param_8 = m_p / float2(1.7000000476837158203125);
    uint param_9 = 5u;
    float2 param_10 = m_p / float2(1.7000000476837158203125);
    uint param_11 = 6u;
    m_o += ((float2(m_ground_ripple_vn(param_8, param_9), m_ground_ripple_vn(param_10, param_11)) - float2(0.5)) * 0.0599999986588954925537109375);
    float2 param_12 = m_p;
    float m_amp = m_ground_ripple_amp(param_12);
    float m_kk = dot(m_p_k, m_p_k);
    if (m_kk > 0.0)
    {
        float2 m_kn = m_p_k / float2(sqrt(m_kk));
        float2 m_t = float2(-m_kn.y, m_kn.x);
        float2 param_13 = float2(dot(m_p, m_kn) / 2.5, dot(m_p, m_t) / 6.0);
        uint param_14 = 14u;
        m_o += (m_kn * (0.300000011920928955078125 * (m_ground_ripple_vn(param_13, param_14) - 0.5)));
        int2 m_c0 = int2(floor(m_p / float2(2.0)));
        float m_ph = 0.0;
        for (int m_dz = -1; m_dz <= 1; m_dz++)
        {
            for (int m_dx = -1; m_dx <= 1; m_dx++)
            {
                int2 m_c = m_c0 + int2(m_dx, m_dz);
                int2 param_15 = m_c;
                uint param_16 = 9u;
                if (m_ground_ripple_hash(param_15, param_16) >= 0.5)
                {
                    continue;
                }
                int2 param_17 = m_c;
                uint param_18 = 10u;
                int2 param_19 = m_c;
                uint param_20 = 11u;
                float2 m_m = (float2(m_c) + float2(m_ground_ripple_hash(param_17, param_18), m_ground_ripple_hash(param_19, param_20))) * 2.0;
                int2 param_21 = m_c;
                uint param_22 = 12u;
                float m_hl = 0.1500000059604644775390625 + (0.300000011920928955078125 * m_ground_ripple_hash(param_21, param_22));
                float2 m_da = m_p - (m_m - (m_t * m_hl));
                float2 m_db = m_p - (m_m + (m_t * m_hl));
                int2 param_23 = m_c;
                uint param_24 = 13u;
                float m_sgn = (m_ground_ripple_hash(param_23, param_24) < 0.5) ? (-1.0) : 1.0;
                m_ph += ((m_sgn * precise::atan2((m_da.x * m_db.y) - (m_da.y * m_db.x), dot(m_da, m_db))) * (1.0 - smoothstep(0.89999997615814208984375, 1.89999997615814208984375, length(m_p - m_m))));
            }
        }
        m_o += (m_p_k * (m_ph / m_kk));
    }
    return float3(m_o, m_amp);
}

static inline __attribute__((always_inline))
float3 m_ground_ripple_far_slope(thread const float2& m_p_xz, thread const float& m_p_fp, thread const float& m_p_normal_y, thread const float& m_p_far_share, thread float3& m_p_sort, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_ripple_far)
{
    m_p_sort = float3(1.0);
    uint param = 1u;
    bool _8095 = !(!sc_region_off(param));
    bool _8104;
    if (!_8095)
    {
        _8104 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _8104 = _8095;
    }
    if (_8104)
    {
        return float3(0.0, 0.0, 1.0);
    }
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    float4 m_m1 = m_ground_ripple_map.read(uint2(int2(1, m_ts.y - 1)), 0);
    float4 m_m2 = m_ground_ripple_map.read(uint2(int2(2, m_ts.y - 1)), 0);
    float4 m_m3 = m_ground_ripple_map.read(uint2(int2(3, m_ts.y - 1)), 0);
    if (m_m2.x < 0.5)
    {
        return float3(0.0, 0.0, 1.0);
    }
    int m_n = int(m_m2.y + 0.5);
    int m_sn = int(m_m2.z + 0.5);
    float _8165;
    if (m_m2.w > 0.5)
    {
        float _8170;
        if (m_p_far_share < 0.0)
        {
            _8170 = m_m3.z;
        }
        else
        {
            _8170 = m_p_far_share;
        }
        _8165 = _8170;
    }
    else
    {
        _8165 = 0.0;
    }
    float m_far = _8165;
    float m_sand = m_far;
    float2 m_su = (((m_p_xz - m_m1.xy) / float2(m_m1.z)) * float(m_sn)) - float2(0.5);
    bool _8199 = all(m_su >= float2(-0.5));
    bool _8209;
    if (_8199)
    {
        _8209 = all(m_su <= float2(float(m_sn) - 0.5));
    }
    else
    {
        _8209 = _8199;
    }
    if (_8209)
    {
        int2 m_s0 = clamp(int2(floor(m_su)), int2(0), int2(m_sn - 1));
        int2 m_s1 = clamp(m_s0 + int2(1), int2(0), int2(m_sn - 1));
        float2 m_sf = fast::clamp(m_su - floor(m_su), float2(0.0), float2(1.0));
        float m_block = mix(mix(m_ground_ripple_map.read(uint2(int2(m_s0.x, m_n + m_s0.y)), 0).x, m_ground_ripple_map.read(uint2(int2(m_s1.x, m_n + m_s0.y)), 0).x, m_sf.x), mix(m_ground_ripple_map.read(uint2(int2(m_s0.x, m_n + m_s1.y)), 0).x, m_ground_ripple_map.read(uint2(int2(m_s1.x, m_n + m_s1.y)), 0).x, m_sf.x), m_sf.y);
        float2 m_be = fast::min(m_p_xz - m_m1.xy, (m_m1.xy + float2(m_m1.z)) - m_p_xz);
        float _8318;
        if (m_m2.w > 0.5)
        {
            _8318 = smoothstep(0.0, 4.0, fast::min(m_be.x, m_be.y));
        }
        else
        {
            _8318 = 1.0;
        }
        m_sand = mix(m_far, m_block, _8318);
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_ripple_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u]);
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u];
    float _8362;
    if (fast::min(m_e.x, m_e.y) > 0.0)
    {
        _8362 = smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u], 0.1500000059604644775390625 * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u], fast::min(m_e.x, m_e.y));
    }
    else
    {
        _8362 = 0.0;
    }
    float m_live = _8362;
    float m_w = (m_sand * (1.0 - m_live)) * smoothstep(0.85000002384185791015625, 0.910000026226043701171875, m_p_normal_y);
    float _8398;
    if (dot(m_m3.xy, m_m3.xy) > 0.0)
    {
        _8398 = 6.283185482025146484375 / length(m_m3.xy);
    }
    else
    {
        _8398 = 0.10999999940395355224609375;
    }
    float m_lam = _8398;
    float m_resolved = 1.0 - smoothstep(0.2199999988079071044921875 * m_lam, 0.4000000059604644775390625 * m_lam, m_p_fp);
    if ((m_m3.w > 0.0) && (m_live > 0.0))
    {
        float2 param_1 = m_p_xz;
        float param_2 = m_ground_ripple(param_1, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map) / m_m3.w;
        float2 param_3 = m_p_xz;
        float param_4 = m_resolved;
        float param_5 = 0.0;
        m_p_sort = m_ground_ripple_sort_tint(param_2, param_3, param_4, param_5);
    }
    if (m_w <= 0.0)
    {
        return float3(0.0, 0.0, 1.0);
    }
    float3 _8445;
    if (m_resolved > 0.0)
    {
        float2 param_6 = m_p_xz;
        float2 param_7 = m_m3.xy;
        _8445 = m_ground_ripple_vary(param_6, param_7);
    }
    else
    {
        float2 param_8 = m_p_xz;
        _8445 = float3(0.0, 0.0, m_ground_ripple_amp(param_8));
    }
    float3 m_vr = _8445;
    float m_tone = 1.0 - (((0.1500000059604644775390625 * m_w) * m_vr.z) * (1.0 - m_resolved));
    float2 m_tuv = ((((m_p_xz + m_vr.xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u])) + float2(0.5)) / float2(m_m1.w)) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u];
    float3 _8495;
    if (m_resolved > 0.0)
    {
        _8495 = m_ground_ripple_far.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_tuv).xyz;
    }
    else
    {
        _8495 = float3(0.0);
    }
    float3 m_tf = _8495;
    if (m_m3.w > 0.0)
    {
        float param_9 = m_vr.z * m_tf.z;
        float2 param_10 = m_p_xz;
        float param_11 = m_resolved;
        float param_12 = m_vr.z;
        m_p_sort *= mix(float3(1.0), m_ground_ripple_sort_tint(param_9, param_10, param_11, param_12), float3(m_w));
    }
    m_w *= m_resolved;
    if (m_w <= 0.0)
    {
        return float3(0.0, 0.0, m_tone);
    }
    return float3(m_tf.xy * (m_w * m_vr.z), m_tone);
}

static inline __attribute__((always_inline))
float4 m_ground_sand_meta6(const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    uint param = 1u;
    bool _8949 = !sc_region_off(param);
    bool _8957;
    if (_8949)
    {
        _8957 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
    }
    else
    {
        _8957 = _8949;
    }
    bool _8963;
    if (_8957)
    {
        _8963 = m_ts.x >= 7;
    }
    else
    {
        _8963 = _8957;
    }
    float4 _8964;
    if (_8963)
    {
        _8964 = m_ground_ripple_map.read(uint2(int2(6, m_ts.y - 1)), 0);
    }
    else
    {
        _8964 = float4(0.0);
    }
    return _8964;
}

static inline __attribute__((always_inline))
float2 m_ground_rain_pits(thread const float2& m_p_xz, thread const float& m_p_cover, thread const float& m_p_seed, thread const float& m_p_fp, thread float& m_p_tone)
{
    float m_res = 1.0 - smoothstep(0.00069999997504055500030517578125, 0.00200000009499490261077880859375, m_p_fp);
    m_p_tone = 1.0 - ((0.0500000007450580596923828125 * m_p_cover) * (1.0 - m_res));
    if ((m_p_cover <= 0.0) || (m_res <= 0.0))
    {
        return float2(0.0);
    }
    int2 m_off = int2(int(m_p_seed) * 7919, int(m_p_seed) * 104729);
    int2 m_c0 = int2(floor(m_p_xz / float2(0.00999999977648258209228515625)));
    float2 m_g = float2(0.0);
    float _7726;
    for (int m_dz = -1; m_dz <= 1; m_dz++)
    {
        for (int m_dx = -1; m_dx <= 1; m_dx++)
        {
            int2 m_c = m_c0 + int2(m_dx, m_dz);
            for (int m_k = 0; m_k < 2; m_k++)
            {
                int2 m_ck = (m_c + m_off) + int2(m_k * 50331, 0);
                int2 param = m_ck;
                uint param_1 = 61u;
                if (m_ground_ripple_hash(param, param_1) >= (0.800000011920928955078125 * m_p_cover))
                {
                    continue;
                }
                int2 param_2 = m_ck;
                uint param_3 = 62u;
                int2 param_4 = m_ck;
                uint param_5 = 63u;
                float2 m_m = (float2(m_c) + float2(m_ground_ripple_hash(param_2, param_3), m_ground_ripple_hash(param_4, param_5))) * 0.00999999977648258209228515625;
                int2 param_6 = m_ck;
                uint param_7 = 64u;
                int2 param_8 = m_ck;
                uint param_9 = 65u;
                float m_R = 0.00150000001303851604461669921875 + ((0.00200000009499490261077880859375 * m_ground_ripple_hash(param_6, param_7)) * m_ground_ripple_hash(param_8, param_9));
                float2 m_d = m_p_xz - m_m;
                float m_r = length(m_d);
                float m_u = m_r / m_R;
                if ((m_u >= 1.60000002384185791015625) || (m_r < 9.9999999747524270787835121154785e-07))
                {
                    continue;
                }
                float m_rim = (m_u - 1.10000002384185791015625) / 0.25;
                if (m_u < 1.0)
                {
                    _7726 = (0.4799999892711639404296875 * m_R) * m_u;
                }
                else
                {
                    _7726 = 0.0;
                }
                float m_dhdu = _7726 - ((((0.0719999969005584716796875 * m_R) * 8.0) * m_rim) * exp((-m_rim) * m_rim));
                m_g += ((m_d / float2(m_r)) * (m_dhdu / m_R));
            }
        }
    }
    return m_g * m_res;
}

static inline __attribute__((always_inline))
float m_grass_ground_weight(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    float3 param = m_world_pos;
    float m_cover = m_grass_ground_cover(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map);
    if (m_cover <= 0.0)
    {
        return 0.0;
    }
    float m_gone = 0.0;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        m_gone = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    bool _5679 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0;
    bool _5687;
    if (_5679)
    {
        _5687 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0;
    }
    else
    {
        _5687 = _5679;
    }
    if (_5687)
    {
        m_gone = fast::max(m_gone, 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0));
    }
    float3 param_1 = m_world_pos;
    float param_2 = m_cover;
    float param_3 = m_gone;
    return m_grass_ground_patchy(param_1, param_2, param_3) * mix(((device float*)&global_shader_uniforms.data[material.m_grass_ground_color])[3u], 1.0, m_gone);
}

static inline __attribute__((always_inline))
float m_grass_ground_specular(thread const float3& m_world_pos, thread float& m_specular, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    float3 param = m_world_pos;
    m_specular = mix(m_specular, fast::min(m_specular, 0.20000000298023223876953125), m_grass_ground_tread(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_map));
    float3 param_1 = m_world_pos;
    float4 param_2;
    float4 param_3;
    float param_4;
    float _5744 = m_crop_ground_field(param_1, param_2, param_3, param_4, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float4 m_look = param_2;
    float4 m_drill = param_3;
    float m_wheel = param_4;
    if (_5744 > 0.0)
    {
        m_specular = mix(m_specular, fast::min(m_specular, 0.100000001490116119384765625), m_look.w * (1.0 - (m_wheel * 0.60000002384185791015625)));
    }
    float3 param_5 = m_world_pos;
    return mix(m_specular, fast::min(m_specular, 0.100000001490116119384765625), m_grass_ground_weight(param_5, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map));
}

static inline __attribute__((always_inline))
float m_ground_water_between(thread const float4& m_p_r, thread const float4& m_p_g, thread const float2& m_p_f)
{
    float4 m_wet = step(float4(1.0000000116860974230803549289703e-07), m_p_g);
    float m_n = dot(m_wet, float4(1.0));
    if (m_n == 0.0)
    {
        return 0.0;
    }
    float m_fill = dot((m_p_g - m_p_r) * m_wet, float4(1.0)) / m_n;
    float4 m_dz = mix(float4(m_fill) + m_p_r, m_p_g, m_wet);
    return fast::max(mix(mix(m_dz.w, m_dz.z, m_p_f.x), mix(m_dz.x, m_dz.y, m_p_f.x), m_p_f.y), 0.0);
}

static inline __attribute__((always_inline))
float m_ground_deform_water(thread const float3& m_p_world, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _6841;
    if (!true)
    {
        uint param = 1u;
        bool _6831 = !(!sc_region_off(param));
        bool _6840;
        if (!_6831)
        {
            _6840 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6840 = _6831;
        }
        _6841 = _6840;
    }
    else
    {
        _6841 = true;
    }
    if (_6841)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world.xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _6862 = any(m_uv < float2(0.0));
    bool _6869;
    if (!_6862)
    {
        _6869 = any(m_uv > float2(1.0));
    }
    else
    {
        _6869 = _6862;
    }
    if (_6869)
    {
        return 0.0;
    }
    float2 m_f = fract((m_uv * float2(int2(m_ground_deform_map.get_width(), m_ground_deform_map.get_height()))) - float2(0.5));
    float4 m_gr = m_ground_deform_map.gather(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, int2(0), component::x);
    float4 m_gg = m_ground_deform_map.gather(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, int2(0), component::y);
    float4 param_1 = m_gr;
    float4 param_2 = m_gg;
    float2 param_3 = m_f;
    float m_w = m_ground_water_between(param_1, param_2, param_3);
    float2 param_4 = m_p_world.xz;
    float m_nw = m_ground_deform_near_weight(param_4, global_shader_uniforms, material);
    if (m_nw > 0.0)
    {
        float2 m_nuv = (m_p_world.xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u]);
        float2 m_nf = fract((m_nuv * float2(int2(m_ground_deform_near_map.get_width(), m_ground_deform_near_map.get_height()))) - float2(0.5));
        m_gr = m_ground_deform_near_map.gather(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_nuv, int2(0), component::x);
        m_gg = m_ground_deform_near_map.gather(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_nuv, int2(0), component::y);
        float4 param_5 = m_gr;
        float4 param_6 = m_gg;
        float2 param_7 = m_nf;
        m_w = mix(m_w, m_ground_water_between(param_5, param_6, param_7), m_nw);
    }
    return m_w;
}

static inline __attribute__((always_inline))
float m_ground_deform_water_mud(thread const float3& m_p_world, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _6980;
    if (!true)
    {
        uint param = 1u;
        bool _6970 = !(!sc_region_off(param));
        bool _6979;
        if (!_6970)
        {
            _6979 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6979 = _6970;
        }
        _6980 = _6979;
    }
    else
    {
        _6980 = true;
    }
    if (_6980)
    {
        return 0.0;
    }
    float2 param_1 = m_p_world.xz;
    return 400.0 * fast::max(-m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map).w, 0.0);
}

static inline __attribute__((always_inline))
float4 m_ground_water_look(thread const float& m_p_depth, thread const float& m_p_wet, thread const float& m_p_mud)
{
    float m_cover = smoothstep(0.0003000000142492353916168212890625, 0.00200000009499490261077880859375, m_p_depth);
    float m_gloss = smoothstep(3.9999998989515006542205810546875e-05, 0.0007999999797903001308441162109375, m_p_depth);
    float m_soak = mix(1.0, 0.519999980926513671875, m_cover * (1.0 - fast::clamp(m_p_wet, 0.0, 1.0)));
    float m_murk = 1.0 - exp((((-2.0) * m_p_depth) * (3.0 + fast::max(m_p_mud, 0.0))) / 0.02999999932944774627685546875);
    float m_slurry = fast::max(m_p_mud, 0.0) / (fast::max(m_p_mud, 0.0) + 30.0);
    float m_bed = m_soak * mix(1.0, 0.75, m_murk * m_cover);
    float m_clay = 0.800000011920928955078125 / mix(1.0, 0.519999980926513671875, fast::clamp(m_p_wet, 0.0, 1.0));
    return float4(mix(m_bed, m_clay, (m_slurry * m_murk) * m_cover), m_cover, 0.02999999932944774627685546875, m_gloss);
}

static inline __attribute__((always_inline))
float m_ground_mud_wetness(thread const float& m_p_s, thread const float2& m_p_rim)
{
    bool _7540 = m_p_s <= 0.0;
    bool _7547;
    if (!_7540)
    {
        _7547 = m_p_rim.y <= 0.0;
    }
    else
    {
        _7547 = _7540;
    }
    if (_7547)
    {
        return m_p_s;
    }
    float m_s1 = fast::clamp(m_p_s - ((((((m_p_rim.x > 0.0) ? 0.60000002384185791015625 : 0.3499999940395355224609375) * m_p_rim.x) * 4.0) * m_p_s) * (1.0 - m_p_s)), 0.0, 1.0);
    return mix(m_p_s, (1.0 - exp((-3.0) * m_s1)) / 0.950212955474853515625, m_p_rim.y);
}

static inline __attribute__((always_inline))
float4 m_ground_sand_meta7(const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    uint param = 1u;
    bool _8988 = !sc_region_off(param);
    bool _8996;
    if (_8988)
    {
        _8996 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
    }
    else
    {
        _8996 = _8988;
    }
    bool _9002;
    if (_8996)
    {
        _9002 = m_ts.x >= 8;
    }
    else
    {
        _9002 = _8996;
    }
    float4 _9003;
    if (_9002)
    {
        _9003 = m_ground_ripple_map.read(uint2(int2(7, m_ts.y - 1)), 0);
    }
    else
    {
        _9003 = float4(0.0);
    }
    return _9003;
}

static inline __attribute__((always_inline))
float2 m_ground_adhesion_warts(thread const float2& m_p_xz, thread const float& m_p_grow, thread const float2& m_p_wind, thread const float& m_p_fp, thread float& m_p_cap)
{
    m_p_cap = 0.0;
    bool _5867 = m_p_grow <= 0.0;
    bool _5875;
    if (!_5867)
    {
        _5875 = dot(m_p_wind, m_p_wind) < 0.5;
    }
    else
    {
        _5875 = _5867;
    }
    if (_5875)
    {
        return float2(0.0);
    }
    float m_res = 1.0 - smoothstep(0.00200000009499490261077880859375, 0.006000000052154064178466796875, m_p_fp);
    if (m_res <= 0.0)
    {
        m_p_cap = 0.5 * m_p_grow;
        return float2(0.0);
    }
    float2 m_k = m_p_wind;
    float2 m_t = float2(-m_k.y, m_k.x);
    float2 param = m_p_xz / float2(0.699999988079071044921875);
    uint param_1 = 79u;
    float m_gl = m_p_grow * mix(0.449999988079071044921875, 1.0, m_ground_ripple_vn(param, param_1));
    float m_th = 0.7200000286102294921875 - (0.300000011920928955078125 * m_gl);
    float m_H = 0.00200000009499490261077880859375 + (0.0030000000260770320892333984375 * m_gl);
    float m_e = 0.00150000001303851604461669921875;
    float2 _5935;
    float2 _5943;
    float3 m_h3;
    for (int m_i = 0; m_i < 3; m_i++)
    {
        if (m_i == 1)
        {
            _5935 = float2(m_e, 0.0);
        }
        else
        {
            if (m_i == 2)
            {
                _5943 = float2(0.0, m_e);
            }
            else
            {
                _5943 = float2(0.0);
            }
            _5935 = _5943;
        }
        float2 m_q = m_p_xz + _5935;
        float2 m_ab = float2(dot(m_q, m_k), dot(m_q, m_t));
        float2 param_2 = m_ab / float2(0.010999999940395355224609375);
        uint param_3 = 77u;
        float2 param_4 = (m_ab / float2(0.010999999940395355224609375)) + float2(17.299999237060546875);
        uint param_5 = 78u;
        m_ab += (float2(m_ground_ripple_vn(param_2, param_3), m_ground_ripple_vn(param_4, param_5)) * 0.004999999888241291046142578125);
        float2 m_ab2 = float2x2(float2(0.800000011920928955078125, 0.60000002384185791015625), float2(-0.60000002384185791015625, 0.800000011920928955078125)) * m_ab;
        float2 param_6 = m_ab / float2(0.008000000379979610443115234375, 0.0130000002682209014892578125);
        uint param_7 = 75u;
        float2 param_8 = m_ab2 / float2(0.0035000001080334186553955078125, 0.004999999888241291046142578125);
        uint param_9 = 76u;
        float m_n = (0.64999997615814208984375 * m_ground_ripple_vn(param_6, param_7)) + (0.3499999940395355224609375 * m_ground_ripple_vn(param_8, param_9));
        m_h3[m_i] = smoothstep(m_th, m_th + 0.2199999988079071044921875, m_n);
    }
    m_p_cap = mix(0.5 * m_p_grow, m_h3.x, m_res);
    return (float2(m_h3.y - m_h3.x, m_h3.z - m_h3.x) * (m_res * m_H)) / float2(m_e);
}

static inline __attribute__((always_inline))
float m_ground_contact_shape(thread const float2& m_p_xz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    uint param = 1u;
    bool _6159 = !(!sc_region_off(param));
    bool _6168;
    if (!_6159)
    {
        _6168 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _6168 = _6159;
    }
    if (_6168)
    {
        return 1.0;
    }
    float2 m_e = fast::min(m_p_xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy, (global_shader_uniforms.data[material.m_ground_deform_rect].xy + float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u])) - m_p_xz);
    float m_in_field = smoothstep(0.5, 1.5, fast::min(m_e.x, m_e.y));
    if (m_in_field <= 0.0)
    {
        return 1.0;
    }
    float2 param_1 = m_p_xz;
    return mix(1.0, smoothstep(0.0005000000237487256526947021484375, 0.00200000009499490261077880859375, m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map).x), m_in_field);
}

static inline __attribute__((always_inline))
float m_weather_contact_wetness_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_contact_map)
{
    uint param = 2u;
    bool _23231 = !(!sc_region_off(param));
    bool _23241;
    if (!_23231)
    {
        _23241 = ((device float*)&global_shader_uniforms.data[material.m_weather_contact_rect])[2u] <= 0.0;
    }
    else
    {
        _23241 = _23231;
    }
    bool _23253;
    if (!_23241)
    {
        _23253 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_contact_lies])[0u]) != 0u);
    }
    else
    {
        _23253 = _23241;
    }
    if (_23253)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_contact_rect].xy) / global_shader_uniforms.data[material.m_weather_contact_rect].zw;
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float m_edge = smoothstep(0.0, 0.100000001490116119384765625, fast::min(m_e.x, m_e.y));
    if (m_edge <= 0.0)
    {
        return 0.0;
    }
    float2 m_ts = float2(int2(m_weather_contact_map.get_width(), m_weather_contact_map.get_height()));
    float2 m_sp = m_uv * m_ts;
    float2 m_t1 = floor(m_sp - float2(0.5)) + float2(0.5);
    float2 m_f = m_sp - m_t1;
    float2 m_w0 = m_f * (float2(-0.5) + (m_f * (float2(1.0) - (m_f * 0.5))));
    float2 m_w1 = float2(1.0) + ((m_f * m_f) * (float2(-2.5) + (m_f * 1.5)));
    float2 m_w2 = m_f * (float2(0.5) + (m_f * (float2(2.0) - (m_f * 1.5))));
    float2 m_w3 = (m_f * m_f) * (float2(-0.5) + (m_f * 0.5));
    float2 m_w12 = m_w1 + m_w2;
    float2 m_t0 = (m_t1 - float2(1.0)) / m_ts;
    float2 m_t3 = (m_t1 + float2(2.0)) / m_ts;
    float2 m_t12 = (m_t1 + (m_w2 / m_w12)) / m_ts;
    float m_a = m_w12.x * m_w0.y;
    float m_b = m_w0.x * m_w12.y;
    float m_c = m_w12.x * m_w12.y;
    float m_d = m_w3.x * m_w12.y;
    float m_g = m_w12.x * m_w3.y;
    float m_r = ((((m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t12.x, m_t0.y), level(0.0)).x * m_a) + (m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t0.x, m_t12.y), level(0.0)).x * m_b)) + (m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_t12, level(0.0)).x * m_c)) + (m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t3.x, m_t12.y), level(0.0)).x * m_d)) + (m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_t12.x, m_t3.y), level(0.0)).x * m_g);
    return fast::clamp(m_r / ((((m_a + m_b) + m_c) + m_d) + m_g), 0.0, 1.0) * m_edge;
}

static inline __attribute__((always_inline))
float m_weather_wetness_at(thread const float3& m_p_world_pos, thread const float& m_p_contact_shape, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_state_map)
{
    uint param = 2u;
    bool _23490 = !(!sc_region_off(param));
    bool _23499;
    if (!_23490)
    {
        _23499 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _23499 = _23490;
    }
    if (_23499)
    {
        return 0.0;
    }
    float3 param_1 = m_p_world_pos;
    float m_contact = m_weather_contact_wetness_at(param_1, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_contact_map) * m_p_contact_shape;
    if (!(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_wet_lies])[0u]) != 0u))
    {
        return fast::max(m_contact, 0.0);
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_state_map.get_width(), m_weather_state_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return fast::max(m_weather_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y, m_contact);
}

static inline __attribute__((always_inline))
float m_weather_salt_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_spray_map)
{
    uint param = 6u;
    bool _23073 = !(!sc_region_off(param));
    bool _23083;
    if (!_23073)
    {
        _23083 = ((device float*)&global_shader_uniforms.data[material.m_weather_spray_rect])[2u] <= 0.0;
    }
    else
    {
        _23083 = _23073;
    }
    bool _23095;
    if (!_23083)
    {
        _23095 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_spray_lies])[0u]) != 0u);
    }
    else
    {
        _23095 = _23083;
    }
    if (_23095)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_spray_rect].xy) / global_shader_uniforms.data[material.m_weather_spray_rect].zw;
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float m_edge = smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_e.x, m_e.y));
    float _23129;
    if (m_edge > 0.0)
    {
        _23129 = m_weather_spray_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y * m_edge;
    }
    else
    {
        _23129 = 0.0;
    }
    return _23129;
}

static inline __attribute__((always_inline))
float m_weather_salt_bloom_apply(thread const float& m_p_salt, thread const float& m_p_wet, thread const float& m_p_keep, thread const float& m_p_patch, thread const float& m_p_grain, thread float3& m_r_albedo, thread float& m_r_roughness)
{
    if (m_p_salt <= 0.0)
    {
        return 0.0;
    }
    float m_share = 0.4000000059604644775390625 * smoothstep(0.119999997317790985107421875, 0.64999997615814208984375, m_p_salt * m_p_keep);
    float m_crust = (smoothstep((1.0 - m_share) - 0.070000000298023223876953125, (1.0 - m_share) + 0.070000000298023223876953125, m_p_patch) * smoothstep(0.0, 0.0500000007450580596923828125, m_share)) * (1.0 - smoothstep(0.07999999821186065673828125, 0.3499999940395355224609375, m_p_wet));
    m_r_albedo = mix(m_r_albedo, float3(0.819999992847442626953125, 0.810000002384185791015625, 0.7799999713897705078125), float3(m_crust * (0.550000011920928955078125 + (0.449999988079071044921875 * m_p_grain))));
    m_r_roughness = mix(m_r_roughness, 0.920000016689300537109375, m_crust);
    return m_crust;
}

static inline __attribute__((always_inline))
float3 m_weather_wet_albedo(thread const float3& m_p_albedo)
{
    return (m_p_albedo * 0.52499997615814208984375) / (float3(1.0) - (m_p_albedo * 0.4749999940395355224609375));
}

static inline __attribute__((always_inline))
void m_weather_wetness_apply(thread const float& m_p_wet, thread const float& m_p_normal_y, thread const float& m_p_metallic, thread const float& m_p_porosity, thread float3& m_r_albedo, thread float& m_r_roughness)
{
    float m_wet = fast::clamp(m_p_wet, 0.0, 1.0) * smoothstep(-0.60000002384185791015625, 0.20000000298023223876953125, m_p_normal_y);
    float3 param = m_r_albedo;
    m_r_albedo = mix(m_r_albedo, m_weather_wet_albedo(param), float3((m_wet * (1.0 - m_p_metallic)) * smoothstep(0.0, 0.5, m_p_porosity)));
    m_r_roughness *= mix(1.0, mix(1.0, 0.20000000298023223876953125, (1.0 - m_p_metallic) * m_p_porosity), 0.5 * m_wet);
}

static inline __attribute__((always_inline))
float m_weather_frost_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_frost_map)
{
    uint param = 2u;
    bool _22760 = !(!sc_region_off(param));
    bool _22770;
    if (!_22760)
    {
        _22770 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _22770 = _22760;
    }
    bool _22782;
    if (!_22770)
    {
        _22782 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u);
    }
    else
    {
        _22782 = _22770;
    }
    if (_22782)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_frost_map.get_width(), m_weather_frost_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return fast::max(m_weather_frost_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).x, 0.0);
}

static inline __attribute__((always_inline))
float m_weather_frost_apply(thread const float& m_p_frost, thread const float& m_p_normal_y, thread float3& m_r_albedo, thread float& m_r_roughness)
{
    float m_cover = smoothstep(0.0, 0.300000011920928955078125, m_p_frost) * smoothstep(0.0, 0.800000011920928955078125, m_p_normal_y);
    m_r_albedo = mix(m_r_albedo, float3(0.7799999713897705078125, 0.800000011920928955078125, 0.839999973773956298828125), float3(0.64999997615814208984375 * m_cover));
    m_r_roughness = mix(m_r_roughness, 0.800000011920928955078125, m_cover);
    return m_cover;
}

static inline __attribute__((always_inline))
float2 m_weather_rime_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_frost_map)
{
    uint param = 2u;
    bool _23009 = !(!sc_region_off(param));
    bool _23018;
    if (!_23009)
    {
        _23018 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _23018 = _23009;
    }
    bool _23029;
    if (!_23018)
    {
        _23029 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u);
    }
    else
    {
        _23029 = _23018;
    }
    if (_23029)
    {
        return float2(0.0);
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_frost_map.get_width(), m_weather_frost_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return m_weather_frost_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).zw;
}

static inline __attribute__((always_inline))
float m_weather_rime_vn(thread const float3& m_p)
{
    float3 m_i = floor(m_p);
    float3 m_f = m_p - m_i;
    m_f = ((m_f * m_f) * m_f) * ((m_f * ((m_f * 6.0) - float3(15.0))) + float3(10.0));
    float4 m_h = float4(0.0, 57.0, 113.0, 170.0) + float4(dot(m_i, float3(1.0, 57.0, 113.0)));
    float4 m_a = fract(sin(m_h) * 43758.546875);
    float4 m_b = fract(sin(m_h + float4(1.0)) * 43758.546875);
    float4 m_x = mix(m_a, m_b, float4(m_f.x));
    float2 m_y = mix(m_x.xz, m_x.yw, float2(m_f.y));
    return mix(m_y.x, m_y.y, m_f.z);
}

static inline __attribute__((always_inline))
float m_weather_rime_apply(thread const float2& m_p_rime, thread const float3& m_p_normal, thread const float3& m_p_pos, thread float3& m_r_albedo, thread float& m_r_roughness)
{
    float m_mm = length(m_p_rime);
    if (m_mm <= 0.0500000007450580596923828125)
    {
        return 0.0;
    }
    float3 m_into = float3(m_p_rime.x, 0.0, m_p_rime.y) / float3(m_mm);
    float3 m_side = fast::normalize(cross(m_into, float3(0.0, 1.0, 0.0)));
    float3 m_q = float3(dot(m_p_pos, m_into) * 18.0, m_p_pos.y * 70.0, dot(m_p_pos, m_side) * 70.0);
    float3 param = m_q;
    float3 param_1 = (m_q * 2.7000000476837158203125) + float3(19.0);
    float m_grain = (0.60000002384185791015625 * m_weather_rime_vn(param)) + (0.4000000059604644775390625 * m_weather_rime_vn(param_1));
    float3 param_2 = (m_p_pos * 2.5) + float3(7.0);
    float m_patch = m_weather_rime_vn(param_2);
    float m_wrap = 0.5 * smoothstep(30.0, 150.0, m_mm);
    float m_face = smoothstep(0.0500000007450580596923828125 - m_wrap, 0.550000011920928955078125 - m_wrap, dot(m_p_normal, m_into) + (0.300000011920928955078125 * (m_patch - 0.5)));
    float m_cover = (smoothstep(0.300000011920928955078125, 4.0, m_mm) * m_face) * smoothstep(-0.89999997615814208984375, -0.4000000059604644775390625, m_p_normal.y);
    float m_fill = smoothstep((1.0 - smoothstep(0.5, 25.0, m_mm)) - 0.1500000059604644775390625, (1.0 - smoothstep(0.5, 25.0, m_mm)) + 0.1500000059604644775390625, m_grain + (0.20000000298023223876953125 * m_patch));
    m_cover *= mix(0.3499999940395355224609375, 1.0, m_fill);
    m_r_albedo = mix(m_r_albedo, float3(0.839999973773956298828125, 0.86000001430511474609375, 0.89999997615814208984375) * (0.89999997615814208984375 + (0.100000001490116119384765625 * m_grain)), float3(0.89999997615814208984375 * m_cover));
    m_r_roughness = mix(m_r_roughness, 0.85000002384185791015625, m_cover);
    return m_cover;
}

static inline __attribute__((always_inline))
float m_ground_salt_state(thread const float2& m_p_xz, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _8704 = !(!sc_region_off(param));
    bool _8711;
    if (!_8704)
    {
        _8711 = m_ts.x < 7;
    }
    else
    {
        _8711 = _8704;
    }
    bool _8718;
    if (!_8711)
    {
        _8718 = m_ts.y < 2;
    }
    else
    {
        _8718 = _8711;
    }
    if (_8718)
    {
        return 0.0;
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _8736 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _8753;
    if (!_8736)
    {
        _8753 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _8753 = _8736;
    }
    if (_8753)
    {
        return 0.0;
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _8764 = m_ts.x > 7;
    bool _8780;
    if (_8764)
    {
        _8780 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _8780 = _8764;
    }
    int m_sand = int(_8780);
    float2 param_2 = m_p_xz;
    float4 param_3 = m_r;
    int param_4 = (m_b - 1) - m_sand;
    int2 param_5 = m_ts;
    float param_6 = float((m_ts.y - 1) / m_b);
    return m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x;
}

static inline __attribute__((always_inline))
float2 m_ground_salt_cells(thread const float2& m_p_p)
{
    float2 m_ip = floor(m_p_p);
    float2 m_fp = m_p_p - m_ip;
    float m_d1 = 8.0;
    float m_d2 = 8.0;
    float2 m_id = m_ip;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_g = float2(float(m_i), float(m_j));
            uint2 m_q = uint2(int2(m_ip + m_g) + int2(32768));
            uint m_h = (m_q.x * 1597334677u) ^ (m_q.y * 3812015801u);
            m_h = (m_h ^ (m_h >> 16u)) * 2246822519u;
            m_h ^= (m_h >> 13u);
            float2 m_o = float2(float(m_h & 65535u), float(m_h >> 16u)) / float2(65535.0);
            float2 m_r = ((m_g + float2(0.1500000059604644775390625)) + (m_o * 0.699999988079071044921875)) - m_fp;
            float m_d = dot(m_r, m_r);
            if (m_d < m_d1)
            {
                m_d2 = m_d1;
                m_d1 = m_d;
                m_id = m_ip + m_g;
            }
            else
            {
                if (m_d < m_d2)
                {
                    m_d2 = m_d;
                }
            }
        }
    }
    uint2 m_q_1 = uint2(int2(m_id) + int2(32768));
    uint m_h_1 = (m_q_1.x * 2654435761u) ^ (m_q_1.y * 2246822519u);
    m_h_1 = (m_h_1 ^ (m_h_1 >> 15u)) * 2654435761u;
    return float2(0.5 * (sqrt(m_d2) - sqrt(m_d1)), float(m_h_1 >> 8u) / 16777215.0);
}

static inline __attribute__((always_inline))
void m_ground_salt_apply(thread const float3& m_p_world, thread const float& m_p_normal_y, thread const float& m_p_fp, thread float3& m_r_albedo, thread float& m_r_roughness, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    float2 param = m_p_world.xz;
    float m_c = m_ground_salt_state(param, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    if (m_c <= 0.0)
    {
        return;
    }
    float2 m_p = m_p_world.xz;
    float2 param_1 = m_p / float2(1.5);
    uint param_2 = 23u;
    float m_ce = m_c * mix(0.3499999940395355224609375, 1.0, m_ground_ripple_vn(param_1, param_2));
    float2 param_3 = m_p / float2(0.3499999940395355224609375);
    uint param_4 = 21u;
    float2 param_5 = m_p / float2(0.0900000035762786865234375);
    uint param_6 = 22u;
    float m_nz = (0.60000002384185791015625 * m_ground_ripple_vn(param_3, param_4)) + (0.4000000059604644775390625 * m_ground_ripple_vn(param_5, param_6));
    float m_up = smoothstep(0.300000011920928955078125, 0.800000011920928955078125, m_p_normal_y);
    float m_share = smoothstep(1.0 - m_ce, 1.35000002384185791015625 - m_ce, m_nz);
    float2 param_7 = m_p / float2(0.100000001490116119384765625);
    float2 m_cell = m_ground_salt_cells(param_7);
    float m_plate = step(m_cell.y, m_share) * (0.85000002384185791015625 + (0.1500000059604644775390625 * (1.0 - smoothstep(0.0, 0.07999999821186065673828125, m_cell.x))));
    float m_cover = mix(m_plate, 0.89999997615814208984375 * m_share, smoothstep(0.02999999932944774627685546875, 0.100000001490116119384765625, m_p_fp)) * m_up;
    m_r_albedo = mix(m_r_albedo, float3(0.560000002384185791015625, 0.5299999713897705078125, 0.4799999892711639404296875), float3(fast::max(0.75 * m_cover, (0.1500000059604644775390625 * m_ce) * m_up)));
    m_r_roughness = mix(m_r_roughness, 0.920000016689300537109375, fast::min(m_cover, 1.0));
    float2 param_8 = m_p / float2(0.039999999105930328369140625);
    uint param_9 = 25u;
    float m_gap = 0.0500000007450580596923828125 * m_ground_ripple_vn(param_8, param_9);
    float m_near = ((1.0 - smoothstep(0.0040000001899898052215576171875, 0.01200000010430812835693359375, m_p_fp)) * step(m_cell.y, m_share)) * m_up;
    m_r_albedo *= (1.0 + (m_near * (((0.119999997317790985107421875 * fract(m_cell.y * 17.0)) - 0.0599999986588954925537109375) - (0.25 * (1.0 - smoothstep(m_gap, m_gap + 0.0199999995529651641845703125, m_cell.x))))));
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
bool m_tm_snow_here(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    bool _19839 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _19849;
    if (_19839)
    {
        _19849 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _19849 = _19839;
    }
    if (_19849)
    {
        return false;
    }
    uint param = 0u;
    bool _19855 = !sc_region_off(param);
    bool _19863;
    if (_19855)
    {
        _19863 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _19863 = _19855;
    }
    if (_19863)
    {
        float2 m_wuv = (m_p.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _19883 = all(m_wuv >= float2(0.0));
        bool _19889;
        if (_19883)
        {
            _19889 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _19889 = _19883;
        }
        bool _19897;
        if (_19889)
        {
            float2 param_1 = m_wuv;
            _19897 = m_snow_map_bspline(m_snow_world_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).x > 0.0;
        }
        else
        {
            _19897 = _19889;
        }
        if (_19897)
        {
            return true;
        }
    }
    uint param_2 = 0u;
    bool _19903 = !sc_region_off(param_2);
    bool _19911;
    if (_19903)
    {
        _19911 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _19911 = _19903;
    }
    if (_19911)
    {
        float2 m_nuv = (m_p.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        bool _19931 = all(m_nuv >= float2(0.0));
        bool _19937;
        if (_19931)
        {
            _19937 = all(m_nuv <= float2(1.0));
        }
        else
        {
            _19937 = _19931;
        }
        if (_19937)
        {
            float4 m_held = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_nuv, level(0.0));
            bool _19948 = m_held.y > 0.0;
            bool _19954;
            if (_19948)
            {
                _19954 = m_held.z > 0.0;
            }
            else
            {
                _19954 = _19948;
            }
            bool _19963;
            if (!_19954)
            {
                float2 param_3 = m_nuv;
                _19963 = m_snow_map_bspline(m_snow_map, param_3, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).x > 0.0;
            }
            else
            {
                _19963 = _19954;
            }
            return _19963;
        }
    }
    return false;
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
    bool _9799 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _9810;
    if (_9799)
    {
        _9810 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _9810 = _9799;
    }
    if (_9810)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    uint param = 0u;
    bool _9817 = !sc_region_off(param);
    bool _9826;
    if (_9817)
    {
        _9826 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _9826 = _9817;
    }
    if (_9826)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _9846 = all(m_wuv >= float2(0.0));
        bool _9852;
        if (_9846)
        {
            _9852 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _9852 = _9846;
        }
        if (_9852)
        {
            float2 param_1 = m_wuv;
            m_s = m_snow_map_bspline(m_snow_world_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
            m_have = true;
        }
    }
    uint param_2 = 0u;
    bool _9873 = !sc_region_off(param_2);
    bool _9882;
    if (_9873)
    {
        _9882 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _9882 = _9873;
    }
    if (_9882)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_3 = 0u;
        bool _9909 = !sc_region_off(param_3);
        bool _9917;
        if (_9909)
        {
            _9917 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _9917 = _9909;
        }
        float _9918;
        if (_9917)
        {
            _9918 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _9918 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _9918;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            float2 param_4 = m_nuv;
            m_s = mix(m_s, m_snow_map_bspline(m_snow_map, param_4, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), float4(m_nw));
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
    bool _10026 = m_s.x <= 0.0;
    bool _10033;
    if (_10026)
    {
        _10033 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _10033 = _10026;
    }
    if (_10033)
    {
        return float4(0.0, m_s.y, fast::clamp(m_s.z, 0.0, 1.0), 1.0);
    }
    float3 param_5 = m_p_world_pos;
    float param_6 = m_cell;
    float m_cover = precise::tanh((fast::max(m_s.x, 0.0) * m_snow_subgrid(param_5, param_6)) / (0.00999999977648258209228515625 * fast::max(m_s.w * 10.0, 0.5))) * (1.0 - m_under);
    m_cover = mix(m_cover, fast::min(m_crown_load * 2.0, 1.0), m_crown);
    return float4(m_cover, m_s.y, fast::clamp(m_s.z, 0.0, 1.0), 1.0);
}

static inline __attribute__((always_inline))
float3 m_tm_oct_unpack(thread const uint& m_p)
{
    float2 m_o = unpack_snorm2x16_to_float(m_p);
    float3 m_n = float3(m_o.x, (1.0 - abs(m_o.x)) - abs(m_o.y), m_o.y);
    float m_t = fast::max(-m_n.y, 0.0);
    float _16259;
    if (m_n.x >= 0.0)
    {
        _16259 = -m_t;
    }
    else
    {
        _16259 = m_t;
    }
    m_n.x += _16259;
    float _16274;
    if (m_n.z >= 0.0)
    {
        _16274 = -m_t;
    }
    else
    {
        _16274 = m_t;
    }
    m_n.z += _16274;
    return fast::normalize(m_n);
}

static inline __attribute__((always_inline))
float2 m_snow_pack_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    bool _11156 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _11166;
    if (_11156)
    {
        _11166 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _11166 = _11156;
    }
    if (_11166)
    {
        return float2(0.0);
    }
    float4 m_s = float4(0.0);
    uint param = 0u;
    bool _11173 = !sc_region_off(param);
    bool _11181;
    if (_11173)
    {
        _11181 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _11181 = _11173;
    }
    if (_11181)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _11201 = all(m_wuv >= float2(0.0));
        bool _11207;
        if (_11201)
        {
            _11207 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _11207 = _11201;
        }
        if (_11207)
        {
            float2 m_wh = float2(0.5) / float2(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()));
            m_s = m_snow_world_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_wuv, m_wh, float2(1.0) - m_wh), level(0.0));
        }
    }
    uint param_1 = 0u;
    bool _11231 = !sc_region_off(param_1);
    bool _11239;
    if (_11231)
    {
        _11239 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _11239 = _11231;
    }
    if (_11239)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_2 = 0u;
        bool _11266 = !sc_region_off(param_2);
        bool _11274;
        if (_11266)
        {
            _11274 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _11274 = _11266;
        }
        float _11275;
        if (_11274)
        {
            _11275 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _11275 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _11275;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            m_s = mix(m_s, m_snow_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)), float4(m_nw));
        }
    }
    return float2(fast::max(m_s.x, 0.0), fast::max(m_s.w, 0.0) * 1000.0);
}

static inline __attribute__((always_inline))
float m_snow_exposure_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _10463 = !(!sc_region_off(param));
    bool _10472;
    if (!_10463)
    {
        _10472 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _10472 = _10463;
    }
    if (_10472)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _10493 = any(m_nuv < float2(0.0));
    bool _10500;
    if (!_10493)
    {
        _10500 = any(m_nuv > float2(1.0));
    }
    else
    {
        _10500 = _10493;
    }
    if (_10500)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float _10527;
    if (m_c.w > 0.5)
    {
        _10527 = fast::clamp(-m_c.y, 0.0, 1.0);
    }
    else
    {
        _10527 = 0.0;
    }
    return _10527;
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
float m_snow_patch_noise(thread const float3& m_p_p)
{
    float3 m_i = floor(m_p_p);
    float3 m_f = fract(m_p_p);
    m_f = (m_f * m_f) * (float3(3.0) - (m_f * 2.0));
    spvUnsafeArray<float, 8> m_r;
    for (int m_k = 0; m_k < 8; m_k++)
    {
        float3 m_c = m_i + float3(float(m_k & 1), float((m_k >> 1) & 1), float((m_k >> 2) & 1));
        m_r[m_k] = fract(sin(dot(m_c, float3(127.09999847412109375, 311.70001220703125, 74.6999969482421875))) * 43758.546875);
    }
    return mix(mix(mix(m_r[0], m_r[1], m_f.x), mix(m_r[2], m_r[3], m_f.x), m_f.y), mix(mix(m_r[4], m_r[5], m_f.x), mix(m_r[6], m_r[7], m_f.x), m_f.y), m_f.z);
}

static inline __attribute__((always_inline))
float m_snow_map_cell_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    float m_cell = 1000000.0;
    uint param = 0u;
    bool _10122 = !sc_region_off(param);
    bool _10130;
    if (_10122)
    {
        _10130 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _10130 = _10122;
    }
    if (_10130)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _10150 = all(m_wuv >= float2(0.0));
        bool _10156;
        if (_10150)
        {
            _10156 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _10156 = _10150;
        }
        if (_10156)
        {
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
        }
    }
    uint param_1 = 0u;
    bool _10173 = !sc_region_off(param_1);
    bool _10181;
    if (_10173)
    {
        _10181 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _10181 = _10173;
    }
    if (_10181)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_2 = 0u;
        bool _10208 = !sc_region_off(param_2);
        bool _10216;
        if (_10208)
        {
            _10216 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _10216 = _10208;
        }
        float _10217;
        if (_10216)
        {
            _10217 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _10217 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _10217;
        if (m_nw > 0.0)
        {
            m_cell = mix(fast::min(m_cell, 10000.0), ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] / float(int2(m_snow_map.get_width(), m_snow_map.get_height()).x), m_nw);
        }
    }
    return m_cell;
}

static inline __attribute__((always_inline))
float m_snow_cover_weight(thread const float& m_p_cover, thread const float& m_p_max_slope, thread const float3& m_p_geo_normal, thread const float3& m_p_normal, thread const float3& m_p_pos, thread const float3& m_p_face_normal, thread const float& m_p_footprint, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    float param = m_p_cover;
    float param_1 = m_p_max_slope;
    float3 param_2 = m_p_geo_normal;
    float3 param_3 = m_p_normal;
    float m_w = m_snow_cover_weight(param, param_1, param_2, param_3);
    float m_steep = 1.0 - smoothstep(0.800000011920928955078125, 0.920000016689300537109375, m_p_face_normal.y);
    if ((m_steep <= 0.0) || (m_w <= 0.0))
    {
        return m_w;
    }
    float m_cover = fast::clamp(m_p_cover, 0.0, 1.0);
    float m_fine = 1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_p_footprint);
    float m_coarse = 1.0 - smoothstep(0.60000002384185791015625, 1.25, m_p_footprint);
    float3 param_4 = float3(m_p_pos.x / 6.0, m_p_pos.y / 2.5, m_p_pos.z / 6.0);
    float3 param_5 = float3(m_p_pos.x / 2.0, m_p_pos.y / 1.2000000476837158203125, m_p_pos.z / 2.0) + float3(31.0);
    float m_v = (0.64999997615814208984375 * m_snow_patch_noise(param_4)) + (0.3499999940395355224609375 * mix(0.5, m_snow_patch_noise(param_5), m_fine));
    float3 param_6 = m_p_pos;
    float m_cell = m_snow_map_cell_at(param_6, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_world_map, m_snow_map) / fast::max(m_p_face_normal.y, 0.0500000007450580596923828125);
    float m_gate = (0.64999997615814208984375 * fast::clamp(2.0 - (6.0 / m_cell), 0.0, 1.0)) + (0.3499999940395355224609375 * fast::clamp(2.0 - (2.0 / m_cell), 0.0, 1.0));
    float m_bare = 1.0499999523162841796875 - (0.60000002384185791015625 * m_cover);
    float m_patch = mix(1.0 - smoothstep(0.20000000298023223876953125, 0.800000011920928955078125, m_bare), smoothstep(m_bare - 0.0500000007450580596923828125, m_bare + 0.0500000007450580596923828125, m_v), m_coarse);
    return m_w * mix(1.0, m_patch, m_steep * m_gate);
}

static inline __attribute__((always_inline))
float m_snow_recess_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _11333 = !(!sc_region_off(param));
    bool _11342;
    if (!_11333)
    {
        _11342 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _11342 = _11333;
    }
    if (_11342)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _11363 = any(m_nuv < float2(0.0));
    bool _11370;
    if (!_11363)
    {
        _11370 = any(m_nuv > float2(1.0));
    }
    else
    {
        _11370 = _11363;
    }
    if (_11370)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float _11397;
    if (m_c.w > 0.5)
    {
        _11397 = fast::clamp(-m_c.z, 0.0, 1.0);
    }
    else
    {
        _11397 = 0.0;
    }
    return _11397;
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
float m_tm_sky_irradiance(thread const float4& m_a, thread const float4& m_b, thread const float& m_c, thread const float3& m_n)
{
    return ((0.88622760772705078125 * m_a.x) + (1.0233275890350341796875 * (((m_a.y * m_n.y) + (m_a.z * m_n.z)) + (m_a.w * m_n.x)))) + (0.785398006439208984375 * (((1.09254801273345947265625 * ((((m_b.x * m_n.x) * m_n.y) + ((m_b.y * m_n.y) * m_n.z)) + ((m_b.w * m_n.x) * m_n.z))) + ((0.3153919875621795654296875 * m_b.z) * (((3.0 * m_n.z) * m_n.z) - 1.0))) + ((0.546274006366729736328125 * m_c) * ((m_n.x * m_n.x) - (m_n.y * m_n.y)))));
}

static inline __attribute__((always_inline))
float m_grass_ground_ao(thread const float3& m_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    bool _5538 = ((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[0u] <= 0.0;
    bool _5546;
    if (_5538)
    {
        _5546 = ((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[1u] <= 0.0;
    }
    else
    {
        _5546 = _5538;
    }
    if (_5546)
    {
        return 1.0;
    }
    float m_d = length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy);
    float _5566;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        _5566 = fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - m_d) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    else
    {
        _5566 = 0.0;
    }
    float m_in_main = _5566;
    float m_du = length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy);
    float _5599;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0)
    {
        _5599 = fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - m_du) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0);
    }
    else
    {
        _5599 = 0.0;
    }
    float m_in_under = _5599;
    float3 param = m_world_pos;
    return exp((-((((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[0u] * m_in_main) + (((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[1u] * m_in_under))) * m_grass_ground_cover(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map));
}

static inline __attribute__((always_inline))
uint m_tm_sg_hash(thread const int3& m_q, thread const uint& m_p_salt)
{
    uint m_h = (((uint(m_q.x) * 73856093u) ^ (uint(m_q.y) * 19349663u)) ^ (uint(m_q.z) * 83492791u)) ^ (m_p_salt * 2654435761u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return m_h;
}

static inline __attribute__((always_inline))
float m_tm_sg_coat(thread const float3& m_p_wp, thread const float3& m_p_n, thread const float3& m_p_l, thread const float3& m_p_v, thread const float& m_p_fp, thread const float& m_p_share)
{
    float3 m_h = fast::normalize(m_p_l + m_p_v);
    float m_noh = dot(m_p_n, m_h);
    float m_voh = fast::max(dot(m_p_v, m_h), 0.0500000007450580596923828125);
    bool _19589 = m_noh <= 0.0;
    bool _19597;
    if (!_19589)
    {
        _19597 = dot(m_p_n, m_p_l) <= 0.0;
    }
    else
    {
        _19597 = _19589;
    }
    if (_19597)
    {
        return 0.0;
    }
    float m_fp = fast::max(m_p_fp, 0.0005000000237487256526947021484375);
    float m_dd = ((m_noh * m_noh) * (-0.84000003337860107421875)) + 1.0;
    float m_df = 0.1599999964237213134765625 / ((3.1415927410125732421875 * m_dd) * m_dd);
    float m_lam = (((((0.25 * (m_fp / 0.0005000000237487256526947021484375)) * (m_fp / 0.0005000000237487256526947021484375)) * m_df) * m_noh) * 0.000600000028498470783233642578125) / (4.0 * m_voh);
    float m_level = floor(log2(m_fp / 0.0005000000237487256526947021484375));
    int3 param = int3(floor(m_p_wp / float3(0.0005000000237487256526947021484375 * exp2(m_level))));
    uint param_1 = uint(m_level) + 11u;
    uint m_hh = m_tm_sg_hash(param, param_1);
    float m_r0 = float(m_hh & 65535u) / 65536.0;
    float m_r1 = (float(m_hh >> 16u) + 0.5) / 65536.0;
    float m_k = 0.0;
    if (m_lam < 1.5)
    {
        float m_e = exp(-m_lam);
        m_k = float(m_r0 > m_e);
        m_k += float(m_r0 > (m_e * (1.0 + m_lam)));
        m_k += float(m_r0 > (m_e * ((1.0 + m_lam) + ((0.5 * m_lam) * m_lam))));
    }
    else
    {
        m_k = fast::max(round(m_lam + ((sqrt(m_lam) * sqrt((-2.0) * log(m_r1))) * cos(6.283185482025146484375 * m_r0))), 0.0);
    }
    if (m_k <= 0.0)
    {
        return 0.0;
    }
    float m_loh = fast::max(dot(m_p_l, m_h), 0.100000001490116119384765625);
    float m_area = (0.0005000000237487256526947021484375 / m_fp) * (0.0005000000237487256526947021484375 / m_fp);
    return fast::clamp((((m_k * m_area) * m_p_share) / 0.000600000028498470783233642578125) / (657.6650390625 / (m_loh * m_loh)), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_snow_hoar_at(thread const float3& m_p_world_pos, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _10741 = !(!sc_region_off(param));
    bool _10750;
    if (!_10741)
    {
        _10750 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _10750 = _10741;
    }
    if (_10750)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _10771 = any(m_nuv < float2(0.0));
    bool _10778;
    if (!_10771)
    {
        _10778 = any(m_nuv > float2(1.0));
    }
    else
    {
        _10778 = _10771;
    }
    if (_10778)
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
    float _10822;
    if (m_c.w >= 100.0)
    {
        _10822 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _10822 = 1.0;
    }
    float m_below = _10822;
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
bool sc_scene_roughness_limiter_enabled()
{
    return ((sc_packed_0() >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float bake_margin_depth(thread const float& p_depth, thread const float4x4& p_projection)
{
    bool _1315 = p_projection[3].w != 0.0;
    bool _1323;
    if (_1315)
    {
        _1323 = p_depth > p_projection[3].z;
    }
    else
    {
        _1323 = _1315;
    }
    float _1324;
    if (_1323)
    {
        _1324 = 1.0 - p_depth;
    }
    else
    {
        _1324 = p_depth;
    }
    return _1324;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float depth_output_buffer = {};
    uint2 page_feedback = uint2(0u);
    float positional_shadow_offset = 0.0;
    uint record_fade = sc_multimesh() ? in.record_fade_interp : 0u;
    bool needs_full_hit_unused;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _23597;
        if ((record_fade & 128u) != 0u)
        {
            _23597 = threshold >= share;
        }
        else
        {
            _23597 = threshold < share;
        }
        if (_23597)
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
    float3 normal_map_highp = float3(0.5);
    float normal_map_depth_highp = 1.0;
    float2 screen_uv = gl_FragCoord.xy * (*spvDescriptorSet1.scene_data_block).data.screen_pixel_size;
    float sss_strength_highp = 0.0;
    float4x4 inv_view_matrix = transpose(float4x4(float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0]), float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1]), float4((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 read_model_matrix = transpose(float4x4(float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[0]), float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[1]), float4((*spvDescriptorSet1.instances).data[draw_call.instance_index].transform[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float directional_shadow_offset = 0.0;
    float sun_shadow = 1.0;
    float4 ground_bounce = float4(0.0);
    float ground_sun = 1.0;
    float sky_visibility = 1.0;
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
    float3 m_wp = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
    float m_tm_lod_fp = 0.0;
    bool _23832;
    if (true)
    {
        _23832 = !(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u);
    }
    else
    {
        _23832 = true;
    }
    bool _23840;
    if (_23832)
    {
        _23840 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _23840 = _23832;
    }
    bool _23855;
    if (_23840)
    {
        float3 param = m_wp;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _23855 = m_camera_cutout_discard(param, param_1, param_2, param_3, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _23855 = _23840;
    }
    if (_23855)
    {
        discard_fragment();
    }
    if (true)
    {
        float3 m_wn = fast::normalize((inv_view_matrix * float4(normal_highp, 0.0)).xyz);
        float3 m_tm_pn = m_wn;
        float3 m_tm_land_n = float3(0.0, 2.0, 0.0);
        if (dot(in.m_tm_proj_n, in.m_tm_proj_n) > 0.25)
        {
            float3 m_pn = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * in.m_tm_proj_n);
            m_tm_land_n = m_pn;
            m_tm_pn = fast::normalize(mix(m_wn, m_pn, float3(smoothstep(0.0, 0.1500000059604644775390625, m_wn.y - m_pn.y))));
        }
        float _23910;
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            _23910 = dot(m_tm_pn, inv_view_matrix[2].xyz);
        }
        else
        {
            _23910 = 1.0;
        }
        float m_bk_along = _23910;
        bool _23923 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
        bool _23932;
        if (_23923)
        {
            _23932 = mod(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u], 2.0) > 0.5;
        }
        else
        {
            _23932 = _23923;
        }
        bool _23938;
        if (_23932)
        {
            _23938 = inv_view_matrix[2].y < 0.5;
        }
        else
        {
            _23938 = _23932;
        }
        bool _23954;
        if (_23938)
        {
            _23954 = m_bk_along < (0.800000011920928955078125 * fast::max(fast::max(abs(m_tm_pn.x), abs(m_tm_pn.z)), m_tm_pn.y));
        }
        else
        {
            _23954 = _23938;
        }
        if (_23954)
        {
            discard_fragment();
        }
        bool m_cliff = m_tm_pn.y < 0.819999992847442626953125;
        float m_tm_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
        float3 _23974;
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            _23974 = -inv_view_matrix[2].xyz;
        }
        else
        {
            _23974 = m_wp - inv_view_matrix[3].xyz;
        }
        float3 m_tm_view_v = _23974;
        float _23993;
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            _23993 = m_tm_pix * fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_bank_relief])[2u], 1.0);
        }
        else
        {
            _23993 = length(m_wp - inv_view_matrix[3].xyz);
        }
        float m_tm_cam_d = _23993;
        bool _24019;
        if (false)
        {
            _24019 = !(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u);
        }
        else
        {
            _24019 = false;
        }
        float m_tm_xi = _24019 ? 0.5 : (-1.0);
        float3 m_v = m_tm_view_v;
        float m_cone = fast::max(length(m_v) * m_tm_pix, m_tm_lod_fp);
        m_v = fast::normalize(m_v);
        float3 m_t1 = cross(m_v, m_tm_pn);
        float3 _24040;
        if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
        {
            _24040 = fast::normalize(m_t1);
        }
        else
        {
            _24040 = fast::normalize(cross(m_tm_pn, float3(1.0, 0.0, 0.0) + (float3(0.0, 0.0, 1.0) * step(0.89999997615814208984375, abs(m_tm_pn.x)))));
        }
        m_t1 = _24040;
        float3 m_tm_dpx = m_t1 * m_cone;
        float3 m_tm_dpy = (cross(m_tm_pn, m_t1) * m_cone) / float3(fast::max(abs(dot(m_v, m_tm_pn)), 0.0500000007450580596923828125));
        float m_tm_fp0 = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
        float3 _24088;
        if (dot(in.m_tm_cl_n.xyz, in.m_tm_cl_n.xyz) > 0.5)
        {
            _24088 = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * in.m_tm_cl_n.xyz);
        }
        else
        {
            _24088 = m_wn;
        }
        float3 m_tm_cn = _24088;
        uint2 _24107;
        if (false)
        {
            float3 param_4 = m_tm_pn;
            uint _24112 = m_tm_oct_pack(param_4);
            float3 param_5 = (m_tm_land_n.y < m_tm_cn.y) ? m_tm_land_n : m_tm_cn;
            uint _24122 = m_tm_oct_pack(param_5);
            _24107 = uint2(_24112, _24122);
        }
        else
        {
            _24107 = uint2(0u);
        }
        uint2 m_tm_snow_ng = _24107;
        float m_tm_snow_cn_y = m_tm_cn.y;
        float m_tm_hb_fp = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
        float3 m_albedo = float3(0.0);
        float m_rough = 1.0;
        float3 m_sn = m_wn;
        float m_porosity = 0.0;
        float m_tm_till = 0.0;
        float m_tm_till_k = 0.0;
        float m_tm_gully = 0.0;
        float m_tm_stone_h = 0.0;
        float m_tm_bare_g = 0.0;
        float3 m_tm_macro_n = m_wn;
        float m_tm_sand_b = 0.0;
        float m_tm_stone_b = 0.0;
        float m_tm_rock_b = 0.0;
        float m_tm_sand_dry = 1.0;
        float m_tm_sand_all = 0.0;
        float m_tm_stones_apart = 0.0;
        float m_tm_disp_m = 0.0;
        bool m_tm_vt = false;
        float m_tm_cl_hz = 0.0;
        float3 m_tm_cl_lit_n = float3(0.0);
        int m_tm_vt_side = -1;
        float m_tm_vt_why = -1.0;
        bool _24165 = in.m_tm_cl_p.w > 0.0;
        bool _24172;
        if (!_24165)
        {
            _24172 = in.m_tm_cl_n.w > 0.0;
        }
        else
        {
            _24172 = _24165;
        }
        bool _24179;
        if (!_24172)
        {
            _24179 = in.m_tm_cl_kj > 0.0;
        }
        else
        {
            _24179 = _24172;
        }
        bool m_tm_vt_relief = _24179;
        bool _24187 = m_tm_pn.y > ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[1u];
        bool _24198;
        if (_24187)
        {
            bool _24196;
            if (false)
            {
                float2 param_6 = m_wp.xz;
                _24196 = m_tm_patch_touched(param_6, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
            }
            else
            {
                _24196 = false;
            }
            _24198 = !_24196;
        }
        else
        {
            _24198 = _24187;
        }
        bool m_tm_vt_may = _24198;
        bool _24203 = !(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u);
        bool _24211;
        if (_24203)
        {
            _24211 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params])[3u] > 0.5;
        }
        else
        {
            _24211 = _24203;
        }
        bool _24216;
        if (_24211)
        {
            _24216 = false || m_tm_vt_may;
        }
        else
        {
            _24216 = _24211;
        }
        spvUnsafeArray<float, 5> m_w;
        if (_24216)
        {
            bool _24224 = mod(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u], 2.0) > 0.5;
            bool _24237;
            if (_24224)
            {
                _24237 = m_tm_pn.y < fast::max(abs(m_tm_pn.x), abs(m_tm_pn.z));
            }
            else
            {
                _24237 = _24224;
            }
            if (_24237)
            {
                int _24247;
                if (abs(m_tm_pn.x) >= abs(m_tm_pn.z))
                {
                    _24247 = (m_tm_pn.x > 0.0) ? 0 : 1;
                }
                else
                {
                    _24247 = (m_tm_pn.z > 0.0) ? 2 : 3;
                }
                m_tm_vt_side = _24247;
            }
            int param_7 = m_tm_vt_side;
            bool param_8 = m_tm_vt_relief;
            bool param_9 = m_tm_pn.y > 0.310000002384185791015625;
            bool param_10 = m_tm_lod_fp > 0.0;
            bool param_11 = false;
            bool param_12 = false;
            float3 param_13 = m_wp;
            float3 param_14 = m_tm_dpx;
            float3 param_15 = m_tm_dpy;
            float4 param_16;
            float4 param_17;
            float4 param_18;
            float4 param_19;
            uint2 param_20;
            int param_21;
            float param_22;
            bool _24293 = m_tm_vt_sample(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_terrain_vt_side_hash, spvDescriptorSet3.m_terrain_vt_levels, spvDescriptorSet3.m_terrain_vt_indirection, spvDescriptorSet3.m_terrain_vt_atlas0, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, spvDescriptorSet3.m_terrain_vt_atlas4, spvDescriptorSet3.m_terrain_vt_atlas1, spvDescriptorSet3.m_terrain_vt_atlas2, spvDescriptorSet3.m_terrain_vt_atlas3);
            float4 m_vt0 = param_16;
            float4 m_vt1 = param_17;
            float4 m_vt2 = param_18;
            float4 m_vt3 = param_19;
            uint2 m_vt_key = param_20;
            int m_vt_read_side = param_21;
            m_tm_stones_apart = param_22;
            bool m_vt_ok = _24293;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 1.5)
            {
                page_feedback = m_vt_key;
            }
            m_tm_vt_why = m_vt3.w;
            if (m_vt_ok)
            {
                bool m_vt_whole = true;
                if ((false && m_vt_whole) && m_tm_vt_relief)
                {
                    float3 m_pf_k = (float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj) * (1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_tm_fp0))) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_tm_fp0));
                    float3 param_23 = in.m_tm_cl_p.xyz;
                    float3 param_24 = fast::normalize(in.m_tm_cl_n.xyz);
                    float3 param_25 = m_pf_k;
                    float param_26 = fast::max(0.1500000059604644775390625, m_tm_fp0);
                    float3 m_pf_n = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * m_tm_cl_normal(param_23, param_24, param_25, param_26, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material)));
                    float2 param_27 = m_vt1.xy;
                    int param_28 = m_vt_read_side;
                    m_vt_whole = dot(m_pf_n, m_tm_vt_normal(param_27, param_28)) > 0.800000011920928955078125;
                }
                m_tm_vt_may = m_tm_vt_may && m_vt_whole;
                m_tm_vt = m_vt_whole || false;
                m_tm_cl_hz = m_vt3.z;
                if (m_tm_vt)
                {
                    m_albedo = m_vt0.xyz * m_vt0.xyz;
                    m_rough = m_vt0.w;
                    float2 param_29 = m_vt1.xy;
                    int param_30 = m_vt_read_side;
                    m_sn = m_tm_vt_normal(param_29, param_30);
                    bool _24396 = (m_tm_vt_side >= 0) && (m_vt_read_side < 0);
                    bool _24406;
                    if (_24396)
                    {
                        _24406 = ((m_vt3.w != 0.0) || (m_tm_lod_fp > 0.0)) || false;
                    }
                    else
                    {
                        _24406 = _24396;
                    }
                    if (_24406)
                    {
                        m_sn = m_tm_macro_n;
                    }
                    bool _24417;
                    if (false)
                    {
                        _24417 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_ground_deform_rect])[2u] > 0.0;
                    }
                    else
                    {
                        _24417 = false;
                    }
                    if (_24417)
                    {
                        float2 param_31 = m_wp.xz;
                        float2 m_vt_ps = m_tm_patch_slope(param_31, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
                        m_sn = fast::normalize(m_sn + (float3(m_vt_ps.x, 0.0, m_vt_ps.y) * fast::max(m_sn.y, 0.0)));
                    }
                    m_porosity = m_vt1.z;
                    m_tm_rock_b = m_vt2.x;
                    m_tm_stone_b = m_vt2.x + m_vt2.y;
                    m_tm_sand_b = m_vt2.z;
                    m_tm_sand_all = m_vt2.z;
                    m_tm_till_k = m_vt3.y;
                    m_tm_bare_g = m_vt2.w;
                    m_tm_gully = m_vt3.x;
                    m_w[0] = m_vt2.x;
                    m_w[1] = m_vt2.y;
                    m_w[4] = m_vt2.z;
                    m_w[2] = fast::max(((1.0 - m_vt2.x) - m_vt2.y) - m_vt2.z, 0.0);
                    m_w[3] = 0.0;
                }
            }
        }
        uint m_tm_vt_column = uint(gl_FragCoord.x / fast::max(round(abs(dfdx(gl_FragCoord.x))), 1.0));
        bool _24494 = (!(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)) && true;
        bool _24502;
        if (_24494)
        {
            _24502 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params])[3u] > 0.5;
        }
        else
        {
            _24502 = _24494;
        }
        bool _24510;
        if (_24502)
        {
            _24510 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 1.5;
        }
        else
        {
            _24510 = _24502;
        }
        bool _24516;
        if (_24510)
        {
            _24516 = (m_tm_vt_column & 1u) == 1u;
        }
        else
        {
            _24516 = _24510;
        }
        if (_24516)
        {
            int _24522;
            if (true && (!m_tm_vt_may))
            {
                int _24530;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 3.5)
                {
                    int _24540;
                    if (m_tm_pn.y <= ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[1u])
                    {
                        _24540 = 7;
                    }
                    else
                    {
                        bool _24550;
                        if (false)
                        {
                            float2 param_32 = m_wp.xz;
                            _24550 = m_tm_patch_touched(param_32, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
                        }
                        else
                        {
                            _24550 = false;
                        }
                        _24540 = _24550 ? 6 : 2;
                    }
                    _24530 = _24540;
                }
                else
                {
                    _24530 = 2;
                }
                _24522 = _24530;
            }
            else
            {
                int _24559;
                if (false && (!m_tm_vt))
                {
                    _24559 = 2;
                }
                else
                {
                    int _24565;
                    if (m_tm_vt_why > 1.5)
                    {
                        _24565 = int(m_tm_vt_why + 1.5);
                    }
                    else
                    {
                        _24565 = int(m_tm_vt_why != 0.0);
                    }
                    _24559 = _24565;
                }
                _24522 = _24559;
            }
            int param_33 = _24522 + 0;
            bool param_34 = false;
            float3 param_35 = m_wp;
            page_feedback = m_tm_vt_report(param_33, param_34, param_35);
            if (false)
            {
                bool _24593;
                if (false)
                {
                    _24593 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_ground_deform_rect])[2u] > 0.0;
                }
                else
                {
                    _24593 = false;
                }
                uint2 param_36 = page_feedback;
                bool param_37 = _24593;
                page_feedback = m_tm_vt_report_patch(param_36, param_37);
            }
        }
        if (false && (!m_tm_vt))
        {
            needs_full_hit_unused = true;
        }
        if (false && (!m_tm_vt))
        {
            m_w[0] = 1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_rock_cos - 0.07999999821186065673828125, (*spvDescriptorSet3.material).m_tm_rock_cos + 0.039999999105930328369140625, m_tm_cn.y);
            m_w[1] = 0.0;
            m_w[2] = 1.0 - m_w[0];
            m_w[3] = 0.0;
            m_w[4] = 0.0;
            m_albedo = mix((*spvDescriptorSet3.material).m_tm_soil_color.xyz, (*spvDescriptorSet3.material).m_tm_rock_color.xyz, float3(m_w[0]));
            m_rough = mix((*spvDescriptorSet3.material).m_tm_soil_roughness, (*spvDescriptorSet3.material).m_tm_rock_roughness, m_w[0]);
            m_porosity = mix((*spvDescriptorSet3.material).m_tm_soil_porosity, (*spvDescriptorSet3.material).m_tm_rock_porosity, m_w[0]);
            m_tm_rock_b = m_w[0];
            m_tm_stone_b = m_w[0];
        }
        spvUnsafeArray<float3, 5> m_alb;
        if (((!m_tm_vt) && true) && true)
        {
            float m_tm_sb = 1.0 + (2.0 * smoothstep(0.0500000007450580596923828125, 0.60000002384185791015625, m_tm_fp0));
            float3 param_38 = (m_wp / float3(5.0)) + float3(11.0);
            float3 param_39 = (m_wp / float3(1.2999999523162841796875)) + float3(23.0);
            float m_tm_edge_n = ((m_tm_vn(param_38) - 0.5) * 0.23999999463558197021484375) + (((m_tm_vn(param_39) - 0.5) * 0.119999997317790985107421875) * (1.0 - smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, m_tm_fp0)));
            float m_tm_ny = m_tm_cn.y + m_tm_edge_n;
            float m_steep = 1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_rock_cos - (0.07999999821186065673828125 * m_tm_sb), (*spvDescriptorSet3.material).m_tm_rock_cos + (0.039999999105930328369140625 * m_tm_sb), m_tm_ny);
            float m_beach_sand = -1.0;
            m_tm_till = 0.0;
            m_tm_gully = 0.0;
            float m_tm_drain = -1000000000.0;
            bool _24723;
            if (true)
            {
                _24723 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0;
            }
            else
            {
                _24723 = true;
            }
            if (_24723)
            {
                float3 param_40 = m_wp;
                float4 m_g = m_terrain_geology(param_40, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map);
                m_tm_drain = m_g.w;
                m_beach_sand = fast::clamp(-m_g.x, 0.0, 1.0);
                float m_cliff_rock = 1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_cliff_cos - (0.07999999821186065673828125 * m_tm_sb), (*spvDescriptorSet3.material).m_tm_cliff_cos + (0.039999999105930328369140625 * m_tm_sb), m_tm_ny);
                float m_rock = fast::max(smoothstep(0.20000000298023223876953125, 0.800000011920928955078125, fast::clamp(m_g.y, 0.0, 1.0) + (m_tm_edge_n * 2.5)), m_cliff_rock);
                float m_till = fast::clamp(-m_g.z, 0.0, 1.0) * (1.0 - m_rock);
                m_tm_till = m_till;
                float m_sg = fast::clamp(m_g.z, 0.0, 1.0);
                if (m_sg > 0.0)
                {
                    float3 m_sp = float3(m_wp.x / 20.0, m_wp.y / 40.0, m_wp.z / 20.0);
                    float m_edge = fast::min(m_sg * 3.0, 1.0) * fast::min((1.0 - m_sg) * 3.0, 1.0);
                    float3 param_41 = m_sp;
                    float3 param_42 = (m_sp * 3.099999904632568359375) + float3(7.0);
                    m_sg = fast::clamp(m_sg + (m_edge * (((m_tm_vn(param_41) - 0.5) * 0.89999997615814208984375) + ((m_tm_vn(param_42) - 0.5) * 0.300000011920928955078125))), 0.0, 1.0);
                }
                float m_scree = (m_sg * (1.0 - m_rock)) + (0.449999988079071044921875 * m_till);
                float m_rest = fast::max((1.0 - m_rock) - m_scree, 0.0);
                float m_regolith = smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, m_sg) * (1.0 - m_till);
                m_scree += (m_rest * m_regolith);
                m_rest *= (1.0 - m_regolith);
                float m_bare_near = m_steep * fast::max(smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, fast::clamp(m_g.y, 0.0, 1.0)), smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, fast::clamp(m_g.z, 0.0, 1.0)));
                m_scree += (m_rest * m_bare_near);
                m_rest *= (1.0 - m_bare_near);
                bool _24868 = m_rest > 0.0;
                bool _24876;
                if (_24868)
                {
                    _24876 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect])[2u] > 0.0;
                }
                else
                {
                    _24876 = _24868;
                }
                if (_24876)
                {
                    float2 m_rr = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect].zw;
                    float m_ro = 6.0 / ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect])[2u];
                    float m_wall = fast::max(fast::max(spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr + float2(m_ro, 0.0)), level(0.0)).x, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr - float2(m_ro, 0.0)), level(0.0)).x), fast::max(spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr + float2(0.0, m_ro)), level(0.0)).x, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr - float2(0.0, m_ro)), level(0.0)).x));
                    m_wall = fast::max(m_wall, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_rr, level(0.0)).x);
                    m_wall = smoothstep(0.0500000007450580596923828125, 0.4000000059604644775390625, m_wall) * (1.0 - smoothstep(0.819999992847442626953125, 0.89999997615814208984375, m_tm_ny));
                    bool _24957 = all(m_rr > float2(0.0199999995529651641845703125));
                    bool _24963;
                    if (_24957)
                    {
                        _24963 = all(m_rr < float2(0.980000019073486328125));
                    }
                    else
                    {
                        _24963 = _24957;
                    }
                    m_wall *= float(_24963);
                    m_scree += (m_rest * m_wall);
                    m_rest *= (1.0 - m_wall);
                }
                float m_alluvium = smoothstep((*spvDescriptorSet3.material).m_tm_alluvium_area, (*spvDescriptorSet3.material).m_tm_alluvium_area + 1.0, m_g.w) * smoothstep(0.920000016689300537109375, 0.9700000286102294921875, m_tm_cn.y + (m_tm_edge_n * 0.1500000059604644775390625));
                float3 param_43 = m_wp;
                float param_44 = m_tm_cn.y;
                float2 m_tm_gl = m_terrain_gully(param_43, param_44, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_terrain_tile_flow_map);
                float3 param_45 = (m_wp * 0.699999988079071044921875) + float3(31.0);
                m_tm_gully = (m_tm_gl.x * (1.0 - m_rock)) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_tm_vn(param_45)));
                m_tm_gully = fast::clamp(m_tm_gully, 0.0, 1.0);
                m_scree += (m_rest * m_tm_gully);
                m_rest *= (1.0 - m_tm_gully);
                m_alluvium = fast::max(m_alluvium, smoothstep(0.1500000059604644775390625, 0.800000011920928955078125, m_tm_gl.y) * smoothstep(0.949999988079071044921875, 0.98500001430511474609375, m_tm_cn.y + (m_tm_edge_n * 0.1500000059604644775390625)));
                m_w[0] = m_rock;
                m_w[1] = m_scree;
                m_w[2] = m_rest * (1.0 - m_alluvium);
                m_w[3] = m_rest * m_alluvium;
            }
            else
            {
                m_w[0] = m_steep;
                m_w[1] = 0.0;
                m_w[2] = 1.0 - m_steep;
                m_w[3] = 0.0;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0)
                {
                    float3 param_46 = m_wp;
                    m_beach_sand = fast::clamp(-m_terrain_geology(param_46, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map).x, 0.0, 1.0);
                }
            }
            float _25075;
            if (m_beach_sand >= 0.0)
            {
                _25075 = fast::max(m_beach_sand, 1.0 - smoothstep(-0.20000000298023223876953125, 0.300000011920928955078125, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level));
            }
            else
            {
                _25075 = 1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_beach_height * 0.60000002384185791015625, (*spvDescriptorSet3.material).m_tm_beach_height, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level);
            }
            float m_sand = _25075;
            if (m_beach_sand >= 0.0)
            {
                float3 param_47 = float3(m_wp.x / 23.0, 0.0, m_wp.z / 23.0);
                float m_reach = mix(0.4000000059604644775390625, 0.89999997615814208984375, m_tm_vn(param_47));
                m_sand = fast::max(m_sand, (m_w[2] + m_w[3]) * (1.0 - smoothstep(m_reach, m_reach + 0.4000000059604644775390625, (m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u], 0.0))));
            }
            m_tm_sand_all = m_sand;
            float m_sand_fringe = 1.0 - smoothstep(0.89999997615814208984375, 1.0, m_beach_sand);
            float m_sand_gate = fast::max(1.0 - smoothstep(0.681999981403350830078125, 0.71899998188018798828125, m_tm_cn.y), m_sand_fringe * (1.0 - smoothstep(0.7990000247955322265625, 0.828999996185302734375, m_tm_cn.y)));
            bool _25170;
            if (true)
            {
                _25170 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0;
            }
            else
            {
                _25170 = true;
            }
            float _25171;
            if (_25170)
            {
                float3 param_48 = m_wp;
                _25171 = smoothstep(0.89999997615814208984375, 1.0, m_terrain_dune_cover(param_48, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map));
            }
            else
            {
                _25171 = 0.0;
            }
            float m_tm_dune_hold = _25171;
            m_sand_gate = mix(m_sand_gate, 1.0 - smoothstep(0.57400000095367431640625, 0.64300000667572021484375, m_tm_cn.y), m_tm_dune_hold);
            float _25191;
            if (m_beach_sand > 0.0)
            {
                _25191 = mix(m_steep, m_sand_gate, m_beach_sand);
            }
            else
            {
                _25191 = m_steep;
            }
            float m_sand_steep = _25191;
            m_sand *= (1.0 - m_sand_steep);
            for (int m_i = 0; m_i < 4; m_i++)
            {
                m_w[m_i] *= (1.0 - m_sand);
            }
            m_w[4] = m_sand;
            float m_tm_riser = 1.0 - smoothstep(0.5, 0.62000000476837158203125, m_tm_pn.y);
            if (m_tm_riser > 0.0)
            {
                float m_moved = 0.0;
                for (int m_i_1 = 1; m_i_1 < 5; m_i_1++)
                {
                    m_moved += (m_w[m_i_1] * m_tm_riser);
                    m_w[m_i_1] *= (1.0 - m_tm_riser);
                }
                m_w[0] += m_moved;
            }
            spvUnsafeArray<float, 5> m_dmv = spvUnsafeArray<float, 5>({ 0.0, 0.0, 0.0, 0.0, 0.0 });
            float m_top = -1000000000.0;
            m_tm_stone_h = 0.0;
            spvUnsafeArray<float, 5> m_rgh;
            spvUnsafeArray<float3, 5> m_dns;
            spvUnsafeArray<float, 5> m_hb;
            for (int m_i_2 = 0; m_i_2 < 5; m_i_2++)
            {
                m_alb[m_i_2] = float3(0.0);
                m_rgh[m_i_2] = 1.0;
                m_dns[m_i_2] = float3(0.0);
                m_hb[m_i_2] = -1000000000.0;
            }
            float3 param_49 = m_wp;
            float3 param_50 = m_tm_pn;
            float3 param_51 = m_tm_dpx;
            float3 param_52 = m_tm_dpy;
            float3 param_53;
            float2 _25301 = m_tm_layer_common(param_49, param_50, param_51, param_52, param_53);
            float3 m_tm_lc_dn = param_53;
            float2 m_tm_lc = _25301;
            float3 param_54 = (m_wp / float3(25.0)) + float3(71.0);
            float3 param_55 = (m_wp / float3(8.0)) + float3(5.0);
            float4 m_tm_om_rock = float4(1.0 - smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_tm_pn.y), smoothstep(0.37999999523162841796875, 0.62000000476837158203125, (0.699999988079071044921875 * m_tm_vn(param_54)) + (0.300000011920928955078125 * m_tm_vn(param_55))), 0.0, 0.0);
            float4 m_tm_om2_rock = float4(0.0);
            float4 m_tm_om_scree = float4(0.0);
            float4 m_tm_om2_scree = float4(0.0);
            if (m_w[0] > 0.001000000047497451305389404296875)
            {
                float3 param_56 = m_wp;
                float3 param_57 = m_tm_pn;
                bool param_58 = m_cliff;
                float3 param_59 = m_tm_dpx;
                float3 param_60 = m_tm_dpy;
                float param_61 = m_tm_xi;
                float4 param_62 = m_tm_om_rock;
                float4 param_63 = m_tm_om2_rock;
                float2 param_64 = m_tm_lc;
                float3 param_65 = m_tm_lc_dn;
                float3 param_66;
                float param_67;
                float3 param_68;
                float param_69;
                float param_70;
                m_tm_rock(param_56, param_57, param_58, param_59, param_60, param_61, param_62, param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, (*spvDescriptorSet3.material));
                float3 m_a = param_66;
                float m_r = param_67;
                float3 m_d = param_68;
                float m_h = param_69;
                float m_dm = param_70;
                m_dmv[0] = m_dm;
                m_alb[0] = m_a;
                m_rgh[0] = m_r;
                m_dns[0] = m_d;
                m_hb[0] = m_w[0] + ((m_h * (*spvDescriptorSet3.material).m_tm_blend_depth) * 2.0);
            }
            if (m_w[1] > 0.001000000047497451305389404296875)
            {
                float3 param_71 = m_wp;
                float3 param_72 = m_tm_pn;
                bool param_73 = m_cliff;
                float3 param_74 = m_tm_dpx;
                float3 param_75 = m_tm_dpy;
                float param_76 = m_tm_xi;
                float4 param_77 = m_tm_om_scree;
                float4 param_78 = m_tm_om2_scree;
                float2 param_79 = m_tm_lc;
                float3 param_80 = m_tm_lc_dn;
                float3 param_81;
                float param_82;
                float3 param_83;
                float param_84;
                float param_85;
                m_tm_scree(param_71, param_72, param_73, param_74, param_75, param_76, param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, param_85, (*spvDescriptorSet3.material));
                float3 m_a_1 = param_81;
                float m_r_1 = param_82;
                float3 m_d_1 = param_83;
                float m_h_1 = param_84;
                float m_dm_1 = param_85;
                m_dmv[1] = m_dm_1;
                float3 m_sp_1 = float3(m_wp.x / 12.0, m_wp.y / 30.0, m_wp.z / 12.0);
                float3 param_86 = m_sp_1 + float3(3.0);
                m_a_1 *= (0.89999997615814208984375 + (0.20000000298023223876953125 * m_tm_vn(param_86)));
                m_tm_stone_h = m_h_1;
                m_alb[1] = m_a_1;
                m_rgh[1] = m_r_1;
                m_dns[1] = m_d_1;
                m_hb[1] = m_w[1] + ((m_h_1 * (*spvDescriptorSet3.material).m_tm_blend_depth) * 2.0);
            }
            float _25475;
            if ((m_w[2] + m_w[3]) > 0.001000000047497451305389404296875)
            {
                float3 param_87 = m_wp;
                float3 param_88 = m_wp;
                float param_89 = m_tm_climate_bare(param_87, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
                float param_90 = m_tm_fp0;
                _25475 = m_wc_bare_patch(param_88, param_89, param_90);
            }
            else
            {
                _25475 = 0.0;
            }
            float m_tm_bare_k = _25475;
            float _25492;
            if (m_tm_bare_k > 0.0)
            {
                float3 param_91 = m_wp;
                _25492 = m_wc_climate_bare_cold(param_91, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
            }
            else
            {
                _25492 = 0.0;
            }
            float m_tm_bare_cf = _25492;
            float m_tm_bare_cold_k = (m_tm_bare_k * m_tm_bare_cf) * 0.0;
            float3 m_tm_bare_soil_rgb = mix((*spvDescriptorSet3.material).m_tm_bare_soil_color.xyz, (*spvDescriptorSet3.material).m_tm_bare_cold_color.xyz, float3(m_tm_bare_cf));
            float3 m_tm_bare_alluvium_rgb = mix((*spvDescriptorSet3.material).m_tm_bare_alluvium_color.xyz, (*spvDescriptorSet3.material).m_tm_bare_cold_color.xyz, float3(m_tm_bare_cf));
            bool _25534;
            if (true)
            {
                _25534 = (m_w[2] + m_w[3]) > 0.001000000047497451305389404296875;
            }
            else
            {
                _25534 = true;
            }
            float _25535;
            if (_25534)
            {
                float3 param_92 = m_wp;
                _25535 = m_wc_climate_tundra(param_92, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
            }
            else
            {
                _25535 = 0.0;
            }
            float m_tm_tundra = _25535;
            m_tm_bare_g = m_tm_bare_k * fast::clamp(m_w[2] + m_w[3], 0.0, 1.0);
            float _25558;
            if ((m_w[2] + m_w[3]) > 0.001000000047497451305389404296875)
            {
                float3 param_93 = m_wp;
                _25558 = m_tm_climate_cured(param_93, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
            }
            else
            {
                _25558 = 0.0;
            }
            float m_tm_cured = _25558;
            float3 param_94 = m_wp;
            float m_tm_om_mud = m_ground_deform_mud(param_94, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
            float m_tm_om_bank = 1.0 - smoothstep(0.60000002384185791015625, 0.7400000095367431640625, m_tm_pn.y);
            float m_tm_om_trail = 0.0;
            float m_tm_om_burn = 0.0;
            float m_tm_burn_b = 0.0;
            float m_tm_turned = 0.0;
            float m_tm_turned_scan = 0.0;
            uint param_95 = 5u;
            bool _25582 = !sc_region_off(param_95);
            bool _25590;
            if (_25582)
            {
                _25590 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u] > 0.0;
            }
            else
            {
                _25590 = _25582;
            }
            if (_25590)
            {
                float2 m_suv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].zw;
                bool _25610 = all(m_suv > float2(0.0));
                bool _25616;
                if (_25610)
                {
                    _25616 = all(m_suv < float2(1.0));
                }
                else
                {
                    _25616 = _25610;
                }
                if (_25616)
                {
                    float4 m_tm_st = spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_suv, level(0.0));
                    float3 param_96 = (m_wp * float3(2.2000000476837158203125, 0.0, 2.2000000476837158203125)) + float3(31.0);
                    m_tm_om_trail = smoothstep(0.2800000011920928955078125, 0.4799999892711639404296875, m_tm_st.x + ((m_tm_vn(param_96) - 0.5) * 0.4000000059604644775390625));
                    if (m_tm_st.z > 0.00999999977648258209228515625)
                    {
                        m_tm_burn_b = m_tm_st.z;
                        m_tm_turned = m_tm_st.w;
                        float3 param_97 = m_wp;
                        float param_98 = m_tm_st.z;
                        m_tm_om_burn = m_tm_burn_cover(param_97, param_98);
                    }
                    float3 param_99 = m_wp;
                    float param_100 = m_tm_st.w;
                    float2 param_101 = m_suv;
                    float param_102 = m_tm_macro_n.y;
                    m_tm_turned_scan = 0.0 * m_tm_turned_cover(param_99, param_100, param_101, param_102);
                    m_tm_om_mud = fast::max(m_tm_om_mud, m_tm_turned_scan);
                    m_tm_om_burn *= (1.0 - m_tm_turned_scan);
                }
            }
            float4 m_tm_om_soil = float4(m_tm_cured * (1.0 - m_tm_bare_k), m_tm_bare_k - m_tm_bare_cold_k, m_tm_om_mud, m_tm_om_bank);
            float4 m_tm_om2_soil = float4(0.0, m_tm_om_trail, m_tm_om_burn, m_tm_bare_cold_k);
            float4 m_tm_om_alluvium = float4((0.800000011920928955078125 * m_tm_cured) * (1.0 - m_tm_bare_k), m_tm_bare_k - m_tm_bare_cold_k, m_tm_om_mud, m_tm_om_bank);
            float _25704;
            if (m_tm_drain > (-100000000.0))
            {
                _25704 = smoothstep((*spvDescriptorSet3.material).m_tm_alluvium_area + 1.5, (*spvDescriptorSet3.material).m_tm_alluvium_area + 2.5, m_tm_drain) * smoothstep(0.89999997615814208984375, 0.959999978542327880859375, m_tm_cn.y);
            }
            else
            {
                _25704 = 0.0;
            }
            float4 m_tm_om2_alluvium = float4(_25704, m_tm_om_trail, m_tm_om_burn, m_tm_bare_cold_k);
            float4 m_tm_om_sand = float4(1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_beach_height, (*spvDescriptorSet3.material).m_tm_beach_height + 4.0, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level), 0.0, 0.0, 0.0);
            float4 m_tm_om2_sand = float4(0.0);
            if (m_w[2] > 0.001000000047497451305389404296875)
            {
                float3 param_103 = m_wp;
                float3 param_104 = m_tm_pn;
                bool param_105 = m_cliff;
                float3 param_106 = m_tm_dpx;
                float3 param_107 = m_tm_dpy;
                float param_108 = m_tm_xi;
                float4 param_109 = m_tm_om_soil;
                float4 param_110 = m_tm_om2_soil;
                float2 param_111 = m_tm_lc;
                float3 param_112 = m_tm_lc_dn;
                float3 param_113;
                float param_114;
                float3 param_115;
                float param_116;
                float param_117;
                m_tm_soil(param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115, param_116, param_117, (*spvDescriptorSet3.material));
                float3 m_a_2 = param_113;
                float m_r_2 = param_114;
                float3 m_d_2 = param_115;
                float m_h_2 = param_116;
                float m_dm_2 = param_117;
                m_dmv[2] = m_dm_2;
                float3 m_a_scan = m_a_2;
                float3 param_118 = m_wp;
                float param_119 = m_tm_fp0;
                float3 param_120 = m_tm_bare_soil_rgb;
                float3 param_121 = m_wp;
                float param_122 = m_tm_burn_b;
                float param_123 = m_tm_turned;
                m_a_2 *= (mix(mix(mix(mix((*spvDescriptorSet3.material).m_tm_soil_color.xyz, (*spvDescriptorSet3.material).m_tm_tundra_cover_color.xyz, float3(m_tm_tundra)), m_tm_cured_cover(param_118, param_119, param_120, (*spvDescriptorSet3.material)), float3(m_tm_cured)), m_tm_bare_soil_rgb, float3(m_tm_bare_k)), m_tm_burn_tint(param_121, param_122, param_123), float3(m_tm_om_burn)) / fast::max((*spvDescriptorSet3.material).m_tm_soil_color.xyz, float3(0.001000000047497451305389404296875)));
                m_a_2 = mix(m_a_2, (m_a_scan * float3(0.086000002920627593994140625, 0.06599999964237213134765625, 0.046999998390674591064453125)) / fast::max((*spvDescriptorSet3.material).m_tm_soil_color.xyz, float3(0.001000000047497451305389404296875)), float3(m_tm_turned_scan));
                m_alb[2] = m_a_2;
                m_rgh[2] = m_r_2;
                m_dns[2] = m_d_2;
                m_hb[2] = m_w[2] + ((m_h_2 * (*spvDescriptorSet3.material).m_tm_blend_depth) * 2.0);
            }
            if (m_w[3] > 0.001000000047497451305389404296875)
            {
                float3 param_124 = m_wp;
                float3 param_125 = m_tm_pn;
                bool param_126 = m_cliff;
                float3 param_127 = m_tm_dpx;
                float3 param_128 = m_tm_dpy;
                float param_129 = m_tm_xi;
                float4 param_130 = m_tm_om_alluvium;
                float4 param_131 = m_tm_om2_alluvium;
                float2 param_132 = m_tm_lc;
                float3 param_133 = m_tm_lc_dn;
                float3 param_134;
                float param_135;
                float3 param_136;
                float param_137;
                float param_138;
                m_tm_alluvium(param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, param_138, (*spvDescriptorSet3.material));
                float3 m_a_3 = param_134;
                float m_r_3 = param_135;
                float3 m_d_3 = param_136;
                float m_h_3 = param_137;
                float m_dm_3 = param_138;
                m_dmv[3] = m_dm_3;
                float3 m_a_scan_1 = m_a_3;
                float3 param_139 = m_wp;
                float param_140 = m_tm_fp0;
                float3 param_141 = m_tm_bare_alluvium_rgb;
                float3 param_142 = m_wp;
                float param_143 = m_tm_burn_b;
                float param_144 = m_tm_turned;
                m_a_3 *= (mix(mix(mix(mix((*spvDescriptorSet3.material).m_tm_alluvium_color.xyz, (*spvDescriptorSet3.material).m_tm_tundra_cover_color.xyz, float3(m_tm_tundra)), m_tm_cured_cover(param_139, param_140, param_141, (*spvDescriptorSet3.material)), float3(0.800000011920928955078125 * m_tm_cured)), m_tm_bare_alluvium_rgb, float3(m_tm_bare_k)), m_tm_burn_tint(param_142, param_143, param_144), float3(m_tm_om_burn)) / fast::max((*spvDescriptorSet3.material).m_tm_alluvium_color.xyz, float3(0.001000000047497451305389404296875)));
                m_a_3 = mix(m_a_3, (m_a_scan_1 * float3(0.086000002920627593994140625, 0.06599999964237213134765625, 0.046999998390674591064453125)) / fast::max((*spvDescriptorSet3.material).m_tm_alluvium_color.xyz, float3(0.001000000047497451305389404296875)), float3(m_tm_turned_scan));
                m_alb[3] = m_a_3;
                m_rgh[3] = m_r_3;
                m_dns[3] = m_d_3;
                m_hb[3] = m_w[3] + ((m_h_3 * (*spvDescriptorSet3.material).m_tm_blend_depth) * 2.0);
            }
            if (m_w[4] > 0.001000000047497451305389404296875)
            {
                float3 param_145 = m_wp;
                float3 param_146 = m_tm_pn;
                bool param_147 = m_cliff;
                float3 param_148 = m_tm_dpx;
                float3 param_149 = m_tm_dpy;
                float param_150 = m_tm_xi;
                float4 param_151 = m_tm_om_sand;
                float4 param_152 = m_tm_om2_sand;
                float2 param_153 = m_tm_lc;
                float3 param_154 = m_tm_lc_dn;
                float3 param_155;
                float param_156;
                float3 param_157;
                float param_158;
                float param_159;
                m_tm_sand(param_145, param_146, param_147, param_148, param_149, param_150, param_151, param_152, param_153, param_154, param_155, param_156, param_157, param_158, param_159, (*spvDescriptorSet3.material));
                float3 m_a_4 = param_155;
                float m_r_4 = param_156;
                float3 m_d_4 = param_157;
                float m_h_4 = param_158;
                float m_dm_4 = param_159;
                m_dmv[4] = m_dm_4;
                float3 param_160 = m_wp;
                float param_161 = m_tm_fp0;
                float3 param_162 = m_a_4;
                float3 _26016 = m_tm_sand_grain(param_160, param_161, param_162);
                m_a_4 = param_162;
                m_d_4 += _26016;
                float3 param_163 = m_wp;
                float m_tm_sdepth = m_terrain_sand_interdune(param_163, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_sand_interdune_map);
                if (true)
                {
                    float2 param_164 = m_wp.xz;
                    float param_165 = m_wn.y;
                    float param_166 = m_tm_sdepth;
                    m_a_4 *= m_tm_dune_tone(param_164, param_165, param_166);
                }
                if (true)
                {
                    float2 param_167 = m_wp.xz;
                    float param_168 = m_wn.y;
                    float param_169 = m_tm_sdepth;
                    float2 param_170 = m_wp.xz;
                    float param_171 = m_tm_dune_lag(param_167, param_168, param_169);
                    float2 param_172 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sand_wind].xy;
                    float param_173 = m_tm_fp0;
                    float3 param_174;
                    float2 _26063 = m_tm_granule_ripples(param_170, param_171, param_172, param_173, param_174);
                    float3 m_gt = param_174;
                    float2 m_gs = _26063;
                    m_a_4 *= m_gt;
                    m_d_4 -= float3(m_gs.x, 0.0, m_gs.y);
                }
                m_alb[4] = m_a_4;
                m_rgh[4] = m_r_4;
                m_dns[4] = m_d_4;
                m_hb[4] = m_w[4] + ((m_h_4 * (*spvDescriptorSet3.material).m_tm_blend_depth) * 2.0);
            }
            for (int m_i_3 = 0; m_i_3 < 5; m_i_3++)
            {
                m_top = fast::max(m_top, m_hb[m_i_3]);
            }
            float m_total = 0.0;
            m_albedo = float3(0.0);
            m_rough = 0.0;
            float3 m_dn = float3(0.0);
            m_porosity = 0.0;
            spvUnsafeArray<float, 5> _26121 = spvUnsafeArray<float, 5>({ (*spvDescriptorSet3.material).m_tm_rock_porosity, (*spvDescriptorSet3.material).m_tm_scree_porosity, (*spvDescriptorSet3.material).m_tm_soil_porosity, (*spvDescriptorSet3.material).m_tm_alluvium_porosity, (*spvDescriptorSet3.material).m_tm_sand_porosity });
            spvUnsafeArray<float, 5> m_por = _26121;
            m_tm_sand_b = 0.0;
            m_tm_stone_b = 0.0;
            m_tm_rock_b = 0.0;
            m_tm_sand_dry = 1.0;
            float m_tm_hb_depth = mix((*spvDescriptorSet3.material).m_tm_blend_depth, fast::max((*spvDescriptorSet3.material).m_tm_blend_depth, 1.0), smoothstep(0.100000001490116119384765625, 1.0, m_tm_hb_fp));
            float _26144;
            for (int m_i_4 = 0; m_i_4 < 5; m_i_4++)
            {
                if (m_w[m_i_4] > 0.001000000047497451305389404296875)
                {
                    _26144 = fast::max((m_hb[m_i_4] - m_top) + m_tm_hb_depth, 0.0);
                }
                else
                {
                    _26144 = 0.0;
                }
                float m_b = _26144;
                m_total += m_b;
                m_albedo += (m_alb[m_i_4] * m_b);
                m_rough += (m_rgh[m_i_4] * m_b);
                m_dn += (m_dns[m_i_4] * m_b);
                m_porosity += (m_por[m_i_4] * m_b);
                m_tm_disp_m += (m_dmv[m_i_4] * m_b);
                m_tm_sand_b = (m_i_4 == 4) ? m_b : m_tm_sand_b;
                m_tm_stone_b += ((m_i_4 < 2) ? m_b : 0.0);
                m_tm_rock_b = (m_i_4 == 0) ? m_b : m_tm_rock_b;
            }
            m_total = fast::max(m_total, 9.9999997473787516355514526367188e-06);
            m_tm_sand_b /= m_total;
            m_tm_stone_b /= m_total;
            m_tm_rock_b /= m_total;
            m_albedo /= float3(m_total);
            m_rough /= m_total;
            m_dn /= float3(m_total);
            m_porosity /= m_total;
            m_tm_disp_m /= m_total;
            m_sn = fast::normalize(m_wn + m_dn);
            m_tm_macro_n = m_wn;
            bool _26248 = in.m_tm_cl_p.w > 0.0;
            bool _26255;
            if (!_26248)
            {
                _26255 = in.m_tm_cl_n.w > 0.0;
            }
            else
            {
                _26255 = _26248;
            }
            bool _26261;
            if (!_26255)
            {
                _26261 = in.m_tm_cl_kj > 0.0;
            }
            else
            {
                _26261 = _26255;
            }
            if (_26261)
            {
                float m_cl_fp = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
                float m_cl_eta = 1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_cl_fp);
                float3 m_cl_k0 = float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj);
                float3 m_cl_nb = fast::normalize(in.m_tm_cl_n.xyz);
                if (false)
                {
                    float m_cl_ml = fast::max(length(m_cl_nb.xz), 9.9999997473787516355514526367188e-05);
                    float3 param_175 = in.m_tm_cl_p.xyz;
                    float2 param_176 = m_cl_k0.xy;
                    float param_177 = m_cl_ml / fast::max(m_cl_nb.y, 0.001000000047497451305389404296875);
                    float3 param_178 = float3(m_cl_nb.x, 0.0, m_cl_nb.z) / float3(m_cl_ml);
                    float2 _26314 = m_tm_cl_scale(param_175, param_176, param_177, param_178, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                    m_cl_k0.x = _26314.x;
                    m_cl_k0.y = _26314.y;
                }
                float3 m_cl_kk = (m_cl_k0 * m_cl_eta) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_cl_fp));
                float3 param_179 = in.m_tm_cl_p.xyz;
                float3 param_180 = m_cl_nb;
                float3 param_181 = m_cl_k0;
                float param_182 = 0.60000002384185791015625;
                bool param_183 = m_cl_eta < 1.0;
                float3 param_184 = m_cl_kk;
                float param_185 = fast::max(0.1500000059604644775390625, m_cl_fp);
                float3 param_186;
                float3 _26346 = m_tm_cl_normals(param_179, param_180, param_181, param_182, param_183, param_184, param_185, param_186, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                float3 m_cl_nf = param_186;
                float3 m_cl_n = _26346;
                if (m_cl_eta < 1.0)
                {
                    float m_cl_c = fast::clamp(dot(m_cl_nf, m_cl_nb), 0.20000000298023223876953125, 1.0);
                    float m_cl_var = ((1.0 / (m_cl_c * m_cl_c)) - 1.0) * (1.0 - (m_cl_eta * m_cl_eta));
                    float m_cl_a = m_rough * m_rough;
                    m_rough = sqrt(sqrt((m_cl_a * m_cl_a) + (2.0 * m_cl_var)));
                }
                m_cl_n = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * m_cl_n);
                m_sn = fast::normalize(m_cl_n + m_dn);
                m_tm_macro_n = m_cl_n;
                m_tm_cl_lit_n = m_sn;
            }
            if (in.m_tm_tc_p.w > 0.5)
            {
                float3 param_187 = in.m_tm_tc_p.xyz;
                float2 param_188 = in.m_tm_tc_g;
                float param_189 = m_tm_fp0;
                float2 m_tc = m_tm_terracette(param_187, param_188, param_189, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_terrain_stand_map);
                float3 param_190 = in.m_tm_tc_p.xyz;
                float2 param_191 = in.m_tm_tc_g;
                float param_192 = m_tm_fp0;
                float m_tc_var = m_tm_terracette_var(param_190, param_191, param_192, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_terrain_stand_map);
                if (m_tc_var > 0.0)
                {
                    float m_tc_a = m_rough * m_rough;
                    m_rough = sqrt(sqrt((m_tc_a * m_tc_a) + (2.0 * m_tc_var)));
                }
                if (m_tc.y != 0.0)
                {
                    float3 m_tc_n0 = fast::normalize(float3(-in.m_tm_tc_g.x, 1.0, -in.m_tm_tc_g.y));
                    float3 m_tc_n1 = fast::normalize(float3((-in.m_tm_tc_g.x) * (1.0 + m_tc.y), 1.0, (-in.m_tm_tc_g.y) * (1.0 + m_tc.y)));
                    m_sn = fast::normalize((m_sn + m_tc_n1) - m_tc_n0);
                    m_tm_macro_n = fast::normalize((m_tm_macro_n + m_tc_n1) - m_tc_n0);
                }
            }
            if ((*spvDescriptorSet3.material).m_tm_face_weathering > 0.0)
            {
                float m_fw_rock = (m_w[0] + (0.5 * m_w[1])) / m_total;
                float m_fw_face = (m_fw_rock * (1.0 - smoothstep(0.550000011920928955078125, 0.85000002384185791015625, m_tm_macro_n.y))) * (*spvDescriptorSet3.material).m_tm_face_weathering;
                if (m_fw_face > 0.0)
                {
                    float m_fw_lat = radians(fast::clamp((*spvDescriptorSet3.material).m_tm_latitude, -89.0, 89.0));
                    float m_fw_el = 1.57079637050628662109375 - abs(m_fw_lat);
                    float m_fw_az = radians(((*spvDescriptorSet3.material).m_tm_latitude >= 0.0) ? 200.0 : 340.0);
                    float3 m_fw_s = float3(cos(m_fw_el) * sin(m_fw_az), sin(m_fw_el), (-cos(m_fw_el)) * cos(m_fw_az));
                    float m_fw_ins = fast::clamp(dot(m_tm_macro_n, m_fw_s), 0.0, 1.0);
                    float m_shade = 1.0 - smoothstep(0.100000001490116119384765625, 0.699999988079071044921875, m_fw_ins);
                    float m_fw_k = 1.0 - smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_tm_fp0);
                    float3 _26563;
                    if (in.m_tm_cl_p.w > 0.0)
                    {
                        _26563 = in.m_tm_cl_p.xyz;
                    }
                    else
                    {
                        _26563 = m_wp;
                    }
                    float3 m_fw_p = _26563;
                    float3 param_193 = m_fw_p;
                    float3 param_194 = m_wn;
                    float param_195 = m_tm_fp0;
                    float m_seep = ((m_tm_cl_seep(param_193, param_194, param_195) * (1.0 - smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_tm_macro_n.y))) * m_fw_rock) * (*spvDescriptorSet3.material).m_tm_face_weathering;
                    m_seep = mix(0.5 * m_seep, m_seep, m_fw_k);
                    m_albedo = mix(m_albedo, m_albedo * float3(0.62000000476837158203125, 0.61000001430511474609375, 0.589999973773956298828125), float3(m_seep * (0.449999988079071044921875 + (0.300000011920928955078125 * m_shade))));
                    float3 param_196 = m_wp;
                    float m_vv = fast::clamp(((*spvDescriptorSet3.material).m_tm_varnish * m_wc_varnish(param_196, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map)) * m_fw_face, 0.0, 1.0);
                    if (m_vv > 0.0)
                    {
                        float3 param_197 = m_wp;
                        float3 param_198 = m_fw_p;
                        float3 param_199 = m_wn;
                        float param_200 = m_tm_fp0;
                        float param_201 = m_fw_k;
                        float param_202 = m_shade;
                        float param_203 = 1.0 - smoothstep(0.449999988079071044921875, 0.699999988079071044921875, m_tm_macro_n.y);
                        float param_204 = m_vv;
                        float param_205 = m_wc_cliff_above_foot(param_197, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_cliff_foot_map);
                        float4 m_vf = m_wc_cliff_varnish(param_198, param_199, param_200, param_201, param_202, param_203, param_204, param_205);
                        m_albedo *= m_vf.xyz;
                        m_rough = mix(m_rough, m_rough * 0.85000002384185791015625, m_vf.w);
                    }
                    float3 param_206 = m_wp;
                    float3 param_207 = m_tm_pn;
                    float param_208 = 1.0;
                    bool param_209 = true;
                    m_TmProj m_fw_pr = m_tm_projection(param_206, param_207, param_208, param_209);
                    float m_fw_shift = 0.20000000298023223876953125 * m_shade;
                    float3 param_210 = (m_wp * 0.20999999344348907470703125) + float3(77.0);
                    float m_fw_yb = (0.300000011920928955078125 * (1.0 - m_shade)) * smoothstep(0.449999988079071044921875, 0.64999997615814208984375, m_tm_vn(param_210));
                    float2 param_211 = m_fw_pr.m_uv0;
                    float param_212 = dot(m_wp, m_fw_pr.m_d0);
                    float param_213 = m_fw_shift;
                    float param_214 = m_fw_yb;
                    float param_215 = m_tm_fp0;
                    float4 m_ros = m_tm_rosettes(param_211, param_212, param_213, param_214, param_215) * m_fw_pr.m_w0;
                    if (m_fw_pr.m_w1 > 0.0)
                    {
                        float2 param_216 = m_fw_pr.m_uv1 + float2(7.309999942779541015625);
                        float param_217 = dot(m_wp, m_fw_pr.m_d1);
                        float param_218 = m_fw_shift;
                        float param_219 = m_fw_yb;
                        float param_220 = m_tm_fp0;
                        m_ros += (m_tm_rosettes(param_216, param_217, param_218, param_219, param_220) * m_fw_pr.m_w1);
                    }
                    if (m_fw_pr.m_w2 > 0.0)
                    {
                        float2 param_221 = m_fw_pr.m_uv2 + float2(3.1700000762939453125);
                        float param_222 = dot(m_wp, m_fw_pr.m_d2);
                        float param_223 = m_fw_shift;
                        float param_224 = m_fw_yb;
                        float param_225 = m_tm_fp0;
                        m_ros += (m_tm_rosettes(param_221, param_222, param_223, param_224, param_225) * m_fw_pr.m_w2);
                    }
                    if (m_fw_pr.m_w3 > 0.0)
                    {
                        float2 param_226 = m_fw_pr.m_uv3 + float2(5.530000209808349609375);
                        float param_227 = dot(m_wp, m_fw_pr.m_d3);
                        float param_228 = m_fw_shift;
                        float param_229 = m_fw_yb;
                        float param_230 = m_tm_fp0;
                        m_ros += (m_tm_rosettes(param_226, param_227, param_228, param_229, param_230) * m_fw_pr.m_w3);
                    }
                    float m_lc = (m_ros.x * m_fw_face) * (1.0 - (0.800000011920928955078125 * m_vv));
                    float m_yellow = m_ros.y;
                    float m_fw_l = dot(m_albedo, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375));
                    float3 m_lcol = mix(float3(0.86000001430511474609375, 0.87999999523162841796875, 0.800000011920928955078125) * fast::max(m_fw_l * 1.14999997615814208984375, 0.20000000298023223876953125), float3(0.36000001430511474609375, 0.37000000476837158203125, 0.23999999463558197021484375), float3(m_yellow));
                    float3 param_231 = (m_wp * 9.0) + float3(5.0);
                    m_lcol *= (m_ros.w * (0.89999997615814208984375 + (0.20000000298023223876953125 * mix(0.5, m_tm_vn(param_231), m_fw_k))));
                    float3 param_232 = (m_wp * 28.0) + float3(3.0);
                    float m_fw_ar = (1.0 - smoothstep(0.0, 0.070000000298023223876953125, abs(m_tm_vn(param_232) - 0.5))) * (1.0 - smoothstep(0.006000000052154064178466796875, 0.0199999995529651641845703125, m_tm_fp0));
                    m_lcol *= (1.0 - (m_fw_ar * mix(0.25, 0.699999988079071044921875, m_yellow)));
                    m_lcol *= (1.0 - (m_ros.z * mix(0.2199999988079071044921875, 0.5, m_yellow)));
                    float3 param_233 = (m_wp * 3.2999999523162841796875) + float3(21.0);
                    float m_fw_a = 0.4000000059604644775390625 * (0.699999988079071044921875 + (0.60000002384185791015625 * mix(0.5, m_tm_vn(param_233), m_fw_k)));
                    m_albedo = mix(m_albedo, m_lcol, float3((m_lc * m_fw_a) * (0.75 + (0.3499999940395355224609375 * m_ros.z))));
                    m_rough = mix(m_rough, fast::max(m_rough, 0.89999997615814208984375), m_lc);
                    float m_fw_tread = (smoothstep(0.119999997317790985107421875, 0.3499999940395355224609375, m_tm_macro_n.y - m_tm_cn.y) * m_fw_k) + smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_tm_macro_n.y);
                    float3 param_234 = (m_wp * 0.5) + float3(51.0);
                    float3 param_235 = (m_wp * 2.2999999523162841796875) + float3(61.0);
                    float m_moss = ((((m_shade * m_shade) * fast::clamp(m_fw_tread, 0.0, 1.0)) * smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, mix(0.550000011920928955078125, (0.699999988079071044921875 * m_tm_vn(param_234)) + (0.300000011920928955078125 * m_tm_vn(param_235)), m_fw_k))) * m_fw_rock) * (*spvDescriptorSet3.material).m_tm_face_weathering;
                    float3 param_236 = (m_wp * 6.0) + float3(2.0);
                    m_albedo = mix(m_albedo, float3(0.119999997317790985107421875, 0.14000000059604644775390625, 0.070000000298023223876953125) * (0.800000011920928955078125 + (0.4000000059604644775390625 * mix(0.5, m_tm_vn(param_236), m_fw_k))), float3(m_moss * 0.699999988079071044921875));
                    m_rough = mix(m_rough, 0.949999988079071044921875, m_moss);
                }
            }
            m_tm_till_k = m_tm_till * 0.449999988079071044921875;
        }
        bool _26950;
        if (m_tm_vt)
        {
            bool _26955 = true && (m_tm_stones_apart > 0.0);
            bool _26961;
            if (_26955)
            {
                _26961 = m_w[1] > 0.001000000047497451305389404296875;
            }
            else
            {
                _26961 = _26955;
            }
            _26950 = _26961;
        }
        else
        {
            _26950 = true;
        }
        if (_26950)
        {
            float3 m_rd_v = m_tm_view_v;
            float m_rd_cone = fast::max(length(m_rd_v) * m_tm_pix, m_tm_lod_fp);
            m_rd_v = fast::normalize(m_rd_v);
            float3 m_rd_t1 = cross(m_rd_v, m_wn);
            float3 _26985;
            if (dot(m_rd_t1, m_rd_t1) > 9.9999999392252902907785028219223e-09)
            {
                _26985 = fast::normalize(m_rd_t1);
            }
            else
            {
                _26985 = fast::normalize(cross(m_wn, float3(1.0, 0.0, 0.0) + (float3(0.0, 0.0, 1.0) * step(0.89999997615814208984375, abs(m_wn.x)))));
            }
            m_rd_t1 = _26985;
            float3 m_rd_t2 = cross(m_wn, m_rd_t1);
            float3 m_rd_dx = m_rd_t1 * m_rd_cone;
            float3 m_rd_dy = (m_rd_t2 * m_rd_cone) / float3(fast::max(abs(dot(m_rd_v, m_wn)), 0.0500000007450580596923828125));
            m_TmRdNear m_rd_big = m_tm_rd_near_none();
            m_TmRdNear m_rd_chip = m_tm_rd_near_none();
            float _27026;
            if (m_tm_vt)
            {
                _27026 = 0.0;
            }
            else
            {
                _27026 = fast::clamp(m_w[0], 0.0, 1.0) * (1.0 - smoothstep(0.550000011920928955078125, 0.7200000286102294921875, m_wn.y));
            }
            float m_rd_face = _27026;
            float m_rd_scree = (fast::clamp(m_w[1], 0.0, 1.0) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.25, m_tm_sand_all))) * (m_tm_vt ? m_tm_stones_apart : 1.0);
            float _27056;
            if ((*spvDescriptorSet3.material).m_tm_scree_blocks_distance > 0.0)
            {
                _27056 = smoothstep(0.800000011920928955078125 * (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, m_tm_cam_d);
            }
            else
            {
                _27056 = 1.0;
            }
            float m_rd_blocks = _27056;
            if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
            {
                float param_237 = m_tm_pix;
                m_rd_scree *= (1.0 - m_tm_vt_stones_apart(param_237, (*spvDescriptorSet3.material)));
            }
            float3 m_rd_p = m_wp;
            float m_rd_fp = fast::max(length(m_rd_dx), length(m_rd_dy));
            bool _27092 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
            bool _27098;
            if (!_27092)
            {
                _27098 = m_tm_vt && false;
            }
            else
            {
                _27098 = _27092;
            }
            float _27099;
            if (_27098)
            {
                _27099 = 0.0;
            }
            else
            {
                _27099 = (((0.300000011920928955078125 * (*spvDescriptorSet3.material).m_tm_rock_detail_scale) * m_rd_scree) * m_rd_blocks) * (1.0 - smoothstep(0.02999999932944774627685546875, 0.07999999821186065673828125, m_rd_fp / (*spvDescriptorSet3.material).m_tm_rock_detail_scale));
            }
            float m_rd_h = _27099;
            if (m_rd_h > 0.00200000009499490261077880859375)
            {
                float param_238 = m_rd_fp / (*spvDescriptorSet3.material).m_tm_rock_detail_scale;
                float param_239 = 0.180000007152557373046875;
                float3 param_240 = m_wp;
                float3 param_241 = m_wn;
                float3 param_242 = m_rd_v;
                float param_243 = m_rd_h;
                float param_244 = 0.5;
                float param_245 = m_tm_rd_clamp(param_238, param_239);
                float param_246 = m_rd_fp;
                float3 param_247 = relief_sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                float param_248 = m_rd_cone;
                m_TmRdNear param_249 = m_rd_big;
                m_TmRdNear param_250 = m_rd_chip;
                float param_251;
                float param_252;
                float3 _27153 = m_tm_rd_pom(param_240, param_241, param_242, param_243, param_244, param_245, param_246, param_247, param_248, param_249, param_250, param_251, param_252, (*spvDescriptorSet3.material));
                m_rd_big = param_249;
                m_rd_chip = param_250;
                float m_rd_depth = param_251;
                float m_rd_sun = param_252;
                m_rd_p = _27153;
                sun_shadow *= m_rd_sun;
            }
            float3 param_253 = m_rd_p;
            float3 param_254 = m_wn;
            float3 param_255 = m_sn;
            float param_256 = m_rd_face;
            float param_257 = m_rd_scree;
            float param_258 = m_rd_blocks;
            float3 param_259 = m_rd_dx;
            float3 param_260 = m_rd_dy;
            m_TmRdNear param_261 = m_rd_big;
            m_TmRdNear param_262 = m_rd_chip;
            float param_263;
            float3 _27183 = m_tm_rock_detail(param_253, param_254, param_255, param_256, param_257, param_258, param_259, param_260, param_261, param_262, param_263, (*spvDescriptorSet3.material));
            m_rd_big = param_261;
            m_rd_chip = param_262;
            float m_rd_shade = param_263;
            m_sn = _27183;
            m_albedo *= m_rd_shade;
            if (m_rd_scree > 0.001000000047497451305389404296875)
            {
                float3 param_264 = m_rd_p;
                float param_265 = fast::max(length(m_rd_dx), length(m_rd_dy)) / (*spvDescriptorSet3.material).m_tm_rock_detail_scale;
                m_TmRdNear param_266 = m_rd_big;
                m_TmRdNear param_267 = m_rd_chip;
                float3 _27209 = m_tm_rd_stone_color(param_264, param_265, param_266, param_267, (*spvDescriptorSet3.material));
                m_rd_big = param_266;
                m_rd_chip = param_267;
                m_albedo *= mix(float3(1.0), _27209, float3(m_rd_scree * m_rd_blocks));
            }
        }
        else
        {
            if (m_tm_vt && (m_tm_stones_apart > 0.0))
            {
                float _27230;
                if ((*spvDescriptorSet3.material).m_tm_scree_blocks_distance > 0.0)
                {
                    _27230 = smoothstep(0.800000011920928955078125 * (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, m_tm_cam_d);
                }
                else
                {
                    _27230 = 1.0;
                }
                float m_rd_blocks_1 = _27230;
                m_albedo *= (1.0 + ((((0.25 * m_tm_stones_apart) * fast::clamp(m_w[1], 0.0, 1.0)) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.25, m_tm_sand_all))) * m_rd_blocks_1));
            }
        }
        bool _27275;
        if (true)
        {
            bool _27261 = in.m_tm_cl_p.w > 0.0;
            bool _27268;
            if (!_27261)
            {
                _27268 = in.m_tm_cl_n.w > 0.0;
            }
            else
            {
                _27268 = _27261;
            }
            bool _27274;
            if (!_27268)
            {
                _27274 = in.m_tm_cl_kj > 0.0;
            }
            else
            {
                _27274 = _27268;
            }
            _27275 = _27274;
        }
        else
        {
            _27275 = true;
        }
        if (_27275)
        {
            float m_cl_fp_1 = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
            float m_cl_eta_1 = 1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_cl_fp_1);
            float3 m_cl_kk_1 = (float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj) * m_cl_eta_1) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_cl_fp_1));
            float3 _27307;
            if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
            {
                _27307 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_sun].xyz;
            }
            else
            {
                _27307 = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
            }
            float3 m_cl_l = _27307;
            float m_cl_k = (m_cl_kk_1.x + m_cl_kk_1.y) + m_cl_kk_1.z;
            bool _27331 = dot(m_cl_l, m_cl_l) > 0.5;
            bool _27349;
            if (_27331)
            {
                bool _27337 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
                bool _27348;
                if (!_27337)
                {
                    _27348 = dot(m_tm_vt ? m_sn : m_tm_cl_lit_n, m_cl_l) > 0.0;
                }
                else
                {
                    _27348 = _27337;
                }
                _27349 = _27348;
            }
            else
            {
                _27349 = _27331;
            }
            bool _27356;
            if (_27349)
            {
                _27356 = m_cl_k > (0.5 * m_cl_fp_1);
            }
            else
            {
                _27356 = _27349;
            }
            if (_27356)
            {
                float3 m_cl_ll = fast::normalize(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)) * m_cl_l);
                float m_cl_j = fract(52.98291778564453125 * fract(dot(gl_FragCoord.xy, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
                float3 m_cl_b = fast::normalize(in.m_tm_cl_n.xyz);
                bool _27396;
                if (!false)
                {
                    bool _27394;
                    if (m_tm_vt)
                    {
                        _27394 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_sun])[3u] > 0.5;
                    }
                    else
                    {
                        _27394 = m_tm_vt;
                    }
                    _27396 = _27394 && true;
                }
                else
                {
                    _27396 = false;
                }
                float m_cl_v;
                if (_27396)
                {
                    float3 param_268 = m_cl_b;
                    float3 param_269 = m_cl_ll;
                    float param_270 = m_tm_cl_hz;
                    m_cl_v = m_tm_cl_horizon_lit(param_268, param_269, param_270);
                }
                else
                {
                    float3 param_271 = in.m_tm_cl_p.xyz;
                    float3 param_272 = m_cl_b;
                    float3 param_273 = m_cl_kk_1;
                    float3 param_274 = m_cl_ll;
                    float param_275 = m_cl_fp_1;
                    float param_276 = (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u) ? 0.5 : m_cl_j;
                    bool param_277 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
                    m_cl_v = m_tm_cl_shadow(param_271, param_272, param_273, param_274, param_275, param_276, param_277, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                }
                if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
                {
                    m_tm_cl_hz = m_cl_v;
                }
                else
                {
                    sun_shadow *= mix(1.0, m_cl_v, smoothstep(0.5 * m_cl_fp_1, m_cl_fp_1, m_cl_k));
                }
            }
        }
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            float3 m_bk_ax = inv_view_matrix[2].xyz;
            float3 m_bk_n = fast::normalize(m_sn);
            m_bk_n = fast::normalize(m_bk_n - (m_bk_ax * fast::min(dot(m_bk_n, m_bk_ax), 0.0)));
            float2 _27475;
            if (m_bk_ax.y > 0.5)
            {
                _27475 = m_bk_n.xz;
            }
            else
            {
                float2 _27485;
                if (abs(m_bk_ax.x) > 0.5)
                {
                    _27485 = m_bk_n.zy;
                }
                else
                {
                    _27485 = m_bk_n.xy;
                }
                _27475 = _27485;
            }
            float2 m_bk_nn = _27475;
            bake_output0 = float4(sqrt(fast::clamp(m_albedo, float3(0.0), float3(1.0))), 1.0);
            bake_output1 = float4((m_bk_nn * 0.5) + float2(0.5), fast::clamp(m_rough, 0.0, 1.0), fast::clamp(m_porosity, 0.0, 1.0));
            bake_output2 = float4(m_tm_rock_b, fast::max(m_tm_stone_b - m_tm_rock_b, 0.0), m_tm_sand_b, fast::clamp(m_tm_bare_g, 0.0, 1.0));
            float _27526;
            if (inv_view_matrix[2].y > 0.5)
            {
                _27526 = 1.0 - abs((2.0 * fract((m_wp.y * (*spvDescriptorSet1.scene_data_block).data.projection_matrix[0].x) * 0.25)) - 1.0);
            }
            else
            {
                _27526 = fast::clamp((dot(inv_view_matrix[3].xyz - m_wp, inv_view_matrix[2].xyz) * (*spvDescriptorSet1.scene_data_block).data.projection_matrix[0].x) * 0.5, 0.0, 1.0);
            }
            float m_bk_d = _27526;
            bake_output3 = float4(fast::clamp(m_tm_gully, 0.0, 1.0), fast::clamp(m_tm_till_k, 0.0, 1.0), m_bk_d, m_tm_cl_hz);
            bake_output4 = m_tm_disp_m;
        }
        if (!(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u))
        {
            float m_tm_gc_spec = 1.0;
            float m_tm_gc_any = 0.0;
            if ((*spvDescriptorSet3.material).m_tm_gc_on != 0u)
            {
                float3 m_gc_v = m_wp - inv_view_matrix[3].xyz;
                float m_gc_d = length(m_gc_v);
                float3 m_gc_hid = smoothstep((*spvDescriptorSet3.material).m_tm_gc_reach - ((*spvDescriptorSet3.material).m_tm_gc_band * 0.25), (*spvDescriptorSet3.material).m_tm_gc_reach + ((*spvDescriptorSet3.material).m_tm_gc_band * 0.75), float3(m_gc_d));
                if (fast::max(m_gc_hid.x, fast::max(m_gc_hid.y, m_gc_hid.z)) > 0.0)
                {
                    float2 param_278 = m_wp.xz;
                    float3 param_279;
                    float3 _27623 = m_tm_gc_cover(param_278, param_279, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_tm_gc_far, spvDescriptorSet3.m_tm_gc_near);
                    float3 m_gc_type_col = param_279;
                    float3 m_gc_cov = _27623 * m_gc_hid;
                    if (fast::max(m_gc_cov.x, fast::max(m_gc_cov.y, m_gc_cov.z)) > 0.0)
                    {
                        float2 param_280 = m_wp.xz * 0.89999997615814208984375;
                        float2 param_281 = (m_wp.xz * 3.099999904632568359375) + float2(7.0);
                        float m_gc_patch = (0.699999988079071044921875 + (0.449999988079071044921875 * m_tm_gc_noise(param_280))) + (0.20000000298023223876953125 * (m_tm_gc_noise(param_281) - 0.5));
                        m_gc_cov *= m_gc_patch;
                        float2 param_282 = (m_wp.xz * 0.60000002384185791015625) + float2(3.0);
                        float2 param_283 = (m_wp.xz * 1.7000000476837158203125) + float2(11.0);
                        float m_gc_rag = (m_tm_gc_noise(param_282) - 0.5) + (0.60000002384185791015625 * (m_tm_gc_noise(param_283) - 0.5));
                        m_gc_cov *= smoothstep(float3(0.0), float3(1.0), (m_gc_cov * 8.0) + float3(1.5 * m_gc_rag));
                        float2 param_284 = (m_wp.xz * 5.30000019073486328125) + float2(1.0);
                        float m_gc_clump = 0.85000002384185791015625 + (0.300000011920928955078125 * m_tm_gc_noise(param_284));
                        if (fast::max(m_gc_cov.x, fast::max(m_gc_cov.y, m_gc_cov.z)) > 0.00200000009499490261077880859375)
                        {
                            float3 m_gc_view = m_gc_v / float3(fast::max(m_gc_d, 9.9999997473787516355514526367188e-05));
                            float m_gc_cv = fast::max(abs(dot(m_gc_view, m_wn)), 0.0500000007450580596923828125);
                            float m_gc_fp = fast::max(((m_gc_d * 2.0) / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y)) / sqrt(fast::max(m_gc_cv, 0.100000001490116119384765625)), m_tm_lod_fp);
                            float m_gc_tv = sqrt(1.0 - (m_gc_cv * m_gc_cv)) / m_gc_cv;
                            float3 m_gc_l = relief_sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                            float m_gc_ts = 0.0;
                            float m_gc_back = 0.0;
                            if (dot(m_gc_l, m_gc_l) > 0.5)
                            {
                                float m_cs = fast::max(dot(m_gc_l, m_wn), 0.0500000007450580596923828125);
                                m_gc_ts = sqrt(fast::max(1.0 - (m_cs * m_cs), 0.0)) / m_cs;
                                float3 m_lf = m_gc_l - (m_wn * dot(m_gc_l, m_wn));
                                float3 m_vf_1 = m_gc_view - (m_wn * dot(m_gc_view, m_wn));
                                m_gc_back = fast::max(dot(fast::normalize(m_lf + float3(9.9999997473787516355514526367188e-06)), fast::normalize(m_vf_1 + float3(9.9999997473787516355514526367188e-06))), 0.0) * fast::min(m_gc_ts / 2.0, 1.0);
                            }
                            float3 m_gc_stone = mix(m_gc_type_col, m_albedo, float3(0.5));
                            float3 m_gc_n = float3(0.0);
                            float m_gc_any = 0.0;
                            float m_gc_shade = 1.0;
                            float _27835;
                            float m_tone;
                            float3 m_gn;
                            float param_288;
                            float3 param_289;
                            for (int m_k = 2; m_k >= 0; m_k--)
                            {
                                float m_cov = m_gc_cov[m_k];
                                if (m_cov <= 0.00200000009499490261077880859375)
                                {
                                    continue;
                                }
                                float m_s = (*spvDescriptorSet3.material).m_tm_gc_size[m_k];
                                float m_res = smoothstep(0.3499999940395355224609375, 1.2000000476837158203125, m_gc_fp / m_s);
                                if (m_res < 1.0)
                                {
                                    float2 param_285 = m_wp.xz;
                                    float param_286 = m_s;
                                    float param_287 = m_cov;
                                    float _27849 = m_tm_gc_grain(param_285, param_286, param_287, param_288, param_289);
                                    m_tone = param_288;
                                    m_gn = param_289;
                                    _27835 = _27849;
                                }
                                else
                                {
                                    _27835 = 0.0;
                                }
                                float m_hit = _27835;
                                float m_seen = 1.0 - exp(((-0.800000011920928955078125) * m_cov) * (1.0 + (0.75 * m_gc_tv)));
                                float m_shaded = 1.0 - exp(((-m_cov) * 0.20000000298023223876953125) * m_gc_ts);
                                float m_f = mix(m_hit, m_seen, m_res);
                                float m_t = mix(m_tone, (0.949999988079071044921875 - (0.1500000059604644775390625 * fast::min(m_gc_ts / 3.0, 1.0))) * (1.0 - (0.300000011920928955078125 * m_gc_back)), m_res);
                                m_albedo = mix(m_albedo, (m_gc_stone * m_t) * mix(1.0, m_gc_clump, m_res), float3(m_f * mix(1.0, m_gc_clump, m_res)));
                                m_gc_shade *= (1.0 - ((m_res * (1.0 - m_seen)) * m_shaded));
                                m_gc_n = mix(m_gc_n, m_gn - float3(0.0, 1.0, 0.0), float3(m_hit * (1.0 - m_res)));
                                m_gc_any = fast::max(m_gc_any, m_f);
                            }
                            m_sn = fast::normalize(m_sn + m_gc_n);
                            sun_shadow *= m_gc_shade;
                            m_tm_gc_spec = 1.0 - m_gc_any;
                            m_tm_gc_any = m_gc_any;
                        }
                    }
                }
            }
            float3 m_tm_bare = m_albedo;
            float m_tm_far_t = 0.0;
            float m_tm_far_cover = 0.0;
            float3 m_tm_soil_1 = m_albedo;
            float m_tm_exposed = 0.0;
            float3 m_tm_stand_bare = m_albedo;
            float3 m_tm_turf_less = m_albedo;
            float3 param_290 = m_wp;
            float3 param_291 = m_albedo;
            float3 _27952 = m_grass_ground(param_290, param_291, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_crop_ground_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_crop_ground_plots, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_forest_floor_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet3.m_forest_scan_leaves, spvDescriptorSet3.m_forest_scan_needles, spvDescriptorSet3.m_forest_scan_moss, spvDescriptorSet3.m_grass_graze_map, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map, spvDescriptorSet3.m_grass_ground_litter, spvDescriptorSet3.m_grass_mow_map, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_grass_mow_state, spvDescriptorSet3.m_terrain_climate_map);
            m_albedo = mix(_27952, m_albedo, float3(m_tm_bare_g));
            if (m_tm_till_k > 0.0)
            {
                float3 _27963;
                if (m_tm_vt)
                {
                    _27963 = m_tm_turf_less;
                }
                else
                {
                    _27963 = m_alb[1];
                }
                m_albedo = mix(m_albedo, _27963, float3(m_tm_till_k));
            }
            float3 param_292 = m_wp;
            float3 param_293 = m_albedo;
            float3 param_294 = inv_view_matrix[3].xyz;
            m_albedo = mix(m_vegetation_far(param_292, param_293, param_294, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_vegetation_far_map), m_albedo, float3(m_tm_bare_g));
            float _27994;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_near_radius])[0u] > 0.0)
            {
                _27994 = fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_near_radius])[0u] - (*spvDescriptorSet3.material).m_tm_far_fade, 0.0);
            }
            else
            {
                _27994 = (*spvDescriptorSet3.material).m_tm_far_start;
            }
            float m_tm_fs = _27994;
            uint param_295 = 7u;
            bool _28012 = !sc_region_off(param_295);
            bool _28021;
            if (_28012)
            {
                _28021 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect])[2u] > 0.0;
            }
            else
            {
                _28021 = _28012;
            }
            if (_28021)
            {
                float m_far_t = smoothstep(m_tm_fs, m_tm_fs + (*spvDescriptorSet3.material).m_tm_far_fade, length(m_wp - inv_view_matrix[3].xyz));
                float2 m_cuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect].zw;
                bool _28053 = m_far_t > 0.0;
                bool _28059;
                if (_28053)
                {
                    _28059 = all(m_cuv >= float2(0.0));
                }
                else
                {
                    _28059 = _28053;
                }
                bool _28065;
                if (_28059)
                {
                    _28065 = all(m_cuv <= float2(1.0));
                }
                else
                {
                    _28065 = _28059;
                }
                if (_28065)
                {
                    float4 m_cover = spvDescriptorSet3.m_terrain_cover_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_cuv, level(0.0));
                    float3 m_cs_1 = m_cover.xyz;
                    float3 m_cover_lin = mix(m_cs_1 / float3(12.9200000762939453125), powr((m_cs_1 + float3(0.054999999701976776123046875)) / float3(1.05499994754791259765625), float3(2.400000095367431640625)), step(float3(0.040449999272823333740234375), m_cs_1));
                    float2 m_tm_to = m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_view].xz;
                    float m_tm_to_len = length(m_tm_to);
                    if ((((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_sun])[2u] > 0.0) && (m_tm_to_len > 0.001000000047497451305389404296875))
                    {
                        float m_c1 = dot(m_tm_to / float2(m_tm_to_len), (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_sun].xy);
                        m_cover_lin *= fast::max(float3(1.0) + ((((*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_far_lobe1].xyz * m_c1) + ((*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_far_lobe2].xyz * (((2.0 * m_c1) * m_c1) - 1.0))) * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_sun])[2u]), float3(0.100000001490116119384765625));
                    }
                    m_cover_lin *= (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_grass_ground_far_scale].xyz;
                    float3 param_296 = (m_wp * 0.082999996840953826904296875) + float3(5.0);
                    float m_tm_cv1 = m_tm_vn(param_296);
                    float3 param_297 = (m_wp * 0.5) + float3(9.0);
                    float m_tm_cv2 = m_tm_vn(param_297);
                    float _28182;
                    if (false)
                    {
                        _28182 = 0.5;
                    }
                    else
                    {
                        float3 param_298 = (m_wp * 2.5) + float3(13.0);
                        _28182 = mix(m_tm_vn(param_298), 0.5, smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, m_tm_hb_fp));
                    }
                    float m_tm_cv3 = _28182;
                    m_cover_lin *= (((0.800000011920928955078125 + (0.4000000059604644775390625 * m_tm_cv1)) * (0.86000001430511474609375 + (0.2800000011920928955078125 * m_tm_cv2))) * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_tm_cv3)));
                    m_cover_lin *= mix(float3(1.059999942779541015625, 1.0, 0.86000001430511474609375), float3(0.949999988079071044921875, 1.0, 1.08000004291534423828125), float3(m_tm_cv1));
                    float m_tm_ca = m_cover.w * smoothstep(0.20000000298023223876953125, 0.5, (0.4000000059604644775390625 * m_tm_cv1) + (0.60000002384185791015625 * m_tm_cv2));
                    m_albedo = mix(m_albedo, mix(m_tm_bare, m_cover_lin, float3(mix(m_cover.w, m_tm_ca, 0.60000002384185791015625))), float3(m_far_t));
                    m_tm_far_t = m_far_t;
                    m_tm_far_cover = m_cover.w;
                }
            }
            float3 param_299 = m_wp;
            m_tm_exposed = m_ground_deform_exposed(param_299, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            if (m_tm_exposed > 0.0)
            {
                float _28249;
                if (false)
                {
                    _28249 = 0.5;
                }
                else
                {
                    float3 param_300 = (m_wp * 6.0) + float3(11.0);
                    _28249 = m_tm_vn(param_300);
                }
                m_tm_exposed = fast::clamp(m_tm_exposed * (0.75 + (0.5 * _28249)), 0.0, 1.0);
                m_albedo = mix(m_albedo, m_tm_soil_1, float3(m_tm_exposed));
            }
            if (m_tm_gully > 0.0)
            {
                m_albedo = mix(m_albedo, m_tm_stand_bare * 0.7799999713897705078125, float3(m_tm_gully));
                m_rough = mix(m_rough, m_rough * 0.85000002384185791015625, m_tm_gully);
            }
            uint param_301 = 5u;
            bool _28286 = !sc_region_off(param_301);
            bool _28294;
            if (_28286)
            {
                _28294 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u] > 0.0;
            }
            else
            {
                _28294 = _28286;
            }
            if (_28294)
            {
                float2 m_suv_1 = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].zw;
                bool _28314 = all(m_suv_1 > float2(0.0));
                bool _28320;
                if (_28314)
                {
                    _28320 = all(m_suv_1 < float2(1.0));
                }
                else
                {
                    _28320 = _28314;
                }
                if (_28320)
                {
                    float4 m_st = spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_suv_1, level(0.0));
                    float2 m_sedge = fast::min(m_suv_1, float2(1.0) - m_suv_1);
                    float m_sfade = smoothstep(0.0, 0.0599999986588954925537109375, fast::min(m_sedge.x, m_sedge.y));
                    float m_sground = (((1.0 - m_w[0]) * (1.0 - m_w[4])) * smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_tm_macro_n.y)) * m_sfade;
                    bool _28371;
                    if (false)
                    {
                        bool _28363 = (m_st.x > 0.0) && (m_sground > 0.0);
                        bool _28370;
                        if (!_28363)
                        {
                            _28370 = m_st.y > 0.0;
                        }
                        else
                        {
                            _28370 = _28363;
                        }
                        _28371 = _28370;
                    }
                    else
                    {
                        _28371 = false;
                    }
                    if (_28371)
                    {
                        needs_full_hit_unused = true;
                    }
                    bool _28379;
                    if (false)
                    {
                        _28379 = m_st.x > 0.0;
                    }
                    else
                    {
                        _28379 = false;
                    }
                    if (_28379 && (m_sground > 0.0))
                    {
                        float m_tr = smoothstep(0.12999999523162841796875, 0.62999999523162841796875, m_st.x) * m_sground;
                        float m_tdamp = 0.1599999964237213134765625 * smoothstep(0.5, 0.89999997615814208984375, m_st.x);
                        m_albedo = mix(m_albedo, mix(m_tm_stand_bare, float3(0.085000000894069671630859375, 0.061999998986721038818359375, 0.0419999994337558746337890625), float3(0.64999997615814208984375)) * mix(1.0, 0.62000000476837158203125, m_tdamp), float3(m_tr));
                        m_rough = mix(m_rough, m_rough * mix(0.89999997615814208984375, 0.699999988079071044921875, m_tdamp), m_tr);
                        m_sn = fast::normalize(mix(m_sn, m_tm_macro_n, float3(0.550000011920928955078125 * m_tr)));
                    }
                    bool _28426;
                    if (true)
                    {
                        _28426 = m_st.x > 0.0;
                    }
                    else
                    {
                        _28426 = true;
                    }
                    if (_28426 && (m_sground > 0.0))
                    {
                        float3 param_302 = (m_wp * float3(2.2000000476837158203125, 0.0, 2.2000000476837158203125)) + float3(31.0);
                        float m_tn = m_tm_vn(param_302);
                        float3 param_303 = (m_wp * 9.0) + float3(5.0);
                        float m_tr_1 = smoothstep(0.2800000011920928955078125, 0.4799999892711639404296875, (m_st.x + ((m_tn - 0.5) * 0.4000000059604644775390625)) + ((m_tm_vn(param_303) - 0.5) * 0.1500000059604644775390625)) * m_sground;
                        float3 param_304 = (m_wp * 2.2999999523162841796875) + float3(9.1000003814697265625);
                        float3 m_tpack = mix(m_tm_stand_bare, float3(0.085000000894069671630859375, 0.061999998986721038818359375, 0.0419999994337558746337890625), float3(0.64999997615814208984375)) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_tm_vn(param_304)));
                        float3 param_305 = (m_wp * 0.699999988079071044921875) + float3(4.400000095367431640625);
                        float3 param_306 = m_wp * 3.099999904632568359375;
                        float m_tdamp_1 = smoothstep(0.550000011920928955078125, 0.75, (m_tm_vn(param_305) * 0.699999988079071044921875) + (m_tm_vn(param_306) * 0.300000011920928955078125)) * smoothstep(0.5, 0.89999997615814208984375, m_st.x);
                        m_tpack *= mix(1.0, 0.62000000476837158203125, m_tdamp_1);
                        m_albedo = mix(m_albedo, m_tpack, float3(m_tr_1));
                        m_rough = mix(m_rough, m_rough * mix(0.89999997615814208984375, 0.699999988079071044921875, m_tdamp_1), m_tr_1);
                        m_sn = fast::normalize(mix(m_sn, m_tm_macro_n, float3(0.550000011920928955078125 * m_tr_1)));
                        float2 m_sdu = float2(1.0 / float(int2(spvDescriptorSet3.m_terrain_stand_map.get_width(), spvDescriptorSet3.m_terrain_stand_map.get_height()).x), 0.0);
                        float m_stx = spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_suv_1 + m_sdu), level(0.0)).x - spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_suv_1 - m_sdu), level(0.0)).x;
                        float m_stz = spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_suv_1 + m_sdu.yx), level(0.0)).x - spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_suv_1 - m_sdu.yx), level(0.0)).x;
                        float2 m_sgrad = float2(m_stx, m_stz) / float2((2.0 * m_sdu.x) * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u]);
                        float m_tdepth = 0.07999999821186065673828125 * m_sground;
                        float2 m_tbank = (m_sgrad * m_tdepth) * (0.60000002384185791015625 + (0.800000011920928955078125 * m_tn));
                        float m_tedge = smoothstep(0.100000001490116119384765625, 0.449999988079071044921875, m_tr_1) * (1.0 - smoothstep(0.550000011920928955078125, 0.89999997615814208984375, m_tr_1));
                        float3 param_307 = (m_wp * 14.0) + float3(2.0);
                        m_albedo *= mix(1.0, 0.7200000286102294921875 + (0.20000000298023223876953125 * m_tm_vn(param_307)), m_tedge);
                        float3 m_hq = m_wp * 5.5;
                        float3 param_308 = m_hq + float3(17.0);
                        float m_h0 = m_tm_vn(param_308);
                        float3 param_309 = (m_hq + float3(0.10999999940395355224609375, 0.0, 0.0)) + float3(17.0);
                        float m_hx = m_tm_vn(param_309);
                        float3 param_310 = (m_hq + float3(0.0, 0.0, 0.10999999940395355224609375)) + float3(17.0);
                        float m_hz = m_tm_vn(param_310);
                        float2 m_hgrad = (float2(m_hx - m_h0, m_hz - m_h0) / float2(0.0199999995529651641845703125)) * 0.01200000010430812835693359375;
                        m_sn = fast::normalize((m_sn + float3(m_tbank.x, 0.0, m_tbank.y)) - (float3(m_hgrad.x, 0.0, m_hgrad.y) * smoothstep(0.4000000059604644775390625, 0.89999997615814208984375, m_tr_1)));
                        m_albedo *= mix(1.0, 0.85000002384185791015625 + (0.300000011920928955078125 * m_h0), 0.60000002384185791015625 * m_tr_1);
                        float3 param_311 = (m_wp * 38.0) + float3(29.0);
                        float m_tgrit = m_tm_vn(param_311);
                        float m_tgr = (1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_tm_hb_fp)) * m_tr_1;
                        float _28682;
                        if (m_tgrit > 0.7200000286102294921875)
                        {
                            _28682 = 1.35000002384185791015625;
                        }
                        else
                        {
                            _28682 = (m_tgrit < 0.25) ? 0.699999988079071044921875 : 1.0;
                        }
                        m_albedo *= mix(1.0, _28682, 0.699999988079071044921875 * m_tgr);
                    }
                    float _28696;
                    if (false)
                    {
                        _28696 = 0.0;
                    }
                    else
                    {
                        float3 param_312 = m_wp;
                        float param_313 = m_st.w;
                        float2 param_314 = m_suv_1;
                        float param_315 = m_tm_macro_n.y;
                        _28696 = m_tm_turned_cover(param_312, param_313, param_314, param_315);
                    }
                    float m_turned = _28696;
                    float m_tscan = (0.0 * smoothstep(0.0, 0.300000011920928955078125, m_st.w)) * fast::clamp((m_w[2] + m_w[3]) / fast::max((((m_w[0] + m_w[1]) + m_w[2]) + m_w[3]) + m_w[4], 0.001000000047497451305389404296875), 0.0, 1.0);
                    bool _28745;
                    if (false)
                    {
                        _28745 = m_st.y > 0.0;
                    }
                    else
                    {
                        _28745 = false;
                    }
                    bool _28752;
                    if (_28745)
                    {
                        _28752 = fast::max(m_sground, m_turned) > 0.0;
                    }
                    else
                    {
                        _28752 = _28745;
                    }
                    if (_28752)
                    {
                        float _28759;
                        if (m_st.w > 0.0)
                        {
                            _28759 = m_turned;
                        }
                        else
                        {
                            _28759 = (smoothstep(0.180000007152557373046875, 0.63999998569488525390625, 0.5 * (0.60000002384185791015625 + (0.5 * m_st.y))) * smoothstep(0.0, 0.25, m_st.y)) * m_sground;
                        }
                        float m_rt = _28759;
                        float3 m_humus = mix(float3(0.071120001375675201416015625, 0.053410001099109649658203125, 0.03813000023365020751953125), m_tm_stand_bare * 0.75, float3((1.0 - m_st.y) * 0.60000002384185791015625));
                        m_humus = mix(m_humus, m_tm_stand_bare, float3(m_tscan));
                        float m_tlight = mix(0.839999973773956298828125, fast::clamp(dot(m_tm_stand_bare, float3(0.333000004291534423828125)) / 0.06626699864864349365234375, 0.300000011920928955078125, 2.5), m_tscan);
                        float3 param_316 = m_wp;
                        float param_317 = m_st.z;
                        float param_318 = 1.0;
                        m_humus = mix(m_humus, m_tm_burn_tint(param_316, param_317, param_318) * m_tlight, float3(m_st.z * smoothstep(0.0, 0.300000011920928955078125, m_st.w)));
                        m_albedo = mix(m_albedo, m_humus, float3(m_rt * mix(0.550000011920928955078125, 1.0, m_st.y)));
                        m_rough = mix(m_rough, mix(0.9700000286102294921875, 0.800000011920928955078125, 0.5 * m_st.y), m_rt);
                    }
                    bool _28844;
                    if (true)
                    {
                        _28844 = m_st.y > 0.0;
                    }
                    else
                    {
                        _28844 = true;
                    }
                    bool _28851;
                    if (_28844)
                    {
                        _28851 = fast::max(m_sground, m_turned) > 0.0;
                    }
                    else
                    {
                        _28851 = _28844;
                    }
                    if (_28851)
                    {
                        float3 param_319 = (m_wp * 0.60000002384185791015625) + float3(23.0);
                        float3 param_320 = (m_wp * 2.099999904632568359375) + float3(3.0);
                        float m_rp = (m_tm_vn(param_319) * 0.60000002384185791015625) + (m_tm_vn(param_320) * 0.4000000059604644775390625);
                        float m_rt_1 = (smoothstep(0.319999992847442626953125, 0.5, m_rp * (0.60000002384185791015625 + (0.5 * m_st.y))) * smoothstep(0.0, 0.25, m_st.y)) * m_sground;
                        m_rt_1 = (m_st.w > 0.0) ? m_turned : m_rt_1;
                        if (m_rt_1 > 0.0)
                        {
                            float m_e = 0.0199999995529651641845703125;
                            float3 m_cq = m_wp * 7.0;
                            float3 param_321 = m_cq;
                            float3 param_322 = (m_cq * 2.2999999523162841796875) + float3(5.0);
                            float m_c0 = m_tm_vn(param_321) + (0.5 * m_tm_vn(param_322));
                            float3 param_323 = m_cq + float3(m_e * 7.0, 0.0, 0.0);
                            float3 param_324 = ((m_cq + float3(m_e * 7.0, 0.0, 0.0)) * 2.2999999523162841796875) + float3(5.0);
                            float m_cx = m_tm_vn(param_323) + (0.5 * m_tm_vn(param_324));
                            float3 param_325 = m_cq + float3(0.0, 0.0, m_e * 7.0);
                            float3 param_326 = ((m_cq + float3(0.0, 0.0, m_e * 7.0)) * 2.2999999523162841796875) + float3(5.0);
                            float m_cz = m_tm_vn(param_325) + (0.5 * m_tm_vn(param_326));
                            float2 m_cg = (float2(m_cx - m_c0, m_cz - m_c0) / float2(m_e)) * 0.0500000007450580596923828125;
                            float m_fresh = m_st.y;
                            float3 m_humus_1 = mix(float3(0.061999998986721038818359375, 0.0460000000894069671630859375, 0.032999999821186065673828125), float3(0.10999999940395355224609375, 0.085000000894069671630859375, 0.0599999986588954925537109375), float3(smoothstep(0.60000002384185791015625, 1.39999997615814208984375, m_c0)));
                            m_humus_1 = mix(m_humus_1, m_tm_stand_bare * 0.75, float3((1.0 - m_fresh) * 0.60000002384185791015625));
                            float3 param_327 = (m_wp * 1.7000000476837158203125) + float3(61.0);
                            float m_sod = smoothstep(1.0499999523162841796875, 1.25, m_c0) * smoothstep(0.4000000059604644775390625, 0.60000002384185791015625, m_tm_vn(param_327));
                            m_humus_1 = mix(m_humus_1, m_albedo * float3(0.800000011920928955078125, 0.699999988079071044921875, 0.550000011920928955078125), float3((m_sod * 0.699999988079071044921875) * (1.0 - smoothstep(0.5, 0.89999997615814208984375, m_st.w))));
                            m_humus_1 = mix(m_humus_1, m_tm_stand_bare, float3(m_tscan));
                            float m_tlight_1 = mix(mix(0.75, 1.25, smoothstep(0.60000002384185791015625, 1.39999997615814208984375, m_c0)), fast::clamp(dot(m_tm_stand_bare, float3(0.333000004291534423828125)) / 0.06626699864864349365234375, 0.300000011920928955078125, 2.5), m_tscan);
                            float3 param_328 = m_wp;
                            float param_329 = m_st.z;
                            float param_330 = 1.0;
                            m_humus_1 = mix(m_humus_1, m_tm_burn_tint(param_328, param_329, param_330) * m_tlight_1, float3(m_st.z * smoothstep(0.0, 0.300000011920928955078125, m_st.w)));
                            m_albedo = mix(m_albedo, m_humus_1, float3(m_rt_1 * mix(0.550000011920928955078125, 1.0, m_fresh)));
                            m_rough = mix(m_rough, mix(0.9700000286102294921875, 0.800000011920928955078125, m_fresh * smoothstep(1.0, 0.5, m_c0)), m_rt_1);
                            m_sn = fast::normalize(m_sn - (((float3(m_cg.x, 0.0, m_cg.y) * m_rt_1) * mix(0.4000000059604644775390625, 1.0, m_fresh)) * mix(1.0, 0.3499999940395355224609375, m_tscan)));
                        }
                    }
                }
            }
            uint param_331 = 5u;
            bool _29073 = !sc_region_off(param_331);
            bool _29082;
            if (_29073)
            {
                _29082 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect])[2u] > 0.0;
            }
            else
            {
                _29082 = _29073;
            }
            if (_29082)
            {
                float2 m_fuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect].zw;
                bool _29102 = all(m_fuv >= float2(0.0));
                bool _29108;
                if (_29102)
                {
                    _29108 = all(m_fuv <= float2(1.0));
                }
                else
                {
                    _29108 = _29102;
                }
                if (_29108)
                {
                    float3 m_fr = spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv, level(0.0)).xyz;
                    float2 m_fe = fast::min(m_fuv, float2(1.0) - m_fuv);
                    float m_fg = (m_fr.x * smoothstep(0.0, 0.1500000059604644775390625, fast::min(m_fe.x, m_fe.y))) * smoothstep(0.64999997615814208984375, 0.85000002384185791015625, m_wn.y);
                    if (m_fg > 0.0)
                    {
                        float m_fdx = 3.0 / float(int2(spvDescriptorSet3.m_terrain_frost_map.get_width(), spvDescriptorSet3.m_terrain_frost_map.get_height()).x);
                        float2 _29153;
                        if (false)
                        {
                            _29153 = float2(0.0);
                        }
                        else
                        {
                            _29153 = float2(spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv + float2(m_fdx, 0.0)), level(0.0)).z - spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv - float2(m_fdx, 0.0)), level(0.0)).z, spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv + float2(0.0, m_fdx)), level(0.0)).z - spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv - float2(0.0, m_fdx)), level(0.0)).z);
                        }
                        float2 m_fdh = _29153;
                        m_fdh *= (0.300000011920928955078125 / ((2.0 * m_fdx) * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect])[2u]));
                        m_sn = fast::normalize(m_sn - (float3(m_fdh.x, 0.0, m_fdh.y) * smoothstep(0.0, 0.1500000059604644775390625, fast::min(m_fe.x, m_fe.y))));
                        float _29223;
                        if (false)
                        {
                            _29223 = 0.5;
                        }
                        else
                        {
                            float3 param_332 = (m_wp * 2.2999999523162841796875) + float3(61.0);
                            _29223 = m_tm_vn(param_332);
                        }
                        float m_fn = _29223;
                        float _29235;
                        if (false)
                        {
                            _29235 = 0.660000026226043701171875;
                        }
                        else
                        {
                            float3 param_333 = (m_wp * 0.89999997615814208984375) + float3(23.0);
                            _29235 = m_tm_vn(param_333);
                        }
                        float m_fm = _29235;
                        float m_centre = (1.0 - smoothstep(0.0500000007450580596923828125, 0.64999997615814208984375, m_fr.y + (0.20000000298023223876953125 * (m_fn - 0.5)))) * m_fg;
                        float m_border = smoothstep(0.3499999940395355224609375, 0.949999988079071044921875, m_fr.y) * m_fg;
                        float _29264;
                        if (false)
                        {
                            _29264 = 0.5;
                        }
                        else
                        {
                            float3 param_334 = (m_wp * 19.0) + float3(7.0);
                            _29264 = m_tm_vn(param_334);
                        }
                        float m_grain = _29264;
                        float3 m_silt = (float3(0.1500000059604644775390625, 0.12999999523162841796875, 0.104999996721744537353515625) * (0.87999999523162841796875 + (0.23999999463558197021484375 * m_grain))) * mix(0.60000002384185791015625, 1.0, smoothstep(0.60000002384185791015625, 0.85000002384185791015625, m_fm));
                        m_silt *= mix(0.60000002384185791015625, 1.25, smoothstep(0.100000001490116119384765625, 0.75, m_fr.z));
                        m_albedo = mix(m_albedo, m_silt, float3(0.85000002384185791015625 * m_centre));
                        m_rough = mix(m_rough, mix(0.7799999713897705078125, 0.920000016689300537109375, smoothstep(0.60000002384185791015625, 0.85000002384185791015625, m_fm)), m_centre);
                        float3 m_lag = float3(0.1500000059604644775390625, 0.14499999582767486572265625, 0.13500000536441802978515625) * (0.75 + (0.5 * m_grain));
                        m_albedo = mix(m_albedo, m_lag, float3(0.20000000298023223876953125 * m_border));
                        m_rough = mix(m_rough, fast::max(m_rough, 0.89999997615814208984375), m_border);
                    }
                }
            }
            uint param_335 = 5u;
            bool _29325 = !sc_region_off(param_335);
            bool _29333;
            if (_29325)
            {
                _29333 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect])[2u] > 0.0;
            }
            else
            {
                _29333 = _29325;
            }
            if (_29333)
            {
                float2 m_kuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect].zw;
                bool _29353 = all(m_kuv >= float2(0.0));
                bool _29359;
                if (_29353)
                {
                    _29359 = all(m_kuv <= float2(1.0));
                }
                else
                {
                    _29359 = _29353;
                }
                if (_29359)
                {
                    float2 m_k_1 = spvDescriptorSet3.m_rock_contact_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_kuv, level(0.0)).xy;
                    if (fast::max(m_k_1.x, m_k_1.y) > 0.0)
                    {
                        float _29379;
                        if (false)
                        {
                            _29379 = 0.5;
                        }
                        else
                        {
                            float3 param_336 = (m_wp * 3.099999904632568359375) + float3(17.0);
                            _29379 = m_tm_vn(param_336);
                        }
                        float m_kn = _29379;
                        float m_soft = smoothstep(0.5, 0.85000002384185791015625, m_wn.y);
                        float m_damp = smoothstep(0.0, 0.800000011920928955078125, m_k_1.x * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_kn))) * m_soft;
                        float _29407;
                        if (false)
                        {
                            _29407 = 0.5;
                        }
                        else
                        {
                            float3 param_337 = (m_wp * 7.30000019073486328125) + float3(5.0);
                            _29407 = m_tm_vn(param_337);
                        }
                        float m_fines = smoothstep(0.1500000059604644775390625, 0.85000002384185791015625, m_k_1.y * (0.699999988079071044921875 + (0.60000002384185791015625 * _29407))) * m_soft;
                        float _29426;
                        if (false)
                        {
                            _29426 = 0.5;
                        }
                        else
                        {
                            float3 param_338 = (m_wp * 38.0) + float3(3.0);
                            _29426 = m_tm_vn(param_338);
                        }
                        float m_grit = _29426;
                        float _29443;
                        if (m_grit > 0.7400000095367431640625)
                        {
                            _29443 = 1.5;
                        }
                        else
                        {
                            _29443 = (m_grit < 0.2199999988079071044921875) ? 0.64999997615814208984375 : 1.0;
                        }
                        float3 m_fcol = (m_albedo * float3(0.7200000286102294921875, 0.62000000476837158203125, 0.4799999892711639404296875)) * _29443;
                        m_albedo = mix(m_albedo, m_fcol, float3(m_fines));
                        m_albedo *= mix(1.0, 0.4199999868869781494140625, m_damp);
                        m_rough = mix(m_rough, m_rough * 0.75, m_damp);
                    }
                }
            }
            uint param_339 = 7u;
            bool _29468 = !sc_region_off(param_339);
            bool _29477;
            if (_29468)
            {
                _29477 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect])[2u] > 0.0;
            }
            else
            {
                _29477 = _29468;
            }
            if (_29477)
            {
                float2 m_fuv_1 = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect].zw;
                bool _29497 = all(m_fuv_1 >= float2(0.0));
                bool _29503;
                if (_29497)
                {
                    _29503 = all(m_fuv_1 <= float2(1.0));
                }
                else
                {
                    _29503 = _29497;
                }
                if (_29503)
                {
                    float4 m_fc = spvDescriptorSet3.m_rock_far_cover_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv_1, level(0.0));
                    float2 m_fr_1 = spvDescriptorSet3.m_rock_far_reach_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv_1, level(0.0)).xy * 2040.0;
                    m_fr_1 = (m_fr_1.y > 0.0) ? m_fr_1 : float2(250.0, 700.0);
                    float m_far_k = smoothstep(m_fr_1.x, fast::max(m_fr_1.y, m_fr_1.x + 1.0), length(m_wp - inv_view_matrix[3].xyz));
                    float2 m_edge_1 = fast::min(m_fuv_1, float2(1.0) - m_fuv_1);
                    m_far_k *= smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_edge_1.x, m_edge_1.y));
                    if ((m_fc.w * m_far_k) > 0.0)
                    {
                        float3 param_340 = (m_wp * 0.02999999932944774627685546875) + float3(41.0);
                        float m_k_2 = ((m_fc.w * m_far_k) * 0.800000011920928955078125) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_tm_vn(param_340)));
                        m_albedo = mix(m_albedo, m_fc.xyz, float3(m_k_2));
                        m_rough = mix(m_rough, fast::max(m_rough, 0.85000002384185791015625), m_k_2);
                    }
                }
            }
            float m_soaked = 0.0;
            bool _29596 = m_w[4] > 0.0;
            bool _29610;
            if (_29596)
            {
                _29610 = ((m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u]) < 0.89999997615814208984375;
            }
            else
            {
                _29610 = _29596;
            }
            if (_29610)
            {
                float3 param_341 = float3(m_wp.x / 23.0, 0.0, m_wp.z / 23.0);
                float m_runup = mix(0.4000000059604644775390625, 0.89999997615814208984375, m_tm_vn(param_341));
                m_soaked = m_w[4] * (1.0 - smoothstep(m_runup * 0.60000002384185791015625, m_runup, (m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u]));
            }
            m_albedo *= mix(1.0, 0.550000011920928955078125, m_soaked);
            m_rough = mix(m_rough, m_rough * 0.449999988079071044921875, m_soaked);
            m_tm_sand_dry = 1.0 - m_soaked;
            m_rough = mix(m_rough, 0.7200000286102294921875, m_tm_gc_any);
            float3 param_342 = m_wp;
            float4 param_343;
            float4 param_344;
            float4 param_345;
            m_ground_mud_prepare(param_342, param_343, param_344, param_345, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_mud_height, spvDescriptorSet3.m_ground_sand_scan_height, spvDescriptorSet3.m_ground_beach_scan_height);
            float4 m_ground_d = param_343;
            float4 m_ground_h4 = param_344;
            float4 m_ground_mud = param_345;
            float _29674;
            if (m_ground_d.w < 0.0)
            {
                _29674 = 1.0;
            }
            else
            {
                _29674 = m_ground_d.w;
            }
            float4 param_346 = m_ground_mud;
            float2 param_347 = float2(m_ground_d.z, _29674);
            float2 param_348 = m_ground_mud_rim(param_346);
            float2 m_gd = m_ground_mud_rim_tint(param_347, param_348);
            m_albedo *= m_gd.x;
            m_rough = fast::clamp(m_rough * m_gd.y, 0.0, 1.0);
            float2 param_349 = m_wp.xz;
            float param_350 = m_ground_d.x;
            float param_351 = m_wn.y;
            float param_352 = m_ground_mud.x;
            m_albedo = fast::min(m_albedo * m_ground_mud_subsoil(param_349, param_350, param_351, param_352), float3(0.89999997615814208984375));
            float3 _29718;
            if (m_ground_mud.x > 0.0)
            {
                float2 param_353 = m_wp.xz;
                float4 param_354 = m_ground_d;
                float4 param_355 = m_ground_h4;
                float param_356 = m_sn.y;
                float param_357 = length(m_tm_dpx);
                _29718 = m_ground_tyre_smear(param_353, param_354, param_355, param_356, param_357, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            }
            else
            {
                _29718 = float3(0.0, 0.0, 1.0);
            }
            float3 m_gts = _29718;
            if (m_gts.z != 1.0)
            {
                m_rough = fast::clamp(m_rough * mix(1.0, m_gts.z, m_ground_mud.x), 0.0199999995529651641845703125, 1.0);
                m_sn = fast::normalize(m_sn - float3(m_gts.x * m_ground_mud.x, 0.0, m_gts.y * m_ground_mud.x));
            }
            float2 param_358 = m_wp.xz;
            float param_359 = length(m_tm_dpx);
            float param_360 = m_wn.y;
            float param_361 = m_tm_sand_b;
            float3 param_362;
            float3 _29778 = m_ground_ripple_far_slope(param_358, param_359, param_360, param_361, param_362, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_ripple_far);
            float3 m_gr_sort = param_362;
            float3 m_gr_far = _29778;
            m_sn = fast::normalize(m_sn - float3(m_gr_far.x, 0.0, m_gr_far.y));
            m_albedo *= (m_gr_sort * m_gr_far.z);
            float4 m_gm6 = m_ground_sand_meta6((*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map);
            if (m_gm6.x > 0.0)
            {
                float2 param_363 = m_wp.xz;
                float2 param_364 = m_wp.xz;
                float param_365 = (m_gm6.x * m_tm_sand_b) * (1.0 - smoothstep(0.0030000000260770320892333984375, 0.008000000379979610443115234375, abs(m_ground_deform_relief(param_363, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map))));
                float param_366 = m_gm6.z;
                float param_367 = length(m_tm_dpx);
                float param_368;
                float2 _29826 = m_ground_rain_pits(param_364, param_365, param_366, param_367, param_368);
                float m_gpt = param_368;
                float2 m_gps = _29826;
                m_albedo *= m_gpt;
                m_sn = fast::normalize(m_sn - float3(m_gps.x, 0.0, m_gps.y));
            }
            float m_metallic = 0.0;
            float m_specular = 0.5 * m_tm_gc_spec;
            float3 param_369 = m_wp;
            float param_370 = m_specular;
            float _29847 = m_grass_ground_specular(param_369, param_370, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_crop_ground_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_crop_ground_plots, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map);
            m_specular = mix(_29847, m_specular, m_tm_bare_g);
            m_specular = mix(m_specular, mix(0.5, 0.100000001490116119384765625, m_tm_far_cover), m_tm_far_t);
            m_specular = mix(m_specular, 0.5 * m_tm_gc_spec, m_tm_exposed);
            float3 param_371 = m_wp;
            float m_gwd = m_ground_deform_water(param_371, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            if (m_gwd > 0.0)
            {
                float _29874;
                if (m_ground_mud.y > m_gwd)
                {
                    _29874 = 1.0 - smoothstep(0.0, 0.006000000052154064178466796875, m_ground_mud.y - m_gwd);
                }
                else
                {
                    _29874 = 0.0;
                }
                float m_gring = _29874;
                m_gwd = fast::max(m_gwd - m_ground_mud.y, 0.0);
                float3 param_372 = m_wp;
                float3 param_373 = m_wn;
                m_albedo *= mix(1.0, 0.519999980926513671875, m_gring * (1.0 - fast::clamp(m_ground_wet_at(param_372, param_373, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map).x, 0.0, 1.0)));
                m_rough = mix(m_rough, 0.25, m_gring);
                m_sn = fast::normalize(mix(m_sn, m_wn, float3(0.5 * m_gring)));
                float3 param_374 = m_wp;
                float3 param_375 = m_wn;
                float3 param_376 = m_wp;
                float param_377 = m_gwd;
                float param_378 = m_ground_wet_at(param_374, param_375, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map).x;
                float param_379 = m_ground_deform_water_mud(param_376, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
                float4 m_gwl = m_ground_water_look(param_377, param_378, param_379);
                m_albedo *= m_gwl.x;
                m_rough = mix(m_rough, m_gwl.z, fast::max(m_gwl.y, 0.85000002384185791015625 * m_gwl.w));
                m_specular = mix(m_specular, 0.25, fast::max(m_gwl.y, m_gwl.w));
                m_sn = fast::normalize(mix(m_sn, m_wn, float3(fast::max(m_gwl.y, 0.60000002384185791015625 * m_gwl.w))));
            }
            float3 param_380 = m_wp;
            float3 param_381 = m_wn;
            float4 param_382 = m_ground_mud;
            float param_383 = m_ground_wet_at(param_380, param_381, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map).x;
            float2 param_384 = m_ground_mud_rim(param_382);
            float m_tm_gwet = m_ground_mud_wetness(param_383, param_384);
            float4 m_gm7 = m_ground_sand_meta7((*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map);
            if (m_gm7.z > 0.0)
            {
                float m_gdamp = smoothstep(0.1500000059604644775390625, 0.300000011920928955078125, m_tm_gwet);
                float2 param_385 = m_wp.xz;
                float param_386 = (m_gm7.z * m_gdamp) * m_tm_sand_b;
                float2 param_387 = m_gm7.xy;
                float param_388 = length(m_tm_dpx);
                float param_389;
                float2 _30002 = m_ground_adhesion_warts(param_385, param_386, param_387, param_388, param_389);
                float m_gcap = param_389;
                float2 m_gas = _30002;
                m_sn = fast::normalize(m_sn - float3(m_gas.x, 0.0, m_gas.y));
                m_tm_gwet *= (1.0 - (0.800000011920928955078125 * m_gcap));
            }
            float2 param_390 = m_wp.xz;
            float3 param_391 = m_wp;
            float param_392 = m_ground_contact_shape(param_390, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            float m_tm_wwet = m_weather_wetness_at(param_391, param_392, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_contact_map, spvDescriptorSet3.m_weather_state_map);
            float3 param_393 = m_wp;
            float m_tm_salt = m_weather_salt_at(param_393, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_spray_map) * m_tm_stone_b;
            if (false && (m_tm_salt > 0.0))
            {
                needs_full_hit_unused = true;
            }
            if (true && (m_tm_salt > 0.0))
            {
                float3 param_394 = (m_wp / float3(2.5)) + float3(37.0);
                float3 param_395 = (m_wp.zyx / float3(0.89999997615814208984375)) + float3(53.0);
                float3 param_396 = (m_wp.yxz / float3(0.3499999940395355224609375)) + float3(71.0);
                float3 param_397 = (m_wp / float3(0.039999999105930328369140625)) + float3(89.0);
                float param_398 = m_tm_salt;
                float param_399 = fast::max((*spvDescriptorSet3.material).m_tm_wetness * m_tm_wwet, m_tm_gwet);
                float param_400 = 1.0 - (0.75 * smoothstep(0.25, 0.800000011920928955078125, m_wn.y));
                float param_401 = ((0.5 * m_tm_vn(param_394)) + (0.300000011920928955078125 * m_tm_vn(param_395))) + (0.20000000298023223876953125 * mix(0.5, m_tm_vn(param_396), 1.0 - smoothstep(0.07999999821186065673828125, 0.300000011920928955078125, m_tm_fp0)));
                float param_402 = mix(0.5, m_tm_vn(param_397), 1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_tm_fp0));
                float3 param_403 = m_albedo;
                float param_404 = m_rough;
                float _30109 = m_weather_salt_bloom_apply(param_398, param_399, param_400, param_401, param_402, param_403, param_404);
                m_albedo = param_403;
                m_rough = param_404;
            }
            float param_405 = fast::max((*spvDescriptorSet3.material).m_tm_wetness * m_tm_wwet, m_tm_gwet);
            float param_406 = m_wn.y;
            float param_407 = m_metallic;
            float param_408 = m_porosity;
            float3 param_409 = m_albedo;
            float param_410 = m_rough;
            m_weather_wetness_apply(param_405, param_406, param_407, param_408, param_409, param_410);
            m_albedo = param_409;
            m_rough = param_410;
            m_tm_sand_dry *= (1.0 - smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, (*spvDescriptorSet3.material).m_tm_wetness * m_tm_wwet));
            float3 param_411 = m_wp;
            float param_412 = m_weather_frost_at(param_411, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_frost_map);
            float param_413 = m_wn.y;
            float3 param_414 = m_albedo;
            float param_415 = m_rough;
            float _30152 = m_weather_frost_apply(param_412, param_413, param_414, param_415);
            m_albedo = param_414;
            m_rough = param_415;
            float3 param_416 = m_wp;
            float2 m_tm_rime = m_weather_rime_at(param_416, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_frost_map) * (1.0 - smoothstep(0.5, 0.85000002384185791015625, m_wn.y));
            if (false)
            {
                if (length(m_tm_rime) > 0.0500000007450580596923828125)
                {
                    needs_full_hit_unused = true;
                }
            }
            else
            {
                float2 param_417 = m_tm_rime;
                float3 param_418 = m_wn;
                float3 param_419 = m_wp;
                float3 param_420 = m_albedo;
                float param_421 = m_rough;
                float _30182 = m_weather_rime_apply(param_417, param_418, param_419, param_420, param_421);
                m_albedo = param_420;
                m_rough = param_421;
            }
            float3 param_422 = m_wp;
            float param_423 = m_wn.y;
            float param_424 = length(fwidth(m_wp.xz));
            float3 param_425 = m_albedo;
            float param_426 = m_rough;
            m_ground_salt_apply(param_422, param_423, param_424, param_425, param_426, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map);
            m_albedo = param_425;
            m_rough = param_426;
            float m_snow = 0.0;
            float m_snow_wet = 0.0;
            float2 m_ground_snow = float2(0.0);
            if (false)
            {
                m_sn = fast::normalize(m_sn);
                bool _30212 = (*spvDescriptorSet3.material).m_tm_snow > 0.0;
                bool _30218;
                if (_30212)
                {
                    float3 param_427 = m_wp;
                    _30218 = m_tm_snow_here(param_427, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                }
                else
                {
                    _30218 = _30212;
                }
                if (_30218)
                {
                    needs_full_hit_unused = true;
                }
            }
            else
            {
                if (false && needs_full_hit_unused)
                {
                    m_sn = fast::normalize(m_sn);
                }
                else
                {
                    float3 param_428 = m_wp;
                    float4 m_snow_s = m_snow_cover_at(param_428, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                    m_ground_snow = float2(fast::clamp(m_snow_s.x * (*spvDescriptorSet3.material).m_tm_snow, 0.0, 1.0), m_snow_s.y);
                    if ((m_snow_s.x * (*spvDescriptorSet3.material).m_tm_snow) <= 0.0)
                    {
                        m_sn = fast::normalize(m_sn);
                    }
                    else
                    {
                        float3 _30254;
                        if (false)
                        {
                            _30254 = float3(0.0, m_tm_snow_cn_y, 0.0);
                        }
                        else
                        {
                            _30254 = m_tm_cn;
                        }
                        float3 m_snow_cn = _30254;
                        float3 _30263;
                        if (false)
                        {
                            uint param_429 = m_tm_snow_ng.x;
                            _30263 = m_tm_oct_unpack(param_429);
                        }
                        else
                        {
                            _30263 = m_tm_pn;
                        }
                        float3 m_snow_mesh_n = _30263;
                        float3 m_snow_face = (m_snow_mesh_n.y < m_snow_cn.y) ? m_snow_mesh_n : m_snow_cn;
                        float m_snow_slab = m_tm_rock_b * smoothstep(0.800000011920928955078125, 0.920000016689300537109375, m_snow_cn.y);
                        float3 m_snow_n = fast::normalize(mix(m_sn, m_wn, float3(0.75 * fast::max(m_tm_bare_g, m_snow_slab))));
                        float3 _30299;
                        if (false)
                        {
                            uint param_430 = m_tm_snow_ng.y;
                            _30299 = m_tm_oct_unpack(param_430);
                        }
                        else
                        {
                            _30299 = m_tm_cn;
                        }
                        float3 m_snow_hf = _30299;
                        bool _30315;
                        if (true)
                        {
                            _30315 = dot(in.m_tm_proj_n, in.m_tm_proj_n) > 0.25;
                        }
                        else
                        {
                            _30315 = true;
                        }
                        if (_30315)
                        {
                            float3 m_snow_pn = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * in.m_tm_proj_n);
                            m_snow_hf = (m_snow_pn.y < m_snow_hf.y) ? m_snow_pn : m_snow_hf;
                        }
                        float3 param_431 = m_wp;
                        float m_snow_depth = m_snow_pack_at(param_431, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map).x;
                        float m_snow_far = smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_tm_fp0);
                        float3 m_snow_hold = fast::normalize(mix(m_snow_mesh_n, m_snow_hf, float3(fast::max(smoothstep(0.100000001490116119384765625, 1.0, m_snow_depth), m_snow_far))));
                        m_snow_n = fast::normalize(mix(m_snow_n, m_snow_hf, float3(m_snow_far)));
                        float3 param_432 = m_wp;
                        float m_snow_max = mix((*spvDescriptorSet3.material).m_tm_snow_max_slope, fast::max((*spvDescriptorSet3.material).m_tm_snow_max_slope, 80.0), smoothstep(0.100000001490116119384765625, 0.5, m_snow_depth) * (1.0 - m_snow_exposure_at(param_432, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map)));
                        float param_433 = m_snow_s.x * (*spvDescriptorSet3.material).m_tm_snow;
                        float param_434 = m_snow_max;
                        float3 param_435 = m_snow_hold;
                        float3 param_436 = m_snow_n;
                        float3 param_437 = m_wp;
                        float3 param_438 = m_snow_face;
                        float param_439 = m_tm_fp0;
                        m_snow = m_snow_cover_weight(param_433, param_434, param_435, param_436, param_437, param_438, param_439, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map);
                        float3 param_440 = m_wp;
                        m_snow *= (1.0 - m_snow_recess_at(param_440, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map));
                        m_snow_wet = m_snow_s.z;
                        float param_441 = m_snow;
                        float param_442 = m_snow_s.y;
                        float param_443 = m_snow_wet;
                        float3 param_444 = m_albedo;
                        float param_445 = m_rough;
                        float param_446 = m_metallic;
                        float param_447 = m_specular;
                        m_snow_cover_apply(param_441, param_442, param_443, param_444, param_445, param_446, param_447);
                        m_albedo = param_444;
                        m_rough = param_445;
                        m_metallic = param_446;
                        m_specular = param_447;
                        m_sn = fast::normalize(mix(m_sn, m_wn, float3(m_snow)));
                    }
                }
            }
            float _30437;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] > 0.0)
            {
                _30437 = fast::min((*spvDescriptorSet3.material).m_tm_canopy_fade, 0.5 * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u]);
            }
            else
            {
                _30437 = (*spvDescriptorSet3.material).m_tm_canopy_fade;
            }
            float m_cn_fade = _30437;
            float _30459;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] > 0.0)
            {
                _30459 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] - m_cn_fade;
            }
            else
            {
                _30459 = (*spvDescriptorSet3.material).m_tm_canopy_start;
            }
            float m_cn_start = _30459;
            uint param_448 = 7u;
            bool _30475 = !sc_region_off(param_448);
            bool _30484;
            if (_30475)
            {
                _30484 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect])[2u] > 0.0;
            }
            else
            {
                _30484 = _30475;
            }
            if (_30484)
            {
                float m_cn_t = smoothstep(m_cn_start, m_cn_start + m_cn_fade, length(m_wp - inv_view_matrix[3].xyz));
                float2 m_cn_uv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].zw;
                bool _30515 = m_cn_t > 0.0;
                bool _30521;
                if (_30515)
                {
                    _30521 = all(m_cn_uv >= float2(0.0));
                }
                else
                {
                    _30521 = _30515;
                }
                bool _30527;
                if (_30521)
                {
                    _30527 = all(m_cn_uv <= float2(1.0));
                }
                else
                {
                    _30527 = _30521;
                }
                if (_30527)
                {
                    float4 m_cn_m = spvDescriptorSet3.m_terrain_canopy_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_cn_uv, level(0.0));
                    float m_cn_k = m_cn_m.x * m_cn_t;
                    if (m_cn_k > 0.001000000047497451305389404296875)
                    {
                        float3 m_cn_s = spvDescriptorSet3.m_terrain_canopy_color.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_cn_uv, level(0.0)).xyz;
                        float3 m_cn_c = mix(m_cn_s / float3(12.9200000762939453125), powr((m_cn_s + float3(0.054999999701976776123046875)) / float3(1.05499994754791259765625), float3(2.400000095367431640625)), step(float3(0.040449999272823333740234375), m_cn_s));
                        float2 m_cn_px = float2(1.0) / float2(int2(spvDescriptorSet3.m_terrain_canopy_map.get_width(), spvDescriptorSet3.m_terrain_canopy_map.get_height()));
                        float2 m_cn_cell = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].zw * m_cn_px;
                        float4 m_cn_e = spvDescriptorSet3.m_terrain_canopy_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_cn_uv + float2(m_cn_px.x, 0.0)), level(0.0));
                        float4 m_cn_w = spvDescriptorSet3.m_terrain_canopy_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_cn_uv - float2(m_cn_px.x, 0.0)), level(0.0));
                        float4 m_cn_n = spvDescriptorSet3.m_terrain_canopy_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_cn_uv + float2(0.0, m_cn_px.y)), level(0.0));
                        float4 m_cn_so = spvDescriptorSet3.m_terrain_canopy_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_cn_uv - float2(0.0, m_cn_px.y)), level(0.0));
                        float m_cn_gx = (64.0 * ((m_cn_e.y * m_cn_e.x) - (m_cn_w.y * m_cn_w.x))) / (2.0 * m_cn_cell.x);
                        float m_cn_gz = (64.0 * ((m_cn_n.y * m_cn_n.x) - (m_cn_so.y * m_cn_so.x))) / (2.0 * m_cn_cell.y);
                        float3 m_cn_nrm = fast::normalize(m_wn - float3(m_cn_gx, 0.0, m_cn_gz));
                        m_cn_c = mix(m_cn_c, float3(0.800000011920928955078125), float3((m_snow * 0.25) * m_cn_m.z));
                        m_albedo = mix(m_albedo, m_cn_c * (*spvDescriptorSet3.material).m_tm_canopy_shade, float3(m_cn_k));
                        m_rough = mix(m_rough, 0.89999997615814208984375, m_cn_k);
                        m_specular = mix(m_specular, (*spvDescriptorSet3.material).m_tm_canopy_specular, m_cn_k);
                        m_sn = fast::normalize(mix(m_sn, m_cn_nrm, float3(m_cn_k)));
                    }
                }
            }
            albedo_highp = m_albedo;
            roughness_highp = m_rough;
            metallic_highp = m_metallic;
            specular_highp = m_specular;
            normal_highp = fast::normalize((read_view_matrix * float4(m_sn, 0.0)).xyz);
            bool _30716 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_size])[2u] > 0.0;
            bool _30731;
            if (_30716)
            {
                bool _30722 = (*spvDescriptorSet3.material).m_tm_far_shadow_start > 0.0;
                bool _30730;
                if (!_30722)
                {
                    _30730 = (*spvDescriptorSet3.material).m_tm_sky_occlusion > 0.0;
                }
                else
                {
                    _30730 = _30722;
                }
                _30731 = _30730;
            }
            else
            {
                _30731 = _30716;
            }
            if (_30731)
            {
                float3 m_fs_l = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                float m_fs_run = length(m_fs_l.xz);
                float m_fs_dist = length(m_wp - inv_view_matrix[3].xyz);
                float _30751;
                if ((*spvDescriptorSet3.material).m_tm_far_shadow_start > 0.0)
                {
                    _30751 = smoothstep((*spvDescriptorSet3.material).m_tm_far_shadow_start, 2.0 * (*spvDescriptorSet3.material).m_tm_far_shadow_start, m_fs_dist);
                }
                else
                {
                    _30751 = 0.0;
                }
                float m_fs_fade = _30751;
                bool _30764 = m_fs_run > 9.9999997473787516355514526367188e-05;
                bool _30771;
                if (_30764)
                {
                    _30771 = dot(m_fs_l, m_fs_l) > 0.5;
                }
                else
                {
                    _30771 = _30764;
                }
                if (_30771)
                {
                    float2 m_fs_d = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_frame].xy;
                    float2 m_fs_st = float2(dot(m_wp.xz, m_fs_d), dot(m_wp.xz, float2(-m_fs_d.y, m_fs_d.x))) - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_frame].zw;
                    float2 m_fs_uv = m_fs_st / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_size].xy;
                    bool _30812 = all(m_fs_uv >= float2(0.0));
                    bool _30818;
                    if (_30812)
                    {
                        _30818 = all(m_fs_uv <= float2(1.0));
                    }
                    else
                    {
                        _30818 = _30812;
                    }
                    if (_30818)
                    {
                        float2 m_fs_size = float2(int2(spvDescriptorSet3.m_terrain_sun_horizon_map.get_width(), spvDescriptorSet3.m_terrain_sun_horizon_map.get_height()));
                        float3 m_fs_m = spvDescriptorSet3.m_terrain_sun_horizon_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (((m_fs_uv * (m_fs_size - float2(1.0))) + float2(0.5)) / m_fs_size), level(0.0)).xyz;
                        float m_fs_hz = m_fs_m.x + ((m_fs_m.z - m_wp.y) * m_fs_m.y);
                        if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_near_size])[2u] > 0.0)
                        {
                            float2 m_fn_d = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_near_frame].xy;
                            float2 m_fn_st = float2(dot(m_wp.xz, m_fn_d), dot(m_wp.xz, float2(-m_fn_d.y, m_fn_d.x))) - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_near_frame].zw;
                            float2 m_fn_edge = fast::min(m_fn_st, (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_near_size].xy - m_fn_st);
                            float m_fn_w = fast::clamp(fast::min(m_fn_edge.x, m_fn_edge.y) / 500.0, 0.0, 1.0);
                            if (m_fn_w > 0.0)
                            {
                                float2 m_fn_size = float2(int2(spvDescriptorSet3.m_terrain_sun_near_map.get_width(), spvDescriptorSet3.m_terrain_sun_near_map.get_height()));
                                float3 m_fn_m = spvDescriptorSet3.m_terrain_sun_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, ((((m_fn_st / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_near_size].xy) * (m_fn_size - float2(1.0))) + float2(0.5)) / m_fn_size), level(0.0)).xyz;
                                m_fs_hz = mix(m_fs_hz, m_fn_m.x + ((m_fn_m.z - m_wp.y) * m_fn_m.y), m_fn_w);
                            }
                        }
                        float m_fs_tan = m_fs_l.y / m_fs_run;
                        float m_fs_lit = smoothstep(m_fs_hz - 0.006000000052154064178466796875, m_fs_hz + 0.01400000043213367462158203125, m_fs_tan);
                        sun_shadow *= mix(1.0, m_fs_lit, m_fs_fade);
                        ground_sun = m_fs_lit;
                    }
                }
            }
            bool _30980 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect])[2u] > 0.0;
            bool _30986;
            if (_30980)
            {
                _30986 = (*spvDescriptorSet3.material).m_tm_sky_occlusion > 0.0;
            }
            else
            {
                _30986 = _30980;
            }
            if (_30986)
            {
                float2 m_sky_size = float2(int3(spvDescriptorSet3.m_terrain_sky_map.get_width(), spvDescriptorSet3.m_terrain_sky_map.get_height(), spvDescriptorSet3.m_terrain_sky_map.get_array_size()).xy);
                float2 m_sky_g = fast::clamp((m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect].zw, float2(0.0), float2(1.0));
                float2 m_sky_uv = ((m_sky_g * (m_sky_size - float2(1.0))) + float2(0.5)) / m_sky_size;
                float3 _31036 = float3(m_sky_uv, 0.0);
                float4 m_sky_a = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _31036.xy, uint(rint(_31036.z)), level(0.0));
                float3 _31045 = float3(m_sky_uv, 1.0);
                float4 m_sky_b = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _31045.xy, uint(rint(_31045.z)), level(0.0));
                float3 _31054 = float3(m_sky_uv, 2.0);
                float m_sky_c = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _31054.xy, uint(rint(_31054.z)), level(0.0)).x;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect])[2u] > 0.0)
                {
                    float2 m_sky_in = m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect].xy;
                    float2 m_sky_edge = fast::min(m_sky_in, (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect].zw - m_sky_in);
                    float m_sky_w = fast::clamp(fast::min(m_sky_edge.x, m_sky_edge.y) / 500.0, 0.0, 1.0);
                    if (m_sky_w > 0.0)
                    {
                        float2 m_sky_nuv = (((m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid].xy) / float2(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid])[2u])) + float2(0.5)) / float2(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid])[3u]);
                        float3 _31128 = float3(m_sky_nuv, 0.0);
                        m_sky_a = mix(m_sky_a, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _31128.xy, uint(rint(_31128.z)), level(0.0)), float4(m_sky_w));
                        float3 _31140 = float3(m_sky_nuv, 1.0);
                        m_sky_b = mix(m_sky_b, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _31140.xy, uint(rint(_31140.z)), level(0.0)), float4(m_sky_w));
                        float3 _31152 = float3(m_sky_nuv, 2.0);
                        m_sky_c = mix(m_sky_c, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _31152.xy, uint(rint(_31152.z)), level(0.0)).x, m_sky_w);
                    }
                }
                float4 param_449 = m_sky_a;
                float4 param_450 = m_sky_b;
                float param_451 = m_sky_c;
                float3 param_452 = m_sn;
                float m_sky_seen = fast::max(m_tm_sky_irradiance(param_449, param_450, param_451, param_452), 0.0);
                float4 param_453 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full];
                float4 param_454 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full2];
                float param_455 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full3])[0u];
                float3 param_456 = m_sn;
                float m_sky_all = fast::max(m_tm_sky_irradiance(param_453, param_454, param_455, param_456), 9.9999997473787516355514526367188e-05);
                sky_visibility = mix(1.0, fast::clamp(m_sky_seen / m_sky_all, 0.0, 1.0), (*spvDescriptorSet3.material).m_tm_sky_occlusion);
                ao_light_affect_highp = 0.0;
                float m_sky_half = 0.5 + (0.5 * m_sn.y);
                float m_sky_open = fast::clamp(m_sky_seen / fast::max(m_sky_all - ((3.14159297943115234375 * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_below])[0u]) * (1.0 - m_sky_half)), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
                float4 param_457 = m_sky_a;
                float4 param_458 = m_sky_b;
                float param_459 = m_sky_c;
                float3 param_460 = float3(0.0, 1.0, 0.0);
                float4 param_461 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full];
                float4 param_462 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full2];
                float param_463 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full3])[0u];
                float3 param_464 = float3(0.0, 1.0, 0.0);
                float m_sky_level = fast::clamp(m_tm_sky_irradiance(param_457, param_458, param_459, param_460) / fast::max(m_tm_sky_irradiance(param_461, param_462, param_463, param_464), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
                float2 m_ground_size = float2(int2(spvDescriptorSet3.m_terrain_ground_albedo.get_width(), spvDescriptorSet3.m_terrain_ground_albedo.get_height()));
                float3 m_ground_rho = spvDescriptorSet3.m_terrain_ground_albedo.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (((m_sky_g * (m_ground_size - float2(1.0))) + float2(0.5)) / m_ground_size), level(0.0)).xyz;
                float3 _31275;
                if (dot(m_ground_rho, float3(1.0)) > 0.0)
                {
                    _31275 = m_ground_rho;
                }
                else
                {
                    _31275 = m_albedo * (1.0 - m_metallic);
                }
                m_ground_rho = _31275;
                m_ground_rho = mix(m_ground_rho, float3(m_ground_snow.y), float3(m_ground_snow.x));
                ground_bounce = float4((m_ground_rho * m_sky_level) / (float3(1.0) - (m_ground_rho * (1.0 - m_sky_level))), (1.0 - (m_sky_half * m_sky_open)) * (*spvDescriptorSet3.material).m_tm_sky_occlusion);
            }
            float3 param_465 = m_wp;
            float m_sward_ao = mix(m_grass_ground_ao(param_465, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map), 1.0, m_tm_bare_g);
            ao_highp *= m_sward_ao;
            float4 _31324 = ground_bounce;
            float3 _31326 = _31324.xyz * m_sward_ao;
            ground_bounce.x = _31326.x;
            ground_bounce.y = _31326.y;
            ground_bounce.z = _31326.z;
            float _31334;
            if (false)
            {
                _31334 = 0.0;
            }
            else
            {
                _31334 = ((m_tm_sand_b * m_tm_gc_spec) * m_tm_sand_dry) * (1.0 - step(0.5, m_snow));
            }
            float m_sg_1 = _31334;
            if (m_sg_1 > 0.00999999977648258209228515625)
            {
                if (false)
                {
                    float3 m_sg_l = relief_sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                    float m_sg_fp = 0.0;
                    if ((dot(m_sg_l, m_sg_l) > 0.5) && (m_sg_fp > 0.0))
                    {
                        float3 m_sg_v = fast::normalize((inv_view_matrix * float4(view_highp, 0.0)).xyz);
                        m_sg_fp *= fast::max(abs(dot(m_wn, m_sg_v)), 0.0500000007450580596923828125);
                        float3 param_466 = m_wp;
                        float3 param_467 = m_sn;
                        float3 param_468 = m_sg_l;
                        float3 param_469 = m_sg_v;
                        float param_470 = m_sg_fp;
                        float param_471 = m_sg_1;
                        float m_coat = m_tm_sg_coat(param_466, param_467, param_468, param_469, param_470, param_471);
                        bool _31398 = m_coat > 0.0;
                        bool _31414;
                        if (_31398)
                        {
                            int3 param_472 = int3(floor(m_wp / float3(0.0005000000237487256526947021484375)));
                            uint param_473 = 3u;
                            _31414 = (float(m_tm_sg_hash(param_472, param_473) & 65535u) / 65536.0) < m_coat;
                        }
                        else
                        {
                            _31414 = _31398;
                        }
                        if (_31414)
                        {
                            specular_normal = fast::normalize((read_view_matrix * float4(fast::normalize(m_sg_l + m_sg_v), 0.0)).xyz);
                            roughness_highp = 0.100000001490116119384765625;
                        }
                    }
                }
                else
                {
                    float3 m_sg_l_1 = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                    if (dot(m_sg_l_1, m_sg_l_1) > 0.5)
                    {
                        float3 m_sg_v_1 = fast::normalize(inv_view_matrix[3].xyz - m_wp);
                        float3 m_sg_h = fast::normalize(m_sg_l_1 + m_sg_v_1);
                        float m_sg_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
                        float _31462;
                        if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
                        {
                            _31462 = m_sg_pix;
                        }
                        else
                        {
                            _31462 = length(vertex0) * m_sg_pix;
                        }
                        float m_sg_fp_1 = _31462;
                        float3 param_474 = m_wp;
                        float3 param_475 = m_sn;
                        float3 param_476 = m_sg_l_1;
                        float3 param_477 = m_sg_v_1;
                        float param_478 = m_sg_fp_1;
                        float param_479 = m_sg_1;
                        float m_coat_1 = m_tm_sg_coat(param_474, param_475, param_476, param_477, param_478, param_479);
                        if (m_coat_1 > 0.0)
                        {
                            float3 m_sg_t = fast::normalize(cross((abs(m_sn.z) < 0.9900000095367431640625) ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0), m_sn));
                            float3 m_vt = fast::normalize((read_view_matrix * float4(m_sg_t, 0.0)).xyz);
                            float3 m_vb = fast::normalize((read_view_matrix * float4(cross(m_sn, m_sg_t), 0.0)).xyz);
                            float3 m_f_1 = fast::normalize((read_view_matrix * float4(m_sg_h, 0.0)).xyz);
                            float3x3 m_tbf = float3x3(float3(m_vt), float3(m_vb), float3(m_f_1));
                            if (abs(determinant(m_tbf)) > 0.001000000047497451305389404296875)
                            {
                                float3 m_kk = spvInverse3x3(m_tbf) * normal_highp;
                                if (m_kk.z > 0.0)
                                {
                                    m_kk /= float3(length(m_kk));
                                    tangent_highp = m_vt;
                                    binormal_highp = m_vb;
                                    normal_highp = m_f_1;
                                    normal_map_highp = float3((m_kk.xy * 0.5) + float2(0.5), 1.0);
                                    normal_map_depth_highp = 1.0;
                                    clearcoat_highp = fast::clamp(m_coat_1, 0.0, 1.0);
                                    clearcoat_roughness_highp = 0.100000001490116119384765625;
                                }
                            }
                        }
                    }
                }
            }
            if (true)
            {
                float3 m_snow_t = fast::normalize(cross((abs(m_sn.z) < 0.9900000095367431640625) ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0), m_sn));
                tangent_highp = fast::normalize((read_view_matrix * float4(m_snow_t, 0.0)).xyz);
                binormal_highp = fast::normalize((read_view_matrix * float4(cross(m_sn, m_snow_t), 0.0)).xyz);
                float m_snow_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
                float _31625;
                if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
                {
                    _31625 = m_snow_pix;
                }
                else
                {
                    _31625 = fast::max(length(vertex0) * m_snow_pix, m_tm_lod_fp);
                }
                float m_snow_fp = _31625;
                float3 param_480 = m_wp;
                float3 param_481 = m_wn;
                float param_482 = m_snow_fp;
                float param_483 = m_snow;
                float param_484 = m_snow_wet;
                float4x4 param_485 = read_view_matrix;
                float3 param_486 = tangent_highp;
                float3 param_487 = binormal_highp;
                float3 param_488 = normal_highp;
                float3 param_489 = normal_map_highp;
                float param_490 = normal_map_depth_highp;
                float param_491 = clearcoat_highp;
                float param_492 = clearcoat_roughness_highp;
                float param_493 = roughness_highp;
                float3 param_494 = specular_normal;
                m_snow_glint_apply_specular(param_480, param_481, param_482, param_483, param_484, param_485, param_486, param_487, param_488, param_489, param_490, param_491, param_492, param_493, param_494, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                normal_highp = param_488;
                normal_map_highp = param_489;
                normal_map_depth_highp = param_490;
                clearcoat_highp = param_491;
                clearcoat_roughness_highp = param_492;
                roughness_highp = param_493;
                specular_normal = param_494;
            }
        }
    }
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
    half3 _31764 = normal_map;
    half2 _31770 = (_31764.xy * half(2.0)) - half2(half(1.0));
    normal_map.x = _31770.x;
    normal_map.y = _31770.y;
    normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(normal_map.xy, normal_map.xy)));
    normal = normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), half3(normal_map_depth)));
    if (sc_scene_roughness_limiter_enabled())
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
    float _31865;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
    {
        float param_495 = gl_FragCoord.z;
        float4x4 param_496 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        _31865 = bake_margin_depth(param_495, param_496);
    }
    else
    {
        _31865 = gl_FragCoord.z;
    }
    out.gl_FragDepth = _31865;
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
    float3 _31900 = float3(albedo);
    out.albedo_output_buffer.x = _31900.x;
    out.albedo_output_buffer.y = _31900.y;
    out.albedo_output_buffer.z = _31900.z;
    out.albedo_output_buffer.w = float(alpha);
    float3 _31914 = (float3(normal) * 0.5) + float3(0.5);
    out.normal_output_buffer.x = _31914.x;
    out.normal_output_buffer.y = _31914.y;
    out.normal_output_buffer.z = _31914.z;
    out.normal_output_buffer.w = 0.0;
    depth_output_buffer = -vertex0.z;
    out.orm_output_buffer.x = float(ao);
    out.orm_output_buffer.y = float(roughness);
    out.orm_output_buffer.z = float(metallic);
    out.orm_output_buffer.w = float(sss_strength);
    float3 _31938 = float3(emission);
    out.emission_output_buffer.x = _31938.x;
    out.emission_output_buffer.y = _31938.y;
    out.emission_output_buffer.z = _31938.z;
    out.emission_output_buffer.w = 0.0;
    out.depth_output_buffer.x = depth_output_buffer;
    return out;
}

