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

struct RecordsRef;
struct StatesRef;

struct DispatchParams
{
    spvUnsafeArray<float4, 3> model;
    spvUnsafeArray<float4, 3> prev_model;
    uint count;
    uint stride;
    uint color_offset;
    uint custom_offset;
    uint current_base;
    uint previous_base;
    uint per;
    uint format_2d;
    uint2 records_address;
    uint2 states_address;
    uint first_group;
    uint cull_offset;
    uint previous;
    uint pad0;
};

struct RecordsRef
{
    float4 data[1];
};

struct DispatchParams_1
{
    float4 model[3];
    float4 prev_model[3];
    uint count;
    uint stride;
    uint color_offset;
    uint custom_offset;
    uint current_base;
    uint previous_base;
    uint per;
    uint format_2d;
    uint2 records_address;
    uint2 states_address;
    uint first_group;
    uint cull_offset;
    uint previous;
    uint pad0;
};

struct Dispatches
{
    DispatchParams_1 data[1];
};

struct Params
{
    uint dispatch;
    uint dispatch_count;
    uint group_base;
    uint pad2;
};

struct StatesRef
{
    float4 data[1];
};

struct FrameData
{
    float4x4 main_cam;
    float4x4 prev_main_cam;
    float time;
    float prev_time;
    float pad0;
    float pad1;
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(0)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(1)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(2)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(3)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(4)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(5)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(6)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(7)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(8)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(9)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(10)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(11)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(12)]];
};

struct spvDescriptorSetBuffer2
{
    device Dispatches* __restrict dispatches [[id(0)]];
    constant FrameData* frame [[id(1)]];
};

static inline __attribute__((always_inline))
float4x4 state_record_model(thread const uint& p_base, thread const DispatchParams& p, thread uint& state_index, device RecordsRef* thread & records)
{
    uint ofs = p_base + (state_index * p.stride);
    float4x4 m;
    if (p.format_2d != 0u)
    {
        m = float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        m = float4x4(float4(records->data[ofs + 0u]), float4(records->data[ofs + 1u]), float4(records->data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0));
    }
    return transpose(m);
}

static inline __attribute__((always_inline))
void state_run(thread const uint& p_base, thread const float4x4& p_node, thread uint& state_index, device RecordsRef* thread & records, device Dispatches& __restrict dispatches, thread uint& state_dispatch, thread float4x4& state_model, thread float4& state_custom, thread float4& state_color, thread spvUnsafeArray<float4, 4>& state_out, thread bool& state_cull)
{
    DispatchParams _145;
    _145.model[0] = dispatches.data[state_dispatch].model[0];
    _145.model[1] = dispatches.data[state_dispatch].model[1];
    _145.model[2] = dispatches.data[state_dispatch].model[2];
    _145.prev_model[0] = dispatches.data[state_dispatch].prev_model[0];
    _145.prev_model[1] = dispatches.data[state_dispatch].prev_model[1];
    _145.prev_model[2] = dispatches.data[state_dispatch].prev_model[2];
    _145.count = dispatches.data[state_dispatch].count;
    _145.stride = dispatches.data[state_dispatch].stride;
    _145.color_offset = dispatches.data[state_dispatch].color_offset;
    _145.custom_offset = dispatches.data[state_dispatch].custom_offset;
    _145.current_base = dispatches.data[state_dispatch].current_base;
    _145.previous_base = dispatches.data[state_dispatch].previous_base;
    _145.per = dispatches.data[state_dispatch].per;
    _145.format_2d = dispatches.data[state_dispatch].format_2d;
    _145.records_address = dispatches.data[state_dispatch].records_address;
    _145.states_address = dispatches.data[state_dispatch].states_address;
    _145.first_group = dispatches.data[state_dispatch].first_group;
    _145.cull_offset = dispatches.data[state_dispatch].cull_offset;
    _145.previous = dispatches.data[state_dispatch].previous;
    _145.pad0 = dispatches.data[state_dispatch].pad0;
    DispatchParams p = _145;
    uint ofs = p_base + (state_index * p.stride);
    uint param = p_base;
    DispatchParams param_1 = p;
    state_model = p_node * state_record_model(param, param_1, state_index, records);
    float4 _170;
    if (p.custom_offset != 4294967295u)
    {
        _170 = records->data[ofs + p.custom_offset];
    }
    else
    {
        _170 = float4(0.0);
    }
    state_custom = _170;
    float4 _188;
    if (p.color_offset != 4294967295u)
    {
        _188 = records->data[ofs + p.color_offset];
    }
    else
    {
        _188 = float4(1.0);
    }
    state_color = _188;
    state_out[0] = float4(0.0);
    state_out[1] = float4(0.0);
    state_out[2] = float4(0.0);
    state_out[3] = float4(0.0);
    state_cull = false;
    state_out[0] = float4(0.0);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint group = params.group_base + gl_WorkGroupID.x;
    uint lo = params.dispatch;
    uint hi = (params.dispatch + params.dispatch_count) - 1u;
    uint state_index;
    device RecordsRef* records;
    uint state_dispatch;
    float4x4 state_model;
    float4 state_custom;
    float4 state_color;
    spvUnsafeArray<float4, 4> state_out;
    bool state_cull;
    device StatesRef* states;
    float state_time;
    bool state_previous;
    float4x4 state_main_cam;
    while (lo < hi)
    {
        uint mid = ((lo + hi) + 1u) >> 1u;
        if ((*spvDescriptorSet2.dispatches).data[mid].first_group <= group)
        {
            lo = mid;
        }
        else
        {
            hi = mid - 1u;
        }
    }
    state_dispatch = lo;
    DispatchParams _271;
    _271.model[0] = (*spvDescriptorSet2.dispatches).data[lo].model[0];
    _271.model[1] = (*spvDescriptorSet2.dispatches).data[lo].model[1];
    _271.model[2] = (*spvDescriptorSet2.dispatches).data[lo].model[2];
    _271.prev_model[0] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[0];
    _271.prev_model[1] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[1];
    _271.prev_model[2] = (*spvDescriptorSet2.dispatches).data[lo].prev_model[2];
    _271.count = (*spvDescriptorSet2.dispatches).data[lo].count;
    _271.stride = (*spvDescriptorSet2.dispatches).data[lo].stride;
    _271.color_offset = (*spvDescriptorSet2.dispatches).data[lo].color_offset;
    _271.custom_offset = (*spvDescriptorSet2.dispatches).data[lo].custom_offset;
    _271.current_base = (*spvDescriptorSet2.dispatches).data[lo].current_base;
    _271.previous_base = (*spvDescriptorSet2.dispatches).data[lo].previous_base;
    _271.per = (*spvDescriptorSet2.dispatches).data[lo].per;
    _271.format_2d = (*spvDescriptorSet2.dispatches).data[lo].format_2d;
    _271.records_address = (*spvDescriptorSet2.dispatches).data[lo].records_address;
    _271.states_address = (*spvDescriptorSet2.dispatches).data[lo].states_address;
    _271.first_group = (*spvDescriptorSet2.dispatches).data[lo].first_group;
    _271.cull_offset = (*spvDescriptorSet2.dispatches).data[lo].cull_offset;
    _271.previous = (*spvDescriptorSet2.dispatches).data[lo].previous;
    _271.pad0 = (*spvDescriptorSet2.dispatches).data[lo].pad0;
    DispatchParams p = _271;
    records = reinterpret_cast<device RecordsRef*>(as_type<ulong>(p.records_address));
    states = reinterpret_cast<device StatesRef*>(as_type<ulong>(p.states_address));
    uint index = ((group - p.first_group) * 64u) + gl_LocalInvocationID.x;
    if (index == 0u)
    {
        states->data[0] = float4(float(p.per), float(p.count), (*spvDescriptorSet2.frame).prev_time, (*spvDescriptorSet2.frame).time);
    }
    if (index >= p.count)
    {
        return;
    }
    state_index = index;
    state_time = (*spvDescriptorSet2.frame).time;
    state_previous = false;
    state_main_cam = (*spvDescriptorSet2.frame).main_cam;
    uint param = p.current_base;
    float4x4 param_1 = transpose(float4x4(float4(p.model[0]), float4(p.model[1]), float4(p.model[2]), float4(0.0, 0.0, 0.0, 1.0)));
    state_run(param, param_1, state_index, records, (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull);
    uint out_base = 1u + (index * p.per);
    for (uint k = 0u; k < p.per; k++)
    {
        states->data[out_base + k] = state_out[k];
    }
    states->data[p.cull_offset + (index / 4u)][index % 4u] = float(state_cull);
    if (p.previous == 0u)
    {
        return;
    }
    state_time = (*spvDescriptorSet2.frame).prev_time;
    state_previous = true;
    state_main_cam = (*spvDescriptorSet2.frame).prev_main_cam;
    uint param_2 = p.previous_base;
    float4x4 param_3 = transpose(float4x4(float4(p.prev_model[0]), float4(p.prev_model[1]), float4(p.prev_model[2]), float4(0.0, 0.0, 0.0, 1.0)));
    state_run(param_2, param_3, state_index, records, (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull);
    out_base = (1u + (p.count * p.per)) + (index * p.per);
    for (uint k_1 = 0u; k_1 < p.per; k_1++)
    {
        states->data[out_base + k_1] = state_out[k_1];
    }
}

