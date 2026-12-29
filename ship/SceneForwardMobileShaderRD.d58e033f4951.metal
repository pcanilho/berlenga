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

constant uint _420 = {};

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
uint sc_packed_3(constant DrawCall& draw_call)
{
    return draw_call.sc_packed_3;
}

static inline __attribute__((always_inline))
bool sc_assembly(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 1048576u) != 0u;
}

static inline __attribute__((always_inline))
void cull_list_resolve(thread float& global_shadow_texel, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, constant DrawCall& draw_call, thread uint& gl_InstanceIndex, const device InstanceDataBuffer& instances, const device CullLists& cull_lists, thread int& vertex_instance_index, thread uint& record_fade_interp, constant SceneDataBlock& scene_data_block)
{
    uint record_slot = uint(int(gl_InstanceIndex));
    uint _542;
    if (sc_multimesh(draw_call))
    {
        _542 = as_type<uint>(((device float*)&instances.data[draw_call.instance_index].compressed_aabb_position_pad)[3u]);
    }
    else
    {
        _542 = 0u;
    }
    uint cull_list = _542;
    uint _563;
    if (sc_assembly(draw_call))
    {
        _563 = draw_call.assembly & 16777215u;
    }
    else
    {
        _563 = 0u;
    }
    uint parts = _563;
    if (parts != 0u)
    {
        bool _578 = cull_list != 0u;
        bool _585;
        if (_578)
        {
            _585 = (record_slot & 2147483648u) != 0u;
        }
        else
        {
            _585 = _578;
        }
        if (_585)
        {
            record_slot = cull_lists.data[record_slot & 2147483647u];
        }
        uint kept = max(draw_call.assembly_band_parts, 1u);
        uint rel = record_slot - (draw_call.assembly_band_base * parts);
        record_slot = draw_call.assembly_band_base + (rel / kept);
        vertex_assembly_part = rel % kept;
        vertex_assembly_scale = sqrt(float(parts) / float(kept));
    }
    uint _629;
    if (cull_list != 0u)
    {
        _629 = cull_lists.data[(cull_list - 1u) + record_slot];
    }
    else
    {
        _629 = 0u;
    }
    uint entry = _629;
    uint _644;
    if (cull_list != 0u)
    {
        _644 = entry & 16777215u;
    }
    else
    {
        _644 = record_slot;
    }
    vertex_instance_index = int(_644);
    record_fade_interp = entry >> 24u;
    float _660;
    if (cull_list != 0u)
    {
        _660 = scene_data_block.data.shadow_texel;
    }
    else
    {
        _660 = 0.0;
    }
    global_shadow_texel = _660;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _252 = v;
    float3 _257 = v;
    float2 _259 = _257.xy + ((-sign(_252.xy)) * t);
    v.x = _259.x;
    v.y = _259.y;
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
    bool _2748 = p_normal_in.z > 0.0;
    bool _2755;
    if (!_2748)
    {
        _2755 = p_normal_in.w < 1.0;
    }
    else
    {
        _2755 = _2748;
    }
    float binormal_sign;
    if (_2755)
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
bool sc_multimesh_format_2d(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(13)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_color(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(14)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_multimesh_has_custom_data(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(15)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
uint multimesh_stride(constant DrawCall& draw_call)
{
    uint stride = uint(sc_multimesh_format_2d(draw_call) ? 2 : 3);
    stride += uint(int(sc_multimesh_has_color(draw_call)));
    stride += uint(int(sc_multimesh_has_custom_data(draw_call)));
    return stride;
}

static inline __attribute__((always_inline))
float4 m_hair_point(thread const float& m_p_index, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_hair_previous_positions, texture2d<float> m_hair_positions)
{
    int m_i = int(m_p_index + 0.5);
    int2 m_texel = int2(spvSMod(m_i, material.m_texture_width), m_i / material.m_texture_width);
    if (false)
    {
        float4 m_v = m_hair_previous_positions.read(uint2(m_texel), 0);
        float _2366;
        if (m_v.w > 6.5)
        {
            _2366 = 8.0 * floor((m_v.w + 1.5) / 8.0);
        }
        else
        {
            _2366 = 0.0;
        }
        m_v.w -= _2366;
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
    float _2234;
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
            _2234 = fast::max(m_tl - m_front, 0.0);
        }
        else
        {
            _2234 = -1.0;
        }
        m_r_past[m_k] = _2234;
    }
}

static inline __attribute__((always_inline))
void m_fibre_look(thread const float& m_p_seed, thread const float& m_p_along, thread float3& m_r_sigma, thread float3& m_r_color, constant MaterialUniforms& material)
{
    m_r_sigma = material.m_fibre_absorption;
    m_r_color = material.m_hair_color.xyz;
    bool _2253 = material.m_grey_ratio <= 0.0;
    bool _2259;
    if (_2253)
    {
        _2259 = material.m_sun_bleach <= 0.0;
    }
    else
    {
        _2259 = _2253;
    }
    if (_2259)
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
float3 sun_direction(constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights)
{
    if (scene_data_block.data.directional_light_count == 0u)
    {
        return float3(0.0);
    }
    float4x4 _1630 = transpose(float4x4(float4(scene_data_block.data.inv_view_matrix[0]), float4(scene_data_block.data.inv_view_matrix[1]), float4(scene_data_block.data.inv_view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3x3 inv_view = float3x3(_1630[0].xyz, _1630[1].xyz, _1630[2].xyz);
    return fast::normalize(inv_view * float3(directional_lights.data[0].direction));
}

static inline __attribute__((always_inline))
float3 vertex_sun_direction(constant SceneDataBlock& scene_data_block, constant DirectionalLights& directional_lights)
{
    return sun_direction(scene_data_block, directional_lights);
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
bool sc_clouds_off(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 16777216u) != 0u;
}

static inline __attribute__((always_inline))
float cloud_far_sun(thread const float3& p_world, thread const float3& p_to_sun, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _688 = cloud_sky_data.info.x < 0.5;
    bool _696;
    if (!_688)
    {
        _696 = p_to_sun.y < 0.0199999995529651641845703125;
    }
    else
    {
        _696 = _688;
    }
    if (_696)
    {
        return 1.0;
    }
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _715 = any(uv < float2(0.0));
    bool _723;
    if (!_715)
    {
        _723 = any(uv > float2(1.0));
    }
    else
    {
        _723 = _715;
    }
    if (_723)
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
float3 directional_cloud_projector(thread const uint& p_index, thread const float3& p_vertex, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler)
{
    if (sc_clouds_off(draw_call))
    {
        return float3(1.0);
    }
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
    float4 proj = decal_atlas_srgb.sample(light_projector_sampler, ((fast::clamp(uv, float2(0.004999999888241291046142578125), float2(0.99500000476837158203125)) * rect.zw) + rect.xy), level(0.0));
    bool _882 = all(uv >= float2(0.0));
    bool _888;
    if (_882)
    {
        _888 = all(uv <= float2(1.0));
    }
    else
    {
        _888 = _882;
    }
    bool inside = _888;
    if (abs((proj.w * 255.0) - 254.0) >= 0.25)
    {
        float3 _901;
        if (inside)
        {
            _901 = proj.xyz * proj.w;
        }
        else
        {
            _901 = float3(1.0);
        }
        return _901;
    }
    float2 e = abs((uv * 2.0) - float2(1.0));
    float _921;
    if (inside)
    {
        _921 = smoothstep(0.800000011920928955078125, 1.0, fast::max(e.x, e.y));
    }
    else
    {
        _921 = 1.0;
    }
    float far_w = _921;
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
float3 sun_visibility(thread const float3& p_world, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, depth2d<float> directional_shadow_atlas, sampler shadow_sampler)
{
    if (scene_data_block.data.directional_light_count == 0u)
    {
        return float3(1.0);
    }
    float4x4 view = transpose(float4x4(float4(scene_data_block.data.view_matrix[0]), float4(scene_data_block.data.view_matrix[1]), float4(scene_data_block.data.view_matrix[2]), float4(0.0, 0.0, 0.0, 1.0)));
    float3 vertex0 = (view * float4(p_world, 1.0)).xyz;
    float shadow = 1.0;
    if (directional_lights.data[0].shadow_opacity > 0.001000000047497451305389404296875)
    {
        float depth_z = -vertex0.z;
        float4 splits = directional_lights.data[0].shadow_split_offsets;
        float4 coord = float4(-1.0);
        if (depth_z < splits.x)
        {
            coord = directional_lights.data[0].shadow_matrix1 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.x), 1.0);
        }
        else
        {
            if (depth_z < splits.y)
            {
                coord = directional_lights.data[0].shadow_matrix2 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.y), 1.0);
            }
            else
            {
                if (depth_z < splits.z)
                {
                    coord = directional_lights.data[0].shadow_matrix3 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.z), 1.0);
                }
                else
                {
                    if (depth_z < splits.w)
                    {
                        coord = directional_lights.data[0].shadow_matrix4 * float4(vertex0 + (float3(directional_lights.data[0].direction) * directional_lights.data[0].shadow_bias.w), 1.0);
                    }
                }
            }
        }
        if (coord.w > 0.0)
        {
            coord /= float4(coord.w);
            float4 _1567 = float4(coord.xy, coord.z, 1.0);
            float4 _1570 = _1567;
            _1570.z = _1567.w;
            shadow = directional_shadow_atlas.sample_compare(shadow_sampler, _1570.xy / _1570.z, _1567.z / _1570.z, level(0.0));
            shadow = mix(shadow, 1.0, smoothstep(directional_lights.data[0].fade_from, directional_lights.data[0].fade_to, vertex0.z));
            shadow = mix(1.0, shadow, directional_lights.data[0].shadow_opacity);
        }
    }
    uint param = 0u;
    float3 param_1 = vertex0;
    return directional_cloud_projector(param, param_1, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, directional_lights, decal_atlas_srgb, light_projector_sampler) * shadow;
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
    bool _1115 = any(uvw.xy < float2(0.0));
    bool _1123;
    if (!_1115)
    {
        _1123 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _1123 = _1115;
    }
    bool _1130;
    if (!_1123)
    {
        _1130 = uvw.z < 0.0;
    }
    else
    {
        _1130 = _1123;
    }
    if (_1130)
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
    bool _1244 = any(uvw.xy < float2(0.0));
    bool _1252;
    if (!_1244)
    {
        _1252 = any(uvw.xy > float2(1.0));
    }
    else
    {
        _1252 = _1244;
    }
    bool _1259;
    if (!_1252)
    {
        _1259 = uvw.z <= 0.0;
    }
    else
    {
        _1259 = _1252;
    }
    if (_1259)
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
float3 vertex_sun_light(thread const float3& p_world, constant DrawCall& draw_call, const device InstanceDataBuffer& instances, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, texture3d<float> volume_shadow_texture, texture2d<float> smoke_shadow_a, texture2d<float> smoke_shadow_b, depth2d<float> directional_shadow_atlas, sampler shadow_sampler)
{
    uint param = scene_data_block.data.directional_light_count;
    if (sc_directional_lights(param, draw_call) == 0u)
    {
        return float3(0.0);
    }
    if (!((directional_lights.data[0].mask & instances.data[draw_call.instance_index].layer_mask) != 0u))
    {
        return float3(0.0);
    }
    bool _1670 = directional_lights.data[0].bake_mode == 1u;
    bool _1680;
    if (_1670)
    {
        _1680 = (instances.data[draw_call.instance_index].flags & 256u) != 0u;
    }
    else
    {
        _1680 = _1670;
    }
    if (_1680)
    {
        return float3(0.0);
    }
    float4 world = float4(p_world, 1.0);
    float3 vertex0 = float3(dot(scene_data_block.data.view_matrix[0], world), dot(scene_data_block.data.view_matrix[1], world), dot(scene_data_block.data.view_matrix[2], world));
    float3 param_1 = p_world;
    uint param_2 = 0u;
    float3 param_3 = vertex0;
    uint param_4 = 0u;
    float3 param_5 = vertex0;
    return ((float3(directional_lights.data[0].color) * directional_lights.data[0].energy) * sun_visibility(param_1, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, directional_lights, decal_atlas_srgb, light_projector_sampler, directional_shadow_atlas, shadow_sampler)) * (directional_volume_shadow(param_2, param_3, SAMPLER_LINEAR_CLAMP, directional_lights, volume_shadow_texture) * directional_smoke_shadow(param_4, param_5, SAMPLER_LINEAR_CLAMP, directional_lights, smoke_shadow_a, smoke_shadow_b));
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
    float _2535 = m_hair_g(param, param_1);
    float param_2 = sqrt(fast::clamp(0.5 + (0.5 * dot(m_V, m_L)), 0.0, 1.0));
    m_s += float3(((_2535 * 0.25) * m_cos_half_phi) * m_hair_f(param_2));
    float m_a = 1.0 / m_n_prime;
    float m_h = m_cos_half_phi * (1.0 + (m_a * (0.60000002384185791015625 - (0.800000011920928955078125 * m_r_cos_phi))));
    float param_3 = m_cos_d * sqrt(fast::clamp(1.0 - (m_h * m_h), 0.0, 1.0));
    float m_f = m_hair_f(param_3);
    float3 m_tp = powr(m_base, float3((0.5 * sqrt(fast::clamp(1.0 - (((m_h * m_h) * m_a) * m_a), 0.0, 1.0))) / m_cos_d));
    float param_4 = 0.5 * m_b;
    float param_5 = (m_sin_l + m_sin_v) - 0.0350000001490116119384765625;
    float _2602 = m_hair_g(param_4, param_5);
    m_s += (m_tp * (((_2602 * exp(((-3.650000095367431640625) * m_r_cos_phi) - 3.980000019073486328125)) * (1.0 - m_f)) * (1.0 - m_f)));
    float param_6 = 0.5 * m_cos_d;
    m_f = m_hair_f(param_6);
    m_tp = powr(m_base, float3(0.800000011920928955078125 / m_cos_d));
    float param_7 = 2.0 * m_b;
    float param_8 = (m_sin_l + m_sin_v) - 0.14000000059604644775390625;
    float _2638 = m_hair_g(param_7, param_8);
    m_s += (m_tp * ((((_2638 * exp((17.0 * m_r_cos_phi) - 16.7800006866455078125)) * (1.0 - m_f)) * (1.0 - m_f)) * m_f));
    float3 m_vn = m_V - (m_T * m_sin_v);
    float3 _2669;
    if (dot(m_vn, m_vn) > 9.9999999392252902907785028219223e-09)
    {
        _2669 = fast::normalize(m_vn);
    }
    else
    {
        _2669 = m_V;
    }
    m_vn = _2669;
    float m_wrap = fast::clamp((dot(m_vn, m_L) + 1.0) * 0.25, 0.0, 1.0);
    float m_scatter = 0.3183098733425140380859375 * mix(m_wrap, 1.0 - abs(m_sin_l), 0.3300000131130218505859375);
    float m_luma = fast::max(dot(m_base, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)), 9.9999997473787516355514526367188e-05);
    m_s += ((sqrt(m_base) * m_scatter) * powr(m_base / float3(m_luma), float3(1.0 - m_shadow)));
    return fast::max(m_s, float3(0.0));
}

static inline __attribute__((always_inline))
bool sc_use_sdfgi(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 1u) != 0u;
}

static inline __attribute__((always_inline))
bool sc_use_ssao(constant DrawCall& draw_call)
{
    return (sc_packed_3(draw_call) & 2u) != 0u;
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
bool sc_sky_in_vertex(constant DrawCall& draw_call)
{
    bool _457 = !sc_use_sdfgi(draw_call);
    bool _462;
    if (_457)
    {
        _462 = !sc_use_ssao(draw_call);
    }
    else
    {
        _462 = _457;
    }
    bool _469;
    if (_462)
    {
        uint param = 8u;
        _469 = sc_reflection_probes(param, draw_call) == 0u;
    }
    else
    {
        _469 = _462;
    }
    return _469;
}

static inline __attribute__((always_inline))
bool sc_scene_use_ambient_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(16)) & 1u) != 0u;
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
    float2 _306;
    if (n.z >= 0.0)
    {
        _306 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _306 = oct_wrap(param);
    }
    n.x = _306.x;
    n.y = _306.y;
    float3 _321 = n;
    float2 _326 = (_321.xy * 0.5) + float2(0.5);
    n.x = _326.x;
    n.y = _326.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _338 = vec3_to_oct(param);
    float2 uv = _338;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
float cloud_sky_visibility(thread const float3& p_world, thread const float& p_ground, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
    bool _1016 = any(uv < float2(0.0));
    bool _1023;
    if (!_1016)
    {
        _1023 = any(uv > float2(1.0));
    }
    else
    {
        _1023 = _1016;
    }
    if (_1023)
    {
        return 1.0;
    }
    float4 m = cloud_sky_texture.sample(SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    return mix(1.0, m.x, fast::clamp((m.z - p_world.y) / fast::max(m.z - p_ground, 1.0), 0.0, 1.0));
}

static inline __attribute__((always_inline))
float cloud_sky_light(thread const float3& p_world, thread const float3& p_cam, constant DrawCall& draw_call, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP)
{
    bool _1050 = sc_clouds_off(draw_call);
    bool _1057;
    if (!_1050)
    {
        _1057 = cloud_sky_data.info.x < 0.5;
    }
    else
    {
        _1057 = _1050;
    }
    if (_1057)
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
float3 vertex_sky_sample(thread const float3& p_world, thread const float3& p_direction, thread const float& p_lod, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> radiance_octmap, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float3 direction = float3(dot(scene_data_block.data.view_matrix[0].xyz, p_direction), dot(scene_data_block.data.view_matrix[1].xyz, p_direction), dot(scene_data_block.data.view_matrix[2].xyz, p_direction));
    direction = scene_data_block.data.radiance_inverse_xform * direction;
    float3 param = direction;
    float2 param_1 = float2(scene_data_block.data.radiance_border_size, 1.0 - (scene_data_block.data.radiance_border_size * 2.0));
    float2 uv = vec3_to_oct_with_border(param, param_1);
    float3 light = radiance_octmap.sample(DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, uv, level(p_lod)).xyz;
    float3 camera = float3(scene_data_block.data.inv_view_matrix[0].w, scene_data_block.data.inv_view_matrix[1].w, scene_data_block.data.inv_view_matrix[2].w);
    float3 param_2 = p_world;
    float3 param_3 = camera;
    return light * (((1.0 * scene_data_block.data.IBL_exposure_normalization) * cloud_sky_light(param_2, param_3, draw_call, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP)) * scene_data_block.data.ambient_light_color_energy.w);
}

static inline __attribute__((always_inline))
float3 vertex_sky_light(thread const float3& p_world, thread const float3& p_normal, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> radiance_octmap, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    bool _1797 = !sc_sky_in_vertex(draw_call);
    bool _1807;
    if (!_1797)
    {
        _1807 = !((scene_data_block.data.flags & 1u) != 0u);
    }
    else
    {
        _1807 = _1797;
    }
    if (_1807)
    {
        return float3(0.0);
    }
    float3 light = scene_data_block.data.ambient_light_color_energy.xyz;
    if (sc_scene_use_ambient_cubemap(draw_call))
    {
        float3 param = p_world;
        float3 param_1 = p_normal;
        float param_2 = 7.0;
        light = mix(light, vertex_sky_sample(param, param_1, param_2, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), float3(scene_data_block.data.ambient_color_sky_mix));
    }
    return light;
}

static inline __attribute__((always_inline))
bool sc_scene_use_reflection_cubemap(constant DrawCall& draw_call)
{
    return ((sc_packed_0(draw_call) >> uint(17)) & 1u) != 0u;
}

static inline __attribute__((always_inline))
float3 vertex_sky_reflection(thread const float3& p_world, thread const float3& p_direction, thread const float& p_roughness, constant DrawCall& draw_call, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> radiance_octmap, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    bool _1834 = !sc_sky_in_vertex(draw_call);
    bool _1840;
    if (!_1834)
    {
        _1840 = !sc_scene_use_reflection_cubemap(draw_call);
    }
    else
    {
        _1840 = _1834;
    }
    if (_1840)
    {
        return float3(0.0);
    }
    float3 param = p_world;
    float3 param_1 = p_direction;
    float param_2 = sqrt(p_roughness) * 7.0;
    return vertex_sky_sample(param, param_1, param_2, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
}

static inline __attribute__((always_inline))
void vertex_shader(thread float3& vertex0, thread float3& normal_highp, thread float3& tangent_highp, thread float3& binormal_highp, thread const uint& instance_index, thread const uint& multimesh_offset, thread const float3x4& in_model_matrix, thread const float4x4& projection_matrix, thread const float4x4& inv_projection_matrix, thread const float3x4& in_view_matrix, thread const float3x4& in_inv_view_matrix, thread const float2& viewport_size, thread const uint& scene_directional_light_count, thread const float4& screen_position_output, thread uint& vertex_assembly_part, thread float& vertex_assembly_scale, constant DrawCall& draw_call, const device InstanceDataBuffer& instances, thread int& vertex_instance_index, constant SceneDataBlock& scene_data_block, constant CloudSkyDataBlock& cloud_sky_data, texture2d<float> cloud_sky_texture, sampler SAMPLER_LINEAR_CLAMP, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler light_projector_sampler, texture3d<float> volume_shadow_texture, texture2d<float> smoke_shadow_a, texture2d<float> smoke_shadow_b, depth2d<float> directional_shadow_atlas, sampler shadow_sampler, texture2d<float> radiance_octmap, sampler DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> m_card_data, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_hair_deep_shadow, texture2d<float> m_hair_previous_positions, texture2d<float> m_hair_positions, const device Transforms& transforms, const device AssemblyParts& assembly_parts, thread float2& uv_interp, thread float2& uv_attrib, thread float& m_strand_seed, thread float4& custom0_attrib, thread float4& custom1_attrib, thread float& m_strand_across, thread float& m_strand_half_px, thread float& m_strand_drawn_px, thread float3& m_strand_tangent, thread float4& m_dom_trans, thread float4& m_dom_past, thread float3& m_point_light, thread float3& vertex_interp, thread float3& normal_interp, thread float3& tangent_interp, thread float3& binormal_interp, thread float4& gl_Position)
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
    if (sc_multimesh(draw_call))
    {
        uint stride = multimesh_stride(draw_call);
        uint offset = stride * (uint(vertex_instance_index) + multimesh_offset);
        float4x4 matrix;
        if (sc_multimesh_format_2d(draw_call))
        {
            matrix = float4x4(float4(transforms.data[offset + 0u]), float4(transforms.data[offset + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
            offset += 2u;
        }
        else
        {
            matrix = float4x4(float4(transforms.data[offset + 0u]), float4(transforms.data[offset + 1u]), float4(transforms.data[offset + 2u]), float4(0.0, 0.0, 0.0, 1.0));
            offset += 3u;
        }
        if (sc_multimesh_has_color(draw_call))
        {
            offset++;
        }
        if (sc_multimesh_has_custom_data(draw_call))
        {
            instance_custom = transforms.data[offset];
        }
        bool _3007 = sc_assembly(draw_call);
        bool _3015;
        if (_3007)
        {
            _3015 = (draw_call.assembly & 536870912u) != 0u;
        }
        else
        {
            _3015 = _3007;
        }
        if (_3015)
        {
            assembly_part_matrix = transpose(matrix);
        }
        else
        {
            assembly_matrix = model_matrix * transpose(matrix);
            assembly_custom = instance_custom;
        }
        uint _3027;
        if (sc_assembly(draw_call))
        {
            _3027 = draw_call.assembly & 16777215u;
        }
        else
        {
            _3027 = 0u;
        }
        if (_3027 != 0u)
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
            float4 _3118;
            if ((draw_call.assembly & 268435456u) != 0u)
            {
                _3118 = assembly_parts.data[o];
            }
            else
            {
                _3118 = float4(0.0);
            }
            instance_custom = _3118;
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
    float4 m_here = m_hair_point(param, SAMPLER_NEAREST_CLAMP, material, m_hair_previous_positions, m_hair_positions);
    float param_1 = custom0_attrib.y;
    float4 m_before = m_hair_point(param_1, SAMPLER_NEAREST_CLAMP, material, m_hair_previous_positions, m_hair_positions);
    float param_2 = custom0_attrib.z;
    float4 m_after = m_hair_point(param_2, SAMPLER_NEAREST_CLAMP, material, m_hair_previous_positions, m_hair_positions);
    bool m_card_strand = m_here.w > 3.5;
    bool m_lod_dropped = m_here.w > 1.5;
    float _3259;
    if (m_card_strand)
    {
        _3259 = m_here.w - 4.0;
    }
    else
    {
        float _3268;
        if (m_lod_dropped)
        {
            _3268 = m_here.w - 2.0;
        }
        else
        {
            _3268 = m_here.w;
        }
        _3259 = _3268;
    }
    float m_along = _3259;
    float3 m_p = m_here.xyz;
    float3 _3286;
    if (m_after.w < 0.0)
    {
        _3286 = m_p;
    }
    else
    {
        _3286 = m_after.xyz;
    }
    float3 _3297;
    if (m_before.w < 0.0)
    {
        _3297 = m_p;
    }
    else
    {
        _3297 = m_before.xyz;
    }
    float3 m_t = _3286 - _3297;
    float3 _3311;
    if (dot(m_t, m_t) > 9.9999998245167004418121337039338e-15)
    {
        _3311 = fast::normalize(m_t);
    }
    else
    {
        _3311 = float3(0.0, 1.0, 0.0);
    }
    m_t = _3311;
    float3 m_a = fast::normalize(cross(m_t, (abs(m_t.y) < 0.89999997615814208984375) ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0)));
    float3 _3335;
    if (custom1_attrib.w > 0.5)
    {
        _3335 = cross(m_t, m_a);
    }
    else
    {
        _3335 = m_a;
    }
    float3 m_across = _3335;
    float _3349;
    if ((m_along < 0.0) || m_card_strand)
    {
        _3349 = 0.0;
    }
    else
    {
        _3349 = (0.5 * mix(material.m_root_width, material.m_tip_width, m_along)) * material.m_screen_width_scale;
    }
    float m_half_width = _3349;
    if ((material.m_thick_px > 0.0) && (m_half_width > 0.0))
    {
        int m_i = int(custom0_attrib.x + 0.5);
        float m_pw = m_hair_previous_positions.read(uint2(int2(spvSMod(m_i, material.m_texture_width), m_i / material.m_texture_width)), 0).w;
        int _3396;
        if (m_pw > 6.5)
        {
            _3396 = int(floor((m_pw + 1.5) / 8.0)) - 1;
        }
        else
        {
            _3396 = -1;
        }
        int m_clump = _3396;
        bool _3409 = m_clump >= 0;
        bool _3425;
        if (_3409)
        {
            int param_3 = m_clump;
            int param_4 = int((m_along * float(material.m_card_samples - 1)) + 0.5);
            _3425 = m_clump_pixels(param_3, param_4, m_card_data, SAMPLER_NEAREST_CLAMP, material) <= 2.0;
        }
        else
        {
            _3425 = _3409;
        }
        if (_3425)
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
    bool _3477 = (((material.m_dom_maps > 0) && true) && true) && true;
    bool _3483;
    if (_3477)
    {
        _3483 = custom1_attrib.w < 0.5;
    }
    else
    {
        _3483 = _3477;
    }
    if (_3483)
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
        float3 _3531;
        if (projection_matrix[3].w > 0.5)
        {
            _3531 = float3(0.0, 0.0, -1.0);
        }
        else
        {
            _3531 = fast::normalize(m_pv);
        }
        float3 m_eye = _3531;
        float3 m_right = cross(m_tv, m_eye);
        float3 _3548;
        if (dot(m_right, m_right) > 9.9999999600419720025001879548654e-13)
        {
            _3548 = fast::normalize(m_right);
        }
        else
        {
            _3548 = fast::normalize(cross(m_tv, float3(0.0, 1.0, 0.0)));
        }
        m_right = _3548;
        float4 m_clip = projection_matrix * float4(m_pv, 1.0);
        float m_px = (2.0 * m_clip.w) / fast::max(abs(projection_matrix[1].y) * read_viewport_size.y, 9.9999999747524270787835121154785e-07);
        float m_grow = fast::min(0.709999978542327880859375 * m_px, 0.00999999977648258209228515625);
        float _3585;
        if (m_lod_dropped)
        {
            _3585 = 0.0;
        }
        else
        {
            _3585 = m_half_width * material.m_lod_width_scale;
        }
        m_half_width = _3585;
        float _3597;
        if (m_half_width > 0.0)
        {
            _3597 = m_half_width + m_grow;
        }
        else
        {
            _3597 = 0.0;
        }
        float m_drawn = _3597;
        m_strand_half_px = m_half_width / m_px;
        m_strand_drawn_px = fast::max(m_drawn / m_px, 9.9999999747524270787835121154785e-07);
        float m_side = (custom1_attrib.w > 0.5) ? 0.0 : m_strand_across;
        position = projection_matrix * float4(m_pv + (m_right * (m_drawn * m_side)), 1.0);
        normal_highp = fast::normalize(transpose(float3x3(modelview[0].xyz, modelview[1].xyz, modelview[2].xyz)) * cross(m_tv, m_right));
        tangent_highp = fast::normalize(transpose(float3x3(modelview[0].xyz, modelview[1].xyz, modelview[2].xyz)) * m_right);
        if ((((m_drawn > 0.0) && (m_side != 0.0)) && true) && true)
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
            float3 m_sun = vertex_sun_direction(scene_data_block, directional_lights);
            float m_through = 1.0;
            float m_past = 0.0;
            float _3766;
            for (int m_k = 0; m_k < 4; m_k++)
            {
                bool _3726 = m_k < material.m_dom_maps;
                bool _3733;
                if (_3726)
                {
                    _3733 = m_k != material.m_dom_snow_slot;
                }
                else
                {
                    _3733 = _3726;
                }
                bool _3742;
                if (_3733)
                {
                    _3742 = material.m_dom_slot[(m_k * 4) + 1].w < 0.5;
                }
                else
                {
                    _3742 = _3733;
                }
                bool _3755;
                if (_3742)
                {
                    _3755 = dot(m_sun, material.m_dom_slot[(m_k * 4) + 3].xyz) > 0.999000012874603271484375;
                }
                else
                {
                    _3755 = _3742;
                }
                if (_3755)
                {
                    m_through = fast::clamp(m_dom_trans[m_k], 0.0, 1.0);
                    if (m_dom_past[m_k] >= 0.0)
                    {
                        _3766 = m_dom_past[m_k] + 0.004999999888241291046142578125;
                    }
                    else
                    {
                        _3766 = 0.0;
                    }
                    m_past = _3766;
                    break;
                }
            }
            if (m_through > 0.0)
            {
                float3 param_12 = m_world + (m_sun * m_past);
                float3 m_light = vertex_sun_light(param_12, draw_call, instances, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, directional_lights, decal_atlas_srgb, light_projector_sampler, volume_shadow_texture, smoke_shadow_a, smoke_shadow_b, directional_shadow_atlas, shadow_sampler);
                if (any(m_light != float3(0.0)))
                {
                    float3 param_13 = m_tangent;
                    float3 param_14 = m_mass;
                    float3 param_15 = m_sun;
                    float3 param_16 = m_view;
                    float param_17 = m_through;
                    float param_18;
                    float3 _3808 = m_hair_scatter(param_13, param_14, param_15, param_16, param_17, param_18, material);
                    float m_cos_phi = param_18;
                    m_point_light = (_3808 * m_light) * m_through;
                }
            }
            float m_rough = material.m_fibre_roughness.x;
            float3 param_19 = m_world;
            float3 param_20 = m_normal;
            float3 m_ambient = vertex_sky_light(param_19, param_20, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            float3 m_mirrored = mix(reflect(-m_view, m_normal), m_normal, float3(m_rough * m_rough));
            float4 m_fit = (float4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * m_rough) + float4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
            float m_grazing = (fast::min(m_fit.x * m_fit.x, exp2((-9.27999973297119140625) * fast::clamp(dot(m_normal, m_view), 0.0, 1.0))) * m_fit.x) + m_fit.y;
            float2 m_env = (float2(-1.03999996185302734375, 1.03999996185302734375) * m_grazing) + m_fit.zw;
            float m_reflected = ((m_env.x * 0.039999999105930328369140625) + m_env.y) * fast::min(8.0 * dot(m_ambient, float3(0.300000011920928955078125, 0.589999973773956298828125, 0.10999999940395355224609375)), 1.0);
            float3 param_21 = m_world;
            float3 param_22 = m_mirrored;
            float param_23 = m_rough;
            m_point_light += ((m_ambient * m_mass) + (vertex_sky_reflection(param_21, param_22, param_23, draw_call, scene_data_block, cloud_sky_data, cloud_sky_texture, SAMPLER_LINEAR_CLAMP, radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP) * m_reflected));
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
}

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant DrawCall& draw_call [[buffer(4)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    float global_shadow_texel = 0.0;
    uint vertex_assembly_part = 0u;
    float vertex_assembly_scale = 1.0;
    int vertex_instance_index;
    cull_list_resolve(global_shadow_texel, vertex_assembly_part, vertex_assembly_scale, draw_call, gl_InstanceIndex, (*spvDescriptorSet1.instances), (*spvDescriptorSet1.cull_lists), vertex_instance_index, out.record_fade_interp, (*spvDescriptorSet1.scene_data_block));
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
    float4x4 param_15 = (*spvDescriptorSet1.scene_data_block).data.projection_matrix;
    float4x4 param_16 = (*spvDescriptorSet1.scene_data_block).data.inv_projection_matrix;
    float3x4 param_17 = (*spvDescriptorSet1.scene_data_block).data.view_matrix;
    float3x4 param_18 = (*spvDescriptorSet1.scene_data_block).data.inv_view_matrix;
    float2 param_19 = (*spvDescriptorSet1.scene_data_block).data.viewport_size;
    uint param_20 = (*spvDescriptorSet1.scene_data_block).data.directional_light_count;
    float4 param_21;
    vertex_shader(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, vertex_assembly_part, vertex_assembly_scale, draw_call, (*spvDescriptorSet1.instances), vertex_instance_index, (*spvDescriptorSet1.scene_data_block), (*spvDescriptorSet0.cloud_sky_data), spvDescriptorSet0.cloud_sky_texture, spvDescriptorSet1.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet1.light_projector_sampler, spvDescriptorSet0.volume_shadow_texture, spvDescriptorSet0.smoke_shadow_a, spvDescriptorSet0.smoke_shadow_b, spvDescriptorSet1.directional_shadow_atlas, spvDescriptorSet0.shadow_sampler, spvDescriptorSet1.radiance_octmap, spvDescriptorSet0.DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet3.m_card_data, spvDescriptorSet1.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet3.material), spvDescriptorSet3.m_hair_deep_shadow, spvDescriptorSet3.m_hair_previous_positions, spvDescriptorSet3.m_hair_positions, (*spvDescriptorSet2.transforms), (*spvDescriptorSet2.assembly_parts), out.uv_interp, in.uv_attrib, out.m_strand_seed, in.custom0_attrib, in.custom1_attrib, out.m_strand_across, out.m_strand_half_px, out.m_strand_drawn_px, out.m_strand_tangent, out.m_dom_trans, out.m_dom_past, out.m_point_light, out.vertex_interp, out.normal_interp, out.tangent_interp, out.binormal_interp, out.gl_Position);
    float4 screen_position = param_21;
    float3 previous_vertex_unused;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

