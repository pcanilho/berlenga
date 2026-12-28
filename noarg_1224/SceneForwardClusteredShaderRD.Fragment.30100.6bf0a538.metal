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
    float3 position;
    float inv_radius;
    float3 direction;
    float size;
    float3 color;
    float attenuation;
    float3 area_width;
    float cone_attenuation;
    float3 area_height;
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
    float3 box_extents;
    float index;
    float3 box_offset;
    uint mask;
    float3 ambient;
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
    float3 direction;
    float energy;
    float3 color;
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
    float3 inv_extents;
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
    float3 normal;
    float normal_fade;
};

struct Decals
{
    DecalData data[1];
};

struct SDFVoxelGICascadeData
{
    float3 position;
    float to_probe;
    int3 probe_world_offset;
    float to_cell;
    float3 pad;
    float exposure_normalization;
};

struct SDFGI
{
    float3 grid_size;
    uint max_cascades;
    uint use_occlusion;
    int probe_axis_size;
    float probe_to_uvw;
    float normal_bias;
    float3 lightprobe_tex_pixel_size;
    float energy;
    float3 lightprobe_uv_offset;
    float y_mult;
    float3 occlusion_clamp;
    uint pad3;
    float3 occlusion_renormalize;
    uint pad4;
    float3 cascade_probe_size;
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

struct ClusterBuffer
{
    uint data[1];
};

struct VoxelGIData
{
    float4x4 xform;
    float3 bounds;
    float dynamic_range;
    float bias0;
    float normal_bias;
    uint blend_ambient;
    uint mipmaps;
    float3 pad;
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

constant spvUnsafeArray<float, 16> _221 = spvUnsafeArray<float, 16>({ 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 });

struct main0_in
{
    float3 vertex_interp [[user(locn0)]];
    float2 uv_interp [[user(locn3)]];
    float dp_clip [[user(locn9)]];
    uint instance_index_interp [[user(locn10)]];
};

static inline __attribute__((always_inline))
bool prepass_cut_done()
{
    return false;
}

static inline __attribute__((always_inline))
uint sc_packed_1()
{
    return pso_sc_packed_1;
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
    bool _127;
    if (!false)
    {
        _127 = !(!sc_camera_cutout_off());
    }
    else
    {
        _127 = false;
    }
    if (_127)
    {
        return false;
    }
    float3 m_target = global_shader_uniforms.data[material.m_camera_cutout].xyz;
    float3 _155;
    if (m_p_projection[3].w == 1.0)
    {
        _155 = -m_p_inv_view[2].xyz;
    }
    else
    {
        _155 = fast::normalize(m_target - m_p_inv_view[3].xyz);
    }
    float3 m_axis = _155;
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
    return m_w > ((_221[(m_b.y * 4) + m_b.x] + 0.5) / 16.0);
}

static inline __attribute__((always_inline))
void fragment_shader(thread const SceneData& scene_data, thread float& global_shadow_texel, const device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, thread uint& instance_index_interp, thread float4& gl_FragCoord, thread float3& vertex_interp, const device InstanceDataBuffer& __restrict instances, thread float2& uv_interp, constant ImplementationDataBlock& implementation_data_block, constant SceneDataBlock& scene_data_block, texture2d<float> m_texture_albedo, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_texture_metallic, texture2d<float> m_texture_roughness)
{
    global_shadow_texel = scene_data.shadow_texel;
    uint instance_index = instance_index_interp & 16777215u;
    uint record_fade = instance_index_interp >> 24u;
    bool _258 = record_fade != 0u;
    bool _263;
    if (_258)
    {
        _263 = !prepass_cut_done();
    }
    else
    {
        _263 = _258;
    }
    if (_263)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _292;
        if ((record_fade & 128u) != 0u)
        {
            _292 = threshold >= share;
        }
        else
        {
            _292 = threshold < share;
        }
        if (_292)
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
    bool _594 = !((scene_data_block.data.flags & 128u) != 0u);
    bool _602;
    if (_594)
    {
        _602 = ((device float*)&global_shader_uniforms.data[material.m_camera_cutout])[3u] > 0.0;
    }
    else
    {
        _602 = _594;
    }
    bool _623;
    if (_602)
    {
        float3 param = (inv_view_matrix * float4(vertex0, 1.0)).xyz;
        float4x4 param_1 = inv_view_matrix;
        float4x4 param_2 = scene_data.projection_matrix;
        float2 param_3 = gl_FragCoord.xy;
        _623 = m_camera_cutout_discard(param, param_1, param_2, param_3, global_shader_uniforms, material);
    }
    else
    {
        _623 = _602;
    }
    if (_623)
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

fragment void main0(main0_in in [[stage_in]], constant MaterialUniforms& material [[buffer(0)]], constant SceneDataBlock& scene_data_block [[buffer(1)]], const device InstanceDataBuffer& __restrict instances [[buffer(3)]], constant ImplementationDataBlock& implementation_data_block [[buffer(7)]], const device GlobalShaderUniformData& __restrict global_shader_uniforms [[buffer(8)]], texture2d<float> m_texture_albedo [[texture(61)]], texture2d<float> m_texture_metallic [[texture(62)]], texture2d<float> m_texture_roughness [[texture(63)]], sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[sampler(15)]], float4 gl_FragCoord [[position]])
{
    float global_shadow_texel = 0.0;
    bool peel_layer_seen = false;
    float positional_shadow_offset = 0.0;
    if (in.dp_clip > 0.0)
    {
        discard_fragment();
    }
    bool peel_dropped = false;
    if ((scene_data_block.data.flags & 22528u) != 0u)
    {
        discard_fragment();
    }
    SceneData _723;
    _723.projection_matrix = scene_data_block.data.projection_matrix;
    _723.inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
    _723.inv_view_matrix = scene_data_block.data.inv_view_matrix;
    _723.view_matrix = scene_data_block.data.view_matrix;
    _723.projection_matrix_view[0] = scene_data_block.data.projection_matrix_view[0];
    _723.projection_matrix_view[1] = scene_data_block.data.projection_matrix_view[1];
    _723.inv_projection_matrix_view[0] = scene_data_block.data.inv_projection_matrix_view[0];
    _723.inv_projection_matrix_view[1] = scene_data_block.data.inv_projection_matrix_view[1];
    _723.eye_offset[0] = scene_data_block.data.eye_offset[0];
    _723.eye_offset[1] = scene_data_block.data.eye_offset[1];
    _723.main_cam_inv_view_matrix = scene_data_block.data.main_cam_inv_view_matrix;
    _723.viewport_size = scene_data_block.data.viewport_size;
    _723.screen_pixel_size = scene_data_block.data.screen_pixel_size;
    _723.directional_penumbra_shadow_kernel[0] = scene_data_block.data.directional_penumbra_shadow_kernel[0];
    _723.directional_penumbra_shadow_kernel[1] = scene_data_block.data.directional_penumbra_shadow_kernel[1];
    _723.directional_penumbra_shadow_kernel[2] = scene_data_block.data.directional_penumbra_shadow_kernel[2];
    _723.directional_penumbra_shadow_kernel[3] = scene_data_block.data.directional_penumbra_shadow_kernel[3];
    _723.directional_penumbra_shadow_kernel[4] = scene_data_block.data.directional_penumbra_shadow_kernel[4];
    _723.directional_penumbra_shadow_kernel[5] = scene_data_block.data.directional_penumbra_shadow_kernel[5];
    _723.directional_penumbra_shadow_kernel[6] = scene_data_block.data.directional_penumbra_shadow_kernel[6];
    _723.directional_penumbra_shadow_kernel[7] = scene_data_block.data.directional_penumbra_shadow_kernel[7];
    _723.directional_penumbra_shadow_kernel[8] = scene_data_block.data.directional_penumbra_shadow_kernel[8];
    _723.directional_penumbra_shadow_kernel[9] = scene_data_block.data.directional_penumbra_shadow_kernel[9];
    _723.directional_penumbra_shadow_kernel[10] = scene_data_block.data.directional_penumbra_shadow_kernel[10];
    _723.directional_penumbra_shadow_kernel[11] = scene_data_block.data.directional_penumbra_shadow_kernel[11];
    _723.directional_penumbra_shadow_kernel[12] = scene_data_block.data.directional_penumbra_shadow_kernel[12];
    _723.directional_penumbra_shadow_kernel[13] = scene_data_block.data.directional_penumbra_shadow_kernel[13];
    _723.directional_penumbra_shadow_kernel[14] = scene_data_block.data.directional_penumbra_shadow_kernel[14];
    _723.directional_penumbra_shadow_kernel[15] = scene_data_block.data.directional_penumbra_shadow_kernel[15];
    _723.directional_penumbra_shadow_kernel[16] = scene_data_block.data.directional_penumbra_shadow_kernel[16];
    _723.directional_penumbra_shadow_kernel[17] = scene_data_block.data.directional_penumbra_shadow_kernel[17];
    _723.directional_penumbra_shadow_kernel[18] = scene_data_block.data.directional_penumbra_shadow_kernel[18];
    _723.directional_penumbra_shadow_kernel[19] = scene_data_block.data.directional_penumbra_shadow_kernel[19];
    _723.directional_penumbra_shadow_kernel[20] = scene_data_block.data.directional_penumbra_shadow_kernel[20];
    _723.directional_penumbra_shadow_kernel[21] = scene_data_block.data.directional_penumbra_shadow_kernel[21];
    _723.directional_penumbra_shadow_kernel[22] = scene_data_block.data.directional_penumbra_shadow_kernel[22];
    _723.directional_penumbra_shadow_kernel[23] = scene_data_block.data.directional_penumbra_shadow_kernel[23];
    _723.directional_penumbra_shadow_kernel[24] = scene_data_block.data.directional_penumbra_shadow_kernel[24];
    _723.directional_penumbra_shadow_kernel[25] = scene_data_block.data.directional_penumbra_shadow_kernel[25];
    _723.directional_penumbra_shadow_kernel[26] = scene_data_block.data.directional_penumbra_shadow_kernel[26];
    _723.directional_penumbra_shadow_kernel[27] = scene_data_block.data.directional_penumbra_shadow_kernel[27];
    _723.directional_penumbra_shadow_kernel[28] = scene_data_block.data.directional_penumbra_shadow_kernel[28];
    _723.directional_penumbra_shadow_kernel[29] = scene_data_block.data.directional_penumbra_shadow_kernel[29];
    _723.directional_penumbra_shadow_kernel[30] = scene_data_block.data.directional_penumbra_shadow_kernel[30];
    _723.directional_penumbra_shadow_kernel[31] = scene_data_block.data.directional_penumbra_shadow_kernel[31];
    _723.directional_soft_shadow_kernel[0] = scene_data_block.data.directional_soft_shadow_kernel[0];
    _723.directional_soft_shadow_kernel[1] = scene_data_block.data.directional_soft_shadow_kernel[1];
    _723.directional_soft_shadow_kernel[2] = scene_data_block.data.directional_soft_shadow_kernel[2];
    _723.directional_soft_shadow_kernel[3] = scene_data_block.data.directional_soft_shadow_kernel[3];
    _723.directional_soft_shadow_kernel[4] = scene_data_block.data.directional_soft_shadow_kernel[4];
    _723.directional_soft_shadow_kernel[5] = scene_data_block.data.directional_soft_shadow_kernel[5];
    _723.directional_soft_shadow_kernel[6] = scene_data_block.data.directional_soft_shadow_kernel[6];
    _723.directional_soft_shadow_kernel[7] = scene_data_block.data.directional_soft_shadow_kernel[7];
    _723.directional_soft_shadow_kernel[8] = scene_data_block.data.directional_soft_shadow_kernel[8];
    _723.directional_soft_shadow_kernel[9] = scene_data_block.data.directional_soft_shadow_kernel[9];
    _723.directional_soft_shadow_kernel[10] = scene_data_block.data.directional_soft_shadow_kernel[10];
    _723.directional_soft_shadow_kernel[11] = scene_data_block.data.directional_soft_shadow_kernel[11];
    _723.directional_soft_shadow_kernel[12] = scene_data_block.data.directional_soft_shadow_kernel[12];
    _723.directional_soft_shadow_kernel[13] = scene_data_block.data.directional_soft_shadow_kernel[13];
    _723.directional_soft_shadow_kernel[14] = scene_data_block.data.directional_soft_shadow_kernel[14];
    _723.directional_soft_shadow_kernel[15] = scene_data_block.data.directional_soft_shadow_kernel[15];
    _723.directional_soft_shadow_kernel[16] = scene_data_block.data.directional_soft_shadow_kernel[16];
    _723.directional_soft_shadow_kernel[17] = scene_data_block.data.directional_soft_shadow_kernel[17];
    _723.directional_soft_shadow_kernel[18] = scene_data_block.data.directional_soft_shadow_kernel[18];
    _723.directional_soft_shadow_kernel[19] = scene_data_block.data.directional_soft_shadow_kernel[19];
    _723.directional_soft_shadow_kernel[20] = scene_data_block.data.directional_soft_shadow_kernel[20];
    _723.directional_soft_shadow_kernel[21] = scene_data_block.data.directional_soft_shadow_kernel[21];
    _723.directional_soft_shadow_kernel[22] = scene_data_block.data.directional_soft_shadow_kernel[22];
    _723.directional_soft_shadow_kernel[23] = scene_data_block.data.directional_soft_shadow_kernel[23];
    _723.directional_soft_shadow_kernel[24] = scene_data_block.data.directional_soft_shadow_kernel[24];
    _723.directional_soft_shadow_kernel[25] = scene_data_block.data.directional_soft_shadow_kernel[25];
    _723.directional_soft_shadow_kernel[26] = scene_data_block.data.directional_soft_shadow_kernel[26];
    _723.directional_soft_shadow_kernel[27] = scene_data_block.data.directional_soft_shadow_kernel[27];
    _723.directional_soft_shadow_kernel[28] = scene_data_block.data.directional_soft_shadow_kernel[28];
    _723.directional_soft_shadow_kernel[29] = scene_data_block.data.directional_soft_shadow_kernel[29];
    _723.directional_soft_shadow_kernel[30] = scene_data_block.data.directional_soft_shadow_kernel[30];
    _723.directional_soft_shadow_kernel[31] = scene_data_block.data.directional_soft_shadow_kernel[31];
    _723.penumbra_shadow_kernel[0] = scene_data_block.data.penumbra_shadow_kernel[0];
    _723.penumbra_shadow_kernel[1] = scene_data_block.data.penumbra_shadow_kernel[1];
    _723.penumbra_shadow_kernel[2] = scene_data_block.data.penumbra_shadow_kernel[2];
    _723.penumbra_shadow_kernel[3] = scene_data_block.data.penumbra_shadow_kernel[3];
    _723.penumbra_shadow_kernel[4] = scene_data_block.data.penumbra_shadow_kernel[4];
    _723.penumbra_shadow_kernel[5] = scene_data_block.data.penumbra_shadow_kernel[5];
    _723.penumbra_shadow_kernel[6] = scene_data_block.data.penumbra_shadow_kernel[6];
    _723.penumbra_shadow_kernel[7] = scene_data_block.data.penumbra_shadow_kernel[7];
    _723.penumbra_shadow_kernel[8] = scene_data_block.data.penumbra_shadow_kernel[8];
    _723.penumbra_shadow_kernel[9] = scene_data_block.data.penumbra_shadow_kernel[9];
    _723.penumbra_shadow_kernel[10] = scene_data_block.data.penumbra_shadow_kernel[10];
    _723.penumbra_shadow_kernel[11] = scene_data_block.data.penumbra_shadow_kernel[11];
    _723.penumbra_shadow_kernel[12] = scene_data_block.data.penumbra_shadow_kernel[12];
    _723.penumbra_shadow_kernel[13] = scene_data_block.data.penumbra_shadow_kernel[13];
    _723.penumbra_shadow_kernel[14] = scene_data_block.data.penumbra_shadow_kernel[14];
    _723.penumbra_shadow_kernel[15] = scene_data_block.data.penumbra_shadow_kernel[15];
    _723.penumbra_shadow_kernel[16] = scene_data_block.data.penumbra_shadow_kernel[16];
    _723.penumbra_shadow_kernel[17] = scene_data_block.data.penumbra_shadow_kernel[17];
    _723.penumbra_shadow_kernel[18] = scene_data_block.data.penumbra_shadow_kernel[18];
    _723.penumbra_shadow_kernel[19] = scene_data_block.data.penumbra_shadow_kernel[19];
    _723.penumbra_shadow_kernel[20] = scene_data_block.data.penumbra_shadow_kernel[20];
    _723.penumbra_shadow_kernel[21] = scene_data_block.data.penumbra_shadow_kernel[21];
    _723.penumbra_shadow_kernel[22] = scene_data_block.data.penumbra_shadow_kernel[22];
    _723.penumbra_shadow_kernel[23] = scene_data_block.data.penumbra_shadow_kernel[23];
    _723.penumbra_shadow_kernel[24] = scene_data_block.data.penumbra_shadow_kernel[24];
    _723.penumbra_shadow_kernel[25] = scene_data_block.data.penumbra_shadow_kernel[25];
    _723.penumbra_shadow_kernel[26] = scene_data_block.data.penumbra_shadow_kernel[26];
    _723.penumbra_shadow_kernel[27] = scene_data_block.data.penumbra_shadow_kernel[27];
    _723.penumbra_shadow_kernel[28] = scene_data_block.data.penumbra_shadow_kernel[28];
    _723.penumbra_shadow_kernel[29] = scene_data_block.data.penumbra_shadow_kernel[29];
    _723.penumbra_shadow_kernel[30] = scene_data_block.data.penumbra_shadow_kernel[30];
    _723.penumbra_shadow_kernel[31] = scene_data_block.data.penumbra_shadow_kernel[31];
    _723.soft_shadow_kernel[0] = scene_data_block.data.soft_shadow_kernel[0];
    _723.soft_shadow_kernel[1] = scene_data_block.data.soft_shadow_kernel[1];
    _723.soft_shadow_kernel[2] = scene_data_block.data.soft_shadow_kernel[2];
    _723.soft_shadow_kernel[3] = scene_data_block.data.soft_shadow_kernel[3];
    _723.soft_shadow_kernel[4] = scene_data_block.data.soft_shadow_kernel[4];
    _723.soft_shadow_kernel[5] = scene_data_block.data.soft_shadow_kernel[5];
    _723.soft_shadow_kernel[6] = scene_data_block.data.soft_shadow_kernel[6];
    _723.soft_shadow_kernel[7] = scene_data_block.data.soft_shadow_kernel[7];
    _723.soft_shadow_kernel[8] = scene_data_block.data.soft_shadow_kernel[8];
    _723.soft_shadow_kernel[9] = scene_data_block.data.soft_shadow_kernel[9];
    _723.soft_shadow_kernel[10] = scene_data_block.data.soft_shadow_kernel[10];
    _723.soft_shadow_kernel[11] = scene_data_block.data.soft_shadow_kernel[11];
    _723.soft_shadow_kernel[12] = scene_data_block.data.soft_shadow_kernel[12];
    _723.soft_shadow_kernel[13] = scene_data_block.data.soft_shadow_kernel[13];
    _723.soft_shadow_kernel[14] = scene_data_block.data.soft_shadow_kernel[14];
    _723.soft_shadow_kernel[15] = scene_data_block.data.soft_shadow_kernel[15];
    _723.soft_shadow_kernel[16] = scene_data_block.data.soft_shadow_kernel[16];
    _723.soft_shadow_kernel[17] = scene_data_block.data.soft_shadow_kernel[17];
    _723.soft_shadow_kernel[18] = scene_data_block.data.soft_shadow_kernel[18];
    _723.soft_shadow_kernel[19] = scene_data_block.data.soft_shadow_kernel[19];
    _723.soft_shadow_kernel[20] = scene_data_block.data.soft_shadow_kernel[20];
    _723.soft_shadow_kernel[21] = scene_data_block.data.soft_shadow_kernel[21];
    _723.soft_shadow_kernel[22] = scene_data_block.data.soft_shadow_kernel[22];
    _723.soft_shadow_kernel[23] = scene_data_block.data.soft_shadow_kernel[23];
    _723.soft_shadow_kernel[24] = scene_data_block.data.soft_shadow_kernel[24];
    _723.soft_shadow_kernel[25] = scene_data_block.data.soft_shadow_kernel[25];
    _723.soft_shadow_kernel[26] = scene_data_block.data.soft_shadow_kernel[26];
    _723.soft_shadow_kernel[27] = scene_data_block.data.soft_shadow_kernel[27];
    _723.soft_shadow_kernel[28] = scene_data_block.data.soft_shadow_kernel[28];
    _723.soft_shadow_kernel[29] = scene_data_block.data.soft_shadow_kernel[29];
    _723.soft_shadow_kernel[30] = scene_data_block.data.soft_shadow_kernel[30];
    _723.soft_shadow_kernel[31] = scene_data_block.data.soft_shadow_kernel[31];
    _723.shadow_atlas_pixel_size = scene_data_block.data.shadow_atlas_pixel_size;
    _723.directional_shadow_pixel_size = scene_data_block.data.directional_shadow_pixel_size;
    _723.radiance_pixel_size = scene_data_block.data.radiance_pixel_size;
    _723.radiance_border_size = scene_data_block.data.radiance_border_size;
    _723.reflection_atlas_border_size = scene_data_block.data.reflection_atlas_border_size;
    _723.directional_light_count = scene_data_block.data.directional_light_count;
    _723.dual_paraboloid_side = scene_data_block.data.dual_paraboloid_side;
    _723.z_far = scene_data_block.data.z_far;
    _723.z_near = scene_data_block.data.z_near;
    _723.roughness_limiter_amount = scene_data_block.data.roughness_limiter_amount;
    _723.roughness_limiter_limit = scene_data_block.data.roughness_limiter_limit;
    _723.opaque_prepass_threshold = scene_data_block.data.opaque_prepass_threshold;
    _723.flags = scene_data_block.data.flags;
    _723.radiance_inverse_xform = scene_data_block.data.radiance_inverse_xform;
    _723.ambient_light_color_energy = scene_data_block.data.ambient_light_color_energy;
    _723.ambient_color_sky_mix = scene_data_block.data.ambient_color_sky_mix;
    _723.fog_density = scene_data_block.data.fog_density;
    _723.fog_height = scene_data_block.data.fog_height;
    _723.fog_height_density = scene_data_block.data.fog_height_density;
    _723.fog_depth_curve = scene_data_block.data.fog_depth_curve;
    _723.fog_depth_begin = scene_data_block.data.fog_depth_begin;
    _723.fog_depth_end = scene_data_block.data.fog_depth_end;
    _723.fog_sun_scatter = scene_data_block.data.fog_sun_scatter;
    _723.fog_light_color = float3(scene_data_block.data.fog_light_color);
    _723.fog_aerial_perspective = scene_data_block.data.fog_aerial_perspective;
    _723.time = scene_data_block.data.time;
    _723.taa_frame_count = scene_data_block.data.taa_frame_count;
    _723.taa_jitter = scene_data_block.data.taa_jitter;
    _723.emissive_exposure_normalization = scene_data_block.data.emissive_exposure_normalization;
    _723.IBL_exposure_normalization = scene_data_block.data.IBL_exposure_normalization;
    _723.camera_visible_layers = scene_data_block.data.camera_visible_layers;
    _723.pass_alpha_multiplier = scene_data_block.data.pass_alpha_multiplier;
    _723.fog_sky_affect = scene_data_block.data.fog_sky_affect;
    _723.frame_number = scene_data_block.data.frame_number;
    _723.fog_height_falloff = scene_data_block.data.fog_height_falloff;
    _723.fog_height_start = scene_data_block.data.fog_height_start;
    _723.shadow_texel = scene_data_block.data.shadow_texel;
    _723.volumetric_fog_inv_length = scene_data_block.data.volumetric_fog_inv_length;
    _723.volumetric_fog_detail_spread = scene_data_block.data.volumetric_fog_detail_spread;
    _723.volumetric_fog_sampling = scene_data_block.data.volumetric_fog_sampling;
    _723.buffer_uv_scale_x = scene_data_block.data.buffer_uv_scale_x;
    _723.buffer_uv_scale_y = scene_data_block.data.buffer_uv_scale_y;
    _723.ssao_light_affect = scene_data_block.data.ssao_light_affect;
    _723.ssao_ao_affect = scene_data_block.data.ssao_ao_affect;
    _723.dice_spacing_per_metre = scene_data_block.data.dice_spacing_per_metre;
    _723.dice_spacing = scene_data_block.data.dice_spacing;
    _723.dice_fade_scale = scene_data_block.data.dice_fade_scale;
    _723.dice_fade_bias = scene_data_block.data.dice_fade_bias;
    _723.dice_pixel_per_metre = scene_data_block.data.dice_pixel_per_metre;
    _723.dice_pixel = scene_data_block.data.dice_pixel;
    _723.dice_off_view_scale = scene_data_block.data.dice_off_view_scale;
    _723.thin_caster_push = scene_data_block.data.thin_caster_push;
    _723.dice_view_sides = scene_data_block.data.dice_view_sides;
    SceneData param = _723;
    fragment_shader(param, global_shadow_texel, global_shader_uniforms, material, in.instance_index_interp, gl_FragCoord, in.vertex_interp, instances, in.uv_interp, implementation_data_block, scene_data_block, m_texture_albedo, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_texture_metallic, m_texture_roughness);
    if (peel_dropped)
    {
        discard_fragment();
    }
}

