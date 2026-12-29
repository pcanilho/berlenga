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
    float shadow_near_scale;
    float pad;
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
    const device OmniLights* omni_lights [[id(1)]];
    const device SpotLights* spot_lights [[id(2)]];
    const device AreaLights* area_lights [[id(3)]];
    const device ReflectionProbeData* reflections [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    const device Lightmaps* lightmaps [[id(6)]];
    const device LightmapCaptures* lightmap_captures [[id(7)]];
    texture2d<float> decal_atlas [[id(8)]];
    texture2d<float> decal_atlas_srgb [[id(9)]];
    const device Decals* decals [[id(10)]];
    const device GlobalShaderUniformData* global_shader_uniforms [[id(11)]];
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
    const device InstanceDataBuffer* instances [[id(1)]];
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
    const device MaterialFeedbackBuffer* material_feedback [[id(38)]];
    texture3d<float> volumetric_fog_texture [[id(39)]];
    texture2d_array<float> volumetric_fog_noise [[id(40)]];
    texture2d<float> ao_buffer [[id(41)]];
    texture2d_array<float> sdfgi_lightprobe_texture [[id(42)]];
    texture3d<float> sdfgi_occlusion_cascades [[id(43)]];
    const device CullLists* cull_lists [[id(44)]];
    const device PageFeedbackBuffer* page_feedback_buffer [[id(45)]];
    texture2d<float> screen_space_shadow [[id(46)]];
};

struct spvDescriptorSetBuffer2
{
    const device Transforms* transforms [[id(0)]];
    const device InstanceStates* instance_states [[id(1)]];
    const device AssemblyParts* assembly_parts [[id(2)]];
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
    float2 uv_interp [[user(locn3)]];
    float3 tangent_interp [[user(locn5)]];
    float3 binormal_interp [[user(locn6)]];
    uint record_fade_interp [[user(locn10)]];
    float4 screen_position [[user(locn12)]];
    float4 prev_screen_position [[user(locn13)]];
    float4 m_dom_past [[user(locn15)]];
    float4 m_dom_trans [[user(locn16)]];
    float3 m_point_light [[user(locn17)]];
    float m_strand_across [[user(locn18)]];
    float m_strand_drawn_px [[user(locn19)]];
    float m_strand_half_px [[user(locn20)]];
    float m_strand_seed [[user(locn21)]];
    float3 m_strand_tangent [[user(locn22)]];
    float4 gl_Position [[position, invariant]];
};

struct main0_in
{
    float4 vertex_angle_attrib [[attribute(0)]];
    float4 axis_tangent_attrib [[attribute(1)]];
    float2 uv_attrib [[attribute(4)]];
    float4 custom0_attrib [[attribute(6)]];
    float4 custom1_attrib [[attribute(7)]];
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
void cull_list_resolve(thread float& global_shadow_texel, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, thread uint& gl_InstanceIndex, const device InstanceDataBuffer& instances, constant DrawCall& draw_call, const device CullLists& cull_lists, thread int& vertex_instance_index, thread uint& record_fade_interp, constant SceneDataBlock& scene_data_block)
{
    uint record_slot = uint(int(gl_InstanceIndex));
    uint _296;
    if (sc_multimesh())
    {
        _296 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _296 = 0u;
    }
    uint cull_list = _296;
    uint _322;
    if (sc_assembly())
    {
        _322 = draw_call.assembly & 16777215u;
    }
    else
    {
        _322 = 0u;
    }
    uint parts = _322;
    if (parts != 0u)
    {
        bool _337 = cull_list != 0u;
        bool _344;
        if (_337)
        {
            _344 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _344 = _337;
        }
        if (_344)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _388;
    if (cull_list != 0u)
    {
        _388 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _388 = 0u;
    }
    uint entry = _388;
    uint _403;
    if (cull_list != 0u)
    {
        _403 = entry & 16777215u;
    }
    else
    {
        _403 = record_slot;
    }
    vertex_instance_index = int(_403);
    record_fade_interp = entry >> 24u;
    float _419;
    if (cull_list != 0u)
    {
        _419 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _419 = 0.0;
    }
    global_shadow_texel = _419;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _182 = v;
    float3 _187 = v;
    float2 _189 = _187.xy + ((-sign(_182.xy)) * t);
    v.x = _189.x;
    v.y = _189.y;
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
    bool _1367 = p_normal_in.z > 0.0;
    bool _1374;
    if (!_1367)
    {
        _1374 = p_normal_in.w < 1.0;
    }
    else
    {
        _1374 = _1367;
    }
    float binormal_sign;
    if (_1374)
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
float4 m_hair_point(thread const float& m_p_index, thread bool& global_previous_frame, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_hair_previous_positions, texture2d<float> m_hair_positions)
{
    int m_i = int(m_p_index + 0.5);
    int2 m_texel = int2(spvSMod(m_i, material.m_texture_width), m_i / material.m_texture_width);
    if (global_previous_frame)
    {
        float4 m_v = m_hair_previous_positions.read(uint2(m_texel), 0);
        float _981;
        if (m_v.w > 6.5)
        {
            _981 = 8.0 * floor((m_v.w + 1.5) / 8.0);
        }
        else
        {
            _981 = 0.0;
        }
        m_v.w -= _981;
        return m_v;
    }
    return m_hair_positions.read(uint2(m_texel), 0);
}

static inline __attribute__((always_inline))
float m_clump_pixels(thread const int& m_p_card, thread const int& m_p_point, texture2d<float> m_card_data, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material)
{
    float m_a = m_card_data.read(uint2(int2(m_p_point * 3, m_p_card)), 0).w;
    float m_b = m_card_data.read(uint2(int2((m_p_point * 3) + 1, m_p_card)), 0).w;
    return (2.0 * fast::max(m_a, m_b)) / fast::max(material.m_thick_px, 9.999999717180685365747194737196e-10);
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
void m_dom_lookup(thread const float3& m_world, thread float4& m_r_trans, thread float4& m_r_past, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_hair_deep_shadow)
{
    m_r_trans = float4(1.0);
    m_r_past = float4(-1.0);
    float m_absorb = 1.0;
    m_absorb = 1.0 - (0.910000026226043701171875 * dot(sqrt(material.m_hair_color.xyz), float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
    float2 m_m;
    float m_tl;
    float _847;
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
            _847 = fast::max(m_tl - m_front, 0.0);
        }
        else
        {
            _847 = -1.0;
        }
        m_r_past[m_k] = _847;
    }
}

static inline __attribute__((always_inline))
void m_fibre_look(thread const float& m_p_seed, thread const float& m_p_along, thread float3& m_r_sigma, thread float3& m_r_color, constant MaterialUniforms& material)
{
    m_r_sigma = material.m_fibre_absorption;
    m_r_color = material.m_hair_color.xyz;
    bool _867 = material.m_grey_ratio <= 0.0;
    bool _873;
    if (_867)
    {
        _873 = material.m_sun_bleach <= 0.0;
    }
    else
    {
        _873 = _867;
    }
    if (_873)
    {
        return;
    }
    float m_bleach = material.m_sun_bleach * smoothstep(0.20000000298023223876953125, 1.0, m_p_along);
    float3 m_eu = material.m_fibre_absorption - float3(material.m_fibre_absorption_pheo);
    m_r_sigma = (m_eu * (1.0 - (0.800000011920928955078125 * m_bleach))) + (float3(material.m_fibre_absorption_pheo) * (1.0 - (0.300000011920928955078125 * m_bleach)));
    m_r_color = exp(sqrt(m_r_sigma) * (-material.m_mass_d));
    float3 m_grey_color = exp(float3(0.173205077648162841796875, 0.212132036685943603515625, 0.300000011920928955078125) * (-material.m_mass_d));
    if (m_p_seed < 0.0)
    {
        m_r_sigma = mix(m_r_sigma, float3(0.02999999932944774627685546875, 0.04500000178813934326171875, 0.0900000035762786865234375), float3(material.m_grey_ratio));
        m_r_color = mix(m_r_color, m_grey_color, float3(material.m_grey_ratio));
    }
    else
    {
        if (fract((m_p_seed * 113.1699981689453125) + 0.37000000476837158203125) < material.m_grey_ratio)
        {
            m_r_sigma = float3(0.02999999932944774627685546875, 0.04500000178813934326171875, 0.0900000035762786865234375);
            m_r_color = m_grey_color;
        }
    }
}

static inline __attribute__((always_inline))
float3 vertex_sun_direction()
{
    return float3(0.0);
}

static inline __attribute__((always_inline))
float3 vertex_sun_light(thread const float3& p_world)
{
    return float3(0.0);
}

static inline __attribute__((always_inline))
float m_hair_g(thread float& m_b, thread const float& m_x)
{
    m_b = fast::max(m_b, 0.001000000047497451305389404296875);
    return exp((((-0.5) * m_x) * m_x) / (m_b * m_b)) / (2.5066282749176025390625 * m_b);
}

static inline __attribute__((always_inline))
float m_hair_f(thread const float& m_c)
{
    return 0.0465000011026859283447265625 + (0.953499972820281982421875 * powr(1.0 - fast::clamp(m_c, 0.0, 1.0), 5.0));
}

static inline __attribute__((always_inline))
float3 m_hair_scatter(thread const float3& m_T, thread const float3& m_base, thread const float3& m_L, thread const float3& m_V, thread const float& m_shadow, thread float& m_r_cos_phi, constant MaterialUniforms& material)
{
    float m_sin_l = fast::clamp(dot(m_T, m_L), -1.0, 1.0);
    float m_sin_v = fast::clamp(dot(m_T, m_V), -1.0, 1.0);
    float m_cos_d = fast::max(cos(0.5 * abs(asin(m_sin_v) - asin(m_sin_l))), 0.0500000007450580596923828125);
    float3 m_lp = m_L - (m_T * m_sin_l);
    float3 m_vp = m_V - (m_T * m_sin_v);
    m_r_cos_phi = dot(m_lp, m_vp) * rsqrt((dot(m_lp, m_lp) * dot(m_vp, m_vp)) + 9.9999997473787516355514526367188e-05);
    float m_cos_half_phi = sqrt(fast::clamp(0.5 + (0.5 * m_r_cos_phi), 0.0, 1.0));
    float m_n_prime = (1.190000057220458984375 / m_cos_d) + (0.36000001430511474609375 * m_cos_d);
    float m_bm = material.m_fibre_roughness.x;
    float m_b = ((0.726000010967254638671875 * m_bm) + ((0.811999976634979248046875 * m_bm) * m_bm)) + (3.7000000476837158203125 * powr(m_bm, 20.0));
    float3 m_s = float3(0.0);
    float m_sa = -0.06994284689426422119140625;
    float m_ca = 0.997551023960113525390625;
    float m_shift = (2.0 * m_sa) * (((m_ca * m_cos_half_phi) * sqrt(1.0 - (m_sin_v * m_sin_v))) + (m_sa * m_sin_v));
    float param = (m_b * 1.41420996189117431640625) * m_cos_half_phi;
    float param_1 = (m_sin_l + m_sin_v) - m_shift;
    float _1153 = m_hair_g(param, param_1);
    float param_2 = sqrt(fast::clamp(0.5 + (0.5 * dot(m_V, m_L)), 0.0, 1.0));
    m_s += float3(((_1153 * 0.25) * m_cos_half_phi) * m_hair_f(param_2));
    float m_a = 1.0 / m_n_prime;
    float m_h = m_cos_half_phi * (1.0 + (m_a * (0.60000002384185791015625 - (0.800000011920928955078125 * m_r_cos_phi))));
    float param_3 = m_cos_d * sqrt(fast::clamp(1.0 - (m_h * m_h), 0.0, 1.0));
    float m_f = m_hair_f(param_3);
    float3 m_tp = powr(m_base, float3((0.5 * sqrt(fast::clamp(1.0 - (((m_h * m_h) * m_a) * m_a), 0.0, 1.0))) / m_cos_d));
    float param_4 = 0.5 * m_b;
    float param_5 = (m_sin_l + m_sin_v) - 0.0350000001490116119384765625;
    float _1221 = m_hair_g(param_4, param_5);
    m_s += (m_tp * (((_1221 * exp(((-3.650000095367431640625) * m_r_cos_phi) - 3.980000019073486328125)) * (1.0 - m_f)) * (1.0 - m_f)));
    float param_6 = 0.5 * m_cos_d;
    m_f = m_hair_f(param_6);
    m_tp = powr(m_base, float3(0.800000011920928955078125 / m_cos_d));
    float param_7 = 2.0 * m_b;
    float param_8 = (m_sin_l + m_sin_v) - 0.14000000059604644775390625;
    float _1257 = m_hair_g(param_7, param_8);
    m_s += (m_tp * ((((_1257 * exp((17.0 * m_r_cos_phi) - 16.7800006866455078125)) * (1.0 - m_f)) * (1.0 - m_f)) * m_f));
    float3 m_vn = m_V - (m_T * m_sin_v);
    float3 _1288;
    if (dot(m_vn, m_vn) > 9.9999999392252902907785028219223e-09)
    {
        _1288 = fast::normalize(m_vn);
    }
    else
    {
        _1288 = m_V;
    }
    m_vn = _1288;
    float m_wrap = fast::clamp((dot(m_vn, m_L) + 1.0) * 0.25, 0.0, 1.0);
    float m_scatter = 0.3183098733425140380859375 * mix(m_wrap, 1.0 - abs(m_sin_l), 0.3300000131130218505859375);
    float m_luma = fast::max(dot(m_base, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)), 9.9999997473787516355514526367188e-05);
    m_s += ((sqrt(m_base) * m_scatter) * powr(m_base / float3(m_luma), float3(1.0 - m_shadow)));
    return fast::max(m_s, float3(0.0));
}

static inline __attribute__((always_inline))
float3 vertex_sky_light(thread const float3& p_world, thread const float3& p_normal)
{
    return float3(0.0);
}

static inline __attribute__((always_inline))
float3 vertex_sky_reflection(thread const float3& p_world, thread const float3& p_direction, thread const float& p_roughness)
{
    return float3(0.0);
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread float3& tangent_highp, thread float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const uint& scene_flags, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread float4& screen_position_output, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, thread bool& global_previous_frame, const device InstanceDataBuffer& instances, constant DrawCall& draw_call, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, texture2d<float> m_card_data, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_hair_deep_shadow, texture2d<float> m_hair_previous_positions, texture2d<float> m_hair_positions, const device Transforms& transforms, const device AssemblyParts& assembly_parts, thread float2& uv_interp, thread float2& uv_attrib, thread float& m_strand_seed, thread float4& custom0_attrib, thread float4& custom1_attrib, thread float& m_strand_across, thread float& m_strand_half_px, thread float& m_strand_drawn_px, thread float3& m_strand_tangent, thread float4& m_dom_trans, thread float4& m_dom_past, thread float3& m_point_light, thread float3& vertex_interp, thread float3& normal_interp, thread float3& tangent_interp, thread float3& binormal_interp, thread float4& gl_Position)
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
        bool _1630 = sc_assembly();
        bool _1638;
        if (_1630)
        {
            _1638 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _1638 = _1630;
        }
        if (_1638)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _1650;
        if (sc_assembly())
        {
            _1650 = draw_call.assembly & 16777215u;
        }
        else
        {
            _1650 = 0u;
        }
        if (_1650 != 0u)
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
            float4 _1741;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _1741 = assembly_parts.data[o];
            }
            else
            {
                _1741 = float4(0.0);
            }
            instance_custom = _1741;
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
    float4 position = float4(1.0);
    float3 eye_offset = float3(0.0);
    float roughness_highp = 1.0;
    float4x4 read_view_matrix = transpose(float4x4(float4(in_view_matrix[0]), float4(in_view_matrix[1]), float4(in_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float4x4 modelview = read_view_matrix * model_matrix;
    float3x3 modelview_normal = float3x3(read_view_matrix[0].xyz, read_view_matrix[1].xyz, read_view_matrix[2].xyz) * model_normal_matrix;
    float2 read_viewport_size = scene_data_block.data.viewport_size;
    m_strand_seed = fract(sin(floor((custom0_attrib.x + 0.5) / float(max(material.m_slot_points, 1))) * 12.98980045318603515625) * 43758.546875);
    float param = custom0_attrib.x;
    float4 m_here = m_hair_point(param, global_previous_frame, SAMPLER_NEAREST_CLAMP, material, m_hair_previous_positions, m_hair_positions);
    float param_1 = custom0_attrib.y;
    float4 m_before = m_hair_point(param_1, global_previous_frame, SAMPLER_NEAREST_CLAMP, material, m_hair_previous_positions, m_hair_positions);
    float param_2 = custom0_attrib.z;
    float4 m_after = m_hair_point(param_2, global_previous_frame, SAMPLER_NEAREST_CLAMP, material, m_hair_previous_positions, m_hair_positions);
    bool m_card_strand = m_here.w > 3.5;
    bool m_lod_dropped = m_here.w > 1.5;
    float _1885;
    if (m_card_strand)
    {
        _1885 = m_here.w - 4.0;
    }
    else
    {
        float _1894;
        if (m_lod_dropped)
        {
            _1894 = m_here.w - 2.0;
        }
        else
        {
            _1894 = m_here.w;
        }
        _1885 = _1894;
    }
    float m_along = _1885;
    float3 m_p = m_here.xyz;
    float3 _1912;
    if (m_after.w < 0.0)
    {
        _1912 = m_p;
    }
    else
    {
        _1912 = m_after.xyz;
    }
    float3 _1923;
    if (m_before.w < 0.0)
    {
        _1923 = m_p;
    }
    else
    {
        _1923 = m_before.xyz;
    }
    float3 m_t = _1912 - _1923;
    float3 _1937;
    if (dot(m_t, m_t) > 9.9999998245167004418121337039338e-15)
    {
        _1937 = fast::normalize(m_t);
    }
    else
    {
        _1937 = float3(0.0, 1.0, 0.0);
    }
    m_t = _1937;
    float3 m_a = fast::normalize(cross(m_t, (abs(m_t.y) < 0.89999997615814208984375) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 _1961;
    if (custom1_attrib.w > 0.5)
    {
        _1961 = cross(m_t, m_a);
    }
    else
    {
        _1961 = m_a;
    }
    float3 m_across = _1961;
    float _1975;
    if ((m_along < 0.0) || m_card_strand)
    {
        _1975 = 0.0;
    }
    else
    {
        _1975 = (0.5 * mix(material.m_root_width, material.m_tip_width, m_along)) * material.m_screen_width_scale;
    }
    float m_half_width = _1975;
    if ((material.m_thick_px > 0.0) && (m_half_width > 0.0))
    {
        int m_i = int(custom0_attrib.x + 0.5);
        float m_pw = m_hair_previous_positions.read(uint2(int2(spvSMod(m_i, material.m_texture_width), m_i / material.m_texture_width)), 0).w;
        int _2024;
        if (m_pw > 6.5)
        {
            _2024 = int(floor((m_pw + 1.5) / 8.0)) - 1;
        }
        else
        {
            _2024 = -1;
        }
        int m_clump = _2024;
        bool _2037 = m_clump >= 0;
        bool _2054;
        if (_2037)
        {
            int param_3 = m_clump;
            int param_4 = int((m_along * float(material.m_card_samples - 1)) + 0.5);
            _2054 = m_clump_pixels(param_3, param_4, m_card_data, SAMPLER_NEAREST_CLAMP, material) <= 2.0;
        }
        else
        {
            _2054 = _2037;
        }
        if (_2054)
        {
            m_half_width = 0.0;
        }
    }
    uv_interp = float2(float(custom0_attrib.w > 0.0), fast::max(m_along, 0.0));
    vertex0 = m_p + (m_across * (m_half_width * custom0_attrib.w));
    normal_highp = cross(m_across, m_t);
    tangent_highp = m_across;
    binormal_highp = m_t;
    m_strand_across = sign(custom0_attrib.w);
    m_strand_half_px = 1.0;
    m_strand_drawn_px = 1.0;
    m_strand_tangent = fast::normalize(float3x3(modelview[0].xyz, modelview[1].xyz, modelview[2].xyz) * m_t);
    m_dom_trans = float4(1.0);
    m_dom_past = float4(-1.0);
    m_point_light = float3(0.0);
    bool _2107 = (((material.m_dom_maps > 0) && true) && true) && (!global_previous_frame);
    bool _2113;
    if (_2107)
    {
        _2113 = custom1_attrib.w < 0.5;
    }
    else
    {
        _2113 = _2107;
    }
    if (_2113)
    {
        float3 param_5 = (read_model_matrix * float4(m_p, 1.0)).xyz;
        float4 param_6;
        float4 param_7;
        m_dom_lookup(param_5, param_6, param_7, SAMPLER_NEAREST_CLAMP, material, m_hair_deep_shadow);
        float4 m_lt = param_6;
        float4 m_lp = param_7;
        m_dom_trans = m_lt;
        m_dom_past = m_lp;
    }
    if (true)
    {
        float3 m_pv = (modelview * float4(m_p, 1.0)).xyz;
        float3 m_tv = fast::normalize(float3x3(modelview[0].xyz, modelview[1].xyz, modelview[2].xyz) * m_t);
        float3 _2161;
        if (projection_matrix[3].w > 0.5)
        {
            _2161 = float3(0.0, 0.0, -1.0);
        }
        else
        {
            _2161 = fast::normalize(m_pv);
        }
        float3 m_eye = _2161;
        float3 m_right = cross(m_tv, m_eye);
        float3 _2178;
        if (dot(m_right, m_right) > 9.9999999600419720025001879548654e-13)
        {
            _2178 = fast::normalize(m_right);
        }
        else
        {
            _2178 = fast::normalize(cross(m_tv, float3(0.0, 1.0, 0.0)));
        }
        m_right = _2178;
        float4 m_clip = projection_matrix * float4(m_pv, 1.0);
        float m_px = (2.0 * m_clip.w) / fast::max(abs(projection_matrix[1].y) * read_viewport_size.y, 9.9999999747524270787835121154785e-07);
        float m_grow = fast::min(0.709999978542327880859375 * m_px, 0.00999999977648258209228515625);
        float _2215;
        if (m_lod_dropped)
        {
            _2215 = 0.0;
        }
        else
        {
            _2215 = m_half_width * material.m_lod_width_scale;
        }
        m_half_width = _2215;
        float _2228;
        if (m_half_width > 0.0)
        {
            _2228 = m_half_width + m_grow;
        }
        else
        {
            _2228 = 0.0;
        }
        float m_drawn = _2228;
        m_strand_half_px = m_half_width / m_px;
        m_strand_drawn_px = fast::max(m_drawn / m_px, 9.9999999747524270787835121154785e-07);
        float m_side = (custom1_attrib.w > 0.5) ? 0.0 : m_strand_across;
        position = projection_matrix * float4(m_pv + (m_right * (m_drawn * m_side)), 1.0);
        normal_highp = fast::normalize(transpose(float3x3(modelview[0].xyz, modelview[1].xyz, modelview[2].xyz)) * cross(m_tv, m_right));
        tangent_highp = fast::normalize(transpose(float3x3(modelview[0].xyz, modelview[1].xyz, modelview[2].xyz)) * m_right);
        if ((((m_drawn > 0.0) && (m_side != 0.0)) && true) && (!global_previous_frame))
        {
            float param_8 = m_strand_seed;
            float param_9 = uv_interp.y;
            float3 param_10;
            float3 param_11;
            m_fibre_look(param_8, param_9, param_10, param_11, material);
            float3 m_sigma = param_10;
            float3 m_mass = param_11;
            float3x3 m_to_world = float3x3(inv_view_matrix[0].xyz, inv_view_matrix[1].xyz, inv_view_matrix[2].xyz);
            float3 m_world = (read_model_matrix * float4(m_p, 1.0)).xyz;
            float3 m_view = m_to_world * (-m_eye);
            float3 m_tangent = m_to_world * m_tv;
            float3 m_normal = m_to_world * cross(m_tv, m_right);
            float3 m_sun = vertex_sun_direction();
            float m_through = 1.0;
            float m_past = 0.0;
            float _2400;
            for (int m_k = 0; m_k < 4; m_k++)
            {
                bool _2359 = m_k < material.m_dom_maps;
                bool _2367;
                if (_2359)
                {
                    _2367 = m_k != material.m_dom_snow_slot;
                }
                else
                {
                    _2367 = _2359;
                }
                bool _2376;
                if (_2367)
                {
                    _2376 = material.m_dom_slot[(m_k * 4) + 1].w < 0.5;
                }
                else
                {
                    _2376 = _2367;
                }
                bool _2389;
                if (_2376)
                {
                    _2389 = dot(m_sun, material.m_dom_slot[(m_k * 4) + 3].xyz) > 0.999000012874603271484375;
                }
                else
                {
                    _2389 = _2376;
                }
                if (_2389)
                {
                    m_through = fast::clamp(m_dom_trans[m_k], 0.0, 1.0);
                    if (m_dom_past[m_k] >= 0.0)
                    {
                        _2400 = m_dom_past[m_k] + 0.004999999888241291046142578125;
                    }
                    else
                    {
                        _2400 = 0.0;
                    }
                    m_past = _2400;
                    break;
                }
            }
            if (m_through > 0.0)
            {
                float3 param_12 = m_world + (m_sun * m_past);
                float3 m_light = vertex_sun_light(param_12);
                if (any(m_light != float3(0.0)))
                {
                    float3 param_13 = m_tangent;
                    float3 param_14 = m_mass;
                    float3 param_15 = m_sun;
                    float3 param_16 = m_view;
                    float param_17 = m_through;
                    float param_18;
                    float3 _2443 = m_hair_scatter(param_13, param_14, param_15, param_16, param_17, param_18, material);
                    float m_cos_phi = param_18;
                    m_point_light = (_2443 * m_light) * m_through;
                }
            }
            float m_rough = material.m_fibre_roughness.x;
            float3 param_19 = m_world;
            float3 param_20 = m_normal;
            float3 m_ambient = vertex_sky_light(param_19, param_20);
            float3 m_mirrored = mix(reflect(-m_view, m_normal), m_normal, float3(m_rough * m_rough));
            float4 m_fit = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * m_rough) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
            float m_grazing = (fast::min(m_fit.x * m_fit.x, exp2((-9.27999973297119140625) * fast::clamp(dot(m_normal, m_view), 0.0, 1.0))) * m_fit.x) + m_fit.y;
            float2 m_env = (float2(-1.03999996185302734375, 1.03999996185302734375) * m_grazing) + m_fit.zw;
            float m_reflected = ((m_env.x * 0.039999999105930328369140625) + m_env.y) * fast::min(8.0 * dot(m_ambient, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375)), 1.0);
            float3 param_21 = m_world;
            float3 param_22 = m_mirrored;
            float param_23 = m_rough;
            m_point_light += ((m_ambient * m_mass) + (vertex_sky_reflection(param_21, param_22, param_23) * m_reflected));
        }
    }
    half roughness = half(roughness_highp);
    vertex0 = (modelview * float4(vertex0, 1.0)).xyz;
    normal_highp = modelview_normal * normal_highp;
    binormal_highp = modelview_normal * binormal_highp;
    tangent_highp = modelview_normal * tangent_highp;
    vertex_interp = vertex0;
    normal_interp = float3(half3(fast::normalize(normal_highp)));
    tangent_interp = float3(half3(fast::normalize(tangent_highp)));
    binormal_interp = float3(half3(fast::normalize(binormal_highp)));
    gl_Position = position;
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
    bool global_previous_frame = false;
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
    global_previous_frame = true;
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
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, vertex_assembly_part, vertex_assembly_scale, global_previous_frame, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet3.m_card_data, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_hair_deep_shadow, spvDescriptorSet3.m_hair_previous_positions, spvDescriptorSet3.m_hair_positions, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.uv_interp, in.uv_attrib, out.m_strand_seed, in.custom0_attrib, in.custom1_attrib, out.m_strand_across, out.m_strand_half_px, out.m_strand_drawn_px, out.m_strand_tangent, out.m_dom_trans, out.m_dom_past, out.m_point_light, out.vertex_interp, out.normal_interp, out.tangent_interp, out.binormal_interp, out.gl_Position);
    out.prev_screen_position = param_22;
    instance_state_current = true;
    global_previous_frame = false;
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
    vertex_shader(param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, vertex_assembly_part, vertex_assembly_scale, global_previous_frame, (*spvDescriptorSet1.instances), draw_call, vertex_instance_index, (*spvDescriptorSet1.scene_data_block), spvDescriptorSet3.m_card_data, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_hair_deep_shadow, spvDescriptorSet3.m_hair_previous_positions, spvDescriptorSet3.m_hair_positions, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.uv_interp, in.uv_attrib, out.m_strand_seed, in.custom0_attrib, in.custom1_attrib, out.m_strand_across, out.m_strand_half_px, out.m_strand_drawn_px, out.m_strand_tangent, out.m_dom_trans, out.m_dom_past, out.m_point_light, out.vertex_interp, out.normal_interp, out.tangent_interp, out.binormal_interp, out.gl_Position);
    out.screen_position = param_45;
    float3 previous_vertex_unused;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

