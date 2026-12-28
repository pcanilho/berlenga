#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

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

struct cbRCAS_t
{
    uint4 rcasConfig;
};

struct spvDescriptorSetBuffer0
{
    sampler s_PointClamp [[id(0)]];
    sampler s_LinearClamp [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> r_input_exposure [[id(0)]];
    texture2d<float> r_rcas_input [[id(1)]];
    texture2d<float, access::write> rw_upscaled_output [[id(2)]];
    constant cbFSR2_t* cbFSR2 [[id(3)]];
    constant cbRCAS_t* cbRCAS [[id(4)]];
};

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
uint2 ffxRemapForQuad(thread const uint& a)
{
    uint param = a;
    uint param_1 = 1u;
    uint param_2 = 3u;
    uint param_3 = a;
    uint param_4 = 3u;
    uint param_5 = 3u;
    uint param_6 = _bitfieldExtract(param_3, param_4, param_5);
    uint param_7 = a;
    uint param_8 = 1u;
    return uint2(_bitfieldExtract(param, param_1, param_2), bitfieldInsertMask(param_6, param_7, param_8));
}

static inline __attribute__((always_inline))
uint4 RCASConfig(constant cbRCAS_t& cbRCAS)
{
    return cbRCAS.rcasConfig;
}

static inline __attribute__((always_inline))
float4 LoadRCAS_Input(thread const int2& iPxPos, texture2d<float> r_rcas_input)
{
    return r_rcas_input.read(uint2(iPxPos), 0);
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
float4 FsrRcasLoadF(thread const int2& p, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_exposure, texture2d<float> r_rcas_input)
{
    int2 param = p;
    float4 fColor = LoadRCAS_Input(param, r_rcas_input);
    float3 param_1 = fColor.xyz;
    float param_2 = Exposure(r_input_exposure);
    float param_3 = PreExposure(cbFSR2);
    float3 _317 = PrepareRgb(param_1, param_2, param_3);
    fColor.x = _317.x;
    fColor.y = _317.y;
    fColor.z = _317.z;
    return fColor;
}

static inline __attribute__((always_inline))
void FsrRcasInputF(thread const float& r, thread const float& g, thread const float& b)
{
}

static inline __attribute__((always_inline))
float ffxMax3(thread const float& x, thread const float& y, thread const float& z)
{
    return fast::max(x, fast::max(y, z));
}

static inline __attribute__((always_inline))
float ffxMin3(thread const float& x, thread const float& y, thread const float& z)
{
    return fast::min(x, fast::min(y, z));
}

static inline __attribute__((always_inline))
uint ffxAsUInt32(thread const float& x)
{
    return as_type<uint>(x);
}

static inline __attribute__((always_inline))
float ffxAsFloat(thread const uint& x)
{
    return as_type<float>(x);
}

static inline __attribute__((always_inline))
float ffxApproximateReciprocalMedium(thread const float& value)
{
    float param = value;
    uint param_1 = 2129764351u - ffxAsUInt32(param);
    float b = ffxAsFloat(param_1);
    return b * (((-b) * value) + 2.0);
}

static inline __attribute__((always_inline))
float ffxSaturate(thread const float& x)
{
    return fast::clamp(x, 0.0, 1.0);
}

static inline __attribute__((always_inline))
float ffxMin(thread const float& x, thread const float& y)
{
    return fast::min(x, y);
}

static inline __attribute__((always_inline))
float rcp(thread const float& x)
{
    return 1.0 / x;
}

static inline __attribute__((always_inline))
void FsrRcasF(thread float& pixR, thread float& pixG, thread float& pixB, thread const uint2& ip, thread const uint4& con, constant cbFSR2_t& cbFSR2, texture2d<float> r_input_exposure, texture2d<float> r_rcas_input)
{
    int2 sp = int2(ip);
    int2 param = sp + int2(0, -1);
    float3 b = FsrRcasLoadF(param, cbFSR2, r_input_exposure, r_rcas_input).xyz;
    int2 param_1 = sp + int2(-1, 0);
    float3 d = FsrRcasLoadF(param_1, cbFSR2, r_input_exposure, r_rcas_input).xyz;
    int2 param_2 = sp;
    float3 e = FsrRcasLoadF(param_2, cbFSR2, r_input_exposure, r_rcas_input).xyz;
    int2 param_3 = sp + int2(1, 0);
    float3 f = FsrRcasLoadF(param_3, cbFSR2, r_input_exposure, r_rcas_input).xyz;
    int2 param_4 = sp + int2(0, 1);
    float3 h = FsrRcasLoadF(param_4, cbFSR2, r_input_exposure, r_rcas_input).xyz;
    float bR = b.x;
    float bG = b.y;
    float bB = b.z;
    float dR = d.x;
    float dG = d.y;
    float dB = d.z;
    float eR = e.x;
    float eG = e.y;
    float eB = e.z;
    float fR = f.x;
    float fG = f.y;
    float fB = f.z;
    float hR = h.x;
    float hG = h.y;
    float hB = h.z;
    float param_5 = bR;
    float param_6 = bG;
    float param_7 = bB;
    FsrRcasInputF(param_5, param_6, param_7);
    bR = param_5;
    bG = param_6;
    bB = param_7;
    float param_8 = dR;
    float param_9 = dG;
    float param_10 = dB;
    FsrRcasInputF(param_8, param_9, param_10);
    dR = param_8;
    dG = param_9;
    dB = param_10;
    float param_11 = eR;
    float param_12 = eG;
    float param_13 = eB;
    FsrRcasInputF(param_11, param_12, param_13);
    eR = param_11;
    eG = param_12;
    eB = param_13;
    float param_14 = fR;
    float param_15 = fG;
    float param_16 = fB;
    FsrRcasInputF(param_14, param_15, param_16);
    fR = param_14;
    fG = param_15;
    fB = param_16;
    float param_17 = hR;
    float param_18 = hG;
    float param_19 = hB;
    FsrRcasInputF(param_17, param_18, param_19);
    hR = param_17;
    hG = param_18;
    hB = param_19;
    float bL = (bB * 0.5) + ((bR * 0.5) + bG);
    float dL = (dB * 0.5) + ((dR * 0.5) + dG);
    float eL = (eB * 0.5) + ((eR * 0.5) + eG);
    float fL = (fB * 0.5) + ((fR * 0.5) + fG);
    float hL = (hB * 0.5) + ((hR * 0.5) + hG);
    float nz = ((((0.25 * bL) + (0.25 * dL)) + (0.25 * fL)) + (0.25 * hL)) - eL;
    float param_20 = bL;
    float param_21 = dL;
    float param_22 = eL;
    float param_23 = ffxMax3(param_20, param_21, param_22);
    float param_24 = fL;
    float param_25 = hL;
    float param_26 = bL;
    float param_27 = dL;
    float param_28 = eL;
    float param_29 = ffxMin3(param_26, param_27, param_28);
    float param_30 = fL;
    float param_31 = hL;
    float param_32 = ffxMax3(param_23, param_24, param_25) - ffxMin3(param_29, param_30, param_31);
    float param_33 = abs(nz) * ffxApproximateReciprocalMedium(param_32);
    nz = ffxSaturate(param_33);
    nz = ((-0.5) * nz) + 1.0;
    float param_34 = bR;
    float param_35 = dR;
    float param_36 = fR;
    float param_37 = ffxMin3(param_34, param_35, param_36);
    float param_38 = hR;
    float mn4R = ffxMin(param_37, param_38);
    float param_39 = bG;
    float param_40 = dG;
    float param_41 = fG;
    float param_42 = ffxMin3(param_39, param_40, param_41);
    float param_43 = hG;
    float mn4G = ffxMin(param_42, param_43);
    float param_44 = bB;
    float param_45 = dB;
    float param_46 = fB;
    float param_47 = ffxMin3(param_44, param_45, param_46);
    float param_48 = hB;
    float mn4B = ffxMin(param_47, param_48);
    float param_49 = bR;
    float param_50 = dR;
    float param_51 = fR;
    float mx4R = fast::max(ffxMax3(param_49, param_50, param_51), hR);
    float param_52 = bG;
    float param_53 = dG;
    float param_54 = fG;
    float mx4G = fast::max(ffxMax3(param_52, param_53, param_54), hG);
    float param_55 = bB;
    float param_56 = dB;
    float param_57 = fB;
    float mx4B = fast::max(ffxMax3(param_55, param_56, param_57), hB);
    float2 peakC = float2(1.0, -4.0);
    float param_58 = 4.0 * mx4R;
    float hitMinR = mn4R * rcp(param_58);
    float param_59 = 4.0 * mx4G;
    float hitMinG = mn4G * rcp(param_59);
    float param_60 = 4.0 * mx4B;
    float hitMinB = mn4B * rcp(param_60);
    float param_61 = (4.0 * mn4R) + peakC.y;
    float hitMaxR = (peakC.x - mx4R) * rcp(param_61);
    float param_62 = (4.0 * mn4G) + peakC.y;
    float hitMaxG = (peakC.x - mx4G) * rcp(param_62);
    float param_63 = (4.0 * mn4B) + peakC.y;
    float hitMaxB = (peakC.x - mx4B) * rcp(param_63);
    float lobeR = fast::max(-hitMinR, hitMaxR);
    float lobeG = fast::max(-hitMinG, hitMaxG);
    float lobeB = fast::max(-hitMinB, hitMaxB);
    float param_64 = lobeR;
    float param_65 = lobeG;
    float param_66 = lobeB;
    float param_67 = ffxMax3(param_64, param_65, param_66);
    float param_68 = 0.0;
    uint param_69 = con.x;
    float lobe = fast::max(-0.1875, ffxMin(param_67, param_68)) * ffxAsFloat(param_69);
    lobe *= nz;
    float param_70 = (4.0 * lobe) + 1.0;
    float rcpL = ffxApproximateReciprocalMedium(param_70);
    pixR = (((((lobe * bR) + (lobe * dR)) + (lobe * hR)) + (lobe * fR)) + eR) * rcpL;
    pixG = (((((lobe * bG) + (lobe * dG)) + (lobe * hG)) + (lobe * fG)) + eG) * rcpL;
    pixB = (((((lobe * bB) + (lobe * dB)) + (lobe * hB)) + (lobe * fB)) + eB) * rcpL;
}

static inline __attribute__((always_inline))
float3 UnprepareRgb(thread float3& fRgb, thread const float& fExposure, constant cbFSR2_t& cbFSR2)
{
    fRgb /= float3(fExposure);
    fRgb *= PreExposure(cbFSR2);
    return fRgb;
}

static inline __attribute__((always_inline))
void StoreUpscaledOutput(thread const int2& iPxPos, thread const float3& fColor, texture2d<float, access::write> rw_upscaled_output)
{
    rw_upscaled_output.write(float4(fColor, 1.0), uint2(iPxPos));
}

static inline __attribute__((always_inline))
void WriteUpscaledOutput(thread const uint2& iPxHrPos, thread const float3& fUpscaledColor, texture2d<float, access::write> rw_upscaled_output)
{
    int2 param = int2(iPxHrPos);
    float3 param_1 = fUpscaledColor;
    StoreUpscaledOutput(param, param_1, rw_upscaled_output);
}

static inline __attribute__((always_inline))
void CurrFilter(thread const uint2& pos, constant cbFSR2_t& cbFSR2, texture2d<float, access::write> rw_upscaled_output, texture2d<float> r_input_exposure, constant cbRCAS_t& cbRCAS, texture2d<float> r_rcas_input)
{
    uint2 param_3 = pos;
    uint4 param_4 = RCASConfig(cbRCAS);
    float param;
    float param_1;
    float param_2;
    FsrRcasF(param, param_1, param_2, param_3, param_4, cbFSR2, r_input_exposure, r_rcas_input);
    float3 c;
    c.x = param;
    c.y = param_1;
    c.z = param_2;
    float3 param_5 = c;
    float param_6 = Exposure(r_input_exposure);
    float3 _805 = UnprepareRgb(param_5, param_6, cbFSR2);
    c = _805;
    uint2 param_7 = pos;
    float3 param_8 = c;
    WriteUpscaledOutput(param_7, param_8, rw_upscaled_output);
}

static inline __attribute__((always_inline))
void RCAS(thread const uint3& LocalThreadId, thread const uint3& WorkGroupId, thread const uint3& Dtid, constant cbFSR2_t& cbFSR2, texture2d<float, access::write> rw_upscaled_output, texture2d<float> r_input_exposure, constant cbRCAS_t& cbRCAS, texture2d<float> r_rcas_input)
{
    uint param = LocalThreadId.x;
    uint2 gxy = ffxRemapForQuad(param) + uint2(WorkGroupId.x << 4u, WorkGroupId.y << 4u);
    uint2 param_1 = gxy;
    CurrFilter(param_1, cbFSR2, rw_upscaled_output, r_input_exposure, cbRCAS, r_rcas_input);
    gxy.x += 8u;
    uint2 param_2 = gxy;
    CurrFilter(param_2, cbFSR2, rw_upscaled_output, r_input_exposure, cbRCAS, r_rcas_input);
    gxy.y += 8u;
    uint2 param_3 = gxy;
    CurrFilter(param_3, cbFSR2, rw_upscaled_output, r_input_exposure, cbRCAS, r_rcas_input);
    gxy.x -= 8u;
    uint2 param_4 = gxy;
    CurrFilter(param_4, cbFSR2, rw_upscaled_output, r_input_exposure, cbRCAS, r_rcas_input);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint3 param = gl_LocalInvocationID;
    uint3 param_1 = gl_WorkGroupID;
    uint3 param_2 = gl_GlobalInvocationID;
    RCAS(param, param_1, param_2, (*spvDescriptorSet1.cbFSR2), spvDescriptorSet1.rw_upscaled_output, spvDescriptorSet1.r_input_exposure, (*spvDescriptorSet1.cbRCAS), spvDescriptorSet1.r_rcas_input);
}

