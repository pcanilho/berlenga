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

struct Pack
{
    uint data[1];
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

struct Params
{
    uint job;
    uint job_end;
    uint capacity;
    uint visible_offset;
};

struct Visible
{
    uint cluster;
    uint offset;
};

struct Visible_1
{
    uint cluster;
    uint offset;
};

struct VisibleClusters
{
    Visible_1 data[1];
};

struct Gathered
{
    uint data[1];
};

struct spvDescriptorSetBuffer0
{
    device State* __restrict state [[id(0)]];
    device VisibleClusters* __restrict visible_clusters [[id(1)]];
    device Gathered* __restrict gathered [[id(2)]];
};

struct spvDescriptorSetBuffer1
{
    device Pack* __restrict pack [[id(0)]];
};

static inline __attribute__((always_inline))
uint pack_rank(thread const uint& p_flags, thread const uint& p_before, thread const uint& p_index, device Pack& __restrict pack)
{
    uint word = p_index >> 5u;
    uint before = (pack.data[p_before + (word >> 2u)] >> ((word & 3u) * 8u)) & 255u;
    uint bits = p_index & 31u;
    uint _109;
    if (bits == 0u)
    {
        _109 = before;
    }
    else
    {
        _109 = before + uint(int(popcount(pack.data[p_flags + word] & ((1u << bits) - 1u))));
    }
    return _109;
}

static inline __attribute__((always_inline))
uint pack_bits(thread const uint& p_at, thread const uint& p_index, thread const uint& p_bits, device Pack& __restrict pack)
{
    if (p_bits == 0u)
    {
        return 0u;
    }
    uint bit = p_index * p_bits;
    uint word = p_at + (bit >> 5u);
    uint shift = bit & 31u;
    uint value = pack.data[word] >> shift;
    if ((shift + p_bits) > 32u)
    {
        value |= (pack.data[word + 1u] << (32u - shift));
    }
    uint _72;
    if (p_bits == 32u)
    {
        _72 = value;
    }
    else
    {
        _72 = value & ((1u << p_bits) - 1u);
    }
    return _72;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<uint, 256> cluster_vertices;
    uint k = (gl_WorkGroupID.y * 256u) + gl_WorkGroupID.x;
    bool drawn = k < (*spvDescriptorSet0.state).jobs[params.job].clusters;
    uint _174 = params.visible_offset + (drawn ? k : 0u);
    Visible _178;
    _178.cluster = (*spvDescriptorSet0.visible_clusters).data[_174].cluster;
    _178.offset = (*spvDescriptorSet0.visible_clusters).data[_174].offset;
    Visible v = _178;
    uint row = 4u + (v.cluster * 10u);
    uint counts = (*spvDescriptorSet1.pack).data[row + 6u];
    uint _194;
    if (drawn)
    {
        _194 = ((counts & 127u) * 3u) + 3u;
    }
    else
    {
        _194 = 0u;
    }
    uint corners = _194;
    uint _206;
    if (drawn)
    {
        _206 = extract_bits(counts, uint(7), uint(8)) + 1u;
    }
    else
    {
        _206 = 0u;
    }
    uint vertices = _206;
    uint offset_bits = extract_bits(counts, uint(15), uint(6));
    uint base_bits = extract_bits(counts, uint(21), uint(6));
    uint back_bits = extract_bits(counts, uint(27), uint(4));
    uint at = (*spvDescriptorSet1.pack).data[row + 5u];
    uint flags_at = at + 4u;
    uint runs_at = flags_at + ((corners + 31u) / 32u);
    uint run_words = (vertices + 31u) / 32u;
    uint _251;
    if (base_bits != 0u)
    {
        _251 = run_words + ((run_words + 3u) / 4u);
    }
    else
    {
        _251 = 0u;
    }
    uint offsets_at = runs_at + _251;
    uint back_at = offsets_at + (((vertices * offset_bits) + 31u) / 32u);
    uint bases_at = back_at + ((((corners - vertices) * back_bits) + 31u) / 32u);
    uint lowest = (*spvDescriptorSet1.pack).data[at];
    for (uint i = gl_LocalInvocationID.x; i < vertices; i += 128u)
    {
        uint base = lowest;
        if (base_bits != 0u)
        {
            uint starts = extract_bits((*spvDescriptorSet1.pack).data[runs_at + (i >> 5u)], uint(int(i & 31u)), uint(1));
            uint param = runs_at;
            uint param_1 = runs_at + run_words;
            uint param_2 = i;
            uint run = (pack_rank(param, param_1, param_2, (*spvDescriptorSet1.pack)) + starts) - 1u;
            uint param_3 = bases_at;
            uint param_4 = run;
            uint param_5 = base_bits;
            base += pack_bits(param_3, param_4, param_5, (*spvDescriptorSet1.pack));
        }
        uint param_6 = offsets_at;
        uint param_7 = i;
        uint param_8 = offset_bits;
        cluster_vertices[i] = base + pack_bits(param_6, param_7, param_8, (*spvDescriptorSet1.pack));
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
    uint t = gl_LocalInvocationID.x * 3u;
    if (t >= corners)
    {
        return;
    }
    uint to = ((*spvDescriptorSet0.state).jobs[params.job].base + v.offset) + t;
    uint _410;
    for (uint corner = t; corner < (t + 3u); corner++)
    {
        uint param_9 = flags_at;
        uint param_10 = at + 1u;
        uint param_11 = corner;
        uint named = pack_rank(param_9, param_10, param_11, (*spvDescriptorSet1.pack));
        bool first = ((*spvDescriptorSet1.pack).data[flags_at + (corner >> 5u)] & (1u << (corner & 31u))) != 0u;
        if (first)
        {
            _410 = named;
        }
        else
        {
            uint param_12 = back_at;
            uint param_13 = corner - named;
            uint param_14 = back_bits;
            _410 = (named - 1u) - pack_bits(param_12, param_13, param_14, (*spvDescriptorSet1.pack));
        }
        uint vertex0 = _410;
        (*spvDescriptorSet0.gathered).data[(to + corner) - t] = cluster_vertices[vertex0];
    }
}

