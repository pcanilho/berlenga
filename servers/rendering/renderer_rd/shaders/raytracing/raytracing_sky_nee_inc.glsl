// The sky as a sampled light (rendering/pathtracing/sky_light_sampling; docs/ideas/restir-pt.md, step 1).
//
// Without it the sky reached a shaded point only through bounce rays that happened to leave the scene: under a
// canopy, in a street or by a window, few of them do, and at one sample a pixel the sky's light is speckle. Here
// every shaded point that bounces also draws a direction from the sky by its brightness (next event estimation of
// the environment, Pharr, Jakob and Humphreys, "Physically Based Rendering", 4th ed., 12.6), traces one ray to see
// whether a bounce ray would leave the scene that way, and weighs the result against the bounce ray's own finding by
// multiple importance sampling (power heuristic, Veach 1997), as the emissive surfaces already are. The image keeps
// its expectation exactly; only the noise changes. It is also what lets ReSTIR reuse the sky's light later: a
// reservoir can only hold a sample some strategy drew.
//
// The importance map is NVIDIA Falcor's (EnvMapSampler): the sky's luminance over an equal-area octahedral grid
// (Clarberg, "Fast Equal-Area Mapping of the (Hemi)Sphere using SIMD", JGT 2008), so every texel holds the same
// solid angle, with the sums of each 2x2 block on the level above up to one texel; a direction is drawn by walking
// down the levels (hierarchical sample warping, Clarberg, Jarosz, Akenine-Moller and Jensen, "Wavelet Importance
// Sampling", SIGGRAPH 2005). sky_importance.glsl rebuilds it each frame from the radiance map the miss shader reads,
// with a floor of 1% of the mean brightness, so every direction keeps a density and the estimate stays unbiased
// where the map and the sky differ (the fog colour, the clouds over the point).
//
// Binding 55, floats: [0] 1 when built, [1] 1 where the camera's hits draw from it too, 0 where they leave the
// sky to their bounce rays (rendering/pathtracing/sky_light_sampling_by_need), -1 where they draw only its brightest
// spots, [2] what decided that, [3] the finest level's
// total weight; then the levels from the finest (N x N, row-major) to 1 x 1.

#define RT_SKY_NEE_BINDING 55
layout(set = 0, binding = RT_SKY_NEE_BINDING, std430) restrict readonly buffer SkyImportanceBuffer {
	float data[];
}
rt_sky_importance;

#define RT_SKY_NEE_HEADER 4u
#define RT_SKY_NEE_SIZE 128u // must match RT_SKY_IMPORTANCE_SIZE (render_raytracing.h)
#define RT_SKY_NEE_LEVELS 8u // log2(RT_SKY_NEE_SIZE) + 1
#define RT_SKY_NEE_FLOATS 21845u // RT_SKY_NEE_SIZE^2 * 4 / 3 rounded down: all the levels

// The sky is sampled where the setting is on, the map was built and the environment's ambient light is on (with it
// off a diffuse bounce leaving the scene gathers nothing: the sky lights only through specular rays, left as before).
bool rt_sky_nee_active() {
	if ((RT_FLAGS & RT_FLAG_SKY_NEE_ENABLED) == 0u) {
		return false;
	}
	if ((scene_data_block.data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT) == 0u) {
		return false;
	}
	return uint(rt_sky_importance.data.length()) >= RT_SKY_NEE_HEADER + RT_SKY_NEE_FLOATS && rt_sky_importance.data[0] == 1.0;
}

// rendering/pathtracing/sky_light_sampling_by_need: true while the sky, or all of it but a few bright spots, is even
// enough for the camera's hits to leave it to their bounce rays (sky_importance.glsl). Only with rt_sky_nee_active().
bool rt_sky_is_even() {
	return rt_sky_importance.data[1] <= 0.0;
}

// With rt_sky_is_even(): the bright spots are still drawn, from the density the map has over 1 / pi, the most a cosine
// draw has anywhere (rt_sky_spot_pdf()). Sharpening one strategy where the other covers the rest: Karlik et al., "MIS
// Compensation: Optimizing Sampling Techniques in Multiple Importance Sampling", SIGGRAPH Asia 2019; pbrt-v4's
// environment light ships it. Theirs scales the rest back up to one draw a hit. Here a draw that falls outside the spots
// is dropped before its ray, so the share of hits that trace one is the spots' share of the sky's light.
bool rt_sky_only_bright_spots() {
	return rt_sky_importance.data[1] < 0.0;
}

float rt_sky_spot_pdf(float p_pdf) {
	return max(p_pdf - 1.0 / PI, 0.0);
}

// The bounce ray's density (PathState::bsdf_pdf) with, in its lowest bit, whether the hit it left took no sky sample, or
// only of the bright spots.
float rt_sky_mark_pdf(float p_pdf, bool p_left_to_bounce) {
	if (!(p_pdf > 0.0)) {
		return p_pdf; // 0 stays 0: what the ray finds counts whole, emission included.
	}
	return uintBitsToFloat(p_left_to_bounce ? floatBitsToUint(p_pdf) | 1u : floatBitsToUint(p_pdf) & ~1u);
}

bool rt_sky_pdf_is_marked(float p_pdf) {
	return (floatBitsToUint(p_pdf) & 1u) != 0u;
}

// Equal-area octahedral map (Clarberg 2008; Falcor MathHelpers.slang), z up, square [-1, 1]^2.
vec3 rt_sky_ea_decode(vec2 p) {
	float d = 1.0 - (abs(p.x) + abs(p.y));
	float r = 1.0 - abs(d);
	float phi = (r > 0.0) ? ((abs(p.y) - abs(p.x)) / r + 1.0) * (PI * 0.25) : 0.0;
	float f = r * sqrt(max(2.0 - r * r, 0.0));
	return vec3(f * sign(p.x) * cos(phi), f * sign(p.y) * sin(phi), sign(d) * (1.0 - r * r));
}

vec2 rt_sky_ea_encode(vec3 n) {
	float r = sqrt(max(1.0 - abs(n.z), 0.0));
	float phi = atan(abs(n.y), abs(n.x));
	vec2 p;
	p.y = r * phi * (2.0 / PI);
	p.x = r - p.y;
	if (n.z < 0.0) {
		p = 1.0 - p.yx;
	}
	return p * vec2(n.x < 0.0 ? -1.0 : 1.0, n.y < 0.0 ? -1.0 : 1.0);
}

// World directions to the radiance map's (rt_sky_oct_uv()): a rotation, so its inverse is its transpose.
mat3 rt_sky_world_to_sky() {
	return scene_data_block.data.radiance_inverse_xform * mat3(scene_data_block.data.inv_view_matrix);
}

uint rt_sky_level_offset(uint p_level) {
	// Sum of (N >> j)^2 for j < p_level: (N^2 (1 - 4^-level)) * 4 / 3.
	uint n2 = RT_SKY_NEE_SIZE * RT_SKY_NEE_SIZE;
	return RT_SKY_NEE_HEADER + ((n2 - (n2 >> (2u * p_level))) * 4u) / 3u;
}

float rt_sky_weight(uint p_level, uvec2 p_texel) {
	uint res = RT_SKY_NEE_SIZE >> p_level;
	return rt_sky_importance.data[rt_sky_level_offset(p_level) + p_texel.y * res + p_texel.x];
}

// Solid-angle density of drawing the world direction p_dir.
float rt_sky_pdf(vec3 p_dir) {
	vec3 s = rt_sky_world_to_sky() * p_dir;
	vec2 p = rt_sky_ea_encode(normalize(vec3(s.x, s.z, s.y)));
	uvec2 t = uvec2(clamp(ivec2((p * 0.5 + 0.5) * float(RT_SKY_NEE_SIZE)), ivec2(0), ivec2(int(RT_SKY_NEE_SIZE) - 1)));
	float total = rt_sky_importance.data[3];
	return total > 0.0 ? rt_sky_weight(0u, t) / total * float(RT_SKY_NEE_SIZE * RT_SKY_NEE_SIZE) / (4.0 * PI) : 0.0;
}

// The weight of the sky a bounce ray found along p_dir against the light sample of the hit it left (power heuristic).
// p_pdf is the bounce's density as rt_sky_mark_pdf() left it.
float rt_sky_bounce_weight(float p_pdf, vec3 p_dir) {
	const bool marked = rt_sky_pdf_is_marked(p_pdf);
	if (marked && !rt_sky_only_bright_spots()) {
		return 1.0; // No sky sample there.
	}
	float pl = rt_sky_pdf(p_dir);
	if (marked) {
		pl = rt_sky_spot_pdf(pl);
	}
	float a = p_pdf * p_pdf;
	return a / (a + pl * pl);
}

// A world direction drawn from the map, and its solid-angle density.
vec3 rt_sky_sample(vec2 p_u, out float r_pdf) {
	uvec2 t = uvec2(0u);
	vec2 u = p_u;
	for (int level = int(RT_SKY_NEE_LEVELS) - 2; level >= 0; level--) {
		t *= 2u;
		float w00 = rt_sky_weight(uint(level), t);
		float w10 = rt_sky_weight(uint(level), t + uvec2(1u, 0u));
		float w01 = rt_sky_weight(uint(level), t + uvec2(0u, 1u));
		float w11 = rt_sky_weight(uint(level), t + uvec2(1u, 1u));
		float left = w00 + w01;
		float px = left / max(left + w10 + w11, 1e-30);
		float top;
		float bottom;
		if (u.x < px) {
			u.x = u.x / max(px, 1e-30);
			top = w00;
			bottom = w01;
		} else {
			t.x += 1u;
			u.x = (u.x - px) / max(1.0 - px, 1e-30);
			top = w10;
			bottom = w11;
		}
		float py = top / max(top + bottom, 1e-30);
		if (u.y < py) {
			u.y = u.y / max(py, 1e-30);
		} else {
			t.y += 1u;
			u.y = (u.y - py) / max(1.0 - py, 1e-30);
		}
	}
	u = clamp(u, vec2(0.0), vec2(0.99999994));
	vec2 p = (vec2(t) + u) / float(RT_SKY_NEE_SIZE) * 2.0 - 1.0;
	vec3 l = rt_sky_ea_decode(p);
	float total = rt_sky_importance.data[3];
	r_pdf = total > 0.0 ? rt_sky_weight(0u, t) / total * float(RT_SKY_NEE_SIZE * RT_SKY_NEE_SIZE) / (4.0 * PI) : 0.0;
	return normalize(transpose(rt_sky_world_to_sky()) * vec3(l.x, l.z, l.y));
}

// The share of the clear sky's diffuse light reaching p (relative to rt_origin) through the clouds, from WeatherMap3D's
// cloud sky map (a cloud ambient occlusion map: red its hemisphere visibility, blue the clouds' height), eased to 1
// from p_ground (the height it is for: the camera's, which the map follows) up to the clouds' (raster's
// cloud_sky_visibility()).
float rt_cloud_sky_visibility(uint p_map, vec3 p, float p_ground) {
	vec3 w = p + rt_origin.xyz;
	vec2 uv = (w.xz - vec2(get_rt_param(RT_PARAM_CLOUD_SKY_X), get_rt_param(RT_PARAM_CLOUD_SKY_Z))) / RT_CLOUD_SKY_EXTENT;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return 1.0;
	}
	vec4 m = textureLod(sampler2D(bindless_textures[p_map], SAMPLER_LINEAR_CLAMP), uv, 0.0);
	return mix(1.0, m.r, clamp((m.b - w.y) / max(m.b - p_ground, 1.0), 0.0, 1.0));
}

// The sky a bounce ray (not a camera ray) from p_origin finds along p_dir: the radiance map, the environment fog's
// share of the sky, and the clouds over its start. The miss shader and the sky's light sample both read this, so the
// two strategies weigh the same light.
vec3 rt_sky_bounce_radiance(vec3 p_origin, vec3 p_dir) {
	vec2 sky_uv = rt_sky_oct_uv(p_dir);
	vec3 sky_color = radiance_octmap_sample(sky_uv, 0.0) * scene_data_block.data.IBL_exposure_normalization;
	if ((RT_FLAGS & RT_FLAG_FOG_ENABLED) != 0u) {
		vec3 fog_color = scene_data_block.data.fog_light_color;
		if (scene_data_block.data.fog_aerial_perspective > 0.0) {
			vec3 sky_fog = radiance_octmap_sample(sky_uv, 1.0 / MAX_ROUGHNESS_LOD) * scene_data_block.data.IBL_exposure_normalization;
			fog_color = mix(fog_color, sky_fog, scene_data_block.data.fog_aerial_perspective);
		}
		sky_color = mix(sky_color, fog_color, scene_data_block.data.fog_sky_affect);
	}
	// The radiance map is the sky the camera sees, clouds and all, so the ray takes its start's visibility against
	// the camera's (at most 1: a clear spot seen from under a cloud keeps the map's light), as raster's
	// cloud_sky_light(). Per direction (the cloud along the ray against the camera's) the capped ratio biased the mean
	// dark, and uncapped it lit single rays by the map's bright cloud fifty times over.
	uint cloud_sky_map = uint(get_rt_param(RT_PARAM_CLOUD_SKY_MAP));
	if (cloud_sky_map != 0u) {
		vec3 cam = vec3(scene_data_block.data.inv_view_matrix[0].w, scene_data_block.data.inv_view_matrix[1].w, scene_data_block.data.inv_view_matrix[2].w);
		float ground = cam.y + rt_origin.y;
		sky_color *= min(rt_cloud_sky_visibility(cloud_sky_map, p_origin, ground) / max(rt_cloud_sky_visibility(cloud_sky_map, cam, ground), 0.02), 1.0);
	}
	return sky_color;
}
