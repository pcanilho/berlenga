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
	vec4 range; // receiver_near, receiver_far (view depths this cascade serves), how far behind a seen surface it receives (transmittance), how far the camera may move while the cascade is kept (0: drawn every frame)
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
	vec4 right; // xyz: camera x (world), w: the frustum's slope across (negative: orthographic)
	vec4 up; // xyz: camera y (world), w: the frustum's slope up
	vec4 fog_extents; // the fog's frustum half extents: at its start (x, y) and at its length (z, w)
	vec4 fog; // x: length, y: detail spread, z: columns either way the screen reads, w: slices past the depth
	ivec4 fog_size; // froxels across, down, deep (0: no fog); w: transparent boxes count past the fog's length only
}
camera;

// Per fog column, the farthest depth seen through it, inverted (0: none yet; reverse Z, so the largest inverted).
// Declared in every mode: the variants share one layout.
layout(set = 0, binding = 4, std430) restrict buffer Columns {
	uint data[];
}
columns;

#ifdef MODE_DEPTH
layout(set = 0, binding = 3) uniform texture2D depth_buffer;
#elif defined(MODE_BOXES)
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

// Marks the cells under a box in light space (centre, half extents) with its deepest point.
void mark_light(uint p_mask, vec3 lc, vec3 le, ivec2 p_cell_only) {
	Mask m = masks.data[p_mask];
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

vec3 to_light_point(uint p_mask, vec3 p_world) {
	Mask m = masks.data[p_mask];
	return p_world * mat3(m.to_light[0].xyz, m.to_light[1].xyz, m.to_light[2].xyz) + vec3(m.to_light[0].w, m.to_light[1].w, m.to_light[2].w); // columns hold the rows
}

// A world box (centre, half extents).
void mark(uint p_mask, vec3 p_centre, vec3 p_extent, ivec2 p_cell_only) {
	Mask m = masks.data[p_mask];
	vec3 le = p_extent * mat3(abs(m.to_light[0].xyz), abs(m.to_light[1].xyz), abs(m.to_light[2].xyz));
	mark_light(p_mask, to_light_point(p_mask, p_centre), le, p_cell_only);
}

// A box in the camera's view space (x right, y up, z forward from the camera; centre, half extents).
void mark_view(uint p_mask, vec3 p_centre, vec3 p_extent, ivec2 p_cell_only) {
	Mask m = masks.data[p_mask];
	vec3 world = camera.origin.xyz + camera.right.xyz * p_centre.x + camera.up.xyz * p_centre.y + camera.forward.xyz * p_centre.z;
	mat3 rows = mat3(m.to_light[0].xyz, m.to_light[1].xyz, m.to_light[2].xyz);
	vec3 le = abs(camera.right.xyz * rows) * p_extent.x + abs(camera.up.xyz * rows) * p_extent.y + abs(camera.forward.xyz * rows) * p_extent.z;
	mark_light(p_mask, to_light_point(p_mask, world), le, p_cell_only);
}

// The part of a world box (centre, half extents) the camera sees between view depths p_near and p_far, as a box in
// view space: its view-space bounds cut to those depths and to the frustum's width at the far one (right.w and up.w:
// the frustum's slope across and up, negative for an orthographic camera, which is cut in depth only).
bool clip_to_view(vec3 p_centre, vec3 p_extent, float p_near, float p_far, out vec3 r_centre, out vec3 r_extent) {
	vec3 rel = p_centre - camera.origin.xyz;
	vec3 cv = vec3(dot(rel, camera.right.xyz), dot(rel, camera.up.xyz), dot(rel, camera.forward.xyz));
	vec3 ev = vec3(dot(p_extent, abs(camera.right.xyz)), dot(p_extent, abs(camera.up.xyz)), dot(p_extent, abs(camera.forward.xyz)));
	float z0 = max(cv.z - ev.z, p_near);
	float z1 = min(cv.z + ev.z, p_far);
	if (z0 > z1) {
		return false;
	}
	vec2 lo = cv.xy - ev.xy;
	vec2 hi = cv.xy + ev.xy;
	if (camera.right.w >= 0.0) {
		vec2 reach = vec2(camera.right.w, camera.up.w) * max(z1, 0.0);
		lo = max(lo, -reach);
		hi = min(hi, reach);
		if (any(greaterThan(lo, hi))) {
			return false;
		}
	}
	r_centre = vec3((lo + hi) * 0.5, (z0 + z1) * 0.5);
	r_extent = vec3((hi - lo) * 0.5, (z1 - z0) * 0.5);
	return true;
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
	// A cascade kept for the next frame also receives what this pixel's surface may uncover by then: within the parallax
	// of the camera's allowed move at its depth, the farther surfaces seen beside it go on behind it. One pixel in 16, the
	// cells being far coarser.
	// What comes into the view past the frame's edge may stand behind a surface that reaches the edge, however wide: along
	// the edge's rays everything hidden counts, as far as the farthest surface seen on those rows of the frame (the
	// cascade's grown cells reach past the edge).
	bvec2 border = bvec2(p.x == 0 || p.x == camera.size.x - 1, p.y == 0 || p.y == camera.size.y - 1);
	bool edge = (border.x && (p.y & 15) == 0) || (border.y && (p.x & 15) == 0) || all(border);
	if (camera.up.w > 0.0 && (edge || all(equal(p & 3, ivec2(1))))) {
		float move = 0.0;
		for (int i = 0; i < camera.size.z; i++) {
			move = max(move, masks.data[i].range.w);
		}
		vec3 ray = (pos - camera.origin.xyz) / max(view_depth, 0.01);
		float parallax = move * float(camera.size.y) * 0.5 / (camera.up.w * max(view_depth, 0.01)); // pixels
		// Eight ways, in steps short enough to look between near stems.
		for (int k = 0; k < 48 && parallax >= 1.0; k++) {
			float angle = float(k & 7) * 0.785398163;
			ivec2 q = p + ivec2(round(vec2(cos(angle), sin(angle)) * parallax * float((k >> 3) + 1) / 6.0));
			if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, camera.size.xy))) {
				continue;
			}
			float beside = texelFetch(depth_buffer, q, 0).r;
			if (beside <= 0.0 || beside >= depth) {
				continue; // The sky, or nearer.
			}
			vec4 w = camera.inv_view_projection * vec4((vec2(q) + 0.5) / vec2(camera.size.xy) * 2.0 - 1.0, beside, 1.0);
			float beside_depth = dot(w.xyz / w.w - camera.origin.xyz, camera.forward.xyz);
			vec3 behind = camera.origin.xyz + ray * beside_depth;
			for (int i = 0; i < camera.size.z; i++) {
				if (masks.data[i].range.w > 0.0 && beside_depth >= masks.data[i].range.x && beside_depth <= masks.data[i].range.y) {
					vec3 lc = to_light_point(uint(i), behind);
					lc.z -= masks.data[i].range.z;
					mark_light(uint(i), lc, vec3(0.0), ivec2(-1));
				}
			}
		}
		float hidden_to = 0.0;
		if (edge) {
			float farthest = 1.0;
			for (int k = 0; k < 48; k++) {
				ivec2 q = ivec2((k * 2 + 1) * camera.size.x / 96, clamp(p.y + (k % 3) * 8 - 8, 0, camera.size.y - 1));
				farthest = min(farthest, texelFetch(depth_buffer, q, 0).r);
			}
			vec4 w = camera.inv_view_projection * vec4(ndc, max(farthest, 1e-9), 1.0);
			hidden_to = farthest <= 0.0 ? 1e30 : dot(w.xyz / w.w - camera.origin.xyz, camera.forward.xyz);
		}
		for (int i = 0; i < camera.size.z && edge; i++) {
			Mask m = masks.data[i];
			float from = max(view_depth, m.range.x);
			float to = min(hidden_to, m.range.y);
			if (m.range.w <= 0.0 || from >= to) {
				continue;
			}
			vec3 a = to_light_point(uint(i), camera.origin.xyz + ray * from);
			vec3 b = to_light_point(uint(i), camera.origin.xyz + ray * to);
			// Steps no longer than the grown cells reach.
			int steps = clamp(int(ceil(length(b.xy - a.xy) / min(m.extent.z, m.extent.w))), 1, 128);
			for (int k = 0; k <= steps; k++) {
				vec3 lc = mix(a, b, float(k) / float(steps));
				lc.z -= m.range.z;
				mark_light(uint(i), lc, vec3(0.0), ivec2(-1));
			}
		}
	}
	for (int i = 0; i < camera.size.z; i++) {
		if (view_depth < masks.data[i].range.x || view_depth > masks.data[i].range.y) {
			continue;
		}
		// Deeper by the transmittance's reach: a point that far behind the surface along the light.
		vec3 lc = to_light_point(uint(i), pos);
		lc.z -= masks.data[i].range.z;
		mark_light(uint(i), lc, vec3(0.0), ivec2(-1));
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
	// Only the part the camera sees at this cascade's view depths receives: a box far larger than the view (a weather
	// volume) marks that slab of the view, not the whole grid.
	// With fog, everything the camera sees in front of the depth up to the fog's length is marked already (MODE_FOG),
	// a transparent surface's visible part with it: the box counts past that only.
	float near = masks.data[mask].range.x;
	if (camera.fog_size.w != 0) {
		near = max(near, camera.fog.x);
	}
	vec3 vc;
	vec3 ve;
	if (!clip_to_view(centre, extent, near, masks.data[mask].range.y, vc, ve)) {
		return;
	}
	mark_view(mask, vc, ve, cell);
#endif
}
