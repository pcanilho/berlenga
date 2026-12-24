// A quad under a shading rate image: red where the fragment is coarse in both directions.
cbuffer Params : register(b0) { float slope; };

struct Varyings {
	float4 position : SV_Position;
#ifdef VARYINGS
	float3 normal : NORMAL;
	float2 uv : TEXCOORD0;
	nointerpolation uint instance : TEXCOORD1;
#endif
};

Varyings vs_main(uint id : SV_VertexID) {
	float2 corner = float2(id == 1 || id == 2 || id == 4, id == 2 || id == 4 || id == 5);
	Varyings o;
	// slope 0: flat, half way into the depth range. 1: a floor in perspective, reversed depth, as the engine draws it.
	float w = slope > 0 ? lerp(1.0, 4.0, corner.y) : 1.0;
	float2 ndc = float2(corner.x * 1.8 - 0.9, corner.y * 1.8 - 0.9);
	o.position = slope > 0 ? float4(ndc * w, 0.05, w) : float4(ndc, 0.5, 1.0);
#ifdef VARYINGS
	o.normal = float3(0, 1, 0);
	o.uv = corner;
	o.instance = id / 6;
#endif
	return o;
}

float4 ps_main(Varyings i
#ifdef FACE
	, bool front : SV_IsFrontFace
#endif
) : SV_Target {
	float2 size = float2(abs(ddx(i.position.x)), abs(ddy(i.position.y)));
	float4 color = float4(size.x > 1.5 && size.y > 1.5 ? 1.0 : 0.0, 1.0, 0.0, 1.0);
#ifdef DISCARD
	if (i.position.x < 0.0) {
		discard;
	}
#endif
#ifdef VARYINGS
	color.b = i.uv.x * 0.001 + i.normal.x + (float)i.instance;
#endif
#ifdef FACE
	color.b += front ? 0.0 : 0.001;
#endif
	return color;
}
