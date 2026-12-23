// A sky that uses what the compute variant must reproduce: the quarter and half resolution passes, the half
// resolution reprojection with REPROJECTION_DEPTH, implicit-LOD texture reads and derivatives of EYEDIR, FRAGCOORD.
shader_type sky;
render_mode use_half_res_pass, use_quarter_res_pass, half_res_reprojection;

uniform float time_scale = 1.0; // 0: a still sky (the --pt A/B)
uniform sampler2D noise_tex : repeat_enable, filter_linear_mipmap;
uniform vec3 tint = vec3(0.25, 0.45, 0.9);

void sky() {
	if (AT_QUARTER_RES_PASS) {
		COLOR = tint * (0.4 + 0.6 * clamp(EYEDIR.y, 0.0, 1.0)) + texture(noise_tex, SKY_COORDS * 4.0).rgb * 0.1;
	} else if (AT_HALF_RES_PASS) {
		float h = max(EYEDIR.y, 0.04);
		vec2 uv = EYEDIR.xz / h * 0.15 + vec2(TIME * time_scale * 0.01, 0.0);
		float n = texture(noise_tex, uv).r;
		float cover = smoothstep(0.45, 0.75, n);
		// A derivative term, so a wrong quad layout shows.
		float edge = clamp(length(vec2(dFdx(EYEDIR.x), dFdy(EYEDIR.y))) * 200.0, 0.0, 1.0);
		COLOR = vec3(0.9, 0.88, 0.85) * cover + vec3(edge * 0.05) + vec3(fract(FRAGCOORD.x * 0.5) * 0.01);
		ALPHA = cover;
		REPROJECTION_DEPTH = 2000.0 / h;
	} else {
		COLOR = mix(QUARTER_RES_COLOR.rgb, HALF_RES_COLOR.rgb, HALF_RES_COLOR.a);
	}
}
