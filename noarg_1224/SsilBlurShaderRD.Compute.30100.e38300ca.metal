#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float edge_sharpness;
    float pad;
    float2 half_screen_pixel_size;
    float2 part_uv_max;
    float2 pad2;
};

static inline __attribute__((always_inline))
bool part_only(constant Params& params)
{
    return params.part_uv_max.x < 1.5;
}

static inline __attribute__((always_inline))
float2 part_clamp_uv(thread const float2& p_uv, constant Params& params)
{
    float2 _32;
    if (part_only(params))
    {
        _32 = fast::min(p_uv, params.part_uv_max);
    }
    else
    {
        _32 = p_uv;
    }
    return _32;
}

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> source_ssil [[texture(0)]], texture2d<float, access::write> dest_image [[texture(1)]], sampler source_ssilSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    float2 half_pixel = params.half_screen_pixel_size * 0.5;
    float2 uv = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) * params.half_screen_pixel_size;
    float4 center = source_ssil.sample(source_ssilSmplr, uv, level(0.0));
    float2 param = uv + float2((-half_pixel.x) * 3.0, -half_pixel.y);
    float4 value = source_ssil.sample(source_ssilSmplr, part_clamp_uv(param, params), level(0.0)) * 0.20000000298023223876953125;
    float2 param_1 = uv + float2(half_pixel.x, (-half_pixel.y) * 3.0);
    value += (source_ssil.sample(source_ssilSmplr, part_clamp_uv(param_1, params), level(0.0)) * 0.20000000298023223876953125);
    float2 param_2 = uv + float2(-half_pixel.x, half_pixel.y * 3.0);
    value += (source_ssil.sample(source_ssilSmplr, part_clamp_uv(param_2, params), level(0.0)) * 0.20000000298023223876953125);
    float2 param_3 = uv + float2(half_pixel.x * 3.0, half_pixel.y);
    value += (source_ssil.sample(source_ssilSmplr, part_clamp_uv(param_3, params), level(0.0)) * 0.20000000298023223876953125);
    float4 sampled = value + (center * 0.20000000298023223876953125);
    dest_image.write(sampled, uint2(ssC));
}

