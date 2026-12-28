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

// Implementation of the unsigned GLSL findMSB() function
template<typename T>
inline T spvFindUMSB(T x)
{
    return select(clz(T(0)) - (clz(x) + T(1)), T(-1), x == T(0));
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

template<typename T>
inline T spvSubgroupBroadcastFirst(T value)
{
    return simd_broadcast_first(value);
}

template<>
inline bool spvSubgroupBroadcastFirst(bool value)
{
    return !!simd_broadcast_first((ushort)value);
}

template<uint N>
inline vec<bool, N> spvSubgroupBroadcastFirst(vec<bool, N> value)
{
    return (vec<bool, N>)simd_broadcast_first((vec<ushort, N>)value);
}

struct SceneData
{
    float4x4 projection_matrix;
    float4x4 inv_projection_matrix;
    float3x4 inv_view_matrix;
    float3x4 view_matrix;
    spvUnsafeArray<float4x4, 2> projection_matrix_view;
    spvUnsafeArray<float4x4, 2> inv_projection_matrix_view;
    spvUnsafeArray<float4, 2> eye_offset;
    float4x4 main_cam_inv_view_matrix;
    float2 viewport_size;
    float2 screen_pixel_size;
    spvUnsafeArray<float4, 32> directional_penumbra_shadow_kernel;
    spvUnsafeArray<float4, 32> directional_soft_shadow_kernel;
    spvUnsafeArray<float4, 32> penumbra_shadow_kernel;
    spvUnsafeArray<float4, 32> soft_shadow_kernel;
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
    float3 fog_light_color;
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

struct MaterialDebugInputs
{
    float3 geometry_normal;
    float3 normal;
    float3 view_normal;
    float3 tangent_space_normal;
    float3 tangent;
    float3 bitangent;
    float2 uv;
    float3 albedo;
    float ao;
    float roughness;
    float metallic;
    float specular;
    float3 emission;
    float NdotV;
    short front_facing;
    float depth;
};

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;
constant uint pso_sc_packed_1_tmp [[function_constant(1)]];
constant uint pso_sc_packed_1 = is_function_constant_defined(pso_sc_packed_1_tmp) ? pso_sc_packed_1_tmp : 0u;

struct SceneData_1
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
    SceneData_1 data;
    SceneData_1 prev_data;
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
    float3 m_uv1_scale;
    float3 m_uv1_offset;
    float3 m_uv2_scale;
    packed_float3 m_uv2_offset;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
};

struct VoxelGIData
{
    float4x4 xform;
    packed_float3 bounds;
    float dynamic_range;
    float bias0;
    float normal_bias;
    uint blend_ambient;
    uint mipmaps;
    packed_float3 pad;
    float exposure_normalization;
};

struct VoxelGIs
{
    VoxelGIData data[8];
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

struct GasGlowData
{
    float4 u;
    float4 v;
    float4 w;
    float4 medium;
};

struct GasGlowDataBlock
{
    GasGlowData data;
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

struct ImplementationData
{
    uint cluster_shift;
    uint cluster_width;
    uint cluster_type_size;
    uint max_cluster_element_count_div_32;
    uint ss_effects_flags;
    float ssao_light_affect;
    float ssao_ao_affect;
    float frag_coord_scale;
    float4x4 sdf_to_bounds;
    packed_int3 sdf_offset;
    uint pad2;
    packed_int3 sdf_size;
    uint gi_upscale_for_msaa;
    uint volumetric_fog_enabled;
    float volumetric_fog_inv_length;
    float volumetric_fog_detail_spread;
    uint volumetric_fog_pad;
    uint pt_light_cache_enabled;
    float pt_light_cache_near;
    float pt_light_cache_inv_log;
    float pt_particle_anisotropy;
};

struct ImplementationDataBlock
{
    ImplementationData data;
};

struct ClusterBuffer
{
    uint data[1];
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

struct DrawCall
{
    uint instance_index;
    uint uv_offset;
    uint multimesh_motion_vectors_current_offset;
    uint multimesh_motion_vectors_previous_offset;
    uint assembly;
    uint assembly_band_base;
    uint assembly_band_parts;
};

constant bool sc_emulate_point_size_tmp [[function_constant(2)]];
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

struct ShadowViews
{
    uint4 records;
    float4 rect[128];
    float4 origin[128];
    SceneData_1 data[1];
};

struct MeshRecheckList
{
    uint2 data[1];
};

struct MeshRecheckArgs
{
    uint data[1];
};

struct PageFeedbackBuffer
{
    uint2 data[1];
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
    constant SDFGI* sdfgi [[id(12)]];
    sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(13)]];
    texture2d<float> best_fit_normal_texture [[id(14)]];
    texture2d<float> dfg [[id(15)]];
    texture2d<float> ltc_lut1 [[id(16)]];
    sampler ltc_lut1Smplr [[id(17)]];
    texture2d<float> ltc_lut2 [[id(18)]];
    sampler ltc_lut2Smplr [[id(19)]];
    texture2d<float> area_light_atlas [[id(20)]];
    texture2d_array<float> volumetric_fog_noise [[id(21)]];
    texture3d<float> volume_shadow_texture [[id(22)]];
    texture3d<float> gas_glow_texture [[id(23)]];
    constant GasGlowDataBlock* gas_glow_data [[id(24)]];
    texture2d<float> cloud_sky_texture [[id(25)]];
    constant CloudSkyDataBlock* cloud_sky_data [[id(26)]];
    texture2d<float> smoke_shadow_a [[id(27)]];
    texture2d<float> smoke_shadow_b [[id(28)]];
};

struct spvDescriptorSetBuffer1
{
    constant SceneDataBlock* scene_data_block [[id(0)]];
    constant ImplementationDataBlock* implementation_data_block [[id(1)]];
    const device InstanceDataBuffer* __restrict instances [[id(2)]];
    texture2d<float> radiance_octmap [[id(3)]];
    texture2d_array<float> reflection_atlas [[id(4)]];
    depth2d<float> shadow_atlas [[id(5)]];
    depth2d<float> directional_shadow_atlas [[id(6)]];
    array<texture2d_array<float>, 16> lightmap_textures [[id(7)]];
    array<texture3d<float>, 8> voxel_gi_textures [[id(23)]];
    const device ClusterBuffer* __restrict cluster_buffer [[id(31)]];
    sampler decal_sampler [[id(32)]];
    sampler light_projector_sampler [[id(33)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(34)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(35)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(36)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(37)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(38)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(39)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(40)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(41)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(42)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(43)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(44)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(45)]];
    texture2d<float> depth_buffer [[id(46)]];
    texture2d<float> color_buffer [[id(47)]];
    texture2d<float> normal_roughness_buffer [[id(48)]];
    texture2d<float> ao_buffer [[id(49)]];
    texture2d<float> ambient_buffer [[id(50)]];
    texture2d<float> reflection_buffer [[id(51)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(52)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(53)]];
    constant VoxelGIs* voxel_gi_instances [[id(54)]];
    texture3d<float> volumetric_fog_texture [[id(55)]];
    texture2d<float> ssil_buffer [[id(56)]];
    texture2d<float> ssr_buffer [[id(57)]];
    texture2d<float> ssr_mip_level_buffer [[id(58)]];
    texture3d<float> pt_light_cache_irradiance [[id(59)]];
    texture3d<float> pt_light_cache_direction [[id(60)]];
    texture2d<float> peel_depth [[id(61)]];
    texture2d<float> color_buffer_peel [[id(62)]];
    texture2d<float> peel_depth_second [[id(63)]];
    constant void* _m64_pad [[id(64)]];
    const device PageFeedbackBuffer* __restrict page_feedback_buffer [[id(65)]];
    constant void* _m66_pad [[id(66)]];
    const device ShadowViews* __restrict shadow_views [[id(67)]];
    texture2d<float> screen_space_shadow [[id(68)]];
    texture2d<float> mesh_hiz [[id(69)]];
    const device MeshRecheckList* __restrict mesh_recheck_list [[id(70)]];
    const device MeshRecheckArgs* __restrict mesh_recheck_args [[id(71)]];
    texture2d<float> peel_front_shade [[id(72)]];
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
};

constant spvUnsafeArray<float, 16> _1496 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });
constant spvUnsafeArray<float3, 4> _2032 = spvUnsafeArray<float3, 4>({ float3(0.707107007503509521484375, 0.0, 0.707107007503509521484375), float3(0.0, 0.707107007503509521484375, 0.707107007503509521484375), float3(-0.707107007503509521484375, 0.0, 0.707107007503509521484375), float3(0.0, -0.707107007503509521484375, 0.707107007503509521484375) });
constant spvUnsafeArray<float, 4> _2036 = spvUnsafeArray<float, 4>({ 0.25, 0.25, 0.25, 0.25 });
constant spvUnsafeArray<float2, 4> _11624 = spvUnsafeArray<float2, 4>({ float2(-1.0, 0.0), float2(1.0, 0.0), float2(0.0, -1.0), float2(0.0, 1.0) });

struct main0_out
{
    float4 diffuse_buffer [[color(0)]];
    float4 specular_buffer [[color(1)]];
    float4 motion_vector [[color(2)]];
};

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float2 uv_interp [[user(locn3)]];
    float4 screen_position [[user(locn7)]];
    float4 prev_screen_position [[user(locn8)]];
    uint instance_index_interp [[user(locn10)]];
};

static inline __attribute__((always_inline))
uint sc_packed_1()
{
    return pso_sc_packed_1;
}

static inline __attribute__((always_inline))
bool sc_color_after_prepass()
{
    return ((sc_packed_1() >> uint(18)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool prepass_cut_done()
{
    return sc_color_after_prepass();
}

static inline __attribute__((always_inline))
bool sc_dither_fade()
{
    return ((sc_packed_1() >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_camera_cutout_off()
{
    return ((sc_packed_1() >> uint(14)) & 1u) != 0u;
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
    bool _1410;
    if (!false)
    {
        _1410 = !(!sc_camera_cutout_off());
    }
    else
    {
        _1410 = false;
    }
    if (_1410)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _1433;
    if (m_p_projection[3].w == 1.0)
    {
        _1433 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _1433 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _1433;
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
    return m_w > ((_1496[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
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
    float2 _645;
    if (n.z >= 0.0)
    {
        _645 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _645 = oct_wrap(param);
    }
    n.x = _645.x;
    n.y = _645.y;
    float3 _660 = n;
    float2 _665 = (_660.xy * 0.5) + float2(0.5);
    n.x = _665.x;
    n.y = _665.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _677 = vec3_to_oct(param);
    float2 uv = _677;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
float3 fog_sample_radiance(thread const float3& vertex0, thread const float& mip_level, constant SceneDataBlock& scene_data_block, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
{
    float3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex0;
    float2 border = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
    float3 param = cube_view;
    float2 param_1 = border;
    float2 cube_uv = vec3_to_oct_with_border(param, param_1);
    float roughness_lod = mip_level * 7.0;
    return radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, cube_uv, level(roughness_lod)).xyz;
}

static inline __attribute__((always_inline))
float3 fog_get_directional_color(thread const uint& index, constant DirectionalLights& directional_lights)
{
    return float3(directional_lights.data[index].color) * directional_lights.data[index].energy;
}

static inline __attribute__((always_inline))
float3 fog_get_directional_direction(thread const uint& index, constant DirectionalLights& directional_lights)
{
    return float3(directional_lights.data[index].direction);
}

static inline __attribute__((always_inline))
float fog_height_optical_depth(thread const float& d0, thread const float& k, thread const float& h0, thread const float& y_s, thread const float& y_l, thread const float& span)
{
    if ((span <= 0.0) || (d0 <= 0.0))
    {
        return 0.0;
    }
    float u = k * abs(y_l - y_s);
    float _8350;
    if (u < 0.001000000047497451305389404296875)
    {
        _8350 = 1.0 - (0.5 * u);
    }
    else
    {
        _8350 = (1.0 - exp(-u)) / u;
    }
    float g = _8350;
    return ((d0 * span) * exp(fast::min((-k) * (fast::min(y_s, y_l) - h0), 60.0))) * g;
}

static inline __attribute__((always_inline))
float4 fog_process(thread const SceneData& scene_data, thread const float3& vertex0, constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> radiance_octmap)
{
    float3 fog_color = scene_data.fog_light_color;
    bool use_depth_fog = (scene_data.flags & 256u) != 0u;
    if (scene_data.fog_aerial_perspective > 0.0)
    {
        float mip_level = mix(0.14285714924335479736328125, 1.0, 1.0 - ((abs(vertex0.z) - scene_data.z_near) / (scene_data.z_far - scene_data.z_near)));
        float3 param = vertex0;
        float param_1 = mip_level;
        float3 sky_fog_color = fog_sample_radiance(param, param_1, scene_data_block, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, radiance_octmap);
        fog_color = mix(fog_color, sky_fog_color, float3(scene_data.fog_aerial_perspective));
    }
    if (scene_data.fog_sun_scatter > 0.001000000047497451305389404296875)
    {
        float3 view = fast::normalize(vertex0);
        for (uint i = 0u; i < scene_data.directional_light_count; i++)
        {
            uint param_2 = i;
            float3 light_color = fog_get_directional_color(param_2, directional_lights);
            uint param_3 = i;
            float3 light_dir = fog_get_directional_direction(param_3, directional_lights);
            float light_amount = powr(fast::max(dot(view, light_dir), 0.0), 8.0);
            fog_color += ((light_color * light_amount) * scene_data.fog_sun_scatter);
        }
    }
    float fog_amount = 0.0;
    float dist = length(vertex0);
    if (scene_data.fog_height_falloff > 0.0)
    {
        float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data.inv_view_matrix[0]), float4(scene_data.inv_view_matrix[1]), float4(scene_data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
        float cam_y = inv_view_matrix[3].y;
        float y_l = (inv_view_matrix * float4(vertex0, 1.0)).y;
        float s = fast::min(scene_data.fog_height_start, dist);
        float _8534;
        if (dist > 0.0)
        {
            _8534 = s / dist;
        }
        else
        {
            _8534 = 0.0;
        }
        float y_s = mix(cam_y, y_l, _8534);
        float param_4 = scene_data.fog_height_density;
        float param_5 = scene_data.fog_height_falloff;
        float param_6 = scene_data.fog_height;
        float param_7 = y_s;
        float param_8 = y_l;
        float param_9 = dist - s;
        float tau = fog_height_optical_depth(param_4, param_5, param_6, param_7, param_8, param_9);
        if (use_depth_fog)
        {
            float fog_z = smoothstep(scene_data.fog_depth_begin, scene_data.fog_depth_end, dist);
            fog_amount = fast::max(powr(fog_z, scene_data.fog_depth_curve) * scene_data.fog_density, 1.0 - exp(-tau));
        }
        else
        {
            fog_amount = 1.0 - exp(-(fast::max(dist * scene_data.fog_density, 0.0) + tau));
        }
        return float4(fog_color, fog_amount);
    }
    if (use_depth_fog)
    {
        float fog_z_1 = smoothstep(scene_data.fog_depth_begin, scene_data.fog_depth_end, dist);
        fog_amount = powr(fog_z_1, scene_data.fog_depth_curve) * scene_data.fog_density;
    }
    else
    {
        fog_amount = 1.0 - exp(fast::min(0.0, (-dist) * scene_data.fog_density));
    }
    if (abs(scene_data.fog_height_density) >= 9.9999997473787516355514526367188e-05)
    {
        float4x4 inv_view_matrix_1 = transpose(float4x4(float4(scene_data.inv_view_matrix[0]), float4(scene_data.inv_view_matrix[1]), float4(scene_data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
        float y = (inv_view_matrix_1 * float4(vertex0, 1.0)).y;
        float y_dist = y - scene_data.fog_height;
        float vfog_amount = 1.0 - exp(fast::min(0.0, y_dist * scene_data.fog_height_density));
        fog_amount = fast::max(vfog_amount, fog_amount);
    }
    return float4(fog_color, fog_amount);
}

static inline __attribute__((always_inline))
uint sc_volumetric_fog_sampling()
{
    return (sc_packed_1() >> uint(11)) & 3u;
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
    int3 _8129 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_8129.xy), uint(_8129.z), 0).xy;
    int3 _8150 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_8150.xy), uint(_8150.z), 0).x;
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
float4 volumetric_fog_process(thread const float2& screen_uv, thread const float& z, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, thread float4& gl_FragCoord, constant ImplementationDataBlock& implementation_data_block, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise)
{
    float3 fog_pos = float3(screen_uv, z * implementation_data_block.data.volumetric_fog_inv_length);
    if (fog_pos.z < 0.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    else
    {
        if (fog_pos.z < 1.0)
        {
            fog_pos.z = powr(fog_pos.z, implementation_data_block.data.volumetric_fog_detail_spread);
        }
    }
    float3 param = fog_pos;
    uint param_1 = sc_volumetric_fog_sampling();
    uint2 param_2 = uint2(gl_FragCoord.xy);
    uint param_3 = scene_data_block.data.frame_number;
    return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, param, param_1, param_2, param_3);
}

static inline __attribute__((always_inline))
bool sc_fog_use_legacy_blending()
{
    return ((sc_packed_1() >> uint(4)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
void cluster_get_item_range(thread const uint& p_offset, thread uint& item_min, thread uint& item_max, thread uint& item_from, thread uint& item_to, const device ClusterBuffer& __restrict cluster_buffer)
{
    uint item_min_max = cluster_buffer.data[p_offset];
    item_min = item_min_max & 65535u;
    item_max = item_min_max >> uint(16);
    item_from = item_min >> uint(5);
    uint _8717;
    if (item_max == 0u)
    {
        _8717 = 0u;
    }
    else
    {
        _8717 = ((item_max - 1u) >> uint(5)) + 1u;
    }
    item_to = _8717;
}

static inline __attribute__((always_inline))
uint cluster_get_range_clip_mask(thread const uint& i, thread const uint& z_min, thread const uint& z_max)
{
    int local_min = clamp(int(z_min) - (int(i) * 32), 0, 31);
    int mask_width = min((int(z_max) - int(z_min)), (32 - local_min));
    return insert_bits(0u, 4294967295u, uint(local_min), uint(mask_width));
}

static inline __attribute__((always_inline))
uint sc_packed_0()
{
    return pso_sc_packed_0;
}

static inline __attribute__((always_inline))
bool sc_decal_use_mipmaps()
{
    return ((sc_packed_0() >> uint(4)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_material_debug_mode()
{
    return (sc_packed_1() >> uint(6)) & 31u;
}

static inline __attribute__((always_inline))
MaterialDebugInputs material_debug_inputs_default()
{
    MaterialDebugInputs inputs;
    inputs.geometry_normal = float3(0.0, 0.0, 1.0);
    inputs.normal = float3(0.0, 0.0, 1.0);
    inputs.view_normal = float3(0.0, 0.0, 1.0);
    inputs.tangent_space_normal = float3(0.0, 0.0, 1.0);
    inputs.tangent = float3(1.0, 0.0, 0.0);
    inputs.bitangent = float3(0.0, 1.0, 0.0);
    inputs.uv = float2(0.0);
    inputs.albedo = float3(1.0);
    inputs.ao = 1.0;
    inputs.roughness = 1.0;
    inputs.metallic = 0.0;
    inputs.specular = 0.5;
    inputs.emission = float3(0.0);
    inputs.NdotV = 1.0;
    inputs.front_facing = short(true);
    inputs.depth = 0.0;
    return inputs;
}

static inline __attribute__((always_inline))
float material_specular_to_f0(thread const float& p_specular)
{
    return (0.1599999964237213134765625 * p_specular) * p_specular;
}

static inline __attribute__((always_inline))
float3 material_specular_f0(thread const float3& p_albedo, thread const float& p_metallic, thread const float& p_specular)
{
    float param = p_specular;
    return mix(float3(material_specular_to_f0(param)), p_albedo, float3(p_metallic));
}

static inline __attribute__((always_inline))
float3 material_diffuse_albedo(thread const float3& p_albedo, thread const float& p_metallic)
{
    return p_albedo * (1.0 - p_metallic);
}

static inline __attribute__((always_inline))
float3 material_env_brdf_approx(thread const float3& p_f0, thread const float& p_roughness, thread const float& p_NdotV)
{
    float4 r = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * p_roughness) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
    float a004 = (fast::min(r.x * r.x, exp2((-9.27999973297119140625) * p_NdotV)) * r.x) + r.y;
    float2 ab = (float2(-1.03999996185302734375, 1.03999996185302734375) * a004) + r.zw;
    return (p_f0 * ab.x) + float3(ab.y);
}

static inline __attribute__((always_inline))
float3 material_specular_albedo(thread const float3& p_f0, thread const float& p_roughness, thread const float& p_NdotV)
{
    float3 param = p_f0;
    float param_1 = p_roughness;
    float param_2 = p_NdotV;
    return material_env_brdf_approx(param, param_1, param_2) * 2.0;
}

static inline __attribute__((always_inline))
float3 material_debug_color(thread const int& p_mode, thread const MaterialDebugInputs& p_in)
{
    float3 param = p_in.albedo;
    float param_1 = p_in.metallic;
    float param_2 = p_in.specular;
    float3 f0 = material_specular_f0(param, param_1, param_2);
    switch (p_mode)
    {
        case 2:
        {
            return (p_in.geometry_normal * 0.5) + float3(0.5);
        }
        case 3:
        {
            return (p_in.normal * 0.5) + float3(0.5);
        }
        case 4:
        {
            return (p_in.tangent_space_normal * 0.5) + float3(0.5);
        }
        case 5:
        {
            return (p_in.tangent * 0.5) + float3(0.5);
        }
        case 6:
        {
            return (p_in.bitangent * 0.5) + float3(0.5);
        }
        case 7:
        {
            return float3(fract(p_in.uv), 0.0);
        }
        case 8:
        {
            return p_in.albedo;
        }
        case 9:
        {
            return float3(p_in.ao, p_in.roughness, p_in.metallic);
        }
        case 10:
        {
            float3 param_3 = p_in.albedo;
            float param_4 = p_in.metallic;
            return material_diffuse_albedo(param_3, param_4);
        }
        case 11:
        {
            float3 param_5 = f0;
            float param_6 = p_in.roughness;
            float param_7 = p_in.NdotV;
            return material_specular_albedo(param_5, param_6, param_7);
        }
        case 12:
        {
            return ((p_in.normal * 0.5) + float3(0.5)) * (1.0 - (p_in.roughness * 0.5));
        }
        case 14:
        {
            return float3(p_in.metallic);
        }
        case 15:
        {
            return float3(p_in.roughness);
        }
        case 16:
        {
            return (p_in.view_normal * 0.5) + float3(0.5);
        }
        case 17:
        {
            float3 param_8 = p_in.albedo;
            float param_9 = p_in.metallic;
            float3 param_10 = f0;
            float param_11 = p_in.roughness;
            float param_12 = p_in.NdotV;
            return mix(material_diffuse_albedo(param_8, param_9), material_specular_albedo(param_10, param_11, param_12), float3(p_in.metallic));
        }
        case 18:
        {
            return f0;
        }
        case 19:
        {
            return bool(p_in.front_facing) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
        }
        case 20:
        {
            return float3(fast::clamp(p_in.depth, 0.0, 1.0));
        }
        case 21:
        {
            return p_in.emission;
        }
    }
    return float3(0.0);
}

static inline __attribute__((always_inline))
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1309 = any(uv < float2(0.0));
    bool _1316;
    if (!_1309)
    {
        _1316 = any(uv > float2(1.0));
    }
    else
    {
        _1316 = _1309;
    }
    if (_1316)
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
bool sc_use_forward_gi()
{
    return ((sc_packed_0() >> uint(0)) & 1u) != 0u;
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
    float2 _2244;
    if (n.z >= 0.0)
    {
        _2244 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _2244 = octahedron_wrap(param);
    }
    n.x = _2244.x;
    n.y = _2244.y;
    float3 _2259 = n;
    float2 _2263 = (_2259.xy * 0.5) + float2(0.5);
    n.x = _2263.x;
    n.y = _2263.y;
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
    int3 _2310 = tex_pos;
    int2 _2315 = (_2310.xy * int2(8)) + int2(1);
    tex_pos.x = _2315.x;
    tex_pos.y = _2315.y;
    float3 param = cam_normal;
    float2 _2325 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_2325 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 specular_accum;
    float3 specular_posf;
    if (use_specular)
    {
        specular_accum = float3(0.0);
        float3 param_1 = cam_specular_normal;
        float2 _2343 = octahedron_encode(param_1);
        specular_posf = (float3(tex_pos) + float3(_2343 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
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
        float3 _2489 = pos_uvw;
        float2 _2491 = _2489.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _2491.x;
        pos_uvw.y = _2491.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        if (use_specular)
        {
            float3 specular = float3(0.0);
            float3 pos_uvw_1 = specular_posf;
            float3 _2542 = pos_uvw_1;
            float2 _2544 = _2542.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
            pos_uvw_1.x = _2544.x;
            pos_uvw_1.y = _2544.y;
            pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
            if (roughness < 0.9900000095367431640625)
            {
                float3 _2571 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
                specular = sdfgi_lightprobe_texture.sample(SAMPLER_LINEAR_CLAMP, _2571.xy, uint(rint(_2571.z)), level(0.0)).xyz;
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
        float _2607 = diffuse_accum.w;
        float4 _2608 = diffuse_accum;
        float3 _2611 = _2608.xyz / float3(_2607);
        diffuse_accum.x = _2611.x;
        diffuse_accum.y = _2611.y;
        diffuse_accum.z = _2611.z;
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
float4 voxel_cone_trace_45_degrees(texture3d<float> probe, thread const float3& cell_size, thread const float3& pos, thread const float3& direction, thread const float& tan_half_angle, thread const float& max_distance, thread const float& p_bias, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float dist = p_bias;
    float4 color = float4(0.0);
    float radius = fast::max(0.5, tan_half_angle * dist);
    float lod_level = log2(radius * 2.0);
    for (;;)
    {
        bool _1877 = dist < max_distance;
        bool _1883;
        if (_1877)
        {
            _1883 = color.w < 0.949999988079071044921875;
        }
        else
        {
            _1883 = _1877;
        }
        if (_1883)
        {
            float3 uvw_pos = (pos + (direction * dist)) * cell_size;
            if (any(abs(uvw_pos - float3(0.5)) > (float3(0.5) + (cell_size * radius))))
            {
                break;
            }
            float4 scolor = probe.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, uvw_pos, level(lod_level));
            lod_level += 1.0;
            float a = 1.0 - color.w;
            scolor *= a;
            color += scolor;
            dist += radius;
            radius = fast::max(0.5, tan_half_angle * dist);
            continue;
        }
        else
        {
            break;
        }
    }
    return color;
}

static inline __attribute__((always_inline))
float4 voxel_cone_trace(texture3d<float> probe, thread const float3& cell_size, thread const float3& pos, thread const float3& direction, thread const float& tan_half_angle, thread const float& max_distance, thread const float& p_bias, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float dist = p_bias;
    float4 color = float4(0.0);
    for (;;)
    {
        bool _1793 = dist < max_distance;
        bool _1800;
        if (_1793)
        {
            _1800 = color.w < 0.949999988079071044921875;
        }
        else
        {
            _1800 = _1793;
        }
        if (_1800)
        {
            float diameter = fast::max(1.0, (2.0 * tan_half_angle) * dist);
            float3 uvw_pos = (pos + (direction * dist)) * cell_size;
            float half_diameter = diameter * 0.5;
            if (any(abs(uvw_pos - float3(0.5)) > (float3(0.5) + (cell_size * half_diameter))))
            {
                break;
            }
            float4 scolor = probe.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, uvw_pos, level(log2(diameter)));
            float a = 1.0 - color.w;
            color += (scolor * a);
            dist += half_diameter;
            continue;
        }
        else
        {
            break;
        }
    }
    return color;
}

static inline __attribute__((always_inline))
void voxel_gi_compute(thread const uint& index, thread float3& position, thread float3& normal, thread float3& ref_vec, thread const float3x3& normal_xform, thread const float& roughness, thread const float3& ambient, thread const float3& environment, thread float4& out_spec, thread float4& out_diff, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, constant VoxelGIs& voxel_gi_instances, constant array<texture3d<float>, 8>& voxel_gi_textures)
{
    position = (voxel_gi_instances.data[index].xform * float4(position, 1.0)).xyz;
    ref_vec = fast::normalize((voxel_gi_instances.data[index].xform * float4(ref_vec, 0.0)).xyz);
    normal = fast::normalize((voxel_gi_instances.data[index].xform * float4(normal, 0.0)).xyz);
    position += (normal * voxel_gi_instances.data[index].normal_bias);
    if (any(bool2(any(position < float3(0.0)), any(position > float3(voxel_gi_instances.data[index].bounds)))))
    {
        return;
    }
    float3 blendv = abs(((position / float3(voxel_gi_instances.data[index].bounds)) * 2.0) - float3(1.0));
    float blend = fast::clamp(1.0 - fast::max(blendv.x, fast::max(blendv.y, blendv.z)), 0.0, 1.0);
    float max_distance = length(float3(voxel_gi_instances.data[index].bounds));
    float3 cell_size = float3(1.0) / float3(voxel_gi_instances.data[index].bounds);
    float cone_angle_tan = 0.98268997669219970703125;
    float3 light = float3(0.0);
    for (int i = 0; i < 4; i++)
    {
        float3 dir = fast::normalize((voxel_gi_instances.data[index].xform * float4(normal_xform * _2032[i], 0.0)).xyz);
        float3 param = cell_size;
        float3 param_1 = position;
        float3 param_2 = dir;
        float param_3 = cone_angle_tan;
        float param_4 = max_distance;
        float param_5 = voxel_gi_instances.data[index].bias0;
        float4 cone_light = voxel_cone_trace_45_degrees(voxel_gi_textures[index], param, param_1, param_2, param_3, param_4, param_5, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        if (voxel_gi_instances.data[index].blend_ambient != 0u)
        {
            float4 _2092 = cone_light;
            float _2095 = cone_light.w;
            float3 _2099 = mix(ambient, _2092.xyz, float3(fast::min(1.0, _2095 / 0.949999988079071044921875)));
            cone_light.x = _2099.x;
            cone_light.y = _2099.y;
            cone_light.z = _2099.z;
        }
        light += (cone_light.xyz * _2036[i]);
    }
    light *= (voxel_gi_instances.data[index].dynamic_range * voxel_gi_instances.data[index].exposure_normalization);
    out_diff += float4(light * blend, blend);
    float3 param_6 = cell_size;
    float3 param_7 = position;
    float3 param_8 = ref_vec;
    float param_9 = tan(((roughness * 0.5) * 3.1415927410125732421875) * 0.9900000095367431640625);
    float param_10 = max_distance;
    float param_11 = voxel_gi_instances.data[index].bias0;
    float4 irr_light = voxel_cone_trace(voxel_gi_textures[index], param_6, param_7, param_8, param_9, param_10, param_11, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
    if (voxel_gi_instances.data[index].blend_ambient != 0u)
    {
        float4 _2166 = irr_light;
        float _2169 = irr_light.w;
        float3 _2173 = mix(environment, _2166.xyz, float3(fast::min(1.0, _2169 / 0.949999988079071044921875)));
        irr_light.x = _2173.x;
        irr_light.y = _2173.y;
        irr_light.z = _2173.z;
    }
    float4 _2187 = irr_light;
    float3 _2189 = _2187.xyz * (voxel_gi_instances.data[index].dynamic_range * voxel_gi_instances.data[index].exposure_normalization);
    irr_light.x = _2189.x;
    irr_light.y = _2189.y;
    irr_light.z = _2189.z;
    out_spec += float4(irr_light.xyz * blend, blend);
}

static inline __attribute__((always_inline))
float2 multiview_uv(thread const float2& uv, constant SceneDataBlock& scene_data_block)
{
    float2 share = float2(scene_data_block.data.buffer_uv_scale_x, scene_data_block.data.buffer_uv_scale_y);
    if (any(share < float2(1.0)))
    {
        return fast::min(uv * share, share - (scene_data_block.data.screen_pixel_size * 0.5));
    }
    return uv;
}

static inline __attribute__((always_inline))
void reflection_process(thread const uint& ref_index, thread const float3& vertex0, thread const float3& ref_vec, thread const float3& normal, thread const float& roughness, thread const float3& ambient_light, thread float4& ambient_accum, thread float4& reflection_accum, constant SceneDataBlock& scene_data_block, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, const device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas)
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
    bool _7605 = reflections.data[ref_index].intensity > 0.0;
    bool _7611;
    if (_7605)
    {
        _7611 = reflection_accum.w < 1.0;
    }
    else
    {
        _7611 = _7605;
    }
    if (_7611)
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
        float3 _7701 = float3(reflection_uv, reflections.data[ref_index].index);
        float3 _7716 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7701.xy, uint(rint(_7701.z)), level(roughness_lod)).xyz * ((1.0 * reflections.data[ref_index].exposure_normalization) * reflections.data[ref_index].intensity), float3(4.2535293329816107476463022935565e+37));
        float4 reflection;
        reflection.x = _7716.x;
        reflection.y = _7716.y;
        reflection.z = _7716.z;
        reflection.w = reflection_blend;
        float _7726 = reflection.w;
        float4 _7727 = reflection;
        float3 _7729 = _7727.xyz * _7726;
        reflection.x = _7729.x;
        reflection.y = _7729.y;
        reflection.z = _7729.z;
        reflection_accum += reflection;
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
            float3 param_2 = local_amb_vec;
            float2 param_3 = border_size;
            float2 ambient_uv = vec3_to_oct_with_border(param_2, param_3);
            float3 _7787 = float3(ambient_uv, reflections.data[ref_index].index);
            float3 _7796 = fast::min(reflection_atlas.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, _7787.xy, uint(rint(_7787.z)), level(roughness_lod_1)).xyz * (1.0 * reflections.data[ref_index].exposure_normalization), float3(4.2535293329816107476463022935565e+37));
            float4 ambient_out;
            ambient_out.x = _7796.x;
            ambient_out.y = _7796.y;
            ambient_out.z = _7796.z;
            ambient_out.w = ambient_blend;
            float _7806 = ambient_out.w;
            float4 _7807 = ambient_out;
            float3 _7809 = _7807.xyz * _7806;
            ambient_out.x = _7809.x;
            ambient_out.y = _7809.y;
            ambient_out.z = _7809.z;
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
            float _7839 = ambient_out_1.w;
            float4 _7840 = ambient_out_1;
            float3 _7842 = _7840.xyz * _7839;
            ambient_out_1.x = _7842.x;
            ambient_out_1.y = _7842.y;
            ambient_out_1.z = _7842.z;
            ambient_accum += ambient_out_1;
            break;
        }
    }
}

static inline __attribute__((always_inline))
float3 gas_glow(thread const float3& p_vertex, thread const float3& p_normal, thread const uint& p_directional_count, thread const float3& p_ambient, thread const float3& p_albedo, thread const float3& p_up, constant DirectionalLights& directional_lights, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture3d<float> gas_glow_texture, constant GasGlowDataBlock& gas_glow_data)
{
    float4 gu = gas_glow_data.data.u;
    if (any(gu != float4(0.0)))
    {
        float4 gv = gas_glow_data.data.v;
        float4 gw = gas_glow_data.data.w;
        float3x3 to_uvw = transpose(float3x3(float3(gu.xyz), float3(gv.xyz), float3(gw.xyz)));
        float3 uvw0 = (to_uvw * p_vertex) + float3(gu.w, gv.w, gw.w);
        int3 dims = int3(gas_glow_texture.get_width(), gas_glow_texture.get_height(), gas_glow_texture.get_depth());
        float lod_max = float(int(gas_glow_texture.get_num_mip_levels()) - 1);
        if (gas_glow_texture.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, float3(0.5), level(lod_max)).w < 9.9999999747524270787835121154785e-07)
        {
            return p_ambient;
        }
        float3 vdims = float3(dims);
        float vox = 1.0 / (length(gu.xyz) * vdims.x);
        float reach = fast::max(vdims.x, fast::max(vdims.y, vdims.z));
        float out_vox = length(fast::max(fast::max(-uvw0, uvw0 - float3(1.0)), float3(0.0)) * vdims);
        if (out_vox >= (2.0 * reach))
        {
            return p_ambient;
        }
        float fade = 1.0 - smoothstep(reach, 2.0 * reach, out_vox);
        float3 n = p_normal;
        float3 t = fast::normalize(cross((abs(n.y) < 0.9900000095367431640625) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0), n));
        float3 b = cross(n, t);
        float wa = gas_glow_data.data.medium.x;
        float ga = gas_glow_data.data.medium.y;
        float ws = ((1.0 - ga) * wa) / fast::max(1.0 - (ga * wa), 9.9999997473787516355514526367188e-05);
        float k = sqrt(fast::max(1.0 - ws, 0.0));
        float r_inf = (1.0 - k) / (1.0 + k);
        float3 sun_e = float3(0.0);
        for (uint i = 0u; i < p_directional_count; i++)
        {
            sun_e += ((float3(directional_lights.data[i].color) * directional_lights.data[i].energy) * fast::max(dot(p_up, float3(directional_lights.data[i].direction)), 0.0));
        }
        float3 side = (p_ambient + (p_albedo * ((sun_e * 0.3183098733425140380859375) + p_ambient))) * 0.5;
        float3 glow = float3(0.0);
        float vis = 0.0;
        float refl = 0.0;
        float3 _9267;
        for (int c = 0; c < 6; c++)
        {
            float ang = float(c - 1) * 1.256637096405029296875;
            if (c == 0)
            {
                _9267 = n;
            }
            else
            {
                _9267 = (n * 0.5) + (((t * cos(ang)) + (b * sin(ang))) * 0.866025388240814208984375);
            }
            float3 d = _9267;
            float w = (c == 0) ? 0.25 : 0.1500000059604644775390625;
            float3 duvw = to_uvw * d;
            float3 acc = float3(0.0);
            float tau = 0.0;
            float dist = 0.5 * vox;
            for (int s = 0; (s < 16) && (tau < 20.0); s++)
            {
                float dia = fast::max(1.1547005176544189453125 * dist, vox);
                float lod = fast::min(log2(dia / vox), lod_max);
                float3 q = uvw0 + (duvw * dist);
                float3 past = fast::max(fast::max(-q, q - float3(1.0)), float3(0.0)) * vdims;
                if (all(past <= float3((0.5 * dia) / vox)))
                {
                    float4 sm = gas_glow_texture.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, q, level(lod));
                    if (sm.w > 9.9999997473787516355514526367188e-06)
                    {
                        float a = 1.0 - powr(fast::max(1.0 - fast::min(sm.w, 0.999000012874603271484375), 0.001000000047497451305389404296875), (0.5 * dia) / (vox * exp2(lod)));
                        acc += ((sm.xyz * exp(-tau)) * (a / sm.w));
                        tau -= log(fast::max(1.0 - a, 9.9999997473787516355514526367188e-05));
                    }
                }
                else
                {
                    if ((dist * length(duvw)) > 3.0)
                    {
                        break;
                    }
                }
                dist += (0.5 * dia);
            }
            glow += (acc * w);
            float tau_s = ((1.0 - ga) * wa) * tau;
            float tau_a = (1.0 - wa) * tau;
            float total = fast::max(exp((-tau) * (1.0 - ((wa * ga) * ga))), exp(-sqrt((3.0 * tau_a) * (tau_a + tau_s))) / (1.0 + (0.75 * tau_s)));
            vis += (w * total);
            refl += ((w * r_inf) * (1.0 - total));
        }
        return mix(p_ambient, ((p_ambient * vis) + (side * refl)) + glow, float3(fade));
    }
    return p_ambient;
}

static inline __attribute__((always_inline))
float3 F0(thread const float& metallic, thread const float& specular, thread const float3& albedo)
{
    float dielectric = (0.1599999964237213134765625 * specular) * specular;
    return mix(float3(dielectric), albedo, float3(metallic));
}

static inline __attribute__((always_inline))
float3 prefiltered_dfg(thread const float& lod, thread const float& NoV, texture2d<float> dfg, sampler SAMPLER_LINEAR_CLAMP)
{
    return dfg.sample(SAMPLER_LINEAR_CLAMP, float2(NoV, 1.0 - lod), level(0.0)).xyz;
}

static inline __attribute__((always_inline))
float3 get_energy_compensation(thread const float3& f0, thread const float& env)
{
    return float3(1.0) + (f0 * ((1.0 / env) - 1.0));
}

static inline __attribute__((always_inline))
bool sc_use_directional_soft_shadows()
{
    return ((sc_packed_0() >> uint(3)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float quick_hash(thread const float2& pos)
{
    return fract(52.98291778564453125 * fract(dot(pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
uint sc_directional_penumbra_shadow_samples()
{
    return (sc_packed_0() >> uint(26)) & 63u;
}

static inline __attribute__((always_inline))
float sample_directional_soft_shadow(depth2d<float> shadow, thread const float3& pssm_coord, thread const float2& p_tex_scale, thread const float& p_reach, thread const float& p_tan, thread const float& taa_frame_count, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord, sampler SAMPLER_NEAREST_CLAMP)
{
    float range = fast::clamp(1.0 - pssm_coord.z, 0.0, p_reach);
    float2 search = p_tex_scale * range;
    float blocker_count = 0.0;
    float blocker_average = 0.0;
    bool gap_seen = false;
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float samples = float(sc_directional_penumbra_shadow_samples());
    float search_texels = fast::clamp(float(int2(shadow.get_width(), shadow.get_height()).x) * search.x, 1.0, 65536.0);
    float grow = powr(search_texels, 1.0 / fast::max(samples - 1.0, 1.0));
    float2 spin = disk_rotation[0];
    float reach = 0.0;
    for (uint i = 0u; i < sc_directional_penumbra_shadow_samples(); i++)
    {
        float d = float4(shadow.sample(SAMPLER_LINEAR_CLAMP, (pssm_coord.xy + ((spin * reach) * search)), level(0.0))).x;
        if ((d - pssm_coord.z) > (reach * range))
        {
            blocker_average += d;
            blocker_count += 1.0;
        }
        else
        {
            bool _5169 = !gap_seen;
            bool _5183;
            if (_5169)
            {
                _5183 = (d * blocker_count) <= (0.5 * (blocker_average + (pssm_coord.z * blocker_count)));
            }
            else
            {
                _5183 = _5169;
            }
            if (_5183)
            {
                gap_seen = true;
                float cover = ((2.0 * p_tan) * range) * (reach + (2.0 / search_texels));
                bool _5197 = blocker_count > 0.0;
                bool _5206;
                if (_5197)
                {
                    _5206 = (d - pssm_coord.z) > cover;
                }
                else
                {
                    _5206 = _5197;
                }
                if (_5206)
                {
                    d = float4(shadow.sample(SAMPLER_NEAREST_CLAMP, (pssm_coord.xy + ((spin * reach) * search)), level(0.0))).x - pssm_coord.z;
                    gap_seen = d <= (reach * range);
                    if (gap_seen && (d > cover))
                    {
                        return 0.0;
                    }
                }
            }
        }
        spin = float2x2(float2(-0.737369000911712646484375, 0.67549002170562744140625), float2(-0.67549002170562744140625, -0.737369000911712646484375)) * spin;
        reach = powr(grow, (float(i + 1u) + 1.0) - samples);
    }
    if (blocker_count > 0.0)
    {
        blocker_average /= blocker_count;
        float blocker_distance = fast::min(blocker_average - pssm_coord.z, p_reach);
        float2 penumbra = p_tex_scale * blocker_distance;
        float s = 0.0;
        for (uint i_1 = 0u; i_1 < sc_directional_penumbra_shadow_samples(); i_1++)
        {
            float2 k = scene_data_block.data.directional_penumbra_shadow_kernel[i_1].xy;
            float4 _5311 = float4(pssm_coord.xy + ((disk_rotation * k) * penumbra), pssm_coord.z + ((length(k) * 0.5) * blocker_distance), 1.0);
            float4 _5314 = _5311;
            _5314.z = _5311.w;
            s += shadow.sample_compare(shadow_sampler, _5314.xy / _5314.z, _5311.z / _5314.z);
        }
        return s / float(sc_directional_penumbra_shadow_samples());
    }
    else
    {
        return 1.0;
    }
}

static inline __attribute__((always_inline))
float3 directional_receiver_plane(thread const float4x4& p_matrix, thread const float3& p_vertex_ddx, thread const float3& p_vertex_ddy, thread const float2& p_texel, thread const float3& p_light_dir)
{
    float3 du = (p_matrix * float4(p_vertex_ddx, 0.0)).xyz;
    float3 dv = (p_matrix * float4(p_vertex_ddy, 0.0)).xyz;
    float det = (du.x * dv.y) - (du.y * dv.x);
    if (abs(det) < 1.0000000195414813782625560981111e-24)
    {
        return float3(0.0);
    }
    float2 g = float2((dv.y * du.z) - (du.y * dv.z), (du.x * dv.z) - (dv.x * du.z)) / float2(det);
    float uv_per_m = length(float3(p_matrix[0].x, p_matrix[1].x, p_matrix[2].x));
    float z_per_m = length(float3(p_matrix[0].z, p_matrix[1].z, p_matrix[2].z));
    float g_max = (10.0 * z_per_m) / fast::max(uv_per_m, 9.9999999600419720025001879548654e-13);
    float g_len = length(g);
    if (g_len > g_max)
    {
        g *= (g_max / g_len);
    }
    float towards_light = ((p_matrix * float4(p_light_dir, 0.0)).z >= 0.0) ? 1.0 : (-1.0);
    return float3(g, towards_light * dot(p_texel, abs(g)));
}

static inline __attribute__((always_inline))
uint sc_directional_soft_shadow_samples()
{
    return (sc_packed_0() >> uint(20)) & 63u;
}

static inline __attribute__((always_inline))
float sample_directional_pcf_shadow_rp(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float4& coord, thread const float& taa_frame_count, thread const float3& p_plane, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z + p_plane.z;
    if (sc_directional_soft_shadow_samples() == 0u)
    {
        float4 _4717 = float4(pos, depth, 1.0);
        float4 _4720 = _4717;
        _4720.z = _4717.w;
        return shadow.sample_compare(shadow_sampler, _4720.xy / _4720.z, _4717.z / _4720.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_directional_soft_shadow_samples(); i++)
    {
        float2 offset = shadow_pixel_size * (disk_rotation * scene_data_block.data.directional_soft_shadow_kernel[i].xy);
        float4 _4793 = float4(pos + offset, depth + dot(p_plane.xy, offset), 1.0);
        float4 _4796 = _4793;
        _4796.z = _4793.w;
        avg += shadow.sample_compare(shadow_sampler, _4796.xy / _4796.z, _4793.z / _4796.z);
    }
    return avg * (1.0 / float(sc_directional_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
float blur_shadow(thread const float& shadow)
{
    return shadow;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, sampler SAMPLER_LINEAR_CLAMP, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture)
{
    bool _995 = cloud_sky_data.info.x < 0.5;
    bool _1003;
    if (!_995)
    {
        _1003 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _1003 = _995;
    }
    if (_1003)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1020 = any(uv < float2(0.0));
    bool _1027;
    if (!_1020)
    {
        _1027 = any(uv > float2(1.0));
    }
    else
    {
        _1027 = _1020;
    }
    if (_1027)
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
    bool _1177 = all(uv >= float2(0.0));
    bool _1183;
    if (_1177)
    {
        _1183 = all(uv <= float2(1.0));
    }
    else
    {
        _1183 = _1177;
    }
    bool inside = _1183;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _1196;
        if (inside)
        {
            _1196 = proj.xyz * proj.w;
        }
        else
        {
            _1196 = float3(1.0);
        }
        return _1196;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _1215;
    if (inside)
    {
        _1215 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _1215 = 1.0;
    }
    float far_w = _1215;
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
    bool _8783 = any(uvw.xy < float2(0.0));
    bool _8791;
    if (!_8783)
    {
        _8791 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _8791 = _8783;
    }
    bool _8798;
    if (!_8791)
    {
        _8798 = uvw.z < 0.0;
    }
    else
    {
        _8798 = _8791;
    }
    if (_8798)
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
    bool _8903 = any(uvw.xy < float2(0.0));
    bool _8911;
    if (!_8903)
    {
        _8911 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _8911 = _8903;
    }
    bool _8918;
    if (!_8911)
    {
        _8918 = uvw.z <= 0.0;
    }
    else
    {
        _8918 = _8911;
    }
    if (_8918)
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
float V_GGX(thread const float& NdotL, thread const float& NdotV, thread const float& alpha)
{
    float v = 0.5 / mix((2.0 * NdotL) * NdotV, NdotL + NdotV, alpha);
    return v;
}

static inline __attribute__((always_inline))
float SchlickFresnel(thread const float& u)
{
    float m = 1.0 - u;
    float m2 = m * m;
    return (m2 * m2) * m;
}

static inline __attribute__((always_inline))
void light_compute(thread const float3& N, thread const float3& L, thread const float3& V, thread const float& A, thread const float3& light_color, thread const bool& is_directional, thread const float& attenuation, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& specular_amount, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread float3& diffuse_light, thread float3& specular_light)
{
    float NdotL = fast::min(A + dot(N, L), 1.0);
    float cNdotV = fast::max(dot(N, V), 9.9999997473787516355514526367188e-05);
    float cc_attenuation = 1.0;
    if (is_directional || (attenuation > 1.1754943508222875079687365372222e-38))
    {
        float cNdotL = fast::max(NdotL, 0.0);
        float3 H = fast::normalize(V + L);
        float cLdotH = fast::clamp(A + dot(L, H), 0.0, 1.0);
        if (metallic < 1.0)
        {
            float diffuse_brdf_NL = cNdotL * 0.3183098733425140380859375;
            diffuse_light += (((light_color * diffuse_brdf_NL) * attenuation) * cc_attenuation);
        }
        if (roughness > 0.0)
        {
            float cNdotH = fast::clamp(A + dot(N, H), 0.0, 1.0);
            float alpha_ggx = roughness * roughness;
            float param = cNdotH;
            float param_1 = alpha_ggx;
            float3 param_2 = N;
            float3 param_3 = H;
            float D = D_GGX(param, param_1, param_2, param_3);
            float param_4 = cNdotL;
            float param_5 = cNdotV;
            float param_6 = alpha_ggx;
            float G = V_GGX(param_4, param_5, param_6);
            float param_7 = cLdotH;
            float cLdotH5 = SchlickFresnel(param_7);
            float f90 = fast::clamp(dot(f0, float3(16.5)), metallic, 1.0);
            float3 F = f0 + ((float3(f90) - f0) * cLdotH5);
            float3 specular_brdf_NL = (((energy_compensation * cNdotL) * D) * F) * G;
            specular_light += ((((specular_brdf_NL * light_color) * attenuation) * cc_attenuation) * specular_amount);
        }
    }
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
bool sc_use_light_soft_shadows()
{
    return ((sc_packed_0() >> uint(2)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint sc_penumbra_shadow_samples()
{
    return (sc_packed_0() >> uint(14)) & 63u;
}

static inline __attribute__((always_inline))
uint sc_soft_shadow_samples()
{
    return (sc_packed_0() >> uint(8)) & 63u;
}

static inline __attribute__((always_inline))
float sample_omni_pcf_shadow(depth2d<float> shadow, thread const float& blur_scale, thread const float2& coord, thread const float4& uv_rect, thread const float2& flip_offset, thread const float& depth, thread const float& taa_frame_count, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    if (sc_soft_shadow_samples() == 0u)
    {
        float2 pos = (coord * 0.5) + float2(0.5);
        pos = uv_rect.xy + (pos * uv_rect.zw);
        float4 _4929 = float4(pos, depth, 1.0);
        float4 _4932 = _4929;
        _4932.z = _4929.w;
        return shadow.sample_compare(shadow_sampler, _4932.xy / _4932.z, _4929.z / _4932.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    float2 offset_scale = (scene_data_block.data.shadow_atlas_pixel_size * (blur_scale * 2.0)) / uv_rect.zw;
    for (uint i = 0u; i < sc_soft_shadow_samples(); i++)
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
        float4 _5041 = float4(sample_coord, depth, 1.0);
        float4 _5044 = _5041;
        _5044.z = _5041.w;
        avg += shadow.sample_compare(shadow_sampler, _5044.xy / _5044.z, _5041.z / _5044.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
bool sc_use_light_projector()
{
    return ((sc_packed_0() >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_projector_use_mipmaps()
{
    return ((sc_packed_0() >> uint(5)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float gas_cone_depth(thread const float3& p_a, thread const float3& p_b, thread const float& p_end_m, thread const float4& p_gu, thread const float4& p_gv, thread const float4& p_gw, thread const float3& p_dims, thread const float& p_lod_max, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture3d<float> gas_glow_texture)
{
    float3 a = float3(dot(float4(p_a, 1.0), p_gu), dot(float4(p_a, 1.0), p_gv), dot(float4(p_a, 1.0), p_gw));
    float3 b = float3(dot(float4(p_b, 1.0), p_gu), dot(float4(p_b, 1.0), p_gv), dot(float4(p_b, 1.0), p_gw));
    float3 d = b - a;
    float3 inv = (float3(1.0) / (abs(d) + float3(9.9999999392252902907785028219223e-09))) * sign(d + float3(9.9999999600419720025001879548654e-13));
    float3 t0 = (float3(0.0) - a) * inv;
    float3 t1 = (float3(1.0) - a) * inv;
    float len_vox = length(d * p_dims);
    float end_vox = (p_end_m * len_vox) / fast::max(length(p_b - p_a), 9.9999999747524270787835121154785e-07);
    float tn = fast::max(fast::max(fast::max(fast::min(t0.x, t1.x), fast::min(t0.y, t1.y)), fast::min(t0.z, t1.z)), 0.5 / fast::max(len_vox, 9.9999999747524270787835121154785e-07));
    float tf = fast::min(fast::min(fast::min(fast::max(t0.x, t1.x), fast::max(t0.y, t1.y)), fast::max(t0.z, t1.z)), 1.0);
    if (tf <= tn)
    {
        return 0.0;
    }
    float step_vox = (len_vox * (tf - tn)) / 8.0;
    float tau = 0.0;
    for (int s = 0; s < 8; s++)
    {
        float t = mix(tn, tf, (float(s) + 0.5) / 8.0);
        float lod = fast::clamp(log2(fast::max(fast::max(step_vox, end_vox * t), 1.0)), 0.0, p_lod_max);
        float o = gas_glow_texture.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, (a + (d * t)), level(lod)).w;
        tau -= ((step_vox / exp2(lod)) * log(fast::max(1.0 - fast::min(o, 0.999000012874603271484375), 0.001000000047497451305389404296875)));
    }
    return tau;
}

static inline __attribute__((always_inline))
float gas_light_transmittance(thread const float3& p_vertex, thread const float3& p_light, thread const float& p_radius, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture3d<float> gas_glow_texture, constant GasGlowDataBlock& gas_glow_data)
{
    float4 gu = gas_glow_data.data.u;
    if (any(gu != float4(0.0)))
    {
        float4 gv = gas_glow_data.data.v;
        float4 gw = gas_glow_data.data.w;
        float3 dims = float3(int3(gas_glow_texture.get_width(), gas_glow_texture.get_height(), gas_glow_texture.get_depth()));
        float lod_max = float(int(gas_glow_texture.get_num_mip_levels()) - 1);
        if (gas_glow_texture.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, float3(0.5), level(lod_max)).w < 9.9999999747524270787835121154785e-07)
        {
            return 1.0;
        }
        float w = gas_glow_data.data.medium.x;
        float g = gas_glow_data.data.medium.y;
        float3 to_light = p_light - p_vertex;
        float rad = fast::min(p_radius, 0.89999997615814208984375 * length(to_light));
        int n = (rad > 0.00999999977648258209228515625) ? 4 : 1;
        float3 axis = fast::normalize(to_light + float3(9.9999999747524270787835121154785e-07));
        float3 t1 = fast::normalize(cross(axis, (abs(axis.y) < 0.89999997615814208984375) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
        float3 t2 = cross(axis, t1);
        float sum = 0.0;
        float3 _2975;
        float3 _2981;
        float3 _2988;
        float3 _2996;
        for (int j = 0; j < n; j++)
        {
            if (n == 1)
            {
                _2975 = float3(0.0);
            }
            else
            {
                if (j == 0)
                {
                    _2981 = t1;
                }
                else
                {
                    if (j == 1)
                    {
                        _2988 = -t1;
                    }
                    else
                    {
                        if (j == 2)
                        {
                            _2996 = t2;
                        }
                        else
                        {
                            _2996 = -t2;
                        }
                        _2988 = _2996;
                    }
                    _2981 = _2988;
                }
                _2975 = (_2981 * (0.699999988079071044921875 * rad)) - (axis * (0.709999978542327880859375 * rad));
            }
            float3 off = _2975;
            float3 param = p_vertex;
            float3 param_1 = p_light + off;
            float param_2 = rad;
            float4 param_3 = gu;
            float4 param_4 = gv;
            float4 param_5 = gw;
            float3 param_6 = dims;
            float param_7 = lod_max;
            float tau = gas_cone_depth(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, gas_glow_texture);
            float tau_s = ((1.0 - g) * w) * tau;
            float tau_a = (1.0 - w) * tau;
            sum += fast::max(exp((-tau) * (1.0 - ((w * g) * g))), exp(-sqrt((3.0 * tau_a) * (tau_a + tau_s))) / (1.0 + (0.75 * tau_s)));
        }
        return sum / float(n);
    }
    return 1.0;
}

static inline __attribute__((always_inline))
void light_process_omni(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture3d<float> gas_glow_texture, constant GasGlowDataBlock& gas_glow_data, sampler shadow_sampler, thread float4& gl_FragCoord, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas)
{
    float3 light_rel_vec = float3(omni_lights.data[idx].position) - vertex0;
    float light_length = length(light_rel_vec);
    float param = light_length;
    float param_1 = omni_lights.data[idx].inv_radius;
    float param_2 = omni_lights.data[idx].attenuation;
    float omni_attenuation = get_omni_attenuation(param, param_1, param_2);
    float size = 0.0;
    bool _5382 = sc_use_light_soft_shadows();
    bool _5389;
    if (_5382)
    {
        _5389 = omni_lights.data[idx].size > 0.0;
    }
    else
    {
        _5389 = _5382;
    }
    if (_5389)
    {
        float t = omni_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _5410 = omni_attenuation > 1.1754943508222875079687365372222e-38;
    bool _5417;
    if (_5410)
    {
        _5417 = omni_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _5417 = _5410;
    }
    if (_5417)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = omni_lights.data[idx].atlas_rect;
        float4 _5428 = base_uv_rect;
        float2 _5430 = _5428.xy + texel_size;
        base_uv_rect.x = _5430.x;
        base_uv_rect.y = _5430.y;
        float4 _5437 = base_uv_rect;
        float2 _5439 = _5437.zw - (texel_size * 2.0);
        base_uv_rect.z = _5439.x;
        base_uv_rect.w = _5439.y;
        float2 flip_offset = float2(omni_lights.data[idx].direction[0], omni_lights.data[idx].direction[1]);
        float3 _5453;
        if (positional_shadow_offset > 0.0)
        {
            _5453 = fast::normalize(light_rel_vec) * positional_shadow_offset;
        }
        else
        {
            _5453 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _5453;
        float3 local_vert = (omni_lights.data[idx].shadow_matrix * float4(shadow_vertex, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(omni_lights.data[idx].shadow_matrix[0].xyz, omni_lights.data[idx].shadow_matrix[1].xyz, omni_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * omni_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        bool _5507 = sc_use_light_soft_shadows();
        bool _5514;
        if (_5507)
        {
            _5514 = omni_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _5514 = _5507;
        }
        if (_5514)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                if (pos.z >= 0.0)
                {
                    float4 _5633 = uv_rect;
                    float2 _5635 = _5633.xy + flip_offset;
                    uv_rect.x = _5635.x;
                    uv_rect.y = _5635.y;
                }
                pos.z = 1.0 + abs(pos.z);
                float _5646 = pos.z;
                float3 _5647 = pos;
                float2 _5650 = _5647.xy / float2(_5646);
                pos.x = _5650.x;
                pos.y = _5650.y;
                float3 _5655 = pos;
                float2 _5659 = (_5655.xy * 0.5) + float2(0.5);
                pos.x = _5659.x;
                pos.y = _5659.y;
                float3 _5666 = pos;
                float2 _5671 = uv_rect.xy + (_5666.xy * uv_rect.zw);
                pos.x = _5671.x;
                pos.y = _5671.y;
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
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    if (pos_1.z >= 0.0)
                    {
                        float4 _5769 = uv_rect_1;
                        float2 _5771 = _5769.xy + flip_offset;
                        uv_rect_1.x = _5771.x;
                        uv_rect_1.y = _5771.y;
                    }
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _5782 = pos_1.z;
                    float3 _5783 = pos_1;
                    float2 _5786 = _5783.xy / float2(_5782);
                    pos_1.x = _5786.x;
                    pos_1.y = _5786.y;
                    float3 _5791 = pos_1;
                    float2 _5795 = (_5791.xy * 0.5) + float2(0.5);
                    pos_1.x = _5795.x;
                    pos_1.y = _5795.y;
                    float3 _5802 = pos_1;
                    float2 _5807 = uv_rect_1.xy + (_5802.xy * uv_rect_1.zw);
                    pos_1.x = _5807.x;
                    pos_1.y = _5807.y;
                    float4 _5820 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _5823 = _5820;
                    _5823.z = _5820.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _5823.xy / _5823.z, _5820.z / _5823.z);
                }
                shadow /= float(sc_penumbra_shadow_samples());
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
                float4 _5853 = uv_rect_2;
                float2 _5855 = _5853.xy + flip_offset;
                uv_rect_2.x = _5855.x;
                uv_rect_2.y = _5855.y;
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, scene_data_block, shadow_sampler, gl_FragCoord), omni_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(omni_lights.data[idx].color);
    bool _5913 = sc_use_light_projector();
    bool _5922;
    if (_5913)
    {
        _5922 = any(omni_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _5922 = _5913;
    }
    if (_5922)
    {
        float3 local_v = (omni_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        local_v = fast::normalize(local_v);
        float4 atlas_rect = omni_lights.data[idx].projector_rect;
        if (local_v.z >= 0.0)
        {
            atlas_rect.y += atlas_rect.w;
        }
        local_v.z = 1.0 + abs(local_v.z);
        float _5959 = local_v.z;
        float3 _5960 = local_v;
        float2 _5963 = _5960.xy / float2(_5959);
        local_v.x = _5963.x;
        local_v.y = _5963.y;
        float3 _5968 = local_v;
        float2 _5972 = (_5968.xy * 0.5) + float2(0.5);
        local_v.x = _5972.x;
        local_v.y = _5972.y;
        float2 proj_uv = local_v.xy * atlas_rect.zw;
        float2 texel_size_1 = float2(1.0) / float2(int2(decal_atlas_srgb.get_width(), decal_atlas_srgb.get_height()));
        proj_uv = fast::clamp(proj_uv, texel_size_1 * 0.5, atlas_rect.zw - (texel_size_1 * 0.5));
        if (sc_projector_use_mipmaps())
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
            float _6034 = local_v_ddx.z;
            float3 _6035 = local_v_ddx;
            float2 _6038 = _6035.xy / float2(_6034);
            local_v_ddx.x = _6038.x;
            local_v_ddx.y = _6038.y;
            float3 _6043 = local_v_ddx;
            float2 _6047 = (_6043.xy * 0.5) + float2(0.5);
            local_v_ddx.x = _6047.x;
            local_v_ddx.y = _6047.y;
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
            float _6090 = local_v_ddy.z;
            float3 _6091 = local_v_ddy;
            float2 _6094 = _6091.xy / float2(_6090);
            local_v_ddy.x = _6094.x;
            local_v_ddy.y = _6094.y;
            float3 _6099 = local_v_ddy;
            float2 _6103 = (_6099.xy * 0.5) + float2(0.5);
            local_v_ddy.x = _6103.x;
            local_v_ddy.y = _6103.y;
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
    if (omni_attenuation > 1.1754943508222875079687365372222e-38)
    {
        float3 param_10 = vertex0;
        float3 param_11 = float3(omni_lights.data[idx].position);
        float param_12 = omni_lights.data[idx].size;
        shadow *= gas_light_transmittance(param_10, param_11, param_12, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, gas_glow_texture, gas_glow_data);
    }
    float3 param_13 = normal;
    float3 param_14 = light_rel_vec_norm;
    float3 param_15 = eye_vec;
    float param_16 = size;
    float3 param_17 = color;
    bool param_18 = false;
    float param_19 = omni_attenuation * shadow;
    float3 param_20 = f0;
    float param_21 = roughness;
    float param_22 = metallic;
    float param_23 = omni_lights.data[idx].specular_amount;
    float3 param_24 = albedo;
    float param_25 = alpha;
    float2 param_26 = screen_uv;
    float3 param_27 = energy_compensation;
    float3 param_28 = diffuse_light;
    float3 param_29 = specular_light;
    light_compute(param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29);
    alpha = param_25;
    diffuse_light = param_28;
    specular_light = param_29;
}

static inline __attribute__((always_inline))
float sample_pcf_shadow(depth2d<float> shadow, thread const float2& shadow_pixel_size, thread const float3& coord, thread const float& taa_frame_count, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord)
{
    float2 pos = coord.xy;
    float depth = coord.z;
    if (sc_soft_shadow_samples() == 0u)
    {
        float4 _4826 = float4(pos, depth, 1.0);
        float4 _4829 = _4826;
        _4829.z = _4826.w;
        return shadow.sample_compare(shadow_sampler, _4829.xy / _4829.z, _4826.z / _4829.z);
    }
    float2 param = gl_FragCoord.xy + float2(taa_frame_count * 5.588237762451171875);
    float r = (quick_hash(param) * 2.0) * 3.1415927410125732421875;
    float sr = sin(r);
    float cr = cos(r);
    float2x2 disk_rotation = float2x2(float2(float2(cr, -sr)), float2(float2(sr, cr)));
    float avg = 0.0;
    for (uint i = 0u; i < sc_soft_shadow_samples(); i++)
    {
        float4 _4890 = float4(pos + (shadow_pixel_size * (disk_rotation * scene_data_block.data.soft_shadow_kernel[i].xy)), depth, 1.0);
        float4 _4893 = _4890;
        _4893.z = _4890.w;
        avg += shadow.sample_compare(shadow_sampler, _4893.xy / _4893.z, _4890.z / _4893.z);
    }
    return avg * (1.0 / float(sc_soft_shadow_samples()));
}

static inline __attribute__((always_inline))
void light_process_spot(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread float3& diffuse_light, thread float3& specular_light, thread float& positional_shadow_offset, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture3d<float> gas_glow_texture, constant GasGlowDataBlock& gas_glow_data, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights)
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
    bool _6275 = sc_use_light_soft_shadows();
    bool _6282;
    if (_6275)
    {
        _6282 = spot_lights.data[idx].size > 0.0;
    }
    else
    {
        _6282 = _6275;
    }
    if (_6282)
    {
        float t = spot_lights.data[idx].size / fast::max(0.001000000047497451305389404296875, light_length);
        size = 1.0 / sqrt(1.0 + (t * t));
        size = fast::max(1.0 - size, 0.0);
    }
    float shadow = 1.0;
    bool _6303 = spot_attenuation > 1.1754943508222875079687365372222e-38;
    bool _6310;
    if (_6303)
    {
        _6310 = spot_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6310 = _6303;
    }
    if (_6310)
    {
        float3 normal_bias = ((normal * light_length) * spot_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(normal, light_rel_vec_norm)));
        float3 _6331;
        if (positional_shadow_offset > 0.0)
        {
            _6331 = light_rel_vec_norm * positional_shadow_offset;
        }
        else
        {
            _6331 = float3(0.0);
        }
        float3 shadow_vertex = vertex0 + _6331;
        float4 v = float4(shadow_vertex + normal_bias, 1.0);
        float4 splane = spot_lights.data[idx].shadow_matrix * v;
        splane.z += spot_lights.data[idx].shadow_bias;
        splane /= float4(splane.w);
        bool _6366 = sc_use_light_soft_shadows();
        bool _6373;
        if (_6366)
        {
            _6373 = spot_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _6373 = _6366;
        }
        if (_6373)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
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
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 suv_1 = shadow_uv + ((disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy) * uv_size);
                    suv_1 = fast::clamp(suv_1, spot_lights.data[idx].atlas_rect.xy, clamp_max);
                    float4 _6552 = float4(suv_1, splane.z, 1.0);
                    float4 _6555 = _6552;
                    _6555.z = _6552.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _6555.xy / _6555.z, _6552.z / _6555.z);
                }
                shadow /= float(sc_penumbra_shadow_samples());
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
            shadow = mix(1.0, sample_pcf_shadow(shadow_atlas, param_4, param_5, param_6, scene_data_block, shadow_sampler, gl_FragCoord), spot_lights.data[idx].shadow_opacity);
        }
    }
    float3 color = float3(spot_lights.data[idx].color);
    bool _6610 = sc_use_light_projector();
    bool _6618;
    if (_6610)
    {
        _6618 = any(spot_lights.data[idx].projector_rect != float4(0.0));
    }
    else
    {
        _6618 = _6610;
    }
    if (_6618)
    {
        float4 splane_1 = spot_lights.data[idx].shadow_matrix * float4(vertex0, 1.0);
        splane_1 /= float4(splane_1.w);
        float2 proj_uv = splane_1.xy * spot_lights.data[idx].projector_rect.zw;
        if (sc_projector_use_mipmaps())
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
    if (spot_attenuation > 1.1754943508222875079687365372222e-38)
    {
        float3 param_7 = vertex0;
        float3 param_8 = float3(spot_lights.data[idx].position);
        float param_9 = spot_lights.data[idx].size;
        shadow *= gas_light_transmittance(param_7, param_8, param_9, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, gas_glow_texture, gas_glow_data);
    }
    float3 param_10 = normal;
    float3 param_11 = light_rel_vec_norm;
    float3 param_12 = eye_vec;
    float param_13 = size;
    float3 param_14 = color;
    bool param_15 = false;
    float param_16 = spot_attenuation * shadow;
    float3 param_17 = f0;
    float param_18 = roughness;
    float param_19 = metallic;
    float param_20 = spot_lights.data[idx].specular_amount;
    float3 param_21 = albedo;
    float param_22 = alpha;
    float2 param_23 = screen_uv;
    float3 param_24 = energy_compensation;
    float3 param_25 = diffuse_light;
    float3 param_26 = specular_light;
    light_compute(param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26);
    alpha = param_22;
    diffuse_light = param_25;
    specular_light = param_26;
}

static inline __attribute__((always_inline))
bool sc_cluster_has_area_light()
{
    return ((sc_packed_1() >> uint(5)) & 1u) != 0u;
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
    float _3100;
    if (p_x >= 0.0)
    {
        _3100 = res;
    }
    else
    {
        _3100 = 3.1415927410125732421875 - res;
    }
    return _3100;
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
void light_process_area(thread const uint& idx, thread const float3& vertex0, thread const float3& eye_vec, thread const float3& normal, thread const float3& vertex_ddx, thread const float3& vertex_ddy, thread const float3& f0, thread const float& roughness, thread const float& metallic, thread const float& taa_frame_count, thread const float3& albedo, thread const float& alpha, thread const float2& screen_uv, thread const float3& energy_compensation, thread float3& diffuse_light, thread float3& specular_light, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, sampler shadow_sampler, thread float4& gl_FragCoord, depth2d<float> shadow_atlas, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr)
{
    float EPSILON = 1.0000000116860974230803549289703e-07;
    float3 area_width = float3(area_lights.data[idx].area_width);
    float3 area_height = float3(area_lights.data[idx].area_height);
    bool _6816 = dot(area_width, area_width) < EPSILON;
    bool _6825;
    if (!_6816)
    {
        _6825 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _6825 = _6816;
    }
    if (_6825)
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
    bool _6926 = light_attenuation_raw > 1.1754943508222875079687365372222e-38;
    bool _6933;
    if (_6926)
    {
        _6933 = area_lights.data[idx].shadow_opacity > 0.001000000047497451305389404296875;
    }
    else
    {
        _6933 = _6926;
    }
    if (_6933)
    {
        float2 texel_size = scene_data_block.data.shadow_atlas_pixel_size;
        float4 base_uv_rect = area_lights.data[idx].atlas_rect;
        float4 _6944 = base_uv_rect;
        float2 _6946 = _6944.xy + texel_size;
        base_uv_rect.x = _6946.x;
        base_uv_rect.y = _6946.y;
        float4 _6953 = base_uv_rect;
        float2 _6955 = _6953.zw - (texel_size * 2.0);
        base_uv_rect.z = _6955.x;
        base_uv_rect.w = _6955.y;
        float3 local_vert = (area_lights.data[idx].shadow_matrix * float4(vertex0, 1.0)).xyz;
        float shadow_len = length(local_vert);
        float3 shadow_dir = fast::normalize(local_vert);
        float3 local_normal = fast::normalize(float3x3(area_lights.data[idx].shadow_matrix[0].xyz, area_lights.data[idx].shadow_matrix[1].xyz, area_lights.data[idx].shadow_matrix[2].xyz) * normal);
        float3 normal_bias = (local_normal * area_lights.data[idx].shadow_normal_bias) * (1.0 - abs(dot(local_normal, shadow_dir)));
        float inv_center_range = area_lights.data[idx].cone_attenuation;
        bool _7007 = sc_use_light_soft_shadows();
        bool _7014;
        if (_7007)
        {
            _7014 = area_lights.data[idx].soft_shadow_size > 0.0;
        }
        else
        {
            _7014 = _7007;
        }
        if (_7014)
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
            for (uint i = 0u; i < sc_penumbra_shadow_samples(); i++)
            {
                float2 disk = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i].xy;
                float3 pos = (local_vert + (tangent * disk.x)) + (bitangent * disk.y);
                pos = fast::normalize(pos);
                float4 uv_rect = base_uv_rect;
                pos.z = 1.0 + abs(pos.z);
                float _7130 = pos.z;
                float3 _7131 = pos;
                float2 _7134 = _7131.xy / float2(_7130);
                pos.x = _7134.x;
                pos.y = _7134.y;
                float3 _7139 = pos;
                float2 _7143 = (_7139.xy * 0.5) + float2(0.5);
                pos.x = _7143.x;
                pos.y = _7143.y;
                float3 _7150 = pos;
                float2 _7155 = uv_rect.xy + (_7150.xy * uv_rect.zw);
                pos.x = _7155.x;
                pos.y = _7155.y;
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
                for (uint i_1 = 0u; i_1 < sc_penumbra_shadow_samples(); i_1++)
                {
                    float2 disk_1 = disk_rotation * scene_data_block.data.penumbra_shadow_kernel[i_1].xy;
                    float3 pos_1 = (local_vert + (tangent * disk_1.x)) + (bitangent * disk_1.y);
                    pos_1 = fast::normalize(pos_1);
                    pos_1 = fast::normalize(pos_1 + normal_bias);
                    float4 uv_rect_1 = base_uv_rect;
                    pos_1.z = 1.0 + abs(pos_1.z);
                    float _7250 = pos_1.z;
                    float3 _7251 = pos_1;
                    float2 _7254 = _7251.xy / float2(_7250);
                    pos_1.x = _7254.x;
                    pos_1.y = _7254.y;
                    float3 _7259 = pos_1;
                    float2 _7263 = (_7259.xy * 0.5) + float2(0.5);
                    pos_1.x = _7263.x;
                    pos_1.y = _7263.y;
                    float3 _7270 = pos_1;
                    float2 _7275 = uv_rect_1.xy + (_7270.xy * uv_rect_1.zw);
                    pos_1.x = _7275.x;
                    pos_1.y = _7275.y;
                    float4 _7288 = float4(pos_1.xy, z_norm, 1.0);
                    float4 _7291 = _7288;
                    _7291.z = _7288.w;
                    shadow += shadow_atlas.sample_compare(shadow_sampler, _7291.xy / _7291.z, _7288.z / _7291.z);
                }
                shadow /= float(sc_penumbra_shadow_samples());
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
            shadow = mix(1.0, sample_omni_pcf_shadow(shadow_atlas, param_4, param_5, param_6, param_7, param_8, param_9, scene_data_block, shadow_sampler, gl_FragCoord), area_lights.data[idx].shadow_opacity);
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
    if (metallic < 1.0)
    {
        diffuse_light += ((((ltc_diffuse_tex_color * ltc_diffuse) * color) * light_attenuation_ltc) * cc_attenuation);
    }
    float3 spec = ((ltc_specular_tex_color * ltc_specular) * color) * fresnel_color;
    specular_light += (((spec * specular_amount) * light_attenuation_ltc) * cc_attenuation);
}

static inline __attribute__((always_inline))
float2 camera_motion(thread const SceneData& p_scene_data, thread const float2& p_view_uv, thread const float& p_depth, constant SceneDataBlock& scene_data_block)
{
    float4x4 inv_projection = p_scene_data.inv_projection_matrix;
    float4x4 prev_projection = scene_data_block.prev_data.projection_matrix;
    float2 position_clip = (p_view_uv * 2.0) - float2(1.0);
    float4 view = inv_projection * float4(position_clip, p_depth, 1.0);
    float3x4 xform = p_scene_data.inv_view_matrix;
    float3x4 prev_xform = scene_data_block.prev_data.inv_view_matrix;
    float3 travel = float3(xform[0].w - prev_xform[0].w, xform[1].w - prev_xform[1].w, xform[2].w - prev_xform[2].w);
    float3 from_prev = (float4(view.xyz / float3(view.w), 0.0) * xform) + travel;
    float3 prev_view = float3x3(float3(prev_xform[0].xyz), float3(prev_xform[1].xyz), float3(prev_xform[2].xyz)) * from_prev;
    float4 prev_position = prev_projection * float4(prev_view, 1.0);
    if (prev_position.w <= 0.0)
    {
        return float2(0.0);
    }
    return (((prev_position.xy / float2(prev_position.w)) - scene_data_block.prev_data.taa_jitter) - (position_clip - p_scene_data.taa_jitter)) * 0.5;
}

static inline __attribute__((always_inline))
void fragment_shader(thread const SceneData& scene_data, thread float& global_shadow_texel, thread float& positional_shadow_offset, texture2d<float> dfg, sampler SAMPLER_LINEAR_CLAMP, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, constant VoxelGIs& voxel_gi_instances, constant array<texture3d<float>, 8>& voxel_gi_textures, constant SDFGI& sdfgi, texture3d<float> sdfgi_occlusion_cascades, texture2d_array<float> sdfgi_lightprobe_texture, texture3d<float> gas_glow_texture, constant GasGlowDataBlock& gas_glow_data, sampler shadow_sampler, thread float4& gl_FragCoord, sampler SAMPLER_NEAREST_CLAMP, const device OmniLights& __restrict omni_lights, depth2d<float> shadow_atlas, const device SpotLights& __restrict spot_lights, const device AreaLights& __restrict area_lights, texture2d<float> area_light_atlas, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> ltc_lut1, sampler ltc_lut1Smplr, texture2d<float> ltc_lut2, sampler ltc_lut2Smplr, const device ReflectionProbeData& __restrict reflections, texture2d_array<float> reflection_atlas, constant ImplementationDataBlock& implementation_data_block, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise, texture2d<float> radiance_octmap, const device ClusterBuffer& __restrict cluster_buffer, texture3d<float> volume_shadow_texture, texture2d<float> smoke_shadow_a, texture2d<float> smoke_shadow_b, thread uint& instance_index_interp, thread float3& vertex_interp, const device InstanceDataBuffer& __restrict instances, thread float3& normal_interp, thread float2& uv_interp, texture2d<float> m_texture_albedo, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_texture_metallic, texture2d<float> m_texture_roughness, const device Decals& __restrict decals, sampler decal_sampler, texture2d<float> decal_atlas, texture3d<float> pt_light_cache_irradiance, texture3d<float> pt_light_cache_direction, thread bool& gl_FrontFacing, texture2d<float> normal_roughness_buffer, texture2d<float> ambient_buffer, texture2d<float> reflection_buffer, texture2d<float> ao_buffer, texture2d<float> ssil_buffer, texture2d<float> ssr_mip_level_buffer, texture2d<float> ssr_buffer, depth2d<float> directional_shadow_atlas, texture2d<float> screen_space_shadow, thread float4& diffuse_buffer, thread float4& specular_buffer, thread float4& screen_position, thread float4& prev_screen_position, thread float4& motion_vector)
{
    global_shadow_texel = scene_data.shadow_texel;
    uint instance_index = instance_index_interp & 16777215u;
    uint record_fade = instance_index_interp >> 24u;
    bool _9505 = record_fade != 0u;
    bool _9510;
    if (_9505)
    {
        _9510 = !prepass_cut_done();
    }
    else
    {
        _9510 = _9505;
    }
    if (_9510)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _9532;
        if ((record_fade & 128u) != 0u)
        {
            _9532 = threshold >= share;
        }
        else
        {
            _9532 = threshold < share;
        }
        if (_9532)
        {
            discard_fragment();
        }
    }
    float3 vertex0 = vertex_interp;
    float3 eye_offset = float3(0.0);
    float3 view_highp = -fast::normalize(vertex_interp);
    float3 albedo_highp = float3(1.0);
    float3 backlight = float3(0.0);
    float4 transmittance_color = float4(0.0, 0.0, 0.0, 1.0);
    float transmittance_depth = 0.0;
    float transmittance_boost = 0.0;
    float metallic_highp = 0.0;
    float specular = 0.5;
    float3 emission = float3(0.0);
    float emission_indirect = 1.0;
    float4 bake_output0 = float4(0.0);
    float4 bake_output1 = float4(0.0);
    float4 bake_output2 = float4(0.0);
    float4 bake_output3 = float4(0.0);
    float bake_output4 = 0.0;
    uint2 page_feedback = uint2(0u);
    float transmission = 0.0;
    float ior = 0.0;
    float3 absorption = float3(0.0);
    float3 scattering = float3(0.0);
    float scattering_anisotropy = 0.0;
    float hair = 0.0;
    float3 hair_absorption = float3(-1.0);
    float2 hair_roughness = float2(0.300000011920928955078125);
    float roughness_highp = 1.0;
    float rim = 0.0;
    float rim_tint = 0.0;
    float clearcoat = 0.0;
    float clearcoat_roughness = 0.0;
    float3 specular_normal = float3(0.0);
    float anisotropy = 0.0;
    float2 anisotropy_flow = float2(1.0, 0.0);
    float3 energy_compensation = float3(1.0);
    float4 fog = float4(0.0, 0.0, 0.0, 1.0);
    float ao = 1.0;
    float ao_light_affect = 0.0;
    float alpha_highp = float(instances.data[instance_index].flags >> uint(24)) / 255.0;
    if (sc_dither_fade())
    {
        float2 p = gl_FragCoord.xy + float2(5.588237762451171875 * float(uint(scene_data.taa_frame_count) & 63u));
        float _noise = fract(52.98291778564453125 * fract(dot(p, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        if (_noise >= alpha_highp)
        {
            discard_fragment();
        }
        alpha_highp = 1.0;
    }
    float3 binormal = float3(0.0);
    float3 tangent = float3(0.0);
    float3 normal_highp = normal_interp;
    float2 uv = uv_interp;
    float normal_map_depth = 1.0;
    float2 screen_uv = (gl_FragCoord.xy * implementation_data_block.data.frag_coord_scale) * scene_data.screen_pixel_size;
    float2 buffer_uv_scale = float2(scene_data.buffer_uv_scale_x, scene_data.buffer_uv_scale_y);
    float2 buffer_uv = fast::min(screen_uv * buffer_uv_scale, buffer_uv_scale - (scene_data.screen_pixel_size * 0.5));
    float sss_strength = 0.0;
    float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data.inv_view_matrix[0]), float4(scene_data.inv_view_matrix[1]), float4(scene_data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 read_model_matrix = transpose(float4x4(float4(instances.data[instance_index].transform[0]), float4(instances.data[instance_index].transform[1]), float4(instances.data[instance_index].transform[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float directional_shadow_offset = 0.0;
    float sun_shadow = 1.0;
    float3x3 model_normal_matrix;
    if ((instances.data[instance_index].flags & 16u) != 0u)
    {
        model_normal_matrix = transpose(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)));
    }
    else
    {
        model_normal_matrix = float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz);
    }
    float4x4 read_view_matrix = transpose(float4x4(float4(scene_data.view_matrix[0]), float4(scene_data.view_matrix[1]), float4(scene_data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float2 read_viewport_size = scene_data.viewport_size * float2(scene_data.buffer_uv_scale_x, scene_data.buffer_uv_scale_y);
    bool _9800 = !((scene_data_block.data.flags & 128u) != 0u);
    bool _9808;
    if (_9800)
    {
        _9808 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _9808 = _9800;
    }
    bool _9829;
    if (_9808)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = scene_data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _9829 = m_camera_cutout_discard(param, param_1, param_2, param_3, global_shader_uniforms, material);
    }
    else
    {
        _9829 = _9808;
    }
    if (_9829)
    {
        discard_fragment();
    }
    float2 m_base_uv = uv_interp;
    float4 m_albedo_tex = m_texture_albedo.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv);
    albedo_highp = material.m_albedo.xyz * m_albedo_tex.xyz;
    float m_metallic_tex = dot(m_texture_metallic.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv), material.m_metallic_texture_channel);
    metallic_highp = m_metallic_tex * material.m_metallic;
    specular = material.m_specular;
    float4 m_roughness_texture_channel = float4(1.0, 0.0, 0.0, 0.0);
    float m_roughness_tex = dot(m_texture_roughness.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_base_uv), m_roughness_texture_channel);
    roughness_highp = m_roughness_tex * material.m_roughness;
    float roughness = roughness_highp;
    float metallic = metallic_highp;
    float3 albedo = albedo_highp;
    float alpha = alpha_highp;
    float3 normal = normal_highp;
    float3 view = view_highp;
    float3 geo_normal = fast::normalize(normal);
    normal = geo_normal;
    float4 volumetric_fog = float4(0.0, 0.0, 0.0, 1.0);
    if ((scene_data.flags & 16u) != 0u)
    {
        SceneData _9906;
        _9906.projection_matrix = scene_data_block.data.projection_matrix;
        _9906.inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
        _9906.inv_view_matrix = scene_data_block.data.inv_view_matrix;
        _9906.view_matrix = scene_data_block.data.view_matrix;
        _9906.projection_matrix_view[0] = scene_data_block.data.projection_matrix_view[0];
        _9906.projection_matrix_view[1] = scene_data_block.data.projection_matrix_view[1];
        _9906.inv_projection_matrix_view[0] = scene_data_block.data.inv_projection_matrix_view[0];
        _9906.inv_projection_matrix_view[1] = scene_data_block.data.inv_projection_matrix_view[1];
        _9906.eye_offset[0] = scene_data_block.data.eye_offset[0];
        _9906.eye_offset[1] = scene_data_block.data.eye_offset[1];
        _9906.main_cam_inv_view_matrix = scene_data_block.data.main_cam_inv_view_matrix;
        _9906.viewport_size = scene_data_block.data.viewport_size;
        _9906.screen_pixel_size = scene_data_block.data.screen_pixel_size;
        _9906.directional_penumbra_shadow_kernel[0] = scene_data_block.data.directional_penumbra_shadow_kernel[0];
        _9906.directional_penumbra_shadow_kernel[1] = scene_data_block.data.directional_penumbra_shadow_kernel[1];
        _9906.directional_penumbra_shadow_kernel[2] = scene_data_block.data.directional_penumbra_shadow_kernel[2];
        _9906.directional_penumbra_shadow_kernel[3] = scene_data_block.data.directional_penumbra_shadow_kernel[3];
        _9906.directional_penumbra_shadow_kernel[4] = scene_data_block.data.directional_penumbra_shadow_kernel[4];
        _9906.directional_penumbra_shadow_kernel[5] = scene_data_block.data.directional_penumbra_shadow_kernel[5];
        _9906.directional_penumbra_shadow_kernel[6] = scene_data_block.data.directional_penumbra_shadow_kernel[6];
        _9906.directional_penumbra_shadow_kernel[7] = scene_data_block.data.directional_penumbra_shadow_kernel[7];
        _9906.directional_penumbra_shadow_kernel[8] = scene_data_block.data.directional_penumbra_shadow_kernel[8];
        _9906.directional_penumbra_shadow_kernel[9] = scene_data_block.data.directional_penumbra_shadow_kernel[9];
        _9906.directional_penumbra_shadow_kernel[10] = scene_data_block.data.directional_penumbra_shadow_kernel[10];
        _9906.directional_penumbra_shadow_kernel[11] = scene_data_block.data.directional_penumbra_shadow_kernel[11];
        _9906.directional_penumbra_shadow_kernel[12] = scene_data_block.data.directional_penumbra_shadow_kernel[12];
        _9906.directional_penumbra_shadow_kernel[13] = scene_data_block.data.directional_penumbra_shadow_kernel[13];
        _9906.directional_penumbra_shadow_kernel[14] = scene_data_block.data.directional_penumbra_shadow_kernel[14];
        _9906.directional_penumbra_shadow_kernel[15] = scene_data_block.data.directional_penumbra_shadow_kernel[15];
        _9906.directional_penumbra_shadow_kernel[16] = scene_data_block.data.directional_penumbra_shadow_kernel[16];
        _9906.directional_penumbra_shadow_kernel[17] = scene_data_block.data.directional_penumbra_shadow_kernel[17];
        _9906.directional_penumbra_shadow_kernel[18] = scene_data_block.data.directional_penumbra_shadow_kernel[18];
        _9906.directional_penumbra_shadow_kernel[19] = scene_data_block.data.directional_penumbra_shadow_kernel[19];
        _9906.directional_penumbra_shadow_kernel[20] = scene_data_block.data.directional_penumbra_shadow_kernel[20];
        _9906.directional_penumbra_shadow_kernel[21] = scene_data_block.data.directional_penumbra_shadow_kernel[21];
        _9906.directional_penumbra_shadow_kernel[22] = scene_data_block.data.directional_penumbra_shadow_kernel[22];
        _9906.directional_penumbra_shadow_kernel[23] = scene_data_block.data.directional_penumbra_shadow_kernel[23];
        _9906.directional_penumbra_shadow_kernel[24] = scene_data_block.data.directional_penumbra_shadow_kernel[24];
        _9906.directional_penumbra_shadow_kernel[25] = scene_data_block.data.directional_penumbra_shadow_kernel[25];
        _9906.directional_penumbra_shadow_kernel[26] = scene_data_block.data.directional_penumbra_shadow_kernel[26];
        _9906.directional_penumbra_shadow_kernel[27] = scene_data_block.data.directional_penumbra_shadow_kernel[27];
        _9906.directional_penumbra_shadow_kernel[28] = scene_data_block.data.directional_penumbra_shadow_kernel[28];
        _9906.directional_penumbra_shadow_kernel[29] = scene_data_block.data.directional_penumbra_shadow_kernel[29];
        _9906.directional_penumbra_shadow_kernel[30] = scene_data_block.data.directional_penumbra_shadow_kernel[30];
        _9906.directional_penumbra_shadow_kernel[31] = scene_data_block.data.directional_penumbra_shadow_kernel[31];
        _9906.directional_soft_shadow_kernel[0] = scene_data_block.data.directional_soft_shadow_kernel[0];
        _9906.directional_soft_shadow_kernel[1] = scene_data_block.data.directional_soft_shadow_kernel[1];
        _9906.directional_soft_shadow_kernel[2] = scene_data_block.data.directional_soft_shadow_kernel[2];
        _9906.directional_soft_shadow_kernel[3] = scene_data_block.data.directional_soft_shadow_kernel[3];
        _9906.directional_soft_shadow_kernel[4] = scene_data_block.data.directional_soft_shadow_kernel[4];
        _9906.directional_soft_shadow_kernel[5] = scene_data_block.data.directional_soft_shadow_kernel[5];
        _9906.directional_soft_shadow_kernel[6] = scene_data_block.data.directional_soft_shadow_kernel[6];
        _9906.directional_soft_shadow_kernel[7] = scene_data_block.data.directional_soft_shadow_kernel[7];
        _9906.directional_soft_shadow_kernel[8] = scene_data_block.data.directional_soft_shadow_kernel[8];
        _9906.directional_soft_shadow_kernel[9] = scene_data_block.data.directional_soft_shadow_kernel[9];
        _9906.directional_soft_shadow_kernel[10] = scene_data_block.data.directional_soft_shadow_kernel[10];
        _9906.directional_soft_shadow_kernel[11] = scene_data_block.data.directional_soft_shadow_kernel[11];
        _9906.directional_soft_shadow_kernel[12] = scene_data_block.data.directional_soft_shadow_kernel[12];
        _9906.directional_soft_shadow_kernel[13] = scene_data_block.data.directional_soft_shadow_kernel[13];
        _9906.directional_soft_shadow_kernel[14] = scene_data_block.data.directional_soft_shadow_kernel[14];
        _9906.directional_soft_shadow_kernel[15] = scene_data_block.data.directional_soft_shadow_kernel[15];
        _9906.directional_soft_shadow_kernel[16] = scene_data_block.data.directional_soft_shadow_kernel[16];
        _9906.directional_soft_shadow_kernel[17] = scene_data_block.data.directional_soft_shadow_kernel[17];
        _9906.directional_soft_shadow_kernel[18] = scene_data_block.data.directional_soft_shadow_kernel[18];
        _9906.directional_soft_shadow_kernel[19] = scene_data_block.data.directional_soft_shadow_kernel[19];
        _9906.directional_soft_shadow_kernel[20] = scene_data_block.data.directional_soft_shadow_kernel[20];
        _9906.directional_soft_shadow_kernel[21] = scene_data_block.data.directional_soft_shadow_kernel[21];
        _9906.directional_soft_shadow_kernel[22] = scene_data_block.data.directional_soft_shadow_kernel[22];
        _9906.directional_soft_shadow_kernel[23] = scene_data_block.data.directional_soft_shadow_kernel[23];
        _9906.directional_soft_shadow_kernel[24] = scene_data_block.data.directional_soft_shadow_kernel[24];
        _9906.directional_soft_shadow_kernel[25] = scene_data_block.data.directional_soft_shadow_kernel[25];
        _9906.directional_soft_shadow_kernel[26] = scene_data_block.data.directional_soft_shadow_kernel[26];
        _9906.directional_soft_shadow_kernel[27] = scene_data_block.data.directional_soft_shadow_kernel[27];
        _9906.directional_soft_shadow_kernel[28] = scene_data_block.data.directional_soft_shadow_kernel[28];
        _9906.directional_soft_shadow_kernel[29] = scene_data_block.data.directional_soft_shadow_kernel[29];
        _9906.directional_soft_shadow_kernel[30] = scene_data_block.data.directional_soft_shadow_kernel[30];
        _9906.directional_soft_shadow_kernel[31] = scene_data_block.data.directional_soft_shadow_kernel[31];
        _9906.penumbra_shadow_kernel[0] = scene_data_block.data.penumbra_shadow_kernel[0];
        _9906.penumbra_shadow_kernel[1] = scene_data_block.data.penumbra_shadow_kernel[1];
        _9906.penumbra_shadow_kernel[2] = scene_data_block.data.penumbra_shadow_kernel[2];
        _9906.penumbra_shadow_kernel[3] = scene_data_block.data.penumbra_shadow_kernel[3];
        _9906.penumbra_shadow_kernel[4] = scene_data_block.data.penumbra_shadow_kernel[4];
        _9906.penumbra_shadow_kernel[5] = scene_data_block.data.penumbra_shadow_kernel[5];
        _9906.penumbra_shadow_kernel[6] = scene_data_block.data.penumbra_shadow_kernel[6];
        _9906.penumbra_shadow_kernel[7] = scene_data_block.data.penumbra_shadow_kernel[7];
        _9906.penumbra_shadow_kernel[8] = scene_data_block.data.penumbra_shadow_kernel[8];
        _9906.penumbra_shadow_kernel[9] = scene_data_block.data.penumbra_shadow_kernel[9];
        _9906.penumbra_shadow_kernel[10] = scene_data_block.data.penumbra_shadow_kernel[10];
        _9906.penumbra_shadow_kernel[11] = scene_data_block.data.penumbra_shadow_kernel[11];
        _9906.penumbra_shadow_kernel[12] = scene_data_block.data.penumbra_shadow_kernel[12];
        _9906.penumbra_shadow_kernel[13] = scene_data_block.data.penumbra_shadow_kernel[13];
        _9906.penumbra_shadow_kernel[14] = scene_data_block.data.penumbra_shadow_kernel[14];
        _9906.penumbra_shadow_kernel[15] = scene_data_block.data.penumbra_shadow_kernel[15];
        _9906.penumbra_shadow_kernel[16] = scene_data_block.data.penumbra_shadow_kernel[16];
        _9906.penumbra_shadow_kernel[17] = scene_data_block.data.penumbra_shadow_kernel[17];
        _9906.penumbra_shadow_kernel[18] = scene_data_block.data.penumbra_shadow_kernel[18];
        _9906.penumbra_shadow_kernel[19] = scene_data_block.data.penumbra_shadow_kernel[19];
        _9906.penumbra_shadow_kernel[20] = scene_data_block.data.penumbra_shadow_kernel[20];
        _9906.penumbra_shadow_kernel[21] = scene_data_block.data.penumbra_shadow_kernel[21];
        _9906.penumbra_shadow_kernel[22] = scene_data_block.data.penumbra_shadow_kernel[22];
        _9906.penumbra_shadow_kernel[23] = scene_data_block.data.penumbra_shadow_kernel[23];
        _9906.penumbra_shadow_kernel[24] = scene_data_block.data.penumbra_shadow_kernel[24];
        _9906.penumbra_shadow_kernel[25] = scene_data_block.data.penumbra_shadow_kernel[25];
        _9906.penumbra_shadow_kernel[26] = scene_data_block.data.penumbra_shadow_kernel[26];
        _9906.penumbra_shadow_kernel[27] = scene_data_block.data.penumbra_shadow_kernel[27];
        _9906.penumbra_shadow_kernel[28] = scene_data_block.data.penumbra_shadow_kernel[28];
        _9906.penumbra_shadow_kernel[29] = scene_data_block.data.penumbra_shadow_kernel[29];
        _9906.penumbra_shadow_kernel[30] = scene_data_block.data.penumbra_shadow_kernel[30];
        _9906.penumbra_shadow_kernel[31] = scene_data_block.data.penumbra_shadow_kernel[31];
        _9906.soft_shadow_kernel[0] = scene_data_block.data.soft_shadow_kernel[0];
        _9906.soft_shadow_kernel[1] = scene_data_block.data.soft_shadow_kernel[1];
        _9906.soft_shadow_kernel[2] = scene_data_block.data.soft_shadow_kernel[2];
        _9906.soft_shadow_kernel[3] = scene_data_block.data.soft_shadow_kernel[3];
        _9906.soft_shadow_kernel[4] = scene_data_block.data.soft_shadow_kernel[4];
        _9906.soft_shadow_kernel[5] = scene_data_block.data.soft_shadow_kernel[5];
        _9906.soft_shadow_kernel[6] = scene_data_block.data.soft_shadow_kernel[6];
        _9906.soft_shadow_kernel[7] = scene_data_block.data.soft_shadow_kernel[7];
        _9906.soft_shadow_kernel[8] = scene_data_block.data.soft_shadow_kernel[8];
        _9906.soft_shadow_kernel[9] = scene_data_block.data.soft_shadow_kernel[9];
        _9906.soft_shadow_kernel[10] = scene_data_block.data.soft_shadow_kernel[10];
        _9906.soft_shadow_kernel[11] = scene_data_block.data.soft_shadow_kernel[11];
        _9906.soft_shadow_kernel[12] = scene_data_block.data.soft_shadow_kernel[12];
        _9906.soft_shadow_kernel[13] = scene_data_block.data.soft_shadow_kernel[13];
        _9906.soft_shadow_kernel[14] = scene_data_block.data.soft_shadow_kernel[14];
        _9906.soft_shadow_kernel[15] = scene_data_block.data.soft_shadow_kernel[15];
        _9906.soft_shadow_kernel[16] = scene_data_block.data.soft_shadow_kernel[16];
        _9906.soft_shadow_kernel[17] = scene_data_block.data.soft_shadow_kernel[17];
        _9906.soft_shadow_kernel[18] = scene_data_block.data.soft_shadow_kernel[18];
        _9906.soft_shadow_kernel[19] = scene_data_block.data.soft_shadow_kernel[19];
        _9906.soft_shadow_kernel[20] = scene_data_block.data.soft_shadow_kernel[20];
        _9906.soft_shadow_kernel[21] = scene_data_block.data.soft_shadow_kernel[21];
        _9906.soft_shadow_kernel[22] = scene_data_block.data.soft_shadow_kernel[22];
        _9906.soft_shadow_kernel[23] = scene_data_block.data.soft_shadow_kernel[23];
        _9906.soft_shadow_kernel[24] = scene_data_block.data.soft_shadow_kernel[24];
        _9906.soft_shadow_kernel[25] = scene_data_block.data.soft_shadow_kernel[25];
        _9906.soft_shadow_kernel[26] = scene_data_block.data.soft_shadow_kernel[26];
        _9906.soft_shadow_kernel[27] = scene_data_block.data.soft_shadow_kernel[27];
        _9906.soft_shadow_kernel[28] = scene_data_block.data.soft_shadow_kernel[28];
        _9906.soft_shadow_kernel[29] = scene_data_block.data.soft_shadow_kernel[29];
        _9906.soft_shadow_kernel[30] = scene_data_block.data.soft_shadow_kernel[30];
        _9906.soft_shadow_kernel[31] = scene_data_block.data.soft_shadow_kernel[31];
        _9906.shadow_atlas_pixel_size = scene_data_block.data.shadow_atlas_pixel_size;
        _9906.directional_shadow_pixel_size = scene_data_block.data.directional_shadow_pixel_size;
        _9906.radiance_pixel_size = scene_data_block.data.radiance_pixel_size;
        _9906.radiance_border_size = scene_data_block.data.radiance_border_size;
        _9906.reflection_atlas_border_size = scene_data_block.data.reflection_atlas_border_size;
        _9906.directional_light_count = scene_data_block.data.directional_light_count;
        _9906.dual_paraboloid_side = scene_data_block.data.dual_paraboloid_side;
        _9906.z_far = scene_data_block.data.z_far;
        _9906.z_near = scene_data_block.data.z_near;
        _9906.roughness_limiter_amount = scene_data_block.data.roughness_limiter_amount;
        _9906.roughness_limiter_limit = scene_data_block.data.roughness_limiter_limit;
        _9906.opaque_prepass_threshold = scene_data_block.data.opaque_prepass_threshold;
        _9906.flags = scene_data_block.data.flags;
        _9906.radiance_inverse_xform = scene_data_block.data.radiance_inverse_xform;
        _9906.ambient_light_color_energy = scene_data_block.data.ambient_light_color_energy;
        _9906.ambient_color_sky_mix = scene_data_block.data.ambient_color_sky_mix;
        _9906.fog_density = scene_data_block.data.fog_density;
        _9906.fog_height = scene_data_block.data.fog_height;
        _9906.fog_height_density = scene_data_block.data.fog_height_density;
        _9906.fog_depth_curve = scene_data_block.data.fog_depth_curve;
        _9906.fog_depth_begin = scene_data_block.data.fog_depth_begin;
        _9906.fog_depth_end = scene_data_block.data.fog_depth_end;
        _9906.fog_sun_scatter = scene_data_block.data.fog_sun_scatter;
        _9906.fog_light_color = float3(scene_data_block.data.fog_light_color);
        _9906.fog_aerial_perspective = scene_data_block.data.fog_aerial_perspective;
        _9906.time = scene_data_block.data.time;
        _9906.taa_frame_count = scene_data_block.data.taa_frame_count;
        _9906.taa_jitter = scene_data_block.data.taa_jitter;
        _9906.emissive_exposure_normalization = scene_data_block.data.emissive_exposure_normalization;
        _9906.IBL_exposure_normalization = scene_data_block.data.IBL_exposure_normalization;
        _9906.camera_visible_layers = scene_data_block.data.camera_visible_layers;
        _9906.pass_alpha_multiplier = scene_data_block.data.pass_alpha_multiplier;
        _9906.fog_sky_affect = scene_data_block.data.fog_sky_affect;
        _9906.frame_number = scene_data_block.data.frame_number;
        _9906.fog_height_falloff = scene_data_block.data.fog_height_falloff;
        _9906.fog_height_start = scene_data_block.data.fog_height_start;
        _9906.shadow_texel = scene_data_block.data.shadow_texel;
        _9906.volumetric_fog_inv_length = scene_data_block.data.volumetric_fog_inv_length;
        _9906.volumetric_fog_detail_spread = scene_data_block.data.volumetric_fog_detail_spread;
        _9906.volumetric_fog_sampling = scene_data_block.data.volumetric_fog_sampling;
        _9906.buffer_uv_scale_x = scene_data_block.data.buffer_uv_scale_x;
        _9906.buffer_uv_scale_y = scene_data_block.data.buffer_uv_scale_y;
        _9906.ssao_light_affect = scene_data_block.data.ssao_light_affect;
        _9906.ssao_ao_affect = scene_data_block.data.ssao_ao_affect;
        _9906.dice_spacing_per_metre = scene_data_block.data.dice_spacing_per_metre;
        _9906.dice_spacing = scene_data_block.data.dice_spacing;
        _9906.dice_fade_scale = scene_data_block.data.dice_fade_scale;
        _9906.dice_fade_bias = scene_data_block.data.dice_fade_bias;
        _9906.dice_pixel_per_metre = scene_data_block.data.dice_pixel_per_metre;
        _9906.dice_pixel = scene_data_block.data.dice_pixel;
        _9906.dice_off_view_scale = scene_data_block.data.dice_off_view_scale;
        _9906.thin_caster_push = scene_data_block.data.thin_caster_push;
        _9906.dice_view_sides = scene_data_block.data.dice_view_sides;
        SceneData param_4 = _9906;
        float3 param_5 = vertex0;
        fog = fog_process(param_4, param_5, scene_data_block, directional_lights, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, radiance_octmap);
        float _9911 = fog.w;
        float4 _9912 = fog;
        float3 _9914 = _9912.xyz * _9911;
        fog.x = _9914.x;
        fog.y = _9914.y;
        fog.z = _9914.z;
        fog.w = 1.0 - fog.w;
    }
    if (implementation_data_block.data.volumetric_fog_enabled != 0u)
    {
        float2 param_6 = screen_uv;
        float param_7 = -vertex0.z;
        volumetric_fog = volumetric_fog_process(param_6, param_7, SAMPLER_LINEAR_CLAMP, scene_data_block, gl_FragCoord, implementation_data_block, volumetric_fog_texture, volumetric_fog_noise);
        float4 res = float4(0.0);
        if ((scene_data.flags & 16u) != 0u)
        {
            if (sc_fog_use_legacy_blending())
            {
                res.w = mix(0.0, fog.w, volumetric_fog.w);
                float3 _9960 = mix(volumetric_fog.xyz, fog.xyz, float3(volumetric_fog.w));
                res.x = _9960.x;
                res.y = _9960.y;
                res.z = _9960.z;
            }
            else
            {
                res.w = fog.w * volumetric_fog.w;
                float3 _9981 = (fog.xyz * volumetric_fog.w) + volumetric_fog.xyz;
                res.x = _9981.x;
                res.y = _9981.y;
                res.z = _9981.z;
            }
        }
        else
        {
            res = volumetric_fog;
            if (sc_fog_use_legacy_blending())
            {
                float _9994 = res.w;
                float4 _9996 = res;
                float3 _9998 = _9996.xyz * (1.0 - _9994);
                res.x = _9998.x;
                res.y = _9998.y;
                res.z = _9998.z;
            }
        }
        fog = res;
    }
    if ((scene_data.flags & 1536u) != 0u)
    {
        float3 debug_color = float3(1.0, 0.0, 1.0);
        if (implementation_data_block.data.volumetric_fog_enabled != 0u)
        {
            float3 _10025;
            if ((scene_data.flags & 512u) != 0u)
            {
                _10025 = volumetric_fog.xyz;
            }
            else
            {
                _10025 = float3(volumetric_fog.w);
            }
            debug_color = _10025;
        }
        fog = float4(debug_color, 0.0);
    }
    uint fog_rg = as_type<uint>(half2(fog.xy));
    uint fog_ba = as_type<uint>(half2(fog.zw));
    uint2 cluster_pos = uint2(gl_FragCoord.xy * implementation_data_block.data.frag_coord_scale) >> uint2(implementation_data_block.data.cluster_shift);
    uint cluster_offset = ((implementation_data_block.data.cluster_width * cluster_pos.y) + cluster_pos.x) * (implementation_data_block.data.max_cluster_element_count_div_32 + 32u);
    uint cluster_z = uint(fast::clamp(((-vertex0.z) / scene_data.z_far) * 32.0, 0.0, 31.0));
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint cluster_decal_offset = cluster_offset + (implementation_data_block.data.cluster_type_size * 3u);
    uint param_8 = (cluster_decal_offset + implementation_data_block.data.max_cluster_element_count_div_32) + cluster_z;
    uint param_9;
    uint param_10;
    uint param_11;
    uint param_12;
    cluster_get_item_range(param_8, param_9, param_10, param_11, param_12, cluster_buffer);
    uint item_min = param_9;
    uint item_max = param_10;
    uint item_from = param_11;
    uint item_to = param_12;
    item_from = spvSubgroupBroadcastFirst(simd_min(item_from));
    item_to = spvSubgroupBroadcastFirst(simd_max(item_to));
    float _10229;
    float _10243;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint word = item_to; word > item_from; word--)
    {
        uint i = word - 1u;
        uint mask = cluster_buffer.data[cluster_decal_offset + i];
        uint param_13 = i;
        uint param_14 = item_min;
        uint param_15 = item_max;
        mask &= cluster_get_range_clip_mask(param_13, param_14, param_15);
        uint merged_mask = spvSubgroupBroadcastFirst(simd_or(mask));
        while (merged_mask != 0u)
        {
            uint bit = uint(int(spvFindUMSB(merged_mask)));
            merged_mask &= (~(1u << bit));
            if (((1u << bit) & mask) == 0u)
            {
                continue;
            }
            uint decal_index = (32u * i) + bit;
            if (!((decals.data[decal_index].mask & instances.data[instance_index].layer_mask) != 0u))
            {
                continue;
            }
            float3 uv_local = (decals.data[decal_index].xform * float4(vertex0, 1.0)).xyz;
            bool _10214 = any(uv_local < float3(0.0, -1.0, 0.0));
            bool _10221;
            if (!_10214)
            {
                _10221 = any(uv_local > float3(1.0));
            }
            else
            {
                _10221 = _10214;
            }
            if (_10221)
            {
                continue;
            }
            if (uv_local.y > 0.0)
            {
                _10229 = uv_local.y;
            }
            else
            {
                _10229 = -uv_local.y;
            }
            if (uv_local.y > 0.0)
            {
                _10243 = decals.data[decal_index].upper_fade;
            }
            else
            {
                _10243 = decals.data[decal_index].lower_fade;
            }
            float fade = powr(1.0 - _10229, _10243);
            if (decals.data[decal_index].normal_fade > 0.0)
            {
                fade *= smoothstep(decals.data[decal_index].normal_fade, 1.0, (dot(geo_normal, float3(decals.data[decal_index].normal)) * 0.5) + 0.5);
            }
            float2 ddx = (decals.data[decal_index].xform * float4(vertex_ddx, 0.0)).xz;
            float2 ddy = (decals.data[decal_index].xform * float4(vertex_ddy, 0.0)).xz;
            if (any(decals.data[decal_index].albedo_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps())
                {
                    decal_albedo = decal_atlas_srgb.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].albedo_rect.zw) + decals.data[decal_index].albedo_rect.xy), gradient2d(ddx * decals.data[decal_index].albedo_rect.zw, ddy * decals.data[decal_index].albedo_rect.zw));
                }
                else
                {
                    decal_albedo = decal_atlas_srgb.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].albedo_rect.zw) + decals.data[decal_index].albedo_rect.xy), level(0.0));
                }
                decal_albedo *= decals.data[decal_index].modulate;
                decal_albedo.w *= fade;
                albedo = mix(albedo, decal_albedo.xyz, float3(decal_albedo.w * decals.data[decal_index].albedo_mix));
                if (any(decals.data[decal_index].normal_rect != float4(0.0)))
                {
                    if (sc_decal_use_mipmaps())
                    {
                        decal_normal = decal_atlas.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].normal_rect.zw) + decals.data[decal_index].normal_rect.xy), gradient2d(ddx * decals.data[decal_index].normal_rect.zw, ddy * decals.data[decal_index].normal_rect.zw)).xyz;
                    }
                    else
                    {
                        decal_normal = decal_atlas.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].normal_rect.zw) + decals.data[decal_index].normal_rect.xy), level(0.0)).xyz;
                    }
                    float3 _10433 = decal_normal;
                    float2 _10439 = (_10433.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                    decal_normal.x = _10439.x;
                    decal_normal.y = _10439.y;
                    decal_normal.z = sqrt(fast::max(0.0, 1.0 - dot(decal_normal.xy, decal_normal.xy)));
                    decal_normal = (decals.data[decal_index].normal_xform * decal_normal.xzy).xyz;
                    normal = fast::normalize(mix(normal, decal_normal, float3(decal_albedo.w)));
                }
                if (any(decals.data[decal_index].orm_rect != float4(0.0)))
                {
                    if (sc_decal_use_mipmaps())
                    {
                        decal_orm = decal_atlas.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].orm_rect.zw) + decals.data[decal_index].orm_rect.xy), gradient2d(ddx * decals.data[decal_index].orm_rect.zw, ddy * decals.data[decal_index].orm_rect.zw)).xyz;
                    }
                    else
                    {
                        decal_orm = decal_atlas.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].orm_rect.zw) + decals.data[decal_index].orm_rect.xy), level(0.0)).xyz;
                    }
                    ao = mix(ao, decal_orm.x, decal_albedo.w);
                    roughness = mix(roughness, decal_orm.y, decal_albedo.w);
                    metallic = mix(metallic, decal_orm.z, decal_albedo.w);
                }
            }
            if (any(decals.data[decal_index].emission_rect != float4(0.0)))
            {
                if (sc_decal_use_mipmaps())
                {
                    emission += (((decal_atlas_srgb.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].emission_rect.zw) + decals.data[decal_index].emission_rect.xy), gradient2d(ddx * decals.data[decal_index].emission_rect.zw, ddy * decals.data[decal_index].emission_rect.zw)).xyz * decals.data[decal_index].modulate.xyz) * decals.data[decal_index].emission_energy) * fade);
                }
                else
                {
                    emission += (((decal_atlas_srgb.sample(decal_sampler, ((uv_local.xz * decals.data[decal_index].emission_rect.zw) + decals.data[decal_index].emission_rect.xy), level(0.0)).xyz * decals.data[decal_index].modulate.xyz) * decals.data[decal_index].emission_energy) * fade);
                }
            }
        }
    }
    if ((scene_data.flags & 8u) != 0u)
    {
        float roughness2 = roughness * roughness;
        float3 dndu = dfdx(normal);
        float3 dndv = dfdy(normal);
        float variance = scene_data.roughness_limiter_amount * (dot(dndu, dndu) + dot(dndv, dndv));
        float kernelRoughness2 = fast::min(2.0 * variance, scene_data.roughness_limiter_limit);
        float filteredRoughness2 = fast::min(1.0, roughness2 + kernelRoughness2);
        roughness = sqrt(filteredRoughness2);
        if (roughness < 9.9999999392252902907785028219223e-09)
        {
            roughness = 0.0;
        }
    }
    float3 direct_specular_light = float3(0.0);
    float3 indirect_specular_light = float3(0.0);
    float3 diffuse_light = float3(0.0);
    float3 ambient_light = float3(0.0);
    bool pt_lit = false;
    float3 pt_ambient = float3(0.0);
    float3 pt_light_color = float3(0.0);
    float3 pt_light_dir = float3(0.0, 1.0, 0.0);
    float pt_light_spread = 0.0;
    pt_lit = implementation_data_block.data.pt_light_cache_enabled != 0u;
    if (pt_lit)
    {
        float3 pt_at = vertex0;
        float2 pt_uv = screen_uv;
        if (!((instances.data[instance_index].flags & 2048u) != 0u))
        {
            float4x4 pt_projection = scene_data.projection_matrix;
            float3 pt_cells = float3(int3(pt_light_cache_irradiance.get_width(), pt_light_cache_irradiance.get_height(), pt_light_cache_irradiance.get_depth()));
            bool pt_ortho = pt_projection[2].w == 0.0;
            float _10718;
            if (pt_ortho)
            {
                _10718 = 1.0;
            }
            else
            {
                _10718 = -vertex0.z;
            }
            float3 pt_cell = float3(float2(_10718 * 2.0) / (abs(float2(pt_projection[0].x, pt_projection[1].y)) * pt_cells.xy), (-vertex0.z) * (exp(1.0 / (implementation_data_block.data.pt_light_cache_inv_log * pt_cells.z)) - 1.0));
            float3 _10758;
            if (dot(geo_normal, view) < 0.0)
            {
                _10758 = -geo_normal;
            }
            else
            {
                _10758 = geo_normal;
            }
            float3 pt_normal = _10758;
            pt_at += (pt_normal * (1.5 * dot(abs(pt_normal), pt_cell)));
            float4 pt_clip = pt_projection * float4(pt_at, 1.0);
            float4 pt_clip_from = pt_projection * float4(vertex0, 1.0);
            if (pt_clip.w > 0.0)
            {
                pt_uv += (((pt_clip.xy / float2(pt_clip.w)) - (pt_clip_from.xy / float2(pt_clip_from.w))) * 0.5);
            }
        }
        float pt_s = log(fast::max(-pt_at.z, implementation_data_block.data.pt_light_cache_near) / implementation_data_block.data.pt_light_cache_near) * implementation_data_block.data.pt_light_cache_inv_log;
        float3 pt_uvw = float3(pt_uv, fast::clamp(pt_s, 0.0, 1.0));
        float3 pt_e = pt_light_cache_irradiance.sample(SAMPLER_LINEAR_CLAMP, pt_uvw, level(0.0)).xyz;
        float3 pt_d = pt_light_cache_direction.sample(SAMPLER_LINEAR_CLAMP, pt_uvw, level(0.0)).xyz;
        float pt_lum = fast::max(dot(pt_e, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)), 9.9999999747524270787835121154785e-07);
        float pt_len = length(pt_d);
        float pt_k = fast::clamp(pt_len / pt_lum, 0.0, 1.0);
        float3x3 pt_view = transpose(float3x3(float3(scene_data.view_matrix[0].xyz), float3(scene_data.view_matrix[1].xyz), float3(scene_data.view_matrix[2].xyz)));
        float3 _10890;
        if (pt_len > 9.9999999747524270787835121154785e-07)
        {
            _10890 = fast::normalize(pt_view * (pt_d / float3(pt_len)));
        }
        else
        {
            _10890 = float3(0.0, 1.0, 0.0);
        }
        pt_light_dir = _10890;
        pt_light_color = pt_e * pt_k;
        pt_light_spread = (0.5 * (1.0 - (pt_k * pt_k))) / fast::max(pt_k * (3.0 - (pt_k * pt_k)), 9.9999997473787516355514526367188e-05);
        pt_ambient = (pt_e * (1.0 - pt_k)) * 0.079577468335628509521484375;
    }
    emission *= scene_data.emissive_exposure_normalization;
    float3 material_debug_output = float3(0.0);
    if (sc_material_debug_mode() != 0u)
    {
        float3x3 view_to_world = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz);
        MaterialDebugInputs dbg = material_debug_inputs_default();
        float3 dbg_geometry_normal = fast::normalize(normal_interp);
        dbg.geometry_normal = fast::normalize(view_to_world * dbg_geometry_normal);
        dbg.normal = fast::normalize(view_to_world * normal);
        dbg.view_normal = normal;
        dbg.NdotV = fast::max(dot(normal, view), 9.9999997473787516355514526367188e-05);
        dbg.uv = uv;
        dbg.albedo = albedo;
        dbg.ao = ao;
        dbg.roughness = roughness;
        dbg.metallic = metallic;
        dbg.specular = specular;
        dbg.emission = emission;
        dbg.front_facing = short(gl_FrontFacing);
        dbg.depth = length(vertex0 - eye_offset) / (scene_data.z_far - scene_data.z_near);
        int param_16 = int(sc_material_debug_mode());
        MaterialDebugInputs param_17 = dbg;
        material_debug_output = material_debug_color(param_16, param_17);
    }
    float3 indirect_normal = normal;
    float3 param_18 = float3(dot(scene_data.inv_view_matrix[0], float4(vertex0, 1.0)), dot(scene_data.inv_view_matrix[1], float4(vertex0, 1.0)), dot(scene_data.inv_view_matrix[2], float4(vertex0, 1.0)));
    float3 param_19 = float3(scene_data.inv_view_matrix[0].w, scene_data.inv_view_matrix[1].w, scene_data.inv_view_matrix[2].w);
    float sky_light_clouds = cloud_sky_light(param_18, param_19, SAMPLER_LINEAR_CLAMP, cloud_sky_data, cloud_sky_texture);
    if ((scene_data.flags & 4u) != 0u)
    {
        float3 ref_vec = reflect(-view, normal);
        ref_vec = mix(ref_vec, normal, float3(roughness * roughness));
        float horizon = fast::min(1.0 + dot(ref_vec, normal), 1.0);
        ref_vec = scene_data.radiance_inverse_xform * ref_vec;
        float roughness_lod = sqrt(roughness) * 7.0;
        float3 param_20 = ref_vec;
        float2 param_21 = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
        float2 ref_uv = vec3_to_oct_with_border(param_20, param_21);
        indirect_specular_light = radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ref_uv, level(roughness_lod)).xyz;
        indirect_specular_light *= scene_data.IBL_exposure_normalization;
        indirect_specular_light *= (horizon * horizon);
        indirect_specular_light *= scene_data.ambient_light_color_energy.w;
        indirect_specular_light *= sky_light_clouds;
    }
    if ((scene_data.flags & 1u) != 0u)
    {
        ambient_light = scene_data.ambient_light_color_energy.xyz;
        if ((scene_data.flags & 2u) != 0u)
        {
            float3 ambient_dir = scene_data.radiance_inverse_xform * indirect_normal;
            float roughness_lod_1 = 7.0;
            float3 param_22 = ambient_dir;
            float2 param_23 = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
            float2 ambient_uv = vec3_to_oct_with_border(param_22, param_23);
            float3 cubemap_ambient = radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ambient_uv, level(roughness_lod_1)).xyz;
            cubemap_ambient *= (scene_data.IBL_exposure_normalization * sky_light_clouds);
            ambient_light = mix(ambient_light, cubemap_ambient * scene_data.ambient_light_color_energy.w, float3(scene_data.ambient_color_sky_mix));
        }
    }
    bool traced_reflection = false;
    bool _11164 = sc_use_forward_gi();
    bool _11173;
    if (_11164)
    {
        _11173 = (instances.data[instance_index].flags & 64u) != 0u;
    }
    else
    {
        _11173 = _11164;
    }
    if (_11173)
    {
        float3 cam_pos = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * vertex0;
        float3 cam_normal = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * indirect_normal;
        float3 cam_reflection = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * reflect(-view, indirect_normal);
        cam_pos.y *= sdfgi.y_mult;
        cam_normal.y *= sdfgi.y_mult;
        cam_normal = fast::normalize(cam_normal);
        cam_reflection.y *= sdfgi.y_mult;
        cam_normal = fast::normalize(cam_normal);
        cam_reflection = fast::normalize(cam_reflection);
        float4 light_accum = float4(0.0);
        float weight_accum = 0.0;
        float4 light_blend_accum = float4(0.0);
        float weight_blend_accum = 0.0;
        float blend = -1.0;
        uint cascade = 4294967295u;
        float3 cascade_pos;
        for (uint i_1 = 0u; i_1 < sdfgi.max_cascades; i_1++)
        {
            cascade_pos = (cam_pos - float3(sdfgi.cascades[i_1].position)) * sdfgi.cascades[i_1].to_probe;
            bool _11264 = any(cascade_pos < float3(0.0));
            bool _11273;
            if (!_11264)
            {
                _11273 = any(cascade_pos >= float3(sdfgi.cascade_probe_size));
            }
            else
            {
                _11273 = _11264;
            }
            if (_11273)
            {
                continue;
            }
            cascade = i_1;
            break;
        }
        if (cascade < 8u)
        {
            bool use_specular = true;
            uint param_24 = cascade;
            float3 param_25 = cascade_pos;
            float3 param_26 = cam_pos;
            float3 param_27 = cam_normal;
            float3 param_28 = cam_reflection;
            bool param_29 = use_specular;
            float param_30 = roughness;
            float3 param_31;
            float3 param_32;
            float param_33;
            sdfgi_process(param_24, param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, SAMPLER_LINEAR_CLAMP, sdfgi, sdfgi_occlusion_cascades, sdfgi_lightprobe_texture);
            float3 diffuse = param_31;
            float3 specular_1 = param_32;
            float blend_1 = param_33;
            if (blend_1 > 0.0)
            {
                if (cascade == (sdfgi.max_cascades - 1u))
                {
                    diffuse = mix(diffuse, ambient_light, float3(blend_1));
                    if (use_specular)
                    {
                        indirect_specular_light = mix(specular_1, indirect_specular_light, float3(blend_1));
                    }
                }
                else
                {
                    cascade_pos = (cam_pos - float3(sdfgi.cascades[cascade + 1u].position)) * sdfgi.cascades[cascade + 1u].to_probe;
                    uint param_34 = cascade + 1u;
                    float3 param_35 = cascade_pos;
                    float3 param_36 = cam_pos;
                    float3 param_37 = cam_normal;
                    float3 param_38 = cam_reflection;
                    bool param_39 = use_specular;
                    float param_40 = roughness;
                    float3 param_41;
                    float3 param_42;
                    float param_43;
                    sdfgi_process(param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, SAMPLER_LINEAR_CLAMP, sdfgi, sdfgi_occlusion_cascades, sdfgi_lightprobe_texture);
                    float3 diffuse2 = param_41;
                    float3 specular2 = param_42;
                    float blend2 = param_43;
                    diffuse = mix(diffuse, diffuse2, float3(blend_1));
                    if (use_specular)
                    {
                        specular_1 = mix(specular_1, specular2, float3(blend_1));
                    }
                }
            }
            ambient_light = diffuse;
            if (use_specular)
            {
                indirect_specular_light = specular_1;
            }
        }
    }
    bool _11389 = sc_use_forward_gi();
    bool _11398;
    if (_11389)
    {
        _11398 = (instances.data[instance_index].flags & 1024u) != 0u;
    }
    else
    {
        _11398 = _11389;
    }
    if (_11398)
    {
        uint index1 = instances.data[instance_index].gi_offset & 65535u;
        float3 cam_pos_1 = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * vertex0;
        float3 cam_normal_1 = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * indirect_normal;
        float3 ref_vec_1 = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz) * fast::normalize(reflect(-view, indirect_normal));
        float3 v0 = (abs(cam_normal_1.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
        float3 tangent_1 = fast::normalize(cross(v0, cam_normal_1));
        float3 bitangent = fast::normalize(cross(tangent_1, cam_normal_1));
        float3x3 normal_mat = float3x3(float3(tangent_1), float3(bitangent), float3(cam_normal_1));
        float4 amb_accum = float4(0.0);
        float4 spec_accum = float4(0.0);
        uint param_44 = index1;
        float3 param_45 = cam_pos_1;
        float3 param_46 = cam_normal_1;
        float3 param_47 = ref_vec_1;
        float3x3 param_48 = normal_mat;
        float param_49 = roughness * roughness;
        float3 param_50 = ambient_light;
        float3 param_51 = indirect_specular_light;
        float4 param_52 = spec_accum;
        float4 param_53 = amb_accum;
        voxel_gi_compute(param_44, param_45, param_46, param_47, param_48, param_49, param_50, param_51, param_52, param_53, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, voxel_gi_instances, voxel_gi_textures);
        spec_accum = param_52;
        amb_accum = param_53;
        uint index2 = instances.data[instance_index].gi_offset >> uint(16);
        if (index2 != 65535u)
        {
            uint param_54 = index2;
            float3 param_55 = cam_pos_1;
            float3 param_56 = cam_normal_1;
            float3 param_57 = ref_vec_1;
            float3x3 param_58 = normal_mat;
            float param_59 = roughness * roughness;
            float3 param_60 = ambient_light;
            float3 param_61 = indirect_specular_light;
            float4 param_62 = spec_accum;
            float4 param_63 = amb_accum;
            voxel_gi_compute(param_54, param_55, param_56, param_57, param_58, param_59, param_60, param_61, param_62, param_63, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, voxel_gi_instances, voxel_gi_textures);
            spec_accum = param_62;
            amb_accum = param_63;
        }
        if (amb_accum.w > 0.0)
        {
            float _11543 = amb_accum.w;
            float4 _11544 = amb_accum;
            float3 _11547 = _11544.xyz / float3(_11543);
            amb_accum.x = _11547.x;
            amb_accum.y = _11547.y;
            amb_accum.z = _11547.z;
        }
        if (spec_accum.w > 0.0)
        {
            float _11560 = spec_accum.w;
            float4 _11561 = spec_accum;
            float3 _11564 = _11561.xyz / float3(_11560);
            spec_accum.x = _11564.x;
            spec_accum.y = _11564.y;
            spec_accum.z = _11564.z;
        }
        indirect_specular_light = spec_accum.xyz;
        ambient_light = amb_accum.xyz;
    }
    bool _11576 = !sc_use_forward_gi();
    bool _11584;
    if (_11576)
    {
        _11584 = (instances.data[instance_index].flags & 32u) != 0u;
    }
    else
    {
        _11584 = _11576;
    }
    if (_11584)
    {
        float2 coord;
        if (implementation_data_block.data.gi_upscale_for_msaa != 0u)
        {
            float2 base_coord = screen_uv;
            float2 closest_coord = base_coord;
            float closest_ang = dot(indirect_normal, fast::normalize((normal_roughness_buffer.sample(SAMPLER_LINEAR_CLAMP, base_coord, level(0.0)).xyz * 2.0) - float3(1.0)));
            for (int i_2 = 0; i_2 < 4; i_2++)
            {
                float2 neighbour_coord = base_coord + (_11624[i_2] * scene_data.screen_pixel_size);
                float neighbour_ang = dot(indirect_normal, fast::normalize((normal_roughness_buffer.sample(SAMPLER_LINEAR_CLAMP, neighbour_coord, level(0.0)).xyz * 2.0) - float3(1.0)));
                if (neighbour_ang > closest_ang)
                {
                    closest_ang = neighbour_ang;
                    closest_coord = neighbour_coord;
                }
            }
            coord = closest_coord;
        }
        else
        {
            coord = screen_uv;
        }
        float2 param_64 = coord;
        float4 buffer_ambient = ambient_buffer.sample(SAMPLER_LINEAR_CLAMP, multiview_uv(param_64, scene_data_block), level(0.0));
        float2 param_65 = coord;
        float4 buffer_reflection = reflection_buffer.sample(SAMPLER_LINEAR_CLAMP, multiview_uv(param_65, scene_data_block), level(0.0));
        ambient_light = mix(ambient_light, buffer_ambient.xyz, float3(buffer_ambient.w));
        indirect_specular_light = mix(indirect_specular_light, buffer_reflection.xyz, float3(buffer_reflection.w));
        bool _11695 = (implementation_data_block.data.ss_effects_flags & 16u) != 0u;
        bool _11701;
        if (_11695)
        {
            _11701 = buffer_reflection.w > 0.5;
        }
        else
        {
            _11701 = _11695;
        }
        traced_reflection = _11701;
    }
    if ((implementation_data_block.data.ss_effects_flags & 1u) != 0u)
    {
        float ssao = ao_buffer.sample(SAMPLER_LINEAR_CLAMP, buffer_uv).x;
        ao = fast::min(ao, ssao);
        ao_light_affect = mix(ao_light_affect, fast::max(ao_light_affect, implementation_data_block.data.ssao_light_affect), implementation_data_block.data.ssao_ao_affect);
    }
    float4 reflection_accum = float4(0.0);
    float4 ambient_accum = float4(0.0);
    uint cluster_reflection_offset = cluster_offset + (implementation_data_block.data.cluster_type_size * 4u);
    uint param_66 = (cluster_reflection_offset + implementation_data_block.data.max_cluster_element_count_div_32) + cluster_z;
    uint param_67;
    uint param_68;
    uint param_69;
    uint param_70;
    cluster_get_item_range(param_66, param_67, param_68, param_69, param_70, cluster_buffer);
    uint item_min_1 = param_67;
    uint item_max_1 = param_68;
    uint item_from_1 = param_69;
    uint item_to_1 = param_70;
    item_from_1 = spvSubgroupBroadcastFirst(simd_min(item_from_1));
    item_to_1 = spvSubgroupBroadcastFirst(simd_max(item_to_1));
    float3 bent_normal = normal;
    float3 ref_vec_2 = fast::normalize(reflect(-view, bent_normal));
    ref_vec_2 = mix(ref_vec_2, bent_normal, float3(((roughness * roughness) * roughness) * roughness));
    for (uint i_3 = item_from_1; i_3 < item_to_1; i_3++)
    {
        uint mask_1 = cluster_buffer.data[cluster_reflection_offset + i_3];
        uint param_71 = i_3;
        uint param_72 = item_min_1;
        uint param_73 = item_max_1;
        mask_1 &= cluster_get_range_clip_mask(param_71, param_72, param_73);
        uint merged_mask_1 = spvSubgroupBroadcastFirst(simd_or(mask_1));
        while (merged_mask_1 != 0u)
        {
            uint bit_1 = uint(int(spvFindUMSB(merged_mask_1)));
            merged_mask_1 &= (~(1u << bit_1));
            if (((1u << bit_1) & mask_1) == 0u)
            {
                continue;
            }
            uint reflection_index = (32u * i_3) + bit_1;
            if (!((reflections.data[reflection_index].mask & instances.data[instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _11852 = reflection_accum.w >= 1.0;
            bool _11858;
            if (_11852)
            {
                _11858 = ambient_accum.w >= 1.0;
            }
            else
            {
                _11858 = _11852;
            }
            if (_11858)
            {
                break;
            }
            uint param_74 = reflection_index;
            float3 param_75 = vertex0;
            float3 param_76 = ref_vec_2;
            float3 param_77 = normal;
            float param_78 = roughness;
            float3 param_79 = ambient_light;
            float4 param_80 = ambient_accum;
            float4 param_81 = reflection_accum;
            reflection_process(param_74, param_75, param_76, param_77, param_78, param_79, param_80, param_81, scene_data_block, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, reflections, reflection_atlas);
            ambient_accum = param_80;
            reflection_accum = param_81;
        }
    }
    if (ambient_accum.w < 1.0)
    {
        float _11890 = ambient_accum.w;
        float4 _11893 = ambient_accum;
        float3 _11895 = (ambient_light * (1.0 - _11890)) + _11893.xyz;
        ambient_accum.x = _11895.x;
        ambient_accum.y = _11895.y;
        ambient_accum.z = _11895.z;
    }
    if (reflection_accum.w < 1.0)
    {
        float _11909 = reflection_accum.w;
        float4 _11912 = reflection_accum;
        float3 _11914 = (indirect_specular_light * (1.0 - _11909)) + _11912.xyz;
        reflection_accum.x = _11914.x;
        reflection_accum.y = _11914.y;
        reflection_accum.z = _11914.z;
    }
    if (reflection_accum.w > 0.0)
    {
        indirect_specular_light = reflection_accum.xyz;
    }
    if (ambient_accum.w > 0.0)
    {
        ambient_light = ambient_accum.xyz;
    }
    if (!pt_lit)
    {
        float3 up = float3(scene_data.view_matrix[0].y, scene_data.view_matrix[1].y, scene_data.view_matrix[2].y);
        float3 param_82 = vertex0;
        float3 param_83 = normal;
        uint param_84 = scene_data.directional_light_count;
        float3 param_85 = ambient_light;
        float3 param_86 = albedo;
        float3 param_87 = up;
        ambient_light = gas_glow(param_82, param_83, param_84, param_85, param_86, param_87, directional_lights, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, gas_glow_texture, gas_glow_data);
    }
    if (pt_lit)
    {
        ambient_light = pt_ambient;
        indirect_specular_light = pt_ambient;
    }
    ambient_light *= ao;
    float specular_occlusion = (((ambient_light.x * 0.300000011920928955078125) + (ambient_light.y * 0.589999973773956298828125)) + (ambient_light.z * 0.10999999940395355224609375)) * 2.0;
    specular_occlusion = fast::min(specular_occlusion * 4.0, 1.0);
    float reflective_f = (1.0 - roughness) * metallic;
    specular_occlusion = fast::max(fast::min((reflective_f * specular_occlusion) * 10.0, 1.0), specular_occlusion);
    if (traced_reflection)
    {
        float n_dot_v = fast::clamp(dot(normal, view), 0.0, 1.0);
        specular_occlusion = fast::clamp((powr(n_dot_v + ao, exp2(((-16.0) * roughness) - 1.0)) - 1.0) + ao, 0.0, 1.0);
    }
    indirect_specular_light *= specular_occlusion;
    ambient_light *= albedo;
    if ((implementation_data_block.data.ss_effects_flags & 2u) != 0u)
    {
        float4 ssil = ssil_buffer.sample(SAMPLER_LINEAR_CLAMP, buffer_uv, level(0.0));
        ambient_light *= (1.0 - ssil.w);
        ambient_light += (ssil.xyz * albedo);
    }
    if ((implementation_data_block.data.ss_effects_flags & 4u) != 0u)
    {
        bool resolve_ssr = (implementation_data_block.data.ss_effects_flags & 8u) != 0u;
        float ssr_mip_level = 0.0;
        if (resolve_ssr)
        {
            ssr_mip_level = ssr_mip_level_buffer.sample(SAMPLER_NEAREST_CLAMP, buffer_uv, level(0.0)).x;
            ssr_mip_level *= 14.0;
        }
        float4 ssr = ssr_buffer.sample(SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, buffer_uv, level(ssr_mip_level));
        if (resolve_ssr)
        {
            float4 _12085 = ssr;
            float4 _12089 = ssr;
            float3 _12092 = _12089.xyz / float3(1.0 - dot(_12085.xyz, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
            ssr.x = _12092.x;
            ssr.y = _12092.y;
            ssr.z = _12092.z;
        }
        ssr *= smoothstep(0.0, 1.0, 1.0 - fast::clamp((roughness - 0.60000002384185791015625) / 0.100000001490116119384765625, 0.0, 1.0));
        indirect_specular_light = (indirect_specular_light * (1.0 - ssr.w)) + ssr.xyz;
    }
    ao = mix(1.0, ao, ao_light_affect);
    float param_88 = metallic;
    float param_89 = specular;
    float3 param_90 = albedo;
    float3 f0 = F0(param_88, param_89, param_90);
    float NdotV = fast::clamp(dot(normal, view), 9.9999997473787516355514526367188e-05, 1.0);
    float param_91 = roughness;
    float param_92 = NdotV;
    float2 envBRDF = prefiltered_dfg(param_91, param_92, dfg, SAMPLER_LINEAR_CLAMP).xy;
    float3 param_93 = f0;
    float param_94 = envBRDF.y;
    energy_compensation = get_energy_compensation(param_93, param_94);
    float f90 = fast::clamp(50.0 * f0.y, metallic, 1.0);
    indirect_specular_light *= (energy_compensation * (((float3(f90) - f0) * envBRDF.x) + (f0 * envBRDF.y)));
    uint shadow0 = 0u;
    uint shadow1 = 0u;
    float shadowmask = 1.0;
    float4 pssm_coord_4;
    float3 rp_plane;
    float blur_factor;
    float pssm_blend;
    float blur_factor2;
    for (uint i_4 = 0u; i_4 < 8u; i_4++)
    {
        if ((i_4 >= scene_data.directional_light_count) || pt_lit)
        {
            break;
        }
        if (!((directional_lights.data[i_4].mask & instances.data[instance_index].layer_mask) != 0u))
        {
            continue;
        }
        bool _12204 = directional_lights.data[i_4].bake_mode == 1u;
        bool _12212;
        if (_12204)
        {
            _12212 = (instances.data[instance_index].flags & 256u) != 0u;
        }
        else
        {
            _12212 = _12204;
        }
        if (_12212)
        {
            continue;
        }
        float shadow = 1.0;
        if (directional_lights.data[i_4].shadow_opacity > 0.001000000047497451305389404296875)
        {
            float depth_z = -vertex0.z;
            float3 light_dir = float3(directional_lights.data[i_4].direction);
            float3 base_normal_bias = geo_normal * (1.0 - fast::max(0.0, dot(light_dir, -geo_normal)));
            bool _12240 = sc_use_directional_soft_shadows();
            bool _12247;
            if (_12240)
            {
                _12247 = directional_lights.data[i_4].softshadow_angle > 0.0;
            }
            else
            {
                _12247 = _12240;
            }
            if (_12247)
            {
                uint blend_count = 0u;
                uint blend_max = uint((directional_lights.data[i_4].blend_splits != 0u) ? 2 : 1);
                float tex_tan = directional_lights.data[i_4].softshadow_angle * directional_lights.data[i_4].soft_shadow_scale;
                if (depth_z < directional_lights.data[i_4].shadow_split_offsets.x)
                {
                    float4 v = float4(vertex0, 1.0);
                    float4 _12286 = v;
                    float3 _12288 = _12286.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.x + directional_shadow_offset));
                    v.x = _12288.x;
                    v.y = _12288.y;
                    v.z = _12288.z;
                    float3 normal_bias = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.x;
                    normal_bias -= (light_dir * dot(light_dir, normal_bias));
                    float4 _12309 = v;
                    float3 _12311 = _12309.xyz + normal_bias;
                    v.x = _12311.x;
                    v.y = _12311.y;
                    v.z = _12311.z;
                    float4 pssm_coord = directional_lights.data[i_4].shadow_matrix1 * v;
                    pssm_coord /= float4(pssm_coord.w);
                    float2 tex_scale = directional_lights.data[i_4].uv_scale1 * (directional_lights.data[i_4].shadow_z_range.x * directional_lights.data[i_4].softshadow_angle);
                    float3 param_95 = pssm_coord.xyz;
                    float2 param_96 = tex_scale * directional_lights.data[i_4].soft_shadow_scale;
                    float param_97 = directional_lights.data[i_4].shadow_soft_reach.x / directional_lights.data[i_4].shadow_z_range.x;
                    float param_98 = tex_tan;
                    float param_99 = scene_data.taa_frame_count;
                    shadow = sample_directional_soft_shadow(directional_shadow_atlas, param_95, param_96, param_97, param_98, param_99, SAMPLER_LINEAR_CLAMP, scene_data_block, shadow_sampler, gl_FragCoord, SAMPLER_NEAREST_CLAMP);
                    blend_count++;
                }
                bool _12370 = blend_count < blend_max;
                bool _12378;
                if (_12370)
                {
                    _12378 = depth_z < directional_lights.data[i_4].shadow_split_offsets.y;
                }
                else
                {
                    _12378 = _12370;
                }
                if (_12378)
                {
                    float4 v_1 = float4(vertex0, 1.0);
                    float4 _12394 = v_1;
                    float3 _12396 = _12394.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.y + directional_shadow_offset));
                    v_1.x = _12396.x;
                    v_1.y = _12396.y;
                    v_1.z = _12396.z;
                    float3 normal_bias_1 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.y;
                    normal_bias_1 -= (light_dir * dot(light_dir, normal_bias_1));
                    float4 _12417 = v_1;
                    float3 _12419 = _12417.xyz + normal_bias_1;
                    v_1.x = _12419.x;
                    v_1.y = _12419.y;
                    v_1.z = _12419.z;
                    float4 pssm_coord_1 = directional_lights.data[i_4].shadow_matrix2 * v_1;
                    pssm_coord_1 /= float4(pssm_coord_1.w);
                    float2 tex_scale_1 = directional_lights.data[i_4].uv_scale2 * (directional_lights.data[i_4].shadow_z_range.y * directional_lights.data[i_4].softshadow_angle);
                    float3 param_100 = pssm_coord_1.xyz;
                    float2 param_101 = tex_scale_1 * directional_lights.data[i_4].soft_shadow_scale;
                    float param_102 = directional_lights.data[i_4].shadow_soft_reach.y / directional_lights.data[i_4].shadow_z_range.y;
                    float param_103 = tex_tan;
                    float param_104 = scene_data.taa_frame_count;
                    float s = sample_directional_soft_shadow(directional_shadow_atlas, param_100, param_101, param_102, param_103, param_104, SAMPLER_LINEAR_CLAMP, scene_data_block, shadow_sampler, gl_FragCoord, SAMPLER_NEAREST_CLAMP);
                    if (blend_count == 0u)
                    {
                        shadow = s;
                    }
                    else
                    {
                        float blend_2 = smoothstep(0.0, directional_lights.data[i_4].shadow_split_offsets.x, depth_z);
                        shadow = mix(shadow, s, blend_2);
                    }
                    blend_count++;
                }
                bool _12493 = blend_count < blend_max;
                bool _12501;
                if (_12493)
                {
                    _12501 = depth_z < directional_lights.data[i_4].shadow_split_offsets.z;
                }
                else
                {
                    _12501 = _12493;
                }
                if (_12501)
                {
                    float4 v_2 = float4(vertex0, 1.0);
                    float4 _12517 = v_2;
                    float3 _12519 = _12517.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.z + directional_shadow_offset));
                    v_2.x = _12519.x;
                    v_2.y = _12519.y;
                    v_2.z = _12519.z;
                    float3 normal_bias_2 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.z;
                    normal_bias_2 -= (light_dir * dot(light_dir, normal_bias_2));
                    float4 _12540 = v_2;
                    float3 _12542 = _12540.xyz + normal_bias_2;
                    v_2.x = _12542.x;
                    v_2.y = _12542.y;
                    v_2.z = _12542.z;
                    float4 pssm_coord_2 = directional_lights.data[i_4].shadow_matrix3 * v_2;
                    pssm_coord_2 /= float4(pssm_coord_2.w);
                    float2 tex_scale_2 = directional_lights.data[i_4].uv_scale3 * (directional_lights.data[i_4].shadow_z_range.z * directional_lights.data[i_4].softshadow_angle);
                    float3 param_105 = pssm_coord_2.xyz;
                    float2 param_106 = tex_scale_2 * directional_lights.data[i_4].soft_shadow_scale;
                    float param_107 = directional_lights.data[i_4].shadow_soft_reach.z / directional_lights.data[i_4].shadow_z_range.z;
                    float param_108 = tex_tan;
                    float param_109 = scene_data.taa_frame_count;
                    float s_1 = sample_directional_soft_shadow(directional_shadow_atlas, param_105, param_106, param_107, param_108, param_109, SAMPLER_LINEAR_CLAMP, scene_data_block, shadow_sampler, gl_FragCoord, SAMPLER_NEAREST_CLAMP);
                    if (blend_count == 0u)
                    {
                        shadow = s_1;
                    }
                    else
                    {
                        float blend_3 = smoothstep(directional_lights.data[i_4].shadow_split_offsets.x, directional_lights.data[i_4].shadow_split_offsets.y, depth_z);
                        shadow = mix(shadow, s_1, blend_3);
                    }
                    blend_count++;
                }
                if (blend_count < blend_max)
                {
                    float4 v_3 = float4(vertex0, 1.0);
                    float4 _12635 = v_3;
                    float3 _12637 = _12635.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.w + directional_shadow_offset));
                    v_3.x = _12637.x;
                    v_3.y = _12637.y;
                    v_3.z = _12637.z;
                    float3 normal_bias_3 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.w;
                    normal_bias_3 -= (light_dir * dot(light_dir, normal_bias_3));
                    float4 _12658 = v_3;
                    float3 _12660 = _12658.xyz + normal_bias_3;
                    v_3.x = _12660.x;
                    v_3.y = _12660.y;
                    v_3.z = _12660.z;
                    float4 pssm_coord_3 = directional_lights.data[i_4].shadow_matrix4 * v_3;
                    pssm_coord_3 /= float4(pssm_coord_3.w);
                    float2 tex_scale_3 = directional_lights.data[i_4].uv_scale4 * (directional_lights.data[i_4].shadow_z_range.w * directional_lights.data[i_4].softshadow_angle);
                    float3 param_110 = pssm_coord_3.xyz;
                    float2 param_111 = tex_scale_3 * directional_lights.data[i_4].soft_shadow_scale;
                    float param_112 = directional_lights.data[i_4].shadow_soft_reach.w / directional_lights.data[i_4].shadow_z_range.w;
                    float param_113 = tex_tan;
                    float param_114 = scene_data.taa_frame_count;
                    float s_2 = sample_directional_soft_shadow(directional_shadow_atlas, param_110, param_111, param_112, param_113, param_114, SAMPLER_LINEAR_CLAMP, scene_data_block, shadow_sampler, gl_FragCoord, SAMPLER_NEAREST_CLAMP);
                    if (blend_count == 0u)
                    {
                        shadow = s_2;
                    }
                    else
                    {
                        float blend_4 = smoothstep(directional_lights.data[i_4].shadow_split_offsets.y, directional_lights.data[i_4].shadow_split_offsets.z, depth_z);
                        shadow = mix(shadow, s_2, blend_4);
                    }
                }
            }
            else
            {
                float rp_on = float((scene_data.flags & 262144u) != 0u);
                if (depth_z < directional_lights.data[i_4].shadow_split_offsets.x)
                {
                    float4 v_4 = float4(vertex0, 1.0);
                    float4 _12761 = v_4;
                    float3 _12763 = _12761.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.x + directional_shadow_offset));
                    v_4.x = _12763.x;
                    v_4.y = _12763.y;
                    v_4.z = _12763.z;
                    float3 normal_bias_4 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.x;
                    normal_bias_4 -= (light_dir * dot(light_dir, normal_bias_4));
                    float4 _12784 = v_4;
                    float3 _12786 = _12784.xyz + normal_bias_4;
                    v_4.x = _12786.x;
                    v_4.y = _12786.y;
                    v_4.z = _12786.z;
                    pssm_coord_4 = directional_lights.data[i_4].shadow_matrix1 * v_4;
                    float4x4 param_115 = directional_lights.data[i_4].shadow_matrix1;
                    float3 param_116 = vertex_ddx;
                    float3 param_117 = vertex_ddy;
                    float2 param_118 = scene_data.directional_shadow_pixel_size;
                    float3 param_119 = light_dir;
                    rp_plane = directional_receiver_plane(param_115, param_116, param_117, param_118, param_119);
                    blur_factor = 1.0;
                }
                else
                {
                    if (depth_z < directional_lights.data[i_4].shadow_split_offsets.y)
                    {
                        float4 v_5 = float4(vertex0, 1.0);
                        float4 _12836 = v_5;
                        float3 _12838 = _12836.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.y + directional_shadow_offset));
                        v_5.x = _12838.x;
                        v_5.y = _12838.y;
                        v_5.z = _12838.z;
                        float3 normal_bias_5 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.y;
                        normal_bias_5 -= (light_dir * dot(light_dir, normal_bias_5));
                        float4 _12859 = v_5;
                        float3 _12861 = _12859.xyz + normal_bias_5;
                        v_5.x = _12861.x;
                        v_5.y = _12861.y;
                        v_5.z = _12861.z;
                        pssm_coord_4 = directional_lights.data[i_4].shadow_matrix2 * v_5;
                        float4x4 param_120 = directional_lights.data[i_4].shadow_matrix2;
                        float3 param_121 = vertex_ddx;
                        float3 param_122 = vertex_ddy;
                        float2 param_123 = scene_data.directional_shadow_pixel_size;
                        float3 param_124 = light_dir;
                        rp_plane = directional_receiver_plane(param_120, param_121, param_122, param_123, param_124);
                        blur_factor = directional_lights.data[i_4].shadow_split_offsets.x / directional_lights.data[i_4].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < directional_lights.data[i_4].shadow_split_offsets.z)
                        {
                            float4 v_6 = float4(vertex0, 1.0);
                            float4 _12915 = v_6;
                            float3 _12917 = _12915.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.z + directional_shadow_offset));
                            v_6.x = _12917.x;
                            v_6.y = _12917.y;
                            v_6.z = _12917.z;
                            float3 normal_bias_6 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.z;
                            normal_bias_6 -= (light_dir * dot(light_dir, normal_bias_6));
                            float4 _12938 = v_6;
                            float3 _12940 = _12938.xyz + normal_bias_6;
                            v_6.x = _12940.x;
                            v_6.y = _12940.y;
                            v_6.z = _12940.z;
                            pssm_coord_4 = directional_lights.data[i_4].shadow_matrix3 * v_6;
                            float4x4 param_125 = directional_lights.data[i_4].shadow_matrix3;
                            float3 param_126 = vertex_ddx;
                            float3 param_127 = vertex_ddy;
                            float2 param_128 = scene_data.directional_shadow_pixel_size;
                            float3 param_129 = light_dir;
                            rp_plane = directional_receiver_plane(param_125, param_126, param_127, param_128, param_129);
                            blur_factor = directional_lights.data[i_4].shadow_split_offsets.x / directional_lights.data[i_4].shadow_split_offsets.z;
                        }
                        else
                        {
                            float4 v_7 = float4(vertex0, 1.0);
                            float4 _12987 = v_7;
                            float3 _12989 = _12987.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.w + directional_shadow_offset));
                            v_7.x = _12989.x;
                            v_7.y = _12989.y;
                            v_7.z = _12989.z;
                            float3 normal_bias_7 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.w;
                            normal_bias_7 -= (light_dir * dot(light_dir, normal_bias_7));
                            float4 _13010 = v_7;
                            float3 _13012 = _13010.xyz + normal_bias_7;
                            v_7.x = _13012.x;
                            v_7.y = _13012.y;
                            v_7.z = _13012.z;
                            pssm_coord_4 = directional_lights.data[i_4].shadow_matrix4 * v_7;
                            float4x4 param_130 = directional_lights.data[i_4].shadow_matrix4;
                            float3 param_131 = vertex_ddx;
                            float3 param_132 = vertex_ddy;
                            float2 param_133 = scene_data.directional_shadow_pixel_size;
                            float3 param_134 = light_dir;
                            rp_plane = directional_receiver_plane(param_130, param_131, param_132, param_133, param_134);
                            blur_factor = directional_lights.data[i_4].shadow_split_offsets.x / directional_lights.data[i_4].shadow_split_offsets.w;
                        }
                    }
                }
                pssm_coord_4 /= float4(pssm_coord_4.w);
                float2 param_135 = (scene_data.directional_shadow_pixel_size * directional_lights.data[i_4].soft_shadow_scale) * (blur_factor + ((1.0 - blur_factor) * float(directional_lights.data[i_4].blend_splits != 0u)));
                float4 param_136 = pssm_coord_4;
                float param_137 = scene_data.taa_frame_count;
                float3 param_138 = rp_plane * rp_on;
                shadow = sample_directional_pcf_shadow_rp(directional_shadow_atlas, param_135, param_136, param_137, param_138, scene_data_block, shadow_sampler, gl_FragCoord);
                if (directional_lights.data[i_4].blend_splits != 0u)
                {
                    if (depth_z < directional_lights.data[i_4].shadow_split_offsets.x)
                    {
                        float4 v_8 = float4(vertex0, 1.0);
                        float4 _13104 = v_8;
                        float3 _13106 = _13104.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.y + directional_shadow_offset));
                        v_8.x = _13106.x;
                        v_8.y = _13106.y;
                        v_8.z = _13106.z;
                        float3 normal_bias_8 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.y;
                        normal_bias_8 -= (light_dir * dot(light_dir, normal_bias_8));
                        float4 _13127 = v_8;
                        float3 _13129 = _13127.xyz + normal_bias_8;
                        v_8.x = _13129.x;
                        v_8.y = _13129.y;
                        v_8.z = _13129.z;
                        pssm_coord_4 = directional_lights.data[i_4].shadow_matrix2 * v_8;
                        float4x4 param_139 = directional_lights.data[i_4].shadow_matrix2;
                        float3 param_140 = vertex_ddx;
                        float3 param_141 = vertex_ddy;
                        float2 param_142 = scene_data.directional_shadow_pixel_size;
                        float3 param_143 = light_dir;
                        rp_plane = directional_receiver_plane(param_139, param_140, param_141, param_142, param_143);
                        pssm_blend = smoothstep(directional_lights.data[i_4].shadow_split_offsets.x - (directional_lights.data[i_4].shadow_split_offsets.x * 0.100000001490116119384765625), directional_lights.data[i_4].shadow_split_offsets.x, depth_z);
                        blur_factor2 = directional_lights.data[i_4].shadow_split_offsets.x / directional_lights.data[i_4].shadow_split_offsets.y;
                    }
                    else
                    {
                        if (depth_z < directional_lights.data[i_4].shadow_split_offsets.y)
                        {
                            float4 v_9 = float4(vertex0, 1.0);
                            float4 _13198 = v_9;
                            float3 _13200 = _13198.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.z + directional_shadow_offset));
                            v_9.x = _13200.x;
                            v_9.y = _13200.y;
                            v_9.z = _13200.z;
                            float3 normal_bias_9 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.z;
                            normal_bias_9 -= (light_dir * dot(light_dir, normal_bias_9));
                            float4 _13221 = v_9;
                            float3 _13223 = _13221.xyz + normal_bias_9;
                            v_9.x = _13223.x;
                            v_9.y = _13223.y;
                            v_9.z = _13223.z;
                            pssm_coord_4 = directional_lights.data[i_4].shadow_matrix3 * v_9;
                            float4x4 param_144 = directional_lights.data[i_4].shadow_matrix3;
                            float3 param_145 = vertex_ddx;
                            float3 param_146 = vertex_ddy;
                            float2 param_147 = scene_data.directional_shadow_pixel_size;
                            float3 param_148 = light_dir;
                            rp_plane = directional_receiver_plane(param_144, param_145, param_146, param_147, param_148);
                            pssm_blend = smoothstep(directional_lights.data[i_4].shadow_split_offsets.y - (directional_lights.data[i_4].shadow_split_offsets.y * 0.100000001490116119384765625), directional_lights.data[i_4].shadow_split_offsets.y, depth_z);
                            blur_factor2 = directional_lights.data[i_4].shadow_split_offsets.x / directional_lights.data[i_4].shadow_split_offsets.z;
                        }
                        else
                        {
                            if (depth_z < directional_lights.data[i_4].shadow_split_offsets.z)
                            {
                                float4 v_10 = float4(vertex0, 1.0);
                                float4 _13290 = v_10;
                                float3 _13292 = _13290.xyz + (light_dir * (directional_lights.data[i_4].shadow_bias.w + directional_shadow_offset));
                                v_10.x = _13292.x;
                                v_10.y = _13292.y;
                                v_10.z = _13292.z;
                                float3 normal_bias_10 = base_normal_bias * directional_lights.data[i_4].shadow_normal_bias.w;
                                normal_bias_10 -= (light_dir * dot(light_dir, normal_bias_10));
                                float4 _13313 = v_10;
                                float3 _13315 = _13313.xyz + normal_bias_10;
                                v_10.x = _13315.x;
                                v_10.y = _13315.y;
                                v_10.z = _13315.z;
                                pssm_coord_4 = directional_lights.data[i_4].shadow_matrix4 * v_10;
                                float4x4 param_149 = directional_lights.data[i_4].shadow_matrix4;
                                float3 param_150 = vertex_ddx;
                                float3 param_151 = vertex_ddy;
                                float2 param_152 = scene_data.directional_shadow_pixel_size;
                                float3 param_153 = light_dir;
                                rp_plane = directional_receiver_plane(param_149, param_150, param_151, param_152, param_153);
                                pssm_blend = smoothstep(directional_lights.data[i_4].shadow_split_offsets.z - (directional_lights.data[i_4].shadow_split_offsets.z * 0.100000001490116119384765625), directional_lights.data[i_4].shadow_split_offsets.z, depth_z);
                                blur_factor2 = directional_lights.data[i_4].shadow_split_offsets.x / directional_lights.data[i_4].shadow_split_offsets.w;
                            }
                            else
                            {
                                pssm_blend = 0.0;
                                blur_factor2 = 1.0;
                            }
                        }
                    }
                    pssm_coord_4 /= float4(pssm_coord_4.w);
                    float2 param_154 = (scene_data.directional_shadow_pixel_size * directional_lights.data[i_4].soft_shadow_scale) * (blur_factor2 + ((1.0 - blur_factor2) * float(directional_lights.data[i_4].blend_splits != 0u)));
                    float4 param_155 = pssm_coord_4;
                    float param_156 = scene_data.taa_frame_count;
                    float3 param_157 = rp_plane * rp_on;
                    float shadow2 = sample_directional_pcf_shadow_rp(directional_shadow_atlas, param_154, param_155, param_156, param_157, scene_data_block, shadow_sampler, gl_FragCoord);
                    shadow = mix(shadow, shadow2, pssm_blend);
                }
            }
            shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[i_4].fade_from, directional_lights.data[i_4].fade_to, vertex0.z));
        }
        if (i_4 == 0u)
        {
            shadow *= sun_shadow;
            bool in_prepass = scene_data.opaque_prepass_threshold <= 0.0;
            if (in_prepass)
            {
                float contact_shadow = screen_space_shadow.read(uint2(min(int2(gl_FragCoord.xy), (int2(screen_space_shadow.get_width(), screen_space_shadow.get_height()) - int2(1)))), 0).x;
                shadow *= contact_shadow;
            }
        }
        if (i_4 < 4u)
        {
            shadow0 |= (uint(fast::clamp(shadow * 255.0, 0.0, 255.0)) << (i_4 * 8u));
        }
        else
        {
            shadow1 |= (uint(fast::clamp(shadow * 255.0, 0.0, 255.0)) << ((i_4 - 4u) * 8u));
        }
    }
    float _13549;
    for (uint i_5 = 0u; i_5 < 8u; i_5++)
    {
        if ((i_5 >= scene_data.directional_light_count) || pt_lit)
        {
            break;
        }
        if (!((directional_lights.data[i_5].mask & instances.data[instance_index].layer_mask) != 0u))
        {
            continue;
        }
        bool _13505 = directional_lights.data[i_5].bake_mode == 1u;
        bool _13513;
        if (_13505)
        {
            _13513 = (instances.data[instance_index].flags & 256u) != 0u;
        }
        else
        {
            _13513 = _13505;
        }
        if (_13513)
        {
            continue;
        }
        float shadow_1 = 1.0;
        if (i_5 < 4u)
        {
            shadow_1 = float((shadow0 >> (i_5 * 8u)) & 255u) / 255.0;
        }
        else
        {
            shadow_1 = float((shadow1 >> ((i_5 - 4u) * 8u)) & 255u) / 255.0;
        }
        shadow_1 = mix(1.0, shadow_1, directional_lights.data[i_5].shadow_opacity);
        float param_158 = shadow_1;
        if (sc_use_directional_soft_shadows())
        {
            _13549 = directional_lights.data[i_5].size;
        }
        else
        {
            _13549 = 0.0;
        }
        float size_A = _13549;
        uint param_159 = i_5;
        float3 param_160 = vertex0;
        uint param_161 = i_5;
        float3 param_162 = vertex0;
        uint param_163 = i_5;
        float3 param_164 = vertex0;
        float3 param_165 = normal;
        float3 param_166 = float3(directional_lights.data[i_5].direction);
        float3 param_167 = fast::normalize(view);
        float param_168 = size_A;
        float3 param_169 = (((float3(directional_lights.data[i_5].color) * directional_lights.data[i_5].energy) * directional_cloud_projector(param_159, param_160, SAMPLER_LINEAR_CLAMP, scene_data_block, cloud_sky_data, cloud_sky_texture, directional_lights, decal_atlas_srgb, light_projector_sampler)) * directional_volume_shadow(param_161, param_162, SAMPLER_LINEAR_CLAMP, directional_lights, volume_shadow_texture)) * directional_smoke_shadow(param_163, param_164, SAMPLER_LINEAR_CLAMP, directional_lights, smoke_shadow_a, smoke_shadow_b);
        bool param_170 = true;
        float param_171 = shadow_1;
        float3 param_172 = f0;
        float param_173 = roughness;
        float param_174 = metallic;
        float param_175 = directional_lights.data[i_5].specular;
        float3 param_176 = albedo;
        float param_177 = alpha;
        float2 param_178 = screen_uv;
        float3 param_179 = energy_compensation;
        float3 param_180 = diffuse_light;
        float3 param_181 = direct_specular_light;
        light_compute(param_165, param_166, param_167, param_168, param_169, param_170, param_171, param_172, param_173, param_174, param_175, param_176, param_177, param_178, param_179, param_180, param_181);
        alpha = param_177;
        diffuse_light = param_180;
        direct_specular_light = param_181;
    }
    bool _13631;
    if (pt_lit)
    {
        _13631 = dot(pt_light_color, float3(1.0)) > 0.0;
    }
    else
    {
        _13631 = pt_lit;
    }
    bool _13639;
    if (_13631)
    {
        _13639 = (instances.data[instance_index].flags & 2048u) != 0u;
    }
    else
    {
        _13639 = _13631;
    }
    if (_13639)
    {
        float g = implementation_data_block.data.pt_particle_anisotropy;
        float c = dot(-pt_light_dir, fast::normalize(view));
        float hg = (1.0 - (g * g)) / (12.56637096405029296875 * powr(fast::max((1.0 + (g * g)) - ((2.0 * g) * c), 9.9999997473787516355514526367188e-05), 1.5));
        diffuse_light += (pt_light_color * ((0.699999988079071044921875 * hg) + 0.02387324161827564239501953125));
    }
    else
    {
        bool _13685;
        if (pt_lit)
        {
            _13685 = dot(pt_light_color, float3(1.0)) > 0.0;
        }
        else
        {
            _13685 = pt_lit;
        }
        if (_13685)
        {
            float pt_alpha = roughness * roughness;
            float pt_roughness = sqrt(sqrt(fast::min((pt_alpha * pt_alpha) + pt_light_spread, 1.0)));
            float3 param_182 = normal;
            float3 param_183 = pt_light_dir;
            float3 param_184 = fast::normalize(view);
            float param_185 = 0.0;
            float3 param_186 = pt_light_color;
            bool param_187 = true;
            float param_188 = 1.0;
            float3 param_189 = f0;
            float param_190 = pt_roughness;
            float param_191 = metallic;
            float param_192 = 1.0;
            float3 param_193 = albedo;
            float param_194 = alpha;
            float2 param_195 = screen_uv;
            float3 param_196 = energy_compensation;
            float3 param_197 = diffuse_light;
            float3 param_198 = direct_specular_light;
            light_compute(param_182, param_183, param_184, param_185, param_186, param_187, param_188, param_189, param_190, param_191, param_192, param_193, param_194, param_195, param_196, param_197, param_198);
            alpha = param_194;
            diffuse_light = param_197;
            direct_specular_light = param_198;
        }
    }
    uint cluster_omni_offset = cluster_offset;
    uint param_199 = (cluster_omni_offset + implementation_data_block.data.max_cluster_element_count_div_32) + cluster_z;
    uint param_200;
    uint param_201;
    uint param_202;
    uint param_203;
    cluster_get_item_range(param_199, param_200, param_201, param_202, param_203, cluster_buffer);
    uint item_min_2 = param_200;
    uint item_max_2 = param_201;
    uint item_from_2 = param_202;
    uint item_to_2 = param_203;
    item_from_2 = spvSubgroupBroadcastFirst(simd_min(item_from_2));
    item_to_2 = spvSubgroupBroadcastFirst(simd_max(item_to_2));
    if (pt_lit)
    {
        item_to_2 = item_from_2;
    }
    for (uint i_6 = item_from_2; i_6 < item_to_2; i_6++)
    {
        uint mask_2 = cluster_buffer.data[cluster_omni_offset + i_6];
        uint param_204 = i_6;
        uint param_205 = item_min_2;
        uint param_206 = item_max_2;
        mask_2 &= cluster_get_range_clip_mask(param_204, param_205, param_206);
        uint merged_mask_2 = spvSubgroupBroadcastFirst(simd_or(mask_2));
        while (merged_mask_2 != 0u)
        {
            uint bit_2 = uint(int(spvFindUMSB(merged_mask_2)));
            merged_mask_2 &= (~(1u << bit_2));
            if (((1u << bit_2) & mask_2) == 0u)
            {
                continue;
            }
            uint light_index = (32u * i_6) + bit_2;
            if (!((omni_lights.data[light_index].mask & instances.data[instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _13841 = omni_lights.data[light_index].bake_mode == 1u;
            bool _13849;
            if (_13841)
            {
                _13849 = (instances.data[instance_index].flags & 256u) != 0u;
            }
            else
            {
                _13849 = _13841;
            }
            if (_13849)
            {
                continue;
            }
            uint param_207 = light_index;
            float3 param_208 = vertex0;
            float3 param_209 = view;
            float3 param_210 = normal;
            float3 param_211 = vertex_ddx;
            float3 param_212 = vertex_ddy;
            float3 param_213 = f0;
            float param_214 = roughness;
            float param_215 = metallic;
            float param_216 = scene_data.taa_frame_count;
            float3 param_217 = albedo;
            float param_218 = alpha;
            float2 param_219 = screen_uv;
            float3 param_220 = energy_compensation;
            float3 param_221 = diffuse_light;
            float3 param_222 = direct_specular_light;
            light_process_omni(param_207, param_208, param_209, param_210, param_211, param_212, param_213, param_214, param_215, param_216, param_217, param_218, param_219, param_220, param_221, param_222, positional_shadow_offset, SAMPLER_LINEAR_CLAMP, scene_data_block, decal_atlas_srgb, light_projector_sampler, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, gas_glow_texture, gas_glow_data, shadow_sampler, gl_FragCoord, omni_lights, shadow_atlas);
            alpha = param_218;
            diffuse_light = param_221;
            direct_specular_light = param_222;
        }
    }
    uint cluster_spot_offset = cluster_offset + implementation_data_block.data.cluster_type_size;
    uint param_223 = (cluster_spot_offset + implementation_data_block.data.max_cluster_element_count_div_32) + cluster_z;
    uint param_224;
    uint param_225;
    uint param_226;
    uint param_227;
    cluster_get_item_range(param_223, param_224, param_225, param_226, param_227, cluster_buffer);
    uint item_min_3 = param_224;
    uint item_max_3 = param_225;
    uint item_from_3 = param_226;
    uint item_to_3 = param_227;
    item_from_3 = spvSubgroupBroadcastFirst(simd_min(item_from_3));
    item_to_3 = spvSubgroupBroadcastFirst(simd_max(item_to_3));
    if (pt_lit)
    {
        item_to_3 = item_from_3;
    }
    for (uint i_7 = item_from_3; i_7 < item_to_3; i_7++)
    {
        uint mask_3 = cluster_buffer.data[cluster_spot_offset + i_7];
        uint param_228 = i_7;
        uint param_229 = item_min_3;
        uint param_230 = item_max_3;
        mask_3 &= cluster_get_range_clip_mask(param_228, param_229, param_230);
        uint merged_mask_3 = spvSubgroupBroadcastFirst(simd_or(mask_3));
        while (merged_mask_3 != 0u)
        {
            uint bit_3 = uint(int(spvFindUMSB(merged_mask_3)));
            merged_mask_3 &= (~(1u << bit_3));
            if (((1u << bit_3) & mask_3) == 0u)
            {
                continue;
            }
            uint light_index_1 = (32u * i_7) + bit_3;
            if (!((spot_lights.data[light_index_1].mask & instances.data[instance_index].layer_mask) != 0u))
            {
                continue;
            }
            bool _14000 = spot_lights.data[light_index_1].bake_mode == 1u;
            bool _14008;
            if (_14000)
            {
                _14008 = (instances.data[instance_index].flags & 256u) != 0u;
            }
            else
            {
                _14008 = _14000;
            }
            if (_14008)
            {
                continue;
            }
            uint param_231 = light_index_1;
            float3 param_232 = vertex0;
            float3 param_233 = view;
            float3 param_234 = normal;
            float3 param_235 = vertex_ddx;
            float3 param_236 = vertex_ddy;
            float3 param_237 = f0;
            float param_238 = roughness;
            float param_239 = metallic;
            float param_240 = scene_data.taa_frame_count;
            float3 param_241 = albedo;
            float param_242 = alpha;
            float2 param_243 = screen_uv;
            float3 param_244 = energy_compensation;
            float3 param_245 = diffuse_light;
            float3 param_246 = direct_specular_light;
            light_process_spot(param_231, param_232, param_233, param_234, param_235, param_236, param_237, param_238, param_239, param_240, param_241, param_242, param_243, param_244, param_245, param_246, positional_shadow_offset, SAMPLER_LINEAR_CLAMP, scene_data_block, decal_atlas_srgb, light_projector_sampler, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, gas_glow_texture, gas_glow_data, shadow_sampler, gl_FragCoord, shadow_atlas, spot_lights);
            alpha = param_242;
            diffuse_light = param_245;
            direct_specular_light = param_246;
        }
    }
    if (sc_cluster_has_area_light())
    {
        uint cluster_area_offset = cluster_offset + (implementation_data_block.data.cluster_type_size * 2u);
        uint param_247 = (cluster_area_offset + implementation_data_block.data.max_cluster_element_count_div_32) + cluster_z;
        uint param_248;
        uint param_249;
        uint param_250;
        uint param_251;
        cluster_get_item_range(param_247, param_248, param_249, param_250, param_251, cluster_buffer);
        uint item_min_4 = param_248;
        uint item_max_4 = param_249;
        uint item_from_4 = param_250;
        uint item_to_4 = param_251;
        item_from_4 = spvSubgroupBroadcastFirst(simd_min(item_from_4));
        item_to_4 = spvSubgroupBroadcastFirst(simd_max(item_to_4));
        if (pt_lit)
        {
            item_to_4 = item_from_4;
        }
        for (uint i_8 = item_from_4; i_8 < item_to_4; i_8++)
        {
            uint mask_4 = cluster_buffer.data[cluster_area_offset + i_8];
            uint param_252 = i_8;
            uint param_253 = item_min_4;
            uint param_254 = item_max_4;
            mask_4 &= cluster_get_range_clip_mask(param_252, param_253, param_254);
            uint merged_mask_4 = spvSubgroupBroadcastFirst(simd_or(mask_4));
            while (merged_mask_4 != 0u)
            {
                uint bit_4 = uint(int(spvFindUMSB(merged_mask_4)));
                merged_mask_4 &= (~(1u << bit_4));
                if (((1u << bit_4) & mask_4) == 0u)
                {
                    continue;
                }
                uint light_index_2 = (32u * i_8) + bit_4;
                if (!((area_lights.data[light_index_2].mask & instances.data[instance_index].layer_mask) != 0u))
                {
                    continue;
                }
                bool _14163 = area_lights.data[light_index_2].bake_mode == 1u;
                bool _14171;
                if (_14163)
                {
                    _14171 = (instances.data[instance_index].flags & 256u) != 0u;
                }
                else
                {
                    _14171 = _14163;
                }
                if (_14171)
                {
                    continue;
                }
                uint param_255 = light_index_2;
                float3 param_256 = vertex0;
                float3 param_257 = view;
                float3 param_258 = normal;
                float3 param_259 = vertex_ddx;
                float3 param_260 = vertex_ddy;
                float3 param_261 = f0;
                float param_262 = roughness;
                float param_263 = metallic;
                float param_264 = scene_data.taa_frame_count;
                float3 param_265 = albedo;
                float param_266 = alpha;
                float2 param_267 = screen_uv;
                float3 param_268 = energy_compensation;
                float3 param_269 = diffuse_light;
                float3 param_270 = direct_specular_light;
                light_process_area(param_255, param_256, param_257, param_258, param_259, param_260, param_261, param_262, param_263, param_264, param_265, param_266, param_267, param_268, param_269, param_270, SAMPLER_LINEAR_CLAMP, scene_data_block, shadow_sampler, gl_FragCoord, shadow_atlas, area_lights, area_light_atlas, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, ltc_lut1, ltc_lut1Smplr, ltc_lut2, ltc_lut2Smplr);
                alpha = param_266;
                diffuse_light = param_269;
                direct_specular_light = param_270;
            }
        }
    }
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (1.0 - metallic);
    ambient_light *= (1.0 - metallic);
    fog = float4(float2(as_type<half2>(fog_rg)), float2(as_type<half2>(fog_ba)));
    if (sc_material_debug_mode() != 0u)
    {
        emission = material_debug_output;
        ambient_light = float3(0.0);
        diffuse_light = float3(0.0);
        direct_specular_light = float3(0.0);
        indirect_specular_light = float3(0.0);
        sss_strength = 0.0;
        fog = float4(0.0, 0.0, 0.0, 1.0);
    }
    diffuse_buffer = float4((emission + diffuse_light) + ambient_light, sss_strength);
    specular_buffer = float4(direct_specular_light + indirect_specular_light, metallic);
    float4 _14266 = diffuse_buffer;
    float3 _14273 = (_14266.xyz * fog.w) + fog.xyz;
    diffuse_buffer.x = _14273.x;
    diffuse_buffer.y = _14273.y;
    diffuse_buffer.z = _14273.z;
    float4 _14281 = specular_buffer;
    float3 _14285 = _14281.xyz * fog.w;
    specular_buffer.x = _14285.x;
    specular_buffer.y = _14285.y;
    specular_buffer.z = _14285.z;
    float2 position_clip = (screen_position.xy / float2(screen_position.w)) - scene_data.taa_jitter;
    float2 prev_position_clip = (prev_screen_position.xy / float2(prev_screen_position.w)) - scene_data_block.prev_data.taa_jitter;
    float2 position_uv = position_clip * float2(0.5);
    float2 prev_position_uv = prev_position_clip * float2(0.5);
    motion_vector = float4(prev_position_uv - position_uv, 0.0, fast::clamp(alpha, 0.0, 1.0));
    float2 view_uv = (gl_FragCoord.xy * implementation_data_block.data.frag_coord_scale) * scene_data.screen_pixel_size;
    float2 off_pixel = abs((((screen_position.xy / float2(screen_position.w)) * 0.5) + float2(0.5)) - view_uv);
    if (!all(off_pixel < (scene_data.screen_pixel_size * (2.0 * implementation_data_block.data.frag_coord_scale))))
    {
        SceneData param_271 = scene_data;
        float2 param_272 = view_uv;
        float param_273 = gl_FragCoord.z;
        motion_vector = float4(camera_motion(param_271, param_272, param_273, scene_data_block), 0.0, 0.0);
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    main0_out out = {};
    float global_shadow_texel = 0.0;
    bool peel_layer_seen = false;
    float positional_shadow_offset = 0.0;
    bool peel_dropped = false;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 22528u) != 0u)
    {
        discard_fragment();
    }
    SceneData _14386;
    _14386.projection_matrix = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
    _14386.inv_projection_matrix = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
    _14386.inv_view_matrix = (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix;
    _14386.view_matrix = (*spvDescriptorSet1.scene_data_block).data.view_matrix;
    _14386.projection_matrix_view[0] = (*spvDescriptorSet1.scene_data_block).data.projection_matrix_view[0];
    _14386.projection_matrix_view[1] = (*spvDescriptorSet1.scene_data_block).data.projection_matrix_view[1];
    _14386.inv_projection_matrix_view[0] = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix_view[0];
    _14386.inv_projection_matrix_view[1] = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix_view[1];
    _14386.eye_offset[0] = (*spvDescriptorSet1.scene_data_block).data.eye_offset[0];
    _14386.eye_offset[1] = (*spvDescriptorSet1.scene_data_block).data.eye_offset[1];
    _14386.main_cam_inv_view_matrix = (*spvDescriptorSet1.scene_data_block).data.main_cam_inv_view_matrix;
    _14386.viewport_size = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    _14386.screen_pixel_size = (*spvDescriptorSet1.scene_data_block).data.screen_pixel_size;
    _14386.directional_penumbra_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[0];
    _14386.directional_penumbra_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[1];
    _14386.directional_penumbra_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[2];
    _14386.directional_penumbra_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[3];
    _14386.directional_penumbra_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[4];
    _14386.directional_penumbra_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[5];
    _14386.directional_penumbra_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[6];
    _14386.directional_penumbra_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[7];
    _14386.directional_penumbra_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[8];
    _14386.directional_penumbra_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[9];
    _14386.directional_penumbra_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[10];
    _14386.directional_penumbra_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[11];
    _14386.directional_penumbra_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[12];
    _14386.directional_penumbra_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[13];
    _14386.directional_penumbra_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[14];
    _14386.directional_penumbra_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[15];
    _14386.directional_penumbra_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[16];
    _14386.directional_penumbra_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[17];
    _14386.directional_penumbra_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[18];
    _14386.directional_penumbra_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[19];
    _14386.directional_penumbra_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[20];
    _14386.directional_penumbra_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[21];
    _14386.directional_penumbra_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[22];
    _14386.directional_penumbra_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[23];
    _14386.directional_penumbra_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[24];
    _14386.directional_penumbra_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[25];
    _14386.directional_penumbra_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[26];
    _14386.directional_penumbra_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[27];
    _14386.directional_penumbra_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[28];
    _14386.directional_penumbra_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[29];
    _14386.directional_penumbra_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[30];
    _14386.directional_penumbra_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[31];
    _14386.directional_soft_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[0];
    _14386.directional_soft_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[1];
    _14386.directional_soft_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[2];
    _14386.directional_soft_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[3];
    _14386.directional_soft_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[4];
    _14386.directional_soft_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[5];
    _14386.directional_soft_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[6];
    _14386.directional_soft_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[7];
    _14386.directional_soft_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[8];
    _14386.directional_soft_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[9];
    _14386.directional_soft_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[10];
    _14386.directional_soft_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[11];
    _14386.directional_soft_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[12];
    _14386.directional_soft_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[13];
    _14386.directional_soft_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[14];
    _14386.directional_soft_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[15];
    _14386.directional_soft_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[16];
    _14386.directional_soft_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[17];
    _14386.directional_soft_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[18];
    _14386.directional_soft_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[19];
    _14386.directional_soft_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[20];
    _14386.directional_soft_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[21];
    _14386.directional_soft_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[22];
    _14386.directional_soft_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[23];
    _14386.directional_soft_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[24];
    _14386.directional_soft_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[25];
    _14386.directional_soft_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[26];
    _14386.directional_soft_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[27];
    _14386.directional_soft_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[28];
    _14386.directional_soft_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[29];
    _14386.directional_soft_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[30];
    _14386.directional_soft_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[31];
    _14386.penumbra_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[0];
    _14386.penumbra_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[1];
    _14386.penumbra_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[2];
    _14386.penumbra_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[3];
    _14386.penumbra_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[4];
    _14386.penumbra_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[5];
    _14386.penumbra_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[6];
    _14386.penumbra_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[7];
    _14386.penumbra_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[8];
    _14386.penumbra_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[9];
    _14386.penumbra_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[10];
    _14386.penumbra_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[11];
    _14386.penumbra_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[12];
    _14386.penumbra_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[13];
    _14386.penumbra_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[14];
    _14386.penumbra_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[15];
    _14386.penumbra_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[16];
    _14386.penumbra_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[17];
    _14386.penumbra_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[18];
    _14386.penumbra_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[19];
    _14386.penumbra_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[20];
    _14386.penumbra_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[21];
    _14386.penumbra_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[22];
    _14386.penumbra_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[23];
    _14386.penumbra_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[24];
    _14386.penumbra_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[25];
    _14386.penumbra_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[26];
    _14386.penumbra_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[27];
    _14386.penumbra_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[28];
    _14386.penumbra_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[29];
    _14386.penumbra_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[30];
    _14386.penumbra_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[31];
    _14386.soft_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[0];
    _14386.soft_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[1];
    _14386.soft_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[2];
    _14386.soft_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[3];
    _14386.soft_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[4];
    _14386.soft_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[5];
    _14386.soft_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[6];
    _14386.soft_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[7];
    _14386.soft_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[8];
    _14386.soft_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[9];
    _14386.soft_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[10];
    _14386.soft_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[11];
    _14386.soft_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[12];
    _14386.soft_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[13];
    _14386.soft_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[14];
    _14386.soft_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[15];
    _14386.soft_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[16];
    _14386.soft_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[17];
    _14386.soft_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[18];
    _14386.soft_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[19];
    _14386.soft_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[20];
    _14386.soft_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[21];
    _14386.soft_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[22];
    _14386.soft_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[23];
    _14386.soft_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[24];
    _14386.soft_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[25];
    _14386.soft_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[26];
    _14386.soft_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[27];
    _14386.soft_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[28];
    _14386.soft_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[29];
    _14386.soft_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[30];
    _14386.soft_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[31];
    _14386.shadow_atlas_pixel_size = (*spvDescriptorSet1.scene_data_block).data.shadow_atlas_pixel_size;
    _14386.directional_shadow_pixel_size = (*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size;
    _14386.radiance_pixel_size = (*spvDescriptorSet1.scene_data_block).data.radiance_pixel_size;
    _14386.radiance_border_size = (*spvDescriptorSet1.scene_data_block).data.radiance_border_size;
    _14386.reflection_atlas_border_size = (*spvDescriptorSet1.scene_data_block).data.reflection_atlas_border_size;
    _14386.directional_light_count = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    _14386.dual_paraboloid_side = (*spvDescriptorSet1.scene_data_block).data.dual_paraboloid_side;
    _14386.z_far = (*spvDescriptorSet1.scene_data_block).data.z_far;
    _14386.z_near = (*spvDescriptorSet1.scene_data_block).data.z_near;
    _14386.roughness_limiter_amount = (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_amount;
    _14386.roughness_limiter_limit = (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_limit;
    _14386.opaque_prepass_threshold = (*spvDescriptorSet1.scene_data_block).data.opaque_prepass_threshold;
    _14386.flags = (*spvDescriptorSet1.scene_data_block).data.flags;
    _14386.radiance_inverse_xform = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform;
    _14386.ambient_light_color_energy = (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy;
    _14386.ambient_color_sky_mix = (*spvDescriptorSet1.scene_data_block).data.ambient_color_sky_mix;
    _14386.fog_density = (*spvDescriptorSet1.scene_data_block).data.fog_density;
    _14386.fog_height = (*spvDescriptorSet1.scene_data_block).data.fog_height;
    _14386.fog_height_density = (*spvDescriptorSet1.scene_data_block).data.fog_height_density;
    _14386.fog_depth_curve = (*spvDescriptorSet1.scene_data_block).data.fog_depth_curve;
    _14386.fog_depth_begin = (*spvDescriptorSet1.scene_data_block).data.fog_depth_begin;
    _14386.fog_depth_end = (*spvDescriptorSet1.scene_data_block).data.fog_depth_end;
    _14386.fog_sun_scatter = (*spvDescriptorSet1.scene_data_block).data.fog_sun_scatter;
    _14386.fog_light_color = float3((*spvDescriptorSet1.scene_data_block).data.fog_light_color);
    _14386.fog_aerial_perspective = (*spvDescriptorSet1.scene_data_block).data.fog_aerial_perspective;
    _14386.time = (*spvDescriptorSet1.scene_data_block).data.time;
    _14386.taa_frame_count = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
    _14386.taa_jitter = (*spvDescriptorSet1.scene_data_block).data.taa_jitter;
    _14386.emissive_exposure_normalization = (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
    _14386.IBL_exposure_normalization = (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization;
    _14386.camera_visible_layers = (*spvDescriptorSet1.scene_data_block).data.camera_visible_layers;
    _14386.pass_alpha_multiplier = (*spvDescriptorSet1.scene_data_block).data.pass_alpha_multiplier;
    _14386.fog_sky_affect = (*spvDescriptorSet1.scene_data_block).data.fog_sky_affect;
    _14386.frame_number = (*spvDescriptorSet1.scene_data_block).data.frame_number;
    _14386.fog_height_falloff = (*spvDescriptorSet1.scene_data_block).data.fog_height_falloff;
    _14386.fog_height_start = (*spvDescriptorSet1.scene_data_block).data.fog_height_start;
    _14386.shadow_texel = (*spvDescriptorSet1.scene_data_block).data.shadow_texel;
    _14386.volumetric_fog_inv_length = (*spvDescriptorSet1.scene_data_block).data.volumetric_fog_inv_length;
    _14386.volumetric_fog_detail_spread = (*spvDescriptorSet1.scene_data_block).data.volumetric_fog_detail_spread;
    _14386.volumetric_fog_sampling = (*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling;
    _14386.buffer_uv_scale_x = (*spvDescriptorSet1.scene_data_block).data.buffer_uv_scale_x;
    _14386.buffer_uv_scale_y = (*spvDescriptorSet1.scene_data_block).data.buffer_uv_scale_y;
    _14386.ssao_light_affect = (*spvDescriptorSet1.scene_data_block).data.ssao_light_affect;
    _14386.ssao_ao_affect = (*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect;
    _14386.dice_spacing_per_metre = (*spvDescriptorSet1.scene_data_block).data.dice_spacing_per_metre;
    _14386.dice_spacing = (*spvDescriptorSet1.scene_data_block).data.dice_spacing;
    _14386.dice_fade_scale = (*spvDescriptorSet1.scene_data_block).data.dice_fade_scale;
    _14386.dice_fade_bias = (*spvDescriptorSet1.scene_data_block).data.dice_fade_bias;
    _14386.dice_pixel_per_metre = (*spvDescriptorSet1.scene_data_block).data.dice_pixel_per_metre;
    _14386.dice_pixel = (*spvDescriptorSet1.scene_data_block).data.dice_pixel;
    _14386.dice_off_view_scale = (*spvDescriptorSet1.scene_data_block).data.dice_off_view_scale;
    _14386.thin_caster_push = (*spvDescriptorSet1.scene_data_block).data.thin_caster_push;
    _14386.dice_view_sides = (*spvDescriptorSet1.scene_data_block).data.dice_view_sides;
    SceneData param = _14386;
    fragment_shader(param, global_shadow_texel, positional_shadow_offset, spvDescriptorSet0.dfg, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, (*spvDescriptorSet1.voxel_gi_instances), spvDescriptorSet1.voxel_gi_textures, (*spvDescriptorSet0.sdfgi), spvDescriptorSet1.sdfgi_occlusion_cascades, spvDescriptorSet1.sdfgi_lightprobe_texture, spvDescriptorSet0.gas_glow_texture, (*spvDescriptorSet0.gas_glow_data), spvDescriptorSet0.shadow_sampler, gl_FragCoord, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet0.omni_lights), spvDescriptorSet1.shadow_atlas, (*spvDescriptorSet0.spot_lights), (*spvDescriptorSet0.area_lights), spvDescriptorSet0.area_light_atlas, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet0.ltc_lut1, spvDescriptorSet0.ltc_lut1Smplr, spvDescriptorSet0.ltc_lut2, spvDescriptorSet0.ltc_lut2Smplr, (*spvDescriptorSet0.reflections), spvDescriptorSet1.reflection_atlas, (*spvDescriptorSet1.implementation_data_block), spvDescriptorSet1.volumetric_fog_texture, spvDescriptorSet0.volumetric_fog_noise, spvDescriptorSet1.radiance_octmap, (*spvDescriptorSet1.cluster_buffer), spvDescriptorSet0.volume_shadow_texture, spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b, in.instance_index_interp, in.vertex_interp, (*spvDescriptorSet1.instances), in.normal_interp, in.uv_interp, spvDescriptorSet3.m_texture_albedo, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_texture_metallic, spvDescriptorSet3.m_texture_roughness, (*spvDescriptorSet0.decals), spvDescriptorSet1.decal_sampler, spvDescriptorSet0.decal_atlas, spvDescriptorSet1.pt_light_cache_irradiance, spvDescriptorSet1.pt_light_cache_direction, gl_FrontFacing, spvDescriptorSet1.normal_roughness_buffer, spvDescriptorSet1.ambient_buffer, spvDescriptorSet1.reflection_buffer, spvDescriptorSet1.ao_buffer, spvDescriptorSet1.ssil_buffer, spvDescriptorSet1.ssr_mip_level_buffer, spvDescriptorSet1.ssr_buffer, spvDescriptorSet1.directional_shadow_atlas, spvDescriptorSet1.screen_space_shadow, out.diffuse_buffer, out.specular_buffer, in.screen_position, in.prev_screen_position, out.motion_vector);
    if (peel_dropped)
    {
        discard_fragment();
    }
    return out;
}

