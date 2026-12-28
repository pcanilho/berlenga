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

struct Params
{
    float2 fog_frustum_size_begin;
    float2 fog_frustum_size_end;
    float fog_frustum_end;
    float ambient_inject;
    float z_far;
    int filter_axis;
    packed_float3 ambient_color;
    float sky_contribution;
    packed_int3 fog_volume_size;
    uint directional_light_count;
    packed_float3 base_emission;
    float base_density;
    packed_float3 base_scattering;
    float phase_g;
    float detail_spread;
    float gi_inject;
    uint max_voxel_gi_instances;
    uint cluster_type_size;
    float2 screen_size;
    uint cluster_shift;
    uint cluster_width;
    uint max_cluster_element_count_div_32;
    uint use_temporal_reprojection;
    uint temporal_frame;
    float temporal_blend;
    float2 sky_border_size;
    uint ground_ambient;
    float pixel_reach;
    float sky_radiance_scale;
    float pad0;
    float pad1;
    float pad2;
    float3x4 cam_rotation;
    float4x4 to_prev_view;
    float3x3 radiance_inverse_xform;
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

struct spvDescriptorSetBuffer0
{
    texture2d<float> shadow_atlas [[id(0)]];
    texture2d<float> directional_shadow_atlas [[id(1)]];
    const device OmniLights* __restrict omni_lights [[id(2)]];
    const device SpotLights* __restrict spot_lights [[id(3)]];
    const device AreaLights* __restrict area_lights [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    const device ClusterBuffer* __restrict cluster_buffer [[id(6)]];
    sampler linear_sampler [[id(7)]];
    texture3d<float> density_map [[id(8)]];
    texture3d<float, access::write> fog_map [[id(9)]];
    sampler shadow_sampler [[id(10)]];
    constant VoxelGIs* voxel_gi_instances [[id(11)]];
    array<texture3d<float>, 8> voxel_gi_textures [[id(12)]];
    sampler linear_sampler_with_mipmaps [[id(20)]];
    constant Params* params [[id(21)]];
    texture3d<float> prev_density_texture [[id(22)]];
    texture3d<uint> density_only_map [[id(23)]];
    texture3d<uint> light_only_map [[id(24)]];
    texture3d<uint> emissive_only_map [[id(25)]];
    texture2d<float> sky_texture [[id(26)]];
    texture2d<float> area_light_atlas [[id(27)]];
    texture2d<float> decal_atlas_srgb [[id(28)]];
};

constant spvUnsafeArray<float3, 16> _319 = spvUnsafeArray<float3, 16>({ float3(0.5, 0.3333333432674407958984375, 0.20000000298023223876953125), float3(0.25, 0.666666686534881591796875, 0.4000000059604644775390625), float3(0.75, 0.111111111938953399658203125, 0.60000002384185791015625), float3(0.125, 0.4444444477558135986328125, 0.800000011920928955078125), float3(0.625, 0.77777779102325439453125, 0.039999999105930328369140625), float3(0.375, 0.22222222387790679931640625, 0.23999999463558197021484375), float3(0.875, 0.5555555820465087890625, 0.439999997615814208984375), float3(0.0625, 0.888888895511627197265625, 0.63999998569488525390625), float3(0.5625, 0.0370370410382747650146484375, 0.839999973773956298828125), float3(0.3125, 0.3703703582286834716796875, 0.07999999821186065673828125), float3(0.8125, 0.703703701496124267578125, 0.2800000011920928955078125), float3(0.1875, 0.1481481492519378662109375, 0.4799999892711639404296875), float3(0.6875, 0.481481492519378662109375, 0.680000007152557373046875), float3(0.4375, 0.8148148059844970703125, 0.87999999523162841796875), float3(0.9375, 0.2592592537403106689453125, 0.119999997317790985107421875), float3(0.03125, 0.59259259700775146484375, 0.319999992847442626953125) });

static inline __attribute__((always_inline))
float get_depth_at_pos(thread const float& cell_depth_size, thread const int& z, constant Params& params)
{
    float d = (float(z) * cell_depth_size) + (cell_depth_size * 0.5);
    d = powr(d, params.detail_spread);
    return params.fog_frustum_end * d;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    float3 fog_cell_size = float3(1.0) / float3(int3((*spvDescriptorSet0.params).fog_volume_size));
    int3 pos = int3(int2(gl_GlobalInvocationID.xy), 0);
    if (any(pos >= int3((*spvDescriptorSet0.params).fog_volume_size)))
    {
        return;
    }
    float4 fog_accum = float4(0.0, 0.0, 0.0, 1.0);
    float prev_z = 0.0;
    for (int i = 0; i < (*spvDescriptorSet0.params).fog_volume_size[2u]; i++)
    {
        int3 fog_pos = pos + int3(0, 0, i);
        float4 fog = spvDescriptorSet0.density_map.read(uint3(fog_pos));
        float param = fog_cell_size.z;
        int param_1 = i;
        float z = get_depth_at_pos(param, param_1, (*spvDescriptorSet0.params));
        float d = abs(prev_z - z);
        float transmittance = exp((-d) * fog.w);
        float _145 = fog_accum.w;
        float4 _147 = fog_accum;
        float3 _149 = _147.xyz + (((fog.xyz - (fog.xyz * transmittance)) / float3(fast::max(fog.w, 9.9999997473787516355514526367188e-06))) * _145);
        fog_accum.x = _149.x;
        fog_accum.y = _149.y;
        fog_accum.z = _149.z;
        fog_accum.w *= transmittance;
        prev_z = z;
        float4 final_fog = float4(fog_accum.xyz, fog_accum.w);
        bool _178 = any(isnan(final_fog));
        bool _185;
        if (!_178)
        {
            _185 = any(isinf(final_fog));
        }
        else
        {
            _185 = _178;
        }
        bool is_final_fog_invalid = _185;
        final_fog = is_final_fog_invalid ? float4(0.0) : final_fog;
        final_fog = fast::clamp(final_fog, float4(0.0), float4(65504.0));
        spvDescriptorSet0.fog_map.write(final_fog, uint3(fog_pos));
    }
}

