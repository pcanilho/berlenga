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
    texture2d<float> source_color [[id(0)]];
    sampler source_colorSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer3
{
    texture2d<float, access::write> dest_buffer [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.section.zw))
    {
        return;
    }
    float depth = spvDescriptorSet0.source_color.read(uint2((pos + params.section.xy)), 0).x;
    depth = (depth * 2.0) - 1.0;
    depth = ((2.0 * params.camera_z_near) * params.camera_z_far) / ((params.camera_z_far + params.camera_z_near) - (depth * (params.camera_z_far - params.camera_z_near)));
    float4 color = float4(depth / params.camera_z_far);
    if ((params.flags & 32u) != 0u)
    {
        pos.y = (params.section.w - pos.y) - 1;
    }
    spvDescriptorSet3.dest_buffer.write(color, uint2((pos + params.target)));
}

