#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 source_size;
    int2 dest_size;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    texture2d<float, access::write> dest_level [[id(1)]];
};

static inline __attribute__((always_inline))
float fetch(thread int2& p, constant Params& params, texture2d<float> source_depth)
{
    p = min(p, (params.source_size - int2(1)));
    return source_depth.read(uint2(p), 0).x;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 d = int2(gl_GlobalInvocationID.xy);
    if (any(d >= params.dest_size))
    {
        return;
    }
    int2 s = d * int2(2);
    if (any(s >= params.source_size))
    {
        spvDescriptorSet0.dest_level.write(float4(0.0), uint2(d));
        return;
    }
    int2 param = s;
    float _80 = fetch(param, params, spvDescriptorSet0.source_depth);
    int2 param_1 = s + int2(1, 0);
    float _85 = fetch(param_1, params, spvDescriptorSet0.source_depth);
    int2 param_2 = s + int2(0, 1);
    float _91 = fetch(param_2, params, spvDescriptorSet0.source_depth);
    int2 param_3 = s + int2(1);
    float _96 = fetch(param_3, params, spvDescriptorSet0.source_depth);
    float v = fast::min(fast::min(_80, _85), fast::min(_91, _96));
    spvDescriptorSet0.dest_level.write(float4(v), uint2(d));
}

