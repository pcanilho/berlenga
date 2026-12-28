#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float2 half_screen_pixel_size;
    float intensity;
    float power;
    float2 part_uv_max;
    float2 pad2;
};

static inline __attribute__((always_inline))
float2 part_clamp_uv(thread const float2& p_uv, constant Params& params)
{
    float2 _26;
    if (params.part_uv_max.x < 1.5)
    {
        _26 = fast::min(p_uv, params.part_uv_max);
    }
    else
    {
        _26 = p_uv;
    }
    return _26;
}

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> source_importance [[texture(0)]], texture2d<float, access::write> dest_image [[texture(1)]], sampler source_importanceSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    float2 uv = ((float2(ssC) + float2(0.5)) * params.half_screen_pixel_size) * 2.0;
    float center = source_importance.sample(source_importanceSmplr, uv, level(0.0)).x;
    float2 half_pixel = params.half_screen_pixel_size;
    float2 param = uv + float2((-half_pixel.x) * 3.0, -half_pixel.y);
    float4 vals;
    vals.x = source_importance.sample(source_importanceSmplr, part_clamp_uv(param, params), level(0.0)).x;
    float2 param_1 = uv + float2(half_pixel.x, (-half_pixel.y) * 3.0);
    vals.y = source_importance.sample(source_importanceSmplr, part_clamp_uv(param_1, params), level(0.0)).x;
    float2 param_2 = uv + float2(half_pixel.x * 3.0, half_pixel.y);
    vals.z = source_importance.sample(source_importanceSmplr, part_clamp_uv(param_2, params), level(0.0)).x;
    float2 param_3 = uv + float2(-half_pixel.x, half_pixel.y * 3.0);
    vals.w = source_importance.sample(source_importanceSmplr, part_clamp_uv(param_3, params), level(0.0)).x;
    float avg = dot(vals, float4(0.25));
    dest_image.write(float4(avg), uint2(ssC));
}

