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

template<typename T>
inline T spvQuadSwap(T value, uint dir)
{
    return quad_shuffle_xor(value, dir + 1);
}

template<>
inline bool spvQuadSwap(bool value, uint dir)
{
    return !!quad_shuffle_xor((ushort)value, dir + 1);
}

template<uint N>
inline vec<bool, N> spvQuadSwap(vec<bool, N> value, uint dir)
{
    return (vec<bool, N>)quad_shuffle_xor((vec<ushort, N>)value, dir + 1);
}

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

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

struct cbSPD_t
{
    uint mips;
    uint numWorkGroups;
    uint2 workGroupOffset;
    uint2 renderSize;
};

struct spvDescriptorSetBuffer0
{
    sampler s_PointClamp [[id(0)]];
    sampler s_LinearClamp [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> r_input_color_jittered [[id(0)]];
    texture2d<uint, access::read_write> rw_spd_global_atomic [[id(1)]];
    texture2d<float, access::read_write> rw_img_mip_shading_change [[id(2)]];
    texture2d<float, access::read_write> rw_img_mip_5 [[id(3)]];
    texture2d<float, access::read_write> rw_auto_exposure [[id(4)]];
    constant cbFSR2_t* cbFSR2 [[id(5)]];
    constant cbSPD_t* cbSPD [[id(6)]];
};

static inline __attribute__((always_inline))
uint MipCount(constant cbSPD_t& cbSPD)
{
    return cbSPD.mips;
}

static inline __attribute__((always_inline))
uint NumWorkGroups(constant cbSPD_t& cbSPD)
{
    return cbSPD.numWorkGroups;
}

static inline __attribute__((always_inline))
uint2 WorkGroupOffset(constant cbSPD_t& cbSPD)
{
    return cbSPD.workGroupOffset;
}

static inline __attribute__((always_inline))
uint _bitfieldExtract(thread const uint& src, thread const uint& off, thread const uint& bits)
{
    return extract_bits(src, uint(int(off)), uint(int(bits)));
}

static inline __attribute__((always_inline))
uint bitfieldInsertMask(thread const uint& src, thread const uint& ins, thread const uint& bits)
{
    return insert_bits(src, ins, uint(0), uint(int(bits)));
}

static inline __attribute__((always_inline))
uint2 ffxRemapForWaveReduction(thread const uint& a)
{
    uint param = a;
    uint param_1 = 2u;
    uint param_2 = 3u;
    uint param_3 = _bitfieldExtract(param, param_1, param_2);
    uint param_4 = a;
    uint param_5 = 1u;
    uint param_6 = a;
    uint param_7 = 3u;
    uint param_8 = 3u;
    uint param_9 = a;
    uint param_10 = 1u;
    uint param_11 = 2u;
    uint param_12 = _bitfieldExtract(param_6, param_7, param_8);
    uint param_13 = _bitfieldExtract(param_9, param_10, param_11);
    uint param_14 = 2u;
    return uint2(bitfieldInsertMask(param_3, param_4, param_5), bitfieldInsertMask(param_12, param_13, param_14));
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
int2 InputColorResourceDimensions(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iInputColorResourceDimensions;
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
float3 SampleInputColor(thread const float2& fUV, texture2d<float> r_input_color_jittered, sampler s_LinearClamp)
{
    return r_input_color_jittered.sample(s_LinearClamp, fUV, level(0.0)).xyz;
}

static inline __attribute__((always_inline))
float PreExposure(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fPreExposure;
}

static inline __attribute__((always_inline))
float RGBToLuma(thread const float3& fLinearRgb)
{
    return dot(fLinearRgb, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875));
}

static inline __attribute__((always_inline))
float ffxMax(thread const float& x, thread const float& y)
{
    return fast::max(x, y);
}

static inline __attribute__((always_inline))
float4 SpdLoadSourceImage(thread const float2& tex, thread const uint& slice, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp)
{
    float2 fUv = ((tex + float2(0.5)) + Jitter(cbFSR2)) / float2(RenderSize(cbFSR2));
    float2 param = fUv;
    int2 param_1 = RenderSize(cbFSR2);
    int2 param_2 = InputColorResourceDimensions(cbFSR2);
    fUv = ClampUv(param, param_1, param_2);
    float2 param_3 = fUv;
    float3 fRgb = SampleInputColor(param_3, r_input_color_jittered, s_LinearClamp);
    fRgb /= float3(PreExposure(cbFSR2));
    float3 param_4 = fRgb;
    float param_5 = 0.001000000047497451305389404296875;
    float param_6 = RGBToLuma(param_4);
    float fLogLuma = log(ffxMax(param_5, param_6));
    float result = all(tex < float2(RenderSize(cbFSR2))) ? fLogLuma : 0.0;
    return float4(result, 0.0, 0.0, 0.0);
}

static inline __attribute__((always_inline))
float4 SpdReduce4(thread const float4& v0, thread const float4& v1, thread const float4& v2, thread const float4& v3)
{
    return (((v0 + v1) + v2) + v3) * 0.25;
}

static inline __attribute__((always_inline))
float4 SpdReduceLoadSourceImage4(thread const uint2& i0, thread const uint2& i1, thread const uint2& i2, thread const uint2& i3, thread const uint& slice, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp)
{
    float2 param = float2(int2(i0));
    uint param_1 = slice;
    float4 v0 = SpdLoadSourceImage(param, param_1, cbFSR2, r_input_color_jittered, s_LinearClamp);
    float2 param_2 = float2(int2(i1));
    uint param_3 = slice;
    float4 v1 = SpdLoadSourceImage(param_2, param_3, cbFSR2, r_input_color_jittered, s_LinearClamp);
    float2 param_4 = float2(int2(i2));
    uint param_5 = slice;
    float4 v2 = SpdLoadSourceImage(param_4, param_5, cbFSR2, r_input_color_jittered, s_LinearClamp);
    float2 param_6 = float2(int2(i3));
    uint param_7 = slice;
    float4 v3 = SpdLoadSourceImage(param_6, param_7, cbFSR2, r_input_color_jittered, s_LinearClamp);
    float4 param_8 = v0;
    float4 param_9 = v1;
    float4 param_10 = v2;
    float4 param_11 = v3;
    return SpdReduce4(param_8, param_9, param_10, param_11);
}

static inline __attribute__((always_inline))
float4 SpdReduceLoadSourceImage(thread const uint2& base, thread const uint& slice, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp)
{
    uint2 param = base + uint2(0u);
    uint2 param_1 = base + uint2(0u, 1u);
    uint2 param_2 = base + uint2(1u, 0u);
    uint2 param_3 = base + uint2(1u);
    uint param_4 = slice;
    return SpdReduceLoadSourceImage4(param, param_1, param_2, param_3, param_4, cbFSR2, r_input_color_jittered, s_LinearClamp);
}

static inline __attribute__((always_inline))
int LumaMipLevelToUse(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.iLumaMipLevelToUse;
}

static inline __attribute__((always_inline))
void SPD_SetMipmap(thread const int2& iPxPos, thread const uint& slice, thread const float& value, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change)
{
    switch (slice)
    {
        case 4u:
        {
            rw_img_mip_shading_change.write(float4(value, 0.0, 0.0, 0.0), uint2(iPxPos));
            break;
        }
        case 5u:
        {
            rw_img_mip_5.write(float4(value, 0.0, 0.0, 0.0), uint2(iPxPos));
            break;
        }
        default:
        {
            spvImageFence(rw_img_mip_shading_change);
            rw_img_mip_shading_change.write(float4(rw_img_mip_shading_change.read(uint2(iPxPos)).x, 0.0, 0.0, 0.0), uint2(iPxPos));
            break;
        }
    }
}

static inline __attribute__((always_inline))
float2 SPD_LoadExposureBuffer(texture2d<float, access::read_write> rw_auto_exposure)
{
    spvImageFence(rw_auto_exposure);
    return rw_auto_exposure.read(uint2(int2(0))).xy;
}

static inline __attribute__((always_inline))
float DeltaTime(constant cbFSR2_t& cbFSR2)
{
    return cbFSR2.fDeltaTime;
}

static inline __attribute__((always_inline))
float ffxPow(thread const float& x, thread const float& y)
{
    return powr(x, y);
}

static inline __attribute__((always_inline))
float ComputeAutoExposureFromLavg(thread float& Lavg)
{
    Lavg = exp(Lavg);
    float ExposureISO100 = log2((Lavg * 100.0) / 12.5);
    float param = 2.0;
    float param_1 = ExposureISO100;
    float Lmax = 1.2000000476837158203125 * ffxPow(param, param_1);
    return 1.0 / Lmax;
}

static inline __attribute__((always_inline))
void SPD_SetExposureBuffer(thread const float2& value, texture2d<float, access::read_write> rw_auto_exposure)
{
    rw_auto_exposure.write(float4(value, 0.0, 0.0), uint2(int2(0)));
}

static inline __attribute__((always_inline))
void SpdStore(thread const int2& pix, thread const float4& outValue, thread const uint& index, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change)
{
    if ((index == uint(LumaMipLevelToUse(cbFSR2))) || (index == 5u))
    {
        int2 param = pix;
        uint param_1 = index;
        float param_2 = outValue.x;
        SPD_SetMipmap(param, param_1, param_2, rw_img_mip_5, rw_img_mip_shading_change);
    }
    if (index == (MipCount(cbSPD) - 1u))
    {
        if (all(pix == int2(0)))
        {
            float prev = SPD_LoadExposureBuffer(rw_auto_exposure).y;
            float result = outValue.x;
            if (prev < 100000000.0)
            {
                float rate = 1.0;
                result = prev + ((result - prev) * (1.0 - exp((-DeltaTime(cbFSR2)) * rate)));
            }
            float param_3 = result;
            float _647 = ComputeAutoExposureFromLavg(param_3);
            float2 spdOutput = float2(_647, result);
            float2 param_4 = spdOutput;
            SPD_SetExposureBuffer(param_4, rw_auto_exposure);
        }
    }
}

static inline __attribute__((always_inline))
float4 SpdReduceQuad(thread const float4& v)
{
    float4 v0 = v;
    float4 v1 = spvQuadSwap(v, 0u);
    float4 v2 = spvQuadSwap(v, 1u);
    float4 v3 = spvQuadSwap(v, 2u);
    float4 param = v0;
    float4 param_1 = v1;
    float4 param_2 = v2;
    float4 param_3 = v3;
    return SpdReduce4(param, param_1, param_2, param_3);
}

static inline __attribute__((always_inline))
void SpdStoreIntermediate(thread const uint& x, thread const uint& y, thread const float4& value, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    spdIntermediateR[x][y] = value.x;
    spdIntermediateG[x][y] = value.y;
    spdIntermediateB[x][y] = value.z;
    spdIntermediateA[x][y] = value.w;
}

static inline __attribute__((always_inline))
void SpdDownsampleMips_0_1_Intrinsics(thread const uint& x, thread const uint& y, thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mip, thread const uint& slice, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    int2 tex = int2(workGroupID * uint2(64u)) + int2(int(x * 2u), int(y * 2u));
    int2 pix = int2(workGroupID * uint2(32u)) + int2(int(x), int(y));
    uint2 param = uint2(tex);
    uint param_1 = slice;
    spvUnsafeArray<float4, 4> v;
    v[0] = SpdReduceLoadSourceImage(param, param_1, cbFSR2, r_input_color_jittered, s_LinearClamp);
    int2 param_2 = pix;
    float4 param_3 = v[0];
    uint param_4 = 0u;
    uint param_5 = slice;
    SpdStore(param_2, param_3, param_4, param_5, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    tex = int2(workGroupID * uint2(64u)) + int2(int((x * 2u) + 32u), int(y * 2u));
    pix = int2(workGroupID * uint2(32u)) + int2(int(x + 16u), int(y));
    uint2 param_6 = uint2(tex);
    uint param_7 = slice;
    v[1] = SpdReduceLoadSourceImage(param_6, param_7, cbFSR2, r_input_color_jittered, s_LinearClamp);
    int2 param_8 = pix;
    float4 param_9 = v[1];
    uint param_10 = 0u;
    uint param_11 = slice;
    SpdStore(param_8, param_9, param_10, param_11, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    tex = int2(workGroupID * uint2(64u)) + int2(int(x * 2u), int((y * 2u) + 32u));
    pix = int2(workGroupID * uint2(32u)) + int2(int(x), int(y + 16u));
    uint2 param_12 = uint2(tex);
    uint param_13 = slice;
    v[2] = SpdReduceLoadSourceImage(param_12, param_13, cbFSR2, r_input_color_jittered, s_LinearClamp);
    int2 param_14 = pix;
    float4 param_15 = v[2];
    uint param_16 = 0u;
    uint param_17 = slice;
    SpdStore(param_14, param_15, param_16, param_17, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    tex = int2(workGroupID * uint2(64u)) + int2(int((x * 2u) + 32u), int((y * 2u) + 32u));
    pix = int2(workGroupID * uint2(32u)) + int2(int(x + 16u), int(y + 16u));
    uint2 param_18 = uint2(tex);
    uint param_19 = slice;
    v[3] = SpdReduceLoadSourceImage(param_18, param_19, cbFSR2, r_input_color_jittered, s_LinearClamp);
    int2 param_20 = pix;
    float4 param_21 = v[3];
    uint param_22 = 0u;
    uint param_23 = slice;
    SpdStore(param_20, param_21, param_22, param_23, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    if (mip <= 1u)
    {
        return;
    }
    float4 param_24 = v[0];
    v[0] = SpdReduceQuad(param_24);
    float4 param_25 = v[1];
    v[1] = SpdReduceQuad(param_25);
    float4 param_26 = v[2];
    v[2] = SpdReduceQuad(param_26);
    float4 param_27 = v[3];
    v[3] = SpdReduceQuad(param_27);
    if ((localInvocationIndex % 4u) == 0u)
    {
        int2 param_28 = int2(workGroupID * uint2(16u)) + int2(int(x / 2u), int(y / 2u));
        float4 param_29 = v[0];
        uint param_30 = 1u;
        uint param_31 = slice;
        SpdStore(param_28, param_29, param_30, param_31, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
        uint param_32 = x / 2u;
        uint param_33 = y / 2u;
        float4 param_34 = v[0];
        SpdStoreIntermediate(param_32, param_33, param_34, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        int2 param_35 = int2(workGroupID * uint2(16u)) + int2(int((x / 2u) + 8u), int(y / 2u));
        float4 param_36 = v[1];
        uint param_37 = 1u;
        uint param_38 = slice;
        SpdStore(param_35, param_36, param_37, param_38, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
        uint param_39 = (x / 2u) + 8u;
        uint param_40 = y / 2u;
        float4 param_41 = v[1];
        SpdStoreIntermediate(param_39, param_40, param_41, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        int2 param_42 = int2(workGroupID * uint2(16u)) + int2(int(x / 2u), int((y / 2u) + 8u));
        float4 param_43 = v[2];
        uint param_44 = 1u;
        uint param_45 = slice;
        SpdStore(param_42, param_43, param_44, param_45, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
        uint param_46 = x / 2u;
        uint param_47 = (y / 2u) + 8u;
        float4 param_48 = v[2];
        SpdStoreIntermediate(param_46, param_47, param_48, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        int2 param_49 = int2(workGroupID * uint2(16u)) + int2(int((x / 2u) + 8u), int((y / 2u) + 8u));
        float4 param_50 = v[3];
        uint param_51 = 1u;
        uint param_52 = slice;
        SpdStore(param_49, param_50, param_51, param_52, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
        uint param_53 = (x / 2u) + 8u;
        uint param_54 = (y / 2u) + 8u;
        float4 param_55 = v[3];
        SpdStoreIntermediate(param_53, param_54, param_55, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    }
}

static inline __attribute__((always_inline))
void SpdDownsampleMips_0_1(thread const uint& x, thread const uint& y, thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mip, thread const uint& slice, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    uint param = x;
    uint param_1 = y;
    uint2 param_2 = workGroupID;
    uint param_3 = localInvocationIndex;
    uint param_4 = mip;
    uint param_5 = slice;
    SpdDownsampleMips_0_1_Intrinsics(param, param_1, param_2, param_3, param_4, param_5, cbFSR2, r_input_color_jittered, s_LinearClamp, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

static inline __attribute__((always_inline))
void SpdWorkgroupShuffleBarrier()
{
    threadgroup_barrier(mem_flags::mem_threadgroup);
}

static inline __attribute__((always_inline))
float4 SpdLoadIntermediate(thread const uint& x, thread const uint& y, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    return float4(spdIntermediateR[x][y], spdIntermediateG[x][y], spdIntermediateB[x][y], spdIntermediateA[x][y]);
}

static inline __attribute__((always_inline))
void SpdDownsampleMip_2(thread const uint& x, thread const uint& y, thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mip, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    uint param = x;
    uint param_1 = y;
    float4 v = SpdLoadIntermediate(param, param_1, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    float4 param_2 = v;
    v = SpdReduceQuad(param_2);
    if ((localInvocationIndex % 4u) == 0u)
    {
        int2 param_3 = int2(workGroupID * uint2(8u)) + int2(int(x / 2u), int(y / 2u));
        float4 param_4 = v;
        uint param_5 = mip;
        uint param_6 = slice;
        SpdStore(param_3, param_4, param_5, param_6, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
        uint param_7 = x + ((y / 2u) % 2u);
        uint param_8 = y;
        float4 param_9 = v;
        SpdStoreIntermediate(param_7, param_8, param_9, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    }
}

static inline __attribute__((always_inline))
void SpdDownsampleMip_3(thread const uint& x, thread const uint& y, thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mip, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    if (localInvocationIndex < 64u)
    {
        uint param = (x * 2u) + (y % 2u);
        uint param_1 = y * 2u;
        float4 v = SpdLoadIntermediate(param, param_1, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        float4 param_2 = v;
        v = SpdReduceQuad(param_2);
        if ((localInvocationIndex % 4u) == 0u)
        {
            int2 param_3 = int2(workGroupID * uint2(4u)) + int2(int(x / 2u), int(y / 2u));
            float4 param_4 = v;
            uint param_5 = mip;
            uint param_6 = slice;
            SpdStore(param_3, param_4, param_5, param_6, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
            uint param_7 = (x * 2u) + (y / 2u);
            uint param_8 = y * 2u;
            float4 param_9 = v;
            SpdStoreIntermediate(param_7, param_8, param_9, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        }
    }
}

static inline __attribute__((always_inline))
void SpdDownsampleMip_4(thread const uint& x, thread const uint& y, thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mip, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    if (localInvocationIndex < 16u)
    {
        uint param = (x * 4u) + y;
        uint param_1 = y * 4u;
        float4 v = SpdLoadIntermediate(param, param_1, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        float4 param_2 = v;
        v = SpdReduceQuad(param_2);
        if ((localInvocationIndex % 4u) == 0u)
        {
            int2 param_3 = int2(workGroupID * uint2(2u)) + int2(int(x / 2u), int(y / 2u));
            float4 param_4 = v;
            uint param_5 = mip;
            uint param_6 = slice;
            SpdStore(param_3, param_4, param_5, param_6, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
            uint param_7 = (x / 2u) + y;
            uint param_8 = 0u;
            float4 param_9 = v;
            SpdStoreIntermediate(param_7, param_8, param_9, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        }
    }
}

static inline __attribute__((always_inline))
void SpdDownsampleMip_5(thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mip, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    if (localInvocationIndex < 4u)
    {
        uint param = localInvocationIndex;
        uint param_1 = 0u;
        float4 v = SpdLoadIntermediate(param, param_1, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
        float4 param_2 = v;
        v = SpdReduceQuad(param_2);
        if ((localInvocationIndex % 4u) == 0u)
        {
            int2 param_3 = int2(workGroupID);
            float4 param_4 = v;
            uint param_5 = mip;
            uint param_6 = slice;
            SpdStore(param_3, param_4, param_5, param_6, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
        }
    }
}

static inline __attribute__((always_inline))
void SpdDownsampleNextFour(thread const uint& x, thread const uint& y, thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& baseMip, thread const uint& mips, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    if (mips <= baseMip)
    {
        return;
    }
    SpdWorkgroupShuffleBarrier();
    uint param = x;
    uint param_1 = y;
    uint2 param_2 = workGroupID;
    uint param_3 = localInvocationIndex;
    uint param_4 = baseMip;
    uint param_5 = slice;
    SpdDownsampleMip_2(param, param_1, param_2, param_3, param_4, param_5, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    if (mips <= (baseMip + 1u))
    {
        return;
    }
    SpdWorkgroupShuffleBarrier();
    uint param_6 = x;
    uint param_7 = y;
    uint2 param_8 = workGroupID;
    uint param_9 = localInvocationIndex;
    uint param_10 = baseMip + 1u;
    uint param_11 = slice;
    SpdDownsampleMip_3(param_6, param_7, param_8, param_9, param_10, param_11, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    if (mips <= (baseMip + 2u))
    {
        return;
    }
    SpdWorkgroupShuffleBarrier();
    uint param_12 = x;
    uint param_13 = y;
    uint2 param_14 = workGroupID;
    uint param_15 = localInvocationIndex;
    uint param_16 = baseMip + 2u;
    uint param_17 = slice;
    SpdDownsampleMip_4(param_12, param_13, param_14, param_15, param_16, param_17, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    if (mips <= (baseMip + 3u))
    {
        return;
    }
    SpdWorkgroupShuffleBarrier();
    uint2 param_18 = workGroupID;
    uint param_19 = localInvocationIndex;
    uint param_20 = baseMip + 3u;
    uint param_21 = slice;
    SpdDownsampleMip_5(param_18, param_19, param_20, param_21, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

static inline __attribute__((always_inline))
void SPD_IncreaseAtomicCounter(thread uint& spdCounter, texture2d<uint, access::read_write> rw_spd_global_atomic)
{
    uint _536 = rw_spd_global_atomic.atomic_fetch_add(uint2(int2(0)), 1u).x;
    spdCounter = _536;
}

static inline __attribute__((always_inline))
void SpdIncreaseAtomicCounter(thread const uint& slice, texture2d<uint, access::read_write> rw_spd_global_atomic, threadgroup uint& spdCounter)
{
    uint param = spdCounter;
    SPD_IncreaseAtomicCounter(param, rw_spd_global_atomic);
    spdCounter = param;
}

static inline __attribute__((always_inline))
uint SpdGetAtomicCounter(threadgroup uint& spdCounter)
{
    return spdCounter;
}

static inline __attribute__((always_inline))
bool SpdExitWorkgroup(thread const uint& numWorkGroups, thread const uint& localInvocationIndex, thread const uint& slice, texture2d<uint, access::read_write> rw_spd_global_atomic, threadgroup uint& spdCounter)
{
    if (localInvocationIndex == 0u)
    {
        uint param = slice;
        SpdIncreaseAtomicCounter(param, rw_spd_global_atomic, spdCounter);
    }
    SpdWorkgroupShuffleBarrier();
    return SpdGetAtomicCounter(spdCounter) != (numWorkGroups - 1u);
}

static inline __attribute__((always_inline))
void SPD_ResetAtomicCounter(texture2d<uint, access::read_write> rw_spd_global_atomic)
{
    rw_spd_global_atomic.write(uint4(0u), uint2(int2(0)));
}

static inline __attribute__((always_inline))
void SpdResetAtomicCounter(thread const uint& slice, texture2d<uint, access::read_write> rw_spd_global_atomic)
{
    SPD_ResetAtomicCounter(rw_spd_global_atomic);
}

static inline __attribute__((always_inline))
float4 SPD_LoadMipmap5(thread const int2& iPxPos, texture2d<float, access::read_write> rw_img_mip_5)
{
    spvImageFence(rw_img_mip_5);
    return float4(rw_img_mip_5.read(uint2(iPxPos)).x, 0.0, 0.0, 0.0);
}

static inline __attribute__((always_inline))
float4 SpdLoad(thread const int2& tex, thread const uint& slice, texture2d<float, access::read_write> rw_img_mip_5)
{
    int2 param = tex;
    return SPD_LoadMipmap5(param, rw_img_mip_5);
}

static inline __attribute__((always_inline))
float4 SpdReduceLoad4(thread const uint2& i0, thread const uint2& i1, thread const uint2& i2, thread const uint2& i3, thread const uint& slice, texture2d<float, access::read_write> rw_img_mip_5)
{
    int2 param = int2(i0);
    uint param_1 = slice;
    float4 v0 = SpdLoad(param, param_1, rw_img_mip_5);
    int2 param_2 = int2(i1);
    uint param_3 = slice;
    float4 v1 = SpdLoad(param_2, param_3, rw_img_mip_5);
    int2 param_4 = int2(i2);
    uint param_5 = slice;
    float4 v2 = SpdLoad(param_4, param_5, rw_img_mip_5);
    int2 param_6 = int2(i3);
    uint param_7 = slice;
    float4 v3 = SpdLoad(param_6, param_7, rw_img_mip_5);
    float4 param_8 = v0;
    float4 param_9 = v1;
    float4 param_10 = v2;
    float4 param_11 = v3;
    return SpdReduce4(param_8, param_9, param_10, param_11);
}

static inline __attribute__((always_inline))
float4 SpdReduceLoad4(thread const uint2& base, thread const uint& slice, texture2d<float, access::read_write> rw_img_mip_5)
{
    uint2 param = base + uint2(0u);
    uint2 param_1 = base + uint2(0u, 1u);
    uint2 param_2 = base + uint2(1u, 0u);
    uint2 param_3 = base + uint2(1u);
    uint param_4 = slice;
    return SpdReduceLoad4(param, param_1, param_2, param_3, param_4, rw_img_mip_5);
}

static inline __attribute__((always_inline))
void SpdDownsampleMips_6_7(thread const uint& x, thread const uint& y, thread const uint& mips, thread const uint& slice, constant cbFSR2_t& cbFSR2, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    int2 tex = int2(int((x * 4u) + 0u), int((y * 4u) + 0u));
    int2 pix = int2(int((x * 2u) + 0u), int((y * 2u) + 0u));
    uint2 param = uint2(tex);
    uint param_1 = slice;
    float4 v0 = SpdReduceLoad4(param, param_1, rw_img_mip_5);
    int2 param_2 = pix;
    float4 param_3 = v0;
    uint param_4 = 6u;
    uint param_5 = slice;
    SpdStore(param_2, param_3, param_4, param_5, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    tex = int2(int((x * 4u) + 2u), int((y * 4u) + 0u));
    pix = int2(int((x * 2u) + 1u), int((y * 2u) + 0u));
    uint2 param_6 = uint2(tex);
    uint param_7 = slice;
    float4 v1 = SpdReduceLoad4(param_6, param_7, rw_img_mip_5);
    int2 param_8 = pix;
    float4 param_9 = v1;
    uint param_10 = 6u;
    uint param_11 = slice;
    SpdStore(param_8, param_9, param_10, param_11, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    tex = int2(int((x * 4u) + 0u), int((y * 4u) + 2u));
    pix = int2(int((x * 2u) + 0u), int((y * 2u) + 1u));
    uint2 param_12 = uint2(tex);
    uint param_13 = slice;
    float4 v2 = SpdReduceLoad4(param_12, param_13, rw_img_mip_5);
    int2 param_14 = pix;
    float4 param_15 = v2;
    uint param_16 = 6u;
    uint param_17 = slice;
    SpdStore(param_14, param_15, param_16, param_17, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    tex = int2(int((x * 4u) + 2u), int((y * 4u) + 2u));
    pix = int2(int((x * 2u) + 1u), int((y * 2u) + 1u));
    uint2 param_18 = uint2(tex);
    uint param_19 = slice;
    float4 v3 = SpdReduceLoad4(param_18, param_19, rw_img_mip_5);
    int2 param_20 = pix;
    float4 param_21 = v3;
    uint param_22 = 6u;
    uint param_23 = slice;
    SpdStore(param_20, param_21, param_22, param_23, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    if (mips <= 7u)
    {
        return;
    }
    float4 param_24 = v0;
    float4 param_25 = v1;
    float4 param_26 = v2;
    float4 param_27 = v3;
    float4 v = SpdReduce4(param_24, param_25, param_26, param_27);
    int2 param_28 = int2(int(x), int(y));
    float4 param_29 = v;
    uint param_30 = 7u;
    uint param_31 = slice;
    SpdStore(param_28, param_29, param_30, param_31, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change);
    uint param_32 = x;
    uint param_33 = y;
    float4 param_34 = v;
    SpdStoreIntermediate(param_32, param_33, param_34, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

static inline __attribute__((always_inline))
void SpdDownsample(thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mips, thread const uint& numWorkGroups, thread const uint& slice, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, texture2d<uint, access::read_write> rw_spd_global_atomic, threadgroup uint& spdCounter, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    uint param = localInvocationIndex % 64u;
    uint2 sub_xy = ffxRemapForWaveReduction(param);
    uint x = sub_xy.x + (8u * ((localInvocationIndex >> uint(6)) % 2u));
    uint y = sub_xy.y + (8u * (localInvocationIndex >> uint(7)));
    uint param_1 = x;
    uint param_2 = y;
    uint2 param_3 = workGroupID;
    uint param_4 = localInvocationIndex;
    uint param_5 = mips;
    uint param_6 = slice;
    SpdDownsampleMips_0_1(param_1, param_2, param_3, param_4, param_5, param_6, cbFSR2, r_input_color_jittered, s_LinearClamp, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    uint param_7 = x;
    uint param_8 = y;
    uint2 param_9 = workGroupID;
    uint param_10 = localInvocationIndex;
    uint param_11 = 2u;
    uint param_12 = mips;
    uint param_13 = slice;
    SpdDownsampleNextFour(param_7, param_8, param_9, param_10, param_11, param_12, param_13, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    if (mips <= 6u)
    {
        return;
    }
    uint param_14 = numWorkGroups;
    uint param_15 = localInvocationIndex;
    uint param_16 = slice;
    bool _1711 = SpdExitWorkgroup(param_14, param_15, param_16, rw_spd_global_atomic, spdCounter);
    if (_1711)
    {
        return;
    }
    uint param_17 = slice;
    SpdResetAtomicCounter(param_17, rw_spd_global_atomic);
    uint param_18 = x;
    uint param_19 = y;
    uint param_20 = mips;
    uint param_21 = slice;
    SpdDownsampleMips_6_7(param_18, param_19, param_20, param_21, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
    uint param_22 = x;
    uint param_23 = y;
    uint2 param_24 = uint2(0u);
    uint param_25 = localInvocationIndex;
    uint param_26 = 8u;
    uint param_27 = mips;
    uint param_28 = slice;
    SpdDownsampleNextFour(param_22, param_23, param_24, param_25, param_26, param_27, param_28, cbFSR2, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

static inline __attribute__((always_inline))
void SpdDownsample(thread const uint2& workGroupID, thread const uint& localInvocationIndex, thread const uint& mips, thread const uint& numWorkGroups, thread const uint& slice, thread const uint2& workGroupOffset, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, texture2d<uint, access::read_write> rw_spd_global_atomic, threadgroup uint& spdCounter, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    uint2 param = workGroupID + workGroupOffset;
    uint param_1 = localInvocationIndex;
    uint param_2 = mips;
    uint param_3 = numWorkGroups;
    uint param_4 = slice;
    SpdDownsample(param, param_1, param_2, param_3, param_4, cbFSR2, r_input_color_jittered, s_LinearClamp, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, rw_spd_global_atomic, spdCounter, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

static inline __attribute__((always_inline))
void ComputeAutoExposure(thread const uint3& WorkGroupId, thread const uint& LocalThreadIndex, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_color_jittered, sampler s_LinearClamp, constant cbSPD_t& cbSPD, texture2d<float, access::read_write> rw_auto_exposure, texture2d<float, access::read_write> rw_img_mip_5, texture2d<float, access::read_write> rw_img_mip_shading_change, texture2d<uint, access::read_write> rw_spd_global_atomic, threadgroup uint& spdCounter, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateR, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateG, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateB, threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16>& spdIntermediateA)
{
    uint2 param = WorkGroupId.xy;
    uint param_1 = LocalThreadIndex;
    uint param_2 = MipCount(cbSPD);
    uint param_3 = NumWorkGroups(cbSPD);
    uint param_4 = WorkGroupId.z;
    uint2 param_5 = WorkGroupOffset(cbSPD);
    SpdDownsample(param, param_1, param_2, param_3, param_4, param_5, cbFSR2, r_input_color_jittered, s_LinearClamp, cbSPD, rw_auto_exposure, rw_img_mip_5, rw_img_mip_shading_change, rw_spd_global_atomic, spdCounter, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]])
{
    threadgroup uint spdCounter;
    threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16> spdIntermediateR;
    threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16> spdIntermediateG;
    threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16> spdIntermediateB;
    threadgroup spvUnsafeArray<spvUnsafeArray<float, 16>, 16> spdIntermediateA;
    uint3 param = gl_WorkGroupID;
    uint param_1 = gl_LocalInvocationIndex;
    ComputeAutoExposure(param, param_1, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.r_input_color_jittered, spvDescriptorSet0.s_LinearClamp, (*spvDescriptorSet1.cbSPD), spvDescriptorSet1.rw_auto_exposure, spvDescriptorSet1.rw_img_mip_5, spvDescriptorSet1.rw_img_mip_shading_change, spvDescriptorSet1.rw_spd_global_atomic, spdCounter, spdIntermediateR, spdIntermediateG, spdIntermediateB, spdIntermediateA);
}

