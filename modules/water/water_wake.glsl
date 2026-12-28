#[compute]
#version 450

// Moving wake grid (PhysXWaterWake3D): a small ripple simulation that
// travels with a boat. The grid is fixed to the water, not the boat: when
// the boat has moved whole cells, each step reads its state from `shift`
// cells over (the window slides; the waves stay where they were made), with
// still water entering at the leading edge. Same damped wave equation as the
// shore ripple grid (water_ripple.glsl), at one wave speed, with an
// absorbing band around the border so waves fade out instead of reflecting
// back at the boat. Sources pull the surface down toward a hull-shaped dip.
//
// Foam rides along in the same state: churned in by the sources (a bow
// wave, a propeller) and by steep wake waves, fading over its persistence.
// It stays where it was made on the water, like the waves.
//
// Dispersive mode (PhysXWaterWake3D.dispersive, eWave): the waves are not
// stepped here but in Fourier space (water_wake_modes.glsl), where each
// wavelength travels at its own deep-water speed. This shader then runs
// twice a step: pass 1 slides the state, churns the foam, finds the hull's
// dip and packs (h - dip, v) for the FFT; pass 2 unpacks the stepped field,
// damps the border band and does the breaking and slope foam. The hull is a
// pressure patch: the surface oscillates about its dip instead of being
// pulled into it, which is what leaves the Kelvin pattern behind a moving
// hull. State then holds (h, v, foam, propeller foam): v the height's rate.
//
// A dispersive step may cover several physics ticks (a drawn frame's). The
// dip then moves in a straight line in time, T(t) = T0 + T' t, from the
// first tick's to the last's: h = T(t), h' = T' solves the forced wave
// exactly for every wavelength, so pass 1 takes (T(start), T') off the field
// and pass 2 puts (T(end), T') back. Foam is churned in tick by tick.

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(set = 0, binding = 0, std140) uniform Params {
	ivec4 grid; // x cells per side, y physics ticks in this step (1 for the wave equation), zw shift (cells, this step)
	vec4 wave; // x wave coefficient c^2 dt^2 / dx^2, y damping * dt, z border damping * dt, w border width (cells); dt is a tick's everywhere
	vec4 cell; // x cell size (m), y source pull rate (0..1 per step), zw origin (world xz of cell 0's corner)
	vec4 foam; // x foam kept per tick, y dt (s), z wave slope that starts foaming, w foam per second per unit of slope past it
	vec4 track; // world xz of the hull's bow (xy) and stern (zw) at the last tick: foam is pushed out from this line
	vec4 spread; // x outward push speed (m/s), y distance it fades out over (m), z hull half-beam (m), w the hull's deepest dip (m): sets how high a crest may stand
	vec4 prof_a; // hull_profile: the half-beam as a fraction of z at 8 stations bow -> stern (negative = none: a box)
	vec4 prof_b;
};

// The hull's half-beam at `tl` along it (0 bow, 1 stern): spread.z × its profile there (a tapered bow / stern).
float half_beam_at(float tl) {
	if (prof_a.x < 0.0) {
		return spread.z;
	}
	float st[8] = float[8](prof_a.x, prof_a.y, prof_a.z, prof_a.w, prof_b.x, prof_b.y, prof_b.z, prof_b.w);
	float u = clamp(tl, 0.0, 1.0) * 7.0;
	int i0 = int(floor(u));
	int i1 = min(i0 + 1, 7);
	return spread.z * mix(st[i0], st[i1], u - float(i0));
}

layout(set = 0, binding = 1, std430) restrict readonly buffer StateIn {
	vec4 state_in[]; // h, h_prev, hull foam (pushed out sideways), propeller foam (stays put)
};
layout(set = 0, binding = 2, std430) restrict writeonly buffer StateOut {
	vec4 state_out[];
};
// Two vec4 per tick, MAX_TICKS of them: (world xz of the hull's bow, of its stern), (hull foam per second at the bow, first
// source, sources, unused). Then two vec4 per source: (world x, world z, radius, depth m), (foam per second, drifts (1) or
// stays put (0), unused...).
layout(set = 0, binding = 3, std430) restrict readonly buffer Sources {
	vec4 sources[];
};
#define MAX_TICKS 8 // WaterWakeSolverGPU::MAX_TICKS
layout(set = 0, binding = 4, rgba16f) uniform restrict writeonly image2D height_tex; // r height (m), g hull foam, b propeller foam (0..1)
// Dispersive mode: the field for the FFT, (h - dip, v); pass 2 reads it back transformed twice (N^2 conj).
layout(set = 0, binding = 5, std430) restrict buffer Spec {
	vec2 spec[];
};

layout(push_constant, std430) uniform Pc {
	ivec4 pass; // x 0 wave equation, 1 dispersive before the FFT, 2 dispersive after it
};

int n() {
	return grid.x;
}

vec4 read_state(ivec2 c) {
	// Shifted read: this step's cell c was cell c + shift last step.
	ivec2 s = c + grid.zw;
	if (s.x < 0 || s.y < 0 || s.x >= n() || s.y >= n()) {
		return vec4(0.0); // still water entering the window
	}
	return state_in[s.y * n() + s.x];
}

// Foam at a fractional cell position (last step's state, shifted), bilinear.
float read_foam(vec2 p) {
	vec2 f = p - 0.5;
	ivec2 i = ivec2(floor(f));
	vec2 t = f - vec2(i);
	float a = mix(read_state(i).z, read_state(i + ivec2(1, 0)).z, t.x);
	float b = mix(read_state(i + ivec2(0, 1)).z, read_state(i + ivec2(1, 1)).z, t.x);
	return mix(a, b, t.y);
}

// Dispersive pass 2: the stepped field back from the FFT; the border band,
// breaking and slope foam, then the state and the height texture.
float post_h(ivec2 c) {
	c = clamp(c, ivec2(0), ivec2(n() - 1));
	vec2 z = spec[c.y * n() + c.x];
	return z.x / float(n() * n()) + state_in[c.y * n() + c.x].y;
}

void post_pass(ivec2 c) {
	vec4 mid = state_in[c.y * n() + c.x]; // (rest height's rate, rest height, foam, propeller foam)
	vec2 z = spec[c.y * n() + c.x] / float(n() * n());
	float hn = z.x + mid.y;
	float v = mid.x - z.y; // (conjugated by the mode pass)
	int edge = min(min(c.x, c.y), min(n() - 1 - c.x, n() - 1 - c.y));
	float b = clamp(1.0 - float(edge) / max(wave.w, 1.0), 0.0, 1.0);
	float ticks = float(grid.y);
	float keep = pow(1.0 - min(wave.z * b * b, 0.9), ticks);
	hn *= keep;
	v *= keep;
	float f = mid.z;
	float crest_limit = max(spread.w * 4.0, 0.3);
	float over = abs(hn) - crest_limit;
	if (over > 0.0) {
		float left = pow(0.25, ticks); // a quarter a tick, the rest into foam
		f += over * (1.0 - left) / 0.75;
		hn = sign(hn) * (crest_limit + over * left);
		v *= left;
	}
	float hr = post_h(c + ivec2(1, 0));
	float hl = post_h(c - ivec2(1, 0));
	float hu = post_h(c + ivec2(0, 1));
	float hd = post_h(c - ivec2(0, 1));
	float slope = length(vec2(hr - hl, hu - hd)) / (2.0 * cell.x);
	f += max(slope - foam.z, 0.0) * foam.w * foam.y * ticks;
	f = clamp(f, 0.0, 1.0) * (1.0 - b);
	float pf = clamp(mid.w, 0.0, 1.0) * (1.0 - b);
	state_out[c.y * n() + c.x] = vec4(hn, v, f, pf);
	imageStore(height_tex, c, vec4(hn, f, pf, 0.0));
}

// The dip the hull rests in at a tick (m, 0 or less), and how firmly it is held there (0..1).
vec2 dip_at(vec2 xz, int tick) {
	vec2 r = vec2(0.0);
	int first = int(sources[tick * 2 + 1].y);
	int count = int(sources[tick * 2 + 1].z);
	for (int i = first; i < first + count; i++) {
		vec4 s = sources[(MAX_TICKS + i) * 2];
		float t = length(xz - s.xy) / max(s.z, 1e-4);
		if (t < 2.2 && s.w > 0.0) {
			float w = exp(-pow(t * 1.1, 6.0));
			r = vec2(min(r.x, -s.w * w), max(r.y, w));
		}
	}
	return r;
}

// What one tick churns in here: x the hull's foam, y the propeller's.
vec2 churn_at(vec2 xz, int tick) {
	vec4 hull = sources[tick * 2];
	vec4 info = sources[tick * 2 + 1];
	// Where this cell is along the hull's line (0 bow, 1 stern, past 1 behind
	// it) and its sideways offset from that line, extended behind the boat.
	vec2 ab = hull.zw - hull.xy;
	float tl = dot(xz - hull.xy, ab) / max(dot(ab, ab), 1e-6);
	float dist = length(xz - (hull.xy + ab * tl));
	// The hull pushes the water it displaces aside and churns foam into it
	// along its sides: a band just outside the hull from bow to stern,
	// heaviest at the bow. None ahead of the bow, behind the stern or under
	// the hull (foam left there would stay on the water once the hull had
	// passed), which leaves the water between the two side bands clear; the
	// propeller's band runs down the middle on its own.
	float beside = smoothstep(-0.1, 0.05, tl) * (1.0 - smoothstep(0.85, 1.0, tl));
	float hb = half_beam_at(tl); // (a tapered hull: the bands follow its sides, meeting at the stem)
	float band = exp(-pow((dist - 1.15 * hb) / max(0.3 * spread.z, 0.05), 2.0));
	vec2 r = vec2(info.x * mix(1.0, 0.3, clamp(tl, 0.0, 1.0)) * beside * band * smoothstep(0.8 * hb, hb, dist), 0.0);
	int first = int(info.y);
	int count = int(info.z);
	for (int i = first; i < first + count; i++) {
		// Foam-only (a propeller, landed spray): churned in across a disk, no dip -- either drifting out with the
		// hull's foam or staying put.
		vec4 s = sources[(MAX_TICKS + i) * 2];
		float t = length(xz - s.xy) / max(s.z, 1e-4);
		if (t < 2.2 && s.w <= 0.0) {
			vec4 sf = sources[(MAX_TICKS + i) * 2 + 1];
			float w = exp(-pow(t * 1.1, 6.0));
			r += sf.y > 0.5 ? vec2(sf.x * w, 0.0) : vec2(0.0, sf.x * w);
		}
	}
	return r;
}

void main() {
	ivec2 c = ivec2(gl_GlobalInvocationID.xy);
	if (c.x >= n() || c.y >= n()) {
		return;
	}
	if (pass.x == 2) {
		post_pass(c);
		return;
	}
	vec4 st = read_state(c);
	float h = st.x;
	float hp = st.y;
	// Neighbors; the grid edge reads still water (the absorbing band has
	// already taken the waves out by then).
	float hr = read_state(c + ivec2(1, 0)).x;
	float hl = read_state(c - ivec2(1, 0)).x;
	float hu = read_state(c + ivec2(0, 1)).x;
	float hd = read_state(c - ivec2(0, 1)).x;
	float flux = wave.x * (hr + hl + hu + hd - 4.0 * h);

	// Absorbing border: damping ramps up toward the edge.
	int edge = min(min(c.x, c.y), min(n() - 1 - c.x, n() - 1 - c.y));
	float b = clamp(1.0 - float(edge) / max(wave.w, 1.0), 0.0, 1.0);
	float a = min(wave.y + wave.z * b * b, 0.9);
	float hn = h * (2.0 - a) - hp * (1.0 - a) + flux;

	vec2 xz = cell.zw + (vec2(c) + 0.5) * cell.x;
	// Foam is pushed out sideways from the hull's line, strongest near it:
	// read it from where it was a moment ago, nearer the line. Sideways
	// only, so it peels off in two bands instead of fanning out behind.
	int ticks = grid.y;
	float f = st.z;
	if (spread.x > 0.0) {
		vec2 ab = track.zw - track.xy;
		vec2 away = xz - (track.xy + ab * (dot(xz - track.xy, ab) / max(dot(ab, ab), 1e-6)));
		float dist = length(away);
		if (dist > 1e-3) {
			float push = spread.x * foam.y * float(ticks) * exp(-dist / max(spread.y, 0.1));
			f = read_foam((xz - away / dist * push - cell.zw) / cell.x);
		}
	}
	float pf = st.w; // propeller foam: not pushed
	for (int i = 0; i < ticks; i++) {
		vec2 churned = churn_at(xz, i) * foam.y;
		f = min(f, 1.0) * foam.x + churned.x;
		pf = min(pf, 1.0) * foam.x + churned.y;
	}
	// Sources: a soft hull-shaped dip each source pulls the surface toward,
	// weighted so the pull vanishes away from them (see water_ripple.glsl
	// for why the weight matters).
	vec2 rest = dip_at(xz, ticks - 1);
	if (pass.x == 1) {
		// The hull's dip is where the surface rests (a pressure head): the
		// FFT steps h about it. Foam is done here; the slope foam after.
		// A tick's dip stands for its middle, so the line runs half a tick past both.
		float rate = ticks > 1 ? (rest.x - dip_at(xz, 0).x) / (float(ticks - 1) * foam.y) : 0.0;
		float end = rest.x + rate * 0.5 * foam.y;
		state_out[c.y * n() + c.x] = vec4(rate, end, clamp(f, 0.0, 1.0), pf);
		spec[c.y * n() + c.x] = vec2(h - (end - rate * float(ticks) * foam.y), hp - rate);
		return;
	}
	float target = rest.x;
	float weight = rest.y;
	hn += (target - hn) * weight * cell.y;

	// Breaking: a wave can't stand more than a few hull dips high -- past that it
	// breaks, its height going into foam. The sim is otherwise linear, and a hull
	// circling at speed focuses its wake onto the circle's centre lap after lap
	// (a jetski piled a +2 m spike there).
	float crest_limit = max(spread.w * 4.0, 0.3);
	float over = abs(hn) - crest_limit;
	if (over > 0.0) {
		f += over;
		hn = sign(hn) * (crest_limit + over * 0.25);
	}

	// Steep wake waves break into foam.
	float slope = length(vec2(hr - hl, hu - hd)) / (2.0 * cell.x);
	f += max(slope - foam.z, 0.0) * foam.w * foam.y;
	f = clamp(f, 0.0, 1.0) * (1.0 - b); // none in the absorbing band
	pf = clamp(pf, 0.0, 1.0) * (1.0 - b);

	state_out[c.y * n() + c.x] = vec4(hn, h, f, pf);
	imageStore(height_tex, c, vec4(hn, f, pf, 0.0));
}
