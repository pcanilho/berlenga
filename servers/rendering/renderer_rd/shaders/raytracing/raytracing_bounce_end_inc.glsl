// What the closest hits and the ray generation shader's lookup before them (raytracing_hit_object_inc.glsl) share: how a
// bounce ends in the radiance cache, and the count of the plants camera rays reach.
//
// Requires: raytracing_hit_inc.glsl, geometries[], payload, the radiance cache.

// Bounces the path made before this hit. In a bounce hit group (RT_BOUNCE_HIT_GROUP) a closest hit is always past
// the camera's (see rt_ray_is_primary()), so it is at least 1 there and every first-hit branch compiles out.
uint rt_hit_bounces(uint packed) {
	return RT_BOUNCE_HIT_GROUP ? max(get_total_bounces(packed), 1u) : get_total_bounces(packed);
}

// Primary-hit coverage per plant record (NVIDIA's forest demo, updatePixelCounter(); docs/ideas/mega-geometry-forest.md
// item 8): a camera ray's first hit, or its first bounce's (a plant seen in a reflection or lighting what is seen), on
// an entry the CPU counts (RenderRaytracing::coverage_register()) adds four pixels to its record's slot, on a quarter
// pixel grid, as the demo counts both. Read back, it rests plants in view that are hidden. Header: the first
// counted geometry row, the entry count, the slot count, a pad word, per entry its first slot (0xFFFFFFFF: none) and
// copy divisor, then the counters. The stand-in holds no entries.
#ifndef RT_LEAF_COUNT // declared in raytracing_leaf_count_inc.glsl
layout(set = 0, binding = 62, std430) buffer restrict RTCoverage {
	uint data[];
}
rt_coverage;
#endif

void rt_count_primary_coverage(uint p_geometry_idx, uint p_primitive) {
	if (rt_hit_bounces(payload.packed_bounces_flags) > 1u || !is_sample_zero(payload.packed_bounces_flags) ||
			(payload.packed_bounces_flags & PEEL_RAY_FLAG) != 0u || ((RT_LAUNCH_ID.x | RT_LAUNCH_ID.y) & 1u) != 0u) {
		return;
	}
	const uint first = rt_coverage.data[0];
	const uint entries = rt_coverage.data[1];
	if (p_geometry_idx < first || p_geometry_idx - first >= entries) {
		return;
	}
	const uint e = 4u + (p_geometry_idx - first) * 2u;
	const uint base = rt_coverage.data[e];
	if (base == 0xFFFFFFFFu) {
		return;
	}
	const uint divisor = rt_coverage.data[e + 1u];
	const uint slot = base + instance_record(geometries[p_geometry_idx], p_primitive) / max(divisor, 1u);
	const uint slots = rt_coverage.data[2];
	if (slot >= slots) {
		return;
	}
	const uint counter = 4u + entries * 2u + slot;
	if (rt_coverage.data[counter] < 0xFFFFu) {
		atomicAdd(rt_coverage.data[counter], 4u);
	}
}

// Every bounce: a training path ends in the cache past its drawn depth (rt_rc_train_depth()), and also where the
// bounce limits would end it, so the cell's light stands for the bounces cut there. Otherwise vertices the limit cuts
// short would teach their cells less light than a full path brings (the cache came out darker than without it).
bool rt_rc_training_ends(uint p_flags) {
	uint b = rt_hit_bounces(p_flags);
	return b > rt_rc_train_depth(RT_LAUNCH_ID.xy) || b >= RT_GET_MAX_BOUNCES() || get_diffuse_bounces(p_flags) >= MAX_DIFFUSE_BOUNCES;
}

// The payload's light, and back with the cell's added and the path ended. The light alone changes: path_pack() would
// re-encode every field.
void rt_rc_end_unpack(out vec3 r_radiance, out vec3 r_throughput) {
	vec2 rg = unpackHalf2x16(payload.packed_rt[0]);
	vec2 bR = unpackHalf2x16(payload.packed_rt[1]);
	vec2 GB = unpackHalf2x16(payload.packed_rt[2]);
	r_radiance = max(vec3(rg.x, rg.y, bR.x), vec3(0.0));
	r_throughput = max(vec3(bR.y, GB.x, GB.y), vec3(0.0));
}

// Left where the next direction would be, which an ended path has none of: raygen's count tells it from a shaded hit.
#define RT_RC_ENDED_MARK 0x52434844u

void rt_rc_end_pack(vec3 p_radiance, vec3 p_throughput, vec3 p_cell, float p_t, uint p_flags) {
	vec3 radiance = clamp(p_radiance + p_throughput * p_cell, vec3(0.0), vec3(65504.0));
	vec3 throughput = clamp(p_throughput, vec3(0.0), vec3(65504.0));
	payload.packed_rt[0] = packHalf2x16(radiance.rg);
	payload.packed_rt[1] = packHalf2x16(vec2(radiance.b, throughput.r));
	payload.packed_rt[2] = packHalf2x16(throughput.gb);
	payload.packed_bounces_flags = set_path_terminated(p_flags) & ~(PEEL_SCENE_DEPTH_FLAG | CONE_WIDTH_FLAG);
	payload.oct_next_dir = RT_RC_ENDED_MARK;
	payload.hit_t = p_t;
}
