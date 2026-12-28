#pragma clang diagnostic ignored "-Wmissing-prototypes"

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

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer3
{
    texture2d<float, access::write> dest_buffer [[id(0)]];
};

static inline __attribute__((always_inline))
float2 oct_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _70;
    if (n.z >= 0.0)
    {
        _70 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _70 = oct_wrap(param);
    }
    n.x = _70.x;
    n.y = _70.y;
    float3 _85 = n;
    float2 _90 = (_85.xy * 0.5) + float2(0.5);
    n.x = _90.x;
    n.y = _90.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _102 = vec3_to_oct(param);
    float2 uv = _102;
    return (uv * border_size.y) + float2(border_size.x);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.section.zw))
    {
        return;
    }
    float2 uv = float2(pos) / float2(params.section.zw);
    if ((params.flags & 32u) != 0u)
    {
        uv.y = 1.0 - uv.y;
    }
    float phi = (uv.x * 2.0) * 3.1415927410125732421875;
    float theta = uv.y * 3.1415927410125732421875;
    float3 normal;
    normal.x = (sin(phi) * sin(theta)) * (-1.0);
    normal.y = cos(theta);
    normal.z = (cos(phi) * sin(theta)) * (-1.0);
    float3 param = normal;
    float2 param_1 = params.octmap_border_size;
    float3 _212 = float3(vec3_to_oct_with_border(param, param_1), params.camera_z_far);
    float4 color = spvDescriptorSet0.source_color.sample(spvDescriptorSet0.source_colorSmplr, _212.xy, uint(rint(_212.z)), level(0.0));
    spvDescriptorSet3.dest_buffer.write(color * params.luminance_multiplier, uint2((pos + params.target)));
}

