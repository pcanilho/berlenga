#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float4 to_prev_view[3];
    float4 projection;
    float4 prev_projection;
    int2 size;
    int2 mask_size;
    uint spread;
    uint history_valid;
    int2 source_size;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source [[id(0)]];
    sampler sourceSmplr [[id(1)]];
    texture2d<float> prev_mask [[id(2)]];
    sampler prev_maskSmplr [[id(3)]];
    texture2d<float, access::write> dest [[id(4)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 b = int2(gl_GlobalInvocationID.xy);
    if (any(b >= params.mask_size))
    {
        return;
    }
    if (params.spread == 0u)
    {
        float2 scale = float2(params.source_size) / float2(params.size);
        int2 from = min(int2(floor(float2(b * int2(8)) * scale)), (params.source_size - int2(1)));
        int2 to = clamp(int2(ceil(float2((b + int2(1)) * int2(8)) * scale)), from + int2(1), params.source_size);
        float sky = 0.0;
        for (int y = from.y; (y < to.y) && (sky == 0.0); y++)
        {
            for (int x = from.x; x < to.x; x++)
            {
                if (spvDescriptorSet0.source.read(uint2(int2(x, y)), 0).x <= 0.0)
                {
                    sky = 1.0;
                    break;
                }
            }
        }
        spvDescriptorSet0.dest.write(float4(sky, 0.0, 0.0, 0.0), uint2(b));
        return;
    }
    float near = 0.0;
    int reach = int(params.spread);
    int _158 = -reach;
    for (int y_1 = _158; y_1 <= reach; y_1++)
    {
        int _169 = -reach;
        for (int x_1 = _169; x_1 <= reach; x_1++)
        {
            near = fast::max(near, spvDescriptorSet0.source.read(uint2(clamp(b + int2(x_1, y_1), int2(0), params.mask_size - int2(1))), 0).x);
        }
    }
    float age = 0.0;
    if (params.history_valid != 0u)
    {
        float2 ndc = ((((float2(b) + float2(0.5)) * 8.0) / float2(params.size)) * 2.0) - float2(1.0);
        float3 view = float3((ndc.x + params.projection.x) / params.projection.y, (ndc.y + params.projection.z) / params.projection.w, -1.0);
        float3 prev_view = float3x3(float3(params.to_prev_view[0].xyz), float3(params.to_prev_view[1].xyz), float3(params.to_prev_view[2].xyz)) * view;
        if (prev_view.z < (-9.9999997473787516355514526367188e-06))
        {
            float2 prev_ndc = float2(((prev_view.x / (-prev_view.z)) * params.prev_projection.y) - params.prev_projection.x, ((prev_view.y / (-prev_view.z)) * params.prev_projection.w) - params.prev_projection.z);
            int2 p = int2(floor((((prev_ndc * 0.5) + float2(0.5)) * float2(params.size)) / float2(8.0)));
            bool _320 = all(p >= int2(0));
            bool _328;
            if (_320)
            {
                _328 = all(p < params.mask_size);
            }
            else
            {
                _328 = _320;
            }
            if (_328)
            {
                age = fast::min(spvDescriptorSet0.prev_mask.read(uint2(p), 0).y + 0.0039215688593685626983642578125, 1.0);
            }
        }
    }
    spvDescriptorSet0.dest.write(float4(near, age, 0.0, 0.0), uint2(b));
}

