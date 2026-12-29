#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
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
    int2 dither_origin;
    int2 pad_dither;
};

struct SceneDataBlock
{
    SceneData data;
    SceneData prev_data;
};

struct MaterialUniforms
{
    int m_texture_width;
    float4 m_hair_color;
    float3 m_fibre_absorption;
    packed_float3 m_fibre_absorption_pheo;
    float m_grey_ratio;
    float m_sun_bleach;
    float m_mass_d;
    float2 m_fibre_roughness;
    float m_root_width;
    float m_tip_width;
    float m_screen_width_scale;
    float m_lod_width_scale;
    int m_slot_points;
    int m_dom_maps;
    float4 m_dom_slot[16];
    packed_float3 m_dom_layers;
    int m_dom_cells;
    float m_dom_density;
    float m_snow_cover;
    int m_dom_snow_slot;
    float m_thick_px;
    int m_card_samples;
    char _m22_pad[12];
    packed_float3 m_snow_albedo;
    float m_snow_grain;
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

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct CloudSkyDataBlock
{
    float4 rect;
    float4 info;
};

struct MaterialFeedbackBuffer
{
    uint data[1];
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
    const device MaterialFeedbackBuffer* __restrict material_feedback [[id(38)]];
    texture3d<float> volumetric_fog_texture [[id(39)]];
    texture2d_array<float> volumetric_fog_noise [[id(40)]];
    texture2d<float> ao_buffer [[id(41)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(42)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(43)]];
    const device CullLists* __restrict cull_lists [[id(44)]];
    const device PageFeedbackBuffer* __restrict page_feedback_buffer [[id(45)]];
    texture2d<float> screen_space_shadow [[id(46)]];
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
    texture2d<float> m_hair_positions [[id(1)]];
    texture2d<float> m_hair_previous_positions [[id(2)]];
    texture2d<float> m_hair_deep_shadow [[id(3)]];
    texture2d<float> m_card_data [[id(4)]];
};

struct main0_out
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    uint record_fade_interp [[user(locn10)]];
    float4 screen_position [[user(locn12)]];
    float4 prev_screen_position [[user(locn13)]];
    float4 m_dom_past [[user(locn15)]];
    float4 m_dom_trans [[user(locn16)]];
    float3 m_dom_world [[user(locn17)]];
    float2 m_hair_clump [[user(locn18)]];
    float m_hair_snow [[user(locn19)]];
    float3 m_light_tangent [[user(locn20)]];
    float m_strand_across [[user(locn21)]];
    float m_strand_drawn_px [[user(locn22)]];
    float m_strand_half_px [[user(locn23)]];
    float m_strand_seed [[user(locn24)]];
    float3 m_strand_tangent [[user(locn25)]];
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float4 custom0_attrib [[attribute(6)]];
    float4 previous_vertex_attrib [[attribute(12)]];
    float4 previous_normal_attrib [[attribute(13)]];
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
    uint _250;
    if (sc_multimesh())
    {
        _250 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _250 = 0u;
    }
    uint cull_list = _250;
    uint _276;
    if (sc_assembly())
    {
        _276 = draw_call.assembly & 16777215u;
    }
    else
    {
        _276 = 0u;
    }
    uint parts = _276;
    if (parts != 0u)
    {
        bool _291 = cull_list != 0u;
        bool _298;
        if (_291)
        {
            _298 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _298 = _291;
        }
        if (_298)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _342;
    if (cull_list != 0u)
    {
        _342 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _342 = 0u;
    }
    uint entry = _342;
    uint _357;
    if (cull_list != 0u)
    {
        _357 = entry & 16777215u;
    }
    else
    {
        _357 = record_slot;
    }
    vertex_instance_index = int(_357);
    record_fade_interp = entry >> 24u;
    float _373;
    if (cull_list != 0u)
    {
        _373 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _373 = 0.0;
    }
    global_shadow_texel = _373;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _135 = v;
    float3 _140 = v;
    float2 _142 = _140.xy + ((-sign(_135.xy)) * t);
    v.x = _142.x;
    v.y = _142.y;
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
    bool _874 = p_normal_in.z > 0.0;
    bool _881;
    if (!_874)
    {
        _881 = p_normal_in.w < 1.0;
    }
    else
    {
        _881 = _874;
    }
    float binormal_sign;
    if (_881)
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
float4 m_hair_point(thread const float& m_p_index, constant MaterialUniforms& material, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_hair_previous_positions, texture2d<float> m_hair_positions)
{
    int m_i = int(m_p_index + 0.5);
    int2 m_texel = int2(spvSMod(m_i, material.m_texture_width), m_i / material.m_texture_width);
    if (false)
    {
        float4 m_v = m_hair_previous_positions.read(uint2(m_texel), 0);
        float _798;
        if (m_v.w > 6.5)
        {
            _798 = 8.0 * floor((m_v.w + 1.5) / 8.0);
        }
        else
        {
            _798 = 0.0;
        }
        m_v.w -= _798;
        return m_v;
    }
    return m_hair_positions.read(uint2(m_texel), 0);
}

static inline __attribute__((always_inline))
float m_snow_hash(thread const float3& m_q, thread const float& m_salt)
{
    return fract(sin(dot(m_q, float3(12.98980045318603515625, 78.233001708984375, 37.71900177001953125)) + (m_salt * 17.1299991607666015625)) * 43758.546875);
}

static inline __attribute__((always_inline))
float m_dom_coverage(thread const float4& m_p_cell, thread const float& m_p_rel, constant MaterialUniforms& material)
{
    if (m_p_rel <= 0.0)
    {
        return 0.0;
    }
    else
    {
        if (m_p_rel < material.m_dom_layers[0u])
        {
            return (m_p_cell.y * m_p_rel) / material.m_dom_layers[0u];
        }
        else
        {
            if (m_p_rel < material.m_dom_layers[1u])
            {
                return mix(m_p_cell.y, m_p_cell.z, (m_p_rel - material.m_dom_layers[0u]) / (material.m_dom_layers[1u] - material.m_dom_layers[0u]));
            }
            else
            {
                if (m_p_rel < material.m_dom_layers[2u])
                {
                    return mix(m_p_cell.z, m_p_cell.w, (m_p_rel - material.m_dom_layers[1u]) / (material.m_dom_layers[2u] - material.m_dom_layers[1u]));
                }
            }
        }
    }
    return m_p_cell.w;
}

static inline __attribute__((always_inline))
void m_dom_lookup(thread const float3& m_world, thread float4& m_r_trans, thread float4& m_r_past, constant MaterialUniforms& material, texture2d<float> m_hair_deep_shadow, sampler SAMPLER_NEAREST_CLAMP)
{
    m_r_trans = float4(1.0);
    m_r_past = float4(-1.0);
    float m_absorb = 1.0;
    m_absorb = 1.0 - (0.910000026226043701171875 * dot(sqrt(material.m_hair_color.xyz), float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
    float2 m_m;
    float m_tl;
    float _757;
    for (int m_k = 0; m_k < 4; m_k++)
    {
        if (m_k >= material.m_dom_maps)
        {
            break;
        }
        float4 m_sc = material.m_dom_slot[m_k * 4];
        float4 m_su = material.m_dom_slot[(m_k * 4) + 1];
        float4 m_sv = material.m_dom_slot[(m_k * 4) + 2];
        float4 m_sl = material.m_dom_slot[(m_k * 4) + 3];
        if (m_su.w > 0.5)
        {
            float3 m_d = m_world - (m_sc.xyz + (m_sl.xyz * m_sl.w));
            float m_z = fast::max(-dot(m_d, m_sl.xyz), 9.9999997473787516355514526367188e-05);
            m_m = ((((float2(dot(m_d, m_su.xyz), dot(m_d, m_sv.xyz)) / float2(m_z * m_sv.w)) * 0.5) + float2(0.5)) * float(material.m_dom_cells)) - float2(0.5);
            m_tl = fast::max(length(m_d) - (m_sl.w - m_sc.w), 0.0);
        }
        else
        {
            float3 m_d_1 = m_world - m_sc.xyz;
            m_m = (((float2(dot(m_d_1, m_su.xyz), dot(m_d_1, m_sv.xyz)) / float2(2.0 * m_sc.w)) + float2(0.5)) * float(material.m_dom_cells)) - float2(0.5);
            m_tl = m_sc.w - dot(m_d_1, m_sl.xyz);
        }
        int2 m_c = int2(floor(m_m));
        float2 m_f = m_m - float2(m_c);
        int2 m_row = int2(0, m_k * material.m_dom_cells);
        float m_trans = 0.0;
        float m_front = 1000000000.0;
        for (int m_j = 0; m_j < 4; m_j++)
        {
            int2 m_o = int2(m_j & 1, m_j >> 1);
            int2 m_cc = clamp(m_c + m_o, int2(0), int2(material.m_dom_cells - 1)) + m_row;
            float4 m_cell = m_hair_deep_shadow.read(uint2(m_cc), 0);
            float m_opaque = m_hair_deep_shadow.read(uint2((m_cc + int2(material.m_dom_cells, 0))), 0).x;
            float m_covered = 0.0;
            if (m_cell.x < 100000000.0)
            {
                float4 param = m_cell;
                float param_1 = m_tl - m_cell.x;
                m_covered = m_dom_coverage(param, param_1, material);
                m_front = fast::min(m_front, m_cell.x);
            }
            float2 m_w = mix(float2(1.0) - m_f, m_f, float2(m_o));
            m_trans += (((m_w.x * m_w.y) * exp(((-m_absorb) * material.m_dom_density) * m_covered)) * ((m_tl > (m_opaque + 0.00999999977648258209228515625)) ? 0.0 : 1.0));
        }
        m_r_trans[m_k] = m_trans;
        if (m_front < 100000000.0)
        {
            _757 = fast::max(m_tl - m_front, 0.0);
        }
        else
        {
            _757 = -1.0;
        }
        m_r_past[m_k] = _757;
    }
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread const float3& tangent_highp, thread const float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const uint& scene_flags, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread float4& screen_position_output, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device InstanceDataBuffer& __restrict instances, constant DrawCall& draw_call, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, constant MaterialUniforms& material, texture2d<float> m_hair_deep_shadow, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_hair_previous_positions, texture2d<float> m_hair_positions, const device Transforms& __restrict transforms, const device AssemblyParts& __restrict assembly_parts, thread float& m_strand_seed, thread float4& m_dom_trans, thread float4& m_dom_past, thread float& m_strand_across, thread float& m_strand_half_px, thread float& m_strand_drawn_px, thread float3& m_strand_tangent, thread float4& custom0_attrib, thread float3& vertex_interp, thread float3& normal_interp, thread float4& gl_Position)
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
        bool _1137 = sc_assembly();
        bool _1145;
        if (_1137)
        {
            _1145 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _1145 = _1137;
        }
        if (_1145)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _1157;
        if (sc_assembly())
        {
            _1157 = draw_call.assembly & 16777215u;
        }
        else
        {
            _1157 = 0u;
        }
        if (_1157 != 0u)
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
            float4 _1248;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _1248 = assembly_parts.data[o];
            }
            else
            {
                _1248 = float4(0.0);
            }
            instance_custom = _1248;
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
    m_strand_seed = 0.0;
    m_dom_trans = float4(1.0);
    m_dom_past = float4(-1.0);
    m_strand_across = 0.0;
    m_strand_half_px = 1.0;
    m_strand_drawn_px = 1.0;
    m_strand_tangent = float3(0.0, 1.0, 0.0);
    float m_base = custom0_attrib.x;
    float m_n = fast::max(custom0_attrib.z, 2.0);
    float param = m_base;
    float4 m_root = m_hair_point(param, material, SAMPLER_NEAREST_CLAMP, m_hair_previous_positions, m_hair_positions);
    float3 m_p = m_root.xyz;
    float m_size = 0.0;
    float3 m_key = floor(m_root.xyz * 5000.0) + float3(custom0_attrib.y * 7.0);
    float3 m_up = float3(0.0, 1.0, 0.0);
    bool _1379 = material.m_snow_cover > 0.0;
    bool _1386;
    if (_1379)
    {
        _1386 = material.m_dom_snow_slot >= 0;
    }
    else
    {
        _1386 = _1379;
    }
    bool _1394;
    if (_1386)
    {
        _1394 = material.m_dom_snow_slot < material.m_dom_maps;
    }
    else
    {
        _1394 = _1386;
    }
    bool _1400;
    if (_1394)
    {
        _1400 = m_root.w >= 0.0;
    }
    else
    {
        _1400 = _1394;
    }
    bool _1407;
    if (_1400)
    {
        _1407 = m_root.w < 3.5;
    }
    else
    {
        _1407 = _1400;
    }
    if (_1407)
    {
        float3 param_1 = m_key;
        float param_2 = 1.0;
        float m_fk = (0.02999999932944774627685546875 + (0.9700000286102294921875 * m_snow_hash(param_1, param_2))) * (m_n - 1.0);
        float m_k = fast::min(floor(m_fk), m_n - 2.0);
        float param_3 = m_base + m_k;
        float4 m_a = m_hair_point(param_3, material, SAMPLER_NEAREST_CLAMP, m_hair_previous_positions, m_hair_positions);
        float param_4 = (m_base + m_k) + 1.0;
        float4 m_b = m_hair_point(param_4, material, SAMPLER_NEAREST_CLAMP, m_hair_previous_positions, m_hair_positions);
        bool _1443 = m_a.w >= 0.0;
        bool _1449;
        if (_1443)
        {
            _1449 = m_a.w < 3.5;
        }
        else
        {
            _1449 = _1443;
        }
        if (_1449)
        {
            bool _1454 = m_b.w >= 0.0;
            bool _1460;
            if (_1454)
            {
                _1460 = m_b.w < 3.5;
            }
            else
            {
                _1460 = _1454;
            }
            m_b = _1460 ? m_b : m_a;
            m_p = mix(m_a.xyz, m_b.xyz, float3(fast::clamp(m_fk - m_k, 0.0, 1.0)));
            float3 param_5 = (read_model_matrix * float4(m_p, 1.0)).xyz;
            float4 param_6;
            float4 param_7;
            m_dom_lookup(param_5, param_6, param_7, material, m_hair_deep_shadow, SAMPLER_NEAREST_CLAMP);
            float4 m_st = param_6;
            float4 m_sp = param_7;
            float m_absorb = 1.0 - (0.910000026226043701171875 * dot(sqrt(material.m_hair_color.xyz), float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
            float m_above = (-log(fast::max(m_st[material.m_dom_snow_slot], 9.9999999747524270787835121154785e-07))) / fast::max(m_absorb * material.m_dom_density, 9.9999997473787516355514526367188e-05);
            float m_held = material.m_snow_cover * exp((-2.0) * m_above);
            float3 param_8 = m_key;
            float param_9 = 3.0;
            float m_r = m_snow_hash(param_8, param_9);
            float3 param_10 = m_key;
            float param_11 = 4.0;
            m_size = ((material.m_snow_grain * (0.4000000059604644775390625 + (0.60000002384185791015625 * material.m_snow_cover))) * (0.5 + m_snow_hash(param_10, param_11))) * smoothstep(m_r - 0.0500000007450580596923828125, m_r + 0.0500000007450580596923828125, m_held);
            m_up = fast::normalize(spvInverse3x3(float3x3(read_model_matrix[0].xyz, read_model_matrix[1].xyz, read_model_matrix[2].xyz)) * material.m_dom_slot[(material.m_dom_snow_slot * 4) + 3].xyz);
        }
    }
    float3 param_12 = m_key;
    float param_13 = 5.0;
    float3 param_14 = m_key;
    float param_15 = 6.0;
    float3 param_16 = m_key;
    float param_17 = 7.0;
    float3 m_sc = float3(0.699999988079071044921875 + (0.60000002384185791015625 * m_snow_hash(param_12, param_13)), 0.699999988079071044921875 + (0.60000002384185791015625 * m_snow_hash(param_14, param_15)), 0.699999988079071044921875 + (0.60000002384185791015625 * m_snow_hash(param_16, param_17)));
    float3 m_c = normal_highp * m_sc;
    m_c -= ((m_up * dot(m_c, m_up)) * 0.3499999940395355224609375);
    vertex0 = (m_p + (m_up * (0.4000000059604644775390625 * m_size))) + (m_c * (0.5 * m_size));
    normal_highp = fast::normalize(((vertex0 - m_p) - (m_up * (0.4000000059604644775390625 * m_size))) + (m_up * 9.999999717180685365747194737196e-10));
    half roughness = half(roughness_highp);
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    normal_highp = modelview_normal * normal_highp;
    vertex_interp = vertex0;
    normal_interp = float3(half3(fast::normalize(normal_highp)));
    float4 _1663 = float4(vertex_interp, 1.0);
    float4 _1664 = projection_matrix * _1663;
    gl_Position = _1664;
    if ((scene_flags & 64u) != 0u)
    {
        if (gl_Position.z >= 0.99989998340606689453125)
        {
            gl_Position.z = 0.99989998340606689453125;
        }
    }
    screen_position_output = gl_Position;
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    float global_shadow_texel = 0.0;
    uint vertex_assembly_part = 0u;
    float vertex_assembly_scale = 1.0;
    float global_time = 0.0;
    bool instance_state_current = true;
    int vertex_instance_index;
    cull_list_resolve(global_shadow_texel, vertex_assembly_part, vertex_assembly_scale, gl_InstanceIndex, (*spvDescriptorSet1.instances), draw_call, (*spvDescriptorSet1.cull_lists), vertex_instance_index, out.record_fade_interp, (*spvDescriptorSet1.scene_data_block));
    float4 param = in.previous_vertex_attrib;
    float3 param_1 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_position_pad.xyz;
    float3 param_2 = float3((*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_size_pad);
    float4 param_3 = in.previous_normal_attrib;
    float3 param_4;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    _unpack_vertex_attributes(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7);
    float3 prev_normal = param_4;
    float3 prev_tangent = param_5;
    float3 prev_binormal = param_6;
    float3 prev_vertex = param_7;
    instance_state_current = false;
    global_time = (*spvDescriptorSet1.scene_data_block).prev_data.time;
    float3 param_8 = prev_vertex;
    float3 param_9 = prev_normal;
    float3 param_10 = prev_tangent;
    float3 param_11 = prev_binormal;
    uint param_12 = draw_call.instance_index;
    uint param_13 = draw_call.multimesh_motion_vectors_previous_offset;
    float3x4 param_14 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].prev_transform;
    uint param_15 = (*spvDescriptorSet1.scene_data_block).prev_data.flags;
    float4x4 param_16 = (*spvDescriptorSet1.scene_data_block).prev_data.projection_matrix;
    float4x4 param_17 = (*spvDescriptorSet1.scene_data_block).prev_data.inv_projection_matrix;
    float3x4 param_18 = (*spvDescriptorSet1.scene_data_block).prev_data.view_matrix;
    float3x4 param_19 = (*spvDescriptorSet1.scene_data_block).prev_data.inv_view_matrix;
    float2 param_20 = (*spvDescriptorSet1.scene_data_block).prev_data.viewport_size;
    uint param_21 = (*spvDescriptorSet1.scene_data_block).prev_data.directional_light_count;
    float4 param_22;
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet3.material), spvDescriptorSet3.m_hair_deep_shadow, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_hair_previous_positions, spvDescriptorSet3.m_hair_positions, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.m_strand_seed, out.m_dom_trans, out.m_dom_past, out.m_strand_across, out.m_strand_half_px, out.m_strand_drawn_px, out.m_strand_tangent, in.custom0_attrib, out.vertex_interp, out.normal_interp, out.gl_Position);
    out.prev_screen_position = param_22;
    instance_state_current = true;
    global_time = (*spvDescriptorSet1.scene_data_block).data.time;
    float4 param_23 = in.vertex_angle_attrib;
    float3 param_24 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_position_pad.xyz;
    float3 param_25 = float3((*spvDescriptorSet1.instances).data[draw_call.instance_index].compressed_aabb_size_pad);
    float4 param_26 = in.axis_tangent_attrib;
    float3 param_27;
    float3 param_28;
    float3 param_29;
    float3 param_30;
    _unpack_vertex_attributes(param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30);
    float3 normal = param_27;
    float3 tangent = param_28;
    float3 binormal = param_29;
    float3 vertex0 = param_30;
    float3 param_31 = vertex0;
    float3 param_32 = normal;
    float3 param_33 = tangent;
    float3 param_34 = binormal;
    uint param_35 = draw_call.instance_index;
    uint param_36 = draw_call.multimesh_motion_vectors_current_offset;
    float3x4 param_37 = (*spvDescriptorSet1.instances).data[draw_call.instance_index].transform;
    uint param_38 = (*spvDescriptorSet1.scene_data_block).data.flags;
    float4x4 param_39 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
    float4x4 param_40 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
    float3x4 param_41 = (*spvDescriptorSet1.scene_data_block).data.view_matrix;
    float3x4 param_42 = (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix;
    float2 param_43 = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    uint param_44 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    float4 param_45;
    vertex_shader(param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet3.material), spvDescriptorSet3.m_hair_deep_shadow, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_hair_previous_positions, spvDescriptorSet3.m_hair_positions, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.m_strand_seed, out.m_dom_trans, out.m_dom_past, out.m_strand_across, out.m_strand_half_px, out.m_strand_drawn_px, out.m_strand_tangent, in.custom0_attrib, out.vertex_interp, out.normal_interp, out.gl_Position);
    out.screen_position = param_45;
    float3 previous_vertex_unused;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

