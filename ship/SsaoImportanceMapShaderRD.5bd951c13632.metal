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

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> source_texture [[id(0)]];
    sampler source_textureSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    uint2 base_position = uint2(ssC * int2(2));
    float2 base_uv = (float2(base_position) + float2(0.5)) * params.half_screen_pixel_size;
    float minV = 1.0;
    float maxV = 0.0;
    float4 vals;
    for (int i = 0; i < 4; i++)
    {
        if (params.part_uv_max.x < 1.5)
        {
            int2 last = int2(params.part_uv_max / params.half_screen_pixel_size);
            int2 b = int2(base_position);
            int3 _95 = int3(min((b + int2(0, 1)), last), i);
            int3 _108 = int3(min((b + int2(1)), last), i);
            int3 _121 = int3(min((b + int2(1, 0)), last), i);
            int3 _132 = int3(min(b, last), i);
            vals = float4(spvDescriptorSet0.source_texture.read(uint2(_95.xy), uint(_95.z), 0).x, spvDescriptorSet0.source_texture.read(uint2(_108.xy), uint(_108.z), 0).x, spvDescriptorSet0.source_texture.read(uint2(_121.xy), uint(_121.z), 0).x, spvDescriptorSet0.source_texture.read(uint2(_132.xy), uint(_132.z), 0).x);
        }
        else
        {
            float3 _145 = float3(base_uv, float(i));
            vals = spvDescriptorSet0.source_texture.gather(spvDescriptorSet0.source_textureSmplr, _145.xy, uint(rint(_145.z)), int2(0), component::x);
        }
        vals *= params.intensity;
        vals = float4(1.0) - vals;
        vals = powr(fast::clamp(vals, float4(0.0), float4(1.0)), float4(params.power));
        maxV = fast::max(maxV, fast::max(fast::max(vals.x, vals.y), fast::max(vals.z, vals.w)));
        minV = fast::min(minV, fast::min(fast::min(vals.x, vals.y), fast::min(vals.z, vals.w)));
    }
    float min_max_diff = maxV - minV;
    spvDescriptorSet1.dest_image.write(float4(powr(fast::clamp(min_max_diff * 2.0, 0.0, 1.0), 0.800000011920928955078125)), uint2(ssC));
}

