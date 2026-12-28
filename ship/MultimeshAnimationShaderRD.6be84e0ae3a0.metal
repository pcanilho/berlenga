#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Clips
{
    float4 data[1];
};

struct Params
{
    uint instance_count;
    uint bone_count;
    uint clip_count;
    uint record_base;
    float time;
    uint previous_base;
    uint pose_count;
    uint use_list;
};

struct Instances
{
    float4 data[1];
};

struct ClipPoses
{
    uint2 data[1];
};

struct Records
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    device Records* __restrict records [[id(0)]];
    device Clips* __restrict clips [[id(1)]];
    device Instances* __restrict instances [[id(2)]];
    device ClipPoses* __restrict clip_poses [[id(3)]];
};

static inline __attribute__((always_inline))
float clip_length(thread const uint& p_clip, device Clips& __restrict clips)
{
    float4 c = clips.data[p_clip];
    float _34;
    if (c.w > 0.5)
    {
        _34 = c.y;
    }
    else
    {
        _34 = fast::max(c.y - 1.0, 1.0);
    }
    float spans = _34;
    return fast::max(spans / fast::max(c.z, 9.9999999747524270787835121154785e-07), 9.9999999747524270787835121154785e-07);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint instance = gl_GlobalInvocationID.x;
    if (instance >= params.instance_count)
    {
        return;
    }
    uint io = instance * 6u;
    float4 playback = (*spvDescriptorSet0.instances).data[io + 5u];
    uint packed_clips = uint(fast::max(playback.x, 0.0));
    uint clip_a = min((packed_clips & 4095u), (params.clip_count - 1u));
    uint clip_b = min((packed_clips >> 12u), (params.clip_count - 1u));
    uint param = clip_a;
    float phase = ((params.time * playback.z) + playback.w) / clip_length(param, (*spvDescriptorSet0.clips));
    uint clip = (playback.y > 0.5) ? clip_b : clip_a;
    uint2 held = (*spvDescriptorSet0.clip_poses).data[clip];
    uint pose = held.x;
    if (((device float*)&(*spvDescriptorSet0.clips).data[clip])[3u] > 0.5)
    {
        pose += (uint(floor((fract(phase) * float(held.y)) + 0.5)) % held.y);
    }
    else
    {
        pose += uint(floor((fast::clamp(phase, 0.0, 1.0) * float(held.y - 1u)) + 0.5));
    }
    uint ro = (params.record_base + instance) * 5u;
    for (uint i = 0u; i < 4u; i++)
    {
        (*spvDescriptorSet0.records).data[ro + i] = (*spvDescriptorSet0.instances).data[io + i];
    }
    (*spvDescriptorSet0.records).data[ro + 4u] = float4(float(pose), 1.0, 0.0, 0.0);
}

