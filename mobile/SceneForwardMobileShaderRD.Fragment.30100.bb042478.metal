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

struct PageFeedbackBuffer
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

constant bool sc_emulate_point_size_tmp [[function_constant(3)]];
constant bool sc_emulate_point_size = is_function_constant_defined(sc_emulate_point_size_tmp) ? sc_emulate_point_size_tmp : false;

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

constant uint _2051 = {};

struct spvDescriptorSetBuffer0
{
    sampler shadow_sampler [[id(0)]];
    device OmniLights* __restrict omni_lights [[id(1)]];
    device SpotLights* __restrict spot_lights [[id(2)]];
    device AreaLights* __restrict area_lights [[id(3)]];
    device ReflectionProbeData* __restrict reflections [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    device Lightmaps* __restrict lightmaps [[id(6)]];
    device LightmapCaptures* __restrict lightmap_captures [[id(7)]];
    texture2d<float> decal_atlas [[id(8)]];
    texture2d<float> decal_atlas_srgb [[id(9)]];
    device Decals* __restrict decals [[id(10)]];
    device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(11)]];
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
    device InstanceDataBuffer* __restrict instances [[id(1)]];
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
    device PageFeedbackBuffer* __restrict page_feedback_buffer [[id(44)]];
    texture2d<float> screen_space_shadow [[id(45)]];
};

struct spvDescriptorSetBuffer2
{
    device Transforms* __restrict transforms [[id(0)]];
    device InstanceStates* __restrict instance_states [[id(1)]];
    device AssemblyParts* __restrict assembly_parts [[id(2)]];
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

constant spvUnsafeArray<float, 16> _2973 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });
constant spvUnsafeArray<float3, 3> _14264 = spvUnsafeArray<float3, 3>({ float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0) });
constant spvUnsafeArray<float, 5> _18341 = spvUnsafeArray<float, 5>({ 0.60000002384185791015625, 0.2199999988079071044921875, 0.07999999821186065673828125, 0.02999999932944774627685546875, 0.010999999940395355224609375 });
constant spvUnsafeArray<float, 5> _18411 = spvUnsafeArray<float, 5>({ 0.449999988079071044921875, 0.4000000059604644775390625, 0.3499999940395355224609375, 0.300000011920928955078125, 0.25 });
constant spvUnsafeArray<float, 3> _21659 = spvUnsafeArray<float, 3>({ 0.0350000001490116119384765625, 0.01400000043213367462158203125, 0.006000000052154064178466796875 });
constant spvUnsafeArray<float, 3> _21703 = spvUnsafeArray<float, 3>({ 0.0, 0.02999999932944774627685546875, 0.02999999932944774627685546875 });
constant spvUnsafeArray<float, 5> _33724 = spvUnsafeArray<float, 5>({ 0.0, 0.0, 0.0, 0.0, 0.0 });

struct main0_out
{
    float4 frag_color [[color(0)]];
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
bool m_camera_cutout_discard(thread const float3& m_p_world, thread const float4x4& m_p_inv_view, thread const float4x4& m_p_projection, thread const float2& m_p_frag, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    bool _2889;
    if (!false)
    {
        _2889 = !(!sc_camera_cutout_off(draw_call));
    }
    else
    {
        _2889 = false;
    }
    if (_2889)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _2913;
    if (m_p_projection[3].w == 1.0)
    {
        _2913 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _2913 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _2913;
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
    return m_w > ((_2973[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
uint m_tm_oct_pack(thread float3& m_n)
{
    m_n /= float3((abs(m_n.x) + abs(m_n.y)) + abs(m_n.z));
    float2 _18462;
    if (m_n.y >= 0.0)
    {
        _18462 = m_n.xz;
    }
    else
    {
        _18462 = (float2(1.0) - abs(m_n.zx)) * float2((m_n.x >= 0.0) ? 1.0 : (-1.0), (m_n.z >= 0.0) ? 1.0 : (-1.0));
    }
    float2 m_o = _18462;
    return pack_float_to_snorm2x16(m_o);
}

static inline __attribute__((always_inline))
bool sc_region_off(thread const uint& p_gate, constant DrawCall& draw_call)
{
    return ((sc_packed_3(draw_call) >> (6u + p_gate)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float m_ground_deform_near_weight(thread const float2& m_p_xz, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    if (((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_e = fast::min(m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy, (global_shader_uniforms.data[material.m_ground_deform_near_rect].xy + float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])) - m_p_xz);
    return smoothstep(0.0, 1.0, fast::min(m_e.x, m_e.y));
}

static inline __attribute__((always_inline))
float4 m_ground_deform_sample(thread const float2& m_p_xz, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _7459 = any(m_uv < float2(0.0));
    bool _7466;
    if (!_7459)
    {
        _7466 = any(m_uv > float2(1.0));
    }
    else
    {
        _7466 = _7459;
    }
    if (_7466)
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
        bool _7707 = m_p_ts.x > m_k;
        bool _7727;
        if (_7707)
        {
            _7727 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_p_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _7727 = _7707;
        }
        if (_7727)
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
    bool _7649 = m_p_rect.z <= 0.0;
    bool _7656;
    if (!_7649)
    {
        _7656 = any(m_uv < float2(0.0));
    }
    else
    {
        _7656 = _7649;
    }
    bool _7663;
    if (!_7656)
    {
        _7663 = any(m_uv > float2(1.0));
    }
    else
    {
        _7663 = _7656;
    }
    if (_7663)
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
    bool _18604 = !(!sc_region_off(param, draw_call));
    bool _18611;
    if (!_18604)
    {
        _18611 = m_ts.x < 3;
    }
    else
    {
        _18611 = _18604;
    }
    bool _18618;
    if (!_18611)
    {
        _18618 = m_ts.y < 2;
    }
    else
    {
        _18618 = _18611;
    }
    if (_18618)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _18636 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _18653;
    if (!_18636)
    {
        _18653 = abs(m_ground_wet_map.read(uint2(int2(2, m_ts.y - 1)), 0).w - 4.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _18653 = _18636;
    }
    if (_18653)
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
    bool _7746 = !(!sc_region_off(param, draw_call));
    bool _7753;
    if (!_7746)
    {
        _7753 = m_ts.x < 6;
    }
    else
    {
        _7753 = _7746;
    }
    bool _7760;
    if (!_7753)
    {
        _7760 = m_ts.y < 2;
    }
    else
    {
        _7760 = _7753;
    }
    if (_7760)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _7778 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _7796;
    if (!_7778)
    {
        _7796 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _7796 = _7778;
    }
    if (_7796)
    {
        return float4(0.0);
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _7807 = m_ts.x > 6;
    bool _7824;
    if (_7807)
    {
        _7824 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _7824 = _7807;
    }
    int m_salt = int(_7824);
    bool _7829 = m_ts.x > 7;
    bool _7846;
    if (_7829)
    {
        _7846 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _7846 = _7829;
    }
    int m_sand = int(_7846);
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
    bool _8516 = !(!sc_region_off(param, draw_call));
    bool _8523;
    if (!_8516)
    {
        _8523 = m_ts.x < 8;
    }
    else
    {
        _8523 = _8516;
    }
    bool _8530;
    if (!_8523)
    {
        _8530 = m_ts.y < 2;
    }
    else
    {
        _8530 = _8523;
    }
    if (_8530)
    {
        return 0.0;
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _8548 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _8565;
    if (!_8548)
    {
        _8565 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _8565 = _8548;
    }
    if (_8565)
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
bool m_tm_patch_touched(thread const float2& m_p_xz, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map)
{
    uint param = 1u;
    bool _18696 = !(!sc_region_off(param, draw_call));
    bool _18705;
    if (!_18696)
    {
        _18705 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _18705 = _18696;
    }
    if (_18705)
    {
        return false;
    }
    float2 param_1 = m_p_xz;
    float4 m_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    bool _18716 = abs(m_d.x) > 0.006000000052154064178466796875;
    bool _18723;
    if (!_18716)
    {
        _18723 = m_d.y > 9.9999997473787516355514526367188e-06;
    }
    else
    {
        _18723 = _18716;
    }
    bool _18732;
    if (!_18723)
    {
        _18732 = abs(m_d.z - 1.0) > 0.00999999977648258209228515625;
    }
    else
    {
        _18732 = _18723;
    }
    bool _18741;
    if (!_18732)
    {
        _18741 = abs(m_d.w - 1.0) > 0.00999999977648258209228515625;
    }
    else
    {
        _18741 = _18732;
    }
    if (_18741)
    {
        return true;
    }
    float2 param_2 = m_p_xz;
    float4 m_cs = m_ground_crack_state(param_2, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _18751 = m_cs.x > 0.0;
    bool _18757;
    if (_18751)
    {
        _18757 = m_cs.y > 0.0;
    }
    else
    {
        _18757 = _18751;
    }
    bool _18766;
    if (!_18757)
    {
        float2 param_3 = m_p_xz;
        _18766 = m_ground_deposit_state(param_3, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x > 0.0;
    }
    else
    {
        _18766 = _18757;
    }
    bool _18774;
    if (!_18766)
    {
        float2 param_4 = m_p_xz;
        _18774 = m_ground_sand_share(param_4, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map) > 0.0;
    }
    else
    {
        _18774 = _18766;
    }
    return _18774;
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
        float _23145;
        if (m_p_side < 2)
        {
            _23145 = m_p_dx.z;
        }
        else
        {
            _23145 = m_p_dx.x;
        }
        m_r_dx = float2(m_sg * _23145, m_p_dx.y);
        float _23161;
        if (m_p_side < 2)
        {
            _23161 = m_p_dy.z;
        }
        else
        {
            _23161 = m_p_dy.x;
        }
        m_r_dy = float2(m_sg * _23161, m_p_dy.y);
    }
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_key(thread const int& m_p_side, thread const int& m_p_level, thread const float3& m_p_wp, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_levels)
{
    bool _23522 = m_p_level < 0;
    bool _23534;
    if (!_23522)
    {
        _23534 = m_p_level >= (int(((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params])[1u]) - 1);
    }
    else
    {
        _23534 = _23522;
    }
    if (_23534)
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
    float3 _23592;
    if (m_p_side < 2)
    {
        _23592 = m_q.zyx;
    }
    else
    {
        _23592 = m_q;
    }
    float3 m_qs = _23592;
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
        bool _23253 = all(m_e.xyz == float3(m_p_page));
        bool _23263;
        if (_23253)
        {
            _23263 = floor(m_e.w / 4096.0) == m_tag;
        }
        else
        {
            _23263 = _23253;
        }
        if (_23263)
        {
            return int(m_e.w - (m_tag * 4096.0));
        }
    }
    return -1;
}

static inline __attribute__((always_inline))
bool m_tm_vt_find(thread const int& m_p_side, thread const int& m_p_level, thread const float3& m_p_wp, thread float2& m_r_uv, thread float& m_r_scale, thread float& m_r_depth, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_side_hash, texture2d<float> m_terrain_vt_levels, texture2d<float> m_terrain_vt_indirection)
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
        bool _23322 = m_idx.x >= 0;
        bool _23328;
        if (_23322)
        {
            _23328 = m_idx.y >= 0;
        }
        else
        {
            _23328 = _23322;
        }
        bool _23334;
        if (_23328)
        {
            _23334 = m_idx.x < 64;
        }
        else
        {
            _23334 = _23328;
        }
        bool _23340;
        if (_23334)
        {
            _23340 = m_idx.y < 64;
        }
        else
        {
            _23340 = _23334;
        }
        if (_23340)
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
        float3 _23399;
        if (m_p_side < 2)
        {
            _23399 = m_q.zyx;
        }
        else
        {
            _23399 = m_q;
        }
        float3 m_qs = _23399;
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
            float _23450;
            if ((m_p_side == 0) || (m_p_side == 3))
            {
                _23450 = 1.0 - m_f.x;
            }
            else
            {
                _23450 = m_f.x;
            }
            m_f.x = _23450;
            float m_b = 0.03125;
            float _23468;
            if ((m_p_side == 0) || (m_p_side == 2))
            {
                _23468 = ((m_pf_1.z + 1.0) + m_b) - m_qs.z;
            }
            else
            {
                _23468 = m_qs.z - (m_pf_1.z - m_b);
            }
            float m_d = _23468;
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
bool m_tm_vt_sample(thread const int& m_p_side, thread const bool& m_p_depth, thread const bool& m_p_above, thread const bool& m_p_coarser, thread const bool& m_p_any, thread const bool& m_p_retry, thread const float3& m_p_wp, thread const float3& m_p_dx, thread const float3& m_p_dy, thread float4& m_r0, thread float4& m_r1, thread float4& m_r2, thread float4& m_r3, thread uint2& m_r_key, thread int& m_r_side, thread float& m_r_bare, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_terrain_vt_side_hash, texture2d<float> m_terrain_vt_levels, texture2d<float> m_terrain_vt_indirection, texture2d<float> m_terrain_vt_atlas0, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, texture2d<float> m_terrain_vt_atlas4, texture2d<float> m_terrain_vt_atlas1, texture2d<float> m_terrain_vt_atlas2, texture2d<float> m_terrain_vt_atlas3)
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
    int _23690;
    if (m_p_any || m_p_coarser)
    {
        _23690 = 1;
    }
    else
    {
        _23690 = int(fast::clamp(ceil(fast::max(m_la, m_lb) / fast::max(m_an * fast::min(m_la, m_lb), 9.9999999600419720025001879548654e-13)), 1.0, 5.0));
    }
    int m_taps = _23690;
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
    int _23761;
    if (m_coarser)
    {
        _23761 = min(int(floor(m_lf)), (m_levels - 1));
    }
    else
    {
        _23761 = int(floor(m_lf));
    }
    int m_lv0 = _23761;
    int m_lv = m_lv0;
    int m_side = m_p_side;
    float m_bc = ((device float*)&global_shader_uniforms.data[material.m_terrain_vt_params2])[2u];
    float m_inv_taps = 1.0 / float(m_taps);
    float3 _23792;
    if (m_la > m_lb)
    {
        _23792 = m_p_dx * m_inv_taps;
    }
    else
    {
        _23792 = m_p_dx;
    }
    float3 m_rx = _23792;
    float3 _23805;
    if (m_la > m_lb)
    {
        _23805 = m_p_dy;
    }
    else
    {
        _23805 = m_p_dy * m_inv_taps;
    }
    float3 m_ry = _23805;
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
    float3 _23920;
    float3 _23932;
    float2 param_19;
    float param_20;
    float param_21;
    float2 param_25;
    float2 param_26;
    for (int m_it = 0; m_it < 58; m_it++)
    {
        if (m_tap >= m_taps)
        {
            bool _23842 = m_above && (m_why == 2.0);
            bool _23850;
            if (_23842)
            {
                _23850 = m_held < (0.5 * float(m_taps));
            }
            else
            {
                _23850 = _23842;
            }
            if (_23850)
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
                    _23920 = m_p_dx * m_inv_taps;
                }
                else
                {
                    _23920 = m_p_dx;
                }
                m_rx = _23920;
                if (m_ua > m_ub)
                {
                    _23932 = m_p_dy;
                }
                else
                {
                    _23932 = m_p_dy * m_inv_taps;
                }
                m_ry = _23932;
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
            bool _23951 = (!m_p_retry) || m_any;
            bool _23960;
            if (!_23951)
            {
                _23960 = m_held >= (0.5 * float(m_taps));
            }
            else
            {
                _23960 = _23951;
            }
            if (_23960)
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
        bool _24013 = m_tm_vt_find(param_16, param_17, param_18, param_19, param_20, param_21, global_shader_uniforms, material, SAMPLER_NEAREST_CLAMP, m_terrain_vt_side_hash, m_terrain_vt_levels, m_terrain_vt_indirection);
        float2 m_uv = param_19;
        float m_sc = param_20;
        float m_dep = param_21;
        if (!_24013)
        {
            m_why = 1.0;
            if (!m_coarser)
            {
                bool _24028 = m_next && (m_lv == m_lv0);
                bool _24035;
                if (_24028)
                {
                    _24035 = (m_lv0 + 1) < m_levels;
                }
                else
                {
                    _24035 = _24028;
                }
                if (_24035)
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
        bool _24137 = (m_side >= 0) || m_p_depth;
        bool _24149;
        if (!_24137)
        {
            _24149 = ((m_p_side >= 0) && (!m_any)) && (!m_coarser);
        }
        else
        {
            _24149 = _24137;
        }
        if (_24149)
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
        float4 _24191 = m_a2;
        float4 _24193 = m_a2;
        float2 _24197 = mix(_24191.zw, _24193.xy, float2(m_bc));
        m_a2.x = _24197.x;
        m_a2.y = _24197.y;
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
    float3 _22996;
    if (m_p_side < 0)
    {
        _22996 = float3(m_vt_n.x, m_vt_nz, m_vt_n.y);
    }
    else
    {
        float3 _23008;
        if (m_p_side < 2)
        {
            float _23013;
            if (m_p_side == 0)
            {
                _23013 = m_vt_nz;
            }
            else
            {
                _23013 = -m_vt_nz;
            }
            _23008 = float3(_23013, m_vt_n.y, m_vt_n.x);
        }
        else
        {
            float _23033;
            if (m_p_side == 2)
            {
                _23033 = m_vt_nz;
            }
            else
            {
                _23033 = -m_vt_nz;
            }
            _23008 = float3(m_vt_n.x, m_vt_n.y, _23033);
        }
        _22996 = _23008;
    }
    return fast::normalize(_22996);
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
    float _15570;
    if (m_hard > 0.75)
    {
        _15570 = 0.60000002384185791015625 + ((1.39999997615814208984375 * (m_hard - 0.75)) * 4.0);
    }
    else
    {
        _15570 = (m_hard - 0.4000000059604644775390625) * 0.89999997615814208984375;
    }
    float m_base = _15570;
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
    float _15663;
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
            _15663 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _15663 = 0.0;
        }
        m_wb[m_i] = _15663;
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
            bool _15727 = m_fu0 < (m_acc + m_th);
            bool _15735;
            if (!_15727)
            {
                _15735 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _15735 = _15727;
            }
            if (_15735)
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
    int _15756;
    if ((m_bi + 1) < m_nb)
    {
        _15756 = m_bed + 1;
    }
    else
    {
        _15756 = (m_unit + 1) * 8;
    }
    int m_bed_up = _15756;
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
    float _15975;
    if (m_req_1 > m_lip)
    {
        _15975 = m_a0 + (m_d_1 * (m_lip / m_req_1));
    }
    else
    {
        _15975 = m_a1;
    }
    float m_target = _15975;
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
    float _16020 = m_tm_cl_beds(param, param_1, param_2, param_3);
    int m_bed = param_3;
    float m_o = _16020;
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
    int _15349;
    if (m_gj < 0.5)
    {
        _15349 = m_cj - 1;
    }
    else
    {
        _15349 = m_cj + 1;
    }
    int m_cn = _15349;
    float m_st = fast::max(m_steep, 0.0500000007450580596923828125);
    int param_8 = m_blk;
    int param_9 = m_cj;
    int param_10 = m_blk;
    int param_11 = m_cn;
    float m_A = fast::min(mix(m_tm_cl_joint_amp(param_8, param_9), m_tm_cl_joint_amp(param_10, param_11), m_seam), (0.75 * m_T) / m_st);
    bool _15382 = m_blk == (m_cd * 2);
    bool _15391;
    if (_15382)
    {
        int param_12 = m_cd;
        int param_13 = 67;
        int param_14 = 5;
        _15391 = m_tm_cl_hash(param_12, param_13, param_14) > 0.449999988079071044921875;
    }
    else
    {
        _15391 = _15382;
    }
    int m_blk_up;
    float m_T_up;
    if (_15391)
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
        float _15421;
        if (m_tm_cl_hash(param_18, param_19, param_20) > 0.449999988079071044921875)
        {
            _15421 = m_b_up * 2.400000095367431640625;
        }
        else
        {
            _15421 = 2.400000095367431640625;
        }
        m_T_up = _15421;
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
float m_tm_cl_disp(thread const float3& m_p, thread const float3& m_k, thread const float& m_tn, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _16077;
    if (m_k.x > 0.0)
    {
        float3 param = m_p;
        float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
        _16077 = m_k.x * m_tm_cl_offset_nj(param, param_1, param_2);
    }
    else
    {
        _16077 = 0.0;
    }
    float _16103;
    if (m_k.y > 0.0)
    {
        float3 param_3 = m_p;
        _16103 = m_k.y * m_tm_bk_offset(param_3);
    }
    else
    {
        _16103 = 0.0;
    }
    float _16118;
    if (m_k.z > 0.0)
    {
        float3 param_4 = m_p;
        float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _16118 = m_k.z * m_tm_cl_joints(param_4, param_5);
    }
    else
    {
        _16118 = 0.0;
    }
    return (_16077 + _16103) + _16118;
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
    float3 _16163;
    if (m_cn < 0.3499999940395355224609375)
    {
        _16163 = fast::normalize(mix(m_nb, m_nn, float3(smoothstep(0.0, 0.3499999940395355224609375, m_cn))));
    }
    else
    {
        _16163 = m_nn;
    }
    return _16163;
}

static inline __attribute__((always_inline))
float3 m_tm_cl_normals(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k0, thread const float& m_e0, thread const bool& m_both, thread const float3& m_k, thread const float& m_e, thread float3& m_r_n0, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 m_t1 = cross(m_nb, float3(0.0, 1.0, 0.0));
    float3 _16193;
    if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
    {
        _16193 = fast::normalize(m_t1);
    }
    else
    {
        _16193 = float3(1.0, 0.0, 0.0);
    }
    m_t1 = _16193;
    float3 m_t2 = cross(m_t1, m_nb);
    float m_tn = length(m_nb.xz) / fast::max(m_nb.y, 0.001000000047497451305389404296875);
    float3 m_du0 = float3(0.0);
    float3 m_dv0 = float3(0.0);
    float3 m_du = float3(0.0);
    float3 m_dv = float3(0.0);
    int _16218 = m_both ? 0 : 4;
    float3 _16238;
    float3 _16249;
    float3 _16260;
    float3 _16296;
    float3 _16303;
    float3 _16314;
    float3 _16321;
    for (int m_i = _16218; m_i < 8; m_i++)
    {
        int m_j = m_i & 3;
        float m_ej = (m_i < 4) ? m_e0 : m_e;
        if (m_j == 0)
        {
            _16238 = m_p + (m_t1 * m_ej);
        }
        else
        {
            if (m_j == 1)
            {
                _16249 = m_p - (m_t1 * m_ej);
            }
            else
            {
                if (m_j == 2)
                {
                    _16260 = m_p + (m_t2 * m_ej);
                }
                else
                {
                    _16260 = m_p - (m_t2 * m_ej);
                }
                _16249 = _16260;
            }
            _16238 = _16249;
        }
        float3 m_q = _16238;
        float3 param = m_q;
        float3 param_1 = (m_i < 4) ? m_k0 : m_k;
        float param_2 = m_tn;
        float3 m_tp = m_q + (m_m * m_tm_cl_disp(param, param_1, param_2, global_shader_uniforms, material));
        if (m_j == 0)
        {
            _16296 = m_tp;
        }
        else
        {
            if (m_j == 1)
            {
                _16303 = -m_tp;
            }
            else
            {
                _16303 = float3(0.0);
            }
            _16296 = _16303;
        }
        float3 m_a = _16296;
        if (m_j == 2)
        {
            _16314 = m_tp;
        }
        else
        {
            if (m_j == 3)
            {
                _16321 = -m_tp;
            }
            else
            {
                _16321 = float3(0.0);
            }
            _16314 = _16321;
        }
        float3 m_b = _16314;
        m_du0 += ((m_i < 4) ? m_a : float3(0.0));
        m_dv0 += ((m_i < 4) ? m_b : float3(0.0));
        m_du += ((m_i < 4) ? float3(0.0) : m_a);
        m_dv += ((m_i < 4) ? float3(0.0) : m_b);
    }
    float3 _16356;
    if (m_both)
    {
        float3 param_3 = m_du0;
        float3 param_4 = m_dv0;
        float3 param_5 = m_nb;
        _16356 = m_tm_cl_frame_normal(param_3, param_4, param_5);
    }
    else
    {
        _16356 = m_nb;
    }
    m_r_n0 = _16356;
    float3 param_6 = m_du;
    float3 param_7 = m_dv;
    float3 param_8 = m_nb;
    return m_tm_cl_frame_normal(param_6, param_7, param_8);
}

static inline __attribute__((always_inline))
float3 m_tm_cl_normal(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k, thread const float& m_e, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 param = m_p;
    float3 param_1 = m_nb;
    float3 param_2 = m_k;
    float param_3 = m_e;
    bool param_4 = false;
    float3 param_5 = m_k;
    float param_6 = m_e;
    float3 param_7;
    float3 _16393 = m_tm_cl_normals(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, global_shader_uniforms, material);
    float3 m_n0 = param_7;
    return _16393;
}

static inline __attribute__((always_inline))
float2 m_tm_patch_slope(thread const float2& m_p_xz, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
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
    uint _23087;
    if (m_p_patch)
    {
        _23087 = m_p_report.y ^ 67108864u;
    }
    else
    {
        _23087 = m_p_report.y;
    }
    return uint2(m_p_report.x, _23087);
}

static inline __attribute__((always_inline))
uint2 m_tm_vt_report_short(thread const uint2& m_p_report, thread const bool& m_p_short)
{
    uint _23102;
    if (m_p_short)
    {
        _23102 = m_p_report.x ^ 4194304u;
    }
    else
    {
        _23102 = m_p_report.x;
    }
    return uint2(_23102, m_p_report.y);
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
float m_terrain_dune_cover(thread const float3& m_world_pos, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_dune_cover_rect])[2u] <= 0.0)
    {
        return 0.0;
    }
    float2 m_dg = (m_world_pos.xz - global_shader_uniforms.data[material.m_terrain_dune_cover_rect].xy) / global_shader_uniforms.data[material.m_terrain_dune_cover_rect].zw;
    bool _13696 = any(m_dg < float2(0.0));
    bool _13703;
    if (!_13696)
    {
        _13703 = any(m_dg > float2(1.0));
    }
    else
    {
        _13703 = _13696;
    }
    if (_13703)
    {
        return 0.0;
    }
    float2 m_ds = float2(int2(m_terrain_dune_cover_map.get_width(), m_terrain_dune_cover_map.get_height()));
    return m_terrain_dune_cover_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_dg * (m_ds - float2(1.0))) + float2(0.5)) / m_ds), level(0.0)).x;
}

static inline __attribute__((always_inline))
float4 m_terrain_geology(thread const float3& m_world_pos, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map)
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
float2 m_terrain_gully(thread const float3& m_world_pos, thread const float& m_ny, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_terrain_tile_flow_map)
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
        float m_f = 1.0 - smoothstep(0.25 * _18341[m_k], 0.60000002384185791015625 * _18341[m_k], m_fp);
        if (m_f <= 0.0)
        {
            break;
        }
        float3 m_q = ((m_rk * m_p) / float3(_18341[m_k])) + float3(13.0 * float(m_k));
        float3 param_2 = m_q;
        float m_v0 = m_tm_vn(param_2);
        float3 param_3 = m_q + float3(0.3499999940395355224609375, 0.0, 0.0);
        float3 param_4 = m_q + float3(0.0, 0.3499999940395355224609375, 0.0);
        float3 param_5 = m_q + float3(0.0, 0.0, 0.3499999940395355224609375);
        float3 m_g = float3(m_tm_vn(param_3), m_tm_vn(param_4), m_tm_vn(param_5)) - float3(m_v0);
        m_g = transpose(m_rk) * m_g;
        m_g -= (m_n * dot(m_g, m_n));
        m_r_dn -= ((m_g * _18411[m_k]) * m_f);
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
        bool _14211 = m_a.x > m_a.y;
        bool _14219;
        if (_14211)
        {
            _14219 = m_a.x > m_a.z;
        }
        else
        {
            _14219 = _14211;
        }
        int _14220;
        if (_14219)
        {
            _14220 = 0;
        }
        else
        {
            _14220 = (m_a.y > m_a.z) ? 1 : 2;
        }
        int m_ma = _14220;
        bool _14236 = m_a.x < m_a.y;
        bool _14244;
        if (_14236)
        {
            _14244 = m_a.x < m_a.z;
        }
        else
        {
            _14244 = _14236;
        }
        int _14245;
        if (_14244)
        {
            _14245 = 0;
        }
        else
        {
            _14245 = (m_a.y < m_a.z) ? 1 : 2;
        }
        int m_mi = _14245;
        int m_me = (3 - m_mi) - m_ma;
        m_r.m_t0 = _14264[spvSMod(m_ma + 1, 3)];
        m_r.m_b0 = _14264[spvSMod(m_ma + 2, 3)];
        m_r.m_d0 = _14264[m_ma];
        m_r.m_t1 = _14264[spvSMod(m_me + 1, 3)];
        m_r.m_b1 = _14264[spvSMod(m_me + 2, 3)];
        m_r.m_d1 = _14264[m_me];
        m_r.m_uv0 = float2(dot(m_p, m_r.m_t0), dot(m_p, m_r.m_b0)) * m_scale;
        m_r.m_uv1 = float2(dot(m_p, m_r.m_t1), dot(m_p, m_r.m_b1)) * m_scale;
        float2 m_w = float2(m_a[m_ma], m_a[m_me]);
        m_w = fast::clamp((m_w - float2(0.577300012111663818359375)) / float2(0.422699987888336181640625), float2(0.0), float2(1.0));
        m_w = ((m_w * m_w) * m_w) * m_w;
        float m_sw = m_w.x + m_w.y;
        float _14355;
        if (m_sw > 9.9999999600419720025001879548654e-13)
        {
            _14355 = m_w.x / m_sw;
        }
        else
        {
            _14355 = 1.0;
        }
        m_r.m_w0 = _14355;
        float _14367;
        if (m_sw > 9.9999999600419720025001879548654e-13)
        {
            _14367 = m_w.y / m_sw;
        }
        else
        {
            _14367 = 0.0;
        }
        m_r.m_w1 = _14367;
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
    float _14470;
    if (m_pole_lo)
    {
        _14470 = 1.0;
    }
    else
    {
        _14470 = 1.0 - m_wa;
    }
    m_r.m_w0 = (1.0 - m_wu) * _14470;
    float _14480;
    if (m_pole_lo)
    {
        _14480 = 0.0;
    }
    else
    {
        _14480 = (1.0 - m_wu) * m_wa;
    }
    m_r.m_w1 = _14480;
    float _14492;
    if (m_pole_hi)
    {
        _14492 = 1.0;
    }
    else
    {
        _14492 = 1.0 - m_wa;
    }
    m_r.m_w2 = m_wu * _14492;
    float _14502;
    if (m_pole_hi)
    {
        _14502 = 0.0;
    }
    else
    {
        _14502 = m_wu * m_wa;
    }
    m_r.m_w3 = _14502;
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
        bool _14044 = m_w[m_k_1] > 0.0;
        bool _14058;
        if (_14044)
        {
            _14058 = (m_u < (m_c + m_w[m_k_1])) || (m_k_1 == m_last);
        }
        else
        {
            _14058 = _14044;
        }
        if (_14058)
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
    float _16685;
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
        float _16706 = m_tm_drip_1d(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
        _16685 = _16706;
    }
    else
    {
        _16685 = 0.0;
    }
    float m_a = _16685;
    float _16712;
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
        float _16734 = m_tm_drip_1d(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        _16712 = _16734;
    }
    else
    {
        _16712 = 0.0;
    }
    float m_b = _16712;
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
    float4 _20272 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _20272;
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
    float4 _21759 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _21759;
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
float m_wc_climate_mm(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float m_mm = -1.0;
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_climate_rect])[2u] > 0.0)
    {
        float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_climate_rect].xy) / global_shader_uniforms.data[material.m_terrain_climate_rect].zw;
        bool _6226 = all(m_uv >= float2(0.0));
        bool _6232;
        if (_6226)
        {
            _6232 = all(m_uv <= float2(1.0));
        }
        else
        {
            _6232 = _6226;
        }
        if (_6232)
        {
            m_mm = m_terrain_climate_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y * 1000.0;
        }
    }
    bool _6245 = m_mm < 0.0;
    bool _6253;
    if (_6245)
    {
        _6253 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0;
    }
    else
    {
        _6253 = _6245;
    }
    if (_6253)
    {
        m_mm = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[0u];
    }
    return m_mm;
}

static inline __attribute__((always_inline))
float m_wc_climate_july(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _6435;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[3u] > 0.0)
    {
        _6435 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[0u] - ((((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[1u] * (m_p.y - ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[2u])) * 0.001000000047497451305389404296875);
    }
    else
    {
        _6435 = 99.0;
    }
    return _6435;
}

static inline __attribute__((always_inline))
float m_wc_climate_bare(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _17363;
    if (m_mm < 0.0)
    {
        _17363 = 0.0;
    }
    else
    {
        _17363 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _17363;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, global_shader_uniforms, material)));
    return 1.0 - ((1.0 - m_dry) * (1.0 - m_cold));
}

static inline __attribute__((always_inline))
float m_tm_climate_bare(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float _17389;
    if (true)
    {
        float3 param = m_p;
        _17389 = m_wc_climate_bare(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    }
    else
    {
        _17389 = 0.0;
    }
    return _17389;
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
float m_wc_climate_bare_cold(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _24968;
    if (m_mm < 0.0)
    {
        _24968 = 0.0;
    }
    else
    {
        _24968 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _24968;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, global_shader_uniforms, material)));
    return m_cold / fast::max(m_dry + m_cold, 9.9999997473787516355514526367188e-06);
}

static inline __attribute__((always_inline))
float m_wc_climate_tundra(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 param = m_p;
    return 1.0 - smoothstep(3.0, 11.0, m_wc_climate_july(param, global_shader_uniforms, material));
}

static inline __attribute__((always_inline))
float m_wc_climate_cured(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0)
    {
        return 1.0 - fast::clamp(smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[1u]) * smoothstep(-8.0, 2.0, ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[2u]), 0.0, 1.0);
    }
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _6291;
    if (m_mm < 0.0)
    {
        _6291 = 0.0;
    }
    else
    {
        _6291 = 1.0 - smoothstep(500.0, 1000.0, m_mm);
    }
    return _6291;
}

static inline __attribute__((always_inline))
float m_tm_climate_cured(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float _17399;
    if (true)
    {
        float3 param = m_p;
        _17399 = m_wc_climate_cured(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    }
    else
    {
        _17399 = 0.0;
    }
    return _17399;
}

static inline __attribute__((always_inline))
float3 m_ground_wet_at(thread const float3& m_p_world, thread const float3& m_p_normal, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    uint param = 1u;
    bool _7880 = !(!sc_region_off(param, draw_call));
    bool _7887;
    if (!_7880)
    {
        _7887 = m_ts.y < 2;
    }
    else
    {
        _7887 = _7880;
    }
    if (_7887)
    {
        return float3(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    if (abs(m_r.w - 2.5) > 0.00999999977648258209228515625)
    {
        return float3(0.0);
    }
    float4 _7913;
    if (m_ts.x > 1)
    {
        _7913 = m_ground_wet_map.read(uint2(int2(1, m_ts.y - 1)), 0);
    }
    else
    {
        _7913 = float4(0.0);
    }
    float4 m_rf = _7913;
    bool m_far = abs(m_rf.w - 3.5) < 0.00999999977648258209228515625;
    int2 param_1 = m_ts;
    float m_rows = float((m_ts.y - 1) / m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map));
    float2 param_2 = m_p_world.xz;
    float4 param_3 = m_r;
    int param_4 = 0;
    int2 param_5 = m_ts;
    float param_6 = m_rows;
    float4 m_wn = m_ground_wet_block(param_2, param_3, param_4, param_5, param_6, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float4 _7956;
    if (m_far)
    {
        float2 param_7 = m_p_world.xz;
        float4 param_8 = m_rf;
        int param_9 = 1;
        int2 param_10 = m_ts;
        float param_11 = m_rows;
        _7956 = m_ground_wet_block(param_7, param_8, param_9, param_10, param_11, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    }
    else
    {
        _7956 = float4(0.0);
    }
    float4 m_wf = _7956;
    float3 m_w = float3(mix(m_wf.xy, m_wn.xy, float2(m_wn.w)), m_wn.z * m_wn.w);
    return float3(fast::clamp(m_w.x, 0.0, 1.0) * smoothstep(-0.60000002384185791015625, 0.20000000298023223876953125, m_p_normal.y), smoothstep(0.949999988079071044921875, 1.0, m_w.y) * smoothstep(0.3499999940395355224609375, 0.699999988079071044921875, m_p_normal.y), fast::clamp(m_w.z, 0.0, 1.0));
}

static inline __attribute__((always_inline))
float m_ground_deform_mud_d(thread const float3& m_p_world, thread const float4& m_d, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map)
{
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float m_worked = fast::max(smoothstep(0.008000000379979610443115234375, 0.02999999932944774627685546875, abs(m_d.x)), smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z))) * (1.0 - m_regrown);
    bool _8032 = m_d.w >= 0.0;
    bool _8038;
    if (_8032)
    {
        _8038 = m_d.w <= 1.0;
    }
    else
    {
        _8038 = _8032;
    }
    float _8039;
    if (_8038)
    {
        _8039 = 1.0 - smoothstep(0.699999988079071044921875, 0.920000016689300537109375, m_d.w);
    }
    else
    {
        _8039 = 0.0;
    }
    float3 param = m_p_world;
    float3 param_1 = float3(0.0, 1.0, 0.0);
    float m_plastic = fast::max(_8039, smoothstep(0.3499999940395355224609375, 0.550000011920928955078125, m_ground_wet_at(param, param_1, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x));
    float _8060;
    if (m_d.w < 0.0)
    {
        _8060 = smoothstep(0.0, 0.0199999995529651641845703125, -m_d.w);
    }
    else
    {
        _8060 = 0.0;
    }
    float m_wallow = _8060;
    float2 param_2 = m_p_world.xz;
    float m_laid = fast::clamp(m_ground_deposit_state(param_2, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map).x, 0.0, 1.0);
    return fast::clamp(fast::max(m_worked * m_plastic, fast::max(m_wallow, m_laid)), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_ground_deform_mud(thread const float3& m_p_world, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map)
{
    bool _8102;
    if (!true)
    {
        uint param = 1u;
        bool _8092 = !(!sc_region_off(param, draw_call));
        bool _8101;
        if (!_8092)
        {
            _8101 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _8101 = _8092;
        }
        _8102 = _8101;
    }
    else
    {
        _8102 = true;
    }
    if (_8102)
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
    float4 _22249 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _22249;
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
    float4 _14684 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _14684;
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
    float4 _21487 = m_tm_pick4(param_4, param_5);
    m_prx = param_5;
    float4 m_prw = _21487;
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
        float m_f = 1.0 - smoothstep(0.25 * _21659[m_k], 0.60000002384185791015625 * _21659[m_k], m_fp);
        if (m_f <= 0.0)
        {
            break;
        }
        float2 param = (m_p.xz / float2(_21659[m_k])) + float2(17.0 * float(m_k), 5.0 * float(m_k));
        float3 m_v = m_tm_grain_n(param);
        m_dn -= ((float3(m_v.y, 0.0, m_v.z) * _21703[m_k]) * m_f);
        m_albedo *= (1.0 + ((((m_k == 2) ? 0.119999997317790985107421875 : 0.039999999105930328369140625) * (m_v.x - 0.5)) * m_f));
    }
    return m_dn;
}

static inline __attribute__((always_inline))
float m_terrain_sand_interdune(thread const float3& m_world_pos, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_sand_interdune_map)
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
    bool _18156 = m_p_weight <= 0.0;
    bool _18164;
    if (!_18156)
    {
        _18164 = dot(m_p_wind, m_p_wind) < 0.5;
    }
    else
    {
        _18164 = _18156;
    }
    if (_18164)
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
float2 m_tm_cl_scale(thread const float3& m_p, thread const float2& m_k, thread float& m_tn, thread const float3& m_m, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    m_tn = fast::min(m_tn, 6.0);
    float3 m_st = (m_m * (0.4000000059604644775390625 / fast::max(m_tn, 0.100000001490116119384765625))) - float3(0.0, 0.4000000059604644775390625, 0.0);
    float m_pc = 0.0;
    float m_pb = 0.0;
    float2 m_g = float2(0.0);
    float _16430;
    float _16454;
    for (int m_i = -5; m_i <= 5; m_i++)
    {
        float3 m_q = m_p + (m_st * float(m_i));
        if (m_k.x > 0.0)
        {
            float3 param = m_q;
            float param_1 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_2 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            _16430 = m_tm_cl_offset_nj(param, param_1, param_2);
        }
        else
        {
            _16430 = 0.0;
        }
        float m_oc = _16430;
        if (m_k.y > 0.0)
        {
            float3 param_3 = m_q;
            _16454 = m_tm_bk_offset(param_3);
        }
        else
        {
            _16454 = 0.0;
        }
        float m_ob = _16454;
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
float m_tm_unturned(thread const float3& m_p, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_stand_map)
{
    uint param = 5u;
    bool _22298 = !(!sc_region_off(param, draw_call));
    bool _22308;
    if (!_22298)
    {
        _22308 = ((device float*)&global_shader_uniforms.data[material.m_terrain_stand_rect])[2u] <= 0.0;
    }
    else
    {
        _22308 = _22298;
    }
    if (_22308)
    {
        return 1.0;
    }
    float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_stand_rect].xy) / global_shader_uniforms.data[material.m_terrain_stand_rect].zw;
    bool _22329 = any(m_uv < float2(0.0));
    bool _22336;
    if (!_22329)
    {
        _22336 = any(m_uv > float2(1.0));
    }
    else
    {
        _22336 = _22329;
    }
    if (_22336)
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
    float _22371;
    if (m_ph < 0.2800000011920928955078125)
    {
        _22371 = (((-0.5) * m_ph) * m_ph) + (0.14000000059604644775390625 * m_ph);
    }
    else
    {
        _22371 = (0.1944444477558135986328125 * (((1.0 - m_ph) * (1.0 - m_ph)) - 0.518400013446807861328125)) + (0.14000000059604644775390625 * (m_ph - 0.2800000011920928955078125));
    }
    return _22371;
}

static inline __attribute__((always_inline))
float m_wc_tc_o(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _22403;
    if (m_ph < 0.2800000011920928955078125)
    {
        _22403 = -m_ph;
    }
    else
    {
        _22403 = ((-0.2800000011920928955078125) * (1.0 - m_ph)) / 0.7200000286102294921875;
    }
    return _22403 + 0.14000000059604644775390625;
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
float2 m_tm_terracette(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_terrain_stand_map)
{
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _22807 = (m_share > 0.0) && true;
    bool _22815;
    if (_22807)
    {
        _22815 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _22815 = _22807;
    }
    if (_22815)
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
    float2 _22842;
    if (m_eta > 0.0)
    {
        float3 param_5 = m_p;
        float2 param_6 = m_grad;
        float param_7 = m_width;
        float param_8 = m_share * m_eta;
        _22842 = m_wc_terracette_step(param_5, param_6, param_7, param_8);
    }
    else
    {
        _22842 = float2(0.0);
    }
    return _22842;
}

static inline __attribute__((always_inline))
float m_tm_terracette_var(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_dune_cover_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_terrain_stand_map)
{
    float2 param = m_grad;
    float param_1 = m_width;
    float m_eta = m_tm_terracette_eta(param, param_1);
    bool _22867 = m_eta >= 1.0;
    bool _22876;
    if (!_22867)
    {
        _22876 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] <= 0.0;
    }
    else
    {
        _22876 = _22867;
    }
    if (_22876)
    {
        return 0.0;
    }
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    bool _22892;
    if (true)
    {
        _22892 = ((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0;
    }
    else
    {
        _22892 = true;
    }
    if (_22892)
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
    float _16795;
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
            _16795 = exp((1.10000002384185791015625 * ((m_tm_cl_hash(param_5, param_6, param_7) + m_tm_cl_hash(param_8, param_9, param_10)) - 1.0)) * 1.7000000476837158203125);
        }
        else
        {
            _16795 = 0.0;
        }
        m_wb[m_i] = _16795;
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
            bool _16859 = m_fu0 < (m_acc + m_th);
            bool _16867;
            if (!_16859)
            {
                _16867 = m_i_1 == (m_nb - 1);
            }
            else
            {
                _16867 = _16859;
            }
            if (_16867)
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
    int _16888;
    if ((m_bi + 1) < m_nb)
    {
        _16888 = m_bed + 1;
    }
    else
    {
        _16888 = (m_unit + 1) * 8;
    }
    int m_bed_up = _16888;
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
float m_wc_varnish(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float _24998;
    if (m_mm < 0.0)
    {
        _24998 = 0.0;
    }
    else
    {
        _24998 = 1.0 - smoothstep(180.0, 400.0, m_mm);
    }
    return _24998;
}

static inline __attribute__((always_inline))
float m_wc_cliff_above_foot(thread const float3& m_p, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_cliff_foot_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_rect])[2u] > 0.0)
    {
        float2 m_v_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_cliff_rect].xy) / global_shader_uniforms.data[material.m_terrain_cliff_rect].zw;
        bool _24495 = all(m_v_uv > float2(0.0199999995529651641845703125));
        bool _24502;
        if (_24495)
        {
            _24502 = all(m_v_uv < float2(0.980000019073486328125));
        }
        else
        {
            _24502 = _24495;
        }
        if (_24502)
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
    float _24701;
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
        float _24722 = m_wc_drip_1d(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
        _24701 = _24722;
    }
    else
    {
        _24701 = 0.0;
    }
    float m_a = _24701;
    float _24728;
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
        float _24750 = m_wc_drip_1d(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
        _24728 = _24750;
    }
    else
    {
        _24728 = 0.0;
    }
    float m_b = _24728;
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
    float4 _21435;
    if (m_far > 0.0)
    {
        float2 param_9 = m_q;
        float param_10 = m_w3;
        float param_11 = m_shift;
        _21435 = mix(m_r, float4(0.550000011920928955078125 * m_tm_ros_dens(param_9, param_10, param_11), m_yellow_bias * 0.60000002384185791015625, 0.0, 1.0), float4(m_far));
    }
    else
    {
        _21435 = m_r;
    }
    return _21435;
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
    float2 _13080;
    float _13156;
    float _13217;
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
            _13080 = ((m_dc * m_c) + (m_ds * m_s)) / float2(m_len);
        }
        else
        {
            _13080 = float2(0.0);
        }
        float2 m_dl = _13080;
        m_dc = (m_dc - (((m_dl * m_c) * m_hm) / float2(m_den))) / float2(m_den);
        m_ds = (m_ds - (((m_dl * m_s) * m_hm) / float2(m_den))) / float2(m_den);
        m_c /= m_den;
        m_s /= m_den;
        float m_raw = m_c * 0.5;
        float m_faded = m_fade + ((m_raw - m_fade) * m_mask);
        m_fd = ((m_fd * (1.0 - m_mask)) + (m_dc * (m_mask * 0.5))) + (m_md * (m_raw - m_fade));
        if (m_footprint > 0.0)
        {
            _13156 = fast::clamp(2.0 - ((8.0 * m_footprint) / m_lambda), 0.0, 1.0);
        }
        else
        {
            _13156 = 1.0;
        }
        float m_aa = _13156;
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
            _13217 = (2.0 * (1.0 - m_as)) * m_sgn;
        }
        else
        {
            _13217 = 0.0;
        }
        float m_de = _13217;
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
float3 m_terrain_detail_normal(thread const float3& m_world_pos, thread const float3& m_world_normal, thread const int& m_octaves, thread const float& m_footprint, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_detail_keep_map, texture2d<float> m_terrain_ice_flow)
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
        float _13354;
        float2 _13371;
        float3 _13413;
        for (int m_a = 0; m_a < 2; m_a++)
        {
            if (m_a == 0)
            {
                _13354 = m_an.x;
            }
            else
            {
                _13354 = m_an.y;
            }
            float m_wa = _13354;
            if (m_wa < 0.0199999995529651641845703125)
            {
                continue;
            }
            if (m_a == 0)
            {
                _13371 = float2(m_world_pos.z, m_world_pos.y);
            }
            else
            {
                _13371 = float2(m_world_pos.x, m_world_pos.y);
            }
            float2 m_q = _13371;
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
                _13413 = float3(0.0, -m_d.y, -m_d.x);
            }
            else
            {
                _13413 = float3(-m_d.x, -m_d.y, 0.0);
            }
            m_dn += (_13413 * m_wa);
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
            float _13565;
            if (m_a_1 > 0.0)
            {
                _13565 = m_a_1 * (1.0 - (0.699999988079071044921875 * m_wear));
            }
            else
            {
                _13565 = m_a_1 * (1.0 + (0.800000011920928955078125 * m_wear));
            }
            float m_a2 = _13565;
            m_d_1 += (m_f * (m_a2 - m_a_1));
            float2 m_fp = float2(-m_f.y, m_f.x);
            float m_sl = 0.3499999940395355224609375;
            float _13598;
            if (m_footprint > 0.0)
            {
                _13598 = fast::clamp(2.0 - ((8.0 * m_footprint) / m_sl), 0.0, 1.0);
            }
            else
            {
                _13598 = 1.0;
            }
            float m_aa = _13598;
            float m_ph = ((dot(m_world_pos.xz, m_fp) * 6.283185482025146484375) / m_sl) + (3.0 * sin(dot(m_world_pos.xz, m_f) * 0.699999988079071044921875));
            m_d_1 += (m_fp * (((((0.0599999986588954925537109375 * m_wear) * m_aa) * m_face) * m_keep) * cos(m_ph)));
        }
    }
    float3 m_flat_n = fast::normalize(float3(-(m_g.x + m_d_1.x), 1.0, -(m_g.y + m_d_1.y)));
    float3 _13657;
    if (m_face < 1.0)
    {
        _13657 = fast::normalize((m_flat_n + m_wall_n) - m_world_normal);
    }
    else
    {
        _13657 = m_flat_n;
    }
    return _13657;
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
    float4x4 _2826 = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3x3 inv_view = float3x3(_2826[0].xyz, _2826[1].xyz, _2826[2].xyz);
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
    float4 _19157;
    if (m_n1)
    {
        _19157 = m_a;
    }
    else
    {
        _19157 = m_n2 ? m_c2 : m_b;
    }
    m_b = _19157;
    float _19168;
    if (m_n1)
    {
        _19168 = m_da;
    }
    else
    {
        float _19174;
        if (m_n2)
        {
            _19174 = m_dd.z;
        }
        else
        {
            _19174 = m_db;
        }
        _19168 = _19174;
    }
    m_db = _19168;
    m_a = m_n1 ? m_c2 : m_a;
    m_da = fast::min(m_da, m_dd.z);
    m_n1 = m_dd.w < m_da;
    m_n2 = m_dd.w < m_db;
    float4 _19200;
    if (m_n1)
    {
        _19200 = m_a;
    }
    else
    {
        _19200 = m_n2 ? m_c3 : m_b;
    }
    m_b = _19200;
    float _19211;
    if (m_n1)
    {
        _19211 = m_da;
    }
    else
    {
        float _19217;
        if (m_n2)
        {
            _19217 = m_dd.w;
        }
        else
        {
            _19217 = m_db;
        }
        _19211 = _19217;
    }
    m_db = _19211;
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
    float _19247 = m_tm_rd_near_pick(param, param_1, param_2, param_3);
    m_a = param_2;
    m_b = param_3;
    if (_19247 < 0.0)
    {
        float3 param_4 = m_q;
        m_n = m_tm_rd_near(param_4);
        m_TmRdNear param_5 = m_n;
        float3 param_6 = m_q;
        float4 param_7;
        float4 param_8;
        float _19262 = m_tm_rd_near_pick(param_5, param_6, param_7, param_8);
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
    float _19579;
    float _19596;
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
    float _19762;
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
                _19579 = (m_t_max * ((float(m_i) - 1.0) + m_j)) / float(m_steps - 1);
            }
            else
            {
                if (m_mode == 1)
                {
                    _19596 = 0.5 * (m_t0 + m_t1);
                }
                else
                {
                    _19596 = fast::min((((float(m_i) - m_off) + 0.5) * m_st) / m_latl, m_t_max);
                }
                _19579 = _19596;
            }
            float m_t = _19579;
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
            float _19692 = m_tm_rd_near_pick(param_12, param_13, param_14, param_15);
            m_a = param_14;
            m_b = param_15;
            if ((_19692 < 0.0) && (m_m > 0))
            {
                break;
            }
            float4 param_16 = m_a;
            float4 param_17 = m_b;
            float param_18 = 0.550000011920928955078125;
            float param_19 = m_side;
            float _19712 = m_tm_rd_stone1(param_16, param_17, param_18, param_19, param_20);
            float m_se = param_20;
            float m_top = _19712;
            if ((m_se <= 0.0500000007450580596923828125) && (m_kc > 0.0))
            {
                float3 param_21 = m_q;
                m_TmRdNear param_22 = m_chip;
                float3 param_23 = m_tm_rd_chip_cells(param_21);
                float _19729 = m_tm_rd_near_pick(param_22, param_23, param_24, param_25);
                m_a = param_24;
                m_b = param_25;
                if ((_19729 < 0.0) && (m_m > 0))
                {
                    break;
                }
                float4 param_26 = m_a;
                float4 param_27 = m_b;
                float param_28 = 0.60000002384185791015625;
                float param_29 = m_side;
                float _19750 = m_tm_rd_stone1(param_26, param_27, param_28, param_29, param_30);
                m_se = param_30;
                m_top = fast::max(m_top, (0.449999988079071044921875 * m_kc) * _19750);
            }
            float m_s = m_h * (1.0 - m_top);
            if (m_mode == 2)
            {
                _19762 = m_depth - (m_t * m_up);
            }
            else
            {
                _19762 = m_t * m_down;
            }
            float m_d = _19762;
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
            bool _19880 = (dot(m_l, m_l) < 0.5) || (m_up <= 0.0199999995529651641845703125);
            bool _19886;
            if (!_19880)
            {
                _19886 = m_depth <= 9.9999997473787516355514526367188e-05;
            }
            else
            {
                _19886 = _19880;
            }
            if (_19886 || (m_latl < 0.001000000047497451305389404296875))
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
    float _20003 = m_tm_rd_stone1(param_5, param_6, param_7, param_8, param_9);
    m_se = param_9;
    float m_top = _20003;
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
    float _20038 = m_tm_rd_stone1(param_15, param_16, param_17, param_18, param_19);
    float m_se2 = param_19;
    float m_small = (0.449999988079071044921875 * m_kc) * _20038;
    float _20044;
    if (m_small > m_top)
    {
        _20044 = m_a.w;
    }
    else
    {
        _20044 = m_id;
    }
    m_id = _20044;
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
            float _20854 = m_tm_rd_stone(param_27, param_28, param_29, param_30, param_31, param_32, param_33, material);
            m_big = param_30;
            m_chip = param_31;
            m_id = param_32;
            m_se = param_33;
            m_stone = m_blocks * _20854;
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
    float3 _21054;
    float3 _21060;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        if (m_i == 1)
        {
            _21054 = float3(1.0, 0.0, 0.0);
        }
        else
        {
            if (m_i == 2)
            {
                _21060 = float3(0.0, 1.0, 0.0);
            }
            else
            {
                _21060 = (m_i == 3) ? float3(0.0, 0.0, 1.0) : float3(0.0);
            }
            _21054 = _21060;
        }
        float3 m_o = _21054;
        float3 param = m_p + (m_o * m_e);
        float param_1 = m_face;
        float param_2 = m_scree;
        float param_3 = m_blocks;
        float3 param_4 = m_dx;
        float3 param_5 = m_dy;
        m_TmRdNear param_6 = m_face_n;
        m_TmRdNear param_7 = m_big;
        m_TmRdNear param_8 = m_chip;
        float2 _21092 = m_tm_rd_height(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, material);
        m_face_n = param_6;
        m_big = param_7;
        m_chip = param_8;
        float2 m_hh = _21092;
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
    float _20090 = m_tm_rd_stone(param_4, param_5, param_6, param_7, param_8, param_9, param_10, material);
    m_big = param_7;
    m_chip = param_8;
    float m_hid = param_9;
    float m_se = param_10;
    float m_st = _20090;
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
    float _14945 = m_tm_cl_rise(param, param_1, param_2, param_3);
    float3 m_lt = param_3;
    float m_rise = _14945;
    if (m_rise <= 0.0199999995529651641845703125)
    {
        return 1.0;
    }
    float m_run = fast::max(length(m_lt), 0.001000000047497451305389404296875);
    float m_w = fast::max((0.009300000034272670745849609375 * m_run) / ((m_run * m_run) + (m_rise * m_rise)), 0.0062000001780688762664794921875);
    return smoothstep(-m_w, m_w, (atan(m_rise / m_run) - (m_h * 1.5707962512969970703125)) + (0.5 * m_w));
}

static inline __attribute__((always_inline))
float m_tm_cl_rest_coarse(thread const float3& m_p, thread const float3& m_k, thread const float& m_tn, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float m_o = 0.0;
    if (m_k.x > 0.0)
    {
        float m_fl = smoothstep(0.25, 0.699999988079071044921875, fast::min(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn, 6.0 * fast::max(((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u], 0.0)));
        float _17004;
        if (m_fl < 1.0)
        {
            float3 param = m_p * 0.699999988079071044921875;
            _17004 = 0.5 * (m_tm_cl_noise(param) - 0.5);
        }
        else
        {
            _17004 = 0.0;
        }
        float m_even = _17004;
        float _17018;
        if (m_fl > 0.0)
        {
            float3 param_1 = float3(m_p.x, m_p.y * 0.25, m_p.z) * 0.699999988079071044921875;
            _17018 = 0.5 * (m_tm_cl_noise(param_1) - 0.5);
        }
        else
        {
            _17018 = 0.0;
        }
        float m_drawn = _17018;
        m_o = m_k.x * mix(m_even, m_drawn, m_fl);
    }
    float _17047;
    if (m_k.y > 0.0)
    {
        float3 param_2 = m_p;
        _17047 = m_k.y * m_tm_bk_offset(param_2);
    }
    else
    {
        _17047 = 0.0;
    }
    float _17062;
    if (m_k.z > 0.0)
    {
        float3 param_3 = m_p;
        float param_4 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
        _17062 = m_k.z * m_tm_cl_joints(param_3, param_4);
    }
    else
    {
        _17062 = 0.0;
    }
    return (m_o + _17047) + _17062;
}

static inline __attribute__((always_inline))
float m_tm_cl_shadow(thread const float3& m_p, thread const float3& m_nb, thread const float3& m_k, thread const float3& m_l, thread const float& m_e, thread const float& m_j, thread const bool& m_hz, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 m_m = fast::normalize(float3(m_nb.x, 0.0, m_nb.z));
    float3 param = m_nb;
    float3 param_1 = m_m;
    float3 param_2 = m_l;
    float3 param_3;
    float _17099 = m_tm_cl_rise(param, param_1, param_2, param_3);
    float3 m_lt = param_3;
    float m_rise = _17099;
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
    float _17182;
    bool _17211;
    float _17249;
    int param_7;
    bool _17281;
    for (int m_i = -1; m_i < m_steps; m_i++)
    {
        float m_u = (float(m_i) + m_j) / float(m_steps);
        if (m_i < 0)
        {
            _17182 = 0.0;
        }
        else
        {
            _17182 = fast::max((m_t_max * m_u) * m_u, 2.0 * m_e);
        }
        float m_t = _17182;
        float m_s = m_o0 + (m_rise * m_t);
        float m_w = fast::max(m_t * 0.009300000034272670745849609375, m_e);
        bool _17207 = m_i >= 0;
        bool _17235;
        if (_17207)
        {
            if (m_hz)
            {
                _17211 = (m_top - m_o0) <= (m_hs * m_t);
            }
            else
            {
                bool _17223 = m_vis <= 0.0;
                bool _17233;
                if (!_17223)
                {
                    _17233 = (m_s - m_top) >= (0.5 * m_w);
                }
                else
                {
                    _17233 = _17223;
                }
                _17211 = _17233;
            }
            _17235 = _17211;
        }
        else
        {
            _17235 = _17207;
        }
        if (_17235)
        {
            break;
        }
        float3 m_a = m_p + (m_lt * m_t);
        if (m_k.x > 0.0)
        {
            float3 param_4 = m_a;
            float param_5 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u] * m_tn;
            float param_6 = ((device float*)&global_shader_uniforms.data[material.m_terrain_cliff_relief])[0u];
            float _17270 = m_tm_cl_beds(param_4, param_5, param_6, param_7);
            int m_bed = param_7;
            _17249 = m_k.x * _17270;
        }
        else
        {
            _17249 = 0.0;
        }
        float m_o = _17249;
        bool _17276 = m_i < 0;
        bool _17303;
        if (!_17276)
        {
            if (m_hz)
            {
                _17281 = ((m_o + m_rest) - m_o0) > (m_hs * m_t);
            }
            else
            {
                _17281 = ((m_s - m_o) - m_rest) < (0.5 * m_w);
            }
            _17303 = _17281;
        }
        else
        {
            _17303 = _17276;
        }
        if (_17303)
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
    float _17343;
    if (m_hz)
    {
        _17343 = atan(m_hs / m_run) / 1.5707962512969970703125;
    }
    else
    {
        _17343 = m_vis;
    }
    return _17343;
}

static inline __attribute__((always_inline))
float3 m_tm_gc_type_color(texture2d<float> m_m, thread const float2& m_uv, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material)
{
    int2 m_sz = int2(m_m.get_width(), m_m.get_height());
    float2 m_t = (fast::clamp(m_uv, float2(0.0), float2(1.0)) * float2(m_sz)) - float2(0.5);
    float2 m_b = floor(m_t);
    float2 m_f = m_t - m_b;
    float3 m_c = float3(0.0);
    float m_w = 0.0;
    float _17770;
    float _17782;
    for (int m_j = 0; m_j < 2; m_j++)
    {
        for (int m_i = 0; m_i < 2; m_i++)
        {
            int2 m_q = clamp(int2(m_b) + int2(m_i, m_j), int2(0), m_sz - int2(1));
            float4 m_s = m_m.read(uint2(m_q), 0);
            if (m_i == 0)
            {
                _17770 = 1.0 - m_f.x;
            }
            else
            {
                _17770 = m_f.x;
            }
            if (m_j == 0)
            {
                _17782 = 1.0 - m_f.y;
            }
            else
            {
                _17782 = m_f.y;
            }
            float m_wb = (_17770 * _17782) * (((m_s.x + m_s.y) + m_s.z) + 0.001000000047497451305389404296875);
            m_c += (material.m_tm_gc_colors[clamp(int((m_s.w * 255.0) + 0.5) / 32, 0, 7)] * m_wb);
            m_w += m_wb;
        }
    }
    return m_c / float3(fast::max(m_w, 9.9999999747524270787835121154785e-07));
}

static inline __attribute__((always_inline))
float3 m_tm_gc_cover(thread const float2& m_xz, thread float3& m_stone, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_tm_gc_far, texture2d<float> m_tm_gc_near)
{
    float2 m_un = (m_xz - material.m_tm_gc_near_rect.xy) / material.m_tm_gc_near_rect.zw;
    float2 m_uf = (m_xz - material.m_tm_gc_far_rect.xy) / material.m_tm_gc_far_rect.zw;
    float2 m_en = fast::min(m_un, float2(1.0) - m_un);
    float m_wn = smoothstep(0.0, 0.125, fast::min(m_en.x, m_en.y));
    float2 m_ef = fast::min(m_uf, float2(1.0) - m_uf);
    float m_wf = smoothstep(0.0, 0.02999999932944774627685546875, fast::min(m_ef.x, m_ef.y));
    float3 m_c = m_tm_gc_far.sample(SAMPLER_LINEAR_CLAMP, m_uf).xyz * m_wf;
    float3 _17891;
    if (m_wn < 1.0)
    {
        float2 param = m_uf;
        _17891 = m_tm_gc_type_color(m_tm_gc_far, param, SAMPLER_LINEAR_CLAMP, material);
    }
    else
    {
        _17891 = float3(0.0);
    }
    m_stone = _17891;
    if (m_wn > 0.0)
    {
        m_c = mix(m_c, m_tm_gc_near.sample(SAMPLER_LINEAR_CLAMP, m_un).xyz, float3(m_wn));
        float2 param_1 = m_un;
        m_stone = mix(m_stone, m_tm_gc_type_color(m_tm_gc_near, param_1, SAMPLER_LINEAR_CLAMP, material), float3(m_wn));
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
float2 m_forest_floor_at(thread const float3& m_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_forest_floor_map)
{
    uint param = 4u;
    bool _4151 = !(!sc_region_off(param, draw_call));
    bool _4161;
    if (!_4151)
    {
        _4161 = ((device float*)&global_shader_uniforms.data[material.m_forest_floor_rect])[2u] <= 0.0;
    }
    else
    {
        _4161 = _4151;
    }
    if (_4161)
    {
        return float2(0.0);
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_forest_floor_rect].xy) / global_shader_uniforms.data[material.m_forest_floor_rect].zw;
    bool _4182 = any(m_uv < float2(0.0));
    bool _4189;
    if (!_4182)
    {
        _4189 = any(m_uv > float2(1.0));
    }
    else
    {
        _4189 = _4182;
    }
    if (_4189)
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
    float2 _4120 = m_ff_hash2(param);
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 _4125 = m_ff_hash2(param_1);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 _4133 = m_ff_hash2(param_2);
    float2 param_3 = m_i + float2(1.0);
    float2 _4138 = m_ff_hash2(param_3);
    return mix(mix(_4120.x, _4125.x, m_f.x), mix(_4133.x, _4138.x, m_f.x), m_f.y);
}

static inline __attribute__((always_inline))
float4 m_ff_leaf_layer(thread const float2& m_xz, thread const float& m_s, thread const float& m_seed)
{
    float2 m_p = (m_xz / float2(m_s)) + float2(m_seed);
    float2 m_cell = floor(m_p);
    float m_best = -1.0;
    float4 m_col = float4(0.0);
    float3 _4358;
    float3 _4368;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            float2 param = m_c;
            float2 _4260 = m_ff_hash2(param);
            float2 m_h = _4260;
            float2 param_1 = m_c + float2(17.3099994659423828125);
            float2 _4267 = m_ff_hash2(param_1);
            float2 m_h2 = _4267;
            float2 m_centre = (m_c + float2(0.1500000059604644775390625)) + (m_h * 0.699999988079071044921875);
            float m_ang = m_h.y * 6.283199787139892578125;
            float2 m_dir = float2(cos(m_ang), sin(m_ang));
            float2 m_q = m_p - m_centre;
            float m_len = 0.550000011920928955078125 + (0.4000000059604644775390625 * m_h2.x);
            float m_u = dot(m_q, m_dir) / m_len;
            float m_v = dot(m_q, float2(-m_dir.y, m_dir.x)) / (m_len * 0.60000002384185791015625);
            float m_wdt = ((1.0 - (m_u * m_u)) * (1.0 - (0.3499999940395355224609375 * m_u))) * (0.699999988079071044921875 + (0.300000011920928955078125 * m_h2.y));
            float m_inside = m_wdt - (m_v * m_v);
            bool _4333 = m_inside > 0.0;
            bool _4340;
            if (_4333)
            {
                _4340 = m_h2.y > m_best;
            }
            else
            {
                _4340 = _4333;
            }
            if (_4340)
            {
                m_best = m_h2.y;
                float m_k = fract((m_h.x * 7.13000011444091796875) + (m_h2.x * 3.7000000476837158203125));
                if (m_k < 0.550000011920928955078125)
                {
                    _4358 = float3(0.23999999463558197021484375, 0.115000002086162567138671875, 0.04500000178813934326171875);
                }
                else
                {
                    if (m_k < 0.800000011920928955078125)
                    {
                        _4368 = float3(0.1500000059604644775390625, 0.07999999821186065673828125, 0.037000000476837158203125);
                    }
                    else
                    {
                        _4368 = (m_k < 0.920000016689300537109375) ? float3(0.300000011920928955078125, 0.189999997615814208984375, 0.100000001490116119384765625) : float3(0.1500000059604644775390625, 0.119999997317790985107421875, 0.085000000894069671630859375);
                    }
                    _4358 = _4368;
                }
                float3 m_c0 = _4358;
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
    float3 _4552;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            float2 m_c = m_cell + float2(float(m_i), float(m_j));
            for (int m_n = 0; m_n < 2; m_n++)
            {
                float2 param = m_c + float2(float(m_n) * 31.700000762939453125);
                float2 _4480 = m_ff_hash2(param);
                float2 m_h = _4480;
                float2 param_1 = (m_c + float2(float(m_n) * 31.700000762939453125)) + float2(5.099999904632568359375);
                float2 _4492 = m_ff_hash2(param_1);
                float2 m_h2 = _4492;
                float2 m_q = m_p - (m_c + m_h);
                float m_ang = m_h2.x * 6.283199787139892578125;
                float2 m_dir = float2(cos(m_ang), sin(m_ang));
                float m_u = dot(m_q, m_dir);
                float m_v = dot(m_q, float2(-m_dir.y, m_dir.x));
                float m_half_len = 0.800000011920928955078125 + (0.60000002384185791015625 * m_h2.y);
                bool _4530 = abs(m_u) < m_half_len;
                bool _4536;
                if (_4530)
                {
                    _4536 = abs(m_v) < 0.07999999821186065673828125;
                }
                else
                {
                    _4536 = _4530;
                }
                if (_4536)
                {
                    float m_k = fract((m_h.x * 5.30000019073486328125) + (m_h2.y * 2.099999904632568359375));
                    if (m_k < 0.5)
                    {
                        _4552 = float3(0.2700000107288360595703125, 0.119999997317790985107421875, 0.039999999105930328369140625);
                    }
                    else
                    {
                        _4552 = (m_k < 0.800000011920928955078125) ? float3(0.1599999964237213134765625, 0.0900000035762786865234375, 0.04500000178813934326171875) : float3(0.3400000035762786865234375, 0.25, 0.14000000059604644775390625);
                    }
                    float3 m_c0 = _4552;
                    m_col = float4(m_c0 * (0.800000011920928955078125 + (0.20000000298023223876953125 * (1.0 - (abs(m_v) / 0.07999999821186065673828125)))), 1.0);
                }
            }
        }
    }
    return m_col;
}

static inline __attribute__((always_inline))
float3 m_forest_litter(thread const float3& m_world_pos, thread const float& m_conifer, thread const float& m_footprint, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss)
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
        float4 _4680;
        if (m_f0 < 1.0)
        {
            float2 param_2 = m_xz;
            float param_3 = 0.0599999986588954925537109375;
            float param_4 = 0.0;
            _4680 = m_ff_leaf_layer(param_2, param_3, param_4);
        }
        else
        {
            _4680 = float4(0.0);
        }
        float3 param_5 = m_leaves;
        float4 param_6 = _4680;
        float3 param_7 = m_mean;
        float param_8 = 0.85000002384185791015625;
        float param_9 = m_f0;
        m_leaves = m_ff_layer_blend(param_5, param_6, param_7, param_8, param_9);
        float4 _4701;
        if (m_f1 < 1.0)
        {
            float2 param_10 = m_xz;
            float param_11 = 0.04500000178813934326171875;
            float param_12 = 41.0;
            _4701 = m_ff_leaf_layer(param_10, param_11, param_12);
        }
        else
        {
            _4701 = float4(0.0);
        }
        float3 param_13 = m_leaves;
        float4 param_14 = _4701;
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
        float4 _4801;
        if (m_f < 1.0)
        {
            float2 param_27 = m_xz;
            float param_28 = 0.02500000037252902984619140625;
            float param_29 = 7.0;
            _4801 = m_ff_needle_layer(param_27, param_28, param_29);
        }
        else
        {
            _4801 = float4(0.0);
        }
        float3 param_30 = m_duff;
        float4 param_31 = _4801;
        float3 param_32 = float3(0.17000000178813934326171875, 0.085000000894069671630859375, 0.0350000001490116119384765625);
        float param_33 = 0.75;
        float param_34 = m_f;
        m_duff = m_ff_layer_blend(param_30, param_31, param_32, param_33, param_34);
        float4 _4825;
        if (m_f < 1.0)
        {
            float2 param_35 = m_xz;
            float param_36 = 0.01899999938905239105224609375;
            float param_37 = 23.0;
            _4825 = m_ff_needle_layer(param_35, param_36, param_37);
        }
        else
        {
            _4825 = float4(0.0);
        }
        float3 param_38 = m_duff;
        float4 param_39 = _4825;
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
        float _4933;
        if (((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[2u] > 0.0)
        {
            float2 param_55 = (m_xz * 0.0900000035762786865234375) + float2(31.0);
            float param_56 = ((device float*)&global_shader_uniforms.data[material.m_forest_scan_tile])[2u];
            float2 param_57 = m_xz;
            float param_58 = m_ff_noise(param_55);
            _4933 = m_ff_scan(m_forest_scan_moss, param_56, param_57, param_58, SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT);
        }
        else
        {
            float2 param_59 = m_xz * 23.0;
            _4933 = 0.699999988079071044921875 + (0.5 * m_ff_noise(param_59));
        }
        m_moss_c *= _4933;
        m_duff = mix(m_duff, m_moss_c, float3(m_moss * 0.85000002384185791015625));
        m_c = mix(m_c, m_duff, float3(m_needle));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float3 m_forest_floor(thread const float3& m_world_pos, thread const float3& m_albedo, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_forest_floor_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss)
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
float m_crop_ground_field(thread const float3& m_world_pos, thread float4& m_r_look, thread float4& m_r_drill, thread float& m_r_wheel, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT)
{
    m_r_look = float4(0.0);
    m_r_drill = float4(0.0);
    m_r_wheel = 0.0;
    uint param = 4u;
    bool _3130 = !(!sc_region_off(param, draw_call));
    bool _3139;
    if (!_3130)
    {
        _3139 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _3139 = _3130;
    }
    if (_3139)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    bool _3160 = any(m_uv < float2(0.0));
    bool _3167;
    if (!_3160)
    {
        _3167 = any(m_uv >= float2(1.0));
    }
    else
    {
        _3167 = _3160;
    }
    if (_3167)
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
float m_crop_ground_field_slot(thread const float3& m_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT)
{
    uint param = 4u;
    bool _3226 = !(!sc_region_off(param, draw_call));
    bool _3235;
    if (!_3226)
    {
        _3235 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _3235 = _3226;
    }
    if (_3235)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_crop_ground_rect].xy) / global_shader_uniforms.data[material.m_crop_ground_rect].zw;
    bool _3256 = any(m_uv < float2(0.0));
    bool _3263;
    if (!_3256)
    {
        _3263 = any(m_uv >= float2(1.0));
    }
    else
    {
        _3263 = _3256;
    }
    if (_3263)
    {
        return 0.0;
    }
    int2 m_size = int2(m_crop_ground_map.get_width(), m_crop_ground_map.get_height());
    return floor((m_crop_ground_map.read(uint2(int2(m_uv * float2(m_size))), 0).x * 255.0) + 0.5);
}

static inline __attribute__((always_inline))
float m_crop_canopy_h(thread const float2& m_q, thread const float2& m_nrow, thread const float& m_row_spacing, thread const float& m_H, thread const float& m_closed, thread const float& m_ear_f, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT)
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
float3 m_crop_ground(thread const float3& m_world_pos, thread const float3& m_albedo, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT)
{
    float3 param = m_world_pos;
    float4 param_1;
    float4 param_2;
    float param_3;
    float _3297 = m_crop_ground_field(param, param_1, param_2, param_3, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float4 m_look = param_1;
    float4 m_drill = param_2;
    float m_wheel = param_3;
    if (_3297 <= 0.0)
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
        float _3385;
        if (((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] < 0.0)
        {
            _3385 = 1.0;
        }
        else
        {
            _3385 = 1.0 - fast::clamp((m_drill.z - m_dist) / m_drill.w, 0.0, 1.0);
        }
        m_gone = _3385;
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
    bool _3691 = (m_gone > 0.0) && (m_H > 0.0500000007450580596923828125);
    bool _3699;
    if (_3691)
    {
        _3699 = ((device float*)&global_shader_uniforms.data[material.m_crop_ground_fade])[3u] != 0.0;
    }
    else
    {
        _3699 = _3691;
    }
    if (_3699)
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
float3 m_grass_ground_undergrowth(thread const float3& m_world_pos, thread const float3& m_albedo, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_grass_ground_litter)
{
    uint param = 3u;
    bool _5468 = !(!sc_region_off(param, draw_call));
    bool _5477;
    if (!_5468)
    {
        _5477 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _5477 = _5468;
    }
    if (_5477)
    {
        return m_albedo;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    bool _5499 = any(m_uv < float2(0.0));
    bool _5506;
    if (!_5499)
    {
        _5506 = any(m_uv > float2(1.0));
    }
    else
    {
        _5506 = _5499;
    }
    if (_5506)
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
float m_grass_ground_tread(thread const float3& m_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_grass_ground_map)
{
    uint param = 3u;
    bool _5305 = !(!sc_region_off(param, draw_call));
    bool _5314;
    if (!_5305)
    {
        _5314 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _5314 = _5305;
    }
    if (_5314)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    bool _5335 = any(m_uv < float2(0.0));
    bool _5342;
    if (!_5335)
    {
        _5342 = any(m_uv > float2(1.0));
    }
    else
    {
        _5342 = _5335;
    }
    if (_5342)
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
float m_grass_ground_worn(thread const float2& m_p_xz, thread const float& m_p_resistance, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_wear_map)
{
    bool _5085 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[3u] <= 0.0;
    bool _5094;
    if (!_5085)
    {
        _5094 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u] <= 0.0;
    }
    else
    {
        _5094 = _5085;
    }
    if (_5094)
    {
        return 1.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_wear_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u]);
    bool _5114 = any(m_uv < float2(0.0));
    bool _5121;
    if (!_5114)
    {
        _5121 = any(m_uv > float2(1.0));
    }
    else
    {
        _5121 = _5114;
    }
    if (_5121)
    {
        return 1.0;
    }
    float m_passes = m_ground_wear_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x;
    float m_x = (20.0 * m_passes) / fast::max(m_p_resistance, 1.0);
    float _5142;
    if (m_x > 0.0)
    {
        _5142 = (1.0 - smoothstep(2.5, 5.0, m_x)) / (1.0 + (m_x * m_x));
    }
    else
    {
        _5142 = 1.0;
    }
    return _5142;
}

static inline __attribute__((always_inline))
float m_grass_ground_cover(thread const float3& m_world_pos, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    uint param = 3u;
    bool _5161 = !(!sc_region_off(param, draw_call));
    bool _5170;
    if (!_5161)
    {
        _5170 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_rect])[2u] <= 0.0;
    }
    else
    {
        _5170 = _5161;
    }
    if (_5170)
    {
        return 0.0;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_rect].xy) / global_shader_uniforms.data[material.m_grass_ground_rect].zw;
    float2 m_half_texel = float2(0.5) / float2(int2(m_grass_ground_map.get_width(), m_grass_ground_map.get_height()));
    float2 m_outside = fast::max(m_half_texel - m_uv, m_uv - (float2(1.0) - m_half_texel));
    float m_inside = 1.0 - fast::clamp(fast::max(m_outside.x, m_outside.y) / m_half_texel.x, 0.0, 1.0);
    float _5238;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[1u] > 0.0)
    {
        _5238 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_params])[1u];
    }
    else
    {
        _5238 = 300.0;
    }
    float2 param_1 = m_world_pos.xz;
    float param_2 = _5238;
    return (m_grass_ground_map.sample(SAMPLER_LINEAR_REPEAT, fast::clamp(m_uv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)).x * m_inside) * m_grass_ground_worn(param_1, param_2, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, m_ground_wear_map);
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
    float3 _5805;
    if (m_hue > 0.0)
    {
        _5805 = mix(float3(1.0), m_warm, float3(fast::min(m_hue, 1.0)));
    }
    else
    {
        _5805 = mix(float3(1.0), m_cool, float3(fast::min(-m_hue, 1.0)));
    }
    float3 m_tint = _5805;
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
float2 m_grass_graze_at(thread const float3& m_world_pos, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_graze_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_grass_graze_rect])[2u] <= 0.0)
    {
        return float2(0.0);
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_graze_rect].xy) / global_shader_uniforms.data[material.m_grass_graze_rect].zw;
    bool _5060 = any(m_uv < float2(0.0));
    bool _5067;
    if (!_5060)
    {
        _5067 = any(m_uv > float2(1.0));
    }
    else
    {
        _5067 = _5060;
    }
    if (_5067)
    {
        return float2(0.0);
    }
    return m_grass_graze_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).xy;
}

static inline __attribute__((always_inline))
float3 m_grass_turf_green(thread const float3& m_world_pos, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_graze_map)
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
    float m_lawn = m_grass_graze_at(param_18, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, m_grass_graze_map).x;
    m_c = mix(m_c, global_shader_uniforms.data[material.m_grass_ground_dry].xyz * (0.25 + (0.20000000298023223876953125 * m_streak)), float3((0.800000011920928955078125 * (1.0 - (0.699999988079071044921875 * m_lawn))) * smoothstep(0.800000011920928955078125 - (((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u] * 0.5), 0.949999988079071044921875 - (((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u] * 0.5), m_thatch)));
    m_c *= mix(float3(1.0), float3(1.059999942779541015625, 1.15999996662139892578125, 0.87999999523162841796875), float3(m_lawn));
    return m_c;
}

static inline __attribute__((always_inline))
float m_grass_turf_cured(thread const float3& m_world_pos, thread float& m_r_climate, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_terrain_climate_map)
{
    m_r_climate = 0.0;
    float3 param = m_world_pos;
    m_r_climate = m_wc_climate_cured(param, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map) * smoothstep(0.300000011920928955078125, 0.699999988079071044921875, ((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u]);
    return fast::max(smoothstep(0.449999988079071044921875, 0.949999988079071044921875, ((device float*)&global_shader_uniforms.data[material.m_grass_ground_dry])[3u]), m_r_climate);
}

static inline __attribute__((always_inline))
float3 m_grass_turf_cure(thread const float3& m_world_pos, thread const float3& m_c, thread const float& m_cured, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_graze_map)
{
    float2 m_xz = m_world_pos.xz;
    float2 param = (m_xz * 1.7000000476837158203125) + float2(5.099999904632568359375);
    float2 param_1 = (m_xz * 0.699999988079071044921875) + float2(3.2999999523162841796875);
    float3 m_straw = (powr(global_shader_uniforms.data[material.m_grass_ground_dry].xyz, float3(2.2000000476837158203125)) * (0.64999997615814208984375 + (0.25 * m_grass_noise(param)))) * (0.89999997615814208984375 + (0.20000000298023223876953125 * m_grass_noise(param_1)));
    float3 param_2 = m_world_pos;
    return mix(m_c, m_straw, float3((m_cured * 0.89999997615814208984375) * (1.0 - (0.60000002384185791015625 * m_grass_graze_at(param_2, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, m_grass_graze_map).x))));
}

static inline __attribute__((always_inline))
float3 m_grass_mow_ground(thread const float3& m_world_pos, thread float3& m_turf, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_grass_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_grass_mow_state)
{
    if (((device float*)&global_shader_uniforms.data[material.m_grass_mow_rect])[2u] <= 0.0)
    {
        return m_turf;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_grass_mow_rect].xy) / global_shader_uniforms.data[material.m_grass_mow_rect].zw;
    bool _5596 = any(m_uv < float2(0.0));
    bool _5603;
    if (!_5596)
    {
        _5603 = any(m_uv >= float2(1.0));
    }
    else
    {
        _5603 = _5596;
    }
    if (_5603)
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
        float _5681;
        if (m_md < 1.0)
        {
            _5681 = 3.0;
        }
        else
        {
            _5681 = (m_md < 2.5) ? 0.0 : 6.0;
        }
        float m_pitch = _5681;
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
float3 m_grass_ground(thread const float3& m_world_pos, thread float3& m_albedo, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_forest_floor_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_forest_scan_leaves, texture2d<float> m_forest_scan_needles, texture2d<float> m_forest_scan_moss, texture2d<float> m_grass_graze_map, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map, texture2d<float> m_grass_ground_litter, texture2d<float> m_grass_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_grass_mow_state, texture2d<float> m_terrain_climate_map)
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
    float m_cover = m_grass_ground_cover(param_10, draw_call, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_ground_wear_map, m_grass_ground_map);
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
    bool _6543 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0;
    bool _6551;
    if (_6543)
    {
        _6551 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0;
    }
    else
    {
        _6551 = _6543;
    }
    if (_6551)
    {
        m_gone_u = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0);
    }
    float3 param_11 = m_world_pos;
    float3 m_turf_green = m_grass_turf_green(param_11, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, m_grass_graze_map);
    float3 param_12 = m_world_pos;
    float param_13;
    float _6584 = m_grass_turf_cured(param_12, param_13, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_terrain_climate_map);
    float m_cured_climate = param_13;
    float m_cured = _6584;
    float3 param_14 = m_world_pos;
    float3 param_15 = m_turf_green;
    float param_16 = m_cured;
    float3 m_turf = m_grass_turf_cure(param_14, param_15, param_16, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, m_grass_graze_map);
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
        float3 _6781 = m_grass_mow_ground(param_22, param_23, global_shader_uniforms, material, m_grass_mow_map, SAMPLER_NEAREST_CLAMP, m_grass_mow_state);
        m_turf = mix(m_turf, _6781, float3(fast::max(m_gone, m_gone_u)));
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
    float2 m_lawn = m_grass_graze_at(param_27, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, m_grass_graze_map);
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
float3 m_vegetation_far(thread const float3& m_world_pos, thread const float3& m_albedo, thread const float3& m_camera_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_vegetation_far_map)
{
    uint param = 4u;
    bool _24300 = !(!sc_region_off(param, draw_call));
    bool _24310;
    if (!_24300)
    {
        _24310 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_rect])[2u] <= 0.0;
    }
    else
    {
        _24310 = _24300;
    }
    bool _24320;
    if (!_24310)
    {
        _24320 = ((device float*)&global_shader_uniforms.data[material.m_vegetation_far_range])[0u] <= 0.0;
    }
    else
    {
        _24320 = _24310;
    }
    if (_24320)
    {
        return m_albedo;
    }
    float2 m_uv = (m_world_pos.xz - global_shader_uniforms.data[material.m_vegetation_far_rect].xy) / global_shader_uniforms.data[material.m_vegetation_far_rect].zw;
    bool _24342 = any(m_uv < float2(0.0));
    bool _24349;
    if (!_24342)
    {
        _24349 = any(m_uv > float2(1.0));
    }
    else
    {
        _24349 = _24342;
    }
    if (_24349)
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
float m_ground_deform_exposed(thread const float3& m_p_world, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _7589;
    if (!true)
    {
        uint param = 1u;
        bool _7579 = !(!sc_region_off(param, draw_call));
        bool _7588;
        if (!_7579)
        {
            _7588 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _7588 = _7579;
        }
        _7589 = _7588;
    }
    else
    {
        _7589 = true;
    }
    if (_7589)
    {
        return 0.0;
    }
    float2 param_1 = m_p_world.xz;
    float4 m_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float m_relief = smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, abs(m_d.x)) * (1.0 - m_regrown);
    float m_turned = smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z));
    float _7622;
    if (m_d.w < 0.0)
    {
        _7622 = 1.0;
    }
    else
    {
        _7622 = smoothstep(0.0005000000237487256526947021484375, 0.0030000000260770320892333984375, m_d.y);
    }
    float m_water = _7622;
    return fast::max(fast::max(m_relief, m_turned), m_water);
}

static inline __attribute__((always_inline))
float m_ground_deform_relief(thread const float2& m_p_xz, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float2 param = m_p_xz;
    float4 m_d = m_ground_deform_sample(param, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    return fast::max(m_d.y, 0.0) - m_d.x;
}

static inline __attribute__((always_inline))
float m_ground_ripple(thread const float2& m_p_xz, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    uint param = 1u;
    bool _8352 = !(!sc_region_off(param, draw_call));
    bool _8362;
    if (!_8352)
    {
        _8362 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _8362 = _8352;
    }
    if (_8362)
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
float m_ground_sand_beach(thread const float3& m_p_world, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float _8463;
    if (((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[3u] > 0.5)
    {
        _8463 = 1.0 - smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[1u], ((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[1u] + 4.0, m_p_world.y - ((device float*)&global_shader_uniforms.data[material.m_ground_beach_band])[0u]);
    }
    else
    {
        _8463 = 0.0;
    }
    float m_beach = _8463;
    float _8492;
    if (((device float*)&global_shader_uniforms.data[material.m_ground_beach_scan_params])[3u] > 0.5)
    {
        _8492 = (((device float*)&global_shader_uniforms.data[material.m_ground_sand_scan_params])[3u] > 0.5) ? m_beach : 1.0;
    }
    else
    {
        _8492 = 0.0;
    }
    return _8492;
}

static inline __attribute__((always_inline))
void m_ground_mud_prepare(thread const float3& m_p_world, thread float4& m_r_d, thread float4& m_r_h4, thread float4& m_r_mud, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_mud_height, texture2d<float> m_ground_sand_scan_height, texture2d<float> m_ground_beach_scan_height)
{
    m_r_d = float4(0.0, 0.0, 1.0, 1.0);
    m_r_h4 = float4(0.0);
    m_r_mud = float4(0.0);
    bool _8610;
    if (!true)
    {
        uint param = 1u;
        bool _8600 = !(!sc_region_off(param, draw_call));
        bool _8609;
        if (!_8600)
        {
            _8609 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _8609 = _8600;
        }
        _8610 = _8609;
    }
    else
    {
        _8610 = true;
    }
    if (_8610)
    {
        return;
    }
    float2 m_xz = m_p_world.xz;
    float2 param_1 = m_xz;
    m_r_d = m_ground_deform_sample(param_1, global_shader_uniforms, material, m_ground_deform_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_deform_near_map);
    float3 param_2 = m_p_world;
    float4 param_3 = m_r_d;
    float m_m = m_ground_deform_mud_d(param_2, param_3, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    float _8629;
    if (m_m < 1.0)
    {
        float2 param_4 = m_xz;
        _8629 = m_ground_sand_share(param_4, draw_call, SAMPLER_LINEAR_CLAMP, m_ground_wet_map) * (1.0 - m_m);
    }
    else
    {
        _8629 = 0.0;
    }
    float m_s = _8629;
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
    bool _8669 = m_m > 0.0;
    bool _8678;
    if (_8669)
    {
        _8678 = ((device float*)&global_shader_uniforms.data[material.m_ground_mud_params])[3u] > 0.5;
    }
    else
    {
        _8678 = _8669;
    }
    if (_8678)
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
    float _8839;
    if (m_p_tint.y <= 1.0)
    {
        _8839 = fast::max(1.0 - ((1.0 - m_p_tint.y) * m_f), 0.0);
    }
    else
    {
        _8839 = m_p_tint.y;
    }
    return float2(fast::max(1.0 - ((1.0 - m_p_tint.x) * m_f), 0.0), _8839);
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
float3 m_ground_tyre_smear(thread const float2& m_p_xz, thread const float4& m_p_d, thread const float4& m_p_h4, thread const float& m_p_ny, thread const float& m_p_fp, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    float m_a = m_p_d.w;
    float _10378;
    if ((m_a >= 0.0) && (m_a <= 1.0))
    {
        _10378 = 1.0 - m_a;
    }
    else
    {
        _10378 = 0.0;
    }
    float m_sm = (_10378 * smoothstep(0.5, 0.85000002384185791015625, m_p_ny)) * (1.0 - smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, m_p_fp));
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
float3 m_ground_ripple_far_slope(thread const float2& m_p_xz, thread const float& m_p_fp, thread const float& m_p_normal_y, thread const float& m_p_far_share, thread float3& m_p_sort, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map, texture2d<float> m_ground_ripple_far)
{
    m_p_sort = float3(1.0);
    uint param = 1u;
    bool _9447 = !(!sc_region_off(param, draw_call));
    bool _9456;
    if (!_9447)
    {
        _9456 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] <= 0.0;
    }
    else
    {
        _9456 = _9447;
    }
    if (_9456)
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
    float _9517;
    if (m_m2.w > 0.5)
    {
        float _9522;
        if (m_p_far_share < 0.0)
        {
            _9522 = m_m3.z;
        }
        else
        {
            _9522 = m_p_far_share;
        }
        _9517 = _9522;
    }
    else
    {
        _9517 = 0.0;
    }
    float m_far = _9517;
    float m_sand = m_far;
    float2 m_su = (((m_p_xz - m_m1.xy) / float2(m_m1.z)) * float(m_sn)) - float2(0.5);
    bool _9551 = all(m_su >= float2(-0.5));
    bool _9561;
    if (_9551)
    {
        _9561 = all(m_su <= float2(float(m_sn) - 0.5));
    }
    else
    {
        _9561 = _9551;
    }
    if (_9561)
    {
        int2 m_s0 = clamp(int2(floor(m_su)), int2(0), int2(m_sn - 1));
        int2 m_s1 = clamp(m_s0 + int2(1), int2(0), int2(m_sn - 1));
        float2 m_sf = fast::clamp(m_su - floor(m_su), float2(0.0), float2(1.0));
        float m_block = mix(mix(m_ground_ripple_map.read(uint2(int2(m_s0.x, m_n + m_s0.y)), 0).x, m_ground_ripple_map.read(uint2(int2(m_s1.x, m_n + m_s0.y)), 0).x, m_sf.x), mix(m_ground_ripple_map.read(uint2(int2(m_s0.x, m_n + m_s1.y)), 0).x, m_ground_ripple_map.read(uint2(int2(m_s1.x, m_n + m_s1.y)), 0).x, m_sf.x), m_sf.y);
        float2 m_be = fast::min(m_p_xz - m_m1.xy, (m_m1.xy + float2(m_m1.z)) - m_p_xz);
        float _9669;
        if (m_m2.w > 0.5)
        {
            _9669 = smoothstep(0.0, 4.0, fast::min(m_be.x, m_be.y));
        }
        else
        {
            _9669 = 1.0;
        }
        m_sand = mix(m_far, m_block, _9669);
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_ripple_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u]);
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u];
    float _9713;
    if (fast::min(m_e.x, m_e.y) > 0.0)
    {
        _9713 = smoothstep(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u], 0.1500000059604644775390625 * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u], fast::min(m_e.x, m_e.y));
    }
    else
    {
        _9713 = 0.0;
    }
    float m_live = _9713;
    float m_w = (m_sand * (1.0 - m_live)) * smoothstep(0.85000002384185791015625, 0.910000026226043701171875, m_p_normal_y);
    float _9749;
    if (dot(m_m3.xy, m_m3.xy) > 0.0)
    {
        _9749 = 6.283185482025146484375 / length(m_m3.xy);
    }
    else
    {
        _9749 = 0.10999999940395355224609375;
    }
    float m_lam = _9749;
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
    float3 _9796;
    if (m_resolved > 0.0)
    {
        float2 param_6 = m_p_xz;
        float2 param_7 = m_m3.xy;
        _9796 = m_ground_ripple_vary(param_6, param_7);
    }
    else
    {
        float2 param_8 = m_p_xz;
        _9796 = float3(0.0, 0.0, m_ground_ripple_amp(param_8));
    }
    float3 m_vr = _9796;
    float m_tone = 1.0 - (((0.1500000059604644775390625 * m_w) * m_vr.z) * (1.0 - m_resolved));
    float2 m_tuv = ((((m_p_xz + m_vr.xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u])) + float2(0.5)) / float2(m_m1.w)) * ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[3u];
    float3 _9846;
    if (m_resolved > 0.0)
    {
        _9846 = m_ground_ripple_far.sample(SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, m_tuv).xyz;
    }
    else
    {
        _9846 = float3(0.0);
    }
    float3 m_tf = _9846;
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
float4 m_ground_sand_meta6(constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    uint param = 1u;
    bool _10299 = !sc_region_off(param, draw_call);
    bool _10307;
    if (_10299)
    {
        _10307 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
    }
    else
    {
        _10307 = _10299;
    }
    bool _10313;
    if (_10307)
    {
        _10313 = m_ts.x >= 7;
    }
    else
    {
        _10313 = _10307;
    }
    float4 _10314;
    if (_10313)
    {
        _10314 = m_ground_ripple_map.read(uint2(int2(6, m_ts.y - 1)), 0);
    }
    else
    {
        _10314 = float4(0.0);
    }
    return _10314;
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
    float _9079;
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
                    _9079 = (0.4799999892711639404296875 * m_R) * m_u;
                }
                else
                {
                    _9079 = 0.0;
                }
                float m_dhdu = _9079 - ((((0.0719999969005584716796875 * m_R) * 8.0) * m_rim) * exp((-m_rim) * m_rim));
                m_g += ((m_d / float2(m_r)) * (m_dhdu / m_R));
            }
        }
    }
    return m_g * m_res;
}

static inline __attribute__((always_inline))
float m_grass_ground_weight(thread const float3& m_world_pos, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    float3 param = m_world_pos;
    float m_cover = m_grass_ground_cover(param, draw_call, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_ground_wear_map, m_grass_ground_map);
    if (m_cover <= 0.0)
    {
        return 0.0;
    }
    float m_gone = 0.0;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        m_gone = 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    bool _7036 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0;
    bool _7044;
    if (_7036)
    {
        _7044 = ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under_far])[3u] > 0.0;
    }
    else
    {
        _7044 = _7036;
    }
    if (_7044)
    {
        m_gone = fast::max(m_gone, 1.0 - fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy)) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0));
    }
    float3 param_1 = m_world_pos;
    float param_2 = m_cover;
    float param_3 = m_gone;
    return m_grass_ground_patchy(param_1, param_2, param_3) * mix(((device float*)&global_shader_uniforms.data[material.m_grass_ground_color])[3u], 1.0, m_gone);
}

static inline __attribute__((always_inline))
float m_grass_ground_specular(thread const float3& m_world_pos, thread float& m_specular, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_crop_ground_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_crop_ground_plots, sampler SAMPLER_NEAREST_REPEAT, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    float3 param = m_world_pos;
    m_specular = mix(m_specular, fast::min(m_specular, 0.20000000298023223876953125), m_grass_ground_tread(param, draw_call, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_grass_ground_map));
    float3 param_1 = m_world_pos;
    float4 param_2;
    float4 param_3;
    float param_4;
    float _7101 = m_crop_ground_field(param_1, param_2, param_3, param_4, draw_call, global_shader_uniforms, material, m_crop_ground_map, SAMPLER_LINEAR_REPEAT, m_crop_ground_plots, SAMPLER_NEAREST_REPEAT);
    float4 m_look = param_2;
    float4 m_drill = param_3;
    float m_wheel = param_4;
    if (_7101 > 0.0)
    {
        m_specular = mix(m_specular, fast::min(m_specular, 0.100000001490116119384765625), m_look.w * (1.0 - (m_wheel * 0.60000002384185791015625)));
    }
    float3 param_5 = m_world_pos;
    return mix(m_specular, fast::min(m_specular, 0.100000001490116119384765625), m_grass_ground_weight(param_5, draw_call, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_ground_wear_map, m_grass_ground_map));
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
float m_ground_deform_water(thread const float3& m_p_world, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _8195;
    if (!true)
    {
        uint param = 1u;
        bool _8185 = !(!sc_region_off(param, draw_call));
        bool _8194;
        if (!_8185)
        {
            _8194 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _8194 = _8185;
        }
        _8195 = _8194;
    }
    else
    {
        _8195 = true;
    }
    if (_8195)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world.xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _8216 = any(m_uv < float2(0.0));
    bool _8223;
    if (!_8216)
    {
        _8223 = any(m_uv > float2(1.0));
    }
    else
    {
        _8223 = _8216;
    }
    if (_8223)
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
float m_ground_deform_water_mud(thread const float3& m_p_world, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    bool _8334;
    if (!true)
    {
        uint param = 1u;
        bool _8324 = !(!sc_region_off(param, draw_call));
        bool _8333;
        if (!_8324)
        {
            _8333 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
        }
        else
        {
            _8333 = _8324;
        }
        _8334 = _8333;
    }
    else
    {
        _8334 = true;
    }
    if (_8334)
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
    bool _8894 = m_p_s <= 0.0;
    bool _8901;
    if (!_8894)
    {
        _8901 = m_p_rim.y <= 0.0;
    }
    else
    {
        _8901 = _8894;
    }
    if (_8901)
    {
        return m_p_s;
    }
    float m_s1 = fast::clamp(m_p_s - ((((((m_p_rim.x > 0.0) ? 0.60000002384185791015625 : 0.3499999940395355224609375) * m_p_rim.x) * 4.0) * m_p_s) * (1.0 - m_p_s)), 0.0, 1.0);
    return mix(m_p_s, (1.0 - exp((-3.0) * m_s1)) / 0.950212955474853515625, m_p_rim.y);
}

static inline __attribute__((always_inline))
float4 m_ground_sand_meta7(constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_ripple_map)
{
    int2 m_ts = int2(m_ground_ripple_map.get_width(), m_ground_ripple_map.get_height());
    uint param = 1u;
    bool _10338 = !sc_region_off(param, draw_call);
    bool _10346;
    if (_10338)
    {
        _10346 = ((device float*)&global_shader_uniforms.data[material.m_ground_ripple_rect])[2u] > 0.0;
    }
    else
    {
        _10346 = _10338;
    }
    bool _10352;
    if (_10346)
    {
        _10352 = m_ts.x >= 8;
    }
    else
    {
        _10352 = _10346;
    }
    float4 _10353;
    if (_10352)
    {
        _10353 = m_ground_ripple_map.read(uint2(int2(7, m_ts.y - 1)), 0);
    }
    else
    {
        _10353 = float4(0.0);
    }
    return _10353;
}

static inline __attribute__((always_inline))
float2 m_ground_adhesion_warts(thread const float2& m_p_xz, thread const float& m_p_grow, thread const float2& m_p_wind, thread const float& m_p_fp, thread float& m_p_cap)
{
    m_p_cap = 0.0;
    bool _7224 = m_p_grow <= 0.0;
    bool _7232;
    if (!_7224)
    {
        _7232 = dot(m_p_wind, m_p_wind) < 0.5;
    }
    else
    {
        _7232 = _7224;
    }
    if (_7232)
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
    float2 _7292;
    float2 _7300;
    float3 m_h3;
    for (int m_i = 0; m_i < 3; m_i++)
    {
        if (m_i == 1)
        {
            _7292 = float2(m_e, 0.0);
        }
        else
        {
            if (m_i == 2)
            {
                _7300 = float2(0.0, m_e);
            }
            else
            {
                _7300 = float2(0.0);
            }
            _7292 = _7300;
        }
        float2 m_q = m_p_xz + _7292;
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
float m_ground_contact_shape(thread const float2& m_p_xz, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_ground_deform_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_deform_near_map)
{
    uint param = 1u;
    bool _7515 = !(!sc_region_off(param, draw_call));
    bool _7524;
    if (!_7515)
    {
        _7524 = ((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0;
    }
    else
    {
        _7524 = _7515;
    }
    if (_7524)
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
float m_weather_contact_wetness_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_contact_map)
{
    uint param = 2u;
    bool _25500 = !(!sc_region_off(param, draw_call));
    bool _25510;
    if (!_25500)
    {
        _25510 = ((device float*)&global_shader_uniforms.data[material.m_weather_contact_rect])[2u] <= 0.0;
    }
    else
    {
        _25510 = _25500;
    }
    bool _25522;
    if (!_25510)
    {
        _25522 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_contact_lies])[0u]) != 0u);
    }
    else
    {
        _25522 = _25510;
    }
    if (_25522)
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
float m_weather_wetness_at(thread const float3& m_p_world_pos, thread const float& m_p_contact_shape, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_state_map)
{
    uint param = 2u;
    bool _25759 = !(!sc_region_off(param, draw_call));
    bool _25768;
    if (!_25759)
    {
        _25768 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _25768 = _25759;
    }
    if (_25768)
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
float m_weather_salt_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_spray_map)
{
    uint param = 6u;
    bool _25342 = !(!sc_region_off(param, draw_call));
    bool _25352;
    if (!_25342)
    {
        _25352 = ((device float*)&global_shader_uniforms.data[material.m_weather_spray_rect])[2u] <= 0.0;
    }
    else
    {
        _25352 = _25342;
    }
    bool _25364;
    if (!_25352)
    {
        _25364 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_spray_lies])[0u]) != 0u);
    }
    else
    {
        _25364 = _25352;
    }
    if (_25364)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_weather_spray_rect].xy) / global_shader_uniforms.data[material.m_weather_spray_rect].zw;
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float m_edge = smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_e.x, m_e.y));
    float _25398;
    if (m_edge > 0.0)
    {
        _25398 = m_weather_spray_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y * m_edge;
    }
    else
    {
        _25398 = 0.0;
    }
    return _25398;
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
float m_weather_frost_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_frost_map)
{
    uint param = 2u;
    bool _25029 = !(!sc_region_off(param, draw_call));
    bool _25039;
    if (!_25029)
    {
        _25039 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _25039 = _25029;
    }
    bool _25051;
    if (!_25039)
    {
        _25051 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u);
    }
    else
    {
        _25051 = _25039;
    }
    if (_25051)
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
float2 m_weather_rime_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_frost_map)
{
    uint param = 2u;
    bool _25278 = !(!sc_region_off(param, draw_call));
    bool _25287;
    if (!_25278)
    {
        _25287 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    }
    else
    {
        _25287 = _25278;
    }
    bool _25298;
    if (!_25287)
    {
        _25298 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u);
    }
    else
    {
        _25298 = _25287;
    }
    if (_25298)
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
    bool _10055 = !(!sc_region_off(param, draw_call));
    bool _10062;
    if (!_10055)
    {
        _10062 = m_ts.x < 7;
    }
    else
    {
        _10062 = _10055;
    }
    bool _10069;
    if (!_10062)
    {
        _10069 = m_ts.y < 2;
    }
    else
    {
        _10069 = _10062;
    }
    if (_10069)
    {
        return 0.0;
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _10087 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _10104;
    if (!_10087)
    {
        _10104 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _10104 = _10087;
    }
    if (_10104)
    {
        return 0.0;
    }
    int2 param_1 = m_ts;
    int m_b = m_ground_wet_blocks(param_1, SAMPLER_LINEAR_CLAMP, m_ground_wet_map);
    bool _10115 = m_ts.x > 7;
    bool _10131;
    if (_10115)
    {
        _10131 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _10131 = _10115;
    }
    int m_sand = int(_10131);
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
bool m_tm_snow_here(thread const float3& m_p, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    bool _22092 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _22102;
    if (_22092)
    {
        _22102 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _22102 = _22092;
    }
    if (_22102)
    {
        return false;
    }
    uint param = 0u;
    bool _22108 = !sc_region_off(param, draw_call);
    bool _22116;
    if (_22108)
    {
        _22116 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _22116 = _22108;
    }
    if (_22116)
    {
        float2 m_wuv = (m_p.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _22136 = all(m_wuv >= float2(0.0));
        bool _22142;
        if (_22136)
        {
            _22142 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _22142 = _22136;
        }
        bool _22150;
        if (_22142)
        {
            float2 param_1 = m_wuv;
            _22150 = m_snow_map_bspline(m_snow_world_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).x > 0.0;
        }
        else
        {
            _22150 = _22142;
        }
        if (_22150)
        {
            return true;
        }
    }
    uint param_2 = 0u;
    bool _22156 = !sc_region_off(param_2, draw_call);
    bool _22164;
    if (_22156)
    {
        _22164 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _22164 = _22156;
    }
    if (_22164)
    {
        float2 m_nuv = (m_p.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        bool _22184 = all(m_nuv >= float2(0.0));
        bool _22190;
        if (_22184)
        {
            _22190 = all(m_nuv <= float2(1.0));
        }
        else
        {
            _22190 = _22184;
        }
        if (_22190)
        {
            float4 m_held = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_nuv, level(0.0));
            bool _22201 = m_held.y > 0.0;
            bool _22207;
            if (_22201)
            {
                _22207 = m_held.z > 0.0;
            }
            else
            {
                _22207 = _22201;
            }
            bool _22216;
            if (!_22207)
            {
                float2 param_3 = m_nuv;
                _22216 = m_snow_map_bspline(m_snow_map, param_3, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).x > 0.0;
            }
            else
            {
                _22216 = _22207;
            }
            return _22216;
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
float4 m_snow_cover_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    float4 m_s = float4(0.0);
    bool m_have = false;
    float m_under = 0.0;
    float m_crown = 0.0;
    float m_crown_load = 0.0;
    float m_cell = 1.0;
    bool _11148 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _11158;
    if (_11148)
    {
        _11158 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _11158 = _11148;
    }
    if (_11158)
    {
        return float4(0.0, 0.85000002384185791015625, 0.0, 0.0);
    }
    uint param = 0u;
    bool _11165 = !sc_region_off(param, draw_call);
    bool _11174;
    if (_11165)
    {
        _11174 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _11174 = _11165;
    }
    if (_11174)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _11194 = all(m_wuv >= float2(0.0));
        bool _11200;
        if (_11194)
        {
            _11200 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _11200 = _11194;
        }
        if (_11200)
        {
            float2 param_1 = m_wuv;
            m_s = m_snow_map_bspline(m_snow_world_map, param_1, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
            m_have = true;
        }
    }
    uint param_2 = 0u;
    bool _11221 = !sc_region_off(param_2, draw_call);
    bool _11230;
    if (_11221)
    {
        _11230 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _11230 = _11221;
    }
    if (_11230)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_3 = 0u;
        bool _11257 = !sc_region_off(param_3, draw_call);
        bool _11265;
        if (_11257)
        {
            _11265 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _11265 = _11257;
        }
        float _11266;
        if (_11265)
        {
            _11266 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _11266 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _11266;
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
    bool _11374 = m_s.x <= 0.0;
    bool _11381;
    if (_11374)
    {
        _11381 = (m_crown * m_crown_load) <= 0.0;
    }
    else
    {
        _11381 = _11374;
    }
    if (_11381)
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
    float _18513;
    if (m_n.x >= 0.0)
    {
        _18513 = -m_t;
    }
    else
    {
        _18513 = m_t;
    }
    m_n.x += _18513;
    float _18528;
    if (m_n.z >= 0.0)
    {
        _18528 = -m_t;
    }
    else
    {
        _18528 = m_t;
    }
    m_n.z += _18528;
    return fast::normalize(m_n);
}

static inline __attribute__((always_inline))
float2 m_snow_pack_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    bool _12504 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _12514;
    if (_12504)
    {
        _12514 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _12514 = _12504;
    }
    if (_12514)
    {
        return float2(0.0);
    }
    float4 m_s = float4(0.0);
    uint param = 0u;
    bool _12521 = !sc_region_off(param, draw_call);
    bool _12529;
    if (_12521)
    {
        _12529 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _12529 = _12521;
    }
    if (_12529)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _12549 = all(m_wuv >= float2(0.0));
        bool _12555;
        if (_12549)
        {
            _12555 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _12555 = _12549;
        }
        if (_12555)
        {
            float2 m_wh = float2(0.5) / float2(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()));
            m_s = m_snow_world_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_wuv, m_wh, float2(1.0) - m_wh), level(0.0));
        }
    }
    uint param_1 = 0u;
    bool _12579 = !sc_region_off(param_1, draw_call);
    bool _12587;
    if (_12579)
    {
        _12587 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _12587 = _12579;
    }
    if (_12587)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_2 = 0u;
        bool _12614 = !sc_region_off(param_2, draw_call);
        bool _12622;
        if (_12614)
        {
            _12622 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _12622 = _12614;
        }
        float _12623;
        if (_12622)
        {
            _12623 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _12623 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _12623;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            m_s = mix(m_s, m_snow_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)), float4(m_nw));
        }
    }
    return float2(fast::max(m_s.x, 0.0), fast::max(m_s.w, 0.0) * 1000.0);
}

static inline __attribute__((always_inline))
float m_snow_exposure_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _11811 = !(!sc_region_off(param, draw_call));
    bool _11820;
    if (!_11811)
    {
        _11820 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _11820 = _11811;
    }
    if (_11820)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _11841 = any(m_nuv < float2(0.0));
    bool _11848;
    if (!_11841)
    {
        _11848 = any(m_nuv > float2(1.0));
    }
    else
    {
        _11848 = _11841;
    }
    if (_11848)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float _11875;
    if (m_c.w > 0.5)
    {
        _11875 = fast::clamp(-m_c.y, 0.0, 1.0);
    }
    else
    {
        _11875 = 0.0;
    }
    return _11875;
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
float m_snow_map_cell_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    float m_cell = 1000000.0;
    uint param = 0u;
    bool _11470 = !sc_region_off(param, draw_call);
    bool _11478;
    if (_11470)
    {
        _11478 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
    }
    else
    {
        _11478 = _11470;
    }
    if (_11478)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _11498 = all(m_wuv >= float2(0.0));
        bool _11504;
        if (_11498)
        {
            _11504 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _11504 = _11498;
        }
        if (_11504)
        {
            m_cell = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] / float(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()).x);
        }
    }
    uint param_1 = 0u;
    bool _11521 = !sc_region_off(param_1, draw_call);
    bool _11529;
    if (_11521)
    {
        _11529 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0;
    }
    else
    {
        _11529 = _11521;
    }
    if (_11529)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        uint param_2 = 0u;
        bool _11556 = !sc_region_off(param_2, draw_call);
        bool _11564;
        if (_11556)
        {
            _11564 = ((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0;
        }
        else
        {
            _11564 = _11556;
        }
        float _11565;
        if (_11564)
        {
            _11565 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _11565 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _11565;
        if (m_nw > 0.0)
        {
            m_cell = mix(fast::min(m_cell, 10000.0), ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] / float(int2(m_snow_map.get_width(), m_snow_map.get_height()).x), m_nw);
        }
    }
    return m_cell;
}

static inline __attribute__((always_inline))
float m_snow_cover_weight(thread const float& m_p_cover, thread const float& m_p_max_slope, thread const float3& m_p_geo_normal, thread const float3& m_p_normal, thread const float3& m_p_pos, thread const float3& m_p_face_normal, thread const float& m_p_footprint, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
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
float m_snow_recess_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _12681 = !(!sc_region_off(param, draw_call));
    bool _12690;
    if (!_12681)
    {
        _12690 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _12690 = _12681;
    }
    if (_12690)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _12711 = any(m_nuv < float2(0.0));
    bool _12718;
    if (!_12711)
    {
        _12718 = any(m_nuv > float2(1.0));
    }
    else
    {
        _12718 = _12711;
    }
    if (_12718)
    {
        return 0.0;
    }
    float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
    float4 m_c = m_snow_catch_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0));
    float _12745;
    if (m_c.w > 0.5)
    {
        _12745 = fast::clamp(-m_c.z, 0.0, 1.0);
    }
    else
    {
        _12745 = 0.0;
    }
    return _12745;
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
float m_grass_ground_ao(thread const float3& m_world_pos, constant DrawCall& draw_call, sampler SAMPLER_LINEAR_CLAMP, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_ground_wear_map, texture2d<float> m_grass_ground_map)
{
    bool _6895 = ((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[0u] <= 0.0;
    bool _6903;
    if (_6895)
    {
        _6903 = ((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[1u] <= 0.0;
    }
    else
    {
        _6903 = _6895;
    }
    if (_6903)
    {
        return 1.0;
    }
    float m_d = length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_fade].xy);
    float _6923;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u] > 0.0)
    {
        _6923 = fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[2u] - m_d) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_fade])[3u], 0.0, 1.0);
    }
    else
    {
        _6923 = 0.0;
    }
    float m_in_main = _6923;
    float m_du = length(m_world_pos.xz - global_shader_uniforms.data[material.m_grass_ground_under].xy);
    float _6956;
    if (((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u] > 0.0)
    {
        _6956 = fast::clamp((((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[2u] - m_du) / ((device float*)&global_shader_uniforms.data[material.m_grass_ground_under])[3u], 0.0, 1.0);
    }
    else
    {
        _6956 = 0.0;
    }
    float m_in_under = _6956;
    float3 param = m_world_pos;
    return exp((-((((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[0u] * m_in_main) + (((device float*)&global_shader_uniforms.data[material.m_grass_canopy])[1u] * m_in_under))) * m_grass_ground_cover(param, draw_call, SAMPLER_LINEAR_CLAMP, global_shader_uniforms, material, SAMPLER_LINEAR_REPEAT, m_ground_wear_map, m_grass_ground_map));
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
    bool _21843 = m_noh <= 0.0;
    bool _21851;
    if (!_21843)
    {
        _21851 = dot(m_p_n, m_p_l) <= 0.0;
    }
    else
    {
        _21851 = _21843;
    }
    if (_21851)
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
float m_snow_hoar_at(thread const float3& m_p_world_pos, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
{
    uint param = 0u;
    bool _12089 = !(!sc_region_off(param, draw_call));
    bool _12098;
    if (!_12089)
    {
        _12098 = ((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] <= 0.0;
    }
    else
    {
        _12098 = _12089;
    }
    if (_12098)
    {
        return 0.0;
    }
    float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
    bool _12119 = any(m_nuv < float2(0.0));
    bool _12126;
    if (!_12119)
    {
        _12126 = any(m_nuv > float2(1.0));
    }
    else
    {
        _12126 = _12119;
    }
    if (_12126)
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
    float _12170;
    if (m_c.w >= 100.0)
    {
        _12170 = smoothstep(-0.800000011920928955078125, -0.4000000059604644775390625, m_dy);
    }
    else
    {
        _12170 = 1.0;
    }
    float m_below = _12170;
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
void m_snow_glint_apply(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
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
void m_snow_glint_apply_specular(thread const float3& m_p_world_pos, thread const float3& m_p_geo_normal, thread const float& m_p_footprint, thread const float& m_p_snow, thread const float& m_p_wet, thread const float4x4& m_p_view, thread const float3& m_p_tangent, thread const float3& m_p_binormal, thread float3& m_r_normal, thread float3& m_r_normal_map, thread float& m_r_normal_map_depth, thread float& m_r_clearcoat, thread float& m_r_clearcoat_roughness, thread float& m_r_roughness, thread float3& m_r_specular_normal, constant DrawCall& draw_call, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_map, texture2d<float> m_snow_catch_map)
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
bool sc_page_feedback(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 16u) != 0u;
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
    float2 _1853;
    if (n.z >= 0.0)
    {
        _1853 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _1853 = oct_wrap(param);
    }
    n.x = _1853.x;
    n.y = _1853.y;
    float3 _1868 = n;
    float2 _1873 = (_1868.xy * 0.5) + float2(0.5);
    n.x = _1873.x;
    n.y = _1873.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _1885 = vec3_to_oct(param);
    float2 uv = _1885;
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
half4 fog_process(thread const float3& vertex0, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, texture2d<float> radiance_octmap, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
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
            float _31909;
            if (dist > 0.0)
            {
                _31909 = s / dist;
            }
            else
            {
                _31909 = 0.0;
            }
            float y_s = mix(cam_y, y, _31909);
            float k = scene_data_block.data.fog_height_falloff;
            float u = k * abs(y - y_s);
            float _31931;
            if (u < 0.001000000047497451305389404296875)
            {
                _31931 = 1.0 - (0.5 * u);
            }
            else
            {
                _31931 = (1.0 - exp(-u)) / u;
            }
            float g = _31931;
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
    int3 _31559 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_31559.xy), uint(_31559.z), 0).xy;
    int3 _31580 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_31580.xy), uint(_31580.z), 0).x;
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
float4 volumetric_fog_process(thread const float2& screen_uv, thread const float& z, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, thread float4& gl_FragCoord, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise)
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
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _2601 = any(uv < float2(0.0));
    bool _2608;
    if (!_2601)
    {
        _2608 = any(uv > float2(1.0));
    }
    else
    {
        _2608 = _2601;
    }
    if (_2608)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    if (cloud_sky_data.info.x < 0.5)
    {
        return 1.0;
    }
    float3 param = p_world;
    float param_1 = p_cam.y;
    float3 param_2 = p_cam;
    float param_3 = p_cam.y;
    return fast::min(cloud_sky_visibility(param, param_1, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP) / fast::max(cloud_sky_visibility(param_2, param_3, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP), 0.0199999995529651641845703125), 1.0);
}

static inline __attribute__((always_inline))
bool sc_scene_use_reflection_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_scene_use_ambient_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(16)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _2286 = cloud_sky_data.info.x < 0.5;
    bool _2294;
    if (!_2286)
    {
        _2294 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _2294 = _2286;
    }
    if (_2294)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _2312 = any(uv < float2(0.0));
    bool _2319;
    if (!_2312)
    {
        _2319 = any(uv > float2(1.0));
    }
    else
    {
        _2319 = _2312;
    }
    if (_2319)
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
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _2467 = all(uv >= float2(0.0));
    bool _2473;
    if (_2467)
    {
        _2473 = all(uv <= float2(1.0));
    }
    else
    {
        _2473 = _2467;
    }
    bool inside = _2473;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _2486;
        if (inside)
        {
            _2486 = proj.xyz * proj.w;
        }
        else
        {
            _2486 = float3(1.0);
        }
        return _2486;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _2506;
    if (inside)
    {
        _2506 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _2506 = 1.0;
    }
    float far_w = _2506;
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
    return mix(near, float3(cloud_far_sun(param, param_1, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP) * proj.w), float3(far_w));
}

static inline __attribute__((always_inline))
float3 ground_radiance(thread const float3& p_reflect, thread const float& p_sun, thread const float3& p_vertex, thread const uint& p_directional_count, thread const bool& p_sky_map, thread const float& p_sky_scale, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, texture2d<float> radiance_octmap, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float3 up = float3(scene_data_block.data.view_matrix[0].y, scene_data_block.data.view_matrix[1].y, scene_data_block.data.view_matrix[2].y);
    float3 lit = float3(0.0);
    if ((scene_data_block.data.flags & 1u) != 0u)
    {
        lit = scene_data_block.data.ambient_light_color_energy.xyz;
        if (p_sky_map)
        {
            float3 dir = scene_data_block.data.radiance_inverse_xform * up;
            float3 param = dir;
            float2 param_1 = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
            float2 uv = vec3_to_oct_with_border(param, param_1);
            float3 sky = radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, uv, level(7.0)).xyz;
            lit = mix(lit, sky * p_sky_scale, float3(scene_data_block.data.ambient_color_sky_mix));
        }
    }
    float3 sun = float3(0.0);
    float _2753;
    for (uint i = 0u; i < p_directional_count; i++)
    {
        float c = dot(up, float3(directional_lights.data[i].direction));
        if (c > 0.0)
        {
            uint param_2 = i;
            float3 param_3 = p_vertex;
            if (i == 0u)
            {
                _2753 = c * p_sun;
            }
            else
            {
                _2753 = c;
            }
            sun += (((float3(directional_lights.data[i].color) * directional_lights.data[i].energy) * directional_cloud_projector(param_2, param_3, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, directional_lights, decal_atlas_srgb, light_projector_sampler)) * _2753);
        }
    }
    lit += (sun / float3(3.1415927410125732421875));
    return p_reflect * lit;
}

static inline __attribute__((always_inline))
bool sc_use_sdfgi(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float2 octahedron_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 octahedron_encode(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _30867;
    if (n.z >= 0.0)
    {
        _30867 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _30867 = octahedron_wrap(param);
    }
    n.x = _30867.x;
    n.y = _30867.y;
    float3 _30882 = n;
    float2 _30886 = (_30882.xy * 0.5) + float2(0.5);
    n.x = _30886.x;
    n.y = _30886.y;
    return n.xy;
}

static inline __attribute__((always_inline))
void sdfgi_process(thread const uint& cascade, thread float3& cascade_pos, thread const float3& cam_pos, thread const float3& cam_normal, thread const float3& cam_specular_normal, thread const bool& use_specular, thread const float& roughness, thread float3& diffuse_light, thread float3& specular_light, thread float& blend, sampler SAMPLER_LINEAR_CLAMP, constant SDFGI& sdfgi, texture3d<float> sdfgi_occlusion_cascades, texture2d_array<float> sdfgi_lightprobe_texture)
{
    cascade_pos += (cam_normal * sdfgi.normal_bias);
    float3 base_pos = floor(cascade_pos);
    int3 probe_base_pos = int3(base_pos);
    float4 diffuse_accum = float4(0.0);
    int3 tex_pos = int3(probe_base_pos.xy, int(cascade));
    tex_pos.x += (probe_base_pos.z * sdfgi.probe_axis_size);
    int3 _30931 = tex_pos;
    int2 _30935 = (_30931.xy * int2(8)) + int2(1);
    tex_pos.x = _30935.x;
    tex_pos.y = _30935.y;
    float3 param = cam_normal;
    float2 _30945 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_30945 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 specular_accum;
    float3 specular_posf;
    if (use_specular)
    {
        specular_accum = float3(0.0);
        float3 param_1 = cam_specular_normal;
        float2 _30963 = octahedron_encode(param_1);
        specular_posf = (float3(tex_pos) + float3(_30963 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    }
    float4 light_accum = float4(0.0);
    float weight_accum = 0.0;
    for (uint j = 0u; j < 8u; j++)
    {
        int3 offset = (int3(int(j)) >> int3(0, 1, 2)) & int3(1);
        int3 probe_posi = probe_base_pos;
        probe_posi += offset;
        float3 probe_pos = float3(probe_posi);
        float3 probe_to_pos = cascade_pos - probe_pos;
        float3 probe_dir = fast::normalize(-probe_to_pos);
        float3 trilinear = float3(1.0) - abs(probe_to_pos);
        float weight = ((trilinear.x * trilinear.y) * trilinear.z) * fast::max(0.004999999888241291046142578125, dot(cam_normal, probe_dir));
        if (sdfgi.use_occlusion != 0u)
        {
            int3 occ_indexv = abs((int3(sdfgi.cascades[cascade].probe_world_offset) + probe_posi) & int3(1)) * int3(1, 2, 4);
            float4 occ_mask = float4(int4(occ_indexv.x | occ_indexv.y) == int4(0, 1, 2, 3));
            float3 occ_pos = fast::clamp(cascade_pos, probe_pos - float3(sdfgi.occlusion_clamp), probe_pos + float3(sdfgi.occlusion_clamp)) * sdfgi.probe_to_uvw;
            occ_pos.z += float(cascade);
            if (occ_indexv.z != 0)
            {
                occ_pos.x += 1.0;
            }
            occ_pos *= float3(sdfgi.occlusion_renormalize);
            float occlusion = dot(sdfgi_occlusion_cascades.sample(SAMPLER_LINEAR_CLAMP, occ_pos, level(0.0)), occ_mask);
            weight *= fast::max(occlusion, 0.00999999977648258209228515625);
        }
        float3 pos_uvw = diffuse_posf;
        float3 _31105 = pos_uvw;
        float2 _31107 = _31105.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _31107.x;
        pos_uvw.y = _31107.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        if (use_specular)
        {
            float3 specular = float3(0.0);
            float3 pos_uvw_1 = specular_posf;
            float3 _31157 = pos_uvw_1;
            float2 _31159 = _31157.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
            pos_uvw_1.x = _31159.x;
            pos_uvw_1.y = _31159.y;
            pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
            if (roughness < 0.9900000095367431640625)
            {
                float3 _31186 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
                specular = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, _31186.xy, uint(rint(_31186.z)), level(0.0)).xyz;
            }
            if (roughness > 0.5)
            {
                specular = mix(specular, sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw_1.xy, uint(rint(pos_uvw_1.z)), level(0.0)).xyz, float3((roughness - 0.5) * 2.0));
            }
            specular_accum += ((specular * weight) * sdfgi.cascades[cascade].exposure_normalization);
        }
    }
    if (diffuse_accum.w > 0.0)
    {
        float _31222 = diffuse_accum.w;
        float4 _31223 = diffuse_accum;
        float3 _31226 = _31223.xyz / float3(_31222);
        diffuse_accum.x = _31226.x;
        diffuse_accum.y = _31226.y;
        diffuse_accum.z = _31226.z;
    }
    diffuse_light = diffuse_accum.xyz;
    if (use_specular)
    {
        if (diffuse_accum.w > 0.0)
        {
            specular_accum /= float3(diffuse_accum.w);
        }
        specular_light = specular_accum;
    }
    float blend_from = (float(sdfgi.probe_axis_size - 1) / 2.0) - 2.5;
    float blend_to = blend_from + 2.0;
    float3 inner_pos = cam_pos * sdfgi.cascades[cascade].to_probe;
    float len = length(inner_pos);
    inner_pos = abs(fast::normalize(inner_pos));
    len *= fast::max(inner_pos.x, fast::max(inner_pos.y, inner_pos.z));
    if (len >= blend_from)
    {
        blend = smoothstep(blend_from, blend_to, len);
    }
    else
    {
        blend = 0.0;
    }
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
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const half3& ref_vec, thread const half3& normal, thread const half& roughness, thread const half3& ambient_light, thread const half3& cc_ref_vec, thread const half& cc_roughness, thread half4& cc_reflection_accum, thread half4& ambient_accum, thread half4& reflection_accum, constant SceneDataBlock& scene_data_block, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas)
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
    bool _30136 = reflections.data[ref_index].intensity > 0.0;
    bool _30142;
    if (_30136)
    {
        _30142 = reflection_accum.w < half(1.0);
    }
    else
    {
        _30142 = _30136;
    }
    if (_30142)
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
        float3 _30235 = float3(reflection_uv, reflections.data[ref_index].index);
        half3 _30251 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _30235.xy, uint(rint(_30235.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(8188.0)));
        half4 reflection;
        reflection.x = _30251.x;
        reflection.y = _30251.y;
        reflection.z = _30251.z;
        reflection.w = reflection_blend;
        half _30261 = reflection.w;
        half4 _30262 = reflection;
        half3 _30264 = _30262.xyz * _30261;
        reflection.x = _30264.x;
        reflection.y = _30264.y;
        reflection.z = _30264.z;
        reflection_accum += reflection;
    }
    bool _30277 = reflections.data[ref_index].intensity > 0.0;
    bool _30283;
    if (_30277)
    {
        _30283 = cc_reflection_accum.w < half(1.0);
    }
    else
    {
        _30283 = _30277;
    }
    if (_30283)
    {
        float3 local_cc_ref_vec = (reflections.data[ref_index].local_matrix * float4(float3(cc_ref_vec), 0.0)).xyz;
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
        half cc_reflection_blend = max(half(0.0), blend - cc_reflection_accum.w);
        float cc_roughness_lod = float(sqrt(cc_roughness)) * 7.0;
        float3 param_2 = local_cc_ref_vec;
        float2 param_3 = border_size;
        float2 cc_reflection_uv = vec3_to_oct_with_border(param_2, param_3);
        float3 _30373 = float3(cc_reflection_uv, reflections.data[ref_index].index);
        half3 _30387 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _30373.xy, uint(rint(_30373.z)), level(cc_roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(8188.0)));
        half4 cc_reflection;
        cc_reflection.x = _30387.x;
        cc_reflection.y = _30387.y;
        cc_reflection.z = _30387.z;
        cc_reflection.w = cc_reflection_blend;
        half _30397 = cc_reflection.w;
        half4 _30398 = cc_reflection;
        half3 _30400 = _30398.xyz * _30397;
        cc_reflection.x = _30400.x;
        cc_reflection.y = _30400.y;
        cc_reflection.z = _30400.z;
        cc_reflection_accum += cc_reflection;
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
            float3 param_4 = local_amb_vec;
            float2 param_5 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_4, param_5);
            float3 _30459 = float3(ambient_uv, reflections.data[ref_index].index);
            half3 _30469 = half3(fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _30459.xy, uint(rint(_30459.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(8188.0)));
            half4 ambient_out;
            ambient_out.x = _30469.x;
            ambient_out.y = _30469.y;
            ambient_out.z = _30469.z;
            ambient_out.w = ambient_blend;
            half _30479 = ambient_out.w;
            half4 _30480 = ambient_out;
            half3 _30482 = _30480.xyz * _30479;
            ambient_out.x = _30482.x;
            ambient_out.y = _30482.y;
            ambient_out.z = _30482.z;
            ambient_accum += ambient_out;
            break;
        }
        case 2u:
        {
            half ambient_blend_1 = max(half(0.0), blend - ambient_accum.w);
            half3 _30503 = half3(float3(reflections.data[ref_index].ambient));
            half4 ambient_out_1;
            ambient_out_1.x = _30503.x;
            ambient_out_1.y = _30503.y;
            ambient_out_1.z = _30503.z;
            ambient_out_1.w = ambient_blend_1;
            half _30513 = ambient_out_1.w;
            half4 _30514 = ambient_out_1;
            half3 _30516 = _30514.xyz * _30513;
            ambient_out_1.x = _30516.x;
            ambient_out_1.y = _30516.y;
            ambient_out_1.z = _30516.z;
            ambient_accum += ambient_out_1;
            break;
        }
    }
}

static inline __attribute__((always_inline))
float ground_reflection_share(thread const float& p_ref_y, thread const float& p_roughness, thread const float& p_fill)
{
    return mix(1.0 - smoothstep(-0.100000001490116119384765625, 0.100000001490116119384765625, p_ref_y), p_fill, p_roughness * p_roughness);
}

static inline __attribute__((always_inline))
half3 F0(thread const half& metallic, thread const half& specular, thread const half3& albedo)
{
    half dielectric = (half(0.159912109375) * specular) * specular;
    return mix(half3(dielectric), albedo, half3(metallic));
}

static inline __attribute__((always_inline))
half3 f0_Clear_Coat_To_Surface(thread const half3& f0)
{
    return clamp((f0 * ((f0 * (half3(half(0.94140625)) - (f0 * half(0.262939453125)))) + half3(half(0.346435546875)))) - half3(half(0.028594970703125)), half3(half(0.0)), half3(half(1.0)));
}

static inline __attribute__((always_inline))
half SchlickFresnel(thread const half& u)
{
    half m = half(1.0) - u;
    half m2 = m * m;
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
half sample_directional_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_directional_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _27431 = float4(pos, depth, 1.0);
        float4 _27434 = _27431;
        _27434.z = _27431.w;
        return half(shadow.sample_compare(shadow_sampler, _27434.xy / _27434.z, _27431.z / _27434.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(draw_call); i++)
    {
        float4 _27499 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _27502 = _27499;
        _27502.z = _27499.w;
        avg += shadow.sample_compare(shadow_sampler, _27502.xy / _27502.z, _27499.z / _27502.z);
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
float directional_volume_shadow(thread const uint& p_index, thread const float3& p_vertex, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture3d<float> volume_shadow_texture)
{
    float4 u = directional_lights.data[p_index].volume_shadow_u;
    if (all(u == float4(0.0)))
    {
        return 1.0;
    }
    float4 v4 = float4(p_vertex, 1.0);
    float3 uvw = float3(dot(v4, u), dot(v4, directional_lights.data[p_index].volume_shadow_v), dot(v4, directional_lights.data[p_index].volume_shadow_w));
    bool _30565 = any(uvw.xy < float2(0.0));
    bool _30573;
    if (!_30565)
    {
        _30573 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _30573 = _30565;
    }
    bool _30580;
    if (!_30573)
    {
        _30580 = uvw.z < 0.0;
    }
    else
    {
        _30580 = _30573;
    }
    if (_30580)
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
    bool _30686 = any(uvw.xy < float2(0.0));
    bool _30694;
    if (!_30686)
    {
        _30694 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _30694 = _30686;
    }
    bool _30701;
    if (!_30694)
    {
        _30701 = uvw.z <= 0.0;
    }
    else
    {
        _30701 = _30694;
    }
    if (_30701)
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
half D_GGX(thread const half& NoH, thread const half& roughness, thread const half3& n, thread const half3& h)
{
    half a = NoH * roughness;
    half3 NxH = cross(n, h);
    half k = roughness / (dot(NxH, NxH) + (a * a));
    half d = (k * k) * half(0.318115234375);
    return min(d, half(65504.0));
}

static inline __attribute__((always_inline))
half V_Kelemen(thread const half& LdotH)
{
    return min(half(0.25) / ((LdotH * LdotH) + half(9.9956989288330078125e-05)), half(65504.0));
}

static inline __attribute__((always_inline))
half V_GGX(thread const half& NdotL, thread const half& NdotV, thread const half& alpha)
{
    half v = half(0.5) / mix((half(2.0) * NdotL) * NdotV, NdotL + NdotV, alpha);
    return min(v, half(65504.0));
}

static inline __attribute__((always_inline))
void light_compute(thread const half3& N, thread const half3& L, thread const half3& V, thread const half& A, thread const half3& light_color, thread const bool& is_directional, thread const half& attenuation, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const half& specular_amount, thread const half3& albedo, thread const half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light)
{
    half NdotL = min(A + dot(N, L), half(1.0));
    half cNdotV = max(dot(N, V), half(9.9956989288330078125e-05));
    half cc_attenuation = half(1.0);
    if (is_directional || (attenuation > half(6.103515625e-05)))
    {
        half cNdotL = max(NdotL, half(0.0));
        half3 H = normalize(V + L);
        half cLdotH = clamp(A + dot(L, H), half(0.0), half(1.0));
        half ccNdotL = clamp(A + dot(vertex_normal, L), half(0.0), half(1.0));
        half ccNdotH = clamp(A + dot(vertex_normal, H), half(0.0), half(1.0));
        half param = cLdotH;
        half cLdotH5 = SchlickFresnel(param);
        half param_1 = ccNdotH;
        half param_2 = mix(half(0.00099945068359375), half(0.0999755859375), clearcoat_roughness);
        half3 param_3 = vertex_normal;
        half3 param_4 = H;
        half Dr = D_GGX(param_1, param_2, param_3, param_4);
        half param_5 = cLdotH;
        half Gr = V_Kelemen(param_5);
        half Fr = mix(half(0.03997802734375), half(1.0), cLdotH5) * clearcoat;
        cc_attenuation = half(1.0) - Fr;
        half clearcoat_specular_brdf_NL = ((Dr * Gr) * Fr) * ccNdotL;
        specular_light += (((light_color * clearcoat_specular_brdf_NL) * attenuation) * specular_amount);
        if (metallic < half(1.0))
        {
            half diffuse_brdf_NL = cNdotL * half(0.318115234375);
            diffuse_light += (((light_color * diffuse_brdf_NL) * attenuation) * cc_attenuation);
        }
        if (roughness > half(0.0))
        {
            half cNdotH = clamp(A + dot(N, H), half(0.0), half(1.0));
            half alpha_ggx = roughness * roughness;
            half param_6 = cNdotH;
            half param_7 = alpha_ggx;
            half3 param_8 = N;
            half3 param_9 = H;
            half D = D_GGX(param_6, param_7, param_8, param_9);
            half param_10 = cNdotL;
            half param_11 = cNdotV;
            half param_12 = alpha_ggx;
            half G = V_GGX(param_10, param_11, param_12);
            half f90 = clamp(dot(f0, half3(half(16.5))), metallic, half(1.0));
            half3 F = f0 + ((half3(f90) - f0) * cLdotH5);
            half3 specular_brdf_NL = (((energy_compensation * cNdotL) * D) * F) * G;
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
        float4 _27638 = float4(pos, depth, 1.0);
        float4 _27641 = _27638;
        _27641.z = _27638.w;
        return half(shadow.sample_compare(shadow_sampler, _27641.xy / _27641.z, _27638.z / _27641.z));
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
        float4 _27751 = float4(sample_coord, depth, 1.0);
        float4 _27754 = _27751;
        _27754.z = _27751.w;
        avg += shadow.sample_compare(shadow_sampler, _27754.xy / _27754.z, _27751.z / _27754.z);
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
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    half omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    half size = half(0.0);
    bool _27823 = sc_use_light_soft_shadows(draw_call);
    bool _27830;
    if (_27823)
    {
        _27830 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _27830 = _27823;
    }
    if (_27830)
    {
        half t = half(omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _27852 = omni_attenuation > half(6.103515625e-05);
    bool _27859;
    if (_27852)
    {
        _27859 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _27859 = _27852;
    }
    if (_27859)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _27870 = base_uv_rect;
        float2 _27872 = _27870.xy + texel_size;
        base_uv_rect.x = _27872.x;
        base_uv_rect.y = _27872.y;
        float4 _27879 = base_uv_rect;
        float2 _27881 = _27879.zw - (texel_size * 2.0);
        base_uv_rect.z = _27881.x;
        base_uv_rect.w = _27881.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _27895;
        if (positional_shadow_offset > 0.0)
        {
            _27895 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _27895 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _27895;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _27950 = sc_use_light_soft_shadows(draw_call);
        bool _27957;
        if (_27950)
        {
            _27957 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _27957 = _27950;
        }
        if (_27957)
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
                    float4 _28075 = uv_rect;
                    float2 _28077 = _28075.xy + flip_offset;
                    uv_rect.x = _28077.x;
                    uv_rect.y = _28077.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _28088 = pos.z;
                float3 _28089 = pos;
                float2 _28092 = _28089.xy / float2(_28088);
                pos.x = _28092.x;
                pos.y = _28092.y;
                float3 _28097 = pos;
                float2 _28101 = (_28097.xy * 0.5) + float2(0.5);
                pos.x = _28101.x;
                pos.y = _28101.y;
                float3 _28108 = pos;
                float2 _28113 = uv_rect.xy + (_28108.xy * uv_rect.zw);
                pos.x = _28113.x;
                pos.y = _28113.y;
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
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _28211 = uv_rect_1;
                        float2 _28213 = _28211.xy + flip_offset;
                        uv_rect_1.x = _28213.x;
                        uv_rect_1.y = _28213.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _28224 = pos_1.z;
                    float3 _28225 = pos_1;
                    float2 _28228 = _28225.xy / float2(_28224);
                    pos_1.x = _28228.x;
                    pos_1.y = _28228.y;
                    float3 _28233 = pos_1;
                    float2 _28237 = (_28233.xy * 0.5) + float2(0.5);
                    pos_1.x = _28237.x;
                    pos_1.y = _28237.y;
                    float3 _28244 = pos_1;
                    float2 _28249 = uv_rect_1.xy + (_28244.xy * uv_rect_1.zw);
                    pos_1.x = _28249.x;
                    pos_1.y = _28249.y;
                    float4 _28262 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _28265 = _28262;
                    _28265.z = _28262.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _28265.xy / _28265.z, _28262.z / _28265.z));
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
                float4 _28297 = uv_rect_2;
                float2 _28299 = _28297.xy + flip_offset;
                uv_rect_2.x = _28299.x;
                uv_rect_2.y = _28299.y;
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
    bool _28358 = sc_use_light_projector(draw_call);
    bool _28366;
    if (_28358)
    {
        _28366 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _28366 = _28358;
    }
    if (_28366)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _28403 = local_v.z;
        float3 _28404 = local_v;
        float2 _28407 = _28404.xy / float2(_28403);
        local_v.x = _28407.x;
        local_v.y = _28407.y;
        float3 _28412 = local_v;
        float2 _28416 = (_28412.xy * 0.5) + float2(0.5);
        local_v.x = _28416.x;
        local_v.y = _28416.y;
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
            float _28478 = local_v_ddx.z;
            float3 _28479 = local_v_ddx;
            float2 _28482 = _28479.xy / float2(_28478);
            local_v_ddx.x = _28482.x;
            local_v_ddx.y = _28482.y;
            float3 _28487 = local_v_ddx;
            float2 _28491 = (_28487.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _28491.x;
            local_v_ddx.y = _28491.y;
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
            float _28534 = local_v_ddy.z;
            float3 _28535 = local_v_ddy;
            float2 _28538 = _28535.xy / float2(_28534);
            local_v_ddy.x = _28538.x;
            local_v_ddy.y = _28538.y;
            float3 _28543 = local_v_ddy;
            float2 _28547 = (_28543.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _28547.x;
            local_v_ddy.y = _28547.y;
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
    half param_25 = clearcoat;
    half param_26 = clearcoat_roughness;
    half3 param_27 = vertex_normal;
    half3 param_28 = diffuse_light;
    half3 param_29 = specular_light;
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
half sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples(draw_call) == 0u)
    {
        float4 _27533 = float4(pos, depth, 1.0);
        float4 _27536 = _27533;
        _27536.z = _27533.w;
        return half(shadow.sample_compare(shadow_sampler, _27536.xy / _27536.z, _27533.z / _27536.z));
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(draw_call); i++)
    {
        float4 _27598 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _27601 = _27598;
        _27601.z = _27598.w;
        avg += shadow.sample_compare(shadow_sampler, _27601.xy / _27601.z, _27598.z / _27601.z);
    }
    return half(avg * (1.0 / float(sc_soft_shadow_samples(draw_call))));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light, thread float& positional_shadow_offset, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, device SpotLights& __restrict spot_lights)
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
    bool _28714 = sc_use_light_soft_shadows(draw_call);
    bool _28721;
    if (_28714)
    {
        _28721 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _28721 = _28714;
    }
    if (_28721)
    {
        half t = half(spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length));
        size = half(1.0) / sqrt(half(1.0) + (t * t));
        size = max(half(1.0) - size, half(0.0));
    }
    half shadow = half(1.0);
    bool _28743 = spot_attenuation > half(6.103515625e-05);
    bool _28750;
    if (_28743)
    {
        _28750 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _28750 = _28743;
    }
    if (_28750)
    {
        float3 normal_bias = ((float3(normal) * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - float(abs(dot(normal, light_rel_vec_norm))));
        float3 _28773;
        if (positional_shadow_offset > 0.0)
        {
            _28773 = float3(light_rel_vec_norm) * positional_shadow_offset;
        }
        else
        {
            _28773 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _28773;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _28809 = sc_use_light_soft_shadows(draw_call);
        bool _28816;
        if (_28809)
        {
            _28816 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _28816 = _28809;
        }
        if (_28816)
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
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _28995 = float4(suv_1, splane.z, 1.0);
                    float4 _28998 = _28995;
                    _28998.z = _28995.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _28998.xy / _28998.z, _28995.z / _28998.z));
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
    bool _29056 = sc_use_light_projector(draw_call);
    bool _29064;
    if (_29056)
    {
        _29064 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _29064 = _29056;
    }
    if (_29064)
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
    half param_22 = clearcoat;
    half param_23 = clearcoat_roughness;
    half3 param_24 = vertex_normal;
    half3 param_25 = diffuse_light;
    half3 param_26 = specular_light;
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
    float _25847;
    if (p_x >= 0.0)
    {
        _25847 = res;
    }
    else
    {
        _25847 = 3.1415927410125732421875 - res;
    }
    return _25847;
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
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const half3& eye_vec, thread const half3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const half3& f0, thread const half& roughness, thread const half& metallic, thread const float& taa_frame_count, thread const half3& albedo, thread const half& alpha, thread const float2& screen_uv, thread const half3& energy_compensation, thread const half& clearcoat, thread const half& clearcoat_roughness, thread const half3& vertex_normal, thread half3& diffuse_light, thread half3& specular_light, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, sampler SAMPLER_LINEAR_CLAMP, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    half EPSILON = half(5.9604644775390625e-08);
    half3 area_width = half3(float3(area_lights.data[idx].area_width));
    half3 area_height = half3(float3(area_lights.data[idx].area_height));
    bool _29255 = dot(area_width, area_width) < EPSILON;
    bool _29264;
    if (!_29255)
    {
        _29264 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _29264 = _29255;
    }
    if (_29264)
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
    bool _29369 = light_attenuation_raw > half(6.103515625e-05);
    bool _29376;
    if (_29369)
    {
        _29376 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _29376 = _29369;
    }
    if (_29376)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _29387 = base_uv_rect;
        float2 _29389 = _29387.xy + texel_size;
        base_uv_rect.x = _29389.x;
        base_uv_rect.y = _29389.y;
        float4 _29396 = base_uv_rect;
        float2 _29398 = _29396.zw - (texel_size * 2.0);
        base_uv_rect.z = _29398.x;
        base_uv_rect.w = _29398.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * float3(normal));
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _29451 = sc_use_light_soft_shadows(draw_call);
        bool _29458;
        if (_29451)
        {
            _29458 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _29458 = _29451;
        }
        if (_29458)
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
                float _29574 = pos.z;
                float3 _29575 = pos;
                float2 _29578 = _29575.xy / float2(_29574);
                pos.x = _29578.x;
                pos.y = _29578.y;
                float3 _29583 = pos;
                float2 _29587 = (_29583.xy * 0.5) + float2(0.5);
                pos.x = _29587.x;
                pos.y = _29587.y;
                float3 _29594 = pos;
                float2 _29599 = uv_rect.xy + (_29594.xy * uv_rect.zw);
                pos.x = _29599.x;
                pos.y = _29599.y;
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
                shadow = half(0.0);
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(draw_call); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _29694 = pos_1.z;
                    float3 _29695 = pos_1;
                    float2 _29698 = _29695.xy / float2(_29694);
                    pos_1.x = _29698.x;
                    pos_1.y = _29698.y;
                    float3 _29703 = pos_1;
                    float2 _29707 = (_29703.xy * 0.5) + float2(0.5);
                    pos_1.x = _29707.x;
                    pos_1.y = _29707.y;
                    float3 _29714 = pos_1;
                    float2 _29719 = uv_rect_1.xy + (_29714.xy * uv_rect_1.zw);
                    pos_1.x = _29719.x;
                    pos_1.y = _29719.y;
                    float4 _29732 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _29735 = _29732;
                    _29735.z = _29732.w;
                    shadow += half(shadow_atlas.sample_compare(shadow_sampler, _29735.xy / _29735.z, _29732.z / _29735.z));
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
    float3 cc_specular_tex_color = float3(1.0);
    float cc_specular_ltc = 0.0;
    float3 param_27 = float3(vertex_normal);
    float3 param_28 = float3(eye_vec);
    float param_29 = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, float(clearcoat_roughness)));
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
    half Fr = ((half(0.03997802734375) * max(half(cc_fresnel.x), half(0.0))) + (half(0.9599609375) * max(half(cc_fresnel.y), half(0.0)))) * clearcoat;
    cc_attenuation = half(1.0) - Fr;
    specular_light += (((((half3(cc_specular_tex_color) * half(cc_specular_ltc)) * Fr) * color) * light_attenuation_ltc) * specular_amount);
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
    bool needs_full_hit_unused;
    if (record_fade != 0u)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _32050;
        if ((record_fade & 128u) != 0u)
        {
            _32050 = threshold >= share;
        }
        else
        {
            _32050 = threshold < share;
        }
        if (_32050)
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
    bool _32296;
    if (true)
    {
        _32296 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _32296 = true;
    }
    bool _32311;
    if (_32296)
    {
        float3 param = m_wp;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _32311 = m_camera_cutout_discard(param, param_1, param_2, param_3, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
    }
    else
    {
        _32311 = _32296;
    }
    if (_32311)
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
        float _32362;
        if (false)
        {
            _32362 = dot(m_tm_pn, inv_view_matrix[2].xyz);
        }
        else
        {
            _32362 = 1.0;
        }
        float m_bk_along = _32362;
        bool _32380;
        if (false)
        {
            _32380 = mod(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u], 2.0) > 0.5;
        }
        else
        {
            _32380 = false;
        }
        bool _32386;
        if (_32380)
        {
            _32386 = inv_view_matrix[2].y < 0.5;
        }
        else
        {
            _32386 = _32380;
        }
        bool _32402;
        if (_32386)
        {
            _32402 = m_bk_along < (0.800000011920928955078125 * fast::max(fast::max(abs(m_tm_pn.x), abs(m_tm_pn.z)), m_tm_pn.y));
        }
        else
        {
            _32402 = _32386;
        }
        if (_32402)
        {
            discard_fragment();
        }
        bool m_cliff = m_tm_pn.y < 0.819999992847442626953125;
        float m_tm_pix = 2.0 / (abs((*spvDescriptorSet1.scene_data_block).data.projection_matrix[1].y) * read_viewport_size.y);
        float3 _32418;
        if (false)
        {
            _32418 = -inv_view_matrix[2].xyz;
        }
        else
        {
            _32418 = m_wp - inv_view_matrix[3].xyz;
        }
        float3 m_tm_view_v = _32418;
        float _32433;
        if (false)
        {
            _32433 = m_tm_pix * fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_bank_relief])[2u], 1.0);
        }
        else
        {
            _32433 = length(m_wp - inv_view_matrix[3].xyz);
        }
        float m_tm_cam_d = _32433;
        float m_tm_xi = -1.0;
        float3 m_v = m_tm_view_v;
        float m_cone = fast::max(length(m_v) * m_tm_pix, m_tm_lod_fp);
        m_v = fast::normalize(m_v);
        float3 m_t1 = cross(m_v, m_tm_pn);
        float3 _32471;
        if (dot(m_t1, m_t1) > 9.9999999392252902907785028219223e-09)
        {
            _32471 = fast::normalize(m_t1);
        }
        else
        {
            _32471 = fast::normalize(cross(m_tm_pn, float3(1.0, 0.0, 0.0) + (float3(0.0, 0.0, 1.0) * step(0.89999997615814208984375, abs(m_tm_pn.x)))));
        }
        m_t1 = _32471;
        float3 m_tm_dpx = m_t1 * m_cone;
        float3 m_tm_dpy = (cross(m_tm_pn, m_t1) * m_cone) / float3(fast::max(abs(dot(m_v, m_tm_pn)), 0.0500000007450580596923828125));
        float m_tm_fp0 = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
        float3 _32519;
        if (dot(in.m_tm_cl_n.xyz, in.m_tm_cl_n.xyz) > 0.5)
        {
            _32519 = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * in.m_tm_cl_n.xyz);
        }
        else
        {
            _32519 = m_wn;
        }
        float3 m_tm_cn = _32519;
        uint2 _32538;
        if (false)
        {
            float3 param_4 = m_tm_pn;
            uint _32543 = m_tm_oct_pack(param_4);
            float3 param_5 = (m_tm_land_n.y < m_tm_cn.y) ? m_tm_land_n : m_tm_cn;
            uint _32553 = m_tm_oct_pack(param_5);
            _32538 = uint2(_32543, _32553);
        }
        else
        {
            _32538 = uint2(0u);
        }
        uint2 m_tm_snow_ng = _32538;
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
        bool _32596 = in.m_tm_cl_p.w > 0.0;
        bool _32603;
        if (!_32596)
        {
            _32603 = in.m_tm_cl_n.w > 0.0;
        }
        else
        {
            _32603 = _32596;
        }
        bool _32610;
        if (!_32603)
        {
            _32610 = in.m_tm_cl_kj > 0.0;
        }
        else
        {
            _32610 = _32603;
        }
        bool m_tm_vt_relief = _32610;
        bool _32618 = m_tm_pn.y > ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[1u];
        bool _32629;
        if (_32618)
        {
            bool _32627;
            if (false)
            {
                float2 param_6 = m_wp.xz;
                _32627 = m_tm_patch_touched(param_6, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
            }
            else
            {
                _32627 = false;
            }
            _32629 = !_32627;
        }
        else
        {
            _32629 = _32618;
        }
        bool m_tm_vt_may = _32629;
        bool _32637;
        if (true)
        {
            _32637 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params])[3u] > 0.5;
        }
        else
        {
            _32637 = true;
        }
        bool _32642;
        if (_32637)
        {
            _32642 = false || m_tm_vt_may;
        }
        else
        {
            _32642 = _32637;
        }
        spvUnsafeArray<float, 5> m_w;
        if (_32642)
        {
            bool _32650 = mod(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u], 2.0) > 0.5;
            bool _32663;
            if (_32650)
            {
                _32663 = m_tm_pn.y < fast::max(abs(m_tm_pn.x), abs(m_tm_pn.z));
            }
            else
            {
                _32663 = _32650;
            }
            if (_32663)
            {
                int _32673;
                if (abs(m_tm_pn.x) >= abs(m_tm_pn.z))
                {
                    _32673 = (m_tm_pn.x > 0.0) ? 0 : 1;
                }
                else
                {
                    _32673 = (m_tm_pn.z > 0.0) ? 2 : 3;
                }
                m_tm_vt_side = _32673;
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
            bool _32719 = m_tm_vt_sample(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_terrain_vt_side_hash, spvDescriptorSet3.m_terrain_vt_levels, spvDescriptorSet3.m_terrain_vt_indirection, spvDescriptorSet3.m_terrain_vt_atlas0, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP, spvDescriptorSet3.m_terrain_vt_atlas4, spvDescriptorSet3.m_terrain_vt_atlas1, spvDescriptorSet3.m_terrain_vt_atlas2, spvDescriptorSet3.m_terrain_vt_atlas3);
            float4 m_vt0 = param_16;
            float4 m_vt1 = param_17;
            float4 m_vt2 = param_18;
            float4 m_vt3 = param_19;
            uint2 m_vt_key = param_20;
            int m_vt_read_side = param_21;
            m_tm_stones_apart = param_22;
            bool m_vt_ok = _32719;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 1.5)
            {
                page_feedback = m_vt_key;
            }
            m_tm_vt_why = m_vt3.w;
            if (m_vt_ok)
            {
                bool m_vt_whole = true;
                bool _32747;
                if (!true)
                {
                    _32747 = m_vt2.y <= 0.001000000047497451305389404296875;
                }
                else
                {
                    _32747 = true;
                }
                m_vt_whole = _32747 || (m_tm_stones_apart <= 0.0);
                bool _32752 = false && m_tm_vt_relief;
                bool _32758;
                if (_32752)
                {
                    _32758 = m_vt3.w != 0.0;
                }
                else
                {
                    _32758 = _32752;
                }
                if (_32758)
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
                    bool _32788 = (m_tm_vt_side >= 0) && (m_vt_read_side < 0);
                    bool _32798;
                    if (_32788)
                    {
                        _32798 = ((m_vt3.w != 0.0) || (m_tm_lod_fp > 0.0)) || false;
                    }
                    else
                    {
                        _32798 = _32788;
                    }
                    if (_32798)
                    {
                        m_sn = m_tm_macro_n;
                    }
                    bool _32804 = (false && m_tm_vt_relief) && true;
                    bool _32814;
                    if (_32804)
                    {
                        bool _32813;
                        if (!false)
                        {
                            _32813 = m_vt3.w != 0.0;
                        }
                        else
                        {
                            _32813 = false;
                        }
                        _32814 = _32813;
                    }
                    else
                    {
                        _32814 = _32804;
                    }
                    if (_32814)
                    {
                        float3 m_pf_k = (float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj) * (1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_tm_fp0))) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_tm_fp0));
                        float3 param_25 = in.m_tm_cl_p.xyz;
                        float3 param_26 = fast::normalize(in.m_tm_cl_n.xyz);
                        float3 param_27 = m_pf_k;
                        float param_28 = fast::max(0.1500000059604644775390625, m_tm_fp0);
                        float3 m_pf_n = fast::normalize(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz) * m_tm_cl_normal(param_25, param_26, param_27, param_28, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material)));
                        m_sn = fast::normalize(mix(m_pf_n, m_sn, float3(smoothstep(0.699999988079071044921875, 0.85000002384185791015625, dot(m_pf_n, m_sn)))));
                    }
                    bool _32872;
                    if (false)
                    {
                        _32872 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_ground_deform_rect])[2u] > 0.0;
                    }
                    else
                    {
                        _32872 = false;
                    }
                    if (_32872)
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
        bool _32951;
        if (true)
        {
            _32951 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params])[3u] > 0.5;
        }
        else
        {
            _32951 = true;
        }
        bool _32959;
        if (_32951)
        {
            _32959 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 1.5;
        }
        else
        {
            _32959 = _32951;
        }
        bool _32965;
        if (_32959)
        {
            _32965 = (m_tm_vt_column & 1u) == 1u;
        }
        else
        {
            _32965 = _32959;
        }
        if (_32965)
        {
            int _32971;
            if (true && (!m_tm_vt_may))
            {
                int _32979;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[3u] > 3.5)
                {
                    int _32989;
                    if (m_tm_pn.y <= ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_params2])[1u])
                    {
                        _32989 = 7;
                    }
                    else
                    {
                        bool _32999;
                        if (false)
                        {
                            float2 param_30 = m_wp.xz;
                            _32999 = m_tm_patch_touched(param_30, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
                        }
                        else
                        {
                            _32999 = false;
                        }
                        _32989 = _32999 ? 6 : 2;
                    }
                    _32979 = _32989;
                }
                else
                {
                    _32979 = 2;
                }
                _32971 = _32979;
            }
            else
            {
                int _33008;
                if (false && (!m_tm_vt))
                {
                    _33008 = 2;
                }
                else
                {
                    int _33014;
                    if (m_tm_vt_why > 1.5)
                    {
                        _33014 = int(m_tm_vt_why + 1.5);
                    }
                    else
                    {
                        _33014 = int(m_tm_vt_why != 0.0);
                    }
                    _33008 = _33014;
                }
                _32971 = _33008;
            }
            int param_31 = _32971 + 0;
            bool param_32 = false;
            float3 param_33 = m_wp;
            page_feedback = m_tm_vt_report(param_31, param_32, param_33);
            if (false)
            {
                bool _33042;
                if (false)
                {
                    _33042 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_ground_deform_rect])[2u] > 0.0;
                }
                else
                {
                    _33042 = false;
                }
                uint2 param_34 = page_feedback;
                bool param_35 = _33042;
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
            bool _33182;
            if (true)
            {
                _33182 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0;
            }
            else
            {
                _33182 = true;
            }
            if (_33182)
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
                bool _33327 = m_rest > 0.0;
                bool _33335;
                if (_33327)
                {
                    _33335 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect])[2u] > 0.0;
                }
                else
                {
                    _33335 = _33327;
                }
                if (_33335)
                {
                    float2 m_rr = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect].zw;
                    float m_ro = 6.0 / ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cliff_rect])[2u];
                    float m_wall = fast::max(fast::max(spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr + float2(m_ro, 0.0)), level(0.0)).x, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr - float2(m_ro, 0.0)), level(0.0)).x), fast::max(spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr + float2(0.0, m_ro)), level(0.0)).x, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_rr - float2(0.0, m_ro)), level(0.0)).x));
                    m_wall = fast::max(m_wall, spvDescriptorSet3.m_terrain_cliff_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_rr, level(0.0)).x);
                    m_wall = smoothstep(0.0500000007450580596923828125, 0.4000000059604644775390625, m_wall) * (1.0 - smoothstep(0.819999992847442626953125, 0.89999997615814208984375, m_tm_ny));
                    bool _33416 = all(m_rr > float2(0.0199999995529651641845703125));
                    bool _33422;
                    if (_33416)
                    {
                        _33422 = all(m_rr < float2(0.980000019073486328125));
                    }
                    else
                    {
                        _33422 = _33416;
                    }
                    m_wall *= float(_33422);
                    m_scree += (m_rest * m_wall);
                    m_rest *= (1.0 - m_wall);
                }
                float m_alluvium = smoothstep((*spvDescriptorSet3.material).m_tm_alluvium_area, (*spvDescriptorSet3.material).m_tm_alluvium_area + 1.0, m_g.w) * smoothstep(0.920000016689300537109375, 0.9700000286102294921875, m_tm_cn.y + (m_tm_edge_n * 0.1500000059604644775390625));
                float3 param_43 = m_wp;
                float param_44 = m_tm_cn.y;
                float2 m_tm_gl = m_terrain_gully(param_43, param_44, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_terrain_tile_flow_map);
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
            float _33534;
            if (m_beach_sand >= 0.0)
            {
                _33534 = fast::max(m_beach_sand, 1.0 - smoothstep(-0.20000000298023223876953125, 0.300000011920928955078125, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level));
            }
            else
            {
                _33534 = 1.0 - smoothstep((*spvDescriptorSet3.material).m_tm_beach_height * 0.60000002384185791015625, (*spvDescriptorSet3.material).m_tm_beach_height, m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level);
            }
            float m_sand = _33534;
            if (m_beach_sand >= 0.0)
            {
                float3 param_47 = float3(m_wp.x / 23.0, 0.0, m_wp.z / 23.0);
                float m_reach = mix(0.4000000059604644775390625, 0.89999997615814208984375, m_tm_vn(param_47));
                m_sand = fast::max(m_sand, (m_w[2] + m_w[3]) * (1.0 - smoothstep(m_reach, m_reach + 0.4000000059604644775390625, (m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u], 0.0))));
            }
            m_tm_sand_all = m_sand;
            float m_sand_fringe = 1.0 - smoothstep(0.89999997615814208984375, 1.0, m_beach_sand);
            float m_sand_gate = fast::max(1.0 - smoothstep(0.681999981403350830078125, 0.71899998188018798828125, m_tm_cn.y), m_sand_fringe * (1.0 - smoothstep(0.7990000247955322265625, 0.828999996185302734375, m_tm_cn.y)));
            bool _33630;
            if (true)
            {
                _33630 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_geology_rect])[2u] > 0.0;
            }
            else
            {
                _33630 = true;
            }
            float _33631;
            if (_33630)
            {
                float3 param_48 = m_wp;
                _33631 = smoothstep(0.89999997615814208984375, 1.0, m_terrain_dune_cover(param_48, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_dune_cover_map));
            }
            else
            {
                _33631 = 0.0;
            }
            float m_tm_dune_hold = _33631;
            m_sand_gate = mix(m_sand_gate, 1.0 - smoothstep(0.57400000095367431640625, 0.64300000667572021484375, m_tm_cn.y), m_tm_dune_hold);
            float _33651;
            if (m_beach_sand > 0.0)
            {
                _33651 = mix(m_steep, m_sand_gate, m_beach_sand);
            }
            else
            {
                _33651 = m_steep;
            }
            float m_sand_steep = _33651;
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
            float2 _33759 = m_tm_layer_common(param_49, param_50, param_51, param_52, param_53);
            float3 m_tm_lc_dn = param_53;
            float2 m_tm_lc = _33759;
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
            float _33933;
            if ((m_w[2] + m_w[3]) > 0.001000000047497451305389404296875)
            {
                float3 param_87 = m_wp;
                float3 param_88 = m_wp;
                float param_89 = m_tm_climate_bare(param_87, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
                float param_90 = m_tm_fp0;
                _33933 = m_wc_bare_patch(param_88, param_89, param_90);
            }
            else
            {
                _33933 = 0.0;
            }
            float m_tm_bare_k = _33933;
            float _33950;
            if (m_tm_bare_k > 0.0)
            {
                float3 param_91 = m_wp;
                _33950 = m_wc_climate_bare_cold(param_91, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
            }
            else
            {
                _33950 = 0.0;
            }
            float m_tm_bare_cf = _33950;
            float m_tm_bare_cold_k = (m_tm_bare_k * m_tm_bare_cf) * 0.0;
            float3 m_tm_bare_soil_rgb = mix((*spvDescriptorSet3.material).m_tm_bare_soil_color.xyz, (*spvDescriptorSet3.material).m_tm_bare_cold_color.xyz, float3(m_tm_bare_cf));
            float3 m_tm_bare_alluvium_rgb = mix((*spvDescriptorSet3.material).m_tm_bare_alluvium_color.xyz, (*spvDescriptorSet3.material).m_tm_bare_cold_color.xyz, float3(m_tm_bare_cf));
            bool _33992;
            if (true)
            {
                _33992 = (m_w[2] + m_w[3]) > 0.001000000047497451305389404296875;
            }
            else
            {
                _33992 = true;
            }
            float _33993;
            if (_33992)
            {
                float3 param_92 = m_wp;
                _33993 = m_wc_climate_tundra(param_92, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
            }
            else
            {
                _33993 = 0.0;
            }
            float m_tm_tundra = _33993;
            m_tm_bare_g = m_tm_bare_k * fast::clamp(m_w[2] + m_w[3], 0.0, 1.0);
            float _34016;
            if ((m_w[2] + m_w[3]) > 0.001000000047497451305389404296875)
            {
                float3 param_93 = m_wp;
                _34016 = m_tm_climate_cured(param_93, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_terrain_climate_map);
            }
            else
            {
                _34016 = 0.0;
            }
            float m_tm_cured = _34016;
            float3 param_94 = m_wp;
            float m_tm_om_mud = m_ground_deform_mud(param_94, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map);
            float m_tm_om_bank = 1.0 - smoothstep(0.60000002384185791015625, 0.7400000095367431640625, m_tm_pn.y);
            float m_tm_om_trail = 0.0;
            float m_tm_om_burn = 0.0;
            float m_tm_burn_b = 0.0;
            float m_tm_turned = 0.0;
            float m_tm_turned_scan = 0.0;
            uint param_95 = 5u;
            bool _34040 = !sc_region_off(param_95, draw_call);
            bool _34048;
            if (_34040)
            {
                _34048 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u] > 0.0;
            }
            else
            {
                _34048 = _34040;
            }
            if (_34048)
            {
                float2 m_suv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].zw;
                bool _34068 = all(m_suv > float2(0.0));
                bool _34074;
                if (_34068)
                {
                    _34074 = all(m_suv < float2(1.0));
                }
                else
                {
                    _34074 = _34068;
                }
                if (_34074)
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
            float _34162;
            if (m_tm_drain > (-100000000.0))
            {
                _34162 = smoothstep((*spvDescriptorSet3.material).m_tm_alluvium_area + 1.5, (*spvDescriptorSet3.material).m_tm_alluvium_area + 2.5, m_tm_drain) * smoothstep(0.89999997615814208984375, 0.959999978542327880859375, m_tm_cn.y);
            }
            else
            {
                _34162 = 0.0;
            }
            float4 m_tm_om2_alluvium = float4(_34162, m_tm_om_trail, m_tm_om_burn, m_tm_bare_cold_k);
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
                float3 _34474 = m_tm_sand_grain(param_160, param_161, param_162);
                m_a_4 = param_162;
                m_d_4 += _34474;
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
                    float2 _34521 = m_tm_granule_ripples(param_170, param_171, param_172, param_173, param_174);
                    float3 m_gt = param_174;
                    float2 m_gs = _34521;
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
            spvUnsafeArray<float, 5> _34579 = spvUnsafeArray<float, 5>({ (*spvDescriptorSet3.material).m_tm_rock_porosity, (*spvDescriptorSet3.material).m_tm_scree_porosity, (*spvDescriptorSet3.material).m_tm_soil_porosity, (*spvDescriptorSet3.material).m_tm_alluvium_porosity, (*spvDescriptorSet3.material).m_tm_sand_porosity });
            spvUnsafeArray<float, 5> m_por = _34579;
            m_tm_sand_b = 0.0;
            m_tm_stone_b = 0.0;
            m_tm_rock_b = 0.0;
            m_tm_sand_dry = 1.0;
            float m_tm_hb_depth = mix((*spvDescriptorSet3.material).m_tm_blend_depth, fast::max((*spvDescriptorSet3.material).m_tm_blend_depth, 1.0), smoothstep(0.100000001490116119384765625, 1.0, m_tm_hb_fp));
            float _34602;
            for (int m_i_4 = 0; m_i_4 < 5; m_i_4++)
            {
                if (m_w[m_i_4] > 0.001000000047497451305389404296875)
                {
                    _34602 = fast::max((m_hb[m_i_4] - m_top) + m_tm_hb_depth, 0.0);
                }
                else
                {
                    _34602 = 0.0;
                }
                float m_b = _34602;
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
            bool _34706 = in.m_tm_cl_p.w > 0.0;
            bool _34713;
            if (!_34706)
            {
                _34713 = in.m_tm_cl_n.w > 0.0;
            }
            else
            {
                _34713 = _34706;
            }
            bool _34719;
            if (!_34713)
            {
                _34719 = in.m_tm_cl_kj > 0.0;
            }
            else
            {
                _34719 = _34713;
            }
            if (_34719)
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
                    float2 _34772 = m_tm_cl_scale(param_175, param_176, param_177, param_178, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                    m_cl_k0.x = _34772.x;
                    m_cl_k0.y = _34772.y;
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
                float3 _34804 = m_tm_cl_normals(param_179, param_180, param_181, param_182, param_183, param_184, param_185, param_186, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                float3 m_cl_nf = param_186;
                float3 m_cl_n = _34804;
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
                    float3 _35020;
                    if (in.m_tm_cl_p.w > 0.0)
                    {
                        _35020 = in.m_tm_cl_p.xyz;
                    }
                    else
                    {
                        _35020 = m_wp;
                    }
                    float3 m_fw_p = _35020;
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
        bool _35442;
        if (m_tm_vt)
        {
            bool _35447 = true && (m_tm_stones_apart > 0.0);
            bool _35453;
            if (_35447)
            {
                _35453 = m_w[1] > 0.001000000047497451305389404296875;
            }
            else
            {
                _35453 = _35447;
            }
            _35442 = _35453;
        }
        else
        {
            _35442 = true;
        }
        if (_35442)
        {
            float3 m_rd_v = m_tm_view_v;
            float m_rd_cone = fast::max(length(m_rd_v) * m_tm_pix, m_tm_lod_fp);
            m_rd_v = fast::normalize(m_rd_v);
            float3 m_rd_t1 = cross(m_rd_v, m_wn);
            float3 _35477;
            if (dot(m_rd_t1, m_rd_t1) > 9.9999999392252902907785028219223e-09)
            {
                _35477 = fast::normalize(m_rd_t1);
            }
            else
            {
                _35477 = fast::normalize(cross(m_wn, float3(1.0, 0.0, 0.0) + (float3(0.0, 0.0, 1.0) * step(0.89999997615814208984375, abs(m_wn.x)))));
            }
            m_rd_t1 = _35477;
            float3 m_rd_t2 = cross(m_wn, m_rd_t1);
            float3 m_rd_dx = m_rd_t1 * m_rd_cone;
            float3 m_rd_dy = (m_rd_t2 * m_rd_cone) / float3(fast::max(abs(dot(m_rd_v, m_wn)), 0.0500000007450580596923828125));
            m_TmRdNear m_rd_big = m_tm_rd_near_none();
            m_TmRdNear m_rd_chip = m_tm_rd_near_none();
            float _35518;
            if (m_tm_vt)
            {
                _35518 = 0.0;
            }
            else
            {
                _35518 = fast::clamp(m_w[0], 0.0, 1.0) * (1.0 - smoothstep(0.550000011920928955078125, 0.7200000286102294921875, m_wn.y));
            }
            float m_rd_face = _35518;
            float m_rd_scree = (fast::clamp(m_w[1], 0.0, 1.0) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.25, m_tm_sand_all))) * (m_tm_vt ? m_tm_stones_apart : 1.0);
            float _35548;
            if ((*spvDescriptorSet3.material).m_tm_scree_blocks_distance > 0.0)
            {
                _35548 = smoothstep(0.800000011920928955078125 * (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, m_tm_cam_d);
            }
            else
            {
                _35548 = 1.0;
            }
            float m_rd_blocks = _35548;
            if (false)
            {
                float param_242 = m_tm_pix;
                m_rd_scree *= (1.0 - m_tm_vt_stones_apart(param_242, (*spvDescriptorSet3.material)));
            }
            float3 m_rd_p = m_wp;
            float m_rd_fp = fast::max(length(m_rd_dx), length(m_rd_dy));
            bool _35582;
            if (!false)
            {
                _35582 = m_tm_vt && false;
            }
            else
            {
                _35582 = false;
            }
            float _35583;
            if (_35582)
            {
                _35583 = 0.0;
            }
            else
            {
                _35583 = (((0.300000011920928955078125 * (*spvDescriptorSet3.material).m_tm_rock_detail_scale) * m_rd_scree) * m_rd_blocks) * (1.0 - smoothstep(0.02999999932944774627685546875, 0.07999999821186065673828125, m_rd_fp / (*spvDescriptorSet3.material).m_tm_rock_detail_scale));
            }
            float m_rd_h = _35583;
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
                float3 _35637 = m_tm_rd_pom(param_245, param_246, param_247, param_248, param_249, param_250, param_251, param_252, param_253, param_254, param_255, param_256, param_257, (*spvDescriptorSet3.material));
                m_rd_big = param_254;
                m_rd_chip = param_255;
                float m_rd_depth = param_256;
                float m_rd_sun = param_257;
                m_rd_p = _35637;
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
            float3 _35667 = m_tm_rock_detail(param_258, param_259, param_260, param_261, param_262, param_263, param_264, param_265, param_266, param_267, param_268, (*spvDescriptorSet3.material));
            m_rd_big = param_266;
            m_rd_chip = param_267;
            float m_rd_shade = param_268;
            m_sn = _35667;
            m_albedo *= m_rd_shade;
            if (m_rd_scree > 0.001000000047497451305389404296875)
            {
                float3 param_269 = m_rd_p;
                float param_270 = fast::max(length(m_rd_dx), length(m_rd_dy)) / (*spvDescriptorSet3.material).m_tm_rock_detail_scale;
                m_TmRdNear param_271 = m_rd_big;
                m_TmRdNear param_272 = m_rd_chip;
                float3 _35693 = m_tm_rd_stone_color(param_269, param_270, param_271, param_272, (*spvDescriptorSet3.material));
                m_rd_big = param_271;
                m_rd_chip = param_272;
                m_albedo *= mix(float3(1.0), _35693, float3(m_rd_scree * m_rd_blocks));
            }
        }
        else
        {
            if (m_tm_vt && (m_tm_stones_apart > 0.0))
            {
                float _35714;
                if ((*spvDescriptorSet3.material).m_tm_scree_blocks_distance > 0.0)
                {
                    _35714 = smoothstep(0.800000011920928955078125 * (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, (*spvDescriptorSet3.material).m_tm_scree_blocks_distance, m_tm_cam_d);
                }
                else
                {
                    _35714 = 1.0;
                }
                float m_rd_blocks_1 = _35714;
                m_albedo *= (1.0 + ((((0.25 * m_tm_stones_apart) * fast::clamp(m_w[1], 0.0, 1.0)) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.25, m_tm_sand_all))) * m_rd_blocks_1));
            }
        }
        bool _35759;
        if (true)
        {
            bool _35745 = in.m_tm_cl_p.w > 0.0;
            bool _35752;
            if (!_35745)
            {
                _35752 = in.m_tm_cl_n.w > 0.0;
            }
            else
            {
                _35752 = _35745;
            }
            bool _35758;
            if (!_35752)
            {
                _35758 = in.m_tm_cl_kj > 0.0;
            }
            else
            {
                _35758 = _35752;
            }
            _35759 = _35758;
        }
        else
        {
            _35759 = true;
        }
        if (_35759)
        {
            float m_cl_fp_1 = fast::max(length(m_tm_view_v) * m_tm_pix, m_tm_lod_fp);
            float m_cl_eta_1 = 1.0 - smoothstep(0.300000011920928955078125, 0.60000002384185791015625, m_cl_fp_1);
            float3 m_cl_kk_1 = (float3(in.m_tm_cl_p.w, in.m_tm_cl_n.w, in.m_tm_cl_kj) * m_cl_eta_1) * (1.0 - smoothstep(0.60000002384185791015625, 1.2000000476837158203125, m_cl_fp_1));
            float3 _35787;
            if (false)
            {
                _35787 = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_sun].xyz;
            }
            else
            {
                _35787 = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
            }
            float3 m_cl_l = _35787;
            float m_cl_k = (m_cl_kk_1.x + m_cl_kk_1.y) + m_cl_kk_1.z;
            bool _35811 = dot(m_cl_l, m_cl_l) > 0.5;
            bool _35825;
            if (_35811)
            {
                bool _35824;
                if (!false)
                {
                    _35824 = dot(m_tm_vt ? m_sn : m_tm_cl_lit_n, m_cl_l) > 0.0;
                }
                else
                {
                    _35824 = false;
                }
                _35825 = _35824;
            }
            else
            {
                _35825 = _35811;
            }
            bool _35832;
            if (_35825)
            {
                _35832 = m_cl_k > (0.5 * m_cl_fp_1);
            }
            else
            {
                _35832 = _35825;
            }
            if (_35832)
            {
                float3 m_cl_ll = fast::normalize(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)) * m_cl_l);
                float m_cl_j = fract(52.98291778564453125 * fract(dot(gl_FragCoord.xy, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
                float3 m_cl_b = fast::normalize(in.m_tm_cl_n.xyz);
                bool _35872;
                if (!false)
                {
                    bool _35870;
                    if (m_tm_vt)
                    {
                        _35870 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_vt_sun])[3u] > 0.5;
                    }
                    else
                    {
                        _35870 = m_tm_vt;
                    }
                    _35872 = _35870 && true;
                }
                else
                {
                    _35872 = false;
                }
                float m_cl_v;
                if (_35872)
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
                    float param_281 = false ? 0.5 : m_cl_j;
                    bool param_282 = false;
                    m_cl_v = m_tm_cl_shadow(param_276, param_277, param_278, param_279, param_280, param_281, param_282, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material));
                }
                if (false)
                {
                    m_tm_cl_hz = m_cl_v;
                }
                else
                {
                    sun_shadow *= mix(1.0, m_cl_v, smoothstep(0.5 * m_cl_fp_1, m_cl_fp_1, m_cl_k));
                }
            }
        }
        if (false)
        {
            float3 m_bk_ax = inv_view_matrix[2].xyz;
            float3 m_bk_n = fast::normalize(m_sn);
            m_bk_n = fast::normalize(m_bk_n - (m_bk_ax * fast::min(dot(m_bk_n, m_bk_ax), 0.0)));
            float2 _35935;
            if (m_bk_ax.y > 0.5)
            {
                _35935 = m_bk_n.xz;
            }
            else
            {
                float2 _35945;
                if (abs(m_bk_ax.x) > 0.5)
                {
                    _35945 = m_bk_n.zy;
                }
                else
                {
                    _35945 = m_bk_n.xy;
                }
                _35935 = _35945;
            }
            float2 m_bk_nn = _35935;
            bake_output0 = float4(sqrt(fast::clamp(m_albedo, float3(0.0), float3(1.0))), 1.0);
            bake_output1 = float4((m_bk_nn * 0.5) + float2(0.5), fast::clamp(m_rough, 0.0, 1.0), fast::clamp(m_porosity, 0.0, 1.0));
            bake_output2 = float4(m_tm_rock_b, fast::max(m_tm_stone_b - m_tm_rock_b, 0.0), m_tm_sand_b, fast::clamp(m_tm_bare_g, 0.0, 1.0));
            float _35986;
            if (inv_view_matrix[2].y > 0.5)
            {
                _35986 = 1.0 - abs((2.0 * fract((m_wp.y * (*spvDescriptorSet1.scene_data_block).data.projection_matrix[0].x) * 0.25)) - 1.0);
            }
            else
            {
                _35986 = fast::clamp((dot(inv_view_matrix[3].xyz - m_wp, inv_view_matrix[2].xyz) * (*spvDescriptorSet1.scene_data_block).data.projection_matrix[0].x) * 0.5, 0.0, 1.0);
            }
            float m_bk_d = _35986;
            bake_output3 = float4(fast::clamp(m_tm_gully, 0.0, 1.0), fast::clamp(m_tm_till_k, 0.0, 1.0), m_bk_d, m_tm_cl_hz);
            bake_output4 = m_tm_disp_m;
        }
        if (true)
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
                    float3 _36078 = m_tm_gc_cover(param_283, param_284, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_tm_gc_far, spvDescriptorSet3.m_tm_gc_near);
                    float3 m_gc_type_col = param_284;
                    float3 m_gc_cov = _36078 * m_gc_hid;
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
                            float _36290;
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
                                    float _36304 = m_tm_gc_grain(param_290, param_291, param_292, param_293, param_294);
                                    m_tone = param_293;
                                    m_gn = param_294;
                                    _36290 = _36304;
                                }
                                else
                                {
                                    _36290 = 0.0;
                                }
                                float m_hit = _36290;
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
            float3 _36407 = m_grass_ground(param_295, param_296, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_crop_ground_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_crop_ground_plots, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_forest_floor_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet3.m_forest_scan_leaves, spvDescriptorSet3.m_forest_scan_needles, spvDescriptorSet3.m_forest_scan_moss, spvDescriptorSet3.m_grass_graze_map, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map, spvDescriptorSet3.m_grass_ground_litter, spvDescriptorSet3.m_grass_mow_map, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_grass_mow_state, spvDescriptorSet3.m_terrain_climate_map);
            m_albedo = mix(_36407, m_albedo, float3(m_tm_bare_g));
            if (m_tm_till_k > 0.0)
            {
                float3 _36418;
                if (m_tm_vt)
                {
                    _36418 = m_tm_turf_less;
                }
                else
                {
                    _36418 = m_alb[1];
                }
                m_albedo = mix(m_albedo, _36418, float3(m_tm_till_k));
            }
            float3 param_297 = m_wp;
            float3 param_298 = m_albedo;
            float3 param_299 = inv_view_matrix[3].xyz;
            m_albedo = mix(m_vegetation_far(param_297, param_298, param_299, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_vegetation_far_map), m_albedo, float3(m_tm_bare_g));
            float _36449;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_near_radius])[0u] > 0.0)
            {
                _36449 = fast::max(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_near_radius])[0u] - (*spvDescriptorSet3.material).m_tm_far_fade, 0.0);
            }
            else
            {
                _36449 = (*spvDescriptorSet3.material).m_tm_far_start;
            }
            float m_tm_fs = _36449;
            uint param_300 = 7u;
            bool _36467 = !sc_region_off(param_300, draw_call);
            bool _36476;
            if (_36467)
            {
                _36476 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect])[2u] > 0.0;
            }
            else
            {
                _36476 = _36467;
            }
            if (_36476)
            {
                float m_far_t = smoothstep(m_tm_fs, m_tm_fs + (*spvDescriptorSet3.material).m_tm_far_fade, length(m_wp - inv_view_matrix[3].xyz));
                float2 m_cuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_cover_rect].zw;
                bool _36508 = m_far_t > 0.0;
                bool _36514;
                if (_36508)
                {
                    _36514 = all(m_cuv >= float2(0.0));
                }
                else
                {
                    _36514 = _36508;
                }
                bool _36520;
                if (_36514)
                {
                    _36520 = all(m_cuv <= float2(1.0));
                }
                else
                {
                    _36520 = _36514;
                }
                if (_36520)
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
                    float _36637;
                    if (false)
                    {
                        _36637 = 0.5;
                    }
                    else
                    {
                        float3 param_303 = (m_wp * 2.5) + float3(13.0);
                        _36637 = mix(m_tm_vn(param_303), 0.5, smoothstep(0.100000001490116119384765625, 0.4000000059604644775390625, m_tm_hb_fp));
                    }
                    float m_tm_cv3 = _36637;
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
                float _36704;
                if (false)
                {
                    _36704 = 0.5;
                }
                else
                {
                    float3 param_305 = (m_wp * 6.0) + float3(11.0);
                    _36704 = m_tm_vn(param_305);
                }
                m_tm_exposed = fast::clamp(m_tm_exposed * (0.75 + (0.5 * _36704)), 0.0, 1.0);
                m_albedo = mix(m_albedo, m_tm_soil_1, float3(m_tm_exposed));
            }
            if (m_tm_gully > 0.0)
            {
                m_albedo = mix(m_albedo, m_tm_stand_bare * 0.7799999713897705078125, float3(m_tm_gully));
                m_rough = mix(m_rough, m_rough * 0.85000002384185791015625, m_tm_gully);
            }
            uint param_306 = 5u;
            bool _36741 = !sc_region_off(param_306, draw_call);
            bool _36749;
            if (_36741)
            {
                _36749 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect])[2u] > 0.0;
            }
            else
            {
                _36749 = _36741;
            }
            if (_36749)
            {
                float2 m_suv_1 = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_stand_rect].zw;
                bool _36769 = all(m_suv_1 > float2(0.0));
                bool _36775;
                if (_36769)
                {
                    _36775 = all(m_suv_1 < float2(1.0));
                }
                else
                {
                    _36775 = _36769;
                }
                if (_36775)
                {
                    float4 m_st = spvDescriptorSet3.m_terrain_stand_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_suv_1, level(0.0));
                    float2 m_sedge = fast::min(m_suv_1, float2(1.0) - m_suv_1);
                    float m_sfade = smoothstep(0.0, 0.0599999986588954925537109375, fast::min(m_sedge.x, m_sedge.y));
                    float m_sground = (((1.0 - m_w[0]) * (1.0 - m_w[4])) * smoothstep(0.550000011920928955078125, 0.800000011920928955078125, m_tm_macro_n.y)) * m_sfade;
                    bool _36826;
                    if (false)
                    {
                        bool _36818 = (m_st.x > 0.0) && (m_sground > 0.0);
                        bool _36825;
                        if (!_36818)
                        {
                            _36825 = m_st.y > 0.0;
                        }
                        else
                        {
                            _36825 = _36818;
                        }
                        _36826 = _36825;
                    }
                    else
                    {
                        _36826 = false;
                    }
                    if (_36826)
                    {
                        needs_full_hit_unused = true;
                    }
                    bool _36834;
                    if (false)
                    {
                        _36834 = m_st.x > 0.0;
                    }
                    else
                    {
                        _36834 = false;
                    }
                    if (_36834 && (m_sground > 0.0))
                    {
                        float m_tr = smoothstep(0.12999999523162841796875, 0.62999999523162841796875, m_st.x) * m_sground;
                        float m_tdamp = 0.1599999964237213134765625 * smoothstep(0.5, 0.89999997615814208984375, m_st.x);
                        m_albedo = mix(m_albedo, mix(m_tm_stand_bare, float3(0.085000000894069671630859375, 0.061999998986721038818359375, 0.0419999994337558746337890625), float3(0.64999997615814208984375)) * mix(1.0, 0.62000000476837158203125, m_tdamp), float3(m_tr));
                        m_rough = mix(m_rough, m_rough * mix(0.89999997615814208984375, 0.699999988079071044921875, m_tdamp), m_tr);
                        m_sn = fast::normalize(mix(m_sn, m_tm_macro_n, float3(0.550000011920928955078125 * m_tr)));
                    }
                    bool _36881;
                    if (true)
                    {
                        _36881 = m_st.x > 0.0;
                    }
                    else
                    {
                        _36881 = true;
                    }
                    if (_36881 && (m_sground > 0.0))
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
                        float _37137;
                        if (m_tgrit > 0.7200000286102294921875)
                        {
                            _37137 = 1.35000002384185791015625;
                        }
                        else
                        {
                            _37137 = (m_tgrit < 0.25) ? 0.699999988079071044921875 : 1.0;
                        }
                        m_albedo *= mix(1.0, _37137, 0.699999988079071044921875 * m_tgr);
                    }
                    float _37151;
                    if (false)
                    {
                        _37151 = 0.0;
                    }
                    else
                    {
                        float3 param_317 = m_wp;
                        float param_318 = m_st.w;
                        float2 param_319 = m_suv_1;
                        float param_320 = m_tm_macro_n.y;
                        _37151 = m_tm_turned_cover(param_317, param_318, param_319, param_320);
                    }
                    float m_turned = _37151;
                    float m_tscan = (0.0 * smoothstep(0.0, 0.300000011920928955078125, m_st.w)) * fast::clamp((m_w[2] + m_w[3]) / fast::max((((m_w[0] + m_w[1]) + m_w[2]) + m_w[3]) + m_w[4], 0.001000000047497451305389404296875), 0.0, 1.0);
                    bool _37200;
                    if (false)
                    {
                        _37200 = m_st.y > 0.0;
                    }
                    else
                    {
                        _37200 = false;
                    }
                    bool _37207;
                    if (_37200)
                    {
                        _37207 = fast::max(m_sground, m_turned) > 0.0;
                    }
                    else
                    {
                        _37207 = _37200;
                    }
                    if (_37207)
                    {
                        float _37214;
                        if (m_st.w > 0.0)
                        {
                            _37214 = m_turned;
                        }
                        else
                        {
                            _37214 = (smoothstep(0.180000007152557373046875, 0.63999998569488525390625, 0.5 * (0.60000002384185791015625 + (0.5 * m_st.y))) * smoothstep(0.0, 0.25, m_st.y)) * m_sground;
                        }
                        float m_rt = _37214;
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
                    bool _37299;
                    if (true)
                    {
                        _37299 = m_st.y > 0.0;
                    }
                    else
                    {
                        _37299 = true;
                    }
                    bool _37306;
                    if (_37299)
                    {
                        _37306 = fast::max(m_sground, m_turned) > 0.0;
                    }
                    else
                    {
                        _37306 = _37299;
                    }
                    if (_37306)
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
            bool _37528 = !sc_region_off(param_336, draw_call);
            bool _37537;
            if (_37528)
            {
                _37537 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect])[2u] > 0.0;
            }
            else
            {
                _37537 = _37528;
            }
            if (_37537)
            {
                float2 m_fuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect].zw;
                bool _37557 = all(m_fuv >= float2(0.0));
                bool _37563;
                if (_37557)
                {
                    _37563 = all(m_fuv <= float2(1.0));
                }
                else
                {
                    _37563 = _37557;
                }
                if (_37563)
                {
                    float3 m_fr = spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_fuv, level(0.0)).xyz;
                    float2 m_fe = fast::min(m_fuv, float2(1.0) - m_fuv);
                    float m_fg = (m_fr.x * smoothstep(0.0, 0.1500000059604644775390625, fast::min(m_fe.x, m_fe.y))) * smoothstep(0.64999997615814208984375, 0.85000002384185791015625, m_wn.y);
                    if (m_fg > 0.0)
                    {
                        float m_fdx = 3.0 / float(int2(spvDescriptorSet3.m_terrain_frost_map.get_width(), spvDescriptorSet3.m_terrain_frost_map.get_height()).x);
                        float2 _37608;
                        if (false)
                        {
                            _37608 = float2(0.0);
                        }
                        else
                        {
                            _37608 = float2(spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv + float2(m_fdx, 0.0)), level(0.0)).z - spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv - float2(m_fdx, 0.0)), level(0.0)).z, spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv + float2(0.0, m_fdx)), level(0.0)).z - spvDescriptorSet3.m_terrain_frost_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, (m_fuv - float2(0.0, m_fdx)), level(0.0)).z);
                        }
                        float2 m_fdh = _37608;
                        m_fdh *= (0.300000011920928955078125 / ((2.0 * m_fdx) * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_frost_rect])[2u]));
                        m_sn = fast::normalize(m_sn - (float3(m_fdh.x, 0.0, m_fdh.y) * smoothstep(0.0, 0.1500000059604644775390625, fast::min(m_fe.x, m_fe.y))));
                        float _37678;
                        if (false)
                        {
                            _37678 = 0.5;
                        }
                        else
                        {
                            float3 param_337 = (m_wp * 2.2999999523162841796875) + float3(61.0);
                            _37678 = m_tm_vn(param_337);
                        }
                        float m_fn = _37678;
                        float _37690;
                        if (false)
                        {
                            _37690 = 0.660000026226043701171875;
                        }
                        else
                        {
                            float3 param_338 = (m_wp * 0.89999997615814208984375) + float3(23.0);
                            _37690 = m_tm_vn(param_338);
                        }
                        float m_fm = _37690;
                        float m_centre = (1.0 - smoothstep(0.0500000007450580596923828125, 0.64999997615814208984375, m_fr.y + (0.20000000298023223876953125 * (m_fn - 0.5)))) * m_fg;
                        float m_border = smoothstep(0.3499999940395355224609375, 0.949999988079071044921875, m_fr.y) * m_fg;
                        float _37719;
                        if (false)
                        {
                            _37719 = 0.5;
                        }
                        else
                        {
                            float3 param_339 = (m_wp * 19.0) + float3(7.0);
                            _37719 = m_tm_vn(param_339);
                        }
                        float m_grain = _37719;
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
            bool _37780 = !sc_region_off(param_340, draw_call);
            bool _37789;
            if (_37780)
            {
                _37789 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect])[2u] > 0.0;
            }
            else
            {
                _37789 = _37780;
            }
            if (_37789)
            {
                float2 m_kuv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_contact_rect].zw;
                bool _37809 = all(m_kuv >= float2(0.0));
                bool _37815;
                if (_37809)
                {
                    _37815 = all(m_kuv <= float2(1.0));
                }
                else
                {
                    _37815 = _37809;
                }
                if (_37815)
                {
                    float2 m_k_1 = spvDescriptorSet3.m_rock_contact_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, m_kuv, level(0.0)).xy;
                    if (fast::max(m_k_1.x, m_k_1.y) > 0.0)
                    {
                        float _37835;
                        if (false)
                        {
                            _37835 = 0.5;
                        }
                        else
                        {
                            float3 param_341 = (m_wp * 3.099999904632568359375) + float3(17.0);
                            _37835 = m_tm_vn(param_341);
                        }
                        float m_kn = _37835;
                        float m_soft = smoothstep(0.5, 0.85000002384185791015625, m_wn.y);
                        float m_damp = smoothstep(0.0, 0.800000011920928955078125, m_k_1.x * (0.800000011920928955078125 + (0.4000000059604644775390625 * m_kn))) * m_soft;
                        float _37863;
                        if (false)
                        {
                            _37863 = 0.5;
                        }
                        else
                        {
                            float3 param_342 = (m_wp * 7.30000019073486328125) + float3(5.0);
                            _37863 = m_tm_vn(param_342);
                        }
                        float m_fines = smoothstep(0.1500000059604644775390625, 0.85000002384185791015625, m_k_1.y * (0.699999988079071044921875 + (0.60000002384185791015625 * _37863))) * m_soft;
                        float _37882;
                        if (false)
                        {
                            _37882 = 0.5;
                        }
                        else
                        {
                            float3 param_343 = (m_wp * 38.0) + float3(3.0);
                            _37882 = m_tm_vn(param_343);
                        }
                        float m_grit = _37882;
                        float _37899;
                        if (m_grit > 0.7400000095367431640625)
                        {
                            _37899 = 1.5;
                        }
                        else
                        {
                            _37899 = (m_grit < 0.2199999988079071044921875) ? 0.64999997615814208984375 : 1.0;
                        }
                        float3 m_fcol = (m_albedo * float3(0.7200000286102294921875, 0.62000000476837158203125, 0.4799999892711639404296875)) * _37899;
                        m_albedo = mix(m_albedo, m_fcol, float3(m_fines));
                        m_albedo *= mix(1.0, 0.4199999868869781494140625, m_damp);
                        m_rough = mix(m_rough, m_rough * 0.75, m_damp);
                    }
                }
            }
            uint param_344 = 7u;
            bool _37924 = !sc_region_off(param_344, draw_call);
            bool _37932;
            if (_37924)
            {
                _37932 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect])[2u] > 0.0;
            }
            else
            {
                _37932 = _37924;
            }
            if (_37932)
            {
                float2 m_fuv_1 = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_rock_far_cover_rect].zw;
                bool _37952 = all(m_fuv_1 >= float2(0.0));
                bool _37958;
                if (_37952)
                {
                    _37958 = all(m_fuv_1 <= float2(1.0));
                }
                else
                {
                    _37958 = _37952;
                }
                if (_37958)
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
            bool _38051 = m_w[4] > 0.0;
            bool _38065;
            if (_38051)
            {
                _38065 = ((m_wp.y - (*spvDescriptorSet3.material).m_tm_sea_level) - ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_sea_tide])[0u]) < 0.89999997615814208984375;
            }
            else
            {
                _38065 = _38051;
            }
            if (_38065)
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
            m_ground_mud_prepare(param_347, param_348, param_349, param_350, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_mud_height, spvDescriptorSet3.m_ground_sand_scan_height, spvDescriptorSet3.m_ground_beach_scan_height);
            float4 m_ground_d = param_348;
            float4 m_ground_h4 = param_349;
            float4 m_ground_mud = param_350;
            float _38129;
            if (m_ground_d.w < 0.0)
            {
                _38129 = 1.0;
            }
            else
            {
                _38129 = m_ground_d.w;
            }
            float4 param_351 = m_ground_mud;
            float2 param_352 = float2(m_ground_d.z, _38129);
            float2 param_353 = m_ground_mud_rim(param_351);
            float2 m_gd = m_ground_mud_rim_tint(param_352, param_353);
            m_albedo *= m_gd.x;
            m_rough = fast::clamp(m_rough * m_gd.y, 0.0, 1.0);
            float2 param_354 = m_wp.xz;
            float param_355 = m_ground_d.x;
            float param_356 = m_wn.y;
            float param_357 = m_ground_mud.x;
            m_albedo = fast::min(m_albedo * m_ground_mud_subsoil(param_354, param_355, param_356, param_357), float3(0.89999997615814208984375));
            float3 _38173;
            if (m_ground_mud.x > 0.0)
            {
                float2 param_358 = m_wp.xz;
                float4 param_359 = m_ground_d;
                float4 param_360 = m_ground_h4;
                float param_361 = m_sn.y;
                float param_362 = length(m_tm_dpx);
                _38173 = m_ground_tyre_smear(param_358, param_359, param_360, param_361, param_362, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            }
            else
            {
                _38173 = float3(0.0, 0.0, 1.0);
            }
            float3 m_gts = _38173;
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
            float3 _38233 = m_ground_ripple_far_slope(param_363, param_364, param_365, param_366, param_367, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_ripple_map, spvDescriptorSet3.m_ground_ripple_far);
            float3 m_gr_sort = param_367;
            float3 m_gr_far = _38233;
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
                float2 _38281 = m_ground_rain_pits(param_369, param_370, param_371, param_372, param_373);
                float m_gpt = param_373;
                float2 m_gps = _38281;
                m_albedo *= m_gpt;
                m_sn = fast::normalize(m_sn - float3(m_gps.x, 0.0, m_gps.y));
            }
            float m_metallic = 0.0;
            float m_specular = 0.5 * m_tm_gc_spec;
            float3 param_374 = m_wp;
            float param_375 = m_specular;
            float _38302 = m_grass_ground_specular(param_374, param_375, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_crop_ground_map, spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_crop_ground_plots, spvDescriptorSet1.SAMPLER_NEAREST_REPEAT, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map);
            m_specular = mix(_38302, m_specular, m_tm_bare_g);
            m_specular = mix(m_specular, mix(0.5, 0.100000001490116119384765625, m_tm_far_cover), m_tm_far_t);
            m_specular = mix(m_specular, 0.5 * m_tm_gc_spec, m_tm_exposed);
            float3 param_376 = m_wp;
            float m_gwd = m_ground_deform_water(param_376, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_ground_deform_near_map);
            if (m_gwd > 0.0)
            {
                float _38329;
                if (m_ground_mud.y > m_gwd)
                {
                    _38329 = 1.0 - smoothstep(0.0, 0.006000000052154064178466796875, m_ground_mud.y - m_gwd);
                }
                else
                {
                    _38329 = 0.0;
                }
                float m_gring = _38329;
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
                float2 _38457 = m_ground_adhesion_warts(param_390, param_391, param_392, param_393, param_394);
                float m_gcap = param_394;
                float2 m_gas = _38457;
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
                float _38564 = m_weather_salt_bloom_apply(param_403, param_404, param_405, param_406, param_407, param_408, param_409);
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
            float _38607 = m_weather_frost_apply(param_417, param_418, param_419, param_420);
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
                float _38637 = m_weather_rime_apply(param_422, param_423, param_424, param_425, param_426);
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
                bool _38667 = (*spvDescriptorSet3.material).m_tm_snow > 0.0;
                bool _38673;
                if (_38667)
                {
                    float3 param_432 = m_wp;
                    _38673 = m_tm_snow_here(param_432, draw_call, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_snow_catch_map);
                }
                else
                {
                    _38673 = _38667;
                }
                if (_38673)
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
                        float3 _38709;
                        if (false)
                        {
                            _38709 = float3(0.0, m_tm_snow_cn_y, 0.0);
                        }
                        else
                        {
                            _38709 = m_tm_cn;
                        }
                        float3 m_snow_cn = _38709;
                        float3 _38718;
                        if (false)
                        {
                            uint param_434 = m_tm_snow_ng.x;
                            _38718 = m_tm_oct_unpack(param_434);
                        }
                        else
                        {
                            _38718 = m_tm_pn;
                        }
                        float3 m_snow_mesh_n = _38718;
                        float3 m_snow_face = (m_snow_mesh_n.y < m_snow_cn.y) ? m_snow_mesh_n : m_snow_cn;
                        float m_snow_slab = m_tm_rock_b * smoothstep(0.800000011920928955078125, 0.920000016689300537109375, m_snow_cn.y);
                        float3 m_snow_n = fast::normalize(mix(m_sn, m_wn, float3(0.75 * fast::max(m_tm_bare_g, m_snow_slab))));
                        float3 _38754;
                        if (false)
                        {
                            uint param_435 = m_tm_snow_ng.y;
                            _38754 = m_tm_oct_unpack(param_435);
                        }
                        else
                        {
                            _38754 = m_tm_cn;
                        }
                        float3 m_snow_hf = _38754;
                        bool _38770;
                        if (true)
                        {
                            _38770 = dot(in.m_tm_proj_n, in.m_tm_proj_n) > 0.25;
                        }
                        else
                        {
                            _38770 = true;
                        }
                        if (_38770)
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
            float _38892;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] > 0.0)
            {
                _38892 = fast::min((*spvDescriptorSet3.material).m_tm_canopy_fade, 0.5 * ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u]);
            }
            else
            {
                _38892 = (*spvDescriptorSet3.material).m_tm_canopy_fade;
            }
            float m_cn_fade = _38892;
            float _38914;
            if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] > 0.0)
            {
                _38914 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_vegetation_tree_reach])[0u] - m_cn_fade;
            }
            else
            {
                _38914 = (*spvDescriptorSet3.material).m_tm_canopy_start;
            }
            float m_cn_start = _38914;
            uint param_453 = 7u;
            bool _38930 = !sc_region_off(param_453, draw_call);
            bool _38939;
            if (_38930)
            {
                _38939 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect])[2u] > 0.0;
            }
            else
            {
                _38939 = _38930;
            }
            if (_38939)
            {
                float m_cn_t = smoothstep(m_cn_start, m_cn_start + m_cn_fade, length(m_wp - inv_view_matrix[3].xyz));
                float2 m_cn_uv = (m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_canopy_rect].zw;
                bool _38970 = m_cn_t > 0.0;
                bool _38976;
                if (_38970)
                {
                    _38976 = all(m_cn_uv >= float2(0.0));
                }
                else
                {
                    _38976 = _38970;
                }
                bool _38982;
                if (_38976)
                {
                    _38982 = all(m_cn_uv <= float2(1.0));
                }
                else
                {
                    _38982 = _38976;
                }
                if (_38982)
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
            bool _39171 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_size])[2u] > 0.0;
            bool _39185;
            if (_39171)
            {
                bool _39176 = (*spvDescriptorSet3.material).m_tm_far_shadow_start > 0.0;
                bool _39184;
                if (!_39176)
                {
                    _39184 = (*spvDescriptorSet3.material).m_tm_sky_occlusion > 0.0;
                }
                else
                {
                    _39184 = _39176;
                }
                _39185 = _39184;
            }
            else
            {
                _39185 = _39171;
            }
            if (_39185)
            {
                float3 m_fs_l = sun_direction((*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights));
                float m_fs_run = length(m_fs_l.xz);
                float m_fs_dist = length(m_wp - inv_view_matrix[3].xyz);
                float _39205;
                if ((*spvDescriptorSet3.material).m_tm_far_shadow_start > 0.0)
                {
                    _39205 = smoothstep((*spvDescriptorSet3.material).m_tm_far_shadow_start, 2.0 * (*spvDescriptorSet3.material).m_tm_far_shadow_start, m_fs_dist);
                }
                else
                {
                    _39205 = 0.0;
                }
                float m_fs_fade = _39205;
                bool _39218 = m_fs_run > 9.9999997473787516355514526367188e-05;
                bool _39225;
                if (_39218)
                {
                    _39225 = dot(m_fs_l, m_fs_l) > 0.5;
                }
                else
                {
                    _39225 = _39218;
                }
                if (_39225)
                {
                    float2 m_fs_d = (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_frame].xy;
                    float2 m_fs_st = float2(dot(m_wp.xz, m_fs_d), dot(m_wp.xz, float2(-m_fs_d.y, m_fs_d.x))) - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_frame].zw;
                    float2 m_fs_uv = m_fs_st / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sun_horizon_size].xy;
                    bool _39266 = all(m_fs_uv >= float2(0.0));
                    bool _39272;
                    if (_39266)
                    {
                        _39272 = all(m_fs_uv <= float2(1.0));
                    }
                    else
                    {
                        _39272 = _39266;
                    }
                    if (_39272)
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
            bool _39434 = ((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect])[2u] > 0.0;
            bool _39440;
            if (_39434)
            {
                _39440 = (*spvDescriptorSet3.material).m_tm_sky_occlusion > 0.0;
            }
            else
            {
                _39440 = _39434;
            }
            if (_39440)
            {
                float2 m_sky_size = float2(int3(spvDescriptorSet3.m_terrain_sky_map.get_width(), spvDescriptorSet3.m_terrain_sky_map.get_height(), spvDescriptorSet3.m_terrain_sky_map.get_array_size()).xy);
                float2 m_sky_g = fast::clamp((m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect].xy) / (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_rect].zw, float2(0.0), float2(1.0));
                float2 m_sky_uv = ((m_sky_g * (m_sky_size - float2(1.0))) + float2(0.5)) / m_sky_size;
                float3 _39487 = float3(m_sky_uv, 0.0);
                float4 m_sky_a = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _39487.xy, uint(rint(_39487.z)), level(0.0));
                float3 _39496 = float3(m_sky_uv, 1.0);
                float4 m_sky_b = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _39496.xy, uint(rint(_39496.z)), level(0.0));
                float3 _39505 = float3(m_sky_uv, 2.0);
                float m_sky_c = spvDescriptorSet3.m_terrain_sky_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _39505.xy, uint(rint(_39505.z)), level(0.0)).x;
                if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect])[2u] > 0.0)
                {
                    float2 m_sky_in = m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect].xy;
                    float2 m_sky_edge = fast::min(m_sky_in, (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_rect].zw - m_sky_in);
                    float m_sky_w = fast::clamp(fast::min(m_sky_edge.x, m_sky_edge.y) / 500.0, 0.0, 1.0);
                    if (m_sky_w > 0.0)
                    {
                        float2 m_sky_nuv = (((m_wp.xz - (*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid].xy) / float2(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid])[2u])) + float2(0.5)) / float2(((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_terrain_sky_near_grid])[3u]);
                        float3 _39579 = float3(m_sky_nuv, 0.0);
                        m_sky_a = mix(m_sky_a, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _39579.xy, uint(rint(_39579.z)), level(0.0)), float4(m_sky_w));
                        float3 _39591 = float3(m_sky_nuv, 1.0);
                        m_sky_b = mix(m_sky_b, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _39591.xy, uint(rint(_39591.z)), level(0.0)), float4(m_sky_w));
                        float3 _39603 = float3(m_sky_nuv, 2.0);
                        m_sky_c = mix(m_sky_c, spvDescriptorSet3.m_terrain_sky_near_map.sample(spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, _39603.xy, uint(rint(_39603.z)), level(0.0)).x, m_sky_w);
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
                float3 _39726;
                if (dot(m_ground_rho, float3(1.0)) > 0.0)
                {
                    _39726 = m_ground_rho;
                }
                else
                {
                    _39726 = m_albedo * (1.0 - m_metallic);
                }
                m_ground_rho = _39726;
                m_ground_rho = mix(m_ground_rho, float3(m_ground_snow.y), float3(m_ground_snow.x));
                ground_bounce = float4((m_ground_rho * m_sky_level) / (float3(1.0) - (m_ground_rho * (1.0 - m_sky_level))), (1.0 - (m_sky_half * m_sky_open)) * (*spvDescriptorSet3.material).m_tm_sky_occlusion);
            }
            float3 param_470 = m_wp;
            float m_sward_ao = mix(m_grass_ground_ao(param_470, draw_call, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet1.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_grass_ground_map), 1.0, m_tm_bare_g);
            ao_highp *= m_sward_ao;
            float4 _39775 = ground_bounce;
            float3 _39777 = _39775.xyz * m_sward_ao;
            ground_bounce.x = _39777.x;
            ground_bounce.y = _39777.y;
            ground_bounce.z = _39777.z;
            float _39785;
            if (false)
            {
                _39785 = 0.0;
            }
            else
            {
                _39785 = ((m_tm_sand_b * m_tm_gc_spec) * m_tm_sand_dry) * (1.0 - step(0.5, m_snow));
            }
            float m_sg_1 = _39785;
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
                        bool _39849 = m_coat > 0.0;
                        bool _39865;
                        if (_39849)
                        {
                            int3 param_477 = int3(floor(m_wp / float3(0.0005000000237487256526947021484375)));
                            uint param_478 = 3u;
                            _39865 = (float(m_tm_sg_hash(param_477, param_478) & 65535u) / 65536.0) < m_coat;
                        }
                        else
                        {
                            _39865 = _39849;
                        }
                        if (_39865)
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
                        float _39913;
                        if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
                        {
                            _39913 = m_sg_pix;
                        }
                        else
                        {
                            _39913 = length(vertex0) * m_sg_pix;
                        }
                        float m_sg_fp_1 = _39913;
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
                float _40076;
                if ((*spvDescriptorSet1.scene_data_block).data.projection_matrix[3].w != 0.0)
                {
                    _40076 = m_snow_pix;
                }
                else
                {
                    _40076 = fast::max(length(vertex0) * m_snow_pix, m_tm_lod_fp);
                }
                float m_snow_fp = _40076;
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
    uint2 fb_rate = uint2(fast::max(round(abs(float2(dfdx(gl_FragCoord.x), dfdy(gl_FragCoord.y)))), float2(1.0)));
    if (sc_page_feedback(draw_call) && any(page_feedback != uint2(0u)))
    {
        uint2 fb_px = uint2(gl_FragCoord.xy);
        uint2 fb_size = uint2((*spvDescriptorSet1.scene_data_block).data.viewport_size);
        uint fb_shift = ((fb_size.x * fb_size.y) > 2073600u) ? 3u : 2u;
        uint fb_mask = (1u << fb_shift) - 1u;
        uint2 fb_cell = fb_px >> uint2(fb_shift);
        uint fb_pick = (((((*spvDescriptorSet1.scene_data_block).data.frame_number / 8u) * 7u) + (fb_cell.x * 5u)) + (fb_cell.y * 3u)) & ((1u << (2u * fb_shift)) - 1u);
        uint2 fb_target = (fb_cell << uint2(fb_shift)) + uint2(fb_pick & fb_mask, fb_pick >> fb_shift);
        if (all((fb_target / fb_rate) == (fb_px / fb_rate)))
        {
            uint fb_i = (fb_cell.y * ((fb_size.x + fb_mask) >> fb_shift)) + fb_cell.x;
            if (fb_i < 129600u)
            {
                uint fb_depth = as_type<uint>(fast::max(gl_FragCoord.z, 0.0));
                uint _40327 = atomic_fetch_max_explicit((device atomic_uint*)&(*spvDescriptorSet1.page_feedback_buffer).data[259200u + fb_i], fb_depth, memory_order_relaxed);
                if (_40327 <= fb_depth)
                {
                    (*spvDescriptorSet1.page_feedback_buffer).data[2u * fb_i] = page_feedback.x;
                    (*spvDescriptorSet1.page_feedback_buffer).data[(2u * fb_i) + 1u] = page_feedback.y;
                }
            }
        }
    }
    half3 _40344 = normal_map;
    half2 _40348 = (_40344.xy * half(2.0)) - half2(half(1.0));
    normal_map.x = _40348.x;
    normal_map.y = _40348.y;
    normal_map.z = sqrt(max(half(0.0), half(1.0) - dot(normal_map.xy, normal_map.xy)));
    normal = normalize(mix(normal, ((tangent * normal_map.x) + (binormal * normal_map.y)) + (normal * normal_map.z), half3(normal_map_depth)));
    bool _40382 = !sc_disable_fog(draw_call);
    bool _40389;
    if (_40382)
    {
        _40389 = ((*spvDescriptorSet1.scene_data_block).data.flags & 16u) != 0u;
    }
    else
    {
        _40389 = _40382;
    }
    if (_40389)
    {
        float3 param_500 = vertex0;
        fog = fog_process(param_500, draw_call, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.directional_lights), spvDescriptorSet1.radiance_octmap, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
    }
    if (sc_use_volumetric_fog(draw_call))
    {
        float2 fog_uv = screen_uv;
        float2 param_501 = fog_uv;
        float param_502 = -vertex0.z;
        float4 volumetric_fog = volumetric_fog_process(param_501, param_502, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, gl_FragCoord, spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet1.volumetric_fog_noise);
        float4 fixed_fog = float4(float3(fog.xyz) * float(fog.w), 1.0 - float(fog.w));
        float4 res;
        if (((*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling & 256u) != 0u)
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _40445 = mix(volumetric_fog.xyz, fixed_fog.xyz, float3(volumetric_fog.w));
            res.x = _40445.x;
            res.y = _40445.y;
            res.z = _40445.z;
        }
        else
        {
            res.w = fixed_fog.w * volumetric_fog.w;
            float3 _40466 = (fixed_fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
            res.x = _40466.x;
            res.y = _40466.y;
            res.z = _40466.z;
        }
        float opacity = 1.0 - res.w;
        float3 _40479;
        if (opacity > 9.9999997473787516355514526367188e-05)
        {
            _40479 = res.xyz / float3(opacity);
        }
        else
        {
            _40479 = float3(0.0);
        }
        fog = half4(half3(_40479), half(opacity));
    }
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint param_503 = 8u;
    uint decal_count = sc_decals(param_503, draw_call);
    uint2 decal_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].decals;
    uint _40523;
    float _40580;
    float _40594;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint i = 0u; i < decal_count; i++)
    {
        if (i > 3u)
        {
            _40523 = (decal_indices.y >> ((i - 4u) * 8u)) & 255u;
        }
        else
        {
            _40523 = (decal_indices.x >> (i * 8u)) & 255u;
        }
        uint decal_index = _40523;
        if (decal_index == 255u)
        {
            break;
        }
        float3 uv_local = ((*spvDescriptorSet0.decals).data[decal_index].xform * float4(vertex0, 1.0)).xyz;
        bool _40565 = any(uv_local < float3(0.0, -1.0, 0.0));
        bool _40572;
        if (!_40565)
        {
            _40572 = any(uv_local > float3(1.0));
        }
        else
        {
            _40572 = _40565;
        }
        if (_40572)
        {
            continue;
        }
        if (uv_local.y > 0.0)
        {
            _40580 = uv_local.y;
        }
        else
        {
            _40580 = -uv_local.y;
        }
        if (uv_local.y > 0.0)
        {
            _40594 = (*spvDescriptorSet0.decals).data[decal_index].upper_fade;
        }
        else
        {
            _40594 = (*spvDescriptorSet0.decals).data[decal_index].lower_fade;
        }
        float fade = powr(1.0 - _40580, _40594);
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
                float3 _40787 = decal_normal;
                float2 _40792 = (_40787.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                decal_normal.x = _40792.x;
                decal_normal.y = _40792.y;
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
    half3 indirect_normal = normal;
    float3 param_504 = float3(dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1], float4(vertex0, 1.0)), dot((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2], float4(vertex0, 1.0)));
    float3 param_505 = float3((*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[0].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[1].w, (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix[2].w);
    float sky_light_clouds = cloud_sky_light(param_504, param_505, (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP);
    if (sc_scene_use_reflection_cubemap(draw_call))
    {
        half3 ref_vec = reflect(-view, indirect_normal);
        ref_vec = mix(ref_vec, indirect_normal, half3(roughness * roughness));
        half horizon = min(half(1.0) + dot(ref_vec, indirect_normal), half(1.0));
        ref_vec = half3((*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(ref_vec));
        float lod = float(sqrt(roughness)) * 7.0;
        float3 param_506 = float3(ref_vec);
        float2 param_507 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_506, param_507);
        float3 sky_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(lod)).xyz;
        indirect_specular_light = half3(fast::min(sky_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
        indirect_specular_light *= (horizon * horizon);
    }
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 1u) != 0u)
    {
        ambient_light = half3((*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.xyz);
        if (sc_scene_use_ambient_cubemap(draw_call))
        {
            float3 ambient_dir = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(indirect_normal);
            float roughness_lod = 7.0;
            float3 param_508 = ambient_dir;
            float2 param_509 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
            float2 ambient_uv = vec3_to_oct_with_border(param_508, param_509);
            float3 octmap_ambient = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ambient_uv, level(roughness_lod)).xyz;
            half3 sky_ambient = half3(fast::min(octmap_ambient * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
            ambient_light = mix(ambient_light, sky_ambient, half3(half((*spvDescriptorSet1.scene_data_block).data.ambient_color_sky_mix)));
        }
    }
    half3 ground_light = half3(half(0.0));
    half ground_ao = half(1.0);
    half ground_share = half(0.0);
    ambient_light *= half(sky_visibility);
    ground_share = half(1.0);
    if (ground_bounce.w > 0.0)
    {
        uint param_510 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        float3 param_511 = ground_bounce.xyz;
        float param_512 = ground_sun;
        float3 param_513 = vertex0;
        uint param_514 = sc_directional_lights(param_510, draw_call);
        bool param_515 = sc_scene_use_ambient_cubemap(draw_call);
        float param_516 = ((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w;
        ground_light = half3(fast::min(ground_radiance(param_511, param_512, param_513, param_514, param_515, param_516, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet1.radiance_octmap, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), float3(8188.0)));
    }
    half3 cc_specular_light = half3(half(0.0));
    half3 cc_ref_vec = half3(half(0.0));
    if (sc_scene_use_reflection_cubemap(draw_call))
    {
        cc_ref_vec = reflect(-view, geo_normal);
        cc_ref_vec = mix(cc_ref_vec, geo_normal, half3(mix(half(0.00099945068359375), half(0.0999755859375), clearcoat_roughness)));
        half3 cc_radiance_ref_vec = half3((*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform * float3(cc_ref_vec));
        float roughness_lod_1 = sqrt(mix(0.001000000047497451305389404296875, 0.100000001490116119384765625, float(clearcoat_roughness))) * 7.0;
        float3 param_517 = float3(cc_radiance_ref_vec);
        float2 param_518 = float2((*spvDescriptorSet1.scene_data_block).data.radiance_border_size, 1.0 - ((*spvDescriptorSet1.scene_data_block).data.radiance_border_size * 2.0));
        float2 ref_uv_1 = vec3_to_oct_with_border(param_517, param_518);
        float3 clearcoat_light = spvDescriptorSet1.radiance_octmap.sample(spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv_1, level(roughness_lod_1)).xyz;
        cc_specular_light += half3(fast::min(clearcoat_light * (((1.0 * (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization) * sky_light_clouds) * (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy.w), float3(8188.0)));
    }
    if (sc_use_sdfgi(draw_call))
    {
        float3 cam_pos = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * vertex0;
        float3 cam_normal = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * float3(indirect_normal);
        float3 cam_reflection = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * reflect(-float3(view), float3(indirect_normal));
        cam_pos.y *= (*spvDescriptorSet0.sdfgi).y_mult;
        cam_normal.y *= (*spvDescriptorSet0.sdfgi).y_mult;
        cam_normal = fast::normalize(cam_normal);
        cam_reflection.y *= (*spvDescriptorSet0.sdfgi).y_mult;
        cam_reflection = fast::normalize(cam_reflection);
        uint cascade = 4294967295u;
        float3 cascade_pos;
        for (uint i_1 = 0u; i_1 < (*spvDescriptorSet0.sdfgi).max_cascades; i_1++)
        {
            cascade_pos = (cam_pos - float3((*spvDescriptorSet0.sdfgi).cascades[i_1].position)) * (*spvDescriptorSet0.sdfgi).cascades[i_1].to_probe;
            bool _41392 = any(cascade_pos < float3(0.0));
            bool _41401;
            if (!_41392)
            {
                _41401 = any(cascade_pos >= float3((*spvDescriptorSet0.sdfgi).cascade_probe_size));
            }
            else
            {
                _41401 = _41392;
            }
            if (_41401)
            {
                continue;
            }
            cascade = i_1;
            break;
        }
        if (cascade < 8u)
        {
            ground_share = half(0.0);
            bool use_specular = true;
            uint param_519 = cascade;
            float3 param_520 = cascade_pos;
            float3 param_521 = cam_pos;
            float3 param_522 = cam_normal;
            float3 param_523 = cam_reflection;
            bool param_524 = use_specular;
            float param_525 = float(roughness);
            float3 param_526;
            float3 param_527;
            float param_528;
            sdfgi_process(param_519, param_520, param_521, param_522, param_523, param_524, param_525, param_526, param_527, param_528, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
            float3 diffuse = param_526;
            float3 specular_1 = param_527;
            float blend = param_528;
            diffuse *= (*spvDescriptorSet0.sdfgi).energy;
            specular_1 *= (*spvDescriptorSet0.sdfgi).energy;
            if (blend > 0.0)
            {
                if (cascade == ((*spvDescriptorSet0.sdfgi).max_cascades - 1u))
                {
                    diffuse = mix(diffuse, float3(ambient_light), float3(blend));
                    ground_share = half(blend);
                    specular_1 = mix(specular_1, float3(indirect_specular_light), float3(blend));
                }
                else
                {
                    cascade_pos = (cam_pos - float3((*spvDescriptorSet0.sdfgi).cascades[cascade + 1u].position)) * (*spvDescriptorSet0.sdfgi).cascades[cascade + 1u].to_probe;
                    uint param_529 = cascade + 1u;
                    float3 param_530 = cascade_pos;
                    float3 param_531 = cam_pos;
                    float3 param_532 = cam_normal;
                    float3 param_533 = cam_reflection;
                    bool param_534 = use_specular;
                    float param_535 = float(roughness);
                    float3 param_536;
                    float3 param_537;
                    float param_538;
                    sdfgi_process(param_529, param_530, param_531, param_532, param_533, param_534, param_535, param_536, param_537, param_538, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture);
                    float3 diffuse2 = param_536;
                    float3 specular2 = param_537;
                    float blend2 = param_538;
                    diffuse = mix(diffuse, diffuse2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                    specular_1 = mix(specular_1, specular2 * (*spvDescriptorSet0.sdfgi).energy, float3(blend));
                }
            }
            ambient_light = half3(diffuse);
            indirect_specular_light = half3(specular_1);
        }
    }
    if (sc_use_ssao(draw_call))
    {
        float2 param_539 = screen_uv;
        half ssao = half(spvDescriptorSet1.ao_buffer.sample(spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, multiview_uv(param_539, (*spvDescriptorSet1.scene_data_block))).x);
        ground_ao = ssao;
        ssao = half(fast::min(float(ssao) / fast::max(mix(1.0, sky_visibility, float(ground_share)), 0.001000000047497451305389404296875), 1.0));
        ao = min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, max(ao_light_affect, half((*spvDescriptorSet1.scene_data_block).data.ssao_light_affect)), half((*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect));
    }
    uint param_540 = 8u;
    uint reflection_probe_count = sc_reflection_probes(param_540, draw_call);
    if (reflection_probe_count > 0u)
    {
        half4 reflection_accum = half4(half(0.0));
        half4 ambient_accum = half4(half(0.0));
        half4 cc_reflection_accum = half4(half(0.0));
        half3 bent_normal = normal;
        half3 ref_vec_1 = normalize(reflect(-view, bent_normal));
        ref_vec_1 = mix(ref_vec_1, bent_normal, half3(((roughness * roughness) * roughness) * roughness));
        uint2 reflection_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].reflection_probes;
        uint _41616;
        for (uint i_2 = 0u; i_2 < reflection_probe_count; i_2++)
        {
            if (i_2 > 3u)
            {
                _41616 = (reflection_indices.y >> ((i_2 - 4u) * 8u)) & 255u;
            }
            else
            {
                _41616 = (reflection_indices.x >> (i_2 * 8u)) & 255u;
            }
            uint reflection_index = _41616;
            if (reflection_index == 255u)
            {
                break;
            }
            bool _41641 = reflection_accum.w >= half(1.0);
            bool _41647;
            if (_41641)
            {
                _41647 = cc_reflection_accum.w >= half(1.0);
            }
            else
            {
                _41647 = _41641;
            }
            bool _41653;
            if (_41647)
            {
                _41653 = ambient_accum.w >= half(1.0);
            }
            else
            {
                _41653 = _41647;
            }
            if (_41653)
            {
                break;
            }
            uint param_541 = reflection_index;
            float3 param_542 = vertex0;
            half3 param_543 = ref_vec_1;
            half3 param_544 = normal;
            half param_545 = roughness;
            half3 param_546 = ambient_light;
            half3 param_547 = cc_ref_vec;
            half param_548 = mix(half(0.00099945068359375), half(0.0999755859375), clearcoat_roughness);
            half4 param_549 = cc_reflection_accum;
            half4 param_550 = ambient_accum;
            half4 param_551 = reflection_accum;
            reflection_process(param_541, param_542, param_543, param_544, param_545, param_546, param_547, param_548, param_549, param_550, param_551, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas);
            cc_reflection_accum = param_549;
            ambient_accum = param_550;
            reflection_accum = param_551;
        }
        if (ambient_accum.w < half(1.0))
        {
            half _41693 = ambient_accum.w;
            half4 _41696 = ambient_accum;
            half3 _41698 = (ambient_light * (half(1.0) - _41693)) + _41696.xyz;
            ambient_accum.x = _41698.x;
            ambient_accum.y = _41698.y;
            ambient_accum.z = _41698.z;
        }
        if (reflection_accum.w < half(1.0))
        {
            half _41712 = reflection_accum.w;
            half4 _41715 = reflection_accum;
            half3 _41717 = (indirect_specular_light * (half(1.0) - _41712)) + _41715.xyz;
            reflection_accum.x = _41717.x;
            reflection_accum.y = _41717.y;
            reflection_accum.z = _41717.z;
        }
        if (cc_reflection_accum.w < half(1.0))
        {
            half4 _41734 = cc_reflection_accum;
            half3 _41736 = (cc_specular_light * (half(1.0) - reflection_accum.w)) + _41734.xyz;
            cc_reflection_accum.x = _41736.x;
            cc_reflection_accum.y = _41736.y;
            cc_reflection_accum.z = _41736.z;
        }
        if (reflection_accum.w > half(0.0))
        {
            indirect_specular_light = reflection_accum.xyz;
        }
        if (cc_reflection_accum.w > half(0.0))
        {
            cc_specular_light = cc_reflection_accum.xyz;
        }
        if (ambient_accum.w > half(0.0))
        {
            ambient_light = ambient_accum.xyz;
            ground_share *= max(half(1.0) - ambient_accum.w, half(0.0));
        }
    }
    ambient_light *= ao;
    half specular_occlusion = (((ambient_light.x * half(0.2998046875)) + (ambient_light.y * half(0.58984375))) + (ambient_light.z * half(0.1099853515625))) * half(2.0);
    specular_occlusion = min(specular_occlusion * half(4.0), half(1.0));
    half reflective_f = (half(1.0) - roughness) * metallic;
    specular_occlusion = max(min((reflective_f * specular_occlusion) * half(10.0), half(1.0)), specular_occlusion);
    indirect_specular_light *= specular_occlusion;
    bool _41810 = ground_share > half(0.0);
    bool _41816;
    if (_41810)
    {
        _41816 = ground_bounce.w > 0.0;
    }
    else
    {
        _41816 = _41810;
    }
    if (_41816)
    {
        float3 ground_up = float3((*spvDescriptorSet1.scene_data_block).data.view_matrix[0].y, (*spvDescriptorSet1.scene_data_block).data.view_matrix[1].y, (*spvDescriptorSet1.scene_data_block).data.view_matrix[2].y);
        ambient_light += (ground_light * ((half(ground_bounce.w) * ground_share) * ground_ao));
        float param_552 = dot(ground_up, reflect(-float3(view), float3(normal)));
        float param_553 = float(roughness);
        float param_554 = ground_bounce.w;
        indirect_specular_light = mix(indirect_specular_light, ground_light * ground_ao, half3(ground_share * half(ground_reflection_share(param_552, param_553, param_554))));
    }
    ambient_light *= albedo;
    ao = mix(half(1.0), ao, ao_light_affect);
    half param_555 = metallic;
    half param_556 = specular;
    half3 param_557 = albedo;
    half3 f0 = F0(param_555, param_556, param_557);
    half3 param_558 = f0;
    f0 = mix(f0, f0_Clear_Coat_To_Surface(param_558), half3(clearcoat));
    half4 r = (half4(half(-1.0), half(-0.027496337890625), half(-0.57177734375), half(0.0219879150390625)) * roughness) + half4(half(1.0), half(0.04248046875), half(1.0390625), half(-0.03997802734375));
    half ndotv = clamp(dot(normal, view), half(0.0), half(1.0));
    half a004 = (min(r.x * r.x, exp2(half(-9.2734375) * ndotv)) * r.x) + r.y;
    half2 env = (half2(half(-1.0390625), half(1.0390625)) * a004) + r.zw;
    energy_compensation = half3(half(1.0)) + (f0 * ((half(1.0) / (env.x + env.y)) - half(1.0)));
    indirect_specular_light *= (energy_compensation * ((f0 * env.x) + half3(env.y * clamp(half(50.0) * f0.y, metallic, half(1.0)))));
    half geo_NdotV = max(dot(geo_normal, view), half(9.9956989288330078125e-05));
    half param_559 = geo_NdotV;
    half NdotV5 = SchlickFresnel(param_559);
    half F = mix(half(0.03997802734375), half(1.0), NdotV5) * clearcoat;
    half cc_attenuation = half(1.0) - F;
    ambient_light *= cc_attenuation;
    indirect_specular_light *= cc_attenuation;
    indirect_specular_light += (cc_specular_light * F);
    uint param_560 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    uint directional_lights_count = sc_directional_lights(param_560, draw_call);
    if (directional_lights_count > 0u)
    {
        half shadowmask = half(1.0);
        float4 pssm_coord;
        float blur_factor;
        half pssm_blend;
        float blur_factor2;
        spvUnsafeArray<half, 8> shadows;
        for (uint i_3 = 0u; i_3 < directional_lights_count; i_3++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_3].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _42019 = (*spvDescriptorSet0.directional_lights).data[i_3].bake_mode == 1u;
            bool _42028;
            if (_42019)
            {
                _42028 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _42028 = _42019;
            }
            if (_42028)
            {
                continue;
            }
            half shadow = half(1.0);
            if ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_opacity > 0.001000000047497451305389404296875)
            {
                float depth_z = -vertex0.z;
                half3 light_dir = half3(float3((*spvDescriptorSet0.directional_lights).data[i_3].direction));
                half3 base_normal_bias = geo_normal * (half(1.0) - max(half(0.0), dot(light_dir, -geo_normal)));
                if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                {
                    float4 v = float4(vertex0, 1.0);
                    half3 normal_bias = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.x);
                    normal_bias -= (light_dir * dot(light_dir, normal_bias));
                    normal_bias += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.x + directional_shadow_offset));
                    float4 _42096 = v;
                    float3 _42098 = _42096.xyz + float3(normal_bias);
                    v.x = _42098.x;
                    v.y = _42098.y;
                    v.z = _42098.z;
                    pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix1 * v;
                    blur_factor = 1.0;
                }
                else
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y)
                    {
                        float4 v_1 = float4(vertex0, 1.0);
                        half3 normal_bias_1 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y);
                        normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                        normal_bias_1 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _42152 = v_1;
                        float3 _42154 = _42152.xyz + float3(normal_bias_1);
                        v_1.x = _42154.x;
                        v_1.y = _42154.y;
                        v_1.z = _42154.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix2 * v_1;
                        blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z)
                        {
                            float4 v_2 = float4(vertex0, 1.0);
                            half3 normal_bias_2 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.z);
                            normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                            normal_bias_2 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.z + directional_shadow_offset));
                            float4 _42213 = v_2;
                            float3 _42215 = _42213.xyz + float3(normal_bias_2);
                            v_2.x = _42215.x;
                            v_2.y = _42215.y;
                            v_2.z = _42215.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_2;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            float4 v_3 = float4(vertex0, 1.0);
                            half3 normal_bias_3 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w);
                            normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                            normal_bias_3 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                            float4 _42267 = v_3;
                            float3 _42269 = _42267.xyz + float3(normal_bias_3);
                            v_3.x = _42269.x;
                            v_3.y = _42269.y;
                            v_3.z = _42269.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_3;
                            blur_factor = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                        }
                    }
                }
                pssm_coord /= float4(pssm_coord.w);
                uint param_561 = i_3;
                bool blend_split = sc_directional_light_blend_split(param_561, draw_call);
                float blend_split_weight = float(blend_split);
                float2 param_562 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * blend_split_weight));
                float4 param_563 = pssm_coord;
                float param_564 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                shadow = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_562, param_563, param_564, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                if (blend_split)
                {
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x)
                    {
                        float4 v_4 = float4(vertex0, 1.0);
                        half3 normal_bias_4 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.y);
                        normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                        normal_bias_4 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.y + directional_shadow_offset));
                        float4 _42363 = v_4;
                        float3 _42365 = _42363.xyz + float3(normal_bias_4);
                        v_4.x = _42365.x;
                        v_4.y = _42365.y;
                        v_4.z = _42365.z;
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix2 * v_4;
                        pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x, depth_z));
                        blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y)
                        {
                            float4 v_5 = float4(vertex0, 1.0);
                            half3 normal_bias_5 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.z);
                            normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                            normal_bias_5 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.z + directional_shadow_offset));
                            float4 _42440 = v_5;
                            float3 _42442 = _42440.xyz + float3(normal_bias_5);
                            v_5.x = _42442.x;
                            v_5.y = _42442.y;
                            v_5.z = _42442.z;
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix3 * v_5;
                            pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.y, depth_z));
                            blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z)
                            {
                                float4 v_6 = float4(vertex0, 1.0);
                                half3 normal_bias_6 = base_normal_bias * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_normal_bias.w);
                                normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                                normal_bias_6 += (light_dir * half((*spvDescriptorSet0.directional_lights).data[i_3].shadow_bias.w + directional_shadow_offset));
                                float4 _42515 = v_6;
                                float3 _42517 = _42515.xyz + float3(normal_bias_6);
                                v_6.x = _42517.x;
                                v_6.y = _42517.y;
                                v_6.z = _42517.z;
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_matrix4 * v_6;
                                pssm_blend = half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z - ((*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z * 0.100000001490116119384765625), (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.z, depth_z));
                                blur_factor2 = (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.x / (*spvDescriptorSet0.directional_lights).data[i_3].shadow_split_offsets.w;
                            }
                            else
                            {
                                pssm_blend = half(0.0);
                                blur_factor2 = 1.0;
                            }
                        }
                    }
                    pssm_coord /= float4(pssm_coord.w);
                    float2 param_565 = ((*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size * (*spvDescriptorSet0.directional_lights).data[i_3].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * blend_split_weight));
                    float4 param_566 = pssm_coord;
                    float param_567 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
                    half shadow2 = sample_directional_pcf_shadow(spvDescriptorSet1.directional_shadow_atlas, param_565, param_566, param_567, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet0.shadow_sampler, gl_FragCoord);
                    shadow = mix(shadow, shadow2, pssm_blend);
                }
                shadow = mix(shadow, half(1.0), half(smoothstep((*spvDescriptorSet0.directional_lights).data[i_3].fade_from, (*spvDescriptorSet0.directional_lights).data[i_3].fade_to, vertex0.z)));
            }
            if (i_3 == 0u)
            {
                shadow *= half(sun_shadow);
                if (sc_use_screen_space_shadows(draw_call))
                {
                    half contact_shadow = half(spvDescriptorSet1.screen_space_shadow.read(uint2(int2(gl_FragCoord.xy)), 0).x);
                    shadow *= contact_shadow;
                }
            }
            shadows[i_3] = shadow;
        }
        uint param_568 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        uint directional_lights_count_1 = sc_directional_lights(param_568, draw_call);
        float _42685;
        for (uint i_4 = 0u; i_4 < directional_lights_count_1; i_4++)
        {
            if (!(((*spvDescriptorSet0.directional_lights).data[i_4].mask & (*spvDescriptorSet1.instances).data[draw_call.instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _42657 = (*spvDescriptorSet0.directional_lights).data[i_4].bake_mode == 1u;
            bool _42666;
            if (_42657)
            {
                _42666 = ((*spvDescriptorSet1.instances).data[draw_call.instance_index].flags & 256u) != 0u;
            }
            else
            {
                _42666 = _42657;
            }
            if (_42666)
            {
                continue;
            }
            half shadow_1 = half(1.0);
            shadow_1 = mix(half(1.0), shadows[i_4], half((*spvDescriptorSet0.directional_lights).data[i_4].shadow_opacity));
            half param_569 = shadow_1;
            float3 tint = float3(1.0);
            if (sc_use_light_soft_shadows(draw_call))
            {
                _42685 = (*spvDescriptorSet0.directional_lights).data[i_4].size;
            }
            else
            {
                _42685 = 0.0;
            }
            float size_A = _42685;
            uint param_570 = i_4;
            float3 param_571 = vertex0;
            uint param_572 = i_4;
            float3 param_573 = vertex0;
            uint param_574 = i_4;
            float3 param_575 = vertex0;
            half3 param_576 = normal;
            half3 param_577 = half3(float3((*spvDescriptorSet0.directional_lights).data[i_4].direction));
            half3 param_578 = view;
            half param_579 = min(half(size_A), half(65504.0));
            half3 param_580 = half3((((float3((*spvDescriptorSet0.directional_lights).data[i_4].color) * (*spvDescriptorSet0.directional_lights).data[i_4].energy) * tint) * directional_cloud_projector(param_570, param_571, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler)) * (directional_volume_shadow(param_572, param_573, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.volume_shadow_texture) * directional_smoke_shadow(param_574, param_575, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b)));
            bool param_581 = true;
            half param_582 = shadow_1;
            half3 param_583 = f0;
            half param_584 = roughness;
            half param_585 = metallic;
            half param_586 = half((*spvDescriptorSet0.directional_lights).data[i_4].specular);
            half3 param_587 = albedo;
            half param_588 = alpha;
            float2 param_589 = screen_uv;
            half3 param_590 = energy_compensation;
            half param_591 = clearcoat;
            half param_592 = clearcoat_roughness;
            half3 param_593 = geo_normal;
            half3 param_594 = diffuse_light;
            half3 param_595 = direct_specular_light;
            light_compute(param_576, param_577, param_578, param_579, param_580, param_581, param_582, param_583, param_584, param_585, param_586, param_587, param_588, param_589, param_590, param_591, param_592, param_593, param_594, param_595);
            alpha = param_588;
            diffuse_light = param_594;
            direct_specular_light = param_595;
        }
    }
    uint param_596 = 8u;
    uint omni_light_count = sc_omni_lights(param_596, draw_call);
    uint2 omni_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].omni_lights;
    uint _42793;
    for (uint i_5 = 0u; i_5 < omni_light_count; i_5++)
    {
        if (i_5 > 3u)
        {
            _42793 = (omni_indices.y >> ((i_5 - 4u) * 8u)) & 255u;
        }
        else
        {
            _42793 = (omni_indices.x >> (i_5 * 8u)) & 255u;
        }
        uint light_index = _42793;
        if ((i_5 > 0u) && (light_index == 255u))
        {
            break;
        }
        uint param_597 = light_index;
        float3 param_598 = vertex0;
        half3 param_599 = view;
        half3 param_600 = normal;
        float3 param_601 = vertex_ddx;
        float3 param_602 = vertex_ddy;
        half3 param_603 = f0;
        half param_604 = roughness;
        half param_605 = metallic;
        float param_606 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_607 = albedo;
        half param_608 = alpha;
        float2 param_609 = screen_uv;
        half3 param_610 = energy_compensation;
        half param_611 = clearcoat;
        half param_612 = clearcoat_roughness;
        half3 param_613 = geo_normal;
        half3 param_614 = diffuse_light;
        half3 param_615 = direct_specular_light;
        light_process_omni(param_597, param_598, param_599, param_600, param_601, param_602, param_603, param_604, param_605, param_606, param_607, param_608, param_609, param_610, param_611, param_612, param_613, param_614, param_615, positional_shadow_offset, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas);
        alpha = param_608;
        diffuse_light = param_614;
        direct_specular_light = param_615;
    }
    uint param_616 = 8u;
    uint spot_light_count = sc_spot_lights(param_616, draw_call);
    uint2 spot_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].spot_lights;
    uint _42884;
    for (uint i_6 = 0u; i_6 < spot_light_count; i_6++)
    {
        if (i_6 > 3u)
        {
            _42884 = (spot_indices.y >> ((i_6 - 4u) * 8u)) & 255u;
        }
        else
        {
            _42884 = (spot_indices.x >> (i_6 * 8u)) & 255u;
        }
        uint light_index_1 = _42884;
        if ((i_6 > 0u) && (light_index_1 == 255u))
        {
            break;
        }
        uint param_617 = light_index_1;
        float3 param_618 = vertex0;
        half3 param_619 = view;
        half3 param_620 = normal;
        float3 param_621 = vertex_ddx;
        float3 param_622 = vertex_ddy;
        half3 param_623 = f0;
        half param_624 = roughness;
        half param_625 = metallic;
        float param_626 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_627 = albedo;
        half param_628 = alpha;
        float2 param_629 = screen_uv;
        half3 param_630 = energy_compensation;
        half param_631 = clearcoat;
        half param_632 = clearcoat_roughness;
        half3 param_633 = geo_normal;
        half3 param_634 = diffuse_light;
        half3 param_635 = direct_specular_light;
        light_process_spot(param_617, param_618, param_619, param_620, param_621, param_622, param_623, param_624, param_625, param_626, param_627, param_628, param_629, param_630, param_631, param_632, param_633, param_634, param_635, positional_shadow_offset, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights));
        alpha = param_628;
        diffuse_light = param_634;
        direct_specular_light = param_635;
    }
    uint param_636 = 8u;
    uint area_light_count = sc_area_lights(param_636, draw_call);
    uint2 area_indices = (*spvDescriptorSet1.instances).data[draw_call.instance_index].area_lights;
    uint _42975;
    for (uint i_7 = 0u; i_7 < area_light_count; i_7++)
    {
        if (i_7 > 3u)
        {
            _42975 = (area_indices.y >> ((i_7 - 4u) * 8u)) & 255u;
        }
        else
        {
            _42975 = (area_indices.x >> (i_7 * 8u)) & 255u;
        }
        uint light_index_2 = _42975;
        if ((i_7 > 0u) && (light_index_2 == 255u))
        {
            break;
        }
        uint param_637 = light_index_2;
        float3 param_638 = vertex0;
        half3 param_639 = view;
        half3 param_640 = normal;
        float3 param_641 = vertex_ddx;
        float3 param_642 = vertex_ddy;
        half3 param_643 = f0;
        half param_644 = roughness;
        half param_645 = metallic;
        float param_646 = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        half3 param_647 = albedo;
        half param_648 = alpha;
        float2 param_649 = screen_uv;
        half3 param_650 = energy_compensation;
        half param_651 = clearcoat;
        half param_652 = clearcoat_roughness;
        half3 param_653 = geo_normal;
        half3 param_654 = diffuse_light;
        half3 param_655 = direct_specular_light;
        light_process_area(param_637, param_638, param_639, param_640, param_641, param_642, param_643, param_644, param_645, param_646, param_647, param_648, param_649, param_650, param_651, param_652, param_653, param_654, param_655, draw_call, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr);
        alpha = param_648;
        diffuse_light = param_654;
        direct_specular_light = param_655;
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (half(1.0) - metallic);
    ambient_light *= (half(1.0) - metallic);
    half4 out_color = half4((((emission + ambient_light) + diffuse_light) + direct_specular_light) + indirect_specular_light, alpha);
    half4 _43078 = out_color;
    half3 _43085 = mix(_43078.xyz, fog.xyz, half3(fog.w));
    out_color.x = _43085.x;
    out_color.y = _43085.y;
    out_color.z = _43085.z;
    half4 _43092 = out_color;
    half3 _43096 = _43092.xyz / half3(sc_luminance_multiplier(draw_call));
    out_color.x = _43096.x;
    out_color.y = _43096.y;
    out_color.z = _43096.z;
    out.frag_color = float4(out_color);
    if (sc_float_color_dither(draw_call))
    {
        float2 param_656 = gl_FragCoord.xy;
        float3 param_657 = out.frag_color.xyz;
        float3 param_658 = float_color_dither_noise(param_656);
        float3 _43118 = float_color_dither(param_657, param_658);
        out.frag_color.x = _43118.x;
        out.frag_color.y = _43118.y;
        out.frag_color.z = _43118.z;
    }
    else
    {
        if (sc_use_material_debanding(draw_call))
        {
            float3 dither = float3(dot(float2(171.0, 231.0), gl_FragCoord.xy + float2(0.535000026226043701171875, 8.715000152587890625)));
            dither = fract(dither / float3(103.0, 71.0, 97.0));
            float4 _43144 = out.frag_color;
            float3 _43146 = _43144.xyz + ((dither - float3(0.5)) / float3(1023.0));
            out.frag_color.x = _43146.x;
            out.frag_color.y = _43146.y;
            out.frag_color.z = _43146.z;
        }
    }
    return out;
}

