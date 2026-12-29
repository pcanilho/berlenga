#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4x4 reprojection;
    float2 texel_size;
    float2 part_texel_size;
    int2 part_max;
    float depth_separation;
    uint same_camera;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
    texture2d<float> source_motion [[id(2)]];
    sampler source_motionSmplr [[id(3)]];
};

struct main0_out
{
    float4 frag_motion_edge [[color(0)]];
};

static inline __attribute__((always_inline))
float2 camera_motion(thread const float2& p_uv, thread const float& p_depth, constant Params& params)
{
    if (params.same_camera != 0u)
    {
        return float2(0.0);
    }
    float4 previous = params.reprojection * float4(p_uv, p_depth, 1.0);
    return (previous.xy / float2(previous.w)) - p_uv;
}

fragment main0_out main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], float4 gl_FragCoord [[position]])
{
    main0_out out = {};
    int2 pixel = int2(gl_FragCoord.xy);
    float2 uv = gl_FragCoord.xy * params.part_texel_size;
    float2 corner = float2(pixel);
    float2 last = float2(params.part_max);
    float2 far_corner = fast::min(corner + float2(2.0), last);
    float4 a = spvDescriptorSet0.source_depth.gather(spvDescriptorSet0.source_depthSmplr, (corner * params.texel_size), int2(0), component::x);
    float4 b = spvDescriptorSet0.source_depth.gather(spvDescriptorSet0.source_depthSmplr, (float2(far_corner.x, corner.y) * params.texel_size), int2(0), component::x);
    float4 c = spvDescriptorSet0.source_depth.gather(spvDescriptorSet0.source_depthSmplr, (float2(corner.x, far_corner.y) * params.texel_size), int2(0), component::x);
    float4 d = spvDescriptorSet0.source_depth.gather(spvDescriptorSet0.source_depthSmplr, (far_corner * params.texel_size), int2(0), component::x);
    float nearest_center = fast::max(fast::max(a.y, b.x), fast::max(c.z, d.w));
    float a_max = fast::max(fast::max(a.x, a.y), fast::max(a.z, a.w));
    float nearest = fast::max(fast::max(a_max, nearest_center), fast::max(b.w, c.w));
    float edge = 0.0;
    if (nearest_center > 9.9999997473787516355514526367188e-06)
    {
        float b_max = fast::max(fast::max(b.x, b.y), fast::max(b.z, b.w));
        float c_max = fast::max(fast::max(c.x, c.y), fast::max(c.z, c.w));
        float d_max = fast::max(fast::max(d.x, d.y), fast::max(d.z, d.w));
        float4 apart = abs(float4(nearest_center) - float4(a_max, b_max, c_max, d_max)) + float4(1.1899999918796311249025166034698e-07);
        edge = 1.0 - (0.25 * dot(fast::clamp(float4(params.depth_separation * nearest_center) / apart, float4(0.0), float4(1.0)), float4(1.0)));
    }
    float2 param = uv;
    float param_1 = nearest;
    float2 motion = camera_motion(param, param_1, params);
    float moved = 0.0;
    int2 offset = int2(0);
    offset = (a.x == nearest) ? int2(-1, 0) : offset;
    offset = (a.z == nearest) ? int2(0, -1) : offset;
    offset = (a.w == nearest) ? int2(-1) : offset;
    offset = (b.x == nearest) ? int2(1, 0) : offset;
    offset = (b.w == nearest) ? int2(1, -1) : offset;
    offset = (c.z == nearest) ? int2(0, 1) : offset;
    offset = (c.w == nearest) ? int2(-1, 1) : offset;
    offset = (d.w == nearest) ? int2(1) : offset;
    offset = (a.y == nearest) ? int2(0) : offset;
    float2 object_motion = spvDescriptorSet0.source_motion.read(uint2(clamp(pixel + offset, int2(0), params.part_max)), 0).xy;
    if (object_motion.x > (-1.0))
    {
        moved = length(object_motion - motion);
        motion = object_motion;
    }
    out.frag_motion_edge = float4(motion * (-2.0), edge, moved);
    return out;
}

