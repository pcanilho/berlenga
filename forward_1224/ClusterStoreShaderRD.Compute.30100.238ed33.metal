#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of the GLSL findLSB() function
template<typename T>
inline T spvFindLSB(T x)
{
    return select(ctz(x), T(-1), x == T(0));
}

// Implementation of the unsigned GLSL findMSB() function
template<typename T>
inline T spvFindUMSB(T x)
{
    return select(clz(T(0)) - (clz(x) + T(1)), T(-1), x == T(0));
}

struct Params
{
    uint cluster_render_data_size;
    uint max_render_element_count_div_32;
    uint2 cluster_screen_size;
    uint render_element_count_div_32;
    uint max_cluster_element_count_div_32;
    uint pad1;
    uint pad2;
};

struct ClusterRender
{
    uint data[1];
};

struct RenderElement
{
    uint type;
    uint touches_near;
    uint touches_far;
    uint original_index;
    float3x4 transform_inv;
    packed_float3 scale;
    uint pad;
};

struct RenderElements
{
    RenderElement data[1];
};

struct ClusterStore
{
    uint data[1];
};

struct spvDescriptorSetBuffer0
{
    device ClusterRender* __restrict cluster_render [[id(0)]];
    device ClusterStore* __restrict cluster_store [[id(1)]];
    device RenderElements* __restrict render_elements [[id(2)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint2 pos = gl_GlobalInvocationID.xy;
    if (any(pos >= params.cluster_screen_size))
    {
        return;
    }
    uint base_offset = pos.x + (params.cluster_screen_size.x * pos.y);
    uint src_offset = base_offset * params.cluster_render_data_size;
    uint render_element_offset = 0u;
    while (render_element_offset < params.render_element_count_div_32)
    {
        uint bits = (*spvDescriptorSet0.cluster_render).data[src_offset + render_element_offset];
        while (bits != 0u)
        {
            uint index_bit = uint(int(spvFindLSB(bits)));
            uint index = (render_element_offset * 32u) + index_bit;
            uint type = (*spvDescriptorSet0.render_elements).data[index].type;
            uint z_range_offset = (src_offset + params.max_render_element_count_div_32) + index;
            uint z_range = (*spvDescriptorSet0.cluster_render).data[z_range_offset];
            if (z_range != 0u)
            {
                uint from_z = uint(int(spvFindLSB(z_range)));
                uint to_z = uint(int(spvFindUMSB(z_range)) + 1);
                if ((*spvDescriptorSet0.render_elements).data[index].touches_near != 0u)
                {
                    from_z = 0u;
                }
                if ((*spvDescriptorSet0.render_elements).data[index].touches_far != 0u)
                {
                    to_z = 32u;
                }
                uint dst_offset = (base_offset + (type * (params.cluster_screen_size.x * params.cluster_screen_size.y))) * (params.max_cluster_element_count_div_32 + 32u);
                uint orig_index = (*spvDescriptorSet0.render_elements).data[index].original_index;
                for (uint i = from_z; i < to_z; i++)
                {
                    uint slice_ofs = (dst_offset + params.max_cluster_element_count_div_32) + i;
                    uint minmax = (*spvDescriptorSet0.cluster_store).data[slice_ofs];
                    if (minmax == 0u)
                    {
                        minmax = 65535u;
                    }
                    uint elem_min = min(orig_index, (minmax & 65535u));
                    uint elem_max = max((orig_index + 1u), (minmax >> uint(16)));
                    minmax = elem_min | (elem_max << uint(16));
                    (*spvDescriptorSet0.cluster_store).data[slice_ofs] = minmax;
                }
                uint store_word = orig_index >> uint(5);
                uint store_bit = orig_index & 31u;
                uint _219 = dst_offset + store_word;
                (*spvDescriptorSet0.cluster_store).data[_219] |= uint(1 << int(store_bit));
            }
            bits &= uint(~(1 << int(index_bit)));
        }
        render_element_offset++;
    }
}

