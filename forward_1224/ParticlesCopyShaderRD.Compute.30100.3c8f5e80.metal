#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    packed_float3 sort_direction;
    uint total_particles;
    uint trail_size;
    uint trail_total;
    float frame_delta;
    float frame_remainder;
    packed_float3 align_up;
    uint align_mode;
    uint lifetime_split;
    uint lifetime_reverse;
    uint motion_vectors_current_offset;
    uint flags;
    float inv_emission_transform[12];
    uint align_channel_filter;
    uint align_axis;
    uint woken_from;
    uint motion_vectors_previous_offset;
};

struct ParticleData
{
    float4x4 xform;
    packed_float3 velocity;
    uint flags;
    float4 color;
    float4 custom;
    float4 userdata[5];
};

struct Particles
{
    ParticleData data[1];
};

struct TrailBindPoses
{
    float4x4 data[1];
};

struct Transforms
{
    float4 data[1];
};

struct spvDescriptorSetBuffer0
{
    device Particles* __restrict particles [[id(0)]];
    device Transforms* __restrict instances [[id(1)]];
};

struct spvDescriptorSetBuffer2
{
    device TrailBindPoses* __restrict trail_bind_poses [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint particle = gl_GlobalInvocationID.x;
    if (particle >= params.total_particles)
    {
        return;
    }
    if ((params.flags & 1u) != 0u)
    {
        if (params.trail_size > 1u)
        {
            uint limit = (params.total_particles / params.trail_size) - params.lifetime_split;
            uint base_index = particle / params.trail_size;
            uint base_offset = particle % params.trail_size;
            if (params.lifetime_reverse != 0u)
            {
                base_index = ((params.total_particles / params.trail_size) - base_index) - 1u;
            }
            if (base_index < limit)
            {
                base_index = params.lifetime_split + base_index;
            }
            else
            {
                base_index -= limit;
            }
            particle = (base_index * params.trail_size) + base_offset;
        }
        else
        {
            uint limit_1 = params.total_particles - params.lifetime_split;
            if (params.lifetime_reverse != 0u)
            {
                particle = (params.total_particles - particle) - 1u;
            }
            if (particle < limit_1)
            {
                particle = params.lifetime_split + particle;
            }
            else
            {
                particle -= limit_1;
            }
        }
    }
    bool _146 = ((*spvDescriptorSet0.particles).data[particle].flags & 1u) != 0u;
    bool _156;
    if (!_146)
    {
        _156 = ((*spvDescriptorSet0.particles).data[particle].flags & 4u) != 0u;
    }
    else
    {
        _156 = _146;
    }
    float4x4 txform;
    if (_156)
    {
        txform = (*spvDescriptorSet0.particles).data[particle].xform;
        if (params.trail_size > 1u)
        {
            uint part_ofs = particle % params.trail_size;
            float natural_ofs = fract((float(part_ofs) / float(params.trail_size)) * float(params.trail_total)) * params.frame_delta;
            float4 _202 = txform[3];
            float3 _204 = _202.xyz - (float3((*spvDescriptorSet0.particles).data[particle].velocity) * natural_ofs);
            txform[3].x = _204.x;
            txform[3].y = _204.y;
            txform[3].z = _204.z;
        }
        switch (params.align_mode)
        {
            case 0u:
            {
                break;
            }
            case 1u:
            {
                float angle = 0.0;
                switch (params.align_channel_filter)
                {
                    case 1u:
                    {
                        angle = ((device float*)&(*spvDescriptorSet0.particles).data[particle].custom)[0u];
                        break;
                    }
                    case 2u:
                    {
                        angle = ((device float*)&(*spvDescriptorSet0.particles).data[particle].custom)[1u];
                        break;
                    }
                    case 3u:
                    {
                        angle = ((device float*)&(*spvDescriptorSet0.particles).data[particle].custom)[2u];
                        break;
                    }
                    case 4u:
                    {
                        angle = ((device float*)&(*spvDescriptorSet0.particles).data[particle].custom)[3u];
                        break;
                    }
                }
                float3 axis = fast::normalize(float3(params.sort_direction));
                float s = sin(angle);
                float c = cos(angle);
                float oc = 1.0 - c;
                float3x3 rotated = float3x3(float3(((oc * axis.x) * axis.x) + c, ((oc * axis.x) * axis.y) - (axis.z * s), ((oc * axis.z) * axis.x) + (axis.y * s)), float3(((oc * axis.x) * axis.y) + (axis.z * s), ((oc * axis.y) * axis.y) + c, ((oc * axis.y) * axis.z) - (axis.x * s)), float3(((oc * axis.z) * axis.x) - (axis.y * s), ((oc * axis.y) * axis.z) + (axis.x * s), ((oc * axis.z) * axis.z) + c));
                float3 new_up = rotated * float3(params.align_up);
                float3x3 local = float3x3(float3(fast::normalize(cross(new_up, float3(params.sort_direction)))), float3(new_up), float3(params.sort_direction[0], params.sort_direction[1], params.sort_direction[2]));
                local = local * float3x3(txform[0].xyz, txform[1].xyz, txform[2].xyz);
                txform[0].x = local[0].x;
                txform[0].y = local[0].y;
                txform[0].z = local[0].z;
                txform[1].x = local[1].x;
                txform[1].y = local[1].y;
                txform[1].z = local[1].z;
                txform[2].x = local[2].x;
                txform[2].y = local[2].y;
                txform[2].z = local[2].z;
                break;
            }
            case 2u:
            {
                float3 v = float3((*spvDescriptorSet0.particles).data[particle].velocity);
                v = fast::normalize(v);
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        txform[0].x = v.x;
                        txform[0].y = v.y;
                        txform[0].z = v.z;
                        float4 _471 = txform[2];
                        float4 _478 = txform[0];
                        float3 _481 = fast::normalize(cross(_471.xyz / float3(len.z), _478.xyz));
                        txform[1].x = _481.x;
                        txform[1].y = _481.y;
                        txform[1].z = _481.z;
                        float4 _489 = txform[0];
                        float4 _492 = txform[1];
                        float3 _494 = cross(_489.xyz, _492.xyz);
                        txform[2].x = _494.x;
                        txform[2].y = _494.y;
                        txform[2].z = _494.z;
                        float4 _504 = txform[0];
                        float3 _506 = _504.xyz * len.x;
                        txform[0].x = _506.x;
                        txform[0].y = _506.y;
                        txform[0].z = _506.z;
                        float4 _516 = txform[1];
                        float3 _518 = _516.xyz * len.y;
                        txform[1].x = _518.x;
                        txform[1].y = _518.y;
                        txform[1].z = _518.z;
                        float4 _528 = txform[2];
                        float3 _530 = _528.xyz * len.z;
                        txform[2].x = _530.x;
                        txform[2].y = _530.y;
                        txform[2].z = _530.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_1 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _554 = txform[2];
                        float3 _561 = fast::normalize(cross(v, _554.xyz / float3(len_1.z)));
                        txform[0].x = _561.x;
                        txform[0].y = _561.y;
                        txform[0].z = _561.z;
                        txform[1].x = v.x;
                        txform[1].y = v.y;
                        txform[1].z = v.z;
                        float4 _576 = txform[0];
                        float4 _579 = txform[1];
                        float3 _581 = cross(_576.xyz, _579.xyz);
                        txform[2].x = _581.x;
                        txform[2].y = _581.y;
                        txform[2].z = _581.z;
                        float4 _591 = txform[0];
                        float3 _593 = _591.xyz * len_1.x;
                        txform[0].x = _593.x;
                        txform[0].y = _593.y;
                        txform[0].z = _593.z;
                        float4 _603 = txform[1];
                        float3 _605 = _603.xyz * len_1.y;
                        txform[1].x = _605.x;
                        txform[1].y = _605.y;
                        txform[1].z = _605.z;
                        float4 _615 = txform[2];
                        float3 _617 = _615.xyz * len_1.z;
                        txform[2].x = _617.x;
                        txform[2].y = _617.y;
                        txform[2].z = _617.z;
                        break;
                    }
                    case 2u:
                    {
                        float3 len_2 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _640 = txform[1];
                        float3 _648 = fast::normalize(cross(_640.xyz / float3(len_2.y), v));
                        txform[0].x = _648.x;
                        txform[0].y = _648.y;
                        txform[0].z = _648.z;
                        txform[2].x = v.x;
                        txform[2].y = v.y;
                        txform[2].z = v.z;
                        float4 _663 = txform[2];
                        float4 _666 = txform[0];
                        float3 _669 = fast::normalize(cross(_663.xyz, _666.xyz));
                        txform[1].x = _669.x;
                        txform[1].y = _669.y;
                        txform[1].z = _669.z;
                        float4 _679 = txform[0];
                        float3 _681 = _679.xyz * len_2.x;
                        txform[0].x = _681.x;
                        txform[0].y = _681.y;
                        txform[0].z = _681.z;
                        float4 _691 = txform[1];
                        float3 _693 = _691.xyz * len_2.y;
                        txform[1].x = _693.x;
                        txform[1].y = _693.y;
                        txform[1].z = _693.z;
                        float4 _703 = txform[2];
                        float3 _705 = _703.xyz * len_2.z;
                        txform[2].x = _705.x;
                        txform[2].y = _705.y;
                        txform[2].z = _705.z;
                        break;
                    }
                }
                break;
            }
            case 3u:
            {
                float3 v_1 = float3((*spvDescriptorSet0.particles).data[particle].velocity);
                float3 sv = v_1 - (float3(params.sort_direction) * dot(float3(params.sort_direction), v_1));
                if (length(sv) == 0.0)
                {
                    sv = float3(params.align_up);
                }
                sv = fast::normalize(sv);
                float4 _744 = txform[0];
                float3 _746 = fast::normalize(cross(sv, float3(params.sort_direction))) * length(_744);
                txform[0].x = _746.x;
                txform[0].y = _746.y;
                txform[0].z = _746.z;
                float4 _755 = txform[1];
                float3 _757 = sv * length(_755);
                txform[1].x = _757.x;
                txform[1].y = _757.y;
                txform[1].z = _757.z;
                float4 _767 = txform[2];
                float3 _769 = float3(params.sort_direction) * length(_767);
                txform[2].x = _769.x;
                txform[2].y = _769.y;
                txform[2].z = _769.z;
                break;
            }
            case 4u:
            {
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len_3 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _797 = txform[0];
                        float3 _799 = fast::normalize(_797.xyz);
                        txform[0].x = _799.x;
                        txform[0].y = _799.y;
                        txform[0].z = _799.z;
                        float4 _809 = txform[0];
                        float3 _812 = fast::normalize(cross(float3(params.sort_direction), _809.xyz));
                        txform[1].x = _812.x;
                        txform[1].y = _812.y;
                        txform[1].z = _812.z;
                        float4 _820 = txform[0];
                        float4 _823 = txform[1];
                        float3 _825 = cross(_820.xyz, _823.xyz);
                        txform[2].x = _825.x;
                        txform[2].y = _825.y;
                        txform[2].z = _825.z;
                        float4 _835 = txform[0];
                        float3 _837 = _835.xyz * len_3.x;
                        txform[0].x = _837.x;
                        txform[0].y = _837.y;
                        txform[0].z = _837.z;
                        float4 _847 = txform[1];
                        float3 _849 = _847.xyz * len_3.y;
                        txform[1].x = _849.x;
                        txform[1].y = _849.y;
                        txform[1].z = _849.z;
                        float4 _859 = txform[2];
                        float3 _861 = _859.xyz * len_3.z;
                        txform[2].x = _861.x;
                        txform[2].y = _861.y;
                        txform[2].z = _861.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_4 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _884 = txform[1];
                        float3 _886 = fast::normalize(_884.xyz);
                        txform[1].x = _886.x;
                        txform[1].y = _886.y;
                        txform[1].z = _886.z;
                        float4 _894 = txform[1];
                        float3 _899 = fast::normalize(cross(_894.xyz, float3(params.sort_direction)));
                        txform[0].x = _899.x;
                        txform[0].y = _899.y;
                        txform[0].z = _899.z;
                        float4 _907 = txform[0];
                        float4 _910 = txform[1];
                        float3 _912 = cross(_907.xyz, _910.xyz);
                        txform[2].x = _912.x;
                        txform[2].y = _912.y;
                        txform[2].z = _912.z;
                        float4 _922 = txform[0];
                        float3 _924 = _922.xyz * len_4.x;
                        txform[0].x = _924.x;
                        txform[0].y = _924.y;
                        txform[0].z = _924.z;
                        float4 _934 = txform[1];
                        float3 _936 = _934.xyz * len_4.y;
                        txform[1].x = _936.x;
                        txform[1].y = _936.y;
                        txform[1].z = _936.z;
                        float4 _946 = txform[2];
                        float3 _948 = _946.xyz * len_4.z;
                        txform[2].x = _948.x;
                        txform[2].y = _948.y;
                        txform[2].z = _948.z;
                        break;
                    }
                }
                break;
            }
        }
        float4 _967 = txform[3];
        float3 _969 = _967.xyz + (float3((*spvDescriptorSet0.particles).data[particle].velocity) * params.frame_remainder);
        txform[3].x = _969.x;
        txform[3].y = _969.y;
        txform[3].z = _969.z;
        if (params.trail_size > 1u)
        {
            uint part_ofs_1 = particle % params.trail_size;
            txform = txform * (*spvDescriptorSet2.trail_bind_poses).data[part_ofs_1];
        }
        if ((params.flags & 2u) != 0u)
        {
            float4x4 inv_emission_transform;
            inv_emission_transform[0] = float4(params.inv_emission_transform[0], params.inv_emission_transform[1], params.inv_emission_transform[2], 0.0);
            inv_emission_transform[1] = float4(params.inv_emission_transform[3], params.inv_emission_transform[4], params.inv_emission_transform[5], 0.0);
            inv_emission_transform[2] = float4(params.inv_emission_transform[6], params.inv_emission_transform[7], params.inv_emission_transform[8], 0.0);
            inv_emission_transform[3] = float4(params.inv_emission_transform[9], params.inv_emission_transform[10], params.inv_emission_transform[11], 1.0);
            txform = inv_emission_transform * txform;
        }
    }
    else
    {
        txform = float4x4(float4(0.0), float4(0.0), float4(0.0), float4(as_type<float>(0xff800000u /* -inf */), as_type<float>(0xff800000u /* -inf */), as_type<float>(0xff800000u /* -inf */), 0.0));
    }
    txform = transpose(txform);
    uint instance_index = gl_GlobalInvocationID.x + params.motion_vectors_current_offset;
    if ((params.flags & 2u) != 0u)
    {
        uint write_offset = instance_index * 4u;
        (*spvDescriptorSet0.instances).data[write_offset + 0u] = txform[0];
        (*spvDescriptorSet0.instances).data[write_offset + 1u] = txform[1];
        (*spvDescriptorSet0.instances).data[write_offset + 2u] = (*spvDescriptorSet0.particles).data[particle].color;
        (*spvDescriptorSet0.instances).data[write_offset + 3u] = (*spvDescriptorSet0.particles).data[particle].custom;
    }
    else
    {
        uint write_offset_1 = instance_index * 5u;
        (*spvDescriptorSet0.instances).data[write_offset_1 + 0u] = txform[0];
        (*spvDescriptorSet0.instances).data[write_offset_1 + 1u] = txform[1];
        (*spvDescriptorSet0.instances).data[write_offset_1 + 2u] = txform[2];
        (*spvDescriptorSet0.instances).data[write_offset_1 + 3u] = (*spvDescriptorSet0.particles).data[particle].color;
        (*spvDescriptorSet0.instances).data[write_offset_1 + 4u] = (*spvDescriptorSet0.particles).data[particle].custom;
        bool _1124 = gl_GlobalInvocationID.x >= params.woken_from;
        bool _1133;
        if (_1124)
        {
            _1133 = params.motion_vectors_previous_offset != params.motion_vectors_current_offset;
        }
        else
        {
            _1133 = _1124;
        }
        if (_1133)
        {
            uint previous_offset = (gl_GlobalInvocationID.x + params.motion_vectors_previous_offset) * 5u;
            (*spvDescriptorSet0.instances).data[previous_offset + 0u] = txform[0];
            (*spvDescriptorSet0.instances).data[previous_offset + 1u] = txform[1];
            (*spvDescriptorSet0.instances).data[previous_offset + 2u] = txform[2];
            (*spvDescriptorSet0.instances).data[previous_offset + 3u] = (*spvDescriptorSet0.particles).data[particle].color;
            (*spvDescriptorSet0.instances).data[previous_offset + 4u] = (*spvDescriptorSet0.particles).data[particle].custom;
        }
    }
}

