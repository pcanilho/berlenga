/* clang-format off */
#[compute]
#version 450

// Softens the water's reflected light by the size of the sun: its disc is half a degree wide, so a line of light is as
// wide as the ray from the water is long times that, and longer on a level plane under a low sun. A Gaussian of the same
// variance along the map's two axes in turn, each channel (height) with its own; five bilinear reads give nine taps.
// The least width, about a texel, also spreads the triangles that fold smaller than one.

layout(local_size_x = 8, local_size_y = 8) in;

layout(set = 0, binding = 0) uniform sampler2D source;
layout(set = 0, binding = 1, rgba16f) uniform restrict writeonly image2D target;

layout(push_constant, std430) uniform Pc {
	vec4 deviation; // texels, of each channel
	ivec2 axis;
	vec2 texel;
};

void main() {
	ivec2 at = ivec2(gl_GlobalInvocationID.xy);
	vec2 uv = (vec2(at) + 0.5) * texel;
	vec4 k = -0.5 / (deviation * deviation);
	vec4 w1 = exp(k);
	vec4 w2 = exp(k * 4.0);
	vec4 w3 = exp(k * 9.0);
	vec4 w4 = exp(k * 16.0);
	vec4 near = w1 + w2;
	vec4 far = w3 + w4;
	// One place to read for all four channels: where the widest of them wants it.
	float o1 = 1.0 + w2.w / near.w;
	float o2 = 3.0 + w4.w / max(far.w, 1e-6);
	vec2 along = vec2(axis) * texel;
	vec4 sum = textureLod(source, uv, 0.0);
	sum += (textureLod(source, uv + along * o1, 0.0) + textureLod(source, uv - along * o1, 0.0)) * near;
	sum += (textureLod(source, uv + along * o2, 0.0) + textureLod(source, uv - along * o2, 0.0)) * far;
	imageStore(target, at, sum / (1.0 + 2.0 * (near + far)));
}
