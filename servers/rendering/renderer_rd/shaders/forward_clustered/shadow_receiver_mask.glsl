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
// Volumetric fog reads the cascades in the air in front of the depth: its froxels that the screen reads (up to each
// column's farthest depth around it, and a slice past for the filter) mark the grids as boxes too, as Unreal's VSM marks
// pages for the froxels (docs/ideas/shadow-receiver-cull-fog.md).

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
	vec4 right; // xyz: camera x (world)
	vec4 up; // xyz: camera y (world)
	vec4 fog_extents; // the fog's frustum half extents: at its start (x, y) and at its length (z, w)
	vec4 fog; // x: length, y: detail spread, z: columns either way the screen reads, w: slices past the depth
	ivec4 fog_size; // froxels across, down, deep; 0: no fog
}
camera;

#if defined(MODE_DEPTH) || defined(MODE_FOG)
// Per fog column, the farthest depth seen through it, inverted (0: none yet; reverse Z, so the largest inverted).
layout(set = 0, binding = 4, std430) restrict buffer Columns {
	uint data[];
}
columns;
#endif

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

#ifdef MODE_DEPTH
shared ivec2 group_column;
shared uint group_far[4];
#endif

void main() {
#ifdef MODE_DEPTH
	ivec2 p = ivec2(gl_GlobalInvocationID.xy);
	bool inside = all(lessThan(p, camera.size.xy));
	float depth = inside ? texelFetch(depth_buffer, p, 0).r : 1.0;
	vec2 ndc = (vec2(p) + 0.5) / vec2(camera.size.xy) * 2.0 - 1.0;
	if (camera.fog_size.x > 0) {
		// The fog column this pixel looks through: its ray (through the near plane, so the sky's too) in the fog's
		// own frustum, whose half extents grow from fog_extents.xy at the camera to .zw at the fog's length.
		vec4 near_world = camera.inv_view_projection * vec4(ndc, 1.0, 1.0);
		vec3 ray = near_world.xyz / near_world.w - camera.origin.xyz;
		vec2 slope = vec2(dot(ray, camera.right.xyz), dot(ray, camera.up.xyz)) / max(dot(ray, camera.forward.xyz), 1e-6);
		vec2 unit = (slope * camera.fog.x / camera.fog_extents.zw) * 0.5 + 0.5;
		ivec2 column = clamp(ivec2(floor(unit * vec2(camera.fog_size.xy))), ivec2(0), camera.fog_size.xy - 1);
		if (gl_LocalInvocationIndex == 0u) {
			group_column = column;
		}
		if (gl_LocalInvocationIndex < 4u) {
			group_far[gl_LocalInvocationIndex] = 0u;
		}
		barrier();
		uint far_inverted = inside ? ~floatBitsToUint(max(depth, 0.0)) : 0u;
		ivec2 slot = column - group_column;
		if (all(greaterThanEqual(slot, ivec2(0))) && all(lessThan(slot, ivec2(2)))) {
			atomicMax(group_far[slot.y * 2 + slot.x], far_inverted);
		} else if (inside) {
			atomicMax(columns.data[column.y * camera.fog_size.x + column.x], far_inverted);
		}
		barrier();
		if (gl_LocalInvocationIndex < 4u && group_far[gl_LocalInvocationIndex] != 0u) {
			ivec2 c = group_column + ivec2(gl_LocalInvocationIndex & 1u, gl_LocalInvocationIndex >> 1u);
			if (all(lessThan(c, camera.fog_size.xy))) {
				atomicMax(columns.data[c.y * camera.fog_size.x + c.x], group_far[gl_LocalInvocationIndex]);
			}
		}
	}
	if (!inside || depth <= 0.0) {
		return; // The sky (reverse Z): no surface receives there.
	}
	vec4 world = camera.inv_view_projection * vec4(ndc, depth, 1.0);
	vec3 pos = world.xyz / world.w;
	float view_depth = dot(pos - camera.origin.xyz, camera.forward.xyz);
	for (int i = 0; i < camera.size.z; i++) {
		if (view_depth < masks.data[i].range.x || view_depth > masks.data[i].range.y) {
			continue;
		}
		mark(uint(i), pos, vec3(0.0), ivec2(-1));
	}
#elif defined(MODE_FOG)
	// One thread per froxel. The screen reads a froxel up to the farthest depth seen in the columns around it (fog.z:
	// the bicubic or jittered sampling and the fog's own blur across) and a few slices past (fog.w: the filtering and
	// jitter in depth); its light is sampled anywhere in it (the temporal jitter).
	ivec3 f = ivec3(gl_GlobalInvocationID);
	if (any(greaterThanEqual(f, camera.fog_size.xyz))) {
		return;
	}
	uint far_inverted = 0u;
	int around = int(camera.fog.z);
	for (int y = max(f.y - around, 0); y <= min(f.y + around, camera.fog_size.y - 1); y++) {
		for (int x = max(f.x - around, 0); x <= min(f.x + around, camera.fog_size.x - 1); x++) {
			far_inverted = max(far_inverted, columns.data[y * camera.fog_size.x + x]);
		}
	}
	if (far_inverted == 0u) {
		return; // no pixel reached
	}
	float far_depth = uintBitsToFloat(~far_inverted);
	float fog_length = camera.fog.x;
	float spread = camera.fog.y;
	float reach = fog_length;
	if (far_depth > 0.0) {
		vec4 w = camera.inv_view_projection * vec4(0.0, 0.0, far_depth, 1.0);
		reach = min(dot(w.xyz / w.w - camera.origin.xyz, camera.forward.xyz), fog_length);
	}
	int last = int(floor(pow(clamp(reach / fog_length, 0.0, 1.0), 1.0 / spread) * float(camera.fog_size.z))) + int(camera.fog.w);
	if (f.z > last) {
		return;
	}
	vec3 cell = 1.0 / vec3(camera.fog_size.xyz);
	float u0 = pow(float(f.z) * cell.z, spread);
	float u1 = pow(float(f.z + 1) * cell.z, spread);
	vec3 lo = vec3(1e30);
	vec3 hi = vec3(-1e30);
	for (int k = 0; k < 8; k++) {
		float u = (k & 4) != 0 ? u1 : u0;
		vec2 half_extent = mix(camera.fog_extents.xy, camera.fog_extents.zw, vec2(u));
		vec2 unit = (vec2(f.xy) + vec2(k & 1, (k >> 1) & 1)) * cell.xy;
		vec2 v = (unit * 2.0 - 1.0) * half_extent;
		vec3 corner = camera.origin.xyz + camera.right.xyz * v.x + camera.up.xyz * v.y + camera.forward.xyz * (fog_length * u);
		lo = min(lo, corner);
		hi = max(hi, corner);
	}
	float near_view = fog_length * u0;
	float far_view = fog_length * u1;
	for (int i = 0; i < camera.size.z; i++) {
		if (far_view < masks.data[i].range.x || near_view > masks.data[i].range.y) {
			continue;
		}
		mark(uint(i), (lo + hi) * 0.5, (hi - lo) * 0.5, ivec2(-1));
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
