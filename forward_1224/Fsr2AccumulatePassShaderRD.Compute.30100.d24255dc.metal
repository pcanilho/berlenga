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

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct RectificationBox
{
    float3 boxCenter;
    float3 boxVec;
    float3 aabbMin;
    float3 aabbMax;
    float fBoxCenterWeight;
};

struct FetchedBicubicSamples
{
    float4 fColor00;
    float4 fColor10;
    float4 fColor20;
    float4 fColor30;
    float4 fColor01;
    float4 fColor11;
    float4 fColor21;
    float4 fColor31;
    float4 fColor02;
    float4 fColor12;
    float4 fColor22;
    float4 fColor32;
    float4 fColor03;
    float4 fColor13;
    float4 fColor23;
    float4 fColor33;
};

struct AccumulationPassCommonParams
{
    int2 iPxHrPos;
    float2 fHrUv;
    float2 fLrUv_HwSampler;
    float2 fMotionVector;
    float2 fReprojectedHrUv;
    float fHrVelocity;
    float fDepthClipFactor;
    float fDilatedReactiveFactor;
    float fAccumulationMask;
    short bIsResetFrame;
    short bIsExistingSample;
    short bIsNewSample;
};

struct LockState
{
    short NewLock;
    short WasLockedPrevFrame;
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
    texture2d<float> r_input_exposure [[id(0)]];
    texture2d<float> r_dilated_reactive_masks [[id(1)]];
    texture2d<float> r_dilated_motion_vectors [[id(2)]];
    texture2d<float> r_internal_upscaled_color [[id(3)]];
    texture2d<float> r_lock_status [[id(4)]];
    texture2d<float> r_input_depth [[id(5)]];
    texture2d<float> r_prepared_input_color [[id(6)]];
    texture2d<float> r_lanczos_lut [[id(7)]];
    texture2d<float> r_upsample_maximum_bias_lut [[id(8)]];
    texture2d<float> r_imgMips [[id(9)]];
    texture2d<float> r_auto_exposure [[id(10)]];
    texture2d<float> r_luma_history [[id(11)]];
    texture2d<float, access::write> rw_internal_upscaled_color [[id(12)]];
    texture2d<float, access::write> rw_lock_status [[id(13)]];
    texture2d<float, access::write> rw_upscaled_output [[id(14)]];
    texture2d<float, access::read_write> rw_new_locks [[id(15)]];
    texture2d<float, access::write> rw_luma_history [[id(16)]];
    constant cbFSR2_t* cbFSR2 [[id(17)]];
};

static inline __attribute__((always_inline))
int2 DisplaySize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iDisplaySize;
}

static inline __attribute__((always_inline))
float2 Jitter(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fJitter;
}

static inline __attribute__((always_inline))
int2 RenderSize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iRenderSize;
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
float2 LoadDilatedMotionVector(thread const int2& iPxInput, texture2d<float> r_dilated_motion_vectors)
{
    return r_dilated_motion_vectors.read(uint2(iPxInput), 0).xy;
}

static inline __attribute__((always_inline))
float2 GetMotionVector(thread const int2& iPxHrPos, thread const float2& fHrUv, constant cbFSR2_t& cbFSR2, texture2d<float> r_dilated_motion_vectors)
{
    int2 param = int2(short2(fHrUv * float2(RenderSize(cbFSR2))));
    float2 fDilatedMotionVector = LoadDilatedMotionVector(param, r_dilated_motion_vectors);
    return fDilatedMotionVector;
}

static inline __attribute__((always_inline))
float GetPxHrVelocity(thread const float2& fMotionVector, constant cbFSR2_t& cbFSR2)
{
    return length(fMotionVector * float2(DisplaySize(cbFSR2)));
}

static inline __attribute__((always_inline))
bool IsUvInside(thread const float2& fUv)
{
    bool _2144 = fUv.x >= 0.0;
    bool _2150;
    if (_2144)
    {
        _2150 = fUv.x <= 1.0;
    }
    else
    {
        _2150 = _2144;
    }
    bool _2162;
    if (_2150)
    {
        bool _2155 = fUv.y >= 0.0;
        bool _2161;
        if (_2155)
        {
            _2161 = fUv.y <= 1.0;
        }
        else
        {
            _2161 = _2155;
        }
        _2162 = _2161;
    }
    else
    {
        _2162 = _2150;
    }
    return _2162;
}

static inline __attribute__((always_inline))
void ComputeReprojectedUVs(AccumulationPassCommonParams params, thread float2& fReprojectedHrUv, thread bool& bIsExistingSample)
{
    fReprojectedHrUv = params.fHrUv + params.fMotionVector;
    float2 param = fReprojectedHrUv;
    bIsExistingSample = IsUvInside(param);
}

static inline __attribute__((always_inline))
float SampleDepthClip(thread const float2& fUV, sampler s_LinearClamp, texture2d<float> r_prepared_input_color)
{
    return r_prepared_input_color.sample(s_LinearClamp, fUV, level(0.0)).w;
}

static inline __attribute__((always_inline))
float ffxSaturate(thread const float& x)
{
    return fast::clamp(x, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float2 SampleDilatedReactiveMasks(thread const float2& fUV, sampler s_LinearClamp, texture2d<float> r_dilated_reactive_masks)
{
    return r_dilated_reactive_masks.sample(s_LinearClamp, fUV, level(0.0)).xy;
}

static inline __attribute__((always_inline))
int FrameIndex(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iFrameIndex;
}

static inline __attribute__((always_inline))
AccumulationPassCommonParams InitParams(thread const int2& iPxHrPos, constant cbFSR2_t& cbFSR2, sampler s_LinearClamp, texture2d<float> r_prepared_input_color, texture2d<float> r_dilated_motion_vectors, texture2d<float> r_dilated_reactive_masks)
{
    AccumulationPassCommonParams params;
    params.iPxHrPos = iPxHrPos;
    float2 fHrUv = (float2(iPxHrPos) + float2(0.5)) / float2(DisplaySize(cbFSR2));
    params.fHrUv = fHrUv;
    float2 fLrUvJittered = fHrUv + (Jitter(cbFSR2) / float2(RenderSize(cbFSR2)));
    float2 param = fLrUvJittered;
    int2 param_1 = RenderSize(cbFSR2);
    int2 param_2 = MaxRenderSize(cbFSR2);
    params.fLrUv_HwSampler = ClampUv(param, param_1, param_2);
    int2 param_3 = iPxHrPos;
    float2 param_4 = fHrUv;
    params.fMotionVector = GetMotionVector(param_3, param_4, cbFSR2, r_dilated_motion_vectors);
    float2 param_5 = params.fMotionVector;
    params.fHrVelocity = GetPxHrVelocity(param_5, cbFSR2);
    float2 param_6;
    bool param_7;
    ComputeReprojectedUVs(params, param_6, param_7);
    params.fReprojectedHrUv = param_6;
    params.bIsExistingSample = short(param_7);
    float2 param_8 = params.fLrUv_HwSampler;
    float param_9 = SampleDepthClip(param_8, s_LinearClamp, r_prepared_input_color);
    params.fDepthClipFactor = ffxSaturate(param_9);
    float2 param_10 = params.fLrUv_HwSampler;
    float2 fDilatedReactiveMasks = SampleDilatedReactiveMasks(param_10, s_LinearClamp, r_dilated_reactive_masks);
    params.fDilatedReactiveFactor = fDilatedReactiveMasks.x;
    params.fAccumulationMask = fDilatedReactiveMasks.y;
    params.bIsResetFrame = short(0 == FrameIndex(cbFSR2));
    params.bIsNewSample = short((bool(params.bIsExistingSample) == false) || bool(params.bIsResetFrame));
    return params;
}

static inline __attribute__((always_inline))
void InitializeNewLockSample(thread float2& fLockStatus)
{
    fLockStatus = float2(0.0);
}

static inline __attribute__((always_inline))
float ffxMin(thread const float& x, thread const float& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
float ffxMax(thread const float& x, thread const float& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float2 ffxFract(thread const float2& x)
{
    return fract(x);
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
int2 ClampCoord(thread const int2& iPxSample, thread const int2& iPxOffset, thread const int2& iTextureSize)
{
    int2 result = iPxSample + iPxOffset;
    int _1317;
    if (iPxOffset.x < 0)
    {
        int param = result.x;
        int param_1 = 0;
        _1317 = ffxMax(param, param_1);
    }
    else
    {
        _1317 = result.x;
    }
    result.x = _1317;
    int _1333;
    if (iPxOffset.x > 0)
    {
        int param_2 = result.x;
        int param_3 = iTextureSize.x - 1;
        _1333 = ffxMin(param_2, param_3);
    }
    else
    {
        _1333 = result.x;
    }
    result.x = _1333;
    int _1352;
    if (iPxOffset.y < 0)
    {
        int param_4 = result.y;
        int param_5 = 0;
        _1352 = ffxMax(param_4, param_5);
    }
    else
    {
        _1352 = result.y;
    }
    result.y = _1352;
    int _1368;
    if (iPxOffset.y > 0)
    {
        int param_6 = result.y;
        int param_7 = iTextureSize.y - 1;
        _1368 = ffxMin(param_6, param_7);
    }
    else
    {
        _1368 = result.y;
    }
    result.y = _1368;
    return result;
}

static inline __attribute__((always_inline))
float4 LoadHistory(thread const int2& iPxHistory, texture2d<float> r_internal_upscaled_color)
{
    return r_internal_upscaled_color.read(uint2(iPxHistory), 0);
}

static inline __attribute__((always_inline))
float4 WrapHistory(thread const int2& iPxSample, texture2d<float> r_internal_upscaled_color)
{
    int2 param = iPxSample;
    return LoadHistory(param, r_internal_upscaled_color);
}

static inline __attribute__((always_inline))
FetchedBicubicSamples FetchHistorySamples(thread const int2& iPxSample, thread const int2& iTextureSize, texture2d<float> r_internal_upscaled_color)
{
    int2 param = iPxSample;
    int2 param_1 = int2(-1);
    int2 param_2 = iTextureSize;
    int2 param_3 = ClampCoord(param, param_1, param_2);
    FetchedBicubicSamples Samples;
    Samples.fColor00 = WrapHistory(param_3, r_internal_upscaled_color);
    int2 param_4 = iPxSample;
    int2 param_5 = int2(0, -1);
    int2 param_6 = iTextureSize;
    int2 param_7 = ClampCoord(param_4, param_5, param_6);
    Samples.fColor10 = WrapHistory(param_7, r_internal_upscaled_color);
    int2 param_8 = iPxSample;
    int2 param_9 = int2(1, -1);
    int2 param_10 = iTextureSize;
    int2 param_11 = ClampCoord(param_8, param_9, param_10);
    Samples.fColor20 = WrapHistory(param_11, r_internal_upscaled_color);
    int2 param_12 = iPxSample;
    int2 param_13 = int2(2, -1);
    int2 param_14 = iTextureSize;
    int2 param_15 = ClampCoord(param_12, param_13, param_14);
    Samples.fColor30 = WrapHistory(param_15, r_internal_upscaled_color);
    int2 param_16 = iPxSample;
    int2 param_17 = int2(-1, 0);
    int2 param_18 = iTextureSize;
    int2 param_19 = ClampCoord(param_16, param_17, param_18);
    Samples.fColor01 = WrapHistory(param_19, r_internal_upscaled_color);
    int2 param_20 = iPxSample;
    int2 param_21 = int2(0);
    int2 param_22 = iTextureSize;
    int2 param_23 = ClampCoord(param_20, param_21, param_22);
    Samples.fColor11 = WrapHistory(param_23, r_internal_upscaled_color);
    int2 param_24 = iPxSample;
    int2 param_25 = int2(1, 0);
    int2 param_26 = iTextureSize;
    int2 param_27 = ClampCoord(param_24, param_25, param_26);
    Samples.fColor21 = WrapHistory(param_27, r_internal_upscaled_color);
    int2 param_28 = iPxSample;
    int2 param_29 = int2(2, 0);
    int2 param_30 = iTextureSize;
    int2 param_31 = ClampCoord(param_28, param_29, param_30);
    Samples.fColor31 = WrapHistory(param_31, r_internal_upscaled_color);
    int2 param_32 = iPxSample;
    int2 param_33 = int2(-1, 1);
    int2 param_34 = iTextureSize;
    int2 param_35 = ClampCoord(param_32, param_33, param_34);
    Samples.fColor02 = WrapHistory(param_35, r_internal_upscaled_color);
    int2 param_36 = iPxSample;
    int2 param_37 = int2(0, 1);
    int2 param_38 = iTextureSize;
    int2 param_39 = ClampCoord(param_36, param_37, param_38);
    Samples.fColor12 = WrapHistory(param_39, r_internal_upscaled_color);
    int2 param_40 = iPxSample;
    int2 param_41 = int2(1);
    int2 param_42 = iTextureSize;
    int2 param_43 = ClampCoord(param_40, param_41, param_42);
    Samples.fColor22 = WrapHistory(param_43, r_internal_upscaled_color);
    int2 param_44 = iPxSample;
    int2 param_45 = int2(2, 1);
    int2 param_46 = iTextureSize;
    int2 param_47 = ClampCoord(param_44, param_45, param_46);
    Samples.fColor32 = WrapHistory(param_47, r_internal_upscaled_color);
    int2 param_48 = iPxSample;
    int2 param_49 = int2(-1, 2);
    int2 param_50 = iTextureSize;
    int2 param_51 = ClampCoord(param_48, param_49, param_50);
    Samples.fColor03 = WrapHistory(param_51, r_internal_upscaled_color);
    int2 param_52 = iPxSample;
    int2 param_53 = int2(0, 2);
    int2 param_54 = iTextureSize;
    int2 param_55 = ClampCoord(param_52, param_53, param_54);
    Samples.fColor13 = WrapHistory(param_55, r_internal_upscaled_color);
    int2 param_56 = iPxSample;
    int2 param_57 = int2(1, 2);
    int2 param_58 = iTextureSize;
    int2 param_59 = ClampCoord(param_56, param_57, param_58);
    Samples.fColor23 = WrapHistory(param_59, r_internal_upscaled_color);
    int2 param_60 = iPxSample;
    int2 param_61 = int2(2);
    int2 param_62 = iTextureSize;
    int2 param_63 = ClampCoord(param_60, param_61, param_62);
    Samples.fColor33 = WrapHistory(param_63, r_internal_upscaled_color);
    return Samples;
}

static inline __attribute__((always_inline))
float Lanczos2NoClamp(thread const float& x)
{
    float _1062;
    if (abs(x) < 0.001000000047497451305389404296875)
    {
        _1062 = 1.0;
    }
    else
    {
        _1062 = (sin(3.1415927410125732421875 * x) / (3.1415927410125732421875 * x)) * (sin(1.57079637050628662109375 * x) / (1.57079637050628662109375 * x));
    }
    return _1062;
}

static inline __attribute__((always_inline))
float Lanczos2(thread float& x)
{
    float param = abs(x);
    float param_1 = 2.0;
    x = ffxMin(param, param_1);
    float param_2 = x;
    return Lanczos2NoClamp(param_2);
}

static inline __attribute__((always_inline))
float4 Lanczos2(thread const float4& fColor0, thread const float4& fColor1, thread const float4& fColor2, thread const float4& fColor3, thread const float& t)
{
    float param = (-1.0) - t;
    float _1132 = Lanczos2(param);
    float fWeight0 = _1132;
    float param_1 = (-0.0) - t;
    float _1138 = Lanczos2(param_1);
    float fWeight1 = _1138;
    float param_2 = 1.0 - t;
    float _1143 = Lanczos2(param_2);
    float fWeight2 = _1143;
    float param_3 = 2.0 - t;
    float _1148 = Lanczos2(param_3);
    float fWeight3 = _1148;
    return ((((fColor0 * fWeight0) + (fColor1 * fWeight1)) + (fColor2 * fWeight2)) + (fColor3 * fWeight3)) / float4(((fWeight0 + fWeight1) + fWeight2) + fWeight3);
}

static inline __attribute__((always_inline))
float4 ffxMin(thread const float4& x, thread const float4& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
float4 ffxMax(thread const float4& x, thread const float4& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float4 Lanczos2(thread const FetchedBicubicSamples& Samples, thread const float2& fPxFrac)
{
    float4 param = Samples.fColor00;
    float4 param_1 = Samples.fColor10;
    float4 param_2 = Samples.fColor20;
    float4 param_3 = Samples.fColor30;
    float param_4 = fPxFrac.x;
    float4 fColorX0 = Lanczos2(param, param_1, param_2, param_3, param_4);
    float4 param_5 = Samples.fColor01;
    float4 param_6 = Samples.fColor11;
    float4 param_7 = Samples.fColor21;
    float4 param_8 = Samples.fColor31;
    float param_9 = fPxFrac.x;
    float4 fColorX1 = Lanczos2(param_5, param_6, param_7, param_8, param_9);
    float4 param_10 = Samples.fColor02;
    float4 param_11 = Samples.fColor12;
    float4 param_12 = Samples.fColor22;
    float4 param_13 = Samples.fColor32;
    float param_14 = fPxFrac.x;
    float4 fColorX2 = Lanczos2(param_10, param_11, param_12, param_13, param_14);
    float4 param_15 = Samples.fColor03;
    float4 param_16 = Samples.fColor13;
    float4 param_17 = Samples.fColor23;
    float4 param_18 = Samples.fColor33;
    float param_19 = fPxFrac.x;
    float4 fColorX3 = Lanczos2(param_15, param_16, param_17, param_18, param_19);
    float4 param_20 = fColorX0;
    float4 param_21 = fColorX1;
    float4 param_22 = fColorX2;
    float4 param_23 = fColorX3;
    float param_24 = fPxFrac.y;
    float4 fColorXY = Lanczos2(param_20, param_21, param_22, param_23, param_24);
    spvUnsafeArray<float4, 4> _1272 = spvUnsafeArray<float4, 4>({ Samples.fColor11, Samples.fColor21, Samples.fColor12, Samples.fColor22 });
    spvUnsafeArray<float4, 4> fDeringingSamples = _1272;
    float4 fDeringingMin = fDeringingSamples[0];
    float4 fDeringingMax = fDeringingSamples[0];
    for (int iSampleIndex = 1; iSampleIndex < 4; iSampleIndex++)
    {
        float4 param_25 = fDeringingMin;
        float4 param_26 = fDeringingSamples[iSampleIndex];
        fDeringingMin = ffxMin(param_25, param_26);
        float4 param_27 = fDeringingMax;
        float4 param_28 = fDeringingSamples[iSampleIndex];
        fDeringingMax = ffxMax(param_27, param_28);
    }
    fColorXY = fast::clamp(fColorXY, fDeringingMin, fDeringingMax);
    return fColorXY;
}

static inline __attribute__((always_inline))
float4 HistorySample(thread const float2& fUvSample, thread const int2& iTextureSize, texture2d<float> r_internal_upscaled_color)
{
    float2 fPxSample = (fUvSample * float2(iTextureSize)) - float2(0.5);
    float param = float(iTextureSize.x);
    float param_1 = fPxSample.x;
    float param_2 = 0.0;
    float param_3 = ffxMin(param, param_1);
    fPxSample.x = ffxMax(param_2, param_3);
    float param_4 = float(iTextureSize.y);
    float param_5 = fPxSample.y;
    float param_6 = 0.0;
    float param_7 = ffxMin(param_4, param_5);
    fPxSample.y = ffxMax(param_6, param_7);
    int2 iPxSample = int2(floor(fPxSample));
    float2 param_8 = fPxSample;
    float2 fPxFrac = ffxFract(param_8);
    int2 param_9 = iPxSample;
    int2 param_10 = iTextureSize;
    FetchedBicubicSamples param_11 = FetchHistorySamples(param_9, param_10, r_internal_upscaled_color);
    float2 param_12 = fPxFrac;
    float4 fColorXY = Lanczos2(param_11, param_12);
    return fColorXY;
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
float PreviousFramePreExposure(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fPreviousFramePreExposure;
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
void ReprojectHistoryColor(AccumulationPassCommonParams params, thread float3& fHistoryColor, thread float& fTemporalReactiveFactor, thread bool& bInMotionLastFrame, constant cbFSR2_t& cbFSR2, texture2d<float> r_internal_upscaled_color, texture2d<float> r_input_exposure)
{
    float2 param = params.fReprojectedHrUv;
    int2 param_1 = DisplaySize(cbFSR2);
    float4 fHistory = HistorySample(param, param_1, r_internal_upscaled_color);
    float3 param_2 = fHistory.xyz;
    float param_3 = Exposure(r_input_exposure);
    float param_4 = PreviousFramePreExposure(cbFSR2);
    float3 _2184 = PrepareRgb(param_2, param_3, param_4);
    fHistoryColor = _2184;
    float3 param_5 = fHistoryColor;
    fHistoryColor = RGBToYCoCg(param_5);
    float param_6 = abs(fHistory.w);
    fTemporalReactiveFactor = ffxSaturate(param_6);
    bInMotionLastFrame = fHistory.w < 0.0;
}

static inline __attribute__((always_inline))
float LoadRwNewLocks(thread const int2& iPxPos, texture2d<float, access::read_write> rw_new_locks)
{
    spvImageFence(rw_new_locks);
    return rw_new_locks.read(uint2(iPxPos)).x;
}

static inline __attribute__((always_inline))
float2 SampleLockStatus(thread const float2& fUV, sampler s_LinearClamp, texture2d<float> r_lock_status)
{
    float2 fLockStatus = r_lock_status.sample(s_LinearClamp, fUV, level(0.0)).xy;
    return fLockStatus;
}

static inline __attribute__((always_inline))
LockState ReprojectHistoryLockStatus(AccumulationPassCommonParams params, thread float2& fReprojectedLockStatus, sampler s_LinearClamp, texture2d<float, access::read_write> rw_new_locks, texture2d<float> r_lock_status)
{
    LockState state = LockState{ short(false), short(false) };
    int2 param = params.iPxHrPos;
    float fNewLockIntensity = LoadRwNewLocks(param, rw_new_locks);
    state.NewLock = short(fNewLockIntensity > 0.4980392158031463623046875);
    float fInPlaceLockLifetime = bool(state.NewLock) ? fNewLockIntensity : 0.0;
    float2 param_1 = params.fReprojectedHrUv;
    fReprojectedLockStatus = SampleLockStatus(param_1, s_LinearClamp, r_lock_status);
    if (fReprojectedLockStatus.x != 0.0)
    {
        state.WasLockedPrevFrame = short(true);
    }
    return state;
}

static inline __attribute__((always_inline))
int LumaMipLevelToUse(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iLumaMipLevelToUse;
}

static inline __attribute__((always_inline))
int2 LumaMipDimensions(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iLumaMipDimensions;
}

static inline __attribute__((always_inline))
float SampleMipLuma(thread const float2& fUV, thread const int& mipLevel, texture2d<float> r_imgMips, sampler s_LinearClamp)
{
    return r_imgMips.sample(s_LinearClamp, fUV, level(float(mipLevel))).x;
}

static inline __attribute__((always_inline))
float ffxPow(thread const float& x, thread const float& y)
{
    return powr(x, y);
}

static inline __attribute__((always_inline))
float GetShadingChangeLuma(thread const int2& iPxHrPos, thread float2& fUvCoord, constant cbFSR2_t& cbFSR2, texture2d<float> r_imgMips, sampler s_LinearClamp, texture2d<float> r_input_exposure)
{
    float fShadingChangeLuma = 0.0;
    float fDiv = float(2 << LumaMipLevelToUse(cbFSR2));
    int2 iMipRenderSize = int2(float2(RenderSize(cbFSR2)) / float2(fDiv));
    float2 param = fUvCoord;
    int2 param_1 = iMipRenderSize;
    int2 param_2 = LumaMipDimensions(cbFSR2);
    fUvCoord = ClampUv(param, param_1, param_2);
    float2 param_3 = fUvCoord;
    int param_4 = LumaMipLevelToUse(cbFSR2);
    fShadingChangeLuma = Exposure(r_input_exposure) * exp(SampleMipLuma(param_3, param_4, r_imgMips, s_LinearClamp));
    float param_5 = fShadingChangeLuma;
    float param_6 = 0.16666667163372039794921875;
    fShadingChangeLuma = ffxPow(param_5, param_6);
    return fShadingChangeLuma;
}

static inline __attribute__((always_inline))
float MinDividedByMax(float v0, float v1)
{
    float param = v0;
    float param_1 = v1;
    float m = ffxMax(param, param_1);
    float _802;
    if (m != 0.0)
    {
        float param_2 = v0;
        float param_3 = v1;
        _802 = ffxMin(param_2, param_3) / m;
    }
    else
    {
        _802 = 0.0;
    }
    return _802;
}

static inline __attribute__((always_inline))
float ffxLerp(thread const float& x, thread const float& y, thread const float& t)
{
    return mix(x, y, t);
}

static inline __attribute__((always_inline))
void KillLock(thread float2& fLockStatus)
{
    fLockStatus.x = 0.0;
}

static inline __attribute__((always_inline))
void UpdateLockStatus(thread const AccumulationPassCommonParams& params, thread float& fReactiveFactor, thread const LockState& state, thread float2& fLockStatus, thread float& fLockContributionThisFrame, thread float& fLuminanceDiff, constant cbFSR2_t& cbFSR2, texture2d<float> r_imgMips, sampler s_LinearClamp, texture2d<float> r_input_exposure)
{
    int2 param = params.iPxHrPos;
    float2 param_1 = params.fHrUv;
    float _1800 = GetShadingChangeLuma(param, param_1, cbFSR2, r_imgMips, s_LinearClamp, r_input_exposure);
    float fShadingChangeLuma = _1800;
    float _1804;
    if (fLockStatus.y == 0.0)
    {
        _1804 = fShadingChangeLuma;
    }
    else
    {
        _1804 = fLockStatus.y;
    }
    fLockStatus.y = _1804;
    float fPreviousShadingChangeLuma = fLockStatus.y;
    fLuminanceDiff = 1.0 - MinDividedByMax(fPreviousShadingChangeLuma, fShadingChangeLuma);
    if (bool(state.NewLock))
    {
        fLockStatus.y = fShadingChangeLuma;
        fLockStatus.x = (fLockStatus.x != 0.0) ? 2.0 : 1.0;
    }
    else
    {
        if (fLockStatus.x <= 1.0)
        {
            float param_2 = fLockStatus.y;
            float param_3 = fShadingChangeLuma;
            float param_4 = 0.5;
            fLockStatus.y = ffxLerp(param_2, param_3, param_4);
        }
        else
        {
            if (fLuminanceDiff > 0.100000001490116119384765625)
            {
                float2 param_5 = fLockStatus;
                KillLock(param_5);
                fLockStatus = param_5;
            }
        }
    }
    float param_6 = (fLuminanceDiff - 0.100000001490116119384765625) * 10.0;
    float param_7 = fReactiveFactor;
    float param_8 = ffxSaturate(param_6);
    fReactiveFactor = ffxMax(param_7, param_8);
    fLockStatus.x *= (1.0 - fReactiveFactor);
    float param_9 = 1.0 - params.fAccumulationMask;
    fLockStatus.x *= ffxSaturate(param_9);
    fLockStatus.x *= float(params.fDepthClipFactor < 0.100000001490116119384765625);
    float param_10 = fLockStatus.x - 1.0;
    float fLifetimeContribution = ffxSaturate(param_10);
    float param_11 = MinDividedByMax(fLockStatus.y, fShadingChangeLuma);
    float fShadingChangeContribution = ffxSaturate(param_11);
    float param_12 = fLifetimeContribution * 4.0;
    float param_13 = ffxSaturate(param_12) * fShadingChangeContribution;
    fLockContributionThisFrame = ffxSaturate(param_13);
}

static inline __attribute__((always_inline))
float2 DownscaleFactor(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fDownscaleFactor;
}

static inline __attribute__((always_inline))
int2 ClampLoad(thread const int2& iPxSample, thread const int2& iPxOffset, thread const int2& iTextureSize)
{
    int2 result = iPxSample + iPxOffset;
    int _929;
    if (iPxOffset.x < 0)
    {
        int param = result.x;
        int param_1 = 0;
        _929 = ffxMax(param, param_1);
    }
    else
    {
        _929 = result.x;
    }
    result.x = _929;
    int _945;
    if (iPxOffset.x > 0)
    {
        int param_2 = result.x;
        int param_3 = iTextureSize.x - 1;
        _945 = ffxMin(param_2, param_3);
    }
    else
    {
        _945 = result.x;
    }
    result.x = _945;
    int _964;
    if (iPxOffset.y < 0)
    {
        int param_4 = result.y;
        int param_5 = 0;
        _964 = ffxMax(param_4, param_5);
    }
    else
    {
        _964 = result.y;
    }
    result.y = _964;
    int _980;
    if (iPxOffset.y > 0)
    {
        int param_6 = result.y;
        int param_7 = iTextureSize.y - 1;
        _980 = ffxMin(param_6, param_7);
    }
    else
    {
        _980 = result.y;
    }
    result.y = _980;
    return result;
}

static inline __attribute__((always_inline))
float3 LoadPreparedInputColor(thread const int2& iPxPos, texture2d<float> r_prepared_input_color)
{
    return r_prepared_input_color.read(uint2(iPxPos), 0).xyz;
}

static inline __attribute__((always_inline))
float ComputeMaxKernelWeight(constant cbFSR2_t& cbFSR2)
{
    float fKernelWeight = 1.0 + (((float2(1.0) / DownscaleFactor(cbFSR2)) - float2(1.0)).x * 1.0);
    float param = 1.9900000095367431640625;
    float param_1 = fKernelWeight;
    return ffxMin(param, param_1);
}

static inline __attribute__((always_inline))
bool IsOnScreen(thread const int2& pos, thread const int2& size)
{
    return all(uint2(pos) < uint2(size));
}

static inline __attribute__((always_inline))
float Lanczos2ApproxSqNoClamp(thread const float& x2)
{
    float a = (0.4000000059604644775390625 * x2) - 1.0;
    float b = (0.25 * x2) - 1.0;
    return (((1.5625 * a) * a) - 0.5625) * (b * b);
}

static inline __attribute__((always_inline))
float Lanczos2ApproxSq(thread float& x2)
{
    float param = x2;
    float param_1 = 4.0;
    x2 = ffxMin(param, param_1);
    float param_2 = x2;
    return Lanczos2ApproxSqNoClamp(param_2);
}

static inline __attribute__((always_inline))
float GetUpsampleLanczosWeight(thread const float2& fSrcSampleOffset, thread const float& fKernelWeight)
{
    float2 fSrcSampleOffsetBiased = fSrcSampleOffset * float2(fKernelWeight);
    float param = dot(fSrcSampleOffsetBiased, fSrcSampleOffsetBiased);
    float _1403 = Lanczos2ApproxSq(param);
    float fSampleWeight = _1403;
    return fSampleWeight;
}

static inline __attribute__((always_inline))
void RectificationBoxAddInitialSample(thread RectificationBox& rectificationBox, float3 colorSample, float fSampleWeight)
{
    rectificationBox.aabbMin = colorSample;
    rectificationBox.aabbMax = colorSample;
    float3 weightedSample = colorSample * fSampleWeight;
    rectificationBox.boxCenter = weightedSample;
    rectificationBox.boxVec = colorSample * weightedSample;
    rectificationBox.fBoxCenterWeight = fSampleWeight;
}

static inline __attribute__((always_inline))
float3 ffxMin(thread const float3& x, thread const float3& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
float3 ffxMax(thread const float3& x, thread const float3& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
void RectificationBoxAddSample(thread const bool& bInitialSample, thread RectificationBox& rectificationBox, float3 colorSample, float fSampleWeight)
{
    if (bInitialSample)
    {
        RectificationBox param = rectificationBox;
        RectificationBoxAddInitialSample(param, colorSample, fSampleWeight);
        rectificationBox = param;
    }
    else
    {
        float3 param_1 = rectificationBox.aabbMin;
        float3 param_2 = colorSample;
        rectificationBox.aabbMin = ffxMin(param_1, param_2);
        float3 param_3 = rectificationBox.aabbMax;
        float3 param_4 = colorSample;
        rectificationBox.aabbMax = ffxMax(param_3, param_4);
        float3 weightedSample = colorSample * fSampleWeight;
        rectificationBox.boxCenter += weightedSample;
        rectificationBox.boxVec += (colorSample * weightedSample);
        rectificationBox.fBoxCenterWeight += fSampleWeight;
    }
}

static inline __attribute__((always_inline))
void RectificationBoxComputeVarianceBoxData(thread RectificationBox& rectificationBox)
{
    float _761;
    if (abs(rectificationBox.fBoxCenterWeight) > 0.001000000047497451305389404296875)
    {
        _761 = rectificationBox.fBoxCenterWeight;
    }
    else
    {
        _761 = 1.0;
    }
    rectificationBox.fBoxCenterWeight = _761;
    rectificationBox.boxCenter /= float3(rectificationBox.fBoxCenterWeight);
    rectificationBox.boxVec /= float3(rectificationBox.fBoxCenterWeight);
    float3 stdDev = sqrt(abs(rectificationBox.boxVec - (rectificationBox.boxCenter * rectificationBox.boxCenter)));
    rectificationBox.boxVec = stdDev;
}

static inline __attribute__((always_inline))
void Deringing(thread const RectificationBox& clippingBox, thread float3& fColor)
{
    fColor = fast::clamp(fColor, clippingBox.aabbMin, clippingBox.aabbMax);
}

static inline __attribute__((always_inline))
float4 ComputeUpsampledColorAndWeight(AccumulationPassCommonParams params, thread RectificationBox& clippingBox, thread const float& fReactiveFactor, constant cbFSR2_t& cbFSR2, texture2d<float> r_prepared_input_color)
{
    float2 fDstOutputPos = float2(params.iPxHrPos) + float2(0.5);
    float2 fSrcOutputPos = fDstOutputPos * DownscaleFactor(cbFSR2);
    int2 iSrcInputPos = int2(floor(fSrcOutputPos));
    float2 fSrcUnjitteredPos = (float2(iSrcInputPos) + float2(0.5)) - Jitter(cbFSR2);
    int2 offsetTL;
    offsetTL.x = (fSrcUnjitteredPos.x > fSrcOutputPos.x) ? (-2) : (-1);
    offsetTL.y = (fSrcUnjitteredPos.y > fSrcOutputPos.y) ? (-2) : (-1);
    bool bFlipRow = fSrcUnjitteredPos.y > fSrcOutputPos.y;
    bool bFlipCol = fSrcUnjitteredPos.x > fSrcOutputPos.x;
    float2 fOffsetTL = float2(offsetTL);
    int _1496;
    int _1505;
    spvUnsafeArray<float3, 16> fSamples;
    for (int row = 0; row < 3; row++)
    {
        for (int col = 0; col < 3; col++)
        {
            int iSampleIndex = col + (row << 2);
            if (bFlipCol)
            {
                _1496 = 3 - col;
            }
            else
            {
                _1496 = col;
            }
            if (bFlipRow)
            {
                _1505 = 3 - row;
            }
            else
            {
                _1505 = row;
            }
            int2 sampleColRow = int2(_1496, _1505);
            int2 iSrcSamplePos = (iSrcInputPos + offsetTL) + sampleColRow;
            int2 param = iSrcSamplePos;
            int2 param_1 = int2(0);
            int2 param_2 = RenderSize(cbFSR2);
            int2 sampleCoord = ClampLoad(param, param_1, param_2);
            int2 param_3 = sampleCoord;
            fSamples[iSampleIndex] = LoadPreparedInputColor(param_3, r_prepared_input_color);
        }
    }
    float4 fColorAndWeight = float4(0.0);
    float2 fBaseSampleOffset = fSrcUnjitteredPos - fSrcOutputPos;
    float param_4 = fReactiveFactor;
    float param_5 = float(params.bIsNewSample);
    float fKernelReactiveFactor = ffxMax(param_4, param_5);
    float fKernelBiasMax = ComputeMaxKernelWeight(cbFSR2) * (1.0 - fKernelReactiveFactor);
    float param_6 = 1.0;
    float param_7 = (1.0 + fKernelBiasMax) * 0.300000011920928955078125;
    float fKernelBiasMin = ffxMax(param_6, param_7);
    float param_8 = 0.25 * params.fDepthClipFactor;
    float param_9 = fKernelReactiveFactor;
    float param_10 = 0.0;
    float param_11 = ffxMax(param_8, param_9);
    float fKernelBiasFactor = ffxMax(param_10, param_11);
    float param_12 = fKernelBiasMax;
    float param_13 = fKernelBiasMin;
    float param_14 = fKernelBiasFactor;
    float fKernelBias = ffxLerp(param_12, param_13, param_14);
    float param_15 = params.fHrVelocity / 50.0;
    float param_16 = -2.0;
    float param_17 = -3.0;
    float param_18 = ffxSaturate(param_15);
    float fRectificationCurveBias = ffxLerp(param_16, param_17, param_18);
    int _1619;
    int _1628;
    for (int row_1 = 0; row_1 < 3; row_1++)
    {
        for (int col_1 = 0; col_1 < 3; col_1++)
        {
            int iSampleIndex_1 = col_1 + (row_1 << 2);
            if (bFlipCol)
            {
                _1619 = 3 - col_1;
            }
            else
            {
                _1619 = col_1;
            }
            if (bFlipRow)
            {
                _1628 = 3 - row_1;
            }
            else
            {
                _1628 = row_1;
            }
            int2 sampleColRow_1 = int2(_1619, _1628);
            float2 fOffset = fOffsetTL + float2(sampleColRow_1);
            float2 fSrcSampleOffset = fBaseSampleOffset + fOffset;
            int2 iSrcSamplePos_1 = (iSrcInputPos + offsetTL) + sampleColRow_1;
            int2 param_19 = iSrcSamplePos_1;
            int2 param_20 = RenderSize(cbFSR2);
            float fOnScreenFactor = float(IsOnScreen(param_19, param_20));
            float2 param_21 = fSrcSampleOffset;
            float param_22 = fKernelBias;
            float fSampleWeight = fOnScreenFactor * GetUpsampleLanczosWeight(param_21, param_22);
            fColorAndWeight += float4(fSamples[iSampleIndex_1] * fSampleWeight, fSampleWeight);
            float fSrcSampleOffsetSq = dot(fSrcSampleOffset, fSrcSampleOffset);
            float fBoxSampleWeight = exp(fRectificationCurveBias * fSrcSampleOffsetSq);
            bool bInitialSample = (row_1 == 0) && (col_1 == 0);
            bool param_23 = bInitialSample;
            RectificationBox param_24 = clippingBox;
            RectificationBoxAddSample(param_23, param_24, fSamples[iSampleIndex_1], fBoxSampleWeight);
            clippingBox = param_24;
        }
    }
    RectificationBox param_25 = clippingBox;
    RectificationBoxComputeVarianceBoxData(param_25);
    clippingBox = param_25;
    fColorAndWeight.w *= float(fColorAndWeight.w > 0.001000000047497451305389404296875);
    if (fColorAndWeight.w > 0.001000000047497451305389404296875)
    {
        float4 _1725 = fColorAndWeight;
        float _1728 = fColorAndWeight.w;
        float3 _1730 = _1725.xyz / float3(_1728);
        fColorAndWeight.x = _1730.x;
        fColorAndWeight.y = _1730.y;
        fColorAndWeight.z = _1730.z;
        fColorAndWeight.w *= 0.083333335816860198974609375;
        RectificationBox param_26 = clippingBox;
        float3 param_27 = fColorAndWeight.xyz;
        Deringing(param_26, param_27);
        fColorAndWeight.x = param_27.x;
        fColorAndWeight.y = param_27.y;
        fColorAndWeight.z = param_27.z;
    }
    return fColorAndWeight;
}

static inline __attribute__((always_inline))
float4 SampleLumaHistory(thread const float2& fUV, sampler s_LinearClamp, texture2d<float> r_luma_history)
{
    return r_luma_history.sample(s_LinearClamp, fUV, level(0.0));
}

static inline __attribute__((always_inline))
void StoreLumaHistory(thread const int2& iPxPos, thread const float4& fLumaHistory, texture2d<float, access::write> rw_luma_history)
{
    rw_luma_history.write(fLumaHistory, uint2(iPxPos));
}

static inline __attribute__((always_inline))
float ComputeLumaInstabilityFactor(AccumulationPassCommonParams params, thread const RectificationBox& clippingBox, thread const float& fThisFrameReactiveFactor, thread const float& fLuminanceDiff, sampler s_LinearClamp, texture2d<float, access::write> rw_luma_history, texture2d<float> r_luma_history)
{
    float fCurrentFrameLuma = clippingBox.boxCenter.x;
    float param = 0.0;
    float param_1 = fCurrentFrameLuma;
    fCurrentFrameLuma /= (1.0 + ffxMax(param, param_1));
    fCurrentFrameLuma = round(fCurrentFrameLuma * 255.0) / 255.0;
    float param_2 = params.fDepthClipFactor;
    float param_3 = params.fAccumulationMask;
    float param_4 = ffxMax(param_2, param_3);
    float param_5 = fLuminanceDiff;
    bool _2528 = ffxMax(param_4, param_5) < 0.100000001490116119384765625;
    bool _2533;
    if (_2528)
    {
        _2533 = params.bIsNewSample == false;
    }
    else
    {
        _2533 = _2528;
    }
    bool bSampleLumaHistory = _2533;
    float4 _2536;
    if (bSampleLumaHistory)
    {
        float2 param_6 = params.fReprojectedHrUv;
        _2536 = SampleLumaHistory(param_6, s_LinearClamp, r_luma_history);
    }
    else
    {
        _2536 = float4(0.0);
    }
    float4 fCurrentFrameLumaHistory = _2536;
    float fLumaInstability = 0.0;
    float fDiffs0 = fCurrentFrameLuma - fCurrentFrameLumaHistory.x;
    float fMin = abs(fDiffs0);
    if (fMin >= 0.0039215688593685626983642578125)
    {
        for (int i = 1; i <= 3; i++)
        {
            float fDiffs1 = fCurrentFrameLuma - fCurrentFrameLumaHistory[i];
            if (sign(fDiffs0) == sign(fDiffs1))
            {
                float param_7 = fMin;
                float param_8 = abs(fDiffs1) * 1.0;
                fMin = ffxMin(param_7, param_8);
            }
        }
        float fBoxSize = clippingBox.boxVec.x;
        float param_9 = fBoxSize / 0.100000001490116119384765625;
        float param_10 = ffxSaturate(param_9);
        float param_11 = 6.0;
        float fBoxSizeFactor = ffxPow(param_10, param_11);
        fLumaInstability = float(fMin != abs(fDiffs0)) * fBoxSizeFactor;
        fLumaInstability = float(fLumaInstability > 0.0039215688593685626983642578125);
        float param_12 = fThisFrameReactiveFactor;
        float param_13 = 0.16666667163372039794921875;
        float param_14 = params.fAccumulationMask;
        float param_15 = ffxPow(param_12, param_13);
        fLumaInstability *= (1.0 - ffxMax(param_14, param_15));
    }
    fCurrentFrameLumaHistory.w = fCurrentFrameLumaHistory.z;
    fCurrentFrameLumaHistory.z = fCurrentFrameLumaHistory.y;
    fCurrentFrameLumaHistory.y = fCurrentFrameLumaHistory.x;
    fCurrentFrameLumaHistory.x = fCurrentFrameLuma;
    int2 param_16 = params.iPxHrPos;
    float4 param_17 = fCurrentFrameLumaHistory;
    StoreLumaHistory(param_16, param_17, rw_luma_history);
    return fLumaInstability * float(fCurrentFrameLumaHistory.w != 0.0);
}

static inline __attribute__((always_inline))
float3 ComputeBaseAccumulationWeight(AccumulationPassCommonParams params, thread const float& fThisFrameReactiveFactor, thread const bool& bInMotionLastFrame, thread const float& fUpsampledWeight, thread const LockState& lockState)
{
    float fBaseAccumulation = ((1.0 * float(params.bIsExistingSample)) * (1.0 - fThisFrameReactiveFactor)) * (1.0 - params.fDepthClipFactor);
    float param = params.fHrVelocity * 10.0;
    float param_1 = float(bInMotionLastFrame);
    float param_2 = ffxSaturate(param);
    float param_3 = fBaseAccumulation;
    float param_4 = fUpsampledWeight * 10.0;
    float param_5 = ffxMax(param_1, param_2);
    float param_6 = fBaseAccumulation;
    float param_7 = ffxLerp(param_3, param_4, param_5);
    fBaseAccumulation = ffxMin(param_6, param_7);
    float param_8 = params.fHrVelocity / 20.0;
    float param_9 = fBaseAccumulation;
    float param_10 = fUpsampledWeight;
    float param_11 = ffxSaturate(param_8);
    float param_12 = fBaseAccumulation;
    float param_13 = ffxLerp(param_9, param_10, param_11);
    fBaseAccumulation = ffxMin(param_12, param_13);
    return float3(fBaseAccumulation);
}

static inline __attribute__((always_inline))
float3 YCoCgToRGB(thread const float3& fYCoCg)
{
    float3 fRgb = float3((fYCoCg.x + fYCoCg.y) - fYCoCg.z, fYCoCg.x + fYCoCg.z, (fYCoCg.x - fYCoCg.y) - fYCoCg.z);
    return fRgb;
}

static inline __attribute__((always_inline))
float3 ffxBroadcast3(thread const float& value)
{
    return float3(value);
}

static inline __attribute__((always_inline))
float3 ffxSaturate(thread const float3& x)
{
    float param = 0.0;
    float param_1 = 1.0;
    return fast::clamp(x, ffxBroadcast3(param), ffxBroadcast3(param_1));
}

static inline __attribute__((always_inline))
float3 ffxLerp(thread const float3& x, thread const float3& y, thread const float3& t)
{
    return mix(x, y, t);
}

static inline __attribute__((always_inline))
void RectifyHistory(AccumulationPassCommonParams params, thread const RectificationBox& clippingBox, thread float3& fHistoryColor, thread float3& fAccumulation, thread const float& fLockContributionThisFrame, thread const float& fTemporalReactiveFactor, thread const float& fLumaInstabilityFactor, constant cbFSR2_t& cbFSR2)
{
    float param = 1.0 / abs(DownscaleFactor(cbFSR2).x * DownscaleFactor(cbFSR2).y);
    float param_1 = 3.0;
    float param_2 = 20.0;
    float param_3 = ffxPow(param, param_1);
    float fScaleFactorInfluence = ffxMin(param_2, param_3);
    float param_4 = params.fHrVelocity / 20.0;
    float fVecolityFactor = ffxSaturate(param_4);
    float param_5 = params.fAccumulationMask;
    float param_6 = fVecolityFactor;
    float param_7 = params.fDepthClipFactor;
    float param_8 = ffxMax(param_5, param_6);
    float fBoxScaleT = ffxMax(param_7, param_8);
    float param_9 = fScaleFactorInfluence;
    float param_10 = 1.0;
    float param_11 = fBoxScaleT;
    float fBoxScale = ffxLerp(param_9, param_10, param_11);
    float3 fScaledBoxVec = clippingBox.boxVec * fBoxScale;
    float3 boxMin = clippingBox.boxCenter - fScaledBoxVec;
    float3 boxMax = clippingBox.boxCenter + fScaledBoxVec;
    float3 boxCenter = clippingBox.boxCenter;
    float boxVecSize = length(clippingBox.boxVec);
    float3 param_12 = clippingBox.aabbMin;
    float3 param_13 = boxMin;
    boxMin = ffxMax(param_12, param_13);
    float3 param_14 = clippingBox.aabbMax;
    float3 param_15 = boxMax;
    boxMax = ffxMin(param_14, param_15);
    bool _2356 = any(boxMin > fHistoryColor);
    bool _2364;
    if (!_2356)
    {
        _2364 = any(fHistoryColor > boxMax);
    }
    else
    {
        _2364 = _2356;
    }
    if (_2364)
    {
        float3 fClampedHistoryColor = fast::clamp(fHistoryColor, boxMin, boxMax);
        float param_16 = fLumaInstabilityFactor;
        float param_17 = fLockContributionThisFrame;
        float3 fHistoryContribution = float3(ffxMax(param_16, param_17));
        float fReactiveFactor = params.fDilatedReactiveFactor;
        float param_18 = fReactiveFactor;
        float param_19 = 0.5;
        float fReactiveContribution = 1.0 - ffxPow(param_18, param_19);
        fHistoryContribution *= fReactiveContribution;
        float3 param_20 = fHistoryContribution;
        float3 param_21 = fClampedHistoryColor;
        float3 param_22 = fHistoryColor;
        float3 param_23 = ffxSaturate(param_20);
        fHistoryColor = ffxLerp(param_21, param_22, param_23);
        float3 param_24 = fAccumulation;
        float3 param_25 = float3(0.100000001490116119384765625);
        float3 fAccumulationMin = ffxMin(param_24, param_25);
        float3 param_26 = fHistoryContribution;
        float3 param_27 = fAccumulationMin;
        float3 param_28 = fAccumulation;
        float3 param_29 = ffxSaturate(param_26);
        fAccumulation = ffxLerp(param_27, param_28, param_29);
    }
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

static inline __attribute__((always_inline))
void Accumulate(AccumulationPassCommonParams params, thread float3& fHistoryColor, thread float3& fAccumulation, thread float4& fUpsampledColorAndWeight)
{
    float3 param = float3(0.001000000047497451305389404296875);
    float3 param_1 = fAccumulation + fUpsampledColorAndWeight.www;
    fAccumulation = ffxMax(param, param_1);
    float3 param_2 = fUpsampledColorAndWeight.xyz;
    float3 param_3 = YCoCgToRGB(param_2);
    float3 param_4 = Tonemap(param_3);
    float3 _2247 = RGBToYCoCg(param_4);
    fUpsampledColorAndWeight.x = _2247.x;
    fUpsampledColorAndWeight.y = _2247.y;
    fUpsampledColorAndWeight.z = _2247.z;
    float3 param_5 = fHistoryColor;
    float3 param_6 = YCoCgToRGB(param_5);
    float3 param_7 = Tonemap(param_6);
    fHistoryColor = RGBToYCoCg(param_7);
    float3 fAlpha = fUpsampledColorAndWeight.www / fAccumulation;
    float3 param_8 = fHistoryColor;
    float3 param_9 = fUpsampledColorAndWeight.xyz;
    float3 param_10 = fAlpha;
    fHistoryColor = ffxLerp(param_8, param_9, param_10);
    float3 param_11 = fHistoryColor;
    fHistoryColor = YCoCgToRGB(param_11);
    float3 param_12 = fHistoryColor;
    fHistoryColor = InverseTonemap(param_12);
}

static inline __attribute__((always_inline))
float PreExposure(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fPreExposure;
}

static inline __attribute__((always_inline))
float3 UnprepareRgb(thread float3& fRgb, thread const float& fExposure, constant cbFSR2_t& cbFSR2)
{
    fRgb /= float3(fExposure);
    fRgb *= PreExposure(cbFSR2);
    return fRgb;
}

static inline __attribute__((always_inline))
float JitterSequenceLength(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fJitterSequenceLength;
}

static inline __attribute__((always_inline))
void StoreLockStatus(thread const int2& iPxPos, thread const float2& fLockstatus, texture2d<float, access::write> rw_lock_status)
{
    rw_lock_status.write(float4(fLockstatus, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void FinalizeLockStatus(AccumulationPassCommonParams params, thread float2& fLockStatus, thread const float& fUpsampledWeight, constant cbFSR2_t& cbFSR2, texture2d<float, access::write> rw_lock_status)
{
    float2 fEstimatedUvNextFrame = params.fHrUv - params.fMotionVector;
    float2 param = fEstimatedUvNextFrame;
    if (IsUvInside(param) == false)
    {
        float2 param_1 = fLockStatus;
        KillLock(param_1);
        fLockStatus = param_1;
    }
    else
    {
        float fLifetimeDecreaseLanczosMax = JitterSequenceLength(cbFSR2) * 0.061666667461395263671875;
        float fLifetimeDecrease = fUpsampledWeight / fLifetimeDecreaseLanczosMax;
        float param_2 = 0.0;
        float param_3 = fLockStatus.x - fLifetimeDecrease;
        fLockStatus.x = ffxMax(param_2, param_3);
    }
    int2 param_4 = params.iPxHrPos;
    float2 param_5 = fLockStatus;
    StoreLockStatus(param_4, param_5, rw_lock_status);
}

static inline __attribute__((always_inline))
float ComputeTemporalReactiveFactor(AccumulationPassCommonParams params, thread const float& fTemporalReactiveFactor)
{
    float param = 0.9900000095367431640625;
    float param_1 = fTemporalReactiveFactor;
    float fNewFactor = ffxMin(param, param_1);
    float param_2 = params.fHrVelocity;
    float param_3 = fNewFactor;
    float param_4 = 0.4000000059604644775390625;
    float param_5 = ffxSaturate(param_2);
    float param_6 = fNewFactor;
    float param_7 = ffxLerp(param_3, param_4, param_5);
    fNewFactor = ffxMax(param_6, param_7);
    float param_8 = params.fDepthClipFactor * 0.100000001490116119384765625;
    float param_9 = params.fDilatedReactiveFactor;
    float param_10 = fNewFactor * fNewFactor;
    float param_11 = ffxMax(param_8, param_9);
    fNewFactor = ffxMax(param_10, param_11);
    fNewFactor = params.bIsNewSample ? 1.0 : fNewFactor;
    float param_12 = params.fHrVelocity * 10.0;
    if (ffxSaturate(param_12) >= 1.0)
    {
        float param_13 = 0.001000000047497451305389404296875;
        float param_14 = fNewFactor;
        fNewFactor = ffxMax(param_13, param_14) * (-1.0);
    }
    return fNewFactor;
}

static inline __attribute__((always_inline))
void StoreInternalColorAndWeight(thread const int2& iPxPos, thread const float4& fColorAndWeight, texture2d<float, access::write> rw_internal_upscaled_color)
{
    rw_internal_upscaled_color.write(fColorAndWeight, uint2(iPxPos));
}

static inline __attribute__((always_inline))
void StoreUpscaledOutput(thread const int2& iPxPos, thread const float3& fColor, texture2d<float, access::write> rw_upscaled_output)
{
    rw_upscaled_output.write(float4(fColor, 1.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void WriteUpscaledOutput(thread const int2& iPxHrPos, thread const float3& fUpscaledColor, texture2d<float, access::write> rw_upscaled_output)
{
    int2 param = iPxHrPos;
    float3 param_1 = fUpscaledColor;
    StoreUpscaledOutput(param, param_1, rw_upscaled_output);
}

static inline __attribute__((always_inline))
void StoreNewLocks(thread const int2& iPxPos, thread const float& newLock, texture2d<float, access::read_write> rw_new_locks)
{
    rw_new_locks.write(float4(newLock, 0.0, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void Accumulate(thread const int2& iPxHrPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_imgMips, sampler s_LinearClamp, texture2d<float> r_prepared_input_color, texture2d<float> r_internal_upscaled_color, texture2d<float, access::write> rw_luma_history, texture2d<float> r_luma_history, texture2d<float, access::write> rw_internal_upscaled_color, texture2d<float, access::write> rw_upscaled_output, texture2d<float, access::write> rw_lock_status, texture2d<float, access::read_write> rw_new_locks, texture2d<float> r_lock_status, texture2d<float> r_dilated_motion_vectors, texture2d<float> r_input_exposure, texture2d<float> r_dilated_reactive_masks)
{
    int2 param = iPxHrPos;
    AccumulationPassCommonParams params = InitParams(param, cbFSR2, s_LinearClamp, r_prepared_input_color, r_dilated_motion_vectors, r_dilated_reactive_masks);
    float3 fHistoryColor = float3(0.0);
    float2 param_1;
    InitializeNewLockSample(param_1);
    float2 fLockStatus = param_1;
    float fTemporalReactiveFactor = 0.0;
    bool bInMotionLastFrame = false;
    LockState lockState = LockState{ short(false), short(false) };
    bool _2791;
    if (bool(params.bIsExistingSample))
    {
        _2791 = !bool(params.bIsResetFrame);
    }
    else
    {
        _2791 = bool(params.bIsExistingSample);
    }
    if (_2791)
    {
        float3 param_2;
        float param_3;
        bool param_4;
        ReprojectHistoryColor(params, param_2, param_3, param_4, cbFSR2, r_internal_upscaled_color, r_input_exposure);
        fHistoryColor = param_2;
        fTemporalReactiveFactor = param_3;
        bInMotionLastFrame = param_4;
        float2 param_5;
        LockState _2804 = ReprojectHistoryLockStatus(params, param_5, s_LinearClamp, rw_new_locks, r_lock_status);
        fLockStatus = param_5;
        lockState = _2804;
    }
    float param_6 = params.fDilatedReactiveFactor;
    float param_7 = fTemporalReactiveFactor;
    float fThisFrameReactiveFactor = ffxMax(param_6, param_7);
    float fLuminanceDiff = 0.0;
    float fLockContributionThisFrame = 0.0;
    AccumulationPassCommonParams param_8 = params;
    float param_9 = fThisFrameReactiveFactor;
    LockState param_10 = lockState;
    float2 param_11 = fLockStatus;
    float param_12;
    float param_13;
    UpdateLockStatus(param_8, param_9, param_10, param_11, param_12, param_13, cbFSR2, r_imgMips, s_LinearClamp, r_input_exposure);
    fThisFrameReactiveFactor = param_9;
    fLockStatus = param_11;
    fLockContributionThisFrame = param_12;
    fLuminanceDiff = param_13;
    RectificationBox clippingBox;
    RectificationBox param_14 = clippingBox;
    float param_15 = fThisFrameReactiveFactor;
    float4 _2837 = ComputeUpsampledColorAndWeight(params, param_14, param_15, cbFSR2, r_prepared_input_color);
    clippingBox = param_14;
    float4 fUpsampledColorAndWeight = _2837;
    RectificationBox param_16 = clippingBox;
    float param_17 = fThisFrameReactiveFactor;
    float param_18 = fLuminanceDiff;
    float _2847 = ComputeLumaInstabilityFactor(params, param_16, param_17, param_18, s_LinearClamp, rw_luma_history, r_luma_history);
    float fLumaInstabilityFactor = _2847;
    float param_19 = fThisFrameReactiveFactor;
    bool param_20 = bInMotionLastFrame;
    float param_21 = fUpsampledColorAndWeight.w;
    LockState param_22 = lockState;
    float3 fAccumulation = ComputeBaseAccumulationWeight(params, param_19, param_20, param_21, param_22);
    if (bool(params.bIsNewSample))
    {
        float3 param_23 = fUpsampledColorAndWeight.xyz;
        fHistoryColor = YCoCgToRGB(param_23);
    }
    else
    {
        RectificationBox param_24 = clippingBox;
        float3 param_25 = fHistoryColor;
        float3 param_26 = fAccumulation;
        float param_27 = fLockContributionThisFrame;
        float param_28 = fThisFrameReactiveFactor;
        float param_29 = fLumaInstabilityFactor;
        RectifyHistory(params, param_24, param_25, param_26, param_27, param_28, param_29, cbFSR2);
        fHistoryColor = param_25;
        fAccumulation = param_26;
        float3 param_30 = fHistoryColor;
        float3 param_31 = fAccumulation;
        float4 param_32 = fUpsampledColorAndWeight;
        Accumulate(params, param_30, param_31, param_32);
        fHistoryColor = param_30;
    }
    float3 param_33 = fHistoryColor;
    float param_34 = Exposure(r_input_exposure);
    float3 _2898 = UnprepareRgb(param_33, param_34, cbFSR2);
    fHistoryColor = _2898;
    float2 param_35 = fLockStatus;
    float param_36 = fUpsampledColorAndWeight.w;
    FinalizeLockStatus(params, param_35, param_36, cbFSR2, rw_lock_status);
    float param_37 = fThisFrameReactiveFactor;
    fTemporalReactiveFactor = ComputeTemporalReactiveFactor(params, param_37);
    int2 param_38 = iPxHrPos;
    float4 param_39 = float4(fHistoryColor, fTemporalReactiveFactor);
    StoreInternalColorAndWeight(param_38, param_39, rw_internal_upscaled_color);
    int2 param_40 = iPxHrPos;
    float3 param_41 = fHistoryColor;
    WriteUpscaledOutput(param_40, param_41, rw_upscaled_output);
    int2 param_42 = iPxHrPos;
    float param_43 = 0.0;
    StoreNewLocks(param_42, param_43, rw_new_locks);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint2 uGroupId = gl_WorkGroupID.xy;
    uint GroupRows = ((uint(DisplaySize((*spvDescriptorSet1.cbFSR2)).y) + 8u) - 1u) / 8u;
    uGroupId.y = (GroupRows - uGroupId.y) - 1u;
    uint2 uDispatchThreadId = (uGroupId * uint2(8u)) + gl_LocalInvocationID.xy;
    int2 param = int2(uDispatchThreadId);
    Accumulate(param, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.r_imgMips, spvDescriptorSet0.s_LinearClamp, spvDescriptorSet1.r_prepared_input_color, spvDescriptorSet1.r_internal_upscaled_color, spvDescriptorSet1.rw_luma_history, spvDescriptorSet1.r_luma_history, spvDescriptorSet1.rw_internal_upscaled_color, spvDescriptorSet1.rw_upscaled_output, spvDescriptorSet1.rw_lock_status, spvDescriptorSet1.rw_new_locks, spvDescriptorSet1.r_lock_status, spvDescriptorSet1.r_dilated_motion_vectors, spvDescriptorSet1.r_input_exposure, spvDescriptorSet1.r_dilated_reactive_masks);
}

