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

constant uint pso_sc_packed_1_tmp [[function_constant(1)]];
constant uint pso_sc_packed_1 = is_function_constant_defined(pso_sc_packed_1_tmp) ? pso_sc_packed_1_tmp : 0u;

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

struct ShadowViews
{
    uint4 records;
    float4 rect[128];
    float4 origin[128];
    SceneData_1 data[1];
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

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;
constant bool sc_emulate_point_size_tmp [[function_constant(2)]];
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

struct CloudSkyDataBlock
{
    float4 rect;
    float4 info;
};

struct ClusterBuffer
{
    uint data[1];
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
    texture2d<float> shadow_atlas [[id(5)]];
    texture2d<float> directional_shadow_atlas [[id(6)]];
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

constant spvUnsafeArray<float, 16> _230 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float2 uv_interp [[user(locn3)]];
    uint instance_index_interp [[user(locn10)]];
    uint shadow_view_interp [[user(locn13)]];
};

static inline __attribute__((always_inline))
uint sc_packed_1()
{
    return pso_sc_packed_1;
}

static inline __attribute__((always_inline))
bool sc_shadow_views()
{
    return ((sc_packed_1() >> uint(16)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool prepass_cut_done()
{
    return false;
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
    bool _136;
    if (!false)
    {
        _136 = !(!sc_camera_cutout_off());
    }
    else
    {
        _136 = false;
    }
    if (_136)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _164;
    if (m_p_projection[3].w == 1.0)
    {
        _164 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _164 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _164;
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
    return m_w > ((_230[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
void fragment_shader(thread const SceneData& scene_data, thread float& global_shadow_texel, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, thread uint& instance_index_interp, thread float4& fs_frag_coord, thread float3& vertex_interp, const device InstanceDataBuffer& __restrict instances, thread float2& uv_interp, constant ImplementationDataBlock& implementation_data_block, constant SceneDataBlock& scene_data_block, texture2d<float> m_texture_albedo, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_texture_metallic, texture2d<float> m_texture_roughness)
{
    global_shadow_texel = scene_data.shadow_texel;
    uint instance_index = instance_index_interp & 16777215u;
    uint record_fade = instance_index_interp >> 24u;
    bool _267 = record_fade != 0u;
    bool _272;
    if (_267)
    {
        _272 = !prepass_cut_done();
    }
    else
    {
        _272 = _267;
    }
    if (_272)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(fs_frag_coord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _301;
        if ((record_fade & 128u) != 0u)
        {
            _301 = threshold >= share;
        }
        else
        {
            _301 = threshold < share;
        }
        if (_301)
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
        float2 p = fs_frag_coord.xy + float2(5.588237762451171875 * float(uint(scene_data.taa_frame_count) & 63u));
        float _noise = fract(52.98291778564453125 * fract(dot(p, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        if (_noise >= alpha_highp)
        {
            discard_fragment();
        }
        alpha_highp = 1.0;
    }
    float3 binormal = float3(0.0);
    float3 tangent = float3(0.0);
    float2 uv = uv_interp;
    float normal_map_depth = 1.0;
    float2 screen_uv = (fs_frag_coord.xy * implementation_data_block.data.frag_coord_scale) * scene_data.screen_pixel_size;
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
    bool _603 = !((scene_data_block.data.flags & 128u) != 0u);
    bool _611;
    if (_603)
    {
        _611 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _611 = _603;
    }
    bool _632;
    if (_611)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = scene_data.projection_matrix;
        float2 param_3 = fs_frag_coord.xy;
        _632 = m_camera_cutout_discard(param, param_1, param_2, param_3, global_shader_uniforms, material);
    }
    else
    {
        _632 = _611;
    }
    if (_632)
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
    float3 view = view_highp;
    float3 direct_specular_light = float3(0.0);
    float3 indirect_specular_light = float3(0.0);
    float3 diffuse_light = float3(0.0);
    float3 ambient_light = float3(0.0);
    bool pt_lit = false;
    float3 pt_ambient = float3(0.0);
    float3 pt_light_color = float3(0.0);
    float3 pt_light_dir = float3(0.0, 1.0, 0.0);
    float pt_light_spread = 0.0;
    emission *= scene_data.emissive_exposure_normalization;
}

fragment void main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], float4 gl_FragCoord [[position]])
{
    float global_shadow_texel = 0.0;
    bool peel_layer_seen = false;
    float positional_shadow_offset = 0.0;
    float4 fs_frag_coord = gl_FragCoord;
    if (sc_shadow_views())
    {
        float4 _732 = fs_frag_coord;
        float2 _734 = _732.xy - (*spvDescriptorSet1.shadow_views).origin[in.shadow_view_interp].xy;
        fs_frag_coord.x = _734.x;
        fs_frag_coord.y = _734.y;
    }
    bool peel_dropped = false;
    if (((*spvDescriptorSet1.scene_data_block).data.flags & 22528u) != 0u)
    {
        discard_fragment();
    }
    if (sc_shadow_views())
    {
        SceneData _755;
        _755.projection_matrix = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].projection_matrix;
        _755.inv_projection_matrix = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].inv_projection_matrix;
        _755.inv_view_matrix = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].inv_view_matrix;
        _755.view_matrix = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].view_matrix;
        _755.projection_matrix_view[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].projection_matrix_view[0];
        _755.projection_matrix_view[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].projection_matrix_view[1];
        _755.inv_projection_matrix_view[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].inv_projection_matrix_view[0];
        _755.inv_projection_matrix_view[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].inv_projection_matrix_view[1];
        _755.eye_offset[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].eye_offset[0];
        _755.eye_offset[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].eye_offset[1];
        _755.main_cam_inv_view_matrix = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].main_cam_inv_view_matrix;
        _755.viewport_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].viewport_size;
        _755.screen_pixel_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].screen_pixel_size;
        _755.directional_penumbra_shadow_kernel[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[0];
        _755.directional_penumbra_shadow_kernel[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[1];
        _755.directional_penumbra_shadow_kernel[2] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[2];
        _755.directional_penumbra_shadow_kernel[3] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[3];
        _755.directional_penumbra_shadow_kernel[4] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[4];
        _755.directional_penumbra_shadow_kernel[5] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[5];
        _755.directional_penumbra_shadow_kernel[6] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[6];
        _755.directional_penumbra_shadow_kernel[7] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[7];
        _755.directional_penumbra_shadow_kernel[8] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[8];
        _755.directional_penumbra_shadow_kernel[9] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[9];
        _755.directional_penumbra_shadow_kernel[10] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[10];
        _755.directional_penumbra_shadow_kernel[11] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[11];
        _755.directional_penumbra_shadow_kernel[12] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[12];
        _755.directional_penumbra_shadow_kernel[13] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[13];
        _755.directional_penumbra_shadow_kernel[14] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[14];
        _755.directional_penumbra_shadow_kernel[15] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[15];
        _755.directional_penumbra_shadow_kernel[16] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[16];
        _755.directional_penumbra_shadow_kernel[17] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[17];
        _755.directional_penumbra_shadow_kernel[18] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[18];
        _755.directional_penumbra_shadow_kernel[19] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[19];
        _755.directional_penumbra_shadow_kernel[20] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[20];
        _755.directional_penumbra_shadow_kernel[21] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[21];
        _755.directional_penumbra_shadow_kernel[22] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[22];
        _755.directional_penumbra_shadow_kernel[23] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[23];
        _755.directional_penumbra_shadow_kernel[24] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[24];
        _755.directional_penumbra_shadow_kernel[25] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[25];
        _755.directional_penumbra_shadow_kernel[26] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[26];
        _755.directional_penumbra_shadow_kernel[27] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[27];
        _755.directional_penumbra_shadow_kernel[28] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[28];
        _755.directional_penumbra_shadow_kernel[29] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[29];
        _755.directional_penumbra_shadow_kernel[30] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[30];
        _755.directional_penumbra_shadow_kernel[31] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_penumbra_shadow_kernel[31];
        _755.directional_soft_shadow_kernel[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[0];
        _755.directional_soft_shadow_kernel[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[1];
        _755.directional_soft_shadow_kernel[2] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[2];
        _755.directional_soft_shadow_kernel[3] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[3];
        _755.directional_soft_shadow_kernel[4] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[4];
        _755.directional_soft_shadow_kernel[5] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[5];
        _755.directional_soft_shadow_kernel[6] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[6];
        _755.directional_soft_shadow_kernel[7] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[7];
        _755.directional_soft_shadow_kernel[8] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[8];
        _755.directional_soft_shadow_kernel[9] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[9];
        _755.directional_soft_shadow_kernel[10] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[10];
        _755.directional_soft_shadow_kernel[11] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[11];
        _755.directional_soft_shadow_kernel[12] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[12];
        _755.directional_soft_shadow_kernel[13] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[13];
        _755.directional_soft_shadow_kernel[14] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[14];
        _755.directional_soft_shadow_kernel[15] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[15];
        _755.directional_soft_shadow_kernel[16] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[16];
        _755.directional_soft_shadow_kernel[17] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[17];
        _755.directional_soft_shadow_kernel[18] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[18];
        _755.directional_soft_shadow_kernel[19] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[19];
        _755.directional_soft_shadow_kernel[20] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[20];
        _755.directional_soft_shadow_kernel[21] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[21];
        _755.directional_soft_shadow_kernel[22] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[22];
        _755.directional_soft_shadow_kernel[23] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[23];
        _755.directional_soft_shadow_kernel[24] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[24];
        _755.directional_soft_shadow_kernel[25] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[25];
        _755.directional_soft_shadow_kernel[26] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[26];
        _755.directional_soft_shadow_kernel[27] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[27];
        _755.directional_soft_shadow_kernel[28] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[28];
        _755.directional_soft_shadow_kernel[29] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[29];
        _755.directional_soft_shadow_kernel[30] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[30];
        _755.directional_soft_shadow_kernel[31] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_soft_shadow_kernel[31];
        _755.penumbra_shadow_kernel[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[0];
        _755.penumbra_shadow_kernel[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[1];
        _755.penumbra_shadow_kernel[2] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[2];
        _755.penumbra_shadow_kernel[3] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[3];
        _755.penumbra_shadow_kernel[4] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[4];
        _755.penumbra_shadow_kernel[5] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[5];
        _755.penumbra_shadow_kernel[6] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[6];
        _755.penumbra_shadow_kernel[7] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[7];
        _755.penumbra_shadow_kernel[8] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[8];
        _755.penumbra_shadow_kernel[9] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[9];
        _755.penumbra_shadow_kernel[10] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[10];
        _755.penumbra_shadow_kernel[11] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[11];
        _755.penumbra_shadow_kernel[12] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[12];
        _755.penumbra_shadow_kernel[13] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[13];
        _755.penumbra_shadow_kernel[14] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[14];
        _755.penumbra_shadow_kernel[15] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[15];
        _755.penumbra_shadow_kernel[16] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[16];
        _755.penumbra_shadow_kernel[17] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[17];
        _755.penumbra_shadow_kernel[18] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[18];
        _755.penumbra_shadow_kernel[19] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[19];
        _755.penumbra_shadow_kernel[20] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[20];
        _755.penumbra_shadow_kernel[21] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[21];
        _755.penumbra_shadow_kernel[22] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[22];
        _755.penumbra_shadow_kernel[23] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[23];
        _755.penumbra_shadow_kernel[24] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[24];
        _755.penumbra_shadow_kernel[25] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[25];
        _755.penumbra_shadow_kernel[26] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[26];
        _755.penumbra_shadow_kernel[27] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[27];
        _755.penumbra_shadow_kernel[28] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[28];
        _755.penumbra_shadow_kernel[29] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[29];
        _755.penumbra_shadow_kernel[30] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[30];
        _755.penumbra_shadow_kernel[31] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].penumbra_shadow_kernel[31];
        _755.soft_shadow_kernel[0] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[0];
        _755.soft_shadow_kernel[1] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[1];
        _755.soft_shadow_kernel[2] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[2];
        _755.soft_shadow_kernel[3] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[3];
        _755.soft_shadow_kernel[4] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[4];
        _755.soft_shadow_kernel[5] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[5];
        _755.soft_shadow_kernel[6] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[6];
        _755.soft_shadow_kernel[7] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[7];
        _755.soft_shadow_kernel[8] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[8];
        _755.soft_shadow_kernel[9] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[9];
        _755.soft_shadow_kernel[10] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[10];
        _755.soft_shadow_kernel[11] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[11];
        _755.soft_shadow_kernel[12] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[12];
        _755.soft_shadow_kernel[13] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[13];
        _755.soft_shadow_kernel[14] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[14];
        _755.soft_shadow_kernel[15] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[15];
        _755.soft_shadow_kernel[16] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[16];
        _755.soft_shadow_kernel[17] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[17];
        _755.soft_shadow_kernel[18] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[18];
        _755.soft_shadow_kernel[19] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[19];
        _755.soft_shadow_kernel[20] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[20];
        _755.soft_shadow_kernel[21] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[21];
        _755.soft_shadow_kernel[22] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[22];
        _755.soft_shadow_kernel[23] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[23];
        _755.soft_shadow_kernel[24] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[24];
        _755.soft_shadow_kernel[25] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[25];
        _755.soft_shadow_kernel[26] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[26];
        _755.soft_shadow_kernel[27] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[27];
        _755.soft_shadow_kernel[28] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[28];
        _755.soft_shadow_kernel[29] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[29];
        _755.soft_shadow_kernel[30] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[30];
        _755.soft_shadow_kernel[31] = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].soft_shadow_kernel[31];
        _755.shadow_atlas_pixel_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].shadow_atlas_pixel_size;
        _755.directional_shadow_pixel_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_shadow_pixel_size;
        _755.radiance_pixel_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].radiance_pixel_size;
        _755.radiance_border_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].radiance_border_size;
        _755.reflection_atlas_border_size = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].reflection_atlas_border_size;
        _755.directional_light_count = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].directional_light_count;
        _755.dual_paraboloid_side = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dual_paraboloid_side;
        _755.z_far = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].z_far;
        _755.z_near = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].z_near;
        _755.roughness_limiter_amount = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].roughness_limiter_amount;
        _755.roughness_limiter_limit = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].roughness_limiter_limit;
        _755.opaque_prepass_threshold = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].opaque_prepass_threshold;
        _755.flags = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].flags;
        _755.radiance_inverse_xform = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].radiance_inverse_xform;
        _755.ambient_light_color_energy = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].ambient_light_color_energy;
        _755.ambient_color_sky_mix = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].ambient_color_sky_mix;
        _755.fog_density = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_density;
        _755.fog_height = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_height;
        _755.fog_height_density = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_height_density;
        _755.fog_depth_curve = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_depth_curve;
        _755.fog_depth_begin = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_depth_begin;
        _755.fog_depth_end = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_depth_end;
        _755.fog_sun_scatter = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_sun_scatter;
        _755.fog_light_color = float3((*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_light_color);
        _755.fog_aerial_perspective = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_aerial_perspective;
        _755.time = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].time;
        _755.taa_frame_count = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].taa_frame_count;
        _755.taa_jitter = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].taa_jitter;
        _755.emissive_exposure_normalization = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].emissive_exposure_normalization;
        _755.IBL_exposure_normalization = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].IBL_exposure_normalization;
        _755.camera_visible_layers = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].camera_visible_layers;
        _755.pass_alpha_multiplier = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].pass_alpha_multiplier;
        _755.fog_sky_affect = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_sky_affect;
        _755.frame_number = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].frame_number;
        _755.fog_height_falloff = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_height_falloff;
        _755.fog_height_start = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].fog_height_start;
        _755.shadow_texel = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].shadow_texel;
        _755.volumetric_fog_inv_length = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].volumetric_fog_inv_length;
        _755.volumetric_fog_detail_spread = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].volumetric_fog_detail_spread;
        _755.volumetric_fog_sampling = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].volumetric_fog_sampling;
        _755.buffer_uv_scale_x = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].buffer_uv_scale_x;
        _755.buffer_uv_scale_y = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].buffer_uv_scale_y;
        _755.ssao_light_affect = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].ssao_light_affect;
        _755.ssao_ao_affect = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].ssao_ao_affect;
        _755.dice_spacing_per_metre = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_spacing_per_metre;
        _755.dice_spacing = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_spacing;
        _755.dice_fade_scale = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_fade_scale;
        _755.dice_fade_bias = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_fade_bias;
        _755.dice_pixel_per_metre = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_pixel_per_metre;
        _755.dice_pixel = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_pixel;
        _755.dice_off_view_scale = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_off_view_scale;
        _755.thin_caster_push = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].thin_caster_push;
        _755.dice_view_sides = (*spvDescriptorSet1.shadow_views).data[in.shadow_view_interp].dice_view_sides;
        SceneData param = _755;
        fragment_shader(param, global_shadow_texel, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), in.instance_index_interp, fs_frag_coord, in.vertex_interp, (*spvDescriptorSet1.instances), in.uv_interp, (*spvDescriptorSet1.implementation_data_block), (*spvDescriptorSet1.scene_data_block), spvDescriptorSet3.m_texture_albedo, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_texture_metallic, spvDescriptorSet3.m_texture_roughness);
    }
    else
    {
        SceneData _762;
        _762.projection_matrix = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
        _762.inv_projection_matrix = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
        _762.inv_view_matrix = (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix;
        _762.view_matrix = (*spvDescriptorSet1.scene_data_block).data.view_matrix;
        _762.projection_matrix_view[0] = (*spvDescriptorSet1.scene_data_block).data.projection_matrix_view[0];
        _762.projection_matrix_view[1] = (*spvDescriptorSet1.scene_data_block).data.projection_matrix_view[1];
        _762.inv_projection_matrix_view[0] = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix_view[0];
        _762.inv_projection_matrix_view[1] = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix_view[1];
        _762.eye_offset[0] = (*spvDescriptorSet1.scene_data_block).data.eye_offset[0];
        _762.eye_offset[1] = (*spvDescriptorSet1.scene_data_block).data.eye_offset[1];
        _762.main_cam_inv_view_matrix = (*spvDescriptorSet1.scene_data_block).data.main_cam_inv_view_matrix;
        _762.viewport_size = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
        _762.screen_pixel_size = (*spvDescriptorSet1.scene_data_block).data.screen_pixel_size;
        _762.directional_penumbra_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[0];
        _762.directional_penumbra_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[1];
        _762.directional_penumbra_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[2];
        _762.directional_penumbra_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[3];
        _762.directional_penumbra_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[4];
        _762.directional_penumbra_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[5];
        _762.directional_penumbra_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[6];
        _762.directional_penumbra_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[7];
        _762.directional_penumbra_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[8];
        _762.directional_penumbra_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[9];
        _762.directional_penumbra_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[10];
        _762.directional_penumbra_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[11];
        _762.directional_penumbra_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[12];
        _762.directional_penumbra_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[13];
        _762.directional_penumbra_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[14];
        _762.directional_penumbra_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[15];
        _762.directional_penumbra_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[16];
        _762.directional_penumbra_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[17];
        _762.directional_penumbra_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[18];
        _762.directional_penumbra_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[19];
        _762.directional_penumbra_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[20];
        _762.directional_penumbra_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[21];
        _762.directional_penumbra_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[22];
        _762.directional_penumbra_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[23];
        _762.directional_penumbra_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[24];
        _762.directional_penumbra_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[25];
        _762.directional_penumbra_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[26];
        _762.directional_penumbra_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[27];
        _762.directional_penumbra_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[28];
        _762.directional_penumbra_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[29];
        _762.directional_penumbra_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[30];
        _762.directional_penumbra_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.directional_penumbra_shadow_kernel[31];
        _762.directional_soft_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[0];
        _762.directional_soft_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[1];
        _762.directional_soft_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[2];
        _762.directional_soft_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[3];
        _762.directional_soft_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[4];
        _762.directional_soft_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[5];
        _762.directional_soft_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[6];
        _762.directional_soft_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[7];
        _762.directional_soft_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[8];
        _762.directional_soft_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[9];
        _762.directional_soft_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[10];
        _762.directional_soft_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[11];
        _762.directional_soft_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[12];
        _762.directional_soft_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[13];
        _762.directional_soft_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[14];
        _762.directional_soft_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[15];
        _762.directional_soft_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[16];
        _762.directional_soft_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[17];
        _762.directional_soft_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[18];
        _762.directional_soft_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[19];
        _762.directional_soft_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[20];
        _762.directional_soft_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[21];
        _762.directional_soft_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[22];
        _762.directional_soft_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[23];
        _762.directional_soft_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[24];
        _762.directional_soft_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[25];
        _762.directional_soft_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[26];
        _762.directional_soft_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[27];
        _762.directional_soft_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[28];
        _762.directional_soft_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[29];
        _762.directional_soft_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[30];
        _762.directional_soft_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.directional_soft_shadow_kernel[31];
        _762.penumbra_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[0];
        _762.penumbra_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[1];
        _762.penumbra_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[2];
        _762.penumbra_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[3];
        _762.penumbra_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[4];
        _762.penumbra_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[5];
        _762.penumbra_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[6];
        _762.penumbra_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[7];
        _762.penumbra_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[8];
        _762.penumbra_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[9];
        _762.penumbra_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[10];
        _762.penumbra_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[11];
        _762.penumbra_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[12];
        _762.penumbra_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[13];
        _762.penumbra_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[14];
        _762.penumbra_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[15];
        _762.penumbra_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[16];
        _762.penumbra_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[17];
        _762.penumbra_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[18];
        _762.penumbra_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[19];
        _762.penumbra_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[20];
        _762.penumbra_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[21];
        _762.penumbra_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[22];
        _762.penumbra_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[23];
        _762.penumbra_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[24];
        _762.penumbra_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[25];
        _762.penumbra_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[26];
        _762.penumbra_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[27];
        _762.penumbra_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[28];
        _762.penumbra_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[29];
        _762.penumbra_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[30];
        _762.penumbra_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.penumbra_shadow_kernel[31];
        _762.soft_shadow_kernel[0] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[0];
        _762.soft_shadow_kernel[1] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[1];
        _762.soft_shadow_kernel[2] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[2];
        _762.soft_shadow_kernel[3] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[3];
        _762.soft_shadow_kernel[4] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[4];
        _762.soft_shadow_kernel[5] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[5];
        _762.soft_shadow_kernel[6] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[6];
        _762.soft_shadow_kernel[7] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[7];
        _762.soft_shadow_kernel[8] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[8];
        _762.soft_shadow_kernel[9] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[9];
        _762.soft_shadow_kernel[10] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[10];
        _762.soft_shadow_kernel[11] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[11];
        _762.soft_shadow_kernel[12] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[12];
        _762.soft_shadow_kernel[13] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[13];
        _762.soft_shadow_kernel[14] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[14];
        _762.soft_shadow_kernel[15] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[15];
        _762.soft_shadow_kernel[16] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[16];
        _762.soft_shadow_kernel[17] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[17];
        _762.soft_shadow_kernel[18] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[18];
        _762.soft_shadow_kernel[19] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[19];
        _762.soft_shadow_kernel[20] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[20];
        _762.soft_shadow_kernel[21] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[21];
        _762.soft_shadow_kernel[22] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[22];
        _762.soft_shadow_kernel[23] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[23];
        _762.soft_shadow_kernel[24] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[24];
        _762.soft_shadow_kernel[25] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[25];
        _762.soft_shadow_kernel[26] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[26];
        _762.soft_shadow_kernel[27] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[27];
        _762.soft_shadow_kernel[28] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[28];
        _762.soft_shadow_kernel[29] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[29];
        _762.soft_shadow_kernel[30] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[30];
        _762.soft_shadow_kernel[31] = (*spvDescriptorSet1.scene_data_block).data.soft_shadow_kernel[31];
        _762.shadow_atlas_pixel_size = (*spvDescriptorSet1.scene_data_block).data.shadow_atlas_pixel_size;
        _762.directional_shadow_pixel_size = (*spvDescriptorSet1.scene_data_block).data.directional_shadow_pixel_size;
        _762.radiance_pixel_size = (*spvDescriptorSet1.scene_data_block).data.radiance_pixel_size;
        _762.radiance_border_size = (*spvDescriptorSet1.scene_data_block).data.radiance_border_size;
        _762.reflection_atlas_border_size = (*spvDescriptorSet1.scene_data_block).data.reflection_atlas_border_size;
        _762.directional_light_count = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
        _762.dual_paraboloid_side = (*spvDescriptorSet1.scene_data_block).data.dual_paraboloid_side;
        _762.z_far = (*spvDescriptorSet1.scene_data_block).data.z_far;
        _762.z_near = (*spvDescriptorSet1.scene_data_block).data.z_near;
        _762.roughness_limiter_amount = (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_amount;
        _762.roughness_limiter_limit = (*spvDescriptorSet1.scene_data_block).data.roughness_limiter_limit;
        _762.opaque_prepass_threshold = (*spvDescriptorSet1.scene_data_block).data.opaque_prepass_threshold;
        _762.flags = (*spvDescriptorSet1.scene_data_block).data.flags;
        _762.radiance_inverse_xform = (*spvDescriptorSet1.scene_data_block).data.radiance_inverse_xform;
        _762.ambient_light_color_energy = (*spvDescriptorSet1.scene_data_block).data.ambient_light_color_energy;
        _762.ambient_color_sky_mix = (*spvDescriptorSet1.scene_data_block).data.ambient_color_sky_mix;
        _762.fog_density = (*spvDescriptorSet1.scene_data_block).data.fog_density;
        _762.fog_height = (*spvDescriptorSet1.scene_data_block).data.fog_height;
        _762.fog_height_density = (*spvDescriptorSet1.scene_data_block).data.fog_height_density;
        _762.fog_depth_curve = (*spvDescriptorSet1.scene_data_block).data.fog_depth_curve;
        _762.fog_depth_begin = (*spvDescriptorSet1.scene_data_block).data.fog_depth_begin;
        _762.fog_depth_end = (*spvDescriptorSet1.scene_data_block).data.fog_depth_end;
        _762.fog_sun_scatter = (*spvDescriptorSet1.scene_data_block).data.fog_sun_scatter;
        _762.fog_light_color = float3((*spvDescriptorSet1.scene_data_block).data.fog_light_color);
        _762.fog_aerial_perspective = (*spvDescriptorSet1.scene_data_block).data.fog_aerial_perspective;
        _762.time = (*spvDescriptorSet1.scene_data_block).data.time;
        _762.taa_frame_count = (*spvDescriptorSet1.scene_data_block).data.taa_frame_count;
        _762.taa_jitter = (*spvDescriptorSet1.scene_data_block).data.taa_jitter;
        _762.emissive_exposure_normalization = (*spvDescriptorSet1.scene_data_block).data.emissive_exposure_normalization;
        _762.IBL_exposure_normalization = (*spvDescriptorSet1.scene_data_block).data.IBL_exposure_normalization;
        _762.camera_visible_layers = (*spvDescriptorSet1.scene_data_block).data.camera_visible_layers;
        _762.pass_alpha_multiplier = (*spvDescriptorSet1.scene_data_block).data.pass_alpha_multiplier;
        _762.fog_sky_affect = (*spvDescriptorSet1.scene_data_block).data.fog_sky_affect;
        _762.frame_number = (*spvDescriptorSet1.scene_data_block).data.frame_number;
        _762.fog_height_falloff = (*spvDescriptorSet1.scene_data_block).data.fog_height_falloff;
        _762.fog_height_start = (*spvDescriptorSet1.scene_data_block).data.fog_height_start;
        _762.shadow_texel = (*spvDescriptorSet1.scene_data_block).data.shadow_texel;
        _762.volumetric_fog_inv_length = (*spvDescriptorSet1.scene_data_block).data.volumetric_fog_inv_length;
        _762.volumetric_fog_detail_spread = (*spvDescriptorSet1.scene_data_block).data.volumetric_fog_detail_spread;
        _762.volumetric_fog_sampling = (*spvDescriptorSet1.scene_data_block).data.volumetric_fog_sampling;
        _762.buffer_uv_scale_x = (*spvDescriptorSet1.scene_data_block).data.buffer_uv_scale_x;
        _762.buffer_uv_scale_y = (*spvDescriptorSet1.scene_data_block).data.buffer_uv_scale_y;
        _762.ssao_light_affect = (*spvDescriptorSet1.scene_data_block).data.ssao_light_affect;
        _762.ssao_ao_affect = (*spvDescriptorSet1.scene_data_block).data.ssao_ao_affect;
        _762.dice_spacing_per_metre = (*spvDescriptorSet1.scene_data_block).data.dice_spacing_per_metre;
        _762.dice_spacing = (*spvDescriptorSet1.scene_data_block).data.dice_spacing;
        _762.dice_fade_scale = (*spvDescriptorSet1.scene_data_block).data.dice_fade_scale;
        _762.dice_fade_bias = (*spvDescriptorSet1.scene_data_block).data.dice_fade_bias;
        _762.dice_pixel_per_metre = (*spvDescriptorSet1.scene_data_block).data.dice_pixel_per_metre;
        _762.dice_pixel = (*spvDescriptorSet1.scene_data_block).data.dice_pixel;
        _762.dice_off_view_scale = (*spvDescriptorSet1.scene_data_block).data.dice_off_view_scale;
        _762.thin_caster_push = (*spvDescriptorSet1.scene_data_block).data.thin_caster_push;
        _762.dice_view_sides = (*spvDescriptorSet1.scene_data_block).data.dice_view_sides;
        SceneData param_1 = _762;
        fragment_shader(param_1, global_shadow_texel, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), in.instance_index_interp, fs_frag_coord, in.vertex_interp, (*spvDescriptorSet1.instances), in.uv_interp, (*spvDescriptorSet1.implementation_data_block), (*spvDescriptorSet1.scene_data_block), spvDescriptorSet3.m_texture_albedo, spvDescriptorSet1.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_texture_metallic, spvDescriptorSet3.m_texture_roughness);
    }
    if (peel_dropped)
    {
        discard_fragment();
    }
}

