#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct CanvasData
{
    float4x4 canvas_transform;
    float4x4 screen_transform;
    float4x4 canvas_normal_transform;
    float4 canvas_modulation;
    float2 screen_pixel_size;
    float time;
    uint use_pixel_snap;
    float4 sdf_to_tex;
    float2 screen_to_sdf;
    float2 sdf_to_screen;
    uint directional_light_count;
    float tex_to_sdf;
    float shadow_pixel_size;
    uint flags;
};

struct Params
{
    uint sc_packed_0;
    uint specular_shininess;
    uint batch_flags;
    uint pad0;
    float2 msdf;
    float2 color_texture_pixel_size;
};

constant uint pso_sc_packed_0_tmp [[function_constant(0)]];
constant uint pso_sc_packed_0 = is_function_constant_defined(pso_sc_packed_0_tmp) ? pso_sc_packed_0_tmp : 0u;

struct Light
{
    float2x4 texture_matrix;
    float2x4 shadow_matrix;
    float4 color;
    uint shadow_color;
    uint flags;
    float shadow_pixel_size;
    float height;
    float2 position;
    float shadow_zfar_inv;
    float shadow_y_ofs;
    float4 atlas_rect;
};

struct LightData
{
    Light data[1];
};

struct GlobalShaderUniformData
{
    float4 data[1];
};

struct Transforms
{
    float4 data[1];
};

struct main0_out
{
    float4 uv_vertex_interp [[user(locn0)]];
    float4 color_interp [[user(locn1)]];
    float4 varying_A [[user(locn2)]];
    uint4 varying_B [[user(locn3)]];
    uint4 varying_C [[user(locn4)]];
    float4 gl_Position [[position]];
    float gl_PointSize [[point_size]];
};

struct main0_in
{
    float4 attrib_A [[attribute(8)]];
    float4 attrib_B [[attribute(9)]];
    float4 attrib_C [[attribute(10)]];
    float4 attrib_D [[attribute(11)]];
    float4 attrib_E [[attribute(12)]];
    uint4 attrib_F [[attribute(13)]];
    uint4 attrib_G [[attribute(14)]];
    uint4 attrib_H [[attribute(15)]];
};

vertex main0_out main0(main0_in in [[stage_in]], constant CanvasData& canvas_data [[buffer(0)]], uint gl_VertexIndex [[vertex_id]])
{
    main0_out out = {};
    out.varying_A = float4(in.attrib_A.xy, in.attrib_A.zw);
    out.varying_B = uint4(in.attrib_G.z, in.attrib_G.w, 0u, 0u);
    out.varying_C = in.attrib_H;
    float4 instance_custom = float4(0.0);
    float2 vertex0;
    float2 uv;
    float4 color;
    if (int(gl_VertexIndex) == 0)
    {
        vertex0 = in.attrib_C.xy;
        uv = in.attrib_D.zw;
        color = float4(float2(as_type<half2>(in.attrib_F.x)), float2(as_type<half2>(in.attrib_F.y)));
    }
    else
    {
        if (int(gl_VertexIndex) == 1)
        {
            vertex0 = in.attrib_C.zw;
            uv = in.attrib_E.xy;
            color = float4(float2(as_type<half2>(in.attrib_F.z)), float2(as_type<half2>(in.attrib_F.w)));
        }
        else
        {
            vertex0 = in.attrib_D.xy;
            uv = in.attrib_E.zw;
            color = float4(float2(as_type<half2>(in.attrib_G.x)), float2(as_type<half2>(in.attrib_G.y)));
        }
    }
    uint4 bones = uint4(0u);
    float4 bone_weights = float4(0.0);
    float4x4 model_matrix = float4x4(float4(float4(in.attrib_A.xy, 0.0, 0.0)), float4(float4(in.attrib_A.zw, 0.0, 0.0)), float4(0.0, 0.0, 1.0, 0.0), float4(float4(in.attrib_B.xy, 0.0, 1.0)));
    float point_size = 1.0;
    vertex0 = (model_matrix * float4(vertex0, 0.0, 1.0)).xy;
    out.color_interp = color;
    vertex0 = (canvas_data.canvas_transform * float4(vertex0, 0.0, 1.0)).xy;
    if (canvas_data.use_pixel_snap != 0u)
    {
        vertex0 = floor(vertex0 + float2(0.5));
        uv += float2(9.9999997473787516355514526367188e-06);
    }
    out.uv_vertex_interp = float4(uv, vertex0);
    out.gl_Position = canvas_data.screen_transform * float4(vertex0, 0.0, 1.0);
    out.gl_PointSize = point_size;
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

