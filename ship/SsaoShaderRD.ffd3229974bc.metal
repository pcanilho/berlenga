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

struct spvDescriptorSetBuffer0
{
    texture2d_array<float> source_depth_mipmaps [[id(0)]];
    sampler source_depth_mipmapsSmplr [[id(1)]];
    texture2d<float> source_normal [[id(2)]];
    constant Constants* constants [[id(3)]];
};

struct spvDescriptorSetBuffer2
{
    texture2d<float, access::write> dest_image [[id(0)]];
};

constant spvUnsafeArray<int, 4> _515 = spvUnsafeArray<int, 4>({ 1, 2, 2, 3 });
constant spvUnsafeArray<int, 4> _524 = spvUnsafeArray<int, 4>({ 4, 6, 8, 10 });
constant spvUnsafeArray<int, 5> _1025 = spvUnsafeArray<int, 5>({ 3, 5, 12, 0, 0 });
constant spvUnsafeArray<float4, 32> _1607 = spvUnsafeArray<float4, 32>({ float4(0.78488063812255859375, 0.566616714000701904296875, 1.5, -0.12608300149440765380859375), float4(0.26022231578826904296875, -0.2957517206668853759765625, 1.5, -1.06403005123138427734375), float4(0.104593567550182342529296875, 0.083725273609161376953125, 1.11000001430511474609375, -2.7305629253387451171875), float4(-0.68286800384521484375, 0.04963044822216033935546875, 1.09000003337860107421875, -0.4988270103931427001953125), float4(-0.13570161163806915283203125, -0.641901552677154541015625, 1.25, -0.532764971256256103515625), float4(-0.2619379460811614990234375, -0.082051180303096771240234375, 0.670000016689300537109375, -1.78324496746063232421875), float4(-0.61177456378936767578125, 0.66664218902587890625, 0.709999978542327880859375, -0.044234000146389007568359375), float4(0.4367556273937225341796875, 0.251190245151519775390625, 0.61000001430511474609375, -1.16728305816650390625), float4(0.07884444296360015869140625, 0.866186678409576416015625, 0.63999998569488525390625, -0.4590019881725311279296875), float4(-0.12790934741497039794921875, -0.2986900508403778076171875, 0.60000002384185791015625, -1.729423999786376953125), float4(-0.0403112508356571197509765625, 0.0241362191736698150634765625, 0.60000002384185791015625, -4.792041778564453125), float4(0.16201244294643402099609375, -0.5285141468048095703125, 0.790000021457672119140625, -1.0670549869537353515625), float4(-0.70991218090057373046875, 0.473010718822479248046875, 0.63999998569488525390625, -0.335236012935638427734375), float4(0.0327770709991455078125, -0.22349689900875091552734375, 0.60000002384185791015625, -1.9823839664459228515625), float4(0.689217269420623779296875, 0.3680074214935302734375, 0.62999999523162841796875, -0.2667180001735687255859375), float4(0.292518138885498046875, 0.3777541220188140869140625, 0.61000001430511474609375, -1.42252004146575927734375), float4(-0.122240893542766571044921875, 0.96582591533660888671875, 0.60000002384185791015625, -0.4261420071125030517578125), float4(0.11071456968784332275390625, -0.1613105833530426025390625, 0.60000002384185791015625, -2.16594696044921875), float4(0.465621411800384521484375, -0.597476959228515625, 0.60000002384185791015625, -0.1897599995136260986328125), float4(-0.515487968921661376953125, 0.118041932582855224609375, 0.60000002384185791015625, -1.246799945831298828125), float4(0.89141309261322021484375, -0.4209044277667999267578125, 0.60000002384185791015625, 0.02819200046360492706298828125), float4(-0.3240253031253814697265625, -0.01591528952121734619140625, 0.60000002384185791015625, -1.54301798343658447265625), float4(0.607712447643280029296875, 0.416352212429046630859375, 0.60000002384185791015625, -0.605410993099212646484375), float4(0.02379564940929412841796875, -0.082398213446140289306640625, 0.60000002384185791015625, -3.8090460300445556640625), float4(0.4895115196704864501953125, -0.2365704476833343505859375, 0.60000002384185791015625, -1.18901097774505615234375), float4(-0.17611564695835113525390625, -0.8169689178466796875, 0.60000002384185791015625, -0.513724029064178466796875), float4(-0.3393018543720245361328125, -0.20732204616069793701171875, 0.60000002384185791015625, -1.69804704189300537109375), float4(-0.9197442531585693359375, 0.0540320910513401031494140625, 0.60000002384185791015625, 0.0622459985315799713134765625), float4(-0.150646269321441650390625, -0.14949332177639007568359375, 0.60000002384185791015625, -1.89606201648712158203125), float4(0.531809747219085693359375, -0.352104008197784423828125, 0.60000002384185791015625, -0.758837997913360595703125), float4(0.4148716628551483154296875, 0.814425885677337646484375, 0.60000002384185791015625, -0.50564801692962646484375), float4(-0.241069614887237548828125, -0.3272151648998260498046875, 0.60000002384185791015625, -1.66524398326873779296875) });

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
        float3 _330 = float3(float2(p_corner) * params.half_screen_pixel_size, float(params.pass));
        return source_depth_mipmaps.gather(source_depth_mipmapsSmplr, _330.xy, uint(rint(_330.z)), int2(0), component::x);
    }
    int2 n = int2(rendered_texels(params));
    int2 i0 = p_corner - int2(1);
    int2 i1 = p_corner;
    i0 = select(i0, (-i0) - int2(1), i0 < int2(0));
    i1 = select(i1, ((int2(2) * n) - int2(1)) - i1, i1 >= n);
    i0 = select(i0, ((int2(2) * n) - int2(1)) - i0, i0 >= n);
    int3 _384 = int3(i0.x, i1.y, params.pass);
    int3 _395 = int3(i1.x, i1.y, params.pass);
    int3 _406 = int3(i1.x, i0.y, params.pass);
    int3 _417 = int3(i0.x, i0.y, params.pass);
    return float4(source_depth_mipmaps.read(uint2(_384.xy), uint(_384.z), 0).x, source_depth_mipmaps.read(uint2(_395.xy), uint(_395.z), 0).x, source_depth_mipmaps.read(uint2(_406.xy), uint(_406.z), 0).x, source_depth_mipmaps.read(uint2(_417.xy), uint(_417.z), 0).x);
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
float2 vb_angle_over_sine(thread const float2& p_cosine)
{
    half2 _1616 = half2(p_cosine) * half(0.1251406371593475341796875);
    half2 _1618 = half2(half(-0.4245137870311737060546875));
    half2 _1619 = _1618 + _1616;
    half2 _1621 = half2(p_cosine) * _1619;
    half2 _1623 = half2(half(0.72344243526458740234375));
    half2 _1624 = _1623 + _1621;
    half2 _1626 = half2(p_cosine) * _1624;
    half2 _1628 = half2(half(-0.99407398700714111328125));
    half2 _1629 = _1628 + _1626;
    half2 _1631 = half2(p_cosine) * _1629;
    half2 _1633 = half2(half(1.570703983306884765625));
    return float2(_1633 + _1631);
}

static inline __attribute__((always_inline))
float2 vb_sectors(thread const float2& p_sine, thread const float2& p_cosine, thread const float2& p_n, thread const float2& p_scale)
{
    half2 _1637 = half2(p_sine) * half(p_n.y);
    float2 param = p_cosine;
    half2 _1640 = half2(vb_angle_over_sine(param)) - half2(p_cosine);
    half2 _1642 = _1640 * half(p_n.x);
    float2 bracket = float2(_1637 + _1642);
    half2 _1645 = abs(half2(p_sine));
    half2 _1647 = _1645 * half(p_scale.y);
    half2 _1649 = _1647 * half2(bracket);
    half2 _1651 = half2(half(p_scale.x));
    half2 _1652 = _1651 + _1649;
    half2 _1654 = half2(half(0.0));
    half2 _1656 = half2(half(32.0));
    float2 inside = float2(clamp(_1652, _1654, _1656));
    half _1659 = -half(p_n.x);
    half2 _1660 = half2(_1659);
    float2 end_side = float2(select(_1660, half2(p_sine), p_cosine <= float2(0.0)));
    float2 outside = float2(select(half2(float2(0.0)), half2(float2(32.0)), end_side > float2(0.0)));
    half2 _1668 = half2(p_sine) * half(p_n.x);
    half2 _1671 = half2(p_cosine) * half(p_n.y);
    half2 _1672 = _1668 + _1671;
    return float2(select(half2(outside), half2(inside), float2(min(half2(p_cosine), _1672)) > float2(0.0)));
}

static inline __attribute__((always_inline))
float vb_visibility(thread const int& p_quality_level, float2 p_screen_pos, float3 p_pos, float3 p_normal, float p_lookup_radius, float p_mip_offset, uint2 p_pixel, constant Params& params, texture2d_array<float> source_depth_mipmaps, sampler source_depth_mipmapsSmplr)
{
    float3 view = fast::normalize(-p_pos);
    int slices = _515[p_quality_level];
    int steps = _524[p_quality_level];
    float2 noise_pos = float2((p_pixel * uint2(2u)) + uint2(params.pass_coord_offset));
    float noise_a = fract(52.98291778564453125 * fract(dot(noise_pos, float2(0.067110560834407806396484375, 0.005837149918079376220703125))));
    float noise_b = fract((noise_a * 1.61803400516510009765625) + 0.5);
    float step_px = fast::max(p_lookup_radius, 1.0) / float(steps + 1);
    float thickness = fast::max(params.vb_thickness, 9.9999997473787516355514526367188e-05);
    bool part_only = rendered_part_only(params);
    float2 ray_xy = (params.NDC_to_view_mul * p_screen_pos) + params.NDC_to_view_add;
    float vis_sum = 0.0;
    float weight_sum = 0.0;
    float2 _785;
    float _833;
    float2 _846;
    uint _962;
    for (int i = 0; i < slices; i++)
    {
        float phi = (float(i) + noise_a) * (3.1415927410125732421875 / float(slices));
        float2 dir = float2(cos(phi), sin(phi));
        float2 param = p_screen_pos + (dir * params.half_screen_pixel_size);
        float param_1 = p_pos.z;
        float3 along = NDC_to_view_space(param, param_1, params) - p_pos;
        float3 tangent = along - (view * dot(along, view));
        float tangent_len = length(tangent);
        if (tangent_len < 9.9999999747524270787835121154785e-07)
        {
            continue;
        }
        tangent /= float3(tangent_len);
        float3 axis = cross(tangent, view);
        float3 proj_n = p_normal - (axis * dot(p_normal, axis));
        float proj_n_len = length(proj_n);
        if (proj_n_len < 9.9999997473787516355514526367188e-05)
        {
            continue;
        }
        float2 n = float2(dot(proj_n, tangent), dot(proj_n, view)) / float2(proj_n_len);
        float n_angle = precise::atan2(n.x, n.y);
        float lo = fast::max(n_angle - 1.57079637050628662109375, -1.57079637050628662109375);
        float hi = fast::min(n_angle + 1.57079637050628662109375, 1.57079637050628662109375);
        float arc_lo = ((lo > 0.0) ? 0.5 : (-0.5)) * (n.y + (lo * n.x));
        float arc_total = (((hi < 0.0) ? (-0.5) : 0.5) * (n.y + (hi * n.x))) - arc_lo;
        if (arc_total <= 0.001000000047497451305389404296875)
        {
            continue;
        }
        float2 sector_scale = float2(-arc_lo, 0.5) * (32.0 / arc_total);
        float2 ray_right = float2(tangent.x, view.x) * (params.NDC_to_view_mul.x * params.half_screen_pixel_size.x);
        float2 ray_down = float2(tangent.y, view.y) * (params.NDC_to_view_mul.y * params.half_screen_pixel_size.y);
        float2 ray_depth = float2(tangent.z, view.z);
        float2 origin = float2(dot(p_pos, tangent), dot(p_pos, view));
        float2 ray = (float2(tangent.x, view.x) * ray_xy.x) + (float2(tangent.y, view.y) * ray_xy.y);
        uint occluded = 0u;
        for (int side = 0; side < 2; side++)
        {
            if (side == 0)
            {
                _785 = dir;
            }
            else
            {
                _785 = -dir;
            }
            float2 side_dir = _785;
            float2 last_offset = float2(0.0);
            for (int j = 0; j < steps; j++)
            {
                float dist_px = ((float(j) + 0.5) + noise_b) * step_px;
                float2 offset = round(side_dir * dist_px);
                if (all(offset == last_offset))
                {
                    continue;
                }
                last_offset = offset;
                float2 sample_uv = p_screen_pos + (offset * params.half_screen_pixel_size);
                if (p_quality_level < 2)
                {
                    _833 = 0.0;
                }
                else
                {
                    _833 = fast::max(0.0, log2(length(offset)) + p_mip_offset);
                }
                float mip = _833;
                if (part_only)
                {
                    float2 param_2 = sample_uv;
                    _846 = rendered_sample_uv(param_2, params);
                }
                else
                {
                    _846 = sample_uv;
                }
                float3 _860 = float3(_846, float(params.pass));
                float sample_z = source_depth_mipmaps.sample(source_depth_mipmapsSmplr, _860.xy, uint(rint(_860.z)), level(mip)).x;
                float2 from_eye = (((ray + (ray_right * offset.x)) + (ray_down * offset.y)) * ((params.is_orthogonal != 0u) ? 1.0 : sample_z)) + (ray_depth * sample_z);
                float2 front = from_eye - origin;
                float2 back = front + (from_eye * (thickness * rsqrt(dot(from_eye, from_eye))));
                float2 inv_length = rsqrt(fast::max(float2(dot(front, front), dot(back, back)), float2(9.9999999600419720025001879548654e-13)));
                float2 param_3 = float2(front.x, back.x) * inv_length;
                float2 param_4 = float2(front.y, back.y) * inv_length;
                float2 param_5 = n;
                float2 param_6 = sector_scale;
                float2 sectors = float2(round(half2(vb_sectors(param_3, param_4, param_5, param_6))));
                uint a = uint(float(min(half(sectors.x), half(sectors.y))));
                uint b = uint(float(max(half(sectors.x), half(sectors.y))));
                if (b > a)
                {
                    uint count = b - a;
                    if (count >= 32u)
                    {
                        _962 = 4294967295u;
                    }
                    else
                    {
                        _962 = (1u << count) - 1u;
                    }
                    occluded |= (_962 << a);
                }
            }
        }
        float w = proj_n_len * arc_total;
        vis_sum += (w * (1.0 - (float(int(popcount(occluded))) / 32.0)));
        weight_sum += w;
    }
    float _999;
    if (weight_sum > 0.0)
    {
        _999 = vis_sum / weight_sum;
    }
    else
    {
        _999 = 1.0;
    }
    return _999;
}

static inline __attribute__((always_inline))
void generate_SSAO_shadows_internal(thread float& r_shadow_term, thread float4& r_edges, thread float& r_weight, float2 p_pos, thread const int& p_quality_level, thread const bool& p_adaptive_base, constant Params& params, texture2d<float> source_normal, texture2d_array<float> source_depth_mipmaps, sampler source_depth_mipmapsSmplr, constant Constants& constants)
{
    float2 pos_rounded = trunc(p_pos);
    uint2 upos = uint2(pos_rounded);
    int _1017;
    if (p_adaptive_base)
    {
        _1017 = 5;
    }
    else
    {
        _1017 = _1025[p_quality_level];
    }
    int number_of_taps = _1017;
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
    if ((!p_adaptive_base) && (p_quality_level >= 2))
    {
        int2 param_10 = int2(full_res_coord);
        int2 param_11 = int2(-2, 0);
        float3 neighbour_normal_left = load_normal(param_10, param_11, source_normal);
        int2 param_12 = int2(full_res_coord);
        int2 param_13 = int2(2, 0);
        float3 neighbour_normal_right = load_normal(param_12, param_13, source_normal);
        int2 param_14 = int2(full_res_coord);
        int2 param_15 = int2(0, -2);
        float3 neighbour_normal_top = load_normal(param_14, param_15, source_normal);
        int2 param_16 = int2(full_res_coord);
        int2 param_17 = int2(0, 2);
        float3 neighbour_normal_bottom = load_normal(param_16, param_17, source_normal);
        float4 normal_edgesLRTB;
        normal_edgesLRTB.x = fast::clamp(dot(pixel_normal, neighbour_normal_left) + 0.5, 0.0, 1.0);
        normal_edgesLRTB.y = fast::clamp(dot(pixel_normal, neighbour_normal_right) + 0.5, 0.0, 1.0);
        normal_edgesLRTB.z = fast::clamp(dot(pixel_normal, neighbour_normal_top) + 0.5, 0.0, 1.0);
        normal_edgesLRTB.w = fast::clamp(dot(pixel_normal, neighbour_normal_bottom) + 0.5, 0.0, 1.0);
        edgesLRTB *= normal_edgesLRTB;
    }
    float _1282;
    if (p_quality_level < 2)
    {
        _1282 = 0.0;
    }
    else
    {
        _1282 = log2(pixel_lookup_radius) + (-4.30000019073486328125);
    }
    float mip_offset = _1282;
    float2 norm_xy = float2(pixel_normal.x, pixel_normal.y);
    float norm_xy_length = length(norm_xy);
    norm_xy /= float2(norm_xy_length, -norm_xy_length);
    norm_xy_length *= 0.4000000059604644775390625;
    if (((pix_center_pos.z * params.fade_out_mul) + params.fade_out_add) > 0.0)
    {
        int param_18 = p_quality_level;
        obscurance_sum = 1.0 - vb_visibility(param_18, normalized_screen_pos, pix_center_pos, pixel_normal, pixel_lookup_radius, mip_offset, upos, params, source_depth_mipmaps, source_depth_mipmapsSmplr);
    }
    weight_sum = 1.0;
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

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant spvDescriptorSetBuffer2& spvDescriptorSet2 [[buffer(2)]], constant Params& params [[buffer(3)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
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
    generate_SSAO_shadows_internal(param, param_1, param_2, uv, param_3, param_4, params, spvDescriptorSet0.source_normal, spvDescriptorSet0.source_depth_mipmaps, spvDescriptorSet0.source_depth_mipmapsSmplr, (*spvDescriptorSet0.constants));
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

