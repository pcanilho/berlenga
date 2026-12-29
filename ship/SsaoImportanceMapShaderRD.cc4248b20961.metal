#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Params
{
    float2 half_screen_pixel_size;
    float intensity;
    float power;
    float2 part_uv_max;
    float2 pad2;
};

struct Counter
{
    uint sum;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_importance [[id(0)]];
    sampler source_importanceSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    device Counter* counter [[id(0)]];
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    float2 uv = ((float2(ssC) + float2(0.5)) * params.half_screen_pixel_size) * 2.0;
    float center = spvDescriptorSet0.source_importance.sample(spvDescriptorSet0.source_importanceSmplr, uv, level(0.0)).x;
    float2 half_pixel = params.half_screen_pixel_size;
    float2 param = uv + float2(-half_pixel.x, (-half_pixel.y) * 3.0);
    float4 vals;
    vals.x = spvDescriptorSet0.source_importance.sample(spvDescriptorSet0.source_importanceSmplr, part_clamp_uv(param, params), level(0.0)).x;
    float2 param_1 = uv + float2(half_pixel.x * 3.0, -half_pixel.y);
    vals.y = spvDescriptorSet0.source_importance.sample(spvDescriptorSet0.source_importanceSmplr, part_clamp_uv(param_1, params), level(0.0)).x;
    float2 param_2 = uv + float2(half_pixel.x, half_pixel.y * 3.0);
    vals.z = spvDescriptorSet0.source_importance.sample(spvDescriptorSet0.source_importanceSmplr, part_clamp_uv(param_2, params), level(0.0)).x;
    float2 param_3 = uv + float2((-half_pixel.x) * 3.0, half_pixel.y);
    vals.w = spvDescriptorSet0.source_importance.sample(spvDescriptorSet0.source_importanceSmplr, part_clamp_uv(param_3, params), level(0.0)).x;
    float avg = dot(vals, float4(0.25));
    spvDescriptorSet1.dest_image.write(float4(avg), uint2(ssC));
    uint sum = uint((fast::clamp(avg, 0.0, 1.0) * 255.0) + 0.5);
    if ((spvSMod(ssC.x, 3) + spvSMod(ssC.y, 3)) == 0)
    {
        uint _180 = atomic_fetch_add_explicit((device atomic_uint*)&(*spvDescriptorSet2.counter).sum, sum, memory_order_relaxed);
    }
}

