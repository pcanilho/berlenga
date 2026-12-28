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

struct Records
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

struct States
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

struct spvDescriptorSetBuffer1
{
    device Records* __restrict records [[id(0)]];
    device States* __restrict states [[id(1)]];
};

struct spvDescriptorSetBuffer2
{
    device Dispatches* __restrict dispatches [[id(0)]];
    constant FrameData* frame [[id(1)]];
};

static inline __attribute__((always_inline))
float4x4 state_record_model(thread const uint& p_base, thread const DispatchParams& p, thread uint& state_index, device Records& __restrict records)
{
    uint ofs = p_base + (state_index * p.stride);
    float4x4 m;
    if (p.format_2d != 0u)
    {
        m = float4x4(float4(records.data[ofs + 0u]), float4(records.data[ofs + 1u]), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        m = float4x4(float4(records.data[ofs + 0u]), float4(records.data[ofs + 1u]), float4(records.data[ofs + 2u]), float4(0.0, 0.0, 0.0, 1.0));
    }
    return transpose(m);
}

static inline __attribute__((always_inline))
void state_run(thread const uint& p_base, thread const float4x4& p_node, thread uint& state_index, device Records& __restrict records, device Dispatches& __restrict dispatches, thread uint& state_dispatch, thread float4x4& state_model, thread float4& state_custom, thread float4& state_color, thread spvUnsafeArray<float4, 4>& state_out, thread bool& state_cull)
{
    DispatchParams _139;
    _139.model[0] = dispatches.data[state_dispatch].model[0];
    _139.model[1] = dispatches.data[state_dispatch].model[1];
    _139.model[2] = dispatches.data[state_dispatch].model[2];
    _139.prev_model[0] = dispatches.data[state_dispatch].prev_model[0];
    _139.prev_model[1] = dispatches.data[state_dispatch].prev_model[1];
    _139.prev_model[2] = dispatches.data[state_dispatch].prev_model[2];
    _139.count = dispatches.data[state_dispatch].count;
    _139.stride = dispatches.data[state_dispatch].stride;
    _139.color_offset = dispatches.data[state_dispatch].color_offset;
    _139.custom_offset = dispatches.data[state_dispatch].custom_offset;
    _139.current_base = dispatches.data[state_dispatch].current_base;
    _139.previous_base = dispatches.data[state_dispatch].previous_base;
    _139.per = dispatches.data[state_dispatch].per;
    _139.format_2d = dispatches.data[state_dispatch].format_2d;
    _139.records_address = dispatches.data[state_dispatch].records_address;
    _139.states_address = dispatches.data[state_dispatch].states_address;
    _139.first_group = dispatches.data[state_dispatch].first_group;
    _139.cull_offset = dispatches.data[state_dispatch].cull_offset;
    _139.previous = dispatches.data[state_dispatch].previous;
    _139.pad0 = dispatches.data[state_dispatch].pad0;
    DispatchParams p = _139;
    uint ofs = p_base + (state_index * p.stride);
    uint param = p_base;
    DispatchParams param_1 = p;
    state_model = p_node * state_record_model(param, param_1, state_index, records);
    float4 _164;
    if (p.custom_offset != 4294967295u)
    {
        _164 = records.data[ofs + p.custom_offset];
    }
    else
    {
        _164 = float4(0.0);
    }
    state_custom = _164;
    float4 _181;
    if (p.color_offset != 4294967295u)
    {
        _181 = records.data[ofs + p.color_offset];
    }
    else
    {
        _181 = float4(1.0);
    }
    state_color = _181;
    state_out[0] = float4(0.0);
    state_out[1] = float4(0.0);
    state_out[2] = float4(0.0);
    state_out[3] = float4(0.0);
    state_cull = false;
    state_out[0] = float4(0.0);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint state_dispatch = params.dispatch;
    DispatchParams _218;
    _218.model[0] = (*spvDescriptorSet2.dispatches).data[params.dispatch].model[0];
    _218.model[1] = (*spvDescriptorSet2.dispatches).data[params.dispatch].model[1];
    _218.model[2] = (*spvDescriptorSet2.dispatches).data[params.dispatch].model[2];
    _218.prev_model[0] = (*spvDescriptorSet2.dispatches).data[params.dispatch].prev_model[0];
    _218.prev_model[1] = (*spvDescriptorSet2.dispatches).data[params.dispatch].prev_model[1];
    _218.prev_model[2] = (*spvDescriptorSet2.dispatches).data[params.dispatch].prev_model[2];
    _218.count = (*spvDescriptorSet2.dispatches).data[params.dispatch].count;
    _218.stride = (*spvDescriptorSet2.dispatches).data[params.dispatch].stride;
    _218.color_offset = (*spvDescriptorSet2.dispatches).data[params.dispatch].color_offset;
    _218.custom_offset = (*spvDescriptorSet2.dispatches).data[params.dispatch].custom_offset;
    _218.current_base = (*spvDescriptorSet2.dispatches).data[params.dispatch].current_base;
    _218.previous_base = (*spvDescriptorSet2.dispatches).data[params.dispatch].previous_base;
    _218.per = (*spvDescriptorSet2.dispatches).data[params.dispatch].per;
    _218.format_2d = (*spvDescriptorSet2.dispatches).data[params.dispatch].format_2d;
    _218.records_address = (*spvDescriptorSet2.dispatches).data[params.dispatch].records_address;
    _218.states_address = (*spvDescriptorSet2.dispatches).data[params.dispatch].states_address;
    _218.first_group = (*spvDescriptorSet2.dispatches).data[params.dispatch].first_group;
    _218.cull_offset = (*spvDescriptorSet2.dispatches).data[params.dispatch].cull_offset;
    _218.previous = (*spvDescriptorSet2.dispatches).data[params.dispatch].previous;
    _218.pad0 = (*spvDescriptorSet2.dispatches).data[params.dispatch].pad0;
    DispatchParams p = _218;
    uint index = gl_GlobalInvocationID.x;
    uint state_index;
    float4x4 state_model;
    float4 state_custom;
    float4 state_color;
    spvUnsafeArray<float4, 4> state_out;
    bool state_cull;
    float state_time;
    bool state_previous;
    float4x4 state_main_cam;
    if (index == 0u)
    {
        (*spvDescriptorSet1.states).data[0] = float4(float(p.per), float(p.count), (*spvDescriptorSet2.frame).prev_time, (*spvDescriptorSet2.frame).time);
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
    state_run(param, param_1, state_index, (*spvDescriptorSet1.records), (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull);
    uint out_base = 1u + (index * p.per);
    for (uint k = 0u; k < p.per; k++)
    {
        (*spvDescriptorSet1.states).data[out_base + k] = state_out[k];
    }
    ((device float*)&(*spvDescriptorSet1.states).data[p.cull_offset + (index / 4u)])[index % 4u] = float(state_cull);
    if (p.previous == 0u)
    {
        return;
    }
    state_time = (*spvDescriptorSet2.frame).prev_time;
    state_previous = true;
    state_main_cam = (*spvDescriptorSet2.frame).prev_main_cam;
    uint param_2 = p.previous_base;
    float4x4 param_3 = transpose(float4x4(float4(p.prev_model[0]), float4(p.prev_model[1]), float4(p.prev_model[2]), float4(0.0, 0.0, 0.0, 1.0)));
    state_run(param_2, param_3, state_index, (*spvDescriptorSet1.records), (*spvDescriptorSet2.dispatches), state_dispatch, state_model, state_custom, state_color, state_out, state_cull);
    out_base = (1u + (p.count * p.per)) + (index * p.per);
    for (uint k_1 = 0u; k_1 < p.per; k_1++)
    {
        (*spvDescriptorSet1.states).data[out_base + k_1] = state_out[k_1];
    }
}

