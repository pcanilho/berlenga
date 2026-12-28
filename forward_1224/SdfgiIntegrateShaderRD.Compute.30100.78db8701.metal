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

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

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
    texture2d_array<uint> lightprobe_texture_data [[id(34)]];
    texture2d_array<int, access::read_write> lightprobe_history_texture [[id(35)]];
    texture2d<int, access::read_write> lightprobe_average_texture [[id(36)]];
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

static inline __attribute__((always_inline))
uint3 hash3(thread uint3& x)
{
    x = ((x >> uint3(int3(16))) ^ x) * uint3(73244475u);
    x = ((x >> uint3(int3(16))) ^ x) * uint3(73244475u);
    x = (x >> uint3(int3(16))) ^ x;
    return x;
}

static inline __attribute__((always_inline))
float hashf3(thread const float3& co)
{
    return fract(sin(dot(co, float3(12.98980045318603515625, 78.233001708984375, 137.1345062255859375))) * 43758.546875);
}

static inline __attribute__((always_inline))
float3 vogel_hemisphere(thread const uint& p_index, thread const uint& p_count, thread const float& p_offset)
{
    float r = sqrt(float(p_index) + 0.5) / sqrt(float(p_count));
    float theta = (float(p_index) * 2.3999631404876708984375) + p_offset;
    float y = cos((r * 3.1415927410125732421875) * 0.5);
    float l = sin((r * 3.1415927410125732421875) * 0.5);
    return float3(l * cos(theta), l * sin(theta), y * ((float(p_index & 1u) * 2.0) - 1.0));
}

static inline __attribute__((always_inline))
float2 oct_wrap(thread const float2& v)
{
    float2 signVal;
    signVal.x = (v.x >= 0.0) ? 1.0 : (-1.0);
    signVal.y = (v.y >= 0.0) ? 1.0 : (-1.0);
    return (float2(1.0) - abs(v.yx)) * signVal;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct(thread float3& n)
{
    n /= float3((abs(n.x) + abs(n.y)) + abs(n.z));
    float2 _87;
    if (n.z >= 0.0)
    {
        _87 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _87 = oct_wrap(param);
    }
    n.x = _87.x;
    n.y = _87.y;
    float3 _102 = n;
    float2 _107 = (_102.xy * 0.5) + float2(0.5);
    n.x = _107.x;
    n.y = _107.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _119 = vec3_to_oct(param);
    float2 uv = _119;
    return (uv * border_size.y) + float2(border_size.x);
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
    float probe_cell_size = (params.grid_size[0u] / float(params.probe_axis_size - 1u)) / (*spvDescriptorSet0.cascades).data[params.cascade].to_cell;
    int3 probe_cell;
    probe_cell.x = spvSMod(pos.x, int(params.probe_axis_size));
    probe_cell.y = pos.y;
    probe_cell.z = pos.x / int(params.probe_axis_size);
    float3 probe_pos = float3((*spvDescriptorSet0.cascades).data[params.cascade].offset) + (float3(probe_cell) * probe_cell_size);
    float3 pos_to_uvw = float3(1.0) / float3(params.grid_size);
    for (uint i = 0u; i < 48u; i++)
    {
        sh_accum[probe_index].c[i] = 0.0;
    }
    uint3 param = uint3(int3(params.world_offset) + probe_cell);
    uint3 _340 = hash3(param);
    uint3 h3 = _340;
    float3 param_1 = float3(h3 & uint3(1048575u));
    float offset = hashf3(param_1);
    uint ray_offset = params.history_index;
    uint ray_mult = params.history_size;
    uint ray_total = ray_mult * params.ray_count;
    float3 uvw;
    uint hit_cascade;
    float4 light;
    for (uint i_1 = 0u; i_1 < params.ray_count; i_1++)
    {
        uint param_2 = ray_offset + (i_1 * ray_mult);
        uint param_3 = ray_total;
        float param_4 = offset;
        float3 ray_dir = vogel_hemisphere(param_2, param_3, param_4);
        ray_dir.y *= params.y_mult;
        ray_dir = fast::normalize(ray_dir);
        float3 ray_pos = probe_pos;
        float3 inv_dir = float3(1.0) / ray_dir;
        bool hit = false;
        float bias0 = params.ray_bias;
        float3 abs_ray_dir = abs(ray_dir);
        ray_pos += ((((ray_dir * 1.0) / float3(fast::max(abs_ray_dir.x, fast::max(abs_ray_dir.y, abs_ray_dir.z)))) * bias0) / float3((*spvDescriptorSet0.cascades).data[params.cascade].to_cell));
        for (uint j = params.cascade; j < params.max_cascades; j++)
        {
            float3 pos_1 = ray_pos - float3((*spvDescriptorSet0.cascades).data[j].offset);
            pos_1 *= (*spvDescriptorSet0.cascades).data[j].to_cell;
            bool _459 = any(pos_1 < float3(0.0));
            bool _468;
            if (!_459)
            {
                _468 = any(pos_1 >= float3(params.grid_size));
            }
            else
            {
                _468 = _459;
            }
            if (_468)
            {
                continue;
            }
            float3 t0 = (-pos_1) * inv_dir;
            float3 t1 = (float3(params.grid_size) - pos_1) * inv_dir;
            float3 tmax = fast::max(t0, t1);
            float max_advance = fast::min(tmax.x, fast::min(tmax.y, tmax.z));
            float advance = 0.0;
            while (advance < max_advance)
            {
                uvw = (pos_1 + (ray_dir * advance)) * pos_to_uvw;
                float _distance = (spvDescriptorSet0.sdf_cascades[j].sample(spvDescriptorSet0.linear_sampler, uvw, level(0.0)).x * 255.0) - 1.0;
                if (_distance < 0.0500000007450580596923828125)
                {
                    hit = true;
                    break;
                }
                advance += _distance;
            }
            if (hit)
            {
                hit_cascade = j;
                break;
            }
            pos_1 += (ray_dir * max_advance);
            pos_1 /= float3((*spvDescriptorSet0.cascades).data[j].to_cell);
            pos_1 += float3((*spvDescriptorSet0.cascades).data[j].offset);
            ray_pos = pos_1;
        }
        if (hit)
        {
            for (uint j_1 = params.cascade; j_1 < params.max_cascades; j_1++)
            {
                if (j_1 == hit_cascade)
                {
                    float3 hit_normal = fast::normalize(float3(spvDescriptorSet0.sdf_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, (uvw + float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x - spvDescriptorSet0.sdf_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, (uvw - float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x, spvDescriptorSet0.sdf_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, (uvw + float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x - spvDescriptorSet0.sdf_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, (uvw - float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x, spvDescriptorSet0.sdf_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, (uvw + float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x - spvDescriptorSet0.sdf_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, (uvw - float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                    float3 hit_light = spvDescriptorSet0.light_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, uvw, level(0.0)).xyz;
                    float4 aniso0 = spvDescriptorSet0.aniso0_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, uvw, level(0.0));
                    float3 hit_aniso0 = aniso0.xyz;
                    float3 hit_aniso1 = float3(aniso0.w, spvDescriptorSet0.aniso1_cascades[hit_cascade].sample(spvDescriptorSet0.linear_sampler, uvw, level(0.0)).xy);
                    float3 _708 = hit_light * (dot(fast::max(float3(0.0), hit_normal * hit_aniso0), float3(1.0)) + dot(fast::max(float3(0.0), (-hit_normal) * hit_aniso1), float3(1.0)));
                    light.x = _708.x;
                    light.y = _708.y;
                    light.z = _708.z;
                    light.w = 1.0;
                }
            }
        }
        else
        {
            if ((params.sky_flags & 2u) != 0u)
            {
                float sky_sign = ((params.sky_flags & 4u) != 0u) ? 1.0 : (-1.0);
                float4 sky_quat = float4(params.sky_color_or_orientation[0], params.sky_color_or_orientation[1], params.sky_color_or_orientation[2], sky_sign * sqrt(1.0 - dot(float3(params.sky_color_or_orientation), float3(params.sky_color_or_orientation))));
                float3 sky_dir = cross(sky_quat.xyz, ray_dir);
                sky_dir = ray_dir + (((sky_dir * sky_quat.w) + cross(sky_quat.xyz, sky_dir)) * 2.0);
                float3 param_5 = sky_dir;
                float2 param_6 = params.sky_irradiance_border_size;
                float3 _784 = spvDescriptorSet1.sky_irradiance.sample(spvDescriptorSet1.linear_sampler_mipmaps, vec3_to_oct_with_border(param_5, param_6), level(2.0)).xyz;
                light.x = _784.x;
                light.y = _784.y;
                light.z = _784.z;
                float4 _794 = light;
                float3 _796 = _794.xyz * params.sky_energy;
                light.x = _796.x;
                light.y = _796.y;
                light.z = _796.z;
                light.w = 0.0;
            }
            else
            {
                if ((params.sky_flags & 1u) != 0u)
                {
                    light.x = params.sky_color_or_orientation[0];
                    light.y = params.sky_color_or_orientation[1];
                    light.z = params.sky_color_or_orientation[2];
                    float4 _821 = light;
                    float3 _823 = _821.xyz * params.sky_energy;
                    light.x = _823.x;
                    light.y = _823.y;
                    light.z = _823.z;
                    light.w = 0.0;
                }
                else
                {
                    light = float4(0.0);
                }
            }
        }
        float3 ray_dir2 = ray_dir * ray_dir;
        float3 l = light.xyz * 0.2820949852466583251953125;
        sh_accum[probe_index].c[0] += l.x;
        sh_accum[probe_index].c[1] += l.y;
        sh_accum[probe_index].c[2] += l.z;
        float3 l_1 = light.xyz * (0.48860299587249755859375 * ray_dir.y);
        sh_accum[probe_index].c[3] += l_1.x;
        sh_accum[probe_index].c[4] += l_1.y;
        sh_accum[probe_index].c[5] += l_1.z;
        float3 l_2 = light.xyz * (0.48860299587249755859375 * ray_dir.z);
        sh_accum[probe_index].c[6] += l_2.x;
        sh_accum[probe_index].c[7] += l_2.y;
        sh_accum[probe_index].c[8] += l_2.z;
        float3 l_3 = light.xyz * (0.48860299587249755859375 * ray_dir.x);
        sh_accum[probe_index].c[9] += l_3.x;
        sh_accum[probe_index].c[10] += l_3.y;
        sh_accum[probe_index].c[11] += l_3.z;
        float3 l_4 = light.xyz * ((1.09254801273345947265625 * ray_dir.x) * ray_dir.y);
        sh_accum[probe_index].c[12] += l_4.x;
        sh_accum[probe_index].c[13] += l_4.y;
        sh_accum[probe_index].c[14] += l_4.z;
        float3 l_5 = light.xyz * ((1.09254801273345947265625 * ray_dir.y) * ray_dir.z);
        sh_accum[probe_index].c[15] += l_5.x;
        sh_accum[probe_index].c[16] += l_5.y;
        sh_accum[probe_index].c[17] += l_5.z;
        float3 l_6 = light.xyz * (0.3153919875621795654296875 * ((3.0 * ray_dir2.z) - 1.0));
        sh_accum[probe_index].c[18] += l_6.x;
        sh_accum[probe_index].c[19] += l_6.y;
        sh_accum[probe_index].c[20] += l_6.z;
        float3 l_7 = light.xyz * ((1.09254801273345947265625 * ray_dir.x) * ray_dir.z);
        sh_accum[probe_index].c[21] += l_7.x;
        sh_accum[probe_index].c[22] += l_7.y;
        sh_accum[probe_index].c[23] += l_7.z;
        float3 l_8 = light.xyz * (0.546274006366729736328125 * (ray_dir2.x - ray_dir2.y));
        sh_accum[probe_index].c[24] += l_8.x;
        sh_accum[probe_index].c[25] += l_8.y;
        sh_accum[probe_index].c[26] += l_8.z;
        float3 l_9 = light.xyz * ((0.590043008327484130859375 * ray_dir.y) * ((3.0 * ray_dir2.x) - ray_dir2.y));
        sh_accum[probe_index].c[27] += l_9.x;
        sh_accum[probe_index].c[28] += l_9.y;
        sh_accum[probe_index].c[29] += l_9.z;
        float3 l_10 = light.xyz * (((2.8906109333038330078125 * ray_dir.y) * ray_dir.x) * ray_dir.z);
        sh_accum[probe_index].c[30] += l_10.x;
        sh_accum[probe_index].c[31] += l_10.y;
        sh_accum[probe_index].c[32] += l_10.z;
        float3 l_11 = light.xyz * ((0.646359980106353759765625 * ray_dir.y) * ((-1.0) + (5.0 * ray_dir2.z)));
        sh_accum[probe_index].c[33] += l_11.x;
        sh_accum[probe_index].c[34] += l_11.y;
        sh_accum[probe_index].c[35] += l_11.z;
        float3 l_12 = light.xyz * (0.3731760084629058837890625 * (((5.0 * ray_dir2.z) * ray_dir.z) - (3.0 * ray_dir.z)));
        sh_accum[probe_index].c[36] += l_12.x;
        sh_accum[probe_index].c[37] += l_12.y;
        sh_accum[probe_index].c[38] += l_12.z;
        float3 l_13 = light.xyz * ((0.4570449888706207275390625 * ray_dir.x) * ((-1.0) + (5.0 * ray_dir2.z)));
        sh_accum[probe_index].c[39] += l_13.x;
        sh_accum[probe_index].c[40] += l_13.y;
        sh_accum[probe_index].c[41] += l_13.z;
        float3 l_14 = light.xyz * ((1.44530498981475830078125 * (ray_dir2.x - ray_dir2.y)) * ray_dir.z);
        sh_accum[probe_index].c[42] += l_14.x;
        sh_accum[probe_index].c[43] += l_14.y;
        sh_accum[probe_index].c[44] += l_14.z;
        float3 l_15 = light.xyz * ((0.590043008327484130859375 * ray_dir.x) * (ray_dir2.x - (3.0 * ray_dir2.y)));
        sh_accum[probe_index].c[45] += l_15.x;
        sh_accum[probe_index].c[46] += l_15.y;
        sh_accum[probe_index].c[47] += l_15.z;
    }
    for (uint i_2 = 0u; i_2 < 16u; i_2++)
    {
        int3 prev_pos = int3(pos.x, int(uint(pos.y * 16) + i_2), int(params.history_index));
        int2 average_pos = prev_pos.xy;
        float4 value = (float4(sh_accum[probe_index].c[(i_2 * 3u) + 0u], sh_accum[probe_index].c[(i_2 * 3u) + 1u], sh_accum[probe_index].c[(i_2 * 3u) + 2u], 1.0) * 4.0) / float4(float(params.ray_count));
        int4 ivalue = clamp(int4(value * 1024.0), int4(-32768), int4(32767));
        spvImageFence(spvDescriptorSet0.lightprobe_history_texture);
        int4 prev_value = spvDescriptorSet0.lightprobe_history_texture.read(uint2(prev_pos.xy), uint(prev_pos.z));
        spvImageFence(spvDescriptorSet0.lightprobe_average_texture);
        int4 average = spvDescriptorSet0.lightprobe_average_texture.read(uint2(average_pos));
        average -= prev_value;
        average += ivalue;
        spvDescriptorSet0.lightprobe_history_texture.write(ivalue, uint2(prev_pos.xy), uint(prev_pos.z));
        spvDescriptorSet0.lightprobe_average_texture.write(average, uint2(average_pos));
        if ((params.store_ambient_texture != 0u) && (i_2 == 0u))
        {
            int3 ambient_pos = int3(pos, int(params.cascade));
            float4 ambient_light = (float4(average) / float4(float(params.history_size))) / float4(1024.0);
            ambient_light *= 0.88621997833251953125;
            spvDescriptorSet0.lightprobe_ambient_texture.write(ambient_light, uint2(ambient_pos.xy), uint(ambient_pos.z));
        }
    }
}

