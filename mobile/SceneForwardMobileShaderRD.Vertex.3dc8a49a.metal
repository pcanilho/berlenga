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
};

struct SceneDataBlock
{
    SceneData data;
    SceneData prev_data;
};

struct MaterialUniforms
{
    int4 m_impostor_grid;
    float4 m_impostor_cell;
    float2 m_impostor_texel;
    char _m3_pad[8];
    packed_float3 m_impostor_centre;
    float m_impostor_max_tilt;
    float m_impostor_depth;
    float m_impostor_metallic;
    float m_impostor_last_level;
    int m_impostor_tinted;
    uint m_impostor_tint_srgb;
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
    texture2d_array<float> m_impostor_albedo [[id(1)]];
    texture2d_array<float> m_impostor_normal [[id(2)]];
    texture2d<float> m_impostor_cells [[id(3)]];
    texture2d_array<float> m_impostor_tint [[id(4)]];
};

struct main0_out
{
    float3 vertex_interp [[user(locn0)]];
    float3 normal_interp [[user(locn1)]];
    float4 color_interp [[user(locn2)]];
    float2 uv_interp [[user(locn3)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float3 m_v_crowd_card [[user(locn15)]];
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float4 color_attrib [[attribute(3)]];
    float2 uv_attrib [[attribute(4)]];
    float2 uv2_attrib [[attribute(5)]];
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
    uint _238;
    if (sc_multimesh())
    {
        _238 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _238 = 0u;
    }
    uint cull_list = _238;
    uint _264;
    if (sc_assembly())
    {
        _264 = draw_call.assembly & 16777215u;
    }
    else
    {
        _264 = 0u;
    }
    uint parts = _264;
    if (parts != 0u)
    {
        bool _279 = cull_list != 0u;
        bool _286;
        if (_279)
        {
            _286 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _286 = _279;
        }
        if (_286)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _330;
    if (cull_list != 0u)
    {
        _330 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _330 = 0u;
    }
    uint entry = _330;
    uint _345;
    if (cull_list != 0u)
    {
        _345 = entry & 16777215u;
    }
    else
    {
        _345 = record_slot;
    }
    vertex_instance_index = int(_345);
    record_fade_interp = entry >> 24u;
    float _361;
    if (cull_list != 0u)
    {
        _361 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _361 = 0.0;
    }
    global_shadow_texel = _361;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _123 = v;
    float3 _128 = v;
    float2 _130 = _128.xy + ((-sign(_123.xy)) * t);
    v.x = _130.x;
    v.y = _130.y;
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
    bool _794 = p_normal_in.z > 0.0;
    bool _801;
    if (!_794)
    {
        _801 = p_normal_in.w < 1.0;
    }
    else
    {
        _801 = _794;
    }
    float binormal_sign;
    if (_801)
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
float3 m_crowd_card_vertex(thread const float4x4& m_p_model, thread const float4x4& m_p_model_view, thread const float4x4& m_p_projection, thread const float4& m_p_custom, thread float3& m_p_vertex, thread float3& m_r_normal, thread float3& m_r_tangent, thread float3& m_r_binormal, thread float2& m_r_uv, constant MaterialUniforms& material, texture2d<float> m_impostor_cells, sampler SAMPLER_NEAREST_CLAMP)
{
    float3x3 m_to_view = float3x3(m_p_model_view[0].xyz, m_p_model_view[1].xyz, m_p_model_view[2].xyz);
    float3 m_centre = (m_p_model_view * float4(material.m_impostor_centre[0], material.m_impostor_centre[1], material.m_impostor_centre[2], 1.0)).xyz;
    bool _413 = m_p_projection[3].w == 1.0;
    bool _428;
    if (_413)
    {
        bool _419 = abs(m_p_projection[0].x) == 1.0;
        bool _426;
        if (_419)
        {
            _426 = abs(m_p_projection[1].y) == 1.0;
        }
        else
        {
            _426 = _419;
        }
        _428 = !_426;
    }
    else
    {
        _428 = _413;
    }
    bool m_parallel = _428;
    float3 _431;
    if (m_parallel)
    {
        _431 = float3(0.0, 0.0, 1.0);
    }
    else
    {
        _431 = -m_centre;
    }
    float3 m_eye = fast::normalize(_431 * m_to_view);
    float m_step_round = 6.283185482025146484375 / float(material.m_impostor_grid.z);
    int m_view = int(floor((precise::atan2(m_eye.x, m_eye.z) / m_step_round) + 0.5));
    m_view = spvSMod(m_view + material.m_impostor_grid.z, material.m_impostor_grid.z);
    float _473;
    if (material.m_impostor_grid.w > 1)
    {
        _473 = material.m_impostor_max_tilt / float(material.m_impostor_grid.w - 1);
    }
    else
    {
        _473 = 0.0;
    }
    float m_step_up = _473;
    int _488;
    if (m_step_up > 0.0)
    {
        _488 = int(fast::clamp(floor((asin(fast::clamp(m_eye.y, -1.0, 1.0)) / m_step_up) + 0.5), 0.0, float(material.m_impostor_grid.w - 1)));
    }
    else
    {
        _488 = 0;
    }
    int m_tilt = _488;
    int m_cell = (((int(m_p_custom.x + 0.5) * material.m_impostor_grid.w) + m_tilt) * material.m_impostor_grid.z) + m_view;
    int2 m_entry = int2(spvSMod(m_cell, 512) * 3, m_cell / 512);
    float4 m_box = m_impostor_cells.read(uint2(m_entry), 0);
    float4 m_cuts = m_impostor_cells.read(uint2((m_entry + int2(1, 0))), 0);
    float4 m_plane = m_impostor_cells.read(uint2((m_entry + int2(2, 0))), 0);
    bool m_right_side = m_p_vertex.x > 0.0;
    bool m_top_side = m_p_vertex.y > 0.0;
    float m_cut = m_cuts[(m_top_side ? 2 : 0) + int(m_right_side)];
    float2 m_at = float2(float(m_right_side), float(m_top_side));
    if (m_p_vertex.z < 0.5)
    {
        float _594;
        if (m_right_side)
        {
            _594 = -m_cut;
        }
        else
        {
            _594 = m_cut;
        }
        m_at.x += _594;
    }
    else
    {
        float _608;
        if (m_top_side)
        {
            _608 = -m_cut;
        }
        else
        {
            _608 = m_cut;
        }
        m_at.y += _608;
    }
    float2 m_q = mix(m_box.xy, m_box.zw, m_at);
    float m_a = float(m_view) * m_step_round;
    float m_b = float(m_tilt) * m_step_up;
    float3 m_out_dir = float3(sin(m_a) * cos(m_b), sin(m_b), cos(m_a) * cos(m_b));
    float3 m_right = float3(cos(m_a), 0.0, -sin(m_a));
    float3 m_up = cross(m_out_dir, m_right);
    m_p_vertex = ((float3(material.m_impostor_centre) + (m_right * m_q.x)) + (m_up * m_q.y)) + (m_out_dir * ((m_plane.x + (m_plane.y * m_q.x)) + (m_plane.z * m_q.y)));
    m_r_normal = m_out_dir;
    m_r_tangent = m_right;
    m_r_binormal = m_up;
    int m_per_layer = material.m_impostor_grid.x * material.m_impostor_grid.y;
    int m_place = spvSMod(m_cell, m_per_layer);
    float2 m_corner = (float2(float(spvSMod(m_place, material.m_impostor_grid.x)), float(m_place / material.m_impostor_grid.x)) * material.m_impostor_cell.xy) + float2(material.m_impostor_cell.z);
    m_r_uv = (m_corner + (float2(m_q.x - m_box.x, m_box.w - m_q.y) * material.m_impostor_cell.w)) * material.m_impostor_texel;
    return float3(float(m_cell / m_per_layer), material.m_impostor_depth * length(m_p_model[1].xyz), m_p_custom.y);
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread float3& tangent_highp, thread float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const uint& scene_flags, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread const float4& screen_position_output, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, const device InstanceDataBuffer& __restrict instances, constant DrawCall& draw_call, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, constant MaterialUniforms& material, texture2d<float> m_impostor_cells, sampler SAMPLER_NEAREST_CLAMP, thread float4& color_attrib, const device Transforms& __restrict transforms, const device AssemblyParts& __restrict assembly_parts, thread float2& uv_interp, thread float2& uv_attrib, thread float3& m_v_crowd_card, thread float4& color_interp, thread float3& vertex_interp, thread float3& normal_interp, thread float3& tangent_interp, thread float3& binormal_interp, thread float4& gl_Position, thread float2& uv2_attrib)
{
    float4 instance_custom = float4(0.0);
    float4 color_highp = color_attrib;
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
            color_highp *= transforms.data[offset];
            offset++;
        }
        if (sc_multimesh_has_custom_data())
        {
            instance_custom = transforms.data[offset];
        }
        bool _1066 = sc_assembly();
        bool _1074;
        if (_1066)
        {
            _1074 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _1074 = _1066;
        }
        if (_1074)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _1086;
        if (sc_assembly())
        {
            _1086 = draw_call.assembly & 16777215u;
        }
        else
        {
            _1086 = 0u;
        }
        if (_1086 != 0u)
        {
            uint o = vertex_assembly_part * ((draw_call.assembly >> 24u) & 7u);
            float4 k = float4(float3(vertex_assembly_scale), 1.0);
            float4x4 part_rows = float4x4(float4(assembly_parts.data[o + 0u] * k), float4(assembly_parts.data[o + 1u] * k), float4(assembly_parts.data[o + 2u] * k), float4(0.0, 0.0, 0.0, 1.0));
            assembly_part_matrix = transpose(part_rows);
            matrix = part_rows * matrix;
            o += 3u;
            if ((draw_call.assembly & 134217728u) != 0u)
            {
                color_highp *= assembly_parts.data[o];
                o++;
            }
            float4 _1182;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _1182 = assembly_parts.data[o];
            }
            else
            {
                _1182 = float4(0.0);
            }
            instance_custom = _1182;
        }
        matrix = transpose(matrix);
        read_model_matrix = model_matrix * matrix;
        model_matrix = read_model_matrix;
        model_normal_matrix = model_normal_matrix * float3x3(matrix[0].xyz, matrix[1].xyz, matrix[2].xyz);
    }
    uv_interp = uv_attrib;
    float4 uv_scale = instances.data[instance_index].uv_scale;
    if (any(uv_scale != float4(0.0)))
    {
        uv_interp = (uv_interp - float2(0.5)) * uv_scale.xy;
    }
    float3 eye_offset = float3(0.0);
    float roughness_highp = 1.0;
    float4x4 read_view_matrix = transpose(float4x4(float4(in_view_matrix[0]), float4(in_view_matrix[1]), float4(in_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 modelview = read_view_matrix * model_matrix;
    float3x3 modelview_normal = float3x3(read_view_matrix[0].xyz, read_view_matrix[1].xyz, read_view_matrix[2].xyz) * model_normal_matrix;
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    float4x4 param = read_model_matrix;
    float4x4 param_1 = modelview;
    float4x4 param_2 = projection_matrix;
    float4 param_3 = instance_custom;
    float3 param_4 = vertex0;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    float2 param_8;
    float3 _1294 = m_crowd_card_vertex(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, material, m_impostor_cells, SAMPLER_NEAREST_CLAMP);
    vertex0 = param_4;
    normal_highp = param_5;
    tangent_highp = param_6;
    binormal_highp = param_7;
    uv_interp = param_8;
    m_v_crowd_card = _1294;
    color_interp = float4(half4(color_highp));
    half roughness = half(roughness_highp);
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    normal_highp = modelview_normal * normal_highp;
    binormal_highp = modelview_normal * binormal_highp;
    tangent_highp = modelview_normal * tangent_highp;
    vertex_interp = vertex0;
    normal_interp = float3(half3(fast::normalize(normal_highp)));
    tangent_interp = float3(half3(fast::normalize(tangent_highp)));
    binormal_interp = float3(half3(fast::normalize(binormal_highp)));
    float4 _1355 = float4(vertex_interp, 1.0);
    float4 _1356 = projection_matrix * _1355;
    gl_Position = _1356;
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
        float2 _1398 = uv_dest_attrib + uv_offset;
        float2 _1399 = _1398 * 2.0;
        float2 _1400 = float2(1.0);
        float2 _1401 = _1399 - _1400;
        float _1403 = _1401.x;
        gl_Position.x = _1403;
        float _1405 = _1401.y;
        gl_Position.y = _1405;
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
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, vertex_assembly_part, vertex_assembly_scale, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet3.material), spvDescriptorSet3.m_impostor_cells, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, in.color_attrib, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.uv_interp, in.uv_attrib, out.m_v_crowd_card, out.color_interp, out.vertex_interp, out.normal_interp, out.tangent_interp, out.binormal_interp, out.gl_Position, in.uv2_attrib);
    float4 screen_position = param_22;
    float3 previous_vertex_unused;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

