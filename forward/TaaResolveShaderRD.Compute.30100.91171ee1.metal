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

struct Params
{
    float2 resolution;
    float disocclusion_threshold;
    float variance_dynamic;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> color_buffer [[id(0)]];
    texture2d<float> depth_buffer [[id(1)]];
    sampler depth_bufferSmplr [[id(2)]];
    texture2d<float> velocity_buffer [[id(3)]];
    texture2d<float> last_velocity_buffer [[id(4)]];
    texture2d<float> history_buffer [[id(5)]];
    sampler history_bufferSmplr [[id(6)]];
    texture2d<float, access::write> output_buffer [[id(7)]];
};

constant spvUnsafeArray<int2, 9> _1161 = spvUnsafeArray<int2, 9>({ int2(-1), int2(0, -1), int2(1, -1), int2(-1, 0), int2(0), int2(1, 0), int2(-1, 1), int2(0, 1), int2(1) });

static inline __attribute__((always_inline))
void store_color(thread const uint2& group_thread_id, thread const float3& color, threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10>& tile_color)
{
    tile_color[group_thread_id.x][group_thread_id.y] = color;
}

static inline __attribute__((always_inline))
float get_depth(thread const int2& thread_id, texture2d<float> depth_buffer, sampler depth_bufferSmplr)
{
    return depth_buffer.read(uint2(thread_id), 0).x;
}

static inline __attribute__((always_inline))
void store_depth(thread const uint2& group_thread_id, thread const float& depth, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth)
{
    tile_depth[group_thread_id.x][group_thread_id.y] = depth;
}

static inline __attribute__((always_inline))
void store_color_depth(thread const uint2& group_thread_id, thread int2& thread_id, texture2d<float> depth_buffer, sampler depth_bufferSmplr, threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10>& tile_color, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth, constant Params& params, texture2d<float> color_buffer)
{
    thread_id = clamp(thread_id, int2(0), int2(params.resolution) - int2(1));
    uint2 param = group_thread_id;
    float3 param_1 = color_buffer.read(uint2(thread_id)).xyz;
    store_color(param, param_1, tile_color);
    int2 param_2 = thread_id;
    uint2 param_3 = group_thread_id;
    float param_4 = get_depth(param_2, depth_buffer, depth_bufferSmplr);
    store_depth(param_3, param_4, tile_depth);
}

static inline __attribute__((always_inline))
void populate_group_shared_memory(thread const uint2& group_id, thread const uint& group_index, texture2d<float> depth_buffer, sampler depth_bufferSmplr, threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10>& tile_color, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth, constant Params& params, texture2d<float> color_buffer)
{
    int2 group_top_left = (int2(group_id) * int2(8)) - int2(1);
    if (group_index < 25u)
    {
        int2 group_thread_id_1 = int2(int(group_index % 10u), int(group_index / 10u));
        int2 group_thread_id_2 = int2(int((group_index + 25u) % 10u), int((group_index + 25u) / 10u));
        int2 group_thread_id_3 = int2(int((group_index + 50u) % 10u), int((group_index + 50u) / 10u));
        int2 group_thread_id_4 = int2(int((group_index + 75u) % 10u), int((group_index + 75u) / 10u));
        uint2 param = uint2(group_thread_id_1);
        int2 param_1 = group_top_left + group_thread_id_1;
        store_color_depth(param, param_1, depth_buffer, depth_bufferSmplr, tile_color, tile_depth, params, color_buffer);
        uint2 param_2 = uint2(group_thread_id_2);
        int2 param_3 = group_top_left + group_thread_id_2;
        store_color_depth(param_2, param_3, depth_buffer, depth_bufferSmplr, tile_color, tile_depth, params, color_buffer);
        uint2 param_4 = uint2(group_thread_id_3);
        int2 param_5 = group_top_left + group_thread_id_3;
        store_color_depth(param_4, param_5, depth_buffer, depth_bufferSmplr, tile_color, tile_depth, params, color_buffer);
        uint2 param_6 = uint2(group_thread_id_4);
        int2 param_7 = group_top_left + group_thread_id_4;
        store_color_depth(param_6, param_7, depth_buffer, depth_bufferSmplr, tile_color, tile_depth, params, color_buffer);
    }
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
}

static inline __attribute__((always_inline))
float3 load_color(thread uint2& group_thread_id, threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10>& tile_color)
{
    group_thread_id += uint2(1u);
    return tile_color[group_thread_id.x][group_thread_id.y];
}

static inline __attribute__((always_inline))
float3 sample_catmull_rom_9(texture2d<float> stex, sampler stexSmplr, thread const float2& uv, thread const float2& resolution)
{
    float2 sample_pos = uv * resolution;
    float2 texPos1 = floor(sample_pos - float2(0.5)) + float2(0.5);
    float2 f = sample_pos - texPos1;
    float2 w0 = f * (float2(-0.5) + (f * (float2(1.0) - (f * 0.5))));
    float2 w1 = float2(1.0) + ((f * f) * (float2(-2.5) + (f * 1.5)));
    float2 w2 = f * (float2(0.5) + (f * (float2(2.0) - (f * 1.5))));
    float2 w3 = (f * f) * (float2(-0.5) + (f * 0.5));
    float2 w12 = w1 + w2;
    float2 offset12 = w2 / (w1 + w2);
    float2 texPos0 = texPos1 - float2(1.0);
    float2 texPos3 = texPos1 + float2(2.0);
    float2 texPos12 = texPos1 + offset12;
    texPos0 /= resolution;
    texPos3 /= resolution;
    texPos12 /= resolution;
    float3 result = float3(0.0);
    result += ((stex.sample(stexSmplr, float2(texPos0.x, texPos0.y), level(0.0)).xyz * w0.x) * w0.y);
    result += ((stex.sample(stexSmplr, float2(texPos12.x, texPos0.y), level(0.0)).xyz * w12.x) * w0.y);
    result += ((stex.sample(stexSmplr, float2(texPos3.x, texPos0.y), level(0.0)).xyz * w3.x) * w0.y);
    result += ((stex.sample(stexSmplr, float2(texPos0.x, texPos12.y), level(0.0)).xyz * w0.x) * w12.y);
    result += ((stex.sample(stexSmplr, float2(texPos12.x, texPos12.y), level(0.0)).xyz * w12.x) * w12.y);
    result += ((stex.sample(stexSmplr, float2(texPos3.x, texPos12.y), level(0.0)).xyz * w3.x) * w12.y);
    result += ((stex.sample(stexSmplr, float2(texPos0.x, texPos3.y), level(0.0)).xyz * w0.x) * w3.y);
    result += ((stex.sample(stexSmplr, float2(texPos12.x, texPos3.y), level(0.0)).xyz * w12.x) * w3.y);
    result += ((stex.sample(stexSmplr, float2(texPos3.x, texPos3.y), level(0.0)).xyz * w3.x) * w3.y);
    return fast::max(result, float3(0.0));
}

static inline __attribute__((always_inline))
float load_depth(thread uint2& group_thread_id, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth)
{
    group_thread_id += uint2(1u);
    return tile_depth[group_thread_id.x][group_thread_id.y];
}

static inline __attribute__((always_inline))
void depth_test_min(thread const uint2& pos, thread float& min_depth, thread uint2& min_pos, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth)
{
    uint2 param = pos;
    float _304 = load_depth(param, tile_depth);
    float depth = _304;
    if (depth < min_depth)
    {
        min_depth = depth;
        min_pos = pos;
    }
}

static inline __attribute__((always_inline))
void get_closest_pixel_velocity_3x3(thread const uint2& group_pos, thread const uint2& group_top_left, thread float2& velocity, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth, texture2d<float> velocity_buffer)
{
    float min_depth = 1.0;
    uint2 min_pos = group_pos;
    uint2 param = group_pos + uint2(4294967295u);
    float param_1 = min_depth;
    uint2 param_2 = min_pos;
    depth_test_min(param, param_1, param_2, tile_depth);
    min_depth = param_1;
    min_pos = param_2;
    uint2 param_3 = group_pos + uint2(0u, 4294967295u);
    float param_4 = min_depth;
    uint2 param_5 = min_pos;
    depth_test_min(param_3, param_4, param_5, tile_depth);
    min_depth = param_4;
    min_pos = param_5;
    uint2 param_6 = group_pos + uint2(1u, 4294967295u);
    float param_7 = min_depth;
    uint2 param_8 = min_pos;
    depth_test_min(param_6, param_7, param_8, tile_depth);
    min_depth = param_7;
    min_pos = param_8;
    uint2 param_9 = group_pos + uint2(4294967295u, 0u);
    float param_10 = min_depth;
    uint2 param_11 = min_pos;
    depth_test_min(param_9, param_10, param_11, tile_depth);
    min_depth = param_10;
    min_pos = param_11;
    uint2 param_12 = group_pos + uint2(0u);
    float param_13 = min_depth;
    uint2 param_14 = min_pos;
    depth_test_min(param_12, param_13, param_14, tile_depth);
    min_depth = param_13;
    min_pos = param_14;
    uint2 param_15 = group_pos + uint2(1u, 0u);
    float param_16 = min_depth;
    uint2 param_17 = min_pos;
    depth_test_min(param_15, param_16, param_17, tile_depth);
    min_depth = param_16;
    min_pos = param_17;
    uint2 param_18 = group_pos + uint2(4294967295u, 1u);
    float param_19 = min_depth;
    uint2 param_20 = min_pos;
    depth_test_min(param_18, param_19, param_20, tile_depth);
    min_depth = param_19;
    min_pos = param_20;
    uint2 param_21 = group_pos + uint2(0u, 1u);
    float param_22 = min_depth;
    uint2 param_23 = min_pos;
    depth_test_min(param_21, param_22, param_23, tile_depth);
    min_depth = param_22;
    min_pos = param_23;
    uint2 param_24 = group_pos + uint2(1u);
    float param_25 = min_depth;
    uint2 param_26 = min_pos;
    depth_test_min(param_24, param_25, param_26, tile_depth);
    min_depth = param_25;
    min_pos = param_26;
    velocity = velocity_buffer.read(uint2(int2(group_top_left + min_pos))).xy;
}

static inline __attribute__((always_inline))
float3 clip_aabb(thread const float3& aabb_min, thread const float3& aabb_max, thread const float3& p, thread const float3& q)
{
    float3 r = q - p;
    float3 rmax = aabb_max - p;
    float3 rmin = aabb_min - p;
    if (r.x > (rmax.x + 9.9999999392252902907785028219223e-09))
    {
        r *= (rmax.x / r.x);
    }
    if (r.y > (rmax.y + 9.9999999392252902907785028219223e-09))
    {
        r *= (rmax.y / r.y);
    }
    if (r.z > (rmax.z + 9.9999999392252902907785028219223e-09))
    {
        r *= (rmax.z / r.z);
    }
    if (r.x < (rmin.x - 9.9999999392252902907785028219223e-09))
    {
        r *= (rmin.x / r.x);
    }
    if (r.y < (rmin.y - 9.9999999392252902907785028219223e-09))
    {
        r *= (rmin.y / r.y);
    }
    if (r.z < (rmin.z - 9.9999999392252902907785028219223e-09))
    {
        r *= (rmin.z / r.z);
    }
    return p + r;
}

static inline __attribute__((always_inline))
float3 clip_history_3x3(thread const uint2& group_pos, thread const float3& color_history, thread const float2& velocity_closest, threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10>& tile_color, constant Params& params)
{
    uint2 param = group_pos + uint2(4294967295u);
    float3 _782 = load_color(param, tile_color);
    float3 s1 = _782;
    uint2 param_1 = group_pos + uint2(0u, 4294967295u);
    float3 _787 = load_color(param_1, tile_color);
    float3 s2 = _787;
    uint2 param_2 = group_pos + uint2(1u, 4294967295u);
    float3 _792 = load_color(param_2, tile_color);
    float3 s3 = _792;
    uint2 param_3 = group_pos + uint2(4294967295u, 0u);
    float3 _797 = load_color(param_3, tile_color);
    float3 s4 = _797;
    uint2 param_4 = group_pos + uint2(0u);
    float3 _802 = load_color(param_4, tile_color);
    float3 s5 = _802;
    uint2 param_5 = group_pos + uint2(1u, 0u);
    float3 _807 = load_color(param_5, tile_color);
    float3 s6 = _807;
    uint2 param_6 = group_pos + uint2(4294967295u, 1u);
    float3 _812 = load_color(param_6, tile_color);
    float3 s7 = _812;
    uint2 param_7 = group_pos + uint2(0u, 1u);
    float3 _817 = load_color(param_7, tile_color);
    float3 s8 = _817;
    uint2 param_8 = group_pos + uint2(1u);
    float3 _822 = load_color(param_8, tile_color);
    float3 s9 = _822;
    float3 color_avg = ((((((((s1 + s2) + s3) + s4) + s5) + s6) + s7) + s8) + s9) * 0.111111111938953399658203125;
    float3 color_avg2 = (((((((((s1 * s1) + (s2 * s2)) + (s3 * s3)) + (s4 * s4)) + (s5 * s5)) + (s6 * s6)) + (s7 * s7)) + (s8 * s8)) + (s9 * s9)) * 0.111111111938953399658203125;
    float box_size = mix(0.0, params.variance_dynamic, smoothstep(0.0199999995529651641845703125, 0.0, length(velocity_closest)));
    float3 dev = sqrt(abs(color_avg2 - (color_avg * color_avg))) * box_size;
    float3 color_min = color_avg - dev;
    float3 color_max = color_avg + dev;
    float3 param_9 = color_min;
    float3 param_10 = color_max;
    float3 param_11 = fast::clamp(color_avg, color_min, color_max);
    float3 param_12 = color_history;
    float3 color = clip_aabb(param_9, param_10, param_11, param_12);
    color = fast::clamp(color, float3(9.9999999392252902907785028219223e-09), float3(32767.0));
    return color;
}

static inline __attribute__((always_inline))
float get_factor_disocclusion(thread const float2& uv_reprojected, thread const float2& velocity, constant Params& params, texture2d<float> last_velocity_buffer)
{
    float2 velocity_previous = last_velocity_buffer.read(uint2(int2(uv_reprojected * params.resolution))).xy;
    float2 velocity_texels = velocity * params.resolution;
    float2 prev_velocity_texels = velocity_previous * params.resolution;
    float disocclusion = length(prev_velocity_texels - velocity_texels) - params.disocclusion_threshold;
    return fast::clamp(disocclusion * 0.00999999977648258209228515625, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float3 reinhard(thread const float3& hdr)
{
    return hdr / (hdr + float3(1.0));
}

static inline __attribute__((always_inline))
float luminance(thread const float3& color)
{
    return fast::max(dot(color, float3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625)), 9.9999997473787516355514526367188e-05);
}

static inline __attribute__((always_inline))
float3 reinhard_inverse(thread const float3& sdr)
{
    return sdr / (float3(1.0) - sdr);
}

static inline __attribute__((always_inline))
float3 temporal_antialiasing(thread const uint2& pos_group_top_left, thread const uint2& pos_group, thread const uint2& pos_screen, thread const float2& uv, texture2d<float> tex_history, sampler tex_historySmplr, threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10>& tile_color, threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10>& tile_depth, constant Params& params, texture2d<float> velocity_buffer, texture2d<float> last_velocity_buffer)
{
    float2 velocity = velocity_buffer.read(uint2(int2(pos_screen))).xy;
    float2 uv_reprojected = uv + velocity;
    uint2 param = pos_group;
    float3 _986 = load_color(param, tile_color);
    float3 color_input = _986;
    float2 param_1 = uv_reprojected;
    float2 param_2 = params.resolution;
    float3 color_history = sample_catmull_rom_9(tex_history, tex_historySmplr, param_1, param_2);
    float2 velocity_closest = float2(0.0);
    uint2 param_3 = pos_group;
    uint2 param_4 = pos_group_top_left;
    float2 param_5;
    get_closest_pixel_velocity_3x3(param_3, param_4, param_5, tile_depth, velocity_buffer);
    velocity_closest = param_5;
    uint2 param_6 = pos_group;
    float3 param_7 = color_history;
    float2 param_8 = velocity_closest;
    color_history = clip_history_3x3(param_6, param_7, param_8, tile_color, params);
    float blend_factor = 0.0625;
    bool _1016 = any(uv_reprojected < float2(0.0));
    bool _1024;
    if (!_1016)
    {
        _1024 = any(uv_reprojected > float2(1.0));
    }
    else
    {
        _1024 = _1016;
    }
    float factor_screen = float(_1024);
    float2 param_9 = uv_reprojected;
    float2 param_10 = velocity;
    float factor_disocclusion = get_factor_disocclusion(param_9, param_10, params, last_velocity_buffer);
    blend_factor = fast::clamp((blend_factor + factor_screen) + factor_disocclusion, 0.0, 1.0);
    float3 color_resolved = float3(0.0);
    float3 param_11 = color_history;
    color_history = reinhard(param_11);
    float3 param_12 = color_input;
    color_input = reinhard(param_12);
    float3 param_13 = color_input;
    float lum_color = luminance(param_13);
    float3 param_14 = color_history;
    float lum_history = luminance(param_14);
    float diff = abs(lum_color - lum_history) / fast::max(lum_color, fast::max(lum_history, 1.00100004673004150390625));
    diff = 1.0 - diff;
    diff *= diff;
    blend_factor = mix(0.0, blend_factor, diff);
    color_resolved = mix(color_history, color_input, float3(blend_factor));
    float3 param_15 = color_resolved;
    color_resolved = reinhard_inverse(param_15);
    return color_resolved;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<spvUnsafeArray<float3, 10>, 10> tile_color;
    threadgroup spvUnsafeArray<spvUnsafeArray<float, 10>, 10> tile_depth;
    uint2 param = gl_WorkGroupID.xy;
    uint param_1 = gl_LocalInvocationIndex;
    populate_group_shared_memory(param, param_1, spvDescriptorSet0.depth_buffer, spvDescriptorSet0.depth_bufferSmplr, tile_color, tile_depth, params, spvDescriptorSet0.color_buffer);
    if (any(float2(gl_GlobalInvocationID.xy) >= params.resolution))
    {
        return;
    }
    uint2 pos_group = gl_LocalInvocationID.xy;
    uint2 pos_group_top_left = (gl_WorkGroupID.xy * uint2(8u)) - uint2(1u);
    uint2 pos_screen = gl_GlobalInvocationID.xy;
    float2 uv = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) / params.resolution;
    uint2 param_2 = pos_group_top_left;
    uint2 param_3 = pos_group;
    uint2 param_4 = pos_screen;
    float2 param_5 = uv;
    float3 result = temporal_antialiasing(param_2, param_3, param_4, param_5, spvDescriptorSet0.history_buffer, spvDescriptorSet0.history_bufferSmplr, tile_color, tile_depth, params, spvDescriptorSet0.velocity_buffer, spvDescriptorSet0.last_velocity_buffer);
    spvDescriptorSet0.output_buffer.write(float4(result, 1.0), uint2(int2(gl_GlobalInvocationID.xy)));
}

