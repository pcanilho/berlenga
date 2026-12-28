#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Params
{
    uint band_power;
    uint sections_in_band;
    uint band_mask;
    float section_arc;
    packed_float3 grid_size;
    uint cascade;
    uint pad;
    float y_mult;
    uint probe_debug_index;
    int probe_axis_size;
};

struct spvDescriptorSetBuffer0
{
    constant void* _m0_pad [[id(0)]];
    texture2d_array<float> lightprobe_texture [[id(1)]];
    sampler linear_sampler [[id(2)]];
};

struct main0_out
{
    float4 frag_color [[color(0)]];
};

struct main0_in
{
    float3 normal_interp [[user(locn0)]];
    uint probe_index [[user(locn1)]];
};

static inline __attribute__((always_inline))
float2 octahedron_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 octahedron_encode(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _65;
    if (n.z >= 0.0)
    {
        _65 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _65 = octahedron_wrap(param);
    }
    n.x = _65.x;
    n.y = _65.y;
    float3 _80 = n;
    float2 _85 = (_80.xy * 0.5) + float2(0.5);
    n.x = _85.x;
    n.y = _85.y;
    return n.xy;
}

fragment main0_out main0(main0_in in [[stage_in]], constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]])
{
    main0_out out = {};
    int3 tex_pos;
    tex_pos.x = spvSMod(int(in.probe_index), params.probe_axis_size);
    tex_pos.y = int(in.probe_index) / (params.probe_axis_size * params.probe_axis_size);
    tex_pos.x += (params.probe_axis_size * spvSMod(int(in.probe_index) / params.probe_axis_size, params.probe_axis_size));
    tex_pos.z = int(params.cascade);
    float3 param = in.normal_interp;
    float2 _147 = octahedron_encode(param);
    float3 tex_pos_ofs = float3(_147 * 6.0, 0.0);
    float3 tex_posf = float3(float2((tex_pos.xy * int2(8)) + int2(1)), float(tex_pos.z)) + tex_pos_ofs;
    float3 _183 = tex_posf;
    float2 _185 = _183.xy / float2(int2((params.probe_axis_size * params.probe_axis_size) * 8, params.probe_axis_size * 8));
    tex_posf.x = _185.x;
    tex_posf.y = _185.y;
    float4 indirect_light = spvDescriptorSet0.lightprobe_texture.sample(spvDescriptorSet0.linear_sampler, tex_posf.xy, uint(rint(tex_posf.z)), level(0.0));
    out.frag_color = indirect_light;
    return out;
}

