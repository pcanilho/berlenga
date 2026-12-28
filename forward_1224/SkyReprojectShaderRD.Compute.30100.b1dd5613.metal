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

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Params
{
    float4 to_prev_view[3];
    float4 projection;
    float4 prev_projection;
    int2 size;
    int2 offset;
    int2 low_size;
    uint history_valid;
    uint drawn;
    float history_scale;
    float resample;
    float2 jitter_uv;
};

struct Layer
{
    float4 offset;
    float4 misc;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> new_samples [[id(0)]];
    sampler new_samplesSmplr [[id(1)]];
    texture2d<float> history [[id(2)]];
    sampler historySmplr [[id(3)]];
    texture2d<float, access::write> dest [[id(4)]];
    constant Layer* layer [[id(5)]];
    texture2d<float> new_depth [[id(6)]];
    sampler new_depthSmplr [[id(7)]];
    texture2d<float> depth_history [[id(8)]];
    sampler depth_historySmplr [[id(9)]];
    texture2d<float, access::write> depth_dest [[id(10)]];
};

static inline __attribute__((always_inline))
float4 sky_resolve_sample(thread const float2& p_uv, thread const int2& p_size, texture2d<float> history, sampler historySmplr)
{
    float2 tex_size = float2(p_size);
    float2 pos = p_uv * tex_size;
    float2 center = floor(pos - float2(0.5)) + float2(0.5);
    float2 f = pos - center;
    float2 w0 = f * (float2(-0.5) + (f * (float2(1.0) - (f * 0.5))));
    float2 w1 = float2(1.0) + ((f * f) * (float2(-2.5) + (f * 1.5)));
    float2 w2 = f * (float2(0.5) + (f * (float2(2.0) - (f * 1.5))));
    float2 w3 = (f * f) * (float2(-0.5) + (f * 0.5));
    float2 w12 = w1 + w2;
    float2 tc0 = (center - float2(1.0)) / tex_size;
    float2 tc12 = (center + (w2 / w12)) / tex_size;
    float2 tc3 = (center + float2(2.0)) / tex_size;
    float4 _240 = ((((((history.sample(historySmplr, float2(tc0.x, tc0.y), level(0.0)) * (w0.x * w0.y)) + (history.sample(historySmplr, float2(tc12.x, tc0.y), level(0.0)) * (w12.x * w0.y))) + (history.sample(historySmplr, float2(tc3.x, tc0.y), level(0.0)) * (w3.x * w0.y))) + (history.sample(historySmplr, float2(tc0.x, tc12.y), level(0.0)) * (w0.x * w12.y))) + (history.sample(historySmplr, float2(tc12.x, tc12.y), level(0.0)) * (w12.x * w12.y))) + (history.sample(historySmplr, float2(tc3.x, tc12.y), level(0.0)) * (w3.x * w12.y))) + (history.sample(historySmplr, float2(tc0.x, tc3.y), level(0.0)) * (w0.x * w3.y));
    float4 c = (_240 + (history.sample(historySmplr, float2(tc12.x, tc3.y), level(0.0)) * (w12.x * w3.y))) + (history.sample(historySmplr, float2(tc3.x, tc3.y), level(0.0)) * (w3.x * w3.y));
    int2 i0 = int2(floor(pos - float2(0.5)));
    float4 lo = float4(100000002004087734272.0);
    float4 hi = float4(-100000002004087734272.0);
    for (int i = 0; i < 4; i++)
    {
        float4 v = history.read(uint2(clamp(i0 + int2(i & 1, i >> 1), int2(0), p_size - int2(1))), 0);
        lo = fast::min(lo, v);
        hi = fast::max(hi, v);
    }
    return fast::clamp(c, lo, hi);
}

static inline __attribute__((always_inline))
float4 sample_history(thread const float2& uv, texture2d<float> history, sampler historySmplr, constant Params& params)
{
    float2 param = uv;
    int2 param_1 = params.size;
    return sky_resolve_sample(param, param_1, history, historySmplr);
}

static inline __attribute__((always_inline))
bool prev_screen(thread const float3& p_view, thread const float& p_d, thread float2& r_uv, constant Params& params, constant Layer& layer)
{
    float3 _341;
    if (p_d > 0.0)
    {
        _341 = (fast::normalize(p_view) * p_d) + layer.offset.xyz;
    }
    else
    {
        _341 = p_view;
    }
    float3 view = _341;
    float3 prev_view = float3x3(float3(params.to_prev_view[0].xyz), float3(params.to_prev_view[1].xyz), float3(params.to_prev_view[2].xyz)) * view;
    r_uv = float2(0.0);
    if (prev_view.z >= (-9.9999997473787516355514526367188e-06))
    {
        return false;
    }
    float2 prev_ndc = float2(((prev_view.x / (-prev_view.z)) * params.prev_projection.y) - params.prev_projection.x, ((prev_view.y / (-prev_view.z)) * params.prev_projection.w) - params.prev_projection.z);
    r_uv = (prev_ndc * 0.5) + float2(0.5);
    bool _431 = all(r_uv >= float2(0.0));
    bool _438;
    if (_431)
    {
        _438 = all(r_uv <= float2(1.0));
    }
    else
    {
        _438 = _431;
    }
    return _438;
}

static inline __attribute__((always_inline))
bool reproject(thread const int2& px, thread float4& r_color, thread float& r_depth, thread float2& prev_uv, texture2d<float> history, sampler historySmplr, constant Params& params, constant Layer& layer, texture2d<float> depth_history, sampler depth_historySmplr)
{
    prev_uv = float2(0.0);
    r_color = float4(0.0);
    r_depth = 0.0;
    if (params.history_valid == 0u)
    {
        return false;
    }
    float2 ndc = (((float2(px) + float2(0.5)) / float2(params.size)) * 2.0) - float2(1.0);
    float3 view = float3((ndc.x + params.projection.x) / params.projection.y, (ndc.y + params.projection.z) / params.projection.w, -1.0);
    float3 param = view;
    float param_1 = 0.0;
    float2 param_2;
    bool _487 = prev_screen(param, param_1, param_2, params, layer);
    prev_uv = param_2;
    bool on = _487;
    float _557;
    float2 param_5;
    for (int i = 0; (i < 2) && on; i++)
    {
        int2 at = int2(prev_uv * float2(params.size));
        float dh = depth_history.read(uint2(clamp(at, int2(0), params.size - int2(1))), 0).x;
        if (dh <= 0.0)
        {
            float near = 100000002004087734272.0;
            for (int y = -1; y <= 1; y++)
            {
                for (int x = -1; x <= 1; x++)
                {
                    float v = depth_history.read(uint2(clamp(at + int2(x, y), int2(0), params.size - int2(1))), 0).x;
                    if (v > 0.0)
                    {
                        _557 = fast::min(near, v);
                    }
                    else
                    {
                        _557 = near;
                    }
                    near = _557;
                }
            }
            if (near > 9999999980506447872.0)
            {
                break;
            }
            dh = near;
        }
        float3 param_3 = view;
        float param_4 = dh;
        bool _582 = prev_screen(param_3, param_4, param_5, params, layer);
        prev_uv = param_5;
        on = _582;
    }
    if (!on)
    {
        return false;
    }
    r_depth = depth_history.read(uint2(clamp(int2(prev_uv * float2(params.size)), int2(0), params.size - int2(1))), 0).x;
    if (r_depth < 0.0)
    {
        return false;
    }
    float2 param_6 = prev_uv;
    r_color = sample_history(param_6, history, historySmplr, params);
    float4 _617 = r_color;
    float3 _619 = _617.xyz * params.history_scale;
    r_color.x = _619.x;
    r_color.y = _619.y;
    r_color.z = _619.z;
    return true;
}

static inline __attribute__((always_inline))
float4 clamp_history(thread const int2& px, thread const float4& p_prev, constant Params& params, constant Layer& layer, texture2d<float> new_samples, sampler new_samplesSmplr)
{
    float2 g = (float2(px) - float2(params.offset)) / layer.misc.xw;
    int2 c0 = int2(floor(g));
    float2 f = g - float2(c0);
    int reach = (layer.misc.w < layer.misc.x) ? 2 : 1;
    int rows = (2 * reach) + 2;
    bool settled = layer.misc.y > 0.5;
    spvUnsafeArray<float4, 24> s;
    for (int y = 0; y < rows; y++)
    {
        for (int x = 0; x < 4; x++)
        {
            float4 v = new_samples.read(uint2(clamp(c0 + int2(x - 1, y - reach), int2(0), params.low_size - int2(1))), 0);
            bool _707;
            if (settled)
            {
                _707 = v.w < (-0.5);
            }
            else
            {
                _707 = settled;
            }
            if (_707)
            {
                return p_prev;
            }
            s[(y * 4) + x] = v;
        }
    }
    float4 lo = float4(0.0);
    float4 hi = float4(0.0);
    float _804;
    float _816;
    for (int cy = 0; cy < 2; cy++)
    {
        for (int cx = 0; cx < 2; cx++)
        {
            float4 l = float4(100000002004087734272.0);
            float4 h = float4(-100000002004087734272.0);
            for (int y_1 = 0; y_1 < (rows - 1); y_1++)
            {
                for (int x_1 = 0; x_1 < 3; x_1++)
                {
                    float4 v_1 = s[(((cy + y_1) * 4) + cx) + x_1];
                    l = fast::min(l, v_1);
                    h = fast::max(h, v_1);
                }
            }
            if (layer.misc.z > 0.5)
            {
                float4 e = (h - l) * 0.5;
                l -= e;
                h += e;
            }
            if (cx == 0)
            {
                _804 = 1.0 - f.x;
            }
            else
            {
                _804 = f.x;
            }
            if (cy == 0)
            {
                _816 = 1.0 - f.y;
            }
            else
            {
                _816 = f.y;
            }
            float w = _804 * _816;
            lo += (l * w);
            hi += (h * w);
        }
    }
    return fast::clamp(p_prev, lo, hi);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 px = int2(gl_GlobalInvocationID.xy);
    if (any(px >= params.size))
    {
        return;
    }
    if (params.resample > 0.5)
    {
        float2 param = ((float2(px) + float2(0.5)) / float2(params.size)) + params.jitter_uv;
        spvDescriptorSet0.dest.write(sample_history(param, spvDescriptorSet0.history, spvDescriptorSet0.historySmplr, params), uint2(px));
        return;
    }
    int2 block = int2((*spvDescriptorSet0.layer).misc.xw + float2(0.5));
    int2 q = px / block;
    int2 o = spvSMod(px, block);
    int2 param_1 = px;
    float4 param_2;
    float param_3;
    float2 param_4;
    bool _914 = reproject(param_1, param_2, param_3, param_4, spvDescriptorSet0.history, spvDescriptorSet0.historySmplr, params, (*spvDescriptorSet0.layer), spvDescriptorSet0.depth_history, spvDescriptorSet0.depth_historySmplr);
    float4 prev = param_2;
    float prev_depth = param_3;
    float2 prev_uv = param_4;
    bool seen = _914;
    if (params.low_size.x == 0)
    {
        if (!seen)
        {
            prev = spvDescriptorSet0.history.sample(spvDescriptorSet0.historySmplr, prev_uv, level(0.0));
            float4 _933 = prev;
            float3 _935 = _933.xyz * params.history_scale;
            prev.x = _935.x;
            prev.y = _935.y;
            prev.z = _935.z;
            prev_depth = -1.0;
        }
        spvDescriptorSet0.dest.write(prev, uint2(px));
        spvDescriptorSet0.depth_dest.write(float4(prev_depth), uint2(px));
        return;
    }
    if (seen)
    {
        int2 param_5 = px;
        float4 param_6 = prev;
        prev = clamp_history(param_5, param_6, params, (*spvDescriptorSet0.layer), spvDescriptorSet0.new_samples, spvDescriptorSet0.new_samplesSmplr);
    }
    bool settled = (*spvDescriptorSet0.layer).misc.y > 0.5;
    bool _969 = all(o == params.offset);
    bool _977;
    if (_969)
    {
        _977 = all(q < params.low_size);
    }
    else
    {
        _977 = _969;
    }
    bool _992;
    if (_977)
    {
        bool _981 = !settled;
        bool _991;
        if (!_981)
        {
            _991 = spvDescriptorSet0.new_samples.read(uint2(q), 0).w > (-0.5);
        }
        else
        {
            _991 = _981;
        }
        _992 = _991;
    }
    else
    {
        _992 = _977;
    }
    if (_992)
    {
        float4 fresh = spvDescriptorSet0.new_samples.read(uint2(q), 0);
        float w = 1.0 / float(min(max(params.drawn, 1u), 12u));
        float4 _1012;
        if (seen)
        {
            _1012 = mix(prev, fresh, float4(w));
        }
        else
        {
            _1012 = fresh;
        }
        spvDescriptorSet0.dest.write(_1012, uint2(px));
        float fd = spvDescriptorSet0.new_depth.read(uint2(q), 0).x;
        float _1039;
        if (((fd > 0.0) && seen) && (prev_depth > 0.0))
        {
            _1039 = mix(prev_depth, fd, w);
        }
        else
        {
            _1039 = fd;
        }
        spvDescriptorSet0.depth_dest.write(float4(_1039), uint2(px));
        return;
    }
    if (seen)
    {
        spvDescriptorSet0.dest.write(prev, uint2(px));
        spvDescriptorSet0.depth_dest.write(float4(prev_depth), uint2(px));
        return;
    }
    float2 g = (float2(px) - float2(params.offset)) / float2(block);
    spvDescriptorSet0.depth_dest.write(float4(spvDescriptorSet0.new_depth.read(uint2(clamp(int2(round(g)), int2(0), params.low_size - int2(1))), 0).x), uint2(px));
    float2 low_uv = (((float2(px) - float2(params.offset)) / float2(block)) + float2(0.5)) / float2(params.low_size);
    bool gaps = false;
    if (settled)
    {
        int2 c = int2(floor((low_uv * float2(params.low_size)) - float2(0.5)));
        for (int i = 0; i < 4; i++)
        {
            bool _1146;
            if (!gaps)
            {
                _1146 = spvDescriptorSet0.new_samples.read(uint2(clamp(c + int2(i & 1, i >> 1), int2(0), params.low_size - int2(1))), 0).w < (-0.5);
            }
            else
            {
                _1146 = gaps;
            }
            gaps = _1146;
        }
    }
    if (gaps)
    {
        float2 g_1 = (low_uv * float2(params.low_size)) - float2(0.5);
        int2 c0 = int2(floor(g_1));
        float2 f = g_1 - float2(c0);
        float4 sum = float4(0.0);
        float wsum = 0.0;
        float _1204;
        float _1216;
        for (int y = 0; y < 2; y++)
        {
            for (int x = 0; x < 2; x++)
            {
                float4 v = spvDescriptorSet0.new_samples.read(uint2(clamp(c0 + int2(x, y), int2(0), params.low_size - int2(1))), 0);
                if (x == 0)
                {
                    _1204 = 1.0 - f.x;
                }
                else
                {
                    _1204 = f.x;
                }
                if (y == 0)
                {
                    _1216 = 1.0 - f.y;
                }
                else
                {
                    _1216 = f.y;
                }
                float w_1 = (_1204 * _1216) + 9.9999997473787516355514526367188e-05;
                if (v.w > (-0.5))
                {
                    sum += (v * w_1);
                    wsum += w_1;
                }
            }
        }
        if (wsum <= 0.0)
        {
            sum = spvDescriptorSet0.history.sample(spvDescriptorSet0.historySmplr, prev_uv, level(0.0));
            float4 _1255 = sum;
            float3 _1257 = _1255.xyz * params.history_scale;
            sum.x = _1257.x;
            sum.y = _1257.y;
            sum.z = _1257.z;
            wsum = 1.0;
            spvDescriptorSet0.depth_dest.write(float4(-1.0), uint2(px));
        }
        spvDescriptorSet0.dest.write(sum / float4(wsum), uint2(px));
        return;
    }
    spvDescriptorSet0.dest.write(spvDescriptorSet0.new_samples.sample(spvDescriptorSet0.new_samplesSmplr, low_uv, level(0.0)), uint2(px));
}

