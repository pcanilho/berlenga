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

struct SortBuffer
{
    float2 data[1];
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

struct spvDescriptorSetBuffer1
{
    device SortBuffer* __restrict sort_buffer [[id(0)]];
};

struct spvDescriptorSetBuffer2
{
    device TrailBindPoses* __restrict trail_bind_poses [[id(0)]];
};

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    uint particle = gl_GlobalInvocationID.x;
    if (particle >= params.total_particles)
    {
        return;
    }
    if (params.trail_size > 1u)
    {
        particle = uint(((device float*)&(*spvDescriptorSet1.sort_buffer).data[particle / params.trail_size])[1u]) + (particle % params.trail_size);
    }
    else
    {
        particle = uint(((device float*)&(*spvDescriptorSet1.sort_buffer).data[particle])[1u]);
    }
    bool _79 = ((*spvDescriptorSet0.particles).data[particle].flags & 1u) != 0u;
    bool _89;
    if (!_79)
    {
        _89 = ((*spvDescriptorSet0.particles).data[particle].flags & 4u) != 0u;
    }
    else
    {
        _89 = _79;
    }
    float4x4 txform;
    if (_89)
    {
        txform = (*spvDescriptorSet0.particles).data[particle].xform;
        if (params.trail_size > 1u)
        {
            uint part_ofs = particle % params.trail_size;
            float natural_ofs = fract((float(part_ofs) / float(params.trail_size)) * float(params.trail_total)) * params.frame_delta;
            float4 _135 = txform[3];
            float3 _137 = _135.xyz - (float3((*spvDescriptorSet0.particles).data[particle].velocity) * natural_ofs);
            txform[3].x = _137.x;
            txform[3].y = _137.y;
            txform[3].z = _137.z;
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
                        float4 _402 = txform[2];
                        float4 _409 = txform[0];
                        float3 _412 = fast::normalize(cross(_402.xyz / float3(len.z), _409.xyz));
                        txform[1].x = _412.x;
                        txform[1].y = _412.y;
                        txform[1].z = _412.z;
                        float4 _420 = txform[0];
                        float4 _423 = txform[1];
                        float3 _425 = cross(_420.xyz, _423.xyz);
                        txform[2].x = _425.x;
                        txform[2].y = _425.y;
                        txform[2].z = _425.z;
                        float4 _435 = txform[0];
                        float3 _437 = _435.xyz * len.x;
                        txform[0].x = _437.x;
                        txform[0].y = _437.y;
                        txform[0].z = _437.z;
                        float4 _447 = txform[1];
                        float3 _449 = _447.xyz * len.y;
                        txform[1].x = _449.x;
                        txform[1].y = _449.y;
                        txform[1].z = _449.z;
                        float4 _459 = txform[2];
                        float3 _461 = _459.xyz * len.z;
                        txform[2].x = _461.x;
                        txform[2].y = _461.y;
                        txform[2].z = _461.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_1 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _485 = txform[2];
                        float3 _492 = fast::normalize(cross(v, _485.xyz / float3(len_1.z)));
                        txform[0].x = _492.x;
                        txform[0].y = _492.y;
                        txform[0].z = _492.z;
                        txform[1].x = v.x;
                        txform[1].y = v.y;
                        txform[1].z = v.z;
                        float4 _507 = txform[0];
                        float4 _510 = txform[1];
                        float3 _512 = cross(_507.xyz, _510.xyz);
                        txform[2].x = _512.x;
                        txform[2].y = _512.y;
                        txform[2].z = _512.z;
                        float4 _522 = txform[0];
                        float3 _524 = _522.xyz * len_1.x;
                        txform[0].x = _524.x;
                        txform[0].y = _524.y;
                        txform[0].z = _524.z;
                        float4 _534 = txform[1];
                        float3 _536 = _534.xyz * len_1.y;
                        txform[1].x = _536.x;
                        txform[1].y = _536.y;
                        txform[1].z = _536.z;
                        float4 _546 = txform[2];
                        float3 _548 = _546.xyz * len_1.z;
                        txform[2].x = _548.x;
                        txform[2].y = _548.y;
                        txform[2].z = _548.z;
                        break;
                    }
                    case 2u:
                    {
                        float3 len_2 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _571 = txform[1];
                        float3 _579 = fast::normalize(cross(_571.xyz / float3(len_2.y), v));
                        txform[0].x = _579.x;
                        txform[0].y = _579.y;
                        txform[0].z = _579.z;
                        txform[2].x = v.x;
                        txform[2].y = v.y;
                        txform[2].z = v.z;
                        float4 _594 = txform[2];
                        float4 _597 = txform[0];
                        float3 _600 = fast::normalize(cross(_594.xyz, _597.xyz));
                        txform[1].x = _600.x;
                        txform[1].y = _600.y;
                        txform[1].z = _600.z;
                        float4 _610 = txform[0];
                        float3 _612 = _610.xyz * len_2.x;
                        txform[0].x = _612.x;
                        txform[0].y = _612.y;
                        txform[0].z = _612.z;
                        float4 _622 = txform[1];
                        float3 _624 = _622.xyz * len_2.y;
                        txform[1].x = _624.x;
                        txform[1].y = _624.y;
                        txform[1].z = _624.z;
                        float4 _634 = txform[2];
                        float3 _636 = _634.xyz * len_2.z;
                        txform[2].x = _636.x;
                        txform[2].y = _636.y;
                        txform[2].z = _636.z;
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
                float4 _675 = txform[0];
                float3 _677 = fast::normalize(cross(sv, float3(params.sort_direction))) * length(_675);
                txform[0].x = _677.x;
                txform[0].y = _677.y;
                txform[0].z = _677.z;
                float4 _686 = txform[1];
                float3 _688 = sv * length(_686);
                txform[1].x = _688.x;
                txform[1].y = _688.y;
                txform[1].z = _688.z;
                float4 _698 = txform[2];
                float3 _700 = float3(params.sort_direction) * length(_698);
                txform[2].x = _700.x;
                txform[2].y = _700.y;
                txform[2].z = _700.z;
                break;
            }
            case 4u:
            {
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len_3 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _728 = txform[0];
                        float3 _730 = fast::normalize(_728.xyz);
                        txform[0].x = _730.x;
                        txform[0].y = _730.y;
                        txform[0].z = _730.z;
                        float4 _740 = txform[0];
                        float3 _743 = fast::normalize(cross(float3(params.sort_direction), _740.xyz));
                        txform[1].x = _743.x;
                        txform[1].y = _743.y;
                        txform[1].z = _743.z;
                        float4 _751 = txform[0];
                        float4 _754 = txform[1];
                        float3 _756 = cross(_751.xyz, _754.xyz);
                        txform[2].x = _756.x;
                        txform[2].y = _756.y;
                        txform[2].z = _756.z;
                        float4 _766 = txform[0];
                        float3 _768 = _766.xyz * len_3.x;
                        txform[0].x = _768.x;
                        txform[0].y = _768.y;
                        txform[0].z = _768.z;
                        float4 _778 = txform[1];
                        float3 _780 = _778.xyz * len_3.y;
                        txform[1].x = _780.x;
                        txform[1].y = _780.y;
                        txform[1].z = _780.z;
                        float4 _790 = txform[2];
                        float3 _792 = _790.xyz * len_3.z;
                        txform[2].x = _792.x;
                        txform[2].y = _792.y;
                        txform[2].z = _792.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_4 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _815 = txform[1];
                        float3 _817 = fast::normalize(_815.xyz);
                        txform[1].x = _817.x;
                        txform[1].y = _817.y;
                        txform[1].z = _817.z;
                        float4 _825 = txform[1];
                        float3 _830 = fast::normalize(cross(_825.xyz, float3(params.sort_direction)));
                        txform[0].x = _830.x;
                        txform[0].y = _830.y;
                        txform[0].z = _830.z;
                        float4 _838 = txform[0];
                        float4 _841 = txform[1];
                        float3 _843 = cross(_838.xyz, _841.xyz);
                        txform[2].x = _843.x;
                        txform[2].y = _843.y;
                        txform[2].z = _843.z;
                        float4 _853 = txform[0];
                        float3 _855 = _853.xyz * len_4.x;
                        txform[0].x = _855.x;
                        txform[0].y = _855.y;
                        txform[0].z = _855.z;
                        float4 _865 = txform[1];
                        float3 _867 = _865.xyz * len_4.y;
                        txform[1].x = _867.x;
                        txform[1].y = _867.y;
                        txform[1].z = _867.z;
                        float4 _877 = txform[2];
                        float3 _879 = _877.xyz * len_4.z;
                        txform[2].x = _879.x;
                        txform[2].y = _879.y;
                        txform[2].z = _879.z;
                        break;
                    }
                }
                break;
            }
        }
        float4 _898 = txform[3];
        float3 _900 = _898.xyz + (float3((*spvDescriptorSet0.particles).data[particle].velocity) * params.frame_remainder);
        txform[3].x = _900.x;
        txform[3].y = _900.y;
        txform[3].z = _900.z;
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
        bool _1059 = gl_GlobalInvocationID.x >= params.woken_from;
        bool _1068;
        if (_1059)
        {
            _1068 = params.motion_vectors_previous_offset != params.motion_vectors_current_offset;
        }
        else
        {
            _1068 = _1059;
        }
        if (_1068)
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

