#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Constants
{
    float2x4 modelview;
    float4 rotation;
    float2 direction;
    float z_far;
    uint pad;
    float z_near;
    uint cull_mode;
    float pad3;
    float pad4;
};

struct OccluderTransforms
{
    float2x4 transforms[1];
};

struct spvDescriptorSetBuffer0
{
    const device OccluderTransforms* __restrict occluder_transforms [[id(0)]];
};

struct main0_out
{
    float depth [[user(locn0)]];
    float4 gl_Position [[position]];
};

struct main0_in
{
    float3 vertex0 [[attribute(0)]];
};

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Constants& constants [[buffer(1)]])
{
    main0_out out = {};
    float c = (-(constants.z_far + constants.z_near)) / (constants.z_far - constants.z_near);
    float d = (((-2.0) * constants.z_far) * constants.z_near) / (constants.z_far - constants.z_near);
    float4x4 projection = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(float4(0.0, 0.0, c, -1.0)), float4(float4(0.0, 0.0, d, 0.0)));
    projection = projection * float4x4(float4(float4(constants.rotation.x, 0.0, constants.rotation.y, 0.0)), float4(float4(constants.rotation.z, 0.0, constants.rotation.w, 0.0)), float4(0.0, -1.0, 0.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    float4x4 modelview = float4x4(float4((*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][0].x, (*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][0].y, (*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][0].z, (*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][0].w), float4((*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][1].x, (*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][1].y, (*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][1].z, (*spvDescriptorSet0.occluder_transforms).transforms[constants.pad][1].w), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0)) * float4x4(float4(constants.modelview[0].x, constants.modelview[0].y, constants.modelview[0].z, constants.modelview[0].w), float4(constants.modelview[1].x, constants.modelview[1].y, constants.modelview[1].z, constants.modelview[1].w), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    float4 vtx = float4(in.vertex0, 1.0) * modelview;
    out.depth = dot(constants.direction, vtx.xy);
    out.gl_Position = projection * vtx;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

