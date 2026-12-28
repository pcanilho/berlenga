#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Instances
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
    float fraction;
    uint pad0;
    uint pad1;
    uint pad2;
};

struct PreviousPlacements
{
    float4 data[1];
};

struct Clips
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
    device PreviousPlacements* __restrict previous_placements [[id(4)]];
};

static inline __attribute__((always_inline))
float clip_length(thread const uint& p_clip, device Clips& __restrict clips)
{
    float4 c = clips.data[p_clip];
    float _275;
    if (c.w > 0.5)
    {
        _275 = c.y;
    }
    else
    {
        _275 = fast::max(c.y - 1.0, 1.0);
    }
    float spans = _275;
    return fast::max(spans / fast::max(c.z, 9.9999999747524270787835121154785e-07), 9.9999999747524270787835121154785e-07);
}

static inline __attribute__((always_inline))
void drawn_placement(thread const uint& p_instance, thread float4& p0, thread float4& p1, thread float4& p2, device Instances& __restrict instances, constant Params& params, device PreviousPlacements& __restrict previous_placements)
{
    uint io = p_instance * 6u;
    p0 = instances.data[io];
    p1 = instances.data[io + 1u];
    p2 = instances.data[io + 2u];
    float fraction = params.fraction;
    if (fraction >= 1.0)
    {
        return;
    }
    uint po = p_instance * 3u;
    float4 b0 = previous_placements.data[po];
    float4 b1 = previous_placements.data[po + 1u];
    float4 b2 = previous_placements.data[po + 2u];
    float3 before = sqrt(((b0.xyz * b0.xyz) + (b1.xyz * b1.xyz)) + (b2.xyz * b2.xyz));
    float3 now = sqrt(((p0.xyz * p0.xyz) + (p1.xyz * p1.xyz)) + (p2.xyz * p2.xyz));
    if (any(fast::min(before, now) <= float3(0.0)))
    {
        return;
    }
    float4 m0 = mix(b0, p0, float4(fraction));
    float4 m1 = mix(b1, p1, float4(fraction));
    float4 m2 = mix(b2, p2, float4(fraction));
    float3 straight = sqrt(((m0.xyz * m0.xyz) + (m1.xyz * m1.xyz)) + (m2.xyz * m2.xyz));
    float3 wanted = mix(before, now, float3(fraction));
    bool3 half_turn = straight < (wanted * 0.001000000047497451305389404296875);
    float3 stretch = wanted / fast::max(straight, wanted * 0.001000000047497451305389404296875);
    bool late = fraction >= 0.5;
    float3 _202;
    if (late)
    {
        _202 = p0.xyz;
    }
    else
    {
        _202 = b0.xyz;
    }
    p0 = float4(select(m0.xyz * stretch, _202, half_turn), m0.w);
    float3 _224;
    if (late)
    {
        _224 = p1.xyz;
    }
    else
    {
        _224 = b1.xyz;
    }
    p1 = float4(select(m1.xyz * stretch, _224, half_turn), m1.w);
    float3 _246;
    if (late)
    {
        _246 = p2.xyz;
    }
    else
    {
        _246 = b2.xyz;
    }
    p2 = float4(select(m2.xyz * stretch, _246, half_turn), m2.w);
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
    uint param_1 = instance;
    float4 param_2;
    float4 param_3;
    float4 param_4;
    drawn_placement(param_1, param_2, param_3, param_4, (*spvDescriptorSet0.instances), params, (*spvDescriptorSet0.previous_placements));
    float4 p0 = param_2;
    float4 p1 = param_3;
    float4 p2 = param_4;
    (*spvDescriptorSet0.records).data[ro + 0u] = p0;
    (*spvDescriptorSet0.records).data[ro + 1u] = p1;
    (*spvDescriptorSet0.records).data[ro + 2u] = p2;
    (*spvDescriptorSet0.records).data[ro + 3u] = (*spvDescriptorSet0.instances).data[io + 3u];
    (*spvDescriptorSet0.records).data[ro + 4u] = float4(float(pose), 1.0, (*spvDescriptorSet0.instances).data[io + 4u].zw);
}

