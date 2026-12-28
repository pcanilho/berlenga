#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 reprojection_matrix;
    float2 resolution;
    uint force_derive_from_depth;
    float reference_length;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_velocity [[id(0)]];
    sampler source_velocitySmplr [[id(1)]];
    texture2d<float> source_depth [[id(2)]];
    sampler source_depthSmplr [[id(3)]];
    texture2d<float> reference_velocity [[id(4)]];
    sampler reference_velocitySmplr [[id(5)]];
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
float2 derive_motion_vector(thread const float2& uv, thread const float& depth, thread const float4x4& reprojection_matrix)
{
    float4 previous_pos_ndc = reprojection_matrix * float4((uv * 2.0) - float2(1.0), (depth * 2.0) - 1.0, 1.0);
    return (float2(0.5) + ((previous_pos_ndc.xy / float2(previous_pos_ndc.w)) * 0.5)) - uv;
}

static inline __attribute__((always_inline))
float line_segment(thread const float2& p, thread const float2& a, thread const float2& b, constant Params& params)
{
    float2 aspect = float2(params.resolution.x / params.resolution.y, 1.0);
    float2 ba = (b - a) * aspect;
    float2 pa = (p - a) * aspect;
    float h = fast::clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - (ba * h)) * (params.resolution.y / 2.0);
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    float cell_size = 32.0;
    float circle_radius = 2.0;
    float3 nan_color = float3(1.0, 0.0, 0.0);
    float3 active_color = float3(1.0, 0.800000011920928955078125, 0.100000001490116119384765625);
    float3 inactive_color = float3(0.5);
    float2 pos_pixel = in.uv_interp * params.resolution;
    float2 cell_pos_pixel = (floor(pos_pixel / float2(cell_size)) * cell_size) + float2(cell_size * 0.5);
    float2 cell_pos_uv = cell_pos_pixel / params.resolution;
    float2 cell_pos_velocity = spvDescriptorSet0.source_velocity.sample(spvDescriptorSet0.source_velocitySmplr, cell_pos_uv, level(0.0)).xy;
    bool _160 = params.force_derive_from_depth != 0u;
    bool _170;
    if (!_160)
    {
        _170 = all(cell_pos_velocity <= float2(-1.0));
    }
    else
    {
        _170 = _160;
    }
    bool derive_velocity = _170;
    if (derive_velocity)
    {
        float depth = spvDescriptorSet0.source_depth.sample(spvDescriptorSet0.source_depthSmplr, cell_pos_uv, level(0.0)).x;
        float2 param = cell_pos_uv;
        float param_1 = depth;
        float4x4 param_2 = params.reprojection_matrix;
        cell_pos_velocity = derive_motion_vector(param, param_1, param_2);
    }
    float2 cell_pos_previous_uv = cell_pos_uv + cell_pos_velocity;
    float epsilon = 9.9999999747524270787835121154785e-07;
    float2 cell_pos_delta_uv = cell_pos_uv - cell_pos_previous_uv;
    bool motion_active = length(cell_pos_delta_uv) > epsilon;
    float3 color;
    if (any(isnan(cell_pos_delta_uv)))
    {
        color = nan_color;
    }
    else
    {
        if (motion_active)
        {
            color = active_color;
        }
        else
        {
            color = inactive_color;
        }
    }
    float alpha;
    if (length(cell_pos_pixel - pos_pixel) <= circle_radius)
    {
        alpha = 1.0;
    }
    else
    {
        if (motion_active)
        {
            float2 param_3 = in.uv_interp;
            float2 param_4 = cell_pos_uv;
            float2 param_5 = cell_pos_previous_uv;
            alpha = 1.0 - line_segment(param_3, param_4, param_5, params);
        }
        else
        {
            alpha = 0.0;
        }
    }
    if (derive_velocity)
    {
        color = float3(1.0) - color;
        alpha *= 0.5;
    }
    if (params.reference_length > 0.0)
    {
        float2 reference_delta_uv = spvDescriptorSet0.reference_velocity.sample(spvDescriptorSet0.reference_velocitySmplr, cell_pos_uv, level(0.0)).xy * params.reference_length;
        if (length(reference_delta_uv) > epsilon)
        {
            float2 param_6 = in.uv_interp;
            float2 param_7 = cell_pos_uv;
            float2 param_8 = cell_pos_uv + reference_delta_uv;
            float reference_alpha = fast::clamp(1.0 - (2.0 * line_segment(param_6, param_7, param_8, params)), 0.0, 1.0);
            color = mix(color, float3(0.100000001490116119384765625, 0.800000011920928955078125, 1.0), float3(reference_alpha));
            alpha = fast::max(fast::clamp(alpha, 0.0, 1.0), reference_alpha);
        }
    }
    out.frag_color = float4(color, alpha);
    return out;
}

