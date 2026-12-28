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

struct CullLists
{
    uint data[1];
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

struct ShadowViews
{
    uint4 records;
    float4 rect[128];
    float4 origin[128];
    SceneData_1 data[1];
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

struct ShadowRecordList
{
    uint data[1];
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
    float3 normal_interp [[user(locn1)]];
    float2 uv_interp [[user(locn3)]];
    float2 uv2_interp [[user(locn4)]];
    float4 screen_position [[user(locn7)]];
    float4 prev_screen_position [[user(locn8)]];
    uint instance_index_interp [[user(locn10)]];
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float2 uv_attrib [[attribute(4)]];
    float2 uv2_attrib [[attribute(5)]];
    float4 previous_vertex_attrib [[attribute(12)]];
    float4 previous_normal_attrib [[attribute(13)]];
};

static inline __attribute__((always_inline))
uint sc_packed_1()
{
    return pso_sc_packed_1;
}

static inline __attribute__((always_inline))
bool sc_multimesh()
{
    return ((sc_packed_1() >> uint(0)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _109 = v;
    float3 _114 = v;
    float2 _116 = _114.xy + ((-sign(_109.xy)) * t);
    v.x = _116.x;
    v.y = _116.y;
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
    bool _779 = p_normal_in.z > 0.0;
    bool _786;
    if (!_779)
    {
        _786 = p_normal_in.w < 1.0;
    }
    else
    {
        _786 = _779;
    }
    float binormal_sign;
    if (_786)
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
void vertex_shader(thread const float3& vertex_input, thread const float3& normal_input, thread const uint& instance_index, thread const uint& multimesh_offset, thread const SceneData& scene_data, thread const float3x4& in_model_matrix, thread float4& screen_pos, thread float& global_shadow_texel, constant DrawCall& draw_call, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device AssemblyParts& __restrict assembly_parts, const device InstanceDataBuffer& __restrict instances, thread int& vertex_instance_index, const device Transforms& __restrict transforms, thread float2& uv_interp, thread float2& uv_attrib, thread float2& uv2_interp, thread float2& uv2_attrib, thread float3& global_previous_vertex, constant MaterialUniforms& material, thread float3& vertex_interp, thread float3& normal_interp, thread float4& gl_Position)
{
    bool _308 = sc_multimesh();
    bool _323;
    if (_308)
    {
        _323 = as_type<uint>(((device float*)&instances.data[instance_index].compressed_aabb_position_pad)[3u]) != 0u;
    }
    else
    {
        _323 = _308;
    }
    float _324;
    if (_323)
    {
        _324 = scene_data.shadow_texel;
    }
    else
    {
        _324 = 0.0;
    }
    global_shadow_texel = _324;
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
            float4 _570;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _570 = assembly_parts.data[o];
            }
            else
            {
                _570 = float4(0.0);
            }
            instance_custom = _570;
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
    float3 normal_highp = normal_input;
    uv_interp = uv_attrib;
    uv2_interp = uv2_attrib;
    float4 uv_scale = instances.data[instance_index].uv_scale;
    if (any(uv_scale != float4(0.0)))
    {
        uv_interp = (uv_interp - float2(0.5)) * uv_scale.xy;
        uv2_interp = (uv2_interp - float2(0.5)) * uv_scale.zw;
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
    float3 normal = normal_highp;
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    normal = modelview_normal * normal;
    vertex_interp = vertex0;
    normal_interp = fast::normalize(normal);
    float4 _757 = float4(vertex_interp, 1.0);
    float4 _758 = spvFMulMatrixVector(projection_matrix, _757);
    gl_Position = _758;
    screen_pos = gl_Position;
}

static inline __attribute__((always_inline))
void vertex_stage_main(thread bool& global_previous_frame, thread float& global_shadow_texel, constant DrawCall& draw_call, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device AssemblyParts& __restrict assembly_parts, const device InstanceDataBuffer& __restrict instances, thread int& vertex_instance_index, const device Transforms& __restrict transforms, thread float2& uv_interp, thread float2& uv_attrib, thread float2& uv2_interp, thread float2& uv2_attrib, thread float3& global_previous_vertex, constant MaterialUniforms& material, thread float3& vertex_interp, thread float3& normal_interp, thread float4& gl_Position, thread uint& gl_InstanceIndex, const device CullLists& __restrict cull_lists, thread uint& vertex_record_fade, thread uint& instance_index_interp, thread float4& vertex_angle_attrib, thread float4& axis_tangent_attrib, thread float4& previous_vertex_attrib, thread float4& previous_normal_attrib, thread float& global_time, constant SceneDataBlock& scene_data_block, thread float4& prev_screen_position, thread float& global_prev_time, thread float4& screen_position)
{
    uint draw_instance = draw_call.instance_index;
    uint cull_list = as_type<uint>(((device float*)&instances.data[draw_instance].compressed_aabb_position_pad)[3u]);
    uint raw_instance = uint(int(gl_InstanceIndex));
    uint parts = draw_call.assembly & 16777215u;
    bool _863 = parts != 0u;
    bool _867;
    if (_863)
    {
        _867 = sc_multimesh();
    }
    else
    {
        _867 = _863;
    }
    bool _870 = _867 && (cull_list != 0u);
    bool _877;
    if (_870)
    {
        _877 = (raw_instance & 2147483648u) != 0u;
    }
    else
    {
        _877 = _870;
    }
    if (_877)
    {
        raw_instance = cull_lists.data[raw_instance & 2147483647u];
    }
    uint kept = max(draw_call.assembly_band_parts, 1u);
    uint _897;
    if (parts != 0u)
    {
        _897 = raw_instance - (draw_call.assembly_band_base * parts);
    }
    else
    {
        _897 = raw_instance;
    }
    uint rel = _897;
    uint _912;
    if (parts != 0u)
    {
        _912 = draw_call.assembly_band_base + (rel / kept);
    }
    else
    {
        _912 = raw_instance;
    }
    uint record_slot = _912;
    uint _926;
    if (parts != 0u)
    {
        _926 = rel % kept;
    }
    else
    {
        _926 = 0u;
    }
    vertex_assembly_part = _926;
    float _936;
    if (parts != 0u)
    {
        _936 = sqrt(float(parts) / float(kept));
    }
    else
    {
        _936 = 1.0;
    }
    vertex_assembly_scale = _936;
    uint _952;
    if (sc_multimesh() && (cull_list != 0u))
    {
        _952 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _952 = 0u;
    }
    uint cull_entry = _952;
    uint entry_record = cull_entry & 16777215u;
    int _971;
    if (sc_multimesh() && (cull_list != 0u))
    {
        _971 = int(entry_record);
    }
    else
    {
        _971 = int(record_slot);
    }
    vertex_instance_index = _971;
    vertex_record_fade = cull_entry >> 24u;
    bool _984 = !sc_multimesh();
    bool _993;
    if (_984)
    {
        _993 = (instances.data[draw_instance].flags & 131072u) != 0u;
    }
    else
    {
        _993 = _984;
    }
    if (_993)
    {
        vertex_instance_index = 0;
    }
    uint instance_index = draw_instance;
    if (!sc_multimesh())
    {
        instance_index += uint(vertex_instance_index);
    }
    instance_index_interp = instance_index | (vertex_record_fade << 24u);
    float4 param = vertex_angle_attrib;
    float3 param_1 = instances.data[instance_index].compressed_aabb_position_pad.xyz;
    float3 param_2 = float3(instances.data[instance_index].compressed_aabb_size_pad);
    float4 param_3 = axis_tangent_attrib;
    float3 param_4;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    _unpack_vertex_attributes(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
    float3 normal = param_4;
    float3 tangent = param_5;
    float3 binormal = param_6;
    float3 vertex0 = param_7;
    float4 param_8 = previous_vertex_attrib;
    float3 param_9 = instances.data[instance_index].compressed_aabb_position_pad.xyz;
    float3 param_10 = float3(instances.data[instance_index].compressed_aabb_size_pad);
    float4 param_11 = previous_normal_attrib;
    float3 param_12;
    float3 param_13;
    float3 param_14;
    float3 param_15;
    _unpack_vertex_attributes(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15);
    float3 prev_normal = param_12;
    float3 prev_tangent = param_13;
    float3 prev_binormal = param_14;
    float3 prev_vertex = param_15;
    global_time = scene_data_block.prev_data.time;
    global_previous_frame = true;
    float3 param_16 = prev_vertex;
    float3 param_17 = prev_normal;
    uint param_18 = instance_index;
    uint param_19 = draw_call.multimesh_motion_vectors_previous_offset;
    SceneData _1103;
    _1103.projection_matrix = scene_data_block.prev_data.projection_matrix;
    _1103.inv_projection_matrix = scene_data_block.prev_data.inv_projection_matrix;
    _1103.inv_view_matrix = scene_data_block.prev_data.inv_view_matrix;
    _1103.view_matrix = scene_data_block.prev_data.view_matrix;
    _1103.projection_matrix_view[0] = scene_data_block.prev_data.projection_matrix_view[0];
    _1103.projection_matrix_view[1] = scene_data_block.prev_data.projection_matrix_view[1];
    _1103.inv_projection_matrix_view[0] = scene_data_block.prev_data.inv_projection_matrix_view[0];
    _1103.inv_projection_matrix_view[1] = scene_data_block.prev_data.inv_projection_matrix_view[1];
    _1103.eye_offset[0] = scene_data_block.prev_data.eye_offset[0];
    _1103.eye_offset[1] = scene_data_block.prev_data.eye_offset[1];
    _1103.main_cam_inv_view_matrix = scene_data_block.prev_data.main_cam_inv_view_matrix;
    _1103.viewport_size = scene_data_block.prev_data.viewport_size;
    _1103.screen_pixel_size = scene_data_block.prev_data.screen_pixel_size;
    _1103.directional_penumbra_shadow_kernel[0] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[0];
    _1103.directional_penumbra_shadow_kernel[1] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[1];
    _1103.directional_penumbra_shadow_kernel[2] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[2];
    _1103.directional_penumbra_shadow_kernel[3] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[3];
    _1103.directional_penumbra_shadow_kernel[4] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[4];
    _1103.directional_penumbra_shadow_kernel[5] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[5];
    _1103.directional_penumbra_shadow_kernel[6] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[6];
    _1103.directional_penumbra_shadow_kernel[7] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[7];
    _1103.directional_penumbra_shadow_kernel[8] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[8];
    _1103.directional_penumbra_shadow_kernel[9] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[9];
    _1103.directional_penumbra_shadow_kernel[10] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[10];
    _1103.directional_penumbra_shadow_kernel[11] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[11];
    _1103.directional_penumbra_shadow_kernel[12] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[12];
    _1103.directional_penumbra_shadow_kernel[13] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[13];
    _1103.directional_penumbra_shadow_kernel[14] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[14];
    _1103.directional_penumbra_shadow_kernel[15] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[15];
    _1103.directional_penumbra_shadow_kernel[16] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[16];
    _1103.directional_penumbra_shadow_kernel[17] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[17];
    _1103.directional_penumbra_shadow_kernel[18] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[18];
    _1103.directional_penumbra_shadow_kernel[19] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[19];
    _1103.directional_penumbra_shadow_kernel[20] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[20];
    _1103.directional_penumbra_shadow_kernel[21] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[21];
    _1103.directional_penumbra_shadow_kernel[22] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[22];
    _1103.directional_penumbra_shadow_kernel[23] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[23];
    _1103.directional_penumbra_shadow_kernel[24] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[24];
    _1103.directional_penumbra_shadow_kernel[25] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[25];
    _1103.directional_penumbra_shadow_kernel[26] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[26];
    _1103.directional_penumbra_shadow_kernel[27] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[27];
    _1103.directional_penumbra_shadow_kernel[28] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[28];
    _1103.directional_penumbra_shadow_kernel[29] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[29];
    _1103.directional_penumbra_shadow_kernel[30] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[30];
    _1103.directional_penumbra_shadow_kernel[31] = scene_data_block.prev_data.directional_penumbra_shadow_kernel[31];
    _1103.directional_soft_shadow_kernel[0] = scene_data_block.prev_data.directional_soft_shadow_kernel[0];
    _1103.directional_soft_shadow_kernel[1] = scene_data_block.prev_data.directional_soft_shadow_kernel[1];
    _1103.directional_soft_shadow_kernel[2] = scene_data_block.prev_data.directional_soft_shadow_kernel[2];
    _1103.directional_soft_shadow_kernel[3] = scene_data_block.prev_data.directional_soft_shadow_kernel[3];
    _1103.directional_soft_shadow_kernel[4] = scene_data_block.prev_data.directional_soft_shadow_kernel[4];
    _1103.directional_soft_shadow_kernel[5] = scene_data_block.prev_data.directional_soft_shadow_kernel[5];
    _1103.directional_soft_shadow_kernel[6] = scene_data_block.prev_data.directional_soft_shadow_kernel[6];
    _1103.directional_soft_shadow_kernel[7] = scene_data_block.prev_data.directional_soft_shadow_kernel[7];
    _1103.directional_soft_shadow_kernel[8] = scene_data_block.prev_data.directional_soft_shadow_kernel[8];
    _1103.directional_soft_shadow_kernel[9] = scene_data_block.prev_data.directional_soft_shadow_kernel[9];
    _1103.directional_soft_shadow_kernel[10] = scene_data_block.prev_data.directional_soft_shadow_kernel[10];
    _1103.directional_soft_shadow_kernel[11] = scene_data_block.prev_data.directional_soft_shadow_kernel[11];
    _1103.directional_soft_shadow_kernel[12] = scene_data_block.prev_data.directional_soft_shadow_kernel[12];
    _1103.directional_soft_shadow_kernel[13] = scene_data_block.prev_data.directional_soft_shadow_kernel[13];
    _1103.directional_soft_shadow_kernel[14] = scene_data_block.prev_data.directional_soft_shadow_kernel[14];
    _1103.directional_soft_shadow_kernel[15] = scene_data_block.prev_data.directional_soft_shadow_kernel[15];
    _1103.directional_soft_shadow_kernel[16] = scene_data_block.prev_data.directional_soft_shadow_kernel[16];
    _1103.directional_soft_shadow_kernel[17] = scene_data_block.prev_data.directional_soft_shadow_kernel[17];
    _1103.directional_soft_shadow_kernel[18] = scene_data_block.prev_data.directional_soft_shadow_kernel[18];
    _1103.directional_soft_shadow_kernel[19] = scene_data_block.prev_data.directional_soft_shadow_kernel[19];
    _1103.directional_soft_shadow_kernel[20] = scene_data_block.prev_data.directional_soft_shadow_kernel[20];
    _1103.directional_soft_shadow_kernel[21] = scene_data_block.prev_data.directional_soft_shadow_kernel[21];
    _1103.directional_soft_shadow_kernel[22] = scene_data_block.prev_data.directional_soft_shadow_kernel[22];
    _1103.directional_soft_shadow_kernel[23] = scene_data_block.prev_data.directional_soft_shadow_kernel[23];
    _1103.directional_soft_shadow_kernel[24] = scene_data_block.prev_data.directional_soft_shadow_kernel[24];
    _1103.directional_soft_shadow_kernel[25] = scene_data_block.prev_data.directional_soft_shadow_kernel[25];
    _1103.directional_soft_shadow_kernel[26] = scene_data_block.prev_data.directional_soft_shadow_kernel[26];
    _1103.directional_soft_shadow_kernel[27] = scene_data_block.prev_data.directional_soft_shadow_kernel[27];
    _1103.directional_soft_shadow_kernel[28] = scene_data_block.prev_data.directional_soft_shadow_kernel[28];
    _1103.directional_soft_shadow_kernel[29] = scene_data_block.prev_data.directional_soft_shadow_kernel[29];
    _1103.directional_soft_shadow_kernel[30] = scene_data_block.prev_data.directional_soft_shadow_kernel[30];
    _1103.directional_soft_shadow_kernel[31] = scene_data_block.prev_data.directional_soft_shadow_kernel[31];
    _1103.penumbra_shadow_kernel[0] = scene_data_block.prev_data.penumbra_shadow_kernel[0];
    _1103.penumbra_shadow_kernel[1] = scene_data_block.prev_data.penumbra_shadow_kernel[1];
    _1103.penumbra_shadow_kernel[2] = scene_data_block.prev_data.penumbra_shadow_kernel[2];
    _1103.penumbra_shadow_kernel[3] = scene_data_block.prev_data.penumbra_shadow_kernel[3];
    _1103.penumbra_shadow_kernel[4] = scene_data_block.prev_data.penumbra_shadow_kernel[4];
    _1103.penumbra_shadow_kernel[5] = scene_data_block.prev_data.penumbra_shadow_kernel[5];
    _1103.penumbra_shadow_kernel[6] = scene_data_block.prev_data.penumbra_shadow_kernel[6];
    _1103.penumbra_shadow_kernel[7] = scene_data_block.prev_data.penumbra_shadow_kernel[7];
    _1103.penumbra_shadow_kernel[8] = scene_data_block.prev_data.penumbra_shadow_kernel[8];
    _1103.penumbra_shadow_kernel[9] = scene_data_block.prev_data.penumbra_shadow_kernel[9];
    _1103.penumbra_shadow_kernel[10] = scene_data_block.prev_data.penumbra_shadow_kernel[10];
    _1103.penumbra_shadow_kernel[11] = scene_data_block.prev_data.penumbra_shadow_kernel[11];
    _1103.penumbra_shadow_kernel[12] = scene_data_block.prev_data.penumbra_shadow_kernel[12];
    _1103.penumbra_shadow_kernel[13] = scene_data_block.prev_data.penumbra_shadow_kernel[13];
    _1103.penumbra_shadow_kernel[14] = scene_data_block.prev_data.penumbra_shadow_kernel[14];
    _1103.penumbra_shadow_kernel[15] = scene_data_block.prev_data.penumbra_shadow_kernel[15];
    _1103.penumbra_shadow_kernel[16] = scene_data_block.prev_data.penumbra_shadow_kernel[16];
    _1103.penumbra_shadow_kernel[17] = scene_data_block.prev_data.penumbra_shadow_kernel[17];
    _1103.penumbra_shadow_kernel[18] = scene_data_block.prev_data.penumbra_shadow_kernel[18];
    _1103.penumbra_shadow_kernel[19] = scene_data_block.prev_data.penumbra_shadow_kernel[19];
    _1103.penumbra_shadow_kernel[20] = scene_data_block.prev_data.penumbra_shadow_kernel[20];
    _1103.penumbra_shadow_kernel[21] = scene_data_block.prev_data.penumbra_shadow_kernel[21];
    _1103.penumbra_shadow_kernel[22] = scene_data_block.prev_data.penumbra_shadow_kernel[22];
    _1103.penumbra_shadow_kernel[23] = scene_data_block.prev_data.penumbra_shadow_kernel[23];
    _1103.penumbra_shadow_kernel[24] = scene_data_block.prev_data.penumbra_shadow_kernel[24];
    _1103.penumbra_shadow_kernel[25] = scene_data_block.prev_data.penumbra_shadow_kernel[25];
    _1103.penumbra_shadow_kernel[26] = scene_data_block.prev_data.penumbra_shadow_kernel[26];
    _1103.penumbra_shadow_kernel[27] = scene_data_block.prev_data.penumbra_shadow_kernel[27];
    _1103.penumbra_shadow_kernel[28] = scene_data_block.prev_data.penumbra_shadow_kernel[28];
    _1103.penumbra_shadow_kernel[29] = scene_data_block.prev_data.penumbra_shadow_kernel[29];
    _1103.penumbra_shadow_kernel[30] = scene_data_block.prev_data.penumbra_shadow_kernel[30];
    _1103.penumbra_shadow_kernel[31] = scene_data_block.prev_data.penumbra_shadow_kernel[31];
    _1103.soft_shadow_kernel[0] = scene_data_block.prev_data.soft_shadow_kernel[0];
    _1103.soft_shadow_kernel[1] = scene_data_block.prev_data.soft_shadow_kernel[1];
    _1103.soft_shadow_kernel[2] = scene_data_block.prev_data.soft_shadow_kernel[2];
    _1103.soft_shadow_kernel[3] = scene_data_block.prev_data.soft_shadow_kernel[3];
    _1103.soft_shadow_kernel[4] = scene_data_block.prev_data.soft_shadow_kernel[4];
    _1103.soft_shadow_kernel[5] = scene_data_block.prev_data.soft_shadow_kernel[5];
    _1103.soft_shadow_kernel[6] = scene_data_block.prev_data.soft_shadow_kernel[6];
    _1103.soft_shadow_kernel[7] = scene_data_block.prev_data.soft_shadow_kernel[7];
    _1103.soft_shadow_kernel[8] = scene_data_block.prev_data.soft_shadow_kernel[8];
    _1103.soft_shadow_kernel[9] = scene_data_block.prev_data.soft_shadow_kernel[9];
    _1103.soft_shadow_kernel[10] = scene_data_block.prev_data.soft_shadow_kernel[10];
    _1103.soft_shadow_kernel[11] = scene_data_block.prev_data.soft_shadow_kernel[11];
    _1103.soft_shadow_kernel[12] = scene_data_block.prev_data.soft_shadow_kernel[12];
    _1103.soft_shadow_kernel[13] = scene_data_block.prev_data.soft_shadow_kernel[13];
    _1103.soft_shadow_kernel[14] = scene_data_block.prev_data.soft_shadow_kernel[14];
    _1103.soft_shadow_kernel[15] = scene_data_block.prev_data.soft_shadow_kernel[15];
    _1103.soft_shadow_kernel[16] = scene_data_block.prev_data.soft_shadow_kernel[16];
    _1103.soft_shadow_kernel[17] = scene_data_block.prev_data.soft_shadow_kernel[17];
    _1103.soft_shadow_kernel[18] = scene_data_block.prev_data.soft_shadow_kernel[18];
    _1103.soft_shadow_kernel[19] = scene_data_block.prev_data.soft_shadow_kernel[19];
    _1103.soft_shadow_kernel[20] = scene_data_block.prev_data.soft_shadow_kernel[20];
    _1103.soft_shadow_kernel[21] = scene_data_block.prev_data.soft_shadow_kernel[21];
    _1103.soft_shadow_kernel[22] = scene_data_block.prev_data.soft_shadow_kernel[22];
    _1103.soft_shadow_kernel[23] = scene_data_block.prev_data.soft_shadow_kernel[23];
    _1103.soft_shadow_kernel[24] = scene_data_block.prev_data.soft_shadow_kernel[24];
    _1103.soft_shadow_kernel[25] = scene_data_block.prev_data.soft_shadow_kernel[25];
    _1103.soft_shadow_kernel[26] = scene_data_block.prev_data.soft_shadow_kernel[26];
    _1103.soft_shadow_kernel[27] = scene_data_block.prev_data.soft_shadow_kernel[27];
    _1103.soft_shadow_kernel[28] = scene_data_block.prev_data.soft_shadow_kernel[28];
    _1103.soft_shadow_kernel[29] = scene_data_block.prev_data.soft_shadow_kernel[29];
    _1103.soft_shadow_kernel[30] = scene_data_block.prev_data.soft_shadow_kernel[30];
    _1103.soft_shadow_kernel[31] = scene_data_block.prev_data.soft_shadow_kernel[31];
    _1103.shadow_atlas_pixel_size = scene_data_block.prev_data.shadow_atlas_pixel_size;
    _1103.directional_shadow_pixel_size = scene_data_block.prev_data.directional_shadow_pixel_size;
    _1103.radiance_pixel_size = scene_data_block.prev_data.radiance_pixel_size;
    _1103.radiance_border_size = scene_data_block.prev_data.radiance_border_size;
    _1103.reflection_atlas_border_size = scene_data_block.prev_data.reflection_atlas_border_size;
    _1103.directional_light_count = scene_data_block.prev_data.directional_light_count;
    _1103.dual_paraboloid_side = scene_data_block.prev_data.dual_paraboloid_side;
    _1103.z_far = scene_data_block.prev_data.z_far;
    _1103.z_near = scene_data_block.prev_data.z_near;
    _1103.roughness_limiter_amount = scene_data_block.prev_data.roughness_limiter_amount;
    _1103.roughness_limiter_limit = scene_data_block.prev_data.roughness_limiter_limit;
    _1103.opaque_prepass_threshold = scene_data_block.prev_data.opaque_prepass_threshold;
    _1103.flags = scene_data_block.prev_data.flags;
    _1103.radiance_inverse_xform = scene_data_block.prev_data.radiance_inverse_xform;
    _1103.ambient_light_color_energy = scene_data_block.prev_data.ambient_light_color_energy;
    _1103.ambient_color_sky_mix = scene_data_block.prev_data.ambient_color_sky_mix;
    _1103.fog_density = scene_data_block.prev_data.fog_density;
    _1103.fog_height = scene_data_block.prev_data.fog_height;
    _1103.fog_height_density = scene_data_block.prev_data.fog_height_density;
    _1103.fog_depth_curve = scene_data_block.prev_data.fog_depth_curve;
    _1103.fog_depth_begin = scene_data_block.prev_data.fog_depth_begin;
    _1103.fog_depth_end = scene_data_block.prev_data.fog_depth_end;
    _1103.fog_sun_scatter = scene_data_block.prev_data.fog_sun_scatter;
    _1103.fog_light_color = float3(scene_data_block.prev_data.fog_light_color);
    _1103.fog_aerial_perspective = scene_data_block.prev_data.fog_aerial_perspective;
    _1103.time = scene_data_block.prev_data.time;
    _1103.taa_frame_count = scene_data_block.prev_data.taa_frame_count;
    _1103.taa_jitter = scene_data_block.prev_data.taa_jitter;
    _1103.emissive_exposure_normalization = scene_data_block.prev_data.emissive_exposure_normalization;
    _1103.IBL_exposure_normalization = scene_data_block.prev_data.IBL_exposure_normalization;
    _1103.camera_visible_layers = scene_data_block.prev_data.camera_visible_layers;
    _1103.pass_alpha_multiplier = scene_data_block.prev_data.pass_alpha_multiplier;
    _1103.fog_sky_affect = scene_data_block.prev_data.fog_sky_affect;
    _1103.frame_number = scene_data_block.prev_data.frame_number;
    _1103.fog_height_falloff = scene_data_block.prev_data.fog_height_falloff;
    _1103.fog_height_start = scene_data_block.prev_data.fog_height_start;
    _1103.shadow_texel = scene_data_block.prev_data.shadow_texel;
    _1103.volumetric_fog_inv_length = scene_data_block.prev_data.volumetric_fog_inv_length;
    _1103.volumetric_fog_detail_spread = scene_data_block.prev_data.volumetric_fog_detail_spread;
    _1103.volumetric_fog_sampling = scene_data_block.prev_data.volumetric_fog_sampling;
    _1103.buffer_uv_scale_x = scene_data_block.prev_data.buffer_uv_scale_x;
    _1103.buffer_uv_scale_y = scene_data_block.prev_data.buffer_uv_scale_y;
    _1103.ssao_light_affect = scene_data_block.prev_data.ssao_light_affect;
    _1103.ssao_ao_affect = scene_data_block.prev_data.ssao_ao_affect;
    _1103.dice_spacing_per_metre = scene_data_block.prev_data.dice_spacing_per_metre;
    _1103.dice_spacing = scene_data_block.prev_data.dice_spacing;
    _1103.dice_fade_scale = scene_data_block.prev_data.dice_fade_scale;
    _1103.dice_fade_bias = scene_data_block.prev_data.dice_fade_bias;
    _1103.dice_pixel_per_metre = scene_data_block.prev_data.dice_pixel_per_metre;
    _1103.dice_pixel = scene_data_block.prev_data.dice_pixel;
    _1103.dice_off_view_scale = scene_data_block.prev_data.dice_off_view_scale;
    _1103.thin_caster_push = scene_data_block.prev_data.thin_caster_push;
    _1103.dice_view_sides = scene_data_block.prev_data.dice_view_sides;
    SceneData param_20 = _1103;
    float3x4 param_21 = instances.data[instance_index].prev_transform;
    float4 param_22;
    vertex_shader(param_16, param_17, param_18, param_19, param_20, param_21, param_22, global_shadow_texel, draw_call, vertex_assembly_part, vertex_assembly_scale, assembly_parts, instances, vertex_instance_index, transforms, uv_interp, uv_attrib, uv2_interp, uv2_attrib, global_previous_vertex, material, vertex_interp, normal_interp, gl_Position);
    prev_screen_position = param_22;
    global_time = scene_data_block.data.time;
    global_prev_time = scene_data_block.prev_data.time;
    global_previous_frame = false;
    float3 param_23 = vertex0;
    float3 param_24 = normal;
    uint param_25 = instance_index;
    uint param_26 = draw_call.multimesh_motion_vectors_current_offset;
    SceneData _1130;
    _1130.projection_matrix = scene_data_block.data.projection_matrix;
    _1130.inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
    _1130.inv_view_matrix = scene_data_block.data.inv_view_matrix;
    _1130.view_matrix = scene_data_block.data.view_matrix;
    _1130.projection_matrix_view[0] = scene_data_block.data.projection_matrix_view[0];
    _1130.projection_matrix_view[1] = scene_data_block.data.projection_matrix_view[1];
    _1130.inv_projection_matrix_view[0] = scene_data_block.data.inv_projection_matrix_view[0];
    _1130.inv_projection_matrix_view[1] = scene_data_block.data.inv_projection_matrix_view[1];
    _1130.eye_offset[0] = scene_data_block.data.eye_offset[0];
    _1130.eye_offset[1] = scene_data_block.data.eye_offset[1];
    _1130.main_cam_inv_view_matrix = scene_data_block.data.main_cam_inv_view_matrix;
    _1130.viewport_size = scene_data_block.data.viewport_size;
    _1130.screen_pixel_size = scene_data_block.data.screen_pixel_size;
    _1130.directional_penumbra_shadow_kernel[0] = scene_data_block.data.directional_penumbra_shadow_kernel[0];
    _1130.directional_penumbra_shadow_kernel[1] = scene_data_block.data.directional_penumbra_shadow_kernel[1];
    _1130.directional_penumbra_shadow_kernel[2] = scene_data_block.data.directional_penumbra_shadow_kernel[2];
    _1130.directional_penumbra_shadow_kernel[3] = scene_data_block.data.directional_penumbra_shadow_kernel[3];
    _1130.directional_penumbra_shadow_kernel[4] = scene_data_block.data.directional_penumbra_shadow_kernel[4];
    _1130.directional_penumbra_shadow_kernel[5] = scene_data_block.data.directional_penumbra_shadow_kernel[5];
    _1130.directional_penumbra_shadow_kernel[6] = scene_data_block.data.directional_penumbra_shadow_kernel[6];
    _1130.directional_penumbra_shadow_kernel[7] = scene_data_block.data.directional_penumbra_shadow_kernel[7];
    _1130.directional_penumbra_shadow_kernel[8] = scene_data_block.data.directional_penumbra_shadow_kernel[8];
    _1130.directional_penumbra_shadow_kernel[9] = scene_data_block.data.directional_penumbra_shadow_kernel[9];
    _1130.directional_penumbra_shadow_kernel[10] = scene_data_block.data.directional_penumbra_shadow_kernel[10];
    _1130.directional_penumbra_shadow_kernel[11] = scene_data_block.data.directional_penumbra_shadow_kernel[11];
    _1130.directional_penumbra_shadow_kernel[12] = scene_data_block.data.directional_penumbra_shadow_kernel[12];
    _1130.directional_penumbra_shadow_kernel[13] = scene_data_block.data.directional_penumbra_shadow_kernel[13];
    _1130.directional_penumbra_shadow_kernel[14] = scene_data_block.data.directional_penumbra_shadow_kernel[14];
    _1130.directional_penumbra_shadow_kernel[15] = scene_data_block.data.directional_penumbra_shadow_kernel[15];
    _1130.directional_penumbra_shadow_kernel[16] = scene_data_block.data.directional_penumbra_shadow_kernel[16];
    _1130.directional_penumbra_shadow_kernel[17] = scene_data_block.data.directional_penumbra_shadow_kernel[17];
    _1130.directional_penumbra_shadow_kernel[18] = scene_data_block.data.directional_penumbra_shadow_kernel[18];
    _1130.directional_penumbra_shadow_kernel[19] = scene_data_block.data.directional_penumbra_shadow_kernel[19];
    _1130.directional_penumbra_shadow_kernel[20] = scene_data_block.data.directional_penumbra_shadow_kernel[20];
    _1130.directional_penumbra_shadow_kernel[21] = scene_data_block.data.directional_penumbra_shadow_kernel[21];
    _1130.directional_penumbra_shadow_kernel[22] = scene_data_block.data.directional_penumbra_shadow_kernel[22];
    _1130.directional_penumbra_shadow_kernel[23] = scene_data_block.data.directional_penumbra_shadow_kernel[23];
    _1130.directional_penumbra_shadow_kernel[24] = scene_data_block.data.directional_penumbra_shadow_kernel[24];
    _1130.directional_penumbra_shadow_kernel[25] = scene_data_block.data.directional_penumbra_shadow_kernel[25];
    _1130.directional_penumbra_shadow_kernel[26] = scene_data_block.data.directional_penumbra_shadow_kernel[26];
    _1130.directional_penumbra_shadow_kernel[27] = scene_data_block.data.directional_penumbra_shadow_kernel[27];
    _1130.directional_penumbra_shadow_kernel[28] = scene_data_block.data.directional_penumbra_shadow_kernel[28];
    _1130.directional_penumbra_shadow_kernel[29] = scene_data_block.data.directional_penumbra_shadow_kernel[29];
    _1130.directional_penumbra_shadow_kernel[30] = scene_data_block.data.directional_penumbra_shadow_kernel[30];
    _1130.directional_penumbra_shadow_kernel[31] = scene_data_block.data.directional_penumbra_shadow_kernel[31];
    _1130.directional_soft_shadow_kernel[0] = scene_data_block.data.directional_soft_shadow_kernel[0];
    _1130.directional_soft_shadow_kernel[1] = scene_data_block.data.directional_soft_shadow_kernel[1];
    _1130.directional_soft_shadow_kernel[2] = scene_data_block.data.directional_soft_shadow_kernel[2];
    _1130.directional_soft_shadow_kernel[3] = scene_data_block.data.directional_soft_shadow_kernel[3];
    _1130.directional_soft_shadow_kernel[4] = scene_data_block.data.directional_soft_shadow_kernel[4];
    _1130.directional_soft_shadow_kernel[5] = scene_data_block.data.directional_soft_shadow_kernel[5];
    _1130.directional_soft_shadow_kernel[6] = scene_data_block.data.directional_soft_shadow_kernel[6];
    _1130.directional_soft_shadow_kernel[7] = scene_data_block.data.directional_soft_shadow_kernel[7];
    _1130.directional_soft_shadow_kernel[8] = scene_data_block.data.directional_soft_shadow_kernel[8];
    _1130.directional_soft_shadow_kernel[9] = scene_data_block.data.directional_soft_shadow_kernel[9];
    _1130.directional_soft_shadow_kernel[10] = scene_data_block.data.directional_soft_shadow_kernel[10];
    _1130.directional_soft_shadow_kernel[11] = scene_data_block.data.directional_soft_shadow_kernel[11];
    _1130.directional_soft_shadow_kernel[12] = scene_data_block.data.directional_soft_shadow_kernel[12];
    _1130.directional_soft_shadow_kernel[13] = scene_data_block.data.directional_soft_shadow_kernel[13];
    _1130.directional_soft_shadow_kernel[14] = scene_data_block.data.directional_soft_shadow_kernel[14];
    _1130.directional_soft_shadow_kernel[15] = scene_data_block.data.directional_soft_shadow_kernel[15];
    _1130.directional_soft_shadow_kernel[16] = scene_data_block.data.directional_soft_shadow_kernel[16];
    _1130.directional_soft_shadow_kernel[17] = scene_data_block.data.directional_soft_shadow_kernel[17];
    _1130.directional_soft_shadow_kernel[18] = scene_data_block.data.directional_soft_shadow_kernel[18];
    _1130.directional_soft_shadow_kernel[19] = scene_data_block.data.directional_soft_shadow_kernel[19];
    _1130.directional_soft_shadow_kernel[20] = scene_data_block.data.directional_soft_shadow_kernel[20];
    _1130.directional_soft_shadow_kernel[21] = scene_data_block.data.directional_soft_shadow_kernel[21];
    _1130.directional_soft_shadow_kernel[22] = scene_data_block.data.directional_soft_shadow_kernel[22];
    _1130.directional_soft_shadow_kernel[23] = scene_data_block.data.directional_soft_shadow_kernel[23];
    _1130.directional_soft_shadow_kernel[24] = scene_data_block.data.directional_soft_shadow_kernel[24];
    _1130.directional_soft_shadow_kernel[25] = scene_data_block.data.directional_soft_shadow_kernel[25];
    _1130.directional_soft_shadow_kernel[26] = scene_data_block.data.directional_soft_shadow_kernel[26];
    _1130.directional_soft_shadow_kernel[27] = scene_data_block.data.directional_soft_shadow_kernel[27];
    _1130.directional_soft_shadow_kernel[28] = scene_data_block.data.directional_soft_shadow_kernel[28];
    _1130.directional_soft_shadow_kernel[29] = scene_data_block.data.directional_soft_shadow_kernel[29];
    _1130.directional_soft_shadow_kernel[30] = scene_data_block.data.directional_soft_shadow_kernel[30];
    _1130.directional_soft_shadow_kernel[31] = scene_data_block.data.directional_soft_shadow_kernel[31];
    _1130.penumbra_shadow_kernel[0] = scene_data_block.data.penumbra_shadow_kernel[0];
    _1130.penumbra_shadow_kernel[1] = scene_data_block.data.penumbra_shadow_kernel[1];
    _1130.penumbra_shadow_kernel[2] = scene_data_block.data.penumbra_shadow_kernel[2];
    _1130.penumbra_shadow_kernel[3] = scene_data_block.data.penumbra_shadow_kernel[3];
    _1130.penumbra_shadow_kernel[4] = scene_data_block.data.penumbra_shadow_kernel[4];
    _1130.penumbra_shadow_kernel[5] = scene_data_block.data.penumbra_shadow_kernel[5];
    _1130.penumbra_shadow_kernel[6] = scene_data_block.data.penumbra_shadow_kernel[6];
    _1130.penumbra_shadow_kernel[7] = scene_data_block.data.penumbra_shadow_kernel[7];
    _1130.penumbra_shadow_kernel[8] = scene_data_block.data.penumbra_shadow_kernel[8];
    _1130.penumbra_shadow_kernel[9] = scene_data_block.data.penumbra_shadow_kernel[9];
    _1130.penumbra_shadow_kernel[10] = scene_data_block.data.penumbra_shadow_kernel[10];
    _1130.penumbra_shadow_kernel[11] = scene_data_block.data.penumbra_shadow_kernel[11];
    _1130.penumbra_shadow_kernel[12] = scene_data_block.data.penumbra_shadow_kernel[12];
    _1130.penumbra_shadow_kernel[13] = scene_data_block.data.penumbra_shadow_kernel[13];
    _1130.penumbra_shadow_kernel[14] = scene_data_block.data.penumbra_shadow_kernel[14];
    _1130.penumbra_shadow_kernel[15] = scene_data_block.data.penumbra_shadow_kernel[15];
    _1130.penumbra_shadow_kernel[16] = scene_data_block.data.penumbra_shadow_kernel[16];
    _1130.penumbra_shadow_kernel[17] = scene_data_block.data.penumbra_shadow_kernel[17];
    _1130.penumbra_shadow_kernel[18] = scene_data_block.data.penumbra_shadow_kernel[18];
    _1130.penumbra_shadow_kernel[19] = scene_data_block.data.penumbra_shadow_kernel[19];
    _1130.penumbra_shadow_kernel[20] = scene_data_block.data.penumbra_shadow_kernel[20];
    _1130.penumbra_shadow_kernel[21] = scene_data_block.data.penumbra_shadow_kernel[21];
    _1130.penumbra_shadow_kernel[22] = scene_data_block.data.penumbra_shadow_kernel[22];
    _1130.penumbra_shadow_kernel[23] = scene_data_block.data.penumbra_shadow_kernel[23];
    _1130.penumbra_shadow_kernel[24] = scene_data_block.data.penumbra_shadow_kernel[24];
    _1130.penumbra_shadow_kernel[25] = scene_data_block.data.penumbra_shadow_kernel[25];
    _1130.penumbra_shadow_kernel[26] = scene_data_block.data.penumbra_shadow_kernel[26];
    _1130.penumbra_shadow_kernel[27] = scene_data_block.data.penumbra_shadow_kernel[27];
    _1130.penumbra_shadow_kernel[28] = scene_data_block.data.penumbra_shadow_kernel[28];
    _1130.penumbra_shadow_kernel[29] = scene_data_block.data.penumbra_shadow_kernel[29];
    _1130.penumbra_shadow_kernel[30] = scene_data_block.data.penumbra_shadow_kernel[30];
    _1130.penumbra_shadow_kernel[31] = scene_data_block.data.penumbra_shadow_kernel[31];
    _1130.soft_shadow_kernel[0] = scene_data_block.data.soft_shadow_kernel[0];
    _1130.soft_shadow_kernel[1] = scene_data_block.data.soft_shadow_kernel[1];
    _1130.soft_shadow_kernel[2] = scene_data_block.data.soft_shadow_kernel[2];
    _1130.soft_shadow_kernel[3] = scene_data_block.data.soft_shadow_kernel[3];
    _1130.soft_shadow_kernel[4] = scene_data_block.data.soft_shadow_kernel[4];
    _1130.soft_shadow_kernel[5] = scene_data_block.data.soft_shadow_kernel[5];
    _1130.soft_shadow_kernel[6] = scene_data_block.data.soft_shadow_kernel[6];
    _1130.soft_shadow_kernel[7] = scene_data_block.data.soft_shadow_kernel[7];
    _1130.soft_shadow_kernel[8] = scene_data_block.data.soft_shadow_kernel[8];
    _1130.soft_shadow_kernel[9] = scene_data_block.data.soft_shadow_kernel[9];
    _1130.soft_shadow_kernel[10] = scene_data_block.data.soft_shadow_kernel[10];
    _1130.soft_shadow_kernel[11] = scene_data_block.data.soft_shadow_kernel[11];
    _1130.soft_shadow_kernel[12] = scene_data_block.data.soft_shadow_kernel[12];
    _1130.soft_shadow_kernel[13] = scene_data_block.data.soft_shadow_kernel[13];
    _1130.soft_shadow_kernel[14] = scene_data_block.data.soft_shadow_kernel[14];
    _1130.soft_shadow_kernel[15] = scene_data_block.data.soft_shadow_kernel[15];
    _1130.soft_shadow_kernel[16] = scene_data_block.data.soft_shadow_kernel[16];
    _1130.soft_shadow_kernel[17] = scene_data_block.data.soft_shadow_kernel[17];
    _1130.soft_shadow_kernel[18] = scene_data_block.data.soft_shadow_kernel[18];
    _1130.soft_shadow_kernel[19] = scene_data_block.data.soft_shadow_kernel[19];
    _1130.soft_shadow_kernel[20] = scene_data_block.data.soft_shadow_kernel[20];
    _1130.soft_shadow_kernel[21] = scene_data_block.data.soft_shadow_kernel[21];
    _1130.soft_shadow_kernel[22] = scene_data_block.data.soft_shadow_kernel[22];
    _1130.soft_shadow_kernel[23] = scene_data_block.data.soft_shadow_kernel[23];
    _1130.soft_shadow_kernel[24] = scene_data_block.data.soft_shadow_kernel[24];
    _1130.soft_shadow_kernel[25] = scene_data_block.data.soft_shadow_kernel[25];
    _1130.soft_shadow_kernel[26] = scene_data_block.data.soft_shadow_kernel[26];
    _1130.soft_shadow_kernel[27] = scene_data_block.data.soft_shadow_kernel[27];
    _1130.soft_shadow_kernel[28] = scene_data_block.data.soft_shadow_kernel[28];
    _1130.soft_shadow_kernel[29] = scene_data_block.data.soft_shadow_kernel[29];
    _1130.soft_shadow_kernel[30] = scene_data_block.data.soft_shadow_kernel[30];
    _1130.soft_shadow_kernel[31] = scene_data_block.data.soft_shadow_kernel[31];
    _1130.shadow_atlas_pixel_size = scene_data_block.data.shadow_atlas_pixel_size;
    _1130.directional_shadow_pixel_size = scene_data_block.data.directional_shadow_pixel_size;
    _1130.radiance_pixel_size = scene_data_block.data.radiance_pixel_size;
    _1130.radiance_border_size = scene_data_block.data.radiance_border_size;
    _1130.reflection_atlas_border_size = scene_data_block.data.reflection_atlas_border_size;
    _1130.directional_light_count = scene_data_block.data.directional_light_count;
    _1130.dual_paraboloid_side = scene_data_block.data.dual_paraboloid_side;
    _1130.z_far = scene_data_block.data.z_far;
    _1130.z_near = scene_data_block.data.z_near;
    _1130.roughness_limiter_amount = scene_data_block.data.roughness_limiter_amount;
    _1130.roughness_limiter_limit = scene_data_block.data.roughness_limiter_limit;
    _1130.opaque_prepass_threshold = scene_data_block.data.opaque_prepass_threshold;
    _1130.flags = scene_data_block.data.flags;
    _1130.radiance_inverse_xform = scene_data_block.data.radiance_inverse_xform;
    _1130.ambient_light_color_energy = scene_data_block.data.ambient_light_color_energy;
    _1130.ambient_color_sky_mix = scene_data_block.data.ambient_color_sky_mix;
    _1130.fog_density = scene_data_block.data.fog_density;
    _1130.fog_height = scene_data_block.data.fog_height;
    _1130.fog_height_density = scene_data_block.data.fog_height_density;
    _1130.fog_depth_curve = scene_data_block.data.fog_depth_curve;
    _1130.fog_depth_begin = scene_data_block.data.fog_depth_begin;
    _1130.fog_depth_end = scene_data_block.data.fog_depth_end;
    _1130.fog_sun_scatter = scene_data_block.data.fog_sun_scatter;
    _1130.fog_light_color = float3(scene_data_block.data.fog_light_color);
    _1130.fog_aerial_perspective = scene_data_block.data.fog_aerial_perspective;
    _1130.time = scene_data_block.data.time;
    _1130.taa_frame_count = scene_data_block.data.taa_frame_count;
    _1130.taa_jitter = scene_data_block.data.taa_jitter;
    _1130.emissive_exposure_normalization = scene_data_block.data.emissive_exposure_normalization;
    _1130.IBL_exposure_normalization = scene_data_block.data.IBL_exposure_normalization;
    _1130.camera_visible_layers = scene_data_block.data.camera_visible_layers;
    _1130.pass_alpha_multiplier = scene_data_block.data.pass_alpha_multiplier;
    _1130.fog_sky_affect = scene_data_block.data.fog_sky_affect;
    _1130.frame_number = scene_data_block.data.frame_number;
    _1130.fog_height_falloff = scene_data_block.data.fog_height_falloff;
    _1130.fog_height_start = scene_data_block.data.fog_height_start;
    _1130.shadow_texel = scene_data_block.data.shadow_texel;
    _1130.volumetric_fog_inv_length = scene_data_block.data.volumetric_fog_inv_length;
    _1130.volumetric_fog_detail_spread = scene_data_block.data.volumetric_fog_detail_spread;
    _1130.volumetric_fog_sampling = scene_data_block.data.volumetric_fog_sampling;
    _1130.buffer_uv_scale_x = scene_data_block.data.buffer_uv_scale_x;
    _1130.buffer_uv_scale_y = scene_data_block.data.buffer_uv_scale_y;
    _1130.ssao_light_affect = scene_data_block.data.ssao_light_affect;
    _1130.ssao_ao_affect = scene_data_block.data.ssao_ao_affect;
    _1130.dice_spacing_per_metre = scene_data_block.data.dice_spacing_per_metre;
    _1130.dice_spacing = scene_data_block.data.dice_spacing;
    _1130.dice_fade_scale = scene_data_block.data.dice_fade_scale;
    _1130.dice_fade_bias = scene_data_block.data.dice_fade_bias;
    _1130.dice_pixel_per_metre = scene_data_block.data.dice_pixel_per_metre;
    _1130.dice_pixel = scene_data_block.data.dice_pixel;
    _1130.dice_off_view_scale = scene_data_block.data.dice_off_view_scale;
    _1130.thin_caster_push = scene_data_block.data.thin_caster_push;
    _1130.dice_view_sides = scene_data_block.data.dice_view_sides;
    SceneData param_27 = _1130;
    float3x4 param_28 = instances.data[instance_index].transform;
    float4 param_29;
    vertex_shader(param_23, param_24, param_25, param_26, param_27, param_28, param_29, global_shadow_texel, draw_call, vertex_assembly_part, vertex_assembly_scale, assembly_parts, instances, vertex_instance_index, transforms, uv_interp, uv_attrib, uv2_interp, uv2_attrib, global_previous_vertex, material, vertex_interp, normal_interp, gl_Position);
    screen_position = param_29;
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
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
    vertex_stage_main(global_previous_frame, global_shadow_texel, draw_call, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet2.assembly_parts), (*spvDescriptorSet1.instances), vertex_instance_index, (*spvDescriptorSet2.transforms), out.uv_interp, in.uv_attrib, out.uv2_interp, in.uv2_attrib, global_previous_vertex, (*spvDescriptorSet3.material), out.vertex_interp, out.normal_interp, out.gl_Position, gl_InstanceIndex, (*spvDescriptorSet1.cull_lists), vertex_record_fade, out.instance_index_interp, in.vertex_angle_attrib, in.axis_tangent_attrib, in.previous_vertex_attrib, in.previous_normal_attrib, global_time, (*spvDescriptorSet1.scene_data_block), out.prev_screen_position, global_prev_time, out.screen_position);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

