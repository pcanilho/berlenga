#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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

struct MaterialUniforms
{
    float4 m_sky_top_color;
    float4 m_sky_horizon_color;
    float m_inv_sky_curve;
    float4 m_ground_bottom_color;
    float4 m_ground_horizon_color;
    float m_inv_ground_curve;
    float m_sun_angle_max;
    float m_inv_sun_curve;
    float m_exposure;
    float4 m_sky_cover_modulate;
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
    texture2d<float> m_sky_cover [[id(1)]];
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
    float _749;
    if (abs(y) > abs(x))
    {
        _749 = 1.57079637050628662109375 - poly;
    }
    else
    {
        _749 = poly;
    }
    float r = _749;
    float _759;
    if (x < 0.0)
    {
        _759 = 3.1415927410125732421875 - r;
    }
    else
    {
        _759 = r;
    }
    r = _759;
    float _769;
    if (y < 0.0)
    {
        _769 = -r;
    }
    else
    {
        _769 = r;
    }
    r = _769;
    return r;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _703;
    if (p_x >= 0.0)
    {
        _703 = res;
    }
    else
    {
        _703 = 3.1415927410125732421875 - res;
    }
    return _703;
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
    int3 _464 = int3(int2(pixel % size.xy), layer);
    float2 xy = p_noise.read(uint2(_464.xy), uint(_464.z), 0).xy;
    int3 _485 = int3(int2((pixel + (size.xy / uint2(2u))) % size.xy), layer);
    float z = p_noise.read(uint2(_485.xy), uint(_485.z), 0).x;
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
float4 volumetric_fog_process(thread const float2& screen_uv, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise, sampler SAMPLER_LINEAR_CLAMP, constant SkySceneData& sky_scene_data, thread float4& gl_FragCoord)
{
    float3 fog_pos = float3(screen_uv, 1.0);
    float3 param = fog_pos;
    uint param_1 = sky_scene_data.volumetric_fog_sampling;
    uint2 param_2 = uint2(gl_FragCoord.xy);
    uint param_3 = sky_scene_data.frame_number;
    return volumetric_fog_sample(volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, param, param_1, param_2, param_3);
}

static inline __attribute__((always_inline))
float3 interleaved_gradient_noise(thread const float2& pos)
{
    float res = (fract(52.98291778564453125 * fract(dot(pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125)))) * 2.0) - 1.0;
    return float3(res, -res, res) / float3(255.0);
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
void sky_finish(thread const float3& color, thread const float& alpha, thread const float& reprojection_depth, thread const float3& cube_normal, thread const float2& uv, thread const float4& custom_fog, texture3d<float> volumetric_fog_texture, texture2d_array<float> volumetric_fog_noise, sampler SAMPLER_LINEAR_CLAMP, constant SkySceneData& sky_scene_data, thread float4& gl_FragCoord, constant DirectionalLights& directional_lights, thread float4& frag_color, constant Params& params)
{
    frag_color.x = color.x;
    frag_color.y = color.y;
    frag_color.z = color.z;
    frag_color.w = alpha;
    float4 _792 = frag_color;
    float3 _802 = _792.xyz * params.brightness_multiplier;
    frag_color.x = _802.x;
    frag_color.y = _802.y;
    frag_color.z = _802.z;
    if (sky_scene_data.fog_enabled != 0u)
    {
        float3 param = cube_normal;
        float3 param_1 = frag_color.xyz;
        float4 fog = fog_process(param, param_1, sky_scene_data, directional_lights);
        float4 _822 = frag_color;
        float3 _833 = mix(_822.xyz, fog.xyz, float3(fog.w * sky_scene_data.fog_sky_affect));
        frag_color.x = _833.x;
        frag_color.y = _833.y;
        frag_color.z = _833.z;
    }
    if (sky_scene_data.volumetric_fog_enabled != 0u)
    {
        float2 param_2 = uv;
        float4 fog_1 = volumetric_fog_process(param_2, volumetric_fog_texture, volumetric_fog_noise, SAMPLER_LINEAR_CLAMP, sky_scene_data, gl_FragCoord);
        if (sky_scene_data.fog_use_legacy_blending != 0u)
        {
            float4 _856 = frag_color;
            float3 _867 = mix(_856.xyz, fog_1.xyz, float3((1.0 - fog_1.w) * sky_scene_data.volumetric_fog_sky_affect));
            frag_color.x = _867.x;
            frag_color.y = _867.y;
            frag_color.z = _867.z;
        }
        else
        {
            float _878 = fog_1.w;
            float4 _880 = fog_1;
            float3 _882 = (frag_color.xyz * _878) + _880.xyz;
            fog_1.x = _882.x;
            fog_1.y = _882.y;
            fog_1.z = _882.z;
            float4 _889 = frag_color;
            float3 _896 = mix(_889.xyz, fog_1.xyz, float3(sky_scene_data.volumetric_fog_sky_affect));
            frag_color.x = _896.x;
            frag_color.y = _896.y;
            frag_color.z = _896.z;
        }
    }
    if (custom_fog.w > 0.0)
    {
        float4 _908 = frag_color;
        float3 _915 = mix(_908.xyz, custom_fog.xyz, float3(custom_fog.w));
        frag_color.x = _915.x;
        frag_color.y = _915.y;
        frag_color.z = _915.z;
    }
    float4 _922 = frag_color;
    float3 _927 = _922.xyz * params.luminance_multiplier;
    frag_color.x = _927.x;
    frag_color.y = _927.y;
    frag_color.z = _927.z;
    if (true)
    {
        frag_color.w = 0.0;
    }
    float2 param_3 = gl_FragCoord.xy;
    float4 _945 = frag_color;
    float3 _947 = _945.xyz + (interleaved_gradient_noise(param_3) * params.luminance_multiplier);
    frag_color.x = _947.x;
    frag_color.y = _947.y;
    frag_color.z = _947.z;
    if (params.float_color_dither != 0u)
    {
        float2 param_4 = gl_FragCoord.xy;
        float3 param_5 = frag_color.xyz;
        float3 param_6 = float_color_dither_noise(param_4);
        float3 _968 = float_color_dither(param_5, param_6);
        frag_color.x = _968.x;
        frag_color.y = _968.y;
        frag_color.z = _968.z;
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
    float _1053;
    if (params.brightness_multiplier > 0.0)
    {
        _1053 = 1.0 / params.brightness_multiplier;
    }
    else
    {
        _1053 = 0.0;
    }
    float inv_brightness = _1053;
    float4 _1065 = half_res_color;
    float3 _1067 = _1065.xyz * (inv_brightness / params.res_luminance_multiplier);
    half_res_color.x = _1067.x;
    half_res_color.y = _1067.y;
    half_res_color.z = _1067.z;
    float4 _1078 = quarter_res_color;
    float3 _1080 = _1078.xyz * (inv_brightness / params.res_luminance_multiplier);
    quarter_res_color.x = _1080.x;
    quarter_res_color.y = _1080.y;
    quarter_res_color.z = _1080.z;
    float m_v_angle = fast::clamp(cube_normal.y, -1.0, 1.0);
    float3 m_sky = mix((*spvDescriptorSet1.material).m_sky_top_color.xyz, (*spvDescriptorSet1.material).m_sky_horizon_color.xyz, float3(fast::clamp(powr(1.0 - m_v_angle, (*spvDescriptorSet1.material).m_inv_sky_curve), 0.0, 1.0)));
    if ((*spvDescriptorSet0.directional_lights).data[0].enabled != 0u)
    {
        float m_sun_angle = dot((*spvDescriptorSet0.directional_lights).data[0].direction_energy.xyz, cube_normal);
        float m_sun_size = cos((*spvDescriptorSet0.directional_lights).data[0].color_size.w);
        if (m_sun_angle > m_sun_size)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[0].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[0].direction_energy.w;
        }
        else
        {
            if (m_sun_angle > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2 = (m_sun_size - m_sun_angle) / (m_sun_size - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[0].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[0].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    if ((*spvDescriptorSet0.directional_lights).data[1].enabled != 0u)
    {
        float m_sun_angle_1 = dot((*spvDescriptorSet0.directional_lights).data[1].direction_energy.xyz, cube_normal);
        float m_sun_size_1 = cos((*spvDescriptorSet0.directional_lights).data[1].color_size.w);
        if (m_sun_angle_1 > m_sun_size_1)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[1].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[1].direction_energy.w;
        }
        else
        {
            if (m_sun_angle_1 > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2_1 = (m_sun_size_1 - m_sun_angle_1) / (m_sun_size_1 - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[1].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[1].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2_1, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    if ((*spvDescriptorSet0.directional_lights).data[2].enabled != 0u)
    {
        float m_sun_angle_2 = dot((*spvDescriptorSet0.directional_lights).data[2].direction_energy.xyz, cube_normal);
        float m_sun_size_2 = cos((*spvDescriptorSet0.directional_lights).data[2].color_size.w);
        if (m_sun_angle_2 > m_sun_size_2)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[2].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[2].direction_energy.w;
        }
        else
        {
            if (m_sun_angle_2 > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2_2 = (m_sun_size_2 - m_sun_angle_2) / (m_sun_size_2 - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[2].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[2].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2_2, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    if ((*spvDescriptorSet0.directional_lights).data[3].enabled != 0u)
    {
        float m_sun_angle_3 = dot((*spvDescriptorSet0.directional_lights).data[3].direction_energy.xyz, cube_normal);
        float m_sun_size_3 = cos((*spvDescriptorSet0.directional_lights).data[3].color_size.w);
        if (m_sun_angle_3 > m_sun_size_3)
        {
            m_sky = (*spvDescriptorSet0.directional_lights).data[3].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[3].direction_energy.w;
        }
        else
        {
            if (m_sun_angle_3 > (*spvDescriptorSet1.material).m_sun_angle_max)
            {
                float m_c2_3 = (m_sun_size_3 - m_sun_angle_3) / (m_sun_size_3 - (*spvDescriptorSet1.material).m_sun_angle_max);
                m_sky = mix(m_sky, (*spvDescriptorSet0.directional_lights).data[3].color_size.xyz * (*spvDescriptorSet0.directional_lights).data[3].direction_energy.w, float3(fast::clamp(powr(1.0 - m_c2_3, (*spvDescriptorSet1.material).m_inv_sun_curve), 0.0, 1.0)));
            }
        }
    }
    float3 m_ground = mix((*spvDescriptorSet1.material).m_ground_bottom_color.xyz, (*spvDescriptorSet1.material).m_ground_horizon_color.xyz, float3(fast::clamp(powr(1.0 + m_v_angle, (*spvDescriptorSet1.material).m_inv_ground_curve), 0.0, 1.0)));
    color = mix(m_ground, m_sky, float3(step(0.0, cube_normal.y))) * (*spvDescriptorSet1.material).m_exposure;
    float3 param_3 = color;
    float param_4 = alpha;
    float param_5 = reprojection_depth;
    float3 param_6 = cube_normal;
    float2 param_7 = uv;
    float4 param_8 = custom_fog;
    sky_finish(param_3, param_4, param_5, param_6, param_7, param_8, spvDescriptorSet3.volumetric_fog_texture, spvDescriptorSet0.volumetric_fog_noise, spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (*spvDescriptorSet0.sky_scene_data), gl_FragCoord, (*spvDescriptorSet0.directional_lights), out.frag_color, params);
    return out;
}

