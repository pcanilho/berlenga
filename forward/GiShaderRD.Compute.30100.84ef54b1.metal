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

constant bool sc_use_vrs_tmp [[function_constant(2)]];
constant bool sc_use_vrs = is_function_constant_defined(sc_use_vrs_tmp) ? sc_use_vrs_tmp : false;
constant bool sc_half_res_tmp [[function_constant(0)]];
constant bool sc_half_res = is_function_constant_defined(sc_half_res_tmp) ? sc_half_res_tmp : false;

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

constant spvUnsafeArray<float3, 6> _1728 = spvUnsafeArray<float3, 6>({ float3(0.0, 0.0, 1.0), float3(0.86602497100830078125, 0.0, 0.5), float3(0.2676169872283935546875, 0.823638975620269775390625, 0.5), float3(-0.7006289958953857421875, 0.509037017822265625, 0.5), float3(-0.7006289958953857421875, -0.509037017822265625, 0.5), float3(0.2676169872283935546875, -0.823638975620269775390625, 0.5) });
constant spvUnsafeArray<float, 6> _1734 = spvUnsafeArray<float, 6>({ 0.25, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625 });
constant spvUnsafeArray<float3, 4> _1789 = spvUnsafeArray<float3, 4>({ float3(0.707107007503509521484375, 0.0, 0.707107007503509521484375), float3(0.0, 0.707107007503509521484375, 0.707107007503509521484375), float3(-0.707107007503509521484375, 0.0, 0.707107007503509521484375), float3(0.0, -0.707107007503509521484375, 0.707107007503509521484375) });
constant spvUnsafeArray<float, 4> _1793 = spvUnsafeArray<float, 4>({ 0.25, 0.25, 0.25, 0.25 });

static inline __attribute__((always_inline))
float3 reconstruct_position(thread const int2& screen_pos, constant SceneData& scene_data, texture2d<float> depth_buffer, sampler linear_sampler, constant Params& params)
{
    if (sc_use_full_projection_matrix)
    {
        float2 _249 = ((float2(screen_pos) * 2.0) / float2(scene_data.screen_size)) - float2(1.0);
        float4 pos;
        pos.x = _249.x;
        pos.y = _249.y;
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
        float2 _368 = (float2(screen_pos) * params.proj_info.xy) + params.proj_info.zw;
        pos_1.x = _368.x;
        pos_1.y = _368.y;
        if (!(params.orthogonal != 0u))
        {
            float _380 = pos_1.z;
            float3 _381 = pos_1;
            float2 _383 = _381.xy * _380;
            pos_1.x = _383.x;
            pos_1.y = _383.y;
        }
        pos_1.y = -pos_1.y;
        return pos_1;
    }
}

static inline __attribute__((always_inline))
float4 fetch_normal_and_roughness(thread const int2& pos, sampler linear_sampler, texture2d<float> normal_roughness_buffer)
{
    float4 normal_roughness = normal_roughness_buffer.read(uint2(pos), 0);
    float4 _1925 = normal_roughness;
    float3 _1930 = fast::normalize((_1925.xyz * 2.0) - float3(1.0));
    normal_roughness.x = _1930.x;
    normal_roughness.y = _1930.y;
    normal_roughness.z = _1930.z;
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
    float2 _146;
    if (n.z >= 0.0)
    {
        _146 = n.xy;
    }
    else
    {
        float2 param = n.xy;
        _146 = octahedron_wrap(param);
    }
    n.x = _146.x;
    n.y = _146.y;
    float3 _161 = n;
    float2 _166 = (_161.xy * 0.5) + float2(0.5);
    n.x = _166.x;
    n.y = _166.y;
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
    int3 _437 = tex_pos;
    int2 _444 = (_437.xy * int2(8)) + int2(1);
    tex_pos.x = _444.x;
    tex_pos.y = _444.y;
    float3 param = cam_normal;
    float2 _454 = octahedron_encode(param);
    float3 diffuse_posf = (float3(tex_pos) + float3(_454 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
    float3 param_1 = cam_specular_normal;
    float2 _470 = octahedron_encode(param_1);
    float3 specular_posf = (float3(tex_pos) + float3(_470 * 6.0, 0.0)) * float3(sdfgi.lightprobe_tex_pixel_size);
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
        float3 _624 = pos_uvw;
        float2 _626 = _624.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw.x = _626.x;
        pos_uvw.y = _626.y;
        pos_uvw.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        float3 diffuse = lightprobe_texture.sample(linear_sampler, pos_uvw.xy, uint(rint(pos_uvw.z)), level(0.0)).xyz;
        diffuse_accum += float4((diffuse * weight) * sdfgi.cascades[cascade].exposure_normalization, weight);
        float3 specular = float3(0.0);
        float3 pos_uvw_1 = specular_posf;
        float3 _676 = pos_uvw_1;
        float2 _678 = _676.xy + (float2(offset.xy) * float2(sdfgi.lightprobe_uv_offset[0], sdfgi.lightprobe_uv_offset[1]));
        pos_uvw_1.x = _678.x;
        pos_uvw_1.y = _678.y;
        pos_uvw_1.x += (float(offset.z) * sdfgi.lightprobe_uv_offset[2u]);
        if (roughness < 0.9900000095367431640625)
        {
            float3 _706 = pos_uvw_1 + float3(0.0, 0.0, float(sdfgi.max_cascades));
            specular = lightprobe_texture.sample(linear_sampler, _706.xy, uint(rint(_706.z)), level(0.0)).xyz;
        }
        if (roughness > 0.20000000298023223876953125)
        {
            specular = mix(specular, lightprobe_texture.sample(linear_sampler, pos_uvw_1.xy, uint(rint(pos_uvw_1.z)), level(0.0)).xyz, float3((roughness - 0.20000000298023223876953125) * 1.25));
        }
        specular_accum += ((specular * weight) * sdfgi.cascades[cascade].exposure_normalization);
    }
    if (diffuse_accum.w > 0.0)
    {
        float _744 = diffuse_accum.w;
        float4 _745 = diffuse_accum;
        float3 _748 = _745.xyz / float3(_744);
        diffuse_accum.x = _748.x;
        diffuse_accum.y = _748.y;
        diffuse_accum.z = _748.z;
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
        bool _825 = any(cascade_pos < float3(0.0));
        bool _835;
        if (!_825)
        {
            _835 = any(cascade_pos >= float3(sdfgi.cascade_probe_size));
        }
        else
        {
            _835 = _825;
        }
        if (_835)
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
                bool _1026 = cascade == 65535u;
                bool _1034;
                if (_1026)
                {
                    _1034 = base_distance < radius_sizes[i_1];
                }
                else
                {
                    _1034 = _1026;
                }
                if (_1034)
                {
                    cascade = i_1;
                }
            }
            cascade = min(cascade, (sdfgi.max_cascades - 1u));
            float max_distance = radius_sizes[sdfgi.max_cascades - 1u];
            float3 ray_pos = cam_pos;
            float3 ray_dir = reflection;
            float _1058;
            if (cascade > 0u)
            {
                _1058 = radius_sizes[cascade - 1u];
            }
            else
            {
                _1058 = 0.0;
            }
            float prev_radius = _1058;
            float base_blend = (base_distance - prev_radius) / (radius_sizes[cascade] - prev_radius);
            float bias0 = (1.0 + base_blend) * 1.10000002384185791015625;
            float3 abs_ray_dir = abs(ray_dir);
            ray_pos += (((((ray_dir * 1.0) / float3(fast::max(abs_ray_dir.x, fast::max(abs_ray_dir.y, abs_ray_dir.z)))) + (cam_normal * 1.39999997615814208984375)) * bias0) / float3(sdfgi.cascades[cascade].to_cell));
            float softness = 0.20000000298023223876953125 + (fast::min(1.0, roughness * 5.0) * 4.0);
            uint i_2 = 0u;
            bool found = false;
            float _1328;
            while (true)
            {
                bool _1131 = length(ray_pos) >= max_distance;
                bool _1138;
                if (!_1131)
                {
                    _1138 = light_accum_1.w > 0.9900000095367431640625;
                }
                else
                {
                    _1138 = _1131;
                }
                if (_1138)
                {
                    break;
                }
                bool _1147 = (!found) && (i_2 >= cascade);
                bool _1156;
                if (_1147)
                {
                    _1156 = length(ray_pos) < radius_sizes[i_2];
                }
                else
                {
                    _1156 = _1147;
                }
                if (_1156)
                {
                    uint next_i = min((i_2 + 1u), (sdfgi.max_cascades - 1u));
                    cascade = max(i_2, cascade);
                    float3 pos = ray_pos - float3(sdfgi.cascades[i_2].position);
                    pos *= (pos_to_uvw * sdfgi.cascades[i_2].to_cell);
                    float fdistance = (sdf_cascades[i_2].sample(linear_sampler, pos, level(0.0)).x * 255.0) - 1.10000002384185791015625;
                    float4 hit_light = float4(0.0);
                    if (fdistance < softness)
                    {
                        float3 _1211 = light_cascades[i_2].sample(linear_sampler, pos, level(0.0)).xyz;
                        hit_light.x = _1211.x;
                        hit_light.y = _1211.y;
                        hit_light.z = _1211.z;
                        float4 _1218 = hit_light;
                        float3 _1220 = _1218.xyz * 0.5;
                        hit_light.x = _1220.x;
                        hit_light.y = _1220.y;
                        hit_light.z = _1220.z;
                        hit_light.w = fast::clamp(1.0 - (fdistance / softness), 0.0, 1.0);
                        float _1234 = hit_light.w;
                        float4 _1235 = hit_light;
                        float3 _1237 = _1235.xyz * _1234;
                        hit_light.x = _1237.x;
                        hit_light.y = _1237.y;
                        hit_light.z = _1237.z;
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
                            float3 _1292 = light_cascades[next_i].sample(linear_sampler, pos, level(0.0)).xyz;
                            hit_light2.x = _1292.x;
                            hit_light2.y = _1292.y;
                            hit_light2.z = _1292.z;
                            float4 _1299 = hit_light2;
                            float3 _1301 = _1299.xyz * 0.5;
                            hit_light2.x = _1301.x;
                            hit_light2.y = _1301.y;
                            hit_light2.z = _1301.z;
                            hit_light2.w = fast::clamp(1.0 - (fdistance2 / softness), 0.0, 1.0);
                            float _1315 = hit_light2.w;
                            float4 _1316 = hit_light2;
                            float3 _1318 = _1316.xyz * _1315;
                            hit_light2.x = _1318.x;
                            hit_light2.y = _1318.y;
                            hit_light2.z = _1318.z;
                        }
                        if (i_2 == 0u)
                        {
                            _1328 = 0.0;
                        }
                        else
                        {
                            _1328 = radius_sizes[max(0u, (i_2 - 1u))];
                        }
                        float prev_radius_1 = _1328;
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
        float4 _1435 = ambient_light;
        float3 _1437 = _1435.xyz * sdfgi.energy;
        ambient_light.x = _1437.x;
        ambient_light.y = _1437.y;
        ambient_light.z = _1437.z;
        float4 _1446 = reflection_light;
        float3 _1448 = _1446.xyz * sdfgi.energy;
        reflection_light.x = _1448.x;
        reflection_light.y = _1448.y;
        reflection_light.z = _1448.z;
    }
    else
    {
        ambient_light = float4(0.0);
        reflection_light = float4(0.0);
    }
}

static inline __attribute__((always_inline))
float4 voxel_cone_trace(texture3d<float> probe, thread const float3& cell_size, thread const float3& pos, thread const float3& direction, thread const float& tan_half_angle, thread const float& max_distance, thread const float& p_bias, sampler linear_sampler_with_mipmaps)
{
    float dist = p_bias;
    float4 color = float4(0.0);
    for (;;)
    {
        bool _1466 = dist < max_distance;
        bool _1472;
        if (_1466)
        {
            _1472 = color.w < 1.0;
        }
        else
        {
            _1472 = _1466;
        }
        if (_1472)
        {
            float diameter = fast::max(1.0, (2.0 * tan_half_angle) * dist);
            float3 uvw_pos = (pos + (direction * dist)) * cell_size;
            float half_diameter = diameter * 0.5;
            if (any(abs(uvw_pos - float3(0.5)) > (float3(0.5) + (cell_size * half_diameter))))
            {
                break;
            }
            float4 scolor = probe.sample(linear_sampler_with_mipmaps, uvw_pos, level(log2(diameter)));
            float a = 1.0 - color.w;
            color += (scolor * a);
            dist += half_diameter;
            continue;
        }
        else
        {
            break;
        }
    }
    return color;
}

static inline __attribute__((always_inline))
float4 voxel_cone_trace_45_degrees(texture3d<float> probe, thread const float3& cell_size, thread const float3& pos, thread const float3& direction, thread const float& max_distance, thread const float& p_bias, sampler linear_sampler_with_mipmaps)
{
    float dist = p_bias;
    float4 color = float4(0.0);
    float radius = fast::max(0.5, dist);
    float lod_level = log2(radius * 2.0);
    for (;;)
    {
        bool _1545 = dist < max_distance;
        bool _1551;
        if (_1545)
        {
            _1551 = color.w < 1.0;
        }
        else
        {
            _1551 = _1545;
        }
        if (_1551)
        {
            float3 uvw_pos = (pos + (direction * dist)) * cell_size;
            if (any(abs(uvw_pos - float3(0.5)) > (float3(0.5) + (cell_size * radius))))
            {
                break;
            }
            float4 scolor = probe.sample(linear_sampler_with_mipmaps, uvw_pos, level(lod_level));
            lod_level += 1.0;
            float a = 1.0 - color.w;
            scolor *= a;
            color += scolor;
            dist += radius;
            radius = fast::max(0.5, dist);
            continue;
        }
        else
        {
            break;
        }
    }
    return color;
}

static inline __attribute__((always_inline))
void voxel_gi_compute(thread const uint& index, thread float3& position, thread float3& normal, thread float3& ref_vec, thread const float3x3& normal_xform, thread const float& roughness, thread float4& out_spec, thread float4& out_diff, thread float& out_blend, constant Params& params, sampler linear_sampler_with_mipmaps, constant VoxelGIs& voxel_gi_instances, constant array<texture3d<float>, 8>& voxel_gi_textures)
{
    position = (voxel_gi_instances.data[index].xform * float4(position, 1.0)).xyz;
    ref_vec = fast::normalize((voxel_gi_instances.data[index].xform * float4(ref_vec, 0.0)).xyz);
    normal = fast::normalize((voxel_gi_instances.data[index].xform * float4(normal, 0.0)).xyz);
    position += (normal * voxel_gi_instances.data[index].normal_bias);
    if (any(bool2(any(position < float3(0.0)), any(position > float3(voxel_gi_instances.data[index].bounds)))))
    {
        return;
    }
    float3x3 dir_xform = float3x3(voxel_gi_instances.data[index].xform[0].xyz, voxel_gi_instances.data[index].xform[1].xyz, voxel_gi_instances.data[index].xform[2].xyz) * normal_xform;
    float3 blendv = abs(((position / float3(voxel_gi_instances.data[index].bounds)) * 2.0) - float3(1.0));
    float blend = fast::clamp(1.0 - fast::max(blendv.x, fast::max(blendv.y, blendv.z)), 0.0, 1.0);
    float max_distance = length(float3(voxel_gi_instances.data[index].bounds));
    float3 cell_size = float3(1.0) / float3(voxel_gi_instances.data[index].bounds);
    float4 light = float4(0.0);
    if (params.high_quality_vct != 0u)
    {
        float cone_angle_tan = 0.57700002193450927734375;
        for (uint i = 0u; i < 6u; i++)
        {
            float3 dir = fast::normalize(dir_xform * _1728[i]);
            float3 param = cell_size;
            float3 param_1 = position;
            float3 param_2 = dir;
            float param_3 = cone_angle_tan;
            float param_4 = max_distance;
            float param_5 = voxel_gi_instances.data[index].bias0;
            light += (voxel_cone_trace(voxel_gi_textures[index], param, param_1, param_2, param_3, param_4, param_5, linear_sampler_with_mipmaps) * _1734[i]);
        }
    }
    else
    {
        for (int i_1 = 0; uint(i_1) < 4u; i_1++)
        {
            float3 dir_1 = fast::normalize(dir_xform * _1789[i_1]);
            float3 param_6 = cell_size;
            float3 param_7 = position;
            float3 param_8 = dir_1;
            float param_9 = max_distance;
            float param_10 = voxel_gi_instances.data[index].bias0;
            light += (voxel_cone_trace_45_degrees(voxel_gi_textures[index], param_6, param_7, param_8, param_9, param_10, linear_sampler_with_mipmaps) * _1793[i_1]);
        }
    }
    float4 _1840 = light;
    float3 _1842 = _1840.xyz * (voxel_gi_instances.data[index].dynamic_range * voxel_gi_instances.data[index].exposure_normalization);
    light.x = _1842.x;
    light.y = _1842.y;
    light.z = _1842.z;
    if (!(voxel_gi_instances.data[index].blend_ambient != 0u))
    {
        light.w = 1.0;
    }
    out_diff += (light * blend);
    float3 param_11 = cell_size;
    float3 param_12 = position;
    float3 param_13 = ref_vec;
    float param_14 = tan(((roughness * 0.5) * 3.1415920257568359375) * 0.9900000095367431640625);
    float param_15 = max_distance;
    float param_16 = voxel_gi_instances.data[index].bias0;
    float4 irr_light = voxel_cone_trace(voxel_gi_textures[index], param_11, param_12, param_13, param_14, param_15, param_16, linear_sampler_with_mipmaps);
    float4 _1892 = irr_light;
    float3 _1894 = _1892.xyz * (voxel_gi_instances.data[index].dynamic_range * voxel_gi_instances.data[index].exposure_normalization);
    irr_light.x = _1894.x;
    irr_light.y = _1894.y;
    irr_light.z = _1894.z;
    if (!(voxel_gi_instances.data[index].blend_ambient != 0u))
    {
        irr_light.w = 1.0;
    }
    out_spec += (irr_light * blend);
    out_blend += blend;
}

static inline __attribute__((always_inline))
float4 blend_color(thread const float4& src, thread const float4& dst)
{
    float sa = 1.0 - src.w;
    float4 res;
    res.w = (dst.w * sa) + src.w;
    if (res.w == 0.0)
    {
        res.x = 0.0;
        res.y = 0.0;
        res.z = 0.0;
    }
    else
    {
        float _216 = res.w;
        float3 _218 = (((dst.xyz * dst.w) * sa) + (src.xyz * src.w)) / float3(_216);
        res.x = _218.x;
        res.y = _218.y;
        res.z = _218.z;
    }
    return res;
}

static inline __attribute__((always_inline))
void process_gi(thread const int2& pos, thread float3& vertex0, thread float4& ambient_light, thread float4& reflection_light, constant SceneData& scene_data, sampler linear_sampler, constant Params& params, constant SDFGI& sdfgi, texture3d<float> occlusion_texture, texture2d_array<float> lightprobe_texture, constant array<texture3d<float>, 8>& sdf_cascades, constant array<texture3d<float>, 8>& light_cascades, sampler linear_sampler_with_mipmaps, constant VoxelGIs& voxel_gi_instances, constant array<texture3d<float>, 8>& voxel_gi_textures, texture2d<float> normal_roughness_buffer, thread uint3& gl_GlobalInvocationID, texture2d<uint> voxel_gi_buffer)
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
        uint2 voxel_gi_tex = voxel_gi_buffer.read(uint2(pos), 0).xy;
        roughness *= roughness;
        float3 v0 = (abs(normal.z) < 0.999000012874603271484375) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
        float3 tangent = fast::normalize(cross(v0, normal));
        float3 bitangent = fast::normalize(cross(tangent, normal));
        float3x3 normal_mat = float3x3(float3(tangent), float3(bitangent), float3(normal));
        float4 amb_accum = float4(0.0);
        float4 spec_accum = float4(0.0);
        float blend_accum = 0.0;
        for (uint i = 0u; i < params.max_voxel_gi_instances; i++)
        {
            if (any(uint2(i) == voxel_gi_tex))
            {
                uint param_7 = i;
                float3 param_8 = vertex0;
                float3 param_9 = normal;
                float3 param_10 = reflection;
                float3x3 param_11 = normal_mat;
                float param_12 = roughness;
                float4 param_13 = spec_accum;
                float4 param_14 = amb_accum;
                float param_15 = blend_accum;
                voxel_gi_compute(param_7, param_8, param_9, param_10, param_11, param_12, param_13, param_14, param_15, params, linear_sampler_with_mipmaps, voxel_gi_instances, voxel_gi_textures);
                spec_accum = param_13;
                amb_accum = param_14;
                blend_accum = param_15;
            }
        }
        if (blend_accum > 0.0)
        {
            amb_accum /= float4(blend_accum);
            spec_accum /= float4(blend_accum);
        }
        float4 param_16 = spec_accum;
        float4 param_17 = reflection_light;
        reflection_light = blend_color(param_16, param_17);
        float4 param_18 = amb_accum;
        float4 param_19 = ambient_light;
        ambient_light = blend_color(param_18, param_19);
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
    process_gi(param_1, param_2, param_3, param_4, (*spvDescriptorSet0.scene_data), spvDescriptorSet0.linear_sampler, params, (*spvDescriptorSet0.sdfgi), spvDescriptorSet0.occlusion_texture, spvDescriptorSet0.lightprobe_texture, spvDescriptorSet0.sdf_cascades, spvDescriptorSet0.light_cascades, spvDescriptorSet0.linear_sampler_with_mipmaps, (*spvDescriptorSet0.voxel_gi_instances), spvDescriptorSet0.voxel_gi_textures, spvDescriptorSet0.normal_roughness_buffer, gl_GlobalInvocationID, spvDescriptorSet0.voxel_gi_buffer);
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

