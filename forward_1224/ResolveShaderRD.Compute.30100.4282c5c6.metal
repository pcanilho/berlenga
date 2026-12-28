#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int sample_count;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d_ms<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
    texture2d_ms<float> source_normal_roughness [[id(2)]];
    sampler source_normal_roughnessSmplr [[id(3)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_depth [[id(0)]];
    texture2d<float, access::write> dest_normal_roughness [[id(1)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d_ms<uint> source_voxel_gi [[id(0)]];
    sampler source_voxel_giSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer3
{
    texture2d<uint, access::write> dest_voxel_gi [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant spvDescriptorSetBuffer3& spvDescriptorSet3 [[buffer(3)]], constant Params& params [[buffer(4)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.screen_size))
    {
        return;
    }
    float best_depth = 100000002004087734272.0;
    float4 best_normal_roughness = float4(0.0);
    int best_index = 0;
    float4 group1;
    group1.x = spvDescriptorSet0.source_depth.read(uint2(pos), 0).x;
    group1.y = spvDescriptorSet0.source_depth.read(uint2(pos), 1).x;
    if (params.sample_count >= 4)
    {
        group1.z = spvDescriptorSet0.source_depth.read(uint2(pos), 2).x;
        group1.w = spvDescriptorSet0.source_depth.read(uint2(pos), 3).x;
    }
    float4 group2;
    if (params.sample_count >= 8)
    {
        group2.x = spvDescriptorSet0.source_depth.read(uint2(pos), 4).x;
        group2.y = spvDescriptorSet0.source_depth.read(uint2(pos), 5).x;
        group2.z = spvDescriptorSet0.source_depth.read(uint2(pos), 6).x;
        group2.w = spvDescriptorSet0.source_depth.read(uint2(pos), 7).x;
    }
    if (params.sample_count >= 16)
    {
        float4 group3;
        group3.x = spvDescriptorSet0.source_depth.read(uint2(pos), 8).x;
        group3.y = spvDescriptorSet0.source_depth.read(uint2(pos), 9).x;
        group3.z = spvDescriptorSet0.source_depth.read(uint2(pos), 10).x;
        group3.w = spvDescriptorSet0.source_depth.read(uint2(pos), 11).x;
        float4 group4;
        group4.x = spvDescriptorSet0.source_depth.read(uint2(pos), 12).x;
        group4.y = spvDescriptorSet0.source_depth.read(uint2(pos), 13).x;
        group4.z = spvDescriptorSet0.source_depth.read(uint2(pos), 14).x;
        group4.w = spvDescriptorSet0.source_depth.read(uint2(pos), 15).x;
    }
    if (params.sample_count == 2)
    {
        best_index = int(group1.x < group1.y);
    }
    else
    {
        if (params.sample_count == 4)
        {
            float4 freq = float4(group1 == float4(group1.x));
            freq += float4(group1 == float4(group1.y));
            freq += float4(group1 == float4(group1.z));
            freq += float4(group1 == float4(group1.w));
            float min_f = freq.x;
            best_index = 0;
            if (freq.y < min_f)
            {
                best_index = 1;
                min_f = freq.y;
            }
            if (freq.z < min_f)
            {
                best_index = 2;
                min_f = freq.z;
            }
            if (freq.w < min_f)
            {
                best_index = 3;
            }
        }
        else
        {
            if (params.sample_count == 8)
            {
                float4 freq0 = float4(group1 == float4(group1.x));
                float4 freq1 = float4(group2 == float4(group1.x));
                freq0 += float4(group1 == float4(group1.y));
                freq1 += float4(group2 == float4(group1.y));
                freq0 += float4(group1 == float4(group1.z));
                freq1 += float4(group2 == float4(group1.z));
                freq0 += float4(group1 == float4(group1.w));
                freq1 += float4(group2 == float4(group1.w));
                freq0 += float4(group1 == float4(group2.x));
                freq1 += float4(group2 == float4(group2.x));
                freq0 += float4(group1 == float4(group2.y));
                freq1 += float4(group2 == float4(group2.y));
                freq0 += float4(group1 == float4(group2.z));
                freq1 += float4(group2 == float4(group2.z));
                freq0 += float4(group1 == float4(group2.w));
                freq1 += float4(group2 == float4(group2.w));
                float min_f0 = freq0.x;
                int best_index0 = 0;
                if (freq0.y < min_f0)
                {
                    best_index0 = 1;
                    min_f0 = freq0.y;
                }
                if (freq0.z < min_f0)
                {
                    best_index0 = 2;
                    min_f0 = freq0.z;
                }
                if (freq0.w < min_f0)
                {
                    best_index0 = 3;
                    min_f0 = freq0.w;
                }
                float min_f1 = freq1.x;
                int best_index1 = 4;
                if (freq1.y < min_f1)
                {
                    best_index1 = 5;
                    min_f1 = freq1.y;
                }
                if (freq1.z < min_f1)
                {
                    best_index1 = 6;
                    min_f1 = freq1.z;
                }
                if (freq1.w < min_f1)
                {
                    best_index1 = 7;
                    min_f1 = freq1.w;
                }
                best_index = (min_f0 < min_f1) ? best_index1 : best_index0;
            }
        }
    }
    best_depth = spvDescriptorSet0.source_depth.read(uint2(pos), best_index).x;
    best_normal_roughness = spvDescriptorSet0.source_normal_roughness.read(uint2(pos), best_index);
    uint2 best_voxel_gi = spvDescriptorSet2.source_voxel_gi.read(uint2(pos), best_index).xy;
    spvDescriptorSet1.dest_depth.write(float4(best_depth), uint2(pos));
    spvDescriptorSet1.dest_normal_roughness.write(best_normal_roughness, uint2(pos));
    spvDescriptorSet3.dest_voxel_gi.write(uint4(best_voxel_gi, 0u, 0u), uint2(pos));
}

