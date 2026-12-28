#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float inv_sharpness;
    uint size_modifier;
    float2 pixel_size;
    float2 part_uv_max;
    float2 pad2;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d_array<float> source_texture [[id(0)]];
    sampler source_textureSmplr [[id(1)]];
};

static inline __attribute__((always_inline))
float4 unpack_edges(thread const float& p_packed_val, constant Params& params)
{
    uint packed_val = uint(p_packed_val * 255.5);
    float4 edgesLRTB;
    edgesLRTB.x = float((packed_val >> uint(6)) & 3u) / 3.0;
    edgesLRTB.y = float((packed_val >> uint(4)) & 3u) / 3.0;
    edgesLRTB.z = float((packed_val >> uint(2)) & 3u) / 3.0;
    edgesLRTB.w = float((packed_val >> uint(0)) & 3u) / 3.0;
    return fast::clamp(edgesLRTB + float4(params.inv_sharpness), float4(0.0), float4(1.0));
}

static inline __attribute__((always_inline))
float2 part_clamp_uv(thread const float2& p_uv, constant Params& params)
{
    float2 _32;
    if (params.part_uv_max.x < 1.5)
    {
        _32 = fast::min(p_uv, params.part_uv_max);
    }
    else
    {
        _32 = p_uv;
    }
    return _32;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    if (any(ssC >= int2(spvDescriptorSet0.dest_image.get_width(), spvDescriptorSet0.dest_image.get_height())))
    {
        return;
    }
    uint2 pix_pos = gl_GlobalInvocationID.xy;
    float2 uv = (float2(gl_GlobalInvocationID.xy) + float2(0.5)) * params.pixel_size;
    int mx = int(pix_pos.x % 2u);
    int my = int(pix_pos.y % 2u);
    int index_center = mx + (my * 2);
    int index_horizontal = (1 - mx) + (my * 2);
    int index_vertical = mx + ((1 - my) * 2);
    int index_diagonal = (1 - mx) + ((1 - my) * 2);
    int3 _186 = int3(int2(pix_pos / uint2(params.size_modifier)), index_center);
    float2 center_val = spvDescriptorSet1.source_texture.read(uint2(_186.xy), uint(_186.z), 0).xy;
    float ao = center_val.x;
    float param = center_val.y;
    float4 edgesLRTB = unpack_edges(param, params);
    float fmx = float(mx);
    float fmy = float(my);
    float fmxe = edgesLRTB.y - edgesLRTB.x;
    float fmye = edgesLRTB.w - edgesLRTB.z;
    float2 uv_horizontal = ((float2(gl_GlobalInvocationID.xy) + float2(0.5)) + float2((fmx + fmxe) - 0.5, 0.5 - fmy)) * params.pixel_size;
    float2 param_1 = uv_horizontal;
    float3 _242 = float3(part_clamp_uv(param_1, params), float(index_horizontal));
    float ao_horizontal = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _242.xy, uint(rint(_242.z)), level(0.0)).x;
    float2 uv_vertical = ((float2(gl_GlobalInvocationID.xy) + float2(0.5)) + float2(0.5 - fmx, (fmy - 0.5) + fmye)) * params.pixel_size;
    float2 param_2 = uv_vertical;
    float3 _270 = float3(part_clamp_uv(param_2, params), float(index_vertical));
    float ao_vertical = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _270.xy, uint(rint(_270.z)), level(0.0)).x;
    float2 uv_diagonal = ((float2(gl_GlobalInvocationID.xy) + float2(0.5)) + float2((fmx - 0.5) + fmxe, (fmy - 0.5) + fmye)) * params.pixel_size;
    float2 param_3 = uv_diagonal;
    float3 _300 = float3(part_clamp_uv(param_3, params), float(index_diagonal));
    float ao_diagonal = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _300.xy, uint(rint(_300.z)), level(0.0)).x;
    float4 blendWeights;
    blendWeights.x = 1.0;
    blendWeights.y = (edgesLRTB.x + edgesLRTB.y) * 0.5;
    blendWeights.z = (edgesLRTB.z + edgesLRTB.w) * 0.5;
    blendWeights.w = (blendWeights.y + blendWeights.z) * 0.5;
    float blendWeightsSum = dot(blendWeights, float4(1.0));
    ao = dot(float4(ao, ao_horizontal, ao_vertical, ao_diagonal), blendWeights) / blendWeightsSum;
    spvDescriptorSet0.dest_image.write(float4(ao), uint2(int2(gl_GlobalInvocationID.xy)));
}

