#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float2 half_screen_pixel_size;
    float intensity;
    float pad;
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

static inline __attribute__((always_inline))
int3 part_texel(thread int3& p_texel, constant Params& params)
{
    if (params.part_uv_max.x < 1.5)
    {
        int3 _30 = p_texel;
        int2 _40 = min(_30.xy, int2(params.part_uv_max / params.half_screen_pixel_size));
        p_texel.x = _40.x;
        p_texel.y = _40.y;
    }
    return p_texel;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    uint2 base_position = uint2(ssC * int2(2));
    float avg = 0.0;
    float minV = 1.0;
    float maxV = 0.0;
    for (int i = 0; i < 4; i++)
    {
        int3 param = int3(int2(base_position), i);
        int3 _96 = part_texel(param, params);
        float3 value_a = spvDescriptorSet0.source_texture.read(uint2(_96.xy), uint(_96.z), 0).xyz * params.intensity;
        int3 param_1 = int3(int2(base_position), i) + int3(0, 1, 0);
        int3 _116 = part_texel(param_1, params);
        float3 value_b = spvDescriptorSet0.source_texture.read(uint2(_116.xy), uint(_116.z), 0).xyz * params.intensity;
        int3 param_2 = int3(int2(base_position), i) + int3(1, 0, 0);
        int3 _134 = part_texel(param_2, params);
        float3 value_c = spvDescriptorSet0.source_texture.read(uint2(_134.xy), uint(_134.z), 0).xyz * params.intensity;
        int3 param_3 = int3(int2(base_position), i) + int3(1, 1, 0);
        int3 _152 = part_texel(param_3, params);
        float3 value_d = spvDescriptorSet0.source_texture.read(uint2(_152.xy), uint(_152.z), 0).xyz * params.intensity;
        float a = dot(value_a, float3(0.2125000059604644775390625, 0.7153999805450439453125, 0.07209999859333038330078125));
        float b = dot(value_b, float3(0.2125000059604644775390625, 0.7153999805450439453125, 0.07209999859333038330078125));
        float c = dot(value_c, float3(0.2125000059604644775390625, 0.7153999805450439453125, 0.07209999859333038330078125));
        float d = dot(value_d, float3(0.2125000059604644775390625, 0.7153999805450439453125, 0.07209999859333038330078125));
        maxV = fast::max(maxV, fast::max(fast::max(a, b), fast::max(c, d)));
        minV = fast::min(minV, fast::min(fast::min(a, b), fast::min(c, d)));
    }
    float min_max_diff = maxV - minV;
    spvDescriptorSet1.dest_image.write(float4(powr(fast::clamp(min_max_diff * 2.0, 0.0, 1.0), 0.60000002384185791015625)), uint2(ssC));
}

