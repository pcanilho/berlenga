#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct m_DisplayParameters
{
    float3 m_scale;
    float m_hue_rotation;
    float m_animation_speed;
    float m_animation_offset;
    float m_lifetime;
    float4 m_color;
    float m_emission_texture_position;
};

struct m_DynamicsParameters
{
    float m_angle;
    float m_angular_velocity;
    float m_initial_velocity_multiplier;
    float m_directional_velocity;
    float m_radial_velocity;
    float m_orbit_velocity;
};

struct m_PhysicalParameters
{
    float m_linear_accel;
    float m_radial_accel;
    float m_tangent_accel;
    float m_damping;
};

struct MaterialUniforms
{
    packed_float3 m_direction;
    float m_spread;
    float m_flatness;
    float m_inherit_emitter_velocity_ratio;
    float m_initial_linear_velocity_min;
    float m_initial_linear_velocity_max;
    float m_directional_velocity_min;
    float m_directional_velocity_max;
    float m_angular_velocity_min;
    float m_angular_velocity_max;
    float m_orbit_velocity_min;
    float m_orbit_velocity_max;
    float m_radial_velocity_min;
    float m_radial_velocity_max;
    float m_linear_accel_min;
    float m_linear_accel_max;
    float m_radial_accel_min;
    float m_radial_accel_max;
    float m_tangent_accel_min;
    float m_tangent_accel_max;
    float m_damping_min;
    float m_damping_max;
    float m_initial_angle_min;
    float m_initial_angle_max;
    float m_scale_min;
    float m_scale_max;
    float m_hue_variation_min;
    float m_hue_variation_max;
    float m_anim_speed_min;
    float m_anim_speed_max;
    float m_anim_offset_min;
    float m_anim_offset_max;
    float m_lifetime_randomness;
    float3 m_emission_shape_offset;
    float3 m_emission_shape_scale;
    packed_float3 m_velocity_pivot;
    int m_emission_texture_point_count;
    float4 m_color_value;
    packed_float3 m_gravity;
    float m_wind_drag;
    float m_wind_height;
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
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct Params
{
    float lifetime;
    uint clear;
    uint total_particles;
    uint trail_size;
    uint use_fractional_delta;
    uint sub_emitter_mode;
    uint can_emit;
    uint trail_pass;
};

struct Attractor
{
    float4x4 transform;
    packed_float3 extents;
    uint type;
    uint texture_index;
    float strength;
    float attenuation;
    float directionality;
};

struct Collider
{
    float4x4 transform;
    packed_float3 extents;
    uint type;
    uint texture_index;
    float scale;
    uint pad[2];
};

struct FrameParams
{
    uint emitting;
    float system_phase;
    float prev_system_phase;
    uint cycle;
    float explosiveness;
    float randomness;
    float time;
    float delta;
    uint frame;
    float amount_ratio;
    uint woken_from;
    uint pad2;
    uint random_seed;
    uint attractor_count;
    uint collider_count;
    float particle_size;
    float4x4 emission_transform;
    packed_float3 emitter_velocity;
    float interp_to_end;
    Attractor attractors[32];
    Collider colliders[32];
};

struct FrameHistory
{
    FrameParams data[1];
};

struct ParticleData
{
    float4x4 xform;
    packed_float3 velocity;
    uint flags;
    float4 color;
    float4 custom;
    float4 userdata1;
};

struct Particles
{
    ParticleData data[1];
};

struct ParticleEmission
{
    float4x4 xform;
    packed_float3 velocity;
    uint flags;
    float4 color;
    float4 custom;
};

struct SourceEmission
{
    int particle_count;
    uint pad0;
    uint pad1;
    uint pad2;
    ParticleEmission data[1];
};

struct DestEmission
{
    int particle_count;
    int particle_max;
    uint pad1;
    uint pad2;
    ParticleEmission data[1];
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

struct spvDescriptorSetBuffer1
{
    device FrameHistory* __restrict frame_history [[id(0)]];
    device Particles* __restrict particles [[id(1)]];
    device SourceEmission* __restrict src_particles [[id(2)]];
    device DestEmission* __restrict dst_particles [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    array<texture3d<float>, 7> sdf_vec_textures [[id(0)]];
    texture2d<float> height_field_texture [[id(7)]];
};

struct spvDescriptorSetBuffer3
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_emission_texture_normal [[id(1)]];
    texture2d<float> m_emission_texture_points [[id(2)]];
    texture2d<float> m_weather_wind_map [[id(3)]];
    texture2d<float> m_weather_gusts [[id(4)]];
    texture2d<float> m_weather_shelter_map [[id(5)]];
    texture2d<float> m_weather_terrain_map [[id(6)]];
};

static inline __attribute__((always_inline))
uint hash(thread uint& x)
{
    x = ((x >> 16u) ^ x) * 73244475u;
    x = ((x >> 16u) ^ x) * 73244475u;
    x = (x >> 16u) ^ x;
    return x;
}

static inline __attribute__((always_inline))
uint m_hash(thread uint& m_x)
{
    m_x = ((m_x >> 16u) ^ m_x) * 73244475u;
    m_x = ((m_x >> 16u) ^ m_x) * 73244475u;
    m_x = (m_x >> 16u) ^ m_x;
    return m_x;
}

static inline __attribute__((always_inline))
float m_rand_from_seed(thread uint& m_seed)
{
    int m_s = int(m_seed);
    if (m_s == 0)
    {
        m_s = 305420679;
    }
    int m_k = m_s / 127773;
    m_s = (16807 * (m_s - (m_k * 127773))) - (2836 * m_k);
    if (m_s < 0)
    {
        m_s += 2147483647;
    }
    m_seed = uint(m_s);
    return float(m_seed % 65536u) / 65535.0;
}

static inline __attribute__((always_inline))
void m_calculate_initial_display_params(thread m_DisplayParameters& m_params, thread uint& m_alt_seed, constant MaterialUniforms& material)
{
    float m_pi = 3.141590118408203125;
    uint param = m_alt_seed;
    float _282 = m_rand_from_seed(param);
    m_alt_seed = param;
    m_params.m_scale = float3(mix(material.m_scale_min, material.m_scale_max, _282));
    m_params.m_scale = sign(m_params.m_scale) * fast::max(abs(m_params.m_scale), float3(0.001000000047497451305389404296875));
    uint param_1 = m_alt_seed;
    float _309 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    m_params.m_hue_rotation = (m_pi * 2.0) * mix(material.m_hue_variation_min, material.m_hue_variation_max, _309);
    uint param_2 = m_alt_seed;
    float _323 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    m_params.m_animation_speed = mix(material.m_anim_speed_min, material.m_anim_speed_max, _323);
    uint param_3 = m_alt_seed;
    float _336 = m_rand_from_seed(param_3);
    m_alt_seed = param_3;
    m_params.m_animation_offset = mix(material.m_anim_offset_min, material.m_anim_offset_max, _336);
    uint param_4 = m_alt_seed;
    float _347 = m_rand_from_seed(param_4);
    m_alt_seed = param_4;
    m_params.m_lifetime = 1.0 - (material.m_lifetime_randomness * _347);
    m_params.m_color = material.m_color_value;
    uint param_5 = m_alt_seed;
    float _361 = m_rand_from_seed(param_5);
    m_alt_seed = param_5;
    m_params.m_emission_texture_position = _361;
}

static inline __attribute__((always_inline))
void m_calculate_initial_dynamics_params(thread m_DynamicsParameters& m_params, thread uint& m_alt_seed, constant MaterialUniforms& material)
{
    uint param = m_alt_seed;
    float _372 = m_rand_from_seed(param);
    m_alt_seed = param;
    m_params.m_angle = mix(material.m_initial_angle_min, material.m_initial_angle_max, _372);
    uint param_1 = m_alt_seed;
    float _384 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    m_params.m_angular_velocity = mix(material.m_angular_velocity_min, material.m_angular_velocity_max, _384);
    uint param_2 = m_alt_seed;
    float _394 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    m_params.m_initial_velocity_multiplier = mix(material.m_initial_linear_velocity_min, material.m_initial_linear_velocity_max, _394);
    uint param_3 = m_alt_seed;
    float _405 = m_rand_from_seed(param_3);
    m_alt_seed = param_3;
    m_params.m_directional_velocity = mix(material.m_directional_velocity_min, material.m_directional_velocity_max, _405);
    uint param_4 = m_alt_seed;
    float _417 = m_rand_from_seed(param_4);
    m_alt_seed = param_4;
    m_params.m_radial_velocity = mix(material.m_radial_velocity_min, material.m_radial_velocity_max, _417);
    uint param_5 = m_alt_seed;
    float _429 = m_rand_from_seed(param_5);
    m_alt_seed = param_5;
    m_params.m_orbit_velocity = mix(material.m_orbit_velocity_min, material.m_orbit_velocity_max, _429);
}

static inline __attribute__((always_inline))
void m_calculate_initial_physical_params(thread m_PhysicalParameters& m_params, thread uint& m_alt_seed, constant MaterialUniforms& material)
{
    uint param = m_alt_seed;
    float _441 = m_rand_from_seed(param);
    m_alt_seed = param;
    m_params.m_linear_accel = mix(material.m_linear_accel_min, material.m_linear_accel_max, _441);
    uint param_1 = m_alt_seed;
    float _453 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    m_params.m_radial_accel = mix(material.m_radial_accel_min, material.m_radial_accel_max, _453);
    uint param_2 = m_alt_seed;
    float _465 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    m_params.m_tangent_accel = mix(material.m_tangent_accel_min, material.m_tangent_accel_max, _465);
    uint param_3 = m_alt_seed;
    float _477 = m_rand_from_seed(param_3);
    m_alt_seed = param_3;
    m_params.m_damping = mix(material.m_damping_min, material.m_damping_max, _477);
}

static inline __attribute__((always_inline))
float4 m_rotate_hue(thread const float4& m_current_color, thread const float& m_hue_rot_angle)
{
    float m_hue_rot_c = cos(m_hue_rot_angle);
    float m_hue_rot_s = sin(m_hue_rot_angle);
    float4x4 _706 = float4x4(float4(0.7009999752044677734375, -0.58700001239776611328125, -0.114000000059604644775390625, 0.0), float4(-0.2989999949932098388671875, 0.41299998760223388671875, -0.114000000059604644775390625, 0.0), float4(-0.300000011920928955078125, -0.587999999523162841796875, 0.885999977588653564453125, 0.0), float4(0.0)) * m_hue_rot_c;
    float4x4 _719 = float4x4(float4(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625, 0.0) + _706[0], float4(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625, 0.0) + _706[1], float4(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625, 0.0) + _706[2], float4(0.0, 0.0, 0.0, 1.0) + _706[3]);
    float4x4 _734 = float4x4(float4(0.16799999773502349853515625, 0.3300000131130218505859375, -0.4970000088214874267578125, 0.0), float4(-0.328000009059906005859375, 0.0350000001490116119384765625, 0.291999995708465576171875, 0.0), float4(1.25, -1.0499999523162841796875, -0.20299999415874481201171875, 0.0), float4(0.0)) * m_hue_rot_s;
    float4x4 m_hue_rot_mat = float4x4(_719[0] + _734[0], _719[1] + _734[1], _719[2] + _734[2], _719[3] + _734[3]);
    return m_hue_rot_mat * m_current_color;
}

static inline __attribute__((always_inline))
void m_process_display_param(thread m_DisplayParameters& m_parameters, thread const float& m_lifetime)
{
    float4 param = m_parameters.m_color;
    float param_1 = m_parameters.m_hue_rotation;
    m_parameters.m_color = m_rotate_hue(param, param_1);
}

static inline __attribute__((always_inline))
float3 m_calculate_initial_position(thread const m_DisplayParameters& m_params, thread const uint& m_alt_seed, constant MaterialUniforms& material, texture2d<float> m_emission_texture_points, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float m_pi = 3.141590118408203125;
    float3 m_pos = float3(0.0);
    int m_point = min((material.m_emission_texture_point_count - 1), int(m_params.m_emission_texture_position * float(material.m_emission_texture_point_count)));
    int2 m_emission_tex_size = int2(m_emission_texture_points.get_width(), m_emission_texture_points.get_height());
    int2 m_emission_tex_ofs = int2(spvSMod(m_point, m_emission_tex_size.x), m_point / m_emission_tex_size.x);
    m_pos = m_emission_texture_points.read(uint2(m_emission_tex_ofs), 0).xyz;
    return (m_pos * material.m_emission_shape_scale) + material.m_emission_shape_offset;
}

static inline __attribute__((always_inline))
float m_rand_from_seed_m1_p1(thread uint& m_seed)
{
    uint param = m_seed;
    float _544 = m_rand_from_seed(param);
    m_seed = param;
    return (_544 * 2.0) - 1.0;
}

static inline __attribute__((always_inline))
float3 m_get_random_direction_from_spread(thread uint& m_alt_seed, thread const float& m_spread_angle, constant MaterialUniforms& material)
{
    float m_pi = 3.141590118408203125;
    float m_degree_to_rad = m_pi / 180.0;
    float m_spread_rad = m_spread_angle * m_degree_to_rad;
    uint param = m_alt_seed;
    float _562 = m_rand_from_seed_m1_p1(param);
    m_alt_seed = param;
    float m_angle1_rad = _562 * m_spread_rad;
    uint param_1 = m_alt_seed;
    float _569 = m_rand_from_seed_m1_p1(param_1);
    m_alt_seed = param_1;
    float m_angle2_rad = (_569 * m_spread_rad) * (1.0 - material.m_flatness);
    float3 m_direction_xz = float3(sin(m_angle1_rad), 0.0, cos(m_angle1_rad));
    float3 m_direction_yz = float3(0.0, sin(m_angle2_rad), cos(m_angle2_rad));
    m_direction_yz.z /= fast::max(9.9999997473787516355514526367188e-05, sqrt(abs(m_direction_yz.z)));
    float3 m_spread_direction = float3(m_direction_xz.x * m_direction_yz.z, m_direction_yz.y, m_direction_xz.z * m_direction_yz.z);
    float3 _620;
    if (length(float3(material.m_direction)) > 0.0)
    {
        _620 = fast::normalize(float3(material.m_direction));
    }
    else
    {
        _620 = float3(0.0, 0.0, 1.0);
    }
    float3 m_direction_nrm = _620;
    float3 m_binormal = cross(float3(0.0, 1.0, 0.0), m_direction_nrm);
    if (length(m_binormal) < 9.9999997473787516355514526367188e-05)
    {
        m_binormal = float3(0.0, 0.0, 1.0);
    }
    m_binormal = fast::normalize(m_binormal);
    float3 m_normal = cross(m_binormal, m_direction_nrm);
    m_spread_direction = ((m_binormal * m_spread_direction.x) + (m_normal * m_spread_direction.y)) + (m_direction_nrm * m_spread_direction.z);
    return fast::normalize(m_spread_direction);
}

static inline __attribute__((always_inline))
float3 safe_normalize(thread const float3& direction)
{
    if (length(direction) < 0.001000000047497451305389404296875)
    {
        return float3(0.0);
    }
    return fast::normalize(direction);
}

static inline __attribute__((always_inline))
float3 m_process_radial_displacement(thread const m_DynamicsParameters& m_param, thread const float& m_lifetime, thread uint& m_alt_seed, thread const float4x4& m_transform, thread const float4x4& m_emission_transform, thread const float& m_delta, constant MaterialUniforms& material)
{
    float3 m_radial_displacement = float3(0.0);
    if (m_delta < 0.001000000047497451305389404296875)
    {
        return m_radial_displacement;
    }
    float m_radial_displacement_multiplier = 1.0;
    float3 m_global_pivot = (m_emission_transform * float4(material.m_velocity_pivot[0], material.m_velocity_pivot[1], material.m_velocity_pivot[2], 1.0)).xyz;
    if (length(m_transform[3].xyz - m_global_pivot) > 0.00999999977648258209228515625)
    {
        m_radial_displacement = (fast::normalize(m_transform[3].xyz - m_global_pivot) * m_radial_displacement_multiplier) * m_param.m_radial_velocity;
    }
    else
    {
        uint param = m_alt_seed;
        float param_1 = 360.0;
        float3 _817 = m_get_random_direction_from_spread(param, param_1, material);
        m_alt_seed = param;
        m_radial_displacement = _817 * m_param.m_radial_velocity;
    }
    if ((m_radial_displacement_multiplier * m_param.m_radial_velocity) < 0.0)
    {
        m_radial_displacement = fast::normalize(m_radial_displacement) * fast::min(abs(m_radial_displacement_multiplier * m_param.m_radial_velocity), length(m_transform[3].xyz - m_global_pivot) / m_delta);
    }
    return m_radial_displacement;
}

static inline __attribute__((always_inline))
void m_process_physical_parameters(thread const m_PhysicalParameters& m_params, thread const float& m_lifetime_percent)
{
}

static inline __attribute__((always_inline))
float4 m_weather_terrain(thread const float2& m_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map)
{
    bool _860 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[2u] <= 0.0;
    bool _870;
    if (!_860)
    {
        _870 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_rect])[2u] <= 0.0;
    }
    else
    {
        _870 = _860;
    }
    if (_870)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float2 m_u = (m_xz - global_shader_uniforms.data[material.m_weather_terrain_rect].xy) / global_shader_uniforms.data[material.m_weather_terrain_rect].zw;
    bool _893 = m_u.x < 0.0;
    bool _900;
    if (!_893)
    {
        _900 = m_u.y < 0.0;
    }
    else
    {
        _900 = _893;
    }
    bool _907;
    if (!_900)
    {
        _907 = m_u.x > 1.0;
    }
    else
    {
        _907 = _900;
    }
    bool _914;
    if (!_907)
    {
        _914 = m_u.y > 1.0;
    }
    else
    {
        _914 = _907;
    }
    if (_914)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float4 m_t = m_weather_terrain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_u, level(0.0));
    m_t.w += ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[0u];
    return m_t;
}

static inline __attribute__((always_inline))
float m_weather_height_above_ground(thread const float3& m_wp, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map)
{
    float2 param = m_wp.xz;
    float m_g = m_weather_terrain(param, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map).w;
    float _948;
    if (m_g > (-100000000.0))
    {
        _948 = m_g;
    }
    else
    {
        _948 = ((device float*)&global_shader_uniforms.data[material.m_weather_ground_height])[0u];
    }
    return m_wp.y - _948;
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
    bool _2173 = m_c.x > 0.0500000007450580596923828125;
    bool _2179;
    if (_2173)
    {
        _2179 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _2179 = _2173;
    }
    if (_2179)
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
            float _2220;
            if (m_z >= m_c.x)
            {
                _2220 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _2220 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _2220;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _2267 = m_c.z < 1.0;
    bool _2273;
    if (_2267)
    {
        _2273 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _2273 = _2267;
    }
    if (_2273)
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
float3 m_weather_terrain_wind(thread const float4& m_t, thread const float2& m_mean, thread const float& m_h, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float m_fade = exp((-fast::max(m_h, 0.0)) / fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[1u], 1.0));
    float m_w = 1.0 + ((m_t.x - 1.0) * m_fade);
    float m_a = m_t.y * m_fade;
    float2 m_m = float2((m_mean.x * cos(m_a)) - (m_mean.y * sin(m_a)), (m_mean.x * sin(m_a)) + (m_mean.y * cos(m_a))) * m_w;
    return float3(m_m.x, (length(m_m) * m_t.z) * m_fade, m_m.y);
}

static inline __attribute__((always_inline))
float3 m_weather_gust(thread const float3& m_wp, thread const float2& m_mean10, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_gusts)
{
    float m_speed = length(m_mean10);
    bool _1550 = m_speed < 0.001000000047497451305389404296875;
    bool _1560;
    if (!_1550)
    {
        _1560 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _1560 = _1550;
    }
    if (_1560)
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
float3 m_weather_eddy(thread const float3& m_wp, thread const float& m_h, thread const float& m_sigma, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float m_inv = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[2u];
    float m_s = m_h * m_inv;
    bool _1307 = m_inv <= 0.0;
    bool _1317;
    if (!_1307)
    {
        _1317 = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] <= 0.0;
    }
    else
    {
        _1317 = _1307;
    }
    if (((_1317 || (m_sigma <= 0.0)) || (m_s <= 0.0)) || (m_s >= 4.0))
    {
        return float3(0.0);
    }
    float3 m_q = float3((m_wp.x - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[0u]) * m_inv, (m_wp.y * m_inv) + ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[3u], (m_wp.z - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[1u]) * m_inv);
    float m_sr = fast::min(m_s, 1.0);
    float _1366;
    if (m_s < 1.0)
    {
        _1366 = (((15.0 * m_sr) - (((10.0 * m_sr) * m_sr) * m_sr)) + (((((3.0 * m_sr) * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _1366 = 1.0;
    }
    float m_ramp = _1366;
    float _1397;
    if (m_s < 1.0)
    {
        _1397 = ((15.0 - ((30.0 * m_sr) * m_sr)) + ((((15.0 * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _1397 = 0.0;
    }
    float m_ramp_slope = _1397;
    float m_t = fast::clamp((m_s - 2.0) * 0.5, 0.0, 1.0);
    float m_fade = 1.0 - ((m_t * m_t) * (3.0 - (2.0 * m_t)));
    float _1434;
    if (m_s > 2.0)
    {
        _1434 = ((-3.0) * m_t) * (1.0 - m_t);
    }
    else
    {
        _1434 = 0.0;
    }
    float m_fade_slope = _1434;
    float m_r = m_ramp * m_fade;
    float m_rs = (m_ramp_slope * m_fade) + (m_ramp * m_fade_slope);
    float3x3 m_turn = transpose(float3x3(float3(0.0, 0.800000011920928955078125, 0.60000002384185791015625), float3(-0.800000011920928955078125, 0.36000001430511474609375, -0.4799999892711639404296875), float3(-0.60000002384185791015625, -0.4799999892711639404296875, 0.63999998569488525390625)));
    float3 m_tq = m_turn * m_q;
    float3 param = m_tq;
    int param_1 = 0;
    float3 param_2;
    float _1482 = m_weather_eddy_noise(param, param_1, param_2);
    float3 m_g0 = param_2;
    float m_n0 = _1482;
    float3 param_3 = m_tq;
    int param_4 = 1;
    float3 param_5;
    float _1489 = m_weather_eddy_noise(param_3, param_4, param_5);
    float3 m_g1 = param_5;
    float3 param_6 = m_tq;
    int param_7 = 2;
    float3 param_8;
    float _1497 = m_weather_eddy_noise(param_6, param_7, param_8);
    float3 m_g2 = param_8;
    float m_n2 = _1497;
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
    bool _2368 = m_R <= 0.0;
    bool _2377;
    if (!_2368)
    {
        _2377 = m_r > (5.0 * m_R);
    }
    else
    {
        _2377 = _2368;
    }
    bool _2385;
    if (!_2377)
    {
        _2385 = m_h > (10.0 * m_R);
    }
    else
    {
        _2385 = _2377;
    }
    if (_2385)
    {
        return float3(0.0);
    }
    float m_q = m_r / m_R;
    float m_sw = abs(m_v.w);
    float _2401;
    if (m_q < 1.0)
    {
        _2401 = m_q;
    }
    else
    {
        _2401 = 1.0 / m_q;
    }
    float m_vt = (m_sw * _2401) * (1.0 - smoothstep(3.0, 5.0, m_q));
    float m_vh = 1.0 - smoothstep(4.0 * m_R, 10.0 * m_R, m_h);
    float3 m_w = float3(0.0, m_up * exp((-m_q) * m_q), 0.0);
    if (m_r > 9.9999997473787516355514526367188e-05)
    {
        float2 m_rad = m_d / float2(m_r);
        float2 m_tg = float2(-m_rad.y, m_rad.x) * sign(m_v.w);
        float m_inflow = (((0.300000011920928955078125 * m_sw) * fast::min(m_q, 1.0)) * (1.0 - smoothstep(0.5 * m_R, m_R, m_h))) * (1.0 - smoothstep(2.0, 4.0, m_q));
        float2 _2475 = (m_tg * m_vt) - (m_rad * m_inflow);
        m_w.x = _2475.x;
        m_w.z = _2475.y;
    }
    return m_w * m_vh;
}

static inline __attribute__((always_inline))
float3 m_weather_vortices(thread const float3& m_wp, thread const float& m_h, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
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
    float _1733;
    if (m_x <= 0.0)
    {
        _1733 = 0.0;
    }
    else
    {
        float param = 0.699999988079071044921875 * m_x;
        _1733 = (1.5499999523162841796875 * powr(m_x, 0.16666667163372039794921875)) * (1.0 - m_weather_erf(param));
    }
    return _1733;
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
    bool _1778 = m_along < 0.0;
    bool _1786;
    if (!_1778)
    {
        _1786 = m_along > m_b.z;
    }
    else
    {
        _1786 = _1778;
    }
    if (_1786 || (m_since <= 0.0))
    {
        return float3(0.0);
    }
    float _1798;
    if (m_since < m_c.x)
    {
        _1798 = m_since / m_c.x;
    }
    else
    {
        _1798 = exp((-(m_since - m_c.x)) / m_c.y);
    }
    float m_env = _1798;
    float m_across = length(m_rel - (m_a.zw * m_along));
    float m_fade = exp((((-0.5) * m_across) * m_across) / (m_b.y * m_b.y)) * (1.0 - smoothstep(0.60000002384185791015625 * m_b.z, m_b.z, m_along));
    float m_ref = fast::min(10.0, 0.18359999358654022216796875 * m_c.z);
    float param = fast::max(m_h, 0.0) / m_c.z;
    float param_1 = m_ref / m_c.z;
    float m_prof = m_weather_wood_profile(param) / m_weather_wood_profile(param_1);
    return float3(m_a.z, 0.0, m_a.w) * (((m_b.x * m_env) * m_fade) * m_prof);
}

static inline __attribute__((always_inline))
float3 m_weather_gust_fronts(thread const float3& m_wp, thread const float& m_h, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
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
float3 m_weather_wind(thread const float3& m_wp, thread const float& m_height, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_gusts, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map)
{
    bool _2560 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _2569;
    if (!_2560)
    {
        _2569 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _2569 = _2560;
    }
    if (_2569)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _2628 = m_su.x >= 0.0;
        bool _2634;
        if (_2628)
        {
            _2634 = m_su.y >= 0.0;
        }
        else
        {
            _2634 = _2628;
        }
        bool _2640;
        if (_2634)
        {
            _2640 = m_su.x <= 1.0;
        }
        else
        {
            _2640 = _2634;
        }
        bool _2646;
        if (_2640)
        {
            _2646 = m_su.y <= 1.0;
        }
        else
        {
            _2646 = _2640;
        }
        if (_2646)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _2667 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _2667;
    float param_3 = m_z;
    float param_4 = m_z0;
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_weather_open_profile(param_3, param_4) * m_f) * m_weather_patch(param_5, param_6, material, global_shader_uniforms));
    float3 m_mean = float3(m_m.x, 0.0, m_m.y);
    float m_gs = 1.0;
    float2 param_7 = m_wp.xz;
    float4 m_t = m_weather_terrain(param_7, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map);
    bool _2699 = m_t.x != 1.0;
    bool _2706;
    if (!_2699)
    {
        _2706 = m_t.y != 0.0;
    }
    else
    {
        _2706 = _2699;
    }
    bool _2713;
    if (!_2706)
    {
        _2713 = m_t.z != 0.0;
    }
    else
    {
        _2713 = _2706;
    }
    if (_2713)
    {
        float4 param_8 = m_t;
        float2 param_9 = m_m;
        float param_10 = m_z;
        m_mean = m_weather_terrain_wind(param_8, param_9, param_10, material, global_shader_uniforms);
        float _2726;
        if (length(m_m) > 9.9999997473787516355514526367188e-05)
        {
            _2726 = length(m_mean.xz) / length(m_m);
        }
        else
        {
            _2726 = 1.0;
        }
        m_gs = _2726;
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
    return ((m_mean + ((m_weather_gust(param_11, param_12, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_gusts) + m_weather_eddy(param_13, param_14, param_15, material, global_shader_uniforms)) * (sqrt(m_f) * m_gs))) + m_weather_vortices(param_16, param_17, material, global_shader_uniforms)) + m_weather_gust_fronts(param_18, param_19, material, global_shader_uniforms);
}

static inline __attribute__((always_inline))
float3 m_normalize_or_else(thread const float3& m_dus_in, float3 m_dus_else)
{
    if (all(m_dus_in == float3(0.0)))
    {
        return m_dus_else;
    }
    return fast::normalize(m_dus_in);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint particle = gl_GlobalInvocationID.x;
    if (params.trail_size > 1u)
    {
        if (params.trail_pass != 0u)
        {
            if (particle >= (params.total_particles * (params.trail_size - 1u)))
            {
                return;
            }
            particle += ((particle / (params.trail_size - 1u)) + 1u);
        }
        else
        {
            if (particle >= params.total_particles)
            {
                return;
            }
            particle *= params.trail_size;
        }
    }
    if (particle >= (params.total_particles * params.trail_size))
    {
        return;
    }
    uint index = particle / params.trail_size;
    uint frame = particle % params.trail_size;
    bool apply_forces = true;
    bool apply_velocity = true;
    float local_delta = (*spvDescriptorSet1.frame_history).data[frame].delta;
    float mass = 1.0;
    bool restart = false;
    bool restart_position = false;
    bool restart_rotation_scale = false;
    bool restart_velocity = false;
    bool restart_color = false;
    bool restart_custom = false;
    bool _2880 = particle >= (*spvDescriptorSet1.frame_history).data[0].woken_from;
    bool _2887;
    if (_2880)
    {
        _2887 = !(params.trail_pass != 0u);
    }
    else
    {
        _2887 = _2880;
    }
    bool _2893;
    if (_2887)
    {
        _2893 = params.trail_size == 1u;
    }
    else
    {
        _2893 = _2887;
    }
    bool woken = _2893;
    if ((params.clear != 0u) || woken)
    {
        (*spvDescriptorSet1.particles).data[particle].color = float4(1.0);
        (*spvDescriptorSet1.particles).data[particle].custom = float4(0.0);
        (*spvDescriptorSet1.particles).data[particle].velocity = float3(0.0);
        (*spvDescriptorSet1.particles).data[particle].flags = 0u;
        (*spvDescriptorSet1.particles).data[particle].xform = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    if (params.trail_pass != 0u)
    {
        uint src_idx = index * params.trail_size;
        if (((*spvDescriptorSet1.particles).data[src_idx].flags & 2u) != 0u)
        {
            (*spvDescriptorSet1.particles).data[particle].color = (*spvDescriptorSet1.particles).data[src_idx].color;
            (*spvDescriptorSet1.particles).data[particle].custom = (*spvDescriptorSet1.particles).data[src_idx].custom;
            (*spvDescriptorSet1.particles).data[particle].velocity = float3((*spvDescriptorSet1.particles).data[src_idx].velocity);
            (*spvDescriptorSet1.particles).data[particle].flags = 4u | (((*spvDescriptorSet1.frame_history).data[0].frame & 65535u) << 16u);
            (*spvDescriptorSet1.particles).data[particle].xform = (*spvDescriptorSet1.particles).data[src_idx].xform;
            (*spvDescriptorSet1.particles).data[particle].userdata1 = (*spvDescriptorSet1.particles).data[src_idx].userdata1;
        }
        if (!(((*spvDescriptorSet1.particles).data[src_idx].flags & 1u) != 0u))
        {
            (*spvDescriptorSet1.particles).data[particle].flags = 0u;
            return;
        }
        bool _2988 = ((*spvDescriptorSet1.particles).data[particle].flags & 4u) != 0u;
        bool _3000;
        if (_2988)
        {
            _3000 = ((*spvDescriptorSet1.particles).data[particle].flags >> 16u) == ((*spvDescriptorSet1.frame_history).data[frame].frame & 65535u);
        }
        else
        {
            _3000 = _2988;
        }
        if (_3000)
        {
            (*spvDescriptorSet1.particles).data[particle].flags = 1u | ((*spvDescriptorSet1.particles).data[src_idx].flags & 4294901760u);
            return;
        }
    }
    else
    {
        (*spvDescriptorSet1.particles).data[particle].flags &= 4294967293u;
    }
    bool collided = false;
    float3 collision_normal = float3(0.0);
    float collision_depth = 0.0;
    float3 attractor_force = float3(0.0);
    if ((!(params.trail_pass != 0u)) && (params.sub_emitter_mode != 0u))
    {
        if (!(((*spvDescriptorSet1.particles).data[particle].flags & 1u) != 0u))
        {
            int _3050 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet1.src_particles).particle_count, -1, memory_order_relaxed);
            int src_index = _3050 - 1;
            if (src_index >= 0)
            {
                (*spvDescriptorSet1.particles).data[particle].flags = 3u | ((*spvDescriptorSet1.frame_history).data[frame].cycle << 16u);
                restart = true;
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 1u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[3] = (*spvDescriptorSet1.src_particles).data[src_index].xform[3];
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[3] = float4(0.0, 0.0, 0.0, 1.0);
                    restart_position = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 2u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[0] = (*spvDescriptorSet1.src_particles).data[src_index].xform[0];
                    (*spvDescriptorSet1.particles).data[particle].xform[1] = (*spvDescriptorSet1.src_particles).data[src_index].xform[1];
                    (*spvDescriptorSet1.particles).data[particle].xform[2] = (*spvDescriptorSet1.src_particles).data[src_index].xform[2];
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[0] = float4(1.0, 0.0, 0.0, 0.0);
                    (*spvDescriptorSet1.particles).data[particle].xform[1] = float4(0.0, 1.0, 0.0, 0.0);
                    (*spvDescriptorSet1.particles).data[particle].xform[2] = float4(0.0, 0.0, 1.0, 0.0);
                    restart_rotation_scale = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 4u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].velocity = float3((*spvDescriptorSet1.src_particles).data[src_index].velocity);
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].velocity = float3(0.0);
                    restart_velocity = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 8u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].color = (*spvDescriptorSet1.src_particles).data[src_index].color;
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].color = float4(1.0);
                    restart_color = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 16u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].custom = (*spvDescriptorSet1.src_particles).data[src_index].custom;
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].custom = float4(0.0);
                    restart_custom = true;
                }
            }
        }
    }
    else
    {
        if ((*spvDescriptorSet1.frame_history).data[frame].emitting != 0u)
        {
            float restart_phase = float(index) / float(params.total_particles);
            if ((*spvDescriptorSet1.frame_history).data[frame].randomness > 0.0)
            {
                uint seed = (*spvDescriptorSet1.frame_history).data[frame].cycle;
                if (restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].system_phase)
                {
                    seed--;
                }
                seed *= params.total_particles;
                seed += index;
                uint param = seed;
                uint _3195 = hash(param);
                float random = float(_3195 % 65536u) / 65536.0;
                restart_phase += ((((*spvDescriptorSet1.frame_history).data[frame].randomness * random) * 1.0) / float(params.total_particles));
            }
            restart_phase *= (1.0 - (*spvDescriptorSet1.frame_history).data[frame].explosiveness);
            if ((*spvDescriptorSet1.frame_history).data[frame].system_phase > (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase)
            {
                bool _3231 = restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase;
                bool _3239;
                if (_3231)
                {
                    _3239 = restart_phase < (*spvDescriptorSet1.frame_history).data[frame].system_phase;
                }
                else
                {
                    _3239 = _3231;
                }
                if (_3239)
                {
                    restart = true;
                    if (params.use_fractional_delta != 0u)
                    {
                        local_delta = ((*spvDescriptorSet1.frame_history).data[frame].system_phase - restart_phase) * params.lifetime;
                    }
                }
            }
            else
            {
                if ((*spvDescriptorSet1.frame_history).data[frame].delta > 0.0)
                {
                    if (restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase)
                    {
                        restart = true;
                        if (params.use_fractional_delta != 0u)
                        {
                            local_delta = ((1.0 - restart_phase) + (*spvDescriptorSet1.frame_history).data[frame].system_phase) * params.lifetime;
                        }
                    }
                    else
                    {
                        if (restart_phase < (*spvDescriptorSet1.frame_history).data[frame].system_phase)
                        {
                            restart = true;
                            if (params.use_fractional_delta != 0u)
                            {
                                local_delta = ((*spvDescriptorSet1.frame_history).data[frame].system_phase - restart_phase) * params.lifetime;
                            }
                        }
                    }
                }
            }
            bool _3312;
            if (woken)
            {
                _3312 = (*spvDescriptorSet1.frame_history).data[frame].explosiveness >= 1.0;
            }
            else
            {
                _3312 = woken;
            }
            if (_3312)
            {
                restart = true;
            }
            if (params.trail_pass != 0u)
            {
                restart = false;
            }
            if (restart)
            {
                uint _3328;
                if ((*spvDescriptorSet1.frame_history).data[frame].emitting != 0u)
                {
                    _3328 = 3u | ((*spvDescriptorSet1.frame_history).data[frame].cycle << 16u);
                }
                else
                {
                    _3328 = 0u;
                }
                (*spvDescriptorSet1.particles).data[particle].flags = _3328;
                restart_position = true;
                restart_rotation_scale = true;
                restart_velocity = true;
                restart_color = true;
                restart_custom = true;
            }
        }
    }
    bool particle_active = ((*spvDescriptorSet1.particles).data[particle].flags & 1u) != 0u;
    uint particle_number = (((*spvDescriptorSet1.particles).data[particle].flags >> 16u) * params.total_particles) + index;
    if (restart && particle_active)
    {
        uint m_base_number = particle_number;
        uint param_1 = (m_base_number + 1u) + (*spvDescriptorSet1.frame_history).data[frame].random_seed;
        uint _3370 = m_hash(param_1);
        uint m_alt_seed = _3370;
        m_DisplayParameters m_params;
        m_DisplayParameters param_2 = m_params;
        uint param_3 = m_alt_seed;
        m_calculate_initial_display_params(param_2, param_3, (*spvDescriptorSet3.material));
        m_params = param_2;
        m_alt_seed = param_3;
        m_DynamicsParameters m_dynamic_params;
        m_DynamicsParameters param_4 = m_dynamic_params;
        uint param_5 = m_alt_seed;
        m_calculate_initial_dynamics_params(param_4, param_5, (*spvDescriptorSet3.material));
        m_dynamic_params = param_4;
        m_alt_seed = param_5;
        m_PhysicalParameters m_physics_params;
        m_PhysicalParameters param_6 = m_physics_params;
        uint param_7 = m_alt_seed;
        m_calculate_initial_physical_params(param_6, param_7, (*spvDescriptorSet3.material));
        m_physics_params = param_6;
        m_alt_seed = param_7;
        m_DisplayParameters param_8 = m_params;
        float param_9 = 0.0;
        m_process_display_param(param_8, param_9);
        m_params = param_8;
        uint param_10 = m_alt_seed;
        float _3402 = m_rand_from_seed(param_10);
        m_alt_seed = param_10;
        if (_3402 > (*spvDescriptorSet1.frame_history).data[frame].amount_ratio)
        {
            particle_active = false;
        }
        if (restart_custom)
        {
            (*spvDescriptorSet1.particles).data[particle].custom = float4(0.0);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[3u] = m_params.m_lifetime;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u] = m_dynamic_params.m_angle;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[3u] = 0.0;
        }
        if (restart_color)
        {
            (*spvDescriptorSet1.particles).data[particle].color = m_params.m_color;
        }
        if (restart_rotation_scale)
        {
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = 1.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = 0.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = 0.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = 0.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = 1.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = 0.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = 0.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = 0.0;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = 1.0;
        }
        m_DisplayParameters param_11 = m_params;
        float param_12 = 0.0;
        m_process_display_param(param_11, param_12);
        m_params = param_11;
        if (restart_position)
        {
            m_DisplayParameters param_13 = m_params;
            uint param_14 = m_alt_seed;
            float3 _3470 = m_calculate_initial_position(param_13, param_14, (*spvDescriptorSet3.material), spvDescriptorSet3.m_emission_texture_points, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_params = param_13;
            m_alt_seed = param_14;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[0u] = _3470.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[1u] = _3470.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[2u] = _3470.z;
            (*spvDescriptorSet1.particles).data[particle].xform = (*spvDescriptorSet1.frame_history).data[frame].emission_transform * (*spvDescriptorSet1.particles).data[particle].xform;
        }
        if (restart_velocity)
        {
            uint param_15 = m_alt_seed;
            float param_16 = (*spvDescriptorSet3.material).m_spread;
            float3 _3497 = m_get_random_direction_from_spread(param_15, param_16, (*spvDescriptorSet3.material));
            m_alt_seed = param_15;
            float3 _3501 = _3497 * m_dynamic_params.m_initial_velocity_multiplier;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _3501.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _3501.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _3501.z;
            int m_point = min(((*spvDescriptorSet3.material).m_emission_texture_point_count - 1), int(m_params.m_emission_texture_position * float((*spvDescriptorSet3.material).m_emission_texture_point_count)));
            int2 m_emission_tex_size = int2(spvDescriptorSet3.m_emission_texture_points.get_width(), spvDescriptorSet3.m_emission_texture_points.get_height());
            int2 m_emission_tex_ofs = int2(spvSMod(m_point, m_emission_tex_size.x), m_point / m_emission_tex_size.x);
            float3 m_normal = spvDescriptorSet3.m_emission_texture_normal.read(uint2(m_emission_tex_ofs), 0).xyz;
            float3 m_v0 = (abs(m_normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
            float3 m_tangent = fast::normalize(cross(m_v0, m_normal));
            float3 m_bitangent = fast::normalize(cross(m_tangent, m_normal));
            float4 _3581 = (*spvDescriptorSet1.particles).data[particle].userdata1;
            float3 _3583 = float3x3(float3(m_tangent), float3(m_bitangent), float3(m_normal)) * _3581.xyz;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _3583.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _3583.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _3583.z;
        }
        else
        {
            float3 _3594 = float3((*spvDescriptorSet1.particles).data[particle].velocity);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _3594.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _3594.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _3594.z;
        }
        m_DisplayParameters param_17 = m_params;
        float param_18 = 0.0;
        m_process_display_param(param_17, param_18);
        m_params = param_17;
        float4 _3612 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _3619 = ((*spvDescriptorSet1.frame_history).data[frame].emission_transform * float4(_3612.xyz, 0.0)).xyz;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _3619.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _3619.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _3619.z;
        float4 _3634 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _3636 = _3634.xyz + (float3((*spvDescriptorSet1.frame_history).data[frame].emitter_velocity) * (*spvDescriptorSet3.material).m_inherit_emitter_velocity_ratio);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _3636.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _3636.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _3636.z;
    }
    if (particle_active)
    {
        float3 dir;
        float amount;
        for (uint i = 0u; i < (*spvDescriptorSet1.frame_history).data[frame].attractor_count; i++)
        {
            float3 rel_vec = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz - (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[3].xyz;
            float3 local_pos = rel_vec * float3x3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz);
            switch ((*spvDescriptorSet1.frame_history).data[frame].attractors[i].type)
            {
                case 0u:
                {
                    float3 param_19 = rel_vec;
                    dir = safe_normalize(param_19);
                    float d = length(local_pos) / ((device float*)&(*spvDescriptorSet1.frame_history).data[frame].attractors[i].extents)[0u];
                    if (d > 1.0)
                    {
                        continue;
                    }
                    amount = fast::max(0.0, 1.0 - d);
                    break;
                }
                case 1u:
                {
                    float3 param_20 = rel_vec;
                    dir = safe_normalize(param_20);
                    float3 abs_pos = abs(local_pos / float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].extents));
                    float d_1 = fast::max(abs_pos.x, fast::max(abs_pos.y, abs_pos.z));
                    if (d_1 > 1.0)
                    {
                        continue;
                    }
                    amount = fast::max(0.0, 1.0 - d_1);
                    break;
                }
                case 2u:
                {
                    float3 uvw_pos = ((local_pos / float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].extents)) + float3(1.0)) * 0.5;
                    bool _3753 = any(uvw_pos < float3(0.0));
                    bool _3761;
                    if (!_3753)
                    {
                        _3761 = any(uvw_pos > float3(1.0));
                    }
                    else
                    {
                        _3761 = _3753;
                    }
                    if (_3761)
                    {
                        continue;
                    }
                    float3 s = (spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].attractors[i].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos, level(0.0)).xyz * (-2.0)) + float3(1.0);
                    float3 param_21 = s;
                    dir = float3x3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz) * safe_normalize(param_21);
                    amount = length(s);
                    break;
                }
            }
            amount = powr(amount, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].attenuation);
            float3 param_22 = mix(dir, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz, float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].directionality));
            dir = safe_normalize(param_22);
            attractor_force -= ((dir * (mass * amount)) * (*spvDescriptorSet1.frame_history).data[frame].attractors[i].strength);
        }
        float particle_size = (*spvDescriptorSet1.frame_history).data[frame].particle_size;
        bool _3849 = (*spvDescriptorSet1.frame_history).data[frame].collider_count == 1u;
        bool _3856;
        if (_3849)
        {
            _3856 = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].type == 4u;
        }
        else
        {
            _3856 = _3849;
        }
        if (_3856)
        {
            float2 pos = (*spvDescriptorSet1.particles).data[particle].xform[3].xy;
            float4 to_sdf_x = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[0];
            float4 to_sdf_y = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[1];
            float2 sdf_pos = float2(dot(float4(pos, 0.0, 1.0), to_sdf_x), dot(float4(pos, 0.0, 1.0), to_sdf_y));
            float4 sdf_to_screen = float4((*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[0], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[1], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[2], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].scale);
            float2 uv_pos = (sdf_pos * sdf_to_screen.xy) + sdf_to_screen.zw;
            bool _3909 = all(uv_pos > float2(0.0));
            bool _3916;
            if (_3909)
            {
                _3916 = all(uv_pos < float2(1.0));
            }
            else
            {
                _3916 = _3909;
            }
            if (_3916)
            {
                float2 pos2 = pos + float2(0.0, particle_size);
                float2 sdf_pos2 = float2(dot(float4(pos2, 0.0, 1.0), to_sdf_x), dot(float4(pos2, 0.0, 1.0), to_sdf_y));
                float sdf_particle_size = distance(sdf_pos, sdf_pos2);
                float d_2 = spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uv_pos, level(0.0)).x * 16384.0;
                d_2 -= sdf_particle_size;
                if (d_2 < 0.0)
                {
                    float2 n = fast::normalize(float2(spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos + float2(0.001000000047497451305389404296875, 0.0)), level(0.0)).x - spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos - float2(0.001000000047497451305389404296875, 0.0)), level(0.0)).x, spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos + float2(0.0, 0.001000000047497451305389404296875)), level(0.0)).x - spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos - float2(0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                    collided = true;
                    sdf_pos2 = sdf_pos + (n * d_2);
                    pos2 = float2(dot(float4(sdf_pos2, 0.0, 1.0), (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[2]), dot(float4(sdf_pos2, 0.0, 1.0), (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[3]));
                    n = pos - pos2;
                    collision_normal = fast::normalize(float3(n, 0.0));
                    collision_depth = length(n);
                }
            }
        }
        else
        {
            float depth;
            float3 normal;
            for (uint i_1 = 0u; i_1 < (*spvDescriptorSet1.frame_history).data[frame].collider_count; i_1++)
            {
                bool col = false;
                float3 rel_vec_1 = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz - (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[3].xyz;
                float3 local_pos_1 = rel_vec_1 * float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz);
                switch ((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].type)
                {
                    case 0u:
                    {
                        float d_3 = length(rel_vec_1) - (particle_size + ((device float*)&(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)[0u]);
                        if (d_3 <= 0.001000000047497451305389404296875)
                        {
                            col = true;
                            depth = -d_3;
                            normal = fast::normalize(rel_vec_1);
                        }
                        break;
                    }
                    case 1u:
                    {
                        float3 abs_pos_1 = abs(local_pos_1);
                        float3 sgn_pos = sign(local_pos_1);
                        if (any(abs_pos_1 > float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)))
                        {
                            float3 closest = fast::min(abs_pos_1, float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents));
                            float3 rel = abs_pos_1 - closest;
                            depth = length(rel) - particle_size;
                            if (depth <= 0.001000000047497451305389404296875)
                            {
                                col = true;
                                normal = float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz) * (fast::normalize(rel) * sgn_pos);
                                depth = -depth;
                            }
                        }
                        else
                        {
                            float3 axis_len = float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents) - abs_pos_1;
                            if (all(axis_len.xx < axis_len.yz))
                            {
                                normal = float3(1.0, 0.0, 0.0);
                            }
                            else
                            {
                                if (all(axis_len.yy < axis_len.xz))
                                {
                                    normal = float3(0.0, 1.0, 0.0);
                                }
                                else
                                {
                                    normal = float3(0.0, 0.0, 1.0);
                                }
                            }
                            col = true;
                            depth = dot(normal * axis_len, float3(1.0)) + particle_size;
                            normal = float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz) * (normal * sgn_pos);
                        }
                        break;
                    }
                    case 2u:
                    {
                        float3 apos = abs(local_pos_1);
                        float extra_dist = 0.0;
                        if (any(apos > float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)))
                        {
                            float3 mpos = fast::min(apos, float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents));
                            extra_dist = distance(mpos, apos);
                        }
                        if (extra_dist > particle_size)
                        {
                            continue;
                        }
                        float3 uvw_pos_1 = ((local_pos_1 / float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5);
                        float s_1 = spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos_1, level(0.0)).x;
                        s_1 *= (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].scale;
                        s_1 += extra_dist;
                        if (s_1 <= (particle_size + 0.001000000047497451305389404296875))
                        {
                            col = true;
                            depth = particle_size - s_1;
                            normal = float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz) * fast::normalize(float3(spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x - spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x, spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x - spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x, spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x - spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                        }
                        break;
                    }
                    case 3u:
                    {
                        float3 local_pos_bottom = local_pos_1;
                        local_pos_bottom.y -= particle_size;
                        if (any(abs(local_pos_bottom) > float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)))
                        {
                            continue;
                        }
                        float3 uvw_pos_2 = ((local_pos_bottom / float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5);
                        float y = spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos_2.xz, level(0.0)).x;
                        if ((y + 0.001000000047497451305389404296875) >= uvw_pos_2.y)
                        {
                            float3 pos1 = ((float3(uvw_pos_2.x, y, uvw_pos_2.z) * 2.0) - float3(1.0)) * float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents);
                            float3 pos2_1 = ((float3(uvw_pos_2.x + 0.0001220703125, spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_2.xz + float2(0.0001220703125, 0.0)), level(0.0)).x, uvw_pos_2.z) * 2.0) - float3(1.0)) * float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents);
                            float3 pos3 = ((float3(uvw_pos_2.x, spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_2.xz + float2(0.0, 0.0001220703125)), level(0.0)).x, uvw_pos_2.z + 0.0001220703125) * 2.0) - float3(1.0)) * float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents);
                            normal = fast::normalize(cross(pos1 - pos2_1, pos1 - pos3));
                            float local_y = (((local_pos_1 / float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5)).y;
                            col = true;
                            depth = dot(normal, pos1) - dot(normal, local_pos_bottom);
                        }
                        break;
                    }
                }
                if (col)
                {
                    if (!collided)
                    {
                        collided = true;
                        collision_normal = normal;
                        collision_depth = depth;
                    }
                    else
                    {
                        float3 c = collision_normal * collision_depth;
                        c += (normal * fast::max(0.0, depth - dot(normal, c)));
                        collision_normal = fast::normalize(c);
                        collision_depth = length(c);
                    }
                }
            }
        }
    }
    if (particle_active)
    {
        uint m_base_number_1 = particle_number;
        uint param_23 = (m_base_number_1 + 1u) + (*spvDescriptorSet1.frame_history).data[frame].random_seed;
        uint _4534 = m_hash(param_23);
        uint m_alt_seed_1 = _4534;
        m_DisplayParameters m_params_1;
        m_DisplayParameters param_24 = m_params_1;
        uint param_25 = m_alt_seed_1;
        m_calculate_initial_display_params(param_24, param_25, (*spvDescriptorSet3.material));
        m_params_1 = param_24;
        m_alt_seed_1 = param_25;
        m_DynamicsParameters m_dynamic_params_1;
        m_DynamicsParameters param_26 = m_dynamic_params_1;
        uint param_27 = m_alt_seed_1;
        m_calculate_initial_dynamics_params(param_26, param_27, (*spvDescriptorSet3.material));
        m_dynamic_params_1 = param_26;
        m_alt_seed_1 = param_27;
        m_PhysicalParameters m_physics_params_1;
        m_PhysicalParameters param_28 = m_physics_params_1;
        uint param_29 = m_alt_seed_1;
        m_calculate_initial_physical_params(param_28, param_29, (*spvDescriptorSet3.material));
        m_physics_params_1 = param_28;
        m_alt_seed_1 = param_29;
        float m_pi = 3.141590118408203125;
        float m_degree_to_rad = m_pi / 180.0;
        bool m_first_frame = ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] == 0.0;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] += (local_delta / params.lifetime);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] = mix(((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u], 1.0, (*spvDescriptorSet1.frame_history).data[frame].interp_to_end);
        float m_lifetime_percent = ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] / m_params_1.m_lifetime;
        if (((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] > ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[3u])
        {
            particle_active = false;
        }
        float3 m_controlled_displacement = float3(0.0);
        m_DynamicsParameters param_30 = m_dynamic_params_1;
        float param_31 = m_lifetime_percent;
        uint param_32 = m_alt_seed_1;
        float4x4 param_33 = (*spvDescriptorSet1.particles).data[particle].xform;
        float4x4 param_34 = (*spvDescriptorSet1.frame_history).data[frame].emission_transform;
        float param_35 = local_delta;
        float3 _4619 = m_process_radial_displacement(param_30, param_31, param_32, param_33, param_34, param_35, (*spvDescriptorSet3.material));
        m_alt_seed_1 = param_32;
        m_controlled_displacement += _4619;
        m_PhysicalParameters param_36 = m_physics_params_1;
        float param_37 = m_lifetime_percent;
        m_process_physical_parameters(param_36, param_37);
        m_physics_params_1 = param_36;
        float3 m_pos = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz;
        float3 m_force = float3((*spvDescriptorSet3.material).m_gravity);
        float3 _4644;
        if (length((*spvDescriptorSet1.particles).data[particle].userdata1.xyz) > 0.0)
        {
            _4644 = fast::normalize((*spvDescriptorSet1.particles).data[particle].userdata1.xyz) * m_physics_params_1.m_linear_accel;
        }
        else
        {
            _4644 = float3(0.0);
        }
        m_force += _4644;
        float3 m_org = (*spvDescriptorSet1.frame_history).data[frame].emission_transform[3].xyz;
        float3 m_diff = m_pos - m_org;
        float3 _4671;
        if (length(m_diff) > 0.0)
        {
            _4671 = fast::normalize(m_diff) * m_physics_params_1.m_radial_accel;
        }
        else
        {
            _4671 = float3(0.0);
        }
        m_force += _4671;
        float m_tangent_accel_val = m_physics_params_1.m_tangent_accel;
        float3 m_crossDiff = cross(fast::normalize(m_diff), fast::normalize(float3((*spvDescriptorSet3.material).m_gravity)));
        float3 _4696;
        if (length(m_crossDiff) > 0.0)
        {
            _4696 = fast::normalize(m_crossDiff) * m_tangent_accel_val;
        }
        else
        {
            _4696 = float3(0.0);
        }
        m_force += _4696;
        m_force += attractor_force;
        float4 _4715 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _4717 = _4715.xyz + (m_force * local_delta);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4717.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4717.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4717.z;
        if (m_physics_params_1.m_damping > 0.0)
        {
            float m_v = length((*spvDescriptorSet1.particles).data[particle].userdata1.xyz);
            m_v -= (m_physics_params_1.m_damping * local_delta);
            if (m_v < 0.0)
            {
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = 0.0;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = 0.0;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = 0.0;
            }
            else
            {
                float4 _4756 = (*spvDescriptorSet1.particles).data[particle].userdata1;
                float3 _4760 = fast::normalize(_4756.xyz) * m_v;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4760.x;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4760.y;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4760.z;
            }
        }
        if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_weather_map_rect])[2u] > 0.0)
        {
            float3 m_wpos = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz;
            float _4784;
            if ((*spvDescriptorSet3.material).m_wind_height >= 0.0)
            {
                _4784 = (*spvDescriptorSet3.material).m_wind_height;
            }
            else
            {
                float3 param_38 = m_wpos;
                _4784 = m_weather_height_above_ground(param_38, (*spvDescriptorSet3.material), spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_weather_terrain_map);
            }
            float3 param_39 = m_wpos;
            float param_40 = _4784;
            float3 m_air = m_weather_wind(param_39, param_40, (*spvDescriptorSet3.material), spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_weather_terrain_map, spvDescriptorSet3.m_weather_gusts, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map);
            float3 _4803;
            if (length(float3((*spvDescriptorSet3.material).m_gravity)) > 0.0)
            {
                _4803 = fast::normalize(float3((*spvDescriptorSet3.material).m_gravity));
            }
            else
            {
                _4803 = float3(0.0, -1.0, 0.0);
            }
            float3 m_down = _4803;
            float3 m_rel = m_air - (*spvDescriptorSet1.particles).data[particle].userdata1.xyz;
            m_rel -= (m_down * dot(m_rel, m_down));
            m_rel += (m_down * dot(m_air, m_down));
            float m_catch_up = 1.0 - exp((-(*spvDescriptorSet3.material).m_wind_drag) * local_delta);
            float4 _4848 = (*spvDescriptorSet1.particles).data[particle].userdata1;
            float3 _4850 = _4848.xyz + (m_rel * m_catch_up);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4850.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4850.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4850.z;
        }
        float3 m_final_velocity = m_controlled_displacement + (*spvDescriptorSet1.particles).data[particle].userdata1.xyz;
        (*spvDescriptorSet1.particles).data[particle].velocity = m_final_velocity;
        float4 _4872 = (*spvDescriptorSet1.particles).data[particle].xform[3];
        float3 _4874 = _4872.xyz + (m_final_velocity * local_delta);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[0u] = _4874.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[1u] = _4874.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[2u] = _4874.z;
        m_DisplayParameters param_41 = m_params_1;
        float param_42 = m_lifetime_percent;
        m_process_display_param(param_41, param_42);
        m_params_1 = param_41;
        float m_base_angle = m_dynamic_params_1.m_angle;
        m_base_angle += ((((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] * params.lifetime) * m_dynamic_params_1.m_angular_velocity);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u] = m_base_angle * m_degree_to_rad;
        (*spvDescriptorSet1.particles).data[particle].color = m_params_1.m_color;
        float3 param_43 = (*spvDescriptorSet1.particles).data[particle].xform[0].xyz;
        float3 _4916 = m_normalize_or_else(param_43, float3(1.0, 0.0, 0.0));
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _4916.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _4916.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _4916.z;
        float3 param_44 = (*spvDescriptorSet1.particles).data[particle].xform[1].xyz;
        float3 _4929 = m_normalize_or_else(param_44, float3(0.0, 1.0, 0.0));
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _4929.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _4929.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _4929.z;
        float3 param_45 = (*spvDescriptorSet1.particles).data[particle].xform[2].xyz;
        float3 _4942 = m_normalize_or_else(param_45, float3(0.0, 0.0, 1.0));
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _4942.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _4942.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _4942.z;
        float4 m_origin = (*spvDescriptorSet1.particles).data[particle].xform[3];
        (*spvDescriptorSet1.particles).data[particle].xform = float4x4(float4(float4(cos(((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u]), 0.0, -sin(((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u]), 0.0)), float4(0.0, 1.0, 0.0, 0.0), float4(float4(sin(((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u]), 0.0, cos(((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u]), 0.0)), float4(0.0, 0.0, 0.0, 1.0));
        (*spvDescriptorSet1.particles).data[particle].xform[3] = m_origin;
        if (m_first_frame)
        {
            float m_scale_sign_x = (m_params_1.m_scale.x < 0.0) ? (-1.0) : 1.0;
            float m_scale_sign_y = (m_params_1.m_scale.y < 0.0) ? (-1.0) : 1.0;
            float m_scale_sign_z = (m_params_1.m_scale.z < 0.0) ? (-1.0) : 1.0;
            float m_scale_minimum = 0.001000000047497451305389404296875;
            float4 _5026 = (*spvDescriptorSet1.particles).data[particle].xform[0];
            float3 _5028 = _5026.xyz * (m_scale_sign_x * fast::max(abs(m_params_1.m_scale.x), m_scale_minimum));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _5028.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _5028.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _5028.z;
            float4 _5044 = (*spvDescriptorSet1.particles).data[particle].xform[1];
            float3 _5046 = _5044.xyz * (m_scale_sign_y * fast::max(abs(m_params_1.m_scale.y), m_scale_minimum));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _5046.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _5046.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _5046.z;
            float4 _5062 = (*spvDescriptorSet1.particles).data[particle].xform[2];
            float3 _5064 = _5062.xyz * (m_scale_sign_z * fast::max(abs(m_params_1.m_scale.z), m_scale_minimum));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _5064.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _5064.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _5064.z;
        }
        else
        {
            float m_scale_minimum_1 = 0.001000000047497451305389404296875;
            float4 _5080 = (*spvDescriptorSet1.particles).data[particle].xform[0];
            float3 _5082 = _5080.xyz * fast::max(abs(m_params_1.m_scale.x), m_scale_minimum_1);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _5082.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _5082.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _5082.z;
            float4 _5096 = (*spvDescriptorSet1.particles).data[particle].xform[1];
            float3 _5098 = _5096.xyz * fast::max(abs(m_params_1.m_scale.y), m_scale_minimum_1);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _5098.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _5098.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _5098.z;
            float4 _5112 = (*spvDescriptorSet1.particles).data[particle].xform[2];
            float3 _5114 = _5112.xyz * fast::max(abs(m_params_1.m_scale.z), m_scale_minimum_1);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _5114.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _5114.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _5114.z;
        }
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[2u] = m_params_1.m_animation_offset + (m_lifetime_percent * m_params_1.m_animation_speed);
        if (((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] > ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[3u])
        {
            particle_active = false;
        }
    }
    (*spvDescriptorSet1.particles).data[particle].flags &= 4294967294u;
    if (particle_active)
    {
        (*spvDescriptorSet1.particles).data[particle].flags |= 1u;
    }
}

