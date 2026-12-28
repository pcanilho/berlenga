#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of the GLSL mod() function, which is slightly different than Metal fmod()
template<typename Tx, typename Ty>
inline Tx mod(Tx x, Ty y)
{
    return x - y * floor(x / y);
}

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct m_CloudLit
{
    float3 m_p;
    float m_t;
    float2 m_ct;
    float m_sigma;
    float m_profile;
    float m_weight;
    float m_vis;
    short m_cheap;
    int m_ph;
    int m_j;
    float m_s;
    float m_fp;
    float m_tau_near;
    float m_tau;
    float m_d;
    float m_step_l;
    int m_coarse;
    short m_near_detailed;
    short m_grid;
    float m_grid_d;
    float m_grid_f;
    float m_far_w;
    float m_top_d;
    float m_top_step;
    float m_tau_b;
    float m_tau_top;
    float m_up_tau;
    float m_probes;
    float4 m_sv_probes;
    float m_sv_up;
    float m_sv_edge;
    short m_sv_on;
    short m_do_up;
    short m_do_occ;
    short m_occ_reuse;
    short m_occ_new;
    int m_li;
    float m_tl;
    float3 m_point;
};

struct SkySceneData
{
    float4x4 combined_reprojection[2];
    float4x4 view_inv_projections[2];
    float4 view_eye_offsets[2];
    uint volumetric_fog_enabled;
    float volumetric_fog_inv_length;
    float volumetric_fog_detail_spread;
    float volumetric_fog_sky_affect;
    uint fog_enabled;
    float fog_sky_affect;
    float fog_density;
    float fog_sun_scatter;
    packed_float3 fog_light_color;
    float fog_aerial_perspective;
    float z_far;
    uint directional_light_count;
    uint fog_use_legacy_blending;
    uint volumetric_fog_sampling;
    uint frame_number;
    uint reprojection_block;
    uint reprojection_period;
    uint reproject_tile;
    float4 reproject_to_prev[3];
    float4 reproject_prev_projection;
    float4 far_panorama_origin;
    float4 far_panorama_band;
    float2 hidden_mask_scale;
    uint reprojection_block_height;
    float pad_hidden_mask;
    float4 reproject_uv;
};

struct MaterialUniforms
{
    float m_rayleigh;
    float4 m_rayleigh_color;
    float m_mie;
    float m_mie_eccentricity;
    float4 m_mie_color;
    float m_turbidity;
    float m_sun_disk_scale;
    float4 m_ground_color;
    float m_exposure;
    int m_atmo_steps;
    int m_atmo_radiance_steps;
    int m_atmo_radiance_shadow_steps;
    int m_atmo_cloud_air_steps;
    int m_atmo_cloud_shadow_steps;
    uint m_atmo_driven;
    float3 m_atmo_sun_direction;
    float3 m_atmo_sun_irradiance;
    float3 m_atmo_moon_direction;
    packed_float3 m_atmo_moon_irradiance;
    float m_atmo_sun_angular_size;
    float4 m_atmo_view_lut_info;
    int m_cloud_steps;
    int m_cloud_radiance_steps;
    int m_cloud_light_steps;
    float4 m_cloud_light_grid_box;
    float2 m_cloud_light_grid_y;
    uint m_cloud_light_grid_enabled;
    char _m27_pad[4];
    packed_float3 m_cloud_skip_info;
    float m_cloud_skip;
    float m_cloud_light_near;
    float4 m_cloud_light_grid_prev_box;
    float m_cloud_bounce;
    float m_cloud_far;
    float m_cloud_brightness;
    float m_cloud_droplet_size;
    float m_cloud_back_scatter;
    float m_cloud_halo_strength;
    float m_cloud_parhelia_strength;
    float m_cloud_surface_occlusion;
    float m_cloud_sky_occlusion_reach;
    int m_cloud_light_lod;
    int m_cloud_segment_split;
    float m_cloud_refine;
    float m_cloud_radiance_refine;
    float m_cloud_refine_relax;
    float m_cloud_sample_budget;
    float m_cloud_sample_growth;
    float m_cloud_light_budget;
    float m_cloud_debug_cost;
    float m_cloud_iridescence;
    float m_cloud_base_height;
    float m_cloud_thickness;
    float m_cloud_top_max;
    float m_cloud_density;
    float m_cloud_cover;
    float m_cloud_type;
    float m_cloud_variation;
    float m_cloud_cover_scale;
    float m_cloud_shape_scale;
    float2 m_cloud_drift;
    float2 m_cloud_shear;
    float m_cloud_size_mix;
    float m_cloud_evolve;
    char _m63_pad[8];
    packed_float3 m_cloud_churn;
    int m_cloud_storm_count;
    int m_cloud_storm_deep_count;
    float4 m_cloud_storms[8];
    float4 m_cloud_storm_base[8];
    float4 m_cloud_storm_rain[8];
    float4 m_cloud_storm_outflow[8];
    float4 m_cloud_storm_deep[8];
    float4 m_cloud_storm_type[8];
    float4 m_cloud_storm_snow[8];
    float2 m_cloud_storm_dir;
    char _m74_pad[8];
    packed_float3 m_cloud_air;
    float m_cloud_scud;
    float2 m_cloud_rain_slant;
    float2 m_cloud_storm_slant;
    float m_cloud_base_min;
    int m_cloud_effector_count;
    float4 m_cloud_effectors[8];
    float4 m_cloud_effector_strength[8];
    int m_cloud_light_count;
    float4 m_cloud_lights[8];
    float3 m_cloud_light_colors[8];
    float m_cloud_edge_sharpness;
    float m_cloud_cumulus_warp;
    float m_cloud_storm_shell;
    float m_cloud_storm_shell_density;
    float m_cloud_detail_strength;
    float m_cloud_turret_strength;
    float m_cloud_cell_size;
    uint m_cloud_cell_prune;
    uint m_cloud_cell_bound;
    float4 m_cloud_cell_mask_info;
    float4 m_cloud_cell_table_info;
    uint m_cloud_cell_table_on;
    float4 m_cloud_sc;
    float m_cloud_high_cover;
    float m_cloud_high_height;
    float m_cloud_high_tau;
    float m_cloud_high_scale;
    float2 m_cloud_high_drift;
    float2 m_cloud_high_dir;
    float m_cloud_high_cc;
    float m_cloud_mid_cover;
    float m_cloud_mid_height;
    float m_cloud_mid_thickness;
    float m_cloud_mid_tau;
    float m_cloud_mid_scale;
    float2 m_cloud_mid_drift;
    float2 m_cloud_mid_dir;
    float3 m_cloud_stretch;
    float4 m_cloud_cover_map_a_rect;
    float4 m_cloud_cover_map_b_rect;
    float3 m_cloud_cover_map_info;
    float4 m_cloud_lake_rect;
    float4 m_cloud_lake;
    float2 m_cloud_lake_dir;
    float4 m_cloud_wave_rect;
    float4 m_cloud_wave_levels;
    float4 m_cloud_wave_slab;
    float2 m_atmo_radii;
    float3 m_atmo_rayleigh;
    float4 m_atmo_mie;
    packed_float3 m_atmo_ozone;
    float m_atmo_rayleigh_height;
    float3 m_atmo_ground_albedo;
    float4 m_atmo_near_ground;
    float m_atmo_far_water;
    float4 m_atmo_aerosol;
    float m_atmo_aerosol_smoke;
    uint m_atmo_aerosol_in_tables;
    float3 m_atmo_sun_smoke;
    float4 m_atmo_cloud_shadow_u;
    float4 m_atmo_cloud_shadow_v;
    float m_atmo_cloud_shadow_size;
    int m_lightning_count;
    float4 m_lightning_flashes[4];
    packed_float3 m_lightning_color;
    uint m_stars_enabled;
    float m_star_brightness;
    float m_star_glare;
    uint m_airglow_enabled;
    float m_milky_way_luminance;
    float m_milky_way_blur_lod;
    float m_airglow_luminance;
    uint m_moon_disc_enabled;
    float m_atmo_moon_angular_size;
    float m_star_energy_per_lux;
    float3x3 m_star_sky_basis;
    float4 m_cloud_sky_vis_box;
    float4 m_cloud_sky_vis_y;
    float m_cloud_sky_vis_grid;
    float m_cloud_light_grid_read;
    float m_cloud_steps_grazing_max;
    float m_cloud_far_split;
    float m_cloud_far_panorama;
    float m_cloud_far_panorama_reach;
    float m_cloud_far_panorama_blend;
    float m_atmo_light_units;
    int m_town_count;
    float4 m_town_pos[8];
    float3 m_town_exitance[8];
    float3 m_town_direct[8];
    float m_town_cloud_albedo;
    float m_cloud_contrail_traffic;
    float2 m_cloud_contrail_wind;
    float m_cloud_clock;
    float m_cloud_virga;
    uint m_weather_dust_near;
    uint m_weather_map_rect;
    uint m_weather_dust_optics;
    uint m_weather_dust_albedo;
    uint m_weather_ground_height;
    uint m_weather_terrain_rect;
    uint m_weather_terrain_info;
    float4 m_cloud_dust;
};

struct DirectionalLightData
{
    float4 direction_energy;
    float4 color_size;
    uint enabled;
    char _m0_final_padding[12];
};

struct DirectionalLights
{
    DirectionalLightData data[4];
};

struct Params
{
    float3x3 orientation;
    float4 projection;
    packed_float3 position;
    float time;
    float2 border_size;
    float luminance_multiplier;
    float brightness_multiplier;
    float res_luminance_multiplier;
    uint float_color_dither;
    float2 half_res_jitter;
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> volumetric_fog_noise [[id(0)]];
    const device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(1)]];
    constant SkySceneData* sky_scene_data [[id(2)]];
    constant DirectionalLights* directional_lights [[id(3)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(4)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(5)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(6)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(7)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(8)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(9)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(10)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(11)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(12)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(13)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(14)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(15)]];
};

struct spvDescriptorSetBuffer1
{
    constant MaterialUniforms* material [[id(0)]];
    texture2d<float> m_atmo_view_lut [[id(1)]];
    texture3d<float> m_cloud_light_grid [[id(2)]];
    texture3d<float> m_cloud_skip_grid [[id(3)]];
    texture3d<float> m_cloud_light_grid_prev [[id(4)]];
    texture3d<float> m_cloud_shape [[id(5)]];
    texture3d<float> m_cloud_detail [[id(6)]];
    texture2d<float> m_cloud_cell_mask [[id(7)]];
    texture2d<float> m_cloud_cell_table [[id(8)]];
    texture2d<float> m_cloud_cover_map_a [[id(9)]];
    texture2d<float> m_cloud_cover_map_b [[id(10)]];
    texture2d<float> m_cloud_lake_field [[id(11)]];
    texture2d<float> m_cloud_wave_field [[id(12)]];
    texture2d<float> m_atmo_transmittance [[id(13)]];
    texture2d<float> m_atmo_multiscatter_lut [[id(14)]];
    texture2d<float> m_atmo_sky_irradiance_lut [[id(15)]];
    texture2d<float> m_atmo_cloud_shadow_map [[id(16)]];
    texture2d<float> m_milky_way [[id(17)]];
    texture2d<float> m_star_data [[id(18)]];
    texture2d<float> m_star_cells [[id(19)]];
    texture2d<float> m_cloud_sky_vis [[id(20)]];
    texture2d<float> m_weather_dust_map [[id(21)]];
    texture2d<float> m_weather_terrain_map [[id(22)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> radiance [[id(0)]];
    texture2d<float> half_res [[id(1)]];
    texture2d<float> quarter_res [[id(2)]];
    texture2d<float> far_panorama_color [[id(3)]];
    texture2d<float> far_panorama_depth [[id(4)]];
    texture2d<float> hidden_mask [[id(5)]];
};

struct spvDescriptorSetBuffer3
{
    texture3d<float> volumetric_fog_texture [[id(0)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float2 uv_interp [[user(locn0)]];
};

static inline __attribute__((always_inline))
float atan2_approx(thread const float& y, thread const float& x)
{
    float a = fast::min(abs(x), abs(y)) / fast::max(abs(x), abs(y));
    float s = a * a;
    float poly = 0.087292902171611785888671875;
    poly = (-0.3018949925899505615234375) + (poly * s);
    poly = 1.0 + (poly * s);
    poly *= a;
    float _20795;
    if (abs(y) > abs(x))
    {
        _20795 = 1.57079637050628662109375 - poly;
    }
    else
    {
        _20795 = poly;
    }
    float r = _20795;
    float _20805;
    if (x < 0.0)
    {
        _20805 = 3.1415927410125732421875 - r;
    }
    else
    {
        _20805 = r;
    }
    r = _20805;
    float _20815;
    if (y < 0.0)
    {
        _20815 = -r;
    }
    else
    {
        _20815 = r;
    }
    r = _20815;
    return r;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _20749;
    if (p_x >= 0.0)
    {
        _20749 = res;
    }
    else
    {
        _20749 = 3.1415927410125732421875 - res;
    }
    return _20749;
}

static inline __attribute__((always_inline))
float4 sky_resolve_sample(thread const float2& p_uv, thread const int2& p_size, texture2d<float> half_res, sampler SAMPLER_LINEAR_CLAMP)
{
    float2 tex_size = float2(p_size);
    float2 pos = p_uv * tex_size;
    float2 center = floor(pos - float2(0.5)) + float2(0.5);
    float2 f = pos - center;
    float2 w0 = f * (float2(-0.5) + (f * (float2(1.0) - (f * 0.5))));
    float2 w1 = float2(1.0) + ((f * f) * (float2(-2.5) + (f * 1.5)));
    float2 w2 = f * (float2(0.5) + (f * (float2(2.0) - (f * 1.5))));
    float2 w3 = (f * f) * (float2(-0.5) + (f * 0.5));
    float2 w12 = w1 + w2;
    float2 tc0 = (center - float2(1.0)) / tex_size;
    float2 tc12 = (center + (w2 / w12)) / tex_size;
    float2 tc3 = (center + float2(2.0)) / tex_size;
    float4 _1170 = ((((((half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc0.x, tc0.y), level(0.0)) * (w0.x * w0.y)) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc12.x, tc0.y), level(0.0)) * (w12.x * w0.y))) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc3.x, tc0.y), level(0.0)) * (w3.x * w0.y))) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc0.x, tc12.y), level(0.0)) * (w0.x * w12.y))) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc12.x, tc12.y), level(0.0)) * (w12.x * w12.y))) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc3.x, tc12.y), level(0.0)) * (w3.x * w12.y))) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc0.x, tc3.y), level(0.0)) * (w0.x * w3.y));
    float4 c = (_1170 + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc12.x, tc3.y), level(0.0)) * (w12.x * w3.y))) + (half_res.sample(SAMPLER_LINEAR_CLAMP, float2(tc3.x, tc3.y), level(0.0)) * (w3.x * w3.y));
    int2 i0 = int2(floor(pos - float2(0.5)));
    float4 lo = float4(100000002004087734272.0);
    float4 hi = float4(-100000002004087734272.0);
    for (int i = 0; i < 4; i++)
    {
        float4 v = half_res.read(uint2(clamp(i0 + int2(i & 1, i >> 1), int2(0), p_size - int2(1))), 0);
        lo = fast::min(lo, v);
        hi = fast::max(hi, v);
    }
    return fast::clamp(c, lo, hi);
}

static inline __attribute__((always_inline))
void m_atmo_lights(thread float3& m_l0, thread float3& m_e0, thread float3& m_l1, thread float3& m_e1, thread float& m_size0, constant MaterialUniforms& material, constant DirectionalLights& directional_lights)
{
    if (material.m_atmo_driven != 0u)
    {
        m_l0 = fast::normalize(material.m_atmo_sun_direction);
        m_e0 = material.m_atmo_sun_irradiance;
        m_l1 = fast::normalize(material.m_atmo_moon_direction);
        m_e1 = float3(material.m_atmo_moon_irradiance);
        m_size0 = material.m_atmo_sun_angular_size;
    }
    else
    {
        float3 _1670;
        if (directional_lights.data[0].enabled != 0u)
        {
            _1670 = fast::normalize(directional_lights.data[0].direction_energy.xyz);
        }
        else
        {
            _1670 = float3(0.0, 1.0, 0.0);
        }
        m_l0 = _1670;
        float3 _1683;
        if (directional_lights.data[0].enabled != 0u)
        {
            _1683 = (directional_lights.data[0].color_size.xyz * directional_lights.data[0].direction_energy.w) * material.m_atmo_light_units;
        }
        else
        {
            _1683 = float3(0.0);
        }
        m_e0 = _1683;
        m_l1 = float3(-0.0, -1.0, -0.0);
        m_e1 = float3(0.0);
        float _1703;
        if (directional_lights.data[0].enabled != 0u)
        {
            _1703 = directional_lights.data[0].color_size.w;
        }
        else
        {
            _1703 = material.m_atmo_sun_angular_size;
        }
        m_size0 = _1703;
    }
}

static inline __attribute__((always_inline))
float3 m_atmo_view_table_dir(thread const float2& m_uv, thread const float& m_cam_h, thread const float& m_table_h, constant MaterialUniforms& material)
{
    float m_r = material.m_atmo_radii.x + fast::max(m_cam_h, 1.0);
    float m_beta = acos(fast::clamp(sqrt(fast::max((m_r * m_r) - (material.m_atmo_radii.x * material.m_atmo_radii.x), 0.0)) / m_r, -1.0, 1.0));
    float m_zh = 3.1415927410125732421875 - m_beta;
    float m_v = fast::clamp(((m_uv.y * m_table_h) - 0.5) / (m_table_h - 1.0), 0.0, 1.0);
    float m_z;
    if (m_v < 0.5)
    {
        float m_c = 1.0 - (2.0 * m_v);
        m_z = m_zh * (1.0 - (m_c * m_c));
    }
    else
    {
        float m_c_1 = (2.0 * m_v) - 1.0;
        m_z = m_zh + ((m_beta * m_c_1) * m_c_1);
    }
    float m_lon = ((m_uv.x - 0.5) * 2.0) * 3.1415927410125732421875;
    return float3(sin(m_z) * cos(m_lon), cos(m_z), sin(m_z) * sin(m_lon));
}

static inline __attribute__((always_inline))
bool m_atmo_hits_ground(thread const float& m_r, thread const float& m_mu, constant MaterialUniforms& material)
{
    bool _1493 = m_mu < 0.0;
    bool _1511;
    if (_1493)
    {
        _1511 = (((m_r * m_r) * ((m_mu * m_mu) - 1.0)) + (material.m_atmo_radii.x * material.m_atmo_radii.x)) >= 0.0;
    }
    else
    {
        _1511 = _1493;
    }
    return _1511;
}

static inline __attribute__((always_inline))
float m_atmo_ray_sphere(thread const float& m_r, thread const float& m_mu, thread const float& m_radius, thread const bool& m_far_hit)
{
    float m_b = m_r * m_mu;
    float m_disc = (m_b * m_b) - ((m_r * m_r) - (m_radius * m_radius));
    if (m_disc < 0.0)
    {
        return -1.0;
    }
    float m_s = sqrt(m_disc);
    float _1737;
    if (m_far_hit)
    {
        _1737 = (-m_b) + m_s;
    }
    else
    {
        _1737 = (-m_b) - m_s;
    }
    return _1737;
}

static inline __attribute__((always_inline))
float m_atmo_phase_rayleigh(thread const float& m_c)
{
    return 0.0596831031143665313720703125 * (1.0 + (m_c * m_c));
}

static inline __attribute__((always_inline))
float m_atmo_phase_mie(thread const float& m_c, thread const float& m_g)
{
    float m_k = (0.119366206228733062744140625 * (1.0 - (m_g * m_g))) / (2.0 + (m_g * m_g));
    return (m_k * (1.0 + (m_c * m_c))) / powr(fast::max((1.0 + (m_g * m_g)) - ((2.0 * m_g) * m_c), 9.9999997473787516355514526367188e-05), 1.5);
}

static inline __attribute__((always_inline))
void m_atmo_media(thread float& m_h, thread float3& m_rayleigh_s, thread float& m_mie_s, thread float3& m_extinction, constant MaterialUniforms& material)
{
    m_h = fast::max(m_h, 0.0);
    m_rayleigh_s = material.m_atmo_rayleigh * exp((-m_h) / material.m_atmo_rayleigh_height);
    float m_dm = exp((-m_h) / material.m_atmo_mie.z);
    m_mie_s = material.m_atmo_mie.x * m_dm;
    float m_ozone = fast::max(0.0, 1.0 - (abs(m_h - 25000.0) / 15000.0));
    m_extinction = (m_rayleigh_s + float3(material.m_atmo_mie.y * m_dm)) + (float3(material.m_atmo_ozone) * m_ozone);
}

static inline __attribute__((always_inline))
float2 m_wc_stretch(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float2 m_q = m_xz - material.m_cloud_drift;
    return m_xz + (material.m_cloud_stretch.xy * (dot(m_q, material.m_cloud_stretch.xy) * ((1.0 / fast::max(material.m_cloud_stretch.z, 1.0)) - 1.0)));
}

static inline __attribute__((always_inline))
bool m_wc_cover_map(thread const float2& m_xz, thread float2& m_r_n, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b)
{
    m_r_n = float2(0.5);
    if (material.m_cloud_cover_map_info.z < 0.5)
    {
        return false;
    }
    float2 param = m_xz;
    float4 m_q = float4(m_wc_stretch(param, material) - material.m_cloud_drift, m_xz - material.m_cloud_drift);
    float4 m_a = (m_q - material.m_cloud_cover_map_a_rect) / float4(material.m_cloud_cover_map_info.x);
    float4 m_b = (m_q - material.m_cloud_cover_map_b_rect) / float4(material.m_cloud_cover_map_info.x);
    bool _1831 = any(fast::min(m_a, m_b) < float4(0.00048828125));
    bool _1842;
    if (!_1831)
    {
        _1842 = any(fast::max(m_a, m_b) > float4(0.99951171875));
    }
    else
    {
        _1842 = _1831;
    }
    if (_1842)
    {
        return false;
    }
    m_r_n.x = mix(m_cloud_cover_map_a.sample(SAMPLER_LINEAR_CLAMP, m_a.xy, level(0.0)).x, m_cloud_cover_map_b.sample(SAMPLER_LINEAR_CLAMP, m_b.xy, level(0.0)).x, material.m_cloud_cover_map_info.y);
    m_r_n.y = mix(m_cloud_cover_map_a.sample(SAMPLER_LINEAR_CLAMP, m_a.zw, level(0.0)).y, m_cloud_cover_map_b.sample(SAMPLER_LINEAR_CLAMP, m_b.zw, level(0.0)).y, material.m_cloud_cover_map_info.y);
    return true;
}

static inline __attribute__((always_inline))
float2 m_wc_rotate(thread const float2& m_p)
{
    return float2((0.800000011920928955078125 * m_p.x) - (0.60000002384185791015625 * m_p.y), (0.60000002384185791015625 * m_p.x) + (0.800000011920928955078125 * m_p.y));
}

static inline __attribute__((always_inline))
float m_wc_hash2(thread const int& m_x, thread const int& m_y)
{
    uint m_h = (uint(m_x) * 2376512323u) ^ (uint(m_y) * 3625334849u);
    m_h ^= (m_h >> 13u);
    m_h *= 1540483477u;
    m_h ^= (m_h >> 15u);
    return float(m_h & 16777215u) / 16777215.0;
}

static inline __attribute__((always_inline))
float m_wc_value_noise(thread const float2& m_p)
{
    float2 m_f = floor(m_p);
    int2 m_i = int2(m_f);
    float2 m_t = m_p - m_f;
    m_t = (m_t * m_t) * (float2(3.0) - (m_t * 2.0));
    int param = m_i.x;
    int param_1 = m_i.y;
    float m_a = m_wc_hash2(param, param_1);
    int param_2 = m_i.x + 1;
    int param_3 = m_i.y;
    float m_b = m_wc_hash2(param_2, param_3);
    int param_4 = m_i.x;
    int param_5 = m_i.y + 1;
    float m_c = m_wc_hash2(param_4, param_5);
    int param_6 = m_i.x + 1;
    int param_7 = m_i.y + 1;
    float m_d = m_wc_hash2(param_6, param_7);
    return mix(mix(m_a, m_b, m_t.x), mix(m_c, m_d, m_t.x), m_t.y);
}

static inline __attribute__((always_inline))
float2 m_wc_slice_offset(thread const int& m_k, thread const int& m_o)
{
    int param = m_k;
    int param_1 = 7 + m_o;
    int param_2 = m_k;
    int param_3 = 13 + m_o;
    return float2(m_wc_hash2(param, param_1), m_wc_hash2(param_2, param_3)) * 4096.0;
}

static inline __attribute__((always_inline))
float m_wc_evolving_value_noise(thread const float2& m_q, thread const float& m_t, thread const int& m_o)
{
    float m_k = floor(m_t);
    int m_ki = int(m_k);
    float m_w = smoothstep(0.0, 1.0, m_t - m_k);
    int param = m_ki;
    int param_1 = m_o;
    float2 param_2 = m_q + m_wc_slice_offset(param, param_1);
    float m_a = m_wc_value_noise(param_2) - 0.5;
    int param_3 = m_ki + 1;
    int param_4 = m_o;
    float2 param_5 = m_q + m_wc_slice_offset(param_3, param_4);
    float m_b = m_wc_value_noise(param_5) - 0.5;
    return fast::clamp(0.5 + (((m_a * (1.0 - m_w)) + (m_b * m_w)) / sqrt(((1.0 - m_w) * (1.0 - m_w)) + (m_w * m_w))), 0.0, 1.0);
}

static inline __attribute__((always_inline))
float m_wc_cover_noise_at(thread const float2& m_xz, thread const float& m_p_scale, constant MaterialUniforms& material)
{
    float2 m_p = (m_xz - material.m_cloud_drift) / float2(fast::max(m_p_scale, 1.0));
    float m_v = 0.0;
    float m_amp = 0.5;
    float m_norm = 0.0;
    float m_rate = 1.0;
    float2 param = m_p;
    float2 m_q = m_wc_rotate(param);
    float _2122;
    for (int m_o = 0; m_o < 4; m_o++)
    {
        float2 m_qo = m_q + (float2(17.1000003814697265625, 31.700000762939453125) * float(m_o));
        if (material.m_cloud_evolve < 0.0)
        {
            float2 param_1 = m_qo;
            _2122 = m_wc_value_noise(param_1);
        }
        else
        {
            float2 param_2 = m_qo;
            float param_3 = (material.m_cloud_evolve * m_rate) + (0.37000000476837158203125 * float(m_o));
            int param_4 = m_o;
            _2122 = m_wc_evolving_value_noise(param_2, param_3, param_4);
        }
        m_v += (m_amp * _2122);
        m_norm += m_amp;
        m_amp *= 0.5;
        m_rate *= 1.60309994220733642578125;
        float2 param_5 = m_q;
        m_q = m_wc_rotate(param_5) * 2.0299999713897705078125;
    }
    return m_v / m_norm;
}

static inline __attribute__((always_inline))
float m_wc_cover_noise(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float2 param = m_xz;
    float2 param_1 = m_wc_stretch(param, material);
    float param_2 = material.m_cloud_cover_scale;
    return m_wc_cover_noise_at(param_1, param_2, material);
}

static inline __attribute__((always_inline))
float m_wc_shelf_drop(thread const int& m_i, thread const float2& m_xz, constant MaterialUniforms& material)
{
    float m_o = material.m_cloud_storm_outflow[m_i].x;
    if (m_o <= 0.0)
    {
        return 0.0;
    }
    float4 m_s = material.m_cloud_storms[m_i];
    float2 m_d = m_xz - m_s.xy;
    float m_rr = length(m_d);
    if (m_rr < 1.0)
    {
        return 0.0;
    }
    float m_x = m_rr / m_s.z;
    float2 param = (m_d / float2(1500.0)) + float2(41.700000762939453125, 13.8999996185302734375);
    float m_g = (1.2999999523162841796875 + (0.014999999664723873138427734375 * fast::min(m_o, 15.0))) + (0.4000000059604644775390625 * (m_wc_value_noise(param) - 0.5));
    float m_arc = smoothstep(0.449999988079071044921875, 0.85000002384185791015625, dot(m_d, material.m_cloud_storm_dir) / m_rr);
    float m_wedge = smoothstep(0.800000011920928955078125, m_g - 0.0500000007450580596923828125, m_x) * (1.0 - smoothstep(m_g - 0.0500000007450580596923828125, m_g + 0.039999999105930328369140625, m_x));
    float2 param_1 = (m_d / float2(700.0)) + float2(5.30000019073486328125, 27.1000003814697265625);
    float m_lumps = 0.60000002384185791015625 + (0.4000000059604644775390625 * m_wc_value_noise(param_1));
    return ((((450.0 * fast::min(m_o / 15.0, 1.0)) * m_s.w) * m_arc) * m_wedge) * m_lumps;
}

static inline __attribute__((always_inline))
float m_wc_lake_effect(thread const float2& m_xz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_lake_field)
{
    bool _2182 = material.m_cloud_lake.x <= 0.0;
    bool _2190;
    if (!_2182)
    {
        _2190 = material.m_cloud_lake_rect.z <= 0.0;
    }
    else
    {
        _2190 = _2182;
    }
    if (_2190)
    {
        return 0.0;
    }
    float2 m_uv = (m_xz - material.m_cloud_lake_rect.xy) / float2(material.m_cloud_lake_rect.z);
    bool _2206 = m_uv.x <= 0.0;
    bool _2213;
    if (!_2206)
    {
        _2213 = m_uv.y <= 0.0;
    }
    else
    {
        _2213 = _2206;
    }
    bool _2220;
    if (!_2213)
    {
        _2220 = m_uv.x >= 1.0;
    }
    else
    {
        _2220 = _2213;
    }
    bool _2227;
    if (!_2220)
    {
        _2227 = m_uv.y >= 1.0;
    }
    else
    {
        _2227 = _2220;
    }
    if (_2227)
    {
        return 0.0;
    }
    float m_n = material.m_cloud_lake_rect.w;
    float2 m_st = fast::clamp((m_uv * m_n) - float2(0.5), float2(0.0), float2(m_n - 1.0));
    float2 m_i0 = floor(m_st);
    float2 m_f = m_st - m_i0;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w0 = (((float2(1.0) - (m_f * 3.0)) + (m_f2 * 3.0)) - m_f3) / float2(6.0);
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w2 = (((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g0 = m_w0 + m_w1;
    float2 m_g1 = m_w2 + m_w3;
    float2 m_c0 = (((m_i0 - float2(1.0)) + (m_w1 / m_g0)) + float2(0.5)) / float2(m_n);
    float2 m_c1 = (((m_i0 + float2(1.0)) + (m_w3 / m_g1)) + float2(0.5)) / float2(m_n);
    float2 m_v = ((((m_cloud_lake_field.sample(SAMPLER_LINEAR_CLAMP, m_c0, level(0.0)) * m_g0.x) + (m_cloud_lake_field.sample(SAMPLER_LINEAR_CLAMP, float2(m_c1.x, m_c0.y), level(0.0)) * m_g1.x)) * m_g0.y) + (((m_cloud_lake_field.sample(SAMPLER_LINEAR_CLAMP, float2(m_c0.x, m_c1.y), level(0.0)) * m_g0.x) + (m_cloud_lake_field.sample(SAMPLER_LINEAR_CLAMP, m_c1, level(0.0)) * m_g1.x)) * m_g1.y)).xy;
    float m_grow = material.m_cloud_lake.x * smoothstep(10.0, 50.0, m_v.x);
    if (m_grow <= 0.0)
    {
        return 0.0;
    }
    float m_along = dot(m_xz, material.m_cloud_lake_dir);
    float m_across = dot(m_xz, float2(-material.m_cloud_lake_dir.y, material.m_cloud_lake_dir.x));
    float m_lambda = fast::max(material.m_cloud_lake.z, 500.0);
    float2 param = float2(m_along / 20000.0, m_across / (2.0 * m_lambda));
    float m_rolls = 0.5 + (0.5 * cos(((6.283185482025146484375 * m_across) / m_lambda) + (6.0 * (m_wc_value_noise(param) - 0.5))));
    float m_band = smoothstep(0.699999988079071044921875, 0.9700000286102294921875, m_v.y);
    float2 param_1 = (m_xz / float2(6000.0)) + float2(17.299999237060546875, 5.099999904632568359375);
    float m_pattern = mix(m_band, m_rolls, material.m_cloud_lake.y) + (0.25 * (m_wc_value_noise(param_1) - 0.5));
    return m_grow * smoothstep(0.4000000059604644775390625, 0.800000011920928955078125, m_pattern);
}

static inline __attribute__((always_inline))
float2 m_wc_cover_type(thread const float2& m_xz, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field)
{
    float2 param = m_xz;
    float2 param_1;
    bool _2590 = m_wc_cover_map(param, param_1, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b);
    float2 m_nm = param_1;
    bool m_mapped = _2590;
    float m_cover = material.m_cloud_cover;
    float m_t = material.m_cloud_type;
    if (material.m_cloud_variation > 0.0)
    {
        float _2608;
        if (m_mapped)
        {
            _2608 = m_nm.x;
        }
        else
        {
            float2 param_2 = m_xz;
            _2608 = m_wc_cover_noise(param_2, material);
        }
        m_cover = fast::clamp(m_cover + ((((_2608 - 0.5) * 2.0) * material.m_cloud_variation) * fast::min(1.0, 2.5 * m_cover)), 0.0, 1.0);
    }
    float _2632;
    if (m_mapped)
    {
        _2632 = m_nm.y;
    }
    else
    {
        float2 param_3 = m_xz + float2(5311.0, 2719.0);
        float param_4 = material.m_cloud_shape_scale * 1.2999999523162841796875;
        _2632 = m_wc_cover_noise_at(param_3, param_4, material);
    }
    m_cover = fast::clamp(m_cover * mix(fast::clamp(1.0 + (4.0 * (_2632 - 0.5)), 0.1500000059604644775390625, 1.89999997615814208984375), 1.0, smoothstep(0.5, 0.85000002384185791015625, m_cover)), 0.0, 1.0);
    for (int m_i = 0; m_i < min(material.m_cloud_storm_count, 8); m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        float2 m_d = m_xz - m_s.xy;
        float m_x2 = dot(m_d, m_d) / (m_s.z * m_s.z);
        float m_wide = exp((-m_x2) / 2.5600001811981201171875) * m_s.w;
        m_cover = 1.0 - ((1.0 - m_cover) * (1.0 - m_wide));
        m_t = fast::max(m_t, material.m_cloud_storm_type[m_i].x * m_wide);
        if (material.m_cloud_storm_deep_count > 0)
        {
            int param_5 = m_i;
            float2 param_6 = m_xz;
            m_cover = fast::max(m_cover, (0.949999988079071044921875 * m_wc_shelf_drop(param_5, param_6, material)) / 450.0);
        }
    }
    float2 param_7 = m_xz;
    float m_lake = m_wc_lake_effect(param_7, SAMPLER_LINEAR_CLAMP, material, m_cloud_lake_field);
    if (m_lake > 0.0)
    {
        m_cover = 1.0 - ((1.0 - m_cover) * (1.0 - (0.800000011920928955078125 * m_lake)));
        m_t = fast::max(m_t, 0.75 * m_lake);
    }
    return float2(m_cover, m_t);
}

static inline __attribute__((always_inline))
float m_wc_effector(thread const float3& m_p, constant MaterialUniforms& material)
{
    float m_e = 0.0;
    for (int m_i = 0; m_i < min(material.m_cloud_effector_count, 8); m_i++)
    {
        float4 m_f = material.m_cloud_effectors[m_i];
        float m_d = distance(m_f.xyz, m_p);
        if (m_d < m_f.w)
        {
            m_e += (material.m_cloud_effector_strength[m_i].x * (1.0 - (m_d / m_f.w)));
        }
    }
    return fast::clamp(m_e, -1.0, 1.0);
}

static inline __attribute__((always_inline))
float m_wc_top_height(thread const float& m_t, constant MaterialUniforms& material)
{
    return (material.m_cloud_thickness * mix(0.25, 1.0, smoothstep(0.0, 0.699999988079071044921875, m_t))) * (1.0 + (4.0 * smoothstep(0.800000011920928955078125, 1.0, m_t)));
}

static inline __attribute__((always_inline))
float m_wc_storm_column(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float m_t = 0.0;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_deep_count, 8); m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        m_s.w *= material.m_cloud_storm_deep[m_i].x;
        float param = 1.0;
        float m_r = fast::max(m_s.z, ((0.300000011920928955078125 * m_wc_top_height(param, material)) * m_s.w) * mix(0.449999988079071044921875, 1.0, smoothstep(-10.0, 20.0, material.m_cloud_air[0u])));
        m_t = fast::max(m_t, m_s.w * (1.0 - smoothstep(5.0, 5.599999904632568359375, length((m_xz - m_s.xy) - (material.m_cloud_high_dir * (3.2000000476837158203125 * m_r))) / m_r)));
        m_t = fast::max(m_t, (0.949999988079071044921875 * m_s.w) * (1.0 - smoothstep(3.0, 3.400000095367431640625, length(m_xz - m_s.xy) / m_r)));
    }
    return m_t;
}

static inline __attribute__((always_inline))
float m_wc_base_at(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float m_b = material.m_cloud_base_height;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_count, 8); m_i++)
    {
        if (material.m_cloud_storm_base[m_i].x <= 0.0)
        {
            continue;
        }
        float4 m_s = material.m_cloud_storms[m_i];
        float2 m_d = m_xz - m_s.xy;
        m_b = mix(m_b, material.m_cloud_storm_base[m_i].x, smoothstep(0.004999999888241291046142578125, 0.100000001490116119384765625, exp(((-dot(m_d, m_d)) / (m_s.z * m_s.z)) / 2.5600001811981201171875)));
    }
    for (int m_i_1 = 0; m_i_1 < min(material.m_cloud_storm_deep_count, 8); m_i_1++)
    {
        int param = m_i_1;
        float2 param_1 = m_xz;
        m_b -= m_wc_shelf_drop(param, param_1, material);
    }
    return m_b;
}

static inline __attribute__((always_inline))
float m_wc_type_at(thread const float2& m_xz, thread const float& m_p_reach, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_lake_field)
{
    float m_t = material.m_cloud_type;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_count, 8); m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        float m_d = fast::max(length(m_xz - m_s.xy) - m_p_reach, 0.0);
        m_t = fast::max(m_t, (material.m_cloud_storm_type[m_i].x * exp(((-(m_d * m_d)) / (m_s.z * m_s.z)) / 2.5600001811981201171875)) * m_s.w);
    }
    float2 param = m_xz;
    float m_lake = m_wc_lake_effect(param, SAMPLER_LINEAR_CLAMP, material, m_cloud_lake_field);
    float _3330;
    if (m_lake > 0.0)
    {
        _3330 = fast::max(m_t, 0.75 * m_lake);
    }
    else
    {
        _3330 = m_t;
    }
    return _3330;
}

static inline __attribute__((always_inline))
float2 m_wc_base_range(thread const float2& m_xz, thread const float& m_p_base, thread const float& m_p_reach, constant MaterialUniforms& material)
{
    float2 m_r = float2(fast::min(m_p_base, material.m_cloud_base_height), fast::max(m_p_base, material.m_cloud_base_height));
    for (int m_i = 0; m_i < min(material.m_cloud_storm_count, 8); m_i++)
    {
        if (material.m_cloud_storm_base[m_i].x <= 0.0)
        {
            continue;
        }
        float4 m_s = material.m_cloud_storms[m_i];
        if ((length(m_xz - m_s.xy) - m_p_reach) < (3.7000000476837158203125 * m_s.z))
        {
            m_r = float2(fast::min(m_r.x, material.m_cloud_storm_base[m_i].x), fast::max(m_r.y, material.m_cloud_storm_base[m_i].x));
        }
    }
    return m_r;
}

static inline __attribute__((always_inline))
float m_wc_even_mix(thread const float& m_a, thread const float& m_b, thread const float& m_w)
{
    float m_x = ((1.0 - m_w) * m_a) + (m_w * m_b);
    float m_lo = fast::min(m_w, 1.0 - m_w);
    float m_hi = fast::max(m_w, 1.0 - m_w);
    if (m_lo < 9.9999997473787516355514526367188e-05)
    {
        return m_x;
    }
    if (m_x < m_lo)
    {
        return (m_x * m_x) / ((2.0 * m_lo) * m_hi);
    }
    if (m_x > m_hi)
    {
        return 1.0 - (((1.0 - m_x) * (1.0 - m_x)) / ((2.0 * m_lo) * m_hi));
    }
    return (m_x - (0.5 * m_lo)) / m_hi;
}

static inline __attribute__((always_inline))
float m_wc_shape(thread const float3& m_p, thread const float& m_p_step, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape)
{
    float2 param = m_p.xz;
    float2 m_xz = (m_wc_stretch(param, material) - material.m_cloud_drift) / float2(material.m_cloud_shape_scale);
    float m_y = (m_p.y * 0.699999988079071044921875) / material.m_cloud_shape_scale;
    float2 param_1 = m_xz;
    float2 m_a = m_wc_rotate(param_1);
    float2 param_2 = m_xz;
    float2 param_3 = m_wc_rotate(param_2);
    float2 m_b = (m_wc_rotate(param_3) * 0.61803400516510009765625) + float2(0.37000000476837158203125, 0.709999978542327880859375);
    float m_lod = log2(m_p_step / (material.m_cloud_shape_scale / 128.0));
    float m_na = m_cloud_shape.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_a.x, m_y, m_a.y), level(fast::max(m_lod, 0.0))).x;
    float m_nb = m_cloud_shape.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_b.x + material.m_cloud_churn[0u], (m_y * 0.61803400516510009765625) + 0.5299999713897705078125, m_b.y + material.m_cloud_churn[1u]), level(fast::max(m_lod + (-0.69424188137054443359375), 0.0))).x;
    float m_s = m_na + m_nb;
    float _4635;
    if (m_s < 1.0)
    {
        _4635 = (0.5 * m_s) * m_s;
    }
    else
    {
        _4635 = 1.0 - ((0.5 * (2.0 - m_s)) * (2.0 - m_s));
    }
    float m_n = _4635;
    if (material.m_cloud_size_mix <= 0.0)
    {
        return m_n;
    }
    float2 param_4 = float2(-m_xz.y, m_xz.x);
    float2 m_c = (m_wc_rotate(param_4) * 0.38196599483489990234375) + float2(0.189999997615814208984375, 0.829999983310699462890625);
    float m_nc = m_cloud_shape.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_c.x - material.m_cloud_churn[1u], (m_y * 0.38196599483489990234375) + 0.2899999916553497314453125, m_c.y + material.m_cloud_churn[0u]), level(fast::max(m_lod + (-1.38848388195037841796875), 0.0))).x;
    float2 param_5 = (m_xz * 0.310000002384185791015625) + float2(41.299999237060546875, 17.8999996185302734375);
    float m_w = (material.m_cloud_size_mix * 0.75) * smoothstep(0.25, 0.75, m_wc_value_noise(param_5));
    float param_6 = m_n;
    float param_7 = m_nc;
    float param_8 = m_w;
    return m_wc_even_mix(param_6, param_7, param_8);
}

static inline __attribute__((always_inline))
int m_wc_cell_mask(thread const float2& m_q, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cell_mask)
{
    if (material.m_cloud_cell_mask_info.w < 0.5)
    {
        return 511;
    }
    float2 m_m = (m_q - material.m_cloud_cell_mask_info.xy) / float2(material.m_cloud_cell_mask_info.z);
    bool _2986 = any(m_m < float2(0.0));
    bool _2994;
    if (!_2986)
    {
        _2994 = any(m_m >= float2(1.0));
    }
    else
    {
        _2994 = _2986;
    }
    if (_2994)
    {
        return 511;
    }
    float4 m_t = m_cloud_cell_mask.read(uint2(int2(m_m * float2(int2(m_cloud_cell_mask.get_width(), m_cloud_cell_mask.get_height())))), 0);
    bool _3023 = abs((m_t.y - mod(material.m_cloud_cell_mask_info.x, 512.0)) - 1.0) > 0.25;
    bool _3036;
    if (!_3023)
    {
        _3036 = abs((m_t.z - mod(material.m_cloud_cell_mask_info.y, 512.0)) - 1.0) > 0.25;
    }
    else
    {
        _3036 = _3023;
    }
    if (_3036)
    {
        return 511;
    }
    return int(m_t.x + 0.5);
}

static inline __attribute__((always_inline))
bool m_wc_cell_table_at(thread const int& m_cx, thread const int& m_cz, thread int2& m_r_t, constant MaterialUniforms& material)
{
    m_r_t = int2(0);
    bool _3189 = !(material.m_cloud_cell_table_on != 0u);
    bool _3197;
    if (!_3189)
    {
        _3197 = material.m_cloud_cell_table_info.z < 0.5;
    }
    else
    {
        _3197 = _3189;
    }
    bool _3206;
    if (!_3197)
    {
        _3206 = material.m_cloud_cell_table_info.w != material.m_cloud_evolve;
    }
    else
    {
        _3206 = _3197;
    }
    if (_3206)
    {
        return false;
    }
    int2 m_m = int2(m_cx, m_cz) - int2(material.m_cloud_cell_table_info.xy);
    int m_n = int(material.m_cloud_cell_table_info.z);
    bool _3225 = m_m.x < 0;
    bool _3232;
    if (!_3225)
    {
        _3232 = m_m.y < 0;
    }
    else
    {
        _3232 = _3225;
    }
    bool _3240;
    if (!_3232)
    {
        _3240 = m_m.x >= m_n;
    }
    else
    {
        _3240 = _3232;
    }
    bool _3248;
    if (!_3240)
    {
        _3248 = m_m.y >= m_n;
    }
    else
    {
        _3248 = _3240;
    }
    if (_3248)
    {
        return false;
    }
    m_r_t = int2(m_m.x * 7, m_m.y);
    return true;
}

static inline __attribute__((always_inline))
void m_wc_cell_draw(thread const int& m_cx, thread const int& m_cz, thread const float& m_p_evolve, thread float& m_r_age, thread int& m_r_sx, thread int& m_r_sz)
{
    m_r_age = 0.5;
    m_r_sx = m_cx;
    m_r_sz = m_cz;
    if (m_p_evolve >= 0.0)
    {
        int param = m_cx + 911;
        int param_1 = m_cz - 37;
        int param_2 = m_cx - 511;
        int param_3 = m_cz + 263;
        float m_ph = (m_p_evolve * mix(0.800000011920928955078125, 1.25, m_wc_hash2(param, param_1))) + m_wc_hash2(param_2, param_3);
        float m_kc = floor(m_ph);
        m_r_age = m_ph - m_kc;
        m_r_sx = m_cx + (7349 * int(m_kc));
        m_r_sz = m_cz - (3203 * int(m_kc));
    }
}

static inline __attribute__((always_inline))
void m_wc_cell_params(thread const int& m_cx, thread const int& m_cz, thread const float& m_p_evolve, thread float4& m_r_a, thread float3& m_r_b, thread float2& m_r_l, thread int& m_r_sx, thread int& m_r_sz)
{
    int param = m_cx;
    int param_1 = m_cz;
    float param_2 = m_p_evolve;
    float param_3;
    int param_4;
    int param_5;
    m_wc_cell_draw(param, param_1, param_2, param_3, param_4, param_5);
    float m_age = param_3;
    m_r_sx = param_4;
    m_r_sz = param_5;
    int m_sx = m_r_sx;
    int m_sz = m_r_sz;
    int param_6 = m_sx;
    int param_7 = m_sz + 3571;
    int param_8 = m_sx - 2713;
    int param_9 = m_sz;
    int param_10 = m_sx + 1237;
    int param_11 = m_sz + 9109;
    int param_12 = m_sx + 7919;
    int param_13 = m_sz - 4241;
    m_r_a = float4(0.1500000059604644775390625 + (0.699999988079071044921875 * m_wc_hash2(param_6, param_7)), 0.1500000059604644775390625 + (0.699999988079071044921875 * m_wc_hash2(param_8, param_9)), powr(m_wc_hash2(param_10, param_11), 1.7999999523162841796875), m_wc_hash2(param_12, param_13));
    int param_14 = m_sx + 5;
    int param_15 = m_sz + 11;
    int param_16 = m_sx + 71;
    int param_17 = m_sz - 19;
    m_r_b = float3(m_age, m_wc_hash2(param_14, param_15), m_wc_hash2(param_16, param_17));
    int param_18 = m_sx + 17;
    int param_19 = m_sz + 29;
    int param_20 = m_sx + 43;
    int param_21 = m_sz + 71;
    m_r_l = float2(m_wc_hash2(param_18, param_19), m_wc_hash2(param_20, param_21));
}

static inline __attribute__((always_inline))
float4 m_wc_cell_bump(thread const int& m_sx, thread const int& m_sz, thread const int& m_b)
{
    int param = m_sx + (31 * m_b);
    int param_1 = m_sz + 577;
    float m_a = 6.283185482025146484375 * m_wc_hash2(param, param_1);
    int param_2 = m_sx - (97 * m_b);
    int param_3 = m_sz + 1499;
    float m_off = 0.300000011920928955078125 * m_wc_hash2(param_2, param_3);
    int param_4 = m_sx + (401 * m_b);
    int param_5 = m_sz - 733;
    int param_6 = m_sx - (61 * m_b);
    int param_7 = m_sz - 3331;
    return float4(cos(m_a) * m_off, sin(m_a) * m_off, 0.449999988079071044921875 + (0.1500000059604644775390625 * m_wc_hash2(param_4, param_5)), mix(0.5, 0.75, m_wc_hash2(param_6, param_7)));
}

static inline __attribute__((always_inline))
float m_wc_cells(thread const float3& m_p, thread const float& m_b0, thread const float2& m_ct, thread const float& m_p_warp, thread float& m_r_hh, thread float4& m_r_local, thread float& m_r_decay, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table)
{
    m_r_hh = 0.0;
    m_r_decay = 0.0;
    m_r_local = float4(0.0, 0.0, 0.0, 1.0);
    float2 param = m_p.xz;
    float2 m_q = (m_wc_stretch(param, material) - material.m_cloud_drift) / float2(material.m_cloud_cell_size);
    int2 m_g = int2(floor(m_q));
    float param_1 = m_ct.y;
    float m_top = m_wc_top_height(param_1, material);
    float m_present = m_ct.x * ((material.m_cloud_evolve >= 0.0) ? 2.900000095367431640625 : 2.2000000476837158203125);
    float m_grow = mix(1.0, 1.2999999523162841796875, smoothstep(0.300000011920928955078125, 0.699999988079071044921875, m_ct.x));
    bool _3383 = material.m_cloud_storm_count > 0;
    bool _3390;
    if (!_3383)
    {
        _3390 = material.m_cloud_lake.x > 0.0;
    }
    else
    {
        _3390 = _3383;
    }
    bool m_varied = _3390;
    float m_best = 0.0;
    float2 param_2 = m_q;
    int m_reach = m_wc_cell_mask(param_2, SAMPLER_NEAREST_CLAMP, material, m_cloud_cell_mask);
    if (m_reach == 0)
    {
        return 0.0;
    }
    int2 param_5;
    float4 m_ca;
    float3 m_cb3;
    float2 m_cl;
    float4 param_9;
    float3 param_10;
    float2 param_11;
    int param_12;
    int param_13;
    float _3614;
    float2 _3691;
    float _3711;
    float _3730;
    float _3806;
    float4 _3890;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            if ((m_reach & (1 << ((((m_j + 1) * 3) + m_i) + 1))) == 0)
            {
                continue;
            }
            float2 m_fq = (m_q - float2(m_g)) - float2(float(m_i), float(m_j));
            float2 m_dbox = fast::max(fast::max(float2(0.1500000059604644775390625) - m_fq, m_fq - float2(0.85000002384185791015625)), float2(0.0));
            bool _3455 = material.m_cloud_cell_prune != 0u;
            bool _3463;
            if (_3455)
            {
                _3463 = dot(m_dbox, m_dbox) >= 0.902499973773956298828125;
            }
            else
            {
                _3463 = _3455;
            }
            if (_3463)
            {
                continue;
            }
            int m_cx = m_g.x + m_i;
            int m_cz = m_g.y + m_j;
            int param_3 = m_cx;
            int param_4 = m_cz;
            bool _3484 = m_wc_cell_table_at(param_3, param_4, param_5, material);
            int2 m_tt = param_5;
            bool m_tab = _3484;
            int m_sx = 0;
            int m_sz = 0;
            if (m_tab)
            {
                m_ca = m_cloud_cell_table.read(uint2(m_tt), 0);
                m_cb3 = m_cloud_cell_table.read(uint2((m_tt + int2(1, 0))), 0).xyz;
                m_cl = m_cloud_cell_table.read(uint2((m_tt + int2(2, 0))), 0).xy;
            }
            else
            {
                int param_6 = m_cx;
                int param_7 = m_cz;
                float param_8 = material.m_cloud_evolve;
                m_wc_cell_params(param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13);
                m_ca = param_9;
                m_cb3 = param_10;
                m_cl = param_11;
                m_sx = param_12;
                m_sz = param_13;
            }
            float m_age = m_cb3.x;
            float m_draw = m_ca.w;
            float2 m_centre = float2(float(m_cx), float(m_cz)) + m_ca.xy;
            float m_size = m_ca.z;
            float m_r_max = fast::min((0.20000000298023223876953125 + (0.550000011920928955078125 * m_size)) * m_grow, 0.949999988079071044921875) * mix(0.699999988079071044921875, 1.0, smoothstep(0.0, 0.20000000298023223876953125, m_age));
            float m_dq_c = length(m_q - m_centre);
            if (m_dq_c >= m_r_max)
            {
                continue;
            }
            float m_pres = m_present;
            float m_lowc = 1.0 - smoothstep(0.20000000298023223876953125, 0.300000011920928955078125, m_ct.x);
            bool _3588 = m_lowc > 0.0;
            bool _3595;
            if (_3588)
            {
                _3595 = m_present > (m_draw - 0.1500000059604644775390625);
            }
            else
            {
                _3595 = _3588;
            }
            if (_3595)
            {
                float2 m_cc = ((float2(float(m_cx), float(m_cz)) + float2(0.5)) * material.m_cloud_cell_size) + material.m_cloud_drift;
                if (m_tab)
                {
                    _3614 = m_cloud_cell_table.read(uint2((m_tt + int2(2, 0))), 0).z;
                }
                else
                {
                    float2 param_14 = m_cc;
                    _3614 = m_wc_cover_type(param_14, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field).x;
                }
                float m_cov_c = _3614;
                m_pres = mix(m_present, m_cov_c * ((material.m_cloud_evolve >= 0.0) ? 2.900000095367431640625 : 2.2000000476837158203125), m_lowc);
            }
            float m_keep = fast::clamp((m_pres - m_draw) * 4.0, 0.0, 1.0);
            if (m_keep <= 0.0)
            {
                continue;
            }
            float m_r = m_r_max * mix(0.60000002384185791015625, 1.0, m_keep);
            float m_u = m_dq_c / m_r;
            if (m_u >= 1.0)
            {
                continue;
            }
            float m_ty = m_ct.y;
            float m_top_c = m_top;
            float m_bc = m_b0;
            if (m_varied)
            {
                float2 m_cc_1 = ((float2(float(m_cx), float(m_cz)) + float2(0.5)) * material.m_cloud_cell_size) + material.m_cloud_drift;
                if (m_tab)
                {
                    _3691 = m_cloud_cell_table.read(uint2((m_tt + int2(3, 0))), 0).xy;
                }
                else
                {
                    float2 param_15 = m_cc_1;
                    float param_16 = 0.0;
                    if (material.m_cloud_storm_count > 0)
                    {
                        float2 param_17 = m_cc_1;
                        _3711 = m_wc_base_at(param_17, material);
                    }
                    else
                    {
                        _3711 = m_b0;
                    }
                    _3691 = float2(m_wc_type_at(param_15, param_16, SAMPLER_LINEAR_CLAMP, material, m_cloud_lake_field), _3711);
                }
                float2 m_tb = _3691;
                m_ty = m_tb.x;
                float param_18 = m_ty;
                m_top_c = m_wc_top_height(param_18, material);
                if (material.m_cloud_storm_count > 0)
                {
                    _3730 = m_tb.y;
                }
                else
                {
                    _3730 = m_b0;
                }
                m_bc = _3730;
            }
            float m_hgt = fast::min(m_top_c, ((((mix(0.300000011920928955078125, 1.0, smoothstep(0.0, 0.300000011920928955078125, m_age)) * 2.0) * m_r) * material.m_cloud_cell_size) * mix(0.300000011920928955078125, 1.10000002384185791015625, smoothstep(0.20000000298023223876953125, 0.89999997615814208984375, m_ty))) * mix(0.75, 1.25, m_cb3.y));
            float m_sag = ((fast::min(0.0500000007450580596923828125 * m_hgt, 40.0) * mix(0.4000000059604644775390625, 1.0, m_cb3.z)) * (1.0 - (m_u * m_u))) / m_hgt;
            float m_hh = (((m_p.y - m_bc) / m_hgt) / (1.0 + m_sag)) + (m_sag / (1.0 + m_sag));
            if ((m_hh <= 0.0) || (m_hh >= 1.0))
            {
                continue;
            }
            float m_k = (m_hh - 0.449999988079071044921875) / 0.550000011920928955078125;
            if (m_hh < 0.449999988079071044921875)
            {
                _3806 = 1.0;
            }
            else
            {
                _3806 = sqrt(fast::max(1.0 - (m_k * m_k), 0.0));
            }
            float m_rr = _3806;
            m_rr *= mix(0.85000002384185791015625, 1.0, smoothstep(0.0, 0.119999997317790985107421875, m_hh));
            float m_env = (m_rr - (m_u * m_p_warp)) / 0.60000002384185791015625;
            float m_decay = smoothstep(0.75, 1.0, m_age);
            float m_born = smoothstep(0.0, 0.07999999821186065673828125, m_age);
            float m_base_soft = smoothstep(0.0, 0.070000000298023223876953125, m_hh);
            bool m_bumps = true;
            if (material.m_cloud_cell_bound != 0u)
            {
                float m_env_max = fast::clamp(((fast::max(m_env, 1.66666662693023681640625) * m_born) - (1.2000000476837158203125 * m_decay)) * m_keep, 0.0, 1.0) * m_base_soft;
                if (m_env_max <= m_best)
                {
                    continue;
                }
                m_bumps = (((m_env * m_born) - (1.2000000476837158203125 * m_decay)) * m_keep) < 1.0;
            }
            for (int m_b = 0; m_bumps && (m_b < 3); m_b++)
            {
                if (m_tab)
                {
                    _3890 = m_cloud_cell_table.read(uint2((m_tt + int2(4 + m_b, 0))), 0);
                }
                else
                {
                    int param_19 = m_sx;
                    int param_20 = m_sz;
                    int param_21 = m_b;
                    _3890 = m_wc_cell_bump(param_19, param_20, param_21);
                }
                float4 m_bm = _3890;
                float2 m_cb = m_centre + (m_bm.xy * m_r);
                float m_rb = m_r * m_bm.z;
                float m_yb = m_bm.w;
                float m_vb = ((0.300000011920928955078125 * m_rb) / m_r) + 0.100000001490116119384765625;
                float2 m_dq = (m_q - m_cb) / float2(m_rb);
                float m_dy = (m_hh - m_yb) / m_vb;
                float m_d = sqrt(dot(m_dq, m_dq) + (m_dy * m_dy));
                m_env = fast::max(m_env, (1.0 - (m_d * m_p_warp)) / 0.60000002384185791015625);
            }
            m_env = fast::clamp(((m_env * m_born) - (1.2000000476837158203125 * m_decay)) * m_keep, 0.0, 1.0) * m_base_soft;
            if (m_env > m_best)
            {
                m_r_decay = m_decay;
                m_best = m_env;
                m_r_hh = m_hh;
                m_r_local = float4(float3((m_q - m_centre).x / m_r, (m_p.y - m_bc) / (m_r * material.m_cloud_cell_size), (m_q - m_centre).y / m_r) + (float3(m_cl.x, 0.0, m_cl.y) * 7.0), m_r * material.m_cloud_cell_size);
            }
        }
    }
    return m_best;
}

static inline __attribute__((always_inline))
float m_wc_scud(thread const float3& m_p, thread const float& m_p_b0, thread const float2& m_ct, thread const float& m_p_step, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape)
{
    float m_dz = m_p_b0 - m_p.y;
    if (((material.m_cloud_scud <= 0.0) || (m_dz <= 20.0)) || (m_dz >= 450.0))
    {
        return 0.0;
    }
    float3 param = float3(((m_p.xz - material.m_cloud_drift) * 8.0) + material.m_cloud_drift, 8.0 * m_p.y).xzy;
    float param_1 = m_p_step * 8.0;
    float m_fn = m_wc_shape(param, param_1, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape);
    float m_v = smoothstep(20.0, 120.0, m_dz + (100.0 * (m_fn - 0.5))) * (1.0 - smoothstep(150.0, 450.0, m_dz + (200.0 * (m_fn - 0.5))));
    if ((m_fn <= 0.449999988079071044921875) || (m_v <= 0.0))
    {
        return 0.0;
    }
    float m_under = smoothstep(0.60000002384185791015625, 0.89999997615814208984375, m_ct.x);
    if (m_under < 1.0)
    {
        float3 param_2 = float3(m_p.x, m_p_b0 + 60.0, m_p.z);
        float param_3 = m_p_b0;
        float2 param_4 = m_ct;
        float param_5 = 1.0;
        float param_6;
        float4 param_7;
        float param_8;
        float _4817 = m_wc_cells(param_2, param_3, param_4, param_5, param_6, param_7, param_8, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table);
        float m_hc = param_6;
        float4 m_loc = param_7;
        float m_decay = param_8;
        m_under = fast::max(smoothstep(0.0, 0.60000002384185791015625, _4817), m_under);
    }
    float _4826;
    if (m_under > 0.0)
    {
        _4826 = ((0.5 * material.m_cloud_scud) * m_v) * smoothstep(0.449999988079071044921875, 0.800000011920928955078125, m_fn - (0.20000000298023223876953125 * (1.0 - m_under)));
    }
    else
    {
        _4826 = 0.0;
    }
    return _4826;
}

static inline __attribute__((always_inline))
float3 m_wc_detail_at(thread const float3& m_p, thread const float& m_p_h, thread const float& m_p_soft, thread const float& m_p_lod, thread float2& m_r_warp, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float2 param = m_p.xz;
    float2 param_1 = m_wc_stretch(param, material) - material.m_cloud_drift;
    float2 m_sxz = m_wc_rotate(param_1);
    float3 m_qd = ((float3(m_sxz.x, m_p.y, m_sxz.y) / float3(material.m_cloud_shape_scale)) * 8.0) - float3(0.0, material.m_cloud_churn[2u], 0.0);
    m_r_warp = float2(m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_qd * 0.25) + float3(0.310000002384185791015625, 0.17000000178813934326171875, 0.730000019073486328125)), level(m_p_lod)).z, m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_qd * 0.25) + float3(0.589999973773956298828125, 0.4099999964237213134765625, 0.10999999940395355224609375)), level(m_p_lod)).z) - float2(0.5);
    return m_qd + ((float3(m_r_warp.x, 0.25 * (m_r_warp.x + m_r_warp.y), m_r_warp.y) * mix(1.2000000476837158203125, 0.60000002384185791015625, fast::clamp(m_p_h * 2.0, 0.0, 1.0))) * mix(1.0, material.m_cloud_cumulus_warp, m_p_soft));
}

static inline __attribute__((always_inline))
float m_wc_rag_extinction(thread const float3& m_p, thread const float2& m_ct, thread const float& m_p_scud, thread const float& m_p_h, thread const bool& m_p_detail, thread const float& m_p_step, thread float& m_r_profile, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    float m_shape = m_p_scud;
    m_r_profile = m_shape;
    if (m_p_detail)
    {
        float m_cu = smoothstep(0.20000000298023223876953125, 0.800000011920928955078125, m_ct.y);
        float m_texel = material.m_cloud_shape_scale / 128.0;
        float3 param = m_p;
        float param_1 = m_p_h;
        float param_2 = m_cu;
        float param_3 = fast::max(log2(m_p_step / m_texel), 0.0);
        float2 param_4;
        float3 _4241 = m_wc_detail_at(param, param_1, param_2, param_3, param_4, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
        float2 m_warp = param_4;
        float3 m_qd = _4241;
        float4 m_dn = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_qd, level(fast::max(log2(m_p_step / (m_texel * 0.125)), 0.0)));
        float m_wispy = mix(m_dn.y, m_dn.x, m_r_profile);
        float m_billowy = 1.0 - mix(m_dn.z, m_dn.w, powr(m_r_profile, 0.25));
        float m_billow = fast::clamp((m_p_h * 4.0) + (0.3499999940395355224609375 * m_cu), 0.0, 1.0) * mix(0.60000002384185791015625, 1.0, m_cu);
        float m_e = material.m_cloud_detail_strength * mix(0.449999988079071044921875 * m_wispy, 0.4000000059604644775390625 * m_billowy, m_billow);
        m_shape = fast::clamp((m_shape - m_e) / (1.0 - m_e), 0.0, 1.0);
        m_shape = powr(m_shape, mix(material.m_cloud_edge_sharpness, 1.0, m_r_profile));
    }
    return ((m_shape * mix(0.4000000059604644775390625, 1.0, m_ct.x)) * mix(0.039999999105930328369140625, 0.100000001490116119384765625, m_ct.y)) * material.m_cloud_density;
}

static inline __attribute__((always_inline))
float m_wc_storm_tower(thread const float2& m_d, thread const float& m_y, thread const float& m_r, thread const float& m_h, thread const float& m_n, thread const int& m_seed, thread float& m_r_shell, constant MaterialUniforms& material)
{
    float m_hh = m_y / m_h;
    float m_jitter = 0.1500000059604644775390625 * (m_n - 0.449999988079071044921875);
    float _5008;
    if (dot(m_d, m_d) > 1.0)
    {
        _5008 = precise::atan2(m_d.y, m_d.x);
    }
    else
    {
        _5008 = 0.0;
    }
    float m_th0 = _5008;
    float m_sd = float(m_seed) * 2.2999999523162841796875;
    float m_lump = ((0.14000000059604644775390625 * sin(((3.0 * m_th0) + (4.0 * m_hh)) + m_sd)) + (0.0900000035762786865234375 * sin(((5.0 * m_th0) - (7.0 * m_hh)) + (1.7000000476837158203125 * m_sd)))) + (0.0599999986588954925537109375 * sin(((2.0 * m_th0) + (11.0 * m_hh)) - m_sd));
    float m_rc = (mix(0.949999988079071044921875, 0.680000007152557373046875, smoothstep(0.0500000007450580596923828125, 1.0, m_hh)) * (1.0 + m_lump)) * sqrt(1.0 - (0.85000002384185791015625 * smoothstep(0.64999997615814208984375, 1.0, m_hh)));
    float m_sh = material.m_cloud_storm_shell / (m_r * m_rc);
    float m_x0 = (length(m_d) / (m_r * m_rc)) - m_jitter;
    float m_c0 = fast::max(1.0 - ((0.4900000095367431640625 * m_x0) * m_x0), 0.0);
    float m_f = m_c0 * m_c0;
    m_r_shell = 1.0 - smoothstep(0.89999997615814208984375, 1.0 + m_sh, m_x0);
    float _5121;
    float _5135;
    float _5226;
    for (int m_k = 0; m_k < 17; m_k++)
    {
        int m_ks = (m_seed * 17) + m_k;
        if (m_k < 16)
        {
            _5121 = 0.0599999986588954925537109375 + (0.05200000107288360595703125 * float(m_k));
        }
        else
        {
            _5121 = 0.86000001430511474609375;
        }
        float m_hk = _5121;
        if (m_k < 16)
        {
            int param = m_ks;
            int param_1 = 3301;
            _5135 = (0.2599999904632568359375 + (0.1599999964237213134765625 * m_wc_hash2(param, param_1))) * mix(1.0, 0.75, m_hk);
        }
        else
        {
            _5135 = 0.4199999868869781494140625;
        }
        float m_rk = _5135;
        m_rk = fast::min(m_rk, ((0.9900000095367431640625 - m_hk) * m_h) / m_r);
        if (((abs(m_y - (m_hk * m_h)) / (m_r * m_rk)) - m_jitter) >= fast::max(1.42999994754791259765625, 1.0 + (material.m_cloud_storm_shell / (m_r * m_rk))))
        {
            continue;
        }
        int param_2 = m_ks;
        int param_3 = 7919;
        float m_th = 6.283185482025146484375 * m_wc_hash2(param_2, param_3);
        float m_lk = ((0.14000000059604644775390625 * sin(((3.0 * m_th) + (4.0 * m_hk)) + m_sd)) + (0.0900000035762786865234375 * sin(((5.0 * m_th) - (7.0 * m_hk)) + (1.7000000476837158203125 * m_sd)))) + (0.0599999986588954925537109375 * sin(((2.0 * m_th) + (11.0 * m_hk)) - m_sd));
        if (m_k < 16)
        {
            int param_4 = m_ks;
            int param_5 = 104729;
            _5226 = (mix(0.949999988079071044921875, 0.680000007152557373046875, smoothstep(0.0500000007450580596923828125, 1.0, m_hk)) * (1.0 + m_lk)) * (0.7200000286102294921875 + (0.20000000298023223876953125 * m_wc_hash2(param_4, param_5)));
        }
        else
        {
            _5226 = 0.100000001490116119384765625;
        }
        float m_o = _5226;
        float3 m_q = float3((m_d.x / m_r) - (m_o * cos(m_th)), (m_y - (m_hk * m_h)) / m_r, (m_d.y / m_r) - (m_o * sin(m_th)));
        float m_xk = (length(m_q) / m_rk) - m_jitter;
        float m_ck = fast::max(1.0 - ((0.4900000095367431640625 * m_xk) * m_xk), 0.0);
        m_f += (m_ck * m_ck);
        m_r_shell = fast::max(m_r_shell, 1.0 - smoothstep(0.87999999523162841796875, 1.0 + (material.m_cloud_storm_shell / (m_r * m_rk)), m_xk));
    }
    return smoothstep(0.180000007152557373046875, 0.319999992847442626953125, m_f);
}

static inline __attribute__((always_inline))
float2 m_wc_storm_flank_dir(constant MaterialUniforms& material)
{
    float2 m_m = material.m_cloud_storm_dir;
    return fast::normalize((m_m * (-0.550000011920928955078125)) + float2(-m_m.y, m_m.x));
}

static inline __attribute__((always_inline))
float m_wc_mammatus_depth(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float2 m_q = (m_xz - material.m_cloud_high_drift) / float2(1600.0);
    int2 m_g = int2(floor(m_q));
    float m_dep = 0.0;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            int2 m_c = m_g + int2(m_i, m_j);
            int param = m_c.x + 811;
            int param_1 = m_c.y - 3373;
            int param_2 = m_c.x - 2939;
            int param_3 = m_c.y + 617;
            float2 m_cp = float2(m_c) + float2(m_wc_hash2(param, param_1), m_wc_hash2(param_2, param_3));
            int param_4 = m_c.x + 4127;
            int param_5 = m_c.y + 9133;
            float m_h = m_wc_hash2(param_4, param_5);
            int param_6 = m_c.x - 6143;
            int param_7 = m_c.y + 2207;
            float m_h2 = m_wc_hash2(param_6, param_7);
            if (m_h2 < 0.20000000298023223876953125)
            {
                continue;
            }
            float m_r = length(m_q - m_cp) / (0.449999988079071044921875 + (0.4000000059604644775390625 * m_h));
            float m_bell = fast::max(1.0 - (m_r * m_r), 0.0);
            m_dep = fast::max(m_dep, ((0.25 + (0.75 * m_h2)) * m_bell) * sqrt(m_bell));
        }
    }
    float2 param_8 = (m_q * 0.2700000107288360595703125) + float2(17.299999237060546875, 5.099999904632568359375);
    return (900.0 * m_dep) * smoothstep(0.300000011920928955078125, 0.64999997615814208984375, m_wc_value_noise(param_8));
}

static inline __attribute__((always_inline))
float m_wc_storm_body(thread const float3& m_p, thread const float& m_b, thread const float& m_n, thread const float& m_p_step, thread float& m_r_near, thread float& m_r_thin, thread float& m_r_shell, constant MaterialUniforms& material)
{
    float m_best = 0.0;
    m_r_near = 0.0;
    m_r_thin = 1.0;
    m_r_shell = 0.0;
    float2 m_dir = material.m_cloud_high_dir;
    float param_7;
    float param_14;
    float _5647;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_deep_count, 8); m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        m_s.w *= material.m_cloud_storm_deep[m_i].x;
        if (m_s.w <= 0.00999999977648258209228515625)
        {
            continue;
        }
        float m_cold = mix(0.449999988079071044921875, 1.0, smoothstep(-10.0, 20.0, material.m_cloud_air[0u]));
        float param = 1.0;
        float m_hgt = (m_wc_top_height(param, material) * m_s.w) * m_cold;
        float m_r = fast::max(m_s.z, 0.300000011920928955078125 * m_hgt);
        float2 m_d = m_p.xz - m_s.xy;
        float m_a = dot(m_d, m_dir) / m_r;
        float m_c = ((m_d.x * (-m_dir.y)) + (m_d.y * m_dir.x)) / m_r;
        float m_hh = (m_p.y - m_b) / m_hgt;
        float m_ax = length(m_d - (m_dir * (((m_r * 0.300000011920928955078125) * m_hh) * m_hh))) / m_r;
        m_r_near = fast::max(m_r_near, (1.0 - smoothstep(2.599999904632568359375, 3.7999999523162841796875, m_ax)) * m_s.w);
        float m_e = 0.0;
        float m_k = 1.0;
        if (((m_hh > 0.0) && (m_hh < 1.0)) && (m_ax < 2.400000095367431640625))
        {
            float2 param_1 = m_d - (m_dir * (((m_r * 0.300000011920928955078125) * m_hh) * m_hh));
            float param_2 = m_p.y - m_b;
            float param_3 = m_r;
            float param_4 = m_hgt;
            float param_5 = m_n;
            int param_6 = m_i;
            float _5466 = m_wc_storm_tower(param_1, param_2, param_3, param_4, param_5, param_6, param_7, material);
            float m_shell_i = param_7;
            m_e = _5466;
            m_r_shell = fast::max(m_r_shell, ((m_shell_i * m_s.w) * smoothstep(0.0, 0.02999999932944774627685546875, m_hh)) * (1.0 - smoothstep(0.89999997615814208984375, 1.0, m_hh)));
        }
        for (int m_j = 0; m_j < 3; m_j++)
        {
            float m_fj = float(m_j);
            float m_hj = m_hgt * (0.550000011920928955078125 - (0.1500000059604644775390625 * m_fj));
            float m_rj = m_r * (0.4199999868869781494140625 - (0.07500000298023223876953125 * m_fj));
            float2 m_dj = m_d - (m_wc_storm_flank_dir(material) * (m_r * (1.14999997615814208984375 + (0.699999988079071044921875 * m_fj))));
            float m_reach_j = (1.89999997615814208984375 * m_rj) + material.m_cloud_storm_shell;
            bool _5526 = m_p.y > m_b;
            bool _5535;
            if (_5526)
            {
                _5535 = m_p.y < (m_b + m_hj);
            }
            else
            {
                _5535 = _5526;
            }
            bool _5545;
            if (_5535)
            {
                _5545 = dot(m_dj, m_dj) < (m_reach_j * m_reach_j);
            }
            else
            {
                _5545 = _5535;
            }
            if (_5545)
            {
                float2 param_8 = m_dj;
                float param_9 = m_p.y - m_b;
                float param_10 = m_rj;
                float param_11 = m_hj;
                float param_12 = m_n;
                int param_13 = (8 + (3 * m_i)) + m_j;
                float _5570 = m_wc_storm_tower(param_8, param_9, param_10, param_11, param_12, param_13, param_14, material);
                float m_shell_j = param_14;
                float m_ej = _5570;
                m_e = fast::max(m_e, m_ej * m_s.w);
                m_r_shell = fast::max(m_r_shell, ((m_shell_j * m_s.w) * smoothstep(0.0, 0.0500000007450580596923828125, (m_p.y - m_b) / m_hj)) * (1.0 - smoothstep(0.85000002384185791015625, 1.0, (m_p.y - m_b) / m_hj)));
            }
        }
        float m_a_s = m_a / m_cold;
        if ((m_a > (-2.0)) && (m_a_s < 7.5))
        {
            float m_frac = 0.9700000286102294921875 - (0.17000000178813934326171875 - (0.100000001490116119384765625 * smoothstep(0.0, 6.0, m_a_s)));
            float m_w = 1.10000002384185791015625 + (0.449999988079071044921875 * fast::max(m_a_s + 0.89999997615814208984375, 0.0));
            float m_overhang = (smoothstep(2.0, 3.0, m_ax) * (1.0 - (0.699999988079071044921875 * smoothstep(0.60000002384185791015625, 0.949999988079071044921875, material.m_cloud_air[1u])))) * (1.0 - smoothstep(0.5, 0.75, abs(m_c) / m_w));
            if (m_overhang > 0.0)
            {
                float2 param_15 = m_p.xz;
                _5647 = ((m_wc_mammatus_depth(param_15, material) * m_overhang) * smoothstep(-0.5, 1.0, m_a_s)) * (1.0 - smoothstep(4.0, 6.0, m_a_s));
            }
            else
            {
                _5647 = 0.0;
            }
            float m_sag = _5647;
            float m_hb = (m_b + (m_frac * m_hgt)) - m_sag;
            float m_ht = m_b + (0.9700000286102294921875 * m_hgt);
            bool _5681 = m_p.y > m_hb;
            bool _5688;
            if (_5681)
            {
                _5688 = m_p.y < m_ht;
            }
            else
            {
                _5688 = _5681;
            }
            if (_5688)
            {
                float m_hv = (m_p.y - m_hb) / fast::max(m_ht - m_hb, 1.0);
                float m_up_edge = ((-0.89999997615814208984375) - (0.300000011920928955078125 * sqrt(fast::max(1.0 - (((2.0 * m_hv) - 1.0) * ((2.0 * m_hv) - 1.0)), 0.0)))) - (0.25 * (m_n - 0.5));
                float m_horiz = ((1.0 - smoothstep(0.85000002384185791015625, 1.0, (abs(m_c) / m_w) + (0.300000011920928955078125 * (m_n - 0.5)))) * smoothstep(m_up_edge - 0.119999997317790985107421875, m_up_edge, m_a)) * (1.0 - smoothstep(5.0, 7.0, m_a_s + (2.0 * (m_n - 0.5))));
                float m_vert = smoothstep(m_hb, m_hb + 30.0, m_p.y) * (1.0 - smoothstep(m_ht - 60.0, m_ht, m_p.y));
                float m_ea = (0.550000011920928955078125 * m_horiz) * m_vert;
                if (m_ea > m_e)
                {
                    m_e = m_ea;
                    m_k = 0.1500000059604644775390625 * (1.0 - (0.699999988079071044921875 * smoothstep(1.0, 6.0, m_a_s)));
                    m_k = fast::max(m_k, ((0.25 * m_overhang) * smoothstep(-0.5, 1.0, m_a_s)) * (1.0 - smoothstep(4.0, 6.0, m_a_s)));
                }
            }
        }
        if (m_e > m_best)
        {
            m_best = m_e;
            m_r_thin = m_k;
        }
    }
    return m_best;
}

static inline __attribute__((always_inline))
float m_wc_sc_share(thread const float& m_t)
{
    return smoothstep(0.0599999986588954925537109375, 0.14000000059604644775390625, m_t) * (1.0 - smoothstep(0.300000011920928955078125, 0.4199999868869781494140625, m_t));
}

static inline __attribute__((always_inline))
float m_wc_sc_cells(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float2 m_q0 = m_xz - material.m_cloud_drift;
    float2 m_d = material.m_cloud_sc.xy;
    float2 m_q = float2(dot(m_q0, m_d) / (material.m_cloud_sc.w * material.m_cloud_sc.z), dot(m_q0, float2(-m_d.y, m_d.x)) / material.m_cloud_sc.w);
    float2 param = (m_q * 1.7000000476837158203125) + float2(3.099999904632568359375, 5.69999980926513671875);
    float2 param_1 = (m_q * 1.7000000476837158203125) + float2(8.30000019073486328125, 1.89999997615814208984375);
    m_q += ((float2(m_wc_value_noise(param), m_wc_value_noise(param_1)) - float2(0.5)) * 0.3499999940395355224609375);
    int m_gx = int(floor(m_q.x));
    int m_gz = int(floor(m_q.y));
    float m_f1 = 9.0;
    float m_f2 = 9.0;
    for (int m_j = -1; m_j <= 1; m_j++)
    {
        for (int m_i = -1; m_i <= 1; m_i++)
        {
            int param_2 = (m_gx + m_i) + 4057;
            int param_3 = (m_gz + m_j) - 911;
            int param_4 = (m_gx + m_i) - 6311;
            int param_5 = (m_gz + m_j) + 2207;
            float2 m_c = float2(float(m_gx + m_i) + m_wc_hash2(param_2, param_3), float(m_gz + m_j) + m_wc_hash2(param_4, param_5));
            float m_dist = length(m_q - m_c);
            if (m_dist < m_f1)
            {
                m_f2 = m_f1;
                m_f1 = m_dist;
            }
            else
            {
                if (m_dist < m_f2)
                {
                    m_f2 = m_dist;
                }
            }
        }
    }
    return smoothstep(0.0, 0.699999988079071044921875, m_f2 - m_f1);
}

static inline __attribute__((always_inline))
float m_wc_cumulus_storm_share(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float m_c = 0.0;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_count, 8); m_i++)
    {
        if (material.m_cloud_storm_type[m_i].x >= 0.85000002384185791015625)
        {
            continue;
        }
        float4 m_s = material.m_cloud_storms[m_i];
        float2 m_d = m_xz - m_s.xy;
        m_c = fast::max(m_c, fast::min(exp(((-dot(m_d, m_d)) / (m_s.z * m_s.z)) / 2.5600001811981201171875) * 4.0, 1.0));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float m_wc_extinction_p(thread float3& m_p, thread const float2& m_ct, thread const bool& m_p_detail, thread const float& m_p_step, thread float& m_r_profile, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape)
{
    m_r_profile = 0.0;
    float3 m_p_unsheared = m_p;
    bool _5885 = m_ct.x <= 0.001000000047497451305389404296875;
    bool _5899;
    if (_5885)
    {
        bool _5890 = material.m_cloud_effector_count == 0;
        bool _5898;
        if (!_5890)
        {
            float3 param = m_p;
            _5898 = m_wc_effector(param, material) <= 0.0;
        }
        else
        {
            _5898 = _5890;
        }
        _5899 = _5898;
    }
    else
    {
        _5899 = _5885;
    }
    bool _5914;
    if (_5899)
    {
        bool _5904 = material.m_cloud_storm_deep_count == 0;
        bool _5913;
        if (!_5904)
        {
            float2 param_1 = m_p.xz;
            _5913 = m_wc_storm_column(param_1, material) <= 0.0;
        }
        else
        {
            _5913 = _5904;
        }
        _5914 = _5913;
    }
    else
    {
        _5914 = _5899;
    }
    if (_5914)
    {
        return 0.0;
    }
    float2 param_2 = m_p.xz;
    float m_b0 = m_wc_base_at(param_2, material);
    float _5927;
    if (material.m_cloud_storm_deep_count > 0)
    {
        float2 param_3 = m_p.xz;
        _5927 = fast::max(m_ct.y, m_wc_storm_column(param_3, material));
    }
    else
    {
        _5927 = m_ct.y;
    }
    float m_tcol = _5927;
    float m_scud_share = material.m_cloud_scud;
    bool _5947 = material.m_cloud_storm_count > 0;
    bool _5954;
    if (!_5947)
    {
        _5954 = material.m_cloud_lake.x > 0.0;
    }
    else
    {
        _5954 = _5947;
    }
    float _5955;
    if (_5954)
    {
        float2 param_4 = m_p.xz;
        float param_5 = 3.0 * material.m_cloud_cell_size;
        _5955 = fast::max(m_ct.y, m_wc_type_at(param_4, param_5, SAMPLER_LINEAR_CLAMP, material, m_cloud_lake_field));
    }
    else
    {
        _5955 = m_ct.y;
    }
    float m_tcell = _5955;
    float2 _5977;
    if (material.m_cloud_storm_count > 0)
    {
        float2 param_6 = m_p.xz;
        float param_7 = m_b0;
        float param_8 = 3.0 * material.m_cloud_cell_size;
        _5977 = m_wc_base_range(param_6, param_7, param_8, material);
    }
    else
    {
        _5977 = float2(m_b0);
    }
    float2 m_br = _5977;
    bool _6002 = m_p.y <= (m_br.x - ((m_scud_share > 0.0) ? 450.0 : 40.0));
    bool _6017;
    if (!_6002)
    {
        float param_9 = fast::max(m_tcol, m_tcell);
        _6017 = m_p.y >= (m_br.y + m_wc_top_height(param_9, material));
    }
    else
    {
        _6017 = _6002;
    }
    if (_6017)
    {
        return 0.0;
    }
    float3 param_10 = m_p;
    float param_11 = m_b0;
    float2 param_12 = m_ct;
    float param_13 = m_p_step;
    float m_scud = m_wc_scud(param_10, param_11, param_12, param_13, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape);
    float param_14 = m_ct.y;
    float m_h = fast::min((m_p.y - m_b0) / m_wc_top_height(param_14, material), 1.0);
    bool _6044 = material.m_cloud_storm_deep_count == 0;
    bool _6050;
    if (_6044)
    {
        _6050 = material.m_cloud_effector_count == 0;
    }
    else
    {
        _6050 = _6044;
    }
    bool _6059;
    if (_6050)
    {
        _6059 = m_p.y < (m_br.x - 40.0);
    }
    else
    {
        _6059 = _6050;
    }
    if (_6059)
    {
        float _6064;
        if (m_scud > 0.0)
        {
            float3 param_15 = m_p;
            float2 param_16 = m_ct;
            float param_17 = m_scud;
            float param_18 = m_h;
            bool param_19 = m_p_detail;
            float param_20 = m_p_step;
            float param_21;
            float _6080 = m_wc_rag_extinction(param_15, param_16, param_17, param_18, param_19, param_20, param_21, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
            m_r_profile = param_21;
            _6064 = _6080;
        }
        else
        {
            _6064 = 0.0;
        }
        return _6064;
    }
    float param_22 = m_ct.y;
    float m_own = step(m_p.y, m_b0 + m_wc_top_height(param_22, material));
    float m_cu = smoothstep(0.20000000298023223876953125, 0.800000011920928955078125, m_ct.y);
    float m_round_top = mix(0.60000002384185791015625, mix(0.1500000059604644775390625, 0.60000002384185791015625, m_cu), smoothstep(0.3499999940395355224609375, 0.75, m_ct.x));
    float m_dome = 1.0 - smoothstep(1.0 - m_round_top, 1.0, m_h);
    float m_base = smoothstep(0.0, mix(0.20000000298023223876953125, 0.02999999932944774627685546875, m_cu), m_h);
    float m_texel = material.m_cloud_shape_scale / 128.0;
    float m_zs = fast::max(m_p.y - m_b0, 0.0) / fast::max(material.m_cloud_thickness, 1.0);
    float3 _6139 = m_p;
    float2 _6141 = _6139.xz - (material.m_cloud_shear * fast::min(m_zs * m_zs, 9.0));
    m_p.x = _6141.x;
    m_p.z = _6141.y;
    float3 param_23 = m_p;
    float param_24 = m_b0;
    float2 param_25 = m_ct;
    float param_26 = 1.0;
    float param_27;
    float4 param_28;
    float param_29;
    float _6160 = m_wc_cells(param_23, param_24, param_25, param_26, param_27, param_28, param_29, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table);
    float m_hc = param_27;
    float4 m_loc = param_28;
    float m_decay = param_29;
    float m_env = _6160;
    float _6168;
    if (material.m_cloud_effector_count > 0)
    {
        float3 param_30 = m_p_unsheared;
        _6168 = m_wc_effector(param_30, material);
    }
    else
    {
        _6168 = 0.0;
    }
    float m_eff = _6168;
    m_env = fast::clamp(m_env + (1.5 * fast::max(m_eff, 0.0)), 0.0, 1.0);
    bool _6183 = m_env <= 0.0;
    bool _6189;
    if (_6183)
    {
        _6189 = material.m_cloud_storm_deep_count == 0;
    }
    else
    {
        _6189 = _6183;
    }
    bool _6202;
    if (_6189)
    {
        _6202 = m_ct.x <= mix(0.550000011920928955078125, 0.1500000059604644775390625, 1.0 - smoothstep(0.2199999988079071044921875, 0.36000001430511474609375, m_ct.y));
    }
    else
    {
        _6202 = _6189;
    }
    bool _6225;
    if (_6202)
    {
        bool _6206 = m_scud_share <= 0.0;
        bool _6215;
        if (!_6206)
        {
            _6215 = (m_b0 - m_p.y) <= 20.0;
        }
        else
        {
            _6215 = _6206;
        }
        bool _6224;
        if (!_6215)
        {
            _6224 = (m_b0 - m_p.y) >= 450.0;
        }
        else
        {
            _6224 = _6215;
        }
        _6225 = _6224;
    }
    else
    {
        _6225 = _6202;
    }
    if (_6225)
    {
        return 0.0;
    }
    float _6233;
    if (m_loc.w > 1.0)
    {
        _6233 = m_p.y - (m_loc.y * m_loc.w);
    }
    else
    {
        _6233 = m_b0;
    }
    float m_bc = _6233;
    float m_y_lift = fast::max((m_bc + 70.0) - m_p.y, 0.0);
    float3 param_31 = m_p + float3(0.0, m_y_lift, 0.0);
    float param_32 = m_p_step;
    float m_n = m_wc_shape(param_31, param_32, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape);
    m_loc.y += (m_y_lift / m_loc.w);
    m_hc = mix(m_h, m_hc, step(0.001000000047497451305389404296875, m_env));
    if (m_env > 0.0)
    {
        float m_lobes = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, (m_loc.xyz * 0.4000000059604644775390625), level(fast::max(log2(((m_p_step / m_loc.w) * 0.4000000059604644775390625) * 128.0), 0.0))).z;
        m_env = fast::max(m_env - (((material.m_cloud_turret_strength * (1.0 - m_lobes)) * mix(0.4000000059604644775390625, 1.0, smoothstep(0.1500000059604644775390625, 0.60000002384185791015625, m_hc))) * smoothstep(0.0, 0.25, m_hc)), 0.0);
    }
    float m_near_body = 0.0;
    float m_thin = 1.0;
    float m_shell = 0.0;
    float _6321;
    if (material.m_cloud_storm_deep_count > 0)
    {
        float3 param_33 = m_p_unsheared;
        float param_34 = m_b0;
        float param_35 = m_n;
        float param_36 = m_p_step;
        float param_37;
        float param_38;
        float param_39;
        float _6335 = m_wc_storm_body(param_33, param_34, param_35, param_36, param_37, param_38, param_39, material);
        m_near_body = param_37;
        m_thin = param_38;
        m_shell = param_39;
        _6321 = _6335;
    }
    else
    {
        _6321 = 0.0;
    }
    float m_body = _6321;
    float m_lay = 1.0 - smoothstep(0.2199999988079071044921875, 0.36000001430511474609375, m_ct.y);
    float m_cells = (fast::max(m_n - (1.0 - m_env), 0.0) / fast::max(m_env, 0.001000000047497451305389404296875)) * (1.0 - m_lay);
    float param_40 = m_ct.y;
    float m_sc = m_wc_sc_share(param_40);
    float m_cell = 1.0;
    if (m_sc > 0.0)
    {
        float2 param_41 = m_p.xz;
        float m_cv = fast::clamp(m_wc_sc_cells(param_41, material) + (0.5 * (m_n - 0.5)), 0.0, 1.0);
        float m_ht = 0.25 + (0.75 * m_cv);
        float m_lift = 0.1500000059604644775390625 * (1.0 - m_cv);
        m_cell = mix(1.0, ((1.0 - smoothstep(0.5 * m_ht, m_ht, m_h)) * smoothstep(m_lift, m_lift + 0.07999999821186065673828125, m_h)) * (0.5 + (0.699999988079071044921875 * m_cv)), m_sc);
    }
    float _6407;
    if (m_lay > 0.0)
    {
        _6407 = mix(m_n, (0.5 + (0.5 * m_n)) * m_cell, m_lay);
    }
    else
    {
        _6407 = m_n;
    }
    float m_nd = _6407;
    float2 param_42 = m_p.xz;
    float m_deck = ((((m_own * fast::max((m_nd * m_dome) - (1.0 - m_ct.x), 0.0)) / fast::max(m_ct.x, 0.001000000047497451305389404296875)) * m_base) * smoothstep(mix(0.550000011920928955078125, 0.1500000059604644775390625, m_lay), mix(0.85000002384185791015625, 0.449999988079071044921875, m_lay), m_ct.x)) * (1.0 - m_wc_cumulus_storm_share(param_42, material));
    float _6454;
    if (m_sc > 0.0)
    {
        _6454 = mix(m_deck, (3.0 * m_deck) / (1.0 + (2.0 * m_deck)), m_sc);
    }
    else
    {
        _6454 = m_deck;
    }
    m_deck = _6454;
    float m_shelf = 0.0;
    float m_shelf_top = 0.0;
    float m_shelf_arc = 0.0;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_deep_count, 8); m_i++)
    {
        int param_43 = m_i;
        float2 param_44 = m_p_unsheared.xz;
        float m_dr = m_wc_shelf_drop(param_43, param_44, material);
        if (m_dr > m_shelf_top)
        {
            m_shelf_top = m_dr;
            m_shelf = m_dr / 450.0;
            float2 m_sd = m_p_unsheared.xz - material.m_cloud_storms[m_i].xy;
            m_shelf_arc = smoothstep(0.449999988079071044921875, 0.85000002384185791015625, dot(m_sd, material.m_cloud_storm_dir) / fast::max(length(m_sd), 1.0));
        }
    }
    float m_wedge_top = m_shelf_top + 80.0;
    float m_hn = (m_p.y - m_b0) / fast::max(m_wedge_top, 1.0);
    float m_tiers = mix(0.550000011920928955078125, 1.0, smoothstep(0.300000011920928955078125, 0.60000002384185791015625, fract((m_hn * 4.0) + (0.1500000059604644775390625 * m_n))));
    float _6544;
    if ((m_shelf > 0.0) && (m_hn >= 0.0))
    {
        _6544 = ((smoothstep(0.0, 0.300000011920928955078125, m_shelf_arc) * smoothstep(0.0500000007450580596923828125, 0.25, m_shelf / fast::max(m_shelf_arc, 0.0500000007450580596923828125))) * (1.0 - smoothstep(0.550000011920928955078125, 1.0, m_hn + (0.300000011920928955078125 * (m_n - 0.5))))) * m_tiers;
    }
    else
    {
        _6544 = 0.0;
    }
    float m_wedge = _6544;
    float m_other = fast::max(fast::max(m_cells, m_deck) * (1.0 - fast::max(m_near_body, m_shelf)), m_wedge);
    m_other = fast::max(m_other, m_scud);
    float m_shape = fast::max(m_other, m_body) * (1.0 + fast::min(m_eff, 0.0));
    bool m_storm_body = m_body > m_other;
    float _6598;
    if (m_storm_body && (m_thin >= 1.0))
    {
        _6598 = 0.449999988079071044921875;
    }
    else
    {
        _6598 = ((m_wedge > 0.0) && (m_wedge >= m_other)) ? 0.0 : 1.0;
    }
    float m_ero = _6598;
    m_r_profile = fast::clamp(m_shape, 0.0, 1.0);
    if (m_p_detail && (m_shape > 0.0))
    {
        float m_lod_w = fast::max(log2(m_p_step / m_texel), 0.0);
        float3 param_45 = m_p;
        float param_46 = m_h;
        float param_47 = m_cu * (1.0 - m_decay);
        float param_48 = m_lod_w;
        float2 param_49;
        float3 _6638 = m_wc_detail_at(param_45, param_46, param_47, param_48, param_49, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
        float2 m_warp = param_49;
        float3 m_qd = _6638;
        float m_lobes_1 = m_warp.x + 0.5;
        float m_e_big = (((0.3499999940395355224609375 * material.m_cloud_turret_strength) * (1.0 - m_lobes_1)) * smoothstep(0.20000000298023223876953125, 0.699999988079071044921875, m_hc)) * mix(0.5, 1.0, m_cu);
        m_e_big *= m_ero;
        m_shape = fast::clamp((m_shape - m_e_big) / fast::max(1.0 - m_e_big, 0.0500000007450580596923828125), 0.0, 1.0);
        float m_lobes2 = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, ((m_qd * 0.5) + float3(0.709999978542327880859375, 0.23000000417232513427734375, 0.4699999988079071044921875)), level(m_lod_w)).z;
        float param_50 = m_ct.y;
        float m_lump_dz = (m_hc * m_wc_top_height(param_50, material)) - (((50.0 * m_cu) * (1.0 - m_decay)) * fast::clamp((1.14999997615814208984375 - (0.800000011920928955078125 * m_lobes_1)) - (0.5 * m_lobes2), 0.0, 1.0));
        float _6709;
        if ((m_storm_body || (m_ero < 0.5)) || (m_env <= 0.0))
        {
            _6709 = 1.0;
        }
        else
        {
            _6709 = smoothstep(0.0, 25.0, m_lump_dz + (40.0 * (1.0 - m_cu)));
        }
        m_shape *= _6709;
        float4 m_dn = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_qd, level(fast::max(log2(m_p_step / (m_texel * 0.125)), 0.0)));
        float m_wispy = mix(m_dn.y, m_dn.x, m_r_profile);
        float m_billowy = 1.0 - mix(m_dn.z, m_dn.w, powr(m_r_profile, 0.25));
        float m_billow = fast::clamp((m_hc * 4.0) + (0.3499999940395355224609375 * m_cu), 0.0, 1.0) * mix(0.60000002384185791015625, 1.0, m_cu);
        m_billow = (m_storm_body && (m_thin >= 1.0)) ? 1.0 : m_billow;
        m_billow = (m_storm_body && (m_thin < 1.0)) ? 0.0 : m_billow;
        m_billow *= (1.0 - (0.800000011920928955078125 * m_decay));
        float m_e = ((material.m_cloud_detail_strength * mix(0.449999988079071044921875 * m_wispy, 0.4000000059604644775390625 * m_billowy, m_billow)) * (1.0 + (0.60000002384185791015625 * m_decay))) * m_ero;
        m_shape = fast::clamp((m_shape - m_e) / (1.0 - m_e), 0.0, 1.0);
        m_shape = powr(m_shape, mix(material.m_cloud_edge_sharpness, 1.0, m_r_profile));
    }
    float _6810;
    if (m_shell > 0.0)
    {
        _6810 = (material.m_cloud_storm_shell_density * m_shell) * smoothstep(0.25, 0.75, m_n);
    }
    else
    {
        _6810 = 0.0;
    }
    float m_shell_sigma = _6810;
    float _6825;
    if (m_storm_body)
    {
        _6825 = 0.100000001490116119384765625 * m_thin;
    }
    else
    {
        _6825 = mix(0.4000000059604644775390625, 1.0, m_ct.x) * mix(0.039999999105930328369140625, 0.100000001490116119384765625, m_ct.y);
    }
    return ((m_shape * _6825) + m_shell_sigma) * material.m_cloud_density;
}

static inline __attribute__((always_inline))
float m_wc_extinction(thread const float3& m_p, thread const float2& m_ct, thread const bool& m_p_detail, thread const float& m_p_step, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape)
{
    float3 param = m_p;
    float2 param_1 = m_ct;
    bool param_2 = m_p_detail;
    float param_3 = m_p_step;
    float param_4;
    float _6857 = m_wc_extinction_p(param, param_1, param_2, param_3, param_4, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape);
    float m_profile = param_4;
    return _6857;
}

static inline __attribute__((always_inline))
float2 m_atmo_cloud_transmittance(thread const float3& m_q, thread const float3& m_l, thread const float2& m_cam_xz, thread const float& m_p_step, thread const float& m_p_dist, thread const float& m_p_foot, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture2d<float> m_atmo_cloud_shadow_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP)
{
    float m_r = length(m_q);
    float m_mu_s = dot(m_q, m_l) / m_r;
    float m_rb = material.m_atmo_radii.x + material.m_cloud_base_min;
    float m_rt = material.m_atmo_radii.x + material.m_cloud_top_max;
    if (m_r >= m_rt)
    {
        return float2(1.0);
    }
    float _6894;
    if (m_r < m_rb)
    {
        float param = m_r;
        float param_1 = m_mu_s;
        float param_2 = m_rb;
        bool param_3 = true;
        _6894 = m_atmo_ray_sphere(param, param_1, param_2, param_3);
    }
    else
    {
        _6894 = 0.0;
    }
    float m_s0 = _6894;
    float param_4 = m_r;
    float param_5 = m_mu_s;
    float param_6 = m_rt;
    bool param_7 = true;
    float m_s1 = m_atmo_ray_sphere(param_4, param_5, param_6, param_7);
    if ((m_s0 < 0.0) || (m_s1 <= m_s0))
    {
        return float2(1.0);
    }
    if (material.m_atmo_cloud_shadow_size > 0.0)
    {
        float3 m_w = float3(m_cam_xz.x + m_q.x, m_r - material.m_atmo_radii.x, m_cam_xz.y + m_q.z);
        float2 m_uv = (float2(dot(m_w, material.m_atmo_cloud_shadow_u.xyz), dot(m_w, material.m_atmo_cloud_shadow_v.xyz)) - float2(material.m_atmo_cloud_shadow_u.w, material.m_atmo_cloud_shadow_v.w)) / float2(material.m_atmo_cloud_shadow_size);
        float2 m_e = abs(m_uv - float2(0.5)) * 2.0;
        float m_edge = smoothstep(0.800000011920928955078125, 0.980000019073486328125, fast::max(m_e.x, m_e.y));
        float m_lod = log2(fast::max((m_p_foot * float(int2(m_atmo_cloud_shadow_map.get_width(), m_atmo_cloud_shadow_map.get_height()).x)) / material.m_atmo_cloud_shadow_size, 1.0));
        float2 _7005;
        if (m_edge < 1.0)
        {
            _7005 = m_atmo_cloud_shadow_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, m_uv, level(m_lod)).xy;
        }
        else
        {
            _7005 = float2(1.0);
        }
        float2 m_c = _7005;
        if (m_edge > 0.0)
        {
            float2 param_8 = m_w.xz;
            float m_cover = m_wc_cover_type(param_8, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field).x;
            m_c = mix(m_c, float2(1.0 - (0.89999997615814208984375 * m_cover), 1.0 - (0.5 * m_cover)), float2(m_edge));
        }
        return m_c;
    }
    float m_far_mean = smoothstep(20000.0, 60000.0, m_p_dist);
    float2 m_mean = float2(1.0);
    if (m_far_mean > 0.0)
    {
        float3 m_mq = m_q + (m_l * (0.5 * (m_s0 + m_s1)));
        float2 param_9 = float2(m_cam_xz.x + m_mq.x, m_cam_xz.y + m_mq.z);
        float m_cover_1 = m_wc_cover_type(param_9, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field).x;
        m_mean = float2(1.0 - (0.89999997615814208984375 * m_cover_1), 1.0 - (0.5 * m_cover_1));
        if (m_far_mean >= 1.0)
        {
            return m_mean;
        }
    }
    float m_ds = (m_s1 - m_s0) / 5.0;
    float m_lod_step = fast::clamp(m_p_step, 50.0, 200.0);
    float m_tau = 0.0;
    for (int m_i = 0; m_i < 5; m_i++)
    {
        float3 m_lq = m_q + (m_l * (m_s0 + ((float(m_i) + 0.5) * m_ds)));
        float3 m_w_1 = float3(m_cam_xz.x + m_lq.x, length(m_lq) - material.m_atmo_radii.x, m_cam_xz.y + m_lq.z);
        float2 param_10 = m_w_1.xz;
        float3 param_11 = m_w_1;
        float2 param_12 = m_wc_cover_type(param_10, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field);
        bool param_13 = false;
        float param_14 = m_lod_step;
        m_tau += (m_wc_extinction(param_11, param_12, param_13, param_14, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape) * m_ds);
    }
    return mix(float2(exp(-m_tau), 1.0 / (1.0 + (0.1124999821186065673828125 * m_tau))), m_mean, float2(m_far_mean));
}

static inline __attribute__((always_inline))
float m_atmo_aerosol_tau(thread const float& m_r, thread const float& m_mu, constant MaterialUniforms& material)
{
    if (material.m_atmo_aerosol.y <= 0.0)
    {
        return 0.0;
    }
    float m_hs = material.m_atmo_aerosol.z;
    float m_m = rsqrt((fast::max(m_mu, 0.0) * fast::max(m_mu, 0.0)) + ((2.0 * m_hs) / (3.1415927410125732421875 * material.m_atmo_radii.x)));
    return ((material.m_atmo_aerosol.y * m_hs) * exp((-fast::max(m_r - material.m_atmo_radii.x, 0.0)) / m_hs)) * m_m;
}

static inline __attribute__((always_inline))
float3 m_atmo_sun_aerosol(thread const float& m_r, thread const float& m_mu, constant MaterialUniforms& material)
{
    float param = m_r;
    float param_1 = m_mu;
    float m_grey = exp((-m_atmo_aerosol_tau(param, param_1, material)) * (1.0 - material.m_atmo_aerosol_smoke));
    float _7381;
    if (material.m_atmo_aerosol.y > 0.0)
    {
        _7381 = exp((-fast::max(m_r - material.m_atmo_radii.x, 0.0)) / material.m_atmo_aerosol.z);
    }
    else
    {
        _7381 = 1.0;
    }
    float m_above = _7381;
    return powr(fast::max(material.m_atmo_sun_smoke, float3(9.9999999392252902907785028219223e-09)), float3(m_above)) * m_grey;
}

static inline __attribute__((always_inline))
float3 m_atmo_transmittance_to_top(thread const float& m_r, thread const float& m_mu, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance)
{
    float m_h = sqrt((material.m_atmo_radii.y * material.m_atmo_radii.y) - (material.m_atmo_radii.x * material.m_atmo_radii.x));
    float m_rho = sqrt(fast::max((m_r * m_r) - (material.m_atmo_radii.x * material.m_atmo_radii.x), 0.0));
    float m_disc = ((m_r * m_r) * ((m_mu * m_mu) - 1.0)) + (material.m_atmo_radii.y * material.m_atmo_radii.y);
    float m_d = fast::max(0.0, ((-m_r) * m_mu) + sqrt(fast::max(m_disc, 0.0)));
    float m_d_min = material.m_atmo_radii.y - m_r;
    float m_d_max = m_rho + m_h;
    float2 m_uv = float2((m_d - m_d_min) / fast::max(m_d_max - m_d_min, 1.0), m_rho / m_h);
    m_uv = ((m_uv * float2(255.0, 63.0)) + float2(0.5)) / float2(256.0, 64.0);
    return m_atmo_transmittance.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).xyz;
}

static inline __attribute__((always_inline))
float3 m_atmo_light_transmittance(thread const float& m_r, thread const float& m_mu_s, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance)
{
    float m_horizon = -sqrt(fast::max(1.0 - ((material.m_atmo_radii.x / m_r) * (material.m_atmo_radii.x / m_r)), 0.0));
    float param = m_r;
    float param_1 = m_mu_s;
    return m_atmo_transmittance_to_top(param, param_1, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance) * smoothstep(m_horizon - 0.0046999999321997165679931640625, m_horizon + 0.0046999999321997165679931640625, m_mu_s);
}

static inline __attribute__((always_inline))
float3 m_atmo_sun_aerosol_diffuse(thread const float& m_r, thread const float& m_mu, constant MaterialUniforms& material)
{
    float param = m_r;
    float param_1 = m_mu;
    float m_grey = exp((-m_atmo_aerosol_tau(param, param_1, material)) * (1.0 - material.m_atmo_aerosol_smoke));
    float _7228;
    if (material.m_atmo_aerosol.y > 0.0)
    {
        _7228 = exp((-fast::max(m_r - material.m_atmo_radii.x, 0.0)) / material.m_atmo_aerosol.z);
    }
    else
    {
        _7228 = 1.0;
    }
    float m_above = _7228;
    return powr(fast::max(material.m_atmo_sun_smoke, float3(9.9999999392252902907785028219223e-09)), float3(m_above * 0.2800000011920928955078125)) * m_grey;
}

static inline __attribute__((always_inline))
float3 m_atmo_multiscatter(thread const float& m_r, thread const float& m_mu_s, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_multiscatter_lut)
{
    float2 m_uv = float2((m_mu_s * 0.5) + 0.5, (m_r - material.m_atmo_radii.x) / (material.m_atmo_radii.y - material.m_atmo_radii.x));
    m_uv = fast::clamp(m_uv, float2(0.0), float2(1.0));
    m_uv = ((m_uv * 31.0) + float2(0.5)) / float2(32.0);
    return m_atmo_multiscatter_lut.sample(SAMPLER_LINEAR_CLAMP, m_uv, level(0.0)).xyz;
}

static inline __attribute__((always_inline))
float3 m_atmo_ms_aerosol(thread const float& m_r, thread const float& m_mu, constant MaterialUniforms& material)
{
    if (!(material.m_atmo_aerosol_in_tables != 0u))
    {
        float param = m_r;
        float param_1 = m_mu;
        return m_atmo_sun_aerosol_diffuse(param, param_1, material);
    }
    float _7275;
    if (material.m_atmo_aerosol.y > 0.0)
    {
        _7275 = exp((-fast::max(m_r - material.m_atmo_radii.x, 0.0)) / material.m_atmo_aerosol.z);
    }
    else
    {
        _7275 = 1.0;
    }
    float m_above = _7275;
    return powr(fast::max(material.m_atmo_sun_smoke, float3(9.9999999392252902907785028219223e-09)), float3(m_above * 0.2800000011920928955078125));
}

static inline __attribute__((always_inline))
void m_atmo_march(thread const float3& m_origin, thread const float3& m_rd, thread const float& m_t_a, thread const float& m_t_b, thread const int& m_steps, thread const float& m_jitter, thread const bool& m_shadow, thread const float2& m_cam_xz, thread const float3& m_l0, thread const float3& m_e0, thread const float3& m_l1, thread const float3& m_e1, thread const float4& m_phases, thread const float& m_aerosol_from, thread float3& m_lum, thread float3& m_thr, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture2d<float> m_atmo_cloud_shadow_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> m_atmo_multiscatter_lut)
{
    float m_span = m_t_b - m_t_a;
    if ((m_span <= 0.0) || (m_steps <= 0))
    {
        return;
    }
    float param = dot(m_rd, m_l0);
    float param_1 = 0.60000002384185791015625;
    float m_pa0 = m_atmo_phase_mie(param, param_1);
    float param_2 = dot(m_rd, m_l1);
    float param_3 = 0.60000002384185791015625;
    float m_pa1 = m_atmo_phase_mie(param_2, param_3);
    float m_t_prev = m_t_a;
    float3 param_5;
    float param_6;
    float3 param_7;
    bool _7531;
    for (int m_i = 0; m_i < m_steps; m_i++)
    {
        float m_f = (float(m_i) + m_jitter) / float(m_steps);
        float m_t = m_t_a + ((m_span * m_f) * m_f);
        float m_f1 = (float(m_i) + 1.0) / float(m_steps);
        float m_t_next = m_t_a + ((m_span * m_f1) * m_f1);
        float m_dt = m_t_next - m_t_prev;
        m_t_prev = m_t_next;
        float3 m_p = m_origin + (m_rd * m_t);
        float m_r = length(m_p);
        float3 m_up = m_p / float3(m_r);
        float param_4 = m_r - material.m_atmo_radii.x;
        m_atmo_media(param_4, param_5, param_6, param_7, material);
        float3 m_rs = param_5;
        float m_ms = param_6;
        float3 m_ext = param_7;
        float m_mu0 = dot(m_up, m_l0);
        float m_mu1 = dot(m_up, m_l1);
        float2 m_c0 = float2(1.0);
        float2 m_c1 = float2(1.0);
        if (m_shadow)
        {
            for (int m_k = 0; m_k < 2; m_k++)
            {
                if (m_k == 0)
                {
                    _7531 = m_mu0 > 0.0;
                }
                else
                {
                    bool _7538 = m_mu1 > 0.0;
                    bool _7545;
                    if (_7538)
                    {
                        _7545 = dot(m_e1, float3(1.0)) > 0.0;
                    }
                    else
                    {
                        _7545 = _7538;
                    }
                    _7531 = _7545;
                }
                if (_7531)
                {
                    float3 param_8 = m_p;
                    float3 param_9 = (m_k == 0) ? m_l0 : m_l1;
                    float2 param_10 = m_cam_xz;
                    float param_11 = m_dt;
                    float param_12 = m_t;
                    float param_13 = 0.0;
                    float2 m_c = m_atmo_cloud_transmittance(param_8, param_9, param_10, param_11, param_12, param_13, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_atmo_cloud_shadow_map, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
                    if (m_k == 0)
                    {
                        m_c0 = m_c;
                    }
                    else
                    {
                        m_c1 = m_c;
                    }
                }
            }
        }
        float m_as = 0.0;
        float param_14 = m_r;
        float param_15 = m_mu0;
        float3 m_a0 = m_atmo_sun_aerosol(param_14, param_15, material);
        float m_a1 = 1.0;
        if (material.m_atmo_aerosol.y > 0.0)
        {
            float param_16 = m_r;
            float param_17 = m_mu1;
            m_a1 = exp(-m_atmo_aerosol_tau(param_16, param_17, material));
            if (m_t >= m_aerosol_from)
            {
                float m_da = exp((-fast::max(m_r - material.m_atmo_radii.x, 0.0)) / material.m_atmo_aerosol.z);
                m_as = material.m_atmo_aerosol.x * m_da;
                m_ext += float3(material.m_atmo_aerosol.y * m_da);
            }
        }
        float param_18 = m_r;
        float param_19 = m_mu0;
        float3 m_tl0 = m_atmo_light_transmittance(param_18, param_19, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance) * m_a0;
        float param_20 = m_r;
        float param_21 = m_mu0;
        float param_22 = m_r;
        float param_23 = m_mu0;
        float3 m_tl0a = m_atmo_light_transmittance(param_20, param_21, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance) * m_atmo_sun_aerosol_diffuse(param_22, param_23, material);
        float param_24 = m_r;
        float param_25 = m_mu1;
        float3 m_tl1 = m_atmo_light_transmittance(param_24, param_25, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance) * m_a1;
        float3 m_s = float3(0.0);
        float param_26 = m_r;
        float param_27 = m_mu0;
        float param_28 = m_r;
        float param_29 = m_mu0;
        m_s += (m_e0 * ((((m_tl0 * ((m_rs * m_phases.x) + float3(m_ms * m_phases.y))) + ((m_tl0a * m_as) * m_pa0)) * m_c0.x) + (((m_atmo_multiscatter(param_26, param_27, SAMPLER_LINEAR_CLAMP, material, m_atmo_multiscatter_lut) * m_atmo_ms_aerosol(param_28, param_29, material)) * m_c0.y) * ((m_rs + float3(m_ms)) + float3(m_as)))));
        float param_30 = m_r;
        float param_31 = m_mu1;
        m_s += (m_e1 * (((m_tl1 * m_c1.x) * (((m_rs * m_phases.z) + float3(m_ms * m_phases.w)) + float3(m_as * m_pa1))) + (((m_atmo_multiscatter(param_30, param_31, SAMPLER_LINEAR_CLAMP, material, m_atmo_multiscatter_lut) * ((material.m_atmo_aerosol_in_tables != 0u) ? 1.0 : m_a1)) * m_c1.y) * ((m_rs + float3(m_ms)) + float3(m_as)))));
        if (m_shadow)
        {
            m_s += ((((((m_e0 * m_tl0) * fast::max(m_mu0, 0.0)) * fast::max(m_c0.y - m_c0.x, 0.0)) + (((m_e1 * m_tl1) * fast::max(m_mu1, 0.0)) * fast::max(m_c1.y - m_c1.x, 0.0))) * ((m_rs + float3(m_ms)) + float3(m_as))) / float3(6.283185482025146484375));
        }
        float3 m_step_t = exp((-m_ext) * m_dt);
        m_lum += (((m_thr * m_s) * (float3(1.0) - m_step_t)) / fast::max(m_ext, float3(9.9999999600419720025001879548654e-13)));
        m_thr *= m_step_t;
    }
}

static inline __attribute__((always_inline))
float3 m_atmo_sky_irradiance(thread const float& m_mu_s, sampler SAMPLER_LINEAR_CLAMP, texture2d<float> m_atmo_sky_irradiance_lut)
{
    float m_u = fast::clamp((m_mu_s * 0.5) + 0.5, 0.0, 1.0);
    return m_atmo_sky_irradiance_lut.sample(SAMPLER_LINEAR_CLAMP, float2(((m_u * 63.0) + 0.5) / 64.0, 0.5), level(0.0)).xyz;
}

static inline __attribute__((always_inline))
float4 m_atmo_scatter_part(thread const float& m_cam_h, thread const float3& m_rd, thread const float3& m_l0, thread const float3& m_e0, thread const float3& m_l1, thread const float3& m_e1, thread const float& m_max_dist, thread const int& m_steps, thread const float& m_jitter, thread const int& m_shadow_steps, thread const float2& m_cam_xz, thread const float& m_aerosol_from, thread const float& m_pixel_angle, thread const int& m_p_part, thread float3& m_transmittance_out, thread bool& m_r_far, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture2d<float> m_atmo_cloud_shadow_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> m_atmo_multiscatter_lut, texture2d<float> m_atmo_sky_irradiance_lut)
{
    float m_r0 = material.m_atmo_radii.x + fast::max(m_cam_h, 1.0);
    float m_mu = m_rd.y;
    float param = m_r0;
    float param_1 = m_mu;
    bool m_ground = m_atmo_hits_ground(param, param_1, material);
    float _7856;
    if (m_ground)
    {
        float param_2 = m_r0;
        float param_3 = m_mu;
        float param_4 = material.m_atmo_radii.x;
        bool param_5 = false;
        _7856 = m_atmo_ray_sphere(param_2, param_3, param_4, param_5);
    }
    else
    {
        float param_6 = m_r0;
        float param_7 = m_mu;
        float param_8 = material.m_atmo_radii.y;
        bool param_9 = true;
        _7856 = m_atmo_ray_sphere(param_6, param_7, param_8, param_9);
    }
    float m_t_max = _7856;
    m_t_max = fast::max(fast::min(m_t_max, m_max_dist), 0.0);
    float3 m_origin = float3(0.0, m_r0, 0.0);
    float m_c0 = dot(m_rd, m_l0);
    float m_c1 = dot(m_rd, m_l1);
    float param_10 = m_c0;
    float param_11 = m_c0;
    float param_12 = material.m_atmo_mie.w;
    float param_13 = m_c1;
    float param_14 = m_c1;
    float param_15 = material.m_atmo_mie.w;
    float4 m_phases = float4(m_atmo_phase_rayleigh(param_10), m_atmo_phase_mie(param_11, param_12), m_atmo_phase_rayleigh(param_13), m_atmo_phase_mie(param_14, param_15));
    float m_t_low = 0.0;
    float m_r_top = material.m_atmo_radii.x + material.m_cloud_top_max;
    if ((m_shadow_steps > 0) && (m_r0 < m_r_top))
    {
        float _7930;
        if (m_ground)
        {
            _7930 = m_t_max;
        }
        else
        {
            float param_16 = m_r0;
            float param_17 = m_mu;
            float param_18 = m_r_top;
            bool param_19 = true;
            _7930 = m_atmo_ray_sphere(param_16, param_17, param_18, param_19);
        }
        m_t_low = fast::min(fast::min(_7930, m_t_max), 200000.0);
    }
    float3 m_lum = float3(0.0);
    float3 m_thr = float3(1.0);
    float m_t_near = fast::min(m_t_low, 60000.0);
    m_r_far = !(m_ground && (m_t_max <= m_t_near));
    bool _7969;
    float _7984;
    float _7997;
    int _8011;
    int _8018;
    for (int m_k = 0; m_k < 3; m_k++)
    {
        if (m_k == 0)
        {
            _7969 = m_p_part == 2;
        }
        else
        {
            _7969 = m_p_part == 1;
        }
        if (_7969)
        {
            continue;
        }
        if (m_k == 0)
        {
            _7984 = 0.0;
        }
        else
        {
            _7984 = (m_k == 1) ? m_t_near : m_t_low;
        }
        float m_t_a = _7984;
        if (m_k == 0)
        {
            _7997 = m_t_near;
        }
        else
        {
            _7997 = (m_k == 1) ? m_t_low : m_t_max;
        }
        float m_t_b = _7997;
        if (m_k == 0)
        {
            _8011 = m_shadow_steps;
        }
        else
        {
            if (m_k == 1)
            {
                _8018 = (m_shadow_steps > 0) ? 8 : 0;
            }
            else
            {
                _8018 = m_steps;
            }
            _8011 = _8018;
        }
        int m_n = _8011;
        float3 param_20 = m_origin;
        float3 param_21 = m_rd;
        float param_22 = m_t_a;
        float param_23 = m_t_b;
        int param_24 = m_n;
        float param_25 = m_jitter;
        bool param_26 = m_k < 2;
        float2 param_27 = m_cam_xz;
        float3 param_28 = m_l0;
        float3 param_29 = m_e0;
        float3 param_30 = m_l1;
        float3 param_31 = m_e1;
        float4 param_32 = m_phases;
        float param_33 = m_aerosol_from;
        float3 param_34 = m_lum;
        float3 param_35 = m_thr;
        m_atmo_march(param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, param_34, param_35, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_atmo_transmittance, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_atmo_cloud_shadow_map, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, m_atmo_multiscatter_lut);
        m_lum = param_34;
        m_thr = param_35;
    }
    bool _8070 = m_ground && (m_t_max < m_max_dist);
    bool _8081;
    if (_8070)
    {
        bool _8074 = m_p_part != 1;
        bool _8080;
        if (!_8074)
        {
            _8080 = !m_r_far;
        }
        else
        {
            _8080 = _8074;
        }
        _8081 = _8080;
    }
    else
    {
        _8081 = _8070;
    }
    if (_8081)
    {
        float3 m_gp = m_origin + (m_rd * m_t_max);
        float3 m_up = fast::normalize(m_gp);
        float m_g0 = dot(m_up, m_l0);
        float m_g1 = dot(m_up, m_l1);
        float param_36 = material.m_atmo_radii.x + 1.0;
        float param_37 = m_g0;
        float param_38 = material.m_atmo_radii.x + 1.0;
        float param_39 = m_g1;
        float3 m_lit = ((m_e0 * m_atmo_light_transmittance(param_36, param_37, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance)) * fast::max(m_g0, 0.0)) + ((m_e1 * m_atmo_light_transmittance(param_38, param_39, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance)) * fast::max(m_g1, 0.0));
        float param_40 = material.m_atmo_radii.x + 1.0;
        float param_41 = m_g0;
        float3 m_ga0 = m_atmo_sun_aerosol(param_40, param_41, material);
        float param_42 = material.m_atmo_radii.x + 1.0;
        float param_43 = m_g0;
        float param_44 = material.m_atmo_radii.x + 1.0;
        float param_45 = m_g1;
        float param_46 = material.m_atmo_radii.x + 1.0;
        float param_47 = m_g1;
        m_lit = (((m_e0 * m_atmo_light_transmittance(param_42, param_43, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance)) * m_ga0) * fast::max(m_g0, 0.0)) + (((m_e1 * m_atmo_light_transmittance(param_44, param_45, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance)) * exp(-m_atmo_aerosol_tau(param_46, param_47, material))) * fast::max(m_g1, 0.0));
        float param_48 = m_g0;
        float param_49 = material.m_atmo_radii.x + 1.0;
        float param_50 = m_g0;
        float param_51 = m_g1;
        float _8194;
        if (material.m_atmo_aerosol_in_tables != 0u)
        {
            _8194 = 1.0;
        }
        else
        {
            float param_52 = material.m_atmo_radii.x + 1.0;
            float param_53 = m_g1;
            _8194 = exp((-0.2800000011920928955078125) * m_atmo_aerosol_tau(param_52, param_53, material));
        }
        float3 m_sky_lit = ((m_e0 * m_atmo_sky_irradiance(param_48, SAMPLER_LINEAR_CLAMP, m_atmo_sky_irradiance_lut)) * m_atmo_ms_aerosol(param_49, param_50, material)) + ((m_e1 * m_atmo_sky_irradiance(param_51, SAMPLER_LINEAR_CLAMP, m_atmo_sky_irradiance_lut)) * _8194);
        if (((m_shadow_steps > 0) && (m_t_max < 200000.0)) && (m_g0 > 0.0))
        {
            float m_foot = (m_t_max * m_pixel_angle) / fast::max(-dot(m_rd, m_up), 0.00999999977648258209228515625);
            float3 param_54 = m_gp;
            float3 param_55 = m_l0;
            float2 param_56 = m_cam_xz;
            float param_57 = m_t_max / float(m_shadow_steps);
            float param_58 = m_t_max;
            float param_59 = m_foot;
            float2 m_c = m_atmo_cloud_transmittance(param_54, param_55, param_56, param_57, param_58, param_59, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_atmo_cloud_shadow_map, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP);
            float param_60 = material.m_atmo_radii.x + 1.0;
            float param_61 = m_g0;
            float param_62 = material.m_atmo_radii.x + 1.0;
            float param_63 = m_g1;
            float param_64 = material.m_atmo_radii.x + 1.0;
            float param_65 = m_g1;
            m_lit = ((((m_e0 * m_atmo_light_transmittance(param_60, param_61, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance)) * m_ga0) * fast::max(m_g0, 0.0)) * mix(m_c.y, m_c.x, 0.800000011920928955078125)) + (((m_e1 * m_atmo_light_transmittance(param_62, param_63, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance)) * exp(-m_atmo_aerosol_tau(param_64, param_65, material))) * fast::max(m_g1, 0.0));
            m_sky_lit *= m_c.y;
        }
        m_lit += m_sky_lit;
        float _8303;
        if (material.m_atmo_near_ground.w > 0.0)
        {
            _8303 = smoothstep(0.5 * material.m_atmo_near_ground.w, material.m_atmo_near_ground.w, m_t_max);
        }
        else
        {
            _8303 = 1.0;
        }
        float m_far_share = _8303;
        float3 m_ground_albedo = mix(material.m_atmo_near_ground.xyz, material.m_atmo_ground_albedo, float3(m_far_share));
        m_lum += (((m_thr * mix(m_ground_albedo, float3(0.0199999995529651641845703125), float3(material.m_atmo_far_water * m_far_share))) / float3(3.1415927410125732421875)) * m_lit);
    }
    m_transmittance_out = m_thr;
    return float4(m_lum, ((m_thr.x + m_thr.y) + m_thr.z) / 3.0);
}

static inline __attribute__((always_inline))
float2 m_atmo_view_table_uv(thread const float3& m_rd, thread const float& m_cam_h, thread const float& m_table_h, constant MaterialUniforms& material)
{
    float m_r = material.m_atmo_radii.x + fast::max(m_cam_h, 1.0);
    float m_beta = acos(fast::clamp(sqrt(fast::max((m_r * m_r) - (material.m_atmo_radii.x * material.m_atmo_radii.x), 0.0)) / m_r, -1.0, 1.0));
    float m_zh = 3.1415927410125732421875 - m_beta;
    float m_z = acos(fast::clamp(m_rd.y, -1.0, 1.0));
    float m_v;
    if (m_z < m_zh)
    {
        m_v = 0.5 * (1.0 - sqrt(fast::max(1.0 - (m_z / m_zh), 0.0)));
    }
    else
    {
        m_v = 0.5 + (0.5 * sqrt(fast::clamp((m_z - m_zh) / fast::max(m_beta, 9.9999999747524270787835121154785e-07), 0.0, 1.0)));
    }
    float m_u = (precise::atan2(m_rd.z, m_rd.x) / 6.283185482025146484375) + 0.5;
    return float2(m_u, ((m_v * (m_table_h - 1.0)) + 0.5) / m_table_h);
}

static inline __attribute__((always_inline))
float2 m_atmo_view_lut_uv(thread const float3& m_rd, thread const float& m_cam_h, constant MaterialUniforms& material)
{
    float3 param = m_rd;
    float param_1 = m_cam_h;
    float param_2 = 128.0;
    return m_atmo_view_table_uv(param, param_1, param_2, material);
}

static inline __attribute__((always_inline))
float4 m_atmo_scatter(thread const float& m_cam_h, thread const float3& m_rd, thread const float3& m_l0, thread const float3& m_e0, thread const float3& m_l1, thread const float3& m_e1, thread const float& m_max_dist, thread const int& m_steps, thread const float& m_jitter, thread const int& m_shadow_steps, thread const float2& m_cam_xz, thread const float& m_aerosol_from, thread const float& m_pixel_angle, thread float3& m_transmittance_out, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture2d<float> m_atmo_cloud_shadow_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> m_atmo_multiscatter_lut, texture2d<float> m_atmo_sky_irradiance_lut)
{
    float param = m_cam_h;
    float3 param_1 = m_rd;
    float3 param_2 = m_l0;
    float3 param_3 = m_e0;
    float3 param_4 = m_l1;
    float3 param_5 = m_e1;
    float param_6 = m_max_dist;
    int param_7 = m_steps;
    float param_8 = m_jitter;
    int param_9 = m_shadow_steps;
    float2 param_10 = m_cam_xz;
    float param_11 = m_aerosol_from;
    float param_12 = m_pixel_angle;
    int param_13 = 0;
    float3 param_14;
    bool param_15;
    float4 _8390 = m_atmo_scatter_part(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_atmo_transmittance, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_atmo_cloud_shadow_map, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, m_atmo_multiscatter_lut, m_atmo_sky_irradiance_lut);
    m_transmittance_out = param_14;
    bool m_far_part = param_15;
    return _8390;
}

static inline __attribute__((always_inline))
float3 m_milky_way_radiance(thread const float3& m_p_dir, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_milky_way)
{
    float3 m_g = float3x3(float3(-0.054875560104846954345703125, 0.4941094219684600830078125, -0.86766612529754638671875), float3(-0.873437106609344482421875, -0.444829642772674560546875, -0.19807636737823486328125), float3(-0.4838350117206573486328125, 0.74698221683502197265625, 0.4559837877750396728515625)) * fast::normalize(transpose(material.m_star_sky_basis) * m_p_dir);
    float2 m_uv = float2(0.5 - (precise::atan2(m_g.y, m_g.x) / 6.283185482025146484375), 0.5 - (asin(fast::clamp(m_g.z, -1.0, 1.0)) / 3.1415927410125732421875));
    return m_milky_way.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_uv, level(material.m_milky_way_blur_lod)).xyz * (material.m_milky_way_luminance * material.m_star_energy_per_lux);
}

static inline __attribute__((always_inline))
float3 m_town_light_at(thread const float3& m_p, thread float3& m_r_dir, constant MaterialUniforms& material)
{
    float3 m_sum = float3(0.0);
    m_r_dir = float3(0.0, 9.9999999747524270787835121154785e-07, 0.0);
    for (int m_i = 0; m_i < min(material.m_town_count, 8); m_i++)
    {
        float4 m_tp = material.m_town_pos[m_i];
        float3 m_v = m_p - m_tp.xyz;
        float m_z = m_v.y;
        float m_d2 = dot(m_v, m_v);
        if ((m_z <= 1.0) || (m_d2 > 16000000000.0))
        {
            continue;
        }
        float m_d = sqrt(m_d2);
        float m_cpsi = m_z / m_d;
        float m_psi = acos(fast::clamp(m_cpsi, 0.0, 1.0));
        float m_r2 = m_tp.w * m_tp.w;
        float3 m_intensity = (material.m_town_exitance[m_i] * (m_r2 * m_cpsi)) + (material.m_town_direct[m_i] * (((m_psi * m_psi) * m_psi) * m_psi));
        float m_ha = (material.m_atmo_aerosol.z * (1.0 - exp((-m_z) / material.m_atmo_aerosol.z))) / m_z;
        float m_hm = (material.m_atmo_rayleigh_height * (1.0 - exp((-m_z) / material.m_atmo_rayleigh_height))) / m_z;
        float3 m_tau = (float3(material.m_atmo_aerosol.y * m_ha) + (material.m_atmo_rayleigh * m_hm)) * m_d;
        float3 m_e = (m_intensity / float3(m_d2 + m_r2)) * exp(-m_tau);
        m_sum += m_e;
        m_r_dir += ((m_v / float3(m_d)) * dot(m_e, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
    }
    m_r_dir = fast::normalize(m_r_dir);
    return m_sum;
}

static inline __attribute__((always_inline))
float m_henyey_greenstein(thread const float& m_cos_theta, thread const float& m_g)
{
    return (0.079577468335628509521484375 * (1.0 - (m_g * m_g))) / powr((1.0 + (m_g * m_g)) - ((2.0 * m_g) * m_cos_theta), 1.5);
}

static inline __attribute__((always_inline))
float3 m_town_air_glow(thread const float3& m_cam, thread const float3& m_rd, thread const float& m_t_max, constant MaterialUniforms& material)
{
    float3 m_sum = float3(0.0);
    bool _20117 = material.m_town_count == 0;
    bool _20124;
    if (!_20117)
    {
        _20124 = material.m_star_energy_per_lux <= 0.0;
    }
    else
    {
        _20124 = _20117;
    }
    if (_20124)
    {
        return m_sum;
    }
    float m_t_end = fast::min(m_t_max, 100000.0);
    if (m_rd.y < (-0.001000000047497451305389404296875))
    {
        m_t_end = fast::min(m_t_end, fast::max(m_cam.y, 1.0) / (-m_rd.y));
    }
    float3 m_tau_v = float3(0.0);
    float m_t_prev = 0.0;
    float3 param_1;
    for (int m_k = 0; m_k < 16; m_k++)
    {
        float m_f = (float(m_k) + 1.0) / 16.0;
        float m_t = (m_t_end * m_f) * m_f;
        float m_dt = m_t - m_t_prev;
        float3 m_q = m_cam + (m_rd * (m_t - (0.5 * m_dt)));
        m_t_prev = m_t;
        float m_h = fast::max(m_q.y, 0.0);
        float3 m_b_r = material.m_atmo_rayleigh * exp((-m_h) / material.m_atmo_rayleigh_height);
        float m_dens_a = exp((-fast::max(m_h - material.m_atmo_aerosol.w, 0.0)) / material.m_atmo_aerosol.z);
        float3 param = m_q;
        float3 _20211 = m_town_light_at(param, param_1, material);
        float3 m_dir = param_1;
        float3 m_e = _20211;
        float m_c = -dot(m_dir, m_rd);
        float param_2 = m_c;
        float param_3 = 0.64999997615814208984375;
        float3 m_scatter = (m_b_r * (0.0596831031143665313720703125 * (1.0 + (m_c * m_c)))) + float3((material.m_atmo_aerosol.x * m_dens_a) * m_henyey_greenstein(param_2, param_3));
        float3 m_ext = (m_b_r + float3(material.m_atmo_aerosol.y * m_dens_a)) * m_dt;
        m_sum += (((m_e * m_scatter) * m_dt) * exp((-m_tau_v) - (m_ext * 0.5)));
        m_tau_v += m_ext;
    }
    return m_sum * material.m_star_energy_per_lux;
}

static inline __attribute__((always_inline))
float3 m_cloud_sky_light(thread const float3& m_l0, thread const float3& m_e0, thread const float3& m_l1, thread const float3& m_e1, thread const float2& m_cam_xz, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture2d<float> m_atmo_cloud_shadow_map, sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, texture2d<float> m_atmo_multiscatter_lut, texture2d<float> m_atmo_sky_irradiance_lut)
{
    float2 m_sun_h = fast::normalize(m_l0.xz + float2(9.9999997473787516355514526367188e-05, 0.0));
    m_sun_h = float2((0.865999996662139892578125 * m_sun_h.x) - (0.5 * m_sun_h.y), (0.5 * m_sun_h.x) + (0.865999996662139892578125 * m_sun_h.y));
    float3 m_d_to = float3(m_sun_h.x * 0.865999996662139892578125, 0.5, m_sun_h.y * 0.865999996662139892578125);
    float3 m_d_away = float3(-m_d_to.x, 0.5, -m_d_to.z);
    float3 m_sum = float3(0.0);
    float3 _8611;
    float3 param_13;
    for (int m_k = 0; m_k < 3; m_k++)
    {
        if (m_k == 0)
        {
            _8611 = float3(0.0, 1.0, 0.0);
        }
        else
        {
            _8611 = (m_k == 1) ? m_d_to : m_d_away;
        }
        float3 m_dir = _8611;
        float param = material.m_cloud_base_height;
        float3 param_1 = m_dir;
        float3 param_2 = m_l0;
        float3 param_3 = m_e0;
        float3 param_4 = m_l1;
        float3 param_5 = m_e1;
        float param_6 = 999999995904.0;
        int param_7 = (m_k == 0) ? 8 : 6;
        float param_8 = 0.5;
        int param_9 = 0;
        float2 param_10 = m_cam_xz;
        float param_11 = 0.0;
        float param_12 = 0.0;
        float4 _8652 = m_atmo_scatter(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_atmo_transmittance, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_atmo_cloud_shadow_map, SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, m_atmo_multiscatter_lut, m_atmo_sky_irradiance_lut);
        float3 m_t_up = param_13;
        m_sum += (_8652.xyz * ((m_k == 0) ? 0.4000000059604644775390625 : 0.300000011920928955078125));
    }
    return m_sum;
}

static inline __attribute__((always_inline))
float4 sky_quarter_res_table(thread const float2& p_uv)
{
    return float4(0.0);
}

static inline __attribute__((always_inline))
float m_march_jitter(thread const float2& m_p_pixel, thread const float& m_p_time)
{
    float2 m_p = m_p_pixel + float2(5.588237762451171875 * float(spvSMod(int(floor(m_p_time * 60.0)), 64)));
    return fract(52.98291778564453125 * fract(dot(m_p, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
}

static inline __attribute__((always_inline))
float m_march_jitter_revisit(thread const float2& m_p_pixel, thread const uint& m_p_frame, constant SkySceneData& sky_scene_data)
{
    uint m_n = sky_scene_data.reprojection_period;
    float2 m_p = m_p_pixel + float2(5.588237762451171875 * float(m_p_frame % m_n));
    float m_ign = fract(52.98291778564453125 * fract(dot(m_p, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
    return fract(m_ign + (0.61803400516510009765625 * float((m_p_frame / m_n) & 1023u)));
}

static inline __attribute__((always_inline))
float2 sky_far_panorama_uv(thread const float3& p_dir, constant SkySceneData& sky_scene_data)
{
    float4 band = sky_scene_data.far_panorama_band;
    bool _1277 = sky_scene_data.far_panorama_origin.w < 0.5;
    bool _1284;
    if (!_1277)
    {
        _1284 = band.z < 1.0;
    }
    else
    {
        _1284 = _1277;
    }
    if (_1284)
    {
        return float2(-1.0);
    }
    float v = (asin(fast::clamp(p_dir.y, -1.0, 1.0)) - band.x) / (band.y - band.x);
    float half_texel = 0.5 / band.z;
    bool _1310 = v < half_texel;
    bool _1318;
    if (!_1310)
    {
        _1318 = v > (1.0 - half_texel);
    }
    else
    {
        _1318 = _1310;
    }
    if (_1318)
    {
        return float2(-1.0);
    }
    return float2(fract((precise::atan2(p_dir.x, -p_dir.z) * 0.15915493667125701904296875) + 1.0), v);
}

static inline __attribute__((always_inline))
float4 sky_far_panorama(thread const float3& p_dir, constant SkySceneData& sky_scene_data, texture2d<float> far_panorama_color, sampler SAMPLER_LINEAR_REPEAT)
{
    float3 param = p_dir;
    float2 uv = sky_far_panorama_uv(param, sky_scene_data);
    if (uv.x < 0.0)
    {
        return float4(0.0, 0.0, 0.0, -1.0);
    }
    return far_panorama_color.sample(SAMPLER_LINEAR_REPEAT, uv, level(0.0));
}

static inline __attribute__((always_inline))
float sky_far_panorama_depth(thread const float3& p_dir, constant SkySceneData& sky_scene_data, texture2d<float> far_panorama_depth, sampler SAMPLER_NEAREST_CLAMP)
{
    float3 param = p_dir;
    float2 uv = sky_far_panorama_uv(param, sky_scene_data);
    if (uv.x < 0.0)
    {
        return -1.0;
    }
    int2 size = int2(sky_scene_data.far_panorama_band.wz);
    int2 texel = clamp(int2(uv * float2(size)), int2(0), size - int2(1));
    return far_panorama_depth.read(uint2(texel), 0).x;
}

static inline __attribute__((always_inline))
void m_far_panorama_read(thread const float3& m_rd, thread const int& m_segs, thread float2& m_r_range, thread float4& m_r_far, thread float& m_r_far_depth, constant SkySceneData& sky_scene_data, texture2d<float> far_panorama_color, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> far_panorama_depth, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, constant Params& params)
{
    m_r_range = float2(0.0, 1000000015047466219876688855040.0);
    m_r_far = float4(0.0, 0.0, 0.0, 1.0);
    m_r_far_depth = 0.0;
    bool _8778;
    if (!false)
    {
        _8778 = material.m_cloud_far_panorama < 0.5;
    }
    else
    {
        _8778 = false;
    }
    bool _8785;
    if (!_8778)
    {
        _8785 = sky_scene_data.far_panorama_origin.w < 0.5;
    }
    else
    {
        _8785 = _8778;
    }
    if (_8785 || (m_segs > 1))
    {
        return;
    }
    float3 m_off = float3(params.position) - sky_scene_data.far_panorama_origin.xyz;
    if (length(m_off) > (material.m_cloud_far_panorama_reach * material.m_cloud_far_split))
    {
        return;
    }
    float3 param = m_rd;
    float4 m_f = sky_far_panorama(param, sky_scene_data, far_panorama_color, SAMPLER_LINEAR_REPEAT);
    if (m_f.w < 0.0)
    {
        return;
    }
    float3 param_1 = m_rd;
    float m_fd = sky_far_panorama_depth(param_1, sky_scene_data, far_panorama_depth, SAMPLER_NEAREST_CLAMP);
    bool _8825 = m_fd > 0.0;
    bool _8832;
    if (_8825)
    {
        _8832 = dot(m_off, m_off) > 1.0;
    }
    else
    {
        _8832 = _8825;
    }
    if (_8832)
    {
        float3 m_d0 = fast::normalize(m_off + (m_rd * m_fd));
        float3 param_2 = m_d0;
        float4 m_f0 = sky_far_panorama(param_2, sky_scene_data, far_panorama_color, SAMPLER_LINEAR_REPEAT);
        float3 param_3 = m_d0;
        float m_fd0 = sky_far_panorama_depth(param_3, sky_scene_data, far_panorama_depth, SAMPLER_NEAREST_CLAMP);
        if (m_f0.w >= 0.0)
        {
            m_f = m_f0;
            float _8858;
            if (m_fd0 > 0.0)
            {
                _8858 = length((m_d0 * m_fd0) - m_off);
            }
            else
            {
                _8858 = m_fd0;
            }
            m_fd = _8858;
        }
    }
    m_r_range = float2(0.0, material.m_cloud_far_split);
    m_r_far = m_f;
    m_r_far_depth = fast::max(m_fd, 0.0);
}

static inline __attribute__((always_inline))
float2 m_wc_mid_warp(thread const float2& m_q)
{
    float2 param = (m_q / float2(3000.0)) + float2(1.2999999523162841796875, 7.099999904632568359375);
    float2 param_1 = (m_q / float2(3000.0)) + float2(6.19999980926513671875, 2.7999999523162841796875);
    return (float2(m_wc_value_noise(param), m_wc_value_noise(param_1)) - float2(0.5)) * 1200.0;
}

static inline __attribute__((always_inline))
float m_wc_mid_cover(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float m_c = 0.0;
    if (material.m_cloud_mid_cover > 0.001000000047497451305389404296875)
    {
        float2 param = m_xz - material.m_cloud_mid_drift;
        float2 param_1 = ((m_xz + m_wc_mid_warp(param)) + float2(4721.0, 8363.0)) - (material.m_cloud_mid_drift - material.m_cloud_drift);
        float param_2 = material.m_cloud_mid_scale;
        float m_n = m_wc_cover_noise_at(param_1, param_2, material);
        m_c = fast::clamp(((m_n - (1.0 - material.m_cloud_mid_cover)) / fast::max(material.m_cloud_mid_cover, 0.001000000047497451305389404296875)) * 1.5, 0.0, 1.0) * fast::min(1.0, 2.0 * material.m_cloud_mid_cover);
    }
    for (int m_i = 0; m_i < material.m_cloud_storm_count; m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        float2 m_centre = m_s.xy + (material.m_cloud_high_dir * (1.2000000476837158203125 * m_s.z));
        float2 m_d = m_xz - m_centre;
        m_c = 1.0 - ((1.0 - m_c) * (1.0 - ((0.60000002384185791015625 * exp((-dot(m_d, m_d)) / ((4.0 * m_s.z) * m_s.z))) * m_s.w)));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float2 m_sphere_hits(thread const float3& m_ro, thread const float3& m_rd, thread const float& m_r)
{
    float m_b = dot(m_ro, m_rd);
    float m_c = dot(m_ro, m_ro) - (m_r * m_r);
    float m_disc = (m_b * m_b) - m_c;
    if (m_disc < 0.0)
    {
        return float2(-1.0);
    }
    float m_s = sqrt(m_disc);
    return float2((-m_b) - m_s, (-m_b) + m_s);
}

static inline __attribute__((always_inline))
float m_draine(thread const float& m_cos_theta, thread const float& m_g, thread const float& m_alpha)
{
    float param = m_cos_theta;
    float param_1 = m_g;
    return (m_henyey_greenstein(param, param_1) * (1.0 + ((m_alpha * m_cos_theta) * m_cos_theta))) / (1.0 + ((m_alpha * (1.0 + ((2.0 * m_g) * m_g))) / 3.0));
}

static inline __attribute__((always_inline))
float m_cloud_phase(thread const float& m_cos_theta, thread const float& m_p_c, constant MaterialUniforms& material)
{
    float m_d = material.m_cloud_droplet_size;
    float m_g_hg = exp((-0.099056698381900787353515625) / (m_d - 1.6715400218963623046875));
    float m_g_d = exp(((-2.20678997039794921875) / (m_d + 3.9102900028228759765625)) - 0.4289340078830718994140625);
    float m_alpha = exp(3.6248900890350341796875 - (8.29288005828857421875 / (m_d + 5.528250217437744140625)));
    float m_w_d = exp(((-0.59908497333526611328125) / (m_d - 0.641583025455474853515625)) - 0.665888011455535888671875);
    float param = m_cos_theta;
    float param_1 = m_g_hg * m_p_c;
    float param_2 = m_cos_theta;
    float param_3 = m_g_d * m_p_c;
    float param_4 = m_alpha;
    float m_ph = mix(m_henyey_greenstein(param, param_1), m_draine(param_2, param_3, param_4), m_w_d);
    return fast::max(m_ph, material.m_cloud_back_scatter / 12.56637096405029296875);
}

static inline __attribute__((always_inline))
float sky_segment_front_transmittance(thread const float& p_segment_transmittance)
{
    return 1.0;
}

static inline __attribute__((always_inline))
void m_cloud_light_add(thread m_CloudLit& m_l, thread const float3& m_rd, thread const float& m_p_sigma, constant MaterialUniforms& material)
{
    float m_e = m_p_sigma * m_l.m_s;
    if (m_l.m_ph == 0)
    {
        m_l.m_tau_near += m_e;
    }
    else
    {
        if (m_l.m_ph == 1)
        {
            m_l.m_tau += m_e;
            bool _11692 = !bool(m_l.m_near_detailed);
            bool _11699;
            if (_11692)
            {
                _11699 = m_l.m_j < 2;
            }
            else
            {
                _11699 = _11692;
            }
            if (_11699)
            {
                m_l.m_tau_near += m_e;
            }
            m_l.m_d += m_l.m_step_l;
            m_l.m_step_l *= 2.0;
        }
        else
        {
            if (m_l.m_ph == 2)
            {
                m_l.m_tau_b = m_e;
            }
            else
            {
                if (m_l.m_ph == 3)
                {
                    m_l.m_tau_top += m_e;
                    m_l.m_top_d += m_l.m_s;
                    m_l.m_top_step *= 2.0;
                }
                else
                {
                    if (m_l.m_ph == 4)
                    {
                        m_l.m_up_tau = m_e;
                    }
                    else
                    {
                        if (m_l.m_ph == 5)
                        {
                            m_l.m_probes += (((m_l.m_j == 0) ? 0.4000000059604644775390625 : 0.20000000298023223876953125) * exp(-m_e));
                        }
                        else
                        {
                            m_l.m_tl += m_e;
                            if (m_l.m_j == 2)
                            {
                                float3 m_lv = material.m_cloud_lights[m_l.m_li].xyz - m_l.m_p;
                                float m_ld2 = dot(m_lv, m_lv);
                                float m_reach = material.m_cloud_lights[m_l.m_li].w;
                                float m_win = fast::clamp(1.0 - ((m_ld2 * m_ld2) / (((m_reach * m_reach) * m_reach) * m_reach)), 0.0, 1.0);
                                float3 m_e_l = (material.m_cloud_light_colors[m_l.m_li] * (material.m_cloud_brightness * material.m_atmo_light_units)) * ((m_win * m_win) / (m_ld2 + 100.0));
                                float m_through = exp(-m_l.m_tl);
                                float param = dot(m_rd, m_lv / float3(fast::max(sqrt(m_ld2), 0.001000000047497451305389404296875)));
                                float param_1 = 0.60000002384185791015625;
                                m_l.m_point += (m_e_l * ((m_through * m_henyey_greenstein(param, param_1)) + (fast::max((1.0 / (1.0 + (0.1124999821186065673828125 * m_l.m_tl))) - m_through, 0.0) * 0.15915493667125701904296875)));
                                m_l.m_tl = 0.0;
                                m_l.m_li++;
                                m_l.m_j = -1;
                            }
                        }
                    }
                }
            }
        }
    }
    m_l.m_j++;
}

static inline __attribute__((always_inline))
bool m_sky_vis_read(thread const float3& m_p, thread float4& m_r_probes, thread float& m_r_up, thread float& m_r_edge, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_sky_vis)
{
    m_r_probes = float4(0.0);
    m_r_up = 0.0;
    m_r_edge = 1.0;
    bool _12284 = material.m_cloud_sky_vis_grid < 0.5;
    bool _12292;
    if (!_12284)
    {
        _12292 = material.m_cloud_sky_vis_box.w < 0.5;
    }
    else
    {
        _12292 = _12284;
    }
    if (_12292)
    {
        return false;
    }
    float m_n = float(int2(m_cloud_sky_vis.get_width(), m_cloud_sky_vis.get_height()).y) / 8.0;
    float2 m_g = (((m_p.xz - (material.m_cloud_drift - material.m_cloud_sky_vis_y.zw)) - material.m_cloud_sky_vis_box.xy) / float2(material.m_cloud_sky_vis_box.z)) - float2(0.5);
    float m_l = ((m_p.y - material.m_cloud_sky_vis_y.x) / material.m_cloud_sky_vis_y.y) - 0.5;
    bool _12339 = any(m_g < float2(0.0));
    bool _12349;
    if (!_12339)
    {
        _12349 = any(m_g > float2(m_n - 1.0));
    }
    else
    {
        _12349 = _12339;
    }
    if ((_12349 || (m_l < (-0.5))) || (m_l > 31.5))
    {
        return false;
    }
    m_l = fast::clamp(m_l, 0.0, 31.0);
    float2 m_e = abs((((m_g + float2(0.5)) / float2(m_n)) * 2.0) - float2(1.0));
    m_r_edge = smoothstep(0.800000011920928955078125, 1.0, fast::max(m_e.x, m_e.y));
    float m_l0 = floor(m_l);
    float m_l1 = fast::min(m_l0 + 1.0, 31.0);
    float2 m_size = float2(8.0 * m_n);
    float2 m_uv = m_g + float2(0.5);
    float2 m_t0 = float2((mod(m_l0, 4.0) * 2.0) * m_n, floor(m_l0 / 4.0) * m_n);
    float2 m_t1 = float2((mod(m_l1, 4.0) * 2.0) * m_n, floor(m_l1 / 4.0) * m_n);
    float m_w = m_l - m_l0;
    m_r_probes = mix(m_cloud_sky_vis.sample(SAMPLER_LINEAR_CLAMP, ((m_t0 + m_uv) / m_size), level(0.0)), m_cloud_sky_vis.sample(SAMPLER_LINEAR_CLAMP, ((m_t1 + m_uv) / m_size), level(0.0)), float4(m_w));
    m_r_up = mix(m_cloud_sky_vis.sample(SAMPLER_LINEAR_CLAMP, (((m_t0 + float2(m_n, 0.0)) + m_uv) / m_size), level(0.0)).x, m_cloud_sky_vis.sample(SAMPLER_LINEAR_CLAMP, (((m_t1 + float2(m_n, 0.0)) + m_uv) / m_size), level(0.0)).x, m_w);
    return true;
}

static inline __attribute__((always_inline))
void m_cloud_light_setup(thread m_CloudLit& m_l, thread const float3& m_sun_dir, thread const int& m_light_steps, thread const float& m_p_step, thread const float& m_p_pixel, thread const float& m_p_occ_t, thread bool& m_r_near_reuse, thread const float& m_p_near_tau, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture3d<float> m_cloud_light_grid, texture2d<float> m_cloud_sky_vis)
{
    float _12476;
    if (bool(m_l.m_cheap))
    {
        _12476 = 0.0;
    }
    else
    {
        _12476 = material.m_cloud_light_grid_read;
    }
    float m_g_read = _12476;
    m_l.m_ph = 1;
    m_l.m_j = 0;
    m_l.m_s = 0.0;
    m_l.m_fp = 0.0;
    m_l.m_tau_near = 0.0;
    m_l.m_d = 0.0;
    m_l.m_coarse = m_light_steps;
    m_l.m_step_l = 25.0;
    bool _12495 = m_l.m_vis > 0.1500000059604644775390625;
    bool _12501;
    if (_12495)
    {
        _12501 = material.m_cloud_light_near > 0.5;
    }
    else
    {
        _12501 = _12495;
    }
    if (_12501)
    {
        m_l.m_fp = fast::max(64.0, 4.0 * fast::min(m_p_step, m_l.m_t * m_p_pixel));
        bool _12516 = material.m_cloud_light_lod >= 2;
        bool _12522;
        if (_12516)
        {
            _12522 = m_l.m_vis < 0.3499999940395355224609375;
        }
        else
        {
            _12522 = _12516;
        }
        m_r_near_reuse = _12522 && (!m_r_near_reuse);
        if (m_r_near_reuse)
        {
            m_l.m_tau_near = m_p_near_tau;
        }
        else
        {
            m_l.m_ph = 0;
        }
        m_l.m_d = 64.0;
        m_l.m_step_l = 64.0;
        m_l.m_coarse = m_light_steps - 1;
    }
    m_l.m_near_detailed = short(m_l.m_coarse < m_light_steps);
    m_l.m_tau = m_l.m_tau_near;
    float m_grid_dy = (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x) / float(int3(m_cloud_light_grid.get_width(), m_cloud_light_grid.get_height(), m_cloud_light_grid.get_depth()).z);
    m_l.m_grid_f = (((m_l.m_p.y + (m_sun_dir.y * m_g_read)) - material.m_cloud_light_grid_y.x) / m_grid_dy) - 0.5;
    m_l.m_grid_d = m_g_read + (((ceil(m_l.m_grid_f) - m_l.m_grid_f) * m_grid_dy) / fast::max(m_sun_dir.y, 0.0199999995529651641845703125));
    float3 m_gp = m_l.m_p + (m_sun_dir * m_l.m_grid_d);
    float3 m_grid_uvw = float3((m_gp.x - material.m_cloud_light_grid_box.x) / material.m_cloud_light_grid_box.z, (m_gp.z - material.m_cloud_light_grid_box.y) / material.m_cloud_light_grid_box.z, (m_gp.y - material.m_cloud_light_grid_y.x) / (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x));
    bool _12629 = material.m_cloud_light_grid_enabled != 0u;
    bool _12635;
    if (_12629)
    {
        _12635 = material.m_cloud_light_grid_box.w > 0.5;
    }
    else
    {
        _12635 = _12629;
    }
    bool _12642;
    if (_12635)
    {
        _12642 = all(m_grid_uvw >= float3(0.0));
    }
    else
    {
        _12642 = _12635;
    }
    bool _12649;
    if (_12642)
    {
        _12649 = all(m_grid_uvw.xy <= float2(1.0));
    }
    else
    {
        _12649 = _12642;
    }
    m_l.m_grid = short(_12649);
    float2 m_grid_e = abs((m_grid_uvw.xy * 2.0) - float2(1.0));
    float _12660;
    if (bool(m_l.m_grid))
    {
        _12660 = smoothstep(0.800000011920928955078125, 1.0, fast::max(m_grid_e.x, m_grid_e.y));
    }
    else
    {
        _12660 = 1.0;
    }
    m_l.m_far_w = _12660;
    if (bool(m_l.m_grid))
    {
        m_l.m_coarse = 6;
        if (!bool(m_l.m_near_detailed))
        {
            m_l.m_step_l = 64.0;
        }
    }
    bool _12690;
    if (bool(m_l.m_cheap))
    {
        _12690 = !bool(m_l.m_grid);
    }
    else
    {
        _12690 = bool(m_l.m_cheap);
    }
    if (_12690)
    {
        m_l.m_coarse = 0;
        m_l.m_step_l = 256.0;
    }
    m_l.m_top_d = 0.0;
    m_l.m_top_step = 0.0;
    float _12698 = m_l.m_vis;
    bool _12699 = _12698 > 0.1500000059604644775390625;
    bool _12717;
    if (_12699)
    {
        float3 param = m_l.m_p;
        float4 param_1;
        float param_2;
        float param_3;
        bool _12710 = m_sky_vis_read(param, param_1, param_2, param_3, SAMPLER_LINEAR_CLAMP, material, m_cloud_sky_vis);
        m_l.m_sv_probes = param_1;
        m_l.m_sv_up = param_2;
        m_l.m_sv_edge = param_3;
        _12717 = _12710;
    }
    else
    {
        _12717 = _12699;
    }
    m_l.m_sv_on = short(_12717);
    bool _12721 = m_l.m_vis > 0.1500000059604644775390625;
    bool _12733;
    if (_12721)
    {
        bool _12731;
        if (bool(m_l.m_sv_on))
        {
            _12731 = m_l.m_sv_edge <= 0.0;
        }
        else
        {
            _12731 = bool(m_l.m_sv_on);
        }
        _12733 = !_12731;
    }
    else
    {
        _12733 = _12721;
    }
    m_l.m_do_up = short(_12733);
    float _12739;
    if (material.m_cloud_light_lod >= 1)
    {
        _12739 = material.m_cloud_sky_occlusion_reach * ((m_l.m_vis > 0.5) ? 0.25 : 0.5);
    }
    else
    {
        _12739 = -1.0;
    }
    float m_occ_keep = _12739;
    bool _12753 = material.m_cloud_sky_occlusion_reach > 0.0;
    bool _12759;
    if (_12753)
    {
        _12759 = m_l.m_vis > 0.1500000059604644775390625;
    }
    else
    {
        _12759 = _12753;
    }
    bool _12769;
    if (_12759)
    {
        _12769 = abs(m_l.m_t - m_p_occ_t) < m_occ_keep;
    }
    else
    {
        _12769 = _12759;
    }
    m_l.m_occ_reuse = short(_12769);
    bool _12773 = !bool(m_l.m_occ_reuse);
    bool _12779;
    if (_12773)
    {
        _12779 = material.m_cloud_sky_occlusion_reach > 0.0;
    }
    else
    {
        _12779 = _12773;
    }
    bool _12785;
    if (_12779)
    {
        _12785 = m_l.m_vis > 0.1500000059604644775390625;
    }
    else
    {
        _12785 = _12779;
    }
    m_l.m_occ_new = short(_12785);
    bool _12801;
    if (bool(m_l.m_occ_new))
    {
        float _12793;
        if (bool(m_l.m_sv_on))
        {
            _12793 = m_l.m_sv_edge;
        }
        else
        {
            _12793 = 1.0;
        }
        _12801 = _12793 > 0.0;
    }
    else
    {
        _12801 = bool(m_l.m_occ_new);
    }
    m_l.m_do_occ = short(_12801);
    m_l.m_tau_b = 0.0;
    m_l.m_tau_top = 0.0;
    m_l.m_up_tau = 0.0;
    m_l.m_probes = 0.0;
    m_l.m_li = 0;
    m_l.m_tl = 0.0;
    m_l.m_point = float3(0.0);
}

static inline __attribute__((always_inline))
bool m_cloud_light_next(thread m_CloudLit& m_l, thread const float3& m_rd, thread const float3& m_sun_dir, thread float3& m_r_q, thread bool& m_r_own_ct, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture3d<float> m_cloud_light_grid)
{
    m_r_q = m_l.m_p;
    m_r_own_ct = false;
    if (m_l.m_ph == 0)
    {
        if (m_l.m_j < 2)
        {
            m_r_q = m_l.m_p + (m_sun_dir * ((m_l.m_j == 0) ? 8.0 : 40.0));
            m_r_own_ct = m_l.m_j == 0;
            m_l.m_s = (m_l.m_j == 0) ? 16.0 : 48.0;
            return true;
        }
        m_l.m_tau = m_l.m_tau_near;
        m_l.m_ph = 1;
        m_l.m_j = 0;
    }
    if (m_l.m_ph == 1)
    {
        bool _11927 = m_l.m_j < m_l.m_coarse;
        bool _11942;
        if (_11927)
        {
            bool _11940;
            if (bool(m_l.m_grid))
            {
                _11940 = m_l.m_d >= (m_l.m_grid_d - 1.0);
            }
            else
            {
                _11940 = bool(m_l.m_grid);
            }
            _11942 = !_11940;
        }
        else
        {
            _11942 = _11927;
        }
        if (_11942)
        {
            if (bool(m_l.m_grid))
            {
                m_l.m_step_l = fast::min(m_l.m_step_l, m_l.m_grid_d - m_l.m_d);
            }
            m_l.m_s = m_l.m_step_l;
            m_r_q = m_l.m_p + (m_sun_dir * (m_l.m_d + (0.5 * m_l.m_step_l)));
            return true;
        }
        m_l.m_ph = 2;
        m_l.m_j = 0;
    }
    if (m_l.m_ph == 2)
    {
        bool _11987;
        if (bool(m_l.m_grid))
        {
            _11987 = m_l.m_j == 0;
        }
        else
        {
            _11987 = bool(m_l.m_grid);
        }
        if (_11987)
        {
            m_l.m_s = ((material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x) / float(int3(m_cloud_light_grid.get_width(), m_cloud_light_grid.get_height(), m_cloud_light_grid.get_depth()).z)) / fast::max(m_sun_dir.y, 0.0199999995529651641845703125);
            m_r_q = m_l.m_p + (m_sun_dir * (m_l.m_grid_d + (0.5 * m_l.m_s)));
            return true;
        }
        m_l.m_ph = 3;
        m_l.m_j = 0;
        m_l.m_top_d = m_l.m_d;
        float _12028;
        if (bool(m_l.m_grid))
        {
            _12028 = fast::max(m_l.m_step_l, 64.0);
        }
        else
        {
            _12028 = m_l.m_step_l;
        }
        m_l.m_top_step = _12028;
    }
    if (m_l.m_ph == 3)
    {
        float m_d_top = (material.m_cloud_top_max - m_l.m_p.y) / fast::max(m_sun_dir.y, 0.0199999995529651641845703125);
        bool _12056;
        if (bool(m_l.m_grid))
        {
            _12056 = m_l.m_far_w > 0.0;
        }
        else
        {
            _12056 = material.m_cloud_light_grid_enabled != 0u;
        }
        bool _12076;
        if (_12056)
        {
            _12076 = m_l.m_j < (bool(m_l.m_cheap) ? 4 : 8);
        }
        else
        {
            _12076 = _12056;
        }
        bool _12083;
        if (_12076)
        {
            _12083 = m_l.m_top_d < m_d_top;
        }
        else
        {
            _12083 = _12076;
        }
        if (_12083)
        {
            m_l.m_s = fast::min(m_l.m_top_step, m_d_top - m_l.m_top_d);
            m_r_q = m_l.m_p + (m_sun_dir * (m_l.m_top_d + (0.5 * m_l.m_s)));
            return true;
        }
        m_l.m_ph = 4;
        m_l.m_j = 0;
    }
    if (m_l.m_ph == 4)
    {
        bool _12121;
        if (bool(m_l.m_do_up))
        {
            _12121 = m_l.m_j == 0;
        }
        else
        {
            _12121 = bool(m_l.m_do_up);
        }
        if (_12121)
        {
            m_l.m_s = 100.0;
            m_r_q = m_l.m_p + float3(0.0, 100.0, 0.0);
            m_r_own_ct = true;
            return true;
        }
        m_l.m_ph = 5;
        m_l.m_j = 0;
    }
    if (m_l.m_ph == 5)
    {
        bool _12144;
        if (bool(m_l.m_do_occ))
        {
            _12144 = m_l.m_j < 4;
        }
        else
        {
            _12144 = bool(m_l.m_do_occ);
        }
        if (_12144)
        {
            float3 m_hv = fast::normalize(float3(-m_rd.x, 0.0, -m_rd.z) + float3(9.9999997473787516355514526367188e-05, 0.0, 0.0));
            float3 m_sv = float3(-m_hv.z, 0.0, m_hv.x);
            float3 _12169;
            if (m_l.m_j == 0)
            {
                _12169 = float3(0.0, 1.0, 0.0);
            }
            else
            {
                float3 _12176;
                if (m_l.m_j == 1)
                {
                    _12176 = m_hv;
                }
                else
                {
                    float3 _12184;
                    if (m_l.m_j == 2)
                    {
                        _12184 = m_sv;
                    }
                    else
                    {
                        _12184 = -m_sv;
                    }
                    _12176 = _12184;
                }
                _12169 = fast::normalize(_12176 + float3(0.0, 0.699999988079071044921875, 0.0));
            }
            float3 m_dir = _12169;
            m_l.m_s = material.m_cloud_sky_occlusion_reach;
            m_r_q = m_l.m_p + (m_dir * material.m_cloud_sky_occlusion_reach);
            m_r_own_ct = m_l.m_j == 0;
            return true;
        }
        m_l.m_ph = 6;
        m_l.m_j = 0;
    }
    for (; m_l.m_li < min(material.m_cloud_light_count, 8); m_l.m_li++)
    {
        float3 m_lv = material.m_cloud_lights[m_l.m_li].xyz - m_l.m_p;
        float m_ld2 = dot(m_lv, m_lv);
        float m_reach = material.m_cloud_lights[m_l.m_li].w;
        if (m_ld2 < (m_reach * m_reach))
        {
            float m_ld = sqrt(m_ld2);
            m_l.m_s = fast::min(m_ld, 600.0) / 3.0;
            m_r_q = m_l.m_p + ((m_lv / float3(fast::max(m_ld, 0.001000000047497451305389404296875))) * (m_l.m_s * (float(m_l.m_j) + 0.5)));
            return true;
        }
    }
    return false;
}

static inline __attribute__((always_inline))
float2 m_light_grid_read(thread const float2& m_xz, thread const float& m_z, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture3d<float> m_cloud_light_grid, texture3d<float> m_cloud_light_grid_prev)
{
    float2 m_v = m_cloud_light_grid.sample(SAMPLER_LINEAR_CLAMP, float3(fast::clamp((m_xz - material.m_cloud_light_grid_box.xy) / float2(material.m_cloud_light_grid_box.z), float2(0.0), float2(1.0)), m_z), level(0.0)).xy;
    if (material.m_cloud_light_grid_prev_box.w > 0.0)
    {
        float2 m_uv = (m_xz - material.m_cloud_light_grid_prev_box.xy) / float2(material.m_cloud_light_grid_prev_box.z);
        bool _12847 = all(m_uv >= float2(0.0));
        bool _12853;
        if (_12847)
        {
            _12853 = all(m_uv <= float2(1.0));
        }
        else
        {
            _12853 = _12847;
        }
        if (_12853)
        {
            m_v = mix(m_v, m_cloud_light_grid_prev.sample(SAMPLER_LINEAR_CLAMP, float3(m_uv, m_z), level(0.0)).xy, float2(material.m_cloud_light_grid_prev_box.w));
        }
    }
    return m_v;
}

static inline __attribute__((always_inline))
float m_sky_vis_azimuth(thread const float4& m_p_probes, thread const float& m_a)
{
    float m_c0 = ((m_p_probes.y + m_p_probes.z) + m_p_probes.w) / 3.0;
    float m_c1 = 0.666666686534881591796875 * (m_p_probes.y - (0.5 * (m_p_probes.z + m_p_probes.w)));
    float m_s1 = (m_p_probes.z - m_p_probes.w) / 1.73205077648162841796875;
    return fast::max((m_c0 + (m_c1 * cos(m_a))) + (m_s1 * sin(m_a)), 0.0);
}

static inline __attribute__((always_inline))
float3 m_cloud_light_shade(thread const m_CloudLit& m_l, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const float3& m_p_phase, thread const float& m_p_toward_sun, thread float& m_r_occ_t, thread float& m_r_occ_v, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture3d<float> m_cloud_light_grid, texture3d<float> m_cloud_light_grid_prev)
{
    float m_grid_dy = (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x) / float(int3(m_cloud_light_grid.get_width(), m_cloud_light_grid.get_height(), m_cloud_light_grid.get_depth()).z);
    float m_grid_z = ((ceil(m_l.m_grid_f) + 0.5) * m_grid_dy) / (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x);
    float m_tau = m_l.m_tau;
    float m_tau_grid = 0.0;
    if (bool(m_l.m_grid))
    {
        float3 m_gp = m_l.m_p + (m_sun_dir * m_l.m_grid_d);
        float m_k_l = m_grid_dy / fast::max(m_sun_dir.y, 0.0199999995529651641845703125);
        float m_tau_b = m_tau + m_l.m_tau_b;
        float3 m_gp_b = m_gp + (m_sun_dir * m_k_l);
        float m_z_b = m_grid_z + (m_grid_dy / (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x));
        if (m_z_b < 1.0)
        {
            float2 param = m_gp_b.xz;
            float param_1 = m_z_b;
            m_tau_b += m_light_grid_read(param, param_1, SAMPLER_LINEAR_CLAMP, material, m_cloud_light_grid, m_cloud_light_grid_prev).x;
        }
        float _13158;
        if (m_grid_z < 1.0)
        {
            float2 param_2 = m_gp.xz;
            float param_3 = m_grid_z;
            _13158 = m_light_grid_read(param_2, param_3, SAMPLER_LINEAR_CLAMP, material, m_cloud_light_grid, m_cloud_light_grid_prev).x;
        }
        else
        {
            _13158 = 0.0;
        }
        float m_tau_a = m_tau + _13158;
        m_tau_grid = mix(m_tau_b, m_tau_a, ceil(m_l.m_grid_f) - m_l.m_grid_f);
    }
    if (bool(m_l.m_grid))
    {
        float _13187;
        if (m_l.m_far_w > 0.0)
        {
            _13187 = mix(m_tau_grid, m_tau + m_l.m_tau_top, m_l.m_far_w);
        }
        else
        {
            _13187 = m_tau_grid;
        }
        m_tau = _13187;
    }
    else
    {
        if (material.m_cloud_light_grid_enabled != 0u)
        {
            m_tau += m_l.m_tau_top;
        }
    }
    float3 m_light = m_sun_radiance * (((exp(-m_tau) * m_p_phase.x) + ((0.5 * exp((-0.5) * m_tau)) * m_p_phase.y)) + ((0.25 * exp((-0.25) * m_tau)) * m_p_phase.z));
    float m_glow = m_p_toward_sun * m_l.m_profile;
    float m_diffuse = 1.0 / (1.0 + ((0.1124999821186065673828125 * m_tau) * mix(2.0, 1.39999997615814208984375, m_glow)));
    float2 param_4 = m_l.m_p.xz;
    float param_5 = m_l.m_ct.y;
    float m_hf = fast::clamp((m_l.m_p.y - m_wc_base_at(param_4, material)) / m_wc_top_height(param_5, material), 0.0, 1.0);
    float m_depth_probability = powr(smoothstep(0.0, 0.60000002384185791015625, m_l.m_profile), mix(0.5, 2.0, smoothstep(0.300000011920928955078125, 0.85000002384185791015625, m_hf)));
    float m_vertical_probability = powr(mix(0.100000001490116119384765625, 1.0, fast::clamp((m_hf - 0.070000000298023223876953125) / 0.070000000298023223876953125, 0.0, 1.0)), 0.800000011920928955078125);
    float m_ms_probability = mix(0.25, 1.0, m_depth_probability) * m_vertical_probability;
    m_light += ((((m_sun_radiance * m_diffuse) * m_ms_probability) * exp((-material.m_cloud_surface_occlusion) * m_l.m_tau_near)) * 0.15915493667125701904296875);
    float _13304;
    if (m_l.m_vis > 0.1500000059604644775390625)
    {
        bool _13314;
        if (bool(m_l.m_sv_on))
        {
            _13314 = m_l.m_sv_edge <= 0.0;
        }
        else
        {
            _13314 = bool(m_l.m_sv_on);
        }
        float _13315;
        if (_13314)
        {
            _13315 = m_l.m_sv_up;
        }
        else
        {
            _13315 = m_l.m_up_tau;
        }
        _13304 = _13315;
    }
    else
    {
        _13304 = 2.0 * (1.0 - m_hf);
    }
    float m_up_tau = _13304;
    bool _13336;
    if (bool(m_l.m_sv_on))
    {
        _13336 = m_l.m_sv_edge > 0.0;
    }
    else
    {
        _13336 = bool(m_l.m_sv_on);
    }
    if (_13336)
    {
        m_up_tau = mix(m_l.m_sv_up, m_up_tau, m_l.m_sv_edge);
    }
    float m_sky_vis = mix(0.5, 1.0, exp(-m_up_tau));
    if (bool(m_l.m_occ_reuse))
    {
        m_sky_vis = m_r_occ_v;
    }
    else
    {
        if (bool(m_l.m_occ_new))
        {
            float m_v = 0.0;
            if (bool(m_l.m_sv_on))
            {
                float m_a = precise::atan2(-m_rd.z, -m_rd.x);
                m_v = 0.4000000059604644775390625 * exp(-m_l.m_sv_probes.x);
                float4 param_6 = m_l.m_sv_probes;
                float param_7 = m_a;
                m_v += (0.20000000298023223876953125 * exp(-m_sky_vis_azimuth(param_6, param_7)));
                float4 param_8 = m_l.m_sv_probes;
                float param_9 = m_a + 1.57079637050628662109375;
                m_v += (0.20000000298023223876953125 * exp(-m_sky_vis_azimuth(param_8, param_9)));
                float4 param_10 = m_l.m_sv_probes;
                float param_11 = m_a - 1.57079637050628662109375;
                m_v += (0.20000000298023223876953125 * exp(-m_sky_vis_azimuth(param_10, param_11)));
            }
            if (bool(m_l.m_do_occ))
            {
                float _13420;
                if (bool(m_l.m_sv_on))
                {
                    _13420 = mix(m_v, m_l.m_probes, m_l.m_sv_edge);
                }
                else
                {
                    _13420 = m_l.m_probes;
                }
                m_v = _13420;
            }
            m_sky_vis = mix(0.1500000059604644775390625, 1.0, m_v);
            m_r_occ_t = m_l.m_t;
            m_r_occ_v = m_sky_vis;
        }
    }
    m_light += (((mix(m_ambient_bottom, m_ambient_top, float3(mix(0.4000000059604644775390625, 1.0, m_hf))) * mix(0.5, 1.0, sqrt(1.0 - m_l.m_profile))) * m_sky_vis) * 1.39999997615814208984375);
    float3 m_bp = m_l.m_p - float3(material.m_cloud_light_grid_box.x, material.m_cloud_light_grid_y.x, material.m_cloud_light_grid_box.y);
    float3 m_b_uvw = float3(m_bp.x / material.m_cloud_light_grid_box.z, m_bp.z / material.m_cloud_light_grid_box.z, m_bp.y / (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x));
    bool _13492 = (material.m_cloud_bounce > 0.0) && (material.m_cloud_light_grid_enabled != 0u);
    bool _13498;
    if (_13492)
    {
        _13498 = material.m_cloud_light_grid_box.w > 0.5;
    }
    else
    {
        _13498 = _13492;
    }
    bool _13504;
    if (_13498)
    {
        _13504 = all(m_b_uvw >= float3(0.0));
    }
    else
    {
        _13504 = _13498;
    }
    bool _13510;
    if (_13504)
    {
        _13510 = all(m_b_uvw <= float3(1.0));
    }
    else
    {
        _13510 = _13504;
    }
    if (_13510)
    {
        float2 m_be = abs((m_b_uvw.xy * 2.0) - float2(1.0));
        float2 param_12 = m_l.m_p.xz;
        float param_13 = m_b_uvw.z;
        m_light += (((m_sun_radiance * (((material.m_cloud_bounce * 0.699999988079071044921875) * m_light_grid_read(param_12, param_13, SAMPLER_LINEAR_CLAMP, material, m_cloud_light_grid, m_cloud_light_grid_prev).y) * 0.15915493667125701904296875)) * mix(0.5, 1.0, sqrt(1.0 - m_l.m_profile))) * (1.0 - smoothstep(0.800000011920928955078125, 1.0, fast::max(m_be.x, m_be.y))));
    }
    m_light += m_l.m_point;
    bool _13558 = material.m_town_count > 0;
    bool _13565;
    if (_13558)
    {
        _13565 = material.m_star_energy_per_lux > 0.0;
    }
    else
    {
        _13565 = _13558;
    }
    if (_13565)
    {
        float3 param_14 = m_l.m_p;
        float3 param_15;
        float3 _13574 = m_town_light_at(param_14, param_15, material);
        float3 m_t_dir = param_15;
        float3 m_e_town = _13574;
        float2 param_16 = m_l.m_p.xz;
        float m_tau_up = m_l.m_sigma * fast::max(m_l.m_p.y - m_wc_base_at(param_16, material), 0.0);
        m_light += ((m_e_town * (((material.m_star_energy_per_lux * material.m_cloud_brightness) * material.m_town_cloud_albedo) / 3.1415927410125732421875)) / float3(1.0 + (0.1124999821186065673828125 * m_tau_up)));
    }
    return m_light;
}

static inline __attribute__((always_inline))
float4 m_march_cumulus(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread int& m_steps, thread const float& m_jitter, thread const float& m_p_pixel, thread const int& m_p_seg, thread const int& m_p_segs, thread const float2& m_p_range, thread float& m_r_depth, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture3d<float> m_cloud_light_grid, texture2d<float> m_cloud_sky_vis, texture3d<float> m_cloud_light_grid_prev, texture3d<float> m_cloud_skip_grid)
{
    m_r_depth = 0.0;
    float3 m_ro = float3(0.0, 6371000.0 + m_cam.y, 0.0);
    float m_r_base = 6371000.0 + material.m_cloud_base_min;
    float m_r_top = 6371000.0 + material.m_cloud_top_max;
    float3 param = m_ro;
    float3 param_1 = m_rd;
    float param_2 = m_r_base;
    float2 m_hb = m_sphere_hits(param, param_1, param_2);
    float3 param_3 = m_ro;
    float3 param_4 = m_rd;
    float param_5 = m_r_top;
    float2 m_ht = m_sphere_hits(param_3, param_4, param_5);
    float m_t0;
    float m_t1;
    if (m_cam.y < material.m_cloud_base_min)
    {
        float3 param_6 = m_ro;
        float3 param_7 = m_rd;
        float param_8 = 6371000.0;
        if (m_sphere_hits(param_6, param_7, param_8).x > 0.0)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        m_t0 = m_hb.y;
        m_t1 = m_ht.y;
    }
    else
    {
        if (m_cam.y < material.m_cloud_top_max)
        {
            m_t0 = 0.0;
            float _13675;
            if (m_hb.x > 0.0)
            {
                _13675 = m_hb.x;
            }
            else
            {
                _13675 = m_ht.y;
            }
            m_t1 = _13675;
        }
        else
        {
            if (m_ht.x < 0.0)
            {
                return float4(0.0, 0.0, 0.0, 1.0);
            }
            m_t0 = m_ht.x;
            float _13696;
            if (m_hb.x > 0.0)
            {
                _13696 = m_hb.x;
            }
            else
            {
                _13696 = m_ht.y;
            }
            m_t1 = _13696;
        }
    }
    if (m_t0 > 200000.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_t1 = fast::min(m_t1, m_t0 + 200000.0);
    if (fast::max(m_t0, m_p_range.x) >= fast::min(m_t1, m_p_range.y))
    {
        m_r_depth = m_t1;
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float m_depth_sum = 0.0;
    m_steps = int(fast::clamp(float(m_steps) * sqrt((m_t1 - m_t0) / 5000.0), float(m_steps), float(m_steps) * material.m_cloud_steps_grazing_max));
    float m_ds = (m_t1 - m_t0) / float(m_steps);
    float m_seg_t0 = m_t0;
    float m_seg_t1 = m_t1;
    bool _13760 = m_p_segs > 1;
    bool _13767;
    if (_13760)
    {
        _13767 = material.m_cloud_segment_split == 1;
    }
    else
    {
        _13767 = _13760;
    }
    bool m_lanes = _13767;
    bool _13769 = m_p_segs > 1;
    bool _13776;
    if (_13769)
    {
        _13776 = m_p_seg != (m_p_segs - 1);
    }
    else
    {
        _13776 = _13769;
    }
    if (_13776)
    {
        m_r_depth = m_t1;
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_lanes = m_p_segs > 1;
    int m_n_samp = 0;
    if ((m_p_segs > 1) && (!m_lanes))
    {
        int m_per = ((m_steps + m_p_segs) - 1) / m_p_segs;
        m_seg_t0 = m_t0 + (float(m_p_seg * m_per) * m_ds);
        m_seg_t1 = fast::min(m_t0 + (float((m_p_seg + 1) * m_per) * m_ds), m_t1);
        if (m_seg_t0 >= m_t1)
        {
            m_r_depth = m_t1;
            return float4(0.0, 0.0, 0.0, 1.0);
        }
    }
    if (m_p_range.x > m_t0)
    {
        m_seg_t0 = fast::max(m_seg_t0, m_t0 + (ceil((m_p_range.x - m_t0) / m_ds) * m_ds));
    }
    if (m_p_range.y < m_t1)
    {
        m_seg_t1 = fast::min(m_seg_t1, m_t0 + (ceil((m_p_range.y - m_t0) / m_ds) * m_ds));
    }
    if (m_seg_t0 >= m_seg_t1)
    {
        m_r_depth = m_t1;
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float m_cos_theta = dot(m_rd, m_sun_dir);
    int m_light_steps = material.m_cloud_light_steps + ((m_sun_dir.y < 0.2599999904632568359375) ? 2 : 0);
    float3 m_radiance = float3(0.0);
    float m_transmittance = 1.0;
    float param_9 = m_cos_theta;
    float param_10 = 1.0;
    float m_phase0 = m_cloud_phase(param_9, param_10, material);
    float param_11 = m_cos_theta;
    float param_12 = 0.5;
    float m_phase1 = m_cloud_phase(param_11, param_12, material);
    float param_13 = m_cos_theta;
    float param_14 = 0.25;
    float m_phase2 = m_cloud_phase(param_13, param_14, material);
    float m_toward_sun = smoothstep(0.0, 0.89999997615814208984375, m_cos_theta);
    float _13902;
    if (false)
    {
        _13902 = material.m_cloud_radiance_refine;
    }
    else
    {
        _13902 = material.m_cloud_refine;
    }
    float m_refine = _13902;
    float m_ds_fine = m_ds * m_refine;
    float m_t = m_seg_t0 + (m_jitter * m_ds);
    bool m_fine = false;
    int m_empty = 0;
    bool _13927 = material.m_cloud_skip > 0.5;
    bool _13933;
    if (_13927)
    {
        _13933 = material.m_cloud_skip_info[2u] > 0.5;
    }
    else
    {
        _13933 = _13927;
    }
    bool _13939;
    if (_13933)
    {
        _13939 = material.m_cloud_light_grid_box.w > 0.5;
    }
    else
    {
        _13939 = _13933;
    }
    bool _13964;
    if (_13939)
    {
        bool _13946 = material.m_cloud_skip_info[0u] > material.m_cloud_skip_info[1u];
        bool _13963;
        if (!_13946)
        {
            bool _13954 = material.m_cloud_evolve >= material.m_cloud_skip_info[0u];
            bool _13962;
            if (_13954)
            {
                _13962 = material.m_cloud_evolve <= material.m_cloud_skip_info[1u];
            }
            else
            {
                _13962 = _13954;
            }
            _13963 = _13962;
        }
        else
        {
            _13963 = _13946;
        }
        _13964 = _13963;
    }
    else
    {
        _13964 = _13939;
    }
    bool m_skip_on = _13964;
    float m_t_back = m_seg_t0;
    int m_max_iter = m_steps * 4;
    float m_occ_t = -1000000000.0;
    float m_occ_v = 1.0;
    bool m_near_reuse = false;
    float m_near_tau = 0.0;
    int m_dbg_iter = 0;
    int m_dbg_samp = 0;
    int m_n_lit = 0;
    float m_st_grow = m_ds;
    int m_dbg_eval = 0;
    int m_dbg_fine_empty = 0;
    float _13984;
    if (m_lanes)
    {
        _13984 = 1.0;
    }
    else
    {
        float param_15 = 1.0;
        _13984 = sky_segment_front_transmittance(param_15);
    }
    float m_front = _13984;
    float m_vis = m_front;
    if (m_front < 0.00999999977648258209228515625)
    {
        m_r_depth = m_t1;
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    bool m_done = false;
    float3 m_phase = float3(m_phase0, m_phase1, m_phase2);
    bool m_lighting = false;
    float3 m_lit_q = float3(0.0);
    bool m_lit_own_ct = false;
    float _14054;
    float _14060;
    m_CloudLit m_lit;
    float _14129;
    float2 _14142;
    float param_21;
    float _14335;
    float _14445;
    float3 param_38;
    bool param_39;
    for (int m_i = 0; m_i <= m_max_iter; m_i++)
    {
        m_done = (m_done || (m_i == m_max_iter)) || (m_t > m_seg_t1);
        if (m_done && (!m_lighting))
        {
            break;
        }
        if ((!m_done) || m_lighting)
        {
            bool _14043 = material.m_cloud_sample_budget > 0.0;
            bool _14051;
            if (_14043)
            {
                _14051 = float(m_n_lit) >= material.m_cloud_sample_budget;
            }
            else
            {
                _14051 = _14043;
            }
            bool m_over = _14051;
            if (m_over)
            {
                _14054 = m_st_grow;
            }
            else
            {
                if (m_fine)
                {
                    _14060 = fast::min(fast::min(m_ds_fine, fast::max(40.0, 0.0040000001899898052215576171875 * m_t)) * mix(1.0, material.m_cloud_refine_relax, smoothstep(0.699999988079071044921875, 0.1500000059604644775390625, m_vis)), m_ds);
                }
                else
                {
                    _14060 = m_ds;
                }
                _14054 = _14060;
            }
            float m_st = _14054;
            float3 m_pl = m_ro + (m_rd * m_t);
            float3 m_p = float3(m_cam.x + (m_rd.x * m_t), length(m_pl) - 6371000.0, m_cam.z + (m_rd.z * m_t));
            float3 m_q = m_p;
            bool m_detail = m_fine || (m_refine >= 1.0);
            float m_foot = fast::min(m_st, m_t * m_p_pixel);
            if (m_lighting)
            {
                m_q = m_lit_q;
                m_detail = m_lit.m_ph == 0;
                if (m_detail)
                {
                    _14129 = m_lit.m_fp;
                }
                else
                {
                    _14129 = m_lit.m_s;
                }
                m_foot = _14129;
            }
            if (m_lighting && m_lit_own_ct)
            {
                _14142 = m_lit.m_ct;
            }
            else
            {
                float2 param_16 = m_q.xz;
                _14142 = m_wc_cover_type(param_16, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field);
            }
            float2 m_ct = _14142;
            float3 param_17 = m_q;
            float2 param_18 = m_ct;
            bool param_19 = m_detail;
            float param_20 = m_foot;
            float _14164 = m_wc_extinction_p(param_17, param_18, param_19, param_20, param_21, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape);
            float m_profile = param_21;
            float m_sigma = _14164;
            m_dbg_eval++;
            if (m_lighting)
            {
                m_CloudLit param_22 = m_lit;
                float3 param_23 = m_rd;
                float param_24 = m_sigma;
                m_cloud_light_add(param_22, param_23, param_24, material);
                m_lit = param_22;
                m_i--;
            }
            else
            {
                m_dbg_iter++;
                if (m_sigma <= 9.9999999747524270787835121154785e-07)
                {
                    if (m_fine)
                    {
                        m_dbg_fine_empty++;
                        m_empty++;
                        if (m_empty >= 4)
                        {
                            m_fine = false;
                            m_t_back = m_t + m_st;
                        }
                    }
                    else
                    {
                        if (m_skip_on)
                        {
                            float3 m_su = float3((m_p.x - material.m_cloud_light_grid_box.x) / material.m_cloud_light_grid_box.z, (m_p.y - material.m_cloud_light_grid_y.x) / (material.m_cloud_light_grid_y.y - material.m_cloud_light_grid_y.x), (m_p.z - material.m_cloud_light_grid_box.y) / material.m_cloud_light_grid_box.z);
                            bool _14237 = all(m_su >= float3(0.0));
                            bool _14243;
                            if (_14237)
                            {
                                _14243 = all(m_su < float3(1.0));
                            }
                            else
                            {
                                _14243 = _14237;
                            }
                            if (_14243)
                            {
                                float m_jump = m_cloud_skip_grid.read(uint3(int3(m_su.xzy * float3(128.0, 128.0, 32.0))), 0).x;
                                m_st = fast::max(m_st, floor(m_jump / m_ds) * m_ds);
                            }
                        }
                    }
                    bool _14271 = (m_p_segs > 1) && (!m_lanes);
                    bool _14277;
                    if (_14271)
                    {
                        _14277 = (m_i & 3) == 3;
                    }
                    else
                    {
                        _14277 = _14271;
                    }
                    if (_14277)
                    {
                        float param_25 = m_transmittance;
                        m_front = sky_segment_front_transmittance(param_25);
                        m_vis = m_transmittance * m_front;
                        if (m_vis < 0.00999999977648258209228515625)
                        {
                            break;
                        }
                    }
                    m_t += m_st;
                    continue;
                }
                if (((!m_fine) && (m_refine < 1.0)) && (!m_over))
                {
                    m_fine = true;
                    m_empty = 0;
                    m_t = fast::max((m_t - m_ds) + (m_ds_fine * (0.5 + (0.5 * m_jitter))), m_t_back);
                    continue;
                }
                m_empty = 0;
                m_dbg_samp++;
                m_n_lit++;
                bool _14323 = material.m_cloud_sample_budget > 0.0;
                bool _14331;
                if (_14323)
                {
                    _14331 = float(m_n_lit) >= material.m_cloud_sample_budget;
                }
                else
                {
                    _14331 = _14323;
                }
                if (_14331)
                {
                    if (m_over)
                    {
                        _14335 = m_st_grow * material.m_cloud_sample_growth;
                    }
                    else
                    {
                        _14335 = m_ds;
                    }
                    m_st_grow = _14335;
                    m_fine = false;
                }
                bool _14348 = !m_lanes;
                bool _14358;
                if (!_14348)
                {
                    _14358 = spvSMod(m_n_samp >> 2, m_p_segs) == m_p_seg;
                }
                else
                {
                    _14358 = _14348;
                }
                bool m_owned = _14358;
                m_n_samp++;
                float m_st_l = m_st;
                if ((m_p_segs > 1) && (!m_lanes))
                {
                    m_st = fast::min(m_st, m_seg_t1 - m_t);
                }
                float m_tr = exp((-m_sigma) * m_st);
                m_lit.m_p = m_p;
                m_lit.m_t = m_t;
                m_lit.m_ct = m_ct;
                m_lit.m_sigma = m_sigma;
                m_lit.m_profile = m_profile;
                m_lit.m_weight = m_transmittance * (1.0 - m_tr);
                bool _14399 = material.m_cloud_light_budget > 0.0;
                bool _14407;
                if (_14399)
                {
                    _14407 = float(m_n_lit) > material.m_cloud_light_budget;
                }
                else
                {
                    _14407 = _14399;
                }
                m_lit.m_cheap = short(_14407);
                m_lit.m_vis = bool(m_lit.m_cheap) ? 0.0 : m_vis;
                m_CloudLit param_26 = m_lit;
                float3 param_27 = m_sun_dir;
                int param_28 = m_light_steps;
                float param_29 = m_st_l;
                float param_30 = m_p_pixel;
                float param_31 = m_occ_t;
                bool param_32 = m_near_reuse;
                float param_33 = m_near_tau;
                m_cloud_light_setup(param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, SAMPLER_LINEAR_CLAMP, material, m_cloud_light_grid, m_cloud_sky_vis);
                m_lit = param_26;
                m_near_reuse = param_32;
                m_depth_sum += ((m_t * m_transmittance) * (1.0 - m_tr));
                m_transmittance *= m_tr;
                if (m_lanes)
                {
                    _14445 = 1.0;
                }
                else
                {
                    float param_34 = m_transmittance;
                    _14445 = sky_segment_front_transmittance(param_34);
                }
                m_front = _14445;
                m_vis = m_transmittance * m_front;
                if (m_vis < 0.00999999977648258209228515625)
                {
                    m_done = true;
                }
                m_t += m_st;
            }
        }
        m_CloudLit param_35 = m_lit;
        float3 param_36 = m_rd;
        float3 param_37 = m_sun_dir;
        bool _14471 = m_cloud_light_next(param_35, param_36, param_37, param_38, param_39, SAMPLER_LINEAR_CLAMP, material, m_cloud_light_grid);
        m_lit = param_35;
        m_lit_q = param_38;
        m_lit_own_ct = param_39;
        m_lighting = _14471;
        if (!m_lighting)
        {
            m_near_tau = m_lit.m_tau_near;
            m_CloudLit param_40 = m_lit;
            float3 param_41 = m_rd;
            float3 param_42 = m_sun_dir;
            float3 param_43 = m_sun_radiance;
            float3 param_44 = m_ambient_top;
            float3 param_45 = m_ambient_bottom;
            float3 param_46 = m_phase;
            float param_47 = m_toward_sun;
            float param_48 = m_occ_t;
            float param_49 = m_occ_v;
            float3 _14503 = m_cloud_light_shade(param_40, param_41, param_42, param_43, param_44, param_45, param_46, param_47, param_48, param_49, SAMPLER_LINEAR_CLAMP, material, m_cloud_light_grid, m_cloud_light_grid_prev);
            m_occ_t = param_48;
            m_occ_v = param_49;
            m_radiance += (_14503 * m_lit.m_weight);
        }
        if (m_done && (!m_lighting))
        {
            break;
        }
    }
    if (material.m_cloud_debug_cost > 0.5)
    {
        m_r_depth = m_t0;
        if (material.m_cloud_debug_cost > 1.5)
        {
            return float4(float((m_dbg_iter - m_dbg_fine_empty) - m_dbg_samp) / 1024.0, float(m_dbg_fine_empty) / 512.0, float(m_dbg_samp) / 8192.0, 0.0);
        }
        return float4(float(m_dbg_iter) / 1024.0, float(m_dbg_samp) / 512.0, float(m_dbg_eval) / 8192.0, 0.0);
    }
    float _14560;
    if (m_transmittance < 1.0)
    {
        _14560 = m_depth_sum / (1.0 - m_transmittance);
    }
    else
    {
        _14560 = m_t1;
    }
    m_r_depth = _14560;
    float m_fade = 1.0 - smoothstep(100000.0, 200000.0, m_t0);
    return float4(m_radiance * m_fade, mix(1.0, m_transmittance, m_fade));
}

static inline __attribute__((always_inline))
float4 m_cloud_over(thread const float4& m_a, thread const float& m_da, thread const float4& m_b, thread const float& m_db, thread float& m_r_depth)
{
    float4 m_o = float4(m_a.xyz + (m_b.xyz * m_a.w), m_a.w * m_b.w);
    m_r_depth = (((1.0 - m_a.w) * m_da) + ((m_a.w * (1.0 - m_b.w)) * m_db)) / fast::max(1.0 - m_o.w, 9.9999997473787516355514526367188e-05);
    return m_o;
}

static inline __attribute__((always_inline))
float m_wc_mid_density(thread const float3& m_p, thread float& m_c, thread const float& m_p_foot, thread float& m_r_profile, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    m_r_profile = 0.0;
    float m_h = (m_p.y - (material.m_cloud_mid_height - (0.5 * material.m_cloud_mid_thickness))) / material.m_cloud_mid_thickness;
    if (((m_h <= 0.0) || (m_h >= 1.0)) || (m_c <= 0.001000000047497451305389404296875))
    {
        return 0.0;
    }
    float2 m_q = m_p.xz - material.m_cloud_mid_drift;
    float2 m_dir = material.m_cloud_mid_dir;
    float2 m_aw = float2(dot(m_q, m_dir), dot(m_q, float2(-m_dir.y, m_dir.x)));
    float2 m_wq = m_aw / float2(5200.0);
    float2 param = m_wq + float2(13.1000003814697265625, 4.69999980926513671875);
    float2 param_1 = m_wq + float2(2.900000095367431640625, 17.299999237060546875);
    float2 m_warp = (float2(m_wc_value_noise(param), m_wc_value_noise(param_1)) - float2(0.5)) * 900.0;
    float2 param_2 = (m_aw / float2(7000.0)) + float2(31.299999237060546875, 8.1000003814697265625);
    float m_zs = m_wc_value_noise(param_2);
    float3 m_fq = float3((m_aw.x + m_warp.x) / 2400.0, (m_aw.y + m_warp.y) / 3600.0, ((0.61000001430511474609375 + (0.17000000178813934326171875 * m_h)) + (material.m_cloud_churn[2u] * 0.20000000298023223876953125)) + (0.89999997615814208984375 * m_zs));
    float m_lod = fast::max(log2(m_p_foot / 18.75), 0.0);
    float3 m_xs = (m_fq * 128.0) + float3(0.5);
    float3 m_xi = floor(m_xs);
    float3 m_xf = m_xs - m_xi;
    float3 m_fq_s = ((m_xi + ((m_xf * m_xf) * (float3(3.0) - (m_xf * 2.0)))) - float3(0.5)) / float3(128.0);
    float4 m_dn = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, mix(m_fq_s, m_fq, float3(smoothstep(0.0, 1.0, m_lod))), level(m_lod));
    float2 param_3 = (m_aw / float2(1800.0)) + float2(5.099999904632568359375, 23.700000762939453125);
    float2 param_4 = (m_aw / float2(700.0)) + float2(17.8999996185302734375, 3.2999999523162841796875);
    float m_g = (0.64999997615814208984375 * m_wc_value_noise(param_3)) + (0.3499999940395355224609375 * m_wc_value_noise(param_4));
    float2 param_5 = (m_aw / float2(2600.0)) + float2(41.299999237060546875, 9.8999996185302734375);
    float m_g2 = m_wc_value_noise(param_5);
    float m_n = mix(m_dn.z, m_dn.w, mix(0.100000001490116119384765625, 0.60000002384185791015625, m_g2));
    m_c = fast::clamp(m_c * mix(0.100000001490116119384765625, 1.5, smoothstep(0.25, 0.75, m_g)), 0.0, 1.0);
    float m_prof = (4.0 * m_h) * (1.0 - m_h);
    float m_ce = fast::max(m_c, 0.300000011920928955078125);
    float m_d = (smoothstep(0.0, 1.0, fast::clamp(((m_n * mix(0.60000002384185791015625, 1.0, m_prof)) - (1.0 - m_ce)) / m_ce, 0.0, 1.0)) * smoothstep(0.0, 0.3499999940395355224609375, m_prof)) * smoothstep(0.0, 0.300000011920928955078125, m_c);
    m_r_profile = m_d;
    return (m_d * material.m_cloud_mid_tau) / (0.449999988079071044921875 * material.m_cloud_mid_thickness);
}

static inline __attribute__((always_inline))
float4 m_march_altocumulus(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const float& m_jitter, thread const float& m_p_pixel, thread float& m_r_t, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    m_r_t = 0.0;
    bool _9509 = material.m_cloud_mid_cover <= 0.001000000047497451305389404296875;
    bool _9515;
    if (_9509)
    {
        _9515 = material.m_cloud_storm_count == 0;
    }
    else
    {
        _9515 = _9509;
    }
    if (_9515)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_ro = float3(0.0, 6371000.0 + m_cam.y, 0.0);
    float m_y0 = material.m_cloud_mid_height - (0.5 * material.m_cloud_mid_thickness);
    float m_y1 = material.m_cloud_mid_height + (0.5 * material.m_cloud_mid_thickness);
    float3 param = m_ro;
    float3 param_1 = m_rd;
    float param_2 = 6371000.0 + m_y0;
    float2 m_hb = m_sphere_hits(param, param_1, param_2);
    float3 param_3 = m_ro;
    float3 param_4 = m_rd;
    float param_5 = 6371000.0 + m_y1;
    float2 m_ht = m_sphere_hits(param_3, param_4, param_5);
    float m_t0;
    float m_t1;
    if (m_cam.y < m_y0)
    {
        float3 param_6 = m_ro;
        float3 param_7 = m_rd;
        float param_8 = 6371000.0;
        if (m_sphere_hits(param_6, param_7, param_8).x > 0.0)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        m_t0 = m_hb.y;
        m_t1 = m_ht.y;
    }
    else
    {
        if (m_cam.y < m_y1)
        {
            m_t0 = 0.0;
            float _9590;
            if (m_hb.x > 0.0)
            {
                _9590 = m_hb.x;
            }
            else
            {
                _9590 = m_ht.y;
            }
            m_t1 = _9590;
        }
        else
        {
            if (m_ht.x < 0.0)
            {
                return float4(0.0, 0.0, 0.0, 1.0);
            }
            m_t0 = m_ht.x;
            float _9611;
            if (m_hb.x > 0.0)
            {
                _9611 = m_hb.x;
            }
            else
            {
                _9611 = m_ht.y;
            }
            m_t1 = _9611;
        }
    }
    float m_far = 200000.0;
    if ((m_t0 > m_far) || (m_t1 <= m_t0))
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_t1 = fast::min(m_t1, m_t0 + 8000.0);
    float m_ds = (m_t1 - m_t0) / 8.0;
    float m_cos_theta = dot(m_rd, m_sun_dir);
    float param_9 = m_cos_theta;
    float param_10 = 1.0;
    float m_phase0 = m_cloud_phase(param_9, param_10, material);
    float param_11 = m_cos_theta;
    float param_12 = 0.5;
    float m_phase1 = m_cloud_phase(param_11, param_12, material);
    float param_13 = m_cos_theta;
    float param_14 = 0.25;
    float m_phase2 = m_cloud_phase(param_13, param_14, material);
    float m_sun_up = fast::max(m_sun_dir.y, 0.0500000007450580596923828125);
    float3 m_radiance = float3(0.0);
    float m_transmittance = 1.0;
    float m_depth_sum = 0.0;
    float param_21;
    float param_25;
    float param_29;
    for (int m_i = 0; m_i < 8; m_i++)
    {
        float m_t = m_t0 + ((float(m_i) + m_jitter) * m_ds);
        float3 m_pl = m_ro + (m_rd * m_t);
        float3 m_p = float3(m_cam.x + (m_rd.x * m_t), length(m_pl) - 6371000.0, m_cam.z + (m_rd.z * m_t));
        float2 m_cw = (m_p.xz - material.m_cloud_mid_drift) / float2(300.0);
        float2 param_15 = m_cw + float2(2.2999999523162841796875, 9.1000003814697265625);
        float2 param_16 = m_cw + float2(7.69999980926513671875, 4.400000095367431640625);
        float2 param_17 = m_p.xz + ((float2(m_wc_value_noise(param_15), m_wc_value_noise(param_16)) - float2(0.5)) * 400.0);
        float m_c = m_wc_mid_cover(param_17, material);
        float m_foot = fast::max(m_t * m_p_pixel, 0.25 * m_ds);
        float3 param_18 = m_p;
        float param_19 = m_c;
        float param_20 = m_foot;
        float _9758 = m_wc_mid_density(param_18, param_19, param_20, param_21, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
        float m_profile = param_21;
        float m_sigma = _9758;
        if (m_sigma <= 9.9999999747524270787835121154785e-07)
        {
            continue;
        }
        float3 param_22 = m_p + (m_sun_dir * 30.0);
        float param_23 = m_c;
        float param_24 = m_foot;
        float _9777 = m_wc_mid_density(param_22, param_23, param_24, param_25, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
        float m_pr = param_25;
        float3 param_26 = m_p + (m_sun_dir * 110.0);
        float param_27 = m_c;
        float param_28 = m_foot;
        float _9791 = m_wc_mid_density(param_26, param_27, param_28, param_29, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
        m_pr = param_29;
        float m_tau = (_9777 * 60.0) + (_9791 * 100.0);
        float m_rest = fast::max(((m_y1 - m_p.y) / m_sun_up) - 160.0, 0.0);
        float m_tau_cell = (700.0 * material.m_cloud_mid_tau) / (0.449999988079071044921875 * material.m_cloud_mid_thickness);
        m_tau += ((-(m_rest / 700.0)) * log(fast::max((1.0 - m_c) + (m_c * exp(-m_tau_cell)), 9.9999999747524270787835121154785e-07)));
        float3 m_light = m_sun_radiance * (((exp(-m_tau) * m_phase0) + ((0.5 * exp((-0.5) * m_tau)) * m_phase1)) + ((0.25 * exp((-0.25) * m_tau)) * m_phase2));
        float m_diffuse = 1.0 / (1.0 + ((0.1124999821186065673828125 * m_tau) * 2.0));
        m_light += ((((m_sun_radiance * m_diffuse) * mix(0.25, 1.0, smoothstep(0.0, 0.60000002384185791015625, m_profile))) * exp((-material.m_cloud_surface_occlusion) * fast::min(m_tau, 4.0))) * 0.15915493667125701904296875);
        float m_hf = fast::clamp((m_p.y - m_y0) / material.m_cloud_mid_thickness, 0.0, 1.0);
        m_light += ((mix(m_ambient_bottom, m_ambient_top, float3(m_hf)) * mix(0.3499999940395355224609375, 1.0, sqrt(1.0 - m_profile))) * 1.39999997615814208984375);
        float m_tr = exp((-m_sigma) * m_ds);
        m_radiance += ((m_light * m_transmittance) * (1.0 - m_tr));
        m_depth_sum += ((m_transmittance * (1.0 - m_tr)) * m_t);
        m_transmittance *= m_tr;
        if (m_transmittance < 0.00999999977648258209228515625)
        {
            break;
        }
    }
    float _9934;
    if (m_transmittance < 1.0)
    {
        _9934 = m_depth_sum / (1.0 - m_transmittance);
    }
    else
    {
        _9934 = m_t0;
    }
    m_r_t = _9934;
    float m_fade = 1.0 - smoothstep(0.5 * m_far, m_far, m_t0);
    return float4(m_radiance * m_fade, mix(1.0, m_transmittance, m_fade));
}

static inline __attribute__((always_inline))
float3 m_virga_geometry(constant MaterialUniforms& material)
{
    float m_y0 = material.m_cloud_mid_height - (0.5 * material.m_cloud_mid_thickness);
    float m_tb = material.m_cloud_air[0u] - (0.00650000013411045074462890625 * (m_y0 - material.m_cloud_air[2u]));
    float m_ice = mix(0.119999997317790985107421875, 1.0, 1.0 - smoothstep(-14.0, -5.0, m_tb));
    float m_zm = 0.5 * m_y0;
    float m_rh = fast::clamp((material.m_cloud_air[1u] * (exp((-fast::max(m_zm - material.m_cloud_air[2u], 0.0)) / 8000.0) - 0.0199999995529651641845703125)) / 0.980000019073486328125, 0.0500000007450580596923828125, 0.9700000286102294921875);
    float m_s_ice = fast::min(1.10000002384185791015625 * m_rh, 0.9700000286102294921875);
    float m_len = fast::clamp(330.0 / (1.0 - m_s_ice), 250.0, 3000.0);
    return float3(fast::min(m_len, m_y0 - 50.0), m_ice, m_y0);
}

static inline __attribute__((always_inline))
float4 m_march_virga(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const float& m_jitter, thread const float& m_p_pixel, thread float& m_r_t, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    m_r_t = 0.0;
    bool _14651 = material.m_cloud_virga <= 0.0;
    bool _14658;
    if (!_14651)
    {
        _14658 = material.m_cloud_mid_cover <= 0.0199999995529651641845703125;
    }
    else
    {
        _14658 = _14651;
    }
    if (_14658)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_g = m_virga_geometry(material);
    float m_len = m_g.x;
    float m_y0 = m_g.z;
    float m_y1 = m_y0 - m_len;
    if (m_len < 100.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_ro = float3(0.0, 6371000.0 + m_cam.y, 0.0);
    float3 param = m_ro;
    float3 param_1 = m_rd;
    float param_2 = 6371000.0 + m_y1;
    float2 m_hb = m_sphere_hits(param, param_1, param_2);
    float3 param_3 = m_ro;
    float3 param_4 = m_rd;
    float param_5 = 6371000.0 + m_y0;
    float2 m_ht = m_sphere_hits(param_3, param_4, param_5);
    float m_t0;
    float m_t1;
    if (m_cam.y < m_y1)
    {
        float3 param_6 = m_ro;
        float3 param_7 = m_rd;
        float param_8 = 6371000.0;
        if (m_sphere_hits(param_6, param_7, param_8).x > 0.0)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        m_t0 = m_hb.y;
        m_t1 = m_ht.y;
    }
    else
    {
        if (m_cam.y < m_y0)
        {
            m_t0 = 0.0;
            float _14735;
            if (m_hb.x > 0.0)
            {
                _14735 = m_hb.x;
            }
            else
            {
                _14735 = m_ht.y;
            }
            m_t1 = _14735;
        }
        else
        {
            if (m_ht.x < 0.0)
            {
                return float4(0.0, 0.0, 0.0, 1.0);
            }
            m_t0 = m_ht.x;
            float _14756;
            if (m_hb.x > 0.0)
            {
                _14756 = m_hb.x;
            }
            else
            {
                _14756 = m_ht.y;
            }
            m_t1 = _14756;
        }
    }
    float m_far = 120000.0;
    if ((m_t0 > m_far) || (m_t1 <= m_t0))
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_t1 = fast::min(m_t1, m_t0 + 12000.0);
    float m_ds = (m_t1 - m_t0) / 12.0;
    float2 m_u_low = material.m_cloud_rain_slant * 7.0;
    float2 m_u_mid = material.m_cloud_mid_dir * ((1.60000002384185791015625 * length(m_u_low)) + 4.0);
    float2 m_hook = ((m_u_low - m_u_mid) / float2(fast::max(m_y0, 500.0))) * 0.5;
    float m_sigma_cell = material.m_cloud_mid_tau / (0.449999988079071044921875 * material.m_cloud_mid_thickness);
    float m_cos_theta = dot(m_rd, m_sun_dir);
    float param_9 = m_cos_theta;
    float param_10 = 0.699999988079071044921875;
    float m_ph = (0.60000002384185791015625 * m_henyey_greenstein(param_9, param_10)) + 0.031830988824367523193359375;
    float3 m_radiance = float3(0.0);
    float m_transmittance = 1.0;
    float m_depth_sum = 0.0;
    float param_16;
    for (int m_i = 0; m_i < 12; m_i++)
    {
        float m_t = m_t0 + ((float(m_i) + m_jitter) * m_ds);
        float3 m_pl = m_ro + (m_rd * m_t);
        float3 m_p = float3(m_cam.x + (m_rd.x * m_t), length(m_pl) - 6371000.0, m_cam.z + (m_rd.z * m_t));
        float m_d = m_y0 - m_p.y;
        if ((m_d <= 0.0) || (m_d >= m_len))
        {
            continue;
        }
        float2 m_src = m_p.xz - ((m_hook * m_d) * m_d);
        float2 param_11 = ((m_src - material.m_cloud_mid_drift) / float2(3500.0)) + float2(19.299999237060546875, 6.099999904632568359375);
        float m_shed = smoothstep(0.4000000059604644775390625, 0.699999988079071044921875, m_wc_value_noise(param_11));
        if (m_shed <= 0.0)
        {
            continue;
        }
        float2 param_12 = m_src;
        float m_c = m_wc_mid_cover(param_12, material);
        float m_foot = fast::max(m_t * m_p_pixel, 0.25 * m_ds);
        float3 param_13 = float3(m_src.x, m_y0 + (0.4000000059604644775390625 * material.m_cloud_mid_thickness), m_src.y);
        float param_14 = m_c;
        float param_15 = m_foot;
        float _14947 = m_wc_mid_density(param_13, param_14, param_15, param_16, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
        float m_prof = param_16;
        float m_sg = _14947;
        if (m_sg <= 9.9999999747524270787835121154785e-07)
        {
            continue;
        }
        float m_taper = (1.0 - (m_d / m_len)) * smoothstep(0.0, 60.0, m_d);
        float2 m_sq = (m_src - material.m_cloud_mid_drift) / float2(140.0);
        float2 param_17 = m_sq + float2(3.2999999523162841796875, 8.80000019073486328125);
        float2 param_18 = (m_sq * 2.7000000476837158203125) + float2(1.89999997615814208984375, 4.19999980926513671875);
        float m_fn = (m_wc_value_noise(param_17) * 0.64999997615814208984375) + (m_wc_value_noise(param_18) * 0.3499999940395355224609375);
        float m_fib = 2.2000000476837158203125 * smoothstep(0.4199999868869781494140625, 0.680000007152557373046875, m_fn);
        float m_fall = m_d / m_len;
        float m_sigma = (((((material.m_cloud_virga * m_g.y) * m_shed) * m_sigma_cell) * smoothstep(0.0500000007450580596923828125 + (0.5 * m_fall), 0.449999988079071044921875 + (0.4000000059604644775390625 * m_fall), m_prof)) * m_taper) * m_fib;
        if (m_sigma <= 1.0000000116860974230803549289703e-07)
        {
            continue;
        }
        float3 m_light = (m_sun_radiance * m_ph) + (mix(m_ambient_bottom, m_ambient_top, float3(0.550000011920928955078125)) * 1.10000002384185791015625);
        float m_tr = exp((-m_sigma) * m_ds);
        m_radiance += ((m_light * m_transmittance) * (1.0 - m_tr));
        m_depth_sum += ((m_transmittance * (1.0 - m_tr)) * m_t);
        m_transmittance *= m_tr;
    }
    float _15064;
    if (m_transmittance < 1.0)
    {
        _15064 = m_depth_sum / (1.0 - m_transmittance);
    }
    else
    {
        _15064 = m_t0;
    }
    m_r_t = _15064;
    float m_fade = 1.0 - smoothstep(0.5 * m_far, m_far, m_t0);
    return float4(m_radiance * m_fade, mix(1.0, m_transmittance, m_fade));
}

static inline __attribute__((always_inline))
float m_wc_high_cover(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float m_c = 0.0;
    if (material.m_cloud_high_cover > 0.001000000047497451305389404296875)
    {
        float2 param = (m_xz + float2(9137.0, 3301.0)) - (material.m_cloud_high_drift - material.m_cloud_drift);
        float param_1 = material.m_cloud_high_scale;
        float m_n = m_wc_cover_noise_at(param, param_1, material);
        m_c = fast::clamp(((m_n - (1.0 - material.m_cloud_high_cover)) / fast::max(material.m_cloud_high_cover, 0.001000000047497451305389404296875)) * 1.5, 0.0, 1.0) * fast::min(1.0, 2.0 * material.m_cloud_high_cover);
    }
    for (int m_i = 0; m_i < material.m_cloud_storm_count; m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        m_s.w *= material.m_cloud_storm_deep[m_i].x;
        float param_2 = 1.0;
        float m_r = fast::max(m_s.z, ((0.300000011920928955078125 * m_wc_top_height(param_2, material)) * m_s.w) * mix(0.449999988079071044921875, 1.0, smoothstep(-10.0, 20.0, material.m_cloud_air[0u])));
        float2 m_d = m_xz - m_s.xy;
        float m_a = dot(m_d, material.m_cloud_high_dir) / m_r;
        float2 m_e = m_d - (material.m_cloud_high_dir * (7.0 * m_r));
        m_c = 1.0 - ((1.0 - m_c) * (1.0 - ((exp((-dot(m_e, m_e)) / ((16.0 * m_r) * m_r)) * smoothstep(4.0, 6.5, m_a)) * m_s.w)));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float m_min_dev(thread const float& m_n, thread const float& m_sb)
{
    float m_cb2 = fast::max(1.0 - (m_sb * m_sb), 9.9999997473787516355514526367188e-05);
    float m_np = sqrt(fast::max((m_n * m_n) - (m_sb * m_sb), 0.0) / m_cb2);
    float m_x = 0.5 * m_np;
    float _10101;
    if (m_x >= 1.0)
    {
        _10101 = -1.0;
    }
    else
    {
        _10101 = (2.0 * asin(m_x)) - 1.0471975803375244140625;
    }
    return _10101;
}

static inline __attribute__((always_inline))
float m_oriented_lobe(thread const float3& m_v, thread const float3& m_s, thread const float3& m_a, thread const float& m_n)
{
    float m_sb = dot(m_s, m_a);
    float param = m_n;
    float param_1 = m_sb;
    float m_dv = m_min_dev(param, param_1);
    if (m_dv < 0.0)
    {
        return 0.0;
    }
    float3 m_sp = m_s - (m_a * m_sb);
    float3 m_vp = m_v - (m_a * dot(m_v, m_a));
    float m_l = length(m_sp) * length(m_vp);
    if (m_l < 9.9999997473787516355514526367188e-05)
    {
        return 0.0;
    }
    float m_ang = acos(fast::clamp(dot(m_sp, m_vp) / m_l, -1.0, 1.0));
    float m_x = m_ang - m_dv;
    float _10167;
    if (m_x < 0.0)
    {
        _10167 = exp(((-m_x) * m_x) / 2.4674009182490408420562744140625e-05);
    }
    else
    {
        _10167 = (0.85000002384185791015625 * exp((-m_x) / 0.015707962214946746826171875)) + (0.1500000059604644775390625 * exp((-m_x) / 0.125663697719573974609375));
    }
    return _10167;
}

static inline __attribute__((always_inline))
float3 m_oriented_halos(thread const float3& m_v, thread const float3& m_s, thread const float& m_p_plates, thread const float& m_p_columns)
{
    float3 m_o = float3(0.0);
    if (m_p_plates > 0.0)
    {
        float m_db = asin(fast::clamp(m_v.y, -1.0, 1.0)) - asin(fast::clamp(m_s.y, -1.0, 1.0));
        float m_wb = exp(((-m_db) * m_db) / 0.00077982060611248016357421875);
        if (m_wb > 0.001000000047497451305389404296875)
        {
            float3 m_up = float3(0.0, 1.0, 0.0);
            float3 param = m_v;
            float3 param_1 = m_s;
            float3 param_2 = m_up;
            float param_3 = 1.30700004100799560546875;
            float3 param_4 = m_v;
            float3 param_5 = m_s;
            float3 param_6 = m_up;
            float param_7 = 1.31099998950958251953125;
            float3 param_8 = m_v;
            float3 param_9 = m_s;
            float3 param_10 = m_up;
            float param_11 = 1.31700003147125244140625;
            m_o += ((float3(m_oriented_lobe(param, param_1, param_2, param_3), m_oriented_lobe(param_4, param_5, param_6, param_7), m_oriented_lobe(param_8, param_9, param_10, param_11)) * (m_p_plates * m_wb)) / float3(0.00099380337633192539215087890625));
        }
    }
    if (m_p_columns > 0.0)
    {
        float2 m_w = m_v.xz - m_s.xz;
        float m_lw = length(m_w);
        if (m_lw > 0.001000000047497451305389404296875)
        {
            float3 m_a = float3(-m_w.y, 0.0, m_w.x) / float3(m_lw);
            float m_dens = 1.0 / (3.1415927410125732421875 * fast::max(m_lw, 0.02999999932944774627685546875));
            float3 param_12 = m_v;
            float3 param_13 = m_s;
            float3 param_14 = m_a;
            float param_15 = 1.30700004100799560546875;
            float3 param_16 = m_v;
            float3 param_17 = m_s;
            float3 param_18 = m_a;
            float param_19 = 1.31099998950958251953125;
            float3 param_20 = m_v;
            float3 param_21 = m_s;
            float3 param_22 = m_a;
            float param_23 = 1.31700003147125244140625;
            m_o += ((float3(m_oriented_lobe(param_12, param_13, param_14, param_15), m_oriented_lobe(param_16, param_17, param_18, param_19), m_oriented_lobe(param_20, param_21, param_22, param_23)) * (m_p_columns * m_dens)) / float3(0.12633092701435089111328125));
        }
    }
    return m_o;
}

static inline __attribute__((always_inline))
float m_halo_ring(thread const float& m_theta, thread const float& m_peak, thread const float& m_width)
{
    float m_x = m_theta - m_peak;
    float _9970;
    if (m_x < 0.0)
    {
        _9970 = exp(((-m_x) * m_x) / ((0.100000001490116119384765625 * m_width) * m_width));
    }
    else
    {
        _9970 = exp((-m_x) / m_width);
    }
    float m_f = _9970;
    return m_f / (((6.283185482025146484375 * sin(m_peak)) * m_width) * 1.2799999713897705078125);
}

static inline __attribute__((always_inline))
float3 m_cirrus_phase(thread const float& m_cos_theta, thread const float& m_p_halo, constant MaterialUniforms& material)
{
    float param = m_cos_theta;
    float param_1 = 0.75;
    float m_base = fast::max(m_henyey_greenstein(param, param_1), material.m_cloud_back_scatter / 12.56637096405029296875);
    if (m_p_halo <= 0.0)
    {
        return float3(m_base);
    }
    float m_th = acos(fast::clamp(m_cos_theta, -1.0, 1.0));
    float param_2 = m_th;
    float param_3 = 0.37960910797119140625;
    float param_4 = 0.02792526781558990478515625;
    float param_5 = m_th;
    float param_6 = 0.3839724361896514892578125;
    float param_7 = 0.02792526781558990478515625;
    float param_8 = m_th;
    float param_9 = 0.387463092803955078125;
    float param_10 = 0.02792526781558990478515625;
    float3 m_h22 = float3(m_halo_ring(param_2, param_3, param_4), m_halo_ring(param_5, param_6, param_7), m_halo_ring(param_8, param_9, param_10));
    float param_11 = m_th;
    float param_12 = 0.795870125293731689453125;
    float param_13 = 0.043633230030536651611328125;
    float param_14 = m_th;
    float param_15 = 0.8028514385223388671875;
    float param_16 = 0.043633230030536651611328125;
    float param_17 = m_th;
    float param_18 = 0.81332337856292724609375;
    float param_19 = 0.043633230030536651611328125;
    float3 m_h46 = float3(m_halo_ring(param_11, param_12, param_13), m_halo_ring(param_14, param_15, param_16), m_halo_ring(param_17, param_18, param_19));
    return (float3(m_base) * (1.0 - (1.2000000476837158203125 * m_p_halo))) + ((m_h22 + (m_h46 * 0.20000000298023223876953125)) * m_p_halo);
}

static inline __attribute__((always_inline))
float4 m_march_cirrus(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float& m_p_pixel, thread float& m_r_t, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT)
{
    m_r_t = 0.0;
    bool _10455 = material.m_cloud_high_cover <= 0.001000000047497451305389404296875;
    bool _10461;
    if (_10455)
    {
        _10461 = material.m_cloud_storm_count == 0;
    }
    else
    {
        _10461 = _10455;
    }
    if (_10461)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_ro = float3(0.0, 6371000.0 + m_cam.y, 0.0);
    float m_r = 6371000.0 + material.m_cloud_high_height;
    float3 param = m_ro;
    float3 param_1 = m_rd;
    float param_2 = m_r;
    float2 m_hits = m_sphere_hits(param, param_1, param_2);
    float _10489;
    if (m_cam.y < material.m_cloud_high_height)
    {
        _10489 = m_hits.y;
    }
    else
    {
        _10489 = m_hits.x;
    }
    float m_t = _10489;
    bool _10499 = m_t <= 0.0;
    bool _10519;
    if (!_10499)
    {
        bool _10507 = m_cam.y < material.m_cloud_high_height;
        bool _10518;
        if (_10507)
        {
            float3 param_3 = m_ro;
            float3 param_4 = m_rd;
            float param_5 = 6371000.0;
            _10518 = m_sphere_hits(param_3, param_4, param_5).x > 0.0;
        }
        else
        {
            _10518 = _10507;
        }
        _10519 = _10518;
    }
    else
    {
        _10519 = _10499;
    }
    if (_10519)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_pl = m_ro + (m_rd * m_t);
    float3 m_up = fast::normalize(m_pl);
    float2 m_xz = float2(m_cam.x + (m_rd.x * m_t), m_cam.z + (m_rd.z * m_t));
    float2 param_6 = m_xz;
    float m_c = m_wc_high_cover(param_6, material);
    if (m_c <= 0.001000000047497451305389404296875)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float2 m_q = m_xz - material.m_cloud_high_drift;
    float2 m_dir = material.m_cloud_high_dir;
    float2 m_aw = float2(dot(m_q, m_dir), dot(m_q, float2(-m_dir.y, m_dir.x)));
    float2 param_7 = (m_q / float2(20000.0)) + float2(5.30000019073486328125, 1.7000000476837158203125);
    float2 param_8 = (m_q / float2(20000.0)) + float2(11.8999996185302734375, 7.099999904632568359375);
    m_aw += ((float2(m_wc_value_noise(param_7), m_wc_value_noise(param_8)) - float2(0.5)) * float2(9000.0, 6000.0));
    float3 m_fq = float3(m_aw.x / 7000.0, m_aw.y / 2000.0, 0.37000000476837158203125 + (material.m_cloud_churn[2u] * 0.25));
    float m_slant = 1.0 / fast::max(abs(dot(m_rd, m_up)), 0.0500000007450580596923828125);
    float m_lod = fast::max(log2(((m_t * m_p_pixel) * m_slant) / 15.625), 0.0);
    float4 m_dn = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_fq, level(m_lod));
    float m_fib = smoothstep(0.25, 0.85000002384185791015625, mix(m_dn.x, m_dn.y, 0.4000000059604644775390625));
    float m_fine = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3((m_fq.x * 3.2999999523162841796875) + 0.4099999964237213134765625, (m_fq.y * 3.2999999523162841796875) + 0.12999999523162841796875, m_fq.z + 0.189999997615814208984375), level(m_lod + 1.722465991973876953125)).x;
    m_fib = fast::clamp(m_fib * mix(0.449999988079071044921875, 1.35000002384185791015625, smoothstep(0.20000000298023223876953125, 0.800000011920928955078125, m_fine)), 0.0, 1.0);
    float m_cs = smoothstep(0.550000011920928955078125, 0.89999997615814208984375, m_c);
    m_fib = mix(m_fib, 0.699999988079071044921875 + (0.300000011920928955078125 * m_fib), m_cs);
    if (material.m_cloud_high_cc > 0.001000000047497451305389404296875)
    {
        float2 param_9 = ((m_xz - material.m_cloud_high_drift) / float2(14000.0)) + float2(41.299999237060546875, 7.900000095367431640625);
        float m_patch = smoothstep(0.449999988079071044921875, 0.64999997615814208984375, m_wc_value_noise(param_9));
        float m_ccs = (material.m_cloud_high_cc * m_patch) * (1.0 - m_cs);
        if (m_ccs > 0.001000000047497451305389404296875)
        {
            float2 m_aq = m_aw + ((m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_aw / float2(9000.0), 0.2899999916553497314453125), level(0.0)).xy - float2(0.5)) * 700.0);
            float2 m_aq2 = ((float2x2(float2(0.921000003814697265625, 0.3910000026226043701171875), float2(-0.3910000026226043701171875, 0.921000003814697265625)) * m_aq) * 1.37000000476837158203125) + float2(517.0, 1301.0);
            float m_glod = fast::max(log2(((m_t * m_p_pixel) * m_slant) / 14.0625) + 0.5, 0.0);
            float4 m_ga = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_aq.x / 1800.0, m_aq.y / 2700.0, 0.829999983310699462890625 + (material.m_cloud_churn[2u] * 0.300000011920928955078125)), level(m_glod));
            float4 m_gb = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_aq2.x / 1800.0, m_aq2.y / 2700.0, 0.4699999988079071044921875 + (material.m_cloud_churn[2u] * 0.300000011920928955078125)), level(m_glod + 0.449999988079071044921875));
            float2 m_nq = (m_xz - material.m_cloud_high_drift) / float2(6000.0);
            float2 param_10 = m_nq + float2(3.7000000476837158203125, 19.1000003814697265625);
            float m_wsel = smoothstep(0.300000011920928955078125, 0.699999988079071044921875, m_wc_value_noise(param_10));
            float m_gv = mix(mix(m_ga.z, m_ga.w, 0.3499999940395355224609375) * mix(0.800000011920928955078125, 1.2000000476837158203125, m_ga.x), mix(m_gb.z, m_gb.w, 0.3499999940395355224609375) * mix(0.800000011920928955078125, 1.2000000476837158203125, m_gb.x), m_wsel);
            float2 param_11 = (m_nq * 2.400000095367431640625) + float2(23.299999237060546875, 5.099999904632568359375);
            float m_k = (m_wc_value_noise(param_11) - 0.5) * 0.449999988079071044921875;
            float m_grain = smoothstep(0.300000011920928955078125 + m_k, 0.85000002384185791015625 + m_k, m_gv);
            m_fib = mix(m_fib, m_grain, m_ccs);
        }
    }
    float m_tau_v = (((material.m_cloud_high_tau * m_c) * m_fib) * 2.0) / fast::max(abs(dot(m_rd, m_up)), 0.0500000007450580596923828125);
    float m_tau_s = (material.m_cloud_high_tau * m_c) / fast::max(dot(m_sun_dir, m_up), 0.0500000007450580596923828125);
    float m_cos_theta = dot(m_rd, m_sun_dir);
    float2 param_12 = ((m_xz - material.m_cloud_high_drift) / float2(25000.0)) + float2(13.1000003814697265625, 71.6999969482421875);
    float m_halo = (material.m_cloud_halo_strength * mix(0.699999988079071044921875, 1.39999997615814208984375, m_cs)) * smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_wc_value_noise(param_12));
    float3 _10908;
    if ((material.m_cloud_parhelia_strength > 0.0) && (m_halo > 0.0))
    {
        float3 param_13 = m_rd;
        float3 param_14 = m_sun_dir;
        float param_15 = (material.m_cloud_parhelia_strength * m_halo) / fast::max(material.m_cloud_halo_strength, 0.001000000047497451305389404296875);
        float param_16 = ((3.0 * material.m_cloud_parhelia_strength) * m_halo) / fast::max(material.m_cloud_halo_strength, 0.001000000047497451305389404296875);
        _10908 = m_oriented_halos(param_13, param_14, param_15, param_16);
    }
    else
    {
        _10908 = float3(0.0);
    }
    float3 m_orient = _10908;
    float param_17 = m_cos_theta;
    float param_18 = m_halo;
    float3 m_light = (m_sun_radiance * (((m_cirrus_phase(param_17, param_18, material) + m_orient) * exp((-0.5) * m_tau_s)) + float3((1.0 - exp((-0.5) * m_tau_s)) * 0.15915493667125701904296875))) + m_ambient_top;
    float m_tr = exp(-m_tau_v);
    m_r_t = m_t;
    float m_far = 200000.0;
    float m_fade = 1.0 - smoothstep(0.5 * m_far, m_far, m_t);
    return float4((m_light * (1.0 - m_tr)) * m_fade, mix(1.0, m_tr, m_fade));
}

static inline __attribute__((always_inline))
float m_contrail_hash(thread const float& m_a, thread const float& m_b)
{
    return fract(sin((m_a * 127.09999847412109375) + (m_b * 311.70001220703125)) * 43758.546875);
}

static inline __attribute__((always_inline))
float m_wc_layer_cover_n(thread const float& m_n, thread const float& m_cover, thread const float2& m_xz, thread const bool& m_high, constant MaterialUniforms& material)
{
    float m_c = fast::clamp(((m_n - (1.0 - m_cover)) / fast::max(m_cover, 0.001000000047497451305389404296875)) * 1.5, 0.0, 1.0) * fast::min(1.0, 2.0 * m_cover);
    for (int m_i = 0; m_i < material.m_cloud_storm_count; m_i++)
    {
        float4 m_s = material.m_cloud_storms[m_i];
        float2 m_centre = m_s.xy + (material.m_cloud_high_dir * ((m_high ? 2.5 : 1.2000000476837158203125) * m_s.z));
        float2 m_d = m_xz - m_centre;
        m_c = 1.0 - ((1.0 - m_c) * (1.0 - (((m_high ? 1.0 : 0.60000002384185791015625) * exp((-dot(m_d, m_d)) / (((m_high ? 9.0 : 4.0) * m_s.z) * m_s.z))) * m_s.w)));
    }
    return m_c;
}

static inline __attribute__((always_inline))
float m_wc_wave_layer_rh(thread const float& m_n, thread const float& m_cover, thread const float& m_c)
{
    float m_u = (m_n - (1.0 - m_cover)) / fast::max(m_cover, 0.001000000047497451305389404296875);
    float m_rh = fast::clamp(0.930000007152557373046875 + (0.5 * m_u), mix(0.5, 0.800000011920928955078125, smoothstep(0.100000001490116119384765625, 0.300000011920928955078125, m_cover)), 0.930000007152557373046875);
    if (m_c > 0.001000000047497451305389404296875)
    {
        m_rh = fast::max(m_rh, 1.0 - (0.02999999932944774627685546875 * (1.0 - m_c)));
    }
    return m_rh;
}

static inline __attribute__((always_inline))
float4 m_march_contrails(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float& m_p_pixel, thread float& m_r_t, constant MaterialUniforms& material)
{
    m_r_t = 0.0;
    if (material.m_cloud_contrail_traffic <= 0.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_ro = float3(0.0, 6371000.0 + m_cam.y, 0.0);
    bool _11119 = m_cam.y < 9000.0;
    bool _11130;
    if (_11119)
    {
        float3 param = m_ro;
        float3 param_1 = m_rd;
        float param_2 = 6371000.0;
        _11130 = m_sphere_hits(param, param_1, param_2).x > 0.0;
    }
    else
    {
        _11130 = _11119;
    }
    if (_11130)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float2 m_cell = floor(m_cam.xz / float2(40000.0));
    float2 m_centre = (m_cell + float2(0.5)) * 40000.0;
    float m_tau_sum = 0.0;
    float m_t_sum = 0.0;
    float m_cos_theta = dot(m_rd, m_sun_dir);
    float _11336;
    for (int m_k = 0; m_k < 12; m_k++)
    {
        float m_fk = (float(m_k) + (17.0 * m_cell.x)) + (131.0 * m_cell.y);
        float param_3 = m_fk;
        float param_4 = 3.7000000476837158203125;
        if (m_contrail_hash(param_3, param_4) > (0.60000002384185791015625 * material.m_cloud_contrail_traffic))
        {
            continue;
        }
        float param_5 = m_fk;
        float param_6 = 9.1000003814697265625;
        float m_phase = m_contrail_hash(param_5, param_6) * 1200.0;
        float m_jn = floor((material.m_cloud_clock + m_phase) / 1200.0);
        for (int m_m = 0; m_m < 3; m_m++)
        {
            float m_j = m_jn - float(m_m);
            float param_7 = m_fk + m_j;
            float param_8 = 1.2999999523162841796875;
            float m_h = 9500.0 + (2500.0 * m_contrail_hash(param_7, param_8));
            float param_9 = m_fk + m_j;
            float param_10 = 2.900000095367431640625;
            float m_th = 6.283185482025146484375 * m_contrail_hash(param_9, param_10);
            float2 m_dir = float2(cos(m_th), sin(m_th));
            float2 m_perp = float2(-m_dir.y, m_dir.x);
            float param_11 = m_fk + m_j;
            float param_12 = 4.099999904632568359375;
            float param_13 = m_fk + m_j;
            float param_14 = 5.30000019073486328125;
            float2 m_o = (m_centre + (m_perp * ((m_contrail_hash(param_11, param_12) - 0.5) * 60000.0))) + (m_dir * ((m_contrail_hash(param_13, param_14) - 0.5) * 40000.0));
            float param_15 = m_fk + m_j;
            float param_16 = 6.69999980926513671875;
            float m_t_c = ((m_j * 1200.0) - m_phase) + (m_contrail_hash(param_15, param_16) * 1200.0);
            float m_tc = fast::max(material.m_cloud_air[0u] - (0.00650000013411045074462890625 * (m_h - material.m_cloud_air[2u])), -56.5);
            float m_p_pa = 101325.0 * exp((-m_h) / 8000.0);
            float m_g = (1.5 * m_p_pa) / 25000.0;
            float m_lg = log(fast::max(m_g - 0.0529999993741512298583984375, 0.0500000007450580596923828125));
            float m_t_lm = ((-46.45999908447265625) + (9.43000030517578125 * m_lg)) + ((0.7200000286102294921875 * m_lg) * m_lg);
            float3 param_17 = m_ro;
            float3 param_18 = m_rd;
            float param_19 = 6371000.0 + m_h;
            float2 m_hits = m_sphere_hits(param_17, param_18, param_19);
            if (m_cam.y < m_h)
            {
                _11336 = m_hits.y;
            }
            else
            {
                _11336 = m_hits.x;
            }
            float m_t = _11336;
            if ((m_t <= 0.0) || (m_t > 150000.0))
            {
                continue;
            }
            float3 m_pl = m_ro + (m_rd * m_t);
            float m_mu = abs(dot(m_rd, fast::normalize(m_pl)));
            float2 m_x = float2(m_cam.x + (m_rd.x * m_t), m_cam.z + (m_rd.z * m_t));
            float2 m_u = material.m_cloud_contrail_wind;
            float m_along = dot(m_x - m_o, m_dir);
            float m_a = ((240.0 * (material.m_cloud_clock - m_t_c)) - m_along) / fast::max(240.0 - dot(m_u, m_dir), 1.0);
            if (m_a < 1.0)
            {
                continue;
            }
            float m_ice_w = exp(0.009700000286102294921875 * fast::max(-m_tc, 0.0));
            float2 param_20 = ((m_x - material.m_cloud_high_drift) / float2(60000.0)) + float2(2.099999904632568359375, 7.30000019073486328125);
            float m_n_r = m_wc_value_noise(param_20);
            float m_rh_i = (0.5 + (0.4000000059604644775390625 * material.m_cloud_air[1u])) + (0.800000011920928955078125 * (m_n_r - 0.5));
            if (material.m_cloud_high_cover > 0.001000000047497451305389404296875)
            {
                float2 param_21 = (m_x + float2(9137.0, 3301.0)) - (material.m_cloud_high_drift - material.m_cloud_drift);
                float param_22 = material.m_cloud_high_scale;
                float m_n = m_wc_cover_noise_at(param_21, param_22, material);
                float param_23 = m_n;
                float param_24 = material.m_cloud_high_cover;
                float2 param_25 = m_x;
                bool param_26 = true;
                float param_27 = m_n;
                float param_28 = material.m_cloud_high_cover;
                float param_29 = m_wc_layer_cover_n(param_23, param_24, param_25, param_26, material);
                float m_rh_l = m_wc_wave_layer_rh(param_27, param_28, param_29) * m_ice_w;
                float m_d = (m_h - material.m_cloud_high_height) / 2500.0;
                m_rh_i = mix(m_rh_i, fast::max(m_rh_i, m_rh_l), exp((-m_d) * m_d) * fast::min(1.0, 4.0 * material.m_cloud_high_cover));
            }
            if (m_tc > (m_t_lm + (2.0 * fast::min(m_rh_i / m_ice_w, 1.0))))
            {
                continue;
            }
            float m_persist = smoothstep(0.980000019073486328125, 1.0499999523162841796875, m_rh_i);
            float m_life = mix(fast::clamp(10.0 / fast::max(1.0 - m_rh_i, 0.02999999932944774627685546875), 10.0, 300.0), 2400.0, m_persist);
            if (m_a > m_life)
            {
                continue;
            }
            float m_lat = dot((m_x - m_o) - (m_u * m_a), m_perp);
            float m_sig = sqrt(625.0 + powr(mix(0.1500000059604644775390625, 1.0, m_persist) * m_a, 2.0));
            float m_foot = m_t * m_p_pixel;
            float m_sig_v = sqrt((m_sig * m_sig) + (m_foot * m_foot));
            float m_tau_c = ((0.300000011920928955078125 * (25.0 / m_sig)) * (1.0 + (m_persist * fast::min(m_a / 900.0, 3.0)))) * (1.0 - smoothstep(0.699999988079071044921875 * m_life, m_life, m_a));
            float m_tau = ((m_tau_c * (m_sig / m_sig_v)) * exp((((-0.5) * m_lat) * m_lat) / (m_sig_v * m_sig_v))) / fast::max(m_mu, 0.07999999821186065673828125);
            if (m_tau > 9.9999997473787516355514526367188e-05)
            {
                m_tau_sum += m_tau;
                m_t_sum += (m_tau * m_t);
            }
        }
    }
    if (m_tau_sum <= 9.9999997473787516355514526367188e-05)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_r_t = m_t_sum / m_tau_sum;
    float m_tau_s = 0.300000011920928955078125 / fast::max(m_sun_dir.y, 0.0500000007450580596923828125);
    float param_30 = m_cos_theta;
    float param_31 = 0.0;
    float3 m_light = (m_sun_radiance * ((m_cirrus_phase(param_30, param_31, material) * exp((-0.5) * m_tau_s)) + float3((1.0 - exp((-0.5) * m_tau_s)) * 0.15915493667125701904296875))) + m_ambient_top;
    float m_tr = exp(-m_tau_sum);
    return float4(m_light * (1.0 - m_tr), m_tr);
}

static inline __attribute__((always_inline))
float m_wc_wave_eta(thread const float3& m_p, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_wave_field)
{
    float2 m_uv = (m_p.xz - material.m_cloud_wave_rect.xy) / float2(material.m_cloud_wave_rect.z);
    bool _15443 = any(m_uv < float2(0.0));
    bool _15450;
    if (!_15443)
    {
        _15450 = any(m_uv > float2(1.0));
    }
    else
    {
        _15450 = _15443;
    }
    if (_15450)
    {
        return 0.0;
    }
    float m_n = material.m_cloud_wave_rect.w;
    float2 m_st = (m_uv * m_n) - float2(0.5);
    float2 m_i0 = floor(m_st);
    float2 m_f = m_st - m_i0;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w0 = (((float2(1.0) - (m_f * 3.0)) + (m_f2 * 3.0)) - m_f3) / float2(6.0);
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w2 = (((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g0 = m_w0 + m_w1;
    float2 m_g1 = m_w2 + m_w3;
    float2 m_c0 = (((m_i0 - float2(1.0)) + (m_w1 / m_g0)) + float2(0.5)) / float2(m_n);
    float2 m_c1 = (((m_i0 + float2(1.0)) + (m_w3 / m_g1)) + float2(0.5)) / float2(m_n);
    float4 m_e = (((m_cloud_wave_field.sample(SAMPLER_LINEAR_CLAMP, m_c0, level(0.0)) * m_g0.x) + (m_cloud_wave_field.sample(SAMPLER_LINEAR_CLAMP, float2(m_c1.x, m_c0.y), level(0.0)) * m_g1.x)) * m_g0.y) + (((m_cloud_wave_field.sample(SAMPLER_LINEAR_CLAMP, float2(m_c0.x, m_c1.y), level(0.0)) * m_g0.x) + (m_cloud_wave_field.sample(SAMPLER_LINEAR_CLAMP, m_c1, level(0.0)) * m_g1.x)) * m_g1.y);
    float4 m_lv = material.m_cloud_wave_levels;
    if (m_p.y <= m_lv.x)
    {
        return m_e.x;
    }
    else
    {
        if (m_p.y <= m_lv.y)
        {
            return mix(m_e.x, m_e.y, (m_p.y - m_lv.x) / (m_lv.y - m_lv.x));
        }
        else
        {
            if (m_p.y <= m_lv.z)
            {
                return mix(m_e.y, m_e.z, (m_p.y - m_lv.y) / (m_lv.z - m_lv.y));
            }
            else
            {
                if (m_p.y <= m_lv.w)
                {
                    return mix(m_e.z, m_e.w, (m_p.y - m_lv.z) / (m_lv.w - m_lv.z));
                }
            }
        }
    }
    return m_e.w;
}

static inline __attribute__((always_inline))
float2 m_wc_wave_layers(thread const float2& m_xz, constant MaterialUniforms& material)
{
    float2 m_l = float2(0.0);
    if (material.m_cloud_mid_cover > 0.001000000047497451305389404296875)
    {
        float2 param = (m_xz + float2(4721.0, 8363.0)) - (material.m_cloud_mid_drift - material.m_cloud_drift);
        float param_1 = 3.0 * material.m_cloud_mid_scale;
        float m_n = m_wc_cover_noise_at(param, param_1, material);
        float param_2 = m_n;
        float param_3 = material.m_cloud_mid_cover;
        float param_4 = 0.0;
        m_l.x = -log(m_wc_wave_layer_rh(param_2, param_3, param_4));
    }
    if (material.m_cloud_high_cover > 0.001000000047497451305389404296875)
    {
        float2 param_5 = (m_xz + float2(9137.0, 3301.0)) - (material.m_cloud_high_drift - material.m_cloud_drift);
        float param_6 = material.m_cloud_high_scale;
        float m_n_1 = m_wc_cover_noise_at(param_5, param_6, material);
        float param_7 = m_n_1;
        float param_8 = material.m_cloud_high_cover;
        float2 param_9 = m_xz;
        bool param_10 = true;
        float param_11 = m_n_1;
        float param_12 = material.m_cloud_high_cover;
        float param_13 = m_wc_layer_cover_n(param_7, param_8, param_9, param_10, material);
        m_l.y = -log(m_wc_wave_layer_rh(param_11, param_12, param_13));
    }
    return m_l;
}

static inline __attribute__((always_inline))
float m_wc_wave_depression_l(thread const float& m_y, thread const float2& m_l, constant MaterialUniforms& material)
{
    float m_dz = m_y - material.m_cloud_air[2u];
    float m_t = material.m_cloud_air[0u] - (0.00650000013411045074462890625 * m_dz);
    float m_tk = m_t + 273.149993896484375;
    float m_k = (m_tk * m_tk) / 5423.0;
    float m_rh = fast::clamp((material.m_cloud_air[1u] * (exp((-fast::max(m_dz, 0.0)) / 8000.0) - 0.0199999995529651641845703125)) / 0.980000019073486328125, 0.00999999977648258209228515625, 1.0);
    float m_dep = (-log(m_rh)) * m_k;
    if (material.m_cloud_mid_cover > 0.001000000047497451305389404296875)
    {
        float m_d = (m_y - material.m_cloud_mid_height) / ((0.75 * material.m_cloud_mid_thickness) + 150.0);
        float m_w = exp((((-m_d) * m_d) * m_d) * m_d) * fast::min(1.0, 4.0 * material.m_cloud_mid_cover);
        m_dep = mix(m_dep, fast::min(m_dep, m_l.x * m_k), m_w);
    }
    if (material.m_cloud_high_cover > 0.001000000047497451305389404296875)
    {
        float m_d_1 = (m_y - material.m_cloud_high_height) / 800.0;
        float m_w_1 = exp((-m_d_1) * m_d_1) * fast::min(1.0, 4.0 * material.m_cloud_high_cover);
        m_dep = mix(m_dep, fast::min(m_dep, m_l.y * m_k), m_w_1);
    }
    return m_dep;
}

static inline __attribute__((always_inline))
float m_wc_plate_dep(thread const float3& m_p, constant MaterialUniforms& material)
{
    if (material.m_cloud_mid_cover <= 0.001000000047497451305389404296875)
    {
        return 0.0;
    }
    float2 param = (m_p.xz / float2(9000.0)) + float2(3.099999904632568359375, 7.69999980926513671875);
    float m_stack = smoothstep(0.0500000007450580596923828125, 0.3499999940395355224609375, m_wc_value_noise(param));
    if (m_stack <= 0.0)
    {
        return 0.0;
    }
    float m_d = (m_p.y - material.m_cloud_mid_height) / ((0.75 * material.m_cloud_mid_thickness) + 150.0);
    float2 param_1 = m_p.xz / float2(15000.0);
    float2 param_2 = (m_p.xz / float2(3000.0)) + float2(8.30000019073486328125, 2.900000095367431640625);
    float m_sheets = 0.5 + (0.5 * sin(6.283185482025146484375 * ((((m_p.y - material.m_cloud_mid_height) / 220.0) + (0.1500000059604644775390625 * m_wc_value_noise(param_1))) + (0.699999988079071044921875 * m_wc_value_noise(param_2)))));
    return (m_stack * exp((-m_d) * m_d)) * mix(-0.800000011920928955078125, 5.0, smoothstep(0.3499999940395355224609375, 0.64999997615814208984375, m_sheets));
}

static inline __attribute__((always_inline))
float m_wc_plate_x(thread const float& m_x0, thread const float3& m_p, thread const float& m_eta, constant MaterialUniforms& material)
{
    float3 param = m_p - float3(0.0, m_eta, 0.0);
    float m_pd = m_wc_plate_dep(param, material);
    float _15298;
    if (m_pd > 0.0)
    {
        _15298 = m_pd * (1.0 - smoothstep(900.0, 2000.0, m_x0));
    }
    else
    {
        _15298 = m_pd;
    }
    m_pd = _15298;
    return m_x0 - (125.0 * m_pd);
}

static inline __attribute__((always_inline))
float m_wc_wave_sigma(thread const float3& m_p, thread const float& m_eta, thread const float& m_x, constant MaterialUniforms& material)
{
    float m_tc = (material.m_cloud_air[0u] - (0.00650000013411045074462890625 * (m_p.y - material.m_cloud_air[2u]))) - (0.00980000011622905731201171875 * m_eta);
    float m_rate = 1.9999999949504854157567024230957e-06 * exp(0.0599999986588954925537109375 * fast::max(m_tc, -40.0));
    float m_rho_air = 1.22500002384185791015625 * exp((-m_p.y) / 8500.0);
    float m_ice = fast::clamp(((-20.0) - m_tc) / 10.0, 0.0, 1.0);
    float m_water = (m_rho_air * m_rate) * m_x;
    float m_r_liq = fast::clamp(powr(m_water / 628319977472.0, 0.3333333432674407958984375), 9.9999999747524270787835121154785e-07, 1.9999999494757503271102905273438e-05);
    return (1.5 * m_water) / mix(1000.0 * m_r_liq, 0.0275099985301494598388671875, m_ice);
}

static inline __attribute__((always_inline))
float m_wc_wave_extinction_l(thread const float3& m_p, thread const float& m_p_jitter, thread const float2& m_p_layers, thread float& m_r_lift, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_wave_field)
{
    m_r_lift = 0.0;
    bool _15835 = material.m_cloud_wave_slab.y > material.m_cloud_wave_slab.x;
    bool _15843;
    if (_15835)
    {
        _15843 = m_p.y >= material.m_cloud_wave_slab.x;
    }
    else
    {
        _15843 = _15835;
    }
    bool _15851;
    if (_15843)
    {
        _15851 = m_p.y <= material.m_cloud_wave_slab.y;
    }
    else
    {
        _15851 = _15843;
    }
    bool m_in_a = _15851;
    bool _15857 = material.m_cloud_wave_slab.w > material.m_cloud_wave_slab.z;
    bool _15865;
    if (_15857)
    {
        _15865 = m_p.y >= material.m_cloud_wave_slab.z;
    }
    else
    {
        _15865 = _15857;
    }
    bool _15873;
    if (_15865)
    {
        _15873 = m_p.y <= material.m_cloud_wave_slab.w;
    }
    else
    {
        _15873 = _15865;
    }
    bool m_in_b = _15873;
    if ((!m_in_a) && (!m_in_b))
    {
        return 0.0;
    }
    float3 param = m_p;
    float m_eta = m_wc_wave_eta(param, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
    if (m_eta <= 0.0)
    {
        return 0.0;
    }
    float2 _15895;
    if (m_p_layers.x >= 0.0)
    {
        _15895 = m_p_layers;
    }
    else
    {
        float2 param_1 = m_p.xz;
        _15895 = m_wc_wave_layers(param_1, material);
    }
    float2 m_l = _15895;
    float param_2 = m_p.y - m_eta;
    float2 param_3 = m_l;
    float param_4 = m_eta - (125.0 * m_wc_wave_depression_l(param_2, param_3, material));
    float3 param_5 = m_p;
    float param_6 = m_eta;
    float m_x = m_wc_plate_x(param_4, param_5, param_6, material) + m_p_jitter;
    if (m_x <= 0.0)
    {
        return 0.0;
    }
    m_r_lift = m_x;
    float3 param_7 = m_p;
    float param_8 = m_eta;
    float param_9 = m_x;
    return m_wc_wave_sigma(param_7, param_8, param_9, material);
}

static inline __attribute__((always_inline))
float m_bessel_j1(thread const float& m_x)
{
    if (m_x < 3.0)
    {
        float m_x2 = m_x * m_x;
        return m_x * (0.5 - (m_x2 * (0.0625 - (m_x2 * (0.00260416674427688121795654296875 - (m_x2 / 18432.0))))));
    }
    float m_ph = m_x - 2.35619449615478515625;
    return sqrt(0.636619746685028076171875 / m_x) * (cos(m_ph) - ((0.375 / m_x) * sin(m_ph)));
}

static inline __attribute__((always_inline))
float3 m_iridescence_airy(thread const float& m_p_sin, thread const float& m_p_radius_um)
{
    float3 m_v = float3((6.283185482025146484375 * m_p_radius_um) * m_p_sin) / float3(0.64999997615814208984375, 0.550000011920928955078125, 0.449999988079071044921875);
    float param = m_v.x;
    float param_1 = m_v.y;
    float param_2 = m_v.z;
    float3 m_j = float3(m_bessel_j1(param), m_bessel_j1(param_1), m_bessel_j1(param_2));
    return ((m_j * 4.0) * m_j) / fast::max(m_v * m_v, float3(9.9999997473787516355514526367188e-05));
}

static inline __attribute__((always_inline))
float3 m_iridescence_tint(thread const float& m_p_sin, thread const float& m_p_radius_um)
{
    float param = m_p_sin;
    float param_1 = 0.920000016689300537109375 * m_p_radius_um;
    float param_2 = m_p_sin;
    float param_3 = m_p_radius_um;
    float param_4 = m_p_sin;
    float param_5 = 1.08000004291534423828125 * m_p_radius_um;
    float3 m_airy = ((m_iridescence_airy(param, param_1) * 0.25) + (m_iridescence_airy(param_2, param_3) * 0.5)) + (m_iridescence_airy(param_4, param_5) * 0.25);
    float m_lum = dot(m_airy, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
    float3 m_tint = m_airy / float3(fast::max(m_lum, 9.9999999747524270787835121154785e-07));
    return fast::clamp(float3(1.0) + ((m_tint - float3(1.0)) * 2.2000000476837158203125), float3(0.1500000059604644775390625), float3(2.2000000476837158203125));
}

static inline __attribute__((always_inline))
float4 m_march_wave(thread const float2& m_slab, thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const float& m_jitter, thread const float& m_p_pixel, thread float& m_r_t, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture2d<float> m_cloud_wave_field)
{
    m_r_t = 0.0;
    float m_y0 = m_slab.x;
    float m_y1 = m_slab.y;
    if (m_y1 <= m_y0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 m_ro = float3(0.0, 6371000.0 + m_cam.y, 0.0);
    float3 param = m_ro;
    float3 param_1 = m_rd;
    float param_2 = 6371000.0 + m_y0;
    float2 m_hb = m_sphere_hits(param, param_1, param_2);
    float3 param_3 = m_ro;
    float3 param_4 = m_rd;
    float param_5 = 6371000.0 + m_y1;
    float2 m_ht = m_sphere_hits(param_3, param_4, param_5);
    float m_t0;
    float m_t1;
    if (m_cam.y < m_y0)
    {
        float3 param_6 = m_ro;
        float3 param_7 = m_rd;
        float param_8 = 6371000.0;
        if (m_sphere_hits(param_6, param_7, param_8).x > 0.0)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        m_t0 = m_hb.y;
        m_t1 = m_ht.y;
    }
    else
    {
        if (m_cam.y < m_y1)
        {
            m_t0 = 0.0;
            float _16008;
            if (m_hb.x > 0.0)
            {
                _16008 = m_hb.x;
            }
            else
            {
                _16008 = m_ht.y;
            }
            m_t1 = _16008;
        }
        else
        {
            if (m_ht.x < 0.0)
            {
                return float4(0.0, 0.0, 0.0, 1.0);
            }
            m_t0 = m_ht.x;
            float _16029;
            if (m_hb.x > 0.0)
            {
                _16029 = m_hb.x;
            }
            else
            {
                _16029 = m_ht.y;
            }
            m_t1 = _16029;
        }
    }
    float m_far = (0.5 * material.m_cloud_wave_rect.z) * 1.2000000476837158203125;
    if ((m_t0 > m_far) || (m_t1 <= m_t0))
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_t1 = fast::min(m_t1, fast::min(m_t0 + 16000.0, m_far));
    float m_ds = (m_t1 - m_t0) / 32.0;
    float m_cos_theta = dot(m_rd, m_sun_dir);
    float param_9 = m_cos_theta;
    float param_10 = 1.0;
    float m_phase0 = m_cloud_phase(param_9, param_10, material);
    float param_11 = m_cos_theta;
    float param_12 = 0.5;
    float m_phase1 = m_cloud_phase(param_11, param_12, material);
    float param_13 = m_cos_theta;
    float param_14 = 0.25;
    float m_phase2 = m_cloud_phase(param_13, param_14, material);
    float2 m_wdir = material.m_cloud_mid_dir;
    float3 m_radiance = float3(0.0);
    float m_transmittance = 1.0;
    float m_depth_sum = 0.0;
    float param_33;
    float param_37;
    float param_41;
    float param_48;
    float param_52;
    float _16667;
    for (int m_i = 0; m_i < 32; m_i++)
    {
        float m_tc = m_t0 + ((float(m_i) + 0.5) * m_ds);
        float3 m_pc = float3(m_cam.x + (m_rd.x * m_tc), length(m_ro + (m_rd * m_tc)) - 6371000.0, m_cam.z + (m_rd.z * m_tc));
        bool _16135 = m_pc.y < (m_y0 - (0.5 * m_ds));
        bool _16146;
        if (!_16135)
        {
            _16146 = m_pc.y > (m_y1 + (0.5 * m_ds));
        }
        else
        {
            _16146 = _16135;
        }
        if (_16146)
        {
            continue;
        }
        float m_ta = m_t0 + (float(m_i) * m_ds);
        float m_tb = m_ta + m_ds;
        float3 m_pa = float3(m_cam.x + (m_rd.x * m_ta), length(m_ro + (m_rd * m_ta)) - 6371000.0, m_cam.z + (m_rd.z * m_ta));
        float3 m_pb = float3(m_cam.x + (m_rd.x * m_tb), length(m_ro + (m_rd * m_tb)) - 6371000.0, m_cam.z + (m_rd.z * m_tb));
        float3 param_15 = m_pc;
        float3 param_16 = m_pa;
        float3 param_17 = m_pb;
        float m_eta_c = fast::max(m_wc_wave_eta(param_15, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field), fast::max(m_wc_wave_eta(param_16, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field), m_wc_wave_eta(param_17, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field)));
        if (m_eta_c <= (-200.0))
        {
            continue;
        }
        float2 param_18 = m_pc.xz;
        float2 m_layers = m_wc_wave_layers(param_18, material);
        float param_19 = m_pc.y - m_eta_c;
        float2 param_20 = m_layers;
        float m_dep = m_wc_wave_depression_l(param_19, param_20, material);
        if ((m_eta_c - (125.0 * m_dep)) < (-200.0))
        {
            continue;
        }
        bool m_ambient_done = false;
        float3 m_ambient_lens = float3(0.0);
        bool m_have_prev = false;
        float m_x_prev = 0.0;
        float m_sig_prev = 0.0;
        float3 m_l_prev = float3(0.0);
        float m_h = 0.125 * m_ds;
        for (int m_k = 0; m_k < 8; m_k++)
        {
            float m_t = m_t0 + ((float(m_i) + ((float(m_k) + m_jitter) * 0.125)) * m_ds);
            float3 m_p = float3(m_cam.x + (m_rd.x * m_t), length(m_ro + (m_rd * m_t)) - 6371000.0, m_cam.z + (m_rd.z * m_t));
            bool _16303 = m_p.y < m_y0;
            bool _16311;
            if (!_16303)
            {
                _16311 = m_p.y > m_y1;
            }
            else
            {
                _16311 = _16303;
            }
            if (_16311)
            {
                m_have_prev = false;
                continue;
            }
            float2 m_aw = float2(dot(m_p.xz, m_wdir), dot(m_p.xz, float2(-m_wdir.y, m_wdir.x)));
            float m_foot = fast::max(m_t * m_p_pixel, 0.03125 * m_ds);
            float m_lod = fast::max(log2(m_foot / 18.75), 0.0);
            float m_st = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_aw.x / 4000.0, m_aw.y / 2400.0, m_p.y / 1200.0), level(fast::max(m_lod - 1.5, 0.0))).z;
            float3 param_21 = m_p;
            float m_eta = m_wc_wave_eta(param_21, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
            float param_22 = m_p.y - m_eta;
            float2 param_23 = m_layers;
            float param_24 = m_eta - (125.0 * m_wc_wave_depression_l(param_22, param_23, material));
            float3 param_25 = m_p;
            float param_26 = m_eta;
            float m_x = m_wc_plate_x(param_24, param_25, param_26, material) + (10.0 * (m_st - 0.5));
            if (m_x <= 0.0)
            {
                if (m_have_prev && (m_x_prev > 0.0))
                {
                    float m_tr_x = exp((((-m_sig_prev) * m_h) * m_x_prev) / (m_x_prev - m_x));
                    m_radiance += ((m_l_prev * m_transmittance) * (1.0 - m_tr_x));
                    m_depth_sum += ((m_transmittance * (1.0 - m_tr_x)) * m_t);
                    m_transmittance *= m_tr_x;
                }
                m_have_prev = true;
                m_x_prev = m_x;
                continue;
            }
            float3 param_27 = m_p;
            float param_28 = m_eta;
            float param_29 = m_x;
            float m_sigma = m_wc_wave_sigma(param_27, param_28, param_29, material);
            if (m_sigma <= 0.0)
            {
                m_have_prev = false;
                continue;
            }
            float m_fib = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_aw.x / 3000.0, m_aw.y / 1200.0, m_p.y / 170.0), level(fast::max(log2(m_foot / 9.375), 0.0))).y;
            float m_profile = fast::clamp(m_x / 150.0, 0.0, 1.0);
            m_sigma *= mix(1.0, mix(0.75, 1.25, m_fib), 1.0 - smoothstep(0.100000001490116119384765625, 0.5, m_profile));
            float3 param_30 = m_p + (m_sun_dir * 40.0);
            float param_31 = 0.0;
            float2 param_32 = m_layers;
            float _16489 = m_wc_wave_extinction_l(param_30, param_31, param_32, param_33, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
            float m_lr = param_33;
            float3 param_34 = m_p + (m_sun_dir * 170.0);
            float param_35 = 0.0;
            float2 param_36 = m_layers;
            float _16501 = m_wc_wave_extinction_l(param_34, param_35, param_36, param_37, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
            m_lr = param_37;
            float3 param_38 = m_p + (m_sun_dir * 450.0);
            float param_39 = 0.0;
            float2 param_40 = m_layers;
            float _16515 = m_wc_wave_extinction_l(param_38, param_39, param_40, param_41, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
            m_lr = param_41;
            float m_tau = ((_16489 * 80.0) + (_16501 * 180.0)) + (_16515 * 380.0);
            float3 m_irid = float3(1.0);
            if ((material.m_cloud_iridescence > 0.0) && (m_cos_theta > 0.819999992847442626953125))
            {
                float m_s_th = sqrt(fast::max(1.0 - (m_cos_theta * m_cos_theta), 0.0));
                float m_w_ir = ((material.m_cloud_iridescence * smoothstep(0.7599999904632568359375, 0.87000000476837158203125, m_cos_theta)) * smoothstep(0.0, 0.1500000059604644775390625, m_profile)) * (1.0 - smoothstep(0.449999988079071044921875, 0.949999988079071044921875, m_profile));
                float2 param_42 = (m_p.xz / float2(2500.0)) + float2(5.30000019073486328125, 1.7000000476837158203125);
                float param_43 = m_s_th;
                float param_44 = mix(1.5, 5.0, smoothstep(0.0, 150.0, m_x)) + (0.60000002384185791015625 * m_wc_value_noise(param_42));
                m_irid = mix(float3(1.0), m_iridescence_tint(param_43, param_44), float3(m_w_ir));
            }
            float3 m_light = m_sun_radiance * ((m_irid * ((exp(-m_tau) * m_phase0) + ((0.5 * exp((-0.5) * m_tau)) * m_phase1))) + float3((0.25 * exp((-0.25) * m_tau)) * m_phase2));
            float m_diffuse = 1.0 / (1.0 + ((0.1124999821186065673828125 * m_tau) * 2.0));
            m_light += (((m_sun_radiance * m_diffuse) * mix(0.25, 1.0, smoothstep(0.0, 0.60000002384185791015625, m_profile))) * 0.15915493667125701904296875);
            if (!m_ambient_done)
            {
                float3 param_45 = m_p + float3(0.0, 80.0, 0.0);
                float param_46 = 0.0;
                float2 param_47 = m_layers;
                float _16626 = m_wc_wave_extinction_l(param_45, param_46, param_47, param_48, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
                m_lr = param_48;
                float3 param_49 = m_p + float3(0.0, 300.0, 0.0);
                float param_50 = 0.0;
                float2 param_51 = m_layers;
                float _16637 = m_wc_wave_extinction_l(param_49, param_50, param_51, param_52, SAMPLER_LINEAR_CLAMP, material, m_cloud_wave_field);
                m_lr = param_52;
                float m_tau_up = (_16626 * 160.0) + (_16637 * 280.0);
                m_ambient_lens = (m_ambient_top * (1.0 / (1.0 + ((0.1124999821186065673828125 * m_tau_up) * 2.0)))) + (m_ambient_bottom * 0.5);
                m_ambient_done = true;
            }
            float3 m_l = m_light + ((m_ambient_lens * mix(0.3499999940395355224609375, 1.0, sqrt(1.0 - m_profile))) * 1.39999997615814208984375);
            if (m_have_prev && (m_x_prev <= 0.0))
            {
                _16667 = m_x / (m_x - m_x_prev);
            }
            else
            {
                _16667 = 1.0;
            }
            float m_cover = _16667;
            float m_tr = exp(((-m_sigma) * m_h) * m_cover);
            m_have_prev = true;
            m_x_prev = m_x;
            m_sig_prev = m_sigma;
            m_l_prev = m_l;
            m_radiance += ((m_l * m_transmittance) * (1.0 - m_tr));
            m_depth_sum += ((m_transmittance * (1.0 - m_tr)) * m_t);
            m_transmittance *= m_tr;
        }
        if (m_transmittance < 0.00999999977648258209228515625)
        {
            break;
        }
    }
    float _16718;
    if (m_transmittance < 1.0)
    {
        _16718 = m_depth_sum / (1.0 - m_transmittance);
    }
    else
    {
        _16718 = m_t0;
    }
    m_r_t = _16718;
    float m_fade = 1.0 - smoothstep(0.699999988079071044921875 * m_far, m_far, m_t0);
    return float4(m_radiance * m_fade, mix(1.0, m_transmittance, m_fade));
}

static inline __attribute__((always_inline))
float4 m_march_cloud_layers(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const int& m_steps, thread const float& m_jitter, thread const float& m_p_pixel, thread const int& m_p_seg, thread const int& m_p_segs, thread const bool& m_p_all, thread const float2& m_p_range, thread const float4& m_p_far, thread const float& m_p_far_depth, thread float& m_r_depth, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture3d<float> m_cloud_light_grid, texture2d<float> m_cloud_sky_vis, texture3d<float> m_cloud_light_grid_prev, texture3d<float> m_cloud_skip_grid, texture2d<float> m_cloud_wave_field)
{
    float3 m_sun_low = m_sun_radiance;
    float3 m_sun_mid = m_sun_radiance;
    float3 m_sun_high = m_sun_radiance;
    float param = material.m_atmo_radii.x + material.m_cloud_base_height;
    float param_1 = m_sun_dir.y;
    float3 m_t_base = fast::max(m_atmo_light_transmittance(param, param_1, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance), float3(9.9999997473787516355514526367188e-05));
    float param_2 = material.m_atmo_radii.x + material.m_cloud_mid_height;
    float param_3 = m_sun_dir.y;
    m_sun_mid = m_sun_radiance * fast::min(m_atmo_light_transmittance(param_2, param_3, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance) / m_t_base, float3(20.0));
    float param_4 = material.m_atmo_radii.x + material.m_cloud_high_height;
    float param_5 = m_sun_dir.y;
    m_sun_high = m_sun_radiance * fast::min(m_atmo_light_transmittance(param_4, param_5, SAMPLER_LINEAR_CLAMP, material, m_atmo_transmittance) / m_t_base, float3(20.0));
    bool _16798 = material.m_cloud_mid_cover > 0.001000000047497451305389404296875;
    bool _16805;
    if (!_16798)
    {
        _16805 = material.m_cloud_storm_count > 0;
    }
    else
    {
        _16805 = _16798;
    }
    if (_16805)
    {
        float m_y_mid_low = material.m_cloud_base_height + (0.5 * material.m_cloud_thickness);
        float _16819;
        if (m_rd.y > 0.00999999977648258209228515625)
        {
            _16819 = (m_y_mid_low - m_cam.y) / m_rd.y;
        }
        else
        {
            _16819 = 30000.0;
        }
        float m_t_l = _16819;
        m_t_l = fast::clamp(m_t_l, 0.0, 30000.0);
        float3 m_pl = m_cam + (m_rd * m_t_l);
        float m_sy = fast::max(m_sun_dir.y, 0.0500000007450580596923828125);
        float2 m_pm = m_pl.xz + (m_sun_dir.xz * (fast::max(material.m_cloud_mid_height - m_pl.y, 0.0) / m_sy));
        float2 param_6 = m_pm;
        float m_tau_m = (m_wc_mid_cover(param_6, material) * material.m_cloud_mid_tau) / fast::max(m_sun_dir.y, 0.100000001490116119384765625);
        m_sun_low *= (1.0 / (1.0 + (0.112500004470348358154296875 * m_tau_m)));
    }
    float3 param_7 = m_cam;
    float3 param_8 = m_rd;
    float3 param_9 = m_sun_dir;
    float3 param_10 = m_sun_low;
    float3 param_11 = m_ambient_top;
    float3 param_12 = m_ambient_bottom;
    int param_13 = m_steps;
    float param_14 = m_jitter;
    float param_15 = m_p_pixel;
    int param_16 = m_p_seg;
    int param_17 = m_p_segs;
    float2 param_18 = m_p_range;
    float param_19;
    float4 _16904 = m_march_cumulus(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, param_16, param_17, param_18, param_19, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_cloud_light_grid, m_cloud_sky_vis, m_cloud_light_grid_prev, m_cloud_skip_grid);
    float m_d_low = param_19;
    float4 m_low = _16904;
    if (m_p_far.w < 0.999000012874603271484375)
    {
        float4 param_20 = m_low;
        float param_21 = m_d_low;
        float4 param_22 = m_p_far;
        float param_23 = m_p_far_depth;
        float param_24;
        float4 _16920 = m_cloud_over(param_20, param_21, param_22, param_23, param_24);
        m_d_low = param_24;
        m_low = _16920;
    }
    if (!m_p_all)
    {
        m_r_depth = m_d_low;
        return m_low;
    }
    bool _16931 = m_p_segs > 1;
    bool _16937;
    if (_16931)
    {
        _16937 = material.m_cloud_segment_split == 1;
    }
    else
    {
        _16937 = _16931;
    }
    bool _16944;
    if (_16937)
    {
        _16944 = m_p_seg != (m_p_segs - 1);
    }
    else
    {
        _16944 = _16937;
    }
    float m_side = _16944 ? 0.0 : 1.0;
    float3 param_25 = m_cam;
    float3 param_26 = m_rd;
    float3 param_27 = m_sun_dir;
    float3 param_28 = m_sun_mid;
    float3 param_29 = m_ambient_top;
    float3 param_30 = m_ambient_bottom;
    float param_31 = m_jitter;
    float param_32 = m_p_pixel;
    float param_33;
    float4 _16965 = m_march_altocumulus(param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    float m_d_mid = param_33;
    float4 m_mid = _16965;
    float4 _16968 = m_mid;
    float3 _16970 = _16968.xyz * m_side;
    m_mid.x = _16970.x;
    m_mid.y = _16970.y;
    m_mid.z = _16970.z;
    float3 param_34 = m_cam;
    float3 param_35 = m_rd;
    float3 param_36 = m_sun_dir;
    float3 param_37 = m_sun_mid;
    float3 param_38 = m_ambient_top;
    float3 param_39 = m_ambient_bottom;
    float param_40 = m_jitter;
    float param_41 = m_p_pixel;
    float param_42;
    float4 _16996 = m_march_virga(param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    float m_d_vir = param_42;
    float4 m_vir = _16996;
    float4 _16999 = m_vir;
    float3 _17001 = _16999.xyz * m_side;
    m_vir.x = _17001.x;
    m_vir.y = _17001.y;
    m_vir.z = _17001.z;
    if (m_vir.w < 1.0)
    {
        float4 _17018;
        if (m_cam.y < material.m_cloud_mid_height)
        {
            float4 param_43 = m_vir;
            float param_44 = m_d_vir;
            float4 param_45 = m_mid;
            float param_46 = m_d_mid;
            float param_47;
            float4 _17030 = m_cloud_over(param_43, param_44, param_45, param_46, param_47);
            m_d_mid = param_47;
            _17018 = _17030;
        }
        else
        {
            float4 param_48 = m_mid;
            float param_49 = m_d_mid;
            float4 param_50 = m_vir;
            float param_51 = m_d_vir;
            float param_52;
            float4 _17042 = m_cloud_over(param_48, param_49, param_50, param_51, param_52);
            m_d_mid = param_52;
            _17018 = _17042;
        }
        m_mid = _17018;
    }
    float3 param_53 = m_cam;
    float3 param_54 = m_rd;
    float3 param_55 = m_sun_dir;
    float3 param_56 = m_sun_high;
    float3 param_57 = m_ambient_top;
    float param_58 = m_p_pixel;
    float param_59;
    float4 _17060 = m_march_cirrus(param_53, param_54, param_55, param_56, param_57, param_58, param_59, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT);
    float m_d_high = param_59;
    float4 m_high = _17060;
    float4 _17063 = m_high;
    float3 _17065 = _17063.xyz * m_side;
    m_high.x = _17065.x;
    m_high.y = _17065.y;
    m_high.z = _17065.z;
    float3 param_60 = m_cam;
    float3 param_61 = m_rd;
    float3 param_62 = m_sun_dir;
    float3 param_63 = m_sun_high;
    float3 param_64 = m_ambient_top;
    float param_65 = m_p_pixel;
    float param_66;
    float4 _17087 = m_march_contrails(param_60, param_61, param_62, param_63, param_64, param_65, param_66, material);
    float m_d_con = param_66;
    float4 m_con = _17087;
    float4 _17090 = m_con;
    float3 _17092 = _17090.xyz * m_side;
    m_con.x = _17092.x;
    m_con.y = _17092.y;
    m_con.z = _17092.z;
    if (m_con.w < 1.0)
    {
        float4 _17109;
        if (m_cam.y < material.m_cloud_high_height)
        {
            float4 param_67 = m_high;
            float param_68 = m_d_high;
            float4 param_69 = m_con;
            float param_70 = m_d_con;
            float param_71;
            float4 _17121 = m_cloud_over(param_67, param_68, param_69, param_70, param_71);
            m_d_high = param_71;
            _17109 = _17121;
        }
        else
        {
            float4 param_72 = m_con;
            float param_73 = m_d_con;
            float4 param_74 = m_high;
            float param_75 = m_d_high;
            float param_76;
            float4 _17133 = m_cloud_over(param_72, param_73, param_74, param_75, param_76);
            m_d_high = param_76;
            _17109 = _17133;
        }
        m_high = _17109;
    }
    float m_d_wa = 0.0;
    float m_d_wb = 0.0;
    float4 m_wa = float4(0.0, 0.0, 0.0, 1.0);
    float4 m_wb = m_wa;
    float2 _17152;
    float param_86;
    for (int m_k = 0; m_k < 2; m_k++)
    {
        if (m_k == 0)
        {
            _17152 = material.m_cloud_wave_slab.xy;
        }
        else
        {
            _17152 = material.m_cloud_wave_slab.zw;
        }
        float2 param_77 = _17152;
        float3 param_78 = m_cam;
        float3 param_79 = m_rd;
        float3 param_80 = m_sun_dir;
        float3 param_81 = m_sun_mid;
        float3 param_82 = m_ambient_top;
        float3 param_83 = m_ambient_bottom;
        float param_84 = m_jitter;
        float param_85 = m_p_pixel;
        float4 _17182 = m_march_wave(param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, param_85, param_86, SAMPLER_LINEAR_CLAMP, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_wave_field);
        float m_d_w = param_86;
        float4 m_w = _17182;
        float4 _17185 = m_w;
        float3 _17187 = _17185.xyz * m_side;
        m_w.x = _17187.x;
        m_w.y = _17187.y;
        m_w.z = _17187.z;
        if (m_k == 0)
        {
            m_wa = m_w;
            m_d_wa = m_d_w;
        }
        else
        {
            m_wb = m_w;
            m_d_wb = m_d_w;
        }
    }
    float4 _17211;
    float m_d_wave;
    if (m_cam.y < material.m_cloud_wave_slab.z)
    {
        float4 param_87 = m_wa;
        float param_88 = m_d_wa;
        float4 param_89 = m_wb;
        float param_90 = m_d_wb;
        float param_91;
        float4 _17224 = m_cloud_over(param_87, param_88, param_89, param_90, param_91);
        m_d_wave = param_91;
        _17211 = _17224;
    }
    else
    {
        float4 param_92 = m_wb;
        float param_93 = m_d_wb;
        float4 param_94 = m_wa;
        float param_95 = m_d_wa;
        float param_96;
        float4 _17236 = m_cloud_over(param_92, param_93, param_94, param_95, param_96);
        m_d_wave = param_96;
        _17211 = _17236;
    }
    float4 m_wave = _17211;
    float4 m_o;
    float m_d;
    if (m_cam.y < material.m_cloud_mid_height)
    {
        bool _17250 = material.m_cloud_wave_slab.y <= material.m_cloud_wave_slab.x;
        bool _17263;
        if (!_17250)
        {
            _17263 = (0.5 * (material.m_cloud_wave_slab.x + material.m_cloud_wave_slab.y)) < material.m_cloud_mid_height;
        }
        else
        {
            _17263 = _17250;
        }
        if (_17263)
        {
            float4 param_97 = m_low;
            float param_98 = m_d_low;
            float4 param_99 = m_wave;
            float param_100 = m_d_wave;
            float param_101;
            float4 _17277 = m_cloud_over(param_97, param_98, param_99, param_100, param_101);
            m_d = param_101;
            m_o = _17277;
            float4 param_102 = m_o;
            float param_103 = m_d;
            float4 param_104 = m_mid;
            float param_105 = m_d_mid;
            float param_106;
            float4 _17288 = m_cloud_over(param_102, param_103, param_104, param_105, param_106);
            m_d = param_106;
            m_o = _17288;
        }
        else
        {
            float4 param_107 = m_low;
            float param_108 = m_d_low;
            float4 param_109 = m_mid;
            float param_110 = m_d_mid;
            float param_111;
            float4 _17300 = m_cloud_over(param_107, param_108, param_109, param_110, param_111);
            m_d = param_111;
            m_o = _17300;
            float4 param_112 = m_o;
            float param_113 = m_d;
            float4 param_114 = m_wave;
            float param_115 = m_d_wave;
            float param_116;
            float4 _17311 = m_cloud_over(param_112, param_113, param_114, param_115, param_116);
            m_d = param_116;
            m_o = _17311;
        }
        float4 param_117 = m_o;
        float param_118 = m_d;
        float4 param_119 = m_high;
        float param_120 = m_d_high;
        float param_121;
        float4 _17322 = m_cloud_over(param_117, param_118, param_119, param_120, param_121);
        m_r_depth = param_121;
        m_o = _17322;
        return m_o;
    }
    float4 param_122 = m_low;
    float param_123 = m_d_low;
    float4 param_124 = m_wave;
    float param_125 = m_d_wave;
    float param_126;
    float4 _17335 = m_cloud_over(param_122, param_123, param_124, param_125, param_126);
    m_d_low = param_126;
    m_low = _17335;
    if (m_cam.y < material.m_cloud_mid_height)
    {
        float4 param_127 = m_low;
        float param_128 = m_d_low;
        float4 param_129 = m_mid;
        float param_130 = m_d_mid;
        float param_131;
        float4 _17353 = m_cloud_over(param_127, param_128, param_129, param_130, param_131);
        m_d = param_131;
        m_o = _17353;
        float4 param_132 = m_o;
        float param_133 = m_d;
        float4 param_134 = m_high;
        float param_135 = m_d_high;
        float param_136;
        float4 _17364 = m_cloud_over(param_132, param_133, param_134, param_135, param_136);
        m_r_depth = param_136;
        m_o = _17364;
    }
    else
    {
        if (m_cam.y < material.m_cloud_high_height)
        {
            float4 param_137 = m_mid;
            float param_138 = m_d_mid;
            float4 param_139 = m_low;
            float param_140 = m_d_low;
            float param_141;
            float4 _17383 = m_cloud_over(param_137, param_138, param_139, param_140, param_141);
            m_d = param_141;
            m_o = _17383;
            float4 param_142 = m_o;
            float param_143 = m_d;
            float4 param_144 = m_high;
            float param_145 = m_d_high;
            float param_146;
            float4 _17394 = m_cloud_over(param_142, param_143, param_144, param_145, param_146);
            m_r_depth = param_146;
            m_o = _17394;
        }
        else
        {
            float4 param_147 = m_high;
            float param_148 = m_d_high;
            float4 param_149 = m_mid;
            float param_150 = m_d_mid;
            float param_151;
            float4 _17406 = m_cloud_over(param_147, param_148, param_149, param_150, param_151);
            m_d = param_151;
            m_o = _17406;
            float4 param_152 = m_o;
            float param_153 = m_d;
            float4 param_154 = m_low;
            float param_155 = m_d_low;
            float param_156;
            float4 _17417 = m_cloud_over(param_152, param_153, param_154, param_155, param_156);
            m_r_depth = param_156;
            m_o = _17417;
        }
    }
    return m_o;
}

static inline __attribute__((always_inline))
void m_far_panorama_out(thread const float3& m_rd, thread const float4& m_clouds, thread const float& m_depth, thread float3& m_r_color, thread float& m_r_alpha, thread float& m_r_depth, constant SkySceneData& sky_scene_data, texture2d<float> far_panorama_color, sampler SAMPLER_LINEAR_REPEAT, texture2d<float> far_panorama_depth, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, constant Params& params)
{
    float4 m_o = m_clouds;
    float m_d = (m_clouds.w < 0.999000012874603271484375) ? m_depth : 0.0;
    bool _8674 = sky_scene_data.far_panorama_origin.w > 0.5;
    bool _8681;
    if (_8674)
    {
        _8681 = material.m_cloud_far_panorama_blend > 0.0;
    }
    else
    {
        _8681 = _8674;
    }
    if (_8681)
    {
        float3 m_off = float3(params.position) - sky_scene_data.far_panorama_origin.xyz;
        float3 m_dir = m_rd;
        bool _8698 = m_d > 0.0;
        bool _8705;
        if (_8698)
        {
            _8705 = dot(m_off, m_off) > 1.0;
        }
        else
        {
            _8705 = _8698;
        }
        if (_8705)
        {
            m_dir = fast::normalize(m_off + (m_rd * m_d));
        }
        float3 param = m_dir;
        float4 m_prev = sky_far_panorama(param, sky_scene_data, far_panorama_color, SAMPLER_LINEAR_REPEAT);
        bool _8720 = m_prev.w >= 0.0;
        bool _8733;
        if (_8720)
        {
            _8733 = length(m_off) < (material.m_cloud_far_panorama_reach * material.m_cloud_far_split);
        }
        else
        {
            _8733 = _8720;
        }
        if (_8733)
        {
            float3 param_1 = m_dir;
            float m_pd = sky_far_panorama_depth(param_1, sky_scene_data, far_panorama_depth, SAMPLER_NEAREST_CLAMP);
            m_o = mix(m_o, m_prev, float4(material.m_cloud_far_panorama_blend));
            float _8751;
            if ((m_d > 0.0) && (m_pd > 0.0))
            {
                _8751 = mix(m_d, m_pd, material.m_cloud_far_panorama_blend);
            }
            else
            {
                _8751 = fast::max(m_d, m_pd);
            }
            m_d = _8751;
        }
    }
    m_r_color = m_o.xyz;
    m_r_alpha = m_o.w;
    m_r_depth = m_d;
}

static inline __attribute__((always_inline))
float4 m_march_lake_snow(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_bottom, thread const float& m_jitter, thread const float& m_p_t_min, thread const float& m_p_t_max, thread float& m_r_t, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field)
{
    m_r_t = 0.0;
    float m_base = material.m_cloud_base_height;
    float m_t0 = fast::max(1500.0, m_p_t_min);
    float m_t1 = fast::min(60000.0, m_p_t_max);
    if (m_rd.y > 0.001000000047497451305389404296875)
    {
        m_t1 = fast::min(m_t1, (m_base - m_cam.y) / m_rd.y);
    }
    else
    {
        if (m_rd.y < (-0.001000000047497451305389404296875))
        {
            m_t1 = fast::min(m_t1, ((-50.0) - m_cam.y) / m_rd.y);
        }
    }
    if (m_cam.y > m_base)
    {
        if (m_rd.y >= (-0.001000000047497451305389404296875))
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        m_t0 = fast::max(m_t0, (m_base - m_cam.y) / m_rd.y);
    }
    if (m_t1 <= m_t0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float m_e = ((-10.03999996185302734375) + (1.40999996662139892578125 * material.m_cloud_air[0u])) + (9.0 * material.m_cloud_air[1u]);
    float m_snow = 1.0 / (1.0 + exp(fast::clamp(m_e, -60.0, 60.0)));
    float2 m_slant = material.m_cloud_rain_slant * mix(1.0, 3.5, m_snow);
    int m_n = (m_p_t_min > 0.0) ? 32 : 16;
    float3 m_col = float3(0.0);
    float m_tr = 1.0;
    float m_wsum = 0.0;
    float m_dsum = 0.0;
    float m_g = 0.60000002384185791015625;
    float m_mu = dot(m_rd, m_sun_dir);
    float m_hg = (1.0 - (m_g * m_g)) / (12.56637096405029296875 * powr((1.0 + (m_g * m_g)) - ((2.0 * m_g) * m_mu), 1.5));
    for (int m_k = 0; m_k < m_n; m_k++)
    {
        float m_fa = (float(m_k) + m_jitter) / float(m_n);
        float m_fb = ((float(m_k) + 1.0) + m_jitter) / float(m_n);
        float m_ta = m_t0 * powr(m_t1 / m_t0, m_fa);
        float m_t = m_t0 * powr(m_t1 / m_t0, ((float(m_k) + 0.5) + m_jitter) / float(m_n));
        float m_dt = (m_t0 * powr(m_t1 / m_t0, m_fb)) - m_ta;
        float3 m_p = m_cam + (m_rd * m_t);
        bool _18624 = m_p.y > m_base;
        bool _18631;
        if (!_18624)
        {
            _18631 = m_p.y < (-50.0);
        }
        else
        {
            _18631 = _18624;
        }
        if (_18631)
        {
            continue;
        }
        float2 m_q = m_p.xz - (m_slant * (m_base - m_p.y));
        float2 m_qn = m_q - material.m_cloud_drift;
        float2 param = (m_qn / float2(4000.0)) + float2(2.099999904632568359375, 9.3999996185302734375);
        float2 param_1 = (m_qn / float2(4000.0)) + float2(7.69999980926513671875, 0.300000011920928955078125);
        float2 m_wander = (float2(m_wc_value_noise(param), m_wc_value_noise(param_1)) - float2(0.5)) * 1500.0;
        float2 param_2 = m_q + m_wander;
        float m_lake = m_wc_lake_effect(param_2, SAMPLER_LINEAR_CLAMP, material, m_cloud_lake_field);
        if (m_lake < 0.0199999995529651641845703125)
        {
            continue;
        }
        float2 param_3 = (m_qn / float2(2500.0)) + float2(23.1000003814697265625, 4.69999980926513671875);
        float2 param_4 = (m_qn / float2(800.0)) + float2(3.2999999523162841796875, 17.8999996185302734375);
        float2 param_5 = (m_qn / float2(250.0)) + float2(11.8999996185302734375, 6.19999980926513671875);
        float m_curt = ((0.5 * m_wc_value_noise(param_3)) + (0.300000011920928955078125 * m_wc_value_noise(param_4))) + (0.20000000298023223876953125 * m_wc_value_noise(param_5));
        float m_r = ((4.0 * m_lake) * mix(0.0, 2.2000000476837158203125, smoothstep(0.4199999868869781494140625, 0.680000007152557373046875, m_curt))) * smoothstep(100.0, 700.0, m_base - m_p.y);
        float m_sigma = mix(0.00031000000308267772197723388671875 * powr(m_r, 0.670000016689300537109375), 0.00196000002324581146240234375 * powr(fast::min(m_r, 5.0), 2.099999904632568359375), m_snow);
        float2 m_qs = m_p.xz + ((m_sun_dir.xz / float2(fast::max(m_sun_dir.y, 0.0500000007450580596923828125))) * (m_base - m_p.y));
        float2 param_6 = m_qs;
        float m_sun_vis = exp((-6.0) * m_wc_cover_type(param_6, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field).x) * step(0.0, m_sun_dir.y);
        float3 m_light = (m_ambient_bottom * mix(1.0, mix(0.4000000059604644775390625, 0.75, m_snow), m_lake)) + ((m_sun_radiance * m_sun_vis) * m_hg);
        float m_st = exp((-m_sigma) * m_dt);
        float m_w = m_tr * (1.0 - m_st);
        m_col += (m_light * m_w);
        m_dsum += (m_t * m_w);
        m_wsum += m_w;
        m_tr *= m_st;
        if (m_tr < 0.00999999977648258209228515625)
        {
            break;
        }
    }
    float _18812;
    if (m_wsum > 0.0)
    {
        _18812 = m_dsum / m_wsum;
    }
    else
    {
        _18812 = 0.0;
    }
    m_r_t = _18812;
    return float4(m_col, m_tr);
}

static inline __attribute__((always_inline))
float4 m_dust_map(thread const float2& m_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_dust_map)
{
    if (((device float*)&global_shader_uniforms.data[material.m_weather_map_rect])[2u] <= 0.0)
    {
        return float4(0.0);
    }
    float2 m_uv = (m_xz - global_shader_uniforms.data[material.m_weather_map_rect].xy) / global_shader_uniforms.data[material.m_weather_map_rect].zw;
    bool _17770 = m_uv.x <= 0.0;
    bool _17777;
    if (!_17770)
    {
        _17777 = m_uv.y <= 0.0;
    }
    else
    {
        _17777 = _17770;
    }
    bool _17784;
    if (!_17777)
    {
        _17784 = m_uv.x >= 1.0;
    }
    else
    {
        _17784 = _17777;
    }
    bool _17791;
    if (!_17784)
    {
        _17791 = m_uv.y >= 1.0;
    }
    else
    {
        _17791 = _17784;
    }
    if (_17791)
    {
        return float4(0.0);
    }
    float2 m_n = float2(int2(m_weather_dust_map.get_width(), m_weather_dust_map.get_height()));
    float2 m_st = (m_uv * m_n) - float2(0.5);
    float2 m_i0 = floor(m_st);
    float2 m_f = m_st - m_i0;
    float2 m_f2 = m_f * m_f;
    float2 m_f3 = m_f2 * m_f;
    float2 m_w0 = (((float2(1.0) - (m_f * 3.0)) + (m_f2 * 3.0)) - m_f3) / float2(6.0);
    float2 m_w1 = ((float2(4.0) - (m_f2 * 6.0)) + (m_f3 * 3.0)) / float2(6.0);
    float2 m_w2 = (((float2(1.0) + (m_f * 3.0)) + (m_f2 * 3.0)) - (m_f3 * 3.0)) / float2(6.0);
    float2 m_w3 = m_f3 / float2(6.0);
    float2 m_g0 = m_w0 + m_w1;
    float2 m_g1 = m_w2 + m_w3;
    float2 m_c0 = (((m_i0 - float2(1.0)) + (m_w1 / m_g0)) + float2(0.5)) / m_n;
    float2 m_c1 = (((m_i0 + float2(1.0)) + (m_w3 / m_g1)) + float2(0.5)) / m_n;
    return fast::max((((m_weather_dust_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_c0, level(0.0)) * m_g0.x) + (m_weather_dust_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_c1.x, m_c0.y), level(0.0)) * m_g1.x)) * m_g0.y) + (((m_weather_dust_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float2(m_c0.x, m_c1.y), level(0.0)) * m_g0.x) + (m_weather_dust_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_c1, level(0.0)) * m_g1.x)) * m_g1.y), float4(0.0));
}

static inline __attribute__((always_inline))
float m_dust_ground(thread const float2& m_xz, constant MaterialUniforms& material, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map)
{
    bool _17467 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[2u] > 0.0;
    bool _17476;
    if (_17467)
    {
        _17476 = ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_rect])[2u] > 0.0;
    }
    else
    {
        _17476 = _17467;
    }
    if (_17476)
    {
        float2 m_u = (m_xz - global_shader_uniforms.data[material.m_weather_terrain_rect].xy) / global_shader_uniforms.data[material.m_weather_terrain_rect].zw;
        bool _17495 = m_u.x >= 0.0;
        bool _17501;
        if (_17495)
        {
            _17501 = m_u.y >= 0.0;
        }
        else
        {
            _17501 = _17495;
        }
        bool _17507;
        if (_17501)
        {
            _17507 = m_u.x <= 1.0;
        }
        else
        {
            _17507 = _17501;
        }
        bool _17513;
        if (_17507)
        {
            _17513 = m_u.y <= 1.0;
        }
        else
        {
            _17513 = _17507;
        }
        if (_17513)
        {
            return m_weather_terrain_map.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_u, level(0.0)).w + ((device float*)&global_shader_uniforms.data[material.m_weather_terrain_info])[0u];
        }
    }
    return ((device float*)&global_shader_uniforms.data[material.m_weather_ground_height])[0u];
}

static inline __attribute__((always_inline))
float m_dust_density(thread const float3& m_p, thread const float4& m_m, thread const float& m_p_foot, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map)
{
    float m_col = m_m.x;
    float m_top = m_m.y;
    if ((m_col <= 0.001000000047497451305389404296875) || (m_top <= 1.0))
    {
        return 0.0;
    }
    float2 param = m_p.xz;
    float m_h = m_p.y - m_dust_ground(param, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map);
    if (m_h < 0.0)
    {
        return 0.0;
    }
    float m_head = smoothstep(0.0, 0.4000000059604644775390625, m_m.z);
    float2 param_1 = (m_p.xz / float2(fast::max(1.5 * m_top, 300.0))) + float2(41.700000762939453125, 13.30000019073486328125);
    float m_lobe = m_wc_value_noise(param_1);
    float m_top_eff = m_top * (1.0 + ((m_head * 0.5) * (m_lobe - 0.5)));
    if (m_h > (1.14999997615814208984375 * m_top_eff))
    {
        return 0.0;
    }
    float m_lod = fast::max(log2(m_p_foot / 4.6875), 0.0);
    float4 m_dn = m_cloud_detail.sample(SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, float3(m_p.x / 600.0, m_p.y / 450.0, m_p.z / 600.0), level(m_lod));
    float m_billow = (m_dn.z * 0.64999997615814208984375) + (m_dn.w * 0.3499999940395355224609375);
    float m_hs = m_top_eff / 3.0;
    float m_c = (m_col / (m_hs * 0.950212955474853515625)) * exp((-m_h) / m_hs);
    m_c = mix(m_c, m_col / fast::max(m_top_eff, 1.0), 0.699999988079071044921875 * m_head);
    float m_shape = smoothstep(0.0, 3.0, m_col) * sqrt(fast::clamp(1.0 - (m_h / (1.10000002384185791015625 * m_top_eff)), 0.0, 1.0));
    float m_e = ((0.20000000298023223876953125 + (0.5 * m_head)) * m_billow) * (1.0 - (0.699999988079071044921875 * m_shape));
    m_c *= (fast::clamp((m_shape - m_e) / fast::max(1.0 - m_e, 0.001000000047497451305389404296875), 0.0, 1.0) / fast::max(m_shape, 0.001000000047497451305389404296875));
    m_c *= (1.0 - ((0.5 * m_head) * (1.0 - smoothstep(0.0, 0.0599999986588954925537109375 * m_top, m_h))));
    if (((device float*)&global_shader_uniforms.data[material.m_weather_dust_near])[2u] > 0.0)
    {
        float m_r = length(m_p.xz - global_shader_uniforms.data[material.m_weather_dust_near].xy);
        float m_inside = (1.0 - smoothstep(0.800000011920928955078125 * ((device float*)&global_shader_uniforms.data[material.m_weather_dust_near])[2u], ((device float*)&global_shader_uniforms.data[material.m_weather_dust_near])[2u], m_r)) * (1.0 - smoothstep(0.800000011920928955078125 * ((device float*)&global_shader_uniforms.data[material.m_weather_dust_near])[3u], ((device float*)&global_shader_uniforms.data[material.m_weather_dust_near])[3u], m_h));
        m_c *= (1.0 - m_inside);
    }
    return m_c;
}

static inline __attribute__((always_inline))
float m_dust_at(thread const float3& m_p, thread const float& m_p_foot, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_dust_map)
{
    float2 m_q = (m_p.xz / float2(2200.0)) + float2(m_p.y / 1600.0, (-m_p.y) / 2100.0);
    float2 param = m_q + float2(3.099999904632568359375, 7.69999980926513671875);
    float2 param_1 = m_q + float2(11.3999996185302734375, 2.900000095367431640625);
    float2 m_w = float2(m_wc_value_noise(param), m_wc_value_noise(param_1)) - float2(0.5);
    float2 param_2 = m_p.xz + (m_w * 800.0);
    float3 param_3 = m_p;
    float4 param_4 = m_dust_map(param_2, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_dust_map);
    float param_5 = m_p_foot;
    return m_dust_density(param_3, param_4, param_5, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map);
}

static inline __attribute__((always_inline))
float4 m_march_dust(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const float& m_jitter, thread const float& m_p_pixel, thread const float& m_p_t_min, thread const float& m_p_t_max, thread float& m_r_t, constant MaterialUniforms& material, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_dust_map)
{
    m_r_t = 0.0;
    bool _17995 = material.m_cloud_dust.x <= 0.0;
    bool _18005;
    if (!_17995)
    {
        _18005 = ((device float*)&global_shader_uniforms.data[material.m_weather_dust_optics])[0u] <= 0.0;
    }
    else
    {
        _18005 = _17995;
    }
    if (_18005)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float m_y_top = (((device float*)&global_shader_uniforms.data[material.m_weather_ground_height])[0u] + (1.2999999523162841796875 * material.m_cloud_dust.x)) + 1500.0;
    float m_t0 = fast::max(m_p_t_min, 1.0);
    float m_t1 = fast::min(m_p_t_max, 60000.0);
    if (m_rd.y > 9.9999997473787516355514526367188e-05)
    {
        if (m_cam.y > m_y_top)
        {
            return float4(0.0, 0.0, 0.0, 1.0);
        }
        m_t1 = fast::min(m_t1, (m_y_top - m_cam.y) / m_rd.y);
    }
    else
    {
        if (m_cam.y > m_y_top)
        {
            if (m_rd.y > (-9.9999997473787516355514526367188e-05))
            {
                return float4(0.0, 0.0, 0.0, 1.0);
            }
            m_t0 = fast::max(m_t0, (m_y_top - m_cam.y) / m_rd.y);
        }
    }
    if (m_t1 <= m_t0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    float3 param = m_cam;
    float param_1 = 1.0;
    float m_c_cam = m_dust_at(param, param_1, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map, m_weather_dust_map);
    float m_sigma_m = ((device float*)&global_shader_uniforms.data[material.m_weather_dust_optics])[0u] * dot(global_shader_uniforms.data[material.m_weather_dust_optics].yzw, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
    float m_alb = ((device float*)&global_shader_uniforms.data[material.m_weather_dust_albedo])[1u];
    float m_g = ((device float*)&global_shader_uniforms.data[material.m_weather_dust_albedo])[3u];
    float m_mu = dot(m_rd, m_sun_dir);
    float m_ph0 = (1.0 - (m_g * m_g)) / (12.56637096405029296875 * powr((1.0 + (m_g * m_g)) - ((2.0 * m_g) * m_mu), 1.5));
    float m_f_ms = 1.0 - (m_alb * m_g);
    float m_s_ms = sqrt((1.0 - m_alb) / m_f_ms);
    float m_r_ms = (1.0 - m_s_ms) / (1.0 + m_s_ms);
    float m_k_ms = (4.0 * m_r_ms) * (1.0 + m_f_ms);
    float m_t_start = fast::max(m_t0, 20.0);
    float m_ratio = m_t1 / m_t_start;
    float m_t_in = -1.0;
    float m_t_out = -1.0;
    float m_prev = m_t_start;
    for (int m_k = 0; m_k <= 48; m_k++)
    {
        float m_tk = m_t_start * powr(m_ratio, float(m_k) / 48.0);
        float3 m_pk = m_cam + (m_rd * m_tk);
        float2 param_2 = m_pk.xz;
        if (m_dust_map(param_2, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_dust_map).x > 0.001000000047497451305389404296875)
        {
            if (m_t_in < 0.0)
            {
                m_t_in = m_prev;
            }
            m_t_out = fast::min(m_t_start * powr(m_ratio, float(m_k + 1) / 48.0), m_t1);
        }
        m_prev = m_tk;
    }
    if (m_t_in < 0.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }
    m_t_in = fast::max(m_t_in - 400.0, m_t0);
    m_t_out = fast::min(m_t_out + 400.0, m_t1);
    float m_dt = fast::clamp((m_t_out - m_t_in) / 96.0, 30.0, 150.0);
    m_t_out = fast::min(m_t_out, m_t_in + (m_dt * 96.0));
    float3 m_col = float3(0.0);
    float m_tr = 1.0;
    float m_wsum = 0.0;
    float m_dsum = 0.0;
    for (int m_k_1 = 0; m_k_1 < 96; m_k_1++)
    {
        float m_t = m_t_in + ((float(m_k_1) + m_jitter) * m_dt);
        float3 m_p = m_cam + (m_rd * m_t);
        float3 param_3 = m_p;
        float param_4 = m_t * m_p_pixel;
        float m_c = fast::max(m_dust_at(param_3, param_4, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map, m_weather_dust_map) - m_c_cam, 0.0);
        if (m_c <= 0.0)
        {
            continue;
        }
        float m_sigma = m_sigma_m * m_c;
        float3 param_5 = m_p + (m_sun_dir * 120.0);
        float param_6 = 120.0;
        float3 param_7 = m_p + (m_sun_dir * 480.0);
        float param_8 = 480.0;
        float m_tau_s = m_sigma_m * ((fast::max(m_dust_at(param_5, param_6, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map, m_weather_dust_map) - m_c_cam, 0.0) * 200.0) + (fast::max(m_dust_at(param_7, param_8, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map, m_weather_dust_map) - m_c_cam, 0.0) * 500.0));
        float2 param_9 = m_p.xz;
        float m_h = m_p.y - m_dust_ground(param_9, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map);
        float2 param_10 = m_p.xz;
        float m_top = fast::max(m_dust_map(param_10, material, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_dust_map).y, 1.0);
        float m_up = fast::clamp(m_h / m_top, 0.0, 1.0);
        float m_tau_up = ((m_sigma_m * m_c) * fast::max(m_top - m_h, 0.0)) * 0.5;
        float3 m_light = (m_sun_radiance * step(0.0, m_sun_dir.y)) * (((m_alb * exp(-m_tau_s)) * m_ph0) + ((m_k_ms / 12.56637096405029296875) * exp((-m_f_ms) * m_tau_s)));
        m_light += (((mix(m_ambient_bottom, m_ambient_top, float3(0.5 + (0.5 * m_up))) * 0.25) * m_k_ms) * (0.3499999940395355224609375 + (0.64999997615814208984375 * exp(((-0.5) * m_f_ms) * m_tau_up))));
        float m_st = exp((-m_sigma) * m_dt);
        m_col += ((m_light * m_tr) * (1.0 - m_st));
        m_dsum += ((m_tr * (1.0 - m_st)) * m_t);
        m_wsum += (m_tr * (1.0 - m_st));
        m_tr *= m_st;
        if (m_tr < 0.004999999888241291046142578125)
        {
            break;
        }
    }
    float _18418;
    if (m_wsum > 0.0)
    {
        _18418 = m_dsum / m_wsum;
    }
    else
    {
        _18418 = m_t0;
    }
    m_r_t = _18418;
    return float4(m_col, m_tr);
}

static inline __attribute__((always_inline))
float3 m_dust_tint(constant MaterialUniforms& material, const device GlobalShaderUniformData& __restrict global_shader_uniforms)
{
    float3 m_a = global_shader_uniforms.data[material.m_weather_dust_albedo].xyz;
    float3 m_s = sqrt(fast::max(float3(1.0) - m_a, float3(0.0)) / (float3(1.0) - (m_a * ((device float*)&global_shader_uniforms.data[material.m_weather_dust_albedo])[3u])));
    float3 m_r = (float3(1.0) - m_s) / (float3(1.0) + m_s);
    return m_r / float3(fast::max(m_r.y, 9.9999997473787516355514526367188e-05));
}

static inline __attribute__((always_inline))
float4 m_march_rain_shafts(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_bottom, thread const float& m_jitter, thread const float& m_p_t_min, thread const float& m_p_t_max, thread float& m_r_t, sampler SAMPLER_LINEAR_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field)
{
    m_r_t = 0.0;
    float3 m_col = float3(0.0);
    float m_tr = 1.0;
    float m_wsum = 0.0;
    float m_dsum = 0.0;
    float _18862;
    for (int m_i = 0; m_i < min(material.m_cloud_storm_count, 8); m_i++)
    {
        float m_rain = material.m_cloud_storm_rain[m_i].x;
        if (m_rain < 0.5)
        {
            continue;
        }
        float4 m_s = material.m_cloud_storms[m_i];
        if (material.m_cloud_storm_base[m_i].x > 0.0)
        {
            _18862 = material.m_cloud_storm_base[m_i].x;
        }
        else
        {
            _18862 = material.m_cloud_base_height;
        }
        float m_base = _18862;
        float m_snow = material.m_cloud_storm_snow[m_i].x;
        float2 m_slant = material.m_cloud_storm_slant * mix(1.0, 3.5, m_snow);
        float2 m_c = m_s.xy - (m_slant * (0.5 * m_base));
        float2 m_o2 = m_cam.xz - m_c;
        float2 m_d2 = m_rd.xz;
        float m_a = dot(m_d2, m_d2);
        if (m_a < 9.9999999747524270787835121154785e-07)
        {
            continue;
        }
        float m_rad = (2.900000095367431640625 * m_s.z) + ((length(m_slant) * 0.5) * m_base);
        float m_b = dot(m_o2, m_d2);
        float m_disc = (m_b * m_b) - (m_a * (dot(m_o2, m_o2) - (m_rad * m_rad)));
        if (m_disc <= 0.0)
        {
            continue;
        }
        float m_sq = sqrt(m_disc);
        float m_t0 = fast::max(((-m_b) - m_sq) / m_a, m_p_t_min);
        float m_t1 = fast::min(((-m_b) + m_sq) / m_a, m_p_t_max);
        if (m_rd.y > 0.0)
        {
            m_t1 = fast::min(m_t1, (m_base - m_cam.y) / m_rd.y);
        }
        else
        {
            if (m_cam.y > m_base)
            {
                m_t0 = fast::max(m_t0, (m_base - m_cam.y) / m_rd.y);
            }
        }
        if (m_t1 <= m_t0)
        {
            continue;
        }
        float m_dt = (m_t1 - m_t0) / 24.0;
        for (int m_k = 0; m_k < 24; m_k++)
        {
            float m_t = m_t0 + ((float(m_k) + m_jitter) * m_dt);
            float3 m_p = m_cam + (m_rd * m_t);
            bool _19031 = m_p.y > m_base;
            bool _19038;
            if (!_19031)
            {
                _19038 = m_p.y < (-50.0);
            }
            else
            {
                _19038 = _19031;
            }
            if (_19038)
            {
                continue;
            }
            float2 m_q = m_p.xz - (m_slant * (m_base - m_p.y));
            float2 m_qn = m_q - material.m_cloud_drift;
            float m_foot = 1.0 + ((0.449999988079071044921875 * (1.0 - smoothstep(0.0, 0.3499999940395355224609375 * m_base, m_p.y))) * (1.0 - m_snow));
            float2 param = (m_qn / float2(2500.0)) + float2(3.7000000476837158203125, float(m_i) * 2.099999904632568359375);
            float m_edge = 1.0 + (0.3499999940395355224609375 * (m_wc_value_noise(param) - 0.5));
            float2 m_dq = (m_q - m_s.xy) / float2(((0.89999997615814208984375 * m_s.z) * m_foot) * m_edge);
            float m_r2 = dot(m_dq, m_dq);
            float m_r = m_rain * exp(-mix(0.5 * (m_r2 + (m_r2 * m_r2)), m_r2, m_snow));
            if (m_r < 0.0500000007450580596923828125)
            {
                continue;
            }
            float m_cs = fast::min(m_s.z / 1000.0, 1.0);
            float2 param_1 = (m_qn / float2(1200.0 * m_cs)) + float2(float(m_i) * 13.69999980926513671875, 3.099999904632568359375);
            float2 param_2 = (m_qn / float2(400.0 * m_cs)) + float2(7.30000019073486328125, float(m_i) * 5.900000095367431640625);
            float2 param_3 = (m_qn / float2(130.0 * m_cs)) + float2(1.89999997615814208984375, 8.30000019073486328125);
            float m_curt = ((0.5 * m_wc_value_noise(param_1)) + (0.300000011920928955078125 * m_wc_value_noise(param_2))) + (0.20000000298023223876953125 * m_wc_value_noise(param_3));
            m_r *= (mix(0.0, 2.599999904632568359375, smoothstep(mix(0.449999988079071044921875, 0.37999999523162841796875, m_snow), mix(0.62000000476837158203125, 0.7200000286102294921875, m_snow), m_curt)) * smoothstep(0.0, mix(120.0, 500.0, m_snow), m_base - m_p.y));
            float m_sigma = mix(0.00031000000308267772197723388671875 * powr(m_r, 0.670000016689300537109375), 0.00196000002324581146240234375 * powr(fast::min(m_r, 5.0), 2.099999904632568359375), m_snow);
            float m_shield = exp((-m_r2) / 2.5600001811981201171875) * m_s.w;
            float2 m_qs = m_p.xz + ((m_sun_dir.xz / float2(fast::max(m_sun_dir.y, 0.0500000007450580596923828125))) * (m_base - m_p.y));
            float2 param_4 = m_qs;
            float m_sun_vis = exp((-6.0) * m_wc_cover_type(param_4, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field).x) * step(0.0, m_sun_dir.y);
            float m_g = 0.60000002384185791015625;
            float m_mu = dot(m_rd, m_sun_dir);
            float m_hg = (1.0 - (m_g * m_g)) / (12.56637096405029296875 * powr((1.0 + (m_g * m_g)) - ((2.0 * m_g) * m_mu), 1.5));
            float3 m_light = (m_ambient_bottom * mix(1.0, mix(0.081632666289806365966796875, 0.75, m_snow), m_shield)) + ((m_sun_radiance * m_sun_vis) * m_hg);
            float m_st = exp((-m_sigma) * m_dt);
            float m_w = m_tr * (1.0 - m_st);
            m_col += (m_light * m_w);
            m_dsum += (m_t * m_w);
            m_wsum += m_w;
            m_tr *= m_st;
        }
    }
    float _19300;
    if (m_wsum > 0.0)
    {
        _19300 = m_dsum / m_wsum;
    }
    else
    {
        _19300 = 0.0;
    }
    m_r_t = _19300;
    return float4(m_col, m_tr);
}

static inline __attribute__((always_inline))
float4 m_march_clouds(thread const float3& m_cam, thread const float3& m_rd, thread const float3& m_sun_dir, thread const float3& m_sun_radiance, thread const float3& m_ambient_top, thread const float3& m_ambient_bottom, thread const int& m_steps, thread const float& m_jitter, thread const float& m_p_pixel, thread const int& m_p_seg, thread const int& m_p_segs, thread const float2& m_p_range, thread const float4& m_p_far, thread const float& m_p_far_depth, thread float& m_r_depth, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_atmo_transmittance, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape, texture3d<float> m_cloud_light_grid, texture2d<float> m_cloud_sky_vis, texture3d<float> m_cloud_light_grid_prev, texture3d<float> m_cloud_skip_grid, texture2d<float> m_cloud_wave_field, const device GlobalShaderUniformData& __restrict global_shader_uniforms, texture2d<float> m_weather_terrain_map, texture2d<float> m_weather_dust_map)
{
    bool _19318 = m_p_segs > 1;
    bool _19324;
    if (_19318)
    {
        _19324 = material.m_cloud_segment_split == 1;
    }
    else
    {
        _19324 = _19318;
    }
    bool m_split = _19324;
    bool _19329 = (m_p_segs <= 1) || m_split;
    bool _19347;
    if (!_19329)
    {
        int _19339;
        if (m_cam.y < material.m_cloud_top_max)
        {
            _19339 = m_p_segs - 1;
        }
        else
        {
            _19339 = 0;
        }
        _19347 = m_p_seg == _19339;
    }
    else
    {
        _19347 = _19329;
    }
    bool m_all_layers = _19347;
    bool _19356;
    if (m_split)
    {
        _19356 = m_p_seg != (m_p_segs - 1);
    }
    else
    {
        _19356 = m_split;
    }
    float m_side = _19356 ? 0.0 : 1.0;
    float3 param = m_cam;
    float3 param_1 = m_rd;
    float3 param_2 = m_sun_dir;
    float3 param_3 = m_sun_radiance;
    float3 param_4 = m_ambient_top;
    float3 param_5 = m_ambient_bottom;
    int param_6 = m_steps;
    float param_7 = m_jitter;
    float param_8 = m_p_pixel;
    int param_9 = m_p_seg;
    int param_10 = m_p_segs;
    bool param_11 = m_all_layers;
    float2 param_12 = m_p_range;
    float4 param_13 = m_p_far;
    float param_14 = m_p_far_depth;
    float param_15;
    float4 _19391 = m_march_cloud_layers(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_atmo_transmittance, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape, m_cloud_light_grid, m_cloud_sky_vis, m_cloud_light_grid_prev, m_cloud_skip_grid, m_cloud_wave_field);
    float m_d = param_15;
    float4 m_o = _19391;
    m_r_depth = m_d;
    if (!m_all_layers)
    {
        return m_o;
    }
    if (material.m_cloud_lake.x > 0.0)
    {
        float3 param_16 = m_cam;
        float3 param_17 = m_rd;
        float3 param_18 = m_sun_dir;
        float3 param_19 = m_sun_radiance;
        float3 param_20 = m_ambient_bottom;
        float param_21 = m_jitter;
        float param_22 = 0.0;
        float param_23 = 1000000000.0;
        float param_24;
        float4 _19423 = m_march_lake_snow(param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field);
        float m_d_snow = param_24;
        float4 m_ls = _19423;
        float4 _19426 = m_ls;
        float3 _19428 = _19426.xyz * m_side;
        m_ls.x = _19428.x;
        m_ls.y = _19428.y;
        m_ls.z = _19428.z;
        if (m_ls.w < 0.999000012874603271484375)
        {
            float m_dd = m_r_depth;
            bool _19444 = m_d_snow < m_dd;
            bool _19451;
            if (!_19444)
            {
                _19451 = m_o.w >= 0.999000012874603271484375;
            }
            else
            {
                _19451 = _19444;
            }
            float4 _19452;
            if (_19451)
            {
                float4 param_25 = m_ls;
                float param_26 = m_d_snow;
                float4 param_27 = m_o;
                float param_28 = m_dd;
                float param_29;
                float4 _19464 = m_cloud_over(param_25, param_26, param_27, param_28, param_29);
                m_r_depth = param_29;
                _19452 = _19464;
            }
            else
            {
                float4 param_30 = m_o;
                float param_31 = m_dd;
                float4 param_32 = m_ls;
                float param_33 = m_d_snow;
                float param_34;
                float4 _19476 = m_cloud_over(param_30, param_31, param_32, param_33, param_34);
                m_r_depth = param_34;
                _19452 = _19476;
            }
            m_o = _19452;
            m_d = m_r_depth;
        }
    }
    if (material.m_cloud_dust.x > 0.0)
    {
        float3 param_35 = m_cam;
        float3 param_36 = m_rd;
        float3 param_37 = m_sun_dir;
        float3 param_38 = m_sun_radiance;
        float3 param_39 = m_ambient_top;
        float3 param_40 = m_ambient_bottom;
        float param_41 = m_jitter;
        float param_42 = m_p_pixel;
        float param_43 = 0.0;
        float param_44 = 1000000000.0;
        float param_45;
        float4 _19506 = m_march_dust(param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, param_45, material, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, global_shader_uniforms, m_weather_terrain_map, m_weather_dust_map);
        float m_d_dust = param_45;
        float4 m_du = _19506;
        if (m_du.w < 0.999000012874603271484375)
        {
            float4 _19516 = m_du;
            float3 _19518 = _19516.xyz * (m_dust_tint(material, global_shader_uniforms) * m_side);
            m_du.x = _19518.x;
            m_du.y = _19518.y;
            m_du.z = _19518.z;
            float m_dd_1 = m_r_depth;
            bool _19529 = m_d_dust < m_dd_1;
            bool _19536;
            if (!_19529)
            {
                _19536 = m_o.w >= 0.999000012874603271484375;
            }
            else
            {
                _19536 = _19529;
            }
            float4 _19537;
            if (_19536)
            {
                float4 param_46 = m_du;
                float param_47 = m_d_dust;
                float4 param_48 = m_o;
                float param_49 = m_dd_1;
                float param_50;
                float4 _19549 = m_cloud_over(param_46, param_47, param_48, param_49, param_50);
                m_r_depth = param_50;
                _19537 = _19549;
            }
            else
            {
                float4 param_51 = m_o;
                float param_52 = m_dd_1;
                float4 param_53 = m_du;
                float param_54 = m_d_dust;
                float param_55;
                float4 _19561 = m_cloud_over(param_51, param_52, param_53, param_54, param_55);
                m_r_depth = param_55;
                _19537 = _19561;
            }
            m_o = _19537;
            m_d = m_r_depth;
        }
    }
    if (material.m_cloud_storm_count == 0)
    {
        return m_o;
    }
    float3 param_56 = m_cam;
    float3 param_57 = m_rd;
    float3 param_58 = m_sun_dir;
    float3 param_59 = m_sun_radiance;
    float3 param_60 = m_ambient_bottom;
    float param_61 = m_jitter;
    float param_62 = 0.0;
    float param_63 = 1000000000.0;
    float param_64;
    float4 _19589 = m_march_rain_shafts(param_56, param_57, param_58, param_59, param_60, param_61, param_62, param_63, param_64, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field);
    float m_d_rain = param_64;
    float4 m_rain = _19589;
    float4 _19592 = m_rain;
    float3 _19594 = _19592.xyz * m_side;
    m_rain.x = _19594.x;
    m_rain.y = _19594.y;
    m_rain.z = _19594.z;
    if (m_rain.w >= 0.999000012874603271484375)
    {
        return m_o;
    }
    bool _19610 = m_d_rain < m_d;
    bool _19617;
    if (!_19610)
    {
        _19617 = m_o.w >= 0.999000012874603271484375;
    }
    else
    {
        _19617 = _19610;
    }
    float4 _19618;
    if (_19617)
    {
        float4 param_65 = m_rain;
        float param_66 = m_d_rain;
        float4 param_67 = m_o;
        float param_68 = m_d;
        float param_69;
        float4 _19630 = m_cloud_over(param_65, param_66, param_67, param_68, param_69);
        m_r_depth = param_69;
        _19618 = _19630;
    }
    else
    {
        float4 param_70 = m_o;
        float param_71 = m_d;
        float4 param_72 = m_rain;
        float param_73 = m_d_rain;
        float param_74;
        float4 _19642 = m_cloud_over(param_70, param_71, param_72, param_73, param_74);
        m_r_depth = param_74;
        _19618 = _19642;
    }
    return _19618;
}

static inline __attribute__((always_inline))
float m_atmo_aerosol_view(thread const float& m_r_cam, thread const float3& m_rd, constant MaterialUniforms& material)
{
    if (material.m_atmo_aerosol.y <= 0.0)
    {
        return 1.0;
    }
    float3 m_pw = float3(0.0, m_r_cam, 0.0) + (m_rd * material.m_atmo_aerosol.w);
    float m_r_w = length(m_pw);
    float param = m_r_w;
    float param_1 = dot(m_rd, m_pw) / m_r_w;
    return exp(-m_atmo_aerosol_tau(param, param_1, material));
}

static inline __attribute__((always_inline))
float3 m_moon_radiance(thread const float3& m_p_dir, thread const float3& m_p_l_sun, thread const float3& m_p_l_moon, thread const float3& m_p_e, thread const float& m_p_pixel_angle, thread float& m_r_cover, constant MaterialUniforms& material)
{
    m_r_cover = 0.0;
    float m_r = 0.5 * material.m_atmo_moon_angular_size;
    float m_c1 = dot(m_p_dir, m_p_l_moon);
    float m_th = acos(fast::clamp(m_c1, -1.0, 1.0));
    if (m_th > (m_r + m_p_pixel_angle))
    {
        return float3(0.0);
    }
    m_r_cover = 1.0 - smoothstep(m_r - (0.5 * m_p_pixel_angle), m_r + (0.5 * m_p_pixel_angle), m_th);
    float3 m_x = (m_p_dir - (m_p_l_moon * m_c1)) / float3(sin(m_r));
    float m_x2 = fast::min(dot(m_x, m_x), 1.0);
    float3 m_n = m_x - (m_p_l_moon * sqrt(1.0 - m_x2));
    float m_mu = fast::max(dot(m_n, -m_p_l_moon), 0.001000000047497451305389404296875);
    float m_mu0 = dot(m_n, m_p_l_sun);
    float m_ca = fast::clamp(dot(m_p_l_sun, -m_p_l_moon), -1.0, 1.0);
    float m_a = acos(m_ca);
    float m_phi = 1.0;
    if (m_a > 0.001000000047497451305389404296875)
    {
        m_phi = 1.0 - ((sin(0.5 * m_a) * tan(0.5 * m_a)) * log(1.0 / tan(0.25 * m_a)));
    }
    m_phi = fast::max(m_phi, 0.00200000009499490261077880859375);
    float3 m_full = (m_p_e / float3((3.1415927410125732421875 * m_r) * m_r)) / float3(m_phi);
    float3 m_earthshine = ((m_full * 0.00019999999494757503271102905273438) * 0.5) * (1.0 - m_ca);
    float3 _19874;
    if (m_mu0 > 0.0)
    {
        _19874 = ((m_full * 2.0) * m_mu0) / float3(m_mu0 + m_mu);
    }
    else
    {
        _19874 = float3(0.0);
    }
    return _19874 + m_earthshine;
}

static inline __attribute__((always_inline))
int3 m_star_cell(thread const float3& m_d)
{
    float3 m_a = abs(m_d);
    bool _19899 = m_a.x >= m_a.y;
    bool _19907;
    if (_19899)
    {
        _19907 = m_a.x >= m_a.z;
    }
    else
    {
        _19907 = _19899;
    }
    int m_face;
    float2 m_uv;
    if (_19907)
    {
        m_face = (m_d.x > 0.0) ? 0 : 1;
        m_uv = m_d.yz / float2(m_a.x);
    }
    else
    {
        if (m_a.y >= m_a.z)
        {
            m_face = (m_d.y > 0.0) ? 2 : 3;
            m_uv = m_d.xz / float2(m_a.y);
        }
        else
        {
            m_face = (m_d.z > 0.0) ? 4 : 5;
            m_uv = m_d.xy / float2(m_a.z);
        }
    }
    int2 m_c = clamp(int2(((m_uv * 0.5) + float2(0.5)) * 32.0), int2(0), int2(31));
    return int3(m_face, m_c);
}

static inline __attribute__((always_inline))
float3 m_star_radiance(thread const float3& m_p_dir, thread const float& m_p_pixel_angle, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_star_cells, texture2d<float> m_star_data)
{
    float3 m_d = fast::normalize(transpose(material.m_star_sky_basis) * m_p_dir);
    float3 param = m_d;
    int3 m_cell = m_star_cell(param);
    float2 m_se = m_star_cells.read(uint2(int2((m_cell.x * 32) + m_cell.y, m_cell.z)), 0).xy;
    int m_first = int(m_se.x);
    int m_count = min(int(m_se.y), 64);
    float m_sigma = fast::max(0.5 * m_p_pixel_angle, 0.00015000000712461769580841064453125);
    float m_inv2s2 = 0.5 / (m_sigma * m_sigma);
    float m_norm = m_inv2s2 / 3.1415927410125732421875;
    float3 m_sum = float3(0.0);
    for (int m_i = 0; m_i < m_count; m_i++)
    {
        int m_e = m_first + m_i;
        int2 m_px = int2(spvSMod(m_e, 128) * 2, m_e / 128);
        float4 m_s = m_star_data.read(uint2(m_px), 0);
        float m_c = dot(m_d, m_s.xyz);
        float m_th2 = 2.0 * fast::max(1.0 - m_c, 0.0);
        float m_w = m_th2 * m_inv2s2;
        if (m_w < 576.0)
        {
            float m_k = exp(-m_w) + (material.m_star_glare * (((0.125 * exp((-0.25) * m_w)) + (0.015625 * exp((-0.0625) * m_w))) + (0.001953125 * exp((-0.015625) * m_w))));
            m_sum += (m_star_data.read(uint2((m_px + int2(1, 0))), 0).xyz * ((m_s.w * m_norm) * m_k));
        }
    }
    return m_sum;
}

static inline __attribute__((always_inline))
float3 m_lightning_glow(thread const float3& m_cam, thread const float3& m_rd, thread const float& m_opacity, sampler SAMPLER_LINEAR_CLAMP, sampler SAMPLER_NEAREST_CLAMP, constant MaterialUniforms& material, texture2d<float> m_cloud_cover_map_a, texture2d<float> m_cloud_cover_map_b, texture2d<float> m_cloud_lake_field, texture2d<float> m_cloud_cell_mask, texture2d<float> m_cloud_cell_table, texture3d<float> m_cloud_detail, sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, texture3d<float> m_cloud_shape)
{
    float3 m_sum = float3(0.0);
    for (int m_i = 0; m_i < min(material.m_lightning_count, 4); m_i++)
    {
        float3 m_p = material.m_lightning_flashes[m_i].xyz;
        float m_t = fast::max(dot(m_p - m_cam, m_rd), 0.0);
        float m_d = length((m_cam + (m_rd * m_t)) - m_p);
        float2 param = m_p.xz;
        float3 param_1 = m_p;
        float2 param_2 = m_wc_cover_type(param, SAMPLER_LINEAR_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field);
        bool param_3 = false;
        float param_4 = 200.0;
        float m_sigma = m_wc_extinction(param_1, param_2, param_3, param_4, SAMPLER_LINEAR_CLAMP, SAMPLER_NEAREST_CLAMP, material, m_cloud_cover_map_a, m_cloud_cover_map_b, m_cloud_lake_field, m_cloud_cell_mask, m_cloud_cell_table, m_cloud_detail, SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, m_cloud_shape);
        float m_diffuse = 1.0 / (1.0 + ((0.1124999821186065673828125 * m_sigma) * m_d));
        m_sum += float3((material.m_lightning_flashes[m_i].w * m_diffuse) / (12.56637096405029296875 * ((m_d * m_d) + 40000.0)));
    }
    return (m_sum * float3(material.m_lightning_color)) * m_opacity;
}

static inline __attribute__((always_inline))
float4 fog_process(thread const float3& view, thread const float3& sky_color, constant SkySceneData& sky_scene_data, constant DirectionalLights& directional_lights)
{
    float3 fog_color = mix(float3(sky_scene_data.fog_light_color), sky_color, float3(sky_scene_data.fog_aerial_perspective));
    if (sky_scene_data.fog_sun_scatter > 0.001000000047497451305389404296875)
    {
        float4 sun_scatter = float4(0.0);
        float sun_total = 0.0;
        for (uint i = 0u; i < sky_scene_data.directional_light_count; i++)
        {
            float3 light_color = directional_lights.data[i].color_size.xyz * directional_lights.data[i].direction_energy.w;
            float light_amount = powr(fast::max(dot(view, directional_lights.data[i].direction_energy.xyz), 0.0), 8.0) * 3.1415927410125732421875;
            fog_color += ((light_color * light_amount) * sky_scene_data.fog_sun_scatter);
        }
    }
    return float4(fog_color, 1.0);
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample_bicubic(texture3d<float> p_fog, sampler p_sampler, thread const float3& p_uvw)
{
    float2 size = float2(int3(p_fog.get_width(), p_fog.get_height(), p_fog.get_depth()).xy);
    float2 texel = (p_uvw.xy * size) - float2(0.5);
    float2 base = floor(texel);
    float2 f = texel - base;
    float2 f2 = f * f;
    float2 f3 = f2 * f;
    float2 w0 = (((float2(1.0) - (f * 3.0)) + (f2 * 3.0)) - f3) / float2(6.0);
    float2 w1 = ((float2(4.0) - (f2 * 6.0)) + (f3 * 3.0)) / float2(6.0);
    float2 w2 = (((float2(1.0) + (f * 3.0)) + (f2 * 3.0)) - (f3 * 3.0)) / float2(6.0);
    float2 w3 = f3 / float2(6.0);
    float2 g0 = w0 + w1;
    float2 g1 = w2 + w3;
    float2 uv0 = ((base - float2(0.5)) + (w1 / g0)) / size;
    float2 uv1 = ((base + float2(1.5)) + (w3 / g1)) / size;
    float4 s00 = p_fog.sample(p_sampler, float3(uv0.x, uv0.y, p_uvw.z), level(0.0));
    float4 s10 = p_fog.sample(p_sampler, float3(uv1.x, uv0.y, p_uvw.z), level(0.0));
    float4 s01 = p_fog.sample(p_sampler, float3(uv0.x, uv1.y, p_uvw.z), level(0.0));
    float4 s11 = p_fog.sample(p_sampler, float3(uv1.x, uv1.y, p_uvw.z), level(0.0));
    return (((s00 * g0.x) + (s10 * g1.x)) * g0.y) + (((s01 * g0.x) + (s11 * g1.x)) * g1.y);
}

static inline __attribute__((always_inline))
float3 volumetric_fog_bayer_3d(thread const uint2& p_pixel)
{
    uint2 f = p_pixel & uint2(1u);
    uint2 c = (p_pixel >> uint2(1u)) & uint2(1u);
    uint3 cell = uint3(((f.x ^ f.y) << 1u) | (c.x ^ c.y), (f.y << 1u) | c.x, (c.y << 1u) | f.x);
    return (float3(cell) + float3(0.5)) * 0.25;
}

static inline __attribute__((always_inline))
float3 volumetric_fog_r3(thread const uint& p_frame)
{
    return float3(uint3(p_frame) * uint3(3518319154u, 2882110344u, 2360945575u)) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample_jittered(texture3d<float> p_fog, sampler p_sampler, thread const float3& p_uvw, thread const float3& p_noise)
{
    float3 offset = (p_noise - float3(0.5)) / float3(int3(p_fog.get_width(), p_fog.get_height(), p_fog.get_depth()));
    float4 a = p_fog.sample(p_sampler, (p_uvw + offset), level(0.0));
    float4 b = p_fog.sample(p_sampler, (p_uvw - offset), level(0.0));
    return (a + b) * 0.5;
}

static inline __attribute__((always_inline))
float3 volumetric_fog_fast_noise(texture2d_array<float> p_noise, sampler p_sampler, thread const uint2& p_pixel, thread const uint& p_frame)
{
    uint3 size = uint3(int3(p_noise.get_width(), p_noise.get_height(), p_noise.get_array_size()));
    uint loop = p_frame / size.z;
    uint param = loop;
    uint2 pixel = p_pixel + uint2(volumetric_fog_r3(param).xy * float2(size.xy));
    int layer = int(p_frame % size.z);
    int3 _20543 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_20543.xy), uint(_20543.z), 0).xy;
    int3 _20564 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_20564.xy), uint(_20564.z), 0).x;
    return float3(xy, z);
}

static inline __attribute__((always_inline))
float4 volumetric_fog_sample(texture3d<float> p_fog, texture2d_array<float> p_noise, sampler p_sampler, thread const float3& p_uvw, thread const uint& p_mode, thread const uint2& p_pixel, thread const uint& p_frame)
{
    switch (p_mode)
    {
        case 1u:
        {
            float3 param = p_uvw;
            return volumetric_fog_sample_bicubic(p_fog, p_sampler, param);
        }
        case 2u:
        {
            uint2 param_1 = p_pixel;
            uint param_2 = p_frame;
            float3 param_3 = p_uvw;
            float3 param_4 = fract(volumetric_fog_bayer_3d(param_1) + volumetric_fog_r3(param_2));
            return volumetric_fog_sample_jittered(p_fog, p_sampler, param_3, param_4);
        }
        case 3u:
        {
            uint2 param_5 = p_pixel;
            uint param_6 = p_frame;
            float3 param_7 = p_uvw;
            float3 param_8 = volumetric_fog_fast_noise(p_noise, p_sampler, param_5, param_6);
            return volumetric_fog_sample_jittered(p_fog, p_sampler, param_7, param_8);
        }
        default:
        {
            return p_fog.sample(p_sampler, p_uvw, level(0.0));
        }
    }
}

static inline __attribute__((always_inline))
float4 volumetric_fog_process(thread const float2& screen_uv, sampler SAMPLER_LINEAR_CLAMP, constant SkySceneData& sky_scene_data, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise, thread float4& gl_FragCoord)
{
    float3 fog_pos = float3(screen_uv, 1.0);
    float3 param = fog_pos;
    uint param_1 = sky_scene_data.volumetric_fog_sampling;
    uint2 param_2 = uint2(gl_FragCoord.xy);
    uint param_3 = sky_scene_data.frame_number;
    return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, param, param_1, param_2, param_3);
}

static inline __attribute__((always_inline))
float3 float_color_dither_noise(thread const float2& p_pixel)
{
    return fract(float3(dot(float2(171.0, 231.0), p_pixel + float2(0.535000026226043701171875, 8.715000152587890625))) / float3(103.0, 71.0, 97.0));
}

static inline __attribute__((always_inline))
float3 float_color_dither(thread const float3& p_color, thread const float3& p_noise)
{
    float3 color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    float3 power = as_type<float3>(as_type<uint3>(fast::max(color, float3(6.103515625e-05))) & uint3(2139095040u));
    float3 step_size = power * float3(0.015625, 0.015625, 0.03125);
    return floor((color / step_size) + p_noise) * step_size;
}

static inline __attribute__((always_inline))
void sky_finish(thread const float3& color, thread const float& alpha, thread const float& reprojection_depth, thread const float3& cube_normal, thread const float2& uv, thread const float4& custom_fog, sampler SAMPLER_LINEAR_CLAMP, constant SkySceneData& sky_scene_data, constant DirectionalLights& directional_lights, constant Params& params, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise, thread float4& gl_FragCoord, thread float4& frag_color)
{
    frag_color.x = color.x;
    frag_color.y = color.y;
    frag_color.z = color.z;
    frag_color.w = alpha;
    float4 _20838 = frag_color;
    float3 _20843 = _20838.xyz * params.brightness_multiplier;
    frag_color.x = _20843.x;
    frag_color.y = _20843.y;
    frag_color.z = _20843.z;
    if (sky_scene_data.fog_enabled != 0u)
    {
        float3 param = cube_normal;
        float3 param_1 = frag_color.xyz;
        float4 fog = fog_process(param, param_1, sky_scene_data, directional_lights);
        float4 _20862 = frag_color;
        float3 _20872 = mix(_20862.xyz, fog.xyz, float3(fog.w * sky_scene_data.fog_sky_affect));
        frag_color.x = _20872.x;
        frag_color.y = _20872.y;
        frag_color.z = _20872.z;
    }
    if (sky_scene_data.volumetric_fog_enabled != 0u)
    {
        float2 param_2 = uv;
        float4 fog_1 = volumetric_fog_process(param_2, SAMPLER_LINEAR_CLAMP, sky_scene_data, volumetric_fog_texture, volumetric_fog_noise, gl_FragCoord);
        if (sky_scene_data.fog_use_legacy_blending != 0u)
        {
            float4 _20893 = frag_color;
            float3 _20904 = mix(_20893.xyz, fog_1.xyz, float3((1.0 - fog_1.w) * sky_scene_data.volumetric_fog_sky_affect));
            frag_color.x = _20904.x;
            frag_color.y = _20904.y;
            frag_color.z = _20904.z;
        }
        else
        {
            float _20915 = fog_1.w;
            float4 _20917 = fog_1;
            float3 _20919 = (frag_color.xyz * _20915) + _20917.xyz;
            fog_1.x = _20919.x;
            fog_1.y = _20919.y;
            fog_1.z = _20919.z;
            float4 _20926 = frag_color;
            float3 _20933 = mix(_20926.xyz, fog_1.xyz, float3(sky_scene_data.volumetric_fog_sky_affect));
            frag_color.x = _20933.x;
            frag_color.y = _20933.y;
            frag_color.z = _20933.z;
        }
    }
    if (custom_fog.w > 0.0)
    {
        float4 _20945 = frag_color;
        float3 _20952 = mix(_20945.xyz, custom_fog.xyz, float3(custom_fog.w));
        frag_color.x = _20952.x;
        frag_color.y = _20952.y;
        frag_color.z = _20952.z;
    }
    float4 _20959 = frag_color;
    float3 _20963 = _20959.xyz * params.luminance_multiplier;
    frag_color.x = _20963.x;
    frag_color.y = _20963.y;
    frag_color.z = _20963.z;
    if (true)
    {
        frag_color.w = 0.0;
    }
    if (params.float_color_dither != 0u)
    {
        float2 param_3 = gl_FragCoord.xy;
        float3 param_4 = frag_color.xyz;
        float3 param_5 = float_color_dither_noise(param_3);
        float3 _20987 = float_color_dither(param_4, param_5);
        frag_color.x = _20987.x;
        frag_color.y = _20987.y;
        frag_color.z = _20987.z;
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float2 uv = (in.uv_interp * 0.5) + float2(0.5);
    float3 cube_normal;
    cube_normal.z = -1.0;
    cube_normal.x = (in.uv_interp.x + params.projection.x) / params.projection.y;
    cube_normal.y = (in.uv_interp.y + params.projection.z) / params.projection.w;
    cube_normal = float3x3(params.orientation[0], params.orientation[1], params.orientation[2]) * cube_normal;
    cube_normal = fast::normalize(cube_normal);
    float param = cube_normal.x;
    float param_1 = -cube_normal.z;
    float param_2 = cube_normal.y;
    float2 panorama_coords = float2(atan2_approx(param, param_1), acos_approx(param_2));
    if (panorama_coords.x < 0.0)
    {
        panorama_coords.x += 6.283185482025146484375;
    }
    panorama_coords /= float2(6.283185482025146484375, 3.1415927410125732421875);
    float3 color = float3(0.0);
    float alpha = 1.0;
    float reprojection_depth = 0.0;
    float4 half_res_color = float4(1.0);
    float4 quarter_res_color = float4(1.0);
    float4 custom_fog = float4(0.0);
    if (any(params.half_res_jitter != float2(0.0)))
    {
        float2 param_3 = uv + params.half_res_jitter;
        int2 param_4 = int2(spvDescriptorSet2.half_res.get_width(), spvDescriptorSet2.half_res.get_height());
        half_res_color = sky_resolve_sample(param_3, param_4, spvDescriptorSet2.half_res, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP);
    }
    else
    {
        half_res_color = spvDescriptorSet2.half_res.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    }
    quarter_res_color = spvDescriptorSet2.quarter_res.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uv, level(0.0));
    float _21101;
    if (params.brightness_multiplier > 0.0)
    {
        _21101 = 1.0 / params.brightness_multiplier;
    }
    else
    {
        _21101 = 0.0;
    }
    float inv_brightness = _21101;
    float4 _21113 = half_res_color;
    float3 _21115 = _21113.xyz * (inv_brightness / params.res_luminance_multiplier);
    half_res_color.x = _21115.x;
    half_res_color.y = _21115.y;
    half_res_color.z = _21115.z;
    float4 _21126 = quarter_res_color;
    float3 _21128 = _21126.xyz * (inv_brightness / params.res_luminance_multiplier);
    quarter_res_color.x = _21128.x;
    quarter_res_color.y = _21128.y;
    quarter_res_color.z = _21128.z;
    float3 param_5;
    float3 param_6;
    float3 param_7;
    float3 param_8;
    float param_9;
    m_atmo_lights(param_5, param_6, param_7, param_8, param_9, (*spvDescriptorSet1.material), (*spvDescriptorSet0.directional_lights));
    float3 m_l0 = param_5;
    float3 m_e0 = param_6;
    float3 m_l1 = param_7;
    float3 m_e1 = param_8;
    float m_size0 = param_9;
    float m_cam_h = fast::max(params.position[1u], 1.0);
    float m_r_cam = (*spvDescriptorSet1.material).m_atmo_radii.x + m_cam_h;
    float m_atmo_pixel_angle = fast::max(length(dfdx(cube_normal)), length(dfdy(cube_normal)));
    if (false)
    {
        color = float3(0.0);
        alpha = 0.0;
    }
    else
    {
        if (false)
        {
            float3 m_eye = cube_normal;
            if (false)
            {
                float2 param_10 = gl_FragCoord.xy / float2(1.0);
                float param_11 = m_cam_h;
                float param_12 = 0.0;
                m_eye = m_atmo_view_table_dir(param_10, param_11, param_12, (*spvDescriptorSet1.material));
                m_atmo_pixel_angle = 6.283185482025146484375;
            }
            float3 m_air;
            float3 m_t_view;
            if (((*spvDescriptorSet1.material).m_atmo_view_lut_info.x > 0.5) && true)
            {
                float param_13 = m_cam_h;
                float3 param_14 = m_eye;
                float3 param_15 = m_l0;
                float3 param_16 = m_e0;
                float3 param_17 = m_l1;
                float3 param_18 = m_e1;
                float param_19 = 999999995904.0;
                int param_20 = (*spvDescriptorSet1.material).m_atmo_steps;
                float param_21 = 0.300000011920928955078125;
                int param_22 = (*spvDescriptorSet1.material).m_atmo_cloud_shadow_steps;
                float2 param_23 = float2(params.position[0], params.position[2]);
                float param_24 = (*spvDescriptorSet1.material).m_atmo_aerosol.w;
                float param_25 = m_atmo_pixel_angle;
                int param_26 = 1;
                float3 param_27;
                bool param_28;
                float4 _21226 = m_atmo_scatter_part(param_13, param_14, param_15, param_16, param_17, param_18, param_19, param_20, param_21, param_22, param_23, param_24, param_25, param_26, param_27, param_28, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_atmo_cloud_shadow_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.m_atmo_multiscatter_lut, spvDescriptorSet1.m_atmo_sky_irradiance_lut);
                m_t_view = param_27;
                bool m_far_part = param_28;
                m_air = _21226.xyz;
                if (m_far_part)
                {
                    float3 param_29 = m_eye;
                    float param_30 = m_cam_h;
                    float2 m_uv = m_atmo_view_lut_uv(param_29, param_30, (*spvDescriptorSet1.material));
                    m_air += ((m_t_view * spvDescriptorSet1.m_atmo_view_lut.sample(spvDescriptorSet0.SAMPLER_LINEAR_REPEAT, float2(m_uv.x, m_uv.y * 0.4980544745922088623046875), level(0.0)).xyz) * (*spvDescriptorSet1.material).m_atmo_view_lut_info.y);
                    m_t_view *= spvDescriptorSet1.m_atmo_view_lut.sample(spvDescriptorSet0.SAMPLER_LINEAR_REPEAT, float2(m_uv.x, ((m_uv.y * 128.0) + 128.0) / 257.0), level(0.0)).xyz;
                }
            }
            else
            {
                int _21276;
                if (false)
                {
                    _21276 = (*spvDescriptorSet1.material).m_atmo_radiance_steps;
                }
                else
                {
                    _21276 = (*spvDescriptorSet1.material).m_atmo_steps;
                }
                int _21284;
                if (false)
                {
                    int _21290;
                    if ((*spvDescriptorSet1.material).m_atmo_cloud_shadow_size > 0.0)
                    {
                        _21290 = (*spvDescriptorSet1.material).m_atmo_radiance_shadow_steps;
                    }
                    else
                    {
                        _21290 = 0;
                    }
                    _21284 = _21290;
                }
                else
                {
                    _21284 = (*spvDescriptorSet1.material).m_atmo_cloud_shadow_steps;
                }
                float _21300;
                if (false)
                {
                    _21300 = 0.0;
                }
                else
                {
                    _21300 = (*spvDescriptorSet1.material).m_atmo_aerosol.w;
                }
                float param_31 = m_cam_h;
                float3 param_32 = m_eye;
                float3 param_33 = m_l0;
                float3 param_34 = m_e0;
                float3 param_35 = m_l1;
                float3 param_36 = m_e1;
                float param_37 = 999999995904.0;
                int param_38 = _21276;
                float param_39 = 0.300000011920928955078125;
                int param_40 = _21284;
                float2 param_41 = float2(params.position[0], params.position[2]);
                float param_42 = _21300;
                float param_43 = m_atmo_pixel_angle;
                float3 param_44;
                float4 _21333 = m_atmo_scatter(param_31, param_32, param_33, param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_atmo_cloud_shadow_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.m_atmo_multiscatter_lut, spvDescriptorSet1.m_atmo_sky_irradiance_lut);
                m_t_view = param_44;
                m_air = _21333.xyz;
            }
            bool _21338 = (*spvDescriptorSet1.material).m_atmo_far_water > 0.0;
            bool _21347;
            if (_21338)
            {
                float param_45 = m_r_cam;
                float param_46 = m_eye.y;
                _21347 = m_atmo_hits_ground(param_45, param_46, (*spvDescriptorSet1.material));
            }
            else
            {
                _21347 = _21338;
            }
            if (_21347)
            {
                float param_47 = m_r_cam;
                float param_48 = m_eye.y;
                float param_49 = (*spvDescriptorSet1.material).m_atmo_radii.x;
                bool param_50 = false;
                float m_t_hit = m_atmo_ray_sphere(param_47, param_48, param_49, param_50);
                float3 m_up_hit = fast::normalize(float3(0.0, m_r_cam, 0.0) + (m_eye * m_t_hit));
                float m_c = fast::clamp(-dot(m_eye, m_up_hit), 0.0, 1.0);
                float2 _21381;
                if (length(m_eye.xz) > 9.9999997473787516355514526367188e-06)
                {
                    _21381 = fast::normalize(m_eye.xz);
                }
                else
                {
                    _21381 = float2(1.0, 0.0);
                }
                float2 m_hz = _21381;
                float3 m_rm = float3(m_hz.x * sqrt(1.0 - (m_c * m_c)), m_c, m_hz.y * sqrt(1.0 - (m_c * m_c)));
                float param_51 = 1.0;
                float3 param_52 = m_rm;
                float3 param_53 = m_l0;
                float3 param_54 = m_e0;
                float3 param_55 = m_l1;
                float3 param_56 = m_e1;
                float param_57 = 999999995904.0;
                int param_58 = 8;
                float param_59 = 0.5;
                int param_60 = 0;
                float2 param_61 = float2(params.position[0], params.position[2]);
                float param_62 = 0.0;
                float param_63 = 0.0;
                float3 param_64;
                float4 _21433 = m_atmo_scatter(param_51, param_52, param_53, param_54, param_55, param_56, param_57, param_58, param_59, param_60, param_61, param_62, param_63, param_64, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_atmo_cloud_shadow_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.m_atmo_multiscatter_lut, spvDescriptorSet1.m_atmo_sky_irradiance_lut);
                float3 m_t_m = param_64;
                float3 m_mirrored = _21433.xyz;
                float m_fresnel = 0.0199999995529651641845703125 + (0.980000019073486328125 * powr(1.0 - m_c, 5.0));
                m_air += (((m_t_view * (*spvDescriptorSet1.material).m_atmo_far_water) * m_fresnel) * m_mirrored);
            }
            bool _21459 = ((*spvDescriptorSet1.material).m_airglow_enabled != 0u) && ((*spvDescriptorSet1.material).m_atmo_driven != 0u);
            bool _21465;
            if (_21459)
            {
                _21465 = (*spvDescriptorSet1.material).m_star_energy_per_lux > 0.0;
            }
            else
            {
                _21465 = _21459;
            }
            bool _21475;
            if (_21465)
            {
                float param_65 = m_r_cam;
                float param_66 = m_eye.y;
                _21475 = !m_atmo_hits_ground(param_65, param_66, (*spvDescriptorSet1.material));
            }
            else
            {
                _21475 = _21465;
            }
            if (_21475)
            {
                float m_s = (*spvDescriptorSet1.material).m_atmo_radii.x / ((*spvDescriptorSet1.material).m_atmo_radii.x + 90000.0);
                float m_sin_z2 = 1.0 - (m_eye.y * m_eye.y);
                float m_van_rhijn = rsqrt(fast::max(1.0 - ((m_s * m_s) * m_sin_z2), 9.9999997473787516355514526367188e-05));
                float3 m_tint = float3(0.60000002384185791015625, 1.14999997615814208984375, 0.75);
                m_air += ((m_t_view * m_tint) * (((*spvDescriptorSet1.material).m_airglow_luminance * (*spvDescriptorSet1.material).m_star_energy_per_lux) * m_van_rhijn));
            }
            bool _21520 = (*spvDescriptorSet1.material).m_atmo_driven != 0u;
            bool _21526;
            if (_21520)
            {
                _21526 = (*spvDescriptorSet1.material).m_star_energy_per_lux > 0.0;
            }
            else
            {
                _21526 = _21520;
            }
            bool _21532;
            if (_21526)
            {
                _21532 = (*spvDescriptorSet1.material).m_milky_way_luminance > 0.0;
            }
            else
            {
                _21532 = _21526;
            }
            bool _21533 = _21532 && true;
            bool _21543;
            if (_21533)
            {
                float param_67 = m_r_cam;
                float param_68 = m_eye.y;
                _21543 = !m_atmo_hits_ground(param_67, param_68, (*spvDescriptorSet1.material));
            }
            else
            {
                _21543 = _21533;
            }
            if (_21543)
            {
                float3 param_69 = m_eye;
                m_air += (m_t_view * m_milky_way_radiance(param_69, (*spvDescriptorSet1.material), spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_milky_way));
            }
            float3 param_70 = float3(params.position);
            float3 param_71 = m_eye;
            float param_72 = 999999995904.0;
            m_air += m_town_air_glow(param_70, param_71, param_72, (*spvDescriptorSet1.material));
            color = m_air * (*spvDescriptorSet1.material).m_exposure;
            alpha = 1.0;
            bool _21571;
            if (false)
            {
                _21571 = gl_FragCoord.y < 1.0;
            }
            else
            {
                _21571 = false;
            }
            if (_21571)
            {
                float3 param_73 = m_l0;
                float3 param_74 = m_e0;
                float3 param_75 = m_l1;
                float3 param_76 = m_e1;
                float2 param_77 = float2(params.position[0], params.position[2]);
                float3 m_top = m_cloud_sky_light(param_73, param_74, param_75, param_76, param_77, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_atmo_cloud_shadow_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.m_atmo_multiscatter_lut, spvDescriptorSet1.m_atmo_sky_irradiance_lut) * (*spvDescriptorSet1.material).m_exposure;
                int m_part = int((gl_FragCoord.x * 3.0) / 1.0);
                float _21599;
                if (m_part == 0)
                {
                    _21599 = m_top.x;
                }
                else
                {
                    float _21607;
                    if (m_part == 1)
                    {
                        _21607 = m_top.y;
                    }
                    else
                    {
                        _21607 = m_top.z;
                    }
                    _21599 = _21607;
                }
                alpha = _21599;
            }
        }
        else
        {
            if (false)
            {
                float4 m_air_1 = float4(quarter_res_color.xyz, 1.0);
                if (false)
                {
                    float3 param_78 = cube_normal;
                    float param_79 = m_cam_h;
                    float param_80 = 0.0;
                    float2 param_81 = m_atmo_view_table_uv(param_78, param_79, param_80, (*spvDescriptorSet1.material));
                    float3 _21637 = sky_quarter_res_table(param_81).xyz;
                    m_air_1.x = _21637.x;
                    m_air_1.y = _21637.y;
                    m_air_1.z = _21637.z;
                }
                float m_r_c = (*spvDescriptorSet1.material).m_atmo_radii.x + (*spvDescriptorSet1.material).m_cloud_base_height;
                float param_82 = m_r_c;
                float param_83 = m_l0.y;
                float3 m_sun_radiance = (m_e0 * m_atmo_light_transmittance(param_82, param_83, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance)) * (*spvDescriptorSet1.material).m_cloud_brightness;
                float3 m_ambient_top;
                if (false)
                {
                    float m_row = 0.5;
                    float2 param_84 = float2(0.16666667163372039794921875, m_row);
                    float2 param_85 = float2(0.5, m_row);
                    float2 param_86 = float2(0.833333313465118408203125, m_row);
                    m_ambient_top = float3(sky_quarter_res_table(param_84).w, sky_quarter_res_table(param_85).w, sky_quarter_res_table(param_86).w) * ((*spvDescriptorSet1.material).m_cloud_brightness / fast::max((*spvDescriptorSet1.material).m_exposure, 0.0));
                }
                else
                {
                    if ((*spvDescriptorSet1.material).m_atmo_view_lut_info.x > 0.5)
                    {
                        m_ambient_top = (spvDescriptorSet1.m_atmo_view_lut.read(uint2(int2(0, 256)), 0).xyz * (*spvDescriptorSet1.material).m_atmo_view_lut_info.y) * (*spvDescriptorSet1.material).m_cloud_brightness;
                    }
                    else
                    {
                        float3 param_87 = m_l0;
                        float3 param_88 = m_e0;
                        float3 param_89 = m_l1;
                        float3 param_90 = m_e1;
                        float2 param_91 = float2(params.position[0], params.position[2]);
                        m_ambient_top = m_cloud_sky_light(param_87, param_88, param_89, param_90, param_91, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_atmo_cloud_shadow_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.m_atmo_multiscatter_lut, spvDescriptorSet1.m_atmo_sky_irradiance_lut) * (*spvDescriptorSet1.material).m_cloud_brightness;
                    }
                }
                if (((*spvDescriptorSet1.material).m_airglow_enabled != 0u) && ((*spvDescriptorSet1.material).m_atmo_driven != 0u))
                {
                    m_ambient_top += (float3(0.60000002384185791015625, 1.14999997615814208984375, 0.75) * (((2.0 * (*spvDescriptorSet1.material).m_airglow_luminance) * (*spvDescriptorSet1.material).m_star_energy_per_lux) * (*spvDescriptorSet1.material).m_cloud_brightness));
                }
                float3 m_ambient_bottom = (m_ambient_top * 0.5) + (((((*spvDescriptorSet1.material).m_ground_color.xyz * m_sun_radiance) * fast::max(m_l0.y, 0.0)) * (1.0 - (0.699999988079071044921875 * (*spvDescriptorSet1.material).m_cloud_cover))) / float3(3.1415927410125732421875));
                float _21770;
                if (false)
                {
                    _21770 = 0.5;
                }
                else
                {
                    float2 param_92 = gl_FragCoord.xy;
                    float param_93 = 0.0;
                    _21770 = m_march_jitter(param_92, param_93);
                }
                float m_jitter = _21770;
                float _21780;
                if (false)
                {
                    _21780 = 0.5;
                }
                else
                {
                    float2 param_94 = gl_FragCoord.xy;
                    uint param_95 = (*spvDescriptorSet0.sky_scene_data).frame_number;
                    _21780 = m_march_jitter_revisit(param_94, param_95, (*spvDescriptorSet0.sky_scene_data));
                }
                m_jitter = _21780;
                float3 m_dir_dx = dfdx(cube_normal);
                float3 m_dir_dy = dfdy(cube_normal);
                float3 m_rd = cube_normal;
                if (true)
                {
                    m_dir_dx /= float3(float((*spvDescriptorSet0.sky_scene_data).reprojection_block));
                    m_dir_dy /= float3(float((*spvDescriptorSet0.sky_scene_data).reprojection_block_height));
                    float m_k = float(((*spvDescriptorSet0.sky_scene_data).frame_number / (*spvDescriptorSet0.sky_scene_data).reprojection_period) & 1023u);
                    float2 m_sub = fract(float2(0.5) + (float2(0.75487768650054931640625, 0.56984031200408935546875) * m_k)) - float2(0.5);
                    m_rd = fast::normalize((cube_normal + (m_dir_dx * m_sub.x)) + (m_dir_dy * m_sub.y));
                }
                float m_pixel_angle = fast::max(length(m_dir_dx), length(m_dir_dy));
                float4 m_clouds = float4(0.0, 0.0, 0.0, 1.0);
                float m_cloud_depth = 0.0;
                int m_seg = 0;
                int m_segs = 1;
                bool m_seg_last = m_seg == (m_segs - 1);
                bool _21861 = m_segs > 1;
                bool _21867;
                if (_21861)
                {
                    _21867 = (*spvDescriptorSet1.material).m_cloud_segment_split == 1;
                }
                else
                {
                    _21867 = _21861;
                }
                bool m_share_only = _21867 && (!m_seg_last);
                float3 param_96 = m_rd;
                int param_97 = m_segs;
                float2 param_98;
                float4 param_99;
                float param_100;
                m_far_panorama_read(param_96, param_97, param_98, param_99, param_100, (*spvDescriptorSet0.sky_scene_data), spvDescriptorSet2.far_panorama_color, spvDescriptorSet0.SAMPLER_LINEAR_REPEAT, spvDescriptorSet2.far_panorama_depth, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), params);
                float2 m_cu_range = param_98;
                float4 m_far_c = param_99;
                float m_far_d = param_100;
                if (false)
                {
                    bool _21889 = dot(m_e0, float3(1.0)) > 0.0;
                    bool _21896;
                    if (!_21889)
                    {
                        _21896 = (*spvDescriptorSet1.material).m_cloud_light_count > 0;
                    }
                    else
                    {
                        _21896 = _21889;
                    }
                    bool _21903;
                    if (!_21896)
                    {
                        _21903 = (*spvDescriptorSet1.material).m_town_count > 0;
                    }
                    else
                    {
                        _21903 = _21896;
                    }
                    if (_21903)
                    {
                        float3 param_101 = float3(params.position);
                        float3 param_102 = m_rd;
                        float3 param_103 = m_l0;
                        float3 param_104 = m_sun_radiance;
                        float3 param_105 = m_ambient_top;
                        float3 param_106 = m_ambient_bottom;
                        int param_107 = (*spvDescriptorSet1.material).m_cloud_steps;
                        float param_108 = m_jitter;
                        float param_109 = m_pixel_angle;
                        int param_110 = 0;
                        int param_111 = 1;
                        bool param_112 = false;
                        float2 param_113 = float2((*spvDescriptorSet1.material).m_cloud_far_split, 1000000015047466219876688855040.0);
                        float4 param_114 = float4(0.0, 0.0, 0.0, 1.0);
                        float param_115 = 0.0;
                        float param_116;
                        float4 _21936 = m_march_cloud_layers(param_101, param_102, param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114, param_115, param_116, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_cloud_light_grid, spvDescriptorSet1.m_cloud_sky_vis, spvDescriptorSet1.m_cloud_light_grid_prev, spvDescriptorSet1.m_cloud_skip_grid, spvDescriptorSet1.m_cloud_wave_field);
                        m_cloud_depth = param_116;
                        m_clouds = _21936;
                    }
                    float3 param_117 = m_rd;
                    float4 param_118 = m_clouds;
                    float param_119 = m_cloud_depth;
                    float3 param_120;
                    float param_121;
                    float param_122;
                    m_far_panorama_out(param_117, param_118, param_119, param_120, param_121, param_122, (*spvDescriptorSet0.sky_scene_data), spvDescriptorSet2.far_panorama_color, spvDescriptorSet0.SAMPLER_LINEAR_REPEAT, spvDescriptorSet2.far_panorama_depth, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), params);
                    color = param_120;
                    alpha = param_121;
                    reprojection_depth = param_122;
                }
                else
                {
                    if (((*spvDescriptorSet1.material).m_cloud_far_panorama > 1.5) && true)
                    {
                        m_clouds = m_far_c;
                        if ((*spvDescriptorSet1.material).m_cloud_far_panorama > 2.5)
                        {
                            float3 param_123 = float3(params.position);
                            float3 param_124 = m_rd;
                            float3 param_125 = m_l0;
                            float3 param_126 = m_sun_radiance;
                            float3 param_127 = m_ambient_top;
                            float3 param_128 = m_ambient_bottom;
                            int param_129 = (*spvDescriptorSet1.material).m_cloud_steps;
                            float param_130 = m_jitter;
                            float param_131 = m_pixel_angle;
                            int param_132 = 0;
                            int param_133 = 1;
                            bool param_134 = false;
                            float2 param_135 = float2((*spvDescriptorSet1.material).m_cloud_far_split, 1000000015047466219876688855040.0);
                            float4 param_136 = float4(0.0, 0.0, 0.0, 1.0);
                            float param_137 = 0.0;
                            float param_138;
                            float4 _21994 = m_march_cloud_layers(param_123, param_124, param_125, param_126, param_127, param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, param_138, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_cloud_light_grid, spvDescriptorSet1.m_cloud_sky_vis, spvDescriptorSet1.m_cloud_light_grid_prev, spvDescriptorSet1.m_cloud_skip_grid, spvDescriptorSet1.m_cloud_wave_field);
                            m_cloud_depth = param_138;
                            m_clouds = _21994;
                        }
                        color = (m_clouds.xyz * (*spvDescriptorSet1.material).m_exposure) + float3(0.0, 0.0, float(m_clouds.w < 0.0));
                        alpha = 1.0;
                    }
                    else
                    {
                        bool _22010 = dot(m_e0, float3(1.0)) > 0.0;
                        bool _22017;
                        if (!_22010)
                        {
                            _22017 = (*spvDescriptorSet1.material).m_cloud_light_count > 0;
                        }
                        else
                        {
                            _22017 = _22010;
                        }
                        bool _22024;
                        if (!_22017)
                        {
                            _22024 = (*spvDescriptorSet1.material).m_town_count > 0;
                        }
                        else
                        {
                            _22024 = _22017;
                        }
                        if (_22024)
                        {
                            int _22027;
                            if (false)
                            {
                                _22027 = (*spvDescriptorSet1.material).m_cloud_radiance_steps;
                            }
                            else
                            {
                                _22027 = (*spvDescriptorSet1.material).m_cloud_steps;
                            }
                            float3 param_139 = float3(params.position);
                            float3 param_140 = m_rd;
                            float3 param_141 = m_l0;
                            float3 param_142 = m_sun_radiance;
                            float3 param_143 = m_ambient_top;
                            float3 param_144 = m_ambient_bottom;
                            int param_145 = _22027;
                            float param_146 = m_jitter;
                            float param_147 = m_pixel_angle;
                            int param_148 = m_seg;
                            int param_149 = m_segs;
                            float2 param_150 = m_cu_range;
                            float4 param_151 = m_far_c;
                            float param_152 = m_far_d;
                            float param_153;
                            float4 _22065 = m_march_clouds(param_139, param_140, param_141, param_142, param_143, param_144, param_145, param_146, param_147, param_148, param_149, param_150, param_151, param_152, param_153, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_cloud_light_grid, spvDescriptorSet1.m_cloud_sky_vis, spvDescriptorSet1.m_cloud_light_grid_prev, spvDescriptorSet1.m_cloud_skip_grid, spvDescriptorSet1.m_cloud_wave_field, (*spvDescriptorSet0.global_shader_uniforms), spvDescriptorSet1.m_weather_terrain_map, spvDescriptorSet1.m_weather_dust_map);
                            m_cloud_depth = param_153;
                            m_clouds = _22065;
                        }
                        if (m_clouds.w < 0.999000012874603271484375)
                        {
                            int _22073;
                            if (false)
                            {
                                int _22079;
                                if ((*spvDescriptorSet1.material).m_atmo_cloud_shadow_size > 0.0)
                                {
                                    _22079 = (*spvDescriptorSet1.material).m_atmo_radiance_shadow_steps;
                                }
                                else
                                {
                                    _22079 = 0;
                                }
                                _22073 = _22079;
                            }
                            else
                            {
                                _22073 = (*spvDescriptorSet1.material).m_atmo_cloud_shadow_steps;
                            }
                            int m_front_shadow_steps = _22073;
                            float m_front_jitter = 0.5;
                            if (false)
                            {
                                m_front_shadow_steps = min(m_front_shadow_steps, 8);
                                m_front_jitter = m_jitter;
                            }
                            float _22097;
                            if (false)
                            {
                                _22097 = 0.0;
                            }
                            else
                            {
                                _22097 = (*spvDescriptorSet1.material).m_atmo_aerosol.w;
                            }
                            float param_154 = m_cam_h;
                            float3 param_155 = cube_normal;
                            float3 param_156 = m_l0;
                            float3 param_157 = m_e0;
                            float3 param_158 = m_l1;
                            float3 param_159 = m_e1;
                            float param_160 = m_cloud_depth;
                            int param_161 = (*spvDescriptorSet1.material).m_atmo_cloud_air_steps;
                            float param_162 = m_front_jitter;
                            int param_163 = m_front_shadow_steps;
                            float2 param_164 = float2(params.position[0], params.position[2]);
                            float param_165 = _22097;
                            float param_166 = m_atmo_pixel_angle;
                            float3 param_167;
                            float4 _22134 = m_atmo_scatter(param_154, param_155, param_156, param_157, param_158, param_159, param_160, param_161, param_162, param_163, param_164, param_165, param_166, param_167, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance, spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape, spvDescriptorSet1.m_atmo_cloud_shadow_map, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP, spvDescriptorSet1.m_atmo_multiscatter_lut, spvDescriptorSet1.m_atmo_sky_irradiance_lut);
                            float3 m_t_front = param_167;
                            float3 m_front = _22134.xyz;
                            float3 _22138;
                            if (m_share_only)
                            {
                                _22138 = float3(0.0);
                            }
                            else
                            {
                                float3 param_168 = float3(params.position);
                                float3 param_169 = m_rd;
                                float param_170 = m_cloud_depth;
                                _22138 = (m_front + m_town_air_glow(param_168, param_169, param_170, (*spvDescriptorSet1.material))) * (1.0 - m_clouds.w);
                            }
                            float3 _22166;
                            if (m_seg_last)
                            {
                                _22166 = m_air_1.xyz * m_clouds.w;
                            }
                            else
                            {
                                _22166 = float3(0.0);
                            }
                            color = ((_22138 + (m_t_front * m_clouds.xyz)) * (*spvDescriptorSet1.material).m_exposure) + _22166;
                            reprojection_depth = m_share_only ? 0.0 : m_cloud_depth;
                        }
                        else
                        {
                            float3 _22182;
                            if (m_seg_last)
                            {
                                _22182 = m_air_1.xyz;
                            }
                            else
                            {
                                _22182 = float3(0.0);
                            }
                            color = _22182;
                        }
                        float _22190;
                        if (m_share_only)
                        {
                            _22190 = 0.0;
                        }
                        else
                        {
                            _22190 = 1.0 - m_clouds.w;
                        }
                        alpha = _22190;
                        if ((*spvDescriptorSet1.material).m_cloud_debug_cost > 0.5)
                        {
                            color = m_clouds.xyz;
                            alpha = 1.0;
                        }
                    }
                }
            }
            else
            {
                float3 m_disc = float3(0.0);
                float m_c0 = dot(cube_normal, m_l0);
                float m_half_size = (0.5 * m_size0) * (*spvDescriptorSet1.material).m_sun_disk_scale;
                float m_sundisk = smoothstep(cos(m_half_size * 2.0), cos(m_half_size), m_c0);
                bool _22226 = m_sundisk > 0.0;
                bool _22236;
                if (_22226)
                {
                    float param_171 = m_r_cam;
                    float param_172 = cube_normal.y;
                    _22236 = !m_atmo_hits_ground(param_171, param_172, (*spvDescriptorSet1.material));
                }
                else
                {
                    _22236 = _22226;
                }
                if (_22236)
                {
                    float m_omega_sun = 6.283185482025146484375 * (1.0 - cos(0.5 * m_size0));
                    float3 m_smoke_disc = fast::min((*spvDescriptorSet1.material).m_atmo_sun_smoke / float3(fast::max(m_omega_sun, 1.0000000116860974230803549289703e-07)), float3(1.0));
                    float param_173 = m_r_cam;
                    float param_174 = cube_normal.y;
                    float param_175 = m_r_cam;
                    float3 param_176 = cube_normal;
                    m_disc = (((m_e0 * m_atmo_transmittance_to_top(param_173, param_174, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance)) * powr(m_atmo_aerosol_view(param_175, param_176, (*spvDescriptorSet1.material)), 1.0 - (*spvDescriptorSet1.material).m_atmo_aerosol_smoke)) * m_smoke_disc) * m_sundisk;
                }
                bool _22277 = (*spvDescriptorSet1.material).m_atmo_driven != 0u;
                bool _22287;
                if (_22277)
                {
                    float param_177 = m_r_cam;
                    float param_178 = cube_normal.y;
                    _22287 = !m_atmo_hits_ground(param_177, param_178, (*spvDescriptorSet1.material));
                }
                else
                {
                    _22287 = _22277;
                }
                if (_22287)
                {
                    float m_pixel_angle_1 = fast::max(fast::max(length(dfdx(cube_normal)), length(dfdy(cube_normal))), 9.9999997473787516355514526367188e-06);
                    float param_179 = m_r_cam;
                    float param_180 = cube_normal.y;
                    float param_181 = m_r_cam;
                    float3 param_182 = cube_normal;
                    float3 m_t_top = m_atmo_transmittance_to_top(param_179, param_180, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_atmo_transmittance) * m_atmo_aerosol_view(param_181, param_182, (*spvDescriptorSet1.material));
                    float m_cover = 0.0;
                    bool _22316 = (*spvDescriptorSet1.material).m_moon_disc_enabled != 0u;
                    bool _22322;
                    if (_22316)
                    {
                        _22322 = dot(m_e1, float3(1.0)) > 0.0;
                    }
                    else
                    {
                        _22322 = _22316;
                    }
                    if (_22322)
                    {
                        float3 param_183 = cube_normal;
                        float3 param_184 = m_l0;
                        float3 param_185 = m_l1;
                        float3 param_186 = m_e1;
                        float param_187 = m_pixel_angle_1;
                        float param_188;
                        float3 _22336 = m_moon_radiance(param_183, param_184, param_185, param_186, param_187, param_188, (*spvDescriptorSet1.material));
                        m_cover = param_188;
                        m_disc += (_22336 * m_t_top);
                    }
                    bool _22347;
                    if (false)
                    {
                        _22347 = (*spvDescriptorSet1.material).m_star_energy_per_lux > 0.0;
                    }
                    else
                    {
                        _22347 = false;
                    }
                    bool _22353;
                    if (_22347)
                    {
                        _22353 = (*spvDescriptorSet1.material).m_milky_way_luminance > 0.0;
                    }
                    else
                    {
                        _22353 = _22347;
                    }
                    if (_22353)
                    {
                        float3 param_189 = cube_normal;
                        m_disc += (m_milky_way_radiance(param_189, (*spvDescriptorSet1.material), spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_milky_way) * m_t_top);
                    }
                    bool _22366 = (*spvDescriptorSet1.material).m_stars_enabled != 0u;
                    bool _22372;
                    if (_22366)
                    {
                        _22372 = (*spvDescriptorSet1.material).m_star_energy_per_lux > 0.0;
                    }
                    else
                    {
                        _22372 = _22366;
                    }
                    if (_22372 && true)
                    {
                        float3 param_190 = cube_normal;
                        float param_191 = m_pixel_angle_1;
                        m_disc += ((m_star_radiance(param_190, param_191, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_star_cells, spvDescriptorSet1.m_star_data) * (((*spvDescriptorSet1.material).m_star_energy_per_lux * (*spvDescriptorSet1.material).m_star_brightness) * (1.0 - m_cover))) * m_t_top);
                    }
                }
                float3 m_glow = float3(0.0);
                if (((*spvDescriptorSet1.material).m_lightning_count > 0) && true)
                {
                    float3 param_192 = float3(params.position);
                    float3 param_193 = cube_normal;
                    float param_194 = half_res_color.w;
                    m_glow = m_lightning_glow(param_192, param_193, param_194, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, spvDescriptorSet0.SAMPLER_NEAREST_CLAMP, (*spvDescriptorSet1.material), spvDescriptorSet1.m_cloud_cover_map_a, spvDescriptorSet1.m_cloud_cover_map_b, spvDescriptorSet1.m_cloud_lake_field, spvDescriptorSet1.m_cloud_cell_mask, spvDescriptorSet1.m_cloud_cell_table, spvDescriptorSet1.m_cloud_detail, spvDescriptorSet0.SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT, spvDescriptorSet1.m_cloud_shape);
                }
                color = half_res_color.xyz + (((m_disc * (1.0 - half_res_color.w)) + m_glow) * (*spvDescriptorSet1.material).m_exposure);
            }
        }
    }
    if (((((*spvDescriptorSet1.material).m_cloud_debug_cost > 0.5) && true) && true) && true)
    {
        float3 _22435;
        if (uv.y < 0.02999999932944774627685546875)
        {
            _22435 = float3(uv.x);
        }
        else
        {
            _22435 = half_res_color.xyz;
        }
        color = _22435;
    }
    float3 param_195 = color;
    float param_196 = alpha;
    float param_197 = reprojection_depth;
    float3 param_198 = cube_normal;
    float2 param_199 = uv;
    float4 param_200 = custom_fog;
    sky_finish(param_195, param_196, param_197, param_198, param_199, param_200, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sky_scene_data), (*spvDescriptorSet0.directional_lights), params, spvDescriptorSet3.volumetric_fog_texture, spvDescriptorSet0.volumetric_fog_noise, gl_FragCoord, out.frag_color);
    return out;
}

