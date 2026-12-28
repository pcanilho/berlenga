// A cloud slab marched in segments (docs/ideas/async-sky.md): each of REPROJECTION_SEGMENTS invocations marches its
// stretch of the ray from transmittance 1 and writes premultiplied light and 1 - transmittance; the last adds the
// sky behind. The engine composites them front to back. Raster passes march the whole ray (one segment).
shader_type sky;
render_mode use_half_res_pass, use_quarter_res_pass, half_res_reprojection;

uniform sampler2D noise_tex : repeat_enable, filter_linear_mipmap;
uniform vec3 tint = vec3(0.25, 0.45, 0.9);
uniform float density = 0.004;
uniform float cover = 1.0; // 0: a clear sky
uniform float time_scale = 1.0;
uniform float drift = 0.0; // m, how far the wind has carried the clouds along x
uniform bool show_cost = false; // the steps marched, summed over the segments: R = steps / 192

const int STEPS = 48;
const float BASE = 1500.0;
const float TOP = 3000.0;

// One segment's march (a helper, so segment_front_transmittance() is proved callable outside sky()).
vec4 march_segment(vec3 dir, vec3 eye, float t0, float dt, int first, int last, out float depth, out int steps) {
	vec3 light = vec3(0.0);
	float tr = 1.0;
	depth = 0.0;
	steps = 0;
	// Hidden from the start (the segments in front are already opaque): nothing to march.
	if (segment_front_transmittance(1.0) < 0.003) {
		return vec4(light, tr);
	}
	for (int i = first; i < last; i++) {
		steps++;
		float t = t0 + (float(i) + 0.5) * dt;
		vec3 p = eye + dir * t;
		p.x -= drift;
		float hf = (p.y - BASE) / (TOP - BASE);
		float n = textureLod(noise_tex, p.xz * 0.00012 + vec2(TIME * 0.01 * time_scale, 0.0), 0.0).r;
		float n2 = textureLod(noise_tex, p.xz * 0.0007 + vec2(hf * 0.3, 0.0), 0.0).r;
		float dens = max(n - 0.5 + 0.25 * n2 - 0.6 * abs(hf - 0.4) - (1.0 - cover), 0.0) * density;
		if (dens > 0.0) {
			float a = 1.0 - exp(-dens * dt);
			light += tr * a * mix(vec3(0.35, 0.37, 0.42), vec3(1.0, 0.97, 0.92), clamp(hf + 0.3, 0.0, 1.0));
			if (depth == 0.0 && tr < 0.9) {
				depth = t;
			}
			tr *= 1.0 - a;
			// Early ray termination, across segments: the segments in front hide this one too.
			if (tr * segment_front_transmittance(tr) < 0.003) {
				break;
			}
		}
	}
	return vec4(light, tr);
}

void sky() {
	vec3 sky_col = tint * (0.4 + 0.6 * clamp(EYEDIR.y, 0.0, 1.0));
	if (AT_QUARTER_RES_PASS) {
		COLOR = sky_col;
	} else if (AT_HALF_RES_PASS) {
		float h = max(EYEDIR.y, 0.04);
		float t0 = BASE / h;
		float dt = (TOP / h - t0) / float(STEPS);
		int first = int(REPROJECTION_SEGMENT) * STEPS / int(REPROJECTION_SEGMENTS);
		int last = (int(REPROJECTION_SEGMENT) + 1) * STEPS / int(REPROJECTION_SEGMENTS);
		float depth;
		int steps;
		vec4 m = march_segment(EYEDIR, vec3(POSITION.x, 0.0, POSITION.z), t0, dt, first, last, depth, steps);
		vec3 light = m.rgb;
		float tr = m.a;
		if (int(REPROJECTION_SEGMENT) == int(REPROJECTION_SEGMENTS) - 1) {
			light += tr * sky_col;
			tr = 0.0;
		}
		COLOR = light;
		ALPHA = 1.0 - tr;
		REPROJECTION_DEPTH = depth;
		if (show_cost) {
			COLOR = vec3(float(steps) / 192.0, 0.0, 0.0);
			ALPHA = 0.0;
		}
	} else {
		COLOR = HALF_RES_COLOR.rgb;
	}
}
