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

struct Params
{
    int2 screen_size;
    float camera_z_far;
    float camera_z_near;
    uint vertical;
    uint orthogonal;
    float unit_size;
    float scale;
    float depth_scale;
    float uv_scale_x;
    float uv_scale_y;
    uint pad;
    int4 region;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_image [[id(0)]];
    sampler source_imageSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float> source_depth [[id(0)]];
    sampler source_depthSmplr [[id(1)]];
};

constant spvUnsafeArray<float2, 6> _95 = spvUnsafeArray<float2, 6>({ float2(0.560478985309600830078125, 0.0), float2(0.077180199325084686279296875, 0.07999999821186065673828125), float2(0.082190401852130889892578125, 0.319999992847442626953125), float2(0.036389999091625213623046875, 0.7200000286102294921875), float2(0.01928309909999370574951171875, 1.2799999713897705078125), float2(0.0047169099561870098114013671875, 2.0) });
constant spvUnsafeArray<float4, 6> _147 = spvUnsafeArray<float4, 6>({ float4(0.560478985309600830078125, 0.669085979461669921875, 0.784727990627288818359375, 0.0), float4(0.077180199325084686279296875, 0.113490998744964599609375, 0.0793803036212921142578125, 0.07999999821186065673828125), float4(0.082190401852130889892578125, 0.035860799252986907958984375, 0.0209260992705821990966796875, 0.319999992847442626953125), float4(0.036389999091625213623046875, 0.013099900446832180023193359375, 0.006436849944293498992919921875, 0.7200000286102294921875), float4(0.01928309909999370574951171875, 0.00282018003053963184356689453125, 0.0008421399979852139949798583984375, 1.2799999713897705078125), float4(0.0047169099561870098114013671875, 0.00018477099365554749965667724609375, 5.0756498239934444427490234375e-05, 2.0) });

static inline __attribute__((always_inline))
void do_filter(thread float3& color_accum, thread float3& divisor, thread const float2& uv, thread const float2& _step, thread const bool& p_skin, texture2d<float> source_image, sampler source_imageSmplr, constant Params& params)
{
    float2 texel = float2(1.0) / float2(int2(source_image.get_width(), source_image.get_height()));
    float2 region_min = (float2(params.region.xy) + float2(0.5)) * texel;
    float2 region_max = (float2(params.region.zw) - float2(0.5)) * texel;
    float3 w;
    for (int i = 1; i < 6; i++)
    {
        float2 offset = fast::clamp(uv + (_step * _95[i].y), region_min, region_max);
        float4 color = source_image.sample(source_imageSmplr, offset, level(0.0));
        if (abs(color.w) < 0.001000000047497451305389404296875)
        {
            break;
        }
        if (p_skin)
        {
            w = _147[i].xyz;
        }
        else
        {
            w = float3(_95[i].x);
        }
        color_accum += (color.xyz * w);
        divisor += w;
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy) + params.region.xy;
    if (any(ssC >= params.region.zw))
    {
        return;
    }
    float2 uv = ((float2(ssC) + float2(0.5)) / float2(params.screen_size)) * float2(params.uv_scale_x, params.uv_scale_y);
    float4 base_color = spvDescriptorSet0.source_image.sample(spvDescriptorSet0.source_imageSmplr, uv, level(0.0));
    float strength = abs(base_color.w);
    if (strength > 0.0)
    {
        float2 dir = (params.vertical != 0u) ? float2(0.0, 1.0) : float2(1.0, 0.0);
        float depth = (spvDescriptorSet2.source_depth.sample(spvDescriptorSet2.source_depthSmplr, uv, level(0.0)).x * 2.0) - 1.0;
        float depth_scale;
        if (params.orthogonal != 0u)
        {
            depth = (-((depth * (params.camera_z_far - params.camera_z_near)) - (params.camera_z_far + params.camera_z_near))) / 2.0;
            depth_scale = params.unit_size;
        }
        else
        {
            depth = ((2.0 * params.camera_z_near) * params.camera_z_far) / ((params.camera_z_far + params.camera_z_near) + (depth * (params.camera_z_far - params.camera_z_near)));
            depth_scale = params.unit_size / depth;
        }
        float scale = mix(params.scale, depth_scale, params.depth_scale);
        float2 _step = dir * scale;
        _step *= strength;
        _step /= float2(3.0);
        _step *= float2(params.uv_scale_x, params.uv_scale_y);
        bool skin = base_color.w < 0.0;
        float3 divisor;
        if (skin)
        {
            divisor = float3(0.560478985309600830078125, 0.669085979461669921875, 0.784727990627288818359375);
        }
        else
        {
            divisor = float3(0.560478985309600830078125);
        }
        float3 color = base_color.xyz * divisor;
        float3 param = color;
        float3 param_1 = divisor;
        float2 param_2 = uv;
        float2 param_3 = _step;
        bool param_4 = skin;
        do_filter(param, param_1, param_2, param_3, param_4, spvDescriptorSet0.source_image, spvDescriptorSet0.source_imageSmplr, params);
        color = param;
        divisor = param_1;
        float3 param_5 = color;
        float3 param_6 = divisor;
        float2 param_7 = uv;
        float2 param_8 = -_step;
        bool param_9 = skin;
        do_filter(param_5, param_6, param_7, param_8, param_9, spvDescriptorSet0.source_image, spvDescriptorSet0.source_imageSmplr, params);
        color = param_5;
        divisor = param_6;
        float3 _365 = color / divisor;
        base_color.x = _365.x;
        base_color.y = _365.y;
        base_color.z = _365.z;
    }
    spvDescriptorSet1.dest_image.write(base_color, uint2(ssC));
}

