#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct spvDescriptorSetBuffer0
{
    texture2d<float, access::write> current_image [[id(0)]];
};

static inline __attribute__((always_inline))
float radical_inverse_vdc(thread uint& bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 1431655765u) << 1u) | ((bits & 2863311530u) >> 1u);
    bits = ((bits & 858993459u) << 2u) | ((bits & 3435973836u) >> 2u);
    bits = ((bits & 252645135u) << 4u) | ((bits & 4042322160u) >> 4u);
    bits = ((bits & 16711935u) << 8u) | ((bits & 4278255360u) >> 8u);
    return float(bits) * 2.3283064365386962890625e-10;
}

static inline __attribute__((always_inline))
float2 hammersley(thread const uint& i, thread const float& n)
{
    uint param = i;
    float _118 = radical_inverse_vdc(param);
    return float2(float(i) / n, _118);
}

static inline __attribute__((always_inline))
float3 importance_sample_ggx(thread const float2& Xi, thread const float3& N, thread const float& roughness)
{
    float a = roughness * roughness;
    float phi = 6.283185482025146484375 * Xi.x;
    float cosTheta = sqrt((1.0 - Xi.y) / (1.0 + (((a * a) - 1.0) * Xi.y)));
    float sinTheta = sqrt(1.0 - (cosTheta * cosTheta));
    float3 H;
    H.x = cos(phi) * sinTheta;
    H.y = sin(phi) * sinTheta;
    H.z = cosTheta;
    float3 up = (abs(N.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    float3 tangent = fast::normalize(cross(up, N));
    float3 bitangent = cross(N, tangent);
    float3 sampleVec = ((tangent * H.x) + (bitangent * H.y)) + (N * H.z);
    return fast::normalize(sampleVec);
}

static inline __attribute__((always_inline))
float geometry_schlick_ggx(thread const float& NdotV, thread const float& roughness)
{
    float a = roughness;
    float k = (a * a) / 2.0;
    float nom = NdotV;
    float denom = (NdotV * (1.0 - k)) + k;
    return nom / denom;
}

static inline __attribute__((always_inline))
float geometry_smith(thread const float3& N, thread const float3& V, thread const float3& L, thread const float& roughness)
{
    float NdotV = fast::clamp(dot(N, V), 0.0, 1.0);
    float NdotL = fast::clamp(dot(N, L), 0.0, 1.0);
    float param = NdotV;
    float param_1 = roughness;
    float ggx2 = geometry_schlick_ggx(param, param_1);
    float param_2 = NdotL;
    float param_3 = roughness;
    float ggx1 = geometry_schlick_ggx(param_2, param_3);
    return ggx1 * ggx2;
}

static inline __attribute__((always_inline))
float3 importance_uniform_sample(thread const float2& u)
{
    float phi = 6.283185482025146484375 * u.x;
    float cosTheta = 1.0 - u.y;
    float sinTheta = sqrt(1.0 - (cosTheta * cosTheta));
    return float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

static inline __attribute__((always_inline))
float visibility_ashikhmin(thread const float& NoV, thread const float& NoL)
{
    return 1.0 / (4.0 * ((NoL + NoV) - (NoL * NoV)));
}

static inline __attribute__((always_inline))
float distribution_charlie(thread const float& NoH, thread const float& roughness)
{
    float a = roughness * roughness;
    float invAlpha = 1.0 / a;
    float cos2h = NoH * NoH;
    float sin2h = 1.0 - cos2h;
    return ((2.0 + invAlpha) * powr(sin2h, invAlpha * 0.5)) / 6.283185482025146484375;
}

static inline __attribute__((always_inline))
void integrate_brdfs(thread const float& n_dot_v, thread const float& roughness, thread float2& brdf, thread float& cloth_brdf)
{
    float3 v = float3(sqrt(1.0 - (n_dot_v * n_dot_v)), 0.0, n_dot_v);
    float3 n = float3(0.0, 0.0, 1.0);
    float A = 0.0;
    float B = 0.0;
    float C = 0.0;
    for (uint i = 0u; i < 1024u; i++)
    {
        uint param = i;
        float param_1 = 1024.0;
        float2 Xi = hammersley(param, param_1);
        float2 param_2 = Xi;
        float3 param_3 = n;
        float param_4 = roughness;
        float3 h = importance_sample_ggx(param_2, param_3, param_4);
        float3 l = fast::normalize((h * (2.0 * dot(v, h))) - v);
        float n_dot_l = fast::clamp(l.z, 0.0, 1.0);
        float n_dot_h = fast::clamp(h.z, 0.0, 1.0);
        float v_dot_h = fast::clamp(dot(v, h), 0.0, 1.0);
        if (n_dot_l > 0.0)
        {
            float3 param_5 = n;
            float3 param_6 = v;
            float3 param_7 = l;
            float param_8 = roughness;
            float G = geometry_smith(param_5, param_6, param_7, param_8);
            float G_Vis = (G * v_dot_h) / (n_dot_h * n_dot_v);
            float Fc = powr(1.0 - v_dot_h, 5.0);
            A += (Fc * G_Vis);
            B += G_Vis;
        }
        float2 param_9 = Xi;
        float3 h_cloth = importance_uniform_sample(param_9);
        float3 l_cloth = fast::normalize((h_cloth * (2.0 * dot(v, h_cloth))) - v);
        float n_dot_l_cloth = fast::clamp(l_cloth.z, 0.0, 1.0);
        float n_dot_h_cloth = fast::clamp(h_cloth.z, 0.0, 1.0);
        float v_dot_h_cloth = fast::clamp(dot(v, h_cloth), 0.0, 1.0);
        if (n_dot_l_cloth > 0.0)
        {
            float param_10 = n_dot_v;
            float param_11 = n_dot_l_cloth;
            float v_cloth = visibility_ashikhmin(param_10, param_11);
            float param_12 = n_dot_h_cloth;
            float param_13 = roughness;
            float d_cloth = distribution_charlie(param_12, param_13);
            C += (((v_cloth * d_cloth) * n_dot_l_cloth) * v_dot_h_cloth);
        }
    }
    A /= 1024.0;
    B /= 1024.0;
    C *= 0.02454369328916072845458984375;
    brdf = float2(A, B);
    cloth_brdf = C;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    float roughness = (float(pos.y) + 0.5) / 128.0;
    float NdotV = (float(pos.x) + 0.5) / 128.0;
    float param = NdotV;
    float param_1 = roughness;
    float2 param_2;
    float param_3;
    integrate_brdfs(param, param_1, param_2, param_3);
    float2 brdf = param_2;
    float cloth_brdf = param_3;
    int2 out_pos = int2(pos.x, 127 - pos.y);
    spvDescriptorSet0.current_image.write(float4(brdf, cloth_brdf, 1.0), uint2(out_pos));
}

