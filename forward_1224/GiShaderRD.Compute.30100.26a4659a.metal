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

constant spvUnsafeArray<float3, 6> _523 = spvUnsafeArray<float3, 6>({ float3(0.0, 0.0, 1.0), float3(0.86602497100830078125, 0.0, 0.5), float3(0.2676169872283935546875, 0.823638975620269775390625, 0.5), float3(-0.7006289958953857421875, 0.509037017822265625, 0.5), float3(-0.7006289958953857421875, -0.509037017822265625, 0.5), float3(0.2676169872283935546875, -0.823638975620269775390625, 0.5) });
constant spvUnsafeArray<float, 6> _529 = spvUnsafeArray<float, 6>({ 0.25, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625, 0.1500000059604644775390625 });
constant spvUnsafeArray<float3, 4> _586 = spvUnsafeArray<float3, 4>({ float3(0.707107007503509521484375, 0.0, 0.707107007503509521484375), float3(0.0, 0.707107007503509521484375, 0.707107007503509521484375), float3(-0.707107007503509521484375, 0.0, 0.707107007503509521484375), float3(0.0, -0.707107007503509521484375, 0.707107007503509521484375) });
constant spvUnsafeArray<float, 4> _590 = spvUnsafeArray<float, 4>({ 0.25, 0.25, 0.25, 0.25 });

static inline __attribute__((always_inline))
float3 reconstruct_position(thread const int2& screen_pos, constant SceneData& scene_data, texture2d<float> depth_buffer, sampler linear_sampler, constant Params& params)
{
    if (sc_use_full_projection_matrix)
    {
        float2 _92 = ((float2(screen_pos) * 2.0) / float2(scene_data.screen_size)) - float2(1.0);
        float4 pos;
        pos.x = _92.x;
        pos.y = _92.y;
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
        float2 _214 = (float2(screen_pos) * params.proj_info.xy) + params.proj_info.zw;
        pos_1.x = _214.x;
        pos_1.y = _214.y;
        if (!(params.orthogonal != 0u))
        {
            float _226 = pos_1.z;
            float3 _227 = pos_1;
            float2 _229 = _227.xy * _226;
            pos_1.x = _229.x;
            pos_1.y = _229.y;
        }
        pos_1.y = -pos_1.y;
        return pos_1;
    }
}

static inline __attribute__((always_inline))
float4 fetch_normal_and_roughness(thread const int2& pos, sampler linear_sampler, texture2d<float> normal_roughness_buffer)
{
    float4 normal_roughness = normal_roughness_buffer.read(uint2(pos), 0);
    float4 _726 = normal_roughness;
    float3 _731 = fast::normalize((_726.xyz * 2.0) - float3(1.0));
    normal_roughness.x = _731.x;
    normal_roughness.y = _731.y;
    normal_roughness.z = _731.z;
    return normal_roughness;
}

static inline __attribute__((always_inline))
float4 voxel_cone_trace(texture3d<float> probe, thread const float3& cell_size, thread const float3& pos, thread const float3& direction, thread const float& tan_half_angle, thread const float& max_distance, thread const float& p_bias, sampler linear_sampler_with_mipmaps)
{
    float dist = p_bias;
    float4 color = float4(0.0);
    for (;;)
    {
        bool _253 = dist < max_distance;
        bool _259;
        if (_253)
        {
            _259 = color.w < 1.0;
        }
        else
        {
            _259 = _253;
        }
        if (_259)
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
        bool _335 = dist < max_distance;
        bool _341;
        if (_335)
        {
            _341 = color.w < 1.0;
        }
        else
        {
            _341 = _335;
        }
        if (_341)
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
            float3 dir = fast::normalize(dir_xform * _523[i]);
            float3 param = cell_size;
            float3 param_1 = position;
            float3 param_2 = dir;
            float param_3 = cone_angle_tan;
            float param_4 = max_distance;
            float param_5 = voxel_gi_instances.data[index].bias0;
            light += (voxel_cone_trace(voxel_gi_textures[index], param, param_1, param_2, param_3, param_4, param_5, linear_sampler_with_mipmaps) * _529[i]);
        }
    }
    else
    {
        for (int i_1 = 0; uint(i_1) < 4u; i_1++)
        {
            float3 dir_1 = fast::normalize(dir_xform * _586[i_1]);
            float3 param_6 = cell_size;
            float3 param_7 = position;
            float3 param_8 = dir_1;
            float param_9 = max_distance;
            float param_10 = voxel_gi_instances.data[index].bias0;
            light += (voxel_cone_trace_45_degrees(voxel_gi_textures[index], param_6, param_7, param_8, param_9, param_10, linear_sampler_with_mipmaps) * _590[i_1]);
        }
    }
    float4 _639 = light;
    float3 _641 = _639.xyz * (voxel_gi_instances.data[index].dynamic_range * voxel_gi_instances.data[index].exposure_normalization);
    light.x = _641.x;
    light.y = _641.y;
    light.z = _641.z;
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
    float4 _693 = irr_light;
    float3 _695 = _693.xyz * (voxel_gi_instances.data[index].dynamic_range * voxel_gi_instances.data[index].exposure_normalization);
    irr_light.x = _695.x;
    irr_light.y = _695.y;
    irr_light.z = _695.z;
    if (!(voxel_gi_instances.data[index].blend_ambient != 0u))
    {
        irr_light.w = 1.0;
    }
    out_spec += (irr_light * blend);
    out_blend += blend;
}

static inline __attribute__((always_inline))
void process_gi(thread const int2& pos, thread float3& vertex0, thread float4& ambient_light, thread float4& reflection_light, constant SceneData& scene_data, sampler linear_sampler, constant Params& params, sampler linear_sampler_with_mipmaps, constant VoxelGIs& voxel_gi_instances, constant array<texture3d<float>, 8>& voxel_gi_textures, texture2d<float> normal_roughness_buffer, thread uint3& gl_GlobalInvocationID, texture2d<uint> voxel_gi_buffer)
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
                uint param_1 = i;
                float3 param_2 = vertex0;
                float3 param_3 = normal;
                float3 param_4 = reflection;
                float3x3 param_5 = normal_mat;
                float param_6 = roughness;
                float4 param_7 = spec_accum;
                float4 param_8 = amb_accum;
                float param_9 = blend_accum;
                voxel_gi_compute(param_1, param_2, param_3, param_4, param_5, param_6, param_7, param_8, param_9, params, linear_sampler_with_mipmaps, voxel_gi_instances, voxel_gi_textures);
                spec_accum = param_7;
                amb_accum = param_8;
                blend_accum = param_9;
            }
        }
        if (blend_accum > 0.0)
        {
            amb_accum /= float4(blend_accum);
            spec_accum /= float4(blend_accum);
        }
        reflection_light = spec_accum;
        ambient_light = amb_accum;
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
    process_gi(param_1, param_2, param_3, param_4, (*spvDescriptorSet0.scene_data), spvDescriptorSet0.linear_sampler, params, spvDescriptorSet0.linear_sampler_with_mipmaps, (*spvDescriptorSet0.voxel_gi_instances), spvDescriptorSet0.voxel_gi_textures, spvDescriptorSet0.normal_roughness_buffer, gl_GlobalInvocationID, spvDescriptorSet0.voxel_gi_buffer);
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

