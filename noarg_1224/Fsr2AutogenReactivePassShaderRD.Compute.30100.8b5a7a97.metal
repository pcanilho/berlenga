#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct cbGenerateReactive_t
{
    float scale;
    float threshold;
    float binaryValue;
    uint flags;
};

struct cbFSR2_t
{
    int2 iRenderSize;
    int2 iMaxRenderSize;
    int2 iDisplaySize;
    int2 iInputColorResourceDimensions;
    int2 iLumaMipDimensions;
    int iLumaMipLevelToUse;
    int iFrameIndex;
    float4 fDeviceToViewDepth;
    float2 fJitter;
    float2 fMotionVectorScale;
    float2 fDownscaleFactor;
    float2 fMotionVectorJitterCancellation;
    float fPreExposure;
    float fPreviousFramePreExposure;
    float fTanHalfFOV;
    float fJitterSequenceLength;
    float fDeltaTime;
    float fDynamicResChangeFactor;
    float fViewSpaceToMetersFactor;
    float fPad;
    float4x4 mReprojectionMatrix;
};

static inline __attribute__((always_inline))
float3 LoadOpaqueOnly(thread const short2& iPxPos, texture2d<float> r_input_opaque_only)
{
    return r_input_opaque_only.read(uint2(int2(iPxPos)), 0).xyz;
}

static inline __attribute__((always_inline))
float3 LoadInputColor(thread const int2& iPxPos, texture2d<float> r_input_color_jittered)
{
    return r_input_color_jittered.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float ffxMax(thread const float& x, thread const float& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float3 Tonemap(thread const float3& fRgb)
{
    float param = 0.0;
    float param_1 = fRgb.x;
    float param_2 = fRgb.y;
    float param_3 = fRgb.z;
    float param_4 = ffxMax(param, param_1);
    float param_5 = ffxMax(param_2, param_3);
    return fRgb / float3(ffxMax(param_4, param_5) + 1.0);
}

static inline __attribute__((always_inline))
float3 InverseTonemap(thread const float3& fRgb)
{
    float param = fRgb.y;
    float param_1 = fRgb.z;
    float param_2 = fRgb.x;
    float param_3 = ffxMax(param, param_1);
    float param_4 = 1.5266243281075730919837951660156e-05;
    float param_5 = 1.0 - ffxMax(param_2, param_3);
    return fRgb / float3(ffxMax(param_4, param_5));
}

kernel void main0(constant cbGenerateReactive_t& cbGenerateReactive [[buffer(0)]], texture2d<float> r_input_opaque_only [[texture(0)]], texture2d<float> r_input_color_jittered [[texture(1)]], texture2d<float, access::write> rw_output_autoreactive [[texture(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint2 uDispatchThreadId = gl_GlobalInvocationID.xy;
    short2 param = short2(ushort2(uDispatchThreadId));
    float3 ColorPreAlpha = LoadOpaqueOnly(param, r_input_opaque_only);
    int2 param_1 = int2(short2(ushort2(uDispatchThreadId)));
    float3 ColorPostAlpha = LoadInputColor(param_1, r_input_color_jittered);
    if ((cbGenerateReactive.flags & 1u) != 0u)
    {
        float3 param_2 = ColorPreAlpha;
        ColorPreAlpha = Tonemap(param_2);
        float3 param_3 = ColorPostAlpha;
        ColorPostAlpha = Tonemap(param_3);
    }
    if ((cbGenerateReactive.flags & 2u) != 0u)
    {
        float3 param_4 = ColorPreAlpha;
        ColorPreAlpha = InverseTonemap(param_4);
        float3 param_5 = ColorPostAlpha;
        ColorPostAlpha = InverseTonemap(param_5);
    }
    float out_reactive_value = 0.0;
    float3 delta = abs(ColorPostAlpha - ColorPreAlpha);
    float _173;
    if ((cbGenerateReactive.flags & 8u) != 0u)
    {
        _173 = fast::max(delta.x, fast::max(delta.y, delta.z));
    }
    else
    {
        _173 = length(delta);
    }
    out_reactive_value = _173;
    out_reactive_value *= cbGenerateReactive.scale;
    float _198;
    if ((cbGenerateReactive.flags & 4u) != 0u)
    {
        float _206;
        if (out_reactive_value < cbGenerateReactive.threshold)
        {
            _206 = 0.0;
        }
        else
        {
            _206 = cbGenerateReactive.binaryValue;
        }
        _198 = _206;
    }
    else
    {
        _198 = out_reactive_value;
    }
    out_reactive_value = _198;
    rw_output_autoreactive.write(float4(out_reactive_value), uint2(int2(uDispatchThreadId)));
}

