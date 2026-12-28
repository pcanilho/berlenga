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

struct spvDescriptorSetBuffer2
{
    texture2d_array<float> source_edges [[id(0)]];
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    if (any(ssC >= int2(float2(1.0) / params.pixel_size)))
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
    float4 color = spvDescriptorSet1.source_texture.read(uint2(_186.xy), uint(_186.z), 0);
    int3 _203 = int3(int2(pix_pos / uint2(params.size_modifier)), index_center);
    float param = spvDescriptorSet2.source_edges.read(uint2(_203.xy), uint(_203.z)).x;
    float4 edgesLRTB = unpack_edges(param, params);
    float fmx = float(mx);
    float fmy = float(my);
    float fmxe = edgesLRTB.y - edgesLRTB.x;
    float fmye = edgesLRTB.w - edgesLRTB.z;
    float2 uv_horizontal = ((float2(gl_GlobalInvocationID.xy) + float2(0.5)) + float2((fmx + fmxe) - 0.5, 0.5 - fmy)) * params.pixel_size;
    float2 param_1 = uv_horizontal;
    float3 _252 = float3(part_clamp_uv(param_1, params), float(index_horizontal));
    float4 color_horizontal = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _252.xy, uint(rint(_252.z)), level(0.0));
    float2 uv_vertical = ((float2(gl_GlobalInvocationID.xy) + float2(0.5)) + float2(0.5 - fmx, (fmy - 0.5) + fmye)) * params.pixel_size;
    float2 param_2 = uv_vertical;
    float3 _279 = float3(part_clamp_uv(param_2, params), float(index_vertical));
    float4 color_vertical = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _279.xy, uint(rint(_279.z)), level(0.0));
    float2 uv_diagonal = ((float2(gl_GlobalInvocationID.xy) + float2(0.5)) + float2((fmx - 0.5) + fmxe, (fmy - 0.5) + fmye)) * params.pixel_size;
    float2 param_3 = uv_diagonal;
    float3 _308 = float3(part_clamp_uv(param_3, params), float(index_diagonal));
    float4 color_diagonal = spvDescriptorSet1.source_texture.sample(spvDescriptorSet1.source_textureSmplr, _308.xy, uint(rint(_308.z)), level(0.0));
    float4 blendWeights;
    blendWeights.x = 1.0;
    blendWeights.y = (edgesLRTB.x + edgesLRTB.y) * 0.5;
    blendWeights.z = (edgesLRTB.z + edgesLRTB.w) * 0.5;
    blendWeights.w = (blendWeights.y + blendWeights.z) * 0.5;
    float blendWeightsSum = dot(blendWeights, float4(1.0));
    color += (color_horizontal * blendWeights.y);
    color += (color_vertical * blendWeights.z);
    color += (color_diagonal * blendWeights.w);
    color /= float4(blendWeightsSum);
    spvDescriptorSet0.dest_image.write(color, uint2(int2(gl_GlobalInvocationID.xy)));
}

