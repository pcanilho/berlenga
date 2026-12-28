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

struct RecordsRef;
struct StatesRef;

struct DispatchParams
{
    spvUnsafeArray<float4, 3> model;
    spvUnsafeArray<float4, 3> prev_model;
    uint count;
    uint stride;
    uint color_offset;
    uint custom_offset;
    uint current_base;
    uint previous_base;
    uint per;
    uint format_2d;
    uint2 records_address;
    uint2 states_address;
    uint first_group;
    uint cull_offset;
    uint previous;
    uint pad0;
};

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
    float m_wetness_porosity;
    float m_wetness_amount;
    uint m_weather_map_rect;
    uint m_weather_contact_rect;
    uint m_weather_wet_lies;
    uint m_weather_contact_lies;
    uint m_weather_frost_lies;
    uint m_weather_spray_rect;
    uint m_weather_spray_lies;
    float m_snow_amount;
    float m_snow_max_slope;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    float4 m_backlight;
    float3 m_uv1_scale;
    float3 m_uv1_offset;
    float3 m_uv2_scale;
    packed_float3 m_uv2_offset;
    uint m_weather_rain_rect;
    uint m_weather_rain_lies;
    uint m_weather_precip_phase;
    uint m_weather_warm_nose;
    uint m_weather_rain_fallback;
    float m_flutter_amount;
    float m_flutter_size;
    float m_leaf_cols;
    float m_shoot_parts;
    packed_float3 m_rt_thin_caster_light;
    float m_leaf_underside;
    packed_float3 m_leaf_under;
    float m_leaf_dead_tint;
    float m_crown_occlusion_on;
    float m_crown_tint_variation;
    uint m_weather_wind_info;
    uint m_weather_shelter_rect;
    uint m_weather_patch_info;
    uint m_weather_eddy_info;
    uint m_weather_eddy_scale;
    uint m_weather_ground_height;
    uint m_weather_vortex_0;
    uint m_weather_vortex_1;
    uint m_weather_vortex_2;
    uint m_weather_vortex_3;
    uint m_weather_vortex_up;
    uint m_weather_gust_front_0a;
    uint m_weather_gust_front_0b;
    uint m_weather_gust_front_0c;
    uint m_weather_gust_front_1a;
    uint m_weather_gust_front_1b;
    uint m_weather_gust_front_1c;
    uint m_weather_gust_front_2a;
    uint m_weather_gust_front_2b;
    uint m_weather_gust_front_2c;
    uint m_weather_gust_front_3a;
    uint m_weather_gust_front_3b;
    uint m_weather_gust_front_3c;
    uint m_weather_terrain_rect;
    uint m_weather_terrain_info;
    uint m_grass_wind;
    uint m_fire_char_rect;
    float4 m_fire_crown_q;
    float m_fire_crown_top;
    float m_fire_dbh;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
};

struct RecordsRef
{
    float4 data[1];
};

struct DispatchParams_1
{
    float4 model[3];
    float4 prev_model[3];
    uint count;
    uint stride;
    uint color_offset;
    uint custom_offset;
    uint current_base;
    uint previous_base;
    uint per;
    uint format_2d;
    uint2 records_address;
    uint2 states_address;
    uint first_group;
    uint cull_offset;
    uint previous;
    uint pad0;
};

struct Dispatches
{
    DispatchParams_1 data[1];
};

struct Params
{
    uint dispatch;
    uint dispatch_count;
    uint group_base;
    uint pad2;
};

struct StatesRef
{
    float4 data[1];
};

struct FrameData
{
    float4x4 main_cam;
    float4x4 prev_main_cam;
    float time;
    float prev_time;
    float pad0;
    float pad1;
};

struct spvDescriptorSetBuffer0
{
    device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(0)]];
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

struct spvDescriptorSetBuffer2
{
    device Dispatches* __restrict dispatches [[id(0)]];
    constant FrameData* frame [[id(1)]];
};

struct spvDescriptorSetBuffer3
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_texture_albedo [[id(1)]];
    texture2d<float> m_texture_metallic [[id(2)]];
    texture2d<float> m_texture_roughness [[id(3)]];
    texture2d<float> m_weather_state_map [[id(4)]];
    texture2d<float> m_weather_contact_map [[id(5)]];
    texture2d<float> m_weather_frost_map [[id(6)]];
    texture2d<float> m_weather_spray_map [[id(7)]];
    texture2d<float> m_snow_map [[id(8)]];
    texture2d<float> m_snow_catch_map [[id(9)]];
    texture2d<float> m_snow_world_map [[id(10)]];
    texture2d<float> m_texture_backlight [[id(11)]];
    texture2d<float> m_weather_rain_map [[id(12)]];
    texture2d<float> m_weather_wind_map [[id(13)]];
    texture2d<float> m_weather_gusts [[id(14)]];
    texture2d<float> m_weather_shelter_map [[id(15)]];
    texture2d<float> m_weather_terrain_map [[id(16)]];
    texture2d<float> m_fire_state_map [[id(17)]];
    texture2d<float> m_fire_age_map [[id(18)]];
};

static inline __attribute__((always_inline))
float4x4 state_record_model(thread const uint& p_base, thread const DispatchParams& p, thread uint& state_index, device RecordsRef* thread & records)
{
    uint ofs = p_base + (state_index * p.stride);
    float4x4 m;
    if (p.format_2d != 0u)
    {
        m = float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        m = float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(records->data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0));
    }
    return transpose(m);
}

static inline __attribute__((always_inline))
float m_weather_open_profile(thread const float& m_z, thread const float& m_z0)
{
    return log(fast::max(m_z, 1.5 * m_z0) / m_z0) / log(10.0 / m_z0);
}

static inline __attribute__((always_inline))
float m_weather_shelter_factor(thread float& m_z, thread const float& m_z0, thread const float4& m_c)
{
    m_z = fast::max(m_z, 0.00999999977648258209228515625);
    float m_f = 1.0;
    bool _1379 = m_c.x > 0.0500000007450580596923828125;
    bool _1385;
    if (_1379)
    {
        _1385 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _1385 = _1379;
    }
    if (_1385)
    {
        float m_zb = fast::max(60.0, 4.0 * m_c.x);
        if (m_z < m_zb)
        {
            float m_d = 0.699999988079071044921875 * m_c.x;
            float m_z0c = 0.100000001490116119384765625 * m_c.x;
            float param = m_zb;
            float param_1 = m_z0;
            float m_ub = m_weather_open_profile(param, param_1);
            float m_span = log((m_zb - m_d) / m_z0c);
            float _1426;
            if (m_z >= m_c.x)
            {
                _1426 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _1426 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _1426;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _1474 = m_c.z < 1.0;
    bool _1480;
    if (_1474)
    {
        _1480 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _1480 = _1474;
    }
    if (_1480)
    {
        m_f *= mix(m_c.z, 1.0, smoothstep(m_c.w, 2.0 * m_c.w, m_z));
    }
    return fast::clamp(m_f, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_weather_patch_hash(thread const int& m_x, thread const int& m_y)
{
    uint m_h = (uint(m_x & 1023) * 1597334677u) ^ (uint(m_y & 1023) * 3812015801u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_weather_patch_value(thread const float2& m_p)
{
    float2 m_f = floor(m_p);
    int2 m_i = int2(m_f);
    float2 m_t = m_p - m_f;
    float2 m_u = (m_t * m_t) * (float2(3.0) - (m_t * 2.0));
    int param = m_i.x;
    int param_1 = m_i.y;
    float m_a = m_weather_patch_hash(param, param_1);
    int param_2 = m_i.x + 1;
    int param_3 = m_i.y;
    float m_b = m_weather_patch_hash(param_2, param_3);
    int param_4 = m_i.x;
    int param_5 = m_i.y + 1;
    float m_cc = m_weather_patch_hash(param_4, param_5);
    int param_6 = m_i.x + 1;
    int param_7 = m_i.y + 1;
    float m_d = m_weather_patch_hash(param_6, param_7);
    return mix(mix(m_a, m_b, m_u.x), mix(m_cc, m_d, m_u.x), m_u.y);
}

static inline __attribute__((always_inline))
float m_weather_patch(thread const float2& m_xz, thread const float& m_z, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float m_fade = 1.0 - smoothstep(0.5 / ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u], 2.0 / ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u], m_z);
    if ((((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[3u] <= 0.0) || (m_fade <= 0.0))
    {
        return 1.0;
    }
    float2 m_q = (m_xz - global_shader_uniforms.data[material.m_weather_patch_info].xy) * ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[2u];
    float2 param = m_q;
    float2 param_1 = (m_q * 2.0) + float2(17.0);
    float m_n = (0.64999997615814208984375 * m_weather_patch_value(param)) + (0.3499999940395355224609375 * m_weather_patch_value(param_1));
    return fast::max(1.0 + ((m_fade * ((device float*)&global_shader_uniforms.data[material.m_weather_patch_info])[3u]) * (m_n - 0.5)), 0.0500000007450580596923828125);
}

static inline __attribute__((always_inline))
float4 m_weather_terrain(thread const float2& m_xz, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_terrain_map)
{
    bool _1504 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[2u] <= 0.0;
    bool _1514;
    if (!_1504)
    {
        _1514 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_rect])[2u] <= 0.0;
    }
    else
    {
        _1514 = _1504;
    }
    if (_1514)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float2 m_u = (m_xz - global_shader_uniforms.data[material.m_weather_terrain_rect].xy) / global_shader_uniforms.data[material.m_weather_terrain_rect].zw;
    bool _1536 = m_u.x < 0.0;
    bool _1543;
    if (!_1536)
    {
        _1543 = m_u.y < 0.0;
    }
    else
    {
        _1543 = _1536;
    }
    bool _1550;
    if (!_1543)
    {
        _1550 = m_u.x > 1.0;
    }
    else
    {
        _1550 = _1543;
    }
    bool _1557;
    if (!_1550)
    {
        _1557 = m_u.y > 1.0;
    }
    else
    {
        _1557 = _1550;
    }
    if (_1557)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float4 m_t = m_weather_terrain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_u, level(0.0));
    m_t.w += ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[0u];
    return m_t;
}

static inline __attribute__((always_inline))
float3 m_weather_terrain_wind(thread const float4& m_t, thread const float2& m_mean, thread const float& m_h, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float m_fade = exp((-fast::max(m_h, 0.0)) / fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[1u], 1.0));
    float m_w = 1.0 + ((m_t.x - 1.0) * m_fade);
    float m_a = m_t.y * m_fade;
    float2 m_m = float2((m_mean.x * cos(m_a)) - (m_mean.y * sin(m_a)), (m_mean.x * sin(m_a)) + (m_mean.y * cos(m_a))) * m_w;
    return float3(m_m.x, (length(m_m) * m_t.z) * m_fade, m_m.y);
}

static inline __attribute__((always_inline))
float3 m_weather_gust(thread const float3& m_wp, thread const float2& m_mean10, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_weather_gusts, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float m_speed = length(m_mean10);
    bool _744 = m_speed < 0.001000000047497451305389404296875;
    bool _754;
    if (!_744)
    {
        _754 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _754 = _744;
    }
    if (_754)
    {
        return float3(0.0);
    }
    float m_sigma = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] * m_speed;
    float2 m_ea = global_shader_uniforms.data[material.m_weather_wind_info].xy;
    float2 m_ec = float2(-m_ea.y, m_ea.x);
    float m_a = dot(m_wp.xz, m_ea);
    float m_cr = dot(m_wp.xz, m_ec);
    float3 m_g = float3(0.0);
    for (int m_i = 0; m_i < 24; m_i++)
    {
        float4 m_w = m_weather_gusts.read(uint2(int2(m_i, 0)), 0);
        float m_v = m_w.z * cos(((m_w.x * m_a) + (m_w.y * m_cr)) + m_w.w);
        if (m_i < 8)
        {
            m_g.x += m_v;
        }
        else
        {
            if (m_i < 16)
            {
                m_g.y += m_v;
            }
            else
            {
                m_g.z += m_v;
            }
        }
    }
    float2 m_along = m_mean10 / float2(m_speed);
    float2 m_across = float2(-m_along.y, m_along.x);
    float2 m_hz = ((m_along * m_g.x) + (m_across * m_g.y)) * m_sigma;
    return float3(m_hz.x, m_g.z * m_sigma, m_hz.y);
}

static inline __attribute__((always_inline))
uint m_weather_eddy_hash(thread const int3& m_c)
{
    uint3 m_u = uint3(m_c) & uint3(255u);
    uint m_h = ((m_u.x * 73856093u) ^ (m_u.y * 19349663u)) ^ (m_u.z * 83492791u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return m_h;
}

static inline __attribute__((always_inline))
float m_weather_eddy_noise(thread const float3& m_x, thread const int& m_seed, thread float3& m_grad)
{
    float3 m_fl = floor(m_x);
    int3 m_i = int3(m_fl) + (int3(m_seed) * int3(31, 57, 113));
    float3 m_f = m_x - m_fl;
    float3 m_u = ((m_f * m_f) * m_f) * ((m_f * ((m_f * 6.0) - float3(15.0))) + float3(10.0));
    float3 m_du = ((m_f * 30.0) * m_f) * ((m_f * (m_f - float3(2.0))) + float3(1.0));
    int3 param = m_i;
    float m_a = float(m_weather_eddy_hash(param) & 16777215u) * 5.9604644775390625e-08;
    int3 param_1 = m_i + int3(1, 0, 0);
    float m_b = float(m_weather_eddy_hash(param_1) & 16777215u) * 5.9604644775390625e-08;
    int3 param_2 = m_i + int3(0, 1, 0);
    float m_c = float(m_weather_eddy_hash(param_2) & 16777215u) * 5.9604644775390625e-08;
    int3 param_3 = m_i + int3(1, 1, 0);
    float m_d = float(m_weather_eddy_hash(param_3) & 16777215u) * 5.9604644775390625e-08;
    int3 param_4 = m_i + int3(0, 0, 1);
    float m_e = float(m_weather_eddy_hash(param_4) & 16777215u) * 5.9604644775390625e-08;
    int3 param_5 = m_i + int3(1, 0, 1);
    float m_g = float(m_weather_eddy_hash(param_5) & 16777215u) * 5.9604644775390625e-08;
    int3 param_6 = m_i + int3(0, 1, 1);
    float m_h = float(m_weather_eddy_hash(param_6) & 16777215u) * 5.9604644775390625e-08;
    int3 param_7 = m_i + int3(1);
    float m_k = float(m_weather_eddy_hash(param_7) & 16777215u) * 5.9604644775390625e-08;
    float m_k1 = m_b - m_a;
    float m_k2 = m_c - m_a;
    float m_k3 = m_e - m_a;
    float m_k4 = ((m_a - m_b) - m_c) + m_d;
    float m_k5 = ((m_a - m_c) - m_e) + m_h;
    float m_k6 = ((m_a - m_b) - m_e) + m_g;
    float m_k7 = (((((((-m_a) + m_b) + m_c) - m_d) + m_e) - m_g) - m_h) + m_k;
    m_grad = m_du * float3(((m_k1 + (m_k4 * m_u.y)) + (m_k6 * m_u.z)) + ((m_k7 * m_u.y) * m_u.z), ((m_k2 + (m_k5 * m_u.z)) + (m_k4 * m_u.x)) + ((m_k7 * m_u.z) * m_u.x), ((m_k3 + (m_k6 * m_u.x)) + (m_k5 * m_u.y)) + ((m_k7 * m_u.x) * m_u.y));
    return (((((((m_a + (m_k1 * m_u.x)) + (m_k2 * m_u.y)) + (m_k3 * m_u.z)) + ((m_k4 * m_u.x) * m_u.y)) + ((m_k5 * m_u.y) * m_u.z)) + ((m_k6 * m_u.z) * m_u.x)) + (((m_k7 * m_u.x) * m_u.y) * m_u.z)) - 0.5;
}

static inline __attribute__((always_inline))
float3 m_weather_eddy(thread const float3& m_wp, thread const float& m_h, thread const float& m_sigma, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float m_inv = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[2u];
    float m_s = m_h * m_inv;
    bool _498 = m_inv <= 0.0;
    bool _508;
    if (!_498)
    {
        _508 = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] <= 0.0;
    }
    else
    {
        _508 = _498;
    }
    if (((_508 || (m_sigma <= 0.0)) || (m_s <= 0.0)) || (m_s >= 4.0))
    {
        return float3(0.0);
    }
    float3 m_q = float3((m_wp.x - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[0u]) * m_inv, (m_wp.y * m_inv) + ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[3u], (m_wp.z - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[1u]) * m_inv);
    float m_sr = fast::min(m_s, 1.0);
    float _558;
    if (m_s < 1.0)
    {
        _558 = (((15.0 * m_sr) - (((10.0 * m_sr) * m_sr) * m_sr)) + (((((3.0 * m_sr) * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _558 = 1.0;
    }
    float m_ramp = _558;
    float _589;
    if (m_s < 1.0)
    {
        _589 = ((15.0 - ((30.0 * m_sr) * m_sr)) + ((((15.0 * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _589 = 0.0;
    }
    float m_ramp_slope = _589;
    float m_t = fast::clamp((m_s - 2.0) * 0.5, 0.0, 1.0);
    float m_fade = 1.0 - ((m_t * m_t) * (3.0 - (2.0 * m_t)));
    float _626;
    if (m_s > 2.0)
    {
        _626 = ((-3.0) * m_t) * (1.0 - m_t);
    }
    else
    {
        _626 = 0.0;
    }
    float m_fade_slope = _626;
    float m_r = m_ramp * m_fade;
    float m_rs = (m_ramp_slope * m_fade) + (m_ramp * m_fade_slope);
    float3x3 m_turn = transpose(float3x3(float3(0.0, 0.800000011920928955078125, 0.60000002384185791015625), float3(-0.800000011920928955078125, 0.36000001430511474609375, -0.4799999892711639404296875), float3(-0.60000002384185791015625, -0.4799999892711639404296875, 0.63999998569488525390625)));
    float3 m_tq = m_turn * m_q;
    float3 param = m_tq;
    int param_1 = 0;
    float3 param_2;
    float _674 = m_weather_eddy_noise(param, param_1, param_2);
    float3 m_g0 = param_2;
    float m_n0 = _674;
    float3 param_3 = m_tq;
    int param_4 = 1;
    float3 param_5;
    float _681 = m_weather_eddy_noise(param_3, param_4, param_5);
    float3 m_g1 = param_5;
    float3 param_6 = m_tq;
    int param_7 = 2;
    float3 param_8;
    float _690 = m_weather_eddy_noise(param_6, param_7, param_8);
    float3 m_g2 = param_8;
    float m_n2 = _690;
    m_g0 *= m_turn;
    m_g1 *= m_turn;
    m_g2 *= m_turn;
    float3 m_curl = (float3(m_g2.y - m_g1.z, m_g0.z - m_g2.x, m_g1.x - m_g0.y) * m_r) + float3(m_rs * m_n2, 0.0, (-m_rs) * m_n0);
    return m_curl * (((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] * m_sigma);
}

static inline __attribute__((always_inline))
float3 m_weather_vortex(thread const float3& m_wp, thread const float& m_h, thread const float4& m_v, thread const float& m_up)
{
    float m_R = m_v.z;
    float2 m_d = m_wp.xz - m_v.xy;
    float m_r = length(m_d);
    bool _1655 = m_R <= 0.0;
    bool _1664;
    if (!_1655)
    {
        _1664 = m_r > (5.0 * m_R);
    }
    else
    {
        _1664 = _1655;
    }
    bool _1672;
    if (!_1664)
    {
        _1672 = m_h > (10.0 * m_R);
    }
    else
    {
        _1672 = _1664;
    }
    if (_1672)
    {
        return float3(0.0);
    }
    float m_q = m_r / m_R;
    float m_sw = abs(m_v.w);
    float _1688;
    if (m_q < 1.0)
    {
        _1688 = m_q;
    }
    else
    {
        _1688 = 1.0 / m_q;
    }
    float m_vt = (m_sw * _1688) * (1.0 - smoothstep(3.0, 5.0, m_q));
    float m_vh = 1.0 - smoothstep(4.0 * m_R, 10.0 * m_R, m_h);
    float3 m_w = float3(0.0, m_up * exp((-m_q) * m_q), 0.0);
    if (m_r > 9.9999997473787516355514526367188e-05)
    {
        float2 m_rad = m_d / float2(m_r);
        float2 m_tg = float2(-m_rad.y, m_rad.x) * sign(m_v.w);
        float m_inflow = (((0.300000011920928955078125 * m_sw) * fast::min(m_q, 1.0)) * (1.0 - smoothstep(0.5 * m_R, m_R, m_h))) * (1.0 - smoothstep(2.0, 4.0, m_q));
        float2 _1762 = (m_tg * m_vt) - (m_rad * m_inflow);
        m_w.x = _1762.x;
        m_w.z = _1762.y;
    }
    return m_w * m_vh;
}

static inline __attribute__((always_inline))
float3 m_weather_vortices(thread const float3& m_wp, thread const float& m_h, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 param = m_wp;
    float param_1 = m_h;
    float4 param_2 = global_shader_uniforms.data[material.m_weather_vortex_0];
    float param_3 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[0u];
    float3 param_4 = m_wp;
    float param_5 = m_h;
    float4 param_6 = global_shader_uniforms.data[material.m_weather_vortex_1];
    float param_7 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[1u];
    float3 param_8 = m_wp;
    float param_9 = m_h;
    float4 param_10 = global_shader_uniforms.data[material.m_weather_vortex_2];
    float param_11 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[2u];
    float3 param_12 = m_wp;
    float param_13 = m_h;
    float4 param_14 = global_shader_uniforms.data[material.m_weather_vortex_3];
    float param_15 = ((device float*)&global_shader_uniforms.data[material.m_weather_vortex_up])[3u];
    return ((m_weather_vortex(param, param_1, param_2, param_3) + m_weather_vortex(param_4, param_5, param_6, param_7)) + m_weather_vortex(param_8, param_9, param_10, param_11)) + m_weather_vortex(param_12, param_13, param_14, param_15);
}

static inline __attribute__((always_inline))
float m_weather_erf(thread const float& m_x)
{
    float m_t = 1.0 / (1.0 + (0.3275910913944244384765625 * abs(m_x)));
    float m_y = 1.0 - ((((((((((1.0614054203033447265625 * m_t) - 1.45315206050872802734375) * m_t) + 1.42141377925872802734375) * m_t) - 0.284496724605560302734375) * m_t) + 0.254829585552215576171875) * m_t) * exp((-m_x) * m_x));
    return sign(m_x) * m_y;
}

static inline __attribute__((always_inline))
float m_weather_wood_profile(thread const float& m_x)
{
    float _937;
    if (m_x <= 0.0)
    {
        _937 = 0.0;
    }
    else
    {
        float param = 0.699999988079071044921875 * m_x;
        _937 = (1.5499999523162841796875 * powr(m_x, 0.16666667163372039794921875)) * (1.0 - m_weather_erf(param));
    }
    return _937;
}

static inline __attribute__((always_inline))
float3 m_weather_gust_front(thread const float3& m_wp, thread const float& m_h, thread const float4& m_a, thread const float4& m_b, thread const float4& m_c)
{
    if (m_b.x == 0.0)
    {
        return float3(0.0);
    }
    float2 m_rel = m_wp.xz - m_a.xy;
    float m_along = dot(m_rel, m_a.zw);
    float m_since = m_c.w - (m_along / m_b.w);
    bool _982 = m_along < 0.0;
    bool _990;
    if (!_982)
    {
        _990 = m_along > m_b.z;
    }
    else
    {
        _990 = _982;
    }
    if (_990 || (m_since <= 0.0))
    {
        return float3(0.0);
    }
    float _1002;
    if (m_since < m_c.x)
    {
        _1002 = m_since / m_c.x;
    }
    else
    {
        _1002 = exp((-(m_since - m_c.x)) / m_c.y);
    }
    float m_env = _1002;
    float m_across = length(m_rel - (m_a.zw * m_along));
    float m_fade = exp((((-0.5) * m_across) * m_across) / (m_b.y * m_b.y)) * (1.0 - smoothstep(0.60000002384185791015625 * m_b.z, m_b.z, m_along));
    float m_ref = fast::min(10.0, 0.18359999358654022216796875 * m_c.z);
    float param = fast::max(m_h, 0.0) / m_c.z;
    float param_1 = m_ref / m_c.z;
    float m_prof = m_weather_wood_profile(param) / m_weather_wood_profile(param_1);
    return float3(m_a.z, 0.0, m_a.w) * (((m_b.x * m_env) * m_fade) * m_prof);
}

static inline __attribute__((always_inline))
float3 m_weather_gust_fronts(thread const float3& m_wp, thread const float& m_h, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material)
{
    float3 param = m_wp;
    float param_1 = m_h;
    float4 param_2 = global_shader_uniforms.data[material.m_weather_gust_front_0a];
    float4 param_3 = global_shader_uniforms.data[material.m_weather_gust_front_0b];
    float4 param_4 = global_shader_uniforms.data[material.m_weather_gust_front_0c];
    float3 param_5 = m_wp;
    float param_6 = m_h;
    float4 param_7 = global_shader_uniforms.data[material.m_weather_gust_front_1a];
    float4 param_8 = global_shader_uniforms.data[material.m_weather_gust_front_1b];
    float4 param_9 = global_shader_uniforms.data[material.m_weather_gust_front_1c];
    float3 param_10 = m_wp;
    float param_11 = m_h;
    float4 param_12 = global_shader_uniforms.data[material.m_weather_gust_front_2a];
    float4 param_13 = global_shader_uniforms.data[material.m_weather_gust_front_2b];
    float4 param_14 = global_shader_uniforms.data[material.m_weather_gust_front_2c];
    float3 param_15 = m_wp;
    float param_16 = m_h;
    float4 param_17 = global_shader_uniforms.data[material.m_weather_gust_front_3a];
    float4 param_18 = global_shader_uniforms.data[material.m_weather_gust_front_3b];
    float4 param_19 = global_shader_uniforms.data[material.m_weather_gust_front_3c];
    return ((m_weather_gust_front(param, param_1, param_2, param_3, param_4) + m_weather_gust_front(param_5, param_6, param_7, param_8, param_9)) + m_weather_gust_front(param_10, param_11, param_12, param_13, param_14)) + m_weather_gust_front(param_15, param_16, param_17, param_18, param_19);
}

static inline __attribute__((always_inline))
float3 m_weather_wind(thread const float3& m_wp, thread const float& m_height, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_weather_gusts, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map)
{
    bool _1847 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _1856;
    if (!_1847)
    {
        _1856 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _1856 = _1847;
    }
    if (_1856)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _1915 = m_su.x >= 0.0;
        bool _1921;
        if (_1915)
        {
            _1921 = m_su.y >= 0.0;
        }
        else
        {
            _1921 = _1915;
        }
        bool _1927;
        if (_1921)
        {
            _1927 = m_su.x <= 1.0;
        }
        else
        {
            _1927 = _1921;
        }
        bool _1933;
        if (_1927)
        {
            _1933 = m_su.y <= 1.0;
        }
        else
        {
            _1933 = _1927;
        }
        if (_1933)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _1954 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _1954;
    float param_3 = m_z;
    float param_4 = m_z0;
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_weather_open_profile(param_3, param_4) * m_f) * m_weather_patch(param_5, param_6, global_shader_uniforms, material));
    float3 m_mean = float3(m_m.x, 0.0, m_m.y);
    float m_gs = 1.0;
    float2 param_7 = m_wp.xz;
    float4 m_t = m_weather_terrain(param_7, global_shader_uniforms, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_terrain_map);
    bool _1986 = m_t.x != 1.0;
    bool _1993;
    if (!_1986)
    {
        _1993 = m_t.y != 0.0;
    }
    else
    {
        _1993 = _1986;
    }
    bool _2000;
    if (!_1993)
    {
        _2000 = m_t.z != 0.0;
    }
    else
    {
        _2000 = _1993;
    }
    if (_2000)
    {
        float4 param_8 = m_t;
        float2 param_9 = m_m;
        float param_10 = m_z;
        m_mean = m_weather_terrain_wind(param_8, param_9, param_10, global_shader_uniforms, material);
        float _2013;
        if (length(m_m) > 9.9999997473787516355514526367188e-05)
        {
            _2013 = length(m_mean.xz) / length(m_m);
        }
        else
        {
            _2013 = 1.0;
        }
        m_gs = _2013;
    }
    float3 param_11 = m_wp;
    float2 param_12 = m_m10;
    float3 param_13 = m_wp;
    float param_14 = m_z;
    float param_15 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] * length(m_m10);
    float3 param_16 = m_wp;
    float param_17 = m_z;
    float3 param_18 = m_wp;
    float param_19 = m_z;
    return ((m_mean + ((m_weather_gust(param_11, param_12, global_shader_uniforms, material, m_weather_gusts, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT) + m_weather_eddy(param_13, param_14, param_15, global_shader_uniforms, material)) * (sqrt(m_f) * m_gs))) + m_weather_vortices(param_16, param_17, global_shader_uniforms, material)) + m_weather_gust_fronts(param_18, param_19, global_shader_uniforms, material);
}

static inline __attribute__((always_inline))
float3 m_plant_wind(thread const float3& m_wp, thread const float& m_h, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_weather_gusts, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, thread float& state_time)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] > 0.0)
    {
        float3 param = m_wp;
        float param_1 = m_h;
        return m_weather_wind(param, param_1, global_shader_uniforms, material, m_weather_gusts, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_terrain_map, m_weather_wind_map, m_weather_shelter_map);
    }
    float2 m_w = global_shader_uniforms.data[material.m_grass_wind].xy;
    float m_s = length(m_w);
    if (m_s < 9.9999997473787516355514526367188e-05)
    {
        return float3(0.0);
    }
    float2 m_d = m_w / float2(m_s);
    float m_phase = (dot(m_wp.xz, m_d) * 0.119999997317790985107421875) - ((state_time * m_s) * 0.119999997317790985107421875);
    float m_g = (1.0 + (0.449999988079071044921875 * sin(m_phase))) + (0.20000000298023223876953125 * sin((m_phase * 2.7000000476837158203125) + (dot(m_wp.xz, float2(-m_d.y, m_d.x)) * 0.20000000298023223876953125)));
    return float3(m_w.x, 0.0, m_w.y) * m_g;
}

static inline __attribute__((always_inline))
void state_run(thread const uint& p_base, thread const float4x4& p_node, device GlobalShaderUniformData& __restrict global_shader_uniforms, constant MaterialUniforms& material, texture2d<float> m_weather_gusts, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, thread float& state_time, thread uint& state_index, device RecordsRef* thread & records, device Dispatches& __restrict dispatches, thread uint& state_dispatch, thread float4x4& state_model, thread float4& state_custom, thread float4& state_color, thread spvUnsafeArray<float4, 4>& state_out, thread bool& state_cull)
{
    DispatchParams _2252;
    _2252.model[0] = dispatches.data[state_dispatch].model[0];
    _2252.model[1] = dispatches.data[state_dispatch].model[1];
    _2252.model[2] = dispatches.data[state_dispatch].model[2];
    _2252.prev_model[0] = dispatches.data[state_dispatch].prev_model[0];
    _2252.prev_model[1] = dispatches.data[state_dispatch].prev_model[1];
    _2252.prev_model[2] = dispatches.data[state_dispatch].prev_model[2];
    _2252.count = dispatches.data[state_dispatch].count;
    _2252.stride = dispatches.data[state_dispatch].stride;
    _2252.color_offset = dispatches.data[state_dispatch].color_offset;
    _2252.custom_offset = dispatches.data[state_dispatch].custom_offset;
    _2252.current_base = dispatches.data[state_dispatch].current_base;
    _2252.previous_base = dispatches.data[state_dispatch].previous_base;
    _2252.per = dispatches.data[state_dispatch].per;
    _2252.format_2d = dispatches.data[state_dispatch].format_2d;
    _2252.records_address = dispatches.data[state_dispatch].records_address;
    _2252.states_address = dispatches.data[state_dispatch].states_address;
    _2252.first_group = dispatches.data[state_dispatch].first_group;
    _2252.cull_offset = dispatches.data[state_dispatch].cull_offset;
    _2252.previous = dispatches.data[state_dispatch].previous;
    _2252.pad0 = dispatches.data[state_dispatch].pad0;
    DispatchParams p = _2252;
    uint ofs = p_base + (state_index * p.stride);
    uint param = p_base;
    DispatchParams param_1 = p;
    state_model = p_node * state_record_model(param, param_1, state_index, records);
    float4 _2276;
    if (p.custom_offset != 4294967295u)
    {
        _2276 = records->data[ofs + p.custom_offset];
    }
    else
    {
        _2276 = float4(0.0);
    }
    state_custom = _2276;
    float4 _2294;
    if (p.color_offset != 4294967295u)
    {
        _2294 = records->data[ofs + p.color_offset];
    }
    else
    {
        _2294 = float4(1.0);
    }
    state_color = _2294;
    state_out[0] = float4(0.0);
    state_out[1] = float4(0.0);
    state_out[2] = float4(0.0);
    state_out[3] = float4(0.0);
    state_cull = false;
    float3 m_root = state_model[3].xyz;
    float m_h = 1.0;
    float4 m_s;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        float3 param_2 = m_root + float3(0.0, m_h, 0.0);
        float param_3 = m_h;
        m_s[m_i] = length(m_plant_wind(param_2, param_3, global_shader_uniforms, material, m_weather_gusts, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_terrain_map, m_weather_wind_map, m_weather_shelter_map, state_time));
        m_h *= 3.2999999523162841796875;
    }
    state_out[0] = m_s;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint group = params.group_base + gl_WorkGroupID.x;
    uint lo = params.dispatch;
    uint hi = (params.dispatch + params.dispatch_count) - 1u;
    float state_time;
    uint state_index;
    device RecordsRef* records;
    uint state_dispatch;
    float4x4 state_model;
    float4 state_custom;
    float4 state_color;
    spvUnsafeArray<float4, 4> state_out;
    bool state_cull;
    device StatesRef* states;
    bool state_previous;
    float4x4 state_main_cam;
    while (lo < hi)
    {
        uint mid = ((lo + hi) + 1u) >> 1u;
        if ((*spvDescriptorSet2.dispatches).data[mid].first_group <= group)
        {
            lo = mid;
        }
        else
        {
            hi = mid - 1u;
        }
    }
    state_dispatch = lo;
    DispatchParams _2405;
    _2405.model[0] = (*spvDescriptorSet2.dispatches).data[lo].model[0];
    _2405.model[1] = (*spvDescriptorSet2.dispatches).data[lo].model[1];
    _2405.model[2] = (*spvDescriptorSet2.dispatches).data[lo].model[2];
    _2405.prev_model[0] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[0];
    _2405.prev_model[1] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[1];
    _2405.prev_model[2] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[2];
    _2405.count = (*spvDescriptorSet2.dispatches).data[lo].count;
    _2405.stride = (*spvDescriptorSet2.dispatches).data[lo].stride;
    _2405.color_offset = (*spvDescriptorSet2.dispatches).data[lo].color_offset;
    _2405.custom_offset = (*spvDescriptorSet2.dispatches).data[lo].custom_offset;
    _2405.current_base = (*spvDescriptorSet2.dispatches).data[lo].current_base;
    _2405.previous_base = (*spvDescriptorSet2.dispatches).data[lo].previous_base;
    _2405.per = (*spvDescriptorSet2.dispatches).data[lo].per;
    _2405.format_2d = (*spvDescriptorSet2.dispatches).data[lo].format_2d;
    _2405.records_address = (*spvDescriptorSet2.dispatches).data[lo].records_address;
    _2405.states_address = (*spvDescriptorSet2.dispatches).data[lo].states_address;
    _2405.first_group = (*spvDescriptorSet2.dispatches).data[lo].first_group;
    _2405.cull_offset = (*spvDescriptorSet2.dispatches).data[lo].cull_offset;
    _2405.previous = (*spvDescriptorSet2.dispatches).data[lo].previous;
    _2405.pad0 = (*spvDescriptorSet2.dispatches).data[lo].pad0;
    DispatchParams p = _2405;
    records = reinterpret_cast<device RecordsRef*>(as_type<ulong>(p.records_address));
    states = reinterpret_cast<device StatesRef*>(as_type<ulong>(p.states_address));
    uint index = ((group - p.first_group) * 64u) + gl_LocalInvocationID.x;
    if (index == 0u)
    {
        states->data[0] = float4(float(p.per), float(p.count), (*spvDescriptorSet2.frame).prev_time, (*spvDescriptorSet2.frame).time);
    }
    if (index >= p.count)
    {
        return;
    }
    state_index = index;
    state_time = (*spvDescriptorSet2.frame).time;
    state_previous = false;
    state_main_cam = (*spvDescriptorSet2.frame).main_cam;
    uint param = p.current_base;
    float4x4 param_1 = transpose(float4x4(float4(p.model[0]), float4(p.model[1]), float4(p.model[2]), float4(0.0, 0.0, 0.0, 1.0)));
    state_run(param, param_1, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_weather_gusts, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_terrain_map, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map, state_time, state_index, records, (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull);
    uint out_base = 1u + (index * p.per);
    for (uint k = 0u; k < p.per; k++)
    {
        states->data[out_base + k] = state_out[k];
    }
    states->data[p.cull_offset + (index / 4u)][index % 4u] = float(state_cull);
    if (p.previous == 0u)
    {
        return;
    }
    state_time = (*spvDescriptorSet2.frame).prev_time;
    state_previous = true;
    state_main_cam = (*spvDescriptorSet2.frame).prev_main_cam;
    uint param_2 = p.previous_base;
    float4x4 param_3 = transpose(float4x4(float4(p.prev_model[0]), float4(p.prev_model[1]), float4(p.prev_model[2]), float4(0.0, 0.0, 0.0, 1.0)));
    state_run(param_2, param_3, (*spvDescriptorSet0.global_shader_uniforms), (*spvDescriptorSet3.material), spvDescriptorSet3.m_weather_gusts, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_terrain_map, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map, state_time, state_index, records, (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull);
    out_base = (1u + (p.count * p.per)) + (index * p.per);
    for (uint k_1 = 0u; k_1 < p.per; k_1++)
    {
        states->data[out_base + k_1] = state_out[k_1];
    }
}

