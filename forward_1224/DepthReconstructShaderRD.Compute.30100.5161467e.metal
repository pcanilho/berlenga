#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 target_size;
    int2 lowres_size;
    float z_near;
    float z_far;
    float history_weight;
    float _pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> lowres_depth [[id(0)]];
    sampler lowres_depthSmplr [[id(1)]];
    texture2d<float> upscaled_color [[id(2)]];
    sampler upscaled_colorSmplr [[id(3)]];
    texture2d<float> velocity_buffer [[id(4)]];
    sampler velocity_bufferSmplr [[id(5)]];
    texture2d<float> history_depth [[id(6)]];
    sampler history_depthSmplr [[id(7)]];
    texture2d<float, access::write> dest_depth [[id(8)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.target_size))
    {
        return;
    }
    float2 texel_size = float2(1.0) / float2(params.target_size);
    float2 uv = (float2(pos) + float2(0.5)) * texel_size;
    float3 center_color = spvDescriptorSet0.upscaled_color.sample(spvDescriptorSet0.upscaled_colorSmplr, uv, level(0.0)).xyz;
    float2 lowres_texel_size = float2(1.0) / float2(params.lowres_size);
    float2 lowres_pos = (uv * float2(params.lowres_size)) - float2(0.5);
    int2 base = int2(floor(lowres_pos));
    float2 frac_part = lowres_pos - float2(base);
    float color_sigma_inv2 = -78.125;
    float spatial_sigma_inv2 = -0.22222222387790679931640625;
    float weight_sum = 0.0;
    float depth_sum = 0.0;
    float closest_depth = 0.0;
    float farthest_depth = 1.0;
    float2 closest_uv = uv;
    for (int dy = -1; dy <= 2; dy++)
    {
        for (int dx = -1; dx <= 2; dx++)
        {
            int2 tap = base + int2(dx, dy);
            float2 sample_uv = (float2(tap) + float2(0.5)) * lowres_texel_size;
            float d = spvDescriptorSet0.lowres_depth.sample(spvDescriptorSet0.lowres_depthSmplr, sample_uv, level(0.0)).x;
            float3 c = spvDescriptorSet0.upscaled_color.sample(spvDescriptorSet0.upscaled_colorSmplr, sample_uv, level(0.0)).xyz;
            float2 dist = float2(float(dx), float(dy)) - frac_part;
            float sw = exp(dot(dist, dist) * spatial_sigma_inv2);
            float3 diff = c - center_color;
            float cw = exp(dot(diff, diff) * color_sigma_inv2);
            float w = sw * cw;
            depth_sum += (d * w);
            weight_sum += w;
            farthest_depth = fast::min(farthest_depth, d);
            if (d > closest_depth)
            {
                closest_depth = d;
                closest_uv = sample_uv;
            }
        }
    }
    float upscaled_depth = depth_sum / fast::max(weight_sum, 9.9999999747524270787835121154785e-07);
    float dilation_bias = 0.300000011920928955078125;
    float current_depth = mix(upscaled_depth, closest_depth, dilation_bias);
    float2 velocity = spvDescriptorSet0.velocity_buffer.sample(spvDescriptorSet0.velocity_bufferSmplr, closest_uv, level(0.0)).xy;
    float2 prev_uv = uv + velocity;
    float history_raw = spvDescriptorSet0.history_depth.sample(spvDescriptorSet0.history_depthSmplr, prev_uv, level(0.0)).x;
    float history = fast::clamp(history_raw, farthest_depth, closest_depth);
    bool _234 = any(prev_uv < float2(0.0));
    bool _242;
    if (!_234)
    {
        _242 = any(prev_uv > float2(1.0));
    }
    else
    {
        _242 = _234;
    }
    bool offscreen = _242;
    float _245;
    if (offscreen)
    {
        _245 = 0.0;
    }
    else
    {
        _245 = params.history_weight;
    }
    float hw = _245;
    float result = mix(current_depth, history, hw);
    spvDescriptorSet0.dest_depth.write(float4(result), uint2(pos));
}

