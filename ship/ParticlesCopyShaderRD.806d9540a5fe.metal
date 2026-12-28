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
    bool _77 = ((*spvDescriptorSet0.particles).data[particle].flags & 1u) != 0u;
    bool _87;
    if (!_77)
    {
        _87 = ((*spvDescriptorSet0.particles).data[particle].flags & 4u) != 0u;
    }
    else
    {
        _87 = _77;
    }
    float4x4 txform;
    if (_87)
    {
        txform = (*spvDescriptorSet0.particles).data[particle].xform;
        if (params.trail_size > 1u)
        {
            uint part_ofs = particle % params.trail_size;
            float natural_ofs = fract((float(part_ofs) / float(params.trail_size)) * float(params.trail_total)) * params.frame_delta;
            float4 _133 = txform[3];
            float3 _135 = _133.xyz - (float3((*spvDescriptorSet0.particles).data[particle].velocity) * natural_ofs);
            txform[3].x = _135.x;
            txform[3].y = _135.y;
            txform[3].z = _135.z;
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
                        float4 _401 = txform[2];
                        float4 _408 = txform[0];
                        float3 _411 = fast::normalize(cross(_401.xyz / float3(len.z), _408.xyz));
                        txform[1].x = _411.x;
                        txform[1].y = _411.y;
                        txform[1].z = _411.z;
                        float4 _419 = txform[0];
                        float4 _422 = txform[1];
                        float3 _424 = cross(_419.xyz, _422.xyz);
                        txform[2].x = _424.x;
                        txform[2].y = _424.y;
                        txform[2].z = _424.z;
                        float4 _434 = txform[0];
                        float3 _436 = _434.xyz * len.x;
                        txform[0].x = _436.x;
                        txform[0].y = _436.y;
                        txform[0].z = _436.z;
                        float4 _446 = txform[1];
                        float3 _448 = _446.xyz * len.y;
                        txform[1].x = _448.x;
                        txform[1].y = _448.y;
                        txform[1].z = _448.z;
                        float4 _458 = txform[2];
                        float3 _460 = _458.xyz * len.z;
                        txform[2].x = _460.x;
                        txform[2].y = _460.y;
                        txform[2].z = _460.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_1 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _484 = txform[2];
                        float3 _491 = fast::normalize(cross(v, _484.xyz / float3(len_1.z)));
                        txform[0].x = _491.x;
                        txform[0].y = _491.y;
                        txform[0].z = _491.z;
                        txform[1].x = v.x;
                        txform[1].y = v.y;
                        txform[1].z = v.z;
                        float4 _506 = txform[0];
                        float4 _509 = txform[1];
                        float3 _511 = cross(_506.xyz, _509.xyz);
                        txform[2].x = _511.x;
                        txform[2].y = _511.y;
                        txform[2].z = _511.z;
                        float4 _521 = txform[0];
                        float3 _523 = _521.xyz * len_1.x;
                        txform[0].x = _523.x;
                        txform[0].y = _523.y;
                        txform[0].z = _523.z;
                        float4 _533 = txform[1];
                        float3 _535 = _533.xyz * len_1.y;
                        txform[1].x = _535.x;
                        txform[1].y = _535.y;
                        txform[1].z = _535.z;
                        float4 _545 = txform[2];
                        float3 _547 = _545.xyz * len_1.z;
                        txform[2].x = _547.x;
                        txform[2].y = _547.y;
                        txform[2].z = _547.z;
                        break;
                    }
                    case 2u:
                    {
                        float3 len_2 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _570 = txform[1];
                        float3 _578 = fast::normalize(cross(_570.xyz / float3(len_2.y), v));
                        txform[0].x = _578.x;
                        txform[0].y = _578.y;
                        txform[0].z = _578.z;
                        txform[2].x = v.x;
                        txform[2].y = v.y;
                        txform[2].z = v.z;
                        float4 _593 = txform[2];
                        float4 _596 = txform[0];
                        float3 _599 = fast::normalize(cross(_593.xyz, _596.xyz));
                        txform[1].x = _599.x;
                        txform[1].y = _599.y;
                        txform[1].z = _599.z;
                        float4 _609 = txform[0];
                        float3 _611 = _609.xyz * len_2.x;
                        txform[0].x = _611.x;
                        txform[0].y = _611.y;
                        txform[0].z = _611.z;
                        float4 _621 = txform[1];
                        float3 _623 = _621.xyz * len_2.y;
                        txform[1].x = _623.x;
                        txform[1].y = _623.y;
                        txform[1].z = _623.z;
                        float4 _633 = txform[2];
                        float3 _635 = _633.xyz * len_2.z;
                        txform[2].x = _635.x;
                        txform[2].y = _635.y;
                        txform[2].z = _635.z;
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
                float4 _674 = txform[0];
                float3 _676 = fast::normalize(cross(sv, float3(params.sort_direction))) * length(_674);
                txform[0].x = _676.x;
                txform[0].y = _676.y;
                txform[0].z = _676.z;
                float4 _685 = txform[1];
                float3 _687 = sv * length(_685);
                txform[1].x = _687.x;
                txform[1].y = _687.y;
                txform[1].z = _687.z;
                float4 _697 = txform[2];
                float3 _699 = float3(params.sort_direction) * length(_697);
                txform[2].x = _699.x;
                txform[2].y = _699.y;
                txform[2].z = _699.z;
                break;
            }
            case 4u:
            {
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len_3 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _727 = txform[0];
                        float3 _729 = fast::normalize(_727.xyz);
                        txform[0].x = _729.x;
                        txform[0].y = _729.y;
                        txform[0].z = _729.z;
                        float4 _739 = txform[0];
                        float3 _742 = fast::normalize(cross(float3(params.sort_direction), _739.xyz));
                        txform[1].x = _742.x;
                        txform[1].y = _742.y;
                        txform[1].z = _742.z;
                        float4 _750 = txform[0];
                        float4 _753 = txform[1];
                        float3 _755 = cross(_750.xyz, _753.xyz);
                        txform[2].x = _755.x;
                        txform[2].y = _755.y;
                        txform[2].z = _755.z;
                        float4 _765 = txform[0];
                        float3 _767 = _765.xyz * len_3.x;
                        txform[0].x = _767.x;
                        txform[0].y = _767.y;
                        txform[0].z = _767.z;
                        float4 _777 = txform[1];
                        float3 _779 = _777.xyz * len_3.y;
                        txform[1].x = _779.x;
                        txform[1].y = _779.y;
                        txform[1].z = _779.z;
                        float4 _789 = txform[2];
                        float3 _791 = _789.xyz * len_3.z;
                        txform[2].x = _791.x;
                        txform[2].y = _791.y;
                        txform[2].z = _791.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_4 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _814 = txform[1];
                        float3 _816 = fast::normalize(_814.xyz);
                        txform[1].x = _816.x;
                        txform[1].y = _816.y;
                        txform[1].z = _816.z;
                        float4 _824 = txform[1];
                        float3 _829 = fast::normalize(cross(_824.xyz, float3(params.sort_direction)));
                        txform[0].x = _829.x;
                        txform[0].y = _829.y;
                        txform[0].z = _829.z;
                        float4 _837 = txform[0];
                        float4 _840 = txform[1];
                        float3 _842 = cross(_837.xyz, _840.xyz);
                        txform[2].x = _842.x;
                        txform[2].y = _842.y;
                        txform[2].z = _842.z;
                        float4 _852 = txform[0];
                        float3 _854 = _852.xyz * len_4.x;
                        txform[0].x = _854.x;
                        txform[0].y = _854.y;
                        txform[0].z = _854.z;
                        float4 _864 = txform[1];
                        float3 _866 = _864.xyz * len_4.y;
                        txform[1].x = _866.x;
                        txform[1].y = _866.y;
                        txform[1].z = _866.z;
                        float4 _876 = txform[2];
                        float3 _878 = _876.xyz * len_4.z;
                        txform[2].x = _878.x;
                        txform[2].y = _878.y;
                        txform[2].z = _878.z;
                        break;
                    }
                }
                break;
            }
        }
        float4 _897 = txform[3];
        float3 _899 = _897.xyz + (float3((*spvDescriptorSet0.particles).data[particle].velocity) * params.frame_remainder);
        txform[3].x = _899.x;
        txform[3].y = _899.y;
        txform[3].z = _899.z;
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
        bool _1058 = gl_GlobalInvocationID.x >= params.woken_from;
        bool _1067;
        if (_1058)
        {
            _1067 = params.motion_vectors_previous_offset != params.motion_vectors_current_offset;
        }
        else
        {
            _1067 = _1058;
        }
        if (_1067)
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

