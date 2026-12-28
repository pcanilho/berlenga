#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Params
{
    int2 screen_size;
    int mipmaps;
    int num_steps;
    float distance_fade;
    float curve_fade_in;
    float depth_tolerance;
    uint orthogonal;
    int view_index;
    int pad;
    float2 last_uv_scale;
};

struct SceneData
{
    float4x4 projection[2];
    float4x4 inv_projection[2];
    float4x4 reprojection[2];
    float4 eye_offset[2];
};

struct spvDescriptorSetBuffer0
{
    texture2d<float> source_last_frame [[id(0)]];
    sampler source_last_frameSmplr [[id(1)]];
    texture2d<float> source_hiz [[id(2)]];
    sampler source_hizSmplr [[id(3)]];
    texture2d<float> source_normal_roughness [[id(4)]];
    sampler source_normal_roughnessSmplr [[id(5)]];
    texture2d<float, access::write> output_color [[id(6)]];
    texture2d<float, access::write> output_mip_level [[id(7)]];
    constant SceneData* scene_data [[id(8)]];
};

static inline __attribute__((always_inline))
float3 compute_view_pos(thread const float3& screen_pos, constant Params& params, constant SceneData& scene_data)
{
    float2 _103 = (screen_pos.xy * 2.0) - float2(1.0);
    float4 pos;
    pos.x = _103.x;
    pos.y = _103.y;
    pos.z = screen_pos.z;
    pos.w = 1.0;
    pos = scene_data.inv_projection[params.view_index] * pos;
    return pos.xyz / float3(pos.w);
}

static inline __attribute__((always_inline))
float3 compute_geometric_normal(thread const int2& pixel_pos, thread const float& depth_c, thread const float3& view_c, thread const float& pixel_offset, constant Params& params, constant SceneData& scene_data, texture2d<float> source_hiz, sampler source_hizSmplr)
{
    float4 H = float4(source_hiz.read(uint2((pixel_pos + int2(-1, 0))), 0).x, source_hiz.read(uint2((pixel_pos + int2(-2, 0))), 0).x, source_hiz.read(uint2((pixel_pos + int2(1, 0))), 0).x, source_hiz.read(uint2((pixel_pos + int2(2, 0))), 0).x);
    float4 V = float4(source_hiz.read(uint2((pixel_pos + int2(0, -1))), 0).x, source_hiz.read(uint2((pixel_pos + int2(0, -2))), 0).x, source_hiz.read(uint2((pixel_pos + int2(0, 1))), 0).x, source_hiz.read(uint2((pixel_pos + int2(0, 2))), 0).x);
    float2 he = abs(((H.xz * 2.0) - H.yw) - float2(depth_c));
    float2 ve = abs(((V.xz * 2.0) - V.yw) - float2(depth_c));
    int h_sign = (he.x < he.y) ? (-1) : 1;
    int v_sign = (ve.x < ve.y) ? (-1) : 1;
    float3 param = float3(((float2(pixel_pos) + float2(float(h_sign), 0.0)) + float2(pixel_offset)) / float2(params.screen_size), H[1 + h_sign]);
    float3 view_h = compute_view_pos(param, params, scene_data);
    float3 param_1 = float3(((float2(pixel_pos) + float2(0.0, float(v_sign))) + float2(pixel_offset)) / float2(params.screen_size), V[1 + v_sign]);
    float3 view_v = compute_view_pos(param_1, params, scene_data);
    float3 h_der = (view_h - view_c) * float(h_sign);
    float3 v_der = (view_v - view_c) * float(v_sign);
    return cross(v_der, h_der);
}

static inline __attribute__((always_inline))
float3 compute_screen_pos(thread const float3& pos, constant Params& params, constant SceneData& scene_data)
{
    float4 screen_pos = scene_data.projection[params.view_index] * float4(pos, 1.0);
    float _138 = screen_pos.w;
    float4 _139 = screen_pos;
    float3 _142 = _139.xyz / float3(_138);
    screen_pos.x = _142.x;
    screen_pos.y = _142.y;
    screen_pos.z = _142.z;
    float4 _149 = screen_pos;
    float2 _154 = (_149.xy * 0.5) + float2(0.5);
    screen_pos.x = _154.x;
    screen_pos.y = _154.y;
    return screen_pos.xyz;
}

static inline __attribute__((always_inline))
float2 compute_cell_count(thread const int& level0, constant Params& params)
{
    int cell_count_x = max(1, (params.screen_size.x >> level0));
    int cell_count_y = max(1, (params.screen_size.y >> level0));
    return float2(float(cell_count_x), float(cell_count_y));
}

static inline __attribute__((always_inline))
float linearize_depth(thread const float& depth, constant Params& params, constant SceneData& scene_data)
{
    float4 pos = float4(0.0, 0.0, depth, 1.0);
    pos = scene_data.inv_projection[params.view_index] * pos;
    return pos.z / pos.w;
}

kernel void main0(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]], constant Params& params [[buffer(1)]], uint3 gl_GlobalInvocationID [[thread_position_in_grid]])
{
    int2 pixel_pos = int2(gl_GlobalInvocationID.xy);
    if (any(pixel_pos >= params.screen_size))
    {
        return;
    }
    float4 color = float4(0.0);
    float mip_level = 0.0;
    float2 _362 = (float2(pixel_pos) + float2(0.5)) / float2(params.screen_size);
    float3 screen_pos;
    screen_pos.x = _362.x;
    screen_pos.y = _362.y;
    screen_pos.z = spvDescriptorSet0.source_hiz.read(uint2(pixel_pos), 0).x;
    bool should_trace = screen_pos.z != 0.0;
    if (should_trace)
    {
        float3 param = screen_pos;
        float3 pos = compute_view_pos(param, params, (*spvDescriptorSet0.scene_data));
        float4 normal_roughness = spvDescriptorSet0.source_normal_roughness.read(uint2(pixel_pos), 0);
        float3 normal = fast::normalize((normal_roughness.xyz * 2.0) - float3(1.0));
        float roughness = normal_roughness.w;
        if (roughness > 0.5)
        {
            roughness = 1.0 - roughness;
        }
        roughness /= 0.4980392158031463623046875;
        if (roughness >= 0.699999988079071044921875)
        {
            spvDescriptorSet0.output_color.write(float4(0.0), uint2(pixel_pos));
            spvDescriptorSet0.output_mip_level.write(float4(0.0), uint2(pixel_pos));
            return;
        }
        int2 param_1 = pixel_pos;
        float param_2 = screen_pos.z;
        float3 param_3 = pos;
        float param_4 = 0.5;
        float3 geom_normal = fast::normalize(compute_geometric_normal(param_1, param_2, param_3, param_4, params, (*spvDescriptorSet0.scene_data), spvDescriptorSet0.source_hiz, spvDescriptorSet0.source_hizSmplr));
        pos += (geom_normal * (1.0 - powr(fast::clamp(dot(normal, geom_normal), 0.0, 1.0), 8.0)));
        float3 param_5 = pos;
        screen_pos = compute_screen_pos(param_5, params, (*spvDescriptorSet0.scene_data));
        float3 _457;
        if (params.orthogonal != 0u)
        {
            _457 = float3(0.0, 0.0, -1.0);
        }
        else
        {
            _457 = fast::normalize(pos + (*spvDescriptorSet0.scene_data).eye_offset[params.view_index].xyz);
        }
        float3 view_dir = _457;
        float3 ray_dir = fast::normalize(reflect(view_dir, normal));
        if (dot(ray_dir, geom_normal) < 0.0)
        {
            ray_dir = fast::normalize(reflect(ray_dir, geom_normal));
        }
        float3 end_pos = pos + ray_dir;
        if (end_pos.z > 0.0)
        {
            end_pos -= ((ray_dir / float3(ray_dir.z)) * (end_pos.z + 9.9999997473787516355514526367188e-06));
        }
        float3 param_6 = end_pos;
        float3 screen_end_pos = compute_screen_pos(param_6, params, (*spvDescriptorSet0.scene_data));
        float3 screen_ray_dir = screen_end_pos - screen_pos;
        screen_ray_dir /= float3(abs(screen_ray_dir.z));
        bool facing_camera = screen_ray_dir.z >= 0.0;
        float2 t0 = (float2(0.0) - screen_pos.xy) / screen_ray_dir.xy;
        float2 t1 = (float2(1.0) - screen_pos.xy) / screen_ray_dir.xy;
        float2 t2 = fast::max(t0, t1);
        float t_max = fast::min(t2.x, t2.y);
        float2 cell_step = float2((screen_ray_dir.x < 0.0) ? (-1.0) : 1.0, (screen_ray_dir.y < 0.0) ? (-1.0) : 1.0);
        int cur_level = 0;
        int cur_iteration = params.num_steps;
        float2 cell_index = floor(screen_pos.xy * float2(params.screen_size));
        float2 new_cell_index = cell_index + fast::clamp(cell_step, float2(0.0), float2(1.0));
        float2 new_cell_pos = (new_cell_index / float2(params.screen_size)) + (cell_step * 9.9999999747524270787835121154785e-07);
        float2 pos_t = (new_cell_pos - screen_pos.xy) / screen_ray_dir.xy;
        float edge_t = fast::min(pos_t.x, pos_t.y);
        float t = edge_t;
        bool _681;
        while (((cur_level >= 0) && (cur_iteration > 0)) && (t < t_max))
        {
            float3 cur_screen_pos = screen_pos + (screen_ray_dir * t);
            int param_7 = cur_level;
            float2 cell_count = compute_cell_count(param_7, params);
            float2 cell_index_1 = floor(cur_screen_pos.xy * cell_count);
            float cell_depth = spvDescriptorSet0.source_hiz.read(uint2(int2(cell_index_1)), cur_level).x;
            float depth_t = (cell_depth - screen_pos.z) * screen_ray_dir.z;
            float2 new_cell_index_1 = cell_index_1 + fast::clamp(cell_step, float2(0.0), float2(1.0));
            float2 new_cell_pos_1 = (new_cell_index_1 / cell_count) + (cell_step * 9.9999999747524270787835121154785e-07);
            float2 pos_t_1 = (new_cell_pos_1 - screen_pos.xy) / screen_ray_dir.xy;
            float edge_t_1 = fast::min(pos_t_1.x, pos_t_1.y);
            if (facing_camera)
            {
                _681 = t <= depth_t;
            }
            else
            {
                _681 = depth_t <= edge_t_1;
            }
            bool hit = _681;
            int mip_offset = hit ? (-1) : 1;
            if (cur_level == 0)
            {
                float param_8 = cell_depth;
                float z0 = linearize_depth(param_8, params, (*spvDescriptorSet0.scene_data));
                float param_9 = cur_screen_pos.z;
                float z1 = linearize_depth(param_9, params, (*spvDescriptorSet0.scene_data));
                if ((z0 - z1) > params.depth_tolerance)
                {
                    hit = false;
                    mip_offset = 0;
                }
            }
            if (hit)
            {
                if (!facing_camera)
                {
                    t = fast::max(t, depth_t);
                }
            }
            else
            {
                t = edge_t_1;
            }
            cur_level = min((cur_level + mip_offset), (params.mipmaps - 1));
            cur_iteration--;
        }
        float3 cur_screen_pos_1 = screen_pos + (screen_ray_dir * t);
        float2 _751 = (cur_screen_pos_1.xy * 2.0) - float2(1.0);
        float4 reprojected_pos;
        reprojected_pos.x = _751.x;
        reprojected_pos.y = _751.y;
        reprojected_pos.z = cur_screen_pos_1.z;
        reprojected_pos.w = 1.0;
        reprojected_pos = (*spvDescriptorSet0.scene_data).reprojection[params.view_index] * reprojected_pos;
        float4 _766 = reprojected_pos;
        float _769 = reprojected_pos.w;
        float2 _774 = ((_766.xy / float2(_769)) * 0.5) + float2(0.5);
        reprojected_pos.x = _774.x;
        reprojected_pos.y = _774.y;
        float validity = 1.0;
        int2 cur_pixel_pos = int2(cur_screen_pos_1.xy * float2(params.screen_size));
        float hit_depth = spvDescriptorSet0.source_hiz.read(uint2(cur_pixel_pos), 0).x;
        if ((t >= t_max) || (hit_depth == 0.0))
        {
            validity = 0.0;
        }
        if (all(abs(screen_ray_dir.xy * t) < (float2(2.0) / float2(params.screen_size))))
        {
            float3 hit_normal = (spvDescriptorSet0.source_normal_roughness.read(uint2(cur_pixel_pos), 0).xyz * 2.0) - float3(1.0);
            if (dot(ray_dir, hit_normal) >= 0.0)
            {
                validity = 0.0;
            }
        }
        float3 param_10 = cur_screen_pos_1;
        float3 cur_pos = compute_view_pos(param_10, params, (*spvDescriptorSet0.scene_data));
        float3 param_11 = float3(cur_screen_pos_1.xy, hit_depth);
        float3 hit_pos = compute_view_pos(param_11, params, (*spvDescriptorSet0.scene_data));
        float delta = length(cur_pos - hit_pos);
        float confidence = 1.0 - smoothstep(0.0, params.depth_tolerance, delta);
        validity *= fast::clamp(confidence * confidence, 0.0, 1.0);
        float margin_blend = 1.0;
        float2 reprojected_pixel_pos = reprojected_pos.xy * float2(params.screen_size);
        float2 margin = float2(float(params.screen_size.x + params.screen_size.y) * 0.0500000007450580596923828125);
        float2 margin_grad = select(float2(params.screen_size) - reprojected_pixel_pos, reprojected_pixel_pos, reprojected_pixel_pos < (float2(params.screen_size) * 0.5));
        margin_blend = smoothstep(0.0, margin.x * margin.y, margin_grad.x * margin_grad.y);
        float ray_len = length(screen_ray_dir.xy * t);
        float grad = ray_len;
        float _917;
        if (params.curve_fade_in == 0.0)
        {
            _917 = 1.0;
        }
        else
        {
            _917 = powr(fast::clamp(grad, 0.0, 1.0), params.curve_fade_in);
        }
        float fade_in = _917;
        float _931;
        if (params.distance_fade == 0.0)
        {
            _931 = 1.0;
        }
        else
        {
            _931 = powr(fast::clamp(1.0 - grad, 0.0, 1.0), params.distance_fade);
        }
        float fade_out = _931;
        float fade = fade_in * fade_out;
        if (fade > 0.999000012874603271484375)
        {
            fade = 1.0;
        }
        validity *= (fade * margin_blend);
        if (validity > 0.0)
        {
            float2 last_uv = reprojected_pos.xy;
            if (any(params.last_uv_scale < float2(1.0)))
            {
                last_uv = fast::min(last_uv * params.last_uv_scale, params.last_uv_scale - (float2(0.5) / float2(int2(spvDescriptorSet0.source_last_frame.get_width(), spvDescriptorSet0.source_last_frame.get_height()))));
            }
            color = float4(spvDescriptorSet0.source_last_frame.sample(spvDescriptorSet0.source_last_frameSmplr, last_uv, level(0.0)).xyz, 1.0) * validity;
            float4 _996 = color;
            float4 _1004 = color;
            float3 _1007 = _1004.xyz / float3(1.0 + dot(_996.xyz, float3(0.2125999927520751953125, 0.715200006961822509765625, 0.072200000286102294921875)));
            color.x = _1007.x;
            color.y = _1007.y;
            color.z = _1007.z;
        }
        if (roughness > 0.001000000047497451305389404296875)
        {
            float cone_angle = (fast::min(roughness, 0.999000012874603271484375) * 3.1415927410125732421875) * 0.5;
            float cone_len = ray_len;
            float op_len = (2.0 * tan(cone_angle)) * cone_len;
            float a = op_len;
            float h = cone_len;
            float a2 = a * a;
            float fh2 = (4.0 * h) * h;
            float blur_radius = (a * (sqrt(a2 + fh2) - a)) / (4.0 * h);
            mip_level = fast::clamp(log2(((blur_radius * float(max(params.screen_size.x, params.screen_size.y))) / 16.0) + 1.0), 0.0, float(params.mipmaps - 1));
        }
        mip_level *= powr(fast::clamp(1.25 - ray_len, 0.0, 1.0), 0.20000000298023223876953125);
    }
    spvDescriptorSet0.output_color.write(color, uint2(pixel_pos));
    spvDescriptorSet0.output_mip_level.write(float4(mip_level / 14.0, 0.0, 0.0, 0.0), uint2(pixel_pos));
}

