#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    uint job;
    uint job_end;
    uint capacity;
    uint visible_offset;
};

struct JobState
{
    uint clusters;
    uint indices;
    uint base;
    uint pad;
};

struct State
{
    uint used;
    uint needed;
    uint pad0;
    uint pad1;
    JobState jobs[1];
};

struct Commands
{
    uint draw[5];
    uint whole[5];
    uint dispatch[3];
};

struct JobCommands
{
    Commands data[1];
};

struct spvDescriptorSetBuffer0
{
    device State* __restrict state [[id(0)]];
    device JobCommands* __restrict commands [[id(1)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    for (uint i = params.job; i < params.job_end; i++)
    {
        uint n = (*spvDescriptorSet0.state).jobs[i].indices;
        (*spvDescriptorSet0.state).needed += n;
        if (n == 0u)
        {
            continue;
        }
        if (n > (params.capacity - (*spvDescriptorSet0.state).used))
        {
            (*spvDescriptorSet0.commands).data[i].whole[1] = 1u;
            continue;
        }
        (*spvDescriptorSet0.state).jobs[i].base = (*spvDescriptorSet0.state).used;
        (*spvDescriptorSet0.commands).data[i].draw[0] = n;
        (*spvDescriptorSet0.commands).data[i].draw[1] = 1u;
        (*spvDescriptorSet0.commands).data[i].draw[2] = (*spvDescriptorSet0.state).used;
        (*spvDescriptorSet0.state).used += n;
        (*spvDescriptorSet0.commands).data[i].dispatch[0] = min((*spvDescriptorSet0.state).jobs[i].clusters, 256u);
        (*spvDescriptorSet0.commands).data[i].dispatch[1] = (((*spvDescriptorSet0.state).jobs[i].clusters + 256u) - 1u) / 256u;
        (*spvDescriptorSet0.commands).data[i].dispatch[2] = 1u;
    }
}

