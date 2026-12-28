// BERLENGA_PT_LEAF_COUNT=N (environment, read at startup): what the light rays did at leaves and blades, counted
// after the plants' coverage counters in the same buffer (RenderRaytracing::_upload_coverage()) and printed by
// _on_leaf_count_read(). For proof, not for times: every hit writes the same words.

// Must match RTLeafCount (render_raytracing.cpp).
#define RT_LEAF_COUNT_RAYS 0u // Light rays the hits trace (not the sky's).
#define RT_LEAF_COUNT_BY_MATERIAL 1u // Leaves whose light came from the material.
#define RT_LEAF_COUNT_THIN_SHADERS 2u // Shaders run at a thin caster.
#define RT_LEAF_COUNT_OTHER_SHADERS 3u // Shaders run at any other surface that only passes light: no thin caster, no cut-out.
#define RT_LEAF_COUNT_THIN_RAYS 4u // Light rays whose first trace ended at a thin caster (thin_shadow_light_by_material).
#define RT_LEAF_COUNT_CUT_SHADERS 5u // Shaders run at a cut-out, to test its alpha.
#define RT_LEAF_COUNT_RAYGEN_RAYS 6u // Light rays the ray generation shader traces (haze, light caches): their shaders are in the counts above.
#define RT_LEAF_COUNT_SHARED_LIGHT 7u // Path hits lit by the one lighting shader (shared_hit_lighting).
#define RT_LEAF_COUNT_WHOLE_AGAIN 8u // Path hits whose material step asked for another shader.
#define RT_LEAF_COUNT_WHOLE_LIGHT 9u // Hits lit by their own material's shader, of any ray.
#define RT_LEAF_COUNT_SUN_PHOTONS 10u // Photons from the sun that look for water and light the caustics maps (caustics).
#define RT_LEAF_COUNT_SUN_PROBES 11u // Those that only look for water, where none was found (caustics_by_need).
#define RT_LEAF_COUNT_SUN_PHOTONS_LEFT_OUT 12u // Photons not sent, for the same reason.
#define RT_LEAF_COUNT_SUN_PHOTONS_WET 13u // Photons and probes that entered water.
#define RT_LEAF_COUNT_MOTION_HITS 14u // Hits that ask where their point was last frame (camera hits, guide rays).
#define RT_LEAF_COUNT_MOTION_LOOKUPS 15u // Times it was worked out: one a hit with hit_motion_once.
#define RT_LEAF_COUNT_PATH_CAMERA 16u // Path segments from the camera.
#define RT_LEAF_COUNT_PATH_BOUNCE 17u // Path segments after a hit or a scattering, in air.
#define RT_LEAF_COUNT_PATH_WATER 18u // Path segments that start in water.
#define RT_LEAF_COUNT_PATH_HITS 19u // Path segments that ended at a surface.
#define RT_LEAF_COUNT_PATH_CACHED 20u // Those ended by the radiance cache before the hit's shader.
#define RT_LEAF_COUNT_SKY_RAYS 21u // Rays the hits send to see the sky.
#define RT_LEAF_COUNT_SCATTER_GAS 22u // Points lit in simulated gas.
#define RT_LEAF_COUNT_SCATTER_HAZE 23u // Points lit in the open air's haze.
#define RT_LEAF_COUNT_SCATTER_WATER 24u // Points lit in water.
#define RT_LEAF_COUNT_WATER_PROBES 25u // Rays from a point in water that look for its surface.
#define RT_LEAF_COUNT_HAZE_LEFT_OUT 26u // Light rays of the haze not traced (haze_ray_by_share).
#define RT_LEAF_COUNT_HAZE_RAYS 27u // Those traced.
#define RT_LEAF_COUNT_SUN_PHOTON_HITS_EARLY 28u // Photons' and medium probes' hits that reported before their material ran,
#define RT_LEAF_COUNT_SUN_PHOTON_HITS_WHOLE 29u // and those that ran it: glass, water, leaves that write TRANSMISSION.
#define RT_LEAF_COUNT_SKY_RAYS_CAMERA 30u // Rays to the sky from the camera's hits.
#define RT_LEAF_COUNT_SKY_SHARE_OUT 31u // Rays to the sky not traced (sky_ray_by_share).
#define RT_LEAF_COUNT_SKY_NEED_OUT 32u // Hits that left the sky to their bounce (sky_light_sampling_by_need).
#define RT_LEAF_COUNT_LAYER_SEGMENTS 33u // Path segments that look for blended surfaces.
#define RT_LEAF_COUNT_LAYER_LEFT_OUT 34u // Those whose walk was left out, as a query found none (blended_layer_probe).
#define RT_LEAF_COUNT_LAYER_EMPTY 35u // Walks that ran and found none.
#define RT_LEAF_COUNT_CAUSTICS_LOOKUPS 36u // Caustics maps asked at a point inside their square.
#define RT_LEAF_COUNT_CAUSTICS_BY_TILE 37u // Those one bit said were empty there (caustics_lookup_by_tile).
#define RT_LEAF_COUNT_GAS_SEGMENTS 38u // Path segments from ray generation that cross the gas's bounds.
#define RT_LEAF_COUNT_SUN_CLEAR 39u // Sun rays of light scattered in the air left out: nothing stands above the point (sun_clearance_map).
#define RT_LEAF_COUNT_CAMERA_MEDIUM 40u // Rays that ask which medium the camera is in.
#define RT_LEAF_COUNT_CACHE_BARRED 41u // Path hits the radiance cache may not answer, as caustics light them.
#define RT_LEAF_COUNT_CACHE_ENDS 42u // Path hits it answered before their material ran.

#ifdef RT_LEAF_COUNT
layout(set = 0, binding = 62, std430) buffer restrict RTCoverage {
	uint data[];
}
rt_coverage;

void rt_leaf_count(uint p_counter) {
	atomicAdd(rt_coverage.data[4u + rt_coverage.data[1] * 2u + rt_coverage.data[2] + p_counter], 1u);
}
#else
#define rt_leaf_count(m_counter)
#endif
