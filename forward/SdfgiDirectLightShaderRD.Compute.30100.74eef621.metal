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

struct Light
{
    packed_float3 color;
    float energy;
    packed_float3 direction;
    uint has_shadow;
    packed_float3 position;
    float attenuation;
    uint type;
    float cos_spot_angle;
    float inv_spot_attenuation;
    float radius;
    float4 area_width;
    float4 area_height;
    float4 area_projector_rect;
};

struct Lights
{
    Light data[1];
};

struct Params
{
    packed_float3 grid_size;
    uint max_cascades;
    uint cascade;
    uint light_count;
    uint process_offset;
    uint process_increment;
    int probe_axis_size;
    float bounce_feedback;
    float y_mult;
    uint use_occlusion;
};

struct DispatchData
{
    uint x;
    uint y;
    uint z;
    uint total_count;
};

struct ProcessVoxel
{
    uint position;
    uint albedo;
    uint light;
    uint light_aniso;
};

struct ProcessVoxels
{
    ProcessVoxel data[1];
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

struct spvDescriptorSetBuffer0
{
    array<texture3d<float>, 8> sdf_cascades [[id(0)]];
    sampler linear_sampler [[id(8)]];
    sampler linear_sampler_with_mipmaps [[id(9)]];
    const device DispatchData* __restrict dispatch_data [[id(10)]];
    const device ProcessVoxels* __restrict process_voxels [[id(11)]];
    texture3d<uint, access::write> dst_light [[id(12)]];
    texture3d<float, access::write> dst_aniso0 [[id(13)]];
    texture3d<float, access::write> dst_aniso1 [[id(14)]];
    constant Cascades* cascades [[id(15)]];
    const device Lights* __restrict lights [[id(16)]];
    texture2d_array<float> lightprobe_texture [[id(17)]];
    texture3d<float> occlusion_texture [[id(18)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> area_light_atlas [[id(0)]];
};

constant spvUnsafeArray<float3, 6> _1657 = spvUnsafeArray<float3, 6>({ float3(0.0), float3(0.0), float3(0.0), float3(0.0), float3(0.0), float3(0.0) });
constant spvUnsafeArray<float, 6> _1709 = spvUnsafeArray<float, 6>({ 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 });
constant spvUnsafeArray<float3, 6> _1822 = spvUnsafeArray<float3, 6>({ float3(1.0, 0.0, 0.0), float3(0.0, 1.0, 0.0), float3(0.0, 0.0, 1.0), float3(-1.0, 0.0, 0.0), float3(0.0, -1.0, 0.0), float3(0.0, 0.0, -1.0) });
constant spvUnsafeArray<int3, 26> _2798 = spvUnsafeArray<int3, 26>({ int3(-1), int3(-1, -1, 0), int3(-1, -1, 1), int3(-1, 0, -1), int3(-1, 0, 0), int3(-1, 0, 1), int3(-1, 1, -1), int3(-1, 1, 0), int3(-1, 1, 1), int3(0, -1, -1), int3(0, -1, 0), int3(0, -1, 1), int3(0, 0, -1), int3(0, 0, 1), int3(0, 1, -1), int3(0, 1, 0), int3(0, 1, 1), int3(1, -1, -1), int3(1, -1, 0), int3(1, -1, 1), int3(1, 0, -1), int3(1, 0, 0), int3(1, 0, 1), int3(1, 1, -1), int3(1, 1, 0), int3(1) });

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
    float2 _1294;
    if (n.z >= 0.0)
    {
        _1294 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _1294 = octahedron_wrap(param);
    }
    n.x = _1294.x;
    n.y = _1294.y;
    float3 _1309 = n;
    float2 _1313 = (_1309.xy * 0.5) + float2(0.5);
    n.x = _1313.x;
    n.y = _1313.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float get_omni_attenuation(thread const float& _distance, thread const float& inv_range, thread const float& decay)
{
    float nd = _distance * inv_range;
    nd *= nd;
    nd *= nd;
    nd = fast::max(1.0 - nd, 0.0);
    nd *= nd;
    return nd * powr(fast::max(_distance, 9.9999997473787516355514526367188e-05), -decay);
}

static inline __attribute__((always_inline))
void clip_quad_to_horizon(thread spvUnsafeArray<float3, 5>& L, thread int& vertex_count)
{
    int config = 0;
    if (L[0].y > 0.0)
    {
        config++;
    }
    if (L[1].y > 0.0)
    {
        config += 2;
    }
    if (L[2].y > 0.0)
    {
        config += 4;
    }
    if (L[3].y > 0.0)
    {
        config += 8;
    }
    vertex_count = 0;
    if (config == 0)
    {
    }
    else
    {
        if (config == 1)
        {
            vertex_count = 3;
            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
            L[2] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
        }
        else
        {
            if (config == 2)
            {
                vertex_count = 3;
                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
            }
            else
            {
                if (config == 3)
                {
                    vertex_count = 4;
                    L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
                    L[3] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
                }
                else
                {
                    if (config == 4)
                    {
                        vertex_count = 3;
                        L[0] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                        L[1] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                    }
                    else
                    {
                        if (config == 5)
                        {
                            vertex_count = 0;
                        }
                        else
                        {
                            if (config == 6)
                            {
                                vertex_count = 4;
                                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                                L[3] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                            }
                            else
                            {
                                if (config == 7)
                                {
                                    vertex_count = 5;
                                    L[4] = (L[0] * (-L[3].y)) + (L[3] * L[0].y);
                                    L[3] = (L[2] * (-L[3].y)) + (L[3] * L[2].y);
                                }
                                else
                                {
                                    if (config == 8)
                                    {
                                        vertex_count = 3;
                                        L[0] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                        L[1] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                        L[2] = L[3];
                                    }
                                    else
                                    {
                                        if (config == 9)
                                        {
                                            vertex_count = 4;
                                            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
                                            L[2] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                        }
                                        else
                                        {
                                            if (config == 10)
                                            {
                                                vertex_count = 0;
                                            }
                                            else
                                            {
                                                if (config == 11)
                                                {
                                                    vertex_count = 5;
                                                    L[4] = L[3];
                                                    L[3] = (L[3] * (-L[2].y)) + (L[2] * L[3].y);
                                                    L[2] = (L[1] * (-L[2].y)) + (L[2] * L[1].y);
                                                }
                                                else
                                                {
                                                    if (config == 12)
                                                    {
                                                        vertex_count = 4;
                                                        L[1] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                                                        L[0] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                                    }
                                                    else
                                                    {
                                                        if (config == 13)
                                                        {
                                                            vertex_count = 5;
                                                            L[4] = L[3];
                                                            L[3] = L[2];
                                                            L[2] = (L[2] * (-L[1].y)) + (L[1] * L[2].y);
                                                            L[1] = (L[0] * (-L[1].y)) + (L[1] * L[0].y);
                                                        }
                                                        else
                                                        {
                                                            if (config == 14)
                                                            {
                                                                vertex_count = 5;
                                                                L[4] = (L[3] * (-L[0].y)) + (L[0] * L[3].y);
                                                                L[0] = (L[1] * (-L[0].y)) + (L[0] * L[1].y);
                                                            }
                                                            else
                                                            {
                                                                if (config == 15)
                                                                {
                                                                    vertex_count = 4;
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (vertex_count == 3)
    {
        L[3] = L[0];
    }
    if (vertex_count == 4)
    {
        L[4] = L[0];
    }
}

static inline __attribute__((always_inline))
float3 integrate_edge_hill(thread const float3& p0, thread const float3& p1)
{
    float cosTheta = dot(p0, p1);
    float x = cosTheta;
    float y = abs(x);
    float a = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y)) * y);
    float b = 3.4506800174713134765625 + ((4.18813991546630859375 + y) * y);
    float theta_sintheta = a / b;
    if (x < 0.0)
    {
        theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x * x))) - theta_sintheta;
    }
    return cross(p0, p1) * theta_sintheta;
}

static inline __attribute__((always_inline))
float3 fetch_ltc_lod(thread const float2& uv, thread const float4& texture_rect, thread const float& lod, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler)
{
    float low = fast::min(fast::max(floor(lod), 0.0), max_mipmap - 1.0);
    float high = fast::min(fast::max(floor(lod + 1.0), 1.0), max_mipmap);
    float2 sample_pos = texture_rect.xy + (fast::clamp(uv, float2(0.0), float2(1.0)) * texture_rect.zw);
    float4 sample_col_low = area_light_atlas.sample(texture_sampler, sample_pos, level(low));
    float4 sample_col_high = area_light_atlas.sample(texture_sampler, sample_pos, level(high));
    float blend = high - fast::clamp(lod, high - 1.0, high);
    float4 sample_col = mix(sample_col_high, sample_col_low, float4(blend));
    return sample_col.xyz * sample_col.w;
}

static inline __attribute__((always_inline))
float3 fetch_ltc_filtered_texture_with_form_factor(thread const float4& texture_rect, thread const spvUnsafeArray<float3, 4>& L, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler)
{
    float3 L0 = fast::normalize(L[0]);
    float3 L1 = fast::normalize(L[1]);
    float3 L2 = fast::normalize(L[2]);
    float3 L3 = fast::normalize(L[3]);
    float3 F = float3(0.0);
    float3 param = L0;
    float3 param_1 = L1;
    F += integrate_edge_hill(param, param_1);
    float3 param_2 = L1;
    float3 param_3 = L2;
    F += integrate_edge_hill(param_2, param_3);
    float3 param_4 = L2;
    float3 param_5 = L3;
    F += integrate_edge_hill(param_4, param_5);
    float3 param_6 = L3;
    float3 param_7 = L0;
    F += integrate_edge_hill(param_6, param_7);
    float lod = 0.0;
    float2 uv;
    if (dot(F, F) < 1.000000016862383526387164645044e-16)
    {
        uv = float2(0.5);
        lod = max_mipmap;
    }
    else
    {
        float3 lx = L[1] - L[0];
        float3 ly = L[3] - L[0];
        float3 ln = cross(lx, ly);
        float dist_x_area = dot(L[0], ln);
        float d = dist_x_area / dot(F, ln);
        float3 isec = F * d;
        float3 li = isec - L[0];
        float dot_lxy = dot(lx, ly);
        float inv_dot_lxlx = 1.0 / dot(lx, lx);
        float3 ly_ = ly - ((lx * dot_lxy) * inv_dot_lxlx);
        uv.y = dot(li, ly_) / dot(ly_, ly_);
        uv.x = (dot(li, lx) * inv_dot_lxlx) - ((dot_lxy * inv_dot_lxlx) * uv.y);
        lod = abs(dist_x_area) / powr(dot(ln, ln), 0.75);
        lod = log(2048.0 * lod) / 1.098612308502197265625;
    }
    float2 param_8 = float2(1.0) - uv;
    float4 param_9 = texture_rect;
    float param_10 = lod;
    float param_11 = max_mipmap;
    return fetch_ltc_lod(param_8, param_9, param_10, param_11, area_light_atlas, texture_sampler);
}

static inline __attribute__((always_inline))
float integrate_edge(thread const float3& p_proj0, thread const float3& p_proj1, thread const float3& p0, thread const float3& p1)
{
    float epsilon = 9.9999997473787516355514526367188e-06;
    bool opposite_sides = dot(p_proj0, p_proj1) < ((-1.0) + epsilon);
    if (opposite_sides)
    {
        float3 half_point_t = p0 + (fast::normalize(p1 - p0) * dot(p0, fast::normalize(p0 - p1)));
        float3 half_point = fast::normalize(half_point_t);
        float theta_sintheta = 0.0;
        float cosTheta = dot(p_proj0, half_point);
        float x = cosTheta;
        float y = abs(x);
        float a = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y)) * y);
        float b = 3.4506800174713134765625 + ((4.18813991546630859375 + y) * y);
        theta_sintheta = a / b;
        if (x < 0.0)
        {
            theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x * x))) - theta_sintheta;
        }
        float aa = (cross(p_proj0, half_point) * theta_sintheta).y;
        float cosTheta_1 = dot(half_point, p_proj1);
        float x_1 = cosTheta_1;
        float y_1 = abs(x_1);
        float a_1 = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y_1)) * y_1);
        float b_1 = 3.4506800174713134765625 + ((4.18813991546630859375 + y_1) * y_1);
        theta_sintheta = a_1 / b_1;
        if (x_1 < 0.0)
        {
            theta_sintheta = (3.1415927410125732421875 * rsqrt(1.0 - (x_1 * x_1))) - theta_sintheta;
        }
        float bb = (cross(half_point, p_proj1) * theta_sintheta).y;
        return aa + bb;
    }
    else
    {
        float cosTheta_2 = dot(p_proj0, p_proj1);
        float x_2 = cosTheta_2;
        float y_2 = abs(x_2);
        float a_2 = 5.42031002044677734375 + ((3.1282899379730224609375 + (0.090232603251934051513671875 * y_2)) * y_2);
        float b_2 = 3.4506800174713134765625 + ((4.18813991546630859375 + y_2) * y_2);
        float theta_sintheta_1 = a_2 / b_2;
        if (x_2 < 0.0)
        {
            theta_sintheta_1 = (3.1415927410125732421875 * rsqrt(1.0 - (x_2 * x_2))) - theta_sintheta_1;
        }
        return (cross(p_proj0, p_proj1) * theta_sintheta_1).y;
    }
}

static inline __attribute__((always_inline))
float ltc_integrate_clipped_quad(thread const spvUnsafeArray<float3, 5>& L, thread const spvUnsafeArray<float3, 5>& L_proj, thread const int& vertices_above_horizon)
{
    float3 param = L_proj[0];
    float3 param_1 = L_proj[1];
    float3 param_2 = L[0];
    float3 param_3 = L[1];
    float I = integrate_edge(param, param_1, param_2, param_3);
    float3 param_4 = L_proj[1];
    float3 param_5 = L_proj[2];
    float3 param_6 = L[1];
    float3 param_7 = L[2];
    I += integrate_edge(param_4, param_5, param_6, param_7);
    float3 param_8 = L_proj[2];
    float3 param_9 = L_proj[3];
    float3 param_10 = L[2];
    float3 param_11 = L[3];
    I += integrate_edge(param_8, param_9, param_10, param_11);
    if (vertices_above_horizon >= 4)
    {
        float3 param_12 = L_proj[3];
        float3 param_13 = L_proj[4];
        float3 param_14 = L[3];
        float3 param_15 = L[4];
        I += integrate_edge(param_12, param_13, param_14, param_15);
    }
    if (vertices_above_horizon == 5)
    {
        float3 param_16 = L_proj[4];
        float3 param_17 = L_proj[0];
        float3 param_18 = L[4];
        float3 param_19 = L[0];
        I += integrate_edge(param_16, param_17, param_18, param_19);
    }
    return abs(I);
}

static inline __attribute__((always_inline))
void ltc_evaluate_diff(thread const float3& normal, thread const spvUnsafeArray<float3, 4>& points, thread const float4& texture_rect, thread const float& max_mipmap, texture2d<float> area_light_atlas, sampler texture_sampler, thread float& integral, thread float3& tex_color)
{
    tex_color = float3(1.0);
    float3 eye_vec = (abs(normal.z) < 0.699999988079071044921875) ? float3(0.0, 0.0, -1.0) : float3(1.0, 0.0, 0.0);
    float3 z = -fast::normalize(eye_vec - (normal * dot(eye_vec, normal)));
    float3 x = cross(normal, z);
    float3x3 M_inv = transpose(float3x3(float3(x), float3(normal), float3(z)));
    spvUnsafeArray<float3, 5> L;
    L[0] = M_inv * points[0];
    L[1] = M_inv * points[1];
    L[2] = M_inv * points[2];
    L[3] = M_inv * points[3];
    spvUnsafeArray<float3, 4> L_unclipped;
    L_unclipped[0] = L[0];
    L_unclipped[1] = L[1];
    L_unclipped[2] = L[2];
    L_unclipped[3] = L[3];
    spvUnsafeArray<float3, 5> param = L;
    int param_1;
    clip_quad_to_horizon(param, param_1);
    L = param;
    int n = param_1;
    if (n == 0)
    {
        integral = 0.0;
        return;
    }
    spvUnsafeArray<float3, 5> L_proj;
    L_proj[0] = fast::normalize(L[0]);
    L_proj[1] = fast::normalize(L[1]);
    L_proj[2] = fast::normalize(L[2]);
    L_proj[3] = fast::normalize(L[3]);
    L_proj[4] = fast::normalize(L[4]);
    float3 pnorm = fast::normalize(cross(L_proj[0] - L_proj[1], L_proj[2] - L_proj[1]));
    if (abs(dot(pnorm, L_proj[0])) < 1.0000000133514319600180897396058e-10)
    {
        integral = 0.0;
        return;
    }
    if (any(texture_rect != float4(0.0)))
    {
        float4 param_2 = texture_rect;
        spvUnsafeArray<float3, 4> param_3 = L_unclipped;
        float param_4 = max_mipmap;
        tex_color = fetch_ltc_filtered_texture_with_form_factor(param_2, param_3, param_4, area_light_atlas, texture_sampler);
    }
    spvUnsafeArray<float3, 5> param_5 = L;
    spvUnsafeArray<float3, 5> param_6 = L_proj;
    int param_7 = n;
    float I = ltc_integrate_clipped_quad(param_5, param_6, param_7);
    integral = I;
}

static inline __attribute__((always_inline))
void compute_area_light(thread const uint& index, thread const float3& position, thread float& attenuation, thread float3& light_vec, thread float& light_distance, thread float3& texture_color, const device Lights& __restrict lights, texture2d<float> area_light_atlas, sampler linear_sampler_with_mipmaps)
{
    float3 area_width = lights.data[index].area_width.xyz;
    float3 area_height = lights.data[index].area_height.xyz;
    float3 area_direction = float3(lights.data[index].direction);
    float a_len = length(area_width);
    float b_len = length(area_height);
    float3 area_width_norm = fast::normalize(area_width);
    float3 area_height_norm = fast::normalize(area_height);
    float a_half_len = a_len / 2.0;
    float b_half_len = b_len / 2.0;
    float3 light_center = float3(lights.data[index].position);
    float3 light_to_vert = position - light_center;
    float3 pos_local_to_light = float3(dot(light_to_vert, area_width_norm), dot(light_to_vert, area_height_norm), dot(light_to_vert, -area_direction));
    float3 closest_point_local_to_light = float3(fast::clamp(pos_local_to_light.x, -a_half_len, a_half_len), fast::clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0.0);
    float inv_center_range = lights.data[index].inv_spot_attenuation;
    float3 closest_point_on_light = (light_center + (area_width_norm * closest_point_local_to_light.x)) + (area_height_norm * closest_point_local_to_light.y);
    float3 light_rel_vec = closest_point_on_light - position;
    light_distance = length(light_rel_vec);
    light_vec = light_rel_vec / float3(light_distance);
    float EPSILON = 9.9999997473787516355514526367188e-05;
    if (light_distance < EPSILON)
    {
        light_vec = area_direction;
    }
    float max_mipmap = lights.data[index].cos_spot_angle;
    if ((light_distance * inv_center_range) >= 1.0)
    {
        attenuation = 0.0;
        return;
    }
    float3 h_area_width = area_width / float3(2.0);
    float3 h_area_height = area_height / float3(2.0);
    spvUnsafeArray<float3, 4> light_points;
    light_points[0] = ((float3(lights.data[index].position) - h_area_width) - h_area_height) - position;
    light_points[1] = ((float3(lights.data[index].position) + h_area_width) - h_area_height) - position;
    light_points[2] = ((float3(lights.data[index].position) + h_area_width) + h_area_height) - position;
    light_points[3] = ((float3(lights.data[index].position) - h_area_width) + h_area_height) - position;
    float param = light_distance;
    float param_1 = 1.0 / lights.data[index].radius;
    float param_2 = lights.data[index].attenuation - 2.0;
    attenuation = get_omni_attenuation(param, param_1, param_2);
    float ltc_diffuse = 0.0;
    float3 normal = light_vec;
    float3 param_3 = normal;
    spvUnsafeArray<float3, 4> param_4 = light_points;
    float4 param_5 = lights.data[index].area_projector_rect;
    float param_6 = max_mipmap;
    float param_7;
    float3 param_8;
    ltc_evaluate_diff(param_3, param_4, param_5, param_6, area_light_atlas, linear_sampler_with_mipmaps, param_7, param_8);
    ltc_diffuse = param_7;
    texture_color = param_8;
    attenuation *= ltc_diffuse;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint voxel_index = gl_GlobalInvocationID.x;
    if (params.process_increment > 1u)
    {
        voxel_index *= params.process_increment;
        voxel_index += params.process_offset;
    }
    if (voxel_index >= (*spvDescriptorSet0.dispatch_data).total_count)
    {
        return;
    }
    uint voxel_position = (*spvDescriptorSet0.process_voxels).data[voxel_index].position;
    int3 positioni = int3((uint3(voxel_position) >> uint3(0u, 7u, 14u)) & uint3(127u));
    float3 position = float3(positioni) + float3(0.5);
    position /= float3((*spvDescriptorSet0.cascades).data[params.cascade].to_cell);
    position += float3((*spvDescriptorSet0.cascades).data[params.cascade].offset);
    uint voxel_albedo = (*spvDescriptorSet0.process_voxels).data[voxel_index].albedo;
    float3 albedo = float3(uint3(voxel_albedo >> uint(10), voxel_albedo >> uint(5), voxel_albedo) & uint3(31u)) / float3(31.0);
    spvUnsafeArray<float3, 6> light_accum = spvUnsafeArray<float3, 6>({ float3(0.0), float3(0.0), float3(0.0), float3(0.0), float3(0.0), float3(0.0) });
    uint valid_aniso = (voxel_albedo >> uint(15)) & 63u;
    if (params.bounce_feedback > 0.001000000047497451305389404296875)
    {
        float3 _1674;
        if (params.bounce_feedback < 1.0)
        {
            _1674 = albedo * params.bounce_feedback;
        }
        else
        {
            _1674 = mix(albedo, float3(1.0), float3(params.bounce_feedback - 1.0));
        }
        float3 feedback = _1674;
        float3 pos = ((float3(positioni) + float3(0.5)) * float(params.probe_axis_size - 1)) / float3(params.grid_size);
        int3 probe_base_pos = int3(pos);
        spvUnsafeArray<float, 6> weight_accum = spvUnsafeArray<float, 6>({ 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 });
        int3 tex_pos = int3(probe_base_pos.xy, int(params.cascade));
        tex_pos.x += (probe_base_pos.z * params.probe_axis_size);
        int3 _1729 = tex_pos;
        int2 _1734 = (_1729.xy * int2(8)) + int2(1);
        tex_pos.x = _1734.x;
        tex_pos.y = _1734.y;
        float3 base_tex_posf = float3(tex_pos);
        float2 tex_pixel_size = float2(1.0) / float2(int2((8 * params.probe_axis_size) * params.probe_axis_size, 8 * params.probe_axis_size));
        float3 probe_uv_offset = float3(int3(8, 8, 8 * params.probe_axis_size)) * tex_pixel_size.xyx;
        for (uint j = 0u; j < 8u; j++)
        {
            int3 offset = (int3(int(j)) >> int3(0, 1, 2)) & int3(1);
            int3 probe_posi = probe_base_pos;
            probe_posi += offset;
            float3 probe_pos = float3(probe_posi);
            float3 probe_to_pos = pos - probe_pos;
            float3 probe_dir = fast::normalize(-probe_to_pos);
            float3 trilinear = float3(1.0) - abs(probe_to_pos);
            for (uint k = 0u; k < 6u; k++)
            {
                if ((valid_aniso & uint(1 << int(k))) != 0u)
                {
                    float3 n = _1822[k];
                    float weight = ((trilinear.x * trilinear.y) * trilinear.z) * fast::max(0.0, dot(n, probe_dir));
                    if ((weight > 0.0) && (params.use_occlusion != 0u))
                    {
                        int3 occ_indexv = abs((int3((*spvDescriptorSet0.cascades).data[params.cascade].probe_world_offset) + probe_posi) & int3(1)) * int3(1, 2, 4);
                        float4 occ_mask = float4(int4(occ_indexv.x | occ_indexv.y) == int4(0, 1, 2, 3));
                        float3 occ_pos = ((float3(positioni) + _1822[k]) + float3(0.5)) / float3(params.grid_size);
                        occ_pos.z += float(params.cascade);
                        if (occ_indexv.z != 0)
                        {
                            occ_pos.x += 1.0;
                        }
                        occ_pos *= float3(0.5, 1.0, 1.0 / float(params.max_cascades));
                        float occlusion = dot(spvDescriptorSet0.occlusion_texture.sample(spvDescriptorSet0.linear_sampler, occ_pos, level(0.0)), occ_mask);
                        weight *= occlusion;
                    }
                    if (weight > 0.0)
                    {
                        float3 param = n;
                        float2 _1932 = octahedron_encode(param);
                        float3 tex_posf = base_tex_posf + float3(_1932 * 6.0, 0.0);
                        float3 _1940 = tex_posf;
                        float2 _1942 = _1940.xy * tex_pixel_size;
                        tex_posf.x = _1942.x;
                        tex_posf.y = _1942.y;
                        float3 pos_uvw = tex_posf;
                        float3 _1955 = pos_uvw;
                        float2 _1957 = _1955.xy + (float2(offset.xy) * probe_uv_offset.xy);
                        pos_uvw.x = _1957.x;
                        pos_uvw.y = _1957.y;
                        pos_uvw.x += (float(offset.z) * probe_uv_offset.z);
                        float3 indirect_light = spvDescriptorSet0.lightprobe_texture.sample(spvDescriptorSet0.linear_sampler, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
                        light_accum[k] += (indirect_light * weight);
                        weight_accum[k] += weight;
                    }
                }
            }
        }
        for (uint k_1 = 0u; k_1 < 6u; k_1++)
        {
            if (weight_accum[k_1] > 0.0)
            {
                light_accum[k_1] /= float3(weight_accum[k_1]);
                light_accum[k_1] *= feedback;
            }
        }
    }
    uint rgbe = (*spvDescriptorSet0.process_voxels).data[voxel_index].light;
    float r = float((rgbe & 255u) << uint(1));
    float g = float((rgbe >> uint(8)) & 511u);
    float b = float(((rgbe >> uint(17)) & 255u) << uint(1));
    float e = float((rgbe >> uint(25)) & 31u);
    float m = powr(2.0, (e - 15.0) - 9.0);
    float3 l = float3(r, g, b) * m;
    uint aniso = (*spvDescriptorSet0.process_voxels).data[voxel_index].light_aniso;
    for (uint i = 0u; i < 6u; i++)
    {
        float strength = float((aniso >> (i * 5u)) & 31u) / 31.0;
        light_accum[i] += (l * strength);
    }
    float3 pos_to_uvw = float3(1.0) / float3(params.grid_size);
    float3 uvw_ofs = pos_to_uvw * 0.5;
    float3 direction;
    float param_9;
    float3 param_10;
    float param_11;
    float3 param_12;
    for (uint i_1 = 0u; i_1 < params.light_count; i_1++)
    {
        float attenuation = 1.0;
        float light_distance = 100000002004087734272.0;
        float3 texture_color = float3(1.0);
        switch ((*spvDescriptorSet0.lights).data[i_1].type)
        {
            case 0u:
            {
                direction = -float3((*spvDescriptorSet0.lights).data[i_1].direction);
                break;
            }
            case 1u:
            {
                float3 rel_vec = float3((*spvDescriptorSet0.lights).data[i_1].position) - position;
                direction = fast::normalize(rel_vec);
                light_distance = length(rel_vec);
                rel_vec.y /= params.y_mult;
                float param_1 = light_distance;
                float param_2 = 1.0 / (*spvDescriptorSet0.lights).data[i_1].radius;
                float param_3 = (*spvDescriptorSet0.lights).data[i_1].attenuation;
                attenuation = get_omni_attenuation(param_1, param_2, param_3);
                break;
            }
            case 2u:
            {
                float3 rel_vec_1 = float3((*spvDescriptorSet0.lights).data[i_1].position) - position;
                direction = fast::normalize(rel_vec_1);
                light_distance = length(rel_vec_1);
                rel_vec_1.y /= params.y_mult;
                float param_4 = light_distance;
                float param_5 = 1.0 / (*spvDescriptorSet0.lights).data[i_1].radius;
                float param_6 = (*spvDescriptorSet0.lights).data[i_1].attenuation;
                attenuation = get_omni_attenuation(param_4, param_5, param_6);
                float cos_spot_angle = (*spvDescriptorSet0.lights).data[i_1].cos_spot_angle;
                float cos_angle = dot(-direction, float3((*spvDescriptorSet0.lights).data[i_1].direction));
                if (cos_angle < cos_spot_angle)
                {
                    continue;
                }
                float scos = fast::max(cos_angle, cos_spot_angle);
                float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cos_spot_angle));
                attenuation *= (1.0 - powr(spot_rim, (*spvDescriptorSet0.lights).data[i_1].inv_spot_attenuation));
                break;
            }
            case 3u:
            {
                float EPSILON = 1.0000000116860974230803549289703e-07;
                float3 area_width = (*spvDescriptorSet0.lights).data[i_1].area_width.xyz;
                float3 area_height = (*spvDescriptorSet0.lights).data[i_1].area_height.xyz;
                bool _2251 = dot(area_width, area_width) < EPSILON;
                bool _2260;
                if (!_2251)
                {
                    _2260 = dot(area_height, area_height) < EPSILON;
                }
                else
                {
                    _2260 = _2251;
                }
                if (_2260)
                {
                    continue;
                }
                if (dot(float3((*spvDescriptorSet0.lights).data[i_1].direction), position - float3((*spvDescriptorSet0.lights).data[i_1].position)) <= 0.0)
                {
                    continue;
                }
                uint param_7 = i_1;
                float3 param_8 = position;
                compute_area_light(param_7, param_8, param_9, param_10, param_11, param_12, (*spvDescriptorSet0.lights), spvDescriptorSet1.area_light_atlas, spvDescriptorSet0.linear_sampler_with_mipmaps);
                attenuation = param_9;
                direction = param_10;
                light_distance = param_11;
                texture_color = param_12;
                break;
            }
        }
        if (attenuation < 0.001000000047497451305389404296875)
        {
            continue;
        }
        bool hit = false;
        float3 ray_pos = position;
        float3 ray_dir = direction;
        float3 inv_dir = float3(1.0) / ray_dir;
        float cell_size = 1.0 / (*spvDescriptorSet0.cascades).data[params.cascade].to_cell;
        ray_pos += ((sign(direction) * cell_size) * 0.4799999892711639404296875);
        ray_pos += ((ray_dir * 0.4000000059604644775390625) * cell_size);
        for (uint j_1 = params.cascade; j_1 < params.max_cascades; j_1++)
        {
            float3 pos_1 = ray_pos - float3((*spvDescriptorSet0.cascades).data[j_1].offset);
            pos_1 *= (*spvDescriptorSet0.cascades).data[j_1].to_cell;
            float local_distance = light_distance * (*spvDescriptorSet0.cascades).data[j_1].to_cell;
            bool _2360 = any(pos_1 < float3(0.0));
            bool _2369;
            if (!_2360)
            {
                _2369 = any(pos_1 >= float3(params.grid_size));
            }
            else
            {
                _2369 = _2360;
            }
            if (_2369)
            {
                continue;
            }
            float3 t0 = (-pos_1) * inv_dir;
            float3 t1 = (float3(params.grid_size) - pos_1) * inv_dir;
            float3 tmax = fast::max(t0, t1);
            float max_advance = fast::min(tmax.x, fast::min(tmax.y, tmax.z));
            max_advance = fast::min(local_distance, max_advance);
            float advance = 0.0;
            float occlusion_1 = 1.0;
            while (advance < max_advance)
            {
                float3 uvw = (pos_1 + (ray_dir * advance)) * pos_to_uvw;
                float _distance = (spvDescriptorSet0.sdf_cascades[j_1].sample(spvDescriptorSet0.linear_sampler, uvw, level(0.0)).x * 255.0) - 1.0;
                if (_distance < 0.001000000047497451305389404296875)
                {
                    hit = true;
                    break;
                }
                occlusion_1 = fast::min(occlusion_1, _distance);
                advance += _distance;
            }
            if (hit)
            {
                attenuation *= occlusion_1;
                break;
            }
            if (advance >= local_distance)
            {
                break;
            }
            pos_1 += (ray_dir * max_advance);
            pos_1 /= float3((*spvDescriptorSet0.cascades).data[j_1].to_cell);
            pos_1 += float3((*spvDescriptorSet0.cascades).data[j_1].offset);
            light_distance -= (max_advance / (*spvDescriptorSet0.cascades).data[j_1].to_cell);
            ray_pos = pos_1;
        }
        if (!hit)
        {
            float3 light = (((albedo * float3((*spvDescriptorSet0.lights).data[i_1].color)) * texture_color) * (*spvDescriptorSet0.lights).data[i_1].energy) * attenuation;
            for (int j_2 = 0; j_2 < 6; j_2++)
            {
                if ((valid_aniso & uint(1 << j_2)) != 0u)
                {
                    light_accum[j_2] += (light * fast::max(0.0, dot(_1822[j_2], direction)));
                }
            }
        }
    }
    float3 light_total = float3(0.0);
    spvUnsafeArray<float, 6> lumas;
    for (int i_2 = 0; i_2 < 6; i_2++)
    {
        light_total += light_accum[i_2];
        lumas[i_2] = fast::max(light_accum[i_2].x, fast::max(light_accum[i_2].y, light_accum[i_2].z));
    }
    float luma_total = fast::max(light_total.x, fast::max(light_total.y, light_total.z));
    float cRed = fast::clamp(light_total.x, 0.0, 65408.0);
    float cGreen = fast::clamp(light_total.y, 0.0, 65408.0);
    float cBlue = fast::clamp(light_total.z, 0.0, 65408.0);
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
    uint light_total_rgbe = (((uint(sRed) & 511u) | ((uint(sGreen) & 511u) << uint(9))) | ((uint(sBlue) & 511u) << uint(18))) | ((uint(exps) & 31u) << uint(27));
    float4 aniso0;
    aniso0.x = lumas[0] / luma_total;
    aniso0.y = lumas[1] / luma_total;
    aniso0.z = lumas[2] / luma_total;
    aniso0.w = lumas[3] / luma_total;
    float2 aniso1;
    aniso1.x = lumas[4] / luma_total;
    aniso1.y = lumas[5] / luma_total;
    spvDescriptorSet0.dst_aniso0.write(aniso0, uint3(positioni));
    spvDescriptorSet0.dst_aniso1.write(float4(aniso1, 0.0, 0.0), uint3(positioni));
    spvDescriptorSet0.dst_light.write(uint4(light_total_rgbe), uint3(positioni));
    uint neighbors = (((voxel_albedo >> uint(21)) | ((voxel_position >> uint(21)) << uint(11))) | (((*spvDescriptorSet0.process_voxels).data[voxel_index].light >> uint(30)) << uint(22))) | (((*spvDescriptorSet0.process_voxels).data[voxel_index].light_aniso >> uint(30)) << uint(24));
    for (uint i_3 = 0u; i_3 < 26u; i_3++)
    {
        if ((neighbors & uint(1 << int(i_3))) != 0u)
        {
            int3 neighbour_pos = positioni + _2798[i_3];
            spvDescriptorSet0.dst_light.write(uint4(light_total_rgbe), uint3(neighbour_pos));
            spvDescriptorSet0.dst_aniso0.write(aniso0, uint3(neighbour_pos));
            spvDescriptorSet0.dst_aniso1.write(float4(aniso1, 0.0, 0.0), uint3(neighbour_pos));
        }
    }
}

