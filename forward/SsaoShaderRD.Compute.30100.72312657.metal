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

struct Params
{
    int2 screen_size;
    int pass;
    int quality;
    float2 half_screen_pixel_size;
    int size_multiplier;
    float detail_intensity;
    float2 NDC_to_view_mul;
    float2 NDC_to_view_add;
    float vb_thickness;
    float pad2;
    float2 half_screen_pixel_size_x025;
    float radius;
    float intensity;
    float shadow_power;
    float shadow_clamp;
    float fade_out_mul;
    float fade_out_add;
    float horizon_angle_threshold;
    float inv_radius_near_limit;
    uint is_orthogonal;
    float neg_inv_radius;
    float load_counter_avg_div;
    float adaptive_sample_limit;
    int2 pass_coord_offset;
    float2 pass_uv_offset;
};

struct Constants
{
    float4 rotation_matrices[20];
};

struct Counter
{
    uint sum;
};

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> source_depth_mipmaps [[id(0)]];
    sampler source_depth_mipmapsSmplr [[id(1)]];
    texture2d<float> source_normal [[id(2)]];
    constant Constants* constants [[id(3)]];
};

struct spvDescriptorSetBuffer1
{
    texture2d_array<float> source_ssao [[id(0)]];
    texture2d<float> source_importance [[id(1)]];
    sampler source_importanceSmplr [[id(2)]];
    const device Counter* counter [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

constant spvUnsafeArray<float4, 32> _666 = spvUnsafeArray<float4, 32>({ float4(0.78488063812255859375, 0.566616714000701904296875, 1.5, -0.12608300149440765380859375), float4(0.26022231578826904296875, -0.2957517206668853759765625, 1.5, -1.06403005123138427734375), float4(0.104593567550182342529296875, 0.083725273609161376953125, 1.11000001430511474609375, -2.7305629253387451171875), float4(-0.68286800384521484375, 0.04963044822216033935546875, 1.09000003337860107421875, -0.4988270103931427001953125), float4(-0.13570161163806915283203125, -0.641901552677154541015625, 1.25, -0.532764971256256103515625), float4(-0.2619379460811614990234375, -0.082051180303096771240234375, 0.670000016689300537109375, -1.78324496746063232421875), float4(-0.61177456378936767578125, 0.66664218902587890625, 0.709999978542327880859375, -0.044234000146389007568359375), float4(0.4367556273937225341796875, 0.251190245151519775390625, 0.61000001430511474609375, -1.16728305816650390625), float4(0.07884444296360015869140625, 0.866186678409576416015625, 0.63999998569488525390625, -0.4590019881725311279296875), float4(-0.12790934741497039794921875, -0.2986900508403778076171875, 0.60000002384185791015625, -1.729423999786376953125), float4(-0.0403112508356571197509765625, 0.0241362191736698150634765625, 0.60000002384185791015625, -4.792041778564453125), float4(0.16201244294643402099609375, -0.5285141468048095703125, 0.790000021457672119140625, -1.0670549869537353515625), float4(-0.70991218090057373046875, 0.473010718822479248046875, 0.63999998569488525390625, -0.335236012935638427734375), float4(0.0327770709991455078125, -0.22349689900875091552734375, 0.60000002384185791015625, -1.9823839664459228515625), float4(0.689217269420623779296875, 0.3680074214935302734375, 0.62999999523162841796875, -0.2667180001735687255859375), float4(0.292518138885498046875, 0.3777541220188140869140625, 0.61000001430511474609375, -1.42252004146575927734375), float4(-0.122240893542766571044921875, 0.96582591533660888671875, 0.60000002384185791015625, -0.4261420071125030517578125), float4(0.11071456968784332275390625, -0.1613105833530426025390625, 0.60000002384185791015625, -2.16594696044921875), float4(0.465621411800384521484375, -0.597476959228515625, 0.60000002384185791015625, -0.1897599995136260986328125), float4(-0.515487968921661376953125, 0.118041932582855224609375, 0.60000002384185791015625, -1.246799945831298828125), float4(0.89141309261322021484375, -0.4209044277667999267578125, 0.60000002384185791015625, 0.02819200046360492706298828125), float4(-0.3240253031253814697265625, -0.01591528952121734619140625, 0.60000002384185791015625, -1.54301798343658447265625), float4(0.607712447643280029296875, 0.416352212429046630859375, 0.60000002384185791015625, -0.605410993099212646484375), float4(0.02379564940929412841796875, -0.082398213446140289306640625, 0.60000002384185791015625, -3.8090460300445556640625), float4(0.4895115196704864501953125, -0.2365704476833343505859375, 0.60000002384185791015625, -1.18901097774505615234375), float4(-0.17611564695835113525390625, -0.8169689178466796875, 0.60000002384185791015625, -0.513724029064178466796875), float4(-0.3393018543720245361328125, -0.20732204616069793701171875, 0.60000002384185791015625, -1.69804704189300537109375), float4(-0.9197442531585693359375, 0.0540320910513401031494140625, 0.60000002384185791015625, 0.0622459985315799713134765625), float4(-0.150646269321441650390625, -0.14949332177639007568359375, 0.60000002384185791015625, -1.89606201648712158203125), float4(0.531809747219085693359375, -0.352104008197784423828125, 0.60000002384185791015625, -0.758837997913360595703125), float4(0.4148716628551483154296875, 0.814425885677337646484375, 0.60000002384185791015625, -0.50564801692962646484375), float4(-0.241069614887237548828125, -0.3272151648998260498046875, 0.60000002384185791015625, -1.66524398326873779296875) });
constant spvUnsafeArray<int, 5> _767 = spvUnsafeArray<int, 5>({ 3, 5, 12, 0, 0 });

static inline __attribute__((always_inline))
float2 rendered_texels(constant Params& params)
{
    int texel_div = 2 * params.size_multiplier;
    return float2(((params.screen_size + int2(texel_div)) - int2(1)) / int2(texel_div));
}

static inline __attribute__((always_inline))
bool rendered_part_only(constant Params& params)
{
    return any(rendered_texels(params) <= ((float2(1.0) / params.half_screen_pixel_size) - float2(0.5)));
}

static inline __attribute__((always_inline))
float4 rendered_depth_gather(thread const int2& p_corner, constant Params& params, texture2d_array<float> source_depth_mipmaps, sampler source_depth_mipmapsSmplr)
{
    if (!rendered_part_only(params))
    {
        float3 _371 = float3(float2(p_corner) * params.half_screen_pixel_size, float(params.pass));
        return source_depth_mipmaps.gather(source_depth_mipmapsSmplr, _371.xy, uint(rint(_371.z)), int2(0), component::x);
    }
    int2 n = int2(rendered_texels(params));
    int2 i0 = p_corner - int2(1);
    int2 i1 = p_corner;
    i0 = select(i0, (-i0) - int2(1), i0 < int2(0));
    i1 = select(i1, ((int2(2) * n) - int2(1)) - i1, i1 >= n);
    i0 = select(i0, ((int2(2) * n) - int2(1)) - i0, i0 >= n);
    int3 _425 = int3(i0.x, i1.y, params.pass);
    int3 _436 = int3(i1.x, i1.y, params.pass);
    int3 _447 = int3(i1.x, i0.y, params.pass);
    int3 _458 = int3(i0.x, i0.y, params.pass);
    return float4(source_depth_mipmaps.read(uint2(_425.xy), uint(_425.z), 0).x, source_depth_mipmaps.read(uint2(_436.xy), uint(_436.z), 0).x, source_depth_mipmaps.read(uint2(_447.xy), uint(_447.z), 0).x, source_depth_mipmaps.read(uint2(_458.xy), uint(_458.z), 0).x);
}

static inline __attribute__((always_inline))
float3 NDC_to_view_space(thread const float2& p_pos, thread const float& p_viewspace_depth, constant Params& params)
{
    if (params.is_orthogonal != 0u)
    {
        return float3((params.NDC_to_view_mul * p_pos) + params.NDC_to_view_add, p_viewspace_depth);
    }
    else
    {
        return float3(((params.NDC_to_view_mul * p_pos) + params.NDC_to_view_add) * p_viewspace_depth, p_viewspace_depth);
    }
}

static inline __attribute__((always_inline))
float3 load_normal(thread const int2& p_pos, texture2d<float> source_normal)
{
    float3 encoded_normal = fast::normalize((source_normal.read(uint2(p_pos)).xyz * 2.0) - float3(1.0));
    encoded_normal.z = -encoded_normal.z;
    return encoded_normal;
}

static inline __attribute__((always_inline))
void calculate_radius_parameters(float p_pix_center_length, float2 p_pixel_size_at_center, thread float& r_lookup_radius, thread float& r_radius, thread float& r_fallof_sq, constant Params& params)
{
    r_radius = params.radius;
    float too_close_limit = (fast::clamp(p_pix_center_length * params.inv_radius_near_limit, 0.0, 1.0) * 0.800000011920928955078125) + 0.20000000298023223876953125;
    r_radius *= too_close_limit;
    r_lookup_radius = (0.85000002384185791015625 * r_radius) / p_pixel_size_at_center.x;
    r_fallof_sq = (-1.0) / (r_radius * r_radius);
}

static inline __attribute__((always_inline))
float4 calculate_edges(float p_center_z, float p_left_z, float p_right_z, float p_top_z, float p_bottom_z)
{
    float4 edgesLRTB = float4(p_left_z, p_right_z, p_top_z, p_bottom_z) - float4(p_center_z);
    float4 edgesLRTB_slope_adjusted = edgesLRTB + edgesLRTB.yxwz;
    edgesLRTB = fast::min(abs(edgesLRTB), abs(edgesLRTB_slope_adjusted));
    return fast::clamp(float4(1.2999999523162841796875) - (edgesLRTB / float4(p_center_z * 0.039999999105930328369140625)), float4(0.0), float4(1.0));
}

static inline __attribute__((always_inline))
float calculate_pixel_obscurance(thread const float3& p_pixel_normal, thread const float3& p_hit_delta, thread const float& p_fallof_sq, constant Params& params)
{
    float length_sq = dot(p_hit_delta, p_hit_delta);
    float NdotD = dot(p_pixel_normal, p_hit_delta) / sqrt(length_sq);
    float falloff_mult = fast::max(0.0, (length_sq * p_fallof_sq) + 1.0);
    return fast::max(0.0, NdotD - params.horizon_angle_threshold) * falloff_mult;
}

static inline __attribute__((always_inline))
float3 load_normal(thread const int2& p_pos, thread const int2& p_offset, texture2d<float> source_normal)
{
    float3 encoded_normal = fast::normalize((source_normal.read(uint2((p_pos + p_offset))).xyz * 2.0) - float3(1.0));
    encoded_normal.z = -encoded_normal.z;
    return encoded_normal;
}

static inline __attribute__((always_inline))
float2 rendered_sample_uv(thread const float2& p_uv, constant Params& params)
{
    if (!rendered_part_only(params))
    {
        return p_uv;
    }
    float2 edge = rendered_texels(params) * params.half_screen_pixel_size;
    return select(p_uv, (edge * 2.0) - p_uv, p_uv > edge);
}

static inline __attribute__((always_inline))
void SSAO_tap_inner(int p_quality_level, thread float& r_obscurance_sum, thread float& r_weight_sum, float2 p_sampling_uv, float p_mip_level, float3 p_pix_center_pos, thread const float3& p_pixel_normal, float p_fallof_sq, float p_weight_mod, constant Params& params, texture2d_array<float> source_depth_mipmaps, sampler source_depth_mipmapsSmplr)
{
    float2 param = p_sampling_uv;
    float2 sampling_uv = rendered_sample_uv(param, params);
    float3 _476 = float3(sampling_uv, float(params.pass));
    float viewspace_sample_z = source_depth_mipmaps.sample(source_depth_mipmapsSmplr, _476.xy, uint(rint(_476.z)), level(p_mip_level)).x;
    float2 param_1 = p_sampling_uv;
    float param_2 = viewspace_sample_z;
    float3 hit_pos = NDC_to_view_space(param_1, param_2, params);
    float3 hit_delta = hit_pos - p_pix_center_pos;
    float3 param_3 = p_pixel_normal;
    float3 param_4 = hit_delta;
    float param_5 = p_fallof_sq;
    float obscurance = calculate_pixel_obscurance(param_3, param_4, param_5, params);
    float weight = 1.0;
    if (p_quality_level >= 1)
    {
        float reduce = fast::max(0.0, -hit_delta.z);
        reduce = fast::clamp((reduce * params.neg_inv_radius) + 2.0, 0.0, 1.0);
        weight = (0.60000002384185791015625 * reduce) + 0.4000000059604644775390625;
    }
    weight *= p_weight_mod;
    r_obscurance_sum += (obscurance * weight);
    r_weight_sum += weight;
}

static inline __attribute__((always_inline))
void SSAOTap(int p_quality_level, thread float& r_obscurance_sum, thread float& r_weight_sum, int p_tap_index, float2x2 p_rot_scale, float3 p_pix_center_pos, thread const float3& p_pixel_normal, float2 p_normalized_screen_pos, float p_mip_offset, float p_fallof_sq, thread float& p_weight_mod, thread const float2& p_norm_xy, thread const float& p_norm_xy_length, constant Params& params, texture2d_array<float> source_depth_mipmaps, sampler source_depth_mipmapsSmplr)
{
    float4 new_sample = _666[p_tap_index];
    float2 sample_offset = new_sample.xy * p_rot_scale;
    float sample_pow_2_len = new_sample.w;
    p_weight_mod *= new_sample.z;
    sample_offset = round(sample_offset);
    float _687;
    if (p_quality_level < 2)
    {
        _687 = 0.0;
    }
    else
    {
        _687 = sample_pow_2_len + p_mip_offset;
    }
    float mip_level = _687;
    float2 sampling_uv = (sample_offset * params.half_screen_pixel_size) + p_normalized_screen_pos;
    float param = r_obscurance_sum;
    float param_1 = r_weight_sum;
    float3 param_2 = p_pixel_normal;
    SSAO_tap_inner(p_quality_level, param, param_1, sampling_uv, mip_level, p_pix_center_pos, param_2, p_fallof_sq, p_weight_mod, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
    r_obscurance_sum = param;
    r_weight_sum = param_1;
    float2 sample_offset_mirrored_uv = -sample_offset;
    if (p_quality_level >= 99)
    {
        float dot_norm = dot(sample_offset_mirrored_uv, p_norm_xy);
        sample_offset_mirrored_uv -= (p_norm_xy * (dot_norm * p_norm_xy_length));
        sample_offset_mirrored_uv = round(sample_offset_mirrored_uv);
    }
    float2 sampling_mirrored_uv = (sample_offset_mirrored_uv * params.half_screen_pixel_size) + p_normalized_screen_pos;
    float param_3 = r_obscurance_sum;
    float param_4 = r_weight_sum;
    float3 param_5 = p_pixel_normal;
    SSAO_tap_inner(p_quality_level, param_3, param_4, sampling_mirrored_uv, mip_level, p_pix_center_pos, param_5, p_fallof_sq, p_weight_mod, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
    r_obscurance_sum = param_3;
    r_weight_sum = param_4;
}

static inline __attribute__((always_inline))
void generate_SSAO_shadows_internal(thread float& r_shadow_term, thread float4& r_edges, thread float& r_weight, float2 p_pos, thread const int& p_quality_level, thread const bool& p_adaptive_base, constant Params& params, texture2d<float> source_normal, texture2d_array<float> source_depth_mipmaps, sampler source_depth_mipmapsSmplr, constant Constants& constants, texture2d<float> source_importance, sampler source_importanceSmplr, texture2d_array<float> source_ssao, const device Counter& counter)
{
    float2 pos_rounded = trunc(p_pos);
    uint2 upos = uint2(pos_rounded);
    int _759;
    if (p_adaptive_base)
    {
        _759 = 5;
    }
    else
    {
        _759 = _767[p_quality_level];
    }
    int number_of_taps = _759;
    int2 param = int2(pos_rounded);
    float4 valuesUL = rendered_depth_gather(param, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
    int2 param_1 = int2(pos_rounded) + int2(1);
    float4 valuesBR = rendered_depth_gather(param_1, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
    float pix_z = valuesUL.y;
    float pix_left_z = valuesUL.x;
    float pix_top_z = valuesUL.z;
    float pix_right_z = valuesBR.z;
    float pix_bottom_z = valuesBR.x;
    float2 normalized_screen_pos = (pos_rounded * params.half_screen_pixel_size) + params.half_screen_pixel_size_x025;
    float2 param_2 = normalized_screen_pos;
    float param_3 = pix_z;
    float3 pix_center_pos = NDC_to_view_space(param_2, param_3, params);
    uint2 full_res_coord = ((upos * uint2(2u)) * uint2(uint(params.size_multiplier))) + uint2(params.pass_coord_offset);
    int2 param_4 = int2(full_res_coord);
    float3 pixel_normal = load_normal(param_4, source_normal);
    float2 param_5 = normalized_screen_pos + params.half_screen_pixel_size;
    float param_6 = pix_center_pos.z;
    float2 pixel_size_at_center = NDC_to_view_space(param_5, param_6, params).xy - pix_center_pos.xy;
    float param_7;
    float param_8;
    float param_9;
    calculate_radius_parameters(length(pix_center_pos), pixel_size_at_center, param_7, param_8, param_9, params);
    float pixel_lookup_radius = param_7;
    float viewspace_radius = param_8;
    float fallof_sq = param_9;
    if ((!p_adaptive_base) && (p_quality_level >= 1))
    {
        float near_screen_border = fast::min(fast::min(normalized_screen_pos.x, 1.0 - normalized_screen_pos.x), fast::min(normalized_screen_pos.y, 1.0 - normalized_screen_pos.y));
        near_screen_border = fast::clamp((10.0 * near_screen_border) + 0.60000002384185791015625, 0.0, 1.0);
        pixel_lookup_radius *= near_screen_border;
    }
    uint pseudo_random_index = uint((pos_rounded.y * 2.0) + pos_rounded.x) % 5u;
    float4 rotation_scale = constants.rotation_matrices[uint(params.pass * 5) + pseudo_random_index];
    float2x2 rot_scale_matrix = float2x2(float2(rotation_scale.x * pixel_lookup_radius, rotation_scale.y * pixel_lookup_radius), float2(rotation_scale.z * pixel_lookup_radius, rotation_scale.w * pixel_lookup_radius));
    float obscurance_sum = 0.0;
    float weight_sum = 0.0;
    float4 edgesLRTB = float4(1.0);
    pix_center_pos *= 0.9900000095367431640625;
    if ((!p_adaptive_base) && (p_quality_level >= 1))
    {
        edgesLRTB = calculate_edges(pix_z, pix_left_z, pix_right_z, pix_top_z, pix_bottom_z);
    }
    if ((!p_adaptive_base) && (p_quality_level >= 1))
    {
        if (p_quality_level != 4)
        {
            float3 normalized_viewspace_dir = float3(pix_center_pos.xy / pix_center_pos.zz, 1.0);
            float3 pixel_left_delta = float3(-pixel_size_at_center.x, 0.0, 0.0) + (normalized_viewspace_dir * (pix_left_z - pix_center_pos.z));
            float3 pixel_right_delta = float3(pixel_size_at_center.x, 0.0, 0.0) + (normalized_viewspace_dir * (pix_right_z - pix_center_pos.z));
            float3 pixel_top_delta = float3(0.0, -pixel_size_at_center.y, 0.0) + (normalized_viewspace_dir * (pix_top_z - pix_center_pos.z));
            float3 pixel_bottom_delta = float3(0.0, pixel_size_at_center.y, 0.0) + (normalized_viewspace_dir * (pix_bottom_z - pix_center_pos.z));
            float modified_fallof_sq = 4.0 * fallof_sq;
            float3 param_10 = pixel_normal;
            float3 param_11 = pixel_left_delta;
            float param_12 = modified_fallof_sq;
            float4 additional_obscurance;
            additional_obscurance.x = calculate_pixel_obscurance(param_10, param_11, param_12, params);
            float3 param_13 = pixel_normal;
            float3 param_14 = pixel_right_delta;
            float param_15 = modified_fallof_sq;
            additional_obscurance.y = calculate_pixel_obscurance(param_13, param_14, param_15, params);
            float3 param_16 = pixel_normal;
            float3 param_17 = pixel_top_delta;
            float param_18 = modified_fallof_sq;
            additional_obscurance.z = calculate_pixel_obscurance(param_16, param_17, param_18, params);
            float3 param_19 = pixel_normal;
            float3 param_20 = pixel_bottom_delta;
            float param_21 = modified_fallof_sq;
            additional_obscurance.w = calculate_pixel_obscurance(param_19, param_20, param_21, params);
            obscurance_sum += (params.detail_intensity * dot(additional_obscurance, edgesLRTB));
        }
    }
    if ((!p_adaptive_base) && (p_quality_level >= 2))
    {
        int2 param_22 = int2(full_res_coord);
        int2 param_23 = int2(-2, 0);
        float3 neighbour_normal_left = load_normal(param_22, param_23, source_normal);
        int2 param_24 = int2(full_res_coord);
        int2 param_25 = int2(2, 0);
        float3 neighbour_normal_right = load_normal(param_24, param_25, source_normal);
        int2 param_26 = int2(full_res_coord);
        int2 param_27 = int2(0, -2);
        float3 neighbour_normal_top = load_normal(param_26, param_27, source_normal);
        int2 param_28 = int2(full_res_coord);
        int2 param_29 = int2(0, 2);
        float3 neighbour_normal_bottom = load_normal(param_28, param_29, source_normal);
        float4 normal_edgesLRTB;
        normal_edgesLRTB.x = fast::clamp(dot(pixel_normal, neighbour_normal_left) + 0.5, 0.0, 1.0);
        normal_edgesLRTB.y = fast::clamp(dot(pixel_normal, neighbour_normal_right) + 0.5, 0.0, 1.0);
        normal_edgesLRTB.z = fast::clamp(dot(pixel_normal, neighbour_normal_top) + 0.5, 0.0, 1.0);
        normal_edgesLRTB.w = fast::clamp(dot(pixel_normal, neighbour_normal_bottom) + 0.5, 0.0, 1.0);
        edgesLRTB *= normal_edgesLRTB;
    }
    float _1135;
    if (p_quality_level < 2)
    {
        _1135 = 0.0;
    }
    else
    {
        _1135 = log2(pixel_lookup_radius) + (-4.30000019073486328125);
    }
    float mip_offset = _1135;
    float2 norm_xy = float2(pixel_normal.x, pixel_normal.y);
    float norm_xy_length = length(norm_xy);
    norm_xy /= float2(norm_xy_length, -norm_xy_length);
    norm_xy_length *= 0.4000000059604644775390625;
    if ((p_quality_level != 3) || p_adaptive_base)
    {
        for (int i = 0; i < number_of_taps; i++)
        {
            float param_30 = obscurance_sum;
            float param_31 = weight_sum;
            float3 param_32 = pixel_normal;
            float param_33 = 1.0;
            float2 param_34 = norm_xy;
            float param_35 = norm_xy_length;
            SSAOTap(p_quality_level, param_30, param_31, i, rot_scale_matrix, pix_center_pos, param_32, normalized_screen_pos, mip_offset, fallof_sq, param_33, param_34, param_35, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
            obscurance_sum = param_30;
            weight_sum = param_31;
        }
    }
    else
    {
        float2 full_res_uv = normalized_screen_pos + params.pass_uv_offset;
        float importance = source_importance.sample(source_importanceSmplr, full_res_uv, level(0.0)).x;
        obscurance_sum *= (0.15625 + ((importance * 27.0) / 32.0));
        int3 _1235 = int3(int2(upos), params.pass);
        float2 base_values = source_ssao.read(uint2(_1235.xy), uint(_1235.z)).xy;
        weight_sum += (base_values.y * 20.0);
        obscurance_sum += (base_values.x * weight_sum);
        float edge_count = dot(float4(1.0) - edgesLRTB, float4(1.0));
        float avg_total_importance = float(counter.sum) * params.load_counter_avg_div;
        float importance_limiter = fast::clamp(params.adaptive_sample_limit / avg_total_importance, 0.0, 1.0);
        importance *= importance_limiter;
        float additional_sample_count = 27.0 * importance;
        additional_sample_count += 0.5;
        uint additional_samples = uint(additional_sample_count);
        uint additional_samples_to = min(32u, (additional_samples + 5u));
        for (uint i_1 = 5u; i_1 < additional_samples_to; i_1++)
        {
            additional_sample_count -= 1.0;
            float weight_mod = fast::clamp(additional_sample_count * 0.3333333432674407958984375, 0.0, 1.0);
            float param_36 = obscurance_sum;
            float param_37 = weight_sum;
            float3 param_38 = pixel_normal;
            float param_39 = weight_mod;
            float2 param_40 = norm_xy;
            float param_41 = norm_xy_length;
            SSAOTap(p_quality_level, param_36, param_37, int(i_1), rot_scale_matrix, pix_center_pos, param_38, normalized_screen_pos, mip_offset, fallof_sq, param_39, param_40, param_41, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
            obscurance_sum = param_36;
            weight_sum = param_37;
        }
    }
    if (p_adaptive_base)
    {
        float obscurance = obscurance_sum / weight_sum;
        r_shadow_term = obscurance;
        r_edges = float4(0.0);
        r_weight = weight_sum;
        return;
    }
    float obscurance_1 = obscurance_sum / weight_sum;
    float fade_out = fast::clamp((pix_center_pos.z * params.fade_out_mul) + params.fade_out_add, 0.0, 1.0);
    if ((!p_adaptive_base) && (p_quality_level >= 1))
    {
        float edge_fadeout_factor = fast::clamp(((1.0 - edgesLRTB.x) - edgesLRTB.y) * 0.3499999940395355224609375, 0.0, 1.0) + fast::clamp(((1.0 - edgesLRTB.z) - edgesLRTB.w) * 0.3499999940395355224609375, 0.0, 1.0);
        fade_out *= fast::clamp(1.0 - edge_fadeout_factor, 0.0, 1.0);
    }
    obscurance_1 = params.intensity * obscurance_1;
    obscurance_1 = fast::min(obscurance_1, params.shadow_clamp);
    obscurance_1 *= fade_out;
    float occlusion = 1.0 - obscurance_1;
    occlusion = powr(fast::clamp(occlusion, 0.0, 1.0), params.shadow_power);
    r_shadow_term = occlusion;
    r_edges = edgesLRTB;
    r_weight = weight_sum;
}

static inline __attribute__((always_inline))
float pack_edges(thread float4& p_edgesLRTB)
{
    p_edgesLRTB = round(fast::clamp(p_edgesLRTB, float4(0.0), float4(1.0)) * 3.0499999523162841796875);
    return dot(p_edgesLRTB, float4(0.2509804069995880126953125, 0.062745101749897003173828125, 0.01568627543747425079345703125, 0.0039215688593685626983642578125));
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 ssC = int2(gl_GlobalInvocationID.xy);
    if (any(ssC >= params.screen_size))
    {
        return;
    }
    float2 uv = float2(float3(gl_GlobalInvocationID).xy) + float2(0.5);
    int param_3 = params.quality;
    bool param_4 = false;
    float param;
    float4 param_1;
    float param_2;
    generate_SSAO_shadows_internal(param, param_1, param_2, uv, param_3, param_4, params, spvDescriptorSet0.source_normal, spvDescriptorSet0.source_depth_mipmaps, spvDescriptorSet0.source_depth_mipmapsSmplr, (*spvDescriptorSet0.constants), spvDescriptorSet1.source_importance, spvDescriptorSet1.source_importanceSmplr, spvDescriptorSet1.source_ssao, (*spvDescriptorSet1.counter));
    float out_shadow_term = param;
    float4 out_edges = param_1;
    float out_weight = param_2;
    if (params.quality == 0)
    {
        out_edges = float4(1.0);
    }
    float4 param_5 = out_edges;
    float _1466 = pack_edges(param_5);
    spvDescriptorSet2.dest_image.write(float4(out_shadow_term, _1466, 0.0, 0.0), uint2(int2(gl_GlobalInvocationID.xy)));
}

