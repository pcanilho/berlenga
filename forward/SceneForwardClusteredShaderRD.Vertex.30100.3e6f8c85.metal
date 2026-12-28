#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wincompatible-pointer-types-discards-qualifiers"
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

template<typename T>
[[clang::optnone]] T spvFMul(T l, T r)
{
    return fma(l, r, T(0));
}

template<typename T, int Cols, int Rows>
[[clang::optnone]] vec<T, Cols> spvFMulVectorMatrix(vec<T, Rows> v, matrix<T, Cols, Rows> m)
{
    vec<T, Cols> res = vec<T, Cols>(0);
    for (uint i = Rows; i > 0; --i)
    {
        vec<T, Cols> tmp(0);
        for (uint j = 0; j < Cols; ++j)
        {
            tmp[j] = m[j][i - 1];
        }
        res = fma(tmp, vec<T, Cols>(v[i - 1]), res);
    }
    return res;
}

template<typename T, int Cols, int Rows>
[[clang::optnone]] vec<T, Rows> spvFMulMatrixVector(matrix<T, Cols, Rows> m, vec<T, Cols> v)
{
    vec<T, Rows> res = vec<T, Rows>(0);
    for (uint i = Cols; i > 0; --i)
    {
        res = fma(m[i - 1], vec<T, Rows>(v[i - 1]), res);
    }
    return res;
}

template<typename T, int LCols, int LRows, int RCols, int RRows>
[[clang::optnone]] matrix<T, RCols, LRows> spvFMulMatrixMatrix(matrix<T, LCols, LRows> l, matrix<T, RCols, RRows> r)
{
    matrix<T, RCols, LRows> res;
    for (uint i = 0; i < RCols; i++)
    {
        vec<T, RCols> tmp(0);
        for (uint j = 0; j < LCols; j++)
        {
            tmp = fma(vec<T, RCols>(r[i][j]), l[j], tmp);
        }
        res[i] = tmp;
    }
    return res;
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

struct AssemblyParts
{
    float4 data[1];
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

struct Transforms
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

struct ShadowViews
{
    uint4 records;
    float4 rect[128];
    float4 origin[128];
    SceneData_1 data[1];
};

struct ShadowRecordList
{
    uint data[1];
};

struct CullLists
{
    uint data[1];
};

struct SceneDataBlock
{
    SceneData_1 data;
    SceneData_1 prev_data;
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

struct GlobalShaderUniformData
{
    float4 data[1];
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
    constant uint* spvBufferSizeConstants [[id(0)]];
    // Overlapping binding: constant SceneDataBlock* scene_data_block [[id(0)]];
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
    const device CullLists* __restrict cull_lists [[id(64)]];
    const device PageFeedbackBuffer* __restrict page_feedback_buffer [[id(65)]];
    const device ShadowRecordList* __restrict shadow_record_list [[id(66)]];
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

struct main0_out
{
    float3 vertex_interp [[user(locn0)]];
    float2 uv_interp [[user(locn3)]];
    uint instance_index_interp [[user(locn10)]];
    uint shadow_view_interp [[user(locn13)]];
    float4 gl_Position [[position, invariant]];
    float gl_ClipDistance [[clip_distance]] [4];
    float gl_ClipDistance_0 [[user(clip0)]];
    float gl_ClipDistance_1 [[user(clip1)]];
    float gl_ClipDistance_2 [[user(clip2)]];
    float gl_ClipDistance_3 [[user(clip3)]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float2 uv_attrib [[attribute(4)]];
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
bool sc_multimesh()
{
    return ((sc_packed_1() >> uint(0)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
void _unpack_vertex_attributes(thread const float4& p_vertex_in, thread const float3& p_compressed_aabb_position, thread const float3& p_compressed_aabb_size, thread float3& r_vertex)
{
    r_vertex = (p_vertex_in.xyz * p_compressed_aabb_size) + p_compressed_aabb_position;
}

static inline __attribute__((always_inline))
bool sc_multimesh_format_2d()
{
    return ((sc_packed_1() >> uint(1)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_color()
{
    return ((sc_packed_1() >> uint(2)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_custom_data()
{
    return ((sc_packed_1() >> uint(3)) & 1u) != 0u;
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
float4x4 assembly_part_rows(constant DrawCall& draw_call, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device AssemblyParts& __restrict assembly_parts)
{
    if ((draw_call.assembly & 16777215u) == 0u)
    {
        return float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    uint o = vertex_assembly_part * ((draw_call.assembly >> 24u) & 7u);
    float4 k = float4(float3(vertex_assembly_scale), 1.0);
    return float4x4(float4(assembly_parts.data[o + 0u] * k), float4(assembly_parts.data[o + 1u] * k), float4(assembly_parts.data[o + 2u] * k), float4(0.0, 0.0, 0.0, 1.0));
}

static inline __attribute__((always_inline))
void vertex_shader(thread const float3& vertex_input, thread const uint& instance_index, thread const uint& multimesh_offset, thread const SceneData& scene_data, thread const float3x4& in_model_matrix, thread const float4& screen_pos, thread float& global_shadow_texel, constant DrawCall& draw_call, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device AssemblyParts& __restrict assembly_parts, const device InstanceDataBuffer& __restrict instances, thread int& vertex_instance_index, const device Transforms& __restrict transforms, thread float2& uv_interp, thread float2& uv_attrib, thread float3& global_previous_vertex, constant MaterialUniforms& material, thread float3& vertex_interp, thread float4& gl_Position, thread float (&gl_ClipDistance)[4])
{
    bool _212 = sc_multimesh();
    bool _227;
    if (_212)
    {
        _227 = as_type<uint>(((device float*)&instances.data[instance_index].compressed_aabb_position_pad)[3u]) != 0u;
    }
    else
    {
        _227 = _212;
    }
    float _229;
    if (_227)
    {
        _229 = scene_data.shadow_texel;
    }
    else
    {
        _229 = 0.0;
    }
    global_shadow_texel = _229;
    float4 instance_custom = float4(0.0);
    float4x4 inv_view_matrix = transpose(float4x4(float4(scene_data.inv_view_matrix[0]), float4(scene_data.inv_view_matrix[1]), float4(scene_data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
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
        assembly_custom = instance_custom;
        if ((draw_call.assembly & 16777215u) != 0u)
        {
            assembly_matrix = model_matrix * transpose(matrix);
            float4x4 part_rows = assembly_part_rows(draw_call, vertex_assembly_part, vertex_assembly_scale, assembly_parts);
            assembly_part_matrix = transpose(part_rows);
            matrix = part_rows * matrix;
            uint o = (vertex_assembly_part * ((draw_call.assembly >> 24u) & 7u)) + 3u;
            if ((draw_call.assembly & 134217728u) != 0u)
            {
                o++;
            }
            float4 _475;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _475 = assembly_parts.data[o];
            }
            else
            {
                _475 = float4(0.0);
            }
            instance_custom = _475;
        }
        else
        {
            if ((draw_call.assembly & 536870912u) != 0u)
            {
                assembly_part_matrix = transpose(matrix);
                assembly_custom = float4(0.0);
            }
            else
            {
                assembly_matrix = model_matrix * transpose(matrix);
            }
        }
        matrix = transpose(matrix);
        read_model_matrix = model_matrix * matrix;
        model_matrix = read_model_matrix;
        model_normal_matrix = model_normal_matrix * float3x3(matrix[0].xyz, matrix[1].xyz, matrix[2].xyz);
    }
    float3 vertex0 = vertex_input;
    uv_interp = uv_attrib;
    float4 uv_scale = instances.data[instance_index].uv_scale;
    if (any(uv_scale != float4(0.0)))
    {
        uv_interp = (uv_interp - float2(0.5)) * uv_scale.xy;
    }
    float4x4 projection_matrix = scene_data.projection_matrix;
    float4x4 inv_projection_matrix = scene_data.inv_projection_matrix;
    float3 eye_offset = float3(0.0);
    float roughness_highp = 1.0;
    float4x4 read_view_matrix = transpose(float4x4(float4(scene_data.view_matrix[0]), float4(scene_data.view_matrix[1]), float4(scene_data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 modelview = read_view_matrix * model_matrix;
    float3x3 modelview_normal = float3x3(read_view_matrix[0].xyz, read_view_matrix[1].xyz, read_view_matrix[2].xyz) * model_normal_matrix;
    float2 read_viewport_size = scene_data.viewport_size * float2(scene_data.buffer_uv_scale_x, scene_data.buffer_uv_scale_y);
    global_previous_vertex = vertex0;
    uv_interp = (uv_interp * material.m_uv1_scale.xy) + material.m_uv1_offset.xy;
    float roughness = roughness_highp;
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    vertex_interp = vertex0;
    float4 _646 = float4(vertex_interp, 1.0);
    float4 _647 = spvFMulMatrixVector(projection_matrix, _646);
    gl_Position = _647;
    if ((scene_data.flags & 64u) != 0u)
    {
        if (gl_Position.z >= 0.99989998340606689453125)
        {
            gl_Position.z = 0.99989998340606689453125;
        }
    }
}

static inline __attribute__((always_inline))
void vertex_stage_main(thread bool& global_previous_frame, thread float& global_shadow_texel, constant DrawCall& draw_call, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device AssemblyParts& __restrict assembly_parts, const device InstanceDataBuffer& __restrict instances, thread int& vertex_instance_index, const device Transforms& __restrict transforms, thread float2& uv_interp, thread float2& uv_attrib, thread float3& global_previous_vertex, constant MaterialUniforms& material, thread float3& vertex_interp, thread float4& gl_Position, thread float (&gl_ClipDistance)[4], const device ShadowViews& __restrict shadow_views, constant uint& shadow_viewsBufferSize, thread uint& gl_InstanceIndex, const device ShadowRecordList& __restrict shadow_record_list, constant uint& shadow_record_listBufferSize, const device CullLists& __restrict cull_lists, constant uint& cull_listsBufferSize, thread uint& vertex_record_fade, thread uint& instance_index_interp, thread float4& vertex_angle_attrib, thread float& global_time, constant SceneDataBlock& scene_data_block, thread float& global_prev_time, thread uint& shadow_view_interp)
{
    uint draw_instance = draw_call.instance_index;
    uint listed_record = 0u;
    bool _678 = sc_shadow_views();
    bool _700;
    if (_678)
    {
        _700 = ((device uint*)&shadow_views.records)[0u] != 0u;
    }
    else
    {
        _700 = _678;
    }
    bool shadow_records = _700;
    if (sc_shadow_views())
    {
        uint _711;
        if (sc_multimesh())
        {
            _711 = 0u;
        }
        else
        {
            _711 = uint(int(gl_InstanceIndex));
        }
        uint record_at = (draw_call.instance_index - ((device uint*)&shadow_views.records)[1u]) + _711;
        listed_record = shadow_record_list.data[min((shadow_records ? record_at : 0u), (uint(int((shadow_record_listBufferSize - 0) / 4)) - 1u))];
        uint _736;
        if (shadow_records)
        {
            _736 = listed_record & 16777215u;
        }
        else
        {
            _736 = draw_instance;
        }
        draw_instance = _736;
    }
    uint cull_list = as_type<uint>(((device float*)&instances.data[draw_instance].compressed_aabb_position_pad)[3u]);
    uint raw_instance = uint(int(gl_InstanceIndex));
    uint parts = draw_call.assembly & 16777215u;
    bool _757 = parts != 0u;
    bool _761;
    if (_757)
    {
        _761 = sc_multimesh();
    }
    else
    {
        _761 = _757;
    }
    bool _764 = _761 && (cull_list != 0u);
    bool _771;
    if (_764)
    {
        _771 = (raw_instance & 2147483648u) != 0u;
    }
    else
    {
        _771 = _764;
    }
    if (_771)
    {
        raw_instance = cull_lists.data[raw_instance & 2147483647u];
    }
    uint kept = max(draw_call.assembly_band_parts, 1u);
    uint _791;
    if (parts != 0u)
    {
        _791 = raw_instance - (draw_call.assembly_band_base * parts);
    }
    else
    {
        _791 = raw_instance;
    }
    uint rel = _791;
    uint _806;
    if (parts != 0u)
    {
        _806 = draw_call.assembly_band_base + (rel / kept);
    }
    else
    {
        _806 = raw_instance;
    }
    uint record_slot = _806;
    uint _820;
    if (parts != 0u)
    {
        _820 = rel % kept;
    }
    else
    {
        _820 = 0u;
    }
    vertex_assembly_part = _820;
    float _830;
    if (parts != 0u)
    {
        _830 = sqrt(float(parts) / float(kept));
    }
    else
    {
        _830 = 1.0;
    }
    vertex_assembly_scale = _830;
    uint _846;
    if (sc_multimesh() && (cull_list != 0u))
    {
        _846 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _846 = 0u;
    }
    uint cull_entry = _846;
    uint entry_record = cull_entry & 16777215u;
    bool _860 = sc_shadow_views();
    bool _869;
    if (_860)
    {
        _869 = (instances.data[draw_instance].flags & 65536u) != 0u;
    }
    else
    {
        _869 = _860;
    }
    if (_869)
    {
        entry_record = cull_entry & 4194303u;
    }
    int _880;
    if (sc_multimesh() && (cull_list != 0u))
    {
        _880 = int(entry_record);
    }
    else
    {
        _880 = int(record_slot);
    }
    vertex_instance_index = _880;
    vertex_record_fade = cull_entry >> 24u;
    bool _893 = !sc_multimesh();
    bool _902;
    if (_893)
    {
        _902 = (instances.data[draw_instance].flags & 131072u) != 0u;
    }
    else
    {
        _902 = _893;
    }
    if (_902)
    {
        vertex_instance_index = 0;
    }
    uint instance_index = draw_instance;
    if ((!sc_multimesh()) && (!shadow_records))
    {
        instance_index += uint(vertex_instance_index);
    }
    instance_index_interp = instance_index | (vertex_record_fade << 24u);
    float4 param = vertex_angle_attrib;
    float3 param_1 = instances.data[instance_index].compressed_aabb_position_pad.xyz;
    float3 param_2 = float3(instances.data[instance_index].compressed_aabb_size_pad);
    float3 param_3;
    _unpack_vertex_attributes(param, param_1, param_2, param_3);
    float3 vertex0 = param_3;
    global_time = scene_data_block.data.time;
    global_prev_time = scene_data_block.prev_data.time;
    global_previous_frame = false;
    float4 screen_position;
    if (sc_shadow_views())
    {
        uint view_flags = instances.data[instance_index].flags;
        uint cull_list_1 = as_type<uint>(((device float*)&instances.data[draw_instance].compressed_aabb_position_pad)[3u]);
        bool _966 = sc_multimesh();
        bool _972;
        if (_966)
        {
            _972 = (view_flags & 65536u) != 0u;
        }
        else
        {
            _972 = _966;
        }
        bool view_from_cull = _972 && (cull_list_1 != 0u);
        uint _978;
        if (view_from_cull)
        {
            _978 = (cull_list_1 - 1u) + uint(int(gl_InstanceIndex));
        }
        else
        {
            _978 = 0u;
        }
        uint view_at = min(_978, (uint(int((cull_listsBufferSize - 0) / 4)) - 1u));
        uint view_listed = (cull_lists.data[view_at] >> 22u) & 3u;
        uint _1002;
        if (shadow_records)
        {
            _1002 = listed_record >> 24u;
        }
        else
        {
            uint _1009;
            if (view_from_cull)
            {
                _1009 = view_listed;
            }
            else
            {
                _1009 = (view_flags >> uint(0)) & 3u;
            }
            _1002 = _1009;
        }
        uint view = _1002;
        view = min(view, (uint(int((shadow_viewsBufferSize - 4112) / 2944)) - 1u));
        shadow_view_interp = view;
        float3 param_4 = vertex0;
        uint param_5 = instance_index;
        uint param_6 = draw_call.multimesh_motion_vectors_current_offset;
        SceneData _1041;
        _1041.projection_matrix = shadow_views.data[view].projection_matrix;
        _1041.inv_projection_matrix = shadow_views.data[view].inv_projection_matrix;
        _1041.inv_view_matrix = shadow_views.data[view].inv_view_matrix;
        _1041.view_matrix = shadow_views.data[view].view_matrix;
        _1041.projection_matrix_view[0] = shadow_views.data[view].projection_matrix_view[0];
        _1041.projection_matrix_view[1] = shadow_views.data[view].projection_matrix_view[1];
        _1041.inv_projection_matrix_view[0] = shadow_views.data[view].inv_projection_matrix_view[0];
        _1041.inv_projection_matrix_view[1] = shadow_views.data[view].inv_projection_matrix_view[1];
        _1041.eye_offset[0] = shadow_views.data[view].eye_offset[0];
        _1041.eye_offset[1] = shadow_views.data[view].eye_offset[1];
        _1041.main_cam_inv_view_matrix = shadow_views.data[view].main_cam_inv_view_matrix;
        _1041.viewport_size = shadow_views.data[view].viewport_size;
        _1041.screen_pixel_size = shadow_views.data[view].screen_pixel_size;
        _1041.directional_penumbra_shadow_kernel[0] = shadow_views.data[view].directional_penumbra_shadow_kernel[0];
        _1041.directional_penumbra_shadow_kernel[1] = shadow_views.data[view].directional_penumbra_shadow_kernel[1];
        _1041.directional_penumbra_shadow_kernel[2] = shadow_views.data[view].directional_penumbra_shadow_kernel[2];
        _1041.directional_penumbra_shadow_kernel[3] = shadow_views.data[view].directional_penumbra_shadow_kernel[3];
        _1041.directional_penumbra_shadow_kernel[4] = shadow_views.data[view].directional_penumbra_shadow_kernel[4];
        _1041.directional_penumbra_shadow_kernel[5] = shadow_views.data[view].directional_penumbra_shadow_kernel[5];
        _1041.directional_penumbra_shadow_kernel[6] = shadow_views.data[view].directional_penumbra_shadow_kernel[6];
        _1041.directional_penumbra_shadow_kernel[7] = shadow_views.data[view].directional_penumbra_shadow_kernel[7];
        _1041.directional_penumbra_shadow_kernel[8] = shadow_views.data[view].directional_penumbra_shadow_kernel[8];
        _1041.directional_penumbra_shadow_kernel[9] = shadow_views.data[view].directional_penumbra_shadow_kernel[9];
        _1041.directional_penumbra_shadow_kernel[10] = shadow_views.data[view].directional_penumbra_shadow_kernel[10];
        _1041.directional_penumbra_shadow_kernel[11] = shadow_views.data[view].directional_penumbra_shadow_kernel[11];
        _1041.directional_penumbra_shadow_kernel[12] = shadow_views.data[view].directional_penumbra_shadow_kernel[12];
        _1041.directional_penumbra_shadow_kernel[13] = shadow_views.data[view].directional_penumbra_shadow_kernel[13];
        _1041.directional_penumbra_shadow_kernel[14] = shadow_views.data[view].directional_penumbra_shadow_kernel[14];
        _1041.directional_penumbra_shadow_kernel[15] = shadow_views.data[view].directional_penumbra_shadow_kernel[15];
        _1041.directional_penumbra_shadow_kernel[16] = shadow_views.data[view].directional_penumbra_shadow_kernel[16];
        _1041.directional_penumbra_shadow_kernel[17] = shadow_views.data[view].directional_penumbra_shadow_kernel[17];
        _1041.directional_penumbra_shadow_kernel[18] = shadow_views.data[view].directional_penumbra_shadow_kernel[18];
        _1041.directional_penumbra_shadow_kernel[19] = shadow_views.data[view].directional_penumbra_shadow_kernel[19];
        _1041.directional_penumbra_shadow_kernel[20] = shadow_views.data[view].directional_penumbra_shadow_kernel[20];
        _1041.directional_penumbra_shadow_kernel[21] = shadow_views.data[view].directional_penumbra_shadow_kernel[21];
        _1041.directional_penumbra_shadow_kernel[22] = shadow_views.data[view].directional_penumbra_shadow_kernel[22];
        _1041.directional_penumbra_shadow_kernel[23] = shadow_views.data[view].directional_penumbra_shadow_kernel[23];
        _1041.directional_penumbra_shadow_kernel[24] = shadow_views.data[view].directional_penumbra_shadow_kernel[24];
        _1041.directional_penumbra_shadow_kernel[25] = shadow_views.data[view].directional_penumbra_shadow_kernel[25];
        _1041.directional_penumbra_shadow_kernel[26] = shadow_views.data[view].directional_penumbra_shadow_kernel[26];
        _1041.directional_penumbra_shadow_kernel[27] = shadow_views.data[view].directional_penumbra_shadow_kernel[27];
        _1041.directional_penumbra_shadow_kernel[28] = shadow_views.data[view].directional_penumbra_shadow_kernel[28];
        _1041.directional_penumbra_shadow_kernel[29] = shadow_views.data[view].directional_penumbra_shadow_kernel[29];
        _1041.directional_penumbra_shadow_kernel[30] = shadow_views.data[view].directional_penumbra_shadow_kernel[30];
        _1041.directional_penumbra_shadow_kernel[31] = shadow_views.data[view].directional_penumbra_shadow_kernel[31];
        _1041.directional_soft_shadow_kernel[0] = shadow_views.data[view].directional_soft_shadow_kernel[0];
        _1041.directional_soft_shadow_kernel[1] = shadow_views.data[view].directional_soft_shadow_kernel[1];
        _1041.directional_soft_shadow_kernel[2] = shadow_views.data[view].directional_soft_shadow_kernel[2];
        _1041.directional_soft_shadow_kernel[3] = shadow_views.data[view].directional_soft_shadow_kernel[3];
        _1041.directional_soft_shadow_kernel[4] = shadow_views.data[view].directional_soft_shadow_kernel[4];
        _1041.directional_soft_shadow_kernel[5] = shadow_views.data[view].directional_soft_shadow_kernel[5];
        _1041.directional_soft_shadow_kernel[6] = shadow_views.data[view].directional_soft_shadow_kernel[6];
        _1041.directional_soft_shadow_kernel[7] = shadow_views.data[view].directional_soft_shadow_kernel[7];
        _1041.directional_soft_shadow_kernel[8] = shadow_views.data[view].directional_soft_shadow_kernel[8];
        _1041.directional_soft_shadow_kernel[9] = shadow_views.data[view].directional_soft_shadow_kernel[9];
        _1041.directional_soft_shadow_kernel[10] = shadow_views.data[view].directional_soft_shadow_kernel[10];
        _1041.directional_soft_shadow_kernel[11] = shadow_views.data[view].directional_soft_shadow_kernel[11];
        _1041.directional_soft_shadow_kernel[12] = shadow_views.data[view].directional_soft_shadow_kernel[12];
        _1041.directional_soft_shadow_kernel[13] = shadow_views.data[view].directional_soft_shadow_kernel[13];
        _1041.directional_soft_shadow_kernel[14] = shadow_views.data[view].directional_soft_shadow_kernel[14];
        _1041.directional_soft_shadow_kernel[15] = shadow_views.data[view].directional_soft_shadow_kernel[15];
        _1041.directional_soft_shadow_kernel[16] = shadow_views.data[view].directional_soft_shadow_kernel[16];
        _1041.directional_soft_shadow_kernel[17] = shadow_views.data[view].directional_soft_shadow_kernel[17];
        _1041.directional_soft_shadow_kernel[18] = shadow_views.data[view].directional_soft_shadow_kernel[18];
        _1041.directional_soft_shadow_kernel[19] = shadow_views.data[view].directional_soft_shadow_kernel[19];
        _1041.directional_soft_shadow_kernel[20] = shadow_views.data[view].directional_soft_shadow_kernel[20];
        _1041.directional_soft_shadow_kernel[21] = shadow_views.data[view].directional_soft_shadow_kernel[21];
        _1041.directional_soft_shadow_kernel[22] = shadow_views.data[view].directional_soft_shadow_kernel[22];
        _1041.directional_soft_shadow_kernel[23] = shadow_views.data[view].directional_soft_shadow_kernel[23];
        _1041.directional_soft_shadow_kernel[24] = shadow_views.data[view].directional_soft_shadow_kernel[24];
        _1041.directional_soft_shadow_kernel[25] = shadow_views.data[view].directional_soft_shadow_kernel[25];
        _1041.directional_soft_shadow_kernel[26] = shadow_views.data[view].directional_soft_shadow_kernel[26];
        _1041.directional_soft_shadow_kernel[27] = shadow_views.data[view].directional_soft_shadow_kernel[27];
        _1041.directional_soft_shadow_kernel[28] = shadow_views.data[view].directional_soft_shadow_kernel[28];
        _1041.directional_soft_shadow_kernel[29] = shadow_views.data[view].directional_soft_shadow_kernel[29];
        _1041.directional_soft_shadow_kernel[30] = shadow_views.data[view].directional_soft_shadow_kernel[30];
        _1041.directional_soft_shadow_kernel[31] = shadow_views.data[view].directional_soft_shadow_kernel[31];
        _1041.penumbra_shadow_kernel[0] = shadow_views.data[view].penumbra_shadow_kernel[0];
        _1041.penumbra_shadow_kernel[1] = shadow_views.data[view].penumbra_shadow_kernel[1];
        _1041.penumbra_shadow_kernel[2] = shadow_views.data[view].penumbra_shadow_kernel[2];
        _1041.penumbra_shadow_kernel[3] = shadow_views.data[view].penumbra_shadow_kernel[3];
        _1041.penumbra_shadow_kernel[4] = shadow_views.data[view].penumbra_shadow_kernel[4];
        _1041.penumbra_shadow_kernel[5] = shadow_views.data[view].penumbra_shadow_kernel[5];
        _1041.penumbra_shadow_kernel[6] = shadow_views.data[view].penumbra_shadow_kernel[6];
        _1041.penumbra_shadow_kernel[7] = shadow_views.data[view].penumbra_shadow_kernel[7];
        _1041.penumbra_shadow_kernel[8] = shadow_views.data[view].penumbra_shadow_kernel[8];
        _1041.penumbra_shadow_kernel[9] = shadow_views.data[view].penumbra_shadow_kernel[9];
        _1041.penumbra_shadow_kernel[10] = shadow_views.data[view].penumbra_shadow_kernel[10];
        _1041.penumbra_shadow_kernel[11] = shadow_views.data[view].penumbra_shadow_kernel[11];
        _1041.penumbra_shadow_kernel[12] = shadow_views.data[view].penumbra_shadow_kernel[12];
        _1041.penumbra_shadow_kernel[13] = shadow_views.data[view].penumbra_shadow_kernel[13];
        _1041.penumbra_shadow_kernel[14] = shadow_views.data[view].penumbra_shadow_kernel[14];
        _1041.penumbra_shadow_kernel[15] = shadow_views.data[view].penumbra_shadow_kernel[15];
        _1041.penumbra_shadow_kernel[16] = shadow_views.data[view].penumbra_shadow_kernel[16];
        _1041.penumbra_shadow_kernel[17] = shadow_views.data[view].penumbra_shadow_kernel[17];
        _1041.penumbra_shadow_kernel[18] = shadow_views.data[view].penumbra_shadow_kernel[18];
        _1041.penumbra_shadow_kernel[19] = shadow_views.data[view].penumbra_shadow_kernel[19];
        _1041.penumbra_shadow_kernel[20] = shadow_views.data[view].penumbra_shadow_kernel[20];
        _1041.penumbra_shadow_kernel[21] = shadow_views.data[view].penumbra_shadow_kernel[21];
        _1041.penumbra_shadow_kernel[22] = shadow_views.data[view].penumbra_shadow_kernel[22];
        _1041.penumbra_shadow_kernel[23] = shadow_views.data[view].penumbra_shadow_kernel[23];
        _1041.penumbra_shadow_kernel[24] = shadow_views.data[view].penumbra_shadow_kernel[24];
        _1041.penumbra_shadow_kernel[25] = shadow_views.data[view].penumbra_shadow_kernel[25];
        _1041.penumbra_shadow_kernel[26] = shadow_views.data[view].penumbra_shadow_kernel[26];
        _1041.penumbra_shadow_kernel[27] = shadow_views.data[view].penumbra_shadow_kernel[27];
        _1041.penumbra_shadow_kernel[28] = shadow_views.data[view].penumbra_shadow_kernel[28];
        _1041.penumbra_shadow_kernel[29] = shadow_views.data[view].penumbra_shadow_kernel[29];
        _1041.penumbra_shadow_kernel[30] = shadow_views.data[view].penumbra_shadow_kernel[30];
        _1041.penumbra_shadow_kernel[31] = shadow_views.data[view].penumbra_shadow_kernel[31];
        _1041.soft_shadow_kernel[0] = shadow_views.data[view].soft_shadow_kernel[0];
        _1041.soft_shadow_kernel[1] = shadow_views.data[view].soft_shadow_kernel[1];
        _1041.soft_shadow_kernel[2] = shadow_views.data[view].soft_shadow_kernel[2];
        _1041.soft_shadow_kernel[3] = shadow_views.data[view].soft_shadow_kernel[3];
        _1041.soft_shadow_kernel[4] = shadow_views.data[view].soft_shadow_kernel[4];
        _1041.soft_shadow_kernel[5] = shadow_views.data[view].soft_shadow_kernel[5];
        _1041.soft_shadow_kernel[6] = shadow_views.data[view].soft_shadow_kernel[6];
        _1041.soft_shadow_kernel[7] = shadow_views.data[view].soft_shadow_kernel[7];
        _1041.soft_shadow_kernel[8] = shadow_views.data[view].soft_shadow_kernel[8];
        _1041.soft_shadow_kernel[9] = shadow_views.data[view].soft_shadow_kernel[9];
        _1041.soft_shadow_kernel[10] = shadow_views.data[view].soft_shadow_kernel[10];
        _1041.soft_shadow_kernel[11] = shadow_views.data[view].soft_shadow_kernel[11];
        _1041.soft_shadow_kernel[12] = shadow_views.data[view].soft_shadow_kernel[12];
        _1041.soft_shadow_kernel[13] = shadow_views.data[view].soft_shadow_kernel[13];
        _1041.soft_shadow_kernel[14] = shadow_views.data[view].soft_shadow_kernel[14];
        _1041.soft_shadow_kernel[15] = shadow_views.data[view].soft_shadow_kernel[15];
        _1041.soft_shadow_kernel[16] = shadow_views.data[view].soft_shadow_kernel[16];
        _1041.soft_shadow_kernel[17] = shadow_views.data[view].soft_shadow_kernel[17];
        _1041.soft_shadow_kernel[18] = shadow_views.data[view].soft_shadow_kernel[18];
        _1041.soft_shadow_kernel[19] = shadow_views.data[view].soft_shadow_kernel[19];
        _1041.soft_shadow_kernel[20] = shadow_views.data[view].soft_shadow_kernel[20];
        _1041.soft_shadow_kernel[21] = shadow_views.data[view].soft_shadow_kernel[21];
        _1041.soft_shadow_kernel[22] = shadow_views.data[view].soft_shadow_kernel[22];
        _1041.soft_shadow_kernel[23] = shadow_views.data[view].soft_shadow_kernel[23];
        _1041.soft_shadow_kernel[24] = shadow_views.data[view].soft_shadow_kernel[24];
        _1041.soft_shadow_kernel[25] = shadow_views.data[view].soft_shadow_kernel[25];
        _1041.soft_shadow_kernel[26] = shadow_views.data[view].soft_shadow_kernel[26];
        _1041.soft_shadow_kernel[27] = shadow_views.data[view].soft_shadow_kernel[27];
        _1041.soft_shadow_kernel[28] = shadow_views.data[view].soft_shadow_kernel[28];
        _1041.soft_shadow_kernel[29] = shadow_views.data[view].soft_shadow_kernel[29];
        _1041.soft_shadow_kernel[30] = shadow_views.data[view].soft_shadow_kernel[30];
        _1041.soft_shadow_kernel[31] = shadow_views.data[view].soft_shadow_kernel[31];
        _1041.shadow_atlas_pixel_size = shadow_views.data[view].shadow_atlas_pixel_size;
        _1041.directional_shadow_pixel_size = shadow_views.data[view].directional_shadow_pixel_size;
        _1041.radiance_pixel_size = shadow_views.data[view].radiance_pixel_size;
        _1041.radiance_border_size = shadow_views.data[view].radiance_border_size;
        _1041.reflection_atlas_border_size = shadow_views.data[view].reflection_atlas_border_size;
        _1041.directional_light_count = shadow_views.data[view].directional_light_count;
        _1041.dual_paraboloid_side = shadow_views.data[view].dual_paraboloid_side;
        _1041.z_far = shadow_views.data[view].z_far;
        _1041.z_near = shadow_views.data[view].z_near;
        _1041.roughness_limiter_amount = shadow_views.data[view].roughness_limiter_amount;
        _1041.roughness_limiter_limit = shadow_views.data[view].roughness_limiter_limit;
        _1041.opaque_prepass_threshold = shadow_views.data[view].opaque_prepass_threshold;
        _1041.flags = shadow_views.data[view].flags;
        _1041.radiance_inverse_xform = shadow_views.data[view].radiance_inverse_xform;
        _1041.ambient_light_color_energy = shadow_views.data[view].ambient_light_color_energy;
        _1041.ambient_color_sky_mix = shadow_views.data[view].ambient_color_sky_mix;
        _1041.fog_density = shadow_views.data[view].fog_density;
        _1041.fog_height = shadow_views.data[view].fog_height;
        _1041.fog_height_density = shadow_views.data[view].fog_height_density;
        _1041.fog_depth_curve = shadow_views.data[view].fog_depth_curve;
        _1041.fog_depth_begin = shadow_views.data[view].fog_depth_begin;
        _1041.fog_depth_end = shadow_views.data[view].fog_depth_end;
        _1041.fog_sun_scatter = shadow_views.data[view].fog_sun_scatter;
        _1041.fog_light_color = float3(shadow_views.data[view].fog_light_color);
        _1041.fog_aerial_perspective = shadow_views.data[view].fog_aerial_perspective;
        _1041.time = shadow_views.data[view].time;
        _1041.taa_frame_count = shadow_views.data[view].taa_frame_count;
        _1041.taa_jitter = shadow_views.data[view].taa_jitter;
        _1041.emissive_exposure_normalization = shadow_views.data[view].emissive_exposure_normalization;
        _1041.IBL_exposure_normalization = shadow_views.data[view].IBL_exposure_normalization;
        _1041.camera_visible_layers = shadow_views.data[view].camera_visible_layers;
        _1041.pass_alpha_multiplier = shadow_views.data[view].pass_alpha_multiplier;
        _1041.fog_sky_affect = shadow_views.data[view].fog_sky_affect;
        _1041.frame_number = shadow_views.data[view].frame_number;
        _1041.fog_height_falloff = shadow_views.data[view].fog_height_falloff;
        _1041.fog_height_start = shadow_views.data[view].fog_height_start;
        _1041.shadow_texel = shadow_views.data[view].shadow_texel;
        _1041.volumetric_fog_inv_length = shadow_views.data[view].volumetric_fog_inv_length;
        _1041.volumetric_fog_detail_spread = shadow_views.data[view].volumetric_fog_detail_spread;
        _1041.volumetric_fog_sampling = shadow_views.data[view].volumetric_fog_sampling;
        _1041.buffer_uv_scale_x = shadow_views.data[view].buffer_uv_scale_x;
        _1041.buffer_uv_scale_y = shadow_views.data[view].buffer_uv_scale_y;
        _1041.ssao_light_affect = shadow_views.data[view].ssao_light_affect;
        _1041.ssao_ao_affect = shadow_views.data[view].ssao_ao_affect;
        _1041.dice_spacing_per_metre = shadow_views.data[view].dice_spacing_per_metre;
        _1041.dice_spacing = shadow_views.data[view].dice_spacing;
        _1041.dice_fade_scale = shadow_views.data[view].dice_fade_scale;
        _1041.dice_fade_bias = shadow_views.data[view].dice_fade_bias;
        _1041.dice_pixel_per_metre = shadow_views.data[view].dice_pixel_per_metre;
        _1041.dice_pixel = shadow_views.data[view].dice_pixel;
        _1041.dice_off_view_scale = shadow_views.data[view].dice_off_view_scale;
        _1041.thin_caster_push = shadow_views.data[view].thin_caster_push;
        _1041.dice_view_sides = shadow_views.data[view].dice_view_sides;
        SceneData param_7 = _1041;
        float3x4 param_8 = instances.data[instance_index].transform;
        float4 param_9;
        vertex_shader(param_4, param_5, param_6, param_7, param_8, param_9, global_shadow_texel, draw_call, vertex_assembly_part, vertex_assembly_scale, assembly_parts, instances, vertex_instance_index, transforms, uv_interp, uv_attrib, global_previous_vertex, material, vertex_interp, gl_Position, gl_ClipDistance);
        screen_position = param_9;
        float4 r = shadow_views.rect[view];
        gl_ClipDistance[0] = gl_Position.x - (r.x * gl_Position.w);
        gl_ClipDistance[1] = (r.y * gl_Position.w) - gl_Position.x;
        gl_ClipDistance[2] = gl_Position.y - (r.z * gl_Position.w);
        gl_ClipDistance[3] = (r.w * gl_Position.w) - gl_Position.y;
        return;
    }
    shadow_view_interp = 0u;
    gl_ClipDistance[0] = 1.0;
    gl_ClipDistance[1] = 1.0;
    gl_ClipDistance[2] = 1.0;
    gl_ClipDistance[3] = 1.0;
    float3 param_10 = vertex0;
    uint param_11 = instance_index;
    uint param_12 = draw_call.multimesh_motion_vectors_current_offset;
    SceneData _1106;
    _1106.projection_matrix = scene_data_block.data.projection_matrix;
    _1106.inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
    _1106.inv_view_matrix = scene_data_block.data.inv_view_matrix;
    _1106.view_matrix = scene_data_block.data.view_matrix;
    _1106.projection_matrix_view[0] = scene_data_block.data.projection_matrix_view[0];
    _1106.projection_matrix_view[1] = scene_data_block.data.projection_matrix_view[1];
    _1106.inv_projection_matrix_view[0] = scene_data_block.data.inv_projection_matrix_view[0];
    _1106.inv_projection_matrix_view[1] = scene_data_block.data.inv_projection_matrix_view[1];
    _1106.eye_offset[0] = scene_data_block.data.eye_offset[0];
    _1106.eye_offset[1] = scene_data_block.data.eye_offset[1];
    _1106.main_cam_inv_view_matrix = scene_data_block.data.main_cam_inv_view_matrix;
    _1106.viewport_size = scene_data_block.data.viewport_size;
    _1106.screen_pixel_size = scene_data_block.data.screen_pixel_size;
    _1106.directional_penumbra_shadow_kernel[0] = scene_data_block.data.directional_penumbra_shadow_kernel[0];
    _1106.directional_penumbra_shadow_kernel[1] = scene_data_block.data.directional_penumbra_shadow_kernel[1];
    _1106.directional_penumbra_shadow_kernel[2] = scene_data_block.data.directional_penumbra_shadow_kernel[2];
    _1106.directional_penumbra_shadow_kernel[3] = scene_data_block.data.directional_penumbra_shadow_kernel[3];
    _1106.directional_penumbra_shadow_kernel[4] = scene_data_block.data.directional_penumbra_shadow_kernel[4];
    _1106.directional_penumbra_shadow_kernel[5] = scene_data_block.data.directional_penumbra_shadow_kernel[5];
    _1106.directional_penumbra_shadow_kernel[6] = scene_data_block.data.directional_penumbra_shadow_kernel[6];
    _1106.directional_penumbra_shadow_kernel[7] = scene_data_block.data.directional_penumbra_shadow_kernel[7];
    _1106.directional_penumbra_shadow_kernel[8] = scene_data_block.data.directional_penumbra_shadow_kernel[8];
    _1106.directional_penumbra_shadow_kernel[9] = scene_data_block.data.directional_penumbra_shadow_kernel[9];
    _1106.directional_penumbra_shadow_kernel[10] = scene_data_block.data.directional_penumbra_shadow_kernel[10];
    _1106.directional_penumbra_shadow_kernel[11] = scene_data_block.data.directional_penumbra_shadow_kernel[11];
    _1106.directional_penumbra_shadow_kernel[12] = scene_data_block.data.directional_penumbra_shadow_kernel[12];
    _1106.directional_penumbra_shadow_kernel[13] = scene_data_block.data.directional_penumbra_shadow_kernel[13];
    _1106.directional_penumbra_shadow_kernel[14] = scene_data_block.data.directional_penumbra_shadow_kernel[14];
    _1106.directional_penumbra_shadow_kernel[15] = scene_data_block.data.directional_penumbra_shadow_kernel[15];
    _1106.directional_penumbra_shadow_kernel[16] = scene_data_block.data.directional_penumbra_shadow_kernel[16];
    _1106.directional_penumbra_shadow_kernel[17] = scene_data_block.data.directional_penumbra_shadow_kernel[17];
    _1106.directional_penumbra_shadow_kernel[18] = scene_data_block.data.directional_penumbra_shadow_kernel[18];
    _1106.directional_penumbra_shadow_kernel[19] = scene_data_block.data.directional_penumbra_shadow_kernel[19];
    _1106.directional_penumbra_shadow_kernel[20] = scene_data_block.data.directional_penumbra_shadow_kernel[20];
    _1106.directional_penumbra_shadow_kernel[21] = scene_data_block.data.directional_penumbra_shadow_kernel[21];
    _1106.directional_penumbra_shadow_kernel[22] = scene_data_block.data.directional_penumbra_shadow_kernel[22];
    _1106.directional_penumbra_shadow_kernel[23] = scene_data_block.data.directional_penumbra_shadow_kernel[23];
    _1106.directional_penumbra_shadow_kernel[24] = scene_data_block.data.directional_penumbra_shadow_kernel[24];
    _1106.directional_penumbra_shadow_kernel[25] = scene_data_block.data.directional_penumbra_shadow_kernel[25];
    _1106.directional_penumbra_shadow_kernel[26] = scene_data_block.data.directional_penumbra_shadow_kernel[26];
    _1106.directional_penumbra_shadow_kernel[27] = scene_data_block.data.directional_penumbra_shadow_kernel[27];
    _1106.directional_penumbra_shadow_kernel[28] = scene_data_block.data.directional_penumbra_shadow_kernel[28];
    _1106.directional_penumbra_shadow_kernel[29] = scene_data_block.data.directional_penumbra_shadow_kernel[29];
    _1106.directional_penumbra_shadow_kernel[30] = scene_data_block.data.directional_penumbra_shadow_kernel[30];
    _1106.directional_penumbra_shadow_kernel[31] = scene_data_block.data.directional_penumbra_shadow_kernel[31];
    _1106.directional_soft_shadow_kernel[0] = scene_data_block.data.directional_soft_shadow_kernel[0];
    _1106.directional_soft_shadow_kernel[1] = scene_data_block.data.directional_soft_shadow_kernel[1];
    _1106.directional_soft_shadow_kernel[2] = scene_data_block.data.directional_soft_shadow_kernel[2];
    _1106.directional_soft_shadow_kernel[3] = scene_data_block.data.directional_soft_shadow_kernel[3];
    _1106.directional_soft_shadow_kernel[4] = scene_data_block.data.directional_soft_shadow_kernel[4];
    _1106.directional_soft_shadow_kernel[5] = scene_data_block.data.directional_soft_shadow_kernel[5];
    _1106.directional_soft_shadow_kernel[6] = scene_data_block.data.directional_soft_shadow_kernel[6];
    _1106.directional_soft_shadow_kernel[7] = scene_data_block.data.directional_soft_shadow_kernel[7];
    _1106.directional_soft_shadow_kernel[8] = scene_data_block.data.directional_soft_shadow_kernel[8];
    _1106.directional_soft_shadow_kernel[9] = scene_data_block.data.directional_soft_shadow_kernel[9];
    _1106.directional_soft_shadow_kernel[10] = scene_data_block.data.directional_soft_shadow_kernel[10];
    _1106.directional_soft_shadow_kernel[11] = scene_data_block.data.directional_soft_shadow_kernel[11];
    _1106.directional_soft_shadow_kernel[12] = scene_data_block.data.directional_soft_shadow_kernel[12];
    _1106.directional_soft_shadow_kernel[13] = scene_data_block.data.directional_soft_shadow_kernel[13];
    _1106.directional_soft_shadow_kernel[14] = scene_data_block.data.directional_soft_shadow_kernel[14];
    _1106.directional_soft_shadow_kernel[15] = scene_data_block.data.directional_soft_shadow_kernel[15];
    _1106.directional_soft_shadow_kernel[16] = scene_data_block.data.directional_soft_shadow_kernel[16];
    _1106.directional_soft_shadow_kernel[17] = scene_data_block.data.directional_soft_shadow_kernel[17];
    _1106.directional_soft_shadow_kernel[18] = scene_data_block.data.directional_soft_shadow_kernel[18];
    _1106.directional_soft_shadow_kernel[19] = scene_data_block.data.directional_soft_shadow_kernel[19];
    _1106.directional_soft_shadow_kernel[20] = scene_data_block.data.directional_soft_shadow_kernel[20];
    _1106.directional_soft_shadow_kernel[21] = scene_data_block.data.directional_soft_shadow_kernel[21];
    _1106.directional_soft_shadow_kernel[22] = scene_data_block.data.directional_soft_shadow_kernel[22];
    _1106.directional_soft_shadow_kernel[23] = scene_data_block.data.directional_soft_shadow_kernel[23];
    _1106.directional_soft_shadow_kernel[24] = scene_data_block.data.directional_soft_shadow_kernel[24];
    _1106.directional_soft_shadow_kernel[25] = scene_data_block.data.directional_soft_shadow_kernel[25];
    _1106.directional_soft_shadow_kernel[26] = scene_data_block.data.directional_soft_shadow_kernel[26];
    _1106.directional_soft_shadow_kernel[27] = scene_data_block.data.directional_soft_shadow_kernel[27];
    _1106.directional_soft_shadow_kernel[28] = scene_data_block.data.directional_soft_shadow_kernel[28];
    _1106.directional_soft_shadow_kernel[29] = scene_data_block.data.directional_soft_shadow_kernel[29];
    _1106.directional_soft_shadow_kernel[30] = scene_data_block.data.directional_soft_shadow_kernel[30];
    _1106.directional_soft_shadow_kernel[31] = scene_data_block.data.directional_soft_shadow_kernel[31];
    _1106.penumbra_shadow_kernel[0] = scene_data_block.data.penumbra_shadow_kernel[0];
    _1106.penumbra_shadow_kernel[1] = scene_data_block.data.penumbra_shadow_kernel[1];
    _1106.penumbra_shadow_kernel[2] = scene_data_block.data.penumbra_shadow_kernel[2];
    _1106.penumbra_shadow_kernel[3] = scene_data_block.data.penumbra_shadow_kernel[3];
    _1106.penumbra_shadow_kernel[4] = scene_data_block.data.penumbra_shadow_kernel[4];
    _1106.penumbra_shadow_kernel[5] = scene_data_block.data.penumbra_shadow_kernel[5];
    _1106.penumbra_shadow_kernel[6] = scene_data_block.data.penumbra_shadow_kernel[6];
    _1106.penumbra_shadow_kernel[7] = scene_data_block.data.penumbra_shadow_kernel[7];
    _1106.penumbra_shadow_kernel[8] = scene_data_block.data.penumbra_shadow_kernel[8];
    _1106.penumbra_shadow_kernel[9] = scene_data_block.data.penumbra_shadow_kernel[9];
    _1106.penumbra_shadow_kernel[10] = scene_data_block.data.penumbra_shadow_kernel[10];
    _1106.penumbra_shadow_kernel[11] = scene_data_block.data.penumbra_shadow_kernel[11];
    _1106.penumbra_shadow_kernel[12] = scene_data_block.data.penumbra_shadow_kernel[12];
    _1106.penumbra_shadow_kernel[13] = scene_data_block.data.penumbra_shadow_kernel[13];
    _1106.penumbra_shadow_kernel[14] = scene_data_block.data.penumbra_shadow_kernel[14];
    _1106.penumbra_shadow_kernel[15] = scene_data_block.data.penumbra_shadow_kernel[15];
    _1106.penumbra_shadow_kernel[16] = scene_data_block.data.penumbra_shadow_kernel[16];
    _1106.penumbra_shadow_kernel[17] = scene_data_block.data.penumbra_shadow_kernel[17];
    _1106.penumbra_shadow_kernel[18] = scene_data_block.data.penumbra_shadow_kernel[18];
    _1106.penumbra_shadow_kernel[19] = scene_data_block.data.penumbra_shadow_kernel[19];
    _1106.penumbra_shadow_kernel[20] = scene_data_block.data.penumbra_shadow_kernel[20];
    _1106.penumbra_shadow_kernel[21] = scene_data_block.data.penumbra_shadow_kernel[21];
    _1106.penumbra_shadow_kernel[22] = scene_data_block.data.penumbra_shadow_kernel[22];
    _1106.penumbra_shadow_kernel[23] = scene_data_block.data.penumbra_shadow_kernel[23];
    _1106.penumbra_shadow_kernel[24] = scene_data_block.data.penumbra_shadow_kernel[24];
    _1106.penumbra_shadow_kernel[25] = scene_data_block.data.penumbra_shadow_kernel[25];
    _1106.penumbra_shadow_kernel[26] = scene_data_block.data.penumbra_shadow_kernel[26];
    _1106.penumbra_shadow_kernel[27] = scene_data_block.data.penumbra_shadow_kernel[27];
    _1106.penumbra_shadow_kernel[28] = scene_data_block.data.penumbra_shadow_kernel[28];
    _1106.penumbra_shadow_kernel[29] = scene_data_block.data.penumbra_shadow_kernel[29];
    _1106.penumbra_shadow_kernel[30] = scene_data_block.data.penumbra_shadow_kernel[30];
    _1106.penumbra_shadow_kernel[31] = scene_data_block.data.penumbra_shadow_kernel[31];
    _1106.soft_shadow_kernel[0] = scene_data_block.data.soft_shadow_kernel[0];
    _1106.soft_shadow_kernel[1] = scene_data_block.data.soft_shadow_kernel[1];
    _1106.soft_shadow_kernel[2] = scene_data_block.data.soft_shadow_kernel[2];
    _1106.soft_shadow_kernel[3] = scene_data_block.data.soft_shadow_kernel[3];
    _1106.soft_shadow_kernel[4] = scene_data_block.data.soft_shadow_kernel[4];
    _1106.soft_shadow_kernel[5] = scene_data_block.data.soft_shadow_kernel[5];
    _1106.soft_shadow_kernel[6] = scene_data_block.data.soft_shadow_kernel[6];
    _1106.soft_shadow_kernel[7] = scene_data_block.data.soft_shadow_kernel[7];
    _1106.soft_shadow_kernel[8] = scene_data_block.data.soft_shadow_kernel[8];
    _1106.soft_shadow_kernel[9] = scene_data_block.data.soft_shadow_kernel[9];
    _1106.soft_shadow_kernel[10] = scene_data_block.data.soft_shadow_kernel[10];
    _1106.soft_shadow_kernel[11] = scene_data_block.data.soft_shadow_kernel[11];
    _1106.soft_shadow_kernel[12] = scene_data_block.data.soft_shadow_kernel[12];
    _1106.soft_shadow_kernel[13] = scene_data_block.data.soft_shadow_kernel[13];
    _1106.soft_shadow_kernel[14] = scene_data_block.data.soft_shadow_kernel[14];
    _1106.soft_shadow_kernel[15] = scene_data_block.data.soft_shadow_kernel[15];
    _1106.soft_shadow_kernel[16] = scene_data_block.data.soft_shadow_kernel[16];
    _1106.soft_shadow_kernel[17] = scene_data_block.data.soft_shadow_kernel[17];
    _1106.soft_shadow_kernel[18] = scene_data_block.data.soft_shadow_kernel[18];
    _1106.soft_shadow_kernel[19] = scene_data_block.data.soft_shadow_kernel[19];
    _1106.soft_shadow_kernel[20] = scene_data_block.data.soft_shadow_kernel[20];
    _1106.soft_shadow_kernel[21] = scene_data_block.data.soft_shadow_kernel[21];
    _1106.soft_shadow_kernel[22] = scene_data_block.data.soft_shadow_kernel[22];
    _1106.soft_shadow_kernel[23] = scene_data_block.data.soft_shadow_kernel[23];
    _1106.soft_shadow_kernel[24] = scene_data_block.data.soft_shadow_kernel[24];
    _1106.soft_shadow_kernel[25] = scene_data_block.data.soft_shadow_kernel[25];
    _1106.soft_shadow_kernel[26] = scene_data_block.data.soft_shadow_kernel[26];
    _1106.soft_shadow_kernel[27] = scene_data_block.data.soft_shadow_kernel[27];
    _1106.soft_shadow_kernel[28] = scene_data_block.data.soft_shadow_kernel[28];
    _1106.soft_shadow_kernel[29] = scene_data_block.data.soft_shadow_kernel[29];
    _1106.soft_shadow_kernel[30] = scene_data_block.data.soft_shadow_kernel[30];
    _1106.soft_shadow_kernel[31] = scene_data_block.data.soft_shadow_kernel[31];
    _1106.shadow_atlas_pixel_size = scene_data_block.data.shadow_atlas_pixel_size;
    _1106.directional_shadow_pixel_size = scene_data_block.data.directional_shadow_pixel_size;
    _1106.radiance_pixel_size = scene_data_block.data.radiance_pixel_size;
    _1106.radiance_border_size = scene_data_block.data.radiance_border_size;
    _1106.reflection_atlas_border_size = scene_data_block.data.reflection_atlas_border_size;
    _1106.directional_light_count = scene_data_block.data.directional_light_count;
    _1106.dual_paraboloid_side = scene_data_block.data.dual_paraboloid_side;
    _1106.z_far = scene_data_block.data.z_far;
    _1106.z_near = scene_data_block.data.z_near;
    _1106.roughness_limiter_amount = scene_data_block.data.roughness_limiter_amount;
    _1106.roughness_limiter_limit = scene_data_block.data.roughness_limiter_limit;
    _1106.opaque_prepass_threshold = scene_data_block.data.opaque_prepass_threshold;
    _1106.flags = scene_data_block.data.flags;
    _1106.radiance_inverse_xform = scene_data_block.data.radiance_inverse_xform;
    _1106.ambient_light_color_energy = scene_data_block.data.ambient_light_color_energy;
    _1106.ambient_color_sky_mix = scene_data_block.data.ambient_color_sky_mix;
    _1106.fog_density = scene_data_block.data.fog_density;
    _1106.fog_height = scene_data_block.data.fog_height;
    _1106.fog_height_density = scene_data_block.data.fog_height_density;
    _1106.fog_depth_curve = scene_data_block.data.fog_depth_curve;
    _1106.fog_depth_begin = scene_data_block.data.fog_depth_begin;
    _1106.fog_depth_end = scene_data_block.data.fog_depth_end;
    _1106.fog_sun_scatter = scene_data_block.data.fog_sun_scatter;
    _1106.fog_light_color = float3(scene_data_block.data.fog_light_color);
    _1106.fog_aerial_perspective = scene_data_block.data.fog_aerial_perspective;
    _1106.time = scene_data_block.data.time;
    _1106.taa_frame_count = scene_data_block.data.taa_frame_count;
    _1106.taa_jitter = scene_data_block.data.taa_jitter;
    _1106.emissive_exposure_normalization = scene_data_block.data.emissive_exposure_normalization;
    _1106.IBL_exposure_normalization = scene_data_block.data.IBL_exposure_normalization;
    _1106.camera_visible_layers = scene_data_block.data.camera_visible_layers;
    _1106.pass_alpha_multiplier = scene_data_block.data.pass_alpha_multiplier;
    _1106.fog_sky_affect = scene_data_block.data.fog_sky_affect;
    _1106.frame_number = scene_data_block.data.frame_number;
    _1106.fog_height_falloff = scene_data_block.data.fog_height_falloff;
    _1106.fog_height_start = scene_data_block.data.fog_height_start;
    _1106.shadow_texel = scene_data_block.data.shadow_texel;
    _1106.volumetric_fog_inv_length = scene_data_block.data.volumetric_fog_inv_length;
    _1106.volumetric_fog_detail_spread = scene_data_block.data.volumetric_fog_detail_spread;
    _1106.volumetric_fog_sampling = scene_data_block.data.volumetric_fog_sampling;
    _1106.buffer_uv_scale_x = scene_data_block.data.buffer_uv_scale_x;
    _1106.buffer_uv_scale_y = scene_data_block.data.buffer_uv_scale_y;
    _1106.ssao_light_affect = scene_data_block.data.ssao_light_affect;
    _1106.ssao_ao_affect = scene_data_block.data.ssao_ao_affect;
    _1106.dice_spacing_per_metre = scene_data_block.data.dice_spacing_per_metre;
    _1106.dice_spacing = scene_data_block.data.dice_spacing;
    _1106.dice_fade_scale = scene_data_block.data.dice_fade_scale;
    _1106.dice_fade_bias = scene_data_block.data.dice_fade_bias;
    _1106.dice_pixel_per_metre = scene_data_block.data.dice_pixel_per_metre;
    _1106.dice_pixel = scene_data_block.data.dice_pixel;
    _1106.dice_off_view_scale = scene_data_block.data.dice_off_view_scale;
    _1106.thin_caster_push = scene_data_block.data.thin_caster_push;
    _1106.dice_view_sides = scene_data_block.data.dice_view_sides;
    SceneData param_13 = _1106;
    float3x4 param_14 = instances.data[instance_index].transform;
    float4 param_15;
    vertex_shader(param_10, param_11, param_12, param_13, param_14, param_15, global_shadow_texel, draw_call, vertex_assembly_part, vertex_assembly_scale, assembly_parts, instances, vertex_instance_index, transforms, uv_interp, uv_attrib, global_previous_vertex, material, vertex_interp, gl_Position, gl_ClipDistance);
    screen_position = param_15;
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant uint* spvBufferSizeConstants [[buffer(25)]], constant DrawCall& draw_call [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    constant uint& spvDescriptorSet1_shadow_viewsBufferSize = spvDescriptorSet1.spvBufferSizeConstants[67];
    constant uint& spvDescriptorSet1_shadow_record_listBufferSize = spvDescriptorSet1.spvBufferSizeConstants[66];
    constant uint& spvDescriptorSet1_cull_listsBufferSize = spvDescriptorSet1.spvBufferSizeConstants[64];
    constant auto &scene_data_block = *reinterpret_cast<constant SceneDataBlock* constant &>(spvDescriptorSet1.spvBufferSizeConstants);
    bool global_previous_frame = false;
    float global_shadow_texel = 0.0;
    bool global_previous_vertex_wanted = false;
    uint vertex_assembly_part;
    float vertex_assembly_scale;
    int vertex_instance_index;
    float3 global_previous_vertex;
    uint vertex_record_fade;
    float global_time;
    float global_prev_time;
    vertex_stage_main(global_previous_frame, global_shadow_texel, draw_call, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet2.assembly_parts), (*spvDescriptorSet1.instances), vertex_instance_index, (*spvDescriptorSet2.transforms), out.uv_interp, in.uv_attrib, global_previous_vertex, (*spvDescriptorSet3.material), out.vertex_interp, out.gl_Position, out.gl_ClipDistance, (*spvDescriptorSet1.shadow_views), spvDescriptorSet1_shadow_viewsBufferSize, gl_InstanceIndex, (*spvDescriptorSet1.shadow_record_list), spvDescriptorSet1_shadow_record_listBufferSize, (*spvDescriptorSet1.cull_lists), spvDescriptorSet1_cull_listsBufferSize, vertex_record_fade, out.instance_index_interp, in.vertex_angle_attrib, global_time, scene_data_block, global_prev_time, out.shadow_view_interp);
    out.gl_ClipDistance_0 = out.gl_ClipDistance[0];
    out.gl_ClipDistance_1 = out.gl_ClipDistance[1];
    out.gl_ClipDistance_2 = out.gl_ClipDistance[2];
    out.gl_ClipDistance_3 = out.gl_ClipDistance[3];
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

