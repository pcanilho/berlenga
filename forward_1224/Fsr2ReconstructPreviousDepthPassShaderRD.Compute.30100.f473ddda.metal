#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wmissing-braces"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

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
    texture2d<float> r_input_motion_vectors [[id(0)]];
    texture2d<float> r_input_depth [[id(1)]];
    texture2d<float> r_input_color_jittered [[id(2)]];
    texture2d<float> r_input_exposure [[id(3)]];
    texture2d<float> r_luma_history [[id(4)]];
    texture2d<uint, access::read_write> rw_reconstructed_previous_nearest_depth [[id(5)]];
    texture2d<float, access::write> rw_dilated_motion_vectors [[id(6)]];
    texture2d<float, access::write> rw_dilatedDepth [[id(7)]];
    texture2d<float, access::write> rw_prepared_input_color [[id(8)]];
    texture2d<float> rw_luma_history [[id(9)]];
    texture2d<float, access::write> rw_lock_input_luma [[id(10)]];
    constant cbFSR2_t* cbFSR2 [[id(11)]];
};

constant spvUnsafeArray<int2, 9> _533 = spvUnsafeArray<int2, 9>({ int2(0), int2(1, 0), int2(0, 1), int2(0, -1), int2(-1, 0), int2(-1, 1), int2(1), int2(-1), int2(1, -1) });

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
bool IsOnScreen(thread const int2& pos, thread const int2& size)
{
    return all(uint2(pos) < uint2(size));
}

static inline __attribute__((always_inline))
void FindNearestDepth(thread const int2& iPxPos, thread const int2& iPxSize, thread float& fNearestDepth, thread int2& fNearestDepthCoord, texture2d<float> r_input_depth)
{
    int iSampleIndex = 0;
    iSampleIndex = 0;
    spvUnsafeArray<float, 9> depth;
    for (; iSampleIndex < 9; iSampleIndex++)
    {
        int2 iPos = iPxPos + _533[iSampleIndex];
        int2 param = iPos;
        depth[iSampleIndex] = LoadInputDepth(param, r_input_depth);
    }
    fNearestDepthCoord = iPxPos;
    fNearestDepth = depth[0];
    iSampleIndex = 1;
    for (; iSampleIndex < 9; iSampleIndex++)
    {
        int2 iPos_1 = iPxPos + _533[iSampleIndex];
        int2 param_1 = iPos_1;
        int2 param_2 = iPxSize;
        if (IsOnScreen(param_1, param_2))
        {
            float fNdDepth = depth[iSampleIndex];
            if (fNdDepth > fNearestDepth)
            {
                fNearestDepthCoord = iPos_1;
                fNearestDepth = fNdDepth;
            }
        }
    }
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
void StoreDilatedDepth(thread const int2& iPxPos, thread const float& fDepth, texture2d<float, access::write> rw_dilatedDepth)
{
    rw_dilatedDepth.write(float4(fDepth, 0.0, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void StoreDilatedMotionVector(thread const int2& iPxPos, thread const float2& fMotionVector, texture2d<float, access::write> rw_dilated_motion_vectors)
{
    rw_dilated_motion_vectors.write(float4(fMotionVector, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
int2 DisplaySize(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iDisplaySize;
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
void StoreReconstructedDepth(thread const int2& iPxSample, thread const float& fDepth, texture2d<uint, access::read_write> rw_reconstructed_previous_nearest_depth)
{
    uint uDepth = as_type<uint>(fDepth);
    uint _292 = rw_reconstructed_previous_nearest_depth.atomic_fetch_max(uint2(iPxSample), uDepth).x;
}

static inline __attribute__((always_inline))
void ReconstructPrevDepth(thread const int2& iPxPos, thread const float& fDepth, thread float2& fMotionVector, thread const int2& iPxDepthSize, constant cbFSR2_t& cbFSR2, texture2d<uint, access::read_write> rw_reconstructed_previous_nearest_depth)
{
    fMotionVector *= float(length(fMotionVector * float2(DisplaySize(cbFSR2))) > 0.100000001490116119384765625);
    float2 fUv = (float2(iPxPos) + float2(0.5)) / float2(iPxDepthSize);
    float2 fReprojectedUv = fUv + fMotionVector;
    float2 param = fReprojectedUv;
    int2 param_1 = RenderSize(cbFSR2);
    BilinearSamplingData bilinearInfo = GetBilinearSamplingData(param, param_1);
    for (int iSampleIndex = 0; iSampleIndex < 4; iSampleIndex++)
    {
        int2 iOffset = bilinearInfo.iOffsets[iSampleIndex];
        float fWeight = bilinearInfo.fWeights[iSampleIndex];
        if (fWeight > 0.00999999977648258209228515625)
        {
            int2 iStorePos = bilinearInfo.iBasePos + iOffset;
            int2 param_2 = iStorePos;
            int2 param_3 = iPxDepthSize;
            if (IsOnScreen(param_2, param_3))
            {
                int2 param_4 = iStorePos;
                float param_5 = fDepth;
                StoreReconstructedDepth(param_4, param_5, rw_reconstructed_previous_nearest_depth);
            }
        }
    }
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
float PreExposure(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fPreExposure;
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
float RGBToLuma(thread const float3& fLinearRgb)
{
    return dot(fLinearRgb, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
}

static inline __attribute__((always_inline))
float ffxPow(thread const float& x, thread const float& y)
{
    return powr(x, y);
}

static inline __attribute__((always_inline))
float RGBToPerceivedLuma(thread const float3& fLinearRgb)
{
    float3 param = fLinearRgb;
    float fLuminance = RGBToLuma(param);
    float fPercievedLuminance = 0.0;
    if (fLuminance <= 0.008856452070176601409912109375)
    {
        fPercievedLuminance = fLuminance * 903.29632568359375;
    }
    else
    {
        float param_1 = fLuminance;
        float param_2 = 0.3333333432674407958984375;
        fPercievedLuminance = (ffxPow(param_1, param_2) * 116.0) - 16.0;
    }
    return fPercievedLuminance * 0.00999999977648258209228515625;
}

static inline __attribute__((always_inline))
float ComputeLockInputLuma(thread const int2& iPxLrPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, texture2d<float> r_input_exposure)
{
    int2 param = iPxLrPos;
    float3 param_1 = float3(0.0);
    float3 param_2 = LoadInputColor(param, r_input_color_jittered);
    float3 fRgb = ffxMax(param_1, param_2);
    fRgb /= float3(PreExposure(cbFSR2));
    fRgb *= Exposure(r_input_exposure);
    float3 param_3 = fRgb;
    fRgb = Tonemap(param_3);
    float3 param_4 = fRgb;
    float param_5 = RGBToPerceivedLuma(param_4);
    float param_6 = 0.16666667163372039794921875;
    float fLockInputLuma = ffxPow(param_5, param_6);
    return fLockInputLuma;
}

static inline __attribute__((always_inline))
void StoreLockInputLuma(thread const int2& iPxPos, thread const float& fLuma, texture2d<float, access::write> rw_lock_input_luma)
{
    rw_lock_input_luma.write(float4(fLuma, 0.0, 0.0, 0.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void ReconstructAndDilate(thread const int2& iPxLrPos, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_depth, texture2d<float> r_input_color_jittered, texture2d<float> r_input_motion_vectors, texture2d<float, access::write> rw_lock_input_luma, texture2d<uint, access::read_write> rw_reconstructed_previous_nearest_depth, texture2d<float, access::write> rw_dilatedDepth, texture2d<float, access::write> rw_dilated_motion_vectors, texture2d<float> r_input_exposure)
{
    int2 param = iPxLrPos;
    int2 param_1 = RenderSize(cbFSR2);
    float param_2;
    int2 param_3;
    FindNearestDepth(param, param_1, param_2, param_3, r_input_depth);
    float fDilatedDepth = param_2;
    int2 iNearestDepthCoord = param_3;
    int2 iSamplePos = iPxLrPos;
    int2 iMotionVectorPos = iNearestDepthCoord;
    int2 param_4 = iMotionVectorPos;
    float2 fDilatedMotionVector = LoadInputMotionVector(param_4, cbFSR2, r_input_depth, r_input_motion_vectors);
    int2 param_5 = iPxLrPos;
    float param_6 = fDilatedDepth;
    StoreDilatedDepth(param_5, param_6, rw_dilatedDepth);
    int2 param_7 = iPxLrPos;
    float2 param_8 = fDilatedMotionVector;
    StoreDilatedMotionVector(param_7, param_8, rw_dilated_motion_vectors);
    int2 param_9 = iPxLrPos;
    float param_10 = fDilatedDepth;
    float2 param_11 = fDilatedMotionVector;
    int2 param_12 = RenderSize(cbFSR2);
    ReconstructPrevDepth(param_9, param_10, param_11, param_12, cbFSR2, rw_reconstructed_previous_nearest_depth);
    int2 param_13 = iPxLrPos;
    float fLockInputLuma = ComputeLockInputLuma(param_13, cbFSR2, r_input_color_jittered, r_input_exposure);
    int2 param_14 = iPxLrPos;
    float param_15 = fLockInputLuma;
    StoreLockInputLuma(param_14, param_15, rw_lock_input_luma);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 param = int2(short2(ushort2(gl_GlobalInvocationID.xy)));
    ReconstructAndDilate(param, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.r_input_depth, spvDescriptorSet1.r_input_color_jittered, spvDescriptorSet1.r_input_motion_vectors, spvDescriptorSet1.rw_lock_input_luma, spvDescriptorSet1.rw_reconstructed_previous_nearest_depth, spvDescriptorSet1.rw_dilatedDepth, spvDescriptorSet1.rw_dilated_motion_vectors, spvDescriptorSet1.r_input_exposure);
}

