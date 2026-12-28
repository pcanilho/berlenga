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
    float4 userdata[3];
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
                        float4 _470 = txform[2];
                        float4 _477 = txform[0];
                        float3 _480 = fast::normalize(cross(_470.xyz / float3(len.z), _477.xyz));
                        txform[1].x = _480.x;
                        txform[1].y = _480.y;
                        txform[1].z = _480.z;
                        float4 _488 = txform[0];
                        float4 _491 = txform[1];
                        float3 _493 = cross(_488.xyz, _491.xyz);
                        txform[2].x = _493.x;
                        txform[2].y = _493.y;
                        txform[2].z = _493.z;
                        float4 _503 = txform[0];
                        float3 _505 = _503.xyz * len.x;
                        txform[0].x = _505.x;
                        txform[0].y = _505.y;
                        txform[0].z = _505.z;
                        float4 _515 = txform[1];
                        float3 _517 = _515.xyz * len.y;
                        txform[1].x = _517.x;
                        txform[1].y = _517.y;
                        txform[1].z = _517.z;
                        float4 _527 = txform[2];
                        float3 _529 = _527.xyz * len.z;
                        txform[2].x = _529.x;
                        txform[2].y = _529.y;
                        txform[2].z = _529.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_1 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _553 = txform[2];
                        float3 _560 = fast::normalize(cross(v, _553.xyz / float3(len_1.z)));
                        txform[0].x = _560.x;
                        txform[0].y = _560.y;
                        txform[0].z = _560.z;
                        txform[1].x = v.x;
                        txform[1].y = v.y;
                        txform[1].z = v.z;
                        float4 _575 = txform[0];
                        float4 _578 = txform[1];
                        float3 _580 = cross(_575.xyz, _578.xyz);
                        txform[2].x = _580.x;
                        txform[2].y = _580.y;
                        txform[2].z = _580.z;
                        float4 _590 = txform[0];
                        float3 _592 = _590.xyz * len_1.x;
                        txform[0].x = _592.x;
                        txform[0].y = _592.y;
                        txform[0].z = _592.z;
                        float4 _602 = txform[1];
                        float3 _604 = _602.xyz * len_1.y;
                        txform[1].x = _604.x;
                        txform[1].y = _604.y;
                        txform[1].z = _604.z;
                        float4 _614 = txform[2];
                        float3 _616 = _614.xyz * len_1.z;
                        txform[2].x = _616.x;
                        txform[2].y = _616.y;
                        txform[2].z = _616.z;
                        break;
                    }
                    case 2u:
                    {
                        float3 len_2 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _639 = txform[1];
                        float3 _647 = fast::normalize(cross(_639.xyz / float3(len_2.y), v));
                        txform[0].x = _647.x;
                        txform[0].y = _647.y;
                        txform[0].z = _647.z;
                        txform[2].x = v.x;
                        txform[2].y = v.y;
                        txform[2].z = v.z;
                        float4 _662 = txform[2];
                        float4 _665 = txform[0];
                        float3 _668 = fast::normalize(cross(_662.xyz, _665.xyz));
                        txform[1].x = _668.x;
                        txform[1].y = _668.y;
                        txform[1].z = _668.z;
                        float4 _678 = txform[0];
                        float3 _680 = _678.xyz * len_2.x;
                        txform[0].x = _680.x;
                        txform[0].y = _680.y;
                        txform[0].z = _680.z;
                        float4 _690 = txform[1];
                        float3 _692 = _690.xyz * len_2.y;
                        txform[1].x = _692.x;
                        txform[1].y = _692.y;
                        txform[1].z = _692.z;
                        float4 _702 = txform[2];
                        float3 _704 = _702.xyz * len_2.z;
                        txform[2].x = _704.x;
                        txform[2].y = _704.y;
                        txform[2].z = _704.z;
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
                float4 _743 = txform[0];
                float3 _745 = fast::normalize(cross(sv, float3(params.sort_direction))) * length(_743);
                txform[0].x = _745.x;
                txform[0].y = _745.y;
                txform[0].z = _745.z;
                float4 _754 = txform[1];
                float3 _756 = sv * length(_754);
                txform[1].x = _756.x;
                txform[1].y = _756.y;
                txform[1].z = _756.z;
                float4 _766 = txform[2];
                float3 _768 = float3(params.sort_direction) * length(_766);
                txform[2].x = _768.x;
                txform[2].y = _768.y;
                txform[2].z = _768.z;
                break;
            }
            case 4u:
            {
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len_3 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _796 = txform[0];
                        float3 _798 = fast::normalize(_796.xyz);
                        txform[0].x = _798.x;
                        txform[0].y = _798.y;
                        txform[0].z = _798.z;
                        float4 _808 = txform[0];
                        float3 _811 = fast::normalize(cross(float3(params.sort_direction), _808.xyz));
                        txform[1].x = _811.x;
                        txform[1].y = _811.y;
                        txform[1].z = _811.z;
                        float4 _819 = txform[0];
                        float4 _822 = txform[1];
                        float3 _824 = cross(_819.xyz, _822.xyz);
                        txform[2].x = _824.x;
                        txform[2].y = _824.y;
                        txform[2].z = _824.z;
                        float4 _834 = txform[0];
                        float3 _836 = _834.xyz * len_3.x;
                        txform[0].x = _836.x;
                        txform[0].y = _836.y;
                        txform[0].z = _836.z;
                        float4 _846 = txform[1];
                        float3 _848 = _846.xyz * len_3.y;
                        txform[1].x = _848.x;
                        txform[1].y = _848.y;
                        txform[1].z = _848.z;
                        float4 _858 = txform[2];
                        float3 _860 = _858.xyz * len_3.z;
                        txform[2].x = _860.x;
                        txform[2].y = _860.y;
                        txform[2].z = _860.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_4 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _883 = txform[1];
                        float3 _885 = fast::normalize(_883.xyz);
                        txform[1].x = _885.x;
                        txform[1].y = _885.y;
                        txform[1].z = _885.z;
                        float4 _893 = txform[1];
                        float3 _898 = fast::normalize(cross(_893.xyz, float3(params.sort_direction)));
                        txform[0].x = _898.x;
                        txform[0].y = _898.y;
                        txform[0].z = _898.z;
                        float4 _906 = txform[0];
                        float4 _909 = txform[1];
                        float3 _911 = cross(_906.xyz, _909.xyz);
                        txform[2].x = _911.x;
                        txform[2].y = _911.y;
                        txform[2].z = _911.z;
                        float4 _921 = txform[0];
                        float3 _923 = _921.xyz * len_4.x;
                        txform[0].x = _923.x;
                        txform[0].y = _923.y;
                        txform[0].z = _923.z;
                        float4 _933 = txform[1];
                        float3 _935 = _933.xyz * len_4.y;
                        txform[1].x = _935.x;
                        txform[1].y = _935.y;
                        txform[1].z = _935.z;
                        float4 _945 = txform[2];
                        float3 _947 = _945.xyz * len_4.z;
                        txform[2].x = _947.x;
                        txform[2].y = _947.y;
                        txform[2].z = _947.z;
                        break;
                    }
                }
                break;
            }
        }
        float4 _966 = txform[3];
        float3 _968 = _966.xyz + (float3((*spvDescriptorSet0.particles).data[particle].velocity) * params.frame_remainder);
        txform[3].x = _968.x;
        txform[3].y = _968.y;
        txform[3].z = _968.z;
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

