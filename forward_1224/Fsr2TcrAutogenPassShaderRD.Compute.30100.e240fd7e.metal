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

struct cbGenerateReactive_t
{
    float fTcThreshold;
    float fTcScale;
    float fReactiveScale;
    float fReactiveMax;
};

struct spvDescriptorSetBuffer0
{
    sampler s_PointClamp [[id(0)]];
    sampler s_LinearClamp [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> r_input_opaque_only [[id(0)]];
    texture2d<float> r_input_color_jittered [[id(1)]];
    texture2d<float> r_input_motion_vectors [[id(2)]];
    texture2d<float> r_input_prev_color_pre_alpha [[id(3)]];
    texture2d<float> r_input_prev_color_post_alpha [[id(4)]];
    texture2d<float> r_reactive_mask [[id(5)]];
    texture2d<float> r_transparency_and_composition_mask [[id(6)]];
    texture2d<float, access::write> rw_output_autoreactive [[id(7)]];
    texture2d<float, access::write> rw_output_autocomposition [[id(8)]];
    texture2d<float, access::write> rw_output_prev_color_pre_alpha [[id(9)]];
    texture2d<float, access::write> rw_output_prev_color_post_alpha [[id(10)]];
    constant cbFSR2_t* cbFSR2 [[id(11)]];
    constant cbGenerateReactive_t* cbGenerateReactive [[id(12)]];
    texture2d<float> r_input_depth [[id(13)]];
};

static inline __attribute__((always_inline))
int2 RenderSize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iRenderSize;
}

static inline __attribute__((always_inline))
float LoadInputDepth(thread const int2& iPxPos, texture2d<float> r_input_depth)
{
    return r_input_depth.read(uint2(iPxPos), 0).x;
}

static inline __attribute__((always_inline))
float2 derive_motion_vector(thread const float2& uv, thread const float& depth, thread const float4x4& reprojection_matrix)
{
    float4 previous_pos_ndc = reprojection_matrix * float4((uv * 2.0) - float2(1.0), (depth * 2.0) - 1.0, 1.0);
    return (float2(0.5) + ((previous_pos_ndc.xy / float2(previous_pos_ndc.w)) * 0.5)) - uv;
}

static inline __attribute__((always_inline))
float2 MotionVectorScale(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fMotionVectorScale;
}

static inline __attribute__((always_inline))
float2 LoadInputMotionVector(thread const int2& iPxDilatedMotionVectorPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_depth, texture2d<float> r_input_motion_vectors)
{
    float2 fSrcMotionVector = r_input_motion_vectors.read(uint2(iPxDilatedMotionVectorPos), 0).xy;
    bool bInvalidMotionVector = all(fSrcMotionVector <= float2(-1.0));
    if (bInvalidMotionVector)
    {
        int2 param = iPxDilatedMotionVectorPos;
        float fSrcDepth = LoadInputDepth(param, r_input_depth);
        float2 fUv = (float2(iPxDilatedMotionVectorPos) + float2(0.5)) / float2(RenderSize(cbFSR2));
        float2 param_1 = fUv;
        float param_2 = fSrcDepth;
        float4x4 param_3 = cbFSR2.mReprojectionMatrix;
        fSrcMotionVector = derive_motion_vector(param_1, param_2, param_3);
    }
    float2 fUvMotionVector = fSrcMotionVector * MotionVectorScale(cbFSR2);
    return fUvMotionVector;
}

static inline __attribute__((always_inline))
float3 LoadOpaqueOnly(thread const int2& iPxPos, texture2d<float> r_input_opaque_only)
{
    return r_input_opaque_only.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float3 LoadInputColor(thread const int2& iPxPos, texture2d<float> r_input_color_jittered)
{
    return r_input_color_jittered.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float3 LoadPrevPreAlpha(thread const int2& iPxPos, texture2d<float> r_input_prev_color_pre_alpha)
{
    return r_input_prev_color_pre_alpha.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float3 LoadPrevPostAlpha(thread const int2& iPxPos, texture2d<float> r_input_prev_color_post_alpha)
{
    return r_input_prev_color_post_alpha.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float3 RGBToYCoCg(thread const float3& fRgb)
{
    float3 fYCoCg = float3(((0.25 * fRgb.x) + (0.5 * fRgb.y)) + (0.25 * fRgb.z), (0.5 * fRgb.x) - (0.5 * fRgb.z), (((-0.25) * fRgb.x) + (0.5 * fRgb.y)) - (0.25 * fRgb.z));
    return fYCoCg;
}

static inline __attribute__((always_inline))
float ffxSaturate(thread const float& x)
{
    return fast::clamp(x, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float ComputeAutoTC_02(thread const int2& uDispatchThreadId, thread const int2& iPrevIdx, texture2d<float> r_input_color_jittered, texture2d<float> r_input_opaque_only, texture2d<float> r_input_prev_color_pre_alpha, texture2d<float> r_input_prev_color_post_alpha)
{
    int2 param = uDispatchThreadId;
    float3 colorPreAlpha = LoadOpaqueOnly(param, r_input_opaque_only);
    int2 param_1 = uDispatchThreadId;
    float3 colorPostAlpha = LoadInputColor(param_1, r_input_color_jittered);
    int2 param_2 = iPrevIdx;
    float3 colorPrevPreAlpha = LoadPrevPreAlpha(param_2, r_input_prev_color_pre_alpha);
    int2 param_3 = iPrevIdx;
    float3 colorPrevPostAlpha = LoadPrevPostAlpha(param_3, r_input_prev_color_post_alpha);
    float3 param_4 = colorPreAlpha;
    colorPreAlpha = RGBToYCoCg(param_4);
    float3 param_5 = colorPostAlpha;
    colorPostAlpha = RGBToYCoCg(param_5);
    float3 param_6 = colorPrevPreAlpha;
    colorPrevPreAlpha = RGBToYCoCg(param_6);
    float3 param_7 = colorPrevPostAlpha;
    colorPrevPostAlpha = RGBToYCoCg(param_7);
    float3 colorDelta = colorPostAlpha - colorPreAlpha;
    float3 colorPrevDelta = colorPrevPostAlpha - colorPrevPreAlpha;
    bool hasAlpha = any(abs(colorDelta) > float3(0.00999999977648258209228515625));
    bool hadAlpha = any(abs(colorPrevDelta) > float3(0.00999999977648258209228515625));
    float3 delta = colorPostAlpha - colorPreAlpha;
    float3 deltaPrev = colorPrevPostAlpha - colorPrevPreAlpha;
    float3 X = colorPrevPreAlpha;
    float3 N = colorPreAlpha - colorPrevPreAlpha;
    float3 YAminusXA = colorPrevPostAlpha - colorPrevPreAlpha;
    float3 NminusNA = colorPostAlpha - colorPrevPostAlpha;
    float3 _503;
    if (hasAlpha || hadAlpha)
    {
        _503 = NminusNA / fast::max(float3(0.00999999977648258209228515625), N);
    }
    else
    {
        _503 = float3(0.0);
    }
    float3 A = _503;
    float retVal = fast::max(fast::max(A.x, A.y), A.z);
    float param_8 = retVal * length(colorPostAlpha - colorPrevPostAlpha);
    retVal = ffxSaturate(param_8);
    return retVal;
}

static inline __attribute__((always_inline))
float getTcThreshold(constant cbGenerateReactive_t& cbGenerateReactive)
{
    return cbGenerateReactive.fTcThreshold;
}

static inline __attribute__((always_inline))
float ComputeAutoTC_01(thread const int2& uDispatchThreadId, thread const int2& iPrevIdx, texture2d<float> r_input_color_jittered, texture2d<float> r_input_opaque_only, texture2d<float> r_input_prev_color_pre_alpha, texture2d<float> r_input_prev_color_post_alpha, constant cbGenerateReactive_t& cbGenerateReactive)
{
    int2 param = uDispatchThreadId;
    float3 colorPreAlpha = LoadOpaqueOnly(param, r_input_opaque_only);
    int2 param_1 = uDispatchThreadId;
    float3 colorPostAlpha = LoadInputColor(param_1, r_input_color_jittered);
    int2 param_2 = iPrevIdx;
    float3 colorPrevPreAlpha = LoadPrevPreAlpha(param_2, r_input_prev_color_pre_alpha);
    int2 param_3 = iPrevIdx;
    float3 colorPrevPostAlpha = LoadPrevPostAlpha(param_3, r_input_prev_color_post_alpha);
    float3 param_4 = colorPreAlpha;
    colorPreAlpha = RGBToYCoCg(param_4);
    float3 param_5 = colorPostAlpha;
    colorPostAlpha = RGBToYCoCg(param_5);
    float3 param_6 = colorPrevPreAlpha;
    colorPrevPreAlpha = RGBToYCoCg(param_6);
    float3 param_7 = colorPrevPostAlpha;
    colorPrevPostAlpha = RGBToYCoCg(param_7);
    float3 colorDeltaCurr = colorPostAlpha - colorPreAlpha;
    float3 colorDeltaPrev = colorPrevPostAlpha - colorPrevPreAlpha;
    bool hasAlpha = any(abs(colorDeltaCurr) > float3(0.00999999977648258209228515625));
    bool hadAlpha = any(abs(colorDeltaPrev) > float3(0.00999999977648258209228515625));
    float3 X = colorPreAlpha;
    float3 Y = colorPostAlpha;
    float3 Z = colorPrevPreAlpha;
    float3 W = colorPrevPostAlpha;
    float param_8 = dot(abs(abs(Y - X) - abs(W - Z)), float3(1.0));
    float retVal = ffxSaturate(param_8);
    retVal = (retVal < getTcThreshold(cbGenerateReactive)) ? 0.0 : 1.0;
    return retVal;
}

static inline __attribute__((always_inline))
float ComputeTransparencyAndComposition(thread const int2& uDispatchThreadId, thread const int2& iPrevIdx, texture2d<float> r_input_color_jittered, texture2d<float> r_input_opaque_only, texture2d<float> r_input_prev_color_pre_alpha, texture2d<float> r_input_prev_color_post_alpha, constant cbGenerateReactive_t& cbGenerateReactive)
{
    int2 param = uDispatchThreadId;
    int2 param_1 = iPrevIdx;
    float retVal = ComputeAutoTC_02(param, param_1, r_input_color_jittered, r_input_opaque_only, r_input_prev_color_pre_alpha, r_input_prev_color_post_alpha);
    if (retVal > 0.00999999977648258209228515625)
    {
        int2 param_2 = uDispatchThreadId;
        int2 param_3 = iPrevIdx;
        retVal = ComputeAutoTC_01(param_2, param_3, r_input_color_jittered, r_input_opaque_only, r_input_prev_color_pre_alpha, r_input_prev_color_post_alpha, cbGenerateReactive);
    }
    return retVal;
}

static inline __attribute__((always_inline))
float computeAlphaEdge(thread const int2& curPos, thread const int2& prevPos, texture2d<float> r_input_color_jittered, texture2d<float> r_input_opaque_only, texture2d<float> r_input_prev_color_pre_alpha, texture2d<float> r_input_prev_color_post_alpha)
{
    int i = 0;
    spvUnsafeArray<float, 9> lum;
    for (int y = -1; y < 2; y++)
    {
        for (int x = -1; x < 2; x++)
        {
            int2 param = curPos + int2(x, y);
            int2 param_1 = curPos + int2(x, y);
            float3 curCol = abs(LoadInputColor(param, r_input_color_jittered) - LoadOpaqueOnly(param_1, r_input_opaque_only));
            int2 param_2 = prevPos + int2(x, y);
            int2 param_3 = prevPos + int2(x, y);
            float3 prevCol = abs(LoadPrevPostAlpha(param_2, r_input_prev_color_post_alpha) - LoadPrevPreAlpha(param_3, r_input_prev_color_pre_alpha));
            int _694 = i;
            i = _694 + 1;
            lum[_694] = length(curCol - prevCol);
        }
    }
    float gradX = abs(lum[3] - lum[4]) * abs(lum[5] - lum[4]);
    float gradY = abs(lum[1] - lum[4]) * abs(lum[7] - lum[4]);
    return sqrt(sqrt(gradX * gradY));
}

static inline __attribute__((always_inline))
float computeSolidEdge(thread const int2& curPos, thread const int2& prevPos, texture2d<float> r_input_opaque_only, texture2d<float> r_input_prev_color_pre_alpha)
{
    int i = 0;
    spvUnsafeArray<float, 9> lum;
    for (int y = -1; y < 2; y++)
    {
        for (int x = -1; x < 2; x++)
        {
            int2 param = curPos + int2(x, y);
            float3 curCol = LoadOpaqueOnly(param, r_input_opaque_only);
            int2 param_1 = prevPos + int2(x, y);
            float3 prevCol = LoadPrevPreAlpha(param_1, r_input_prev_color_pre_alpha);
            int _591 = i;
            i = _591 + 1;
            lum[_591] = length(curCol - prevCol);
        }
    }
    float gradX = abs(lum[3] - lum[4]) * abs(lum[5] - lum[4]);
    float gradY = abs(lum[1] - lum[4]) * abs(lum[7] - lum[4]);
    return sqrt(sqrt(gradX * gradY));
}

static inline __attribute__((always_inline))
float ComputeReactive(thread const int2& uDispatchThreadId, thread const int2& iPrevIdx, texture2d<float> r_input_color_jittered, texture2d<float> r_input_opaque_only, texture2d<float> r_input_prev_color_pre_alpha, texture2d<float> r_input_prev_color_post_alpha)
{
    float retVal = 0.0;
    int2 param = uDispatchThreadId;
    int2 param_1 = iPrevIdx;
    float alphaEdge = computeAlphaEdge(param, param_1, r_input_color_jittered, r_input_opaque_only, r_input_prev_color_pre_alpha, r_input_prev_color_post_alpha);
    int2 param_2 = uDispatchThreadId;
    int2 param_3 = iPrevIdx;
    float opaqueEdge = computeSolidEdge(param_2, param_3, r_input_opaque_only, r_input_prev_color_pre_alpha);
    float param_4 = alphaEdge - opaqueEdge;
    retVal = ffxSaturate(param_4);
    return retVal;
}

static inline __attribute__((always_inline))
float LoadReactiveMask(thread const int2& iPxPos, texture2d<float> r_reactive_mask)
{
    return fast::min(r_reactive_mask.read(uint2(iPxPos), 0).x, 0.89999997615814208984375);
}

static inline __attribute__((always_inline))
float ffxMax(thread const float& x, thread const float& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float LoadTransparencyAndCompositionMask(thread const uint2& iPxPos, texture2d<float> r_transparency_and_composition_mask)
{
    return r_transparency_and_composition_mask.read(uint2(int2(iPxPos)), 0).x;
}

static inline __attribute__((always_inline))
void StoreAutoReactive(thread const int2& iPxPos, thread const float2& fReactive, texture2d<float, access::write> rw_output_autoreactive, texture2d<float, access::write> rw_output_autocomposition)
{
    rw_output_autoreactive.write(float4(fReactive.x, 0.0, 0.0, 0.0), uint2(iPxPos));
    rw_output_autocomposition.write(float4(fReactive.y, 0.0, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void StorePrevPreAlpha(thread const int2& iPxPos, thread const float3& color, texture2d<float, access::write> rw_output_prev_color_pre_alpha)
{
    rw_output_prev_color_pre_alpha.write(float4(color, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void StorePrevPostAlpha(thread const int2& iPxPos, thread const float3& color, texture2d<float, access::write> rw_output_prev_color_post_alpha)
{
    rw_output_prev_color_post_alpha.write(float4(color, 0.0), uint2(iPxPos));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 uDispatchThreadId = int2(gl_GlobalInvocationID.xy);
    float2 fUv = (float2(uDispatchThreadId) + float2(0.5)) / float2(RenderSize((*spvDescriptorSet1.cbFSR2)));
    int2 param = uDispatchThreadId;
    float2 fPrevUV = fUv + LoadInputMotionVector(param, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.r_input_depth, spvDescriptorSet1.r_input_motion_vectors);
    int2 iPrevIdx = int2((fPrevUV * float2(RenderSize((*spvDescriptorSet1.cbFSR2)))) - float2(0.5));
    int2 param_1 = uDispatchThreadId;
    float3 colorPreAlpha = LoadOpaqueOnly(param_1, spvDescriptorSet1.r_input_opaque_only);
    int2 param_2 = uDispatchThreadId;
    float3 colorPostAlpha = LoadInputColor(param_2, spvDescriptorSet1.r_input_color_jittered);
    float2 outReactiveMask = float2(0.0);
    int2 param_3 = uDispatchThreadId;
    int2 param_4 = iPrevIdx;
    outReactiveMask.y = ComputeTransparencyAndComposition(param_3, param_4, spvDescriptorSet1.r_input_color_jittered, spvDescriptorSet1.r_input_opaque_only, spvDescriptorSet1.r_input_prev_color_pre_alpha, spvDescriptorSet1.r_input_prev_color_post_alpha, (*spvDescriptorSet1.cbGenerateReactive));
    if (outReactiveMask.y > 0.5)
    {
        int2 param_5 = uDispatchThreadId;
        int2 param_6 = iPrevIdx;
        outReactiveMask.x = ComputeReactive(param_5, param_6, spvDescriptorSet1.r_input_color_jittered, spvDescriptorSet1.r_input_opaque_only, spvDescriptorSet1.r_input_prev_color_pre_alpha, spvDescriptorSet1.r_input_prev_color_post_alpha);
        outReactiveMask.x *= (*spvDescriptorSet1.cbGenerateReactive).fReactiveScale;
        float _828;
        if (outReactiveMask.x < (*spvDescriptorSet1.cbGenerateReactive).fReactiveMax)
        {
            _828 = outReactiveMask.x;
        }
        else
        {
            _828 = (*spvDescriptorSet1.cbGenerateReactive).fReactiveMax;
        }
        outReactiveMask.x = _828;
    }
    outReactiveMask.y *= (*spvDescriptorSet1.cbGenerateReactive).fTcScale;
    int2 param_7 = uDispatchThreadId;
    float param_8 = outReactiveMask.x;
    float param_9 = LoadReactiveMask(param_7, spvDescriptorSet1.r_reactive_mask);
    outReactiveMask.x = ffxMax(param_8, param_9);
    uint2 param_10 = uint2(uDispatchThreadId);
    float param_11 = outReactiveMask.y;
    float param_12 = LoadTransparencyAndCompositionMask(param_10, spvDescriptorSet1.r_transparency_and_composition_mask);
    outReactiveMask.y = ffxMax(param_11, param_12);
    int2 param_13 = uDispatchThreadId;
    float2 param_14 = outReactiveMask;
    StoreAutoReactive(param_13, param_14, spvDescriptorSet1.rw_output_autoreactive, spvDescriptorSet1.rw_output_autocomposition);
    int2 param_15 = uDispatchThreadId;
    float3 param_16 = colorPreAlpha;
    StorePrevPreAlpha(param_15, param_16, spvDescriptorSet1.rw_output_prev_color_pre_alpha);
    int2 param_17 = uDispatchThreadId;
    float3 param_18 = colorPostAlpha;
    StorePrevPostAlpha(param_17, param_18, spvDescriptorSet1.rw_output_prev_color_post_alpha);
}

