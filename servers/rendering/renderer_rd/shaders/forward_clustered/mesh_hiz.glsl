/* clang-format off */
#[compute]

#version 450

#VERSION_DEFINES

/* clang-format on */

// Farthest-depth pyramid of the depth prepass, for meshlet occlusion in the colour pass's task stage
// (docs/ideas/raster-mesh-shader-clusters.md). Depth is reverse Z, so the farthest depth is the smallest.
// Each level is ceil(source / 2): texel x of level k covers full-resolution pixels [x * 2^(k+1), (x + 1) * 2^(k+1)).

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

#ifdef MODE_FROM_DEPTH
layout(set = 0, binding = 0) uniform sampler2D source_depth;
#else
layout(set = 0, binding = 0, r32f) uniform restrict readonly image2D source_level;
#endif
layout(set = 0, binding = 1, r32f) uniform restrict writeonly image2D dest_level;

layout(push_constant, std430) uniform Params {
	ivec2 source_size;
	ivec2 dest_size;
}
params;

float load_source(ivec2 p_pos) {
#ifdef MODE_FROM_DEPTH
	return texelFetch(source_depth, p_pos, 0).r;
#else
	return imageLoad(source_level, p_pos).r;
#endif
}

void main() {
	ivec2 pos = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(pos, params.dest_size))) {
		return;
	}
	ivec2 from = pos * 2;
	ivec2 to = min(from + 1, params.source_size - 1);
	float farthest = 1.0;
	for (int y = from.y; y <= to.y; y++) {
		for (int x = from.x; x <= to.x; x++) {
			farthest = min(farthest, load_source(ivec2(x, y)));
		}
	}
	imageStore(dest_level, pos, vec4(farthest));
}
