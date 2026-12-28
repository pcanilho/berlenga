#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

template<typename T>
inline T spvSubgroupBroadcastFirst(T value)
{
    return simd_broadcast_first(value);
}

template<>
inline bool spvSubgroupBroadcastFirst(bool value)
{
    return !!simd_broadcast_first((ushort)value);
}

template<uint N>
inline vec<bool, N> spvSubgroupBroadcastFirst(vec<bool, N> value)
{
    return (vec<bool, N>)simd_broadcast_first((vec<ushort, N>)value);
}

inline uint4 spvSubgroupBallot(bool value)
{
    return uint4((simd_vote::vote_t)simd_ballot(value), 0, 0, 0);
}

inline uint spvPopCount4(uint4 ballot)
{
    return popcount(ballot.x) + popcount(ballot.y) + popcount(ballot.z) + popcount(ballot.w);
}

inline uint spvSubgroupBallotBitCount(uint4 ballot, uint gl_SubgroupSize)
{
    uint4 mask = uint4(extract_bits(0xFFFFFFFF, 0, gl_SubgroupSize), uint3(0));
    return spvPopCount4(ballot & mask);
}

inline uint spvSubgroupBallotInclusiveBitCount(uint4 ballot, uint gl_SubgroupInvocationID)
{
    uint4 mask = uint4(extract_bits(0xFFFFFFFF, 0, gl_SubgroupInvocationID + 1), uint3(0));
    return spvPopCount4(ballot & mask);
}

inline uint spvSubgroupBallotExclusiveBitCount(uint4 ballot, uint gl_SubgroupInvocationID)
{
    uint4 mask = uint4(extract_bits(0xFFFFFFFF, 0, gl_SubgroupInvocationID), uint2(0));
    return spvPopCount4(ballot & mask);
}

struct State
{
    float4x4 projection;
    float inv_z_far;
    uint screen_to_clusters_shift;
    uint cluster_screen_width;
    uint cluster_data_size;
    uint cluster_depth_offset;
    uint pad0;
    uint pad1;
    uint pad2;
};

constant bool sc_use_helper_check_tmp [[function_constant(0)]];
constant bool sc_use_helper_check = is_function_constant_defined(sc_use_helper_check_tmp) ? sc_use_helper_check_tmp : true;
constant bool _65 = (!sc_use_helper_check);

struct ClusterRender
{
    uint data[1];
};

constant bool _143 = (!sc_use_helper_check);

struct spvDescriptorSetBuffer0
{
    constant State* state [[id(0)]];
    constant void* _m1_pad [[id(1)]];
    device ClusterRender* __restrict cluster_render [[id(2)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float depth_interp [[user(locn0)]];
    uint element_index [[user(locn1)]];
};

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], float4 gl_FragCoord [[position]], uint gl_SubgroupInvocationID [[thread_index_in_simdgroup]])
{
    main0_out out = {};
    bool gl_HelperInvocation = {};
    gl_HelperInvocation = simd_is_helper_thread();
    uint2 cluster = uint2(gl_FragCoord.xy) >> uint2((*spvDescriptorSet0.state).screen_to_clusters_shift);
    uint cluster_offset = cluster.x + ((*spvDescriptorSet0.state).cluster_screen_width * cluster.y);
    cluster_offset *= (*spvDescriptorSet0.state).cluster_data_size;
    uint usage_write_offset = cluster_offset + (in.element_index >> uint(5));
    uint usage_write_bit = uint(1 << int(in.element_index & 31u));
    uint aux = 0u;
    bool _73;
    if (!_65)
    {
        bool _71 = gl_HelperInvocation;
        bool _72 = !_71;
        _73 = _72;
    }
    else
    {
        _73 = _65;
    }
    uint cluster_thread_group_index;
    if (_73)
    {
        uint4 mask;
        while (true)
        {
            uint first = spvSubgroupBroadcastFirst(cluster_offset);
            mask = spvSubgroupBallot(first == cluster_offset);
            if (first == cluster_offset)
            {
                break;
            }
        }
        cluster_thread_group_index = spvSubgroupBallotExclusiveBitCount(mask, gl_SubgroupInvocationID);
        if (cluster_thread_group_index == 0u)
        {
            uint _115 = atomic_fetch_or_explicit((device atomic_uint*)&(*spvDescriptorSet0.cluster_render).data[usage_write_offset], usage_write_bit, memory_order_relaxed);
            aux = _115;
        }
    }
    float unit_depth = in.depth_interp * (*spvDescriptorSet0.state).inv_z_far;
    uint z_bit = clamp(uint(floor(unit_depth * 32.0)), 0u, 31u);
    uint z_write_offset = (cluster_offset + (*spvDescriptorSet0.state).cluster_depth_offset) + in.element_index;
    uint z_write_bit = uint(1 << int(z_bit));
    bool _149;
    if (!_143)
    {
        bool _147 = gl_HelperInvocation;
        bool _148 = !_147;
        _149 = _148;
    }
    else
    {
        _149 = _143;
    }
    if (_149)
    {
        z_write_bit = simd_or(z_write_bit);
        if (cluster_thread_group_index == 0u)
        {
            uint _161 = atomic_fetch_or_explicit((device atomic_uint*)&(*spvDescriptorSet0.cluster_render).data[z_write_offset], z_write_bit, memory_order_relaxed);
            aux = _161;
        }
    }
    out.frag_color = float4(float(aux));
    return out;
}

