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
                        float4 _403 = txform[2];
                        float4 _410 = txform[0];
                        float3 _413 = fast::normalize(cross(_403.xyz / float3(len.z), _410.xyz));
                        txform[1].x = _413.x;
                        txform[1].y = _413.y;
                        txform[1].z = _413.z;
                        float4 _421 = txform[0];
                        float4 _424 = txform[1];
                        float3 _426 = cross(_421.xyz, _424.xyz);
                        txform[2].x = _426.x;
                        txform[2].y = _426.y;
                        txform[2].z = _426.z;
                        float4 _436 = txform[0];
                        float3 _438 = _436.xyz * len.x;
                        txform[0].x = _438.x;
                        txform[0].y = _438.y;
                        txform[0].z = _438.z;
                        float4 _448 = txform[1];
                        float3 _450 = _448.xyz * len.y;
                        txform[1].x = _450.x;
                        txform[1].y = _450.y;
                        txform[1].z = _450.z;
                        float4 _460 = txform[2];
                        float3 _462 = _460.xyz * len.z;
                        txform[2].x = _462.x;
                        txform[2].y = _462.y;
                        txform[2].z = _462.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_1 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _486 = txform[2];
                        float3 _493 = fast::normalize(cross(v, _486.xyz / float3(len_1.z)));
                        txform[0].x = _493.x;
                        txform[0].y = _493.y;
                        txform[0].z = _493.z;
                        txform[1].x = v.x;
                        txform[1].y = v.y;
                        txform[1].z = v.z;
                        float4 _508 = txform[0];
                        float4 _511 = txform[1];
                        float3 _513 = cross(_508.xyz, _511.xyz);
                        txform[2].x = _513.x;
                        txform[2].y = _513.y;
                        txform[2].z = _513.z;
                        float4 _523 = txform[0];
                        float3 _525 = _523.xyz * len_1.x;
                        txform[0].x = _525.x;
                        txform[0].y = _525.y;
                        txform[0].z = _525.z;
                        float4 _535 = txform[1];
                        float3 _537 = _535.xyz * len_1.y;
                        txform[1].x = _537.x;
                        txform[1].y = _537.y;
                        txform[1].z = _537.z;
                        float4 _547 = txform[2];
                        float3 _549 = _547.xyz * len_1.z;
                        txform[2].x = _549.x;
                        txform[2].y = _549.y;
                        txform[2].z = _549.z;
                        break;
                    }
                    case 2u:
                    {
                        float3 len_2 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _572 = txform[1];
                        float3 _580 = fast::normalize(cross(_572.xyz / float3(len_2.y), v));
                        txform[0].x = _580.x;
                        txform[0].y = _580.y;
                        txform[0].z = _580.z;
                        txform[2].x = v.x;
                        txform[2].y = v.y;
                        txform[2].z = v.z;
                        float4 _595 = txform[2];
                        float4 _598 = txform[0];
                        float3 _601 = fast::normalize(cross(_595.xyz, _598.xyz));
                        txform[1].x = _601.x;
                        txform[1].y = _601.y;
                        txform[1].z = _601.z;
                        float4 _611 = txform[0];
                        float3 _613 = _611.xyz * len_2.x;
                        txform[0].x = _613.x;
                        txform[0].y = _613.y;
                        txform[0].z = _613.z;
                        float4 _623 = txform[1];
                        float3 _625 = _623.xyz * len_2.y;
                        txform[1].x = _625.x;
                        txform[1].y = _625.y;
                        txform[1].z = _625.z;
                        float4 _635 = txform[2];
                        float3 _637 = _635.xyz * len_2.z;
                        txform[2].x = _637.x;
                        txform[2].y = _637.y;
                        txform[2].z = _637.z;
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
                float4 _676 = txform[0];
                float3 _678 = fast::normalize(cross(sv, float3(params.sort_direction))) * length(_676);
                txform[0].x = _678.x;
                txform[0].y = _678.y;
                txform[0].z = _678.z;
                float4 _687 = txform[1];
                float3 _689 = sv * length(_687);
                txform[1].x = _689.x;
                txform[1].y = _689.y;
                txform[1].z = _689.z;
                float4 _699 = txform[2];
                float3 _701 = float3(params.sort_direction) * length(_699);
                txform[2].x = _701.x;
                txform[2].y = _701.y;
                txform[2].z = _701.z;
                break;
            }
            case 4u:
            {
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len_3 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _729 = txform[0];
                        float3 _731 = fast::normalize(_729.xyz);
                        txform[0].x = _731.x;
                        txform[0].y = _731.y;
                        txform[0].z = _731.z;
                        float4 _741 = txform[0];
                        float3 _744 = fast::normalize(cross(float3(params.sort_direction), _741.xyz));
                        txform[1].x = _744.x;
                        txform[1].y = _744.y;
                        txform[1].z = _744.z;
                        float4 _752 = txform[0];
                        float4 _755 = txform[1];
                        float3 _757 = cross(_752.xyz, _755.xyz);
                        txform[2].x = _757.x;
                        txform[2].y = _757.y;
                        txform[2].z = _757.z;
                        float4 _767 = txform[0];
                        float3 _769 = _767.xyz * len_3.x;
                        txform[0].x = _769.x;
                        txform[0].y = _769.y;
                        txform[0].z = _769.z;
                        float4 _779 = txform[1];
                        float3 _781 = _779.xyz * len_3.y;
                        txform[1].x = _781.x;
                        txform[1].y = _781.y;
                        txform[1].z = _781.z;
                        float4 _791 = txform[2];
                        float3 _793 = _791.xyz * len_3.z;
                        txform[2].x = _793.x;
                        txform[2].y = _793.y;
                        txform[2].z = _793.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_4 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _816 = txform[1];
                        float3 _818 = fast::normalize(_816.xyz);
                        txform[1].x = _818.x;
                        txform[1].y = _818.y;
                        txform[1].z = _818.z;
                        float4 _826 = txform[1];
                        float3 _831 = fast::normalize(cross(_826.xyz, float3(params.sort_direction)));
                        txform[0].x = _831.x;
                        txform[0].y = _831.y;
                        txform[0].z = _831.z;
                        float4 _839 = txform[0];
                        float4 _842 = txform[1];
                        float3 _844 = cross(_839.xyz, _842.xyz);
                        txform[2].x = _844.x;
                        txform[2].y = _844.y;
                        txform[2].z = _844.z;
                        float4 _854 = txform[0];
                        float3 _856 = _854.xyz * len_4.x;
                        txform[0].x = _856.x;
                        txform[0].y = _856.y;
                        txform[0].z = _856.z;
                        float4 _866 = txform[1];
                        float3 _868 = _866.xyz * len_4.y;
                        txform[1].x = _868.x;
                        txform[1].y = _868.y;
                        txform[1].z = _868.z;
                        float4 _878 = txform[2];
                        float3 _880 = _878.xyz * len_4.z;
                        txform[2].x = _880.x;
                        txform[2].y = _880.y;
                        txform[2].z = _880.z;
                        break;
                    }
                }
                break;
            }
        }
        float4 _899 = txform[3];
        float3 _901 = _899.xyz + (float3((*spvDescriptorSet0.particles).data[particle].velocity) * params.frame_remainder);
        txform[3].x = _901.x;
        txform[3].y = _901.y;
        txform[3].z = _901.z;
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

