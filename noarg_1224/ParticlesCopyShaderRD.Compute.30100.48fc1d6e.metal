#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_float3 sort_direction;
    uint total_particles;
    uint trail_size;
    uint trail_total;
    float frame_delta;
    float frame_remainder;
    packed_float3 align_up;
    uint align_mode;
    uint lifetime_split;
    uint lifetime_reverse;
    uint motion_vectors_current_offset;
    uint flags;
    float inv_emission_transform[12];
    uint align_channel_filter;
    uint align_axis;
    uint woken_from;
    uint motion_vectors_previous_offset;
};

struct SortBuffer
{
    float2 data[1];
};

struct ParticleData
{
    float4x4 xform;
    packed_float3 velocity;
    uint flags;
    float4 color;
    float4 custom;
    float4 userdata[3];
};

struct Particles
{
    ParticleData data[1];
};

struct Transforms
{
    float4 data[1];
};

struct TrailBindPoses
{
    float4x4 data[1];
};

kernel void main0(device SortBuffer& __restrict sort_buffer [[buffer(0)]], device Particles& __restrict particles [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint particle = gl_GlobalInvocationID.x;
    if (particle >= params.total_particles)
    {
        return;
    }
    uint src_particle = particle;
    if (params.trail_size > 1u)
    {
        src_particle = (src_particle * params.trail_size) + (params.trail_size / 2u);
    }
    ((device float*)&sort_buffer.data[particle])[0u] = dot(float3(params.sort_direction), particles.data[src_particle].xform[3].xyz);
    ((device float*)&sort_buffer.data[particle])[1u] = float(particle);
}

