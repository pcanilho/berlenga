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
    uint sample_count;
    float roughness;
    uint source_size;
    uint dest_size;
    float2 border_size;
    uint use_direct_write;
    uint pad;
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_oct [[id(0)]];
    sampler source_octSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float, access::write> dest_octmap [[id(0)]];
};

static inline __attribute__((always_inline))
float radicalInverse_VdC(thread uint& bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 1431655765u) << 1u) | ((bits & 2863311530u) >> 1u);
    bits = ((bits & 858993459u) << 2u) | ((bits & 3435973836u) >> 2u);
    bits = ((bits & 252645135u) << 4u) | ((bits & 4042322160u) >> 4u);
    bits = ((bits & 16711935u) << 8u) | ((bits & 4278255360u) >> 8u);
    return float(bits) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float2 Hammersley(thread const uint& i, thread const uint& N)
{
    uint param = i;
    float _361 = radicalInverse_VdC(param);
    return float2(float(i) / float(N), _361);
}

static inline __attribute__((always_inline))
float3 ImportanceSampleGGX(thread const float2& xi, thread const float& roughness4)
{
    float Phi = 6.283185482025146484375 * xi.x;
    float CosTheta = sqrt((1.0 - xi.y) / (1.0 + ((roughness4 - 1.0) * xi.y)));
    float SinTheta = sqrt(1.0 - (CosTheta * CosTheta));
    float3 H;
    H.x = SinTheta * cos(Phi);
    H.y = SinTheta * sin(Phi);
    H.z = CosTheta;
    return H;
}

static inline __attribute__((always_inline))
float DistributionGGX(thread const float& NdotH, thread const float& roughness4)
{
    float NdotH2 = NdotH * NdotH;
    float denom = (NdotH2 * (roughness4 - 1.0)) + 1.0;
    denom = (3.1415927410125732421875 * denom) * denom;
    return roughness4 / denom;
}

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _83 = v;
    float3 _88 = v;
    float2 _90 = _88.xy + ((-sign(_83.xy)) * t);
    v.x = _90.x;
    v.y = _90.y;
    return fast::normalize(v);
}

static inline __attribute__((always_inline))
float3 oct_to_vec3_with_border(thread float2& uv, thread const float& border_size)
{
    uv = (uv - float2(0.5)) * (2.0 / border_size);
    float2 mask = step(float2(1.0), abs(uv));
    uv = (fast::clamp(uv, float2(-1.0), float2(1.0)) * 2.0) - uv;
    uv = mix(uv, -uv, mask.yx);
    float2 param = uv;
    return oct_to_vec3(param);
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
    float2 _169;
    if (n.z >= 0.0)
    {
        _169 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _169 = oct_wrap(param);
    }
    n.x = _169.x;
    n.y = _169.y;
    float3 _184 = n;
    float2 _188 = (_184.xy * 0.5) + float2(0.5);
    n.x = _188.x;
    n.y = _188.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _200 = vec3_to_oct(param);
    float2 uv = _200;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
float3 float_color_dither(thread const float3& p_color, thread const float3& p_noise)
{
    float3 color = fast::min(float3(64000.0), fast::max(float3(0.0), p_color));
    float3 power = as_type<float3>(as_type<uint3>(fast::max(color, float3(6.103515625e-05))) & uint3(2139095040u));
    float3 step_size = power * float3(0.015625, 0.015625, 0.03125);
    return floor((color / step_size) + p_noise) * step_size;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]], uint gl_LocalInvocationIndex [[thread_index_in_threadgroup]])
{
    threadgroup spvUnsafeArray<float4, 256> samples;
    uint2 id = gl_GlobalInvocationID.xy;
    float2 inv_source_size = float2(1.0) / float2(float(params.source_size));
    float2 inv_dest_size = float2(1.0) / float2(float(params.dest_size));
    float2 uv = (float2(id) + float2(0.5)) * inv_dest_size;
    if (params.use_direct_write != 0u)
    {
        bool _410 = id.x < params.dest_size;
        bool _418;
        if (_410)
        {
            _418 = id.y < params.dest_size;
        }
        else
        {
            _418 = _410;
        }
        if (_418)
        {
            spvDescriptorSet1.dest_octmap.write(float4(spvDescriptorSet0.source_oct.sample(spvDescriptorSet0.source_octSmplr, uv, level(0.0)).xyz, 1.0), uint2(int2(id)));
        }
    }
    else
    {
        float solid_angle_texel = 12.56637096405029296875 / float(params.dest_size * params.dest_size);
        float roughness2 = params.roughness * params.roughness;
        float roughness4 = roughness2 * roughness2;
        uint scaled_samples = max(uint(float(params.sample_count * 4u) * params.roughness), 4u);
        uint samples_per_thread = max(1u, (scaled_samples / 64u));
        uint total_samples = samples_per_thread * 64u;
        for (uint local_sample = 0u; local_sample < samples_per_thread; local_sample++)
        {
            uint sample_idx = (local_sample * 64u) + gl_LocalInvocationIndex;
            uint param = sample_idx;
            uint param_1 = total_samples;
            float2 xi = Hammersley(param, param_1);
            float2 param_2 = xi;
            float param_3 = roughness4;
            float3 H_local = ImportanceSampleGGX(param_2, param_3);
            float NdotH = H_local.z;
            float3 L_local = (H_local * (2.0 * NdotH)) - float3(0.0, 0.0, 1.0);
            float ndotl = L_local.z;
            if (ndotl > 0.0)
            {
                float param_4 = NdotH;
                float param_5 = roughness4;
                float D = DistributionGGX(param_4, param_5);
                float pdf = ((D * NdotH) / (4.0 * NdotH)) + 9.9999997473787516355514526367188e-05;
                float solid_angle_sample = 1.0 / ((float(total_samples) * pdf) + 9.9999997473787516355514526367188e-05);
                float mipLevel = 0.5 * log2(solid_angle_sample / solid_angle_texel);
                samples[sample_idx] = float4(L_local, mipLevel);
            }
            else
            {
                samples[sample_idx] = float4(-1.0);
            }
        }
        threadgroup_barrier(mem_flags::mem_threadgroup);
        bool _580 = id.x < params.dest_size;
        bool _588;
        if (_580)
        {
            _588 = id.y < params.dest_size;
        }
        else
        {
            _588 = _580;
        }
        if (_588)
        {
            float2 param_6 = uv;
            float param_7 = params.border_size.y;
            float3 _598 = oct_to_vec3_with_border(param_6, param_7);
            float3 N = _598;
            float4 sum = float4(0.0);
            float3 UpVector = (abs(N.y) < 0.999989986419677734375) ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
            float3x3 T;
            T[0] = fast::normalize(cross(UpVector, N));
            T[1] = cross(N, T[0]);
            T[2] = N;
            for (uint i = 0u; i < total_samples; i++)
            {
                float4 s = samples[i];
                float ndotl_1 = s.z;
                if (ndotl_1 > 0.0)
                {
                    float3 L_world = T * s.xyz;
                    float3 param_8 = L_world;
                    float2 param_9 = params.border_size;
                    float2 sample_uv = vec3_to_oct_with_border(param_8, param_9);
                    float4 _667 = sum;
                    float3 _669 = _667.xyz + (spvDescriptorSet0.source_oct.sample(spvDescriptorSet0.source_octSmplr, sample_uv, level(s.w)).xyz * ndotl_1);
                    sum.x = _669.x;
                    sum.y = _669.y;
                    sum.z = _669.z;
                    sum.w += ndotl_1;
                }
            }
            float4 color = float4(sum.xyz / float3(sum.w), 1.0);
            float3 param_10 = color.xyz;
            float3 param_11 = float3(0.5);
            float3 _699 = float_color_dither(param_10, param_11);
            color.x = _699.x;
            color.y = _699.y;
            color.z = _699.z;
            spvDescriptorSet1.dest_octmap.write(color, uint2(int2(id)));
        }
    }
}

