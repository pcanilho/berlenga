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

constant spvUnsafeArray<float, 16> _1638 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });
constant spvUnsafeArray<float3, 3> _12971 = spvUnsafeArray<float3, 3>({ float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0) });
constant spvUnsafeArray<float, 5> _17052 = spvUnsafeArray<float, 5>({ 0.60000002384185791015625, 0.2199999988079071044921875, 0.07999999821186065673828125, 0.02999999932944774627685546875, 0.010999999940395355224609375 });
constant spvUnsafeArray<float, 5> _17122 = spvUnsafeArray<float, 5>({ 0.449999988079071044921875, 0.4000000059604644775390625, 0.3499999940395355224609375, 0.300000011920928955078125, 0.25 });
constant spvUnsafeArray<float, 3> _20370 = spvUnsafeArray<float, 3>({ 0.0350000001490116119384765625, 0.01400000043213367462158203125, 0.006000000052154064178466796875 });
constant spvUnsafeArray<float, 3> _20414 = spvUnsafeArray<float, 3>({ 0.0, 0.02999999932944774627685546875, 0.02999999932944774627685546875 });
constant spvUnsafeArray<float, 5> _26300 = spvUnsafeArray<float, 5>({ 0.0, 0.0, 0.0, 0.0, 0.0 });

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
    bool _1551;
    if (!false)
    {
        _1551 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _1551 = false;
    }
    if (_1551)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1575;
    if (m_p_projection[3].w == 1.0)
    {
        _1575 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1575 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1575;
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
    return m_w > ((_1638[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
uint m_tm_oct_pack(thread float3& m_n)
{
    m_n /= float3((abs(m_n.x) + abs(m_n.y)) + abs(m_n.z));
    float2 _17173;
    if (m_n.y >= 0.0)
    {
        _17173 = m_n.xz;
    }
    else
    {
        _17173 = (float2(1.0) - abs(m_n.zx)) * float2((m_n.x >= 0.0) ? 1.0 : (-1.0), (m_n.z >= 0.0) ? 1.0 : (-1.0));
    }
    float2 m_o = _17173;
    return pack_float_to_snorm2x16(m_o);
}

static inline __attribute__((always_inline))
bool sc_region_off(thread const uint& p_gate, constant DrawCall& draw_call)
{
    return ((sc_packed_3(draw_call) >> (6u + p_gate)) & 1u) != 0u;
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
    bool _6156 = any(m_uv < float2(0.0));
    bool _6163;
    if (!_6156)
    {
        _6163 = any(m_uv > float2(1.0));
    }
    else
    {
        _6163 = _6156;
    }
    if (_6163)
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
        bool _6405 = m_p_ts.x > m_k;
        bool _6425;
        if (_6405)
        {
            _6425 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_p_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _6425 = _6405;
        }
        if (_6425)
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
    bool _6346 = m_p_rect.z <= 0.0;
    bool _6353;
    if (!_6346)
    {
        _6353 = any(m_uv < float2(0.0));
    }
    else
    {
        _6353 = _6346;
    }
    bool _6360;
    if (!_6353)
    {
        _6360 = any(m_uv > float2(1.0));
    }
    else
    {
        _6360 = _6353;
    }
    if (_6360)
    {
        return float4(0.0);
    }
    float m_v = fast::clamp(m_uv.y * m_p_rows, 0.5, m_p_rows - 0.5) + (float(m_p_block) * m_p_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_CLAMP, float2(m_uv.x, m_v / float(m_p_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float4 m_ground_crack_state(thread const float2& m_p_xz, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _17315 = !(!sc_region_off(param, draw_call));
    bool _17322;
    if (!_17315)
    {
        _17322 = m_ts.x < 3;
    }
    else
    {
        _17322 = _17315;
    }
    bool _17329;
    if (!_17322)
    {
        _17329 = m_ts.y < 2;
    }
    else
    {
        _17329 = _17322;
    }
    if (_17329)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _17347 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _17364;
    if (!_17347)
    {
        _17364 = abs(m_ground_wet_map.read(uint2(int2(2, m_ts.y - 1)), 0).w - 4.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _17364 = _17347;
    }
    if (_17364)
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
float4 m_ground_deposit_state(thread const float2& m_p_xz, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _6444 = !(!sc_region_off(param, draw_call));
    bool _6452;
    if (!_6444)
    {
        _6452 = m_ts.x < 6;
    }
    else
    {
        _6452 = _6444;
    }
    bool _6459;
    if (!_6452)
    {
        _6459 = m_ts.y < 2;
    }
    else
    {
        _6459 = _6452;
    }
    if (_6459)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _6477 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _6495;
    if (!_6477)
    {
        _6495 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _6495 = _6477;
    }
    if (_6495)
    {
        return float4(0.0);
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _6506 = m_ts.x > 6;
    bool _6523;
    if (_6506)
    {
        _6523 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _6523 = _6506;
    }
    int m_salt = int(_6523);
    bool _6528 = m_ts.x > 7;
    bool _6545;
    if (_6528)
    {
        _6545 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _6545 = _6528;
    }
    int m_sand = int(_6545);
    float2 param_2 = m_p_xz;
    float4 param_3 = m_r;
    int param_4 = ((m_b - 1) - m_salt) - m_sand;
    int2 param_5 = m_ts;
    float param_6 = float((m_ts.y - 1) / m_b);
    return m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
}

static inline __attribute__((always_inline))
float m_ground_sand_share(thread const float2& m_p_xz, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _7215 = !(!sc_region_off(param, draw_call));
    bool _7222;
    if (!_7215)
    {
        _7222 = m_ts.x < 8;
    }
    else
    {
        _7222 = _7215;
    }
    bool _7229;
    if (!_7222)
    {
        _7229 = m_ts.y < 2;
    }
    else
    {
        _7229 = _7222;
    }
    if (_7229)
    {
        return 0.0;
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _7247 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _7264;
    if (!_7247)
    {
        _7264 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _7264 = _7247;
    }
    if (_7264)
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
bool m_tm_patch_touched(thread const float2& m_p_xz, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map)
{
    uint param = 1u;
    bool _17407 = !(!sc_region_off(param, draw_call));
    bool _17416;
    if (!_17407)
    {
        _17416 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _17416 = _17407;
    }
    if (_17416)
    {
        return false;
    }
    float2 param_1 = m_p_xz;
    float4 m_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    bool _17427 = abs(m_d.x) > 0.006000000052154064178466796875;
    bool _17434;
    if (!_17427)
    {
        _17434 = m_d.y > 9.9999997473787516355514526367188e-06;
    }
    else
    {
        _17434 = _17427;
    }
    bool _17443;
    if (!_17434)
    {
        _17443 = abs(m_d.z - 1.0) > 0.00999999977648258209228515625;
    }
    else
    {
        _17443 = _17434;
    }
    bool _17452;
    if (!_17443)
    {
        _17452 = abs(m_d.w - 1.0) > 0.00999999977648258209228515625;
    }
    else
    {
        _17452 = _17443;
    }
    if (_17452)
    {
        return true;
    }
    float2 param_2 = m_p_xz;
    float4 m_cs = m_ground_crack_state(param_2, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _17462 = m_cs.x > 0.0;
    bool _17468;
    if (_17462)
    {
        _17468 = m_cs.y > 0.0;
    }
    else
    {
        _17468 = _17462;
    }
    bool _17477;
    if (!_17468)
    {
        float2 param_3 = m_p_xz;
        _17477 = m_ground_deposit_state(param_3, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x > 0.0;
    }
    else
    {
        _17477 = _17468;
    }
    bool _17485;
    if (!_17477)
    {
        float2 param_4 = m_p_xz;
        _17485 = m_ground_sand_share(param_4, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map) > 0.0;
    }
    else
    {
        _17485 = _17477;
    }
    return _17485;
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
        float _21857;
        if (m_p_side < 2)
        {
            _21857 = m_p_dx.z;
        }
        else
        {
            _21857 = m_p_dx.x;
        }
        m_r_dx = float2(m_sg * _21857, m_p_dx.y);
        float _21873;
        if (m_p_side < 2)
        {
            _21873 = m_p_dy.z;
        }
        else
        {
            _21873 = m_p_dy.x;
        }
        m_r_dy = float2(m_sg * _21873, m_p_dy.y);
    }
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_key(thread const int& m_p_side, thread const int& m_p_level, thread const float3& m_p_wp, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_levels)
{
    bool _22235 = m_p_level < 0;
    bool _22247;
    if (!_22235)
    {
        _22247 = m_p_level >= (int(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[1u]) - 1);
    }
    else
    {
        _22247 = _22235;
    }
    if (_22247)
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
    float3 _22305;
    if (m_p_side < 2)
    {
        _22305 = m_q.zyx;
    }
    else
    {
        _22305 = m_q;
    }
    float3 m_qs = _22305;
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
        bool _21965 = all(m_e.xyz == float3(m_p_page));
        bool _21975;
        if (_21965)
        {
            _21975 = floor(m_e.w / 4096.0) == m_tag;
        }
        else
        {
            _21975 = _21965;
        }
        if (_21975)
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
        bool _22034 = m_idx.x >= 0;
        bool _22040;
        if (_22034)
        {
            _22040 = m_idx.y >= 0;
        }
        else
        {
            _22040 = _22034;
        }
        bool _22046;
        if (_22040)
        {
            _22046 = m_idx.x < 64;
        }
        else
        {
            _22046 = _22040;
        }
        bool _22052;
        if (_22046)
        {
            _22052 = m_idx.y < 64;
        }
        else
        {
            _22052 = _22046;
        }
        if (_22052)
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
        float3 _22111;
        if (m_p_side < 2)
        {
            _22111 = m_q.zyx;
        }
        else
        {
            _22111 = m_q;
        }
        float3 m_qs = _22111;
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
            float _22162;
            if ((m_p_side == 0) || (m_p_side == 3))
            {
                _22162 = 1.0 - m_f.x;
            }
            else
            {
                _22162 = m_f.x;
            }
            m_f.x = _22162;
            float m_b = 0.03125;
            float _22181;
            if ((m_p_side == 0) || (m_p_side == 2))
            {
                _22181 = ((m_pf_1.z + 1.0) + m_b) - m_qs.z;
            }
            else
            {
                _22181 = m_qs.z - (m_pf_1.z - m_b);
            }
            float m_d = _22181;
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
    int _22403;
    if (m_p_any || m_p_coarser)
    {
        _22403 = 1;
    }
    else
    {
        _22403 = int(fast::clamp(ceil(fast::max(m_la, m_lb) / fast::max(m_an * fast::min(m_la, m_lb), 9.9999999600419720025001879548654e-13)), 1.0, 5.0));
    }
    int m_taps = _22403;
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
    int _22474;
    if (m_coarser)
    {
        _22474 = min(int(floor(m_lf)), (m_levels - 1));
    }
    else
    {
        _22474 = int(floor(m_lf));
    }
    int m_lv0 = _22474;
    int m_lv = m_lv0;
    int m_side = m_p_side;
    float m_bc = ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params2])[2u];
    float m_inv_taps = 1.0 / float(m_taps);
    float3 _22505;
    if (m_la > m_lb)
    {
        _22505 = m_p_dx * m_inv_taps;
    }
    else
    {
        _22505 = m_p_dx;
    }
    float3 m_rx = _22505;
    float3 _22518;
    if (m_la > m_lb)
    {
        _22518 = m_p_dy;
    }
    else
    {
        _22518 = m_p_dy * m_inv_taps;
    }
    float3 m_ry = _22518;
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
    float3 _22633;
    float3 _22645;
    float2 param_19;
    float param_20;
    float param_21;
    float2 param_25;
    float2 param_26;
    for (int m_it = 0; m_it < 58; m_it++)
    {
        if (m_tap >= m_taps)
        {
            bool _22555 = m_above && (m_why == 2.0);
            bool _22563;
            if (_22555)
            {
                _22563 = m_held < (0.5 * float(m_taps));
            }
            else
            {
                _22563 = _22555;
            }
            if (_22563)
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
                    _22633 = m_p_dx * m_inv_taps;
                }
                else
                {
                    _22633 = m_p_dx;
                }
                m_rx = _22633;
                if (m_ua > m_ub)
                {
                    _22645 = m_p_dy;
                }
                else
                {
                    _22645 = m_p_dy * m_inv_taps;
                }
                m_ry = _22645;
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
            bool _22664 = (!m_p_retry) || m_any;
            bool _22673;
            if (!_22664)
            {
                _22673 = m_held >= (0.5 * float(m_taps));
            }
            else
            {
                _22673 = _22664;
            }
            if (_22673)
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
        bool _22726 = m_tm_vt_find(param_16, param_17, param_18, param_19, param_20, param_21, global_shader_uniforms, material, SAMPLER_NEAREST_CLAMP, m_terrain_vt_side_hash, m_terrain_vt_levels, m_terrain_vt_indirection);
        float2 m_uv = param_19;
        float m_sc = param_20;
        float m_dep = param_21;
        if (!_22726)
        {
            m_why = 1.0;
            if (!m_coarser)
            {
                bool _22741 = m_next && (m_lv == m_lv0);
                bool _22748;
                if (_22741)
                {
                    _22748 = (m_lv0 + 1) < m_levels;
                }
                else
                {
                    _22748 = _22741;
                }
                if (_22748)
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
        bool _22850 = (m_side >= 0) || m_p_depth;
        bool _22862;
        if (!_22850)
        {
            _22862 = ((m_p_side >= 0) && (!m_any)) && (!m_coarser);
        }
        else
        {
            _22862 = _22850;
        }
        if (_22862)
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
        float4 _22904 = m_a2;
        float4 _22906 = m_a2;
        float2 _22910 = mix(_22904.zw, _22906.xy, float2(m_bc));
        m_a2.x = _22910.x;
        m_a2.y = _22910.y;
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
float3 m_tm_vt_normal(thread const float2& m_p_stored, thread const int& m_p_side)
{
    float2 m_vt_n = (m_p_stored * 2.0) - float2(1.0);
    float m_vt_nz = sqrt(fast::max(1.0 - dot(m_vt_n, m_vt_n), 0.0));
    float3 _21708;
    if (m_p_side < 0)
    {
        _21708 = float3(m_vt_n.x, m_vt_nz, m_vt_n.y);
    }
    else
    {
        float3 _21720;
        if (m_p_side < 2)
        {
            float _21725;
            if (m_p_side == 0)
            {
                _21725 = m_vt_nz;
            }
            else
            {
                _21725 = -m_vt_nz;
            }
            _21720 = float3(_21725, m_vt_n.y, m_vt_n.x);
        }
        else
        {
            float _21745;
            if (m_p_side == 2)
            {
                _21745 = m_vt_nz;
            }
            else
            {
                _21745 = -m_vt_nz;
            }
            _21720 = float3(m_vt_n.x, m_vt_n.y, _21745);
        }
        _21708 = _21720;
    }
    return fast::normalize(_21708);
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
    float _14279;
    if (m_hard > 0.75)
    {
        _14279 = 0.60000002384185791015625 + ((1.39999997615814208984375 * (m_hard - 0.75)) * 4.0);
    }
    else
    {
        _14279 = (m_hard - 0.4000000059604644775390625) * 0.89999997615814208984375;
    }
    float m_base = _14279;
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
    float _14372;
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
            _14372 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _14372 = 0.0;
        }
        m_wb[m_i] = _14372;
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
            bool _14436 = m_fu0 < (m_acc + m_th);
            bool _14444;
            if (!_14436)
            {
                _14444 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _14444 = _14436;
            }
            if (_14444)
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
    int _14465;
    if ((m_bi + 1) < m_nb)
    {
        _14465 = m_bed + 1;
    }
    else
    {
        _14465 = (m_unit + 1) * 8;
    }
    int m_bed_up = _14465;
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
    float _14684;
    if (m_req_1 > m_lip)
    {
        _14684 = m_a0 + (m_d_1 * (m_lip / m_req_1));
    }
    else
    {
        _14684 = m_a1;
    }
    float m_target = _14684;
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
    float _14729 = m_tm_cl_beds(param, param_1, param_2, param_3);
    int m_bed = param_3;
    float m_o = _14729;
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
    int _14058;
    if (m_gj < 0.5)
    {
        _14058 = m_cj - 1;
    }
    else
    {
        _14058 = m_cj + 1;
    }
    int m_cn = _14058;
    float m_st = fast::max(m_steep, 0.0500000007450580596923828125);
    int param_8 = m_blk;
    int param_9 = m_cj;
    int param_10 = m_blk;
    int param_11 = m_cn;
    float m_A = fast::min(mix(m_tm_cl_joint_amp(param_8, param_9), m_tm_cl_joint_amp(param_10, param_11), m_seam), (0.75 * m_T) / m_st);
    bool _14091 = m_blk == (m_cd * 2);
    bool _14100;
    if (_14091)
    {
        int param_12 = m_cd;
        int param_13 = 67;
        int param_14 = 5;
        _14100 = m_tm_cl_hash(param_12, param_13, param_14) > 0.449999988079071044921875;
    }
    else
    {
        _14100 = _14091;
    }
    int m_blk_up;
    float m_T_up;
    if (_14100)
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
        float _14130;
        if (m_tm_cl_hash(param_18, param_19, param_20) > 0.449999988079071044921875)
        {
            _14130 = m_b_up * 2.400000095367431640625;
        }
        else
        {
            _14130 = 2.400000095367431640625;
        }
        m_T_up = _14130;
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
    float _14786;
    if (m_k.x > 0.0)
    {
        float3 param = m_p;
        float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
        _14786 = m_k.x * m_tm_cl_offset_nj(param, param_1, param_2);
    }
    else
    {
        _14786 = 0.0;
    }
    float _14812;
    if (m_k.y > 0.0)
    {
        float3 param_3 = m_p;
        _14812 = m_k.y * m_tm_bk_offset(param_3);
    }
    else
    {
        _14812 = 0.0;
    }
    float _14827;
    if (m_k.z > 0.0)
    {
        float3 param_4 = m_p;
        float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _14827 = m_k.z * m_tm_cl_joints(param_4, param_5);
    }
    else
    {
        _14827 = 0.0;
    }
    return (_14786 + _14812) + _14827;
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
    float3 _14872;
    if (m_cn < 0.3499999940395355224609375)
    {
        _14872 = fast::normalize(mix(m_nb, m_nn, float3(smoothstep(0.0, 0.3499999940395355224609375, m_cn))));
    }
    else
    {
        _14872 = m_nn;
    }
    return _14872;
}

static inline __attribute__((always_inline))
float3 m_tm_cl_normals(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k0, thread const float& m_e0, thread const bool& m_both, thread const float3& m_k, thread const float& m_e, thread float3& m_r_n0, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 m_t1 = cross(m_nb, float3(0.0, 1.0, 0.0));
    float3 _14902;
    if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
    {
        _14902 = fast::normalize(m_t1);
    }
    else
    {
        _14902 = float3(1.0, 0.0, 0.0);
    }
    m_t1 = _14902;
    float3 m_t2 = cross(m_t1, m_nb);
    float m_tn = length(m_nb.xz) / fast::max(m_nb.y, 0.001000000047497451305389404296875);
    float3 m_du0 = float3(0.0);
    float3 m_dv0 = float3(0.0);
    float3 m_du = float3(0.0);
    float3 m_dv = float3(0.0);
    int _14927 = m_both ? 0 : 4;
    float3 _14947;
    float3 _14958;
    float3 _14969;
    float3 _15005;
    float3 _15012;
    float3 _15023;
    float3 _15030;
    for (int m_i = _14927; m_i < 8; m_i++)
    {
        int m_j = m_i & 3;
        float m_ej = (m_i < 4) ? m_e0 : m_e;
        if (m_j == 0)
        {
            _14947 = m_p + (m_t1 * m_ej);
        }
        else
        {
            if (m_j == 1)
            {
                _14958 = m_p - (m_t1 * m_ej);
            }
            else
            {
                if (m_j == 2)
                {
                    _14969 = m_p + (m_t2 * m_ej);
                }
                else
                {
                    _14969 = m_p - (m_t2 * m_ej);
                }
                _14958 = _14969;
            }
            _14947 = _14958;
        }
        float3 m_q = _14947;
        float3 param = m_q;
        float3 param_1 = (m_i < 4) ? m_k0 : m_k;
        float param_2 = m_tn;
        float3 m_tp = m_q + (m_m * m_tm_cl_disp(param, param_1, param_2, global_shader_uniforms, material));
        if (m_j == 0)
        {
            _15005 = m_tp;
        }
        else
        {
            if (m_j == 1)
            {
                _15012 = -m_tp;
            }
            else
            {
                _15012 = float3(0.0);
            }
            _15005 = _15012;
        }
        float3 m_a = _15005;
        if (m_j == 2)
        {
            _15023 = m_tp;
        }
        else
        {
            if (m_j == 3)
            {
                _15030 = -m_tp;
            }
            else
            {
                _15030 = float3(0.0);
            }
            _15023 = _15030;
        }
        float3 m_b = _15023;
        m_du0 += ((m_i < 4) ? m_a : float3(0.0));
        m_dv0 += ((m_i < 4) ? m_b : float3(0.0));
        m_du += ((m_i < 4) ? float3(0.0) : m_a);
        m_dv += ((m_i < 4) ? float3(0.0) : m_b);
    }
    float3 _15065;
    if (m_both)
    {
        float3 param_3 = m_du0;
        float3 param_4 = m_dv0;
        float3 param_5 = m_nb;
        _15065 = m_tm_cl_frame_normal(param_3, param_4, param_5);
    }
    else
    {
        _15065 = m_nb;
    }
    m_r_n0 = _15065;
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
    float3 _15102 = m_tm_cl_normals(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, global_shader_uniforms, material);
    float3 m_n0 = param_7;
    return _15102;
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
    uint _21799;
    if (m_p_patch)
    {
        _21799 = m_p_report.y ^ 67108864u;
    }
    else
    {
        _21799 = m_p_report.y;
    }
    return uint2(m_p_report.x, _21799);
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_report_short(thread const uint2& m_p_report, thread const bool& m_p_short)
{
    uint _21814;
    if (m_p_short)
    {
        _21814 = m_p_report.x ^ 4194304u;
    }
    else
    {
        _21814 = m_p_report.x;
    }
    return uint2(_21814, m_p_report.y);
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
    bool _12401 = any(m_dg < float2(0.0));
    bool _12408;
    if (!_12401)
    {
        _12408 = any(m_dg > float2(1.0));
    }
    else
    {
        _12408 = _12401;
    }
    if (_12408)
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
        float m_f = 1.0 - smoothstep(0.25 * _17052[m_k], 0.60000002384185791015625 * _17052[m_k], m_fp);
        if (m_f <= 0.0)
        {
            break;
        }
        float3 m_q = ((m_rk * m_p) / float3(_17052[m_k])) + float3(13.0 * float(m_k));
        float3 param_2 = m_q;
        float m_v0 = m_tm_vn(param_2);
        float3 param_3 = m_q + float3(0.3499999940395355224609375, 0.0, 0.0);
        float3 param_4 = m_q + float3(0.0, 0.3499999940395355224609375, 0.0);
        float3 param_5 = m_q + float3(0.0, 0.0, 0.3499999940395355224609375);
        float3 m_g = float3(m_tm_vn(param_3), m_tm_vn(param_4), m_tm_vn(param_5)) - float3(m_v0);
        m_g = transpose(m_rk) * m_g;
        m_g -= (m_n * dot(m_g, m_n));
        m_r_dn -= ((m_g * _17122[m_k]) * m_f);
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
        bool _12918 = m_a.x > m_a.y;
        bool _12926;
        if (_12918)
        {
            _12926 = m_a.x > m_a.z;
        }
        else
        {
            _12926 = _12918;
        }
        int _12927;
        if (_12926)
        {
            _12927 = 0;
        }
        else
        {
            _12927 = (m_a.y > m_a.z) ? 1 : 2;
        }
        int m_ma = _12927;
        bool _12943 = m_a.x < m_a.y;
        bool _12951;
        if (_12943)
        {
            _12951 = m_a.x < m_a.z;
        }
        else
        {
            _12951 = _12943;
        }
        int _12952;
        if (_12951)
        {
            _12952 = 0;
        }
        else
        {
            _12952 = (m_a.y < m_a.z) ? 1 : 2;
        }
        int m_mi = _12952;
        int m_me = (3 - m_mi) - m_ma;
        m_r.m_t0 = _12971[spvSMod(m_ma + 1, 3)];
        m_r.m_b0 = _12971[spvSMod(m_ma + 2, 3)];
        m_r.m_d0 = _12971[m_ma];
        m_r.m_t1 = _12971[spvSMod(m_me + 1, 3)];
        m_r.m_b1 = _12971[spvSMod(m_me + 2, 3)];
        m_r.m_d1 = _12971[m_me];
        m_r.m_uv0 = float2(dot(m_p, m_r.m_t0), dot(m_p, m_r.m_b0)) * m_scale;
        m_r.m_uv1 = float2(dot(m_p, m_r.m_t1), dot(m_p, m_r.m_b1)) * m_scale;
        float2 m_w = float2(m_a[m_ma], m_a[m_me]);
        m_w = fast::clamp((m_w - float2(0.577300012111663818359375)) / float2(0.422699987888336181640625), float2(0.0), float2(1.0));
        m_w = ((m_w * m_w) * m_w) * m_w;
        float m_sw = m_w.x + m_w.y;
        float _13062;
        if (m_sw > 9.9999999600419720025001879548654e-13)
        {
            _13062 = m_w.x / m_sw;
        }
        else
        {
            _13062 = 1.0;
        }
        m_r.m_w0 = _13062;
        float _13074;
        if (m_sw > 9.9999999600419720025001879548654e-13)
        {
            _13074 = m_w.y / m_sw;
        }
        else
        {
            _13074 = 0.0;
        }
        m_r.m_w1 = _13074;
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
    float _13177;
    if (m_pole_lo)
    {
        _13177 = 1.0;
    }
    else
    {
        _13177 = 1.0 - m_wa;
    }
    m_r.m_w0 = (1.0 - m_wu) * _13177;
    float _13187;
    if (m_pole_lo)
    {
        _13187 = 0.0;
    }
    else
    {
        _13187 = (1.0 - m_wu) * m_wa;
    }
    m_r.m_w1 = _13187;
    float _13199;
    if (m_pole_hi)
    {
        _13199 = 1.0;
    }
    else
    {
        _13199 = 1.0 - m_wa;
    }
    m_r.m_w2 = m_wu * _13199;
    float _13209;
    if (m_pole_hi)
    {
        _13209 = 0.0;
    }
    else
    {
        _13209 = m_wu * m_wa;
    }
    m_r.m_w3 = _13209;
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
        bool _12750 = m_w[m_k_1] > 0.0;
        bool _12764;
        if (_12750)
        {
            _12764 = (m_u < (m_c + m_w[m_k_1])) || (m_k_1 == m_last);
        }
        else
        {
            _12764 = _12750;
        }
        if (_12764)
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
    float _15394;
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
        float _15415 = m_tm_drip_1d(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
        _15394 = _15415;
    }
    else
    {
        _15394 = 0.0;
    }
    float m_a = _15394;
    float _15421;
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
        float _15443 = m_tm_drip_1d(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        _15421 = _15443;
    }
    else
    {
        _15421 = 0.0;
    }
    float m_b = _15421;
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
    float4 _18983 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _18983;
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
    float4 _20470 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _20470;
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
        bool _4918 = all(m_uv >= float2(0.0));
        bool _4924;
        if (_4918)
        {
            _4924 = all(m_uv <= float2(1.0));
        }
        else
        {
            _4924 = _4918;
        }
        if (_4924)
        {
            m_mm = m_terrain_climate_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y * 1000.0;
        }
    }
    bool _4937 = m_mm < 0.0;
    bool _4945;
    if (_4937)
    {
        _4945 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0;
    }
    else
    {
        _4945 = _4937;
    }
    if (_4945)
    {
        m_mm = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[0u];
    }
    return m_mm;
}

static inline __attribute__((always_inline))
float m_wc_climate_july(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _5127;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[3u] > 0.0)
    {
        _5127 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[0u] - ((((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[1u] * (m_p.y - ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[2u])) * 0.001000000047497451305389404296875);
    }
    else
    {
        _5127 = 99.0;
    }
    return _5127;
}

static inline __attribute__((always_inline))
float m_wc_climate_bare(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _16072;
    if (m_mm < 0.0)
    {
        _16072 = 0.0;
    }
    else
    {
        _16072 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _16072;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, global_shader_uniforms, material)));
    return 1.0 - ((1.0 - m_dry) * (1.0 - m_cold));
}

static inline __attribute__((always_inline))
float m_tm_climate_bare(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float _16098;
    if (true)
    {
        float3 param = m_p;
        _16098 = m_wc_climate_bare(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    }
    else
    {
        _16098 = 0.0;
    }
    return _16098;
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
    float _23681;
    if (m_mm < 0.0)
    {
        _23681 = 0.0;
    }
    else
    {
        _23681 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _23681;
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
    float _4983;
    if (m_mm < 0.0)
    {
        _4983 = 0.0;
    }
    else
    {
        _4983 = 1.0 - smoothstep(500.0, 1000.0, m_mm);
    }
    return _4983;
}

static inline __attribute__((always_inline))
float m_tm_climate_cured(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float _16108;
    if (true)
    {
        float3 param = m_p;
        _16108 = m_wc_climate_cured(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    }
    else
    {
        _16108 = 0.0;
    }
    return _16108;
}

static inline __attribute__((always_inline))
float3 m_ground_wet_at(thread const float3& m_p_world, thread const float3& m_p_normal, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _6579 = !(!sc_region_off(param, draw_call));
    bool _6586;
    if (!_6579)
    {
        _6586 = m_ts.y < 2;
    }
    else
    {
        _6586 = _6579;
    }
    if (_6586)
    {
        return float3(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    if (abs(m_r.w - 2.5) > 0.00999999977648258209228515625)
    {
        return float3(0.0);
    }
    float4 _6612;
    if (m_ts.x > 1)
    {
        _6612 = m_ground_wet_map.read(uint2(int2(1, m_ts.y - 1)), 0);
    }
    else
    {
        _6612 = float4(0.0);
    }
    float4 m_rf = _6612;
    bool m_far = abs(m_rf.w - 3.5) < 0.00999999977648258209228515625;
    int2 param_1 = m_ts;
    float m_rows = float((m_ts.y - 1) / m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map));
    float2 param_2 = m_p_world.xz;
    float4 param_3 = m_r;
    int param_4 = 0;
    int2 param_5 = m_ts;
    float param_6 = m_rows;
    float4 m_wn = m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float4 _6655;
    if (m_far)
    {
        float2 param_7 = m_p_world.xz;
        float4 param_8 = m_rf;
        int param_9 = 1;
        int2 param_10 = m_ts;
        float param_11 = m_rows;
        _6655 = m_ground_wet_block(param_7, param_8, param_9, param_10, param_11, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    }
    else
    {
        _6655 = float4(0.0);
    }
    float4 m_wf = _6655;
    float3 m_w = float3(mix(m_wf.xy, m_wn.xy, float2(m_wn.w)), m_wn.z * m_wn.w);
    return float3(fast::clamp(m_w.x, 0.0, 1.0) * smoothstep(-0.60000002384185791015625, 0.20000000298023223876953125, m_p_normal.y), smoothstep(0.949999988079071044921875, 1.0, m_w.y) * smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_p_normal.y), fast::clamp(m_w.z, 0.0, 1.0));
}

static inline __attribute__((always_inline))
float m_ground_deform_mud_d(thread const float3& m_p_world, thread const float4& m_d, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float m_worked = fast::max(smoothstep(0.008000000379979610443115234375, 0.02999999932944774627685546875, abs(m_d.x)), smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z))) * (1.0 - m_regrown);
    bool _6731 = m_d.w >= 0.0;
    bool _6737;
    if (_6731)
    {
        _6737 = m_d.w <= 1.0;
    }
    else
    {
        _6737 = _6731;
    }
    float _6738;
    if (_6737)
    {
        _6738 = 1.0 - smoothstep(0.699999988079071044921875, 0.920000016689300537109375, m_d.w);
    }
    else
    {
        _6738 = 0.0;
    }
    float3 param = m_p_world;
    float3 param_1 = float3(0.0, 1.0, 0.0);
    float m_plastic = fast::max(_6738, smoothstep(0.3499999940395355224609375, 0.550000011920928955078125, m_ground_wet_at(param, param_1, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x));
    float _6759;
    if (m_d.w < 0.0)
    {
        _6759 = smoothstep(0.0, 0.0199999995529651641845703125, -m_d.w);
    }
    else
    {
        _6759 = 0.0;
    }
    float m_wallow = _6759;
    float2 param_2 = m_p_world.xz;
    float m_laid = fast::clamp(m_ground_deposit_state(param_2, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x, 0.0, 1.0);
    return fast::clamp(fast::max(m_worked * m_plastic, fast::max(m_wallow, m_laid)), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_ground_deform_mud(thread const float3& m_p_world, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map)
{
    bool _6801;
    if (!true)
    {
        uint param = 1u;
        bool _6791 = !(!sc_region_off(param, draw_call));
        bool _6800;
        if (!_6791)
        {
            _6800 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6800 = _6791;
        }
        _6801 = _6800;
    }
    else
    {
        _6801 = true;
    }
    if (_6801)
    {
        return 0.0;
    }
    float2 param_1 = m_p_world.xz;
    float3 param_2 = m_p_world;
    float4 param_3 = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    return m_ground_deform_mud_d(param_2, param_3, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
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
    float4 _20961 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _20961;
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
    float4 _13392 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _13392;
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
    float4 _20198 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _20198;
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
        float m_f = 1.0 - smoothstep(0.25 * _20370[m_k], 0.60000002384185791015625 * _20370[m_k], m_fp);
        if (m_f <= 0.0)
        {
            break;
        }
        float2 param = (m_p.xz / float2(_20370[m_k])) + float2(17.0 * float(m_k), 5.0 * float(m_k));
        float3 m_v = m_tm_grain_n(param);
        m_dn -= ((float3(m_v.y, 0.0, m_v.z) * _20414[m_k]) * m_f);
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
    bool _16867 = m_p_weight <= 0.0;
    bool _16875;
    if (!_16867)
    {
        _16875 = dot(m_p_wind, m_p_wind) < 0.5;
    }
    else
    {
        _16875 = _16867;
    }
    if (_16875)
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
    float _15139;
    float _15163;
    for (int m_i = -5; m_i <= 5; m_i++)
    {
        float3 m_q = m_p + (m_st * float(m_i));
        if (m_k.x > 0.0)
        {
            float3 param = m_q;
            float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            _15139 = m_tm_cl_offset_nj(param, param_1, param_2);
        }
        else
        {
            _15139 = 0.0;
        }
        float m_oc = _15139;
        if (m_k.y > 0.0)
        {
            float3 param_3 = m_q;
            _15163 = m_tm_bk_offset(param_3);
        }
        else
        {
            _15163 = 0.0;
        }
        float m_ob = _15163;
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
float m_tm_unturned(thread const float3& m_p, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_stand_map)
{
    uint param = 5u;
    bool _21010 = !(!sc_region_off(param, draw_call));
    bool _21020;
    if (!_21010)
    {
        _21020 = ((device float*)&global_shader_uniforms.data[material.m_terrain_stand_rect])[2u] <= 0.0;
    }
    else
    {
        _21020 = _21010;
    }
    if (_21020)
    {
        return 1.0;
    }
    float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_stand_rect].xy) / global_shader_uniforms.data[material.m_terrain_stand_rect].zw;
    bool _21041 = any(m_uv < float2(0.0));
    bool _21048;
    if (!_21041)
    {
        _21048 = any(m_uv > float2(1.0));
    }
    else
    {
        _21048 = _21041;
    }
    if (_21048)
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
    float _21083;
    if (m_ph < 0.2800000011920928955078125)
    {
        _21083 = (((-0.5) * m_ph) * m_ph) + (0.14000000059604644775390625 * m_ph);
    }
    else
    {
        _21083 = (0.1944444477558135986328125 * (((1.0 - m_ph) * (1.0 - m_ph)) - 0.518400013446807861328125)) + (0.14000000059604644775390625 * (m_ph - 0.2800000011920928955078125));
    }
    return _21083;
}

static inline __attribute__((always_inline))
float m_wc_tc_o(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _21115;
    if (m_ph < 0.2800000011920928955078125)
    {
        _21115 = -m_ph;
    }
    else
    {
        _21115 = ((-0.2800000011920928955078125) * (1.0 - m_ph)) / 0.7200000286102294921875;
    }
    return _21115 + 0.14000000059604644775390625;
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
float2 m_tm_terracette(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_terrain_stand_map)
{
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _21519 = (m_share > 0.0) && true;
    bool _21527;
    if (_21519)
    {
        _21527 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _21527 = _21519;
    }
    if (_21527)
    {
        float3 param = m_p;
        float4 param_1 = m_terrain_geology(param, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map);
        m_share *= m_wc_terracette_soil(param_1);
    }
    if (m_share > 0.0)
    {
        float3 param_2 = m_p;
        m_share *= m_tm_unturned(param_2, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_stand_map);
    }
    float2 param_3 = m_grad;
    float param_4 = m_width;
    float m_eta = m_tm_terracette_eta(param_3, param_4);
    float2 _21554;
    if (m_eta > 0.0)
    {
        float3 param_5 = m_p;
        float2 param_6 = m_grad;
        float param_7 = m_width;
        float param_8 = m_share * m_eta;
        _21554 = m_wc_terracette_step(param_5, param_6, param_7, param_8);
    }
    else
    {
        _21554 = float2(0.0);
    }
    return _21554;
}

static inline __attribute__((always_inline))
float m_tm_terracette_var(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_terrain_stand_map)
{
    float2 param = m_grad;
    float param_1 = m_width;
    float m_eta = m_tm_terracette_eta(param, param_1);
    bool _21579 = m_eta >= 1.0;
    bool _21588;
    if (!_21579)
    {
        _21588 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] <= 0.0;
    }
    else
    {
        _21588 = _21579;
    }
    if (_21588)
    {
        return 0.0;
    }
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _21604;
    if (true)
    {
        _21604 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _21604 = true;
    }
    if (_21604)
    {
        float3 param_2 = m_p;
        float4 param_3 = m_terrain_geology(param_2, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_dune_cover_map, m_terrain_geology_map);
        m_share *= m_wc_terracette_soil(param_3);
    }
    float3 param_4 = m_p;
    m_share *= m_tm_unturned(param_4, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_stand_map);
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
    float _15504;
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
            _15504 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _15504 = 0.0;
        }
        m_wb[m_i] = _15504;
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
            bool _15568 = m_fu0 < (m_acc + m_th);
            bool _15576;
            if (!_15568)
            {
                _15576 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _15576 = _15568;
            }
            if (_15576)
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
    int _15597;
    if ((m_bi + 1) < m_nb)
    {
        _15597 = m_bed + 1;
    }
    else
    {
        _15597 = (m_unit + 1) * 8;
    }
    int m_bed_up = _15597;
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
    float _23711;
    if (m_mm < 0.0)
    {
        _23711 = 0.0;
    }
    else
    {
        _23711 = 1.0 - smoothstep(180.0, 400.0, m_mm);
    }
    return _23711;
}

static inline __attribute__((always_inline))
float m_wc_cliff_above_foot(thread const float3& m_p, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_cliff_foot_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_rect])[2u] > 0.0)
    {
        float2 m_v_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_cliff_rect].xy) / global_shader_uniforms.data[material.m_terrain_cliff_rect].zw;
        bool _23208 = all(m_v_uv > float2(0.0199999995529651641845703125));
        bool _23215;
        if (_23208)
        {
            _23215 = all(m_v_uv < float2(0.980000019073486328125));
        }
        else
        {
            _23215 = _23208;
        }
        if (_23215)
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
    float _23414;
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
        float _23435 = m_wc_drip_1d(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
        _23414 = _23435;
    }
    else
    {
        _23414 = 0.0;
    }
    float m_a = _23414;
    float _23441;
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
        float _23463 = m_wc_drip_1d(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        _23441 = _23463;
    }
    else
    {
        _23441 = 0.0;
    }
    float m_b = _23441;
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
    float4 _20146;
    if (m_far > 0.0)
    {
        float2 param_9 = m_q;
        float param_10 = m_w3;
        float param_11 = m_shift;
        _20146 = mix(m_r, float4(0.550000011920928955078125 * m_tm_ros_dens(param_9, param_10, param_11), m_yellow_bias * 0.60000002384185791015625, 0.0, 1.0), float4(m_far));
    }
    else
    {
        _20146 = m_r;
    }
    return _20146;
}

static inline __attribute__((always_inline))
float m_td_ease_out(thread const float& m_t)
{
    float m_v = 1.0 - fast::clamp(m_t, 0.0, 1.0);
    return 1.0 - (m_v * m_v);
}

static inline __attribute__((always_inline))
uint m_td_hash(thread const uint& m_x, thread const uint& m_z, thread const uint& m_s)
{
    uint m_h = ((m_x * 2376512323u) ^ (m_z * 3625334849u)) ^ (m_s * 3407524639u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return m_h;
}

static inline __attribute__((always_inline))
float2 m_td_gradient(thread const float2& m_p, thread const float& m_h, thread const float2& m_g, thread const int& m_octaves, thread const float& m_footprint, thread const float& m_lambda0)
{
    float2 m_r = float2(0.0);
    float m_slope = length(m_g);
    if (m_slope < 9.9999999747524270787835121154785e-07)
    {
        return m_r;
    }
    float2 m_st = (m_g / float2(m_slope)) * 0.60000002384185791015625;
    float m_fade = (fast::clamp((m_h - 0.0) / 1.39699995517730712890625, 0.0, 1.0) * 2.0) - 1.0;
    float param = m_slope / 0.5;
    float m_mask = m_td_ease_out(param);
    float m_lambda = m_lambda0;
    float2 m_fd = float2(0.0);
    float2 m_md = float2(0.0);
    float2 _11785;
    float _11861;
    float _11922;
    for (int m_o = 0; m_o < m_octaves; m_o++)
    {
        float m_sl = length(m_st);
        if (m_sl < 9.9999999747524270787835121154785e-07)
        {
            break;
        }
        float2 m_t = float2(-m_st.y, m_st.x) / float2(m_sl);
        float2 m_f = m_p / float2(m_lambda);
        float2 m_fi = floor(m_f);
        float m_c = 0.0;
        float m_s = 0.0;
        float m_ws = 0.0;
        float2 m_dc = float2(0.0);
        float2 m_ds = float2(0.0);
        float2 m_dw = float2(0.0);
        uint m_oseed = 1876024756u + (uint(4 + m_o) * 2654435769u);
        for (int m_j = -2; m_j <= 2; m_j++)
        {
            for (int m_i = -2; m_i <= 2; m_i++)
            {
                float2 m_cell = m_fi + float2(float(m_i), float(m_j));
                uint param_1 = uint(int(m_cell.x));
                uint param_2 = uint(int(m_cell.y));
                uint param_3 = m_oseed;
                uint m_hs = m_td_hash(param_1, param_2, param_3);
                float2 m_piv = m_cell + (float2(float(m_hs & 65535u), float(m_hs >> 16u)) / float2(65536.0));
                float2 m_d = m_f - m_piv;
                float m_w1 = 1.0 - (dot(m_d, m_d) / 2.25);
                if (m_w1 <= 0.0)
                {
                    continue;
                }
                float m_w = (m_w1 * m_w1) * m_w1;
                float2 m_gw = ((m_d * (-2.0)) / float2(2.25)) * ((3.0 * m_w1) * m_w1);
                float m_ph = dot(m_d, m_t) * 6.283185482025146484375;
                float m_cp = cos(m_ph);
                float m_sp = sin(m_ph);
                m_c += (m_w * m_cp);
                m_s += (m_w * m_sp);
                m_ws += m_w;
                m_dc += ((m_gw * m_cp) - (m_t * ((m_w * m_sp) * 6.283185482025146484375)));
                m_ds += ((m_gw * m_sp) + (m_t * ((m_w * m_cp) * 6.283185482025146484375)));
                m_dw += m_gw;
            }
        }
        if (m_ws <= 0.0)
        {
            break;
        }
        m_c /= m_ws;
        m_s /= m_ws;
        m_dc = ((m_dc / float2(m_ws)) - ((m_dw * m_c) / float2(m_ws))) / float2(m_lambda);
        m_ds = ((m_ds / float2(m_ws)) - ((m_dw * m_s) / float2(m_ws))) / float2(m_lambda);
        float m_len = sqrt((m_c * m_c) + (m_s * m_s));
        float m_hm = fast::clamp(0.5 + ((m_len - 0.5) / 0.300000011920928955078125), 0.0, 1.0);
        float m_den = mix(0.5, m_len, m_hm) + ((0.1500000059604644775390625 * m_hm) * (1.0 - m_hm));
        if (m_len > 9.9999999747524270787835121154785e-07)
        {
            _11785 = ((m_dc * m_c) + (m_ds * m_s)) / float2(m_len);
        }
        else
        {
            _11785 = float2(0.0);
        }
        float2 m_dl = _11785;
        m_dc = (m_dc - (((m_dl * m_c) * m_hm) / float2(m_den))) / float2(m_den);
        m_ds = (m_ds - (((m_dl * m_s) * m_hm) / float2(m_den))) / float2(m_den);
        m_c /= m_den;
        m_s /= m_den;
        float m_raw = m_c * 0.5;
        float m_faded = m_fade + ((m_raw - m_fade) * m_mask);
        m_fd = ((m_fd * (1.0 - m_mask)) + (m_dc * (m_mask * 0.5))) + (m_md * (m_raw - m_fade));
        if (m_footprint > 0.0)
        {
            _11861 = fast::clamp(2.0 - ((8.0 * m_footprint) / m_lambda), 0.0, 1.0);
        }
        else
        {
            _11861 = 1.0;
        }
        float m_aa = _11861;
        m_aa *= smoothstep(1.5, 4.0, m_lambda);
        m_r += ((((m_fd * m_aa) * 0.07999999821186065673828125) / float2(0.5)) * m_lambda);
        m_fade = m_faded;
        float m_m0 = fast::clamp(m_mask, 0.0, 1.0);
        float m_reach = 1.0 - powr(1.0 - m_m0, 1.0);
        float m_dreach = 1.0 * powr(fast::max(1.0 - m_m0, 0.0), 0.0);
        float m_sq = sqrt((m_s * m_s) + 0.022500000894069671630859375);
        float m_sgn = m_s / m_sq;
        float m_as = m_sq - 0.1500000059604644775390625;
        float param_4 = m_as;
        float m_e = m_td_ease_out(param_4);
        if (m_as < 1.0)
        {
            _11922 = (2.0 * (1.0 - m_as)) * m_sgn;
        }
        else
        {
            _11922 = 0.0;
        }
        float m_de = _11922;
        m_md = ((m_md * m_dreach) * m_e) + (m_ds * (m_reach * m_de));
        m_mask = m_reach * m_e;
        m_st += (m_t * (((-m_sgn) * 0.07999999821186065673828125) * 6.283185482025146484375));
        m_lambda /= 2.0;
    }
    return m_r;
}

static inline __attribute__((always_inline))
float2 m_terrain_detail_gradient(thread const float2& m_p, thread const float& m_h, thread const float2& m_g, thread const int& m_octaves, thread const float& m_footprint)
{
    float2 param = m_p;
    float param_1 = m_h;
    float2 param_2 = m_g;
    int param_3 = m_octaves;
    float param_4 = m_footprint;
    float param_5 = 8.0;
    return m_td_gradient(param, param_1, param_2, param_3, param_4, param_5);
}

static inline __attribute__((always_inline))
float3 m_terrain_detail_normal(thread const float3& m_world_pos, thread const float3& m_world_normal, thread const int& m_octaves, thread const float& m_footprint, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_detail_keep_map, texture2d<float> m_terrain_ice_flow)
{
    float m_face = smoothstep(0.3499999940395355224609375, 0.550000011920928955078125, m_world_normal.y);
    float2 m_size = float2(int2(m_terrain_detail_keep_map.get_width(), m_terrain_detail_keep_map.get_height()));
    float2 m_u = fast::clamp((m_world_pos.xz - float2(-256.0)) / float2(512.0), float2(0.0), float2(1.0));
    float m_keep = fast::clamp(m_terrain_detail_keep_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_u * (m_size - float2(1.0))) + float2(0.5)) / m_size), level(0.0)).x, 0.0, 1.0);
    float m_wall = ((1.0 - m_face) * m_keep) * smoothstep(0.02999999932944774627685546875, 0.25, m_footprint);
    float3 m_wall_n = m_world_normal;
    if (m_wall > 0.0)
    {
        float2 m_an = m_world_normal.xz * m_world_normal.xz;
        m_an *= m_an;
        m_an /= float2(fast::max(m_an.x + m_an.y, 9.9999999747524270787835121154785e-07));
        float3 m_dn = float3(0.0);
        float _12059;
        float2 _12076;
        float3 _12118;
        for (int m_a = 0; m_a < 2; m_a++)
        {
            if (m_a == 0)
            {
                _12059 = m_an.x;
            }
            else
            {
                _12059 = m_an.y;
            }
            float m_wa = _12059;
            if (m_wa < 0.0199999995529651641845703125)
            {
                continue;
            }
            if (m_a == 0)
            {
                _12076 = float2(m_world_pos.z, m_world_pos.y);
            }
            else
            {
                _12076 = float2(m_world_pos.x, m_world_pos.y);
            }
            float2 m_q = _12076;
            float2 param = m_q;
            float param_1 = m_world_pos.y;
            float2 param_2 = float2(0.0, 1.0);
            int param_3 = m_octaves + 5;
            float param_4 = m_footprint;
            float param_5 = 256.0;
            float2 m_d = m_td_gradient(param, param_1, param_2, param_3, param_4, param_5);
            m_d *= rsqrt(1.0 + (dot(m_d, m_d) / 0.122500002384185791015625));
            if (m_a == 0)
            {
                _12118 = float3(0.0, -m_d.y, -m_d.x);
            }
            else
            {
                _12118 = float3(-m_d.x, -m_d.y, 0.0);
            }
            m_dn += (_12118 * m_wa);
        }
        m_wall_n = fast::normalize(m_world_normal + (m_dn * m_wall));
    }
    if ((m_face <= 0.0) || (m_keep <= 0.0))
    {
        return m_wall_n;
    }
    float2 m_g = (-m_world_normal.xz) / float2(fast::max(m_world_normal.y, 0.001000000047497451305389404296875));
    float2 param_6 = m_world_pos.xz;
    float param_7 = m_world_pos.y;
    float2 param_8 = m_g;
    int param_9 = m_octaves;
    float param_10 = m_footprint;
    float2 m_d_1 = m_terrain_detail_gradient(param_6, param_7, param_8, param_9, param_10) * (m_face * m_keep);
    m_d_1 *= rsqrt(1.0 + (dot(m_d_1, m_d_1) / 0.122500002384185791015625));
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_ice_flow_rect])[2u] > 0.0)
    {
        float2 m_iu = fast::clamp((m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_ice_flow_rect].xy) / global_shader_uniforms.data[material.m_terrain_ice_flow_rect].zw, float2(0.0), float2(1.0));
        float2 m_isz = float2(int2(m_terrain_ice_flow.get_width(), m_terrain_ice_flow.get_height()));
        float4 m_ice = m_terrain_ice_flow.sample(SAMPLER_LINEAR_REPEAT, (((m_iu * (m_isz - float2(1.0))) + float2(0.5)) / m_isz), level(0.0));
        float m_wear = m_ice.z;
        float2 m_f = (m_ice.xy * 2.0) - float2(1.0);
        float m_fl = length(m_f);
        if ((m_wear > 0.0) && (m_fl > 0.100000001490116119384765625))
        {
            m_f /= float2(m_fl);
            float m_a_1 = dot(m_d_1, m_f);
            float _12270;
            if (m_a_1 > 0.0)
            {
                _12270 = m_a_1 * (1.0 - (0.699999988079071044921875 * m_wear));
            }
            else
            {
                _12270 = m_a_1 * (1.0 + (0.800000011920928955078125 * m_wear));
            }
            float m_a2 = _12270;
            m_d_1 += (m_f * (m_a2 - m_a_1));
            float2 m_fp = float2(-m_f.y, m_f.x);
            float m_sl = 0.3499999940395355224609375;
            float _12303;
            if (m_footprint > 0.0)
            {
                _12303 = fast::clamp(2.0 - ((8.0 * m_footprint) / m_sl), 0.0, 1.0);
            }
            else
            {
                _12303 = 1.0;
            }
            float m_aa = _12303;
            float m_ph = ((dot(m_world_pos.xz, m_fp) * 6.283185482025146484375) / m_sl) + (3.0 * sin(dot(m_world_pos.xz, m_f) * 0.699999988079071044921875));
            m_d_1 += (m_fp * (((((0.0599999986588954925537109375 * m_wear) * m_aa) * m_face) * m_keep) * cos(m_ph)));
        }
    }
    float3 m_flat_n = fast::normalize(float3(-(m_g.x + m_d_1.x), 1.0, -(m_g.y + m_d_1.y)));
    float3 _12362;
    if (m_face < 1.0)
    {
        _12362 = fast::normalize((m_flat_n + m_wall_n) - m_world_normal);
    }
    else
    {
        _12362 = m_flat_n;
    }
    return _12362;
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
    float4x4 _1481 = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3x3 inv_view = float3x3(_1481[0].xyz, _1481[1].xyz, _1481[2].xyz);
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
    float4 _17868;
    if (m_n1)
    {
        _17868 = m_a;
    }
    else
    {
        _17868 = m_n2 ? m_c2 : m_b;
    }
    m_b = _17868;
    float _17879;
    if (m_n1)
    {
        _17879 = m_da;
    }
    else
    {
        float _17885;
        if (m_n2)
        {
            _17885 = m_dd.z;
        }
        else
        {
            _17885 = m_db;
        }
        _17879 = _17885;
    }
    m_db = _17879;
    m_a = m_n1 ? m_c2 : m_a;
    m_da = fast::min(m_da, m_dd.z);
    m_n1 = m_dd.w < m_da;
    m_n2 = m_dd.w < m_db;
    float4 _17911;
    if (m_n1)
    {
        _17911 = m_a;
    }
    else
    {
        _17911 = m_n2 ? m_c3 : m_b;
    }
    m_b = _17911;
    float _17922;
    if (m_n1)
    {
        _17922 = m_da;
    }
    else
    {
        float _17928;
        if (m_n2)
        {
            _17928 = m_dd.w;
        }
        else
        {
            _17928 = m_db;
        }
        _17922 = _17928;
    }
    m_db = _17922;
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
    float _17958 = m_tm_rd_near_pick(param, param_1, param_2, param_3);
    m_a = param_2;
    m_b = param_3;
    if (_17958 < 0.0)
    {
        float3 param_4 = m_q;
        m_n = m_tm_rd_near(param_4);
        m_TmRdNear param_5 = m_n;
        float3 param_6 = m_q;
        float4 param_7;
        float4 param_8;
        float _17973 = m_tm_rd_near_pick(param_5, param_6, param_7, param_8);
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
    float _18290;
    float _18307;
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
    float _18473;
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
                _18290 = (m_t_max * ((float(m_i) - 1.0) + m_j)) / float(m_steps - 1);
            }
            else
            {
                if (m_mode == 1)
                {
                    _18307 = 0.5 * (m_t0 + m_t1);
                }
                else
                {
                    _18307 = fast::min((((float(m_i) - m_off) + 0.5) * m_st) / m_latl, m_t_max);
                }
                _18290 = _18307;
            }
            float m_t = _18290;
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
            float _18403 = m_tm_rd_near_pick(param_12, param_13, param_14, param_15);
            m_a = param_14;
            m_b = param_15;
            if ((_18403 < 0.0) && (m_m > 0))
            {
                break;
            }
            float4 param_16 = m_a;
            float4 param_17 = m_b;
            float param_18 = 0.550000011920928955078125;
            float param_19 = m_side;
            float _18423 = m_tm_rd_stone1(param_16, param_17, param_18, param_19, param_20);
            float m_se = param_20;
            float m_top = _18423;
            if ((m_se <= 0.0500000007450580596923828125) && (m_kc > 0.0))
            {
                float3 param_21 = m_q;
                m_TmRdNear param_22 = m_chip;
                float3 param_23 = m_tm_rd_chip_cells(param_21);
                float _18440 = m_tm_rd_near_pick(param_22, param_23, param_24, param_25);
                m_a = param_24;
                m_b = param_25;
                if ((_18440 < 0.0) && (m_m > 0))
                {
                    break;
                }
                float4 param_26 = m_a;
                float4 param_27 = m_b;
                float param_28 = 0.60000002384185791015625;
                float param_29 = m_side;
                float _18461 = m_tm_rd_stone1(param_26, param_27, param_28, param_29, param_30);
                m_se = param_30;
                m_top = fast::max(m_top, (0.449999988079071044921875 * m_kc) * _18461);
            }
            float m_s = m_h * (1.0 - m_top);
            if (m_mode == 2)
            {
                _18473 = m_depth - (m_t * m_up);
            }
            else
            {
                _18473 = m_t * m_down;
            }
            float m_d = _18473;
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
            bool _18591 = (dot(m_l, m_l) < 0.5) || (m_up <= 0.0199999995529651641845703125);
            bool _18597;
            if (!_18591)
            {
                _18597 = m_depth <= 9.9999997473787516355514526367188e-05;
            }
            else
            {
                _18597 = _18591;
            }
            if (_18597 || (m_latl < 0.001000000047497451305389404296875))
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
    float _18714 = m_tm_rd_stone1(param_5, param_6, param_7, param_8, param_9);
    m_se = param_9;
    float m_top = _18714;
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
    float _18749 = m_tm_rd_stone1(param_15, param_16, param_17, param_18, param_19);
    float m_se2 = param_19;
    float m_small = (0.449999988079071044921875 * m_kc) * _18749;
    float _18755;
    if (m_small > m_top)
    {
        _18755 = m_a.w;
    }
    else
    {
        _18755 = m_id;
    }
    m_id = _18755;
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
            float _19565 = m_tm_rd_stone(param_27, param_28, param_29, param_30, param_31, param_32, param_33, material);
            m_big = param_30;
            m_chip = param_31;
            m_id = param_32;
            m_se = param_33;
            m_stone = m_blocks * _19565;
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
    float3 _19765;
    float3 _19771;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        if (m_i == 1)
        {
            _19765 = float3(1.0, 0.0, 0.0);
        }
        else
        {
            if (m_i == 2)
            {
                _19771 = float3(0.0, 1.0, 0.0);
            }
            else
            {
                _19771 = (m_i == 3) ? float3(0.0, 0.0, 1.0) : float3(0.0);
            }
            _19765 = _19771;
        }
        float3 m_o = _19765;
        float3 param = m_p + (m_o * m_e);
        float param_1 = m_face;
        float param_2 = m_scree;
        float param_3 = m_blocks;
        float3 param_4 = m_dx;
        float3 param_5 = m_dy;
        m_TmRdNear param_6 = m_face_n;
        m_TmRdNear param_7 = m_big;
        m_TmRdNear param_8 = m_chip;
        float2 _19803 = m_tm_rd_height(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, material);
        m_face_n = param_6;
        m_big = param_7;
        m_chip = param_8;
        float2 m_hh = _19803;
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
    float _18801 = m_tm_rd_stone(param_4, param_5, param_6, param_7, param_8, param_9, param_10, material);
    m_big = param_7;
    m_chip = param_8;
    float m_hid = param_9;
    float m_se = param_10;
    float m_st = _18801;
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
    float _13654 = m_tm_cl_rise(param, param_1, param_2, param_3);
    float3 m_lt = param_3;
    float m_rise = _13654;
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
        float _15713;
        if (m_fl < 1.0)
        {
            float3 param = m_p * 0.699999988079071044921875;
            _15713 = 0.5 * (m_tm_cl_noise(param) - 0.5);
        }
        else
        {
            _15713 = 0.0;
        }
        float m_even = _15713;
        float _15727;
        if (m_fl > 0.0)
        {
            float3 param_1 = float3(m_p.x, m_p.y * 0.25, m_p.z) * 0.699999988079071044921875;
            _15727 = 0.5 * (m_tm_cl_noise(param_1) - 0.5);
        }
        else
        {
            _15727 = 0.0;
        }
        float m_drawn = _15727;
        m_o = m_k.x * mix(m_even, m_drawn, m_fl);
    }
    float _15756;
    if (m_k.y > 0.0)
    {
        float3 param_2 = m_p;
        _15756 = m_k.y * m_tm_bk_offset(param_2);
    }
    else
    {
        _15756 = 0.0;
    }
    float _15771;
    if (m_k.z > 0.0)
    {
        float3 param_3 = m_p;
        float param_4 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _15771 = m_k.z * m_tm_cl_joints(param_3, param_4);
    }
    else
    {
        _15771 = 0.0;
    }
    return (m_o + _15756) + _15771;
}

static inline __attribute__((always_inline))
float m_tm_cl_shadow(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k, thread const float3& m_l, thread const float& m_e, thread const float& m_j, thread const bool& m_hz, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 param = m_nb;
    float3 param_1 = m_m;
    float3 param_2 = m_l;
    float3 param_3;
    float _15808 = m_tm_cl_rise(param, param_1, param_2, param_3);
    float3 m_lt = param_3;
    float m_rise = _15808;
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
    float _15891;
    bool _15920;
    float _15958;
    int param_7;
    bool _15990;
    for (int m_i = -1; m_i < m_steps; m_i++)
    {
        float m_u = (float(m_i) + m_j) / float(m_steps);
        if (m_i < 0)
        {
            _15891 = 0.0;
        }
        else
        {
            _15891 = fast::max((m_t_max * m_u) * m_u, 2.0 * m_e);
        }
        float m_t = _15891;
        float m_s = m_o0 + (m_rise * m_t);
        float m_w = fast::max(m_t * 0.009300000034272670745849609375, m_e);
        bool _15916 = m_i >= 0;
        bool _15944;
        if (_15916)
        {
            if (m_hz)
            {
                _15920 = (m_top - m_o0) <= (m_hs * m_t);
            }
            else
            {
                bool _15932 = m_vis <= 0.0;
                bool _15942;
                if (!_15932)
                {
                    _15942 = (m_s - m_top) >= (0.5 * m_w);
                }
                else
                {
                    _15942 = _15932;
                }
                _15920 = _15942;
            }
            _15944 = _15920;
        }
        else
        {
            _15944 = _15916;
        }
        if (_15944)
        {
            break;
        }
        float3 m_a = m_p + (m_lt * m_t);
        if (m_k.x > 0.0)
        {
            float3 param_4 = m_a;
            float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_6 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            float _15979 = m_tm_cl_beds(param_4, param_5, param_6, param_7);
            int m_bed = param_7;
            _15958 = m_k.x * _15979;
        }
        else
        {
            _15958 = 0.0;
        }
        float m_o = _15958;
        bool _15985 = m_i < 0;
        bool _16012;
        if (!_15985)
        {
            if (m_hz)
            {
                _15990 = ((m_o + m_rest) - m_o0) > (m_hs * m_t);
            }
            else
            {
                _15990 = ((m_s - m_o) - m_rest) < (0.5 * m_w);
            }
            _16012 = _15990;
        }
        else
        {
            _16012 = _15985;
        }
        if (_16012)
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
    float _16052;
    if (m_hz)
    {
        _16052 = atan(m_hs / m_run) / 1.5707962512969970703125;
    }
    else
    {
        _16052 = m_vis;
    }
    return _16052;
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
    float _16481;
    float _16493;
    for (int m_j = 0; m_j < 2; m_j++)
    {
        for (int m_i = 0; m_i < 2; m_i++)
        {
            int2 m_q = clamp(int2(m_b) + int2(m_i, m_j), int2(0), m_sz - int2(1));
            float4 m_s = m_m.read(uint2(m_q), 0);
            if (m_i == 0)
            {
                _16481 = 1.0 - m_f.x;
            }
            else
            {
                _16481 = m_f.x;
            }
            if (m_j == 0)
            {
                _16493 = 1.0 - m_f.y;
            }
            else
            {
                _16493 = m_f.y;
            }
            float m_wb = (_16481 * _16493) * (((m_s.x + m_s.y) + m_s.z) + 0.001000000047497451305389404296875);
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
    float3 _16602;
    if (m_wn < 1.0)
    {
        float2 param = m_uf;
        _16602 = m_tm_gc_type_color(m_tm_gc_far, param, material, SAMPLER_LINEAR_CLAMP);
    }
    else
    {
        _16602 = float3(0.0);
    }
    m_stone = _16602;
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
float2 m_forest_floor_at(thread const float3& m_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_forest_floor_map)
{
    uint param = 4u;
    bool _2834 = !(!sc_region_off(param, draw_call));
    bool _2844;
    if (!_2834)
    {
        _2844 = ((device float*)&global_shader_uniforms.data[material.m_forest_floor_rect])[2u] <= 0.0;
    }
    else
    {
        _2844 = _2834;
    }
    if (_2844)
    {
        return float2(0.0);
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_forest_floor_rect].xy) / global_shader_uniforms.data[material.m_forest_floor_rect].zw;
    bool _2865 = any(m_uv < float2(0.0));
    bool _2872;
    if (!_2865)
    {
        _2872 = any(m_uv > float2(1.0));
    }
    else
    {
        _2872 = _2865;
    }
    if (_2872)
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
    float2 _2803 = m_ff_hash2(param);
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 _2808 = m_ff_hash2(param_1);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 _2816 = m_ff_hash2(param_2);
    float2 param_3 = m_i + float2(1.0);
    float2 _2821 = m_ff_hash2(param_3);
    return mix(mix(_2803.x, _2808.x, m_f.x), mix(_2816.x, _2821.x, m_f.x), m_f.y);
}

static inline __attribute__((always_inline))
float4 m_ff_leaf_layer(thread const float2& m_xz, thread const float& m_s, thread const float& m_seed)
{
    float2 m_p = (m_xz / float2(m_s)) + float2(m_seed);
    float2 m_cell = floor(m_p);
    float m_best = -1.0;
    float4 m_col = float4(0.0);
    float3 _3041;
    float3 _3051;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            float2 param = m_c;
            float2 _2943 = m_ff_hash2(param);
            float2 m_h = _2943;
            float2 param_1 = m_c + float2(17.3099994659423828125);
            float2 _2950 = m_ff_hash2(param_1);
            float2 m_h2 = _2950;
            float2 m_centre = (m_c + float2(0.1500000059604644775390625)) + (m_h * 0.699999988079071044921875);
            float m_ang = m_h.y * 6.283199787139892578125;
            float2 m_dir = float2(cos(m_ang), sin(m_ang));
            float2 m_q = m_p - m_centre;
            float m_len = 0.550000011920928955078125 + (0.4000000059604644775390625 * m_h2.x);
            float m_u = dot(m_q, m_dir) / m_len;
            float m_v = dot(m_q, float2(-m_dir.y, m_dir.x)) / (m_len * 0.60000002384185791015625);
            float m_wdt = ((1.0 - (m_u * m_u)) * (1.0 - (0.3499999940395355224609375 * m_u))) * (0.699999988079071044921875 + (0.300000011920928955078125 * m_h2.y));
            float m_inside = m_wdt - (m_v * m_v);
            bool _3016 = m_inside > 0.0;
            bool _3023;
            if (_3016)
            {
                _3023 = m_h2.y > m_best;
            }
            else
            {
                _3023 = _3016;
            }
            if (_3023)
            {
                m_best = m_h2.y;
                float m_k = fract((m_h.x * 7.13000011444091796875) + (m_h2.x * 3.7000000476837158203125));
                if (m_k < 0.550000011920928955078125)
                {
                    _3041 = float3(0.23999999463558197021484375, 0.115000002086162567138671875, 0.04500000178813934326171875);
                }
                else
                {
                    if (m_k < 0.800000011920928955078125)
                    {
                        _3051 = float3(0.1500000059604644775390625, 0.07999999821186065673828125, 0.037000000476837158203125);
                    }
                    else
                    {
                        _3051 = (m_k < 0.920000016689300537109375) ? float3(0.300000011920928955078125, 0.189999997615814208984375, 0.100000001490116119384765625) : float3(0.1500000059604644775390625, 0.119999997317790985107421875, 0.085000000894069671630859375);
                    }
                    _3041 = _3051;
                }
                float3 m_c0 = _3041;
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
    float3 _3235;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            for (int m_n = 0; m_n < 2; m_n++)
            {
                float2 param = m_c + float2(float(m_n) * 31.700000762939453125);
                float2 _3163 = m_ff_hash2(param);
                float2 m_h = _3163;
                float2 param_1 = (m_c + float2(float(m_n) * 31.700000762939453125)) + float2(5.099999904632568359375);
                float2 _3175 = m_ff_hash2(param_1);
                float2 m_h2 = _3175;
                float2 m_q = m_p - (m_c + m_h);
                float m_ang = m_h2.x * 6.283199787139892578125;
                float2 m_dir = float2(cos(m_ang), sin(m_ang));
                float m_u = dot(m_q, m_dir);
                float m_v = dot(m_q, float2(-m_dir.y, m_dir.x));
                float m_half_len = 0.800000011920928955078125 + (0.60000002384185791015625 * m_h2.y);
                bool _3213 = abs(m_u) < m_half_len;
                bool _3219;
                if (_3213)
                {
                    _3219 = abs(m_v) < 0.07999999821186065673828125;
                }
                else
                {
                    _3219 = _3213;
                }
                if (_3219)
                {
                    float m_k = fract((m_h.x * 5.30000019073486328125) + (m_h2.y * 2.099999904632568359375));
                    if (m_k < 0.5)
                    {
                        _3235 = float3(0.2700000107288360595703125, 0.119999997317790985107421875, 0.039999999105930328369140625);
                    }
                    else
                    {
                        _3235 = (m_k < 0.800000011920928955078125) ? float3(0.1599999964237213134765625, 0.0900000035762786865234375, 0.04500000178813934326171875) : float3(0.3400000035762786865234375, 0.25, 0.14000000059604644775390625);
                    }
                    float3 m_c0 = _3235;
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
        float4 _3364;
        if (m_f0 < 1.0)
        {
            float2 param_2 = m_xz;
            float param_3 = 0.0599999986588954925537109375;
            float param_4 = 0.0;
            _3364 = m_ff_leaf_layer(param_2, param_3, param_4);
        }
        else
        {
            _3364 = float4(0.0);
        }
        float3 param_5 = m_leaves;
        float4 param_6 = _3364;
        float3 param_7 = m_mean;
        float param_8 = 0.85000002384185791015625;
        float param_9 = m_f0;
        m_leaves = m_ff_layer_blend(param_5, param_6, param_7, param_8, param_9);
        float4 _3385;
        if (m_f1 < 1.0)
        {
            float2 param_10 = m_xz;
            float param_11 = 0.04500000178813934326171875;
            float param_12 = 41.0;
            _3385 = m_ff_leaf_layer(param_10, param_11, param_12);
        }
        else
        {
            _3385 = float4(0.0);
        }
        float3 param_13 = m_leaves;
        float4 param_14 = _3385;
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
        float4 _3485;
        if (m_f < 1.0)
        {
            float2 param_27 = m_xz;
            float param_28 = 0.02500000037252902984619140625;
            float param_29 = 7.0;
            _3485 = m_ff_needle_layer(param_27, param_28, param_29);
        }
        else
        {
            _3485 = float4(0.0);
        }
        float3 param_30 = m_duff;
        float4 param_31 = _3485;
        float3 param_32 = float3(0.17000000178813934326171875, 0.085000000894069671630859375, 0.0350000001490116119384765625);
        float param_33 = 0.75;
        float param_34 = m_f;
        m_duff = m_ff_layer_blend(param_30, param_31, param_32, param_33, param_34);
        float4 _3509;
        if (m_f < 1.0)
        {
            float2 param_35 = m_xz;
            float param_36 = 0.01899999938905239105224609375;
            float param_37 = 23.0;
            _3509 = m_ff_needle_layer(param_35, param_36, param_37);
        }
        else
        {
            _3509 = float4(0.0);
        }
        float3 param_38 = m_duff;
        float4 param_39 = _3509;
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
        float _3617;
        if (((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[2u] > 0.0)
        {
            float2 param_55 = (m_xz * 0.0900000035762786865234375) + float2(31.0);
            float param_56 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[2u];
            float2 param_57 = m_xz;
            float param_58 = m_ff_noise(param_55);
            _3617 = m_ff_scan(m_forest_scan_moss, param_56, param_57, param_58, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT);
        }
        else
        {
            float2 param_59 = m_xz * 23.0;
            _3617 = 0.699999988079071044921875 + (0.5 * m_ff_noise(param_59));
        }
        m_moss_c *= _3617;
        m_duff = mix(m_duff, m_moss_c, float3(m_moss * 0.85000002384185791015625));
        m_c = mix(m_c, m_duff, float3(m_needle));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float3 m_forest_floor(thread const float3& m_world_pos, thread const float3& m_albedo, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_forest_floor_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss)
{
    float3 param = m_world_pos;
    float2 m_f = m_forest_floor_at(param, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_forest_floor_map);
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
float m_crop_ground_field(thread const float3& m_world_pos, thread float4& m_r_look, thread float4& m_r_drill, thread float& m_r_wheel, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT)
{
    m_r_look = float4(0.0);
    m_r_drill = float4(0.0);
    m_r_wheel = 0.0;
    uint param = 4u;
    bool _1804 = !(!sc_region_off(param, draw_call));
    bool _1813;
    if (!_1804)
    {
        _1813 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _1813 = _1804;
    }
    if (_1813)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    bool _1836 = any(m_uv < float2(0.0));
    bool _1843;
    if (!_1836)
    {
        _1843 = any(m_uv >= float2(1.0));
    }
    else
    {
        _1843 = _1836;
    }
    if (_1843)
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
float m_crop_ground_field_slot(thread const float3& m_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT)
{
    uint param = 4u;
    bool _1903 = !(!sc_region_off(param, draw_call));
    bool _1912;
    if (!_1903)
    {
        _1912 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _1912 = _1903;
    }
    if (_1912)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    bool _1933 = any(m_uv < float2(0.0));
    bool _1940;
    if (!_1933)
    {
        _1940 = any(m_uv >= float2(1.0));
    }
    else
    {
        _1940 = _1933;
    }
    if (_1940)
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
float3 m_crop_ground(thread const float3& m_world_pos, thread const float3& m_albedo, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT)
{
    float3 param = m_world_pos;
    float4 param_1;
    float4 param_2;
    float param_3;
    float _1974 = m_crop_ground_field(param, param_1, param_2, param_3, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float4 m_look = param_1;
    float4 m_drill = param_2;
    float m_wheel = param_3;
    if (_1974 <= 0.0)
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
        float _2063;
        if (((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] < 0.0)
        {
            _2063 = 1.0;
        }
        else
        {
            _2063 = 1.0 - fast::clamp((m_drill.z - m_dist) / m_drill.w, 0.0, 1.0);
        }
        m_gone = _2063;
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
    float4 m_sw = m_crop_ground_plots.read(uint2(int2(int(m_crop_ground_field_slot(param_9, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT)), 2)), 0);
    float m_H = m_sw.w;
    bool _2373 = (m_gone > 0.0) && (m_H > 0.0500000007450580596923828125);
    bool _2381;
    if (_2373)
    {
        _2381 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] != 0.0;
    }
    else
    {
        _2381 = _2373;
    }
    if (_2381)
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
            m_far = mix(m_far, (m_relief * global_shader_uniforms.data[material.m_crop_ground_view].xyz) * m_crop_ground_plots.read(uint2(int2(int(m_crop_ground_field_slot(param_17, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT)), 3)), 0).xyz, float3(m_gone));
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
float3 m_grass_ground_undergrowth(thread const float3& m_world_pos, thread const float3& m_albedo, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_grass_ground_litter)
{
    uint param = 3u;
    bool _4156 = !(!sc_region_off(param, draw_call));
    bool _4165;
    if (!_4156)
    {
        _4165 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _4165 = _4156;
    }
    if (_4165)
    {
        return m_albedo;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    bool _4187 = any(m_uv < float2(0.0));
    bool _4194;
    if (!_4187)
    {
        _4194 = any(m_uv > float2(1.0));
    }
    else
    {
        _4194 = _4187;
    }
    if (_4194)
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
float m_grass_ground_tread(thread const float3& m_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_grass_ground_map)
{
    uint param = 3u;
    bool _3993 = !(!sc_region_off(param, draw_call));
    bool _4002;
    if (!_3993)
    {
        _4002 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _4002 = _3993;
    }
    if (_4002)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    bool _4023 = any(m_uv < float2(0.0));
    bool _4030;
    if (!_4023)
    {
        _4030 = any(m_uv > float2(1.0));
    }
    else
    {
        _4030 = _4023;
    }
    if (_4030)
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
    bool _3771 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[3u] <= 0.0;
    bool _3780;
    if (!_3771)
    {
        _3780 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u] <= 0.0;
    }
    else
    {
        _3780 = _3771;
    }
    if (_3780)
    {
        return 1.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_wear_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u]);
    bool _3800 = any(m_uv < float2(0.0));
    bool _3807;
    if (!_3800)
    {
        _3807 = any(m_uv > float2(1.0));
    }
    else
    {
        _3807 = _3800;
    }
    if (_3807)
    {
        return 1.0;
    }
    float m_passes = m_ground_wear_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x;
    float m_x = (20.0 * m_passes) / fast::max(m_p_resistance, 1.0);
    float _3828;
    if (m_x > 0.0)
    {
        _3828 = (1.0 - smoothstep(2.5, 5.0, m_x)) / (1.0 + (m_x * m_x));
    }
    else
    {
        _3828 = 1.0;
    }
    return _3828;
}

static inline __attribute__((always_inline))
float m_grass_ground_cover(thread const float3& m_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    uint param = 3u;
    bool _3847 = !(!sc_region_off(param, draw_call));
    bool _3857;
    if (!_3847)
    {
        _3857 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _3857 = _3847;
    }
    if (_3857)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    float2 m_half_texel = float2(0.5) / float2(int2(m_grass_ground_map.get_width(), m_grass_ground_map.get_height()));
    float2 m_outside = fast::max(m_half_texel - m_uv, m_uv - (float2(1.0) - m_half_texel));
    float m_inside = 1.0 - fast::clamp(fast::max(m_outside.x, m_outside.y) / m_half_texel.x, 0.0, 1.0);
    float _3926;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[1u] > 0.0)
    {
        _3926 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[1u];
    }
    else
    {
        _3926 = 300.0;
    }
    float2 param_1 = m_world_pos.xz;
    float param_2 = _3926;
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
    float3 _4494;
    if (m_hue > 0.0)
    {
        _4494 = mix(float3(1.0), m_warm, float3(fast::min(m_hue, 1.0)));
    }
    else
    {
        _4494 = mix(float3(1.0), m_cool, float3(fast::min(-m_hue, 1.0)));
    }
    float3 m_tint = _4494;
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
    bool _3745 = any(m_uv < float2(0.0));
    bool _3752;
    if (!_3745)
    {
        _3752 = any(m_uv > float2(1.0));
    }
    else
    {
        _3752 = _3745;
    }
    if (_3752)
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
    bool _4285 = any(m_uv < float2(0.0));
    bool _4292;
    if (!_4285)
    {
        _4292 = any(m_uv >= float2(1.0));
    }
    else
    {
        _4292 = _4285;
    }
    if (_4292)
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
        float _4370;
        if (m_md < 1.0)
        {
            _4370 = 3.0;
        }
        else
        {
            _4370 = (m_md < 2.5) ? 0.0 : 6.0;
        }
        float m_pitch = _4370;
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
float3 m_grass_ground(thread const float3& m_world_pos, thread float3& m_albedo, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_forest_floor_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss, texture2d<float> m_grass_graze_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map, texture2d<float> m_grass_ground_litter, texture2d<float> m_grass_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_grass_mow_state, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_world_pos;
    float3 param_1 = m_albedo;
    m_albedo = m_forest_floor(param, param_1, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_forest_floor_map, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_forest_scan_leaves, m_forest_scan_needles, m_forest_scan_moss);
    float3 param_2 = m_world_pos;
    float3 param_3 = m_albedo;
    m_albedo = m_crop_ground(param_2, param_3, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float3 param_4 = m_world_pos;
    float3 param_5 = m_albedo;
    m_albedo = m_grass_ground_undergrowth(param_4, param_5, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_litter);
    float3 param_6 = m_world_pos;
    float m_tread = m_grass_ground_tread(param_6, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_map);
    if (m_tread > 0.0)
    {
        float3 param_7 = m_world_pos;
        float3 param_8 = m_albedo;
        float param_9 = m_tread;
        m_albedo = m_grass_path_soil(param_7, param_8, param_9);
    }
    float3 param_10 = m_world_pos;
    float m_cover = m_grass_ground_cover(param_10, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map);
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
    bool _5235 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0;
    bool _5243;
    if (_5235)
    {
        _5243 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0;
    }
    else
    {
        _5243 = _5235;
    }
    if (_5243)
    {
        m_gone_u = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0);
    }
    float3 param_11 = m_world_pos;
    float3 m_turf_green = m_grass_turf_green(param_11, global_shader_uniforms, material, m_grass_graze_map, SAMPLER_LINEAR_CLAMP);
    float3 param_12 = m_world_pos;
    float param_13;
    float _5276 = m_grass_turf_cured(param_12, param_13, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float m_cured_climate = param_13;
    float m_cured = _5276;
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
        float3 _5477 = m_grass_mow_ground(param_22, param_23, global_shader_uniforms, material, m_grass_mow_map, SAMPLER_NEAREST_CLAMP, m_grass_mow_state);
        m_turf = mix(m_turf, _5477, float3(fast::max(m_gone, m_gone_u)));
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
float3 m_vegetation_far(thread const float3& m_world_pos, thread const float3& m_albedo, thread const float3& m_camera_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_vegetation_far_map)
{
    uint param = 4u;
    bool _23013 = !(!sc_region_off(param, draw_call));
    bool _23023;
    if (!_23013)
    {
        _23023 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_rect])[2u] <= 0.0;
    }
    else
    {
        _23023 = _23013;
    }
    bool _23033;
    if (!_23023)
    {
        _23033 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_range])[0u] <= 0.0;
    }
    else
    {
        _23033 = _23023;
    }
    if (_23033)
    {
        return m_albedo;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_vegetation_far_rect].xy) / global_shader_uniforms.data[material.m_vegetation_far_rect].zw;
    bool _23055 = any(m_uv < float2(0.0));
    bool _23062;
    if (!_23055)
    {
        _23062 = any(m_uv > float2(1.0));
    }
    else
    {
        _23062 = _23055;
    }
    if (_23062)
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
float m_ground_deform_exposed(thread const float3& m_p_world, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _6286;
    if (!true)
    {
        uint param = 1u;
        bool _6276 = !(!sc_region_off(param, draw_call));
        bool _6285;
        if (!_6276)
        {
            _6285 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6285 = _6276;
        }
        _6286 = _6285;
    }
    else
    {
        _6286 = true;
    }
    if (_6286)
    {
        return 0.0;
    }
    float2 param_1 = m_p_world.xz;
    float4 m_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float m_relief = smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, abs(m_d.x)) * (1.0 - m_regrown);
    float m_turned = smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z));
    float _6319;
    if (m_d.w < 0.0)
    {
        _6319 = 1.0;
    }
    else
    {
        _6319 = smoothstep(0.0005000000237487256526947021484375, 0.0030000000260770320892333984375, m_d.y);
    }
    float m_water = _6319;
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
float m_ground_ripple(thread const float2& m_p_xz, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    uint param = 1u;
    bool _7051 = !(!sc_region_off(param, draw_call));
    bool _7061;
    if (!_7051)
    {
        _7061 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _7061 = _7051;
    }
    if (_7061)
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
    float _7162;
    if (((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[3u] > 0.5)
    {
        _7162 = 1.0 - smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[1u], ((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[1u] + 4.0, m_p_world.y - ((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[0u]);
    }
    else
    {
        _7162 = 0.0;
    }
    float m_beach = _7162;
    float _7191;
    if (((device float*)&global_shader_uniforms.data[material.m_ground_beach_scan_params])[3u] > 0.5)
    {
        _7191 = (((device float*)&global_shader_uniforms.data[material.m_ground_sand_scan_params])[3u] > 0.5) ? m_beach : 1.0;
    }
    else
    {
        _7191 = 0.0;
    }
    return _7191;
}

static inline __attribute__((always_inline))
void m_ground_mud_prepare(thread const float3& m_p_world, thread float4& m_r_d, thread float4& m_r_h4, thread float4& m_r_mud, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_mud_height, texture2d<float> m_ground_sand_scan_height, texture2d<float> m_ground_beach_scan_height)
{
    m_r_d = float4(0.0, 0.0, 1.0, 1.0);
    m_r_h4 = float4(0.0);
    m_r_mud = float4(0.0);
    bool _7309;
    if (!true)
    {
        uint param = 1u;
        bool _7299 = !(!sc_region_off(param, draw_call));
        bool _7308;
        if (!_7299)
        {
            _7308 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _7308 = _7299;
        }
        _7309 = _7308;
    }
    else
    {
        _7309 = true;
    }
    if (_7309)
    {
        return;
    }
    float2 m_xz = m_p_world.xz;
    float2 param_1 = m_xz;
    m_r_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float3 param_2 = m_p_world;
    float4 param_3 = m_r_d;
    float m_m = m_ground_deform_mud_d(param_2, param_3, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float _7328;
    if (m_m < 1.0)
    {
        float2 param_4 = m_xz;
        _7328 = m_ground_sand_share(param_4, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map) * (1.0 - m_m);
    }
    else
    {
        _7328 = 0.0;
    }
    float m_s = _7328;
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
    bool _7368 = m_m > 0.0;
    bool _7377;
    if (_7368)
    {
        _7377 = ((device float*)&global_shader_uniforms.data[material.m_ground_mud_params])[3u] > 0.5;
    }
    else
    {
        _7377 = _7368;
    }
    if (_7377)
    {
        m_rel = (0.014999999664723873138427734375 * (m_ground_mud_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, (m_xz * ((device float*)&global_shader_uniforms.data[material.m_ground_mud_params])[0u])).x - m_ground_mud_height.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, float2(0.5), level(14.0)).x)) * smoothstep(0.0, 0.5, m_m);
    }
    if (m_s > 0.0)
    {
        float2 param_9 = m_xz;
        float m_sh = m_ground_ripple(param_9, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map);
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
    float _7538;
    if (m_p_tint.y <= 1.0)
    {
        _7538 = fast::max(1.0 - ((1.0 - m_p_tint.y) * m_f), 0.0);
    }
    else
    {
        _7538 = m_p_tint.y;
    }
    return float2(fast::max(1.0 - ((1.0 - m_p_tint.x) * m_f), 0.0), _7538);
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
    float _9081;
    if ((m_a >= 0.0) && (m_a <= 1.0))
    {
        _9081 = 1.0 - m_a;
    }
    else
    {
        _9081 = 0.0;
    }
    float m_sm = (_9081 * smoothstep(0.5, 0.85000002384185791015625, m_p_ny)) * (1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_p_fp));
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
float3 m_ground_ripple_far_slope(thread const float2& m_p_xz, thread const float& m_p_fp, thread const float& m_p_normal_y, thread const float& m_p_far_share, thread float3& m_p_sort, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_ripple_far)
{
    m_p_sort = float3(1.0);
    uint param = 1u;
    bool _8148 = !(!sc_region_off(param, draw_call));
    bool _8157;
    if (!_8148)
    {
        _8157 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _8157 = _8148;
    }
    if (_8157)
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
    float _8218;
    if (m_m2.w > 0.5)
    {
        float _8223;
        if (m_p_far_share < 0.0)
        {
            _8223 = m_m3.z;
        }
        else
        {
            _8223 = m_p_far_share;
        }
        _8218 = _8223;
    }
    else
    {
        _8218 = 0.0;
    }
    float m_far = _8218;
    float m_sand = m_far;
    float2 m_su = (((m_p_xz - m_m1.xy) / float2(m_m1.z)) * float(m_sn)) - float2(0.5);
    bool _8252 = all(m_su >= float2(-0.5));
    bool _8262;
    if (_8252)
    {
        _8262 = all(m_su <= float2(float(m_sn) - 0.5));
    }
    else
    {
        _8262 = _8252;
    }
    if (_8262)
    {
        int2 m_s0 = clamp(int2(floor(m_su)), int2(0), int2(m_sn - 1));
        int2 m_s1 = clamp(m_s0 + int2(1), int2(0), int2(m_sn - 1));
        float2 m_sf = fast::clamp(m_su - floor(m_su), float2(0.0), float2(1.0));
        float m_block = mix(mix(m_ground_ripple_map.read(uint2(int2(m_s0.x, m_n + m_s0.y)), 0).x, m_ground_ripple_map.read(uint2(int2(m_s1.x, m_n + m_s0.y)), 0).x, m_sf.x), mix(m_ground_ripple_map.read(uint2(int2(m_s0.x, m_n + m_s1.y)), 0).x, m_ground_ripple_map.read(uint2(int2(m_s1.x, m_n + m_s1.y)), 0).x, m_sf.x), m_sf.y);
        float2 m_be = fast::min(m_p_xz - m_m1.xy, (m_m1.xy + float2(m_m1.z)) - m_p_xz);
        float _8371;
        if (m_m2.w > 0.5)
        {
            _8371 = smoothstep(0.0, 4.0, fast::min(m_be.x, m_be.y));
        }
        else
        {
            _8371 = 1.0;
        }
        m_sand = mix(m_far, m_block, _8371);
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_ripple_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u]);
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u];
    float _8415;
    if (fast::min(m_e.x, m_e.y) > 0.0)
    {
        _8415 = smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u], 0.1500000059604644775390625 * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u], fast::min(m_e.x, m_e.y));
    }
    else
    {
        _8415 = 0.0;
    }
    float m_live = _8415;
    float m_w = (m_sand * (1.0 - m_live)) * smoothstep(0.85000002384185791015625, 0.910000026226043701171875, m_p_normal_y);
    float _8451;
    if (dot(m_m3.xy, m_m3.xy) > 0.0)
    {
        _8451 = 6.283185482025146484375 / length(m_m3.xy);
    }
    else
    {
        _8451 = 0.10999999940395355224609375;
    }
    float m_lam = _8451;
    float m_resolved = 1.0 - smoothstep(0.2199999988079071044921875 * m_lam, 0.4000000059604644775390625 * m_lam, m_p_fp);
    if ((m_m3.w > 0.0) && (m_live > 0.0))
    {
        float2 param_1 = m_p_xz;
        float param_2 = m_ground_ripple(param_1, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_ripple_map) / m_m3.w;
        float2 param_3 = m_p_xz;
        float param_4 = m_resolved;
        float param_5 = 0.0;
        m_p_sort = m_ground_ripple_sort_tint(param_2, param_3, param_4, param_5);
    }
    if (m_w <= 0.0)
    {
        return float3(0.0, 0.0, 1.0);
    }
    float3 _8498;
    if (m_resolved > 0.0)
    {
        float2 param_6 = m_p_xz;
        float2 param_7 = m_m3.xy;
        _8498 = m_ground_ripple_vary(param_6, param_7);
    }
    else
    {
        float2 param_8 = m_p_xz;
        _8498 = float3(0.0, 0.0, m_ground_ripple_amp(param_8));
    }
    float3 m_vr = _8498;
    float m_tone = 1.0 - (((0.1500000059604644775390625 * m_w) * m_vr.z) * (1.0 - m_resolved));
    float2 m_tuv = ((((m_p_xz + m_vr.xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u])) + float2(0.5)) / float2(m_m1.w)) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u];
    float3 _8548;
    if (m_resolved > 0.0)
    {
        _8548 = m_ground_ripple_far.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_tuv).xyz;
    }
    else
    {
        _8548 = float3(0.0);
    }
    float3 m_tf = _8548;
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
float4 m_ground_sand_meta6(constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    uint param = 1u;
    bool _9002 = !sc_region_off(param, draw_call);
    bool _9010;
    if (_9002)
    {
        _9010 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
    }
    else
    {
        _9010 = _9002;
    }
    bool _9016;
    if (_9010)
    {
        _9016 = m_ts.x >= 7;
    }
    else
    {
        _9016 = _9010;
    }
    float4 _9017;
    if (_9016)
    {
        _9017 = m_ground_ripple_map.read(uint2(int2(6, m_ts.y - 1)), 0);
    }
    else
    {
        _9017 = float4(0.0);
    }
    return _9017;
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
    float _7779;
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
                    _7779 = (0.4799999892711639404296875 * m_R) * m_u;
                }
                else
                {
                    _7779 = 0.0;
                }
                float m_dhdu = _7779 - ((((0.0719999969005584716796875 * m_R) * 8.0) * m_rim) * exp((-m_rim) * m_rim));
                m_g += ((m_d / float2(m_r)) * (m_dhdu / m_R));
            }
        }
    }
    return m_g * m_res;
}

static inline __attribute__((always_inline))
float m_grass_ground_weight(thread const float3& m_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    float3 param = m_world_pos;
    float m_cover = m_grass_ground_cover(param, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map);
    if (m_cover <= 0.0)
    {
        return 0.0;
    }
    float m_gone = 0.0;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        m_gone = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    bool _5732 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0;
    bool _5740;
    if (_5732)
    {
        _5740 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0;
    }
    else
    {
        _5740 = _5732;
    }
    if (_5740)
    {
        m_gone = fast::max(m_gone, 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0));
    }
    float3 param_1 = m_world_pos;
    float param_2 = m_cover;
    float param_3 = m_gone;
    return m_grass_ground_patchy(param_1, param_2, param_3) * mix(((device float*)&global_shader_uniforms.data[material.m_grass_ground_color])[3u], 1.0, m_gone);
}

static inline __attribute__((always_inline))
float m_grass_ground_specular(thread const float3& m_world_pos, thread float& m_specular, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    float3 param = m_world_pos;
    m_specular = mix(m_specular, fast::min(m_specular, 0.20000000298023223876953125), m_grass_ground_tread(param, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_map));
    float3 param_1 = m_world_pos;
    float4 param_2;
    float4 param_3;
    float param_4;
    float _5797 = m_crop_ground_field(param_1, param_2, param_3, param_4, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float4 m_look = param_2;
    float4 m_drill = param_3;
    float m_wheel = param_4;
    if (_5797 > 0.0)
    {
        m_specular = mix(m_specular, fast::min(m_specular, 0.100000001490116119384765625), m_look.w * (1.0 - (m_wheel * 0.60000002384185791015625)));
    }
    float3 param_5 = m_world_pos;
    return mix(m_specular, fast::min(m_specular, 0.100000001490116119384765625), m_grass_ground_weight(param_5, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map));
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
float m_ground_deform_water(thread const float3& m_p_world, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _6894;
    if (!true)
    {
        uint param = 1u;
        bool _6884 = !(!sc_region_off(param, draw_call));
        bool _6893;
        if (!_6884)
        {
            _6893 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _6893 = _6884;
        }
        _6894 = _6893;
    }
    else
    {
        _6894 = true;
    }
    if (_6894)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world.xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _6915 = any(m_uv < float2(0.0));
    bool _6922;
    if (!_6915)
    {
        _6922 = any(m_uv > float2(1.0));
    }
    else
    {
        _6922 = _6915;
    }
    if (_6922)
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
float m_ground_deform_water_mud(thread const float3& m_p_world, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _7033;
    if (!true)
    {
        uint param = 1u;
        bool _7023 = !(!sc_region_off(param, draw_call));
        bool _7032;
        if (!_7023)
        {
            _7032 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _7032 = _7023;
        }
        _7033 = _7032;
    }
    else
    {
        _7033 = true;
    }
    if (_7033)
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
    bool _7593 = m_p_s <= 0.0;
    bool _7600;
    if (!_7593)
    {
        _7600 = m_p_rim.y <= 0.0;
    }
    else
    {
        _7600 = _7593;
    }
    if (_7600)
    {
        return m_p_s;
    }
    float m_s1 = fast::clamp(m_p_s - ((((((m_p_rim.x > 0.0) ? 0.60000002384185791015625 : 0.3499999940395355224609375) * m_p_rim.x) * 4.0) * m_p_s) * (1.0 - m_p_s)), 0.0, 1.0);
    return mix(m_p_s, (1.0 - exp((-3.0) * m_s1)) / 0.950212955474853515625, m_p_rim.y);
}

static inline __attribute__((always_inline))
float4 m_ground_sand_meta7(constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    uint param = 1u;
    bool _9041 = !sc_region_off(param, draw_call);
    bool _9049;
    if (_9041)
    {
        _9049 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
    }
    else
    {
        _9049 = _9041;
    }
    bool _9055;
    if (_9049)
    {
        _9055 = m_ts.x >= 8;
    }
    else
    {
        _9055 = _9049;
    }
    float4 _9056;
    if (_9055)
    {
        _9056 = m_ground_ripple_map.read(uint2(int2(7, m_ts.y - 1)), 0);
    }
    else
    {
        _9056 = float4(0.0);
    }
    return _9056;
}

static inline __attribute__((always_inline))
float2 m_ground_adhesion_warts(thread const float2& m_p_xz, thread const float& m_p_grow, thread const float2& m_p_wind, thread const float& m_p_fp, thread float& m_p_cap)
{
    m_p_cap = 0.0;
    bool _5920 = m_p_grow <= 0.0;
    bool _5928;
    if (!_5920)
    {
        _5928 = dot(m_p_wind, m_p_wind) < 0.5;
    }
    else
    {
        _5928 = _5920;
    }
    if (_5928)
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
    float2 _5988;
    float2 _5996;
    float3 m_h3;
    for (int m_i = 0; m_i < 3; m_i++)
    {
        if (m_i == 1)
        {
            _5988 = float2(m_e, 0.0);
        }
        else
        {
            if (m_i == 2)
            {
                _5996 = float2(0.0, m_e);
            }
            else
            {
                _5996 = float2(0.0);
            }
            _5988 = _5996;
        }
        float2 m_q = m_p_xz + _5988;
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
float m_ground_contact_shape(thread const float2& m_p_xz, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    uint param = 1u;
    bool _6212 = !(!sc_region_off(param, draw_call));
    bool _6221;
    if (!_6212)
    {
        _6221 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _6221 = _6212;
    }
    if (_6221)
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
float m_weather_contact_wetness_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_contact_map)
{
    uint param = 2u;
    bool _24213 = !(!sc_region_off(param, draw_call));
    bool _24223;
    if (!_24213)
    {
        _24223 = ((device float*)&global_shader_uniforms.data[material.m_weather_contact_rect])[2u] <= 0.0;
    }
    else
    {
        _24223 = _24213;
    }
    bool _24235;
    if (!_24223)
    {
        _24235 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_contact_lies])[0u]) != 0u);
    }
    else
    {
        _24235 = _24223;
    }
    if (_24235)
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
float m_weather_wetness_at(thread const float3& m_p_world_pos, thread const float& m_p_contact_shape, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_state_map)
{
    uint param = 2u;
    bool _24472 = !(!sc_region_off(param, draw_call));
    bool _24481;
    if (!_24472)
    {
        _24481 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _24481 = _24472;
    }
    if (_24481)
    {
        return 0.0;
    }
    float3 param_1 = m_p_world_pos;
    float m_contact = m_weather_contact_wetness_at(param_1, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_contact_map) * m_p_contact_shape;
    if (!(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_wet_lies])[0u]) != 0u))
    {
        return fast::max(m_contact, 0.0);
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_weather_state_map.get_width(), m_weather_state_map.get_height()));
    float2 m_uv = fast::clamp((m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
    return fast::max(m_weather_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y, m_contact);
}

static inline __attribute__((always_inline))
float m_weather_salt_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_spray_map)
{
    uint param = 6u;
    bool _24055 = !(!sc_region_off(param, draw_call));
    bool _24065;
    if (!_24055)
    {
        _24065 = ((device float*)&global_shader_uniforms.data[material.m_weather_spray_rect])[2u] <= 0.0;
    }
    else
    {
        _24065 = _24055;
    }
    bool _24077;
    if (!_24065)
    {
        _24077 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_spray_lies])[0u]) != 0u);
    }
    else
    {
        _24077 = _24065;
    }
    if (_24077)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_spray_rect].xy) / global_shader_uniforms.data[material.m_weather_spray_rect].zw;
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float m_edge = smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_e.x, m_e.y));
    float _24111;
    if (m_edge > 0.0)
    {
        _24111 = m_weather_spray_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y * m_edge;
    }
    else
    {
        _24111 = 0.0;
    }
    return _24111;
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
float m_weather_frost_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_frost_map)
{
    uint param = 2u;
    bool _23742 = !(!sc_region_off(param, draw_call));
    bool _23752;
    if (!_23742)
    {
        _23752 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _23752 = _23742;
    }
    bool _23764;
    if (!_23752)
    {
        _23764 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u);
    }
    else
    {
        _23764 = _23752;
    }
    if (_23764)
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
float2 m_weather_rime_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_frost_map)
{
    uint param = 2u;
    bool _23991 = !(!sc_region_off(param, draw_call));
    bool _24000;
    if (!_23991)
    {
        _24000 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _24000 = _23991;
    }
    bool _24011;
    if (!_24000)
    {
        _24011 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u);
    }
    else
    {
        _24011 = _24000;
    }
    if (_24011)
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
float m_ground_salt_state(thread const float2& m_p_xz, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _8757 = !(!sc_region_off(param, draw_call));
    bool _8764;
    if (!_8757)
    {
        _8764 = m_ts.x < 7;
    }
    else
    {
        _8764 = _8757;
    }
    bool _8771;
    if (!_8764)
    {
        _8771 = m_ts.y < 2;
    }
    else
    {
        _8771 = _8764;
    }
    if (_8771)
    {
        return 0.0;
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _8789 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _8806;
    if (!_8789)
    {
        _8806 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _8806 = _8789;
    }
    if (_8806)
    {
        return 0.0;
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _8817 = m_ts.x > 7;
    bool _8833;
    if (_8817)
    {
        _8833 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _8833 = _8817;
    }
    int m_sand = int(_8833);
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
void m_ground_salt_apply(thread const float3& m_p_world, thread const float& m_p_normal_y, thread const float& m_p_fp, thread float3& m_r_albedo, thread float& m_r_roughness, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    float2 param = m_p_world.xz;
    float m_c = m_ground_salt_state(param, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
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
bool m_tm_snow_here(thread const float3& m_p, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    bool _20804 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _20814;
    if (_20804)
    {
        _20814 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _20814 = _20804;
    }
    if (_20814)
    {
        return false;
    }
    uint param = 0u;
    bool _20820 = !sc_region_off(param, draw_call);
    bool _20828;
    if (_20820)
    {
        _20828 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _20828 = _20820;
    }
    if (_20828)
    {
        float2 m_wuv = (m_p.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _20848 = all(m_wuv >= float2(0.0));
        bool _20854;
        if (_20848)
        {
            _20854 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _20854 = _20848;
        }
        bool _20862;
        if (_20854)
        {
            float2 param_1 = m_wuv;
            _20862 = m_snow_map_bspline(m_snow_world_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).x > 0.0;
        }
        else
        {
            _20862 = _20854;
        }
        if (_20862)
        {
            return true;
        }
    }
    uint param_2 = 0u;
    bool _20868 = !sc_region_off(param_2, draw_call);
    bool _20876;
    if (_20868)
    {
        _20876 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _20876 = _20868;
    }
    if (_20876)
    {
        float2 m_nuv = (m_p.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        bool _20896 = all(m_nuv >= float2(0.0));
        bool _20902;
        if (_20896)
        {
            _20902 = all(m_nuv <= float2(1.0));
        }
        else
        {
            _20902 = _20896;
        }
        if (_20902)
        {
            float4 m_held = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_nuv, level(0.0));
            bool _20913 = m_held.y > 0.0;
            bool _20919;
            if (_20913)
            {
                _20919 = m_held.z > 0.0;
            }
            else
            {
                _20919 = _20913;
            }
            bool _20928;
            if (!_20919)
            {
                float2 param_3 = m_nuv;
                _20928 = m_snow_map_bspline(m_snow_map, param_3, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).x > 0.0;
            }
            else
            {
                _20928 = _20919;
            }
            return _20928;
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
float4 m_snow_cover_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float4 m_s = float4(0.0);
    bool m_have = false;
    float m_under = 0.0;
    float m_crown = 0.0;
    float m_crown_load = 0.0;
    float m_cell = 1.0;
    bool _9852 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _9863;
    if (_9852)
    {
        _9863 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _9863 = _9852;
    }
    if (_9863)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    uint param = 0u;
    bool _9870 = !sc_region_off(param, draw_call);
    bool _9879;
    if (_9870)
    {
        _9879 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _9879 = _9870;
    }
    if (_9879)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _9899 = all(m_wuv >= float2(0.0));
        bool _9905;
        if (_9899)
        {
            _9905 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _9905 = _9899;
        }
        if (_9905)
        {
            float2 param_1 = m_wuv;
            m_s = m_snow_map_bspline(m_snow_world_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
            m_have = true;
        }
    }
    uint param_2 = 0u;
    bool _9926 = !sc_region_off(param_2, draw_call);
    bool _9935;
    if (_9926)
    {
        _9935 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _9935 = _9926;
    }
    if (_9935)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_3 = 0u;
        bool _9962 = !sc_region_off(param_3, draw_call);
        bool _9970;
        if (_9962)
        {
            _9970 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _9970 = _9962;
        }
        float _9971;
        if (_9970)
        {
            _9971 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _9971 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _9971;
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
    bool _10079 = m_s.x <= 0.0;
    bool _10086;
    if (_10079)
    {
        _10086 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _10086 = _10079;
    }
    if (_10086)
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
    float _17224;
    if (m_n.x >= 0.0)
    {
        _17224 = -m_t;
    }
    else
    {
        _17224 = m_t;
    }
    m_n.x += _17224;
    float _17239;
    if (m_n.z >= 0.0)
    {
        _17239 = -m_t;
    }
    else
    {
        _17239 = m_t;
    }
    m_n.z += _17239;
    return fast::normalize(m_n);
}

static inline __attribute__((always_inline))
float2 m_snow_pack_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    bool _11209 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _11219;
    if (_11209)
    {
        _11219 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _11219 = _11209;
    }
    if (_11219)
    {
        return float2(0.0);
    }
    float4 m_s = float4(0.0);
    uint param = 0u;
    bool _11226 = !sc_region_off(param, draw_call);
    bool _11234;
    if (_11226)
    {
        _11234 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _11234 = _11226;
    }
    if (_11234)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _11254 = all(m_wuv >= float2(0.0));
        bool _11260;
        if (_11254)
        {
            _11260 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _11260 = _11254;
        }
        if (_11260)
        {
            float2 m_wh = float2(0.5) / float2(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()));
            m_s = m_snow_world_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_wuv, m_wh, float2(1.0) - m_wh), level(0.0));
        }
    }
    uint param_1 = 0u;
    bool _11284 = !sc_region_off(param_1, draw_call);
    bool _11292;
    if (_11284)
    {
        _11292 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _11292 = _11284;
    }
    if (_11292)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_2 = 0u;
        bool _11319 = !sc_region_off(param_2, draw_call);
        bool _11327;
        if (_11319)
        {
            _11327 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _11327 = _11319;
        }
        float _11328;
        if (_11327)
        {
            _11328 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _11328 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _11328;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            m_s = mix(m_s, m_snow_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)), float4(m_nw));
        }
    }
    return float2(fast::max(m_s.x, 0.0), fast::max(m_s.w, 0.0) * 1000.0);
}

static inline __attribute__((always_inline))
float m_snow_exposure_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _10516 = !(!sc_region_off(param, draw_call));
    bool _10525;
    if (!_10516)
    {
        _10525 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _10525 = _10516;
    }
    if (_10525)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _10546 = any(m_nuv < float2(0.0));
    bool _10553;
    if (!_10546)
    {
        _10553 = any(m_nuv > float2(1.0));
    }
    else
    {
        _10553 = _10546;
    }
    if (_10553)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float _10580;
    if (m_c.w > 0.5)
    {
        _10580 = fast::clamp(-m_c.y, 0.0, 1.0);
    }
    else
    {
        _10580 = 0.0;
    }
    return _10580;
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
float m_snow_map_cell_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    float m_cell = 1000000.0;
    uint param = 0u;
    bool _10175 = !sc_region_off(param, draw_call);
    bool _10183;
    if (_10175)
    {
        _10183 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _10183 = _10175;
    }
    if (_10183)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _10203 = all(m_wuv >= float2(0.0));
        bool _10209;
        if (_10203)
        {
            _10209 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _10209 = _10203;
        }
        if (_10209)
        {
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
        }
    }
    uint param_1 = 0u;
    bool _10226 = !sc_region_off(param_1, draw_call);
    bool _10234;
    if (_10226)
    {
        _10234 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _10234 = _10226;
    }
    if (_10234)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_2 = 0u;
        bool _10261 = !sc_region_off(param_2, draw_call);
        bool _10269;
        if (_10261)
        {
            _10269 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _10269 = _10261;
        }
        float _10270;
        if (_10269)
        {
            _10270 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _10270 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _10270;
        if (m_nw > 0.0)
        {
            m_cell = mix(fast::min(m_cell, 10000.0), ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] / float(int2(m_snow_map.get_width(), m_snow_map.get_height()).x), m_nw);
        }
    }
    return m_cell;
}

static inline __attribute__((always_inline))
float m_snow_cover_weight(thread const float& m_p_cover, thread const float& m_p_max_slope, thread const float3& m_p_geo_normal, thread const float3& m_p_normal, thread const float3& m_p_pos, thread const float3& m_p_face_normal, thread const float& m_p_footprint, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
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
    float m_cell = m_snow_map_cell_at(param_6, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_world_map, m_snow_map) / fast::max(m_p_face_normal.y, 0.0500000007450580596923828125);
    float m_gate = (0.64999997615814208984375 * fast::clamp(2.0 - (6.0 / m_cell), 0.0, 1.0)) + (0.3499999940395355224609375 * fast::clamp(2.0 - (2.0 / m_cell), 0.0, 1.0));
    float m_bare = 1.0499999523162841796875 - (0.60000002384185791015625 * m_cover);
    float m_patch = mix(1.0 - smoothstep(0.20000000298023223876953125, 0.800000011920928955078125, m_bare), smoothstep(m_bare - 0.0500000007450580596923828125, m_bare + 0.0500000007450580596923828125, m_v), m_coarse);
    return m_w * mix(1.0, m_patch, m_steep * m_gate);
}

static inline __attribute__((always_inline))
float m_snow_recess_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _11386 = !(!sc_region_off(param, draw_call));
    bool _11395;
    if (!_11386)
    {
        _11395 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _11395 = _11386;
    }
    if (_11395)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _11416 = any(m_nuv < float2(0.0));
    bool _11423;
    if (!_11416)
    {
        _11423 = any(m_nuv > float2(1.0));
    }
    else
    {
        _11423 = _11416;
    }
    if (_11423)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float _11450;
    if (m_c.w > 0.5)
    {
        _11450 = fast::clamp(-m_c.z, 0.0, 1.0);
    }
    else
    {
        _11450 = 0.0;
    }
    return _11450;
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
float m_grass_ground_ao(thread const float3& m_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    bool _5591 = ((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[0u] <= 0.0;
    bool _5599;
    if (_5591)
    {
        _5599 = ((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[1u] <= 0.0;
    }
    else
    {
        _5599 = _5591;
    }
    if (_5599)
    {
        return 1.0;
    }
    float m_d = length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy);
    float _5619;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        _5619 = fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - m_d) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    else
    {
        _5619 = 0.0;
    }
    float m_in_main = _5619;
    float m_du = length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy);
    float _5652;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0)
    {
        _5652 = fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - m_du) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0);
    }
    else
    {
        _5652 = 0.0;
    }
    float m_in_under = _5652;
    float3 param = m_world_pos;
    return exp((-((((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[0u] * m_in_main) + (((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[1u] * m_in_under))) * m_grass_ground_cover(param, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wear_map, m_grass_ground_map));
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
    bool _20554 = m_noh <= 0.0;
    bool _20562;
    if (!_20554)
    {
        _20562 = dot(m_p_n, m_p_l) <= 0.0;
    }
    else
    {
        _20562 = _20554;
    }
    if (_20562)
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
float m_snow_hoar_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _10794 = !(!sc_region_off(param, draw_call));
    bool _10803;
    if (!_10794)
    {
        _10803 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _10803 = _10794;
    }
    if (_10803)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _10824 = any(m_nuv < float2(0.0));
    bool _10831;
    if (!_10824)
    {
        _10831 = any(m_nuv > float2(1.0));
    }
    else
    {
        _10831 = _10824;
    }
    if (_10831)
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
    float _10875;
    if (m_c.w >= 100.0)
    {
        _10875 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _10875 = 1.0;
    }
    float m_below = _10875;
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
void m_snow_glint_apply(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float3 param = m_p_world_pos;
    float3 param_1 = m_p_world_pos;
    float3 param_2 = m_p_geo_normal;
    float param_3 = m_p_footprint;
    float param_4 = m_snow_hoar_at(param, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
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
void m_snow_glint_apply_specular(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, thread float& m_r_roughness, thread float3& m_r_specular_normal, constant DrawCall& draw_call, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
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
        m_snow_glint_apply(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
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
    float param_16 = m_snow_hoar_at(param_13, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_map, m_snow_catch_map);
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
    bool _1354 = p_projection[3].w != 0.0;
    bool _1362;
    if (_1354)
    {
        _1362 = p_depth > p_projection[3].z;
    }
    else
    {
        _1362 = _1354;
    }
    float _1363;
    if (_1362)
    {
        _1363 = 1.0 - p_depth;
    }
    else
    {
        _1363 = p_depth;
    }
    return _1363;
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
        bool _24579;
        if ((record_fade & 128u) != 0u)
        {
            _24579 = threshold >= share;
        }
        else
        {
            _24579 = threshold < share;
        }
        if (_24579)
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
    bool _24828;
    if (true)
    {
        _24828 = !(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u);
    }
    else
    {
        _24828 = true;
    }
    bool _24836;
    if (_24828)
    {
        _24836 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _24836 = _24828;
    }
    bool _24851;
    if (_24836)
    {
        float3 param = m_wp;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _24851 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _24851 = _24836;
    }
    if (_24851)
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
        float _24906;
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            _24906 = dot(m_tm_pn, inv_view_matrix[2].xyz);
        }
        else
        {
            _24906 = 1.0;
        }
        float m_bk_along = _24906;
        bool _24919 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
        bool _24928;
        if (_24919)
        {
            _24928 = mod(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u], 2.0) > 0.5;
        }
        else
        {
            _24928 = _24919;
        }
        bool _24934;
        if (_24928)
        {
            _24934 = inv_view_matrix[2].y < 0.5;
        }
        else
        {
            _24934 = _24928;
        }
        bool _24950;
        if (_24934)
        {
            _24950 = m_bk_along < (0.800000011920928955078125 * fast::max(fast::max(abs(m_tm_pn.x), abs(m_tm_pn.z)), m_tm_pn.y));
        }
        else
        {
            _24950 = _24934;
        }
        if (_24950)
        {
            discard_fragment();
        }
        bool m_cliff = m_tm_pn.y < 0.819999992847442626953125;
        float m_tm_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
        float3 _24970;
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            _24970 = -inv_view_matrix[2].xyz;
        }
        else
        {
            _24970 = m_wp - inv_view_matrix[3].xyz;
        }
        float3 m_tm_view_v = _24970;
        float _24989;
        if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
        {
            _24989 = m_tm_pix * fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_bank_relief])[2u], 1.0);
        }
        else
        {
            _24989 = length(m_wp - inv_view_matrix[3].xyz);
        }
        float m_tm_cam_d = _24989;
        bool _25015;
        if (false)
        {
            _25015 = !(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u);
        }
        else
        {
            _25015 = false;
        }
        float m_tm_xi = _25015 ? 0.5 : (-1.0);
        float3 m_v = m_tm_view_v;
        float m_cone = fast::max(length(m_v) * m_tm_pix, m_tm_lod_fp);
        m_v = fast::normalize(m_v);
        float3 m_t1 = cross(m_v, m_tm_pn);
        float3 _25036;
        if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
        {
            _25036 = fast::normalize(m_t1);
        }
        else
        {
            _25036 = fast::normalize(cross(m_tm_pn, float3(1.0, 0.0, 0.0) + (float3(0.0, 0.0, 1.0) * step(0.89999997615814208984375, abs(m_tm_pn.x)))));
        }
        m_t1 = _25036;
        float3 m_tm_dpx = m_t1 * m_cone;
        float3 m_tm_dpy = (cross(m_tm_pn, m_t1) * m_cone) / float3(fast::max(abs(dot(m_v, m_tm_pn)), 0.0500000007450580596923828125));
        float m_tm_fp0 = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
        float3 _25084;
        if (dot(in.m_tm_cl_n.xyz, in.m_tm_cl_n.xyz) > 0.5)
        {
            _25084 = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * in.m_tm_cl_n.xyz);
        }
        else
        {
            _25084 = m_wn;
        }
        float3 m_tm_cn = _25084;
        uint2 _25103;
        if (false)
        {
            float3 param_4 = m_tm_pn;
            uint _25108 = m_tm_oct_pack(param_4);
            float3 param_5 = (m_tm_land_n.y < m_tm_cn.y) ? m_tm_land_n : m_tm_cn;
            uint _25118 = m_tm_oct_pack(param_5);
            _25103 = uint2(_25108, _25118);
        }
        else
        {
            _25103 = uint2(0u);
        }
        uint2 m_tm_snow_ng = _25103;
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
        bool _25161 = in.m_tm_cl_p.w > 0.0;
        bool _25168;
        if (!_25161)
        {
            _25168 = in.m_tm_cl_n.w > 0.0;
        }
        else
        {
            _25168 = _25161;
        }
        bool _25175;
        if (!_25168)
        {
            _25175 = in.m_tm_cl_kj > 0.0;
        }
        else
        {
            _25175 = _25168;
        }
        bool m_tm_vt_relief = _25175;
        bool _25183 = m_tm_pn.y > ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[1u];
        bool _25194;
        if (_25183)
        {
            bool _25192;
            if (false)
            {
                float2 param_6 = m_wp.xz;
                _25192 = m_tm_patch_touched(param_6, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
            }
            else
            {
                _25192 = false;
            }
            _25194 = !_25192;
        }
        else
        {
            _25194 = _25183;
        }
        bool m_tm_vt_may = _25194;
        bool _25199 = !(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u);
        bool _25207;
        if (_25199)
        {
            _25207 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params])[3u] > 0.5;
        }
        else
        {
            _25207 = _25199;
        }
        bool _25212;
        if (_25207)
        {
            _25212 = false || m_tm_vt_may;
        }
        else
        {
            _25212 = _25207;
        }
        spvUnsafeArray<float, 5> m_w;
        if (_25212)
        {
            bool _25220 = mod(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u], 2.0) > 0.5;
            bool _25233;
            if (_25220)
            {
                _25233 = m_tm_pn.y < fast::max(abs(m_tm_pn.x), abs(m_tm_pn.z));
            }
            else
            {
                _25233 = _25220;
            }
            if (_25233)
            {
                int _25243;
                if (abs(m_tm_pn.x) >= abs(m_tm_pn.z))
                {
                    _25243 = (m_tm_pn.x > 0.0) ? 0 : 1;
                }
                else
                {
                    _25243 = (m_tm_pn.z > 0.0) ? 2 : 3;
                }
                m_tm_vt_side = _25243;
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
            bool _25289 = m_tm_vt_sample(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_terrain_vt_side_hash, spvDescriptorSet3.m_terrain_vt_levels, spvDescriptorSet3.m_terrain_vt_indirection, spvDescriptorSet3.m_terrain_vt_atlas0, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, spvDescriptorSet3.m_terrain_vt_atlas4, spvDescriptorSet3.m_terrain_vt_atlas1, spvDescriptorSet3.m_terrain_vt_atlas2, spvDescriptorSet3.m_terrain_vt_atlas3);
            float4 m_vt0 = param_16;
            float4 m_vt1 = param_17;
            float4 m_vt2 = param_18;
            float4 m_vt3 = param_19;
            uint2 m_vt_key = param_20;
            int m_vt_read_side = param_21;
            m_tm_stones_apart = param_22;
            bool m_vt_ok = _25289;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 1.5)
            {
                page_feedback = m_vt_key;
            }
            m_tm_vt_why = m_vt3.w;
            if (m_vt_ok)
            {
                bool m_vt_whole = true;
                bool _25317;
                if (!true)
                {
                    _25317 = m_vt2.y <= 0.001000000047497451305389404296875;
                }
                else
                {
                    _25317 = true;
                }
                m_vt_whole = _25317 || (m_tm_stones_apart <= 0.0);
                bool _25322 = false && m_tm_vt_relief;
                bool _25328;
                if (_25322)
                {
                    _25328 = m_vt3.w != 0.0;
                }
                else
                {
                    _25328 = _25322;
                }
                if (_25328)
                {
                    m_vt_whole = false;
                }
                m_tm_vt_may = m_tm_vt_may && m_vt_whole;
                m_tm_vt = m_vt_whole || false;
                m_tm_cl_hz = m_vt3.z;
                if (m_tm_vt)
                {
                    m_albedo = m_vt0.xyz * m_vt0.xyz;
                    m_rough = m_vt0.w;
                    float2 param_23 = m_vt1.xy;
                    int param_24 = m_vt_read_side;
                    m_sn = m_tm_vt_normal(param_23, param_24);
                    bool _25358 = (m_tm_vt_side >= 0) && (m_vt_read_side < 0);
                    bool _25368;
                    if (_25358)
                    {
                        _25368 = ((m_vt3.w != 0.0) || (m_tm_lod_fp > 0.0)) || false;
                    }
                    else
                    {
                        _25368 = _25358;
                    }
                    if (_25368)
                    {
                        m_sn = m_tm_macro_n;
                    }
                    bool _25374 = (false && m_tm_vt_relief) && true;
                    bool _25384;
                    if (_25374)
                    {
                        bool _25383;
                        if (!false)
                        {
                            _25383 = m_vt3.w != 0.0;
                        }
                        else
                        {
                            _25383 = false;
                        }
                        _25384 = _25383;
                    }
                    else
                    {
                        _25384 = _25374;
                    }
                    if (_25384)
                    {
                        float3 m_pf_k = (float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj) * (1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_tm_fp0))) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_tm_fp0));
                        float3 param_25 = in.m_tm_cl_p.xyz;
                        float3 param_26 = fast::normalize(in.m_tm_cl_n.xyz);
                        float3 param_27 = m_pf_k;
                        float param_28 = fast::max(0.1500000059604644775390625, m_tm_fp0);
                        float3 m_pf_n = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * m_tm_cl_normal(param_25, param_26, param_27, param_28, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material)));
                        m_sn = fast::normalize(mix(m_pf_n, m_sn, float3(smoothstep(0.699999988079071044921875, 0.85000002384185791015625, dot(m_pf_n, m_sn)))));
                    }
                    bool _25442;
                    if (false)
                    {
                        _25442 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_ground_deform_rect])[2u] > 0.0;
                    }
                    else
                    {
                        _25442 = false;
                    }
                    if (_25442)
                    {
                        float2 param_29 = m_wp.xz;
                        float2 m_vt_ps = m_tm_patch_slope(param_29, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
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
        bool _25519 = (!(((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)) && true;
        bool _25527;
        if (_25519)
        {
            _25527 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params])[3u] > 0.5;
        }
        else
        {
            _25527 = _25519;
        }
        bool _25535;
        if (_25527)
        {
            _25535 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 1.5;
        }
        else
        {
            _25535 = _25527;
        }
        bool _25541;
        if (_25535)
        {
            _25541 = (m_tm_vt_column & 1u) == 1u;
        }
        else
        {
            _25541 = _25535;
        }
        if (_25541)
        {
            int _25547;
            if (true && (!m_tm_vt_may))
            {
                int _25555;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 3.5)
                {
                    int _25565;
                    if (m_tm_pn.y <= ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[1u])
                    {
                        _25565 = 7;
                    }
                    else
                    {
                        bool _25575;
                        if (false)
                        {
                            float2 param_30 = m_wp.xz;
                            _25575 = m_tm_patch_touched(param_30, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
                        }
                        else
                        {
                            _25575 = false;
                        }
                        _25565 = _25575 ? 6 : 2;
                    }
                    _25555 = _25565;
                }
                else
                {
                    _25555 = 2;
                }
                _25547 = _25555;
            }
            else
            {
                int _25584;
                if (false && (!m_tm_vt))
                {
                    _25584 = 2;
                }
                else
                {
                    int _25590;
                    if (m_tm_vt_why > 1.5)
                    {
                        _25590 = int(m_tm_vt_why + 1.5);
                    }
                    else
                    {
                        _25590 = int(m_tm_vt_why != 0.0);
                    }
                    _25584 = _25590;
                }
                _25547 = _25584;
            }
            int param_31 = _25547 + 0;
            bool param_32 = false;
            float3 param_33 = m_wp;
            page_feedback = m_tm_vt_report(param_31, param_32, param_33);
            if (false)
            {
                bool _25618;
                if (false)
                {
                    _25618 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_ground_deform_rect])[2u] > 0.0;
                }
                else
                {
                    _25618 = false;
                }
                uint2 param_34 = page_feedback;
                bool param_35 = _25618;
                page_feedback = m_tm_vt_report_patch(param_34, param_35);
            }
            if (false)
            {
                uint2 param_36 = page_feedback;
                bool param_37 = m_tm_vt && (m_tm_vt_why != 0.0);
                page_feedback = m_tm_vt_report_short(param_36, param_37);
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
            bool _25758;
            if (true)
            {
                _25758 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0;
            }
            else
            {
                _25758 = true;
            }
            if (_25758)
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
                bool _25903 = m_rest > 0.0;
                bool _25911;
                if (_25903)
                {
                    _25911 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect])[2u] > 0.0;
                }
                else
                {
                    _25911 = _25903;
                }
                if (_25911)
                {
                    float2 m_rr = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect].zw;
                    float m_ro = 6.0 / ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect])[2u];
                    float m_wall = fast::max(fast::max(spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr + float2(m_ro, 0.0)), level(0.0)).x, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr - float2(m_ro, 0.0)), level(0.0)).x), fast::max(spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr + float2(0.0, m_ro)), level(0.0)).x, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr - float2(0.0, m_ro)), level(0.0)).x));
                    m_wall = fast::max(m_wall, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_rr, level(0.0)).x);
                    m_wall = smoothstep(0.0500000007450580596923828125, 0.4000000059604644775390625, m_wall) * (1.0 - smoothstep(0.819999992847442626953125, 0.89999997615814208984375, m_tm_ny));
                    bool _25992 = all(m_rr > float2(0.0199999995529651641845703125));
                    bool _25998;
                    if (_25992)
                    {
                        _25998 = all(m_rr < float2(0.980000019073486328125));
                    }
                    else
                    {
                        _25998 = _25992;
                    }
                    m_wall *= float(_25998);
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
            float _26110;
            if (m_beach_sand >= 0.0)
            {
                _26110 = fast::max(m_beach_sand, 1.0 - smoothstep(-0.20000000298023223876953125, 0.300000011920928955078125, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level));
            }
            else
            {
                _26110 = 1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_beach_height * 0.60000002384185791015625, (*spvDescriptorSet3.material).m_tm_beach_height, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level);
            }
            float m_sand = _26110;
            if (m_beach_sand >= 0.0)
            {
                float3 param_47 = float3(m_wp.x / 23.0, 0.0, m_wp.z / 23.0);
                float m_reach = mix(0.4000000059604644775390625, 0.89999997615814208984375, m_tm_vn(param_47));
                m_sand = fast::max(m_sand, (m_w[2] + m_w[3]) * (1.0 - smoothstep(m_reach, m_reach + 0.4000000059604644775390625, (m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u], 0.0))));
            }
            m_tm_sand_all = m_sand;
            float m_sand_fringe = 1.0 - smoothstep(0.89999997615814208984375, 1.0, m_beach_sand);
            float m_sand_gate = fast::max(1.0 - smoothstep(0.681999981403350830078125, 0.71899998188018798828125, m_tm_cn.y), m_sand_fringe * (1.0 - smoothstep(0.7990000247955322265625, 0.828999996185302734375, m_tm_cn.y)));
            bool _26206;
            if (true)
            {
                _26206 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0;
            }
            else
            {
                _26206 = true;
            }
            float _26207;
            if (_26206)
            {
                float3 param_48 = m_wp;
                _26207 = smoothstep(0.89999997615814208984375, 1.0, m_terrain_dune_cover(param_48, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map));
            }
            else
            {
                _26207 = 0.0;
            }
            float m_tm_dune_hold = _26207;
            m_sand_gate = mix(m_sand_gate, 1.0 - smoothstep(0.57400000095367431640625, 0.64300000667572021484375, m_tm_cn.y), m_tm_dune_hold);
            float _26227;
            if (m_beach_sand > 0.0)
            {
                _26227 = mix(m_steep, m_sand_gate, m_beach_sand);
            }
            else
            {
                _26227 = m_steep;
            }
            float m_sand_steep = _26227;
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
            float2 _26337 = m_tm_layer_common(param_49, param_50, param_51, param_52, param_53);
            float3 m_tm_lc_dn = param_53;
            float2 m_tm_lc = _26337;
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
            float _26511;
            if ((m_w[2] + m_w[3]) > 0.001000000047497451305389404296875)
            {
                float3 param_87 = m_wp;
                float3 param_88 = m_wp;
                float param_89 = m_tm_climate_bare(param_87, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
                float param_90 = m_tm_fp0;
                _26511 = m_wc_bare_patch(param_88, param_89, param_90);
            }
            else
            {
                _26511 = 0.0;
            }
            float m_tm_bare_k = _26511;
            float _26528;
            if (m_tm_bare_k > 0.0)
            {
                float3 param_91 = m_wp;
                _26528 = m_wc_climate_bare_cold(param_91, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
            }
            else
            {
                _26528 = 0.0;
            }
            float m_tm_bare_cf = _26528;
            float m_tm_bare_cold_k = (m_tm_bare_k * m_tm_bare_cf) * 0.0;
            float3 m_tm_bare_soil_rgb = mix((*spvDescriptorSet3.material).m_tm_bare_soil_color.xyz, (*spvDescriptorSet3.material).m_tm_bare_cold_color.xyz, float3(m_tm_bare_cf));
            float3 m_tm_bare_alluvium_rgb = mix((*spvDescriptorSet3.material).m_tm_bare_alluvium_color.xyz, (*spvDescriptorSet3.material).m_tm_bare_cold_color.xyz, float3(m_tm_bare_cf));
            bool _26570;
            if (true)
            {
                _26570 = (m_w[2] + m_w[3]) > 0.001000000047497451305389404296875;
            }
            else
            {
                _26570 = true;
            }
            float _26571;
            if (_26570)
            {
                float3 param_92 = m_wp;
                _26571 = m_wc_climate_tundra(param_92, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
            }
            else
            {
                _26571 = 0.0;
            }
            float m_tm_tundra = _26571;
            m_tm_bare_g = m_tm_bare_k * fast::clamp(m_w[2] + m_w[3], 0.0, 1.0);
            float _26594;
            if ((m_w[2] + m_w[3]) > 0.001000000047497451305389404296875)
            {
                float3 param_93 = m_wp;
                _26594 = m_tm_climate_cured(param_93, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
            }
            else
            {
                _26594 = 0.0;
            }
            float m_tm_cured = _26594;
            float3 param_94 = m_wp;
            float m_tm_om_mud = m_ground_deform_mud(param_94, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
            float m_tm_om_bank = 1.0 - smoothstep(0.60000002384185791015625, 0.7400000095367431640625, m_tm_pn.y);
            float m_tm_om_trail = 0.0;
            float m_tm_om_burn = 0.0;
            float m_tm_burn_b = 0.0;
            float m_tm_turned = 0.0;
            float m_tm_turned_scan = 0.0;
            uint param_95 = 5u;
            bool _26618 = !sc_region_off(param_95, draw_call);
            bool _26626;
            if (_26618)
            {
                _26626 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u] > 0.0;
            }
            else
            {
                _26626 = _26618;
            }
            if (_26626)
            {
                float2 m_suv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].zw;
                bool _26646 = all(m_suv > float2(0.0));
                bool _26652;
                if (_26646)
                {
                    _26652 = all(m_suv < float2(1.0));
                }
                else
                {
                    _26652 = _26646;
                }
                if (_26652)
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
            float _26740;
            if (m_tm_drain > (-100000000.0))
            {
                _26740 = smoothstep((*spvDescriptorSet3.material).m_tm_alluvium_area + 1.5, (*spvDescriptorSet3.material).m_tm_alluvium_area + 2.5, m_tm_drain) * smoothstep(0.89999997615814208984375, 0.959999978542327880859375, m_tm_cn.y);
            }
            else
            {
                _26740 = 0.0;
            }
            float4 m_tm_om2_alluvium = float4(_26740, m_tm_om_trail, m_tm_om_burn, m_tm_bare_cold_k);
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
                float3 _27052 = m_tm_sand_grain(param_160, param_161, param_162);
                m_a_4 = param_162;
                m_d_4 += _27052;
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
                    float2 _27099 = m_tm_granule_ripples(param_170, param_171, param_172, param_173, param_174);
                    float3 m_gt = param_174;
                    float2 m_gs = _27099;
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
            spvUnsafeArray<float, 5> _27157 = spvUnsafeArray<float, 5>({ (*spvDescriptorSet3.material).m_tm_rock_porosity, (*spvDescriptorSet3.material).m_tm_scree_porosity, (*spvDescriptorSet3.material).m_tm_soil_porosity, (*spvDescriptorSet3.material).m_tm_alluvium_porosity, (*spvDescriptorSet3.material).m_tm_sand_porosity });
            spvUnsafeArray<float, 5> m_por = _27157;
            m_tm_sand_b = 0.0;
            m_tm_stone_b = 0.0;
            m_tm_rock_b = 0.0;
            m_tm_sand_dry = 1.0;
            float m_tm_hb_depth = mix((*spvDescriptorSet3.material).m_tm_blend_depth, fast::max((*spvDescriptorSet3.material).m_tm_blend_depth, 1.0), smoothstep(0.100000001490116119384765625, 1.0, m_tm_hb_fp));
            float _27180;
            for (int m_i_4 = 0; m_i_4 < 5; m_i_4++)
            {
                if (m_w[m_i_4] > 0.001000000047497451305389404296875)
                {
                    _27180 = fast::max((m_hb[m_i_4] - m_top) + m_tm_hb_depth, 0.0);
                }
                else
                {
                    _27180 = 0.0;
                }
                float m_b = _27180;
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
            bool _27284 = in.m_tm_cl_p.w > 0.0;
            bool _27291;
            if (!_27284)
            {
                _27291 = in.m_tm_cl_n.w > 0.0;
            }
            else
            {
                _27291 = _27284;
            }
            bool _27297;
            if (!_27291)
            {
                _27297 = in.m_tm_cl_kj > 0.0;
            }
            else
            {
                _27297 = _27291;
            }
            if (_27297)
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
                    float2 _27350 = m_tm_cl_scale(param_175, param_176, param_177, param_178, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                    m_cl_k0.x = _27350.x;
                    m_cl_k0.y = _27350.y;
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
                float3 _27382 = m_tm_cl_normals(param_179, param_180, param_181, param_182, param_183, param_184, param_185, param_186, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                float3 m_cl_nf = param_186;
                float3 m_cl_n = _27382;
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
                float2 m_tc = m_tm_terracette(param_187, param_188, param_189, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_terrain_stand_map);
                float3 param_190 = in.m_tm_tc_p.xyz;
                float2 param_191 = in.m_tm_tc_g;
                float param_192 = m_tm_fp0;
                float m_tc_var = m_tm_terracette_var(param_190, param_191, param_192, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_terrain_stand_map);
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
                    float3 _27599;
                    if (in.m_tm_cl_p.w > 0.0)
                    {
                        _27599 = in.m_tm_cl_p.xyz;
                    }
                    else
                    {
                        _27599 = m_wp;
                    }
                    float3 m_fw_p = _27599;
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
            float m_footprint = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
            m_footprint /= fast::max(abs(dot(fast::normalize(m_tm_view_v), m_wn)), 0.100000001490116119384765625);
            float3 param_237 = m_wp;
            float3 param_238 = m_tm_macro_n;
            int param_239 = (*spvDescriptorSet3.material).m_tm_detail_octaves;
            float param_240 = m_footprint;
            float3 param_241 = m_wp;
            m_sn = fast::normalize(m_sn + ((m_terrain_detail_normal(param_237, param_238, param_239, param_240, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_detail_keep_map, spvDescriptorSet3.m_terrain_ice_flow) - m_tm_macro_n) * m_tm_unturned(param_241, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_stand_map)));
            m_tm_till_k = m_tm_till * 0.449999988079071044921875;
        }
        bool _28022;
        if (m_tm_vt)
        {
            bool _28027 = true && (m_tm_stones_apart > 0.0);
            bool _28033;
            if (_28027)
            {
                _28033 = m_w[1] > 0.001000000047497451305389404296875;
            }
            else
            {
                _28033 = _28027;
            }
            _28022 = _28033;
        }
        else
        {
            _28022 = true;
        }
        if (_28022)
        {
            float3 m_rd_v = m_tm_view_v;
            float m_rd_cone = fast::max(length(m_rd_v) * m_tm_pix, m_tm_lod_fp);
            m_rd_v = fast::normalize(m_rd_v);
            float3 m_rd_t1 = cross(m_rd_v, m_wn);
            float3 _28057;
            if (dot(m_rd_t1, m_rd_t1) > 9.9999999392252902907785028219223e-09)
            {
                _28057 = fast::normalize(m_rd_t1);
            }
            else
            {
                _28057 = fast::normalize(cross(m_wn, float3(1.0, 0.0, 0.0) + (float3(0.0, 0.0, 1.0) * step(0.89999997615814208984375, abs(m_wn.x)))));
            }
            m_rd_t1 = _28057;
            float3 m_rd_t2 = cross(m_wn, m_rd_t1);
            float3 m_rd_dx = m_rd_t1 * m_rd_cone;
            float3 m_rd_dy = (m_rd_t2 * m_rd_cone) / float3(fast::max(abs(dot(m_rd_v, m_wn)), 0.0500000007450580596923828125));
            m_TmRdNear m_rd_big = m_tm_rd_near_none();
            m_TmRdNear m_rd_chip = m_tm_rd_near_none();
            float _28098;
            if (m_tm_vt)
            {
                _28098 = 0.0;
            }
            else
            {
                _28098 = fast::clamp(m_w[0], 0.0, 1.0) * (1.0 - smoothstep(0.550000011920928955078125, 0.7200000286102294921875, m_wn.y));
            }
            float m_rd_face = _28098;
            float m_rd_scree = (fast::clamp(m_w[1], 0.0, 1.0) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.25, m_tm_sand_all))) * (m_tm_vt ? m_tm_stones_apart : 1.0);
            float _28128;
            if ((*spvDescriptorSet3.material).m_tm_scree_blocks_distance > 0.0)
            {
                _28128 = smoothstep(0.800000011920928955078125 * (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, m_tm_cam_d);
            }
            else
            {
                _28128 = 1.0;
            }
            float m_rd_blocks = _28128;
            if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
            {
                float param_242 = m_tm_pix;
                m_rd_scree *= (1.0 - m_tm_vt_stones_apart(param_242, (*spvDescriptorSet3.material)));
            }
            float3 m_rd_p = m_wp;
            float m_rd_fp = fast::max(length(m_rd_dx), length(m_rd_dy));
            bool _28164 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
            bool _28170;
            if (!_28164)
            {
                _28170 = m_tm_vt && false;
            }
            else
            {
                _28170 = _28164;
            }
            float _28171;
            if (_28170)
            {
                _28171 = 0.0;
            }
            else
            {
                _28171 = (((0.300000011920928955078125 * (*spvDescriptorSet3.material).m_tm_rock_detail_scale) * m_rd_scree) * m_rd_blocks) * (1.0 - smoothstep(0.02999999932944774627685546875, 0.07999999821186065673828125, m_rd_fp / (*spvDescriptorSet3.material).m_tm_rock_detail_scale));
            }
            float m_rd_h = _28171;
            if (m_rd_h > 0.00200000009499490261077880859375)
            {
                float param_243 = m_rd_fp / (*spvDescriptorSet3.material).m_tm_rock_detail_scale;
                float param_244 = 0.180000007152557373046875;
                float3 param_245 = m_wp;
                float3 param_246 = m_wn;
                float3 param_247 = m_rd_v;
                float param_248 = m_rd_h;
                float param_249 = 0.5;
                float param_250 = m_tm_rd_clamp(param_243, param_244);
                float param_251 = m_rd_fp;
                float3 param_252 = relief_sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                float param_253 = m_rd_cone;
                m_TmRdNear param_254 = m_rd_big;
                m_TmRdNear param_255 = m_rd_chip;
                float param_256;
                float param_257;
                float3 _28225 = m_tm_rd_pom(param_245, param_246, param_247, param_248, param_249, param_250, param_251, param_252, param_253, param_254, param_255, param_256, param_257, (*spvDescriptorSet3.material));
                m_rd_big = param_254;
                m_rd_chip = param_255;
                float m_rd_depth = param_256;
                float m_rd_sun = param_257;
                m_rd_p = _28225;
                sun_shadow *= m_rd_sun;
            }
            float3 param_258 = m_rd_p;
            float3 param_259 = m_wn;
            float3 param_260 = m_sn;
            float param_261 = m_rd_face;
            float param_262 = m_rd_scree;
            float param_263 = m_rd_blocks;
            float3 param_264 = m_rd_dx;
            float3 param_265 = m_rd_dy;
            m_TmRdNear param_266 = m_rd_big;
            m_TmRdNear param_267 = m_rd_chip;
            float param_268;
            float3 _28255 = m_tm_rock_detail(param_258, param_259, param_260, param_261, param_262, param_263, param_264, param_265, param_266, param_267, param_268, (*spvDescriptorSet3.material));
            m_rd_big = param_266;
            m_rd_chip = param_267;
            float m_rd_shade = param_268;
            m_sn = _28255;
            m_albedo *= m_rd_shade;
            if (m_rd_scree > 0.001000000047497451305389404296875)
            {
                float3 param_269 = m_rd_p;
                float param_270 = fast::max(length(m_rd_dx), length(m_rd_dy)) / (*spvDescriptorSet3.material).m_tm_rock_detail_scale;
                m_TmRdNear param_271 = m_rd_big;
                m_TmRdNear param_272 = m_rd_chip;
                float3 _28281 = m_tm_rd_stone_color(param_269, param_270, param_271, param_272, (*spvDescriptorSet3.material));
                m_rd_big = param_271;
                m_rd_chip = param_272;
                m_albedo *= mix(float3(1.0), _28281, float3(m_rd_scree * m_rd_blocks));
            }
        }
        else
        {
            if (m_tm_vt && (m_tm_stones_apart > 0.0))
            {
                float _28302;
                if ((*spvDescriptorSet3.material).m_tm_scree_blocks_distance > 0.0)
                {
                    _28302 = smoothstep(0.800000011920928955078125 * (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, m_tm_cam_d);
                }
                else
                {
                    _28302 = 1.0;
                }
                float m_rd_blocks_1 = _28302;
                m_albedo *= (1.0 + ((((0.25 * m_tm_stones_apart) * fast::clamp(m_w[1], 0.0, 1.0)) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.25, m_tm_sand_all))) * m_rd_blocks_1));
            }
        }
        bool _28347;
        if (true)
        {
            bool _28333 = in.m_tm_cl_p.w > 0.0;
            bool _28340;
            if (!_28333)
            {
                _28340 = in.m_tm_cl_n.w > 0.0;
            }
            else
            {
                _28340 = _28333;
            }
            bool _28346;
            if (!_28340)
            {
                _28346 = in.m_tm_cl_kj > 0.0;
            }
            else
            {
                _28346 = _28340;
            }
            _28347 = _28346;
        }
        else
        {
            _28347 = true;
        }
        if (_28347)
        {
            float m_cl_fp_1 = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
            float m_cl_eta_1 = 1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_cl_fp_1);
            float3 m_cl_kk_1 = (float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj) * m_cl_eta_1) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_cl_fp_1));
            float3 _28379;
            if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
            {
                _28379 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_sun].xyz;
            }
            else
            {
                _28379 = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
            }
            float3 m_cl_l = _28379;
            float m_cl_k = (m_cl_kk_1.x + m_cl_kk_1.y) + m_cl_kk_1.z;
            bool _28403 = dot(m_cl_l, m_cl_l) > 0.5;
            bool _28421;
            if (_28403)
            {
                bool _28409 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
                bool _28420;
                if (!_28409)
                {
                    _28420 = dot(m_tm_vt ? m_sn : m_tm_cl_lit_n, m_cl_l) > 0.0;
                }
                else
                {
                    _28420 = _28409;
                }
                _28421 = _28420;
            }
            else
            {
                _28421 = _28403;
            }
            bool _28428;
            if (_28421)
            {
                _28428 = m_cl_k > (0.5 * m_cl_fp_1);
            }
            else
            {
                _28428 = _28421;
            }
            if (_28428)
            {
                float3 m_cl_ll = fast::normalize(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)) * m_cl_l);
                float m_cl_j = fract(52.98291778564453125 * fract(dot(gl_FragCoord.xy, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
                float3 m_cl_b = fast::normalize(in.m_tm_cl_n.xyz);
                bool _28468;
                if (!false)
                {
                    bool _28466;
                    if (m_tm_vt)
                    {
                        _28466 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_sun])[3u] > 0.5;
                    }
                    else
                    {
                        _28466 = m_tm_vt;
                    }
                    _28468 = _28466 && true;
                }
                else
                {
                    _28468 = false;
                }
                float m_cl_v;
                if (_28468)
                {
                    float3 param_273 = m_cl_b;
                    float3 param_274 = m_cl_ll;
                    float param_275 = m_tm_cl_hz;
                    m_cl_v = m_tm_cl_horizon_lit(param_273, param_274, param_275);
                }
                else
                {
                    float3 param_276 = in.m_tm_cl_p.xyz;
                    float3 param_277 = m_cl_b;
                    float3 param_278 = m_cl_kk_1;
                    float3 param_279 = m_cl_ll;
                    float param_280 = m_cl_fp_1;
                    float param_281 = (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u) ? 0.5 : m_cl_j;
                    bool param_282 = ((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u;
                    m_cl_v = m_tm_cl_shadow(param_276, param_277, param_278, param_279, param_280, param_281, param_282, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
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
            float2 _28547;
            if (m_bk_ax.y > 0.5)
            {
                _28547 = m_bk_n.xz;
            }
            else
            {
                float2 _28557;
                if (abs(m_bk_ax.x) > 0.5)
                {
                    _28557 = m_bk_n.zy;
                }
                else
                {
                    _28557 = m_bk_n.xy;
                }
                _28547 = _28557;
            }
            float2 m_bk_nn = _28547;
            bake_output0 = float4(sqrt(fast::clamp(m_albedo, float3(0.0), float3(1.0))), 1.0);
            bake_output1 = float4((m_bk_nn * 0.5) + float2(0.5), fast::clamp(m_rough, 0.0, 1.0), fast::clamp(m_porosity, 0.0, 1.0));
            bake_output2 = float4(m_tm_rock_b, fast::max(m_tm_stone_b - m_tm_rock_b, 0.0), m_tm_sand_b, fast::clamp(m_tm_bare_g, 0.0, 1.0));
            float _28598;
            if (inv_view_matrix[2].y > 0.5)
            {
                _28598 = 1.0 - abs((2.0 * fract((m_wp.y * (*spvDescriptorSet1.scene_data_block).data.projection_matrix[0].x) * 0.25)) - 1.0);
            }
            else
            {
                _28598 = fast::clamp((dot(inv_view_matrix[3].xyz - m_wp, inv_view_matrix[2].xyz) * (*spvDescriptorSet1.scene_data_block).data.projection_matrix[0].x) * 0.5, 0.0, 1.0);
            }
            float m_bk_d = _28598;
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
                    float2 param_283 = m_wp.xz;
                    float3 param_284;
                    float3 _28695 = m_tm_gc_cover(param_283, param_284, (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_tm_gc_far, spvDescriptorSet3.m_tm_gc_near);
                    float3 m_gc_type_col = param_284;
                    float3 m_gc_cov = _28695 * m_gc_hid;
                    if (fast::max(m_gc_cov.x, fast::max(m_gc_cov.y, m_gc_cov.z)) > 0.0)
                    {
                        float2 param_285 = m_wp.xz * 0.89999997615814208984375;
                        float2 param_286 = (m_wp.xz * 3.099999904632568359375) + float2(7.0);
                        float m_gc_patch = (0.699999988079071044921875 + (0.449999988079071044921875 * m_tm_gc_noise(param_285))) + (0.20000000298023223876953125 * (m_tm_gc_noise(param_286) - 0.5));
                        m_gc_cov *= m_gc_patch;
                        float2 param_287 = (m_wp.xz * 0.60000002384185791015625) + float2(3.0);
                        float2 param_288 = (m_wp.xz * 1.7000000476837158203125) + float2(11.0);
                        float m_gc_rag = (m_tm_gc_noise(param_287) - 0.5) + (0.60000002384185791015625 * (m_tm_gc_noise(param_288) - 0.5));
                        m_gc_cov *= smoothstep(float3(0.0), float3(1.0), (m_gc_cov * 8.0) + float3(1.5 * m_gc_rag));
                        float2 param_289 = (m_wp.xz * 5.30000019073486328125) + float2(1.0);
                        float m_gc_clump = 0.85000002384185791015625 + (0.300000011920928955078125 * m_tm_gc_noise(param_289));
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
                            float _28907;
                            float m_tone;
                            float3 m_gn;
                            float param_293;
                            float3 param_294;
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
                                    float2 param_290 = m_wp.xz;
                                    float param_291 = m_s;
                                    float param_292 = m_cov;
                                    float _28921 = m_tm_gc_grain(param_290, param_291, param_292, param_293, param_294);
                                    m_tone = param_293;
                                    m_gn = param_294;
                                    _28907 = _28921;
                                }
                                else
                                {
                                    _28907 = 0.0;
                                }
                                float m_hit = _28907;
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
            float3 param_295 = m_wp;
            float3 param_296 = m_albedo;
            float3 _29024 = m_grass_ground(param_295, param_296, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_crop_ground_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_crop_ground_plots, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_forest_floor_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet3.m_forest_scan_leaves, spvDescriptorSet3.m_forest_scan_needles, spvDescriptorSet3.m_forest_scan_moss, spvDescriptorSet3.m_grass_graze_map, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map, spvDescriptorSet3.m_grass_ground_litter, spvDescriptorSet3.m_grass_mow_map, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_grass_mow_state, spvDescriptorSet3.m_terrain_climate_map);
            m_albedo = mix(_29024, m_albedo, float3(m_tm_bare_g));
            if (m_tm_till_k > 0.0)
            {
                float3 _29035;
                if (m_tm_vt)
                {
                    _29035 = m_tm_turf_less;
                }
                else
                {
                    _29035 = m_alb[1];
                }
                m_albedo = mix(m_albedo, _29035, float3(m_tm_till_k));
            }
            float3 param_297 = m_wp;
            float3 param_298 = m_albedo;
            float3 param_299 = inv_view_matrix[3].xyz;
            m_albedo = mix(m_vegetation_far(param_297, param_298, param_299, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_vegetation_far_map), m_albedo, float3(m_tm_bare_g));
            float _29066;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_near_radius])[0u] > 0.0)
            {
                _29066 = fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_near_radius])[0u] - (*spvDescriptorSet3.material).m_tm_far_fade, 0.0);
            }
            else
            {
                _29066 = (*spvDescriptorSet3.material).m_tm_far_start;
            }
            float m_tm_fs = _29066;
            uint param_300 = 7u;
            bool _29084 = !sc_region_off(param_300, draw_call);
            bool _29093;
            if (_29084)
            {
                _29093 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect])[2u] > 0.0;
            }
            else
            {
                _29093 = _29084;
            }
            if (_29093)
            {
                float m_far_t = smoothstep(m_tm_fs, m_tm_fs + (*spvDescriptorSet3.material).m_tm_far_fade, length(m_wp - inv_view_matrix[3].xyz));
                float2 m_cuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect].zw;
                bool _29125 = m_far_t > 0.0;
                bool _29131;
                if (_29125)
                {
                    _29131 = all(m_cuv >= float2(0.0));
                }
                else
                {
                    _29131 = _29125;
                }
                bool _29137;
                if (_29131)
                {
                    _29137 = all(m_cuv <= float2(1.0));
                }
                else
                {
                    _29137 = _29131;
                }
                if (_29137)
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
                    float3 param_301 = (m_wp * 0.082999996840953826904296875) + float3(5.0);
                    float m_tm_cv1 = m_tm_vn(param_301);
                    float3 param_302 = (m_wp * 0.5) + float3(9.0);
                    float m_tm_cv2 = m_tm_vn(param_302);
                    float _29254;
                    if (false)
                    {
                        _29254 = 0.5;
                    }
                    else
                    {
                        float3 param_303 = (m_wp * 2.5) + float3(13.0);
                        _29254 = mix(m_tm_vn(param_303), 0.5, smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, m_tm_hb_fp));
                    }
                    float m_tm_cv3 = _29254;
                    m_cover_lin *= (((0.800000011920928955078125 + (0.4000000059604644775390625 * m_tm_cv1)) * (0.86000001430511474609375 + (0.2800000011920928955078125 * m_tm_cv2))) * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_tm_cv3)));
                    m_cover_lin *= mix(float3(1.059999942779541015625, 1.0, 0.86000001430511474609375), float3(0.949999988079071044921875, 1.0, 1.08000004291534423828125), float3(m_tm_cv1));
                    float m_tm_ca = m_cover.w * smoothstep(0.20000000298023223876953125, 0.5, (0.4000000059604644775390625 * m_tm_cv1) + (0.60000002384185791015625 * m_tm_cv2));
                    m_albedo = mix(m_albedo, mix(m_tm_bare, m_cover_lin, float3(mix(m_cover.w, m_tm_ca, 0.60000002384185791015625))), float3(m_far_t));
                    m_tm_far_t = m_far_t;
                    m_tm_far_cover = m_cover.w;
                }
            }
            float3 param_304 = m_wp;
            m_tm_exposed = m_ground_deform_exposed(param_304, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            if (m_tm_exposed > 0.0)
            {
                float _29321;
                if (false)
                {
                    _29321 = 0.5;
                }
                else
                {
                    float3 param_305 = (m_wp * 6.0) + float3(11.0);
                    _29321 = m_tm_vn(param_305);
                }
                m_tm_exposed = fast::clamp(m_tm_exposed * (0.75 + (0.5 * _29321)), 0.0, 1.0);
                m_albedo = mix(m_albedo, m_tm_soil_1, float3(m_tm_exposed));
            }
            if (m_tm_gully > 0.0)
            {
                m_albedo = mix(m_albedo, m_tm_stand_bare * 0.7799999713897705078125, float3(m_tm_gully));
                m_rough = mix(m_rough, m_rough * 0.85000002384185791015625, m_tm_gully);
            }
            uint param_306 = 5u;
            bool _29358 = !sc_region_off(param_306, draw_call);
            bool _29366;
            if (_29358)
            {
                _29366 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u] > 0.0;
            }
            else
            {
                _29366 = _29358;
            }
            if (_29366)
            {
                float2 m_suv_1 = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].zw;
                bool _29386 = all(m_suv_1 > float2(0.0));
                bool _29392;
                if (_29386)
                {
                    _29392 = all(m_suv_1 < float2(1.0));
                }
                else
                {
                    _29392 = _29386;
                }
                if (_29392)
                {
                    float4 m_st = spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_suv_1, level(0.0));
                    float2 m_sedge = fast::min(m_suv_1, float2(1.0) - m_suv_1);
                    float m_sfade = smoothstep(0.0, 0.0599999986588954925537109375, fast::min(m_sedge.x, m_sedge.y));
                    float m_sground = (((1.0 - m_w[0]) * (1.0 - m_w[4])) * smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_tm_macro_n.y)) * m_sfade;
                    bool _29443;
                    if (false)
                    {
                        bool _29435 = (m_st.x > 0.0) && (m_sground > 0.0);
                        bool _29442;
                        if (!_29435)
                        {
                            _29442 = m_st.y > 0.0;
                        }
                        else
                        {
                            _29442 = _29435;
                        }
                        _29443 = _29442;
                    }
                    else
                    {
                        _29443 = false;
                    }
                    if (_29443)
                    {
                        needs_full_hit_unused = true;
                    }
                    bool _29451;
                    if (false)
                    {
                        _29451 = m_st.x > 0.0;
                    }
                    else
                    {
                        _29451 = false;
                    }
                    if (_29451 && (m_sground > 0.0))
                    {
                        float m_tr = smoothstep(0.12999999523162841796875, 0.62999999523162841796875, m_st.x) * m_sground;
                        float m_tdamp = 0.1599999964237213134765625 * smoothstep(0.5, 0.89999997615814208984375, m_st.x);
                        m_albedo = mix(m_albedo, mix(m_tm_stand_bare, float3(0.085000000894069671630859375, 0.061999998986721038818359375, 0.0419999994337558746337890625), float3(0.64999997615814208984375)) * mix(1.0, 0.62000000476837158203125, m_tdamp), float3(m_tr));
                        m_rough = mix(m_rough, m_rough * mix(0.89999997615814208984375, 0.699999988079071044921875, m_tdamp), m_tr);
                        m_sn = fast::normalize(mix(m_sn, m_tm_macro_n, float3(0.550000011920928955078125 * m_tr)));
                    }
                    bool _29498;
                    if (true)
                    {
                        _29498 = m_st.x > 0.0;
                    }
                    else
                    {
                        _29498 = true;
                    }
                    if (_29498 && (m_sground > 0.0))
                    {
                        float3 param_307 = (m_wp * float3(2.2000000476837158203125, 0.0, 2.2000000476837158203125)) + float3(31.0);
                        float m_tn = m_tm_vn(param_307);
                        float3 param_308 = (m_wp * 9.0) + float3(5.0);
                        float m_tr_1 = smoothstep(0.2800000011920928955078125, 0.4799999892711639404296875, (m_st.x + ((m_tn - 0.5) * 0.4000000059604644775390625)) + ((m_tm_vn(param_308) - 0.5) * 0.1500000059604644775390625)) * m_sground;
                        float3 param_309 = (m_wp * 2.2999999523162841796875) + float3(9.1000003814697265625);
                        float3 m_tpack = mix(m_tm_stand_bare, float3(0.085000000894069671630859375, 0.061999998986721038818359375, 0.0419999994337558746337890625), float3(0.64999997615814208984375)) * (0.85000002384185791015625 + (0.300000011920928955078125 * m_tm_vn(param_309)));
                        float3 param_310 = (m_wp * 0.699999988079071044921875) + float3(4.400000095367431640625);
                        float3 param_311 = m_wp * 3.099999904632568359375;
                        float m_tdamp_1 = smoothstep(0.550000011920928955078125, 0.75, (m_tm_vn(param_310) * 0.699999988079071044921875) + (m_tm_vn(param_311) * 0.300000011920928955078125)) * smoothstep(0.5, 0.89999997615814208984375, m_st.x);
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
                        float3 param_312 = (m_wp * 14.0) + float3(2.0);
                        m_albedo *= mix(1.0, 0.7200000286102294921875 + (0.20000000298023223876953125 * m_tm_vn(param_312)), m_tedge);
                        float3 m_hq = m_wp * 5.5;
                        float3 param_313 = m_hq + float3(17.0);
                        float m_h0 = m_tm_vn(param_313);
                        float3 param_314 = (m_hq + float3(0.10999999940395355224609375, 0.0, 0.0)) + float3(17.0);
                        float m_hx = m_tm_vn(param_314);
                        float3 param_315 = (m_hq + float3(0.0, 0.0, 0.10999999940395355224609375)) + float3(17.0);
                        float m_hz = m_tm_vn(param_315);
                        float2 m_hgrad = (float2(m_hx - m_h0, m_hz - m_h0) / float2(0.0199999995529651641845703125)) * 0.01200000010430812835693359375;
                        m_sn = fast::normalize((m_sn + float3(m_tbank.x, 0.0, m_tbank.y)) - (float3(m_hgrad.x, 0.0, m_hgrad.y) * smoothstep(0.4000000059604644775390625, 0.89999997615814208984375, m_tr_1)));
                        m_albedo *= mix(1.0, 0.85000002384185791015625 + (0.300000011920928955078125 * m_h0), 0.60000002384185791015625 * m_tr_1);
                        float3 param_316 = (m_wp * 38.0) + float3(29.0);
                        float m_tgrit = m_tm_vn(param_316);
                        float m_tgr = (1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_tm_hb_fp)) * m_tr_1;
                        float _29754;
                        if (m_tgrit > 0.7200000286102294921875)
                        {
                            _29754 = 1.35000002384185791015625;
                        }
                        else
                        {
                            _29754 = (m_tgrit < 0.25) ? 0.699999988079071044921875 : 1.0;
                        }
                        m_albedo *= mix(1.0, _29754, 0.699999988079071044921875 * m_tgr);
                    }
                    float _29768;
                    if (false)
                    {
                        _29768 = 0.0;
                    }
                    else
                    {
                        float3 param_317 = m_wp;
                        float param_318 = m_st.w;
                        float2 param_319 = m_suv_1;
                        float param_320 = m_tm_macro_n.y;
                        _29768 = m_tm_turned_cover(param_317, param_318, param_319, param_320);
                    }
                    float m_turned = _29768;
                    float m_tscan = (0.0 * smoothstep(0.0, 0.300000011920928955078125, m_st.w)) * fast::clamp((m_w[2] + m_w[3]) / fast::max((((m_w[0] + m_w[1]) + m_w[2]) + m_w[3]) + m_w[4], 0.001000000047497451305389404296875), 0.0, 1.0);
                    bool _29817;
                    if (false)
                    {
                        _29817 = m_st.y > 0.0;
                    }
                    else
                    {
                        _29817 = false;
                    }
                    bool _29824;
                    if (_29817)
                    {
                        _29824 = fast::max(m_sground, m_turned) > 0.0;
                    }
                    else
                    {
                        _29824 = _29817;
                    }
                    if (_29824)
                    {
                        float _29831;
                        if (m_st.w > 0.0)
                        {
                            _29831 = m_turned;
                        }
                        else
                        {
                            _29831 = (smoothstep(0.180000007152557373046875, 0.63999998569488525390625, 0.5 * (0.60000002384185791015625 + (0.5 * m_st.y))) * smoothstep(0.0, 0.25, m_st.y)) * m_sground;
                        }
                        float m_rt = _29831;
                        float3 m_humus = mix(float3(0.071120001375675201416015625, 0.053410001099109649658203125, 0.03813000023365020751953125), m_tm_stand_bare * 0.75, float3((1.0 - m_st.y) * 0.60000002384185791015625));
                        m_humus = mix(m_humus, m_tm_stand_bare, float3(m_tscan));
                        float m_tlight = mix(0.839999973773956298828125, fast::clamp(dot(m_tm_stand_bare, float3(0.333000004291534423828125)) / 0.06626699864864349365234375, 0.300000011920928955078125, 2.5), m_tscan);
                        float3 param_321 = m_wp;
                        float param_322 = m_st.z;
                        float param_323 = 1.0;
                        m_humus = mix(m_humus, m_tm_burn_tint(param_321, param_322, param_323) * m_tlight, float3(m_st.z * smoothstep(0.0, 0.300000011920928955078125, m_st.w)));
                        m_albedo = mix(m_albedo, m_humus, float3(m_rt * mix(0.550000011920928955078125, 1.0, m_st.y)));
                        m_rough = mix(m_rough, mix(0.9700000286102294921875, 0.800000011920928955078125, 0.5 * m_st.y), m_rt);
                    }
                    bool _29916;
                    if (true)
                    {
                        _29916 = m_st.y > 0.0;
                    }
                    else
                    {
                        _29916 = true;
                    }
                    bool _29923;
                    if (_29916)
                    {
                        _29923 = fast::max(m_sground, m_turned) > 0.0;
                    }
                    else
                    {
                        _29923 = _29916;
                    }
                    if (_29923)
                    {
                        float3 param_324 = (m_wp * 0.60000002384185791015625) + float3(23.0);
                        float3 param_325 = (m_wp * 2.099999904632568359375) + float3(3.0);
                        float m_rp = (m_tm_vn(param_324) * 0.60000002384185791015625) + (m_tm_vn(param_325) * 0.4000000059604644775390625);
                        float m_rt_1 = (smoothstep(0.319999992847442626953125, 0.5, m_rp * (0.60000002384185791015625 + (0.5 * m_st.y))) * smoothstep(0.0, 0.25, m_st.y)) * m_sground;
                        m_rt_1 = (m_st.w > 0.0) ? m_turned : m_rt_1;
                        if (m_rt_1 > 0.0)
                        {
                            float m_e = 0.0199999995529651641845703125;
                            float3 m_cq = m_wp * 7.0;
                            float3 param_326 = m_cq;
                            float3 param_327 = (m_cq * 2.2999999523162841796875) + float3(5.0);
                            float m_c0 = m_tm_vn(param_326) + (0.5 * m_tm_vn(param_327));
                            float3 param_328 = m_cq + float3(m_e * 7.0, 0.0, 0.0);
                            float3 param_329 = ((m_cq + float3(m_e * 7.0, 0.0, 0.0)) * 2.2999999523162841796875) + float3(5.0);
                            float m_cx = m_tm_vn(param_328) + (0.5 * m_tm_vn(param_329));
                            float3 param_330 = m_cq + float3(0.0, 0.0, m_e * 7.0);
                            float3 param_331 = ((m_cq + float3(0.0, 0.0, m_e * 7.0)) * 2.2999999523162841796875) + float3(5.0);
                            float m_cz = m_tm_vn(param_330) + (0.5 * m_tm_vn(param_331));
                            float2 m_cg = (float2(m_cx - m_c0, m_cz - m_c0) / float2(m_e)) * 0.0500000007450580596923828125;
                            float m_fresh = m_st.y;
                            float3 m_humus_1 = mix(float3(0.061999998986721038818359375, 0.0460000000894069671630859375, 0.032999999821186065673828125), float3(0.10999999940395355224609375, 0.085000000894069671630859375, 0.0599999986588954925537109375), float3(smoothstep(0.60000002384185791015625, 1.39999997615814208984375, m_c0)));
                            m_humus_1 = mix(m_humus_1, m_tm_stand_bare * 0.75, float3((1.0 - m_fresh) * 0.60000002384185791015625));
                            float3 param_332 = (m_wp * 1.7000000476837158203125) + float3(61.0);
                            float m_sod = smoothstep(1.0499999523162841796875, 1.25, m_c0) * smoothstep(0.4000000059604644775390625, 0.60000002384185791015625, m_tm_vn(param_332));
                            m_humus_1 = mix(m_humus_1, m_albedo * float3(0.800000011920928955078125, 0.699999988079071044921875, 0.550000011920928955078125), float3((m_sod * 0.699999988079071044921875) * (1.0 - smoothstep(0.5, 0.89999997615814208984375, m_st.w))));
                            m_humus_1 = mix(m_humus_1, m_tm_stand_bare, float3(m_tscan));
                            float m_tlight_1 = mix(mix(0.75, 1.25, smoothstep(0.60000002384185791015625, 1.39999997615814208984375, m_c0)), fast::clamp(dot(m_tm_stand_bare, float3(0.333000004291534423828125)) / 0.06626699864864349365234375, 0.300000011920928955078125, 2.5), m_tscan);
                            float3 param_333 = m_wp;
                            float param_334 = m_st.z;
                            float param_335 = 1.0;
                            m_humus_1 = mix(m_humus_1, m_tm_burn_tint(param_333, param_334, param_335) * m_tlight_1, float3(m_st.z * smoothstep(0.0, 0.300000011920928955078125, m_st.w)));
                            m_albedo = mix(m_albedo, m_humus_1, float3(m_rt_1 * mix(0.550000011920928955078125, 1.0, m_fresh)));
                            m_rough = mix(m_rough, mix(0.9700000286102294921875, 0.800000011920928955078125, m_fresh * smoothstep(1.0, 0.5, m_c0)), m_rt_1);
                            m_sn = fast::normalize(m_sn - (((float3(m_cg.x, 0.0, m_cg.y) * m_rt_1) * mix(0.4000000059604644775390625, 1.0, m_fresh)) * mix(1.0, 0.3499999940395355224609375, m_tscan)));
                        }
                    }
                }
            }
            uint param_336 = 5u;
            bool _30145 = !sc_region_off(param_336, draw_call);
            bool _30154;
            if (_30145)
            {
                _30154 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect])[2u] > 0.0;
            }
            else
            {
                _30154 = _30145;
            }
            if (_30154)
            {
                float2 m_fuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect].zw;
                bool _30174 = all(m_fuv >= float2(0.0));
                bool _30180;
                if (_30174)
                {
                    _30180 = all(m_fuv <= float2(1.0));
                }
                else
                {
                    _30180 = _30174;
                }
                if (_30180)
                {
                    float3 m_fr = spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv, level(0.0)).xyz;
                    float2 m_fe = fast::min(m_fuv, float2(1.0) - m_fuv);
                    float m_fg = (m_fr.x * smoothstep(0.0, 0.1500000059604644775390625, fast::min(m_fe.x, m_fe.y))) * smoothstep(0.64999997615814208984375, 0.85000002384185791015625, m_wn.y);
                    if (m_fg > 0.0)
                    {
                        float m_fdx = 3.0 / float(int2(spvDescriptorSet3.m_terrain_frost_map.get_width(), spvDescriptorSet3.m_terrain_frost_map.get_height()).x);
                        float2 _30225;
                        if (false)
                        {
                            _30225 = float2(0.0);
                        }
                        else
                        {
                            _30225 = float2(spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv + float2(m_fdx, 0.0)), level(0.0)).z - spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv - float2(m_fdx, 0.0)), level(0.0)).z, spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv + float2(0.0, m_fdx)), level(0.0)).z - spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv - float2(0.0, m_fdx)), level(0.0)).z);
                        }
                        float2 m_fdh = _30225;
                        m_fdh *= (0.300000011920928955078125 / ((2.0 * m_fdx) * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect])[2u]));
                        m_sn = fast::normalize(m_sn - (float3(m_fdh.x, 0.0, m_fdh.y) * smoothstep(0.0, 0.1500000059604644775390625, fast::min(m_fe.x, m_fe.y))));
                        float _30295;
                        if (false)
                        {
                            _30295 = 0.5;
                        }
                        else
                        {
                            float3 param_337 = (m_wp * 2.2999999523162841796875) + float3(61.0);
                            _30295 = m_tm_vn(param_337);
                        }
                        float m_fn = _30295;
                        float _30307;
                        if (false)
                        {
                            _30307 = 0.660000026226043701171875;
                        }
                        else
                        {
                            float3 param_338 = (m_wp * 0.89999997615814208984375) + float3(23.0);
                            _30307 = m_tm_vn(param_338);
                        }
                        float m_fm = _30307;
                        float m_centre = (1.0 - smoothstep(0.0500000007450580596923828125, 0.64999997615814208984375, m_fr.y + (0.20000000298023223876953125 * (m_fn - 0.5)))) * m_fg;
                        float m_border = smoothstep(0.3499999940395355224609375, 0.949999988079071044921875, m_fr.y) * m_fg;
                        float _30336;
                        if (false)
                        {
                            _30336 = 0.5;
                        }
                        else
                        {
                            float3 param_339 = (m_wp * 19.0) + float3(7.0);
                            _30336 = m_tm_vn(param_339);
                        }
                        float m_grain = _30336;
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
            uint param_340 = 5u;
            bool _30397 = !sc_region_off(param_340, draw_call);
            bool _30406;
            if (_30397)
            {
                _30406 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect])[2u] > 0.0;
            }
            else
            {
                _30406 = _30397;
            }
            if (_30406)
            {
                float2 m_kuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect].zw;
                bool _30426 = all(m_kuv >= float2(0.0));
                bool _30432;
                if (_30426)
                {
                    _30432 = all(m_kuv <= float2(1.0));
                }
                else
                {
                    _30432 = _30426;
                }
                if (_30432)
                {
                    float2 m_k_1 = spvDescriptorSet3.m_rock_contact_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_kuv, level(0.0)).xy;
                    if (fast::max(m_k_1.x, m_k_1.y) > 0.0)
                    {
                        float _30452;
                        if (false)
                        {
                            _30452 = 0.5;
                        }
                        else
                        {
                            float3 param_341 = (m_wp * 3.099999904632568359375) + float3(17.0);
                            _30452 = m_tm_vn(param_341);
                        }
                        float m_kn = _30452;
                        float m_soft = smoothstep(0.5, 0.85000002384185791015625, m_wn.y);
                        float m_damp = smoothstep(0.0, 0.800000011920928955078125, m_k_1.x * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_kn))) * m_soft;
                        float _30480;
                        if (false)
                        {
                            _30480 = 0.5;
                        }
                        else
                        {
                            float3 param_342 = (m_wp * 7.30000019073486328125) + float3(5.0);
                            _30480 = m_tm_vn(param_342);
                        }
                        float m_fines = smoothstep(0.1500000059604644775390625, 0.85000002384185791015625, m_k_1.y * (0.699999988079071044921875 + (0.60000002384185791015625 * _30480))) * m_soft;
                        float _30499;
                        if (false)
                        {
                            _30499 = 0.5;
                        }
                        else
                        {
                            float3 param_343 = (m_wp * 38.0) + float3(3.0);
                            _30499 = m_tm_vn(param_343);
                        }
                        float m_grit = _30499;
                        float _30516;
                        if (m_grit > 0.7400000095367431640625)
                        {
                            _30516 = 1.5;
                        }
                        else
                        {
                            _30516 = (m_grit < 0.2199999988079071044921875) ? 0.64999997615814208984375 : 1.0;
                        }
                        float3 m_fcol = (m_albedo * float3(0.7200000286102294921875, 0.62000000476837158203125, 0.4799999892711639404296875)) * _30516;
                        m_albedo = mix(m_albedo, m_fcol, float3(m_fines));
                        m_albedo *= mix(1.0, 0.4199999868869781494140625, m_damp);
                        m_rough = mix(m_rough, m_rough * 0.75, m_damp);
                    }
                }
            }
            uint param_344 = 7u;
            bool _30541 = !sc_region_off(param_344, draw_call);
            bool _30549;
            if (_30541)
            {
                _30549 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect])[2u] > 0.0;
            }
            else
            {
                _30549 = _30541;
            }
            if (_30549)
            {
                float2 m_fuv_1 = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect].zw;
                bool _30569 = all(m_fuv_1 >= float2(0.0));
                bool _30575;
                if (_30569)
                {
                    _30575 = all(m_fuv_1 <= float2(1.0));
                }
                else
                {
                    _30575 = _30569;
                }
                if (_30575)
                {
                    float4 m_fc = spvDescriptorSet3.m_rock_far_cover_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv_1, level(0.0));
                    float2 m_fr_1 = spvDescriptorSet3.m_rock_far_reach_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv_1, level(0.0)).xy * 2040.0;
                    m_fr_1 = (m_fr_1.y > 0.0) ? m_fr_1 : float2(250.0, 700.0);
                    float m_far_k = smoothstep(m_fr_1.x, fast::max(m_fr_1.y, m_fr_1.x + 1.0), length(m_wp - inv_view_matrix[3].xyz));
                    float2 m_edge_1 = fast::min(m_fuv_1, float2(1.0) - m_fuv_1);
                    m_far_k *= smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_edge_1.x, m_edge_1.y));
                    if ((m_fc.w * m_far_k) > 0.0)
                    {
                        float3 param_345 = (m_wp * 0.02999999932944774627685546875) + float3(41.0);
                        float m_k_2 = ((m_fc.w * m_far_k) * 0.800000011920928955078125) * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_tm_vn(param_345)));
                        m_albedo = mix(m_albedo, m_fc.xyz, float3(m_k_2));
                        m_rough = mix(m_rough, fast::max(m_rough, 0.85000002384185791015625), m_k_2);
                    }
                }
            }
            float m_soaked = 0.0;
            bool _30668 = m_w[4] > 0.0;
            bool _30682;
            if (_30668)
            {
                _30682 = ((m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u]) < 0.89999997615814208984375;
            }
            else
            {
                _30682 = _30668;
            }
            if (_30682)
            {
                float3 param_346 = float3(m_wp.x / 23.0, 0.0, m_wp.z / 23.0);
                float m_runup = mix(0.4000000059604644775390625, 0.89999997615814208984375, m_tm_vn(param_346));
                m_soaked = m_w[4] * (1.0 - smoothstep(m_runup * 0.60000002384185791015625, m_runup, (m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u]));
            }
            m_albedo *= mix(1.0, 0.550000011920928955078125, m_soaked);
            m_rough = mix(m_rough, m_rough * 0.449999988079071044921875, m_soaked);
            m_tm_sand_dry = 1.0 - m_soaked;
            m_rough = mix(m_rough, 0.7200000286102294921875, m_tm_gc_any);
            float3 param_347 = m_wp;
            float4 param_348;
            float4 param_349;
            float4 param_350;
            m_ground_mud_prepare(param_347, param_348, param_349, param_350, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_mud_height, spvDescriptorSet3.m_ground_sand_scan_height, spvDescriptorSet3.m_ground_beach_scan_height);
            float4 m_ground_d = param_348;
            float4 m_ground_h4 = param_349;
            float4 m_ground_mud = param_350;
            float _30746;
            if (m_ground_d.w < 0.0)
            {
                _30746 = 1.0;
            }
            else
            {
                _30746 = m_ground_d.w;
            }
            float4 param_351 = m_ground_mud;
            float2 param_352 = float2(m_ground_d.z, _30746);
            float2 param_353 = m_ground_mud_rim(param_351);
            float2 m_gd = m_ground_mud_rim_tint(param_352, param_353);
            m_albedo *= m_gd.x;
            m_rough = fast::clamp(m_rough * m_gd.y, 0.0, 1.0);
            float2 param_354 = m_wp.xz;
            float param_355 = m_ground_d.x;
            float param_356 = m_wn.y;
            float param_357 = m_ground_mud.x;
            m_albedo = fast::min(m_albedo * m_ground_mud_subsoil(param_354, param_355, param_356, param_357), float3(0.89999997615814208984375));
            float3 _30790;
            if (m_ground_mud.x > 0.0)
            {
                float2 param_358 = m_wp.xz;
                float4 param_359 = m_ground_d;
                float4 param_360 = m_ground_h4;
                float param_361 = m_sn.y;
                float param_362 = length(m_tm_dpx);
                _30790 = m_ground_tyre_smear(param_358, param_359, param_360, param_361, param_362, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            }
            else
            {
                _30790 = float3(0.0, 0.0, 1.0);
            }
            float3 m_gts = _30790;
            if (m_gts.z != 1.0)
            {
                m_rough = fast::clamp(m_rough * mix(1.0, m_gts.z, m_ground_mud.x), 0.0199999995529651641845703125, 1.0);
                m_sn = fast::normalize(m_sn - float3(m_gts.x * m_ground_mud.x, 0.0, m_gts.y * m_ground_mud.x));
            }
            float2 param_363 = m_wp.xz;
            float param_364 = length(m_tm_dpx);
            float param_365 = m_wn.y;
            float param_366 = m_tm_sand_b;
            float3 param_367;
            float3 _30850 = m_ground_ripple_far_slope(param_363, param_364, param_365, param_366, param_367, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_ripple_far);
            float3 m_gr_sort = param_367;
            float3 m_gr_far = _30850;
            m_sn = fast::normalize(m_sn - float3(m_gr_far.x, 0.0, m_gr_far.y));
            m_albedo *= (m_gr_sort * m_gr_far.z);
            float4 m_gm6 = m_ground_sand_meta6(draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map);
            if (m_gm6.x > 0.0)
            {
                float2 param_368 = m_wp.xz;
                float2 param_369 = m_wp.xz;
                float param_370 = (m_gm6.x * m_tm_sand_b) * (1.0 - smoothstep(0.0030000000260770320892333984375, 0.008000000379979610443115234375, abs(m_ground_deform_relief(param_368, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map))));
                float param_371 = m_gm6.z;
                float param_372 = length(m_tm_dpx);
                float param_373;
                float2 _30898 = m_ground_rain_pits(param_369, param_370, param_371, param_372, param_373);
                float m_gpt = param_373;
                float2 m_gps = _30898;
                m_albedo *= m_gpt;
                m_sn = fast::normalize(m_sn - float3(m_gps.x, 0.0, m_gps.y));
            }
            float m_metallic = 0.0;
            float m_specular = 0.5 * m_tm_gc_spec;
            float3 param_374 = m_wp;
            float param_375 = m_specular;
            float _30919 = m_grass_ground_specular(param_374, param_375, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_crop_ground_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_crop_ground_plots, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map);
            m_specular = mix(_30919, m_specular, m_tm_bare_g);
            m_specular = mix(m_specular, mix(0.5, 0.100000001490116119384765625, m_tm_far_cover), m_tm_far_t);
            m_specular = mix(m_specular, 0.5 * m_tm_gc_spec, m_tm_exposed);
            float3 param_376 = m_wp;
            float m_gwd = m_ground_deform_water(param_376, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            if (m_gwd > 0.0)
            {
                float _30946;
                if (m_ground_mud.y > m_gwd)
                {
                    _30946 = 1.0 - smoothstep(0.0, 0.006000000052154064178466796875, m_ground_mud.y - m_gwd);
                }
                else
                {
                    _30946 = 0.0;
                }
                float m_gring = _30946;
                m_gwd = fast::max(m_gwd - m_ground_mud.y, 0.0);
                float3 param_377 = m_wp;
                float3 param_378 = m_wn;
                m_albedo *= mix(1.0, 0.519999980926513671875, m_gring * (1.0 - fast::clamp(m_ground_wet_at(param_377, param_378, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map).x, 0.0, 1.0)));
                m_rough = mix(m_rough, 0.25, m_gring);
                m_sn = fast::normalize(mix(m_sn, m_wn, float3(0.5 * m_gring)));
                float3 param_379 = m_wp;
                float3 param_380 = m_wn;
                float3 param_381 = m_wp;
                float param_382 = m_gwd;
                float param_383 = m_ground_wet_at(param_379, param_380, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map).x;
                float param_384 = m_ground_deform_water_mud(param_381, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
                float4 m_gwl = m_ground_water_look(param_382, param_383, param_384);
                m_albedo *= m_gwl.x;
                m_rough = mix(m_rough, m_gwl.z, fast::max(m_gwl.y, 0.85000002384185791015625 * m_gwl.w));
                m_specular = mix(m_specular, 0.25, fast::max(m_gwl.y, m_gwl.w));
                m_sn = fast::normalize(mix(m_sn, m_wn, float3(fast::max(m_gwl.y, 0.60000002384185791015625 * m_gwl.w))));
            }
            float3 param_385 = m_wp;
            float3 param_386 = m_wn;
            float4 param_387 = m_ground_mud;
            float param_388 = m_ground_wet_at(param_385, param_386, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map).x;
            float2 param_389 = m_ground_mud_rim(param_387);
            float m_tm_gwet = m_ground_mud_wetness(param_388, param_389);
            float4 m_gm7 = m_ground_sand_meta7(draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map);
            if (m_gm7.z > 0.0)
            {
                float m_gdamp = smoothstep(0.1500000059604644775390625, 0.300000011920928955078125, m_tm_gwet);
                float2 param_390 = m_wp.xz;
                float param_391 = (m_gm7.z * m_gdamp) * m_tm_sand_b;
                float2 param_392 = m_gm7.xy;
                float param_393 = length(m_tm_dpx);
                float param_394;
                float2 _31074 = m_ground_adhesion_warts(param_390, param_391, param_392, param_393, param_394);
                float m_gcap = param_394;
                float2 m_gas = _31074;
                m_sn = fast::normalize(m_sn - float3(m_gas.x, 0.0, m_gas.y));
                m_tm_gwet *= (1.0 - (0.800000011920928955078125 * m_gcap));
            }
            float2 param_395 = m_wp.xz;
            float3 param_396 = m_wp;
            float param_397 = m_ground_contact_shape(param_395, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            float m_tm_wwet = m_weather_wetness_at(param_396, param_397, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_contact_map, spvDescriptorSet3.m_weather_state_map);
            float3 param_398 = m_wp;
            float m_tm_salt = m_weather_salt_at(param_398, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_spray_map) * m_tm_stone_b;
            if (false && (m_tm_salt > 0.0))
            {
                needs_full_hit_unused = true;
            }
            if (true && (m_tm_salt > 0.0))
            {
                float3 param_399 = (m_wp / float3(2.5)) + float3(37.0);
                float3 param_400 = (m_wp.zyx / float3(0.89999997615814208984375)) + float3(53.0);
                float3 param_401 = (m_wp.yxz / float3(0.3499999940395355224609375)) + float3(71.0);
                float3 param_402 = (m_wp / float3(0.039999999105930328369140625)) + float3(89.0);
                float param_403 = m_tm_salt;
                float param_404 = fast::max((*spvDescriptorSet3.material).m_tm_wetness * m_tm_wwet, m_tm_gwet);
                float param_405 = 1.0 - (0.75 * smoothstep(0.25, 0.800000011920928955078125, m_wn.y));
                float param_406 = ((0.5 * m_tm_vn(param_399)) + (0.300000011920928955078125 * m_tm_vn(param_400))) + (0.20000000298023223876953125 * mix(0.5, m_tm_vn(param_401), 1.0 - smoothstep(0.07999999821186065673828125, 0.300000011920928955078125, m_tm_fp0)));
                float param_407 = mix(0.5, m_tm_vn(param_402), 1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_tm_fp0));
                float3 param_408 = m_albedo;
                float param_409 = m_rough;
                float _31181 = m_weather_salt_bloom_apply(param_403, param_404, param_405, param_406, param_407, param_408, param_409);
                m_albedo = param_408;
                m_rough = param_409;
            }
            float param_410 = fast::max((*spvDescriptorSet3.material).m_tm_wetness * m_tm_wwet, m_tm_gwet);
            float param_411 = m_wn.y;
            float param_412 = m_metallic;
            float param_413 = m_porosity;
            float3 param_414 = m_albedo;
            float param_415 = m_rough;
            m_weather_wetness_apply(param_410, param_411, param_412, param_413, param_414, param_415);
            m_albedo = param_414;
            m_rough = param_415;
            m_tm_sand_dry *= (1.0 - smoothstep(0.0500000007450580596923828125, 0.300000011920928955078125, (*spvDescriptorSet3.material).m_tm_wetness * m_tm_wwet));
            float3 param_416 = m_wp;
            float param_417 = m_weather_frost_at(param_416, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_frost_map);
            float param_418 = m_wn.y;
            float3 param_419 = m_albedo;
            float param_420 = m_rough;
            float _31224 = m_weather_frost_apply(param_417, param_418, param_419, param_420);
            m_albedo = param_419;
            m_rough = param_420;
            float3 param_421 = m_wp;
            float2 m_tm_rime = m_weather_rime_at(param_421, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_frost_map) * (1.0 - smoothstep(0.5, 0.85000002384185791015625, m_wn.y));
            if (false)
            {
                if (length(m_tm_rime) > 0.0500000007450580596923828125)
                {
                    needs_full_hit_unused = true;
                }
            }
            else
            {
                float2 param_422 = m_tm_rime;
                float3 param_423 = m_wn;
                float3 param_424 = m_wp;
                float3 param_425 = m_albedo;
                float param_426 = m_rough;
                float _31254 = m_weather_rime_apply(param_422, param_423, param_424, param_425, param_426);
                m_albedo = param_425;
                m_rough = param_426;
            }
            float3 param_427 = m_wp;
            float param_428 = m_wn.y;
            float param_429 = length(fwidth(m_wp.xz));
            float3 param_430 = m_albedo;
            float param_431 = m_rough;
            m_ground_salt_apply(param_427, param_428, param_429, param_430, param_431, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wet_map);
            m_albedo = param_430;
            m_rough = param_431;
            float m_snow = 0.0;
            float m_snow_wet = 0.0;
            float2 m_ground_snow = float2(0.0);
            if (false)
            {
                m_sn = fast::normalize(m_sn);
                bool _31284 = (*spvDescriptorSet3.material).m_tm_snow > 0.0;
                bool _31290;
                if (_31284)
                {
                    float3 param_432 = m_wp;
                    _31290 = m_tm_snow_here(param_432, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                }
                else
                {
                    _31290 = _31284;
                }
                if (_31290)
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
                    float3 param_433 = m_wp;
                    float4 m_snow_s = m_snow_cover_at(param_433, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                    m_ground_snow = float2(fast::clamp(m_snow_s.x * (*spvDescriptorSet3.material).m_tm_snow, 0.0, 1.0), m_snow_s.y);
                    if ((m_snow_s.x * (*spvDescriptorSet3.material).m_tm_snow) <= 0.0)
                    {
                        m_sn = fast::normalize(m_sn);
                    }
                    else
                    {
                        float3 _31326;
                        if (false)
                        {
                            _31326 = float3(0.0, m_tm_snow_cn_y, 0.0);
                        }
                        else
                        {
                            _31326 = m_tm_cn;
                        }
                        float3 m_snow_cn = _31326;
                        float3 _31335;
                        if (false)
                        {
                            uint param_434 = m_tm_snow_ng.x;
                            _31335 = m_tm_oct_unpack(param_434);
                        }
                        else
                        {
                            _31335 = m_tm_pn;
                        }
                        float3 m_snow_mesh_n = _31335;
                        float3 m_snow_face = (m_snow_mesh_n.y < m_snow_cn.y) ? m_snow_mesh_n : m_snow_cn;
                        float m_snow_slab = m_tm_rock_b * smoothstep(0.800000011920928955078125, 0.920000016689300537109375, m_snow_cn.y);
                        float3 m_snow_n = fast::normalize(mix(m_sn, m_wn, float3(0.75 * fast::max(m_tm_bare_g, m_snow_slab))));
                        float3 _31371;
                        if (false)
                        {
                            uint param_435 = m_tm_snow_ng.y;
                            _31371 = m_tm_oct_unpack(param_435);
                        }
                        else
                        {
                            _31371 = m_tm_cn;
                        }
                        float3 m_snow_hf = _31371;
                        bool _31387;
                        if (true)
                        {
                            _31387 = dot(in.m_tm_proj_n, in.m_tm_proj_n) > 0.25;
                        }
                        else
                        {
                            _31387 = true;
                        }
                        if (_31387)
                        {
                            float3 m_snow_pn = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * in.m_tm_proj_n);
                            m_snow_hf = (m_snow_pn.y < m_snow_hf.y) ? m_snow_pn : m_snow_hf;
                        }
                        float3 param_436 = m_wp;
                        float m_snow_depth = m_snow_pack_at(param_436, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map).x;
                        float m_snow_far = smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_tm_fp0);
                        float3 m_snow_hold = fast::normalize(mix(m_snow_mesh_n, m_snow_hf, float3(fast::max(smoothstep(0.100000001490116119384765625, 1.0, m_snow_depth), m_snow_far))));
                        m_snow_n = fast::normalize(mix(m_snow_n, m_snow_hf, float3(m_snow_far)));
                        float3 param_437 = m_wp;
                        float m_snow_max = mix((*spvDescriptorSet3.material).m_tm_snow_max_slope, fast::max((*spvDescriptorSet3.material).m_tm_snow_max_slope, 80.0), smoothstep(0.100000001490116119384765625, 0.5, m_snow_depth) * (1.0 - m_snow_exposure_at(param_437, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map)));
                        float param_438 = m_snow_s.x * (*spvDescriptorSet3.material).m_tm_snow;
                        float param_439 = m_snow_max;
                        float3 param_440 = m_snow_hold;
                        float3 param_441 = m_snow_n;
                        float3 param_442 = m_wp;
                        float3 param_443 = m_snow_face;
                        float param_444 = m_tm_fp0;
                        m_snow = m_snow_cover_weight(param_438, param_439, param_440, param_441, param_442, param_443, param_444, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map);
                        float3 param_445 = m_wp;
                        m_snow *= (1.0 - m_snow_recess_at(param_445, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map));
                        m_snow_wet = m_snow_s.z;
                        float param_446 = m_snow;
                        float param_447 = m_snow_s.y;
                        float param_448 = m_snow_wet;
                        float3 param_449 = m_albedo;
                        float param_450 = m_rough;
                        float param_451 = m_metallic;
                        float param_452 = m_specular;
                        m_snow_cover_apply(param_446, param_447, param_448, param_449, param_450, param_451, param_452);
                        m_albedo = param_449;
                        m_rough = param_450;
                        m_metallic = param_451;
                        m_specular = param_452;
                        m_sn = fast::normalize(mix(m_sn, m_wn, float3(m_snow)));
                    }
                }
            }
            float _31509;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] > 0.0)
            {
                _31509 = fast::min((*spvDescriptorSet3.material).m_tm_canopy_fade, 0.5 * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u]);
            }
            else
            {
                _31509 = (*spvDescriptorSet3.material).m_tm_canopy_fade;
            }
            float m_cn_fade = _31509;
            float _31531;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] > 0.0)
            {
                _31531 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] - m_cn_fade;
            }
            else
            {
                _31531 = (*spvDescriptorSet3.material).m_tm_canopy_start;
            }
            float m_cn_start = _31531;
            uint param_453 = 7u;
            bool _31547 = !sc_region_off(param_453, draw_call);
            bool _31556;
            if (_31547)
            {
                _31556 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect])[2u] > 0.0;
            }
            else
            {
                _31556 = _31547;
            }
            if (_31556)
            {
                float m_cn_t = smoothstep(m_cn_start, m_cn_start + m_cn_fade, length(m_wp - inv_view_matrix[3].xyz));
                float2 m_cn_uv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].zw;
                bool _31587 = m_cn_t > 0.0;
                bool _31593;
                if (_31587)
                {
                    _31593 = all(m_cn_uv >= float2(0.0));
                }
                else
                {
                    _31593 = _31587;
                }
                bool _31599;
                if (_31593)
                {
                    _31599 = all(m_cn_uv <= float2(1.0));
                }
                else
                {
                    _31599 = _31593;
                }
                if (_31599)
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
            bool _31788 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_size])[2u] > 0.0;
            bool _31802;
            if (_31788)
            {
                bool _31793 = (*spvDescriptorSet3.material).m_tm_far_shadow_start > 0.0;
                bool _31801;
                if (!_31793)
                {
                    _31801 = (*spvDescriptorSet3.material).m_tm_sky_occlusion > 0.0;
                }
                else
                {
                    _31801 = _31793;
                }
                _31802 = _31801;
            }
            else
            {
                _31802 = _31788;
            }
            if (_31802)
            {
                float3 m_fs_l = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                float m_fs_run = length(m_fs_l.xz);
                float m_fs_dist = length(m_wp - inv_view_matrix[3].xyz);
                float _31822;
                if ((*spvDescriptorSet3.material).m_tm_far_shadow_start > 0.0)
                {
                    _31822 = smoothstep((*spvDescriptorSet3.material).m_tm_far_shadow_start, 2.0 * (*spvDescriptorSet3.material).m_tm_far_shadow_start, m_fs_dist);
                }
                else
                {
                    _31822 = 0.0;
                }
                float m_fs_fade = _31822;
                bool _31835 = m_fs_run > 9.9999997473787516355514526367188e-05;
                bool _31842;
                if (_31835)
                {
                    _31842 = dot(m_fs_l, m_fs_l) > 0.5;
                }
                else
                {
                    _31842 = _31835;
                }
                if (_31842)
                {
                    float2 m_fs_d = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_frame].xy;
                    float2 m_fs_st = float2(dot(m_wp.xz, m_fs_d), dot(m_wp.xz, float2(-m_fs_d.y, m_fs_d.x))) - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_frame].zw;
                    float2 m_fs_uv = m_fs_st / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_size].xy;
                    bool _31883 = all(m_fs_uv >= float2(0.0));
                    bool _31889;
                    if (_31883)
                    {
                        _31889 = all(m_fs_uv <= float2(1.0));
                    }
                    else
                    {
                        _31889 = _31883;
                    }
                    if (_31889)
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
            bool _32051 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect])[2u] > 0.0;
            bool _32057;
            if (_32051)
            {
                _32057 = (*spvDescriptorSet3.material).m_tm_sky_occlusion > 0.0;
            }
            else
            {
                _32057 = _32051;
            }
            if (_32057)
            {
                float2 m_sky_size = float2(int3(spvDescriptorSet3.m_terrain_sky_map.get_width(), spvDescriptorSet3.m_terrain_sky_map.get_height(), spvDescriptorSet3.m_terrain_sky_map.get_array_size()).xy);
                float2 m_sky_g = fast::clamp((m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect].zw, float2(0.0), float2(1.0));
                float2 m_sky_uv = ((m_sky_g * (m_sky_size - float2(1.0))) + float2(0.5)) / m_sky_size;
                float3 _32107 = float3(m_sky_uv, 0.0);
                float4 m_sky_a = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _32107.xy, uint(rint(_32107.z)), level(0.0));
                float3 _32116 = float3(m_sky_uv, 1.0);
                float4 m_sky_b = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _32116.xy, uint(rint(_32116.z)), level(0.0));
                float3 _32125 = float3(m_sky_uv, 2.0);
                float m_sky_c = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _32125.xy, uint(rint(_32125.z)), level(0.0)).x;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect])[2u] > 0.0)
                {
                    float2 m_sky_in = m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect].xy;
                    float2 m_sky_edge = fast::min(m_sky_in, (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect].zw - m_sky_in);
                    float m_sky_w = fast::clamp(fast::min(m_sky_edge.x, m_sky_edge.y) / 500.0, 0.0, 1.0);
                    if (m_sky_w > 0.0)
                    {
                        float2 m_sky_nuv = (((m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid].xy) / float2(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid])[2u])) + float2(0.5)) / float2(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid])[3u]);
                        float3 _32199 = float3(m_sky_nuv, 0.0);
                        m_sky_a = mix(m_sky_a, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _32199.xy, uint(rint(_32199.z)), level(0.0)), float4(m_sky_w));
                        float3 _32211 = float3(m_sky_nuv, 1.0);
                        m_sky_b = mix(m_sky_b, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _32211.xy, uint(rint(_32211.z)), level(0.0)), float4(m_sky_w));
                        float3 _32223 = float3(m_sky_nuv, 2.0);
                        m_sky_c = mix(m_sky_c, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _32223.xy, uint(rint(_32223.z)), level(0.0)).x, m_sky_w);
                    }
                }
                float4 param_454 = m_sky_a;
                float4 param_455 = m_sky_b;
                float param_456 = m_sky_c;
                float3 param_457 = m_sn;
                float m_sky_seen = fast::max(m_tm_sky_irradiance(param_454, param_455, param_456, param_457), 0.0);
                float4 param_458 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full];
                float4 param_459 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full2];
                float param_460 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full3])[0u];
                float3 param_461 = m_sn;
                float m_sky_all = fast::max(m_tm_sky_irradiance(param_458, param_459, param_460, param_461), 9.9999997473787516355514526367188e-05);
                sky_visibility = mix(1.0, fast::clamp(m_sky_seen / m_sky_all, 0.0, 1.0), (*spvDescriptorSet3.material).m_tm_sky_occlusion);
                ao_light_affect_highp = 0.0;
                float m_sky_half = 0.5 + (0.5 * m_sn.y);
                float m_sky_open = fast::clamp(m_sky_seen / fast::max(m_sky_all - ((3.14159297943115234375 * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_below])[0u]) * (1.0 - m_sky_half)), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
                float4 param_462 = m_sky_a;
                float4 param_463 = m_sky_b;
                float param_464 = m_sky_c;
                float3 param_465 = float3(0.0, 1.0, 0.0);
                float4 param_466 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full];
                float4 param_467 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full2];
                float param_468 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_full3])[0u];
                float3 param_469 = float3(0.0, 1.0, 0.0);
                float m_sky_level = fast::clamp(m_tm_sky_irradiance(param_462, param_463, param_464, param_465) / fast::max(m_tm_sky_irradiance(param_466, param_467, param_468, param_469), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
                float2 m_ground_size = float2(int2(spvDescriptorSet3.m_terrain_ground_albedo.get_width(), spvDescriptorSet3.m_terrain_ground_albedo.get_height()));
                float3 m_ground_rho = spvDescriptorSet3.m_terrain_ground_albedo.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (((m_sky_g * (m_ground_size - float2(1.0))) + float2(0.5)) / m_ground_size), level(0.0)).xyz;
                float3 _32346;
                if (dot(m_ground_rho, float3(1.0)) > 0.0)
                {
                    _32346 = m_ground_rho;
                }
                else
                {
                    _32346 = m_albedo * (1.0 - m_metallic);
                }
                m_ground_rho = _32346;
                m_ground_rho = mix(m_ground_rho, float3(m_ground_snow.y), float3(m_ground_snow.x));
                ground_bounce = float4((m_ground_rho * m_sky_level) / (float3(1.0) - (m_ground_rho * (1.0 - m_sky_level))), (1.0 - (m_sky_half * m_sky_open)) * (*spvDescriptorSet3.material).m_tm_sky_occlusion);
            }
            float3 param_470 = m_wp;
            float m_sward_ao = mix(m_grass_ground_ao(param_470, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map), 1.0, m_tm_bare_g);
            ao_highp *= m_sward_ao;
            float4 _32395 = ground_bounce;
            float3 _32397 = _32395.xyz * m_sward_ao;
            ground_bounce.x = _32397.x;
            ground_bounce.y = _32397.y;
            ground_bounce.z = _32397.z;
            float _32405;
            if (false)
            {
                _32405 = 0.0;
            }
            else
            {
                _32405 = ((m_tm_sand_b * m_tm_gc_spec) * m_tm_sand_dry) * (1.0 - step(0.5, m_snow));
            }
            float m_sg_1 = _32405;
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
                        float3 param_471 = m_wp;
                        float3 param_472 = m_sn;
                        float3 param_473 = m_sg_l;
                        float3 param_474 = m_sg_v;
                        float param_475 = m_sg_fp;
                        float param_476 = m_sg_1;
                        float m_coat = m_tm_sg_coat(param_471, param_472, param_473, param_474, param_475, param_476);
                        bool _32469 = m_coat > 0.0;
                        bool _32485;
                        if (_32469)
                        {
                            int3 param_477 = int3(floor(m_wp / float3(0.0005000000237487256526947021484375)));
                            uint param_478 = 3u;
                            _32485 = (float(m_tm_sg_hash(param_477, param_478) & 65535u) / 65536.0) < m_coat;
                        }
                        else
                        {
                            _32485 = _32469;
                        }
                        if (_32485)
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
                        float _32533;
                        if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
                        {
                            _32533 = m_sg_pix;
                        }
                        else
                        {
                            _32533 = length(vertex0) * m_sg_pix;
                        }
                        float m_sg_fp_1 = _32533;
                        float3 param_479 = m_wp;
                        float3 param_480 = m_sn;
                        float3 param_481 = m_sg_l_1;
                        float3 param_482 = m_sg_v_1;
                        float param_483 = m_sg_fp_1;
                        float param_484 = m_sg_1;
                        float m_coat_1 = m_tm_sg_coat(param_479, param_480, param_481, param_482, param_483, param_484);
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
                float _32696;
                if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
                {
                    _32696 = m_snow_pix;
                }
                else
                {
                    _32696 = fast::max(length(vertex0) * m_snow_pix, m_tm_lod_fp);
                }
                float m_snow_fp = _32696;
                float3 param_485 = m_wp;
                float3 param_486 = m_wn;
                float param_487 = m_snow_fp;
                float param_488 = m_snow;
                float param_489 = m_snow_wet;
                float4x4 param_490 = read_view_matrix;
                float3 param_491 = tangent_highp;
                float3 param_492 = binormal_highp;
                float3 param_493 = normal_highp;
                float3 param_494 = normal_map_highp;
                float param_495 = normal_map_depth_highp;
                float param_496 = clearcoat_highp;
                float param_497 = clearcoat_roughness_highp;
                float param_498 = roughness_highp;
                float3 param_499 = specular_normal;
                m_snow_glint_apply_specular(param_485, param_486, param_487, param_488, param_489, param_490, param_491, param_492, param_493, param_494, param_495, param_496, param_497, param_498, param_499, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                normal_highp = param_493;
                normal_map_highp = param_494;
                normal_map_depth_highp = param_495;
                clearcoat_highp = param_496;
                clearcoat_roughness_highp = param_497;
                roughness_highp = param_498;
                specular_normal = param_499;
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
    half3 _32835 = normal_map;
    half2 _32841 = (_32835.xy * half(2.0)) - half2(half(1.0));
    normal_map.x = _32841.x;
    normal_map.y = _32841.y;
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
    float _32936;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 32768u) != 0u)
    {
        float param_500 = gl_FragCoord.z;
        float4x4 param_501 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        _32936 = bake_margin_depth(param_500, param_501);
    }
    else
    {
        _32936 = gl_FragCoord.z;
    }
    out.gl_FragDepth = _32936;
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
    float3 _32971 = float3(albedo);
    out.albedo_output_buffer.x = _32971.x;
    out.albedo_output_buffer.y = _32971.y;
    out.albedo_output_buffer.z = _32971.z;
    out.albedo_output_buffer.w = float(alpha);
    float3 _32985 = (float3(normal) * 0.5) + float3(0.5);
    out.normal_output_buffer.x = _32985.x;
    out.normal_output_buffer.y = _32985.y;
    out.normal_output_buffer.z = _32985.z;
    out.normal_output_buffer.w = 0.0;
    depth_output_buffer = -vertex0.z;
    out.orm_output_buffer.x = float(ao);
    out.orm_output_buffer.y = float(roughness);
    out.orm_output_buffer.z = float(metallic);
    out.orm_output_buffer.w = float(sss_strength);
    float3 _33009 = float3(emission);
    out.emission_output_buffer.x = _33009.x;
    out.emission_output_buffer.y = _33009.y;
    out.emission_output_buffer.z = _33009.z;
    out.emission_output_buffer.w = 0.0;
    out.depth_output_buffer.x = depth_output_buffer;
    return out;
}

