// The clouds over the scene, for the rasterizers' surfaces: the sun through the cloud shadow map and past it, and the sky
// light that reaches the ground under them. Needs cloud_sky_texture and cloud_sky_data (the renderer's scene include),
// the directional lights and the decal atlas. CLOUDS_OFF, where the renderer defines it: a constant of the pipeline that
// is true while the scene has no directional projector and no cloud sky map. Code behind a value in a buffer is still
// compiled, and takes registers from the code round it (docs/ideas/mobile-shader-registers.md).
#ifndef CLOUDS_OFF
#define CLOUDS_OFF false
#endif

// The sun through the clouds past the cloud shadow map (WeatherMap3D bakes that map over 6 km round the camera; past
// it the ground lay in full sun under any overcast): from the cloud sky map's columns (32 km, the clouds' optical
// depth straight up in green and its height in blue), the column where the sun's ray from p_world reaches the
// clouds' height, its slant depth tau / sun.y, and the cloud's diffuse transmission 1 / (1 + 3/4 (1 - g) tau)
// (two-stream, g 0.85) as the near map stores it. A coarse far cloud shadow, as engines extend a cloud shadow map
// over a large extent at a low resolution. p_to_sun: world, toward the sun.
float cloud_far_sun(vec3 p_world, vec3 p_to_sun) {
	if (cloud_sky_data.info.x < 0.5 || p_to_sun.y < 0.02) {
		return 1.0;
	}
	vec2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		// Past the map (16 km out): the clouds' mean, from the map's last level (its alpha, the transmission straight
		// up, averaged; the depth averaged would darken scattered cloud as a deck).
		int last = textureQueryLevels(sampler2D(cloud_sky_texture, SAMPLER_LINEAR_CLAMP)) - 1;
		float t_up = texelFetch(sampler2D(cloud_sky_texture, SAMPLER_LINEAR_CLAMP), ivec2(0), last).a;
		return 1.0 / (1.0 + (1.0 / max(t_up, 1e-3) - 1.0) / p_to_sun.y);
	}
	float h = textureLod(sampler2D(cloud_sky_texture, SAMPLER_LINEAR_CLAMP), uv, 0.0).b;
	if (p_world.y >= h) {
		return 1.0;
	}
	vec2 q = (p_world.xz + p_to_sun.xz / p_to_sun.y * (h - p_world.y) - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
	float tau = textureLod(sampler2D(cloud_sky_texture, SAMPLER_LINEAR_CLAMP), clamp(q, vec2(0.0), vec2(1.0)), 0.0).g;
	return 1.0 / (1.0 + 0.75 * (1.0 - 0.85) * tau / p_to_sun.y);
}

// A directional light's projector at the view-space point p_vertex: projected along the light over a rect in its
// plane (light_storage.cpp), white outside it. For the weather's cloud map (alpha 254) the far cloud shadow past it:
// blended over the map's outer tenth, so the near map's detail holds where it reaches and no seam rings the camera.
vec3 directional_cloud_projector(uint p_index, vec3 p_vertex) {
	if (CLOUDS_OFF) {
		return vec3(1.0);
	}
	vec4 rect = directional_lights.data[p_index].projector_rect;
	if (rect == vec4(0.0)) {
		return vec3(1.0);
	}
	vec2 uv = vec2(dot(vec4(p_vertex, 1.0), directional_lights.data[p_index].projector_u), dot(vec4(p_vertex, 1.0), directional_lights.data[p_index].projector_v));
	// Clamped a little inside the rect: at its very edge the filter reads the atlas's neighbouring texels.
	vec4 proj = textureLod(sampler2D(decal_atlas_srgb, light_projector_sampler), clamp(uv, vec2(0.005), vec2(0.995)) * rect.zw + rect.xy, 0.0);
	bool inside = all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
	if (abs(proj.a * 255.0 - 254.0) >= 0.25) {
		return inside ? proj.rgb * proj.a : vec3(1.0); // not a cloud map
	}
	vec2 e = abs(uv * 2.0 - 1.0);
	float far_w = inside ? smoothstep(0.8, 1.0, max(e.x, e.y)) : 1.0;
	vec3 near = proj.rgb * proj.a;
	if (far_w <= 0.0) {
		return near;
	}
	vec4 v = vec4(p_vertex, 1.0);
	vec3 world = vec3(dot(scene_data_block.data.inv_view_matrix[0], v), dot(scene_data_block.data.inv_view_matrix[1], v), dot(scene_data_block.data.inv_view_matrix[2], v));
	vec3 d = directional_lights.data[p_index].direction;
	vec3 to_sun = normalize(vec3(dot(scene_data_block.data.inv_view_matrix[0].xyz, d), dot(scene_data_block.data.inv_view_matrix[1].xyz, d), dot(scene_data_block.data.inv_view_matrix[2].xyz, d)));
	return mix(near, vec3(cloud_far_sun(world, to_sun) * proj.a), far_w);
}

// The share of the clear sky's diffuse light reaching p_world through the clouds (WeatherMap3D's cloud sky map, a
// cloud ambient occlusion map): its hemisphere visibility, eased to 1 from p_ground (the height it is for: the
// camera's, as the path tracer takes it) up to the clouds'.
float cloud_sky_visibility(vec3 p_world, float p_ground) {
	vec2 uv = (p_world.xz - cloud_sky_data.rect.xy) * cloud_sky_data.rect.z;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return 1.0;
	}
	vec4 m = textureLod(sampler2D(cloud_sky_texture, SAMPLER_LINEAR_CLAMP), uv, 0.0);
	return mix(1.0, m.r, clamp((m.b - p_world.y) / max(m.b - p_ground, 1.0), 0.0, 1.0));
}

// The sky light's factor at p_world: the radiance map is the sky the camera sees, with the clouds over the camera
// already in it, so a surface takes its own visibility against the camera's (at most 1: a clear spot seen from under a
// cloud keeps the map's light). Under a cluster that the camera sees from the sun, the ground loses the blue sky light
// the cloud hides, as its sun is cut by the cloud shadow.
float cloud_sky_light(vec3 p_world, vec3 p_cam) {
	if (CLOUDS_OFF || cloud_sky_data.info.x < 0.5) {
		return 1.0;
	}
	return min(cloud_sky_visibility(p_world, p_cam.y) / max(cloud_sky_visibility(p_cam, p_cam.y), 0.02), 1.0);
}
