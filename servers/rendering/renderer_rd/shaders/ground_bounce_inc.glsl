// GROUND_BOUNCE: the light the ground round a surface reflects onto it, for a surface that knows how much of its
// hemisphere the ground fills (TerrainMaterial3D, from its horizons). Ambient light from the sky alone leaves a face
// turned to the ground black. The ground is taken as level and diffuse, lit by the sky and the sun it sees, the sun's
// share shadowed as the sky's is: Patry 2021 ("Real-Time Samurai Cinema", SIGGRAPH Advances), its bounced sky
// visibility and the sun reflected in an imaginary ground plane.
// p_reflect: GROUND_BOUNCE.rgb. p_sun: GROUND_SUN. p_sky_map: the ambient light comes from the sky's radiance map.
// p_sky_scale: what the surface's own sky light is scaled by. Returns the ground's radiance.
vec3 ground_radiance(vec3 p_reflect, float p_sun, vec3 p_vertex, uint p_directional_count, bool p_sky_map, float p_sky_scale) {
	vec3 up = vec3(scene_data_block.data.view_matrix[0].y, scene_data_block.data.view_matrix[1].y, scene_data_block.data.view_matrix[2].y);
	vec3 lit = vec3(0.0);
	if (bool(scene_data_block.data.flags & SCENE_DATA_FLAGS_USE_AMBIENT_LIGHT)) {
		lit = scene_data_block.data.ambient_light_color_energy.rgb;
		if (p_sky_map) {
			// One direction for the whole frame: the radiance map's roughest level, straight up.
			vec3 dir = scene_data_block.data.radiance_inverse_xform * up;
			vec2 uv = vec3_to_oct_with_border(dir, vec2(scene_data_block.data.radiance_border_size, 1.0 - scene_data_block.data.radiance_border_size * 2.0));
#ifdef USE_RADIANCE_OCTMAP_ARRAY
			vec3 sky = textureLod(sampler2DArray(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), vec3(uv, MAX_ROUGHNESS_LOD), 0.0).rgb;
#else
			vec3 sky = textureLod(sampler2D(radiance_octmap, DEFAULT_SAMPLER_LINEAR_WITH_MIPMAPS_CLAMP), uv, MAX_ROUGHNESS_LOD).rgb;
#endif
			lit = mix(lit, sky * p_sky_scale, scene_data_block.data.ambient_color_sky_mix);
		}
	}
	{
		vec3 sun = vec3(0.0);
		for (uint i = 0u; i < p_directional_count; i++) {
			float c = dot(up, directional_lights.data[i].direction);
			if (c > 0.0) {
				sun += directional_lights.data[i].color * directional_lights.data[i].energy * directional_cloud_projector(i, p_vertex) * (i == 0u ? c * p_sun : c); // as SUN_SHADOW, the first light's
			}
		}
		lit += sun / 3.14159265;
	}
	return p_reflect * lit;
}

// The share of a reflection that meets the ground, not the sky. p_ref_y: the mirror direction's height (world up),
// p_fill: the share of the hemisphere the ground fills. A mirror sees the one or the other, the roughest lobe the
// whole hemisphere.
float ground_reflection_share(float p_ref_y, float p_roughness, float p_fill) {
	return mix(1.0 - smoothstep(-0.1, 0.1, p_ref_y), p_fill, p_roughness * p_roughness);
}
