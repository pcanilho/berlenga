#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_samplerless_texture_functions : enable

// Depth pyramid for occlusion culling (docs/ideas/gpu-driven-plants.md, step 2b): each texel holds the farthest depth
// (reverse Z: the smallest value) of the texels under it, so a box nearer than that is hidden for sure (Greene, Kass
// and Miller, "Hierarchical Z-Buffer Visibility", SIGGRAPH 1993; Karis, "Nanite", SIGGRAPH 2021). Level 0 is a power
// of two in each axis, at least half the depth buffer, so every level is exactly half the one below and texel x of
// level k covers full-resolution pixels [x * 2^(k+1), (x + 1) * 2^(k+1)). Texels wholly past the depth buffer hold 0
// (nothing occludes there); an odd depth buffer's last column or row repeats into its half-covered texel.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#ifdef MODE_FROM_DEPTH
layout(set = 0, binding = 0) uniform texture2D source_depth;
#else
layout(set = 0, binding = 0, r32f) uniform restrict readonly image2D source_level;
#endif
layout(set = 0, binding = 1, r32f) uniform restrict writeonly image2D dest_level;

layout(push_constant, std430) uniform Params {
	ivec2 source_size;
	ivec2 dest_size;
}
params;

float fetch(ivec2 p) {
	p = min(p, params.source_size - 1);
#ifdef MODE_FROM_DEPTH
	return texelFetch(source_depth, p, 0).r;
#else
	return imageLoad(source_level, p).r;
#endif
}

void main() {
	ivec2 d = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(d, params.dest_size))) {
		return;
	}
	ivec2 s = d * 2;
#ifdef MODE_FROM_DEPTH
	if (any(greaterThanEqual(s, params.source_size))) {
		imageStore(dest_level, d, vec4(0.0));
		return;
	}
#endif
	float v = min(min(fetch(s), fetch(s + ivec2(1, 0))), min(fetch(s + ivec2(0, 1)), fetch(s + ivec2(1, 1))));
	imageStore(dest_level, d, vec4(v));
}
