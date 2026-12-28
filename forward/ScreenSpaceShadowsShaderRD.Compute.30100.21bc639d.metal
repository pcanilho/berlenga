#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

template<typename T, size_t Num>
struct spvUnsafeArray
{
    T elements[Num ? Num : 1];
    
    thread T& operator [] (size_t pos) thread
    {
        return elements[pos];
    }
    constexpr const thread T& operator [] (size_t pos) const thread
    {
        return elements[pos];
    }
    
    device T& operator [] (size_t pos) device
    {
        return elements[pos];
    }
    constexpr const device T& operator [] (size_t pos) const device
    {
        return elements[pos];
    }
    
    constexpr const constant T& operator [] (size_t pos) const constant
    {
        return elements[pos];
    }
    
    threadgroup T& operator [] (size_t pos) threadgroup
    {
        return elements[pos];
    }
    constexpr const threadgroup T& operator [] (size_t pos) const threadgroup
    {
        return elements[pos];
    }
};

// Implementation of the GLSL sign() function for integer types
template<typename T, typename E = typename enable_if<is_integral<T>::value>::type>
inline T sign(T x)
{
    return select(select(select(x, T(0), x == T(0)), T(1), x > T(0)), T(-1), x < T(0));
}

struct Params
{
    float4 light_coordinate;
    int2 wave_offset;
    int2 depth_size;
    float far_depth;
    float near_depth;
    float surface_thickness;
    float bilinear_threshold;
    float shadow_contrast;
    uint ignore_edge_pixels;
    float orthogonal_depth_scale;
    float thin_thickness;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> depth_texture [[id(0)]];
    texture2d<float, access::write> output_image [[id(1)]];
    texture2d<float> thin_casters [[id(2)]];
};

static inline __attribute__((always_inline))
float read_depth(thread const float2& p_xy, constant Params& params, texture2d<float> depth_texture)
{
    int2 q = int2(floor(p_xy));
    bool _33 = any(q < int2(0));
    bool _49;
    if (!_33)
    {
        _49 = any(q >= params.depth_size);
    }
    else
    {
        _49 = _33;
    }
    if (_49)
    {
        return params.far_depth;
    }
    return depth_texture.read(uint2(q), 0).x;
}

static inline __attribute__((always_inline))
float depth_delta_to(thread const int& p_index, thread const float2& p_solid, thread const float2& p_thin, threadgroup spvUnsafeArray<float, 128>& depth_data)
{
    float depth = depth_data[p_index];
    float2 start_scale = ((as_type<uint>(depth) & 1u) != 0u) ? p_thin : p_solid;
    return abs(start_scale.x - (depth * start_scale.y));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<float, 128> depth_data;
    int3 group_id = int3(gl_WorkGroupID);
    int thread_id = int(gl_LocalInvocationID.x);
    int2 xy = (group_id.yz * int2(64)) + params.wave_offset;
    float2 light_xy = floor(params.light_coordinate.xy) + float2(0.5);
    float2 light_xy_fraction = params.light_coordinate.xy - light_xy;
    bool reverse_direction = params.light_coordinate.w > 0.0;
    int2 sign_xy = sign(xy);
    bool horizontal = abs(xy.x + sign_xy.y) < abs(xy.y - sign_xy.x);
    int _161;
    if (horizontal)
    {
        _161 = sign_xy.y;
    }
    else
    {
        _161 = 0;
    }
    int2 axis;
    axis.x = _161;
    int _170;
    if (horizontal)
    {
        _170 = 0;
    }
    else
    {
        _170 = -sign_xy.x;
    }
    axis.y = _170;
    xy = (axis * int2(group_id.x)) + xy;
    float2 xy_f = float2(xy);
    bool x_axis_major = abs(xy_f.x) > abs(xy_f.y);
    float _199;
    if (x_axis_major)
    {
        _199 = xy_f.x;
    }
    else
    {
        _199 = xy_f.y;
    }
    float major_axis = _199;
    float major_axis_start = abs(major_axis);
    float major_axis_end = abs(major_axis) - 64.0;
    float _218;
    if (x_axis_major)
    {
        _218 = light_xy_fraction.x;
    }
    else
    {
        _218 = light_xy_fraction.y;
    }
    float ma_light_frac = _218;
    float _229;
    if (major_axis > 0.0)
    {
        _229 = -ma_light_frac;
    }
    else
    {
        _229 = ma_light_frac;
    }
    ma_light_frac = _229;
    float2 start_xy = xy_f + light_xy;
    float2 end_xy = mix(params.light_coordinate.xy, start_xy, float2((major_axis_end + ma_light_frac) / (major_axis_start + ma_light_frac)));
    float2 xy_delta = start_xy - end_xy;
    float thread_step = float(thread_id ^ (reverse_direction ? 0 : 63));
    float2 pixel_xy = mix(start_xy, end_xy, float2(thread_step / 64.0));
    float pixel_distance = (major_axis_start - thread_step) + ma_light_frac;
    float direction = -params.light_coordinate.w;
    float z_sign = (params.near_depth > params.far_depth) ? (-1.0) : 1.0;
    float2 write_xy = floor(pixel_xy);
    float _309;
    float2 depths;
    spvUnsafeArray<uint, 2> thin;
    spvUnsafeArray<float, 2> depth_thickness_scale;
    float _373;
    spvUnsafeArray<float, 2> sampling_depth;
    float _413;
    spvUnsafeArray<float, 2> shadowing_depth;
    spvUnsafeArray<float, 2> sample_distance;
    for (int i = 0; i < 2; i++)
    {
        float2 read_xy = floor(pixel_xy);
        if (x_axis_major)
        {
            _309 = pixel_xy.y;
        }
        else
        {
            _309 = pixel_xy.x;
        }
        float minor_axis = _309;
        float bilinear = fract(minor_axis) - 0.5;
        float bias0 = (bilinear > 0.0) ? 1.0 : (-1.0);
        float2 offset_xy = float2(x_axis_major ? 0.0 : bias0, x_axis_major ? bias0 : 0.0);
        float2 param = read_xy;
        depths.x = read_depth(param, params, spvDescriptorSet0.depth_texture);
        float2 param_1 = read_xy + offset_xy;
        depths.y = read_depth(param_1, params, spvDescriptorSet0.depth_texture);
        thin[i] = uint(spvDescriptorSet0.thin_casters.read(uint2(clamp(int2(read_xy), int2(0), params.depth_size - int2(1))), 0).x > 0.5);
        if (params.orthogonal_depth_scale > 0.0)
        {
            _373 = params.orthogonal_depth_scale;
        }
        else
        {
            _373 = abs(params.far_depth - depths.x);
        }
        depth_thickness_scale[i] = _373;
        bool use_point_filter = abs(depths.x - depths.y) > (depth_thickness_scale[i] * params.bilinear_threshold);
        sampling_depth[i] = depths.x;
        if (params.ignore_edge_pixels != 0u)
        {
            _413 = 100000002004087734272.0;
        }
        else
        {
            _413 = depths.x;
        }
        float edge_depth = _413;
        float shadow_depth = depths.x + (abs(depths.x - depths.y) * z_sign);
        shadowing_depth[i] = use_point_filter ? edge_depth : shadow_depth;
        sample_distance[i] = pixel_distance + (float(64 * i) * direction);
        pixel_xy += (xy_delta * direction);
    }
    bool sky = sampling_depth[0] == params.far_depth;
    bool _467 = any(write_xy < float2(0.0));
    bool _477;
    if (!_467)
    {
        _477 = any(write_xy >= float2(params.depth_size));
    }
    else
    {
        _477 = _467;
    }
    bool skip_pixel = _477;
    for (int i_1 = 0; i_1 < 2; i_1++)
    {
        float stored_depth = (shadowing_depth[i_1] - params.light_coordinate.z) / sample_distance[i_1];
        if (i_1 != 0)
        {
            stored_depth = (sample_distance[i_1] > 0.0) ? stored_depth : 10000000000.0;
        }
        stored_depth = as_type<float>((as_type<uint>(stored_depth) & 4294967294u) | thin[i_1]);
        depth_data[(i_1 * 64) + thread_id] = stored_depth;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (skip_pixel)
    {
        return;
    }
    if (sky)
    {
        spvDescriptorSet0.output_image.write(float4(1.0), uint2(int2(write_xy)));
        return;
    }
    float start_depth = sampling_depth[0];
    start_depth = (start_depth - params.light_coordinate.z) / sample_distance[0];
    int sample_index = thread_id + 1;
    float4 shadow_value = float4(1.0);
    float hard_shadow = 1.0;
    float2 depth_scale = (fast::min(float2(sample_distance[0] + direction), float2(1.0) / float2(params.surface_thickness, params.thin_thickness)) * sample_distance[0]) / float2(depth_thickness_scale[0]);
    float2 solid = float2((start_depth * depth_scale.x) - z_sign, depth_scale.x);
    float2 thin_caster = float2((start_depth * depth_scale.y) - z_sign, depth_scale.y);
    for (int i_2 = 0; i_2 < 4; i_2++)
    {
        int param_2 = sample_index + i_2;
        float2 param_3 = solid;
        float2 param_4 = thin_caster;
        float depth_delta = depth_delta_to(param_2, param_3, param_4, depth_data);
        hard_shadow = fast::min(hard_shadow, depth_delta);
    }
    for (int i_3 = 4; i_3 < 52; i_3++)
    {
        int param_5 = sample_index + i_3;
        float2 param_6 = solid;
        float2 param_7 = thin_caster;
        float depth_delta_1 = depth_delta_to(param_5, param_6, param_7, depth_data);
        shadow_value[i_3 & 3] = fast::min(shadow_value[i_3 & 3], depth_delta_1);
    }
    for (int i_4 = 52; i_4 < 60; i_4++)
    {
        int param_8 = sample_index + i_4;
        float2 param_9 = solid;
        float2 param_10 = thin_caster;
        float depth_delta_2 = depth_delta_to(param_8, param_9, param_10, depth_data);
        float fade_out = (float((i_4 + 1) - 52) / 9.0) * 0.75;
        shadow_value[i_4 & 3] = fast::min(shadow_value[i_4 & 3], depth_delta_2 + fade_out);
    }
    shadow_value = fast::clamp((shadow_value * params.shadow_contrast) + float4(1.0 - params.shadow_contrast), float4(0.0), float4(1.0));
    hard_shadow = fast::clamp((hard_shadow * params.shadow_contrast) + (1.0 - params.shadow_contrast), 0.0, 1.0);
    float result = dot(shadow_value, float4(0.25));
    result = fast::min(hard_shadow, result);
    spvDescriptorSet0.output_image.write(float4(result), uint2(int2(write_xy)));
}

