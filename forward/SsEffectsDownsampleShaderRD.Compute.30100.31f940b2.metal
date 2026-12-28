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
    float2 pixel_size;
    float z_far;
    float z_near;
    uint orthogonal;
    float radius_sq;
    uint2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d_array<float, access::write> dest_image0 [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d_array<float, access::write> dest_image1 [[id(0)]];
    texture2d_array<float, access::write> dest_image2 [[id(1)]];
    texture2d_array<float, access::write> dest_image3 [[id(2)]];
    texture2d_array<float, access::write> dest_image4 [[id(3)]];
};

static inline __attribute__((always_inline))
float4 screen_space_to_view_space_depth(thread const float4& p_depth, constant Params& params)
{
    if (params.orthogonal != 0u)
    {
        float4 depth = (p_depth * 2.0) - float4(1.0);
        return (-((depth * (params.z_far - params.z_near)) - float4(params.z_far + params.z_near))) / float4(2.0);
    }
    float depth_linearize_mul = params.z_near;
    float depth_linearize_add = params.z_far;
    return float4(depth_linearize_mul) / (float4(depth_linearize_add) - p_depth);
}

static inline __attribute__((always_inline))
float mip_smart_average(thread const float4& p_depths, constant Params& params)
{
    float closest = fast::min(fast::min(p_depths.x, p_depths.y), fast::min(p_depths.z, p_depths.w));
    float fallof_sq = (-1.0) / params.radius_sq;
    float4 dists = p_depths - float4(closest);
    float4 weights = fast::clamp(((dists * dists) * fallof_sq) + float4(1.0), float4(0.0), float4(1.0));
    return dot(weights, p_depths) / dot(weights, float4(1.0));
}

static inline __attribute__((always_inline))
void prepare_depths_and_mips(thread float4& p_samples, thread uint2& p_output_coord, thread const uint2& p_gtid, constant Params& params, threadgroup spvUnsafeArray<spvUnsafeArray<spvUnsafeArray<float, 8>, 8>, 4>& depth_buffer, texture2d_array<float, access::write> dest_image0, texture2d_array<float, access::write> dest_image1, texture2d_array<float, access::write> dest_image2, texture2d_array<float, access::write> dest_image3, texture2d_array<float, access::write> dest_image4)
{
    float4 param = p_samples;
    p_samples = screen_space_to_view_space_depth(param, params);
    depth_buffer[0][p_gtid.x][p_gtid.y] = p_samples.w;
    depth_buffer[1][p_gtid.x][p_gtid.y] = p_samples.z;
    depth_buffer[2][p_gtid.x][p_gtid.y] = p_samples.x;
    depth_buffer[3][p_gtid.x][p_gtid.y] = p_samples.y;
    int3 _183 = int3(int(p_output_coord.x), int(p_output_coord.y), 0);
    dest_image0.write(float4(p_samples.w), uint2(_183.xy), uint(_183.z));
    int3 _194 = int3(int(p_output_coord.x), int(p_output_coord.y), 1);
    dest_image0.write(float4(p_samples.z), uint2(_194.xy), uint(_194.z));
    int3 _205 = int3(int(p_output_coord.x), int(p_output_coord.y), 2);
    dest_image0.write(float4(p_samples.x), uint2(_205.xy), uint(_205.z));
    int3 _216 = int3(int(p_output_coord.x), int(p_output_coord.y), 3);
    dest_image0.write(float4(p_samples.y), uint2(_216.xy), uint(_216.z));
    uint depth_array_index = (2u * (p_gtid.y % 2u)) + (p_gtid.x % 2u);
    uint2 depth_array_offset = uint2(int2(int(p_gtid.x % 2u), int(p_gtid.y % 2u)));
    int2 buffer_coord = int2(p_gtid) - int2(depth_array_offset);
    p_output_coord /= uint2(2u);
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    float sample_00 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 0];
    float sample_01 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 1];
    float sample_10 = depth_buffer[depth_array_index][buffer_coord.x + 1][buffer_coord.y + 0];
    float sample_11 = depth_buffer[depth_array_index][buffer_coord.x + 1][buffer_coord.y + 1];
    float4 param_1 = float4(sample_00, sample_01, sample_10, sample_11);
    float avg = mip_smart_average(param_1, params);
    int3 _312 = int3(int(p_output_coord.x), int(p_output_coord.y), int(depth_array_index));
    dest_image1.write(float4(avg), uint2(_312.xy), uint(_312.z));
    depth_buffer[depth_array_index][buffer_coord.x][buffer_coord.y] = avg;
    bool _329 = (p_gtid.x % 4u) == depth_array_offset.x;
    bool _338;
    if (_329)
    {
        _338 = (p_gtid.y % 4u) == depth_array_offset.y;
    }
    else
    {
        _338 = _329;
    }
    bool still_alive = _338;
    p_output_coord /= uint2(2u);
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    if (still_alive)
    {
        float sample_00_1 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 0];
        float sample_01_1 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 2];
        float sample_10_1 = depth_buffer[depth_array_index][buffer_coord.x + 2][buffer_coord.y + 0];
        float sample_11_1 = depth_buffer[depth_array_index][buffer_coord.x + 2][buffer_coord.y + 2];
        float4 param_2 = float4(sample_00_1, sample_01_1, sample_10_1, sample_11_1);
        float avg_1 = mip_smart_average(param_2, params);
        int3 _403 = int3(int(p_output_coord.x), int(p_output_coord.y), int(depth_array_index));
        dest_image2.write(float4(avg_1), uint2(_403.xy), uint(_403.z));
        depth_buffer[depth_array_index][buffer_coord.x][buffer_coord.y] = avg_1;
    }
    bool _418 = (p_gtid.x % 8u) == depth_array_offset.x;
    bool _427;
    if (_418)
    {
        _427 = (depth_array_offset.y % 8u) == depth_array_offset.y;
    }
    else
    {
        _427 = _418;
    }
    still_alive = _427;
    p_output_coord /= uint2(2u);
    threadgroup_barrier(mem_flags::mem_device | mem_flags::mem_threadgroup | mem_flags::mem_texture);
    if (still_alive)
    {
        float sample_00_2 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 0];
        float sample_01_2 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 4];
        float sample_10_2 = depth_buffer[depth_array_index][buffer_coord.x + 4][buffer_coord.y + 0];
        float sample_11_2 = depth_buffer[depth_array_index][buffer_coord.x + 4][buffer_coord.y + 4];
        float4 param_3 = float4(sample_00_2, sample_01_2, sample_10_2, sample_11_2);
        float avg_2 = mip_smart_average(param_3, params);
        int3 _492 = int3(int(p_output_coord.x), int(p_output_coord.y), int(depth_array_index));
        dest_image3.write(float4(avg_2), uint2(_492.xy), uint(_492.z));
        depth_buffer[depth_array_index][buffer_coord.x][buffer_coord.y] = avg_2;
    }
    bool _508 = (p_gtid.x % 16u) == depth_array_offset.x;
    bool _517;
    if (_508)
    {
        _517 = (depth_array_offset.y % 16u) == depth_array_offset.y;
    }
    else
    {
        _517 = _508;
    }
    still_alive = _517;
    p_output_coord /= uint2(2u);
    if (still_alive)
    {
        float sample_00_3 = depth_buffer[depth_array_index][buffer_coord.x + 0][buffer_coord.y + 0];
        int3 _544 = int3(int(p_output_coord.x), int(p_output_coord.y), int(depth_array_index));
        dest_image4.write(float4(sample_00_3), uint2(_544.xy), uint(_544.z));
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<spvUnsafeArray<spvUnsafeArray<float, 8>, 8>, 4> depth_buffer;
    int2 depth_buffer_coord = int2(2) * int2(gl_GlobalInvocationID.xy);
    int2 output_coord = int2(int3(gl_GlobalInvocationID).xy);
    float2 uv = (float2(depth_buffer_coord) + float2(0.5)) * params.pixel_size;
    float4 samples = spvDescriptorSet0.source_depth.gather(spvDescriptorSet0.source_depthSmplr, uv, int2(0), component::x);
    float4 param = samples;
    uint2 param_1 = uint2(output_coord);
    uint2 param_2 = gl_LocalInvocationID.xy;
    prepare_depths_and_mips(param, param_1, param_2, params, depth_buffer, spvDescriptorSet1.dest_image0, spvDescriptorSet2.dest_image1, spvDescriptorSet2.dest_image2, spvDescriptorSet2.dest_image3, spvDescriptorSet2.dest_image4);
}

