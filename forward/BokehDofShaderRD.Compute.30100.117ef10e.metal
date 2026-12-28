#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct Params
{
    int2 size;
    float z_far;
    float z_near;
    uint orthogonal;
    float blur_size;
    float blur_scale;
    int blur_steps;
    uint blur_near_active;
    float blur_near_begin;
    float blur_near_end;
    uint blur_far_active;
    float blur_far_begin;
    float blur_far_end;
    uint second_pass;
    uint half_size;
    uint use_jitter;
    float jitter_seed;
    uint use_physical_near;
    uint use_physical_far;
    float blur_size_near;
    float blur_size_far;
    float depth_uv_scale_x;
    float depth_uv_scale_y;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::read_write> color_image [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

static inline __attribute__((always_inline))
float get_depth_at_pos(thread float2& uv, constant Params& params, texture2d<float> source_depth, sampler source_depthSmplr)
{
    float2 depth_share = float2(params.depth_uv_scale_x, params.depth_uv_scale_y);
    if (any(depth_share < float2(1.0)))
    {
        uv = fast::min(uv * depth_share, depth_share - (float2(0.5) / float2(int2(source_depth.get_width(), source_depth.get_height()))));
    }
    float depth = (source_depth.sample(source_depthSmplr, uv, level(0.0)).x * 2.0) - 1.0;
    if (params.orthogonal != 0u)
    {
        depth = (-((depth * (params.z_far - params.z_near)) - (params.z_far + params.z_near))) / 2.0;
    }
    else
    {
        depth = ((2.0 * params.z_near) * params.z_far) / ((params.z_far + params.z_near) + (depth * (params.z_far - params.z_near)));
    }
    return depth;
}

static inline __attribute__((always_inline))
float get_blur_size(thread const float& depth, constant Params& params)
{
    bool _122 = params.blur_near_active != 0u;
    bool _130;
    if (_122)
    {
        _130 = depth < params.blur_near_begin;
    }
    else
    {
        _130 = _122;
    }
    if (_130)
    {
        if (params.use_physical_near != 0u)
        {
            float d = abs(params.blur_near_begin - depth);
            return ((-(d / (params.blur_near_begin - d))) * params.blur_size_near) - 0.0;
        }
        else
        {
            return ((-(1.0 - smoothstep(params.blur_near_end, params.blur_near_begin, depth))) * params.blur_size) - 0.0;
        }
    }
    bool _177 = params.blur_far_active != 0u;
    bool _185;
    if (_177)
    {
        _185 = depth > params.blur_far_begin;
    }
    else
    {
        _185 = _177;
    }
    if (_185)
    {
        if (params.use_physical_far != 0u)
        {
            float d_1 = abs(params.blur_far_begin - depth);
            return ((d_1 / (params.blur_far_begin + d_1)) * params.blur_size_far) + 0.0;
        }
        else
        {
            return (smoothstep(params.blur_far_begin, params.blur_far_end, depth) * params.blur_size) + 0.0;
        }
    }
    return 0.0;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos > params.size))
    {
        return;
    }
    float2 pixel_size = float2(1.0) / float2(params.size);
    float2 uv = float2(pos) / float2(params.size);
    uv += (pixel_size * 0.5);
    float2 param = uv;
    float _265 = get_depth_at_pos(param, params, spvDescriptorSet1.source_depth, spvDescriptorSet1.source_depthSmplr);
    float depth = _265;
    float param_1 = depth;
    float size = get_blur_size(param_1, params);
    spvImageFence(spvDescriptorSet0.color_image);
    float4 color = spvDescriptorSet0.color_image.read(uint2(pos));
    color.w = size;
    spvDescriptorSet0.color_image.write(color, uint2(pos));
}

