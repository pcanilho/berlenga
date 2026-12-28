// Radiance cache (binding 45): the light rough surfaces send back, learned in world space
// around the camera, so a path can stop at its second surface and read it there instead of
// sampling lights and tracing on. As NVIDIA's SHaRC.
//
// Cells are RT_RC_CELL wide near the camera and double every octave of distance past
// RT_RC_NEAR, split by the facing axis and side. One pixel in RT_RC_TRAIN_EVERY traces its
// paths in full and records what the surface its first bounce reached sent back, own light
// included (raygen). That depth keeps the cache's bounce count equal to the paths it ends.
// A cell keeps two accumulators: the frame's writers add to one while a resolve dispatch
// before the trace folds last frame's into the cell's running mean (rt_rc_resolve(), raygen's
// RT_LAUNCH_RC_RESOLVE), so every read in a frame sees the same mean whatever order the GPU
// runs its threads in (as SHaRC's separate resolve pass): the image repeats exactly. A
// bounce that reaches a rough surface, after a rough scatter and far enough for the cell to
// be small beside the ray, reads the mean once the cell has RT_RC_MIN_SAMPLES
// (shade_and_bounce).
//
// Under environment fog a cell holds the surface's light alone, as Jarosz et al.'s radiance
// caching for participating media keeps surface radiance apart from the medium along the ray
// ("Radiance Caching for Participating Media", ACM TOG 27(1), 2008). The fog on the bounce
// segment that reached the surface is the analytic fog from the camera to the surface
// (rt_env_fog_at()), so raygen takes it back out of what a training path recorded, and a
// reader applies its own segment's fog before adding the cell's light, as a full path does.
// Surfaces fogged to under RT_RC_FOG_MIN_TRANSMITTANCE do not train (the division would raise
// the half-float payload's rounding), and a fog-disabled material neither reads nor trains.
//
// A path the cache will end need not run its surface's material at all: the cell's light is all it adds. So a
// bounce hit tries the cell before the material (rt_rc_end_before_material(), closest hit), where the roughness
// test cannot run yet. Instead the cell remembers when a path that ran its material last met a surface too shiny to
// cache in it (RT_RC_SHINY_HOLD frames), and only cells that have seen none are read that early; any other cell is
// read after the material, as before (rendering/pathtracing/radiance_cache_before_material, RT_PARAM 107, turns the
// early read off). This is how NVIDIA's SHaRC (RTXGI) and Lumen's surface cache save the material and lighting work
// at the hits they end (docs/ideas/pt-bounce-cost.md).
// With shader execution reordering the ray generation shader makes the same read before the hit shader starts
// (raytracing_hit_object_inc.glsl): its key, tests and value must stay those of rt_rc_end_before_material().
//
// Every bounce (rendering/pathtracing/radiance_cache_every_bounce, RT_PARAM_RADIANCE_CACHE 2, on by default): SHaRC's
// full rules (NVIDIA SHARC 1.4, docs/Integration.md). A training path records up to RT_RC_MAX_RECORDS rough vertices,
// each learning the light of its own suffix, and past a depth of 1 to 3 bounces drawn per path (SHaRC's cache
// resampling, 25/50/25) it ends in the cache itself, so cells learn light beyond the bounce limit for the cost of a
// few segments; one pixel in RT_RC_TRAIN_EVERY_ALL trains (SHaRC trains 4%). Other paths read the cell at every
// non-primary rough hit, not only the first bounce, once the path's footprint there (the ray cone, or the segment
// after a diffuse scatter: Muller et al. 2021's area spread) covers half a cell (SHaRC: the voxel size).
//
// Among leaves and blades many bounces reach the next surface before that. Their cells are smaller instead: the cell
// halves up to radiance_cache_fine_levels times until the footprint covers half of it, as ORCA picks its smallest voxel
// that holds light (Greenberg 2026) and Binder et al. 2018 size theirs by the path (rt_rc_cell_size_for()). A training
// path records in the cell a reader that came as far would look up, so a vertex still trains one cell and the larger
// cells hold what longer segments see, not the light deep between the blades.
//
// Old light has to leave a cell when a lamp goes off, a door shuts or a train moves on, also where few paths train.
// The resolve therefore ages every cell each frame, three ways:
//  - The mean's sample count decays (RT_RC_AGE_FRAMES), so the mean spans a bounded number of frames, as SHaRC's
//    accumulatedFrameNumMax bounds it, and not only of samples: 64 samples can be many seconds in a seldom hit cell.
//  - A cell unwritten for RT_RC_STALE frames is no longer read (SHaRC's staleFrameNumMax): the hit is shaded.
//  - A second mean over a short window runs beside the long one, with the samples' variance. When the two differ by
//    more than the noise explains, the light changed, and the long mean forgets in proportion. This is the multiscale
//    mean estimator of surfel GI (Barre-Brisebois et al., "Hybrid Rendering for Real-Time Ray Tracing", Ray Tracing
//    Gems 2019, ch. 25; Halen et al., "Global Illumination Based on Surfels", SIGGRAPH 2021 Advances). It matters
//    most here because training paths end in the cache themselves, so old light is learnt again from other cells.
//
// Entry, 16 uints: key, frame last written, two accumulators of fixed-point RGB plus a
// count, the short mean and the variance of one sample (luminance, two halves), the latest
// frame (+1) a path met a shiny surface in the cell (atomicMax, folded in by the next resolve,
// so a mark made during a trace never changes reads in that trace), the mean RGB as floats,
// then its sample count, the frames left of the shiny mark and bits of its key (rt_rc_pack_count()).

#define RT_RC_BINDING 45
// Not coherent (RT_TABLE_COHERENT, raytracing_inc.glsl): the means a trace reads are rt_rc_resolve()'s, from before it.
layout(set = 0, binding = RT_RC_BINDING, std430) RT_TABLE_COHERENT buffer RadianceCacheBuffer {
	uint data[];
}
rt_rc;

#define RT_RC_ENTRIES 262144u // must match RT_RADIANCE_CACHE_ENTRIES (render_raytracing.h)
#define RT_RC_ENTRY_UINTS 16u
#define RT_RC_PROBES 8u
#define RT_RC_CELL 0.25 // cell size near the camera, metres
#define RT_RC_NEAR 8.0 // cells double in size every octave of distance past this
#define RT_RC_SCALE 1024.0 // fixed-point steps per unit of radiance
#define RT_RC_CLAMP 64.0 // largest radiance one sample may add
#define RT_RC_HISTORY 64.0 // samples the mean remembers
#define RT_RC_MIN_SAMPLES 4.0 // samples before a cell is read
#define RT_RC_STALE 32u // frames unwritten before a cell is no longer read and may be taken by another key
#define RT_RC_AGE_FRAMES 64.0 // frames a mean's sample count fades over
#define RT_RC_HGI_SLOWER 8.0 // the ray traced GI tier trains with about an eighth of the path tracer's samples
#define RT_RC_SHORT_BLEND 0.08 // weight of one sample in the short mean (Halen et al. 2021)
#define RT_RC_CHANGE_SIGMAS2 3.0 // squared standard errors between the means that count as noise
#define RT_RC_TRAIN_EVERY 8u // one pixel in this many trains the cache
#define RT_RC_MIN_ROUGHNESS 0.4 // shinier surfaces trace on: the cache holds no view direction
#define RT_RC_SHINY_HOLD 64u // frames a shiny surface keeps its cell from being read before the material

#define RT_RC_FOG_MIN_TRANSMITTANCE 0.25 // more fogged surfaces do not train
#define RT_RC_TRAIN_EVERY_ALL 16u // every bounce: one pixel in this many trains (each path records several vertices)
#define RT_RC_MAX_RECORDS 4u // every bounce: vertices a training path records (SHARC_PROPOGATION_DEPTH)

#define RT_RC_ELIGIBLE_FLAG (1u << 16) // hit output: raygen records this surface for training

bool rt_rc_enabled() {
	return get_rt_param(RT_PARAM_RADIANCE_CACHE) > 0.5 &&
			uint(rt_rc.data.length()) >= RT_RC_ENTRIES * RT_RC_ENTRY_UINTS;
}

bool rt_rc_every_bounce() {
	return get_rt_param(RT_PARAM_RADIANCE_CACHE) > 1.5;
}

uint rt_rc_frame() {
	return uint(get_rt_param(RT_PARAM_FRAME_INDEX));
}

bool rt_orca_is_sparse(uvec2 p_pixel);
bool rt_rc_is_training_pixel(uvec2 p_pixel) {
	// ORCA: the sparse pixels train the history cache too (F1's SHaRC + ORCA: the sparse paths do double duty, and
	// their tails end in the history cache), at the same one in sixteen.
	if (rt_launch_band.orca_phase != 0u) {
		return rt_launch_band.orca_phase == 1u && rt_orca_is_sparse(p_pixel);
	}
	if (rt_launch_band.pass == RT_PASS_GRID_BOUNCE) {
		return false; // the transparents' light grid only reads: its raygen records nothing (plight_bounce())
	}
	uint h = (p_pixel.x * 0x8da6b343u) ^ (p_pixel.y * 0xd8163841u) ^ (rt_rc_frame() * 0xcb1ab31fu);
	h ^= h >> 15u;
	h *= 0x2c1b3c6du;
	h ^= h >> 12u;
	return (h % (rt_rc_every_bounce() ? RT_RC_TRAIN_EVERY_ALL : RT_RC_TRAIN_EVERY)) == 0u;
}

uint rt_rc_hash(uint x) {
	x ^= x >> 16u;
	x *= 0x7feb352du;
	x ^= x >> 15u;
	x *= 0x846ca68bu;
	x ^= x >> 16u;
	return x;
}

// Every bounce: the bounces a training path traces before it may end in the cache, 1 to 3 (25/50/25), drawn per pixel
// and frame as SHaRC draws round(lerp(1, 3, u)).
uint rt_rc_train_depth(uvec2 p_pixel) {
	uint h = rt_rc_hash((p_pixel.x * 0x9e3779b9u) ^ (p_pixel.y * 0x85ebca6bu) ^ (rt_rc_frame() * 0xc2b2ae35u)) & 3u;
	return h == 0u ? 1u : (h == 3u ? 3u : 2u);
}

float rt_rc_cell_size(vec3 p) {
	vec3 cam = vec3(scene_data_block.data.inv_view_matrix[0].w, scene_data_block.data.inv_view_matrix[1].w, scene_data_block.data.inv_view_matrix[2].w);
	float level = clamp(floor(log2(max(distance(p, cam), RT_RC_NEAR) / RT_RC_NEAR)), 0.0, 15.0);
	return ldexp(RT_RC_CELL, int(level));
}

// Levels of smaller cells for segments too short for the cells above (rendering/pathtracing/radiance_cache_fine_levels),
// 0 without every bounce.
uint rt_rc_fine_levels() {
	return uint(max(get_rt_param(RT_PARAM_RADIANCE_CACHE) - 2.0, 0.0));
}

// The cell a path of footprint p_reach at p trains and reads: rt_rc_cell_size(), halved until the footprint covers half
// of it or the levels end. The reader still tests that it does.
float rt_rc_cell_size_for(vec3 p, float p_reach) {
	float cell = rt_rc_cell_size(p);
	float halvings = ceil(log2(cell / max(2.0 * p_reach, 1e-6)));
	return ldexp(cell, -int(clamp(halvings, 0.0, float(rt_rc_fine_levels())))); // Exact: its bits go into the key.
}

uint rt_rc_key_cell(vec3 p, vec3 N, float cell) {
	ivec3 c = rt_world_cell(p, cell);
	vec3 a = abs(N);
	uint axis = a.x > a.y ? (a.x > a.z ? 0u : 2u) : (a.y > a.z ? 1u : 2u);
	uint side = N[axis] < 0.0 ? 1u : 0u;
	uint h = rt_rc_hash(uint(c.x) + 0x632be5abu);
	h = rt_rc_hash(h ^ uint(c.y));
	h = rt_rc_hash(h ^ uint(c.z));
	return max(rt_rc_hash(h ^ (floatBitsToUint(cell) | (axis << 1u) | side)), 1u);
}

uint rt_rc_key(vec3 p, vec3 N) {
	return rt_rc_key_cell(p, N, rt_rc_cell_size(p));
}

// The mean's sample count (half), the frames left of the shiny mark (7 bits, RT_RC_SHINY_HOLD at most) and 9 bits of the
// key both belong to. A cell that takes a slot over changes its key at once, but a shader core may still hold the mean of
// the cell before in its own cache (the buffer is not coherent, and the two are apart in it): under the new key that
// mean counts as none.
uint rt_rc_pack_count(uint p_key, float p_count, uint p_shiny) {
	return (packHalf2x16(vec2(p_count, 0.0)) & 0xffffu) | (p_shiny << 16u) | (p_key << 23u);
}

// The count and the shiny mark (upper 16 bits) under key p_key, 0 when they are another cell's.
uint rt_rc_own_count(uint p_key, uint p_packed) {
	return ((p_packed ^ (p_key << 23u)) >> 23u) == 0u ? p_packed & 0x7fffffu : 0u;
}

uint rt_rc_home(uint p_key) {
	return rt_rc_hash(p_key ^ 0x27d4eb2fu) % RT_RC_ENTRIES;
}

// The mean radiance of the cell of size p_cell, w = 0 when it has too few samples. r_base: the cell's entry (its first word), ~0u when it
// has none; r_shiny: a path met a surface too shiny to cache in it within the last RT_RC_SHINY_HOLD frames.
vec4 rt_rc_lookup(vec3 p, vec3 N, float p_cell, out uint r_base, out bool r_shiny) {
	r_base = 0xffffffffu;
	r_shiny = false;
	uint key = rt_rc_key_cell(p, N, p_cell);
	uint s = rt_rc_home(key);
	for (uint i = 0u; i < RT_RC_PROBES; i++) {
		uint base = s * RT_RC_ENTRY_UINTS;
		uint k = rt_rc.data[base];
		if (k == key) {
			r_base = base;
			uint count = rt_rc_own_count(key, rt_rc.data[base + 15u]);
			r_shiny = (count >> 16u) != 0u;
			if (unpackHalf2x16(count).x < RT_RC_MIN_SAMPLES) {
				return vec4(0.0);
			}
			return vec4(uintBitsToFloat(rt_rc.data[base + 12u]), uintBitsToFloat(rt_rc.data[base + 13u]), uintBitsToFloat(rt_rc.data[base + 14u]), 1.0);
		}
		if (k == 0u) {
			break;
		}
		s = (s + 1u) % RT_RC_ENTRIES;
	}
	return vec4(0.0);
}

// Adds one sample of the radiance leaving the cell with key p_key (rt_rc_key()).
void rt_rc_write_key(uint key, vec3 p_radiance, inout uint rng_state) {
	if (any(isnan(p_radiance)) || any(isinf(p_radiance))) {
		return;
	}
	uint frame = rt_rc_frame();
	uint stamp = max(frame, 1u); // 0: a slot claimed a moment ago
	uint s = rt_rc_home(key);
	for (uint i = 0u; i < RT_RC_PROBES; i++) {
		uint base = s * RT_RC_ENTRY_UINTS;
		uint k = rt_rc.data[base];
		bool ours = k == key;
		if (!ours && k == 0u) {
			uint prev = atomicCompSwap(rt_rc.data[base], 0u, key);
			ours = prev == 0u || prev == key;
		} else if (!ours && frame - rt_rc.data[base + 1u] > RT_RC_STALE) {
			// Unwritten for a while: hand the slot to this cell, from an empty mean. Looked at again through atomics, as
			// the plain reads may be older than this trace; the stamp is taken before the key, so of two newcomers one
			// gets the slot.
			k = atomicOr(rt_rc.data[base], 0u);
			if (k != key) {
				uint old_stamp = atomicOr(rt_rc.data[base + 1u], 0u);
				if (old_stamp != 0u && frame - old_stamp > RT_RC_STALE &&
						atomicCompSwap(rt_rc.data[base + 1u], old_stamp, stamp) == old_stamp) {
					atomicExchange(rt_rc.data[base + 15u], 0u);
					atomicExchange(rt_rc.data[base + 10u], 0u);
					atomicExchange(rt_rc.data[base + 11u], 0u);
					atomicExchange(rt_rc.data[base], key);
					k = key;
				}
			}
			ours = k == key;
		}
		if (ours) {
			if (rt_rc.data[base + 1u] != stamp) {
				atomicExchange(rt_rc.data[base + 1u], stamp);
			}
			uint acc = base + 2u + 4u * (frame & 1u);
			vec3 v = min(max(p_radiance, vec3(0.0)), vec3(RT_RC_CLAMP)) * RT_RC_SCALE;
			// Dithered rounding keeps dim light from rounding away.
			uvec3 q = uvec3(floor(v + vec3(rand(rng_state), rand(rng_state), rand(rng_state))));
			atomicAdd(rt_rc.data[acc], q.r);
			atomicAdd(rt_rc.data[acc + 1u], q.g);
			atomicAdd(rt_rc.data[acc + 2u], q.b);
			atomicAdd(rt_rc.data[acc + 3u], 1u);
			return;
		}
		s = (s + 1u) % RT_RC_ENTRIES;
	}
}

// Folds the accumulator last frame wrote, and last frame's shiny marks, into the slots this thread owns. Runs in its
// own dispatch before the trace (RT_LAUNCH_RC_RESOLVE), never beside the paths that read the means. p_slower: how many
// times longer the cells live where fewer samples train them, so that as many stay readable.
void rt_rc_resolve(uint p_thread, uint p_threads, float p_slower) {
	uint frame = rt_rc_frame();
	uint parity = (frame + 1u) & 1u;
	for (uint s = p_thread; s < RT_RC_ENTRIES; s += p_threads) {
		uint base = s * RT_RC_ENTRY_UINTS;
		uint key = rt_rc.data[base];
		if (key == 0u) {
			continue;
		}
		uint packed_count = rt_rc.data[base + 15u];
		uint count = rt_rc_own_count(key, packed_count);
		uint shiny = count >> 16u;
		shiny -= min(shiny, 1u);
		if (rt_rc.data[base + 11u] != 0u) {
			shiny = RT_RC_SHINY_HOLD;
			rt_rc.data[base + 11u] = 0u;
		}
		float old_n = min(unpackHalf2x16(count).x, RT_RC_HISTORY) * (1.0 - 1.0 / (RT_RC_AGE_FRAMES * p_slower));
		if (frame - rt_rc.data[base + 1u] > uint(float(RT_RC_STALE) * p_slower)) {
			// Samples lie in a cell this old only after frames without a trace (RenderRaytracing::forget_last_trace()), in
			// either accumulator: another scene's light, perhaps.
			for (uint a = base + 2u; a < base + 10u; a += 4u) {
				if (rt_rc.data[a + 3u] != 0u) {
					rt_rc.data[a] = 0u;
					rt_rc.data[a + 1u] = 0u;
					rt_rc.data[a + 2u] = 0u;
					rt_rc.data[a + 3u] = 0u;
				}
			}
			old_n = 0.0;
		}
		uint acc = base + 2u + 4u * parity;
		uint samples = rt_rc.data[acc + 3u];
		if (samples == 0u) {
			uint aged = rt_rc_pack_count(key, old_n, shiny);
			if (aged != packed_count) {
				rt_rc.data[base + 15u] = aged;
			}
			continue;
		}
		float n = float(samples);
		vec3 sum = vec3(uvec3(rt_rc.data[acc], rt_rc.data[acc + 1u], rt_rc.data[acc + 2u])) / RT_RC_SCALE;
		rt_rc.data[acc] = 0u;
		rt_rc.data[acc + 1u] = 0u;
		rt_rc.data[acc + 2u] = 0u;
		rt_rc.data[acc + 3u] = 0u;
		vec3 mean = vec3(uintBitsToFloat(rt_rc.data[base + 12u]), uintBitsToFloat(rt_rc.data[base + 13u]), uintBitsToFloat(rt_rc.data[base + 14u]));

		// The short mean and the variance of one sample. The frame's n samples count as n steps of the blend.
		const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
		float y = dot(sum, luma) / n;
		vec2 recent = unpackHalf2x16(rt_rc.data[base + 10u]);
		if (old_n < 1.0) {
			recent = vec2(y, y * y);
		} else {
			float blend = 1.0 - pow(1.0 - RT_RC_SHORT_BLEND, n);
			float before = y - recent.x;
			recent.x += blend * before;
			recent.y = mix(recent.y, before * (y - recent.x) * n, 0.5 * blend);
			// The squared distance of the two means in units of its variance: about 1 while the light stands still.
			float d = dot(mean, luma) - recent.x;
			float error2 = recent.y * (blend / ((2.0 - blend) * n) + 1.0 / old_n);
			old_n *= min(RT_RC_CHANGE_SIGMAS2 * error2 / max(d * d, 1e-12), 1.0);
		}
		rt_rc.data[base + 10u] = packHalf2x16(clamp(recent, vec2(0.0), vec2(65504.0)));

		float total = old_n + n;
		mean = (mean * old_n + sum) / total;
		rt_rc.data[base + 12u] = floatBitsToUint(mean.r);
		rt_rc.data[base + 13u] = floatBitsToUint(mean.g);
		rt_rc.data[base + 14u] = floatBitsToUint(mean.b);
		rt_rc.data[base + 15u] = rt_rc_pack_count(key, min(total, RT_RC_HISTORY), shiny);
	}
}

// ORCA: a radiance cache rebuilt every frame (rendering/pathtracing/radiance_cache_per_frame; Greenberg, "Speeding
// up Path Tracing via ORCA", SIGGRAPH 2026 Advances; docs/ideas/orca-radiance-cache.md). The frame traces in two
// phases (RTLaunchBand.orca_phase): 1 traces the sparse pixels (one in each 4x4 tile, one thread a tile) in full, and
// each path puts its first bounce hit into voxels of every size, keyed by position and incoming direction, with the
// light of the rest of its path; 2 traces the other pixels, whose first bounce hit after a diffuse scatter reads the
// smallest voxel that holds light and ends there, before its material. The map is cleared before phase 1
// (render_forward_clustered_pt.cpp), so the first bounce's light and moving objects are right in the frame they change.
// As F1 pairs ORCA with SHaRC, the history cache runs beside it: the sparse pixels are its training pixels, their
// tails end in it (so the map holds light past the bounce limit), and the paths ORCA misses read it at any bounce.
// The map lies after the history cells in the same buffer (RT_ORCA_BASE), made that large only while ORCA is on.
// Under environment fog the records hold the surface's light with the segment's fog taken out (raygen), and a lookup
// lays the reading ray's own segment fog over it (rt_rc_end_before_material()).
//
// Entry, 8 uints: checksum, R, G, B sums (fixed point, RT_ORCA_SCALE >> 2 a size), count, three free.

#define RT_ORCA_ENTRIES 262144u // must match RT_ORCA_ENTRIES (render_raytracing.h)
#define RT_ORCA_BASE (RT_RC_ENTRIES * RT_RC_ENTRY_UINTS) // the map's first uint in the buffer
#define RT_ORCA_ENTRY_UINTS 8u
#define RT_ORCA_PROBES 8u
#define RT_ORCA_SIZES 6u // voxel sizes, RT_ORCA_SIZE0 times 8^i (ORCA's range of six: 1.6 cm to 512 m near the camera)
#define RT_ORCA_SIZE0 0.0625 // the smallest voxel, in history cells (rt_rc_cell_size(): 1.6 cm near the camera, about a pixel)
#define RT_ORCA_SCALE 4096.0 // fixed-point steps per unit of radiance at the smallest size
#define RT_ORCA_TILE 4u // one sparse pixel in each RT_ORCA_TILE^2 (6.25%, as ORCA's 1 in 16)

uint rt_orca_phase() {
	return rt_launch_band.orca_phase;
}

// The tile's sparse pixel (rt_orca_tile_slot(), raytracing_common_inc.glsl, which the sparse pass launches by).
bool rt_orca_is_sparse(uvec2 p_pixel) {
	return (p_pixel.x % RT_ORCA_TILE) + (p_pixel.y % RT_ORCA_TILE) * RT_ORCA_TILE == rt_orca_tile_slot(p_pixel / RT_ORCA_TILE);
}

// The voxel's two hashes: home slot and checksum, from its cell at size p_size and the direction's octahedral 4x4 bits.
void rt_orca_hashes(vec3 p, vec3 p_dir, uint p_size, vec3 p_dither, out uint r_home, out uint r_check) {
	// ORCA starts near a G-buffer pixel's world size and grows by 8; the size follows distance as the history cache's
	// cells do, so a voxel's size is a function of where it is and insert and lookup agree on it.
	float s = rt_rc_cell_size(p) * RT_ORCA_SIZE0 * exp2(3.0 * float(p_size));
	ivec3 c = rt_world_cell(p + p_dither * s, s);
	vec3 d = p_dir / (abs(p_dir.x) + abs(p_dir.y) + abs(p_dir.z));
	vec2 o = d.z >= 0.0 ? d.xy : (1.0 - abs(d.yx)) * vec2(d.x >= 0.0 ? 1.0 : -1.0, d.y >= 0.0 ? 1.0 : -1.0);
	uvec2 q = uvec2(clamp((o * 0.5 + 0.5) * 16.0, vec2(0.0), vec2(15.0)));
	uint dir = q.x | (q.y << 8u) | (floatBitsToUint(s) & 0xffff0000u);
	uint h = rt_rc_hash(uint(c.x) + 0x632be5abu);
	h = rt_rc_hash(h ^ uint(c.y));
	h = rt_rc_hash(h ^ uint(c.z));
	r_home = rt_rc_hash(h ^ dir) % RT_ORCA_ENTRIES;
	r_check = max(rt_rc_hash(h ^ (dir * 0x9e3779b9u) ^ 0x5bd1e995u), 1u);
}

// Phase 1: adds a sparse path's first bounce hit (light p_radiance leaving p back along p_dir) to its voxel of every size.
void rt_orca_insert(vec3 p, vec3 p_dir, vec3 p_radiance, inout uint rng_state) {
	if (any(isnan(p_radiance)) || any(isinf(p_radiance))) {
		return;
	}
	vec3 l = min(max(p_radiance, vec3(0.0)), vec3(RT_RC_CLAMP));
	for (uint z = 0u; z < RT_ORCA_SIZES; z++) {
		uint s, check;
		rt_orca_hashes(p, p_dir, z, vec3(0.0), s, check);
		for (uint i = 0u; i < RT_ORCA_PROBES; i++) {
			uint base = RT_ORCA_BASE + s * RT_ORCA_ENTRY_UINTS;
			uint k = atomicCompSwap(rt_rc.data[base], 0u, check);
			if (k == 0u || k == check) {
				// Coarser sizes gather more samples: fewer steps a unit there, rounded at random so the mean holds.
				vec3 f = l * (RT_ORCA_SCALE / exp2(2.0 * float(z)));
				uvec3 q = uvec3(floor(f + vec3(rand(rng_state), rand(rng_state), rand(rng_state))));
				atomicAdd(rt_rc.data[base + 1u], q.r);
				atomicAdd(rt_rc.data[base + 2u], q.g);
				atomicAdd(rt_rc.data[base + 3u], q.b);
				atomicAdd(rt_rc.data[base + 4u], 1u);
				break;
			}
			s = (s + 1u) % RT_ORCA_ENTRIES;
		}
	}
}

// Phase 2: the mean of the smallest voxel around p that holds light arriving along p_dir; w = 0 when none does.
// p_dither (-0.5..0.5, per pixel) jitters the cells looked up, so voxel edges do not show (Binder et al. 2018).
vec4 rt_orca_lookup(vec3 p, vec3 p_dir, vec3 p_dither) {
	for (uint z = 0u; z < RT_ORCA_SIZES; z++) {
		uint s, check;
		rt_orca_hashes(p, p_dir, z, p_dither, s, check);
		for (uint i = 0u; i < RT_ORCA_PROBES; i++) {
			uint base = RT_ORCA_BASE + s * RT_ORCA_ENTRY_UINTS;
			uint k = rt_rc.data[base];
			if (k == check) {
				float n = float(rt_rc.data[base + 4u]);
				return vec4(vec3(rt_rc.data[base + 1u], rt_rc.data[base + 2u], rt_rc.data[base + 3u]) / (n * RT_ORCA_SCALE / exp2(2.0 * float(z))), 1.0);
			}
			if (k == 0u) {
				break;
			}
			s = (s + 1u) % RT_ORCA_ENTRIES;
		}
	}
	return vec4(0.0);
}
