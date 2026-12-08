#[compute]

#version 450

#VERSION_DEFINES

#extension GL_EXT_samplerless_texture_functions : enable

// Receiver masks for directional shadow cascades (docs/ideas/gpu-driven-plants.md, step 5f): what the camera sees,
// taken from its depth, marks a coarse grid across each masked cascade with the deepest point (farthest from the
// light) seen in each cell. A caster can only shadow a seen point if some cell under its footprint (grown by the
// filter and the soft shadows' search) holds a point at least as deep as the caster's nearest point (Bittner, Mattausch,
// Silvennoinen and Wimmer, "Shadow Caster Culling for Efficient Shadow Mapping", I3D 2011; Unreal's VSM receiver
// mask). The CPU does the same per instance from receiver boxes (RendererSceneCull::_cull_hidden_shadow_casters());
// this is per MultiMesh record, from the depth itself. Transparent receivers (which write no depth) add their boxes.

#define GRID 128u

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

struct Mask {
	vec4 to_light[3]; // rows of the world to light 3x4 (the light looks down its -z)
	vec4 extent; // half_x, half_y (the cascade's window), grow_x, grow_y
	vec4 range; // receiver_near, receiver_far (view depths this cascade serves), 0, 0
};

layout(set = 0, binding = 0, std430) restrict readonly buffer Masks {
	Mask data[];
}
masks;

// Per mask GRID x GRID cells: the deepest seen point, as an orderable uint (0: nothing seen).
layout(set = 0, binding = 1, std430) restrict buffer Grids {
	uint data[];
}
grids;

layout(set = 0, binding = 2, std140) uniform Camera {
	mat4 inv_view_projection; // clip (as the prepass wrote depth) to world
	vec4 origin; // xyz: camera position
	vec4 forward; // xyz: view direction
	ivec4 size; // depth width, height, mask count, box count
}
camera;

#ifdef MODE_DEPTH
layout(set = 0, binding = 3) uniform texture2D depth_buffer;
#else
// Transparent receivers: centre and half extents, world space.
layout(set = 0, binding = 3, std430) restrict readonly buffer Boxes {
	vec4 data[];
}
boxes;
#endif

uint orderable(float p_value) {
	uint b = floatBitsToUint(p_value);
	return (b & 0x80000000u) != 0u ? ~b : (b | 0x80000000u);
}

void mark(uint p_mask, vec3 p_centre, vec3 p_extent, ivec2 p_cell_only) {
	Mask m = masks.data[p_mask];
	mat3 rows = mat3(m.to_light[0].xyz, m.to_light[1].xyz, m.to_light[2].xyz); // columns hold the rows
	vec3 lc = p_centre * rows + vec3(m.to_light[0].w, m.to_light[1].w, m.to_light[2].w);
	vec3 le = p_extent * mat3(abs(m.to_light[0].xyz), abs(m.to_light[1].xyz), abs(m.to_light[2].xyz));
	vec2 texel = m.extent.xy * 2.0 / float(GRID);
	ivec2 c0 = ivec2(floor((lc.xy - le.xy + m.extent.xy) / texel));
	ivec2 c1 = ivec2(floor((lc.xy + le.xy + m.extent.xy) / texel));
	if (any(lessThan(c1, ivec2(0))) || any(greaterThanEqual(c0, ivec2(GRID)))) {
		return;
	}
	uint deepest = orderable(-(lc.z - le.z));
	if (p_cell_only.x >= 0) {
		if (all(greaterThanEqual(p_cell_only, c0)) && all(lessThanEqual(p_cell_only, c1))) {
			atomicMax(grids.data[p_mask * GRID * GRID + uint(p_cell_only.y) * GRID + uint(p_cell_only.x)], deepest);
		}
		return;
	}
	c0 = clamp(c0, ivec2(0), ivec2(GRID - 1u));
	c1 = clamp(c1, ivec2(0), ivec2(GRID - 1u));
	for (int y = c0.y; y <= c1.y; y++) {
		for (int x = c0.x; x <= c1.x; x++) {
			atomicMax(grids.data[p_mask * GRID * GRID + uint(y) * GRID + uint(x)], deepest);
		}
	}
}

void main() {
#ifdef MODE_DEPTH
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	if (any(greaterThanEqual(p, camera.size.xy))) {
		return;
	}
	float depth = texelFetch(depth_buffer, p, 0).r;
	if (depth <= 0.0) {
		return; // The sky (reverse Z): nothing receives there.
	}
	vec2 ndc = (vec2(p) + 0.5) / vec2(camera.size.xy) * 2.0 - 1.0;
	vec4 world = camera.inv_view_projection * vec4(ndc, depth, 1.0);
	vec3 pos = world.xyz / world.w;
	float view_depth = dot(pos - camera.origin.xyz, camera.forward.xyz);
	for (int i = 0; i < camera.size.z; i++) {
		if (view_depth < masks.data[i].range.x || view_depth > masks.data[i].range.y) {
			continue;
		}
		mark(uint(i), pos, vec3(0.0), ivec2(-1));
	}
#else
	// One thread per cell, per box and mask (z: box * masks + mask).
	ivec2 cell = ivec2(gl_GlobalInvocationID.xy);
	uint z = gl_GlobalInvocationID.z;
	uint mask = z % uint(camera.size.z);
	uint box = z / uint(camera.size.z);
	if (box >= uint(camera.size.w) || any(greaterThanEqual(cell, ivec2(GRID)))) {
		return;
	}
	vec3 centre = boxes.data[box * 2u].xyz;
	vec3 extent = boxes.data[box * 2u + 1u].xyz;
	float view = dot(centre - camera.origin.xyz, camera.forward.xyz);
	float view_extent = dot(extent, abs(camera.forward.xyz));
	if (view + view_extent < masks.data[mask].range.x || view - view_extent > masks.data[mask].range.y) {
		return;
	}
	mark(mask, centre, extent, cell);
#endif
}
