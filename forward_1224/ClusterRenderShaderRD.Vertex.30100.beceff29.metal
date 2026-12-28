#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    uint base_index;
    uint pad0;
    uint pad1;
    uint pad2;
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

struct spvDescriptorSetBuffer0
{
    constant State* state [[id(0)]];
    const device RenderElements* __restrict render_elements [[id(1)]];
};

struct main0_out
{
    float depth_interp [[user(locn0)]];
    uint element_index [[user(locn1)]];
    float4 gl_Position [[position]];
};

struct main0_in
{
    float3 vertex_attrib [[attribute(0)]];
};

vertex main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint gl_InstanceIndex [[instance_id]])
{
    main0_out out = {};
    out.element_index = params.base_index + uint(int(gl_InstanceIndex));
    float3 vertex0 = in.vertex_attrib;
    vertex0 *= float3((*spvDescriptorSet0.render_elements).data[out.element_index].scale);
    vertex0 = float4(vertex0, 1.0) * (*spvDescriptorSet0.render_elements).data[out.element_index].transform_inv;
    out.depth_interp = -vertex0.z;
    out.gl_Position = (*spvDescriptorSet0.state).projection * float4(vertex0, 1.0);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

