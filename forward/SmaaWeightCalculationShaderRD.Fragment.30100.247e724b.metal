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
    float2 inv_size;
    int2 size;
    float4 subsample_indices;
    float2 part_uv_max;
    float2 pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> edges_tex [[id(0)]];
    sampler edges_texSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> area_tex [[id(0)]];
    sampler area_texSmplr [[id(1)]];
    texture2d<float> search_tex [[id(2)]];
    sampler search_texSmplr [[id(3)]];
};

struct main0_out
{
    float4 weights [[color(0)]];
};

struct main0_in
{
    float2 tex_coord [[user(locn0)]];
    float2 pix_coord [[user(locn1)]];
    float4 offset_0 [[user(locn2)]];
    float4 offset_1 [[user(locn3)]];
    float4 offset_2 [[user(locn4)]];
};

static inline __attribute__((always_inline))
float4 read_edges(thread const float2& uv, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params)
{
    return edges_tex.sample(edges_texSmplr, fast::min(uv, params.part_uv_max), level(0.0));
}

static inline __attribute__((always_inline))
float2 SMAASearchDiag1(thread const float2& tex_coord, thread const float2& dir, thread float2& e, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params)
{
    float4 coord = float4(tex_coord, -1.0, 1.0);
    float3 t = float3(params.inv_size, 1.0);
    for (;;)
    {
        bool _190 = coord.z < 15.0;
        bool _198;
        if (_190)
        {
            _198 = coord.w > 0.89999997615814208984375;
        }
        else
        {
            _198 = _190;
        }
        if (_198)
        {
            float4 _204 = coord;
            float3 _206 = fma(t, float3(dir, 1.0), _204.xyz);
            coord.x = _206.x;
            coord.y = _206.y;
            coord.z = _206.z;
            float2 param = coord.xy;
            e = read_edges(param, edges_tex, edges_texSmplr, params).xy;
            coord.w = dot(e, float2(0.5));
            continue;
        }
        else
        {
            break;
        }
    }
    return coord.zw;
}

static inline __attribute__((always_inline))
float4 SMAADecodeDiagBilinearAccess(thread float4& e)
{
    float4 _148 = e;
    float4 _150 = e;
    float2 _156 = _148.xz * abs((_150.xz * 5.0) - float2(3.75));
    e.x = _156.x;
    e.z = _156.y;
    return round(e);
}

static inline __attribute__((always_inline))
void SMAAMovc(thread const bool2& cond, thread float2& variable, thread const float2& value)
{
    if (cond.x)
    {
        variable.x = value.x;
    }
    if (cond.y)
    {
        variable.y = value.y;
    }
}

static inline __attribute__((always_inline))
float2 SMAAAreaDiag(thread const float2& dist, thread const float2& e, thread const float& offset, texture2d<float> area_tex, sampler area_texSmplr)
{
    float2 coord = fma(float2(20.0), e, dist);
    coord = fma(float2(0.0062500000931322574615478515625, 0.001785714295692741870880126953125), coord, float2(0.00312500004656612873077392578125, 0.0008928571478463709354400634765625));
    coord.x += 0.5;
    coord.y += (0.14285714924335479736328125 * offset);
    return area_tex.sample(area_texSmplr, coord, level(0.0)).xy;
}

static inline __attribute__((always_inline))
float2 SMAADecodeDiagBilinearAccess(thread float2& e)
{
    e.x *= abs((5.0 * e.x) - 3.75);
    return round(e);
}

static inline __attribute__((always_inline))
float2 SMAASearchDiag2(thread const float2& tex_coord, thread const float2& dir, thread float2& e, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params)
{
    float4 coord = float4(tex_coord, -1.0, 1.0);
    coord.x += (0.25 * params.inv_size.x);
    float3 t = float3(params.inv_size, 1.0);
    for (;;)
    {
        bool _254 = coord.z < 15.0;
        bool _260;
        if (_254)
        {
            _260 = coord.w > 0.89999997615814208984375;
        }
        else
        {
            _260 = _254;
        }
        if (_260)
        {
            float4 _266 = coord;
            float3 _268 = fma(t, float3(dir, 1.0), _266.xyz);
            coord.x = _268.x;
            coord.y = _268.y;
            coord.z = _268.z;
            float2 param = coord.xy;
            e = read_edges(param, edges_tex, edges_texSmplr, params).xy;
            float2 param_1 = e;
            float2 _282 = SMAADecodeDiagBilinearAccess(param_1);
            e = _282;
            coord.w = dot(e, float2(0.5));
            continue;
        }
        else
        {
            break;
        }
    }
    return coord.zw;
}

static inline __attribute__((always_inline))
float2 SMAACalculateDiagWeights(thread const float2& tex_coord, thread const float2& e, thread const float4& subsample_indices, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params, texture2d<float> area_tex, sampler area_texSmplr)
{
    float2 weights = float2(0.0);
    float4 d;
    float2 end;
    if (e.x > 0.0)
    {
        float2 param = tex_coord;
        float2 param_1 = float2(-1.0, 1.0);
        float2 param_2;
        float2 _336 = SMAASearchDiag1(param, param_1, param_2, edges_tex, edges_texSmplr, params);
        end = param_2;
        d.x = _336.x;
        d.z = _336.y;
        d.x += float(end.y > 0.89999997615814208984375);
    }
    else
    {
        d.x = 0.0;
        d.z = 0.0;
    }
    float2 param_3 = tex_coord;
    float2 param_4 = float2(1.0, -1.0);
    float2 param_5;
    float2 _360 = SMAASearchDiag1(param_3, param_4, param_5, edges_tex, edges_texSmplr, params);
    end = param_5;
    d.y = _360.x;
    d.w = _360.y;
    if ((d.x + d.y) > 2.0)
    {
        float4 coords = fma(float4((-d.x) + 0.25, d.x, d.y, (-d.y) - 0.25), params.inv_size.xyxy, tex_coord.xyxy);
        float2 _410 = edges_tex.sample(edges_texSmplr, fast::min(coords.xy, params.part_uv_max - (float2(-1.0, 0.0) * params.inv_size)), level(0.0), int2(-1, 0)).xy;
        float4 c;
        c.x = _410.x;
        c.y = _410.y;
        float2 _429 = edges_tex.sample(edges_texSmplr, fast::min(coords.zw, params.part_uv_max - (float2(1.0, 0.0) * params.inv_size)), level(0.0), int2(1, 0)).xy;
        c.z = _429.x;
        c.w = _429.y;
        float4 param_6 = c;
        float4 _436 = SMAADecodeDiagBilinearAccess(param_6);
        c = float4(_436.y, _436.x, _436.w, _436.z);
        float2 cc = fma(float2(2.0), c.xz, c.yw);
        bool2 param_7 = step(float2(0.89999997615814208984375), d.zw) != float2(0.0);
        float2 param_8 = cc;
        float2 param_9 = float2(0.0);
        SMAAMovc(param_7, param_8, param_9);
        cc = param_8;
        float2 param_10 = d.xy;
        float2 param_11 = cc;
        float param_12 = subsample_indices.z;
        weights += SMAAAreaDiag(param_10, param_11, param_12, area_tex, area_texSmplr);
    }
    float2 param_13 = tex_coord;
    float2 param_14 = float2(-1.0);
    float2 param_15;
    float2 _473 = SMAASearchDiag2(param_13, param_14, param_15, edges_tex, edges_texSmplr, params);
    end = param_15;
    d.x = _473.x;
    d.z = _473.y;
    if (edges_tex.sample(edges_texSmplr, fast::min(tex_coord, params.part_uv_max - (float2(1.0, 0.0) * params.inv_size)), level(0.0), int2(1, 0)).x > 0.0)
    {
        float2 param_16 = tex_coord;
        float2 param_17 = float2(1.0);
        float2 param_18;
        float2 _498 = SMAASearchDiag2(param_16, param_17, param_18, edges_tex, edges_texSmplr, params);
        end = param_18;
        d.y = _498.x;
        d.w = _498.y;
        d.y += float(end.y > 0.89999997615814208984375);
    }
    else
    {
        d.y = 0.0;
        d.w = 0.0;
    }
    if ((d.x + d.y) > 2.0)
    {
        float4 coords_1 = fma(float4(-d.x, -d.x, d.y, d.y), params.inv_size.xyxy, tex_coord.xyxy);
        float4 c_1;
        c_1.x = edges_tex.sample(edges_texSmplr, fast::min(coords_1.xy, params.part_uv_max - (float2(-1.0, 0.0) * params.inv_size)), level(0.0), int2(-1, 0)).y;
        c_1.y = edges_tex.sample(edges_texSmplr, fast::min(coords_1.xy, params.part_uv_max - (float2(0.0, -1.0) * params.inv_size)), level(0.0), int2(0, -1)).x;
        float2 _583 = edges_tex.sample(edges_texSmplr, fast::min(coords_1.zw, params.part_uv_max - (float2(1.0, 0.0) * params.inv_size)), level(0.0), int2(1, 0)).yx;
        c_1.z = _583.x;
        c_1.w = _583.y;
        float2 cc_1 = fma(float2(2.0), c_1.xz, c_1.yw);
        bool2 param_19 = step(float2(0.89999997615814208984375), d.zw) != float2(0.0);
        float2 param_20 = cc_1;
        float2 param_21 = float2(0.0);
        SMAAMovc(param_19, param_20, param_21);
        cc_1 = param_20;
        float2 param_22 = d.xy;
        float2 param_23 = cc_1;
        float param_24 = subsample_indices.w;
        weights += SMAAAreaDiag(param_22, param_23, param_24, area_tex, area_texSmplr).yx;
    }
    return weights;
}

static inline __attribute__((always_inline))
float SMAASearchLength(thread const float2& e, thread const float& offset, texture2d<float> search_tex, sampler search_texSmplr)
{
    float2 scale = float2(33.0, -33.0);
    float2 bias0 = float2(66.0, 33.0) * float2(offset, 1.0);
    scale += float2(-1.0, 1.0);
    bias0 += float2(0.5, -0.5);
    scale *= float2(0.015625, 0.0625);
    bias0 *= float2(0.015625, 0.0625);
    return search_tex.sample(search_texSmplr, fma(scale, e, bias0), level(0.0)).x;
}

static inline __attribute__((always_inline))
float SMAASearchXLeft(thread float2& tex_coord, thread const float& end, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params, texture2d<float> search_tex, sampler search_texSmplr)
{
    float2 e = float2(0.0, 1.0);
    for (;;)
    {
        bool _663 = tex_coord.x > end;
        bool _670;
        if (_663)
        {
            _670 = e.y > 0.828100025653839111328125;
        }
        else
        {
            _670 = _663;
        }
        bool _676;
        if (_670)
        {
            _676 = e.x == 0.0;
        }
        else
        {
            _676 = _670;
        }
        if (_676)
        {
            float2 param = tex_coord;
            e = read_edges(param, edges_tex, edges_texSmplr, params).xy;
            tex_coord = fma(float2(-2.0, -0.0), params.inv_size, tex_coord);
            continue;
        }
        else
        {
            break;
        }
    }
    float2 param_1 = e;
    float param_2 = 0.0;
    float offset = fma(-2.007874011993408203125, SMAASearchLength(param_1, param_2, search_tex, search_texSmplr), 3.25);
    return fma(params.inv_size.x, offset, tex_coord.x);
}

static inline __attribute__((always_inline))
float SMAASearchXRight(thread float2& tex_coord, thread const float& end, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params, texture2d<float> search_tex, sampler search_texSmplr)
{
    float2 e = float2(0.0, 1.0);
    for (;;)
    {
        bool _713 = tex_coord.x < end;
        bool _719;
        if (_713)
        {
            _719 = e.y > 0.828100025653839111328125;
        }
        else
        {
            _719 = _713;
        }
        bool _725;
        if (_719)
        {
            _725 = e.x == 0.0;
        }
        else
        {
            _725 = _719;
        }
        if (_725)
        {
            float2 param = tex_coord;
            e = read_edges(param, edges_tex, edges_texSmplr, params).xy;
            tex_coord = fma(float2(2.0, 0.0), params.inv_size, tex_coord);
            continue;
        }
        else
        {
            break;
        }
    }
    float2 param_1 = e;
    float param_2 = 0.5;
    float offset = fma(-2.007874011993408203125, SMAASearchLength(param_1, param_2, search_tex, search_texSmplr), 3.25);
    return fma(-params.inv_size.x, offset, tex_coord.x);
}

static inline __attribute__((always_inline))
float2 SMAAArea(thread const float2& dist, thread const float& e1, thread const float& e2, thread const float& offset, texture2d<float> area_tex, sampler area_texSmplr)
{
    float2 tex_coord = fma(float2(16.0), round(float2(e1, e2) * 4.0), dist);
    tex_coord = fma(float2(0.0062500000931322574615478515625, 0.001785714295692741870880126953125), tex_coord, float2(0.00312500004656612873077392578125, 0.0008928571478463709354400634765625));
    tex_coord.y = fma(0.14285714924335479736328125, offset, tex_coord.y);
    return area_tex.sample(area_texSmplr, tex_coord, level(0.0)).xy;
}

static inline __attribute__((always_inline))
void SMAADetectHorizontalCornerPattern(thread float2& weights, thread const float4& coord, thread const float2& d, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params)
{
    float2 left_right = step(d, d.yx);
    float2 rounding = left_right * 0.75;
    rounding /= float2(left_right.x + left_right.y);
    float2 factor = float2(1.0);
    factor.x -= (rounding.x * edges_tex.sample(edges_texSmplr, fast::min(coord.xy, params.part_uv_max - (float2(0.0, 1.0) * params.inv_size)), level(0.0), int2(0, 1)).x);
    factor.x -= (rounding.y * edges_tex.sample(edges_texSmplr, fast::min(coord.zw, params.part_uv_max - (float2(1.0) * params.inv_size)), level(0.0), int2(1)).x);
    factor.y -= (rounding.x * edges_tex.sample(edges_texSmplr, fast::min(coord.xy, params.part_uv_max - (float2(0.0, -2.0) * params.inv_size)), level(0.0), int2(0, -2)).x);
    factor.y -= (rounding.y * edges_tex.sample(edges_texSmplr, fast::min(coord.zw, params.part_uv_max - (float2(1.0, -2.0) * params.inv_size)), level(0.0), int2(1, -2)).x);
    weights *= fast::clamp(factor, float2(0.0), float2(1.0));
}

static inline __attribute__((always_inline))
float SMAASearchYUp(thread float2& tex_coord, thread const float& end, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params, texture2d<float> search_tex, sampler search_texSmplr)
{
    float2 e = float2(1.0, 0.0);
    for (;;)
    {
        bool _759 = tex_coord.y > end;
        bool _765;
        if (_759)
        {
            _765 = e.x > 0.828100025653839111328125;
        }
        else
        {
            _765 = _759;
        }
        bool _771;
        if (_765)
        {
            _771 = e.y == 0.0;
        }
        else
        {
            _771 = _765;
        }
        if (_771)
        {
            float2 param = tex_coord;
            e = read_edges(param, edges_tex, edges_texSmplr, params).xy;
            tex_coord = fma(float2(-0.0, -2.0), params.inv_size, tex_coord);
            continue;
        }
        else
        {
            break;
        }
    }
    float2 param_1 = e.yx;
    float param_2 = 0.0;
    float offset = fma(-2.007874011993408203125, SMAASearchLength(param_1, param_2, search_tex, search_texSmplr), 3.25);
    return fma(params.inv_size.y, offset, tex_coord.y);
}

static inline __attribute__((always_inline))
float SMAASearchYDown(thread float2& tex_coord, thread const float& end, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params, texture2d<float> search_tex, sampler search_texSmplr)
{
    float2 e = float2(1.0, 0.0);
    for (;;)
    {
        bool _805 = tex_coord.y < end;
        bool _811;
        if (_805)
        {
            _811 = e.x > 0.828100025653839111328125;
        }
        else
        {
            _811 = _805;
        }
        bool _817;
        if (_811)
        {
            _817 = e.y == 0.0;
        }
        else
        {
            _817 = _811;
        }
        if (_817)
        {
            float2 param = tex_coord;
            e = read_edges(param, edges_tex, edges_texSmplr, params).xy;
            tex_coord = fma(float2(0.0, 2.0), params.inv_size, tex_coord);
            continue;
        }
        else
        {
            break;
        }
    }
    float2 param_1 = e.yx;
    float param_2 = 0.5;
    float offset = fma(-2.007874011993408203125, SMAASearchLength(param_1, param_2, search_tex, search_texSmplr), 3.25);
    return fma(-params.inv_size.y, offset, tex_coord.y);
}

static inline __attribute__((always_inline))
void SMAADetectVerticalCornerPattern(thread float2& weights, thread const float4& coord, thread const float2& d, texture2d<float> edges_tex, sampler edges_texSmplr, constant Params& params)
{
    float2 left_right = step(d, d.yx);
    float2 rounding = left_right * 0.75;
    rounding /= float2(left_right.x + left_right.y);
    float2 factor = float2(1.0);
    factor.x -= (rounding.x * edges_tex.sample(edges_texSmplr, fast::min(coord.xy, params.part_uv_max - (float2(1.0, 0.0) * params.inv_size)), level(0.0), int2(1, 0)).y);
    factor.x -= (rounding.y * edges_tex.sample(edges_texSmplr, fast::min(coord.zw, params.part_uv_max - (float2(1.0) * params.inv_size)), level(0.0), int2(1)).y);
    factor.y -= (rounding.x * edges_tex.sample(edges_texSmplr, fast::min(coord.xy, params.part_uv_max - (float2(-2.0, 0.0) * params.inv_size)), level(0.0), int2(-2, 0)).y);
    factor.y -= (rounding.y * edges_tex.sample(edges_texSmplr, fast::min(coord.zw, params.part_uv_max - (float2(-2.0, 1.0) * params.inv_size)), level(0.0), int2(-2, 1)).y);
    weights *= fast::clamp(factor, float2(0.0), float2(1.0));
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]])
{
    main0_out out = {};
    spvUnsafeArray<float4, 3> offset = {};
    offset[0] = in.offset_0;
    offset[1] = in.offset_1;
    offset[2] = in.offset_2;
    out.weights = float4(0.0);
    float2 param = in.tex_coord;
    float2 e = read_edges(param, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params).xy;
    if (e.y > 0.0)
    {
        float2 param_1 = in.tex_coord;
        float2 param_2 = e;
        float4 param_3 = params.subsample_indices;
        float2 _1101 = SMAACalculateDiagWeights(param_1, param_2, param_3, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params, spvDescriptorSet1.area_tex, spvDescriptorSet1.area_texSmplr);
        out.weights.x = _1101.x;
        out.weights.y = _1101.y;
        if (out.weights.x == (-out.weights.y))
        {
            float2 param_4 = offset[0].xy;
            float param_5 = offset[2].x;
            float _1128 = SMAASearchXLeft(param_4, param_5, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params, spvDescriptorSet1.search_tex, spvDescriptorSet1.search_texSmplr);
            float3 coords;
            coords.x = _1128;
            coords.y = offset[1].y;
            float2 d;
            d.x = coords.x;
            float2 param_6 = coords.xy;
            float e1 = read_edges(param_6, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params).x;
            float2 param_7 = offset[0].zw;
            float param_8 = offset[2].y;
            float _1150 = SMAASearchXRight(param_7, param_8, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params, spvDescriptorSet1.search_tex, spvDescriptorSet1.search_texSmplr);
            coords.z = _1150;
            d.y = coords.z;
            d = abs(round(fma(float2(params.size.xx), d, -in.pix_coord.xx)));
            float2 sqrt_d = sqrt(d);
            float e2 = spvDescriptorSet0.edges_tex.sample(spvDescriptorSet0.edges_texSmplr, fast::min(coords.zy, params.part_uv_max - (float2(1.0, 0.0) * params.inv_size)), level(0.0), int2(1, 0)).x;
            float2 param_9 = sqrt_d;
            float param_10 = e1;
            float param_11 = e2;
            float param_12 = params.subsample_indices.y;
            float2 _1193 = SMAAArea(param_9, param_10, param_11, param_12, spvDescriptorSet1.area_tex, spvDescriptorSet1.area_texSmplr);
            out.weights.x = _1193.x;
            out.weights.y = _1193.y;
            coords.y = in.tex_coord.y;
            float2 param_13 = out.weights.xy;
            float4 param_14 = coords.xyzy;
            float2 param_15 = d;
            SMAADetectHorizontalCornerPattern(param_13, param_14, param_15, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params);
            out.weights.x = param_13.x;
            out.weights.y = param_13.y;
        }
        else
        {
            e.x = 0.0;
        }
    }
    if (e.x > 0.0)
    {
        float2 param_16 = offset[1].xy;
        float param_17 = offset[2].z;
        float _1230 = SMAASearchYUp(param_16, param_17, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params, spvDescriptorSet1.search_tex, spvDescriptorSet1.search_texSmplr);
        float3 coords_1;
        coords_1.y = _1230;
        coords_1.x = offset[0].x;
        float2 d_1;
        d_1.x = coords_1.y;
        float2 param_18 = coords_1.xy;
        float e1_1 = read_edges(param_18, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params).y;
        float2 param_19 = offset[1].zw;
        float param_20 = offset[2].w;
        float _1252 = SMAASearchYDown(param_19, param_20, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params, spvDescriptorSet1.search_tex, spvDescriptorSet1.search_texSmplr);
        coords_1.z = _1252;
        d_1.y = coords_1.z;
        d_1 = abs(round(fma(float2(params.size.yy), d_1, -in.pix_coord.yy)));
        float2 sqrt_d_1 = sqrt(d_1);
        float e2_1 = spvDescriptorSet0.edges_tex.sample(spvDescriptorSet0.edges_texSmplr, fast::min(coords_1.xz, params.part_uv_max - (float2(0.0, 1.0) * params.inv_size)), level(0.0), int2(0, 1)).y;
        float2 param_21 = sqrt_d_1;
        float param_22 = e1_1;
        float param_23 = e2_1;
        float param_24 = params.subsample_indices.x;
        float2 _1293 = SMAAArea(param_21, param_22, param_23, param_24, spvDescriptorSet1.area_tex, spvDescriptorSet1.area_texSmplr);
        out.weights.z = _1293.x;
        out.weights.w = _1293.y;
        coords_1.x = in.tex_coord.x;
        float2 param_25 = out.weights.zw;
        float4 param_26 = coords_1.xyxz;
        float2 param_27 = d_1;
        SMAADetectVerticalCornerPattern(param_25, param_26, param_27, spvDescriptorSet0.edges_tex, spvDescriptorSet0.edges_texSmplr, params);
        out.weights.z = param_25.x;
        out.weights.w = param_25.y;
    }
    return out;
}

