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

constant spvUnsafeArray<float2, 13> _116 = spvUnsafeArray<float2, 13>({ float2(0.530605018138885498046875, 0.0), float2(0.02114119939506053924560546875, 0.02083330042660236358642578125), float2(0.0402784012258052825927734375, 0.08333329856395721435546875), float2(0.04935880005359649658203125, 0.1875), float2(0.0410172007977962493896484375, 0.3333329856395721435546875), float2(0.026364199817180633544921875, 0.52083301544189453125), float2(0.0179239995777606964111328125, 0.75), float2(0.012849600054323673248291015625, 1.02083003520965576171875), float2(0.00943890027701854705810546875, 1.33333003520965576171875), float2(0.0070097600109875202178955078125, 1.6875), float2(0.0050036399625241756439208984375, 2.0833299160003662109375), float2(0.00333804008550941944122314453125, 2.5208299160003662109375), float2(0.000973794027231633663177490234375, 3.0) });
constant spvUnsafeArray<float4, 13> _189 = spvUnsafeArray<float4, 13>({ float4(0.530605018138885498046875, 0.613514006137847900390625, 0.73960101604461669921875, 0.0), float4(0.02114119939506053924560546875, 0.0459286011755466461181640625, 0.037819601595401763916015625, 0.02083330042660236358642578125), float4(0.0402784012258052825927734375, 0.0657244026660919189453125, 0.046310000121593475341796875, 0.08333329856395721435546875), float4(0.04935880005359649658203125, 0.036772601306438446044921875, 0.02194849960505962371826171875, 0.1875), float4(0.0410172007977962493896484375, 0.019989900290966033935546875, 0.011848100461065769195556640625, 0.3333329856395721435546875), float4(0.026364199817180633544921875, 0.0119714997708797454833984375, 0.006845979951322078704833984375, 0.52083301544189453125), float4(0.0179239995777606964111328125, 0.0071169100701808929443359375, 0.00347194005735218524932861328125, 0.75), float4(0.012849600054323673248291015625, 0.0035632899962365627288818359375, 0.001320159994065761566162109375, 1.02083003520965576171875), float4(0.00943890027701854705810546875, 0.001391189987771213054656982421875, 0.0004165979917161166667938232421875, 1.33333003520965576171875), float4(0.0070097600109875202178955078125, 0.000493659987114369869232177734375, 0.0001519380020909011363983154296875, 1.6875), float4(0.0050036399625241756439208984375, 0.0002009400050155818462371826171875, 5.2884799515595659613609313964844e-05, 2.0833299160003662109375), float4(0.00333804008550941944122314453125, 7.8544297139160335063934326171875e-05, 1.2944999980391003191471099853516e-05, 2.5208299160003662109375), float4(0.000973794027231633663177490234375, 1.1186200026713777333498001098633e-05, 9.4343698719967505894601345062256e-07, 3.0) });

static inline __attribute__((always_inline))
void do_filter(thread float3& color_accum, thread float3& divisor, thread const float2& uv, thread const float2& _step, thread const bool& p_skin, texture2d<float> source_image, sampler source_imageSmplr, constant Params& params)
{
    float2 texel = float2(1.0) / float2(int2(source_image.get_width(), source_image.get_height()));
    float2 region_min = (float2(params.region.xy) + float2(0.5)) * texel;
    float2 region_max = (float2(params.region.zw) - float2(0.5)) * texel;
    float3 w;
    for (int i = 1; i < 13; i++)
    {
        float2 offset = fast::clamp(uv + (_step * _116[i].y), region_min, region_max);
        float4 color = source_image.sample(source_imageSmplr, offset, level(0.0));
        if (abs(color.w) < 0.001000000047497451305389404296875)
        {
            break;
        }
        if (p_skin)
        {
            w = _189[i].xyz;
        }
        else
        {
            w = float3(_116[i].x);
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
            divisor = float3(0.530605018138885498046875, 0.613514006137847900390625, 0.73960101604461669921875);
        }
        else
        {
            divisor = float3(0.530605018138885498046875);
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
        float3 _408 = color / divisor;
        base_color.x = _408.x;
        base_color.y = _408.y;
        base_color.z = _408.z;
    }
    spvDescriptorSet1.dest_image.write(base_color, uint2(ssC));
}

