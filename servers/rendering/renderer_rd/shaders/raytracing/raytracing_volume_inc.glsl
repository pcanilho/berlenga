// Path traced sparse volumes: simulated gas (smoke, steam, fire) the path tracer scatters,
// absorbs and emits in, on every ray type. The grid is a sparse block atlas in the layout of
// NVIDIA Flow (a 3D density atlas plus a hash table of block locations), published each frame by
// whatever simulates it (RTVolumes in render_raytracing_volumes.h).
//
// Estimators (Hofmann, Hasselgren, Clarberg, Munkberg, "Interactive Path Tracing and Reconstruction
// of Sparse Volumes", NVIDIA, 2024):
// - free flight: delta tracking (Woodcock) against a majorant, emission collected at every real and
//   null collision;
// - transmittance on shadow rays: ratio tracking (Novak, Selle, Jarosz, "Residual Ratio Tracking for
//   Estimating Attenuation in Participating Media", 2014), Russian roulette below 0.1;
// - scattering: Henyey-Greenstein phase function.
// The majorants are local: each block of the sparse atlas has its own (its densest texel, raytracing_volume_majorants.glsl),
// and so has each dense box, so thin and empty gas is crossed a block at a time (Yue et al., "Unbiased, Adaptive
// Stochastic Sampling for Rendering Inhomogeneous Participating Media", 2010; pbr-book 4ed 11.4, "Majorant Grids";
// docs/ideas/pt-gas-steps.md).
//
// Units: the shader works in meters; the atlas and table are in the simulation's units
// (units_per_meter).

#ifndef RT_VOLUME_INC
#define RT_VOLUME_INC

struct RTVolumeParams {
	uvec4 level[10]; // NvFlowSparseLevelParams of the density level
	vec4 world_min; // xyz: simulation units; w: units per meter
	vec4 world_max; // xyz: simulation units; w: 1 when a volume is present
	vec4 block_size; // xyz: block size (simulation units); w: layer index
	vec4 medium; // x: extinction per meter at density 1; y: albedo; z: HG g; w: density majorant
	vec4 emission; // x: emission scale (radiance per heat ramp unit); y: 1 / temperature range; z: 1 when emissive, 2 when a proxy light carries its lighting (emission seen after a diffuse bounce is dropped); w: dense box count (0: the sparse atlas)
	vec4 heat_ramp[8]; // rgb: emitted color along the temperature range; dense boxes: x: box i's densest texel
	vec4 smoke_color; // rgb: scattering color
	vec4 shimmer; // heat shimmer (rt_volume_bend): x: kelvin per temperature unit (0: off), y: air kelvin, z: sub-grid turbulence, w: time (s)
};

layout(set = 0, binding = 47) uniform texture3D rt_volume_density; // r: temperature, a: smoke
layout(set = 0, binding = 48, std430) restrict readonly buffer RTVolumeTable {
	uint rt_volume_table[];
};
layout(set = 0, binding = 49, std430) restrict readonly buffer RTVolumeParamsBuffer {
	RTVolumeParams rt_volume;
	float rt_volume_block_max[]; // the densest smoke texel of each block, by its location's index (sparse atlas only)
};

#define RTV_BLOCK_DIM_BITS (rt_volume.level[1].xyz)
#define RTV_TABLE_DIM_LESS_ONE (rt_volume.level[2].xyz)
#define RTV_TABLE_DIM_BITS_X (rt_volume.level[3].x)
#define RTV_TABLE_DIM_BITS_XY (rt_volume.level[3].y)
#define RTV_LOCATION_OFFSET (rt_volume.level[3].w)
#define RTV_BLOCK_LEVEL_OFFSET_GLOBAL (rt_volume.level[4].z)
#define RTV_DIM_INV (uintBitsToFloat(rt_volume.level[7].xyz))
#define RTV_NUM_LOCATIONS (rt_volume.level[1].w)
#define RTV_NO_BLOCK 0xFFFFFFFFu
#ifndef RT_GAS_WALK
#define RT_GAS_WALK 0
#endif

bool rt_volume_enabled() {
	if (RT_SCENE_ELIDES(RT_FLAG_SCENE_NO_VOLUME)) {
		return false;
	}
	return rt_volume.world_max.w > 0.5;
}

// The block at a location (NvFlowShader.hlsli's sparse lookup).
uint rt_volume_location_to_block(ivec4 p_loc) {
	uvec3 bucket = uvec3(p_loc.xyz) & RTV_TABLE_DIM_LESS_ONE;
	uint bucket1d = (bucket.z << RTV_TABLE_DIM_BITS_XY) | (bucket.y << RTV_TABLE_DIM_BITS_X) | bucket.x;
	uint range_begin = rt_volume_table[(bucket1d << 1u) + 0u];
	uint range_end = rt_volume_table[(bucket1d << 1u) + 1u];
	// A valid bucket never runs past the live locations (Flow's own readers test the index against numLocations),
	// nor past the table. Bounded here so a table that does not match these params (a buffer reused under the trace)
	// cannot keep a ray tracing dispatch looping for billions of steps until the device is lost.
	uint table_locations = uint(rt_volume_table.length()) > RTV_LOCATION_OFFSET ? (uint(rt_volume_table.length()) - RTV_LOCATION_OFFSET) >> 2u : 0u;
	range_end = min(range_end, min(RTV_NUM_LOCATIONS, table_locations));
	uint found = RTV_NO_BLOCK;
	for (uint b = range_begin; b < range_end && found == RTV_NO_BLOCK; b++) {
		uint i = (b << 2u) + RTV_LOCATION_OFFSET;
		if (int(rt_volume_table[i + 0u]) == p_loc.x && int(rt_volume_table[i + 1u]) == p_loc.y && int(rt_volume_table[i + 2u]) == p_loc.z && int(rt_volume_table[i + 3u]) == p_loc.w) {
			found = b;
		}
	}
	return found;
}

// One block lookup remembered: consecutive samples along a ray mostly share a block.
struct RTVolumeAccessor {
	ivec4 location;
	ivec3 offset; // virtual cell -> atlas texel
	bool valid;
};

RTVolumeAccessor rt_volume_accessor() {
	RTVolumeAccessor a;
	a.location = ivec4(0x40000000);
	a.offset = ivec3(0);
	a.valid = false;
	return a;
}

// Block p_block at p_loc: whether it holds gas, and its virtual cells' offset to atlas texels.
bool rt_volume_block_offset(uint p_block, ivec3 p_loc, out ivec3 r_offset) {
	uint v = rt_volume_table[p_block + RTV_BLOCK_LEVEL_OFFSET_GLOBAL];
	ivec3 base = ivec3(int((v << 1u) | 1u) & 0xFFF, int((v >> 10u) | 1u) & 0x7FF, int((v >> 20u) | 1u) & 0x7FF);
	r_offset = base - (p_loc << ivec3(RTV_BLOCK_DIM_BITS));
	return (v >> 31u) != 0u;
}

void rt_volume_accessor_update(inout RTVolumeAccessor a, ivec4 p_loc) {
	if (p_loc == a.location) {
		return;
	}
	a.location = p_loc;
	uint b = rt_volume_location_to_block(p_loc);
	a.valid = b != RTV_NO_BLOCK && rt_volume_block_offset(b, p_loc.xyz, a.offset);
}

// Dense boxes (RTDenseVolumes: waterfall mist), instead of the sparse atlas when emission.w holds a
// box count: box i is level[2i] (min corner in meters, meters per texel) and level[2i + 1] (texels,
// first atlas slice), its densest texel heat_ramp[i].x; the boxes are stacked along the atlas's z with a
// zero texel between them, the density in r (no temperature: they never emit).
bool rt_volume_is_dense() {
	return rt_volume.emission.w > 0.5;
}

// The smoke of box p_box at a point inside it (meters, absolute).
float rt_volume_dense_fetch(int p_box, vec3 p_pos) {
	vec4 o = uintBitsToFloat(rt_volume.level[2 * p_box]);
	uvec4 d = rt_volume.level[2 * p_box + 1];
	vec3 g = clamp((p_pos - o.xyz) / o.w, vec3(0.5), vec3(d.xyz) - 0.5);
	vec3 size = vec3(textureSize(sampler3D(rt_volume_density, SAMPLER_LINEAR_CLAMP), 0));
	return textureLod(sampler3D(rt_volume_density, SAMPLER_LINEAR_CLAMP), (g + vec3(0.0, 0.0, float(d.w))) / size, 0.0).r;
}

// The piece of a ray that starts at p_t: the box it lies in (-1: clear air; of two that overlap, the first) and the
// distance to the next box's near or far side, where the piece ends (1e30: no box ahead). Rays cross the air
// between boxes in one step, and each box is tracked against its own densest texel (local majorants: pbr-book 4ed
// 11.4, "Majorant Grids"; docs/ideas/pt-gas-steps.md).
int rt_volume_dense_piece(vec3 p_origin, vec3 p_inv_dir, float p_t, out float r_t_end) {
	int count = int(rt_volume.emission.w + 0.5);
	int box = -1;
	r_t_end = 1e30;
	for (int i = 0; i < count; i++) {
		vec4 o = uintBitsToFloat(rt_volume.level[2 * i]);
		vec3 a = (o.xyz - p_origin) * p_inv_dir;
		vec3 b = (o.xyz + vec3(rt_volume.level[2 * i + 1].xyz) * o.w - p_origin) * p_inv_dir;
		vec3 lo = min(a, b);
		vec3 hi = max(a, b);
		float near = max(max(lo.x, lo.y), lo.z);
		float far = min(min(hi.x, hi.y), hi.z);
		if (far > max(near, p_t)) { // neither missed nor behind
			r_t_end = min(r_t_end, near > p_t ? near : far);
			box = near <= p_t && box < 0 ? i : box;
		}
	}
	return box;
}

// Temperature (x) and smoke (y) at a point in simulation units; false where no block is allocated.
// The sparse atlas only.
bool rt_volume_fetch(vec3 p_pos_sim, inout RTVolumeAccessor a, out vec2 r_temp_smoke) {
	vec3 cell = rt_volume.block_size.xyz / vec3(rt_volume.level[0].xyz + 1u);
	vec3 vidxf = p_pos_sim / cell;
	ivec4 loc = ivec4(ivec3(floor(vidxf)) >> ivec3(RTV_BLOCK_DIM_BITS), int(rt_volume.block_size.w));
	rt_volume_accessor_update(a, loc);
	if (!a.valid) {
		r_temp_smoke = vec2(0.0);
		return false;
	}
	vec4 d = textureLod(sampler3D(rt_volume_density, SAMPLER_LINEAR_CLAMP), (vidxf + vec3(a.offset)) * RTV_DIM_INV, 0.0);
	r_temp_smoke = vec2(d.r, d.a);
	return true;
}

// The distance to just past the far side of the current block along the ray (meters). The step past it grows with the
// coordinates and with the distance along the ray (p_t), whose rounding would leave a ray far out on the same side.
float rt_volume_block_exit(vec3 p_pos_sim, vec3 p_dir, float p_t, float p_upm) {
	vec3 bs = rt_volume.block_size.xyz;
	vec3 lo = floor(p_pos_sim / bs) * bs;
	vec3 hi = lo + bs;
	vec3 inv = 1.0 / p_dir;
	vec3 t = max((lo - p_pos_sim) * inv, (hi - p_pos_sim) * inv);
	vec3 a = abs(p_pos_sim);
	return (max(min(min(t.x, t.y), t.z), 0.0) + max(max(max(a.x, a.y), a.z), p_t * p_upm) * 5e-7) / p_upm + 1e-4;
}

// The ray's span inside the volume's bounds (meters); false when it misses them.
bool rt_volume_span(vec3 p_origin, vec3 p_dir, float p_t_max, out float r_t0, out float r_t1) {
	float upm = rt_volume.world_min.w;
	vec3 o = (p_origin + rt_origin.xyz) * upm; // the trace is relative to rt_origin; Flow works in absolute world
	vec3 inv = 1.0 / p_dir;
	vec3 a = (rt_volume.world_min.xyz - o) * inv;
	vec3 b = (rt_volume.world_max.xyz - o) * inv;
	vec3 lo = min(a, b);
	vec3 hi = max(a, b);
	r_t0 = max(max(max(lo.x, lo.y), lo.z) / upm, 0.0);
	r_t1 = min(min(min(hi.x, hi.y), hi.z) / upm, p_t_max);
	return r_t1 > r_t0;
}

// Scattering events in the gas a path may take beyond max_bounces (scene_raytracing_raygen.glsl).
const uint RT_VOLUME_MAX_SCATTERS = 32u;

float rt_volume_sigma_t(float p_smoke) {
	return rt_volume.medium.x * clamp(p_smoke, 0.0, rt_volume.medium.w);
}

// The radiance the gas glows with at a temperature (times its extinction: the emission coefficient).
vec3 rt_volume_emitted(float p_temperature) {
	if (rt_volume.emission.z < 0.5 || p_temperature <= 0.0) {
		return vec3(0.0);
	}
	float x = clamp(p_temperature * rt_volume.emission.y, 0.0, 1.0) * 7.0;
	int i = min(int(x), 6);
	vec3 c = mix(rt_volume.heat_ramp[i].rgb, rt_volume.heat_ramp[i + 1].rgb, x - float(i));
	return c * rt_volume.emission.x;
}

// The piece of a ray that starts at p_t (p_origin in meters, absolute; p_inv_dir 1 / p_dir): one block of the sparse
// atlas or its empty place, or a stretch of one dense box or of the air between them. Returns the piece's majorant
// (extinction per meter, 0: nothing in it), where it ends, and what rt_volume_piece_fetch() reads it by.
float rt_volume_piece(vec3 p_origin, vec3 p_dir, vec3 p_inv_dir, float p_t, out float r_t_end, out ivec3 r_cell) {
	float smoke = 0.0;
	r_cell = ivec3(0);
	if (rt_volume_is_dense()) {
		r_cell.x = rt_volume_dense_piece(p_origin, p_inv_dir, p_t, r_t_end);
		if (r_cell.x >= 0) {
			smoke = rt_volume.heat_ramp[r_cell.x].x;
		}
	} else {
		float upm = rt_volume.world_min.w;
		vec3 p = (p_origin + p_dir * p_t) * upm;
		ivec4 loc = ivec4(ivec3(floor(p / rt_volume.block_size.xyz)), int(rt_volume.block_size.w));
		r_t_end = p_t + rt_volume_block_exit(p, p_dir, p_t, upm);
		uint b = rt_volume_location_to_block(loc);
		if (b != RTV_NO_BLOCK && rt_volume_block_offset(b, loc.xyz, r_cell)) {
			smoke = rt_volume_block_max[b];
		}
	}
	return rt_volume_sigma_t(smoke);
}

// Temperature (x) and smoke (y) at a point (meters, absolute) of the piece rt_volume_piece() found. A point past the
// piece's end by rounding reads the block's border texels, so nothing read is denser than the piece's majorant.
vec2 rt_volume_piece_fetch(vec3 p_pos, ivec3 p_cell) {
	if (rt_volume_is_dense()) {
		return vec2(0.0, rt_volume_dense_fetch(p_cell.x, p_pos));
	}
	vec3 vidxf = p_pos * rt_volume.world_min.w * vec3(rt_volume.level[0].xyz + 1u) / rt_volume.block_size.xyz;
	return textureLod(sampler3D(rt_volume_density, SAMPLER_LINEAR_CLAMP), (vidxf + vec3(p_cell)) * RTV_DIM_INV, 0.0).ra;
}

// Delta tracking from p_origin along p_dir up to p_t_max (meters). Returns the distance of the
// first real collision, or a negative value when the ray leaves the volume (or reaches p_t_max)
// without one. Emission met on the way is added to r_emitted (already weighted; multiply by the
// path throughput).
// The exponential steps are memoryless, so a step that passes a piece's end starts again there with the next one's
// majorant.
float rt_volume_free_flight(vec3 p_origin, vec3 p_dir, float p_t_max, inout uint rng_state, out vec3 r_emitted) {
	r_emitted = vec3(0.0);
	float t0;
	float t1;
	if (!rt_volume_enabled() || !rt_volume_span(p_origin, p_dir, p_t_max, t0, t1)) {
		return -1.0;
	}
	vec3 origin = p_origin + rt_origin.xyz;
	vec3 inv = 1.0 / p_dir;
	float t = t0;
	float t_end = t0;
	float majorant = 0.0;
	ivec3 cell = ivec3(0);
	// Glowing gas: the emission integral along the whole segment by ratio tracking (each collision weighted
	// by the transmittance so far), while delta tracking still picks where the path scatters. Stopping the
	// emission at the scattering point instead made every sample all or nothing where smoke hangs in front
	// of a flame (speckle); both estimate the same integral (Novak et al. 2018).
	bool emissive = rt_volume.emission.z > 0.5;
	float tr = 1.0;
	float hit = -1.0;
	for (uint i = 0u; i < 1024u; i++) {
		// The emission integral's budget spent (512 collisions at the glow majorant cover only 32 m of gas), or the
		// gas behind too dark to add to it: drop the emission and its dense majorant, and let delta
		// tracking finish the segment alone at the gas's own majorant (any bound above the extinction stays
		// unbiased). Before, the path left the gas without a collision here,
		// and the camera saw glow-enabled smoke about three times thinner than its shadow rays and raster did.
		if (emissive && (i >= 512u || tr < 0.002)) {
			emissive = false;
			t_end = t;
		}
		if (!emissive && hit >= 0.0) {
			return hit;
		}
		if (t >= t_end) {
			majorant = rt_volume_piece(origin, p_dir, inv, t, t_end, cell);
			// Glowing gas: track against a larger majorant (more null collisions, still unbiased; Novak et al.
			// 2018, "Monte Carlo Methods for Volumetric Light Transport Simulation"), about one every 6 cm, so
			// the emission integral is gathered along a flame instead of from the one or two collisions its thin
			// smoke gives, which left a fire as scattered bright fireflies at a few samples a pixel.
			if (emissive && majorant > 0.0) {
				majorant = max(majorant, 16.0);
			}
		}
		t = majorant > 0.0 ? t - log(max(1.0 - rand(rng_state), 1e-7)) / majorant : t_end;
		if (min(t, t_end) >= t1) {
			return hit;
		}
		if (t >= t_end) {
			t = t_end;
			continue;
		}
		vec2 ts = rt_volume_piece_fetch(origin + p_dir * t, cell);
		float sigma_t = rt_volume_sigma_t(ts.y);
		// Emission at every collision, real or null: the emission coefficient / majorant estimates its
		// integral along the ray. The gas emits as much as it absorbs (Kirchhoff): the heat ramp's radiance
		// times its extinction, so a thick hot cloud glows at the ramp's color and clear hot air does not glow.
		if (emissive) {
			r_emitted += rt_volume_emitted(ts.x) * (tr * sigma_t / majorant);
		}
		if (hit < 0.0 && rand(rng_state) * majorant < sigma_t) {
			hit = t;
			if (!emissive) {
				return hit;
			}
		}
		if (emissive) {
			tr *= max(1.0 - sigma_t / majorant, 0.0);
		}
	}
	return hit;
}

#if RT_GAS_WALK == 2
// The dense box a point lies in, looked for at every step.
bool rt_volume_dense_fetch_any(vec3 p_pos, out vec2 r_temp_smoke) {
	r_temp_smoke = vec2(0.0);
	int count = int(rt_volume.emission.w + 0.5);
	for (int i = 0; i < count; i++) {
		vec4 o = uintBitsToFloat(rt_volume.level[2 * i]);
		vec3 g = (p_pos - o.xyz) / o.w;
		if (any(lessThan(g, vec3(0.0))) || any(greaterThanEqual(g, vec3(rt_volume.level[2 * i + 1].xyz)))) {
			continue;
		}
		r_temp_smoke = vec2(0.0, rt_volume_dense_fetch(i, p_pos));
		return true;
	}
	return false;
}

float rt_volume_metre_exit(vec3 p_pos, vec3 p_dir) {
	vec3 lo = floor(p_pos);
	vec3 inv = 1.0 / p_dir;
	vec3 t = max((lo - p_pos) * inv, (lo + 1.0 - p_pos) * inv);
	return max(min(min(t.x, t.y), t.z), 0.0) + 1e-4;
}
#endif

// Ratio tracking transmittance from p_origin along p_dir over p_t_max meters.
// One loop with one way out and no jumps in it: a hit shader calls this right after a shadow ray, and with shader execution
// reordering a large scene lost the device while this walk was in it (docs/ideas/pt-gas-steps.md).
float rt_volume_transmittance(vec3 p_origin, vec3 p_dir, float p_t_max, inout uint rng_state) {
	float t0;
	float t1;
	if (!rt_volume_enabled() || !rt_volume_span(p_origin, p_dir, p_t_max, t0, t1)) {
		return 1.0;
	}
#if RT_GAS_WALK == 1
	// BERLENGA_PT_GAS_WALK=1: the steps as they were, to find the cause of a lost device.
	vec3 origin = p_origin + rt_origin.xyz;
	vec3 inv = 1.0 / p_dir;
	float tr = 1.0;
	float t = t0;
	float t_end = t0;
	float majorant = 0.0;
	ivec3 cell = ivec3(0);
	for (uint i = 0u; i < 256u; i++) {
		if (t >= t_end) {
			majorant = rt_volume_piece(origin, p_dir, inv, t, t_end, cell);
		}
		t = majorant > 0.0 ? t - log(max(1.0 - rand(rng_state), 1e-7)) / majorant : t_end;
		if (min(t, t_end) >= t1) {
			break;
		}
		if (t >= t_end) {
			t = t_end;
			continue;
		}
		tr *= max(1.0 - rt_volume_sigma_t(rt_volume_piece_fetch(origin + p_dir * t, cell).y) / majorant, 0.0);
		if (tr < 0.1) {
			// Russian roulette: keep the estimate unbiased while cutting long dark tails.
			if (rand(rng_state) > tr) {
				return 0.0;
			}
			tr = 1.0;
		}
	}
	return tr;
#elif RT_GAS_WALK == 2
	// BERLENGA_PT_GAS_WALK=2: the walk before local majorants: one majorant for the whole grid, empty air crossed a block
	// (between dense boxes a metre) at a time.
	float upm = rt_volume.world_min.w;
	float majorant = rt_volume.medium.x * rt_volume.medium.w;
	if (majorant <= 0.0) {
		return 1.0;
	}
	RTVolumeAccessor acc = rt_volume_accessor();
	float tr = 1.0;
	float t = t0;
	for (uint i = 0u; i < 256u; i++) {
		t -= log(max(1.0 - rand(rng_state), 1e-7)) / majorant;
		if (t >= t1) {
			break;
		}
		vec3 p = (p_origin + rt_origin.xyz + p_dir * t) * upm;
		vec2 ts;
		if (!(rt_volume_is_dense() ? rt_volume_dense_fetch_any(p, ts) : rt_volume_fetch(p, acc, ts))) {
			t += rt_volume_is_dense() ? rt_volume_metre_exit(p, p_dir) : rt_volume_block_exit(p, p_dir, t, upm);
			continue;
		}
		tr *= max(1.0 - rt_volume_sigma_t(ts.y) / majorant, 0.0);
		if (tr < 0.1) {
			if (rand(rng_state) > tr) {
				return 0.0;
			}
			tr = 1.0;
		}
	}
	return tr;
#else
#if RT_GAS_WALK == 3 // BERLENGA_PT_GAS_WALK=3: at most 16 steps.
	const uint max_steps = 16u;
#else
	const uint max_steps = 256u;
#endif
	const vec3 origin = p_origin + rt_origin.xyz;
	const vec3 inv = 1.0 / p_dir;
	float tr = 1.0;
	float t = t0;
	float t_end = t0;
	float majorant = 0.0;
	ivec3 cell = ivec3(0);
	bool inside = true;
	SHADER_LOOP_DONT_UNROLL for (uint i = 0u; i < max_steps && inside; i++) {
		if (t >= t_end) {
			majorant = rt_volume_piece(origin, p_dir, inv, t, t_end, cell);
		}
		const float next = majorant > 0.0 ? t - log(max(1.0 - rand(rng_state), 1e-7)) / majorant : t_end;
		t = min(next, t_end);
		inside = t < t1;
		if (inside && next < t_end) { // a collision in this piece
#if RT_GAS_WALK == 4 // BERLENGA_PT_GAS_WALK=4: no texture read, every texel half its box's densest.
			tr *= 0.5;
#else
			tr *= max(1.0 - rt_volume_sigma_t(rt_volume_piece_fetch(origin + p_dir * t, cell).y) / majorant, 0.0);
#endif
			if (tr < 0.1) {
				// Russian roulette: keep the estimate unbiased while cutting long dark tails.
				tr = rand(rng_state) > tr ? 0.0 : 1.0;
				inside = tr > 0.0;
			}
		}
	}
	return tr;
#endif
}

float rt_volume_hg(float p_cos, float p_g) {
	float g2 = p_g * p_g;
	float denom = 1.0 + g2 - 2.0 * p_g * p_cos;
	return (1.0 - g2) / (4.0 * PI * denom * sqrt(max(denom, 1e-6)));
}

// Samples a Henyey-Greenstein direction around p_forward (the direction the light travels on).
vec3 rt_volume_sample_hg(vec3 p_forward, float p_g, vec2 p_u) {
	float cos_t;
	if (abs(p_g) < 1e-3) {
		cos_t = 1.0 - 2.0 * p_u.x;
	} else {
		float s = (1.0 - p_g * p_g) / (1.0 - p_g + 2.0 * p_g * p_u.x);
		cos_t = (1.0 + p_g * p_g - s * s) / (2.0 * p_g);
	}
	float sin_t = sqrt(max(0.0, 1.0 - cos_t * cos_t));
	float phi = 2.0 * PI * p_u.y;
	vec3 t = abs(p_forward.z) < 0.999 ? normalize(cross(vec3(0.0, 0.0, 1.0), p_forward)) : vec3(1.0, 0.0, 0.0);
	vec3 b = cross(p_forward, t);
	return normalize(t * (sin_t * cos(phi)) + b * (sin_t * sin(phi)) + p_forward * cos_t);
}

// Heat shimmer (docs/ideas/heat-shimmer.md): light bends through the gas's hot air. Air's refractive index
// falls with its density (Gladstone-Dale: n - 1 = 2.9e-4 at 15 C, scaling as 1 / T), and a ray turns by the
// integral of the index's gradient across it (the eikonal ray equation). Resolved gradient from the
// temperature field, plus the turbulent fluctuations below the grid (rms a share of the excess, George, Alpert
// and Tamanini 1977) as independent kicks over their correlation length. The same constants as the raster
// pass (modules/godot_physx/flow/flow_shimmer_rd.cpp).
const float RTV_SHIMMER_N0 = 2.9e-4;
const float RTV_SHIMMER_EDDY = 0.04; // m
const float RTV_SHIMMER_RISE = 1.5; // m/s
const float RTV_SHIMMER_NOISE_RMS = 0.40;

float rt_shimmer_hash(vec3 q) {
	q = fract(q * 0.3183099 + 0.1) * 17.0;
	return fract(q.x * q.y * q.z * (q.x + q.y + q.z)) * 2.0 - 1.0;
}

// Value noise's analytic gradient (Quilez, "Value noise derivatives"), per lattice unit.
vec3 rt_shimmer_noise_grad(vec3 x) {
	vec3 i = floor(x);
	vec3 f = x - i;
	vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
	vec3 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
	float a = rt_shimmer_hash(i);
	float b = rt_shimmer_hash(i + vec3(1, 0, 0));
	float c = rt_shimmer_hash(i + vec3(0, 1, 0));
	float d = rt_shimmer_hash(i + vec3(1, 1, 0));
	float e = rt_shimmer_hash(i + vec3(0, 0, 1));
	float f1 = rt_shimmer_hash(i + vec3(1, 0, 1));
	float g = rt_shimmer_hash(i + vec3(0, 1, 1));
	float h = rt_shimmer_hash(i + vec3(1, 1, 1));
	float k1 = b - a;
	float k2 = c - a;
	float k3 = e - a;
	float k4 = a - b - c + d;
	float k5 = a - c - e + g;
	float k6 = a - b - e + f1;
	float k7 = -a + b + c - d + e - f1 - g + h;
	return du * vec3(k1 + k4 * u.y + k6 * u.z + k7 * u.y * u.z, k2 + k5 * u.z + k4 * u.x + k7 * u.z * u.x, k3 + k6 * u.x + k5 * u.y + k7 * u.x * u.y);
}

// The turbulent temperature's gradient (per metre, per unit rms) at a point in meters: eddies carried up at the
// plume's rise and renewed about once per turnover.
vec3 rt_shimmer_eddy_grad(vec3 p_pos, float p_time) {
	float tau = p_time * RTV_SHIMMER_RISE / (3.0 * RTV_SHIMMER_EDDY);
	float k = floor(tau);
	float w = tau - k;
	vec3 q = p_pos / RTV_SHIMMER_EDDY - vec3(0.0, p_time * RTV_SHIMMER_RISE / RTV_SHIMMER_EDDY, 0.0);
	vec3 g0 = rt_shimmer_noise_grad(q + vec3(17.31, 3.7, 9.13) * k);
	vec3 g1 = rt_shimmer_noise_grad(q + vec3(17.31, 3.7, 9.13) * (k + 1.0));
	return (g0 * (1.0 - w) + g1 * w) / (sqrt(w * w + (1.0 - w) * (1.0 - w)) * RTV_SHIMMER_NOISE_RMS * RTV_SHIMMER_EDDY);
}

// Bends a ray through the hot gas: marches the straight ray across the volume, sums the index gradient across
// it, and returns the bent line through the deflection's centroid (r_origin moved so the line passes there). Up
// to the centroid the bent line stays within delta * distance of the straight one (millimetres), so gas behind a
// surface does not move that surface.
void rt_volume_bend(inout vec3 r_origin, inout vec3 r_dir, float p_t_max, inout uint rng_state) {
	if (!rt_volume_enabled() || rt_volume.shimmer.x <= 0.0 || rt_volume_is_dense()) {
		return;
	}
	float t0;
	float t1;
	if (!rt_volume_span(r_origin, r_dir, p_t_max, t0, t1)) {
		return;
	}
	float upm = rt_volume.world_min.w;
	vec3 cell = rt_volume.block_size.xyz / vec3(rt_volume.level[0].xyz + 1u); // simulation units
	vec3 cell_m = cell / upm;
	float h = min(min(cell_m.x, cell_m.y), cell_m.z);
	float kelvin = rt_volume.shimmer.x;
	float air = rt_volume.shimmer.y;
	float turbulence = rt_volume.shimmer.z;
	float kick = sqrt(RTV_SHIMMER_EDDY / h);
	RTVolumeAccessor acc = rt_volume_accessor();
	vec3 bend = vec3(0.0);
	float w_sum = 0.0;
	float t_sum = 0.0;
	float t = t0 + h * rand(rng_state);
	for (uint i = 0u; i < 256u && t < t1; i++) {
		vec3 p = (r_origin + rt_origin.xyz + r_dir * t) * upm;
		vec2 ts;
		if (!rt_volume_fetch(p, acc, ts)) {
			t += rt_volume_block_exit(p, r_dir, t, upm);
			continue;
		}
		float excess = max(ts.x, 0.0) * kelvin;
		if (excess > 0.5) {
			RTVolumeAccessor nb = acc;
			vec2 x0, x1, y0, y1, z0, z1;
			rt_volume_fetch(p - vec3(cell.x, 0.0, 0.0), nb, x0);
			rt_volume_fetch(p + vec3(cell.x, 0.0, 0.0), nb, x1);
			rt_volume_fetch(p - vec3(0.0, cell.y, 0.0), nb, y0);
			rt_volume_fetch(p + vec3(0.0, cell.y, 0.0), nb, y1);
			rt_volume_fetch(p - vec3(0.0, 0.0, cell.z), nb, z0);
			rt_volume_fetch(p + vec3(0.0, 0.0, cell.z), nb, z1);
			vec3 grad_t = vec3(x1.x - x0.x, y1.x - y0.x, z1.x - z0.x) / (2.0 * cell_m) * kelvin; // K/m
			float temp_k = air + excess;
			float dn_dt = -RTV_SHIMMER_N0 * 288.15 / (temp_k * temp_k);
			vec3 g = dn_dt * grad_t * h;
			if (turbulence > 0.0) {
				g += dn_dt * (turbulence * excess) * rt_shimmer_eddy_grad(p / upm, rt_volume.shimmer.w) * (h * kick);
			}
			vec3 perp = g - r_dir * dot(g, r_dir);
			bend += perp;
			float w = length(perp);
			w_sum += w;
			t_sum += w * t;
		}
		t += h;
	}
	if (w_sum <= 0.0) {
		return;
	}
	float tc = t_sum / w_sum;
	vec3 bent = normalize(r_dir + bend);
	r_origin += (r_dir - bent) * tc;
	r_dir = bent;
}

#endif // RT_VOLUME_INC
