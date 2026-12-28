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

struct BilinearSamplingData
{
    spvUnsafeArray<int2, 4> iOffsets;
    spvUnsafeArray<float, 4> fWeights;
    int2 iBasePos;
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

struct spvDescriptorSetBuffer0
{
    sampler s_PointClamp [[id(0)]];
    sampler s_LinearClamp [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<uint> r_reconstructed_previous_nearest_depth [[id(0)]];
    texture2d<float> r_dilated_motion_vectors [[id(1)]];
    texture2d<float> r_dilatedDepth [[id(2)]];
    texture2d<float> r_reactive_mask [[id(3)]];
    texture2d<float> r_transparency_and_composition_mask [[id(4)]];
    texture2d<float> r_previous_dilated_motion_vectors [[id(5)]];
    texture2d<float> r_input_motion_vectors [[id(6)]];
    texture2d<float> r_input_color_jittered [[id(7)]];
    texture2d<float> r_input_depth [[id(8)]];
    texture2d<float> r_input_exposure [[id(9)]];
    texture2d<float, access::write> rw_dilated_reactive_masks [[id(10)]];
    texture2d<float, access::write> rw_prepared_input_color [[id(11)]];
    constant cbFSR2_t* cbFSR2 [[id(12)]];
};

static inline __attribute__((always_inline))
int2 RenderSize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iRenderSize;
}

static inline __attribute__((always_inline))
float2 LoadDilatedMotionVector(thread const int2& iPxInput, texture2d<float> r_dilated_motion_vectors)
{
    return r_dilated_motion_vectors.read(uint2(iPxInput), 0).xy;
}

static inline __attribute__((always_inline))
int2 DisplaySize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iDisplaySize;
}

static inline __attribute__((always_inline))
float LoadDilatedDepth(thread const int2& iPxInput, texture2d<float> r_dilatedDepth)
{
    return r_dilatedDepth.read(uint2(iPxInput), 0).x;
}

static inline __attribute__((always_inline))
float LoadInputDepth(thread const int2& iPxPos, texture2d<float> r_input_depth)
{
    return r_input_depth.read(uint2(iPxPos), 0).x;
}

static inline __attribute__((always_inline))
float4 DeviceToViewSpaceTransformFactors(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fDeviceToViewDepth;
}

static inline __attribute__((always_inline))
float GetViewSpaceDepth(thread const float& fDeviceDepth, constant cbFSR2_t& cbFSR2)
{
    float4 fDeviceToViewDepth = DeviceToViewSpaceTransformFactors(cbFSR2);
    return fDeviceToViewDepth.y / (fDeviceDepth - fDeviceToViewDepth.x);
}

static inline __attribute__((always_inline))
float2 ffxFract(thread const float2& x)
{
    return fract(x);
}

static inline __attribute__((always_inline))
BilinearSamplingData GetBilinearSamplingData(thread const float2& fUv, thread const int2& iSize)
{
    float2 fPxSample = (fUv * float2(iSize)) - float2(0.5);
    BilinearSamplingData data;
    data.iBasePos = int2(floor(fPxSample));
    float2 param = fPxSample;
    float2 fPxFrac = ffxFract(param);
    data.iOffsets[0] = int2(0);
    data.iOffsets[1] = int2(1, 0);
    data.iOffsets[2] = int2(0, 1);
    data.iOffsets[3] = int2(1);
    data.fWeights[0] = (1.0 - fPxFrac.x) * (1.0 - fPxFrac.y);
    data.fWeights[1] = fPxFrac.x * (1.0 - fPxFrac.y);
    data.fWeights[2] = (1.0 - fPxFrac.x) * fPxFrac.y;
    data.fWeights[3] = fPxFrac.x * fPxFrac.y;
    return data;
}

static inline __attribute__((always_inline))
bool IsOnScreen(thread const int2& pos, thread const int2& size)
{
    return all(uint2(pos) < uint2(size));
}

static inline __attribute__((always_inline))
float LoadReconstructedPrevDepth(thread const int2& iPxPos, texture2d<uint> r_reconstructed_previous_nearest_depth)
{
    return as_type<float>(r_reconstructed_previous_nearest_depth.read(uint2(iPxPos), 0).x);
}

static inline __attribute__((always_inline))
float ffxMin(thread const float& x, thread const float& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
float2 ComputeNdc(thread const float2& fPxPos, thread const int2& iSize)
{
    return ((fPxPos / float2(iSize)) * float2(2.0, -2.0)) + float2(-1.0, 1.0);
}

static inline __attribute__((always_inline))
float3 GetViewSpacePosition(thread const int2& iViewportPos, thread const int2& iViewportSize, thread const float& fDeviceDepth, constant cbFSR2_t& cbFSR2)
{
    float4 fDeviceToViewDepth = DeviceToViewSpaceTransformFactors(cbFSR2);
    float param = fDeviceDepth;
    float Z = GetViewSpaceDepth(param, cbFSR2);
    float2 param_1 = float2(iViewportPos);
    int2 param_2 = iViewportSize;
    float2 fNdcPos = ComputeNdc(param_1, param_2);
    float X = (fDeviceToViewDepth.z * fNdcPos.x) * Z;
    float Y = (fDeviceToViewDepth.w * fNdcPos.y) * Z;
    return float3(X, Y, Z);
}

static inline __attribute__((always_inline))
float ffxMax(thread const float& x, thread const float& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float ffxSaturate(thread const float& x)
{
    return fast::clamp(x, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float ffxLerp(thread const float& x, thread const float& y, thread const float& t)
{
    return mix(x, y, t);
}

static inline __attribute__((always_inline))
float ffxPow(thread const float& x, thread const float& y)
{
    return powr(x, y);
}

static inline __attribute__((always_inline))
float ComputeDepthClip(thread const float2& fUvSample, thread const float& fCurrentDepthSample, constant cbFSR2_t& cbFSR2, texture2d<uint> r_reconstructed_previous_nearest_depth)
{
    float param = fCurrentDepthSample;
    float fCurrentDepthViewSpace = GetViewSpaceDepth(param, cbFSR2);
    float2 param_1 = fUvSample;
    int2 param_2 = RenderSize(cbFSR2);
    BilinearSamplingData bilinearInfo = GetBilinearSamplingData(param_1, param_2);
    float fDilatedSum = 0.0;
    float fDepth = 0.0;
    float fWeightSum = 0.0;
    for (int iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++)
    {
        int2 iOffset = bilinearInfo.iOffsets[iSampleIndex];
        int2 iSamplePos = bilinearInfo.iBasePos + iOffset;
        int2 param_3 = iSamplePos;
        int2 param_4 = RenderSize(cbFSR2);
        if (IsOnScreen(param_3, param_4))
        {
            float fWeight = bilinearInfo.fWeights[iSampleIndex];
            if (fWeight > 0.00999999977648258209228515625)
            {
                int2 param_5 = iSamplePos;
                float fPrevDepthSample = LoadReconstructedPrevDepth(param_5, r_reconstructed_previous_nearest_depth);
                float param_6 = fPrevDepthSample;
                float fPrevNearestDepthViewSpace = GetViewSpaceDepth(param_6, cbFSR2);
                float fDepthDiff = fCurrentDepthViewSpace - fPrevNearestDepthViewSpace;
                if (fDepthDiff > 0.0)
                {
                    float param_7 = fPrevDepthSample;
                    float param_8 = fCurrentDepthSample;
                    float fPlaneDepth = ffxMin(param_7, param_8);
                    int2 param_9 = int2(float2(RenderSize(cbFSR2)) * 0.5);
                    int2 param_10 = RenderSize(cbFSR2);
                    float param_11 = fPlaneDepth;
                    float3 fCenter = GetViewSpacePosition(param_9, param_10, param_11, cbFSR2);
                    int2 param_12 = int2(0);
                    int2 param_13 = RenderSize(cbFSR2);
                    float param_14 = fPlaneDepth;
                    float3 fCorner = GetViewSpacePosition(param_12, param_13, param_14, cbFSR2);
                    float fHalfViewportWidth = length(float2(RenderSize(cbFSR2)));
                    float param_15 = fCurrentDepthViewSpace;
                    float param_16 = fPrevNearestDepthViewSpace;
                    float fDepthThreshold = ffxMax(param_15, param_16);
                    float Kfov = length(fCorner) / length(fCenter);
                    float fRequiredDepthSeparation = ((1.3699999726668465882539749145508e-05 * Kfov) * fHalfViewportWidth) * fDepthThreshold;
                    float param_17 = length(float2(RenderSize(cbFSR2))) / 2202.9072265625;
                    float fResolutionFactor = ffxSaturate(param_17);
                    float param_18 = 1.0;
                    float param_19 = 3.0;
                    float param_20 = fResolutionFactor;
                    float fPower = ffxLerp(param_18, param_19, param_20);
                    float param_21 = fRequiredDepthSeparation / fDepthDiff;
                    float param_22 = ffxSaturate(param_21);
                    float param_23 = fPower;
                    fDepth += (ffxPow(param_22, param_23) * fWeight);
                    fWeightSum += fWeight;
                }
            }
        }
    }
    float _936;
    if (fWeightSum > 0.0)
    {
        float param_24 = 1.0 - (fDepth / fWeightSum);
        _936 = ffxSaturate(param_24);
    }
    else
    {
        _936 = 0.0;
    }
    return _936;
}

static inline __attribute__((always_inline))
float EvaluateSurface(thread const int2& iPxPos, thread const float2& fMotionVector, constant cbFSR2_t& cbFSR2, texture2d<uint> r_reconstructed_previous_nearest_depth)
{
    int2 param = iPxPos + int2(0, -1);
    float param_1 = LoadReconstructedPrevDepth(param, r_reconstructed_previous_nearest_depth);
    float d0 = GetViewSpaceDepth(param_1, cbFSR2);
    int2 param_2 = iPxPos + int2(0);
    float param_3 = LoadReconstructedPrevDepth(param_2, r_reconstructed_previous_nearest_depth);
    float d1 = GetViewSpaceDepth(param_3, cbFSR2);
    int2 param_4 = iPxPos + int2(0, 1);
    float param_5 = LoadReconstructedPrevDepth(param_4, r_reconstructed_previous_nearest_depth);
    float d2 = GetViewSpaceDepth(param_5, cbFSR2);
    bool _1377 = (d0 - d1) > (d1 * 0.00999999977648258209228515625);
    bool _1386;
    if (_1377)
    {
        _1386 = (d1 - d2) > (d2 * 0.00999999977648258209228515625);
    }
    else
    {
        _1386 = _1377;
    }
    return 1.0 - float(_1386);
}

static inline __attribute__((always_inline))
float3 LoadInputColor(thread const int2& iPxPos, texture2d<float> r_input_color_jittered)
{
    return r_input_color_jittered.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float3 ffxMax(thread const float3& x, thread const float3& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float Exposure(texture2d<float> r_input_exposure)
{
    float exposure = r_input_exposure.read(uint2(int2(0)), 0).x;
    if (exposure == 0.0)
    {
        exposure = 1.0;
    }
    return exposure;
}

static inline __attribute__((always_inline))
float PreExposure(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fPreExposure;
}

static inline __attribute__((always_inline))
float3 PrepareRgb(thread float3& fRgb, thread const float& fExposure, thread const float& fPreExposure)
{
    fRgb /= float3(fPreExposure);
    fRgb *= fExposure;
    fRgb = fast::clamp(fRgb, float3(0.0), float3(65504.0));
    return fRgb;
}

static inline __attribute__((always_inline))
float3 RGBToYCoCg(thread const float3& fRgb)
{
    float3 fYCoCg = float3(((0.25 * fRgb.x) + (0.5 * fRgb.y)) + (0.25 * fRgb.z), (0.5 * fRgb.x) - (0.5 * fRgb.z), (((-0.25) * fRgb.x) + (0.5 * fRgb.y)) - (0.25 * fRgb.z));
    return fYCoCg;
}

static inline __attribute__((always_inline))
float3 ComputePreparedInputColor(thread const int2& iPxLrPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, texture2d<float> r_input_exposure)
{
    int2 param = iPxLrPos;
    float3 param_1 = float3(0.0);
    float3 param_2 = LoadInputColor(param, r_input_color_jittered);
    float3 fRgb = ffxMax(param_1, param_2);
    float3 param_3 = fRgb;
    float param_4 = Exposure(r_input_exposure);
    float param_5 = PreExposure(cbFSR2);
    float3 _1342 = PrepareRgb(param_3, param_4, param_5);
    fRgb = _1342;
    float3 param_6 = fRgb;
    float3 fPreparedYCoCg = RGBToYCoCg(param_6);
    return fPreparedYCoCg;
}

static inline __attribute__((always_inline))
void StorePreparedInputColor(thread const int2& iPxPos, thread const float4& fTonemapped, texture2d<float, access::write> rw_prepared_input_color)
{
    rw_prepared_input_color.write(fTonemapped, uint2(iPxPos));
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
int ffxMax(thread const int& x, thread const int& y)
{
    return max(x, y);
}

static inline __attribute__((always_inline))
int ffxMin(thread const int& x, thread const int& y)
{
    return min(x, y);
}

static inline __attribute__((always_inline))
int2 ClampLoad(thread const int2& iPxSample, thread const int2& iPxOffset, thread const int2& iTextureSize)
{
    int2 result = iPxSample + iPxOffset;
    int _547;
    if (iPxOffset.x < 0)
    {
        int param = result.x;
        int param_1 = 0;
        _547 = ffxMax(param, param_1);
    }
    else
    {
        _547 = result.x;
    }
    result.x = _547;
    int _563;
    if (iPxOffset.x > 0)
    {
        int param_2 = result.x;
        int param_3 = iTextureSize.x - 1;
        _563 = ffxMin(param_2, param_3);
    }
    else
    {
        _563 = result.x;
    }
    result.x = _563;
    int _582;
    if (iPxOffset.y < 0)
    {
        int param_4 = result.y;
        int param_5 = 0;
        _582 = ffxMax(param_4, param_5);
    }
    else
    {
        _582 = result.y;
    }
    result.y = _582;
    int _598;
    if (iPxOffset.y > 0)
    {
        int param_6 = result.y;
        int param_7 = iTextureSize.y - 1;
        _598 = ffxMin(param_6, param_7);
    }
    else
    {
        _598 = result.y;
    }
    result.y = _598;
    return result;
}

static inline __attribute__((always_inline))
float ComputeMotionDivergence(thread const int2& iPxPos, thread const int2& iPxInputMotionVectorSize, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_depth, texture2d<float> r_input_motion_vectors)
{
    float minconvergence = 1.0;
    int2 param = iPxPos;
    float2 fMotionVectorNucleus = LoadInputMotionVector(param, cbFSR2, r_input_depth, r_input_motion_vectors);
    float fNucleusVelocityLr = length(fMotionVectorNucleus * float2(RenderSize(cbFSR2)));
    float fMaxVelocityUv = length(fMotionVectorNucleus);
    if (fNucleusVelocityLr > 0.00999999977648258209228515625)
    {
        for (int y = -1; y <= 1; y++)
        {
            for (int x = -1; x <= 1; x++)
            {
                int2 param_1 = iPxPos;
                int2 param_2 = int2(x, y);
                int2 param_3 = iPxInputMotionVectorSize;
                int2 sp = ClampLoad(param_1, param_2, param_3);
                int2 param_4 = sp;
                float2 fMotionVector = LoadInputMotionVector(param_4, cbFSR2, r_input_depth, r_input_motion_vectors);
                float fVelocityUv = length(fMotionVector);
                float param_5 = fVelocityUv;
                float param_6 = fMaxVelocityUv;
                fMaxVelocityUv = ffxMax(param_5, param_6);
                float param_7 = fVelocityUv;
                float param_8 = fMaxVelocityUv;
                fVelocityUv = ffxMax(param_7, param_8);
                float param_9 = minconvergence;
                float param_10 = dot(fMotionVector / float2(fVelocityUv), fMotionVectorNucleus / float2(fVelocityUv));
                minconvergence = ffxMin(param_9, param_10);
            }
        }
    }
    float param_11 = 1.0 - minconvergence;
    float param_12 = fMaxVelocityUv / 0.00999999977648258209228515625;
    return ffxSaturate(param_11) * ffxSaturate(param_12);
}

static inline __attribute__((always_inline))
int2 MaxRenderSize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iMaxRenderSize;
}

static inline __attribute__((always_inline))
float2 ffxMin(thread const float2& x, thread const float2& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
float2 ffxMax(thread const float2& x, thread const float2& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float2 ClampUv(thread const float2& fUv, thread const int2& iTextureSize, thread const int2& iResourceSize)
{
    float2 fSampleLocation = fUv * float2(iTextureSize);
    float2 param = fSampleLocation;
    float2 param_1 = float2(iTextureSize) - float2(0.5);
    float2 param_2 = float2(0.5);
    float2 param_3 = ffxMin(param, param_1);
    float2 fClampedLocation = ffxMax(param_2, param_3);
    float2 fClampedUv = fClampedLocation / float2(iResourceSize);
    return fClampedUv;
}

static inline __attribute__((always_inline))
float2 SamplePreviousDilatedMotionVector(thread const float2& fUV, texture2d<float> r_previous_dilated_motion_vectors, sampler s_LinearClamp)
{
    return r_previous_dilated_motion_vectors.sample(s_LinearClamp, fUV, level(0.0)).xy;
}

static inline __attribute__((always_inline))
float ComputeTemporalMotionDivergence(thread const int2& iPxPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_dilated_motion_vectors, texture2d<float> r_previous_dilated_motion_vectors, sampler s_LinearClamp)
{
    float2 fUv = (float2(iPxPos) + float2(0.5)) / float2(RenderSize(cbFSR2));
    int2 param = iPxPos;
    float2 fMotionVector = LoadDilatedMotionVector(param, r_dilated_motion_vectors);
    float2 fReprojectedUv = fUv + fMotionVector;
    float2 param_1 = fReprojectedUv;
    int2 param_2 = RenderSize(cbFSR2);
    int2 param_3 = MaxRenderSize(cbFSR2);
    fReprojectedUv = ClampUv(param_1, param_2, param_3);
    float2 param_4 = fReprojectedUv;
    float2 fPrevMotionVector = SamplePreviousDilatedMotionVector(param_4, r_previous_dilated_motion_vectors, s_LinearClamp);
    float fPxDistance = length(fMotionVector * float2(DisplaySize(cbFSR2)));
    float _1149;
    if (fPxDistance > 1.0)
    {
        float param_5 = length(fPrevMotionVector) / length(fMotionVector);
        float param_6 = fPxDistance / 20.0;
        float param_7 = 3.0;
        float param_8 = ffxPow(param_6, param_7);
        float param_9 = 0.0;
        float param_10 = 1.0 - ffxSaturate(param_5);
        float param_11 = ffxSaturate(param_8);
        _1149 = ffxLerp(param_9, param_10, param_11);
    }
    else
    {
        _1149 = 0.0;
    }
    return _1149;
}

static inline __attribute__((always_inline))
float ViewSpaceToMetersFactor(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fViewSpaceToMetersFactor;
}

static inline __attribute__((always_inline))
float GetMaxDistanceInMeters(constant cbFSR2_t& cbFSR2)
{
    float param = 0.0;
    return GetViewSpaceDepth(param, cbFSR2) * ViewSpaceToMetersFactor(cbFSR2);
}

static inline __attribute__((always_inline))
float GetViewSpaceDepthInMeters(thread const float& fDeviceDepth, constant cbFSR2_t& cbFSR2)
{
    float param = fDeviceDepth;
    return GetViewSpaceDepth(param, cbFSR2) * ViewSpaceToMetersFactor(cbFSR2);
}

static inline __attribute__((always_inline))
float ComputeDepthDivergence(thread const int2& iPxPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_dilatedDepth)
{
    float fMaxDistInMeters = GetMaxDistanceInMeters(cbFSR2);
    float fDepthMax = 0.0;
    float fDepthMin = fMaxDistInMeters;
    int iMaxDistFound = 0;
    for (int y = -1; y < 2; y++)
    {
        for (int x = -1; x < 2; x++)
        {
            int2 iOffset = int2(x, y);
            int2 iSamplePos = iPxPos + iOffset;
            int2 param = iSamplePos;
            int2 param_1 = RenderSize(cbFSR2);
            float fOnScreenFactor = float(IsOnScreen(param, param_1));
            int2 param_2 = iSamplePos;
            float param_3 = LoadDilatedDepth(param_2, r_dilatedDepth);
            float fDepth = GetViewSpaceDepthInMeters(param_3, cbFSR2) * fOnScreenFactor;
            iMaxDistFound |= int(fMaxDistInMeters == fDepth);
            float param_4 = fDepthMin;
            float param_5 = fDepth;
            fDepthMin = ffxMin(param_4, param_5);
            float param_6 = fDepthMax;
            float param_7 = fDepth;
            fDepthMax = ffxMax(param_6, param_7);
        }
    }
    return (1.0 - (fDepthMin / fDepthMax)) * ((iMaxDistFound != int(0u)) ? 0.0 : 1.0);
}

static inline __attribute__((always_inline))
float LoadReactiveMask(thread const int2& iPxPos, texture2d<float> r_reactive_mask)
{
    return fast::min(r_reactive_mask.read(uint2(iPxPos), 0).x, 0.89999997615814208984375);
}

static inline __attribute__((always_inline))
float LoadTransparencyAndCompositionMask(thread const uint2& iPxPos, texture2d<float> r_transparency_and_composition_mask)
{
    return r_transparency_and_composition_mask.read(uint2(int2(iPxPos)), 0).x;
}

static inline __attribute__((always_inline))
void StoreDilatedReactiveMasks(thread const int2& iPxPos, thread const float2& fDilatedReactiveMasks, texture2d<float, access::write> rw_dilated_reactive_masks)
{
    rw_dilated_reactive_masks.write(float4(fDilatedReactiveMasks, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void PreProcessReactiveMasks(thread const int2& iPxLrPos, thread const float& fMotionDivergence, constant cbFSR2_t& cbFSR2, texture2d<float> r_reactive_mask, texture2d<float> r_transparency_and_composition_mask, texture2d<float> r_input_color_jittered, texture2d<float, access::write> rw_dilated_reactive_masks)
{
    int2 param = iPxLrPos;
    float3 fReferenceColor = LoadInputColor(param, r_input_color_jittered);
    float2 fReactiveFactor = float2(0.0, fMotionDivergence);
    float fMasksSum = 0.0;
    spvUnsafeArray<float3, 9> fColorSamples;
    spvUnsafeArray<float, 9> fReactiveSamples;
    spvUnsafeArray<float, 9> fTransparencyAndCompositionSamples;
    for (int y = -1; y < 2; y++)
    {
        for (int x = -1; x < 2; x++)
        {
            int2 param_1 = iPxLrPos;
            int2 param_2 = int2(x, y);
            int2 param_3 = RenderSize(cbFSR2);
            int2 sampleCoord = ClampLoad(param_1, param_2, param_3);
            int sampleIdx = (((y + 1) * 3) + x) + 1;
            int2 param_4 = sampleCoord;
            float3 fColorSample = LoadInputColor(param_4, r_input_color_jittered);
            int2 param_5 = sampleCoord;
            float fReactiveSample = LoadReactiveMask(param_5, r_reactive_mask);
            uint2 param_6 = uint2(sampleCoord);
            float fTransparencyAndCompositionSample = LoadTransparencyAndCompositionMask(param_6, r_transparency_and_composition_mask);
            fColorSamples[sampleIdx] = fColorSample;
            fReactiveSamples[sampleIdx] = fReactiveSample;
            fTransparencyAndCompositionSamples[sampleIdx] = fTransparencyAndCompositionSample;
            fMasksSum += (fReactiveSample + fTransparencyAndCompositionSample);
        }
    }
    if (fMasksSum > 0.0)
    {
        for (int sampleIdx_1 = 0; sampleIdx_1 < 9; sampleIdx_1++)
        {
            float3 fColorSample_1 = fColorSamples[sampleIdx_1];
            float fReactiveSample_1 = fReactiveSamples[sampleIdx_1];
            float fTransparencyAndCompositionSample_1 = fTransparencyAndCompositionSamples[sampleIdx_1];
            float param_7 = dot(fReferenceColor, fReferenceColor);
            float param_8 = dot(fColorSample_1, fColorSample_1);
            float fMaxLenSq = ffxMax(param_7, param_8);
            float fSimilarity = dot(fReferenceColor, fColorSample_1) / fMaxLenSq;
            float fSimilarityPower = 1.0 + (6.0 - (fSimilarity * 6.0));
            float param_9 = fReactiveSample_1;
            float param_10 = fSimilarityPower;
            float fWeightedReactiveSample = ffxPow(param_9, param_10);
            float param_11 = fTransparencyAndCompositionSample_1;
            float param_12 = fSimilarityPower;
            float fWeightedTransparencyAndCompositionSample = ffxPow(param_11, param_12);
            float2 param_13 = fReactiveFactor;
            float2 param_14 = float2(fWeightedReactiveSample, fWeightedTransparencyAndCompositionSample);
            fReactiveFactor = ffxMax(param_13, param_14);
        }
    }
    int2 param_15 = iPxLrPos;
    float2 param_16 = fReactiveFactor;
    StoreDilatedReactiveMasks(param_15, param_16, rw_dilated_reactive_masks);
}

static inline __attribute__((always_inline))
void DepthClip(thread const int2& iPxPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_depth, texture2d<float> r_reactive_mask, texture2d<float> r_transparency_and_composition_mask, texture2d<float> r_input_color_jittered, texture2d<float> r_input_motion_vectors, texture2d<float, access::write> rw_prepared_input_color, texture2d<uint> r_reconstructed_previous_nearest_depth, texture2d<float> r_dilated_motion_vectors, texture2d<float> r_previous_dilated_motion_vectors, sampler s_LinearClamp, texture2d<float> r_dilatedDepth, texture2d<float> r_input_exposure, texture2d<float, access::write> rw_dilated_reactive_masks)
{
    float2 fDepthUv = (float2(iPxPos) + float2(0.5)) / float2(RenderSize(cbFSR2));
    int2 param = iPxPos;
    float2 fMotionVector = LoadDilatedMotionVector(param, r_dilated_motion_vectors);
    fMotionVector *= float(length(fMotionVector * float2(DisplaySize(cbFSR2))) > 0.00999999977648258209228515625);
    float2 fDilatedUv = fDepthUv + fMotionVector;
    int2 param_1 = iPxPos;
    float fDilatedDepth = LoadDilatedDepth(param_1, r_dilatedDepth);
    int2 param_2 = iPxPos;
    float param_3 = LoadInputDepth(param_2, r_input_depth);
    float fCurrentDepthViewSpace = GetViewSpaceDepth(param_3, cbFSR2);
    float2 param_4 = fDilatedUv;
    float param_5 = fDilatedDepth;
    int2 param_6 = iPxPos;
    float2 param_7 = fMotionVector;
    float fDepthClip = ComputeDepthClip(param_4, param_5, cbFSR2, r_reconstructed_previous_nearest_depth) * EvaluateSurface(param_6, param_7, cbFSR2, r_reconstructed_previous_nearest_depth);
    int2 param_8 = iPxPos;
    float3 fPreparedYCoCg = ComputePreparedInputColor(param_8, cbFSR2, r_input_color_jittered, r_input_exposure);
    int2 param_9 = iPxPos;
    float4 param_10 = float4(fPreparedYCoCg, fDepthClip);
    StorePreparedInputColor(param_9, param_10, rw_prepared_input_color);
    int2 iSamplePos = iPxPos;
    int2 param_11 = iSamplePos;
    int2 param_12 = RenderSize(cbFSR2);
    float fMotionDivergence = ComputeMotionDivergence(param_11, param_12, cbFSR2, r_input_depth, r_input_motion_vectors);
    int2 param_13 = iPxPos;
    int2 param_14 = iPxPos;
    float param_15 = ComputeTemporalMotionDivergence(param_13, cbFSR2, r_dilated_motion_vectors, r_previous_dilated_motion_vectors, s_LinearClamp) - ComputeDepthDivergence(param_14, cbFSR2, r_dilatedDepth);
    float fTemporalMotionDifference = ffxSaturate(param_15);
    float param_16 = fTemporalMotionDifference;
    float param_17 = fMotionDivergence;
    int2 param_18 = iPxPos;
    float param_19 = ffxMax(param_16, param_17);
    PreProcessReactiveMasks(param_18, param_19, cbFSR2, r_reactive_mask, r_transparency_and_composition_mask, r_input_color_jittered, rw_dilated_reactive_masks);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 param = int2(gl_GlobalInvocationID.xy);
    DepthClip(param, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.r_input_depth, spvDescriptorSet1.r_reactive_mask, spvDescriptorSet1.r_transparency_and_composition_mask, spvDescriptorSet1.r_input_color_jittered, spvDescriptorSet1.r_input_motion_vectors, spvDescriptorSet1.rw_prepared_input_color, spvDescriptorSet1.r_reconstructed_previous_nearest_depth, spvDescriptorSet1.r_dilated_motion_vectors, spvDescriptorSet1.r_previous_dilated_motion_vectors, spvDescriptorSet0.s_LinearClamp, spvDescriptorSet1.r_dilatedDepth, spvDescriptorSet1.r_input_exposure, spvDescriptorSet1.rw_dilated_reactive_masks);
}

