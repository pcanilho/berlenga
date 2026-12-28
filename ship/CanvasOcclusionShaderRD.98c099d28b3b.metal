#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Constants
{
    float4x4 projection;
    float2x4 modelview;
    float2 direction;
    float z_far;
    uint cull_mode;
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

vertex main0_out main0(main0_in in [[stage_in]], constant Constants& constants [[buffer(0)]])
{
    main0_out out = {};
    float4x4 projection = constants.projection;
    float4x4 modelview = float4x4(float4(constants.modelview[0]), float4(constants.modelview[1]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    float4 vtx = float4(in.vertex0, 1.0) * modelview;
    out.depth = dot(constants.direction, vtx.xy);
    out.gl_Position = projection * vtx;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

