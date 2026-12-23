// Raindrop rings on water (docs/ideas/rain.md, step 1). One source for every water surface: the
// sea, lakes, pools and rivers (their ShaderMaterials), the ground's puddles (BaseMaterial3D) and the
// path tracer's twin of them (scene_raytracing_raygen.glsl includes this file; the C++ side reads it
// as rain_ripples_glsl.gen.h, servers/rendering/SCsub). Pure functions: the caller brings the rain.
//
// The impacts: Marshall and Palmer (1948) sizes, N(D) = 8000 exp(-L D) per m3 per mm with
// L = 4.1 R^-0.21 per mm, falling at Atlas, Srivastava and Sekhon's (1973) terminal speed
// v = 9.65 - 10.3 exp(-0.6 D) m/s, so the drops reaching a square metre each second between sizes
// D1 and D2 are the integral of N(D) v(D), in closed form below (about 3,000 above 0.5 mm at 10 mm/h).
//
// The rings, as measured: Craeye, Sobieski, Bliven and Guissard (1999, IEEE J. Oceanic Eng. 24(3)) imaged the rings of
// 2.2 and 2.8 mm drops at terminal speed on still water. Both sizes ring at the same wavenumber, 0.2 /mm (wavelength
// 3.1 cm); 0.8 s after impact the crest group is 11 to 13 cm out (0.15 m/s, the group speed), about 6 cm wide, and
// 0.1 mm high for 2.8 mm drops, 0.05 mm for 2.2 mm (the height goes as the drop's momentum to the 1.15th power, their
// two sizes' ratio). The ring's shape between its birth (the crown and stalk collapse, about 0.1 s after impact) and
// 1.75 s, where it is drawn out, is derived from linear theory with these measurements: see rain_ring_slope().
//
// Drawn as Lagarde's (2013, Remember Me) ring layers: a jittered grid per drop-size class where each
// cell runs one ring at a time, period its life, at a random phase. The rate sets how many cells are
// live; impacts beyond one ring per cell, and rings finer than the pixel (footprint, m; 0 = full
// detail, as the path tracer has), add their slope variance to the surface's roughness instead
// (Bruneton et al. 2010's split of resolved and unresolved slopes), so heavy rain dulls the
// reflections as it does on a real pond and no ring aliases.

uint rain_ring_hash(uint x) {
	x ^= x >> 16u;
	x *= 2146121005u;
	x ^= x >> 15u;
	x *= 2221713035u;
	x ^= x >> 16u;
	return x;
}

float rain_ring_rand(uint x) {
	return float(rain_ring_hash(x) >> 8u) * (1.0 / 16777216.0);
}

// Drops between p_d1 and p_d2 mm landing on a square metre each second at p_rate mm/h.
float rain_impact_flux(float p_rate, float p_d1, float p_d2) {
	if (p_rate <= 0.0) {
		return 0.0;
	}
	float lam = 4.1 * pow(max(p_rate, 0.01), -0.21);
	float l2 = lam + 0.6;
	float f = 9.65 * (exp(-lam * p_d1) - exp(-lam * p_d2)) / lam - 10.3 * (exp(-l2 * p_d1) - exp(-l2 * p_d2)) / l2;
	// Below the fit's floor (0.01 mm/h) the sizes stay the floor's and the impacts thin with the rate (RainFall3D's
	// drop_number_density): a storm's far tail, a ten-thousandth of a mm/h, rings a pond as little as it wets it.
	return max(8000.0 * f, 0.0) * clamp(p_rate / 0.01, 0.0, 1.0);
}

// The slope (dh/dx, dh/dz) of one ring p_age seconds old at offset p_d from its impact; p_slope its crest's slope at
// 0.8 s (Craeye et al. 1999's time) at their wavenumber 0.2 /mm, so its height there is p_slope / 200 m. Ripples finer
// than p_footprint (m) fade out.
//
// The shape is linear theory's: the Cauchy-Poisson problem on deep water with surface tension (Lamb 1932, 255; for a
// drop, Le Mehaute 1988, JFM 197), omega^2 = g k + (sigma / rho) k^3, from a sunk crater, a Gaussian 5 mm in radius at
// rest. The exact integral eta = int k F(k) cos(omega t) J0(k r) exp(-2 nu k^2 t) dk with that crater gives Craeye's
// measured ring: wavenumber 0.2 /mm and width 6 cm at 0.8 s (4 mm gives 0.25 /mm, 6 mm 0.18). The crest group rides
// the minimum group speed (0.178 m/s at k 144 /m), which is why every drop size rings at the same wavenumber; ahead of
// it run the short capillary ripples, faster the shorter they are, so the train gains crests as it spreads (Le
// Mehaute: "the number of rings increases with time and distance"). Its height is anchored to the measured 0.1 mm at
// 0.8 s; the energy that gives is 0.9% of a 2.8 mm drop's (Craeye measured about 2%).
// Evaluated in closed form within 10% of the integral (rms, 0.2 to 1.6 s): an Airy function at the minimum group
// speed (the uniform caustic; Ai fitted by a polynomial on [-2.5, 2.5]) blending into stationary phase on the
// capillary branch, whose wavenumber solves c_g(k) = r / t by Newton's method. Viscosity takes 2 nu k^2 (Lamb 348).
vec2 rain_ring_slope(vec2 p_d, float p_age, float p_life, float p_slope, float p_footprint) {
	const float KS = 144.386; // the wavenumber of minimum group speed (/m)
	const float WS = 40.442; // its frequency (rad/s)
	const float CGM = 0.177576; // the minimum group speed (m/s)
	const float TS = 7.28e-5; // sigma / rho (m^3/s^2), water at 20 C
	const float NU = 1.0e-6; // kinematic viscosity (m^2/s)
	float r = length(p_d);
	float t = max(p_age, 0.02);
	float L = pow(2.70005e-6 * t, 1.0 / 3.0); // the caustic's width: (t / 2 d3omega/dk3)^(1/3) at KS (m)
	float z = (r - CGM * t) / L;
	if (z < -2.5 || r > 0.42 * t + 0.01 || r > 0.46) {
		return vec2(0.0); // behind the caustic (Ai decays) or past the fastest ripple the crater makes (exp < 1e-4)
	}
	float h = p_slope * (1.0 / 200.0) * smoothstep(0.0, 0.1, p_age) * (1.0 - smoothstep(0.7, 1.0, p_age / p_life)) * smoothstep(0.003, 0.008, r) * (1.0 - smoothstep(0.38, 0.46, r));
	float b = smoothstep(0.0, 2.0, z);
	float d = 0.0;
	if (b < 1.0) {
		float zp = min(z, 2.5);
		float ai = 0.354995 + zp * (0.259747 + zp * (0.000301007 + zp * (-0.0613815 + zp * (-0.0220143 + zp * (0.00141119 + zp * (0.00220988 + zp * (0.000178149 + zp * -5.54858e-05)))))));
		float aid = 0.259747 + zp * (0.000602014 + zp * (-0.184145 + zp * (-0.0880572 + zp * (0.00705595 + zp * (0.0132593 + zp * (0.00124704 + zp * -0.000443886))))));
		float th = KS * r - WS * t - 0.7853982;
		float aa = 0.0121449 / (L * sqrt(r)) * exp(-2.0 * NU * KS * KS * t);
		d += (1.0 - b) * aa * (aid / L * cos(th) - KS * ai * sin(th));
	}
	if (b > 0.0) {
		float u = max(r / t, CGM * 1.0001);
		float k = max(u * u / (2.25 * TS), 1.3 * KS);
		for (int i = 0; i < 3; i++) {
			float wi = sqrt(9.81 * k + TS * k * k * k);
			float cgi = (9.81 + 3.0 * TS * k * k) / (2.0 * wi);
			k = max(k - (cgi - u) / max(3.0 * TS * k / wi - cgi * cgi / wi, 1e-9), 1.02 * KS);
		}
		float w = sqrt(9.81 * k + TS * k * k * k);
		float cg = (9.81 + 3.0 * TS * k * k) / (2.0 * w);
		float w2 = max(3.0 * TS * k / w - cg * cg / w, 1e-9);
		float ac = 4.59333e-4 * sqrt(k / (r * t * w2)) * exp(-k * k * (6.25e-6 + 2.0 * NU * t));
		float wl = 6.2831853 / k;
		d -= b * ac * k * sin(k * r - w * t - 1.5707963) * (1.0 - smoothstep(0.3 * wl, wl, p_footprint));
	}
	return h * d * p_d / max(r, 1e-4);
}

// One size class: cells p_cell wide, rings living p_life seconds, p_live of the cells live per period.
vec2 rain_ring_layer(vec2 p_xz, float p_time, float p_cell, float p_life, float p_slope, float p_live, float p_footprint, uint p_seed) {
	vec2 g = p_xz / p_cell;
	ivec2 c0 = ivec2(floor(g));
	vec2 acc = vec2(0.0);
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			ivec2 c = c0 + ivec2(i, j);
			uint h = rain_ring_hash((uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ p_seed);
			float u = p_time / p_life + rain_ring_rand(h);
			float period = floor(u);
			uint h2 = rain_ring_hash(h ^ (uint(int(period)) * 83492791u));
			if (rain_ring_rand(h2) >= p_live) {
				continue;
			}
			// The impact inside the middle 70% of its cell, so a ring never reaches past the 3 x 3 block.
			vec2 centre = (vec2(c) + 0.15 + 0.7 * vec2(rain_ring_rand(h2 + 1u), rain_ring_rand(h2 + 2u))) * p_cell;
			float age = (u - period) * p_life;
			acc += rain_ring_slope(p_xz - centre, age, p_life, p_slope * (0.6 + 0.8 * rain_ring_rand(h2 + 3u)), p_footprint);
		}
	}
	return acc;
}

// Rings from rain at p_rate mm/h (liquid) at world p_xz and time p_time (s): (dh/dx, dh/dz, the slope
// variance left to the roughness). Five classes of drop, 0.5-1, 1-2, 2-3, 3-4 and 4-8 mm, each at its mean
// Marshall-Palmer size at 10 mm/h (0.73, 1.34, 2.32, 3.31 and 4.40 mm). Crest slope k h at 0.8 s: h from Craeye's
// 0.1 mm at 2.8 mm by momentum (D^3 v)^1.15 (their two sizes' ratio; Le Mehaute's theory has the first power, within
// 20% here): 0.0003, 0.0048, 0.047, 0.19 and 0.56 mm. The large drops are few (at 10 mm/h about 12 3-4 mm impacts and 1
// 4-8 mm impact per square metre each second, against 130 of 2-3 mm) but their rings are 4 to 12 times taller than
// the 2-3 mm drops': they are the rings one sees on a pond in rain, so they keep their own classes rather than
// vanish into a mean size. The 0.5-1 mm rings (under a micrometre) are left to the roughness only. The cell (0.41 m)
// holds the whole train, which is faded out from 0.38 to 0.46 m, inside the 3 x 3 cells around the point (1.15 cells
// from any impact); the variance constant is the ring's integral of slope squared over area and life (numerically,
// at unit crest slope), times the mean square of the 0.6 to 1.4 size spread.
vec3 rain_ripples(vec2 p_xz, float p_time, float p_rate, float p_footprint) {
	if (p_rate < 0.01) {
		return vec3(0.0);
	}
	vec3 r = vec3(0.0);
	for (int i = 0; i < 5; i++) {
		float d1 = i == 0 ? 0.5 : (i == 1 ? 1.0 : (i == 2 ? 2.0 : (i == 3 ? 3.0 : 4.0)));
		float d2 = i == 0 ? 1.0 : (i == 1 ? 2.0 : (i == 2 ? 3.0 : (i == 3 ? 4.0 : 8.0)));
		const float life = 1.75;
		const float wl = 0.0314;
		float s0 = i == 0 ? 6.3e-5 : (i == 1 ? 9.7e-4 : (i == 2 ? 0.0095 : (i == 3 ? 0.0385 : 0.112)));
		const float cell = 0.41;
		const float kappa = 0.0425;
		float flux = rain_impact_flux(p_rate, d1, d2);
		float n = flux * cell * cell * life; // impacts per cell and period
		float variance = flux * s0 * s0 * kappa * 1.0533;
		float shown = i == 0 ? 0.0 : 1.0 - smoothstep(0.3 * wl, wl, p_footprint);
		float live = min(n, 1.0);
		r.z += variance * ((1.0 - shown) + shown * max(n - 1.0, 0.0) / max(n, 1e-6));
		if (shown > 0.01 && live > 1e-4) {
			r.xy += shown * rain_ring_layer(p_xz, p_time, cell, life, s0, live, p_footprint, uint(i + 1) * 2654435761u);
		}
	}
	return r;
}

// A footstep, a wheel or a dropped stone in shallow standing water (docs/ideas/rain.md, step 7): one impact
// p_impact = (x, z, age s, amplitude; 1 a walker's step). A sole slapping into a puddle sends out a short train of
// waves from its edge. In water a centimetre deep their wavelength (about 4 cm) sits where gravity and surface tension
// both matter, with depth: w^2 = (g k + sigma k^3 / rho) tanh(k h) (Lamb 1932, 267), about 0.26 m/s at h = 1 cm,
// so the train's front leaves the sole's edge (8 cm) at that speed. The train is wider than a raindrop's packet
// (a sole is not a point) and spreads as it travels; its height falls with the square root of its radius and with
// damping in the shallow layer (Lighthill 1978), over its 1.6 s life. Finer than the pixel (p_footprint, m) it fades.
vec2 water_impact_ripple(vec2 p_xz, vec4 p_impact, float p_footprint) {
	const float life = 1.6;
	const float wl = 0.04;
	const float r0 = 0.08;
	float age = p_impact.z;
	if (p_impact.w <= 0.0 || age < 0.0 || age >= life) {
		return vec2(0.0);
	}
	vec2 d = p_xz - p_impact.xy;
	float r = length(d);
	float front = r0 + 0.26 * age;
	float sig = wl * (1.2 + 2.0 * age / life);
	float x = r - front;
	if (abs(x) > 3.0 * sig) {
		return vec2(0.0);
	}
	float k = 6.2831853 / wl;
	float u = 1.0 - age / life;
	float g = u * u * sqrt(r0 / (r0 + 0.26 * age));
	float shown = 1.0 - smoothstep(0.3 * wl, wl, p_footprint);
	float s = 0.3 * p_impact.w * shown * g * (-sin(k * x) - 2.0 * x / (k * sig * sig) * cos(k * x)) * exp(-x * x / (sig * sig));
	return s * d / max(r, 1e-4);
}

// Wet darkening (Lekner and Dorf 1988, Appl. Opt. 27, 1278): light the wet surface scatters back meets the water's
// surface from below, and a share p of it is reflected back down to be absorbed again. For a dry albedo a, the wet one
// is a (1 - p) / (1 - p a) (their eq. 1; the film's own front reflection is the BRDF's specular). p = 0.475 for water
// (their eq. 9, isotropic light, n 1.333). Dark materials darken more in proportion: 0.6 goes to 0.44, 0.2 to 0.12.
// It matches Angstrom's (1925) measured dry and wet sand (0.182 to 0.091; this gives 0.105) and black mould (0.141
// to 0.084; 0.079). The share of the surface the water wets: porosity from 0.5 up wets through; below, a waxy or
// hydrophobic face beads instead (not measured: a mapping, docs/ideas/param-audit-valence.md).
vec3 rain_wet_albedo(vec3 p_albedo) {
	return p_albedo * 0.525 / (1.0 - 0.475 * p_albedo);
}

float rain_wet_share(float p_porosity, float p_metallic) {
	return (1.0 - p_metallic) * smoothstep(0.0, 0.5, p_porosity);
}

// A roughness that also carries p_variance of unresolved slope (Beckmann alpha^2 = 2 sigma^2, added to
// the surface's own alpha^2; alpha is roughness squared).
float rain_ripple_roughness(float p_roughness, float p_variance) {
	float a = p_roughness * p_roughness;
	return sqrt(sqrt(a * a + 2.0 * p_variance));
}

// Share of precipitation that falls as rain (Jennings et al. 2018; WeatherMap3D::rain_fraction()).
float rain_liquid_share(float p_celsius, float p_humidity) {
	float e = -10.04 + 1.41 * p_celsius + 0.09 * clamp(p_humidity, 0.0, 1.0) * 100.0;
	return 1.0 - 1.0 / (1.0 + exp(clamp(e, -60.0, 60.0)));
}

// The same under a warm layer aloft (WeatherMap3D::liquid_share()): p_height m above the map's ground, the warm nose's
// peak (C, 1 or less: none) and its base (m above the ground). The snow it melts reaches the ground as rain unless a
// deep cold layer under it refreezes the drops to ice pellets (Bourgouin 2000).
float rain_liquid_share_nose(float p_celsius, float p_humidity, float p_height, float p_nose_celsius, float p_nose_base) {
	float plain = rain_liquid_share(p_celsius, p_humidity);
	if (p_nose_celsius <= 1.0) {
		return plain;
	}
	float x = min((p_nose_celsius - 1.0) / 2.0, 1.0);
	float melt = x * x * (3.0 - 2.0 * x);
	if (p_height >= p_nose_base) {
		return max(plain, melt);
	}
	float pa = 9.81 * 1000.0 * log(1.0 + 0.5 * p_nose_celsius / 273.15);
	float na = p_celsius < 0.0 ? 9.81 * (p_nose_base - p_height) * -log(1.0 + 0.5 * p_celsius / 273.15) : 0.0;
	float stays = 46.0 + 0.66 * pa;
	float pellets = 66.0 + 0.66 * pa;
	return max(plain, melt * (1.0 - clamp((na - stays) / (pellets - stays), 0.0, 1.0)));
}

// Water beaded on a wet leaf (docs/ideas/rain.md, step 5). A waxy leaf is hydrophobic: rain stands on it as drops
// rather than a film (contact angles of 90 to 150 degrees on most leaves; Wang et al. 2014's survey), so a wet leaf
// shows small bright caps, not a darker blade. Lagarde (2013, "Water drop 4a") draws them as a drop texture; here a
// jittered 3D grid of 5 mm cells round p_world, each holding at most one drop (contact radius 0.6 to 1.3 mm, inside
// its cell) with probability rising with p_wet. Returns the slope to add to the normal (world, in the surface's
// plane) and the share of the point the drop covers. Finer than the pixel (p_footprint, m; 0 for full detail) the
// caps fade to their mean cover, which the caller turns into a glossier surface.
vec4 rain_surface_beads(vec3 p_world, vec3 p_normal, float p_wet, float p_footprint) {
	if (p_wet <= 0.01) {
		return vec4(0.0);
	}
	const float cell = 0.005;
	vec3 g = p_world / cell;
	ivec3 c = ivec3(floor(g));
	uint h = rain_ring_hash((uint(c.x) * 73856093u) ^ (uint(c.y) * 19349663u) ^ (uint(c.z) * 83492791u));
	float mean_cover = 0.35 * p_wet;
	if (rain_ring_rand(h) > 0.6 * p_wet) {
		return vec4(0.0, 0.0, 0.0, 0.0);
	}
	vec3 centre = (vec3(c) + 0.3 + 0.4 * vec3(rain_ring_rand(h + 1u), rain_ring_rand(h + 2u), rain_ring_rand(h + 3u))) * cell;
	float radius = mix(0.0006, 0.0013, rain_ring_rand(h + 4u));
	vec3 d = p_world - centre;
	d -= p_normal * dot(d, p_normal);
	float r = length(d) / radius;
	float shown = 1.0 - smoothstep(0.5 * radius, 2.0 * radius, p_footprint);
	if (r >= 1.0 || shown <= 0.0) {
		return vec4(0.0, 0.0, 0.0, mean_cover * (1.0 - shown));
	}
	// A spherical cap with a contact angle of about 100 degrees: its slope rises to vertical at the rim.
	vec3 slope = d / radius * (1.0 / sqrt(max(1.0 - r * r, 0.02)));
	return vec4(slope * shown, mix(mean_cover, 1.0, shown));
}

// A body's own water (docs/ideas/wet-skin.md; PhysXSkinWetness3D, instance uniform slot 15): x the drops the rain left
// on it (0..1), y the world height it has been under water up to, z that band's water (0..1). Below the line, which
// wavers by a centimetre or so as a real waterline does, the band's water; above it, the rain's.
float body_wet_at(vec4 p_body, vec3 p_world) {
	float line = p_body.y + 0.008 * sin(p_world.x * 31.0 + 1.7 * sin(p_world.z * 23.0)) + 0.005 * sin(p_world.z * 71.0 + p_world.x * 13.0);
	float band = p_body.z * (1.0 - smoothstep(line - 0.01, line, p_world.y));
	return clamp(max(p_body.x, band), 0.0, 1.0);
}

// Rain caught by a face (docs/ideas/engine-gaps-from-game.md, A; docs/ideas/rain.md, step 7). The rain falls slanted
// by the wind, so its flux is a vector: R straight down (mm/h on level ground) and, across, the wind-driven rain of
// ISO 15927-3 (Lacy 1965; Blocken and Carmeliet 2004), (2/9) U R^(8/9) mm/h on a face square to a wind of U m/s
// (the airfield index: the free catch, before a building's own wall factor). A face catches the flux it turns
// into, so a level roof catches R, a windward wall the driven rain, a leeward wall and an underside nothing, and a
// slope leaning into the wind more than R. Canopy drip falls straight down. Pure: the caller brings the weather.
// p_normal: the face's world normal (unit, outward). p_rain: liquid rain (mm/h). p_drip: canopy drip (mm/h).
// p_wind: the 10 m wind (m/s, world xz, the way it blows). p_film: the weather's surface film there (0..1: how long
// the rain has been at it). Returns x the catch (mm/h on the face), y the film, zw the wind's push on a drop along
// the face (world xz, in units of the drop's weight).
vec4 rain_surface_catch(vec3 p_normal, float p_rain, float p_drip, vec2 p_wind, float p_film) {
	float rain = max(p_rain, 0.0);
	float across = rain > 0.0 ? (2.0 / 9.0) * pow(rain, 8.0 / 9.0) : 0.0;
	float c = max(p_normal.y * rain - across * dot(p_normal.xz, p_wind), 0.0) + max(p_drip, 0.0) * max(p_normal.y, 0.0);
	// The push: drag on a sessile drop of about 3 mm (0.5 rho Cd A u^2 with Cd about 1, A about 7 mm2) over its
	// weight (about 0.14 mN) is 0.03 u^2; the air at the face moves at about 0.6 of the 10 m wind (the log profile a
	// few metres up, slowed further against the face), so 0.011 U^2 along the face's own plane.
	vec3 w = vec3(p_wind.x, 0.0, p_wind.y);
	w -= p_normal * dot(w, p_normal);
	vec2 push = 0.011 * w.xz * length(w);
	float pl = length(push);
	push *= pl > 3.0 ? 3.0 / pl : 1.0;
	return vec4(c, clamp(p_film, 0.0, 1.0), push);
}

// The way water runs on a face: gravity along the face plus the wind's push (rain_surface_catch().zw), in the face's
// plane. Not normalised: its length is the drive (1 down a vertical face in still air, 0 on a level one).
vec3 rain_surface_fall_line(vec3 p_normal, vec2 p_push) {
	vec3 f = vec3(p_push.x, -1.0, p_push.y);
	return f - p_normal * dot(f, p_normal);
}

// Rain running down a wall in streaks (docs/ideas/engine-gaps-from-game.md, A): a falling film gathers into
// rivulets where the face's dirt and joints lead it (its roll waves, Kapitza 1948, are centimetres apart and not
// drawn). Each 4.5 cm column of the face holds one streak, 1 to 4 cm wide, meandering a little as it runs (a falling
// rivulet's meander, wavelength 0.3 to 0.9 m) along the fall line (rain_surface_fall_line(): the wind leans it), with
// a thin sheet between. Fixed per face, as Kaneda et al. (1993) keep each runner on the bed of the glass's
// affinity. Returns the share of the face the water covers (0.4 between streaks, 1 in one); finer than the pixel
// (p_footprint, m; 0 = full detail, as the path tracer has) the streaks fade to their mean.
float rain_wall_streaks(vec3 p_world, vec3 p_normal, vec2 p_push, float p_footprint) {
	vec2 th = vec2(p_normal.z, -p_normal.x);
	float tl = length(th);
	if (tl < 1e-3) {
		return 0.4;
	}
	vec3 t = vec3(th.x, 0.0, th.y) / tl;
	vec3 f = rain_surface_fall_line(p_normal, p_push);
	float lean = clamp(dot(f, t) / max(-f.y, 0.2), -2.0, 2.0);
	float s = dot(p_world, t) + lean * p_world.y;
	// Parallel faces apart from each other get their own streaks (the plane's offset, per half metre).
	uint plane = uint(int(floor(dot(p_world, p_normal) * 2.0 + 0.5)) + 32768) * 2654435761u;
	const float cw = 0.045;
	float c = floor(s / cw);
	float a = 0.0;
	for (int j = -1; j <= 1; j++) {
		float cj = c + float(j);
		uint h = rain_ring_hash(uint(int(cj) + 1048576) ^ plane);
		float x0 = (cj + 0.2 + 0.6 * rain_ring_rand(h)) * cw;
		float width = mix(0.009, 0.039, rain_ring_rand(h + 1u));
		float strength = mix(0.35, 1.0, rain_ring_rand(h + 2u));
		float amp = mix(0.004, 0.023, rain_ring_rand(h + 3u));
		float lam = mix(0.31, 0.94, rain_ring_rand(h + 4u));
		float xc = x0 + amp * sin(6.2831853 * (p_world.y / lam + rain_ring_rand(h + 5u)));
		float d = (s - xc) / width;
		a = max(a, exp(-d * d) * strength);
	}
	a = mix(a, 0.55, smoothstep(0.012, 0.05, p_footprint));
	return 0.4 + 0.6 * a;
}

// The wetness of a face from the rain it catches (rain_surface_catch(), p_rain): on walls and steep faces the
// running water shows in streaks by the catch (wet right through from 4 mm/h, as the wall film's scale), a face
// out of the rain keeps a third of the ground's film (splash and damp air); level faces keep the ground's film
// (p_wet). p_running scales the running water (the material's wetness amount, less what a wiper took).
float rain_surface_wetness(float p_wet, float p_running, vec3 p_normal, vec4 p_rain, float p_streaks) {
	float wall = 1.0 - smoothstep(0.2, 0.7, p_normal.y);
	if (wall <= 0.0) {
		return p_wet;
	}
	float running = clamp(p_rain.x / 4.0, 0.0, 1.0) * p_running;
	return mix(p_wet, max(running * p_streaks, 0.35 * p_wet), wall);
}

// Water standing on a built surface (docs/ideas/engine-gaps-from-game.md, B; Lagarde 2012, "Water drop 2a", accumulated
// water): the weather's pooled water (WeatherMap3D's puddle, mm above what the surface film holds, filled by the rain
// and emptied by drainage and evaporation) stands on a face up to what its hollows hold: the depression storage of
// paved and roof surfaces, D = 0.071 mm / sqrt(S) for a slope S (m/m), at least 0.002 (Wallingford Procedure, as
// InfoWorks ICM and TU Delft's Hydrology 8.1 give it; WeatherMap3D::depression_storage()). 1.6 mm on the flattest
// paving, 0.5 mm at a 2 % fall, 0.12 mm at 20 degrees; the rest runs off. Returns the water's depth over the face's
// mean (mm); the caller's relief (heightmap, AO) decides where it lies, filling the lowest first.
float rain_surface_puddle(vec3 p_normal, float p_puddle_mm) {
	if (p_normal.y <= 0.0) {
		return 0.0;
	}
	float slope = sqrt(max(1.0 - p_normal.y * p_normal.y, 0.0)) / p_normal.y;
	return min(max(p_puddle_mm, 0.0), 0.071 / sqrt(max(slope, 0.002)));
}

// Rain on glass (docs/ideas/rain.md, step 7.4): drops and runners on a window or a windscreen, raster and path
// tracer alike. Glass is partly wetting: a drop sits as a spherical cap with a contact angle of about 40 to 60
// degrees (clean float glass, weathered), held by contact-angle hysteresis until gravity along the pane beats it,
// which for water on glass is a drop of about 2 to 3 mm (Bond number about 0.6 at the critical size; Furmidge 1962).
// Two layers of sessile drops: fine ones from the impacts (0.4 to 1.1 mm) renewed as rain keeps landing, and
// larger ones grown by coalescence while the pane stays wet (1.2 to 2.4 mm). Runners: a drop past the critical
// size slides down the fall line in jerks (stick-slip between pinning sites, so the path kinks; Kaneda, Yuasa and
// Nishita 1993 lay the same paths on a cell grid of the glass's affinity), the wind leaning it
// (rain_surface_fall_line()). Its wake is a thread that breaks into a row of beads (Rayleigh-Plateau: fastest
// growing at about 9 thread radii, so beads about 4.5 thread widths apart) and its path is swept clear of the fine
// drops. p_rain: weather_surface_rain() (x catch mm/h, y film, zw push). p_wipe: the share of the water a wiper took.
// p_footprint: the pixel's size (m; 0 = full detail, as the path tracer has); finer features fade to their mean
// cover, which r_mist returns with the drops too small to draw (the caller roughens the glass with it).
// Returns xyz the water surface's slope (world, in the face's plane: the drop's normal is normalize(n - slope)) and
// w the share of the point under water.
float rain_glass_noise(float p_x, uint p_seed) {
	float i = floor(p_x);
	float f = p_x - i;
	float a = rain_ring_rand(rain_ring_hash(uint(int(i)) * 2654435761u ^ p_seed)) * 2.0 - 1.0;
	float b = rain_ring_rand(rain_ring_hash(uint(int(i) + 1) * 2654435761u ^ p_seed)) * 2.0 - 1.0;
	return mix(a, b, f * f * (3.0 - 2.0 * f));
}

// A cap of contact radius p_r at offset p_d (in the face's frame), contact angle about 50 degrees: (slope u, v, cover).
vec3 rain_glass_cap(vec2 p_d, float p_r, float p_footprint) {
	float rho = length(p_d);
	float shown = 1.0 - smoothstep(0.5 * p_r, 2.0 * p_r, p_footprint);
	if (rho >= p_r || shown <= 0.0) {
		return vec3(0.0);
	}
	float rs = p_r / 0.766; // the sphere's radius: r / sin(50 degrees)
	vec2 slope = p_d / sqrt(max(rs * rs - rho * rho, 1e-12));
	return vec3(slope * shown, shown);
}

vec4 rain_glass(vec3 p_world, vec3 p_normal, vec4 p_rain, float p_time, float p_wipe, float p_footprint, out float r_mist) {
	r_mist = 0.0;
	float rain = max(p_rain.x, 0.0);
	float film = clamp(p_rain.y, 0.0, 1.0);
	if (rain <= 0.0 && film <= 0.02) {
		return vec4(0.0);
	}
	// The face's frame: v down its slope (gravity alone, so the drops stay put when the wind turns), u across.
	vec3 down = vec3(0.0, -1.0, 0.0) - p_normal * -p_normal.y;
	float tilt = length(down);
	vec3 vax = tilt > 0.05 ? down / tilt : normalize(cross(p_normal, abs(p_normal.x) < 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.0, 1.0)));
	vec3 uax = cross(p_normal, vax);
	vec2 q = vec2(dot(p_world, uax), dot(p_world, vax));
	float keep = 1.0 - clamp(p_wipe, 0.0, 1.0);
	vec2 slope = vec2(0.0);
	float cover = 0.0;

	// Runners, first: their paths sweep the fine drops away.
	float swept = 0.0;
	float run_rate = clamp(rain / 12.0, 0.0, 1.0) * smoothstep(0.3, 0.7, tilt) * keep;
	if (run_rate > 0.0) {
		vec3 fl = rain_surface_fall_line(p_normal, p_rain.zw);
		float fu = dot(fl, uax);
		float fv = max(dot(fl, vax), 0.2);
		float lean = clamp(fu / fv, -2.0, 2.0);
		const float col_w = 0.035;
		const float seg = 0.5;
		float us = q.x - lean * q.y;
		float col = floor(us / col_w);
		uint hc = rain_ring_hash(uint(int(col)) * 73856093u ^ 1540483477u);
		for (int k = 0; k < 2; k++) {
			float sj = floor(q.y / seg) - float(k);
			uint h = rain_ring_hash(hc ^ (uint(int(sj)) * 19349663u));
			if (rain_ring_rand(h) >= run_rate) {
				continue;
			}
			// One runner at a time in this column's segment, every period seconds; it slides seg * 1.6 then is gone.
			float period = mix(9.0, 3.0, run_rate) * (0.7 + 0.6 * rain_ring_rand(h + 1u));
			float u = p_time / period + rain_ring_rand(h + 2u);
			float life = floor(u);
			uint hl = rain_ring_hash(h ^ (uint(int(life)) * 83492791u));
			float age = (u - life) * period;
			float speed = mix(0.06, 0.16, rain_ring_rand(hl)) * sqrt(tilt) * length(fl);
			float jerks = mix(2.0, 5.0, rain_ring_rand(hl + 1u));
			float qa = age * jerks;
			float travel = speed / jerks * (floor(qa) + smoothstep(0.5, 1.0, fract(qa)));
			float v0 = (sj + 0.3 * rain_ring_rand(hl + 2u)) * seg;
			float vh = v0 + min(travel, 1.6 * seg);
			if (q.y > vh + 0.004 || q.y < v0) {
				continue;
			}
			// Its path: kinks where it pinned (pinning sites about 1 cm apart), within its column.
			uint hp = hl + 3u;
			float xc = (col + 0.5 + 0.22 * rain_glass_noise(q.y / 0.012, hp) + 0.08 * rain_glass_noise(q.y / 0.004, hp + 7u)) * col_w;
			float du = us - xc;
			// The head: a drop at the critical size.
			float rh = mix(0.0016, 0.0024, rain_ring_rand(hl + 4u));
			vec3 head = rain_glass_cap(vec2(du, (q.y - vh) * 0.8), rh, p_footprint);
			// The wake: a thin thread just behind the head, beads further up (they stay; older ones dry smaller).
			float behind = vh - q.y;
			float tw = 0.00045;
			float bead_l = 9.0 * tw;
			float bi = floor(behind / bead_l);
			uint hb = rain_ring_hash(hl ^ (uint(int(bi)) * 2246822519u));
			float bead_r = tw * mix(1.3, 2.2, rain_ring_rand(hb)) * (1.0 - 0.5 * smoothstep(0.0, seg, behind));
			vec2 bead_c = vec2(0.25 * tw * (rain_ring_rand(hb + 1u) * 2.0 - 1.0), (bi + 0.5 + 0.3 * (rain_ring_rand(hb + 2u) - 0.5)) * bead_l);
			vec3 wake = behind > 3.0 * rh && rain_ring_rand(hb + 3u) < 0.8 ? rain_glass_cap(vec2(du, behind) - bead_c, bead_r, p_footprint) : vec3(0.0);
			if (behind > 0.0 && behind <= 3.0 * rh) {
				// The thread: a cylinder cap across, flat along.
				float x = du / tw;
				float sh = 1.0 - smoothstep(0.5 * tw, 2.0 * tw, p_footprint);
				if (abs(x) < 1.0) {
					wake = vec3(x / sqrt(max(1.0 - x * x, 0.04)) * 0.8 * sh, 0.0, sh);
				}
			}
			vec3 r = head.z > 0.0 ? head : wake;
			slope += r.xy;
			cover = max(cover, r.z);
			if (behind > -rh && abs(du) < 1.5 * rh) {
				swept = max(swept, 1.0 - smoothstep(0.0, 1.6 * seg, behind));
			}
		}
	}

	// Sessile drops: fine ones from the impacts, bigger ones grown while the pane stays wet. A cell holds one drop
	// inside its middle 60%, renewed when rain lands on it again.
	float wet = max(1.0 - exp(-rain / 3.0), 0.7 * film) * keep;
	for (int i = 0; i < 2; i++) {
		float cell = i == 0 ? 0.0038 : 0.0085;
		float occ = (i == 0 ? 0.75 : 0.45 * smoothstep(0.15, 0.7, film + 0.3 * smoothstep(2.0, 10.0, rain))) * wet * (1.0 - swept);
		vec2 g = q / cell;
		vec2 c = floor(g);
		uint h = rain_ring_hash((uint(int(c.x)) * 73856093u) ^ (uint(int(c.y)) * 19349663u) ^ uint(i + 11) * 2654435761u);
		// The fine layer renews with the impact rate (a few seconds a cell in steady rain); the big drops stay.
		float renew = i == 0 && rain > 0.0 ? mix(12.0, 2.5, clamp(rain / 15.0, 0.0, 1.0)) : 1e6;
		float u = p_time / renew + rain_ring_rand(h);
		uint h2 = rain_ring_hash(h ^ (uint(int(floor(u))) * 83492791u));
		float mean = occ * (i == 0 ? 0.13 : 0.2); // the share of a cell a drop covers, on average
		r_mist += mean * smoothstep(0.5 * cell * 0.1, cell * 0.5, p_footprint); // the drops too fine for the pixel
		if (rain_ring_rand(h2) >= occ) {
			continue;
		}
		float rd = i == 0 ? mix(0.0004, 0.0011, rain_ring_rand(h2 + 1u)) : mix(0.0012, 0.0024, rain_ring_rand(h2 + 1u));
		vec2 centre = (c + 0.2 + 0.6 * vec2(rain_ring_rand(h2 + 2u), rain_ring_rand(h2 + 3u))) * cell;
		vec2 d = q - centre;
		// Gravity sags a drop on a slope: its lower edge fuller than its upper.
		d.y *= d.y > 0.0 ? mix(1.0, 0.8, tilt) : 1.0;
		vec3 r = rain_glass_cap(d, rd, p_footprint);
		if (r.z > cover) {
			slope = r.xy;
			cover = r.z;
		}
	}
	// Mist: drops finer than a tenth of a millimetre between the drawn ones, which the runners and the wiper clear.
	r_mist = clamp(r_mist + 0.5 * smoothstep(0.0, 6.0, rain) * (1.0 - swept) * keep, 0.0, 1.0);
	return vec4(slope.x * uax + slope.y * vax, cover);
}


// Standing water on a built surface (docs/ideas/rain.md, step 7.3; Lagarde 2013, "Water drop 3b"): the relief its
// pooled water fills, 0 at the lowest point and 1 at the highest. Paving, tarmac and roofs settle into broad shallow
// hollows a metre or more across, with smaller dips between joints and stones; puddles gather in the broad ones
// first. Two octaves of value noise at 2.6 and 0.8 m and a third at 0.25 m, so no two puddles repeat.
float rain_standing_noise(vec2 p_x, uint p_seed) {
	vec2 i = floor(p_x);
	vec2 f = p_x - i;
	f = f * f * (3.0 - 2.0 * f);
	uint hx = uint(int(i.x)) * 73856093u;
	uint hz = uint(int(i.y)) * 19349663u;
	float a = rain_ring_rand(rain_ring_hash(hx ^ hz ^ p_seed));
	float b = rain_ring_rand(rain_ring_hash((hx + 73856093u) ^ hz ^ p_seed));
	float c = rain_ring_rand(rain_ring_hash(hx ^ (hz + 19349663u) ^ p_seed));
	float d = rain_ring_rand(rain_ring_hash((hx + 73856093u) ^ (hz + 19349663u) ^ p_seed));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float rain_standing_relief(vec2 p_xz) {
	float r = 0.6 * rain_standing_noise(p_xz / 2.6, 1757159915u) + 0.3 * rain_standing_noise(p_xz / 0.8, 48610963u) + 0.1 * rain_standing_noise(p_xz / 0.25, 2524612763u);
	return clamp((r - 0.2) / 0.6, 0.0, 1.0);
}

// The share of the point under standing water: p_mm of water above the relief's lowest point (the weather's puddle,
// weather_surface_puddle()), the point p_relief (0..1) up a relief p_relief_mm deep. The shore eases over 0.3 mm, or
// over the relief the pixel spans (p_footprint, m; the relief's finest octave is 0.25 m) so it never aliases.
float rain_standing_cover(float p_mm, float p_relief, float p_relief_mm, float p_footprint) {
	float depth = p_mm - p_relief * max(p_relief_mm, 0.1);
	float edge = max(0.3, p_relief_mm * p_footprint / 0.25);
	return smoothstep(-0.5 * edge, 0.5 * edge, depth);
}
