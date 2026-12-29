#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 view;
    float4x4 proj;
    float4x4 inv_proj;
    float4 absorption;
    float4 unused_a;
    float4 unused_b;
    float4 light_color;
    float4 misc;
    int4 size;
    int4 frame;
    float4 surface;
    float4 shading;
    float4 emission;
    float4 foam;
    int4 foam_n;
};

struct spvDescriptorSetBuffer0
{
    constant Params* p [[id(0)]];
    texture2d<uint, access::write> depth_img [[id(1)]];
    texture2d<uint, access::write> thick_img [[id(2)]];
    texture2d<uint, access::write> foam_depth_img [[id(3)]];
    texture2d<uint, access::write> foam_img [[id(4)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 px = int2(gl_GlobalInvocationID.xy);
    if (any(px >= (*spvDescriptorSet0.p).size.xy))
    {
        return;
    }
    spvDescriptorSet0.depth_img.write(uint4(2139095040u), uint2(px));
    spvDescriptorSet0.thick_img.write(uint4(0u), uint2(px));
    spvDescriptorSet0.foam_depth_img.write(uint4(2139095040u), uint2(px));
    spvDescriptorSet0.foam_img.write(uint4(0u), uint2(px));
}

