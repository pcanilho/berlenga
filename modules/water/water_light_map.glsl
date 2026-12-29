/* clang-format off */
#[vertex]
#version 450

// Sunlight reflected by water, as it lands at four heights over it (WaterLightMap; docs/ideas/water-light.md).
//
// Caustics mapping (Shah, Konttinen and Pattanaik 2007; Yang and Ouyang, Ray Tracing Gems II, ch. 30) turned upwards:
// a grid over the water's patch is moved along the sun's rays mirrored by its waves, to where they cross a level plane,
// and every triangle brings its light with it, spread over the area it now covers. The patch repeats, so what leaves it
// on one side comes in on the other. Each height is one colour channel, so a surface needs one texture read.
//
// Positions are kept relative to the ray that still water would mirror from the same point: a surface goes back down that
// ray to the water and reads the map there.

// As in WaterLightMapGPU. Constants, so that a vertex divides by nothing it has to work out.
const int GRID = 96; // quads a side
const int PIECE = 8; // quads a side of a piece
const int PIECES = GRID / PIECE;

layout(constant_id = 0) const bool EVEN = false; // the light the map itself lost (at the clamp, or past the copies), all over

layout(set = 0, binding = 0) uniform sampler2D thrown; // water_light_slopes.glsl

layout(set = 0, binding = 1, std430) restrict readonly buffer Lost {
	vec4 lost; // of the last map (water_light_mips.glsl)
};

layout(push_constant, std430) uniform Pc {
	vec4 sun; // xyz the way the sun's light travels, in the patch's frame; w the patch's side (m)
	vec4 heights; // of the four planes over the water (m)
};

layout(location = 0) out vec2 v_source;
layout(location = 1) out float v_mirrored;
layout(location = 2) flat out vec4 v_channel;

vec2 land(ivec2 p_g, float p_height, out float r_mirrored) {
	vec4 t = texelFetch(thrown, mix(p_g, ivec2(0), equal(p_g, ivec2(GRID))), 0);
	r_mirrored = t.w;
	return vec2(p_g) * (sun.w / float(GRID)) + t.xy * (p_height - t.z) + sun.xz / sun.y * t.z;
}

void main() {
	if (EVEN) {
		v_source = vec2(0.0);
		v_mirrored = 1.0;
		v_channel = lost;
		gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);
		return;
	}
	int copy = gl_InstanceIndex & 3;
	int channel = (gl_InstanceIndex >> 2) & 3;
	int piece = gl_InstanceIndex >> 4;
	int row = piece / PIECES;
	ivec2 corner = ivec2(piece - row * PIECES, row) * PIECE;
	ivec2 g = corner + ivec2(gl_VertexIndex & 15, gl_VertexIndex >> 4); // the vertices of a piece lie 16 a row
	float height = heights[channel];
	float unused;
	// Four copies of each piece, over the edges its middle lands nearest to.
	vec2 middle = land(corner + PIECE / 2, height, unused) / sun.w;
	vec2 whole = floor(middle);
	vec2 side = mix(vec2(-1.0), vec2(1.0), lessThan(middle - whole, vec2(0.5)));
	vec2 at = land(g, height, v_mirrored) / sun.w - whole + side * vec2(copy & 1, copy >> 1);
	v_source = vec2(g) / float(GRID);
	v_channel = vec4(equal(ivec4(channel), ivec4(0, 1, 2, 3)));
	gl_Position = vec4(at * 2.0 - 1.0, 0.0, 1.0);
}

#[fragment]
#version 450

layout(constant_id = 0) const bool EVEN = false;
const float MAP = 256.0; // WaterLightMapGPU::MAP

layout(push_constant, std430) uniform Pc {
	vec4 sun;
	vec4 heights;
};

layout(location = 0) in vec2 v_source;
layout(location = 1) in float v_mirrored;
layout(location = 2) flat in vec4 v_channel;

layout(location = 0) out vec4 light;

void main() {
	if (EVEN) {
		light = v_channel;
		return;
	}
	// How much water lights this texel over the texel's own area. A triangle folded to a sliver is held to 8 suns; what
	// that takes off comes back evenly with the next map.
	vec2 dx = dFdx(v_source);
	vec2 dy = dFdy(v_source);
	float gathered = abs(dx.x * dy.y - dx.y * dy.x) * MAP * MAP;
	light = v_channel * (v_mirrored * min(gathered, 8.0));
}
