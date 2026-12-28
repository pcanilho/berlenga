#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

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

struct SceneParams
{
    float2 fog_frustum_size_begin;
    float2 fog_frustum_size_end;
    float fog_frustum_end;
    float z_near;
    float z_far;
    float time;
    packed_int3 fog_volume_size;
    uint directional_light_count;
    uint use_temporal_reprojection;
    uint temporal_frame;
    float detail_spread;
    float temporal_blend;
    float4x4 to_prev_view;
    float4x4 transform;
    float4x4 inv_projection;
    float2 screen_size;
    uint frame;
    uint pad;
};

struct Params
{
    packed_float3 position;
    float pixel_distance;
    packed_float3 size;
    float pad2;
    packed_int3 corner;
    uint shape;
    float4x4 transform;
};

struct MaterialUniforms
{
    float m_density;
    float4 m_albedo;
    float4 m_emission;
    float m_height_falloff;
    float m_edge_fade;
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    const device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(0)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(1)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(2)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(3)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(4)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(5)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(6)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(7)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(8)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(9)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(10)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(11)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(12)]];
};

struct spvDescriptorSetBuffer1
{
    texture3d<uint, access::read_write> emissive_only_map [[id(0)]];
    constant SceneParams* scene_params [[id(1)]];
    texture3d<uint, access::read_write> density_only_map [[id(2)]];
    texture3d<uint, access::read_write> light_only_map [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    constant MaterialUniforms* material [[id(0)]];
    texture3d<float> m_density_texture [[id(1)]];
};

constant spvUnsafeArray<float3, 16> _595 = spvUnsafeArray<float3, 16>({ float3(0.5, 0.3333333432674407958984375, 0.20000000298023223876953125), float3(0.25, 0.666666686534881591796875, 0.4000000059604644775390625), float3(0.75, 0.111111111938953399658203125, 0.60000002384185791015625), float3(0.125, 0.4444444477558135986328125, 0.800000011920928955078125), float3(0.625, 0.77777779102325439453125, 0.039999999105930328369140625), float3(0.375, 0.22222222387790679931640625, 0.23999999463558197021484375), float3(0.875, 0.5555555820465087890625, 0.439999997615814208984375), float3(0.0625, 0.888888895511627197265625, 0.63999998569488525390625), float3(0.5625, 0.0370370410382747650146484375, 0.839999973773956298828125), float3(0.3125, 0.3703703582286834716796875, 0.07999999821186065673828125), float3(0.8125, 0.703703701496124267578125, 0.2800000011920928955078125), float3(0.1875, 0.1481481492519378662109375, 0.4799999892711639404296875), float3(0.6875, 0.481481492519378662109375, 0.680000007152557373046875), float3(0.4375, 0.8148148059844970703125, 0.87999999523162841796875), float3(0.9375, 0.2592592537403106689453125, 0.119999997317790985107421875), float3(0.03125, 0.59259259700775146484375, 0.319999992847442626953125) });

static inline __attribute__((always_inline))
float get_depth_at_pos(thread const float& cell_depth_size, thread const int& z, constant SceneParams& scene_params)
{
    float d = (float(z) * cell_depth_size) + (cell_depth_size * 0.5);
    d = powr(d, scene_params.detail_spread);
    return scene_params.fog_frustum_end * d;
}

static inline __attribute__((always_inline))
float fog_shape_sdf(thread const float3& local_pos, thread const float3& half_size, constant Params& params)
{
    float sdf = -1.0;
    if (params.shape == 0u)
    {
        float k0 = length(local_pos / half_size);
        float k1 = length(local_pos / (half_size * half_size));
        sdf = (k0 * (k0 - 1.0)) / k1;
    }
    else
    {
        if (params.shape == 1u)
        {
            float inv_height = 1.0 / fast::max(0.001000000047497451305389404296875, half_size.y);
            float radius = 1.0 / fast::max(0.001000000047497451305389404296875, fast::min(half_size.x, half_size.z) * 0.5);
            float hypotenuse = sqrt((radius * radius) + (inv_height * inv_height));
            float rsin = radius / hypotenuse;
            float rcos = inv_height / hypotenuse;
            float2 c = float2(rsin, rcos);
            float q = length(local_pos.xz);
            sdf = fast::max(dot(c, float2(q, local_pos.y - half_size.y)), (-half_size.y) - local_pos.y);
        }
        else
        {
            if (params.shape == 2u)
            {
                float2 d = abs(float2(length(local_pos.xz), local_pos.y)) - float2(fast::min(half_size.x, half_size.z), half_size.y);
                sdf = fast::min(fast::max(d.x, d.y), 0.0) + length(fast::max(d, float2(0.0)));
            }
            else
            {
                if (params.shape == 3u)
                {
                    float3 q_1 = abs(local_pos) - half_size;
                    sdf = length(fast::max(q_1, float3(0.0))) + fast::min(fast::max(q_1.x, fast::max(q_1.y, q_1.z)), 0.0);
                }
            }
        }
    }
    return sdf;
}

static inline __attribute__((always_inline))
void fog_eval(thread const float4& world, thread const float3& uvw, thread const float& sdf, thread float& density, thread float3& albedo, thread float3& emission, constant Params& params, constant MaterialUniforms& material, texture3d<float> m_density_texture, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    density = material.m_density * fast::clamp(exp2((-material.m_height_falloff) * (world.y - params.position[1u])), 0.0, 1.0);
    density *= m_density_texture.sample(SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, uvw, level(0.0)).x;
    density *= powr(fast::clamp(((-2.0) * sdf) / fast::min(fast::min(params.size[0u], params.size[1u]), params.size[2u]), 0.0, 1.0), material.m_edge_fade);
    albedo = material.m_albedo.xyz;
    emission = material.m_emission.xyz;
}

static inline __attribute__((always_inline))
float fog_froxel_share(thread const float& p_distance, constant Params& params)
{
    float _363;
    if (params.pixel_distance > 0.0)
    {
        _363 = smoothstep(0.800000011920928955078125 * params.pixel_distance, params.pixel_distance, p_distance);
    }
    else
    {
        _363 = 1.0;
    }
    return _363;
}

static inline __attribute__((always_inline))
uint fog_pcg(thread const uint& v)
{
    uint state = (v * 747796405u) + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

static inline __attribute__((always_inline))
float fog_dither(thread const int3& p_pos, thread const uint& p_frame, thread const uint& p_stream)
{
    uint param = (p_frame * 4u) + p_stream;
    uint param_1 = uint(p_pos.z) + fog_pcg(param);
    uint param_2 = uint(p_pos.y) + fog_pcg(param_1);
    uint param_3 = uint(p_pos.x) + fog_pcg(param_2);
    uint h = fog_pcg(param_3);
    return float(h >> 8u) * 5.9604644775390625e-08;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    float3 fog_cell_size = float3(1.0) / float3(int3((*spvDescriptorSet1.scene_params).fog_volume_size));
    int3 pos = int3(gl_GlobalInvocationID) + int3(params.corner);
    if (any(pos >= int3((*spvDescriptorSet1.scene_params).fog_volume_size)))
    {
        return;
    }
    float3 posf = float3(pos);
    float3 fog_unit_pos = (posf * fog_cell_size) + (fog_cell_size * 0.5);
    fog_unit_pos.z = powr(fog_unit_pos.z, (*spvDescriptorSet1.scene_params).detail_spread);
    float2 _437 = ((fog_unit_pos.xy * 2.0) - float2(1.0)) * mix((*spvDescriptorSet1.scene_params).fog_frustum_size_begin, (*spvDescriptorSet1.scene_params).fog_frustum_size_end, float2(fog_unit_pos.z));
    float3 view_pos;
    view_pos.x = _437.x;
    view_pos.y = _437.y;
    view_pos.z = (-(*spvDescriptorSet1.scene_params).fog_frustum_end) * fog_unit_pos.z;
    view_pos.y = -view_pos.y;
    if ((*spvDescriptorSet1.scene_params).use_temporal_reprojection != 0u)
    {
        float3 prev_view = ((*spvDescriptorSet1.scene_params).to_prev_view * float4(view_pos, 1.0)).xyz;
        prev_view.y = -prev_view.y;
        prev_view.z /= (-(*spvDescriptorSet1.scene_params).fog_frustum_end);
        float _488 = prev_view.z;
        float3 _491 = prev_view;
        float2 _493 = _491.xy / mix((*spvDescriptorSet1.scene_params).fog_frustum_size_begin, (*spvDescriptorSet1.scene_params).fog_frustum_size_end, float2(_488));
        prev_view.x = _493.x;
        prev_view.y = _493.y;
        float3 _498 = prev_view;
        float2 _502 = (_498.xy * 0.5) + float2(0.5);
        prev_view.x = _502.x;
        prev_view.y = _502.y;
        prev_view.z = powr(prev_view.z, 1.0 / (*spvDescriptorSet1.scene_params).detail_spread);
        bool _517 = all(prev_view > float3(0.0));
        bool _524;
        if (_517)
        {
            _524 = all(prev_view < float3(1.0));
        }
        else
        {
            _524 = _517;
        }
        if (_524)
        {
            fog_unit_pos = (posf * fog_cell_size) + (fog_cell_size * _595[(*spvDescriptorSet1.scene_params).temporal_frame]);
            fog_unit_pos.z = powr(fog_unit_pos.z, (*spvDescriptorSet1.scene_params).detail_spread);
            float2 _624 = ((fog_unit_pos.xy * 2.0) - float2(1.0)) * mix((*spvDescriptorSet1.scene_params).fog_frustum_size_begin, (*spvDescriptorSet1.scene_params).fog_frustum_size_end, float2(fog_unit_pos.z));
            view_pos.x = _624.x;
            view_pos.y = _624.y;
            view_pos.z = (-(*spvDescriptorSet1.scene_params).fog_frustum_end) * fog_unit_pos.z;
            view_pos.y = -view_pos.y;
        }
    }
    float density = 0.0;
    float3 emission = float3(0.0);
    float3 albedo = float3(0.0);
    float param = fog_cell_size.z;
    int param_1 = pos.z + 1;
    float cell_depth_size = abs(view_pos.z - get_depth_at_pos(param, param_1, (*spvDescriptorSet1.scene_params)));
    float4 world = (*spvDescriptorSet1.scene_params).transform * float4(view_pos, 1.0);
    float _667 = world.w;
    float4 _668 = world;
    float3 _671 = _668.xyz / float3(_667);
    world.x = _671.x;
    world.y = _671.y;
    world.z = _671.z;
    float3 uvw = fog_unit_pos;
    float4 local_pos = params.transform * world;
    float _687 = local_pos.w;
    float4 _688 = local_pos;
    float3 _691 = _688.xyz / float3(_687);
    local_pos.x = _691.x;
    local_pos.y = _691.y;
    local_pos.z = _691.z;
    float3 half_size = float3(params.size) / float3(2.0);
    float3 param_2 = local_pos.xyz;
    float3 param_3 = half_size;
    float sdf = fog_shape_sdf(param_2, param_3, params);
    float cull_mask = 1.0;
    if (params.shape <= 3u)
    {
        uvw = fast::clamp((local_pos.xyz + half_size) / float3(params.size), float3(0.0), float3(1.0));
    }
    if (cull_mask > 0.0)
    {
        float4 param_4 = world;
        float3 param_5 = uvw;
        float param_6 = sdf;
        float param_7 = density;
        float3 param_8 = albedo;
        float3 param_9 = emission;
        fog_eval(param_4, param_5, param_6, param_7, param_8, param_9, params, (*spvDescriptorSet2.material), spvDescriptorSet2.m_density_texture, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        density = param_7;
        albedo = param_8;
        emission = param_9;
        float param_10 = length(view_pos);
        density *= (cull_mask * fog_froxel_share(param_10, params));
        if (abs(density) > 1.0000000116860974230803549289703e-07)
        {
            int3 param_11 = pos;
            uint param_12 = (*spvDescriptorSet1.scene_params).temporal_frame;
            uint param_13 = 0u;
            int final_density = int(floor((fast::clamp(density, -16384.0, 16384.0) * 65536.0) + fog_dither(param_11, param_12, param_13)));
            uint _788 = spvDescriptorSet1.density_only_map.atomic_fetch_add(uint3(pos), uint(final_density)).x;
            emission *= fast::clamp(density, 0.0, 1.0);
            emission = fast::clamp(emission, float3(0.0), float3(4.0));
            uint3 emission_u = uint3(uint(emission.x * 511.0), uint(emission.y * 511.0), uint(emission.z * 255.0));
            uint final_emission = ((emission_u.x << uint(21)) | (emission_u.y << uint(10))) | emission_u.z;
            uint _831 = spvDescriptorSet1.emissive_only_map.atomic_fetch_add(uint3(pos), final_emission).x;
            uint prev_emission = _831;
            uint3 prev_emission_u = uint3(prev_emission >> uint(21), (prev_emission << uint(11)) >> uint(21), prev_emission % 1024u);
            uint add_emission = final_emission + prev_emission;
            uint3 add_emission_u = uint3(add_emission >> uint(21), (add_emission << uint(11)) >> uint(21), add_emission % 1024u);
            bool3 overflowing = add_emission_u < (prev_emission_u + emission_u);
            if (any(overflowing))
            {
                uint3 overflow_factor = select(uint3(0u), uint3(4292870144u, 2096128u, 1023u), overflowing);
                uint force_max = (overflow_factor.x | overflow_factor.y) | overflow_factor.z;
                uint _887 = spvDescriptorSet1.emissive_only_map.atomic_fetch_or(uint3(pos), force_max).x;
            }
            float3 scattering = albedo * fast::clamp(density, 0.0, 1.0);
            scattering = fast::clamp(scattering, float3(0.0), float3(1.0));
            int3 param_14 = pos;
            uint param_15 = (*spvDescriptorSet1.scene_params).temporal_frame;
            uint param_16 = 1u;
            float d = fog_dither(param_14, param_15, param_16);
            uint3 scattering_u = uint3(fast::min(floor((scattering * float3(2047.0, 2047.0, 1023.0)) + float3(d)), float3(2047.0, 2047.0, 1023.0)));
            uint final_scattering = ((scattering_u.x << uint(21)) | (scattering_u.y << uint(10))) | scattering_u.z;
            uint _931 = spvDescriptorSet1.light_only_map.atomic_fetch_add(uint3(pos), final_scattering).x;
            uint prev_scattering = _931;
            uint3 prev_scattering_u = uint3(prev_scattering >> uint(21), (prev_scattering << uint(11)) >> uint(21), prev_scattering % 1024u);
            uint add_scattering = final_scattering + prev_scattering;
            uint3 add_scattering_u = uint3(add_scattering >> uint(21), (add_scattering << uint(11)) >> uint(21), add_scattering % 1024u);
            bool3 overflowing_1 = add_scattering_u < (prev_scattering_u + scattering_u);
            if (any(overflowing_1))
            {
                uint3 overflow_factor_1 = select(uint3(0u), uint3(4292870144u, 2096128u, 1023u), overflowing_1);
                uint force_max_1 = (overflow_factor_1.x | overflow_factor_1.y) | overflow_factor_1.z;
                uint _979 = spvDescriptorSet1.light_only_map.atomic_fetch_or(uint3(pos), force_max_1).x;
            }
        }
    }
}

