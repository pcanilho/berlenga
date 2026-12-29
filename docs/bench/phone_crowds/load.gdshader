shader_type canvas_item;
// The same work every frame, whatever else is drawn (main.gd, _add_load()).

uniform int rounds = 20;

void fragment() {
	vec2 z = UV;
	for (int i = 0; i < rounds; i++) {
		z = fract(sin(vec2(dot(z, vec2(12.9, 78.2)), dot(z, vec2(39.3, 11.1)))) * 43.7);
	}
	COLOR = vec4(z, 0.0, 1.0);
}
