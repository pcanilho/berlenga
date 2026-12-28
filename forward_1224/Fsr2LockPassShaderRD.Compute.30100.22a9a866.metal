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

struct spvDescriptorSetBuffer0
{
    sampler s_PointClamp [[id(0)]];
    sampler s_LinearClamp [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> r_lock_input_luma [[id(0)]];
    texture2d<float, access::write> rw_new_locks [[id(1)]];
    texture2d<uint, access::write> rw_reconstructed_previous_nearest_depth [[id(2)]];
    constant cbFSR2_t* cbFSR2 [[id(3)]];
};

constant spvUnsafeArray<uint, 4> _382 = spvUnsafeArray<uint, 4>({ 27u, 54u, 216u, 432u });

static inline __attribute__((always_inline))
float LoadLockInputLuma(thread const int2& iPxPos, texture2d<float> r_lock_input_luma)
{
    return r_lock_input_luma.read(uint2(iPxPos), 0).x;
}

static inline __attribute__((always_inline))
int2 RenderSize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iRenderSize;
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
    int _152;
    if (iPxOffset.x < 0)
    {
        int param = result.x;
        int param_1 = 0;
        _152 = ffxMax(param, param_1);
    }
    else
    {
        _152 = result.x;
    }
    result.x = _152;
    int _168;
    if (iPxOffset.x > 0)
    {
        int param_2 = result.x;
        int param_3 = iTextureSize.x - 1;
        _168 = ffxMin(param_2, param_3);
    }
    else
    {
        _168 = result.x;
    }
    result.x = _168;
    int _189;
    if (iPxOffset.y < 0)
    {
        int param_4 = result.y;
        int param_5 = 0;
        _189 = ffxMax(param_4, param_5);
    }
    else
    {
        _189 = result.y;
    }
    result.y = _189;
    int _205;
    if (iPxOffset.y > 0)
    {
        int param_6 = result.y;
        int param_7 = iTextureSize.y - 1;
        _205 = ffxMin(param_6, param_7);
    }
    else
    {
        _205 = result.y;
    }
    result.y = _205;
    return result;
}

static inline __attribute__((always_inline))
float ffxMax(thread const float& x, thread const float& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float ffxMin(thread const float& x, thread const float& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
bool ComputeThinFeatureConfidence(thread const int2& pos, constant cbFSR2_t& cbFSR2, texture2d<float> r_lock_input_luma)
{
    int2 param = pos;
    float fNucleus = LoadLockInputLuma(param, r_lock_input_luma);
    float similar_threshold = 1.0499999523162841796875;
    float dissimilarLumaMin = 3.4028234663852885981170418348452e+38;
    float dissimilarLumaMax = 0.0;
    uint mask = 16u;
    int idx = 0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++, idx++)
        {
            if ((x == 0) && (y == 0))
            {
                continue;
            }
            int2 param_1 = pos;
            int2 param_2 = int2(x, y);
            int2 param_3 = RenderSize(cbFSR2);
            int2 samplePos = ClampLoad(param_1, param_2, param_3);
            int2 param_4 = samplePos;
            float sampleLuma = LoadLockInputLuma(param_4, r_lock_input_luma);
            float param_5 = sampleLuma;
            float param_6 = fNucleus;
            float param_7 = sampleLuma;
            float param_8 = fNucleus;
            float difference = ffxMax(param_5, param_6) / ffxMin(param_7, param_8);
            if ((difference > 0.0) && (difference < similar_threshold))
            {
                mask |= (1u << uint(idx));
            }
            else
            {
                float param_9 = dissimilarLumaMin;
                float param_10 = sampleLuma;
                dissimilarLumaMin = ffxMin(param_9, param_10);
                float param_11 = dissimilarLumaMax;
                float param_12 = sampleLuma;
                dissimilarLumaMax = ffxMax(param_11, param_12);
            }
        }
    }
    bool isRidge = (fNucleus > dissimilarLumaMax) || (fNucleus < dissimilarLumaMin);
    if (false == isRidge)
    {
        return false;
    }
    for (int i = 0; i < 4; i++)
    {
        if ((mask & _382[i]) == _382[i])
        {
            return false;
        }
    }
    return true;
}

static inline __attribute__((always_inline))
float2 Jitter(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fJitter;
}

static inline __attribute__((always_inline))
int2 DisplaySize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iDisplaySize;
}

static inline __attribute__((always_inline))
int2 ComputeHrPosFromLrPos(thread const int2& iPxLrPos, constant cbFSR2_t& cbFSR2)
{
    float2 fSrcJitteredPos = (float2(iPxLrPos) + float2(0.5)) - Jitter(cbFSR2);
    float2 fLrPosInHr = (fSrcJitteredPos / float2(RenderSize(cbFSR2))) * float2(DisplaySize(cbFSR2));
    int2 iPxHrPos = int2(floor(fLrPosInHr));
    return iPxHrPos;
}

static inline __attribute__((always_inline))
void StoreNewLocks(thread const int2& iPxPos, thread const float& newLock, texture2d<float, access::write> rw_new_locks)
{
    rw_new_locks.write(float4(newLock, 0.0, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void SetReconstructedDepth(thread const int2& iPxSample, thread const uint& uValue, texture2d<uint, access::write> rw_reconstructed_previous_nearest_depth)
{
    rw_reconstructed_previous_nearest_depth.write(uint4(uValue, 0u, 0u, 0u), uint2(iPxSample));
}

static inline __attribute__((always_inline))
void ClearResourcesForNextFrame(thread const int2& iPxHrPos, constant cbFSR2_t& cbFSR2, texture2d<uint, access::write> rw_reconstructed_previous_nearest_depth)
{
    if (all(iPxHrPos < RenderSize(cbFSR2)))
    {
        int2 param = iPxHrPos;
        uint param_1 = 0u;
        SetReconstructedDepth(param, param_1, rw_reconstructed_previous_nearest_depth);
    }
}

static inline __attribute__((always_inline))
void ComputeLock(thread const int2& iPxLrPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_lock_input_luma, texture2d<float, access::write> rw_new_locks, texture2d<uint, access::write> rw_reconstructed_previous_nearest_depth)
{
    int2 param = iPxLrPos;
    if (ComputeThinFeatureConfidence(param, cbFSR2, r_lock_input_luma))
    {
        int2 param_1 = iPxLrPos;
        int2 param_2 = ComputeHrPosFromLrPos(param_1, cbFSR2);
        float param_3 = 1.0;
        StoreNewLocks(param_2, param_3, rw_new_locks);
    }
    int2 param_4 = iPxLrPos;
    ClearResourcesForNextFrame(param_4, cbFSR2, rw_reconstructed_previous_nearest_depth);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    uint2 uDispatchThreadId = (gl_WorkGroupID.xy * uint2(8u)) + gl_LocalInvocationID.xy;
    int2 param = int2(uDispatchThreadId);
    ComputeLock(param, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.r_lock_input_luma, spvDescriptorSet1.rw_new_locks, spvDescriptorSet1.rw_reconstructed_previous_nearest_depth);
}

