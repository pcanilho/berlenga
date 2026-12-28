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
    int2 size;
    int stride;
    int shift;
    int2 base_size;
    uint2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> src_pixels [[id(0)]];
    texture2d<float, access::write> dst_sdf [[id(1)]];
    texture2d<int> src_process [[id(2)]];
    texture2d<int, access::write> dst_process [[id(3)]];
};

constant spvUnsafeArray<int2, 8> _107 = spvUnsafeArray<int2, 8>({ int2(-1), int2(0, -1), int2(1, -1), int2(-1, 0), int2(1, 0), int2(-1, 1), int2(0, 1), int2(1) });

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.size))
    {
        return;
    }
    int2 base = pos << int2(params.shift);
    int2 center = base + int2(params.shift);
    int2 rel = spvDescriptorSet0.src_process.read(uint2(pos)).xy;
    bool solid = rel.x < 0;
    if (solid)
    {
        rel = (-rel) - int2(1);
    }
    if (any(center != rel))
    {
        float dist = length(float2(rel - center));
        for (int i = 0; i < 8; i++)
        {
            int2 src_pos = pos + (_107[i] * int2(params.stride));
            bool _121 = any(src_pos < int2(0));
            bool _130;
            if (!_121)
            {
                _130 = any(src_pos >= params.size);
            }
            else
            {
                _130 = _121;
            }
            if (_130)
            {
                continue;
            }
            int2 src_rel = spvDescriptorSet0.src_process.read(uint2(src_pos)).xy;
            bool src_solid = src_rel.x < 0;
            if (src_solid)
            {
                src_rel = (-src_rel) - int2(1);
            }
            if (src_solid != solid)
            {
                src_rel = src_pos << int2(params.shift);
            }
            float src_dist = length(float2(src_rel - center));
            if (src_dist < dist)
            {
                dist = src_dist;
                rel = src_rel;
            }
        }
    }
    if (solid)
    {
        rel = (-rel) - int2(1);
    }
    spvDescriptorSet0.dst_process.write(int4(rel, 0, 0), uint2(pos));
}

