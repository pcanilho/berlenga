#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Info
{
    float4x4 mvp;
    float4 color;
};

struct main0_out
{
    float4 gl_Position [[position]];
};

struct main0_in
{
    float3 vertex_attrib [[attribute(0)]];
};

vertex main0_out main0(main0_in in [[stage_in]], constant Info& info [[buffer(0)]])
{
    main0_out out = {};
    float4 vertex0 = info.mvp * float4(in.vertex_attrib, 1.0);
    float _33 = vertex0.w;
    float4 _34 = vertex0;
    float3 _37 = _34.xyz / float3(_33);
    vertex0.x = _37.x;
    vertex0.y = _37.y;
    vertex0.z = _37.z;
    out.gl_Position = float4(vertex0.xy, 0.0, 1.0);
    out.gl_Position.y = -(out.gl_Position.y);    // Invert Y-axis for Metal
    return out;
}

