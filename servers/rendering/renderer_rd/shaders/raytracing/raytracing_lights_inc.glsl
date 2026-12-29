// Light sampling and Next Event Estimation (NEE) for raytracing.
// Requires: raytracing_inc.glsl, brdf_inc.glsl, tlas at binding 1, payload at location 0, bindless_textures[].
// Note: raytracing_shadow_query_inc.glsl requires GL_EXT_ray_query.

// Every trip of these loops is a copy of its body when a driver unrolls it, and the path tracer waits on instruction
// fetches (docs/ideas/pt-code-size.md). A stage that enables GL_EXT_control_flow_attributes defines this before.
#ifndef SHADER_LOOP_DONT_UNROLL
#define SHADER_LOOP_DONT_UNROLL
#endif

// ============================================================================
// Light Types and Constants
// ============================================================================

#define RT_LIGHT_TYPE_OMNI 0 // Point light with radius (soft shadows)
#define RT_LIGHT_TYPE_DIRECTIONAL 1 // Sun/moon with angular size
#define RT_LIGHT_TYPE_SPOT 3 // Spot light with cone falloff

// Reservoir sampling batch size for stochastic light selection.
#ifndef RT_LIGHT_RESERVOIR_SIZE
#define RT_LIGHT_RESERVOIR_SIZE 16
#endif

// ============================================================================
// Light Data (matches C++ RT_LightData, 64 bytes, std430)
// ============================================================================

#define RT_LIGHT_NO_PROJECTOR 0u // Bindless default white texture.

// Bitfield words of C++ RT_LightData; see it for the layout. Positional-only fields are zero for directional lights.
struct RTLightPacked {
	vec3 position; // World pos (omni/spot) or normalized direction (directional).
	float range; // Omni/spot range, 0 = infinite.
	uint emission_rg; // fp16 r, g.
	uint emission_b_radius; // fp16 b, radius.
	uint energy; // fp16 specular, indirect.
	uint masks; // cull_mask : 20, type : 2, unused : 2, shadow_ray_mask : 8.
	uint attenuation_shadow; // fp16 attenuation, shadow opacity.
	uint spot; // fp16 1 - cos(spot angle), 1 / spot attenuation.
	uint orientation_xy; // snorm16 quaternion x, y.
	uint orientation_zw; // snorm16 quaternion z, w.
	uint projector_texture; // index : 24, unused : 8.
	uint reserved0; // Directional projector: float corner u, v (relative to rt_origin), fp16 size u, v. Positional: reserved0 = float volumetric fog energy - 1.
	uint reserved1;
	uint reserved2;
};

struct RTLightData {
	vec3 position; // World pos (omni/spot) or direction (directional).
	uint type; // RT_LIGHT_TYPE_*.
	vec3 emission; // HDR emission color (color * energy).
	float radius; // Light size (omni/spot) or angular radius (directional).
	float attenuation; // Attenuation exponent (2=inverse-square, 1=linear).
	float inv_max_range; // 1/range (-1 = infinite).
	float max_range_squared; // range^2 (0 = infinite).
	float specular_amount; // Godot specular multiplier [0..1].
	float indirect_energy; // Godot indirect energy multiplier.
	float shadow_opacity; // 0 skips the shadow ray; otherwise blends traced transmittance towards 1.
	float one_minus_cos_spot; // 1 - cosine of the spot cone half-angle.
	float inv_spot_attenuation; // Spot cone softness.
	uint light_masks; // Bits 0-19: light_cull_mask (lighting test). Bits 24-31: TLAS shadow-ray mask.
	uint projector_texture; // Bindless sRGB index, RT_LIGHT_NO_PROJECTOR when unset.
	vec4 orientation; // Unit rotation quaternion; the spot cone points along local -Z. Directional: only with a projector.
	vec2 projector_corner; // Directional projector rect in the light's plane (along +X and -Y), metres.
	vec2 projector_size;
	float volume_energy; // Light3D.light_volumetric_fog_energy: how strongly it lights participating media (positional lights).
};

// Light buffer SSBO (binding provided by the including shader via RT_LIGHT_BUFFER_BINDING).
#ifndef RT_LIGHT_BUFFER_BINDING
#define RT_LIGHT_BUFFER_BINDING 13
#endif

layout(set = 0, binding = RT_LIGHT_BUFFER_BINDING, std430) readonly buffer LightBuffer {
	RTLightPacked rt_light_buffer[];
};

layout(set = 0, binding = 40) uniform sampler rt_light_projector_sampler;

// The grid of positional light lists around the camera (RenderRaytracing::build_light_grid):
// which lights can reach a point. In uints: [0..2] cells along x, y, z (0: none), [3] the
// global count G, [4..6] the origin and [7] 1 / cell size (floats' bits), [8] the far
// count F; from RT_LIGHT_GRID_HEADER the G lights in every list (no range), the F lights
// reaching past the grid (the list of points outside it), each cell's start, the cells' lists.
#define RT_LIGHT_GRID_HEADER 12u
#ifndef RT_LIGHT_GRID_BINDING
#define RT_LIGHT_GRID_BINDING 42
#endif

layout(set = 0, binding = RT_LIGHT_GRID_BINDING, std430) readonly buffer LightGridBuffer {
	uint rt_light_grid[];
};

// The lights that can reach p: the global ones at [r_global_start, + r_global_count)
// and the cell's at [r_cell_start, + r_cell_count), indices into rt_light_buffer.
void lights_grid_lists(vec3 p, out uint r_global_start, out uint r_global_count, out uint r_cell_start, out uint r_cell_count) {
	r_global_start = RT_LIGHT_GRID_HEADER;
	r_global_count = rt_light_grid[3];
	// Outside the grid: the far list, the lights whose reach leaves the grid.
	r_cell_start = RT_LIGHT_GRID_HEADER + r_global_count;
	r_cell_count = rt_light_grid[8];
	uvec3 dims = uvec3(rt_light_grid[0], rt_light_grid[1], rt_light_grid[2]);
	if (dims.x == 0u) {
		r_cell_count = 0u;
		return;
	}
	vec3 origin = uintBitsToFloat(uvec3(rt_light_grid[4], rt_light_grid[5], rt_light_grid[6]));
	float inv_cell = uintBitsToFloat(rt_light_grid[7]);
	vec3 c = floor((p - origin) * inv_cell);
	if (any(lessThan(c, vec3(0.0))) || any(greaterThanEqual(c, vec3(dims)))) {
		return;
	}
	uvec3 ci = uvec3(c);
	uint cell = ci.x + dims.x * (ci.y + dims.y * ci.z);
	uint starts = RT_LIGHT_GRID_HEADER + r_global_count + rt_light_grid[8];
	r_cell_start = rt_light_grid[starts + cell];
	r_cell_count = rt_light_grid[starts + cell + 1u] - r_cell_start;
}

// The i-th light of the union of a point's two lists.
uint lights_grid_light(uint i, uint global_start, uint global_count, uint cell_start) {
	return i < global_count ? rt_light_grid[global_start + i] : rt_light_grid[cell_start + (i - global_count)];
}

// ============================================================================
// LIGHT VISIBILITY MEMORY (binding 44)
// ============================================================================
// For each small region of the scene and each light: how many of the last samples of
// it lit the region (shadow ray through, and light on the surface's lit side).
// Selection weights candidates by it, so lamps behind walls, lamps inside a building
// seen from its own walls (no self-shadow ray hit), or a sun under a roof stop eating
// samples where they never land. This is
// the visible-light memory of MegaLights (Narkowicz & Costa, "MegaLights: Stochastic
// Direct Lighting", SIGGRAPH Advances 2025), kept in world space so bounces use it
// too, in a spatial hash like SHaRC's (NVIDIA RTXGI). A light never seen keeps a
// floor share, and resampling divides by the weight it picked with, so the result
// stays unbiased: only where the samples go changes.
//
// Two tables in one buffer:
// - pairs, per (region, light): [2i] key (0 = empty), [2i + 1] tries (bits 0-11), hits
//   (12-23), frame (24-31). Counts fade a little each frame, so the memory follows
//   moving lights and doors. Selection weights candidates by it.
// - lists, per region: [9i] key, then 8 entries of light index + 1 (bits 0-15) and the
//   frame it was last seen lit (24-31). Lights that shadow rays reached from the region
//   lately: half the candidates are drawn from it, so in a place where a few of many
//   lights in range are visible (a street among lit buildings), selection finds them
//   rather than hoping a uniform draw does. As MegaLights' visible-light list.
//
// A trace only reads what earlier frames learned. Its outcomes go to pending tables
// (order-free atomic adds and maxes), and lights_vis_fold() merges them into the two
// tables in its own dispatch before the next trace, as SHaRC's update and resolve
// passes and MegaLights' visible light hash (written this frame, read as history next
// frame). Read and written in one trace, a region's weight changed with the GPU's
// thread order, and so did the image.
// - pending pairs, per pair slot: tries, hits.
// - pending lists, per list slot: 8 entries of light index + 1, the largest of the
//   lights hashed to that entry this frame.

#define RT_LIGHT_VIS_BINDING 44
// Not coherent (RT_TABLE_COHERENT, raytracing_inc.glsl): what a trace reads here only lights_vis_fold() writes, before it.
layout(set = 0, binding = RT_LIGHT_VIS_BINDING, std430) RT_TABLE_COHERENT buffer LightVisibilityBuffer {
	uint data[];
}
rt_light_vis;

#define RT_LIGHT_VIS_PAIRS 262144u // must match RT_LIGHT_VISIBILITY_PAIRS (render_raytracing.h)
#define RT_LIGHT_VIS_LISTS 65536u // must match RT_LIGHT_VISIBILITY_LISTS
#define RT_LIGHT_VIS_LIST_SIZE 8u
#define RT_LIGHT_VIS_LIST_BASE (2u * RT_LIGHT_VIS_PAIRS)
#define RT_LIGHT_VIS_PENDING_BASE (RT_LIGHT_VIS_LIST_BASE + 9u * RT_LIGHT_VIS_LISTS)
#define RT_LIGHT_VIS_PENDING_LIST_BASE (RT_LIGHT_VIS_PENDING_BASE + 2u * RT_LIGHT_VIS_PAIRS)
#define RT_LIGHT_VIS_UINTS (RT_LIGHT_VIS_PENDING_LIST_BASE + RT_LIGHT_VIS_LIST_SIZE * RT_LIGHT_VIS_LISTS) // must match RT_LIGHT_VISIBILITY_UINTS
#define RT_LIGHT_VIS_PROBES 4u
#define RT_LIGHT_VIS_DIRECTIONAL 0xFFFFu // the directional group's entry
#define RT_LIGHT_VIS_FLOOR 0.02 // share left to a light that looked hidden
#define RT_LIGHT_VIS_STALE 64u // frames before a slot may be taken by another key
#define RT_LIGHT_VIS_CELL 1.0 // region size near the camera, metres
#define RT_LIGHT_VIS_NEAR 16.0 // regions double in size every octave of distance past this
#define RT_LIGHT_VIS_FADE 3u // counts lose 1 / 2^FADE a frame
#define RT_LIGHT_VIS_RECORD_EVERY 4u // at most one pixel in this many records its shadow ray outcomes
#define RT_LIGHT_VIS_RECORD_PIXELS 65536u // pixels that record each frame, whatever the resolution

uint lights_vis_hash(uint x) {
	x ^= x >> 16u;
	x *= 0x7feb352du;
	x ^= x >> 15u;
	x *= 0x846ca68bu;
	x ^= x >> 16u;
	return x;
}

bool lights_vis_enabled() {
	return get_rt_param(RT_PARAM_LIGHT_VISIBILITY) > 0.5 && uint(rt_light_vis.data.length()) >= RT_LIGHT_VIS_UINTS;
}

// The region a shading point falls in: RT_LIGHT_VIS_CELL cells near the camera,
// doubling every octave of distance past RT_LIGHT_VIS_NEAR (as SHaRC's levels), split
// by the facing axis so
// a wall's two sides and the floor beside it learn apart. 0 when the memory is off.
uint lights_vis_region(vec3 p, vec3 N) {
	if (!lights_vis_enabled()) {
		return 0u;
	}
	vec3 cam = vec3(scene_data_block.data.inv_view_matrix[0].w, scene_data_block.data.inv_view_matrix[1].w, scene_data_block.data.inv_view_matrix[2].w);
	float level = clamp(floor(log2(max(distance(p, cam), RT_LIGHT_VIS_NEAR) / RT_LIGHT_VIS_NEAR)), 0.0, 15.0);
	ivec3 c = rt_world_cell(p, RT_LIGHT_VIS_CELL * exp2(level));
	vec3 a = abs(N);
	uint axis = a.x > a.y ? (a.x > a.z ? 0u : 2u) : (a.y > a.z ? 1u : 2u);
	uint side = N[axis] < 0.0 ? 1u : 0u;
	uint h = lights_vis_hash(uint(c.x) + 0x9e3779b9u);
	h = lights_vis_hash(h ^ uint(c.y));
	h = lights_vis_hash(h ^ uint(c.z));
	return max(lights_vis_hash(h ^ (uint(level) | (axis << 4u) | (side << 6u))), 1u);
}

uint lights_vis_key(uint region, uint light) {
	return max(lights_vis_hash(region ^ (light * 0x9e3779b9u)), 1u);
}

uint lights_vis_slots() {
	return RT_LIGHT_VIS_PAIRS;
}

// Counts faded to this frame.
uvec2 lights_vis_counts(uint value, uint frame) {
	uint age = min((frame - (value >> 24u)) & 0xFFu, 16u);
	uint tries = value & 0xFFFu;
	uint hits = (value >> 12u) & 0xFFFu;
	for (uint i = 0u; i < age; i++) {
		tries -= tries >> RT_LIGHT_VIS_FADE;
		hits -= hits >> RT_LIGHT_VIS_FADE;
	}
	return uvec2(hits, tries);
}

// Frames since a stamped value (bits 24-31) was written.
uint lights_vis_age(uint value, uint frame) {
	return (frame - (value >> 24u)) & 0xFFu;
}

// Fraction of recent shadow rays that got through, 0.5 when unknown. A pair nobody has
// fed for RT_LIGHT_VIS_STALE frames reads as unknown: a trace may hand its slot to
// another key, and the answer must not depend on whether that happened yet.
float lights_vis_read(uint region, uint light) {
	if (region == 0u) {
		return 0.5;
	}
	uint key = lights_vis_key(region, light);
	uint slots = lights_vis_slots();
	uint s = lights_vis_hash(key ^ 0x85ebca6bu) % slots;
	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < RT_LIGHT_VIS_PROBES; i++) {
		uint k = rt_light_vis.data[2u * s];
		if (k == key) {
			uint value = rt_light_vis.data[2u * s + 1u];
			uint frame = uint(get_rt_param(RT_PARAM_FRAME_INDEX)) & 0xFFu;
			if (lights_vis_age(value, frame) >= RT_LIGHT_VIS_STALE) {
				return 0.5;
			}
			uvec2 c = lights_vis_counts(value, frame);
			return (float(c.x) + 0.5) / (float(c.y) + 1.0);
		}
		if (k == 0u) {
			break;
		}
		s = (s + 1u) % slots;
	}
	return 0.5;
}

// Selection weight from the memory: 1 where seen, the floor where hidden.
float lights_vis_weight(uint region, uint light) {
	return region == 0u ? 1.0 : max(lights_vis_read(region, light), RT_LIGHT_VIS_FLOOR);
}

void lights_vis_list_add(uint region, uint light);

// One sample's outcome for a light, from this region: p_lit when it added light.
void lights_vis_record(uint region, uint light, bool p_lit) {
	if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u && !RT_IN_TRACE) {
		return; // a ReSTIR PT replay (raytracing_restir_pt_inc.glsl) shades without writing
	}
	if (region == 0u) {
		return;
	}
	// About RT_LIGHT_VIS_RECORD_PIXELS pixels record each frame, a different set every frame
	// (at least one in RT_LIGHT_VIS_RECORD_EVERY): a hit rate is a ratio, so a subset learns it
	// as well, and the atomics on a hot region stop growing with resolution.
	uint every = max(RT_LIGHT_VIS_RECORD_EVERY, (RT_LAUNCH_SIZE.x * RT_LAUNCH_SIZE.y) / RT_LIGHT_VIS_RECORD_PIXELS);
	uint pick = (RT_LAUNCH_ID.x * 0x8da6b343u) ^ (RT_LAUNCH_ID.y * 0xd8163841u) ^ (uint(get_rt_param(RT_PARAM_FRAME_INDEX)) * 0x9e3779b9u);
	if (lights_vis_hash(pick) % every != 0u) {
		return;
	}
	if (p_lit && light != RT_LIGHT_VIS_DIRECTIONAL) {
		lights_vis_list_add(region, light);
	}
	uint frame = uint(get_rt_param(RT_PARAM_FRAME_INDEX)) & 0xFFu;
	uint key = lights_vis_key(region, light);
	uint slots = lights_vis_slots();
	uint s = lights_vis_hash(key ^ 0x85ebca6bu) % slots;
	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < RT_LIGHT_VIS_PROBES; i++) {
		uint k = rt_light_vis.data[2u * s];
		bool mine = k == key;
		if (!mine && k == 0u) {
			uint prev = atomicCompSwap(rt_light_vis.data[2u * s], 0u, key);
			mine = prev == 0u || prev == key;
			if (prev == 0u) {
				atomicExchange(rt_light_vis.data[2u * s + 1u], frame << 24u);
			}
		} else if (!mine && lights_vis_age(rt_light_vis.data[2u * s + 1u], frame) >= RT_LIGHT_VIS_STALE) {
			// A slot nobody has fed for a while goes to the newcomer. The plain reads may be older than this trace (the
			// buffer is not coherent), so the slot is looked at again through atomics. Its stamp is taken before its key,
			// so of two newcomers one gets it; a stamp of 0 is a slot claimed a moment ago.
			k = atomicOr(rt_light_vis.data[2u * s], 0u);
			if (k != key) {
				uint old_value = atomicOr(rt_light_vis.data[2u * s + 1u], 0u);
				if (old_value != 0u && lights_vis_age(old_value, frame) >= RT_LIGHT_VIS_STALE &&
						atomicCompSwap(rt_light_vis.data[2u * s + 1u], old_value, frame << 24u) == old_value) {
					atomicExchange(rt_light_vis.data[2u * s], key);
					k = key;
				}
			}
			mine = k == key;
		}
		if (mine) {
			// Counted for lights_vis_fold(): adds land the same in any order.
			atomicAdd(rt_light_vis.data[RT_LIGHT_VIS_PENDING_BASE + 2u * s], 1u);
			if (p_lit) {
				atomicAdd(rt_light_vis.data[RT_LIGHT_VIS_PENDING_BASE + 2u * s + 1u], 1u);
			}
			return;
		}
		s = (s + 1u) % slots;
	}
}

// The region's list slot (its first uint), claiming one when p_claim; ~0u if none.
uint lights_vis_list_slot(uint region, bool p_claim) {
	if (region == 0u) {
		return ~0u;
	}
	uint frame = uint(get_rt_param(RT_PARAM_FRAME_INDEX)) & 0xFFu;
	uint s = lights_vis_hash(region ^ 0x27d4eb2fu) % RT_LIGHT_VIS_LISTS;
	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < RT_LIGHT_VIS_PROBES; i++) {
		uint base = RT_LIGHT_VIS_LIST_BASE + 9u * s;
		uint k = rt_light_vis.data[base];
		if (k == region) {
			return base;
		}
		if (p_claim) {
			if (k == 0u) {
				uint prev = atomicCompSwap(rt_light_vis.data[base], 0u, region);
				if (prev == 0u || prev == region) {
					return base;
				}
				k = prev;
			}
			// A list none of whose entries was refreshed for a while goes to the newcomer. Its
			// entries stay until lights_vis_fold() clears them: readers skip stale entries, so
			// the list reads empty before and after the hand-over alike.
			uint newest = 0u;
			for (uint e = 0u; e < RT_LIGHT_VIS_LIST_SIZE; e++) {
				uint v = rt_light_vis.data[base + 1u + e];
				if (v != 0u) {
					newest = max(newest, 256u - ((frame - (v >> 24u)) & 0xFFu));
				}
			}
			if (256u - newest >= RT_LIGHT_VIS_STALE && atomicCompSwap(rt_light_vis.data[base], k, region) == k) {
				return base;
			}
		} else if (k == 0u) {
			break;
		}
		s = (s + 1u) % RT_LIGHT_VIS_LISTS;
	}
	return ~0u;
}

// A light that lit the region: lights_vis_fold() adds it to the region's list. Lights
// hashed to the same pending entry keep the largest index, whatever order they come in.
void lights_vis_list_add(uint region, uint light) {
	uint base = lights_vis_list_slot(region, true);
	if (base == ~0u) {
		return;
	}
	uint list = (base - RT_LIGHT_VIS_LIST_BASE) / 9u;
	uint e = lights_vis_hash(light ^ 0x165667b1u) % RT_LIGHT_VIS_LIST_SIZE;
	atomicMax(rt_light_vis.data[RT_LIGHT_VIS_PENDING_LIST_BASE + RT_LIGHT_VIS_LIST_SIZE * list + e], light + 1u);
}

// Merges a frame's pending outcomes into the tables, before the next trace reads them
// (render_forward_clustered_pt.cpp dispatches it with the radiance cache's resolve).
// Thread p_thread of p_threads takes every p_threads-th slot. The outcomes are stamped
// with the frame that traced them, so the counts fade as when they were written in it.
void lights_vis_fold(uint p_thread, uint p_threads) {
	if (!lights_vis_enabled()) {
		return;
	}
	uint frame = (uint(get_rt_param(RT_PARAM_FRAME_INDEX)) - 1u) & 0xFFu;
	for (uint s = p_thread; s < RT_LIGHT_VIS_PAIRS; s += p_threads) {
		uint tries_add = rt_light_vis.data[RT_LIGHT_VIS_PENDING_BASE + 2u * s];
		if (tries_add == 0u) {
			continue;
		}
		uint hits_add = rt_light_vis.data[RT_LIGHT_VIS_PENDING_BASE + 2u * s + 1u];
		rt_light_vis.data[RT_LIGHT_VIS_PENDING_BASE + 2u * s] = 0u;
		rt_light_vis.data[RT_LIGHT_VIS_PENDING_BASE + 2u * s + 1u] = 0u;
		uvec2 c = lights_vis_counts(rt_light_vis.data[2u * s + 1u], frame);
		uint hits = c.x + hits_add;
		uint tries = c.y + tries_add;
		while (tries >= 0xFFFu) {
			hits >>= 1u;
			tries >>= 1u;
		}
		rt_light_vis.data[2u * s + 1u] = tries | (min(hits, tries) << 12u) | (frame << 24u);
	}
	for (uint l = p_thread; l < RT_LIGHT_VIS_LISTS; l += p_threads) {
		uint base = RT_LIGHT_VIS_LIST_BASE + 9u * l;
		uint pending = RT_LIGHT_VIS_PENDING_LIST_BASE + RT_LIGHT_VIS_LIST_SIZE * l;
		for (uint e = 0u; e < RT_LIGHT_VIS_LIST_SIZE; e++) {
			uint v = rt_light_vis.data[base + 1u + e];
			if (v != 0u && lights_vis_age(v, frame) >= RT_LIGHT_VIS_STALE) {
				rt_light_vis.data[base + 1u + e] = 0u; // seen too long ago, or left by the slot's last region
			}
		}
		for (uint p = 0u; p < RT_LIGHT_VIS_LIST_SIZE; p++) {
			uint light1 = rt_light_vis.data[pending + p];
			if (light1 == 0u) {
				continue;
			}
			rt_light_vis.data[pending + p] = 0u;
			// Refreshes the light's entry, or takes the one seen longest ago.
			uint entry = light1 | (frame << 24u);
			uint target = 0u;
			uint oldest_age = 0u;
			for (uint e = 0u; e < RT_LIGHT_VIS_LIST_SIZE; e++) {
				uint v = rt_light_vis.data[base + 1u + e];
				if ((v & 0xFFFFu) == light1) {
					target = e;
					break;
				}
				uint age = v == 0u ? 256u : lights_vis_age(v, frame);
				if (age >= oldest_age) {
					oldest_age = age;
					target = e;
				}
			}
			rt_light_vis.data[base + 1u + target] = entry;
		}
	}
}

uint lights_get_type(uint idx) {
	return bitfieldExtract(rt_light_buffer[idx].masks, 20, 2);
}

RTLightData lights_get(uint idx) {
	RTLightPacked p = rt_light_buffer[idx];
	RTLightData light;
	light.position = p.position;
	light.type = bitfieldExtract(p.masks, 20, 2);
	vec2 emission_b_radius = unpackHalf2x16(p.emission_b_radius);
	light.emission = vec3(unpackHalf2x16(p.emission_rg), emission_b_radius.x);
	light.radius = emission_b_radius.y;
	vec2 energy = unpackHalf2x16(p.energy);
	light.specular_amount = energy.x;
	light.indirect_energy = energy.y;
	vec2 attenuation_shadow = unpackHalf2x16(p.attenuation_shadow);
	light.attenuation = attenuation_shadow.x;
	light.shadow_opacity = attenuation_shadow.y;
	light.inv_max_range = p.range > 0.0 ? 1.0 / p.range : -1.0;
	light.max_range_squared = p.range * p.range;
	vec2 spot = unpackHalf2x16(p.spot);
	light.one_minus_cos_spot = spot.x;
	light.inv_spot_attenuation = spot.y;
	light.light_masks = p.masks;
	light.projector_texture = bitfieldExtract(p.projector_texture, 0, 24);
	vec4 q = vec4(unpackSnorm2x16(p.orientation_xy), unpackSnorm2x16(p.orientation_zw));
	light.orientation = q * inversesqrt(max(dot(q, q), 1e-8));
	light.projector_corner = vec2(uintBitsToFloat(p.reserved0), uintBitsToFloat(p.reserved1));
	light.projector_size = max(unpackHalf2x16(p.reserved2), vec2(0.01));
	// Stored minus one, so a light written without it (all zero bits) lights media fully.
	light.volume_energy = light.type == RT_LIGHT_TYPE_DIRECTIONAL ? 1.0 : max(1.0 + uintBitsToFloat(p.reserved0), 0.0);
	return light;
}

// Rotates p_v by the unit quaternion p_q.
vec3 lights_rotate(vec4 p_q, vec3 p_v) {
	return p_v + 2.0 * cross(p_q.xyz, cross(p_q.xyz, p_v) + p_q.w * p_v);
}

// ============================================================================
// Unified Cone Sampling (for sphere, directional, spot lights)
// ============================================================================

struct LightSample {
	vec3 cone_axis; // Direction to sample around (normalized).
	float cos_theta_max; // Cone half-angle cosine (1.0 = point, 0.0 = hemisphere).
	vec3 emission; // Light radiance.
	float distance_sq; // Squared distance to light (0 = directional).
	float max_distance; // Max shadow ray distance.
};

// Build orthonormal basis from a single direction.
void lights_build_basis(vec3 dir, out vec3 tangent, out vec3 bitangent) {
	vec3 up = abs(dir.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
	tangent = normalize(cross(up, dir));
	bitangent = cross(dir, tangent);
}

// Transform local direction to world space around axis.
vec3 lights_local_to_world(vec3 local_dir, vec3 axis) {
	vec3 tangent, bitangent;
	lights_build_basis(axis, tangent, bitangent);
	return local_dir.x * tangent + local_dir.y * bitangent + local_dir.z * axis;
}

// Prepare unified cone sample from any light type.
LightSample lights_prepare_sample(vec3 hit_pos, RTLightData light) {
	LightSample s;

	vec3 to_light = light.position - hit_pos;
	float dist_sq = dot(to_light, to_light);
	float inv_dist = inversesqrt(dist_sq + 1e-10);
	float dist = dist_sq * inv_dist;

	float is_directional = (light.type == RT_LIGHT_TYPE_DIRECTIONAL) ? 1.0 : 0.0;

	// Cone axis.
	vec3 sphere_axis = to_light * inv_dist;
	vec3 dir_axis = -normalize(light.position);
	s.cone_axis = mix(sphere_axis, dir_axis, is_directional);

	// Distance (0 for directional = no falloff).
	s.distance_sq = mix(dist_sq, 0.0, is_directional);

	// Cone angle from subtended solid angle.
	float sin_theta_sphere = clamp(light.radius * inv_dist, 0.0, 1.0);
	float cos_theta_sphere = sqrt(max(0.0, 1.0 - sin_theta_sphere * sin_theta_sphere));
	float cos_theta_dir = cos(light.radius);
	s.cos_theta_max = mix(cos_theta_sphere, cos_theta_dir, is_directional);
	s.cos_theta_max = min(s.cos_theta_max, 0.999999);

	s.emission = light.emission;

	// Max shadow ray distance.
	float sphere_max = dist + light.radius;
	float dir_max = 10000.0;
	s.max_distance = mix(sphere_max, dir_max, is_directional);

	return s;
}

// Sample a direction within the light's cone.
vec3 lights_sample_cone(LightSample ls, vec2 u, out float pdf) {
	float cos_theta = 1.0 - u.x * (1.0 - ls.cos_theta_max);
	float sin_theta = sqrt(max(0.0, 1.0 - cos_theta * cos_theta));
	float phi = 2.0 * PI * u.y;

	vec3 local_dir = vec3(sin_theta * cos(phi), sin_theta * sin(phi), cos_theta);
	vec3 L = lights_local_to_world(local_dir, ls.cone_axis);

	float solid_angle = 2.0 * PI * (1.0 - ls.cos_theta_max);
	pdf = 1.0 / max(solid_angle, 1e-10);

	return L;
}

// ============================================================================
// Attenuation
// ============================================================================

// Godot-style windowed distance attenuation, identical to the rasterizer's get_omni_attenuation().
// window = (1 - (d/range)^4)^2, combined with pow(d, -decay). Not clamped: lights closer than
// 1 unit must brighten past 1.0, which small-range fixture lights rely on.
float lights_get_attenuation(LightSample ls, float inv_max_range, float decay) {
	if (ls.distance_sq <= 0.0) {
		return 1.0; // Directional: no distance attenuation.
	}

	float distance = sqrt(ls.distance_sq);
	float atten = pow(max(distance, 0.0001), -decay);

	// Windowed falloff if range is finite (inv_max_range >= 0).
	if (inv_max_range >= 0.0) {
		float nd = distance * inv_max_range;
		nd *= nd;
		nd *= nd; // nd^4
		nd = max(1.0 - nd, 0.0);
		nd *= nd; // nd^2 window
		return atten * nd;
	}

	return atten;
}

// Per-light specular multiplier.
float lights_get_specular_multiplier(float specular_amount, float roughness) {
	if (specular_amount >= 0.0) {
		return specular_amount;
	} else {
		float r3 = roughness * roughness * roughness;
		return mix(0.0, r3, -specular_amount);
	}
}

// Projector tint for light-to-surface direction p_dir, using the rasterizer's mapping. 1.0 without a projector.
vec3 lights_projector_color(RTLightData light, vec3 p_dir) {
	if (light.projector_texture == RT_LIGHT_NO_PROJECTOR) {
		return vec3(1.0);
	}
	vec3 local = lights_rotate(vec4(-light.orientation.xyz, light.orientation.w), p_dir);
	vec2 uv;
	if (light.type == RT_LIGHT_TYPE_SPOT) {
		// Perspective onto [-1, 1] along -Z with the rasterizer's fov = 2 * spot angle, clamped below 90 degrees.
		// The texture's V axis points down.
		float omc = light.one_minus_cos_spot;
		float cot_spot = max(1.0 - omc, 0.0017453) * inversesqrt(max(omc * (2.0 - omc), 1e-8));
		vec2 ndc = local.xy * cot_spot / max(-local.z, 1e-4);
		uv = vec2(ndc.x, -ndc.y) * 0.5 + 0.5;
	} else {
		// Equirectangular panorama, as the rasterizer's decal atlas converts it to dual paraboloid: -Z at u = 0, down at v = 0.
		uv = vec2(fract(atan(-local.x, -local.z) * (0.5 / PI)), acos(clamp(-local.y, -1.0, 1.0)) * (1.0 / PI));
	}
	vec4 projector = textureLod(sampler2D(bindless_textures[nonuniformEXT(light.projector_texture)], rt_light_projector_sampler), uv, 0.0);
	return projector.rgb * projector.a;
}

// The sun through the clouds past the cloud shadow map, from WeatherMap3D's cloud sky map (its columns' optical depth
// straight up in green, height in blue): the column where the sun's ray from p_pos (relative to rt_origin) reaches
// the clouds' height, its slant depth tau / sun.y, and the diffuse transmission 1 / (1 + 3/4 (1 - g) tau) (g 0.85), as
// the rasterizer's cloud_far_sun().
float lights_cloud_far_sun(vec3 p_pos, vec3 p_to_sun) {
	uint map = uint(get_rt_param(RT_PARAM_CLOUD_SKY_MAP));
	if (map == 0u || p_to_sun.y < 0.02) {
		return 1.0;
	}
	vec3 w = p_pos + rt_origin.xyz;
	vec2 corner = vec2(get_rt_param(RT_PARAM_CLOUD_SKY_X), get_rt_param(RT_PARAM_CLOUD_SKY_Z));
	vec2 uv = (w.xz - corner) / RT_CLOUD_SKY_EXTENT;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		// Past the map: the clouds' mean transmission straight up, the map's last level (cloud_far_sun()).
		int last = textureQueryLevels(sampler2D(bindless_textures[nonuniformEXT(map)], rt_light_projector_sampler)) - 1;
		float t_up = texelFetch(sampler2D(bindless_textures[nonuniformEXT(map)], rt_light_projector_sampler), ivec2(0), last).a;
		return 1.0 / (1.0 + (1.0 / max(t_up, 1e-3) - 1.0) / p_to_sun.y);
	}
	float h = textureLod(sampler2D(bindless_textures[nonuniformEXT(map)], rt_light_projector_sampler), uv, 0.0).b;
	if (w.y >= h) {
		return 1.0;
	}
	vec2 q = (w.xz + p_to_sun.xz / p_to_sun.y * (h - w.y) - corner) / RT_CLOUD_SKY_EXTENT;
	float tau = textureLod(sampler2D(bindless_textures[nonuniformEXT(map)], rt_light_projector_sampler), clamp(q, vec2(0.0), vec2(1.0)), 0.0).g;
	return 1.0 / (1.0 + 0.75 * (1.0 - 0.85) * tau / p_to_sun.y);
}

// A directional light's projector at p_pos, projected along the light over a rect in its plane
// (the rasterizer's directional_cloud_projector()). White without one or outside the rect; for the weather's cloud
// map (alpha 254), the far cloud shadow past it, blended over the map's outer tenth.
vec3 lights_directional_projector_color(RTLightData light, vec3 p_pos) {
	if (light.projector_texture == RT_LIGHT_NO_PROJECTOR) {
		return vec3(1.0);
	}
	vec3 axis_u = lights_rotate(light.orientation, vec3(1.0, 0.0, 0.0));
	vec3 axis_v = -lights_rotate(light.orientation, vec3(0.0, 1.0, 0.0));
	vec2 uv = (vec2(dot(p_pos, axis_u), dot(p_pos, axis_v)) - light.projector_corner) / light.projector_size;
	bool inside = all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
	vec4 projector = textureLod(sampler2D(bindless_textures[nonuniformEXT(light.projector_texture)], rt_light_projector_sampler), clamp(uv, vec2(0.005), vec2(0.995)), 0.0);
	if (abs(projector.a * 255.0 - 254.0) >= 0.25) {
		return inside ? projector.rgb * projector.a : vec3(1.0);
	}
	vec2 e = abs(uv * 2.0 - 1.0);
	float far_w = inside ? smoothstep(0.8, 1.0, max(e.x, e.y)) : 1.0;
	vec3 near = projector.rgb * projector.a;
	if (far_w <= 0.0) {
		return near;
	}
	vec3 to_sun = lights_rotate(light.orientation, vec3(0.0, 0.0, 1.0));
	return mix(near, vec3(lights_cloud_far_sun(p_pos, to_sun) * projector.a), far_w);
}

// The sun's direct beam through the clouds past the cloud shadow map (lights_cloud_far_sun()'s columns): exp(-tau /
// sun.y) over the column the sun's ray reaches. Past the column map, the clouds' mean diffuse transmission straight up
// along the slant (the map keeps no mean of the beam; for broken cloud the two are close, under a deck it is lighter
// than the beam).
float lights_cloud_far_beam(vec3 p_pos, vec3 p_to_sun) {
	uint map = uint(get_rt_param(RT_PARAM_CLOUD_SKY_MAP));
	if (map == 0u || p_to_sun.y < 0.02) {
		return 1.0;
	}
	vec3 w = p_pos + rt_origin.xyz;
	vec2 corner = vec2(get_rt_param(RT_PARAM_CLOUD_SKY_X), get_rt_param(RT_PARAM_CLOUD_SKY_Z));
	vec2 uv = (w.xz - corner) / RT_CLOUD_SKY_EXTENT;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return lights_cloud_far_sun(p_pos, p_to_sun);
	}
	float h = textureLod(sampler2D(bindless_textures[nonuniformEXT(map)], rt_light_projector_sampler), uv, 0.0).b;
	if (w.y >= h) {
		return 1.0;
	}
	vec2 q = (w.xz + p_to_sun.xz / p_to_sun.y * (h - w.y) - corner) / RT_CLOUD_SKY_EXTENT;
	float tau = textureLod(sampler2D(bindless_textures[nonuniformEXT(map)], rt_light_projector_sampler), clamp(q, vec2(0.0), vec2(1.0)), 0.0).g;
	return exp(-tau / p_to_sun.y);
}

// The sun's direct beam through the clouds at p_pos. WeatherMap3D's cloud map holds the clouds' diffuse
// transmission 1 / (1 + 3/4 (1 - g) tau), marked by alpha 254; the beam exp(-tau) is taken back out of it, as the
// froxel fog does (fog_directional_projector). Past the map (and over its outer tenth, blended) the far beam from the
// cloud sky map's columns, so haze kilometres out is not sunlit under an overcast. Any other projector is its colour.
vec3 lights_directional_projector_beam(RTLightData light, vec3 p_pos) {
	if (light.projector_texture == RT_LIGHT_NO_PROJECTOR) {
		return vec3(1.0);
	}
	vec3 axis_u = lights_rotate(light.orientation, vec3(1.0, 0.0, 0.0));
	vec3 axis_v = -lights_rotate(light.orientation, vec3(0.0, 1.0, 0.0));
	vec2 uv = (vec2(dot(p_pos, axis_u), dot(p_pos, axis_v)) - light.projector_corner) / light.projector_size;
	bool inside = all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
	vec4 projector = textureLod(sampler2D(bindless_textures[nonuniformEXT(light.projector_texture)], rt_light_projector_sampler), clamp(uv, vec2(0.005), vec2(0.995)), 0.0);
	if (abs(projector.a * 255.0 - 254.0) >= 0.25) {
		return inside ? projector.rgb * projector.a : vec3(1.0);
	}
	vec3 near = exp(-(1.0 / max(projector.rgb, vec3(1e-3)) - 1.0) / (0.75 * (1.0 - 0.85))) * projector.a;
	vec2 e = abs(uv * 2.0 - 1.0);
	float far_w = inside ? smoothstep(0.8, 1.0, max(e.x, e.y)) : 1.0;
	if (far_w <= 0.0) {
		return near;
	}
	vec3 to_sun = lights_rotate(light.orientation, vec3(0.0, 0.0, 1.0));
	return mix(near, vec3(lights_cloud_far_beam(p_pos, to_sun) * projector.a), far_w);
}

// Shadow rays' opacity flags (opaque shadow traversal; raytracing_shadow_query_inc.glsl says more).
#ifndef RT_SHADOW_OPACITY_RAY_FLAGS
#ifdef RT_OPAQUE_SHADOW_TRAVERSAL
#define RT_SHADOW_OPACITY_RAY_FLAGS gl_RayFlagsNoneEXT
#else
#define RT_SHADOW_OPACITY_RAY_FLAGS gl_RayFlagsNoOpaqueEXT
#endif
#endif

// Raygen (the transparent pass's light cache) traces its shadow rays, unless rendering/pathtracing/raygen_inline_shadows.
// With RT_RAYGEN_READS_GEOMETRY it has the geometry tables and takes the alpha test for its reflections' motion.
#if !defined(RT_LIGHTS_TRACE_SHADOWS_ONLY) || defined(RT_RAYGEN_READS_GEOMETRY)
#include "raytracing_shadow_query_inc.glsl"
#if defined(USE_RAY_QUERY_SHADOWS) && !defined(RT_LIGHTS_TRACE_SHADOWS_ONLY)
#include "raytracing_shadow_inline_inc.glsl"
#endif
#endif

#include "raytracing_caustics_inc.glsl"
#include "raytracing_volume_inc.glsl"

// ============================================================================
// Shadow Ray (traceRayEXT pipeline)
// ============================================================================

// A ray of rt_shadow_select_sky() that asks for the sky, not a light: a bit past the ray's 8 mask bits. It is traced as
// rt_sky_visibility() traces it (a bounce ray's flags; everything stops it), from the same place as the lights' rays.
#define RT_SHADOW_REQ_SKY 0x100u

#ifndef RT_STAGE_SHADE
// rendering/pathtracing/thin_shadow_light_by_material: a light's shadow ray that runs no shader at a leaf or a blade.
//
// Every ray first traces with the thin casters opaque and ends at whatever stops it. Something solid: no light. A thin
// caster: the ray goes on with a chance equal to the light that caster lets through, which its material tells
// (rt_entry_thin_light()), or to thin_shadow_ray_share if that is more: few rays of full worth are noisier than more of
// less, and going on takes no shader. It then walks from leaf to leaf along the same line, each one's light multiplied in
// and each one a chance to stop that keeps the ray's worth. Last, one trace that
// skips every opaque caster asks the glass, cut-outs and blended surfaces on the way. This is stochastic transparency
// (Enderton et al. 2010) with the alpha read from the material after the hit, where thin_shadow_ray_share draws before
// the ray and has the surface's shader answer. Any chance is right on average: the walk starts over from the ray's
// origin and divides by it.
//
// A caster whose material does not tell its light: thin_shadow_ray_share of the rays that reach it trace again over the
// whole line with the shaders, as without this setting.
// docs/ideas/thin-shadow-casters.md, "Light through a leaf from its material".
#define RT_THIN_WALK_LEGS 12u
#define RT_THIN_WALK_FIRST 0u // Anything that stops the ray, thin casters included.
#define RT_THIN_WALK_NEAREST 1u // The nearest opaque caster, leaf by leaf.
#define RT_THIN_WALK_REST 2u // Only what has a shader of its own to ask: glass, cut-outs, blended surfaces.
#define RT_THIN_WALK_SHADERS 3u // Every caster's own shader.
#define RT_THIN_WALK_SINGLE 4u // No walk: one ray, for the sky or with the setting off. Here so that a shader holds one trace, not two.

// With inline shadow rays each trace of the walk is a ray query in this shader: no shader runs at a leaf, so nothing is
// left for the pipeline to do, and the state around the ray need not be saved for one. A ray that meets something only a
// pipeline shader knows is traced, unless the scene holds nothing of the kind (RT_FLAG_SCENE_NO_SHADOW_FALLBACK).
// docs/ideas/inline-shadow-rays.md, "Leaves whose light the material tells".
#if defined(USE_RAY_QUERY_SHADOWS) && !defined(RT_LIGHTS_TRACE_SHADOWS_ONLY)
#define RT_THIN_WALK_INLINE
#endif

// The triangle a hit object holds, as RT_GL_PRIMITIVE_ID. Only NVIDIA's reordering extension tells a cluster structure's
// cluster; without it the triangle stays unknown there and the caster's own shader answers.
#define RT_TRIANGLE_UNKNOWN 0xFFFFFFFFu
#ifndef RT_CLUSTERS
#define RT_HIT_OBJECT_TRIANGLE(m_hit) uint(hitObjectGetPrimitiveIndexEXT(m_hit))
#elif defined(RT_SER_NV)
#define RT_HIT_OBJECT_TRIANGLE(m_hit) uint(hitObjectGetPrimitiveIndexEXT(m_hit) + max(hitObjectGetClusterIdNV(m_hit), 0))
#else
#define RT_HIT_OBJECT_TRIANGLE(m_hit) RT_TRIANGLE_UNKNOWN
#endif

// The light the thin caster p_entry lets through at triangle p_primitive. w: 1, or 0 when only its own shader knows.
// One value a material, or (RT_THIN_LIGHT_VERTEX_COLOR) that times the triangle's mean vertex colour, where leaves, petals
// and stalks share a surface: alpha 1 is living tissue, RT_THIN_LIGHT_WORN_ALPHA the material's worn value, 0 its dead one.
// A BaseMaterial3D's albedo texture counts by its mean (RT_THIN_LIGHT_ALBEDO_TEXTURE).
vec4 rt_entry_thin_light(uint p_entry, uint p_primitive) {
	const uint material_index = geometries[p_entry].material_index & RT_MATERIAL_INDEX_MASK;
	const uint code = materials[material_index].thin_light;
	vec3 light = rt_thin_light_decode(code);
	if ((code & RT_THIN_LIGHT_VERTEX_COLOR) != 0u) {
		if (p_primitive == RT_TRIANGLE_UNKNOWN || rt_material_feature(RT_MATERIAL_FEATURE_THIN_LIGHT_COVERED)) {
			return vec4(0.0);
		}
		GeometryData geom = geometries[p_entry];
		rt_resolve_streamed(geom, p_primitive);
		uint i0, i1, i2;
		get_triangle_indices_ex(geom, p_primitive, i0, i1, i2);
		const vec4 color = fetch_color(geom, i0, i1, i2, vec3(1.0 / 3.0));
		light *= color.rgb;
		const uint worn_code = materials[material_index].thin_light_worn;
		if (color.a < 0.998 && (worn_code & RT_THIN_LIGHT_BASE_MATERIAL) == 0u) {
			const vec3 worn = rt_thin_light_decode(worn_code);
			light = color.a >= RT_THIN_LIGHT_WORN_ALPHA
					? mix(worn, light, (color.a - RT_THIN_LIGHT_WORN_ALPHA) / (1.0 - RT_THIN_LIGHT_WORN_ALPHA))
					: mix(rt_thin_light_decode(materials[material_index].thin_light_dead), worn, color.a / RT_THIN_LIGHT_WORN_ALPHA);
		}
	}
	if ((materials[material_index].thin_light_dead & RT_THIN_LIGHT_ALBEDO_TEXTURE) != 0u) {
		light *= textureLod(sampler2D(bindless_textures[nonuniformEXT(rt_texture_index(materials[material_index].albedo_texture))], SAMPLER_LINEAR_WITH_MIPMAPS_REPEAT), vec2(0.5), 15.0).rgb;
	}
	return vec4(light, float(code >> 31u));
}

vec3 lights_trace_thin_walk(vec3 p_origin, vec3 p_direction, float p_max_dist, uint p_shadow_mask, inout uint r_rng) {
	const bool to_sky = (p_shadow_mask & RT_SHADOW_REQ_SKY) != 0u;
	const bool walks = !to_sky && rt_material_feature(RT_MATERIAL_FEATURE_THIN_LIGHT_BY_MATERIAL);
	const bool thin_filters = !to_sky && !walks && rt_thin_shadow_filters(p_origin, p_direction, r_rng); // A single ray's draw.
#ifdef RT_LEAF_COUNT
	if (!to_sky) {
#ifdef RT_LIGHTS_TRACE_SHADOWS_ONLY
		rt_leaf_count(RT_LEAF_COUNT_RAYGEN_RAYS);
#else
		rt_leaf_count(RT_LEAF_COUNT_RAYS);
#endif
	}
#endif
#if defined(RT_THIN_WALK_INLINE) && defined(RT_INLINE_SHADOWS_ONLY)
	const bool traces = false; // Debug (BERLENGA_RT_INLINE_SHADOWS_ONLY): a ray only the pipeline could answer is dark.
#elif defined(RT_THIN_WALK_INLINE)
	const bool traces = !RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_SHADOW_FALLBACK); // Some ray may need a pipeline shader.
#else
	const bool traces = true;
#endif
	PathPayloadKept saved_payload;
	if (traces) {
		saved_payload = rt_payload_keep(payload);
	}
	const uvec3 o = floatBitsToUint(p_origin);
	const uvec3 d = floatBitsToUint(p_direction);
	// The draws hash the ray, as rt_thin_shadow_filters(): the other random numbers do not move.
	uint draw = pcg_hash(o.x ^ pcg_hash(o.y ^ pcg_hash(o.z ^ pcg_hash(d.x ^ pcg_hash(d.y ^ pcg_hash(d.z ^ pcg_hash(r_rng ^ 0x6c656166u)))))));
	// Smaller after a bounce, where the light reaches the pixel through less (rt_thin_shadow_vertex_share()).
	const float share = rt_thin_shadow_choice != 0u ? rt_thin_shadow_choice_share : get_rt_param(RT_PARAM_THIN_SHADOW_SHARE);
	uint mode = walks ? RT_THIN_WALK_FIRST : RT_THIN_WALK_SINGLE;
	float t_min = 0.001;
	float alive = 1.0; // The chance that the ray got this far.
	float worth = 1.0; // What a ray that goes on carries: the light over the chance, kept from leaf to leaf.
	vec3 light = vec3(1.0); // What the leaves walked past let through.
	vec3 result = vec3(0.0);
	[[dont_unroll]] for (uint leg = 0u; leg < RT_THIN_WALK_LEGS; leg++) {
		uint ray_flags = to_sky ? 0u : rt_shadow_omm_flags();
		if (mode == RT_THIN_WALK_FIRST) {
			ray_flags |= gl_RayFlagsTerminateOnFirstHitEXT | RT_SHADOW_OPACITY_RAY_FLAGS;
		} else if (mode == RT_THIN_WALK_NEAREST) {
			ray_flags |= gl_RayFlagsCullNoOpaqueEXT;
		} else if (mode == RT_THIN_WALK_REST) {
			ray_flags |= gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsCullOpaqueEXT;
		} else if (mode == RT_THIN_WALK_SHADERS) {
			ray_flags |= gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsNoOpaqueEXT;
		} else {
			// No closest hit: a blocked ray never meets the miss shader, and its light stays 0.
			ray_flags |= gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsSkipClosestHitShaderEXT |
					(to_sky ? RT_SKY_VISIBILITY_RAY_FLAGS : (thin_filters ? gl_RayFlagsNoOpaqueEXT : RT_SHADOW_OPACITY_RAY_FLAGS));
		}
		const uint share_code = mode == RT_THIN_WALK_SINGLE ? rt_thin_shadow_share_code(thin_filters) : (mode == RT_THIN_WALK_SHADERS ? rt_thin_shadow_code(alive) : 0u);
		uint entry = RT_SHADOW_HIT_NONE;
		uint primitive = 0u;
		float hit_t = 0.0;
		vec3 found = vec3(0.0); // The light past everything on this trace's way.
		bool passed = false; // It went through a thin caster.
		bool stopped = false;
		bool answered = false;
#ifdef RT_THIN_WALK_INLINE
		RTShadowQuery query;
		answered = rt_inline_shadow_query(p_origin, p_direction, t_min, p_max_dist - 0.001, p_shadow_mask & 0xFFu, ray_flags & ~gl_RayFlagsSkipClosestHitShaderEXT, share_code, to_sky, query);
		if (answered) {
			entry = query.entry;
			primitive = query.primitive;
			hit_t = query.hit_t;
			found = query.transmittance;
			passed = query.thin_passed;
			stopped = entry != RT_SHADOW_HIT_NONE;
		}
#endif
		if (!answered && traces) {
			PathState shadow_ps;
			shadow_ps.bsdf_pdf = 0.0;
			shadow_ps.radiance = vec3(0.0);
			shadow_ps.throughput = vec3(1.0);
			shadow_ps.packed_bounces_flags = to_sky ? set_shadow_ray(0u) | SKY_SHADOW_FLAG : set_shadow_ray(rt_shadow_input_flags);
			shadow_ps.rng_state = r_rng;
			shadow_ps.hit_t = rt_thin_shadow_share_decode(share_code); // rt_thin_share_passed()
			shadow_ps.offset_normal = vec3(0.0, 0.0, 1.0);
			shadow_ps.next_ray_dir = vec3(0.0, 0.0, 1.0);
			path_pack(payload, shadow_ps);

#ifdef USE_SER
			hitObjectEXT hitObject;
			hitObjectTraceRayEXT(hitObject, tlas, gl_RayFlagsSkipClosestHitShaderEXT | ray_flags,
					p_shadow_mask & 0xFFu, rt_sbt_ray_type(shadow_ps.packed_bounces_flags), RT_SBT_STRIDE, 0,
					p_origin, t_min, p_direction, p_max_dist - 0.001, 0);
			stopped = hitObjectIsHitEXT(hitObject);
			if (stopped) {
				entry = hitObjectGetInstanceCustomIndexEXT(hitObject) + hitObjectGetGeometryIndexEXT(hitObject);
				primitive = RT_HIT_OBJECT_TRIANGLE(hitObject);
				hit_t = hitObjectGetRayTMaxEXT(hitObject);
			}
			shadow_ps = path_unpack(payload);
#else
			// The closest hit reports the entry and its triangle; the miss shader moves the light let through into the radiance.
			payload.oct_offset_nrm = RT_SHADOW_HIT_NONE;
			traceRayEXT(tlas, ray_flags,
					p_shadow_mask & 0xFFu, rt_sbt_ray_type(shadow_ps.packed_bounces_flags), RT_SBT_STRIDE, 0,
					p_origin, t_min, p_direction, p_max_dist - 0.001, 0);
			entry = payload.oct_offset_nrm;
			primitive = payload.oct_next_dir;
			hit_t = payload.hit_t;
			stopped = mode != RT_THIN_WALK_SINGLE && entry != RT_SHADOW_HIT_NONE;
			shadow_ps = path_unpack(payload);
			shadow_ps.throughput = shadow_ps.radiance;
#endif
			if (leg == 0u) {
				r_rng = shadow_ps.rng_state;
			}
			found = shadow_ps.throughput;
			passed = (shadow_ps.packed_bounces_flags & SHADOW_THIN_PASSED_FLAG) != 0u;
		}
		if (!stopped) {
			if (mode == RT_THIN_WALK_NEAREST) {
				mode = RT_THIN_WALK_REST;
				t_min = 0.001;
				continue;
			}
			if (mode == RT_THIN_WALK_SINGLE) {
				result = found * rt_thin_shadow_weight(thin_filters, passed);
			} else {
				result = found * (mode == RT_THIN_WALK_REST ? light / alive : vec3(mode == RT_THIN_WALK_SHADERS && passed ? 1.0 / alive : 1.0));
			}
			break;
		}
		if (mode >= RT_THIN_WALK_REST || rt_shadow_clear_only || !rt_is_thin_caster(rt_entry_material_flags(entry))) {
			break;
		}
		const vec4 through = rt_entry_thin_light(entry, primitive);
#ifdef RT_LEAF_COUNT
		if (leg == 0u) {
			rt_leaf_count(RT_LEAF_COUNT_THIN_RAYS);
		}
		if (through.w >= 0.5) {
			rt_leaf_count(RT_LEAF_COUNT_BY_MATERIAL);
		}
#endif
		float chance;
		if (through.w < 0.5) {
			chance = share;
			mode = RT_THIN_WALK_SHADERS;
			t_min = 0.001;
		} else if (mode == RT_THIN_WALK_FIRST) {
			// Not the nearest leaf, maybe, just the first one found: only the chance to go on comes from it.
			const float passes = max(through.r, max(through.g, through.b));
			chance = max(passes, share);
			worth = passes / chance;
			if (!(worth > 0.0)) {
				break;
			}
			mode = RT_THIN_WALK_NEAREST;
		} else {
			light *= through.rgb;
			chance = max(light.r, max(light.g, light.b)) / (alive * worth);
			t_min = uintBitsToFloat(floatBitsToUint(hit_t) + 1u); // Past this leaf: the next float.
		}
		if (chance < 1.0) {
			draw = pcg_hash(draw);
			if (float(draw >> 8u) * (1.0 / 16777216.0) >= chance) {
				break;
			}
			alive *= chance;
		}
	}
	if (traces) {
		rt_payload_restore(payload, saved_payload);
	}
	return result;
}
#endif

// Returns colored light transmittance, traced through the pipeline.
// Uses SkipClosestHitShader so only any_hit (alpha test) and miss are invoked.
// TerminateOnFirstHit exits on the first opaque or stochastic alpha blocker.
// p_shadow_mask is the light's 8-bit shadow-caster group mask.
vec3 lights_trace_shadow_ray_pipeline(vec3 origin, vec3 direction, float max_dist, uint p_shadow_mask, inout uint rng_state) {
#if defined(RT_STAGE_SHADE)
	// A compute shade kernel (rendering/pathtracing/path_core 2) traces nothing: its shadow queue waits for the resume
	// pass (raygen), which traces it here with the same rays. Never reached: the hit only queues (RT_SHADOW_DEFER_NEE).
	return vec3(0.0);
#else
	return lights_trace_thin_walk(origin, direction, max_dist, p_shadow_mask, rng_state);
#endif
}

// Returns colored light transmittance. With rendering/pathtracing/inline_shadow_rays, a ray query answers in
// the calling shader, exactly as the pipeline's any-hit would (raytracing_shadow_inline_inc.glsl); a ray that
// meets a custom shader's hit group or a procedural primitive is traced through the pipeline instead.
vec3 lights_trace_shadow_ray(vec3 origin, vec3 direction, float max_dist, uint p_shadow_mask, inout uint rng_state) {
	return lights_trace_shadow_ray_pipeline(origin, direction, max_dist, p_shadow_mask, rng_state);
}

// Shadow transmittance from origin towards the light, blended towards 1 by the light's shadow opacity.
// Skips the trace when the path tracer draws no shadow for this light. p_receiver_shadow_mask filters the light's caster groups.
// The shaded point's shadow ray origins on its two sides (rt_set_shadow_origins()). A light
// behind the surface (back lighting, wrap, toon) is traced from the back side: from the front,
// its shadow ray would start by hitting the surface itself.
vec3 rt_shadow_front_origin = vec3(0.0);
vec3 rt_shadow_back_origin = vec3(0.0);
vec3 rt_shadow_side_normal = vec3(0.0);
// xyz: the flat normal of the point's triangle, on the shaded side, times the triangle's size (rt_shadow_side_normal is
// the interpolated one). w: how steeply its corners rise over each other's tangent planes (radians, about): how hollow
// the surface is over the triangle. 0 where it is flat or bows out (rt_terminator_shadow_point()).
vec4 rt_shadow_flat = vec4(0.0);

void rt_set_shadow_origins(vec3 p_front, vec3 p_back, vec3 p_geometry_normal) {
	rt_shadow_front_origin = p_front;
	rt_shadow_back_origin = p_back;
	rt_shadow_side_normal = p_geometry_normal;
	rt_shadow_flat = vec4(0.0);
}

// p_origin, or the back origin for a light behind the shaded point (p_origin its front origin).
// Between the two is the terminator's band: the smooth surface faces the light, but the flat triangle standing for it, or
// the next one, already turns away and shades what it should not. Where the surface bows out, the vertex tangent planes'
// lift (Hanika 2021) clears them. In a hollow (a crater's wall, a gully) it is 0: whole triangles, or a dark sliver along
// the edge where the surface turns, go black. There a neighbour rises over this triangle by about the hollow's angle,
// so where the light stands lower than that the ray starts higher by the slope it lacks over half the triangle (Cycles
// ramps its geometry offset in the same way as the light nears the triangle's plane).
vec3 rt_shadow_origin(vec3 p_origin, vec3 p_direction) {
	if (p_origin != rt_shadow_front_origin) {
		return p_origin;
	}
	if (dot(p_direction, rt_shadow_side_normal) < 0.0) {
		return rt_shadow_back_origin;
	}
	float size = length(rt_shadow_flat.xyz);
	float lack = rt_shadow_flat.w * size - dot(p_direction, rt_shadow_flat.xyz);
	if (rt_shadow_flat.w > 0.0 && lack > 0.0) {
		return p_origin + rt_shadow_flat.xyz * min(0.5 * lack / size, 0.25);
	}
	return p_origin;
}

// p_clear: known to meet no surface, so only gas is left to dim it.
vec3 lights_shadow_transmittance(RTLightData light, vec3 origin, vec3 direction, float max_dist, uint p_receiver_shadow_mask, bool p_clear, inout uint rng_state) {
	if (light.shadow_opacity <= 0.001) {
		return vec3(1.0);
	}
	origin = rt_shadow_origin(origin, direction);
	vec3 traced = vec3(1.0);
	if (!p_clear) {
		traced = lights_trace_shadow_ray(origin, direction, max_dist, (light.light_masks >> 24u) & p_receiver_shadow_mask, rng_state);
	}
	if (max(traced.r, max(traced.g, traced.b)) > 0.0) {
		// Simulated gas between the point and the light (ratio tracking).
		traced *= rt_volume_transmittance(origin, direction, max_dist, rng_state);
	}
	return mix(vec3(1.0), traced, light.shadow_opacity);
}

vec3 lights_shadow_transmittance(RTLightData light, vec3 origin, vec3 direction, float max_dist, uint p_receiver_shadow_mask, inout uint rng_state) {
	return lights_shadow_transmittance(light, origin, direction, max_dist, p_receiver_shadow_mask, false, rng_state);
}

#ifdef RT_SHADOW_DEFER_NEE
// One shadow-ray site in the closest hit (rendering/pathtracing/shadow_single_site). The light samples
// (directional, positional, emissive) each inline their own copy of the shadow query once the compiler inlines
// them: the ray query loop, the candidates' alpha tests, the shadow callable and the pipeline fallback, so
// every copy adds code and registers kept across the callable. Instead each sample queues its ray with its
// unshadowed contribution, and rt_shadow_resolve() traces the queue from a single place. Same rays, same
// results; only the order of the random numbers changes.
#define RT_SHADOW_REQ_MAX 3u
#define RT_VISIBLE_PENDING -2.0
struct RTShadowRequest {
	vec3 origin;
	float max_dist;
	vec3 direction;
	uint mask;
	vec3 weight; // Contribution if fully lit (vscale, caustics and 1 / pdf included).
	float opacity; // The light's shadow opacity; < 0: a bare visibility ray (no opacity, no gas).
	vec3 vscale; // What the visibility test multiplies the transmittance by (projector, relief).
	uint region; // Visibility memory cell (lights_vis_record), with vis_slot != 0xFFFFFFFF.
	uint vis_slot;
};
RTShadowRequest rt_shadow_req[RT_SHADOW_REQ_MAX];
uint rt_shadow_req_count = 0u;

void rt_shadow_push(vec3 p_origin, vec3 p_direction, float p_max_dist, uint p_mask, float p_opacity, vec3 p_weight, vec3 p_vscale) {
	if (rt_shadow_req_count >= RT_SHADOW_REQ_MAX) {
		return;
	}
	RTShadowRequest r;
	r.origin = p_origin;
	r.max_dist = p_max_dist;
	r.direction = p_direction;
	r.mask = p_mask;
	r.weight = p_weight;
	r.opacity = p_opacity;
	r.vscale = p_vscale;
	r.region = 0u;
	r.vis_slot = 0xFFFFFFFFu;
	rt_shadow_req[rt_shadow_req_count] = r;
	rt_shadow_req_count++;
}

// After a light evaluation that queued its ray (p_visible == RT_VISIBLE_PENDING): scales its weight (1 / pdf) and
// names the visibility memory cell its result goes to. True when queued: the caller adds nothing now.
bool rt_shadow_deferred(float p_visible, float p_scale, uint p_region, uint p_slot) {
	if (p_visible != RT_VISIBLE_PENDING || rt_shadow_req_count == 0u) {
		return false;
	}
	uint k = rt_shadow_req_count - 1u;
	rt_shadow_req[k].weight *= p_scale;
	rt_shadow_req[k].region = p_region;
	rt_shadow_req[k].vis_slot = p_slot;
	return true;
}

// The sky's visibility ray as the queue's first request: traced from the same place as the lights' rays. Pixels that run
// together wait for each other at each place that traces, so with the sky's ray at its own (rt_sky_visibility()) a group
// that holds both choices, as nearly every one does, still runs both traces and one ray less saves nothing.
// NVIDIA's RTX Mega Geometry forest demo draws sun and sky as one direction for one ray query.
// Constant index only: a dynamic one costs registers.
void rt_shadow_queue_sky(vec3 p_light, vec3 p_origin, vec3 p_direction) {
	rt_shadow_req[0].origin = p_origin;
	rt_shadow_req[0].max_dist = 10000.0;
	rt_shadow_req[0].direction = p_direction;
	rt_shadow_req[0].mask = RT_SKY_VISIBILITY_MASK | RT_SHADOW_REQ_SKY;
	rt_shadow_req[0].weight = p_light;
	rt_shadow_req[0].opacity = 1.0;
	rt_shadow_req[0].vscale = vec3(1.0);
	rt_shadow_req[0].vis_slot = 0xFFFFFFFFu;
	rt_shadow_req_count = max(rt_shadow_req_count, 1u);
}

// rendering/pathtracing/bounce_light_selection: past the first diffuse bounce a shaded point traces one light ray, not
// one for the lights and one for the sky. The lights' queued sample (the hit's first request, rt_shadow_req[0]) and
// the sky's sample (its unshadowed light p_sky) are two terms of one sum; one is kept with a probability proportional
// to its unshadowed light (Rec. 709 luminance) and divided by it, and the other's ray is never traced. The expectation
// is unchanged (each term keeps its own weight, so the sky's multiple importance weight against the bounce ray
// stands); only the noise of the bounce's light changes. As one-sample selection between strategies (Veach 1997,
// 9.2.4) by resampled importance (Talbot et al. 2005), and as Capcom's RE Engine path tracer (GDC 2026), which traces
// two or three shadow rays at the camera's hit and one at every later bounce. Returns the factor for the sky's sample:
// 0 when the lights' was kept (its weight is divided here) or the sky's took its place in the queue; in a shade kernel,
// whose sky ray waits elsewhere, 1 / its probability, and the lights' request is marked dropped (max_dist -1), which
// rt_shadow_resolve() skips. Constant indices only: a dynamic one costs registers.
float rt_shadow_select_sky(vec3 p_sky, vec3 p_origin, vec3 p_direction, inout uint rng_state) {
	const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
	float wl = max(dot(rt_shadow_req[0].weight, luma), 0.0);
	float ws = max(dot(p_sky, luma), 0.0);
	if (!(wl + ws > 0.0)) {
		return 1.0;
	}
	float p_l = wl / (wl + ws);
	if (rand(rng_state) < p_l) {
		rt_shadow_req[0].weight /= p_l;
		return 0.0;
	}
#ifdef RT_STAGE_SHADE
	rt_shadow_req[0].max_dist = -1.0;
	return 1.0 / (1.0 - p_l);
#else
	rt_shadow_queue_sky(p_sky / (1.0 - p_l), p_origin, p_direction); // in the lights' place
	return 0.0;
#endif
}
#endif

// ============================================================================
// Next Event Estimation (NEE) - Direct Light Sampling
// ============================================================================

// gather_lights() packs every directional light before the positional ones.
uint lights_directional_count(uint light_count) {
	if (RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_LOCAL_LIGHTS)) {
		return light_count;
	}
	uint count = 0u;
	while (count < light_count && lights_get_type(count) == RT_LIGHT_TYPE_DIRECTIONAL) {
		count++;
	}
	return count;
}

// Mini-batch reservoir selection over rt_light_buffer[first, first + count): draws k
// candidates and keeps one valid light uniformly. Returns false if none is valid.
bool lights_select(vec3 hit_pos, uint first, uint count, uint instance_layers, inout uint rng_state,
		out uint r_idx, out float r_select_pdf) {
	r_idx = first;
	r_select_pdf = 1.0;
	if (count == 0u) {
		return false;
	}

	const uint k = min(uint(RT_LIGHT_RESERVOIR_SIZE), count);
	uint valid_found = 0u;

	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < k; i++) {
		uint idx = first + min(uint(rand(rng_state) * float(count)), count - 1u);
		RTLightData test_light = lights_get(idx);

		// light_cull_mask: the light only affects intersecting layers.
		bool is_valid = (test_light.light_masks & instance_layers & 0xFFFFFu) != 0u;

		// Range check for positional lights.
		bool is_positional = (test_light.type == RT_LIGHT_TYPE_OMNI || test_light.type == RT_LIGHT_TYPE_SPOT);
		if (is_valid && is_positional) {
			vec3 to_l = test_light.position - hit_pos;
			float d2 = dot(to_l, to_l);
			is_valid = (test_light.max_range_squared == 0.0 || d2 <= test_light.max_range_squared);
		}

		if (is_valid) {
			valid_found++;
			if (rand(rng_state) < 1.0 / float(valid_found)) {
				r_idx = idx;
			}
		}
	}

	if (valid_found == 0u) {
		return false;
	}

	// Estimate valid count from sample ratio, PDF = 1/validCount.
	float valid_count_estimate = float(count) * (float(valid_found) / float(k));
	r_select_pdf = 1.0 / max(valid_count_estimate, 1.0);
	return true;
}

// A positional light's unshadowed contribution at a point, roughly (luminance,
// distance and cone falloff, cosine): the target the selection resamples by. Never 0
// where the light can add anything: sphere lights get the slack of their size on the
// cosine and the cone, as a sampled direction may stray that far.
float lights_target(RTLightData light, vec3 p, vec3 N, bool is_indirect_bounce, uint instance_layers) {
	if ((light.light_masks & instance_layers & 0xFFFFFu) == 0u) {
		return 0.0;
	}
	// abs: a negative light takes light away, and is picked by how much.
	float lum = dot(abs(light.emission), vec3(0.2126, 0.7152, 0.0722));
	if (is_indirect_bounce) {
		lum *= max(light.indirect_energy, 0.0);
	}
	if (lum <= 0.0) {
		return 0.0;
	}
	vec3 to_l = light.position - p;
	float d2 = dot(to_l, to_l);
	if (light.max_range_squared != 0.0 && d2 > light.max_range_squared) {
		return 0.0;
	}
	float d = sqrt(d2);
	vec3 dir = to_l / max(d, 1e-4);
	float slack = light.radius > 0.01 ? min(2.0 * light.radius / max(d, 1e-4), 1.0) : 0.0;
	// Backlit and transmissive materials are lit from behind too.
	float cos_n = clamp(abs(dot(N, dir)) + slack, 0.0, 1.0);
	LightSample ls;
	ls.distance_sq = d2;
	float atten = lights_get_attenuation(ls, light.inv_max_range, light.attenuation);
	if (light.type == RT_LIGHT_TYPE_SPOT) {
		float one_minus_scos = 1.0 + dot(dir, lights_rotate(light.orientation, vec3(0.0, 0.0, -1.0)));
		if (one_minus_scos >= light.one_minus_cos_spot + slack) {
			return 0.0;
		}
		float spot_rim = clamp(one_minus_scos / max(light.one_minus_cos_spot, 1e-4), 1e-4, 1.0);
		float spot = 1.0 - pow(spot_rim, light.inv_spot_attenuation);
		atten *= max(spot, slack > 0.0 ? 0.02 : 0.0);
	}
	// A floor so a light at its range's edge still gets picked now and then.
	return lum * max(atten, 1e-6) * max(cos_n, 0.05);
}

// Picks a positional light by resampled importance sampling (Talbot, Cline & Egbert,
// "Importance Resampling for Global Illumination", EGSR 2005; the candidate step of
// ReSTIR DI, Bitterli et al. 2020): candidates drawn uniformly from the lights that can
// reach this point (the light grid's lists), each weighted by its unshadowed
// contribution over its source pdf, one kept in proportion. r_select_pdf is the
// estimator's p_hat(y) / mean(w), so contribution / r_select_pdf stays unbiased. With
// no more lights than candidates, each is taken once, with less noise still. The
// weight also carries what the visibility memory knows of each light from p_region.
bool lights_select_positional(vec3 hit_pos, vec3 N, bool is_indirect_bounce, uint instance_layers, uint p_region, inout uint rng_state,
		out uint r_idx, out float r_select_pdf) {
	r_idx = 0u;
	r_select_pdf = 1.0;
	uint g_start, g_count, c_start, c_count;
	lights_grid_lists(hit_pos, g_start, g_count, c_start, c_count);
	uint n = g_count + c_count;
	if (n == 0u) {
		return false;
	}
	const bool enumerate = n <= uint(RT_LIGHT_RESERVOIR_SIZE);
	const uint m = enumerate ? n : uint(RT_LIGHT_RESERVOIR_SIZE);

	// The region's visible-light list, when there is one: half the candidates come from
	// it. Each candidate is weighted by the balance heuristic over both sources
	// (Veach & Guibas 1995; multi-strategy RIS, Talbot et al. 2005), so a light found
	// either way counts once.
	uint list[RT_LIGHT_VIS_LIST_SIZE];
	uint list_count = 0u;
	if (!enumerate) {
		uint base = lights_vis_list_slot(p_region, false);
		if (base != ~0u) {
			for (uint e = 0u; e < RT_LIGHT_VIS_LIST_SIZE; e++) {
				uint v = rt_light_vis.data[base + 1u + e];
				if ((v & 0xFFFFu) != 0u && lights_vis_age(v, uint(get_rt_param(RT_PARAM_FRAME_INDEX)) & 0xFFu) < RT_LIGHT_VIS_STALE) {
					list[list_count++] = (v & 0xFFFFu) - 1u;
				}
			}
		}
	}
	const uint m_list = list_count > 0u ? m / 2u : 0u;
	const uint m_grid = m - m_list;

	float w_sum = 0.0;
	float selected_p_hat = 0.0;
	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < m; i++) {
		uint idx;
		if (i < m_list) {
			idx = list[min(uint(rand(rng_state) * float(list_count)), list_count - 1u)];
		} else {
			uint j = enumerate ? i : min(uint(rand(rng_state) * float(n)), n - 1u);
			idx = lights_grid_light(j, g_start, g_count, c_start);
		}
		float p_hat = lights_target(lights_get(idx), hit_pos, N, is_indirect_bounce, instance_layers);
		if (p_hat <= 0.0) {
			continue;
		}
		p_hat *= lights_vis_weight(p_region, idx);
		float w;
		if (enumerate) {
			w = p_hat;
		} else {
			// Sum over sources of candidates drawn times the source's pdf. A listed light is
			// assumed to be in the grid's lists here: one it isn't in can't light the point.
			float in_list = 0.0;
			for (uint e = 0u; e < list_count; e++) {
				in_list += list[e] == idx ? 1.0 : 0.0;
			}
			float denom = float(m_grid) / float(n) + (list_count > 0u ? float(m_list) * in_list / float(list_count) : 0.0);
			w = p_hat / denom;
		}
		w_sum += w;
		if (rand(rng_state) * w_sum < w) {
			r_idx = idx;
			selected_p_hat = p_hat;
		}
	}
	if (w_sum <= 0.0 || selected_p_hat <= 0.0) {
		return false;
	}
	r_select_pdf = selected_p_hat / w_sum;
	return true;
}

// ============================================================================
// Light reuse across pixels and frames: ReSTIR DI (Bitterli et al. 2020), as RTXDI
// (Wyman and Panteleev 2021), with generalized RIS weights (Lin et al. 2022). See
// docs/ideas/light-reuse.md.
//
// At a camera ray's first hit, the positional light chosen is kept per pixel as a
// reservoir: the light, its contribution weight W and its confidence M, with the surface
// it was chosen for. The next frame the pixel resamples its fresh choice together with its
// own reservoir (found through the motion vector) and two neighbours', each weighted by the
// balance heuristic over the surfaces' targets, so a light one pixel found lights the
// pixels around it. Visibility is not folded in: the image stays unbiased.
//
// Binding 51: header (flags, last frame's light count, width, height), the light remap
// (last frame's index -> this frame's + 1, 0 when gone), then two frames of reservoirs of
// RT_LIGHT_REUSE_STRIDE uints: light + 1 (bits 0-15) and M (16-23), W, position (relative
// to the anchor), packed normal.
// ============================================================================

#define RT_LIGHT_REUSE_BINDING 51
layout(set = 0, binding = RT_LIGHT_REUSE_BINDING, std430) restrict buffer LightReuseBuffer {
	uint data[];
}
rt_light_reuse;

#define RT_LIGHT_REUSE_REMAP 4096u // must match RT_LIGHTS_MAX (render_raytracing.h)
#define RT_LIGHT_REUSE_HEADER (4u + RT_LIGHT_REUSE_REMAP)
#define RT_LIGHT_REUSE_STRIDE 6u
#define RT_LIGHT_REUSE_M_CAP 20u // frames of history (RTXDI's default)
#define RT_LIGHT_REUSE_NEIGHBOURS 2u
#define RT_LIGHT_REUSE_RADIUS 16.0 // pixels
#define RT_LIGHT_REUSE_NORMAL 0.9 // cosine a neighbour's normal must reach
#define RT_LIGHT_REUSE_PLANE 0.05 // distance off this surface's plane, over the distance to the camera

// Set by the closest hit before shading a camera ray's first hit (raytracing_closest_hit_common_inc.glsl).
bool light_reuse_here = false;
bool light_reuse_first_sample = false;
vec3 light_reuse_prev_pos = vec3(0.0); // where the surface was last frame
vec2 light_reuse_motion = vec2(0.0); // its motion vector (rt_motion_vector)
vec3 light_reuse_eye = vec3(0.0); // the camera ray's origin

struct LightReservoir {
	uint light; // ~0u: none
	float W;
	uint M;
	vec3 pos;
	vec3 N;
};

bool light_reuse_enabled() {
	// Specialization constant first: with the setting off the whole reuse folds away.
	if ((RT_FLAGS & RT_FLAG_LIGHT_REUSE_ENABLED) == 0u || get_rt_param(RT_PARAM_LIGHT_REUSE) < 0.5) {
		return false;
	}
	// Laid out on the reuse grid (rt_reuse_grid(), the allocation's size), this frame's render size inside it.
	const uvec2 grid = rt_reuse_grid();
	return rt_light_reuse.data[2] == grid.x && rt_light_reuse.data[3] == grid.y && all(lessThanEqual(RT_LAUNCH_SIZE.xy, grid)) &&
			uint(rt_light_reuse.data.length()) >= RT_LIGHT_REUSE_HEADER + 2u * grid.x * grid.y * RT_LIGHT_REUSE_STRIDE;
}

uint light_reuse_state() {
	return uint(get_rt_param(RT_PARAM_LIGHT_REUSE)) - 1u; // bit 0: slot written, bit 1: last frame's valid
}

uint light_reuse_base(uint p_slot, ivec2 p_pixel) {
	const uvec2 grid = rt_reuse_grid();
	return RT_LIGHT_REUSE_HEADER + (p_slot * grid.x * grid.y + rt_reuse_index(p_pixel)) * RT_LIGHT_REUSE_STRIDE;
}

LightReservoir light_reuse_load(uint p_slot, ivec2 p_pixel) {
	uint b = light_reuse_base(p_slot, p_pixel);
	uint head = rt_light_reuse.data[b];
	LightReservoir r;
	r.light = (head & 0xFFFFu) == 0u ? ~0u : (head & 0xFFFFu) - 1u;
	r.M = (head >> 16u) & 0xFFu;
	r.W = uintBitsToFloat(rt_light_reuse.data[b + 1u]);
	r.pos = uintBitsToFloat(uvec3(rt_light_reuse.data[b + 2u], rt_light_reuse.data[b + 3u], rt_light_reuse.data[b + 4u]));
	r.N = oct_to_vec3(unpackUnorm2x16(rt_light_reuse.data[b + 5u]) * 2.0 - 1.0);
	return r;
}

void light_reuse_store(uint p_slot, ivec2 p_pixel, LightReservoir r) {
	uint b = light_reuse_base(p_slot, p_pixel);
	bool has = r.light != ~0u && r.W > 0.0 && !isinf(r.W) && !isnan(r.W);
	rt_light_reuse.data[b] = (has ? r.light + 1u : 0u) | (min(r.M, 255u) << 16u);
	rt_light_reuse.data[b + 1u] = floatBitsToUint(has ? r.W : 0.0);
	rt_light_reuse.data[b + 2u] = floatBitsToUint(r.pos.x);
	rt_light_reuse.data[b + 3u] = floatBitsToUint(r.pos.y);
	rt_light_reuse.data[b + 4u] = floatBitsToUint(r.pos.z);
	rt_light_reuse.data[b + 5u] = packUnorm2x16(vec3_to_oct(r.N));
}

// Last frame's reservoir at p_pixel, if its surface matches this one (seen where it was last
// frame), with its light renumbered for this frame.
bool light_reuse_load_prev(ivec2 p_pixel, vec3 p_pos, vec3 N, float p_eye_dist, out LightReservoir r) {
	if (!rt_prev_inside(p_pixel)) {
		return false;
	}
	r = light_reuse_load(1u - (light_reuse_state() & 1u), p_pixel);
	if (r.M == 0u || dot(r.N, N) < RT_LIGHT_REUSE_NORMAL || abs(dot(N, r.pos - p_pos)) > RT_LIGHT_REUSE_PLANE * p_eye_dist) {
		return false;
	}
	if (r.light != ~0u) {
		uint mapped = r.light < min(rt_light_reuse.data[1], RT_LIGHT_REUSE_REMAP) ? rt_light_reuse.data[4u + r.light] : 0u;
		r.light = mapped == 0u ? ~0u : mapped - 1u;
	}
	return true;
}

// The positional light for a camera ray's first hit, through the reservoirs. r_W: the
// contribution weight (the light's contribution times r_W estimates the group's). False
// when no light is chosen.
bool lights_select_reused(vec3 hit_pos, vec3 N, uint instance_layers, uint p_region, inout uint rng_state,
		out uint r_idx, out float r_W) {
	r_idx = 0u;
	r_W = 0.0;
	uint state = light_reuse_state();
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);

	LightReservoir res[1u + 1u + RT_LIGHT_REUSE_NEIGHBOURS];
	uint count = 0u;

	// This frame's candidates.
	uint fresh_idx;
	float fresh_pdf;
	res[0].light = lights_select_positional(hit_pos, N, false, instance_layers, p_region, rng_state, fresh_idx, fresh_pdf) ? fresh_idx : ~0u;
	res[0].W = res[0].light != ~0u ? 1.0 / max(fresh_pdf, 1e-20) : 0.0;
	res[0].M = 1u;
	res[0].pos = hit_pos;
	res[0].N = N;
	count = 1u;

	// Last frame's: this surface's own reservoir, then neighbours'.
	if ((state & 2u) != 0u) {
		float eye_dist = max(distance(light_reuse_eye, hit_pos), 0.01);
		vec2 prev_px = rt_prev_pixel(pixel, light_reuse_motion);
		LightReservoir r;
		if (light_reuse_load_prev(ivec2(floor(prev_px)), light_reuse_prev_pos, N, eye_dist, r)) {
			r.M = min(r.M, RT_LIGHT_REUSE_M_CAP);
			res[count++] = r;
		}
		SHADER_LOOP_DONT_UNROLL for (uint k = 0u; k < RT_LIGHT_REUSE_NEIGHBOURS; k++) {
			vec2 u = rand2(rng_state);
			float rad = RT_LIGHT_REUSE_RADIUS * sqrt(u.x);
			vec2 off = rad * vec2(cos(6.2831853 * u.y), sin(6.2831853 * u.y));
			if (dot(off, off) < 1.0) {
				continue;
			}
			if (light_reuse_load_prev(ivec2(floor(prev_px + off)), light_reuse_prev_pos, N, eye_dist, r)) {
				r.M = min(r.M, RT_LIGHT_REUSE_M_CAP);
				res[count++] = r;
			}
		}
	}

	// Resample: each reservoir's light weighted by its target here, times its W, times the
	// balance heuristic over the surfaces' unshadowed targets (generalized RIS).
	float w_sum = 0.0;
	float chosen_p_hat = 0.0;
	uint chosen = ~0u;
	uint m_sum = 0u;
	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < count; i++) {
		m_sum += res[i].M;
		if (res[i].light == ~0u || res[i].W <= 0.0) {
			continue;
		}
		RTLightData light = lights_get(res[i].light);
		float t_here = lights_target(light, hit_pos, N, false, instance_layers);
		if (t_here <= 0.0) {
			continue;
		}
		float p_hat = t_here * lights_vis_weight(p_region, res[i].light);
		float own = 0.0;
		float total = 0.0;
		SHADER_LOOP_DONT_UNROLL for (uint j = 0u; j < count; j++) {
			float t = j == 0u ? t_here : lights_target(light, res[j].pos, res[j].N, false, instance_layers);
			total += float(res[j].M) * t;
			if (j == i) {
				own = float(res[j].M) * t;
			}
		}
		float w = total > 0.0 ? own / total * p_hat * res[i].W : 0.0;
		w_sum += w;
		if (rand(rng_state) * w_sum < w) {
			chosen = res[i].light;
			chosen_p_hat = p_hat;
		}
	}

	LightReservoir out_r;
	out_r.light = chosen;
	out_r.W = chosen != ~0u ? w_sum / chosen_p_hat : 0.0;
	out_r.M = min(m_sum, RT_LIGHT_REUSE_M_CAP);
	out_r.pos = hit_pos;
	out_r.N = N;

	uint slot = state & 1u;
	if (!light_reuse_first_sample) {
		// Later samples of the pixel merge into what the earlier ones stored (same surface).
		LightReservoir prev = light_reuse_load(slot, pixel);
		float w_a = out_r.light != ~0u ? chosen_p_hat * out_r.W * float(out_r.M) : 0.0;
		float p_b = 0.0;
		if (prev.light != ~0u && prev.W > 0.0) {
			p_b = lights_target(lights_get(prev.light), hit_pos, N, false, instance_layers) * lights_vis_weight(p_region, prev.light);
		}
		float w_b = p_b * prev.W * float(prev.M);
		LightReservoir merged = out_r;
		merged.M = min(out_r.M + prev.M, RT_LIGHT_REUSE_M_CAP);
		if (w_a + w_b > 0.0 && float(out_r.M + prev.M) > 0.0) {
			bool take_b = rand(rng_state) * (w_a + w_b) < w_b;
			merged.light = take_b ? prev.light : out_r.light;
			merged.W = (w_a + w_b) / ((take_b ? p_b : chosen_p_hat) * float(out_r.M + prev.M));
		}
		light_reuse_store(slot, pixel, merged);
	} else {
		light_reuse_store(slot, pixel, out_r);
	}

	if (chosen == ~0u || w_sum <= 0.0) {
		return false;
	}
	r_idx = chosen;
	r_W = out_r.W;
	return true;
}

// Where a camera ray's first hit samples the directional group instead, its reservoir is
// carried over from last frame so the history survives.
void lights_reuse_carry(vec3 hit_pos, vec3 N) {
	if (!light_reuse_first_sample) {
		return;
	}
	uint state = light_reuse_state();
	ivec2 pixel = ivec2(RT_LAUNCH_ID.xy);
	LightReservoir r;
	r.light = ~0u;
	r.W = 0.0;
	r.M = 0u;
	if ((state & 2u) != 0u) {
		float eye_dist = max(distance(light_reuse_eye, hit_pos), 0.01);
		vec2 prev_px = rt_prev_pixel(pixel, light_reuse_motion);
		if (!light_reuse_load_prev(ivec2(floor(prev_px)), light_reuse_prev_pos, N, eye_dist, r)) {
			r.light = ~0u;
			r.W = 0.0;
			r.M = 0u;
		}
	}
	r.pos = hit_pos;
	r.N = N;
	light_reuse_store(state & 1u, pixel, r);
}

// ReSTIR PT (raytracing_restir_pt_inc.glsl, step 2 slice 4b): while rt_pt_capture is set (the camera hit, reuse on),
// the positional light sample of lights_evaluate_direct_lighting_per_group() is kept here for the reservoirs: the
// light + 1 (0: none), its selection density, its cone sample's random numbers, the shadow ray's transmittance (-1:
// none traced) and what it added. Every store sits behind the indirect_reuse specialization constant.
bool rt_pt_capture = false;
uint rt_pt_cap_light = 0u;
float rt_pt_cap_pdf = 0.0;
vec2 rt_pt_cap_u = vec2(0.0);
vec3 rt_pt_cap_vis = vec3(-1.0);
vec3 rt_pt_cap_added = vec3(0.0);
#ifdef RT_SHADOW_DEFER_NEE
// The captured sample's shadow ray, when it was queued (rt_shadow_push()): its index in the queue until
// rt_shadow_resolve() has traced it, then RT_PT_CAP_RESOLVED; rt_pt_x1_light_resolved() writes what it found.
#define RT_PT_CAP_NONE 0xFFFFFFFFu
#define RT_PT_CAP_RESOLVED 0xFFFFFFFEu
uint rt_pt_cap_req = RT_PT_CAP_NONE;
#endif

// The sun's visibility over relief a material draws without faces (parallax occlusion), from its SUN_SHADOW: the
// closest hit sets it before shading, 1 elsewhere.
float rt_relief_sun_visibility = 1.0;
// PREMUL_ALPHA_FACTOR: scales all the light a premultiplied layer sends back, which its alpha does not.
float rt_premul_factor = 1.0;

// Chance of a shadow ray per share of the light: 1 is the least that keeps the sum positive, more trades rays for noise.
#define RT_SHADOW_RAY_SHARE_SCALE 2.0

// rendering/pathtracing/sky_ray_by_share and haze_ray_by_share: the chance that a light sample's visibility ray is
// traced, from the share of the light the ray decides on. The visibility's control variate is 1, unblocked (Clarberg and
// Akenine-Moller, "Exploiting Visibility Correlation in Direct Illumination", 2008): without the ray the sample counts
// in full, with it what is blocked comes off, divided by the chance, so the mean is exact. A chance no smaller than the
// share of every channel keeps the sum from going below 0.
float rt_shadow_ray_chance(vec3 p_light, vec3 p_other_light) {
	vec3 share = p_light / max(p_light + max(p_other_light, vec3(0.0)), vec3(1e-20));
	return min(RT_SHADOW_RAY_SHARE_SCALE * max(share.r, max(share.g, share.b)), 1.0);
}

// Unweighted contribution of one light, one shadow ray: a directional light when p_directional, else an omni or
// spot light. r_visible: the shadow ray's outcome (1 through, 0 blocked), -1 when none was traced.
// Both kinds go through one call of the material's BSDF (evalCombinedBRDFSeparate): drivers inline every call site,
// and the BSDF (with hair, coat and back light) is the largest block of the hit shader and most of its spilled
// registers. Each kind keeps its own steps before and after, in the same order, with the same random numbers.
vec3 lights_evaluate_light(RTLightData light, bool p_directional, vec3 hit_pos, vec3 N, vec3 V, MaterialProperties material,
		inout uint rng_state, bool is_indirect_bounce, uint p_receiver_shadow_mask, out float r_visible) {
	r_visible = -1.0;
	vec3 L;
	float shadow_dist;
	vec3 projector_color;
	float dist_sq = 0.0;
	float spot_atten = 1.0;
	if (p_directional) {
		LightSample ls = lights_prepare_sample(hit_pos, light);
		float light_pdf;
		L = lights_sample_cone(ls, rand2(rng_state), light_pdf);
		shadow_dist = ls.max_distance;

		if (dot(N, L) <= 0.0 && !godotShadesBackfacingLight(material)) {
			return vec3(0.0);
		}

		projector_color = lights_directional_projector_color(light, hit_pos);
		if (all(lessThanEqual(projector_color, vec3(0.0)))) {
			return vec3(0.0);
		}
	} else {
		vec3 to_light = light.position - hit_pos;
		dist_sq = dot(to_light, to_light);

		// Early out: outside max range.
		if (light.max_range_squared != 0.0 && dist_sq > light.max_range_squared) {
			return vec3(0.0);
		}

		float dist = sqrt(dist_sq);

		if (light.radius <= 0.01) {
			// True point light: exact direction.
			L = to_light / max(dist, 0.0001);
			shadow_dist = dist;
		} else {
			// Sphere light: cone sampling for soft shadows.
			LightSample ls = lights_prepare_sample(hit_pos, light);
			float light_pdf;
			vec2 u = rand2(rng_state);
			if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u) {
				rt_pt_cap_u = u;
			}
			L = lights_sample_cone(ls, u, light_pdf);
			float t_center = dot(to_light, L);
			vec3 perp = to_light - t_center * L;
			float perp_sq = dot(perp, perp);
			float dt = sqrt(max(0.0, light.radius * light.radius - perp_sq));
			shadow_dist = max(0.0, t_center - dt);
		}

		// Spot cone early-out.
		if (light.type == RT_LIGHT_TYPE_SPOT) {
			float one_minus_scos = 1.0 + dot(L, lights_rotate(light.orientation, vec3(0.0, 0.0, -1.0)));
			if (one_minus_scos >= light.one_minus_cos_spot) {
				return vec3(0.0);
			}
			float spot_rim = max(1e-4, one_minus_scos / light.one_minus_cos_spot);
			spot_atten = 1.0 - pow(spot_rim, light.inv_spot_attenuation);
		}

		// From the light center, as in raster, so area lights keep a sharp projection.
		projector_color = lights_projector_color(light, -to_light / max(dist, 0.0001));
		if (all(lessThanEqual(projector_color, vec3(0.0)))) {
			return vec3(0.0);
		}
	}

	// Evaluate BRDF (diffuse incl. backlight, specular separately for specular_amount control).
	vec3 brdf_diffuse, brdf_specular;
	evalCombinedBRDFSeparate(N, L, V, material, brdf_diffuse, brdf_specular);

	float spec_mul = lights_get_specular_multiplier(light.specular_amount, material.roughness);
	vec3 brdf_value = brdf_diffuse + brdf_specular * spec_mul;

	float indirect_mul = is_indirect_bounce ? light.indirect_energy : 1.0;

	if (p_directional) {
		const vec3 unshadowed = brdf_value * light.emission * indirect_mul;
#ifdef RT_SHADOW_SKIP_UNLIT
		if (all(equal(unshadowed, vec3(0.0)))) {
			r_visible = 0.0; // As the positional light: nothing to shadow, no shadow ray.
			return vec3(0.0);
		}
#endif

#ifdef RT_SHADOW_DEFER_NEE
		vec3 vscale = projector_color;
		if (rt_relief_sun_visibility < 1.0 && light.position == lights_get(0u).position) {
			vscale *= rt_relief_sun_visibility;
		}
		vec3 queued = unshadowed * vscale;
		if (rt_caustics_enabled() && light.position == lights_get(0u).position) {
			queued *= rt_caustics_ratio(hit_pos);
		}
		if (light.shadow_opacity > 0.001) {
			rt_shadow_push(rt_shadow_origin(hit_pos, L), L, shadow_dist, (light.light_masks >> 24u) & p_receiver_shadow_mask, light.shadow_opacity, queued, vscale);
			r_visible = RT_VISIBLE_PENDING;
			return vec3(0.0);
		}
		r_visible = max(vscale.r, max(vscale.g, vscale.b)) > 0.5 ? 1.0 : 0.0;
		return max(vscale.r, max(vscale.g, vscale.b)) > 0.0 ? queued : vec3(0.0);
#else
		vec3 shadow_transmittance = lights_shadow_transmittance(light, hit_pos, L, shadow_dist, p_receiver_shadow_mask, rng_state) * projector_color;
		if (rt_relief_sun_visibility < 1.0 && light.position == lights_get(0u).position) {
			shadow_transmittance *= rt_relief_sun_visibility;
		}
		r_visible = max(shadow_transmittance.r, max(shadow_transmittance.g, shadow_transmittance.b)) > 0.5 ? 1.0 : 0.0;
		if (max(shadow_transmittance.r, max(shadow_transmittance.g, shadow_transmittance.b)) > 0.0 && rt_caustics_enabled() && light.position == lights_get(0u).position) {
			// Under water, the sun's light gathered into lines by the surface (raytracing_caustics_inc.glsl).
			shadow_transmittance *= rt_caustics_ratio(hit_pos);
		}

		return unshadowed * shadow_transmittance;
#endif
	}

	// Distance attenuation.
	LightSample ls_atten;
	ls_atten.distance_sq = dist_sq;
	float atten = lights_get_attenuation(ls_atten, light.inv_max_range, light.attenuation) * spot_atten;

	// NdotL is already included in brdf_value.
	const vec3 unshadowed = brdf_value * light.emission * projector_color * atten * indirect_mul;
#ifdef RT_SHADOW_SKIP_UNLIT
	if (all(equal(unshadowed, vec3(0.0)))) {
		// Nothing to shadow (behind the surface, outside the lobe): no shadow ray, as pbrt-v4's SampleLd. Counted as
		// blocked, which is what the visibility memory recorded for a zero contribution anyway.
		r_visible = 0.0;
		return vec3(0.0);
	}
#endif

#ifdef RT_SHADOW_DEFER_NEE
	vec3 queued = unshadowed;
	if (rt_caustics_enabled()) {
		// As below: the caustics ratio only counts where the ray is unblocked, and a blocked ray zeroes the weight.
		queued *= rt_caustics_lamp_ratio(light, hit_pos);
	}
	if (light.shadow_opacity > 0.001) {
		rt_shadow_push(rt_shadow_origin(hit_pos, L), L, shadow_dist, (light.light_masks >> 24u) & p_receiver_shadow_mask, light.shadow_opacity, queued, vec3(1.0));
		r_visible = RT_VISIBLE_PENDING;
		return vec3(0.0);
	}
	r_visible = 1.0; // The path tracer draws no shadow for this light.
	if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u) {
		rt_pt_cap_vis = vec3(1.0); // as lights_shadow_transmittance() gives it
	}
	return queued;
#else
	vec3 shadow_transmittance = lights_shadow_transmittance(light, hit_pos, L, shadow_dist, p_receiver_shadow_mask, rng_state);
	if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u) {
		rt_pt_cap_vis = shadow_transmittance;
	}
	r_visible = max(shadow_transmittance.r, max(shadow_transmittance.g, shadow_transmittance.b)) > 0.5 ? 1.0 : 0.0;
	if (max(shadow_transmittance.r, max(shadow_transmittance.g, shadow_transmittance.b)) > 0.0 && rt_caustics_enabled()) {
		// Under water, a lamp's light bent at the surface and gathered by its waves (raytracing_caustics_inc.glsl).
		shadow_transmittance *= rt_caustics_lamp_ratio(light, hit_pos);
	}

	return unshadowed * shadow_transmittance;
#endif
}

// NEE with one shadow ray to a single light selected among all lights.
vec3 lights_evaluate_direct_lighting(
		vec3 hit_pos,
		vec3 N,
		vec3 V,
		MaterialProperties material,
		inout uint rng_state,
		bool is_indirect_bounce,
		uint light_count,
		uint instance_layers,
		uint p_receiver_shadow_mask) {
	// One group, then one light in it: directional lights uniformly, positional ones
	// through the light grid by resampled importance sampling. The directional group
	// gets half the rays, less where the visibility memory has seen it blocked (under
	// a roof): down to RT_LIGHT_VIS_FLOOR / (1 + RT_LIGHT_VIS_FLOOR).
	uint directional_count = lights_directional_count(light_count);
	bool has_positional = !RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_LOCAL_LIGHTS) && light_count > directional_count;
	if (RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_LOCAL_LIGHTS) && directional_count == 0u) {
		return vec3(0.0); // Here and not below, so that the positional lights' branch folds away.
	}
	// The memory only weighs positional lights (and the directional group against them): no region without them.
	uint region = has_positional ? lights_vis_region(hit_pos, N) : 0u;
	float p_directional = 1.0;
	if (directional_count > 0u && has_positional) {
		float f = region == 0u ? 1.0 : clamp(2.0 * lights_vis_read(region, RT_LIGHT_VIS_DIRECTIONAL), RT_LIGHT_VIS_FLOOR, 1.0);
		p_directional = f / (f + 1.0);
	} else if (directional_count == 0u) {
		p_directional = 0.0;
	}
	bool pick_directional = RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_LOCAL_LIGHTS) || directional_count > 0u && (!has_positional || rand(rng_state) < p_directional);
	bool reuse = light_reuse_here && !is_indirect_bounce && light_reuse_enabled();
	float group_pdf = pick_directional ? p_directional : 1.0 - p_directional;

	uint idx;
	float select_pdf;
	float visible;
	if (pick_directional) {
		if (!lights_select(hit_pos, 0u, directional_count, instance_layers, rng_state, idx, select_pdf)) {
			return vec3(0.0);
		}
	} else if (reuse) {
		float W;
		if (!lights_select_reused(hit_pos, N, instance_layers, region, rng_state, idx, W)) {
			return vec3(0.0);
		}
		select_pdf = 1.0 / W;
	} else if (!lights_select_positional(hit_pos, N, is_indirect_bounce, instance_layers, region, rng_state, idx, select_pdf)) {
		return vec3(0.0);
	}
	// One call for both groups: one copy of the light and BSDF evaluation in the hit shader (lights_evaluate_light()).
	vec3 contribution = lights_evaluate_light(lights_get(idx), pick_directional, hit_pos, N, V, material,
			rng_state, is_indirect_bounce, p_receiver_shadow_mask, visible);
	// The directional group's memory entry, kept only where it competes with positional lights.
	bool carry = pick_directional && reuse && has_positional;
#ifdef RT_SHADOW_DEFER_NEE
	uint vis_slot = pick_directional ? (has_positional ? RT_LIGHT_VIS_DIRECTIONAL : 0xFFFFFFFFu) : idx;
	if (rt_shadow_deferred(visible, 1.0 / max(select_pdf * group_pdf, 1e-10), region, vis_slot)) {
		if (carry) {
			lights_reuse_carry(hit_pos, N);
		}
		return vec3(0.0);
	}
#endif
	if (visible >= 0.0 && (!pick_directional || has_positional)) {
		lights_vis_record(region, pick_directional ? RT_LIGHT_VIS_DIRECTIONAL : idx, visible > 0.5 && any(notEqual(contribution, vec3(0.0))));
	}
	if (carry) {
		lights_reuse_carry(hit_pos, N);
	}
	return contribution / max(select_pdf * group_pdf, 1e-10);
}

// NEE with up to two shadow rays: one to a directional light and one to a
// positional light, each selected within its own group.
vec3 lights_evaluate_direct_lighting_per_group(
		vec3 hit_pos,
		vec3 N,
		vec3 V,
		MaterialProperties material,
		inout uint rng_state,
		bool is_indirect_bounce,
		uint light_count,
		uint instance_layers,
		uint p_receiver_shadow_mask) {
	vec3 result = vec3(0.0);
	uint directional_count = lights_directional_count(light_count);
	bool has_positional = !RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_LOCAL_LIGHTS) && light_count > directional_count;
	uint region = has_positional ? lights_vis_region(hit_pos, N) : 0u; // only positional lights use it

	uint idx;
	float select_pdf;
	float visible;
	// Two calls of lights_evaluate_light() here (this path runs only without bounces). Walking both groups through
	// one call in a two-step loop measured fewer spills but more scratch and more registers, so it stays as two.
	if (lights_select(hit_pos, 0u, directional_count, instance_layers, rng_state, idx, select_pdf)) {
		vec3 contribution = lights_evaluate_light(lights_get(idx), true, hit_pos, N, V, material,
				rng_state, is_indirect_bounce, p_receiver_shadow_mask, visible);
#ifdef RT_SHADOW_DEFER_NEE
		if (!rt_shadow_deferred(visible, 1.0 / max(select_pdf, 1e-10), 0u, 0xFFFFFFFFu))
#endif
			result += contribution / max(select_pdf, 1e-10);
	}
	bool reuse = light_reuse_here && !is_indirect_bounce && light_reuse_enabled();
	float reuse_W = 0.0;
	if (has_positional && (reuse ? lights_select_reused(hit_pos, N, instance_layers, region, rng_state, idx, reuse_W) : lights_select_positional(hit_pos, N, is_indirect_bounce, instance_layers, region, rng_state, idx, select_pdf))) {
		if (reuse) {
			select_pdf = 1.0 / reuse_W;
		}
		vec3 contribution = lights_evaluate_light(lights_get(idx), false, hit_pos, N, V, material,
				rng_state, is_indirect_bounce, p_receiver_shadow_mask, visible);
#ifdef RT_SHADOW_DEFER_NEE
		if (rt_shadow_deferred(visible, 1.0 / max(select_pdf, 1e-10), region, idx)) {
			if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u && rt_pt_capture) {
				// ReSTIR PT's capture: the light and density now, its transmittance and what it added once the
				// queue is traced (rt_shadow_resolve()).
				rt_pt_cap_light = idx + 1u;
				rt_pt_cap_pdf = select_pdf;
				rt_pt_cap_req = rt_shadow_req_count - 1u;
			}
			return result;
		}
#endif
		if (visible >= 0.0) {
			lights_vis_record(region, idx, visible > 0.5 && any(notEqual(contribution, vec3(0.0))));
		}
		if ((RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u && rt_pt_capture) {
			rt_pt_cap_light = idx + 1u;
			rt_pt_cap_pdf = select_pdf;
			rt_pt_cap_added = contribution / max(select_pdf, 1e-10);
		}
		result += contribution / max(select_pdf, 1e-10);
	}
	return result;
}

#ifdef RT_SHADOW_DEFER_NEE
// Traces the queued shadow rays (rt_shadow_push()) and returns the light they let through. The only place the
// closest hit's light samples trace shadow rays: call it once per shaded point, after every sample.
vec3 rt_shadow_resolve(inout uint rng_state) {
	vec3 sum = vec3(0.0);
	uint n = min(rt_shadow_req_count, RT_SHADOW_REQ_MAX);
	rt_shadow_req_count = 0u;
	SHADER_LOOP_DONT_UNROLL for (uint k = 0u; k < n; k++) {
		RTShadowRequest r = rt_shadow_req[k];
		if (!(r.max_dist > 0.0)) {
			continue; // dropped by rt_shadow_select_sky()
		}
		vec3 t = lights_trace_shadow_ray(r.origin, r.direction, r.max_dist, r.mask, rng_state);
		if (r.opacity >= 0.0) {
			// As lights_shadow_transmittance(): gas between the point and the light, then the light's opacity.
			if (max(t.r, max(t.g, t.b)) > 0.0) {
				t *= rt_volume_transmittance(r.origin, r.direction, r.max_dist, rng_state);
			}
			t = mix(vec3(1.0), t, r.opacity);
		}
		vec3 tv = t * r.vscale;
		vec3 c = max(tv.r, max(tv.g, tv.b)) > 0.0 ? r.weight * t : vec3(0.0);
		if (r.vis_slot != 0xFFFFFFFFu) {
			lights_vis_record(r.region, r.vis_slot, max(tv.r, max(tv.g, tv.b)) > 0.5 && any(notEqual(c, vec3(0.0))));
		}
		if (k == rt_pt_cap_req && (r.mask & RT_SHADOW_REQ_SKY) == 0u) {
			// As lights_evaluate_light() captures it undeferred: the transmittance, and the sample's light.
			rt_pt_cap_vis = t;
			rt_pt_cap_added = c;
			rt_pt_cap_req = RT_PT_CAP_RESOLVED;
		}
		sum += c;
	}
	return sum;
}
#endif

#include "raytracing_radiance_cache_inc.glsl"

// The share of a path vertex's shadow rays that filter through thin casters (rendering/pathtracing/
// thin_shadow_share_by_throughput). Light met after a bounce reaches the pixel through what the path still carries,
// p_throughput, so its rays are chosen in that proportion: the least noise for a given number of filtering rays (Rath et
// al., "EARS: Efficiency-Aware Russian Roulette and Splitting", SIGGRAPH 2022: survival follows the root of second moment
// over cost). One chosen ray never brings the pixel more than a camera hit's could.
// Paths whose light is stored without their throughput keep the full share, as their light counts in full there: those that
// train the radiance cache or fill ORCA's map, and all of them with ReSTIR PT, which also replays paths from throughput 1.
#define RT_THIN_SHADOW_SHARE_FLOOR 0.2
// Nor under the light a leaf or a blade lets through (0.02 to 0.15): a share below that light makes the rays that do get
// through count for more than 1 (rt_shadow_transmittance_goes_on()).
#define RT_THIN_SHADOW_SHARE_LEAST 0.05
// p_flags: the path's flags as it reached the vertex. The raygen divides the light of a thinned first bounce by its share only
// after its shader (rendering/pathtracing/bounce_ray_rate), so that weight is added here.
float rt_thin_shadow_vertex_share(vec3 p_throughput, uint p_flags) {
	const float share = get_rt_param(RT_PARAM_THIN_SHADOW_SHARE);
	if (share >= 1.0 || !rt_material_feature(RT_MATERIAL_FEATURE_THIN_SHARE_BY_THROUGHPUT) || (RT_FLAGS & RT_FLAG_INDIRECT_REUSE_ENABLED) != 0u) {
		return share;
	}
	if (rt_orca_phase() == 1u || (rt_rc_enabled() && rt_rc_is_training_pixel(RT_LAUNCH_ID.xy))) {
		return share;
	}
	float carried = max(p_throughput.r, max(p_throughput.g, p_throughput.b));
	if (get_total_bounces(p_flags) == 1u && rt_ray_is_diffuse(p_flags)) {
		carried /= get_rt_param(RT_PARAM_BOUNCE_RATE);
	}
	return max(share * clamp(carried, RT_THIN_SHADOW_SHARE_FLOOR, 1.0), min(share, RT_THIN_SHADOW_SHARE_LEAST));
}

#include "raytracing_indirect_reuse_inc.glsl"
