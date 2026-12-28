// Shadows of omni and spot lights through particle smoke, shared by the Forward+ and Mobile scene shaders
// (docs/ideas/smoke-shadows-lamps.md). Needs lamp_smoke_shadow_atlas and SAMPLER_LINEAR_CLAMP declared before it.

#ifdef LAMP_SMOKE_SHADOWS

// The share of a lamp's light (view-space p_light) that reaches view-space p_vertex through the smoke in its map. The
// lamp's row of the atlas holds two square tiles, each a stereographic picture of half the sphere around it: ahead of it
// (-z) and behind. A spot light's cone fills the first tile alone. Texels as the sun's one layer map
// (smoke_shadow_inc.glsl), with depth as distance over range.
// p_rotation: x, y, z of the quaternion that turns view space to the lamp's, its w positive.
// p_map: x the spot light's scale (0: both halves), y the row + 1 (0: no map), z the fade.
float lamp_smoke_shadow(vec3 p_vertex, vec3 p_light, float p_inv_radius, vec3 p_rotation, vec3 p_map) {
	if (p_map.y < 0.5) {
		return 1.0;
	}
	vec3 v = p_vertex - p_light;
	float w = sqrt(max(1.0 - dot(p_rotation, p_rotation), 0.0));
	v += 2.0 * cross(p_rotation, cross(p_rotation, v) + w * v);
	float len = length(v);
	bool one_tile = p_map.x > 0.0;
	bool behind = !one_tile && v.z > 0.0;
	vec2 p = v.xy / max(len + (behind ? v.z : -v.z), 1e-4 * len + 1e-6);
	if (one_tile) {
		p = clamp(p * p_map.x, vec2(-1.0), vec2(1.0));
	}
	vec2 atlas_size = vec2(textureSize(sampler2D(lamp_smoke_shadow_atlas, SAMPLER_LINEAR_CLAMP), 0));
	float tile = atlas_size.x * 0.5;
	// Two texels of each side lie past the tile's half, so filtering at the seam reads the map's own continuation.
	vec2 texel = 0.5 * tile + p * (0.5 * tile - 2.0) + vec2(behind ? tile : 0.0, (p_map.y - 1.0) * tile);
	vec4 a = textureLod(sampler2D(lamp_smoke_shadow_atlas, SAMPLER_LINEAR_CLAMP), texel / atlas_size, 0.0);
	float t = a.x;
	if (t < 1e-4) {
		return 1.0;
	}
	float mean = a.y / t;
	// Beside an empty texel the filtered front moves toward 1: never past the mean.
	float front = min(1.0 - a.w, mean);
	float absorbed = t * clamp((len * p_inv_radius - front) / max(2.0 * (mean - front), 1e-3), 0.0, 1.0);
	return mix(1.0, exp(-absorbed), p_map.z);
}

#endif // LAMP_SMOKE_SHADOWS
