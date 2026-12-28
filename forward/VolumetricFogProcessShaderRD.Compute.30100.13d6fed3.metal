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

// Implementation of the unsigned GLSL findMSB() function
template<typename T>
inline T spvFindUMSB(T x)
{
    return select(clz(T(0)) - (clz(x) + T(1)), T(-1), x == T(0));
}

template <typename ImageT>
void spvImageFence(ImageT img) { img.fence(); }

struct DirectionalLightData
{
    packed_float3 direction;
    float energy;
    packed_float3 color;
    float size;
    float specular;
    uint mask;
    float softshadow_angle;
    float soft_shadow_scale;
    uint blend_splits;
    float shadow_opacity;
    float fade_from;
    float fade_to;
    uint2 pad;
    uint bake_mode;
    float volumetric_fog_energy;
    float4 shadow_bias;
    float4 shadow_normal_bias;
    float4 shadow_transmittance_bias;
    float4 shadow_z_range;
    float4 shadow_soft_reach;
    float4 shadow_split_offsets;
    float4x4 shadow_matrix1;
    float4x4 shadow_matrix2;
    float4x4 shadow_matrix3;
    float4x4 shadow_matrix4;
    float2 uv_scale1;
    float2 uv_scale2;
    float2 uv_scale3;
    float2 uv_scale4;
    float4 projector_rect;
    float4 projector_u;
    float4 projector_v;
    float4 volume_shadow_u;
    float4 volume_shadow_v;
    float4 volume_shadow_w;
    float4 smoke_shadow_u;
    float4 smoke_shadow_v;
    float4 smoke_shadow_w;
    float4 smoke_shadow_params;
};

struct DirectionalLights
{
    DirectionalLightData data[8];
};

struct Params
{
    float2 fog_frustum_size_begin;
    float2 fog_frustum_size_end;
    float fog_frustum_end;
    float ambient_inject;
    float z_far;
    int filter_axis;
    packed_float3 ambient_color;
    float sky_contribution;
    packed_int3 fog_volume_size;
    uint directional_light_count;
    packed_float3 base_emission;
    float base_density;
    packed_float3 base_scattering;
    float phase_g;
    float detail_spread;
    float gi_inject;
    uint max_voxel_gi_instances;
    uint cluster_type_size;
    float2 screen_size;
    uint cluster_shift;
    uint cluster_width;
    uint max_cluster_element_count_div_32;
    uint use_temporal_reprojection;
    uint temporal_frame;
    float temporal_blend;
    float2 sky_border_size;
    uint ground_ambient;
    float pixel_reach;
    float sky_radiance_scale;
    float pad0;
    float pad1;
    float pad2;
    float3x4 cam_rotation;
    float4x4 to_prev_view;
    float3x3 radiance_inverse_xform;
};

struct ClusterBuffer
{
    uint data[1];
};

struct LightData
{
    packed_float3 position;
    float inv_radius;
    packed_float3 direction;
    float size;
    packed_float3 color;
    float attenuation;
    packed_float3 area_width;
    float cone_attenuation;
    packed_float3 area_height;
    float cone_angle;
    float specular_amount;
    float shadow_opacity;
    float pad[2];
    float4 atlas_rect;
    float4x4 shadow_matrix;
    float shadow_bias;
    float shadow_normal_bias;
    float transmittance_bias;
    float soft_shadow_size;
    float soft_shadow_scale;
    uint mask;
    float volumetric_fog_energy;
    uint bake_mode;
    float4 projector_rect;
};

struct OmniLights
{
    LightData data[1];
};

struct SpotLights
{
    LightData data[1];
};

struct AreaLights
{
    LightData data[1];
};

struct VoxelGIData
{
    float4x4 xform;
    packed_float3 bounds;
    float dynamic_range;
    float bias0;
    float normal_bias;
    uint blend_ambient;
    uint mipmaps;
    packed_float3 pad;
    float exposure_normalization;
};

struct VoxelGIs
{
    VoxelGIData data[8];
};

struct SDFVoxelGICascadeData
{
    packed_float3 position;
    float to_probe;
    packed_int3 probe_world_offset;
    float to_cell;
    packed_float3 pad;
    float exposure_normalization;
};

struct SDFGI
{
    packed_float3 grid_size;
    uint max_cascades;
    uint use_occlusion;
    int probe_axis_size;
    float probe_to_uvw;
    float normal_bias;
    packed_float3 lightprobe_tex_pixel_size;
    float energy;
    packed_float3 lightprobe_uv_offset;
    float y_mult;
    packed_float3 occlusion_clamp;
    uint pad3;
    packed_float3 occlusion_renormalize;
    uint pad4;
    packed_float3 cascade_probe_size;
    uint pad5;
    SDFVoxelGICascadeData cascades[8];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> shadow_atlas [[id(0)]];
    texture2d<float> directional_shadow_atlas [[id(1)]];
    const device OmniLights* __restrict omni_lights [[id(2)]];
    const device SpotLights* __restrict spot_lights [[id(3)]];
    const device AreaLights* __restrict area_lights [[id(4)]];
    constant DirectionalLights* directional_lights [[id(5)]];
    const device ClusterBuffer* __restrict cluster_buffer [[id(6)]];
    sampler linear_sampler [[id(7)]];
    texture3d<float, access::write> density_map [[id(8)]];
    sampler shadow_sampler [[id(9)]];
    constant VoxelGIs* voxel_gi_instances [[id(10)]];
    array<texture3d<float>, 8> voxel_gi_textures [[id(11)]];
    sampler linear_sampler_with_mipmaps [[id(19)]];
    constant Params* params [[id(20)]];
    texture3d<float> prev_density_texture [[id(21)]];
    texture3d<uint, access::read_write> density_only_map [[id(22)]];
    texture3d<uint, access::read_write> light_only_map [[id(23)]];
    texture3d<uint, access::read_write> emissive_only_map [[id(24)]];
    texture2d<float> sky_texture [[id(25)]];
    texture2d<float> area_light_atlas [[id(26)]];
    texture2d<float> decal_atlas_srgb [[id(27)]];
    texture3d<float, access::write> light_cache [[id(28)]];
};

struct spvDescriptorSetBuffer1
{
    constant SDFGI* sdfgi [[id(0)]];
    texture2d_array<float> sdfgi_ambient_texture [[id(1)]];
    texture3d<float> sdfgi_occlusion_texture [[id(2)]];
};

constant spvUnsafeArray<float3, 16> _1873 = spvUnsafeArray<float3, 16>({ float3(0.5, 0.3333333432674407958984375, 0.20000000298023223876953125), float3(0.25, 0.666666686534881591796875, 0.4000000059604644775390625), float3(0.75, 0.111111111938953399658203125, 0.60000002384185791015625), float3(0.125, 0.4444444477558135986328125, 0.800000011920928955078125), float3(0.625, 0.77777779102325439453125, 0.039999999105930328369140625), float3(0.375, 0.22222222387790679931640625, 0.23999999463558197021484375), float3(0.875, 0.5555555820465087890625, 0.439999997615814208984375), float3(0.0625, 0.888888895511627197265625, 0.63999998569488525390625), float3(0.5625, 0.0370370410382747650146484375, 0.839999973773956298828125), float3(0.3125, 0.3703703582286834716796875, 0.07999999821186065673828125), float3(0.8125, 0.703703701496124267578125, 0.2800000011920928955078125), float3(0.1875, 0.1481481492519378662109375, 0.4799999892711639404296875), float3(0.6875, 0.481481492519378662109375, 0.680000007152557373046875), float3(0.4375, 0.8148148059844970703125, 0.87999999523162841796875), float3(0.9375, 0.2592592537403106689453125, 0.119999997317790985107421875), float3(0.03125, 0.59259259700775146484375, 0.319999992847442626953125) });

static inline __attribute__((always_inline))
float get_depth_at_pos(thread const float& cell_depth_size, thread const int& z, constant Params& params)
{
    float d = (float(z) * cell_depth_size) + (cell_depth_size * 0.5);
    d = powr(d, params.detail_spread);
    return params.fog_frustum_end * d;
}

static inline __attribute__((always_inline))
float3 fog_directional_projector(thread const uint& p_index, thread const float3& p_pos, thread float3& r_beam, constant DirectionalLights& directional_lights, texture2d<float> decal_atlas_srgb, sampler linear_sampler)
{
    r_beam = float3(1.0);
    float4 rect = directional_lights.data[p_index].projector_rect;
    if (all(rect == float4(0.0)))
    {
        return float3(1.0);
    }
    float2 uv = float2(dot(float4(p_pos, 1.0), directional_lights.data[p_index].projector_u), dot(float4(p_pos, 1.0), directional_lights.data[p_index].projector_v));
    bool _1412 = any(uv < float2(0.0));
    bool _1419;
    if (!_1412)
    {
        _1419 = any(uv > float2(1.0));
    }
    else
    {
        _1419 = _1412;
    }
    if (_1419)
    {
        return float3(1.0);
    }
    float4 proj = decal_atlas_srgb.sample(linear_sampler, ((uv * rect.zw) + rect.xy), level(0.0));
    float3 t = proj.xyz * proj.w;
    r_beam = t;
    if (abs((proj.w * 255.0) - 254.0) < 0.25)
    {
        float3 tau = ((float3(1.0) / fast::max(proj.xyz, float3(0.001000000047497451305389404296875))) - float3(1.0)) / float3(0.11249999701976776123046875);
        r_beam = exp(-tau) * proj.w;
    }
    return t;
}

static inline __attribute__((always_inline))
float3 safe_normalize(thread const float3& v)
{
    float length_squared = dot(v, v);
    float3 _1607;
    if (length_squared > 9.9999999600419720025001879548654e-13)
    {
        _1607 = v * rsqrt(length_squared);
    }
    else
    {
        _1607 = float3(0.0);
    }
    return _1607;
}

static inline __attribute__((always_inline))
float henyey_greenstein(thread const float& cos_theta, thread const float& g)
{
    return (0.079577468335628509521484375 * (1.0 - (g * g))) / powr((1.0 + (g * g)) - ((2.0 * g) * cos_theta), 1.5);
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
    float2 _176;
    if (n.z >= 0.0)
    {
        _176 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _176 = oct_wrap(param);
    }
    n.x = _176.x;
    n.y = _176.y;
    float3 _191 = n;
    float2 _196 = (_191.xy * 0.5) + float2(0.5);
    n.x = _196.x;
    n.y = _196.y;
    return n.xy;
}

static inline __attribute__((always_inline))
float2 vec3_to_oct_with_border(thread const float3& n, thread const float2& border_size)
{
    float3 param = n;
    float2 _208 = vec3_to_oct(param);
    float2 uv = _208;
    return (uv * border_size.y) + float2(border_size.x);
}

static inline __attribute__((always_inline))
void cluster_get_item_range(thread const uint& p_offset, thread uint& item_min, thread uint& item_max, thread uint& item_from, thread uint& item_to, const device ClusterBuffer& __restrict cluster_buffer)
{
    uint item_min_max = cluster_buffer.data[p_offset];
    item_min = item_min_max & 65535u;
    item_max = item_min_max >> uint(16);
    item_from = item_min >> uint(5);
    uint _1546;
    if (item_max == 0u)
    {
        _1546 = 0u;
    }
    else
    {
        _1546 = ((item_max - 1u) >> uint(5)) + 1u;
    }
    item_to = _1546;
}

static inline __attribute__((always_inline))
uint cluster_get_range_clip_mask(thread const uint& i, thread const uint& z_min, thread const uint& z_max)
{
    int local_min = clamp(int(z_min) - (int(i) * 32), 0, 31);
    int mask_width = min((int(z_max) - int(z_min)), (32 - local_min));
    return insert_bits(0u, 4294967295u, uint(local_min), uint(mask_width));
}

static inline __attribute__((always_inline))
float get_omni_attenuation(thread const float& dist, thread const float& inv_range, thread const float& decay)
{
    float nd = dist * inv_range;
    nd *= nd;
    nd *= nd;
    nd = fast::max(1.0 - nd, 0.0);
    nd *= nd;
    return nd * powr(fast::max(dist, 9.9999997473787516355514526367188e-05), -decay);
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    float3 fog_cell_size = float3(1.0) / float3(int3((*spvDescriptorSet0.params).fog_volume_size));
    int3 pos = int3(gl_GlobalInvocationID);
    if (any(pos >= int3((*spvDescriptorSet0.params).fog_volume_size)))
    {
        return;
    }
    float3 posf = float3(pos);
    float3 fog_unit_pos = (posf * fog_cell_size) + (fog_cell_size * 0.5);
    uint2 screen_pos = uint2(fog_unit_pos.xy * (*spvDescriptorSet0.params).screen_size);
    uint2 cluster_pos = screen_pos >> uint2((*spvDescriptorSet0.params).cluster_shift);
    uint cluster_offset = (((*spvDescriptorSet0.params).cluster_width * cluster_pos.y) + cluster_pos.x) * ((*spvDescriptorSet0.params).max_cluster_element_count_div_32 + 32u);
    fog_unit_pos.z = powr(fog_unit_pos.z, (*spvDescriptorSet0.params).detail_spread);
    float2 _1705 = ((fog_unit_pos.xy * 2.0) - float2(1.0)) * mix((*spvDescriptorSet0.params).fog_frustum_size_begin, (*spvDescriptorSet0.params).fog_frustum_size_end, float2(fog_unit_pos.z));
    float3 view_pos;
    view_pos.x = _1705.x;
    view_pos.y = _1705.y;
    view_pos.z = (-(*spvDescriptorSet0.params).fog_frustum_end) * fog_unit_pos.z;
    view_pos.y = -view_pos.y;
    float4 reprojected_density = float4(0.0);
    float reproject_amount = 0.0;
    if ((*spvDescriptorSet0.params).use_temporal_reprojection != 0u)
    {
        float3 prev_view = ((*spvDescriptorSet0.params).to_prev_view * float4(view_pos, 1.0)).xyz;
        prev_view.y = -prev_view.y;
        prev_view.z /= (-(*spvDescriptorSet0.params).fog_frustum_end);
        float _1757 = prev_view.z;
        float3 _1760 = prev_view;
        float2 _1762 = _1760.xy / mix((*spvDescriptorSet0.params).fog_frustum_size_begin, (*spvDescriptorSet0.params).fog_frustum_size_end, float2(_1757));
        prev_view.x = _1762.x;
        prev_view.y = _1762.y;
        float3 _1767 = prev_view;
        float2 _1771 = (_1767.xy * 0.5) + float2(0.5);
        prev_view.x = _1771.x;
        prev_view.y = _1771.y;
        prev_view.z = powr(prev_view.z, 1.0 / (*spvDescriptorSet0.params).detail_spread);
        bool _1785 = all(prev_view > float3(0.0));
        bool _1791;
        if (_1785)
        {
            _1791 = all(prev_view < float3(1.0));
        }
        else
        {
            _1791 = _1785;
        }
        if (_1791)
        {
            reprojected_density = spvDescriptorSet0.prev_density_texture.sample(spvDescriptorSet0.linear_sampler, prev_view, level(0.0));
            reproject_amount = (*spvDescriptorSet0.params).temporal_blend;
            fog_unit_pos = (posf * fog_cell_size) + (fog_cell_size * _1873[(*spvDescriptorSet0.params).temporal_frame]);
            screen_pos = uint2(fog_unit_pos.xy * (*spvDescriptorSet0.params).screen_size);
            cluster_pos = screen_pos >> uint2((*spvDescriptorSet0.params).cluster_shift);
            cluster_offset = (((*spvDescriptorSet0.params).cluster_width * cluster_pos.y) + cluster_pos.x) * ((*spvDescriptorSet0.params).max_cluster_element_count_div_32 + 32u);
            fog_unit_pos.z = powr(fog_unit_pos.z, (*spvDescriptorSet0.params).detail_spread);
            float2 _1925 = ((fog_unit_pos.xy * 2.0) - float2(1.0)) * mix((*spvDescriptorSet0.params).fog_frustum_size_begin, (*spvDescriptorSet0.params).fog_frustum_size_end, float2(fog_unit_pos.z));
            view_pos.x = _1925.x;
            view_pos.y = _1925.y;
            view_pos.z = (-(*spvDescriptorSet0.params).fog_frustum_end) * fog_unit_pos.z;
            view_pos.y = -view_pos.y;
        }
    }
    uint cluster_z = uint(fast::clamp((abs(view_pos.z) / (*spvDescriptorSet0.params).z_far) * 32.0, 0.0, 31.0));
    float3 total_light = float3(0.0);
    float total_density = (*spvDescriptorSet0.params).base_density;
    spvImageFence(spvDescriptorSet0.density_only_map);
    uint local_density = spvDescriptorSet0.density_only_map.read(uint3(pos)).x;
    total_density += (float(int(local_density)) / 65536.0);
    total_density = fast::max(0.0, total_density);
    spvImageFence(spvDescriptorSet0.light_only_map);
    uint scattering_u = spvDescriptorSet0.light_only_map.read(uint3(pos)).x;
    float3 scattering = float3(float(scattering_u >> uint(21)), float((scattering_u << uint(11)) >> uint(21)), float(scattering_u % 1024u)) / float3(2047.0, 2047.0, 1023.0);
    scattering += (float3((*spvDescriptorSet0.params).base_scattering) * (*spvDescriptorSet0.params).base_density);
    spvImageFence(spvDescriptorSet0.emissive_only_map);
    uint emission_u = spvDescriptorSet0.emissive_only_map.read(uint3(pos)).x;
    float3 emission = float3(float(emission_u >> uint(21)), float((emission_u << uint(11)) >> uint(21)), float(emission_u % 1024u)) / float3(511.0, 511.0, 255.0);
    emission += (float3((*spvDescriptorSet0.params).base_emission) * (*spvDescriptorSet0.params).base_density);
    float param = fog_cell_size.z;
    int param_1 = pos.z + 1;
    float cell_depth_size = abs(view_pos.z - get_depth_at_pos(param, param_1, (*spvDescriptorSet0.params)));
    bool _2049 = total_density > 4.9999998736893758177757263183594e-05;
    bool _2059;
    if (!_2049)
    {
        _2059 = length(view_pos) < (*spvDescriptorSet0.params).pixel_reach;
    }
    else
    {
        _2059 = _2049;
    }
    if (_2059)
    {
        float3 param_4;
        float4 pssm_coord;
        float z_range;
        for (uint i = 0u; i < (*spvDescriptorSet0.params).directional_light_count; i++)
        {
            if ((*spvDescriptorSet0.directional_lights).data[i].volumetric_fog_energy > 0.001000000047497451305389404296875)
            {
                float3 shadow_attenuation = float3(1.0);
                uint param_2 = i;
                float3 param_3 = view_pos;
                float3 _2086 = fog_directional_projector(param_2, param_3, param_4, (*spvDescriptorSet0.directional_lights), spvDescriptorSet0.decal_atlas_srgb, spvDescriptorSet0.linear_sampler);
                float3 beam = param_4;
                float3 projector = _2086;
                float3 light_energy = (float3((*spvDescriptorSet0.directional_lights).data[i].color) * (*spvDescriptorSet0.directional_lights).data[i].energy) * (*spvDescriptorSet0.directional_lights).data[i].volumetric_fog_energy;
                total_light += (((projector - beam) * light_energy) * 0.079577468335628509521484375);
                if ((*spvDescriptorSet0.directional_lights).data[i].shadow_opacity > 0.001000000047497451305389404296875)
                {
                    float depth_z = -view_pos.z;
                    float3 light_dir = float3((*spvDescriptorSet0.directional_lights).data[i].direction);
                    float4 v = float4(view_pos, 1.0);
                    if (depth_z < (*spvDescriptorSet0.directional_lights).data[i].shadow_split_offsets.x)
                    {
                        pssm_coord = (*spvDescriptorSet0.directional_lights).data[i].shadow_matrix1 * v;
                        pssm_coord /= float4(pssm_coord.w);
                        z_range = (*spvDescriptorSet0.directional_lights).data[i].shadow_z_range.x;
                    }
                    else
                    {
                        if (depth_z < (*spvDescriptorSet0.directional_lights).data[i].shadow_split_offsets.y)
                        {
                            pssm_coord = (*spvDescriptorSet0.directional_lights).data[i].shadow_matrix2 * v;
                            pssm_coord /= float4(pssm_coord.w);
                            z_range = (*spvDescriptorSet0.directional_lights).data[i].shadow_z_range.y;
                        }
                        else
                        {
                            if (depth_z < (*spvDescriptorSet0.directional_lights).data[i].shadow_split_offsets.z)
                            {
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i].shadow_matrix3 * v;
                                pssm_coord /= float4(pssm_coord.w);
                                z_range = (*spvDescriptorSet0.directional_lights).data[i].shadow_z_range.z;
                            }
                            else
                            {
                                pssm_coord = (*spvDescriptorSet0.directional_lights).data[i].shadow_matrix4 * v;
                                pssm_coord /= float4(pssm_coord.w);
                                z_range = (*spvDescriptorSet0.directional_lights).data[i].shadow_z_range.w;
                            }
                        }
                    }
                    float depth = spvDescriptorSet0.directional_shadow_atlas.sample(spvDescriptorSet0.linear_sampler, pssm_coord.xy, level(0.0)).x;
                    float shadow = exp((fast::min(0.0, pssm_coord.z - depth) * z_range) * 10.0);
                    shadow = mix(shadow, 1.0, smoothstep((*spvDescriptorSet0.directional_lights).data[i].fade_from, (*spvDescriptorSet0.directional_lights).data[i].fade_to, view_pos.z));
                    shadow_attenuation = mix(float3(1.0 - (*spvDescriptorSet0.directional_lights).data[i].shadow_opacity), float3(1.0), float3(shadow));
                }
                float3 param_5 = view_pos;
                float3 param_6 = float3((*spvDescriptorSet0.directional_lights).data[i].direction);
                float param_7 = dot(safe_normalize(param_5), safe_normalize(param_6));
                float param_8 = (*spvDescriptorSet0.params).phase_g;
                total_light += (((((beam * shadow_attenuation) * float3((*spvDescriptorSet0.directional_lights).data[i].color)) * (*spvDescriptorSet0.directional_lights).data[i].energy) * henyey_greenstein(param_7, param_8)) * (*spvDescriptorSet0.directional_lights).data[i].volumetric_fog_energy);
            }
        }
        if ((*spvDescriptorSet0.params).ambient_inject > 0.0)
        {
            float3 isotropic = float3(0.0);
            float3 anisotropic = float3(0.0);
            if ((*spvDescriptorSet0.params).sky_contribution > 0.0)
            {
                float mip_bias = 2.0 + (total_density * 5.0);
                float3 param_9 = view_pos;
                float3 scatter_direction = ((*spvDescriptorSet0.params).radiance_inverse_xform * safe_normalize(param_9)) * sign((*spvDescriptorSet0.params).phase_g);
                float3 param_10 = float3(0.0, 1.0, 0.0);
                float2 param_11 = (*spvDescriptorSet0.params).sky_border_size;
                isotropic = spvDescriptorSet0.sky_texture.sample(spvDescriptorSet0.linear_sampler_with_mipmaps, vec3_to_oct_with_border(param_10, param_11), level(mip_bias)).xyz;
                float3 param_12 = scatter_direction;
                float2 param_13 = (*spvDescriptorSet0.params).sky_border_size;
                anisotropic = spvDescriptorSet0.sky_texture.sample(spvDescriptorSet0.linear_sampler_with_mipmaps, vec3_to_oct_with_border(param_12, param_13), level(mip_bias)).xyz;
                if ((*spvDescriptorSet0.params).ground_ambient != 0u)
                {
                    float3 param_14 = float3(0.0, -1.0, 0.0);
                    float2 param_15 = (*spvDescriptorSet0.params).sky_border_size;
                    float3 lower = spvDescriptorSet0.sky_texture.sample(spvDescriptorSet0.linear_sampler_with_mipmaps, vec3_to_oct_with_border(param_14, param_15), level(mip_bias)).xyz;
                    isotropic = (isotropic + lower) * 0.5;
                }
                isotropic *= (*spvDescriptorSet0.params).sky_radiance_scale;
                anisotropic *= (*spvDescriptorSet0.params).sky_radiance_scale;
            }
            total_light += (mix(float3((*spvDescriptorSet0.params).ambient_color), mix(isotropic, anisotropic, float3(abs((*spvDescriptorSet0.params).phase_g))), float3((*spvDescriptorSet0.params).sky_contribution)) * (*spvDescriptorSet0.params).ambient_inject);
        }
        uint cluster_omni_offset = cluster_offset;
        uint param_16 = (cluster_omni_offset + (*spvDescriptorSet0.params).max_cluster_element_count_div_32) + cluster_z;
        uint param_17;
        uint param_18;
        uint param_19;
        uint param_20;
        cluster_get_item_range(param_16, param_17, param_18, param_19, param_20, (*spvDescriptorSet0.cluster_buffer));
        uint item_min = param_17;
        uint item_max = param_18;
        uint item_from = param_19;
        uint item_to = param_20;
        for (uint i_1 = item_from; i_1 < item_to; i_1++)
        {
            uint mask = (*spvDescriptorSet0.cluster_buffer).data[cluster_omni_offset + i_1];
            uint param_21 = i_1;
            uint param_22 = item_min;
            uint param_23 = item_max;
            mask &= cluster_get_range_clip_mask(param_21, param_22, param_23);
            uint merged_mask = mask;
            while (merged_mask != 0u)
            {
                uint bit = uint(int(spvFindUMSB(merged_mask)));
                merged_mask &= uint(~(1 << int(bit)));
                uint light_index = (32u * i_1) + bit;
                float3 light_pos = float3((*spvDescriptorSet0.omni_lights).data[light_index].position);
                float d = distance(float3((*spvDescriptorSet0.omni_lights).data[light_index].position), view_pos);
                float shadow_attenuation_1 = 1.0;
                bool _2479 = (*spvDescriptorSet0.omni_lights).data[light_index].volumetric_fog_energy > 0.001000000047497451305389404296875;
                bool _2488;
                if (_2479)
                {
                    _2488 = (d * (*spvDescriptorSet0.omni_lights).data[light_index].inv_radius) < 1.0;
                }
                else
                {
                    _2488 = _2479;
                }
                if (_2488)
                {
                    float param_24 = d;
                    float param_25 = (*spvDescriptorSet0.omni_lights).data[light_index].inv_radius;
                    float param_26 = (*spvDescriptorSet0.omni_lights).data[light_index].attenuation;
                    float attenuation = get_omni_attenuation(param_24, param_25, param_26);
                    float3 light = float3((*spvDescriptorSet0.omni_lights).data[light_index].color);
                    if ((*spvDescriptorSet0.omni_lights).data[light_index].shadow_opacity > 0.001000000047497451305389404296875)
                    {
                        float4 uv_rect = (*spvDescriptorSet0.omni_lights).data[light_index].atlas_rect;
                        float2 flip_offset = float2((*spvDescriptorSet0.omni_lights).data[light_index].direction[0], (*spvDescriptorSet0.omni_lights).data[light_index].direction[1]);
                        float3 local_vert = ((*spvDescriptorSet0.omni_lights).data[light_index].shadow_matrix * float4(view_pos, 1.0)).xyz;
                        float shadow_len = length(local_vert);
                        float3 param_27 = local_vert;
                        float3 shadow_sample = safe_normalize(param_27);
                        if (shadow_sample.z >= 0.0)
                        {
                            float4 _2548 = uv_rect;
                            float2 _2550 = _2548.xy + flip_offset;
                            uv_rect.x = _2550.x;
                            uv_rect.y = _2550.y;
                        }
                        shadow_sample.z = 1.0 + abs(shadow_sample.z);
                        float3 pos_1 = float3(shadow_sample.xy / float2(shadow_sample.z), shadow_len - (*spvDescriptorSet0.omni_lights).data[light_index].shadow_bias);
                        pos_1.z *= (*spvDescriptorSet0.omni_lights).data[light_index].inv_radius;
                        pos_1.z = 1.0 - pos_1.z;
                        float3 _2586 = pos_1;
                        float2 _2590 = (_2586.xy * 0.5) + float2(0.5);
                        pos_1.x = _2590.x;
                        pos_1.y = _2590.y;
                        float3 _2597 = pos_1;
                        float2 _2602 = uv_rect.xy + (_2597.xy * uv_rect.zw);
                        pos_1.x = _2602.x;
                        pos_1.y = _2602.y;
                        float depth_1 = spvDescriptorSet0.shadow_atlas.sample(spvDescriptorSet0.linear_sampler, pos_1.xy, level(0.0)).x;
                        shadow_attenuation_1 = mix(1.0 - (*spvDescriptorSet0.omni_lights).data[light_index].shadow_opacity, 1.0, exp((fast::min(0.0, pos_1.z - depth_1) / (*spvDescriptorSet0.omni_lights).data[light_index].inv_radius) * 10.0));
                    }
                    float3 param_28 = light_pos - view_pos;
                    float3 param_29 = view_pos;
                    float param_30 = dot(safe_normalize(param_28), safe_normalize(param_29));
                    float param_31 = (*spvDescriptorSet0.params).phase_g;
                    total_light += ((((light * attenuation) * shadow_attenuation_1) * henyey_greenstein(param_30, param_31)) * (*spvDescriptorSet0.omni_lights).data[light_index].volumetric_fog_energy);
                }
            }
        }
        uint cluster_spot_offset = cluster_offset + (*spvDescriptorSet0.params).cluster_type_size;
        uint param_32 = (cluster_spot_offset + (*spvDescriptorSet0.params).max_cluster_element_count_div_32) + cluster_z;
        uint param_33;
        uint param_34;
        uint param_35;
        uint param_36;
        cluster_get_item_range(param_32, param_33, param_34, param_35, param_36, (*spvDescriptorSet0.cluster_buffer));
        uint item_min_1 = param_33;
        uint item_max_1 = param_34;
        uint item_from_1 = param_35;
        uint item_to_1 = param_36;
        float _2851;
        for (uint i_2 = item_from_1; i_2 < item_to_1; i_2++)
        {
            uint mask_1 = (*spvDescriptorSet0.cluster_buffer).data[cluster_spot_offset + i_2];
            uint param_37 = i_2;
            uint param_38 = item_min_1;
            uint param_39 = item_max_1;
            mask_1 &= cluster_get_range_clip_mask(param_37, param_38, param_39);
            uint merged_mask_1 = mask_1;
            while (merged_mask_1 != 0u)
            {
                uint bit_1 = uint(int(spvFindUMSB(merged_mask_1)));
                merged_mask_1 &= uint(~(1 << int(bit_1)));
                uint light_index_1 = (32u * i_2) + bit_1;
                float3 light_pos_1 = float3((*spvDescriptorSet0.spot_lights).data[light_index_1].position);
                float3 light_rel_vec = float3((*spvDescriptorSet0.spot_lights).data[light_index_1].position) - view_pos;
                float d_1 = length(light_rel_vec);
                float shadow_attenuation_2 = 1.0;
                bool _2756 = (*spvDescriptorSet0.spot_lights).data[light_index_1].volumetric_fog_energy > 0.001000000047497451305389404296875;
                bool _2765;
                if (_2756)
                {
                    _2765 = (d_1 * (*spvDescriptorSet0.spot_lights).data[light_index_1].inv_radius) < 1.0;
                }
                else
                {
                    _2765 = _2756;
                }
                if (_2765)
                {
                    float param_40 = d_1;
                    float param_41 = (*spvDescriptorSet0.spot_lights).data[light_index_1].inv_radius;
                    float param_42 = (*spvDescriptorSet0.spot_lights).data[light_index_1].attenuation;
                    float attenuation_1 = get_omni_attenuation(param_40, param_41, param_42);
                    float3 spot_dir = float3((*spvDescriptorSet0.spot_lights).data[light_index_1].direction);
                    float cone_angle = (*spvDescriptorSet0.spot_lights).data[light_index_1].cone_angle;
                    float3 param_43 = light_rel_vec;
                    float scos = fast::max(dot(-safe_normalize(param_43), spot_dir), cone_angle);
                    float spot_rim = fast::max(9.9999997473787516355514526367188e-05, (1.0 - scos) / (1.0 - cone_angle));
                    attenuation_1 *= (1.0 - powr(spot_rim, (*spvDescriptorSet0.spot_lights).data[light_index_1].cone_attenuation));
                    float3 light_1 = float3((*spvDescriptorSet0.spot_lights).data[light_index_1].color);
                    if ((*spvDescriptorSet0.spot_lights).data[light_index_1].shadow_opacity > 0.001000000047497451305389404296875)
                    {
                        float4 uv_rect_1 = (*spvDescriptorSet0.spot_lights).data[light_index_1].atlas_rect;
                        float4 v_1 = float4(view_pos, 1.0);
                        float4 splane = (*spvDescriptorSet0.spot_lights).data[light_index_1].shadow_matrix * v_1;
                        splane.z -= (*spvDescriptorSet0.spot_lights).data[light_index_1].shadow_bias;
                        if (abs(splane.w) > 9.9999999747524270787835121154785e-07)
                        {
                            _2851 = splane.w;
                        }
                        else
                        {
                            _2851 = (splane.w >= 0.0) ? 9.9999999747524270787835121154785e-07 : (-9.9999999747524270787835121154785e-07);
                        }
                        float safe_w = _2851;
                        splane /= float4(safe_w);
                        float3 pos_2 = float3((splane.xy * (*spvDescriptorSet0.spot_lights).data[light_index_1].atlas_rect.zw) + (*spvDescriptorSet0.spot_lights).data[light_index_1].atlas_rect.xy, splane.z);
                        float depth_2 = spvDescriptorSet0.shadow_atlas.sample(spvDescriptorSet0.linear_sampler, pos_2.xy, level(0.0)).x;
                        shadow_attenuation_2 = mix(1.0 - (*spvDescriptorSet0.spot_lights).data[light_index_1].shadow_opacity, 1.0, exp((fast::min(0.0, pos_2.z - depth_2) / (*spvDescriptorSet0.spot_lights).data[light_index_1].inv_radius) * 10.0));
                    }
                    float3 param_44 = light_rel_vec;
                    float3 param_45 = view_pos;
                    float param_46 = dot(safe_normalize(param_44), safe_normalize(param_45));
                    float param_47 = (*spvDescriptorSet0.params).phase_g;
                    total_light += ((((light_1 * attenuation_1) * shadow_attenuation_2) * henyey_greenstein(param_46, param_47)) * (*spvDescriptorSet0.spot_lights).data[light_index_1].volumetric_fog_energy);
                }
            }
        }
        uint cluster_area_offset = cluster_offset + ((*spvDescriptorSet0.params).cluster_type_size * 2u);
        uint param_48 = (cluster_area_offset + (*spvDescriptorSet0.params).max_cluster_element_count_div_32) + cluster_z;
        uint param_49;
        uint param_50;
        uint param_51;
        uint param_52;
        cluster_get_item_range(param_48, param_49, param_50, param_51, param_52, (*spvDescriptorSet0.cluster_buffer));
        uint item_min_2 = param_49;
        uint item_max_2 = param_50;
        uint item_from_2 = param_51;
        uint item_to_2 = param_52;
        spvUnsafeArray<float3, 4> light_points;
        float param_63;
        float3 param_64;
        for (uint i_3 = item_from_2; i_3 < item_to_2; i_3++)
        {
            uint mask_2 = (*spvDescriptorSet0.cluster_buffer).data[cluster_area_offset + i_3];
            uint param_53 = i_3;
            uint param_54 = item_min_2;
            uint param_55 = item_max_2;
            mask_2 &= cluster_get_range_clip_mask(param_53, param_54, param_55);
            uint merged_mask_2 = mask_2;
            while (merged_mask_2 != 0u)
            {
                uint bit_2 = uint(int(spvFindUMSB(merged_mask_2)));
                merged_mask_2 &= uint(~(1 << int(bit_2)));
                uint light_index_2 = (32u * i_3) + bit_2;
                float shadow_attenuation_3 = 1.0;
                float3 area_width = float3((*spvDescriptorSet0.area_lights).data[light_index_2].area_width);
                float3 area_height = float3((*spvDescriptorSet0.area_lights).data[light_index_2].area_height);
                float3 area_direction = float3((*spvDescriptorSet0.area_lights).data[light_index_2].direction);
                float EPSILON = 9.9999997473787516355514526367188e-05;
                bool _3031 = (*spvDescriptorSet0.area_lights).data[light_index_2].volumetric_fog_energy > 0.001000000047497451305389404296875;
                bool _3039;
                if (_3031)
                {
                    _3039 = dot(area_width, area_width) > EPSILON;
                }
                else
                {
                    _3039 = _3031;
                }
                bool _3047;
                if (_3039)
                {
                    _3047 = dot(area_height, area_height) > EPSILON;
                }
                else
                {
                    _3047 = _3039;
                }
                if (_3047)
                {
                    float a_len = length(area_width);
                    float b_len = length(area_height);
                    float3 area_width_norm = fast::normalize(area_width);
                    float3 area_height_norm = fast::normalize(area_height);
                    float a_half_len = a_len / 2.0;
                    float b_half_len = b_len / 2.0;
                    float3 light_center = float3((*spvDescriptorSet0.area_lights).data[light_index_2].position);
                    float3 light_to_vert = view_pos - light_center;
                    float3 pos_local_to_light = float3(dot(light_to_vert, area_width_norm), dot(light_to_vert, area_height_norm), dot(light_to_vert, -area_direction));
                    float3 closest_point_local_to_light = float3(fast::clamp(pos_local_to_light.x, -a_half_len, a_half_len), fast::clamp(pos_local_to_light.y, -b_half_len, b_half_len), 0.0);
                    float inv_center_range = (*spvDescriptorSet0.area_lights).data[light_index_2].cone_attenuation;
                    float3 closest_point_on_light = (light_center + (area_width_norm * closest_point_local_to_light.x)) + (area_height_norm * closest_point_local_to_light.y);
                    float3 light_rel_vec_1 = closest_point_on_light - view_pos;
                    float d_2 = length(light_rel_vec_1);
                    float3 light_vec = light_rel_vec_1 / float3(d_2);
                    if (d_2 < EPSILON)
                    {
                        light_vec = area_direction;
                    }
                    d_2 = fast::max(d_2, 1.0);
                    if ((d_2 * inv_center_range) < 1.0)
                    {
                        float param_56 = d_2;
                        float param_57 = (*spvDescriptorSet0.area_lights).data[light_index_2].inv_radius;
                        float param_58 = (*spvDescriptorSet0.area_lights).data[light_index_2].attenuation - 1.0;
                        float attenuation_2 = get_omni_attenuation(param_56, param_57, param_58);
                        float3 h_area_width = area_width / float3(2.0);
                        float3 h_area_height = area_height / float3(2.0);
                        light_points[0] = ((float3((*spvDescriptorSet0.area_lights).data[light_index_2].position) - h_area_width) - h_area_height) - view_pos;
                        light_points[1] = ((float3((*spvDescriptorSet0.area_lights).data[light_index_2].position) + h_area_width) - h_area_height) - view_pos;
                        light_points[2] = ((float3((*spvDescriptorSet0.area_lights).data[light_index_2].position) + h_area_width) + h_area_height) - view_pos;
                        light_points[3] = ((float3((*spvDescriptorSet0.area_lights).data[light_index_2].position) - h_area_width) + h_area_height) - view_pos;
                        float cutoff = smoothstep(0.0, 0.100000001490116119384765625, dot(area_direction, view_pos - float3((*spvDescriptorSet0.area_lights).data[light_index_2].position)));
                        float ltc_diffuse = 0.0;
                        float3 normal = light_vec;
                        float max_mipmap = (*spvDescriptorSet0.area_lights).data[light_index_2].cone_angle;
                        float3 texture_color = float3(1.0);
                        float3 param_59 = normal;
                        spvUnsafeArray<float3, 4> param_60 = light_points;
                        float4 param_61 = (*spvDescriptorSet0.area_lights).data[light_index_2].projector_rect;
                        float param_62 = max_mipmap;
                        ltc_evaluate_diff(param_59, param_60, param_61, param_62, spvDescriptorSet0.area_light_atlas, spvDescriptorSet0.linear_sampler_with_mipmaps, param_63, param_64);
                        ltc_diffuse = param_63;
                        texture_color = param_64;
                        attenuation_2 *= (ltc_diffuse * cutoff);
                        float3 light_color = float3((*spvDescriptorSet0.area_lights).data[light_index_2].color) * texture_color;
                        if ((*spvDescriptorSet0.area_lights).data[light_index_2].shadow_opacity > 0.001000000047497451305389404296875)
                        {
                            float4 uv_rect_2 = (*spvDescriptorSet0.area_lights).data[light_index_2].atlas_rect;
                            float3 local_vert_1 = ((*spvDescriptorSet0.area_lights).data[light_index_2].shadow_matrix * float4(view_pos, 1.0)).xyz;
                            float shadow_len_1 = length(local_vert_1);
                            float3 shadow_sample_1 = fast::normalize(local_vert_1);
                            shadow_sample_1.z = 1.0 + abs(shadow_sample_1.z);
                            float3 pos_3 = float3(shadow_sample_1.xy / float2(shadow_sample_1.z), shadow_len_1 - (*spvDescriptorSet0.area_lights).data[light_index_2].shadow_bias);
                            pos_3.z *= inv_center_range;
                            pos_3.z = 1.0 - pos_3.z;
                            float3 _3307 = pos_3;
                            float2 _3311 = (_3307.xy * 0.5) + float2(0.5);
                            pos_3.x = _3311.x;
                            pos_3.y = _3311.y;
                            float3 _3318 = pos_3;
                            float2 _3323 = uv_rect_2.xy + (_3318.xy * uv_rect_2.zw);
                            pos_3.x = _3323.x;
                            pos_3.y = _3323.y;
                            float depth_3 = spvDescriptorSet0.shadow_atlas.sample(spvDescriptorSet0.linear_sampler, pos_3.xy, level(0.0)).x;
                            shadow_attenuation_3 = mix(1.0 - (*spvDescriptorSet0.area_lights).data[light_index_2].shadow_opacity, 1.0, exp((fast::min(0.0, pos_3.z - depth_3) / inv_center_range) * 10.0));
                        }
                        float cos_theta = 0.0;
                        if (dot(light_rel_vec_1, light_rel_vec_1) > EPSILON)
                        {
                            cos_theta = dot(fast::normalize(light_rel_vec_1), fast::normalize(view_pos));
                        }
                        float param_65 = cos_theta;
                        float param_66 = (*spvDescriptorSet0.params).phase_g;
                        total_light += ((((light_color * attenuation_2) * shadow_attenuation_3) * henyey_greenstein(param_65, param_66)) * (*spvDescriptorSet0.area_lights).data[light_index_2].volumetric_fog_energy);
                    }
                }
            }
        }
        float3 world_pos = float3x3((*spvDescriptorSet0.params).cam_rotation[0].xyz, (*spvDescriptorSet0.params).cam_rotation[1].xyz, (*spvDescriptorSet0.params).cam_rotation[2].xyz) * view_pos;
        for (uint i_4 = 0u; i_4 < (*spvDescriptorSet0.params).max_voxel_gi_instances; i_4++)
        {
            float3 position = ((*spvDescriptorSet0.voxel_gi_instances).data[i_4].xform * float4(world_pos, 1.0)).xyz;
            if (all(bool2(all(position >= float3(0.0)), all(position < float3((*spvDescriptorSet0.voxel_gi_instances).data[i_4].bounds)))))
            {
                position /= float3((*spvDescriptorSet0.voxel_gi_instances).data[i_4].bounds);
                float4 light_2 = float4(0.0);
                for (uint j = 0u; j < (*spvDescriptorSet0.voxel_gi_instances).data[i_4].mipmaps; j++)
                {
                    float4 slight = spvDescriptorSet0.voxel_gi_textures[i_4].sample(spvDescriptorSet0.linear_sampler_with_mipmaps, position, level(float(j)));
                    float a = 1.0 - light_2.w;
                    light_2 += (slight * a);
                }
                float4 _3486 = light_2;
                float3 _3488 = _3486.xyz * (((*spvDescriptorSet0.voxel_gi_instances).data[i_4].dynamic_range * (*spvDescriptorSet0.params).gi_inject) * (*spvDescriptorSet0.voxel_gi_instances).data[i_4].exposure_normalization);
                light_2.x = _3488.x;
                light_2.y = _3488.y;
                light_2.z = _3488.z;
                total_light += light_2.xyz;
            }
        }
        float blend = -1.0;
        float3 ambient_total = float3(0.0);
        for (uint i_5 = 0u; i_5 < (*spvDescriptorSet1.sdfgi).max_cascades; i_5++)
        {
            float3 cascade_pos = (world_pos - float3((*spvDescriptorSet1.sdfgi).cascades[i_5].position)) * (*spvDescriptorSet1.sdfgi).cascades[i_5].to_probe;
            bool _3530 = any(cascade_pos < float3(0.0));
            bool _3539;
            if (!_3530)
            {
                _3539 = any(cascade_pos >= float3((*spvDescriptorSet1.sdfgi).cascade_probe_size));
            }
            else
            {
                _3539 = _3530;
            }
            if (_3539)
            {
                continue;
            }
            float3 base_pos = floor(cascade_pos);
            int3 probe_base_pos = int3(base_pos);
            float4 ambient_accum = float4(0.0);
            int3 tex_pos = int3(probe_base_pos.xy, int(i_5));
            tex_pos.x += (probe_base_pos.z * (*spvDescriptorSet1.sdfgi).probe_axis_size);
            for (uint j_1 = 0u; j_1 < 8u; j_1++)
            {
                int3 offset = (int3(int(j_1)) >> int3(0, 1, 2)) & int3(1);
                int3 probe_posi = probe_base_pos;
                probe_posi += offset;
                float3 probe_pos = float3(probe_posi);
                float3 probe_to_pos = cascade_pos - probe_pos;
                float3 trilinear = float3(1.0) - abs(probe_to_pos);
                float weight = (trilinear.x * trilinear.y) * trilinear.z;
                if ((*spvDescriptorSet1.sdfgi).use_occlusion != 0u)
                {
                    int3 occ_indexv = abs((int3((*spvDescriptorSet1.sdfgi).cascades[i_5].probe_world_offset) + probe_posi) & int3(1)) * int3(1, 2, 4);
                    float4 occ_mask = float4(int4(occ_indexv.x | occ_indexv.y) == int4(0, 1, 2, 3));
                    float3 occ_pos = fast::clamp(cascade_pos, probe_pos - float3((*spvDescriptorSet1.sdfgi).occlusion_clamp), probe_pos + float3((*spvDescriptorSet1.sdfgi).occlusion_clamp)) * (*spvDescriptorSet1.sdfgi).probe_to_uvw;
                    occ_pos.z += float(i_5);
                    if (occ_indexv.z != 0)
                    {
                        occ_pos.x += 1.0;
                    }
                    occ_pos *= float3((*spvDescriptorSet1.sdfgi).occlusion_renormalize);
                    float occlusion = dot(spvDescriptorSet1.sdfgi_occlusion_texture.sample(spvDescriptorSet0.linear_sampler, occ_pos, level(0.0)), occ_mask);
                    weight *= fast::max(occlusion, 0.00999999977648258209228515625);
                }
                int3 uvw = tex_pos;
                int3 _3688 = uvw;
                int2 _3690 = _3688.xy + offset.xy;
                uvw.x = _3690.x;
                uvw.y = _3690.y;
                uvw.x += (offset.z * (*spvDescriptorSet1.sdfgi).probe_axis_size);
                float3 ambient = spvDescriptorSet1.sdfgi_ambient_texture.read(uint2(uvw.xy), uint(uvw.z), 0).xyz;
                float4 _3723 = ambient_accum;
                float3 _3725 = _3723.xyz + ((ambient * weight) * (*spvDescriptorSet1.sdfgi).cascades[i_5].exposure_normalization);
                ambient_accum.x = _3725.x;
                ambient_accum.y = _3725.y;
                ambient_accum.z = _3725.z;
                ambient_accum.w += weight;
            }
            if (ambient_accum.w > 0.0)
            {
                float _3745 = ambient_accum.w;
                float4 _3746 = ambient_accum;
                float3 _3749 = _3746.xyz / float3(_3745);
                ambient_accum.x = _3749.x;
                ambient_accum.y = _3749.y;
                ambient_accum.z = _3749.z;
            }
            ambient_total = ambient_accum.xyz;
            break;
        }
        total_light += (ambient_total * (*spvDescriptorSet0.params).gi_inject);
    }
    spvDescriptorSet0.light_cache.write(float4(total_light, 0.0), uint3(pos));
    float4 final_density = float4((total_light * scattering) + emission, total_density);
    bool _3791 = any(isnan(reprojected_density));
    bool _3798;
    if (!_3791)
    {
        _3798 = any(isinf(reprojected_density));
    }
    else
    {
        _3798 = _3791;
    }
    bool is_reprojected_density_invalid = _3798;
    bool _3802 = any(isnan(final_density));
    bool _3809;
    if (!_3802)
    {
        _3809 = any(isinf(final_density));
    }
    else
    {
        _3809 = _3802;
    }
    bool is_final_density_invalid = _3809;
    if (is_final_density_invalid)
    {
        final_density = is_reprojected_density_invalid ? float4(0.0) : reprojected_density;
    }
    else
    {
        if (!is_reprojected_density_invalid)
        {
            final_density = mix(final_density, reprojected_density, float4(reproject_amount));
        }
    }
    final_density = fast::clamp(final_density, float4(0.0), float4(65504.0));
    spvDescriptorSet0.density_map.write(final_density, uint3(pos));
    spvDescriptorSet0.density_only_map.write(uint4(0u), uint3(pos));
    spvDescriptorSet0.light_only_map.write(uint4(0u), uint3(pos));
    spvDescriptorSet0.emissive_only_map.write(uint4(0u), uint3(pos));
}

