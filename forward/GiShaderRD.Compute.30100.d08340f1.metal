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

constant bool sc_use_full_projection_matrix_tmp [[function_constant(1)]];
constant bool sc_use_full_projection_matrix = is_function_constant_defined(sc_use_full_projection_matrix_tmp) ? sc_use_full_projection_matrix_tmp : false;

struct SceneData
{
    float4x4 inv_projection[2];
    float4x4 cam_transform;
    float4 eye_offset[2];
    int2 screen_size;
    float pad1;
    float pad2;
};

struct Params
{
    uint max_voxel_gi_instances;
    uint high_quality_vct;
    uint orthogonal;
    uint view_index;
    float4 proj_info;
    float z_near;
    float z_far;
    float pad2;
    float pad3;
};

struct ProbeCascadeData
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
    ProbeCascadeData cascades[8];
};

constant bool sc_use_vrs_tmp [[function_constant(2)]];
constant bool sc_use_vrs = is_function_constant_defined(sc_use_vrs_tmp) ? sc_use_vrs_tmp : false;
constant bool sc_half_res_tmp [[function_constant(0)]];
constant bool sc_half_res = is_function_constant_defined(sc_half_res_tmp) ? sc_half_res_tmp : false;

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

struct spvDescriptorSetBuffer0
{
    array<texture3d<float>, 8> sdf_cascades [[id(0)]];
    array<texture3d<float>, 8> light_cascades [[id(8)]];
    array<texture3d<float>, 8> aniso0_cascades [[id(16)]];
    array<texture3d<float>, 8> aniso1_cascades [[id(24)]];
    texture3d<float> occlusion_texture [[id(32)]];
    sampler linear_sampler [[id(33)]];
    sampler linear_sampler_with_mipmaps [[id(34)]];
    texture2d<float, access::write> ambient_buffer [[id(35)]];
    texture2d<float, access::write> reflection_buffer [[id(36)]];
    texture2d_array<float> lightprobe_texture [[id(37)]];
    texture2d<float> depth_buffer [[id(38)]];
    texture2d<float> normal_roughness_buffer [[id(39)]];
    texture2d<uint> voxel_gi_buffer [[id(40)]];
    constant SDFGI* sdfgi [[id(41)]];
    constant VoxelGIs* voxel_gi_instances [[id(42)]];
    array<texture3d<float>, 8> voxel_gi_textures [[id(43)]];
    constant SceneData* scene_data [[id(51)]];
    texture2d<uint> vrs_buffer [[id(52)]];
};

static inline __attribute__((always_inline))
float3 reconstruct_position(thread const int2& screen_pos, constant SceneData& scene_data, texture2d<float> depth_buffer, sampler linear_sampler, constant Params& params)
{
    if (sc_use_full_projection_matrix)
    {
        float2 _156 = ((float2(screen_pos) * 2.0) / float2(scene_data.screen_size)) - float2(1.0);
        float4 pos;
        pos.x = _156.x;
        pos.y = _156.y;
        pos.z = depth_buffer.read(uint2(screen_pos), 0).x;
        pos.w = 1.0;
        pos = scene_data.inv_projection[params.view_index] * pos;
        return pos.xyz / float3(pos.w);
    }
    else
    {
        float3 pos_1;
        pos_1.z = depth_buffer.read(uint2(screen_pos), 0).x;
        pos_1.z = (pos_1.z * 2.0) - 1.0;
        if (params.orthogonal != 0u)
        {
            pos_1.z = (-((pos_1.z * (params.z_far - params.z_near)) - (params.z_far + params.z_near))) / 2.0;
        }
        else
        {
            pos_1.z = ((2.0 * params.z_near) * params.z_far) / ((params.z_far + params.z_near) + (pos_1.z * (params.z_far - params.z_near)));
        }
        pos_1.z = -pos_1.z;
        float2 _276 = (float2(screen_pos) * params.proj_info.xy) + params.proj_info.zw;
        pos_1.x = _276.x;
        pos_1.y = _276.y;
        if (!(params.orthogonal != 0u))
        {
            float _288 = pos_1.z;
            float3 _289 = pos_1;
            float2 _291 = _289.xy * _288;
            pos_1.x = _291.x;
            pos_1.y = _291.y;
        }
        pos_1.y = -pos_1.y;
        return pos_1;
    }
}

static inline __attribute__((always_inline))
float4 fetch_normal_and_roughness(thread const int2& pos, sampler linear_sampler, texture2d<float> normal_roughness_buffer)
{
    float4 normal_roughness = normal_roughness_buffer.read(uint2(pos), 0);
    float4 _1375 = normal_roughness;
    float3 _1380 = fast::normalize((_1375.xyz * 2.0) - float3(1.0));
    normal_roughness.x = _1380.x;
    normal_roughness.y = _1380.y;
    normal_roughness.z = _1380.z;
    return normal_roughness;
}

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
    float2 _106;
    if (n.z >= 0.0)
    {
        _106 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _106 = octahedron_wrap(param);
    }
    n.x = _106.x;
    n.y = _106.y;
    float3 _121 = n;
    float2 _126 = (_121.xy * 0.5) + float2(0.5);
    n.x = _126.x;
    n.y = _126.y;
    return n.xy;
}

static inline __attribute__((always_inline))
void sdfvoxel_gi_process(thread const uint& cascade, thread float3& cascade_pos, thread const float3& cam_pos, thread const float3& cam_normal, thread const float3& cam_specular_normal, thread const float& roughness, thread float3& diffuse_light, thread float3& specular_light, sampler linear_sampler, constant SDFGI& sdfgi, texture3d<float> occlusion_texture, texture2d_array<float> lightprobe_texture)
{
    cascade_pos += (cam_normal * sdfgi.normal_bias);
    float3 base_pos = floor(cascade_pos);
    int3 probe_base_pos = int3(base_pos);
    float4 diffuse_accum = float4(0.0);
    int3 tex_pos = int3(probe_base_pos.xy, int(cascade));
    tex_pos.x += (probe_base_pos.z * sdfgi.probe_axis_size);
    int3 _345 = tex_pos;
    int2 _352 = (_345.xy * int2(8)) + int2(1);
    tex_pos.x = _352.x;
    tex_pos.y = _352.y;
    float3 param = cam_normal;
    float2 _362 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_362 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 param_1 = cam_specular_normal;
    float2 _378 = octahedron_encode(param_1);
    float3 specular_posf = (float3(tex_pos) + float3(_378 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 specular_accum = float3(0.0);
    float4 light_accum = float4(0.0);
    float weight_accum = 0.0;
    for (uint j = 0u; j < 8u; j++)
    {
        int3 offset = (int3(int(j)) >> int3(0, 1, 2)) & int3(1);
        int3 probe_posi = probe_base_pos;
        probe_posi += offset;
        float3 probe_pos = float3(probe_posi);
        float3 probe_to_pos = cascade_pos - probe_pos;
        float3 probe_dir = fast::normalize(-probe_to_pos);
        float3 trilinear = float3(1.0) - abs(probe_to_pos);
        float weight = ((trilinear.x * trilinear.y) * trilinear.z) * fast::max(0.004999999888241291046142578125, dot(cam_normal, probe_dir));
        if (sdfgi.use_occlusion != 0u)
        {
            int3 occ_indexv = abs((int3(sdfgi.cascades[cascade].probe_world_offset) + probe_posi) & int3(1)) * int3(1, 2, 4);
            float4 occ_mask = float4(int4(occ_indexv.x | occ_indexv.y) == int4(0, 1, 2, 3));
            float3 occ_pos = fast::clamp(cascade_pos, probe_pos - float3(sdfgi.occlusion_clamp), probe_pos + float3(sdfgi.occlusion_clamp)) * sdfgi.probe_to_uvw;
            occ_pos.z += float(cascade);
            if (occ_indexv.z != 0)
            {
                occ_pos.x += 1.0;
            }
            occ_pos *= float3(sdfgi.occlusion_renormalize);
            float occlusion = dot(occlusion_texture.sample(linear_sampler, occ_pos, level(0.0)), occ_mask);
            weight *= fast::max(occlusion, 0.00999999977648258209228515625);
        }
        float3 pos_uvw = diffuse_posf;
        float3 _535 = pos_uvw;
        float2 _537 = _535.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _537.x;
        pos_uvw.y = _537.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = lightprobe_texture.sample(linear_sampler, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        float3 specular = float3(0.0);
        float3 pos_uvw_1 = specular_posf;
        float3 _587 = pos_uvw_1;
        float2 _589 = _587.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw_1.x = _589.x;
        pos_uvw_1.y = _589.y;
        pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        if (roughness < 0.9900000095367431640625)
        {
            float3 _617 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
            specular = lightprobe_texture.sample(linear_sampler, _617.xy, uint(rint(_617.z)), level(0.0)).xyz;
        }
        if (roughness > 0.20000000298023223876953125)
        {
            specular = mix(specular, lightprobe_texture.sample(linear_sampler, pos_uvw_1.xy, uint(rint(pos_uvw_1.z)), level(0.0)).xyz, float3((roughness - 0.20000000298023223876953125) * 1.25));
        }
        specular_accum += ((specular * weight) * sdfgi.cascades[cascade].exposure_normalization);
    }
    if (diffuse_accum.w > 0.0)
    {
        float _655 = diffuse_accum.w;
        float4 _656 = diffuse_accum;
        float3 _659 = _656.xyz / float3(_655);
        diffuse_accum.x = _659.x;
        diffuse_accum.y = _659.y;
        diffuse_accum.z = _659.z;
    }
    diffuse_light = diffuse_accum.xyz;
    if (diffuse_accum.w > 0.0)
    {
        specular_accum /= float3(diffuse_accum.w);
    }
    specular_light = specular_accum;
}

static inline __attribute__((always_inline))
void sdfgi_process(thread float3& vertex0, thread float3& normal, thread float3& reflection, thread const float& roughness, thread float4& ambient_light, thread float4& reflection_light, sampler linear_sampler, constant SDFGI& sdfgi, texture3d<float> occlusion_texture, texture2d_array<float> lightprobe_texture, constant array<texture3d<float>, 8>& sdf_cascades, constant array<texture3d<float>, 8>& light_cascades)
{
    vertex0.y *= sdfgi.y_mult;
    normal.y *= sdfgi.y_mult;
    reflection.y *= sdfgi.y_mult;
    normal = fast::normalize(normal);
    reflection = fast::normalize(reflection);
    float3 cam_pos = vertex0;
    float3 cam_normal = normal;
    float4 light_accum = float4(0.0);
    float weight_accum = 0.0;
    float4 light_blend_accum = float4(0.0);
    float weight_blend_accum = 0.0;
    float blend = -1.0;
    uint cascade = 4294967295u;
    float3 cascade_pos;
    for (uint i = 0u; i < sdfgi.max_cascades; i++)
    {
        cascade_pos = (cam_pos - float3(sdfgi.cascades[i].position)) * sdfgi.cascades[i].to_probe;
        bool _736 = any(cascade_pos < float3(0.0));
        bool _746;
        if (!_736)
        {
            _746 = any(cascade_pos >= float3(sdfgi.cascade_probe_size));
        }
        else
        {
            _746 = _736;
        }
        if (_746)
        {
            continue;
        }
        cascade = i;
        break;
    }
    if (cascade < 8u)
    {
        ambient_light = float4(0.0, 0.0, 0.0, 1.0);
        reflection_light = float4(0.0, 0.0, 0.0, 1.0);
        uint param = cascade;
        float3 param_1 = cascade_pos;
        float3 param_2 = cam_pos;
        float3 param_3 = cam_normal;
        float3 param_4 = reflection;
        float param_5 = roughness;
        float3 param_6;
        float3 param_7;
        sdfvoxel_gi_process(param, param_1, param_2, param_3, param_4, param_5, param_6, param_7, linear_sampler, sdfgi, occlusion_texture, lightprobe_texture);
        float3 diffuse = param_6;
        float3 specular = param_7;
        float blend_from = (float(sdfgi.probe_axis_size - 1) / 2.0) - 2.5;
        float blend_to = blend_from + 2.0;
        float3 inner_pos = cam_pos * sdfgi.cascades[cascade].to_probe;
        float len = length(inner_pos);
        inner_pos = abs(fast::normalize(inner_pos));
        len *= fast::max(inner_pos.x, fast::max(inner_pos.y, inner_pos.z));
        float blend_1;
        if (len >= blend_from)
        {
            blend_1 = smoothstep(blend_from, blend_to, len);
        }
        else
        {
            blend_1 = 0.0;
        }
        if (blend_1 > 0.0)
        {
            if (cascade == (sdfgi.max_cascades - 1u))
            {
                ambient_light.w = 1.0 - blend_1;
                reflection_light.w = 1.0 - blend_1;
            }
            else
            {
                cascade_pos = (cam_pos - float3(sdfgi.cascades[cascade + 1u].position)) * sdfgi.cascades[cascade + 1u].to_probe;
                uint param_8 = cascade + 1u;
                float3 param_9 = cascade_pos;
                float3 param_10 = cam_pos;
                float3 param_11 = cam_normal;
                float3 param_12 = reflection;
                float param_13 = roughness;
                float3 param_14;
                float3 param_15;
                sdfvoxel_gi_process(param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, linear_sampler, sdfgi, occlusion_texture, lightprobe_texture);
                float3 diffuse2 = param_14;
                float3 specular2 = param_15;
                diffuse = mix(diffuse, diffuse2, float3(blend_1));
                specular = mix(specular, specular2, float3(blend_1));
            }
        }
        ambient_light.x = diffuse.x;
        ambient_light.y = diffuse.y;
        ambient_light.z = diffuse.z;
        if (roughness < 0.20000000298023223876953125)
        {
            float3 pos_to_uvw = float3(1.0) / float3(sdfgi.grid_size);
            float4 light_accum_1 = float4(0.0);
            float blend_size = (sdfgi.grid_size[0u] / float(sdfgi.probe_axis_size - 1)) * 0.5;
            cascade = 65535u;
            float base_distance = length(cam_pos);
            spvUnsafeArray<float, 8> radius_sizes;
            for (uint i_1 = 0u; i_1 < sdfgi.max_cascades; i_1++)
            {
                radius_sizes[i_1] = (1.0 / sdfgi.cascades[i_1].to_cell) * ((sdfgi.grid_size[0u] * 0.5) - blend_size);
                bool _937 = cascade == 65535u;
                bool _945;
                if (_937)
                {
                    _945 = base_distance < radius_sizes[i_1];
                }
                else
                {
                    _945 = _937;
                }
                if (_945)
                {
                    cascade = i_1;
                }
            }
            cascade = min(cascade, (sdfgi.max_cascades - 1u));
            float max_distance = radius_sizes[sdfgi.max_cascades - 1u];
            float3 ray_pos = cam_pos;
            float3 ray_dir = reflection;
            float _969;
            if (cascade > 0u)
            {
                _969 = radius_sizes[cascade - 1u];
            }
            else
            {
                _969 = 0.0;
            }
            float prev_radius = _969;
            float base_blend = (base_distance - prev_radius) / (radius_sizes[cascade] - prev_radius);
            float bias0 = (1.0 + base_blend) * 1.10000002384185791015625;
            float3 abs_ray_dir = abs(ray_dir);
            ray_pos += (((((ray_dir * 1.0) / float3(fast::max(abs_ray_dir.x, fast::max(abs_ray_dir.y, abs_ray_dir.z)))) + (cam_normal * 1.39999997615814208984375)) * bias0) / float3(sdfgi.cascades[cascade].to_cell));
            float softness = 0.20000000298023223876953125 + (fast::min(1.0, roughness * 5.0) * 4.0);
            uint i_2 = 0u;
            bool found = false;
            float _1239;
            while (true)
            {
                bool _1042 = length(ray_pos) >= max_distance;
                bool _1049;
                if (!_1042)
                {
                    _1049 = light_accum_1.w > 0.9900000095367431640625;
                }
                else
                {
                    _1049 = _1042;
                }
                if (_1049)
                {
                    break;
                }
                bool _1058 = (!found) && (i_2 >= cascade);
                bool _1067;
                if (_1058)
                {
                    _1067 = length(ray_pos) < radius_sizes[i_2];
                }
                else
                {
                    _1067 = _1058;
                }
                if (_1067)
                {
                    uint next_i = min((i_2 + 1u), (sdfgi.max_cascades - 1u));
                    cascade = max(i_2, cascade);
                    float3 pos = ray_pos - float3(sdfgi.cascades[i_2].position);
                    pos *= (pos_to_uvw * sdfgi.cascades[i_2].to_cell);
                    float fdistance = (sdf_cascades[i_2].sample(linear_sampler, pos, level(0.0)).x * 255.0) - 1.10000002384185791015625;
                    float4 hit_light = float4(0.0);
                    if (fdistance < softness)
                    {
                        float3 _1122 = light_cascades[i_2].sample(linear_sampler, pos, level(0.0)).xyz;
                        hit_light.x = _1122.x;
                        hit_light.y = _1122.y;
                        hit_light.z = _1122.z;
                        float4 _1129 = hit_light;
                        float3 _1131 = _1129.xyz * 0.5;
                        hit_light.x = _1131.x;
                        hit_light.y = _1131.y;
                        hit_light.z = _1131.z;
                        hit_light.w = fast::clamp(1.0 - (fdistance / softness), 0.0, 1.0);
                        float _1145 = hit_light.w;
                        float4 _1146 = hit_light;
                        float3 _1148 = _1146.xyz * _1145;
                        hit_light.x = _1148.x;
                        hit_light.y = _1148.y;
                        hit_light.z = _1148.z;
                    }
                    fdistance /= sdfgi.cascades[i_2].to_cell;
                    if (i_2 < (sdfgi.max_cascades - 1u))
                    {
                        pos = ray_pos - float3(sdfgi.cascades[next_i].position);
                        pos *= (pos_to_uvw * sdfgi.cascades[next_i].to_cell);
                        float fdistance2 = (sdf_cascades[next_i].sample(linear_sampler, pos, level(0.0)).x * 255.0) - 1.10000002384185791015625;
                        float4 hit_light2 = float4(0.0);
                        if (fdistance2 < softness)
                        {
                            float3 _1203 = light_cascades[next_i].sample(linear_sampler, pos, level(0.0)).xyz;
                            hit_light2.x = _1203.x;
                            hit_light2.y = _1203.y;
                            hit_light2.z = _1203.z;
                            float4 _1210 = hit_light2;
                            float3 _1212 = _1210.xyz * 0.5;
                            hit_light2.x = _1212.x;
                            hit_light2.y = _1212.y;
                            hit_light2.z = _1212.z;
                            hit_light2.w = fast::clamp(1.0 - (fdistance2 / softness), 0.0, 1.0);
                            float _1226 = hit_light2.w;
                            float4 _1227 = hit_light2;
                            float3 _1229 = _1227.xyz * _1226;
                            hit_light2.x = _1229.x;
                            hit_light2.y = _1229.y;
                            hit_light2.z = _1229.z;
                        }
                        if (i_2 == 0u)
                        {
                            _1239 = 0.0;
                        }
                        else
                        {
                            _1239 = radius_sizes[max(0u, (i_2 - 1u))];
                        }
                        float prev_radius_1 = _1239;
                        float blend_2 = fast::clamp((length(ray_pos) - prev_radius_1) / (radius_sizes[i_2] - prev_radius_1), 0.0, 1.0);
                        fdistance2 /= sdfgi.cascades[next_i].to_cell;
                        hit_light = mix(hit_light, hit_light2, float4(blend_2));
                        fdistance = mix(fdistance, fdistance2, blend_2);
                    }
                    light_accum_1 += hit_light;
                    ray_pos += (ray_dir * fdistance);
                    found = true;
                }
                i_2++;
                if (i_2 == sdfgi.max_cascades)
                {
                    i_2 = 0u;
                    found = false;
                }
            }
            float3 light = light_accum_1.xyz / float3(fast::max(light_accum_1.w, 9.9999997473787516355514526367188e-06));
            float alpha = fast::min(1.0, light_accum_1.w);
            float b = fast::min(1.0, roughness * 5.0);
            float sa = 1.0 - b;
            reflection_light.w = (alpha * sa) + b;
            if (reflection_light.w == 0.0)
            {
                specular = float3(0.0);
            }
            else
            {
                specular = (((light * alpha) * sa) + (specular * b)) / float3(reflection_light.w);
            }
        }
        reflection_light.x = specular.x;
        reflection_light.y = specular.y;
        reflection_light.z = specular.z;
        float4 _1346 = ambient_light;
        float3 _1348 = _1346.xyz * sdfgi.energy;
        ambient_light.x = _1348.x;
        ambient_light.y = _1348.y;
        ambient_light.z = _1348.z;
        float4 _1357 = reflection_light;
        float3 _1359 = _1357.xyz * sdfgi.energy;
        reflection_light.x = _1359.x;
        reflection_light.y = _1359.y;
        reflection_light.z = _1359.z;
    }
    else
    {
        ambient_light = float4(0.0);
        reflection_light = float4(0.0);
    }
}

static inline __attribute__((always_inline))
void process_gi(thread const int2& pos, thread float3& vertex0, thread float4& ambient_light, thread float4& reflection_light, constant SceneData& scene_data, sampler linear_sampler, constant SDFGI& sdfgi, texture3d<float> occlusion_texture, texture2d_array<float> lightprobe_texture, constant array<texture3d<float>, 8>& sdf_cascades, constant array<texture3d<float>, 8>& light_cascades, texture2d<float> normal_roughness_buffer, thread uint3& gl_GlobalInvocationID)
{
    int2 param = pos;
    float4 normal_roughness = fetch_normal_and_roughness(param, linear_sampler, normal_roughness_buffer);
    float3 normal = normal_roughness.xyz;
    if (true)
    {
        float roughness = normal_roughness.w;
        bool dynamic_object = roughness > 0.5;
        if (dynamic_object)
        {
            roughness = 1.0 - roughness;
        }
        roughness /= 0.4980392158031463623046875;
        float3 view = -fast::normalize(float3x3(scene_data.cam_transform[0].xyz, scene_data.cam_transform[1].xyz, scene_data.cam_transform[2].xyz) * (vertex0 - scene_data.eye_offset[gl_GlobalInvocationID.z].xyz));
        vertex0 = float3x3(scene_data.cam_transform[0].xyz, scene_data.cam_transform[1].xyz, scene_data.cam_transform[2].xyz) * vertex0;
        normal = fast::normalize(float3x3(scene_data.cam_transform[0].xyz, scene_data.cam_transform[1].xyz, scene_data.cam_transform[2].xyz) * normal);
        float3 reflection = fast::normalize(reflect(-view, normal));
        float3 param_1 = vertex0;
        float3 param_2 = normal;
        float3 param_3 = reflection;
        float param_4 = roughness;
        float4 param_5;
        float4 param_6;
        sdfgi_process(param_1, param_2, param_3, param_4, param_5, param_6, linear_sampler, sdfgi, occlusion_texture, lightprobe_texture, sdf_cascades, light_cascades);
        ambient_light = param_5;
        reflection_light = param_6;
    }
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pos = int2(gl_GlobalInvocationID.xy);
    uint vrs_x;
    uint vrs_y;
    if (sc_use_vrs)
    {
        int2 vrs_pos;
        if (sc_half_res)
        {
            vrs_pos = pos >> int2(3);
        }
        else
        {
            vrs_pos = pos >> int2(4);
        }
        uint vrs_texel = spvDescriptorSet0.vrs_buffer.read(uint2(vrs_pos)).x;
        vrs_x = uint(1 << int((vrs_texel >> uint(2)) & 3u));
        vrs_y = uint(1 << int(vrs_texel & 3u));
        if (mod(float(pos.x), float(vrs_x)) != 0.0)
        {
            return;
        }
        if (mod(float(pos.y), float(vrs_y)) != 0.0)
        {
            return;
        }
    }
    if (sc_half_res)
    {
        pos = pos << int2(1);
    }
    if (any(pos >= (*spvDescriptorSet0.scene_data).screen_size))
    {
        return;
    }
    float4 ambient_light = float4(0.0);
    float4 reflection_light = float4(0.0);
    int2 param = pos;
    float3 vertex0 = reconstruct_position(param, (*spvDescriptorSet0.scene_data), spvDescriptorSet0.depth_buffer, spvDescriptorSet0.linear_sampler, params);
    int2 param_1 = pos;
    float3 param_2 = vertex0;
    float4 param_3 = ambient_light;
    float4 param_4 = reflection_light;
    process_gi(param_1, param_2, param_3, param_4, (*spvDescriptorSet0.scene_data), spvDescriptorSet0.linear_sampler, (*spvDescriptorSet0.sdfgi), spvDescriptorSet0.occlusion_texture, spvDescriptorSet0.lightprobe_texture, spvDescriptorSet0.sdf_cascades, spvDescriptorSet0.light_cascades, spvDescriptorSet0.normal_roughness_buffer, gl_GlobalInvocationID);
    ambient_light = param_3;
    reflection_light = param_4;
    if (sc_half_res)
    {
        pos = pos >> int2(1);
    }
    spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2(pos));
    spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2(pos));
    if (sc_use_vrs)
    {
        if (vrs_x > 1u)
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(1, 0))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(1, 0))));
        }
        if (vrs_x > 2u)
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(2, 0))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(2, 0))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(3, 0))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(3, 0))));
        }
        if (vrs_y > 1u)
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(0, 1))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(0, 1))));
        }
        if ((vrs_y > 1u) && (vrs_x > 1u))
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(1))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(1))));
        }
        if ((vrs_y > 1u) && (vrs_x > 2u))
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(2, 1))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(2, 1))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(3, 1))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(3, 1))));
        }
        if (vrs_y > 2u)
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(0, 2))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(0, 2))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(0, 3))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(0, 3))));
        }
        if ((vrs_y > 2u) && (vrs_x > 1u))
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(1, 2))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(1, 2))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(1, 3))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(1, 3))));
        }
        if ((vrs_y > 2u) && (vrs_x > 2u))
        {
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(2))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(2))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(2, 3))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(2, 3))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(3, 2))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(3, 2))));
            spvDescriptorSet0.ambient_buffer.write(ambient_light, uint2((pos + int2(3))));
            spvDescriptorSet0.reflection_buffer.write(reflection_light, uint2((pos + int2(3))));
        }
    }
}

