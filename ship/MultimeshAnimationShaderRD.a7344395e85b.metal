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

struct Instances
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
};

static inline __attribute__((always_inline))
float clip_length(thread const uint& p_clip, device Clips& __restrict clips)
{
    float4 c = clips.data[p_clip];
    float _341;
    if (c.w > 0.5)
    {
        _341 = c.y;
    }
    else
    {
        _341 = fast::max(c.y - 1.0, 1.0);
    }
    float spans = _341;
    return fast::max(spans / fast::max(c.z, 9.9999999747524270787835121154785e-07), 9.9999999747524270787835121154785e-07);
}

static inline __attribute__((always_inline))
void clip_frames(thread const uint& p_clip, thread const float& p_phase, thread uint4& r_frames, thread float4& r_weights, device Clips& __restrict clips)
{
    float4 c = clips.data[p_clip];
    uint first = uint(c.x);
    uint count = max(uint(c.y), 1u);
    bool loops = c.w > 0.5;
    float _66;
    if (loops)
    {
        _66 = fract(p_phase) * float(count);
    }
    else
    {
        _66 = fast::clamp(p_phase, 0.0, 1.0) * float(count - 1u);
    }
    float pos = _66;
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
            float _152 = r_weights.x;
            float4 _157 = r_weights;
            float2 _159 = _157.yz + (float2(2.0, -1.0) * _152);
            r_weights.y = _159.x;
            r_weights.z = _159.y;
            r_weights.x = 0.0;
        }
        if ((f + 2u) >= count)
        {
            float _172 = r_weights.w;
            float4 _174 = r_weights;
            float2 _176 = _174.zy + (float2(2.0, -1.0) * _172);
            r_weights.z = _176.x;
            r_weights.y = _176.y;
            r_weights.w = 0.0;
        }
        r_frames = uint4(first) + uint4(max(f, 1u) - 1u, f, min((uint2(f) + uint2(1u, 2u)), uint2(count - 1u)));
    }
}

static inline __attribute__((always_inline))
void sample_clip(thread const uint& p_clip, thread const float& p_phase, thread const uint& p_bone, thread float4& r0, thread float4& r1, thread float4& r2, device Clips& __restrict clips, constant Params& params, device Frames& __restrict frames)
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
    sample_clip(param_1, param_2, param_3, param_4, param_5, param_6, (*spvDescriptorSet0.clips), params, (*spvDescriptorSet0.frames));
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
        sample_clip(param_7, param_8, param_9, param_10, param_11, param_12, (*spvDescriptorSet0.clips), params, (*spvDescriptorSet0.frames));
        float4 t0 = param_10;
        float4 t1 = param_11;
        float4 t2 = param_12;
        s0 = mix(s0, t0, float4(blend));
        s1 = mix(s1, t1, float4(blend));
        s2 = mix(s2, t2, float4(blend));
    }
    float4 p0 = (*spvDescriptorSet0.instances).data[io + 0u];
    float4 p1 = (*spvDescriptorSet0.instances).data[io + 1u];
    float4 p2 = (*spvDescriptorSet0.instances).data[io + 2u];
    (*spvDescriptorSet0.records).data[ro + 0u] = (((s0 * p0.x) + (s1 * p0.y)) + (s2 * p0.z)) + float4(0.0, 0.0, 0.0, p0.w);
    (*spvDescriptorSet0.records).data[ro + 1u] = (((s0 * p1.x) + (s1 * p1.y)) + (s2 * p1.z)) + float4(0.0, 0.0, 0.0, p1.w);
    (*spvDescriptorSet0.records).data[ro + 2u] = (((s0 * p2.x) + (s1 * p2.y)) + (s2 * p2.z)) + float4(0.0, 0.0, 0.0, p2.w);
    (*spvDescriptorSet0.records).data[ro + 3u] = (*spvDescriptorSet0.instances).data[io + 3u];
    (*spvDescriptorSet0.records).data[ro + 4u] = (*spvDescriptorSet0.instances).data[io + 4u];
}

