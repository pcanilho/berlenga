#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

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
    float m_turb_influence;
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
    float m_emission_sphere_radius;
    float4 m_color_value;
    packed_float3 m_gravity;
    float m_turbulence_noise_strength;
    float m_turbulence_noise_scale;
    float m_turbulence_influence_min;
    float m_turbulence_influence_max;
    float m_turbulence_initial_displacement_min;
    float m_turbulence_initial_displacement_max;
    float m_turbulence_noise_speed_random;
    char _m46_pad[8];
    packed_float3 m_turbulence_noise_speed;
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
    texture2d<float> m_color_ramp [[id(1)]];
    texture2d<float> m_weather_wind_map [[id(2)]];
    texture2d<float> m_weather_gusts [[id(3)]];
    texture2d<float> m_weather_shelter_map [[id(4)]];
    texture2d<float> m_weather_terrain_map [[id(5)]];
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
    float _302 = m_rand_from_seed(param);
    m_alt_seed = param;
    m_params.m_scale = float3(mix(material.m_scale_min, material.m_scale_max, _302));
    m_params.m_scale = sign(m_params.m_scale) * fast::max(abs(m_params.m_scale), float3(0.001000000047497451305389404296875));
    uint param_1 = m_alt_seed;
    float _329 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    m_params.m_hue_rotation = (m_pi * 2.0) * mix(material.m_hue_variation_min, material.m_hue_variation_max, _329);
    uint param_2 = m_alt_seed;
    float _343 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    m_params.m_animation_speed = mix(material.m_anim_speed_min, material.m_anim_speed_max, _343);
    uint param_3 = m_alt_seed;
    float _356 = m_rand_from_seed(param_3);
    m_alt_seed = param_3;
    m_params.m_animation_offset = mix(material.m_anim_offset_min, material.m_anim_offset_max, _356);
    uint param_4 = m_alt_seed;
    float _367 = m_rand_from_seed(param_4);
    m_alt_seed = param_4;
    m_params.m_lifetime = 1.0 - (material.m_lifetime_randomness * _367);
    m_params.m_color = material.m_color_value;
}

static inline __attribute__((always_inline))
void m_calculate_initial_dynamics_params(thread m_DynamicsParameters& m_params, thread uint& m_alt_seed, constant MaterialUniforms& material)
{
    uint param = m_alt_seed;
    float _386 = m_rand_from_seed(param);
    m_alt_seed = param;
    m_params.m_angle = mix(material.m_initial_angle_min, material.m_initial_angle_max, _386);
    uint param_1 = m_alt_seed;
    float _398 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    m_params.m_angular_velocity = mix(material.m_angular_velocity_min, material.m_angular_velocity_max, _398);
    uint param_2 = m_alt_seed;
    float _408 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    m_params.m_initial_velocity_multiplier = mix(material.m_initial_linear_velocity_min, material.m_initial_linear_velocity_max, _408);
    uint param_3 = m_alt_seed;
    float _420 = m_rand_from_seed(param_3);
    m_alt_seed = param_3;
    m_params.m_directional_velocity = mix(material.m_directional_velocity_min, material.m_directional_velocity_max, _420);
    uint param_4 = m_alt_seed;
    float _432 = m_rand_from_seed(param_4);
    m_alt_seed = param_4;
    m_params.m_radial_velocity = mix(material.m_radial_velocity_min, material.m_radial_velocity_max, _432);
    uint param_5 = m_alt_seed;
    float _444 = m_rand_from_seed(param_5);
    m_alt_seed = param_5;
    m_params.m_orbit_velocity = mix(material.m_orbit_velocity_min, material.m_orbit_velocity_max, _444);
    uint param_6 = m_alt_seed;
    float _456 = m_rand_from_seed(param_6);
    m_alt_seed = param_6;
    m_params.m_turb_influence = mix(material.m_turbulence_influence_min, material.m_turbulence_influence_max, _456);
}

static inline __attribute__((always_inline))
void m_calculate_initial_physical_params(thread m_PhysicalParameters& m_params, thread uint& m_alt_seed, constant MaterialUniforms& material)
{
    uint param = m_alt_seed;
    float _468 = m_rand_from_seed(param);
    m_alt_seed = param;
    m_params.m_linear_accel = mix(material.m_linear_accel_min, material.m_linear_accel_max, _468);
    uint param_1 = m_alt_seed;
    float _480 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    m_params.m_radial_accel = mix(material.m_radial_accel_min, material.m_radial_accel_max, _480);
    uint param_2 = m_alt_seed;
    float _492 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    m_params.m_tangent_accel = mix(material.m_tangent_accel_min, material.m_tangent_accel_max, _492);
    uint param_3 = m_alt_seed;
    float _504 = m_rand_from_seed(param_3);
    m_alt_seed = param_3;
    m_params.m_damping = mix(material.m_damping_min, material.m_damping_max, _504);
}

static inline __attribute__((always_inline))
float4 m_rotate_hue(thread const float4& m_current_color, thread const float& m_hue_rot_angle)
{
    float m_hue_rot_c = cos(m_hue_rot_angle);
    float m_hue_rot_s = sin(m_hue_rot_angle);
    float4x4 _1203 = float4x4(float4(0.7009999752044677734375, -0.58700001239776611328125, -0.114000000059604644775390625, 0.0), float4(-0.2989999949932098388671875, 0.41299998760223388671875, -0.114000000059604644775390625, 0.0), float4(-0.300000011920928955078125, -0.587999999523162841796875, 0.885999977588653564453125, 0.0), float4(0.0)) * m_hue_rot_c;
    float4x4 _1216 = float4x4(float4(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625, 0.0) + _1203[0], float4(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625, 0.0) + _1203[1], float4(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625, 0.0) + _1203[2], float4(0.0, 0.0, 0.0, 1.0) + _1203[3]);
    float4x4 _1231 = float4x4(float4(0.16799999773502349853515625, 0.3300000131130218505859375, -0.4970000088214874267578125, 0.0), float4(-0.328000009059906005859375, 0.0350000001490116119384765625, 0.291999995708465576171875, 0.0), float4(1.25, -1.0499999523162841796875, -0.20299999415874481201171875, 0.0), float4(0.0)) * m_hue_rot_s;
    float4x4 m_hue_rot_mat = float4x4(_1216[0] + _1231[0], _1216[1] + _1231[1], _1216[2] + _1231[2], _1216[3] + _1231[3]);
    return m_hue_rot_mat * m_current_color;
}

static inline __attribute__((always_inline))
void m_process_display_param(thread m_DisplayParameters& m_parameters, thread const float& m_lifetime, texture2d<float> m_color_ramp, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    m_parameters.m_color *= m_color_ramp.sample(SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, float2(m_lifetime), level(0.0));
    float4 param = m_parameters.m_color;
    float param_1 = m_parameters.m_hue_rotation;
    m_parameters.m_color = m_rotate_hue(param, param_1);
}

static inline __attribute__((always_inline))
float3 m_calculate_initial_position(thread const m_DisplayParameters& m_params, thread uint& m_alt_seed, constant MaterialUniforms& material)
{
    float m_pi = 3.141590118408203125;
    float3 m_pos = float3(0.0);
    uint param = m_alt_seed;
    float _513 = m_rand_from_seed(param);
    m_alt_seed = param;
    float m_s = (_513 * 2.0) - 1.0;
    uint param_1 = m_alt_seed;
    float _520 = m_rand_from_seed(param_1);
    m_alt_seed = param_1;
    float m_t = (_520 * 2.0) * m_pi;
    uint param_2 = m_alt_seed;
    float _528 = m_rand_from_seed(param_2);
    m_alt_seed = param_2;
    float m_p = _528;
    float m_radius = material.m_emission_sphere_radius * sqrt(1.0 - (m_s * m_s));
    m_pos = mix(float3(0.0), float3(m_radius * cos(m_t), m_radius * sin(m_t), material.m_emission_sphere_radius * m_s), float3(m_p));
    return (m_pos * material.m_emission_shape_scale) + material.m_emission_shape_offset;
}

static inline __attribute__((always_inline))
float4 m_grad(thread float4& m_p)
{
    m_p = fract(float4(dot(m_p, float4(0.14308099448680877685546875, 0.001723999972455203533172607421875, 0.2801660001277923583984375, 0.26277101039886474609375)), dot(m_p, float4(0.6454010009765625, -0.0477910004556179046630859375, -0.146697998046875, 0.595016002655029296875)), dot(m_p, float4(-0.4996649920940399169921875, -0.09573400020599365234375, 0.4256739914417266845703125, -0.207367002964019775390625)), dot(m_p, float4(-0.01359600014984607696533203125, -0.84858798980712890625, 0.4237360060214996337890625, 0.17044000327587127685546875))));
    return (fract((m_p * m_p.yzwx) * 2365.9521484375) * 2.0) - float4(1.0);
}

static inline __attribute__((always_inline))
float m_noise(thread float4& m_coord)
{
    m_coord = float4(m_coord.xyz + float3(dot(m_coord, float4(-0.16666670143604278564453125, -0.16666670143604278564453125, -0.16666670143604278564453125, -0.5))), dot(m_coord, float4(0.5)));
    float4 m_base = floor(m_coord);
    float4 m_delta = m_coord - m_base;
    float4 param = m_base + float4(0.0);
    float4 _639 = m_grad(param);
    float4 m_grad_0000 = _639;
    float4 param_1 = m_base + float4(1.0, 0.0, 0.0, 0.0);
    float4 _645 = m_grad(param_1);
    float4 m_grad_1000 = _645;
    float4 param_2 = m_base + float4(0.0, 1.0, 0.0, 0.0);
    float4 _651 = m_grad(param_2);
    float4 m_grad_0100 = _651;
    float4 param_3 = m_base + float4(1.0, 1.0, 0.0, 0.0);
    float4 _657 = m_grad(param_3);
    float4 m_grad_1100 = _657;
    float4 param_4 = m_base + float4(0.0, 0.0, 1.0, 0.0);
    float4 _663 = m_grad(param_4);
    float4 m_grad_0010 = _663;
    float4 param_5 = m_base + float4(1.0, 0.0, 1.0, 0.0);
    float4 _669 = m_grad(param_5);
    float4 m_grad_1010 = _669;
    float4 param_6 = m_base + float4(0.0, 1.0, 1.0, 0.0);
    float4 _675 = m_grad(param_6);
    float4 m_grad_0110 = _675;
    float4 param_7 = m_base + float4(1.0, 1.0, 1.0, 0.0);
    float4 _681 = m_grad(param_7);
    float4 m_grad_1110 = _681;
    float4 param_8 = m_base + float4(0.0, 0.0, 0.0, 1.0);
    float4 _687 = m_grad(param_8);
    float4 m_grad_0001 = _687;
    float4 param_9 = m_base + float4(1.0, 0.0, 0.0, 1.0);
    float4 _693 = m_grad(param_9);
    float4 m_grad_1001 = _693;
    float4 param_10 = m_base + float4(0.0, 1.0, 0.0, 1.0);
    float4 _699 = m_grad(param_10);
    float4 m_grad_0101 = _699;
    float4 param_11 = m_base + float4(1.0, 1.0, 0.0, 1.0);
    float4 _705 = m_grad(param_11);
    float4 m_grad_1101 = _705;
    float4 param_12 = m_base + float4(0.0, 0.0, 1.0, 1.0);
    float4 _711 = m_grad(param_12);
    float4 m_grad_0011 = _711;
    float4 param_13 = m_base + float4(1.0, 0.0, 1.0, 1.0);
    float4 _717 = m_grad(param_13);
    float4 m_grad_1011 = _717;
    float4 param_14 = m_base + float4(0.0, 1.0, 1.0, 1.0);
    float4 _723 = m_grad(param_14);
    float4 m_grad_0111 = _723;
    float4 param_15 = m_base + float4(1.0);
    float4 _729 = m_grad(param_15);
    float4 m_grad_1111 = _729;
    float4 m_result_0123 = float4(dot(m_delta - float4(0.0), m_grad_0000), dot(m_delta - float4(1.0, 0.0, 0.0, 0.0), m_grad_1000), dot(m_delta - float4(0.0, 1.0, 0.0, 0.0), m_grad_0100), dot(m_delta - float4(1.0, 1.0, 0.0, 0.0), m_grad_1100));
    float4 m_result_4567 = float4(dot(m_delta - float4(0.0, 0.0, 1.0, 0.0), m_grad_0010), dot(m_delta - float4(1.0, 0.0, 1.0, 0.0), m_grad_1010), dot(m_delta - float4(0.0, 1.0, 1.0, 0.0), m_grad_0110), dot(m_delta - float4(1.0, 1.0, 1.0, 0.0), m_grad_1110));
    float4 m_result_89AB = float4(dot(m_delta - float4(0.0, 0.0, 0.0, 1.0), m_grad_0001), dot(m_delta - float4(1.0, 0.0, 0.0, 1.0), m_grad_1001), dot(m_delta - float4(0.0, 1.0, 0.0, 1.0), m_grad_0101), dot(m_delta - float4(1.0, 1.0, 0.0, 1.0), m_grad_1101));
    float4 m_result_CDEF = float4(dot(m_delta - float4(0.0, 0.0, 1.0, 1.0), m_grad_0011), dot(m_delta - float4(1.0, 0.0, 1.0, 1.0), m_grad_1011), dot(m_delta - float4(0.0, 1.0, 1.0, 1.0), m_grad_0111), dot(m_delta - float4(1.0), m_grad_1111));
    float4 m_fade = ((m_delta * m_delta) * m_delta) * (float4(10.0) + (m_delta * (float4(-15.0) + (m_delta * 6.0))));
    float4 m_result_W0 = mix(m_result_0123, m_result_89AB, float4(m_fade.w));
    float4 m_result_W1 = mix(m_result_4567, m_result_CDEF, float4(m_fade.w));
    float4 m_result_WZ = mix(m_result_W0, m_result_W1, float4(m_fade.z));
    float2 m_result_WZY = mix(m_result_WZ.xy, m_result_WZ.zw, float2(m_fade.y));
    return mix(m_result_WZY.x, m_result_WZY.y, m_fade.x);
}

static inline __attribute__((always_inline))
float3 m_noise_3x(thread const float4& m_p)
{
    float4 param = m_p;
    float _866 = m_noise(param);
    float m_s = _866;
    float4 param_1 = m_p + float4(0.0, 0.0, 0.0, 3547.817138671875);
    float _873 = m_noise(param_1);
    float m_s1 = _873;
    float4 param_2 = m_p - float4(0.0, 0.0, 0.0, 3547.817138671875);
    float _878 = m_noise(param_2);
    float m_s2 = _878;
    float3 m_c = float3(m_s, m_s1, m_s2);
    return m_c;
}

static inline __attribute__((always_inline))
float3 m_curl_3d(thread const float4& m_p, thread const float& m_c)
{
    float m_epsilon = 0.001000000047497451305389404296875 + m_c;
    float4 m_dx = float4(m_epsilon, 0.0, 0.0, 0.0);
    float4 m_dy = float4(0.0, m_epsilon, 0.0, 0.0);
    float4 m_dz = float4(0.0, 0.0, m_epsilon, 0.0);
    float4 param = m_p - m_dx;
    float3 m_x0 = m_noise_3x(param);
    float4 param_1 = m_p + m_dx;
    float3 m_x1 = m_noise_3x(param_1);
    float4 param_2 = m_p - m_dy;
    float3 m_y0 = m_noise_3x(param_2);
    float4 param_3 = m_p + m_dy;
    float3 m_y1 = m_noise_3x(param_3);
    float4 param_4 = m_p - m_dz;
    float3 m_z0 = m_noise_3x(param_4);
    float4 param_5 = m_p + m_dz;
    float3 m_z1 = m_noise_3x(param_5);
    float m_x = (m_y1.z - m_y0.z) - (m_z1.y - m_z0.y);
    float m_y = (m_z1.x - m_z0.x) - (m_x1.z - m_x0.z);
    float m_z = (m_x1.y - m_x0.y) - (m_y1.x - m_y0.x);
    return fast::normalize(float3(m_x, m_y, m_z));
}

static inline __attribute__((always_inline))
float3 m_get_noise_direction(thread const float3& m_pos, constant MaterialUniforms& material, device FrameHistory& __restrict frame_history)
{
    float m_adj_contrast = fast::max(material.m_turbulence_noise_strength - 1.0, 0.0) * 70.0;
    float4 m_noise_time = float4(material.m_turbulence_noise_speed[0], material.m_turbulence_noise_speed[1], material.m_turbulence_noise_speed[2], material.m_turbulence_noise_speed_random) * frame_history.data[0].time;
    float4 m_noise_pos = float4(m_pos * material.m_turbulence_noise_scale, 0.0);
    float4 param = m_noise_pos + m_noise_time;
    float param_1 = m_adj_contrast;
    float3 m_noise_direction = m_curl_3d(param, param_1);
    m_noise_direction = mix(m_noise_direction * 0.89999997615814208984375, m_noise_direction, float3(material.m_turbulence_noise_strength - 9.0));
    return m_noise_direction;
}

static inline __attribute__((always_inline))
float m_rand_from_seed_m1_p1(thread uint& m_seed)
{
    uint param = m_seed;
    float _1045 = m_rand_from_seed(param);
    m_seed = param;
    return (_1045 * 2.0) - 1.0;
}

static inline __attribute__((always_inline))
float3 m_get_random_direction_from_spread(thread uint& m_alt_seed, thread const float& m_spread_angle, constant MaterialUniforms& material)
{
    float m_pi = 3.141590118408203125;
    float m_degree_to_rad = m_pi / 180.0;
    float m_spread_rad = m_spread_angle * m_degree_to_rad;
    uint param = m_alt_seed;
    float _1063 = m_rand_from_seed_m1_p1(param);
    m_alt_seed = param;
    float m_angle1_rad = _1063 * m_spread_rad;
    uint param_1 = m_alt_seed;
    float _1070 = m_rand_from_seed_m1_p1(param_1);
    m_alt_seed = param_1;
    float m_angle2_rad = (_1070 * m_spread_rad) * (1.0 - material.m_flatness);
    float3 m_direction_xz = float3(sin(m_angle1_rad), 0.0, cos(m_angle1_rad));
    float3 m_direction_yz = float3(0.0, sin(m_angle2_rad), cos(m_angle2_rad));
    m_direction_yz.z /= fast::max(9.9999997473787516355514526367188e-05, sqrt(abs(m_direction_yz.z)));
    float3 m_spread_direction = float3(m_direction_xz.x * m_direction_yz.z, m_direction_yz.y, m_direction_xz.z * m_direction_yz.z);
    float3 _1119;
    if (length(float3(material.m_direction)) > 0.0)
    {
        _1119 = fast::normalize(float3(material.m_direction));
    }
    else
    {
        _1119 = float3(0.0, 0.0, 1.0);
    }
    float3 m_direction_nrm = _1119;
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
        float3 _1331 = m_get_random_direction_from_spread(param, param_1, material);
        m_alt_seed = param;
        m_radial_displacement = _1331 * m_param.m_radial_velocity;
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
float4 m_weather_terrain(thread const float2& m_xz, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    bool _1373 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[2u] <= 0.0;
    bool _1383;
    if (!_1373)
    {
        _1383 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_rect])[2u] <= 0.0;
    }
    else
    {
        _1383 = _1373;
    }
    if (_1383)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float2 m_u = (m_xz - global_shader_uniforms.data[material.m_weather_terrain_rect].xy) / global_shader_uniforms.data[material.m_weather_terrain_rect].zw;
    bool _1406 = m_u.x < 0.0;
    bool _1413;
    if (!_1406)
    {
        _1413 = m_u.y < 0.0;
    }
    else
    {
        _1413 = _1406;
    }
    bool _1420;
    if (!_1413)
    {
        _1420 = m_u.x > 1.0;
    }
    else
    {
        _1420 = _1413;
    }
    bool _1427;
    if (!_1420)
    {
        _1427 = m_u.y > 1.0;
    }
    else
    {
        _1427 = _1420;
    }
    if (_1427)
    {
        return float4(1.0, 0.0, 0.0, -1000000000.0);
    }
    float4 m_t = m_weather_terrain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_u, level(0.0));
    m_t.w += ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[0u];
    return m_t;
}

static inline __attribute__((always_inline))
float m_weather_height_above_ground(thread const float3& m_wp, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float2 param = m_wp.xz;
    float m_g = m_weather_terrain(param, material, global_shader_uniforms, m_weather_terrain_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT).w;
    float _1461;
    if (m_g > (-100000000.0))
    {
        _1461 = m_g;
    }
    else
    {
        _1461 = ((device float*)&global_shader_uniforms.data[material.m_weather_ground_height])[0u];
    }
    return m_wp.y - _1461;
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
    bool _2685 = m_c.x > 0.0500000007450580596923828125;
    bool _2691;
    if (_2685)
    {
        _2691 = m_c.y > 0.00999999977648258209228515625;
    }
    else
    {
        _2691 = _2685;
    }
    if (_2691)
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
            float _2732;
            if (m_z >= m_c.x)
            {
                _2732 = (m_ub * log((m_z - m_d) / m_z0c)) / m_span;
            }
            else
            {
                _2732 = ((m_ub * log((m_c.x - m_d) / m_z0c)) / m_span) * exp(m_c.y * ((m_z / m_c.x) - 1.0));
            }
            float m_u = _2732;
            float param_2 = m_z;
            float param_3 = m_z0;
            m_f = fast::clamp(m_u / fast::max(m_weather_open_profile(param_2, param_3), 9.9999997473787516355514526367188e-05), 0.0, 1.0);
        }
    }
    bool _2779 = m_c.z < 1.0;
    bool _2785;
    if (_2779)
    {
        _2785 = m_c.w > 0.0500000007450580596923828125;
    }
    else
    {
        _2785 = _2779;
    }
    if (_2785)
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
float3 m_weather_gust(thread const float3& m_wp, thread const float2& m_mean10, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_gusts)
{
    float m_speed = length(m_mean10);
    bool _2060 = m_speed < 0.001000000047497451305389404296875;
    bool _2070;
    if (!_2060)
    {
        _2070 = ((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[2u] <= 0.0;
    }
    else
    {
        _2070 = _2060;
    }
    if (_2070)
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
float m_weather_eddy_noise(thread const float3& m_x, thread const int& m_seed, thread float3& m_grad_1)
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
    m_grad_1 = m_du * float3(((m_k1 + (m_k4 * m_u.y)) + (m_k6 * m_u.z)) + ((m_k7 * m_u.y) * m_u.z), ((m_k2 + (m_k5 * m_u.z)) + (m_k4 * m_u.x)) + ((m_k7 * m_u.z) * m_u.x), ((m_k3 + (m_k6 * m_u.x)) + (m_k5 * m_u.y)) + ((m_k7 * m_u.x) * m_u.y));
    return (((((((m_a + (m_k1 * m_u.x)) + (m_k2 * m_u.y)) + (m_k3 * m_u.z)) + ((m_k4 * m_u.x) * m_u.y)) + ((m_k5 * m_u.y) * m_u.z)) + ((m_k6 * m_u.z) * m_u.x)) + (((m_k7 * m_u.x) * m_u.y) * m_u.z)) - 0.5;
}

static inline __attribute__((always_inline))
float3 m_weather_eddy(thread const float3& m_wp, thread const float& m_h, thread const float& m_sigma, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float m_inv = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[2u];
    float m_s = m_h * m_inv;
    bool _1817 = m_inv <= 0.0;
    bool _1827;
    if (!_1817)
    {
        _1827 = ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_scale])[0u] <= 0.0;
    }
    else
    {
        _1827 = _1817;
    }
    if (((_1827 || (m_sigma <= 0.0)) || (m_s <= 0.0)) || (m_s >= 4.0))
    {
        return float3(0.0);
    }
    float3 m_q = float3((m_wp.x - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[0u]) * m_inv, (m_wp.y * m_inv) + ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[3u], (m_wp.z - ((device float*)&global_shader_uniforms.data[material.m_weather_eddy_info])[1u]) * m_inv);
    float m_sr = fast::min(m_s, 1.0);
    float _1876;
    if (m_s < 1.0)
    {
        _1876 = (((15.0 * m_sr) - (((10.0 * m_sr) * m_sr) * m_sr)) + (((((3.0 * m_sr) * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _1876 = 1.0;
    }
    float m_ramp = _1876;
    float _1907;
    if (m_s < 1.0)
    {
        _1907 = ((15.0 - ((30.0 * m_sr) * m_sr)) + ((((15.0 * m_sr) * m_sr) * m_sr) * m_sr)) / 8.0;
    }
    else
    {
        _1907 = 0.0;
    }
    float m_ramp_slope = _1907;
    float m_t = fast::clamp((m_s - 2.0) * 0.5, 0.0, 1.0);
    float m_fade = 1.0 - ((m_t * m_t) * (3.0 - (2.0 * m_t)));
    float _1944;
    if (m_s > 2.0)
    {
        _1944 = ((-3.0) * m_t) * (1.0 - m_t);
    }
    else
    {
        _1944 = 0.0;
    }
    float m_fade_slope = _1944;
    float m_r = m_ramp * m_fade;
    float m_rs = (m_ramp_slope * m_fade) + (m_ramp * m_fade_slope);
    float3x3 m_turn = transpose(float3x3(float3(0.0, 0.800000011920928955078125, 0.60000002384185791015625), float3(-0.800000011920928955078125, 0.36000001430511474609375, -0.4799999892711639404296875), float3(-0.60000002384185791015625, -0.4799999892711639404296875, 0.63999998569488525390625)));
    float3 m_tq = m_turn * m_q;
    float3 param = m_tq;
    int param_1 = 0;
    float3 param_2;
    float _1992 = m_weather_eddy_noise(param, param_1, param_2);
    float3 m_g0 = param_2;
    float m_n0 = _1992;
    float3 param_3 = m_tq;
    int param_4 = 1;
    float3 param_5;
    float _1999 = m_weather_eddy_noise(param_3, param_4, param_5);
    float3 m_g1 = param_5;
    float3 param_6 = m_tq;
    int param_7 = 2;
    float3 param_8;
    float _2007 = m_weather_eddy_noise(param_6, param_7, param_8);
    float3 m_g2 = param_8;
    float m_n2 = _2007;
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
    bool _2880 = m_R <= 0.0;
    bool _2889;
    if (!_2880)
    {
        _2889 = m_r > (5.0 * m_R);
    }
    else
    {
        _2889 = _2880;
    }
    bool _2897;
    if (!_2889)
    {
        _2897 = m_h > (10.0 * m_R);
    }
    else
    {
        _2897 = _2889;
    }
    if (_2897)
    {
        return float3(0.0);
    }
    float m_q = m_r / m_R;
    float m_sw = abs(m_v.w);
    float _2913;
    if (m_q < 1.0)
    {
        _2913 = m_q;
    }
    else
    {
        _2913 = 1.0 / m_q;
    }
    float m_vt = (m_sw * _2913) * (1.0 - smoothstep(3.0, 5.0, m_q));
    float m_vh = 1.0 - smoothstep(4.0 * m_R, 10.0 * m_R, m_h);
    float3 m_w = float3(0.0, m_up * exp((-m_q) * m_q), 0.0);
    if (m_r > 9.9999997473787516355514526367188e-05)
    {
        float2 m_rad = m_d / float2(m_r);
        float2 m_tg = float2(-m_rad.y, m_rad.x) * sign(m_v.w);
        float m_inflow = (((0.300000011920928955078125 * m_sw) * fast::min(m_q, 1.0)) * (1.0 - smoothstep(0.5 * m_R, m_R, m_h))) * (1.0 - smoothstep(2.0, 4.0, m_q));
        float2 _2987 = (m_tg * m_vt) - (m_rad * m_inflow);
        m_w.x = _2987.x;
        m_w.z = _2987.y;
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
    float _2244;
    if (m_x <= 0.0)
    {
        _2244 = 0.0;
    }
    else
    {
        float param = 0.699999988079071044921875 * m_x;
        _2244 = (1.5499999523162841796875 * powr(m_x, 0.16666667163372039794921875)) * (1.0 - m_weather_erf(param));
    }
    return _2244;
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
    bool _2289 = m_along < 0.0;
    bool _2297;
    if (!_2289)
    {
        _2297 = m_along > m_b.z;
    }
    else
    {
        _2297 = _2289;
    }
    if (_2297 || (m_since <= 0.0))
    {
        return float3(0.0);
    }
    float _2309;
    if (m_since < m_c.x)
    {
        _2309 = m_since / m_c.x;
    }
    else
    {
        _2309 = exp((-(m_since - m_c.x)) / m_c.y);
    }
    float m_env = _2309;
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
float3 m_weather_wind(thread const float3& m_wp, thread const float& m_height, constant MaterialUniforms& material, device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_weather_gusts, texture2d<float> m_weather_wind_map, texture2d<float> m_weather_shelter_map)
{
    bool _3071 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0;
    bool _3080;
    if (!_3071)
    {
        _3080 = ((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[3u] <= 0.0;
    }
    else
    {
        _3080 = _3071;
    }
    if (_3080)
    {
        return float3(0.0);
    }
    float m_z0 = fast::max(((device float*)&global_shader_uniforms.data[material.m_weather_wind_info])[3u], 9.9999997473787516355514526367188e-06);
    float2 m_m10 = m_weather_wind_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_wp.xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw), level(0.0)).xy;
    float4 m_sh = float4(0.0, 0.0, 1.0, 0.0);
    if (((device float*)&global_shader_uniforms.data[material.m_weather_shelter_rect])[2u] > 0.0)
    {
        float2 m_su = (m_wp.xz - global_shader_uniforms.data[material.m_weather_shelter_rect].xy) / global_shader_uniforms.data[material.m_weather_shelter_rect].zw;
        bool _3138 = m_su.x >= 0.0;
        bool _3144;
        if (_3138)
        {
            _3144 = m_su.y >= 0.0;
        }
        else
        {
            _3144 = _3138;
        }
        bool _3150;
        if (_3144)
        {
            _3150 = m_su.x <= 1.0;
        }
        else
        {
            _3150 = _3144;
        }
        bool _3156;
        if (_3150)
        {
            _3156 = m_su.y <= 1.0;
        }
        else
        {
            _3156 = _3150;
        }
        if (_3156)
        {
            m_sh = m_weather_shelter_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_su, level(0.0));
        }
    }
    float m_z = fast::max(m_height, 1.5 * m_z0);
    float param = m_z;
    float param_1 = m_z0;
    float4 param_2 = m_sh;
    float _3177 = m_weather_shelter_factor(param, param_1, param_2);
    float m_f = _3177;
    float param_3 = m_z;
    float param_4 = m_z0;
    float2 param_5 = m_wp.xz;
    float param_6 = m_z;
    float2 m_m = m_m10 * ((m_weather_open_profile(param_3, param_4) * m_f) * m_weather_patch(param_5, param_6, material, global_shader_uniforms));
    float3 m_mean = float3(m_m.x, 0.0, m_m.y);
    float m_gs = 1.0;
    float2 param_7 = m_wp.xz;
    float4 m_t = m_weather_terrain(param_7, material, global_shader_uniforms, m_weather_terrain_map, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    bool _3209 = m_t.x != 1.0;
    bool _3216;
    if (!_3209)
    {
        _3216 = m_t.y != 0.0;
    }
    else
    {
        _3216 = _3209;
    }
    bool _3223;
    if (!_3216)
    {
        _3223 = m_t.z != 0.0;
    }
    else
    {
        _3223 = _3216;
    }
    if (_3223)
    {
        float4 param_8 = m_t;
        float2 param_9 = m_m;
        float param_10 = m_z;
        m_mean = m_weather_terrain_wind(param_8, param_9, param_10, material, global_shader_uniforms);
        float _3236;
        if (length(m_m) > 9.9999997473787516355514526367188e-05)
        {
            _3236 = length(m_mean.xz) / length(m_m);
        }
        else
        {
            _3236 = 1.0;
        }
        m_gs = _3236;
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
    return ((m_mean + ((m_weather_gust(param_11, param_12, material, global_shader_uniforms, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_weather_gusts) + m_weather_eddy(param_13, param_14, param_15, material, global_shader_uniforms)) * (sqrt(m_f) * m_gs))) + m_weather_vortices(param_16, param_17, material, global_shader_uniforms)) + m_weather_gust_fronts(param_18, param_19, material, global_shader_uniforms);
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
    bool _3379 = particle >= (*spvDescriptorSet1.frame_history).data[0].woken_from;
    bool _3386;
    if (_3379)
    {
        _3386 = !(params.trail_pass != 0u);
    }
    else
    {
        _3386 = _3379;
    }
    bool _3392;
    if (_3386)
    {
        _3392 = params.trail_size == 1u;
    }
    else
    {
        _3392 = _3386;
    }
    bool woken = _3392;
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
        bool _3484 = ((*spvDescriptorSet1.particles).data[particle].flags & 4u) != 0u;
        bool _3496;
        if (_3484)
        {
            _3496 = ((*spvDescriptorSet1.particles).data[particle].flags >> 16u) == ((*spvDescriptorSet1.frame_history).data[frame].frame & 65535u);
        }
        else
        {
            _3496 = _3484;
        }
        if (_3496)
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
            int _3546 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet1.src_particles).particle_count, -1, memory_order_relaxed);
            int src_index = _3546 - 1;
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
                uint _3691 = hash(param);
                float random = float(_3691 % 65536u) / 65536.0;
                restart_phase += ((((*spvDescriptorSet1.frame_history).data[frame].randomness * random) * 1.0) / float(params.total_particles));
            }
            restart_phase *= (1.0 - (*spvDescriptorSet1.frame_history).data[frame].explosiveness);
            if ((*spvDescriptorSet1.frame_history).data[frame].system_phase > (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase)
            {
                bool _3727 = restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase;
                bool _3735;
                if (_3727)
                {
                    _3735 = restart_phase < (*spvDescriptorSet1.frame_history).data[frame].system_phase;
                }
                else
                {
                    _3735 = _3727;
                }
                if (_3735)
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
            bool _3808;
            if (woken)
            {
                _3808 = (*spvDescriptorSet1.frame_history).data[frame].explosiveness >= 1.0;
            }
            else
            {
                _3808 = woken;
            }
            if (_3808)
            {
                restart = true;
            }
            if (params.trail_pass != 0u)
            {
                restart = false;
            }
            if (restart)
            {
                uint _3824;
                if ((*spvDescriptorSet1.frame_history).data[frame].emitting != 0u)
                {
                    _3824 = 3u | ((*spvDescriptorSet1.frame_history).data[frame].cycle << 16u);
                }
                else
                {
                    _3824 = 0u;
                }
                (*spvDescriptorSet1.particles).data[particle].flags = _3824;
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
        uint _3866 = m_hash(param_1);
        uint m_alt_seed = _3866;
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
        m_process_display_param(param_8, param_9, spvDescriptorSet3.m_color_ramp, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        m_params = param_8;
        uint param_10 = m_alt_seed;
        float _3898 = m_rand_from_seed(param_10);
        m_alt_seed = param_10;
        if (_3898 > (*spvDescriptorSet1.frame_history).data[frame].amount_ratio)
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
        m_process_display_param(param_11, param_12, spvDescriptorSet3.m_color_ramp, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        m_params = param_11;
        if (restart_position)
        {
            m_DisplayParameters param_13 = m_params;
            uint param_14 = m_alt_seed;
            float3 _3966 = m_calculate_initial_position(param_13, param_14, (*spvDescriptorSet3.material));
            m_params = param_13;
            m_alt_seed = param_14;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[0u] = _3966.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[1u] = _3966.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[2u] = _3966.z;
            uint param_15 = m_alt_seed;
            float _3984 = m_rand_from_seed(param_15);
            m_alt_seed = param_15;
            float m_initial_turbulence_displacement = mix((*spvDescriptorSet3.material).m_turbulence_initial_displacement_min, (*spvDescriptorSet3.material).m_turbulence_initial_displacement_max, _3984);
            float3 param_16 = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz;
            float3 m_noise_direction = m_get_noise_direction(param_16, (*spvDescriptorSet3.material), (*spvDescriptorSet1.frame_history));
            float4 _3999 = (*spvDescriptorSet1.particles).data[particle].xform[3];
            float3 _4001 = _3999.xyz + (m_noise_direction * m_initial_turbulence_displacement);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[0u] = _4001.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[1u] = _4001.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[2u] = _4001.z;
            (*spvDescriptorSet1.particles).data[particle].xform = (*spvDescriptorSet1.frame_history).data[frame].emission_transform * (*spvDescriptorSet1.particles).data[particle].xform;
        }
        if (restart_velocity)
        {
            uint param_17 = m_alt_seed;
            float param_18 = (*spvDescriptorSet3.material).m_spread;
            float3 _4026 = m_get_random_direction_from_spread(param_17, param_18, (*spvDescriptorSet3.material));
            m_alt_seed = param_17;
            float3 _4030 = _4026 * m_dynamic_params.m_initial_velocity_multiplier;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4030.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4030.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4030.z;
        }
        else
        {
            float3 _4041 = float3((*spvDescriptorSet1.particles).data[particle].velocity);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4041.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4041.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4041.z;
        }
        m_DisplayParameters param_19 = m_params;
        float param_20 = 0.0;
        m_process_display_param(param_19, param_20, spvDescriptorSet3.m_color_ramp, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        m_params = param_19;
        float4 _4059 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _4066 = ((*spvDescriptorSet1.frame_history).data[frame].emission_transform * float4(_4059.xyz, 0.0)).xyz;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4066.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4066.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4066.z;
        float4 _4081 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _4083 = _4081.xyz + (float3((*spvDescriptorSet1.frame_history).data[frame].emitter_velocity) * (*spvDescriptorSet3.material).m_inherit_emitter_velocity_ratio);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _4083.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _4083.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _4083.z;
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
                    float3 param_21 = rel_vec;
                    dir = safe_normalize(param_21);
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
                    float3 param_22 = rel_vec;
                    dir = safe_normalize(param_22);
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
                    bool _4200 = any(uvw_pos < float3(0.0));
                    bool _4208;
                    if (!_4200)
                    {
                        _4208 = any(uvw_pos > float3(1.0));
                    }
                    else
                    {
                        _4208 = _4200;
                    }
                    if (_4208)
                    {
                        continue;
                    }
                    float3 s = (spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].attractors[i].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos, level(0.0)).xyz * (-2.0)) + float3(1.0);
                    float3 param_23 = s;
                    dir = float3x3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz) * safe_normalize(param_23);
                    amount = length(s);
                    break;
                }
            }
            amount = powr(amount, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].attenuation);
            float3 param_24 = mix(dir, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz, float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].directionality));
            dir = safe_normalize(param_24);
            attractor_force -= ((dir * (mass * amount)) * (*spvDescriptorSet1.frame_history).data[frame].attractors[i].strength);
        }
        float particle_size = (*spvDescriptorSet1.frame_history).data[frame].particle_size;
        bool _4296 = (*spvDescriptorSet1.frame_history).data[frame].collider_count == 1u;
        bool _4303;
        if (_4296)
        {
            _4303 = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].type == 4u;
        }
        else
        {
            _4303 = _4296;
        }
        if (_4303)
        {
            float2 pos = (*spvDescriptorSet1.particles).data[particle].xform[3].xy;
            float4 to_sdf_x = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[0];
            float4 to_sdf_y = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[1];
            float2 sdf_pos = float2(dot(float4(pos, 0.0, 1.0), to_sdf_x), dot(float4(pos, 0.0, 1.0), to_sdf_y));
            float4 sdf_to_screen = float4((*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[0], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[1], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[2], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].scale);
            float2 uv_pos = (sdf_pos * sdf_to_screen.xy) + sdf_to_screen.zw;
            bool _4356 = all(uv_pos > float2(0.0));
            bool _4363;
            if (_4356)
            {
                _4363 = all(uv_pos < float2(1.0));
            }
            else
            {
                _4363 = _4356;
            }
            if (_4363)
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
        uint param_25 = (m_base_number_1 + 1u) + (*spvDescriptorSet1.frame_history).data[frame].random_seed;
        uint _4981 = m_hash(param_25);
        uint m_alt_seed_1 = _4981;
        m_DisplayParameters m_params_1;
        m_DisplayParameters param_26 = m_params_1;
        uint param_27 = m_alt_seed_1;
        m_calculate_initial_display_params(param_26, param_27, (*spvDescriptorSet3.material));
        m_params_1 = param_26;
        m_alt_seed_1 = param_27;
        m_DynamicsParameters m_dynamic_params_1;
        m_DynamicsParameters param_28 = m_dynamic_params_1;
        uint param_29 = m_alt_seed_1;
        m_calculate_initial_dynamics_params(param_28, param_29, (*spvDescriptorSet3.material));
        m_dynamic_params_1 = param_28;
        m_alt_seed_1 = param_29;
        m_PhysicalParameters m_physics_params_1;
        m_PhysicalParameters param_30 = m_physics_params_1;
        uint param_31 = m_alt_seed_1;
        m_calculate_initial_physical_params(param_30, param_31, (*spvDescriptorSet3.material));
        m_physics_params_1 = param_30;
        m_alt_seed_1 = param_31;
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
        m_DynamicsParameters param_32 = m_dynamic_params_1;
        float param_33 = m_lifetime_percent;
        uint param_34 = m_alt_seed_1;
        float4x4 param_35 = (*spvDescriptorSet1.particles).data[particle].xform;
        float4x4 param_36 = (*spvDescriptorSet1.frame_history).data[frame].emission_transform;
        float param_37 = local_delta;
        float3 _5066 = m_process_radial_displacement(param_32, param_33, param_34, param_35, param_36, param_37, (*spvDescriptorSet3.material));
        m_alt_seed_1 = param_34;
        m_controlled_displacement += _5066;
        m_PhysicalParameters param_38 = m_physics_params_1;
        float param_39 = m_lifetime_percent;
        m_process_physical_parameters(param_38, param_39);
        m_physics_params_1 = param_38;
        float3 m_pos = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz;
        float3 m_force = float3((*spvDescriptorSet3.material).m_gravity);
        float3 _5091;
        if (length((*spvDescriptorSet1.particles).data[particle].userdata1.xyz) > 0.0)
        {
            _5091 = fast::normalize((*spvDescriptorSet1.particles).data[particle].userdata1.xyz) * m_physics_params_1.m_linear_accel;
        }
        else
        {
            _5091 = float3(0.0);
        }
        m_force += _5091;
        float3 m_org = (*spvDescriptorSet1.frame_history).data[frame].emission_transform[3].xyz;
        float3 m_diff = m_pos - m_org;
        float3 _5118;
        if (length(m_diff) > 0.0)
        {
            _5118 = fast::normalize(m_diff) * m_physics_params_1.m_radial_accel;
        }
        else
        {
            _5118 = float3(0.0);
        }
        m_force += _5118;
        float m_tangent_accel_val = m_physics_params_1.m_tangent_accel;
        float3 m_crossDiff = cross(fast::normalize(m_diff), fast::normalize(float3((*spvDescriptorSet3.material).m_gravity)));
        float3 _5143;
        if (length(m_crossDiff) > 0.0)
        {
            _5143 = fast::normalize(m_crossDiff) * m_tangent_accel_val;
        }
        else
        {
            _5143 = float3(0.0);
        }
        m_force += _5143;
        m_force += attractor_force;
        float4 _5162 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _5164 = _5162.xyz + (m_force * local_delta);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _5164.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _5164.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _5164.z;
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
                float4 _5203 = (*spvDescriptorSet1.particles).data[particle].userdata1;
                float3 _5207 = fast::normalize(_5203.xyz) * m_v;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _5207.x;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _5207.y;
                ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _5207.z;
            }
        }
        if (((device float*)&(*spvDescriptorSet0.global_shader_uniforms).data[(*spvDescriptorSet3.material).m_weather_map_rect])[2u] > 0.0)
        {
            float3 m_wpos = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz;
            float _5231;
            if ((*spvDescriptorSet3.material).m_wind_height >= 0.0)
            {
                _5231 = (*spvDescriptorSet3.material).m_wind_height;
            }
            else
            {
                float3 param_40 = m_wpos;
                _5231 = m_weather_height_above_ground(param_40, (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_weather_terrain_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            }
            float3 param_41 = m_wpos;
            float param_42 = _5231;
            float3 m_air = m_weather_wind(param_41, param_42, (*spvDescriptorSet3.material), (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet3.m_weather_terrain_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet3.m_weather_gusts, spvDescriptorSet3.m_weather_wind_map, spvDescriptorSet3.m_weather_shelter_map);
            float3 _5250;
            if (length(float3((*spvDescriptorSet3.material).m_gravity)) > 0.0)
            {
                _5250 = fast::normalize(float3((*spvDescriptorSet3.material).m_gravity));
            }
            else
            {
                _5250 = float3(0.0, -1.0, 0.0);
            }
            float3 m_down = _5250;
            float3 m_rel = m_air - (*spvDescriptorSet1.particles).data[particle].userdata1.xyz;
            m_rel -= (m_down * dot(m_rel, m_down));
            m_rel += (m_down * dot(m_air, m_down));
            float m_catch_up = 1.0 - exp((-(*spvDescriptorSet3.material).m_wind_drag) * local_delta);
            float4 _5295 = (*spvDescriptorSet1.particles).data[particle].userdata1;
            float3 _5297 = _5295.xyz + (m_rel * m_catch_up);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _5297.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _5297.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _5297.z;
        }
        float m_turbulence_influence = 1.0;
        float3 param_43 = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz;
        float3 m_noise_direction_1 = m_get_noise_direction(param_43, (*spvDescriptorSet3.material), (*spvDescriptorSet1.frame_history));
        float m_vel_mag = length((*spvDescriptorSet1.particles).data[particle].userdata1.xyz);
        float m_vel_infl = fast::clamp(m_dynamic_params_1.m_turb_influence * m_turbulence_influence, 0.0, 1.0) * ((local_delta <= 0.0) ? 0.0 : 1.0);
        float4 _5331 = (*spvDescriptorSet1.particles).data[particle].userdata1;
        float3 _5345 = mix(_5331.xyz, (fast::normalize(m_noise_direction_1) * m_vel_mag) * (1.0 + ((1.0 - m_vel_infl) * 0.20000000298023223876953125)), float3(m_vel_infl));
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[0u] = _5345.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[1u] = _5345.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].userdata1)[2u] = _5345.z;
        m_vel_mag = length(m_controlled_displacement);
        m_controlled_displacement = mix(m_controlled_displacement, (fast::normalize(m_noise_direction_1) * m_vel_mag) * (1.0 + ((1.0 - m_vel_infl) * 0.20000000298023223876953125)), float3(m_vel_infl));
        float3 m_final_velocity = m_controlled_displacement + (*spvDescriptorSet1.particles).data[particle].userdata1.xyz;
        (*spvDescriptorSet1.particles).data[particle].velocity = m_final_velocity;
        float4 _5382 = (*spvDescriptorSet1.particles).data[particle].xform[3];
        float3 _5384 = _5382.xyz + (m_final_velocity * local_delta);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[0u] = _5384.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[1u] = _5384.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[2u] = _5384.z;
        m_DisplayParameters param_44 = m_params_1;
        float param_45 = m_lifetime_percent;
        m_process_display_param(param_44, param_45, spvDescriptorSet3.m_color_ramp, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
        m_params_1 = param_44;
        float m_base_angle = m_dynamic_params_1.m_angle;
        m_base_angle += ((((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[1u] * params.lifetime) * m_dynamic_params_1.m_angular_velocity);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].custom)[0u] = m_base_angle * m_degree_to_rad;
        (*spvDescriptorSet1.particles).data[particle].color = m_params_1.m_color;
        if (length(m_final_velocity) > 0.0)
        {
            float3 param_46 = m_final_velocity;
            float3 _5428 = m_normalize_or_else(param_46, float3(0.0, 1.0, 0.0));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _5428.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _5428.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _5428.z;
        }
        else
        {
            float3 param_47 = (*spvDescriptorSet1.particles).data[particle].xform[1].xyz;
            float3 _5442 = m_normalize_or_else(param_47, float3(0.0, 1.0, 0.0));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _5442.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _5442.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _5442.z;
        }
        float3 param_48 = (*spvDescriptorSet1.particles).data[particle].xform[0].xyz;
        if (all((*spvDescriptorSet1.particles).data[particle].xform[1].xyz == m_normalize_or_else(param_48, float3(1.0, 0.0, 0.0))))
        {
            float3 param_49 = cross((*spvDescriptorSet1.particles).data[particle].xform[1].xyz, (*spvDescriptorSet1.particles).data[particle].xform[2].xyz);
            float3 _5474 = m_normalize_or_else(param_49, float3(1.0, 0.0, 0.0));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _5474.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _5474.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _5474.z;
            float3 param_50 = cross((*spvDescriptorSet1.particles).data[particle].xform[0].xyz, (*spvDescriptorSet1.particles).data[particle].xform[1].xyz);
            float3 _5492 = m_normalize_or_else(param_50, float3(0.0, 0.0, 1.0));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _5492.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _5492.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _5492.z;
        }
        else
        {
            float3 param_51 = cross((*spvDescriptorSet1.particles).data[particle].xform[0].xyz, (*spvDescriptorSet1.particles).data[particle].xform[1].xyz);
            float3 _5511 = m_normalize_or_else(param_51, float3(0.0, 0.0, 1.0));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _5511.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _5511.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _5511.z;
            float3 param_52 = cross((*spvDescriptorSet1.particles).data[particle].xform[1].xyz, (*spvDescriptorSet1.particles).data[particle].xform[2].xyz);
            float3 _5529 = m_normalize_or_else(param_52, float3(1.0, 0.0, 0.0));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _5529.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _5529.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _5529.z;
        }
        if (m_first_frame)
        {
            float m_scale_sign_x = (m_params_1.m_scale.x < 0.0) ? (-1.0) : 1.0;
            float m_scale_sign_y = (m_params_1.m_scale.y < 0.0) ? (-1.0) : 1.0;
            float m_scale_sign_z = (m_params_1.m_scale.z < 0.0) ? (-1.0) : 1.0;
            float m_scale_minimum = 0.001000000047497451305389404296875;
            float4 _5564 = (*spvDescriptorSet1.particles).data[particle].xform[0];
            float3 _5566 = _5564.xyz * (m_scale_sign_x * fast::max(abs(m_params_1.m_scale.x), m_scale_minimum));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _5566.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _5566.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _5566.z;
            float4 _5582 = (*spvDescriptorSet1.particles).data[particle].xform[1];
            float3 _5584 = _5582.xyz * (m_scale_sign_y * fast::max(abs(m_params_1.m_scale.y), m_scale_minimum));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _5584.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _5584.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _5584.z;
            float4 _5600 = (*spvDescriptorSet1.particles).data[particle].xform[2];
            float3 _5602 = _5600.xyz * (m_scale_sign_z * fast::max(abs(m_params_1.m_scale.z), m_scale_minimum));
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _5602.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _5602.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _5602.z;
        }
        else
        {
            float m_scale_minimum_1 = 0.001000000047497451305389404296875;
            float4 _5618 = (*spvDescriptorSet1.particles).data[particle].xform[0];
            float3 _5620 = _5618.xyz * fast::max(abs(m_params_1.m_scale.x), m_scale_minimum_1);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[0u] = _5620.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[1u] = _5620.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[0])[2u] = _5620.z;
            float4 _5634 = (*spvDescriptorSet1.particles).data[particle].xform[1];
            float3 _5636 = _5634.xyz * fast::max(abs(m_params_1.m_scale.y), m_scale_minimum_1);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[0u] = _5636.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[1u] = _5636.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[1])[2u] = _5636.z;
            float4 _5650 = (*spvDescriptorSet1.particles).data[particle].xform[2];
            float3 _5652 = _5650.xyz * fast::max(abs(m_params_1.m_scale.z), m_scale_minimum_1);
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[0u] = _5652.x;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[1u] = _5652.y;
            ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[2])[2u] = _5652.z;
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

