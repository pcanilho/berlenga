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
    packed_float3 grid_size;
    uint max_cascades;
    uint probe_axis_size;
    uint cascade;
    uint history_index;
    uint history_size;
    uint ray_count;
    float ray_bias;
    int2 image_size;
    packed_int3 world_offset;
    uint sky_flags;
    packed_int3 scroll;
    float sky_energy;
    packed_float3 sky_color_or_orientation;
    float y_mult;
    float2 sky_irradiance_border_size;
    uint store_ambient_texture;
    uint pad;
};

struct CascadeData
{
    packed_float3 offset;
    float to_cell;
    packed_int3 probe_world_offset;
    uint pad;
    float4 pad2;
};

struct Cascades
{
    CascadeData data[8];
};

struct SH
{
    spvUnsafeArray<float, 48> c;
};

struct spvDescriptorSetBuffer0
{
    array<texture3d<float>, 8> sdf_cascades [[id(0)]];
    array<texture3d<float>, 8> light_cascades [[id(8)]];
    array<texture3d<float>, 8> aniso0_cascades [[id(16)]];
    array<texture3d<float>, 8> aniso1_cascades [[id(24)]];
    sampler linear_sampler [[id(32)]];
    constant Cascades* cascades [[id(33)]];
    texture2d_array<uint, access::write> lightprobe_texture_data [[id(34)]];
    texture2d_array<int> lightprobe_history_texture [[id(35)]];
    texture2d<int> lightprobe_average_texture [[id(36)]];
    texture2d_array<int> lightprobe_history_scroll_texture [[id(37)]];
    texture2d<int> lightprobe_average_scroll_texture [[id(38)]];
    texture2d<int> lightprobe_average_parent_texture [[id(39)]];
    texture2d_array<float, access::write> lightprobe_ambient_texture [[id(40)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> sky_irradiance [[id(0)]];
    sampler linear_sampler_mipmaps [[id(1)]];
};

constant spvUnsafeArray<float, 16> _436 = spvUnsafeArray<float, 16>({ 1.0, 0.666666686534881591796875, 0.666666686534881591796875, 0.666666686534881591796875, 0.25, 0.25, 0.25, 0.25, 0.25, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 });
constant spvUnsafeArray<int3, 4> _473 = spvUnsafeArray<int3, 4>({ int3(-2), int3(-2), int3(-2), int3(-2) });

static inline __attribute__((always_inline))
float3 octahedron_encode(thread float2& f)
{
    f = (f * 2.0) - float2(1.0);
    float3 n = float3(f.x, f.y, (1.0 - abs(f.x)) - abs(f.y));
    float t = fast::clamp(-n.z, 0.0, 1.0);
    float _54;
    if (n.x >= 0.0)
    {
        _54 = -t;
    }
    else
    {
        _54 = t;
    }
    n.x += _54;
    float _69;
    if (n.y >= 0.0)
    {
        _69 = -t;
    }
    else
    {
        _69 = t;
    }
    n.y += _69;
    return fast::normalize(n);
}

static inline __attribute__((always_inline))
uint rgbe_encode(thread const float3& color)
{
    float cRed = fast::clamp(color.x, 0.0, 65408.0);
    float cGreen = fast::clamp(color.y, 0.0, 65408.0);
    float cBlue = fast::clamp(color.z, 0.0, 65408.0);
    float cMax = fast::max(cRed, fast::max(cGreen, cBlue));
    float expp = (fast::max(-16.0, floor(log(cMax) / 0.693147182464599609375)) + 1.0) + 15.0;
    float sMax = floor((cMax / powr(2.0, (expp - 15.0) - 9.0)) + 0.5);
    float exps = expp + 1.0;
    if ((0.0 <= sMax) && (sMax < 512.0))
    {
        exps = expp;
    }
    float sRed = floor((cRed / powr(2.0, (exps - 15.0) - 9.0)) + 0.5);
    float sGreen = floor((cGreen / powr(2.0, (exps - 15.0) - 9.0)) + 0.5);
    float sBlue = floor((cBlue / powr(2.0, (exps - 15.0) - 9.0)) + 0.5);
    return (((uint(sRed) & 511u) | ((uint(sGreen) & 511u) << uint(9))) | ((uint(sBlue) & 511u) << uint(18))) | ((uint(exps) & 31u) << uint(27));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint3 gl_LocalInvocationID [[thread_position_in_threadgroup]])
{
    threadgroup spvUnsafeArray<SH, 64> sh_accum;
    int2 pos = int2(gl_GlobalInvocationID.xy);
    if (any(pos >= params.image_size))
    {
        return;
    }
    uint probe_index = gl_LocalInvocationID.x + (gl_LocalInvocationID.y * 8u);
    int2 sh_pos = (pos / int2(6)) * int2(1, 16);
    int2 oct_pos = ((pos / int2(6)) * int2(8)) + int2(1);
    int2 local_pos = spvSMod(pos, int2(6));
    float2 param = float2(local_pos) / float2(6.0);
    float3 _255 = octahedron_encode(param);
    float3 normal = _255;
    float3 normal2 = normal * normal;
    spvUnsafeArray<float, 16> _381 = spvUnsafeArray<float, 16>({ 0.2820949852466583251953125, 0.48860299587249755859375 * normal.y, 0.48860299587249755859375 * normal.z, 0.48860299587249755859375 * normal.x, (1.09254801273345947265625 * normal.x) * normal.y, (1.09254801273345947265625 * normal.y) * normal.z, 0.3153919875621795654296875 * ((3.0 * normal2.z) - 1.0), (1.09254801273345947265625 * normal.x) * normal.z, 0.546274006366729736328125 * (normal2.x - normal2.y), (0.590043008327484130859375 * normal.y) * ((3.0 * normal2.x) - normal2.y), ((2.8906109333038330078125 * normal.y) * normal.x) * normal.z, (0.646359980106353759765625 * normal.y) * ((-1.0) + (5.0 * normal2.z)), 0.3731760084629058837890625 * (((5.0 * normal2.z) * normal.z) - (3.0 * normal.z)), (0.4570449888706207275390625 * normal.x) * ((-1.0) + (5.0 * normal2.z)), (1.44530498981475830078125 * (normal2.x - normal2.y)) * normal.z, (0.590043008327484130859375 * normal.x) * (normal2.x - (3.0 * normal2.y)) });
    spvUnsafeArray<float, 16> c = _381;
    float3 irradiance = float3(0.0);
    float3 radiance = float3(0.0);
    for (uint i = 0u; i < 16u; i++)
    {
        int2 average_pos = sh_pos + int2(0, int(i));
        int4 average = spvDescriptorSet0.lightprobe_average_texture.read(uint2(average_pos));
        float4 sh = (float4(average) / float4(float(params.history_size))) / float4(1024.0);
        float3 m = (sh.xyz * c[i]) * 4.0;
        irradiance += (m * _436[i]);
        radiance += m;
    }
    float3 param_1 = irradiance;
    uint irradiance_rgbe = rgbe_encode(param_1);
    float3 param_2 = radiance;
    uint radiance_rgbe = rgbe_encode(param_2);
    int3 texture_pos = int3(oct_pos, int(params.cascade));
    spvUnsafeArray<int3, 4> copy_to = spvUnsafeArray<int3, 4>({ int3(-2), int3(-2), int3(-2), int3(-2) });
    copy_to[0] = texture_pos + int3(local_pos, 0);
    if (all(local_pos == int2(0)))
    {
        copy_to[1] = texture_pos + int3(5, -1, 0);
        copy_to[2] = texture_pos + int3(-1, 5, 0);
        copy_to[3] = texture_pos + int3(6, 6, 0);
    }
    else
    {
        if (all(local_pos == int2(5, 0)))
        {
            copy_to[1] = texture_pos + int3(0, -1, 0);
            copy_to[2] = texture_pos + int3(6, 5, 0);
            copy_to[3] = texture_pos + int3(-1, 6, 0);
        }
        else
        {
            if (all(local_pos == int2(0, 5)))
            {
                copy_to[1] = texture_pos + int3(-1, 0, 0);
                copy_to[2] = texture_pos + int3(5, 6, 0);
                copy_to[3] = texture_pos + int3(6, -1, 0);
            }
            else
            {
                if (all(local_pos == int2(5)))
                {
                    copy_to[1] = texture_pos + int3(0, 6, 0);
                    copy_to[2] = texture_pos + int3(6, 0, 0);
                    copy_to[3] = texture_pos + int3(-1, -1, 0);
                }
                else
                {
                    if (local_pos.y == 0)
                    {
                        copy_to[1] = texture_pos + int3((6 - local_pos.x) - 1, local_pos.y - 1, 0);
                    }
                    else
                    {
                        if (local_pos.x == 0)
                        {
                            copy_to[1] = texture_pos + int3(local_pos.x - 1, (6 - local_pos.y) - 1, 0);
                        }
                        else
                        {
                            if (local_pos.y == 5)
                            {
                                copy_to[1] = texture_pos + int3((6 - local_pos.x) - 1, local_pos.y + 1, 0);
                            }
                            else
                            {
                                if (local_pos.x == 5)
                                {
                                    copy_to[1] = texture_pos + int3(local_pos.x + 1, (6 - local_pos.y) - 1, 0);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    for (int i_1 = 0; i_1 < 4; i_1++)
    {
        if (all(copy_to[i_1] == int3(-2)))
        {
            continue;
        }
        spvDescriptorSet0.lightprobe_texture_data.write(uint4(irradiance_rgbe), uint2(copy_to[i_1].xy), uint(copy_to[i_1].z));
        int3 _663 = copy_to[i_1] + int3(0, 0, int(params.max_cascades));
        spvDescriptorSet0.lightprobe_texture_data.write(uint4(radiance_rgbe), uint2(_663.xy), uint(_663.z));
    }
}

