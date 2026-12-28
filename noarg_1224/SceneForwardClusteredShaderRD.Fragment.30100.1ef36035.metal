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

struct GlobalShaderUniformData
{
    float4 data[1];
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
    float2 uv2_interp [[user(locn4)]];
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
void cluster_get_item_range(thread const uint& p_offset, thread uint& item_min, thread uint& item_max, thread uint& item_from, thread uint& item_to, const device ClusterBuffer& __restrict cluster_buffer)
{
    uint item_min_max = cluster_buffer.data[p_offset];
    item_min = item_min_max & 65535u;
    item_max = item_min_max >> uint(16);
    item_from = item_min >> uint(5);
    uint _260;
    if (item_max == 0u)
    {
        _260 = 0u;
    }
    else
    {
        _260 = ((item_max - 1u) >> uint(5)) + 1u;
    }
    item_to = _260;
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
void fragment_shader(thread const SceneData& scene_data, thread float& global_shadow_texel, constant SceneDataBlock& scene_data_block, const device ClusterBuffer& __restrict cluster_buffer, thread uint& instance_index_interp, thread float4& gl_FragCoord, thread float3& vertex_interp, const device InstanceDataBuffer& __restrict instances, thread float3& normal_interp, thread float2& uv2_interp, constant ImplementationDataBlock& implementation_data_block, const device Decals& __restrict decals, texture2d<float> decal_atlas_srgb, sampler decal_sampler, texture2d<float> decal_atlas, thread float4& diffuse_buffer, thread float4& specular_buffer, thread float4& screen_position, thread float4& prev_screen_position, thread float4& motion_vector)
{
    global_shadow_texel = scene_data.shadow_texel;
    uint instance_index = instance_index_interp & 16777215u;
    uint record_fade = instance_index_interp >> 24u;
    bool _312 = record_fade != 0u;
    bool _317;
    if (_312)
    {
        _317 = !prepass_cut_done();
    }
    else
    {
        _317 = _312;
    }
    if (_317)
    {
        float share = float(record_fade & 127u) / 127.0;
        float threshold = fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
        bool _346;
        if ((record_fade & 128u) != 0u)
        {
            _346 = threshold >= share;
        }
        else
        {
            _346 = threshold < share;
        }
        if (_346)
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
    float2 uv2 = uv2_interp;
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
    albedo_highp = float3(0.4000000059604644775390625, 0.800000011920928955078125, 0.800000011920928955078125);
    alpha_highp = 0.100000001490116119384765625;
    float roughness = roughness_highp;
    float metallic = metallic_highp;
    float3 albedo = albedo_highp;
    float alpha = alpha_highp;
    float3 normal = normal_highp;
    float3 view = view_highp;
    float3 geo_normal = fast::normalize(normal);
    normal = geo_normal;
    uint2 cluster_pos = uint2(gl_FragCoord.xy * implementation_data_block.data.frag_coord_scale) >> uint2(implementation_data_block.data.cluster_shift);
    uint cluster_offset = ((implementation_data_block.data.cluster_width * cluster_pos.y) + cluster_pos.x) * (implementation_data_block.data.max_cluster_element_count_div_32 + 32u);
    uint cluster_z = uint(fast::clamp(((-vertex0.z) / scene_data.z_far) * 32.0, 0.0, 31.0));
    float3 vertex_ddx = dfdx(vertex0);
    float3 vertex_ddy = dfdy(vertex0);
    uint cluster_decal_offset = cluster_offset + (implementation_data_block.data.cluster_type_size * 3u);
    uint param = (cluster_decal_offset + implementation_data_block.data.max_cluster_element_count_div_32) + cluster_z;
    uint param_1;
    uint param_2;
    uint param_3;
    uint param_4;
    cluster_get_item_range(param, param_1, param_2, param_3, param_4, cluster_buffer);
    uint item_min = param_1;
    uint item_max = param_2;
    uint item_from = param_3;
    uint item_to = param_4;
    item_from = spvSubgroupBroadcastFirst(simd_min(item_from));
    item_to = spvSubgroupBroadcastFirst(simd_max(item_to));
    float _841;
    float _855;
    float4 decal_albedo;
    float3 decal_normal;
    float3 decal_orm;
    for (uint word = item_to; word > item_from; word--)
    {
        uint i = word - 1u;
        uint mask = cluster_buffer.data[cluster_decal_offset + i];
        uint param_5 = i;
        uint param_6 = item_min;
        uint param_7 = item_max;
        mask &= cluster_get_range_clip_mask(param_5, param_6, param_7);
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
            bool _826 = any(uv_local < float3(0.0, -1.0, 0.0));
            bool _833;
            if (!_826)
            {
                _833 = any(uv_local > float3(1.0));
            }
            else
            {
                _833 = _826;
            }
            if (_833)
            {
                continue;
            }
            if (uv_local.y > 0.0)
            {
                _841 = uv_local.y;
            }
            else
            {
                _841 = -uv_local.y;
            }
            if (uv_local.y > 0.0)
            {
                _855 = decals.data[decal_index].upper_fade;
            }
            else
            {
                _855 = decals.data[decal_index].lower_fade;
            }
            float fade = powr(1.0 - _841, _855);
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
                    float3 _1058 = decal_normal;
                    float2 _1064 = (_1058.xy * float2(2.0, -2.0)) - float2(1.0, -1.0);
                    decal_normal.x = _1064.x;
                    decal_normal.y = _1064.y;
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
    diffuse_light *= albedo;
    diffuse_light *= ao;
    direct_specular_light *= ao;
    diffuse_light *= (1.0 - metallic);
    ambient_light *= (1.0 - metallic);
    diffuse_buffer = float4(albedo, 0.0);
    specular_buffer = float4(0.0);
    float2 position_clip = (screen_position.xy / float2(screen_position.w)) - scene_data.taa_jitter;
    float2 prev_position_clip = (prev_screen_position.xy / float2(prev_screen_position.w)) - scene_data_block.prev_data.taa_jitter;
    float2 position_uv = position_clip * float2(0.5);
    float2 prev_position_uv = prev_position_clip * float2(0.5);
    motion_vector = float4(prev_position_uv - position_uv, 0.0, fast::clamp(alpha, 0.0, 1.0));
    float2 view_uv = (gl_FragCoord.xy * implementation_data_block.data.frag_coord_scale) * scene_data.screen_pixel_size;
    float2 off_pixel = abs((((screen_position.xy / float2(screen_position.w)) * 0.5) + float2(0.5)) - view_uv);
    if (!all(off_pixel < (scene_data.screen_pixel_size * (2.0 * implementation_data_block.data.frag_coord_scale))))
    {
        SceneData param_8 = scene_data;
        float2 param_9 = view_uv;
        float param_10 = gl_FragCoord.z;
        motion_vector = float4(camera_motion(param_8, param_9, param_10, scene_data_block), 0.0, 0.0);
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant SceneDataBlock& scene_data_block [[buffer(0)]], const device InstanceDataBuffer& __restrict instances [[buffer(2)]], constant ImplementationDataBlock& implementation_data_block [[buffer(6)]], const device ClusterBuffer& __restrict cluster_buffer [[buffer(7)]], const device Decals& __restrict decals [[buffer(8)]], texture2d<float> decal_atlas [[texture(0)]], texture2d<float> decal_atlas_srgb [[texture(1)]], sampler decal_sampler [[sampler(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float global_shadow_texel = 0.0;
    bool peel_layer_seen = false;
    float positional_shadow_offset = 0.0;
    bool peel_dropped = false;
    if ((scene_data_block.data.flags & 22528u) != 0u)
    {
        discard_fragment();
    }
    SceneData _1436;
    _1436.projection_matrix = scene_data_block.data.projection_matrix;
    _1436.inv_projection_matrix = scene_data_block.data.inv_projection_matrix;
    _1436.inv_view_matrix = scene_data_block.data.inv_view_matrix;
    _1436.view_matrix = scene_data_block.data.view_matrix;
    _1436.projection_matrix_view[0] = scene_data_block.data.projection_matrix_view[0];
    _1436.projection_matrix_view[1] = scene_data_block.data.projection_matrix_view[1];
    _1436.inv_projection_matrix_view[0] = scene_data_block.data.inv_projection_matrix_view[0];
    _1436.inv_projection_matrix_view[1] = scene_data_block.data.inv_projection_matrix_view[1];
    _1436.eye_offset[0] = scene_data_block.data.eye_offset[0];
    _1436.eye_offset[1] = scene_data_block.data.eye_offset[1];
    _1436.main_cam_inv_view_matrix = scene_data_block.data.main_cam_inv_view_matrix;
    _1436.viewport_size = scene_data_block.data.viewport_size;
    _1436.screen_pixel_size = scene_data_block.data.screen_pixel_size;
    _1436.directional_penumbra_shadow_kernel[0] = scene_data_block.data.directional_penumbra_shadow_kernel[0];
    _1436.directional_penumbra_shadow_kernel[1] = scene_data_block.data.directional_penumbra_shadow_kernel[1];
    _1436.directional_penumbra_shadow_kernel[2] = scene_data_block.data.directional_penumbra_shadow_kernel[2];
    _1436.directional_penumbra_shadow_kernel[3] = scene_data_block.data.directional_penumbra_shadow_kernel[3];
    _1436.directional_penumbra_shadow_kernel[4] = scene_data_block.data.directional_penumbra_shadow_kernel[4];
    _1436.directional_penumbra_shadow_kernel[5] = scene_data_block.data.directional_penumbra_shadow_kernel[5];
    _1436.directional_penumbra_shadow_kernel[6] = scene_data_block.data.directional_penumbra_shadow_kernel[6];
    _1436.directional_penumbra_shadow_kernel[7] = scene_data_block.data.directional_penumbra_shadow_kernel[7];
    _1436.directional_penumbra_shadow_kernel[8] = scene_data_block.data.directional_penumbra_shadow_kernel[8];
    _1436.directional_penumbra_shadow_kernel[9] = scene_data_block.data.directional_penumbra_shadow_kernel[9];
    _1436.directional_penumbra_shadow_kernel[10] = scene_data_block.data.directional_penumbra_shadow_kernel[10];
    _1436.directional_penumbra_shadow_kernel[11] = scene_data_block.data.directional_penumbra_shadow_kernel[11];
    _1436.directional_penumbra_shadow_kernel[12] = scene_data_block.data.directional_penumbra_shadow_kernel[12];
    _1436.directional_penumbra_shadow_kernel[13] = scene_data_block.data.directional_penumbra_shadow_kernel[13];
    _1436.directional_penumbra_shadow_kernel[14] = scene_data_block.data.directional_penumbra_shadow_kernel[14];
    _1436.directional_penumbra_shadow_kernel[15] = scene_data_block.data.directional_penumbra_shadow_kernel[15];
    _1436.directional_penumbra_shadow_kernel[16] = scene_data_block.data.directional_penumbra_shadow_kernel[16];
    _1436.directional_penumbra_shadow_kernel[17] = scene_data_block.data.directional_penumbra_shadow_kernel[17];
    _1436.directional_penumbra_shadow_kernel[18] = scene_data_block.data.directional_penumbra_shadow_kernel[18];
    _1436.directional_penumbra_shadow_kernel[19] = scene_data_block.data.directional_penumbra_shadow_kernel[19];
    _1436.directional_penumbra_shadow_kernel[20] = scene_data_block.data.directional_penumbra_shadow_kernel[20];
    _1436.directional_penumbra_shadow_kernel[21] = scene_data_block.data.directional_penumbra_shadow_kernel[21];
    _1436.directional_penumbra_shadow_kernel[22] = scene_data_block.data.directional_penumbra_shadow_kernel[22];
    _1436.directional_penumbra_shadow_kernel[23] = scene_data_block.data.directional_penumbra_shadow_kernel[23];
    _1436.directional_penumbra_shadow_kernel[24] = scene_data_block.data.directional_penumbra_shadow_kernel[24];
    _1436.directional_penumbra_shadow_kernel[25] = scene_data_block.data.directional_penumbra_shadow_kernel[25];
    _1436.directional_penumbra_shadow_kernel[26] = scene_data_block.data.directional_penumbra_shadow_kernel[26];
    _1436.directional_penumbra_shadow_kernel[27] = scene_data_block.data.directional_penumbra_shadow_kernel[27];
    _1436.directional_penumbra_shadow_kernel[28] = scene_data_block.data.directional_penumbra_shadow_kernel[28];
    _1436.directional_penumbra_shadow_kernel[29] = scene_data_block.data.directional_penumbra_shadow_kernel[29];
    _1436.directional_penumbra_shadow_kernel[30] = scene_data_block.data.directional_penumbra_shadow_kernel[30];
    _1436.directional_penumbra_shadow_kernel[31] = scene_data_block.data.directional_penumbra_shadow_kernel[31];
    _1436.directional_soft_shadow_kernel[0] = scene_data_block.data.directional_soft_shadow_kernel[0];
    _1436.directional_soft_shadow_kernel[1] = scene_data_block.data.directional_soft_shadow_kernel[1];
    _1436.directional_soft_shadow_kernel[2] = scene_data_block.data.directional_soft_shadow_kernel[2];
    _1436.directional_soft_shadow_kernel[3] = scene_data_block.data.directional_soft_shadow_kernel[3];
    _1436.directional_soft_shadow_kernel[4] = scene_data_block.data.directional_soft_shadow_kernel[4];
    _1436.directional_soft_shadow_kernel[5] = scene_data_block.data.directional_soft_shadow_kernel[5];
    _1436.directional_soft_shadow_kernel[6] = scene_data_block.data.directional_soft_shadow_kernel[6];
    _1436.directional_soft_shadow_kernel[7] = scene_data_block.data.directional_soft_shadow_kernel[7];
    _1436.directional_soft_shadow_kernel[8] = scene_data_block.data.directional_soft_shadow_kernel[8];
    _1436.directional_soft_shadow_kernel[9] = scene_data_block.data.directional_soft_shadow_kernel[9];
    _1436.directional_soft_shadow_kernel[10] = scene_data_block.data.directional_soft_shadow_kernel[10];
    _1436.directional_soft_shadow_kernel[11] = scene_data_block.data.directional_soft_shadow_kernel[11];
    _1436.directional_soft_shadow_kernel[12] = scene_data_block.data.directional_soft_shadow_kernel[12];
    _1436.directional_soft_shadow_kernel[13] = scene_data_block.data.directional_soft_shadow_kernel[13];
    _1436.directional_soft_shadow_kernel[14] = scene_data_block.data.directional_soft_shadow_kernel[14];
    _1436.directional_soft_shadow_kernel[15] = scene_data_block.data.directional_soft_shadow_kernel[15];
    _1436.directional_soft_shadow_kernel[16] = scene_data_block.data.directional_soft_shadow_kernel[16];
    _1436.directional_soft_shadow_kernel[17] = scene_data_block.data.directional_soft_shadow_kernel[17];
    _1436.directional_soft_shadow_kernel[18] = scene_data_block.data.directional_soft_shadow_kernel[18];
    _1436.directional_soft_shadow_kernel[19] = scene_data_block.data.directional_soft_shadow_kernel[19];
    _1436.directional_soft_shadow_kernel[20] = scene_data_block.data.directional_soft_shadow_kernel[20];
    _1436.directional_soft_shadow_kernel[21] = scene_data_block.data.directional_soft_shadow_kernel[21];
    _1436.directional_soft_shadow_kernel[22] = scene_data_block.data.directional_soft_shadow_kernel[22];
    _1436.directional_soft_shadow_kernel[23] = scene_data_block.data.directional_soft_shadow_kernel[23];
    _1436.directional_soft_shadow_kernel[24] = scene_data_block.data.directional_soft_shadow_kernel[24];
    _1436.directional_soft_shadow_kernel[25] = scene_data_block.data.directional_soft_shadow_kernel[25];
    _1436.directional_soft_shadow_kernel[26] = scene_data_block.data.directional_soft_shadow_kernel[26];
    _1436.directional_soft_shadow_kernel[27] = scene_data_block.data.directional_soft_shadow_kernel[27];
    _1436.directional_soft_shadow_kernel[28] = scene_data_block.data.directional_soft_shadow_kernel[28];
    _1436.directional_soft_shadow_kernel[29] = scene_data_block.data.directional_soft_shadow_kernel[29];
    _1436.directional_soft_shadow_kernel[30] = scene_data_block.data.directional_soft_shadow_kernel[30];
    _1436.directional_soft_shadow_kernel[31] = scene_data_block.data.directional_soft_shadow_kernel[31];
    _1436.penumbra_shadow_kernel[0] = scene_data_block.data.penumbra_shadow_kernel[0];
    _1436.penumbra_shadow_kernel[1] = scene_data_block.data.penumbra_shadow_kernel[1];
    _1436.penumbra_shadow_kernel[2] = scene_data_block.data.penumbra_shadow_kernel[2];
    _1436.penumbra_shadow_kernel[3] = scene_data_block.data.penumbra_shadow_kernel[3];
    _1436.penumbra_shadow_kernel[4] = scene_data_block.data.penumbra_shadow_kernel[4];
    _1436.penumbra_shadow_kernel[5] = scene_data_block.data.penumbra_shadow_kernel[5];
    _1436.penumbra_shadow_kernel[6] = scene_data_block.data.penumbra_shadow_kernel[6];
    _1436.penumbra_shadow_kernel[7] = scene_data_block.data.penumbra_shadow_kernel[7];
    _1436.penumbra_shadow_kernel[8] = scene_data_block.data.penumbra_shadow_kernel[8];
    _1436.penumbra_shadow_kernel[9] = scene_data_block.data.penumbra_shadow_kernel[9];
    _1436.penumbra_shadow_kernel[10] = scene_data_block.data.penumbra_shadow_kernel[10];
    _1436.penumbra_shadow_kernel[11] = scene_data_block.data.penumbra_shadow_kernel[11];
    _1436.penumbra_shadow_kernel[12] = scene_data_block.data.penumbra_shadow_kernel[12];
    _1436.penumbra_shadow_kernel[13] = scene_data_block.data.penumbra_shadow_kernel[13];
    _1436.penumbra_shadow_kernel[14] = scene_data_block.data.penumbra_shadow_kernel[14];
    _1436.penumbra_shadow_kernel[15] = scene_data_block.data.penumbra_shadow_kernel[15];
    _1436.penumbra_shadow_kernel[16] = scene_data_block.data.penumbra_shadow_kernel[16];
    _1436.penumbra_shadow_kernel[17] = scene_data_block.data.penumbra_shadow_kernel[17];
    _1436.penumbra_shadow_kernel[18] = scene_data_block.data.penumbra_shadow_kernel[18];
    _1436.penumbra_shadow_kernel[19] = scene_data_block.data.penumbra_shadow_kernel[19];
    _1436.penumbra_shadow_kernel[20] = scene_data_block.data.penumbra_shadow_kernel[20];
    _1436.penumbra_shadow_kernel[21] = scene_data_block.data.penumbra_shadow_kernel[21];
    _1436.penumbra_shadow_kernel[22] = scene_data_block.data.penumbra_shadow_kernel[22];
    _1436.penumbra_shadow_kernel[23] = scene_data_block.data.penumbra_shadow_kernel[23];
    _1436.penumbra_shadow_kernel[24] = scene_data_block.data.penumbra_shadow_kernel[24];
    _1436.penumbra_shadow_kernel[25] = scene_data_block.data.penumbra_shadow_kernel[25];
    _1436.penumbra_shadow_kernel[26] = scene_data_block.data.penumbra_shadow_kernel[26];
    _1436.penumbra_shadow_kernel[27] = scene_data_block.data.penumbra_shadow_kernel[27];
    _1436.penumbra_shadow_kernel[28] = scene_data_block.data.penumbra_shadow_kernel[28];
    _1436.penumbra_shadow_kernel[29] = scene_data_block.data.penumbra_shadow_kernel[29];
    _1436.penumbra_shadow_kernel[30] = scene_data_block.data.penumbra_shadow_kernel[30];
    _1436.penumbra_shadow_kernel[31] = scene_data_block.data.penumbra_shadow_kernel[31];
    _1436.soft_shadow_kernel[0] = scene_data_block.data.soft_shadow_kernel[0];
    _1436.soft_shadow_kernel[1] = scene_data_block.data.soft_shadow_kernel[1];
    _1436.soft_shadow_kernel[2] = scene_data_block.data.soft_shadow_kernel[2];
    _1436.soft_shadow_kernel[3] = scene_data_block.data.soft_shadow_kernel[3];
    _1436.soft_shadow_kernel[4] = scene_data_block.data.soft_shadow_kernel[4];
    _1436.soft_shadow_kernel[5] = scene_data_block.data.soft_shadow_kernel[5];
    _1436.soft_shadow_kernel[6] = scene_data_block.data.soft_shadow_kernel[6];
    _1436.soft_shadow_kernel[7] = scene_data_block.data.soft_shadow_kernel[7];
    _1436.soft_shadow_kernel[8] = scene_data_block.data.soft_shadow_kernel[8];
    _1436.soft_shadow_kernel[9] = scene_data_block.data.soft_shadow_kernel[9];
    _1436.soft_shadow_kernel[10] = scene_data_block.data.soft_shadow_kernel[10];
    _1436.soft_shadow_kernel[11] = scene_data_block.data.soft_shadow_kernel[11];
    _1436.soft_shadow_kernel[12] = scene_data_block.data.soft_shadow_kernel[12];
    _1436.soft_shadow_kernel[13] = scene_data_block.data.soft_shadow_kernel[13];
    _1436.soft_shadow_kernel[14] = scene_data_block.data.soft_shadow_kernel[14];
    _1436.soft_shadow_kernel[15] = scene_data_block.data.soft_shadow_kernel[15];
    _1436.soft_shadow_kernel[16] = scene_data_block.data.soft_shadow_kernel[16];
    _1436.soft_shadow_kernel[17] = scene_data_block.data.soft_shadow_kernel[17];
    _1436.soft_shadow_kernel[18] = scene_data_block.data.soft_shadow_kernel[18];
    _1436.soft_shadow_kernel[19] = scene_data_block.data.soft_shadow_kernel[19];
    _1436.soft_shadow_kernel[20] = scene_data_block.data.soft_shadow_kernel[20];
    _1436.soft_shadow_kernel[21] = scene_data_block.data.soft_shadow_kernel[21];
    _1436.soft_shadow_kernel[22] = scene_data_block.data.soft_shadow_kernel[22];
    _1436.soft_shadow_kernel[23] = scene_data_block.data.soft_shadow_kernel[23];
    _1436.soft_shadow_kernel[24] = scene_data_block.data.soft_shadow_kernel[24];
    _1436.soft_shadow_kernel[25] = scene_data_block.data.soft_shadow_kernel[25];
    _1436.soft_shadow_kernel[26] = scene_data_block.data.soft_shadow_kernel[26];
    _1436.soft_shadow_kernel[27] = scene_data_block.data.soft_shadow_kernel[27];
    _1436.soft_shadow_kernel[28] = scene_data_block.data.soft_shadow_kernel[28];
    _1436.soft_shadow_kernel[29] = scene_data_block.data.soft_shadow_kernel[29];
    _1436.soft_shadow_kernel[30] = scene_data_block.data.soft_shadow_kernel[30];
    _1436.soft_shadow_kernel[31] = scene_data_block.data.soft_shadow_kernel[31];
    _1436.shadow_atlas_pixel_size = scene_data_block.data.shadow_atlas_pixel_size;
    _1436.directional_shadow_pixel_size = scene_data_block.data.directional_shadow_pixel_size;
    _1436.radiance_pixel_size = scene_data_block.data.radiance_pixel_size;
    _1436.radiance_border_size = scene_data_block.data.radiance_border_size;
    _1436.reflection_atlas_border_size = scene_data_block.data.reflection_atlas_border_size;
    _1436.directional_light_count = scene_data_block.data.directional_light_count;
    _1436.dual_paraboloid_side = scene_data_block.data.dual_paraboloid_side;
    _1436.z_far = scene_data_block.data.z_far;
    _1436.z_near = scene_data_block.data.z_near;
    _1436.roughness_limiter_amount = scene_data_block.data.roughness_limiter_amount;
    _1436.roughness_limiter_limit = scene_data_block.data.roughness_limiter_limit;
    _1436.opaque_prepass_threshold = scene_data_block.data.opaque_prepass_threshold;
    _1436.flags = scene_data_block.data.flags;
    _1436.radiance_inverse_xform = scene_data_block.data.radiance_inverse_xform;
    _1436.ambient_light_color_energy = scene_data_block.data.ambient_light_color_energy;
    _1436.ambient_color_sky_mix = scene_data_block.data.ambient_color_sky_mix;
    _1436.fog_density = scene_data_block.data.fog_density;
    _1436.fog_height = scene_data_block.data.fog_height;
    _1436.fog_height_density = scene_data_block.data.fog_height_density;
    _1436.fog_depth_curve = scene_data_block.data.fog_depth_curve;
    _1436.fog_depth_begin = scene_data_block.data.fog_depth_begin;
    _1436.fog_depth_end = scene_data_block.data.fog_depth_end;
    _1436.fog_sun_scatter = scene_data_block.data.fog_sun_scatter;
    _1436.fog_light_color = float3(scene_data_block.data.fog_light_color);
    _1436.fog_aerial_perspective = scene_data_block.data.fog_aerial_perspective;
    _1436.time = scene_data_block.data.time;
    _1436.taa_frame_count = scene_data_block.data.taa_frame_count;
    _1436.taa_jitter = scene_data_block.data.taa_jitter;
    _1436.emissive_exposure_normalization = scene_data_block.data.emissive_exposure_normalization;
    _1436.IBL_exposure_normalization = scene_data_block.data.IBL_exposure_normalization;
    _1436.camera_visible_layers = scene_data_block.data.camera_visible_layers;
    _1436.pass_alpha_multiplier = scene_data_block.data.pass_alpha_multiplier;
    _1436.fog_sky_affect = scene_data_block.data.fog_sky_affect;
    _1436.frame_number = scene_data_block.data.frame_number;
    _1436.fog_height_falloff = scene_data_block.data.fog_height_falloff;
    _1436.fog_height_start = scene_data_block.data.fog_height_start;
    _1436.shadow_texel = scene_data_block.data.shadow_texel;
    _1436.volumetric_fog_inv_length = scene_data_block.data.volumetric_fog_inv_length;
    _1436.volumetric_fog_detail_spread = scene_data_block.data.volumetric_fog_detail_spread;
    _1436.volumetric_fog_sampling = scene_data_block.data.volumetric_fog_sampling;
    _1436.buffer_uv_scale_x = scene_data_block.data.buffer_uv_scale_x;
    _1436.buffer_uv_scale_y = scene_data_block.data.buffer_uv_scale_y;
    _1436.ssao_light_affect = scene_data_block.data.ssao_light_affect;
    _1436.ssao_ao_affect = scene_data_block.data.ssao_ao_affect;
    _1436.dice_spacing_per_metre = scene_data_block.data.dice_spacing_per_metre;
    _1436.dice_spacing = scene_data_block.data.dice_spacing;
    _1436.dice_fade_scale = scene_data_block.data.dice_fade_scale;
    _1436.dice_fade_bias = scene_data_block.data.dice_fade_bias;
    _1436.dice_pixel_per_metre = scene_data_block.data.dice_pixel_per_metre;
    _1436.dice_pixel = scene_data_block.data.dice_pixel;
    _1436.dice_off_view_scale = scene_data_block.data.dice_off_view_scale;
    _1436.thin_caster_push = scene_data_block.data.thin_caster_push;
    _1436.dice_view_sides = scene_data_block.data.dice_view_sides;
    SceneData param = _1436;
    fragment_shader(param, global_shadow_texel, scene_data_block, cluster_buffer, in.instance_index_interp, gl_FragCoord, in.vertex_interp, instances, in.normal_interp, in.uv2_interp, implementation_data_block, decals, decal_atlas_srgb, decal_sampler, decal_atlas, out.diffuse_buffer, out.specular_buffer, in.screen_position, in.prev_screen_position, out.motion_vector);
    if (peel_dropped)
    {
        discard_fragment();
    }
    return out;
}

