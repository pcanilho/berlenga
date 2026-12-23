// Six-way lit smoke (docs/ideas/smoke-shadows-six-way.md), shared by the Forward+ and Mobile scene shaders. A material
// that writes SIX_WAY_RTB or SIX_WAY_LBF (fragment) gives the light its billboard receives from right, top and back
// and from left, bottom and front, in its frame (TANGENT right, BINORMAL up, NORMAL toward the camera); light_compute()
// weighs them by each light's direction instead of N.L, and the ambient comes from the sky along the six axes.

#ifdef SIX_WAY_USED

vec3 six_way_rtb = vec3(0.0);
vec3 six_way_lbf = vec3(0.0);
// The billboard's frame in view space, set by the fragment main before lighting.
vec3 six_way_t = vec3(1.0, 0.0, 0.0);
vec3 six_way_b = vec3(0.0, 1.0, 0.0);
vec3 six_way_n = vec3(0.0, 0.0, 1.0);

// The squared components of p_l (toward the light) in the billboard's frame, split by sign, weigh the six maps. They
// sum to one, so a sheet lit equally from every side answers its own value, as Lambert's N.L answers 1 facing the light.
float six_way_weigh(vec3 p_l) {
	vec3 d = vec3(dot(p_l, six_way_t), dot(p_l, six_way_b), -dot(p_l, six_way_n)); // +z: from behind
	vec3 w = d * d;
	vec3 pos = step(vec3(0.0), d);
	return dot(w * pos, six_way_rtb) + dot(w * (vec3(1.0) - pos), six_way_lbf);
}

// The sky's roughest radiance (its irradiance over pi) toward view-space p_view_dir, before exposure and energy.
vec3 six_way_sky_radiance(vec3 p_view_dir) {
	vec3 dir = scene_data_block.data.radiance_inverse_xform * p_view_dir;
	vec2 uv = vec3_to_oct_with_border(dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
	return textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(uv, MAX_ROUGHNESS_LOD), 0.0).rgb;
#else
	return textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), uv, MAX_ROUGHNESS_LOD).rgb;
#endif
}

// The ambient light of a six-way surface: along each axis the ambient colour mixed with the sky (p_use_sky,
// p_sky_scale as the scene shader's own ambient), weighted by the map lit from that side. A uniform sky L gives
// L sum(maps) (4 pi / 6) / pi: the integral over the sphere of the same weights light_compute() uses, so ambient and
// direct light agree.
vec3 six_way_ambient(vec3 p_color, bool p_use_sky, float p_sky_scale, float p_sky_mix) {
	vec3 axes[3] = vec3[](six_way_t, six_way_b, -six_way_n);
	vec3 sum = vec3(0.0);
	for (int k = 0; k < 3; k++) {
		vec3 pos = p_color;
		vec3 neg = p_color;
		if (p_use_sky) {
			pos = mix(pos, six_way_sky_radiance(axes[k]) * p_sky_scale, p_sky_mix);
			neg = mix(neg, six_way_sky_radiance(-axes[k]) * p_sky_scale, p_sky_mix);
		}
		sum += pos * six_way_rtb[k] + neg * six_way_lbf[k];
	}
	return sum * (2.0 / 3.0);
}

#endif // SIX_WAY_USED
