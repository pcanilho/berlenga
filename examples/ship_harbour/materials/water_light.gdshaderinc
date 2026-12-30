// The sunlight the sea mirrors (its reflected_light_enabled): what BaseMaterial3D.get_water_light_shader_code() returns.
global uniform sampler2D water_light_map : filter_linear_mipmap, repeat_enable;
global uniform vec4 water_light_ray; // xyz the way still water mirrors the sunlight, w the water's level (m)
global uniform vec4 water_light_sun_light; // rgb the sun's light, w the share of it the water mirrors
global uniform vec4 water_light_bounds; // where the water is: xy its middle (world xz), zw half its size
global uniform vec4 water_light_crest; // x how high the waves reach over the level (m)

// The sunlight mirrored by water onto a point with a normal (both in world space): times the albedo, it is EMISSION.
vec3 water_light(vec3 p_world, vec3 p_normal) {
	if (water_light_sun_light.w <= 0.0) {
		return vec3(0.0);
	}
	float height = p_world.y - water_light_ray.w;
	vec2 from = p_world.xz - water_light_ray.xz * (height / water_light_ray.y);
	// The map repeats every 8 m, turned so that it does not line up with walls along the axes. Read before the returns
	// that differ from pixel to pixel: its mip level comes from the neighbours.
	vec4 thrown = texture(water_light_map, vec2(0.1 * from.x - 0.075 * from.y, 0.075 * from.x + 0.1 * from.y));
	float facing = -dot(p_normal, water_light_ray.xyz);
	vec2 off = abs(from - water_light_bounds.xy);
	if (height <= 0.0 || facing <= 0.0 || off.x > water_light_bounds.z || off.y > water_light_bounds.w) {
		return vec3(0.0);
	}
	// Its channels lie 0.25, 0.71, 2 and 5.7 m over the water; nearer to it and farther off the light evens out.
	float at = log2(height * 4.0) * (2.0 / 3.0);
	vec4 share = clamp(1.0 - abs(vec4(0.0, 1.0, 2.0, 3.0) - at), 0.0, 1.0);
	share.x = at < 0.0 ? height * 4.0 : share.x;
	share.w = at > 3.0 ? 5.6569 / height : share.w;
	float light = dot(thrown, share) + water_light_sun_light.w * (1.0 - dot(share, vec4(1.0)));
	// Is the sun seen from there? Asked where its ray passes the crests, or waves would shade the water they are part of.
	vec3 lit = vec3(from.x, water_light_ray.w, from.y) + vec3(-water_light_ray.x, water_light_ray.y, -water_light_ray.z) * (water_light_crest.x / water_light_ray.y);
	return water_light_sun_light.rgb * (light * facing) * sun_visibility_off_screen(lit);
}
