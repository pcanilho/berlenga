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

kernel void main0(device FrameHistory& __restrict frame_history [[buffer(0)]], device Particles& __restrict particles [[buffer(1)]], device SourceEmission& __restrict src_particles [[buffer(2)]], constant Params& params [[buffer(3)]], array<texture3d<float>, 7> sdf_vec_textures [[texture(0)]], texture2d<float> height_field_texture [[texture(7)]], sampler SAMPLER_LINEAR_CLAMP [[sampler(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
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
    float local_delta = frame_history.data[frame].delta;
    float mass = 1.0;
    bool restart = false;
    bool restart_position = false;
    bool restart_rotation_scale = false;
    bool restart_velocity = false;
    bool restart_color = false;
    bool restart_custom = false;
    bool _170 = particle >= frame_history.data[0].woken_from;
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
        particles.data[particle].color = float4(1.0);
        particles.data[particle].custom = float4(0.0);
        particles.data[particle].velocity = float3(0.0);
        particles.data[particle].flags = 0u;
        particles.data[particle].xform = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    if (params.trail_pass != 0u)
    {
        uint src_idx = index * params.trail_size;
        if ((particles.data[src_idx].flags & 2u) != 0u)
        {
            particles.data[particle].color = particles.data[src_idx].color;
            particles.data[particle].custom = particles.data[src_idx].custom;
            particles.data[particle].velocity = float3(particles.data[src_idx].velocity);
            particles.data[particle].flags = 4u | ((frame_history.data[0].frame & 65535u) << 16u);
            particles.data[particle].xform = particles.data[src_idx].xform;
        }
        if (!((particles.data[src_idx].flags & 1u) != 0u))
        {
            particles.data[particle].flags = 0u;
            return;
        }
        bool _280 = (particles.data[particle].flags & 4u) != 0u;
        bool _292;
        if (_280)
        {
            _292 = (particles.data[particle].flags >> 16u) == (frame_history.data[frame].frame & 65535u);
        }
        else
        {
            _292 = _280;
        }
        if (_292)
        {
            particles.data[particle].flags = 1u | (particles.data[src_idx].flags & 4294901760u);
            return;
        }
    }
    else
    {
        particles.data[particle].flags &= 4294967293u;
    }
    bool collided = false;
    float3 collision_normal = float3(0.0);
    float collision_depth = 0.0;
    float3 attractor_force = float3(0.0);
    if ((particles.data[particle].flags & 1u) != 0u)
    {
        float3 _325 = float3(particles.data[particle].velocity);
        float4 _329 = particles.data[particle].xform[3];
        float3 _331 = _329.xyz + (_325 * local_delta);
        ((device float*)&particles.data[particle].xform[3])[0u] = _331.x;
        ((device float*)&particles.data[particle].xform[3])[1u] = _331.y;
        ((device float*)&particles.data[particle].xform[3])[2u] = _331.z;
    }
    if ((!(params.trail_pass != 0u)) && (params.sub_emitter_mode != 0u))
    {
        if (!((particles.data[particle].flags & 1u) != 0u))
        {
            int _367 = atomic_fetch_add_explicit((device atomic_int*)&src_particles.particle_count, -1, memory_order_relaxed);
            int src_index = _367 - 1;
            if (src_index >= 0)
            {
                particles.data[particle].flags = 3u | (frame_history.data[frame].cycle << 16u);
                restart = true;
                if ((src_particles.data[src_index].flags & 1u) != 0u)
                {
                    particles.data[particle].xform[3] = src_particles.data[src_index].xform[3];
                }
                else
                {
                    particles.data[particle].xform[3] = float4(0.0, 0.0, 0.0, 1.0);
                    restart_position = true;
                }
                if ((src_particles.data[src_index].flags & 2u) != 0u)
                {
                    particles.data[particle].xform[0] = src_particles.data[src_index].xform[0];
                    particles.data[particle].xform[1] = src_particles.data[src_index].xform[1];
                    particles.data[particle].xform[2] = src_particles.data[src_index].xform[2];
                }
                else
                {
                    particles.data[particle].xform[0] = float4(1.0, 0.0, 0.0, 0.0);
                    particles.data[particle].xform[1] = float4(0.0, 1.0, 0.0, 0.0);
                    particles.data[particle].xform[2] = float4(0.0, 0.0, 1.0, 0.0);
                    restart_rotation_scale = true;
                }
                if ((src_particles.data[src_index].flags & 4u) != 0u)
                {
                    particles.data[particle].velocity = float3(src_particles.data[src_index].velocity);
                }
                else
                {
                    particles.data[particle].velocity = float3(0.0);
                    restart_velocity = true;
                }
                if ((src_particles.data[src_index].flags & 8u) != 0u)
                {
                    particles.data[particle].color = src_particles.data[src_index].color;
                }
                else
                {
                    particles.data[particle].color = float4(1.0);
                    restart_color = true;
                }
                if ((src_particles.data[src_index].flags & 16u) != 0u)
                {
                    particles.data[particle].custom = src_particles.data[src_index].custom;
                }
                else
                {
                    particles.data[particle].custom = float4(0.0);
                    restart_custom = true;
                }
            }
        }
    }
    else
    {
        if (frame_history.data[frame].emitting != 0u)
        {
            float restart_phase = float(index) / float(params.total_particles);
            if (frame_history.data[frame].randomness > 0.0)
            {
                uint seed = frame_history.data[frame].cycle;
                if (restart_phase >= frame_history.data[frame].system_phase)
                {
                    seed--;
                }
                seed *= params.total_particles;
                seed += index;
                uint param = seed;
                uint _514 = hash(param);
                float random = float(_514 % 65536u) / 65536.0;
                restart_phase += (((frame_history.data[frame].randomness * random) * 1.0) / float(params.total_particles));
            }
            restart_phase *= (1.0 - frame_history.data[frame].explosiveness);
            if (frame_history.data[frame].system_phase > frame_history.data[frame].prev_system_phase)
            {
                bool _551 = restart_phase >= frame_history.data[frame].prev_system_phase;
                bool _559;
                if (_551)
                {
                    _559 = restart_phase < frame_history.data[frame].system_phase;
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
                        local_delta = (frame_history.data[frame].system_phase - restart_phase) * params.lifetime;
                    }
                }
            }
            else
            {
                if (frame_history.data[frame].delta > 0.0)
                {
                    if (restart_phase >= frame_history.data[frame].prev_system_phase)
                    {
                        restart = true;
                        if (params.use_fractional_delta != 0u)
                        {
                            local_delta = ((1.0 - restart_phase) + frame_history.data[frame].system_phase) * params.lifetime;
                        }
                    }
                    else
                    {
                        if (restart_phase < frame_history.data[frame].system_phase)
                        {
                            restart = true;
                            if (params.use_fractional_delta != 0u)
                            {
                                local_delta = (frame_history.data[frame].system_phase - restart_phase) * params.lifetime;
                            }
                        }
                    }
                }
            }
            bool _632;
            if (woken)
            {
                _632 = frame_history.data[frame].explosiveness >= 1.0;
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
                if (frame_history.data[frame].emitting != 0u)
                {
                    _648 = 3u | (frame_history.data[frame].cycle << 16u);
                }
                else
                {
                    _648 = 0u;
                }
                particles.data[particle].flags = _648;
                restart_position = true;
                restart_rotation_scale = true;
                restart_velocity = true;
                restart_color = true;
                restart_custom = true;
            }
        }
    }
    bool particle_active = (particles.data[particle].flags & 1u) != 0u;
    uint particle_number = ((particles.data[particle].flags >> 16u) * params.total_particles) + index;
    if (restart && particle_active)
    {
    }
    if (particle_active)
    {
        float3 dir;
        float amount;
        for (uint i = 0u; i < frame_history.data[frame].attractor_count; i++)
        {
            float3 rel_vec = particles.data[particle].xform[3].xyz - frame_history.data[frame].attractors[i].transform[3].xyz;
            float3 local_pos = rel_vec * float3x3(frame_history.data[frame].attractors[i].transform[0].xyz, frame_history.data[frame].attractors[i].transform[1].xyz, frame_history.data[frame].attractors[i].transform[2].xyz);
            switch (frame_history.data[frame].attractors[i].type)
            {
                case 0u:
                {
                    float3 param_1 = rel_vec;
                    dir = safe_normalize(param_1);
                    float d = length(local_pos) / ((device float*)&frame_history.data[frame].attractors[i].extents)[0u];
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
                    float3 abs_pos = abs(local_pos / float3(frame_history.data[frame].attractors[i].extents));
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
                    float3 uvw_pos = ((local_pos / float3(frame_history.data[frame].attractors[i].extents)) + float3(1.0)) * 0.5;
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
                    float3 s = (sdf_vec_textures[frame_history.data[frame].attractors[i].texture_index].sample(SAMPLER_LINEAR_CLAMP, uvw_pos, level(0.0)).xyz * (-2.0)) + float3(1.0);
                    float3 param_3 = s;
                    dir = float3x3(frame_history.data[frame].attractors[i].transform[0].xyz, frame_history.data[frame].attractors[i].transform[1].xyz, frame_history.data[frame].attractors[i].transform[2].xyz) * safe_normalize(param_3);
                    amount = length(s);
                    break;
                }
            }
            amount = powr(amount, frame_history.data[frame].attractors[i].attenuation);
            float3 param_4 = mix(dir, frame_history.data[frame].attractors[i].transform[2].xyz, float3(frame_history.data[frame].attractors[i].directionality));
            dir = safe_normalize(param_4);
            attractor_force -= ((dir * (mass * amount)) * frame_history.data[frame].attractors[i].strength);
        }
        float particle_size = frame_history.data[frame].particle_size;
        bool _896 = frame_history.data[frame].collider_count == 1u;
        bool _904;
        if (_896)
        {
            _904 = frame_history.data[frame].colliders[0].type == 4u;
        }
        else
        {
            _904 = _896;
        }
        if (_904)
        {
            float2 pos = particles.data[particle].xform[3].xy;
            float4 to_sdf_x = frame_history.data[frame].colliders[0].transform[0];
            float4 to_sdf_y = frame_history.data[frame].colliders[0].transform[1];
            float2 sdf_pos = float2(dot(float4(pos, 0.0, 1.0), to_sdf_x), dot(float4(pos, 0.0, 1.0), to_sdf_y));
            float4 sdf_to_screen = float4(frame_history.data[frame].colliders[0].extents[0], frame_history.data[frame].colliders[0].extents[1], frame_history.data[frame].colliders[0].extents[2], frame_history.data[frame].colliders[0].scale);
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
                float d_2 = height_field_texture.sample(SAMPLER_LINEAR_CLAMP, uv_pos, level(0.0)).x * 16384.0;
                d_2 -= sdf_particle_size;
                if (d_2 < 0.0)
                {
                    float2 n = fast::normalize(float2(height_field_texture.sample(SAMPLER_LINEAR_CLAMP, (uv_pos + float2(0.001000000047497451305389404296875, 0.0)), level(0.0)).x - height_field_texture.sample(SAMPLER_LINEAR_CLAMP, (uv_pos - float2(0.001000000047497451305389404296875, 0.0)), level(0.0)).x, height_field_texture.sample(SAMPLER_LINEAR_CLAMP, (uv_pos + float2(0.0, 0.001000000047497451305389404296875)), level(0.0)).x - height_field_texture.sample(SAMPLER_LINEAR_CLAMP, (uv_pos - float2(0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                    collided = true;
                    sdf_pos2 = sdf_pos + (n * d_2);
                    pos2 = float2(dot(float4(sdf_pos2, 0.0, 1.0), frame_history.data[frame].colliders[0].transform[2]), dot(float4(sdf_pos2, 0.0, 1.0), frame_history.data[frame].colliders[0].transform[3]));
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
            for (uint i_1 = 0u; i_1 < frame_history.data[frame].collider_count; i_1++)
            {
                bool col = false;
                float3 rel_vec_1 = particles.data[particle].xform[3].xyz - frame_history.data[frame].colliders[i_1].transform[3].xyz;
                float3 local_pos_1 = rel_vec_1 * float3x3(frame_history.data[frame].colliders[i_1].transform[0].xyz, frame_history.data[frame].colliders[i_1].transform[1].xyz, frame_history.data[frame].colliders[i_1].transform[2].xyz);
                switch (frame_history.data[frame].colliders[i_1].type)
                {
                    case 0u:
                    {
                        float d_3 = length(rel_vec_1) - (particle_size + ((device float*)&frame_history.data[frame].colliders[i_1].extents)[0u]);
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
                        if (any(abs_pos_1 > float3(frame_history.data[frame].colliders[i_1].extents)))
                        {
                            float3 closest = fast::min(abs_pos_1, float3(frame_history.data[frame].colliders[i_1].extents));
                            float3 rel = abs_pos_1 - closest;
                            depth = length(rel) - particle_size;
                            if (depth <= 0.001000000047497451305389404296875)
                            {
                                col = true;
                                normal = float3x3(frame_history.data[frame].colliders[i_1].transform[0].xyz, frame_history.data[frame].colliders[i_1].transform[1].xyz, frame_history.data[frame].colliders[i_1].transform[2].xyz) * (fast::normalize(rel) * sgn_pos);
                                depth = -depth;
                            }
                        }
                        else
                        {
                            float3 axis_len = float3(frame_history.data[frame].colliders[i_1].extents) - abs_pos_1;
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
                            normal = float3x3(frame_history.data[frame].colliders[i_1].transform[0].xyz, frame_history.data[frame].colliders[i_1].transform[1].xyz, frame_history.data[frame].colliders[i_1].transform[2].xyz) * (normal * sgn_pos);
                        }
                        break;
                    }
                    case 2u:
                    {
                        float3 apos = abs(local_pos_1);
                        float extra_dist = 0.0;
                        if (any(apos > float3(frame_history.data[frame].colliders[i_1].extents)))
                        {
                            float3 mpos = fast::min(apos, float3(frame_history.data[frame].colliders[i_1].extents));
                            extra_dist = distance(mpos, apos);
                        }
                        if (extra_dist > particle_size)
                        {
                            continue;
                        }
                        float3 uvw_pos_1 = ((local_pos_1 / float3(frame_history.data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5);
                        float s_1 = sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, uvw_pos_1, level(0.0)).x;
                        s_1 *= frame_history.data[frame].colliders[i_1].scale;
                        s_1 += extra_dist;
                        if (s_1 <= (particle_size + 0.001000000047497451305389404296875))
                        {
                            col = true;
                            depth = particle_size - s_1;
                            normal = float3x3(frame_history.data[frame].colliders[i_1].transform[0].xyz, frame_history.data[frame].colliders[i_1].transform[1].xyz, frame_history.data[frame].colliders[i_1].transform[2].xyz) * fast::normalize(float3(sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x - sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.001000000047497451305389404296875, 0.0, 0.0)), level(0.0)).x, sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x - sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.0, 0.001000000047497451305389404296875, 0.0)), level(0.0)).x, sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_1 + float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x - sdf_vec_textures[frame_history.data[frame].colliders[i_1].texture_index].sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_1 - float3(0.0, 0.0, 0.001000000047497451305389404296875)), level(0.0)).x));
                        }
                        break;
                    }
                    case 3u:
                    {
                        float3 local_pos_bottom = local_pos_1;
                        local_pos_bottom.y -= particle_size;
                        if (any(abs(local_pos_bottom) > float3(frame_history.data[frame].colliders[i_1].extents)))
                        {
                            continue;
                        }
                        float3 uvw_pos_2 = ((local_pos_bottom / float3(frame_history.data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5);
                        float y = height_field_texture.sample(SAMPLER_LINEAR_CLAMP, uvw_pos_2.xz, level(0.0)).x;
                        if ((y + 0.001000000047497451305389404296875) >= uvw_pos_2.y)
                        {
                            float3 pos1 = ((float3(uvw_pos_2.x, y, uvw_pos_2.z) * 2.0) - float3(1.0)) * float3(frame_history.data[frame].colliders[i_1].extents);
                            float3 pos2_1 = ((float3(uvw_pos_2.x + 0.0001220703125, height_field_texture.sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_2.xz + float2(0.0001220703125, 0.0)), level(0.0)).x, uvw_pos_2.z) * 2.0) - float3(1.0)) * float3(frame_history.data[frame].colliders[i_1].extents);
                            float3 pos3 = ((float3(uvw_pos_2.x, height_field_texture.sample(SAMPLER_LINEAR_CLAMP, (uvw_pos_2.xz + float2(0.0, 0.0001220703125)), level(0.0)).x, uvw_pos_2.z + 0.0001220703125) * 2.0) - float3(1.0)) * float3(frame_history.data[frame].colliders[i_1].extents);
                            normal = fast::normalize(cross(pos1 - pos2_1, pos1 - pos3));
                            float local_y = (((local_pos_1 / float3(frame_history.data[frame].colliders[i_1].extents)) * 0.5) + float3(0.5)).y;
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
        particles.data[particle].color = float4(1.0);
    }
    particles.data[particle].flags &= 4294967294u;
    if (particle_active)
    {
        particles.data[particle].flags |= 1u;
    }
}

