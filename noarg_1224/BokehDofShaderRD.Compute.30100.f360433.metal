#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 size;
    float z_far;
    float z_near;
    uint orthogonal;
    float blur_size;
    float blur_scale;
    int blur_steps;
    uint blur_near_active;
    float blur_near_begin;
    float blur_near_end;
    uint blur_far_active;
    float blur_far_begin;
    float blur_far_end;
    uint second_pass;
    uint half_size;
    uint use_jitter;
    float jitter_seed;
    uint use_physical_near;
    uint use_physical_far;
    float blur_size_near;
    float blur_size_far;
    float depth_uv_scale_x;
    float depth_uv_scale_y;
};

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float, access::write> bokeh_image [[texture(0)]], texture2d<float> color_texture [[texture(1)]], sampler color_textureSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos > params.size))
    {
        return;
    }
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = float2(pos) / float2(params.size);
    if (params.half_size != 0u)
    {
        pixel_size *= 0.5;
    }
    uv += (pixel_size * 0.5);
    float4 color = color_texture.sample(color_textureSmplr, uv, level(0.0));
    float initial_blur = color.w;
    float accum = 1.0;
    float radius = params.blur_scale;
    for (float ang = 0.0; radius < params.blur_size; ang += 2.3999631404876708984375)
    {
        float2 suv = uv + ((float2(cos(ang), sin(ang)) * pixel_size) * radius);
        float4 sample_color = color_texture.sample(color_textureSmplr, suv, level(0.0));
        float sample_size = abs(sample_color.w);
        if (sample_color.w > initial_blur)
        {
            sample_size = fast::clamp(sample_size, 0.0, abs(initial_blur) * 2.0);
        }
        float m = smoothstep(radius - 0.5, radius + 0.5, sample_size);
        color += mix(color / float4(accum), sample_color, float4(m));
        accum += 1.0;
        radius += (params.blur_scale / radius);
    }
    color /= float4(accum);
    bokeh_image.write(color, uint2(pos));
}

