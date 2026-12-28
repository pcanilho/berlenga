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

// Implementation of the GLSL mod() function, which is slightly different than Metal fmod()
template<typename Tx, typename Ty>
inline Tx mod(Tx x, Ty y)
{
    return x - y * floor(x / y);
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

struct MaterialUniforms
{
    float3 m_base_color;
    float3 m_tip_color;
    float3 m_dry_color;
    float3 m_rt_thin_caster_light;
    float2 m_fallback_wind;
    float m_wind_response;
    float m_view_facing;
    float4 m_fade_band;
    float m_canopy_height;
    float4 m_ring_band;
    float4 m_ground_data_rect;
    float m_dormant;
    float m_season_height;
    float4 m_lodge_rect;
    float m_fairy_rings;
    float m_snowmelt;
    float2 m_melt_band0;
    float4 m_melt_bands[16];
    float4 m_flood_rect;
    float m_terracettes;
    float m_deer_beds;
    float m_deer_bed_day;
    float4 m_trample_rect;
    float4 m_burn_flush_rect;
    float4 m_graze_rect;
    float m_graze_height;
    float4 m_mow_rect;
    uint m_climate_bare;
    uint m_terrain_climate_rect;
    uint m_weather_climate;
    uint m_terrain_frost_rect;
    uint m_weather_climate_july;
    uint m_terrain_bank_relief;
    uint m_terrain_geology_rect;
    uint m_weather_contact_rect;
    uint m_weather_spray_rect;
    uint m_weather_wet_lies;
    uint m_weather_contact_lies;
    uint m_weather_frost_lies;
    uint m_weather_spray_lies;
    uint m_fire_wind_rect;
    uint m_weather_map_rect;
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
    uint m_ground_deform_rect;
    uint m_ground_deform_near_rect;
    uint m_plant_mud_lies;
    uint m_ground_wear_rect;
    uint m_snow_map_rect;
    uint m_snow_world_rect;
    uint m_snow_near_lies;
    uint m_snow_world_lies;
    uint m_camera_cutout;
    uint m_camera_cutout_floor;
    float m_color_variation;
    float m_fibre_shading;
    float m_blade_arch;
    uint m_blade_state;
    float2 m_shadow_thin;
    uint m_fire_char_rect;
    float m_dryness;
    float m_sward_lai;
    float m_overstory_lai;
};

struct GlobalShaderUniformData
{
    float4 data[1];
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
    texture2d<float> m_ground_data_map [[id(1)]];
    texture2d<float> m_lodge_map [[id(2)]];
    texture2d<float> m_flood_map [[id(3)]];
    texture2d<float> m_trample_map [[id(4)]];
    texture2d<float> m_burn_flush_map [[id(5)]];
    texture2d<float> m_graze_map [[id(6)]];
    texture2d<float> m_mow_map [[id(7)]];
    texture2d<float> m_mow_state [[id(8)]];
    texture2d<float> m_terrain_climate_map [[id(9)]];
    texture2d<float> m_terrain_frost_map [[id(10)]];
    texture2d<float> m_terrain_geology_map [[id(11)]];
    texture2d<float> m_weather_state_map [[id(12)]];
    texture2d<float> m_weather_contact_map [[id(13)]];
    texture2d<float> m_weather_frost_map [[id(14)]];
    texture2d<float> m_weather_spray_map [[id(15)]];
    texture2d<float> m_fire_wind_map [[id(16)]];
    texture2d<float> m_weather_wind_map [[id(17)]];
    texture2d<float> m_weather_gusts [[id(18)]];
    texture2d<float> m_weather_shelter_map [[id(19)]];
    texture2d<float> m_weather_terrain_map [[id(20)]];
    texture2d<float> m_ground_deform_map [[id(21)]];
    texture2d<float> m_ground_deform_near_map [[id(22)]];
    texture2d<float> m_ground_wet_map [[id(23)]];
    texture2d<float> m_ground_wear_map [[id(24)]];
    texture2d<float> m_snow_map [[id(25)]];
    texture2d<float> m_snow_catch_map [[id(26)]];
    texture2d<float> m_snow_world_map [[id(27)]];
    texture2d<float> m_fire_state_map [[id(28)]];
    texture2d<float> m_fire_char_map [[id(29)]];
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
bool m_grass_blade_gone(thread const float3& m_base_w, thread const float4& m_custom, constant MaterialUniforms& material)
{
    bool m_gone = false;
    if (m_custom.y < 0.0)
    {
        float m_rd = fast::max(length(m_base_w.xz - material.m_fade_band.xy), 0.001000000047497451305389404296875);
        float m_rk = fast::min((material.m_ring_band.x * material.m_ring_band.x) / (m_rd * m_rd), 1.0);
        float _365;
        if (material.m_fade_band.w > 0.0)
        {
            _365 = fast::clamp((material.m_fade_band.z - m_rd) / material.m_fade_band.w, 0.0, 1.0);
        }
        else
        {
            _365 = 0.0;
        }
        float m_near_keep = _365;
        float _383;
        if (material.m_ring_band.z > 0.0)
        {
            _383 = fast::clamp((material.m_ring_band.y - m_rd) / material.m_ring_band.z, 0.0, 1.0);
        }
        else
        {
            _383 = 1.0;
        }
        float m_far_keep = _383;
        float m_rank = exp2((-floor(m_custom.w)) / 1024.0);
        m_gone = (((m_rk * (1.0 - m_near_keep)) * m_far_keep) / m_rank) < 0.999000012874603271484375;
    }
    else
    {
        if (material.m_fade_band.w > 0.0)
        {
            float m_keep_b = fast::clamp((material.m_fade_band.z - length(m_base_w.xz - material.m_fade_band.xy)) / material.m_fade_band.w, 0.0, 1.0);
            float m_order = floor(m_custom.w) / 256.0;
            m_gone = (m_keep_b * 1.14999997615814208984375) < (m_order - 0.001000000047497451305389404296875);
        }
    }
    return m_gone;
}

static inline __attribute__((always_inline))
float m_grass_hash(thread const float2& m_p)
{
    return fract(sin(dot(m_p, float2(127.09999847412109375, 311.70001220703125))) * 43758.546875);
}

static inline __attribute__((always_inline))
float m_grass_noise(thread const float2& m_p)
{
    float2 m_i = floor(m_p);
    float2 m_f = fract(m_p);
    m_f = (m_f * m_f) * (float2(3.0) - (m_f * 2.0));
    float2 param = m_i;
    float2 param_1 = m_i + float2(1.0, 0.0);
    float2 param_2 = m_i + float2(0.0, 1.0);
    float2 param_3 = m_i + float2(1.0);
    return mix(mix(m_grass_hash(param), m_grass_hash(param_1), m_f.x), mix(m_grass_hash(param_2), m_grass_hash(param_3), m_f.x), m_f.y);
}

static inline __attribute__((always_inline))
float m_wc_climate_mm(thread const float3& m_p, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT)
{
    float m_mm = -1.0;
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_climate_rect])[2u] > 0.0)
    {
        float2 m_uv = (m_p.xz - global_shader_uniforms.data[material.m_terrain_climate_rect].xy) / global_shader_uniforms.data[material.m_terrain_climate_rect].zw;
        bool _1532 = all(m_uv >= float2(0.0));
        bool _1538;
        if (_1532)
        {
            _1538 = all(m_uv <= float2(1.0));
        }
        else
        {
            _1538 = _1532;
        }
        if (_1538)
        {
            m_mm = m_terrain_climate_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).y * 1000.0;
        }
    }
    bool _1552 = m_mm < 0.0;
    bool _1561;
    if (_1552)
    {
        _1561 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[3u] > 0.0;
    }
    else
    {
        _1561 = _1552;
    }
    if (_1561)
    {
        m_mm = ((device float*)&global_shader_uniforms.data[material.m_weather_climate])[0u];
    }
    return m_mm;
}

static inline __attribute__((always_inline))
float m_wc_climate_july(thread const float3& m_p, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float _1480;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[3u] > 0.0)
    {
        _1480 = ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[0u] - ((((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[1u] * (m_p.y - ((device float*)&global_shader_uniforms.data[material.m_weather_climate_july])[2u])) * 0.001000000047497451305389404296875);
    }
    else
    {
        _1480 = 99.0;
    }
    return _1480;
}

static inline __attribute__((always_inline))
float m_wc_climate_bare(thread const float3& m_p, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT)
{
    float3 param = m_p;
    float m_mm = m_wc_climate_mm(param, material, global_shader_uniforms, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT);
    float _1578;
    if (m_mm < 0.0)
    {
        _1578 = 0.0;
    }
    else
    {
        _1578 = 0.89999997615814208984375 * (1.0 - smoothstep(200.0, 700.0, m_mm));
    }
    float m_dry = _1578;
    float3 param_1 = m_p;
    float m_cold = 0.9700000286102294921875 * (1.0 - smoothstep(2.0, 11.0, m_wc_climate_july(param_1, material, global_shader_uniforms)));
    return 1.0 - ((1.0 - m_dry) * (1.0 - m_cold));
}

static inline __attribute__((always_inline))
float m_wc_vn_hash(thread const float3& m_p)
{
    uint3 m_q = uint3(int3(m_p));
    uint m_h = ((m_q.x * 1597334677u) ^ (m_q.y * 3812015801u)) ^ (m_q.z * 2741598763u);
    m_h ^= (m_h >> 16u);
    m_h *= 2146121005u;
    m_h ^= (m_h >> 15u);
    m_h *= 2221713035u;
    m_h ^= (m_h >> 16u);
    return float(m_h >> 8u) * 5.9604644775390625e-08;
}

static inline __attribute__((always_inline))
float m_wc_vn(thread const float3& m_p)
{
    float3 m_i = floor(m_p);
    float3 m_f = fract(m_p);
    m_f = (m_f * m_f) * (float3(3.0) - (m_f * 2.0));
    float m_r = 0.0;
    for (int m_k = 0; m_k < 8; m_k++)
    {
        float3 m_o = float3(int3(m_k, m_k >> 1, m_k >> 2) & int3(1));
        float3 m_w = mix(float3(1.0) - m_f, m_f, m_o);
        float3 param = m_i + m_o;
        m_r += (m_wc_vn_hash(param) * ((m_w.x * m_w.y) * m_w.z));
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_wc_bare_patch(thread const float3& m_p, thread const float& m_bare, thread const float& m_fp)
{
    if (m_bare <= 0.0)
    {
        return 0.0;
    }
    float3 param = float3(m_p.x / 4.0, 3.7000000476837158203125, m_p.z / 4.0);
    float3 param_1 = float3(m_p.x / 1.2999999523162841796875, 8.1000003814697265625, m_p.z / 1.2999999523162841796875);
    float m_v = (0.64999997615814208984375 * m_wc_vn(param)) + (0.3499999940395355224609375 * m_wc_vn(param_1));
    float m_b = fast::clamp(m_bare, 0.00999999977648258209228515625, 0.9900000095367431640625);
    float m_t = 0.5 + ((0.1599999964237213134765625 * log(m_b / (1.0 - m_b))) / 1.7000000476837158203125);
    float m_e = fast::max(0.02999999932944774627685546875, m_fp * 0.20000000298023223876953125);
    float m_px = 1.0 - smoothstep(m_t - m_e, m_t + m_e, m_v);
    return mix(m_px, m_bare, smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_fp));
}

static inline __attribute__((always_inline))
float m_wc_climate_stature(thread const float3& m_p, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float3 param = m_p;
    return 0.300000011920928955078125 + (0.699999988079071044921875 * smoothstep(3.0, 11.0, m_wc_climate_july(param, material, global_shader_uniforms)));
}

static inline __attribute__((always_inline))
float m_wc_sorted_keep(thread const float& m_stones)
{
    return 0.0199999995529651641845703125 + ((0.180000007152557373046875 * smoothstep(0.1500000059604644775390625, 0.4000000059604644775390625, m_stones)) * (1.0 - smoothstep(0.60000002384185791015625, 0.85000002384185791015625, m_stones)));
}

static inline __attribute__((always_inline))
uint m_fairy_mix32(thread uint& m_x)
{
    m_x ^= (m_x >> 16u);
    m_x *= 2146121005u;
    m_x ^= (m_x >> 15u);
    m_x *= 2221713035u;
    m_x ^= (m_x >> 16u);
    return m_x;
}

static inline __attribute__((always_inline))
float m_fairy_unit(thread const uint& m_x)
{
    return float(m_x >> 8u) / 16777216.0;
}

static inline __attribute__((always_inline))
float3 m_fairy_ring_bands(thread const float2& m_p)
{
    int2 m_c = int2(floor(m_p / float2(40.0)));
    uint param = (uint(m_c.y) * 3625334849u) ^ 99540897u;
    uint _1057 = m_fairy_mix32(param);
    uint param_1 = (uint(m_c.x) * 2376512323u) ^ _1057;
    uint _1060 = m_fairy_mix32(param_1);
    uint m_h0 = _1060;
    uint param_2 = m_h0;
    if (m_fairy_unit(param_2) >= 0.300000011920928955078125)
    {
        return float3(0.0);
    }
    uint param_3 = m_h0 ^ 2654435769u;
    uint _1072 = m_fairy_mix32(param_3);
    uint param_4 = _1072;
    float m_u1 = m_fairy_unit(param_4);
    float m_radius = 2.0 + ((12.0 * m_u1) * m_u1);
    float m_room = (40.0 - (2.0 * m_radius)) - 2.0;
    uint param_5 = m_h0 ^ 2246822507u;
    uint _1100 = m_fairy_mix32(param_5);
    uint param_6 = _1100;
    uint param_7 = m_h0 ^ 3266489909u;
    uint _1117 = m_fairy_mix32(param_7);
    uint param_8 = _1117;
    float2 m_centre = float2((((float(m_c.x) * 40.0) + m_radius) + 1.0) + (m_room * m_fairy_unit(param_6)), (((float(m_c.y) * 40.0) + m_radius) + 1.0) + (m_room * m_fairy_unit(param_8)));
    float2 m_to = m_p - m_centre;
    float m_d = length(m_to) - m_radius;
    if ((m_d > 0.560000002384185791015625) || (m_d < (-1.11000001430511474609375)))
    {
        return float3(0.0);
    }
    float m_arc = 1.0;
    uint param_9 = m_h0 ^ 668265263u;
    uint _1147 = m_fairy_mix32(param_9);
    uint param_10 = _1147;
    float m_broken = m_fairy_unit(param_10);
    if (m_broken > 0.4000000059604644775390625)
    {
        float m_th = precise::atan2(m_to.y, m_to.x);
        uint param_11 = m_h0 ^ 374761393u;
        uint _1164 = m_fairy_mix32(param_11);
        uint param_12 = _1164;
        float m_pa = m_fairy_unit(param_12) * 6.283185482025146484375;
        uint param_13 = m_h0 ^ 3550635116u;
        uint _1172 = m_fairy_mix32(param_13);
        uint param_14 = _1172;
        float m_pb = m_fairy_unit(param_14) * 6.283185482025146484375;
        float m_s = (0.60000002384185791015625 * sin((3.0 * m_th) + m_pa)) + (0.4000000059604644775390625 * sin((5.0 * m_th) + m_pb));
        m_arc = smoothstep(-0.25, 0.0500000007450580596923828125, (m_s + 0.60000002384185791015625) - (0.60000002384185791015625 * m_broken));
    }
    float m_dark = smoothstep(-0.0500000007450580596923828125, 0.07999999821186065673828125, m_d) * (1.0 - smoothstep(0.430000007152557373046875, 0.550000011920928955078125, m_d));
    float m_dead = smoothstep(-0.5, -0.4000000059604644775390625, m_d) * (1.0 - smoothstep(-0.07999999821186065673828125, 0.0199999995529651641845703125, m_d));
    float m_inner = (0.5 * smoothstep(-1.10000002384185791015625, -0.949999988079071044921875, m_d)) * (1.0 - smoothstep(-0.550000011920928955078125, -0.449999988079071044921875, m_d));
    return float3(m_dark, m_dead, m_inner) * m_arc;
}

static inline __attribute__((always_inline))
float3 m_wc_terracette(thread const float3& m_p, thread const float2& m_grad)
{
    float m_steep = length(m_grad);
    float m_form = smoothstep(0.4699999988079071044921875, 0.699999988079071044921875, m_steep) * (1.0 - smoothstep(1.0, 1.25, m_steep));
    if (m_form <= 0.0)
    {
        return float3(0.0);
    }
    float m_coh = smoothstep(0.5, 1.0, m_steep);
    float3 param = float3((m_p.x * 0.070000000298023223876953125) + 41.0, 5.30000019073486328125, m_p.z * 0.070000000298023223876953125);
    float3 param_1 = float3((m_p.x * 0.23000000417232513427734375) + 7.0, 9.1000003814697265625, m_p.z * 0.23000000417232513427734375);
    float m_jog = ((m_wc_vn(param) - 0.5) * mix(1.10000002384185791015625, 0.449999988079071044921875, m_coh)) + ((m_wc_vn(param_1) - 0.5) * 0.300000011920928955078125);
    float m_vl = (m_p.y / 2.0) + m_jog;
    float3 param_2 = float3((m_p.x * 0.0199999995529651641845703125) + 9.0, 4.400000095367431640625, m_p.z * 0.0199999995529651641845703125);
    float m_v = m_vl + (0.119999997317790985107421875 * sin((3.7699115276336669921875 * m_vl) + (6.0 * m_wc_vn(param_2))));
    float m_n = floor(m_v);
    float m_ph = m_v - m_n;
    float m_tread = smoothstep(0.0, 0.0500000007450580596923828125, m_ph) * (1.0 - smoothstep(0.23999999463558197021484375, 0.310000002384185791015625, m_ph));
    float3 param_3 = float3((m_p.x * 0.04500000178813934326171875) + 3.0, m_n + 17.0, m_p.z * 0.04500000178813934326171875);
    float m_seg = m_wc_vn(param_3);
    float3 param_4 = float3((((0.800000011920928955078125 * m_p.x) + (0.60000002384185791015625 * m_p.z)) * 0.0500000007450580596923828125) + 13.0, 2.900000095367431640625, ((0.800000011920928955078125 * m_p.z) - (0.60000002384185791015625 * m_p.x)) * 0.0500000007450580596923828125);
    float3 param_5 = float3(((0.60000002384185791015625 * m_p.x) - (0.800000011920928955078125 * m_p.z)) * 0.12999999523162841796875, 6.69999980926513671875, ((0.60000002384185791015625 * m_p.z) + (0.800000011920928955078125 * m_p.x)) * 0.12999999523162841796875);
    float m_pa = (0.64999997615814208984375 * m_wc_vn(param_4)) + (0.3499999940395355224609375 * m_wc_vn(param_5));
    float3 param_6 = float3((((0.959999978542327880859375 * m_p.x) + (0.2800000011920928955078125 * m_p.z)) * 0.008000000379979610443115234375) + 5.0, 1.2999999523162841796875, ((0.959999978542327880859375 * m_p.z) - (0.2800000011920928955078125 * m_p.x)) * 0.008000000379979610443115234375);
    float m_pb = m_wc_vn(param_6);
    float m_graze = smoothstep(0.319999992847442626953125, 0.5, m_pa) * smoothstep(0.25, 0.5, m_pb);
    m_tread *= ((m_form * m_graze) * smoothstep(0.37999999523162841796875, 0.62000000476837158203125, m_seg));
    return float3(m_tread, m_ph, m_form);
}

static inline __attribute__((always_inline))
void m_grass_blade_stand(thread const float3& m_base_w, thread const float3x3& m_to_local, thread const float& m_rnd, thread float& m_h, thread float& m_w, thread float& m_graze, thread float& m_crop, thread float& m_hay, thread float3& m_cut, thread float3& m_hay_shift, thread float& m_hay_lift, thread float2& m_hay_lay, thread float3& m_fairy, thread float& m_fairy_dead, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_graze_map, texture2d<float> m_terrain_frost_map, texture2d<float> m_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_mow_state, texture2d<float> m_ground_data_map)
{
    if (material.m_burn_flush_rect.z > 0.0)
    {
        float2 m_fuv_h = (m_base_w.xz - material.m_burn_flush_rect.xy) / material.m_burn_flush_rect.zw;
        bool _1855 = all(m_fuv_h >= float2(0.0));
        bool _1861;
        if (_1855)
        {
            _1861 = all(m_fuv_h <= float2(1.0));
        }
        else
        {
            _1861 = _1855;
        }
        if (_1861)
        {
            m_h *= (1.0 - (0.89999997615814208984375 * sqrt(m_burn_flush_map.sample(SAMPLER_LINEAR_CLAMP, m_fuv_h, level(0.0)).x)));
        }
    }
    m_graze = 0.0;
    m_crop = 1.0;
    if (material.m_graze_rect.z > 0.0)
    {
        float2 m_guv = (m_base_w.xz - material.m_graze_rect.xy) / material.m_graze_rect.zw;
        bool _1896 = all(m_guv >= float2(0.0));
        bool _1902;
        if (_1896)
        {
            _1902 = all(m_guv <= float2(1.0));
        }
        else
        {
            _1902 = _1896;
        }
        if (_1902)
        {
            float2 m_gr = m_graze_map.sample(SAMPLER_LINEAR_CLAMP, m_guv, level(0.0)).xy;
            m_graze = m_gr.x;
            if (fract(m_rnd * 7.769999980926513671875) < m_gr.y)
            {
                m_h = 0.0;
                m_w = 0.0;
            }
            m_h *= (1.0 - (0.5 * m_gr.y));
            float2 param = (m_base_w.xz * 1.2999999523162841796875) + float2(3.099999904632568359375);
            float2 param_1 = (m_base_w.xz * 0.310000002384185791015625) + float2(17.0);
            float m_mosaic = (m_grass_noise(param) * 0.550000011920928955078125) + (m_grass_noise(param_1) * 0.449999988079071044921875);
            float m_patch_h = mix(0.64999997615814208984375, 1.5, smoothstep(0.300000011920928955078125, 0.75, m_mosaic)) * (1.0 + (1.2000000476837158203125 * smoothstep(0.7200000286102294921875, 0.86000001430511474609375, m_mosaic)));
            float m_bite = fract(m_rnd * 5.309999942779541015625);
            float m_crop_h = (material.m_graze_height * m_patch_h) * ((0.5 + ((0.800000011920928955078125 * m_bite) * m_bite)) + ((fract(m_rnd * 3.1700000762939453125) < 0.119999997317790985107421875) ? 0.60000002384185791015625 : 0.0));
            float m_h_full = m_h;
            m_h = mix(m_h, fast::min(m_h, m_crop_h), m_graze);
            m_crop = fast::clamp(m_h / fast::max(m_h_full, 9.9999997473787516355514526367188e-05), 0.0, 1.0);
            m_w *= (1.0 - (m_graze * (0.449999988079071044921875 + (0.20000000298023223876953125 * fract(m_rnd * 9.13000011444091796875)))));
        }
    }
    if (material.m_climate_bare != 0u)
    {
        float3 param_2 = m_base_w;
        float m_cb = m_wc_climate_bare(param_2, material, global_shader_uniforms, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT);
        bool _2022 = m_cb > 0.0;
        bool _2036;
        if (_2022)
        {
            float3 param_3 = m_base_w;
            float param_4 = m_cb;
            float param_5 = 0.0;
            _2036 = fract(m_rnd * 23.1700000762939453125) < m_wc_bare_patch(param_3, param_4, param_5);
        }
        else
        {
            _2036 = _2022;
        }
        if (_2036)
        {
            m_h = 0.0;
            m_w = 0.0;
        }
        float3 param_6 = m_base_w;
        m_h *= m_wc_climate_stature(param_6, material, global_shader_uniforms);
        if (((device float*)&global_shader_uniforms.data[material.m_terrain_frost_rect])[2u] > 0.0)
        {
            float2 m_fuv = (m_base_w.xz - global_shader_uniforms.data[material.m_terrain_frost_rect].xy) / global_shader_uniforms.data[material.m_terrain_frost_rect].zw;
            bool _2069 = all(m_fuv >= float2(0.0));
            bool _2075;
            if (_2069)
            {
                _2075 = all(m_fuv <= float2(1.0));
            }
            else
            {
                _2075 = _2069;
            }
            if (_2075)
            {
                float2 m_fr = m_terrain_frost_map.sample(SAMPLER_LINEAR_REPEAT, m_fuv, level(0.0)).xy;
                bool _2088 = m_fr.x > 0.0;
                bool _2103;
                if (_2088)
                {
                    float param_7 = m_fr.y;
                    _2103 = fract(m_rnd * 31.70999908447265625) >= mix(1.0, m_wc_sorted_keep(param_7), m_fr.x);
                }
                else
                {
                    _2103 = _2088;
                }
                if (_2103)
                {
                    m_h = 0.0;
                    m_w = 0.0;
                }
            }
        }
    }
    m_hay = -1.0;
    m_cut = float3(1.0, 0.0, 0.0);
    m_hay_shift = float3(0.0);
    m_hay_lift = 0.0;
    m_hay_lay = float2(0.0);
    if (material.m_mow_rect.z > 0.0)
    {
        float2 m_muv = (m_base_w.xz - material.m_mow_rect.xy) / material.m_mow_rect.zw;
        bool _2126 = all(m_muv >= float2(0.0));
        bool _2132;
        if (_2126)
        {
            _2132 = all(m_muv < float2(1.0));
        }
        else
        {
            _2132 = _2126;
        }
        if (_2132)
        {
            int m_mi = int((m_mow_map.sample(SAMPLER_NEAREST_CLAMP, m_muv, level(0.0)).x * 255.0) + 0.5);
            if (m_mi > 0)
            {
                float4 m_ms = m_mow_state.read(uint2(int2(m_mi - 1, 0)), 0);
                float m_md = m_ms.x;
                if (m_md >= 0.0)
                {
                    float m_stub = 0.07500000298023223876953125 + (0.02500000037252902984619140625 * fract(m_rnd * 29.299999237060546875));
                    float m_regrown = fast::min(m_h, m_stub + (fast::max(m_h - m_stub, 0.0) * smoothstep(4.0, 42.0, m_md)));
                    m_cut.x = fast::clamp(m_regrown / fast::max(m_h, 0.001000000047497451305389404296875), 0.0, 1.0);
                    if ((fract(m_rnd * 13.69999980926513671875) >= 0.60000002384185791015625) || (m_md >= 3.5))
                    {
                        m_h = m_regrown;
                        float2 _2219 = float2(fast::clamp(m_stub / fast::max(m_regrown, 0.001000000047497451305389404296875), 0.0, 1.0), 1.0 - (0.60000002384185791015625 * smoothstep(5.0, 21.0, m_md)));
                        m_cut.y = _2219.x;
                        m_cut.z = _2219.y;
                    }
                    else
                    {
                        float2 m_rd = float2(cos(m_ms.y), sin(m_ms.y));
                        float2 m_rn = float2(-m_rd.y, m_rd.x);
                        float _2243;
                        if (m_md < 1.0)
                        {
                            _2243 = 3.0;
                        }
                        else
                        {
                            _2243 = (m_md < 2.5) ? 0.0 : 6.0;
                        }
                        float m_pitch = _2243;
                        float m_half_w = (m_md < 1.0) ? 0.800000011920928955078125 : 0.60000002384185791015625;
                        float _2259;
                        if (m_md < 1.0)
                        {
                            _2259 = 0.100000001490116119384765625;
                        }
                        else
                        {
                            _2259 = (m_md < 2.5) ? 0.0350000001490116119384765625 : 0.300000011920928955078125;
                        }
                        float m_heap = _2259;
                        float m_across = 0.0;
                        float m_la = fract(m_rnd * 4.30000019073486328125) * 6.283199787139892578125;
                        if (m_pitch > 0.0)
                        {
                            float m_u = dot(m_base_w.xz, m_rn);
                            float m_row = floor(m_u / m_pitch);
                            float m_uc = (((m_row + 0.5) * m_pitch) + (0.20000000298023223876953125 * sin((dot(m_base_w.xz, m_rd) * 0.0599999986588954925537109375) + (m_row * 1.7000000476837158203125)))) + (0.07999999821186065673828125 * sin((dot(m_base_w.xz, m_rd) * 0.2700000107288360595703125) + (m_row * 0.4000000059604644775390625)));
                            float m_rel = fast::clamp(m_u - m_uc, (-0.5) * m_pitch, 0.5 * m_pitch);
                            float m_nrel = (m_rel * m_half_w) / (0.5 * m_pitch);
                            m_hay_shift = float3(m_rn.x, 0.0, m_rn.y) * (m_nrel - m_rel);
                            m_across = m_nrel / m_half_w;
                            m_la = (precise::atan2(m_rd.y, m_rd.x) + ((fract(m_rnd * 4.30000019073486328125) < 0.5) ? 0.0 : 3.1415998935699462890625)) + ((fract(m_rnd * 7.900000095367431640625) - 0.5) * 1.2999999523162841796875);
                        }
                        m_hay_lift = (m_heap * (1.0 - (m_across * m_across))) * fract(m_rnd * 3.309999942779541015625);
                        float2 m_lw = float2(cos(m_la), sin(m_la));
                        float2 m_ll = (m_to_local * float3(m_lw.x, 0.0, m_lw.y)).xz;
                        float2 _2396;
                        if (length(m_ll) > 9.9999997473787516355514526367188e-05)
                        {
                            _2396 = fast::normalize(m_ll);
                        }
                        else
                        {
                            _2396 = float2(0.0, 1.0);
                        }
                        m_hay_lay = _2396;
                        m_w *= ((m_pitch > 0.0) ? 1.0 : 1.39999997615814208984375);
                        m_hay = m_md;
                        m_cut.z = smoothstep(2.0, 25.0, m_ms.z);
                    }
                }
            }
        }
    }
    m_fairy_dead = 0.0;
    m_fairy = float3(0.0);
    if (material.m_fairy_rings > 0.0)
    {
        float2 param_8 = m_base_w.xz;
        m_fairy = m_fairy_ring_bands(param_8);
        m_h *= (1.0 + (0.4000000059604644775390625 * (m_fairy.x + m_fairy.z)));
        if (m_fairy.y > 0.0)
        {
            if (fract(m_rnd * 27.299999237060546875) < (0.300000011920928955078125 * m_fairy.y))
            {
                m_h = 0.0;
                m_w = 0.0;
            }
            m_h *= (1.0 - (0.3499999940395355224609375 * m_fairy.y));
            m_fairy_dead = step(fract(m_rnd * 19.1000003814697265625), 0.89999997615814208984375 * m_fairy.y);
        }
    }
    bool _2465 = material.m_terracettes > 0.0;
    bool _2472;
    if (_2465)
    {
        _2472 = material.m_ground_data_rect.z > 0.0;
    }
    else
    {
        _2472 = _2465;
    }
    bool _2477;
    if (_2472)
    {
        _2477 = m_hay < 0.0;
    }
    else
    {
        _2477 = _2472;
    }
    if (_2477)
    {
        float2 m_tts = float2(int2(m_ground_data_map.get_width(), m_ground_data_map.get_height()));
        float2 m_tuv = (m_base_w.xz - material.m_ground_data_rect.xy) / material.m_ground_data_rect.zw;
        float2 m_tdu = float2(1.0 / m_tts.x, 0.0);
        float2 m_tdv = float2(0.0, 1.0 / m_tts.y);
        float2 m_tcell = (material.m_ground_data_rect.zw * 2.0) / m_tts;
        float2 m_grad = float2(m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv + m_tdu), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv - m_tdu), level(0.0)).x, m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv + m_tdv), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_tuv - m_tdv), level(0.0)).x) / m_tcell;
        float3 param_9 = m_base_w;
        float2 param_10 = m_grad;
        float3 m_terr = m_wc_terracette(param_9, param_10);
        float m_form = m_terr.z;
        if (m_form > 0.0)
        {
            float m_tread = m_terr.x;
            if (m_tread > 0.0)
            {
                if (fract(m_rnd * 33.09999847412109375) < (0.699999988079071044921875 * m_tread))
                {
                    m_h = 0.0;
                    m_w = 0.0;
                }
                m_h *= mix(1.0, 0.300000011920928955078125, m_tread);
            }
            else
            {
                m_h *= (1.0 + (0.1500000059604644775390625 * m_form));
            }
        }
    }
}

static inline __attribute__((always_inline))
float2 m_grass_band_scale(thread const float& m_p_w, thread const float& m_p_order, thread const float2& m_p_base_xz, thread const float4& m_p_fade_band, thread const float4& m_p_ring_band)
{
    if (m_p_w < 0.0)
    {
        float m_rd = fast::max(length(m_p_base_xz - m_p_fade_band.xy), 0.001000000047497451305389404296875);
        float m_rk = fast::min((m_p_ring_band.x * m_p_ring_band.x) / (m_rd * m_rd), 1.0);
        float _925;
        if (m_p_fade_band.w > 0.0)
        {
            _925 = fast::clamp((m_p_fade_band.z - m_rd) / m_p_fade_band.w, 0.0, 1.0);
        }
        else
        {
            _925 = 0.0;
        }
        float m_near_keep = _925;
        float _942;
        if (m_p_ring_band.z > 0.0)
        {
            _942 = fast::clamp((m_p_ring_band.y - m_rd) / m_p_ring_band.z, 0.0, 1.0);
        }
        else
        {
            _942 = 1.0;
        }
        float m_far_keep = _942;
        float m_rank = exp2((-floor(m_p_order)) / 1024.0);
        return float2(fast::min(rsqrt(m_rk), m_p_ring_band.w), smoothstep(1.0, 1.39999997615814208984375, ((m_rk * (1.0 - m_near_keep)) * m_far_keep) / m_rank));
    }
    if (m_p_fade_band.w > 0.0)
    {
        float m_keep_b = fast::clamp((m_p_fade_band.z - length(m_p_base_xz - m_p_fade_band.xy)) / m_p_fade_band.w, 0.0, 1.0);
        float m_order = floor(m_p_order) / 256.0;
        return float2(1.0, smoothstep(m_order, m_order + 0.1500000059604644775390625, m_keep_b * 1.14999997615814208984375));
    }
    return float2(1.0);
}

static inline __attribute__((always_inline))
float2 m_snow_pack_at(thread const float3& m_p_world_pos, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map)
{
    bool _4501 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_near_lies])[0u]) != 0u);
    bool _4512;
    if (_4501)
    {
        _4512 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_snow_world_lies])[0u]) != 0u);
    }
    else
    {
        _4512 = _4501;
    }
    if (_4512)
    {
        return float2(0.0);
    }
    float4 m_s = float4(0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
    {
        float2 m_wuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_world_rect].xy) / global_shader_uniforms.data[material.m_snow_world_rect].zw;
        bool _4542 = all(m_wuv >= float2(0.0));
        bool _4548;
        if (_4542)
        {
            _4548 = all(m_wuv <= float2(1.0));
        }
        else
        {
            _4548 = _4542;
        }
        if (_4548)
        {
            float2 m_wh = float2(0.5) / float2(int2(m_snow_world_map.get_width(), m_snow_world_map.get_height()));
            m_s = m_snow_world_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_wuv, m_wh, float2(1.0) - m_wh), level(0.0));
        }
    }
    if (((device float*)&global_shader_uniforms.data[material.m_snow_map_rect])[2u] > 0.0)
    {
        float2 m_nuv = (m_p_world_pos.xz - global_shader_uniforms.data[material.m_snow_map_rect].xy) / global_shader_uniforms.data[material.m_snow_map_rect].zw;
        float2 m_ne = fast::min(m_nuv, float2(1.0) - m_nuv);
        float _4606;
        if (((device float*)&global_shader_uniforms.data[material.m_snow_world_rect])[2u] > 0.0)
        {
            _4606 = fast::clamp(fast::min(m_ne.x, m_ne.y) * 10.0, 0.0, 1.0);
        }
        else
        {
            _4606 = step(0.0, fast::min(m_ne.x, m_ne.y));
        }
        float m_nw = _4606;
        if (m_nw > 0.0)
        {
            float2 m_half_texel = float2(0.5) / float2(int2(m_snow_map.get_width(), m_snow_map.get_height()));
            m_s = mix(m_s, m_snow_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, fast::clamp(m_nuv, m_half_texel, float2(1.0) - m_half_texel), level(0.0)), float4(m_nw));
        }
    }
    return float2(fast::max(m_s.x, 0.0), fast::max(m_s.w, 0.0) * 1000.0);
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
    bool _3761 = m_c.x > 0.0500000007450580596923828125;
    bool _3767;
    if (_3761)
    {
        _3767 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _3767 = _3761;
    }
    if (_3767)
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
            float _3807;
            if (m_z >= m_c.x)
            {
                _3807 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _3807 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _3807;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _3854 = m_c.z < 1.0;
    bool _3860;
    if (_3854)
    {
        _3860 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _3860 = _3854;
    }
    if (_3860)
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
float m_weather_patch(thread const float2& m_xz, thread const float& m_z, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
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
float m_grass_wind_fronts(thread const float& m_along_pos, thread const float& m_across_pos, thread const float& m_uc, thread const float& m_time, thread float& m_patchy, constant MaterialUniforms& material)
{
    float m_hc = fast::max(material.m_canopy_height, 0.0500000007450580596923828125);
    float m_a = m_along_pos - (m_uc * m_time);
    float m_bent = (m_along_pos + (m_hc * sin(((6.283199787139892578125 * m_across_pos) / (2.5 * m_hc)) + sin((6.283199787139892578125 * m_a) / (4.0 * m_hc))))) + ((0.5 * m_hc) * sin((6.283199787139892578125 * ((m_across_pos / m_hc) - (m_a / (2.5 * m_hc)))) + 2.0));
    m_patchy = 0.5 + ((0.5 * sin(6.283199787139892578125 * ((m_across_pos / (4.0 * m_hc)) + (m_a / (2.5 * m_hc))))) * sin((6.283199787139892578125 * ((m_across_pos / (1.5 * m_hc)) - (m_a / (3.0 * m_hc)))) + 1.7000000476837158203125));
    return m_bent;
}

static inline __attribute__((always_inline))
float3 m_grass_weather_wind(thread const float3& m_wp, thread const float& m_height, thread const float& m_omega0, thread const float& m_zeta, thread const float& m_jitter, thread const float& m_time, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts)
{
    bool _3884 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _3893;
    if (!_3884)
    {
        _3893 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _3893 = _3884;
    }
    if (_3893)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _3953 = m_su.x >= 0.0;
        bool _3959;
        if (_3953)
        {
            _3959 = m_su.y >= 0.0;
        }
        else
        {
            _3959 = _3953;
        }
        bool _3965;
        if (_3959)
        {
            _3965 = m_su.x <= 1.0;
        }
        else
        {
            _3965 = _3959;
        }
        bool _3971;
        if (_3965)
        {
            _3971 = m_su.y <= 1.0;
        }
        else
        {
            _3971 = _3965;
        }
        if (_3971)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _3992 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _3992;
    float param_3 = m_z;
    float param_4 = m_z0;
    float m_profile = m_weather_open_profile(param_3, param_4);
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_profile * m_f) * m_weather_patch(param_5, param_6, material, global_shader_uniforms));
    float3 m_v = float3(m_m.x, 0.0, m_m.y);
    float m_speed = length(m_m10);
    bool _4022 = m_speed < 0.001000000047497451305389404296875;
    bool _4031;
    if (!_4022)
    {
        _4031 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _4031 = _4022;
    }
    if (_4031)
    {
        return m_v;
    }
    float m_sigma = (((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] * m_speed) * sqrt(m_f);
    float2 m_ea = global_shader_uniforms.data[material.m_weather_wind_info].xy;
    float2 m_ec = float2(-m_ea.y, m_ea.x);
    float m_a = dot(m_wp.xz, m_ea);
    float m_cr = dot(m_wp.xz, m_ec);
    float3 m_g = float3(0.0);
    float m_c;
    for (int m_i = 0; m_i < 24; m_i++)
    {
        float4 m_w = m_weather_gusts.read(uint2(int2(m_i, 0)), 0);
        float m_r = (abs(m_w.x) * m_speed) / m_omega0;
        float m_ph = ((m_w.x * m_a) + (m_w.y * m_cr)) + m_w.w;
        if (m_r < 0.25)
        {
            m_c = m_w.z * cos(m_ph);
        }
        else
        {
            if (m_r > 4.0)
            {
                m_c = 0.0;
            }
            else
            {
                float m_re = 1.0 - (m_r * m_r);
                float m_im = (2.0 * m_zeta) * m_r;
                float m_mag = fast::max(sqrt((m_re * m_re) + (m_im * m_im)), 9.9999997473787516355514526367188e-05);
                m_c = ((m_w.z * fast::min(1.0 / m_mag, 1.0)) / m_mag) * ((cos(m_ph) * m_re) + (sin(m_ph) * m_im));
            }
        }
        if (m_i < 8)
        {
            m_g.x += m_c;
        }
        else
        {
            if (m_i < 16)
            {
                m_g.y += m_c;
            }
            else
            {
                m_g.z += m_c;
            }
        }
    }
    float2 m_along = m_m10 / float2(m_speed);
    float2 m_across = float2(-m_along.y, m_along.x);
    float m_f0 = m_omega0 / 6.283199787139892578125;
    float m_lu = 56.700000762939453125 / m_speed;
    float m_density = (((m_sigma * m_sigma) * 4.0) * m_lu) / powr(1.0 + ((6.0 * m_f0) * m_lu), 1.66666662693023681640625);
    float m_amp = sqrt(((m_density * 3.1415998935699462890625) * m_f0) / (4.0 * m_zeta));
    float m_uc = fast::max(((1.7999999523162841796875 * m_profile) * m_f) * m_speed, 0.300000011920928955078125);
    float m_wa = m_omega0 * (1.0 - m_zeta);
    float m_wb = m_omega0 * (1.0 + m_zeta);
    float m_across_pos = dot(m_wp.xz, m_across);
    float m_along_pos = dot(m_wp.xz, m_along);
    float param_7 = m_along_pos;
    float param_8 = m_across_pos;
    float param_9 = m_uc;
    float param_10 = m_time;
    float param_11;
    float _4272 = m_grass_wind_fronts(param_7, param_8, param_9, param_10, param_11, material);
    float m_patchy = param_11;
    m_along_pos = _4272;
    float m_res = (m_amp * m_patchy) * (cos((m_wa * (m_time - (m_along_pos / m_uc))) + (m_jitter * 2.0)) + cos(((m_wb * (m_time - (m_along_pos / m_uc))) + 2.099999904632568359375) + (m_jitter * 2.0)));
    float2 m_hz = (((m_along * m_g.x) + (m_across * m_g.y)) * m_sigma) + (m_along * m_res);
    return m_v + float3(m_hz.x, m_g.z * m_sigma, m_hz.y);
}

static inline __attribute__((always_inline))
float m_vegetation_kaimal_gusts(thread const float& m_along_pos, thread const float& m_u, thread const float& m_time, thread const float& m_jitter)
{
    float m_g = 0.0;
    float m_n = 0.0199999995529651641845703125;
    for (int m_i = 0; m_i < 4; m_i++)
    {
        float m_x = (m_n * 56.700000762939453125) / fast::max(m_u, 0.300000011920928955078125);
        float m_f = (4.0 * m_x) / powr(1.0 + (6.0 * m_x), 1.66666662693023681640625);
        m_g += ((0.300000011920928955078125 * sqrt((2.0 * m_f) * 1.09860002994537353515625)) * cos((((6.283199787139892578125 * m_n) * ((m_along_pos / fast::max(m_u, 0.300000011920928955078125)) - m_time)) + (float(m_i) * 2.099999904632568359375)) + (m_jitter * 0.5)));
        m_n *= 3.0;
    }
    return m_g;
}

static inline __attribute__((always_inline))
float3 m_grass_wind_ambient(thread const float3& m_wp, thread const float& m_h, thread const float& m_time, thread const float& m_omega0, thread const float& m_jitter, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] > 0.0)
    {
        float3 param = m_wp;
        float param_1 = m_h;
        float param_2 = m_omega0;
        float param_3 = 0.1500000059604644775390625;
        float param_4 = m_jitter;
        float param_5 = m_time;
        return m_grass_weather_wind(param, param_1, param_2, param_3, param_4, param_5, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts);
    }
    float m_s = length(material.m_fallback_wind);
    if (m_s < 9.9999997473787516355514526367188e-05)
    {
        return float3(0.0);
    }
    float2 m_d = material.m_fallback_wind / float2(m_s);
    float m_al = dot(m_wp.xz, m_d);
    float m_cr = dot(m_wp.xz, float2(-m_d.y, m_d.x));
    float param_6 = m_al;
    float param_7 = m_cr;
    float param_8 = 1.7999999523162841796875 * m_s;
    float param_9 = m_time;
    float param_10;
    float _4452 = m_grass_wind_fronts(param_6, param_7, param_8, param_9, param_10, material);
    float m_patchy = param_10;
    m_al = _4452;
    float param_11 = m_al;
    float param_12 = m_s;
    float param_13 = m_time;
    float param_14 = m_jitter;
    float m_g = 1.0 + (m_patchy * m_vegetation_kaimal_gusts(param_11, param_12, param_13, param_14));
    return float3(material.m_fallback_wind.x, 0.0, material.m_fallback_wind.y) * m_g;
}

static inline __attribute__((always_inline))
float3 m_fire_wind_at(thread const float2& m_xz, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_fire_wind_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_wind_rect])[2u] <= 0.0)
    {
        return float3(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_wind_rect].xy) / global_shader_uniforms.data[material.m_fire_wind_rect].zw;
    bool _3477 = any(m_uv < float2(0.0));
    bool _3484;
    if (!_3477)
    {
        _3484 = any(m_uv > float2(1.0));
    }
    else
    {
        _3484 = _3477;
    }
    if (_3484)
    {
        return float3(0.0);
    }
    float2 m_w = m_fire_wind_map.sample(SAMPLER_LINEAR_REPEAT, m_uv, level(0.0)).xy;
    return float3(m_w.x, 0.0, m_w.y);
}

static inline __attribute__((always_inline))
float3 m_grass_wind(thread const float3& m_wp, thread const float& m_h, thread const float& m_time, thread const float& m_omega0, thread const float& m_jitter, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_fire_wind_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts)
{
    float3 param = m_wp;
    float param_1 = m_h;
    float param_2 = m_time;
    float param_3 = m_omega0;
    float param_4 = m_jitter;
    float2 param_5 = m_wp.xz;
    return m_grass_wind_ambient(param, param_1, param_2, param_3, param_4, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts) + m_fire_wind_at(param_5, material, global_shader_uniforms, SAMPLER_LINEAR_REPEAT, m_fire_wind_map);
}

static inline __attribute__((always_inline))
float m_snow_press(thread const float2& m_p_pack, thread const float& m_p_stiffness)
{
    float m_load = (m_p_pack.y * 9.81000041961669921875) * m_p_pack.x;
    return smoothstep(0.0, 1.0, m_load / (300.0 * fast::max(m_p_stiffness * m_p_stiffness, 0.0500000007450580596923828125))) * smoothstep(0.0199999995529651641845703125, 0.0599999986588954925537109375, m_p_pack.x);
}

static inline __attribute__((always_inline))
float m_grass_ground_worn(thread const float2& m_p_xz, thread const float& m_p_resistance, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wear_map)
{
    bool _2838 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[3u] <= 0.0;
    bool _2847;
    if (!_2838)
    {
        _2847 = ((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u] <= 0.0;
    }
    else
    {
        _2847 = _2838;
    }
    if (_2847)
    {
        return 1.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_wear_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_wear_rect])[2u]);
    bool _2867 = any(m_uv < float2(0.0));
    bool _2874;
    if (!_2867)
    {
        _2874 = any(m_uv > float2(1.0));
    }
    else
    {
        _2874 = _2867;
    }
    if (_2874)
    {
        return 1.0;
    }
    float m_passes = m_ground_wear_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x;
    float m_x = (20.0 * m_passes) / fast::max(m_p_resistance, 1.0);
    float _2895;
    if (m_x > 0.0)
    {
        _2895 = (1.0 - smoothstep(2.5, 5.0, m_x)) / (1.0 + (m_x * m_x));
    }
    else
    {
        _2895 = 1.0;
    }
    return _2895;
}

static inline __attribute__((always_inline))
float4 m_grass_ground_mud(thread const float2& m_p_xz, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_ground_wet_map)
{
    if (!(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_plant_mud_lies])[0u]) != 0u))
    {
        return float4(0.0);
    }
    int2 m_ts = int2(m_ground_wet_map.get_width(), m_ground_wet_map.get_height());
    bool _2614 = m_ts.x < 5;
    bool _2621;
    if (!_2614)
    {
        _2621 = m_ts.y < 2;
    }
    else
    {
        _2621 = _2614;
    }
    if (_2621)
    {
        return float4(0.0);
    }
    float4 m_r = m_ground_wet_map.read(uint2(int2(0, m_ts.y - 1)), 0);
    bool _2639 = abs(m_r.w - 2.5) > 0.00999999977648258209228515625;
    bool _2658;
    if (!_2639)
    {
        _2658 = abs(m_ground_wet_map.read(uint2(int2(4, m_ts.y - 1)), 0).w - 6.5) > 0.00999999977648258209228515625;
    }
    else
    {
        _2658 = _2639;
    }
    bool _2665;
    if (!_2658)
    {
        _2665 = m_r.z <= 0.0;
    }
    else
    {
        _2665 = _2658;
    }
    if (_2665)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_p_xz - m_r.xy) / float2(m_r.z);
    bool _2680 = any(m_uv < float2(0.0));
    bool _2687;
    if (!_2680)
    {
        _2687 = any(m_uv > float2(1.0));
    }
    else
    {
        _2687 = _2680;
    }
    if (_2687)
    {
        return float4(0.0);
    }
    int m_blocks = 1;
    for (int m_k = 1; m_k < 8; m_k++)
    {
        bool _2703 = m_ts.x > m_k;
        bool _2723;
        if (_2703)
        {
            _2723 = abs(m_ground_wet_map.read(uint2(int2(m_k, m_ts.y - 1)), 0).w - (2.5 + float(m_k))) < 0.00999999977648258209228515625;
        }
        else
        {
            _2723 = _2703;
        }
        m_blocks += int(_2723);
    }
    bool _2734 = m_ts.x > 5;
    bool _2751;
    if (_2734)
    {
        _2751 = abs(m_ground_wet_map.read(uint2(int2(5, m_ts.y - 1)), 0).w - 7.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _2751 = _2734;
    }
    bool _2757 = m_ts.x > 6;
    bool _2774;
    if (_2757)
    {
        _2774 = abs(m_ground_wet_map.read(uint2(int2(6, m_ts.y - 1)), 0).w - 8.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _2774 = _2757;
    }
    bool _2779 = m_ts.x > 7;
    bool _2796;
    if (_2779)
    {
        _2796 = abs(m_ground_wet_map.read(uint2(int2(7, m_ts.y - 1)), 0).w - 9.5) < 0.00999999977648258209228515625;
    }
    else
    {
        _2796 = _2779;
    }
    int m_at = (((m_blocks - 1) - int(_2751)) - int(_2774)) - int(_2796);
    float m_rows = float((m_ts.y - 1) / m_blocks);
    float m_v = fast::clamp(m_uv.y * m_rows, 0.5, m_rows - 0.5) + (float(m_at) * m_rows);
    return m_ground_wet_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_uv.x, m_v / float(m_ts.y)), level(0.0));
}

static inline __attribute__((always_inline))
float3 m_grass_ground_opened(thread const float2& m_p_xz, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_wear_map, texture2d<float> m_ground_deform_map, texture2d<float> m_ground_deform_near_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u] <= 0.0)
    {
        float2 param = m_p_xz;
        float param_1 = 300.0;
        float m_worn = m_grass_ground_worn(param, param_1, material, global_shader_uniforms, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
        return float3(smoothstep(1.0, 0.60000002384185791015625, m_worn), 1.0 - m_worn, 0.0);
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_ground_deform_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_rect])[2u]);
    bool _2946 = any(m_uv < float2(0.0));
    bool _2953;
    if (!_2946)
    {
        _2953 = any(m_uv > float2(1.0));
    }
    else
    {
        _2953 = _2946;
    }
    if (_2953)
    {
        float2 param_2 = m_p_xz;
        float param_3 = 300.0;
        float m_worn_1 = m_grass_ground_worn(param_2, param_3, material, global_shader_uniforms, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
        return float3(smoothstep(1.0, 0.60000002384185791015625, m_worn_1), 1.0 - m_worn_1, 0.0);
    }
    float4 m_d = m_ground_deform_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    if (((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u] > 0.0)
    {
        float2 m_e = fast::min(m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy, (global_shader_uniforms.data[material.m_ground_deform_near_rect].xy + float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])) - m_p_xz);
        float m_nw = smoothstep(0.0, 1.0, fast::min(m_e.x, m_e.y));
        if (m_nw > 0.0)
        {
            m_d = mix(m_d, m_ground_deform_near_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_p_xz - global_shader_uniforms.data[material.m_ground_deform_near_rect].xy) / float2(((device float*)&global_shader_uniforms.data[material.m_ground_deform_near_rect])[2u])), level(0.0)), float4(m_nw));
        }
    }
    float m_regrown = fast::clamp((m_d.w - 1.0) / 0.0199999995529651641845703125, 0.0, 1.0);
    float2 param_4 = m_p_xz;
    float m_thrown = m_grass_ground_mud(param_4, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_ground_wet_map).x;
    float m_flat_ = fast::max(smoothstep(0.00200000009499490261077880859375, 0.008000000379979610443115234375, abs(m_d.x)) * (1.0 - fast::min(4.0 * m_regrown, 1.0)), smoothstep(0.02999999932944774627685546875, 0.1500000059604644775390625, abs(1.0 - m_d.z)) * (1.0 - m_thrown));
    float m_relief = smoothstep(0.00999999977648258209228515625, 0.039999999105930328369140625, abs(m_d.x)) * (1.0 - m_regrown);
    float _3081;
    if (m_d.w < 0.0)
    {
        _3081 = 1.0;
    }
    else
    {
        _3081 = smoothstep(0.0005000000237487256526947021484375, 0.0030000000260770320892333984375, m_d.y);
    }
    float m_water = _3081;
    float2 param_5 = m_p_xz;
    float param_6 = 300.0;
    float m_worn_2 = m_grass_ground_worn(param_5, param_6, material, global_shader_uniforms, SAMPLER_LINEAR_CLAMP, m_ground_wear_map);
    if (m_worn_2 < 1.0)
    {
        m_flat_ = fast::max(m_flat_, smoothstep(1.0, 0.60000002384185791015625, m_worn_2));
        m_water = fast::max(m_water, 1.0 - m_worn_2);
    }
    return float3(m_flat_, fast::max(m_relief, m_water), m_d.x);
}

static inline __attribute__((always_inline))
uint m_deer_mix32(thread uint& m_x)
{
    m_x ^= (m_x >> 16u);
    m_x *= 2146121005u;
    m_x ^= (m_x >> 15u);
    m_x *= 2221713035u;
    m_x ^= (m_x >> 16u);
    return m_x;
}

static inline __attribute__((always_inline))
float m_deer_unit(thread const uint& m_x)
{
    return float(m_x >> 8u) / 16777216.0;
}

static inline __attribute__((always_inline))
float3 m_deer_bed(thread const float2& m_p, thread const float& m_day)
{
    int2 m_c = int2(floor(m_p / float2(32.0)));
    uint param = (uint(m_c.y) * 2246822519u) ^ 233720813u;
    uint _503 = m_deer_mix32(param);
    uint param_1 = (uint(m_c.x) * 2654435761u) ^ _503;
    uint _506 = m_deer_mix32(param_1);
    uint m_h0 = _506;
    uint param_2 = m_h0;
    if (m_deer_unit(param_2) >= 0.4000000059604644775390625)
    {
        return float3(0.0);
    }
    float m_m = 3.7999999523162841796875;
    uint param_3 = m_h0 ^ 668265263u;
    uint _533 = m_deer_mix32(param_3);
    uint param_4 = _533;
    uint param_5 = m_h0 ^ 374761393u;
    uint _551 = m_deer_mix32(param_5);
    uint param_6 = _551;
    float2 m_site = float2(((float(m_c.x) * 32.0) + m_m) + ((32.0 - (2.0 * m_m)) * m_deer_unit(param_4)), ((float(m_c.y) * 32.0) + m_m) + ((32.0 - (2.0 * m_m)) * m_deer_unit(param_6)));
    float2 m_ds = m_p - m_site;
    if (dot(m_ds, m_ds) > 12.95999908447265625)
    {
        return float3(0.0);
    }
    uint param_7 = m_h0 ^ 3550635116u;
    uint _574 = m_deer_mix32(param_7);
    uint param_8 = _574;
    bool m_red = m_deer_unit(param_8) < 0.300000011920928955078125;
    uint param_9 = m_h0 ^ 4251993797u;
    uint _585 = m_deer_mix32(param_9);
    uint param_10 = _585;
    int m_n = 1 + int(m_deer_unit(param_10) * 2.999000072479248046875);
    float3 m_best = float3(0.0);
    float _625;
    float _654;
    float2 _788;
    for (int m_i = 0; m_i < m_n; m_i++)
    {
        uint param_11 = m_h0 ^ (2654435769u * uint(m_i + 1));
        uint _612 = m_deer_mix32(param_11);
        uint m_hb = _612;
        uint param_12 = m_hb ^ 1u;
        uint _617 = m_deer_mix32(param_12);
        uint param_13 = _617;
        float m_ang = m_deer_unit(param_13) * 6.283185482025146484375;
        if (m_i == 0)
        {
            _625 = 0.0;
        }
        else
        {
            uint param_14 = m_hb ^ 2u;
            uint _635 = m_deer_mix32(param_14);
            uint param_15 = _635;
            _625 = 2.599999904632568359375 * (0.449999988079071044921875 + (0.550000011920928955078125 * m_deer_unit(param_15)));
        }
        float m_dist = _625;
        float2 m_cc = m_site + (float2(cos(m_ang), sin(m_ang)) * m_dist);
        if (m_red)
        {
            uint param_16 = m_hb ^ 3u;
            uint _661 = m_deer_mix32(param_16);
            uint param_17 = _661;
            _654 = 1.2999999523162841796875 + (0.4000000059604644775390625 * m_deer_unit(param_17));
        }
        else
        {
            uint param_18 = m_hb ^ 3u;
            uint _671 = m_deer_mix32(param_18);
            uint param_19 = _671;
            _654 = 0.89999997615814208984375 + (0.300000011920928955078125 * m_deer_unit(param_19));
        }
        float m_len = _654;
        uint param_20 = m_hb ^ 4u;
        uint _682 = m_deer_mix32(param_20);
        uint param_21 = _682;
        float m_yaw = m_deer_unit(param_21) * 6.283185482025146484375;
        float2 m_ax = float2(cos(m_yaw), sin(m_yaw));
        float2 m_ay = float2(-m_ax.y, m_ax.x);
        float2 m_d = m_p - m_cc;
        float m_u = dot(m_d, m_ax) / (0.5 * m_len);
        float m_v = dot(m_d, m_ay) / (0.310000002384185791015625 * m_len);
        float m_q = sqrt((m_u * m_u) + (m_v * m_v));
        if (m_q >= 1.0)
        {
            continue;
        }
        uint param_22 = m_hb ^ 5u;
        uint _740 = m_deer_mix32(param_22);
        uint param_23 = _740;
        float m_period = 6.0 + (8.0 * m_deer_unit(param_23));
        uint param_24 = m_hb ^ 6u;
        uint _752 = m_deer_mix32(param_24);
        uint param_25 = _752;
        float m_age = mod(m_day + (m_period * m_deer_unit(param_25)), m_period);
        float m_press = (1.0 - smoothstep(0.699999988079071044921875, 1.0, m_q)) * (1.0 - smoothstep(0.5, 10.0, m_age));
        if (m_press <= m_best.x)
        {
            continue;
        }
        float m_turn = ((m_hb & 128u) != 0u) ? 1.0 : (-1.0);
        if (length(m_d) > 9.9999997473787516355514526367188e-05)
        {
            _788 = fast::normalize(m_d);
        }
        else
        {
            _788 = m_ax;
        }
        float2 m_radial = _788;
        float2 m_tang = float2(-m_radial.y, m_radial.x) * m_turn;
        m_best = float3(m_press, fast::normalize(m_tang + (m_radial * 0.449999988079071044921875)));
    }
    return m_best;
}

static inline __attribute__((always_inline))
float4 m_fire_state_at(thread const float2& m_xz, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    if (((device float*)&global_shader_uniforms.data[material.m_fire_char_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_fire_char_rect].xy) / global_shader_uniforms.data[material.m_fire_char_rect].zw;
    bool _854 = any(m_uv < float2(0.0));
    bool _862;
    if (!_854)
    {
        _862 = any(m_uv > float2(1.0));
    }
    else
    {
        _862 = _854;
    }
    if (_862)
    {
        return float4(0.0);
    }
    float4 m_s = m_fire_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0));
    return float4(m_s.x, m_s.y, (m_s.z * m_s.z) * 32.0, (m_s.w * m_s.w) * 48.0);
}

static inline __attribute__((always_inline))
float m_wc_terracette_soil(thread const float4& m_g)
{
    return smoothstep(0.0500000007450580596923828125, 0.20000000298023223876953125, m_g.x) * (1.0 - smoothstep(0.0199999995529651641845703125, 0.20000000298023223876953125, fast::max(fast::clamp(m_g.y, 0.0, 1.0), abs(m_g.z))));
}

static inline __attribute__((always_inline))
float m_wc_tc_int(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _3137;
    if (m_ph < 0.2800000011920928955078125)
    {
        _3137 = (((-0.5) * m_ph) * m_ph) + (0.14000000059604644775390625 * m_ph);
    }
    else
    {
        _3137 = (0.1944444477558135986328125 * (((1.0 - m_ph) * (1.0 - m_ph)) - 0.518400013446807861328125)) + (0.14000000059604644775390625 * (m_ph - 0.2800000011920928955078125));
    }
    return _3137;
}

static inline __attribute__((always_inline))
float m_wc_tc_o(thread const float& m_x)
{
    float m_ph = fract(m_x);
    float _3170;
    if (m_ph < 0.2800000011920928955078125)
    {
        _3170 = -m_ph;
    }
    else
    {
        _3170 = ((-0.2800000011920928955078125) * (1.0 - m_ph)) / 0.7200000286102294921875;
    }
    return _3170 + 0.14000000059604644775390625;
}

static inline __attribute__((always_inline))
float2 m_wc_terracette_step(thread const float3& m_p, thread const float2& m_grad, thread const float& m_width, thread const float& m_share)
{
    if (m_share <= 0.0)
    {
        return float2(0.0);
    }
    float3 param = m_p;
    float2 param_1 = m_grad;
    float3 m_t = m_wc_terracette(param, param_1);
    if (m_t.z <= 0.0)
    {
        return float2(0.0);
    }
    float m_steep = length(m_grad);
    float3 param_2 = float3(m_p.x, m_p.y - ((m_t.y - 0.14000000059604644775390625) * 2.0), m_p.z);
    float2 param_3 = m_grad;
    float m_k = m_wc_terracette(param_2, param_3).x * m_share;
    float m_d = fast::max(((0.5 * m_width) * m_steep) / 2.0, 0.0040000001899898052215576171875);
    if ((m_k <= 0.0) || (m_d >= 0.5))
    {
        return float2(0.0);
    }
    float m_f = 1.0 - smoothstep(0.300000011920928955078125, 0.5, m_d);
    float param_4 = m_t.y + m_d;
    float param_5 = m_t.y - m_d;
    float param_6 = m_t.y + m_d;
    float param_7 = m_t.y - m_d;
    return float2((2.0 * m_k) * (m_wc_tc_int(param_4) - m_wc_tc_int(param_5)), m_k * (m_wc_tc_o(param_6) - m_wc_tc_o(param_7))) * (m_f / (2.0 * m_d));
}

static inline __attribute__((always_inline))
float m_grass_terracette_lift(thread const float3& m_root, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_data_map, texture2d<float> m_terrain_geology_map)
{
    bool _3289 = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u] <= 0.0;
    bool _3296;
    if (!_3289)
    {
        _3296 = material.m_ground_data_rect.z <= 0.0;
    }
    else
    {
        _3296 = _3289;
    }
    if (_3296)
    {
        return 0.0;
    }
    float2 m_ts = float2(int2(m_ground_data_map.get_width(), m_ground_data_map.get_height()));
    float2 m_uv = (m_root.xz - material.m_ground_data_rect.xy) / material.m_ground_data_rect.zw;
    float2 m_du = float2(1.0 / m_ts.x, 0.0);
    float2 m_dv = float2(0.0, 1.0 / m_ts.y);
    float2 m_cell = (material.m_ground_data_rect.zw * 2.0) / m_ts;
    float2 m_grad = float2(m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_du), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_du), level(0.0)).x, m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_dv), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_dv), level(0.0)).x) / m_cell;
    float3 m_p = float3(m_root.x, m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).x, m_root.z);
    float m_share = ((device float*)&global_shader_uniforms.data[material.m_terrain_bank_relief])[1u];
    if (((device float*)&global_shader_uniforms.data[material.m_terrain_geology_rect])[2u] > 0.0)
    {
        float2 m_gs = float2(int2(m_terrain_geology_map.get_width(), m_terrain_geology_map.get_height()));
        float2 m_g = fast::clamp((m_root.xz - global_shader_uniforms.data[material.m_terrain_geology_rect].xy) / global_shader_uniforms.data[material.m_terrain_geology_rect].zw, float2(0.0), float2(1.0));
        float4 param = m_terrain_geology_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (((m_g * (m_gs - float2(1.0))) + float2(0.5)) / m_gs), level(0.0));
        m_share *= m_wc_terracette_soil(param);
    }
    float3 param_1 = m_p;
    float2 param_2 = m_grad;
    float param_3 = 0.5;
    float param_4 = m_share;
    return m_wc_terracette_step(param_1, param_2, param_3, param_4).x;
}

static inline __attribute__((always_inline))
void m_grass_blade_pose(thread const float3& m_base_w, thread const float3x3& m_to_local, thread const float4& m_custom, thread const float4& m_band, thread const float& m_time, thread const bool& m_wind_given, thread const float4& m_wind_lift, thread float4& m_r_pose0, thread float4& m_r_pose1, thread float4& m_r_pose2, thread float& m_graze, thread float& m_crop, thread float& m_hay, thread float3& m_cut, thread float& m_fairy_dead, thread float3& m_fairy, thread float3& m_melt, thread float2& m_wash, thread float2& m_snow_pk, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_graze_map, texture2d<float> m_terrain_frost_map, texture2d<float> m_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_mow_state, texture2d<float> m_ground_data_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_wear_map, texture2d<float> m_ground_deform_map, texture2d<float> m_ground_deform_near_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_fire_wind_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_trample_map, texture2d<float> m_lodge_map, texture2d<float> m_flood_map)
{
    float m_h = m_custom.x * material.m_season_height;
    float m_w = m_custom.y;
    float m_rest_lean = m_custom.z - (floor(m_custom.z / 4.0) * 4.0);
    float m_rnd = fract(m_custom.w);
    float3 param = m_base_w;
    float3x3 param_1 = m_to_local;
    float param_2 = m_rnd;
    float param_3 = m_h;
    float param_4 = m_w;
    float param_5;
    float param_6;
    float param_7;
    float3 param_8;
    float3 param_9;
    float param_10;
    float2 param_11;
    float3 param_12;
    float param_13;
    m_grass_blade_stand(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, material, global_shader_uniforms, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_graze_map, m_terrain_frost_map, m_mow_map, SAMPLER_NEAREST_CLAMP, m_mow_state, m_ground_data_map);
    m_h = param_3;
    m_w = param_4;
    m_graze = param_5;
    m_crop = param_6;
    m_hay = param_7;
    m_cut = param_8;
    float3 m_hay_shift = param_9;
    float m_hay_lift = param_10;
    float2 m_hay_lay = param_11;
    m_fairy = param_12;
    m_fairy_dead = param_13;
    bool m_ring_blade = m_w < 0.0;
    float param_14 = m_custom.y;
    float param_15 = m_custom.w;
    float2 param_16 = m_base_w.xz;
    float4 param_17 = m_band;
    float4 param_18 = material.m_ring_band;
    float2 m_band_s = m_grass_band_scale(param_14, param_15, param_16, param_17, param_18);
    m_w = abs(m_w) * m_band_s.x;
    float3 param_19 = m_base_w;
    m_snow_pk = m_snow_pack_at(param_19, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_snow_world_map, m_snow_map);
    bool _4776;
    if (!true)
    {
        _4776 = m_snow_pk.x > 0.00999999977648258209228515625;
    }
    else
    {
        _4776 = true;
    }
    bool m_shape = _4776;
    float2 m_off = float2(0.0, m_rest_lean);
    if (m_shape && true)
    {
        float m_omega0 = 6.283199787139892578125 * fast::clamp(2.5 * sqrt(0.680000007152557373046875 / fast::max(m_h, 0.0500000007450580596923828125)), 1.0, 4.0);
        float3 _4795;
        if (m_wind_given)
        {
            _4795 = m_wind_lift.xyz;
        }
        else
        {
            float3 param_20 = m_base_w;
            float param_21 = fast::max(m_h, 0.0500000007450580596923828125);
            float param_22 = m_time;
            float param_23 = m_omega0;
            float param_24 = m_rnd;
            _4795 = m_to_local * m_grass_wind(param_20, param_21, param_22, param_23, param_24, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, SAMPLER_LINEAR_REPEAT, m_fire_wind_map, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts);
        }
        float3 m_wind_l = _4795;
        float2 m_wl = m_wind_l.xz;
        float m_ws = length(m_wl);
        float m_bend = ((0.000869999988935887813568115234375 * (material.m_wind_response / 0.119999997317790985107421875)) * m_ws) * m_ws;
        float2 _4834;
        if (m_ws > 9.9999997473787516355514526367188e-05)
        {
            _4834 = m_wl / float2(m_ws);
        }
        else
        {
            _4834 = float2(0.0);
        }
        m_off += (_4834 * fast::min(m_bend, 1.2999999523162841796875));
        if (material.m_trample_rect.z > 0.0)
        {
            float2 m_tuv = (m_base_w.xz - material.m_trample_rect.xy) / material.m_trample_rect.zw;
            bool _4867 = all(m_tuv > float2(0.0));
            bool _4873;
            if (_4867)
            {
                _4873 = all(m_tuv < float2(1.0));
            }
            else
            {
                _4873 = _4867;
            }
            if (_4873)
            {
                float2 m_b = m_trample_map.sample(SAMPLER_LINEAR_CLAMP, m_tuv, level(0.0)).xy;
                float m_bl = length(m_b);
                if (m_bl > 0.001000000047497451305389404296875)
                {
                    float2 m_bd = (m_to_local * float3(m_b.x, 0.0, m_b.y)).xz;
                    m_off = mix(m_off, fast::normalize(m_bd) * 1.39999997615814208984375, float2(smoothstep(0.0, 1.0, fast::min(m_bl, 1.0))));
                }
            }
        }
    }
    float2 param_25 = m_snow_pk;
    float param_26 = 1.0;
    float m_snow_p = m_snow_press(param_25, param_26);
    if (m_snow_p > 0.0)
    {
        float m_sa = fract(m_rnd * 61.700000762939453125) * 6.283199787139892578125;
        m_off = mix(m_off, float2(cos(m_sa), sin(m_sa)) * 1.4500000476837158203125, float2(m_snow_p));
        m_h *= (1.0 - (smoothstep(0.0599999986588954925537109375, 0.119999997317790985107421875, m_snow_pk.x) * smoothstep(0.699999988079071044921875, 1.0, m_snow_p)));
    }
    m_melt = float3(0.0);
    if (material.m_snowmelt > 0.0)
    {
        float m_fi = fast::clamp((m_base_w.y - material.m_melt_band0.x) / material.m_melt_band0.y, 0.0, 14.99899959564208984375);
        int m_bi = int(m_fi);
        float2 m_lb = mix(material.m_melt_bands[m_bi].xy, material.m_melt_bands[m_bi + 1].xy, float2(fract(m_fi)));
        float2 param_27 = (m_base_w.xz * 0.0900000035762786865234375) + float2(41.0);
        float2 param_28 = (m_base_w.xz * 0.60000002384185791015625) + float2(5.0);
        float m_drift = ((m_grass_noise(param_27) - 0.5) * 16.0) + ((m_grass_noise(param_28) - 0.5) * 6.0);
        float m_lie = m_lb.x + m_drift;
        float m_since = m_lb.y - (fast::max(m_drift, 0.0) * 0.5);
        if (((m_lb.y >= 0.0) && (m_since >= 0.0)) && (m_lie > 20.0))
        {
            float m_mat = smoothstep(20.0, 60.0, m_lie) * (1.0 - smoothstep(4.0, 24.0, m_since));
            float2 param_29 = (m_base_w.xz * 0.449999988079071044921875) + float2(13.0);
            float m_swirl = (m_grass_noise(param_29) * 12.5659999847412109375) + ((fract(m_rnd * 37.09999847412109375) - 0.5) * 0.89999997615814208984375);
            m_off = mix(m_off, float2(cos(m_swirl), sin(m_swirl)) * 1.35000002384185791015625, float2(m_mat));
            float2 param_30 = (m_base_w.xz * 2.2000000476837158203125) + float2(9.1000003814697265625);
            float2 param_31 = (m_base_w.xz * 0.1500000059604644775390625) + float2(77.0);
            float m_spot = smoothstep(0.60000002384185791015625, 0.680000007152557373046875, m_grass_noise(param_30)) * smoothstep(0.300000011920928955078125, 0.5, m_grass_noise(param_31));
            float m_mould = (m_spot * smoothstep(45.0, 75.0, m_lie)) * (1.0 - smoothstep(12.0, 40.0, m_since));
            m_melt = float3(m_mat, m_mould, m_since);
        }
    }
    float2 param_32 = m_base_w.xz;
    float3 m_go = m_grass_ground_opened(param_32, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_wet_map, m_ground_wear_map, m_ground_deform_map, m_ground_deform_near_map);
    if ((m_go.x + m_go.y) > 0.0)
    {
        float m_ga = fract(m_rnd * 41.299999237060546875) * 6.283199787139892578125;
        m_off = mix(m_off, float2(cos(m_ga), sin(m_ga)) * 1.4500000476837158203125, float2(m_go.x));
        m_h *= (1.0 - (m_go.y * step(fract(m_rnd * 23.8999996185302734375), (0.9700000286102294921875 * m_go.y) + 0.0199999995529651641845703125)));
    }
    if (m_rnd > (1.0 - (material.m_dormant * 0.85000002384185791015625)))
    {
        float m_la = fract(m_rnd * 53.700000762939453125) * 6.283199787139892578125;
        m_off = (m_off * 0.4000000059604644775390625) + (float2(cos(m_la), sin(m_la)) * (0.89999997615814208984375 + (0.4000000059604644775390625 * fract(m_rnd * 17.299999237060546875))));
        m_h *= 0.800000011920928955078125;
    }
    if (material.m_lodge_rect.z > 0.0)
    {
        float2 m_luv = (m_base_w.xz - material.m_lodge_rect.xy) / material.m_lodge_rect.zw;
        bool _5189 = all(m_luv > float2(0.0));
        bool _5195;
        if (_5189)
        {
            _5195 = all(m_luv < float2(1.0));
        }
        else
        {
            _5195 = _5189;
        }
        if (_5195)
        {
            float3 m_lg = m_lodge_map.sample(SAMPLER_LINEAR_CLAMP, m_luv, level(0.0)).xyz;
            float m_la_1 = m_lg.z * (1.0 - m_graze);
            float m_lr = fract(m_rnd * 61.700000762939453125);
            bool _5217 = m_la_1 > 0.0040000001899898052215576171875;
            bool _5225;
            if (_5217)
            {
                _5225 = m_lr < (m_la_1 * 1.60000002384185791015625);
            }
            else
            {
                _5225 = _5217;
            }
            if (_5225)
            {
                float2 m_ld = (m_lg.xy * 2.0) - float2(1.0);
                float m_lj = (fract(m_rnd * 13.8999996185302734375) - 0.5) * 0.60000002384185791015625;
                m_ld = float2x2(float2(float2(cos(m_lj), sin(m_lj))), float2(float2(-sin(m_lj), cos(m_lj)))) * m_ld;
                float2 m_ldl = (m_to_local * float3(m_ld.x, 0.0, m_ld.y)).xz;
                float2 _5274;
                if (length(m_ldl) > 9.9999997473787516355514526367188e-05)
                {
                    _5274 = fast::normalize(m_ldl);
                }
                else
                {
                    _5274 = float2(0.0, 1.0);
                }
                m_ldl = _5274;
                float m_down = (m_lr < (m_la_1 * 1.0499999523162841796875)) ? 1.0 : 0.449999988079071044921875;
                m_off = mix(m_off, (m_ldl * (1.14999997615814208984375 + (0.300000011920928955078125 * fract(m_rnd * 7.30000019073486328125)))) * m_down, float2(mix(0.699999988079071044921875, 0.949999988079071044921875, m_down)));
                m_h *= mix(1.0, 0.930000007152557373046875, m_down);
            }
        }
    }
    float m_bed_face_up = 0.0;
    bool _5313 = material.m_deer_beds > 0.0;
    bool _5318;
    if (_5313)
    {
        _5318 = m_hay < 0.0;
    }
    else
    {
        _5318 = _5313;
    }
    if (_5318 && (m_h > 0.119999997317790985107421875))
    {
        float2 param_33 = m_base_w.xz;
        float param_34 = material.m_deer_bed_day;
        float3 m_bed = m_deer_bed(param_33, param_34);
        if (m_bed.x > 0.0)
        {
            float m_bj = (fract(m_rnd * 23.8999996185302734375) - 0.5) * 0.5;
            float2 m_bd_1 = float2x2(float2(float2(cos(m_bj), sin(m_bj))), float2(float2(-sin(m_bj), cos(m_bj)))) * m_bed.yz;
            float2 m_bdl = (m_to_local * float3(m_bd_1.x, 0.0, m_bd_1.y)).xz;
            float2 _5378;
            if (length(m_bdl) > 9.9999997473787516355514526367188e-05)
            {
                _5378 = fast::normalize(m_bdl);
            }
            else
            {
                _5378 = float2(0.0, 1.0);
            }
            m_bdl = _5378;
            float _5390;
            if (fract(m_rnd * 41.299999237060546875) < 0.800000011920928955078125)
            {
                _5390 = m_bed.x;
            }
            else
            {
                _5390 = 0.5 * m_bed.x;
            }
            float m_flat_k = _5390;
            m_off = mix(m_off, m_bdl * (1.2000000476837158203125 + (0.25 * fract(m_rnd * 3.7000000476837158203125))), float2(m_flat_k));
            m_h *= mix(1.0, 0.85000002384185791015625, m_bed.x);
            m_w *= mix(1.0, 2.7999999523162841796875, m_flat_k);
            m_bed_face_up = step(0.5, m_flat_k);
        }
    }
    m_wash = float2(0.0);
    if (material.m_flood_rect.z > 0.0)
    {
        float2 m_fuv = (m_base_w.xz - material.m_flood_rect.xy) / material.m_flood_rect.zw;
        bool _5442 = all(m_fuv > float2(0.0));
        bool _5448;
        if (_5442)
        {
            _5448 = all(m_fuv < float2(1.0));
        }
        else
        {
            _5448 = _5442;
        }
        if (_5448)
        {
            float4 m_fl = m_flood_map.sample(SAMPLER_LINEAR_CLAMP, m_fuv, level(0.0));
            float2 param_35 = (m_base_w.xz * 1.7000000476837158203125) + float2(3.0);
            float m_line = m_fl.x + ((m_grass_noise(param_35) - 0.5) * 0.0599999986588954925537109375);
            bool _5474 = m_fl.w > 0.5;
            bool _5480;
            if (_5474)
            {
                _5480 = m_fl.y >= 0.0;
            }
            else
            {
                _5480 = _5474;
            }
            float _5481;
            if (_5480)
            {
                _5481 = 1.0 - smoothstep(m_line - 0.039999999105930328369140625, m_line, m_base_w.y);
            }
            else
            {
                _5481 = 0.0;
            }
            float m_under = _5481;
            if (m_under > 0.0)
            {
                float m_comb = m_under * (1.0 - smoothstep(7.0, 35.0, m_fl.y));
                float2 _5510;
                if (m_fl.z < 50.0)
                {
                    _5510 = float2(cos(m_fl.z), sin(m_fl.z));
                }
                else
                {
                    _5510 = float2(cos(m_rnd * 6.283199787139892578125), sin(m_rnd * 6.283199787139892578125));
                }
                float2 m_fd = _5510;
                float m_fj = (fract(m_rnd * 19.700000762939453125) - 0.5) * 0.5;
                m_fd = float2x2(float2(float2(cos(m_fj), sin(m_fj))), float2(float2(-sin(m_fj), cos(m_fj)))) * m_fd;
                float2 m_fdl = (m_to_local * float3(m_fd.x, 0.0, m_fd.y)).xz;
                float2 _5568;
                if (length(m_fdl) > 9.9999997473787516355514526367188e-05)
                {
                    _5568 = fast::normalize(m_fdl);
                }
                else
                {
                    _5568 = float2(0.0, 1.0);
                }
                m_fdl = _5568;
                m_off = mix(m_off, m_fdl * (1.2999999523162841796875 + (0.20000000298023223876953125 * fract(m_rnd * 5.30000019073486328125))), float2(m_comb * 0.949999988079071044921875));
                float m_strand = smoothstep(m_line - 0.119999997317790985107421875, m_line - 0.070000000298023223876953125, m_base_w.y);
                m_h *= mix(1.0, mix(0.89999997615814208984375, 0.4000000059604644775390625, m_strand), m_comb);
                m_wash = float2(m_comb, m_under * (1.0 - smoothstep(20.0, 120.0, m_fl.y)));
            }
        }
    }
    float2 param_36 = m_base_w.xz;
    float4 m_fire_s = m_fire_state_at(param_36, material, global_shader_uniforms, m_fire_state_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    if (m_fire_s.x > 0.0)
    {
        float m_gone = smoothstep(0.0, 0.85000002384185791015625, m_fire_s.x);
        float m_stub = fast::clamp((0.02999999932944774627685546875 + (0.02999999932944774627685546875 * fract(m_rnd * 29.299999237060546875))) / fast::max(m_h, 0.00999999977648258209228515625), 0.0, 1.0);
        m_h *= mix(1.0, m_stub, m_gone);
        m_w *= mix(1.0, 0.60000002384185791015625, m_gone);
        m_off *= (1.0 - (0.800000011920928955078125 * m_gone));
    }
    if (m_hay >= 0.0)
    {
        m_off = m_hay_lay * (1.41999995708465576171875 + (0.0599999986588954925537109375 * fract(m_rnd * 9.69999980926513671875)));
    }
    float m_scale = m_band_s.y;
    m_r_pose0 = float4(m_off, m_h, m_w);
    m_r_pose1 = float4(m_crop, m_scale, m_bed_face_up + (m_ring_blade ? 2.0 : 0.0), m_go.z);
    float _5685;
    if (m_wind_given)
    {
        _5685 = m_wind_lift.w;
    }
    else
    {
        float3 param_37 = m_base_w;
        _5685 = m_grass_terracette_lift(param_37, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, SAMPLER_LINEAR_CLAMP, m_ground_data_map, m_terrain_geology_map);
    }
    m_r_pose2 = float4(m_hay_shift.x, m_hay_shift.z, m_hay_lift, _5685);
}

static inline __attribute__((always_inline))
float2 m_grass_rot(thread const float2& m_p, thread const float& m_a)
{
    float m_s = sin(m_a);
    float m_c = cos(m_a);
    return float2((m_c * m_p.x) - (m_s * m_p.y), (m_s * m_p.x) + (m_c * m_p.y));
}

static inline __attribute__((always_inline))
float m_grass_patch_drift(thread const float2& m_xz)
{
    float2 param = m_xz;
    float param_1 = 0.60000002384185791015625;
    float2 param_2 = (m_grass_rot(param, param_1) * 0.02099999971687793731689453125) + float2(5.19999980926513671875);
    float2 param_3 = m_xz;
    float param_4 = 2.099999904632568359375;
    float2 param_5 = (m_grass_rot(param_3, param_4) * 0.02099999971687793731689453125) - float2(7.900000095367431640625);
    float2 m_warp = float2(m_grass_noise(param_2), m_grass_noise(param_5)) - float2(0.5);
    float2 m_q = m_xz + (m_warp * 30.0);
    float2 param_6 = m_q;
    float param_7 = 0.37000000476837158203125;
    float2 param_8 = m_grass_rot(param_6, param_7) * 0.0142999999225139617919921875;
    float2 param_9 = m_q;
    float param_10 = 1.90999996662139892578125;
    float2 param_11 = (m_grass_rot(param_9, param_10) * 0.039999999105930328369140625) + float2(3.7000000476837158203125);
    float m_drift = (m_grass_noise(param_8) * 0.64999997615814208984375) + (m_grass_noise(param_11) * 0.3499999940395355224609375);
    float m_d = (m_drift - 0.5) * 2.2000000476837158203125;
    return m_d / (1.0 + abs(m_d));
}

static inline __attribute__((always_inline))
float m_grass_salt_burn(thread const float2& m_p_xz, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_spray_map)
{
    bool _5928 = ((device float*)&global_shader_uniforms.data[material.m_weather_spray_rect])[2u] <= 0.0;
    bool _5940;
    if (!_5928)
    {
        _5940 = !(as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_spray_lies])[0u]) != 0u);
    }
    else
    {
        _5940 = _5928;
    }
    if (_5940)
    {
        return 0.0;
    }
    float2 m_uv = (m_p_xz - global_shader_uniforms.data[material.m_weather_spray_rect].xy) / global_shader_uniforms.data[material.m_weather_spray_rect].zw;
    float2 m_e = fast::min(m_uv, float2(1.0) - m_uv);
    float m_edge = smoothstep(0.0, 0.0500000007450580596923828125, fast::min(m_e.x, m_e.y));
    float _5973;
    if (m_edge > 0.0)
    {
        _5973 = smoothstep(0.1500000059604644775390625, 0.85000002384185791015625, m_weather_spray_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y) * m_edge;
    }
    else
    {
        _5973 = 0.0;
    }
    return _5973;
}

static inline __attribute__((always_inline))
void m_grass_blade_weather(thread const float3& m_base_w, thread float& m_wet, thread float& m_frost, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_state_map, texture2d<float> m_weather_frost_map, texture2d<float> m_weather_contact_map)
{
    m_wet = 0.0;
    m_frost = 0.0;
    if (((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] > 0.0)
    {
        float2 m_half_texel = float2(0.5) / float2(int2(m_weather_state_map.get_width(), m_weather_state_map.get_height()));
        float2 m_uv = fast::clamp((m_base_w.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw, m_half_texel, float2(1.0) - m_half_texel);
        float _5740;
        if (as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_wet_lies])[0u]) != 0u)
        {
            _5740 = m_weather_state_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).y;
        }
        else
        {
            _5740 = 0.0;
        }
        m_wet = _5740;
        float _5758;
        if (as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_frost_lies])[0u]) != 0u)
        {
            _5758 = smoothstep(0.0, 0.300000011920928955078125, m_weather_frost_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(0.0)).x);
        }
        else
        {
            _5758 = 0.0;
        }
        m_frost = _5758;
    }
    bool _5776 = ((device float*)&global_shader_uniforms.data[material.m_weather_contact_rect])[2u] > 0.0;
    bool _5786;
    if (_5776)
    {
        _5786 = as_type<uint>(((device float*)&global_shader_uniforms.data[material.m_weather_contact_lies])[0u]) != 0u;
    }
    else
    {
        _5786 = _5776;
    }
    if (_5786)
    {
        float2 m_cuv = (m_base_w.xz - global_shader_uniforms.data[material.m_weather_contact_rect].xy) / global_shader_uniforms.data[material.m_weather_contact_rect].zw;
        float2 m_ce = fast::min(m_cuv, float2(1.0) - m_cuv);
        float m_edge = smoothstep(0.0, 0.100000001490116119384765625, fast::min(m_ce.x, m_ce.y));
        if (m_edge > 0.0)
        {
            m_wet = fast::max(m_wet, m_weather_contact_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cuv, level(0.0)).x * m_edge);
        }
    }
}

static inline __attribute__((always_inline))
void m_grass_blade_shade(thread const float3& m_base_w, thread const bool& m_ground, thread float& m_drift, thread float3& m_ground_n, thread float& m_salt, thread float& m_flush, thread float& m_wet, thread float& m_frost, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_ground_data_map, texture2d<float> m_weather_state_map, texture2d<float> m_weather_frost_map, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_spray_map)
{
    float2 param = m_base_w.xz;
    m_drift = m_grass_patch_drift(param);
    m_ground_n = float3(0.0, 1.0, 0.0);
    bool _6001;
    if (m_ground)
    {
        _6001 = material.m_ground_data_rect.z > 0.0;
    }
    else
    {
        _6001 = m_ground;
    }
    if (_6001)
    {
        float2 m_ts = float2(int2(m_ground_data_map.get_width(), m_ground_data_map.get_height()));
        float2 m_uv = (m_base_w.xz - material.m_ground_data_rect.xy) / material.m_ground_data_rect.zw;
        float2 m_du = float2(1.0 / m_ts.x, 0.0);
        float2 m_dv = float2(0.0, 1.0 / m_ts.y);
        float m_hx = m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_du), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_du), level(0.0)).x;
        float m_hz = m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv + m_dv), level(0.0)).x - m_ground_data_map.sample(SAMPLER_LINEAR_CLAMP, (m_uv - m_dv), level(0.0)).x;
        float2 m_cell = (material.m_ground_data_rect.zw * 2.0) / m_ts;
        m_ground_n = fast::normalize(float3((-m_hx) / m_cell.x, 1.0, (-m_hz) / m_cell.y));
    }
    float2 param_1 = m_base_w.xz;
    m_salt = m_grass_salt_burn(param_1, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_spray_map);
    m_flush = 0.0;
    if (material.m_burn_flush_rect.z > 0.0)
    {
        float2 m_fuv = (m_base_w.xz - material.m_burn_flush_rect.xy) / material.m_burn_flush_rect.zw;
        bool _6109 = all(m_fuv >= float2(0.0));
        bool _6115;
        if (_6109)
        {
            _6115 = all(m_fuv <= float2(1.0));
        }
        else
        {
            _6115 = _6109;
        }
        if (_6115)
        {
            m_flush = m_burn_flush_map.sample(SAMPLER_LINEAR_CLAMP, m_fuv, level(0.0)).x;
        }
    }
    float3 param_2 = m_base_w;
    float param_3;
    float param_4;
    m_grass_blade_weather(param_2, param_3, param_4, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_state_map, m_weather_frost_map, m_weather_contact_map);
    m_wet = param_3;
    m_frost = param_4;
}

static inline __attribute__((always_inline))
uint m_grass_put(thread const float& m_v, thread const uint& m_shift, thread const uint& m_bits)
{
    return uint((fast::clamp(m_v, 0.0, 1.0) * float((1u << m_bits) - 1u)) + 0.5) << m_shift;
}

static inline __attribute__((always_inline))
float m_grass_word(thread const uint& m_bits)
{
    return as_type<float>(((m_bits & 536870911u) | 1073741824u) | ((m_bits & 536870912u) << 2u));
}

static inline __attribute__((always_inline))
void m_grass_state_pack(thread float4& m_pose1, thread float4& m_pose2, thread float4& m_shade, thread const float& m_graze, thread const float& m_hay, thread const float3& m_cut, thread const float& m_fairy_dead, thread const float3& m_fairy, thread const float3& m_melt, thread const float2& m_wash, thread const float2& m_snow_pk, thread const float& m_drift, thread const float3& m_ground_n, thread const float& m_salt, thread const float& m_flush, thread const float& m_wet, thread const float& m_frost)
{
    float param = m_melt.x;
    uint param_1 = 2u;
    uint param_2 = 8u;
    float param_3 = m_melt.y;
    uint param_4 = 10u;
    uint param_5 = 8u;
    float param_6 = m_melt.z / 64.0;
    uint param_7 = 18u;
    uint param_8 = 8u;
    uint param_9 = (((uint(m_pose1.z + 0.5) | m_grass_put(param, param_1, param_2)) | m_grass_put(param_3, param_4, param_5)) | m_grass_put(param_6, param_7, param_8)) | ((m_fairy_dead > 0.5) ? 67108864u : 0u);
    m_pose1.z = m_grass_word(param_9);
    float2 m_hs = (m_pose2.xy / float2(5.0)) + float2(0.5);
    uint _6204;
    if (m_hay < 0.0)
    {
        _6204 = 0u;
    }
    else
    {
        _6204 = 1u + uint((fast::clamp(m_hay / 4.0, 0.0, 1.0) * 1022.0) + 0.5);
    }
    uint m_hay_q = _6204;
    float m_lift = m_pose2.z;
    float param_10 = m_hs.x;
    uint param_11 = 0u;
    uint param_12 = 15u;
    float param_13 = m_hs.y;
    uint param_14 = 15u;
    uint param_15 = 15u;
    uint param_16 = m_grass_put(param_10, param_11, param_12) | m_grass_put(param_13, param_14, param_15);
    m_pose2.x = m_grass_word(param_16);
    float param_17 = m_lift / 0.319999992847442626953125;
    uint param_18 = 0u;
    uint param_19 = 10u;
    float param_20 = m_cut.y;
    uint param_21 = 20u;
    uint param_22 = 10u;
    uint param_23 = (m_grass_put(param_17, param_18, param_19) | (m_hay_q << 10u)) | m_grass_put(param_20, param_21, param_22);
    m_pose2.y = m_grass_word(param_23);
    float param_24 = m_cut.z;
    uint param_25 = 0u;
    uint param_26 = 10u;
    float param_27 = m_wash.x;
    uint param_28 = 10u;
    uint param_29 = 10u;
    float param_30 = m_wash.y;
    uint param_31 = 20u;
    uint param_32 = 10u;
    uint param_33 = (m_grass_put(param_24, param_25, param_26) | m_grass_put(param_27, param_28, param_29)) | m_grass_put(param_30, param_31, param_32);
    m_pose2.z = m_grass_word(param_33);
    float param_34 = (m_drift * 0.5) + 0.5;
    uint param_35 = 0u;
    uint param_36 = 14u;
    float param_37 = m_snow_pk.x / 8.0;
    uint param_38 = 14u;
    uint param_39 = 16u;
    uint param_40 = m_grass_put(param_34, param_35, param_36) | m_grass_put(param_37, param_38, param_39);
    m_shade.x = m_grass_word(param_40);
    float param_41 = (m_ground_n.x * 0.5) + 0.5;
    uint param_42 = 0u;
    uint param_43 = 10u;
    float param_44 = (m_ground_n.z * 0.5) + 0.5;
    uint param_45 = 10u;
    uint param_46 = 10u;
    float param_47 = m_snow_pk.y / 1000.0;
    uint param_48 = 20u;
    uint param_49 = 10u;
    uint param_50 = (m_grass_put(param_41, param_42, param_43) | m_grass_put(param_44, param_45, param_46)) | m_grass_put(param_47, param_48, param_49);
    m_shade.y = m_grass_word(param_50);
    float param_51 = m_graze;
    uint param_52 = 0u;
    uint param_53 = 8u;
    float param_54 = m_salt;
    uint param_55 = 8u;
    uint param_56 = 8u;
    float param_57 = m_flush;
    uint param_58 = 16u;
    uint param_59 = 8u;
    float param_60 = m_fairy.x + m_fairy.z;
    uint param_61 = 24u;
    uint param_62 = 6u;
    uint param_63 = ((m_grass_put(param_51, param_52, param_53) | m_grass_put(param_54, param_55, param_56)) | m_grass_put(param_57, param_58, param_59)) | m_grass_put(param_60, param_61, param_62);
    m_shade.z = m_grass_word(param_63);
    float param_64 = m_wet;
    uint param_65 = 0u;
    uint param_66 = 10u;
    float param_67 = m_frost;
    uint param_68 = 10u;
    uint param_69 = 10u;
    float param_70 = m_cut.x;
    uint param_71 = 20u;
    uint param_72 = 10u;
    uint param_73 = (m_grass_put(param_64, param_65, param_66) | m_grass_put(param_67, param_68, param_69)) | m_grass_put(param_70, param_71, param_72);
    m_shade.w = m_grass_word(param_73);
}

static inline __attribute__((always_inline))
void state_run(thread const uint& p_base, thread const float4x4& p_node, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_fire_state_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_terrain_climate_map, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> m_burn_flush_map, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_graze_map, texture2d<float> m_terrain_frost_map, texture2d<float> m_mow_map, sampler SAMPLER_NEAREST_CLAMP, texture2d<float> m_mow_state, texture2d<float> m_ground_data_map, texture2d<float> m_ground_wet_map, texture2d<float> m_ground_wear_map, texture2d<float> m_ground_deform_map, texture2d<float> m_ground_deform_near_map, texture2d<float> m_terrain_geology_map, texture2d<float> m_fire_wind_map, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map, texture2d<float> m_weather_gusts, texture2d<float> m_snow_world_map, texture2d<float> m_snow_map, texture2d<float> m_trample_map, texture2d<float> m_lodge_map, texture2d<float> m_flood_map, texture2d<float> m_weather_state_map, texture2d<float> m_weather_frost_map, texture2d<float> m_weather_contact_map, texture2d<float> m_weather_spray_map, thread uint& state_index, device RecordsRef* thread & records, device Dispatches& __restrict dispatches, thread uint& state_dispatch, thread float4x4& state_model, thread float4& state_custom, thread float4& state_color, thread spvUnsafeArray<float4, 4>& state_out, thread bool& state_cull, thread float& state_time, thread bool& state_previous)
{
    DispatchParams _6486;
    _6486.model[0] = dispatches.data[state_dispatch].model[0];
    _6486.model[1] = dispatches.data[state_dispatch].model[1];
    _6486.model[2] = dispatches.data[state_dispatch].model[2];
    _6486.prev_model[0] = dispatches.data[state_dispatch].prev_model[0];
    _6486.prev_model[1] = dispatches.data[state_dispatch].prev_model[1];
    _6486.prev_model[2] = dispatches.data[state_dispatch].prev_model[2];
    _6486.count = dispatches.data[state_dispatch].count;
    _6486.stride = dispatches.data[state_dispatch].stride;
    _6486.color_offset = dispatches.data[state_dispatch].color_offset;
    _6486.custom_offset = dispatches.data[state_dispatch].custom_offset;
    _6486.current_base = dispatches.data[state_dispatch].current_base;
    _6486.previous_base = dispatches.data[state_dispatch].previous_base;
    _6486.per = dispatches.data[state_dispatch].per;
    _6486.format_2d = dispatches.data[state_dispatch].format_2d;
    _6486.records_address = dispatches.data[state_dispatch].records_address;
    _6486.states_address = dispatches.data[state_dispatch].states_address;
    _6486.first_group = dispatches.data[state_dispatch].first_group;
    _6486.cull_offset = dispatches.data[state_dispatch].cull_offset;
    _6486.previous = dispatches.data[state_dispatch].previous;
    _6486.pad0 = dispatches.data[state_dispatch].pad0;
    DispatchParams p = _6486;
    uint ofs = p_base + (state_index * p.stride);
    uint param = p_base;
    DispatchParams param_1 = p;
    state_model = p_node * state_record_model(param, param_1, state_index, records);
    float4 _6509;
    if (p.custom_offset != 4294967295u)
    {
        _6509 = records->data[ofs + p.custom_offset];
    }
    else
    {
        _6509 = float4(0.0);
    }
    state_custom = _6509;
    float4 _6525;
    if (p.color_offset != 4294967295u)
    {
        _6525 = records->data[ofs + p.color_offset];
    }
    else
    {
        _6525 = float4(1.0);
    }
    state_color = _6525;
    state_out[0] = float4(0.0);
    state_out[1] = float4(0.0);
    state_out[2] = float4(0.0);
    state_out[3] = float4(0.0);
    state_cull = false;
    float3 param_2 = state_model[3].xyz;
    float4 param_3 = state_custom;
    bool m_gone = m_grass_blade_gone(param_2, param_3, material);
    state_cull = m_gone;
    state_out[0] = float4(0.0);
    state_out[1] = float4(0.0);
    state_out[2] = float4(0.0);
    state_out[3] = float4(0.0);
    if ((!m_gone) && (material.m_blade_state != 0u))
    {
        float3 m_base_w = (state_model * float4(0.0, 0.0, 0.0, 1.0)).xyz;
        float3x3 m_to_local = spvInverse3x3(float3x3(state_model[0].xyz, state_model[1].xyz, state_model[2].xyz));
        float3 param_4 = m_base_w;
        float3x3 param_5 = m_to_local;
        float4 param_6 = state_custom;
        float4 param_7 = material.m_fade_band;
        float param_8 = state_time;
        bool param_9 = false;
        float4 param_10 = float4(0.0);
        float4 param_11;
        float4 param_12;
        float4 param_13;
        float param_14;
        float param_15;
        float param_16;
        float3 param_17;
        float param_18;
        float3 param_19;
        float3 param_20;
        float2 param_21;
        float2 param_22;
        m_grass_blade_pose(param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, material, global_shader_uniforms, m_fire_state_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_terrain_climate_map, SAMPLER_LINEAR_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_graze_map, m_terrain_frost_map, m_mow_map, SAMPLER_NEAREST_CLAMP, m_mow_state, m_ground_data_map, m_ground_wet_map, m_ground_wear_map, m_ground_deform_map, m_ground_deform_near_map, m_terrain_geology_map, m_fire_wind_map, m_weather_wind_map, m_weather_shelter_map, m_weather_gusts, m_snow_world_map, m_snow_map, m_trample_map, m_lodge_map, m_flood_map);
        float4 m_s0 = param_11;
        float4 m_s1 = param_12;
        float4 m_s2 = param_13;
        float m_graze = param_14;
        float m_crop = param_15;
        float m_hay = param_16;
        float3 m_cut = param_17;
        float m_fairy_dead = param_18;
        float3 m_fairy = param_19;
        float3 m_melt = param_20;
        float2 m_wash = param_21;
        float2 m_snow_pk = param_22;
        float m_drift = 0.0;
        float m_salt = 0.0;
        float m_flush = 0.0;
        float m_wet = 0.0;
        float m_frost = 0.0;
        float3 m_ground_n = float3(0.0, 1.0, 0.0);
        if (!state_previous)
        {
            float3 param_23 = m_base_w;
            bool param_24 = true;
            float param_25;
            float3 param_26;
            float param_27;
            float param_28;
            float param_29;
            float param_30;
            m_grass_blade_shade(param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_burn_flush_map, SAMPLER_LINEAR_CLAMP, m_ground_data_map, m_weather_state_map, m_weather_frost_map, m_weather_contact_map, m_weather_spray_map);
            m_drift = param_25;
            m_ground_n = param_26;
            m_salt = param_27;
            m_flush = param_28;
            m_wet = param_29;
            m_frost = param_30;
        }
        float4 param_31 = m_s1;
        float4 param_32 = m_s2;
        float param_34 = m_graze;
        float param_35 = m_hay;
        float3 param_36 = m_cut;
        float param_37 = m_fairy_dead;
        float3 param_38 = m_fairy;
        float3 param_39 = m_melt;
        float2 param_40 = m_wash;
        float2 param_41 = m_snow_pk;
        float param_42 = m_drift;
        float3 param_43 = m_ground_n;
        float param_44 = m_salt;
        float param_45 = m_flush;
        float param_46 = m_wet;
        float param_47 = m_frost;
        float4 param_33;
        m_grass_state_pack(param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, param_46, param_47);
        m_s1 = param_31;
        m_s2 = param_32;
        float4 m_s3 = param_33;
        state_out[0] = m_s0;
        state_out[1] = m_s1;
        state_out[2] = m_s2;
        state_out[3] = m_s3;
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint group = params.group_base + gl_WorkGroupID.x;
    uint lo = params.dispatch;
    uint hi = (params.dispatch + params.dispatch_count) - 1u;
    uint state_index;
    device RecordsRef* records;
    uint state_dispatch;
    float4x4 state_model;
    float4 state_custom;
    float4 state_color;
    spvUnsafeArray<float4, 4> state_out;
    bool state_cull;
    float state_time;
    bool state_previous;
    device StatesRef* states;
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
    DispatchParams _6762;
    _6762.model[0] = (*spvDescriptorSet2.dispatches).data[lo].model[0];
    _6762.model[1] = (*spvDescriptorSet2.dispatches).data[lo].model[1];
    _6762.model[2] = (*spvDescriptorSet2.dispatches).data[lo].model[2];
    _6762.prev_model[0] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[0];
    _6762.prev_model[1] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[1];
    _6762.prev_model[2] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[2];
    _6762.count = (*spvDescriptorSet2.dispatches).data[lo].count;
    _6762.stride = (*spvDescriptorSet2.dispatches).data[lo].stride;
    _6762.color_offset = (*spvDescriptorSet2.dispatches).data[lo].color_offset;
    _6762.custom_offset = (*spvDescriptorSet2.dispatches).data[lo].custom_offset;
    _6762.current_base = (*spvDescriptorSet2.dispatches).data[lo].current_base;
    _6762.previous_base = (*spvDescriptorSet2.dispatches).data[lo].previous_base;
    _6762.per = (*spvDescriptorSet2.dispatches).data[lo].per;
    _6762.format_2d = (*spvDescriptorSet2.dispatches).data[lo].format_2d;
    _6762.records_address = (*spvDescriptorSet2.dispatches).data[lo].records_address;
    _6762.states_address = (*spvDescriptorSet2.dispatches).data[lo].states_address;
    _6762.first_group = (*spvDescriptorSet2.dispatches).data[lo].first_group;
    _6762.cull_offset = (*spvDescriptorSet2.dispatches).data[lo].cull_offset;
    _6762.previous = (*spvDescriptorSet2.dispatches).data[lo].previous;
    _6762.pad0 = (*spvDescriptorSet2.dispatches).data[lo].pad0;
    DispatchParams p = _6762;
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
    state_run(param, param_1, (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_climate_map, spvDescriptorSet0.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_burn_flush_map, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_graze_map, spvDescriptorSet3.m_terrain_frost_map, spvDescriptorSet3.m_mow_map, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_mow_state, spvDescriptorSet3.m_ground_data_map, spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_fire_wind_map, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map, spvDescriptorSet3.m_weather_gusts, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_trample_map, spvDescriptorSet3.m_lodge_map, spvDescriptorSet3.m_flood_map, spvDescriptorSet3.m_weather_state_map, spvDescriptorSet3.m_weather_frost_map, spvDescriptorSet3.m_weather_contact_map, spvDescriptorSet3.m_weather_spray_map, state_index, records, (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull, state_time, state_previous);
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
    state_run(param_2, param_3, (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_fire_state_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_terrain_climate_map, spvDescriptorSet0.SAMPLER_LINEAR_REPEAT, spvDescriptorSet3.m_burn_flush_map, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet3.m_graze_map, spvDescriptorSet3.m_terrain_frost_map, spvDescriptorSet3.m_mow_map, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, spvDescriptorSet3.m_mow_state, spvDescriptorSet3.m_ground_data_map, spvDescriptorSet3.m_ground_wet_map, spvDescriptorSet3.m_ground_wear_map, spvDescriptorSet3.m_ground_deform_map, spvDescriptorSet3.m_ground_deform_near_map, spvDescriptorSet3.m_terrain_geology_map, spvDescriptorSet3.m_fire_wind_map, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map, spvDescriptorSet3.m_weather_gusts, spvDescriptorSet3.m_snow_world_map, spvDescriptorSet3.m_snow_map, spvDescriptorSet3.m_trample_map, spvDescriptorSet3.m_lodge_map, spvDescriptorSet3.m_flood_map, spvDescriptorSet3.m_weather_state_map, spvDescriptorSet3.m_weather_frost_map, spvDescriptorSet3.m_weather_contact_map, spvDescriptorSet3.m_weather_spray_map, state_index, records, (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull, state_time, state_previous);
    out_base = (1u + (p.count * p.per)) + (index * p.per);
    for (uint k_1 = 0u; k_1 < p.per; k_1++)
    {
        states->data[out_base + k_1] = state_out[k_1];
    }
}

