// The points on emissive surfaces drawn once a frame before the trace (emissive_pool.glsl), and what reading one takes:
// for the closest hit's light sample and the transparents' light grid (raygen, plight_update()), which has no
// raytracing_hit_inc.glsl.
//
// Requires: rt_light_grid[] (raytracing_lights_inc.glsl); with RT_EMISSIVE_POOL also oct_to_vec3() and the scene data.

// The pool's points and the uints of each: [0..2] its place in the trace's space, [3] its density over the lights'
// surface (0: emits nothing), [4] its colour (10 bits a channel) over the largest channel in [5], and in the top bits
// the surface's facing, [6] the triangle's normal and [7] the shading normal (octahedral).
#define RT_EMISSIVE_POOL_RECORDS 65536u
#define RT_EMISSIVE_POOL_UINTS 8u

uint rt_emissive_count() {
	if (RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_LOCAL_LIGHTS)) {
		return 0u;
	}
	uint b = rt_light_grid[9];
	return b == 0u ? 0u : rt_light_grid[b];
}

// The weight of all their triangles; 0 while nothing has summed it, and no light is drawn.
float rt_emissive_total() {
	return uintBitsToFloat(rt_light_grid[rt_light_grid[9] + 2u]);
}

// A density over the light's surface as one over solid angle, p_d the way from the shaded point to it.
float rt_emissive_solid_angle_pdf(float p_pdf_area, vec3 p_normal, vec3 p_d) {
	float d2 = dot(p_d, p_d);
	float cos_l = abs(dot(p_normal, p_d)) * inversesqrt(max(d2, 1e-12));
	return cos_l > 1e-6 ? p_pdf_area * d2 / cos_l : 0.0;
}

// Whether a surface with this facing (RTEmissiveCandidate::facing) and shading normal emits against p_L.
bool rt_emissive_faces(uint p_facing, vec3 p_normal, vec3 p_L) {
	return (p_facing & 1u) != 0u || (dot(p_normal, -p_L) > 0.0) != ((p_facing & 2u) != 0u);
}

#ifdef RT_EMISSIVE_POOL
// A light sample of the emissive surfaces, seen from a point.
struct RTEmissiveSample {
	vec3 direction; // From the point to it.
	float dist;
	vec3 radiance; // What it sends the point if nothing is in the way.
	float pdf; // Its density over solid angle there.
};

// One of the pool's p_count places, drawn with p_u (0 to 1).
uint rt_emissive_pool_place(float p_u, uint p_count) {
	return min(uint(p_u * float(p_count)), p_count - 1u);
}

// The pool's point p_point, each as likely as a draw of its own from the surfaces. False when it sends p_origin
// nothing. Only with rt_emissive_total() over 0.
bool rt_emissive_pool_sample(uint p_point, vec3 p_origin, out RTEmissiveSample r_sample) {
	uint r = rt_light_grid[10] + p_point * RT_EMISSIVE_POOL_UINTS;
	float pdf_area = uintBitsToFloat(rt_light_grid[r + 3u]);
	if (!(pdf_area > 0.0)) {
		return false; // The point emits nothing.
	}
	vec3 to_light = vec3(uintBitsToFloat(rt_light_grid[r]), uintBitsToFloat(rt_light_grid[r + 1u]), uintBitsToFloat(rt_light_grid[r + 2u])) - p_origin;
	r_sample.dist = length(to_light);
	if (!(r_sample.dist > 1e-4)) {
		return false;
	}
	r_sample.direction = to_light / r_sample.dist;
	uint color = rt_light_grid[r + 4u];
	if (!rt_emissive_faces(color >> 30u, oct_to_vec3(unpackSnorm2x16(rt_light_grid[r + 7u])), r_sample.direction)) {
		return false;
	}
	r_sample.pdf = rt_emissive_solid_angle_pdf(pdf_area, oct_to_vec3(unpackSnorm2x16(rt_light_grid[r + 6u])), to_light);
	if (!(r_sample.pdf > 0.0) || isinf(r_sample.pdf)) {
		return false;
	}
	r_sample.radiance = vec3(color & 1023u, (color >> 10u) & 1023u, (color >> 20u) & 1023u) * (uintBitsToFloat(rt_light_grid[r + 5u]) / 1023.0) * scene_data_block.data.emissive_exposure_normalization;
	return true;
}
#endif
