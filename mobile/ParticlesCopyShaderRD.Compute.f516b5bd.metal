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
    bool _144 = ((*spvDescriptorSet0.particles).data[particle].flags & 1u) != 0u;
    bool _154;
    if (!_144)
    {
        _154 = ((*spvDescriptorSet0.particles).data[particle].flags & 4u) != 0u;
    }
    else
    {
        _154 = _144;
    }
    float4x4 txform;
    if (_154)
    {
        txform = (*spvDescriptorSet0.particles).data[particle].xform;
        if (params.trail_size > 1u)
        {
            uint part_ofs = particle % params.trail_size;
            float natural_ofs = fract((float(part_ofs) / float(params.trail_size)) * float(params.trail_total)) * params.frame_delta;
            float4 _200 = txform[3];
            float3 _202 = _200.xyz - (float3((*spvDescriptorSet0.particles).data[particle].velocity) * natural_ofs);
            txform[3].x = _202.x;
            txform[3].y = _202.y;
            txform[3].z = _202.z;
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
                        float4 _469 = txform[2];
                        float4 _476 = txform[0];
                        float3 _479 = fast::normalize(cross(_469.xyz / float3(len.z), _476.xyz));
                        txform[1].x = _479.x;
                        txform[1].y = _479.y;
                        txform[1].z = _479.z;
                        float4 _487 = txform[0];
                        float4 _490 = txform[1];
                        float3 _492 = cross(_487.xyz, _490.xyz);
                        txform[2].x = _492.x;
                        txform[2].y = _492.y;
                        txform[2].z = _492.z;
                        float4 _502 = txform[0];
                        float3 _504 = _502.xyz * len.x;
                        txform[0].x = _504.x;
                        txform[0].y = _504.y;
                        txform[0].z = _504.z;
                        float4 _514 = txform[1];
                        float3 _516 = _514.xyz * len.y;
                        txform[1].x = _516.x;
                        txform[1].y = _516.y;
                        txform[1].z = _516.z;
                        float4 _526 = txform[2];
                        float3 _528 = _526.xyz * len.z;
                        txform[2].x = _528.x;
                        txform[2].y = _528.y;
                        txform[2].z = _528.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_1 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _552 = txform[2];
                        float3 _559 = fast::normalize(cross(v, _552.xyz / float3(len_1.z)));
                        txform[0].x = _559.x;
                        txform[0].y = _559.y;
                        txform[0].z = _559.z;
                        txform[1].x = v.x;
                        txform[1].y = v.y;
                        txform[1].z = v.z;
                        float4 _574 = txform[0];
                        float4 _577 = txform[1];
                        float3 _579 = cross(_574.xyz, _577.xyz);
                        txform[2].x = _579.x;
                        txform[2].y = _579.y;
                        txform[2].z = _579.z;
                        float4 _589 = txform[0];
                        float3 _591 = _589.xyz * len_1.x;
                        txform[0].x = _591.x;
                        txform[0].y = _591.y;
                        txform[0].z = _591.z;
                        float4 _601 = txform[1];
                        float3 _603 = _601.xyz * len_1.y;
                        txform[1].x = _603.x;
                        txform[1].y = _603.y;
                        txform[1].z = _603.z;
                        float4 _613 = txform[2];
                        float3 _615 = _613.xyz * len_1.z;
                        txform[2].x = _615.x;
                        txform[2].y = _615.y;
                        txform[2].z = _615.z;
                        break;
                    }
                    case 2u:
                    {
                        float3 len_2 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _638 = txform[1];
                        float3 _646 = fast::normalize(cross(_638.xyz / float3(len_2.y), v));
                        txform[0].x = _646.x;
                        txform[0].y = _646.y;
                        txform[0].z = _646.z;
                        txform[2].x = v.x;
                        txform[2].y = v.y;
                        txform[2].z = v.z;
                        float4 _661 = txform[2];
                        float4 _664 = txform[0];
                        float3 _667 = fast::normalize(cross(_661.xyz, _664.xyz));
                        txform[1].x = _667.x;
                        txform[1].y = _667.y;
                        txform[1].z = _667.z;
                        float4 _677 = txform[0];
                        float3 _679 = _677.xyz * len_2.x;
                        txform[0].x = _679.x;
                        txform[0].y = _679.y;
                        txform[0].z = _679.z;
                        float4 _689 = txform[1];
                        float3 _691 = _689.xyz * len_2.y;
                        txform[1].x = _691.x;
                        txform[1].y = _691.y;
                        txform[1].z = _691.z;
                        float4 _701 = txform[2];
                        float3 _703 = _701.xyz * len_2.z;
                        txform[2].x = _703.x;
                        txform[2].y = _703.y;
                        txform[2].z = _703.z;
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
                float4 _742 = txform[0];
                float3 _744 = fast::normalize(cross(sv, float3(params.sort_direction))) * length(_742);
                txform[0].x = _744.x;
                txform[0].y = _744.y;
                txform[0].z = _744.z;
                float4 _753 = txform[1];
                float3 _755 = sv * length(_753);
                txform[1].x = _755.x;
                txform[1].y = _755.y;
                txform[1].z = _755.z;
                float4 _765 = txform[2];
                float3 _767 = float3(params.sort_direction) * length(_765);
                txform[2].x = _767.x;
                txform[2].y = _767.y;
                txform[2].z = _767.z;
                break;
            }
            case 4u:
            {
                switch (params.align_axis)
                {
                    case 0u:
                    {
                        float3 len_3 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _795 = txform[0];
                        float3 _797 = fast::normalize(_795.xyz);
                        txform[0].x = _797.x;
                        txform[0].y = _797.y;
                        txform[0].z = _797.z;
                        float4 _807 = txform[0];
                        float3 _810 = fast::normalize(cross(float3(params.sort_direction), _807.xyz));
                        txform[1].x = _810.x;
                        txform[1].y = _810.y;
                        txform[1].z = _810.z;
                        float4 _818 = txform[0];
                        float4 _821 = txform[1];
                        float3 _823 = cross(_818.xyz, _821.xyz);
                        txform[2].x = _823.x;
                        txform[2].y = _823.y;
                        txform[2].z = _823.z;
                        float4 _833 = txform[0];
                        float3 _835 = _833.xyz * len_3.x;
                        txform[0].x = _835.x;
                        txform[0].y = _835.y;
                        txform[0].z = _835.z;
                        float4 _845 = txform[1];
                        float3 _847 = _845.xyz * len_3.y;
                        txform[1].x = _847.x;
                        txform[1].y = _847.y;
                        txform[1].z = _847.z;
                        float4 _857 = txform[2];
                        float3 _859 = _857.xyz * len_3.z;
                        txform[2].x = _859.x;
                        txform[2].y = _859.y;
                        txform[2].z = _859.z;
                        break;
                    }
                    case 1u:
                    {
                        float3 len_4 = float3(length(txform[0].xyz), length(txform[1].xyz), length(txform[2].xyz));
                        float4 _882 = txform[1];
                        float3 _884 = fast::normalize(_882.xyz);
                        txform[1].x = _884.x;
                        txform[1].y = _884.y;
                        txform[1].z = _884.z;
                        float4 _892 = txform[1];
                        float3 _897 = fast::normalize(cross(_892.xyz, float3(params.sort_direction)));
                        txform[0].x = _897.x;
                        txform[0].y = _897.y;
                        txform[0].z = _897.z;
                        float4 _905 = txform[0];
                        float4 _908 = txform[1];
                        float3 _910 = cross(_905.xyz, _908.xyz);
                        txform[2].x = _910.x;
                        txform[2].y = _910.y;
                        txform[2].z = _910.z;
                        float4 _920 = txform[0];
                        float3 _922 = _920.xyz * len_4.x;
                        txform[0].x = _922.x;
                        txform[0].y = _922.y;
                        txform[0].z = _922.z;
                        float4 _932 = txform[1];
                        float3 _934 = _932.xyz * len_4.y;
                        txform[1].x = _934.x;
                        txform[1].y = _934.y;
                        txform[1].z = _934.z;
                        float4 _944 = txform[2];
                        float3 _946 = _944.xyz * len_4.z;
                        txform[2].x = _946.x;
                        txform[2].y = _946.y;
                        txform[2].z = _946.z;
                        break;
                    }
                }
                break;
            }
        }
        float4 _965 = txform[3];
        float3 _967 = _965.xyz + (float3((*spvDescriptorSet0.particles).data[particle].velocity) * params.frame_remainder);
        txform[3].x = _967.x;
        txform[3].y = _967.y;
        txform[3].z = _967.z;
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
        bool _1123 = gl_GlobalInvocationID.x >= params.woken_from;
        bool _1132;
        if (_1123)
        {
            _1132 = params.motion_vectors_previous_offset != params.motion_vectors_current_offset;
        }
        else
        {
            _1132 = _1123;
        }
        if (_1132)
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

