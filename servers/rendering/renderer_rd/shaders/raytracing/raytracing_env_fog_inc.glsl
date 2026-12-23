// Environment fog (fog_inc.glsl) for ray tracing stages: the callbacks fog_process()
// needs, read from the light buffer and the sky's radiance map. Raygen uses it to take a
// bounce segment's fog back out of what the radiance cache learns
// (raytracing_radiance_cache_inc.glsl); hit stages for every segment's fog.
//
// Required before this file: scene_data_inc.glsl, raytracing_lights_inc.glsl (lights_get,
// rt_light_buffer) and radiance_octmap_sample().

vec3 fog_get_directional_color(uint index) {
	return lights_get(index).emission;
}

vec3 fog_get_directional_direction(uint index) {
	vec3 world_dir = -normalize(rt_light_buffer[index].position);
	mat3 view_rot = transpose(mat3(
			scene_data_block.data.view_matrix[0].xyz,
			scene_data_block.data.view_matrix[1].xyz,
			scene_data_block.data.view_matrix[2].xyz));
	return view_rot * world_dir;
}

#define FOG_HAS_RADIANCE

vec3 fog_sample_radiance(vec3 vertex, float mip_level) {
	vec3 cube_view = scene_data_block.data.radiance_inverse_xform * vertex;
	vec2 border = vec2(scene_data_block.data.radiance_border_size,
			1.0 - scene_data_block.data.radiance_border_size * 2.0);
	vec2 cube_uv = vec3_to_oct_with_border(cube_view, border);
	// mip_level is a normalized roughness (0..1); radiance_octmap_sample maps it
	// onto the prefiltered roughness array layers.
	return radiance_octmap_sample(cube_uv, mip_level);
}

#include "../fog_inc.glsl"

// Analytic environment fog from the camera to a world point, as premultiplied in-scatter and
// transmittance (rt_fog_at() without the camera segment's froxel fog). A bounce segment's fog
// is this at the segment's end.
vec4 rt_env_fog_at(vec3 p_world) {
	mat4 view_mat = transpose(mat4(
			scene_data_block.data.view_matrix[0],
			scene_data_block.data.view_matrix[1],
			scene_data_block.data.view_matrix[2],
			vec4(0.0, 0.0, 0.0, 1.0)));
	vec4 fog = fog_process(scene_data_block.data, (view_mat * vec4(p_world, 1.0)).xyz);
	return vec4(fog.rgb * fog.a, 1.0 - fog.a);
}
