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

struct Frames
{
    float4 data[1];
};

struct Poses
{
    uint data[1];
};

struct Records
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    device Records* __restrict records [[id(0)]];
    device Frames* __restrict frames [[id(1)]];
    device Clips* __restrict clips [[id(2)]];
    device Instances* __restrict instances [[id(3)]];
    device Poses* __restrict poses [[id(4)]];
    device PreviousPlacements* __restrict previous_placements [[id(5)]];
};

static inline __attribute__((always_inline))
float clip_length(thread const uint& p_clip, device Clips& __restrict clips)
{
    float4 c = clips.data[p_clip];
    float _574;
    if (c.w > 0.5)
    {
        _574 = c.y;
    }
    else
    {
        _574 = fast::max(c.y - 1.0, 1.0);
    }
    float spans = _574;
    return fast::max(spans / fast::max(c.z, 9.9999999747524270787835121154785e-07), 9.9999999747524270787835121154785e-07);
}

static inline __attribute__((always_inline))
void clip_frames(thread const uint& p_clip, thread const float& p_phase, thread uint4& r_frames, thread float4& r_weights, device Clips& __restrict clips)
{
    float4 c = clips.data[p_clip];
    uint first = uint(c.x);
    uint count = max(uint(c.y), 1u);
    bool loops = c.w > 0.5;
    float _305;
    if (loops)
    {
        _305 = fract(p_phase) * float(count);
    }
    else
    {
        _305 = fast::clamp(p_phase, 0.0, 1.0) * float(count - 1u);
    }
    float pos = _305;
    uint f = min(uint(pos), (count - 1u));
    float w = pos - floor(pos);
    r_weights = float4(w * ((w * (2.0 - w)) - 1.0), ((w * w) * ((3.0 * w) - 5.0)) + 2.0, w * ((w * (4.0 - (3.0 * w))) + 1.0), (w * w) * (w - 1.0)) * 0.5;
    if (loops)
    {
        r_frames = uint4(first) + ((uint4(f) + uint4(count - 1u, 0u, 1u, 2u)) % uint4(count));
    }
    else
    {
        if (f == 0u)
        {
            float _388 = r_weights.x;
            float4 _393 = r_weights;
            float2 _395 = _393.yz + (float2(2.0, -1.0) * _388);
            r_weights.y = _395.x;
            r_weights.z = _395.y;
            r_weights.x = 0.0;
        }
        if ((f + 2u) >= count)
        {
            float _408 = r_weights.w;
            float4 _410 = r_weights;
            float2 _412 = _410.zy + (float2(2.0, -1.0) * _408);
            r_weights.z = _412.x;
            r_weights.y = _412.y;
            r_weights.w = 0.0;
        }
        r_frames = uint4(first) + uint4(max(f, 1u) - 1u, f, min((uint2(f) + uint2(1u, 2u)), uint2(count - 1u)));
    }
}

static inline __attribute__((always_inline))
void sample_clip(thread const uint& p_clip, thread const float& p_phase, thread const uint& p_bone, thread float4& r0, thread float4& r1, thread float4& r2, constant Params& params, device Clips& __restrict clips, device Frames& __restrict frames)
{
    uint param = p_clip;
    float param_1 = p_phase;
    uint4 param_2;
    float4 param_3;
    clip_frames(param, param_1, param_2, param_3, clips);
    uint4 f = param_2;
    float4 w = param_3;
    uint4 o = ((f * uint4(params.bone_count)) + uint4(p_bone)) * uint4(3u);
    r0 = (((frames.data[o.x] * w.x) + (frames.data[o.y] * w.y)) + (frames.data[o.z] * w.z)) + (frames.data[o.w] * w.w);
    r1 = (((frames.data[o.x + 1u] * w.x) + (frames.data[o.y + 1u] * w.y)) + (frames.data[o.z + 1u] * w.z)) + (frames.data[o.w + 1u] * w.w);
    r2 = (((frames.data[o.x + 2u] * w.x) + (frames.data[o.y + 2u] * w.y)) + (frames.data[o.z + 2u] * w.z)) + (frames.data[o.w + 2u] * w.w);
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
    float3 _220;
    if (late)
    {
        _220 = p0.xyz;
    }
    else
    {
        _220 = b0.xyz;
    }
    p0 = float4(select(m0.xyz * stretch, _220, half_turn), m0.w);
    float3 _242;
    if (late)
    {
        _242 = p1.xyz;
    }
    else
    {
        _242 = b1.xyz;
    }
    p1 = float4(select(m1.xyz * stretch, _242, half_turn), m1.w);
    float3 _264;
    if (late)
    {
        _264 = p2.xyz;
    }
    else
    {
        _264 = b2.xyz;
    }
    p2 = float4(select(m2.xyz * stretch, _264, half_turn), m2.w);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= (params.pose_count * params.bone_count))
    {
        return;
    }
    uint instance = id / params.bone_count;
    uint bone = id - (instance * params.bone_count);
    bool copy = false;
    if (params.use_list != 0u)
    {
        uint pose = (*spvDescriptorSet0.poses).data[instance];
        instance = pose & 2147483647u;
        copy = pose != instance;
    }
    uint record = (instance * params.bone_count) + bone;
    uint ro = (params.record_base + record) * 5u;
    if (copy)
    {
        uint po = (params.previous_base + record) * 5u;
        for (uint i = 0u; i < 5u; i++)
        {
            (*spvDescriptorSet0.records).data[ro + i] = (*spvDescriptorSet0.records).data[po + i];
        }
        return;
    }
    uint io = instance * 6u;
    float4 playback = (*spvDescriptorSet0.instances).data[io + 5u];
    uint packed_clips = uint(fast::max(playback.x, 0.0));
    uint clip_a = min((packed_clips & 4095u), (params.clip_count - 1u));
    uint clip_b = min((packed_clips >> 12u), (params.clip_count - 1u));
    float blend = fast::clamp(playback.y, 0.0, 1.0);
    uint param = clip_a;
    float phase = ((params.time * playback.z) + playback.w) / clip_length(param, (*spvDescriptorSet0.clips));
    uint param_1 = clip_a;
    float param_2 = phase;
    uint param_3 = bone;
    float4 param_4;
    float4 param_5;
    float4 param_6;
    sample_clip(param_1, param_2, param_3, param_4, param_5, param_6, params, (*spvDescriptorSet0.clips), (*spvDescriptorSet0.frames));
    float4 s0 = param_4;
    float4 s1 = param_5;
    float4 s2 = param_6;
    if ((blend > 0.0) && (clip_b != clip_a))
    {
        uint param_7 = clip_b;
        float param_8 = phase;
        uint param_9 = bone;
        float4 param_10;
        float4 param_11;
        float4 param_12;
        sample_clip(param_7, param_8, param_9, param_10, param_11, param_12, params, (*spvDescriptorSet0.clips), (*spvDescriptorSet0.frames));
        float4 t0 = param_10;
        float4 t1 = param_11;
        float4 t2 = param_12;
        s0 = mix(s0, t0, float4(blend));
        s1 = mix(s1, t1, float4(blend));
        s2 = mix(s2, t2, float4(blend));
    }
    uint param_13 = instance;
    float4 param_14;
    float4 param_15;
    float4 param_16;
    drawn_placement(param_13, param_14, param_15, param_16, (*spvDescriptorSet0.instances), params, (*spvDescriptorSet0.previous_placements));
    float4 p0 = param_14;
    float4 p1 = param_15;
    float4 p2 = param_16;
    (*spvDescriptorSet0.records).data[ro + 0u] = (((s0 * p0.x) + (s1 * p0.y)) + (s2 * p0.z)) + float4(0.0, 0.0, 0.0, p0.w);
    (*spvDescriptorSet0.records).data[ro + 1u] = (((s0 * p1.x) + (s1 * p1.y)) + (s2 * p1.z)) + float4(0.0, 0.0, 0.0, p1.w);
    (*spvDescriptorSet0.records).data[ro + 2u] = (((s0 * p2.x) + (s1 * p2.y)) + (s2 * p2.z)) + float4(0.0, 0.0, 0.0, p2.w);
    (*spvDescriptorSet0.records).data[ro + 3u] = (*spvDescriptorSet0.instances).data[io + 3u];
    (*spvDescriptorSet0.records).data[ro + 4u] = (*spvDescriptorSet0.instances).data[io + 4u];
}

