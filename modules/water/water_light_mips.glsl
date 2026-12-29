/* clang-format off */
#[compute]
#version 450

// Four mip levels of the water's reflected light in one dispatch (the principle of AMD's FidelityFX Single Pass
// Downsampler): each group averages its 16 x 16 texels in shared memory. The last dispatch, whose fourth level is one
// texel, knows the map's mean and from it what light the map lost, which the next map adds evenly.

layout(local_size_x = 8, local_size_y = 8) in;

layout(set = 0, binding = 0) uniform sampler2D source;
layout(set = 0, binding = 1, rgba16f) uniform restrict writeonly image2D level_1;
layout(set = 0, binding = 2, rgba16f) uniform restrict writeonly image2D level_2;
layout(set = 0, binding = 3, rgba16f) uniform restrict writeonly image2D level_3;
layout(set = 0, binding = 4, rgba16f) uniform restrict writeonly image2D level_4;

layout(set = 0, binding = 5, std430) restrict buffer Lost {
	vec4 lost;
};

layout(push_constant, std430) uniform Pc {
	float flux; // the share of the sun's light the water mirrors: the mean every height should have
	float last;
	vec2 pad;
};

shared vec4 texels[8][8];

vec4 average(ivec2 p_at, int p_step) {
	return 0.25 * (texels[p_at.y][p_at.x] + texels[p_at.y][p_at.x + p_step] + texels[p_at.y + p_step][p_at.x] + texels[p_at.y + p_step][p_at.x + p_step]);
}

void main() {
	ivec2 g = ivec2(gl_GlobalInvocationID.xy);
	ivec2 l = ivec2(gl_LocalInvocationID.xy);
	ivec2 s = g * 2;
	vec4 v = 0.25 * (texelFetch(source, s, 0) + texelFetch(source, s + ivec2(1, 0), 0) + texelFetch(source, s + ivec2(0, 1), 0) + texelFetch(source, s + ivec2(1, 1), 0));
	imageStore(level_1, g, v);
	texels[l.y][l.x] = v;
	barrier();
	if (all(equal(l & 1, ivec2(0)))) {
		v = average(l, 1);
		imageStore(level_2, g >> 1, v);
		texels[l.y][l.x] = v;
	}
	barrier();
	if (all(equal(l & 3, ivec2(0)))) {
		v = average(l, 2);
		imageStore(level_3, g >> 2, v);
		texels[l.y][l.x] = v;
	}
	barrier();
	if (l == ivec2(0)) {
		v = average(l, 4);
		imageStore(level_4, g >> 3, v);
		if (last > 0.5) {
			lost = clamp(lost + vec4(flux) - v, vec4(0.0), vec4(flux));
		}
	}
}
