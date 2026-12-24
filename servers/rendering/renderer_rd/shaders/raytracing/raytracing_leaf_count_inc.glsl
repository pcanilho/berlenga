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
