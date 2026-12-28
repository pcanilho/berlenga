#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::write> current_image [[id(0)]];
};

static inline __attribute__((always_inline))
float3 quantize(thread const float3& c)
{
    return ((round(fast::clamp((c * 0.5) + float3(0.5), float3(0.0), float3(1.0)) * 255.0) * 0.0039215688593685626983642578125) * 2.0) - float3(1.0);
}

static inline __attribute__((always_inline))
float find_minimum_error(thread const float3& normal)
{
    float min_error = 100000.0;
    float t_best = 0.0;
    for (float nstep = 1.5; nstep < 127.5; nstep += 1.0)
    {
        float t = nstep / 127.5;
        float3 vp = normal * t;
        float3 param = vp;
        float3 quantizedp = quantize(param);
        float3 vdiff = (quantizedp - vp) / float3(t);
        float error = fast::max(abs(vdiff.x), fast::max(abs(vdiff.y), abs(vdiff.z)));
        if (error < min_error)
        {
            min_error = error;
            t_best = t;
        }
    }
    return t_best;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    float2 uv = (float2(gl_GlobalInvocationID.xy) * float2(0.0009765625)) + float2(0.00048828125);
    uv.y *= uv.x;
    float3 dir = float3(uv.x, uv.y, 1.0);
    float3 param = dir;
    spvDescriptorSet0.current_image.write(float4(find_minimum_error(param), 1.0, 1.0, 1.0), uint2(int2(gl_GlobalInvocationID.xy)));
}

