#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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
    float4 frag_reprojection_depth [[color(1)]];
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
    float _186;
    if (abs(y) > abs(x))
    {
        _186 = 1.57079637050628662109375 - poly;
    }
    else
    {
        _186 = poly;
    }
    float r = _186;
    float _196;
    if (x < 0.0)
    {
        _196 = 3.1415927410125732421875 - r;
    }
    else
    {
        _196 = r;
    }
    r = _196;
    float _206;
    if (y < 0.0)
    {
        _206 = -r;
    }
    else
    {
        _206 = r;
    }
    r = _206;
    return r;
}

static inline __attribute__((always_inline))
float acos_approx(thread const float& p_x)
{
    float x = abs(p_x);
    float res = ((-0.15658299624919891357421875) * x) + 1.57079637050628662109375;
    res *= sqrt(1.0 - x);
    float _139;
    if (p_x >= 0.0)
    {
        _139 = res;
    }
    else
    {
        _139 = 3.1415927410125732421875 - res;
    }
    return _139;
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
void sky_finish(thread const float3& color, thread const float& alpha, thread const float& reprojection_depth, thread const float3& cube_normal, thread const float2& uv, thread const float4& custom_fog, thread float4& frag_color, thread float& frag_reprojection_depth, constant Params& params, thread float4& gl_FragCoord)
{
    frag_color.x = color.x;
    frag_color.y = color.y;
    frag_color.z = color.z;
    frag_color.w = alpha;
    frag_reprojection_depth = reprojection_depth;
    float4 _235 = frag_color;
    float3 _246 = _235.xyz * params.brightness_multiplier;
    frag_color.x = _246.x;
    frag_color.y = _246.y;
    frag_color.z = _246.z;
    if (custom_fog.w > 0.0)
    {
        float4 _258 = frag_color;
        float3 _265 = mix(_258.xyz, custom_fog.xyz, float3(custom_fog.w));
        frag_color.x = _265.x;
        frag_color.y = _265.y;
        frag_color.z = _265.z;
    }
    float4 _272 = frag_color;
    float3 _277 = _272.xyz * params.luminance_multiplier;
    frag_color.x = _277.x;
    frag_color.y = _277.y;
    frag_color.z = _277.z;
    if (false)
    {
        frag_color.w = 0.0;
    }
    float2 param = gl_FragCoord.xy;
    float4 _297 = frag_color;
    float3 _299 = _297.xyz + (interleaved_gradient_noise(param) * params.luminance_multiplier);
    frag_color.x = _299.x;
    frag_color.y = _299.y;
    frag_color.z = _299.z;
    if (params.float_color_dither != 0u)
    {
        float2 param_1 = gl_FragCoord.xy;
        float3 param_2 = frag_color.xyz;
        float3 param_3 = float_color_dither_noise(param_1);
        float3 _321 = float_color_dither(param_2, param_3);
        frag_color.x = _321.x;
        frag_color.y = _321.y;
        frag_color.z = _321.z;
    }
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    float frag_reprojection_depth = {};
    float2 uv = (in.uv_interp * 0.5) + float2(0.5);
    uv = (uv * (*spvDescriptorSet0.sky_scene_data).reproject_uv.xy) + (*spvDescriptorSet0.sky_scene_data).reproject_uv.zw;
    float3 cube_normal;
    cube_normal.z = -1.0;
    cube_normal.x = (in.uv_interp.x + params.projection.x) / params.projection.y;
    cube_normal.y = (in.uv_interp.y + params.projection.z) / params.projection.w;
    if (((*spvDescriptorSet0.sky_scene_data).reproject_tile & 16u) != 0u)
    {
        int2 tq = int2(gl_FragCoord.xy) & int2(3);
        bool _409 = uint(tq.x + (4 * tq.y)) != ((*spvDescriptorSet0.sky_scene_data).reproject_tile & 15u);
        bool _417;
        if (_409)
        {
            _417 = ((*spvDescriptorSet0.sky_scene_data).reproject_tile & 32u) != 0u;
        }
        else
        {
            _417 = _409;
        }
        if (_417)
        {
            float3 pv = float3x3(float3((*spvDescriptorSet0.sky_scene_data).reproject_to_prev[0].xyz), float3((*spvDescriptorSet0.sky_scene_data).reproject_to_prev[1].xyz), float3((*spvDescriptorSet0.sky_scene_data).reproject_to_prev[2].xyz)) * cube_normal;
            if (pv.z < (-9.9999997473787516355514526367188e-06))
            {
                float4 pp = (*spvDescriptorSet0.sky_scene_data).reproject_prev_projection;
                float2 prev_ndc = float2(((pv.x / (-pv.z)) * pp.y) - pp.x, ((pv.y / (-pv.z)) * pp.w) - pp.z);
                if (all(abs(prev_ndc) <= float2(1.0)))
                {
                    discard_fragment();
                }
            }
        }
    }
    if (((*spvDescriptorSet0.sky_scene_data).reproject_tile & 64u) != 0u)
    {
        float2 to_ndc = fwidth(in.uv_interp);
        float2 center = in.uv_interp + ((float2(((int2(gl_FragCoord.xy) >> int2(1)) * int2(2)) + int2(1)) - gl_FragCoord.xy) * to_ndc);
        float3 qv = float3((center.x + params.projection.x) / params.projection.y, (center.y + params.projection.z) / params.projection.w, -1.0);
        float3 pv_1 = float3x3(float3((*spvDescriptorSet0.sky_scene_data).reproject_to_prev[0].xyz), float3((*spvDescriptorSet0.sky_scene_data).reproject_to_prev[1].xyz), float3((*spvDescriptorSet0.sky_scene_data).reproject_to_prev[2].xyz)) * qv;
        if (pv_1.z < (-9.9999997473787516355514526367188e-06))
        {
            float4 pp_1 = (*spvDescriptorSet0.sky_scene_data).reproject_prev_projection;
            float2 prev_ndc_1 = float2(((pv_1.x / (-pv_1.z)) * pp_1.y) - pp_1.x, ((pv_1.y / (-pv_1.z)) * pp_1.w) - pp_1.z);
            if (all(abs(prev_ndc_1) <= (float2(1.0) - (float2(4.0) / (*spvDescriptorSet0.sky_scene_data).hidden_mask_scale))))
            {
                int2 last = int2(spvDescriptorSet2.hidden_mask.get_width(), spvDescriptorSet2.hidden_mask.get_height()) - int2(1);
                int2 block = clamp(int2(((prev_ndc_1 * 0.5) + float2(0.5)) * (*spvDescriptorSet0.sky_scene_data).hidden_mask_scale), int2(0), last);
                float2 mask = spvDescriptorSet2.hidden_mask.read(uint2(block), 0).xy;
                bool _649 = mask.x == 0.0;
                bool _657;
                if (_649)
                {
                    _657 = (mask.y * 255.0) > 192.5;
                }
                else
                {
                    _657 = _649;
                }
                if (_657)
                {
                    discard_fragment();
                }
            }
        }
    }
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
    float _710;
    if (params.brightness_multiplier > 0.0)
    {
        _710 = 1.0 / params.brightness_multiplier;
    }
    else
    {
        _710 = 0.0;
    }
    float inv_brightness = _710;
    float4 _723 = half_res_color;
    float3 _725 = _723.xyz * (inv_brightness / params.res_luminance_multiplier);
    half_res_color.x = _725.x;
    half_res_color.y = _725.y;
    half_res_color.z = _725.z;
    float4 _736 = quarter_res_color;
    float3 _738 = _736.xyz * (inv_brightness / params.res_luminance_multiplier);
    quarter_res_color.x = _738.x;
    quarter_res_color.y = _738.y;
    quarter_res_color.z = _738.z;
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
    sky_finish(param_3, param_4, param_5, param_6, param_7, param_8, out.frag_color, frag_reprojection_depth, params, gl_FragCoord);
    out.frag_reprojection_depth.x = frag_reprojection_depth;
    return out;
}

