#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int4 section;
    int2 target;
    uint flags;
    float luminance_multiplier;
    float glow_strength;
    float glow_bloom;
    float glow_hdr_threshold;
    float glow_hdr_scale;
    float glow_exposure;
    float glow_white;
    float glow_luminance_cap;
    float glow_auto_exposure_scale;
    float camera_z_far;
    float camera_z_near;
    float2 octmap_border_size;
    float4 set_color;
};

kernel void main0(constant Params& params [[buffer(0)]], texture2d<float> source_color [[texture(0)]], texture2d<float, access::write> dest_buffer [[texture(1)]], sampler source_colorSmplr [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.section.zw))
    {
        return;
    }
    float4 color;
    if ((params.flags & 128u) != 0u)
    {
        float2 uv = float2(pos) / float2(params.section.zw);
        if ((params.flags & 32u) != 0u)
        {
            uv.y = 1.0 - uv.y;
        }
        color = source_color.sample(source_colorSmplr, uv, level(0.0));
    }
    else
    {
        color = source_color.read(uint2((pos + params.section.xy)), 0);
        if ((params.flags & 32u) != 0u)
        {
            pos.y = (params.section.w - pos.y) - 1;
        }
    }
    if ((params.flags & 64u) != 0u)
    {
        float _115 = color.x;
        float _117 = color.y;
        float _121 = color.z;
        float3 _124 = float3(fast::max(fast::max(_115, _117), _121));
        color.x = _124.x;
        color.y = _124.y;
        color.z = _124.z;
    }
    if ((params.flags & 256u) != 0u)
    {
        color.w = 1.0;
    }
    if ((params.flags & 512u) != 0u)
    {
        color = select(color, float4(100.0, 100.0, 100.0, 1.0), isinf(color));
        color = select(color, float4(100.0, 100.0, 100.0, 1.0), isnan(color));
    }
    dest_buffer.write(color, uint2((pos + params.target)));
}

