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

constant spvUnsafeArray<float2, 9> _103 = spvUnsafeArray<float2, 9>({ float2(0.53634297847747802734375, 0.0), float2(0.032446198165416717529296875, 0.03125), float2(0.058241598308086395263671875, 0.125), float2(0.057105600833892822265625, 0.28125), float2(0.03473170101642608642578125, 0.5), float2(0.021630100905895233154296875, 0.78125), float2(0.014460899867117404937744140625, 1.125), float2(0.010038600303232669830322265625, 1.53125), float2(0.003173939883708953857421875, 2.0) });
constant spvUnsafeArray<float4, 9> _164 = spvUnsafeArray<float4, 9>({ float4(0.53634297847747802734375, 0.6246240139007568359375, 0.748866975307464599609375, 0.0), float4(0.032446198165416717529296875, 0.06567180156707763671875, 0.0532821007072925567626953125, 0.03125), float4(0.058241598308086395263671875, 0.0659959018230438232421875, 0.0411329008638858795166015625, 0.125), float4(0.057105600833892822265625, 0.028743200004100799560546875, 0.017284400761127471923828125, 0.28125), float4(0.03473170101642608642578125, 0.0151084996759891510009765625, 0.00871982984244823455810546875, 0.5), float4(0.021630100905895233154296875, 0.00794618017971515655517578125, 0.00376990996301174163818359375, 0.78125), float4(0.014460899867117404937744140625, 0.00317269004881381988525390625, 0.001063990057446062564849853515625, 1.125), float4(0.010038600303232669830322265625, 0.000914679025299847126007080078125, 0.00027570201200433075428009033203125, 1.53125), float4(0.003173939883708953857421875, 0.00013482299982570111751556396484375, 3.7726898881373926997184753417969e-05, 2.0) });

static inline __attribute__((always_inline))
void do_filter(thread float3& color_accum, thread float3& divisor, thread const float2& uv, thread const float2& _step, thread const bool& p_skin, texture2d<float> source_image, sampler source_imageSmplr, constant Params& params)
{
    float2 texel = float2(1.0) / float2(int2(source_image.get_width(), source_image.get_height()));
    float2 region_min = (float2(params.region.xy) + float2(0.5)) * texel;
    float2 region_max = (float2(params.region.zw) - float2(0.5)) * texel;
    float3 w;
    for (int i = 1; i < 9; i++)
    {
        float2 offset = fast::clamp(uv + (_step * _103[i].y), region_min, region_max);
        float4 color = source_image.sample(source_imageSmplr, offset, level(0.0));
        if (abs(color.w) < 0.001000000047497451305389404296875)
        {
            break;
        }
        if (p_skin)
        {
            w = _164[i].xyz;
        }
        else
        {
            w = float3(_103[i].x);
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
            divisor = float3(0.53634297847747802734375, 0.6246240139007568359375, 0.748866975307464599609375);
        }
        else
        {
            divisor = float3(0.53634297847747802734375);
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
        float3 _382 = color / divisor;
        base_color.x = _382.x;
        base_color.y = _382.y;
        base_color.z = _382.z;
    }
    spvDescriptorSet1.dest_image.write(base_color, uint2(ssC));
}

