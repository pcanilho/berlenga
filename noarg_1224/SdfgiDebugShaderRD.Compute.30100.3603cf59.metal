#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_float3 grid_size;
    uint max_cascades;
    int2 screen_size;
    float y_mult;
    float z_near;
    float3x4 inv_projection;
    float cam_basis[3][3];
    float cam_origin[3];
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

static inline __attribute__((always_inline))
float3 linear_to_srgb(thread const float3& color)
{
    return select((float3(1.05499994754791259765625) * powr(color, float3(0.4166666567325592041015625))) - float3(0.054999999701976776123046875), color * 12.9200000762939453125, color < float3(0.003130800090730190277099609375));
}

kernel void main0(constant Cascades& cascades [[buffer(0)]], constant Params& params [[buffer(1)]], array<texture3d<float>, 8> sdf_cascades [[texture(0)]], array<texture3d<float>, 8> light_cascades [[texture(8)]], array<texture3d<float>, 8> aniso0_cascades [[texture(16)]], array<texture3d<float>, 8> aniso1_cascades [[texture(24)]], texture2d<float, access::write> screen_buffer [[texture(33)]], sampler linear_sampler [[sampler(0)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 screen_pos = int2(gl_GlobalInvocationID.xy);
    if (any(screen_pos >= params.screen_size))
    {
        return;
    }
    float3 ray_pos = float3(params.cam_origin[0], params.cam_origin[1], params.cam_origin[2]);
    float2 _91 = ((float2(screen_pos) / float2(params.screen_size)) * 2.0) - float2(1.0);
    float3 ray_dir;
    ray_dir.x = _91.x;
    ray_dir.y = _91.y;
    ray_dir.z = params.z_near;
    ray_dir = (float4(ray_dir, 1.0) * float4x4(float4(params.inv_projection[0].x, params.inv_projection[0].y, params.inv_projection[0].z, params.inv_projection[0].w), float4(params.inv_projection[1].x, params.inv_projection[1].y, params.inv_projection[1].z, params.inv_projection[1].w), float4(params.inv_projection[2].x, params.inv_projection[2].y, params.inv_projection[2].z, params.inv_projection[2].w), float4(0.0, 0.0, 0.0, 1.0))).xyz;
    float3 c0 = float3(params.cam_basis[0][0], params.cam_basis[0][1], params.cam_basis[0][2]);
    float3 c1 = float3(params.cam_basis[1][0], params.cam_basis[1][1], params.cam_basis[1][2]);
    float3 c2 = float3(params.cam_basis[2][0], params.cam_basis[2][1], params.cam_basis[2][2]);
    float3x3 cam_basis = float3x3(float3(c0), float3(c1), float3(c2));
    ray_dir = fast::normalize(cam_basis * ray_dir);
    ray_pos.y *= params.y_mult;
    ray_dir.y *= params.y_mult;
    ray_dir = fast::normalize(ray_dir);
    float3 pos_to_uvw = float3(1.0) / float3(params.grid_size);
    float3 light = float3(0.0);
    float blend = 0.0;
    float3 inv_dir = float3(1.0) / ray_dir;
    float rough = 0.5;
    bool hit = false;
    float3 uvw;
    for (uint i = 0u; i < params.max_cascades; i++)
    {
        float3 pos = ray_pos - float3(cascades.data[i].offset);
        pos *= cascades.data[i].to_cell;
        float3 t0 = (-pos) * inv_dir;
        float3 t1 = (float3(params.grid_size) - pos) * inv_dir;
        float3 tmax = fast::max(t0, t1);
        float max_advance = fast::min(tmax.x, fast::min(tmax.y, tmax.z));
        float advance = 0.0;
        hit = false;
        while (advance < max_advance)
        {
            uvw = (pos + (ray_dir * advance)) * pos_to_uvw;
            float _distance = (sdf_cascades[i].sample(linear_sampler, uvw, level(0.0)).x * 255.0) - 1.7000000476837158203125;
            if (_distance < 0.001000000047497451305389404296875)
            {
                hit = true;
                break;
            }
            advance += _distance;
        }
        if (!hit)
        {
            pos += (ray_dir * fast::min(advance, max_advance));
            pos /= float3(cascades.data[i].to_cell);
            pos += float3(cascades.data[i].offset);
            ray_pos = pos;
            continue;
        }
        float3 hit_normal = fast::normalize(float3(sdf_cascades[i].sample(linear_sampler, (uvw + float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x - sdf_cascades[i].sample(linear_sampler, (uvw - float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x, sdf_cascades[i].sample(linear_sampler, (uvw + float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x - sdf_cascades[i].sample(linear_sampler, (uvw - float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x, sdf_cascades[i].sample(linear_sampler, (uvw + float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x - sdf_cascades[i].sample(linear_sampler, (uvw - float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
        float3 hit_light = light_cascades[i].sample(linear_sampler, uvw, level(0.0)).xyz;
        float4 aniso0 = aniso0_cascades[i].sample(linear_sampler, uvw, level(0.0));
        float3 hit_aniso0 = aniso0.xyz;
        float3 hit_aniso1 = float3(aniso0.w, aniso1_cascades[i].sample(linear_sampler, uvw, level(0.0)).xy);
        hit_light *= (dot(fast::max(float3(0.0), hit_normal * hit_aniso0), float3(1.0)) + dot(fast::max(float3(0.0), (-hit_normal) * hit_aniso1), float3(1.0)));
        light = hit_light;
        break;
    }
    float3 param = light;
    screen_buffer.write(float4(fast::clamp(linear_to_srgb(param), float3(0.0), float3(1.0)), 1.0), uint2(screen_pos));
}

