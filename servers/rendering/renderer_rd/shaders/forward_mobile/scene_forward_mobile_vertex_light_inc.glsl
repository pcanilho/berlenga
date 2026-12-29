// The sun's and the sky's light at a point, for a material that lights itself in vertex() (render mode
// sun_and_sky_in_vertex): thin things like hair, whose points are closer together than the light changes. The fragment
// stage then leaves both out. Zero where the fragment stage keeps its own: see sc_sky_in_vertex().

#if defined(SUN_AND_SKY_IN_VERTEX) && !defined(MODE_RENDER_DEPTH) && !defined(MODE_UNSHADED)

#include "../cloud_sky_inc.glsl"
#include "../smoke_shadow_inc.glsl"
#include "scene_forward_mobile_sun_inc.glsl"

// vertex_sun_direction(): toward the first directional light (world space), zero without one.
vec3 vertex_sun_direction() {
	return sun_direction();
}

// vertex_sun_light(world_position): the first directional light there, with its energy, shadow map, clouds and smoke.
vec3 vertex_sun_light(vec3 p_world) {
	if (sc_directional_lights(scene_data_block.data.directional_light_count) == 0u) {
		return vec3(0.0);
	}
	if (!bool(directional_lights.data[0].mask & instances.data[draw_call.instance_index].layer_mask)) {
		return vec3(0.0);
	}
	if (directional_lights.data[0].bake_mode == LIGHT_BAKE_STATIC && bool(instances.data[draw_call.instance_index].flags & INSTANCE_FLAGS_USE_LIGHTMAP)) {
		return vec3(0.0); // It is in the lightmap.
	}
	vec4 world = vec4(p_world, 1.0);
	vec3 vertex = vec3(dot(scene_data_block.data.view_matrix[0], world), dot(scene_data_block.data.view_matrix[1], world), dot(scene_data_block.data.view_matrix[2], world));
	return directional_lights.data[0].color * directional_lights.data[0].energy * sun_visibility(p_world) * (directional_volume_shadow(0u, vertex) * directional_smoke_shadow(0u, vertex));
}

vec3 vertex_sky_sample(vec3 p_world, vec3 p_direction, float p_lod) {
	vec3 direction = vec3(dot(scene_data_block.data.view_matrix[0].xyz, p_direction), dot(scene_data_block.data.view_matrix[1].xyz, p_direction), dot(scene_data_block.data.view_matrix[2].xyz, p_direction));
	direction = scene_data_block.data.radiance_inverse_xform * direction;
	vec2 uv = vec3_to_oct_with_border(direction, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
	float layer;
	float blend = modf(p_lod, layer);
	vec3 light = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(uv, layer), 0.0).rgb;
	if (blend > 0.0) {
		light = mix(light, textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(uv, layer + 1.0), 0.0).rgb, blend);
	}
#else
	vec3 light = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), uv, p_lod).rgb;
#endif
	vec3 camera = vec3(scene_data_block.data.inv_view_matrix[0].w, scene_data_block.data.inv_view_matrix[1].w, scene_data_block.data.inv_view_matrix[2].w);
	return light * (REFLECTION_MULTIPLIER * scene_data_block.data.IBL_exposure_normalization * cloud_sky_light(p_world, camera) * scene_data_block.data.ambient_light_color_energy.a);
}

// vertex_sky_light(world_position, normal): the environment's ambient light on a surface that faces normal (world space).
vec3 vertex_sky_light(vec3 p_world, vec3 p_normal) {
	if (!sc_sky_in_vertex() || !bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		return vec3(0.0);
	}
	vec3 light = scene_data_block.data.ambient_light_color_energy.rgb;
	if (sc_scene_use_ambient_cubemap()) {
		light = mix(light, vertex_sky_sample(p_world, p_normal, MAX_ROUGHNESS_LOD), scene_data_block.data.ambient_color_sky_mix);
	}
	return light;
}

// vertex_sky_reflection(world_position, direction, roughness): the environment's reflected light from direction (world
// space), blurred for roughness.
vec3 vertex_sky_reflection(vec3 p_world, vec3 p_direction, float p_roughness) {
	if (!sc_sky_in_vertex() || !sc_scene_use_reflection_cubemap()) {
		return vec3(0.0);
	}
	return vertex_sky_sample(p_world, p_direction, sqrt(p_roughness) * MAX_ROUGHNESS_LOD);
}

#else

vec3 vertex_sun_direction() {
	return vec3(0.0);
}

vec3 vertex_sun_light(vec3 p_world) {
	return vec3(0.0);
}

vec3 vertex_sky_light(vec3 p_world, vec3 p_normal) {
	return vec3(0.0);
}

vec3 vertex_sky_reflection(vec3 p_world, vec3 p_direction, float p_roughness) {
	return vec3(0.0);
}

#endif
