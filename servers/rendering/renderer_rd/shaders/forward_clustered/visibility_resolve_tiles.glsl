#[compute]

#version 450

#VERSION_DEFINES

// The screen tiles each material of the visibility resolve covers (docs/ideas/visibility-buffer.md, phase 3), so its
// draw runs over those alone and not over the screen: tile classification, as the tiled deferred texturing of Horizon
// Forbidden West's foliage (Guerrilla, GDC 2022). MODE_COUNT: a workgroup per 8x8 tile counts it once for every material
// in it. MODE_ARGS: the counts' running sum gives each material its part of the list, and its indirect draw, a point
// per tile. MODE_SCATTER: the tiles go into the parts.

#ifdef MODE_ARGS
layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
#else
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#endif

#ifndef MODE_ARGS
layout(set = 0, binding = 0, rg32ui) uniform restrict readonly uimage2D visibility_ids;

// VisibilityResolveElement (visibility_resolve_inc.glsl): its first word is its material's key, 0: drawn forward.
layout(set = 0, binding = 1, std430) restrict readonly buffer Elements {
	uint data[];
}
elements;
#endif

#ifndef MODE_SCATTER
// Per material a non-indexed indirect draw: vertices (its tiles), instances, first vertex, first instance.
layout(set = 0, binding = 2, std430) restrict buffer Draws {
	uvec4 data[];
}
draws;
#endif

#ifndef MODE_COUNT
layout(set = 0, binding = 3, std430) restrict buffer Cursors {
	uint data[];
}
cursors;
#endif

#ifdef MODE_SCATTER
layout(set = 0, binding = 4, std430) restrict writeonly buffer Tiles {
	uint data[];
}
tiles;
#endif

layout(push_constant, std430) uniform Params {
	ivec2 size;
	uint materials;
	uint element_words;
}
params;

#ifdef MODE_ARGS

void main() {
	uint before = 0u;
	for (uint m = 0u; m < params.materials; m++) {
		const uint count = draws.data[m].x;
		draws.data[m] = uvec4(count, 1u, before, 0u);
		cursors.data[m] = before;
		before += count;
	}
}

#else

shared uint s_material[64];

void main() {
	const ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
	const uint lane = gl_LocalInvocationIndex;
	uint material = 0u;
	if (all(lessThan(pixel, params.size))) {
		const uvec2 id = imageLoad(visibility_ids, pixel).xy;
		if (id.x != 0u && (id.y & 0xC0000000u) != 0x80000000u) { // 10: a record drawn forward
			material = elements.data[((id.x & 0xFFFFFFu) - 1u) * params.element_words];
		}
	}
	s_material[lane] = material;
	barrier();
	if (material == 0u) {
		return;
	}
	for (uint i = 0u; i < lane; i++) {
		if (s_material[i] == material) {
			return;
		}
	}
#ifdef MODE_COUNT
	atomicAdd(draws.data[material - 1u].x, 1u);
#else
	tiles.data[atomicAdd(cursors.data[material - 1u], 1u)] = gl_WorkGroupID.x | (gl_WorkGroupID.y << 16u);
#endif
}

#endif
