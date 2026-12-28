#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    float resolution_width;
    float resolution_height;
    float upscaled_width;
    float upscaled_height;
    float sharpness;
    int pass;
    int part_width;
    int part_height;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_image [[id(0)]];
    sampler source_imageSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> fsr_image [[id(0)]];
};

static inline __attribute__((always_inline))
int2 part_size(constant Params& params)
{
    int2 _375;
    if (params.part_width > 0)
    {
        _375 = int2(params.part_width, params.part_height);
    }
    else
    {
        _375 = int2(int(params.resolution_width), int(params.resolution_height));
    }
    return _375;
}

static inline __attribute__((always_inline))
float AF1_x(thread const float& a)
{
    return a;
}

static inline __attribute__((always_inline))
float ARcpF1(thread const float& x)
{
    float param = 1.0;
    return AF1_x(param) / x;
}

static inline __attribute__((always_inline))
void FsrEasuCon(thread uint4& con0, thread uint4& con1, thread uint4& con2, thread uint4& con3, thread const float& inputViewportInPixelsX, thread const float& inputViewportInPixelsY, thread const float& inputSizeInPixelsX, thread const float& inputSizeInPixelsY, thread const float& outputSizeInPixelsX, thread const float& outputSizeInPixelsY)
{
    float param = outputSizeInPixelsX;
    con0.x = as_type<uint>(inputViewportInPixelsX * ARcpF1(param));
    float param_1 = outputSizeInPixelsY;
    con0.y = as_type<uint>(inputViewportInPixelsY * ARcpF1(param_1));
    float param_2 = 0.5;
    float param_3 = outputSizeInPixelsX;
    float param_4 = 0.5;
    con0.z = as_type<uint>(((AF1_x(param_2) * inputViewportInPixelsX) * ARcpF1(param_3)) - AF1_x(param_4));
    float param_5 = 0.5;
    float param_6 = outputSizeInPixelsY;
    float param_7 = 0.5;
    con0.w = as_type<uint>(((AF1_x(param_5) * inputViewportInPixelsY) * ARcpF1(param_6)) - AF1_x(param_7));
    float param_8 = inputSizeInPixelsX;
    con1.x = as_type<uint>(ARcpF1(param_8));
    float param_9 = inputSizeInPixelsY;
    con1.y = as_type<uint>(ARcpF1(param_9));
    float param_10 = 1.0;
    float param_11 = inputSizeInPixelsX;
    con1.z = as_type<uint>(AF1_x(param_10) * ARcpF1(param_11));
    float param_12 = -1.0;
    float param_13 = inputSizeInPixelsY;
    con1.w = as_type<uint>(AF1_x(param_12) * ARcpF1(param_13));
    float param_14 = -1.0;
    float param_15 = inputSizeInPixelsX;
    con2.x = as_type<uint>(AF1_x(param_14) * ARcpF1(param_15));
    float param_16 = 2.0;
    float param_17 = inputSizeInPixelsY;
    con2.y = as_type<uint>(AF1_x(param_16) * ARcpF1(param_17));
    float param_18 = 1.0;
    float param_19 = inputSizeInPixelsX;
    con2.z = as_type<uint>(AF1_x(param_18) * ARcpF1(param_19));
    float param_20 = 2.0;
    float param_21 = inputSizeInPixelsY;
    con2.w = as_type<uint>(AF1_x(param_20) * ARcpF1(param_21));
    float param_22 = 0.0;
    float param_23 = inputSizeInPixelsX;
    con3.x = as_type<uint>(AF1_x(param_22) * ARcpF1(param_23));
    float param_24 = 4.0;
    float param_25 = inputSizeInPixelsY;
    con3.y = as_type<uint>(AF1_x(param_24) * ARcpF1(param_25));
    con3.w = 0u;
    con3.z = 0u;
}

static inline __attribute__((always_inline))
void FsrRcasCon(thread uint4& con, thread float& sharpness)
{
    sharpness = exp2(-sharpness);
    float2 hSharp = float2(sharpness);
    con.x = as_type<uint>(sharpness);
    con.y = as_type<uint>(half2(hSharp));
    con.z = 0u;
    con.w = 0u;
}

static inline __attribute__((always_inline))
uint ABfe(thread const uint& src, thread const uint& off, thread const uint& bits)
{
    return extract_bits(src, uint(int(off)), uint(int(bits)));
}

static inline __attribute__((always_inline))
uint ABfiM(thread const uint& src, thread const uint& ins, thread const uint& bits)
{
    return insert_bits(src, ins, uint(0), uint(int(bits)));
}

static inline __attribute__((always_inline))
uint2 ARmp8x8(thread const uint& a)
{
    uint param = a;
    uint param_1 = 1u;
    uint param_2 = 3u;
    uint param_3 = a;
    uint param_4 = 3u;
    uint param_5 = 3u;
    uint param_6 = ABfe(param_3, param_4, param_5);
    uint param_7 = a;
    uint param_8 = 1u;
    return uint2(ABfe(param, param_1, param_2), ABfiM(param_6, param_7, param_8));
}

static inline __attribute__((always_inline))
bool part_gather_inside(thread const float2& p, constant Params& params)
{
    if (params.part_width <= 0)
    {
        return true;
    }
    int2 base = int2(floor((p * float2(params.resolution_width, params.resolution_height)) - float2(0.5)));
    bool _489 = all(base >= int2(0));
    bool _498;
    if (_489)
    {
        _498 = all((base + int2(1)) < part_size(params));
    }
    else
    {
        _498 = _489;
    }
    return _498;
}

static inline __attribute__((always_inline))
float4 part_fetch4(thread const float2& p, thread const int& c, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr)
{
    int2 part = part_size(params);
    int2 base = int2(floor((p * float2(params.resolution_width, params.resolution_height)) - float2(0.5)));
    int2 i0 = clamp(base, int2(0), part - int2(1));
    int2 i1 = clamp(base + int2(1), int2(0), part - int2(1));
    return float4(source_image.read(uint2(int2(i0.x, i1.y)), 0)[c], source_image.read(uint2(i1), 0)[c], source_image.read(uint2(int2(i1.x, i0.y)), 0)[c], source_image.read(uint2(i0), 0)[c]);
}

static inline __attribute__((always_inline))
half4 FsrEasuRH(thread const float2& p, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr)
{
    float2 param = p;
    float4 _507;
    if (part_gather_inside(param, params))
    {
        _507 = source_image.gather(source_imageSmplr, p, int2(0), component::x);
    }
    else
    {
        float2 param_1 = p;
        int param_2 = 0;
        _507 = part_fetch4(param_1, param_2, params, source_image, source_imageSmplr);
    }
    half4 res = half4(_507);
    return res;
}

static inline __attribute__((always_inline))
half4 FsrEasuGH(thread const float2& p, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr)
{
    float2 param = p;
    float4 _527;
    if (part_gather_inside(param, params))
    {
        _527 = source_image.gather(source_imageSmplr, p, int2(0), component::y);
    }
    else
    {
        float2 param_1 = p;
        int param_2 = 1;
        _527 = part_fetch4(param_1, param_2, params, source_image, source_imageSmplr);
    }
    half4 res = half4(_527);
    return res;
}

static inline __attribute__((always_inline))
half4 FsrEasuBH(thread const float2& p, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr)
{
    float2 param = p;
    float4 _547;
    if (part_gather_inside(param, params))
    {
        _547 = source_image.gather(source_imageSmplr, p, int2(0), component::z);
    }
    else
    {
        float2 param_1 = p;
        int param_2 = 2;
        _547 = part_fetch4(param_1, param_2, params, source_image, source_imageSmplr);
    }
    half4 res = half4(_547);
    return res;
}

static inline __attribute__((always_inline))
half4 AH4_x(thread const half& a)
{
    return half4(a);
}

static inline __attribute__((always_inline))
half2 AH2_x(thread const half& a)
{
    return half2(a);
}

static inline __attribute__((always_inline))
half AH1_x(thread const half& a)
{
    return a;
}

static inline __attribute__((always_inline))
half2 ARcpH2(thread const half2& x)
{
    half param = half(1.0);
    return AH2_x(param) / x;
}

static inline __attribute__((always_inline))
half2 ASatH2(thread const half2& x)
{
    half param = half(0.0);
    half param_1 = half(1.0);
    return clamp(x, AH2_x(param), AH2_x(param_1));
}

static inline __attribute__((always_inline))
void FsrEasuSetH(thread half2& dirPX, thread half2& dirPY, thread half2& lenP, thread const half2& pp, thread const bool& biST, thread const bool& biUV, thread const half2& lA, thread const half2& lB, thread const half2& lC, thread const half2& lD, thread const half2& lE)
{
    half param = half(0.0);
    half2 w = AH2_x(param);
    if (biST)
    {
        half param_1 = half(1.0);
        half param_2 = AH1_x(param_1) - pp.y;
        w = (half2(half(1.0), half(0.0)) + half2(-pp.x, pp.x)) * AH2_x(param_2);
    }
    if (biUV)
    {
        half param_3 = pp.y;
        w = (half2(half(1.0), half(0.0)) + half2(-pp.x, pp.x)) * AH2_x(param_3);
    }
    half2 dc = lD - lC;
    half2 cb = lC - lB;
    half2 lenX = max(abs(dc), abs(cb));
    half2 param_4 = lenX;
    lenX = ARcpH2(param_4);
    half2 dirX = lD - lB;
    dirPX += (dirX * w);
    half2 param_5 = abs(dirX) * lenX;
    lenX = ASatH2(param_5);
    lenX *= lenX;
    lenP += (lenX * w);
    half2 ec = lE - lC;
    half2 ca = lC - lA;
    half2 lenY = max(abs(ec), abs(ca));
    half2 param_6 = lenY;
    lenY = ARcpH2(param_6);
    half2 dirY = lE - lA;
    dirPY += (dirY * w);
    half2 param_7 = abs(dirY) * lenY;
    lenY = ASatH2(param_7);
    lenY *= lenY;
    lenP += (lenY * w);
}

static inline __attribute__((always_inline))
ushort AW1_x(thread const ushort& a)
{
    return a;
}

static inline __attribute__((always_inline))
half APrxLoRsqH1(thread const half& a)
{
    ushort param = ushort(22947);
    ushort param_1 = ushort(1);
    return as_type<half>(ushort(AW1_x(param) - ushort(as_type<ushort>(a) >> AW1_x(param_1))));
}

static inline __attribute__((always_inline))
half APrxLoRcpH1(thread const half& a)
{
    ushort param = ushort(30596);
    return as_type<half>(ushort(AW1_x(param) - as_type<ushort>(a)));
}

static inline __attribute__((always_inline))
void FsrEasuTapH(thread half2& aCR, thread half2& aCG, thread half2& aCB, thread half2& aW, thread const half2& offX, thread const half2& offY, thread const half2& dir, thread const half2& len, thread const half& lob, thread const half& clp, thread const half2& cR, thread const half2& cG, thread const half2& cB)
{
    half2 vX = (offX * dir.xx) + (offY * dir.yy);
    half2 vY = (offX * (-dir.yy)) + (offY * dir.xx);
    vX *= len.x;
    vY *= len.y;
    half2 d2 = (vX * vX) + (vY * vY);
    half param = clp;
    d2 = min(d2, AH2_x(param));
    half param_1 = half(0.39990234375);
    half param_2 = half(-1.0);
    half2 wB = (AH2_x(param_1) * d2) + AH2_x(param_2);
    half param_3 = lob;
    half param_4 = half(-1.0);
    half2 wA = (AH2_x(param_3) * d2) + AH2_x(param_4);
    wB *= wB;
    wA *= wA;
    half param_5 = half(1.5625);
    half param_6 = half(-0.5625);
    wB = (AH2_x(param_5) * wB) + AH2_x(param_6);
    half2 w = wB * wA;
    aCR += (cR * w);
    aCG += (cG * w);
    aCB += (cB * w);
    aW += w;
}

static inline __attribute__((always_inline))
half ARcpH1(thread const half& x)
{
    half param = half(1.0);
    return AH1_x(param) / x;
}

static inline __attribute__((always_inline))
half3 AH3_x(thread const half& a)
{
    return half3(a);
}

static inline __attribute__((always_inline))
void FsrEasuH(thread half3& pix, thread const uint2& ip, thread const uint4& con0, thread const uint4& con1, thread const uint4& con2, thread const uint4& con3, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr)
{
    float2 pp = (float2(ip) * as_type<float2>(con0.xy)) + as_type<float2>(con0.zw);
    float2 fp = floor(pp);
    pp -= fp;
    half2 ppp = half2(pp);
    float2 p0 = (fp * as_type<float2>(con1.xy)) + as_type<float2>(con1.zw);
    float2 p1 = p0 + as_type<float2>(con2.xy);
    float2 p2 = p0 + as_type<float2>(con2.zw);
    float2 p3 = p0 + as_type<float2>(con3.xy);
    float2 param = p0;
    half4 bczzR = FsrEasuRH(param, params, source_image, source_imageSmplr);
    float2 param_1 = p0;
    half4 bczzG = FsrEasuGH(param_1, params, source_image, source_imageSmplr);
    float2 param_2 = p0;
    half4 bczzB = FsrEasuBH(param_2, params, source_image, source_imageSmplr);
    float2 param_3 = p1;
    half4 ijfeR = FsrEasuRH(param_3, params, source_image, source_imageSmplr);
    float2 param_4 = p1;
    half4 ijfeG = FsrEasuGH(param_4, params, source_image, source_imageSmplr);
    float2 param_5 = p1;
    half4 ijfeB = FsrEasuBH(param_5, params, source_image, source_imageSmplr);
    float2 param_6 = p2;
    half4 klhgR = FsrEasuRH(param_6, params, source_image, source_imageSmplr);
    float2 param_7 = p2;
    half4 klhgG = FsrEasuGH(param_7, params, source_image, source_imageSmplr);
    float2 param_8 = p2;
    half4 klhgB = FsrEasuBH(param_8, params, source_image, source_imageSmplr);
    float2 param_9 = p3;
    half4 zzonR = FsrEasuRH(param_9, params, source_image, source_imageSmplr);
    float2 param_10 = p3;
    half4 zzonG = FsrEasuGH(param_10, params, source_image, source_imageSmplr);
    float2 param_11 = p3;
    half4 zzonB = FsrEasuBH(param_11, params, source_image, source_imageSmplr);
    half param_12 = half(0.5);
    half param_13 = half(0.5);
    half4 bczzL = (bczzB * AH4_x(param_12)) + ((bczzR * AH4_x(param_13)) + bczzG);
    half param_14 = half(0.5);
    half param_15 = half(0.5);
    half4 ijfeL = (ijfeB * AH4_x(param_14)) + ((ijfeR * AH4_x(param_15)) + ijfeG);
    half param_16 = half(0.5);
    half param_17 = half(0.5);
    half4 klhgL = (klhgB * AH4_x(param_16)) + ((klhgR * AH4_x(param_17)) + klhgG);
    half param_18 = half(0.5);
    half param_19 = half(0.5);
    half4 zzonL = (zzonB * AH4_x(param_18)) + ((zzonR * AH4_x(param_19)) + zzonG);
    half bL = bczzL.x;
    half cL = bczzL.y;
    half iL = ijfeL.x;
    half jL = ijfeL.y;
    half fL = ijfeL.z;
    half eL = ijfeL.w;
    half kL = klhgL.x;
    half lL = klhgL.y;
    half hL = klhgL.z;
    half gL = klhgL.w;
    half oL = zzonL.z;
    half nL = zzonL.w;
    half param_20 = half(0.0);
    half2 dirPX = AH2_x(param_20);
    half param_21 = half(0.0);
    half2 dirPY = AH2_x(param_21);
    half param_22 = half(0.0);
    half2 lenP = AH2_x(param_22);
    half2 param_23 = dirPX;
    half2 param_24 = dirPY;
    half2 param_25 = lenP;
    half2 param_26 = ppp;
    bool param_27 = true;
    bool param_28 = false;
    half2 param_29 = half2(bL, cL);
    half2 param_30 = half2(eL, fL);
    half2 param_31 = half2(fL, gL);
    half2 param_32 = half2(gL, hL);
    half2 param_33 = half2(jL, kL);
    FsrEasuSetH(param_23, param_24, param_25, param_26, param_27, param_28, param_29, param_30, param_31, param_32, param_33);
    dirPX = param_23;
    dirPY = param_24;
    lenP = param_25;
    half2 param_34 = dirPX;
    half2 param_35 = dirPY;
    half2 param_36 = lenP;
    half2 param_37 = ppp;
    bool param_38 = false;
    bool param_39 = true;
    half2 param_40 = half2(fL, gL);
    half2 param_41 = half2(iL, jL);
    half2 param_42 = half2(jL, kL);
    half2 param_43 = half2(kL, lL);
    half2 param_44 = half2(nL, oL);
    FsrEasuSetH(param_34, param_35, param_36, param_37, param_38, param_39, param_40, param_41, param_42, param_43, param_44);
    dirPX = param_34;
    dirPY = param_35;
    lenP = param_36;
    half2 dir = half2(dirPX.x + dirPX.y, dirPY.x + dirPY.y);
    half len = lenP.x + lenP.y;
    half2 dir2 = dir * dir;
    half dirR = dir2.x + dir2.y;
    half param_45 = half(3.0517578125e-05);
    bool zro = dirR < AH1_x(param_45);
    half param_46 = dirR;
    dirR = APrxLoRsqH1(param_46);
    half _1205;
    if (zro)
    {
        half param_47 = half(1.0);
        _1205 = AH1_x(param_47);
    }
    else
    {
        _1205 = dirR;
    }
    dirR = _1205;
    half _1214;
    if (zro)
    {
        half param_48 = half(1.0);
        _1214 = AH1_x(param_48);
    }
    else
    {
        _1214 = dir.x;
    }
    dir.x = _1214;
    half param_49 = dirR;
    dir *= AH2_x(param_49);
    half param_50 = half(0.5);
    len *= AH1_x(param_50);
    len *= len;
    half param_51 = max(abs(dir.x), abs(dir.y));
    half stretch = ((dir.x * dir.x) + (dir.y * dir.y)) * APrxLoRcpH1(param_51);
    half param_52 = half(1.0);
    half param_53 = half(1.0);
    half param_54 = half(1.0);
    half param_55 = half(-0.5);
    half2 len2 = half2(AH1_x(param_52) + ((stretch - AH1_x(param_53)) * len), AH1_x(param_54) + (AH1_x(param_55) * len));
    half param_56 = half(0.5);
    half param_57 = half(-0.289794921875);
    half lob = AH1_x(param_56) + (AH1_x(param_57) * len);
    half param_58 = lob;
    half clp = APrxLoRcpH1(param_58);
    half2 bothR = max(max(half2(-ijfeR.z, ijfeR.z), half2(-klhgR.w, klhgR.w)), max(half2(-ijfeR.y, ijfeR.y), half2(-klhgR.x, klhgR.x)));
    half2 bothG = max(max(half2(-ijfeG.z, ijfeG.z), half2(-klhgG.w, klhgG.w)), max(half2(-ijfeG.y, ijfeG.y), half2(-klhgG.x, klhgG.x)));
    half2 bothB = max(max(half2(-ijfeB.z, ijfeB.z), half2(-klhgB.w, klhgB.w)), max(half2(-ijfeB.y, ijfeB.y), half2(-klhgB.x, klhgB.x)));
    half param_59 = half(0.0);
    half2 pR = AH2_x(param_59);
    half param_60 = half(0.0);
    half2 pG = AH2_x(param_60);
    half param_61 = half(0.0);
    half2 pB = AH2_x(param_61);
    half param_62 = half(0.0);
    half2 pW = AH2_x(param_62);
    half2 param_63 = pR;
    half2 param_64 = pG;
    half2 param_65 = pB;
    half2 param_66 = pW;
    half2 param_67 = half2(half(0.0), half(1.0)) - ppp.xx;
    half2 param_68 = half2(half(-1.0)) - ppp.yy;
    half2 param_69 = dir;
    half2 param_70 = len2;
    half param_71 = lob;
    half param_72 = clp;
    half2 param_73 = bczzR.xy;
    half2 param_74 = bczzG.xy;
    half2 param_75 = bczzB.xy;
    FsrEasuTapH(param_63, param_64, param_65, param_66, param_67, param_68, param_69, param_70, param_71, param_72, param_73, param_74, param_75);
    pR = param_63;
    pG = param_64;
    pB = param_65;
    pW = param_66;
    half2 param_76 = pR;
    half2 param_77 = pG;
    half2 param_78 = pB;
    half2 param_79 = pW;
    half2 param_80 = half2(half(-1.0), half(0.0)) - ppp.xx;
    half2 param_81 = half2(half(1.0)) - ppp.yy;
    half2 param_82 = dir;
    half2 param_83 = len2;
    half param_84 = lob;
    half param_85 = clp;
    half2 param_86 = ijfeR.xy;
    half2 param_87 = ijfeG.xy;
    half2 param_88 = ijfeB.xy;
    FsrEasuTapH(param_76, param_77, param_78, param_79, param_80, param_81, param_82, param_83, param_84, param_85, param_86, param_87, param_88);
    pR = param_76;
    pG = param_77;
    pB = param_78;
    pW = param_79;
    half2 param_89 = pR;
    half2 param_90 = pG;
    half2 param_91 = pB;
    half2 param_92 = pW;
    half2 param_93 = half2(half(0.0), half(-1.0)) - ppp.xx;
    half2 param_94 = half2(half(0.0)) - ppp.yy;
    half2 param_95 = dir;
    half2 param_96 = len2;
    half param_97 = lob;
    half param_98 = clp;
    half2 param_99 = ijfeR.zw;
    half2 param_100 = ijfeG.zw;
    half2 param_101 = ijfeB.zw;
    FsrEasuTapH(param_89, param_90, param_91, param_92, param_93, param_94, param_95, param_96, param_97, param_98, param_99, param_100, param_101);
    pR = param_89;
    pG = param_90;
    pB = param_91;
    pW = param_92;
    half2 param_102 = pR;
    half2 param_103 = pG;
    half2 param_104 = pB;
    half2 param_105 = pW;
    half2 param_106 = half2(half(1.0), half(2.0)) - ppp.xx;
    half2 param_107 = half2(half(1.0)) - ppp.yy;
    half2 param_108 = dir;
    half2 param_109 = len2;
    half param_110 = lob;
    half param_111 = clp;
    half2 param_112 = klhgR.xy;
    half2 param_113 = klhgG.xy;
    half2 param_114 = klhgB.xy;
    FsrEasuTapH(param_102, param_103, param_104, param_105, param_106, param_107, param_108, param_109, param_110, param_111, param_112, param_113, param_114);
    pR = param_102;
    pG = param_103;
    pB = param_104;
    pW = param_105;
    half2 param_115 = pR;
    half2 param_116 = pG;
    half2 param_117 = pB;
    half2 param_118 = pW;
    half2 param_119 = half2(half(2.0), half(1.0)) - ppp.xx;
    half2 param_120 = half2(half(0.0)) - ppp.yy;
    half2 param_121 = dir;
    half2 param_122 = len2;
    half param_123 = lob;
    half param_124 = clp;
    half2 param_125 = klhgR.zw;
    half2 param_126 = klhgG.zw;
    half2 param_127 = klhgB.zw;
    FsrEasuTapH(param_115, param_116, param_117, param_118, param_119, param_120, param_121, param_122, param_123, param_124, param_125, param_126, param_127);
    pR = param_115;
    pG = param_116;
    pB = param_117;
    pW = param_118;
    half2 param_128 = pR;
    half2 param_129 = pG;
    half2 param_130 = pB;
    half2 param_131 = pW;
    half2 param_132 = half2(half(1.0), half(0.0)) - ppp.xx;
    half2 param_133 = half2(half(2.0)) - ppp.yy;
    half2 param_134 = dir;
    half2 param_135 = len2;
    half param_136 = lob;
    half param_137 = clp;
    half2 param_138 = zzonR.zw;
    half2 param_139 = zzonG.zw;
    half2 param_140 = zzonB.zw;
    FsrEasuTapH(param_128, param_129, param_130, param_131, param_132, param_133, param_134, param_135, param_136, param_137, param_138, param_139, param_140);
    pR = param_128;
    pG = param_129;
    pB = param_130;
    pW = param_131;
    half3 aC = half3(pR.x + pR.y, pG.x + pG.y, pB.x + pB.y);
    half aW = pW.x + pW.y;
    half param_141 = aW;
    half param_142 = ARcpH1(param_141);
    pix = min(half3(bothR.y, bothG.y, bothB.y), max(-half3(bothR.x, bothG.x, bothB.x), aC * AH3_x(param_142)));
}

static inline __attribute__((always_inline))
void fsr_easu_pass(thread const uint2& pos, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr, thread uint4& Const0, thread uint4& Const1, thread uint4& Const2, thread uint4& Const3, texture2d<float, access::write> fsr_image)
{
    half3 Gamma2Color = half3(half(0.0));
    uint2 param_1 = pos;
    uint4 param_2 = Const0;
    uint4 param_3 = Const1;
    uint4 param_4 = Const2;
    uint4 param_5 = Const3;
    half3 param;
    FsrEasuH(param, param_1, param_2, param_3, param_4, param_5, params, source_image, source_imageSmplr);
    Gamma2Color = param;
    fsr_image.write(float4(half4(Gamma2Color, half(1.0))), uint2(int2(pos)));
}

static inline __attribute__((always_inline))
half4 FsrRcasLoadH(thread const short2& p, texture2d<float> source_image, sampler source_imageSmplr)
{
    return half4(source_image.read(uint2(int2(p)), 0));
}

static inline __attribute__((always_inline))
void FsrRcasInputH(thread const half& r, thread const half& g, thread const half& b)
{
}

static inline __attribute__((always_inline))
half AMax3H1(thread const half& x, thread const half& y, thread const half& z)
{
    return max(x, max(y, z));
}

static inline __attribute__((always_inline))
half AMin3H1(thread const half& x, thread const half& y, thread const half& z)
{
    return min(x, min(y, z));
}

static inline __attribute__((always_inline))
half APrxMedRcpH1(thread const half& a)
{
    ushort param = ushort(30605);
    half b = as_type<half>(ushort(AW1_x(param) - as_type<ushort>(a)));
    half param_1 = half(2.0);
    return b * (((-b) * a) + AH1_x(param_1));
}

static inline __attribute__((always_inline))
half ASatH1(thread const half& x)
{
    half param = half(0.0);
    half param_1 = half(1.0);
    return clamp(x, AH1_x(param), AH1_x(param_1));
}

static inline __attribute__((always_inline))
void FsrRcasH(thread half& pixR, thread half& pixG, thread half& pixB, thread const uint2& ip, thread const uint4& con, texture2d<float> source_image, sampler source_imageSmplr)
{
    short2 sp = short2(ushort2(ip));
    short2 param = sp + short2(short(0), short(-1));
    half3 b = FsrRcasLoadH(param, source_image, source_imageSmplr).xyz;
    short2 param_1 = sp + short2(short(-1), short(0));
    half3 d = FsrRcasLoadH(param_1, source_image, source_imageSmplr).xyz;
    short2 param_2 = sp;
    half3 e = FsrRcasLoadH(param_2, source_image, source_imageSmplr).xyz;
    short2 param_3 = sp + short2(short(1), short(0));
    half3 f = FsrRcasLoadH(param_3, source_image, source_imageSmplr).xyz;
    short2 param_4 = sp + short2(short(0), short(1));
    half3 h = FsrRcasLoadH(param_4, source_image, source_imageSmplr).xyz;
    half bR = b.x;
    half bG = b.y;
    half bB = b.z;
    half dR = d.x;
    half dG = d.y;
    half dB = d.z;
    half eR = e.x;
    half eG = e.y;
    half eB = e.z;
    half fR = f.x;
    half fG = f.y;
    half fB = f.z;
    half hR = h.x;
    half hG = h.y;
    half hB = h.z;
    half param_5 = bR;
    half param_6 = bG;
    half param_7 = bB;
    FsrRcasInputH(param_5, param_6, param_7);
    bR = param_5;
    bG = param_6;
    bB = param_7;
    half param_8 = dR;
    half param_9 = dG;
    half param_10 = dB;
    FsrRcasInputH(param_8, param_9, param_10);
    dR = param_8;
    dG = param_9;
    dB = param_10;
    half param_11 = eR;
    half param_12 = eG;
    half param_13 = eB;
    FsrRcasInputH(param_11, param_12, param_13);
    eR = param_11;
    eG = param_12;
    eB = param_13;
    half param_14 = fR;
    half param_15 = fG;
    half param_16 = fB;
    FsrRcasInputH(param_14, param_15, param_16);
    fR = param_14;
    fG = param_15;
    fB = param_16;
    half param_17 = hR;
    half param_18 = hG;
    half param_19 = hB;
    FsrRcasInputH(param_17, param_18, param_19);
    hR = param_17;
    hG = param_18;
    hB = param_19;
    half param_20 = half(0.5);
    half param_21 = half(0.5);
    half bL = (bB * AH1_x(param_20)) + ((bR * AH1_x(param_21)) + bG);
    half param_22 = half(0.5);
    half param_23 = half(0.5);
    half dL = (dB * AH1_x(param_22)) + ((dR * AH1_x(param_23)) + dG);
    half param_24 = half(0.5);
    half param_25 = half(0.5);
    half eL = (eB * AH1_x(param_24)) + ((eR * AH1_x(param_25)) + eG);
    half param_26 = half(0.5);
    half param_27 = half(0.5);
    half fL = (fB * AH1_x(param_26)) + ((fR * AH1_x(param_27)) + fG);
    half param_28 = half(0.5);
    half param_29 = half(0.5);
    half hL = (hB * AH1_x(param_28)) + ((hR * AH1_x(param_29)) + hG);
    half param_30 = half(0.25);
    half param_31 = half(0.25);
    half param_32 = half(0.25);
    half param_33 = half(0.25);
    half nz = ((((AH1_x(param_30) * bL) + (AH1_x(param_31) * dL)) + (AH1_x(param_32) * fL)) + (AH1_x(param_33) * hL)) - eL;
    half param_34 = bL;
    half param_35 = dL;
    half param_36 = eL;
    half param_37 = AMax3H1(param_34, param_35, param_36);
    half param_38 = fL;
    half param_39 = hL;
    half param_40 = bL;
    half param_41 = dL;
    half param_42 = eL;
    half param_43 = AMin3H1(param_40, param_41, param_42);
    half param_44 = fL;
    half param_45 = hL;
    half param_46 = AMax3H1(param_37, param_38, param_39) - AMin3H1(param_43, param_44, param_45);
    half param_47 = abs(nz) * APrxMedRcpH1(param_46);
    nz = ASatH1(param_47);
    half param_48 = half(-0.5);
    half param_49 = half(1.0);
    nz = (AH1_x(param_48) * nz) + AH1_x(param_49);
    half param_50 = bR;
    half param_51 = dR;
    half param_52 = fR;
    half mn4R = min(AMin3H1(param_50, param_51, param_52), hR);
    half param_53 = bG;
    half param_54 = dG;
    half param_55 = fG;
    half mn4G = min(AMin3H1(param_53, param_54, param_55), hG);
    half param_56 = bB;
    half param_57 = dB;
    half param_58 = fB;
    half mn4B = min(AMin3H1(param_56, param_57, param_58), hB);
    half param_59 = bR;
    half param_60 = dR;
    half param_61 = fR;
    half mx4R = max(AMax3H1(param_59, param_60, param_61), hR);
    half param_62 = bG;
    half param_63 = dG;
    half param_64 = fG;
    half mx4G = max(AMax3H1(param_62, param_63, param_64), hG);
    half param_65 = bB;
    half param_66 = dB;
    half param_67 = fB;
    half mx4B = max(AMax3H1(param_65, param_66, param_67), hB);
    half2 peakC = half2(half(1.0), half(-4.0));
    half param_68 = half(4.0);
    half param_69 = AH1_x(param_68) * mx4R;
    half hitMinR = min(mn4R, eR) * ARcpH1(param_69);
    half param_70 = half(4.0);
    half param_71 = AH1_x(param_70) * mx4G;
    half hitMinG = min(mn4G, eG) * ARcpH1(param_71);
    half param_72 = half(4.0);
    half param_73 = AH1_x(param_72) * mx4B;
    half hitMinB = min(mn4B, eB) * ARcpH1(param_73);
    half param_74 = half(4.0);
    half param_75 = (AH1_x(param_74) * mn4R) + peakC.y;
    half hitMaxR = (peakC.x - max(mx4R, eR)) * ARcpH1(param_75);
    half param_76 = half(4.0);
    half param_77 = (AH1_x(param_76) * mn4G) + peakC.y;
    half hitMaxG = (peakC.x - max(mx4G, eG)) * ARcpH1(param_77);
    half param_78 = half(4.0);
    half param_79 = (AH1_x(param_78) * mn4B) + peakC.y;
    half hitMaxB = (peakC.x - max(mx4B, eB)) * ARcpH1(param_79);
    half lobeR = max(-hitMinR, hitMaxR);
    half lobeG = max(-hitMinG, hitMaxG);
    half lobeB = max(-hitMinB, hitMaxB);
    half param_80 = half(-0.1875);
    half param_81 = lobeR;
    half param_82 = lobeG;
    half param_83 = lobeB;
    half param_84 = half(0.0);
    half lobe = max(AH1_x(param_80), min(AMax3H1(param_81, param_82, param_83), AH1_x(param_84))) * as_type<half2>(con.y).x;
    half param_85 = half(4.0);
    half param_86 = half(1.0);
    half param_87 = (AH1_x(param_85) * lobe) + AH1_x(param_86);
    half rcpL = APrxMedRcpH1(param_87);
    pixR = (((((lobe * bR) + (lobe * dR)) + (lobe * hR)) + (lobe * fR)) + eR) * rcpL;
    pixG = (((((lobe * bG) + (lobe * dG)) + (lobe * hG)) + (lobe * fG)) + eG) * rcpL;
    pixB = (((((lobe * bB) + (lobe * dB)) + (lobe * hB)) + (lobe * fB)) + eB) * rcpL;
}

static inline __attribute__((always_inline))
void fsr_rcas_pass(thread const uint2& pos, texture2d<float> source_image, sampler source_imageSmplr, thread uint4& Const0, texture2d<float, access::write> fsr_image)
{
    half3 Gamma2Color = half3(half(0.0));
    uint2 param_3 = pos;
    uint4 param_4 = Const0;
    half param;
    half param_1;
    half param_2;
    FsrRcasH(param, param_1, param_2, param_3, param_4, source_image, source_imageSmplr);
    Gamma2Color.x = param;
    Gamma2Color.y = param_1;
    Gamma2Color.z = param_2;
    fsr_image.write(float4(half4(Gamma2Color, half(1.0))), uint2(int2(pos)));
}

static inline __attribute__((always_inline))
void fsr_pass(thread const uint2& pos, constant Params& params, texture2d<float> source_image, sampler source_imageSmplr, thread uint4& Const0, thread uint4& Const1, thread uint4& Const2, thread uint4& Const3, texture2d<float, access::write> fsr_image)
{
    if (params.pass == 0)
    {
        uint2 param = pos;
        fsr_easu_pass(param, params, source_image, source_imageSmplr, Const0, Const1, Const2, Const3, fsr_image);
    }
    else
    {
        if (params.pass == 1)
        {
            uint2 param_1 = pos;
            fsr_rcas_pass(param_1, source_image, source_imageSmplr, Const0, fsr_image);
        }
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]], uint3 gl_WorkGroupID [[threadgroup_position_in_grid]])
{
    uint4 Const0;
    uint4 Const1;
    uint4 Const2;
    uint4 Const3;
    if (params.pass == 0)
    {
        int2 part = part_size(params);
        float param_4 = float(part.x);
        float param_5 = float(part.y);
        float param_6 = params.resolution_width;
        float param_7 = params.resolution_height;
        float param_8 = params.upscaled_width;
        float param_9 = params.upscaled_height;
        uint4 param;
        uint4 param_1;
        uint4 param_2;
        uint4 param_3;
        FsrEasuCon(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9);
        Const0 = param;
        Const1 = param_1;
        Const2 = param_2;
        Const3 = param_3;
    }
    else
    {
        if (params.pass == 1)
        {
            float param_11 = params.sharpness;
            uint4 param_10;
            FsrRcasCon(param_10, param_11);
            Const0 = param_10;
        }
    }
    uint param_12 = gl_LocalInvocationID.x;
    uint2 gxy = ARmp8x8(param_12) + uint2(gl_WorkGroupID.x << 4u, gl_WorkGroupID.y << 4u);
    uint2 param_13 = gxy;
    fsr_pass(param_13, params, spvDescriptorSet0.source_image, spvDescriptorSet0.source_imageSmplr, Const0, Const1, Const2, Const3, spvDescriptorSet1.fsr_image);
    gxy.x += 8u;
    uint2 param_14 = gxy;
    fsr_pass(param_14, params, spvDescriptorSet0.source_image, spvDescriptorSet0.source_imageSmplr, Const0, Const1, Const2, Const3, spvDescriptorSet1.fsr_image);
    gxy.y += 8u;
    uint2 param_15 = gxy;
    fsr_pass(param_15, params, spvDescriptorSet0.source_image, spvDescriptorSet0.source_imageSmplr, Const0, Const1, Const2, Const3, spvDescriptorSet1.fsr_image);
    gxy.x -= 8u;
    uint2 param_16 = gxy;
    fsr_pass(param_16, params, spvDescriptorSet0.source_image, spvDescriptorSet0.source_imageSmplr, Const0, Const1, Const2, Const3, spvDescriptorSet1.fsr_image);
}

