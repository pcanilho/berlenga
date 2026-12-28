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
    float2 border_size;
    float2 pad;
};

struct Data
{
    float4 coeffs[7][5][3][24];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_octmap [[id(0)]];
    sampler source_octmapSmplr [[id(1)]];
};

struct spvDescriptorSetBuffer1
{
    const device Data* __restrict data [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float, access::write> dest_octmap0 [[id(0)]];
    texture2d<float, access::write> dest_octmap1 [[id(1)]];
    texture2d<float, access::write> dest_octmap2 [[id(2)]];
    texture2d<float, access::write> dest_octmap3 [[id(3)]];
    texture2d<float, access::write> dest_octmap4 [[id(4)]];
    texture2d<float, access::write> dest_octmap5 [[id(5)]];
};

static inline __attribute__((always_inline))
float3 oct_to_vec3(thread const float2& e)
{
    float3 v = float3(e, (1.0 - abs(e.x)) - abs(e.y));
    float t = fast::max(-v.z, 0.0);
    float3 _64 = v;
    float3 _69 = v;
    float2 _71 = _69.xy + ((-sign(_64.xy)) * t);
    v.x = _71.x;
    v.y = _71.y;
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
    float2 _150;
    if (n.z >= 0.0)
    {
        _150 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _150 = oct_wrap(param);
    }
    n.x = _150.x;
    n.y = _150.y;
    float3 _165 = n;
    float2 _169 = (_165.xy * 0.5) + float2(0.5);
    n.x = _169.x;
    n.y = _169.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _181 = vec3_to_oct(param);
    float2 uv = _181;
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint2 id = gl_GlobalInvocationID.xy;
    uint mip_level = 0u;
    uint res = 320u;
    mip_level = id.x / 102400u;
    id.x -= ((mip_level * 320u) * 320u);
    id.y = id.x / res;
    id.x -= (id.y * res);
    float2 inv_res = float2(1.0) / float2(float(res));
    float2 param = (float2(id) + float2(0.5)) * inv_res;
    float param_1 = params.border_size.y;
    float3 _284 = oct_to_vec3_with_border(param, param_1);
    float3 dir = _284;
    float3 adir = abs(dir);
    float3 frameZ = dir;
    float4 color = float4(0.0);
    float3 UpVector;
    float theta;
    float phi;
    spvUnsafeArray<float4, 3> coeffsDir0;
    spvUnsafeArray<float4, 3> coeffsDir1;
    spvUnsafeArray<float4, 3> coeffsDir2;
    spvUnsafeArray<float4, 3> coeffsLevel;
    spvUnsafeArray<float4, 3> coeffsWeight;
    for (int axis = 0; axis < 3; axis++)
    {
        int otherAxis0 = (1 - (axis & 1)) - (axis >> 1);
        int otherAxis1 = 2 - (axis >> 1);
        float frameweight = (fast::max(adir[otherAxis0], adir[otherAxis1]) - 0.57735002040863037109375) / 0.4226500093936920166015625;
        if (frameweight > 0.0)
        {
            switch (axis)
            {
                case 0:
                {
                    UpVector = float3(1.0, 0.0, 0.0);
                    break;
                }
                case 1:
                {
                    UpVector = float3(0.0, 1.0, 0.0);
                    break;
                }
                default:
                {
                    UpVector = float3(0.0, 0.0, 1.0);
                    break;
                }
            }
            float3 frameX = fast::normalize(cross(UpVector, frameZ));
            float3 frameY = cross(frameZ, frameX);
            float Nx = dir[otherAxis0];
            float Ny = dir[otherAxis1];
            float Nz = adir[axis];
            float NmaxXY = fast::max(abs(Ny), abs(Nx));
            Nx /= NmaxXY;
            Ny /= NmaxXY;
            if (Ny < Nx)
            {
                if (Ny <= (-0.999000012874603271484375))
                {
                    theta = Nx;
                }
                else
                {
                    theta = Ny;
                }
            }
            else
            {
                if (Ny >= 0.999000012874603271484375)
                {
                    theta = -Nx;
                }
                else
                {
                    theta = -Ny;
                }
            }
            if (Nz <= (-0.999000012874603271484375))
            {
                phi = -NmaxXY;
            }
            else
            {
                if (Nz >= 0.999000012874603271484375)
                {
                    phi = NmaxXY;
                }
                else
                {
                    phi = Nz;
                }
            }
            float theta2 = theta * theta;
            float phi2 = phi * phi;
            uint coeff_mip_level = min(mip_level, 5u);
            for (int iSuperTap = 0; iSuperTap < 8; iSuperTap++)
            {
                int index = (8 * axis) + iSuperTap;
                for (int iCoeff = 0; iCoeff < 3; iCoeff++)
                {
                    coeffsDir0[iCoeff] = (*spvDescriptorSet1.data).coeffs[coeff_mip_level][0][iCoeff][index];
                    coeffsDir1[iCoeff] = (*spvDescriptorSet1.data).coeffs[coeff_mip_level][1][iCoeff][index];
                    coeffsDir2[iCoeff] = (*spvDescriptorSet1.data).coeffs[coeff_mip_level][2][iCoeff][index];
                    coeffsLevel[iCoeff] = (*spvDescriptorSet1.data).coeffs[coeff_mip_level][3][iCoeff][index];
                    coeffsWeight[iCoeff] = (*spvDescriptorSet1.data).coeffs[coeff_mip_level][4][iCoeff][index];
                }
                for (int iSubTap = 0; iSubTap < 4; iSubTap++)
                {
                    float3 sample_dir = ((frameX * ((coeffsDir0[0][iSubTap] + (coeffsDir0[1][iSubTap] * theta2)) + (coeffsDir0[2][iSubTap] * phi2))) + (frameY * ((coeffsDir1[0][iSubTap] + (coeffsDir1[1][iSubTap] * theta2)) + (coeffsDir1[2][iSubTap] * phi2)))) + (frameZ * ((coeffsDir2[0][iSubTap] + (coeffsDir2[1][iSubTap] * theta2)) + (coeffsDir2[2][iSubTap] * phi2)));
                    float sample_level = (coeffsLevel[0][iSubTap] + (coeffsLevel[1][iSubTap] * theta2)) + (coeffsLevel[2][iSubTap] * phi2);
                    float sample_weight = (coeffsWeight[0][iSubTap] + (coeffsWeight[1][iSubTap] * theta2)) + (coeffsWeight[2][iSubTap] * phi2);
                    sample_weight *= frameweight;
                    sample_dir /= float3(fast::max(abs(sample_dir.x), fast::max(abs(sample_dir.y), abs(sample_dir.z))));
                    sample_level += (0.75 * log2(dot(sample_dir, sample_dir)));
                    float3 param_2 = fast::normalize(sample_dir);
                    float2 param_3 = params.border_size;
                    float2 sample_uv = vec3_to_oct_with_border(param_2, param_3);
                    float4 _648 = color;
                    float3 _650 = _648.xyz + (spvDescriptorSet0.source_octmap.sample(spvDescriptorSet0.source_octmapSmplr, sample_uv, level(sample_level)).xyz * sample_weight);
                    color.x = _650.x;
                    color.y = _650.y;
                    color.z = _650.z;
                    color.w += sample_weight;
                }
            }
        }
    }
    color = float4(fast::max(float3(0.0), color.xyz / float3(color.w)), 1.0);
    float3 param_4 = color.xyz;
    float3 param_5 = float3(0.5);
    float3 _684 = float_color_dither(param_4, param_5);
    color.x = _684.x;
    color.y = _684.y;
    color.z = _684.z;
    id *= uint2(2u);
    if (mip_level > 5u)
    {
        return;
    }
    switch (mip_level)
    {
        case 0u:
        {
            spvDescriptorSet2.dest_octmap0.write(color, uint2(int2(id)));
            spvDescriptorSet2.dest_octmap0.write(color, uint2((int2(id) + int2(1, 0))));
            spvDescriptorSet2.dest_octmap0.write(color, uint2((int2(id) + int2(0, 1))));
            spvDescriptorSet2.dest_octmap0.write(color, uint2((int2(id) + int2(1))));
            break;
        }
        case 1u:
        {
            spvDescriptorSet2.dest_octmap1.write(color, uint2(int2(id)));
            spvDescriptorSet2.dest_octmap1.write(color, uint2((int2(id) + int2(1, 0))));
            spvDescriptorSet2.dest_octmap1.write(color, uint2((int2(id) + int2(0, 1))));
            spvDescriptorSet2.dest_octmap1.write(color, uint2((int2(id) + int2(1))));
            break;
        }
        case 2u:
        {
            spvDescriptorSet2.dest_octmap2.write(color, uint2(int2(id)));
            spvDescriptorSet2.dest_octmap2.write(color, uint2((int2(id) + int2(1, 0))));
            spvDescriptorSet2.dest_octmap2.write(color, uint2((int2(id) + int2(0, 1))));
            spvDescriptorSet2.dest_octmap2.write(color, uint2((int2(id) + int2(1))));
            break;
        }
        case 3u:
        {
            spvDescriptorSet2.dest_octmap3.write(color, uint2(int2(id)));
            spvDescriptorSet2.dest_octmap3.write(color, uint2((int2(id) + int2(1, 0))));
            spvDescriptorSet2.dest_octmap3.write(color, uint2((int2(id) + int2(0, 1))));
            spvDescriptorSet2.dest_octmap3.write(color, uint2((int2(id) + int2(1))));
            break;
        }
        case 4u:
        {
            spvDescriptorSet2.dest_octmap4.write(color, uint2(int2(id)));
            spvDescriptorSet2.dest_octmap4.write(color, uint2((int2(id) + int2(1, 0))));
            spvDescriptorSet2.dest_octmap4.write(color, uint2((int2(id) + int2(0, 1))));
            spvDescriptorSet2.dest_octmap4.write(color, uint2((int2(id) + int2(1))));
            break;
        }
        default:
        {
            spvDescriptorSet2.dest_octmap5.write(color, uint2(int2(id)));
            spvDescriptorSet2.dest_octmap5.write(color, uint2((int2(id) + int2(1, 0))));
            spvDescriptorSet2.dest_octmap5.write(color, uint2((int2(id) + int2(0, 1))));
            spvDescriptorSet2.dest_octmap5.write(color, uint2((int2(id) + int2(1))));
            break;
        }
    }
}

