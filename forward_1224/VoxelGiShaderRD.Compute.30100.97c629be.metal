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

// Implementation of the GLSL mod() function, which is slightly different than Metal fmod()
template<typename Tx, typename Ty>
inline Tx mod(Tx x, Ty y)
{
    return x - y * floor(x / y);
}

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct Params
{
    packed_int3 limits;
    uint light_count;
    packed_int3 x_dir;
    float z_base;
    packed_int3 y_dir;
    float z_sign;
    packed_int3 z_dir;
    float pos_multiplier;
    int2 rect_pos;
    int2 rect_size;
    int2 prev_rect_ofs;
    int2 prev_rect_size;
    uint flip_x;
    uint flip_y;
    float dynamic_range;
    uint on_mipmap;
    float propagation;
    float cell_size;
    float pad[2];
};

struct Light
{
    uint type;
    float energy;
    float radius;
    float attenuation;
    packed_float3 color;
    float cos_spot_angle;
    packed_float3 position;
    float inv_spot_attenuation;
    packed_float3 direction;
    uint has_shadow;
    float4 area_width;
    float4 area_height;
    float4 area_projector_rect;
};

struct Lights
{
    Light data[32];
};

struct spvDescriptorSetBuffer0
{
    constant Lights* lights [[id(0)]];
    texture2d<float> source_albedo [[id(1)]];
    texture2d<float> source_normal [[id(2)]];
    texture2d<float> source_orm [[id(3)]];
    texture3d<float> texture_sdf [[id(4)]];
    sampler texture_sampler [[id(5)]];
    texture2d<float, access::read_write> emission [[id(6)]];
    texture2d<float, access::read_write> depth [[id(7)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d<float> area_light_atlas [[id(0)]];
};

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
bool compute_light_vector(thread const uint& light, thread const float3& pos, thread float& attenuation, thread float3& light_pos, constant Params& params, constant Lights& lights)
{
    if (lights.data[light].type == 0u)
    {
        light_pos = pos - (float3(lights.data[light].direction) * length(float3(int3(params.limits))));
        attenuation = 1.0;
    }
    else
    {
        light_pos = float3(lights.data[light].position);
        float _distance = length(pos - light_pos);
        if (_distance >= lights.data[light].radius)
        {
            return false;
        }
        float param = _distance * params.cell_size;
        float param_1 = 1.0 / (lights.data[light].radius * params.cell_size);
        float param_2 = lights.data[light].attenuation;
        attenuation = get_omni_attenuation(param, param_1, param_2);
        if (lights.data[light].type == 2u)
        {
            float3 rel = fast::normalize(pos - light_pos);
            float cos_spot_angle = lights.data[light].cos_spot_angle;
            float cos_angle = dot(rel, float3(lights.data[light].direction));
            if (cos_angle < cos_spot_angle)
            {
                return false;
            }
            float scos = fast::max(cos_angle, cos_spot_angle);
            float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cos_spot_angle));
            attenuation *= (1.0 - powr(spot_rim, lights.data[light].inv_spot_attenuation));
        }
    }
    return true;
}

static inline __attribute__((always_inline))
float get_normal_advance(thread const float3& p_normal)
{
    float3 normal = p_normal;
    float3 unorm = abs(normal);
    bool _1490 = unorm.x >= unorm.y;
    bool _1498;
    if (_1490)
    {
        _1498 = unorm.x >= unorm.z;
    }
    else
    {
        _1498 = _1490;
    }
    if (_1498)
    {
        unorm = (normal.x > 0.0) ? float3(1.0, 0.0, 0.0) : float3(-1.0, 0.0, 0.0);
    }
    else
    {
        bool _1511 = unorm.y > unorm.x;
        bool _1519;
        if (_1511)
        {
            _1519 = unorm.y >= unorm.z;
        }
        else
        {
            _1519 = _1511;
        }
        if (_1519)
        {
            unorm = (normal.y > 0.0) ? float3(0.0, 1.0, 0.0) : float3(0.0, -1.0, 0.0);
        }
        else
        {
            bool _1533 = unorm.z > unorm.x;
            bool _1541;
            if (_1533)
            {
                _1541 = unorm.z > unorm.y;
            }
            else
            {
                _1541 = _1533;
            }
            if (_1541)
            {
                unorm = (normal.z > 0.0) ? float3(0.0, 0.0, 1.0) : float3(0.0, 0.0, -1.0);
            }
            else
            {
                unorm = float3(1.0, 0.0, 0.0);
            }
        }
    }
    return 1.0 / dot(normal, unorm);
}

static inline __attribute__((always_inline))
void clip_segment(thread const float4& plane, thread const float3& begin, thread float3& end)
{
    float3 segment = begin - end;
    float den = dot(plane.xyz, segment);
    if (den < 9.9999997473787516355514526367188e-05)
    {
        return;
    }
    float dist = (dot(plane.xyz, begin) - plane.w) / den;
    if ((dist < 9.9999997473787516355514526367188e-05) || (dist > 1.00010001659393310546875))
    {
        return;
    }
    end = begin + (segment * (-dist));
}

static inline __attribute__((always_inline))
float raymarch(thread float& _distance, thread const float& distance_adv, thread float3& from, thread const float3& direction, constant Params& params, texture3d<float> texture_sdf, sampler texture_sampler)
{
    float3 cell_size = float3(1.0) / float3(int3(params.limits));
    float occlusion = 1.0;
    while (_distance > 0.5)
    {
        float advance = (texture_sdf.sample(texture_sampler, (from * cell_size), level(0.0)).x * 255.0) - 1.0;
        if (advance < 0.0)
        {
            occlusion = 0.0;
            break;
        }
        occlusion = fast::min(advance, occlusion);
        advance = fast::max(distance_adv, advance - mod(advance, distance_adv));
        from += (direction * advance);
        _distance -= advance;
    }
    return occlusion;
}

static inline __attribute__((always_inline))
bool compute_light_at_pos(thread const uint& index, thread const float3& pos, thread const float3& normal, thread float3& light, thread float3& light_dir, constant Params& params, texture3d<float> texture_sdf, sampler texture_sampler, constant Lights& lights)
{
    uint param = index;
    float3 param_1 = pos;
    float param_2;
    float3 param_3;
    bool _1603 = compute_light_vector(param, param_1, param_2, param_3, params, lights);
    float attenuation = param_2;
    float3 light_pos = param_3;
    if (!_1603)
    {
        return false;
    }
    light_dir = fast::normalize(pos - light_pos);
    bool _1616 = attenuation < 0.00999999977648258209228515625;
    bool _1631;
    if (!_1616)
    {
        bool _1623 = length(normal) > 0.20000000298023223876953125;
        bool _1630;
        if (_1623)
        {
            _1630 = dot(normal, light_dir) >= 0.0;
        }
        else
        {
            _1630 = _1623;
        }
        _1631 = _1630;
    }
    else
    {
        _1631 = _1616;
    }
    if (_1631)
    {
        return false;
    }
    if (lights.data[index].has_shadow != 0u)
    {
        float3 param_4 = light_dir;
        float distance_adv = get_normal_advance(param_4);
        float3 to = pos;
        if (length(normal) > 0.20000000298023223876953125)
        {
            to += ((normal * distance_adv) * 0.5099999904632568359375);
        }
        else
        {
            to -= (sign(light_dir) * 0.449999988079071044921875);
        }
        float4 param_5 = select(float4(-1.0, 0.0, 0.0, 0.0), float4(1.0, 0.0, 0.0, float(params.limits[0u] - 1)), bool4(light_dir.x < 0.0));
        float3 param_6 = to;
        float3 param_7 = light_pos;
        clip_segment(param_5, param_6, param_7);
        light_pos = param_7;
        float4 param_8 = select(float4(0.0, -1.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, float(params.limits[1u] - 1)), bool4(light_dir.y < 0.0));
        float3 param_9 = to;
        float3 param_10 = light_pos;
        clip_segment(param_8, param_9, param_10);
        light_pos = param_10;
        float4 param_11 = select(float4(0.0, 0.0, -1.0, 0.0), float4(0.0, 0.0, 1.0, float(params.limits[2u] - 1)), bool4(light_dir.z < 0.0));
        float3 param_12 = to;
        float3 param_13 = light_pos;
        clip_segment(param_11, param_12, param_13);
        light_pos = param_13;
        float _distance = length(to - light_pos);
        if (_distance < 0.100000001490116119384765625)
        {
            return false;
        }
        _distance += (distance_adv - mod(_distance, distance_adv));
        light_pos = to - (light_dir * _distance);
        float param_14 = _distance;
        float param_15 = distance_adv;
        float3 param_16 = light_pos;
        float3 param_17 = light_dir;
        float _1753 = raymarch(param_14, param_15, param_16, param_17, params, texture_sdf, texture_sampler);
        float occlusion = _1753;
        if (occlusion == 0.0)
        {
            return false;
        }
        attenuation *= occlusion;
    }
    light = (float3(lights.data[index].color) * attenuation) * lights.data[index].energy;
    return true;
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
bool compute_area_light(thread const uint& index, thread const float3& pos, thread float3& normal, thread float3& light, constant Params& params, sampler texture_sampler, constant Lights& lights, texture2d<float> area_light_atlas)
{
    float EPSILON = 1.0000000116860974230803549289703e-07;
    float3 area_width = lights.data[index].area_width.xyz;
    float3 area_height = lights.data[index].area_height.xyz;
    float3 area_direction = float3(lights.data[index].direction);
    float3 vertex0 = pos;
    bool _1796 = dot(area_width, area_width) < EPSILON;
    bool _1805;
    if (!_1796)
    {
        _1805 = dot(area_height, area_height) < EPSILON;
    }
    else
    {
        _1805 = _1796;
    }
    if (_1805)
    {
        return false;
    }
    if (dot(area_direction, vertex0 - float3(lights.data[index].position)) <= 0.0)
    {
        return false;
    }
    float a_len = length(area_width);
    float b_len = length(area_height);
    float3 area_width_norm = fast::normalize(area_width);
    float3 area_height_norm = fast::normalize(area_height);
    float a_half_len = a_len / 2.0;
    float b_half_len = b_len / 2.0;
    float3 light_center = float3(lights.data[index].position);
    float3 light_to_vert = vertex0 - light_center;
    float3 pos_local_to_light = float3(dot(light_to_vert, area_width_norm), dot(light_to_vert, area_height_norm), dot(light_to_vert, -area_direction));
    float3 closest_point_local_to_light = float3(fast::clamp(pos_local_to_light.x, -a_half_len, a_half_len), fast::clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0.0);
    float3 closest_point_on_light = (light_center + (area_width_norm * closest_point_local_to_light.x)) + (area_height_norm * closest_point_local_to_light.y);
    float dist = length(closest_point_on_light - vertex0);
    float light_length = fast::max(1.0 / params.cell_size, dist);
    if (light_length >= lights.data[index].radius)
    {
        return false;
    }
    float param = light_length * params.cell_size;
    float param_1 = 1.0 / (lights.data[index].radius * params.cell_size);
    float param_2 = lights.data[index].attenuation;
    float attenuation = (((get_omni_attenuation(param, param_1, param_2) * light_length) * light_length) * params.cell_size) * params.cell_size;
    if (attenuation < 0.00999999977648258209228515625)
    {
        return false;
    }
    float3 h_area_width = area_width / float3(2.0);
    float3 h_area_height = area_height / float3(2.0);
    spvUnsafeArray<float3, 4> points;
    points[0] = (((float3(lights.data[index].position) - h_area_width) - h_area_height) - vertex0) * params.cell_size;
    points[1] = (((float3(lights.data[index].position) + h_area_width) - h_area_height) - vertex0) * params.cell_size;
    points[2] = (((float3(lights.data[index].position) + h_area_width) + h_area_height) - vertex0) * params.cell_size;
    points[3] = (((float3(lights.data[index].position) - h_area_width) + h_area_height) - vertex0) * params.cell_size;
    if (dot(normal, normal) < 0.039999999105930328369140625)
    {
        normal = -area_direction;
    }
    float3 light_tex_color = float3(1.0);
    float3 param_3 = normal;
    spvUnsafeArray<float3, 4> param_4 = points;
    float4 param_5 = lights.data[index].area_projector_rect;
    float param_6 = lights.data[index].cos_spot_angle;
    float param_7;
    float3 param_8;
    ltc_evaluate_diff(param_3, param_4, param_5, param_6, area_light_atlas, texture_sampler, param_7, param_8);
    float ltc = param_7;
    light_tex_color = param_8;
    float3 ltc_diffuse = light_tex_color * ltc;
    light = ((float3(lights.data[index].color) * ltc_diffuse) * attenuation) * lights.data[index].energy;
    return true;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant Params& params [[buffer(2)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos_xy = int2(gl_GlobalInvocationID.xy);
    if (any(pos_xy >= params.rect_size))
    {
        return;
    }
    int2 uv_xy = pos_xy;
    if (params.flip_x != 0u)
    {
        uv_xy.x = (params.rect_size.x - pos_xy.x) - 1;
    }
    if (params.flip_y != 0u)
    {
        uv_xy.y = (params.rect_size.y - pos_xy.y) - 1;
    }
    spvImageFence(spvDescriptorSet0.depth);
    float z = params.z_base + (spvDescriptorSet0.depth.read(uint2(uv_xy)).x * params.z_sign);
    int3 pos = ((int3(params.x_dir) * int3(params.rect_pos.x + pos_xy.x)) + (int3(params.y_dir) * int3(params.rect_pos.y + pos_xy.y))) + (abs(int3(params.z_dir)) * int3(int(z)));
    float3 normal = fast::normalize((spvDescriptorSet0.source_normal.read(uint2(uv_xy)).xyz * 2.0) - float3(1.0));
    normal = (((float3(int3(params.x_dir)) * normal.x) * ((params.flip_x != 0u) ? (-1.0) : 1.0)) + ((float3(int3(params.y_dir)) * normal.y) * ((params.flip_y != 0u) ? (-1.0) : 1.0))) - (float3(int3(params.z_dir)) * normal.z);
    float4 albedo = spvDescriptorSet0.source_albedo.read(uint2(uv_xy));
    float3 accum = float3(0.0);
    float3 light;
    float3 light_dir;
    float3 light_1;
    for (uint i = 0u; i < params.light_count; i++)
    {
        if ((*spvDescriptorSet0.lights).data[i].type != 3u)
        {
            uint param = i;
            float3 param_1 = float3(pos) * params.pos_multiplier;
            float3 param_2 = normal;
            float3 param_3 = light;
            float3 param_4 = light_dir;
            bool _2214 = compute_light_at_pos(param, param_1, param_2, param_3, param_4, params, spvDescriptorSet0.texture_sdf, spvDescriptorSet0.texture_sampler, (*spvDescriptorSet0.lights));
            light = param_3;
            light_dir = param_4;
            if (!_2214)
            {
                continue;
            }
            light *= albedo.xyz;
            accum += (light * fast::max(0.0, dot(normal, -light_dir)));
        }
        else
        {
            uint param_5 = i;
            float3 param_6 = float3(pos) * params.pos_multiplier;
            float3 param_7 = normal;
            float3 param_8 = light_1;
            bool _2248 = compute_area_light(param_5, param_6, param_7, param_8, params, spvDescriptorSet0.texture_sampler, (*spvDescriptorSet0.lights), spvDescriptorSet1.area_light_atlas);
            light_1 = param_8;
            if (!_2248)
            {
                continue;
            }
            light_1 *= albedo.xyz;
            accum += light_1;
        }
    }
    spvImageFence(spvDescriptorSet0.emission);
    accum += spvDescriptorSet0.emission.read(uint2(uv_xy)).xyz;
    spvDescriptorSet0.emission.write(float4(accum, albedo.w), uint2(uv_xy));
    spvDescriptorSet0.depth.write(float4(z), uint2(uv_xy));
}

