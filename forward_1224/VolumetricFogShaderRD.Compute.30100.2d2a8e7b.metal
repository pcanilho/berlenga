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

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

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
    constant SceneParams* scene_params [[id(0)]];
    texture2d<float> depth_buffer [[id(1)]];
    texture2d<float, access::read_write> color_buffer [[id(2)]];
    texture3d<float> light_cache [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    constant MaterialUniforms* material [[id(0)]];
    texture3d<float> m_density_texture [[id(1)]];
};

constant spvUnsafeArray<float3, 16> _868 = spvUnsafeArray<float3, 16>({ float3(0.5, 0.3333333432674407958984375, 0.20000000298023223876953125), float3(0.25, 0.666666686534881591796875, 0.4000000059604644775390625), float3(0.75, 0.111111111938953399658203125, 0.60000002384185791015625), float3(0.125, 0.4444444477558135986328125, 0.800000011920928955078125), float3(0.625, 0.77777779102325439453125, 0.039999999105930328369140625), float3(0.375, 0.22222222387790679931640625, 0.23999999463558197021484375), float3(0.875, 0.5555555820465087890625, 0.439999997615814208984375), float3(0.0625, 0.888888895511627197265625, 0.63999998569488525390625), float3(0.5625, 0.0370370410382747650146484375, 0.839999973773956298828125), float3(0.3125, 0.3703703582286834716796875, 0.07999999821186065673828125), float3(0.8125, 0.703703701496124267578125, 0.2800000011920928955078125), float3(0.1875, 0.1481481492519378662109375, 0.4799999892711639404296875), float3(0.6875, 0.481481492519378662109375, 0.680000007152557373046875), float3(0.4375, 0.8148148059844970703125, 0.87999999523162841796875), float3(0.9375, 0.2592592537403106689453125, 0.119999997317790985107421875), float3(0.03125, 0.59259259700775146484375, 0.319999992847442626953125) });

static inline __attribute__((always_inline))
float3 fog_view_at(thread const float2& ndc, thread const float& depth, constant SceneParams& scene_params)
{
    float4 v = scene_params.inv_projection * float4(ndc, depth, 1.0);
    return v.xyz / float3(v.w);
}

static inline __attribute__((always_inline))
float fog_ign(thread float2& p, thread const uint& f)
{
    p += float2(5.588237762451171875 * float(f & 63u));
    return fract(52.98291778564453125 * fract(dot(p, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
float fog_froxel_share(thread const float& p_distance, constant Params& params)
{
    float _280;
    if (params.pixel_distance > 0.0)
    {
        _280 = smoothstep(0.800000011920928955078125 * params.pixel_distance, params.pixel_distance, p_distance);
    }
    else
    {
        _280 = 1.0;
    }
    return _280;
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
float3 fog_froxel_uvw(thread const float3& view, constant SceneParams& scene_params)
{
    float zl = fast::clamp((-view.z) / scene_params.fog_frustum_end, 0.0, 1.0);
    float2 size = mix(scene_params.fog_frustum_size_begin, scene_params.fog_frustum_size_end, float2(zl));
    float2 xy = ((float2(view.x, -view.y) / fast::max(size, float2(9.9999999747524270787835121154785e-07))) * 0.5) + float2(0.5);
    return float3(xy, powr(zl, 1.0 / scene_params.detail_spread));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 px = int2(gl_GlobalInvocationID.xy);
    if (any(px >= int2((*spvDescriptorSet1.scene_params).screen_size)))
    {
        return;
    }
    float2 ndc = (((float2(px) + float2(0.5)) / (*spvDescriptorSet1.scene_params).screen_size) * 2.0) - float2(1.0);
    float depth = spvDescriptorSet1.depth_buffer.read(uint2(px), 0).x;
    float2 param = ndc;
    float param_1 = 1.0;
    float3 o = fog_view_at(param, param_1, (*spvDescriptorSet1.scene_params));
    float2 param_2 = ndc;
    float param_3 = depth;
    float3 e = fog_view_at(param_2, param_3, (*spvDescriptorSet1.scene_params));
    float t_end = length(e - o);
    float3 d = (e - o) / float3(fast::max(t_end, 9.9999999747524270787835121154785e-07));
    t_end = fast::min(t_end, params.pixel_distance);
    float4x4 to_local = params.transform * (*spvDescriptorSet1.scene_params).transform;
    float3 lo = (to_local * float4(o, 1.0)).xyz;
    float3 ld = float3x3(to_local[0].xyz, to_local[1].xyz, to_local[2].xyz) * d;
    float3 half_size = float3(params.size) * 0.5;
    float t0 = 0.0;
    float t1 = t_end;
    if (params.shape <= 3u)
    {
        float3 inv = float3(1.0) / select(ld, float3(9.999999717180685365747194737196e-10), ld == float3(0.0));
        float3 ta = ((-half_size) - lo) * inv;
        float3 tb = (half_size - lo) * inv;
        float3 tmin = fast::min(ta, tb);
        float3 tmax = fast::max(ta, tb);
        t0 = fast::max(t0, fast::max(tmin.x, fast::max(tmin.y, tmin.z)));
        t1 = fast::min(t1, fast::min(tmax.x, fast::min(tmax.y, tmax.z)));
    }
    if (t1 <= t0)
    {
        return;
    }
    float len = t1 - t0;
    int steps = clamp(int(ceil(len / 0.5)), 8, 48);
    float2 param_4 = float2(px);
    uint param_5 = (*spvDescriptorSet1.scene_params).frame;
    float _579 = fog_ign(param_4, param_5);
    float jitter = _579;
    float3 scatter = float3(0.0);
    float transmittance = 1.0;
    float ta_1 = t0;
    for (int i = 0; i < steps; i++)
    {
        float tb_1 = t0 + (len * (0.5 - (0.5 * cos((3.1415927410125732421875 * float(i + 1)) / float(steps)))));
        float dt = tb_1 - ta_1;
        float t = ta_1 + (jitter * dt);
        ta_1 = tb_1;
        float3 view = o + (d * t);
        float param_6 = length(view);
        float share = 1.0 - fog_froxel_share(param_6, params);
        if (share <= 0.0)
        {
            break;
        }
        float4 world = (*spvDescriptorSet1.scene_params).transform * float4(view, 1.0);
        float3 local_pos = (params.transform * world).xyz;
        float3 param_7 = local_pos;
        float3 param_8 = half_size;
        float sdf = fog_shape_sdf(param_7, param_8, params);
        float cull_mask = 1.0;
        float3 uvw = float3(0.0);
        if (params.shape <= 3u)
        {
            uvw = fast::clamp((local_pos + half_size) / float3(params.size), float3(0.0), float3(1.0));
        }
        if (cull_mask <= 0.0)
        {
            continue;
        }
        float density = 0.0;
        float3 albedo = float3(0.0);
        float3 emission = float3(0.0);
        float4 param_9 = world;
        float3 param_10 = uvw;
        float param_11 = sdf;
        float param_12 = density;
        float3 param_13 = albedo;
        float3 param_14 = emission;
        fog_eval(param_9, param_10, param_11, param_12, param_13, param_14, params, (*spvDescriptorSet2.material), spvDescriptorSet2.m_density_texture, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        density = param_12;
        albedo = param_13;
        emission = param_14;
        float sigma = (fast::max(density, 0.0) * cull_mask) * share;
        if (sigma < 9.9999999747524270787835121154785e-07)
        {
            continue;
        }
        float3 param_15 = view;
        float3 light = spvDescriptorSet1.light_cache.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, fog_froxel_uvw(param_15, (*spvDescriptorSet1.scene_params)), level(0.0)).xyz;
        float3 source = ((light * albedo) + fast::clamp(emission, float3(0.0), float3(4.0))) * fast::min(sigma, 1.0);
        float step_t = exp((-sigma) * dt);
        scatter += (((source * transmittance) * (1.0 - step_t)) / float3(sigma));
        transmittance *= step_t;
        if (transmittance < 0.00200000009499490261077880859375)
        {
            break;
        }
    }
    if (transmittance >= 0.99989998340606689453125)
    {
        return;
    }
    spvImageFence(spvDescriptorSet1.color_buffer);
    float4 c = spvDescriptorSet1.color_buffer.read(uint2(px));
    float4 _775 = c;
    float3 _779 = scatter + (_775.xyz * transmittance);
    c.x = _779.x;
    c.y = _779.y;
    c.z = _779.z;
    spvDescriptorSet1.color_buffer.write(c, uint2(px));
}

