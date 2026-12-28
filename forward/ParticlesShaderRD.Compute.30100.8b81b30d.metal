#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>
#include <metal_atomic>

using namespace metal;

struct Params
{
    float lifetime;
    uint clear;
    uint total_particles;
    uint trail_size;
    uint use_fractional_delta;
    uint sub_emitter_mode;
    uint can_emit;
    uint trail_pass;
};

struct Attractor
{
    float4x4 transform;
    packed_float3 extents;
    uint type;
    uint texture_index;
    float strength;
    float attenuation;
    float directionality;
};

struct Collider
{
    float4x4 transform;
    packed_float3 extents;
    uint type;
    uint texture_index;
    float scale;
    uint pad[2];
};

struct FrameParams
{
    uint emitting;
    float system_phase;
    float prev_system_phase;
    uint cycle;
    float explosiveness;
    float randomness;
    float time;
    float delta;
    uint frame;
    float amount_ratio;
    uint woken_from;
    uint pad2;
    uint random_seed;
    uint attractor_count;
    uint collider_count;
    float particle_size;
    float4x4 emission_transform;
    packed_float3 emitter_velocity;
    float interp_to_end;
    Attractor attractors[32];
    Collider colliders[32];
};

struct FrameHistory
{
    FrameParams data[1];
};

struct ParticleData
{
    float4x4 xform;
    packed_float3 velocity;
    uint flags;
    float4 color;
    float4 custom;
};

struct Particles
{
    ParticleData data[1];
};

struct ParticleEmission
{
    float4x4 xform;
    packed_float3 velocity;
    uint flags;
    float4 color;
    float4 custom;
};

struct SourceEmission
{
    int particle_count;
    uint pad0;
    uint pad1;
    uint pad2;
    ParticleEmission data[1];
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct DestEmission
{
    int particle_count;
    int particle_max;
    uint pad1;
    uint pad2;
    ParticleEmission data[1];
};

struct spvDescriptorSetBuffer0
{
    device GlobalShaderUniformData* __restrict global_shader_uniforms [[id(0)]];
    sampler SAMPLER_NEAREST_CLAMP [[id(1)]];
    sampler SAMPLER_LINEAR_CLAMP [[id(2)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_CLAMP [[id(3)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP [[id(4)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(5)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_CLAMP [[id(6)]];
    sampler SAMPLER_NEAREST_REPEAT [[id(7)]];
    sampler SAMPLER_LINEAR_REPEAT [[id(8)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_REPEAT [[id(9)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT [[id(10)]];
    sampler SAMPLER_NEAREST_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(11)]];
    sampler SAMPLER_LINEAR_WITH_MIPMAPS_ANISOTROPIC_REPEAT [[id(12)]];
};

struct spvDescriptorSetBuffer1
{
    device FrameHistory* __restrict frame_history [[id(0)]];
    device Particles* __restrict particles [[id(1)]];
    device SourceEmission* __restrict src_particles [[id(2)]];
    device DestEmission* __restrict dst_particles [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    array<texture3d<float>, 7> sdf_vec_textures [[id(0)]];
    texture2d<float> height_field_texture [[id(7)]];
};

static inline __attribute__((always_inline))
uint hash(thread uint& x)
{
    x = ((x >> 16u) ^ x) * 73244475u;
    x = ((x >> 16u) ^ x) * 73244475u;
    x = (x >> 16u) ^ x;
    return x;
}

static inline __attribute__((always_inline))
float3 safe_normalize(thread const float3& direction)
{
    if (length(direction) < 0.001000000047497451305389404296875)
    {
        return float3(0.0);
    }
    return fast::normalize(direction);
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint particle = gl_GlobalInvocationID.x;
    if (params.trail_size > 1u)
    {
        if (params.trail_pass != 0u)
        {
            if (particle >= (params.total_particles * (params.trail_size - 1u)))
            {
                return;
            }
            particle += ((particle / (params.trail_size - 1u)) + 1u);
        }
        else
        {
            if (particle >= params.total_particles)
            {
                return;
            }
            particle *= params.trail_size;
        }
    }
    if (particle >= (params.total_particles * params.trail_size))
    {
        return;
    }
    uint index = particle / params.trail_size;
    uint frame = particle % params.trail_size;
    bool apply_forces = true;
    bool apply_velocity = true;
    float local_delta = (*spvDescriptorSet1.frame_history).data[frame].delta;
    float mass = 1.0;
    bool restart = false;
    bool restart_position = false;
    bool restart_rotation_scale = false;
    bool restart_velocity = false;
    bool restart_color = false;
    bool restart_custom = false;
    bool _170 = particle >= (*spvDescriptorSet1.frame_history).data[0].woken_from;
    bool _177;
    if (_170)
    {
        _177 = !(params.trail_pass != 0u);
    }
    else
    {
        _177 = _170;
    }
    bool _183;
    if (_177)
    {
        _183 = params.trail_size == 1u;
    }
    else
    {
        _183 = _177;
    }
    bool woken = _183;
    if ((params.clear != 0u) || woken)
    {
        (*spvDescriptorSet1.particles).data[particle].color = float4(1.0);
        (*spvDescriptorSet1.particles).data[particle].custom = float4(0.0);
        (*spvDescriptorSet1.particles).data[particle].velocity = float3(0.0);
        (*spvDescriptorSet1.particles).data[particle].flags = 0u;
        (*spvDescriptorSet1.particles).data[particle].xform = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    if (params.trail_pass != 0u)
    {
        uint src_idx = index * params.trail_size;
        if (((*spvDescriptorSet1.particles).data[src_idx].flags & 2u) != 0u)
        {
            (*spvDescriptorSet1.particles).data[particle].color = (*spvDescriptorSet1.particles).data[src_idx].color;
            (*spvDescriptorSet1.particles).data[particle].custom = (*spvDescriptorSet1.particles).data[src_idx].custom;
            (*spvDescriptorSet1.particles).data[particle].velocity = float3((*spvDescriptorSet1.particles).data[src_idx].velocity);
            (*spvDescriptorSet1.particles).data[particle].flags = 4u | (((*spvDescriptorSet1.frame_history).data[0].frame & 65535u) << 16u);
            (*spvDescriptorSet1.particles).data[particle].xform = (*spvDescriptorSet1.particles).data[src_idx].xform;
        }
        if (!(((*spvDescriptorSet1.particles).data[src_idx].flags & 1u) != 0u))
        {
            (*spvDescriptorSet1.particles).data[particle].flags = 0u;
            return;
        }
        bool _280 = ((*spvDescriptorSet1.particles).data[particle].flags & 4u) != 0u;
        bool _292;
        if (_280)
        {
            _292 = ((*spvDescriptorSet1.particles).data[particle].flags >> 16u) == ((*spvDescriptorSet1.frame_history).data[frame].frame & 65535u);
        }
        else
        {
            _292 = _280;
        }
        if (_292)
        {
            (*spvDescriptorSet1.particles).data[particle].flags = 1u | ((*spvDescriptorSet1.particles).data[src_idx].flags & 4294901760u);
            return;
        }
    }
    else
    {
        (*spvDescriptorSet1.particles).data[particle].flags &= 4294967293u;
    }
    bool collided = false;
    float3 collision_normal = float3(0.0);
    float collision_depth = 0.0;
    float3 attractor_force = float3(0.0);
    if (((*spvDescriptorSet1.particles).data[particle].flags & 1u) != 0u)
    {
        float3 _325 = float3((*spvDescriptorSet1.particles).data[particle].velocity);
        float4 _329 = (*spvDescriptorSet1.particles).data[particle].xform[3];
        float3 _331 = _329.xyz + (_325 * local_delta);
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[0u] = _331.x;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[1u] = _331.y;
        ((device float*)&(*spvDescriptorSet1.particles).data[particle].xform[3])[2u] = _331.z;
    }
    if ((!(params.trail_pass != 0u)) && (params.sub_emitter_mode != 0u))
    {
        if (!(((*spvDescriptorSet1.particles).data[particle].flags & 1u) != 0u))
        {
            int _367 = atomic_fetch_add_explicit((device atomic_int*)&(*spvDescriptorSet1.src_particles).particle_count, -1, memory_order_relaxed);
            int src_index = _367 - 1;
            if (src_index >= 0)
            {
                (*spvDescriptorSet1.particles).data[particle].flags = 3u | ((*spvDescriptorSet1.frame_history).data[frame].cycle << 16u);
                restart = true;
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 1u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[3] = (*spvDescriptorSet1.src_particles).data[src_index].xform[3];
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[3] = float4(0.0, 0.0, 0.0, 1.0);
                    restart_position = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 2u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[0] = (*spvDescriptorSet1.src_particles).data[src_index].xform[0];
                    (*spvDescriptorSet1.particles).data[particle].xform[1] = (*spvDescriptorSet1.src_particles).data[src_index].xform[1];
                    (*spvDescriptorSet1.particles).data[particle].xform[2] = (*spvDescriptorSet1.src_particles).data[src_index].xform[2];
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].xform[0] = float4(1.0, 0.0, 0.0, 0.0);
                    (*spvDescriptorSet1.particles).data[particle].xform[1] = float4(0.0, 1.0, 0.0, 0.0);
                    (*spvDescriptorSet1.particles).data[particle].xform[2] = float4(0.0, 0.0, 1.0, 0.0);
                    restart_rotation_scale = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 4u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].velocity = float3((*spvDescriptorSet1.src_particles).data[src_index].velocity);
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].velocity = float3(0.0);
                    restart_velocity = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 8u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].color = (*spvDescriptorSet1.src_particles).data[src_index].color;
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].color = float4(1.0);
                    restart_color = true;
                }
                if (((*spvDescriptorSet1.src_particles).data[src_index].flags & 16u) != 0u)
                {
                    (*spvDescriptorSet1.particles).data[particle].custom = (*spvDescriptorSet1.src_particles).data[src_index].custom;
                }
                else
                {
                    (*spvDescriptorSet1.particles).data[particle].custom = float4(0.0);
                    restart_custom = true;
                }
            }
        }
    }
    else
    {
        if ((*spvDescriptorSet1.frame_history).data[frame].emitting != 0u)
        {
            float restart_phase = float(index) / float(params.total_particles);
            if ((*spvDescriptorSet1.frame_history).data[frame].randomness > 0.0)
            {
                uint seed = (*spvDescriptorSet1.frame_history).data[frame].cycle;
                if (restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].system_phase)
                {
                    seed--;
                }
                seed *= params.total_particles;
                seed += index;
                uint param = seed;
                uint _514 = hash(param);
                float random = float(_514 % 65536u) / 65536.0;
                restart_phase += ((((*spvDescriptorSet1.frame_history).data[frame].randomness * random) * 1.0) / float(params.total_particles));
            }
            restart_phase *= (1.0 - (*spvDescriptorSet1.frame_history).data[frame].explosiveness);
            if ((*spvDescriptorSet1.frame_history).data[frame].system_phase > (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase)
            {
                bool _551 = restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase;
                bool _559;
                if (_551)
                {
                    _559 = restart_phase < (*spvDescriptorSet1.frame_history).data[frame].system_phase;
                }
                else
                {
                    _559 = _551;
                }
                if (_559)
                {
                    restart = true;
                    if (params.use_fractional_delta != 0u)
                    {
                        local_delta = ((*spvDescriptorSet1.frame_history).data[frame].system_phase - restart_phase) * params.lifetime;
                    }
                }
            }
            else
            {
                if ((*spvDescriptorSet1.frame_history).data[frame].delta > 0.0)
                {
                    if (restart_phase >= (*spvDescriptorSet1.frame_history).data[frame].prev_system_phase)
                    {
                        restart = true;
                        if (params.use_fractional_delta != 0u)
                        {
                            local_delta = ((1.0 - restart_phase) + (*spvDescriptorSet1.frame_history).data[frame].system_phase) * params.lifetime;
                        }
                    }
                    else
                    {
                        if (restart_phase < (*spvDescriptorSet1.frame_history).data[frame].system_phase)
                        {
                            restart = true;
                            if (params.use_fractional_delta != 0u)
                            {
                                local_delta = ((*spvDescriptorSet1.frame_history).data[frame].system_phase - restart_phase) * params.lifetime;
                            }
                        }
                    }
                }
            }
            bool _632;
            if (woken)
            {
                _632 = (*spvDescriptorSet1.frame_history).data[frame].explosiveness >= 1.0;
            }
            else
            {
                _632 = woken;
            }
            if (_632)
            {
                restart = true;
            }
            if (params.trail_pass != 0u)
            {
                restart = false;
            }
            if (restart)
            {
                uint _648;
                if ((*spvDescriptorSet1.frame_history).data[frame].emitting != 0u)
                {
                    _648 = 3u | ((*spvDescriptorSet1.frame_history).data[frame].cycle << 16u);
                }
                else
                {
                    _648 = 0u;
                }
                (*spvDescriptorSet1.particles).data[particle].flags = _648;
                restart_position = true;
                restart_rotation_scale = true;
                restart_velocity = true;
                restart_color = true;
                restart_custom = true;
            }
        }
    }
    bool particle_active = ((*spvDescriptorSet1.particles).data[particle].flags & 1u) != 0u;
    uint particle_number = (((*spvDescriptorSet1.particles).data[particle].flags >> 16u) * params.total_particles) + index;
    if (restart && particle_active)
    {
    }
    if (particle_active)
    {
        float3 dir;
        float amount;
        for (uint i = 0u; i < (*spvDescriptorSet1.frame_history).data[frame].attractor_count; i++)
        {
            float3 rel_vec = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz - (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[3].xyz;
            float3 local_pos = rel_vec * float3x3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz);
            switch ((*spvDescriptorSet1.frame_history).data[frame].attractors[i].type)
            {
                case 0u:
                {
                    float3 param_1 = rel_vec;
                    dir = safe_normalize(param_1);
                    float d = length(local_pos) / ((device float*)&(*spvDescriptorSet1.frame_history).data[frame].attractors[i].extents)[0u];
                    if (d > 1.0)
                    {
                        continue;
                    }
                    amount = fast::max(0.0, 1.0 - d);
                    break;
                }
                case 1u:
                {
                    float3 param_2 = rel_vec;
                    dir = safe_normalize(param_2);
                    float3 abs_pos = abs(local_pos / float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].extents));
                    float d_1 = fast::max(abs_pos.x, fast::max(abs_pos.y, abs_pos.z));
                    if (d_1 > 1.0)
                    {
                        continue;
                    }
                    amount = fast::max(0.0, 1.0 - d_1);
                    break;
                }
                case 2u:
                {
                    float3 uvw_pos = ((local_pos / float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].extents)) + float3(1.0)) * 0.5;
                    bool _795 = any(uvw_pos < float3(0.0));
                    bool _803;
                    if (!_795)
                    {
                        _803 = any(uvw_pos > float3(1.0));
                    }
                    else
                    {
                        _803 = _795;
                    }
                    if (_803)
                    {
                        continue;
                    }
                    float3 s = (spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].attractors[i].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos, level(0.0)).xyz * (-2.0)) + float3(1.0);
                    float3 param_3 = s;
                    dir = float3x3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz) * safe_normalize(param_3);
                    amount = length(s);
                    break;
                }
            }
            amount = powr(amount, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].attenuation);
            float3 param_4 = mix(dir, (*spvDescriptorSet1.frame_history).data[frame].attractors[i].transform[2].xyz, float3((*spvDescriptorSet1.frame_history).data[frame].attractors[i].directionality));
            dir = safe_normalize(param_4);
            attractor_force -= ((dir * (mass * amount)) * (*spvDescriptorSet1.frame_history).data[frame].attractors[i].strength);
        }
        float particle_size = (*spvDescriptorSet1.frame_history).data[frame].particle_size;
        bool _896 = (*spvDescriptorSet1.frame_history).data[frame].collider_count == 1u;
        bool _904;
        if (_896)
        {
            _904 = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].type == 4u;
        }
        else
        {
            _904 = _896;
        }
        if (_904)
        {
            float2 pos = (*spvDescriptorSet1.particles).data[particle].xform[3].xy;
            float4 to_sdf_x = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[0];
            float4 to_sdf_y = (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[1];
            float2 sdf_pos = float2(dot(float4(pos, 0.0, 1.0), to_sdf_x), dot(float4(pos, 0.0, 1.0), to_sdf_y));
            float4 sdf_to_screen = float4((*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[0], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[1], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].extents[2], (*spvDescriptorSet1.frame_history).data[frame].colliders[0].scale);
            float2 uv_pos = (sdf_pos * sdf_to_screen.xy) + sdf_to_screen.zw;
            bool _960 = all(uv_pos > float2(0.0));
            bool _967;
            if (_960)
            {
                _967 = all(uv_pos < float2(1.0));
            }
            else
            {
                _967 = _960;
            }
            if (_967)
            {
                float2 pos2 = pos + float2(0.0, particle_size);
                float2 sdf_pos2 = float2(dot(float4(pos2, 0.0, 1.0), to_sdf_x), dot(float4(pos2, 0.0, 1.0), to_sdf_y));
                float sdf_particle_size = distance(sdf_pos, sdf_pos2);
                float d_2 = spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uv_pos, level(0.0)).x * 16384.0;
                d_2 -= sdf_particle_size;
                if (d_2 < 0.0)
                {
                    float2 n = fast::normalize(float2(spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos + float2(0.001000000047497451305389404296875, 0.0)), level(0.0)).x - spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos - float2(0.001000000047497451305389404296875, 0.0)), level(0.0)).x, spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos + float2(0.0, 0.001000000047497451305389404296875)), level(0.0)).x - spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uv_pos - float2(0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                    collided = true;
                    sdf_pos2 = sdf_pos + (n * d_2);
                    pos2 = float2(dot(float4(sdf_pos2, 0.0, 1.0), (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[2]), dot(float4(sdf_pos2, 0.0, 1.0), (*spvDescriptorSet1.frame_history).data[frame].colliders[0].transform[3]));
                    n = pos - pos2;
                    collision_normal = fast::normalize(float3(n, 0.0));
                    collision_depth = length(n);
                }
            }
        }
        else
        {
            float depth;
            float3 normal;
            for (uint i_1 = 0u; i_1 < (*spvDescriptorSet1.frame_history).data[frame].collider_count; i_1++)
            {
                bool col = false;
                float3 rel_vec_1 = (*spvDescriptorSet1.particles).data[particle].xform[3].xyz - (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[3].xyz;
                float3 local_pos_1 = rel_vec_1 * float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz);
                switch ((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].type)
                {
                    case 0u:
                    {
                        float d_3 = length(rel_vec_1) - (particle_size + ((device float*)&(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)[0u]);
                        if (d_3 <= 0.001000000047497451305389404296875)
                        {
                            col = true;
                            depth = -d_3;
                            normal = fast::normalize(rel_vec_1);
                        }
                        break;
                    }
                    case 1u:
                    {
                        float3 abs_pos_1 = abs(local_pos_1);
                        float3 sgn_pos = sign(local_pos_1);
                        if (any(abs_pos_1 > float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)))
                        {
                            float3 closest = fast::min(abs_pos_1, float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents));
                            float3 rel = abs_pos_1 - closest;
                            depth = length(rel) - particle_size;
                            if (depth <= 0.001000000047497451305389404296875)
                            {
                                col = true;
                                normal = float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz) * (fast::normalize(rel) * sgn_pos);
                                depth = -depth;
                            }
                        }
                        else
                        {
                            float3 axis_len = float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents) - abs_pos_1;
                            if (all(axis_len.xx < axis_len.yz))
                            {
                                normal = float3(1.0, 0.0, 0.0);
                            }
                            else
                            {
                                if (all(axis_len.yy < axis_len.xz))
                                {
                                    normal = float3(0.0, 1.0, 0.0);
                                }
                                else
                                {
                                    normal = float3(0.0, 0.0, 1.0);
                                }
                            }
                            col = true;
                            depth = dot(normal * axis_len, float3(1.0)) + particle_size;
                            normal = float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz) * (normal * sgn_pos);
                        }
                        break;
                    }
                    case 2u:
                    {
                        float3 apos = abs(local_pos_1);
                        float extra_dist = 0.0;
                        if (any(apos > float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)))
                        {
                            float3 mpos = fast::min(apos, float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents));
                            extra_dist = distance(mpos, apos);
                        }
                        if (extra_dist > particle_size)
                        {
                            continue;
                        }
                        float3 uvw_pos_1 = ((local_pos_1 / float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5);
                        float s_1 = spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos_1, level(0.0)).x;
                        s_1 *= (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].scale;
                        s_1 += extra_dist;
                        if (s_1 <= (particle_size + 0.001000000047497451305389404296875))
                        {
                            col = true;
                            depth = particle_size - s_1;
                            normal = float3x3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[0].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[1].xyz, (*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].transform[2].xyz) * fast::normalize(float3(spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x - spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x, spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x - spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x, spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x - spvDescriptorSet2.sdf_vec_textures[(*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].texture_index].sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                        }
                        break;
                    }
                    case 3u:
                    {
                        float3 local_pos_bottom = local_pos_1;
                        local_pos_bottom.y -= particle_size;
                        if (any(abs(local_pos_bottom) > float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)))
                        {
                            continue;
                        }
                        float3 uvw_pos_2 = ((local_pos_bottom / float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5);
                        float y = spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, uvw_pos_2.xz, level(0.0)).x;
                        if ((y + 0.001000000047497451305389404296875) >= uvw_pos_2.y)
                        {
                            float3 pos1 = ((float3(uvw_pos_2.x, y, uvw_pos_2.z) * 2.0) - float3(1.0)) * float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents);
                            float3 pos2_1 = ((float3(uvw_pos_2.x + 0.0001220703125, spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_2.xz + float2(0.0001220703125, 0.0)), level(0.0)).x, uvw_pos_2.z) * 2.0) - float3(1.0)) * float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents);
                            float3 pos3 = ((float3(uvw_pos_2.x, spvDescriptorSet2.height_field_texture.sample(spvDescriptorSet0.SAMPLER_LINEAR_CLAMP, (uvw_pos_2.xz + float2(0.0, 0.0001220703125)), level(0.0)).x, uvw_pos_2.z + 0.0001220703125) * 2.0) - float3(1.0)) * float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents);
                            normal = fast::normalize(cross(pos1 - pos2_1, pos1 - pos3));
                            float local_y = (((local_pos_1 / float3((*spvDescriptorSet1.frame_history).data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5)).y;
                            col = true;
                            depth = dot(normal, pos1) - dot(normal, local_pos_bottom);
                        }
                        break;
                    }
                }
                if (col)
                {
                    if (!collided)
                    {
                        collided = true;
                        collision_normal = normal;
                        collision_depth = depth;
                    }
                    else
                    {
                        float3 c = collision_normal * collision_depth;
                        c += (normal * fast::max(0.0, depth - dot(normal, c)));
                        collision_normal = fast::normalize(c);
                        collision_depth = length(c);
                    }
                }
            }
        }
    }
    if (particle_active)
    {
        (*spvDescriptorSet1.particles).data[particle].color = float4(1.0);
    }
    (*spvDescriptorSet1.particles).data[particle].flags &= 4294967294u;
    if (particle_active)
    {
        (*spvDescriptorSet1.particles).data[particle].flags |= 1u;
    }
}

