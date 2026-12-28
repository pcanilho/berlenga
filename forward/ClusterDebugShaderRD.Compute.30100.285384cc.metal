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

// Implementation of the GLSL findLSB() function
template<typename T>
inline T spvFindLSB(T x)
{
    return select(ctz(x), T(-1), x == T(0));
}

struct Params
{
    uint2 screen_size;
    uint2 cluster_screen_size;
    uint cluster_shift;
    uint cluster_type;
    float z_near;
    float z_far;
    uint orthogonal;
    uint max_cluster_element_count_div_32;
    uint pad1;
    uint pad2;
};

struct ClusterData
{
    uint data[1];
};

struct spvDescriptorSetBuffer0
{
    const device ClusterData* __restrict cluster_data [[id(0)]];
    texture2d<float, access::write> screen_buffer [[id(1)]];
    texture2d<float> depth_buffer [[id(2)]];
    sampler depth_buffer_sampler [[id(3)]];
};

constant spvUnsafeArray<float3, 33> _307 = spvUnsafeArray<float3, 33>({ float3(0.14000000059604644775390625, 0.17000000178813934326171875, 0.23000000417232513427734375), float3(0.23999999463558197021484375, 0.439999997615814208984375, 0.829999983310699462890625), float3(0.23000000417232513427734375, 0.569999992847442626953125, 0.839999973773956298828125), float3(0.2199999988079071044921875, 0.709999978542327880859375, 0.839999973773956298828125), float3(0.2199999988079071044921875, 0.85000002384185791015625, 0.829999983310699462890625), float3(0.20999999344348907470703125, 0.85000002384185791015625, 0.7200000286102294921875), float3(0.20999999344348907470703125, 0.85000002384185791015625, 0.569999992847442626953125), float3(0.20000000298023223876953125, 0.85000002384185791015625, 0.4199999868869781494140625), float3(0.20000000298023223876953125, 0.85000002384185791015625, 0.2700000107288360595703125), float3(0.2700000107288360595703125, 0.86000001430511474609375, 0.189999997615814208984375), float3(0.5099999904632568359375, 0.85000002384185791015625, 0.189999997615814208984375), float3(0.569999992847442626953125, 0.86000001430511474609375, 0.189999997615814208984375), float3(0.62000000476837158203125, 0.85000002384185791015625, 0.189999997615814208984375), float3(0.670000016689300537109375, 0.86000001430511474609375, 0.20000000298023223876953125), float3(0.730000019073486328125, 0.85000002384185791015625, 0.20000000298023223876953125), float3(0.7799999713897705078125, 0.85000002384185791015625, 0.20000000298023223876953125), float3(0.829999983310699462890625, 0.85000002384185791015625, 0.20000000298023223876953125), float3(0.85000002384185791015625, 0.819999992847442626953125, 0.20000000298023223876953125), float3(0.85000002384185791015625, 0.7599999904632568359375, 0.20000000298023223876953125), float3(0.85000002384185791015625, 0.810000002384185791015625, 0.20000000298023223876953125), float3(0.85000002384185791015625, 0.64999997615814208984375, 0.20000000298023223876953125), float3(0.839999973773956298828125, 0.60000002384185791015625, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.560000002384185791015625, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.5099999904632568359375, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.4600000083446502685546875, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.4099999964237213134765625, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.36000001430511474609375, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.310000002384185791015625, 0.20999999344348907470703125), float3(0.839999973773956298828125, 0.2700000107288360595703125, 0.20999999344348907470703125), float3(0.829999983310699462890625, 0.2199999988079071044921875, 0.2199999988079071044921875), float3(0.829999983310699462890625, 0.2199999988079071044921875, 0.2700000107288360595703125), float3(0.829999983310699462890625, 0.2199999988079071044921875, 0.319999992847442626953125), float3(1.0, 0.62999999523162841796875, 0.699999988079071044921875) });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint2 screen_pos = gl_GlobalInvocationID.xy;
    if (any(screen_pos >= params.screen_size))
    {
        return;
    }
    uint2 cluster_pos = screen_pos >> uint2(params.cluster_shift);
    uint offset = (cluster_pos.y * params.cluster_screen_size.x) + cluster_pos.x;
    offset += ((params.cluster_screen_size.x * params.cluster_screen_size.y) * params.cluster_type);
    offset *= (params.max_cluster_element_count_div_32 + 32u);
    float depth = (spvDescriptorSet0.depth_buffer.read(uint2(int2(screen_pos)), 0).x * 2.0) - 1.0;
    if (params.orthogonal != 0u)
    {
        depth = ((depth + ((params.z_far + params.z_near) / (params.z_far - params.z_near))) * (params.z_far - params.z_near)) / 2.0;
    }
    else
    {
        depth = ((2.0 * params.z_near) * params.z_far) / ((params.z_far + params.z_near) - (depth * (params.z_far - params.z_near)));
    }
    depth /= params.z_far;
    uint slice = uint(fast::clamp(floor(depth * 32.0), 0.0, 31.0));
    uint slice_minmax = (*spvDescriptorSet0.cluster_data).data[(offset + params.max_cluster_element_count_div_32) + slice];
    uint item_min = slice_minmax & 65535u;
    uint item_max = slice_minmax >> uint(16);
    uint item_count = 0u;
    for (uint i = 0u; i < params.max_cluster_element_count_div_32; i++)
    {
        uint slice_bits = (*spvDescriptorSet0.cluster_data).data[offset + i];
        while (slice_bits != 0u)
        {
            uint bit = uint(int(spvFindLSB(slice_bits)));
            uint item = (i * 32u) + bit;
            if ((item >= item_min) && (item < item_max))
            {
                item_count++;
            }
            slice_bits &= uint(~(1 << int(bit)));
        }
    }
    item_count = min(item_count, 32u);
    float3 color = _307[item_count];
    color = mix(color * 1.2000000476837158203125, color * 0.300000011920928955078125, float3(float(slice) / 31.0));
    spvDescriptorSet0.screen_buffer.write(float4(color, 1.0), uint2(int2(screen_pos)));
}

